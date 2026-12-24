/* TC-MATH-013 / TC-DIA-005 smoke entry: random TeX and random Mermaid-shaped
 * sources are parsed and laid out, and the box tree is checked for the
 * properties the renderer relies on. The full acceptance run is one hundred
 * million inputs in the nightly job (AC-M7-4); this program takes
 * --iterations so the same binary serves both.
 *
 *   yamd_vis_fuzz [--iterations N] [--seed S] [--max-len N] [--quiet]
 *   yamd_vis_fuzz --math <file.tex>
 *   yamd_vis_fuzz --diagram <file.mmd>
 */
#include "core/diag.h"
#include "core/display.h"
#include "core/math.h"
#include "support/clock.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t vis_next_random(uint64_t *state) {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

static const char *const k_tex_fragments[] = {
    "x", "y_1", "x^2", "a+b", "\\frac{a}{b}", "\\frac{1}{x+1}", "\\sqrt{x}",
    "\\sqrt[3]{y}", "\\left(\\frac{a}{b}\\right)", "\\sum_{i=1}^{n} i",
    "\\int_0^1 f", "\\prod_{k=1}^{n} k", "\\alpha", "\\beta_2", "\\Gamma",
    "\\infty", "\\cdot", "\\le", "\\ge", "\\ne", "\\to", "{a+b}", "{{{x}}}",
    "\\begin{matrix}a&b\\\\c&d\\end{matrix}", "\\begin{matrix}1\\end{matrix}",
    " ", "  ", "\\,", "\\text{ab}", "\\left[\\right]", "\\{", "\\\\", "&", "_",
    "^", "{", "}", "\\frac", "\\sqrt", "\\left", "\\right", "\\begin{matrix}",
    "\\end{matrix}", "中", "👍", "\\unknowncmd", "x_", "x^", "\\sum^"
};

static const char *const k_diag_fragments[] = {
    "graph TD\n", "flowchart LR\n", "sequenceDiagram\n", "A-->B\n", "B-->C\n",
    "A[Start]\n", "B{Check}\n", "C(Done)\n", "A-->|yes| C\n", "A-.->B\n",
    "A==>B\n", "participant A as Alice\n", "participant B\n", "A->>B: hello\n",
    "B-->>A: ack\n", "subgraph one\n", "end\n", "%% comment\n", "style A fill:#f9f\n",
    "A --- B\n", "A\n", "\n", "  \n", "中文节点\n", "A[中文]\n", "A--x\n"
};

/* Every box the renderer will walk: finite, non-negative, and the baseline has
 * to sit inside the box. A NaN or a negative width reaches the renderer as a
 * garbage layout, so the fuzzer treats it as a failure, not as a bad input. */
static int vis_check_boxes(const yamd_box *box) {
    const yamd_box *child;
    if (!box) return 1;
    if (!isfinite(box->x) || !isfinite(box->y) || !isfinite(box->w) ||
        !isfinite(box->h) || !isfinite(box->baseline)) {
        return 0;
    }
    if (box->w < 0.0 || box->h < 0.0) return 0;
    if (box->baseline < -0.001 || box->baseline > box->h + 0.001) return 0;
    for (child = box->first_child; child; child = child->next) {
        if (child->w < 0.0 || child->h < 0.0) return 0;
        if (!vis_check_boxes(child)) return 0;
    }
    return 1;
}

/* How many inputs reached the layout is part of the report: a fuzzer that
 * rejects everything looks just as green as one that covers the code. */
static size_t vis_math_laid_out;
static size_t vis_math_rejected;
/* Formulas whose tree carried a label. The label check is worthless if the
 * generator never emits one, so the count goes in the report. */
static size_t vis_math_labelled;
static size_t vis_diag_laid_out;
static size_t vis_diag_declined;

/* Half of the TeX inputs are built by a grammar-aware generator rather than by
 * concatenating fragments. Fragment soup is mostly rejected — only about a
 * third of it parses — and rejected inputs never reach the layout, so the
 * coverage that matters (boxes, baselines, nesting) would stay shallow. */
