/* The dataset generator (docs/06 §6.3.2, TC-INFRA-006; datasets from
 * docs/05 §5.2.2). Same seed, same bytes: the generator never reads the clock
 * and never uses the C library's rand(), whose sequence is not the same across
 * platforms.
 *
 *   yamd_dataset --kind D-S --seed 1 --out d-s.md
 *   yamd_dataset --all --seed 1 --dir data/
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* xorshift64*: small, fast, and identical on every platform. */
typedef struct rng {
    uint64_t s;
} rng;

static void rng_seed(rng *r, uint64_t seed) { r->s = seed ? seed : 0x9E3779B97F4A7C15ull; }

static uint64_t rng_next(rng *r) {
    uint64_t x = r->s;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    r->s = x;
    return x * 0x2545F4914F6CDD1Dull;
}

static int rng_range(rng *r, int n) { return (int)(rng_next(r) % (uint64_t)n); }

static const char *k_words[] = {
    "editor", "document", "buffer", "paragraph", "heading", "selection", "cursor",
    "render", "layout", "glyph", "scroll", "anchor", "markdown", "syntax", "tree",
    "transaction", "undo", "snapshot", "storage", "window", "theme", "font",
    "\xe6\x96\x87\xe6\xa1\xa3", "\xe6\xae\xb5\xe8\x90\xbd", "\xe5\x85\x89\xe6\xa0\x87",
    "\xe6\xa0\x87\xe9\xa2\x98", "\xe6\x8e\x92\xe7\x89\x88", "\xe5\xad\x97\xe4\xbd\x93"
};
static const int k_word_count = (int)(sizeof k_words / sizeof k_words[0]);

static void put_sentence(FILE *f, rng *r, int words) {
    int i;
    for (i = 0; i < words; i++) {
        fputs(k_words[rng_range(r, k_word_count)], f);
        fputc(i + 1 == words ? '.' : ' ', f);
    }
    fputc('\n', f);
}

static void put_paragraph(FILE *f, rng *r) {
    int sentences = 1 + rng_range(r, 4);
    int i;
    for (i = 0; i < sentences; i++) {
        put_sentence(f, r, 4 + rng_range(r, 12));
        if (i + 1 < sentences) fputc('\n', f);
    }
    fputc('\n', f);
}

static void put_table(FILE *f, rng *r) {
    int rows = 2 + rng_range(r, 4), cols = 2 + rng_range(r, 3), i, j;
    fputc('|', f);
    for (j = 0; j < cols; j++) fputs(" col |", f);
    fputc('\n', f);
    fputc('|', f);
    for (j = 0; j < cols; j++) fputs(" --- |", f);
    fputc('\n', f);
    for (i = 0; i < rows; i++) {
        fputc('|', f);
        for (j = 0; j < cols; j++) {
            fputc(' ', f);
            fputs(k_words[rng_range(r, k_word_count)], f);
            fputs(" |", f);
        }
        fputc('\n', f);
    }
    fputc('\n', f);
}

static void put_code(FILE *f, rng *r) {
    int lines = 3 + rng_range(r, 10), i;
    fputs("```c\n", f);
    for (i = 0; i < lines; i++)
        fprintf(f, "    int value_%d = %d; /* %s */\n", i, rng_range(r, 1000), k_words[rng_range(r, 6)]);
    fputs("```\n\n", f);
}

static void put_math(FILE *f, rng *r) {
    fprintf(f, "$$\n\\sum_{i=%d}^{%d} x_i^2 = \\frac{a}{b}\n$$\n\n", rng_range(r, 9), 9 + rng_range(r, 90));
}

static void put_image(FILE *f, rng *r) {
    fprintf(f, "![%s](images/figure-%d.png)\n\n", k_words[rng_range(r, 6)], rng_range(r, 100));
}

static void put_list(FILE *f, rng *r) {
    int items = 2 + rng_range(r, 5), i;
    for (i = 0; i < items; i++) {
        fputs("- ", f);
        put_sentence(f, r, 3 + rng_range(r, 6));
    }
    fputc('\n', f);
}

/* A document of roughly `target_bytes`, with the mix of docs/05 §5.2.2: about
 * 10% tables, 10% code, 5% maths, a few images, the rest prose and lists. */
