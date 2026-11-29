/*
 * qnx_shim: sys/iomsg.h. The resource-manager message types target/qnx/resmgr.c
 * handles, from the QNX 8.0 pages io_read_t (iofunc_read_verify.html and the
 * "Handling the _IO_READ message" guide sample), io_write_t
 * (iofunc_write_verify.html), io_devctl_t (iofunc_devctl_default.html),
 * io_open_t (iofunc_open.html) and io_pulse_t (iofunc_unblock_default.html).
 * Only the members our code reads are declared; layouts and values are
 * placeholders.
 */
#ifndef QNX_SHIM_SYS_IOMSG_H
#define QNX_SHIM_SYS_IOMSG_H

#include <stdint.h>
#include <sys/neutrino.h>
#include <sys/types.h>

/* Message type range. A private message type above _IO_MAX keeps a
 * name_attach() server's messages out of the resmgr range (name_attach.html
 * example). */
#define _IO_BASE 0x100
#define _IO_CONNECT 0x100
#define _IO_MAX 0x1ff

/* Read sample: "if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)". */
#define _IO_XTYPE_MASK 0x000000ffu
#define _IO_XTYPE_NONE 0x00000000u

struct _io_connect {
    uint16_t type;
    uint16_t subtype;
    uint32_t file_type;
    uint32_t ioflag;
    uint32_t mode;
    uint16_t path_len;
    char path[1];
};

typedef union {
    struct _io_connect connect;
} io_open_t;

struct _io_read {
    uint16_t type;
    uint16_t combine_len;
    uint32_t nbytes;
    uint32_t xtype;
    uint32_t zero;
};

typedef union {
    struct _io_read i;
} io_read_t;

struct _io_write {
    uint16_t type;
    uint16_t combine_len;
    uint32_t nbytes;
    uint32_t xtype;
    uint32_t zero;
};

typedef union {
    struct _io_write i;
} io_write_t;

/* io_devctl_t per the iofunc_devctl_default.html page. */
struct _io_devctl {
    uint16_t type;
    uint16_t combine_len;
    int32_t dcmd;
    uint32_t nbytes;
    int32_t zero;
};

struct _io_devctl_reply {
    uint32_t zero;
    int32_t ret_val;
    uint32_t nbytes;
    int32_t zero2;
};

typedef union {
    struct _io_devctl i;
    struct _io_devctl_reply o;
} io_devctl_t;

typedef struct _pulse io_pulse_t;

/* Read sample and iofunc_write_verify.html: the byte count a client asked for. */
#define _IO_READ_GET_NBYTES(__msg) ((size_t)(__msg)->i.nbytes)
#define _IO_WRITE_GET_NBYTES(__msg) ((size_t)(__msg)->i.nbytes)

#endif
