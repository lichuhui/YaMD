/* AC-M2-3's equivalence run: edit a Markdown file, update incrementally, then
 * parse the same text from scratch and compare the two trees (node ids are
 * intentionally ignored; TC-MD-009 covers id stability).
 *
 *   yamd_md_update_equiv <file.md> [--iterations N] [--seed S]
 *
 * A mismatch stops the run and prints the first differing top-level node, so a
 * 1000-edit run over D-L does not produce an unreadable dump.
 */
#include "core/md.h"
#include "core/md_internal.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int same_string(const char *a, const char *b) {
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

static int list_equal(const yamd_md_node *a, const yamd_md_node *b);

static int node_equal(const yamd_md_node *a, const yamd_md_node *b) {
    if (!a || !b) return a == b;
    if (a->type != b->type || a->start != b->start || a->end != b->end ||
        a->content_start != b->content_start || a->content_end != b->content_end ||
        a->literal_len != b->literal_len) {
        return 0;
    }
    if (a->literal_len &&
        (!a->literal || !b->literal || memcmp(a->literal, b->literal, a->literal_len) != 0)) {
        return 0;
    }
    if (!same_string(a->url, b->url) || !same_string(a->title, b->title) ||
        !same_string(a->label, b->label) || !same_string(a->info, b->info)) {
        return 0;
    }
    if (a->label_len != b->label_len || a->info_len != b->info_len ||
        a->level != b->level || a->list_start != b->list_start || a->ordered != b->ordered ||
        a->tight != b->tight || a->columns != b->columns || a->align != b->align ||
        a->header != b->header || a->fenced != b->fenced || a->html_type != b->html_type ||
        a->admonition != b->admonition || a->task != b->task ||
        a->bullet != b->bullet || a->list_delim != b->list_delim ||
        a->fence_char != b->fence_char || a->fence_len != b->fence_len ||
        a->fence_offset != b->fence_offset || a->marker_offset != b->marker_offset ||
        a->fence_close_end != b->fence_close_end ||
        a->padding != b->padding) {
        return 0;
    }
    return list_equal(a->first_child, b->first_child);
}

static int list_equal(const yamd_md_node *a, const yamd_md_node *b) {
    while (a && b) {
        if (!node_equal(a, b)) return 0;
        a = a->next;
        b = b->next;
    }
    return a == b;
}

static uint64_t next_random(uint64_t *state) {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1Dull;
}


static void dump_pair(const yamd_md_node *a, const yamd_md_node *b, int depth) {
    const yamd_md_node *ca;
    const yamd_md_node *cb;
    if (!a || !b || depth > 6) return;
    fprintf(stderr,
            "  depth %d: inc type=%d range=[%lu,%lu) tight=%d bullet=%d delim=%d "
            "marker=%d padding=%d fence=%d/%d task=%d level=%d; full type=%d "
            "range=[%lu,%lu) tight=%d bullet=%d delim=%d marker=%d padding=%d "
            "fence=%d/%d task=%d level=%d\n",
            depth, (int)a->type, (unsigned long)a->start, (unsigned long)a->end,
            a->tight, (int)a->bullet, (int)a->list_delim, a->marker_offset, a->padding,
            a->fence_char, a->fence_len, a->task, a->level,
            (int)b->type, (unsigned long)b->start, (unsigned long)b->end,
            b->tight, (int)b->bullet, (int)b->list_delim, b->marker_offset, b->padding,
            b->fence_char, b->fence_len, b->task, b->level);
    ca = a->first_child;
    cb = b->first_child;
    while (ca && cb && node_equal(ca, cb)) {
        ca = ca->next;
        cb = cb->next;
    }
    if (ca || cb) dump_pair(ca, cb, depth + 1);
}

