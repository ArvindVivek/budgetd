/* group.c - the portable core: groups, accounting, the state machine (design
 * section 4), sender demotion (section 6) and journal replay (section 13).
 * See core.h for the contract and the event lines. */
#include "core.h"
#include "fmt.h"
#include "journal.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Threads read from one process per walk. Demotion acts on a copy, never
 * inside the platform's enumeration callback, so the platform is free to
 * hold procfs state open during the walk. 1024 is far above the 8 to 16
 * threads a demo process has; a larger process is walked only this far. */
#define CORE_MAX_THREADS 1024

/* Group token = slot | generation << 8. Slots fit in 8 bits (16 groups) and
 * the generation keeps the token a positive int32_t. */
#define TOKEN_SLOT_BITS 8
#define TOKEN_GEN_MASK  0x7fffffU

typedef struct {
    int32_t       pid;
    uint32_t      kind;      /* budget_member_kind_t */
    uint64_t      start_ns;  /* identity against pid reuse */
    int32_t       cookie;
    plat_timer_t *timer;     /* NULL when polled */
    int           polled;
    int           dead;      /* threads() said ESRCH; removed after the walk */
    int64_t       baseline;  /* clock at window start (or at join) */
    int64_t       last_cpu;  /* last clock read, kept for a member that dies */
} member_t;

/* One lowered thread, the in-memory mirror of its journal record. */
typedef struct {
    int32_t  pid;
    int32_t  tid;
    int32_t  saved_prio;
    int32_t  bg_prio;
    uint64_t proc_start_ns;
    int      gslot;          /* owning group: the one that restores it */
} dem_t;

typedef struct {
    int                live;
    uint32_t           gen;
    budget_group_cfg_t cfg;
    budget_group_cfg_t next;       /* a modify waiting for the next window */
    int                has_next;
    uint32_t           state;
    member_t           m[BUDGET_MAX_MEMBERS];
    int                nm;
    int                npoll;      /* members whose clock gave EAGAIN */
    uint64_t           windows, exhausted, demotions, escapes;
    int64_t            last_window_ns, max_overshoot_ns, max_reaction_ns;
    int64_t            planned;    /* next window edge */
    int64_t            gone_ns;    /* CPU this window of members that left */
    int                exhausted_now;
    int                cancelled;  /* bankrupt=cancel fired: Bc is 0 until restart */
    int64_t            hold_start; /* a server group holds its senders low since, 0 = no */
    int64_t            idle_since; /* its servers have been idle since, 0 = busy */
    int64_t            poll_planned; /* the tick the next POLL pulse was asked for, 0 = none */
    uint64_t           holds;      /* times the senders were held at a window edge */
    int64_t            held_ns;    /* total time senders were held past a window edge */
} group_t;

struct budget_core {
    const plat_ops_t *p;
    core_opts_t       o;
    int               locked;
    group_t           g[BUDGET_MAX_GROUPS];
    int               order[BUDGET_MAX_GROUPS];  /* slots in creation order */
    int               ngroups;
    int32_t           next_cookie;
    dem_t             dem[JOURNAL_SLOTS];
    int               ndem;
    plat_thread_t     th[CORE_MAX_THREADS];
    int               nth;
    /* One process's thread list and identity, read once per entry into the
     * core (a pulse, a command) and reused by the lookups of that one call.
     * Restoring N threads used to read the whole list for each of them,
     * N * N thread reads and N opens: with 250 threads that took 55 ms
     * every window and starved the protected loop (design 11, m04). */
    plat_thread_t     tc[CORE_MAX_THREADS];
    int               ntc;
    int32_t           tc_pid;     /* 0: nothing cached */
    plat_proc_t       pi;
    int32_t           pi_pid;     /* 0: nothing cached */
    int8_t            busy[BUDGET_MAX_GROUPS];   /* server_busy per group slot this call, -1 unknown */
};

/* Forget what was read: call at every entry into the core. */
static void cache_drop(budget_core_t *c)
{
    c->tc_pid = 0;
    c->pi_pid = 0;
    memset(c->busy, -1, sizeof c->busy);
}

/* ---- small helpers ---- */

static int64_t now(const budget_core_t *c)
{
    return c->p->now_ns(c->p->ctx);
}

static long long us(int64_t ns)
{
    return (long long)(ns / 1000);
}

static int slot_of(const budget_core_t *c, const group_t *g)
{
    return (int)(g - c->g);
}

static int32_t token(const budget_core_t *c, const group_t *g)
{
    return (int32_t)((uint32_t)slot_of(c, g) | (g->gen << TOKEN_SLOT_BITS));
}

static group_t *by_token(budget_core_t *c, int32_t v)
{
    if (v < 0)
        return NULL;
    uint32_t slot = (uint32_t)v & ((1U << TOKEN_SLOT_BITS) - 1);
    uint32_t gen = (uint32_t)v >> TOKEN_SLOT_BITS;
    if (slot >= BUDGET_MAX_GROUPS)
        return NULL;
    group_t *g = &c->g[slot];
    return g->live && g->gen == gen ? g : NULL;
}

#if defined(__GNUC__)
#define CORE_PRINTF(f, a) __attribute__((format(printf, f, a)))
#else
#define CORE_PRINTF(f, a)
#endif

static void emit(const budget_core_t *c, const char *group, const char *kind, const char *fmt, ...)
    CORE_PRINTF(4, 5);

static void emit(const budget_core_t *c, const char *group, const char *kind, const char *fmt, ...)
{
    char line[256];
    int n = snprintf(line, sizeof line, "t=%lld group=%s event=%s ",
                     (long long)now(c), group, kind);
    if (n < 0)
        return;
    if ((size_t)n < sizeof line) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(line + n, sizeof line - (size_t)n, fmt, ap);
        va_end(ap);
    }
    c->p->event(c->p->ctx, line);
}

static group_t *by_name(budget_core_t *c, const char *name)
{
    if (!name)
        return NULL;
    for (int k = 0; k < c->ngroups; k++) {
        group_t *g = &c->g[c->order[k]];
        if (strncmp(g->cfg.name, name, BUDGET_NAME_MAX + 1) == 0)
            return g;
    }
    return NULL;
}

static group_t *member_of(budget_core_t *c, int32_t pid, int *idx)
{
    for (int k = 0; k < c->ngroups; k++) {
        group_t *g = &c->g[c->order[k]];
        for (int i = 0; i < g->nm; i++)
            if (g->m[i].pid == pid) {
                if (idx)
                    *idx = i;
                return g;
            }
    }
    return NULL;
}

static int has_server(const group_t *g)
{
    for (int i = 0; i < g->nm; i++)
        if (g->m[i].kind == BUDGET_MEMBER_SERVER)
            return 1;
    return 0;
}

