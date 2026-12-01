/*
 * plat_sim.c - plat_ops_t over the simulator, with budgetd as a simulated
 * thread (model in sim.h). Pulses queue to the budgetd thread; each one it
 * takes runs core_pulse inside its step, and the costs it is charged are
 * burned on its CPU, so the rest of the node moves on while it works.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"
#include "journal.h"

/* The restart pulse: budgetd's main() making a new core after a crash. */
#define BD_RESTART_CODE (-1)

static sim_thread_t *bd_thread(sim_t *s)
{
    return s->bd.present ? &s->th[s->bd.tidx] : NULL;
}

/* The per-pulse cost lands at the first platform call of the handler. */
static void charge(sim_t *s)
{
    if (!s->bd.in_handler || !s->bd.fixed_pending)
        return;
    s->bd.fixed_pending = 0;
    sim_burn(s, bd_thread(s), s->bd.pulse_cost_ns);
}

static void call_cost(sim_t *s)
{
    if (s->bd.in_handler)
        sim_burn(s, bd_thread(s), s->bd.call_cost_ns);
}

static int64_t op_now(void *ctx)
{
    const sim_t *s = ctx;
    return s->now;
}

static int op_proc_info(void *ctx, int32_t pid, plat_proc_t *out)
{
    sim_t *s = ctx;
    charge(s);
    const sim_proc_t *p = sim_proc(s, pid);
    if (!p || !p->alive)
        return ESRCH;
    out->pid = p->pid;
    out->parent = p->parent;
    out->start_ns = (uint64_t)p->start_ns;
    out->nthreads = (uint32_t)p->nlive;
    return 0;
}

static int op_proc_cpu(void *ctx, int32_t pid, int64_t *out)
{
    sim_t *s = ctx;
    charge(s);
    const sim_proc_t *p = sim_proc(s, pid);
    if (!p || !p->alive)
        return ESRCH;
    *out = p->cpu_ns;
    return 0;
}

static void fill_thread(const sim_thread_t *t, plat_thread_t *o)
{
    o->tid = t->tid;
    o->prio = t->prio;
    o->real_prio = t->real_prio;
    o->policy = t->policy;
    o->state = t->state;
    o->blocked_pid = (t->state == PLAT_TS_SEND || t->state == PLAT_TS_REPLY) ? t->blocked_pid : 0;
    o->start_ns = (uint64_t)t->start_ns;
    o->cpu_ns = (uint64_t)t->cpu_ns;
}

/* One thread, a kernel call on QNX (SchedGet): charged like the other reads. */
static int op_thread_info(void *ctx, int32_t pid, int32_t tid, plat_thread_t *out)
{
    sim_t *s = ctx;
    charge(s);
    const sim_proc_t *p = sim_proc(s, pid);
    if (!p || !p->alive)
        return ESRCH;
    for (int32_t i = 0; i < s->nlive; i++) {
        const sim_thread_t *t = &s->th[s->live[i]];
        if (t->pid == pid && t->tid == tid) {
            fill_thread(t, out);
            return 0;
        }
    }
    return ESRCH;
}

/* Callbacks may set priorities, which burns budgetd's CPU and lets threads
 * come and go, so both walks work on a snapshot (procfs reads give a
 * snapshot too). */
static int op_threads(void *ctx, int32_t pid, int (*cb)(void *arg, const plat_thread_t *t), void *arg)
{
    sim_t *s = ctx;
    charge(s);
    const sim_proc_t *p = sim_proc(s, pid);
    if (!p || !p->alive)
        return ESRCH;
    int32_t n = 0;
    plat_thread_t *snap = malloc((size_t)(p->nlive > 0 ? p->nlive : 1) * sizeof *snap);
    if (!snap)
        return ENOMEM;
    for (int32_t i = 0; i < s->nlive && n < p->nlive; i++) {
        const sim_thread_t *t = &s->th[s->live[i]];
        if (t->pid == pid)
            fill_thread(t, &snap[n++]);
    }
    for (int32_t i = 0; i < n; i++)
        if (cb(arg, &snap[i]))
            break;
    free(snap);
    return 0;
}

