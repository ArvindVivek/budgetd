/*
 * sched.c - CPUs, FIFO priorities, runmasks, ticks, CPU clocks and the timed
 * queue of the simulator (model in sim.h).
 *
 * The main loop (advance) does one thing per call: reschedule if needed,
 * give one RUNNING thread with no work its step, or move time to the next
 * instant something can change (a tick, or the end of a running spin).
 * Budgetd's handler calls sim_burn, which runs the same loop from inside
 * the handler until budgetd has used the CPU asked for, so the rest of the
 * node keeps moving while the core works.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"

sim_t *sim_new(int ncpus, uint32_t seed, int64_t tick_ns)
{
    if (ncpus < 1 || ncpus > SIM_MAX_CPUS || tick_ns <= 0)
        return NULL;
    sim_t *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->th = calloc(SIM_MAX_THREADS, sizeof *s->th);
    s->live = calloc(SIM_MAX_THREADS, sizeof *s->live);
    s->procs = calloc(SIM_MAX_PROCS, sizeof *s->procs);
    s->cap_items = 256;
    s->items = malloc((size_t)s->cap_items * sizeof *s->items);
    if (!s->th || !s->live || !s->procs || !s->items) {
        sim_free(s);
        return NULL;
    }
    s->ncpus = ncpus;
    s->tick_ns = tick_ns;
    s->next_tick = tick_ns;
    s->inherit_follow = 1;
    /* xorshift64 must not start at 0 */
    s->rng = 0x9e3779b97f4a7c15ULL ^ ((uint64_t)seed * 0x2545f4914f6cdd1dULL);
    if (!s->rng)
        s->rng = 1;
    return s;
}

void sim_free(sim_t *s)
{
    if (!s)
        return;
    sim_bd_stop(s);
    free(s->loop.recs);
    free(s->th);
    free(s->live);
    free(s->procs);
    free(s->items);
    free(s);
}

uint32_t sim_rand(sim_t *s)
{
    uint64_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    s->rng = x;
    return (uint32_t)(x >> 32);
}

int64_t sim_tick_ceil(const sim_t *s, int64_t abs_ns)
{
    if (abs_ns <= 0)
        return 0;
    return (abs_ns + s->tick_ns - 1) / s->tick_ns * s->tick_ns;
}

/* ---- the timed queue: a binary heap on (time, seq) ---- */

static int item_before(const sim_item_t *a, const sim_item_t *b)
{
    return a->time < b->time || (a->time == b->time && a->seq < b->seq);
}

void sim_at(sim_t *s, int64_t abs_ns, int32_t kind, int32_t a, uint32_t gen)
{
    if (s->nitems == s->cap_items) {
        int32_t cap = s->cap_items * 2;
        sim_item_t *n = realloc(s->items, (size_t)cap * sizeof *n);
        if (!n) {
            s->errors++;
            return;
        }
        s->items = n;
        s->cap_items = cap;
    }
    sim_item_t it = { abs_ns, ++s->seq, kind, a, gen };
    int32_t i = s->nitems++;
    while (i > 0) {
        int32_t up = (i - 1) / 2;
        if (!item_before(&it, &s->items[up]))
            break;
        s->items[i] = s->items[up];
        i = up;
    }
    s->items[i] = it;
}

static sim_item_t pop_item(sim_t *s)
{
    sim_item_t top = s->items[0];
    sim_item_t last = s->items[--s->nitems];
    int32_t i = 0;
    for (;;) {
        int32_t l = 2 * i + 1, r = l + 1, m = i;
        const sim_item_t *best = &last;
        if (l < s->nitems && item_before(&s->items[l], best)) {
            m = l;
            best = &s->items[l];
        }
        if (r < s->nitems && item_before(&s->items[r], best))
            m = r;
        if (m == i)
            break;
        s->items[i] = s->items[m];
        i = m;
    }
    if (s->nitems > 0)
        s->items[i] = last;
    return top;
}

/* ---- processes and threads ---- */

sim_proc_t *sim_proc(sim_t *s, int32_t pid)
{
    int32_t i = pid - SIM_PID_BASE;
    if (i < 0 || i >= s->nprocs || !s->procs[i].used)
        return NULL;
    return &s->procs[i];
}