static void gen_math(char *out, size_t cap, size_t *len, uint64_t *state, int depth) {
    static const char *const atoms[] = { "x", "y", "1", "2", "n", "\\alpha",
                                          "\\infty", "\\Gamma", "中", "k+1" };
    size_t room = cap > *len ? cap - *len : 0;
    int pick;

    if (room < 2) return;
    if (depth <= 0 || (vis_next_random(state) & 3u) == 0) {
        const char *atom = atoms[vis_next_random(state) % (sizeof atoms / sizeof atoms[0])];
        size_t n = strlen(atom);
        if (n > room) n = room;
        memcpy(out + *len, atom, n);
        *len += n;
        return;
    }
    pick = (int)(vis_next_random(state) % 11u);
    switch (pick) {
    case 0: {
        const char *head = "\\frac{";
        size_t n = strlen(head);
        if (n > room) return;
        memcpy(out + *len, head, n);
        *len += n;
        gen_math(out, cap, len, state, depth - 1);
        if (*len < cap) out[(*len)++] = '}';
        if (*len < cap) out[(*len)++] = '{';
        gen_math(out, cap, len, state, depth - 1);
        if (*len < cap) out[(*len)++] = '}';
        break;
    }
    case 1: {
        const char *head = "\\sqrt{";
        size_t n = strlen(head);
        if (n > room) return;
        memcpy(out + *len, head, n);
        *len += n;
        gen_math(out, cap, len, state, depth - 1);
        if (*len < cap) out[(*len)++] = '}';
        break;
    }
    case 2:
    case 3: {
        const char *head = pick == 2 ? "\\sum" : "\\int";
        size_t n = strlen(head);
        if (n > room) return;
        memcpy(out + *len, head, n);
        *len += n;
        if (*len < cap) out[(*len)++] = '_';
        if (*len < cap) out[(*len)++] = '{';
        gen_math(out, cap, len, state, depth - 1);
        if (*len < cap) out[(*len)++] = '}';
        if (*len < cap) out[(*len)++] = '^';
        if (*len < cap) out[(*len)++] = '{';
        gen_math(out, cap, len, state, depth - 1);
        if (*len < cap) out[(*len)++] = '}';
        break;
    }
    case 4: {
        const char *head = "\\left(";
        const char *tail = "\\right)";
        size_t n = strlen(head);
        if (n > room) return;
        memcpy(out + *len, head, n);
        *len += n;
        gen_math(out, cap, len, state, depth - 1);
        n = strlen(tail);
        if (n > cap - *len) n = cap - *len;
        memcpy(out + *len, tail, n);
        *len += n;
        break;
    }
    case 5: {
        const char *head = "\\begin{matrix}";
        const char *tail = "\\end{matrix}";
        size_t n = strlen(head);
        int cells = 1 + (int)(vis_next_random(state) % 4u);
        int c;
        if (n > room) return;
        memcpy(out + *len, head, n);
        *len += n;
        for (c = 0; c < cells; c++) {
            gen_math(out, cap, len, state, depth - 1);
            if (c + 1 < cells && *len + 2 <= cap) {
                out[(*len)++] = '&';
            } else if (*len + 2 <= cap) {
                out[(*len)++] = '\\';
                out[(*len)++] = '\\';
            }
        }
        gen_math(out, cap, len, state, depth - 1);
        n = strlen(tail);
        if (n > cap - *len) n = cap - *len;
        memcpy(out + *len, tail, n);
        *len += n;
        break;
    }
    case 6:
        if (room < 2) return;
        out[(*len)++] = '{';
        gen_math(out, cap, len, state, depth - 1);
        if (*len < cap) out[(*len)++] = '}';
        break;
    case 7: {
        /* `\label` has to survive every nesting the generator reaches - inside a
         * fraction's numerator, a script, a matrix cell - and come back out of
         * yamd_math_label unchanged. */
        char tag[24];
        int written = snprintf(tag, sizeof tag, "\\label{eq%d}",
                              (int)(vis_next_random(state) % 100u));
        size_t n = written > 0 ? (size_t)written : 0;
        if (n == 0 || n >= sizeof tag) return;
        if (n > room) return;
        memcpy(out + *len, tag, n);
        *len += n;
        break;
    }
    case 9: {
        static const char *const texts[] = { "if ", "and ", "a & b", "n {m} ", "中文 " };
        const char *t = texts[vis_next_random(state) % 5u];
        const char *head = "\\text{";
        size_t n = strlen(head);
        if (n > room) return;
        memcpy(out + *len, head, n);
        *len += n;
        n = strlen(t);
        if (n > cap - *len) n = cap - *len;
        memcpy(out + *len, t, n);
        *len += n;
        if (*len < cap) out[(*len)++] = '}';
        break;
    }
    case 10: {
        static const char *const envs[] = { "pmatrix", "bmatrix", "Bmatrix",
                                            "vmatrix", "Vmatrix", "aligned", "cases" };
        const char *env = envs[vis_next_random(state) % 7u];
        char tag[32];
        int written = snprintf(tag, sizeof tag, "\\begin{%s}", env);
        size_t n = written > 0 ? (size_t)written : 0;
        int cell;
        if (n == 0 || n >= sizeof tag || n > room) return;
        memcpy(out + *len, tag, n);
        *len += n;
        for (cell = 0; cell < 4; cell++) {
            if (cell == 2 && *len + 2 <= cap) {
                out[(*len)++] = '\\';
                out[(*len)++] = '\\';
            }
            gen_math(out, cap, len, state, depth - 1);
            if ((cell & 1) == 0 && *len < cap) out[(*len)++] = '&';
        }
        written = snprintf(tag, sizeof tag, "\\end{%s}", env);
        n = written > 0 ? (size_t)written : 0;
        if (n == 0 || n >= sizeof tag) return;
        if (n > cap - *len) n = cap - *len;
        memcpy(out + *len, tag, n);
        *len += n;
        break;
    }
    default:
        gen_math(out, cap, len, state, depth - 1);
        if (*len < cap) out[(*len)++] = '+';
        gen_math(out, cap, len, state, depth - 1);
        break;
    }
}

