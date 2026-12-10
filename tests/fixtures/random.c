#include "fixture_random.h"

#include <stdio.h>
#include <string.h>

void yamd_random_seed(yamd_random *r, uint64_t seed) {
    r->seed = seed;
    r->state = seed ? seed : 0x9E3779B97F4A7C15ull;
}

static uint64_t next(yamd_random *r) {
    uint64_t x = r->state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    r->state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

uint32_t yamd_random_below(yamd_random *r, uint32_t n) {
    if (n == 0) return 0;
    return (uint32_t)(next(r) % (uint64_t)n);
}

int yamd_random_range(yamd_random *r, int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + (int)yamd_random_below(r, (uint32_t)(hi - lo + 1));
}

int yamd_random_chance(yamd_random *r, uint32_t numerator, uint32_t denominator) {
    if (denominator == 0) return 0;
    return yamd_random_below(r, denominator) < numerator;
}

/* The pieces a random document is built from. The Markdown syntax that needs
 * the parser is in front, so a generated document is not just prose. */
static const char *const k_pieces[] = {
    "word ", "text ", "editor ", "buffer ", "\xe6\x96\x87\xe6\xa1\xa3 ",
    "\xe5\x85\x89\xe6\xa0\x87 ", "\xe6\x8e\x92\xe7\x89\x88 ",
    "# heading\n", "## sub\n", "\n", "\n\n",
    "- item\n", "> quote\n", "`code` ", "**bold** ", "*italic* ",
    "| a | b |\n", "---\n", "```\nint x;\n```\n",
    "[link](https://example.invalid/) ", "![img](a.png)\n"
};
static const size_t k_piece_count = sizeof k_pieces / sizeof k_pieces[0];

size_t yamd_random_document(yamd_random *r, char *out, size_t cap, size_t size) {
    size_t used = 0;
    while (used < size) {
        const char *piece = k_pieces[yamd_random_below(r, (uint32_t)k_piece_count)];
        size_t n = strlen(piece);
        if (used + n + 1 > cap) break;
        memcpy(out + used, piece, n);
        used += n;
    }
    out[used] = '\0';
    return used;
}

static const char *const k_inserts[] = {
    "x", "ab", " ", "\n", "\xe4\xbd\xa0", "\xe5\xa5\xbd", "**", "`"
};
static const size_t k_insert_count = sizeof k_inserts / sizeof k_inserts[0];

yamd_random_op yamd_random_op_next(yamd_random *r) {
    yamd_random_op op;
    memset(&op, 0, sizeof op);
    op.kind = (yamd_random_op_kind)yamd_random_below(r, 5);
    if (op.kind == YAMD_RAND_OP_INSERT) {
        op.text = k_inserts[yamd_random_below(r, (uint32_t)k_insert_count)];
        op.len = strlen(op.text);
    }
    return op;
}
