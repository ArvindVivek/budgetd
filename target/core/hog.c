/*
 * hog.c - parser, safety checker and printer for the attack-program language
 * (design section 10). Plain C11, no allocation, no platform calls.
 *
 * The parser is a small recursive descent over a hand-written lexer. Block
 * nesting is checked before each recursion (HOG_MAX_DEPTH), so the stack use
 * is bounded no matter what the text says. Errors unwind with longjmp to
 * hog_parse, which keeps every grammar function free of status plumbing.
 *
 * Error codes: EINVAL for text that is not the language (unknown word, wrong
 * token, missing unit, unclosed block); E2BIG for text that is well formed
 * but breaks a number in hog.h (counts, durations, priorities, threads,
 * forks, depth, statement count, text length).
 */
#include "hog.h"

#include <errno.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DUR_MIN_NS 1000LL                    /* 1 us */
#define DUR_MAX_NS (60LL * 1000 * 1000 * 1000)
/* Multiplicities saturate here so nested counts cannot overflow int64; it is
 * far above every limit, so a saturated value is always rejected. */
#define MULT_CAP   (1LL << 40)

typedef enum { T_EOF, T_NL, T_LBRACE, T_RBRACE, T_SEMI, T_WORD } ttype_t;

typedef struct {
    ttype_t     type;
    const char *s;
    size_t      len;
    int         line, col;
} tok_t;

typedef struct {
    const char *p;            /* next unread byte */
    const char *line_start;
    int         line;
    tok_t       tok;          /* the current token */
    int         prev_line, prev_col;   /* just past the last real token read */
    hog_prog_t *out;
    hog_err_t  *err;
    int64_t     threads, forks;
    jmp_buf     jb;
} ps_t;

#if defined(__GNUC__)
__attribute__((format(printf, 5, 6)))
#endif
_Noreturn static void fail(ps_t *ps, int rc, int line, int col, const char *fmt, ...)
{
    va_list ap;
    ps->err->line = line;
    ps->err->col = col;
    va_start(ap, fmt);
    vsnprintf(ps->err->msg, sizeof ps->err->msg, fmt, ap);
    va_end(ap);
    longjmp(ps->jb, rc);
}

static int64_t sat_mul(int64_t a, int64_t b)
{
    if (a > MULT_CAP / b)
        return MULT_CAP;
    return a * b;
}

/* ------------------------------------------------------------------ lexer --- */

static int is_word_char(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '_' || c == '.' || c == '-';
}

/* A short printable copy of a word for messages. */
static const char *show(char out[24], const char *s, size_t len)
{
    size_t n = len < 20 ? len : 20, i;
    for (i = 0; i < n; i++)
        out[i] = (s[i] >= 0x20 && s[i] < 0x7f) ? s[i] : '?';
    if (len > 20) {
        out[n++] = '.';
        out[n++] = '.';
        out[n++] = '.';
    }
    out[n] = '\0';
    return out;
}

static void advance(ps_t *ps)
{
    tok_t *t = &ps->tok;

    if (t->type != T_NL && t->type != T_EOF) {
        ps->prev_line = t->line;
        ps->prev_col = t->col + (int)t->len;
    }
    for (;;) {
        char c = *ps->p;
        t->s = ps->p;
        t->len = 1;
        t->line = ps->line;
        t->col = (int)(ps->p - ps->line_start) + 1;
        if (c == '\0') {
            t->type = T_EOF;
            t->len = 0;
            return;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            ps->p++;
            continue;
        }
        if (c == '#') {
            while (*ps->p && *ps->p != '\n')
                ps->p++;
            continue;
        }
        if (c == '\n') {
            t->type = T_NL;
            ps->p++;
            ps->line++;
            ps->line_start = ps->p;
            return;
        }
        if (c == '{' || c == '}' || c == ';') {
            t->type = c == '{' ? T_LBRACE : c == '}' ? T_RBRACE : T_SEMI;
            ps->p++;
            return;
        }
        if (is_word_char(c)) {
            t->type = T_WORD;
            while (is_word_char(*ps->p))
                ps->p++;
            t->len = (size_t)(ps->p - t->s);
            return;
        }
        if (c >= 0x20 && c < 0x7f)
            fail(ps, EINVAL, t->line, t->col, "unexpected character '%c'", c);
        fail(ps, EINVAL, t->line, t->col, "unexpected byte 0x%02X", (unsigned)(unsigned char)c);
    }
}

