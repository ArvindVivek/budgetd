/*
 * srv.c - the shared server of scenario S11 (design 6).
 *
 *   srv [-p PRIO] [-c CPU] [--fixed-priority] NAME
 *
 * Registers NAME with name_attach() and serves srv_msg_t requests: spin the
 * requested CPU time, then reply. By default the channel inherits each
 * client's priority, which is the whole point of S11: a hog's work runs on
 * srv's thread, at the hog's priority, outside the hog's own CPU clock.
 * --fixed-priority creates the channel with _NTO_CHF_FIXED_PRIORITY instead,
 * so srv always runs at PRIO.
 *
 * QNX 8.0 APIs (docs/design.md section 8): ChannelCreate,
 * dispatch_create_channel, name_attach, MsgReceive, MsgReply, MsgError,
 * ConnectDetach, ThreadCtl(_NTO_TCTL_RUNMASK), SchedSet, clock_gettime.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#include "srvmsg.h"

/* S11 runs the server at 10, below the loop (20) and the hog (30), so any
 * time it spends at 30 is inherited from the hog. */
#define DEFAULT_PRIO 10
#define DEFAULT_CPU 1

typedef union {
    uint16_t type;
    struct _pulse pulse;
    srv_msg_t req;
    char raw[256];
} srv_recv_t;

static int64_t thread_cpu_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == -1)
        return 0;
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* CPU time, not wall time: if a higher priority preempts srv, the client
 * still gets the full amount of work it asked for. */
static void spin_cpu(int64_t ns)
{
    int64_t end = thread_cpu_ns() + ns;
    while (thread_cpu_ns() < end) {
    }
}

static int int_arg(const char *flag, const char *s, int lo, int hi)
{
    char *end;
    long v = s ? strtol(s, &end, 10) : 0;
    if (!s || end == s || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "srv: %s needs a whole number from %d to %d\n", flag, lo, hi);
        exit(2);
    }
    return (int)v;
}

static void usage(void)
{
    fputs("usage: srv [-p PRIO] [-c CPU] [--fixed-priority] NAME\n"
          "  -p PRIO           srv's own FIFO priority (default 10)\n"
          "  -c CPU            CPU srv runs on (default 1)\n"
          "  --fixed-priority  never take on a client's priority\n",
          stderr);
    exit(2);
}

int main(int argc, char **argv)
{
    int prio = DEFAULT_PRIO, cpu = DEFAULT_CPU, fixed = 0;
    const char *name = NULL;
    for (int i = 1; i < argc; i++) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(argv[i], "-p") == 0) {
            prio = int_arg("-p", v, 1, 62);
            i++;
        } else if (strcmp(argv[i], "-c") == 0) {
            cpu = int_arg("-c", v, 0, 31);
            i++;
        } else if (strcmp(argv[i], "--fixed-priority") == 0) {
            fixed = 1;
        } else if (argv[i][0] != '-' && !name) {
            name = argv[i];
        } else {
            usage();
        }
    }
    if (!name)
        usage();

    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)((uintptr_t)1 << cpu)) == -1) {
        perror("srv: ThreadCtl(_NTO_TCTL_RUNMASK)");
        return 1;
    }
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == -1) {
        perror("srv: SchedSet");
        return 1;
    }

    /* name_attach makes its own channel when dpp is NULL. For
     * --fixed-priority we make the channel so we choose its flags. */
    dispatch_t *dpp = NULL;
    if (fixed) {
        int chid = ChannelCreate(_NTO_CHF_FIXED_PRIORITY | _NTO_CHF_DISCONNECT);
        if (chid == -1) {
            perror("srv: ChannelCreate");
            return 1;
        }
        dpp = dispatch_create_channel(chid, 0);
        if (!dpp) {
            perror("srv: dispatch_create_channel");
            return 1;
        }
    }
    name_attach_t *att = name_attach(dpp, name, 0);
    if (!att) {
        perror("srv: name_attach");
        return 1;
    }
    printf("srv: pid %d serving \"%s\" at priority %d%s\n", (int)getpid(), name, prio,
           fixed ? " (fixed)" : "");
    fflush(stdout);

    for (;;) {
        srv_recv_t msg;
        long rcvid = MsgReceive(att->chid, &msg, sizeof msg, NULL);
        if (rcvid == -1) {
            if (errno == EINTR)
                continue;
            perror("srv: MsgReceive");
            return 1;
        }
        if (rcvid == 0) {
            /* A client went away: drop its server connection. */
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(msg.pulse.scoid);
            continue;
        }
        if (msg.type == _IO_CONNECT) {
            MsgReply(rcvid, EOK, NULL, 0); /* name_open() from a client */
            continue;
        }
        if (msg.type == SRV_MSG_TYPE) {
            int64_t ns = msg.req.work_ns;
            if (ns < 0)
                ns = 0;
            if (ns > SRV_MAX_WORK_NS)
                ns = SRV_MAX_WORK_NS;
            spin_cpu(ns);
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        MsgError(rcvid, ENOSYS);
    }
}