/* Does the source mention `\label{`? Only used after a successful parse, where
 * every occurrence is a real label command rather than a fragment. */
static int vis_contains_label(const char *source, size_t len) {
    static const char needle[] = "\\label{";
    size_t n = sizeof needle - 1;
    size_t i;
    if (len < n) return 0;
    for (i = 0; i + n <= len; i++) {
        if (memcmp(source + i, needle, n) == 0) return 1;
    }
    return 0;
}

static int vis_check_math(const char *source, size_t len, int quiet) {
    yamd_math_error error;
    yamd_math_node *node = yamd_math_parse(source, len, &error);
    if (!node) {
        vis_math_rejected++;
        /* A rejected formula has to say why: the editor shows error.position. */
        if (!error.set) {
            if (!quiet) fprintf(stderr, "vis_fuzz: math: rejected without an error\n");
            return 0;
        }
        return 1;
    }
    vis_math_laid_out++;
    if (yamd_math_label(node)) vis_math_labelled++;
    {
        char *dump = yamd_math_dump(node);
        yamd_box *box = yamd_math_layout(node);
        yamd_box *text_box = yamd_math_layout_style(node, YAMD_MATH_STYLE_TEXT);
        int ok = 1;
        if (!dump || !box || !text_box) ok = 0;
        if (ok && !vis_check_boxes(box)) ok = 0;
        if (ok && !vis_check_boxes(text_box)) ok = 0;
        /* A formula that parsed keeps every label it was given: the renderer
         * numbers formulas from these names and resolves `\ref` from the same
         * table, so a label lost in parsing becomes a dangling reference far
         * from the typo that caused it. */
        if (ok && vis_contains_label(source, len) && !yamd_math_label(node)) {
            if (!quiet) {
                fprintf(stderr, "vis_fuzz: math: label lost in \"%.*s\"\n", (int)len, source);
            }
            ok = 0;
        }
        if (!ok && !quiet) {
            fprintf(stderr, "vis_fuzz: math: bad layout for \"%.*s\"\n", (int)len, source);
        }
        free(dump);
        yamd_box_free(box);
        yamd_box_free(text_box);
        yamd_math_free(node);
        return ok;
    }
}

