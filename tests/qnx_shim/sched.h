/*
 * qnx_shim: sched.h. struct sched_param per the QNX 8.0 sched_param.html page:
 * sched_priority, sched_curpriority, and the sporadic fields reached through
 * the sched_ss_* aliases. SCHED_SETPRIO/SCHED_NOCHANGE per SchedSet.html.
 */
#ifndef QNX_SHIM_SCHED_H
#define QNX_SHIM_SCHED_H

#include <sys/types.h>
#include <time.h>

struct sched_param {
    int32_t sched_priority;
    int32_t sched_curpriority;
    union {
        int32_t reserved[8];
        struct {
            int32_t __ss_low_priority;
            int32_t __ss_max_repl;
            struct timespec __ss_repl_period;
            struct timespec __ss_init_budget;
        } __ss;
    } __ss_un;
};

#define sched_ss_low_priority __ss_un.__ss.__ss_low_priority
#define sched_ss_max_repl __ss_un.__ss.__ss_max_repl
#define sched_ss_repl_period __ss_un.__ss.__ss_repl_period
#define sched_ss_init_budget __ss_un.__ss.__ss_init_budget

#define SCHED_NOCHANGE 0
#define SCHED_FIFO 1
#define SCHED_RR 2
#define SCHED_OTHER 3
#define SCHED_SPORADIC 4
#define SCHED_SETPRIO 7

int sched_get_priority_min(int policy);
int sched_get_priority_max(int policy);
int sched_yield(void);

#endif