static void put_document(FILE *f, rng *r, long target_bytes) {
    long written = 0;
    int section = 1;
    while (written < target_bytes) {
        long before = ftell(f);
        int pick = rng_range(r, 100);
        if (pick < 10) put_table(f, r);
        else if (pick < 20) put_code(f, r);
        else if (pick < 25) put_math(f, r);
        else if (pick < 27) put_image(f, r);
        else if (pick < 40) put_list(f, r);
        else if (pick < 55) {
            fprintf(f, "## %s %d\n\n", k_words[rng_range(r, k_word_count)], section++);
            put_paragraph(f, r);
        } else {
            put_paragraph(f, r);
        }
        written += ftell(f) - before;
    }
}

/* D-P: the pathological inputs docs/05 §5.2.2 lists, one file per shape. */
static void put_pathological(FILE *f, rng *r, const char *shape) {
    if (strcmp(shape, "long-line") == 0) {
        long i;
        /* docs/05 §5.2.2 asks for a single 10 MB line. */
        for (i = 0; i < 1650000; i++) fputs(k_words[rng_range(r, k_word_count)], f);
        fputc('\n', f);
    } else if (strcmp(shape, "deep-list") == 0) {
        int i;
        for (i = 0; i < 100000; i++) {
            int depth = i % 200;
            int d;
            for (d = 0; d < depth; d++) fputs("  ", f);
            fputs("- item\n", f);
        }
    } else if (strcmp(shape, "wide-table") == 0) {
        int j;
        fputc('|', f);
        for (j = 0; j < 10000; j++) fputs(" c |", f);
        fputc('\n', f);
        fputc('|', f);
        for (j = 0; j < 10000; j++) fputs(" --- |", f);
        fputc('\n', f);
        fputc('|', f);
        for (j = 0; j < 10000; j++) fputs(" x |", f);
        fputc('\n', f);
    } else if (strcmp(shape, "unclosed-fence") == 0) {
        fputs("```c\n", f);
        put_document(f, r, 10000);
    } else if (strcmp(shape, "nested-emphasis") == 0) {
        int i;
        for (i = 0; i < 5000; i++) fputs("**", f);
        fputs("word", f);
    } else if (strcmp(shape, "unclosed-brackets") == 0) {
        int i;
        for (i = 0; i < 100000; i++) fputc('[', f);
    }
}

static int gen(const char *kind, uint64_t seed, const char *out_path) {
    FILE *f = fopen(out_path, "wb");
    rng r;
    rng_seed(&r, seed);
    if (!f) {
        fprintf(stderr, "yamd_dataset: cannot write %s\n", out_path);
        return 1;
    }
    if (strcmp(kind, "D-S") == 0) {
        put_document(f, &r, 10 * 1024L);
    } else if (strcmp(kind, "D-M") == 0) {
        put_document(f, &r, 1024L * 1024L);
    } else if (strcmp(kind, "D-L") == 0) {
        put_document(f, &r, 10 * 1024L * 1024L);
    } else if (strcmp(kind, "D-XL") == 0) {
        put_document(f, &r, 50 * 1024L * 1024L);
    } else if (strncmp(kind, "D-P-", 4) == 0) {
        put_pathological(f, &r, kind + 4);
    } else {
        fclose(f);
        fprintf(stderr, "yamd_dataset: unknown kind %s\n", kind);
        return 2;
    }
    fclose(f);
    return 0;
}

static void usage(void) {
    fputs("usage: yamd_dataset --kind <D-S|D-M|D-L|D-XL|D-P-shape> --seed <n> --out <file>\n"
          "       yamd_dataset --all --seed <n> --dir <dir>   (D-S, D-M and the D-P shapes)\n",
          stderr);
}

int main(int argc, char **argv) {
    const char *kind = NULL, *out = NULL, *dir = NULL;
    uint64_t seed = 1;
    int all = 0, i, rc = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--kind") == 0 && i + 1 < argc) kind = argv[++i];
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out = argv[++i];
        else if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) dir = argv[++i];
        else if (strcmp(argv[i], "--all") == 0) all = 1;
        else { usage(); return 2; }
    }

    if (all) {
        static const char *const kinds[] = {
            "D-S", "D-M", "D-P-long-line", "D-P-deep-list", "D-P-wide-table",
            "D-P-unclosed-fence", "D-P-nested-emphasis", "D-P-unclosed-brackets"
        };
        char path[1024];
        size_t k;
        if (!dir) { usage(); return 2; }
        for (k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
            snprintf(path, sizeof path, "%s/%s.md", dir, kinds[k]);
            if (gen(kinds[k], seed, path)) rc = 1;
        }
        return rc;
    }

    if (!kind || !out) { usage(); return 2; }
    return gen(kind, seed, out);
}