static int op_procs(void *ctx, int (*cb)(void *arg, const plat_proc_t *p), void *arg)
{
    sim_t *s = ctx;
    charge(s);
    int32_t n = 0;
    plat_proc_t *snap = malloc((size_t)(s->nprocs > 0 ? s->nprocs : 1) * sizeof *snap);
    if (!snap)
        return ENOMEM;
    for (int32_t i = 0; i < s->nprocs; i++) {
        const sim_proc_t *p = &s->procs[i];
        if (!p->alive)
            continue;
        snap[n].pid = p->pid;
        snap[n].parent = p->parent;
        snap[n].start_ns = (uint64_t)p->start_ns;
        snap[n].nthreads = (uint32_t)p->nlive;
        n++;
    }
    for (int32_t i = 0; i < n; i++)
        if (cb(arg, &snap[i]))
            break;
    free(snap);
    return 0;
}

static int op_set_prio(void *ctx, int32_t pid, int32_t tid, int32_t prio)
{
    sim_t *s = ctx;
    if (s->bd.crashed)
        return 0;   /* the process is gone; its remaining calls never happen */
    charge(s);
    call_cost(s);
    sim_thread_t *t = sim_thread_find(s, pid, tid);
    if (!t)
        return ESRCH;
    int32_t old = t->real_prio;
    sim_set_prio(s, t, prio, 1);
    if (s->bd.crash_pending && s->now >= s->bd.crash_at && prio < old &&
        ++s->bd.crash_count >= s->bd.crash_after) {
        s->bd.crash_pending = 0;
        s->bd.crashed = 1;
        s->bd.crash_ns = s->now;
    }
    return 0;
}

static int op_timer_create(void *ctx, int32_t pid, int32_t cookie, plat_timer_t **out)
{
    sim_t *s = ctx;
    charge(s);
    sim_proc_t *p = sim_proc(s, pid);
    if (!p || !p->alive)
        return ESRCH;
    if (p->clock_taken)
        return EAGAIN;
    for (int i = 0; i < SIM_MAX_TIMERS; i++) {
        struct plat_timer *t = &s->bd.timers[i];
        if (t->used)
            continue;
        memset(t, 0, sizeof *t);
        t->used = 1;
        t->pid = pid;
        t->cookie = cookie;
        p->clock_taken = 1;
        *out = t;
        return 0;
    }
    return EAGAIN;
}

static int op_timer_arm(void *ctx, plat_timer_t *t, int64_t delta_ns)
{
    sim_t *s = ctx;
    if (s->bd.crashed)
        return 0;
    charge(s);
    const sim_proc_t *p = sim_proc(s, t->pid);
    if (!t->used || !p || !p->alive)
        return ESRCH;
    t->base_cpu = p->cpu_ns;
    t->delta = delta_ns > 0 ? delta_ns : 1;
    t->armed = 1;
    return 0;
}

static int op_timer_destroy(void *ctx, plat_timer_t *t)
{
    sim_t *s = ctx;
    charge(s);
    if (!t || !t->used)
        return EINVAL;
    sim_proc_t *p = sim_proc(s, t->pid);
    if (p)
        p->clock_taken = 0;
    memset(t, 0, sizeof *t);
    return 0;
}

static int op_jput(void *ctx, const plat_jrec_t *rec)
{
    sim_t *s = ctx;
    if (s->bd.crashed)
        return 0;
    charge(s);
    return journal_put(s->bd.jmem, rec);
}

static int op_jdel(void *ctx, int32_t pid, int32_t tid)
{
    sim_t *s = ctx;
    if (s->bd.crashed)
        return 0;
    charge(s);
    return journal_del(s->bd.jmem, pid, tid);
}

static int op_jeach(void *ctx, int (*cb)(void *arg, const plat_jrec_t *rec), void *arg)
{
    sim_t *s = ctx;
    charge(s);
    return journal_each(s->bd.jmem, cb, arg);
}

static int op_jclear(void *ctx)
{
    sim_t *s = ctx;
    charge(s);
    return journal_clear(s->bd.jmem);
}

static int op_wake_at(void *ctx, int32_t code, int32_t value, int64_t abs_ns)
{
    sim_t *s = ctx;
    if (s->bd.crashed)
        return 0;
    charge(s);
    sim_wake_t *slot = NULL;
    int idx = -1;
    for (int i = 0; i < SIM_MAX_WAKES; i++) {
        sim_wake_t *w = &s->bd.wakes[i];
        if (w->used && w->code == code && w->value == value) {
            slot = w;
            idx = i;
            break;
        }
        if (!w->used && !slot) {
            slot = w;
            idx = i;
        }
    }
    if (!slot)
        return ENOSPC;
    slot->used = 1;
    slot->code = code;
    slot->value = value;
    slot->abs_ns = abs_ns;
    slot->gen++;
    int64_t at = sim_tick_ceil(s, abs_ns);
    if (at < s->next_tick)
        at = s->next_tick;
    sim_at(s, at, SIM_IT_WAKE, idx, slot->gen);
    return 0;
}

