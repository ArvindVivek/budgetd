/*
 * budget.c - the `budget` command on QNX (design 7.5). cli.c parses; this
 * file turns the request into devctl() calls on /dev/budget/ctl and reads
 * of the /dev/budget files.
 *
 * QNX 8.0 APIs (docs/design.md section 8): devctl, open/read, posix_spawnp
 * with POSIX_SPAWN_HOLD, waitpid, kill, clock_getcpuclockid, clock_gettime,
 * clock_nanosleep.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../qnx/budget_devctl.h"
#include "bound.h"
#include "cli.h"
#include "conf.h"

extern char **environ;

#define NS_PER_S 1000000000LL
/* suggest: one sample per window; ten minutes of 1 ms windows at most. */
#define SUGGEST_MAX_WINDOWS 600000
/* Text of ctl (16 lines) or one group file. */
#define TEXT_MAX 8192

static int g_ctl = -1;

static void open_ctl(void)
{
    g_ctl = open(BUDGET_PATH_CTL, O_RDWR);
    if (g_ctl == -1) {
        if (errno == ENOENT)
            fputs("budget: budgetd is not running (there is no " BUDGET_PATH_CTL ")\n", stderr);
        else
            fprintf(stderr, "budget: %s: %s\n", BUDGET_PATH_CTL, strerror(errno));
        exit(1);
    }
}

/* What a refused command means, in the user's terms. */
static void explain(int rc, const char *verb, const char *group, int32_t pid)
{
    switch (rc) {
    case EBUSY:
        fputs("budget: budgetd is locked; no changes are allowed until it restarts\n", stderr);
        break;
    case EINVAL:
        fprintf(stderr, "budget: %s: budgetd rejected these settings (the budget plus the "
                        "critical budget must be shorter than the window, and priorities "
                        "must be 1 to 62 and below the protected loops)\n", verb);
        break;
    case EEXIST:
        if (pid > 0)
            fprintf(stderr, "budget: process %d is already in a group\n", (int)pid);
        else
            fprintf(stderr, "budget: a group named %s already exists\n", group);
        break;
    case ENOENT:
        if (pid > 0)
            fprintf(stderr, "budget: process %d is not in group %s\n", (int)pid, group);
        else
            fprintf(stderr, "budget: there is no group named %s\n", group);
        break;
    case ENOSPC:
        fputs("budget: budgetd is full (at most 16 groups, 64 processes per group)\n", stderr);
        break;
    case E2BIG:
        fprintf(stderr, "budget: %s refused: with this group, a protected loop could miss "
                        "its deadline (run `budget bound` to see the numbers)\n", verb);
        break;
    case ESRCH:
        fprintf(stderr, "budget: there is no process %d\n", (int)pid);
        break;
    default:
        fprintf(stderr, "budget: %s: %s\n", verb, strerror(rc));
        break;
    }
}

static int dev(int dcmd, void *data, size_t n)
{
    return devctl(g_ctl, dcmd, data, n, NULL);
}

static int info_of(const char *name, budget_info_t *out)
{
    memset(out, 0, sizeof *out);
    snprintf(out->cfg.name, sizeof out->cfg.name, "%s", name);
    return dev(DCMD_BUDGET_INFO, out, sizeof *out);
}

static int join_one(int dcmd, const char *group, int32_t pid, uint32_t kind)
{
    budget_join_t j;
    memset(&j, 0, sizeof j);
    snprintf(j.group, sizeof j.group, "%s", group);
    j.pid = pid;
    j.kind = kind;
    return dev(dcmd, &j, sizeof j);
}

/* Whole file into buf; returns its length or -1. */
static ssize_t slurp(const char *path, char *buf, size_t cap)
{
    int fd = open(path, O_RDONLY);
    if (fd == -1)
        return -1;
    size_t len = 0;
    for (;;) {
        ssize_t n = read(fd, buf + len, cap - 1 - len);
        if (n <= 0)
            break;
        len += (size_t)n;
        if (len == cap - 1)
            break;
    }
    close(fd);
    buf[len] = '\0';
    return (ssize_t)len;
}

/* Group names, from the first word of each /dev/budget/ctl line. */
static int group_names(char names[][BUDGET_NAME_MAX + 1], int cap)
{
    static char text[TEXT_MAX];
    if (slurp(BUDGET_PATH_CTL, text, sizeof text) < 0) {
        fprintf(stderr, "budget: %s: %s\n", BUDGET_PATH_CTL, strerror(errno));
        exit(1);
    }
    int n = 0;
    for (char *p = text; *p && n < cap;) {
        size_t k = 0;
        while (p[k] && p[k] != ' ' && p[k] != '\n')
            k++;
        if (k > 0 && k <= BUDGET_NAME_MAX) {
            memcpy(names[n], p, k);
            names[n][k] = '\0';
            n++;
        }
        char *nl = strchr(p, '\n');
        if (!nl)
            break;
        p = nl + 1;
    }
    return n;
}

