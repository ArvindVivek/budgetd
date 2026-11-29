/*
 * conf.c - the config-file and ctl text-command parser (design 7.3).
 *
 * Plain C11, no allocation, no platform calls. Every error carries the
 * 1-based column of the first bad character. For a missing word the column is
 * the one just after the last word that was read, which is where the missing
 * word belongs.
 */
#include "conf.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *s;
    size_t      len;
    int         col;     /* 1-based column of s[0] */
} word_t;

typedef struct {
    const char *base;    /* start of the line, for columns */
    const char *p;
    const char *end;     /* first byte past the line (NUL or '\n') */
    int         after;   /* column just past the last word read */
} lex_t;

#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static int fail(conf_err_t *err, int col, const char *fmt, ...)
{
    if (err) {
        va_list ap;
        err->line = 0;
        err->col = col;
        va_start(ap, fmt);
        vsnprintf(err->msg, sizeof err->msg, fmt, ap);
        va_end(ap);
    }
    return EINVAL;
}

/* A short, printable copy of a word for error messages. */
static const char *show(char out[20], const char *s, size_t len)
{
    size_t n = len < 16 ? len : 16, i;
    for (i = 0; i < n; i++)
        out[i] = (s[i] >= 0x20 && s[i] < 0x7f) ? s[i] : '?';
    if (len > 16) {
        out[n++] = '.';
        out[n++] = '.';
        out[n++] = '.';
    }
    out[n] = '\0';
    return out;
}

static int is_digit(char c) { return c >= '0' && c <= '9'; }

/* '#' ends a word as well as starting a comment, so "budget=2ms#fast" works. */
static int next_word(lex_t *lx, word_t *w)
{
    while (lx->p < lx->end && (*lx->p == ' ' || *lx->p == '\t' || *lx->p == '\r'))
        lx->p++;
    if (lx->p >= lx->end || *lx->p == '#')
        return 0;
    w->s = lx->p;
    w->col = (int)(lx->p - lx->base) + 1;
    while (lx->p < lx->end && *lx->p != ' ' && *lx->p != '\t' && *lx->p != '\r' && *lx->p != '#')
        lx->p++;
    w->len = (size_t)(lx->p - w->s);
    lx->after = w->col + (int)w->len;
    return 1;
}

static int word_is(const word_t *w, const char *lit)
{
    return strlen(lit) == w->len && memcmp(w->s, lit, w->len) == 0;
}

/* ------------------------------------------------------------ numbers --- */

/* "10ms" -> ns. On failure *bad is the offset of the first bad character and
 * *why a short reason. */
static int dur_parse(const char *s, size_t len, int64_t *ns, size_t *bad, const char **why)
{
    size_t i = 0, d0;
    int neg = 0, overflow = 0;
    int64_t v = 0, mult;

    if (len > 0 && s[0] == '-') {
        neg = 1;
        i = 1;
    }
    d0 = i;
    while (i < len && is_digit(s[i])) {
        if (v > (INT64_MAX - 9) / 10)
            overflow = 1;
        else
            v = v * 10 + (s[i] - '0');
        i++;
    }
    if (i == d0) {
        *bad = d0;
        *why = "it needs a number before the unit";
        return EINVAL;
    }
    if (i < len && s[i] == '.') {
        *bad = i;
        *why = "no fractions; write 2500us, not 2.5ms";
        return EINVAL;
    }
    if (i == len) {
        *bad = i;
        *why = "it needs a unit: us, ms or s";
        return EINVAL;
    }
    if (len - i == 2 && s[i] == 'u' && s[i + 1] == 's')
        mult = 1000;
    else if (len - i == 2 && s[i] == 'm' && s[i + 1] == 's')
        mult = 1000000;
    else if (len - i == 1 && s[i] == 's')
        mult = 1000000000;
    else {
        *bad = i;
        *why = "the unit must be us, ms or s";
        return EINVAL;
    }
    if (neg) {
        *bad = 0;
        *why = "it cannot be negative";
        return EINVAL;
    }
    if (!overflow && v == 0) {
        *bad = d0;
        *why = "it must be above zero";
        return EINVAL;
    }
    if (overflow || v > INT64_MAX / mult) {
        *bad = d0;
        *why = "it is too large";
        return EINVAL;
    }
    *ns = v * mult;
    return 0;
}

