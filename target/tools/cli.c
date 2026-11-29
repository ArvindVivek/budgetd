/*
 * cli.c - argument parsing and the `suggest` arithmetic of the `budget`
 * command (design 7.5). Portable C11: no devctl, no fork, so the Mac tests
 * cover every branch. target/tools/budget.c turns a cli_req_t into devctl calls.
 *
 * Every error is one plain-English line that says what to type instead.
 * Durations use conf_parse_dur (whole numbers with us, ms or s), with one
 * exception: `budget bound` also takes decimals such as 0.2ms, because the
 * design's own example is `--loop 10ms,1ms,0.2ms`.
 */
#include "cli.h"
#include "conf.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static int fail(char *err, size_t cap, const char *fmt, ...)
{
    if (err && cap > 0) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err, cap, fmt, ap);
        va_end(ap);
    }
    return EINVAL;
}

/* ---------------------------------------------------------------- values --- */

static int check_name(const char *s, char *err, size_t cap)
{
    size_t len = strlen(s), i;
    int ok = len >= 1 && len <= BUDGET_NAME_MAX;
    for (i = 0; ok && i < len; i++)
        ok = (s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'z') ||
             (s[i] >= 'A' && s[i] <= 'Z') || s[i] == '_' || s[i] == '-';
    if (!ok)
        return fail(err, cap, "'%.20s' is not a group name; use 1 to %d letters, digits, '_' or '-'",
                    s, BUDGET_NAME_MAX);
    return 0;
}

/* Decimal integer in lo..hi. */
static int parse_int(const char *s, int64_t lo, int64_t hi, int64_t *out)
{
    int neg = (s[0] == '-');
    const char *p = s + neg;
    int64_t v = 0;
    if (!*p)
        return EINVAL;
    for (; *p; p++) {
        if (*p < '0' || *p > '9')
            return EINVAL;
        if (v <= INT32_MAX)
            v = v * 10 + (*p - '0');
    }
    if (neg)
        v = -v;
    if (v < lo || v > hi)
        return EINVAL;
    *out = v;
    return 0;
}

/* conf_parse_dur plus, when `frac` is set, decimals like 0.2ms that come out
 * to a whole number of nanoseconds. Zero is accepted only with `zero_ok`. */
static int parse_dur(const char *s, int frac, int zero_ok, int64_t *ns)
{
    const char *p = s;
    int64_t whole = 0, fracv = 0, mult, scale;
    int nfrac = 0;

    if (conf_parse_dur(s, ns) == 0)
        return 0;
    if (!frac)
        return EINVAL;
    if (zero_ok && (strcmp(s, "0") == 0 || strcmp(s, "0us") == 0 || strcmp(s, "0ms") == 0 ||
                    strcmp(s, "0s") == 0)) {
        *ns = 0;
        return 0;
    }
    if (*p < '0' || *p > '9')
        return EINVAL;
    for (; *p >= '0' && *p <= '9'; p++) {
        if (whole > INT32_MAX)
            return EINVAL;
        whole = whole * 10 + (*p - '0');
    }
    if (*p == '.') {
        p++;
        if (*p < '0' || *p > '9')
            return EINVAL;
        for (; *p >= '0' && *p <= '9'; p++) {
            if (nfrac >= 9)
                return EINVAL;
            fracv = fracv * 10 + (*p - '0');
            nfrac++;
        }
        while (nfrac > 0 && fracv % 10 == 0) {   /* 0.50ms is 0.5ms */
            fracv /= 10;
            nfrac--;
        }
    }
    if (strcmp(p, "us") == 0)
        mult = 1000;
    else if (strcmp(p, "ms") == 0)
        mult = 1000000;
    else if (strcmp(p, "s") == 0)
        mult = 1000000000;
    else
        return EINVAL;
    scale = mult;
    for (int i = 0; i < nfrac; i++) {
        if (scale % 10)
            return EINVAL;                       /* finer than one nanosecond */
        scale /= 10;
    }
    *ns = whole * mult + fracv * scale;
    if (*ns == 0 && !zero_ok)
        return EINVAL;
    return 0;
}

/* ---------------------------------------------------------------- options --- */

/* Does `a` name this option: "-w", "--window" or "--window=VALUE"? */
static int is_opt(const char *a, const char *shortn, const char *longn)
{
    size_t n;
    if (shortn && strcmp(a, shortn) == 0)
        return 1;
    if (!longn)
        return 0;
    n = strlen(longn);
    return strncmp(a, longn, n) == 0 && (a[n] == '\0' || a[n] == '=');
}

