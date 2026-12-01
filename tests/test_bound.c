/* test_bound.c - the pre-registered bound calculator (target/core/bound.c). */
#include "tt.h"
#include "../target/core/bound.h"

#include <errno.h>

/* The demo numbers from docs/design.md section 5.3: a 2 ms / 10 ms cap, 1 ms
 * tick, 0.5 ms reaction cap, and a 100 Hz loop doing 1 ms of work. */
static const bound_sys_t demo_sys = { .tick_ns = MS(1), .reaction_ns = MS(0.5), .rescan_ns = MS(5) };
static const bound_loop_t demo_loop = { .period_ns = MS(10), .work_ns = MS(1), .jitter_ns = MS(0.2) };

static void test_demo_config(void)
{
    bound_group_t g = { .window_ns = MS(10), .budget_ns = MS(2) };
    bound_result_t r;
    CHECK_I64(bound_compute(&g, 1, &demo_sys, &demo_loop, &r), 0);
    CHECK_I64(r.leak_ns[0], MS(3.5));          /* C + P + R */
    CHECK_I64(r.wake_ns, MS(7.2));             /* J0 + 2L: the window-edge attack */
    CHECK_I64(r.response_ns, MS(8.2));         /* J0 + e + 2L */
    CHECK(r.schedulable);
    CHECK_I64(r.share_ppm, 350000);
    CHECK_I64(r.loop_ppm, 100000);
    CHECK(r.admitted);
    CHECK_I64(r.escape_ns, MS(6.5));           /* S + P + R */
}

static void test_no_groups_is_baseline(void)
{
    bound_result_t r;
    CHECK_I64(bound_compute(NULL, 0, &demo_sys, &demo_loop, &r), 0);
    CHECK_I64(r.wake_ns, MS(0.2));
    CHECK_I64(r.response_ns, MS(1.2));
    CHECK(r.schedulable);
}

static void test_kernel_timer_costs_one_tick(void)
{
    bound_group_t poll = { .window_ns = MS(10), .budget_ns = MS(2) };
    bound_group_t timer = poll;
    timer.extra_tick = 1;
    CHECK_I64(bound_leak_ns(&poll, &demo_sys), MS(3.5));
    CHECK_I64(bound_leak_ns(&timer, &demo_sys) - bound_leak_ns(&poll, &demo_sys), MS(1));
}

static void test_critical_budget_adds_to_leak(void)
{
    bound_group_t g = { .window_ns = MS(10), .budget_ns = MS(2), .critical_ns = MS(1) };
    CHECK_I64(bound_leak_ns(&g, &demo_sys), MS(4.5));
}

static void test_two_groups_sum(void)
{
    bound_group_t g[2] = {
        { .window_ns = MS(10), .budget_ns = MS(1) },
        { .window_ns = MS(20), .budget_ns = MS(1) },
    };
    bound_result_t r;
    CHECK_I64(bound_compute(g, 2, &demo_sys, &demo_loop, &r), 0);
    /* L = 2.5 ms each. Wake: x = 0.2 + 2*2.5 + 2*2.5 = 10.2 -> ceil(10.2/10)+1 = 3
     * windows of group 0 -> 0.2 + 7.5 + 5 = 12.7 -> still 3 and 2 -> fixed. */
    CHECK_I64(r.wake_ns, MS(12.7));
    CHECK(!r.schedulable);  /* response exceeds the 10 ms period */
}

static void test_overloaded_group_not_schedulable(void)
{
    bound_group_t g = { .window_ns = MS(10), .budget_ns = MS(8) };
    bound_result_t r;
    CHECK_I64(bound_compute(&g, 1, &demo_sys, &demo_loop, &r), 0);
    /* L = 9.5 ms. Least fixed point of x = 1.2 + (ceil(x/10)+1)*9.5 is 219.7 ms. */
    CHECK_I64(r.response_ns, MS(219.7));
    CHECK(!r.schedulable);
    CHECK(!r.admitted);
}

static void test_leak_longer_than_window_has_no_bound(void)
{
    /* C = W leaves no room: the overshoot alone makes L > W, so the
     * interference grows faster than time and there is no fixed point. */
    bound_group_t g = { .window_ns = MS(10), .budget_ns = MS(10) };
    bound_result_t r;
    CHECK_I64(bound_compute(&g, 1, &demo_sys, &demo_loop, &r), 0);
    CHECK_I64(r.wake_ns, -1);
    CHECK_I64(r.response_ns, -1);
    CHECK(!r.schedulable);
}

