/* test_cli.c - the `budget` command's argument parser and suggest arithmetic
 * (target/tools/cli.c, design 7.5). */
#include "tt.h"
#include "../target/tools/cli.h"
#include "../target/core/conf.h"

#include <errno.h>

/* Split a line on spaces into a NULL-terminated argv (argv[0] = "budget"),
 * like main() would get. The storage is static, so run_argv stays valid. */
static int go(cli_req_t *r, char *err, size_t errcap, const char *line)
{
    static char store[512];
    static char *argv[128];
    int argc = 0;
    char *p;

    strncpy(store, line, sizeof store - 1);
    store[sizeof store - 1] = '\0';
    argv[argc++] = "budget";
    for (p = strtok(store, " "); p && argc < 127; p = strtok(NULL, " "))
        argv[argc++] = p;
    argv[argc] = NULL;
    return cli_parse(argc, argv, r, err, errcap);
}

static int parse(cli_req_t *r, const char *line)
{
    char err[200];
    return go(r, err, sizeof err, line);
}

static void bad(const char *line, const char *msg_has)
{
    cli_req_t r;
    char err[200] = "";
    int rc = go(&r, err, sizeof err, line);
    if (rc != EINVAL || !strstr(err, msg_has) || strchr(err, '\n'))
        TT_FAIL_AT("\"%s\": rc=%d msg=\"%s\"; want EINVAL with \"%s\" on one line", line, rc, err, msg_has);
    tt_checks++;
}

static void test_create_examples(void)
{
    cli_req_t r;

    CHECK_I64(parse(&r, "create hungry -w 10ms -b 2ms"), 0);
    CHECK_I64(r.verb, CLI_CREATE);
    CHECK(strcmp(r.cfg.name, "hungry") == 0);
    CHECK_I64(r.cfg.window_ns, MS(10));
    CHECK_I64(r.cfg.budget_ns, MS(2));
    CHECK_I64(r.cfg.bg_prio, CONF_DEFAULT_BG_PRIO);
    CHECK_I64(r.cfg.critical_ns, 0);
    CHECK_I64(r.cfg.mode, BUDGET_MODE_DEMOTE);
    CHECK_I64(r.set, CONF_SET_WINDOW | CONF_SET_BUDGET);

    CHECK_I64(parse(&r, "create hungry -w 10ms -b 2ms -c 1ms -p 40 --bg 5 --demote-senders"), 0);
    CHECK_I64(r.cfg.critical_ns, MS(1));
    CHECK_I64(r.cfg.critical_prio, 40);
    CHECK_I64(r.cfg.bg_prio, 5);
    CHECK_I64(r.cfg.mode, BUDGET_MODE_DEMOTE);
    CHECK_I64(r.cfg.demote_senders, 1);
    CHECK_I64(r.set, CONF_SET_WINDOW | CONF_SET_BUDGET | CONF_SET_CRITICAL | CONF_SET_CRITICAL_PRIO |
                     CONF_SET_BG | CONF_SET_DEMOTE_SENDERS);

    /* No -w: the default window; --bankrupt; options before the name; -b in us and s. */
    CHECK_I64(parse(&r, "create -b 500us g2 --bankrupt kill"), 0);
    CHECK(strcmp(r.cfg.name, "g2") == 0);
    CHECK_I64(r.cfg.window_ns, CONF_DEFAULT_WINDOW_NS);
    CHECK_I64(r.cfg.budget_ns, 500000);
    CHECK_I64(r.cfg.bankrupt, BUDGET_BANKRUPT_KILL);
    CHECK_I64(r.set, CONF_SET_BUDGET | CONF_SET_BANKRUPT);        /* defaults are not "given" */
    CHECK_I64(parse(&r, "create g -b 1s -w 1s --bankrupt cancel"), 0);
    CHECK_I64(r.cfg.budget_ns, 1000000000LL);
    CHECK_I64(r.cfg.bankrupt, BUDGET_BANKRUPT_CANCEL);
    CHECK_I64(parse(&r, "create g -b 1ms --bankrupt log"), 0);
    CHECK_I64(r.cfg.bankrupt, BUDGET_BANKRUPT_LOG);

    /* Long forms, and --option=value. */
    CHECK_I64(parse(&r, "create g --window 20ms --budget=4ms --critical=1ms --critical-prio 30 --bg=2"), 0);
    CHECK_I64(r.cfg.window_ns, MS(20));
    CHECK_I64(r.cfg.budget_ns, MS(4));
    CHECK_I64(r.cfg.critical_ns, MS(1));
    CHECK_I64(r.cfg.critical_prio, 30);
    CHECK_I64(r.cfg.bg_prio, 2);
}