static int64_t crit(const group_t *g)
{
    return g->cancelled ? 0 : g->cfg.critical_ns;
}

/* The used total the group must stay under in its current state. */
static int64_t limit(const group_t *g)
{
    return g->state == BUDGET_ST_CRITICAL ? g->cfg.budget_ns + crit(g) : g->cfg.budget_ns;
}

/* ---- clocks ---- */

static int64_t member_cpu(const budget_core_t *c, const member_t *m)
{
    int64_t v;
    if (c->p->proc_cpu_ns(c->p->ctx, m->pid, &v) != 0)
        return m->last_cpu;
    return v;
}

static int64_t delta(int64_t cpu, int64_t base)
{
    return cpu > base ? cpu - base : 0;
}

static int64_t peek_used(const budget_core_t *c, const group_t *g)
{
    int64_t u = g->gone_ns;
    for (int i = 0; i < g->nm; i++)
        u += delta(member_cpu(c, &g->m[i]), g->m[i].baseline);
    return u;
}

static int64_t read_used(budget_core_t *c, group_t *g)
{
    int64_t u = g->gone_ns;
    for (int i = 0; i < g->nm; i++) {
        g->m[i].last_cpu = member_cpu(c, &g->m[i]);
        u += delta(g->m[i].last_cpu, g->m[i].baseline);
    }
    return u;
}

/* ---- threads ---- */

static int collect_cb(void *arg, const plat_thread_t *t)
{
    budget_core_t *c = arg;
    if (c->nth >= CORE_MAX_THREADS)
        return 1;
    c->th[c->nth++] = *t;
    return 0;
}

static int collect(budget_core_t *c, int32_t pid)
{
    c->nth = 0;
    return c->p->threads(c->p->ctx, pid, collect_cb, c);
}

static int cache_cb(void *arg, const plat_thread_t *t)
{
    budget_core_t *c = arg;
    if (c->ntc >= CORE_MAX_THREADS)
        return 1;
    c->tc[c->ntc++] = *t;
    return 0;
}

static int thread_of(budget_core_t *c, int32_t pid, int32_t tid, plat_thread_t *out)
{
    if (c->p->thread_info)
        return c->p->thread_info(c->p->ctx, pid, tid, out);
    if (c->tc_pid != pid) {
        c->tc_pid = 0;
        c->ntc = 0;
        int err = c->p->threads(c->p->ctx, pid, cache_cb, c);
        if (err)
            return err;
        c->tc_pid = pid;
    }
    for (int i = 0; i < c->ntc; i++)
        if (c->tc[i].tid == tid) {
            *out = c->tc[i];
            return 0;
        }
    return ESRCH;
}

/* proc_info with the same once-per-call memory. */
static int proc_of(budget_core_t *c, int32_t pid, plat_proc_t *out)
{
    if (c->pi_pid != pid) {
        int err = c->p->proc_info(c->p->ctx, pid, &c->pi);
        if (err) {
            c->pi_pid = 0;
            return err;
        }
        c->pi_pid = pid;
    }
    *out = c->pi;
    return 0;
}

/* set_prio that keeps the cached thread list true. */
static int set_prio(budget_core_t *c, int32_t pid, int32_t tid, int32_t prio)
{
    int err = c->p->set_prio(c->p->ctx, pid, tid, prio);
    if (!err && c->tc_pid == pid)
        for (int i = 0; i < c->ntc; i++)
            if (c->tc[i].tid == tid) {
                c->tc[i].prio = prio;
                c->tc[i].real_prio = prio;
            }
    return err;
}

static dem_t *dem_find(budget_core_t *c, int32_t pid, int32_t tid)
{
    for (int i = 0; i < c->ndem; i++)
        if (c->dem[i].pid == pid && c->dem[i].tid == tid)
            return &c->dem[i];
    return NULL;
}

static void dem_drop(budget_core_t *c, int i)
{
    c->p->journal_del(c->p->ctx, c->dem[i].pid, c->dem[i].tid);
    c->dem[i] = c->dem[--c->ndem];
}

/* Put one lowered thread back, but only if it is the same process and the
 * thread is still where budgetd left it (design 4, Restore). */
static int restore_one(budget_core_t *c, const dem_t *d)
{
    plat_proc_t pi;
    plat_thread_t t;
    int idx;
    group_t *own = member_of(c, d->pid, &idx);
    if (own) {
        /* Still the member that was lowered: procmgr death and pid-reuse
         * events keep the member list true, so /proc is not read here. */
        if (own->m[idx].start_ns != d->proc_start_ns)
            return 0;
    } else if (proc_of(c, d->pid, &pi) != 0 || pi.start_ns != d->proc_start_ns) {
        return 0;
    }
    if (thread_of(c, d->pid, d->tid, &t) != 0 || t.real_prio != d->bg_prio)
        return 0;
    return set_prio(c, d->pid, d->tid, d->saved_prio) == 0;
}

/* Lower one thread of member m to g's bg_prio. Returns 1 if it was lowered.
 * The journal record goes first, so a crash can never leave a thread
 * lowered without a record; a failed journal write skips the thread. */
static int demote_one(budget_core_t *c, group_t *g, const member_t *m, const plat_thread_t *t)
{
    int32_t bg = g->cfg.bg_prio;
    int gslot = slot_of(c, g);
    if (t->real_prio <= bg)
        return 0;
    dem_t *d = dem_find(c, m->pid, t->tid);
    int added = 0;
    if (d && d->gslot != gslot)
        return 0;   /* another group lowered it and will restore it */
    if (!d) {
        if (c->ndem >= JOURNAL_SLOTS)
            return 0;
        plat_jrec_t rec;
        memset(&rec, 0, sizeof rec);
        rec.pid = m->pid;
        rec.tid = t->tid;
        rec.saved_prio = t->real_prio;
        rec.bg_prio = bg;
        rec.proc_start_ns = m->start_ns;
        memcpy(rec.group, g->cfg.name, sizeof rec.group);
        if (c->p->journal_put(c->p->ctx, &rec) != 0)
            return 0;
        d = &c->dem[c->ndem++];
        d->pid = m->pid;
        d->tid = t->tid;
        d->saved_prio = t->real_prio;
        d->bg_prio = bg;
        d->proc_start_ns = m->start_ns;
        d->gslot = gslot;
        added = 1;
    }
    /* An existing record of this group means the thread escaped and is
     * lowered again; its first saved priority is the one to restore. */
    if (set_prio(c, m->pid, t->tid, bg) != 0) {
        if (added)
            dem_drop(c, c->ndem - 1);
        return 0;
    }
    g->demotions++;
    return 1;
}

