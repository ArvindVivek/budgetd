/*
 * sim.h - the host scheduler simulator (design section 11): a discrete-event
 * model of one QNX node that runs the real portable core through plat_ops_t.
 *
 * Model (decided before any code; change it only to match the VM):
 *   - Time is integer ns from 0. One seed drives sim_rand(). Nothing in a
 *     pass/fail decision uses floating point.
 *   - Timed items (sleeps, wake_at, kills, restarts) sit in a priority queue
 *     ordered by (time, sequence). They, CPU-time timers and sporadic
 *     budgets are looked at only on tick boundaries (multiples of tick_ns),
 *     which reproduces leak L1. A spin finishes at its exact instant.
 *   - Per CPU, the READY thread with the highest effective priority whose
 *     runmask allows that CPU runs. FIFO within a priority: a preempted thread
 *     keeps its place at the head, a thread that becomes READY or whose
 *     priority changes goes to the tail (a RUNNING thread that is raised keeps
 *     running). Preemption is immediate; a context switch costs 0.
 *   - Thread states are the plat.h ones; OTHER covers sleeping, waiting for
 *     children, and a dead budgetd.
 *   - Every non-blocking hog statement (setprio, spawn, thread, fork, a failed
 *     send) costs SIM_OP_NS of CPU per thread or process it makes, so no
 *     program can loop in zero time. A send whose server is gone (or goes
 *     away before replying) ends that send statement, even `send forever`.
 *   - Messages (msg.c): a server thread is RECEIVE-blocked on a channel.
 *     MsgSend makes the sender SEND-blocked (queued by priority) or, when the
 *     server is waiting, REPLY-blocked at once; blocked_pid is the server's
 *     pid. While a server thread serves a message on a normal channel its
 *     effective priority is max(client's effective priority, highest
 *     SEND-queued sender), even below its own priority, re-evaluated whenever
 *     those change (inherit_follow = 1). With inherit_follow = 0 it is fixed
 *     at receive time and only raised by new senders. fixed_priority channels
 *     never change it. set_prio changes real_prio only.
 *   - SCHED_SPORADIC (simplified): a thread runs at hi until it has used
 *     budget at hi in the current period, then at lo; the budget refills at
 *     each period boundary counted from set_sporadic. Both checks are made on
 *     ticks. set_prio on a sporadic thread changes hi.
 *   - Processes: fork and exit queue BUDGET_PULSE_PROC (pid) to budgetd.
 *     Children inherit the parent's runmask and run at the forking thread's
 *     real priority; spawn inherit means the creator's real priority. Pids
 *     are never reused.
 *   - One CPU-time timer per process clock: a second cpu_timer_create on the
 *     same pid, or one on a clock the process took itself (own_timer), gets
 *     EAGAIN.
 *   - Budgetd (plat_sim.c) is a simulated thread, FIFO 60 on CPU 0 by
 *     default. Pulses queue to it; when it runs it calls core_pulse once per
 *     pulse. Cost: pulse_cost_ns (20 us) per pulse, charged at the first
 *     platform call other than now_ns that the handler makes (so the core's
 *     reaction time, measured from its first now_ns, includes the receive
 *     and thread walk), plus call_cost_ns (3 us) before every set_prio and
 *     set_sporadic, which takes effect at that instant. now_ns() moves while
 *     the handler runs because the simulation really advances (other CPUs
 *     keep running). Its CPU time is accounted like any thread's. Commands
 *     the scenario runner issues (core_create, core_join) run at the current
 *     instant and cost nothing.
 *   - The loop (the protected task) is a built-in thread: absolute releases
 *     at first + k*T (tick quantized; a release already past starts at
 *     once), e of CPU per release. Per release it records release, start (the
 *     first instant it runs), end, delay = start - release, response = end -
 *     release, miss = response > T. Releases whose deadline passed before the
 *     run ended but that never started or finished get start/end -1 and a
 *     delay/response lower bound of (end of run - release); they are misses.
 *
 * A sim_t is self-contained (no globals except the J0 cache in scenarios.c),
 * so tests can run several in one binary. Nothing here depends on tests/.
 *
 * ------------------------------------------------------------------------
 * The .scn format (tests/sim/S*.scn)
 *
 * One `key = value` per line. A line whose first non-blank character is '#'
 * is a comment; there are no trailing comments. Durations are an integer or
 * decimal number with a unit ns, us, ms or s ("0.5ms", "20us"; a bare 0 is
 * allowed). CPU lists are comma-separated CPU numbers ("1", "0,1").
 *
 * Top-level keys (defaults in brackets):
 *   name = S2                   scenario name [the file name]
 *   seconds = 10                simulated run length [10]
 *   seed = 1                    [1]
 *   cpus = 2                    CPU count, 1..SIM_MAX_CPUS [2]
 *   tick = 1ms                  P [1ms]
 *   reaction_cap = 0.5ms        R_cap [0.5ms]
 *   budgetd = 1                 0 runs without budgetd [1]
 *   budgetd_prio = 60, budgetd_cpus = 0
 *   pulse_cost = 20us, call_cost = 3us
 *   loop = 1                    0 runs without the loop [1]
 *   loop_prio = 20, loop_cpus = 1, loop_period = 10ms, loop_work = 1ms,
 *   loop_first = 10ms           first release [loop_period]
 *   inherit_follow = 1          see the message model above [1]
 *   phase = 0 | random          when the groups are created (their window
 *                               origin): 0, or seeded in [0, largest W) [0]
 *   replicate = N               copy every group and hog line N times; copy i
 *                               of name X is called X<i> (i from 1) [1]
 *   crash_at = 1s               kill budgetd (core_free, journal kept) inside
 *   crash_after = 4               the first demotion at or after crash_at,
 *   restart_after = 3ms           right after its crash_after-th set_prio;
 *                               then core_new + core_start restart_after later
 *   attacks = tests/attacks     run every *.hog there instead (S10), with
 *   setup = auto|s2|s11c          this built-in setup
 * Records (the value is a name followed by field=value words):
 *   group = NAME window=10ms budget=2ms critical=0 critical_prio=0 bg=5
 *           mode=demote|sporadic demote_senders=0|1 after=0
 *           after=3ms creates the group 3 ms after the one before it, so
 *           their windows are out of phase (as on the VM, where each
 *           `budget create` is its own command)
 *   server = NAME prio=10 cpus=1 fixed=0|1 join=GROUP|-
 *           one process with one thread that serves a channel called NAME;
 *           each message costs the work its sender asks for
 *   hog = NAME prio=30 cpus=1 join=GROUP|- start=0 jitter=0 own_timer=0|1
 *           (file=PATH | prog=TEXT)   prog= takes the rest of the line and
 *           must come last; start is counted from the phase, jitter adds a
 *           seeded offset in [0, jitter)
 * Arms: `arm = NAME` starts an arm. Lines before the first arm are common;
 * each arm runs them plus its own lines (later keys win, records add up).
 * A file with no arm line has one unnamed arm.
 * Pass rules (all that are present must hold):
 *   expect_misses = 0           at most this many deadline misses
 *   expect_loop_misses = 1      at least this many misses (attack reproduced)
 *   expect_miss_min_ppm = N     miss rate >= N parts per million
 *   expect_delay = B | B+E      max delay <= B, or <= B + S + P + R_cap
 *   expect_leak = L             leak audit: in every window of every group,
 *                               the CPU its members used at or above the
 *                               loop's priority on the loop's CPUs is <= L_g
 *                               (bound_leak_ns; + S + P + R_cap for an
 *                               escape-type program). This checks the term
 *                               the bound is built from, whatever the phase
 *                               of the loop, so it catches a leak the loop
 *                               happened not to feel
 *   expect_breach_events = 0    at most this many core `breach` events
 *   expect_escape = E           every thread born into a DEMOTED group is
 *                               demoted within S + P + R_cap of its birth
 *   expect_child_join = W       every forked child joins its parent's group
 *                               within the largest W of its birth
 *   expect_inherit_seen = GROUP some SERVER member thread of GROUP had
 *                               prio != real_prio while GROUP was DEMOTED
 *   expect_restore = W          after the restart no thread stays at its bg
 *                               priority longer than the largest W
 *   expect_poll = 1             some group was in poll mode
 * B, S and R_cap come from bound_compute over core_bound_groups() (sampled
 * before a crash and at the end, largest B kept), tick and reaction_cap
 * above, S = largest W / 2, and J0 = the max delay of the built-in S0 setup
 * (loop alone) run with the same seed. No pass rule hard-codes a number.
 */
