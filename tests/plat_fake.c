/* plat_fake.c - see plat_fake.h. */
#include "plat_fake.h"
#include "journal.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define FAKE_MAX_TIMERS 128
#define FAKE_MAX_WAKES  128
#define FAKE_MAX_ERRS   32

typedef struct {
    int           live;
    plat_proc_t   info;
    plat_thread_t th[FAKE_MAX_THREADS];
    int           nth;
    int           eagain;
    int           timer_err;
    int           threads_err;
} fake_proc_t;

struct plat_timer {
    int     used;
    int32_t pid;
    int32_t cookie;
    int     armed;
    int64_t arm_cpu;
    int64_t delta;
};

typedef struct {
    int     used;
    int32_t code, value;
    int64_t at;
} fake_wake_t;

typedef struct {
    int32_t tid;
    int     err;
} fake_err_t;

static struct {
    int64_t           now;
    int64_t           prio_cost;
    int               threads_reads;   /* calls of the threads op */
    int               proc_info_reads; /* calls of the proc_info op */
    fake_proc_t       procs[FAKE_MAX_PROCS];
    struct plat_timer timers[FAKE_MAX_TIMERS];
    fake_wake_t       wakes[FAKE_MAX_WAKES];
    fake_err_t        prio_errs[FAKE_MAX_ERRS];
    char              events[FAKE_MAX_EVENTS][FAKE_EVENT_LEN];
    int               nevents;
    fake_call_t       calls[FAKE_MAX_CALLS];
    int               ncalls;
    size_t            jsize;
} F;

/* uint64_t storage keeps the journal's 8-byte slots aligned. */
static uint64_t journal_buf[(sizeof(uint32_t) * 4 + JOURNAL_SLOTS * sizeof(plat_jrec_t)) / 8 + 1];

static fake_proc_t *proc(int32_t pid)
{
    for (int i = 0; i < FAKE_MAX_PROCS; i++)
        if (F.procs[i].live && F.procs[i].info.pid == pid)
            return &F.procs[i];
    return NULL;
}

static void log_call(fake_call_kind_t kind, int32_t pid, int32_t tid, int32_t a, int32_t b,
                     int64_t ns1, int64_t ns2, int err)
{
    if (F.ncalls >= FAKE_MAX_CALLS)
        return;
    fake_call_t *k = &F.calls[F.ncalls++];
    k->kind = kind;
    k->pid = pid;
    k->tid = tid;
    k->a = a;
    k->b = b;
    k->ns1 = ns1;
    k->ns2 = ns2;
    k->err = err;
}

/* ---- the ops ---- */

static int64_t op_now(void *ctx)
{
    (void)ctx;
    return F.now;
}

static int op_proc_info(void *ctx, int32_t pid, plat_proc_t *out)
{
    (void)ctx;
    F.proc_info_reads++;
    fake_proc_t *p = proc(pid);
    if (!p)
        return ESRCH;
    *out = p->info;
    out->nthreads = (uint32_t)p->nth;
    return 0;
}

static int op_proc_cpu(void *ctx, int32_t pid, int64_t *out)
{
    (void)ctx;
    int64_t v = fake_proc_cpu(pid);
    if (v < 0)
        return ESRCH;
    *out = v;
    return 0;
}

static int op_threads(void *ctx, int32_t pid, int (*cb)(void *, const plat_thread_t *), void *arg)
{
    (void)ctx;
    fake_proc_t *p = proc(pid);
    if (!p)
        return ESRCH;
    F.threads_reads++;
    if (p->threads_err)
        return p->threads_err;
    for (int i = 0; i < p->nth; i++) {
        plat_thread_t t = p->th[i];   /* a copy, like a procfs read */
        if (cb(arg, &t))
            break;
    }
    return 0;
}

static int op_thread_info(void *ctx, int32_t pid, int32_t tid, plat_thread_t *out)
{
    (void)ctx;
    fake_proc_t *p = proc(pid);
    if (!p)
        return ESRCH;
    if (p->threads_err)
        return p->threads_err;
    for (int i = 0; i < p->nth; i++)
        if (p->th[i].tid == tid) {
            *out = p->th[i];
            return 0;
        }
    return ESRCH;
}

