/*
 * p1_cputimer.c - day-1 probe D1: can budgetd get a pulse when ANOTHER
 * process has used a given amount of CPU, and how late does it come?
 *
 * What it does:
 *   1. Forks a victim that spins on 1 thread (FIFO 9) pinned to CPU 1 (phase
 *      "pinned1"), then on 4 unpinned threads (phase "unpinned4"). The
 *      victim's main thread only waits; the spinners are threads 2 and up.
 *   2. Gets the victim's process CPU-time clock with clock_getcpuclockid()
 *      (and ClockId() for comparison), and arms timer_create() on it with a
 *      SIGEV_PULSE to our own private channel. If the unregistered event is
 *      refused, it retries with MsgRegisterEvent() (QNX 8.0 secure events).
 *   3. 200 times: arm the timer for 2 ms of victim CPU, wait for the pulse,
 *      then read the victim clock again. overshoot = used - 2 ms. This is the
 *      "P + R" term of the bound: timer lateness plus our wake-up and read.
 *   4. Checks that a second timer on the same clock gets EAGAIN.
 *   5. Checks whether a cross-process THREAD clock (ClockId(pid, tid)) works.
 *
 * Run as root on the QNX guest (2+ vCPUs):   ./p1_cputimer [iterations]
 * CSV rows "p1,<phase>,<iter>,<overshoot_ns>,<wall_ns>" go to stdout.
 *
 * QNX 8.0 APIs (docs/design.md section 8): clock_getcpuclockid, ClockId,
 * timer_create, timer_settime, timer_delete, SIGEV_PULSE_INIT,
 * MsgRegisterEvent, ChannelCreate, ConnectAttach, MsgReceivePulse.
 */
#include "probe.h"

#include <signal.h>
#include <sys/wait.h>

#define PCODE_CPU (_PULSE_CODE_MINAVAIL + 0)
#define PCODE_WD  (_PULSE_CODE_MINAVAIL + 1)

/* 2 ms matches the demo group's budget (docs/design.md section 5.3). */
#define BUDGET_NS (2 * NS_PER_MS)
/* Watchdog: if no CPU pulse within 1 s of wall time, the pulse is not coming. */
#define WATCHDOG_NS (1000 * NS_PER_MS)
/* Pre-registered reaction cap R from docs/design.md section 5.3. */
#define REACTION_CAP_NS (500 * NS_PER_US)

static int g_chid = -1;
static int g_coid = -1;

/* How the victim is built, and why. Found on the QNX 8.0 guest on
 * 2026-11-30: the first version (main thread spinning with the others, all
 * at FIFO 10, four threads on two CPUs) could not be killed. SIGKILL never
 * finished, the probe stayed REPLY-blocked on procnto, the spinners kept
 * both CPUs and the guest had to be restarted (thread dump:
 * evidence/day1/kill_hang_pidin.txt). Two things were needed, each tried
 * on its own first:
 *   - the main thread must be able to run when the signal comes, so it
 *     only waits here and the spinners are threads 2 and up;
 *   - the spinners must stay below priority 10, where procnto's own
 *     threads wait, or one CPU must be left free of them. */
#define SPIN_PRIO 9

static void *spin_thread(void *arg)
{
    int pinned = (int)(intptr_t)arg;
    if (pinned)
        probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, SPIN_PRIO);
    for (;;) {
    }
    return NULL;
}

static void victim(int nthreads, int pinned)
{
    probe_sched_self(SCHED_FIFO, 10);
    for (int i = 0; i < nthreads; i++) {
        pthread_t t;
        pthread_create(&t, NULL, spin_thread, (void *)(intptr_t)pinned);
    }
    for (;;)
        pause();
}

static int make_timer(clockid_t clk, int code, timer_t *out, int *registered)
{
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, g_coid, SIGEV_PULSE_PRIO_INHERIT, code, 0);
    if (*registered && MsgRegisterEvent(&ev, g_coid) == -1)
        return errno;
    if (timer_create(clk, &ev, out) == 0)
        return 0;
    int first = errno;
    if (*registered || (first != EINVAL && first != EPERM))
        return first;
    /* Unregistered event refused: try a registered one. */
    SIGEV_PULSE_INIT(&ev, g_coid, SIGEV_PULSE_PRIO_INHERIT, code, 0);
    if (MsgRegisterEvent(&ev, g_coid) == -1)
        return errno;
    if (timer_create(clk, &ev, out) == -1)
        return errno;
    *registered = 1;
    return 0;
}

static void arm(timer_t t, int64_t ns)
{
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    its.it_value.tv_sec = ns / 1000000000LL;
    its.it_value.tv_nsec = ns % 1000000000LL;
    if (timer_settime(t, 0, &its, NULL) == -1)
        probe_die("timer_settime");
}

