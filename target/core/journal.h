/*
 * journal.h - the demotion journal as a fixed array in caller-owned memory
 * (design 13). plat_qnx.c maps /dev/shmem/budgetd.journal and hands the
 * mapping here; plat_sim.c and plat_fake.c use a plain buffer. Keeping the
 * record logic portable means the crash/replay rules are tested on the Mac.
 *
 * Frozen 2026-11-29. Layout: a header {magic, version, capacity, count}
 * followed by `capacity` plat_jrec_t slots. A slot with pid 0 is free. Every
 * write fills the slot before it bumps the count, so a crash mid-write
 * leaves either the old record or a complete new one. Return values follow
 * plat.h (0 or a positive errno).
 */
#ifndef BUDGET_JOURNAL_H
#define BUDGET_JOURNAL_H

#include <stddef.h>
#include <stdint.h>
#include "plat.h"

#define JOURNAL_MAGIC   0x4244474aU  /* "BDGJ" */
#define JOURNAL_VERSION 1U
/* Capacity used by budgetd: 16 groups x 64 members x 4 threads on average.
 * A full journal makes demotion fail closed for that thread (ENOSPC, the
 * thread is not demoted), never demote without a record. */
#define JOURNAL_SLOTS   4096

/* Bytes needed for `slots` records. */
size_t journal_bytes(uint32_t slots);

/* Attach to mem. If the header is not valid (new file, other version), it is
 * initialized empty. Returns EINVAL if size is too small for one slot. */
int journal_attach(void *mem, size_t size);

int journal_put(void *mem, const plat_jrec_t *rec);     /* replace if (pid,tid) exists; ENOSPC if full */
int journal_del(void *mem, int32_t pid, int32_t tid);   /* ENOENT if absent */
int journal_each(void *mem, int (*cb)(void *arg, const plat_jrec_t *rec), void *arg);
int journal_clear(void *mem);
uint32_t journal_count(const void *mem);

#endif /* BUDGET_JOURNAL_H */
