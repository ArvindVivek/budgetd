/*
 * hog_main.c - runs an attack program (design 10) on QNX.
 *
 *   hog [-p PRIO] [-c CPU] [-t] FILE
 *
 * Parses FILE with hog_parse (the same parser the simulator uses) and runs
 * it with real threads, processes and messages. The main thread starts at
 * SCHED_FIFO PRIO (default 30, design 5.3) pinned to CPU (default 1).
 * Every thread and forked child pins itself, because a QNX thread can only
 * set its own runmask.
 *
 * -t (scenario S7): first create a timer on our own process CPU-time clock.
 * QNX allows one timer per CPU-time clock, so budgetd's timer_create on us
 * then fails with EAGAIN and it has to fall back to poll mode.
 *
 * The 60 s kill (HOG_KILL_NS) is a watchdog thread at priority 63 that
 * calls _exit(), with alarm() behind it (see start_watchdog for why alarm()
 * alone is not enough on QNX 8.0). Neither is inherited, so each forked
 * child sets its own for whatever is left of the 60 s.
 *
 * QNX 8.0 APIs (docs/design.md section 8): pthread_create with explicit
 * scheduling, SchedSet(SCHED_SETPRIO), ThreadCtl(_NTO_TCTL_RUNMASK), fork,
 * waitpid, alarm, clock_gettime, clock_nanosleep, timer_create, name_open,
 * MsgSend.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "hog.h"
#include "srvmsg.h"

#define NS_PER_S 1000000000LL
#define DEFAULT_PRIO 30
#define DEFAULT_CPU 1

static hog_prog_t g_prog; /* about 70 KB */
static char g_text[HOG_MAX_TEXT + 1];
static int g_cpu = DEFAULT_CPU;
static int64_t g_start_ns;    /* this process's start, for edge alignment */
static int64_t g_deadline_ns; /* CLOCK_MONOTONIC time of the 60 s kill */

/* Everything this process started, so the main thread can wait for it. */
static pthread_mutex_t g_lock;
static pthread_t g_threads[HOG_MAX_THREADS];
static int g_nthreads;
static pid_t g_children[HOG_MAX_FORKS];
static int g_nchildren;

static void run_block(int32_t idx);

static int64_t now_ns(clockid_t clk)
{
    struct timespec ts;
    clock_gettime(clk, &ts);
    return (int64_t)ts.tv_sec * NS_PER_S + ts.tv_nsec;
}

static struct timespec ns_ts(int64_t ns)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(ns / NS_PER_S);
    ts.tv_nsec = (long)(ns % NS_PER_S);
    return ts;
}

static void pin_self(void)
{
    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)((uintptr_t)1 << g_cpu)) == -1)
        perror("hog: ThreadCtl(_NTO_TCTL_RUNMASK)");
}

/* `spin D` is D of this thread's CPU time, so a demoted hog spins for as
 * long as it takes to get D. */
static void spin_cpu(int64_t ns)
{
    int64_t end = now_ns(CLOCK_THREAD_CPUTIME_ID) + ns;
    while (now_ns(CLOCK_THREAD_CPUTIME_ID) < end) {
    }
}

static void sleep_until(int64_t abs_ns)
{
    struct timespec ts = ns_ts(abs_ns);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
    }
}

static int own_prio(void)
{
    struct sched_param sp;
    int policy;
    memset(&sp, 0, sizeof sp);
    if (pthread_getschedparam(pthread_self(), &policy, &sp) != 0)
        return DEFAULT_PRIO;
    return sp.sched_priority;
}

/* The 60 s kill. alarm() alone is not enough on QNX 8.0 (probe D5,
 * 2026-11-30): a process whose signalled thread sits READY behind a
 * spinning SCHED_FIFO thread of the same priority does not die. So one
 * extra thread sleeps at priority 63, above anything a program can ask
 * for, and calls _exit() at the deadline. Budgetd lowers it with the rest
 * of the process while the group is demoted; it then gets the CPU at the
 * next window at the latest. It never spins. */
static void *watchdog_main(void *p)
{
    (void)p;
    pin_self();
    sleep_until(g_deadline_ns);
    _exit(0);
    return NULL;
}

static void start_watchdog(void)
{
    pthread_attr_t attr;
    struct sched_param sp;
    pthread_t t;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = 63;
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
    pthread_attr_setschedparam(&attr, &sp);
    int rc = pthread_create(&t, &attr, watchdog_main, NULL);
    pthread_attr_destroy(&attr);
    if (rc != 0)
        fprintf(stderr, "hog: no watchdog thread (%s); only alarm() ends this process\n",
                strerror(rc));
}

typedef struct {
    int32_t body;
} thread_arg_t;

