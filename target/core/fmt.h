/*
 * fmt.h - text the resmgr serves (design 7.1 and 7.4). Pure functions over
 * budget_info_t, so `cat /dev/budget/<group>` is tested on the Mac.
 *
 * Frozen 2026-11-29. Each function follows snprintf: it writes at most cap
 * bytes including the NUL and returns the length it needed (excluding the
 * NUL). A return >= cap means the text was cut.
 */
#ifndef BUDGET_FMT_H
#define BUDGET_FMT_H

#include <stddef.h>
#include <stdint.h>
#include "budget.h"

const char *fmt_state_name(uint32_t state);       /* armed critical demoted poll, "?" otherwise */
const char *fmt_mode_name(uint32_t mode);         /* demote sporadic */
const char *fmt_bankrupt_name(uint32_t bankrupt); /* log cancel kill */

/* The key=value block of design 7.4, one key per line, every line ending in
 * '\n', keys in exactly that order. Durations print in whole microseconds
 * (truncated). members= lists pids joined by ',' (empty after '=' if none). */
size_t fmt_group_text(char *buf, size_t cap, const budget_info_t *info,
                      const int32_t *pids, int npids);

/* One summary line for `cat /dev/budget/ctl`, ending in '\n':
 * "<name> state=<s> window_us=<n> budget_us=<n> members=<n> used_us=<n> exhausted=<n>" */
size_t fmt_ctl_line(char *buf, size_t cap, const budget_info_t *info);

#endif /* BUDGET_FMT_H */
