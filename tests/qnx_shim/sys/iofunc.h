/*
 * qnx_shim: sys/iofunc.h. The POSIX-layer helpers, from the QNX 8.0 pages
 * iofunc_attr_init, iofunc_func_init, iofunc_open, iofunc_ocb_attach,
 * iofunc_ocb_detach, iofunc_read_verify, iofunc_write_verify,
 * iofunc_devctl_default, iofunc_unblock_default and iofunc_ocb_t.
 * iofunc_attr_t lists only the members we name; layouts are ours.
 */
#ifndef QNX_SHIM_SYS_IOFUNC_H
#define QNX_SHIM_SYS_IOFUNC_H

#include <stdint.h>
#include <sys/types.h>

struct _client_info;
/* Declared at file scope before resmgr.h names them inside its tables. */
struct _iofunc_attr;
struct _iofunc_ocb;

#ifndef IOFUNC_ATTR_T
#define IOFUNC_ATTR_T struct _iofunc_attr
#endif
#ifndef IOFUNC_OCB_T
#define IOFUNC_OCB_T struct _iofunc_ocb
#endif
#ifndef RESMGR_HANDLE_T
#define RESMGR_HANDLE_T IOFUNC_ATTR_T
#endif
#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T IOFUNC_OCB_T
#endif

#include <sys/resmgr.h>

typedef struct _iofunc_attr {
    uint32_t flags;
    uint16_t count;
    off_t nbytes;
    uid_t uid;
    gid_t gid;
    mode_t mode;
} iofunc_attr_t;

/* iofunc_ocb_t.html, all members. */
typedef struct _iofunc_ocb {
    IOFUNC_ATTR_T *attr;
    int32_t ioflag;
    off_t offset;
    uint16_t sflag;
    uint16_t flags;
    void *reserved;
} iofunc_ocb_t;

void iofunc_func_init(unsigned nconnect, resmgr_connect_funcs_t *connect,
                      unsigned nio, resmgr_io_funcs_t *io);

/* iofunc_attr_init.html: iofunc_attr_init() is a macro over the _sized form. */
void iofunc_attr_init_sized(iofunc_attr_t *attr, mode_t mode, iofunc_attr_t *dattr,
                            struct _client_info *info, size_t size);
#define iofunc_attr_init(__a, __m, __d, __i) \
    iofunc_attr_init_sized((__a), (__m), (__d), (__i), sizeof(*(__a)))

int iofunc_open(resmgr_context_t *ctp, io_open_t *msg, iofunc_attr_t *attr,
                iofunc_attr_t *dattr, struct _client_info *info);
/* iofunc_ocb_attach.html: ocb NULL allocates one; ours is passed in. */
int iofunc_ocb_attach(resmgr_context_t *ctp, io_open_t *msg, iofunc_ocb_t *ocb,
                      iofunc_attr_t *attr, const resmgr_io_funcs_t *io_funcs);
/* iofunc_ocb_detach.html: does not free the OCB. */
int iofunc_ocb_detach(resmgr_context_t *ctp, iofunc_ocb_t *ocb);

int iofunc_read_verify(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb, int *nonblock);
int iofunc_write_verify(resmgr_context_t *ctp, io_write_t *msg, iofunc_ocb_t *ocb, int *nonblock);
int iofunc_devctl_default(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb);
int iofunc_unblock_default(resmgr_context_t *ctp, io_pulse_t *msg, iofunc_ocb_t *ocb);

#endif