static int op_procs(void *ctx, int (*cb)(void *, const plat_proc_t *), void *arg)
{
    (void)ctx;
    for (int i = 0; i < FAKE_MAX_PROCS; i++)
        if (F.procs[i].live) {
            plat_proc_t pi = F.procs[i].info;
            if (cb(arg, &pi))
                break;
        }
    return 0;
}

static int op_set_prio(void *ctx, int32_t pid, int32_t tid, int32_t prio)
{
    (void)ctx;
    int err = 0;
    for (int i = 0; i < FAKE_MAX_ERRS; i++)
        if (F.prio_errs[i].err && F.prio_errs[i].tid == tid)
            err = F.prio_errs[i].err;
    plat_thread_t *t = fake_thread(pid, tid);
    if (!err && !t)
        err = ESRCH;
    if (!err) {
        t->prio = prio;
        t->real_prio = prio;
    }
    F.now += F.prio_cost;
    log_call(FAKE_CALL_PRIO, pid, tid, prio, 0, 0, 0, err);
    return err;
}

static int op_timer_create(void *ctx, int32_t pid, int32_t cookie, plat_timer_t **out)
{
    (void)ctx;
    fake_proc_t *p = proc(pid);
    if (!p)
        return ESRCH;
    if (p->timer_err)
        return p->timer_err;
    if (p->eagain)
        return EAGAIN;
    for (int i = 0; i < FAKE_MAX_TIMERS; i++)
        if (F.timers[i].used && F.timers[i].pid == pid)
            return EAGAIN;   /* one timer per clock, as on QNX */
    for (int i = 0; i < FAKE_MAX_TIMERS; i++)
        if (!F.timers[i].used) {
            memset(&F.timers[i], 0, sizeof F.timers[i]);
            F.timers[i].used = 1;
            F.timers[i].pid = pid;
            F.timers[i].cookie = cookie;
            *out = &F.timers[i];
            return 0;
        }
    return EAGAIN;
}

static int op_timer_arm(void *ctx, plat_timer_t *t, int64_t delta)
{
    (void)ctx;
    if (!t || !t->used)
        return EINVAL;
    t->armed = delta > 0;
    t->delta = delta;
    t->arm_cpu = fake_proc_cpu(t->pid);
    return 0;
}

static int op_timer_destroy(void *ctx, plat_timer_t *t)
{
    (void)ctx;
    if (!t || !t->used)
        return EINVAL;
    t->used = 0;
    return 0;
}

static int op_jput(void *ctx, const plat_jrec_t *rec)
{
    (void)ctx;
    int err = journal_put(journal_buf, rec);
    log_call(FAKE_CALL_JPUT, rec->pid, rec->tid, rec->saved_prio, rec->bg_prio, 0, 0, err);
    return err;
}

static int op_jdel(void *ctx, int32_t pid, int32_t tid)
{
    (void)ctx;
    int err = journal_del(journal_buf, pid, tid);
    log_call(FAKE_CALL_JDEL, pid, tid, 0, 0, 0, 0, err);
    return err;
}

static int op_jeach(void *ctx, int (*cb)(void *, const plat_jrec_t *), void *arg)
{
    (void)ctx;
    return journal_each(journal_buf, cb, arg);
}

static int op_jclear(void *ctx)
{
    (void)ctx;
    return journal_clear(journal_buf);
}

static int op_wake_at(void *ctx, int32_t code, int32_t value, int64_t at)
{
    (void)ctx;
    int free_slot = -1;
    for (int i = 0; i < FAKE_MAX_WAKES; i++) {
        if (F.wakes[i].used && F.wakes[i].code == code && F.wakes[i].value == value) {
            F.wakes[i].at = at;
            return 0;
        }
        if (!F.wakes[i].used && free_slot < 0)
            free_slot = i;
    }
    if (free_slot < 0)
        return ENOSPC;
    F.wakes[free_slot].used = 1;
    F.wakes[free_slot].code = code;
    F.wakes[free_slot].value = value;
    F.wakes[free_slot].at = at;
    return 0;
}

