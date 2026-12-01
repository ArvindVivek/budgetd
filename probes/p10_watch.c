/*
 * p10_watch.c - samples the priority and state of every thread of some
 * processes every 250 us and prints the changes (design 6.1, attack x1).
 *
 *   p10_watch SECONDS PID [PID...]
 *
 * Runs at FIFO 62 on CPU 0 (the loop and the hogs are on CPU 1), reads
 * /proc/<pid>/ctl with DCMD_PROC_TIDSTATUS, keeps every change of (priority,
 * state) in memory and prints them at the end: one line per change,
 * "<ms since start> <pid> <tid> prio <p> <state> blocked_on <pid>". It is a
 * diagnostic: it showed what a server was doing while the loop was late.
 */
#include "probe.h"

#define MAXT 512
#define MAXLOG 200000

typedef struct {
    int32_t pid, tid, prio, state, blocked;
    int64_t t;
} entry_t;

static entry_t g_log[MAXLOG];
static int g_nlog;
static struct { int32_t pid, tid, prio, state; } g_last[MAXT];
static int g_nlast;

static void note(int64_t t, int32_t pid, const procfs_status *st)
{
    int i;
    for (i = 0; i < g_nlast; i++)
        if (g_last[i].pid == pid && g_last[i].tid == (int32_t)st->tid)
            break;
    if (i == g_nlast) {
        if (g_nlast == MAXT)
            return;
        g_nlast++;
        g_last[i].pid = pid;
        g_last[i].tid = (int32_t)st->tid;
        g_last[i].prio = -1;
        g_last[i].state = -1;
    }
    if (g_last[i].prio == st->priority && g_last[i].state == st->state)
        return;
    g_last[i].prio = st->priority;
    g_last[i].state = st->state;
    if (g_nlog < MAXLOG) {
        entry_t *e = &g_log[g_nlog++];
        e->t = t;
        e->pid = pid;
        e->tid = (int32_t)st->tid;
        e->prio = st->priority;
        e->state = st->state;
        e->blocked = st->state == STATE_REPLY || st->state == STATE_SEND ? st->blocked.connect.pid : 0;
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: p10_watch SECONDS PID...\n");
        return 2;
    }
    int secs = atoi(argv[1]);
    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 62);
    int fds[16], pids[16], n = 0;
    for (int i = 2; i < argc && n < 16; i++) {
        pids[n] = atoi(argv[i]);
        fds[n] = probe_proc_open((pid_t)pids[n]);
        n++;
    }
    int64_t t0 = probe_now_ns(), end = t0 + (int64_t)secs * 1000000000LL;
    while (probe_now_ns() < end) {
        int64_t t = probe_now_ns() - t0;
        for (int k = 0; k < n; k++) {
            procfs_status st;
            for (pthread_t tid = 1;; tid = st.tid + 1) {
                memset(&st, 0, sizeof st);
                st.tid = tid;
                if (devctl(fds[k], DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL) != EOK)
                    break;
                note(t, pids[k], &st);
            }
        }
        struct timespec ts = {0, 250000};
        nanosleep(&ts, NULL);
    }
    printf("T0 %lld\n", (long long)t0);
    for (int i = 0; i < g_nlog; i++)
        printf("%lld.%03lld %d %d prio %d state %d blocked_on %d\n", (long long)(g_log[i].t / 1000000),
               (long long)(g_log[i].t / 1000 % 1000), g_log[i].pid, g_log[i].tid, g_log[i].prio, g_log[i].state,
               g_log[i].blocked);
    return 0;
}
