/* test_group.c - the core state machine (target/core/group.c) over the
 * scripted fake platform. Times follow the design 5.3 demo: W = 10 ms,
 * C = 2 ms, bg = 5, a 1 ms tick and a 0.5 ms reaction cap. */
#include "tt.h"
#include "plat_fake.h"
#include "core.h"
#include "journal.h"

#include <errno.h>
#include <string.h>

#define TOK0 256   /* slot 0, generation 1: the first group's token */

static budget_info_t info_of(budget_core_t *c, const char *name)
{
    budget_info_t i;
    memset(&i, 0, sizeof i);
    CHECK_I64(core_info(c, name, &i), 0);
    return i;
}

static int32_t prio(int32_t pid, int32_t tid)
{
    plat_thread_t *t = fake_thread(pid, tid);
    return t ? t->real_prio : -1;
}

static budget_core_t *new_core(void)
{
    fake_init();
    core_opts_t o = fake_opts();
    return core_new(fake_plat(), &o);
}

/* Group "hungry" (10 ms / 2 ms / bg 5) with member 100: threads 1 and 2 at 30. */
static budget_core_t *setup_cfg(const budget_group_cfg_t *g)
{
    budget_core_t *c = new_core();
    CHECK_I64(core_create(c, g), 0);
    fake_add_proc(100, 1, 5000);
    fake_add_thread(100, 1, 30);
    fake_add_thread(100, 2, 30);
    budget_join_t j = fake_join(g->name, 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    return c;
}

static budget_core_t *setup(void)
{
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    return setup_cfg(&g);
}

static void exhaust(budget_core_t *c)
{
    fake_burn(100, 1, MS(2));
    fake_deliver_due(c);
}

static void test_new_rejects_null(void)
{
    core_opts_t o = fake_opts();
    fake_init();
    CHECK(core_new(NULL, &o) == NULL);
    CHECK(core_new(fake_plat(), NULL) == NULL);
}

static void test_cfg_checks(void)
{
    core_opts_t o = fake_opts();
    budget_group_cfg_t ok = fake_cfg("hungry", MS(10), MS(2), 5), g;
    CHECK_I64(core_check_cfg(&ok, NULL), 0);
    CHECK_I64(core_check_cfg(NULL, NULL), EINVAL);

    g = ok; g.name[0] = '\0';                       CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; memcpy(g.name, "a_b-C9a_b-C9a_b", 16);   CHECK_I64(core_check_cfg(&g, NULL), 0);   /* 15 chars */
    g = ok; memset(g.name, 'a', 16);                 CHECK_I64(core_check_cfg(&g, NULL), EINVAL); /* no NUL */
    g = ok; memcpy(g.name, "a b", 4);                CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; memcpy(g.name, "a/b", 4);                CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.window_ns = BUDGET_WINDOW_MIN_NS; g.budget_ns = MS(1); CHECK_I64(core_check_cfg(&g, NULL), 0);
    g = ok; g.window_ns = BUDGET_WINDOW_MIN_NS - 1; g.budget_ns = MS(1); CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.window_ns = BUDGET_WINDOW_MAX_NS;     CHECK_I64(core_check_cfg(&g, NULL), 0);
    g = ok; g.window_ns = BUDGET_WINDOW_MAX_NS + 1; CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.budget_ns = 0;                        CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.budget_ns = -1;                       CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.budget_ns = MS(10);                   CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.budget_ns = INT64_MAX;                CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.budget_ns = MS(9.999);                CHECK_I64(core_check_cfg(&g, NULL), 0);
    g = ok; g.critical_ns = -1;                     CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.critical_ns = MS(8); g.critical_prio = 40; CHECK_I64(core_check_cfg(&g, NULL), EINVAL); /* C+Bc = W */
    g = ok; g.critical_ns = MS(1); g.critical_prio = 0;  CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.critical_ns = MS(1); g.critical_prio = 40; CHECK_I64(core_check_cfg(&g, NULL), 0);
    g = ok; g.critical_prio = 5;                    CHECK_I64(core_check_cfg(&g, NULL), EINVAL); /* not above bg */
    g = ok; g.critical_prio = 6;                    CHECK_I64(core_check_cfg(&g, NULL), 0);
    g = ok; g.critical_prio = 63;                   CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.critical_prio = -1;                   CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.bg_prio = 0;                          CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.bg_prio = 62;                         CHECK_I64(core_check_cfg(&g, NULL), 0);
    g = ok; g.bg_prio = 63;                         CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.mode = 2;                             CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.mode = 1;                             CHECK_I64(core_check_cfg(&g, NULL), EINVAL); /* was sporadic */
    g = ok; g.bankrupt = 3;                         CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.bankrupt = BUDGET_BANKRUPT_KILL;      CHECK_I64(core_check_cfg(&g, NULL), 0);
    g = ok; g.demote_senders = 2;                   CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    g = ok; g.reserved = 1;                         CHECK_I64(core_check_cfg(&g, NULL), EINVAL);
    /* A2: bg must sit below the protected loop. */
    o.protect_prio = 20;
    g = ok;                                         CHECK_I64(core_check_cfg(&g, &o), 0);
    g = ok; g.bg_prio = 20;                         CHECK_I64(core_check_cfg(&g, &o), EINVAL);
    o.protect_prio = 0;
    g = ok; g.bg_prio = 20;                         CHECK_I64(core_check_cfg(&g, &o), 0);
}

static void test_create_errors(void)
{
    budget_core_t *c = new_core();
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &g), 0);
    CHECK_I64(core_create(c, &g), EEXIST);
    CHECK_I64(core_create(c, NULL), EINVAL);
    budget_group_cfg_t bad = fake_cfg("bad", MS(10), 0, 5);
    CHECK_I64(core_create(c, &bad), EINVAL);
    CHECK_I64(core_delete(c, "hungry"), 0);
    /* 16 groups at 2.5 ms per 100 ms each (25000 ppm) fit; the 17th has no slot. */
    for (int i = 0; i < BUDGET_MAX_GROUPS; i++) {
        char name[16];
        snprintf(name, sizeof name, "g%d", i);
        budget_group_cfg_t s = fake_cfg(name, MS(100), MS(1), 5);
        CHECK_I64(core_create(c, &s), 0);
    }
    CHECK_I64(core_ngroups(c), BUDGET_MAX_GROUPS);
    budget_group_cfg_t s = fake_cfg("g16", MS(100), MS(1), 5);
    CHECK_I64(core_create(c, &s), ENOSPC);
    CHECK_I64(fake_event_has("group=g0 event=create window_us=100000 budget_us=1000 critical_us=0 bg=5"), 1);
    core_free(c);
}

