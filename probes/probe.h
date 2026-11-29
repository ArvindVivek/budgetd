/*
 * probe.h - helpers shared by the day-1 probes. QNX 8.0 only.
 *
 * Every probe prints machine-readable result lines:
 *     PROBE <id> <check> PASS|FAIL|INFO <detail>
 * and docs/day1-probes.md says what each line decides.
 *
 * APIs used here (URLs in docs/design.md section 8):
 *   ThreadCtl(_NTO_TCTL_RUNMASK), pthread_setschedparam, clock_gettime,
 *   clock_getres, devctl(DCMD_PROC_TIDSTATUS / DCMD_PROC_INFO).
 */
#ifndef BUDGET_PROBE_H
#define BUDGET_PROBE_H

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <devctl.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>

#define NS_PER_MS 1000000LL
#define NS_PER_US 1000LL

static inline int64_t probe_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static inline int64_t probe_clock_ns(clockid_t clk, int *err)
{
    struct timespec ts;
    if (clock_gettime(clk, &ts) != 0) {
        if (err) *err = errno;
        return -1;
    }
    if (err) *err = 0;
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static inline int64_t probe_tick_ns(void)
{
    struct timespec res;
    if (clock_getres(CLOCK_MONOTONIC, &res) != 0)
        return -1;
    return (int64_t)res.tv_sec * 1000000000LL + res.tv_nsec;
}

__attribute__((format(printf, 4, 5)))
static inline void probe_result(const char *id, const char *check, const char *verdict,
                                const char *fmt, ...)
{
    va_list ap;
    printf("PROBE %s %s %s ", id, check, verdict);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

static inline void probe_die(const char *what)
{
    fprintf(stderr, "probe: %s failed: %s\n", what, strerror(errno));
    exit(2);
}

/* Pin the calling thread to one CPU. QNX only lets a thread set its own
 * runmask (ThreadCtl returns EPERM/ENOTSUP for other processes), so every
 * process and thread in the probes pins itself. */
static inline void probe_pin_self(int cpu)
{
    uintptr_t mask = (uintptr_t)1 << cpu;
    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)mask) == -1)
        probe_die("ThreadCtl(_NTO_TCTL_RUNMASK)");
}

/* Set the calling thread's policy and priority. */
static inline void probe_sched_self(int policy, int prio)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    int rc = pthread_setschedparam(pthread_self(), policy, &sp);
    if (rc != 0) {
        errno = rc;
        probe_die("pthread_setschedparam");
    }
}

/* Burn CPU for ns of wall time. */
static inline void probe_spin_ns(int64_t ns)
{
    int64_t end = probe_now_ns() + ns;
    while (probe_now_ns() < end) {
    }
}

/* Open /proc/<pid>/ctl read-only for the DCMD_PROC_* calls. Returns fd or -1. */
static inline int probe_proc_open(pid_t pid)
{
    char path[64];
    snprintf(path, sizeof path, "/proc/%d/ctl", (int)pid);
    int fd = open(path, O_RDONLY);
    if (fd == -1) {
        /* Older docs use /proc/<pid>/as; record which one worked. */
        snprintf(path, sizeof path, "/proc/%d/as", (int)pid);
        fd = open(path, O_RDONLY);
    }
    return fd;
}

/* Walk threads with DCMD_PROC_TIDSTATUS: ask for tid t, the kernel returns
 * the thread with the next tid >= t, then ESRCH when none is left. */
typedef int (*probe_thread_cb)(void *arg, const procfs_status *st);

static inline int probe_threads(int fd, probe_thread_cb cb, void *arg)
{
    procfs_status st;
    int n = 0;
    for (pthread_t tid = 1;; tid = st.tid + 1) {
        memset(&st, 0, sizeof st);
        st.tid = tid;
        int rc = devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL);
        if (rc == ESRCH)
            break;
        if (rc != EOK) {
            errno = rc;
            return -1;
        }
        n++;
        if (cb && cb(arg, &st))
            break;
    }
    return n;
}

#endif /* BUDGET_PROBE_H */