static void test_modify_delete(void)
{
    cli_req_t r;

    CHECK_I64(parse(&r, "modify hungry -b 3ms"), 0);
    CHECK_I64(r.verb, CLI_MODIFY);
    CHECK(strcmp(r.cfg.name, "hungry") == 0);
    CHECK_I64(r.cfg.budget_ns, MS(3));
    CHECK_I64(r.set, CONF_SET_BUDGET);
    CHECK_I64(r.cfg.window_ns, 0);                   /* modify fills no defaults */
    CHECK_I64(r.cfg.bg_prio, 0);

    CHECK_I64(parse(&r, "modify hungry -p 0 --demote-senders"), 0);
    CHECK_I64(r.set, CONF_SET_CRITICAL_PRIO | CONF_SET_DEMOTE_SENDERS);
    CHECK_I64(r.cfg.critical_prio, 0);
    CHECK_I64(parse(&r, "modify hungry --bg -1"), 0);
    CHECK_I64(r.cfg.bg_prio, -1);                    /* range is the core's job */

    CHECK_I64(parse(&r, "delete hungry"), 0);
    CHECK_I64(r.verb, CLI_DELETE);
    CHECK(strcmp(r.cfg.name, "hungry") == 0);
    CHECK_I64(parse(&r, "lock"), 0);
    CHECK_I64(r.verb, CLI_LOCK);
}

static void test_join_leave(void)
{
    cli_req_t r;

    CHECK_I64(parse(&r, "join hungry 4021 4022"), 0);
    CHECK_I64(r.verb, CLI_JOIN);
    CHECK(strcmp(r.cfg.name, "hungry") == 0);
    CHECK_I64(r.npids, 2);
    CHECK_I64(r.pids[0], 4021);
    CHECK_I64(r.pids[1], 4022);
    CHECK_I64(r.kind, BUDGET_MEMBER_PROCESS);

    CHECK_I64(parse(&r, "join shared -s 3990"), 0);
    CHECK_I64(r.npids, 1);
    CHECK_I64(r.pids[0], 3990);
    CHECK_I64(r.kind, BUDGET_MEMBER_SERVER);
    CHECK_I64(parse(&r, "join shared 3990 --server"), 0);
    CHECK_I64(r.kind, BUDGET_MEMBER_SERVER);

    CHECK_I64(parse(&r, "leave hungry 4021"), 0);
    CHECK_I64(r.verb, CLI_LEAVE);
    CHECK_I64(r.npids, 1);
    CHECK_I64(r.pids[0], 4021);

    {
        char line[600];
        int n = snprintf(line, sizeof line, "join g");
        for (int i = 1; i <= BUDGET_MAX_MEMBERS; i++)
            n += snprintf(line + n, sizeof line - (size_t)n, " %d", i);
        CHECK_I64(parse(&r, line), 0);
        CHECK_I64(r.npids, BUDGET_MAX_MEMBERS);
        snprintf(line + n, sizeof line - (size_t)n, " 65");
        bad(line, "too many pids");
    }
}