static void test_admission(void)
{
    budget_core_t *c = new_core();
    /* Leak 7.5 ms / 10 ms = 750000 ppm: one fits, two do not. */
    budget_group_cfg_t a = fake_cfg("a", MS(10), MS(6), 5);
    budget_group_cfg_t b = fake_cfg("b", MS(10), MS(6), 5);
    CHECK_I64(core_create(c, &a), 0);
    CHECK_I64(core_create(c, &b), E2BIG);
    CHECK_I64(core_ngroups(c), 1);
    core_free(c);

    /* With a reference loop (1 ms per 10 ms = 100000 ppm): 350000 + 550000
     * + 100000 is exactly 100% and admitted, 650000 is not. */
    fake_init();
    core_opts_t o = fake_opts();
    o.kernel_timer = 0;   /* the arithmetic below is for the default mode, L = C + P + R_cap */
    o.loop.period_ns = MS(10);
    o.loop.work_ns = MS(1);
    o.loop.jitter_ns = MS(0.2);
    c = core_new(fake_plat(), &o);
    a = fake_cfg("a", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &a), 0);
    b = fake_cfg("b", MS(10), MS(5), 5);
    CHECK_I64(core_create(c, &b), E2BIG);
    b.budget_ns = MS(4);
    CHECK_I64(core_create(c, &b), 0);
    /* A modify is checked now, against the others as they will be. */
    b.budget_ns = MS(5);
    CHECK_I64(core_modify(c, &b), E2BIG);
    b.budget_ns = MS(3);
    CHECK_I64(core_modify(c, &b), 0);
    core_free(c);
}

static void test_lock_blocks_commands(void)
{
    budget_core_t *c = setup();
    CHECK_I64(core_locked(c), 0);
    CHECK_I64(core_lock(c), 0);
    CHECK_I64(core_locked(c), 1);
    budget_group_cfg_t g = fake_cfg("other", MS(10), MS(1), 5);
    budget_group_cfg_t h = fake_cfg("hungry", MS(10), MS(1), 5);
    budget_join_t j = fake_join("hungry", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_create(c, &g), EBUSY);
    CHECK_I64(core_modify(c, &h), EBUSY);
    CHECK_I64(core_delete(c, "hungry"), EBUSY);
    CHECK_I64(core_join(c, &j), EBUSY);
    CHECK_I64(core_leave(c, &j), EBUSY);
    /* Reads and enforcement go on. */
    CHECK_I64(info_of(c, "hungry").nmembers, 1);
    exhaust(c);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_DEMOTED);
    core_free(c);
}

static void test_join_errors(void)
{
    budget_core_t *c = setup();
    budget_group_cfg_t big = fake_cfg("big", MS(100), MS(1), 5);
    CHECK_I64(core_create(c, &big), 0);
    budget_join_t j = fake_join("nope", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), ENOENT);
    j = fake_join("big", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), EEXIST);       /* already in "hungry" */
    j = fake_join("big", 4242, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), ESRCH);
    j = fake_join("big", 100, 7);
    CHECK_I64(core_join(c, &j), EINVAL);
    CHECK_I64(core_join(c, NULL), EINVAL);
    for (int i = 0; i < BUDGET_MAX_MEMBERS; i++) {
        fake_add_proc(1000 + i, 1, 1);
        j = fake_join("big", 1000 + i, BUDGET_MEMBER_PROCESS);
        CHECK_I64(core_join(c, &j), 0);
    }
    fake_add_proc(1064, 1, 1);
    j = fake_join("big", 1064, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), ENOSPC);
    CHECK_I64(info_of(c, "big").nmembers, BUDGET_MAX_MEMBERS);
    core_free(c);
}

static void test_timer_create_error_fails_join(void)
{
    budget_core_t *c = new_core();
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &g), 0);
    fake_add_proc(100, 1, 5000);
    fake_timer_error(100, ENOMEM);
    budget_join_t j = fake_join("hungry", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), ENOMEM);
    CHECK_I64(info_of(c, "hungry").nmembers, 0);
    CHECK_I64(fake_event_has("event=join"), 0);
    core_free(c);
}

