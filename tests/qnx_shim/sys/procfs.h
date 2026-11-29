/*
 * qnx_shim: sys/procfs.h. DCMD_PROC_INFO and DCMD_PROC_TIDSTATUS with the
 * fields budgetd reads. Field names follow the procfs docs (7.1 "Controlling
 * processes via the /proc filesystem" and the 8.0 DCMD_PROC_* pages).
 * The `blocked` union follows debug_thread_t; review of 2026-11-28 verified
 * that blocked.connect.pid is the server's pid for a SEND- or REPLY-blocked
 * thread. Probe D3 still measures it on the VM.
 */
#ifndef QNX_SHIM_SYS_PROCFS_H
#define QNX_SHIM_SYS_PROCFS_H

#include <devctl.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    pid_t pid;
    pid_t parent;
    uint32_t flags;
    uint32_t umask;
    pid_t child;
    pid_t sibling;
    pid_t pgrp;
    pid_t sid;
    uint64_t base_address;
    uint64_t initial_stack;
    uid_t uid;
    gid_t gid;
    uid_t euid;
    gid_t egid;
    uint32_t num_chancons;
    uint32_t num_fdcons;
    uint32_t num_threads;
    uint32_t num_timers;
    uint64_t start_time; /* ns since boot (units unstated on the page) */
    uint64_t utime;
    uint64_t stime;
    uint64_t cutime;
    uint64_t cstime;
    uint8_t priority;
} procfs_info;

typedef struct {
    pid_t pid;
    pthread_t tid;
    uint32_t flags;
    uint8_t why;
    uint8_t what;
    uint64_t ip;
    uint64_t sp;
    uint64_t stkbase;
    uint64_t tls;
    uint32_t stksize;
    uint32_t tid_flags;
    uint8_t priority;      /* current, includes inherited priority */
    uint8_t real_priority; /* the thread's own priority */
    uint8_t policy;
    uint8_t state;         /* STATE_* from <sys/neutrino.h> */
    int16_t syscall;
    uint16_t last_cpu;
    uint32_t timeout;
    int32_t last_chid;
    uint64_t start_time;
    uint64_t sutime;
    union {
        struct {
            uint32_t nd;
            pid_t pid;
            int32_t coid;
            int32_t chid;
            int32_t scoid;
        } connect; /* STATE_SEND / STATE_REPLY: who we are blocked on */
        struct {
            int32_t chid;
        } channel; /* STATE_RECEIVE */
        struct {
            int32_t id;
            uint64_t sync;
        } sync; /* STATE_MUTEX / STATE_CONDVAR / STATE_SEM */
        uint32_t filler[8];
    } blocked;
    uint64_t nsec_since_block;
} procfs_status;

#define __PROC_SUBCMD_PROCFS 0
#define DCMD_PROC_INFO __DIOF(_DCMD_PROC, __PROC_SUBCMD_PROCFS + 1, procfs_info)
#define DCMD_PROC_TIDSTATUS __DIOTF(_DCMD_PROC, __PROC_SUBCMD_PROCFS + 7, procfs_status)

#endif
