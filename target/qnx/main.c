/*
 * main.c - budgetd (design 3).
 *
 *   budgetd [-f FILE] [-P PRIO] [-C CPU] [-t TICK] [-r RCAP] [-p PROTECT]
 *           [-l T,E,J0] [-n] [-v]
 *
 * One process, one thread. The thread runs SCHED_FIFO at PRIO (default 60)
 * pinned to CPU (default 0) and receives everything on one channel: resmgr
 * messages for /dev/budget, member CPU-time timer pulses, the wake timer
 * pulse and procmgr process events. The channel has
 * _NTO_CHF_FIXED_PRIORITY so a low-priority client can never lower the
 * thread's priority through message inheritance, and every pulse is sent
 * at PRIO explicitly for the same reason.
 *
 * QNX 8.0 APIs (docs/design.md section 8): ThreadCtl(_NTO_TCTL_RUNMASK),
 * SchedSet, ChannelCreate, ConnectAttach, dispatch_create_channel,
 * pulse_attach, dispatch_context_alloc, dispatch_block, dispatch_handler,
 * ClockPeriod, MsgRegisterEvent, procmgr_event_notify, procmgr_ability.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <time.h>
#include <unistd.h>

#include "conf.h"
#include "core.h"
#include "ctl.h"
#include "plat_qnx.h"
#include "resmgr.h"

/* Defaults from design 5.3: budgetd above every protected loop (20) and
 * every hog (30), with R_cap = 0.5 ms the reaction the bound assumes. */
#define DEFAULT_PRIO 60
#define DEFAULT_CPU 0
#define DEFAULT_RCAP_NS 500000LL
#define DEFAULT_PROTECT 20
/* The demo loop (design 5.3): T = 10 ms, e = 1 ms, J0 = 0.2 ms. */
#define DEFAULT_LOOP_T_NS 10000000LL
#define DEFAULT_LOOP_E_NS 1000000LL
#define DEFAULT_LOOP_J_NS 200000LL

/* Config files are a few dozen lines; 64 KB matches the hog text limit. */
#define CONF_FILE_MAX 65536

static budget_core_t *g_core;
static plat_ops_t g_ops; /* must outlive the core */
static int g_verbose;

static void usage(void)
{
    fputs("usage: budgetd [-f FILE] [-P PRIO] [-C CPU] [-t TICK] [-r RCAP] [-p PROTECT]\n"
          "               [-l T,E,J0] [-m poll|timer] [-n] [-v]\n"
          "  -f FILE     config file applied at start (same lines as /dev/budget/ctl)\n"
          "  -P PRIO     budgetd's own FIFO priority (default 60)\n"
          "  -C CPU      CPU budgetd runs on (default 0)\n"
          "  -t TICK     override the measured clock tick, e.g. 1ms\n"
          "  -r RCAP     slowest acceptable demotion before a breach event (default 500us)\n"
          "  -p PROTECT  lowest protected priority; groups must sit below it (default 20, 0 = off)\n"
          "  -l T,E,J0   reference loop for admission (default 10ms,1ms,200us)\n"
          "  -m MODE     poll (default): read every member's CPU clock on every tick;\n"
          "              timer: one kernel CPU-time timer per member (fires up to two\n"
          "              ticks late on QNX 8.0, so every bound counts one more tick)\n"
          "  -n          keep all abilities (debugging only; skips the lockdown)\n"
          "  -v          also print every event line on stdout\n",
          stderr);
    exit(2);
}

static int64_t dur_arg(const char *flag, const char *s)
{
    int64_t ns;
    if (!s || conf_parse_dur(s, &ns) || ns <= 0) {
        fprintf(stderr, "budgetd: %s needs a duration such as 500us, 2ms or 1s\n", flag);
        exit(2);
    }
    return ns;
}

static int int_arg(const char *flag, const char *s, int lo, int hi)
{
    char *end;
    long v = s ? strtol(s, &end, 10) : 0;
    if (!s || end == s || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "budgetd: %s needs a whole number from %d to %d\n", flag, lo, hi);
        exit(2);
    }
    return (int)v;
}

/* "10ms,1ms,200us" -> the three loop durations. */
static void loop_arg(const char *s, bound_loop_t *loop)
{
    char part[3][32];
    int n = 0;
    size_t k = 0;
    for (const char *p = s ? s : ""; ; p++) {
        if (*p == ',' || *p == '\0') {
            if (n == 3)
                break;
            part[n][k] = '\0';
            n++;
            k = 0;
            if (*p == '\0')
                break;
        } else if (k < sizeof part[0] - 1 && n < 3) {
            part[n][k++] = *p;
        }
    }
    if (n != 3) {
        fputs("budgetd: -l needs T,E,J0, for example 10ms,1ms,200us\n", stderr);
        exit(2);
    }
    loop->period_ns = dur_arg("-l", part[0]);
    loop->work_ns = dur_arg("-l", part[1]);
    if (conf_parse_dur(part[2], &loop->jitter_ns) || loop->jitter_ns < 0) {
        fputs("budgetd: -l needs T,E,J0, for example 10ms,1ms,200us\n", stderr);
        exit(2);
    }
}