static void test_leave(void)
{
    budget_core_t *c = setup();
    budget_join_t j = fake_join("nope", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_leave(c, &j), ENOENT);
    j = fake_join("hungry", 101, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_leave(c, &j), ENOENT);
    exhaust(c);
    CHECK_I64(journal_count(fake_journal_mem()), 2);
    j = fake_join("hungry", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_leave(c, &j), 0);
    CHECK_I64(prio(100, 1), 30);
    CHECK_I64(prio(100, 2), 30);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    CHECK_I64(fake_timer_count(), 0);
    CHECK_I64(fake_event_has("event=leave pid=100 restored=2 reason=leave"), 1);
    char name[BUDGET_NAME_MAX + 1];
    CHECK_I64(core_group_of(c, 100, name), ENOENT);
    core_free(c);
}

static void test_delete_restores(void)
{
    budget_core_t *c = setup();
    exhaust(c);
    CHECK_I64(prio(100, 1), 5);
    CHECK_I64(core_delete(c, "nope"), ENOENT);
    CHECK_I64(core_delete(c, "hungry"), 0);
    CHECK_I64(prio(100, 1), 30);
    CHECK_I64(prio(100, 2), 30);
    CHECK_I64(fake_event_has("event=delete restored=2"), 1);
    CHECK_I64(fake_event_has("event=leave"), 0);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    CHECK_I64(fake_timer_count(), 0);
    CHECK_I64(fake_wake_count(BUDGET_PULSE_WINDOW), 0);
    CHECK_I64(fake_wake_count(BUDGET_PULSE_RESCAN), 0);
    CHECK_I64(core_ngroups(c), 0);
    budget_info_t i;
    CHECK_I64(core_info(c, "hungry", &i), ENOENT);
    core_free(c);
}

static void test_exhaust_without_critical(void)
{
    budget_core_t *c = setup();
    CHECK_I64(fake_timer_delta(100), MS(2));
    fake_burn(100, 1, MS(1.5));
    CHECK_I64(fake_deliver_due(c), 0);         /* under C: nothing fires */
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_ARMED);
    fake_burn(100, 1, MS(0.5));
    CHECK_I64(fake_deliver_due(c), 1);
    budget_info_t i = info_of(c, "hungry");
    CHECK_I64(i.state, BUDGET_ST_DEMOTED);
    CHECK_I64(i.exhausted, 1);
    CHECK_I64(i.demotions, 2);
    CHECK_I64(prio(100, 1), 5);
    CHECK_I64(prio(100, 2), 5);
    CHECK_I64(fake_event_has("event=exhausted used_us=2000 overshoot_us=0 reaction_us=0 threads=2 senders=0"), 1);
    CHECK_I64(fake_event_has("event=critical"), 0);
    CHECK_I64(fake_event_has("event=bankrupt"), 0);
    int64_t at = 0;
    CHECK(fake_wake_pending(BUDGET_PULSE_RESCAN, TOK0, &at));
    CHECK_I64(at, fake_now() + MS(1));          /* rescanned on every tick */
    /* A late timer pulse while DEMOTED changes nothing. */
    core_pulse(c, BUDGET_PULSE_EXHAUSTED, fake_timer_cookie(100));
    CHECK_I64(info_of(c, "hungry").demotions, 2);
    core_free(c);
}

static void test_timer_split_over_members(void)
{
    budget_core_t *c = setup();
    fake_add_proc(101, 1, 6000);
    fake_add_thread(101, 1, 30);
    budget_join_t j = fake_join("hungry", 101, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    CHECK_I64(fake_timer_delta(100), MS(1));   /* remaining 2 ms over 2 timers */
    CHECK_I64(fake_timer_delta(101), MS(1));
    fake_burn(100, 1, MS(1));
    CHECK_I64(fake_deliver_due(c), 1);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_ARMED);
    CHECK_I64(fake_timer_delta(100), MS(0.5)); /* remaining 1 ms over 2 */
    CHECK_I64(fake_timer_delta(101), MS(0.5));
    fake_burn(101, 1, MS(0.5));
    fake_burn(100, 1, MS(0.5));
    fake_deliver_due(c);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_DEMOTED);
    CHECK_I64(prio(101, 1), 5);
    CHECK_I64(fake_event_has("threads=3"), 1);
    core_free(c);
}

static budget_group_cfg_t critical_cfg(uint32_t bankrupt)
{
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    g.critical_ns = MS(1);
    g.critical_prio = 40;
    g.bankrupt = bankrupt;
    return g;
}

static budget_core_t *setup_critical(uint32_t bankrupt)
{
    budget_group_cfg_t g = critical_cfg(bankrupt);
    budget_core_t *c = setup_cfg(&g);
    fake_thread(100, 2)->prio = fake_thread(100, 2)->real_prio = 50;   /* the critical thread */
    return c;
}

static void test_critical_path(void)
{
    budget_core_t *c = setup_critical(BUDGET_BANKRUPT_LOG);
    fake_burn(100, 1, MS(2));
    fake_deliver_due(c);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_CRITICAL);
    CHECK_I64(prio(100, 1), 5);
    CHECK_I64(prio(100, 2), 50);               /* at or above critical_prio: spared */
    CHECK_I64(fake_event_has("event=critical used_us=2000"), 1);
    CHECK_I64(fake_timer_delta(100), MS(1));   /* C + Bc - used */
    CHECK_I64(info_of(c, "hungry").exhausted, 0);
    fake_burn(100, 2, MS(1.2));
    fake_deliver_due(c);
    budget_info_t i = info_of(c, "hungry");
    CHECK_I64(i.state, BUDGET_ST_DEMOTED);
    CHECK_I64(prio(100, 2), 5);
    CHECK_I64(i.exhausted, 1);
    CHECK_I64(i.demotions, 2);
    CHECK_I64(i.max_overshoot_ns, MS(0.2));
    CHECK_I64(fake_event_has("event=exhausted used_us=3200 overshoot_us=200 reaction_us=0 threads=1"), 1);
    CHECK_I64(fake_event_has("event=bankrupt used_us=3200 action=log"), 1);
    CHECK(fake_event_index("event=exhausted") < fake_event_index("event=bankrupt"));
    /* The window restores both, each to its own priority. */
    fake_run(c, 0, 0, MS(10), MS(10));
    CHECK_I64(prio(100, 1), 30);
    CHECK_I64(prio(100, 2), 50);
    CHECK_I64(fake_event_has("event=window used_us=3200 restored=2"), 1);
    core_free(c);
}

