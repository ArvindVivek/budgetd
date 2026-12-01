/*
 * core.h - the portable Budgetd core: groups, accounting, the state machine
 * of design section 4, sender demotion (section 6) and journal replay
 * (section 13).
 *
 * Frozen 2026-11-29. The core is single-threaded: the platform calls it from
 * one dispatch loop (QNX: the resmgr thread that receives pulses and devctls;
 * simulator: the simulated budgetd thread). It allocates once in core_new and
 * never blocks. It calls only plat_ops_t.
 *
 * Every function returns 0 or a positive errno, like plat.h.
 *
 * Event lines it emits through plat->event (design 7.4), always in this field
 * order: t=<now_ns> group=<name> event=<kind> then the fields below.
 *   create     window_us= budget_us= critical_us= bg=
 *   delete     restored=
 *   join       pid= kind=process|server|child
 *   leave      pid= restored= reason=leave|death|reuse
 *   critical   used_us=
 *   exhausted  used_us= overshoot_us= reaction_us= threads= senders=
 *   escape     pid= tid= prio=
 *   window     used_us= restored= stalled=0|1 late_us= changed=
 *   poll       pid=                      (kernel-timer mode: a member's clock gave EAGAIN)
 *   bankrupt   used_us= action=log|cancel|kill
 *   breach     what=reaction reaction_us= cap_us=   (A4 failed on a demotion)
 *   replay     restored= skipped=        (group=- : journal replay at start)
 * `changed` counts journaled threads left alone at the window because they
 * were no longer at bg_prio (design 4, Restore).
 */
#ifndef BUDGET_CORE_H
#define BUDGET_CORE_H

#include <stdint.h>
#include "budget.h"
#include "plat.h"
#include "bound.h"

typedef struct budget_core budget_core_t;

typedef struct {
    int64_t     tick_ns;          /* P. Every member's CPU clock is read once per tick. */
    int64_t     reaction_cap_ns;  /* R_cap. A demotion slower than this emits a breach event. */
    int32_t     protect_prio;     /* lowest protected loop priority; bg_prio must be below it
                                     (assumption A2). 0 disables the check. */
    bound_loop_t loop;            /* reference loop for the admission check (5.2);
                                     period_ns 0 = check only sum(L/W) <= 1 */
    int         kernel_timer;     /* 0 (default): read every member's CPU clock on every tick.
                                     1: one kernel CPU-time timer per member, polling only a
                                     member whose clock already has a timer (EAGAIN). On QNX
                                     8.0 that timer fires up to two ticks late, so the bound
                                     counts one more tick for every group in this mode. */
} core_opts_t;

/* Allocate a core over a platform. Returns NULL only on out of memory or a
 * NULL argument. The plat struct must outlive the core. */
budget_core_t *core_new(const plat_ops_t *plat, const core_opts_t *opts);
void core_free(budget_core_t *c);

/* Replay the journal once at start (design 13): restore every record whose
 * (pid, proc_start_ns) still matches and whose thread is still at bg_prio,
 * then clear the journal. Emits one replay event. */
int core_start(budget_core_t *c);

/* Deliver one pulse (BUDGET_PULSE_* from plat.h). Stale or unknown values
 * are ignored and return 0. */
int core_pulse(budget_core_t *c, int32_t code, int32_t value);

/* Configuration checks shared with conf.c and the CLI. EINVAL on a bad
 * field: name not 1..15 of [A-Za-z0-9_-], window outside
 * [BUDGET_WINDOW_MIN_NS, BUDGET_WINDOW_MAX_NS], budget_ns <= 0, budget_ns +
 * critical_ns >= window_ns, critical_ns < 0, critical_ns > 0 with
 * critical_prio 0, bg_prio outside 1..62, critical_prio not above bg_prio
 * (when set) or above 62, mode or bankrupt out of range, demote_senders not
 * 0/1, reserved not 0. Also EINVAL if opts->protect_prio and bg_prio >=
 * protect_prio. opts may be NULL. */
int core_check_cfg(const budget_group_cfg_t *cfg, const core_opts_t *opts);

/* Commands (design 7.2). Errors: EBUSY locked, EINVAL bad config, EEXIST
 * duplicate name / pid already in a group, ENOENT no such group / not a
 * member, ENOSPC 16 groups or 64 members, E2BIG admission refused, ESRCH no
 * such process. */
int core_create(budget_core_t *c, const budget_group_cfg_t *cfg);
int core_modify(budget_core_t *c, const budget_group_cfg_t *cfg);   /* whole cfg, matched by name;
                                                                       takes effect at the next window */
int core_delete(budget_core_t *c, const char *name);                /* restores members first */
int core_join(budget_core_t *c, const budget_join_t *j);
int core_leave(budget_core_t *c, const budget_join_t *j);           /* restores that process first */
int core_lock(budget_core_t *c);
int core_locked(const budget_core_t *c);

/* Reads. */
int core_info(const budget_core_t *c, const char *name, budget_info_t *out);
int core_ngroups(const budget_core_t *c);
int core_info_at(const budget_core_t *c, int i, budget_info_t *out); /* i < core_ngroups, creation order */
int core_members(const budget_core_t *c, const char *name,
                 int32_t *pids, int cap, int *n);                    /* join order; *n is the full count */
int core_group_of(const budget_core_t *c, int32_t pid, char name[BUDGET_NAME_MAX + 1]);

/* Bound inputs for the current groups, in creation order (for `budget bound`
 * and the simulator's pass rules). Returns the group count. */
int core_bound_groups(const budget_core_t *c, bound_group_t *out, int cap);

#endif /* BUDGET_CORE_H */
