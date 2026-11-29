/*
 * plat_qnx.h - plat_ops_t over real QNX 8.0 calls (design 3 and 8).
 *
 * Everything here runs on budgetd's one dispatch thread, like the core.
 * Pulses arrive on budgetd's channel with codes _PULSE_CODE_MINAVAIL + n:
 *   n = BUDGET_PULSE_*      member CPU-time timers, straight to core_pulse
 *   n = PLATQ_PULSE_WAKE    the one CLOCK_MONOTONIC timer behind wake_at
 *   n = PLATQ_PULSE_PROCMGR procmgr_event_notify (process created or died)
 * main.c routes the last two to plat_qnx_on_wake / plat_qnx_on_procmgr.
 */
#ifndef BUDGET_PLAT_QNX_H
#define BUDGET_PLAT_QNX_H

#include "core.h"
#include "plat.h"

enum {
    PLATQ_PULSE_WAKE    = 5,
    PLATQ_PULSE_PROCMGR = 6
};

/* Fill ops for budgetd. coid is a side-channel connection to budgetd's own
 * channel; every pulse is sent at pulse_prio. event receives each event line.
 * Opens the journal, creates the wake timer and takes the first process
 * snapshot. Returns 0 or an errno. */
int plat_qnx_init(plat_ops_t *ops, int coid, int pulse_prio,
                  void (*event)(const char *line));

/* The core that wake and process pulses are delivered to (set after core_new). */
void plat_qnx_bind(budget_core_t *c);

/* PLATQ_PULSE_WAKE: deliver every wakeup that is due, then re-arm. */
void plat_qnx_on_wake(void);

/* PLATQ_PULSE_PROCMGR: diff the process list against the last snapshot and
 * send BUDGET_PULSE_PROC for every pid that appeared or went away. Pulses
 * can be merged, so the diff, not the pulse's pid, is the source of truth. */
void plat_qnx_on_procmgr(void);

#endif /* BUDGET_PLAT_QNX_H */