/* Decimal integer with an optional leading '-'. */
static int int_parse(const char *s, size_t len, int32_t *out, size_t *bad, const char **why)
{
    size_t i = 0, d0;
    int neg = 0;
    int64_t v = 0;

    if (len > 0 && s[0] == '-') {
        neg = 1;
        i = 1;
    }
    d0 = i;
    for (; i < len; i++) {
        if (!is_digit(s[i])) {
            *bad = i;
            *why = "it must be a whole number";
            return EINVAL;
        }
        if (v <= INT32_MAX)
            v = v * 10 + (s[i] - '0');
    }
    if (i == d0) {
        *bad = d0;
        *why = "it must be a whole number";
        return EINVAL;
    }
    if (neg)
        v = -v;
    if (v > INT32_MAX || v < INT32_MIN) {
        *bad = d0;
        *why = "it is too large";
        return EINVAL;
    }
    *out = (int32_t)v;
    return 0;
}

int conf_parse_dur(const char *s, int64_t *ns)
{
    size_t bad;
    const char *why;
    int64_t v;
    if (!s || dur_parse(s, strlen(s), &v, &bad, &why))
        return EINVAL;
    if (ns)
        *ns = v;
    return 0;
}

/* ------------------------------------------------------------- KEY=VALUE --- */

typedef enum { K_DUR, K_INT, K_ENUM, K_FLAG } kkind_t;

static const struct {
    const char *name;
    uint32_t    bit;
    kkind_t     kind;
} keys[] = {
    { "window",         CONF_SET_WINDOW,         K_DUR  },
    { "budget",         CONF_SET_BUDGET,         K_DUR  },
    { "critical",       CONF_SET_CRITICAL,       K_DUR  },
    { "critical_prio",  CONF_SET_CRITICAL_PRIO,  K_INT  },
    { "bg",             CONF_SET_BG,             K_INT  },
    { "mode",           CONF_SET_MODE,           K_ENUM },
    { "bankrupt",       CONF_SET_BANKRUPT,       K_ENUM },
    { "demote_senders", CONF_SET_DEMOTE_SENDERS, K_FLAG },
};

static int set_enum(uint32_t bit, const char *v, size_t vlen, uint32_t *out, const char **want)
{
    static const struct { uint32_t bit; const char *name; uint32_t val; const char *want; } t[] = {
        { CONF_SET_MODE,     "demote",   BUDGET_MODE_DEMOTE,      "demote or sporadic" },
        { CONF_SET_MODE,     "sporadic", BUDGET_MODE_SPORADIC,    "demote or sporadic" },
        { CONF_SET_BANKRUPT, "log",      BUDGET_BANKRUPT_LOG,     "log, cancel or kill" },
        { CONF_SET_BANKRUPT, "cancel",   BUDGET_BANKRUPT_CANCEL,  "log, cancel or kill" },
        { CONF_SET_BANKRUPT, "kill",     BUDGET_BANKRUPT_KILL,    "log, cancel or kill" },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        if (t[i].bit != bit)
            continue;
        *want = t[i].want;
        if (strlen(t[i].name) == vlen && memcmp(t[i].name, v, vlen) == 0) {
            *out = t[i].val;
            return 0;
        }
    }
    return EINVAL;
}

