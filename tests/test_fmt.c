/* test_fmt.c - the text served by the resmgr (target/core/fmt.c), checked
 * byte for byte against the design 7.4 example. */
#include "tt.h"
#include "../target/core/fmt.h"

#include <string.h>

static const char golden[] =
    "name=hungry\n"
    "state=demoted\n"
    "window_us=10000\n"
    "budget_us=2000\n"
    "critical_us=0\n"
    "critical_prio=0\n"
    "bg_prio=5\n"
    "mode=demote\n"
    "bankrupt=log\n"
    "demote_senders=0\n"
    "members=4021,4022\n"
    "windows=6012\n"
    "exhausted=5990\n"
    "demotions=5990\n"
    "escapes=3\n"
    "used_us=2310\n"
    "last_window_us=2290\n"
    "max_overshoot_us=420\n"
    "max_reaction_us=61\n";

static const char ctl_want[] =
    "hungry state=demoted window_us=10000 budget_us=2000 members=2 used_us=2310 exhausted=5990\n";

static budget_info_t example(void)
{
    budget_info_t i;
    memset(&i, 0, sizeof i);
    memcpy(i.cfg.name, "hungry", 7);
    i.cfg.window_ns = 10000000;
    i.cfg.budget_ns = 2000000;
    i.cfg.bg_prio = 5;
    i.cfg.mode = BUDGET_MODE_DEMOTE;
    i.cfg.bankrupt = BUDGET_BANKRUPT_LOG;
    i.state = BUDGET_ST_DEMOTED;
    i.nmembers = 2;
    i.windows = 6012;
    i.exhausted = 5990;
    i.demotions = 5990;
    i.escapes = 3;
    i.used_ns = 2310999;          /* truncated, not rounded */
    i.last_window_ns = 2290000;
    i.max_overshoot_ns = 420500;
    i.max_reaction_ns = 61000;
    return i;
}

static void test_golden_group_text(void)
{
    budget_info_t i = example();
    int32_t pids[] = { 4021, 4022 };
    char buf[1024];
    size_t n = fmt_group_text(buf, sizeof buf, &i, pids, 2);
    CHECK_I64((int64_t)n, (int64_t)strlen(golden));
    CHECK(strcmp(buf, golden) == 0);
}

static void test_no_members(void)
{
    budget_info_t i = example();
    char buf[1024];
    fmt_group_text(buf, sizeof buf, &i, NULL, 0);
    CHECK_STR_HAS(buf, "\nmembers=\nwindows=6012\n");
}

static void test_truncation_returns_needed_length(void)
{
    budget_info_t i = example();
    int32_t pids[] = { 4021, 4022 };
    char buf[20];
    size_t n = fmt_group_text(buf, sizeof buf, &i, pids, 2);
    CHECK_I64((int64_t)n, (int64_t)strlen(golden));
    CHECK_I64((int64_t)strlen(buf), (int64_t)sizeof buf - 1);
    CHECK(strncmp(buf, golden, sizeof buf - 1) == 0);
    /* A zero-size buffer is only measured. */
    CHECK_I64((int64_t)fmt_group_text(NULL, 0, &i, pids, 2), (int64_t)strlen(golden));
    char one[1] = { 'x' };
    CHECK_I64((int64_t)fmt_ctl_line(one, 1, &i), (int64_t)strlen(ctl_want));
    CHECK_I64(one[0], '\0');
    CHECK_I64((int64_t)fmt_group_text(buf, sizeof buf, NULL, pids, 2), 0);
    CHECK_I64(buf[0], '\0');
}

static void test_ctl_line(void)
{
    budget_info_t i = example();
    char buf[256];
    size_t n = fmt_ctl_line(buf, sizeof buf, &i);
    CHECK(strcmp(buf, ctl_want) == 0);
    CHECK_I64((int64_t)n, (int64_t)strlen(ctl_want));
}

static void test_full_length_name(void)
{
    budget_info_t i = example();
    memset(i.cfg.name, 'a', sizeof i.cfg.name);   /* no NUL: never read past 15 */
    char buf[256];
    fmt_ctl_line(buf, sizeof buf, &i);
    CHECK(strncmp(buf, "aaaaaaaaaaaaaaa state=", 22) == 0);
}

static void test_names(void)
{
    CHECK(strcmp(fmt_state_name(BUDGET_ST_ARMED), "armed") == 0);
    CHECK(strcmp(fmt_state_name(BUDGET_ST_CRITICAL), "critical") == 0);
    CHECK(strcmp(fmt_state_name(BUDGET_ST_DEMOTED), "demoted") == 0);
    CHECK(strcmp(fmt_state_name(BUDGET_ST_POLL), "poll") == 0);
    CHECK(strcmp(fmt_state_name(99), "?") == 0);
    CHECK(strcmp(fmt_mode_name(BUDGET_MODE_DEMOTE), "demote") == 0);
    CHECK(strcmp(fmt_mode_name(BUDGET_MODE_SPORADIC), "sporadic") == 0);
    CHECK(strcmp(fmt_mode_name(9), "?") == 0);
    CHECK(strcmp(fmt_bankrupt_name(BUDGET_BANKRUPT_LOG), "log") == 0);
    CHECK(strcmp(fmt_bankrupt_name(BUDGET_BANKRUPT_CANCEL), "cancel") == 0);
    CHECK(strcmp(fmt_bankrupt_name(BUDGET_BANKRUPT_KILL), "kill") == 0);
    CHECK(strcmp(fmt_bankrupt_name(9), "?") == 0);
}

const tt_case_t fmt_cases[] = {
    { "fmt/golden_group_text", test_golden_group_text },
    { "fmt/no_members", test_no_members },
    { "fmt/truncation_returns_needed_length", test_truncation_returns_needed_length },
    { "fmt/ctl_line", test_ctl_line },
    { "fmt/full_length_name", test_full_length_name },
    { "fmt/names", test_names },
    { NULL, NULL },
};