/* Lower every thread of m above bg_prio (and below `below` when nonzero).
 * With `escape`, each one is an escape found by a rescan. */
static int demote_member(budget_core_t *c, group_t *g, member_t *m, int32_t below, int escape)
{
    int err = collect(c, m->pid);
    if (err == ESRCH)
        m->dead = 1;
    if (err)
        return 0;
    int n = 0;
    for (int i = 0; i < c->nth; i++) {
        const plat_thread_t *t = &c->th[i];
        if (below && t->real_prio >= below)
            continue;
        int32_t was = t->real_prio;
        if (demote_one(c, g, m, t)) {
            n++;
            if (escape) {
                g->escapes++;
                emit(c, g->cfg.name, "escape", "pid=%d tid=%d prio=%d",
                     (int)m->pid, (int)t->tid, (int)was);
            }
        }
    }
    return n;
}

/* 1 if g lowers the members of every other group while it is exhausted. */
static int holds_senders(const group_t *g)
{
    return g->cfg.demote_senders && has_server(g);
}

/* Design 6, arm (c): any thread of any other group's member can lend one of
 * g's servers its priority by sending to it, so while g is exhausted they
 * are all lowered to g's bg_prio and restored at g's window.
 *
 * Until 2026-11-30 only the threads SEND- or REPLY-blocked on the server at
 * that instant were lowered. A thread that was READY then (just replied to,
 * waiting for the CPU) sent a moment later at its full priority and the
 * server ran above the loop until the next rescan, in every window (design
 * 6.1, red-team program m08). No walk can tell who will send next, so every
 * capped thread is treated as a sender. Only group members are walked: a
 * process in no group is never touched. */
static int demote_senders(budget_core_t *c, group_t *g, int escape)
{
    if (!holds_senders(g))
        return 0;
    int n = 0;
    for (int k = 0; k < c->ngroups; k++) {
        group_t *h = &c->g[c->order[k]];
        if (h == g)
            continue;   /* g's own members were lowered by demote_member */
        for (int i = 0; i < h->nm; i++)
            n += demote_member(c, g, &h->m[i], 0, escape);
    }
    return n;
}

/* Records of g that lower threads of other groups (senders), not g's own. */
static int sender_records(budget_core_t *c, const group_t *g)
{
    int n = 0, gslot = slot_of(c, g);
    for (int i = 0; i < c->ndem; i++)
        if (c->dem[i].gslot == gslot && member_of(c, c->dem[i].pid, NULL) != g)
            n++;
    return n;
}

/* 1 while g, a server group that holds its senders, has them lowered past its
 * window edge because a server is mid-message (design 6.2). */
static int is_holding(budget_core_t *c, const group_t *g)
{
    return holds_senders(g) && g->state != BUDGET_ST_DEMOTED && g->hold_start != 0 &&
           sender_records(c, g) > 0;
}

/* 1 if a thread of one of g's servers is working on a message: RUNNING or
 * READY (it has a message in hand), or REPLY-blocked (it waits on something
 * downstream with one in hand). A server thread blocked in RECEIVE is idle. */
static int server_busy(budget_core_t *c, const group_t *g)
{
    for (int i = 0; i < g->nm; i++) {
        if (g->m[i].kind != BUDGET_MEMBER_SERVER || collect(c, g->m[i].pid) != 0)
            continue;
        for (int j = 0; j < c->nth; j++) {
            int32_t st = c->th[j].state;
            if (st == PLAT_TS_RUNNING || st == PLAT_TS_READY || st == PLAT_TS_REPLY)
                return 1;
        }
    }
    return 0;
}

static int64_t next_tick(const budget_core_t *c, int64_t t);

/* server_busy, sampled once per entry into the core. */
static int busy_of(budget_core_t *c, const group_t *g)
{
    int8_t *b = &c->busy[slot_of(c, g)];
    if (*b < 0)
        *b = (int8_t)server_busy(c, g);
    return *b;
}

/* g starts holding the senders it has lowered (or keeps holding them). */
static void begin_hold(budget_core_t *c, group_t *g)
{
    if (!g->hold_start) {
        g->hold_start = now(c) ? now(c) : 1;
        g->holds++;
        emit(c, g->cfg.name, "hold", "senders=%d", sender_records(c, g));
    }
    c->p->wake_at(c->p->ctx, BUDGET_PULSE_RESCAN, token(c, g), next_tick(c, now(c)));
}

/* The group, other than g, that still needs the thread of record d low: its
 * own group if that one is exhausted, or an exhausted group that holds
 * senders (or still holds them past its window edge). NULL if nobody does and
 * g may restore it. Without this, two groups whose windows are out of phase
 * would undo each other: the first window edge would put a thread back while
 * the other group still counts on it staying low. */
static group_t *held_by(budget_core_t *c, const group_t *g, const dem_t *d)
{
    group_t *own = member_of(c, d->pid, NULL);
    if (!own)
        return NULL;
    for (int k = 0; k < c->ngroups; k++) {
        group_t *h = &c->g[c->order[k]];
        if (h == g)
            continue;
        if (h->state == BUDGET_ST_DEMOTED && (h == own || holds_senders(h)))
            return h;
        if (h != own && (is_holding(c, h) || (holds_senders(h) && busy_of(c, h))))
            return h;
        if (h->state == BUDGET_ST_CRITICAL && h == own && d->saved_prio < h->cfg.critical_prio)
            return h;
    }
    return NULL;
}

/* g gives record i up. If another exhausted group still needs the thread
 * low, the record moves to that group (at that group's bg_prio) and 0 is
 * returned; otherwise the thread is restored, the record dropped, and the
 * result is 1 (restored) or -1 (the thread had changed, left alone). */
static int release_one(budget_core_t *c, group_t *g, int i)
{
    dem_t *d = &c->dem[i];
    group_t *h = held_by(c, g, d);
    if (h) {
        plat_thread_t t;
        int32_t bg = h->cfg.bg_prio;
        if (thread_of(c, d->pid, d->tid, &t) == 0 && t.real_prio == d->bg_prio) {
            plat_jrec_t rec;
            memset(&rec, 0, sizeof rec);
            rec.pid = d->pid;
            rec.tid = d->tid;
            rec.saved_prio = d->saved_prio;
            rec.bg_prio = bg;
            rec.proc_start_ns = d->proc_start_ns;
            memcpy(rec.group, h->cfg.name, sizeof rec.group);
            /* journal first, as in demote_one; on any failure the thread
             * simply stays where g left it, still below the loop */
            if (c->p->journal_put(c->p->ctx, &rec) == 0 &&
                (bg == d->bg_prio || set_prio(c, d->pid, d->tid, bg) == 0))
                d->bg_prio = bg;
            d->gslot = slot_of(c, h);
            if (holds_senders(h) && member_of(c, d->pid, NULL) != h && h->state != BUDGET_ST_DEMOTED)
                begin_hold(c, h);
            return 0;
        }
        /* gone, or it moved itself: nothing to hand over */
    }
    int ok = restore_one(c, d);
    dem_drop(c, i);
    return ok ? 1 : -1;
}