static int op_wake_cancel(void *ctx, int32_t code, int32_t value)
{
    (void)ctx;
    for (int i = 0; i < FAKE_MAX_WAKES; i++)
        if (F.wakes[i].used && F.wakes[i].code == code && F.wakes[i].value == value)
            F.wakes[i].used = 0;
    return 0;
}

static int op_kill(void *ctx, int32_t pid)
{
    (void)ctx;
    log_call(FAKE_CALL_KILL, pid, 0, 0, 0, 0, 0, 0);
    fake_exit_proc(pid);
    return 0;
}

static void op_event(void *ctx, const char *line)
{
    (void)ctx;
    if (F.nevents >= FAKE_MAX_EVENTS)
        return;
    snprintf(F.events[F.nevents++], FAKE_EVENT_LEN, "%s", line);
}

static const plat_ops_t fake_ops = {
    .ctx = NULL,
    .now_ns = op_now,
    .proc_info = op_proc_info,
    .proc_cpu_ns = op_proc_cpu,
    .threads = op_threads,
    .thread_info = op_thread_info,
    .procs = op_procs,
    .set_prio = op_set_prio,
    .cpu_timer_create = op_timer_create,
    .cpu_timer_arm = op_timer_arm,
    .cpu_timer_destroy = op_timer_destroy,
    .journal_put = op_jput,
    .journal_del = op_jdel,
    .journal_each = op_jeach,
    .journal_clear = op_jclear,
    .wake_at = op_wake_at,
    .wake_cancel = op_wake_cancel,
    .kill_proc = op_kill,
    .event = op_event,
};

/* ---- setup ---- */

int fake_proc_info_reads(void)
{
    return F.proc_info_reads;
}

int fake_threads_reads(void)
{
    return F.threads_reads;
}

void fake_init(void)
{
    memset(&F, 0, sizeof F);
    F.now = FAKE_T0;
    fake_journal_slots(JOURNAL_SLOTS);
}

const plat_ops_t *fake_plat(void)
{
    return &fake_ops;
}

core_opts_t fake_opts(void)
{
    core_opts_t o;
    memset(&o, 0, sizeof o);
    o.tick_ns = 1000000;
    o.reaction_cap_ns = 500000;
    o.kernel_timer = 1;   /* most suites test the kernel-timer path; poll-all has its own cases */
    return o;
}

void fake_journal_slots(uint32_t slots)
{
    if (slots < 1 || slots > JOURNAL_SLOTS)
        slots = JOURNAL_SLOTS;
    memset(journal_buf, 0, sizeof journal_buf);
    F.jsize = journal_bytes(slots);
    journal_attach(journal_buf, F.jsize);
}

void *fake_journal_mem(void)
{
    return journal_buf;
}

size_t fake_journal_size(void)
{
    return F.jsize;
}

budget_group_cfg_t fake_cfg(const char *name, int64_t window_ns, int64_t budget_ns, int32_t bg_prio)
{
    budget_group_cfg_t g;
    memset(&g, 0, sizeof g);
    snprintf(g.name, sizeof g.name, "%s", name);
    g.window_ns = window_ns;
    g.budget_ns = budget_ns;
    g.bg_prio = bg_prio;
    return g;
}

budget_join_t fake_join(const char *group, int32_t pid, uint32_t kind)
{
    budget_join_t j;
    memset(&j, 0, sizeof j);
    snprintf(j.group, sizeof j.group, "%s", group);
    j.pid = pid;
    j.kind = kind;
    return j;
}

/* ---- processes and threads ---- */

int fake_add_proc(int32_t pid, int32_t parent, uint64_t start_ns)
{
    if (proc(pid))
        return EEXIST;
    for (int i = 0; i < FAKE_MAX_PROCS; i++)
        if (!F.procs[i].live) {
            memset(&F.procs[i], 0, sizeof F.procs[i]);
            F.procs[i].live = 1;
            F.procs[i].info.pid = pid;
            F.procs[i].info.parent = parent;
            F.procs[i].info.start_ns = start_ns;
            return 0;
        }
    return ENOSPC;
}

