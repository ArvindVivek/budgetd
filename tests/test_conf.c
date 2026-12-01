/* test_conf.c - the config/text-command parser (target/core/conf.c, design 7.3). */
#include "tt.h"
#include "../target/core/conf.h"

#include <errno.h>
#include <stdio.h>

static int parse(const char *line, conf_cmd_t *c)
{
    conf_err_t e;
    return conf_parse_line(line, c, &e);
}

/* One bad line: EINVAL, the exact column, and a message that names the problem. */
static void bad(const char *line, int col, const char *msg_has)
{
    conf_cmd_t c;
    conf_err_t e = { 0, 0, "" };
    int rc = conf_parse_line(line, &c, &e);
    if (rc != EINVAL || e.col != col || !strstr(e.msg, msg_has))
        TT_FAIL_AT("\"%s\": rc=%d col=%d msg=\"%s\"; want EINVAL col=%d msg has \"%s\"",
                   line, rc, e.col, e.msg, col, msg_has);
    tt_checks++;
}

static void test_design_examples(void)
{
    conf_cmd_t c;

    CHECK_I64(parse("create hungry window=10ms budget=2ms bg=5", &c), 0);
    CHECK_I64(c.verb, CONF_CREATE);
    CHECK(strcmp(c.cfg.name, "hungry") == 0);
    CHECK_I64(c.cfg.window_ns, MS(10));
    CHECK_I64(c.cfg.budget_ns, MS(2));
    CHECK_I64(c.cfg.bg_prio, 5);
    CHECK_I64(c.set, CONF_SET_WINDOW | CONF_SET_BUDGET | CONF_SET_BG);

    CHECK_I64(parse("modify hungry budget=3ms", &c), 0);
    CHECK_I64(c.verb, CONF_MODIFY);
    CHECK(strcmp(c.cfg.name, "hungry") == 0);
    CHECK_I64(c.cfg.budget_ns, MS(3));
    CHECK_I64(c.set, CONF_SET_BUDGET);

    CHECK_I64(parse("join hungry 4021", &c), 0);
    CHECK_I64(c.verb, CONF_JOIN);
    CHECK_I64(c.npids, 1);
    CHECK_I64(c.pids[0], 4021);
    CHECK_I64(c.kind, BUDGET_MEMBER_PROCESS);

    CHECK_I64(parse("join shared 3990 server", &c), 0);
    CHECK(strcmp(c.cfg.name, "shared") == 0);
    CHECK_I64(c.npids, 1);
    CHECK_I64(c.pids[0], 3990);
    CHECK_I64(c.kind, BUDGET_MEMBER_SERVER);

    CHECK_I64(parse("delete hungry", &c), 0);
    CHECK_I64(c.verb, CONF_DELETE);
    CHECK(strcmp(c.cfg.name, "hungry") == 0);
}

static void test_create_defaults_and_all_keys(void)
{
    conf_cmd_t c;

    CHECK_I64(parse("create g budget=1ms", &c), 0);
    CHECK_I64(c.cfg.window_ns, CONF_DEFAULT_WINDOW_NS);
    CHECK_I64(c.cfg.bg_prio, CONF_DEFAULT_BG_PRIO);
    CHECK_I64(c.cfg.critical_ns, 0);
    CHECK_I64(c.cfg.critical_prio, 0);
    CHECK_I64(c.cfg.mode, BUDGET_MODE_DEMOTE);
    CHECK_I64(c.cfg.bankrupt, BUDGET_BANKRUPT_LOG);
    CHECK_I64(c.cfg.demote_senders, 0);
    CHECK_I64(c.set, CONF_SET_BUDGET);   /* defaults are not "given" */

    CHECK_I64(parse("create all window=20ms budget=4ms critical=1ms critical_prio=40 bg=3 "
                    "mode=demote bankrupt=kill demote_senders=1", &c), 0);
    CHECK_I64(c.cfg.window_ns, MS(20));
    CHECK_I64(c.cfg.budget_ns, MS(4));
    CHECK_I64(c.cfg.critical_ns, MS(1));
    CHECK_I64(c.cfg.critical_prio, 40);
    CHECK_I64(c.cfg.bg_prio, 3);
    CHECK_I64(c.cfg.mode, BUDGET_MODE_DEMOTE);
    CHECK_I64(c.cfg.bankrupt, BUDGET_BANKRUPT_KILL);
    CHECK_I64(c.cfg.demote_senders, 1);
    CHECK_I64(c.set, 0xFFu);

    CHECK_I64(parse("create a budget=500us bankrupt=cancel mode=demote", &c), 0);
    CHECK_I64(c.cfg.budget_ns, 500000);
    CHECK_I64(c.cfg.bankrupt, BUDGET_BANKRUPT_CANCEL);
    CHECK_I64(parse("create s budget=1s window=1s", &c), 0);
    CHECK_I64(c.cfg.budget_ns, 1000000000LL);
}

