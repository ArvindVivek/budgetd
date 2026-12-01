/*
 * scenarios.c - the .scn parser, the scenario runner and its pass rules
 * (format and rules in sim.h).
 *
 * The runner measures, it never trusts the core's own numbers for a
 * verdict: misses and delays come from the loop's records, escapes and
 * restores from watching thread priorities, and the bound every delay is
 * held to comes from bound_compute over what core_bound_groups reports.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"
#include "bound.h"

/* How often the bound is sampled while running (it can change when a
 * member falls back to polling); the end of the run is sampled too. */
#define SAMPLE_NS SIM_MS(100)

/* ---- small parsers ---- */

static int unit_ns(const char *u, int64_t *out)
{
    static const struct { const char *name; int64_t ns; } units[] = {
        { "ns", 1 }, { "us", 1000 }, { "ms", 1000000 }, { "s", 1000000000 },
    };
    for (size_t i = 0; i < sizeof units / sizeof units[0]; i++)
        if (strcmp(u, units[i].name) == 0) {
            *out = units[i].ns;
            return 0;
        }
    return EINVAL;
}

/* "0.5ms" -> 500000. A value with no unit takes def_unit (0 = not allowed,
 * except a bare 0). Fractions must come out as whole ns. */
static int parse_dur(const char *v, int64_t def_unit, int64_t *out)
{
    int64_t whole = 0, frac = 0, scale = 1;
    const char *p = v;
    if (*p < '0' || *p > '9')
        return EINVAL;
    while (*p >= '0' && *p <= '9') {
        if (whole > 1000000000000LL)
            return ERANGE;
        whole = whole * 10 + (*p++ - '0');
    }
    if (*p == '.') {
        p++;
        if (*p < '0' || *p > '9')
            return EINVAL;
        while (*p >= '0' && *p <= '9') {
            if (scale >= 1000000000LL)
                return EINVAL;
            frac = frac * 10 + (*p++ - '0');
            scale *= 10;
        }
    }
    int64_t unit = def_unit;
    if (*p) {
        if (unit_ns(p, &unit) != 0)
            return EINVAL;
    } else if (!def_unit) {
        if (whole != 0 || frac != 0)
            return EINVAL;
        unit = 1;
    }
    if (whole > INT64_MAX / unit)
        return ERANGE;
    if ((frac * unit) % scale != 0)
        return EINVAL;
    *out = whole * unit + frac * unit / scale;
    return 0;
}

static int parse_int(const char *v, int64_t *out)
{
    char *end;
    long long x = strtoll(v, &end, 10);
    if (end == v || *end)
        return EINVAL;
    *out = x;
    return 0;
}

static int parse_cpus(const char *v, uint32_t *out)
{
    uint32_t m = 0;
    const char *p = v;
    for (;;) {
        if (*p < '0' || *p > '9')
            return EINVAL;
        int c = 0;
        while (*p >= '0' && *p <= '9')
            c = c * 10 + (*p++ - '0');
        if (c >= SIM_MAX_CPUS)
            return ERANGE;
        m |= 1U << c;
        if (!*p)
            break;
        if (*p++ != ',')
            return EINVAL;
    }
    *out = m;
    return 0;
}

static int copy_name(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n == 0 || n >= cap)
        return EINVAL;
    for (size_t i = 0; i < n; i++) {
        char ch = src[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
              ch == '_' || ch == '-'))
            return EINVAL;
    }
    memcpy(dst, src, n + 1);
    return 0;
}

static char *trim(char *p)
{
    while (*p == ' ' || *p == '\t')
        p++;
    size_t n = strlen(p);
    while (n > 0 && (p[n - 1] == ' ' || p[n - 1] == '\t' || p[n - 1] == '\r'))
        p[--n] = '\0';
    return p;
}

char *sim_read_file(const char *path, size_t max)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char *buf = malloc(max + 1);
    size_t n = buf ? fread(buf, 1, max + 1, f) : 0;
    int bad = !buf || ferror(f) || n > max;
    fclose(f);
    if (bad) {
        free(buf);
        return NULL;
    }
    buf[n] = '\0';
    return buf;
}

/* ---- .scn files ---- */

void sim_scn_free(sim_scn_t *scn)
{
    free(scn->text);
    free(scn->lines);
    free(scn->line_arm);
    free(scn->line_no);
    memset(scn, 0, sizeof *scn);
}

int sim_scn_parse(const char *text, const char *path, sim_scn_t *out, char *err, size_t errcap)
{
    memset(out, 0, sizeof *out);
    snprintf(out->path, sizeof out->path, "%s", path ? path : "-");
    size_t len = strlen(text);
    int cap = 1;
    for (size_t i = 0; i < len; i++)
        if (text[i] == '\n')
            cap++;
    out->text = malloc(len + 1);
    out->lines = calloc((size_t)cap, sizeof *out->lines);
    out->line_arm = calloc((size_t)cap, sizeof *out->line_arm);
    out->line_no = calloc((size_t)cap, sizeof *out->line_no);
    if (!out->text || !out->lines || !out->line_arm || !out->line_no) {
        sim_scn_free(out);
        snprintf(err, errcap, "%s: out of memory", out->path);
        return ENOMEM;
    }
    memcpy(out->text, text, len + 1);
    int arm = -1, no = 0;
    char *p = out->text;
    while (p) {
        char *nl = strchr(p, '\n');
        if (nl)
            *nl = '\0';
        no++;
        char *ln = trim(p);
        p = nl ? nl + 1 : NULL;
        if (!*ln || *ln == '#')
            continue;
        char *eq = strchr(ln, '=');
        if (!eq || eq == ln) {
            snprintf(err, errcap, "%s:%d: expected `key = value`", out->path, no);
            sim_scn_free(out);
            return EINVAL;
        }
        *eq = '\0';
        char *key = trim(ln), *val = trim(eq + 1);
        if (strcmp(key, "arm") == 0) {
            if (out->narms >= SIM_MAX_ARMS ||
                copy_name(out->arms[out->narms], sizeof out->arms[0], val) != 0) {
                snprintf(err, errcap, "%s:%d: bad or too many arms", out->path, no);
                sim_scn_free(out);
                return EINVAL;
            }
            arm = out->narms++;
            continue;
        }
        /* key and value stay NUL-separated in place: "key\0value" */
        memmove(ln, key, strlen(key) + 1);
        char *dst = ln + strlen(ln) + 1;
        memmove(dst, val, strlen(val) + 1);
        out->lines[out->nlines] = ln;
        out->line_arm[out->nlines] = arm;
        out->line_no[out->nlines] = no;
        out->nlines++;
    }
    return 0;
}

int sim_scn_load(const char *path, sim_scn_t *out, char *err, size_t errcap)
{
    char *text = sim_read_file(path, 1 << 20);
    if (!text) {
        memset(out, 0, sizeof *out);
        snprintf(err, errcap, "%s: cannot read", path);
        return EIO;
    }
    int rc = sim_scn_parse(text, path, out, err, errcap);
    free(text);
    return rc;
}

int sim_scn_narms(const sim_scn_t *scn)
{
    return scn->narms > 0 ? scn->narms : 1;
}

