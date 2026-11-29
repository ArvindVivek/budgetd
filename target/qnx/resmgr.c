/*
 * resmgr.c - /dev/budget/{ctl,events,<group>} (design 7) on the QNX 8.0
 * resource-manager library. Single-threaded: budgetd runs one dispatch
 * thread, so every handler calls the core directly.
 *
 * QNX 8.0 APIs (docs/design.md section 8): iofunc_func_init,
 * iofunc_attr_init, resmgr_attach, resmgr_detach, iofunc_open,
 * iofunc_ocb_attach, iofunc_ocb_detach, iofunc_read_verify,
 * iofunc_write_verify, iofunc_devctl_default, iofunc_unblock_default,
 * resmgr_msgget, MsgReply, MsgError.
 *
 * Handlers that reply themselves (reads, writes, devctl) do it with
 * MsgReply and return _RESMGR_NOREPLY; an error is returned as a positive
 * errno and the library replies with it.
 */
#include <sys/iofunc.h>
#include <sys/dispatch.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/stat.h>

#include "budget.h"
#include "budget_devctl.h"
#include "conf.h"
#include "ctl.h"
#include "fmt.h"
#include "resmgr.h"

enum { RM_CTL, RM_EVENTS, RM_GROUP };

/* Group paths. Twice BUDGET_MAX_GROUPS so a deleted group's node can stay
 * reserved while a reader still has it open. */
#define RM_GROUP_NODES (2 * BUDGET_MAX_GROUPS)

/* Event ring: 256 lines of up to 255 bytes. A reader that falls 256 lines
 * behind skips ahead to the oldest line still held. */
#define RING_LINES 256
#define RING_LINE_MAX 256

/* Snapshot text of ctl or a group: 16 ctl lines or one group with 64 pids. */
#define RM_TEXT_MAX 4096
/* Largest config text accepted in one write() to ctl. */
#define RM_WRITE_MAX 4096

typedef struct rm_node {
    iofunc_attr_t attr; /* first: the library hands us &attr as the handle */
    int  kind;
    char name[BUDGET_NAME_MAX + 1];
    int  id;    /* resmgr_attach link id, -1 when not attached */
    int  opens; /* OCBs still pointing here */
} rm_node_t;

typedef struct rm_ocb {
    iofunc_ocb_t   base; /* first: the library hands us &base */
    rm_node_t     *node;
    char           name[BUDGET_NAME_MAX + 1]; /* group name at open time */
    struct rm_ocb *next_reader;               /* events readers only */
    uint64_t       ev_pos;                    /* next ring line to send */
    size_t         ev_off;                    /* bytes of it already sent */
    int            held;                      /* a read is waiting for data */
    long           held_rcvid;
    size_t         held_nbytes;
    size_t         text_len;
    char           text[RM_TEXT_MAX];
} rm_ocb_t;

static dispatch_t *g_dpp;
static budget_core_t *g_core;
static resmgr_connect_funcs_t g_connect;
static resmgr_io_funcs_t g_io;
static rm_node_t g_ctl, g_events;
static rm_node_t g_groups[RM_GROUP_NODES];
static rm_ocb_t *g_readers;

static char g_ring[RING_LINES][RING_LINE_MAX];
static uint64_t g_ring_head; /* lines ever added */

/* Group names that would shadow budgetd's own paths. */
static int name_reserved(const char *name)
{
    return strcmp(name, "ctl") == 0 || strcmp(name, "events") == 0;
}

static size_t clamp_len(size_t n, size_t cap)
{
    return n < cap ? n : cap - 1;
}

/* ---- snapshots for ctl and group reads --------------------------------- */

static void snap_ctl(rm_ocb_t *o)
{
    size_t len = 0;
    int n = core_ngroups(g_core);
    for (int i = 0; i < n && len < sizeof o->text - 1; i++) {
        budget_info_t info;
        if (core_info_at(g_core, i, &info))
            continue;
        len += clamp_len(fmt_ctl_line(o->text + len, sizeof o->text - len, &info),
                         sizeof o->text - len);
    }
    o->text[len] = '\0';
    o->text_len = len;
}