static int parse_kv(const word_t *w, conf_cmd_t *c, conf_err_t *err)
{
    char sh[20];
    const char *eq = memchr(w->s, '=', w->len);
    size_t klen, vlen, bad = 0, k;
    int vcol;
    const char *v, *why = "";

    if (!eq)
        return fail(err, w->col, "expected KEY=VALUE, found '%s'", show(sh, w->s, w->len));
    klen = (size_t)(eq - w->s);
    if (klen == 0)
        return fail(err, w->col, "missing key before '='");
    for (k = 0; k < sizeof keys / sizeof keys[0]; k++)
        if (strlen(keys[k].name) == klen && memcmp(keys[k].name, w->s, klen) == 0)
            break;
    if (k == sizeof keys / sizeof keys[0])
        return fail(err, w->col, "unknown key '%s'", show(sh, w->s, klen));
    if (c->set & keys[k].bit)
        return fail(err, w->col, "key '%s' is given twice", keys[k].name);
    v = eq + 1;
    vlen = w->len - klen - 1;
    vcol = w->col + (int)klen + 1;
    if (vlen == 0)
        return fail(err, vcol, "missing value for '%s'", keys[k].name);

    switch (keys[k].kind) {
    case K_DUR: {
        int64_t ns;
        if (dur_parse(v, vlen, &ns, &bad, &why))
            return fail(err, vcol + (int)bad, "bad %s '%s': %s", keys[k].name, show(sh, v, vlen), why);
        if (keys[k].bit == CONF_SET_WINDOW)
            c->cfg.window_ns = ns;
        else if (keys[k].bit == CONF_SET_BUDGET)
            c->cfg.budget_ns = ns;
        else
            c->cfg.critical_ns = ns;
        break;
    }
    case K_INT: {
        int32_t n;
        if (int_parse(v, vlen, &n, &bad, &why))
            return fail(err, vcol + (int)bad, "bad %s '%s': %s", keys[k].name, show(sh, v, vlen), why);
        if (keys[k].bit == CONF_SET_BG)
            c->cfg.bg_prio = n;
        else
            c->cfg.critical_prio = n;
        break;
    }
    case K_ENUM: {
        uint32_t val = 0;
        const char *want = "";
        if (set_enum(keys[k].bit, v, vlen, &val, &want))
            return fail(err, vcol, "%s must be %s, not '%s'", keys[k].name, want, show(sh, v, vlen));
        if (keys[k].bit == CONF_SET_MODE)
            c->cfg.mode = val;
        else
            c->cfg.bankrupt = val;
        break;
    }
    case K_FLAG:
        if (vlen != 1 || (v[0] != '0' && v[0] != '1'))
            return fail(err, vcol, "%s must be 0 or 1, not '%s'", keys[k].name, show(sh, v, vlen));
        c->cfg.demote_senders = (uint32_t)(v[0] - '0');
        break;
    }
    c->set |= keys[k].bit;
    return 0;
}

/* ------------------------------------------------------------ one line --- */

static int parse_name(lex_t *lx, const char *verb, conf_cmd_t *c, conf_err_t *err)
{
    word_t w;
    char sh[20];
    size_t i;

    if (!next_word(lx, &w))
        return fail(err, lx->after, "%s needs a group name", verb);
    for (i = 0; i < w.len; i++) {
        char ch = w.s[i];
        int ok = is_digit(ch) || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                 ch == '_' || ch == '-';
        if (i == BUDGET_NAME_MAX)
            return fail(err, w.col + (int)i, "group name '%s' is too long (at most %d characters)",
                        show(sh, w.s, w.len), BUDGET_NAME_MAX);
        if (!ok)
            return fail(err, w.col + (int)i,
                        "bad character '%c' in group name '%s' (use letters, digits, '_' or '-')",
                        (ch >= 0x20 && ch < 0x7f) ? ch : '?', show(sh, w.s, w.len));
    }
    memcpy(c->cfg.name, w.s, w.len);
    c->cfg.name[w.len] = '\0';
    return 0;
}

static int parse_pid(const word_t *w, int32_t *pid, conf_err_t *err)
{
    size_t bad;
    const char *why;
    char sh[20];
    if (int_parse(w->s, w->len, pid, &bad, &why))
        return fail(err, w->col + (int)bad, "'%s' is not a process id: %s", show(sh, w->s, w->len), why);
    if (*pid <= 0)
        return fail(err, w->col, "'%s' is not a process id: it must be above zero", show(sh, w->s, w->len));
    return 0;
}

