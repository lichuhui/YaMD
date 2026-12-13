/* TC-MD-011 smoke entry: random Markdown documents are parsed and the
 * source-range invariant I2 is checked after every parse. The full acceptance
 * run is one hundred million inputs in the nightly job; this program takes
 * --iterations so the same binary serves both.
 *
 *   yamd_md_fuzz [--iterations N] [--seed S] [--max-len N] [--quiet]
 *   yamd_md_fuzz --input <file.md>
 */
#include "core/md.h"
#include "support/clock.h"

#include <stdint.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t md_next_random(uint64_t *state) {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

static const char *const k_fragments[] = {
    "# heading\n", "## 二级标题\n", "plain text ", "- item\n", "1. ordered\n",
    "> quote\n", "```\ncode\n```\n", "    indented\n", "| a | b |\n| --- | --- |\n",
    "| c | d |\n", "- [ ] task\n", "- [x] done\n", "~~strike~~\n", "**strong**",
    "*emph*", "`code`", "[link](url)", "[ref][id]", "[id]: /target\n",
    "www.example.com", "https://example.com/a?b=1&c=2", "foo@bar.example",
    "<div>raw</div>\n", "<!-- comment -->\n", "&amp; &#65; &nope;", "\\*escaped\\*",
    "中文，标点。", "👍🏽", "\t", "\n\n", "   ", "---\n", "Setext\n===\n",
    "![image](x.png)", "<http://a.example>", "***bold emph***", "_under_",
    "---\ntitle: fuzz\ntags: [a]\n---\n", "> [!NOTE]\n> alert\n",
    "> [!WARNING]\n", "==highlight==", "H~2~O", "X^2^", ":smile:", ":rocket:",
    "ref[^n]\n\n[^n]: note\n", "[TOC]\n\n# fuzz heading\n## sub\n",
    "$x^2$", "$$\na+b\n$$", "```mermaid\ngraph TD; A-->B;\n```\n",
    /* Formula numbering: labels and references reach the renderer's scanner,
     * which walks them byte by byte looking for braces, so half-open and
     * unbalanced forms belong here. */
    "$$\nb=c\\label{eq:b}\n$$\n", "$$\nc=d\\label{eq:c}\\ref{eq:b}\n$$\n",
    "$\\ref{eq:a}$", "\\ref{eq:missing}", "\\label{", "$$\\ref{\n$$", "\\ref{}"
};

static int md_check_ranges(const yamd_md_node *node, size_t len) {
    const yamd_md_node *child;
    size_t previous_end = 0;
    int first = 1;
    if (node->start > node->end || node->end > len) return 0;
    for (child = node->first_child; child; child = child->next) {
        if (child->start < node->start || child->end > node->end) return 0;
        if (!first && child->start < previous_end) return 0;
        if (!md_check_ranges(child, len)) return 0;
        previous_end = child->end;
        first = 0;
    }
    return 1;
}

/* Counts non-overlapping occurrences of `needle` in `text`. */
static size_t md_count(const char *text, size_t len, const char *needle) {
    size_t n = strlen(needle);
    size_t i, count = 0;
    if (n == 0 || len < n) return 0;
    for (i = 0; i + n <= len; i++) {
        if (memcmp(text + i, needle, n) == 0) {
            count++;
            i += n - 1;
        }
    }
    return count;
}

/* Renders the document twice and checks what formula numbering promises
 * (FR-MATH-004). The numbering tables are file statics that are reset at the
 * start and cleared at the end of a render, so two renders of the same document
 * have to agree - if the reset ever goes missing, the second render continues
 * where the first stopped and only a repeated render shows it.
 *
 * The other two checks are the ones a cursor walk can get wrong: every numbered
 * block must carry both an id and a visible number, and the numbers must run
 * 1..N in document order with no gap and no repeat. */
/* How many numbered blocks the run actually rendered. A check that never sees a
 * number is green for the wrong reason. */
static size_t g_numbered_blocks;