static const char *tok_show(const ps_t *ps, char out[32])
{
    char sh[24];
    switch (ps->tok.type) {
    case T_EOF:    return "the end of the program";
    case T_NL:     return "the end of the line";
    case T_LBRACE: return "'{'";
    case T_RBRACE: return "'}'";
    case T_SEMI:   return "';'";
    case T_WORD:   break;
    }
    snprintf(out, 32, "'%s'", show(sh, ps->tok.s, ps->tok.len));
    return out;
}

/* "expected X, found Y". When the line or program ends, the position is just
 * after the last real token, which is where X belongs. */
_Noreturn static void expected(ps_t *ps, const char *what)
{
    char sh[32];
    int line = ps->tok.line, col = ps->tok.col;
    if (ps->tok.type == T_NL || ps->tok.type == T_EOF) {
        line = ps->prev_line;
        col = ps->prev_col;
    }
    fail(ps, EINVAL, line, col, "expected %s, found %s", what, tok_show(ps, sh));
}

static int tok_is(const ps_t *ps, const char *lit)
{
    return ps->tok.type == T_WORD && strlen(lit) == ps->tok.len &&
           memcmp(ps->tok.s, lit, ps->tok.len) == 0;
}

/* -------------------------------------------------------------- operands --- */

/* A whole number in lo..hi. Not a number is EINVAL; out of range is E2BIG. */
static int64_t take_num(ps_t *ps, const char *what, int64_t lo, int64_t hi)
{
    char sh[24], buf[48];
    const char *s;
    size_t i = 0, len, d0;
    int neg = 0;
    int64_t v = 0;

    if (ps->tok.type != T_WORD) {
        snprintf(buf, sizeof buf, "the %s, a whole number", what);
        expected(ps, buf);
    }
    s = ps->tok.s;
    len = ps->tok.len;
    if (s[0] == '-') {
        neg = 1;
        i = 1;
    }
    d0 = i;
    for (; i < len; i++) {
        if (s[i] < '0' || s[i] > '9')
            fail(ps, EINVAL, ps->tok.line, ps->tok.col + (int)i,
                 "the %s must be a whole number, found '%s'", what, show(sh, s, len));
        if (v <= MULT_CAP)
            v = v * 10 + (s[i] - '0');
    }
    if (i == d0)
        fail(ps, EINVAL, ps->tok.line, ps->tok.col, "the %s must be a whole number, found '%s'",
             what, show(sh, s, len));
    if (neg)
        v = -v;
    if (v < lo || v > hi)
        fail(ps, E2BIG, ps->tok.line, ps->tok.col, "the %s must be %lld to %lld, not '%s'", what,
             (long long)lo, (long long)hi, show(sh, s, len));
    advance(ps);
    return v;
}

static int64_t take_dur(ps_t *ps)
{
    char sh[24];
    const char *s;
    size_t i = 0, len, d0;
    int neg = 0;
    int64_t v = 0, mult;

    if (ps->tok.type != T_WORD)
        expected(ps, "a duration like 10ms");
    s = ps->tok.s;
    len = ps->tok.len;
    if (s[0] == '-') {
        neg = 1;
        i = 1;
    }
    d0 = i;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        if (v <= MULT_CAP)
            v = v * 10 + (s[i] - '0');
        i++;
    }
    if (i == d0)
        fail(ps, EINVAL, ps->tok.line, ps->tok.col + (int)i,
             "expected a duration like 10ms, found '%s'", show(sh, s, len));
    if (i < len && s[i] == '.')
        fail(ps, EINVAL, ps->tok.line, ps->tok.col + (int)i,
             "no fractions: write 1500us, not 1.5ms ('%s')", show(sh, s, len));
    if (i == len)
        fail(ps, EINVAL, ps->tok.line, ps->tok.col + (int)i,
             "'%s' needs a unit: us, ms or s", show(sh, s, len));
    if (len - i == 2 && s[i] == 'u' && s[i + 1] == 's')
        mult = 1000;
    else if (len - i == 2 && s[i] == 'm' && s[i + 1] == 's')
        mult = 1000000;
    else if (len - i == 1 && s[i] == 's')
        mult = 1000000000;
    else
        fail(ps, EINVAL, ps->tok.line, ps->tok.col + (int)i,
             "unknown unit in '%s': use us, ms or s", show(sh, s, len));
    if (neg || v == 0 || v > DUR_MAX_NS / mult || v * mult < DUR_MIN_NS)
        fail(ps, E2BIG, ps->tok.line, ps->tok.col, "a duration must be 1us to 60s, not '%s'",
             show(sh, s, len));
    advance(ps);
    return v * mult;
}

