/*
 * qnx_shim: time.h. Prototypes from the QNX 8.0 lib_ref pages
 * clock_gettime, clock_getres, clock_getcpuclockid, clock_nanosleep,
 * timer_create, timer_settime, timer_gettime, timer_delete.
 */
#ifndef QNX_SHIM_TIME_H
#define QNX_SHIM_TIME_H

#include <sys/types.h>

struct timespec {
    time_t tv_sec;
    long tv_nsec;
};

struct itimerspec {
    struct timespec it_value;
    struct timespec it_interval;
};

struct sigevent;

#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 2
/* timer_create.html and clock_gettime.html: the caller's own CPU-time clocks. */
#define CLOCK_PROCESS_CPUTIME_ID 3
#define CLOCK_THREAD_CPUTIME_ID 4
#define TIMER_ABSTIME 0x80000000

int clock_gettime(clockid_t clk, struct timespec *tp);
int clock_getres(clockid_t clk, struct timespec *res);
/* clock_getcpuclockid.html: returns 0 or an error number (not -1/errno). */
int clock_getcpuclockid(pid_t pid, clockid_t *clock_id);
int clock_nanosleep(clockid_t clk, int flags, const struct timespec *rqtp, struct timespec *rmtp);
int nanosleep(const struct timespec *rqtp, struct timespec *rmtp);

int timer_create(clockid_t clk, struct sigevent *evp, timer_t *timerid);
int timer_settime(timer_t timerid, int flags, const struct itimerspec *value, struct itimerspec *ovalue);
int timer_gettime(timer_t timerid, struct itimerspec *value);
int timer_delete(timer_t timerid);

#endif
