/*
 * plat_qnx.c - plat_ops_t over real QNX 8.0 calls. It holds no policy: every
 * decision is the core's. Return convention: 0 or a positive errno (plat.h).
 *
 * QNX 8.0 APIs (docs/design.md section 8): clock_gettime, clock_getcpuclockid,
 * timer_create, timer_settime, timer_delete, SIGEV_PULSE_INIT, SchedSet,
 * devctl with DCMD_PROC_INFO and DCMD_PROC_TIDSTATUS, opendir/readdir on
 * /proc, shm_open, ftruncate, mmap, kill.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <time.h>
#include <unistd.h>

#include "journal.h"
#include "plat_qnx.h"

#define NS_PER_S 1000000000LL

/* Wakeups pending at once: WINDOW, RESCAN and POLL for every group, plus room. */
#define WAKE_MAX (3 * BUDGET_MAX_GROUPS + 16)
/* Processes the PROC diff tracks. A VM demo runs well under 1000; past this
 * the diff misses the highest pids until the count drops. */
#define PROC_MAX 4096

/* /proc descriptors kept open for the per-tick rescan. */
#define FDC_MAX 64

/* Shared memory object for the journal (design 13): /dev/shmem/budgetd.journal. */
#define JOURNAL_SHM "/budgetd.journal"

struct plat_timer {
    timer_t id;
    int32_t pid;
    int32_t cookie;
};

typedef struct {
    int32_t code, value;
    int64_t abs_ns;
} wake_t;

typedef struct {
    int32_t  pid;
    uint64_t start_ns;
} proc_id_t;

typedef struct {
    int coid;
    int prio;
    void (*event)(const char *line);
    budget_core_t *core;

    void  *jmem;
    size_t jsize;

    timer_t wake_timer;
    int64_t wake_armed_ns; /* abs time the one-shot is armed for, 0 if disarmed */
    int64_t tick_ns;       /* the kernel clock period */

    /* /proc/<pid>/ctl descriptors kept open for the rescan (see q_threads). */
    struct {
        int32_t pid;
        int     fd;
    } fdc[FDC_MAX];
    int fdc_next;
    wake_t  wake[WAKE_MAX]; /* sorted by abs_ns */
    int     nwake;

    proc_id_t snap[PROC_MAX];
    int       nsnap;
    proc_id_t scratch[PROC_MAX];
    int       nscratch;
} platq_t;

static platq_t g_pq;

static int64_t ts_ns(const struct timespec *ts)
{
    return (int64_t)ts->tv_sec * NS_PER_S + ts->tv_nsec;
}

static struct timespec ns_ts(int64_t ns)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ns / NS_PER_S);
    ts.tv_nsec = (long)(ns % NS_PER_S);
    return ts;
}

static int64_t q_now_ns(void *ctx)
{
    (void)ctx;
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1)
        return 0;
    return ts_ns(&ts);
}

/* /proc/<pid>/ctl, falling back to /proc/<pid>/as as the probes do. A gone
 * process is ESRCH so the core can tell "dead" from "refused". */
static int proc_open(int32_t pid, int *fd)
{
    char path[48];
    snprintf(path, sizeof path, "/proc/%d/ctl", (int)pid);
    *fd = open(path, O_RDONLY);
    if (*fd == -1) {
        snprintf(path, sizeof path, "/proc/%d/as", (int)pid);
        *fd = open(path, O_RDONLY);
    }
    if (*fd == -1)
        return errno == ENOENT ? ESRCH : errno;
    return 0;
}

static int q_proc_info(void *ctx, int32_t pid, plat_proc_t *out)
{
    (void)ctx;
    int fd;
    int rc = proc_open(pid, &fd);
    if (rc)
        return rc;
    procfs_info info;
    memset(&info, 0, sizeof info);
    rc = devctl(fd, DCMD_PROC_INFO, &info, sizeof info, NULL);
    close(fd);
    if (rc != EOK)
        return rc;
    out->pid = info.pid;
    out->parent = info.parent;
    out->start_ns = info.start_time;
    out->nthreads = info.num_threads;
    return 0;
}

static int q_proc_cpu_ns(void *ctx, int32_t pid, int64_t *out)
{
    (void)ctx;
    clockid_t clk;
    int rc = clock_getcpuclockid(pid, &clk);
    if (rc)
        return rc;
    struct timespec ts;
    if (clock_gettime(clk, &ts) == -1)
        return errno;
    *out = ts_ns(&ts);
    return 0;
}