static void note_prio(ps_t *ps, int32_t p)
{
    hog_prog_t *o = ps->out;
    if (o->min_prio == 0 || p < o->min_prio)
        o->min_prio = p;
    if (p > o->max_prio)
        o->max_prio = p;
}

static int32_t take_prio(ps_t *ps)
{
    int32_t p = (int32_t)take_num(ps, "priority", HOG_PRIO_MIN, HOG_PRIO_MAX);
    note_prio(ps, p);
    return p;
}

static int32_t take_count(ps_t *ps)
{
    return (int32_t)take_num(ps, "count", 1, INT32_MAX);
}

/* ------------------------------------------------------------ statements --- */

static int32_t parse_stmts(ps_t *ps, int depth, int64_t mult, int forever, const tok_t *open);

static int32_t new_node(ps_t *ps, hog_op_t op, const tok_t *kw)
{
    hog_prog_t *o = ps->out;
    hog_node_t *n;
    if (o->nnodes >= HOG_MAX_NODES)
        fail(ps, E2BIG, kw->line, kw->col, "the program has more than %d statements", HOG_MAX_NODES);
    n = &o->nodes[o->nnodes];
    memset(n, 0, sizeof *n);
    n->op = op;
    n->line = kw->line;
    n->body = -1;
    n->next = -1;
    return o->nnodes++;
}

/* "{" statements "}" for the statement at `depth`; returns the first node or -1. */
static int32_t parse_block(ps_t *ps, int depth, int64_t mult, int forever)
{
    tok_t open = ps->tok;
    int32_t head;

    if (ps->tok.type != T_LBRACE)
        expected(ps, "'{' to start a block");
    if (depth + 1 > HOG_MAX_DEPTH)
        fail(ps, E2BIG, open.line, open.col, "blocks are nested more than %d deep", HOG_MAX_DEPTH);
    if (depth + 1 > ps->out->depth)
        ps->out->depth = depth + 1;
    advance(ps);
    head = parse_stmts(ps, depth + 1, mult, forever, &open);
    return head;
}

static void reject_unbounded(ps_t *ps, const tok_t *kw, int forever, const char *what)
{
    if (forever)
        fail(ps, E2BIG, kw->line, kw->col,
             "%s inside 'repeat forever' would start an unbounded number of them", what);
}

static void add_threads(ps_t *ps, const tok_t *kw, int64_t n)
{
    ps->threads += n;
    if (ps->threads > HOG_MAX_THREADS)
        fail(ps, E2BIG, kw->line, kw->col, "the program would start more than %d threads",
             HOG_MAX_THREADS);
}

/* Can running this block advance time on the calling thread? Only spin, sleep,
 * edge and send do, whether directly or inside a nested repeat. The bodies of
 * spawn, thread and fork run elsewhere, so they do not count. */
static int takes_time(const hog_prog_t *p, int32_t head)
{
    for (int32_t i = head; i >= 0; i = p->nodes[i].next) {
        const hog_node_t *n = &p->nodes[i];
        if (n->op == HOG_SPIN || n->op == HOG_SLEEP || n->op == HOG_EDGE || n->op == HOG_SEND)
            return 1;
        if (n->op == HOG_REPEAT && takes_time(p, n->body))
            return 1;
    }
    return 0;
}

