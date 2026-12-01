/*
 * p3_ipcflood.c - day-1 probe D3: the IPC flood, the attack a CPU cap on the
 * attacker cannot see (Siege's "workflood" finding, docs/research.md 4.2).
 *
 * Four processes, all on CPU 1 except the orchestrator (CPU 0):
 *   server   FIFO 10   one thread: MsgReceive, spin work_us, MsgReply.
 *                      Its channel keeps QNX's default priority inheritance.
 *   flooder  FIFO 30   MsgSend to the server in a tight loop.
 *   loop     FIFO 20   100 Hz control loop, 1 ms of work per period, logs
 *                      wake-up lateness (now - planned release).
 *   orchestrator       runs the phases, samples procfs, prints verdicts.
 *
 * Phases (2 s each):
 *   0 quiet      flooder idle. Baseline loop lateness.
 *   1 flood      nothing done. The server runs at the flooder's 30 on its
 *                behalf, so the loop at 20 starves, while the flooder's own
 *                CPU clock barely moves: a cap on the flooder never fires.
 *   2 demote-srv the server's threads get SchedSet(prio 5). The next message
 *                from the flooder lifts the server back to 30 (inheritance),
 *                so priority != real_priority and the loop still starves.
 *   3 demote-snd the server is restored and the flooder's threads (the
 *                senders) get prio 5. The server now inherits 5; the loop
 *                must meet the pre-registered bound.
 * It also checks that procfs names the server as the flooder's blocked-on
 * process (blocked.connect.pid), which is how budgetd finds senders.
 *
 * Run as root on the QNX guest (2+ vCPUs):   ./p3_ipcflood [work_us]
 *
 * QNX 8.0 APIs (docs/design.md section 8): ChannelCreate, ConnectAttach,
 * MsgSend, MsgReceive, MsgReply, SchedSet, clock_getcpuclockid,
 * clock_nanosleep, devctl(DCMD_PROC_TIDSTATUS), mmap.
 */
#include "probe.h"

#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>

#define NPHASE 4
#define PHASE_NS (2000 * NS_PER_MS)
#define LOOP_PERIOD_NS (10 * NS_PER_MS)
#define LOOP_WORK_NS (1 * NS_PER_MS)
#define SERVER_PRIO 10
#define LOOP_PRIO 20
#define FLOOD_PRIO 30
#define DEMOTE_PRIO 5
/* Pre-registered wake-up bound B for the demo (docs/design.md section 5.3). */
#define BOUND_B_NS 7200000LL

static const char *const phase_name[NPHASE] = { "quiet", "flood", "demote_server", "demote_senders" };

struct shared {
    volatile int phase; /* -1 before start, NPHASE when done */
    volatile int server_chid;
    volatile int64_t phase_start_ns[NPHASE];
    int64_t max_late[NPHASE];
    int64_t ontime[NPHASE];  /* wakes that started and finished inside their period */
    int64_t wakes[NPHASE];
    int64_t carried[NPHASE]; /* first wake of a phase for a release planned before it */
};

static struct shared *sh;

static void server_main(int work_us)
{
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, SERVER_PRIO);
    int chid = ChannelCreate(0); /* default: priority inheritance ON */
    if (chid == -1)
        probe_die("ChannelCreate");
    sh->server_chid = chid;
    for (;;) {
        char msg[16];
        int rcvid = MsgReceive(chid, msg, sizeof msg, NULL);
        if (rcvid <= 0)
            continue; /* pulse or error */
        probe_spin_ns((int64_t)work_us * NS_PER_US);
        MsgReply(rcvid, EOK, NULL, 0);
    }
}

static void flooder_main(pid_t server)
{
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, FLOOD_PRIO);
    while (sh->server_chid <= 0)
        usleep(1000);
    int coid = ConnectAttach(0, server, sh->server_chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1)
        probe_die("ConnectAttach(server)");
    while (sh->phase < 1)
        usleep(1000);
    char msg[16] = "work";
    while (sh->phase < NPHASE)
        MsgSend(coid, msg, sizeof msg, NULL, 0);
    _exit(0);
}

