/*
 * canary.c - measures the guest's own timing noise next to every run.
 *
 *   canary [-p PRIO] [-c CPU] [-s SECONDS] [-b BUCKET] [-o CSV]
 *
 * One SCHED_FIFO thread at priority 63 (above the loop, every hog and
 * budgetd) on the loop's CPU. It wakes on every clock tick, does no work,
 * and records how much longer than one tick each wake came after the last. Nothing in a capped group can delay it and
 * budgetd never touches it, so its lateness is what the guest itself adds:
 * the kernel's wake-up path, interrupts, and above all the host taking the
 * virtual CPU away (design 5.4, leak L11). A late loop release in a bucket
 * where the canary was late too was delayed by the machine, not by a hog.
 *
 * It costs the loop's CPU a few microseconds per tick. It runs in S0 as
 * well, so that cost is inside J0.
 *
 * CSV, one row per BUCKET (default 10 ms, lined up with CLOCK_MONOTONIC so
 * rows can be matched to loop.csv by time):
 *   bucket_start_ns,wakes,max_late_ns,skipped_ticks
 * skipped_ticks counts ticks the canary slept through because it woke more
 * than a tick late.
 *
 * QNX 8.0 APIs (docs/design.md section 8): ThreadCtl(_NTO_TCTL_RUNMASK),
 * SchedSet, clock_getres, clock_gettime, clock_nanosleep.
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
#define DEFAULT_PRIO 63
#define DEFAULT_CPU 1
#define DEFAULT_SECONDS 30
#define DEFAULT_BUCKET_NS 10000000LL
#define MAX_ROWS 3600000LL

typedef struct {
    int64_t start;
    int64_t max_late;
    int32_t wakes;
    int32_t skipped;
} row_t;

static int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * NS_PER_S + ts.tv_nsec;
}

static int int_arg(const char *flag, const char *s, int lo, int hi)
{
    char *end;
    long v = s ? strtol(s, &end, 10) : 0;
    if (!s || end == s || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "canary: %s needs a whole number from %d to %d\n", flag, lo, hi);
        exit(2);
    }
    return (int)v;
}

static void usage(void)
{
    fputs("usage: canary [-p PRIO] [-c CPU] [-s SECONDS] [-b BUCKET_MS] [-o CSV]\n"
          "  -p PRIO       FIFO priority (default 63)\n"
          "  -c CPU        CPU to watch (default 1, the loop's)\n"
          "  -s SECONDS    how long to run (default 30)\n"
          "  -b BUCKET_MS  CSV row length in ms (default 10)\n"
          "  -o CSV        write bucket_start_ns,wakes,max_late_ns,skipped_ticks rows\n",
          stderr);
    exit(2);
}

int main(int argc, char **argv)
{
    int prio = DEFAULT_PRIO, cpu = DEFAULT_CPU, seconds = DEFAULT_SECONDS;
    int64_t bucket = DEFAULT_BUCKET_NS;
    const char *csv = NULL;
    for (int i = 1; i < argc; i += 2) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(argv[i], "-p") == 0)
            prio = int_arg("-p", v, 1, 63);
        else if (strcmp(argv[i], "-c") == 0)
            cpu = int_arg("-c", v, 0, 31);
        else if (strcmp(argv[i], "-s") == 0)
            seconds = int_arg("-s", v, 1, 3600);
        else if (strcmp(argv[i], "-b") == 0)
            bucket = (int64_t)int_arg("-b", v, 1, 1000) * 1000000LL;
        else if (strcmp(argv[i], "-o") == 0 && v)
            csv = v;
        else
            usage();
    }

    struct timespec res;
    if (clock_getres(CLOCK_MONOTONIC, &res) != 0) {
        perror("canary: clock_getres");
        return 1;
    }
    int64_t tick = (int64_t)res.tv_sec * NS_PER_S + res.tv_nsec;
    if (tick <= 0 || bucket % tick != 0) {
        fprintf(stderr, "canary: the bucket must be a whole number of %lld ns ticks\n",
                (long long)tick);
        return 2;
    }
    int64_t nrows = (int64_t)seconds * NS_PER_S / bucket + 2;
    if (nrows > MAX_ROWS) {
        fputs("canary: too many rows; use a longer -b or fewer -s\n", stderr);
        return 2;
    }
    row_t *rows = calloc((size_t)nrows, sizeof *rows);
    if (!rows) {
        fputs("canary: out of memory\n", stderr);
        return 1;
    }

    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void *)((uintptr_t)1 << cpu)) == -1) {
        perror("canary: ThreadCtl(_NTO_TCTL_RUNMASK)");
        return 1;
    }
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    if (SchedSet(0, 0, SCHED_FIFO, &sp) == -1) {
        perror("canary: SchedSet");
        return 1;
    }
    printf("canary: pid %d, priority %d, cpu %d, tick %lld ns, %d s\n", (int)getpid(), prio, cpu,
           (long long)tick, seconds);
    fflush(stdout);

    int64_t t0 = (now_ns() / bucket + 2) * bucket; /* first bucket starts here */
    int64_t end = t0 + (int64_t)seconds * NS_PER_S;
    int64_t total = 0, max_late = 0, over_half = 0, over_tick = 0, skipped = 0;
    /* The canary sleeps to a point half a tick after its last wake, which
     * the next clock tick serves, whatever the tick's phase is. (Sleeping to
     * multiples of the tick, as an earlier version did, is served at the tick
     * or one tick later depending on where the kernel's ticks fall, which is
     * boot-dependent: probe D8, design 5.3.2.) Lateness is how much longer
     * than one tick this wake came after the one before. */
    int64_t prev = 0;
    int64_t next = t0;
    for (;;) {
        struct timespec ts;
        ts.tv_sec = (time_t)(next / NS_PER_S);
        ts.tv_nsec = (long)(next % NS_PER_S);
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        }
        int64_t now = now_ns();
        if (now >= end)
            break;
        next = now + tick / 2;
        int64_t gap = prev ? now - prev : tick;
        prev = now;
        int64_t late = gap > tick ? gap - tick : 0;
        row_t *r = &rows[(now - t0) / bucket];
        if (r->wakes == 0)
            r->start = t0 + (now - t0) / bucket * bucket;
        r->wakes++;
        if (late > r->max_late)
            r->max_late = late;
        total++;
        if (late > max_late)
            max_late = late;
        if (late > tick / 2)
            over_half++;
        if (late > tick)
            over_tick++;
        /* More than a tick late: the ticks in between are gone. */
        int64_t miss = late / tick;
        if (miss > 0) {
            r->skipped += (int32_t)miss;
            skipped += miss;
        }
    }

    if (csv) {
        FILE *f = fopen(csv, "w");
        if (!f) {
            perror(csv);
            return 1;
        }
        fputs("bucket_start_ns,wakes,max_late_ns,skipped_ticks\n", f);
        for (int64_t i = 0; i < nrows; i++) {
            int64_t start = t0 + i * bucket;
            if (start >= end)
                break;
            /* A bucket with no wake was slept through whole: the row before
             * it carries the lateness. */
            fprintf(f, "%lld,%d,%lld,%d\n", (long long)start, (int)rows[i].wakes,
                    (long long)rows[i].max_late, (int)rows[i].skipped);
        }
        if (fclose(f) != 0) {
            perror(csv);
            return 1;
        }
    }
    printf("canary: %lld wakes, latest %lld us, %lld later than half a tick, %lld later than a "
           "tick, %lld ticks slept through\n",
           (long long)total, (long long)(max_late / 1000), (long long)over_half,
           (long long)over_tick, (long long)skipped);
    free(rows);
    return 0;
}
