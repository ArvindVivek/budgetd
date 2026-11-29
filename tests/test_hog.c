/* test_hog.c - the attack-program language (target/core/hog.c, design section 10). */
#include "tt.h"
#include "../target/core/hog.h"

#include <errno.h>
#include <stdlib.h>
#include <stdio.h>

/* hog_prog_t is about 70 KB: keep every one static. */
static hog_prog_t g_prog, g_prog2;
static hog_err_t g_err;
static char g_text1[300000], g_text2[300000];

static int parse(const char *text)
{
    return hog_parse(text, &g_prog, &g_err);
}

/* A rejected program: the code, the exact position, and a message with the key words. */
static void rejected(const char *text, int rc, int line, int col, const char *msg_has)
{
    int got = parse(text);
    if (got != rc || g_err.line != line || g_err.col != col || !strstr(g_err.msg, msg_has))
        TT_FAIL_AT("\"%.40s\": rc=%d at %d:%d \"%s\"; want rc=%d at %d:%d with \"%s\"", text, got,
                   g_err.line, g_err.col, g_err.msg, rc, line, col, msg_has);
    tt_checks++;
    CHECK_I64(g_prog.nnodes, 0);        /* a rejected program leaves no nodes behind */
    CHECK_I64(g_prog.root, -1);
}

static const hog_node_t *node(int i) { return &g_prog.nodes[i]; }

static const char design_example[] =
    "# the examples of design section 10, with real statements for the { ... }\n"
    "spin 3ms                     # burn CPU\n"
    "sleep 7ms\n"
    "setprio 40                   # raise own priority (escape attempt)\n"
    "spawn 50 prio 40 { spin 1s } # 50 threads, explicit priority (L5)\n"
    "spawn 8 inherit { repeat forever { spin 10ms } }\n"
    "fork 10 { spin 2s }          # child processes (S5)\n"
    "edge 2ms 8ms 100             # 2 ms on, 8 ms off\n"
    "send srv 1000 2ms            # 1000 messages\n"
    "thread { spin 1ms }          # one extra thread\n"
    "repeat 20 { sleep 1ms }      # or: repeat forever { ... }\n";

static void test_design_examples(void)
{
    CHECK_I64(parse(design_example), 0);
    CHECK_I64(g_prog.nnodes, 16);
    CHECK_I64(g_prog.threads, 50 + 8 + 1);
    CHECK_I64(g_prog.forks, 10);
    CHECK_I64(g_prog.depth, 2);
    CHECK_I64(g_prog.sends, 1);
    CHECK_I64(g_prog.min_prio, 40);
    CHECK_I64(g_prog.max_prio, 40);

    /* Top level: spin sleep setprio spawn spawn fork edge send thread repeat. */
    int i = g_prog.root, n = 0;
    hog_op_t want[] = { HOG_SPIN, HOG_SLEEP, HOG_SETPRIO, HOG_SPAWN, HOG_SPAWN, HOG_FORK,
                        HOG_EDGE, HOG_SEND, HOG_THREAD, HOG_REPEAT };
    for (; i >= 0 && n < 10; i = node(i)->next, n++)
        CHECK_I64(node(i)->op, want[n]);
    CHECK_I64(n, 10);
    CHECK_I64(i, -1);

    i = g_prog.root;
    CHECK_I64(node(i)->a_ns, MS(3));
    CHECK_I64(node(i)->line, 2);
    i = node(i)->next;
    CHECK_I64(node(i)->a_ns, MS(7));
    i = node(i)->next;
    CHECK_I64(node(i)->prio, 40);
    i = node(i)->next;                              /* spawn 50 prio 40 */
    CHECK_I64(node(i)->count, 50);
    CHECK_I64(node(i)->prio, 40);
    CHECK_I64(node(node(i)->body)->a_ns, 1000000000LL);
    CHECK_I64(node(node(i)->body)->next, -1);
    i = node(i)->next;                              /* spawn 8 inherit { repeat forever { spin } } */
    CHECK_I64(node(i)->count, 8);
    CHECK_I64(node(i)->prio, 0);
    CHECK_I64(node(node(i)->body)->op, HOG_REPEAT);
    CHECK_I64(node(node(i)->body)->count, HOG_FOREVER);
    i = node(i)->next;                              /* fork */
    CHECK_I64(node(i)->count, 10);
    i = node(i)->next;                              /* edge */
    CHECK_I64(node(i)->a_ns, MS(2));
    CHECK_I64(node(i)->b_ns, MS(8));
    CHECK_I64(node(i)->count, 100);
    i = node(i)->next;                              /* send */
    CHECK(strcmp(node(i)->name, "srv") == 0);
    CHECK_I64(node(i)->count, 1000);
    CHECK_I64(node(i)->a_ns, MS(2));
    CHECK_I64(node(i)->line, 9);
}