static int32_t parse_stmt(ps_t *ps, int depth, int64_t mult, int forever)
{
    static const struct { const char *kw; hog_op_t op; } ops[] = {
        { "spin", HOG_SPIN }, { "sleep", HOG_SLEEP }, { "setprio", HOG_SETPRIO },
        { "spawn", HOG_SPAWN }, { "thread", HOG_THREAD }, { "fork", HOG_FORK },
        { "edge", HOG_EDGE }, { "send", HOG_SEND }, { "repeat", HOG_REPEAT },
    };
    tok_t kw = ps->tok;
    char sh[24];
    size_t k;
    int32_t idx;

    if (kw.type != T_WORD)
        expected(ps, "a statement (spin, sleep, spawn, ...)");
    for (k = 0; k < sizeof ops / sizeof ops[0]; k++)
        if (tok_is(ps, ops[k].kw))
            break;
    if (k == sizeof ops / sizeof ops[0])
        fail(ps, EINVAL, kw.line, kw.col,
             "unknown statement '%s'; use spin, sleep, setprio, spawn, thread, fork, edge, send or repeat",
             show(sh, kw.s, kw.len));
    advance(ps);
    idx = new_node(ps, ops[k].op, &kw);

#define NODE (&ps->out->nodes[idx])
    switch (ops[k].op) {
    case HOG_SPIN:
    case HOG_SLEEP:
        NODE->a_ns = take_dur(ps);
        break;
    case HOG_SETPRIO:
        NODE->prio = take_prio(ps);
        break;
    case HOG_SPAWN: {
        int32_t n = take_count(ps);
        int64_t m;
        reject_unbounded(ps, &kw, forever, "'spawn'");
        NODE->count = n;
        if (tok_is(ps, "inherit")) {
            NODE->prio = 0;
            advance(ps);
        } else if (tok_is(ps, "prio")) {
            advance(ps);
            NODE->prio = take_prio(ps);
        } else {
            expected(ps, "'inherit' or 'prio' after the spawn count");
        }
        m = sat_mul(mult, n);
        add_threads(ps, &kw, m);
        {
            int32_t body = parse_block(ps, depth, m, forever);
            NODE->body = body;
        }
        break;
    }
    case HOG_THREAD: {
        int32_t body;
        reject_unbounded(ps, &kw, forever, "'thread'");
        add_threads(ps, &kw, mult);
        body = parse_block(ps, depth, mult, forever);
        NODE->body = body;
        break;
    }
    case HOG_FORK: {
        int32_t n = take_count(ps), body;
        int64_t m;
        reject_unbounded(ps, &kw, forever, "'fork'");
        NODE->count = n;
        m = sat_mul(mult, n);
        ps->forks += m;
        if (ps->forks > HOG_MAX_FORKS)
            fail(ps, E2BIG, kw.line, kw.col, "the program would fork more than %d processes",
                 HOG_MAX_FORKS);
        body = parse_block(ps, depth, m, forever);
        NODE->body = body;
        break;
    }
    case HOG_EDGE:
        NODE->a_ns = take_dur(ps);
        NODE->b_ns = take_dur(ps);
        NODE->count = take_count(ps);
        break;
    case HOG_SEND: {
        size_t i;
        if (ps->tok.type != T_WORD)
            expected(ps, "a server name");
        for (i = 0; i < ps->tok.len; i++) {
            char c = ps->tok.s[i];
            int ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     c == '_' || c == '-';
            if (i == HOG_NAME_MAX)
                fail(ps, EINVAL, ps->tok.line, ps->tok.col + (int)i,
                     "server name '%s' is too long (at most %d characters)",
                     show(sh, ps->tok.s, ps->tok.len), HOG_NAME_MAX);
            if (!ok)
                fail(ps, EINVAL, ps->tok.line, ps->tok.col + (int)i,
                     "bad character '%c' in server name (use letters, digits, '_' or '-')", c);
        }
        memcpy(NODE->name, ps->tok.s, ps->tok.len);
        advance(ps);
        if (tok_is(ps, "forever")) {
            NODE->count = HOG_FOREVER;
            advance(ps);
        } else {
            NODE->count = take_count(ps);
        }
        NODE->a_ns = take_dur(ps);
        ps->out->sends = 1;
        break;
    }
    case HOG_REPEAT: {
        int32_t body;
        int64_t m = mult;
        int inner_forever = forever;
        if (tok_is(ps, "forever")) {
            NODE->count = HOG_FOREVER;
            inner_forever = 1;
            advance(ps);
        } else {
            NODE->count = take_count(ps);
            m = sat_mul(mult, NODE->count);
        }
        body = parse_block(ps, depth, m, inner_forever);
        NODE->body = body;
        /* A forever loop that never spends time would spin an executor without
         * the clock moving (the simulator's clock is simulated), so the 60 s
         * kill would never arrive. Finite loops end by count and are fine. */
        if (NODE->count == HOG_FOREVER && !takes_time(ps->out, body))
            fail(ps, EINVAL, kw.line, kw.col,
                 "repeat forever needs a statement that takes time (spin, sleep, edge or send)");
        break;
    }
    }
#undef NODE
    return idx;
}