static void test_bankrupt_cancel(void)
{
    budget_core_t *c = setup_critical(BUDGET_BANKRUPT_CANCEL);
    fake_burn(100, 1, MS(3));                  /* past C + Bc in one step */
    fake_deliver_due(c);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_DEMOTED);
    CHECK_I64(fake_event_has("event=critical"), 1);
    CHECK_I64(fake_event_has("action=cancel"), 1);
    CHECK(fake_event_index("event=critical") < fake_event_index("event=exhausted"));
    fake_run(c, 0, 0, MS(10), MS(10));
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_ARMED);
    /* Bc is now 0: C alone demotes everything, critical threads too. */
    fake_burn(100, 2, MS(2));
    fake_deliver_due(c);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_DEMOTED);
    CHECK_I64(prio(100, 2), 5);
    CHECK_I64(fake_event_has("event=critical"), 1);
    CHECK_I64(fake_event_has("event=bankrupt"), 1);
    CHECK_I64(info_of(c, "hungry").cfg.critical_ns, MS(1));   /* config unchanged */
    core_free(c);
}

static void test_bankrupt_kill(void)
{
    budget_core_t *c = setup_critical(BUDGET_BANKRUPT_KILL);
    fake_burn(100, 2, MS(3));
    fake_deliver_due(c);
    CHECK_I64(fake_event_has("action=kill"), 1);
    CHECK_I64(fake_call_count(FAKE_CALL_KILL), 1);
    CHECK(fake_call_index(FAKE_CALL_KILL, 100, 0, 0) >= 0);
    /* procmgr then reports the death. */
    core_pulse(c, BUDGET_PULSE_PROC, 100);
    CHECK_I64(fake_event_has("event=leave pid=100 restored=0 reason=death"), 1);
    CHECK_I64(info_of(c, "hungry").nmembers, 0);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

static void test_rescan_counts_escapes(void)
{
    budget_core_t *c = setup();
    exhaust(c);
    fake_thread(100, 1)->real_prio = 40;       /* raised itself */
    fake_add_thread(100, 3, 35);               /* born with an explicit priority */
    fake_run(c, 0, 0, MS(5), MS(5));
    budget_info_t i = info_of(c, "hungry");
    CHECK_I64(i.escapes, 2);
    CHECK_I64(i.demotions, 4);
    CHECK_I64(prio(100, 1), 5);
    CHECK_I64(prio(100, 3), 5);
    CHECK_I64(fake_event_has("event=escape pid=100 tid=1 prio=40"), 1);
    CHECK_I64(fake_event_has("event=escape pid=100 tid=3 prio=35"), 1);
    int64_t at = 0;
    CHECK(fake_wake_pending(BUDGET_PULSE_RESCAN, TOK0, &at));
    CHECK_I64(at, fake_now() + MS(1));
    /* Thread 1 keeps its first saved priority; thread 3 goes back to 35. */
    fake_run(c, 0, 0, MS(5), MS(5));
    CHECK_I64(prio(100, 1), 30);
    CHECK_I64(prio(100, 3), 35);
    CHECK_I64(fake_event_has("restored=3"), 1);
    CHECK(!fake_wake_pending(BUDGET_PULSE_RESCAN, TOK0, NULL));
    core_free(c);
}

static void test_window_restore_and_changed(void)
{
    budget_core_t *c = setup();
    exhaust(c);
    /* Changed its own priority while lowered, to below bg so the rescan at
     * W/2 does not count it as an escape and lower it back to bg. */
    fake_thread(100, 2)->real_prio = 3;
    fake_advance(MS(10));
    fake_deliver_due(c);
    CHECK_I64(prio(100, 1), 30);
    CHECK_I64(prio(100, 2), 3);                /* left alone */
    CHECK_I64(fake_event_has("event=window used_us=2000 restored=1 stalled=0 late_us=0 changed=1"), 1);
    budget_info_t i = info_of(c, "hungry");
    CHECK_I64(i.state, BUDGET_ST_ARMED);
    CHECK_I64(i.windows, 1);
    CHECK_I64(i.last_window_ns, MS(2));
    CHECK_I64(i.used_ns, 0);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    CHECK_I64(fake_timer_delta(100), MS(2));
    int64_t at = 0;
    CHECK(fake_wake_pending(BUDGET_PULSE_WINDOW, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(20));
    core_free(c);
}

/* Restoring N lowered threads reads the process's thread list once, not N
 * times (m04 on QNX: 250 threads, 55 ms per window, loop starved). */
static void test_window_restore_reads_the_threads_once(void)
{
    budget_core_t *c = setup();
    for (int32_t t = 3; t <= 14; t++)
        fake_add_thread(100, t, 30);
    exhaust(c);
    for (int32_t t = 1; t <= 14; t++)
        CHECK_I64(prio(100, t), 5);
    int before = fake_threads_reads();
    int before_info = fake_proc_info_reads();
    fake_advance(MS(10));
    fake_deliver_due(c);
    for (int32_t t = 1; t <= 14; t++)
        CHECK_I64(prio(100, t), 30);
    CHECK(fake_threads_reads() - before <= 3);
    /* The restore reads no /proc at all: SchedGet for the thread, the member
     * list for the identity (design 5.3.4). */
    CHECK_I64(fake_proc_info_reads() - before_info, 0);
    CHECK_I64(fake_event_has("restored=14"), 1);
    core_free(c);
}

static void test_window_stall_and_skip_ahead(void)
{
    budget_core_t *c = setup();
    /* The first edge is due at T0+10; budgetd runs again only at T0+35. */
    fake_advance(MS(35));
    CHECK_I64(fake_deliver_due(c), 1);
    CHECK_I64(fake_event_has("stalled=1 late_us=25000"), 1);
    int64_t at = 0;
    CHECK(fake_wake_pending(BUDGET_PULSE_WINDOW, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(40));           /* whole windows skipped, phase kept */
    /* 1.5 ms late (tick + cap) is still not a stall. */
    fake_advance(MS(6.5));
    fake_deliver_due(c);
    CHECK_I64(fake_event_has("stalled=0 late_us=1500"), 1);
    /* A repeat of an edge already handled is ignored. */
    core_pulse(c, BUDGET_PULSE_WINDOW, TOK0);
    CHECK_I64(info_of(c, "hungry").windows, 2);
    core_free(c);
}

static void test_poll_mode(void)
{
    budget_core_t *c = new_core();
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &g), 0);
    fake_add_proc(100, 1, 5000);
    fake_add_thread(100, 1, 30);
    fake_timer_eagain(100, 1);                 /* the clock already has a timer */
    budget_join_t j = fake_join("hungry", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_POLL);
    CHECK_I64(fake_event_has("event=poll pid=100"), 1);
    CHECK(fake_event_index("event=join pid=100") < fake_event_index("event=poll"));
    CHECK_I64(fake_timer_count(), 0);
    int64_t at = 0;
    CHECK(fake_wake_pending(BUDGET_PULSE_POLL, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(1));
    bound_group_t b[2];
    CHECK_I64(core_bound_groups(c, b, 2), 1);
    CHECK_I64(b[0].extra_tick, 1);
    fake_run(c, 100, 1, MS(1), MS(1));
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_POLL);
    CHECK(fake_wake_pending(BUDGET_PULSE_POLL, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(2));
    fake_run(c, 100, 1, MS(1), MS(1));
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_DEMOTED);
    CHECK_I64(prio(100, 1), 5);
    CHECK(!fake_wake_pending(BUDGET_PULSE_POLL, TOK0, NULL));
    fake_run(c, 0, 0, MS(8), MS(8));
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_POLL);
    CHECK(fake_wake_pending(BUDGET_PULSE_POLL, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(11));
    /* The polled member leaves: back to ARMED, polling stops. */
    CHECK_I64(core_leave(c, &j), 0);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_ARMED);
    CHECK(!fake_wake_pending(BUDGET_PULSE_POLL, TOK0, NULL));
    core_free(c);
}