static void run_phase(const char *phase, int nthreads, int pinned, int iters, int64_t tick)
{
    pid_t pid = fork();
    if (pid == -1)
        probe_die("fork");
    if (pid == 0) {
        victim(nthreads, pinned);
        _exit(0);
    }
    usleep(100 * 1000);

    clockid_t clk;
    int rc = clock_getcpuclockid(pid, &clk);
    if (rc != 0) {
        probe_result("D1", "getcpuclockid", "FAIL", "phase=%s err=%s", phase, strerror(rc));
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        return;
    }
    int cid = ClockId(pid, 0);
    probe_result("D1", "getcpuclockid", "PASS", "phase=%s clock=%d ClockId=%d", phase, (int)clk, cid);

    int err = 0;
    probe_clock_ns(clk, &err);
    probe_result("D1", "read_other_clock", err ? "FAIL" : "PASS", "phase=%s err=%s", phase,
                 err ? strerror(err) : "none");

    int registered = 0;
    timer_t cpu_t, wd_t;
    rc = make_timer(clk, PCODE_CPU, &cpu_t, &registered);
    if (rc != 0) {
        probe_result("D1", "timer_on_other_clock", "FAIL", "phase=%s err=%s", phase, strerror(rc));
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        return;
    }
    probe_result("D1", "timer_on_other_clock", "PASS", "phase=%s event=%s", phase,
                 registered ? "registered" : "unregistered");

    timer_t dup;
    int dup_reg = registered;
    rc = make_timer(clk, PCODE_CPU, &dup, &dup_reg);
    probe_result("D1", "second_timer_eagain", rc == EAGAIN ? "PASS" : "FAIL", "phase=%s err=%s",
                 phase, rc ? strerror(rc) : "none (second timer accepted)");
    if (rc == 0)
        timer_delete(dup);

    rc = make_timer(CLOCK_MONOTONIC, PCODE_WD, &wd_t, &registered);
    if (rc != 0) {
        errno = rc;
        probe_die("watchdog timer_create");
    }

    int64_t max_over = INT64_MIN, min_over = INT64_MAX, sum_over = 0;
    int missing = 0, early = 0, got = 0;
    for (int i = 0; i < iters; i++) {
        int64_t c0 = probe_clock_ns(clk, NULL);
        int64_t w0 = probe_now_ns();
        arm(cpu_t, BUDGET_NS);
        arm(wd_t, WATCHDOG_NS);
        struct _pulse pulse;
        if (MsgReceivePulse(g_chid, &pulse, sizeof pulse, NULL) == -1)
            probe_die("MsgReceivePulse");
        int64_t c1 = probe_clock_ns(clk, NULL);
        int64_t w1 = probe_now_ns();
        arm(wd_t, 0);
        if (pulse.code == PCODE_WD) {
            missing++;
            arm(cpu_t, 0);
            continue;
        }
        int64_t over = c1 - c0 - BUDGET_NS;
        got++;
        if (over < 0)
            early++;
        if (over > max_over) max_over = over;
        if (over < min_over) min_over = over;
        sum_over += over;
        printf("p1,%s,%d,%lld,%lld\n", phase, i, (long long)over, (long long)(w1 - w0));
    }

    probe_result("D1", "pulse_delivered", missing == 0 ? "PASS" : "FAIL",
                 "phase=%s got=%d missing=%d", phase, got, missing);
    probe_result("D1", "never_early", early == 0 ? "PASS" : "FAIL", "phase=%s early=%d", phase, early);
    if (got > 0) {
        /* Pass rule (docs/day1-probes.md): pinned overshoot < P + R. With n
         * threads on several CPUs the process clock runs faster, so the
         * unpinned phase is INFO only and feeds the multi-core term. */
        int64_t limit = tick + REACTION_CAP_NS;
        const char *v = pinned ? (max_over < limit ? "PASS" : "FAIL") : "INFO";
        probe_result("D1", "overshoot", v,
                     "phase=%s min_ns=%lld mean_ns=%lld max_ns=%lld limit_ns=%lld",
                     phase, (long long)min_over, (long long)(sum_over / got),
                     (long long)max_over, (long long)limit);
    }

    /* Cross-process thread clock: needed only for per-thread accounting. */
    int tclk = ClockId(pid, 2);
    if (tclk == -1) {
        probe_result("D1", "thread_clock_other_process", "INFO", "phase=%s ClockId(pid,2) err=%s",
                     phase, strerror(errno));
    } else {
        int64_t v = probe_clock_ns((clockid_t)tclk, &err);
        probe_result("D1", "thread_clock_other_process", "INFO", "phase=%s ClockId(pid,2)=%d read=%s ns=%lld",
                     phase, tclk, err ? strerror(err) : "ok", (long long)v);
    }

    timer_delete(cpu_t);
    timer_delete(wd_t);
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
}

int main(int argc, char **argv)
{
    int iters = argc > 1 ? atoi(argv[1]) : 200;
    if (iters <= 0)
        iters = 200;

    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 50);
    int64_t tick = probe_tick_ns();
    probe_result("D1", "tick", "INFO", "tick_ns=%lld", (long long)tick);

    g_chid = ChannelCreate(_NTO_CHF_PRIVATE);
    if (g_chid == -1)
        probe_die("ChannelCreate");
    g_coid = ConnectAttach(0, 0, g_chid, _NTO_SIDE_CHANNEL, 0);
    if (g_coid == -1)
        probe_die("ConnectAttach");

    run_phase("pinned1", 1, 1, iters, tick);
    run_phase("unpinned4", 4, 0, iters, tick);
    return 0;
}