#ifndef BUDGET_SIM_H
#define BUDGET_SIM_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "plat.h"
#include "core.h"
#include "hog.h"

#define SIM_MAX_CPUS     4
#define SIM_MAX_PROCS    512
#define SIM_MAX_THREADS  2048
#define SIM_MAX_CHANS    8
#define SIM_MAX_WAKES    96
#define SIM_MAX_TIMERS   160
#define SIM_PULSE_RING   4096
#define SIM_MAX_GROUPS   16
#define SIM_MAX_HOGS     20
#define SIM_MAX_SERVERS  4
#define SIM_MAX_ARMS     8
#define SIM_PID_BASE     100
#define SIM_PRIO_MAX     63

/* QNX policy numbers (plat.h passes them through). */
#define SIM_SCHED_FIFO     1
#define SIM_SCHED_SPORADIC 4

/* CPU charged for a hog statement that neither spins nor blocks (see the
 * model): small next to a tick, large enough that a tight setprio loop
 * still advances time by a million steps per simulated second at most. */
#define SIM_OP_NS 1000

#define SIM_MS(x) ((int64_t)(x) * 1000000LL)
#define SIM_US(x) ((int64_t)(x) * 1000LL)
#define SIM_S(x)  ((int64_t)(x) * 1000000000LL)