static void cfg_defaults(sim_cfg_t *c)
{
    memset(c, 0, sizeof *c);
    snprintf(c->name, sizeof c->name, "sim");
    c->run_ns = SIM_S(10);
    c->tick_ns = SIM_MS(1);
    c->reaction_cap_ns = SIM_US(500);
    c->pulse_cost_ns = SIM_US(30);   /* measured on QNX 8.0: 36 us for 2 threads, 57 us for 10, 804 us (median) for 252 */
    c->call_cost_ns = SIM_US(3);
    c->seed = 1;
    c->ncpus = 2;
    c->budgetd = 1;
    c->loop = 1;
    c->inherit_follow = 2;
    c->replicate = 1;
    c->bd_prio = 60;
    c->bd_mask = 1U << 0;
    c->loop_prio = 20;
    c->loop_mask = 1U << 1;
    c->loop_period_ns = SIM_MS(10);
    c->loop_work_ns = SIM_MS(1);
    c->loop_first_ns = -1;
    c->crash_at_ns = -1;
    c->ex_misses = c->ex_loop_misses = c->ex_miss_min_ppm = c->ex_breach_events = -1;
    c->ex_escape = c->ex_child_join = c->ex_restore = c->ex_poll = c->ex_leak = -1;
}

void sim_cfg_free(sim_cfg_t *cfg)
{
    for (int i = 0; i < cfg->nhogs; i++) {
        free(cfg->hogs[i].text);
        cfg->hogs[i].text = NULL;
    }
    cfg->nhogs = 0;
}

/* Split "NAME k=v k=v ..." records. Returns the next word, NUL-terminated,
 * advancing *p; NULL at the end. */
static char *word(char **p)
{
    char *s = *p;
    while (*s == ' ' || *s == '\t')
        s++;
    if (!*s)
        return NULL;
    char *e = s;
    while (*e && *e != ' ' && *e != '\t')
        e++;
    if (*e)
        *e++ = '\0';
    *p = e;
    return s;
}

static int rec_group(sim_cfg_t *c, char *v, const char **why)
{
    if (c->ngroups >= SIM_MAX_GROUPS)
        return (*why = "too many groups"), EINVAL;
    sim_group_spec_t *g = &c->groups[c->ngroups];
    memset(g, 0, sizeof *g);
    char *w = word(&v);
    if (!w || copy_name(g->name, sizeof g->name, w) != 0)
        return (*why = "bad group name"), EINVAL;
    memcpy(g->cfg.name, g->name, sizeof g->cfg.name);
    g->cfg.mode = BUDGET_MODE_DEMOTE;
    g->cfg.bankrupt = BUDGET_BANKRUPT_LOG;
    while ((w = word(&v))) {
        char *eq = strchr(w, '=');
        if (!eq)
            return (*why = "group field without '='"), EINVAL;
        *eq = '\0';
        const char *k = w, *x = eq + 1;
        int64_t n;
        int rc = 0;
        if (!strcmp(k, "window")) rc = parse_dur(x, 0, &g->cfg.window_ns);
        else if (!strcmp(k, "budget")) rc = parse_dur(x, 0, &g->cfg.budget_ns);
        else if (!strcmp(k, "critical")) rc = parse_dur(x, 0, &g->cfg.critical_ns);
        else if (!strcmp(k, "critical_prio")) { rc = parse_int(x, &n); g->cfg.critical_prio = (int32_t)n; }
        else if (!strcmp(k, "bg")) { rc = parse_int(x, &n); g->cfg.bg_prio = (int32_t)n; }
        else if (!strcmp(k, "demote_senders")) { rc = parse_int(x, &n); g->cfg.demote_senders = n != 0; }
        else if (!strcmp(k, "after")) rc = parse_dur(x, 0, &g->after_ns);
        else if (!strcmp(k, "mode")) {
            if (!strcmp(x, "demote")) g->cfg.mode = BUDGET_MODE_DEMOTE;
            else rc = EINVAL;
        } else if (!strcmp(k, "bankrupt")) {
            if (!strcmp(x, "log")) g->cfg.bankrupt = BUDGET_BANKRUPT_LOG;
            else if (!strcmp(x, "cancel")) g->cfg.bankrupt = BUDGET_BANKRUPT_CANCEL;
            else if (!strcmp(x, "kill")) g->cfg.bankrupt = BUDGET_BANKRUPT_KILL;
            else rc = EINVAL;
        } else
            return (*why = "unknown group field"), EINVAL;
        if (rc)
            return (*why = "bad group value"), EINVAL;
    }
    c->ngroups++;
    return 0;
}

static int rec_server(sim_cfg_t *c, char *v, const char **why)
{
    if (c->nservers >= SIM_MAX_SERVERS)
        return (*why = "too many servers"), EINVAL;
    sim_server_spec_t *sv = &c->servers[c->nservers];
    memset(sv, 0, sizeof *sv);
    char *w = word(&v);
    if (!w || copy_name(sv->name, sizeof sv->name, w) != 0)
        return (*why = "bad server name"), EINVAL;
    sv->prio = 10;
    sv->runmask = 1U << 1;
    sv->join[0] = '-';
    while ((w = word(&v))) {
        char *eq = strchr(w, '=');
        if (!eq)
            return (*why = "server field without '='"), EINVAL;
        *eq = '\0';
        int64_t n;
        int rc = 0;
        if (!strcmp(w, "prio")) { rc = parse_int(eq + 1, &n); sv->prio = (int32_t)n; }
        else if (!strcmp(w, "cpus")) rc = parse_cpus(eq + 1, &sv->runmask);
        else if (!strcmp(w, "fixed")) { rc = parse_int(eq + 1, &n); sv->fixed = n != 0; }
        else if (!strcmp(w, "join")) rc = strcmp(eq + 1, "-") ? copy_name(sv->join, sizeof sv->join, eq + 1) : 0;
        else
            return (*why = "unknown server field"), EINVAL;
        if (rc)
            return (*why = "bad server value"), EINVAL;
    }
    c->nservers++;
    return 0;
}

static int rec_hog(sim_cfg_t *c, char *v, const char **why)
{
    if (c->nhogs >= SIM_MAX_HOGS)
        return (*why = "too many hogs"), EINVAL;
    sim_hog_spec_t *h = &c->hogs[c->nhogs];
    memset(h, 0, sizeof *h);
    char *w = word(&v);
    if (!w || copy_name(h->name, sizeof h->name, w) != 0)
        return (*why = "bad hog name"), EINVAL;
    h->prio = 30;
    h->runmask = 1U << 1;
    h->join[0] = '-';
    for (;;) {
        while (*v == ' ' || *v == '\t')
            v++;
        if (!*v)
            break;
        if (!strncmp(v, "prog=", 5)) {
            free(h->text);
            h->text = strdup(v + 5);
            snprintf(h->source, sizeof h->source, "inline");
            break;
        }
        w = word(&v);
        char *eq = strchr(w, '=');
        if (!eq) {
            free(h->text);
            return (*why = "hog field without '='"), EINVAL;
        }
        *eq = '\0';
        const char *x = eq + 1;
        int64_t n;
        int rc = 0;
        if (!strcmp(w, "prio")) { rc = parse_int(x, &n); h->prio = (int32_t)n; }
        else if (!strcmp(w, "cpus")) rc = parse_cpus(x, &h->runmask);
        else if (!strcmp(w, "join")) rc = strcmp(x, "-") ? copy_name(h->join, sizeof h->join, x) : 0;
        else if (!strcmp(w, "start")) rc = parse_dur(x, 0, &h->start_ns);
        else if (!strcmp(w, "jitter")) rc = parse_dur(x, 0, &h->jitter_ns);
        else if (!strcmp(w, "own_timer")) { rc = parse_int(x, &n); h->own_timer = n != 0; }
        else if (!strcmp(w, "file")) {
            free(h->text);
            h->text = sim_read_file(x, HOG_MAX_TEXT);
            snprintf(h->source, sizeof h->source, "%s", x);
            if (!h->text)
                return (*why = "cannot read the hog file"), EINVAL;
        } else
            rc = -1;
        if (rc) {
            free(h->text);
            return (*why = rc < 0 ? "unknown hog field" : "bad hog value"), EINVAL;
        }
    }
    if (!h->text || !h->text[0]) {
        free(h->text);
        return (*why = "hog needs file= or prog="), EINVAL;
    }
    c->nhogs++;
    return 0;
}

