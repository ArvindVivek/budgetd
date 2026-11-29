/*
 * p2_schedset.c - day-1 probe D2: can budgetd demote and restore every thread
 * of a process it did not write, how long does the walk take, and does it
 * still work after budgetd drops every ability it does not need?
 *
 * What it does:
 *   1. Forks a victim with N threads (default 8) at SCHED_FIFO 30 that sleep
 *      in a loop, plus one "spawner" thread that creates a new thread every
 *      50 ms (to see whether a thread born during demotion is born demoted).
 *   2. Reads the victim with DCMD_PROC_INFO and walks its threads with
 *      DCMD_PROC_TIDSTATUS (priority, real_priority, policy, state).
 *   3. Demotes every thread with SchedSet(pid, tid, SCHED_SETPRIO, prio 5),
 *      times the walk with ClockCycles (this is R, capped at 0.5 ms), reads
 *      every thread back with SchedGet, then restores the original prio.
 *   4. Locks abilities down with procmgr_ability() to the set budgetd keeps
 *      (docs/design.md section 9) and repeats step 3.
 *
 * Run as root on the QNX guest:   ./p2_schedset [nthreads]
 *
 * QNX 8.0 APIs (docs/design.md section 8): SchedSet, SchedGet, ClockCycles,
 * SYSPAGE_ENTRY(qtime), devctl, DCMD_PROC_INFO, DCMD_PROC_TIDSTATUS,
 * procmgr_ability.
 */
#include "probe.h"

#include <signal.h>
#include <sys/procmgr.h>
#include <sys/syspage.h>
#include <sys/wait.h>

#define VICTIM_PRIO 30
#define DEMOTE_PRIO 5
#define MAX_TIDS 256
/* Pre-registered reaction cap R (docs/design.md section 5.3). */
#define REACTION_CAP_NS (500 * NS_PER_US)

static void *sleeper(void *arg)
{
    (void)arg;
    for (;;)
        usleep(10 * 1000);
    return NULL;
}

static void *spawner(void *arg)
{
    (void)arg;
    for (;;) {
        usleep(50 * 1000);
        pthread_t t;
        /* Default attributes inherit the creator's scheduling, so a thread
         * born while the spawner is demoted shows whether demotion sticks. */
        if (pthread_create(&t, NULL, sleeper, NULL) != 0)
            return NULL;
        pthread_detach(t);
    }
}

static void victim(int n)
{
    probe_sched_self(SCHED_FIFO, VICTIM_PRIO);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_INHERIT_SCHED);
    for (int i = 1; i < n; i++) {
        pthread_t t;
        pthread_create(&t, &attr, sleeper, NULL);
    }
    pthread_t sp;
    pthread_create(&sp, &attr, spawner, NULL);
    sleeper(NULL);
}

typedef struct {
    int n;
    int tid[MAX_TIDS];
    int prio[MAX_TIDS];
    int real_prio[MAX_TIDS];
} snap_t;

static int snap_cb(void *arg, const procfs_status *st)
{
    snap_t *s = arg;
    if (s->n >= MAX_TIDS)
        return 1;
    s->tid[s->n] = (int)st->tid;
    s->prio[s->n] = st->priority;
    s->real_prio[s->n] = st->real_priority;
    s->n++;
    return 0;
}

static int64_t cycles_to_ns(uint64_t c)
{
    uint64_t cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    return (int64_t)(c / cps * 1000000000ULL + (c % cps) * 1000000000ULL / cps);
}

/* Demote every thread in s to prio, return walk time in ns, or -1. */
static int64_t set_all(pid_t pid, const snap_t *s, const int *prio, int *failed, int *first_err)
{
    *failed = 0;
    *first_err = 0;
    uint64_t c0 = ClockCycles();
    for (int i = 0; i < s->n; i++) {
        struct sched_param sp;
        memset(&sp, 0, sizeof sp);
        sp.sched_priority = prio ? prio[i] : DEMOTE_PRIO;
        if (SchedSet(pid, s->tid[i], SCHED_SETPRIO, &sp) == -1) {
            if (!*first_err)
                *first_err = errno;
            (*failed)++;
        }
    }
    return cycles_to_ns(ClockCycles() - c0);
}

static int check_all(pid_t pid, const snap_t *s, const int *want)
{
    int bad = 0;
    for (int i = 0; i < s->n; i++) {
        struct sched_param sp;
        memset(&sp, 0, sizeof sp);
        if (SchedGet(pid, s->tid[i], &sp) == -1)
            continue; /* the thread may have exited */
        int w = want ? want[i] : DEMOTE_PRIO;
        if (sp.sched_priority != w)
            bad++;
    }
    return bad;
}