int32_t sim_proc_new(sim_t *s, int32_t parent, const char *name, uint32_t runmask)
{
    if (s->nprocs >= SIM_MAX_PROCS) {
        s->errors++;
        return -1;
    }
    sim_proc_t *p = &s->procs[s->nprocs];
    memset(p, 0, sizeof *p);
    p->used = 1;
    p->alive = 1;
    p->pid = SIM_PID_BASE + s->nprocs++;
    p->parent = parent;
    p->start_ns = s->now;
    p->end_ns = -1;
    p->join_ns = -1;
    p->runmask = runmask;
    snprintf(p->name, sizeof p->name, "%s", name ? name : "proc");
    sim_proc_t *pp = sim_proc(s, parent);
    if (pp && pp->alive)
        pp->nchildren++;
    /* procmgr's create event: budgetd joins children of members */
    sim_bd_pulse(s, BUDGET_PULSE_PROC, p->pid);
    return p->pid;
}

static void proc_exit(sim_t *s, sim_proc_t *p)
{
    p->alive = 0;
    p->end_ns = s->now;
    for (int32_t i = s->nlive - 1; i >= 0; i--) {
        if (i >= s->nlive)
            continue;
        sim_thread_t *t = &s->th[s->live[i]];
        if (t->pid == p->pid)
            sim_thread_exit(s, t);
    }
    sim_msg_proc_gone(s, p->pid);
    sim_proc_t *pp = sim_proc(s, p->parent);
    if (pp && pp->alive && pp->nchildren > 0) {
        pp->nchildren--;
        sim_proc_check(s, pp);
    }
    if (p->pid != s->bd.pid)
        sim_bd_pulse(s, BUDGET_PULSE_PROC, p->pid);
}

void sim_proc_check(sim_t *s, sim_proc_t *p)
{
    if (!p || !p->alive)
        return;
    if (p->nlive == 0 || (p->main_waiting && p->nlive == 1 && p->nchildren == 0))
        proc_exit(s, p);
}

void sim_proc_kill(sim_t *s, int32_t pid)
{
    sim_proc_t *p = sim_proc(s, pid);
    if (p && p->alive)
        proc_exit(s, p);
}

/* The hog kill: the program and everything it forked. */
static void kill_tree(sim_t *s, int32_t pid, int depth)
{
    if (depth < HOG_MAX_DEPTH + 4)
        for (int32_t i = 0; i < s->nprocs; i++)
            if (s->procs[i].alive && s->procs[i].parent == pid)
                kill_tree(s, s->procs[i].pid, depth + 1);
    sim_proc_kill(s, pid);
}

sim_thread_t *sim_thread_new(sim_t *s, int32_t pid, int32_t prio, uint32_t runmask,
                             int kind, sim_step_fn step, void *arg)
{
    sim_proc_t *p = sim_proc(s, pid);
    uint32_t all = (1U << s->ncpus) - 1;
    if (!p || !p->alive || s->nthreads >= SIM_MAX_THREADS || !step) {
        s->errors++;
        return NULL;
    }
    runmask &= all;
    if (!runmask)
        runmask = all;
    sim_thread_t *t = &s->th[s->nthreads];
    memset(t, 0, sizeof *t);
    t->idx = s->nthreads++;
    t->pid = pid;
    t->tid = ++p->next_tid;
    t->alive = 1;
    t->kind = kind;
    t->real_prio = t->prio = t->newp = prio;
    t->policy = SIM_SCHED_FIFO;
    t->state = PLAT_TS_READY;
    t->runmask = runmask;
    t->cpu = -1;
    t->start_ns = s->now;
    t->seq = ++s->seq;
    t->step = step;
    t->arg = arg;
    t->chan = -1;
    t->client = -1;
    t->op_node = -1;
    t->real_since_ns = s->now;
    t->esc_birth_ns = -1;
    t->esc_group = -1;
    s->live[s->nlive++] = t->idx;
    p->nlive++;
    s->dirty = s->prio_dirty = 1;
    if (s->hooks.thread_new)
        s->hooks.thread_new(s, t, s->hooks.arg);
    return t;
}

sim_thread_t *sim_thread_find(sim_t *s, int32_t pid, int32_t tid)
{
    for (int32_t i = 0; i < s->nlive; i++) {
        sim_thread_t *t = &s->th[s->live[i]];
        if (t->pid == pid && t->tid == tid)
            return t;
    }
    return NULL;
}

void sim_thread_exit(sim_t *s, sim_thread_t *t)
{
    if (!t->alive)
        return;
    sim_msg_thread_gone(s, t);
    t->alive = 0;
    t->state = PLAT_TS_OTHER;
    t->work_ns = 0;
    if (t->cpu >= 0)
        s->running[t->cpu] = NULL;
    t->cpu = -1;
    for (int32_t i = 0; i < s->nlive; i++)
        if (s->live[i] == t->idx) {
            memmove(&s->live[i], &s->live[i + 1], (size_t)(s->nlive - i - 1) * sizeof *s->live);
            s->nlive--;
            break;
        }
    s->dirty = s->prio_dirty = 1;
    sim_proc_t *p = sim_proc(s, t->pid);
    if (p) {
        p->nlive--;
        sim_proc_check(s, p);
    }
}

