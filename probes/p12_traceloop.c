/*
 * p12_traceloop.c - probe D12: the protected loop, stopping the kernel trace
 * the moment a release is late.
 *
 *   p12_traceloop [-s SECONDS] [-t LATE_US] [-c CPU] [-p PRIO]
 *
 * Same loop as target/tools/loop.c (FIFO 20, CPU 1, T = 10 ms, e = 1 ms, first
 * release on a tick). Each release inserts a user event "rel k delay_us" into
 * the kernel trace. When one starts more than LATE_US late the loop calls
 * TraceEvent(_NTO_TRACE_STOP), so a tracelogger in ring mode holds the
 * seconds before it; the loop then exits with the number of the late release.
 * Used with tracelogger -r (scripts/qnx/trace_send.sh) to see what held the
 * CPU during a late interval.
 *
 * QNX 8.0 APIs: TraceEvent, ThreadCtl(_NTO_TCTL_IO, _NTO_TCTL_RUNMASK), SchedSet,
 * clock_nanosleep.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/kercalls.h>
#include <sys/trace.h>
#include <time.h>
#include <unistd.h>

#define NS_PER_S 1000000000LL

static int64_t now_ns(clockid_t clk)
{
    struct timespec ts;
    clock_gettime(clk, &ts);
    return (int64_t)ts.tv_sec * NS_PER_S + ts.tv_nsec;
}

static void spin_cpu(int64_t ns)
{
    int64_t end = now_ns(CLOCK_THREAD_CPUTIME_ID) + ns;
    while (now_ns(CLOCK_THREAD_CPUTIME_ID) < end) {
    }
}

int main(int argc, char **argv)
{
    int seconds = 30, cpu = 1, prio = 20;
    int64_t late_us = 5000;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "-s") == 0)
            seconds = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-t") == 0)
            late_us = atoll(argv[i + 1]);
        else if (strcmp(argv[i], "-c") == 0)
            cpu = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-p") == 0)
            prio = atoi(argv[i + 1]);
    }
    /* Every spinning thread calls clock_gettime in a loop: left in the trace
     * those two events per call fill the ring with the last 2 ms. */
    TraceEvent(_NTO_TRACE_DELEVENT, _NTO_TRACE_KERCALLENTER, __KER_CLOCK_TIME);
    TraceEvent(_NTO_TRACE_DELEVENT, _NTO_TRACE_KERCALLEXIT, __KER_CLOCK_TIME);
    if (ThreadCtl(_NTO_TCTL_IO, 0) == -1)
        perror("p12: ThreadCtl(_NTO_TCTL_IO)");
    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)((uintptr_t)1 << cpu)) == -1) {
        perror("p12: runmask");
        return 1;
    }
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == -1) {
        perror("p12: SchedSet");
        return 1;
    }
    printf("p12: pid %d tid %d priority %d cpu %d, %d s, stop at %lld us late\n", (int)getpid(),
           gettid(), prio, cpu, seconds, (long long)late_us);
    fflush(stdout);

    int64_t tick = 1000000;
    int64_t r0 = now_ns(CLOCK_MONOTONIC) + 100000000LL;
    r0 = (r0 / tick + 1) * tick;
    int64_t n = (int64_t)seconds * 100;
    int64_t late = 0, worst = 0;
    for (int64_t k = 0; k < n; k++) {
        int64_t rel = r0 + k * 10000000LL;
        struct timespec ts = {.tv_sec = (time_t)(rel / NS_PER_S), .tv_nsec = (long)(rel % NS_PER_S)};
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        }
        int64_t st = now_ns(CLOCK_MONOTONIC);
        int64_t d = (st - rel) / 1000;
        if (d > worst)
            worst = d;
        if (d > late_us) {
            char buf[64];
            snprintf(buf, sizeof buf, "LATE rel %lld delay_us %lld", (long long)k, (long long)d);
            TraceEvent(_NTO_TRACE_INSERTUSRSTREVENT, 1000, buf);
            TraceEvent(_NTO_TRACE_STOP);
            printf("p12: release %lld started %lld us late (rel_ns %lld start_ns %lld); trace stopped\n",
                   (long long)k, (long long)d, (long long)rel, (long long)st);
            return 3;
        }
        if (k > 0 && (k % 100) == 0) {
            late = 0;
        }
        spin_cpu(1000000);
    }
    (void)late;
    printf("p12: %lld releases, none more than %lld us late, worst %lld us\n", (long long)n,
           (long long)late_us, (long long)worst);
    return 0;
}