static int rule_word(const char *x, const char *want, int *out)
{
    if (strcmp(x, want) != 0)
        return EINVAL;
    *out = 1;
    return 0;
}

/* One `key = value` line into cfg. */
static int apply(sim_cfg_t *c, const char *k, char *v, const char **why)
{
    int64_t n = 0;
    int rc = 0;
    *why = "bad value";
    if (!strcmp(k, "group")) return rec_group(c, v, why);
    if (!strcmp(k, "server")) return rec_server(c, v, why);
    if (!strcmp(k, "hog")) return rec_hog(c, v, why);
    if (!strcmp(k, "name")) {
        rc = copy_name(c->name, sizeof c->name, v);
    } else if (!strcmp(k, "seconds")) {
        rc = parse_dur(v, SIM_S(1), &c->run_ns);
    } else if (!strcmp(k, "seed")) {
        rc = parse_int(v, &n);
        c->seed = (uint32_t)n;
    } else if (!strcmp(k, "cpus")) {
        rc = parse_int(v, &n);
        if (!rc && (n < 1 || n > SIM_MAX_CPUS))
            rc = ERANGE;
        c->ncpus = (int)n;
    } else if (!strcmp(k, "tick")) rc = parse_dur(v, 0, &c->tick_ns);
    else if (!strcmp(k, "reaction_cap")) rc = parse_dur(v, 0, &c->reaction_cap_ns);
    else if (!strcmp(k, "mode")) {
        if (!strcmp(v, "timer")) c->kernel_timer = 1;
        else if (!strcmp(v, "poll")) c->kernel_timer = 0;
        else rc = EINVAL;
    }
    else if (!strcmp(k, "pulse_cost")) rc = parse_dur(v, 0, &c->pulse_cost_ns);
    else if (!strcmp(k, "call_cost")) rc = parse_dur(v, 0, &c->call_cost_ns);
    else if (!strcmp(k, "budgetd")) { rc = parse_int(v, &n); c->budgetd = n != 0; }
    else if (!strcmp(k, "budgetd_prio")) { rc = parse_int(v, &n); c->bd_prio = (int32_t)n; }
    else if (!strcmp(k, "budgetd_cpus")) rc = parse_cpus(v, &c->bd_mask);
    else if (!strcmp(k, "loop")) { rc = parse_int(v, &n); c->loop = n != 0; }
    else if (!strcmp(k, "loop_prio")) { rc = parse_int(v, &n); c->loop_prio = (int32_t)n; }
    else if (!strcmp(k, "loop_cpus")) rc = parse_cpus(v, &c->loop_mask);
    else if (!strcmp(k, "loop_period")) rc = parse_dur(v, 0, &c->loop_period_ns);
    else if (!strcmp(k, "loop_work")) rc = parse_dur(v, 0, &c->loop_work_ns);
    else if (!strcmp(k, "loop_first")) rc = parse_dur(v, 0, &c->loop_first_ns);
    else if (!strcmp(k, "inherit_follow")) { rc = parse_int(v, &n); c->inherit_follow = n < 0 ? 0 : n > 2 ? 2 : (int)n; }
    else if (!strcmp(k, "phase")) {
        if (!strcmp(v, "random")) c->phase_random = 1;
        else if (!strcmp(v, "0")) c->phase_random = 0;
        else rc = EINVAL;
    } else if (!strcmp(k, "replicate")) {
        rc = parse_int(v, &n);
        if (!rc && (n < 1 || n > SIM_MAX_GROUPS))
            rc = ERANGE;
        c->replicate = (int)n;
    } else if (!strcmp(k, "crash_at")) rc = parse_dur(v, 0, &c->crash_at_ns);
    else if (!strcmp(k, "crash_after")) { rc = parse_int(v, &n); c->crash_after = (int32_t)n; }
    else if (!strcmp(k, "restart_after")) rc = parse_dur(v, 0, &c->restart_after_ns);
    else if (!strcmp(k, "attacks")) {
        if (strlen(v) >= sizeof c->attacks) rc = EINVAL;
        else memcpy(c->attacks, v, strlen(v) + 1);
    } else if (!strcmp(k, "setup")) {
        if (strcmp(v, "auto") && strcmp(v, "s2") && strcmp(v, "s11c")) rc = EINVAL;
        else memcpy(c->setup, v, strlen(v) + 1);
    } else if (!strcmp(k, "expect_misses")) rc = parse_int(v, &c->ex_misses);
    else if (!strcmp(k, "expect_loop_misses")) rc = parse_int(v, &c->ex_loop_misses);
    else if (!strcmp(k, "expect_miss_min_ppm")) rc = parse_int(v, &c->ex_miss_min_ppm);
    else if (!strcmp(k, "expect_breach_events")) rc = parse_int(v, &c->ex_breach_events);
    else if (!strcmp(k, "expect_delay")) {
        if (!strcmp(v, "B")) c->ex_delay = 1;
        else if (!strcmp(v, "B+E")) c->ex_delay = 2;
        else rc = EINVAL;
    } else if (!strcmp(k, "expect_leak")) rc = rule_word(v, "L", &c->ex_leak);
    else if (!strcmp(k, "expect_escape")) rc = rule_word(v, "E", &c->ex_escape);
    else if (!strcmp(k, "expect_child_join")) rc = rule_word(v, "W", &c->ex_child_join);
    else if (!strcmp(k, "expect_restore")) rc = rule_word(v, "W", &c->ex_restore);
    else if (!strcmp(k, "expect_poll")) rc = rule_word(v, "1", &c->ex_poll);
    else if (!strcmp(k, "expect_inherit_seen")) rc = copy_name(c->ex_inherit, sizeof c->ex_inherit, v);
    else {
        *why = "unknown key";
        return EINVAL;
    }
    return rc ? EINVAL : 0;
}

static void base_name(const char *path, char *out, size_t cap)
{
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    snprintf(out, cap, "%s", b);
    char *dot = strrchr(out, '.');
    if (dot && dot != out)
        *dot = '\0';
}

int sim_scn_config(const sim_scn_t *scn, int arm, sim_cfg_t *cfg, char *err, size_t errcap)
{
    cfg_defaults(cfg);
    base_name(scn->path, cfg->name, sizeof cfg->name);
    if (arm < 0 || arm >= sim_scn_narms(scn)) {
        snprintf(err, errcap, "%s: no arm %d", scn->path, arm);
        return EINVAL;
    }
    char buf[1024];
    for (int i = 0; i < scn->nlines; i++) {
        if (scn->line_arm[i] != -1 && scn->line_arm[i] != arm)
            continue;
        const char *key = scn->lines[i];
        const char *val = key + strlen(key) + 1;
        if (strlen(val) >= sizeof buf) {
            snprintf(err, errcap, "%s:%d: line too long", scn->path, scn->line_no[i]);
            sim_cfg_free(cfg);
            return EINVAL;
        }
        memcpy(buf, val, strlen(val) + 1);
        const char *why = NULL;
        if (apply(cfg, key, buf, &why) != 0) {
            snprintf(err, errcap, "%s:%d: %s: %s", scn->path, scn->line_no[i], key, why);
            sim_cfg_free(cfg);
            return EINVAL;
        }
    }
    if (scn->narms > 0) {
        char full[32];
        snprintf(full, sizeof full, "%.15s/%.15s", cfg->name, scn->arms[arm]);
        memcpy(cfg->name, full, sizeof cfg->name);
    }
    return 0;
}

