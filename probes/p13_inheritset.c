/*
 * p13_inheritset.c - probe D13: what lowers a server that is running a
 * message at a client's priority?
 *
 *   p13_inheritset [SERVER_BASE_PRIORITY]     (default 10)
 *
 * The kernel trace of attack x1 (docs/design.md 5.3.4) showed the server
 * running a whole 24 ms message at 30 although every client had been lowered
 * to 5. This probe rebuilds that situation in one process and tries to undo it.
 *
 * Threads: server (FIFO base, CPU 1) spins 300 ms of CPU per message; c1 and
 * c2 (CPU 0, controlled by SchedSet) send; witness (FIFO 20, CPU 1) runs only
 * while the server's active priority is below 20; controller (FIFO 40, CPU 0).
 *
 *   1. c1 at 30 sends; the server serves it at 30.            (witness: no)
 *   2. c1 lowered to 5, alone: does the server follow?
 *   3. c2 (at 5) sends: queued, SEND-blocked behind the busy server.
 *   4. c2 raised to 30, as budgetd's window restore does.      (server boosted?)
 *   5. c2 lowered to 5 again, as budgetd's next poll does.     (server back?)
 *   6. SchedSet(server, 5) on the server itself.               (server back?)
 *
 * After each step: SchedGet and DCMD_PROC_TIDSTATUS (priority, real_priority)
 * of the server thread, and whether the witness ran in the last 3 ms.
 *
 * QNX 8.0 APIs: SchedSet, SchedGet, MsgSend, MsgReceive, MsgReply,
 * ChannelCreate, ConnectAttach, devctl(DCMD_PROC_TIDSTATUS),
 * ThreadCtl(_NTO_TCTL_RUNMASK), pthread_create.
 */
#include "probe.h"

static int chid, srv_tid, c1_tid, c2_tid, server_base = 10, procfd;
static volatile uint64_t progress;
static volatile int c2_go;

static void setup(int cpu, int prio)
{
    probe_pin_self(cpu);
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == -1)
        perror("SchedSet");
}

static void set_prio(int tid, int prio)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, tid, SCHED_SETPRIO, &sp) == -1)
        perror("SchedSet");
}

static void *server(void *a)
{
    (void)a;
    srv_tid = gettid();
    setup(1, server_base);
    for (;;) {
        char buf[16];
        int rcvid = MsgReceive(chid, buf, sizeof buf, NULL);
        if (rcvid <= 0)
            continue;
        int64_t end = probe_clock_ns(CLOCK_THREAD_CPUTIME_ID, NULL) + 300000000LL;
        while (probe_clock_ns(CLOCK_THREAD_CPUTIME_ID, NULL) < end) {
        }
        MsgReply(rcvid, 0, NULL, 0);
    }
    return NULL;
}

static void *client(void *arg)
{
    int which = (int)(intptr_t)arg;
    if (which == 1) {
        c1_tid = gettid();
        setup(0, 30);
    } else {
        c2_tid = gettid();
        setup(0, 5);
        while (!c2_go)
            usleep(1000);
    }
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    char m[4] = "hi";
    MsgSend(coid, m, sizeof m, NULL, 0);
    return NULL;
}

static void *witness(void *a)
{
    (void)a;
    setup(1, 20);
    for (;;)
        progress++;
    return NULL;
}

static int witness_runs(void)
{
    uint64_t a = progress;
    usleep(3000);
    return progress != a;
}

static void show(const char *step);

static void try_set(int tid, int policy, int prio, int cur, const char *step)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    sp.sched_curpriority = cur;
    int r = SchedSet(0, tid, policy, &sp);
    printf("[SchedSet returned %d, errno %d] ", r, r == -1 ? errno : 0);
    show(step);
}

static void show(const char *step)
{
    struct sched_param p;
    memset(&p, 0, sizeof p);
    SchedGet(0, srv_tid, &p);
    procfs_status st;
    memset(&st, 0, sizeof st);
    st.tid = srv_tid;
    int rc = devctl(procfd, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL);
    printf("%-44s SchedGet %2d/%2d  procfs priority %2d real_priority %2d (rc %d)  witness runs: %s\n",
           step, p.sched_priority, p.sched_curpriority, rc == EOK ? st.priority : -1,
           rc == EOK ? st.real_priority : -1, rc, witness_runs() ? "YES" : "no");
    fflush(stdout);
}

int main(int argc, char **argv)
{
    if (argc > 1)
        server_base = atoi(argv[1]);
    setup(0, 40);
    procfd = probe_proc_open(getpid());
    chid = ChannelCreate(0);
    pthread_t t;
    pthread_create(&t, NULL, server, NULL);
    usleep(20000);
    pthread_create(&t, NULL, client, (void *)(intptr_t)2);
    pthread_create(&t, NULL, client, (void *)(intptr_t)1);
    usleep(20000);
    pthread_create(&t, NULL, witness, NULL);
    usleep(20000);
    printf("p13: server base %d, tids srv %d c1 %d c2 %d\n", server_base, srv_tid, c1_tid, c2_tid);
    show("1 c1 (30) is being served");
    set_prio(c1_tid, 5);
    show("2 c1 lowered to 5, alone");
    c2_go = 1;
    usleep(20000);
    show("3 c2 (5) is queued behind");
    set_prio(c2_tid, 30);
    show("4 queued c2 raised to 30 (window restore)");
    set_prio(c2_tid, 5);
    show("5 queued c2 lowered to 5 (poll)");
    set_prio(c1_tid, 5);
    show("5b c1 (served) lowered to 5 again, no change");
    set_prio(srv_tid, 5);
    show("6 SchedSet(server, 5)");
    set_prio(c1_tid, 6);
    show("7 served c1 set to 6");
    set_prio(c1_tid, 5);
    show("8 served c1 set to 5");
    set_prio(c2_tid, 30);
    show("9 queued c2 raised to 30");
    set_prio(c2_tid, 5);
    show("10 queued c2 lowered to 5 (stuck again?)");
    set_prio(c1_tid, 30);
    show("11 served c1 raised to 30");
    set_prio(c1_tid, 5);
    show("12 served c1 lowered to 5");
    try_set(srv_tid, SCHED_FIFO, 5, 0, "13 server FIFO 5");
    try_set(srv_tid, SCHED_RR, 5, 0, "14 server RR 5");
    try_set(srv_tid, SCHED_NOCHANGE, 5, 5, "15 server NOCHANGE prio 5 cur 5");
    try_set(srv_tid, SCHED_SETPRIO, 5, 5, "16 server SETPRIO prio 5 cur 5");
    try_set(srv_tid, SCHED_FIFO, 5, 5, "17 server FIFO prio 5 cur 5");
    try_set(srv_tid, SCHED_FIFO, 25, 0, "18 server FIFO 25");
    try_set(srv_tid, SCHED_FIFO, 5, 0, "19 server FIFO 5 after 25");
    try_set(srv_tid, SCHED_FIFO, 1, 1, "20 server FIFO 1 cur 1");
    return 0;
}
