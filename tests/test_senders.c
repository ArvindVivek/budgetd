/* test_senders.c - the IPC flood (design 6, S11) at the core level: a
 * server in group "shared", a hog in group "hungry" that floods it, and a
 * control loop in no group that also talks to the server. Arm (a) needs
 * real inheritance and runs in the simulator; arms (b) and (c) are here. */
#include "tt.h"
#include "plat_fake.h"
#include "core.h"
#include "journal.h"

#include <string.h>

#define SRV  500
#define HOG  100
#define LOOP 900

static int32_t prio(int32_t pid, int32_t tid)
{
    plat_thread_t *t = fake_thread(pid, tid);
    return t ? t->real_prio : -1;
}

static void blocked_on(int32_t pid, int32_t tid, int32_t state, int32_t server)
{
    plat_thread_t *t = fake_thread(pid, tid);
    CHECK(t != NULL);
    if (t) {
        t->state = state;
        t->blocked_pid = server;
    }
}

static void server_state(int32_t state)
{
    plat_thread_t *t = fake_thread(SRV, 1);
    CHECK(t != NULL);
    if (t)
        t->state = state;
}

/* Groups "shared" (server SRV, bg 3) and "hungry" (hog HOG, bg 5). The hog
 * has a SEND-blocked thread 1, a REPLY-blocked thread 2 and a ready thread
 * 3; the loop sends to the server at 40. `first` is the group created first
 * and gap_ns the time until the other one, so their windows can be out of
 * phase. */