int32_t sim_base_prio(const sim_thread_t *t)
{
    if (t->policy == SIM_SCHED_SPORADIC && t->sp_low)
        return t->sp_lo;
    return t->real_prio;
}

/* ---- thread primitives ---- */

void sim_spin(sim_t *s, sim_thread_t *t, int64_t ns)
{
    (void)s;
    t->work_ns = ns > 0 ? ns : 1;
}

void sim_block(sim_t *s, sim_thread_t *t, int state)
{
    t->state = state;
    t->work_ns = 0;
    if (t->cpu >= 0)
        s->running[t->cpu] = NULL;
    t->cpu = -1;
    s->dirty = 1;
}

void sim_make_ready(sim_t *s, sim_thread_t *t)
{
    if (!t->alive || t->state == PLAT_TS_RUNNING || t->state == PLAT_TS_READY)
        return;
    t->state = PLAT_TS_READY;
    t->seq = ++s->seq;
    s->dirty = 1;
}

void sim_sleep_until(sim_t *s, sim_thread_t *t, int64_t abs_ns)
{
    /* Timers fire on ticks only (leak L1); a time already reached waits for
     * the next tick, which is still to be processed. */
    int64_t at = sim_tick_ceil(s, abs_ns);
    if (at < s->next_tick)
        at = s->next_tick;
    t->sleep_gen++;
    sim_block(s, t, PLAT_TS_OTHER);
    sim_at(s, at, SIM_IT_SLEEP, t->idx, t->sleep_gen);
}

void sim_set_prio(sim_t *s, sim_thread_t *t, int32_t prio, int by_bd)
{
    int32_t old = t->real_prio;
    if (prio < 0)
        prio = 0;
    if (prio > SIM_PRIO_MAX)
        prio = SIM_PRIO_MAX;
    t->real_prio = prio;
    if (prio != old)
        t->real_since_ns = s->now;
    s->dirty = s->prio_dirty = 1;
    if (s->hooks.prio_set)
        s->hooks.prio_set(s, t, old, prio, by_bd, s->hooks.arg);
}

void sim_set_sporadic(sim_t *s, sim_thread_t *t, int32_t hi, int32_t lo,
                      int64_t budget_ns, int64_t period_ns)
{
    int32_t old = t->real_prio;
    t->policy = SIM_SCHED_SPORADIC;
    t->real_prio = hi;
    t->sp_lo = lo;
    t->sp_budget = budget_ns;
    t->sp_period = period_ns > 0 ? period_ns : s->tick_ns;
    t->sp_used = 0;
    t->sp_low = 0;
    t->sp_next = s->now + t->sp_period;
    if (hi != old)
        t->real_since_ns = s->now;
    s->dirty = s->prio_dirty = 1;
}

/* ---- scheduling ---- */

static int better(const sim_thread_t *a, const sim_thread_t *b)
{
    return !b || a->prio > b->prio || (a->prio == b->prio && a->seq < b->seq);
}

/* Per CPU the best READY thread its runmask allows: pick the best thread
 * overall that still has a free CPU, give it its current CPU if free (no
 * needless migration), repeat. */
static void resched(sim_t *s)
{
    if (s->prio_dirty)
        sim_msg_update_prios(s);
    if (!s->dirty)
        return;
    s->dirty = 0;
    sim_thread_t *pick[SIM_MAX_CPUS] = { NULL };
    uint32_t freemask = (1U << s->ncpus) - 1;
    for (int round = 0; round < s->ncpus && freemask; round++) {
        sim_thread_t *best = NULL;
        for (int32_t i = 0; i < s->nlive; i++) {
            sim_thread_t *t = &s->th[s->live[i]];
            if (t->state != PLAT_TS_RUNNING && t->state != PLAT_TS_READY)
                continue;
            if (!(t->runmask & freemask) || !better(t, best))
                continue;
            int taken = 0;
            for (int c = 0; c < s->ncpus; c++)
                if (pick[c] == t)
                    taken = 1;
            if (!taken)
                best = t;
        }
        if (!best)
            break;
        int cpu = -1;
        if (best->cpu >= 0 && (freemask & (1U << best->cpu)))
            cpu = best->cpu;
        else
            for (int c = 0; c < s->ncpus; c++)
                if ((best->runmask & freemask) & (1U << c)) {
                    cpu = c;
                    break;
                }
        pick[cpu] = best;
        freemask &= ~(1U << cpu);
    }
    for (int c = 0; c < s->ncpus; c++) {
        sim_thread_t *old = s->running[c];
        if (old && old != pick[c]) {
            int kept = 0;
            for (int d = 0; d < s->ncpus; d++)
                if (pick[d] == old)
                    kept = 1;
            if (!kept && old->state == PLAT_TS_RUNNING)
                old->state = PLAT_TS_READY;   /* preempted: keeps its seq, so its place at the head */
            old->cpu = -1;
        }
    }
    for (int c = 0; c < s->ncpus; c++) {
        s->running[c] = pick[c];
        if (pick[c]) {
            pick[c]->state = PLAT_TS_RUNNING;
            pick[c]->cpu = c;
        }
    }
}