static void test_run_captures_argv(void)
{
    cli_req_t r;

    CHECK_I64(parse(&r, "run -g hungry -- ./hog attack.hog"), 0);
    CHECK_I64(r.verb, CLI_RUN);
    CHECK(strcmp(r.cfg.name, "hungry") == 0);
    CHECK_I64(r.kind, BUDGET_MEMBER_PROCESS);
    CHECK_I64(r.run_argc, 2);
    CHECK(strcmp(r.run_argv[0], "./hog") == 0);
    CHECK(strcmp(r.run_argv[1], "attack.hog") == 0);
    CHECK(r.run_argv[2] == NULL);                    /* ready for execvp */

    /* Everything after the first "--" belongs to the program, options included. */
    CHECK_I64(parse(&r, "run -g g -s -- prog -s -- -g other --window=5"), 0);
    CHECK_I64(r.kind, BUDGET_MEMBER_SERVER);
    CHECK(strcmp(r.cfg.name, "g") == 0);
    CHECK_I64(r.run_argc, 6);
    CHECK(strcmp(r.run_argv[0], "prog") == 0);
    CHECK(strcmp(r.run_argv[2], "--") == 0);
    CHECK(strcmp(r.run_argv[5], "--window=5") == 0);
    CHECK_I64(parse(&r, "run --group=g -- ./a"), 0);
    CHECK_I64(r.run_argc, 1);
    CHECK_I64(parse(&r, "run -- -g g"), EINVAL);     /* the group must come before -- */
}

static void test_show_suggest_bound(void)
{
    cli_req_t r;

    CHECK_I64(parse(&r, "show"), 0);
    CHECK_I64(r.verb, CLI_SHOW);
    CHECK_I64(r.long_fmt, 0);
    CHECK_I64(r.cfg.name[0], 0);
    CHECK_I64(parse(&r, "show -l"), 0);
    CHECK_I64(r.long_fmt, 1);
    CHECK_I64(parse(&r, "show hungry"), 0);
    CHECK(strcmp(r.cfg.name, "hungry") == 0);
    CHECK_I64(parse(&r, "show -l hungry"), 0);
    CHECK_I64(r.long_fmt, 1);
    CHECK(strcmp(r.cfg.name, "hungry") == 0);
    CHECK_I64(parse(&r, "show hungry --long"), 0);
    CHECK_I64(r.long_fmt, 1);

    CHECK_I64(parse(&r, "suggest 4021 --seconds 10"), 0);
    CHECK_I64(r.verb, CLI_SUGGEST);
    CHECK_I64(r.npids, 1);
    CHECK_I64(r.pids[0], 4021);
    CHECK_I64(r.seconds, 10);
    CHECK_I64(r.window_ns, MS(100));
    CHECK_I64(parse(&r, "suggest 4021"), 0);
    CHECK_I64(r.seconds, 10);                        /* defaults: 10 s, 100 ms */
    CHECK_I64(r.window_ns, MS(100));
    CHECK_I64(parse(&r, "suggest --seconds=3 -w 20ms 77"), 0);
    CHECK_I64(r.seconds, 3);
    CHECK_I64(r.window_ns, MS(20));
    CHECK_I64(r.pids[0], 77);
    CHECK_I64(parse(&r, "suggest 5 --seconds 3600 -w 2ms"), 0);
    CHECK_I64(parse(&r, "suggest 5 -w 1s"), 0);

    CHECK_I64(parse(&r, "bound --loop 10ms,1ms,0.2ms"), 0);   /* the design's own example */
    CHECK_I64(r.verb, CLI_BOUND);
    CHECK_I64(r.loop.period_ns, MS(10));
    CHECK_I64(r.loop.work_ns, MS(1));
    CHECK_I64(r.loop.jitter_ns, MS(0.2));
    CHECK_I64(r.sys.tick_ns, MS(1));
    CHECK_I64(r.sys.reaction_ns, 500000);
    CHECK_I64(r.sys.rescan_ns, 0);
    CHECK_I64(parse(&r, "bound --loop=10ms,1ms,200us --tick 2ms --rcap 0.25ms"), 0);
    CHECK_I64(r.loop.jitter_ns, 200000);
    CHECK_I64(r.sys.tick_ns, MS(2));
    CHECK_I64(r.sys.reaction_ns, 250000);
    CHECK_I64(parse(&r, "bound --loop 1.5ms,0.50ms,0 --tick 1ms"), 0);
    CHECK_I64(r.loop.period_ns, 1500000);
    CHECK_I64(r.loop.work_ns, 500000);
    CHECK_I64(r.loop.jitter_ns, 0);                  /* a loop with no measured jitter */
    CHECK_I64(parse(&r, "bound --loop 2s,1s,0.0005ms"), 0);
    CHECK_I64(r.loop.jitter_ns, 500);
}