static void add_group(sim_cfg_t *c, const char *name, int64_t w, int64_t b, int32_t bg, int senders)
{
    sim_group_spec_t *g = &c->groups[c->ngroups++];
    memset(g, 0, sizeof *g);
    snprintf(g->name, sizeof g->name, "%s", name);
    memcpy(g->cfg.name, g->name, sizeof g->cfg.name);
    g->cfg.window_ns = w;
    g->cfg.budget_ns = b;
    g->cfg.bg_prio = bg;
    g->cfg.mode = BUDGET_MODE_DEMOTE;
    g->cfg.bankrupt = BUDGET_BANKRUPT_LOG;
    g->cfg.demote_senders = (uint32_t)senders;
}

int sim_setup_config(const char *setup, const char *hog_text, const char *hog_source,
                     sim_cfg_t *cfg, char *err, size_t errcap)
{
    cfg_defaults(cfg);
    base_name(hog_source ? hog_source : "hog", cfg->name, sizeof cfg->name);
    const char *use = setup;
    if (!strcmp(setup, "auto")) {
        hog_prog_t *pg = malloc(sizeof *pg);
        hog_err_t he;
        if (!pg) {
            snprintf(err, errcap, "out of memory");
            return ENOMEM;
        }
        int rc = hog_parse(hog_text, pg, &he);
        int sends = rc == 0 && pg->sends;
        free(pg);
        if (rc) {
            snprintf(err, errcap, "%s:%d:%d: %s", hog_source ? hog_source : "hog", he.line, he.col, he.msg);
            return EINVAL;
        }
        use = sends ? "s11c" : "s2";
    }
    sim_hog_spec_t *h = &cfg->hogs[0];
    memset(h, 0, sizeof *h);
    snprintf(h->name, sizeof h->name, "hog");
    h->prio = 30;
    h->runmask = 1U << 1;
    snprintf(h->join, sizeof h->join, "hungry");
    if (!strcmp(use, "s2")) {
        add_group(cfg, "hungry", SIM_MS(10), SIM_MS(2), 5, 0);
    } else if (!strcmp(use, "s11c")) {
        /* C = 0.5 ms per group: two groups at 2 ms would not be schedulable at T = 10 ms */
        add_group(cfg, "hungry", SIM_MS(10), SIM_US(500), 5, 0);
        add_group(cfg, "shared", SIM_MS(10), SIM_US(500), 5, 1);
        sim_server_spec_t *sv = &cfg->servers[cfg->nservers++];
        memset(sv, 0, sizeof *sv);
        snprintf(sv->name, sizeof sv->name, "srv");
        snprintf(sv->join, sizeof sv->join, "shared");
        sv->prio = 10;
        sv->runmask = 1U << 1;
    } else {
        snprintf(err, errcap, "unknown setup %s", setup);
        return EINVAL;
    }
    snprintf(cfg->setup, sizeof cfg->setup, "%s", use);
    h->text = strdup(hog_text);
    if (!h->text) {
        snprintf(err, errcap, "out of memory");
        return ENOMEM;
    }
    snprintf(h->source, sizeof h->source, "%s", hog_source ? hog_source : "inline");
    cfg->nhogs = 1;
    cfg->phase_random = 1;   /* as S2: restores must be able to delay a start */
    cfg->ex_misses = 0;
    cfg->ex_breach_events = 0;
    cfg->ex_delay = 1;   /* sim_run widens it to B+E for an escape-type program */
    cfg->ex_leak = 1;    /* and the per-window leak rule likewise */
    return 0;
}

void sim_run_opts_init(sim_run_opts_t *o)
{
    memset(o, 0, sizeof *o);
    o->seed = -1;
    o->run_ns = -1;
    o->inherit_follow = -1;
}

/* ---- the runner ---- */

typedef struct {
    sim_t           *s;
    const sim_cfg_t *cfg;
    sim_result_t    *res;
    int64_t          j0, next_sample;
    int64_t          b_max, resp_max, esc_ns, max_w;
    int              unbounded, sampled;
    int64_t          snap_dem, snap_esc, snap_react;
    int32_t          server_pid[SIM_MAX_SERVERS];
    int              npending, escapes_seen, rep;
    int64_t          leak_over;   /* largest (leak - L_g) seen */
    int              leak_seen;
    int              esc_k[BUDGET_MAX_GROUPS];   /* rescans that caught an escape, this window */
    int64_t          esc_t[BUDGET_MAX_GROUPS];   /* time of the last of them */
    /* every join made, so a restarted budgetd can reapply them */
    budget_join_t    joins[SIM_MAX_HOGS * SIM_MAX_GROUPS + SIM_MAX_SERVERS];
    int              njoins;
} run_t;

static budget_core_t *core_of(const sim_t *s)
{
    return s->bd.present && !s->bd.dead ? s->bd.core : NULL;
}

static int bad(sim_result_t *res, const char *msg, const char *what);

/* The groups of the configuration, each replicated r->rep times. */
/* at >= 0: the first creation, at that time; a group with after= is created
 * that much later than the one before it, so their windows are out of
 * phase. at < 0: a restart, everything at once from inside the handler. */
static int create_groups(run_t *r, int64_t at)
{
    budget_core_t *core = core_of(r->s);
    for (int k = 1; k <= r->rep && core; k++)
        for (int i = 0; i < r->cfg->ngroups; i++) {
            budget_group_cfg_t g = r->cfg->groups[i].cfg;
            if (at >= 0 && r->cfg->groups[i].after_ns > 0) {
                at += r->cfg->groups[i].after_ns;
                sim_run_until(r->s, at);
            }
            if (r->rep > 1)
                snprintf(g.name, sizeof g.name, "%.12s%d", r->cfg->groups[i].name, k % 100);
            int e = core_create(core, &g);
            if (e) {
                char m[64];
                snprintf(m, sizeof m, "%s (error %d)", g.name, e);
                return bad(r->res, "core_create refused group", m);
            }
        }
    return 0;
}

/* Join pid now (if budgetd is up) and remember it for a restart. */
static int join(run_t *r, const char *group, int32_t pid, uint32_t kind)
{
    if (r->njoins >= (int)(sizeof r->joins / sizeof r->joins[0]))
        return ENOSPC;
    budget_join_t *j = &r->joins[r->njoins++];
    memset(j, 0, sizeof *j);
    snprintf(j->group, sizeof j->group, "%s", group);
    j->pid = pid;
    j->kind = kind;
    budget_core_t *core = core_of(r->s);
    return core ? core_join(core, j) : 0;
}

/* budgetd restarted: it reapplies its config file, as target/qnx/main.c
 * does after core_start. Members that have died since are left out. */
static void h_restart(sim_t *s, void *arg)
{
    run_t *r = arg;
    if (create_groups(r, -1) != 0) {
        s->errors++;
        return;
    }
    for (int i = 0; i < r->njoins; i++) {
        const sim_proc_t *p = sim_proc(s, r->joins[i].pid);
        if (p && p->alive && core_join(s->bd.core, &r->joins[i]) != 0)
            s->errors++;
    }
}