static void account(sim_t *s, sim_thread_t *t, int64_t dt)
{
    t->cpu_ns += dt;
    t->work_ns -= dt;
    sim_proc_t *p = sim_proc(s, t->pid);
    if (p) {
        p->cpu_ns += dt;
        if (s->hi_prio > 0 && t->prio >= s->hi_prio && t->cpu >= 0 && (s->hi_mask & (1U << t->cpu)))
            p->hi_cpu_ns += dt;
    }
    if (t->policy == SIM_SCHED_SPORADIC && !t->sp_low)
        t->sp_used += dt;
}

static void tick(sim_t *s)
{
    for (int32_t i = 0; i < s->nlive; i++) {
        sim_thread_t *t = &s->th[s->live[i]];
        if (t->policy != SIM_SCHED_SPORADIC)
            continue;
        int low = t->sp_low;
        if (s->now >= t->sp_next) {
            t->sp_used = 0;
            while (t->sp_next <= s->now)
                t->sp_next += t->sp_period;
        }
        t->sp_low = t->sp_used >= t->sp_budget;
        if (t->sp_low != low)
            s->prio_dirty = 1;
    }
    sim_bd_tick(s);
    while (s->nitems > 0 && s->items[0].time <= s->now) {
        sim_item_t it = pop_item(s);
        switch (it.kind) {
        case SIM_IT_SLEEP: {
            sim_thread_t *t = &s->th[it.a];
            if (t->alive && t->sleep_gen == it.gen && t->state == PLAT_TS_OTHER)
                sim_make_ready(s, t);
            break;
        }
        case SIM_IT_KILL:
            kill_tree(s, it.a, 0);
            break;
        default:
            sim_bd_item(s, &it);
            break;
        }
    }
    if (s->hooks.tick)
        s->hooks.tick(s, s->hooks.arg);
    s->dirty = 1;
}

/* One step of the node; see the file comment. */
static void advance(sim_t *s, int64_t limit)
{
    resched(s);
    for (int c = 0; c < s->ncpus; c++) {
        sim_thread_t *t = s->running[c];
        if (!t || t->work_ns > 0 || t->busy)
            continue;
        int64_t before = s->now;
        t->step(s, t);
        s->dirty = 1;
        /* A step must spend time, block or exit; one that does none of
         * these would spin the loop forever at one instant. */
        if (t->alive && t->state == PLAT_TS_RUNNING && t->work_ns <= 0 && !t->busy &&
            s->now == before && t->kind != SIM_TK_BUDGETD) {
            s->errors++;
            sim_block(s, t, PLAT_TS_OTHER);
        }
        return;
    }
    int64_t next = s->next_tick < limit ? s->next_tick : limit;
    for (int c = 0; c < s->ncpus; c++) {
        sim_thread_t *t = s->running[c];
        if (t && t->work_ns > 0 && s->now + t->work_ns < next)
            next = s->now + t->work_ns;
    }
    int64_t dt = next - s->now;
    if (dt > 0)
        for (int c = 0; c < s->ncpus; c++)
            if (s->running[c] && s->running[c]->work_ns > 0)
                account(s, s->running[c], dt);
    if (next > s->now)
        s->now = next;
    if (s->now >= s->next_tick) {
        s->next_tick += s->tick_ns;
        tick(s);
    }
}

void sim_run_until(sim_t *s, int64_t abs_ns)
{
    while (s->now < abs_ns)
        advance(s, abs_ns);
}

void sim_burn(sim_t *s, sim_thread_t *t, int64_t ns)
{
    if (ns <= 0 || !t->alive)
        return;
    t->work_ns = ns;
    t->busy = 1;
    while (t->work_ns > 0 && t->alive)
        advance(s, INT64_MAX);
    t->work_ns = 0;
    t->busy = 0;
}