typedef struct {
    int32_t pid, tid, saved;
} rkey_t;

static int rkey_cmp(const void *a, const void *b)
{
    const rkey_t *x = a, *y = b;
    if (x->saved != y->saved)
        return x->saved > y->saved ? -1 : 1;
    if (x->pid != y->pid)
        return x->pid < y->pid ? -1 : 1;
    return x->tid < y->tid ? -1 : (x->tid > y->tid);
}

/* Release the records of g, highest saved priority first. Which threads are
 * released depends on `which`: 0 all, 1 only g's own members' threads, 2 only
 * senders (other groups' threads). The order matters on QNX: a sender that
 * sends while a server is busy with a lower-priority message raises the server
 * to its own priority for the rest of that message (probe D13), so the thread
 * that can lift it highest must already be running, and be served first, before
 * any lower one is put back. Counts go to *restored and *changed; records
 * handed to another group stay and are not counted. */
static void release_ordered(budget_core_t *c, group_t *g, int which, int *restored, int *changed)
{
    int gslot = slot_of(c, g);
    static rkey_t keys[JOURNAL_SLOTS];
    int n = 0;
    for (int i = 0; i < c->ndem && n < JOURNAL_SLOTS; i++) {
        const dem_t *d = &c->dem[i];
        if (d->gslot != gslot)
            continue;
        int sender = member_of(c, d->pid, NULL) != g;
        if ((which == 1 && sender) || (which == 2 && !sender))
            continue;
        keys[n].pid = d->pid;
        keys[n].tid = d->tid;
        keys[n].saved = d->saved_prio;
        n++;
    }
    qsort(keys, (size_t)n, sizeof keys[0], rkey_cmp);
    for (int k = 0; k < n; k++) {
        int i = 0;
        while (i < c->ndem && !(c->dem[i].pid == keys[k].pid && c->dem[i].tid == keys[k].tid))
            i++;
        if (i == c->ndem)
            continue;
        int r = release_one(c, g, i);
        if (r > 0)
            (*restored)++;
        else if (r < 0)
            (*changed)++;
    }
}

/* ---- members ---- */

static void arm_timers(budget_core_t *c, group_t *g, int64_t remaining)
{
    int n = 0;
    for (int i = 0; i < g->nm; i++)
        if (g->m[i].timer)
            n++;
    if (!n)
        return;
    /* The armed amounts never sum past `remaining`, so the group cannot pass
     * its limit by more than one tick plus reaction (design 4). */
    int64_t each = remaining / n;
    if (each < 1)
        each = 1;
    for (int i = 0; i < g->nm; i++)
        if (g->m[i].timer)
            c->p->cpu_timer_arm(c->p->ctx, g->m[i].timer, each);
}

/* Remove member idx. With `restore`, its lowered threads go back first
 * (leave, delete); otherwise they are forgotten (death, reuse). Every record
 * of the pid goes, whichever group made it, so a process that is in no group
 * any more is never left lowered. Returns how many threads were restored. */
static int remove_member(budget_core_t *c, group_t *g, int idx, const char *reason, int restore)
{
    member_t *m = &g->m[idx];
    int32_t pid = m->pid;
    int restored = 0;
    /* Keep the CPU it used this window. A dead or reused pid's clock is gone
     * or belongs to someone else, so use the last reading. */
    int64_t cpu = restore ? member_cpu(c, m) : m->last_cpu;
    g->gone_ns += delta(cpu, m->baseline);
    if (m->timer)
        c->p->cpu_timer_destroy(c->p->ctx, m->timer);
    if (m->polled)
        g->npoll--;
    for (int i = 0; i < c->ndem;) {
        if (c->dem[i].pid != pid) {
            i++;
            continue;
        }
        if (restore && restore_one(c, &c->dem[i]))
            restored++;
        dem_drop(c, i);
    }
    memmove(&g->m[idx], &g->m[idx + 1], (size_t)(g->nm - idx - 1) * sizeof g->m[0]);
    g->nm--;
    if (g->npoll == 0 && g->state == BUDGET_ST_POLL) {
        g->state = BUDGET_ST_ARMED;
        c->p->wake_cancel(c->p->ctx, BUDGET_PULSE_POLL, token(c, g));
    }
    if (reason)
        emit(c, g->cfg.name, "leave", "pid=%d restored=%d reason=%s", (int)pid, restored, reason);
    return restored;
}

static void reap_dead(budget_core_t *c)
{
    for (int k = 0; k < c->ngroups; k++) {
        group_t *g = &c->g[c->order[k]];
        for (int i = 0; i < g->nm;) {
            if (g->m[i].dead)
                remove_member(c, g, i, "death", 0);
            else
                i++;
        }
    }
}

/* ---- the state machine ---- */

static int64_t reaction(budget_core_t *c, group_t *g, int64_t t0)
{
    int64_t r = now(c) - t0;
    if (r > g->max_reaction_ns)
        g->max_reaction_ns = r;
    if (r > c->o.reaction_cap_ns)
        emit(c, g->cfg.name, "breach", "what=reaction reaction_us=%lld cap_us=%lld",
             us(r), us(c->o.reaction_cap_ns));
    return r;
}

static void go_critical(budget_core_t *c, group_t *g, int64_t used, int64_t t0)
{
    g->state = BUDGET_ST_CRITICAL;
    for (int i = 0; i < g->nm; i++)
        demote_member(c, g, &g->m[i], g->cfg.critical_prio, 0);
    reaction(c, g, t0);
    emit(c, g->cfg.name, "critical", "used_us=%lld", us(used));
    reap_dead(c);
}

static void apply_bankrupt(budget_core_t *c, group_t *g, int64_t used)
{
    switch (g->cfg.bankrupt) {
    case BUDGET_BANKRUPT_CANCEL:
        g->cancelled = 1;
        break;
    case BUDGET_BANKRUPT_KILL:
        for (int i = 0; i < g->nm; i++)
            c->p->kill_proc(c->p->ctx, g->m[i].pid);
        break;
    default:
        break;
    }
    emit(c, g->cfg.name, "bankrupt", "used_us=%lld action=%s", us(used),
         fmt_bankrupt_name(g->cfg.bankrupt));
}