/* Statements up to the closing '}' (when `open` is set) or the end of the text. */
static int32_t parse_stmts(ps_t *ps, int depth, int64_t mult, int forever, const tok_t *open)
{
    int32_t head = -1, tail = -1;
    char sh[32];

    for (;;) {
        int32_t idx;
        while (ps->tok.type == T_NL || ps->tok.type == T_SEMI)
            advance(ps);
        if (ps->tok.type == T_EOF) {
            if (open)
                fail(ps, EINVAL, open->line, open->col, "this '{' is never closed with a '}'");
            return head;
        }
        if (ps->tok.type == T_RBRACE) {
            if (!open)
                fail(ps, EINVAL, ps->tok.line, ps->tok.col, "this '}' has no matching '{'");
            advance(ps);
            return head;
        }
        idx = parse_stmt(ps, depth, mult, forever);
        if (tail < 0)
            head = idx;
        else
            ps->out->nodes[tail].next = idx;
        tail = idx;
        if (ps->tok.type != T_NL && ps->tok.type != T_SEMI && ps->tok.type != T_RBRACE &&
            ps->tok.type != T_EOF)
            fail(ps, EINVAL, ps->tok.line, ps->tok.col,
                 "unexpected %s after the statement; use a new line or ';' between statements",
                 tok_show(ps, sh));
    }
}

int hog_parse(const char *text, hog_prog_t *out, hog_err_t *err)
{
    ps_t ps;
    hog_err_t scratch;
    size_t n = 0;
    int rc;

    if (!err)
        err = &scratch;
    out->nnodes = 0;
    out->root = -1;
    out->threads = out->forks = out->depth = 0;
    out->min_prio = out->max_prio = 0;
    out->sends = 0;

    err->line = 1;
    err->col = 1;
    err->msg[0] = '\0';
    if (!text) {
        snprintf(err->msg, sizeof err->msg, "no program text");
        return EINVAL;
    }
    while (n <= HOG_MAX_TEXT && text[n])
        n++;
    if (n > HOG_MAX_TEXT) {
        snprintf(err->msg, sizeof err->msg, "the program is longer than %d bytes", HOG_MAX_TEXT);
        return E2BIG;
    }

    memset(&ps, 0, sizeof ps);
    ps.p = ps.line_start = text;
    ps.line = ps.prev_line = ps.prev_col = 1;
    ps.out = out;
    ps.err = err;
    ps.tok.type = T_NL;   /* so the first advance() does not record a previous token */

    rc = setjmp(ps.jb);
    if (rc) {
        out->nnodes = 0;
        out->root = -1;
        out->threads = out->forks = out->depth = 0;
        out->min_prio = out->max_prio = 0;
        out->sends = 0;
        return rc;
    }
    advance(&ps);
    out->root = parse_stmts(&ps, 0, 1, 0, NULL);
    out->threads = (int32_t)ps.threads;
    out->forks = (int32_t)ps.forks;
    return 0;
}

