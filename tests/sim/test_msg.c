/* test_msg.c - simulated message passing: SEND/REPLY blocking, priority
 * inheritance (following and fixed at receive), fixed_priority channels and
 * a server that goes away. */
#define _POSIX_C_SOURCE 200809L
#include "tt.h"
#include "sim.h"

typedef struct {
    int     chan;
    int64_t work, done_at;
    int     err;
} client_t;

/* Sends one message, then records when the reply came and exits. */
static void client_step(sim_t *s, sim_thread_t *t)
{
    client_t *c = t->arg;
    if (t->phase++ == 0) {
        if (sim_msg_send(s, t, c->chan, c->work) != 0) {
            c->err = 1;
            sim_thread_exit(s, t);
        }
        return;
    }
    c->err = t->send_err;
    c->done_at = s->now;
    sim_thread_exit(s, t);
}

static void spin_forever(sim_t *s, sim_thread_t *t)
{
    sim_spin(s, t, SIM_S(1));
}

static sim_thread_t *client(sim_t *s, int32_t prio, client_t *c)
{
    int32_t pid = sim_proc_new(s, 0, "cli", 1U << 1);
    return sim_thread_new(s, pid, prio, 1U << 1, SIM_TK_PLAIN, client_step, c);
}

static sim_thread_t *server_thread(sim_t *s, int32_t pid)
{
    for (int32_t i = 0; i < s->nlive; i++)
        if (s->th[s->live[i]].pid == pid)
            return &s->th[s->live[i]];
    return NULL;
}

static void test_roundtrip_and_inheritance(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 0);
    CHECK(spid > 0);
    sim_run_until(s, SIM_US(10));
    sim_thread_t *srv = server_thread(s, spid);
    CHECK_I64(srv->state, PLAT_TS_RECEIVE);
    client_t c = { sim_chan_find(s, "srv"), SIM_MS(2), -1, 0 };
    CHECK(c.chan >= 0);
    sim_thread_t *cl = client(s, 30, &c);
    sim_run_until(s, SIM_US(500));
    CHECK_I64(cl->state, PLAT_TS_REPLY);
    CHECK_I64(cl->blocked_pid, spid);
    CHECK_I64(srv->prio, 30);       /* inherits the client's priority */
    CHECK_I64(srv->real_prio, 10);
    sim_run_until(s, SIM_MS(5));
    CHECK_I64(c.err, 0);
    CHECK(c.done_at >= SIM_US(2010) && c.done_at < SIM_MS(3));
    CHECK_I64(srv->prio, 10);       /* back to its own once idle */
    CHECK_I64(srv->state, PLAT_TS_RECEIVE);
    CHECK_I64(sim_chan_find(s, "nope"), -1);
    CHECK_I64(s->errors, 0);
    sim_free(s);
}

static void test_queued_sender_raises_server(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 0);
    sim_run_until(s, SIM_US(10));
    sim_thread_t *srv = server_thread(s, spid);
    int ch = sim_chan_find(s, "srv");
    client_t a = { ch, SIM_MS(3), -1, 0 }, b = { ch, SIM_MS(1), -1, 0 };
    sim_thread_t *ca = client(s, 15, &a);
    sim_run_until(s, SIM_US(100));
    CHECK_I64(srv->prio, 15);
    /* b is on CPU0 so it can run while the server works on CPU1 */
    int32_t pid = sim_proc_new(s, 0, "cli", 1);
    sim_thread_t *cb = sim_thread_new(s, pid, 25, 1, SIM_TK_PLAIN, client_step, &b);
    sim_run_until(s, SIM_US(200));
    CHECK_I64(cb->state, PLAT_TS_SEND);
    CHECK_I64(ca->state, PLAT_TS_REPLY);
    CHECK_I64(srv->prio, 25);       /* max(client, highest SEND-queued) */
    sim_run_until(s, SIM_MS(10));
    /* b is served after a's 3 ms; a, replied first, then waits on CPU1 at 15
     * while the server works for b at 25 */
    CHECK(a.done_at > 0 && b.done_at >= SIM_MS(4));
    CHECK_I64(a.err, 0);
    CHECK_I64(b.err, 0);
    sim_free(s);
}

static void inherit_follow_case(int follow, int32_t want)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    s->inherit_follow = follow;
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 0);
    sim_run_until(s, SIM_US(10));
    sim_thread_t *srv = server_thread(s, spid);
    client_t c = { sim_chan_find(s, "srv"), SIM_MS(5), -1, 0 };
    sim_thread_t *cl = client(s, 30, &c);
    sim_run_until(s, SIM_US(500));
    CHECK_I64(srv->prio, 30);
    sim_set_prio(s, cl, 5, 1);      /* budgetd demotes the REPLY-blocked client */
    sim_run_until(s, SIM_US(600));
    CHECK_I64(cl->prio, 5);
    CHECK_I64(srv->prio, want);
    sim_free(s);
}

static void test_inherit_follow(void)
{
    inherit_follow_case(1, 5);      /* follows the client down, below its own 10 */
    inherit_follow_case(0, 30);     /* fixed at receive time */
}