plat_thread_t *fake_add_thread(int32_t pid, int32_t tid, int32_t prio)
{
    fake_proc_t *p = proc(pid);
    if (!p || p->nth >= FAKE_MAX_THREADS)
        return NULL;
    plat_thread_t *t = &p->th[p->nth++];
    memset(t, 0, sizeof *t);
    t->tid = tid;
    t->prio = prio;
    t->real_prio = prio;
    t->policy = FAKE_SCHED_FIFO;
    t->state = PLAT_TS_READY;
    t->start_ns = (uint64_t)F.now;
    return t;
}

plat_thread_t *fake_thread(int32_t pid, int32_t tid)
{
    fake_proc_t *p = proc(pid);
    if (!p)
        return NULL;
    for (int i = 0; i < p->nth; i++)
        if (p->th[i].tid == tid)
            return &p->th[i];
    return NULL;
}

void fake_remove_thread(int32_t pid, int32_t tid)
{
    fake_proc_t *p = proc(pid);
    if (!p)
        return;
    for (int i = 0; i < p->nth; i++)
        if (p->th[i].tid == tid) {
            memmove(&p->th[i], &p->th[i + 1], (size_t)(p->nth - i - 1) * sizeof p->th[0]);
            p->nth--;
            return;
        }
}

void fake_exit_proc(int32_t pid)
{
    fake_proc_t *p = proc(pid);
    if (p)
        p->live = 0;
}

void fake_reuse_pid(int32_t pid, int32_t parent, uint64_t start_ns)
{
    fake_exit_proc(pid);
    fake_add_proc(pid, parent, start_ns);
}

int64_t fake_proc_cpu(int32_t pid)
{
    fake_proc_t *p = proc(pid);
    if (!p)
        return -1;
    int64_t sum = 0;
    for (int i = 0; i < p->nth; i++)
        sum += (int64_t)p->th[i].cpu_ns;
    return sum;
}

/* ---- time and CPU ---- */

int64_t fake_now(void)
{
    return F.now;
}

void fake_advance(int64_t ns)
{
    F.now += ns;
}

void fake_burn(int32_t pid, int32_t tid, int64_t ns)
{
    plat_thread_t *t = fake_thread(pid, tid);
    if (t)
        t->cpu_ns += (uint64_t)ns;
}

void fake_set_prio_cost(int64_t ns)
{
    F.prio_cost = ns;
}

/* ---- error injection ---- */

void fake_timer_eagain(int32_t pid, int on)
{
    fake_proc_t *p = proc(pid);
    if (p)
        p->eagain = on;
}

void fake_timer_error(int32_t pid, int err)
{
    fake_proc_t *p = proc(pid);
    if (p)
        p->timer_err = err;
}

void fake_set_prio_error(int32_t tid, int err)
{
    for (int i = 0; i < FAKE_MAX_ERRS; i++)
        if (F.prio_errs[i].err && F.prio_errs[i].tid == tid) {
            F.prio_errs[i].err = err;
            return;
        }
    if (!err)
        return;
    for (int i = 0; i < FAKE_MAX_ERRS; i++)
        if (!F.prio_errs[i].err) {
            F.prio_errs[i].tid = tid;
            F.prio_errs[i].err = err;
            return;
        }
}

void fake_threads_error(int32_t pid, int err)
{
    fake_proc_t *p = proc(pid);
    if (p)
        p->threads_err = err;
}

/* ---- pulses ---- */

static struct plat_timer *fired_timer(void)
{
    for (int i = 0; i < FAKE_MAX_TIMERS; i++) {
        struct plat_timer *t = &F.timers[i];
        if (!t->used || !t->armed)
            continue;
        int64_t cpu = fake_proc_cpu(t->pid);
        if (cpu >= 0 && cpu - t->arm_cpu >= t->delta)
            return t;
    }
    return NULL;
}