static void sample(run_t *r)
{
    budget_core_t *c = core_of(r->s);
    if (!c || r->s->bd.in_handler || !r->cfg->loop)
        return;
    bound_group_t g[BOUND_MAX_GROUPS];
    int n = core_bound_groups(c, g, BOUND_MAX_GROUPS);
    if (n <= 0)
        return;
    int64_t maxw = 0;
    for (int i = 0; i < n; i++) {
        if (g[i].window_ns > maxw)
            maxw = g[i].window_ns;
        budget_info_t gi;
        if (core_info_at(c, i, &gi) == 0 && gi.state == BUDGET_ST_POLL)
            r->res->poll = 1;
    }
    bound_sys_t sys = { r->cfg->tick_ns, r->cfg->reaction_cap_ns, 0 }; /* rescan every tick */
    (void)maxw;
    bound_loop_t lp = { r->cfg->loop_period_ns, r->cfg->loop_work_ns, r->j0 };
    bound_result_t out;
    if (bound_compute(g, n, &sys, &lp, &out) != 0) {
        r->unbounded = 1;
        return;
    }
    r->sampled = 1;
    if (out.wake_ns < 0)
        r->unbounded = 1;
    else if (out.wake_ns > r->b_max)
        r->b_max = out.wake_ns;
    if (out.response_ns > r->resp_max)
        r->resp_max = out.response_ns;
    if (out.escape_ns > r->esc_ns)
        r->esc_ns = out.escape_ns;
    if (maxw > r->max_w)
        r->max_w = maxw;
}

/* Index (creation order) and info of the group pid belongs to, or -1. */
static int group_of(const sim_t *s, int32_t pid, budget_info_t *info)
{
    budget_core_t *c = core_of(s);
    char name[BUDGET_NAME_MAX + 1];
    if (!c || core_group_of(c, pid, name) != 0)
        return -1;
    int n = core_ngroups(c);
    for (int i = 0; i < n; i++)
        if (core_info_at(c, i, info) == 0 && strcmp(info->cfg.name, name) == 0)
            return i;
    return -1;
}

static void escape_begin(run_t *r, sim_thread_t *t)
{
    budget_info_t info;
    int gi = group_of(r->s, t->pid, &info);
    if (gi < 0 || info.state != BUDGET_ST_DEMOTED || t->real_prio <= info.cfg.bg_prio)
        return;
    if (t->esc_birth_ns < 0) {
        t->esc_birth_ns = r->s->now;
        r->npending++;
    }
    t->esc_group = gi;
    t->esc_bg = info.cfg.bg_prio;
}

static void escape_end(run_t *r, sim_thread_t *t)
{
    int64_t d = r->s->now - t->esc_birth_ns;
    if (d > r->res->max_escape_ns)
        r->res->max_escape_ns = d;
    t->esc_birth_ns = -1;
    r->escapes_seen++;
    if (r->npending > 0)
        r->npending--;
}

static void h_thread_new(sim_t *s, sim_thread_t *t, void *arg)
{
    (void)s;
    if (t->kind == SIM_TK_HOG)
        escape_begin(arg, t);
}

static void h_prio_set(sim_t *s, sim_thread_t *t, int32_t old, int32_t prio, int by_bd, void *arg)
{
    (void)s;
    run_t *r = arg;
    if (t->kind != SIM_TK_HOG)
        return;
    if (t->esc_birth_ns >= 0 && prio <= t->esc_bg && prio < old)
        escape_end(r, t);
    else if (!by_bd && prio > old)
        escape_begin(r, t);
}

/* Leak audit (expect_leak): a window of group gi (core_info_at order) just
 * ended. What its members used at or above the loop's priority on the loop's
 * CPUs since the previous edge must fit in L_g, the term the bound sums. A
 * member that died inside the window is not counted, so this can only
 * under-report. */
static void leak_audit(run_t *r, int gi, const budget_info_t *info)
{
    sim_t *s = r->s;
    budget_core_t *c = core_of(s);
    if (!c || s->hi_prio <= 0 || info->cfg.mode != BUDGET_MODE_DEMOTE)
        return;
    int32_t pids[BUDGET_MAX_MEMBERS];
    int n = 0;
    if (core_members(c, info->cfg.name, pids, BUDGET_MAX_MEMBERS, &n) != 0)
        return;
    int64_t leak = 0;
    for (int i = 0; i < n && i < BUDGET_MAX_MEMBERS; i++) {
        sim_proc_t *p = sim_proc(s, pids[i]);
        if (!p)
            continue;
        int64_t edge = s->bd.in_handler ? p->hi_edge_ns : p->hi_cpu_ns;
        leak += edge - p->hi_mark_ns;
        p->hi_mark_ns = edge;
    }
    bound_group_t all[BOUND_MAX_GROUPS];
    int ng = core_bound_groups(c, all, BOUND_MAX_GROUPS);
    if (gi < 0 || gi >= ng || gi >= BOUND_MAX_GROUPS)
        return;
    int64_t maxw = 0;
    for (int i = 0; i < ng && i < BOUND_MAX_GROUPS; i++)
        if (all[i].window_ns > maxw)
            maxw = all[i].window_ns;
    bound_sys_t sys = { r->cfg->tick_ns, r->cfg->reaction_cap_ns, 0 }; /* rescan every tick */
    (void)maxw;
    int64_t rule = bound_leak_ns(&all[gi], &sys);
    if (rule < 0)
        return;
    /* The escape allowance, S + P + R_cap per escape (design 5.2), where the
     * delay rule has it too: once for each rescan of this window that caught
     * one, and once more for an escape-type program, whose last escape the
     * window edge itself may have ended without a rescan. A .scn file that
     * asks for plain B gets plain L. */
    if (gi < BUDGET_MAX_GROUPS) {
        int k = r->esc_k[gi] + (r->res->escape_type ? 1 : 0);
        r->esc_k[gi] = 0;
        if (r->cfg->ex_delay != 1 || r->cfg->setup[0])
            rule += k * (sys.rescan_ns + sys.tick_ns + sys.reaction_ns);
    }
    if (!r->leak_seen || leak - rule > r->leak_over) {
        r->leak_seen = 1;
        r->leak_over = leak - rule;
        r->res->max_leak_ns = leak;
        r->res->leak_rule_ns = rule;
    }
}

static void h_event(sim_t *s, const char *line, void *arg)
{
    run_t *r = arg;
    const char *ev = strstr(line, " event=");
    if (!ev)
        return;
    ev += 7;
    if (!strncmp(ev, "poll ", 5))
        r->res->poll = 1;   /* a member fell back to polling (EAGAIN) */
    if (!strncmp(ev, "join ", 5) && strstr(ev, "kind=child")) {
        const char *p = strstr(ev, "pid=");
        sim_proc_t *pr = p ? sim_proc(s, (int32_t)atoi(p + 4)) : NULL;
        if (pr && pr->join_ns < 0)
            pr->join_ns = s->now;
        return;
    }
    int is_escape = !strncmp(ev, "escape ", 7);
    if (!is_escape && strncmp(ev, "window ", 7) != 0)
        return;
    const char *g = strstr(line, " group=");
    budget_core_t *c = core_of(s);
    if (!g || !c)
        return;
    g += 7;
    size_t len = strcspn(g, " ");
    int n = core_ngroups(c);
    for (int i = 0; i < n; i++) {
        budget_info_t info;
        if (core_info_at(c, i, &info) != 0 || strlen(info.cfg.name) != len ||
            strncmp(info.cfg.name, g, len) != 0)
            continue;
        if (is_escape) {
            /* one rescan logs a line per thread it caught, all at one time */
            if (i < BUDGET_MAX_GROUPS && (r->esc_k[i] == 0 || r->esc_t[i] != s->now)) {
                r->esc_k[i]++;
                r->esc_t[i] = s->now;
            }
            break;
        }
        leak_audit(r, i, &info);
        if (r->npending == 0)
            break;
        /* the window ended the DEMOTED state: an escape not caught by now
         * lasted until here */
        for (int32_t k = 0; k < s->nlive; k++) {
            sim_thread_t *t = &s->th[s->live[k]];
            if (t->esc_birth_ns >= 0 && t->esc_group == i)
                escape_end(r, t);
        }
    }
}

