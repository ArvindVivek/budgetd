/*
 * p7_tickcost.c - where does budgetd's per-tick CPU time go? (design 11, r29)
 *
 * Scenario S9 measured budgetd at 2.2% of one CPU with one group whose one
 * thread is lowered for 98 of every 100 ms, i.e. about 22 us per 1 ms tick.
 * Every tick of a lowered group does the same four things. This probe times
 * each of them alone, on a child process with N threads (default 1):
 *
 *   open_walk   open /proc/<pid>/ctl, DCMD_PROC_TIDSTATUS over every thread
 *               (N + 1 calls, the last one ESRCH), close. The old rescan.
 *   fd_walk     the same devctl calls on a descriptor kept open. The new rescan.
 *   cpuclock    clock_getcpuclockid(pid) + clock_gettime on it. The poll.
 *   tick        one cycle of "arm an absolute timer at the next tick boundary,
 *               block until its pulse arrives", the wake machinery.
 *
 * Each prints the median and the 99th percentile of 3000 repetitions in
 * nanoseconds. Run as root on the guest:  ./p7_tickcost [nthreads]
 */
#include "probe.h"

#include <signal.h>
#include <sys/wait.h>

#define REPS 3000

static int cmp64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

static void report(const char *check, int64_t *v, int n)
{
    qsort(v, (size_t)n, sizeof v[0], cmp64);
    probe_result("D7", check, "INFO", "median_ns=%lld p99_ns=%lld min_ns=%lld n=%d",
                 (long long)v[n / 2], (long long)v[(n * 99) / 100], (long long)v[0], n);
}

static void *sleeper(void *arg)
{
    (void)arg;
    for (;;)
        pause();
    return NULL;
}

static int walk(int fd)
{
    procfs_status st;
    int n = 0;
    for (pthread_t tid = 1;; tid = st.tid + 1) {
        memset(&st, 0, sizeof st);
        st.tid = tid;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL) != EOK)
            break;
        n++;
    }
    return n;
}

int main(int argc, char **argv)
{
    int nthreads = argc > 1 ? atoi(argv[1]) : 1;
    pid_t child = fork();
    if (child == 0) {
        for (int i = 1; i < nthreads; i++) {
            pthread_t t;
            pthread_create(&t, NULL, sleeper, NULL);
        }
        for (;;)
            pause();
    }
    usleep(200 * 1000);
    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 60);

    static int64_t v[REPS];
    char path[48];
    snprintf(path, sizeof path, "/proc/%d/ctl", (int)child);

    for (int i = 0; i < REPS; i++) {
        int64_t t0 = probe_now_ns();
        int fd = open(path, O_RDONLY);
        if (fd == -1)
            probe_die("open ctl");
        int n = walk(fd);
        close(fd);
        v[i] = probe_now_ns() - t0;
        if (n != nthreads)
            probe_result("D7", "threads", "FAIL", "walk saw %d, expected %d", n, nthreads);
    }
    report("open_walk", v, REPS);

    int fd = open(path, O_RDONLY);
    for (int i = 0; i < REPS; i++) {
        int64_t t0 = probe_now_ns();
        walk(fd);
        v[i] = probe_now_ns() - t0;
    }
    report("fd_walk", v, REPS);
    close(fd);

    for (int i = 0; i < REPS; i++) {
        int64_t t0 = probe_now_ns();
        clockid_t clk;
        struct timespec ts;
        clock_getcpuclockid(child, &clk);
        clock_gettime(clk, &ts);
        v[i] = probe_now_ns() - t0;
    }
    report("cpuclock", v, REPS);

    /* One tick cycle, as q_wake_at does it: absolute timer, pulse, MsgReceive. */
    int chid = ChannelCreate(_NTO_CHF_FIXED_PRIORITY);
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, 60, 1, 0);
    timer_t tm;
    timer_create(CLOCK_MONOTONIC, &ev, &tm);
    int64_t tick = probe_tick_ns();
    struct _pulse pu;
    for (int i = 0; i < REPS; i++) {
        int64_t now = probe_now_ns();
        int64_t want = (now / tick + 1) * tick;
        struct itimerspec its;
        memset(&its, 0, sizeof its);
        its.it_value.tv_sec = want / 1000000000LL;
        its.it_value.tv_nsec = want % 1000000000LL;
        /* CPU time of this thread, not wall time: sleeping is free. */
        int64_t c0 = probe_clock_ns(CLOCK_THREAD_CPUTIME_ID, NULL);
        timer_settime(tm, TIMER_ABSTIME, &its, NULL);
        MsgReceivePulse(chid, &pu, sizeof pu, NULL);
        v[i] = probe_clock_ns(CLOCK_THREAD_CPUTIME_ID, NULL) - c0;
    }
    report("tick_cpu", v, REPS);

    /* The same wait on a periodic timer armed once: no settime per tick. */
    {
        struct itimerspec its;
        memset(&its, 0, sizeof its);
        int64_t want = (probe_now_ns() / tick + 2) * tick;
        its.it_value.tv_sec = want / 1000000000LL;
        its.it_value.tv_nsec = want % 1000000000LL;
        its.it_interval.tv_nsec = (long)tick;
        timer_settime(tm, TIMER_ABSTIME, &its, NULL);
        MsgReceivePulse(chid, &pu, sizeof pu, NULL);
        for (int i = 0; i < REPS; i++) {
            int64_t c0 = probe_clock_ns(CLOCK_THREAD_CPUTIME_ID, NULL);
            MsgReceivePulse(chid, &pu, sizeof pu, NULL);
            v[i] = probe_clock_ns(CLOCK_THREAD_CPUTIME_ID, NULL) - c0;
        }
        report("tick_periodic_cpu", v, REPS);
    }

    kill(child, SIGKILL);
    waitpid(child, NULL, 0);
    return 0;
}