static int32_t map_state(int st)
{
    switch (st) {
    case STATE_RUNNING: return PLAT_TS_RUNNING;
    case STATE_READY:   return PLAT_TS_READY;
    case STATE_SEND:    return PLAT_TS_SEND;
    case STATE_REPLY:   return PLAT_TS_REPLY;
    case STATE_RECEIVE: return PLAT_TS_RECEIVE;
    default:            return PLAT_TS_OTHER;
    }
}

/* DCMD_PROC_TIDSTATUS: ask for tid t, get the thread with the next tid >= t,
 * ESRCH when none is left. Returns 0 at the end of the list, else the errno;
 * *seen is how many threads were reported. */
static int walk_fd(int fd, int (*cb)(void *arg, const plat_thread_t *t), void *arg, int *seen)
{
    procfs_status st;
    int rc;
    *seen = 0;
    for (pthread_t tid = 1;; tid = st.tid + 1) {
        memset(&st, 0, sizeof st);
        st.tid = tid;
        rc = devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL);
        if (rc == ESRCH)
            return 0;
        if (rc != EOK)
            return rc;
        plat_thread_t t;
        memset(&t, 0, sizeof t);
        t.tid = st.tid;
        t.prio = st.priority;
        t.real_prio = st.real_priority;
        t.policy = st.policy;
        t.state = map_state(st.state);
        if (t.state == PLAT_TS_SEND || t.state == PLAT_TS_REPLY)
            t.blocked_pid = st.blocked.connect.pid;
        t.start_ns = st.start_time;
        t.cpu_ns = st.sutime;
        (*seen)++;
        if (cb(arg, &t))
            return 0;
    }
}

/* A lowered group is walked on every tick (design 11, r29). Opening
 * /proc/<pid>/ctl costs more than the walk of a small process (probe D7:
 * 8.3 us against 3.1 us for one thread), so the descriptor is kept. A process
 * that has died, or been replaced under the same pid, answers the first call
 * with an error or with no thread at all (a live process always has one);
 * then the descriptor is dropped and one fresh open settles it. */
static int q_threads(void *ctx, int32_t pid,
                     int (*cb)(void *arg, const plat_thread_t *t), void *arg)
{
    platq_t *q = ctx;
    int seen, rc;
    for (int i = 0; i < FDC_MAX; i++) {
        if (q->fdc[i].fd <= 0 || q->fdc[i].pid != pid)
            continue;
        rc = walk_fd(q->fdc[i].fd, cb, arg, &seen);
        if (rc == 0 && seen > 0)
            return 0;
        close(q->fdc[i].fd);
        q->fdc[i].fd = 0;
        if (seen > 0)
            return rc;
        break;
    }
    int fd;
    rc = proc_open(pid, &fd);
    if (rc)
        return rc;
    rc = walk_fd(fd, cb, arg, &seen);
    if (rc != 0 || seen == 0) {
        close(fd);
        return rc;
    }
    int slot = -1;
    for (int i = 0; i < FDC_MAX && slot < 0; i++)
        if (q->fdc[i].fd <= 0)
            slot = i;
    if (slot < 0) {
        slot = q->fdc_next++ % FDC_MAX;
        close(q->fdc[slot].fd);
    }
    q->fdc[slot].pid = pid;
    q->fdc[slot].fd = fd;
    return 0;
}

/* One thread by tid with SchedGet: a kernel call, with no procfs request to
 * wait for (probe D11, design 5.3.4). Only the fields the core reads. */
static int q_thread_info(void *ctx, int32_t pid, int32_t tid, plat_thread_t *out)
{
    (void)ctx;
    struct sched_param p;
    memset(&p, 0, sizeof p);
    int policy = SchedGet(pid, tid, &p);
    if (policy == -1)
        return errno;
    memset(out, 0, sizeof *out);
    out->tid = tid;
    out->prio = p.sched_curpriority;
    out->real_prio = p.sched_priority;
    out->policy = policy;
    return 0;
}

static int q_procs(void *ctx, int (*cb)(void *arg, const plat_proc_t *p), void *arg)
{
    DIR *d = opendir("/proc");
    if (!d)
        return errno;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        char *end;
        long pid = strtol(e->d_name, &end, 10);
        if (end == e->d_name || *end != '\0' || pid <= 0)
            continue; /* "self", "boot", "mount" and the like */
        plat_proc_t p;
        if (q_proc_info(ctx, (int32_t)pid, &p))
            continue; /* exited between readdir and devctl */
        if (cb(arg, &p))
            break;
    }
    closedir(d);
    return 0;
}

