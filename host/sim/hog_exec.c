/*
 * hog_exec.c - runs a parsed hog program (target/core/hog.h) on simulated
 * threads. Each thread walks the node lists with a stack of frames, one per
 * open repeat; edge and send span several steps and keep their state in
 * op_node / op_left / op_phase.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <string.h>
#include "sim.h"

/* Nodes a step may run without spending time before it is charged
 * SIM_OP_NS, so `repeat forever { repeat 1 { } }`-like shapes still
 * advance the clock. */
#define STEP_NODES 256

static void hog_step(sim_t *s, sim_thread_t *t);

static sim_thread_t *hog_thread(sim_t *s, int32_t pid, int32_t prio, uint32_t runmask,
                                int32_t body, int is_main)
{
    sim_thread_t *t = sim_thread_new(s, pid, prio, runmask, SIM_TK_HOG, hog_step, NULL);
    if (!t)
        return NULL;
    t->nframes = 1;
    t->frames[0].pc = body;
    t->frames[0].owner = -1;
    t->frames[0].left = 0;
    t->is_main = is_main;
    return t;
}

/* Continue the edge or send at t->op_node. Returns 1 if the thread now
 * spins or blocks, 0 if the statement is finished. */
static int op_continue(sim_t *s, sim_thread_t *t, const hog_node_t *n, const sim_proc_t *p)
{
    if (n->op == HOG_EDGE) {
        int64_t per = n->a_ns + n->b_ns;
        if (t->op_phase == 2) {
            if (t->op_left != HOG_FOREVER && --t->op_left <= 0)
                return 0;
            t->op_phase = 0;
        }
        if (t->op_phase == 1) {
            t->op_phase = 2;
            sim_spin(s, t, n->a_ns);
            return 1;
        }
        int64_t off = per > 0 ? (s->now - p->start_ns) % per : 0;
        if (off == 0) {
            t->op_phase = 2;
            sim_spin(s, t, n->a_ns);
            return 1;
        }
        t->op_phase = 1;
        sim_sleep_until(s, t, s->now + per - off);
        return 1;
    }
    /* HOG_SEND. phase 1: waiting for (or got) the reply; 3: a failed send
     * was charged and ends the statement. */
    if (t->op_phase == 3)
        return 0;
    if (t->op_phase == 1) {
        t->op_phase = 0;
        if (t->send_err) {
            t->send_err = 0;
            return 0;
        }
        if (t->op_left != HOG_FOREVER && --t->op_left <= 0)
            return 0;
    }
    int ch = sim_chan_find(s, n->name);
    if (ch < 0 || sim_msg_send(s, t, ch, n->a_ns) != 0) {
        t->op_phase = 3;
        sim_spin(s, t, SIM_OP_NS);
        return 1;
    }
    t->op_phase = 1;
    return 1;
}

static void thread_end(sim_t *s, sim_thread_t *t, sim_proc_t *p)
{
    if (!t->is_main) {
        sim_thread_exit(s, t);
        return;
    }
    /* the main thread waits for every thread and child it started */
    p->main_waiting = 1;
    sim_block(s, t, PLAT_TS_OTHER);
    sim_proc_check(s, p);
}

static void hog_step(sim_t *s, sim_thread_t *t)
{
    sim_proc_t *p = sim_proc(s, t->pid);
    if (!p || !p->prog) {
        sim_thread_exit(s, t);
        return;
    }
    const hog_prog_t *pg = p->prog;
    for (int budget = STEP_NODES;; budget--) {
        if (budget <= 0) {
            sim_spin(s, t, SIM_OP_NS);
            return;
        }
        sim_frame_t *f = &t->frames[t->nframes - 1];
        if (t->op_node >= 0) {
            if (op_continue(s, t, &pg->nodes[t->op_node], p))
                return;
            f->pc = pg->nodes[t->op_node].next;
            t->op_node = -1;
            continue;
        }
        if (f->pc < 0) {
            if (t->nframes == 1) {
                thread_end(s, t, p);
                return;
            }
            const hog_node_t *rep = &pg->nodes[f->owner];
            if (f->left == HOG_FOREVER || --f->left > 0) {
                f->pc = rep->body;
            } else {
                t->nframes--;
                t->frames[t->nframes - 1].pc = rep->next;
            }
            continue;
        }
        const hog_node_t *n = &pg->nodes[f->pc];
        switch (n->op) {
        case HOG_SPIN:
            f->pc = n->next;
            sim_spin(s, t, n->a_ns);
            return;
        case HOG_SLEEP:
            f->pc = n->next;
            sim_sleep_until(s, t, s->now + n->a_ns);
            return;
        case HOG_SETPRIO:
            f->pc = n->next;
            sim_set_prio(s, t, n->prio, 0);
            sim_spin(s, t, SIM_OP_NS);
            return;
        case HOG_SPAWN:
        case HOG_THREAD: {
            int32_t cnt = n->op == HOG_THREAD ? 1 : n->count;
            int32_t prio = n->op == HOG_SPAWN && n->prio > 0 ? n->prio : t->real_prio;
            f->pc = n->next;
            for (int32_t i = 0; i < cnt; i++)
                if (!hog_thread(s, t->pid, prio, t->runmask, n->body, 0))
                    break;
            sim_spin(s, t, SIM_OP_NS * (cnt > 0 ? cnt : 1));
            return;
        }
        case HOG_FORK: {
            f->pc = n->next;
            for (int32_t i = 0; i < n->count; i++) {
                int32_t pid = sim_proc_new(s, t->pid, p->name, t->runmask);
                if (pid < 0)
                    break;
                sim_proc_t *cp = sim_proc(s, pid);
                cp->prog = pg;
                if (!hog_thread(s, pid, t->real_prio, t->runmask, n->body, 1))
                    sim_proc_check(s, cp);
            }
            sim_spin(s, t, SIM_OP_NS * (n->count > 0 ? n->count : 1));
            return;
        }
        case HOG_EDGE:
        case HOG_SEND:
            t->op_node = f->pc;
            t->op_left = n->count;
            t->op_phase = 0;
            continue;
        case HOG_REPEAT:
            if (n->body < 0 || t->nframes >= (int)(sizeof t->frames / sizeof t->frames[0])) {
                f->pc = n->next;
                continue;
            }
            t->frames[t->nframes].pc = n->body;
            t->frames[t->nframes].owner = f->pc;
            t->frames[t->nframes].left = n->count;
            t->nframes++;
            continue;
        default:
            f->pc = n->next;
            continue;
        }
    }
}

int32_t sim_hog_start(sim_t *s, const hog_prog_t *prog, int32_t prio, uint32_t runmask,
                      const char *name)
{
    int32_t pid = sim_proc_new(s, 0, name, runmask);
    if (pid < 0)
        return -1;
    sim_proc_t *p = sim_proc(s, pid);
    p->prog = prog;
    if (!hog_thread(s, pid, prio, runmask, prog->root, 1)) {
        sim_proc_kill(s, pid);
        return -1;
    }
    sim_at(s, sim_tick_ceil(s, s->now + HOG_KILL_NS), SIM_IT_KILL, pid, 0);
    return pid;
}

int sim_hog_escape_type(const hog_prog_t *prog)
{
    for (int32_t i = 0; i < prog->nnodes; i++) {
        const hog_node_t *n = &prog->nodes[i];
        if (n->op == HOG_SETPRIO || n->op == HOG_FORK || (n->op == HOG_SPAWN && n->prio > 0))
            return 1;
    }
    return 0;
}