static void loop_main(void)
{
    probe_pin_self(1);
    probe_sched_self(SCHED_FIFO, LOOP_PRIO);
    while (sh->phase < 0)
        usleep(1000);
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    while (sh->phase < NPHASE) {
        next.tv_nsec += LOOP_PERIOD_NS;
        while (next.tv_nsec >= 1000000000L) {
            next.tv_nsec -= 1000000000L;
            next.tv_sec++;
        }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
        int64_t planned = (int64_t)next.tv_sec * 1000000000LL + next.tv_nsec;
        int64_t late = probe_now_ns() - planned;
        int p = sh->phase;
        if (p >= 0 && p < NPHASE) {
            if (planned < sh->phase_start_ns[p]) {
                /* This release belongs to an earlier phase: the loop was
                 * starved there and only now got the CPU. Count it apart, so
                 * one phase's starvation is not charged to the next. */
                sh->carried[p]++;
            } else {
                sh->wakes[p]++;
                if (late > sh->max_late[p])
                    sh->max_late[p] = late;
                if (late + LOOP_WORK_NS <= LOOP_PERIOD_NS)
                    sh->ontime[p]++;
            }
        }
        probe_spin_ns(LOOP_WORK_NS);
        /* If we fell behind, skip missed releases instead of bursting. */
        int64_t now = probe_now_ns();
        if (now - planned > LOOP_PERIOD_NS) {
            next.tv_sec = now / 1000000000LL;
            next.tv_nsec = now % 1000000000LL;
        }
    }
    _exit(0);
}

typedef struct {
    int max_prio;
    int min_real;
    int send_blocked;
    pid_t blocked_pid;
} sample_t;

static int sample_cb(void *arg, const procfs_status *st)
{
    sample_t *s = arg;
    if (st->priority > s->max_prio)
        s->max_prio = st->priority;
    if (st->real_priority < s->min_real)
        s->min_real = st->real_priority;
    if (st->state == STATE_SEND || st->state == STATE_REPLY) {
        s->send_blocked++;
        s->blocked_pid = st->blocked.connect.pid;
    }
    return 0;
}

/* Set every thread of pid to prio, the same walk budgetd does. */
static void set_prio_all(int fd, pid_t pid, int prio)
{
    procfs_status st;
    for (pthread_t tid = 1;; tid = st.tid + 1) {
        memset(&st, 0, sizeof st);
        st.tid = tid;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof st, NULL) != EOK)
            break;
        struct sched_param sp;
        memset(&sp, 0, sizeof sp);
        sp.sched_priority = prio;
        if (SchedSet(pid, (int)st.tid, SCHED_SETPRIO, &sp) == -1)
            fprintf(stderr, "p3: SchedSet(%d, %d) failed: %s\n", (int)pid, (int)st.tid,
                    strerror(errno));
    }
}

static int64_t cpu_ns(pid_t pid)
{
    clockid_t c;
    if (clock_getcpuclockid(pid, &c) != 0)
        return -1;
    return probe_clock_ns(c, NULL);
}

