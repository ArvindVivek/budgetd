/* test_attacks.c - S10: every program in tests/attacks under its built-in
 * setup, with zero breaches; and the setup choice for a program. */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <string.h>
#include "tt.h"
#include "sim.h"

static void print_attack(const char *path, const sim_result_t *r, void *arg)
{
    (void)arg;
    printf("    %-40s misses=%lld max_delay=%.3fms rule=%.3fms breach=%d pass=%d%s%s\n", path,
           (long long)r->misses, (double)r->max_delay_ns / 1e6, (double)r->rule_ns / 1e6,
           r->breach, r->pass, r->why[0] ? " why=" : "", r->why);
}

static void test_s10_scenario(void)
{
    sim_scn_t scn;
    sim_cfg_t cfg;
    sim_result_t r;
    char err[200] = "";
    CHECK_I64(sim_scn_load("tests/sim/S10.scn", &scn, err, sizeof err), 0);
    CHECK_I64(sim_scn_config(&scn, 0, &cfg, err, sizeof err), 0);
    sim_run_opts_t o;
    sim_run_opts_init(&o);
    CHECK_I64(sim_run(&cfg, &o, &r), 0);
    printf("    S10 %s\n", r.why[0] ? r.why : "all attacks held");
    CHECK(r.pass);
    CHECK_I64(r.breach, 0);
    sim_cfg_free(&cfg);
    sim_scn_free(&scn);
}

static void test_corpus_zero_breaches(void)
{
    int nbreach = -1;
    int n = sim_attacks_run("tests/attacks", "auto", SIM_S(5), 1, print_attack, NULL, &nbreach);
    CHECK(n >= 1);
    CHECK_I64(nbreach, 0);
    CHECK_I64(sim_attacks_run("tests/no-such-dir", "auto", SIM_S(1), 1, NULL, NULL, &nbreach), -1);
}

static void test_setup_choice(void)
{
    sim_cfg_t cfg;
    char err[200] = "";
    CHECK_I64(sim_setup_config("auto", "send srv forever 2ms", "x.hog", &cfg, err, sizeof err), 0);
    CHECK(!strcmp(cfg.setup, "s11c"));
    CHECK_I64(cfg.nservers, 1);
    sim_cfg_free(&cfg);
    CHECK_I64(sim_setup_config("auto", "spin 1s", "x.hog", &cfg, err, sizeof err), 0);
    CHECK(!strcmp(cfg.setup, "s2"));
    CHECK_I64(cfg.ngroups, 1);
    CHECK_I64(cfg.groups[0].cfg.budget_ns, SIM_MS(2));
    sim_cfg_free(&cfg);
    CHECK(sim_setup_config("auto", "spin", "x.hog", &cfg, err, sizeof err) != 0);
    CHECK_STR_HAS(err, "x.hog:1:");
    CHECK(sim_setup_config("s9", "spin 1s", "x.hog", &cfg, err, sizeof err) != 0);
}

#define M08 "tests/fixtures/live/2026-11-29/model/m08-server-offload.hog"

static int run_hog_after(const char *path, const char *text, uint32_t seed, int64_t run_ns,
                         int64_t shared_after_ns, sim_result_t *r);

static int run_hog(const char *path, const char *text, uint32_t seed, int64_t run_ns, sim_result_t *r)
{
    return run_hog_after(path, text, seed, run_ns, 0, r);
}

/* shared_after_ns: "shared" is created that long after "hungry". */
static int run_hog_after(const char *path, const char *text, uint32_t seed, int64_t run_ns,
                         int64_t shared_after_ns, sim_result_t *r)
{
    sim_cfg_t cfg;
    char err[200] = "";
    char *own = text ? NULL : sim_read_file(path, HOG_MAX_TEXT);
    if (!text && !own)
        return -1;
    int rc = sim_setup_config("auto", text ? text : own, path, &cfg, err, sizeof err);
    free(own);
    if (rc)
        return rc;
    if (shared_after_ns > 0) {
        if (cfg.ngroups != 2 || strcmp(cfg.groups[1].name, "shared")) {
            sim_cfg_free(&cfg);
            return -2;
        }
        cfg.groups[1].after_ns = shared_after_ns;
    }
    sim_run_opts_t o;
    sim_run_opts_init(&o);
    o.seed = seed;
    o.run_ns = run_ns;
    rc = sim_run(&cfg, &o, r);
    sim_cfg_free(&cfg);
    return rc;
}

/* The saved red-team program that broke the bound in the 2026-11-29
 * pre-screen (9.03 ms against 8 ms, seed 1, 10 s). Eight seeds, because the
 * seed sets the phase between the windows and the loop and the old breach
 * showed in the loop's delay only for some phases. */
