/* test_sched.c - the simulated scheduler: priorities, FIFO order, runmasks,
 * tick-quantized sleeps, sporadic budgets and the loop's records. */
#define _POSIX_C_SOURCE 200809L
#include "tt.h"
#include "sim.h"

/* A plain thread that spins *arg ns once, then exits. */
static void spin_once(sim_t *s, sim_thread_t *t)
{
    if (t->phase++ == 0)
        sim_spin(s, t, *(const int64_t *)t->arg);
    else
        sim_thread_exit(s, t);
}

/* Sleeps until *arg, then writes the wake time back into *arg and exits. */
static void sleep_once(sim_t *s, sim_thread_t *t)
{
    int64_t *at = t->arg;
    if (t->phase++ == 0)
        sim_sleep_until(s, t, *at);
    else {
        *at = s->now;
        sim_thread_exit(s, t);
    }
}

/* Spins forever in 1 s pieces. */
static void spin_forever(sim_t *s, sim_thread_t *t)
{
    sim_spin(s, t, SIM_S(1));
}

/* Exited processes keep their slot (end_ns, cpu_ns), so test alive. */
static int alive(sim_t *s, int32_t pid)
{
    const sim_proc_t *p = sim_proc(s, pid);
    return p && p->alive;
}

static sim_thread_t *plain(sim_t *s, int32_t prio, uint32_t mask, sim_step_fn fn, void *arg)
{
    int32_t pid = sim_proc_new(s, 0, "t", mask);
    return pid < 0 ? NULL : sim_thread_new(s, pid, prio, mask, SIM_TK_PLAIN, fn, arg);
}

static void test_rand_and_ticks(void)
{
    sim_t *a = sim_new(2, 7, SIM_MS(1)), *b = sim_new(2, 7, SIM_MS(1)), *c = sim_new(2, 8, SIM_MS(1));
    CHECK(a && b && c);
    uint32_t ra = sim_rand(a), rb = sim_rand(b), rc = sim_rand(c);
    CHECK_I64(ra, rb);
    CHECK(ra != rc);
    CHECK_I64(sim_tick_ceil(a, 0), 0);
    CHECK_I64(sim_tick_ceil(a, 1), SIM_MS(1));
    CHECK_I64(sim_tick_ceil(a, SIM_MS(2)), SIM_MS(2));
    CHECK(sim_new(0, 1, SIM_MS(1)) == NULL);
    CHECK(sim_new(2, 1, 0) == NULL);
    sim_free(a);
    sim_free(b);
    sim_free(c);
}

static void test_higher_priority_runs_first(void)
{
    sim_t *s = sim_new(1, 1, SIM_MS(1));
    int64_t lo_ns = SIM_MS(5), hi_ns = SIM_MS(3);
    sim_thread_t *lo = plain(s, 10, 1, spin_once, &lo_ns);
    sim_thread_t *hi = plain(s, 20, 1, spin_once, &hi_ns);
    int lo_idx = lo->idx, hi_idx = hi->idx;
    sim_run_until(s, SIM_MS(3));
    CHECK_I64(s->th[hi_idx].cpu_ns, SIM_MS(3));
    CHECK_I64(s->th[lo_idx].cpu_ns, 0);
    sim_run_until(s, SIM_MS(10));
    CHECK_I64(s->th[lo_idx].cpu_ns, SIM_MS(5));
    CHECK_I64(s->errors, 0);
    sim_free(s);
}

static void test_preemption_is_immediate(void)
{
    sim_t *s = sim_new(1, 1, SIM_MS(1));
    int64_t lo_ns = SIM_MS(10);
    sim_thread_t *lo = plain(s, 10, 1, spin_once, &lo_ns);
    int lo_idx = lo->idx;
    sim_run_until(s, SIM_US(2500));
    int64_t hi_ns = SIM_MS(1);
    sim_thread_t *hi = plain(s, 30, 1, spin_once, &hi_ns);
    int hi_idx = hi->idx;
    sim_run_until(s, SIM_US(3500));
    CHECK_I64(s->th[hi_idx].cpu_ns, SIM_MS(1));
    CHECK_I64(s->th[lo_idx].cpu_ns, SIM_US(2500));
    sim_free(s);
}

static void test_fifo_within_priority(void)
{
    sim_t *s = sim_new(1, 1, SIM_MS(1));
    int64_t ns = SIM_MS(4);
    int a = plain(s, 10, 1, spin_once, &ns)->idx;
    int b = plain(s, 10, 1, spin_once, &ns)->idx;
    sim_run_until(s, SIM_MS(4));
    CHECK_I64(s->th[a].cpu_ns, SIM_MS(4));
    CHECK_I64(s->th[b].cpu_ns, 0);
    sim_free(s);
}