typedef struct sim sim_t;
typedef struct sim_thread sim_thread_t;

/* Called when the thread is RUNNING and has no CPU work left. It must spin
 * (sim_spin), block (sim_sleep_until, a message call, sim_block) or exit. */
typedef void (*sim_step_fn)(sim_t *s, sim_thread_t *t);

typedef enum { SIM_TK_PLAIN = 0, SIM_TK_LOOP, SIM_TK_HOG, SIM_TK_SERVER, SIM_TK_BUDGETD } sim_kind_t;

/* One hog block being run: pc is the next node, owner the repeat (or -1). */
typedef struct { int32_t pc, owner, left; } sim_frame_t;

struct sim_thread {
    int32_t  idx, pid, tid;
    int      alive, kind;
    int32_t  real_prio, prio, policy, state, blocked_pid;
    uint32_t runmask;
    int      cpu;               /* CPU it runs on, -1 when not RUNNING */
    int      busy;              /* its step spans simulated time (budgetd's handler) */
    int64_t  start_ns, cpu_ns;
    int64_t  work_ns;           /* CPU left in the current spin; 0 = needs a step */
    uint64_t seq;               /* FIFO order within a priority */
    uint32_t sleep_gen;
    sim_step_fn step;
    void    *arg;
    /* messages */
    int32_t  chan;              /* channel it waits on (RECEIVE) or sent to (SEND/REPLY), -1 */
    int64_t  msg_work;          /* sender: work asked for */
    int32_t  client;            /* server: idx of the client being served, -1 */
    int32_t  boost;             /* server: priority fixed at receive (inherit_follow 0) */
    uint64_t send_seq;
    int      send_err;          /* sender: the server went away before replying */
    int32_t  newp;              /* scratch for the priority pass */
    /* sporadic: hi is real_prio; sp_low is set on a tick once the budget is used */
    int32_t  sp_low, sp_lo;
    int64_t  sp_budget, sp_period, sp_used, sp_next;
    /* hog interpreter */
    sim_frame_t frames[HOG_MAX_DEPTH + 2];
    int      nframes, is_main;
    int32_t  op_node, op_left, op_phase;
    /* loop */
    int      phase;
    /* measurements */
    int64_t  real_since_ns;     /* last change of real_prio */
    int64_t  esc_birth_ns;      /* above bg while its group was DEMOTED since, -1 otherwise */
    int32_t  esc_bg, esc_group; /* that group's bg_prio and index in core_info_at order */
};

