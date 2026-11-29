/*
 * resmgr.h - budgetd's paths (design 7):
 *   /dev/budget/ctl     devctl() commands, read = one line per group,
 *                       write = config-file lines (root only, mode 0600)
 *   /dev/budget/events  event lines; a read blocks until there is one
 *   /dev/budget/<group> read = that group's text (fmt_group_text)
 * All handlers run on budgetd's one dispatch thread, so they call the core
 * directly with no locking.
 */
#ifndef BUDGET_RESMGR_H
#define BUDGET_RESMGR_H

#include <sys/iofunc.h>
#include <sys/dispatch.h>

#include "core.h"

/* Attach ctl and events on dpp. Returns 0 or an errno. */
int rm_init(dispatch_t *dpp);

/* The core every handler works on (set once, after core_new). */
void rm_set_core(budget_core_t *c);

/* Add one event line (no newline) and hand it to every waiting reader. */
void rm_event(const char *line);

/* Attach /dev/budget/<g> for every group the core has and detach the paths
 * of groups that are gone. Called after anything that creates or deletes. */
void rm_sync_groups(void);

#endif /* BUDGET_RESMGR_H */
