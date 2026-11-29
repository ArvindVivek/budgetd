/*
 * srvmsg.h - the one message `hog`'s `send` statement sends to `srv` (S11,
 * design 6): "do work_ns of CPU work for me, then reply". QNX only.
 *
 * The type sits above _IO_MAX so it can never be mistaken for a resource
 * manager message; srv answers everything in the _IO_* range with ENOSYS
 * (name_attach.html example).
 */
#ifndef BUDGET_SRVMSG_H
#define BUDGET_SRVMSG_H

#include <stdint.h>
#include <sys/iomsg.h>

#define SRV_MSG_TYPE (_IO_MAX + 1)

/* Most work one message may ask for, so a typo cannot pin srv for minutes. */
#define SRV_MAX_WORK_NS (1000LL * 1000 * 1000)

typedef struct {
    uint16_t type;    /* SRV_MSG_TYPE */
    uint16_t subtype; /* 0 */
    int32_t  zero;
    int64_t  work_ns; /* CPU time srv spends before replying */
} srv_msg_t;

#endif /* BUDGET_SRVMSG_H */
