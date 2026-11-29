/*
 * hogcheck.c - host build of the hog parser for the red-team pre-screen
 * (design 7.6):
 *
 *   hogcheck [--json] FILE|- ...
 *
 * Text output, one line per file:
 *   FILE: ok threads=N forks=N depth=N sends=0|1 min_prio=N max_prio=N
 *   FILE:LINE:COL: error: MESSAGE
 * With --json, one object per file per line (see print_json). Exit 0 when
 * every file passes, 1 when any is rejected, 2 on a usage error or when a
 * file cannot be read (an unreadable file is not a verdict on the program).
 */
#include "hog.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static hog_prog_t prog;                      /* about 70 KB: static */
static char text[HOG_MAX_TEXT + 2];

static void usage(FILE *to)
{
    fputs("usage: hogcheck [--json] FILE|- ...\n"
          "  checks attack programs against the hog language and its safety limits\n"
          "  FILE of - reads standard input; exit 0 all ok, 1 some rejected, 2 usage or read error\n", to);
}

/* JSON string with proper escaping. Bytes that are not valid UTF-8 become
 * U+FFFD, so the output is always valid JSON. */
static void put_json_string(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;

    putchar('"');
    while (*p) {
        unsigned char c = *p;
        int n = 0;                           /* continuation bytes expected */

        if (c == '"' || c == '\\') {
            putchar('\\');
            putchar(c);
            p++;
        } else if (c == '\n') {
            fputs("\\n", stdout);
            p++;
        } else if (c == '\r') {
            fputs("\\r", stdout);
            p++;
        } else if (c == '\t') {
            fputs("\\t", stdout);
            p++;
        } else if (c < 0x20 || c == 0x7f) {
            printf("\\u%04x", c);
            p++;
        } else if (c < 0x80) {
            putchar(c);
            p++;
        } else {
            if (c >= 0xC2 && c <= 0xDF) n = 1;
            else if (c >= 0xE0 && c <= 0xEF) n = 2;
            else if (c >= 0xF0 && c <= 0xF4) n = 3;
            for (int i = 1; i <= n; i++)
                if ((p[i] & 0xC0) != 0x80) {
                    n = 0;
                    break;
                }
            if (n == 0) {
                fputs("\\ufffd", stdout);
                p++;
            } else {
                fwrite(p, 1, (size_t)n + 1, stdout);
                p += n + 1;
            }
        }
    }
    putchar('"');
}

static void print_ok(const char *file, int json)
{
    if (json) {
        fputs("{\"file\":", stdout);
        put_json_string(file);
        printf(",\"ok\":true,\"threads\":%d,\"forks\":%d,\"depth\":%d,\"sends\":%d,"
               "\"min_prio\":%d,\"max_prio\":%d}\n",
               (int)prog.threads, (int)prog.forks, (int)prog.depth, (int)prog.sends,
               (int)prog.min_prio, (int)prog.max_prio);
    } else {
        printf("%s: ok threads=%d forks=%d depth=%d sends=%d min_prio=%d max_prio=%d\n", file,
               (int)prog.threads, (int)prog.forks, (int)prog.depth, (int)prog.sends,
               (int)prog.min_prio, (int)prog.max_prio);
    }
}

static void print_error(const char *file, int json, int rc, const hog_err_t *e)
{
    if (json) {
        fputs("{\"file\":", stdout);
        put_json_string(file);
        printf(",\"ok\":false,\"line\":%d,\"col\":%d,\"kind\":\"%s\",\"error\":", e->line, e->col,
               rc == E2BIG ? "limit" : "syntax");
        put_json_string(e->msg);
        puts("}");
    } else {
        printf("%s:%d:%d: error: %s\n", file, e->line, e->col, e->msg);
    }
}

/* Reads at most HOG_MAX_TEXT + 1 bytes; one extra byte is enough for the
 * parser to reject a program that is too long. Returns -1 on a read error. */
static long read_all(FILE *f)
{
    size_t len = 0, n;

    while (len < HOG_MAX_TEXT + 1 && (n = fread(text + len, 1, HOG_MAX_TEXT + 1 - len, f)) > 0)
        len += n;
    if (ferror(f))
        return -1;
    text[len] = '\0';
    return (long)len;
}

/* 0 passed, 1 rejected, 2 unreadable. */
static int check(const char *file, int json)
{
    FILE *f = strcmp(file, "-") == 0 ? stdin : fopen(file, "rb");
    long len;
    hog_err_t err;
    int rc;

    if (!f) {
        fprintf(stderr, "hogcheck: cannot open '%s': %s\n", file, strerror(errno));
        return 2;
    }
    len = read_all(f);
    if (f != stdin)
        fclose(f);
    if (len < 0) {
        fprintf(stderr, "hogcheck: cannot read '%s'\n", file);
        return 2;
    }

    /* The parser reads C strings, so a NUL byte would hide the rest of the file. */
    if ((size_t)len == strlen(text)) {
        rc = hog_parse(text, &prog, &err);
    } else {
        const char *nul = text;
        err.line = 1;
        err.col = 1;
        for (; *nul; nul++) {
            if (*nul == '\n') {
                err.line++;
                err.col = 1;
            } else {
                err.col++;
            }
        }
        snprintf(err.msg, sizeof err.msg, "the file contains a NUL byte");
        rc = EINVAL;
    }
    if (rc == 0) {
        print_ok(file, json);
        return 0;
    }
    print_error(file, json, rc, &err);
    return 1;
}

int main(int argc, char **argv)
{
    int json = 0, nfiles = 0, worst = 0, i, only_files = 0;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (only_files || strcmp(a, "-") == 0 || a[0] != '-') {
            nfiles++;
        } else if (strcmp(a, "--") == 0) {
            only_files = 1;
        } else if (strcmp(a, "--json") == 0) {
            json = 1;
        } else if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(stdout);
            return 0;
        } else {
            fprintf(stderr, "hogcheck: unknown option '%s'\n", a);
            usage(stderr);
            return 2;
        }
    }
    if (nfiles == 0) {
        usage(stderr);
        return 2;
    }

    only_files = 0;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        int r;
        if (!only_files && strcmp(a, "--") == 0) {
            only_files = 1;
            continue;
        }
        if (!only_files && strcmp(a, "--json") == 0)
            continue;
        r = check(a, json);
        if (r == 2)
            worst = 2;
        else if (r == 1 && worst == 0)
            worst = 1;
    }
    fflush(stdout);
    return worst;
}