static void on_event(const char *line)
{
    rm_event(line);
    if (g_verbose) {
        puts(line);
        fflush(stdout);
    }
}

static int on_pulse(message_context_t *ctp, int code, unsigned flags, void *handle)
{
    (void)flags;
    (void)handle;
    int32_t off = code - _PULSE_CODE_MINAVAIL;
    switch (off) {
    case PLATQ_PULSE_WAKE:
        plat_qnx_on_wake();
        break;
    case PLATQ_PULSE_PROCMGR:
        plat_qnx_on_procmgr();
        break;
    default:
        if (g_core)
            core_pulse(g_core, off, ctp->msg->pulse.value.sival_int);
        break;
    }
    return 0;
}

static int apply_file_cmd(void *arg, const conf_cmd_t *cmd, int line)
{
    const char *path = arg;
    int rc = ctl_apply(g_core, cmd);
    if (rc)
        fprintf(stderr, "budgetd: %s line %d: %s\n", path, line, strerror(rc));
    return rc;
}

static void apply_file(const char *path)
{
    static char text[CONF_FILE_MAX + 1];
    int fd = open(path, O_RDONLY);
    if (fd == -1) {
        fprintf(stderr, "budgetd: %s: %s\n", path, strerror(errno));
        exit(1);
    }
    size_t len = 0;
    for (;;) {
        ssize_t n = read(fd, text + len, CONF_FILE_MAX - len);
        if (n < 0) {
            fprintf(stderr, "budgetd: %s: %s\n", path, strerror(errno));
            exit(1);
        }
        if (n == 0)
            break;
        len += (size_t)n;
        if (len == CONF_FILE_MAX) {
            fprintf(stderr, "budgetd: %s is larger than %d bytes\n", path, CONF_FILE_MAX);
            exit(1);
        }
    }
    close(fd);
    text[len] = '\0';
    conf_err_t err;
    memset(&err, 0, sizeof err);
    int rc = conf_parse_text(text, apply_file_cmd, (void *)path, &err);
    if (rc && err.line)
        fprintf(stderr, "budgetd: %s line %d col %d: %s\n", path, err.line, err.col, err.msg);
    if (rc)
        exit(1);
}

/* The clock tick P (design 5.1). ClockPeriod reports the real one; the
 * resolution of CLOCK_MONOTONIC is the fallback. */
static int64_t measured_tick_ns(void)
{
    struct _clockperiod old;
    memset(&old, 0, sizeof old);
    if (ClockPeriod(CLOCK_REALTIME, NULL, &old, 0) == 0 && old.nsec > 0)
        return old.nsec;
    struct timespec res;
    if (clock_getres(CLOCK_MONOTONIC, &res) == 0)
        return (int64_t)res.tv_sec * 1000000000LL + res.tv_nsec;
    return 1000000; /* QNX's default tick */
}

static void die(const char *what)
{
    fprintf(stderr, "budgetd: %s: %s\n", what, strerror(errno));
    exit(1);
}