static void test_empty_and_trivial(void)
{
    CHECK_I64(parse(""), 0);
    CHECK_I64(g_prog.nnodes, 0);
    CHECK_I64(g_prog.root, -1);
    CHECK_I64(parse("\n\n   # only a comment\n\t\r\n"), 0);
    CHECK_I64(g_prog.root, -1);
    CHECK_I64(g_prog.depth, 0);
    CHECK_I64(g_prog.min_prio, 0);
    CHECK_I64(g_prog.max_prio, 0);
    CHECK_I64(parse("spin 1us"), 0);                 /* no final newline */
    CHECK_I64(g_prog.nnodes, 1);
    CHECK_I64(node(0)->a_ns, 1000);
    CHECK_I64(parse(";;;spin 1ms;;\n;\n"), 0);       /* stray separators are harmless */
    CHECK_I64(g_prog.nnodes, 1);
}

static void test_layouts(void)
{
    /* One-line block with ';' separators. */
    CHECK_I64(parse("repeat 5 { spin 1ms; sleep 9ms }"), 0);
    CHECK_I64(g_prog.nnodes, 3);
    CHECK_I64(node(0)->body, 1);
    CHECK_I64(node(1)->next, 2);
    CHECK_I64(node(2)->next, -1);
    CHECK_I64(g_prog.depth, 1);

    /* "{" ending a line and "}" alone on a later line. */
    CHECK_I64(parse("repeat 5 {\n  spin 1ms\n  sleep 9ms\n}\nspin 2ms\n"), 0);
    CHECK_I64(g_prog.nnodes, 4);
    CHECK_I64(node(0)->next, 3);
    CHECK_I64(node(1)->line, 2);
    CHECK_I64(node(2)->line, 3);
    CHECK_I64(node(3)->line, 5);

    /* Nested, mixed styles, comments inside blocks, CRLF line ends. */
    CHECK_I64(parse("spawn 2 inherit {   # two workers\r\n"
                    "  repeat forever { spin 1ms; sleep 1ms }  # loop\r\n"
                    "  # nothing here\r\n"
                    "}\r\n"), 0);
    CHECK_I64(g_prog.threads, 2);
    CHECK_I64(g_prog.depth, 2);
    CHECK_I64(g_prog.nnodes, 4);

    /* Several statements on a line at top level, a trailing ';', empty blocks. */
    CHECK_I64(parse("spin 1ms; sleep 1ms; setprio 5;\n"), 0);
    CHECK_I64(g_prog.nnodes, 3);
    CHECK_I64(parse("repeat 3 { }\nthread {}\nrepeat 2 {\n}\n"), 0);
    CHECK_I64(g_prog.nnodes, 3);
    CHECK_I64(node(0)->body, -1);
    CHECK_I64(g_prog.threads, 1);

    /* send forever, and NAME characters. */
    CHECK_I64(parse("send A_b-9 forever 1ms\nsend s 1 60s"), 0);
    CHECK_I64(node(0)->count, HOG_FOREVER);
    CHECK(strcmp(node(0)->name, "A_b-9") == 0);
    CHECK_I64(node(1)->a_ns, 60000000000LL);
    CHECK_I64(parse("send abcdefghijklmno 1 1ms"), 0);   /* 15 characters */
}

static void test_priorities_tracked(void)
{
    CHECK_I64(parse("setprio 30\nspawn 1 prio 10 { setprio 62 }\nspawn 1 inherit { spin 1ms }"), 0);
    CHECK_I64(g_prog.min_prio, 10);
    CHECK_I64(g_prog.max_prio, 62);
    CHECK_I64(parse("setprio 1"), 0);
    CHECK_I64(g_prog.min_prio, 1);
    CHECK_I64(g_prog.max_prio, 1);
}

