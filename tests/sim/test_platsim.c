/* test_platsim.c - plat_ops_t over the sim: one CPU timer per clock, the
 * budgetd cost model, tick-quantized wakeups, and crash plus journal replay. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <string.h>
#include "tt.h"
#include "sim.h"

static void spin_forever(sim_t *s, sim_thread_t *t)
{
    sim_spin(s, t, SIM_S(1));
}

static sim_t *node(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    core_opts_t o = { SIM_MS(1), SIM_US(500), 20, { SIM_MS(10), SIM_MS(1), 0 }, 0 };
    if (s && sim_bd_start(s, 60, 1, &o) != 0) {
        sim_free(s);
        return NULL;
    }
    return s;
}

/* A one-thread spinner process at prio 30 on CPU1. */
static int32_t hog(sim_t *s, int *tidx)
{
    int32_t pid = sim_proc_new(s, 0, "hog", 1U << 1);
    sim_thread_t *t = sim_thread_new(s, pid, 30, 1U << 1, SIM_TK_PLAIN, spin_forever, NULL);
    if (tidx)
        *tidx = t ? t->idx : -1;
    return pid;
}

/* hungry: W 10 ms, C 2 ms, bg 5, with pid as its only member. */
static void group(sim_t *s, int32_t pid)
{
    budget_group_cfg_t g;
    memset(&g, 0, sizeof g);
    strcpy(g.name, "hungry");
    g.window_ns = SIM_MS(10);
    g.budget_ns = SIM_MS(2);
    g.bg_prio = 5;
    CHECK_I64(core_create(s->bd.core, &g), 0);
    budget_join_t j;
    memset(&j, 0, sizeof j);
    strcpy(j.group, "hungry");
    j.pid = pid;
    j.kind = BUDGET_MEMBER_PROCESS;
    CHECK_I64(core_join(s->bd.core, &j), 0);
}

static void test_one_timer_per_clock(void)
{
    sim_t *s = node();
    CHECK(s != NULL);
    if (!s)
        return;
    const plat_ops_t *ops = sim_plat(s);
    int32_t pid = hog(s, NULL);
    plat_timer_t *a = NULL, *b = NULL;
    CHECK_I64(ops->cpu_timer_create(ops->ctx, pid, 1, &a), 0);
    CHECK_I64(ops->cpu_timer_create(ops->ctx, pid, 2, &b), EAGAIN);
    CHECK_I64(ops->cpu_timer_destroy(ops->ctx, a), 0);
    CHECK_I64(ops->cpu_timer_create(ops->ctx, pid, 3, &b), 0);
    CHECK_I64(ops->cpu_timer_destroy(ops->ctx, b), 0);
    /* the program holds its own clock timer (S7): budgetd gets EAGAIN */
    sim_proc(s, pid)->clock_taken = 1;
    CHECK_I64(ops->cpu_timer_create(ops->ctx, pid, 4, &b), EAGAIN);
    CHECK_I64(ops->cpu_timer_create(ops->ctx, 9999, 5, &b), ESRCH);
    sim_free(s);
}

static void test_wake_at_on_tick_and_pulse_cost(void)
{
    sim_t *s = node();
    if (!s)
        return;
    const plat_ops_t *ops = sim_plat(s);
    sim_run_until(s, SIM_US(100));
    int64_t p0 = s->bd.pulses, c0 = s->th[s->bd.tidx].cpu_ns;
    CHECK_I64(ops->wake_at(ops->ctx, 77, 0, SIM_US(1500)), 0);  /* a code the core ignores */
    sim_run_until(s, SIM_US(1999));
    CHECK_I64(s->bd.pulses, p0);
    sim_run_until(s, SIM_MS(3));
    CHECK_I64(s->bd.pulses, p0 + 1);
    CHECK_I64(s->th[s->bd.tidx].cpu_ns - c0, SIM_US(20));       /* the receive alone */
    CHECK_I64(ops->wake_at(ops->ctx, 77, 0, SIM_MS(5)), 0);
    CHECK_I64(ops->wake_cancel(ops->ctx, 77, 0), 0);
    sim_run_until(s, SIM_MS(7));
    CHECK_I64(s->bd.pulses, p0 + 1);
    CHECK_I64(ops->now_ns(ops->ctx), SIM_MS(7));
    sim_free(s);
}

static void test_budget_enforced_and_costed(void)
{
    sim_t *s = node();
    if (!s)
        return;
    int tidx;
    int32_t pid = hog(s, &tidx);
    group(s, pid);
    /* a prio-20 spinner on CPU1 takes it whenever the hog is at bg 5 */
    int32_t mid = sim_proc_new(s, 0, "mid", 1U << 1);
    int midx = sim_thread_new(s, mid, 20, 1U << 1, SIM_TK_PLAIN, spin_forever, NULL)->idx;
    sim_run_until(s, SIM_MS(100));
    CHECK(s->th[midx].cpu_ns >= SIM_MS(70));
    budget_info_t in;
    CHECK_I64(core_info(s->bd.core, "hungry", &in), 0);
    CHECK(in.demotions >= 9);
    CHECK(in.windows >= 9);
    /* 2 ms per 10 ms window at 30, plus at most one tick until the next poll */
    CHECK(s->th[tidx].cpu_ns <= 10 * SIM_MS(3));
    /* budgetd's own CPU is 20 us per pulse plus 3 us per priority call */
    int64_t bd = s->th[s->bd.tidx].cpu_ns, extra = bd - s->bd.pulses * SIM_US(20);
    CHECK(s->bd.pulses > 0);
    CHECK(extra > 0);
    CHECK_I64(extra % SIM_US(3), 0);
    CHECK_I64(s->errors, 0);
    sim_free(s);
}

static void test_crash_and_replay(void)
{
    sim_t *s = node();
    if (!s)
        return;
    int tidx;
    int32_t pid = hog(s, &tidx);
    group(s, pid);
    sim_bd_crash_plan(s, SIM_MS(20), 1, SIM_MS(3));
    sim_run_until(s, SIM_MS(40));
    CHECK(s->bd.restarted);
    CHECK(s->bd.restart_ns >= SIM_MS(23));
    int64_t crash = s->bd.crash_ns;
    CHECK(crash >= SIM_MS(20));
    /* the demotion it died after is journaled, so the new core's replay
     * puts the thread back at its own priority even with no groups */
    CHECK_I64(s->th[tidx].real_prio, 30);
    CHECK_I64(s->errors, 0);
    sim_free(s);
}

const tt_case_t platsim_cases[] = {
    { "platsim/one_timer_per_clock", test_one_timer_per_clock },
    { "platsim/wake_at_on_tick_and_pulse_cost", test_wake_at_on_tick_and_pulse_cost },
    { "platsim/budget_enforced_and_costed", test_budget_enforced_and_costed },
    { "platsim/crash_and_replay", test_crash_and_replay },
    { NULL, NULL },
};