int main(int argc, char **argv)
{
    const char *conf_path = NULL;
    int prio = DEFAULT_PRIO, cpu = DEFAULT_CPU, lockdown = 1;
    core_opts_t opts;
    memset(&opts, 0, sizeof opts);
    opts.reaction_cap_ns = DEFAULT_RCAP_NS;
    opts.protect_prio = DEFAULT_PROTECT;
    opts.loop.period_ns = DEFAULT_LOOP_T_NS;
    opts.loop.work_ns = DEFAULT_LOOP_E_NS;
    opts.loop.jitter_ns = DEFAULT_LOOP_J_NS;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(a, "-f") == 0 && v) {
            conf_path = v;
            i++;
        } else if (strcmp(a, "-P") == 0) {
            prio = int_arg("-P", v, 1, 63);
            i++;
        } else if (strcmp(a, "-C") == 0) {
            cpu = int_arg("-C", v, 0, 31);
            i++;
        } else if (strcmp(a, "-t") == 0) {
            opts.tick_ns = dur_arg("-t", v);
            i++;
        } else if (strcmp(a, "-r") == 0) {
            opts.reaction_cap_ns = dur_arg("-r", v);
            i++;
        } else if (strcmp(a, "-p") == 0) {
            opts.protect_prio = int_arg("-p", v, 0, 62);
            i++;
        } else if (strcmp(a, "-l") == 0) {
            loop_arg(v, &opts.loop);
            i++;
        } else if (strcmp(a, "-m") == 0 && v &&
                   (strcmp(v, "poll") == 0 || strcmp(v, "timer") == 0)) {
            opts.kernel_timer = strcmp(v, "timer") == 0;
            i++;
        } else if (strcmp(a, "-n") == 0) {
            lockdown = 0;
        } else if (strcmp(a, "-v") == 0) {
            g_verbose = 1;
        } else {
            usage();
        }
    }
    if (opts.tick_ns == 0)
        opts.tick_ns = measured_tick_ns();

    /* Two budgetds on one /dev/budget would each lower and restore threads
     * while clients talk to only one of them. Refuse to be the second.
     * (Seen on the guest on 2026-11-30: a budgetd left over from a script
     * that died served every later scenario.) */
    int other = open("/dev/budget/ctl", O_RDONLY);
    if (other != -1) {
        close(other);
        fprintf(stderr, "budgetd: /dev/budget is already served by another budgetd\n");
        return 1;
    }

    /* Pin first, then raise: a thread at 60 on the wrong CPU even briefly
     * is exactly the interference budgetd exists to stop. */
    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)((uintptr_t)1 << cpu)) == -1)
        die("ThreadCtl(_NTO_TCTL_RUNMASK)");
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == -1)
        die("SchedSet");

    int chid = ChannelCreate(_NTO_CHF_FIXED_PRIORITY | _NTO_CHF_UNBLOCK | _NTO_CHF_DISCONNECT);
    if (chid == -1)
        die("ChannelCreate");
    dispatch_t *dpp = dispatch_create_channel(chid, 0);
    if (!dpp)
        die("dispatch_create_channel");
    /* A side-channel coid so the pulse connection never takes a file
     * descriptor slot or shows up as an open file. */
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1)
        die("ConnectAttach");
    for (int code = 0; code <= PLATQ_PULSE_PROCMGR; code++)
        if (pulse_attach(dpp, 0, _PULSE_CODE_MINAVAIL + code, on_pulse, NULL) == -1)
            die("pulse_attach");

    int rc = rm_init(dpp);
    if (rc)
        return 1;
    rc = plat_qnx_init(&g_ops, coid, prio, on_event);
    if (rc)
        return 1;
    g_core = core_new(&g_ops, &opts);
    if (!g_core) {
        fputs("budgetd: out of memory\n", stderr);
        return 1;
    }
    plat_qnx_bind(g_core);
    rm_set_core(g_core);

    rc = core_start(g_core);
    if (rc)
        fprintf(stderr, "budgetd: journal replay: %s\n", strerror(rc));
    if (conf_path)
        apply_file(conf_path);
    rm_sync_groups();

    /* Process create and death, as a pulse at budgetd's priority. The
     * kernel fills in the pid when the event is updateable, but pulses can
     * merge, so plat_qnx_on_procmgr diffs the whole list anyway. */
    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    SIGEV_PULSE_INIT(&ev, coid, prio, _PULSE_CODE_MINAVAIL + PLATQ_PULSE_PROCMGR, 0);
    SIGEV_MAKE_UPDATEABLE(&ev);
    if (MsgRegisterEvent(&ev, SYSMGR_COID) == -1)
        die("MsgRegisterEvent");
    if (procmgr_event_notify(PROCMGR_EVENT_PROCESS_CREATE | PROCMGR_EVENT_PROCESS_DEATH, &ev) != 0)
        die("procmgr_event_notify");

    /* Lockdown (design 9): keep only what budgetd uses from here on and lock
     * the rest away, so a compromised budgetd cannot start programs, map
     * physical memory or touch hardware. */
    if (lockdown) {
        rc = procmgr_ability(0,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_SCHEDULE,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PRIORITY,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_XPROCESS_QUERY,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_SIGNAL,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_CONNECTION,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PATHSPACE,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PUBLIC_CHANNEL,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SPAWN,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_FORK,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_MEM_PHYS,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_IO,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_INTERRUPT,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_XPROCESS_DEBUG,
            PROCMGR_AID_EOL);
        if (rc != EOK) {
            fprintf(stderr, "budgetd: procmgr_ability: %s\n", strerror(rc));
            return 1;
        }
    }

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    if (!ctp)
        die("dispatch_context_alloc");
    fprintf(stderr, "budgetd: ready (prio %d, cpu %d, tick %lld us, mode %s)\n", prio, cpu,
            (long long)(opts.tick_ns / 1000), opts.kernel_timer ? "timer" : "poll");
    for (;;) {
        dispatch_context_t *next = dispatch_block(ctp);
        if (!next) {
            if (errno == EINTR)
                continue;
            die("dispatch_block");
        }
        ctp = next;
        dispatch_handler(ctp);
    }
}
