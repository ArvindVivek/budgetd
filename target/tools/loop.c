/*
 * loop.c - the protected control loop (design 5.3 and 7.6).
 *
 *   loop [-p PRIO] [-c CPU] [-T PERIOD] [-e WORK] [-s SECONDS] [-o CSV]
 *
 * A strictly periodic SCHED_FIFO job: release k is at r0 + k*T on
 * CLOCK_MONOTONIC (r0 on a clock tick when T is a whole number of ticks),
 * whether or not job k-1 finished on time, and each job
 * burns WORK of its own CPU time. Rows are kept in memory and written at
 * the end, so file I/O never lands inside the measurement.
 *
 * CSV (design 7.6): seq,release_ns,start_ns,end_ns,delay_ns,response_ns,miss
 *   delay = start - release, response = end - release, miss = response > T.
 *
 * QNX 8.0 APIs (docs/design.md section 8): ThreadCtl(_NTO_TCTL_RUNMASK),
 * SchedSet, clock_gettime, clock_nanosleep.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#define NS_PER_S 1000000000LL

/* Demo loop (design 5.3): FIFO 20 on CPU 1, T = 10 ms, e = 1 ms. */
#define DEFAULT_PRIO 20
#define DEFAULT_CPU 1
#define DEFAULT_T_NS 10000000LL
#define DEFAULT_E_NS 1000000LL
#define DEFAULT_SECONDS 30
/* First release this far after start, so pinning and page faults settle. */
#define SETTLE_NS 100000000LL
/* One hour of 1 ms jobs; longer runs are refused rather than truncated. */
#define MAX_ROWS 3600000LL

typedef struct {
    int64_t release, start, end;
} row_t;

static int64_t now_ns(clockid_t clk)
{
    struct timespec ts;
    clock_gettime(clk, &ts);
    return (int64_t)ts.tv_sec * NS_PER_S + ts.tv_nsec;
}

static int64_t tick_ns(void)
{
    struct timespec res;
    if (clock_getres(CLOCK_MONOTONIC, &res) != 0)
        return 0;
    return (int64_t)res.tv_sec * NS_PER_S + res.tv_nsec;
}

static void spin_cpu(int64_t ns)
{
    int64_t end = now_ns(CLOCK_THREAD_CPUTIME_ID) + ns;
    while (now_ns(CLOCK_THREAD_CPUTIME_ID) < end) {
    }
}

/* "10ms", "500us", "2s": the same units as config files. */
static int parse_dur(const char *s, int64_t *ns)
{
    char *end;
    if (!s)
        return EINVAL;
    long long v = strtoll(s, &end, 10);
    if (end == s || v <= 0)
        return EINVAL;
    if (strcmp(end, "us") == 0)
        *ns = v * 1000LL;
    else if (strcmp(end, "ms") == 0)
        *ns = v * 1000000LL;
    else if (strcmp(end, "s") == 0)
        *ns = v * NS_PER_S;
    else
        return EINVAL;
    return 0;
}

static void usage(void)
{
    fputs("usage: loop [-p PRIO] [-c CPU] [-T PERIOD] [-e WORK] [-s SECONDS] [-o CSV]\n"
          "  -p PRIO     FIFO priority (default 20)\n"
          "  -c CPU      CPU to run on (default 1)\n"
          "  -T PERIOD   time between releases (default 10ms)\n"
          "  -e WORK     CPU time each job uses (default 1ms)\n"
          "  -s SECONDS  how long to run (default 30)\n"
          "  -o CSV      where to write one row per job (default: no file)\n",
          stderr);
    exit(2);
}

static int int_arg(const char *flag, const char *s, int lo, int hi)
{
    char *end;
    long v = s ? strtol(s, &end, 10) : 0;
    if (!s || end == s || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "loop: %s needs a whole number from %d to %d\n", flag, lo, hi);
        exit(2);
    }
    return (int)v;
}