static void round_trip(const char *tag, pid_t pid, int fd)
{
    snap_t s = {0};
    if (probe_threads(fd, snap_cb, &s) < 0) {
        probe_result("D2", "tidstatus", "FAIL", "tag=%s err=%s", tag, strerror(errno));
        return;
    }
    probe_result("D2", "tidstatus", s.n > 0 ? "PASS" : "FAIL", "tag=%s threads=%d first_prio=%d",
                 tag, s.n, s.n ? s.prio[0] : -1);

    int failed, err;
    int64_t walk = set_all(pid, &s, NULL, &failed, &err);
    probe_result("D2", "demote", failed == 0 ? "PASS" : "FAIL", "tag=%s threads=%d failed=%d err=%s",
                 tag, s.n, failed, err ? strerror(err) : "none");
    probe_result("D2", "reaction_walk", walk < REACTION_CAP_NS ? "PASS" : "FAIL",
                 "tag=%s walk_ns=%lld threads=%d cap_ns=%lld", tag, (long long)walk, s.n,
                 (long long)REACTION_CAP_NS);
    probe_result("D2", "readback_demoted", check_all(pid, &s, NULL) == 0 ? "PASS" : "FAIL",
                 "tag=%s", tag);

    /* Wait for the spawner to create a thread while demoted. */
    usleep(120 * 1000);
    snap_t after = {0};
    probe_threads(fd, snap_cb, &after);
    int newborn = 0, newborn_high = 0;
    for (int i = 0; i < after.n; i++) {
        int known = 0;
        for (int j = 0; j < s.n; j++)
            if (after.tid[i] == s.tid[j])
                known = 1;
        if (!known) {
            newborn++;
            if (after.real_prio[i] > DEMOTE_PRIO)
                newborn_high++;
        }
    }
    /* INFO: if newborns come out at the victim's old priority, budgetd's
     * rescan timer (S = W/2) is what catches them; the bound includes S. */
    probe_result("D2", "newborn_inherits_demotion", "INFO", "tag=%s newborn=%d above_demote=%d",
                 tag, newborn, newborn_high);

    walk = set_all(pid, &s, s.real_prio, &failed, &err);
    probe_result("D2", "restore", failed == 0 ? "PASS" : "FAIL", "tag=%s failed=%d walk_ns=%lld", tag,
                 failed, (long long)walk);
    probe_result("D2", "readback_restored", check_all(pid, &s, s.real_prio) == 0 ? "PASS" : "FAIL",
                 "tag=%s", tag);
}

int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 8;
    if (n < 1 || n > 64)
        n = 8;

    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 50);

    pid_t pid = fork();
    if (pid == -1)
        probe_die("fork");
    if (pid == 0) {
        victim(n);
        _exit(0);
    }
    usleep(100 * 1000);

    int fd = probe_proc_open(pid);
    if (fd == -1) {
        probe_result("D2", "proc_open", "FAIL", "err=%s", strerror(errno));
        kill(pid, SIGKILL);
        return 1;
    }
    procfs_info info;
    memset(&info, 0, sizeof info);
    int rc = devctl(fd, DCMD_PROC_INFO, &info, sizeof info, NULL);
    probe_result("D2", "proc_info", rc == EOK ? "PASS" : "FAIL",
                 "err=%s pid=%d parent=%d num_threads=%d start_time=%llu", rc ? strerror(rc) : "none",
                 (int)info.pid, (int)info.parent, (int)info.num_threads,
                 (unsigned long long)info.start_time);

    round_trip("full_abilities", pid, fd);

    /* Keep only what budgetd needs (docs/design.md section 9). The
     * subrange on PRIORITY caps how high budgetd may ever set a thread. */
    rc = procmgr_ability(0,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_SCHEDULE,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PRIORITY,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_XPROCESS_QUERY,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_CONNECTION,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PATHSPACE,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PUBLIC_CHANNEL,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SPAWN,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_FORK,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_MEM_PHYS,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_IO,
                         PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_INTERRUPT,
                         PROCMGR_AID_EOL);
    probe_result("D2", "ability_lockdown", rc == EOK ? "PASS" : "FAIL", "err=%s",
                 rc ? strerror(rc) : "none");

    round_trip("locked_abilities", pid, fd);

    /* With FORK locked, fork() must now fail: proves the lockdown took. */
    pid_t again = fork();
    if (again == 0)
        _exit(0);
    probe_result("D2", "lockdown_effective", again == -1 ? "PASS" : "FAIL", "fork_errno=%s",
                 again == -1 ? strerror(errno) : "none (fork allowed)");
    if (again > 0)
        waitpid(again, NULL, 0);

    close(fd);
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return 0;
}