static int op_wake_cancel(void *ctx, int32_t code, int32_t value)
{
    sim_t *s = ctx;
    charge(s);
    for (int i = 0; i < SIM_MAX_WAKES; i++) {
        sim_wake_t *w = &s->bd.wakes[i];
        if (w->used && w->code == code && w->value == value) {
            w->used = 0;
            w->gen++;
        }
    }
    return 0;
}

static int op_kill(void *ctx, int32_t pid)
{
    sim_t *s = ctx;
    if (s->bd.crashed)
        return 0;
    charge(s);
    const sim_proc_t *p = sim_proc(s, pid);
    if (!p || !p->alive || pid == s->bd.pid)
        return ESRCH;
    sim_proc_kill(s, pid);
    return 0;
}

static void op_event(void *ctx, const char *line)
{
    sim_t *s = ctx;
    if (s->bd.crashed)
        return;
    charge(s);
    s->bd.nevents++;
    if (strstr(line, "event=breach"))
        s->bd.nbreach++;
    if (s->bd.events_out)
        fprintf(s->bd.events_out, "%s\n", line);
    if (s->hooks.event)
        s->hooks.event(s, line, s->hooks.arg);
}

const plat_ops_t *sim_plat(sim_t *s)
{
    return &s->bd.ops;
}

void sim_bd_pulse(sim_t *s, int32_t code, int32_t value)
{
    if (!s->bd.present || s->bd.dead)
        return;   /* no channel: the pulse is lost, as on QNX */
    if (s->bd.pq_len >= SIM_PULSE_RING) {
        s->bd.dropped++;
        return;
    }
    uint32_t at = (s->bd.pq_head + s->bd.pq_len++) % SIM_PULSE_RING;
    s->bd.pq_code[at] = code;
    s->bd.pq_value[at] = value;
    sim_thread_t *t = bd_thread(s);
    if (t->state == PLAT_TS_RECEIVE)
        sim_make_ready(s, t);
}

void sim_bd_tick(sim_t *s)
{
    if (!s->bd.present)
        return;
    for (int i = 0; i < SIM_MAX_TIMERS; i++) {
        struct plat_timer *t = &s->bd.timers[i];
        if (!t->used || !t->armed)
            continue;
        const sim_proc_t *p = sim_proc(s, t->pid);
        if (!p || !p->alive)
            continue;
        /* QNX 8.0 fires a process CPU-time timer up to two ticks after the
         * time is used (probes D1 and D4): the tick that sees it used only
         * marks the timer, the next tick delivers the pulse. */
        if (t->armed == 2) {
            t->armed = 0;
            sim_bd_pulse(s, BUDGET_PULSE_EXHAUSTED, t->cookie);
        } else if (p->cpu_ns - t->base_cpu >= t->delta) {
            t->armed = 2;
        }
    }
}

void sim_bd_item(sim_t *s, const sim_item_t *it)
{
    if (!s->bd.present)
        return;
    if (it->kind == SIM_IT_WAKE) {
        sim_wake_t *w = &s->bd.wakes[it->a];
        if (w->used && w->gen == it->gen) {
            w->used = 0;
            sim_bd_pulse(s, w->code, w->value);
        }
        return;
    }
    if (it->kind == SIM_IT_RESTART && s->bd.dead) {
        s->bd.dead = 0;
        s->bd.crashed = 0;
        s->bd.restarted = 1;
        s->bd.restart_ns = s->now;
        sim_bd_pulse(s, BD_RESTART_CODE, 0);
        sim_make_ready(s, bd_thread(s));
    }
}

/* budgetd dies inside its handler: what it lowered stays lowered and
 * journaled, its timers and wakeups and queued pulses are gone. */
static void bd_die(sim_t *s, sim_thread_t *t)
{
    if (s->hooks.crash)
        s->hooks.crash(s, s->hooks.arg);
    core_free(s->bd.core);
    s->bd.core = NULL;
    s->bd.dead = 1;
    s->bd.pq_len = 0;
    for (int i = 0; i < SIM_MAX_WAKES; i++) {
        s->bd.wakes[i].used = 0;
        s->bd.wakes[i].gen++;
    }
    for (int i = 0; i < SIM_MAX_TIMERS; i++)
        if (s->bd.timers[i].used) {
            sim_proc_t *p = sim_proc(s, s->bd.timers[i].pid);
            if (p)
                p->clock_taken = 0;
            memset(&s->bd.timers[i], 0, sizeof s->bd.timers[i]);
        }
    sim_block(s, t, PLAT_TS_OTHER);
    sim_at(s, s->now + s->bd.restart_after, SIM_IT_RESTART, 0, 0);
}

