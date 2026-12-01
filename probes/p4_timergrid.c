/*
 * p4_timergrid.c - day-1 probe D4, added on 2026-11-30 after D1 failed its
 * overshoot check: how late does budgetd learn that another process has used
 * its budget, by each of the three ways it could ask?
 *
 *   process_timer   timer_create() on the victim's process CPU-time clock
 *                   (what budgetd did until 2026-11-30)
 *   thread_timer    timer_create() on the victim's spinning thread's clock
 *   tick_poll       a 1-tick periodic CLOCK_MONOTONIC timer; read the
 *                   process clock on every pulse (what budgetd does now)
 *
 * The victim spins on one FIFO 9 thread pinned to CPU 1 (its main thread
 * only waits; see p1_cputimer.c for why). The probe is FIFO 50 on CPU 0.
 * Each trial starts at a different point inside a tick, set by a busy wait,
 * so the result does not depend on being lined up with the tick.
 * overshoot = victim CPU used when the probe learns of it, minus the budget.
 *
 * Also checked: that the periodic tick timer really fires once per tick.
 *
 *   ./p4_timergrid [trials]        (default 300)
 * CSV rows "p4,<method>,<budget_us>,<trial>,<overshoot_ns>" go to stdout.
 *
 * QNX 8.0 APIs (docs/design.md section 8): clock_getcpuclockid, ClockId,
 * timer_create, timer_settime, SIGEV_PULSE_INIT, MsgReceivePulse.
 */
#include "probe.h"

#include <signal.h>
#include <sys/wait.h>

#define PCODE_TICK (_PULSE_CODE_MINAVAIL + 0)
#define PCODE_CPU  (_PULSE_CODE_MINAVAIL + 1)
#define REACTION_CAP_NS (500 * NS_PER_US)

static int g_chid = -1, g_coid = -1;

static void *spin_thread(void *arg)
{
    (void)arg;
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, 9);
    for (;;) {
    }
    return NULL;
}

static void arm(timer_t t, int64_t ns, int64_t interval_ns)
{
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    its.it_value.tv_sec = ns / 1000000000LL;
    its.it_value.tv_nsec = ns % 1000000000LL;
    its.it_interval.tv_nsec = interval_ns;
    if (timer_settime(t, 0, &its, NULL) == -1)
        probe_die("timer_settime");
}

static void wait_code(int code)
{
    struct _pulse p;
    do {
        if (MsgReceivePulse(g_chid, &p, sizeof p, NULL) == -1)
            probe_die("MsgReceivePulse");
    } while (p.code != code);
}

typedef struct {
    int64_t min, max, sum;
    int n, over_tick; /* trials whose overshoot was one tick + R_cap or more */
} stat_t;

static void stat_add(stat_t *s, int64_t v, int64_t tick)
{
    if (s->n == 0 || v < s->min)
        s->min = v;
    if (s->n == 0 || v > s->max)
        s->max = v;
    s->sum += v;
    s->n++;
    if (v >= tick + REACTION_CAP_NS)
        s->over_tick++;
}

