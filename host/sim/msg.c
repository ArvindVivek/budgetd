/*
 * msg.c - channels, MsgSend / MsgReceive / MsgReply and priority inheritance
 * (model in sim.h). A channel belongs to one server process; its threads
 * that call sim_msg_receive wait on it RECEIVE-blocked.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <string.h>
#include "sim.h"

int sim_chan_new(sim_t *s, const char *name, int32_t pid, int fixed)
{
    for (int i = 0; i < SIM_MAX_CHANS; i++) {
        sim_chan_t *ch = &s->chans[i];
        if (ch->used)
            continue;
        memset(ch, 0, sizeof *ch);
        ch->used = 1;
        ch->fixed = fixed ? 1 : 0;
        ch->pid = pid;
        snprintf(ch->name, sizeof ch->name, "%s", name);
        return i;
    }
    s->errors++;
    return -1;
}

int sim_chan_find(const sim_t *s, const char *name)
{
    for (int i = 0; i < SIM_MAX_CHANS; i++)
        if (s->chans[i].used && strcmp(s->chans[i].name, name) == 0)
            return i;
    return -1;
}

/* srv takes client c's message: c waits for the reply, srv runs. */
static void give(sim_t *s, sim_thread_t *srv, sim_thread_t *c)
{
    sim_block(s, c, PLAT_TS_REPLY);
    srv->client = c->idx;
    srv->boost = c->prio;
    srv->floor = 0;
    if (srv->state == PLAT_TS_RECEIVE)
        sim_make_ready(s, srv);
    s->prio_dirty = 1;
}

int sim_msg_send(sim_t *s, sim_thread_t *c, int chan, int64_t work_ns)
{
    if (chan < 0 || chan >= SIM_MAX_CHANS || !s->chans[chan].used)
        return ESRCH;
    const sim_chan_t *ch = &s->chans[chan];
    c->chan = chan;
    c->msg_work = work_ns;
    c->blocked_pid = ch->pid;
    c->send_err = 0;
    for (int32_t i = 0; i < s->nlive; i++) {
        sim_thread_t *t = &s->th[s->live[i]];
        if (t->state == PLAT_TS_RECEIVE && t->chan == chan) {
            give(s, t, c);
            return 0;
        }
    }
    c->send_seq = ++s->seq;
    sim_block(s, c, PLAT_TS_SEND);
    /* inherit_follow 0: a new sender can only raise the frozen boost */
    if (!s->inherit_follow && !ch->fixed)
        for (int32_t i = 0; i < s->nlive; i++) {
            sim_thread_t *t = &s->th[s->live[i]];
            if (t->client >= 0 && t->chan == chan && c->prio > t->boost)
                t->boost = c->prio;
        }
    s->prio_dirty = 1;
    return 0;
}

void sim_msg_receive(sim_t *s, sim_thread_t *srv, int chan)
{
    srv->chan = chan;
    sim_thread_t *best = NULL;
    for (int32_t i = 0; i < s->nlive; i++) {
        sim_thread_t *t = &s->th[s->live[i]];
        if (t->state != PLAT_TS_SEND || t->chan != chan)
            continue;
        if (!best || t->prio > best->prio || (t->prio == best->prio && t->send_seq < best->send_seq))
            best = t;
    }
    if (best) {
        give(s, srv, best);
        return;
    }
    sim_block(s, srv, PLAT_TS_RECEIVE);
    s->prio_dirty = 1;
}

void sim_msg_reply(sim_t *s, sim_thread_t *srv)
{
    if (srv->client >= 0) {
        sim_thread_t *c = &s->th[srv->client];
        if (c->alive && c->state == PLAT_TS_REPLY) {
            c->chan = -1;
            c->blocked_pid = 0;
            sim_make_ready(s, c);
        }
    }
    srv->client = -1;
    srv->boost = 0;
    srv->floor = 0;
    s->prio_dirty = 1;
}

/* Effective priorities: each thread's own priority,
 * then servers on normal channels take their client's and queued senders'
 * (sim.h). Chains (a server that is a client of another) settle in a few
 * passes; the bound stops a cycle from looping. */