/* ---- the protected loop ---- */

static sim_rec_t *loop_rec(sim_t *s)
{
    if (s->loop.nrecs == s->loop.cap) {
        int32_t cap = s->loop.cap ? s->loop.cap * 2 : 1024;
        sim_rec_t *n = realloc(s->loop.recs, (size_t)cap * sizeof *n);
        if (!n) {
            s->errors++;
            return NULL;
        }
        s->loop.recs = n;
        s->loop.cap = cap;
    }
    sim_rec_t *r = &s->loop.recs[s->loop.nrecs++];
    memset(r, 0, sizeof *r);
    return r;
}

/* phase 0: wait for release k; 1: woken for it; 2: its work is running. */
static void loop_step(sim_t *s, sim_thread_t *t)
{
    if (t->phase == 2) {
        sim_rec_t *r = &s->loop.recs[s->loop.nrecs - 1];
        r->end_ns = s->now;
        r->response_ns = r->end_ns - r->release_ns;
        r->miss = r->response_ns > s->loop.period;
        s->loop.k++;
        t->phase = 0;
    }
    int64_t rel = s->loop.first + s->loop.k * s->loop.period;
    if (t->phase == 0 && s->now < rel) {
        t->phase = 1;
        sim_sleep_until(s, t, rel);
        return;
    }
    /* Woken, or the release is already past (an absolute sleep in the
     * past returns at once): this is the first instant the body runs. */
    sim_rec_t *r = loop_rec(s);
    if (!r) {
        sim_block(s, t, PLAT_TS_OTHER);
        return;
    }
    r->seq = s->loop.k;
    r->release_ns = rel;
    r->start_ns = s->now;
    r->end_ns = -1;
    r->delay_ns = s->now - rel;
    r->response_ns = -1;
    t->phase = 2;
    sim_spin(s, t, s->loop.work);
}

int sim_loop_start(sim_t *s, int32_t prio, uint32_t runmask, int64_t period_ns,
                   int64_t work_ns, int64_t first_ns)
{
    if (period_ns <= 0 || work_ns <= 0 || first_ns < 0)
        return EINVAL;
    int32_t pid = sim_proc_new(s, 0, "loop", runmask);
    if (pid < 0)
        return ENOSPC;
    sim_thread_t *t = sim_thread_new(s, pid, prio, runmask, SIM_TK_LOOP, loop_step, NULL);
    if (!t)
        return ENOSPC;
    s->loop.present = 1;
    s->loop.tidx = t->idx;
    s->loop.period = period_ns;
    s->loop.work = work_ns;
    s->loop.first = first_ns;
    return 0;
}

void sim_loop_finish(sim_t *s)
{
    if (!s->loop.present || s->loop.finished)
        return;
    s->loop.finished = 1;
    sim_thread_t *t = &s->th[s->loop.tidx];
    if (t->phase == 2) {
        /* started, not finished: a miss once its deadline has passed */
        sim_rec_t *r = &s->loop.recs[s->loop.nrecs - 1];
        if (s->now - r->release_ns > s->loop.period) {
            r->response_ns = s->now - r->release_ns;
            r->miss = 1;
            s->loop.k++;
        } else {
            s->loop.nrecs--;
        }
    }
    /* never started although the deadline passed: lower bounds */
    for (;;) {
        int64_t rel = s->loop.first + s->loop.k * s->loop.period;
        if (rel + s->loop.period >= s->now)
            break;
        sim_rec_t *r = loop_rec(s);
        if (!r)
            break;
        r->seq = s->loop.k++;
        r->release_ns = rel;
        r->start_ns = r->end_ns = -1;
        r->delay_ns = r->response_ns = s->now - rel;
        r->miss = 1;
    }
}

int sim_loop_csv(const sim_t *s, FILE *f)
{
    if (fprintf(f, "seq,release_ns,start_ns,end_ns,delay_ns,response_ns,miss\n") < 0)
        return EIO;
    for (int32_t i = 0; i < s->loop.nrecs; i++) {
        const sim_rec_t *r = &s->loop.recs[i];
        if (fprintf(f, "%lld,%lld,%lld,%lld,%lld,%lld,%d\n", (long long)r->seq,
                    (long long)r->release_ns, (long long)r->start_ns, (long long)r->end_ns,
                    (long long)r->delay_ns, (long long)r->response_ns, r->miss) < 0)
            return EIO;
    }
    return 0;
}
