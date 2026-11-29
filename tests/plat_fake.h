/*
 * plat_fake.h - a scripted, deterministic plat_ops_t for unit tests.
 *
 * One fake per test binary (static state; call fake_init() at the start of
 * every case). Nothing runs on its own: time moves only through
 * fake_advance() and the per-call set_prio cost, and pulses reach the core
 * only through fake_deliver_due() (or a direct core_pulse() call).
 *
 * Model:
 *   - Processes (pid, parent, start_ns) with up to FAKE_MAX_THREADS threads
 *     each. A process's CPU clock is the sum of its threads' cpu_ns.
 *   - No scheduler and no priority inheritance: tests set prio, real_prio,
 *     state and blocked_pid directly through fake_thread().
 *   - set_prio sets both prio and real_prio, then adds the configured cost to
 *     the clock (to test reaction time and the breach event).
 *   - set_sporadic sets real_prio = prio = hi and policy FAKE_SCHED_SPORADIC.
 *   - One CPU timer per process clock: a second cpu_timer_create on the same
 *     pid gets EAGAIN, as on QNX. fake_timer_eagain() forces EAGAIN too.
 *     An armed timer fires once the process's CPU since arming reaches delta.
 *   - The journal is target/core/journal.c over a static buffer.
 *   - Every event line and every set_prio / set_sporadic / journal_put /
 *     journal_del / kill_proc call is logged in order.
 *
 * Thread defaults from fake_add_thread: policy FAKE_SCHED_FIFO, state
 * PLAT_TS_READY, cpu_ns 0, prio = real_prio = the given priority.
 */
#ifndef BUDGET_PLAT_FAKE_H
#define BUDGET_PLAT_FAKE_H

#include <stdint.h>
#include "plat.h"
#include "core.h"

#define FAKE_MAX_PROCS   80   /* above BUDGET_MAX_MEMBERS, to test ENOSPC on join */
#define FAKE_MAX_THREADS 16
#define FAKE_MAX_EVENTS  512
#define FAKE_EVENT_LEN   256
#define FAKE_MAX_CALLS   1024

/* QNX policy numbers (plat.h passes them through). */
#define FAKE_SCHED_FIFO     1
#define FAKE_SCHED_RR       2
#define FAKE_SCHED_OTHER    3
#define FAKE_SCHED_SPORADIC 4

/* The clock value right after fake_init(). */
#define FAKE_T0 1000000000LL

typedef enum {
    FAKE_CALL_PRIO = 1,   /* set_prio:     pid, tid, a = prio */
    FAKE_CALL_SPORADIC,   /* set_sporadic: pid, tid, a = hi, b = lo, ns1 = budget, ns2 = period */
    FAKE_CALL_JPUT,       /* journal_put:  pid, tid, a = saved_prio, b = bg_prio, err = result */
    FAKE_CALL_JDEL,       /* journal_del:  pid, tid */
    FAKE_CALL_KILL        /* kill_proc:    pid */
} fake_call_kind_t;

typedef struct {
    fake_call_kind_t kind;
    int32_t pid, tid, a, b;
    int64_t ns1, ns2;
    int     err;
} fake_call_t;

/* ---- setup ---- */
void fake_init(void);                         /* reset everything; clock = FAKE_T0; journal of JOURNAL_SLOTS */
const plat_ops_t *fake_plat(void);            /* the ops table to pass to core_new */
core_opts_t fake_opts(void);                  /* tick 1 ms, reaction cap 0.5 ms, protect_prio 0, loop period 0 */
void fake_journal_slots(uint32_t slots);      /* re-create the journal empty with this capacity (1..JOURNAL_SLOTS) */
void *fake_journal_mem(void);                 /* the journal buffer (for journal_count / journal_put in tests) */
size_t fake_journal_size(void);               /* its size in bytes */
/* A valid demote-mode cfg (no critical budget, bankrupt log, no senders). */
budget_group_cfg_t fake_cfg(const char *name, int64_t window_ns, int64_t budget_ns, int32_t bg_prio);
budget_join_t fake_join(const char *group, int32_t pid, uint32_t kind);

/* ---- processes and threads ---- */
int  fake_add_proc(int32_t pid, int32_t parent, uint64_t start_ns);   /* 0, or ENOSPC / EEXIST */
plat_thread_t *fake_add_thread(int32_t pid, int32_t tid, int32_t prio); /* NULL if no such proc or full */
plat_thread_t *fake_thread(int32_t pid, int32_t tid);                 /* NULL if absent */
void fake_remove_thread(int32_t pid, int32_t tid);
void fake_exit_proc(int32_t pid);             /* proc_info/threads now give ESRCH; timers stop firing */
void fake_reuse_pid(int32_t pid, int32_t parent, uint64_t start_ns);  /* the pid comes back as a new process, no threads */
int64_t fake_proc_cpu(int32_t pid);           /* sum of thread cpu_ns, -1 if absent */

/* ---- time and CPU ---- */
int64_t fake_now(void);
void fake_advance(int64_t ns);                /* move the clock; delivers nothing */
void fake_burn(int32_t pid, int32_t tid, int64_t ns);   /* add CPU time to one thread */
void fake_set_prio_cost(int64_t ns);          /* clock advance per set_prio call */

/* ---- error injection ---- */
void fake_timer_eagain(int32_t pid, int on);  /* cpu_timer_create(pid) -> EAGAIN */
void fake_timer_error(int32_t pid, int err);  /* cpu_timer_create(pid) -> err (0 clears) */
void fake_set_prio_error(int32_t tid, int err);  /* set_prio on this tid -> err (0 clears) */
void fake_threads_error(int32_t pid, int err);   /* threads(pid) -> err (0 clears) */

/* ---- pulses ---- */
/* Deliver every due wakeup (abs_ns <= now, earliest first) and then every
 * fired CPU timer, repeating until nothing is due. The clock does not jump
 * to the wake time, so late = now - planned is what the core sees. Returns
 * the number of pulses delivered. */
int  fake_deliver_due(budget_core_t *c);
/* Advance in steps of step_ns up to total_ns, burning each step on
 * (pid, tid) if pid > 0, and delivering due pulses after each step. */
void fake_run(budget_core_t *c, int32_t pid, int32_t tid, int64_t total_ns, int64_t step_ns);
int  fake_wake_pending(int32_t code, int32_t value, int64_t *abs_ns);  /* 1 if pending */
int  fake_wake_count(int32_t code);           /* pending wakeups with this code */
int  fake_timer_count(void);                  /* timers created and not destroyed */
int64_t fake_timer_delta(int32_t pid);        /* delta of pid's armed timer, -1 if none armed */
int32_t fake_timer_cookie(int32_t pid);       /* cookie pid's timer was created with, -1 if none */

/* ---- logs ---- */
int  fake_nevents(void);
const char *fake_event(int i);                /* NULL if out of range */
int  fake_event_has(const char *substr);      /* how many event lines contain substr */
int  fake_event_index(const char *substr);    /* first line containing substr, -1 if none */
void fake_events_clear(void);
void fake_print_events(void);                 /* to stderr, for debugging a failing case */
int  fake_ncalls(void);
const fake_call_t *fake_call(int i);
int  fake_call_index(fake_call_kind_t kind, int32_t pid, int32_t tid, int from);  /* next match at or after from, -1 */
int  fake_call_count(fake_call_kind_t kind);

#endif /* BUDGET_PLAT_FAKE_H */
