/* tt.h - a tiny test harness. Each test file defines TT_SUITE(name) functions
 * and registers them in tests/run_tests.c. No dependencies beyond libc. */
#ifndef BUDGET_TT_H
#define BUDGET_TT_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern int tt_checks;
extern int tt_failures;
extern const char *tt_current;

#define TT_FAIL_AT(fmt, ...)                                                  \
    do {                                                                      \
        tt_failures++;                                                        \
        fprintf(stderr, "FAIL %s (%s:%d): " fmt "\n", tt_current, __FILE__,   \
                __LINE__, __VA_ARGS__);                                       \
    } while (0)

#define CHECK(cond)                                                           \
    do {                                                                      \
        tt_checks++;                                                          \
        if (!(cond)) TT_FAIL_AT("%s", #cond);                                 \
    } while (0)

#define CHECK_I64(got, want)                                                  \
    do {                                                                      \
        long long g_ = (long long)(got), w_ = (long long)(want);              \
        tt_checks++;                                                          \
        if (g_ != w_) TT_FAIL_AT("%s = %lld, want %lld", #got, g_, w_);       \
    } while (0)

#define CHECK_STR_HAS(hay, needle)                                            \
    do {                                                                      \
        tt_checks++;                                                          \
        if (!strstr((hay), (needle)))                                         \
            TT_FAIL_AT("%s does not contain \"%s\"", #hay, (needle));         \
    } while (0)

typedef struct {
    const char *name;
    void (*fn)(void);
} tt_case_t;

#define MS(x) ((int64_t)((x) * 1000000.0 + 0.5))   /* ms literal -> ns, test use only */

#endif /* BUDGET_TT_H */
