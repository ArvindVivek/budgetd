/* test_scenarios.c - the .scn parser and the S0..S11 scenarios (S10, the
 * attack corpus, is in test_attacks.c). Each run must pass its own rules;
 * the numbers the design asks to see are printed, not asserted. */
#define _POSIX_C_SOURCE 200809L
#include <string.h>
#include "tt.h"
#include "sim.h"

#define NS_MS(x) ((double)(x) / 1e6)

static int parse_cfg(const char *text, int arm, sim_cfg_t *cfg, char *err, size_t cap)
{
    sim_scn_t scn;
    int rc = sim_scn_parse(text, "t.scn", &scn, err, cap);
    if (rc == 0) {
        rc = sim_scn_config(&scn, arm, cfg, err, cap);
        sim_scn_free(&scn);
    }
    return rc;
}

static void test_parse_values(void)
{
    sim_cfg_t cfg;
    char err[200] = "";
    const char *text =
        "# comment\n"
        "name = X\n"
        "seconds = 1.5\n"
        "group = g window=10ms budget=0.5ms critical=0 bg=5\n"
        "hog = h prio=30 cpus=1 join=g prog=spin 1s; sleep 2ms\n";
    CHECK_I64(parse_cfg(text, 0, &cfg, err, sizeof err), 0);
    CHECK_I64(cfg.run_ns, SIM_MS(1500));
    CHECK_I64(cfg.ngroups, 1);
    CHECK_I64(cfg.groups[0].cfg.window_ns, SIM_MS(10));
    CHECK_I64(cfg.groups[0].cfg.budget_ns, SIM_US(500));
    CHECK_I64(cfg.groups[0].cfg.bg_prio, 5);
    CHECK_I64(cfg.nhogs, 1);
    CHECK_I64(cfg.hogs[0].prio, 30);
    CHECK_I64(cfg.hogs[0].runmask, 1U << 1);
    CHECK_STR_HAS(cfg.hogs[0].text, "spin 1s; sleep 2ms");   /* prog takes the rest of the line */
    sim_cfg_free(&cfg);
}

static void test_parse_errors_name_the_line(void)
{
    sim_cfg_t cfg;
    char err[200] = "";
    CHECK(parse_cfg("seconds = 1\nbogus = 1\n", 0, &cfg, err, sizeof err) != 0);
    CHECK_STR_HAS(err, "t.scn:2:");
    CHECK(parse_cfg("seconds = 1\n\nno equals here\n", 0, &cfg, err, sizeof err) != 0);
    CHECK_STR_HAS(err, "t.scn:3:");
    CHECK(parse_cfg("seconds = 1x\n", 0, &cfg, err, sizeof err) != 0);
    CHECK_STR_HAS(err, "t.scn:1:");
    CHECK(parse_cfg("group = g window=10ms budget=2ms flavor=red\n", 0, &cfg, err, sizeof err) != 0);
    CHECK_STR_HAS(err, "unknown group field");
}

static void test_parse_arms(void)
{
    sim_scn_t scn;
    sim_cfg_t cfg;
    char err[200] = "";
    const char *text = "seconds = 1\narm = a\nseed = 5\narm = b\nseed = 6\n";
    CHECK_I64(sim_scn_parse(text, "dir/Z.scn", &scn, err, sizeof err), 0);
    CHECK_I64(sim_scn_narms(&scn), 2);
    CHECK_I64(sim_scn_config(&scn, 1, &cfg, err, sizeof err), 0);
    CHECK_I64(cfg.seed, 6);
    CHECK_STR_HAS(cfg.name, "/b");
    sim_cfg_free(&cfg);
    CHECK(sim_scn_config(&scn, 2, &cfg, err, sizeof err) != 0);
    sim_scn_free(&scn);
}

