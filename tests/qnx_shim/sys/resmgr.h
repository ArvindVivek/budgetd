/*
 * qnx_shim: sys/resmgr.h. resmgr_attach, resmgr_detach and resmgr_msgget from
 * their QNX 8.0 pages, plus the connect and I/O function tables
 * (resmgr_connect_funcs_t.html, resmgr_io_funcs_t.html). Only the table
 * members target/qnx/resmgr.c assigns have real signatures; the rest are
 * placeholders it never touches (iofunc_func_init fills them). Values are
 * placeholders.
 */
#ifndef QNX_SHIM_SYS_RESMGR_H
#define QNX_SHIM_SYS_RESMGR_H

#include <stdint.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/types.h>

/* <sys/iofunc.h> sets these to the iofunc types before including us. */
#ifndef RESMGR_HANDLE_T
#define RESMGR_HANDLE_T void
#endif
#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T void
#endif

typedef struct _resmgr_attr {
    unsigned flags;
    unsigned nparts_max;
    unsigned msg_max_size;
    int (*other_func)(resmgr_context_t *ctp, void *msg);
    unsigned reserved[4];
} resmgr_attr_t;

typedef struct _resmgr_connect_funcs {
    unsigned nfuncs;
    int (*open)(resmgr_context_t *ctp, io_open_t *msg, RESMGR_HANDLE_T *handle, void *extra);
    void *unlink, *rename, *mknod, *readlink, *link, *unblock, *mount; /* not used */
} resmgr_connect_funcs_t;

typedef struct _resmgr_io_funcs {
    unsigned nfuncs;
    int (*read)(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb);
    int (*write)(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb);
    int (*close_ocb)(resmgr_context_t *ctp, void *reserved, RESMGR_OCB_T *ocb);
    void *stat, *notify; /* not used */
    int (*devctl)(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb);
    int (*unblock)(resmgr_context_t *ctp, io_pulse_t *msg, RESMGR_OCB_T *ocb);
    void *rest[26]; /* pathconf ... the 64-bit variants; not used */
} resmgr_io_funcs_t;

#define _RESMGR_CONNECT_NFUNCS 8
#define _RESMGR_IO_NFUNCS 33

/* Handler return values: let the library act, or "I replied myself". */
#define _RESMGR_DEFAULT (-1)
#define _RESMGR_NOREPLY (-2)

/* resmgr_detach.html flags. */
#define _RESMGR_DETACH_ALL 0x0000u
#define _RESMGR_DETACH_PATHNAME 0x0001u

enum _file_type {
    _FTYPE_ANY = 0,
    _FTYPE_FILE = 1
};

/* resmgr_attach.html: returns a link id, or -1 with errno. */
int resmgr_attach(dispatch_t *dpp, resmgr_attr_t *attr, const char *path,
                  enum _file_type file_type, unsigned flags,
                  const resmgr_connect_funcs_t *connect_funcs,
                  const resmgr_io_funcs_t *io_funcs, RESMGR_HANDLE_T *handle);
/* resmgr_detach.html: returns 0, or -1 with errno. */
int resmgr_detach(dispatch_t *dpp, int id, unsigned flags);
/* resmgr_msgget.html: copy size bytes of the client's message from offset. */
ssize_t resmgr_msgget(resmgr_context_t *ctp, void *msg, size_t size, size_t offset);

#endif