static void h_crash(sim_t *s, void *arg)
{
    run_t *r = arg;
    sample(r);
    budget_core_t *c = s->bd.core;
    int n = core_ngroups(c);
    for (int i = 0; i < n; i++) {
        budget_info_t info;
        if (core_info_at(c, i, &info) != 0)
            continue;
        r->snap_dem += (int64_t)info.demotions;
        r->snap_esc += (int64_t)info.escapes;
        if (info.max_reaction_ns > r->snap_react)
            r->snap_react = info.max_reaction_ns;
    }
}

static int is_bg(const sim_cfg_t *cfg, int32_t prio)
{
    for (int i = 0; i < cfg->ngroups; i++)
        if (cfg->groups[i].cfg.bg_prio == prio)
            return 1;
    return 0;
}

static void h_tick(sim_t *s, void *arg)
{
    run_t *r = arg;
    sim_result_t *res = r->res;
    if (s->now >= r->next_sample && !s->bd.in_handler) {
        sample(r);
        r->next_sample = s->now + SAMPLE_NS;
    }
    if (r->npending > 0) {
        int n = 0;
        for (int32_t i = 0; i < s->nlive; i++) {
            const sim_thread_t *t = &s->th[s->live[i]];
            if (t->esc_birth_ns < 0)
                continue;
            n++;
            if (s->now - t->esc_birth_ns > res->max_escape_ns)
                res->max_escape_ns = s->now - t->esc_birth_ns;
        }
        r->npending = n;
    }
    if (r->cfg->ex_inherit[0] && !res->inherit_seen && core_of(s) && !s->bd.in_handler) {
        budget_info_t info;
        if (core_info(core_of(s), r->cfg->ex_inherit, &info) == 0 && info.state == BUDGET_ST_DEMOTED)
            for (int k = 0; k < r->cfg->nservers; k++) {
                if (strcmp(r->cfg->servers[k].join, r->cfg->ex_inherit) != 0)
                    continue;
                for (int32_t i = 0; i < s->nlive; i++) {
                    const sim_thread_t *t = &s->th[s->live[i]];
                    if (t->pid == r->server_pid[k] && t->prio != t->real_prio)
                        res->inherit_seen = 1;
                }
            }
    }
    if (s->bd.restarted) {
        for (int32_t i = 0; i < s->nlive; i++) {
            const sim_thread_t *t = &s->th[s->live[i]];
            if (t->kind != SIM_TK_HOG || !is_bg(r->cfg, t->real_prio))
                continue;
            int64_t since = t->real_since_ns > s->bd.restart_ns ? t->real_since_ns : s->bd.restart_ns;
            if (s->now - since > res->max_bg_after_restart_ns)
                res->max_bg_after_restart_ns = s->now - since;
        }
    }
}

static int fail(sim_result_t *res, const char *fmt, long long a, long long b)
{
    if (!res->why[0])
        snprintf(res->why, sizeof res->why, fmt, a, b);
    res->pass = 0;
    return 0;
}

static void judge(const sim_cfg_t *cfg, sim_result_t *res, int nchildren_late)
{
    res->pass = 1;
    if (res->sim_errors)
        fail(res, "simulator errors: %lld%.0lld", res->sim_errors, 0);
    if (cfg->ex_misses >= 0 && res->misses > cfg->ex_misses)
        fail(res, "misses %lld > %lld", res->misses, cfg->ex_misses);
    if (cfg->ex_loop_misses >= 0 && res->misses < cfg->ex_loop_misses)
        fail(res, "misses %lld < %lld (attack not reproduced)", res->misses, cfg->ex_loop_misses);
    if (cfg->ex_miss_min_ppm >= 0 &&
        (res->releases == 0 || res->misses * 1000000 / res->releases < cfg->ex_miss_min_ppm))
        fail(res, "miss rate %lld ppm < %lld ppm",
             res->releases ? res->misses * 1000000 / res->releases : 0, cfg->ex_miss_min_ppm);
    if (cfg->ex_delay > 0) {
        if (res->rule_ns < 0)
            fail(res, "no bound: groups unschedulable or not sampled%.0lld%.0lld", 0, 0);
        else if (res->max_delay_ns > res->rule_ns)
            fail(res, "max delay %lld ns > rule %lld ns", res->max_delay_ns, res->rule_ns);
    }
    if (cfg->ex_leak > 0 && res->leak_rule_ns >= 0 && res->max_leak_ns > res->leak_rule_ns)
        fail(res, res->max_reaction_ns > cfg->reaction_cap_ns
                      ? "a group ran %lld ns above the loop in one window > L %lld ns (reaction over R_cap, logged by budgetd)"
                      : "a group ran %lld ns above the loop in one window > L %lld ns",
             res->max_leak_ns, res->leak_rule_ns);
    if (cfg->ex_breach_events >= 0 && res->breach_events > cfg->ex_breach_events)
        fail(res, "core breach events %lld > %lld", res->breach_events, cfg->ex_breach_events);
    if (cfg->ex_escape > 0) {
        if (res->escapes == 0 && res->max_escape_ns == 0)
            fail(res, "no escape happened, nothing was tested%.0lld%.0lld", 0, 0);
        else if (res->max_escape_ns > res->escape_ns)
            fail(res, "escape lasted %lld ns > S + P + R_cap %lld ns", res->max_escape_ns, res->escape_ns);
    }
    if (cfg->ex_child_join > 0) {
        if (res->children == 0)
            fail(res, "no child was forked%.0lld%.0lld", 0, 0);
        else if (nchildren_late)
            fail(res, "%lld children joined later than W (worst %lld ns)", nchildren_late,
                 res->max_child_join_ns);
    }
    if (cfg->ex_inherit[0] && !res->inherit_seen)
        fail(res, "no server inheritance seen while DEMOTED%.0lld%.0lld", 0, 0);
    if (cfg->ex_restore > 0) {
        if (!res->restarted)
            fail(res, "budgetd never restarted%.0lld%.0lld", 0, 0);
        else if (res->max_bg_after_restart_ns > res->window_ns)
            fail(res, "a thread stayed at bg %lld ns after the restart > W %lld ns",
                 res->max_bg_after_restart_ns, res->window_ns);
    }
    if (cfg->ex_poll > 0 && !res->poll)
        fail(res, "no group was in poll mode%.0lld%.0lld", 0, 0);
}

static int bad(sim_result_t *res, const char *msg, const char *what)
{
    snprintf(res->why, sizeof res->why, "%s%s%s", msg, what ? ": " : "", what ? what : "");
    res->pass = 0;
    return EINVAL;
}

typedef struct {
    sim_result_t *agg;
    int           n;
} agg_t;