static void test_thread_and_fork_counts_multiply(void)
{
    CHECK_I64(parse("spawn 256 inherit { spin 1ms }"), 0);
    CHECK_I64(g_prog.threads, 256);
    CHECK_I64(parse("repeat 10 { spawn 25 inherit { spin 1ms } }"), 0);
    CHECK_I64(g_prog.threads, 250);
    CHECK_I64(parse("repeat 2 { repeat 3 { thread { spin 1ms } } }"), 0);
    CHECK_I64(g_prog.threads, 6);
    CHECK_I64(parse("fork 32 { spin 1ms }"), 0);
    CHECK_I64(g_prog.forks, 32);
    CHECK_I64(g_prog.threads, 0);                    /* a child's main thread is not counted */
    CHECK_I64(parse("fork 2 { spawn 100 inherit { spin 1ms } }"), 0);
    CHECK_I64(g_prog.forks, 2);
    CHECK_I64(g_prog.threads, 200);
    CHECK_I64(parse("spawn 8 inherit { repeat forever { spin 10ms } }"), 0);
    CHECK_I64(parse("spawn 3 inherit { spawn 3 inherit { spawn 3 inherit { spin 1ms } } }"), 0);
    CHECK_I64(g_prog.threads, 3 + 9 + 27);
    CHECK_I64(parse("thread { thread { spin 1ms } }\nthread { spin 1ms }"), 0);
    CHECK_I64(g_prog.threads, 3);

    rejected("spawn 257 inherit { spin 1ms }", E2BIG, 1, 1, "256 threads");
    rejected("repeat 10 { spawn 26 inherit { spin 1ms } }", E2BIG, 1, 13, "256 threads");
    rejected("spawn 200 inherit { spin 1ms }\nspawn 57 prio 5 { spin 1ms }", E2BIG, 2, 1, "256 threads");
    rejected("repeat 257 { thread { spin 1ms } }", E2BIG, 1, 14, "256 threads");
    rejected("spawn 17 inherit { spawn 16 inherit { spin 1ms } }", E2BIG, 1, 20, "256 threads");
    rejected("fork 4 { spawn 100 inherit { spin 1ms } }", E2BIG, 1, 10, "256 threads");
    rejected("fork 33 { spin 1ms }", E2BIG, 1, 1, "32 processes");
    rejected("repeat 5 { fork 7 { spin 1ms } }", E2BIG, 1, 12, "32 processes");
    rejected("fork 30 { spin 1ms }\nfork 3 { spin 1ms }", E2BIG, 2, 1, "32 processes");
    rejected("fork 4 { fork 9 { spin 1ms } }", E2BIG, 1, 10, "32 processes");
    rejected("spawn 99999999999 inherit { spin 1ms }", E2BIG, 1, 7, "count must be 1 to");
}

static void test_unbounded_creation_rejected(void)
{
    rejected("repeat forever { spawn 1 inherit { spin 1ms } }", E2BIG, 1, 18, "unbounded");
    rejected("repeat forever { thread { spin 1ms } }", E2BIG, 1, 18, "'thread'");
    rejected("repeat forever { fork 1 { spin 1ms } }", E2BIG, 1, 18, "'fork'");
    rejected("repeat forever { repeat 2 { thread { spin 1ms } } }", E2BIG, 1, 29, "unbounded");
    rejected("spawn 2 inherit {\n repeat forever {\n  fork 1 { }\n }\n}", E2BIG, 3, 3, "unbounded");
    /* Fine: forever loops that create nothing, and creation next to (not under) one. */
    CHECK_I64(parse("repeat forever { send srv forever 1ms; spin 1ms; sleep 1ms; setprio 9 }"), 0);
    CHECK_I64(parse("thread { repeat forever { spin 1ms } }"), 0);
    CHECK_I64(parse("repeat 3 { spawn 2 inherit { repeat forever { sleep 1ms } } }"), 0);
}