/* Probe D13 on QNX 8.0: a sender that queues behind a busy server, or is raised
 * while queued, lifts the server to its own priority until the message ends;
 * lowering the sender, the served client or the server does not undo it. */
static void queued_boost_case(int follow, int32_t want_after_lowering)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    s->inherit_follow = follow;
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 0);
    sim_run_until(s, SIM_US(10));
    sim_thread_t *srv = server_thread(s, spid);
    int ch = sim_chan_find(s, "srv");
    client_t a = { ch, SIM_MS(8), -1, 0 }, b = { ch, SIM_MS(1), -1, 0 };
    sim_thread_t *ca = client(s, 30, &a);
    sim_run_until(s, SIM_US(100));
    CHECK_I64(srv->prio, 30);
    sim_set_prio(s, ca, 5, 1);                  /* budgetd lowers the served client */
    sim_run_until(s, SIM_US(200));
    CHECK_I64(srv->prio, 5);                    /* alone, the server follows it down */
    int32_t pid = sim_proc_new(s, 0, "cli", 1);
    sim_thread_t *cb = sim_thread_new(s, pid, 5, 1, SIM_TK_PLAIN, client_step, &b);
    sim_run_until(s, SIM_US(300));
    CHECK_I64(cb->state, PLAT_TS_SEND);
    CHECK_I64(srv->prio, 5);
    sim_set_prio(s, cb, 30, 1);                 /* the window restore */
    sim_run_until(s, SIM_US(400));
    CHECK_I64(srv->prio, 30);
    sim_set_prio(s, cb, 5, 1);                  /* the next poll */
    sim_set_prio(s, ca, 5, 1);
    sim_run_until(s, SIM_US(500));
    CHECK_I64(srv->prio, want_after_lowering);
    sim_run_until(s, SIM_MS(10));               /* the message is over */
    CHECK_I64(srv->prio, 10);                   /* idle again: its own priority */
    sim_free(s);
}

static void test_queued_boost_sticks(void)
{
    queued_boost_case(2, 30);       /* QNX 8.0 */
    queued_boost_case(1, 5);        /* the earlier model: follows the queue */
}

static void test_fixed_channel_no_inheritance(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 1);
    sim_run_until(s, SIM_US(10));
    sim_thread_t *srv = server_thread(s, spid);
    client_t c = { sim_chan_find(s, "srv"), SIM_MS(2), -1, 0 };
    client(s, 30, &c);
    sim_run_until(s, SIM_US(500));
    CHECK_I64(srv->state, PLAT_TS_RUNNING);
    CHECK_I64(srv->prio, 10);
    sim_free(s);
}

static void test_server_inherits_above_spinner(void)
{
    /* the S11 mechanism: a priority-20 thread starves while the server
     * works at an inherited 30, though its own priority is 10 */
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 0);
    sim_run_until(s, SIM_US(10));
    int32_t mid = sim_proc_new(s, 0, "mid", 1U << 1);
    int midx = sim_thread_new(s, mid, 20, 1U << 1, SIM_TK_PLAIN, spin_forever, NULL)->idx;
    client_t c = { sim_chan_find(s, "srv"), SIM_MS(4), -1, 0 };
    client(s, 30, &c);
    int64_t before = s->th[midx].cpu_ns;
    sim_run_until(s, SIM_MS(4));
    CHECK(s->th[midx].cpu_ns - before < SIM_US(100));
    CHECK(server_thread(s, spid)->cpu_ns >= SIM_MS(3));
    sim_free(s);
}

static void test_server_gone(void)
{
    sim_t *s = sim_new(2, 1, SIM_MS(1));
    int32_t spid = sim_server_start(s, "srv", 10, 1U << 1, 0);
    sim_run_until(s, SIM_US(10));
    int ch = sim_chan_find(s, "srv");
    client_t c = { ch, SIM_MS(5), -1, 0 };
    sim_thread_t *cl = client(s, 30, &c);
    sim_run_until(s, SIM_MS(1));
    CHECK_I64(cl->state, PLAT_TS_REPLY);
    sim_proc_kill(s, spid);
    sim_run_until(s, SIM_MS(2));
    CHECK(c.err != 0);              /* the REPLY-blocked send fails */
    CHECK(c.done_at >= SIM_MS(1) && c.done_at < SIM_MS(2));
    CHECK_I64(sim_chan_find(s, "srv"), -1);
    client_t d = { ch, SIM_MS(1), -1, 0 };
    client(s, 30, &d);
    sim_run_until(s, SIM_MS(3));
    CHECK_I64(d.err, 1);            /* ESRCH on a closed channel */
    sim_free(s);
}

const tt_case_t msg_cases[] = {
    { "msg/roundtrip_and_inheritance", test_roundtrip_and_inheritance },
    { "msg/queued_sender_raises_server", test_queued_sender_raises_server },
    { "msg/inherit_follow", test_inherit_follow },
    { "msg/queued_boost_sticks", test_queued_boost_sticks },
    { "msg/fixed_channel_no_inheritance", test_fixed_channel_no_inheritance },
    { "msg/server_inherits_above_spinner", test_server_inherits_above_spinner },
    { "msg/server_gone", test_server_gone },
    { NULL, NULL },
};
