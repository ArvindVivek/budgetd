/*
 * run_tests.c - runs every registered suite; exit status 1 on any failure.
 *
 * Suites register by file name: tests/test_<name>.c (or tests/sim/test_<name>.c)
 * defines `const tt_case_t <name>_cases[]`, and the Makefile passes the list
 * of names as TT_SUITES, e.g. -DTT_SUITES='X(bound) X(group)'. Adding a test
 * file is enough; nothing here changes.
 */
#include <string.h>
#include "tt.h"

int tt_checks;
int tt_failures;
const char *tt_current;

#ifndef TT_SUITES
#error "build with -DTT_SUITES='X(name) ...' (the Makefile does this)"
#endif

#define X(n) extern const tt_case_t n##_cases[];
TT_SUITES
#undef X

#define X(n) { #n, n##_cases },
static const struct { const char *name; const tt_case_t *cases; } suites[] = { TT_SUITES };
#undef X

/* Optional argument: run only the suites whose names are given. */
static int wanted(const char *name, int argc, char **argv)
{
    if (argc < 2)
        return 1;
    for (int i = 1; i < argc; i++)
        if (strcmp(argv[i], name) == 0)
            return 1;
    return 0;
}

int main(int argc, char **argv)
{
    int cases = 0, failed_cases = 0;
    for (size_t s = 0; s < sizeof suites / sizeof suites[0]; s++) {
        if (!wanted(suites[s].name, argc, argv))
            continue;
        for (const tt_case_t *c = suites[s].cases; c->name; c++) {
            int before = tt_failures;
            tt_current = c->name;
            c->fn();
            cases++;
            if (tt_failures != before)
                failed_cases++;
        }
    }
    printf("%d/%d test cases passed (%d checks, %d failed)\n",
           cases - failed_cases, cases, tt_checks, tt_failures);
    return failed_cases ? 1 : 0;
}
