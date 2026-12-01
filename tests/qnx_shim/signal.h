/*
 * qnx_shim: signal.h. struct sigevent and SIGEV_PULSE_INIT follow the QNX 8.0
 * sigevent.html and SIGEV_PULSE_INIT.html pages; layout details are ours.
 */
#ifndef QNX_SHIM_SIGNAL_H
#define QNX_SHIM_SIGNAL_H

#include <sys/types.h>
#include <time.h>

union sigval {
    int sival_int;
    void *sival_ptr;
};

struct sigevent {
    int sigev_notify;
    union {
        int sigev_signo;
        int sigev_coid;
        int sigev_id;
    };
    union sigval sigev_value;
    short sigev_code;
    short sigev_priority;
};

#define SIGEV_NONE 0
#define SIGEV_SIGNAL 1
#define SIGEV_PULSE 4
#define SIGEV_FLAG_UPDATEABLE 0x2000

/* SIGEV_PULSE_INIT.html: priority of the pulse; INHERIT takes the receiver's. */
#define SIGEV_PULSE_PRIO_INHERIT (-1)

#define SIGEV_PULSE_INIT(__e, __coid, __prio, __code, __val)                     \
    ((__e)->sigev_notify = SIGEV_PULSE, (__e)->sigev_coid = (__coid),            \
     (__e)->sigev_value.sival_ptr = (void *)(__val), (__e)->sigev_code = (__code), \
     (__e)->sigev_priority = (__prio))

/* SIGEV_MAKE_UPDATEABLE.html: lets procnto fill sival_int (e.g. with a pid). */
#define SIGEV_MAKE_UPDATEABLE(__e) ((__e)->sigev_notify |= SIGEV_FLAG_UPDATEABLE)

#define SIGINT 2
#define SIGKILL 9
#define SIGCONT 25 /* QNX value; only the name matters to the shim */
#define SIGALRM 14 /* alarm.html: the default action ends the process */
#define SIGTERM 15
#define SIGCHLD 18

typedef void (*sighandler_t)(int);
#define SIG_IGN ((sighandler_t)1)
#define SIG_DFL ((sighandler_t)0)

int kill(pid_t pid, int sig);
sighandler_t signal(int sig, sighandler_t fn);

#endif