static void test_json_key_order(void)
{
    sim_result_t r;
    memset(&r, 0, sizeof r);
    strcpy(r.name, "S2");
    r.seed = 1;
    r.run_ns = SIM_S(10);
    char buf[1024];
    CHECK_I64(sim_result_json(&r, buf, sizeof buf), 0);
    static const char *keys[] = { "\"name\"", "\"seed\"", "\"seconds\"", "\"releases\"",
        "\"misses\"", "\"max_delay_ns\"", "\"bound_ns\"", "\"rule_ns\"", "\"pass\"",
        "\"breach\"", "\"escape_type\"", "\"demotions\"", "\"escapes\"",
        "\"max_reaction_ns\"", "\"poll\"" };
    const char *at = buf;
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        const char *k = strstr(at, keys[i]);
        CHECK(k != NULL);
        if (k)
            at = k;
    }
    CHECK(buf[0] == '{' && strchr(buf, '\n') == NULL);
}

static void print_result(const sim_result_t *r)
{
    printf("    %-10s releases=%lld misses=%lld max_delay=%.3fms rule=%.3fms pass=%d%s%s\n",
           r->name, (long long)r->releases, (long long)r->misses, NS_MS(r->max_delay_ns),
           NS_MS(r->rule_ns), r->pass, r->why[0] ? " why=" : "", r->why);
}

/* Run every arm of path, each must pass. Returns the last arm's result. */
static void run_file(const char *path, const sim_run_opts_t *o, sim_result_t *out, int narm_want)
{
    sim_scn_t scn;
    char err[200] = "";
    int rc = sim_scn_load(path, &scn, err, sizeof err);
    CHECK_I64(rc, 0);
    if (rc) {
        printf("    %s\n", err);
        return;
    }
    int n = sim_scn_narms(&scn);
    CHECK_I64(n, narm_want);
    for (int a = 0; a < n; a++) {
        sim_cfg_t cfg;
        sim_result_t r;
        CHECK_I64(sim_scn_config(&scn, a, &cfg, err, sizeof err), 0);
        CHECK_I64(sim_run(&cfg, o, &r), 0);
        print_result(&r);
        CHECK(r.pass);
        CHECK_I64(r.sim_errors, 0);
        if (out)
            out[a] = r;
        sim_cfg_free(&cfg);
    }
    sim_scn_free(&scn);
}

static void run_one(const char *path, sim_result_t *out)
{
    sim_run_opts_t o;
    sim_run_opts_init(&o);
    run_file(path, &o, out, 1);
}

static void test_s0(void)
{
    sim_result_t r;
    run_one("tests/sim/S0.scn", &r);
    printf("    J0 = %.3f ms\n", NS_MS(r.max_delay_ns));
    CHECK_I64(r.misses, 0);
    CHECK_I64(r.max_delay_ns, sim_j0(r.seed));
}

static void test_s1(void)
{
    sim_result_t r;
    run_one("tests/sim/S1.scn", &r);
}

static void test_s2(void)
{
    sim_result_t r;
    run_one("tests/sim/S2.scn", &r);
    CHECK(r.demotions > 0);
}

static void test_s3(void)
{
    sim_result_t r;
    run_one("tests/sim/S3.scn", &r);
    /* the design's expectation for 8 hog threads is 8 * C / W */
    printf("    S3 sporadic share = %.1f%% of a CPU (8*C/W = 160%%), misses %lld/%lld\n",
           (double)r.share_ppm / 1e4, (long long)r.misses, (long long)r.releases);
}

static void test_s4(void)
{
    sim_result_t r;
    run_one("tests/sim/S4.scn", &r);
    CHECK(r.escapes > 0);
    printf("    max escape = %.3f ms\n", NS_MS(r.max_escape_ns));
}

static void test_s5(void)
{
    sim_result_t r;
    run_one("tests/sim/S5.scn", &r);
    CHECK_I64(r.children, 10);
    printf("    max child join = %.3f ms\n", NS_MS(r.max_child_join_ns));
}

static void test_s6(void)
{
    sim_result_t r;
    run_one("tests/sim/S6.scn", &r);
}

static void test_s7(void)
{
    sim_result_t r;
    run_one("tests/sim/S7.scn", &r);
    CHECK(r.poll);
}

static void test_s8(void)
{
    sim_result_t r;
    run_one("tests/sim/S8.scn", &r);
    CHECK(r.restarted);
    printf("    longest at bg after the restart = %.3f ms\n", NS_MS(r.max_bg_after_restart_ns));
}