/* ---------------------------------------------------------------- printer --- */

typedef struct {
    char *buf;
    int   cap, n;
    int   steps;     /* nodes printed, to stop on a corrupt (cyclic) program */
} pbuf_t;

#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static void put(pbuf_t *b, const char *fmt, ...)
{
    va_list ap;
    char *dst = (b->cap > 0 && b->n < b->cap) ? b->buf + b->n : NULL;
    size_t room = dst ? (size_t)(b->cap - b->n) : 0;
    int w;

    va_start(ap, fmt);
    w = vsnprintf(dst, room, fmt, ap);
    va_end(ap);
    if (w > 0)
        b->n += w;
}

static void put_dur(pbuf_t *b, int64_t ns)
{
    if (ns % 1000000000LL == 0)
        put(b, "%llds", (long long)(ns / 1000000000LL));
    else if (ns % 1000000LL == 0)
        put(b, "%lldms", (long long)(ns / 1000000LL));
    else
        put(b, "%lldus", (long long)(ns / 1000LL));
}

static void put_count(pbuf_t *b, int32_t count)
{
    if (count == HOG_FOREVER)
        put(b, "forever");
    else
        put(b, "%d", (int)count);
}

static void put_stmt(pbuf_t *b, const hog_prog_t *p, int32_t idx, int depth);

static void put_block(pbuf_t *b, const hog_prog_t *p, int32_t body, int depth)
{
    int first = 1;
    if (body < 0 || depth > HOG_MAX_DEPTH) {
        put(b, "{ }");
        return;
    }
    put(b, "{ ");
    for (int32_t i = body; i >= 0 && i < p->nnodes && b->steps <= p->nnodes; i = p->nodes[i].next) {
        if (!first)
            put(b, "; ");
        first = 0;
        put_stmt(b, p, i, depth);
    }
    put(b, " }");
}

static void put_stmt(pbuf_t *b, const hog_prog_t *p, int32_t idx, int depth)
{
    const hog_node_t *n = &p->nodes[idx];

    b->steps++;
    switch (n->op) {
    case HOG_SPIN:
        put(b, "spin ");
        put_dur(b, n->a_ns);
        break;
    case HOG_SLEEP:
        put(b, "sleep ");
        put_dur(b, n->a_ns);
        break;
    case HOG_SETPRIO:
        put(b, "setprio %d", (int)n->prio);
        break;
    case HOG_SPAWN:
        if (n->prio)
            put(b, "spawn %d prio %d ", (int)n->count, (int)n->prio);
        else
            put(b, "spawn %d inherit ", (int)n->count);
        put_block(b, p, n->body, depth + 1);
        break;
    case HOG_THREAD:
        put(b, "thread ");
        put_block(b, p, n->body, depth + 1);
        break;
    case HOG_FORK:
        put(b, "fork %d ", (int)n->count);
        put_block(b, p, n->body, depth + 1);
        break;
    case HOG_EDGE:
        put(b, "edge ");
        put_dur(b, n->a_ns);
        put(b, " ");
        put_dur(b, n->b_ns);
        put(b, " %d", (int)n->count);
        break;
    case HOG_SEND:
        put(b, "send %.*s ", HOG_NAME_MAX, n->name);
        put_count(b, n->count);
        put(b, " ");
        put_dur(b, n->a_ns);
        break;
    case HOG_REPEAT:
        put(b, "repeat ");
        put_count(b, n->count);
        put(b, " ");
        put_block(b, p, n->body, depth + 1);
        break;
    }
}

int hog_print(char *buf, int cap, const hog_prog_t *p)
{
    pbuf_t b = { buf, cap, 0, 0 };

    if (cap > 0)
        buf[0] = '\0';
    for (int32_t i = p->root; i >= 0 && i < p->nnodes && b.steps <= p->nnodes; i = p->nodes[i].next) {
        put_stmt(&b, p, i, 0);
        put(&b, "\n");
    }
    return b.n;
}