static void test_runmask(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    plain(s, 30, 1U << 1, spin_forever, NULL);
    int64_t ns = SIM_MS(5);
    int pinned = plain(s, 10, 1U << 1, spin_once, &ns)->idx;
    int free_ = plain(s, 10, 3, spin_once, &ns)->idx;
    sim_run_until(s, SIM_MS(5));
    CHECK_I64(s->th[pinned].cpu_ns, 0);       /* CPU1 is taken, CPU0 is not allowed */
    CHECK_I64(s->th[free_].cpu_ns, SIM_MS(5)); /* runs on idle CPU0 */
    sim_free(s);
}

static void test_sleep_wakes_on_tick(void)
{
    sim_t *s = sim_new(1, 1, SIM_MS(1));
    int64_t at = SIM_US(1500);
    plain(s, 10, 1, sleep_once, &at);
    sim_run_until(s, SIM_MS(5));
    CHECK_I64(at, SIM_MS(2));
    sim_free(s);
}

static void test_sporadic_budget(void)
{
    sim_t *s = sim_new(1, 1, SIM_MS(1));
    plain(s, 20, 1, spin_forever, NULL);
    sim_thread_t *sp = plain(s, 30, 1, spin_forever, NULL);
    int idx = sp->idx;
    sim_set_sporadic(s, sp, 30, 5, SIM_MS(2), SIM_MS(10));
    sim_run_until(s, SIM_MS(100));
    /* 2 ms per 10 ms at hi, checked on ticks so at most a tick more per
     * period; at lo (5) it never beats the priority-20 spinner */
    CHECK(s->th[idx].cpu_ns >= SIM_MS(20));
    CHECK(s->th[idx].cpu_ns <= SIM_MS(30));
    sim_free(s);
}

static void test_loop_alone_never_misses(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    CHECK_I64(sim_loop_start(s, 20, 1U << 1, SIM_MS(10), SIM_MS(1), SIM_MS(10)), 0);
    sim_run_until(s, SIM_MS(100));
    sim_loop_finish(s);
    CHECK(s->loop.nrecs >= 9);
    for (int i = 0; i < s->loop.nrecs; i++) {
        const sim_rec_t *r = &s->loop.recs[i];
        CHECK_I64(r->release_ns, SIM_MS(10) * (i + 1));
        CHECK_I64(r->delay_ns, 0);
        CHECK_I64(r->response_ns, SIM_MS(1));
        CHECK_I64(r->miss, 0);
    }
    sim_free(s);
}

static void test_loop_starved_misses(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    sim_loop_start(s, 20, 1U << 1, SIM_MS(10), SIM_MS(1), SIM_MS(10));
    plain(s, 30, 1U << 1, spin_forever, NULL);
    sim_run_until(s, SIM_MS(100));
    sim_loop_finish(s);
    int misses = 0;
    for (int i = 0; i < s->loop.nrecs; i++) {
        misses += s->loop.recs[i].miss;
        CHECK_I64(s->loop.recs[i].start_ns, -1);
    }
    CHECK(misses >= 8);
    char buf[4096] = { 0 };
    FILE *f = fmemopen(buf, sizeof buf, "w");
    CHECK(f && sim_loop_csv(s, f) == 0);
    if (f)
        fclose(f);
    CHECK_STR_HAS(buf, "seq,release_ns,start_ns,end_ns,delay_ns,response_ns,miss\n");
    sim_free(s);
}

static void test_proc_lifecycle(void)
{
    sim_t *s = sim_new(1, 1, SIM_MS(1));
    int64_t ns = SIM_MS(1);
    sim_thread_t *t = plain(s, 10, 1, spin_once, &ns);
    int32_t pid = t->pid;
    CHECK(alive(s, pid));
    sim_run_until(s, SIM_MS(3));
    CHECK(!alive(s, pid));            /* last thread exited */
    t = plain(s, 10, 1, spin_forever, NULL);
    pid = t->pid;
    sim_proc_kill(s, pid);
    CHECK(!alive(s, pid));
    CHECK_I64(s->nlive, 0);
    sim_free(s);
}

const tt_case_t sched_cases[] = {
    { "sched/rand_and_ticks", test_rand_and_ticks },
    { "sched/higher_priority_runs_first", test_higher_priority_runs_first },
    { "sched/preemption_is_immediate", test_preemption_is_immediate },
    { "sched/fifo_within_priority", test_fifo_within_priority },
    { "sched/runmask", test_runmask },
    { "sched/sleep_wakes_on_tick", test_sleep_wakes_on_tick },
    { "sched/sporadic_budget", test_sporadic_budget },
    { "sched/loop_alone_never_misses", test_loop_alone_never_misses },
    { "sched/loop_starved_misses", test_loop_starved_misses },
    { "sched/proc_lifecycle", test_proc_lifecycle },
    { NULL, NULL },
};
