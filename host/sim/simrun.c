/*
 * simrun - runs one scenario file, or one hog program under a built-in
 * setup, on the simulated node and prints one JSON line per run (per arm
 * for a scenario with arms).
 *
 *   simrun --scenario FILE [--seed N] [--csv OUT] [--events OUT]
 *   simrun --hog FILE [--setup auto|s2|s11c] [--seconds N] [--seed N]
 *          [--csv OUT] [--events OUT]
 *
 * Exit 0 when every run completed (the verdict is in "pass" / "breach"),
 * 2 on usage, parse or configuration errors.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"

static int usage(void)
{
    fprintf(stderr,
            "usage: simrun --scenario FILE [--seed N] [--csv OUT] [--events OUT]\n"
            "       simrun --hog FILE [--setup auto|s2|s11c] [--seconds N] [--seed N]\n"
            "              [--csv OUT] [--events OUT]\n");
    return 2;
}

static int num(const char *v, int64_t lo, int64_t hi, int64_t *out)
{
    char *end;
    long long x = strtoll(v, &end, 10);
    if (end == v || *end || x < lo || x > hi)
        return -1;
    *out = x;
    return 0;
}

static int run_one(const sim_cfg_t *cfg, const sim_run_opts_t *o)
{
    sim_result_t res;
    if (sim_run(cfg, o, &res) != 0) {
        fprintf(stderr, "simrun: %s: %s\n", cfg->name, res.why);
        return 2;
    }
    char line[1024];
    sim_result_json(&res, line, sizeof line);
    printf("%s\n", line);
    if (!res.pass && res.why[0])
        fprintf(stderr, "simrun: %s: %s\n", res.name, res.why);
    return 0;
}

int main(int argc, char **argv)
{
    const char *scenario = NULL, *hog = NULL, *setup = "auto", *csv = NULL, *events = NULL;
    int64_t seed = -1, seconds = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 >= argc)
            return usage();
        const char *v = argv[++i];
        if (!strcmp(a, "--scenario")) scenario = v;
        else if (!strcmp(a, "--hog")) hog = v;
        else if (!strcmp(a, "--setup")) setup = v;
        else if (!strcmp(a, "--csv")) csv = v;
        else if (!strcmp(a, "--events")) events = v;
        else if (!strcmp(a, "--seed")) {
            if (num(v, 0, 0xffffffffLL, &seed))
                return usage();
        } else if (!strcmp(a, "--seconds")) {
            if (num(v, 1, 3600, &seconds))
                return usage();
        } else
            return usage();
    }
    if ((scenario != NULL) == (hog != NULL) || (scenario && seconds >= 0))
        return usage();
    if (strcmp(setup, "auto") && strcmp(setup, "s2") && strcmp(setup, "s11c"))
        return usage();

    sim_run_opts_t o;
    sim_run_opts_init(&o);
    o.seed = seed;
    o.run_ns = seconds > 0 ? SIM_S(seconds) : -1;
    int rc = 0;
    if (csv && !(o.csv = fopen(csv, "w"))) {
        fprintf(stderr, "simrun: cannot write %s\n", csv);
        return 2;
    }
    if (events && !(o.events = fopen(events, "w"))) {
        fprintf(stderr, "simrun: cannot write %s\n", events);
        rc = 2;
        goto out;
    }

    char err[256];
    sim_cfg_t cfg;
    if (hog) {
        char *text = sim_read_file(hog, HOG_MAX_TEXT);
        if (!text) {
            fprintf(stderr, "simrun: cannot read %s\n", hog);
            rc = 2;
            goto out;
        }
        int e = sim_setup_config(setup, text, hog, &cfg, err, sizeof err);
        free(text);
        if (e) {
            fprintf(stderr, "simrun: %s\n", err);
            rc = 2;
            goto out;
        }
        rc = run_one(&cfg, &o);
        sim_cfg_free(&cfg);
    } else {
        sim_scn_t scn;
        if (sim_scn_load(scenario, &scn, err, sizeof err)) {
            fprintf(stderr, "simrun: %s\n", err);
            rc = 2;
            goto out;
        }
        for (int arm = 0; arm < sim_scn_narms(&scn) && rc == 0; arm++) {
            if (sim_scn_config(&scn, arm, &cfg, err, sizeof err)) {
                fprintf(stderr, "simrun: %s\n", err);
                rc = 2;
                break;
            }
            rc = run_one(&cfg, &o);
            sim_cfg_free(&cfg);
        }
        sim_scn_free(&scn);
    }
out:
    if (o.csv)
        fclose(o.csv);
    if (o.events)
        fclose(o.events);
    return rc;
}