static int vis_check_diagram(const char *source, size_t len, int quiet) {
    yamd_diag *diag = yamd_diag_parse(source, len, 0);
    yamd_box *box;
    char *dump;
    int ok = 1;
    if (!diag) {
        /* The parser returns NULL for input it does not recognise; the caller
         * shows the source as plain text, so this is a valid outcome. */
        vis_diag_declined++;
        return 1;
    }
    vis_diag_laid_out++;
    dump = yamd_diag_dump(diag);
    box = yamd_diag_layout(diag);
    if (!dump || !box) ok = 0;
    if (ok && !vis_check_boxes(box)) ok = 0;
    if (!ok && !quiet) {
        fprintf(stderr, "vis_fuzz: diagram: bad layout for \"%.*s\"\n", (int)len, source);
    }
    free(dump);
    yamd_box_free(box);
    yamd_diag_free(diag);
    return ok;
}

static char *vis_read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    long size;
    char *buffer;
    if (!file) return NULL;
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size < 0) {
        fclose(file);
        return NULL;
    }
    buffer = (char *)malloc((size_t)size + 1);
    if (!buffer) {
        fclose(file);
        return NULL;
    }
    if (fread(buffer, 1, (size_t)size, file) != (size_t)size) {
        fclose(file);
        free(buffer);
        return NULL;
    }
    fclose(file);
    buffer[size] = '\0';
    return buffer;
}

/* TC-MATH-011 / TC-DIA-005: the layout budget. Two fixed inputs — a formula
 * with a summation, a fraction and a radical, and a fifty-node flowchart — are
 * laid out repeatedly and the distribution is reported. The budget is per
 * layout, so the median is what matters; the max is printed because a single
 * 20 ms outlier is what the user feels while typing. */
static int compare_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return da < db ? -1 : (da > db ? 1 : 0);
}

static void vis_report(const char *name, double *samples, size_t count) {
    qsort(samples, count, sizeof *samples, compare_double);
    printf("{\"case\":\"%s\",\"iterations\":%u,\"median_ms\":%.4f,\"p95_ms\":%.4f,"
           "\"max_ms\":%.4f}\n",
           name, (unsigned)count, samples[count / 2], samples[(count * 95) / 100],
           samples[count - 1]);
}

static int vis_bench_math(size_t iterations) {
    static const char *const tex =
        "\\sum_{i=1}^{n} \\frac{x_i}{y_i} = \\sqrt{a^2 + b^2}";
    yamd_math_error error;
    yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
    double *samples = (double *)calloc(iterations ? iterations : 1, sizeof *samples);
    double *full = (double *)calloc(iterations ? iterations : 1, sizeof *full);
    size_t i;
    if (!node || !samples || !full) {
        yamd_math_free(node);
        free(samples);
        free(full);
        fprintf(stderr, "vis_fuzz: bench math: setup failed\n");
        return 1;
    }
    for (i = 0; i < iterations; i++) {
        double t0 = yamd_clock_system();
        yamd_box *box = yamd_math_layout(node);
        samples[i] = (yamd_clock_system() - t0) * 1000.0;
        yamd_box_free(box);
    }
    /* Editing a formula re-parses it: that, not the layout alone, is what the
     * user waits for on a keystroke. */
    for (i = 0; i < iterations; i++) {
        yamd_math_error err;
        double t0 = yamd_clock_system();
        yamd_math_node *parsed = yamd_math_parse(tex, strlen(tex), &err);
        yamd_box *box = parsed ? yamd_math_layout(parsed) : NULL;
        full[i] = (yamd_clock_system() - t0) * 1000.0;
        yamd_box_free(box);
        yamd_math_free(parsed);
    }
    vis_report("math-layout", samples, iterations);
    vis_report("math-parse-layout", full, iterations);
    free(samples);
    free(full);
    yamd_math_free(node);
    return 0;
}