static void test_help(void)
{
    cli_req_t r;
    char err[100];

    CHECK_I64(parse(&r, "help"), 0);
    CHECK_I64(r.verb, CLI_HELP);
    CHECK_I64(parse(&r, "-h"), 0);
    CHECK_I64(r.verb, CLI_HELP);
    CHECK_I64(parse(&r, "--help"), 0);
    CHECK_I64(r.verb, CLI_HELP);
    CHECK_I64(parse(&r, "create --help"), 0);
    CHECK_I64(r.verb, CLI_HELP);
    CHECK_I64(parse(&r, "run -g g -h"), 0);
    CHECK_I64(r.verb, CLI_HELP);
    {
        char *argv[] = { "budget", NULL };
        CHECK_I64(cli_parse(1, argv, &r, err, sizeof err), 0);   /* a bare `budget` shows the help */
        CHECK_I64(r.verb, CLI_HELP);
    }

    const char *u = cli_usage();
    CHECK(u != NULL && strlen(u) > 200);
    CHECK(u[strlen(u) - 1] == '\n');
    static const char *const words[] = { "create", "modify", "delete", "join", "leave", "run", "show",
                                         "suggest", "bound", "lock", "help",
                                         "--demote-senders", "--bankrupt", "--seconds", "--loop" };
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
        CHECK_STR_HAS(u, words[i]);
}