int main(int argc, char **argv)
{
    int trials = argc > 1 ? atoi(argv[1]) : 300;
    if (trials <= 0)
        trials = 300;

    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 50);
    int64_t tick = probe_tick_ns();

    g_chid = ChannelCreate(_NTO_CHF_PRIVATE);
    if (g_chid == -1)
        probe_die("ChannelCreate");
    g_coid = ConnectAttach(0, 0, g_chid, _NTO_SIDE_CHANNEL, 0);
    if (g_coid == -1)
        probe_die("ConnectAttach");

    pid_t pid = fork();
    if (pid == -1)
        probe_die("fork");
    if (pid == 0) {
        probe_sched_self(SCHED_FIFO, 10);
        pthread_t t;
        pthread_create(&t, NULL, spin_thread, NULL);
        for (;;)
            pause();
    }
    usleep(100 * 1000);

    clockid_t pclk;
    if (clock_getcpuclockid(pid, &pclk) != 0)
        probe_die("clock_getcpuclockid");
    int tclk = ClockId(pid, 2);
    if (tclk == -1)
        probe_die("ClockId(pid, 2)");

    struct sigevent ev;
    timer_t tick_t, proc_t, thr_t;
    SIGEV_PULSE_INIT(&ev, g_coid, 50, PCODE_TICK, 0);
    if (timer_create(CLOCK_MONOTONIC, &ev, &tick_t) == -1)
        probe_die("timer_create(CLOCK_MONOTONIC)");
    SIGEV_PULSE_INIT(&ev, g_coid, 50, PCODE_CPU, 0);
    if (timer_create(pclk, &ev, &proc_t) == -1)
        probe_die("timer_create(process clock)");
    if (timer_create((clockid_t)tclk, &ev, &thr_t) == -1)
        probe_die("timer_create(thread clock)");

    /* 1. Does a periodic timer of one tick fire once per tick? */
    arm(tick_t, tick, tick);
    int64_t prev = 0, gmin = 0, gmax = 0, first = 0;
    int pulses = 2000, late_gaps = 0;
    for (int i = 0; i < pulses; i++) {
        wait_code(PCODE_TICK);
        int64_t t = probe_now_ns();
        if (prev) {
            int64_t d = t - prev;
            if (gmin == 0 || d < gmin)
                gmin = d;
            if (d > gmax)
                gmax = d;
            if (d >= 2 * tick)
                late_gaps++;
        } else {
            first = t;
        }
        prev = t;
    }
    int64_t span = prev - first;
    probe_result("D4", "tick_timer_every_tick",
                 span < (int64_t)(pulses - 1) * tick * 101 / 100 ? "PASS" : "FAIL",
                 "tick_ns=%lld pulses=%d span_ns=%lld gap_min_ns=%lld gap_max_ns=%lld "
                 "gaps_of_2_ticks_or_more=%d",
                 (long long)tick, pulses, (long long)span, (long long)gmin, (long long)gmax,
                 late_gaps);

    /* 2. Overshoot of each method, over several budgets. */
    static const int64_t budgets[] = { 500 * NS_PER_US, 2 * NS_PER_MS, 3 * NS_PER_MS,
                                       10 * NS_PER_MS };
    static const char *const method[] = { "process_timer", "thread_timer", "tick_poll" };
    for (unsigned b = 0; b < sizeof budgets / sizeof budgets[0]; b++) {
        for (int m = 0; m < 3; m++) {
            stat_t st;
            memset(&st, 0, sizeof st);
            clockid_t clk = m == 1 ? (clockid_t)tclk : pclk;
            for (int i = 0; i < trials; i++) {
                /* A different phase inside the tick each time: 0 to 2 ticks. */
                probe_spin_ns(2 * tick + (int64_t)((i * 7919) % 2000) * tick / 1000);
                int64_t c0 = probe_clock_ns(clk, NULL), c1;
                if (m == 2) {
                    do {
                        wait_code(PCODE_TICK);
                        c1 = probe_clock_ns(clk, NULL);
                    } while (c1 - c0 < budgets[b]);
                } else {
                    arm(m == 0 ? proc_t : thr_t, budgets[b], 0);
                    wait_code(PCODE_CPU);
                    c1 = probe_clock_ns(clk, NULL);
                }
                int64_t over = c1 - c0 - budgets[b];
                stat_add(&st, over, tick);
                printf("p4,%s,%lld,%d,%lld\n", method[m], (long long)(budgets[b] / 1000), i,
                       (long long)over);
            }
            /* PASS means the leak term L1 = one tick holds for this method. */
            probe_result("D4", "overshoot", st.max < tick + REACTION_CAP_NS ? "PASS" : "FAIL",
                         "method=%s budget_us=%lld trials=%d min_ns=%lld mean_ns=%lld max_ns=%lld "
                         "at_or_over_limit=%d limit_ns=%lld",
                         method[m], (long long)(budgets[b] / 1000), st.n, (long long)st.min,
                         (long long)(st.sum / st.n), (long long)st.max, st.over_tick,
                         (long long)(tick + REACTION_CAP_NS));
        }
    }

    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return 0;
}