/* The value of option `a` at argv[*i]: after '=' for a long option, else the
 * next word. */
static int opt_value(int argc, char **argv, int *i, const char *a, const char *shown,
                     const char *example, const char **val, char *err, size_t cap)
{
    const char *eq = strncmp(a, "--", 2) == 0 ? strchr(a, '=') : NULL;
    if (eq) {
        *val = eq + 1;
        return 0;
    }
    if (*i + 1 >= argc)
        return fail(err, cap, "%s needs a value, for example %s %s", shown, shown, example);
    *val = argv[++*i];
    return 0;
}

static int bad_value(char *err, size_t cap, const char *shown, const char *val, const char *want)
{
    return fail(err, cap, "bad value '%.20s' for %s: %s", val, shown, want);
}

static int dur_opt(cli_req_t *out, uint32_t bit, const char *shown, const char *val,
                   int64_t *dst, char *err, size_t cap)
{
    if (parse_dur(val, 0, 0, dst))
        return bad_value(err, cap, shown, val, "use a whole number with us, ms or s, such as 10ms");
    out->set |= bit;
    return 0;
}

/* Options shared by create and modify. Sets *handled when `a` was one of them. */
static int cfg_option(int argc, char **argv, int *i, cli_req_t *out, int *handled, char *err, size_t cap)
{
    static const struct {
        const char *shortn, *longn, *example;
        uint32_t bit;
        int kind;     /* 0 duration, 1 int, 2 flag, 3 bankrupt */
    } o[] = {
        { "-w", "--window",         "10ms", CONF_SET_WINDOW,         0 },
        { "-b", "--budget",         "2ms",  CONF_SET_BUDGET,         0 },
        { "-c", "--critical",       "1ms",  CONF_SET_CRITICAL,       0 },
        { "-p", "--critical-prio",  "40",   CONF_SET_CRITICAL_PRIO,  1 },
        { NULL, "--bg",             "5",    CONF_SET_BG,             1 },
        { NULL, "--sporadic",       "",     CONF_SET_MODE,           2 },
        { NULL, "--demote-senders", "",     CONF_SET_DEMOTE_SENDERS, 2 },
        { NULL, "--bankrupt",       "kill", CONF_SET_BANKRUPT,       3 },
    };
    const char *a = argv[*i];

    *handled = 0;
    for (size_t k = 0; k < sizeof o / sizeof o[0]; k++) {
        const char *val, *shown;
        int64_t n;
        int rc;

        if (!is_opt(a, o[k].shortn, o[k].longn))
            continue;
        *handled = 1;
        shown = o[k].shortn && strcmp(a, o[k].shortn) == 0 ? o[k].shortn : o[k].longn;
        if (out->set & o[k].bit)
            return fail(err, cap, "%s is given twice", shown);
        if (o[k].kind == 2) {
            if (strcmp(a, o[k].longn) != 0)
                return fail(err, cap, "%s does not take a value", o[k].longn);
            out->set |= o[k].bit;
            if (o[k].bit == CONF_SET_MODE)
                out->cfg.mode = BUDGET_MODE_SPORADIC;
            else
                out->cfg.demote_senders = 1;
            return 0;
        }
        if ((rc = opt_value(argc, argv, i, a, shown, o[k].example, &val, err, cap)))
            return rc;
        switch (o[k].kind) {
        case 0: {
            int64_t *dst = o[k].bit == CONF_SET_WINDOW ? &out->cfg.window_ns
                         : o[k].bit == CONF_SET_BUDGET ? &out->cfg.budget_ns
                                                       : &out->cfg.critical_ns;
            return dur_opt(out, o[k].bit, shown, val, dst, err, cap);
        }
        case 1:
            if (parse_int(val, INT32_MIN, INT32_MAX, &n))
                return bad_value(err, cap, shown, val, "use a whole number, such as 40");
            if (o[k].bit == CONF_SET_BG)
                out->cfg.bg_prio = (int32_t)n;
            else
                out->cfg.critical_prio = (int32_t)n;
            out->set |= o[k].bit;
            return 0;
        default:
            if (strcmp(val, "log") == 0)
                out->cfg.bankrupt = BUDGET_BANKRUPT_LOG;
            else if (strcmp(val, "cancel") == 0)
                out->cfg.bankrupt = BUDGET_BANKRUPT_CANCEL;
            else if (strcmp(val, "kill") == 0)
                out->cfg.bankrupt = BUDGET_BANKRUPT_KILL;
            else
                return bad_value(err, cap, shown, val, "use log, cancel or kill");
            out->set |= o[k].bit;
            return 0;
        }
    }
    return 0;
}