typedef struct {
    int      used, alive;
    int32_t  pid, parent, next_tid;
    int64_t  start_ns, end_ns, cpu_ns;
    int64_t  hi_cpu_ns;         /* CPU used at or above s->hi_prio on a CPU in s->hi_mask */
    int64_t  hi_mark_ns;        /* hi_cpu_ns at its group's last window edge (scenarios.c) */
    int64_t  hi_edge_ns;        /* hi_cpu_ns when budgetd took the pulse it is handling */
    int64_t  join_ns;           /* when the core joined it as a child (scenarios.c), -1 */
    int      nlive, nchildren;  /* live threads, live child processes */
    int      main_waiting;      /* the hog main thread finished and waits */
    int      clock_taken;       /* a CPU-time timer exists on this clock */
    const hog_prog_t *prog;
    uint32_t runmask;
    char     name[16];
} sim_proc_t;

typedef struct {
    int      used, fixed;
    int32_t  pid;
    char     name[16];
} sim_chan_t;

/* struct plat_timer, opaque to the core. */
struct plat_timer {
    int      used, armed;
    int32_t  pid, cookie;
    int64_t  base_cpu, delta;
};

typedef struct {
    int      used;
    int32_t  code, value;
    int64_t  abs_ns;
    uint32_t gen;
} sim_wake_t;

typedef struct {
    int64_t  time;
    uint64_t seq;
    int32_t  kind, a;
    uint32_t gen;
} sim_item_t;

enum { SIM_IT_SLEEP = 1, SIM_IT_WAKE, SIM_IT_KILL, SIM_IT_RESTART };

typedef struct {
    int64_t seq, release_ns, start_ns, end_ns, delay_ns, response_ns;
    int     miss;
} sim_rec_t;

typedef struct {
    void (*thread_new)(sim_t *s, sim_thread_t *t, void *arg);
    /* Every change of a thread's own priority; by_bd is 1 for budgetd's set_prio. */
    void (*prio_set)(sim_t *s, sim_thread_t *t, int32_t old, int32_t prio, int by_bd, void *arg);
    void (*tick)(sim_t *s, void *arg);
    void (*event)(sim_t *s, const char *line, void *arg);
    void (*crash)(sim_t *s, void *arg);   /* budgetd dies; its core is still readable */
    /* after core_start on a restart, where budgetd reapplies its config
     * file (groups and joins by pid), as target/qnx/main.c does */
    void (*restart)(sim_t *s, void *arg);
    void *arg;
} sim_hooks_t;

struct sim {
    int      ncpus, inherit_follow;
    int      dirty, prio_dirty;  /* a reschedule / priority pass is needed */
    int64_t  now, tick_ns, next_tick;
    uint64_t seq, rng;
    sim_thread_t *th;           /* SIM_MAX_THREADS */
    int32_t  nthreads;          /* slots used (never reused) */
    int32_t *live;              /* indices of live threads */
    int32_t  nlive;
    sim_proc_t *procs;          /* SIM_MAX_PROCS, pid = SIM_PID_BASE + index */
    int32_t  nprocs;
    sim_thread_t *running[SIM_MAX_CPUS];
    sim_chan_t chans[SIM_MAX_CHANS];
    sim_item_t *items;          /* binary heap */
    int32_t  nitems, cap_items;
    int64_t  errors;            /* step-contract violations, failed creations */
    int32_t  hi_prio;           /* leak audit: the protected priority (0 = off) */
    uint32_t hi_mask;           /* leak audit: the protected CPUs */
    sim_hooks_t hooks;