static void test_invalid_input(void)
{
    bound_result_t r;
    bound_group_t over = { .window_ns = MS(10), .budget_ns = MS(11) };
    CHECK_I64(bound_compute(&over, 1, &demo_sys, &demo_loop, &r), EINVAL);
    bound_group_t many[17] = {{0}};
    CHECK_I64(bound_compute(many, 17, &demo_sys, &demo_loop, &r), EINVAL);
    bound_sys_t no_tick = demo_sys;
    no_tick.tick_ns = 0;
    bound_group_t ok = { .window_ns = MS(10), .budget_ns = MS(2) };
    CHECK_I64(bound_compute(&ok, 1, &no_tick, &demo_loop, &r), EINVAL);
    bound_loop_t fat = demo_loop;
    fat.work_ns = MS(11);
    CHECK_I64(bound_compute(&ok, 1, &demo_sys, &fat, &r), EINVAL);
    CHECK_I64(bound_leak_ns(NULL, &demo_sys), -1);
}

/* Property: every returned bound is a fixed point of x = base + I(x), and it
 * never shrinks when a budget grows (deterministic LCG, 2000 configs). */
static uint64_t lcg_state = 0x2026121514ULL;
static int64_t rnd(int64_t lo, int64_t hi)
{
    lcg_state = lcg_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return lo + (int64_t)((lcg_state >> 33) % (uint64_t)(hi - lo + 1));
}

static void test_property_fixed_point_and_monotone(void)
{
    int bad_fixed = 0, bad_mono = 0;
    for (int k = 0; k < 2000; k++) {
        int n = (int)rnd(1, 4);
        bound_group_t g[4];
        for (int i = 0; i < n; i++) {
            g[i].window_ns = rnd(MS(2), MS(100));
            g[i].budget_ns = rnd(0, g[i].window_ns / 4);
            g[i].critical_ns = 0;
            g[i].extra_tick = (int)rnd(0, 1);
        }
        bound_sys_t s = { .tick_ns = MS(1), .reaction_ns = rnd(0, MS(1)), .rescan_ns = MS(5) };
        bound_loop_t l = { .period_ns = MS(20), .work_ns = rnd(0, MS(2)), .jitter_ns = rnd(0, MS(1)) };
        bound_result_t r, r2;
        if (bound_compute(g, n, &s, &l, &r) != 0)
            continue;
        if (r.wake_ns >= 0 && r.wake_ns != l.jitter_ns + bound_interference_ns(g, n, &s, r.wake_ns))
            bad_fixed++;
        g[0].budget_ns += MS(0.1);
        if (g[0].budget_ns > g[0].window_ns)
            continue;
        if (bound_compute(g, n, &s, &l, &r2) == 0 && r.wake_ns >= 0 && r2.wake_ns >= 0 &&
            r2.wake_ns < r.wake_ns)
            bad_mono++;
    }
    CHECK_I64(bad_fixed, 0);
    CHECK_I64(bad_mono, 0);
}

static void test_explain_text(void)
{
    bound_group_t g = { .window_ns = MS(10), .budget_ns = MS(2) };
    bound_result_t r;
    char buf[1024];
    bound_compute(&g, 1, &demo_sys, &demo_loop, &r);
    size_t n = bound_explain(buf, sizeof buf, &g, 1, &demo_sys, &demo_loop, &r);
    CHECK(n > 0 && n < sizeof buf);
    CHECK_STR_HAS(buf, "wakeup bound B = 7.200 ms");
    CHECK_STR_HAS(buf, "leak L = 3.500 ms");
    CHECK_STR_HAS(buf, "meets the deadline");
    char tiny[8];
    CHECK_I64(bound_explain(tiny, sizeof tiny, &g, 1, &demo_sys, &demo_loop, &r), 7);
}

const tt_case_t bound_cases[] = {
    { "bound/demo_config", test_demo_config },
    { "bound/no_groups_is_baseline", test_no_groups_is_baseline },
    { "bound/kernel_timer_costs_one_tick", test_kernel_timer_costs_one_tick },
    { "bound/critical_budget_adds_to_leak", test_critical_budget_adds_to_leak },
    { "bound/two_groups_sum", test_two_groups_sum },
    { "bound/overloaded_group_not_schedulable", test_overloaded_group_not_schedulable },
    { "bound/leak_longer_than_window_has_no_bound", test_leak_longer_than_window_has_no_bound },
    { "bound/invalid_input", test_invalid_input },
    { "bound/property_fixed_point_and_monotone", test_property_fixed_point_and_monotone },
    { "bound/explain_text", test_explain_text },
    { NULL, NULL },
};
