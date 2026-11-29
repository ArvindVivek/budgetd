/*
 * ctl.c - apply one parsed command (conf.h) to the core. The config file and
 * text written to /dev/budget/ctl both come through here, so they cannot
 * drift apart. Semantics are in ctl.h.
 */
#include "ctl.h"

#include <errno.h>
#include <string.h>

/* join and leave take one pid per core call; stop at the first error so the
 * caller sees which pid failed by what stays unjoined, as ctl.h promises. */
static int each_pid(budget_core_t *c, const conf_cmd_t *cmd,
                    int (*op)(budget_core_t *, const budget_join_t *))
{
    budget_join_t j;
    memset(&j, 0, sizeof j);
    memcpy(j.group, cmd->cfg.name, sizeof j.group);
    j.kind = cmd->kind;
    for (int i = 0; i < cmd->npids; i++) {
        j.pid = cmd->pids[i];
        int rc = op(c, &j);
        if (rc)
            return rc;
    }
    return 0;
}

int ctl_apply(budget_core_t *c, const conf_cmd_t *cmd)
{
    if (!c || !cmd)
        return EINVAL;
    switch (cmd->verb) {
    case CONF_NONE:
        return 0;
    case CONF_CREATE:
        return core_create(c, &cmd->cfg);
    case CONF_MODIFY: {
        /* A modify line names only the keys it changes; the rest come from
         * the group as it is now. core_modify waits for the next window, and
         * core_info shows the active config, so a second modify in the same
         * window replaces the first one rather than adding to it. */
        budget_info_t info;
        memset(&info, 0, sizeof info);
        int rc = core_info(c, cmd->cfg.name, &info);
        if (rc)
            return rc;
        conf_apply_set(&info.cfg, cmd);
        return core_modify(c, &info.cfg);
    }
    case CONF_DELETE:
        return core_delete(c, cmd->cfg.name);
    case CONF_JOIN:
        return each_pid(c, cmd, core_join);
    case CONF_LEAVE:
        return each_pid(c, cmd, core_leave);
    case CONF_LOCK:
        return core_lock(c);
    }
    return EINVAL;
}
