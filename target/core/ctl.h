/*
 * ctl.h - apply one parsed command (conf.h) to the core (core.h). Used for
 * the config file at start and for text written to /dev/budget/ctl.
 *
 * Frozen 2026-11-29.
 *   create  core_create(cmd->cfg)
 *   modify  core_info for the current cfg, conf_apply_set, then core_modify
 *   delete  core_delete
 *   join    core_join for each pid in order with cmd->kind; stops at the
 *           first error and returns it (earlier pids stay joined)
 *   leave   core_leave for each pid, same rule
 *   lock    core_lock
 *   none    0
 */
#ifndef BUDGET_CTL_H
#define BUDGET_CTL_H

#include "conf.h"
#include "core.h"

int ctl_apply(budget_core_t *c, const conf_cmd_t *cmd);

#endif /* BUDGET_CTL_H */
