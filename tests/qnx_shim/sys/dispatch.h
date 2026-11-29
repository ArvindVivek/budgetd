/*
 * qnx_shim: sys/dispatch.h. The dispatch layer and name_* calls, from the
 * QNX 8.0 pages dispatch_create_channel, dispatch_block (whose example also
 * shows dispatch_context_alloc and dispatch_handler), pulse_attach,
 * name_attach and name_open. Layouts and values are placeholders.
 *
 * FROM MEMORY: the exact prototypes of dispatch_context_alloc(),
 * dispatch_handler(), name_detach() and name_close(). The pages we opened
 * only show them in use. A mismatch is a compile error on Windows, not a
 * silent bug.
 */
#ifndef QNX_SHIM_SYS_DISPATCH_H
#define QNX_SHIM_SYS_DISPATCH_H

#include <stdint.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/types.h>

typedef struct _dispatch dispatch_t;
typedef union _dispatch_context dispatch_context_t;

/* What a handler finds behind ctp->msg (pulse_attach.html reads ctp->msg->pulse). */
typedef union _resmgr_iomsgs {
    uint16_t type;
    struct _pulse pulse;
} resmgr_iomsgs_t;

typedef struct _resmgr_context {
    long rcvid;
    struct _msg_info info;
    resmgr_iomsgs_t *msg;
    dispatch_t *dpp;
    int id;
} resmgr_context_t;

typedef struct _message_context {
    long rcvid;
    struct _msg_info info;
    resmgr_iomsgs_t *msg;
    dispatch_t *dpp;
    int id;
} message_context_t;

/* dispatch_create_channel.html: wrap a channel we created ourselves. */
dispatch_t *dispatch_create_channel(int chid, unsigned flags);
dispatch_context_t *dispatch_context_alloc(dispatch_t *dpp); /* FROM MEMORY */
/* dispatch_block.html: for (;;) if (dispatch_block(ctp)) dispatch_handler(ctp); */
dispatch_context_t *dispatch_block(dispatch_context_t *ctp);
int dispatch_handler(dispatch_context_t *ctp); /* FROM MEMORY */

/* pulse_attach.html: returns the code, or -1 with errno. */
#define MSG_FLAG_ALLOC_PULSE 0x0001
int pulse_attach(dispatch_t *dpp, int flags, int code,
                 int (*func)(message_context_t *ctp, int code, unsigned flags, void *handle),
                 void *handle);

/* name_attach.html */
typedef struct _name_attach {
    dispatch_t *dpp;
    int chid;
    int mntid;
    int zero[2];
} name_attach_t;

name_attach_t *name_attach(dispatch_t *dpp, const char *path, unsigned flags);
int name_detach(name_attach_t *attach, unsigned flags); /* FROM MEMORY */
/* name_open.html: returns a coid, or -1 with errno. */
int name_open(const char *name, int flags);
int name_close(int coid); /* FROM MEMORY */

#endif