static void snap_group(rm_ocb_t *o)
{
    budget_info_t info;
    int32_t pids[BUDGET_MAX_MEMBERS];
    int npids = 0;
    o->text_len = 0;
    o->text[0] = '\0';
    if (core_info(g_core, o->name, &info))
        return; /* deleted since open: reads see end of file */
    if (core_members(g_core, o->name, pids, BUDGET_MAX_MEMBERS, &npids))
        npids = 0;
    if (npids > BUDGET_MAX_MEMBERS)
        npids = BUDGET_MAX_MEMBERS;
    o->text_len = clamp_len(fmt_group_text(o->text, sizeof o->text, &info, pids, npids),
                            sizeof o->text);
}

/* ---- events ------------------------------------------------------------- */

static size_t events_fill(rm_ocb_t *o, char *buf, size_t want)
{
    if (g_ring_head - o->ev_pos > RING_LINES) {
        o->ev_pos = g_ring_head - RING_LINES;
        o->ev_off = 0;
    }
    size_t n = 0;
    while (n < want && o->ev_pos < g_ring_head) {
        const char *line = g_ring[o->ev_pos % RING_LINES];
        size_t len = strlen(line);
        size_t take = len - o->ev_off;
        if (take > want - n)
            take = want - n;
        memcpy(buf + n, line + o->ev_off, take);
        n += take;
        o->ev_off += take;
        if (o->ev_off == len) {
            o->ev_pos++;
            o->ev_off = 0;
        }
    }
    return n;
}

static void reader_unlink(rm_ocb_t *o)
{
    for (rm_ocb_t **p = &g_readers; *p; p = &(*p)->next_reader) {
        if (*p == o) {
            *p = o->next_reader;
            return;
        }
    }
}

void rm_event(const char *line)
{
    char *slot = g_ring[g_ring_head % RING_LINES];
    size_t len = strlen(line);
    if (len > RING_LINE_MAX - 2)
        len = RING_LINE_MAX - 2;
    memcpy(slot, line, len);
    slot[len] = '\n';
    slot[len + 1] = '\0';
    g_ring_head++;

    static char buf[RING_LINES * 4];
    for (rm_ocb_t *o = g_readers; o; o = o->next_reader) {
        if (!o->held)
            continue;
        size_t n = events_fill(o, buf, o->held_nbytes < sizeof buf ? o->held_nbytes : sizeof buf);
        o->held = 0;
        if (MsgReply(o->held_rcvid, (long)n, buf, n) == -1)
            fprintf(stderr, "budgetd: events reply: %s\n", strerror(errno));
    }
}

/* ---- handlers ----------------------------------------------------------- */

static int rm_open(resmgr_context_t *ctp, io_open_t *msg, iofunc_attr_t *handle, void *extra)
{
    (void)extra;
    rm_node_t *node = (rm_node_t *)handle;
    int rc = iofunc_open(ctp, msg, &node->attr, NULL, NULL);
    if (rc != EOK)
        return rc;
    rm_ocb_t *o = calloc(1, sizeof *o);
    if (!o)
        return ENOMEM;
    o->node = node;
    memcpy(o->name, node->name, sizeof o->name);
    rc = iofunc_ocb_attach(ctp, msg, &o->base, &node->attr, NULL);
    if (rc != EOK) {
        free(o);
        return rc;
    }
    node->opens++;
    if (node->kind == RM_EVENTS) {
        /* Start at the oldest line held, so a reader opened just after
         * budgetd starts still sees the replay line. */
        o->ev_pos = g_ring_head > RING_LINES ? g_ring_head - RING_LINES : 0;
        o->next_reader = g_readers;
        g_readers = o;
    }
    return EOK;
}