void sim_msg_update_prios(sim_t *s)
{
    s->prio_dirty = 0;
    for (int32_t i = 0; i < s->nlive; i++) {
        sim_thread_t *t = &s->th[s->live[i]];
        t->newp = sim_base_prio(t);
    }
    for (int pass = 0; pass < 8; pass++) {
        int changed = 0;
        for (int32_t i = 0; i < s->nlive; i++) {
            sim_thread_t *t = &s->th[s->live[i]];
            if (t->client < 0 || t->chan < 0 || s->chans[t->chan].fixed)
                continue;
            int32_t p;
            if (s->inherit_follow) {
                const sim_thread_t *c = &s->th[t->client];
                int32_t served = c->alive ? c->newp : t->newp;
                p = served;
                for (int32_t j = 0; j < s->nlive; j++) {
                    const sim_thread_t *u = &s->th[s->live[j]];
                    if (u->state != PLAT_TS_SEND || u->chan != t->chan)
                        continue;
                    if (s->inherit_follow == 2) {
                        /* measured on QNX 8.0 (probe D13): a sender queued
                         * above the server raises it, and it stays raised
                         * until the message ends, whatever the sender's
                         * priority becomes */
                        if (u->newp > served && u->newp > t->floor)
                            t->floor = u->newp;
                    } else if (u->newp > p) {
                        p = u->newp;
                    }
                }
                if (s->inherit_follow == 2 && t->floor > p)
                    p = t->floor;
            } else {
                p = t->boost;
            }
            if (p != t->newp) {
                t->newp = p;
                changed = 1;
            }
        }
        if (!changed)
            break;
    }
    for (int32_t i = 0; i < s->nlive; i++) {
        sim_thread_t *t = &s->th[s->live[i]];
        if (t->newp == t->prio)
            continue;
        t->prio = t->newp;
        if (t->state != PLAT_TS_RUNNING)
            t->seq = ++s->seq;   /* a priority change puts a waiting thread at the tail */
        s->dirty = 1;
    }
}

void sim_msg_thread_gone(sim_t *s, sim_thread_t *t)
{
    if (t->client >= 0) {
        sim_thread_t *c = &s->th[t->client];
        if (c->alive && c->state == PLAT_TS_REPLY) {
            c->send_err = ESRCH;
            c->chan = -1;
            c->blocked_pid = 0;
            sim_make_ready(s, c);
        }
        t->client = -1;
    }
    if (t->state == PLAT_TS_REPLY)
        for (int32_t i = 0; i < s->nlive; i++) {
            sim_thread_t *u = &s->th[s->live[i]];
            if (u->client == t->idx)
                u->client = -1;   /* the server finishes the work and replies to nobody */
        }
    s->prio_dirty = 1;
}

void sim_msg_proc_gone(sim_t *s, int32_t pid)
{
    for (int i = 0; i < SIM_MAX_CHANS; i++) {
        sim_chan_t *ch = &s->chans[i];
        if (!ch->used || ch->pid != pid)
            continue;
        ch->used = 0;
        for (int32_t j = 0; j < s->nlive; j++) {
            sim_thread_t *u = &s->th[s->live[j]];
            if ((u->state == PLAT_TS_SEND || u->state == PLAT_TS_REPLY) && u->chan == i) {
                u->send_err = ESRCH;
                u->chan = -1;
                u->blocked_pid = 0;
                sim_make_ready(s, u);
            }
        }
    }
    s->prio_dirty = 1;
}

/* phase 1: the work of the current message is done. */
static void server_step(sim_t *s, sim_thread_t *t)
{
    if (t->phase == 1) {
        sim_msg_reply(s, t);
        t->phase = 0;
    }
    if (t->client < 0) {
        sim_msg_receive(s, t, t->op_node);
        if (t->client < 0)
            return;   /* RECEIVE-blocked */
    }
    t->phase = 1;
    sim_spin(s, t, s->th[t->client].msg_work);
}

int32_t sim_server_start(sim_t *s, const char *name, int32_t prio, uint32_t runmask, int fixed)
{
    if (sim_chan_find(s, name) >= 0)
        return -1;
    int32_t pid = sim_proc_new(s, 0, name, runmask);
    if (pid < 0)
        return -1;
    int chan = sim_chan_new(s, name, pid, fixed);
    if (chan < 0)
        return -1;
    sim_thread_t *t = sim_thread_new(s, pid, prio, runmask, SIM_TK_SERVER, server_step, NULL);
    if (!t)
        return -1;
    t->op_node = chan;
    return pid;
}
