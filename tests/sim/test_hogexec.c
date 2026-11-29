/* test_hogexec.c - hog programs on simulated threads: spin, sleep, spawn,
 * fork, edge, send, setprio and the escape-type classification. */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include "tt.h"
#include "sim.h"

typedef struct {
    sim_t      *s;
    hog_prog_t *pg;
    int32_t     pid;
    int         main_idx;
} run_t;

/* Parse text and start it at prio 30 on mask; the program lives until stop(). */
static int start(run_t *r, const char *text, uint32_t mask)
{
    hog_err_t he;
    r->s = sim_new(2, 1, SIM_MS(1));
    r->pg = malloc(sizeof *r->pg);
    if (!r->s || !r->pg || hog_parse(text, r->pg, &he) != 0) {
        printf("    hog parse failed: %s\n", r->pg ? he.msg : "oom");
        return -1;
    }
    r->main_idx = r->s->nthreads;
    r->pid = sim_hog_start(r->s, r->pg, 30, mask, "hog");
    return r->pid > 0 ? 0 : -1;
}

static void stop(run_t *r)
{
    sim_free(r->s);
    free(r->pg);
}

/* Exited processes keep their slot (end_ns, cpu_ns), so test alive. */
static int alive(sim_t *s, int32_t pid)
{
    const sim_proc_t *p = sim_proc(s, pid);
    return p && p->alive;
}

/* Live threads of pid, and how many of them run at prio. */
static int threads_of(const sim_t *s, int32_t pid, int32_t prio, int *at_prio)
{
    int n = 0;
    *at_prio = 0;
    for (int32_t i = 0; i < s->nlive; i++) {
        const sim_thread_t *t = &s->th[s->live[i]];
        if (t->pid != pid)
            continue;
        n++;
        *at_prio += t->real_prio == prio;
    }
    return n;
}

static int escape_type(const char *text)
{
    hog_err_t he;
    hog_prog_t *pg = malloc(sizeof *pg);
    int e = pg && hog_parse(text, pg, &he) == 0 ? sim_hog_escape_type(pg) : -1;
    free(pg);
    return e;
}

static void test_spin_then_exit(void)
{
    run_t r;
    CHECK_I64(start(&r, "spin 3ms", 1U << 1), 0);
    sim_run_until(r.s, SIM_MS(2));
    CHECK(alive(r.s, r.pid));
    sim_run_until(r.s, SIM_MS(5));
    CHECK_I64(r.s->th[r.main_idx].cpu_ns, SIM_MS(3));
    CHECK(!alive(r.s, r.pid));
    CHECK_I64(r.s->errors, 0);
    stop(&r);
}

static void test_sleep_is_tick_quantized(void)
{
    run_t r;
    CHECK_I64(start(&r, "sleep 1500us; spin 1ms", 1U << 1), 0);
    sim_run_until(r.s, SIM_US(2500));
    CHECK_I64(r.s->th[r.main_idx].cpu_ns, SIM_US(500));   /* woke at the 2 ms tick */
    stop(&r);
}

static void test_spawn_counts_and_prio(void)
{
    run_t r;
    int at;
    CHECK_I64(start(&r, "spawn 5 prio 40 { spin 10ms }", 3), 0);
    sim_run_until(r.s, SIM_MS(1));
    CHECK_I64(threads_of(r.s, r.pid, 40, &at), 6);        /* main waits for them */
    CHECK_I64(at, 5);
    stop(&r);
    CHECK_I64(start(&r, "spawn 3 inherit { spin 10ms }", 3), 0);
    sim_run_until(r.s, SIM_MS(1));
    CHECK_I64(threads_of(r.s, r.pid, 30, &at), 4);
    CHECK_I64(at, 4);
    sim_run_until(r.s, SIM_MS(40));
    CHECK(!alive(r.s, r.pid));
    stop(&r);
}