static int64_t next_tick(const budget_core_t *c, int64_t t);

static void go_demoted(budget_core_t *c, group_t *g, int64_t used, int64_t t0, int bankrupt)
{
    int32_t tok = token(c, g);
    g->state = BUDGET_ST_DEMOTED;
    /* Senders first, then the group's own threads. A server that is serving a
     * message at its client's priority (30) and is lowered itself (to 5)
     * keeps running at 30 until it replies, even after every client has been
     * lowered: SchedGet right after the SchedSet said priority 5, current
     * priority 30, and still said so after all four clients were at 5 (guest,
     * attack x1, design 5.3.4). Lowering the clients first lets the server's
     * priority follow them down. */
    int senders = demote_senders(c, g, 0);
    int threads = 0;
    for (int i = 0; i < g->nm; i++)
        threads += demote_member(c, g, &g->m[i], 0, 0);
    int64_t r = reaction(c, g, t0);
    int64_t over = used - g->cfg.budget_ns - crit(g);
    if (over > g->max_overshoot_ns)
        g->max_overshoot_ns = over;
    if (!g->exhausted_now) {
        g->exhausted++;
        g->exhausted_now = 1;
    }
    c->p->wake_cancel(c->p->ctx, BUDGET_PULSE_POLL, tok);
    c->p->wake_at(c->p->ctx, BUDGET_PULSE_RESCAN, tok, next_tick(c, now(c)));
    /* How late the poll that found the exhaustion came after the tick it was
     * asked for; 0 when a CPU-time timer found it (-m timer). */
    int64_t pl = g->poll_planned && t0 > g->poll_planned ? t0 - g->poll_planned : 0;
    emit(c, g->cfg.name, "exhausted",
         "used_us=%lld overshoot_us=%lld reaction_us=%lld threads=%d senders=%d poll_late_us=%lld",
         us(used), us(over > 0 ? over : 0), us(r), threads, senders, us(pl));
    if (bankrupt)
        apply_bankrupt(c, g, used);
    reap_dead(c);
}

/* Ask for the next POLL pulse at the next tick and remember which tick, so
 * that a later exhaustion can say how late the pulse that found it came
 * (poll_late_us in the exhausted event, design 5.3.2). */
static void arm_poll(budget_core_t *c, group_t *g, int64_t from)
{
    g->poll_planned = next_tick(c, from);
    c->p->wake_at(c->p->ctx, BUDGET_PULSE_POLL, token(c, g), g->poll_planned);
}

/* Re-read the clocks and move ARMED/POLL -> CRITICAL -> DEMOTED as the
 * thresholds are passed; otherwise re-split what is left over the timers. */
static void evaluate(budget_core_t *c, group_t *g, int64_t t0)
{
    if (g->state == BUDGET_ST_DEMOTED)
        return;
    int64_t used = read_used(c, g);
    int64_t C = g->cfg.budget_ns;
    if (g->state != BUDGET_ST_CRITICAL && used >= C) {
        if (crit(g) == 0) {
            go_demoted(c, g, used, t0, 0);
            return;
        }
        go_critical(c, g, used, t0);
    }
    if (g->state == BUDGET_ST_CRITICAL && used >= C + crit(g)) {
        go_demoted(c, g, used, t0, 1);
        return;
    }
    arm_timers(c, g, limit(g) - used);
}

/* The first multiple of the tick after t. A poll asked for at "t + one tick"
 * would come two ticks later on QNX: a timer expires on the first tick at or
 * after its time, and t is always a little past a tick. Where the kernel's
 * ticks fall against multiples of the period is not fixed (probe D8), so the
 * QNX layer serves a poll or rescan entry at the tick pulse nearest to it,
 * not only at one strictly after it (design 5.3.2). */
static int64_t next_tick(const budget_core_t *c, int64_t t)
{
    return (t / c->o.tick_ns + 1) * c->o.tick_ns;
}

static int add_member(budget_core_t *c, group_t *g, const plat_proc_t *pi, uint32_t kind,
                      const char *how)
{
    member_t m;
    memset(&m, 0, sizeof m);
    m.pid = pi->pid;
    m.kind = kind;
    m.start_ns = pi->start_ns;
    if (c->next_cookie == INT32_MAX)
        c->next_cookie = 0;
    m.cookie = ++c->next_cookie;
    int64_t cpu;
    if (c->p->proc_cpu_ns(c->p->ctx, m.pid, &cpu) != 0)
        return ESRCH;
    int fallback = 0;
    if (!c->o.kernel_timer) {
        m.polled = 1;
    } else {
        int err = c->p->cpu_timer_create(c->p->ctx, m.pid, m.cookie, &m.timer);
        if (err == EAGAIN) {
            m.timer = NULL;
            m.polled = 1;
            fallback = 1;
        } else if (err) {
            return err;
        }
    }
    m.baseline = m.last_cpu = cpu;
    member_t *mp = &g->m[g->nm++];
    *mp = m;
    emit(c, g->cfg.name, "join", "pid=%d kind=%s", (int)m.pid, how);
    if (m.polled) {
        g->npoll++;
        if (fallback)
            emit(c, g->cfg.name, "poll", "pid=%d", (int)m.pid);
        if (g->state == BUDGET_ST_ARMED)
            g->state = BUDGET_ST_POLL;
        if (g->npoll == 1 && g->state != BUDGET_ST_DEMOTED)
            arm_poll(c, g, now(c));
    }
    if (g->state == BUDGET_ST_DEMOTED)
        demote_member(c, g, mp, 0, 0);
    else if (g->state == BUDGET_ST_CRITICAL)
        demote_member(c, g, mp, g->cfg.critical_prio, 0);
    /* A newcomer is a possible sender to every exhausted server group. */
    for (int k = 0; k < c->ngroups; k++) {
        group_t *h = &c->g[c->order[k]];
        if (h == g || !holds_senders(h))
            continue;
        if (h->state == BUDGET_ST_DEMOTED || h->hold_start != 0) {
            demote_member(c, h, mp, 0, 0);
        } else if (busy_of(c, h) && demote_member(c, h, mp, 0, 0) > 0) {
            begin_hold(c, h);   /* a server is mid-message: the newcomer stays low until it is idle */
        }
    }
    if (g->state != BUDGET_ST_DEMOTED)
        evaluate(c, g, now(c));   /* re-split the timers over one more member */
    reap_dead(c);
    return 0;
}

/* ---- pulses ---- */

static void end_hold(budget_core_t *c, group_t *g, int64_t t, int release);

