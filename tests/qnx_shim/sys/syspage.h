/*
 * qnx_shim: sys/syspage.h. Only SYSPAGE_ENTRY(qtime)->cycles_per_sec, used
 * with ClockCycles() (ClockCycles.html). The real macro walks _syspage_ptr;
 * this one only has to type-check.
 */
#ifndef QNX_SHIM_SYS_SYSPAGE_H
#define QNX_SHIM_SYS_SYSPAGE_H

#include <stdint.h>

struct qtime_entry {
    uint64_t cycles_per_sec;
    uint64_t nsec_tod_adjust;
    uint64_t nsec;
    uint32_t nsec_inc;
    uint32_t boot_time;
};

struct qtime_entry *__shim_syspage_qtime(void);
#define SYSPAGE_ENTRY(entry) (__shim_syspage_##entry())

#endif