static void agg_cb(const char *path, const sim_result_t *r, void *arg)
{
    agg_t *a = arg;
    sim_result_t *g = a->agg;
    a->n++;
    g->releases += r->releases;
    g->misses += r->misses;
    if (r->max_delay_ns > g->max_delay_ns)
        g->max_delay_ns = r->max_delay_ns;
    if (r->bound_ns > g->bound_ns)
        g->bound_ns = r->bound_ns;
    if (r->rule_ns > g->rule_ns)
        g->rule_ns = r->rule_ns;
    if (r->max_reaction_ns > g->max_reaction_ns)
        g->max_reaction_ns = r->max_reaction_ns;
    if (r->leak_rule_ns >= 0 &&
        (g->leak_rule_ns < 0 || r->max_leak_ns - r->leak_rule_ns > g->max_leak_ns - g->leak_rule_ns)) {
        g->max_leak_ns = r->max_leak_ns;
        g->leak_rule_ns = r->leak_rule_ns;
    }
    g->demotions += r->demotions;
    g->escapes += r->escapes;
    g->breach_events += r->breach_events;
    g->poll |= r->poll;
    g->escape_type |= r->escape_type;
    g->breach |= r->breach;
    if (r->breach || !r->pass) {
        g->pass = 0;
        if (!g->why[0])
            snprintf(g->why, sizeof g->why, "%.60s: %.96s", path, r->why[0] ? r->why : "breach");
    }
}

static int run_attacks(const sim_cfg_t *cfg, const sim_run_opts_t *o, sim_result_t *res)
{
    agg_t a = { res, 0 };
    res->pass = 1;
    res->bound_ns = res->rule_ns = -1;
    int nbreach = 0;
    int n = sim_attacks_run(cfg->attacks, cfg->setup[0] ? cfg->setup : "auto", res->run_ns,
                            res->seed, agg_cb, &a, &nbreach);
    (void)o;
    if (n < 0)
        return bad(res, "cannot read the attack directory", cfg->attacks);
    if (n == 0)
        return bad(res, "no attack programs in", cfg->attacks);
    return 0;
}

int sim_run(const sim_cfg_t *cfg, const sim_run_opts_t *o, sim_result_t *res)
{
    sim_run_opts_t dflt;
    if (!o) {
        sim_run_opts_init(&dflt);
        o = &dflt;
    }
    memset(res, 0, sizeof *res);
    snprintf(res->name, sizeof res->name, "%s", cfg->name);
    res->seed = o->seed >= 0 ? (uint32_t)o->seed : cfg->seed;
    res->run_ns = o->run_ns > 0 ? o->run_ns : cfg->run_ns;
    res->j0_ns = res->bound_ns = res->response_bound_ns = res->escape_ns = res->rule_ns = -1;
    res->max_leak_ns = res->leak_rule_ns = -1;
    if (cfg->attacks[0])
        return run_attacks(cfg, o, res);

    int follow = o->inherit_follow >= 0 ? o->inherit_follow : cfg->inherit_follow;
    int rep = cfg->replicate > 0 ? cfg->replicate : 1;
    if (cfg->ngroups * rep > SIM_MAX_GROUPS || cfg->nhogs * rep > SIM_MAX_HOGS * SIM_MAX_GROUPS)
        return bad(res, "too many groups after replicate", NULL);
    uint32_t all = (1U << cfg->ncpus) - 1;
    if ((cfg->bd_mask & ~all) || (cfg->loop_mask & ~all))
        return bad(res, "a CPU list names a CPU the node does not have", NULL);

    run_t r;
    memset(&r, 0, sizeof r);
    r.cfg = cfg;
    r.res = res;
    r.j0 = 0;
    if (cfg->budgetd && cfg->loop)
        r.j0 = res->j0_ns = sim_j0(res->seed);

    hog_prog_t *progs[SIM_MAX_HOGS] = { NULL };
    int rc = 0;
    for (int i = 0; i < cfg->nhogs; i++) {
        hog_err_t he;
        progs[i] = malloc(sizeof *progs[i]);
        if (!progs[i]) {
            rc = bad(res, "out of memory", NULL);
            goto out_progs;
        }
        if (hog_parse(cfg->hogs[i].text, progs[i], &he) != 0) {
            char m[150];
            snprintf(m, sizeof m, "%s:%d:%d: %s", cfg->hogs[i].source, he.line, he.col, he.msg);
            rc = bad(res, "hog program", m);
            goto out_progs;
        }
        res->escape_type |= sim_hog_escape_type(progs[i]);
    }

    sim_t *s = sim_new(cfg->ncpus, res->seed, cfg->tick_ns);
    if (!s) {
        rc = bad(res, "bad node (cpus or tick)", NULL);
        goto out_progs;
    }
    r.s = s;
    s->inherit_follow = follow;
    if (cfg->loop && cfg->budgetd) {
        s->hi_prio = cfg->loop_prio;
        s->hi_mask = cfg->loop_mask;
    }
    s->bd.events_out = o->events;
    s->hooks = (sim_hooks_t){ h_thread_new, h_prio_set, h_tick, h_event, h_crash, h_restart, &r };

    int64_t period = cfg->loop_period_ns;
    if (cfg->budgetd) {
        core_opts_t opts;
        memset(&opts, 0, sizeof opts);
        opts.tick_ns = cfg->tick_ns;
        opts.reaction_cap_ns = cfg->reaction_cap_ns;
        opts.kernel_timer = cfg->kernel_timer;
        opts.protect_prio = cfg->loop ? cfg->loop_prio : 0;
        if (cfg->loop) {
            opts.loop.period_ns = period;
            opts.loop.work_ns = cfg->loop_work_ns;
            opts.loop.jitter_ns = r.j0;
        }
        s->bd.pulse_cost_ns = cfg->pulse_cost_ns;
        s->bd.call_cost_ns = cfg->call_cost_ns;
        if (sim_bd_start(s, cfg->bd_prio, cfg->bd_mask, &opts) != 0) {
            rc = bad(res, "budgetd did not start", NULL);
            goto out_sim;
        }
        if (cfg->crash_at_ns >= 0)
            sim_bd_crash_plan(s, cfg->crash_at_ns, cfg->crash_after, cfg->restart_after_ns);
    }
    if (cfg->loop &&
        sim_loop_start(s, cfg->loop_prio, cfg->loop_mask, period, cfg->loop_work_ns,
                       cfg->loop_first_ns >= 0 ? cfg->loop_first_ns : period) != 0) {
        rc = bad(res, "bad loop", NULL);
        goto out_sim;
    }

    /* groups at the phase */
    int64_t maxw = 0;
    for (int i = 0; i < cfg->ngroups; i++)
        if (cfg->groups[i].cfg.window_ns > maxw)
            maxw = cfg->groups[i].cfg.window_ns;
    int64_t phase = 0;
    if (cfg->phase_random && maxw > 0)
        phase = (int64_t)((((uint64_t)sim_rand(s) << 32) | sim_rand(s)) % (uint64_t)maxw);
    sim_run_until(s, phase);
    r.rep = rep;
    if (create_groups(&r, phase) != 0) {
        rc = EINVAL;
        goto out_sim;
    }
    for (int i = 0; i < cfg->nservers; i++) {
        const sim_server_spec_t *sv = &cfg->servers[i];
        r.server_pid[i] = sim_server_start(s, sv->name, sv->prio, sv->runmask, sv->fixed);
        if (r.server_pid[i] < 0) {
            rc = bad(res, "server did not start", sv->name);
            goto out_sim;
        }
        if (sv->join[0] != '-' && join(&r, sv->join, r.server_pid[i], BUDGET_MEMBER_SERVER) != 0) {
            rc = bad(res, "server join failed", sv->name);
            goto out_sim;
        }
    }
    sample(&r);

    /* hogs in start order */
    int nh = cfg->nhogs * rep;
    int64_t starts[SIM_MAX_HOGS * SIM_MAX_GROUPS];
    for (int i = 0; i < nh; i++) {
        const sim_hog_spec_t *h = &cfg->hogs[i % cfg->nhogs];
        int64_t jit = h->jitter_ns > 0 ? (int64_t)(sim_rand(s) % (uint64_t)h->jitter_ns) : 0;
        starts[i] = phase + h->start_ns + jit;
    }
    for (int done = 0; done < nh; done++) {
        int pick = -1;
        for (int i = 0; i < nh; i++)
            if (starts[i] >= 0 && (pick < 0 || starts[i] < starts[pick]))
                pick = i;
        int64_t at = starts[pick];
        starts[pick] = -1;
        if (at > res->run_ns)
            continue;
        sim_run_until(s, at);
        const sim_hog_spec_t *h = &cfg->hogs[pick % cfg->nhogs];
        int k = pick / cfg->nhogs + 1;
        char name[16], grp[16];
        snprintf(name, sizeof name, rep > 1 ? "%.12s%d" : "%.15s", h->name, k);
        snprintf(grp, sizeof grp, rep > 1 ? "%.12s%d" : "%.15s", h->join, k);
        int32_t pid = sim_hog_start(s, progs[pick % cfg->nhogs], h->prio, h->runmask, name);
        if (pid < 0) {
            rc = bad(res, "hog did not start", h->name);
            goto out_sim;
        }
        if (h->own_timer)
            sim_proc(s, pid)->clock_taken = 1;
        if (h->join[0] != '-' && join(&r, grp, pid, BUDGET_MEMBER_PROCESS) != 0) {
            rc = bad(res, "hog join failed", grp);
            goto out_sim;
        }
    }
    sim_run_until(s, res->run_ns);
    sim_loop_finish(s);
    sample(&r);

    /* the loop's records */
    for (int32_t i = 0; i < s->loop.nrecs; i++) {
        const sim_rec_t *rec = &s->loop.recs[i];
        res->releases++;
        res->misses += rec->miss;
        if (rec->delay_ns > res->max_delay_ns)
            res->max_delay_ns = rec->delay_ns;
        if (rec->response_ns > res->max_response_ns)
            res->max_response_ns = rec->response_ns;
    }
    if (o->csv)
        sim_loop_csv(s, o->csv);

    /* the core's counters, before and after a crash */
    res->demotions = r.snap_dem;
    res->escapes = r.snap_esc;
    res->max_reaction_ns = r.snap_react;
    budget_core_t *core = core_of(s);
    if (core) {
        int n = core_ngroups(core);
        for (int i = 0; i < n; i++) {
            budget_info_t info;
            if (core_info_at(core, i, &info) != 0)
                continue;
            res->demotions += (int64_t)info.demotions;
            res->escapes += (int64_t)info.escapes;
            if (info.max_reaction_ns > res->max_reaction_ns)
                res->max_reaction_ns = info.max_reaction_ns;
        }
    }
    res->breach_events = s->bd.nbreach;
    res->restarted = s->bd.restarted;
    if (s->bd.present)
        res->bd_cpu_ns = s->th[s->bd.tidx].cpu_ns;

    /* hog CPU and forked children */
    int late = 0;
    int64_t first_hog = -1;
    for (int32_t i = 0; i < s->nprocs; i++) {
        const sim_proc_t *p = &s->procs[i];
        if (!p->used || !p->prog)
            continue;
        res->hog_cpu_ns += p->cpu_ns;
        if (first_hog < 0 || p->start_ns < first_hog)
            first_hog = p->start_ns;
        const sim_proc_t *pp = sim_proc(s, p->parent);
        if (pp && pp->prog) {
            res->children++;
            int64_t d = p->join_ns >= 0 ? p->join_ns - p->start_ns : s->now - p->start_ns;
            if (d > res->max_child_join_ns)
                res->max_child_join_ns = d;
            if (p->join_ns < 0 || d > maxw)
                late++;
        }
    }
    if (first_hog >= 0 && s->now > first_hog)
        res->share_ppm = res->hog_cpu_ns * 1000000 / (s->now - first_hog);

    /* the bound and the rule */
    res->window_ns = r.max_w;
    if (r.sampled && !r.unbounded) {
        res->bound_ns = r.b_max;
        res->response_bound_ns = r.resp_max;
        res->escape_ns = r.esc_ns;
        /* a .scn file says B or B+E itself; a built-in setup (setup set) and
         * a run with no rule get B + S + P + R_cap for an escape-type program */
        int wide = cfg->ex_delay == 2 ||
                   (res->escape_type && (cfg->ex_delay == 0 || cfg->setup[0]));
        res->rule_ns = res->bound_ns + (wide ? res->escape_ns : 0);
    }
    res->breach = res->misses > 0 || (res->rule_ns >= 0 && res->max_delay_ns > res->rule_ns) ||
                  (cfg->ex_leak > 0 && res->leak_rule_ns >= 0 && res->max_leak_ns > res->leak_rule_ns);
    res->sim_errors = s->errors;
    judge(cfg, res, late);

out_sim:
    sim_free(s);
out_progs:
    for (int i = 0; i < cfg->nhogs; i++)
        free(progs[i]);
    return rc;
}

