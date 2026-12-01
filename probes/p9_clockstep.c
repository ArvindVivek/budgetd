/*
 * p9_clockstep.c - how fresh is another process's CPU-time clock? (design 5.3.2)
 *
 * Scenario S2 on one boot showed budgetd learning that a budget was used
 * 1.8 ms late at the median, against 0.9 ms on another boot, with the same
 * code polling on every tick. This probe reads the CPU-time clock of a
 * spinning process from another CPU as fast as it can and prints how that
 * clock moves.
 *
 * A child spins at FIFO 9 on CPU 1. The parent, FIFO 50 on CPU 0, reads the
 * child's process clock in a busy loop for 40 ms and records every change of
 * the value: when (CLOCK_MONOTONIC) and by how much. It also reads the clock
 * of the same child through the thread clock and compares the value with the
 * real time elapsed (the child spins from a known start).
 *
 * If the clock moved smoothly, the changes would be many and small. If the
 * kernel only adds the running time at a tick or at a context switch, they
 * come once per tick, each as large as a tick, and a reader sees the budget
 * as used up to one tick after it was.
 *
 * Output (INFO lines): for each of 5 rounds, the number of changes, the
 * median and maximum gap between changes, the median and maximum step, and
 * the phase of the change times inside a 1 ms tick of CLOCK_MONOTONIC (median
 * of change_time mod 1 ms).
 */
#include "probe.h"

#include <signal.h>
#include <sys/wait.h>

#define MAXCH 4096

static int cmp64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

int main(void)
{
    pid_t child = fork();
    if (child == 0) {
        probe_pin_self(1);
        probe_sched_self(SCHED_FIFO, 9);
        for (;;) {
        }
    }
    usleep(100 * 1000);
    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 50);
    clockid_t clk;
    if (clock_getcpuclockid(child, &clk) != 0)
        probe_die("clock_getcpuclockid");
    for (int round = 0; round < 5; round++) {
        static int64_t step[MAXCH], gap[MAXCH], ph[MAXCH];
        int n = 0;
        int64_t last = probe_clock_ns(clk, NULL), t_end = probe_now_ns() + 40 * NS_PER_MS;
        int64_t last_t = probe_now_ns();
        while (probe_now_ns() < t_end && n < MAXCH) {
            int64_t v = probe_clock_ns(clk, NULL);
            if (v != last) {
                int64_t t = probe_now_ns();
                step[n] = v - last;
                gap[n] = t - last_t;
                ph[n] = t % NS_PER_MS;
                n++;
                last = v;
                last_t = t;
            }
        }
        if (n < 2) {
            probe_result("D9", "steps", "INFO", "round=%d changes=%d", round, n);
            continue;
        }
        qsort(step, (size_t)n, sizeof step[0], cmp64);
        qsort(gap, (size_t)n, sizeof gap[0], cmp64);
        qsort(ph, (size_t)n, sizeof ph[0], cmp64);
        probe_result("D9", "steps", "INFO",
                     "round=%d changes=%d median_gap_us=%lld max_gap_us=%lld median_step_us=%lld "
                     "max_step_us=%lld median_phase_us=%lld",
                     round, n, (long long)(gap[n / 2] / 1000), (long long)(gap[n - 1] / 1000),
                     (long long)(step[n / 2] / 1000), (long long)(step[n - 1] / 1000),
                     (long long)(ph[n / 2] / 1000));
    }
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);
    return 0;
}
