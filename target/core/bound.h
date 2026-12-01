/*
 * bound.h - the worst-case delay a set of capped groups can cause a
 * protected periodic loop, in fixed-priority scheduler terms.
 *
 * Model (docs/design.md section 5):
 *   - The loop runs on one CPU at priority p_loop. Every capped group runs
 *     above p_loop at its own priority and drops to bg_prio < p_loop once its
 *     window budget is used.
 *   - In each window W_g a group can run above the loop for at most its leak
 *         L_g = C_g + Bc_g + P + R          (budgetd reads the clock on every tick)
 *         L_g = C_g + Bc_g + 2P + R         (budgetd -m timer: kernel CPU-time timer)
 *     where P is the system tick and R is the pre-registered cap on
 *     budgetd's reaction time (pulse arrival to last thread demoted). Reading
 *     the clock on every tick sees the budget used less than one tick late.
 *     A timer on a process CPU-time clock fires up to two ticks late on QNX
 *     8.0 (probes D1 and D4, evidence/day1), hence the second line.
 *     Registered again on 2026-11-30; before that the first line was claimed
 *     for the kernel timer and the second for polling.
 *   - Any interval of length x overlaps at most ceil(x / W_g) + 1 windows,
 *     so the interference is I(x) = sum_g (ceil(x / W_g) + 1) * L_g.
 *   - Wakeup bound B:  smallest x with x = J0 + I(x).
 *     Response bound:  smallest x with x = J0 + e + I(x); the loop meets its
 *     deadline (= period T) if that x <= T.
 *   - A thread that escapes demotion (born with an explicit priority, or
 *     raises its own) runs above the loop for at most S + P + R more, where S
 *     is the rescan period while demoted (the rescan timer expires on a tick
 *     boundary, hence the P).
 *
 * All times are int64_t nanoseconds. Pure C11, no platform calls.
 */
#ifndef BUDGET_BOUND_H
#define BUDGET_BOUND_H

#include <stddef.h>
#include <stdint.h>

#define BOUND_MAX_GROUPS 16   /* matches BUDGET_MAX_GROUPS in budget.h */

typedef struct {
    int64_t window_ns;    /* W_g */
    int64_t budget_ns;    /* C_g */
    int64_t critical_ns;  /* Bc_g (0 if no critical budget) */
    int     extra_tick;   /* 1 if the group is watched by a kernel CPU-time timer */
} bound_group_t;

typedef struct {
    int64_t tick_ns;      /* P: clock_getres(CLOCK_MONOTONIC) on the target */
    int64_t reaction_ns;  /* R: pre-registered reaction cap, checked on every demotion */
    int64_t rescan_ns;    /* S: rescan period while a group is DEMOTED */
} bound_sys_t;

typedef struct {
    int64_t period_ns;    /* T, also the deadline */
    int64_t work_ns;      /* e: worst measured loop body time */
    int64_t jitter_ns;    /* J0: worst wakeup delay with no hog (scenario S0) */
} bound_loop_t;

typedef struct {
    int64_t leak_ns[BOUND_MAX_GROUPS];  /* L_g per group (same order as input) */
    int64_t wake_ns;      /* B */
    int64_t response_ns;  /* worst wake-to-finish; -1 if no fixed point <= limit */
    int64_t escape_ns;    /* S + P + R: extra allowance for an escaped thread */
    int64_t share_ppm;    /* sum of L_g / W_g in parts per million */
    int64_t loop_ppm;     /* e / T in parts per million */
    int     admitted;     /* share_ppm + loop_ppm <= 1,000,000 */
    int     schedulable;  /* response_ns in [0, T] */
} bound_result_t;

/* L_g for one group. Returns -1 on invalid input. */
int64_t bound_leak_ns(const bound_group_t *g, const bound_sys_t *s);

/* Interference I(x) from n groups over an interval of length x. */
int64_t bound_interference_ns(const bound_group_t *g, int n, const bound_sys_t *s, int64_t x);

/* Full analysis. Returns 0, or EINVAL for bad input (n out of range, non-positive
 * windows or tick, negative budgets, budget > window). */
int bound_compute(const bound_group_t *g, int n, const bound_sys_t *s,
                  const bound_loop_t *loop, bound_result_t *out);

/* Human-readable derivation for `budget bound` and the README.
 * Returns the number of chars written (excluding NUL), truncated to cap. */
size_t bound_explain(char *buf, size_t cap, const bound_group_t *g, int n,
                     const bound_sys_t *s, const bound_loop_t *loop,
                     const bound_result_t *r);

#endif /* BUDGET_BOUND_H */