static int parse_line_range(const char *line, const char *end, conf_cmd_t *out, conf_err_t *err)
{
    lex_t lx = { line, line, end, 1 };
    word_t w;
    char sh[20];
    int rc;

    memset(out, 0, sizeof *out);
    if (!next_word(&lx, &w)) {
        out->verb = CONF_NONE;
        return 0;
    }

    if (word_is(&w, "create")) {
        out->verb = CONF_CREATE;
        if ((rc = parse_name(&lx, "create", out, err)))
            return rc;
        out->cfg.window_ns = CONF_DEFAULT_WINDOW_NS;
        out->cfg.bg_prio = CONF_DEFAULT_BG_PRIO;
        while (next_word(&lx, &w))
            if ((rc = parse_kv(&w, out, err)))
                return rc;
        if (!(out->set & CONF_SET_BUDGET))
            return fail(err, lx.after, "create needs budget=, the CPU time per window");
        return 0;
    }
    if (word_is(&w, "modify")) {
        out->verb = CONF_MODIFY;
        if ((rc = parse_name(&lx, "modify", out, err)))
            return rc;
        while (next_word(&lx, &w))
            if ((rc = parse_kv(&w, out, err)))
                return rc;
        if (!out->set)
            return fail(err, lx.after, "modify needs at least one KEY=VALUE, e.g. budget=3ms");
        return 0;
    }
    if (word_is(&w, "delete")) {
        out->verb = CONF_DELETE;
        if ((rc = parse_name(&lx, "delete", out, err)))
            return rc;
        if (next_word(&lx, &w))
            return fail(err, w.col, "unexpected '%s' after the group name", show(sh, w.s, w.len));
        return 0;
    }
    if (word_is(&w, "join") || word_is(&w, "leave")) {
        int is_join = word_is(&w, "join");
        out->verb = is_join ? CONF_JOIN : CONF_LEAVE;
        out->kind = BUDGET_MEMBER_PROCESS;
        if ((rc = parse_name(&lx, is_join ? "join" : "leave", out, err)))
            return rc;
        while (next_word(&lx, &w)) {
            if (word_is(&w, "server")) {
                if (!is_join)
                    return fail(err, w.col, "leave does not take 'server'");
                if (out->npids == 0)
                    return fail(err, w.col, "join needs at least one pid before 'server'");
                out->kind = BUDGET_MEMBER_SERVER;
                if (next_word(&lx, &w))
                    return fail(err, w.col, "nothing may follow 'server', found '%s'",
                                show(sh, w.s, w.len));
                break;
            }
            if (out->npids == BUDGET_MAX_MEMBERS)
                return fail(err, w.col, "too many pids (at most %d per line)", BUDGET_MAX_MEMBERS);
            if ((rc = parse_pid(&w, &out->pids[out->npids], err)))
                return rc;
            out->npids++;
        }
        if (out->npids == 0)
            return fail(err, lx.after, "%s needs at least one pid", is_join ? "join" : "leave");
        return 0;
    }
    if (word_is(&w, "lock")) {
        out->verb = CONF_LOCK;
        if (next_word(&lx, &w))
            return fail(err, w.col, "lock takes no arguments, found '%s'", show(sh, w.s, w.len));
        return 0;
    }
    return fail(err, w.col, "unknown command '%s'; use create, modify, delete, join, leave or lock",
                show(sh, w.s, w.len));
}

int conf_parse_line(const char *line, conf_cmd_t *out, conf_err_t *err)
{
    const char *end = line;
    while (*end && *end != '\n')
        end++;
    return parse_line_range(line, end, out, err);
}

int conf_parse_text(const char *text, int (*cb)(void *arg, const conf_cmd_t *cmd, int line),
                    void *arg, conf_err_t *err)
{
    int lineno = 1;
    const char *p = text;

    while (*p) {
        const char *nl = p;
        conf_cmd_t cmd;
        int rc;
        while (*nl && *nl != '\n')
            nl++;
        rc = parse_line_range(p, nl, &cmd, err);
        if (rc) {
            if (err)
                err->line = lineno;
            return rc;
        }
        if (cmd.verb != CONF_NONE && (rc = cb(arg, &cmd, lineno)))
            return rc;
        if (!*nl)
            break;
        p = nl + 1;
        lineno++;
    }
    return 0;
}

void conf_apply_set(budget_group_cfg_t *dst, const conf_cmd_t *cmd)
{
    if (cmd->set & CONF_SET_WINDOW)
        dst->window_ns = cmd->cfg.window_ns;
    if (cmd->set & CONF_SET_BUDGET)
        dst->budget_ns = cmd->cfg.budget_ns;
    if (cmd->set & CONF_SET_CRITICAL)
        dst->critical_ns = cmd->cfg.critical_ns;
    if (cmd->set & CONF_SET_CRITICAL_PRIO)
        dst->critical_prio = cmd->cfg.critical_prio;
    if (cmd->set & CONF_SET_BG)
        dst->bg_prio = cmd->cfg.bg_prio;
    if (cmd->set & CONF_SET_MODE)
        dst->mode = cmd->cfg.mode;
    if (cmd->set & CONF_SET_BANKRUPT)
        dst->bankrupt = cmd->cfg.bankrupt;
    if (cmd->set & CONF_SET_DEMOTE_SENDERS)
        dst->demote_senders = cmd->cfg.demote_senders;
}