static void test_errors(void)
{
    bad("frobnicate", "unknown command 'frobnicate'");
    bad("Create g -b 1ms", "unknown command");

    bad("create", "needs a group name");
    bad("create -b 1ms", "needs a group name");
    bad("create g", "needs -b");
    bad("create g -w 10ms", "needs -b");
    bad("create g -b", "-b needs a value");
    bad("create g -b 2.5ms", "bad value '2.5ms' for -b");
    bad("create g -b 2m", "bad value '2m'");
    bad("create g -b 0ms", "bad value '0ms'");
    bad("create g -b -1ms", "bad value '-1ms'");
    bad("create g -b 10", "bad value '10'");
    bad("create g -b 1ms -b 2ms", "-b is given twice");
    bad("create g --budget 1ms --budget=2ms", "--budget is given twice");
    bad("create g -b 1ms -p x", "bad value 'x' for -p");
    bad("create g -b 1ms -p 99999999999", "bad value");
    bad("create g -b 1ms --bg", "--bg needs a value");
    bad("create g -b 1ms --bankrupt reboot", "use log, cancel or kill");
    bad("create g -b 1ms --demote-senders=yes", "does not take a value");
    bad("create g -b 1ms --demote-senders --demote-senders", "given twice");
    bad("create g -b 1ms --sporadic", "unknown option '--sporadic'");   /* removed 2026-11-30 */
    bad("create g -b 1ms --nonsense", "unknown option '--nonsense'");
    bad("create g -b 1ms -z", "unknown option '-z'");
    bad("create g h -b 1ms", "unexpected 'h'");
    bad("create bad.name -b 1ms", "not a group name");
    bad("create abcdefghijklmnop -b 1ms", "not a group name");

    bad("modify", "needs a group name");
    bad("modify g", "at least one option");
    bad("modify g -b 3.5ms", "bad value");

    bad("delete", "needs a group name");
    bad("delete a b", "unexpected 'b'");
    bad("delete -x", "unknown option");

    bad("join", "needs a group name");
    bad("join g", "at least one process id");
    bad("join g -s", "at least one process id");
    bad("join g abc", "'abc' is not a process id");
    bad("join g 0", "not a process id");
    bad("join g -4", "unknown option '-4'");
    bad("join g 99999999999", "not a process id");
    bad("join g 4021 --force", "unknown option");
    bad("leave g", "at least one process id");
    bad("leave g -s 4021", "unknown option '-s'");
    bad("leave g 12x", "not a process id");

    bad("run", "needs -g");
    bad("run -- ./a", "needs -g");
    bad("run -g g ./a", "unexpected './a'");
    bad("run -g g", "needs -- before the program");
    bad("run -g g --", "needs a program after --");
    bad("run -g", "-g needs a value");
    bad("run -g g -g h -- ./a", "-g is given twice");
    bad("run -g g -x -- ./a", "unknown option '-x'");
    bad("run -g bad.name -- ./a", "not a group name");

    bad("show a b", "at most one group name");
    bad("show -x", "unknown option");

    bad("suggest", "needs a process id");
    bad("suggest abc", "not a process id");
    bad("suggest 1 2", "one process id");
    bad("suggest 5 --seconds 0", "from 1 to 3600");
    bad("suggest 5 --seconds 3601", "from 1 to 3600");
    bad("suggest 5 --seconds", "--seconds needs a value");
    bad("suggest 5 --seconds x", "bad value 'x'");
    bad("suggest 5 -w 1ms", "from 2ms to 1s");
    bad("suggest 5 -w 2s", "from 2ms to 1s");
    bad("suggest 5 -w 1.5ms", "bad value '1.5ms'");     /* only `bound` takes decimals */
    bad("suggest 5 --seconds 1 --seconds 2", "given twice");

    bad("bound", "needs --loop");
    bad("bound --loop", "--loop needs a value");
    bad("bound --loop 10ms", "three durations");
    bad("bound --loop 10ms,1ms", "three durations");
    bad("bound --loop 10ms,1ms,0.2ms,5ms", "three durations");
    bad("bound --loop 10ms,,1ms", "three durations");
    bad("bound --loop ,1ms,1ms", "three durations");
    bad("bound --loop 10ms,1ms,", "three durations");
    bad("bound --loop 0ms,1ms,1ms", "--loop period");
    bad("bound --loop 10ms,0,1ms", "--loop work");
    bad("bound --loop 10ms,1ms,-1ms", "--loop jitter");
    bad("bound --loop 10ms,1ms,2", "--loop jitter");
    bad("bound --loop 10ms,1ms,0.0001us", "--loop jitter");   /* finer than a nanosecond */
    bad("bound --loop 10ms,1ms,1.ms", "--loop jitter");
    bad("bound --loop 10ms,1ms,.5ms", "--loop jitter");
    bad("bound --loop 10ms,1ms,1ms --tick 0ms", "bad value '0ms' for --tick");
    bad("bound --loop 10ms,1ms,1ms --rcap x", "bad value 'x' for --rcap");
    bad("bound --loop 1ms,1ms,1ms --loop 2ms,1ms,1ms", "given twice");
    bad("bound 10ms", "unexpected '10ms'");
    bad("bound --loop 10ms,1ms,1ms --tick=1ms --tick 2ms", "given twice");

    bad("lock now", "no arguments");
}

static void test_error_buffer_is_safe(void)
{
    cli_req_t r;
    char err[12];
    char *argv[] = { "budget", "frobnicate-with-a-very-long-name", NULL };

    /* A tiny buffer is cut, not overrun; a missing buffer is allowed. */
    CHECK_I64(cli_parse(2, argv, &r, err, sizeof err), EINVAL);
    CHECK(strlen(err) < sizeof err);
    CHECK_I64(cli_parse(2, argv, &r, NULL, 0), EINVAL);
    CHECK_I64(cli_parse(2, argv, &r, err, 0), EINVAL);

    /* A long word in a message is cut so the line stays one short line. */
    char big[200];
    cli_req_t r2;
    char msg[200];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    char *argv2[] = { "budget", big, NULL };
    CHECK_I64(cli_parse(2, argv2, &r2, msg, sizeof msg), EINVAL);
    CHECK(strlen(msg) < 100);
}

