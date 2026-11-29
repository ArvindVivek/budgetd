/*
 * cli.h - the portable half of the `budget` command (design 7.5): argument
 * parsing and the `suggest` arithmetic. target/tools/budget.c (QNX only)
 * turns a cli_req_t into devctl calls. Unit-tested on the Mac.
 *
 * Frozen 2026-11-29.
 *
 *   budget create NAME -w DUR -b DUR [-c DUR -p INT] [--bg INT] [--sporadic]
 *                      [--demote-senders] [--bankrupt log|cancel|kill]
 *   budget modify NAME [any create option]          (at least one)
 *   budget delete NAME
 *   budget join   NAME [-s] PID [PID ...]           (-s: the pids are servers)
 *   budget leave  NAME PID [PID ...]
 *   budget run    -g NAME [-s] -- PROGRAM [ARGS ...]
 *   budget show   [-l] [NAME]
 *   budget suggest PID [--seconds INT] [-w DUR]     (defaults 10 s, 100 ms)
 *   budget bound  --loop T,E,J0 [--tick DUR] [--rcap DUR]
 *                 (T,E,J0 are DURs; tick defaults 1ms, rcap 500us)
 *   budget lock
 *   budget help | -h | --help
 * create fills unset fields with the conf.h defaults (window
 * CONF_DEFAULT_WINDOW_NS when -w is absent, bg CONF_DEFAULT_BG_PRIO).
 */
#ifndef BUDGET_CLI_H
#define BUDGET_CLI_H

#include <stddef.h>
#include <stdint.h>
#include "budget.h"
#include "bound.h"

typedef enum {
    CLI_HELP = 0, CLI_CREATE, CLI_MODIFY, CLI_DELETE, CLI_JOIN, CLI_LEAVE,
    CLI_RUN, CLI_SHOW, CLI_SUGGEST, CLI_BOUND, CLI_LOCK
} cli_verb_t;

typedef struct {
    cli_verb_t         verb;
    budget_group_cfg_t cfg;          /* name set for every verb that takes NAME */
    uint32_t           set;          /* CONF_SET_* bits (conf.h) given on the line */
    int32_t            pids[BUDGET_MAX_MEMBERS];
    int                npids;
    uint32_t           kind;         /* budget_member_kind_t for join and run */
    int                run_argc;     /* run: the words after "--" */
    char             **run_argv;     /* points into the caller's argv; NULL-terminated */
    int                long_fmt;     /* show -l */
    int64_t            seconds;      /* suggest */
    int64_t            window_ns;    /* suggest -w */
    bound_loop_t       loop;         /* bound --loop */
    bound_sys_t        sys;          /* bound --tick/--rcap; rescan_ns = 0 (filled per group) */
} cli_req_t;

/* argv[0] is the program name. Returns 0 or EINVAL with a one-line plain
 * English message in err (e.g. "create needs -b, the budget per window"). */
int cli_parse(int argc, char **argv, cli_req_t *out, char *err, size_t errcap);

/* Usage text for `budget help`. */
const char *cli_usage(void);

/* suggest: given CPU used in each of n windows, return the budget to ask for:
 * the 99th percentile (nearest rank) plus 20%, rounded up to a whole 100 us,
 * at least 100 us. EINVAL if n < 1 or any value is negative. */
int cli_suggest(const int64_t *used_ns, int n, int64_t *budget_ns);

#endif /* BUDGET_CLI_H */
