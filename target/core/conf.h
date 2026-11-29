/*
 * conf.h - one parser for the config file and for text commands written to
 * /dev/budget/ctl (design 7.3). It only parses; ctl.c applies the result to
 * the core.
 *
 * Frozen 2026-11-29.
 *
 * Grammar, one command per line, words separated by spaces or tabs, '#'
 * starts a comment that runs to the end of the line:
 *   create NAME [KEY=VALUE ...]
 *   modify NAME KEY=VALUE [KEY=VALUE ...]
 *   delete NAME
 *   join   NAME PID [PID ...] [server]
 *   leave  NAME PID [PID ...]
 *   lock
 * Keys: window=DUR budget=DUR critical=DUR critical_prio=INT bg=INT
 *       mode=demote|sporadic bankrupt=log|cancel|kill demote_senders=0|1
 * DUR is a positive integer followed by us, ms or s (no spaces, no
 * fractions). INT is a decimal integer. A key may appear once per line.
 * `create` needs budget=; the other keys default to CONF_DEFAULT_*.
 * Range checks that need the whole config (budget < window and so on) are
 * core_check_cfg's job, not the parser's; the parser rejects only what it
 * cannot read: unknown verb or key, missing value, bad number or unit, bad
 * name characters, a repeated key, too many pids, trailing junk.
 */
#ifndef BUDGET_CONF_H
#define BUDGET_CONF_H

#include <stdint.h>
#include "budget.h"

#define CONF_DEFAULT_WINDOW_NS BUDGET_WINDOW_DEF_NS
/* 5 is below the default priority 10 that QNX gives ordinary threads, so a
 * demoted member yields to everything that was not capped. */
#define CONF_DEFAULT_BG_PRIO   5

typedef enum {
    CONF_NONE = 0,   /* blank or comment-only line */
    CONF_CREATE, CONF_MODIFY, CONF_DELETE, CONF_JOIN, CONF_LEAVE, CONF_LOCK
} conf_verb_t;

/* Bits in conf_cmd_t.set: which keys the line gave. */
enum {
    CONF_SET_WINDOW = 1u << 0, CONF_SET_BUDGET = 1u << 1, CONF_SET_CRITICAL = 1u << 2,
    CONF_SET_CRITICAL_PRIO = 1u << 3, CONF_SET_BG = 1u << 4, CONF_SET_MODE = 1u << 5,
    CONF_SET_BANKRUPT = 1u << 6, CONF_SET_DEMOTE_SENDERS = 1u << 7
};

typedef struct {
    conf_verb_t        verb;
    budget_group_cfg_t cfg;    /* name always set; for create, unset keys hold the defaults */
    uint32_t           set;    /* CONF_SET_* */
    int32_t            pids[BUDGET_MAX_MEMBERS];
    int                npids;
    uint32_t           kind;   /* budget_member_kind_t (join only) */
} conf_cmd_t;

typedef struct {
    int  line;      /* 1-based; conf_parse_line leaves it 0 */
    int  col;       /* 1-based column of the first bad character */
    char msg[96];   /* plain English, e.g. "unknown key 'windw'" */
} conf_err_t;

/* Parse one line (no newline needed). Returns 0 (out->verb may be CONF_NONE)
 * or EINVAL with err filled. */
int conf_parse_line(const char *line, conf_cmd_t *out, conf_err_t *err);

/* Parse a whole file: calls cb for every non-empty command with its 1-based
 * line number. Stops at the first parse error (EINVAL, err->line set) or at
 * the first nonzero cb return, which it returns. */
int conf_parse_text(const char *text,
                    int (*cb)(void *arg, const conf_cmd_t *cmd, int line), void *arg,
                    conf_err_t *err);

/* "10ms" -> 10000000. EINVAL on anything else. Also used by the CLI. */
int conf_parse_dur(const char *s, int64_t *ns);

/* Copy the keys present in cmd->set onto dst (for modify). */
void conf_apply_set(budget_group_cfg_t *dst, const conf_cmd_t *cmd);

#endif /* BUDGET_CONF_H */