static void on_window(budget_core_t *c, group_t *g)
{
    int32_t tok = token(c, g);
    int64_t t = now(c);
    if (t < g->planned)
        return;   /* a repeat of an edge already handled */
    int64_t late = t - g->planned;
    int stalled = late > c->o.tick_ns + c->o.reaction_cap_ns;
    int64_t used = read_used(c, g);
    int restored = 0, changed = 0;
    /* g is no longer exhausted, so no record released here can come back to
     * it through held_by of another group's release. */
    g->state = g->npoll ? BUDGET_ST_POLL : BUDGET_ST_ARMED;
    /* Design 6.2: a server group does not give its senders their priority back
     * while one of its servers is mid-message. The kernel raises a busy server
     * to the priority of any sender that queues behind it and never lowers it
     * again until the message ends (probe D13), so a sender restored here that
     * sent within the next tick would run the rest of the message above the
     * loop, however soon budgetd lowered it again. */
    int hold = holds_senders(g) && sender_records(c, g) > 0 && (g->hold_start != 0 || server_busy(c, g));
    release_ordered(c, g, hold ? 1 : 0, &restored, &changed);
    g->last_window_ns = used;
    g->windows++;
    if (g->has_next) {
        g->cfg = g->next;
        g->has_next = 0;
    }
    g->gone_ns = 0;
    g->exhausted_now = 0;
    for (int i = 0; i < g->nm; i++)
        g->m[i].baseline = g->m[i].last_cpu;
    c->p->wake_cancel(c->p->ctx, BUDGET_PULSE_RESCAN, tok);
    int held = hold ? sender_records(c, g) : 0;
    if (held > 0) {
        begin_hold(c, g);
    } else if (g->hold_start) {
        end_hold(c, g, t, 0);
    }
    arm_timers(c, g, g->cfg.budget_ns);
    if (g->npoll)
        arm_poll(c, g, t);
    int64_t W = g->cfg.window_ns;
    g->planned += W;
    if (g->planned <= t)   /* skip the whole windows a stall swallowed */
        g->planned += ((t - g->planned) / W + 1) * W;
    c->p->wake_at(c->p->ctx, BUDGET_PULSE_WINDOW, tok, g->planned);
    emit(c, g->cfg.name, "window", "used_us=%lld restored=%d stalled=%d late_us=%lld changed=%d held=%d",
         us(used), restored, stalled, us(late), changed, held);
    reap_dead(c);
}

/* g stops holding its senders. With `release`, the ones still recorded for g
 * are restored (or handed on, as at any window edge). */
static void end_hold(budget_core_t *c, group_t *g, int64_t t, int release)
{
    int restored = 0, changed = 0;
    if (release)
        release_ordered(c, g, 2, &restored, &changed);
    g->held_ns += t - g->hold_start;
    emit(c, g->cfg.name, "unhold", "held_us=%lld restored=%d", us(t - g->hold_start), restored);
    g->hold_start = 0;
    g->idle_since = 0;
}

static void on_rescan(budget_core_t *c, group_t *g)
{
    int demoted = g->state == BUDGET_ST_DEMOTED;
    int holding = !demoted && g->hold_start != 0;
    if (!demoted && !holding)
        return;
    int64_t t0 = now(c);
    int n = demote_senders(c, g, 1);   /* senders first: see go_demoted */
    for (int i = 0; demoted && i < g->nm; i++)
        n += demote_member(c, g, &g->m[i], 0, 1);
    if (n)
        reaction(c, g, t0);
    if (holding) {
        /* Released only after the servers have been idle for a whole window:
         * one idle sample says nothing about the next tick, and a flood with
         * gaps would otherwise be let go at every gap. */
        int64_t t1 = now(c);
        if (server_busy(c, g)) {
            g->idle_since = 0;
        } else if (!g->idle_since) {
            g->idle_since = t1 ? t1 : 1;
        }
        if (g->idle_since && t1 - g->idle_since >= g->cfg.window_ns) {
            end_hold(c, g, t1, 1);
            holding = 0;
        }
    }
    if (demoted || holding)
        c->p->wake_at(c->p->ctx, BUDGET_PULSE_RESCAN, token(c, g), next_tick(c, now(c)));
    reap_dead(c);
}

static void on_poll(budget_core_t *c, group_t *g)
{
    if (!g->npoll || g->state == BUDGET_ST_DEMOTED)
        return;
    evaluate(c, g, now(c));
    if (g->npoll && g->state != BUDGET_ST_DEMOTED)
        arm_poll(c, g, now(c));
}

static void on_exhausted(budget_core_t *c, int32_t cookie)
{
    for (int k = 0; k < c->ngroups; k++) {
        group_t *g = &c->g[c->order[k]];
        for (int i = 0; i < g->nm; i++)
            if (g->m[i].cookie == cookie) {
                evaluate(c, g, now(c));
                return;
            }
    }
}

static void on_proc(budget_core_t *c, int32_t pid)
{
    if (pid <= 0)
        return;
    plat_proc_t pi;
    int err = c->p->proc_info(c->p->ctx, pid, &pi);
    int idx;
    group_t *g = member_of(c, pid, &idx);
    if (g) {
        if (err) {
            remove_member(c, g, idx, "death", 0);
            return;
        }
        if (pi.start_ns == g->m[idx].start_ns)
            return;
        /* Same pid, new process: the old member is gone, and the new one
         * may still be a child of some member. */
        remove_member(c, g, idx, "reuse", 0);
    }
    if (err)
        return;
    group_t *pg = member_of(c, pi.parent, NULL);
    if (!pg || pg->nm >= BUDGET_MAX_MEMBERS)
        return;
    add_member(c, pg, &pi, BUDGET_MEMBER_PROCESS, "child");
}

int core_pulse(budget_core_t *c, int32_t code, int32_t value)
{
    if (!c)
        return EINVAL;
    cache_drop(c);
    group_t *g;
    switch (code) {
    case BUDGET_PULSE_EXHAUSTED:
        on_exhausted(c, value);
        break;
    case BUDGET_PULSE_WINDOW:
        if ((g = by_token(c, value)))
            on_window(c, g);
        break;
    case BUDGET_PULSE_PROC:
        on_proc(c, value);
        break;
    case BUDGET_PULSE_RESCAN:
        if ((g = by_token(c, value)))
            on_rescan(c, g);
        break;
    case BUDGET_PULSE_POLL:
        if ((g = by_token(c, value)))
            on_poll(c, g);
        break;
    default:
        break;
    }
    return 0;
}

/* ---- lifecycle ---- */

budget_core_t *core_new(const plat_ops_t *plat, const core_opts_t *opts)
{
    if (!plat || !opts)
        return NULL;
    budget_core_t *c = calloc(1, sizeof *c);
    if (!c)
        return NULL;
    c->p = plat;
    c->o = *opts;
    return c;
}