    struct {                    /* the protected loop */
        int      present;
        int32_t  tidx;
        int64_t  period, work, first, k, cur_start;
        sim_rec_t *recs;
        int32_t  nrecs, cap;
        int      finished;
    } loop;

    struct {                    /* budgetd (plat_sim.c) */
        int      present, dead, in_handler, fixed_pending;
        int32_t  pid, tidx;
        budget_core_t *core;
        core_opts_t opts;
        plat_ops_t ops;
        void    *jmem;
        size_t   jsize;
        int64_t  pulse_cost_ns, call_cost_ns;
        int32_t  pq_code[SIM_PULSE_RING], pq_value[SIM_PULSE_RING];
        uint32_t pq_head, pq_len;
        int64_t  pulses, dropped;
        sim_wake_t wakes[SIM_MAX_WAKES];
        struct plat_timer timers[SIM_MAX_TIMERS];
        int64_t  nevents, nbreach;
        FILE    *events_out;
        /* crash and restart (S8) */
        int64_t  crash_at, restart_after;
        int32_t  crash_after, crash_count;
        int      crash_pending, crashed, restarted;
        int64_t  crash_ns, restart_ns;
    } bd;
};

/* ---- sched.c ---- */
sim_t   *sim_new(int ncpus, uint32_t seed, int64_t tick_ns);
void     sim_free(sim_t *s);
uint32_t sim_rand(sim_t *s);
void     sim_run_until(sim_t *s, int64_t abs_ns);        /* advance the whole node */
int64_t  sim_tick_ceil(const sim_t *s, int64_t abs_ns);  /* first tick at or after abs_ns */

int32_t       sim_proc_new(sim_t *s, int32_t parent, const char *name, uint32_t runmask); /* pid or -1 */
sim_proc_t   *sim_proc(sim_t *s, int32_t pid);           /* NULL if unknown (dead ones too) */
void          sim_proc_kill(sim_t *s, int32_t pid);      /* SIGKILL: threads gone, PROC pulse */
sim_thread_t *sim_thread_new(sim_t *s, int32_t pid, int32_t prio, uint32_t runmask,
                             int kind, sim_step_fn step, void *arg);  /* READY; NULL if full */
sim_thread_t *sim_thread_find(sim_t *s, int32_t pid, int32_t tid);   /* live only */
void          sim_thread_exit(sim_t *s, sim_thread_t *t);
/* Exit p if its threads are gone, or its waiting main thread is the last
 * one and no child is alive. */
void          sim_proc_check(sim_t *s, sim_proc_t *p);
int32_t       sim_base_prio(const sim_thread_t *t);      /* own priority, after sporadic drop */

void sim_spin(sim_t *s, sim_thread_t *t, int64_t ns);
void sim_sleep_until(sim_t *s, sim_thread_t *t, int64_t abs_ns);  /* wakes on the tick at or after */
void sim_block(sim_t *s, sim_thread_t *t, int state);
void sim_make_ready(sim_t *s, sim_thread_t *t);
void sim_set_prio(sim_t *s, sim_thread_t *t, int32_t prio, int by_bd);
void sim_set_sporadic(sim_t *s, sim_thread_t *t, int32_t hi, int32_t lo,
                      int64_t budget_ns, int64_t period_ns);
/* Advance until t used ns more CPU. It may carry the clock past the end of
 * the enclosing sim_run_until, so a handler's cost is never cut short. */
void sim_burn(sim_t *s, sim_thread_t *t, int64_t ns);
void sim_at(sim_t *s, int64_t abs_ns, int32_t kind, int32_t a, uint32_t gen);

/* The loop. Records go to s->loop.recs; sim_loop_finish closes them at now. */
int  sim_loop_start(sim_t *s, int32_t prio, uint32_t runmask, int64_t period_ns,
                    int64_t work_ns, int64_t first_ns);
