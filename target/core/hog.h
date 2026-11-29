/*
 * hog.h - the attack-program language of design section 10. One parser
 * serves the simulator (host/sim/hog_exec.c), the target `hog` tool
 * (target/tools/hog_main.c), the `hogcheck` gate and the red-team
 * pre-screen.
 *
 * Frozen 2026-11-29.
 *
 * Semantics, shared by both executors:
 *   spin D           use D of CPU time on this thread (CPU time, not wall time)
 *   sleep D          block for D of wall time
 *   setprio P        set this thread's own priority to P
 *   spawn N inherit {B} | spawn N prio P {B}
 *                    start N threads that each run B and exit; does not wait
 *   thread {B}       same as spawn 1 inherit {B}
 *   fork N {B}       start N child processes whose main thread runs B at the
 *                    caller's priority and exits; does not wait
 *   edge ON OFF N    N times: sleep until the next multiple of ON+OFF since
 *                    the process started, then spin ON
 *   send NAME N D    N times (or forever): send one message to the server
 *                    called NAME asking for D of its CPU time, block for the reply
 *   repeat N {B}     run B N times (or forever)
 * Layout: one statement per line, or several on one line separated by ';'.
 * A block is "{ ... }" on one line (e.g. `repeat 5 { spin 1ms; sleep 9ms }`)
 * or "{" ending a line and "}" alone on a later line. '#' starts a comment.
 * hog_prog_t is about 70 KB: declare it static or on the heap.
 *
 * When a thread reaches the end of its block it exits. When the main thread
 * reaches the end of the program, the process waits for every thread and
 * child it started, then exits. Both executors kill the program after
 * HOG_KILL_NS of wall time.
 *
 * Static safety limits, checked by hog_parse (counts multiply through
 * enclosing finite repeat, spawn and fork counts; any spawn, thread or fork
 * under `repeat forever` is rejected because it is unbounded):
 *   total threads created <= HOG_MAX_THREADS, total processes forked <=
 *   HOG_MAX_FORKS, block depth <= HOG_MAX_DEPTH, priorities in
 *   HOG_PRIO_MIN..HOG_PRIO_MAX, every count >= 1, every DUR in 1 us..60 s.
 */
#ifndef BUDGET_HOG_H
#define BUDGET_HOG_H

#include <stdint.h>

#define HOG_MAX_THREADS 256
#define HOG_MAX_FORKS   32
#define HOG_MAX_DEPTH   8
#define HOG_PRIO_MIN    1
#define HOG_PRIO_MAX    62
#define HOG_MAX_NODES   1024
#define HOG_MAX_TEXT    65536             /* longer programs are rejected */
#define HOG_KILL_NS     (60LL * 1000 * 1000 * 1000)
#define HOG_FOREVER     (-1)
#define HOG_NAME_MAX    15

typedef enum {
    HOG_SPIN = 1, HOG_SLEEP, HOG_SETPRIO, HOG_SPAWN, HOG_THREAD, HOG_FORK,
    HOG_EDGE, HOG_SEND, HOG_REPEAT
} hog_op_t;

/* Nodes live in one array; blocks are singly linked lists of indices. */
typedef struct {
    hog_op_t op;
    int32_t  line;                 /* 1-based source line */
    int64_t  a_ns;                 /* spin, sleep: D. edge: ON. send: D */
    int64_t  b_ns;                 /* edge: OFF */
    int32_t  count;                /* spawn, fork, edge, send, repeat: N or HOG_FOREVER */
    int32_t  prio;                 /* setprio: P. spawn: P, or 0 for inherit */
    char     name[HOG_NAME_MAX + 1]; /* send: server name ([A-Za-z0-9_-]) */
    int32_t  body;                 /* first node of the block, -1 if none */
    int32_t  next;                 /* next node in the same block, -1 at the end */
} hog_node_t;

typedef struct {
    hog_node_t nodes[HOG_MAX_NODES];
    int32_t    nnodes;
    int32_t    root;               /* first top-level node, -1 for an empty program */
    int32_t    threads;            /* static total of threads created (main threads not counted) */
    int32_t    forks;              /* static total of processes forked */
    int32_t    depth;              /* deepest block nesting (top level = 0) */
    int32_t    min_prio, max_prio; /* over setprio and spawn prio; 0 if none */
    int32_t    sends;              /* 1 if any send statement */
} hog_prog_t;

typedef struct {
    int  line, col;                /* 1-based */
    char msg[96];
} hog_err_t;

/* Parse and check. Returns 0, or EINVAL with err filled (E2BIG when a safety
 * limit is broken, so callers can tell "bad syntax" from "too big"). */
int hog_parse(const char *text, hog_prog_t *out, hog_err_t *err);

/* Print a program back in canonical form (one statement per line, blocks
 * on one line). Same return convention as snprintf. Parsing the output
 * gives an identical program; the fuzz test relies on that. */
int hog_print(char *buf, int cap, const hog_prog_t *p);

#endif /* BUDGET_HOG_H */