static void test_layout_and_comments(void)
{
    conf_cmd_t c;

    CHECK_I64(parse("", &c), 0);
    CHECK_I64(c.verb, CONF_NONE);
    CHECK_I64(parse("   \t  ", &c), 0);
    CHECK_I64(c.verb, CONF_NONE);
    CHECK_I64(parse("# a whole-line comment", &c), 0);
    CHECK_I64(c.verb, CONF_NONE);
    CHECK_I64(parse("   # indented comment", &c), 0);
    CHECK_I64(c.verb, CONF_NONE);

    CHECK_I64(parse("  create\tg \t budget=1ms   # trailing comment", &c), 0);
    CHECK_I64(c.verb, CONF_CREATE);
    CHECK_I64(c.cfg.budget_ns, MS(1));
    CHECK_I64(parse("lock", &c), 0);
    CHECK_I64(c.verb, CONF_LOCK);
    CHECK_I64(parse("lock # now", &c), 0);
    CHECK_I64(parse("delete g#note", &c), 0);   /* '#' ends the word */
    CHECK(strcmp(c.cfg.name, "g") == 0);
    CHECK_I64(parse("lock\r\n", &c), 0);        /* CRLF files */
    CHECK_I64(parse("create g budget=1ms\n", &c), 0);

    /* A 15-character name is the longest allowed; '_' and '-' are fine. */
    CHECK_I64(parse("delete AZaz09_-AZaz09_", &c), 0);
    CHECK(strcmp(c.cfg.name, "AZaz09_-AZaz09_") == 0);
}

static void test_join_leave_pids(void)
{
    conf_cmd_t c;

    CHECK_I64(parse("join g 1 22 333", &c), 0);
    CHECK_I64(c.npids, 3);
    CHECK_I64(c.pids[2], 333);
    CHECK_I64(parse("join g 7 8 server", &c), 0);
    CHECK_I64(c.npids, 2);
    CHECK_I64(c.kind, BUDGET_MEMBER_SERVER);
    CHECK_I64(parse("leave g 4021 4022", &c), 0);
    CHECK_I64(c.verb, CONF_LEAVE);
    CHECK_I64(c.npids, 2);
    CHECK_I64(c.pids[1], 4022);
    CHECK_I64(c.kind, BUDGET_MEMBER_PROCESS);
    CHECK_I64(parse("join g 2147483647", &c), 0);
    CHECK_I64(c.pids[0], 2147483647);

    /* Exactly 64 pids fit. */
    {
        char line[600];
        int n = snprintf(line, sizeof line, "join g");
        for (int i = 1; i <= BUDGET_MAX_MEMBERS; i++)
            n += snprintf(line + n, sizeof line - (size_t)n, " %d", i);
        CHECK_I64(parse(line, &c), 0);
        CHECK_I64(c.npids, BUDGET_MAX_MEMBERS);
        CHECK_I64(c.pids[63], 64);
    }
}

static void test_bad_inputs(void)
{
    /* "create g " is 9 characters, so the first key starts at column 10, and a
     * 10-character key=value pair is followed by a space at 20 and the next word at 21. */
    bad("frobnicate x", 1, "unknown command 'frobnicate'");
    bad("  Create g budget=1ms", 3, "unknown command");
    bad("create g budget=2ms windw=10ms", 21, "unknown key 'windw'");
    bad("create g budget=2ms budget=3ms", 21, "given twice");
    bad("create g budget=", 17, "missing value for 'budget'");
    bad("create g budget=2m", 18, "unit must be us, ms or s");
    bad("create g budget=2", 18, "needs a unit");
    bad("create g budget=2.5ms", 18, "no fractions");
    bad("create g budget=0ms", 17, "above zero");
    bad("create g budget=-2ms", 17, "cannot be negative");
    bad("create g budget=ms", 17, "needs a number");
    bad("create g budget=99999999999999999999s", 17, "too large");
    bad("create g budget=9223372036854775807ms", 17, "too large");
    bad("create bad.name budget=1ms", 11, "bad character '.'");
    bad("create abcdefghijklmnop budget=1ms", 23, "too long");
    bad("create g budget=1ms bg=x", 24, "bg");
    bad("create g budget=1ms bg=5x", 25, "whole number");
    bad("create g budget=1ms bg=99999999999", 24, "too large");
    bad("create g budget=1ms critical_prio=", 35, "missing value for 'critical_prio'");
    bad("create g budget=1ms mode=fast", 26, "mode must be demote, not 'fast'");
    bad("create g budget=1ms mode=sporadic", 26, "mode must be demote, not 'sporadic'");   /* removed 2026-11-30 */
    bad("create g budget=1ms bankrupt=reboot", 30, "bankrupt must be log, cancel or kill");
    bad("create g budget=1ms demote_senders=2", 36, "must be 0 or 1");
    bad("create g budget=1ms fast", 21, "expected KEY=VALUE");
    bad("create g budget=1ms =5", 21, "missing key");
    bad("create g window=10ms", 21, "create needs budget=");
    bad("create", 7, "needs a group name");
    bad("create   ", 7, "needs a group name");
    bad("modify g", 9, "at least one KEY=VALUE");
    bad("modify g # nothing", 9, "at least one KEY=VALUE");
    bad("delete", 7, "needs a group name");
    bad("delete g x", 10, "unexpected 'x'");
    bad("lock now", 6, "no arguments");
    bad("join g", 7, "needs at least one pid");
    bad("join g server", 8, "before 'server'");
    bad("join g 12x4", 10, "not a process id");
    bad("join g abc", 8, "not a process id");
    bad("join g 0", 8, "above zero");
    bad("join g -5", 8, "above zero");
    bad("join g 99999999999", 8, "too large");
    bad("join g 5 server now", 17, "nothing may follow 'server'");
    bad("leave g 5 server", 11, "does not take 'server'");
    bad("leave g", 8, "needs at least one pid");
    bad("create\tg\tbudget=1ms\tmode=x", 26, "mode must be");

    /* 65 pids: the error points at the 65th. */
    {
        char line[600];
        int n = snprintf(line, sizeof line, "join g"), col65 = 0;
        for (int i = 1; i <= BUDGET_MAX_MEMBERS + 1; i++) {
            if (i == BUDGET_MAX_MEMBERS + 1)
                col65 = n + 2;
            n += snprintf(line + n, sizeof line - (size_t)n, " %d", i);
        }
        bad(line, col65, "too many pids");
    }
}