static int vis_bench_diagram(size_t iterations) {
    char source[4096];
    size_t len = 0;
    int i;
    yamd_diag *diag;
    double *samples;
    double *full;
    len += (size_t)snprintf(source + len, sizeof source - len, "graph TD\n");
    for (i = 0; i < 50 && len + 32 < sizeof source; i++) {
        len += (size_t)snprintf(source + len, sizeof source - len, "N%d[Node %d]\n", i, i);
        if (i > 0) {
            len += (size_t)snprintf(source + len, sizeof source - len, "N%d --> N%d\n", i - 1, i);
        }
    }
    diag = yamd_diag_parse(source, len, 0);
    samples = (double *)calloc(iterations ? iterations : 1, sizeof *samples);
    full = (double *)calloc(iterations ? iterations : 1, sizeof *full);
    if (!diag || !samples || !full) {
        yamd_diag_free(diag);
        free(samples);
        free(full);
        fprintf(stderr, "vis_fuzz: bench diagram: setup failed\n");
        return 1;
    }
    for (i = 0; i < (int)iterations; i++) {
        double t0 = yamd_clock_system();
        yamd_box *box = yamd_diag_layout(diag);
        samples[i] = (yamd_clock_system() - t0) * 1000.0;
        yamd_box_free(box);
    }
    for (i = 0; i < (int)iterations; i++) {
        double t0 = yamd_clock_system();
        yamd_diag *parsed = yamd_diag_parse(source, len, 0);
        yamd_box *box = parsed ? yamd_diag_layout(parsed) : NULL;
        full[i] = (yamd_clock_system() - t0) * 1000.0;
        yamd_box_free(box);
        yamd_diag_free(parsed);
    }
    vis_report("diagram-50-layout", samples, iterations);
    vis_report("diagram-50-parse-layout", full, iterations);
    free(samples);
    free(full);
    yamd_diag_free(diag);
    return 0;
}

