/*
 * attacks.c - runs the attack corpus (tests/attacks/NNN-*.hog), each
 * program under a built-in setup, in name order so a run is repeatable.
 */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"

#define MAX_ATTACKS 256

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int is_hog(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && name[0] != '.' && strcmp(name + n - 4, ".hog") == 0;
}

int sim_attacks_run(const char *dir, const char *setup, int64_t run_ns, uint32_t seed,
                    sim_attack_fn cb, void *arg, int *nbreach)
{
    DIR *d = opendir(dir);
    if (!d)
        return -1;
    char *names[MAX_ATTACKS];
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < MAX_ATTACKS)
        if (is_hog(e->d_name) && (names[n] = strdup(e->d_name)))
            n++;
    closedir(d);
    qsort(names, (size_t)n, sizeof names[0], by_name);
    if (nbreach)
        *nbreach = 0;
    for (int i = 0; i < n; i++) {
        char path[512];
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        sim_result_t res;
        sim_cfg_t cfg;
        char err[200];
        char *text = sim_read_file(path, HOG_MAX_TEXT);
        if (!text) {
            memset(&res, 0, sizeof res);
            snprintf(res.why, sizeof res.why, "%.140s: cannot read", path);
        } else if (sim_setup_config(setup, text, path, &cfg, err, sizeof err) != 0) {
            memset(&res, 0, sizeof res);
            snprintf(res.why, sizeof res.why, "%.159s", err);
        } else {
            sim_run_opts_t o;
            sim_run_opts_init(&o);
            o.seed = seed;
            o.run_ns = run_ns;
            sim_run(&cfg, &o, &res);
            sim_cfg_free(&cfg);
        }
        free(text);
        if (nbreach && (res.breach || !res.pass))
            (*nbreach)++;
        if (cb)
            cb(path, &res, arg);
        free(names[i]);
    }
    return n;
}
