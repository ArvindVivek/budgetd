/* fmt.c - see fmt.h. */
#include "fmt.h"

#include <stdarg.h>
#include <stdio.h>

const char *fmt_state_name(uint32_t state)
{
    switch (state) {
    case BUDGET_ST_ARMED:    return "armed";
    case BUDGET_ST_CRITICAL: return "critical";
    case BUDGET_ST_DEMOTED:  return "demoted";
    case BUDGET_ST_POLL:     return "poll";
    default:                 return "?";
    }
}

const char *fmt_mode_name(uint32_t mode)
{
    switch (mode) {
    case BUDGET_MODE_DEMOTE:   return "demote";
    case BUDGET_MODE_SPORADIC: return "sporadic";
    default:                   return "?";
    }
}

const char *fmt_bankrupt_name(uint32_t bankrupt)
{
    switch (bankrupt) {
    case BUDGET_BANKRUPT_LOG:    return "log";
    case BUDGET_BANKRUPT_CANCEL: return "cancel";
    case BUDGET_BANKRUPT_KILL:   return "kill";
    default:                     return "?";
    }
}

/* An snprintf cursor: keeps counting the needed length after the buffer is
 * full, so callers get snprintf's return value for the whole text. */
typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
} out_t;

static void put(out_t *o, const char *fmt, ...)
{
    va_list ap;
    size_t room = o->len < o->cap ? o->cap - o->len : 0;
    va_start(ap, fmt);
    int n = vsnprintf(room ? o->buf + o->len : NULL, room, fmt, ap);
    va_end(ap);
    if (n > 0)
        o->len += (size_t)n;
}

static long long us(int64_t ns)
{
    return (long long)(ns / 1000);
}

size_t fmt_group_text(char *buf, size_t cap, const budget_info_t *info,
                      const int32_t *pids, int npids)
{
    out_t o = { buf, buf ? cap : 0, 0 };
    if (o.cap)
        buf[0] = '\0';
    if (!info)
        return 0;
    const budget_group_cfg_t *g = &info->cfg;
    put(&o, "name=%.*s\n", BUDGET_NAME_MAX, g->name);
    put(&o, "state=%s\n", fmt_state_name(info->state));
    put(&o, "window_us=%lld\n", us(g->window_ns));
    put(&o, "budget_us=%lld\n", us(g->budget_ns));
    put(&o, "critical_us=%lld\n", us(g->critical_ns));
    put(&o, "critical_prio=%d\n", (int)g->critical_prio);
    put(&o, "bg_prio=%d\n", (int)g->bg_prio);
    put(&o, "mode=%s\n", fmt_mode_name(g->mode));
    put(&o, "bankrupt=%s\n", fmt_bankrupt_name(g->bankrupt));
    put(&o, "demote_senders=%u\n", (unsigned)g->demote_senders);
    put(&o, "members=");
    for (int i = 0; pids && i < npids; i++)
        put(&o, i ? ",%d" : "%d", (int)pids[i]);
    put(&o, "\n");
    put(&o, "windows=%llu\n", (unsigned long long)info->windows);
    put(&o, "exhausted=%llu\n", (unsigned long long)info->exhausted);
    put(&o, "demotions=%llu\n", (unsigned long long)info->demotions);
    put(&o, "escapes=%llu\n", (unsigned long long)info->escapes);
    put(&o, "used_us=%lld\n", us(info->used_ns));
    put(&o, "last_window_us=%lld\n", us(info->last_window_ns));
    put(&o, "max_overshoot_us=%lld\n", us(info->max_overshoot_ns));
    put(&o, "max_reaction_us=%lld\n", us(info->max_reaction_ns));
    return o.len;
}

size_t fmt_ctl_line(char *buf, size_t cap, const budget_info_t *info)
{
    out_t o = { buf, buf ? cap : 0, 0 };
    if (o.cap)
        buf[0] = '\0';
    if (!info)
        return 0;
    put(&o, "%.*s state=%s window_us=%lld budget_us=%lld members=%u used_us=%lld exhausted=%llu\n",
        BUDGET_NAME_MAX, info->cfg.name, fmt_state_name(info->state),
        us(info->cfg.window_ns), us(info->cfg.budget_ns), (unsigned)info->nmembers,
        us(info->used_ns), (unsigned long long)info->exhausted);
    return o.len;
}