static int is_flag(const char *a)
{
    return a[0] == '-' && a[1] != '\0';
}

static int unknown_option(const char *verb, const char *a, char *err, size_t cap)
{
    return fail(err, cap, "unknown option '%.20s' for '%s'; run 'budget help' for the list", a, verb);
}

/* ----------------------------------------------------------------- verbs --- */

static int parse_create_modify(int argc, char **argv, cli_req_t *out, int is_create, char *err, size_t cap)
{
    const char *verb = is_create ? "create" : "modify";
    int have_name = 0;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        int handled, rc;

        if (!is_flag(a)) {
            if (have_name)
                return fail(err, cap, "unexpected '%.20s'; %s takes one group name", a, verb);
            if ((rc = check_name(a, err, cap)))
                return rc;
            strcpy(out->cfg.name, a);
            have_name = 1;
            continue;
        }
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            out->verb = CLI_HELP;
            return 0;
        }
        if ((rc = cfg_option(argc, argv, &i, out, &handled, err, cap)))
            return rc;
        if (!handled)
            return unknown_option(verb, a, err, cap);
    }
    if (!have_name)
        return fail(err, cap, "%s needs a group name, for example: budget %s hungry -b 2ms", verb, verb);
    if (is_create) {
        if (!(out->set & CONF_SET_BUDGET))
            return fail(err, cap, "create needs -b, the CPU time per window, for example: -b 2ms");
        if (!(out->set & CONF_SET_WINDOW))
            out->cfg.window_ns = CONF_DEFAULT_WINDOW_NS;
        if (!(out->set & CONF_SET_BG))
            out->cfg.bg_prio = CONF_DEFAULT_BG_PRIO;
    } else if (!out->set) {
        return fail(err, cap, "modify needs at least one option to change, for example: -b 3ms");
    }
    return 0;
}

static int parse_delete(int argc, char **argv, cli_req_t *out, char *err, size_t cap)
{
    int have_name = 0, rc;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            out->verb = CLI_HELP;
            return 0;
        }
        if (is_flag(a))
            return unknown_option("delete", a, err, cap);
        if (have_name)
            return fail(err, cap, "unexpected '%.20s'; delete takes one group name", a);
        if ((rc = check_name(a, err, cap)))
            return rc;
        strcpy(out->cfg.name, a);
        have_name = 1;
    }
    if (!have_name)
        return fail(err, cap, "delete needs a group name, for example: budget delete hungry");
    return 0;
}

static int parse_join_leave(int argc, char **argv, cli_req_t *out, int is_join, char *err, size_t cap)
{
    const char *verb = is_join ? "join" : "leave";
    int have_name = 0, rc;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        int64_t pid;

        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            out->verb = CLI_HELP;
            return 0;
        }
        if (is_join && (strcmp(a, "-s") == 0 || strcmp(a, "--server") == 0)) {
            out->kind = BUDGET_MEMBER_SERVER;
            continue;
        }
        if (is_flag(a))
            return unknown_option(verb, a, err, cap);
        if (!have_name) {
            if ((rc = check_name(a, err, cap)))
                return rc;
            strcpy(out->cfg.name, a);
            have_name = 1;
            continue;
        }
        if (parse_int(a, 1, INT32_MAX, &pid))
            return fail(err, cap, "'%.20s' is not a process id; use a positive whole number", a);
        if (out->npids == BUDGET_MAX_MEMBERS)
            return fail(err, cap, "too many pids; %s takes at most %d at a time", verb, BUDGET_MAX_MEMBERS);
        out->pids[out->npids++] = (int32_t)pid;
    }
    if (!have_name)
        return fail(err, cap, "%s needs a group name, for example: budget %s hungry 4021", verb, verb);
    if (out->npids == 0)
        return fail(err, cap, "%s needs at least one process id, for example: budget %s %s 4021",
                    verb, verb, out->cfg.name);
    return 0;
}

