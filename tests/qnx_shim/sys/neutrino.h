/*
 * qnx_shim: sys/neutrino.h. Kernel calls the probes and target/qnx use, from
 * the QNX 8.0 lib_ref pages ChannelCreate, ConnectAttach, MsgSend, MsgReceive,
 * MsgReceivePulse, MsgReply, MsgSendPulse, MsgRegisterEvent, SchedSet,
 * SchedGet, ClockId, ClockCycles, ThreadCtl. Constant values are placeholders.
 */
#ifndef QNX_SHIM_SYS_NEUTRINO_H
#define QNX_SHIM_SYS_NEUTRINO_H

#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <sys/types.h>

/* struct _pulse per MsgReceivePulse.html. */
struct _pulse {
    uint16_t type;
    uint16_t subtype;
    int8_t code;
    uint8_t zero[3];
    union sigval value;
    int32_t scoid;
};

struct _msg_info {
    uint32_t nd;
    uint32_t srcnd;
    pid_t pid;
    int32_t tid;
    int32_t chid;
    int32_t scoid;
    int32_t coid;
    int16_t priority;
    int16_t flags;
    size_t msglen;
    size_t srcmsglen;
    size_t dstmsglen;
};

#define _PULSE_CODE_MINAVAIL 0
#define _PULSE_CODE_MAXAVAIL 127
/* Kernel pulses a name_attach() server sees (name_attach.html example). */
#define _PULSE_CODE_UNBLOCK (-32)
#define _PULSE_CODE_DISCONNECT (-33)

/* ClockPeriod.html: the tick, read with new = NULL. */
struct _clockperiod {
    uint32_t nsec;
    int32_t fract;
};
int ClockPeriod(clockid_t id, const struct _clockperiod *new, struct _clockperiod *old, int reserved);

/* ChannelCreate.html flags. */
#define _NTO_CHF_FIXED_PRIORITY 0x0001
#define _NTO_CHF_UNBLOCK 0x0002
#define _NTO_CHF_THREAD_DEATH 0x0004
#define _NTO_CHF_DISCONNECT 0x0008
#define _NTO_CHF_COID_DISCONNECT 0x0040
#define _NTO_CHF_PRIVATE 0x0100
#define _NTO_CHF_INHERIT_RUNMASK 0x0200
#define _NTO_CHF_PULSE_POOL 0x0400

/* ConnectAttach.html: index flag that keeps the coid out of the fd space. */
#define _NTO_SIDE_CHANNEL 0x40000000

/* ThreadCtl.html commands. */
#define _NTO_TCTL_IO 14
#define _NTO_TCTL_RUNMASK 4

/* procnto's own connection, used with MsgRegisterEvent for procmgr events. */
#define SYSMGR_COID 0x40000000

/* Thread states reported by DCMD_PROC_TIDSTATUS (procfs_status.state). */
enum {
    STATE_DEAD,
    STATE_RUNNING,
    STATE_READY,
    STATE_STOPPED,
    STATE_SEND,
    STATE_RECEIVE,
    STATE_REPLY,
    STATE_STACK,
    STATE_WAITTHREAD,
    STATE_WAITPAGE,
    STATE_SIGSUSPEND,
    STATE_SIGWAITINFO,
    STATE_NANOSLEEP,
    STATE_MUTEX,
    STATE_CONDVAR,
    STATE_JOIN,
    STATE_INTR,
    STATE_SEM,
    STATE_WAITCTX,
    STATE_NET_SEND,
    STATE_NET_REPLY
};

int ChannelCreate(unsigned flags);
int ChannelDestroy(int chid);
int ConnectAttach(uint32_t nd, pid_t pid, int chid, unsigned index, int flags);
int ConnectDetach(int coid);

long MsgSend(int coid, const void *smsg, size_t sbytes, void *rmsg, size_t rbytes);
long MsgReceive(int chid, void *msg, size_t bytes, struct _msg_info *info);
int MsgReceivePulse(int chid, void *pulse, size_t bytes, struct _msg_info *info);
int MsgReply(long rcvid, long status, const void *msg, size_t bytes);
int MsgError(long rcvid, int err);
int MsgSendPulse(int coid, int priority, int code, int value);
/* MsgRegisterEvent.html: register an event before giving it to a server. */
int MsgRegisterEvent(struct sigevent *event, int coid);
int MsgUnregisterEvent(const struct sigevent *event);

/* SchedSet.html / SchedGet.html: tid 0 means the calling thread. */
int SchedSet(pid_t pid, int tid, int policy, const struct sched_param *param);
int SchedGet(pid_t pid, int tid, struct sched_param *param);

/* ClockId.html: CPU-time clock of process pid (tid 0) or one of its threads. */
int ClockId(pid_t pid, int tid);
uint64_t ClockCycles(void);

int ThreadCtl(int cmd, void *data);

#endif