static void *thread_main(void *p)
{
    thread_arg_t *a = p;
    int32_t body = a->body;
    free(a);
    pin_self();
    run_block(body);
    return NULL;
}

static void start_threads(const hog_node_t *n, int count)
{
    for (int i = 0; i < count; i++) {
        thread_arg_t *a = malloc(sizeof *a);
        if (!a)
            return;
        a->body = n->body;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        if (n->op == HOG_SPAWN && n->prio > 0) {
            struct sched_param sp;
            memset(&sp, 0, sizeof sp);
            sp.sched_priority = n->prio;
            pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
            pthread_attr_setschedpolicy(&attr, SCHED_FIFO);
            pthread_attr_setschedparam(&attr, &sp);
        } else {
            pthread_attr_setinheritsched(&attr, PTHREAD_INHERIT_SCHED);
        }
        pthread_t t;
        int rc = pthread_create(&t, &attr, thread_main, a);
        pthread_attr_destroy(&attr);
        if (rc != 0) {
            fprintf(stderr, "hog: line %d: pthread_create: %s\n", n->line, strerror(rc));
            free(a);
            return;
        }
        pthread_mutex_lock(&g_lock);
        if (g_nthreads < HOG_MAX_THREADS)
            g_threads[g_nthreads++] = t;
        pthread_mutex_unlock(&g_lock);
    }
}

static void wait_all(void)
{
    for (;;) {
        pthread_mutex_lock(&g_lock);
        int have = g_nthreads > 0;
        pthread_t t = have ? g_threads[--g_nthreads] : 0;
        pthread_mutex_unlock(&g_lock);
        if (!have)
            break;
        pthread_join(t, NULL);
    }
    for (;;) {
        pthread_mutex_lock(&g_lock);
        int have = g_nchildren > 0;
        pid_t pid = have ? g_children[--g_nchildren] : 0;
        pthread_mutex_unlock(&g_lock);
        if (!have)
            break;
        while (waitpid(pid, NULL, 0) == -1 && errno == EINTR) {
        }
    }
}

static void start_forks(const hog_node_t *n)
{
    int prio = own_prio();
    for (int i = 0; i < n->count; i++) {
        pid_t pid = fork();
        if (pid == -1) {
            fprintf(stderr, "hog: line %d: fork: %s\n", n->line, strerror(errno));
            return;
        }
        if (pid == 0) {
            /* Only this thread exists in the child. Start the bookkeeping
             * fresh; the parent's lock may have been held mid-fork. */
            pthread_mutex_init(&g_lock, NULL);
            g_nthreads = 0;
            g_nchildren = 0;
            g_start_ns = now_ns(CLOCK_MONOTONIC);
            int64_t left = g_deadline_ns - g_start_ns;
            if (left <= 0)
                _exit(0);
            alarm((unsigned)((left + NS_PER_S - 1) / NS_PER_S));
            pin_self();
            start_watchdog();
            struct sched_param sp;
            memset(&sp, 0, sizeof sp);
            sp.sched_priority = prio;
            SchedSet(0, 0, SCHED_SETPRIO, &sp);
            run_block(n->body);
            wait_all();
            _exit(0);
        }
        pthread_mutex_lock(&g_lock);
        if (g_nchildren < HOG_MAX_FORKS)
            g_children[g_nchildren++] = pid;
        pthread_mutex_unlock(&g_lock);
    }
}

static void do_edge(const hog_node_t *n)
{
    int64_t period = n->a_ns + n->b_ns;
    for (int i = 0; i < n->count; i++) {
        int64_t since = now_ns(CLOCK_MONOTONIC) - g_start_ns;
        sleep_until(g_start_ns + (since / period + 1) * period);
        spin_cpu(n->a_ns);
    }
}

static void do_send(const hog_node_t *n)
{
    int coid = name_open(n->name, 0);
    if (coid == -1) {
        fprintf(stderr, "hog: line %d: no server \"%s\": %s\n", n->line, n->name,
                strerror(errno));
        return;
    }
    srv_msg_t msg;
    memset(&msg, 0, sizeof msg);
    msg.type = SRV_MSG_TYPE;
    msg.work_ns = n->a_ns;
    for (int i = 0; n->count == HOG_FOREVER || i < n->count; i++) {
        if (MsgSend(coid, &msg, sizeof msg, NULL, 0) == -1) {
            fprintf(stderr, "hog: line %d: send to \"%s\": %s\n", n->line, n->name,
                    strerror(errno));
            break;
        }
    }
    name_close(coid);
}

