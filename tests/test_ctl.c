/* test_ctl.c - text commands (conf.h) applied to the core through
 * target/core/ctl.c, over the scripted fake platform: the path both the
 * config file and writes to /dev/budget/ctl take. */
#include "tt.h"
#include "plat_fake.h"
#include "core.h"
#include "conf.h"
#include "ctl.h"

#include <errno.h>
#include <string.h>

static budget_core_t *new_core(void)
{
    fake_init();
    core_opts_t o = fake_opts();
    return core_new(fake_plat(), &o);
}

/* Parse one line and apply it; returns ctl_apply's errno. */
static int run(budget_core_t *c, const char *line)
{
    conf_cmd_t cmd;
    conf_err_t err;
    memset(&cmd, 0, sizeof cmd);
    int rc = conf_parse_line(line, &cmd, &err);
    CHECK_I64(rc, 0);
    if (rc)
        return -1;
    return ctl_apply(c, &cmd);
}

static budget_info_t info_of(budget_core_t *c, const char *name)
{
    budget_info_t i;
    memset(&i, 0, sizeof i);
    CHECK_I64(core_info(c, name, &i), 0);
    return i;
}

static void add_member(int32_t pid)
{
    fake_add_proc(pid, 1, 5000);
    fake_add_thread(pid, 1, 30);
}

static void test_null_and_blank(void)
{
    budget_core_t *c = new_core();
    conf_cmd_t cmd;
    memset(&cmd, 0, sizeof cmd);
    CHECK_I64(ctl_apply(NULL, &cmd), EINVAL);
    CHECK_I64(ctl_apply(c, NULL), EINVAL);
    CHECK_I64(run(c, "   # only a comment"), 0);
    CHECK_I64(core_ngroups(c), 0);
    core_free(c);
}

static void test_create_uses_defaults(void)
{
    budget_core_t *c = new_core();
    CHECK_I64(run(c, "create hungry window=10ms budget=2ms"), 0);
    budget_info_t i = info_of(c, "hungry");
    CHECK_I64(i.cfg.window_ns, MS(10));
    CHECK_I64(i.cfg.budget_ns, MS(2));
    CHECK_I64(i.cfg.bg_prio, CONF_DEFAULT_BG_PRIO);
    CHECK_I64(run(c, "create hungry window=10ms budget=2ms"), EEXIST);
    CHECK_I64(run(c, "create big window=10ms budget=20ms"), EINVAL);   /* budget > window */
    core_free(c);
}

static void test_modify_keeps_unnamed_keys(void)
{
    budget_core_t *c = new_core();
    CHECK_I64(run(c, "create hungry window=20ms budget=2ms bg=4 demote_senders=1"), 0);
    CHECK_I64(run(c, "modify hungry budget=3ms"), 0);
    CHECK_I64(info_of(c, "hungry").cfg.budget_ns, MS(2));   /* applies at the next window */
    fake_advance(MS(20));
    fake_deliver_due(c);
    budget_info_t i = info_of(c, "hungry");
    CHECK_I64(i.cfg.budget_ns, MS(3));
    CHECK_I64(i.cfg.window_ns, MS(20));      /* not on the modify line: kept */
    CHECK_I64(i.cfg.bg_prio, 4);
    CHECK_I64(i.cfg.demote_senders, 1);
    CHECK_I64(run(c, "modify nosuch budget=1ms"), ENOENT);
    CHECK_I64(run(c, "modify hungry budget=30ms"), EINVAL);           /* now > window */
    CHECK_I64(info_of(c, "hungry").cfg.budget_ns, MS(3));             /* unchanged */
    core_free(c);
}

static void test_join_and_leave_in_order(void)
{
    budget_core_t *c = new_core();
    CHECK_I64(run(c, "create hungry window=10ms budget=2ms"), 0);
    add_member(100);
    add_member(101);
    /* 999 does not exist: 100 and 101 join, 102 is never tried. */
    add_member(102);
    CHECK_I64(run(c, "join hungry 100 101 999 102"), ESRCH);
    char g[BUDGET_NAME_MAX + 1];
    CHECK_I64(core_group_of(c, 100, g), 0);
    CHECK(strcmp(g, "hungry") == 0);
    CHECK_I64(core_group_of(c, 101, g), 0);
    CHECK(core_group_of(c, 102, g) != 0);
    CHECK_I64(info_of(c, "hungry").nmembers, 2);

    CHECK_I64(run(c, "leave hungry 101 100"), 0);
    CHECK_I64(info_of(c, "hungry").nmembers, 0);
    CHECK_I64(run(c, "leave hungry 100"), ENOENT);
    core_free(c);
}

static void test_join_server_kind(void)
{
    budget_core_t *c = new_core();
    CHECK_I64(run(c, "create shared window=10ms budget=1ms"), 0);
    add_member(200);
    CHECK_I64(run(c, "join shared 200 server"), 0);
    int32_t pids[4];
    int n = 0;
    CHECK_I64(core_members(c, "shared", pids, 4, &n), 0);
    CHECK_I64(n, 1);
    CHECK_I64(pids[0], 200);
    CHECK(fake_event_has("kind=server") >= 1);
    core_free(c);
}

static void test_delete_and_lock(void)
{
    budget_core_t *c = new_core();
    CHECK_I64(run(c, "create a window=10ms budget=1ms"), 0);
    CHECK_I64(run(c, "create b window=10ms budget=1ms"), 0);
    CHECK_I64(run(c, "delete a"), 0);
    CHECK_I64(run(c, "delete a"), ENOENT);
    CHECK_I64(core_ngroups(c), 1);

    CHECK_I64(run(c, "lock"), 0);
    CHECK(core_locked(c));
    CHECK_I64(run(c, "create c window=10ms budget=1ms"), EBUSY);
    CHECK_I64(run(c, "modify b budget=2ms"), EBUSY);
    CHECK_I64(run(c, "delete b"), EBUSY);
    core_free(c);
}

/* The config file path: conf_parse_text feeding ctl_apply line by line. */
typedef struct { budget_core_t *c; int applied; int rc; } feed_t;

static int feed(void *arg, const conf_cmd_t *cmd, int line)
{
    feed_t *f = arg;
    (void)line;
    f->rc = ctl_apply(f->c, cmd);
    if (f->rc == 0)
        f->applied++;
    return f->rc;
}

static void test_config_file(void)
{
    budget_core_t *c = new_core();
    add_member(100);
    feed_t f = { c, 0, 0 };
    conf_err_t err;
    const char *text =
        "# demo config\n"
        "create hungry window=10ms budget=2ms bg=5\n"
        "\n"
        "join hungry 100\n"
        "lock\n";
    CHECK_I64(conf_parse_text(text, feed, &f, &err), 0);
    CHECK_I64(f.rc, 0);
    CHECK_I64(core_ngroups(c), 1);
    CHECK_I64(info_of(c, "hungry").nmembers, 1);
    CHECK(core_locked(c));
    core_free(c);
}

const tt_case_t ctl_cases[] = {
    { "null_and_blank",           test_null_and_blank },
    { "create_uses_defaults",     test_create_uses_defaults },
    { "modify_keeps_unnamed_keys", test_modify_keeps_unnamed_keys },
    { "join_and_leave_in_order",  test_join_and_leave_in_order },
    { "join_server_kind",         test_join_server_kind },
    { "delete_and_lock",          test_delete_and_lock },
    { "config_file",              test_config_file },
    { NULL, NULL }
};