static int print_file(const char *path)
{
    static char text[TEXT_MAX];
    if (slurp(path, text, sizeof text) < 0) {
        if (errno == ENOENT)
            fprintf(stderr, "budget: %s does not exist (no such group, or budgetd is not "
                            "running)\n", path);
        else
            fprintf(stderr, "budget: %s: %s\n", path, strerror(errno));
        return 1;
    }
    fputs(text, stdout);
    return 0;
}

static int do_show(const cli_req_t *r)
{
    char path[sizeof BUDGET_PATH_ROOT + BUDGET_NAME_MAX + 2];
    if (r->cfg.name[0]) {
        snprintf(path, sizeof path, "%s/%s", BUDGET_PATH_ROOT, r->cfg.name);
        return print_file(path);
    }
    if (!r->long_fmt)
        return print_file(BUDGET_PATH_CTL);
    char names[BUDGET_MAX_GROUPS][BUDGET_NAME_MAX + 1];
    int n = group_names(names, BUDGET_MAX_GROUPS);
    int rc = 0;
    for (int i = 0; i < n; i++) {
        snprintf(path, sizeof path, "%s/%.*s", BUDGET_PATH_ROOT, BUDGET_NAME_MAX, names[i]);
        rc |= print_file(path);
        if (i + 1 < n)
            fputs("\n", stdout);
    }
    return rc;
}

static int do_bound(const cli_req_t *r)
{
    char names[BUDGET_MAX_GROUPS][BUDGET_NAME_MAX + 1];
    int n = group_names(names, BUDGET_MAX_GROUPS);
    bound_group_t g[BUDGET_MAX_GROUPS];
    bound_sys_t sys = r->sys;
    int k = 0;
    for (int i = 0; i < n; i++) {
        budget_info_t info;
        int rc = info_of(names[i], &info);
        if (rc)
            continue; /* deleted between the read and the devctl */
        g[k].window_ns = info.cfg.window_ns;
        g[k].budget_ns = info.cfg.budget_ns;
        g[k].critical_ns = info.cfg.critical_ns;
        g[k].extra_tick = info.extra_tick != 0;
        /* budgetd rescans a demoted group on every tick: S stays 0. */
        k++;
    }
    bound_result_t res;
    int rc = bound_compute(g, k, &sys, &r->loop, &res);
    if (rc) {
        fprintf(stderr, "budget: bound: %s\n", strerror(rc));
        return 1;
    }
    static char text[TEXT_MAX];
    bound_explain(text, sizeof text, g, k, &sys, &r->loop, &res);
    fputs(text, stdout);
    return res.admitted && res.schedulable ? 0 : 1;
}

static int do_suggest(const cli_req_t *r)
{
    int32_t pid = r->pids[0];
    clockid_t clk;
    int rc = clock_getcpuclockid(pid, &clk);
    if (rc) {
        explain(rc == ESRCH ? ESRCH : rc, "suggest", "", pid);
        return 1;
    }
    int64_t w = r->window_ns;
    int64_t n64 = r->seconds * NS_PER_S / w;
    if (n64 < 1 || n64 > SUGGEST_MAX_WINDOWS) {
        fprintf(stderr, "budget: suggest: %lld windows is outside 1 to %d\n",
                (long long)n64, SUGGEST_MAX_WINDOWS);
        return 1;
    }
    int n = (int)n64;
    int64_t *used = calloc((size_t)n, sizeof *used);
    if (!used) {
        fputs("budget: out of memory\n", stderr);
        return 1;
    }
    fprintf(stderr, "budget: watching process %d for %lld s...\n", (int)pid,
            (long long)r->seconds);
    struct timespec ts;
    clock_gettime(clk, &ts);
    int64_t prev = (int64_t)ts.tv_sec * NS_PER_S + ts.tv_nsec;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    int64_t t = (int64_t)ts.tv_sec * NS_PER_S + ts.tv_nsec;
    int got = 0;
    for (int i = 0; i < n; i++) {
        t += w;
        ts.tv_sec = (time_t)(t / NS_PER_S);
        ts.tv_nsec = (long)(t % NS_PER_S);
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        }
        struct timespec c;
        if (clock_gettime(clk, &c) == -1)
            break; /* the process exited; use what we have */
        int64_t cur = (int64_t)c.tv_sec * NS_PER_S + c.tv_nsec;
        used[got++] = cur - prev;
        prev = cur;
    }
    int64_t budget = 0;
    rc = cli_suggest(used, got, &budget);
    if (rc) {
        fprintf(stderr, "budget: process %d exited before one window was measured\n", (int)pid);
        free(used);
        return 1;
    }
    printf("process %d: measured %d windows of %lld us\n", (int)pid, got,
           (long long)(w / 1000));
    printf("suggested budget: %lld us per window (99th percentile plus 20%%)\n",
           (long long)(budget / 1000));
    printf("try: budget create NAME -w %lldus -b %lldus\n", (long long)(w / 1000),
           (long long)(budget / 1000));
    free(used);
    return 0;
}