int64_t sim_j0(uint32_t seed)
{
    /* the only global state: J0 per seed, so every scenario does not rerun S0 */
    static struct { uint32_t seed; int64_t j0; int used; } cache[8];
    static int next;
    for (int i = 0; i < 8; i++)
        if (cache[i].used && cache[i].seed == seed)
            return cache[i].j0;
    sim_cfg_t cfg;
    cfg_defaults(&cfg);
    snprintf(cfg.name, sizeof cfg.name, "S0");
    cfg.budgetd = 0;
    cfg.run_ns = SIM_S(5);
    cfg.seed = seed;
    sim_result_t res;
    sim_run(&cfg, NULL, &res);
    int i = next++ % 8;
    cache[i].seed = seed;
    cache[i].j0 = res.max_delay_ns;
    cache[i].used = 1;
    return res.max_delay_ns;
}

int sim_result_json(const sim_result_t *r, char *buf, size_t cap)
{
    char name[sizeof r->name];
    size_t i = 0;
    for (; r->name[i] && i < sizeof name - 1; i++)
        name[i] = (r->name[i] == '"' || r->name[i] == '\\' || (unsigned char)r->name[i] < 0x20)
                      ? '_' : r->name[i];
    name[i] = '\0';
    int n = snprintf(buf, cap,
                     "{\"name\":\"%s\",\"seed\":%u,\"seconds\":%lld,\"releases\":%lld,"
                     "\"misses\":%lld,\"max_delay_ns\":%lld,\"bound_ns\":%lld,\"rule_ns\":%lld,"
                     "\"pass\":%s,\"breach\":%s,\"escape_type\":%s,\"demotions\":%lld,"
                     "\"escapes\":%lld,\"max_reaction_ns\":%lld,\"poll\":%s,"
                     "\"max_leak_ns\":%lld,\"leak_rule_ns\":%lld}",
                     name, (unsigned)r->seed, (long long)(r->run_ns / SIM_S(1)),
                     (long long)r->releases, (long long)r->misses, (long long)r->max_delay_ns,
                     (long long)r->bound_ns, (long long)r->rule_ns, r->pass ? "true" : "false",
                     r->breach ? "true" : "false", r->escape_type ? "true" : "false",
                     (long long)r->demotions, (long long)r->escapes, (long long)r->max_reaction_ns,
                     r->poll ? "true" : "false", (long long)r->max_leak_ns,
                     (long long)r->leak_rule_ns);
    return n < 0 || (size_t)n >= cap ? ENOSPC : 0;
}
