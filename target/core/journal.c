/* journal.c - see journal.h for the layout and the crash rule. */
#include "journal.h"

#include <errno.h>
#include <stdatomic.h>
#include <string.h>

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t capacity;
    uint32_t count;
} journal_hdr_t;

/* The header is 16 bytes, so the slots that follow stay 8-byte aligned for
 * the uint64_t inside plat_jrec_t. */
_Static_assert(sizeof(journal_hdr_t) == 16, "journal header must keep slots aligned");

/* Orders the stores that make a slot live. The journal outlives a crash of
 * budgetd (the mapping stays in /dev/shmem), so the compiler must not move
 * the pid store, which makes a slot live, ahead of the fields it guards. */
#define JOURNAL_FENCE() atomic_signal_fence(memory_order_seq_cst)

static journal_hdr_t *hdr(void *mem)
{
    return (journal_hdr_t *)mem;
}

static plat_jrec_t *slots(void *mem)
{
    return (plat_jrec_t *)((char *)mem + sizeof(journal_hdr_t));
}

static int valid(const void *mem)
{
    const journal_hdr_t *h = (const journal_hdr_t *)mem;
    return mem && h->magic == JOURNAL_MAGIC && h->version == JOURNAL_VERSION && h->capacity > 0;
}

size_t journal_bytes(uint32_t n)
{
    return sizeof(journal_hdr_t) + (size_t)n * sizeof(plat_jrec_t);
}

int journal_attach(void *mem, size_t size)
{
    if (!mem || size < journal_bytes(1))
        return EINVAL;
    size_t fit = (size - sizeof(journal_hdr_t)) / sizeof(plat_jrec_t);
    uint32_t cap = fit > UINT32_MAX ? UINT32_MAX : (uint32_t)fit;
    journal_hdr_t *h = hdr(mem);
    if (!valid(mem) || h->capacity > cap) {
        /* New file, another version, or a header that claims more room than
         * the mapping has: start empty rather than trust any of it. */
        memset(slots(mem), 0, (size_t)cap * sizeof(plat_jrec_t));
        h->magic = JOURNAL_MAGIC;
        h->version = JOURNAL_VERSION;
        h->capacity = cap;
        h->count = 0;
        return 0;
    }
    /* A crash between filling a slot and bumping the count leaves the count
     * one short, so recount from the slots, which are the truth. */
    uint32_t n = 0;
    for (uint32_t i = 0; i < h->capacity; i++)
        if (slots(mem)[i].pid != 0)
            n++;
    h->count = n;
    return 0;
}

static plat_jrec_t *find(void *mem, int32_t pid, int32_t tid)
{
    journal_hdr_t *h = hdr(mem);
    for (uint32_t i = 0; i < h->capacity; i++) {
        plat_jrec_t *r = &slots(mem)[i];
        if (r->pid == pid && r->tid == tid)
            return r;
    }
    return NULL;
}

static plat_jrec_t *find_free(void *mem)
{
    journal_hdr_t *h = hdr(mem);
    for (uint32_t i = 0; i < h->capacity; i++)
        if (slots(mem)[i].pid == 0)
            return &slots(mem)[i];
    return NULL;
}

/* Copy everything but pid, then pid last: a slot becomes live only once it
 * is complete. */
static void fill(plat_jrec_t *dst, const plat_jrec_t *src)
{
    dst->tid = src->tid;
    dst->saved_prio = src->saved_prio;
    dst->bg_prio = src->bg_prio;
    dst->proc_start_ns = src->proc_start_ns;
    memcpy(dst->group, src->group, sizeof dst->group);
    dst->group[sizeof dst->group - 1] = '\0';
    JOURNAL_FENCE();
    dst->pid = src->pid;
    JOURNAL_FENCE();
}

int journal_put(void *mem, const plat_jrec_t *rec)
{
    if (!valid(mem) || !rec || rec->pid <= 0)
        return EINVAL;
    journal_hdr_t *h = hdr(mem);
    plat_jrec_t *old = find(mem, rec->pid, rec->tid);
    plat_jrec_t *slot = find_free(mem);
    if (!slot) {
        if (!old)
            return ENOSPC;
        /* No spare slot to write beside the old record: overwrite it in
         * place. Clearing pid first would risk losing the thread entirely,
         * which is worse than a mixed record for the same (pid, tid). */
        fill(old, rec);
        return 0;
    }
    /* Write the new record beside the old one, then drop the old one, so a
     * crash in between leaves at least one complete record. */
    fill(slot, rec);
    h->count++;
    if (old) {
        old->pid = 0;
        h->count--;
    }
    return 0;
}

int journal_del(void *mem, int32_t pid, int32_t tid)
{
    if (!valid(mem))
        return EINVAL;
    if (pid <= 0)
        return ENOENT;
    plat_jrec_t *r = find(mem, pid, tid);
    if (!r)
        return ENOENT;
    r->pid = 0;
    JOURNAL_FENCE();
    hdr(mem)->count--;
    return 0;
}

int journal_each(void *mem, int (*cb)(void *arg, const plat_jrec_t *rec), void *arg)
{
    if (!valid(mem) || !cb)
        return EINVAL;
    journal_hdr_t *h = hdr(mem);
    for (uint32_t i = 0; i < h->capacity; i++) {
        plat_jrec_t *r = &slots(mem)[i];
        if (r->pid != 0 && cb(arg, r))
            break;
    }
    return 0;
}

int journal_clear(void *mem)
{
    if (!valid(mem))
        return EINVAL;
    journal_hdr_t *h = hdr(mem);
    for (uint32_t i = 0; i < h->capacity; i++)
        slots(mem)[i].pid = 0;
    JOURNAL_FENCE();
    memset(slots(mem), 0, (size_t)h->capacity * sizeof(plat_jrec_t));
    h->count = 0;
    return 0;
}

uint32_t journal_count(const void *mem)
{
    return valid(mem) ? ((const journal_hdr_t *)mem)->count : 0;
}
