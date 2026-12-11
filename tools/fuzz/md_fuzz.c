/* TC-MD-011 smoke entry: random Markdown documents are parsed and the
 * source-range invariant I2 is checked after every parse. The full acceptance
 * run is one hundred million inputs in the nightly job; this program takes
 * --iterations so the same binary serves both.
 *
 *   yamd_md_fuzz [--iterations N] [--seed S] [--max-len N] [--quiet]
 */
#include "core/md.h"

#include <stdint.h>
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
    "$x^2$", "$$\na+b\n$$", "```mermaid\ngraph TD; A-->B;\n```\n"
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

int main(int argc, char **argv) {
    size_t iterations = 100000;
    size_t max_len = 2048;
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
    text = (char *)malloc(max_len + 1);
    if (!text) {
        fprintf(stderr, "md_fuzz: out of memory\n");
        return 2;
    }
    yamd_md_options_typora(&options);
    state = seed ? seed : 0x9E3779B97F4A7C15ull;

    for (i = 0; i < iterations; i++) {
        size_t len = 0;
        size_t pieces = 1 + (size_t)(md_next_random(&state) % 24u);
        options.strict = (i & 1u) ? 1 : 0;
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
        doc = yamd_md_parse(text, len, &options);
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
        yamd_md_free(doc);
    }
    free(text);
    if (!quiet) {
        printf("md_fuzz: %lu iterations, seed %llu, no failure\n", (unsigned long)iterations,
               (unsigned long long)seed);
    }
    return 0;
}