static void test_forever_loop_must_take_time(void)
{
    const char *msg = "repeat forever needs a statement that takes time";

    rejected("repeat forever { }", EINVAL, 1, 1, msg);
    rejected("spin 1ms\n  repeat forever { setprio 20 }", EINVAL, 2, 3, msg);
    rejected("repeat forever { repeat 3 { setprio 20 } }", EINVAL, 1, 1, msg);
    rejected("repeat forever { repeat forever { setprio 20 } }", EINVAL, 1, 18, msg);   /* inner one fails first */
    rejected("repeat 2 {\n repeat forever {\n }\n}", EINVAL, 2, 2, msg);
    CHECK_I64(parse("repeat forever { setprio 20; spin 1ms }"), 0);
    CHECK_I64(parse("repeat forever { repeat 3 { sleep 1ms } }"), 0);
    CHECK_I64(parse("repeat forever { setprio 20; edge 1ms 1ms 2 }"), 0);
    CHECK_I64(parse("repeat forever { send srv 1 1ms }"), 0);
    CHECK_I64(parse("repeat forever { repeat forever { spin 1ms } }"), 0);
    /* Finite loops end by count, so an empty body is harmless. */
    CHECK_I64(parse("repeat 1000000 { }"), 0);
    CHECK_I64(parse("repeat 5 { setprio 20 }"), 0);
}

static void test_depth_limit(void)
{
    char t[600];
    for (int levels = 1; levels <= HOG_MAX_DEPTH + 1; levels++) {
        int n = 0;
        for (int i = 0; i < levels; i++)
            n += snprintf(t + n, sizeof t - (size_t)n, "repeat 1 { ");
        n += snprintf(t + n, sizeof t - (size_t)n, "spin 1ms");
        for (int i = 0; i < levels; i++)
            n += snprintf(t + n, sizeof t - (size_t)n, " }");
        if (levels <= HOG_MAX_DEPTH) {
            CHECK_I64(parse(t), 0);
            CHECK_I64(g_prog.depth, levels);
        } else {
            /* The 9th "{" is at column 8 * 11 + 10 = 98. */
            rejected(t, E2BIG, 1, 98, "nested more than 8");
        }
    }
}

static void test_value_limits(void)
{
    CHECK_I64(parse("setprio 1\nsetprio 62"), 0);
    rejected("setprio 0", E2BIG, 1, 9, "priority must be 1 to 62");
    rejected("setprio 63", E2BIG, 1, 9, "priority must be 1 to 62");
    rejected("setprio -5", E2BIG, 1, 9, "priority must be 1 to 62");
    rejected("spawn 1 prio 63 { spin 1ms }", E2BIG, 1, 14, "priority");
    rejected("repeat 0 { spin 1ms }", E2BIG, 1, 8, "count must be 1 to");
    rejected("fork 0 { spin 1ms }", E2BIG, 1, 6, "count");
    rejected("edge 1ms 1ms 0", E2BIG, 1, 14, "count");
    rejected("send srv 0 1ms", E2BIG, 1, 10, "count");
    CHECK_I64(parse("spin 60s\nsleep 60000ms\nspin 60000000us\nspin 1us\nsleep 1000ns"), EINVAL);
    CHECK_I64(parse("spin 60s\nsleep 60000ms\nspin 60000000us\nspin 1us"), 0);
    rejected("spin 0us", E2BIG, 1, 6, "1us to 60s");
    rejected("spin 0s", E2BIG, 1, 6, "1us to 60s");
    rejected("sleep 61s", E2BIG, 1, 7, "1us to 60s");
    rejected("sleep 60001ms", E2BIG, 1, 7, "1us to 60s");
    rejected("spin -1ms", E2BIG, 1, 6, "1us to 60s");
    rejected("spin 99999999999999999999s", E2BIG, 1, 6, "1us to 60s");
    rejected("edge 2ms 61s 5", E2BIG, 1, 10, "1us to 60s");
    rejected("send srv 3 0ms", E2BIG, 1, 12, "1us to 60s");
}