static void test_suggest_worked_examples(void)
{
    int64_t out = -1;
    int64_t one[1];
    int64_t v[101];
    int i;

    /* One window of 2.31 ms: 2.31 * 1.2 = 2.772 ms, up to the next 100 us = 2.8 ms. */
    one[0] = 2310000;
    CHECK_I64(cli_suggest(one, 1, &out), 0);
    CHECK_I64(out, 2800000);

    /* Already on a boundary: 1 ms * 1.2 = 1.2 ms exactly, no extra rounding. */
    one[0] = 1000000;
    CHECK_I64(cli_suggest(one, 1, &out), 0);
    CHECK_I64(out, 1200000);
    one[0] = 100000;                                 /* 100 us -> 120 us -> 200 us */
    CHECK_I64(cli_suggest(one, 1, &out), 0);
    CHECK_I64(out, 200000);
    one[0] = 0;                                      /* an idle process still gets the 100 us floor */
    CHECK_I64(cli_suggest(one, 1, &out), 0);
    CHECK_I64(out, 100000);
    one[0] = 1;                                      /* 1 ns * 1.2 rounds up, then up to 100 us */
    CHECK_I64(cli_suggest(one, 1, &out), 0);
    CHECK_I64(out, 100000);

    /* 100 windows of 0.1, 0.2 ... 10 ms: nearest rank 99 is 9.9 ms; 11.88 ms rounds up to 11.9 ms. */
    for (i = 0; i < 100; i++)
        v[i] = (int64_t)(i + 1) * 100000;
    CHECK_I64(cli_suggest(v, 100, &out), 0);
    CHECK_I64(out, 11900000);

    /* 101 windows of 1..101 ms: rank ceil(99.99) = 100 is 100 ms; 120 ms exactly. */
    for (i = 0; i < 101; i++)
        v[i] = (int64_t)(i + 1) * 1000000;
    CHECK_I64(cli_suggest(v, 101, &out), 0);
    CHECK_I64(out, 120000000);

    /* One spike in 100 windows is above the 99th percentile and is ignored... */
    for (i = 0; i < 100; i++)
        v[i] = 1000000;
    v[37] = 50000000;
    CHECK_I64(cli_suggest(v, 100, &out), 0);
    CHECK_I64(out, 1200000);
    /* ...but in 50 windows the same spike is the 99th percentile (rank 50 of 50). */
    for (i = 0; i < 50; i++)
        v[i] = 1000000;
    v[10] = 50000000;
    CHECK_I64(cli_suggest(v, 50, &out), 0);
    CHECK_I64(out, 60000000);

    /* Input order does not matter and the input is not modified. */
    v[0] = 3000000; v[1] = 1000000; v[2] = 2000000;
    CHECK_I64(cli_suggest(v, 3, &out), 0);
    CHECK_I64(out, 3600000);                         /* rank ceil(2.97) = 3 -> 3 ms * 1.2 */
    CHECK_I64(v[0], 3000000);
    CHECK_I64(v[1], 1000000);

    out = 12345;
    CHECK_I64(cli_suggest(v, 0, &out), EINVAL);
    CHECK_I64(cli_suggest(v, -3, &out), EINVAL);
    CHECK_I64(cli_suggest(NULL, 1, &out), EINVAL);
    v[1] = -1;
    CHECK_I64(cli_suggest(v, 3, &out), EINVAL);
    one[0] = INT64_MAX;
    CHECK_I64(cli_suggest(one, 1, &out), EINVAL);    /* would overflow the +20% */
    CHECK_I64(out, 12345);                           /* failures leave the result alone */
}

const tt_case_t cli_cases[] = {
    { "cli_create_examples", test_create_examples },
    { "cli_modify_delete", test_modify_delete },
    { "cli_join_leave", test_join_leave },
    { "cli_run_captures_argv", test_run_captures_argv },
    { "cli_show_suggest_bound", test_show_suggest_bound },
    { "cli_help", test_help },
    { "cli_errors", test_errors },
    { "cli_error_buffer_is_safe", test_error_buffer_is_safe },
    { "cli_suggest_worked_examples", test_suggest_worked_examples },
    { NULL, NULL }
};