static void run_block(int32_t idx)
{
    for (; idx >= 0; idx = g_prog.nodes[idx].next) {
        const hog_node_t *n = &g_prog.nodes[idx];
        switch (n->op) {
        case HOG_SPIN:
            spin_cpu(n->a_ns);
            break;
        case HOG_SLEEP:
            sleep_until(now_ns(CLOCK_MONOTONIC) + n->a_ns);
            break;
        case HOG_SETPRIO: {
            struct sched_param sp;
            memset(&sp, 0, sizeof sp);
            sp.sched_priority = n->prio;
            if (SchedSet(0, 0, SCHED_SETPRIO, &sp) == -1)
                fprintf(stderr, "hog: line %d: setprio %d: %s\n", n->line, n->prio,
                        strerror(errno));
            break;
        }
        case HOG_SPAWN:
            start_threads(n, n->count);
            break;
        case HOG_THREAD:
            start_threads(n, 1);
            break;
        case HOG_FORK:
            start_forks(n);
            break;
        case HOG_EDGE:
            do_edge(n);
            break;
        case HOG_SEND:
            do_send(n);
            break;
        case HOG_REPEAT:
            for (int i = 0; n->count == HOG_FOREVER || i < n->count; i++)
                run_block(n->body);
            break;
        }
    }
}

static int int_arg(const char *flag, const char *s, int lo, int hi)
{
    char *end;
    long v = s ? strtol(s, &end, 10) : 0;
    if (!s || end == s || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "hog: %s needs a whole number from %d to %d\n", flag, lo, hi);
        exit(2);
    }
    return (int)v;
}

static void usage(void)
{
    fputs("usage: hog [-p PRIO] [-c CPU] [-t] FILE\n"
          "  -p PRIO  starting FIFO priority (default 30)\n"
          "  -c CPU   CPU every thread runs on (default 1)\n"
          "  -t       hold our own CPU-time timer, so budgetd must poll us (S7)\n",
          stderr);
    exit(2);
}

static void read_file(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd == -1) {
        fprintf(stderr, "hog: %s: %s\n", path, strerror(errno));
        exit(2);
    }
    size_t len = 0;
    for (;;) {
        ssize_t n = read(fd, g_text + len, HOG_MAX_TEXT + 1 - len);
        if (n < 0) {
            fprintf(stderr, "hog: %s: %s\n", path, strerror(errno));
            exit(2);
        }
        if (n == 0)
            break;
        len += (size_t)n;
        if (len > HOG_MAX_TEXT) {
            fprintf(stderr, "hog: %s is longer than %d bytes\n", path, HOG_MAX_TEXT);
            exit(2);
        }
    }
    close(fd);
    g_text[len] = '\0';
}

int main(int argc, char **argv)
{
    int prio = DEFAULT_PRIO, own_timer = 0;
    const char *path = NULL;
    for (int i = 1; i < argc; i++) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(argv[i], "-p") == 0) {
            prio = int_arg("-p", v, HOG_PRIO_MIN, HOG_PRIO_MAX);
            i++;
        } else if (strcmp(argv[i], "-c") == 0) {
            g_cpu = int_arg("-c", v, 0, 31);
            i++;
        } else if (strcmp(argv[i], "-t") == 0) {
            own_timer = 1;
        } else if (argv[i][0] != '-' && !path) {
            path = argv[i];
        } else {
            usage();
        }
    }
    if (!path)
        usage();
    read_file(path);
    hog_err_t err;
    memset(&err, 0, sizeof err);
    int rc = hog_parse(g_text, &g_prog, &err);
    if (rc) {
        fprintf(stderr, "hog: %s line %d col %d: %s\n", path, err.line, err.col, err.msg);
        return 2;
    }

    g_start_ns = now_ns(CLOCK_MONOTONIC);
    g_deadline_ns = g_start_ns + HOG_KILL_NS;
    alarm((unsigned)(HOG_KILL_NS / NS_PER_S));
    pthread_mutex_init(&g_lock, NULL);

    if (own_timer) {
        /* Never armed: holding the clock's one timer is all S7 needs. */
        struct sigevent ev;
        memset(&ev, 0, sizeof ev);
        ev.sigev_notify = SIGEV_NONE;
        timer_t t;
        if (timer_create(CLOCK_PROCESS_CPUTIME_ID, &ev, &t) == -1) {
            perror("hog: timer_create(CLOCK_PROCESS_CPUTIME_ID)");
            return 1;
        }
    }

    pin_self();
    start_watchdog();
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == -1) {
        perror("hog: SchedSet");
        return 1;
    }
    printf("hog: pid %d running %s at priority %d%s\n", (int)getpid(), path, prio,
           own_timer ? " (holding its own CPU-time timer)" : "");
    fflush(stdout);

    run_block(g_prog.root);
    wait_all();
    return 0;
}
