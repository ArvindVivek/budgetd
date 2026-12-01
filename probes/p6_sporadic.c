/*
 * p6_sporadic.c - probe D6, added on 2026-11-30 after scenario S3 failed on
 * QNX (11 907 of 12 000 deadlines missed under `budget create --sporadic`):
 * what does SCHED_SPORADIC, set from another process, do to a group of
 * spinning threads on QNX 8.0?
 *
 * Each case forks a child with N threads at FIFO 30 on CPU 1, all spinning.
 * The parent (FIFO 60, CPU 0) puts every one of them under SCHED_SPORADIC
 * with SchedSet(pid, tid, ...): high priority 30, low priority 5, a budget
 * and a 10 ms replenishment period. Then a witness thread at FIFO 20 on
 * CPU 1 spins for 2 s. The witness's own CPU time is what the child left
 * for it: with a working 2 ms in 10 ms cap it gets about 80% of the CPU.
 *
 *   n=1 budget 2 ms          one thread, the plain case
 *   n=8 budget 2 ms each     what budgetd did until 2026-11-30
 *   n=8 budget 250 us each   the group budget split over the threads
 *   n=1 no sporadic          control: the witness gets nothing
 *
 * INFO lines only; no pass rule. The child ends itself after 4 s.
 *
 * QNX 8.0 APIs: fork, pthread_create, SchedSet, SchedGet,
 * ThreadCtl(_NTO_TCTL_RUNMASK), pthread_getcpuclockid, clock_gettime.
 */
#include "probe.h"

#include <signal.h>
#include <sys/wait.h>

#define HI_PRIO 30
#define LO_PRIO 5
#define PERIOD_NS (10 * NS_PER_MS)
#define WITNESS_NS (2000 * NS_PER_MS)

static int64_t g_child_end;

static void *child_spin(void *arg)
{
    (void)arg;
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, HI_PRIO);
    while (probe_now_ns() < g_child_end) {
    }
    _exit(0);
    return NULL;
}

static volatile int g_witness_stop;

static void *witness(void *arg)
{
    int64_t *cpu = arg;
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, 20);
    clockid_t cid;
    if (pthread_getcpuclockid(pthread_self(), &cid) != 0)
        return NULL;
    int err = 0;
    int64_t c0 = probe_clock_ns(cid, &err);
    while (!g_witness_stop) {
    }
    *cpu = probe_clock_ns(cid, &err) - c0;
    return NULL;
}

static void run_case(const char *name, int n, int64_t budget_ns)
{
    pid_t pid = fork();
    if (pid == -1)
        probe_die("fork");
    if (pid == 0) {
        g_child_end = probe_now_ns() + 4000 * NS_PER_MS;
        for (int i = 1; i < n; i++) {
            pthread_t t;
            if (pthread_create(&t, NULL, child_spin, NULL) != 0)
                _exit(2);
        }
        child_spin(NULL);
        _exit(0);
    }
    struct timespec ts = { 0, 300 * NS_PER_MS };
    nanosleep(&ts, NULL);

    int failed = 0, first_errno = 0;
    if (budget_ns > 0) {
        for (int tid = 1; tid <= n; tid++) {
            struct sched_param p;
            memset(&p, 0, sizeof p);
            p.sched_priority = HI_PRIO;
            p.sched_ss_low_priority = LO_PRIO;
            p.sched_ss_max_repl = 8;
            p.sched_ss_repl_period.tv_sec = 0;
            p.sched_ss_repl_period.tv_nsec = PERIOD_NS;
            p.sched_ss_init_budget.tv_sec = 0;
            p.sched_ss_init_budget.tv_nsec = budget_ns;
            if (SchedSet(pid, tid, SCHED_SPORADIC, &p) == -1) {
                if (!failed)
                    first_errno = errno;
                failed++;
            }
        }
    }
    struct sched_param q;
    memset(&q, 0, sizeof q);
    int policy = SchedGet(pid, 1, &q);

    int64_t cpu = -1;
    pthread_t w;
    g_witness_stop = 0;
    if (pthread_create(&w, NULL, witness, &cpu) != 0)
        probe_die("pthread_create");
    int64_t t0 = probe_now_ns();
    struct timespec run = { WITNESS_NS / 1000000000LL, WITNESS_NS % 1000000000LL };
    nanosleep(&run, NULL);
    g_witness_stop = 1;
    /* The witness may be starved; it stops when the child ends itself. */
    pthread_join(w, NULL);
    int64_t wall = probe_now_ns() - t0;
    waitpid(pid, NULL, 0);

    probe_result("D6", name, "INFO",
                 "threads=%d budget_us=%lld SchedSet_failed=%d errno=%d policy_after=%d "
                 "prio_after=%d witness_cpu_ms=%lld of_wall_ms=%lld",
                 n, (long long)(budget_ns / NS_PER_US), failed, first_errno, policy,
                 q.sched_priority, (long long)(cpu / NS_PER_MS), (long long)(wall / NS_PER_MS));
}

int main(void)
{
    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 60);
    run_case("one_thread_2ms", 1, 2 * NS_PER_MS);
    run_case("eight_threads_2ms_each", 8, 2 * NS_PER_MS);
    run_case("eight_threads_250us_each", 8, 250 * NS_PER_US);
    run_case("control_no_sporadic", 1, 0);
    return 0;
}