void core_free(budget_core_t *c)
{
    if (!c)
        return;
    /* Lowered threads stay lowered and journaled: the next budgetd replays
     * them (design 13). Only the platform's timers are released. */
    for (int k = 0; k < c->ngroups; k++) {
        group_t *g = &c->g[c->order[k]];
        for (int i = 0; i < g->nm; i++)
            if (g->m[i].timer)
                c->p->cpu_timer_destroy(c->p->ctx, g->m[i].timer);
    }
    free(c);
}

typedef struct {
    budget_core_t *c;
    int            restored, skipped;
} replay_t;

static int replay_cb(void *arg, const plat_jrec_t *rec)
{
    replay_t *r = arg;
    const plat_ops_t *p = r->c->p;
    plat_proc_t pi;
    plat_thread_t t;
    if (p->proc_info(p->ctx, rec->pid, &pi) == 0 && pi.start_ns == rec->proc_start_ns &&
        thread_of(r->c, rec->pid, rec->tid, &t) == 0 && t.real_prio == rec->bg_prio &&
        p->set_prio(p->ctx, rec->pid, rec->tid, rec->saved_prio) == 0)
        r->restored++;
    else
        r->skipped++;
    return 0;
}

int core_start(budget_core_t *c)
{
    if (!c)
        return EINVAL;
    cache_drop(c);
    replay_t r = { c, 0, 0 };
    int err = c->p->journal_each(c->p->ctx, replay_cb, &r);
    if (!err)
        err = c->p->journal_clear(c->p->ctx);
    emit(c, "-", "replay", "restored=%d skipped=%d", r.restored, r.skipped);
    return err;
}

/* ---- configuration and admission ---- */

