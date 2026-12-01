/*
 * plat.h - the small platform interface under the portable core.
 *
 * The core (accounting, state machine, demotion policy) calls only these
 * functions. Three implementations exist or are planned:
 *   target/qnx/plat_qnx.c   real QNX 8.0 calls (ClockId, timer_create, SchedSet, procfs)
 *   host/sim/plat_sim.c     the discrete-event scheduler simulator on macOS
 *   tests/plat_fake.c       a scripted fake for unit tests
 *
 * Frozen 2026-11-28; amended 2026-11-29 (journal records with identity,
 * journal_each/clear, wake_at/wake_cancel, kill_proc, the POLL pulse) before
 * any implementation existed. Every function returns 0 on success or a positive errno
 * value on failure (the same convention as QNX devctl()), never -1.
 */
#ifndef BUDGET_PLAT_H
#define BUDGET_PLAT_H

#include <stdint.h>

typedef struct {
    int32_t  tid;
    int32_t  prio;        /* current effective priority (includes inheritance) */
    int32_t  real_prio;   /* the thread's own priority (what SchedSet changed) */
    int32_t  policy;      /* the platform's own number: SCHED_FIFO, SCHED_RR, ... */
    int32_t  state;       /* PLAT_TS_* below */
    int32_t  blocked_pid; /* when state is SEND or REPLY: the server's pid, else 0 */
    uint64_t start_ns;    /* thread start time (identity against tid reuse) */
    uint64_t cpu_ns;      /* thread CPU time so far (procfs sutime) */
} plat_thread_t;

enum { PLAT_TS_OTHER = 0, PLAT_TS_RUNNING = 1, PLAT_TS_READY = 2,
       PLAT_TS_SEND = 3, PLAT_TS_REPLY = 4, PLAT_TS_RECEIVE = 5 };

typedef struct {
    int32_t  pid;
    int32_t  parent;
    uint64_t start_ns;    /* process start time: (pid, start_ns) is the identity */
    uint32_t nthreads;
} plat_proc_t;

/* Opaque per-member timer handle owned by the platform. */
typedef struct plat_timer plat_timer_t;

/* One journal record: a thread budgetd lowered and must put back. */
typedef struct {
    int32_t  pid;
    int32_t  tid;
    int32_t  saved_prio;    /* the thread's own priority before demotion */
    int32_t  bg_prio;       /* the priority budgetd set; restore only if still here */
    uint64_t proc_start_ns; /* plat_proc_t.start_ns of pid: guards against pid reuse */
    char     group[16];     /* owning group name (BUDGET_NAME_MAX + 1) */
} plat_jrec_t;

typedef struct plat_ops {
    void *ctx;

    /* Monotonic time in ns (CLOCK_MONOTONIC on QNX, sim clock in the simulator). */
    int64_t (*now_ns)(void *ctx);

    /* Process identity and CPU time (process CPU-time clock: all threads summed). */
    int (*proc_info)(void *ctx, int32_t pid, plat_proc_t *out);
    int (*proc_cpu_ns)(void *ctx, int32_t pid, int64_t *out);

    /* Enumerate threads; calls cb once per thread, stops early if cb returns nonzero. */
    int (*threads)(void *ctx, int32_t pid,
                   int (*cb)(void *arg, const plat_thread_t *t), void *arg);

    /* One thread by tid: 0, or ESRCH when the process or the thread is gone.
     * Only `tid`, `prio`, `real_prio` and `policy` have to be filled. NULL
     * means the platform has none and the core walks the list instead. On QNX
     * this is SchedGet, a kernel call: a procfs request about a process
     * waits for a procnto thread to be woken on another CPU, and on the guest
     * 4% of them took 1 to 30 ms (probe D11, design 5.3.4); SchedGet and
     * SchedSet never did. */
    int (*thread_info)(void *ctx, int32_t pid, int32_t tid, plat_thread_t *out);

    /* Enumerate every process (used for parent-ID rescans and sender discovery). */
    int (*procs)(void *ctx, int (*cb)(void *arg, const plat_proc_t *p), void *arg);

    /* Set one thread's own priority, keeping its policy (QNX: SchedSet SCHED_SETPRIO). */
    int (*set_prio)(void *ctx, int32_t pid, int32_t tid, int32_t prio);

    /* One-shot timer on a process CPU-time clock that fires after delta_ns more
     * CPU time and delivers BUDGET_PULSE_EXHAUSTED with value=cookie.
     * Returns EAGAIN if that clock already has a timer (then the core uses poll mode). */
    int (*cpu_timer_create)(void *ctx, int32_t pid, int32_t cookie, plat_timer_t **out);
    int (*cpu_timer_arm)(void *ctx, plat_timer_t *t, int64_t delta_ns);
    int (*cpu_timer_destroy)(void *ctx, plat_timer_t *t);

    /* Durable journal of demoted threads so a restarted budgetd can restore
     * them. Keyed by (pid, tid): put replaces an existing record. */
    int (*journal_put)(void *ctx, const plat_jrec_t *rec);
    int (*journal_del)(void *ctx, int32_t pid, int32_t tid);
    int (*journal_each)(void *ctx, int (*cb)(void *arg, const plat_jrec_t *rec), void *arg);
    int (*journal_clear)(void *ctx);

    /* One-shot CLOCK_MONOTONIC wakeup: at abs_ns (or the first tick after it)
     * deliver pulse `code` with `value`. At most one wakeup is pending per
     * (code, value); arming again replaces it. Cancel is a no-op if none. */
    int (*wake_at)(void *ctx, int32_t code, int32_t value, int64_t abs_ns);
    int (*wake_cancel)(void *ctx, int32_t code, int32_t value);

    /* SIGKILL a process (bankrupt=kill only). */
    int (*kill_proc)(void *ctx, int32_t pid);

    /* One line to /dev/budget/events (already formatted, no newline). */
    void (*event)(void *ctx, const char *line);
} plat_ops_t;

/* Pulse codes on budgetd's channel (offsets from _PULSE_CODE_MINAVAIL on QNX).
 * Group tokens are made by the core (slot and generation); the platform only
 * passes them back. Pulses can arrive late, twice, or after their group was
 * deleted; the core ignores stale ones. */
enum {
    BUDGET_PULSE_EXHAUSTED = 0,  /* value: member cookie from cpu_timer_create */
    BUDGET_PULSE_WINDOW    = 1,  /* value: group token */
    BUDGET_PULSE_PROC      = 2,  /* value: pid (procmgr create/death event) */
    BUDGET_PULSE_RESCAN    = 3,  /* value: group token (rescan while DEMOTED) */
    BUDGET_PULSE_POLL      = 4   /* value: group token (tick poll in POLL state) */
};

#endif /* BUDGET_PLAT_H */