static void bd_step(sim_t *s, sim_thread_t *t)
{
    if (s->bd.dead) {
        sim_block(s, t, PLAT_TS_OTHER);
        return;
    }
    if (s->bd.pq_len == 0) {
        sim_block(s, t, PLAT_TS_RECEIVE);
        return;
    }
    int32_t code = s->bd.pq_code[s->bd.pq_head];
    int32_t value = s->bd.pq_value[s->bd.pq_head];
    s->bd.pq_head = (s->bd.pq_head + 1) % SIM_PULSE_RING;
    s->bd.pq_len--;
    s->bd.pulses++;
    s->bd.in_handler = 1;
    s->bd.fixed_pending = 1;
    /* The leak audit cuts windows here, not where the window event is
     * written: the restore walk in between takes time, and threads it has
     * already put back are running in the new window. */
    for (int32_t i = 0; i < s->nprocs; i++)
        s->procs[i].hi_edge_ns = s->procs[i].hi_cpu_ns;
    if (code == BD_RESTART_CODE) {
        s->bd.core = core_new(&s->bd.ops, &s->bd.opts);
        if (!s->bd.core || core_start(s->bd.core) != 0)
            s->errors++;
        else if (s->hooks.restart)
            s->hooks.restart(s, s->hooks.arg);
    } else if (s->bd.core) {
        core_pulse(s->bd.core, code, value);
    }
    charge(s);   /* a pulse the core ignored without a platform call still cost the receive */
    s->bd.in_handler = 0;
    if (s->bd.crashed)
        bd_die(s, t);
}

int sim_bd_start(sim_t *s, int32_t prio, uint32_t runmask, const core_opts_t *opts)
{
    if (s->bd.present)
        return EEXIST;
    if (!s->bd.pulse_cost_ns)
        s->bd.pulse_cost_ns = SIM_US(20);
    if (!s->bd.call_cost_ns)
        s->bd.call_cost_ns = SIM_US(3);
    int32_t pid = sim_proc_new(s, 0, "budgetd", runmask);
    if (pid < 0)
        return ENOSPC;
    sim_thread_t *t = sim_thread_new(s, pid, prio, runmask, SIM_TK_BUDGETD, bd_step, NULL);
    if (!t)
        return ENOSPC;
    s->bd.jsize = journal_bytes(JOURNAL_SLOTS);
    s->bd.jmem = calloc(1, s->bd.jsize);
    if (!s->bd.jmem || journal_attach(s->bd.jmem, s->bd.jsize) != 0)
        return ENOMEM;
    plat_ops_t ops = {
        .ctx = s,
        .now_ns = op_now,
        .proc_info = op_proc_info,
        .proc_cpu_ns = op_proc_cpu,
        .threads = op_threads,
        .thread_info = op_thread_info,
        .procs = op_procs,
        .set_prio = op_set_prio,
        .cpu_timer_create = op_timer_create,
        .cpu_timer_arm = op_timer_arm,
        .cpu_timer_destroy = op_timer_destroy,
        .journal_put = op_jput,
        .journal_del = op_jdel,
        .journal_each = op_jeach,
        .journal_clear = op_jclear,
        .wake_at = op_wake_at,
        .wake_cancel = op_wake_cancel,
        .kill_proc = op_kill,
        .event = op_event,
    };
    s->bd.ops = ops;
    s->bd.opts = *opts;
    s->bd.pid = pid;
    s->bd.tidx = t->idx;
    s->bd.present = 1;
    s->bd.core = core_new(&s->bd.ops, &s->bd.opts);
    if (!s->bd.core)
        return ENOMEM;
    return core_start(s->bd.core);
}

void sim_bd_stop(sim_t *s)
{
    if (s->bd.core)
        core_free(s->bd.core);
    s->bd.core = NULL;
    free(s->bd.jmem);
    s->bd.jmem = NULL;
    s->bd.present = 0;
}

void sim_bd_crash_plan(sim_t *s, int64_t at_ns, int32_t after, int64_t restart_after_ns)
{
    s->bd.crash_at = at_ns;
    s->bd.crash_after = after > 0 ? after : 1;
    s->bd.restart_after = restart_after_ns > 0 ? restart_after_ns : s->tick_ns;
    s->bd.crash_pending = 1;
    s->bd.crash_count = 0;
}
