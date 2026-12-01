/* bound.c - see bound.h for the model. */
#include "bound.h"

#include <errno.h>
#include <stdio.h>

/* Stop the fixed-point search here: a response time this long means the
 * loop is not schedulable under the given caps. 10 s is far beyond any
 * period budgetd accepts (BUDGET_WINDOW_MAX_NS is 1 s). */
#define BOUND_SEARCH_LIMIT_NS (10LL * 1000 * 1000 * 1000)

static int64_t ceil_div(int64_t a, int64_t b)
{
    return (a + b - 1) / b;
}

int64_t bound_leak_ns(const bound_group_t *g, const bound_sys_t *s)
{
    if (!g || !s || g->window_ns <= 0 || g->budget_ns < 0 || g->critical_ns < 0 ||
        s->tick_ns <= 0 || s->reaction_ns < 0)
        return -1;
    int64_t ticks = g->extra_tick ? 2 : 1;
    return g->budget_ns + g->critical_ns + ticks * s->tick_ns + s->reaction_ns;
}

int64_t bound_interference_ns(const bound_group_t *g, int n, const bound_sys_t *s, int64_t x)
{
    int64_t sum = 0;
    if (x < 0)
        x = 0;
    for (int i = 0; i < n; i++) {
        int64_t windows = ceil_div(x, g[i].window_ns) + 1;
        sum += windows * bound_leak_ns(&g[i], s);
    }
    return sum;
}

/* Smallest x >= base with x = base + I(x), or -1 past the search limit. */
static int64_t fixed_point(const bound_group_t *g, int n, const bound_sys_t *s, int64_t base)
{
    int64_t x = base;
    for (;;) {
        int64_t next = base + bound_interference_ns(g, n, s, x);
        if (next == x)
            return x;
        if (next > BOUND_SEARCH_LIMIT_NS)
            return -1;
        x = next;
    }
}

int bound_compute(const bound_group_t *g, int n, const bound_sys_t *s,
                  const bound_loop_t *loop, bound_result_t *out)
{
    if (!s || !loop || !out || n < 0 || n > BOUND_MAX_GROUPS || (n > 0 && !g))
        return EINVAL;
    if (s->tick_ns <= 0 || s->reaction_ns < 0 || s->rescan_ns < 0)
        return EINVAL;
    if (loop->period_ns <= 0 || loop->work_ns < 0 || loop->jitter_ns < 0 ||
        loop->work_ns > loop->period_ns)
        return EINVAL;

    *out = (bound_result_t){0};
    for (int i = 0; i < n; i++) {
        if (g[i].window_ns <= 0 || g[i].budget_ns < 0 || g[i].critical_ns < 0 ||
            g[i].budget_ns + g[i].critical_ns > g[i].window_ns)
            return EINVAL;
        out->leak_ns[i] = bound_leak_ns(&g[i], s);
        out->share_ppm += out->leak_ns[i] * 1000000 / g[i].window_ns;
    }
    out->loop_ppm = loop->work_ns * 1000000 / loop->period_ns;
    out->admitted = out->share_ppm + out->loop_ppm <= 1000000;

    out->wake_ns = fixed_point(g, n, s, loop->jitter_ns);
    out->response_ns = fixed_point(g, n, s, loop->jitter_ns + loop->work_ns);
    /* The rescan is a timer armed for now + S, and timers expire on the next
     * tick boundary, so a rescan can land up to S + P after the last one. */
    out->escape_ns = s->rescan_ns + s->tick_ns + s->reaction_ns;
    out->schedulable = out->response_ns >= 0 && out->response_ns <= loop->period_ns;
    return 0;
}

/* Print ns as milliseconds with microsecond precision, e.g. 3500000 -> "3.500". */
static int put_ms(char *buf, size_t cap, int64_t ns)
{
    if (ns < 0)
        return snprintf(buf, cap, "none");
    return snprintf(buf, cap, "%lld.%03lld", (long long)(ns / 1000000),
                    (long long)((ns % 1000000) / 1000));
}

/* Once the buffer is full, keep counting with snprintf(NULL, 0, ...) so we
 * never form a pointer past the end of buf. */
#define APPEND(...)                                                         \
    do {                                                                    \
        int k_ = snprintf(len < cap ? buf + len : NULL,                     \
                          len < cap ? cap - len : 0, __VA_ARGS__);          \
        if (k_ > 0) len += (size_t)k_;                                      \
    } while (0)

#define APPEND_MS(ns)                                                       \
    do {                                                                    \
        int k_ = put_ms(len < cap ? buf + len : NULL,                       \
                        len < cap ? cap - len : 0, (ns));                   \
        if (k_ > 0) len += (size_t)k_;                                      \
    } while (0)

size_t bound_explain(char *buf, size_t cap, const bound_group_t *g, int n,
                     const bound_sys_t *s, const bound_loop_t *loop,
                     const bound_result_t *r)
{
    size_t len = 0;
    if (cap > 0)
        buf[0] = '\0';

    APPEND("tick P = "); APPEND_MS(s->tick_ns);
    APPEND(" ms, reaction cap R = "); APPEND_MS(s->reaction_ns);
    APPEND(" ms, rescan S = "); APPEND_MS(s->rescan_ns); APPEND(" ms\n");
    for (int i = 0; i < n; i++) {
        APPEND("group %d: C = ", i); APPEND_MS(g[i].budget_ns);
        APPEND(" ms, Bc = "); APPEND_MS(g[i].critical_ns);
        APPEND(" ms, W = "); APPEND_MS(g[i].window_ns);
        APPEND(" ms, %s -> leak L = ", g[i].extra_tick ? "kernel timer" : "tick poll");
        APPEND_MS(r->leak_ns[i]); APPEND(" ms per window\n");
    }
    APPEND("loop: T = "); APPEND_MS(loop->period_ns);
    APPEND(" ms, e = "); APPEND_MS(loop->work_ns);
    APPEND(" ms, J0 = "); APPEND_MS(loop->jitter_ns); APPEND(" ms\n");
    APPEND("wakeup bound B = "); APPEND_MS(r->wake_ns);
    APPEND(" ms (x = J0 + sum (ceil(x/W)+1) * L)\n");
    APPEND("response bound = "); APPEND_MS(r->response_ns);
    APPEND(" ms -> %s\n", r->schedulable ? "meets the deadline" : "MISSES the deadline");
    APPEND("escape allowance S + P + R = "); APPEND_MS(r->escape_ns); APPEND(" ms\n");
    APPEND("CPU share of capped groups %lld ppm + loop %lld ppm -> %s\n",
           (long long)r->share_ppm, (long long)r->loop_ppm,
           r->admitted ? "admitted" : "REJECTED (over 100%)");
    return len < cap ? len : (cap > 0 ? cap - 1 : 0);
}