static int first_diff(const yamd_md_document *actual, const yamd_md_document *expected) {
    const yamd_md_node *a = yamd_md_root_const(actual)->first_child;
    const yamd_md_node *b = yamd_md_root_const(expected)->first_child;
    int index = 0;
    while (a && b) {
        if (!node_equal(a, b)) {
            fprintf(stderr,
                    "first diff at top-level %d: incremental %s[%lu,%lu) lit=%lu vs "
                    "full %s[%lu,%lu) lit=%lu\n",
                    index, yamd_md_type_name(a->type), (unsigned long)a->start,
                    (unsigned long)a->end, (unsigned long)a->literal_len,
                    yamd_md_type_name(b->type), (unsigned long)b->start,
                    (unsigned long)b->end, (unsigned long)b->literal_len);
            fprintf(stderr,
                    "  inc type=%d tight=%d bullet=%d delim=%d marker=%d padding=%d "
                    "ordered=%d start=%d level=%d; full type=%d tight=%d bullet=%d "
                    "delim=%d marker=%d padding=%d ordered=%d start=%d level=%d\n",
                    (int)a->type, a->tight, (int)a->bullet, (int)a->list_delim,
                    a->marker_offset, a->padding, a->ordered, a->list_start, a->level,
                    (int)b->type, b->tight, (int)b->bullet, (int)b->list_delim,
                    b->marker_offset, b->padding, b->ordered, b->list_start, b->level);
            dump_pair(a, b, 0);
            return 0;
        }
        a = a->next;
        b = b->next;
        index++;
    }
    fprintf(stderr, "different top-level child count\n");
    return 0;
}