static void test_fork_children(void)
{
    run_t r;
    CHECK_I64(start(&r, "fork 4 { spin 5ms }", 1U << 1), 0);
    sim_run_until(r.s, SIM_MS(1));
    int kids = 0;
    for (int32_t i = 0; i < r.s->nlive; i++) {
        const sim_thread_t *t = &r.s->th[r.s->live[i]];
        const sim_proc_t *p = sim_proc(r.s, t->pid);
        if (p && p->parent == r.pid) {
            kids++;
            CHECK_I64(t->runmask, 1U << 1);   /* the parent's runmask */
            CHECK_I64(t->real_prio, 30);      /* the forking thread's priority */
        }
    }
    CHECK_I64(kids, 4);
    sim_run_until(r.s, SIM_MS(30));
    CHECK(!alive(r.s, r.pid));      /* exits after its children */
    stop(&r);
}

static void test_edge_aligned(void)
{
    run_t r;
    CHECK_I64(start(&r, "edge 4ms 6ms 3", 1U << 1), 0);
    sim_run_until(r.s, SIM_MS(9));
    CHECK_I64(r.s->th[r.main_idx].cpu_ns, SIM_MS(4));
    sim_run_until(r.s, SIM_MS(15));
    CHECK_I64(r.s->th[r.main_idx].cpu_ns, SIM_MS(8));     /* on again at 10 ms */
    sim_run_until(r.s, SIM_MS(40));
    CHECK_I64(r.s->th[r.main_idx].cpu_ns, SIM_MS(12));
    stop(&r);
}

static void test_setprio(void)
{
    run_t r;
    CHECK_I64(start(&r, "setprio 12; spin 5ms", 1U << 1), 0);
    sim_run_until(r.s, SIM_MS(1));
    CHECK_I64(r.s->th[r.main_idx].real_prio, 12);
    stop(&r);
}

static void test_send(void)
{
    hog_err_t he;
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    hog_prog_t *pg = malloc(sizeof *pg);
    CHECK(s && pg && hog_parse("send srv 3 1ms; send gone forever 1ms", pg, &he) == 0);
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 0);
    sim_run_until(s, SIM_US(10));
    int main_idx = s->nthreads;
    int32_t pid = sim_hog_start(s, pg, 30, 1U << 1, "hog");
    CHECK(pid > 0);
    sim_run_until(s, SIM_MS(10));
    int64_t srv_cpu = 0;
    for (int32_t i = 0; i < s->nthreads; i++)
        if (s->th[i].pid == spid)
            srv_cpu += s->th[i].cpu_ns;
    CHECK(srv_cpu >= SIM_MS(3) && srv_cpu < SIM_MS(4));
    CHECK(s->th[main_idx].cpu_ns < SIM_US(100));          /* it waited, it did not spin */
    CHECK(!alive(s, pid));   /* the send to a missing server ends that statement */
    sim_free(s);
    free(pg);
}

static void test_escape_type(void)
{
    CHECK_I64(escape_type("spin 1s"), 0);
    CHECK_I64(escape_type("spawn 8 inherit { spin 1s }"), 0);
    CHECK_I64(escape_type("spawn 8 prio 40 { spin 1s }"), 1);
    CHECK_I64(escape_type("fork 2 { spin 1s }"), 1);
    CHECK_I64(escape_type("setprio 40; spin 1s"), 1);
    CHECK_I64(escape_type("send srv forever 2ms"), 0);
}

const tt_case_t hogexec_cases[] = {
    { "hogexec/spin_then_exit", test_spin_then_exit },
    { "hogexec/sleep_is_tick_quantized", test_sleep_is_tick_quantized },
    { "hogexec/spawn_counts_and_prio", test_spawn_counts_and_prio },
    { "hogexec/fork_children", test_fork_children },
    { "hogexec/edge_aligned", test_edge_aligned },
    { "hogexec/setprio", test_setprio },
    { "hogexec/send", test_send },
    { "hogexec/escape_type", test_escape_type },
    { NULL, NULL },
};
