#include "gate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

double yamd_gate_baseline(const char *baseline_path, const char *name) {
    FILE *f = fopen(baseline_path, "rb");
    char line[512];
    double value = -1.0;
    if (!f) return -1.0;
    while (fgets(line, (int)sizeof line, f)) {
        char *tab;
        if (line[0] == '#') continue;
        tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = '\0';
        if (strcmp(line, name) == 0) {
            value = atof(tab + 1);
            break;
        }
    }
    fclose(f);
    return value;
}

int yamd_gate_compare(const char *baseline_path, const yamd_bench_result *results, int count,
                      double max_regression_percent, yamd_gate_line *lines, int cap) {
    int i, bad = 0;
    int usable = 1;

    if (baseline_path) {
        FILE *f = fopen(baseline_path, "rb");
        if (!f) usable = 0;
        else fclose(f);
    }

    for (i = 0; i < count; i++) {
        yamd_gate_line line;
        double base = -1.0;
        memset(&line, 0, sizeof line);
        line.name = results[i].name;
        if (!usable) {
            line.verdict = YAMD_GATE_NO_BASELINE;
        } else {
            base = yamd_gate_baseline(baseline_path, results[i].name);
            if (base <= 0) {
                line.verdict = YAMD_GATE_MISSING;
            } else {
                line.baseline_us = base;
                line.change_percent = (results[i].microseconds - base) / base * 100.0;
                line.verdict = line.change_percent > max_regression_percent ? YAMD_GATE_REGRESSED
                                                                            : YAMD_GATE_OK;
            }
        }
        if (line.verdict != YAMD_GATE_OK) bad++;
        if (lines && i < cap) lines[i] = line;
    }
    return bad;
}