static int rm_close_ocb(resmgr_context_t *ctp, void *reserved, iofunc_ocb_t *ocb)
{
    (void)reserved;
    rm_ocb_t *o = (rm_ocb_t *)ocb;
    if (o->held) {
        MsgError(o->held_rcvid, EBADF);
        o->held = 0;
    }
    if (o->node->kind == RM_EVENTS)
        reader_unlink(o);
    o->node->opens--;
    iofunc_ocb_detach(ctp, ocb);
    free(o);
    return EOK;
}

static int rm_read(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb)
{
    int nonblock = 0;
    int rc = iofunc_read_verify(ctp, msg, ocb, &nonblock);
    if (rc != EOK)
        return rc;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;
    rm_ocb_t *o = (rm_ocb_t *)ocb;
    size_t want = _IO_READ_GET_NBYTES(msg);

    if (o->node->kind == RM_EVENTS) {
        static char buf[RING_LINES * 4];
        if (want > sizeof buf)
            want = sizeof buf;
        size_t n = events_fill(o, buf, want);
        if (n == 0 && want > 0) {
            if (nonblock)
                return EAGAIN;
            if (o->held)
                return EBUSY; /* one waiting read per open */
            o->held = 1;
            o->held_rcvid = ctp->rcvid;
            o->held_nbytes = want;
            return _RESMGR_NOREPLY;
        }
        MsgReply(ctp->rcvid, (long)n, buf, n);
        return _RESMGR_NOREPLY;
    }

    /* ctl and group files: a fresh snapshot each time a read starts at 0,
     * so `cat` always sees one consistent picture. */
    if (ocb->offset == 0) {
        if (o->node->kind == RM_CTL)
            snap_ctl(o);
        else
            snap_group(o);
    }
    size_t off = (size_t)ocb->offset;
    size_t n = off < o->text_len ? o->text_len - off : 0;
    if (n > want)
        n = want;
    MsgReply(ctp->rcvid, (long)n, o->text + off, n);
    ocb->offset += (off_t)n;
    return _RESMGR_NOREPLY;
}

typedef struct {
    int err_line;
} apply_ctx_t;

static int apply_cmd(void *arg, const conf_cmd_t *cmd, int line)
{
    apply_ctx_t *a = arg;
    if (cmd->verb == CONF_CREATE && name_reserved(cmd->cfg.name)) {
        a->err_line = line;
        return EINVAL;
    }
    int rc = ctl_apply(g_core, cmd);
    if (rc)
        a->err_line = line;
    return rc;
}

static int rm_write(resmgr_context_t *ctp, io_write_t *msg, iofunc_ocb_t *ocb)
{
    int nonblock = 0;
    int rc = iofunc_write_verify(ctp, msg, ocb, &nonblock);
    if (rc != EOK)
        return rc;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;
    rm_ocb_t *o = (rm_ocb_t *)ocb;
    if (o->node->kind != RM_CTL)
        return EBADF;
    size_t nbytes = _IO_WRITE_GET_NBYTES(msg);
    if (nbytes > RM_WRITE_MAX)
        return E2BIG;
    static char text[RM_WRITE_MAX + 1];
    ssize_t got = resmgr_msgget(ctp, text, nbytes, sizeof(msg->i));
    if (got < 0)
        return errno;
    text[got] = '\0';

    /* Lines apply in order and stop at the first error; the ones before it
     * stay applied, like the config file at start. */
    apply_ctx_t a = { 0 };
    conf_err_t err;
    memset(&err, 0, sizeof err);
    rc = conf_parse_text(text, apply_cmd, &a, &err);
    rm_sync_groups();
    if (rc) {
        if (err.line)
            fprintf(stderr, "budgetd: ctl line %d col %d: %s\n", err.line, err.col, err.msg);
        else
            fprintf(stderr, "budgetd: ctl line %d: %s\n", a.err_line, strerror(rc));
        return rc;
    }
    MsgReply(ctp->rcvid, (long)nbytes, NULL, 0);
    return _RESMGR_NOREPLY;
}

