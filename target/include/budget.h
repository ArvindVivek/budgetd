/*
 * budget.h - the public contract between budgetd, the `budget` CLI, and any
 * program that wants to talk to /dev/budget/ctl in binary.
 *
 * Frozen 2026-11-28. Change it only together with docs/design.md section 7.
 *
 * Everything here is plain C11 so the host tests and the simulator use the
 * same structs as the QNX daemon. The devctl command numbers are mapped to
 * real __DIOT/__DIOF codes in target/qnx/budget_devctl.h, which only builds
 * on QNX.
 */
#ifndef BUDGET_H
#define BUDGET_H

#include <stdint.h>

#define BUDGET_PATH_ROOT   "/dev/budget"
#define BUDGET_PATH_CTL    "/dev/budget/ctl"
#define BUDGET_PATH_EVENTS "/dev/budget/events"

#define BUDGET_NAME_MAX    15   /* group names: [A-Za-z0-9_-], 1..15 chars */
#define BUDGET_MAX_GROUPS  16   /* timer_create allows 50 timer events per tick system-wide; 16 groups leaves room */
#define BUDGET_MAX_MEMBERS 64   /* processes per group */

/* Window limits. The lower bound is 2 ticks at the default 1 ms tick so the
 * overshoot of a tick poll (at most one tick) cannot exceed half a window. */
#define BUDGET_WINDOW_MIN_NS  (2LL * 1000 * 1000)
#define BUDGET_WINDOW_MAX_NS  (1000LL * 1000 * 1000)
#define BUDGET_WINDOW_DEF_NS  (100LL * 1000 * 1000)   /* same default as APS */

/* The only mode. Value 1 was a kernel SCHED_SPORADIC mode until 2026-11-30;
 * it could not cap a multi-threaded process (docs/design.md section 11,
 * probe D6) and is now rejected with EINVAL like any other non-zero value. */
typedef enum {
    BUDGET_MODE_DEMOTE = 0     /* group fence: process CPU clocks + SchedSet demotion */
} budget_mode_t;

typedef enum {
    BUDGET_ST_ARMED    = 0,  /* members at their own priority, timer armed */
    BUDGET_ST_CRITICAL = 1,  /* normal budget used; only critical threads still at own priority */
    BUDGET_ST_DEMOTED  = 2,  /* every member thread at bg_prio until the next window edge */
    BUDGET_ST_POLL     = 3   /* like ARMED, with a member whose CPU clock budgetd reads on every
                                tick: every member by default, an EAGAIN one in kernel-timer mode */
} budget_state_t;

/* What a group does when it runs out of its critical budget too
 * (the APS "bankruptcy" idea, without the reboot option). */
typedef enum {
    BUDGET_BANKRUPT_LOG    = 0,
    BUDGET_BANKRUPT_CANCEL = 1,  /* cancel critical budget until restart */
    BUDGET_BANKRUPT_KILL   = 2   /* SIGKILL the members */
} budget_bankrupt_t;

/* Member kinds. A server member's CPU counts toward the group, and when the
 * group is exhausted (and demote_senders is set) budgetd also demotes every
 * thread of every other group's members until the group's window ends,
 * because QNX priority inheritance would otherwise lift the server straight
 * back up as soon as any of them sends to it (docs/design.md section 6). */
typedef enum {
    BUDGET_MEMBER_PROCESS = 0,
    BUDGET_MEMBER_SERVER  = 1
} budget_member_kind_t;

typedef struct {
    char     name[BUDGET_NAME_MAX + 1];
    int64_t  window_ns;
    int64_t  budget_ns;        /* C: CPU ns per window at the members' own priority */
    int64_t  critical_ns;      /* extra ns per window for threads at or above critical_prio */
    int32_t  critical_prio;    /* 0 = no critical budget */
    int32_t  bg_prio;          /* priority while demoted; must be below every protected loop */
    uint32_t mode;             /* budget_mode_t: reserved, always 0 (demote) */
    uint32_t bankrupt;         /* budget_bankrupt_t */
    uint32_t demote_senders;   /* 1 = while exhausted, also demote all other groups' members (possible senders) */
    uint32_t reserved;
} budget_group_cfg_t;

typedef struct {
    char     group[BUDGET_NAME_MAX + 1];
    int32_t  pid;
    uint32_t kind;             /* budget_member_kind_t */
} budget_join_t;

/* Live numbers for one group; the same fields are printed as text by
 * `cat /dev/budget/<group>` (docs/design.md section 7.4). */
typedef struct {
    budget_group_cfg_t cfg;
    uint32_t state;            /* budget_state_t */
    uint32_t nmembers;
    uint64_t windows;          /* window edges seen */
    uint64_t exhausted;        /* windows in which the budget ran out */
    uint64_t demotions;        /* thread demotions (SchedSet calls that lowered a thread) */
    uint64_t escapes;          /* threads found above bg_prio while the group was DEMOTED */
    int64_t  used_ns;          /* CPU used in the current window */
    int64_t  last_window_ns;   /* CPU used in the previous complete window */
    int64_t  max_overshoot_ns; /* worst (used - budget - critical) seen in any window */
    int64_t  max_reaction_ns;  /* worst pulse-arrival to last-thread-demoted time */
    uint32_t extra_tick;       /* 1 = budgetd runs in kernel-timer mode: L counts 2 ticks */
    uint32_t reserved;
} budget_info_t;

/* Binary command numbers for devctl on /dev/budget/ctl. */
enum {
    BUDGET_CMD_CREATE = 1,  /* in: budget_group_cfg_t */
    BUDGET_CMD_MODIFY = 2,  /* in: budget_group_cfg_t (matched by name) */
    BUDGET_CMD_DELETE = 3,  /* in: budget_join_t (only .group used) */
    BUDGET_CMD_JOIN   = 4,  /* in: budget_join_t */
    BUDGET_CMD_LEAVE  = 5,  /* in: budget_join_t */
    BUDGET_CMD_INFO   = 6,  /* in/out: budget_info_t (cfg.name selects the group) */
    BUDGET_CMD_LOCK   = 7   /* no data; rejects every later change until restart */
};

#endif /* BUDGET_H */