static int q_set_prio(void *ctx, int32_t pid, int32_t tid, int32_t prio)
{
    (void)ctx;
    struct sched_param p;
    memset(&p, 0, sizeof p);
    p.sched_priority = prio;
    /* SCHED_SETPRIO keeps the thread's policy and changes only its priority. */
    if (SchedSet(pid, tid, SCHED_SETPRIO, &p) == -1)
        return errno;
    return 0;
}

/* A timer on another process's CPU-time clock. The event does not need
 * MsgRegisterEvent (timer_create.html). EAGAIN means that clock already has
 * a timer; the core then falls back to poll mode. */
static int q_cpu_timer_create(void *ctx, int32_t pid, int32_t cookie, plat_timer_t **out)
{
    platq_t *q = ctx;
    clockid_t clk;
    int rc = clock_getcpuclockid(pid, &clk);
    if (rc)
        return rc;
    plat_timer_t *t = calloc(1, sizeof *t);
    if (!t)
        return ENOMEM;
    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    SIGEV_PULSE_INIT(&ev, q->coid, q->prio, _PULSE_CODE_MINAVAIL + BUDGET_PULSE_EXHAUSTED, 0);
    ev.sigev_value.sival_int = cookie;
    if (timer_create(clk, &ev, &t->id) == -1) {
        rc = errno;
        free(t);
        return rc;
    }
    t->pid = pid;
    t->cookie = cookie;
    *out = t;
    return 0;
}

static int q_cpu_timer_arm(void *ctx, plat_timer_t *t, int64_t delta_ns)
{
    (void)ctx;
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    /* An all-zero it_value disarms, so "already over" still fires at once. */
    its.it_value = ns_ts(delta_ns > 0 ? delta_ns : 1);
    if (timer_settime(t->id, 0, &its, NULL) == -1)
        return errno;
    return 0;
}

static int q_cpu_timer_destroy(void *ctx, plat_timer_t *t)
{
    (void)ctx;
    int rc = 0;
    if (timer_delete(t->id) == -1)
        rc = errno;
    free(t);
    return rc;
}

static int q_journal_put(void *ctx, const plat_jrec_t *rec)
{
    platq_t *q = ctx;
    return journal_put(q->jmem, rec);
}

static int q_journal_del(void *ctx, int32_t pid, int32_t tid)
{
    platq_t *q = ctx;
    return journal_del(q->jmem, pid, tid);
}

static int q_journal_each(void *ctx, int (*cb)(void *arg, const plat_jrec_t *rec), void *arg)
{
    platq_t *q = ctx;
    return journal_each(q->jmem, cb, arg);
}

static int q_journal_clear(void *ctx)
{
    platq_t *q = ctx;
    return journal_clear(q->jmem);
}

/* The journal lives in shared memory so it outlives a kill -9 of budgetd
 * (design 13). journal_attach keeps a valid journal and formats anything else. */