/* The default since 2026-11-30: no kernel CPU-time timer at all, every
 * member's clock is read on every tick. */
/* The exhausted event says how late the poll that found the exhaustion came
 * after the tick it was asked for: the part of the overshoot that is the
 * machine's (a virtual CPU stopped by the host, design 5.3.2). */
static void test_exhausted_reports_the_lateness_of_its_poll(void)
{
    fake_init();
    core_opts_t o = fake_opts();
    o.kernel_timer = 0;
    budget_core_t *c = core_new(fake_plat(), &o);
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &g), 0);
    fake_add_proc(100, 1, 5000);
    fake_add_thread(100, 1, 30);
    budget_join_t j = fake_join("hungry", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    fake_run(c, 100, 1, MS(1), MS(1));
    fake_burn(100, 1, MS(1));
    fake_advance(MS(1) + 400000);               /* the poll comes 0.4 ms after its tick */
    CHECK_I64(fake_deliver_due(c), 1);
    CHECK_I64(fake_event_has("event=exhausted used_us=2000 overshoot_us=0 reaction_us=0 threads=1 senders=0 poll_late_us=400"), 1);
    core_free(c);
}

static void test_poll_every_tick_is_the_default(void)
{
    fake_init();
    core_opts_t o = fake_opts();
    o.kernel_timer = 0;
    budget_core_t *c = core_new(fake_plat(), &o);
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &g), 0);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_ARMED);
    fake_add_proc(100, 1, 5000);
    fake_add_thread(100, 1, 30);
    budget_join_t j = fake_join("hungry", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_POLL);
    CHECK_I64(info_of(c, "hungry").extra_tick, 0);
    CHECK_I64(fake_timer_count(), 0);                    /* no kernel timer was asked for */
    CHECK_I64(fake_event_has("event=poll"), 0);          /* that event means EAGAIN */
    int64_t at = 0;
    CHECK(fake_wake_pending(BUDGET_PULSE_POLL, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(1));
    bound_group_t b[2];
    CHECK_I64(core_bound_groups(c, b, 2), 1);
    CHECK_I64(b[0].extra_tick, 0);
    /* 1 ms used: still running, next poll one tick on. */
    fake_run(c, 100, 1, MS(1), MS(1));
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_POLL);
    CHECK_I64(prio(100, 1), 30);
    CHECK(fake_wake_pending(BUDGET_PULSE_POLL, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(2));
    /* 2 ms used: demoted on this tick, polling stops until the window. */
    fake_run(c, 100, 1, MS(1), MS(1));
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_DEMOTED);
    CHECK_I64(prio(100, 1), 5);
    CHECK(!fake_wake_pending(BUDGET_PULSE_POLL, TOK0, NULL));
    fake_run(c, 0, 0, MS(8), MS(8));
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_POLL);
    CHECK_I64(prio(100, 1), 30);
    CHECK(fake_wake_pending(BUDGET_PULSE_POLL, TOK0, &at));
    CHECK_I64(at, FAKE_T0 + MS(11));
    core_free(c);
}