static void test_syntax_errors_have_exact_positions(void)
{
    rejected("spinn 3ms", EINVAL, 1, 1, "unknown statement 'spinn'");
    rejected("  Spin 3ms", EINVAL, 1, 3, "unknown statement");
    rejected("spin", EINVAL, 1, 5, "expected a duration");
    rejected("spin   # c", EINVAL, 1, 5, "expected a duration");
    rejected("spin 3", EINVAL, 1, 7, "needs a unit");
    rejected("spin 3m", EINVAL, 1, 7, "unknown unit");
    rejected("spin 3MS", EINVAL, 1, 7, "unknown unit");
    rejected("spin 1.5ms", EINVAL, 1, 7, "no fractions");
    rejected("spin x", EINVAL, 1, 6, "expected a duration");
    rejected("spin ms", EINVAL, 1, 6, "expected a duration");
    rejected("spin 3 ms", EINVAL, 1, 7, "needs a unit");
    rejected("spin {", EINVAL, 1, 6, "expected a duration");
    rejected("setprio", EINVAL, 1, 8, "priority");
    rejected("setprio 10x", EINVAL, 1, 11, "whole number");
    rejected("setprio high", EINVAL, 1, 9, "whole number");
    rejected("setprio 5.5", EINVAL, 1, 10, "whole number");
    rejected("repeat x { spin 1ms }", EINVAL, 1, 8, "count");
    rejected("repeat", EINVAL, 1, 7, "count");
    rejected("repeat 3", EINVAL, 1, 9, "'{' to start a block");
    rejected("repeat forever", EINVAL, 1, 15, "'{' to start a block");
    rejected("spawn 4 { spin 1ms }", EINVAL, 1, 9, "'inherit' or 'prio'");
    rejected("spawn 4 inherit spin 1ms", EINVAL, 1, 17, "'{' to start a block");
    rejected("spawn 4 inherit\n{ spin 1ms }", EINVAL, 1, 16, "'{' to start a block");
    rejected("spawn 4 prio { }", EINVAL, 1, 14, "priority");
    rejected("thread spin 1ms", EINVAL, 1, 8, "'{'");
    rejected("fork { }", EINVAL, 1, 6, "count");
    rejected("edge 2ms 8ms", EINVAL, 1, 13, "count");
    rejected("edge 2ms", EINVAL, 1, 9, "duration");
    rejected("send", EINVAL, 1, 5, "server name");
    rejected("send srv 5", EINVAL, 1, 11, "duration");
    rejected("send srv 1ms", EINVAL, 1, 11, "whole number");     /* the count comes first, so "1ms" is a bad count */
    rejected("send waytoolongservername 5 1ms", EINVAL, 1, 21, "too long");
    rejected("send bad.name 5 1ms", EINVAL, 1, 9, "bad character '.'");
    rejected("repeat 3 { spin 1ms", EINVAL, 1, 10, "never closed");
    rejected("spin 1ms\nrepeat 3 {\n spin 1ms\n", EINVAL, 2, 10, "never closed");
    rejected("spawn 1 inherit { repeat 2 { spin 1ms }", EINVAL, 1, 17, "never closed");
    rejected("spin 1ms }", EINVAL, 1, 10, "no matching '{'");
    rejected("}", EINVAL, 1, 1, "no matching '{'");
    rejected("repeat 2 { spin 1ms } }", EINVAL, 1, 23, "no matching '{'");
    rejected("spin 1ms spin 1ms", EINVAL, 1, 10, "unexpected 'spin'");
    rejected("repeat 3 { spin 1ms } spin 1ms", EINVAL, 1, 23, "unexpected 'spin'");
    rejected("repeat 3 { spin 1ms sleep 1ms }", EINVAL, 1, 21, "unexpected 'sleep'");
    rejected("spin 1ms $", EINVAL, 1, 10, "unexpected character '$'");
    rejected("spin 1ms \"x\"", EINVAL, 1, 10, "unexpected character '\"'");
    rejected("spin 1ms\n\nspin x", EINVAL, 3, 6, "expected a duration");
    rejected("spin 1ms # c\nspin", EINVAL, 2, 5, "expected a duration");
    rejected("{ spin 1ms }", EINVAL, 1, 1, "expected a statement");
    rejected("spin 1ms\n\x01", EINVAL, 2, 1, "unexpected byte 0x01");
    rejected("spin 1ms \xc3\xa9", EINVAL, 1, 10, "unexpected byte 0xC3");
    rejected("spin 1ms\r\nsleep", EINVAL, 2, 6, "expected a duration");
}