void sim_loop_finish(sim_t *s);
int  sim_loop_csv(const sim_t *s, FILE *f);

/* ---- msg.c ---- */
int  sim_chan_new(sim_t *s, const char *name, int32_t pid, int fixed);   /* id or -1 */
int  sim_chan_find(const sim_t *s, const char *name);                     /* id or -1 */
int  sim_msg_send(sim_t *s, sim_thread_t *c, int chan, int64_t work_ns);  /* 0 (blocked) or ESRCH */
void sim_msg_receive(sim_t *s, sim_thread_t *srv, int chan);
void sim_msg_reply(sim_t *s, sim_thread_t *srv);
void sim_msg_update_prios(sim_t *s);
void sim_msg_thread_gone(sim_t *s, sim_thread_t *t);
void sim_msg_proc_gone(sim_t *s, int32_t pid);            /* closes its channels */
/* A server process: one thread at prio that serves channel `name`. Returns pid. */
int32_t sim_server_start(sim_t *s, const char *name, int32_t prio, uint32_t runmask, int fixed);

/* ---- hog_exec.c ---- */
/* Start prog as a new process whose main thread runs at prio on runmask. The
 * program must outlive the run. Returns the pid, or -1. */
int32_t sim_hog_start(sim_t *s, const hog_prog_t *prog, int32_t prio, uint32_t runmask,
                      const char *name);
int     sim_hog_escape_type(const hog_prog_t *prog);  /* uses setprio, spawn prio or fork */

/* ---- plat_sim.c ---- */
/* Create the budgetd process and thread and a core over the sim (core_new +
 * core_start). opts->tick_ns should equal the sim tick. */
int  sim_bd_start(sim_t *s, int32_t prio, uint32_t runmask, const core_opts_t *opts);
void sim_bd_stop(sim_t *s);                 /* core_free and journal release at teardown */
void sim_bd_pulse(sim_t *s, int32_t code, int32_t value);   /* queue to budgetd (dropped if none) */
void sim_bd_tick(sim_t *s);                 /* CPU-time timers, called on every tick */
void sim_bd_item(sim_t *s, const sim_item_t *it);           /* WAKE and RESTART items */
const plat_ops_t *sim_plat(sim_t *s);
void sim_bd_crash_plan(sim_t *s, int64_t at_ns, int32_t after, int64_t restart_after_ns);

/* ---- scenarios.c ---- */
typedef struct {
    char     name[16];
    budget_group_cfg_t cfg;
    int64_t  after_ns;   /* created this long after the group before it */
} sim_group_spec_t;

typedef struct {
    char     name[16], join[16];
    int32_t  prio;
    uint32_t runmask;
    int64_t  start_ns, jitter_ns;
    int      own_timer;
    char    *text;              /* heap copy of the program */
    char     source[160];       /* file path or "inline" */
} sim_hog_spec_t;

typedef struct {
    char     name[16], join[16];
    int32_t  prio;
    uint32_t runmask;
    int      fixed;
} sim_server_spec_t;

typedef struct {
    char     name[32];
    int64_t  run_ns, tick_ns, reaction_cap_ns, pulse_cost_ns, call_cost_ns;
    uint32_t seed;
    int      ncpus, budgetd, loop, inherit_follow, phase_random, replicate;
    int      kernel_timer;      /* mode = timer: budgetd -m timer (default 0: poll every tick) */
    int32_t  bd_prio, loop_prio;
    uint32_t bd_mask, loop_mask;
    int64_t  loop_period_ns, loop_work_ns, loop_first_ns;
    int64_t  crash_at_ns, restart_after_ns;
    int32_t  crash_after;
    sim_group_spec_t groups[SIM_MAX_GROUPS];
    int      ngroups;
    sim_hog_spec_t hogs[SIM_MAX_HOGS];
    int      nhogs;
    sim_server_spec_t servers[SIM_MAX_SERVERS];
    int      nservers;
    char     attacks[160], setup[8];
    /* pass rules; -1 = absent */
    int64_t  ex_misses, ex_loop_misses, ex_miss_min_ppm, ex_breach_events;
    int      ex_delay;          /* 0 none, 1 B, 2 B+E */
    int      ex_escape, ex_child_join, ex_restore, ex_poll, ex_leak;
    char     ex_inherit[16];
} sim_cfg_t;