/* run: the program is spawned held (stopped before its first instruction),
 * joined, and only then continued, so it never runs outside its group.
 *
 * Until 2026-11-30 this was fork, join, exec. On QNX 8.0 exec gives the
 * process a new start time, and budgetd identifies a member by (pid, start
 * time): after the exec it took the member for a reused pid, never restored
 * its threads and dropped it (seen in the first run on QNX). */
static int do_run(const cli_req_t *r)
{
    posix_spawnattr_t attr;
    pid_t pid = -1;
    int rc = posix_spawnattr_init(&attr);
    if (rc == 0)
        rc = posix_spawnattr_setxflags(&attr, POSIX_SPAWN_HOLD);
    if (rc == 0)
        rc = posix_spawnp(&pid, r->run_argv[0], NULL, &attr, r->run_argv, environ);
    posix_spawnattr_destroy(&attr);
    if (rc != 0) {
        fprintf(stderr, "budget: run %s: %s\n", r->run_argv[0], strerror(rc));
        return rc == ENOENT ? 127 : 126;
    }
    rc = join_one(DCMD_BUDGET_JOIN, r->cfg.name, pid, r->kind);
    if (rc) {
        explain(rc, "run", r->cfg.name, rc == EEXIST || rc == ESRCH ? pid : 0);
        kill(pid, SIGKILL);
        kill(pid, SIGCONT);
        waitpid(pid, NULL, 0);
        return 1;
    }
    if (kill(pid, SIGCONT) == -1) {
        perror("budget: run");
        kill(pid, SIGKILL);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("budget: waitpid");
            return 1;
        }
    }
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return 128 + WTERMSIG(status);
}

int main(int argc, char **argv)
{
    static cli_req_t r;
    char err[160];
    if (cli_parse(argc, argv, &r, err, sizeof err)) {
        fprintf(stderr, "budget: %s\n%s", err, cli_usage());
        return 2;
    }
    if (r.verb == CLI_HELP) {
        fputs(cli_usage(), stdout);
        return 0;
    }
    if (r.verb == CLI_SUGGEST)
        return do_suggest(&r); /* needs only the process, not budgetd */
    open_ctl();

    int rc = 0;
    switch (r.verb) {
    case CLI_CREATE:
        rc = dev(DCMD_BUDGET_CREATE, &r.cfg, sizeof r.cfg);
        if (rc)
            explain(rc, "create", r.cfg.name, 0);
        break;
    case CLI_MODIFY: {
        /* Start from the live settings and change only the options given. */
        budget_info_t info;
        rc = info_of(r.cfg.name, &info);
        if (rc) {
            explain(rc, "modify", r.cfg.name, 0);
            break;
        }
        conf_cmd_t cmd;
        memset(&cmd, 0, sizeof cmd);
        cmd.verb = CONF_MODIFY;
        cmd.cfg = r.cfg;
        cmd.set = r.set;
        conf_apply_set(&info.cfg, &cmd);
        rc = dev(DCMD_BUDGET_MODIFY, &info.cfg, sizeof info.cfg);
        if (rc)
            explain(rc, "modify", r.cfg.name, 0);
        break;
    }
    case CLI_DELETE:
        rc = join_one(DCMD_BUDGET_DELETE, r.cfg.name, 0, 0);
        if (rc)
            explain(rc, "delete", r.cfg.name, 0);
        break;
    case CLI_JOIN:
    case CLI_LEAVE:
        for (int i = 0; i < r.npids && rc == 0; i++) {
            rc = join_one(r.verb == CLI_JOIN ? DCMD_BUDGET_JOIN : DCMD_BUDGET_LEAVE,
                          r.cfg.name, r.pids[i], r.kind);
            if (rc)
                explain(rc, r.verb == CLI_JOIN ? "join" : "leave", r.cfg.name, r.pids[i]);
        }
        break;
    case CLI_LOCK:
        rc = dev(DCMD_BUDGET_LOCK, NULL, 0);
        if (rc)
            explain(rc, "lock", "", 0);
        break;
    case CLI_RUN:
        return do_run(&r);
    case CLI_SHOW:
        return do_show(&r);
    case CLI_BOUND:
        return do_bound(&r);
    default:
        break;
    }
    return rc ? 1 : 0;
}