static void test_statement_count_and_text_length(void)
{
    size_t n = 0;
    int i;

    for (i = 0; i < HOG_MAX_NODES; i++)
        n += (size_t)snprintf(g_text1 + n, sizeof g_text1 - n, "spin 1us\n");
    CHECK_I64(parse(g_text1), 0);
    CHECK_I64(g_prog.nnodes, HOG_MAX_NODES);
    n += (size_t)snprintf(g_text1 + n, sizeof g_text1 - n, "spin 1us\n");
    CHECK_I64(parse(g_text1), E2BIG);
    CHECK_I64(g_err.line, HOG_MAX_NODES + 1);
    CHECK_I64(g_err.col, 1);
    CHECK_STR_HAS(g_err.msg, "1024 statements");

    /* Text length: exactly HOG_MAX_TEXT bytes pass, one more is refused. */
    memset(g_text1, '#', HOG_MAX_TEXT + 1);
    g_text1[HOG_MAX_TEXT + 1] = '\0';
    CHECK_I64(parse(g_text1), E2BIG);
    CHECK_I64(g_err.line, 1);
    CHECK_I64(g_err.col, 1);
    CHECK_STR_HAS(g_err.msg, "longer than 65536");
    CHECK_I64(g_prog.nnodes, 0);
    g_text1[HOG_MAX_TEXT] = '\0';
    CHECK_I64(parse(g_text1), 0);
    CHECK_I64(parse(NULL), EINVAL);
    CHECK(g_err.line >= 1 && g_err.col >= 1 && g_err.msg[0]);
}

static void test_never_reads_past_nul(void)
{
    /* Each text sits in its own exactly-sized heap block; ASan flags any read
     * beyond the NUL. They stop in the middle of a token, a block and a comment. */
    static const char *const cut[] = {
        "", "s", "spin", "spin 3", "spin 3m", "spin 3ms", "spin 1.", "setprio -", "repeat",
        "repeat forever", "repeat 3 {", "repeat 3 { spin 1ms", "repeat 3 { spin 1ms }", "spawn 4",
        "spawn 4 pri", "spawn 4 prio 9 {", "send", "send s", "send s forever", "send s 3 1", "edge 1ms",
        "# comment with no newline", "spin 1ms;", "spin 1ms\r", "{", "}", ";", "\x01", "\xff",
    };
    for (size_t i = 0; i < sizeof cut / sizeof cut[0]; i++) {
        size_t len = strlen(cut[i]) + 1;
        char *copy = malloc(len);
        CHECK(copy != NULL);
        memcpy(copy, cut[i], len);
        (void)parse(copy);
        free(copy);
    }
}

/* ------------------------------------------------------------- printing --- */

static int same_program(const hog_prog_t *a, const hog_prog_t *b)
{
    if (a->nnodes != b->nnodes || a->root != b->root || a->threads != b->threads ||
        a->forks != b->forks || a->depth != b->depth || a->min_prio != b->min_prio ||
        a->max_prio != b->max_prio || a->sends != b->sends)
        return 0;
    for (int i = 0; i < a->nnodes; i++) {
        const hog_node_t *x = &a->nodes[i], *y = &b->nodes[i];
        /* `line` is where the node sat in the source; the canonical text differs. */
        if (x->op != y->op || x->a_ns != y->a_ns || x->b_ns != y->b_ns || x->count != y->count ||
            x->prio != y->prio || strcmp(x->name, y->name) != 0 || x->body != y->body ||
            x->next != y->next)
            return 0;
    }
    return 1;
}

/* parse -> print -> parse -> print: same text, same program. Returns 0 when it holds. */
static int round_trip(const char *text)
{
    int n1, n2;
    if (hog_parse(text, &g_prog, &g_err) != 0)
        return -1;
    n1 = hog_print(g_text1, (int)sizeof g_text1, &g_prog);
    if (n1 < 0 || n1 >= (int)sizeof g_text1 || (int)strlen(g_text1) != n1)
        return -2;
    if (hog_parse(g_text1, &g_prog2, &g_err) != 0)
        return -3;
    n2 = hog_print(g_text2, (int)sizeof g_text2, &g_prog2);
    if (n1 != n2 || strcmp(g_text1, g_text2) != 0)
        return -4;
    if (!same_program(&g_prog, &g_prog2))
        return -5;
    return 0;
}