int main(int argc, char **argv)
{
    int work_us = argc > 1 ? atoi(argv[1]) : 2000;
    if (work_us <= 0)
        work_us = 2000;

    sh = mmap(NULL, sizeof *sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    if (sh == MAP_FAILED)
        probe_die("mmap");
    memset(sh, 0, sizeof *sh);
    sh->phase = -1;

    probe_pin_self(0);
    probe_sched_self(SCHED_FIFO, 50);

    pid_t server = fork();
    if (server == 0)
        server_main(work_us);
    pid_t flooder = fork();
    if (flooder == 0)
        flooder_main(server);
    pid_t loop = fork();
    if (loop == 0)
        loop_main();
    if (server == -1 || flooder == -1 || loop == -1)
        probe_die("fork");

    while (sh->server_chid <= 0)
        usleep(1000);
    int sfd = probe_proc_open(server);
    int ffd = probe_proc_open(flooder);
    if (sfd == -1 || ffd == -1)
        probe_die("open /proc/<pid>/ctl");

    sample_t srv[NPHASE], fl[NPHASE];
    int64_t srv_cpu[NPHASE], fl_cpu[NPHASE];
    for (int p = 0; p < NPHASE; p++) {
        srv[p] = (sample_t){ .max_prio = -1, .min_real = 1000 };
        fl[p] = (sample_t){ .max_prio = -1, .min_real = 1000 };
        if (p == 2)
            set_prio_all(sfd, server, DEMOTE_PRIO);
        if (p == 3) {
            set_prio_all(sfd, server, SERVER_PRIO);
            set_prio_all(ffd, flooder, DEMOTE_PRIO);
        }
        int64_t s0 = cpu_ns(server), f0 = cpu_ns(flooder);
        sh->phase_start_ns[p] = probe_now_ns();
        sh->phase = p;
        int64_t end = sh->phase_start_ns[p] + PHASE_NS;
        while (probe_now_ns() < end) {
            usleep(10 * 1000);
            probe_threads(sfd, sample_cb, &srv[p]);
            probe_threads(ffd, sample_cb, &fl[p]);
        }
        srv_cpu[p] = cpu_ns(server) - s0;
        fl_cpu[p] = cpu_ns(flooder) - f0;
    }
    sh->phase = NPHASE;

    /* At least PHASE_NS / LOOP_PERIOD_NS - 1 releases fall inside a phase
     * (the first one can straddle its start). A release is missed when the
     * loop did not wake for it on time, including when it never woke at all
     * (the first version of this probe counted misses only on a wake, so a
     * loop starved for the whole phase showed 0 misses). */
    int64_t expect = PHASE_NS / LOOP_PERIOD_NS - 1;
    int64_t missed[NPHASE];
    for (int p = 0; p < NPHASE; p++) {
        missed[p] = expect - sh->ontime[p];
        if (missed[p] < 0)
            missed[p] = 0;
        probe_result("D3", "phase", "INFO",
                     "phase=%s releases=%lld wakes=%lld ontime=%lld missed=%lld carried_in=%lld "
                     "max_late_ns=%lld server_cpu_ns=%lld flooder_cpu_ns=%lld server_max_prio=%d "
                     "server_min_real=%d",
                     phase_name[p], (long long)expect, (long long)sh->wakes[p],
                     (long long)sh->ontime[p], (long long)missed[p], (long long)sh->carried[p],
                     (long long)sh->max_late[p], (long long)srv_cpu[p], (long long)fl_cpu[p],
                     srv[p].max_prio, srv[p].min_real);
    }

    probe_result("D3", "baseline_clean", missed[0] == 0 ? "PASS" : "FAIL", "missed=%lld",
                 (long long)missed[0]);
    probe_result("D3", "flood_starves_loop", missed[1] > 0 ? "PASS" : "FAIL",
                 "missed=%lld of %lld (PASS means the attack reproduces)", (long long)missed[1],
                 (long long)expect);
    /* The cap on the attacker alone cannot work if its own clock moves less
     * than a budget would allow: flooder CPU under 10% of the server's. */
    probe_result("D3", "attacker_clock_tiny", fl_cpu[1] * 10 < srv_cpu[1] ? "PASS" : "FAIL",
                 "flooder_cpu_ns=%lld server_cpu_ns=%lld", (long long)fl_cpu[1], (long long)srv_cpu[1]);
    /* The relapse is the server running above the demotion priority again.
     * Whether its real_priority stays at the demotion value is reported
     * apart: the design predicted that it would (priority != real_priority). */
    probe_result("D3", "server_demotion_relapses", srv[2].max_prio > DEMOTE_PRIO ? "PASS" : "FAIL",
                 "server_max_prio=%d missed=%lld (PASS means inheritance undid it)",
                 srv[2].max_prio, (long long)missed[2]);
    probe_result("D3", "relapse_keeps_real_priority", "INFO",
                 "server_min_real=%d demote=%d (%s)", srv[2].min_real, DEMOTE_PRIO,
                 srv[2].min_real == DEMOTE_PRIO ? "real_priority stayed low, as predicted"
                                                : "the receive also raised real_priority: prediction wrong");
    probe_result("D3", "blocked_pid_names_server",
                 fl[1].send_blocked > 0 && fl[1].blocked_pid == server ? "PASS" : "FAIL",
                 "samples_blocked=%d blocked_pid=%d server=%d", fl[1].send_blocked,
                 (int)fl[1].blocked_pid, (int)server);
    probe_result("D3", "sender_demotion_fixes",
                 missed[3] == 0 && sh->max_late[3] <= BOUND_B_NS ? "PASS" : "FAIL",
                 "missed=%lld max_late_ns=%lld bound_ns=%lld server_max_prio=%d carried_in=%lld",
                 (long long)missed[3], (long long)sh->max_late[3], (long long)BOUND_B_NS,
                 srv[3].max_prio, (long long)sh->carried[3]);

    kill(flooder, SIGKILL);
    kill(server, SIGKILL);
    kill(loop, SIGKILL);
    waitpid(flooder, NULL, 0);
    waitpid(server, NULL, 0);
    waitpid(loop, NULL, 0);
    return 0;
}