static int journal_open(platq_t *q)
{
    q->jsize = journal_bytes(JOURNAL_SLOTS);
    int fd = shm_open(JOURNAL_SHM, O_RDWR | O_CREAT, 0600);
    if (fd == -1)
        return errno;
    if (ftruncate(fd, (off_t)q->jsize) == -1) {
        int rc = errno;
        close(fd);
        return rc;
    }
    void *mem = mmap(NULL, q->jsize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    int rc = mem == MAP_FAILED ? errno : 0;
    close(fd);
    if (rc)
        return rc;
    q->jmem = mem;
    return journal_attach(mem, q->jsize);
}

/* Point the one wake timer at the earliest pending wakeup.
 *
 * A timer expires at the first clock tick at or after its time. A POLL or
 * RESCAN entry is asked for "at the next tick", a multiple of the tick period,
 * and the kernel's tick edge sits within tens of microseconds of that multiple,
 * before it on some boots and after it on others (probe D8). Armed at the
 * multiple itself the timer is served at the next edge or the one after,
 * depending on the boot: a tick late half the time. So a tick-kind entry arms
 * the timer half a tick earlier, in the middle of the interval, which the next
 * tick edge serves whichever side of the multiple it falls.
 *
 * A periodic timer with the tick as its interval, which this code used until
 * 2026-12-01, saves a system call per tick (probe D7: 12.1 us of CPU per tick
 * cycle for a one-shot, 4.4 us for a periodic timer armed once) but it is not
 * served at every tick: it expires at a tick edge, is due again one period
 * after, and on a boot whose ticks are a little shorter than the period that
 * is just after the next edge, so the pulses came every second tick, a poll
 * found the exhaustion a tick late in 98% of the windows of that boot, and
 * S2's overshoot was 1.9 ms instead of 0.9 ms (kernel trace of 2026-12-01,
 * design 5.3.2). A one-shot per tick costs about 0.8% of a CPU more. */
static int wake_rearm(platq_t *q)
{
    int64_t want = q->nwake ? q->wake[0].abs_ns : 0;
    if (want == q->wake_armed_ns)
        return 0;
    struct itimerspec its;
    memset(&its, 0, sizeof its);
    if (want > 0) {
        int64_t now = q_now_ns(q);
        int64_t arm = want;
        int code = q->wake[0].code;
        if ((code == BUDGET_PULSE_POLL || code == BUDGET_PULSE_RESCAN) && q->tick_ns > 0)
            arm = want - q->tick_ns / 2;
        if (arm <= now)
            arm = now + 1;
        its.it_value = ns_ts(arm);
    }
    if (timer_settime(q->wake_timer, TIMER_ABSTIME, &its, NULL) == -1)
        return errno;
    q->wake_armed_ns = want;
    return 0;
}

static void wake_remove(platq_t *q, int32_t code, int32_t value)
{
    for (int i = 0; i < q->nwake; i++) {
        if (q->wake[i].code == code && q->wake[i].value == value) {
            memmove(&q->wake[i], &q->wake[i + 1], (size_t)(q->nwake - i - 1) * sizeof q->wake[0]);
            q->nwake--;
            return;
        }
    }
}

static int q_wake_at(void *ctx, int32_t code, int32_t value, int64_t abs_ns)
{
    platq_t *q = ctx;
    wake_remove(q, code, value);
    if (q->nwake == WAKE_MAX)
        return ENOSPC;
    if (abs_ns < 1)
        abs_ns = 1; /* 0 would disarm the timer */
    int i = q->nwake;
    while (i > 0 && q->wake[i - 1].abs_ns > abs_ns) {
        q->wake[i] = q->wake[i - 1];
        i--;
    }
    q->wake[i].code = code;
    q->wake[i].value = value;
    q->wake[i].abs_ns = abs_ns;
    q->nwake++;
    return wake_rearm(q);
}

static int q_wake_cancel(void *ctx, int32_t code, int32_t value)
{
    platq_t *q = ctx;
    wake_remove(q, code, value);
    return wake_rearm(q);
}

static int q_kill_proc(void *ctx, int32_t pid)
{
    (void)ctx;
    if (kill(pid, SIGKILL) == -1)
        return errno;
    return 0;
}

static void q_event(void *ctx, const char *line)
{
    platq_t *q = ctx;
    if (q->event)
        q->event(line);
}

void plat_qnx_on_wake(void)
{
    platq_t *q = &g_pq;
    int64_t now = q_now_ns(q);
    /* Take the due entries out before calling the core: core_pulse re-arms
     * through wake_at, which edits this list.
     *
     * POLL and RESCAN are asked for "at the next tick", and a pulse is a
     * tick. On some boots the kernel's tick edge sits within a few tens of
     * microseconds of a multiple of the tick period in CLOCK_MONOTONIC (probe
     * D8): then the pulse of the tick can be read as a hair before the time
     * asked for, and honoring only entries that are strictly due would answer
     * every other tick, so a group would be polled every 2 ms instead of every
     * 1 ms (probe D9 and design 5.3.2). An entry of these two kinds is
     * therefore due when it falls within half a tick of the pulse. WINDOW and
     * the rest keep the strict rule: the core ignores a window edge that comes
     * early. */
    int64_t slack = q->tick_ns / 2;
    wake_t due[WAKE_MAX];
    int ndue = 0;
    for (int i = 0; i < q->nwake;) {
        const wake_t *w = &q->wake[i];
        int tick_kind = w->code == BUDGET_PULSE_POLL || w->code == BUDGET_PULSE_RESCAN;
        if (w->abs_ns <= now || (tick_kind && w->abs_ns <= now + slack)) {
            due[ndue++] = *w;
            memmove(&q->wake[i], &q->wake[i + 1], (size_t)(q->nwake - i - 1) * sizeof q->wake[0]);
            q->nwake--;
        } else {
            i++;
        }
    }
    /* The one-shot has expired whatever it was armed for. wake_at re-arms as
     * the core adds wakeups, and the last call settles the case where it
     * added none. */
    q->wake_armed_ns = -1;
    for (int i = 0; i < ndue; i++)
        if (q->core)
            core_pulse(q->core, due[i].code, due[i].value);
    int rc = wake_rearm(q);
    if (rc)
        fprintf(stderr, "budgetd: wake timer: %s\n", strerror(rc));
}

static int snap_add(void *arg, const plat_proc_t *p)
{
    platq_t *q = arg;
    if (q->nscratch == PROC_MAX)
        return 1;
    q->scratch[q->nscratch].pid = p->pid;
    q->scratch[q->nscratch].start_ns = p->start_ns;
    q->nscratch++;
    return 0;
}

static int proc_id_cmp(const void *a, const void *b)
{
    const proc_id_t *x = a, *y = b;
    return (x->pid > y->pid) - (x->pid < y->pid);
}

/* Read the process list into scratch, sorted by pid. */
static int snap_take(platq_t *q)
{
    q->nscratch = 0;
    int rc = q_procs(q, snap_add, q);
    if (rc)
        return rc;
    qsort(q->scratch, (size_t)q->nscratch, sizeof q->scratch[0], proc_id_cmp);
    return 0;
}

static void proc_changed(platq_t *q, int32_t pid)
{
    if (q->core)
        core_pulse(q->core, BUDGET_PULSE_PROC, pid);
}

void plat_qnx_on_procmgr(void)
{
    platq_t *q = &g_pq;
    int rc = snap_take(q);
    if (rc) {
        fprintf(stderr, "budgetd: reading /proc: %s\n", strerror(rc));
        return;
    }
    /* Both lists are sorted by pid. (pid, start_ns) is the identity, so a
     * reused pid counts as a change too. core_pulse only reads processes,
     * so walking our own arrays across it is safe. */
    int i = 0, j = 0;
    while (i < q->nsnap || j < q->nscratch) {
        if (j == q->nscratch || (i < q->nsnap && q->snap[i].pid < q->scratch[j].pid)) {
            proc_changed(q, q->snap[i++].pid);
        } else if (i == q->nsnap || q->scratch[j].pid < q->snap[i].pid) {
            proc_changed(q, q->scratch[j++].pid);
        } else {
            if (q->snap[i].start_ns != q->scratch[j].start_ns)
                proc_changed(q, q->scratch[j].pid);
            i++;
            j++;
        }
    }
    memcpy(q->snap, q->scratch, (size_t)q->nscratch * sizeof q->snap[0]);
    q->nsnap = q->nscratch;
}

void plat_qnx_bind(budget_core_t *c)
{
    g_pq.core = c;
}

int plat_qnx_init(plat_ops_t *ops, int coid, int pulse_prio,
                  void (*event)(const char *line))
{
    platq_t *q = &g_pq;
    memset(q, 0, sizeof *q);
    q->coid = coid;
    q->prio = pulse_prio;
    q->event = event;

    int rc = journal_open(q);
    if (rc) {
        fprintf(stderr, "budgetd: journal /dev/shmem%s: %s\n", JOURNAL_SHM, strerror(rc));
        return rc;
    }

    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    SIGEV_PULSE_INIT(&ev, coid, pulse_prio, _PULSE_CODE_MINAVAIL + PLATQ_PULSE_WAKE, 0);
    if (timer_create(CLOCK_MONOTONIC, &ev, &q->wake_timer) == -1) {
        rc = errno;
        fprintf(stderr, "budgetd: wake timer: %s\n", strerror(rc));
        return rc;
    }

    struct timespec res;
    q->tick_ns = clock_getres(CLOCK_MONOTONIC, &res) == 0 ? ts_ns(&res) : 0;

    rc = snap_take(q);
    if (rc) {
        fprintf(stderr, "budgetd: reading /proc: %s\n", strerror(rc));
        return rc;
    }
    memcpy(q->snap, q->scratch, (size_t)q->nscratch * sizeof q->snap[0]);
    q->nsnap = q->nscratch;

    memset(ops, 0, sizeof *ops);
    ops->ctx = q;
    ops->now_ns = q_now_ns;
    ops->proc_info = q_proc_info;
    ops->proc_cpu_ns = q_proc_cpu_ns;
    ops->threads = q_threads;
    ops->thread_info = q_thread_info;
    ops->procs = q_procs;
    ops->set_prio = q_set_prio;
    ops->cpu_timer_create = q_cpu_timer_create;
    ops->cpu_timer_arm = q_cpu_timer_arm;
    ops->cpu_timer_destroy = q_cpu_timer_destroy;
    ops->journal_put = q_journal_put;
    ops->journal_del = q_journal_del;
    ops->journal_each = q_journal_each;
    ops->journal_clear = q_journal_clear;
    ops->wake_at = q_wake_at;
    ops->wake_cancel = q_wake_cancel;
    ops->kill_proc = q_kill_proc;
    ops->event = q_event;
    return 0;
}