static void test_print_canonical_text(void)
{
    char buf[512];
    int n;

    CHECK_I64(parse("  repeat   5{spin 1ms;sleep   9ms}  # c\nspawn 2 prio 7 {\n spin 1s\n thread { }\n}\n"
                    "send srv forever 500us\nedge 2ms 8ms 100\nfork 3 { setprio 9 }\nspawn 4 inherit { }"), 0);
    n = hog_print(buf, (int)sizeof buf, &g_prog);
    CHECK_I64(n, (int)strlen(buf));
    CHECK(strcmp(buf,
        "repeat 5 { spin 1ms; sleep 9ms }\n"
        "spawn 2 prio 7 { spin 1s; thread { } }\n"
        "send srv forever 500us\n"
        "edge 2ms 8ms 100\n"
        "fork 3 { setprio 9 }\n"
        "spawn 4 inherit { }\n") == 0);

    /* Units: the largest one that divides exactly. */
    CHECK_I64(parse("spin 1000ms\nspin 1500ms\nspin 1000us\nspin 1001us\nspin 60000000us"), 0);
    n = hog_print(buf, (int)sizeof buf, &g_prog);
    CHECK(strcmp(buf, "spin 1s\nspin 1500ms\nspin 1ms\nspin 1001us\nspin 60s\n") == 0);

    CHECK_I64(parse(""), 0);
    CHECK_I64(hog_print(buf, (int)sizeof buf, &g_prog), 0);
    CHECK(buf[0] == '\0');
}

static void test_print_truncation_like_snprintf(void)
{
    char buf[64];
    int full;

    CHECK_I64(parse("repeat 5 { spin 1ms; sleep 9ms }\nspin 2ms\n"), 0);
    full = hog_print(buf, (int)sizeof buf, &g_prog);
    CHECK_I64(full, (int)strlen("repeat 5 { spin 1ms; sleep 9ms }\nspin 2ms\n"));
    CHECK_I64(hog_print(NULL, 0, &g_prog), full);
    memset(buf, 'x', sizeof buf);
    CHECK_I64(hog_print(buf, 10, &g_prog), full);        /* still the full length */
    CHECK_I64(strlen(buf), 9);                           /* but cut and terminated */
    CHECK(buf[10] == 'x');                               /* nothing written past cap */
    memset(buf, 'x', sizeof buf);
    CHECK_I64(hog_print(buf, 1, &g_prog), full);
    CHECK(buf[0] == '\0');
    CHECK(buf[1] == 'x');
}

static const char *const corpus[] = {
    design_example,
    "spin 3ms\nsleep 7ms\n",
    "repeat 5 { spin 1ms; sleep 9ms }\n",
    "repeat 5 {\n  spin 1ms\n  sleep 9ms\n}\n",
    "spawn 50 prio 40 { spin 1s }\nspawn 8 inherit { repeat forever { spin 10ms } }\n",
    "fork 10 { spin 2s }\nedge 2ms 8ms 100\n",
    "send srv 1000 2ms\nsend db forever 250us\n",
    "thread { thread { spin 1ms } }\nsetprio 62\nsetprio 1\n",
    "repeat 3 { repeat 3 { repeat 3 { spawn 2 inherit { sleep 1ms } } } }\n",
    "fork 2 { spawn 100 prio 20 { repeat forever { spin 1ms; send x 5 1ms } } }\n",
    "# only a comment\n\nspin 1us # trailing\n;;\nrepeat 1 { }\n",
    "spawn 1 inherit { thread { fork 1 { edge 1us 1us 1 } } }\n",
};
#define NCORPUS ((int)(sizeof corpus / sizeof corpus[0]))

static void test_round_trip_corpus(void)
{
    for (int i = 0; i < NCORPUS; i++) {
        int rc = round_trip(corpus[i]);
        if (rc != 0)
            TT_FAIL_AT("corpus %d does not round-trip (%d)", i, rc);
        tt_checks++;
    }
}

/* --------------------------------------------------------------- fuzzing --- */

static uint64_t lcg_state;

static uint32_t lcg(void)
{
    lcg_state = lcg_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(lcg_state >> 33);
}

static uint32_t rnd(uint32_t n) { return n ? lcg() % n : 0; }

/* Bytes worth inserting: language characters and a few that are not. */
static const char fuzz_chars[] = "{};# \n\t\r0123456789-.abcdefghijklmnopqrstuvwxyz$\"\x01\x7f\xc3";

#define FUZZ_MAX 6000