/* A parsed .scn: its lines, split into arms. */
typedef struct {
    char    *text;              /* heap copy, lines NUL-terminated in place */
    char   **lines;
    int     *line_arm;          /* -1 common, else arm index */
    int     *line_no;
    int      nlines;
    char     arms[SIM_MAX_ARMS][16];
    int      narms;             /* 0 = one unnamed arm */
    char     path[160];
} sim_scn_t;

typedef struct {
    char     name[48];
    uint32_t seed;
    int64_t  run_ns;
    int64_t  releases, misses, max_delay_ns, max_response_ns;
    int64_t  j0_ns, bound_ns, response_bound_ns, escape_ns, rule_ns, window_ns;
    int      poll, escape_type, breach, pass;
    int64_t  breach_events, demotions, escapes, max_reaction_ns;
    int64_t  hog_cpu_ns, bd_cpu_ns, share_ppm, max_escape_ns, max_child_join_ns, children;
    int64_t  max_bg_after_restart_ns;
    /* leak audit: the window with the largest (leak - rule); -1 = no window seen */
    int64_t  max_leak_ns, leak_rule_ns;
    int      inherit_seen, restarted;
    int64_t  sim_errors;
    char     why[160];          /* first failed rule, or "" */
} sim_result_t;

typedef struct {
    FILE    *csv, *events;      /* optional outputs */
    int64_t  seed;              /* -1 keeps the file's */
    int64_t  run_ns;            /* -1 keeps the file's */
    int      inherit_follow;    /* -1 keeps the file's */
} sim_run_opts_t;

void sim_run_opts_init(sim_run_opts_t *o);
int  sim_scn_parse(const char *text, const char *path, sim_scn_t *out, char *err, size_t errcap);
int  sim_scn_load(const char *path, sim_scn_t *out, char *err, size_t errcap);
void sim_scn_free(sim_scn_t *scn);
int  sim_scn_narms(const sim_scn_t *scn);                 /* at least 1 */
/* Build arm i's configuration (heap parts freed by sim_cfg_free). */
int  sim_scn_config(const sim_scn_t *scn, int arm, sim_cfg_t *cfg, char *err, size_t errcap);
void sim_cfg_free(sim_cfg_t *cfg);
/* The built-in setups for one program: "s2" or "s11c" ("auto" picks s11c
 * when the program sends). The program text is copied into the config. */
int  sim_setup_config(const char *setup, const char *hog_text, const char *hog_source,
                      sim_cfg_t *cfg, char *err, size_t errcap);
/* Run one configuration. 0 when the run completed (whatever the verdict),
 * else EINVAL with res->why set. */
int  sim_run(const sim_cfg_t *cfg, const sim_run_opts_t *o, sim_result_t *res);
int64_t sim_j0(uint32_t seed);                           /* the S0 baseline, cached per seed */
int  sim_result_json(const sim_result_t *r, char *buf, size_t cap);
char *sim_read_file(const char *path, size_t max);       /* heap, NUL-terminated; NULL on error */

/* ---- attacks.c ---- */
typedef void (*sim_attack_fn)(const char *path, const sim_result_t *r, void *arg);
/* Run every *.hog in dir (sorted by name) under setup ("auto", "s2", "s11c").
 * Returns the number run, or -1 if dir cannot be read; *nbreach counts
 * results with breach set or pass clear. */
int  sim_attacks_run(const char *dir, const char *setup, int64_t run_ns, uint32_t seed,
                     sim_attack_fn cb, void *arg, int *nbreach);

#endif /* BUDGET_SIM_H */
