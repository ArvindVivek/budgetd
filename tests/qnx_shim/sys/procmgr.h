/*
 * qnx_shim: sys/procmgr.h. procmgr_ability() and the ability names from
 * procmgr_ability.html; procmgr_event_notify[_add]() from their pages.
 * Bit values are placeholders.
 */
#ifndef QNX_SHIM_SYS_PROCMGR_H
#define QNX_SHIM_SYS_PROCMGR_H

#include <signal.h>
#include <sys/types.h>

/* Domains and operations, OR'd with one PROCMGR_AID_* per argument. */
#define PROCMGR_ADN_ROOT 0x40000000u
#define PROCMGR_ADN_NONROOT 0x80000000u
#define PROCMGR_AOP_DENY 0x00010000u
#define PROCMGR_AOP_ALLOW 0x00020000u
#define PROCMGR_AOP_SUBRANGE 0x00040000u
#define PROCMGR_AOP_LOCK 0x00080000u
#define PROCMGR_AOP_INHERIT_YES 0x00100000u
#define PROCMGR_AOP_INHERIT_NO 0x00200000u

#define PROCMGR_AID_EOL 0u
#define PROCMGR_AID_CONNECTION 1u
#define PROCMGR_AID_FORK 2u
#define PROCMGR_AID_INTERRUPT 3u
#define PROCMGR_AID_IO 4u
#define PROCMGR_AID_MEM_PHYS 5u
#define PROCMGR_AID_PATHSPACE 6u
#define PROCMGR_AID_PRIORITY 7u
#define PROCMGR_AID_PUBLIC_CHANNEL 8u
#define PROCMGR_AID_SCHEDULE 9u
#define PROCMGR_AID_SPAWN 10u
#define PROCMGR_AID_XPROCESS_DEBUG 11u
#define PROCMGR_AID_XPROCESS_QUERY 12u
/* abilities_reference.html (security guide): signal processes with other user IDs. */
#define PROCMGR_AID_SIGNAL 13u

/* Returns EOK or an error number. Ends with PROCMGR_AID_EOL. */
int procmgr_ability(pid_t pid, unsigned ability, ...);

#define PROCMGR_EVENT_PROCESS_CREATE 0x0010u
#define PROCMGR_EVENT_PROCESS_DEATH 0x0020u

int procmgr_event_notify(unsigned flags, const struct sigevent *event);
int procmgr_event_notify_add(unsigned flags, const struct sigevent *event);
int procmgr_event_notify_delete(int id);

#endif