static int parse_run(int argc, char **argv, cli_req_t *out, char *err, size_t cap)
{
    int have_group = 0, start = -1, rc;

    for (int i = 2; i < argc && start < 0; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--") == 0) {
            start = i + 1;
        } else if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            out->verb = CLI_HELP;
            return 0;
        } else if (strcmp(a, "-s") == 0 || strcmp(a, "--server") == 0) {
            out->kind = BUDGET_MEMBER_SERVER;
        } else if (is_opt(a, "-g", "--group")) {
            const char *val;
            if (have_group)
                return fail(err, cap, "-g is given twice");
            if ((rc = opt_value(argc, argv, &i, a, "-g", "hungry", &val, err, cap)))
                return rc;
            if ((rc = check_name(val, err, cap)))
                return rc;
            strcpy(out->cfg.name, val);
            have_group = 1;
        } else if (is_flag(a)) {
            return unknown_option("run", a, err, cap);
        } else {
            return fail(err, cap, "unexpected '%.20s'; put the program after --, for example: "
                                  "budget run -g hungry -- ./hog attack.hog", a);
        }
    }
    if (!have_group)
        return fail(err, cap, "run needs -g NAME, the group the program will join");
    if (start < 0)
        return fail(err, cap, "run needs -- before the program, for example: "
                              "budget run -g %s -- ./hog attack.hog", out->cfg.name);
    if (start >= argc)
        return fail(err, cap, "run needs a program after --, for example: "
                              "budget run -g %s -- ./hog attack.hog", out->cfg.name);
    out->run_argc = argc - start;
    out->run_argv = argv + start;
    return 0;
}

static int parse_show(int argc, char **argv, cli_req_t *out, char *err, size_t cap)
{
    int have_name = 0, rc;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            out->verb = CLI_HELP;
            return 0;
        }
        if (strcmp(a, "-l") == 0 || strcmp(a, "--long") == 0) {
            out->long_fmt = 1;
            continue;
        }
        if (is_flag(a))
            return unknown_option("show", a, err, cap);
        if (have_name)
            return fail(err, cap, "unexpected '%.20s'; show takes at most one group name", a);
        if ((rc = check_name(a, err, cap)))
            return rc;
        strcpy(out->cfg.name, a);
        have_name = 1;
    }
    return 0;
}

static int parse_suggest(int argc, char **argv, cli_req_t *out, char *err, size_t cap)
{
    int have_pid = 0, have_secs = 0, have_win = 0, rc;

    out->seconds = 10;
    out->window_ns = CONF_DEFAULT_WINDOW_NS;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i], *val;
        int64_t n;

        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            out->verb = CLI_HELP;
            return 0;
        }
        if (is_opt(a, NULL, "--seconds")) {
            if (have_secs)
                return fail(err, cap, "--seconds is given twice");
            if ((rc = opt_value(argc, argv, &i, a, "--seconds", "10", &val, err, cap)))
                return rc;
            if (parse_int(val, 1, 3600, &n))
                return bad_value(err, cap, "--seconds", val, "use a whole number of seconds from 1 to 3600");
            out->seconds = n;
            have_secs = 1;
        } else if (is_opt(a, "-w", "--window")) {
            if (have_win)
                return fail(err, cap, "-w is given twice");
            if ((rc = opt_value(argc, argv, &i, a, "-w", "10ms", &val, err, cap)))
                return rc;
            if (parse_dur(val, 0, 0, &out->window_ns))
                return bad_value(err, cap, "-w", val, "use a whole number with us, ms or s, such as 100ms");
            if (out->window_ns < BUDGET_WINDOW_MIN_NS || out->window_ns > BUDGET_WINDOW_MAX_NS)
                return bad_value(err, cap, "-w", val, "a window must be from 2ms to 1s");
            have_win = 1;
        } else if (is_flag(a)) {
            return unknown_option("suggest", a, err, cap);
        } else {
            if (have_pid)
                return fail(err, cap, "unexpected '%.20s'; suggest takes one process id", a);
            if (parse_int(a, 1, INT32_MAX, &n))
                return fail(err, cap, "'%.20s' is not a process id; use a positive whole number", a);
            out->pids[0] = (int32_t)n;
            out->npids = 1;
            have_pid = 1;
        }
    }
    if (!have_pid)
        return fail(err, cap, "suggest needs a process id, for example: budget suggest 4021 --seconds 10");
    return 0;
}

