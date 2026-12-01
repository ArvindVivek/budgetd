/*
 * p11_procfs_latency.c - how long does a procfs request about a process take
 * while one of its threads is running? (design 5.3.4)
 *
 * Budgetd reads a member's identity (open /proc/<pid>/ctl, DCMD_PROC_INFO)
 * and thread list on every restore and rescan. Scenario S11 (c) with a
 * server that works 24 ms per message showed those calls taking up to 17 ms,
 * with the server's thread running on the other CPU: Budgetd's own events
 * came 6 to 9 ms late and the protected loop missed deadlines (attack x1).
 * This probe isolates the call.
 *
 * A child process has one thread that runs a loop on CPU 1 (FIFO 30), in one
 * of three ways:
 *   idle      the thread sleeps (the baseline)
 *   user      it spins without a system call (reads the time stamp counter)
 *   syscall   it spins on clock_gettime(CLOCK_THREAD_CPUTIME_ID), as `hog`
 *             and `srv` do
 * The parent (FIFO 60, CPU 0) times 2000 rounds of open + DCMD_PROC_INFO +
 * close of the child's /proc/<pid>/ctl, 1 ms apart, and prints median, 99th
 * percentile and maximum. An optional first argument pins the parent to
 * another CPU (default 0).
 *
 * Output: PROBE D11 <mode> INFO median_us=.. p99_us=.. max_us=.. over_1ms=..
 */
#include "probe.h"

#include <signal.h>
#include <sys/syspage.h>
#include <sys/wait.h>

#define ROUNDS 2000

static int cmp64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

static void child(const char *mode)
{
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, 30);
    if (!strcmp(mode, "idle")) {
        for (;;)
            sleep(1);
    }
    if (!strcmp(mode, "user")) {
        volatile uint64_t x = 0;
        for (;;)
            x += ClockCycles();
    }
    for (;;) {
        struct timespec ts;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    }
}

int main(int argc, char **argv)
{
    int cpu = argc > 1 ? atoi(argv[1]) : 0;
    const char *modes[] = {"idle", "user", "syscall"};
    for (int m = 0; m < 3; m++) {
        pid_t pid = fork();
        if (pid == 0) {
            child(modes[m]);
            _exit(0);
        }
        usleep(100 * 1000);
        probe_pin_self(cpu);
        probe_sched_self(SCHED_FIFO, 60);
        static int64_t v[ROUNDS];
        char path[48];
        snprintf(path, sizeof path, "/proc/%d/ctl", (int)pid);
        const char *what[] = {"open+info+close", "info on a kept descriptor", "SchedSet", "CPU clock read"};
        int keep = open(path, O_RDONLY);
        clockid_t clk;
        clock_getcpuclockid(pid, &clk);
        for (int w = 0; w < 4; w++) {
            for (int i = 0; i < ROUNDS; i++) {
                int64_t t0 = probe_now_ns();
                procfs_info info;
                memset(&info, 0, sizeof info);
                if (w == 0) {
                    int fd = open(path, O_RDONLY);
                    if (fd != -1) {
                        devctl(fd, DCMD_PROC_INFO, &info, sizeof info, NULL);
                        close(fd);
                    }
                } else if (w == 1) {
                    devctl(keep, DCMD_PROC_INFO, &info, sizeof info, NULL);
                } else if (w == 2) {
                    struct sched_param sp;
                    memset(&sp, 0, sizeof sp);
                    sp.sched_priority = 30;
                    SchedSet(pid, 1, SCHED_SETPRIO, &sp);
                } else {
                    struct timespec ts;
                    clock_gettime(clk, &ts);
                }
                v[i] = probe_now_ns() - t0;
                usleep(1000);
            }
            int over = 0;
            for (int i = 0; i < ROUNDS; i++)
                if (v[i] > 1000000)
                    over++;
            qsort(v, ROUNDS, sizeof v[0], cmp64);
            char tag[64];
            snprintf(tag, sizeof tag, "%s", modes[m]);
            probe_result("D11", tag, "INFO", "%s: parent_cpu=%d median_us=%lld p99_us=%lld max_us=%lld over_1ms=%d of %d",
                         what[w], cpu, (long long)(v[ROUNDS / 2] / 1000), (long long)(v[ROUNDS * 99 / 100] / 1000),
                         (long long)(v[ROUNDS - 1] / 1000), over, ROUNDS);
        }
        close(keep);
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        probe_sched_self(SCHED_FIFO, 10);
    }
    return 0;
}