/* A poll is asked for at the next tick, not one tick after now: on QNX a
 * timer set for "a little past a tick, plus one tick" expires two ticks on. */
static void test_poll_wakes_on_the_next_tick(void)
{
    fake_init();
    core_opts_t o = fake_opts();
    o.kernel_timer = 0;
    budget_core_t *c = core_new(fake_plat(), &o);
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &g), 0);
    fake_add_proc(100, 1, 5000);
    fake_add_thread(100, 1, 30);
    fake_run(c, 0, 0, MS(0.3), MS(0.3));                 /* 0.3 ms past a tick */
    budget_join_t j = fake_join("hungry", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    int64_t at = 0;
    CHECK(fake_wake_pending(BUDGET_PULSE_POLL, TOK0, &at));
    CHECK_I64(at % MS(1), 0);
    CHECK(at - (FAKE_T0 + MS(0.3)) <= MS(1));
    CHECK(at > FAKE_T0 + MS(0.3));
    core_free(c);
}

static void test_child_auto_join(void)
{
    budget_core_t *c = setup();
    fake_add_proc(200, 100, 7000);
    fake_add_thread(200, 1, 30);
    core_pulse(c, BUDGET_PULSE_PROC, 200);
    CHECK_I64(fake_event_has("event=join pid=200 kind=child"), 1);
    char name[BUDGET_NAME_MAX + 1];
    CHECK_I64(core_group_of(c, 200, name), 0);
    CHECK(strcmp(name, "hungry") == 0);
    CHECK_I64(prio(200, 1), 30);               /* ARMED: nothing lowered */
    /* A process whose parent is in no group is not touched. */
    fake_add_proc(300, 1, 8000);
    core_pulse(c, BUDGET_PULSE_PROC, 300);
    CHECK_I64(core_group_of(c, 300, name), ENOENT);
    /* A pulse for a member that is still alive changes nothing. */
    core_pulse(c, BUDGET_PULSE_PROC, 200);
    CHECK_I64(info_of(c, "hungry").nmembers, 2);
    core_free(c);
}