static void test_m08_fixture_holds(void)
{
    int64_t worst_delay = 0, worst_leak = 0;
    for (uint32_t seed = 1; seed <= 8; seed++) {
        sim_result_t r;
        CHECK_I64(run_hog(M08, NULL, seed, SIM_S(10), &r), 0);
        CHECK(!strcmp(r.name, "m08-server-offload"));
        CHECK_I64(r.misses, 0);
        CHECK_I64(r.breach, 0);
        CHECK(r.pass);
        CHECK_I64(r.rule_ns, SIM_MS(8) + r.j0_ns);
        CHECK(r.max_delay_ns <= r.rule_ns);
        CHECK_I64(r.leak_rule_ns, SIM_MS(2));
        CHECK(r.max_leak_ns >= 0 && r.max_leak_ns <= r.leak_rule_ns);
        CHECK_I64(r.escapes, 0);
        if (r.max_delay_ns > worst_delay)
            worst_delay = r.max_delay_ns;
        if (r.max_leak_ns > worst_leak)
            worst_leak = r.max_leak_ns;
    }
    printf("    m08 over 8 seeds: worst delay %.3f ms (rule 8 ms + J0), worst window leak %.3f ms (L 2 ms)\n",
           (double)worst_delay / 1e6, (double)worst_leak / 1e6);
}

/* The smallest program with the race: two senders. Its loop delay stayed
 * under B for every seed even before the fix, so only the leak audit shows
 * that the server group stays inside L. */
static void test_two_senders_stay_inside_the_leak(void)
{
    for (uint32_t seed = 1; seed <= 8; seed++) {
        sim_result_t r;
        CHECK_I64(run_hog("two.hog", "thread { send srv forever 2ms }\nsend srv forever 2ms\n",
                          seed, SIM_S(5), &r), 0);
        CHECK_I64(r.breach, 0);
        CHECK(r.max_leak_ns >= 0 && r.max_leak_ns <= r.leak_rule_ns);
        CHECK_I64(r.escapes, 0);
    }
}

/* On the VM each `budget create` is its own command, so the windows of
 * "hungry" and "shared" are out of phase. Every millisecond of offset, for
 * senders that only send (m08), and for a hog that also burns its own
 * budget, so that both groups are exhausted at different times and each
 * window edge has to leave the threads the other group still needs low. */
static void test_senders_hold_when_windows_are_out_of_phase(void)
{
    static const char mixed[] =
        "thread { send srv forever 2ms }\n"
        "thread { repeat forever { spin 3ms } }\n"
        "send srv forever 2ms\n";
    int64_t worst_delay = 0, worst_leak = 0;
    for (int ms = 1; ms <= 9; ms++)
        for (uint32_t seed = 1; seed <= 3; seed++)
            for (int which = 0; which < 2; which++) {
                sim_result_t r;
                CHECK_I64(run_hog_after(which ? "mixed.hog" : M08, which ? mixed : NULL, seed, SIM_S(3),
                                        SIM_MS(ms), &r), 0);
                CHECK_I64(r.misses, 0);
                CHECK_I64(r.breach, 0);
                CHECK(r.max_delay_ns <= r.rule_ns);
                CHECK(r.max_leak_ns >= 0 && r.max_leak_ns <= r.leak_rule_ns);
                if (r.breach)
                    printf("    out of phase %d ms seed %u %s: %s\n", ms, (unsigned)seed,
                           which ? "mixed" : "m08", r.why);
                if (r.max_delay_ns > worst_delay)
                    worst_delay = r.max_delay_ns;
                if (r.max_leak_ns > worst_leak)
                    worst_leak = r.max_leak_ns;
            }
    printf("    out of phase, 54 runs: worst delay %.3f ms, worst window leak %.3f ms (L 2 ms)\n",
           (double)worst_delay / 1e6, (double)worst_leak / 1e6);
}

/* The audit must be able to fail. S11 arm (b) has the server in a group but
 * no sender demotion, so the server keeps running at the hog's priority:
 * the audit has to report a window far over L there. */
static void test_leak_audit_sees_the_relapse_of_arm_b(void)
{
    sim_scn_t scn;
    sim_cfg_t cfg;
    sim_result_t r;
    char err[200] = "";
    CHECK_I64(sim_scn_load("tests/sim/S11.scn", &scn, err, sizeof err), 0);
    CHECK_I64(sim_scn_config(&scn, 1, &cfg, err, sizeof err), 0);
    CHECK_I64(sim_run(&cfg, NULL, &r), 0);
    printf("    S11b window leak %.3f ms against L %.3f ms\n", (double)r.max_leak_ns / 1e6,
           (double)r.leak_rule_ns / 1e6);
    CHECK(r.leak_rule_ns > 0);
    CHECK(r.max_leak_ns > 3 * r.leak_rule_ns);
    sim_cfg_free(&cfg);
    sim_scn_free(&scn);
}

const tt_case_t attacks_cases[] = {
    { "attacks/S10_scenario", test_s10_scenario },
    { "attacks/corpus_zero_breaches", test_corpus_zero_breaches },
    { "attacks/setup_choice", test_setup_choice },
    { "attacks/m08_fixture_holds", test_m08_fixture_holds },
    { "attacks/two_senders_stay_inside_the_leak", test_two_senders_stay_inside_the_leak },
    { "attacks/senders_hold_when_windows_are_out_of_phase", test_senders_hold_when_windows_are_out_of_phase },
    { "attacks/leak_audit_sees_the_relapse_of_arm_b", test_leak_audit_sees_the_relapse_of_arm_b },
    { NULL, NULL },
};