static int parse_bound(int argc, char **argv, cli_req_t *out, char *err, size_t cap)
{
    int have_loop = 0, have_tick = 0, have_rcap = 0, rc;

    out->sys.tick_ns = 1000000;       /* the QNX default tick, 1 ms */
    out->sys.reaction_ns = 500000;    /* the design's pre-registered reaction cap, 0.5 ms */
    out->sys.rescan_ns = 0;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i], *val;

        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            out->verb = CLI_HELP;
            return 0;
        }
        if (is_opt(a, NULL, "--loop")) {
            char part[3][32];
            const char *c1, *c2, *start[3];
            size_t len[3];
            if (have_loop)
                return fail(err, cap, "--loop is given twice");
            if ((rc = opt_value(argc, argv, &i, a, "--loop", "10ms,1ms,0.2ms", &val, err, cap)))
                return rc;
            c1 = strchr(val, ',');
            c2 = c1 ? strchr(c1 + 1, ',') : NULL;
            if (!c2 || strchr(c2 + 1, ','))
                return fail(err, cap, "--loop needs three durations, PERIOD,WORK,JITTER, "
                                      "for example --loop 10ms,1ms,0.2ms");
            start[0] = val;     len[0] = (size_t)(c1 - val);
            start[1] = c1 + 1;  len[1] = (size_t)(c2 - c1 - 1);
            start[2] = c2 + 1;  len[2] = strlen(c2 + 1);
            for (int k = 0; k < 3; k++) {
                if (len[k] == 0 || len[k] >= sizeof part[0])
                    return fail(err, cap, "--loop needs three durations, PERIOD,WORK,JITTER, "
                                          "for example --loop 10ms,1ms,0.2ms");
                memcpy(part[k], start[k], len[k]);
                part[k][len[k]] = '\0';
            }
            if (parse_dur(part[0], 1, 0, &out->loop.period_ns))
                return bad_value(err, cap, "--loop period", part[0], "use a duration such as 10ms");
            if (parse_dur(part[1], 1, 0, &out->loop.work_ns))
                return bad_value(err, cap, "--loop work", part[1], "use a duration such as 1ms");
            if (parse_dur(part[2], 1, 1, &out->loop.jitter_ns))
                return bad_value(err, cap, "--loop jitter", part[2], "use a duration such as 0.2ms");
            have_loop = 1;
        } else if (is_opt(a, NULL, "--tick")) {
            if (have_tick)
                return fail(err, cap, "--tick is given twice");
            if ((rc = opt_value(argc, argv, &i, a, "--tick", "1ms", &val, err, cap)))
                return rc;
            if (parse_dur(val, 1, 0, &out->sys.tick_ns))
                return bad_value(err, cap, "--tick", val, "use a duration such as 1ms");
            have_tick = 1;
        } else if (is_opt(a, NULL, "--rcap")) {
            if (have_rcap)
                return fail(err, cap, "--rcap is given twice");
            if ((rc = opt_value(argc, argv, &i, a, "--rcap", "500us", &val, err, cap)))
                return rc;
            if (parse_dur(val, 1, 0, &out->sys.reaction_ns))
                return bad_value(err, cap, "--rcap", val, "use a duration such as 500us");
            have_rcap = 1;
        } else if (is_flag(a)) {
            return unknown_option("bound", a, err, cap);
        } else {
            return fail(err, cap, "unexpected '%.20s'; bound takes only options", a);
        }
    }
    if (!have_loop)
        return fail(err, cap, "bound needs --loop PERIOD,WORK,JITTER, for example --loop 10ms,1ms,0.2ms");
    return 0;
}

