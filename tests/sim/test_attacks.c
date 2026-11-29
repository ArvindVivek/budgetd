/* test_attacks.c - S10: every program in tests/attacks under its built-in
 * setup, with zero breaches; and the setup choice for a program. */
#define _POSIX_C_SOURCE 200809L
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

const tt_case_t attacks_cases[] = {
    { "attacks/S10_scenario", test_s10_scenario },
    { "attacks/corpus_zero_breaches", test_corpus_zero_breaches },
    { "attacks/setup_choice", test_setup_choice },
    { NULL, NULL },
};