int core_check_cfg(const budget_group_cfg_t *cfg, const core_opts_t *opts)
{
    if (!cfg)
        return EINVAL;
    size_t len = 0;
    while (len < sizeof cfg->name && cfg->name[len])
        len++;
    if (len == 0 || len > BUDGET_NAME_MAX)
        return EINVAL;
    for (size_t i = 0; i < len; i++) {
        char ch = cfg->name[i];
        int ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                 (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        if (!ok)
            return EINVAL;
    }
    if (cfg->window_ns < BUDGET_WINDOW_MIN_NS || cfg->window_ns > BUDGET_WINDOW_MAX_NS)
        return EINVAL;
    if (cfg->budget_ns <= 0 || cfg->critical_ns < 0)
        return EINVAL;
    /* Written as a subtraction so huge inputs cannot overflow the sum. */
    if (cfg->budget_ns >= cfg->window_ns || cfg->critical_ns >= cfg->window_ns - cfg->budget_ns)
        return EINVAL;
    if (cfg->critical_ns > 0 && cfg->critical_prio == 0)
        return EINVAL;
    if (cfg->bg_prio < 1 || cfg->bg_prio > 62)
        return EINVAL;
    if (cfg->critical_prio != 0 && (cfg->critical_prio <= cfg->bg_prio || cfg->critical_prio > 62))
        return EINVAL;
    if (cfg->mode != BUDGET_MODE_DEMOTE || cfg->bankrupt > BUDGET_BANKRUPT_KILL ||
        cfg->demote_senders > 1 || cfg->reserved != 0)
        return EINVAL;
    if (opts && opts->protect_prio && cfg->bg_prio >= opts->protect_prio)
        return EINVAL;
    return 0;
}

/* Admission (design 5.2) over every group as it will be after this command:
 * `cand` replaces the group in `slot`, or is added when slot is -1. Groups
 * with a pending modify count with their new config. */
static int admit(const budget_core_t *c, const budget_group_cfg_t *cand, int slot)
{
    bound_group_t bg[BUDGET_MAX_GROUPS];
    int n = 0;
    int64_t maxw = cand->window_ns;
    for (int k = 0; k < c->ngroups && n < BUDGET_MAX_GROUPS; k++) {
        const group_t *g = &c->g[c->order[k]];
        const budget_group_cfg_t *f = c->order[k] == slot ? cand : g->has_next ? &g->next : &g->cfg;
        bg[n].window_ns = f->window_ns;
        bg[n].budget_ns = f->budget_ns;
        bg[n].critical_ns = f->critical_ns;
        bg[n].extra_tick = c->o.kernel_timer != 0;
        if (f->window_ns > maxw)
            maxw = f->window_ns;
        n++;
    }
    if (slot < 0 && n < BUDGET_MAX_GROUPS) {
        bg[n].window_ns = cand->window_ns;
        bg[n].budget_ns = cand->budget_ns;
        bg[n].critical_ns = cand->critical_ns;
        bg[n].extra_tick = c->o.kernel_timer != 0;
        n++;
    }
    /* A demoted group is rescanned on every tick (design 11, r29): S = 0. */
    bound_sys_t s = { c->o.tick_ns, c->o.reaction_cap_ns, 0 };
    (void)maxw;
    if (c->o.loop.period_ns == 0) {
        int64_t ppm = 0;
        for (int i = 0; i < n; i++) {
            int64_t l = bound_leak_ns(&bg[i], &s);
            if (l < 0)
                return EINVAL;
            ppm += l * 1000000 / bg[i].window_ns;
        }
        return ppm <= 1000000 ? 0 : E2BIG;
    }
    bound_result_t r;
    int err = bound_compute(bg, n, &s, &c->o.loop, &r);
    if (err)
        return err;
    return r.admitted ? 0 : E2BIG;
}

/* ---- commands ---- */

int core_create(budget_core_t *c, const budget_group_cfg_t *cfg)
{
    if (!c || !cfg)
        return EINVAL;
    cache_drop(c);
    if (c->locked)
        return EBUSY;
    int err = core_check_cfg(cfg, &c->o);
    if (err)
        return err;
    if (by_name(c, cfg->name))
        return EEXIST;
    if (c->ngroups >= BUDGET_MAX_GROUPS)
        return ENOSPC;
    if ((err = admit(c, cfg, -1)))
        return err;
    int slot = 0;
    while (c->g[slot].live)
        slot++;
    group_t *g = &c->g[slot];
    uint32_t gen = (g->gen + 1) & TOKEN_GEN_MASK;
    memset(g, 0, sizeof *g);
    g->gen = gen ? gen : 1;
    g->live = 1;
    g->cfg = *cfg;
    g->state = BUDGET_ST_ARMED;
    /* On a tick, where the timer will expire anyway: then `late` in the window
     * event is real lateness, not the distance to the next tick. */
    g->planned = next_tick(c, now(c) + cfg->window_ns - 1);
    c->order[c->ngroups++] = slot;
    c->p->wake_at(c->p->ctx, BUDGET_PULSE_WINDOW, token(c, g), g->planned);
    emit(c, g->cfg.name, "create", "window_us=%lld budget_us=%lld critical_us=%lld bg=%d",
         us(cfg->window_ns), us(cfg->budget_ns), us(cfg->critical_ns), (int)cfg->bg_prio);
    return 0;
}

int core_modify(budget_core_t *c, const budget_group_cfg_t *cfg)
{
    if (!c || !cfg)
        return EINVAL;
    cache_drop(c);
    if (c->locked)
        return EBUSY;
    int err = core_check_cfg(cfg, &c->o);
    if (err)
        return err;
    group_t *g = by_name(c, cfg->name);
    if (!g)
        return ENOENT;
    if ((err = admit(c, cfg, slot_of(c, g))))
        return err;
    g->next = *cfg;
    g->has_next = 1;
    return 0;
}

int core_delete(budget_core_t *c, const char *name)
{
    if (!c)
        return EINVAL;
    cache_drop(c);
    if (c->locked)
        return EBUSY;
    group_t *g = by_name(c, name);
    if (!g)
        return ENOENT;
    int restored = 0, gslot = slot_of(c, g);
    int32_t tok = token(c, g);
    while (g->nm)
        restored += remove_member(c, g, 0, NULL, 1);
    /* Senders in other groups that this group lowered. The group is on its
     * way out, so it must not look exhausted to held_by any more. */
    g->state = BUDGET_ST_ARMED;
    for (int i = 0; i < c->ndem;) {
        if (c->dem[i].gslot != gslot) {
            i++;
            continue;
        }
        int r = release_one(c, g, i);
        if (r == 0)
            i++;
        else if (r > 0)
            restored++;
    }
    c->p->wake_cancel(c->p->ctx, BUDGET_PULSE_WINDOW, tok);
    c->p->wake_cancel(c->p->ctx, BUDGET_PULSE_RESCAN, tok);
    c->p->wake_cancel(c->p->ctx, BUDGET_PULSE_POLL, tok);
    emit(c, g->cfg.name, "delete", "restored=%d", restored);
    g->live = 0;
    for (int k = 0; k < c->ngroups; k++)
        if (c->order[k] == gslot) {
            memmove(&c->order[k], &c->order[k + 1], (size_t)(c->ngroups - k - 1) * sizeof c->order[0]);
            break;
        }
    c->ngroups--;
    return 0;
}

int core_join(budget_core_t *c, const budget_join_t *j)
{
    if (!c || !j)
        return EINVAL;
    cache_drop(c);
    if (c->locked)
        return EBUSY;
    if (j->kind > BUDGET_MEMBER_SERVER || j->pid <= 0)
        return EINVAL;
    group_t *g = by_name(c, j->group);
    if (!g)
        return ENOENT;
    if (member_of(c, j->pid, NULL))
        return EEXIST;
    if (g->nm >= BUDGET_MAX_MEMBERS)
        return ENOSPC;
    plat_proc_t pi;
    if (c->p->proc_info(c->p->ctx, j->pid, &pi) != 0)
        return ESRCH;
    return add_member(c, g, &pi, j->kind,
                      j->kind == BUDGET_MEMBER_SERVER ? "server" : "process");
}

int core_leave(budget_core_t *c, const budget_join_t *j)
{
    if (!c || !j)
        return EINVAL;
    cache_drop(c);
    if (c->locked)
        return EBUSY;
    group_t *g = by_name(c, j->group);
    if (!g)
        return ENOENT;
    for (int i = 0; i < g->nm; i++)
        if (g->m[i].pid == j->pid) {
            remove_member(c, g, i, "leave", 1);
            return 0;
        }
    return ENOENT;
}

int core_lock(budget_core_t *c)
{
    if (!c)
        return EINVAL;
    c->locked = 1;
    return 0;
}

int core_locked(const budget_core_t *c)
{
    return c && c->locked;
}

/* ---- reads ---- */

static void fill_info(const budget_core_t *c, const group_t *g, budget_info_t *out)
{
    memset(out, 0, sizeof *out);
    out->cfg = g->cfg;
    out->state = g->state;
    out->nmembers = (uint32_t)g->nm;
    out->windows = g->windows;
    out->exhausted = g->exhausted;
    out->demotions = g->demotions;
    out->escapes = g->escapes;
    out->used_ns = peek_used(c, g);
    out->last_window_ns = g->last_window_ns;
    out->max_overshoot_ns = g->max_overshoot_ns;
    out->max_reaction_ns = g->max_reaction_ns;
    out->extra_tick = c->o.kernel_timer != 0;
}

int core_info(const budget_core_t *c, const char *name, budget_info_t *out)
{
    if (!c || !out)
        return EINVAL;
    const group_t *g = by_name((budget_core_t *)c, name);
    if (!g)
        return ENOENT;
    fill_info(c, g, out);
    return 0;
}

int core_ngroups(const budget_core_t *c)
{
    return c ? c->ngroups : 0;
}

int core_info_at(const budget_core_t *c, int i, budget_info_t *out)
{
    if (!c || !out)
        return EINVAL;
    if (i < 0 || i >= c->ngroups)
        return ENOENT;
    fill_info(c, &c->g[c->order[i]], out);
    return 0;
}

int core_members(const budget_core_t *c, const char *name, int32_t *pids, int cap, int *n)
{
    if (!c)
        return EINVAL;
    const group_t *g = by_name((budget_core_t *)c, name);
    if (!g)
        return ENOENT;
    for (int i = 0; i < g->nm && i < cap && pids; i++)
        pids[i] = g->m[i].pid;
    if (n)
        *n = g->nm;
    return 0;
}

int core_group_of(const budget_core_t *c, int32_t pid, char name[BUDGET_NAME_MAX + 1])
{
    if (!c || !name)
        return EINVAL;
    const group_t *g = member_of((budget_core_t *)c, pid, NULL);
    if (!g)
        return ENOENT;
    memcpy(name, g->cfg.name, BUDGET_NAME_MAX + 1);
    name[BUDGET_NAME_MAX] = '\0';
    return 0;
}

int core_bound_groups(const budget_core_t *c, bound_group_t *out, int cap)
{
    if (!c)
        return 0;
    for (int k = 0; k < c->ngroups && k < cap && out; k++) {
        const group_t *g = &c->g[c->order[k]];
        out[k].window_ns = g->cfg.window_ns;
        out[k].budget_ns = g->cfg.budget_ns;
        out[k].critical_ns = g->cfg.critical_ns;
        out[k].extra_tick = c->o.kernel_timer != 0;
    }
    return c->ngroups;
}