static size_t mutate(char *t, size_t len)
{
    int rounds = 1 + (int)rnd(4);
    while (rounds--) {
        switch (rnd(6)) {
        case 0:   /* flip a byte */
            if (len) t[rnd((uint32_t)len)] = (char)(rnd(4) ? fuzz_chars[rnd(sizeof fuzz_chars - 1)] : (char)rnd(256));
            break;
        case 1:   /* insert a byte */
            if (len + 1 < FUZZ_MAX) {
                size_t at = rnd((uint32_t)len + 1);
                memmove(t + at + 1, t + at, len - at);
                t[at] = fuzz_chars[rnd(sizeof fuzz_chars - 1)];
                len++;
            }
            break;
        case 2:   /* delete a run */
            if (len) {
                size_t at = rnd((uint32_t)len), n = 1 + rnd(4);
                if (at + n > len) n = len - at;
                memmove(t + at, t + at + n, len - at - n);
                len -= n;
            }
            break;
        case 3: { /* splice a chunk of another program */
            const char *src = corpus[rnd(NCORPUS)];
            size_t sl = strlen(src), from = rnd((uint32_t)sl), n = 1 + rnd(40), at = rnd((uint32_t)len + 1);
            if (from + n > sl) n = sl - from;
            if (len + n < FUZZ_MAX) {
                memmove(t + at + n, t + at, len - at);
                memcpy(t + at, src + from, n);
                len += n;
            }
            break;
        }
        case 4:   /* truncate */
            if (len) len = rnd((uint32_t)len);
            break;
        default: /* swap two numbers' digits: bump a digit */
            if (len) {
                size_t at = rnd((uint32_t)len);
                if (t[at] >= '0' && t[at] <= '9') t[at] = (char)('0' + rnd(10));
            }
            break;
        }
    }
    return len;
}

static void test_fuzz_mutations(void)
{
    static char work[FUZZ_MAX + 1];
    int accepted = 0, rejected_n = 0, limit_rejects = 0;

    lcg_state = 0x5EED5EEDULL;
    for (int iter = 0; iter < 10000; iter++) {
        const char *base = corpus[rnd(NCORPUS)];
        size_t len = strlen(base);
        char *copy;
        int rc;

        memcpy(work, base, len);
        len = mutate(work, len);
        /* Exactly sized, so a read past the NUL is an ASan error. */
        copy = malloc(len + 1);
        if (!copy) { TT_FAIL_AT("%s", "out of memory"); return; }
        memcpy(copy, work, len);
        copy[len] = '\0';

        rc = hog_parse(copy, &g_prog, &g_err);
        if (rc == 0) {
            int rt = round_trip(copy);
            accepted++;
            if (rt != 0 || g_prog.threads > HOG_MAX_THREADS || g_prog.forks > HOG_MAX_FORKS ||
                g_prog.depth > HOG_MAX_DEPTH)
                TT_FAIL_AT("iteration %d: accepted program fails round trip or limits (%d)", iter, rt);
            tt_checks++;
        } else {
            rejected_n++;
            if (rc == E2BIG) limit_rejects++;
            if ((rc != EINVAL && rc != E2BIG) || g_err.line < 1 || g_err.col < 1 || !g_err.msg[0] ||
                strlen(g_err.msg) >= sizeof g_err.msg)
                TT_FAIL_AT("iteration %d: bad rejection rc=%d at %d:%d \"%s\"", iter, rc, g_err.line,
                           g_err.col, g_err.msg);
            tt_checks++;
        }
        free(copy);
    }
    /* The mutations must exercise both paths, or the test proves nothing. */
    CHECK(accepted > 500);
    CHECK(rejected_n > 500);
    CHECK(limit_rejects > 0);
}

const tt_case_t hog_cases[] = {
    { "hog_design_examples", test_design_examples },
    { "hog_empty_and_trivial", test_empty_and_trivial },
    { "hog_layouts", test_layouts },
    { "hog_priorities_tracked", test_priorities_tracked },
    { "hog_thread_and_fork_counts_multiply", test_thread_and_fork_counts_multiply },
    { "hog_unbounded_creation_rejected", test_unbounded_creation_rejected },
    { "hog_forever_loop_must_take_time", test_forever_loop_must_take_time },
    { "hog_depth_limit", test_depth_limit },
    { "hog_value_limits", test_value_limits },
    { "hog_syntax_errors_have_exact_positions", test_syntax_errors_have_exact_positions },
    { "hog_statement_count_and_text_length", test_statement_count_and_text_length },
    { "hog_never_reads_past_nul", test_never_reads_past_nul },
    { "hog_print_canonical_text", test_print_canonical_text },
    { "hog_print_truncation_like_snprintf", test_print_truncation_like_snprintf },
    { "hog_round_trip_corpus", test_round_trip_corpus },
    { "hog_fuzz_mutations", test_fuzz_mutations },
    { NULL, NULL }
};
