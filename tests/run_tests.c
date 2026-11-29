/* run_tests.c - runs every registered suite; exit status 1 on any failure. */
#include "tt.h"

int tt_checks;
int tt_failures;
const char *tt_current;

extern const tt_case_t bound_cases[];

static const tt_case_t *const suites[] = { bound_cases };

int main(void)
{
    int cases = 0, failed_cases = 0;
    for (size_t s = 0; s < sizeof suites / sizeof suites[0]; s++) {
        for (const tt_case_t *c = suites[s]; c->name; c++) {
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