int main(int argc, char **argv)
{
    int prio = DEFAULT_PRIO, cpu = DEFAULT_CPU, seconds = DEFAULT_SECONDS;
    int64_t period = DEFAULT_T_NS, work = DEFAULT_E_NS;
    const char *csv = NULL;
    /* Every option takes a value, so the loop steps two at a time. */
    for (int i = 1; i < argc; i += 2) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(argv[i], "-p") == 0)
            prio = int_arg("-p", v, 1, 62);
        else if (strcmp(argv[i], "-c") == 0)
            cpu = int_arg("-c", v, 0, 31);
        else if (strcmp(argv[i], "-s") == 0)
            seconds = int_arg("-s", v, 1, 3600);
        else if (strcmp(argv[i], "-T") == 0 && parse_dur(v, &period) == 0)
            ;
        else if (strcmp(argv[i], "-e") == 0 && parse_dur(v, &work) == 0)
            ;
        else if (strcmp(argv[i], "-o") == 0 && v)
            csv = v;
        else
            usage();
    }
    if (work >= period) {
        fputs("loop: -e must be shorter than -T\n", stderr);
        return 2;
    }
    int64_t n = (int64_t)seconds * NS_PER_S / period;
    if (n > MAX_ROWS) {
        fprintf(stderr, "loop: %lld jobs is more than %lld; use a longer -T or fewer -s\n",
                (long long)n, MAX_ROWS);
        return 2;
    }
    row_t *rows = calloc((size_t)n, sizeof *rows);
    if (!rows) {
        fputs("loop: out of memory\n", stderr);
        return 1;
    }

    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)((uintptr_t)1 << cpu)) == -1) {
        perror("loop: ThreadCtl(_NTO_TCTL_RUNMASK)");
        return 1;
    }
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == -1) {
        perror("loop: SchedSet");
        return 1;
    }
    printf("loop: pid %d, priority %d, cpu %d, %lld jobs\n", (int)getpid(), prio, cpu,
           (long long)n);
    fflush(stdout);

    /* Releases sit on clock ticks. A sleep ends on the first tick at or
     * after its time, so a first release between two ticks would add the
     * same part of a tick to every start delay, a different part on every
     * run (0.41 to 0.65 ms in three runs on the QNX guest, 2026-11-30), and
     * J0 from one run would not carry over to the next. */
    int64_t tick = tick_ns();
    int64_t r0 = now_ns(CLOCK_MONOTONIC) + SETTLE_NS;
    if (tick > 0 && period % tick == 0)
        r0 = (r0 / tick + 1) * tick;
    for (int64_t k = 0; k < n; k++) {
        int64_t rel = r0 + k * period;
        struct timespec ts;
        ts.tv_sec = (time_t)(rel / NS_PER_S);
        ts.tv_nsec = (long)(rel % NS_PER_S);
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        }
        rows[k].release = rel;
        rows[k].start = now_ns(CLOCK_MONOTONIC);
        spin_cpu(work);
        rows[k].end = now_ns(CLOCK_MONOTONIC);
    }

    int64_t misses = 0, max_delay = 0, max_resp = 0;
    FILE *f = NULL;
    if (csv) {
        f = fopen(csv, "w");
        if (!f) {
            perror(csv);
            return 1;
        }
        fputs("seq,release_ns,start_ns,end_ns,delay_ns,response_ns,miss\n", f);
    }
    for (int64_t k = 0; k < n; k++) {
        int64_t delay = rows[k].start - rows[k].release;
        int64_t resp = rows[k].end - rows[k].release;
        int miss = resp > period;
        misses += miss;
        if (delay > max_delay)
            max_delay = delay;
        if (resp > max_resp)
            max_resp = resp;
        if (f)
            fprintf(f, "%lld,%lld,%lld,%lld,%lld,%lld,%d\n", (long long)k,
                    (long long)rows[k].release, (long long)rows[k].start,
                    (long long)rows[k].end, (long long)delay, (long long)resp, miss);
    }
    if (f && fclose(f) != 0) {
        perror(csv);
        return 1;
    }
    printf("loop: %lld jobs, %lld missed the deadline, longest start delay %lld us, "
           "longest response %lld us\n",
           (long long)n, (long long)misses, (long long)(max_delay / 1000),
           (long long)(max_resp / 1000));
    free(rows);
    return 0;
}