static void test_error_message_is_safe(void)
{
    conf_cmd_t c;
    conf_err_t e;
    /* Control bytes and long words are shown tamed and truncated, never raw. */
    CHECK_I64(conf_parse_line("bad\x01verb_that_is_far_too_long_to_print", &c, &e), EINVAL);
    CHECK(strstr(e.msg, "...") != NULL);
    CHECK(strchr(e.msg, '\x01') == NULL);
    CHECK(strlen(e.msg) < sizeof e.msg);
    CHECK_I64(e.line, 0);   /* conf_parse_line leaves line at 0 */
}

typedef struct {
    int n;
    int lines[8];
    conf_verb_t verbs[8];
    int stop_at;           /* return nonzero on this call (1-based), 0 = never */
} collect_t;

static int collect(void *arg, const conf_cmd_t *cmd, int line)
{
    collect_t *c = arg;
    if (c->n < 8) {
        c->lines[c->n] = line;
        c->verbs[c->n] = cmd->verb;
    }
    c->n++;
    return c->stop_at && c->n == c->stop_at ? 77 : 0;
}

static void test_parse_text_lines(void)
{
    static const char text[] =
        "# budgetd config\n"
        "\n"
        "create hungry window=10ms budget=2ms   # the hog's cap\n"
        "   \t\n"
        "join hungry 4021 4022\r\n"
        "lock";                            /* no final newline */
    collect_t c = { 0 };
    conf_err_t e = { 0, 0, "" };

    CHECK_I64(conf_parse_text(text, collect, &c, &e), 0);
    CHECK_I64(c.n, 3);
    CHECK_I64(c.lines[0], 3);
    CHECK_I64(c.lines[1], 5);
    CHECK_I64(c.lines[2], 6);
    CHECK_I64(c.verbs[0], CONF_CREATE);
    CHECK_I64(c.verbs[1], CONF_JOIN);
    CHECK_I64(c.verbs[2], CONF_LOCK);

    c.n = 0;
    CHECK_I64(conf_parse_text("", collect, &c, &e), 0);
    CHECK_I64(conf_parse_text("\n\n# only comments\n", collect, &c, &e), 0);
    CHECK_I64(c.n, 0);
}

static void test_parse_text_error_has_line_and_col(void)
{
    static const char text[] =
        "create a budget=1ms\n"
        "create b budget=1ms\n"
        "\n"
        "create c budget=1ms windw=5ms\n"
        "create d budget=1ms\n";
    collect_t c = { 0 };
    conf_err_t e = { 0, 0, "" };

    CHECK_I64(conf_parse_text(text, collect, &c, &e), EINVAL);
    CHECK_I64(e.line, 4);
    CHECK_I64(e.col, 21);
    CHECK_STR_HAS(e.msg, "unknown key 'windw'");
    CHECK_I64(c.n, 2);                  /* lines before the error were delivered; none after */

    /* The error is on the very first line, and on a last line with no newline. */
    CHECK_I64(conf_parse_text("zap", collect, &c, &e), EINVAL);
    CHECK_I64(e.line, 1);
    CHECK_I64(e.col, 1);
    CHECK_I64(conf_parse_text("lock\nlock\ndelete", collect, &c, &e), EINVAL);
    CHECK_I64(e.line, 3);
    CHECK_I64(e.col, 7);
}