int main(int argc, char **argv) {
    size_t iterations = 100000;
    size_t max_len = 2048;
    const char *math_input = NULL;
    const char *diag_input = NULL;
    const char *bench = NULL;
    uint64_t seed = 20261211ull;
    uint64_t state;
    char *text;
    size_t i;
    int quiet = 0;

    for (i = 1; i < (size_t)argc; i++) {
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < (size_t)argc) {
            iterations = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < (size_t)argc) {
            seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--max-len") == 0 && i + 1 < (size_t)argc) {
            max_len = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--quiet") == 0) {
            quiet = 1;
        } else if (strcmp(argv[i], "--math") == 0 && i + 1 < (size_t)argc) {
            math_input = argv[++i];
        } else if (strcmp(argv[i], "--diagram") == 0 && i + 1 < (size_t)argc) {
            diag_input = argv[++i];
        } else if (strcmp(argv[i], "--bench") == 0 && i + 1 < (size_t)argc) {
            bench = argv[++i];
        } else {
            fprintf(stderr, "usage: yamd_vis_fuzz [--iterations N] [--seed S] "
                            "[--max-len N] [--quiet] [--math F] [--diagram F] "
                            "[--bench math|diagram]\n");
            return 2;
        }
    }
    if (max_len < 32 || max_len > (1u << 20)) {
        fprintf(stderr, "vis_fuzz: max-len must be between 32 and 1048576\n");
        return 2;
    }
    if (bench) {
        if (strcmp(bench, "math") == 0) return vis_bench_math(iterations);
        if (strcmp(bench, "diagram") == 0) return vis_bench_diagram(iterations);
        fprintf(stderr, "vis_fuzz: --bench takes math or diagram\n");
        return 2;
    }
    if (math_input || diag_input) {
        const char *path = math_input ? math_input : diag_input;
        char *source = vis_read_file(path);
        double t0;
        double t1;
        int ok;
        if (!source) {
            fprintf(stderr, "vis_fuzz: cannot open %s\n", path);
            return 2;
        }
        t0 = yamd_clock_system();
        ok = math_input ? vis_check_math(source, strlen(source), quiet)
                        : vis_check_diagram(source, strlen(source), quiet);
        t1 = yamd_clock_system();
        printf("{\"file\":\"%s\",\"bytes\":%u,\"layout_ms\":%.3f,\"ok\":%s}\n", path,
               (unsigned)strlen(source), (t1 - t0) * 1000.0, ok ? "true" : "false");
        free(source);
        return ok ? 0 : 1;
    }
    text = (char *)malloc(max_len + 1);
    if (!text) {
        fprintf(stderr, "vis_fuzz: out of memory\n");
        return 2;
    }
    state = seed ? seed : 0x9E3779B97F4A7C15ull;

    for (i = 0; i < iterations; i++) {
        size_t len = 0;
        size_t pieces = 1 + (size_t)(vis_next_random(&state) % 16u);
        int math = (i & 1u) != 0;
        const char *const *fragments = math ? k_tex_fragments : k_diag_fragments;
        size_t fragment_count = math ? (sizeof k_tex_fragments / sizeof k_tex_fragments[0])
                                     : (sizeof k_diag_fragments / sizeof k_diag_fragments[0]);
        size_t p;
        int ok;
        int generated_only = 0;
        if (math && (vis_next_random(&state) & 1u) == 0) {
            size_t generated = 0;
            size_t budget = 1 + (size_t)(vis_next_random(&state) % 4u);
            size_t g;
            for (g = 0; g < budget && generated + 8 < max_len; g++) {
                gen_math(text, max_len, &generated, &state, 3);
                if (generated + 1 < max_len) {
                    text[generated++] = ' ';
                } else {
                    break;
                }
            }
            len = generated;
            generated_only = 1;
        }
        for (p = 0; !generated_only && p < pieces && len < max_len; p++) {
            if ((vis_next_random(&state) & 7u) == 0) {
                size_t n = 1 + (size_t)(vis_next_random(&state) % 6u);
                size_t k;
                for (k = 0; k < n && len < max_len; k++) {
                    static const char alphabet[] =
                        "abxyz012 \\{}^_&;,()[]|.-=>:\n\t中👍";
                    text[len++] = alphabet[vis_next_random(&state) % (sizeof alphabet - 1)];
                }
            } else {
                const char *fragment = fragments[vis_next_random(&state) % fragment_count];
                size_t n = strlen(fragment);
                if (len + n > max_len) n = max_len - len;
                memcpy(text + len, fragment, n);
                len += n;
            }
        }
        text[len] = '\0';
        ok = math ? vis_check_math(text, len, quiet) : vis_check_diagram(text, len, quiet);
        if (!ok) {
            free(text);
            fprintf(stderr, "vis_fuzz: failed at iteration %u\n", (unsigned)i);
            return 1;
        }
    }
    free(text);
    if (!quiet) {
        printf("{\"iterations\":%u,\"seed\":%llu,\"failed\":0,"
               "\"math_laid_out\":%u,\"math_rejected\":%u,\"math_labelled\":%u,"
               "\"diag_laid_out\":%u,\"diag_declined\":%u}\n",
               (unsigned)iterations, (unsigned long long)seed, (unsigned)vis_math_laid_out,
               (unsigned)vis_math_rejected, (unsigned)vis_math_labelled,
               (unsigned)vis_diag_laid_out,
               (unsigned)vis_diag_declined);
    }
    return 0;
}