static int md_check_numbering(const yamd_md_document *doc, const char *text, size_t len,
                              int quiet) {
    yamd_md_buf first;
    yamd_md_buf second;
    size_t ids, numbers, i, expected = 1;
    int ok = 1;
    yamd_md_buf_init(&first);
    yamd_md_render_html(doc, &first);
    yamd_md_buf_init(&second);
    yamd_md_render_html(doc, &second);
    /* An empty render is a valid result (an unterminated front matter block
     * swallows the document and draws nothing), so NULL means empty here rather
     * than failure. */
    if (first.len != second.len) ok = 0;
    if (ok && first.len > 0) {
        if (!first.data || !second.data || memcmp(first.data, second.data, first.len) != 0) ok = 0;
    }
    if (ok && first.len > 0) {
        static const char eqno[] = "class=\"eqno\">(";
        const size_t eqno_len = sizeof eqno - 1;
        ids = md_count(first.data, first.len, "id=\"eq:");
        numbers = md_count(first.data, first.len, eqno);
        g_numbered_blocks += ids;
        if (ids != numbers) ok = 0;
        for (i = 0; ok && i + eqno_len <= first.len; i++) {
            size_t j;
            unsigned int value = 0;
            if (memcmp(first.data + i, eqno, eqno_len) != 0) continue;
            j = i + eqno_len;
            while (j < first.len && first.data[j] >= '0' && first.data[j] <= '9') {
                value = value * 10u + (unsigned int)(first.data[j] - '0');
                j++;
            }
            if (value != expected) ok = 0;
            expected++;
        }
    }
    if (!ok && !quiet) {
        FILE *dump = fopen("md_fuzz_numbering.bin", "wb");
        if (dump) {
            fwrite(text, 1, len, dump);
            fclose(dump);
        }
        fprintf(stderr, "md_fuzz: numbering: bad render for %u bytes\n", (unsigned)len);
        fwrite(text, 1, len, stderr);
    }
    yamd_md_buf_free(&first);
    yamd_md_buf_free(&second);
    return ok;
}

