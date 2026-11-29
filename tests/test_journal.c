/* test_journal.c - the demotion journal (target/core/journal.c) over a
 * plain buffer, including the restart cases: reattach keeps records, a bad
 * header is reinitialized. */
#include "tt.h"
#include "../target/core/journal.h"

#include <errno.h>
#include <stdint.h>
#include <string.h>

#define SLOTS 4

static uint64_t mem[(16 + SLOTS * sizeof(plat_jrec_t)) / sizeof(uint64_t) + 1];

static plat_jrec_t rec(int32_t pid, int32_t tid, int32_t saved)
{
    plat_jrec_t r;
    memset(&r, 0, sizeof r);
    r.pid = pid;
    r.tid = tid;
    r.saved_prio = saved;
    r.bg_prio = 5;
    r.proc_start_ns = 1000u + (uint64_t)pid;
    memcpy(r.group, "hungry", 7);
    return r;
}

static void fresh(void)
{
    memset(mem, 0xa5, sizeof mem);   /* garbage, as in a new shared memory file */
    CHECK_I64(journal_attach(mem, journal_bytes(SLOTS)), 0);
}

typedef struct {
    int n;
    int stop_after;
    int32_t saved_sum;
} walk_t;

static int walk(void *arg, const plat_jrec_t *r)
{
    walk_t *w = arg;
    w->n++;
    w->saved_sum += r->saved_prio;
    return w->stop_after && w->n >= w->stop_after;
}

static int32_t saved_of(int32_t pid, int32_t tid)
{
    /* Find a record by walking: journal.h has no lookup, by design. */
    const unsigned char *p = (const unsigned char *)mem + 16;
    for (int i = 0; i < SLOTS; i++) {
        plat_jrec_t r;
        memcpy(&r, p + (size_t)i * sizeof r, sizeof r);
        if (r.pid == pid && r.tid == tid)
            return r.saved_prio;
    }
    return -1;
}

static void test_bytes_and_attach(void)
{
    CHECK_I64((int64_t)journal_bytes(1), 16 + (int64_t)sizeof(plat_jrec_t));
    CHECK_I64((int64_t)journal_bytes(SLOTS), 16 + SLOTS * (int64_t)sizeof(plat_jrec_t));
    CHECK_I64(journal_attach(mem, journal_bytes(1) - 1), EINVAL);
    CHECK_I64(journal_attach(NULL, journal_bytes(1)), EINVAL);
    fresh();
    CHECK_I64(journal_count(mem), 0);
    CHECK_I64(journal_count(NULL), 0);
}

static void test_put_replace_del(void)
{
    fresh();
    plat_jrec_t a = rec(100, 1, 30), b = rec(100, 2, 31);
    CHECK_I64(journal_put(mem, &a), 0);
    CHECK_I64(journal_put(mem, &b), 0);
    CHECK_I64(journal_count(mem), 2);
    a.saved_prio = 40;
    CHECK_I64(journal_put(mem, &a), 0);       /* same (pid, tid): replaced */
    CHECK_I64(journal_count(mem), 2);
    CHECK_I64(saved_of(100, 1), 40);
    CHECK_I64(journal_del(mem, 100, 1), 0);
    CHECK_I64(journal_count(mem), 1);
    CHECK_I64(journal_del(mem, 100, 1), ENOENT);
    CHECK_I64(journal_del(mem, 0, 0), ENOENT);
    CHECK_I64(saved_of(100, 2), 31);
    plat_jrec_t bad = rec(0, 1, 30);
    CHECK_I64(journal_put(mem, &bad), EINVAL);
    CHECK_I64(journal_put(mem, NULL), EINVAL);
}

static void test_full(void)
{
    fresh();
    for (int32_t i = 1; i <= SLOTS; i++) {
        plat_jrec_t r = rec(100, i, 30);
        CHECK_I64(journal_put(mem, &r), 0);
    }
    plat_jrec_t extra = rec(101, 1, 30);
    CHECK_I64(journal_put(mem, &extra), ENOSPC);
    CHECK_I64(journal_count(mem), SLOTS);
    /* Replacing an existing record still works when full. */
    plat_jrec_t again = rec(100, 3, 44);
    CHECK_I64(journal_put(mem, &again), 0);
    CHECK_I64(saved_of(100, 3), 44);
    CHECK_I64(journal_count(mem), SLOTS);
    /* A freed slot is reused. */
    CHECK_I64(journal_del(mem, 100, 2), 0);
    CHECK_I64(journal_put(mem, &extra), 0);
    CHECK_I64(journal_count(mem), SLOTS);
}

static void test_each_and_clear(void)
{
    fresh();
    for (int32_t i = 1; i <= 3; i++) {
        plat_jrec_t r = rec(100, i, 10 * i);
        CHECK_I64(journal_put(mem, &r), 0);
    }
    walk_t w = { 0, 0, 0 };
    CHECK_I64(journal_each(mem, walk, &w), 0);
    CHECK_I64(w.n, 3);
    CHECK_I64(w.saved_sum, 60);
    walk_t s = { 0, 2, 0 };
    CHECK_I64(journal_each(mem, walk, &s), 0);
    CHECK_I64(s.n, 2);                         /* stops when the callback says so */
    CHECK_I64(journal_clear(mem), 0);
    CHECK_I64(journal_count(mem), 0);
    walk_t e = { 0, 0, 0 };
    CHECK_I64(journal_each(mem, walk, &e), 0);
    CHECK_I64(e.n, 0);
}

static void test_reattach_keeps_records(void)
{
    fresh();
    plat_jrec_t a = rec(100, 1, 30), b = rec(200, 7, 25);
    CHECK_I64(journal_put(mem, &a), 0);
    CHECK_I64(journal_put(mem, &b), 0);
    /* A restarted budgetd maps the same file again. */
    CHECK_I64(journal_attach(mem, journal_bytes(SLOTS)), 0);
    CHECK_I64(journal_count(mem), 2);
    CHECK_I64(saved_of(100, 1), 30);
    CHECK_I64(saved_of(200, 7), 25);
}

static void test_invalid_header_reinitialized(void)
{
    fresh();
    plat_jrec_t a = rec(100, 1, 30);
    CHECK_I64(journal_put(mem, &a), 0);
    uint32_t *h = (uint32_t *)(void *)mem;
    h[0] ^= 1u;                                /* bad magic */
    CHECK_I64(journal_attach(mem, journal_bytes(SLOTS)), 0);
    CHECK_I64(journal_count(mem), 0);
    CHECK_I64(saved_of(100, 1), -1);

    CHECK_I64(journal_put(mem, &a), 0);
    h[1] = JOURNAL_VERSION + 1;                /* other version */
    CHECK_I64(journal_attach(mem, journal_bytes(SLOTS)), 0);
    CHECK_I64(journal_count(mem), 0);

    CHECK_I64(journal_put(mem, &a), 0);
    CHECK_I64(journal_attach(mem, journal_bytes(SLOTS - 1)), 0);  /* file shrank under the header */
    CHECK_I64(journal_count(mem), 0);
}

const tt_case_t journal_cases[] = {
    { "journal/bytes_and_attach", test_bytes_and_attach },
    { "journal/put_replace_del", test_put_replace_del },
    { "journal/full", test_full },
    { "journal/each_and_clear", test_each_and_clear },
    { "journal/reattach_keeps_records", test_reattach_keeps_records },
    { "journal/invalid_header_reinitialized", test_invalid_header_reinitialized },
    { NULL, NULL },
};