static void test_s9(void)
{
    sim_result_t r[3];
    sim_run_opts_t o;
    sim_run_opts_init(&o);
    memset(r, 0, sizeof r);
    run_file("tests/sim/S9.scn", &o, r, 3);
    for (int i = 0; i < 3; i++)
        printf("    %-8s budgetd CPU %.3f ms over %.0f s (%.3f%%), B = %.3f ms\n", r[i].name,
               NS_MS(r[i].bd_cpu_ns), (double)r[i].run_ns / 1e9,
               (double)r[i].bd_cpu_ns * 100.0 / (double)(r[i].run_ns ? r[i].run_ns : 1),
               NS_MS(r[i].bound_ns));
}

static void test_s11(void)
{
    sim_result_t r[3];
    sim_run_opts_t o;
    sim_run_opts_init(&o);
    memset(r, 0, sizeof r);
    run_file("tests/sim/S11.scn", &o, r, 3);
    CHECK(r[1].inherit_seen);
}

/* S11c with the inherited priority fixed at receive time: reported only, the
 * design does not claim which way it goes. */
static void test_s11c_no_follow(void)
{
    sim_scn_t scn;
    sim_cfg_t cfg;
    sim_result_t r;
    char err[200] = "";
    CHECK_I64(sim_scn_load("tests/sim/S11.scn", &scn, err, sizeof err), 0);
    CHECK_I64(sim_scn_config(&scn, 2, &cfg, err, sizeof err), 0);
    sim_run_opts_t o;
    sim_run_opts_init(&o);
    o.inherit_follow = 0;
    CHECK_I64(sim_run(&cfg, &o, &r), 0);
    printf("    S11c inherit_follow=0: misses %lld/%lld max_delay %.3f ms rule %.3f ms pass %d%s%s\n",
           (long long)r.misses, (long long)r.releases, NS_MS(r.max_delay_ns), NS_MS(r.rule_ns),
           r.pass, r.why[0] ? " why=" : "", r.why);
    sim_cfg_free(&cfg);
    sim_scn_free(&scn);
}

static void test_deterministic(void)
{
    sim_scn_t scn;
    sim_cfg_t cfg;
    sim_result_t a, b;
    char err[200] = "";
    CHECK_I64(sim_scn_load("tests/sim/S2.scn", &scn, err, sizeof err), 0);
    CHECK_I64(sim_scn_config(&scn, 0, &cfg, err, sizeof err), 0);
    sim_run_opts_t o;
    sim_run_opts_init(&o);
    o.run_ns = SIM_S(2);
    o.seed = 42;
    CHECK_I64(sim_run(&cfg, &o, &a), 0);
    CHECK_I64(sim_run(&cfg, &o, &b), 0);
    CHECK_I64(a.max_delay_ns, b.max_delay_ns);
    CHECK_I64(a.demotions, b.demotions);
    CHECK_I64(a.bd_cpu_ns, b.bd_cpu_ns);
    CHECK_I64(a.seed, 42);
    sim_cfg_free(&cfg);
    sim_scn_free(&scn);
}

const tt_case_t scenarios_cases[] = {
    { "scenarios/parse_values", test_parse_values },
    { "scenarios/parse_errors_name_the_line", test_parse_errors_name_the_line },
    { "scenarios/parse_arms", test_parse_arms },
    { "scenarios/json_key_order", test_json_key_order },
    { "scenarios/S0", test_s0 },
    { "scenarios/S1", test_s1 },
    { "scenarios/S2", test_s2 },
    { "scenarios/S3", test_s3 },
    { "scenarios/S4", test_s4 },
    { "scenarios/S5", test_s5 },
    { "scenarios/S6", test_s6 },
    { "scenarios/S7", test_s7 },
    { "scenarios/S8", test_s8 },
    { "scenarios/S9", test_s9 },
    { "scenarios/S11", test_s11 },
    { "scenarios/S11c_no_follow", test_s11c_no_follow },
    { "scenarios/deterministic", test_deterministic },
    { NULL, NULL },
};