static void test_parse_text_callback_stops(void)
{
    collect_t c = { .stop_at = 2 };
    conf_err_t e = { 0, 0, "" };

    CHECK_I64(conf_parse_text("lock\nlock\nlock\n", collect, &c, &e), 77);
    CHECK_I64(c.n, 2);                  /* nothing after the failing callback */
}

static void test_parse_dur(void)
{
    int64_t ns = -1;

    CHECK_I64(conf_parse_dur("10ms", &ns), 0);
    CHECK_I64(ns, 10000000);
    CHECK_I64(conf_parse_dur("250us", &ns), 0);
    CHECK_I64(ns, 250000);
    CHECK_I64(conf_parse_dur("3s", &ns), 0);
    CHECK_I64(ns, 3000000000LL);
    CHECK_I64(conf_parse_dur("1us", &ns), 0);
    CHECK_I64(ns, 1000);
    CHECK_I64(conf_parse_dur("007ms", &ns), 0);
    CHECK_I64(ns, 7000000);

    ns = -1;
    CHECK_I64(conf_parse_dur("", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("ms", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("10", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("10m", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("10 ms", &ns), EINVAL);
    CHECK_I64(conf_parse_dur(" 10ms", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("10ms ", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("1.5s", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("0.2ms", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("0ms", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("-1ms", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("10MS", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("9223372036854775807s", &ns), EINVAL);
    CHECK_I64(conf_parse_dur("9223372036s", &ns), 0);          /* just under INT64_MAX ns */
    CHECK_I64(conf_parse_dur("9223372037s", &ns), EINVAL);     /* just over */
    CHECK_I64(conf_parse_dur(NULL, &ns), EINVAL);
    CHECK_I64(ns, 9223372036000000000LL);                      /* failures leave *ns alone */
}

static void test_apply_set(void)
{
    budget_group_cfg_t dst;
    conf_cmd_t c;

    memset(&dst, 0, sizeof dst);
    strcpy(dst.name, "keep");
    dst.window_ns = MS(100);
    dst.budget_ns = MS(10);
    dst.critical_ns = MS(1);
    dst.critical_prio = 40;
    dst.bg_prio = 5;
    dst.bankrupt = BUDGET_BANKRUPT_KILL;
    dst.demote_senders = 1;

    CHECK_I64(parse("modify keep budget=3ms mode=demote", &c), 0);
    conf_apply_set(&dst, &c);
    CHECK_I64(dst.budget_ns, MS(3));
    CHECK_I64(dst.mode, BUDGET_MODE_DEMOTE);
    CHECK_I64(dst.window_ns, MS(100));     /* untouched */
    CHECK_I64(dst.critical_ns, MS(1));
    CHECK_I64(dst.critical_prio, 40);
    CHECK_I64(dst.bg_prio, 5);
    CHECK_I64(dst.bankrupt, BUDGET_BANKRUPT_KILL);
    CHECK_I64(dst.demote_senders, 1);
    CHECK(strcmp(dst.name, "keep") == 0);

    CHECK_I64(parse("modify keep window=20ms critical=0ms", &c), EINVAL);   /* zero is not a duration */
    CHECK_I64(parse("modify keep window=20ms critical_prio=0 bg=2 bankrupt=log demote_senders=0", &c), 0);
    conf_apply_set(&dst, &c);
    CHECK_I64(dst.window_ns, MS(20));
    CHECK_I64(dst.critical_prio, 0);
    CHECK_I64(dst.bg_prio, 2);
    CHECK_I64(dst.bankrupt, BUDGET_BANKRUPT_LOG);
    CHECK_I64(dst.demote_senders, 0);
    CHECK_I64(dst.budget_ns, MS(3));       /* still the earlier value */
}

const tt_case_t conf_cases[] = {
    { "conf_design_examples", test_design_examples },
    { "conf_create_defaults_and_all_keys", test_create_defaults_and_all_keys },
    { "conf_layout_and_comments", test_layout_and_comments },
    { "conf_join_leave_pids", test_join_leave_pids },
    { "conf_bad_inputs", test_bad_inputs },
    { "conf_error_message_is_safe", test_error_message_is_safe },
    { "conf_parse_text_lines", test_parse_text_lines },
    { "conf_parse_text_error_has_line_and_col", test_parse_text_error_has_line_and_col },
    { "conf_parse_text_callback_stops", test_parse_text_callback_stops },
    { "conf_parse_dur", test_parse_dur },
    { "conf_apply_set", test_apply_set },
    { NULL, NULL }
};
