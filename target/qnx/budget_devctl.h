/*
 * budget_devctl.h - the real devctl() command codes for /dev/budget/ctl,
 * built from the portable BUDGET_CMD_* numbers in budget.h (design 7.2).
 * QNX only. budgetd's resmgr and the `budget` CLI both include it, so the
 * sizes encoded in each code always match the structs on both sides.
 *
 * _DCMD_MISC is the documented class for commands that belong to no driver
 * family (devctl.html). The direction says who carries the data:
 * __DIOT client to budgetd, __DIOTF both ways, __DION none.
 */
#ifndef BUDGET_DEVCTL_H
#define BUDGET_DEVCTL_H

#include <devctl.h>

#include "budget.h"

#define DCMD_BUDGET_CREATE __DIOT(_DCMD_MISC, BUDGET_CMD_CREATE, budget_group_cfg_t)
#define DCMD_BUDGET_MODIFY __DIOT(_DCMD_MISC, BUDGET_CMD_MODIFY, budget_group_cfg_t)
#define DCMD_BUDGET_DELETE __DIOT(_DCMD_MISC, BUDGET_CMD_DELETE, budget_join_t)
#define DCMD_BUDGET_JOIN   __DIOT(_DCMD_MISC, BUDGET_CMD_JOIN, budget_join_t)
#define DCMD_BUDGET_LEAVE  __DIOT(_DCMD_MISC, BUDGET_CMD_LEAVE, budget_join_t)
#define DCMD_BUDGET_INFO   __DIOTF(_DCMD_MISC, BUDGET_CMD_INFO, budget_info_t)
#define DCMD_BUDGET_LOCK   __DION(_DCMD_MISC, BUDGET_CMD_LOCK)

#endif /* BUDGET_DEVCTL_H */