int cli_parse(int argc, char **argv, cli_req_t *out, char *err, size_t errcap)
{
    const char *v;

    memset(out, 0, sizeof *out);
    if (err && errcap > 0)
        err[0] = '\0';
    if (argc < 2 || !argv[1]) {
        out->verb = CLI_HELP;
        return 0;
    }
    v = argv[1];

    if (strcmp(v, "help") == 0 || strcmp(v, "-h") == 0 || strcmp(v, "--help") == 0) {
        out->verb = CLI_HELP;
        return 0;
    }
    if (strcmp(v, "create") == 0) {
        out->verb = CLI_CREATE;
        return parse_create_modify(argc, argv, out, 1, err, errcap);
    }
    if (strcmp(v, "modify") == 0) {
        out->verb = CLI_MODIFY;
        return parse_create_modify(argc, argv, out, 0, err, errcap);
    }
    if (strcmp(v, "delete") == 0) {
        out->verb = CLI_DELETE;
        return parse_delete(argc, argv, out, err, errcap);
    }
    if (strcmp(v, "join") == 0) {
        out->verb = CLI_JOIN;
        return parse_join_leave(argc, argv, out, 1, err, errcap);
    }
    if (strcmp(v, "leave") == 0) {
        out->verb = CLI_LEAVE;
        return parse_join_leave(argc, argv, out, 0, err, errcap);
    }
    if (strcmp(v, "run") == 0) {
        out->verb = CLI_RUN;
        return parse_run(argc, argv, out, err, errcap);
    }
    if (strcmp(v, "show") == 0) {
        out->verb = CLI_SHOW;
        return parse_show(argc, argv, out, err, errcap);
    }
    if (strcmp(v, "suggest") == 0) {
        out->verb = CLI_SUGGEST;
        return parse_suggest(argc, argv, out, err, errcap);
    }
    if (strcmp(v, "bound") == 0) {
        out->verb = CLI_BOUND;
        return parse_bound(argc, argv, out, err, errcap);
    }
    if (strcmp(v, "lock") == 0) {
        out->verb = CLI_LOCK;
        if (argc > 2) {
            if (strcmp(argv[2], "-h") == 0 || strcmp(argv[2], "--help") == 0) {
                out->verb = CLI_HELP;
                return 0;
            }
            return fail(err, errcap, "lock takes no arguments, found '%.20s'", argv[2]);
        }
        return 0;
    }
    return fail(err, errcap, "unknown command '%.20s'; run 'budget help' for the list", v);
}

const char *cli_usage(void)
{
    return
        "usage: budget COMMAND [OPTIONS]\n"
        "\n"
        "  create NAME -w DUR -b DUR [-c DUR -p INT] [--bg INT] [--sporadic]\n"
        "              [--demote-senders] [--bankrupt log|cancel|kill]\n"
        "                          make a group (-w window, -b CPU per window,\n"
        "                          -c extra critical CPU for threads at priority -p or above,\n"
        "                          --bg priority while over budget, default 5)\n"
        "  modify NAME OPTION...   change a group; takes any create option, at least one\n"
        "  delete NAME             restore the members, then remove the group\n"
        "  join   NAME [-s] PID... add processes (-s: they are servers)\n"
        "  leave  NAME PID...      restore these processes and remove them\n"
        "  run    -g NAME [-s] -- PROGRAM [ARGS...]\n"
        "                          start a program already inside the group\n"
        "  show   [-l] [NAME]      a table of groups, or every key with -l\n"
        "  suggest PID [--seconds INT] [-w DUR]\n"
        "                          watch a process (default 10 s, window 100ms) and\n"
        "                          suggest a budget\n"
        "  bound  --loop PERIOD,WORK,JITTER [--tick DUR] [--rcap DUR]\n"
        "                          worst-case delay the groups can cause a periodic loop\n"
        "  lock                    freeze the configuration until budgetd restarts\n"
        "  help                    this text\n"
        "\n"
        "DUR is a whole number with a unit: 500us, 10ms or 1s. For `bound`, decimals\n"
        "such as 0.2ms also work.\n";
}

/* ---------------------------------------------------------------- suggest --- */

static int cmp_i64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

int cli_suggest(const int64_t *used_ns, int n, int64_t *budget_ns)
{
    int64_t *sorted, p99, want;
    int64_t unit = 100000;       /* 100 us: finer than any budget the daemon can enforce */

    if (n < 1 || !used_ns || !budget_ns)
        return EINVAL;
    for (int i = 0; i < n; i++)
        if (used_ns[i] < 0)
            return EINVAL;
    sorted = malloc((size_t)n * sizeof *sorted);
    if (!sorted)
        return ENOMEM;
    memcpy(sorted, used_ns, (size_t)n * sizeof *sorted);
    qsort(sorted, (size_t)n, sizeof *sorted, cmp_i64);
    /* Nearest rank: the ceil(0.99 n)-th smallest value. */
    p99 = sorted[(99 * (int64_t)n + 99) / 100 - 1];
    free(sorted);

    if (p99 > INT64_MAX / 8)
        return EINVAL;
    want = (p99 * 6 + 4) / 5;                        /* p99 + 20%, rounded up */
    want = (want + unit - 1) / unit * unit;          /* whole 100 us, rounded up */
    if (want < unit)
        want = unit;
    *budget_ns = want;
    return 0;
}
