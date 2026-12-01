/*
 * p8_tickphase.c - where do the kernel's clock ticks fall, relative to
 * CLOCK_MONOTONIC, and what does that do to an absolute sleep? (design 5.3.2)
 *
 * Scenario canaries on some boots showed every wake 1.0 to 1.4 ms late, on
 * others almost none. A sleep to an absolute time T that sits exactly on a
 * multiple of the 1 ms tick can be served at that tick or at the next one,
 * depending on where the kernel's ticks fall in CLOCK_MONOTONIC time.
 *
 * For each phase from 0 to 0.9 ms in steps of 0.1 ms the probe sleeps, at
 * FIFO 63 on CPU 1, to 200 absolute times (n * 1 ms + phase) and reports the
 * median and maximum lateness (wake time minus T). The phase at which the
 * lateness jumps from about a tick to about zero is the edge of the tick.
 *
 * Run as root on the guest:  ./p8_tickphase
 */
#include "probe.h"

#define REPS 200

static int cmp64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

int main(void)
{
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, 63);
    int64_t tick = probe_tick_ns();
    probe_result("D8", "tick", "INFO", "tick_ns=%lld", (long long)tick);
    for (int ph = 0; ph < 10; ph++) {
        int64_t phase = tick * ph / 10;
        int64_t v[REPS];
        int64_t base = (probe_now_ns() / tick + 5) * tick;
        for (int i = 0; i < REPS; i++) {
            int64_t target = base + (int64_t)i * tick + phase;
            struct timespec ts = {.tv_sec = target / 1000000000LL, .tv_nsec = target % 1000000000LL};
            while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
            }
            v[i] = probe_now_ns() - target;
        }
        qsort(v, REPS, sizeof v[0], cmp64);
        probe_result("D8", "late", "INFO", "phase_us=%lld median_us=%lld p90_us=%lld max_us=%lld",
                     (long long)(phase / 1000), (long long)(v[REPS / 2] / 1000),
                     (long long)(v[REPS * 9 / 10] / 1000), (long long)(v[REPS - 1] / 1000));
    }
    return 0;
}
