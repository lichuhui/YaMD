/* TC-TXT-010: the text kernel fuzzer (docs/06 §6.5.2).
 *
 * A deterministic sequence of random edits is applied to the piece table and
 * to a naive byte array. After every operation the program checks:
 *
 *   I1  the buffer is valid UTF-8;
 *   I8  the caret and the selection anchor are grapheme cluster boundaries;
 *       and the buffer is byte-for-byte equal to the naive array.
 *
 * The piece table is compacted every 10,000 operations: a fuzz session may
 * run for millions of edits, and without compaction the stored pieces would
 * grow without bound even though the document itself stays small.
 */
#include "core/doc.h"
#include "core/grapheme.h"
#include "core/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_ITERATIONS 10000000u
#define DEFAULT_MAX_LEN 1024u

static const char *const k_inserts[] = {
    "a", "bc", " ", "你", "好", "，", "👍🏽", "👨‍👩‍👧", "é"
};

static uint64_t next_random(uint64_t *state) {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

static void ref_replace(char *buf, size_t *len, size_t start, size_t end,
                        const char *text, size_t text_len) {
    memmove(buf + start + text_len, buf + end, *len - end);
    if (text_len) memcpy(buf + start, text, text_len);
    *len = *len - (end - start) + text_len;
    buf[*len] = '\0';
}

/* A random boundary at or after `from`; the caller passes the document text. */
static size_t pick_boundary(const char *text, size_t len, uint64_t *state, size_t from) {
    size_t pos;
    if (from >= len) return len;
    pos = from + (size_t)(next_random(state) % (uint64_t)(len - from + 1));
    while (pos < len && !yamd_grapheme_is_boundary(text, len, pos)) pos++;
    return pos;
}

static int fail(unsigned long long seed, size_t op, const char *what) {
    fprintf(stderr, "text_fuzz: seed %llu op %lu: %s\n", seed, (unsigned long)op, what);
    return 1;
}

int main(int argc, char **argv) {
    size_t iterations = DEFAULT_ITERATIONS;
    size_t max_len = DEFAULT_MAX_LEN;
    uint64_t seed = 20261211ull;
    uint64_t state;
    yamd_doc doc;
    char *ref;
    size_t ref_len = 0;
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
            fprintf(stderr, "usage: yamd_text_fuzz [--iterations N] [--seed S] "
                            "[--max-len N] [--quiet]\n");
            return 2;
        }
    }
    if (max_len < 64 || max_len > (1u << 20)) {
        fprintf(stderr, "text_fuzz: max-len must be between 64 and 1048576\n");
        return 2;
    }
    ref = (char *)malloc(max_len + 64);
    if (!ref) {
        fprintf(stderr, "text_fuzz: out of memory\n");
        return 2;
    }
    ref[0] = '\0';
    yamd_doc_init(&doc);
    if (!yamd_doc_set_text(&doc, "", 0)) {
        fprintf(stderr, "text_fuzz: cannot initialise the document\n");
        free(ref);
        return 2;
    }
    state = seed ? seed : 0x9E3779B97F4A7C15ull;

    for (i = 0; i < iterations; i++) {
        const char *text = yamd_doc_text(&doc);
        int kind = (int)(next_random(&state) % 3u);
        size_t start, end;
        const char *insert = "";
        size_t insert_len = 0;

        if (kind == 0) {
            insert = k_inserts[next_random(&state) % (sizeof k_inserts / sizeof k_inserts[0])];
            insert_len = strlen(insert);
            if (doc.len + insert_len > max_len) kind = 1;
        }
        if (kind == 0) {
            start = end = pick_boundary(text, doc.len, &state, 0);
        } else {
            start = pick_boundary(text, doc.len, &state, 0);
            end = pick_boundary(text, doc.len, &state, start);
            if (kind == 1) {
                if (start == end) {
                    if (start >= doc.len) {
                        start = end = 0;
                    } else {
                        end = yamd_grapheme_next(text, doc.len, start);
                    }
                }
                insert = "";
                insert_len = 0;
            } else {
                insert = k_inserts[next_random(&state) % (sizeof k_inserts / sizeof k_inserts[0])];
                insert_len = strlen(insert);
                if (doc.len - (end - start) + insert_len > max_len) insert_len = 0;
            }
        }
        if (start == end && insert_len == 0) continue;

        if (!yamd_doc_replace(&doc, start, end, insert, insert_len))
            return fail((unsigned long long)seed, i, "yamd_doc_replace failed");
        ref_replace(ref, &ref_len, start, end, insert, insert_len);

        text = yamd_doc_text(&doc);
        if (!yamd_utf8_valid(text, doc.len))
            return fail((unsigned long long)seed, i, "I1: buffer is not valid UTF-8");
        if (!yamd_grapheme_is_boundary(text, doc.len, doc.caret) ||
            !yamd_grapheme_is_boundary(text, doc.len, doc.anchor))
            return fail((unsigned long long)seed, i, "I8: selection is not on grapheme boundaries");
        if (doc.len != ref_len || (doc.len && memcmp(text, ref, doc.len) != 0))
            return fail((unsigned long long)seed, i, "buffer differs from the naive reference");

        /* Keep the piece table bounded: the text is already identical to the
         * reference, so re-seeding the document changes only its storage. */
        if (i && (i % 10000u) == 0) {
            char *copy = (char *)malloc(doc.len ? doc.len : 1);
            if (!copy) return fail((unsigned long long)seed, i, "out of memory during compaction");
            if (doc.len) memcpy(copy, text, doc.len);
            if (!yamd_doc_set_text(&doc, copy, doc.len)) {
                free(copy);
                return fail((unsigned long long)seed, i, "compaction failed");
            }
            free(copy);
        }
        if (!quiet && i && (i % 1000000u) == 0)
            fprintf(stderr, "text_fuzz: %lu operations\n", (unsigned long)i);
    }

    printf("text_fuzz: %lu operations, seed %llu, I1/I8 hold\n",
           (unsigned long)iterations, (unsigned long long)seed);
    yamd_doc_free(&doc);
    free(ref);
    return 0;
}