/* devctl payload in and out. The reply carries the io_devctl_t reply header
 * followed by the data, as the client's devctl() expects. */
typedef union {
    budget_group_cfg_t cfg;
    budget_join_t      join;
    budget_info_t      info;
} rm_payload_t;

static int rm_devctl(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb)
{
    int rc = iofunc_devctl_default(ctp, msg, ocb);
    if (rc != _RESMGR_DEFAULT)
        return rc;
    rm_ocb_t *o = (rm_ocb_t *)ocb;
    if (o->node->kind != RM_CTL)
        return ENOTTY;

    int32_t dcmd = msg->i.dcmd;
    size_t need;
    switch (dcmd) {
    case DCMD_BUDGET_CREATE:
    case DCMD_BUDGET_MODIFY: need = sizeof(budget_group_cfg_t); break;
    case DCMD_BUDGET_DELETE:
    case DCMD_BUDGET_JOIN:
    case DCMD_BUDGET_LEAVE:  need = sizeof(budget_join_t); break;
    case DCMD_BUDGET_INFO:   need = sizeof(budget_info_t); break;
    case DCMD_BUDGET_LOCK:   need = 0; break;
    default:                 return ENOTTY;
    }
    if (msg->i.nbytes < need)
        return EINVAL;

    rm_payload_t in;
    memset(&in, 0, sizeof in);
    if (need > 0) {
        ssize_t got = resmgr_msgget(ctp, &in, need, sizeof(msg->i));
        if (got < 0)
            return errno;
        if ((size_t)got < need)
            return EINVAL;
    }

    struct {
        struct _io_devctl_reply o;
        budget_info_t info;
    } reply;
    memset(&reply, 0, sizeof reply);
    size_t out_bytes = 0;

    switch (dcmd) {
    case DCMD_BUDGET_CREATE:
        in.cfg.name[BUDGET_NAME_MAX] = '\0';
        rc = name_reserved(in.cfg.name) ? EINVAL : core_create(g_core, &in.cfg);
        if (rc == 0)
            rm_sync_groups();
        break;
    case DCMD_BUDGET_MODIFY:
        in.cfg.name[BUDGET_NAME_MAX] = '\0';
        rc = core_modify(g_core, &in.cfg);
        break;
    case DCMD_BUDGET_DELETE:
        in.join.group[BUDGET_NAME_MAX] = '\0';
        rc = core_delete(g_core, in.join.group);
        if (rc == 0)
            rm_sync_groups();
        break;
    case DCMD_BUDGET_JOIN:
        in.join.group[BUDGET_NAME_MAX] = '\0';
        rc = core_join(g_core, &in.join);
        break;
    case DCMD_BUDGET_LEAVE:
        in.join.group[BUDGET_NAME_MAX] = '\0';
        rc = core_leave(g_core, &in.join);
        break;
    case DCMD_BUDGET_INFO:
        in.info.cfg.name[BUDGET_NAME_MAX] = '\0';
        rc = core_info(g_core, in.info.cfg.name, &reply.info);
        out_bytes = sizeof reply.info;
        break;
    default: /* DCMD_BUDGET_LOCK */
        rc = core_lock(g_core);
        break;
    }
    if (rc)
        return rc;
    reply.o.ret_val = 0;
    reply.o.nbytes = (uint32_t)out_bytes;
    MsgReply(ctp->rcvid, EOK, &reply, sizeof reply.o + out_bytes);
    return _RESMGR_NOREPLY;
}

/* A client blocked in an events read got a signal or timed out: release it. */
static int rm_unblock(resmgr_context_t *ctp, io_pulse_t *msg, iofunc_ocb_t *ocb)
{
    int rc = iofunc_unblock_default(ctp, msg, ocb);
    if (rc != _RESMGR_DEFAULT)
        return rc;
    rm_ocb_t *o = (rm_ocb_t *)ocb;
    if (o->held && o->held_rcvid == ctp->rcvid) {
        o->held = 0;
        MsgError(ctp->rcvid, EINTR);
    }
    return _RESMGR_NOREPLY;
}