int fake_deliver_due(budget_core_t *c)
{
    int n = 0;
    /* The guard stops a core bug that re-arms in the past from hanging the suite. */
    for (int guard = 0; guard < 100000; guard++) {
        int best = -1;
        for (int i = 0; i < FAKE_MAX_WAKES; i++)
            if (F.wakes[i].used && F.wakes[i].at <= F.now &&
                (best < 0 || F.wakes[i].at < F.wakes[best].at))
                best = i;
        if (best >= 0) {
            fake_wake_t w = F.wakes[best];
            F.wakes[best].used = 0;
            core_pulse(c, w.code, w.value);
            n++;
            continue;
        }
        struct plat_timer *t = fired_timer();
        if (t) {
            t->armed = 0;
            core_pulse(c, BUDGET_PULSE_EXHAUSTED, t->cookie);
            n++;
            continue;
        }
        break;
    }
    return n;
}

void fake_run(budget_core_t *c, int32_t pid, int32_t tid, int64_t total_ns, int64_t step_ns)
{
    if (step_ns <= 0)
        step_ns = total_ns;
    for (int64_t done = 0; done < total_ns; done += step_ns) {
        int64_t s = total_ns - done < step_ns ? total_ns - done : step_ns;
        if (pid > 0)
            fake_burn(pid, tid, s);
        fake_advance(s);
        fake_deliver_due(c);
    }
}

int fake_wake_pending(int32_t code, int32_t value, int64_t *abs_ns)
{
    for (int i = 0; i < FAKE_MAX_WAKES; i++)
        if (F.wakes[i].used && F.wakes[i].code == code && F.wakes[i].value == value) {
            if (abs_ns)
                *abs_ns = F.wakes[i].at;
            return 1;
        }
    return 0;
}

int fake_wake_count(int32_t code)
{
    int n = 0;
    for (int i = 0; i < FAKE_MAX_WAKES; i++)
        if (F.wakes[i].used && F.wakes[i].code == code)
            n++;
    return n;
}

int fake_timer_count(void)
{
    int n = 0;
    for (int i = 0; i < FAKE_MAX_TIMERS; i++)
        if (F.timers[i].used)
            n++;
    return n;
}

int64_t fake_timer_delta(int32_t pid)
{
    for (int i = 0; i < FAKE_MAX_TIMERS; i++)
        if (F.timers[i].used && F.timers[i].pid == pid)
            return F.timers[i].armed ? F.timers[i].delta : -1;
    return -1;
}

int32_t fake_timer_cookie(int32_t pid)
{
    for (int i = 0; i < FAKE_MAX_TIMERS; i++)
        if (F.timers[i].used && F.timers[i].pid == pid)
            return F.timers[i].cookie;
    return -1;
}

/* ---- logs ---- */

int fake_nevents(void)
{
    return F.nevents;
}

const char *fake_event(int i)
{
    return i >= 0 && i < F.nevents ? F.events[i] : NULL;
}

int fake_event_has(const char *substr)
{
    int n = 0;
    for (int i = 0; i < F.nevents; i++)
        if (strstr(F.events[i], substr))
            n++;
    return n;
}

int fake_event_index(const char *substr)
{
    for (int i = 0; i < F.nevents; i++)
        if (strstr(F.events[i], substr))
            return i;
    return -1;
}

void fake_events_clear(void)
{
    F.nevents = 0;
}

void fake_print_events(void)
{
    for (int i = 0; i < F.nevents; i++)
        fprintf(stderr, "  event %d: %s\n", i, F.events[i]);
}

int fake_ncalls(void)
{
    return F.ncalls;
}

const fake_call_t *fake_call(int i)
{
    return i >= 0 && i < F.ncalls ? &F.calls[i] : NULL;
}

int fake_call_index(fake_call_kind_t kind, int32_t pid, int32_t tid, int from)
{
    for (int i = from < 0 ? 0 : from; i < F.ncalls; i++)
        if (F.calls[i].kind == kind && F.calls[i].pid == pid && F.calls[i].tid == tid)
            return i;
    return -1;
}

int fake_call_count(fake_call_kind_t kind)
{
    int n = 0;
    for (int i = 0; i < F.ncalls; i++)
        if (F.calls[i].kind == kind)
            n++;
    return n;
}