static budget_core_t *flood_phased(uint32_t demote_senders, const char *first, int64_t gap_ns)
{
    fake_init();
    core_opts_t o = fake_opts();
    budget_core_t *c = core_new(fake_plat(), &o);
    budget_group_cfg_t s = fake_cfg("shared", MS(10), MS(2), 3);
    s.demote_senders = demote_senders;
    budget_group_cfg_t h = fake_cfg("hungry", MS(10), MS(2), 5);
    int shared_first = strcmp(first, "shared") == 0;
    CHECK_I64(core_create(c, shared_first ? &s : &h), 0);
    fake_advance(gap_ns);
    CHECK_I64(core_create(c, shared_first ? &h : &s), 0);

    fake_add_proc(SRV, 1, 1000);
    fake_add_thread(SRV, 1, 10);
    server_state(PLAT_TS_RECEIVE);   /* idle between messages unless a test says otherwise */
    fake_add_proc(HOG, 1, 2000);
    fake_add_thread(HOG, 1, 30);
    fake_add_thread(HOG, 2, 30);
    fake_add_thread(HOG, 3, 30);
    fake_add_proc(LOOP, 1, 3000);
    fake_add_thread(LOOP, 1, 40);
    blocked_on(HOG, 1, PLAT_TS_SEND, SRV);
    blocked_on(HOG, 2, PLAT_TS_REPLY, SRV);
    blocked_on(LOOP, 1, PLAT_TS_SEND, SRV);

    budget_join_t j = fake_join("shared", SRV, BUDGET_MEMBER_SERVER);
    CHECK_I64(core_join(c, &j), 0);
    j = fake_join("hungry", HOG, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    return c;
}

static budget_core_t *flood(uint32_t demote_senders)
{
    return flood_phased(demote_senders, "shared", 0);
}

/* The server does 2 ms of work for the hog: "shared" runs out. */
static void serve(budget_core_t *c)
{
    fake_burn(SRV, 1, MS(2));
    fake_deliver_due(c);
}

typedef struct {
    int32_t pid, tid;
    char group[16];
} find_t;

static int find(void *arg, const plat_jrec_t *r)
{
    find_t *f = arg;
    if (r->pid == f->pid && r->tid == f->tid) {
        memcpy(f->group, r->group, sizeof f->group);
        return 1;
    }
    return 0;
}

static const char *journal_group(int32_t pid, int32_t tid, find_t *f)
{
    memset(f, 0, sizeof *f);
    f->pid = pid;
    f->tid = tid;
    journal_each(fake_journal_mem(), find, f);
    return f->group;
}

static void test_arm_b_senders_untouched(void)
{
    budget_core_t *c = flood(0);
    serve(c);
    budget_info_t i;
    CHECK_I64(core_info(c, "shared", &i), 0);
    CHECK_I64(i.state, BUDGET_ST_DEMOTED);
    CHECK_I64(prio(SRV, 1), 3);
    CHECK_I64(prio(HOG, 1), 30);               /* still lends 30 to the server */
    CHECK_I64(prio(HOG, 2), 30);
    CHECK_I64(prio(LOOP, 1), 40);
    CHECK_I64(fake_event_has("group=shared event=exhausted used_us=2000 overshoot_us=0 reaction_us=0 threads=1 senders=0"), 1);
    core_free(c);
}

static void test_arm_c_senders_lowered_and_restored(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    CHECK_I64(prio(SRV, 1), 3);
    CHECK_I64(prio(HOG, 1), 3);                /* SEND-blocked on the server */
    CHECK_I64(prio(HOG, 2), 3);                /* REPLY-blocked on the server */
    /* READY, not blocked on the server right now. It is lowered all the
     * same: left at 30 it sends a moment later and lifts the server back up
     * (the m08 race, design 6.1). */
    CHECK_I64(prio(HOG, 3), 3);
    CHECK_I64(prio(LOOP, 1), 40);              /* in no group: never touched */
    CHECK_I64(fake_call_index(FAKE_CALL_PRIO, LOOP, 1, 0), -1);
    CHECK_I64(fake_call_index(FAKE_CALL_JPUT, LOOP, 1, 0), -1);
    CHECK_I64(fake_event_has("group=shared event=exhausted used_us=2000 overshoot_us=0 reaction_us=0 threads=1 senders=3"), 1);
    find_t f;
    CHECK(strcmp(journal_group(HOG, 1, &f), "shared") == 0);
    CHECK(strcmp(journal_group(HOG, 2, &f), "shared") == 0);
    CHECK(strcmp(journal_group(HOG, 3, &f), "shared") == 0);
    CHECK(fake_call_index(FAKE_CALL_JPUT, HOG, 1, 0) < fake_call_index(FAKE_CALL_PRIO, HOG, 1, 0));
    budget_info_t i;
    CHECK_I64(core_info(c, "shared", &i), 0);
    CHECK_I64(i.demotions, 4);
    CHECK_I64(core_info(c, "hungry", &i), 0);
    CHECK_I64(i.state, BUDGET_ST_ARMED);       /* the hog's own group did nothing */
    CHECK_I64(i.demotions, 0);
    /* "shared"'s window puts everything back. */
    fake_run(c, 0, 0, MS(10), MS(10));
    CHECK_I64(prio(SRV, 1), 10);
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(prio(HOG, 2), 30);
    CHECK_I64(prio(HOG, 3), 30);
    CHECK_I64(fake_event_has("group=shared event=window used_us=2000 restored=4"), 1);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

/* The m08 race at the core level: at the instant "shared" runs out, no hog
 * thread is blocked on the server (each was just replied to and is READY).
 * Lowering only blocked senders would lower nobody here. */
static void test_ready_senders_are_lowered_at_exhaustion(void)
{
    budget_core_t *c = flood(1);
    blocked_on(HOG, 1, PLAT_TS_READY, 0);
    blocked_on(HOG, 2, PLAT_TS_READY, 0);
    serve(c);
    CHECK_I64(prio(HOG, 1), 3);
    CHECK_I64(prio(HOG, 2), 3);
    CHECK_I64(prio(HOG, 3), 3);
    CHECK_I64(fake_event_has("threads=1 senders=3"), 1);
    CHECK_I64(fake_event_has("event=escape"), 0);
    core_free(c);
}

static void test_rescan_catches_sender_that_raised_itself(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    CHECK_I64(prio(HOG, 2), 3);
    plat_thread_t *t = fake_thread(HOG, 2);
    t->prio = t->real_prio = 30;               /* setprio while "shared" is lowered (L6) */
    fake_run(c, 0, 0, MS(5), MS(5));
    CHECK_I64(prio(HOG, 2), 3);
    CHECK_I64(fake_event_has("group=shared event=escape pid=100 tid=2 prio=30"), 1);
    fake_run(c, 0, 0, MS(5), MS(5));           /* still restored to what it first had */
    CHECK_I64(prio(HOG, 2), 30);
    core_free(c);
}

/* A process that joins any group while "shared" is exhausted is a possible
 * sender from its first instruction. */
static void test_newcomer_is_lowered_while_server_group_is_exhausted(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    fake_add_proc(200, 1, 5000);
    fake_add_thread(200, 1, 30);
    budget_join_t j = fake_join("hungry", 200, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    CHECK_I64(prio(200, 1), 3);
    find_t f;
    CHECK(strcmp(journal_group(200, 1, &f), "shared") == 0);
    fake_run(c, 0, 0, MS(10), MS(10));
    CHECK_I64(prio(200, 1), 30);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

/* Windows out of phase, "shared" 4 ms ahead. "shared" lowers the hog, then
 * the hog's own group runs out too. At the window of "shared" the hog must
 * stay low, because "hungry" is still exhausted for 4 ms more: the records
 * move to "hungry" (at its bg 5), which restores them at its own window. */
static void test_window_hands_threads_to_the_own_group_still_exhausted(void)
{
    budget_core_t *c = flood_phased(1, "shared", MS(4));
    serve(c);
    CHECK_I64(prio(HOG, 3), 3);
    fake_burn(HOG, 3, MS(2));
    fake_deliver_due(c);
    budget_info_t i;
    CHECK_I64(core_info(c, "hungry", &i), 0);
    CHECK_I64(i.state, BUDGET_ST_DEMOTED);
    fake_advance(MS(6) + 1);                   /* just past the window of "shared" */
    fake_deliver_due(c);
    CHECK_I64(core_info(c, "shared", &i), 0);
    CHECK_I64(i.state, BUDGET_ST_ARMED);
    CHECK_I64(prio(SRV, 1), 10);
    CHECK_I64(prio(HOG, 1), 5);
    CHECK_I64(prio(HOG, 2), 5);
    CHECK_I64(prio(HOG, 3), 5);
    find_t f;
    CHECK(strcmp(journal_group(HOG, 1, &f), "hungry") == 0);
    CHECK_I64(journal_count(fake_journal_mem()), 3);
    CHECK_I64(fake_event_has("group=shared event=window used_us=2000 restored=1"), 1);
    CHECK_I64(fake_event_has("event=escape"), 0);
    fake_advance(MS(4));                       /* the window of "hungry" */
    fake_deliver_due(c);
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(prio(HOG, 2), 30);
    CHECK_I64(prio(HOG, 3), 30);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

/* The other way round, "hungry" 4 ms ahead: its own group lowers the hog
 * first, then "shared" runs out. At the window of "hungry" the hog must not
 * come back to 30 while "shared" is exhausted, or it floods the server at
 * full priority until the next rescan. */
static void test_window_hands_threads_to_the_server_group_still_exhausted(void)
{
    budget_core_t *c = flood_phased(1, "hungry", MS(4));
    fake_burn(HOG, 3, MS(2));
    fake_deliver_due(c);
    CHECK_I64(prio(HOG, 1), 5);
    serve(c);
    CHECK_I64(prio(HOG, 1), 5);                /* "hungry" holds the record */
    fake_advance(MS(6) + 1);                   /* just past the window of "hungry" */
    fake_deliver_due(c);
    budget_info_t i;
    CHECK_I64(core_info(c, "hungry", &i), 0);
    CHECK_I64(i.state, BUDGET_ST_ARMED);
    CHECK_I64(prio(HOG, 1), 3);                /* now held by "shared", at its bg */
    CHECK_I64(prio(HOG, 2), 3);
    CHECK_I64(prio(HOG, 3), 3);
    find_t f;
    CHECK(strcmp(journal_group(HOG, 3, &f), "shared") == 0);
    CHECK_I64(fake_event_has("group=hungry event=window used_us=2000 restored=0"), 1);
    CHECK_I64(fake_event_has("event=escape"), 0);
    fake_advance(MS(4));                       /* the window of "shared" */
    fake_deliver_due(c);
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(prio(HOG, 3), 30);
    CHECK_I64(prio(SRV, 1), 10);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

static void test_sender_lowered_by_own_group_is_left_to_it(void)
{
    budget_core_t *c = flood(1);
    /* The hog runs out first: "hungry" lowers all three of its threads. */
    fake_burn(HOG, 3, MS(2));
    fake_deliver_due(c);
    CHECK_I64(prio(HOG, 1), 5);
    serve(c);
    find_t f;
    CHECK(strcmp(journal_group(HOG, 1, &f), "hungry") == 0);
    /* Already lowered, and "hungry" holds the record that restores it. */
    CHECK_I64(fake_event_has("group=shared event=exhausted used_us=2000 overshoot_us=0 reaction_us=0 threads=1 senders=0"), 1);
    CHECK_I64(prio(HOG, 1), 5);
    fake_run(c, 0, 0, MS(10), MS(10));
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

static void test_no_server_member_no_senders(void)
{
    fake_init();
    core_opts_t o = fake_opts();
    budget_core_t *c = core_new(fake_plat(), &o);
    budget_group_cfg_t s = fake_cfg("shared", MS(10), MS(2), 3);
    s.demote_senders = 1;
    budget_group_cfg_t h = fake_cfg("hungry", MS(10), MS(2), 5);
    CHECK_I64(core_create(c, &s), 0);
    CHECK_I64(core_create(c, &h), 0);
    fake_add_proc(SRV, 1, 1000);
    fake_add_thread(SRV, 1, 10);
    fake_add_proc(HOG, 1, 2000);
    fake_add_thread(HOG, 1, 30);
    blocked_on(HOG, 1, PLAT_TS_SEND, SRV);
    budget_join_t j = fake_join("shared", SRV, BUDGET_MEMBER_PROCESS);   /* not a server */
    CHECK_I64(core_join(c, &j), 0);
    j = fake_join("hungry", HOG, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    serve(c);
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(fake_event_has("senders=0"), 1);
    core_free(c);
}

static void test_delete_restores_senders(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    CHECK_I64(prio(HOG, 1), 3);
    CHECK_I64(core_delete(c, "shared"), 0);
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(prio(HOG, 2), 30);
    CHECK_I64(prio(SRV, 1), 10);
    CHECK_I64(fake_event_has("group=shared event=delete restored=4"), 1);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

/* The server's own threads are lowered after the senders, never before. On
 * QNX 8.0 a server lowered while it serves a message at its client's priority
 * keeps that priority until it replies, even after every client is lowered
 * (SchedGet: priority 5, current priority 30; design 5.3.4). */
static void test_senders_are_lowered_before_the_server(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    int srv = fake_call_index(FAKE_CALL_PRIO, SRV, 1, 0);
    int snd = fake_call_index(FAKE_CALL_PRIO, HOG, 1, 0);
    CHECK(srv >= 0 && snd >= 0);
    CHECK(snd < srv);
    core_free(c);
}

/* Design 6.2. At the window of "shared" a server thread is still in the
 * middle of a message. A sender put back to 30 here and sending within the
 * next tick would, on QNX, raise the busy server to 30 for the rest of the
 * message and budgetd could not lower it again (probe D13). So the senders
 * stay at bg until the server is idle; the server's own threads and
 * everyone else's records are restored as usual. */
static void test_hold_keeps_senders_low_while_the_server_is_busy(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    server_state(PLAT_TS_RUNNING);
    fake_run(c, 0, 0, MS(10), MS(1));           /* the window of "shared" passes */
    CHECK_I64(prio(SRV, 1), 10);                /* the server's own record is restored */
    CHECK_I64(prio(HOG, 1), 3);
    CHECK_I64(prio(HOG, 2), 3);
    CHECK_I64(prio(HOG, 3), 3);
    CHECK_I64(fake_event_has("group=shared event=hold senders=3"), 1);
    CHECK_I64(fake_event_has("group=shared event=window used_us=2000 restored=1"), 1);
    CHECK_I64(journal_count(fake_journal_mem()), 3);
    /* Three more windows with the server still busy: nothing changes. */
    fake_run(c, 0, 0, MS(30), MS(1));
    CHECK_I64(prio(HOG, 1), 3);
    CHECK_I64(prio(HOG, 3), 3);
    CHECK_I64(fake_event_has("event=hold"), 1);   /* one hold, not one per window */
    CHECK_I64(fake_event_has("event=unhold"), 0);
    budget_info_t i;
    CHECK_I64(core_info(c, "shared", &i), 0);
    CHECK_I64(i.state, BUDGET_ST_ARMED);         /* held senders do not make the group exhausted */
    /* A server that is idle for a few ticks is not yet quiet: a flood with
     * gaps would be let go at every gap. */
    server_state(PLAT_TS_RECEIVE);
    fake_run(c, 0, 0, MS(5), MS(1));
    CHECK_I64(prio(HOG, 1), 3);
    server_state(PLAT_TS_RUNNING);              /* a message again: the quiet time starts over */
    fake_run(c, 0, 0, MS(8), MS(1));
    server_state(PLAT_TS_RECEIVE);
    fake_run(c, 0, 0, MS(8), MS(1));
    CHECK_I64(prio(HOG, 1), 3);
    fake_run(c, 0, 0, MS(3), MS(1));            /* a whole window of quiet */
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(prio(HOG, 2), 30);
    CHECK_I64(prio(HOG, 3), 30);
    CHECK_I64(fake_event_has("group=shared event=unhold held_us="), 1);
    CHECK_I64(fake_event_has("restored=3"), 1);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    CHECK_I64(prio(LOOP, 1), 40);
    CHECK_I64(fake_call_index(FAKE_CALL_PRIO, LOOP, 1, 0), -1);
    core_free(c);
}

/* RUNNING, READY and REPLY mean a message in hand; RECEIVE does not. */
static void test_hold_states(void)
{
    int32_t busy[] = { PLAT_TS_RUNNING, PLAT_TS_READY, PLAT_TS_REPLY };
    for (unsigned k = 0; k < sizeof busy / sizeof busy[0]; k++) {
        budget_core_t *c = flood(1);
        serve(c);
        server_state(busy[k]);
        fake_run(c, 0, 0, MS(10), MS(1));
        CHECK_I64(prio(HOG, 1), 3);
        CHECK_I64(fake_event_has("event=hold"), 1);
        core_free(c);
    }
    budget_core_t *c = flood(1);
    serve(c);
    server_state(PLAT_TS_RECEIVE);
    fake_run(c, 0, 0, MS(10), MS(1));
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(fake_event_has("event=hold"), 0);
    core_free(c);
}

/* While the senders are held, a thread that raises itself and a process that
 * joins are caught like during exhaustion. */
static void test_hold_still_catches_escapes_and_newcomers(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    server_state(PLAT_TS_RUNNING);
    fake_run(c, 0, 0, MS(10), MS(1));
    CHECK_I64(prio(HOG, 2), 3);
    plat_thread_t *t = fake_thread(HOG, 2);
    t->prio = t->real_prio = 30;
    fake_run(c, 0, 0, MS(1), MS(1));
    CHECK_I64(prio(HOG, 2), 3);
    CHECK_I64(fake_event_has("group=shared event=escape pid=100 tid=2 prio=30"), 1);
    fake_add_proc(200, 1, 5000);
    fake_add_thread(200, 1, 30);
    budget_join_t j = fake_join("hungry", 200, BUDGET_MEMBER_PROCESS);
    CHECK_I64(core_join(c, &j), 0);
    CHECK_I64(prio(200, 1), 3);
    server_state(PLAT_TS_RECEIVE);
    fake_run(c, 0, 0, MS(12), MS(1));
    CHECK_I64(prio(HOG, 2), 30);
    CHECK_I64(prio(200, 1), 30);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

/* Deleting the group, or a sender leaving, ends the hold for them. */
static void test_hold_ends_with_the_group(void)
{
    budget_core_t *c = flood(1);
    serve(c);
    server_state(PLAT_TS_RUNNING);
    fake_run(c, 0, 0, MS(10), MS(1));
    CHECK_I64(prio(HOG, 1), 3);
    CHECK_I64(core_delete(c, "shared"), 0);
    CHECK_I64(prio(HOG, 1), 30);
    CHECK_I64(prio(HOG, 3), 30);
    CHECK_I64(journal_count(fake_journal_mem()), 0);
    core_free(c);
}

const tt_case_t senders_cases[] = {
    { "senders/arm_b_senders_untouched", test_arm_b_senders_untouched },
    { "senders/arm_c_senders_lowered_and_restored", test_arm_c_senders_lowered_and_restored },
    { "senders/ready_senders_are_lowered_at_exhaustion", test_ready_senders_are_lowered_at_exhaustion },
    { "senders/rescan_catches_sender_that_raised_itself", test_rescan_catches_sender_that_raised_itself },
    { "senders/newcomer_is_lowered_while_server_group_is_exhausted", test_newcomer_is_lowered_while_server_group_is_exhausted },
    { "senders/window_hands_threads_to_the_own_group_still_exhausted", test_window_hands_threads_to_the_own_group_still_exhausted },
    { "senders/window_hands_threads_to_the_server_group_still_exhausted", test_window_hands_threads_to_the_server_group_still_exhausted },
    { "senders/sender_lowered_by_own_group_is_left_to_it", test_sender_lowered_by_own_group_is_left_to_it },
    { "senders/no_server_member_no_senders", test_no_server_member_no_senders },
    { "senders/delete_restores_senders", test_delete_restores_senders },
    { "senders/senders_are_lowered_before_the_server", test_senders_are_lowered_before_the_server },
    { "senders/hold_keeps_senders_low_while_the_server_is_busy", test_hold_keeps_senders_low_while_the_server_is_busy },
    { "senders/hold_states", test_hold_states },
    { "senders/hold_still_catches_escapes_and_newcomers", test_hold_still_catches_escapes_and_newcomers },
    { "senders/hold_ends_with_the_group", test_hold_ends_with_the_group },
    { NULL, NULL },
};