int main(int argc, char **argv) {
    size_t iterations = 100000;
    size_t max_len = 2048;
    const char *input = NULL;
    uint64_t seed = 20261211ull;
    uint64_t state;
    yamd_md_options options;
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
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < (size_t)argc) {
            input = argv[++i];
        } else {
            fprintf(stderr, "usage: yamd_md_fuzz [--iterations N] [--seed S] "
                            "[--max-len N] [--quiet]\n");
            return 2;
        }
    }
    if (max_len < 32 || max_len > (1u << 20)) {
        fprintf(stderr, "md_fuzz: max-len must be between 32 and 1048576\n");
        return 2;
    }
    yamd_md_options_typora(&options);
    /* Numbering is fixed at parse time because the document keeps its options;
     * --input renders with every formula numbered. */
    options.math_numbering = YAMD_MD_MATH_NUMBER_ALL;
    if (input) {
        FILE *file = fopen(input, "rb");
        long size;
        char *buffer;
        yamd_md_document *doc;
        double t0, t1;
        if (!file) {
            fprintf(stderr, "md_fuzz: cannot open %s\n", input);
            return 2;
        }
        fseek(file, 0, SEEK_END);
        size = ftell(file);
        fseek(file, 0, SEEK_SET);
        if (size < 0) {
            fclose(file);
            return 2;
        }
        buffer = (char *)malloc((size_t)size + 1);
        if (!buffer) {
            fclose(file);
            return 2;
        }
        if (fread(buffer, 1, (size_t)size, file) != (size_t)size) {
            fclose(file);
            free(buffer);
            return 2;
        }
        fclose(file);
        buffer[size] = '\0';
        t0 = yamd_clock_system();
        doc = yamd_md_parse(buffer, (size_t)size, &options);
        t1 = yamd_clock_system();
        if (!doc) {
            fprintf(stderr, "md_fuzz: %s: parse returned NULL\n", input);
            free(buffer);
            return 1;
        }
        if (!md_check_ranges(yamd_md_root_const(doc), (size_t)size)) {
            fprintf(stderr, "md_fuzz: %s: invariant I2 failed\n", input);
            yamd_md_free(doc);
            free(buffer);
            return 1;
        }
        if (!md_check_numbering(doc, buffer, (size_t)size, 0)) {
            yamd_md_free(doc);
            free(buffer);
            return 1;
        }
        printf("{\"file\":\"%s\",\"bytes\":%ld,\"parse_ms\":%.3f,\"truncated\":%d}\n",
               input, size, (t1 - t0) * 1000.0, yamd_md_truncated(doc));
        yamd_md_free(doc);
        free(buffer);
        return 0;
    }
    text = (char *)malloc(max_len + 1);
    if (!text) {
        fprintf(stderr, "md_fuzz: out of memory\n");
        return 2;
    }
    state = seed ? seed : 0x9E3779B97F4A7C15ull;

    for (i = 0; i < iterations; i++) {
        size_t len = 0;
        size_t pieces = 1 + (size_t)(md_next_random(&state) % 24u);
        options.strict = (i & 1u) ? 1 : 0;
        /* Rotate the numbering mode so one run covers all three. Under
         * strict the parser turns math off, so those inputs exercise the
         * no-formula path instead. */
        options.math_numbering = (int)(i % 3u);
        size_t p;
        yamd_md_document *doc;
        for (p = 0; p < pieces && len < max_len; p++) {
            if ((md_next_random(&state) & 3u) == 0) {
                size_t n = 1 + (size_t)(md_next_random(&state) % 8u);
                size_t k;
                for (k = 0; k < n && len < max_len; k++) {
                    static const char alphabet[] =
                        "abcXYZ019 \t\n#*_-`~[]()<>!&;:|\\\"'./";
                    text[len++] = alphabet[md_next_random(&state) % (sizeof alphabet - 1)];
                }
            } else {
                const char *fragment =
                    k_fragments[md_next_random(&state) %
                                (sizeof k_fragments / sizeof k_fragments[0])];
                size_t n = strlen(fragment);
                if (len + n > max_len) n = max_len - len;
                memcpy(text + len, fragment, n);
                len += n;
            }
        }
        text[len] = '\0';
        {
            double t0 = yamd_clock_system();
            clock_t cpu0 = clock();
            clock_t cpu1;
            double ms;
            double cpu_ms;
            doc = yamd_md_parse(text, len, &options);
            ms = (yamd_clock_system() - t0) * 1000.0;
            cpu1 = clock();
            cpu_ms = (double)(cpu1 - cpu0) * 1000.0 / (double)CLOCKS_PER_SEC;
            /* A loaded machine can preempt even a tiny parse. Reparse once so a
             * scheduler outlier does not masquerade as a parser timeout. */
            if (doc && cpu_ms > 50.0) {
                yamd_md_free(doc);
                t0 = yamd_clock_system();
                cpu0 = clock();
                doc = yamd_md_parse(text, len, &options);
                ms = (yamd_clock_system() - t0) * 1000.0;
                cpu1 = clock();
                cpu_ms = (double)(cpu1 - cpu0) * 1000.0 / (double)CLOCKS_PER_SEC;
            }
            if (cpu_ms > 50.0) {
                FILE *dump = fopen("md_fuzz_timeout.bin", "wb");
                if (dump) {
                    fwrite(text, 1, len, dump);
                    fclose(dump);
                }
                fprintf(stderr,
                        "md_fuzz: seed %llu iteration %lu: parse took %.3f ms CPU (%.3f ms wall)\n",
                        (unsigned long long)seed, (unsigned long)i, cpu_ms, ms);
                yamd_md_free(doc);
                free(text);
                return 1;
            }
        }
        if (!doc) {
            fprintf(stderr, "md_fuzz: seed %llu iteration %lu: parse returned NULL\n",
                    (unsigned long long)seed, (unsigned long)i);
            free(text);
            return 1;
        }
        if (!md_check_ranges(yamd_md_root_const(doc), len)) {
            fprintf(stderr, "md_fuzz: seed %llu iteration %lu: invariant I2 failed\n",
                    (unsigned long long)seed, (unsigned long)i);
            fwrite(text, 1, len, stderr);
            {
                yamd_md_buf dump;
                yamd_md_buf_init(&dump);
                yamd_md_dump(doc, &dump);
                fprintf(stderr, "%s", dump.data ? dump.data : "");
                yamd_md_buf_free(&dump);
            }
            yamd_md_free(doc);
            free(text);
            return 1;
        }
        if (!md_check_numbering(doc, text, len, quiet)) {
            yamd_md_free(doc);
            free(text);
            return 1;
        }
        yamd_md_free(doc);
    }
    free(text);
    if (!quiet) {
        printf("md_fuzz: %lu iterations, seed %llu, numbered_blocks %lu, no failure\n",
               (unsigned long)iterations, (unsigned long long)seed,
               (unsigned long)g_numbered_blocks);
    }
    return 0;
}