/* ---- attach and detach -------------------------------------------------- */

static int attach_node(rm_node_t *node, int kind, const char *name, const char *path, mode_t mode)
{
    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof rattr);
    rattr.nparts_max = 1;
    rattr.msg_max_size = 2048; /* bigger writes are fetched with resmgr_msgget */
    iofunc_attr_init(&node->attr, S_IFCHR | mode, NULL, NULL);
    node->kind = kind;
    snprintf(node->name, sizeof node->name, "%s", name);
    node->id = resmgr_attach(g_dpp, &rattr, path, _FTYPE_ANY, 0, &g_connect, &g_io, &node->attr);
    if (node->id == -1)
        return errno;
    return 0;
}

int rm_init(dispatch_t *dpp)
{
    g_dpp = dpp;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &g_connect, _RESMGR_IO_NFUNCS, &g_io);
    g_connect.open = rm_open;
    g_io.read = rm_read;
    g_io.write = rm_write;
    g_io.close_ocb = rm_close_ocb;
    g_io.devctl = rm_devctl;
    g_io.unblock = rm_unblock;
    for (int i = 0; i < RM_GROUP_NODES; i++)
        g_groups[i].id = -1;

    int rc = attach_node(&g_ctl, RM_CTL, "", BUDGET_PATH_CTL, S_IRUSR | S_IWUSR);
    if (rc) {
        fprintf(stderr, "budgetd: attach %s: %s\n", BUDGET_PATH_CTL, strerror(rc));
        return rc;
    }
    rc = attach_node(&g_events, RM_EVENTS, "", BUDGET_PATH_EVENTS, S_IRUSR | S_IRGRP | S_IROTH);
    if (rc) {
        fprintf(stderr, "budgetd: attach %s: %s\n", BUDGET_PATH_EVENTS, strerror(rc));
        return rc;
    }
    return 0;
}

void rm_set_core(budget_core_t *c)
{
    g_core = c;
}

void rm_sync_groups(void)
{
    budget_info_t info;
    /* Detach paths whose group is gone. Readers already open keep working
     * (_RESMGR_DETACH_PATHNAME) and see end of file. */
    for (int i = 0; i < RM_GROUP_NODES; i++) {
        rm_node_t *g = &g_groups[i];
        if (g->id == -1 || core_info(g_core, g->name, &info) == 0)
            continue;
        if (resmgr_detach(g_dpp, g->id, _RESMGR_DETACH_PATHNAME) == -1)
            fprintf(stderr, "budgetd: detach group %s: %s\n", g->name, strerror(errno));
        g->id = -1;
    }
    int n = core_ngroups(g_core);
    for (int k = 0; k < n; k++) {
        if (core_info_at(g_core, k, &info))
            continue;
        const char *name = info.cfg.name;
        if (name_reserved(name))
            continue;
        int have = 0, slot = -1;
        for (int i = 0; i < RM_GROUP_NODES; i++) {
            if (g_groups[i].id != -1 && strcmp(g_groups[i].name, name) == 0)
                have = 1;
            if (slot == -1 && g_groups[i].id == -1 && g_groups[i].opens == 0)
                slot = i;
        }
        if (have)
            continue;
        if (slot == -1) {
            fprintf(stderr, "budgetd: no free node for group %s\n", name);
            continue;
        }
        char path[sizeof BUDGET_PATH_ROOT + BUDGET_NAME_MAX + 2];
        snprintf(path, sizeof path, "%s/%s", BUDGET_PATH_ROOT, name);
        int rc = attach_node(&g_groups[slot], RM_GROUP, name, path, S_IRUSR | S_IRGRP | S_IROTH);
        if (rc)
            fprintf(stderr, "budgetd: attach %s: %s\n", path, strerror(rc));
    }
}