int main(int argc, char **argv) {
    FILE *file;
    long size;
    char *text;
    yamd_md_options options;
    yamd_md_document *doc;
    size_t iterations = 1000;
    size_t start = 0;
    const char *dialect = "gfm";
    uint64_t seed = 20261211ull;
    uint64_t state;
    size_t i;
    double update_total = 0.0, full_total = 0.0;
    double update_max = 0.0, full_max = 0.0;

    if (argc < 2) {
        fprintf(stderr,
                "usage: yamd_md_update_equiv <file.md> [--iterations N] [--seed S]"
                " [--start N] [--dialect cm|gfm|typora]\n");
        return 2;
    }
    for (i = 2; i < (size_t)argc; i++) {
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < (size_t)argc) {
            iterations = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--start") == 0 && i + 1 < (size_t)argc) {
            start = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < (size_t)argc) {
            seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--dialect") == 0 && i + 1 < (size_t)argc) {
            /* Which option set to parse with: the incremental path depends on
             * it (gfm leaves tables on, typora adds front matter, footnotes,
             * [TOC] and math). */
            dialect = argv[++i];
        } else {
            fprintf(stderr, "unknown argument %s\n", argv[i]);
            return 2;
        }
    }
    file = fopen(argv[1], "rb");
    if (!file) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    text = (char *)malloc((size_t)size + 1);
    if (!text) {
        fclose(file);
        return 2;
    }
    if (fread(text, 1, (size_t)size, file) != (size_t)size) {
        fclose(file);
        free(text);
        return 2;
    }
    fclose(file);
    text[size] = '\0';
    if (strcmp(dialect, "typora") == 0) yamd_md_options_typora(&options);
    else if (strcmp(dialect, "cm") == 0) yamd_md_options_init(&options);
    else yamd_md_options_gfm(&options);
    state = seed ? seed : 0x9E3779B97F4A7C15ull;
    if (start > iterations) {
        fprintf(stderr, "--start exceeds --iterations\n");
        free(text);
        return 2;
    }
    /* Recreate the source after `start` edits, then parse it once. This lets a
     * long run be split without carrying the incremental tree across processes. */
    for (i = 0; i < start; i++) {
        size_t pos = (size_t)(next_random(&state) % (uint64_t)size);
        char replacement = "abcdefghijklmnopqrstuvwxyz .,;\n"[next_random(&state) % 32];
        text[pos] = replacement;
    }
    doc = yamd_md_parse(text, (size_t)size, &options);
    if (!doc) {
        free(text);
        return 3;
    }

    for (i = start; i < iterations; i++) {
        size_t pos;
        char replacement;
        yamd_md_document *full;
        double t0, t1;
        if ((size_t)size == 0) break;
        pos = (size_t)(next_random(&state) % (uint64_t)size);
        replacement = "abcdefghijklmnopqrstuvwxyz .,;\n"[next_random(&state) % 32];
        text[pos] = replacement;
        t0 = yamd_clock_system();
        if (!yamd_md_update(doc, text, (size_t)size, pos, pos + 1)) {
            fprintf(stderr, "update failed at iteration %lu pos %lu\n", (unsigned long)i,
                    (unsigned long)pos);
            yamd_md_free(doc);
            free(text);
            return 4;
        }
        t1 = yamd_clock_system();
        {
            double ms = (t1 - t0) * 1000.0;
            update_total += ms;
            if (ms > update_max) update_max = ms;
        }
        t0 = yamd_clock_system();
        full = yamd_md_parse(text, (size_t)size, &options);
        t1 = yamd_clock_system();
        {
            double ms = (t1 - t0) * 1000.0;
            full_total += ms;
            if (ms > full_max) full_max = ms;
        }
        if (!full) {
            fprintf(stderr, "full parse failed at iteration %lu\n", (unsigned long)i);
            yamd_md_free(doc);
            free(text);
            return 5;
        }
        /* The tree comparison cannot see the parser's own bookkeeping: a stale
         * top-level block table or footnote list makes a *later* update pick the
         * wrong region even though today's trees agree, so compare those too. */
        if (doc->top_count != full->top_count) {
            fprintf(stderr, "state diff at iteration %lu: top_count %u vs %u\n",
                    (unsigned long)i, (unsigned)doc->top_count, (unsigned)full->top_count);
            yamd_md_free(full);
            yamd_md_free(doc);
            free(text);
            return 6;
        }
        {
            size_t k;
            for (k = 0; k < doc->top_count; k++) {
                if (doc->top_blocks[k]->start != full->top_blocks[k]->start ||
                    doc->top_blocks[k]->end != full->top_blocks[k]->end ||
                    doc->top_blocks[k]->type != full->top_blocks[k]->type) {
                    fprintf(stderr,
                            "state diff at iteration %lu: top block %u is %d[%u,%u) not "
                            "%d[%u,%u)\n",
                            (unsigned long)i, (unsigned)k, (int)doc->top_blocks[k]->type,
                            (unsigned)doc->top_blocks[k]->start,
                            (unsigned)doc->top_blocks[k]->end,
                            (int)full->top_blocks[k]->type,
                            (unsigned)full->top_blocks[k]->start,
                            (unsigned)full->top_blocks[k]->end);
                    yamd_md_free(full);
                    yamd_md_free(doc);
                    free(text);
                    return 6;
                }
            }
        }
        if (!node_equal(yamd_md_root_const(doc), yamd_md_root_const(full))) {
            fprintf(stderr, "mismatch at iteration %lu pos %lu replacement %d\n",
                    (unsigned long)i, (unsigned long)pos, (int)(unsigned char)replacement);
            /* Leave the failing source behind so the case can be inspected and
             * replayed: --start <i> --iterations <i+1> reproduces it. */
            {
                FILE *dump = fopen(".box-agent-scratch/equiv-fail.md", "wb");
                if (dump) {
                    fwrite(text, 1, (size_t)size, dump);
                    fclose(dump);
                }
            }
            {
            }
            first_diff(doc, full);
            yamd_md_free(full);
            yamd_md_free(doc);
            free(text);
            return 1;
        }
        yamd_md_free(full);
        if ((i + 1) % 100 == 0) {
            printf("progress %lu/%lu\n", (unsigned long)(i + 1), (unsigned long)iterations);
            fflush(stdout);
        }
    }
    printf("{\"bytes\":%ld,\"start\":%lu,\"iterations\":%lu,\"mismatches\":0,"
           "\"update_mean_ms\":%.3f,\"update_max_ms\":%.3f,"
           "\"full_mean_ms\":%.3f,\"full_max_ms\":%.3f}\n",
           size, (unsigned long)start, (unsigned long)iterations,
           update_total / (double)(iterations - start), update_max,
           full_total / (double)(iterations - start), full_max);
    yamd_md_free(doc);
    free(text);
    return 0;
}