static void test_child_of_demoted_group_lowered_at_once(void)
{
    budget_core_t *c = setup();
    exhaust(c);
    fake_add_proc(201, 100, 7000);
    fake_add_thread(201, 1, 30);
    core_pulse(c, BUDGET_PULSE_PROC, 201);
    CHECK_I64(prio(201, 1), 5);
    /* The same holds for a joined process. */
    fake_add_proc(101, 1, 6000);
    fake_add_thread(101, 1, 30);
    budget_join_t j = fake_join("hungry", 101, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    CHECK_I64(prio(101, 1), 5);
    fake_run(c, 0, 0, MS(10), MS(10));
    CHECK_I64(prio(201, 1), 30);
    CHECK_I64(prio(101, 1), 30);
    core_free(c);
}

static void test_death_and_reuse(void)
{
    budget_core_t *c = setup();
    fake_add_proc(101, 1, 6000);
    fake_add_thread(101, 1, 30);
    budget_join_t j = fake_join("hungry", 101, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    exhaust(c);
    CHECK_I64(journal_count(fake_journal_mem()), 3);
    fake_exit_proc(100);
    core_pulse(c, BUDGET_PULSE_PROC, 100);
    CHECK_I64(fake_event_has("event=leave pid=100 restored=0 reason=death"), 1);
    CHECK_I64(journal_count(fake_journal_mem()), 1);
    CHECK_I64(fake_timer_count(), 1);
    /* Its CPU still counts in this window. */
    CHECK_I64(info_of(c, "hungry").used_ns, MS(2));
    fake_reuse_pid(101, 1, 9999);
    fake_add_thread(101, 1, 5);
    core_pulse(c, BUDGET_PULSE_PROC, 101);
    CHECK_I64(fake_event_has("event=leave pid=101 restored=0 reason=reuse"), 1);
    CHECK_I64(info_of(c, "hungry").nmembers, 0);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    CHECK_I64(prio(101, 1), 5);                /* the new process is never touched */
    core_free(c);
}

static void test_threads_esrch_counts_as_death(void)
{
    budget_core_t *c = setup();
    fake_threads_error(100, ESRCH);
    exhaust(c);
    CHECK_I64(fake_event_has("event=leave pid=100 restored=0 reason=death"), 1);
    CHECK_I64(info_of(c, "hungry").nmembers, 0);
    core_free(c);
}

static void test_journal_written_before_set_prio(void)
{
    budget_core_t *c = setup();
    exhaust(c);
    for (int32_t tid = 1; tid <= 2; tid++) {
        int put = fake_call_index(FAKE_CALL_JPUT, 100, tid, 0);
        int set = fake_call_index(FAKE_CALL_PRIO, 100, tid, 0);
        CHECK(put >= 0 && set >= 0);
        CHECK(put < set);
        const fake_call_t *k = fake_call(put);
        if (k) {
            CHECK_I64(k->a, 30);   /* saved */
            CHECK_I64(k->b, 5);    /* bg */
        }
    }
    core_free(c);
}

static void test_journal_full_skips_thread(void)
{
    budget_core_t *c = setup();
    fake_journal_slots(1);
    exhaust(c);
    CHECK_I64(prio(100, 1), 5);
    CHECK_I64(prio(100, 2), 30);               /* fails closed: no record, no demotion */
    CHECK_I64(info_of(c, "hungry").demotions, 1);
    CHECK_I64(fake_event_has("threads=1"), 1);
    CHECK_I64(fake_call_count(FAKE_CALL_PRIO), 1);
    core_free(c);
}

static void test_set_prio_failure_drops_record(void)
{
    budget_core_t *c = setup();
    fake_set_prio_error(2, EPERM);
    exhaust(c);
    CHECK_I64(prio(100, 2), 30);
    CHECK_I64(journal_count(fake_journal_mem()), 1);
    CHECK_I64(info_of(c, "hungry").demotions, 1);
    core_free(c);
}

static void put_rec(int32_t pid, int32_t tid, int32_t saved, uint64_t start)
{
    plat_jrec_t r;
    memset(&r, 0, sizeof r);
    r.pid = pid;
    r.tid = tid;
    r.saved_prio = saved;
    r.bg_prio = 5;
    r.proc_start_ns = start;
    memcpy(r.group, "hungry", 7);
    CHECK_I64(journal_put(fake_journal_mem(), &r), 0);
}

static void test_replay_at_start(void)
{
    budget_core_t *c = new_core();
    fake_add_proc(100, 1, 5000);
    fake_add_thread(100, 1, 5);
    fake_add_thread(100, 2, 9);
    fake_add_proc(101, 1, 7000);
    fake_add_thread(101, 1, 5);
    put_rec(100, 1, 30, 5000);   /* matches: restored */
    put_rec(100, 2, 30, 5000);   /* changed its priority since: skipped */
    put_rec(101, 1, 30, 1234);   /* pid reused: skipped */
    put_rec(102, 1, 30, 5000);   /* process gone: skipped */
    put_rec(100, 3, 30, 5000);   /* thread gone: skipped */
    CHECK_I64(core_start(c), 0);
    CHECK_I64(prio(100, 1), 30);
    CHECK_I64(prio(100, 2), 9);
    CHECK_I64(prio(101, 1), 5);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    CHECK_I64(fake_event_has("group=- event=replay restored=1 skipped=4"), 1);
    core_free(c);
}

static void test_stale_tokens_and_cookies(void)
{
    budget_core_t *c = setup();
    int32_t old_cookie = fake_timer_cookie(100);
    CHECK_I64(core_delete(c, "hungry"), 0);
    budget_group_cfg_t g = fake_cfg("again", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &g), 0);          /* same slot, next generation */
    budget_join_t j = fake_join("again", 100, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    CHECK(fake_timer_cookie(100) != old_cookie);
    fake_advance(MS(10));
    CHECK_I64(core_pulse(c, BUDGET_PULSE_WINDOW, TOK0), 0);
    CHECK_I64(core_pulse(c, BUDGET_PULSE_RESCAN, TOK0), 0);
    CHECK_I64(core_pulse(c, BUDGET_PULSE_POLL, TOK0), 0);
    CHECK_I64(core_pulse(c, BUDGET_PULSE_WINDOW, -1), 0);
    CHECK_I64(core_pulse(c, BUDGET_PULSE_WINDOW, 0x7f), 0);
    CHECK_I64(core_pulse(c, 99, TOK0), 0);
    CHECK_I64(info_of(c, "again").windows, 0);
    CHECK_I64(core_pulse(c, BUDGET_PULSE_WINDOW, 2 << 8), 0);
    CHECK_I64(info_of(c, "again").windows, 1);
    fake_burn(100, 1, MS(2));
    CHECK_I64(core_pulse(c, BUDGET_PULSE_EXHAUSTED, old_cookie), 0);
    CHECK_I64(info_of(c, "again").state, BUDGET_ST_ARMED);
    core_pulse(c, BUDGET_PULSE_EXHAUSTED, fake_timer_cookie(100));
    CHECK_I64(info_of(c, "again").state, BUDGET_ST_DEMOTED);
    core_free(c);
}

static void test_reaction_breach(void)
{
    budget_core_t *c = setup();
    fake_set_prio_cost(MS(0.3));               /* two SchedSets: 0.6 ms > 0.5 ms cap */
    exhaust(c);
    CHECK_I64(fake_event_has("event=breach what=reaction reaction_us=600 cap_us=500"), 1);
    CHECK_I64(fake_event_has("reaction_us=600 threads=2"), 1);
    CHECK_I64(info_of(c, "hungry").max_reaction_ns, MS(0.6));
    core_free(c);

    c = setup();
    fake_set_prio_cost(MS(0.2));
    exhaust(c);
    CHECK_I64(fake_event_has("event=breach"), 0);
    CHECK_I64(info_of(c, "hungry").max_reaction_ns, MS(0.4));
    core_free(c);
}

static void test_info_counters(void)
{
    budget_core_t *c = setup();
    fake_add_proc(101, 1, 6000);
    fake_add_thread(101, 1, 30);
    budget_join_t j = fake_join("hungry", 101, BUDGET_MEMBER_SERVER);
    CHECK_I64(core_join(c, &j), 0);
    CHECK_I64(fake_event_has("event=join pid=101 kind=server"), 1);
    fake_burn(100, 1, MS(2.5));                /* one jump: 0.5 ms over */
    fake_deliver_due(c);
    fake_run(c, 0, 0, MS(10), MS(10));
    fake_burn(100, 2, MS(2));
    fake_deliver_due(c);
    fake_run(c, 0, 0, MS(10), MS(10));
    fake_burn(100, 1, MS(0.7));
    budget_info_t i = info_of(c, "hungry");
    CHECK_I64(i.windows, 2);
    CHECK_I64(i.exhausted, 2);
    CHECK_I64(i.demotions, 6);
    CHECK_I64(i.max_overshoot_ns, MS(0.5));
    CHECK_I64(i.last_window_ns, MS(2));
    CHECK_I64(i.used_ns, MS(0.7));             /* live, not at the last edge */
    CHECK_I64(i.nmembers, 2);
    CHECK(strcmp(i.cfg.name, "hungry") == 0);
    budget_info_t a;
    CHECK_I64(core_info_at(c, 0, &a), 0);
    CHECK_I64(a.windows, 2);
    CHECK_I64(core_info_at(c, 1, &a), ENOENT);
    CHECK_I64(core_info_at(c, -1, &a), ENOENT);
    int32_t pids[4];
    int n = 0;
    CHECK_I64(core_members(c, "hungry", pids, 4, &n), 0);
    CHECK_I64(n, 2);
    CHECK_I64(pids[0], 100);
    CHECK_I64(pids[1], 101);
    CHECK_I64(core_members(c, "hungry", pids, 1, &n), 0);
    CHECK_I64(n, 2);
    CHECK_I64(core_members(c, "nope", pids, 4, &n), ENOENT);
    char name[BUDGET_NAME_MAX + 1];
    CHECK_I64(core_group_of(c, 777, name), ENOENT);
    core_free(c);
}

static void test_modify_applies_at_window(void)
{
    budget_core_t *c = setup();
    budget_group_cfg_t g = fake_cfg("hungry", MS(10), MS(3), 5);
    CHECK_I64(core_modify(c, &g), 0);
    CHECK_I64(info_of(c, "hungry").cfg.budget_ns, MS(2));
    fake_burn(100, 1, MS(2));
    fake_deliver_due(c);
    CHECK_I64(info_of(c, "hungry").state, BUDGET_ST_DEMOTED);  /* old C still rules */
    fake_run(c, 0, 0, MS(10), MS(10));
    CHECK_I64(info_of(c, "hungry").cfg.budget_ns, MS(3));
    CHECK_I64(fake_timer_delta(100), MS(3));
    budget_group_cfg_t bad = fake_cfg("nope", MS(10), MS(3), 5);
    CHECK_I64(core_modify(c, &bad), ENOENT);
    bad = fake_cfg("hungry", MS(10), MS(10), 5);
    CHECK_I64(core_modify(c, &bad), EINVAL);
    bad = fake_cfg("hungry", MS(10), MS(2), 5);
    bad.mode = 1;   /* no mode but demote (0) exists */
    CHECK_I64(core_modify(c, &bad), EINVAL);
    CHECK_I64(core_modify(c, NULL), EINVAL);
    core_free(c);
}

const tt_case_t group_cases[] = {
    { "group/new_rejects_null", test_new_rejects_null },
    { "group/cfg_checks", test_cfg_checks },
    { "group/create_errors", test_create_errors },
    { "group/admission", test_admission },
    { "group/lock_blocks_commands", test_lock_blocks_commands },
    { "group/join_errors", test_join_errors },
    { "group/timer_create_error_fails_join", test_timer_create_error_fails_join },
    { "group/leave", test_leave },
    { "group/delete_restores", test_delete_restores },
    { "group/exhaust_without_critical", test_exhaust_without_critical },
    { "group/timer_split_over_members", test_timer_split_over_members },
    { "group/critical_path", test_critical_path },
    { "group/bankrupt_cancel", test_bankrupt_cancel },
    { "group/bankrupt_kill", test_bankrupt_kill },
    { "group/rescan_counts_escapes", test_rescan_counts_escapes },
    { "group/window_restore_and_changed", test_window_restore_and_changed },
    { "group/window_restore_reads_the_threads_once", test_window_restore_reads_the_threads_once },
    { "group/window_stall_and_skip_ahead", test_window_stall_and_skip_ahead },
    { "group/poll_mode", test_poll_mode },
    { "group/poll_every_tick_is_the_default", test_poll_every_tick_is_the_default },
    { "group/exhausted_reports_the_lateness_of_its_poll", test_exhausted_reports_the_lateness_of_its_poll },
    { "group/poll_wakes_on_the_next_tick", test_poll_wakes_on_the_next_tick },
    { "group/child_auto_join", test_child_auto_join },
    { "group/child_of_demoted_group_lowered_at_once", test_child_of_demoted_group_lowered_at_once },
    { "group/death_and_reuse", test_death_and_reuse },
    { "group/threads_esrch_counts_as_death", test_threads_esrch_counts_as_death },
    { "group/journal_written_before_set_prio", test_journal_written_before_set_prio },
    { "group/journal_full_skips_thread", test_journal_full_skips_thread },
    { "group/set_prio_failure_drops_record", test_set_prio_failure_drops_record },
    { "group/replay_at_start", test_replay_at_start },
    { "group/stale_tokens_and_cookies", test_stale_tokens_and_cookies },
    { "group/reaction_breach", test_reaction_breach },
    { "group/info_counters", test_info_counters },
    { "group/modify_applies_at_window", test_modify_applies_at_window },
    { NULL, NULL },
};
