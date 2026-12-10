/* A seeded random generator for documents and for operation sequences
 * (docs/06 §6.3.2 "随机输入生成器"): the same seed gives the same bytes and the
 * same operations on every platform, so a failing property test can be
 * replayed from the seed printed in its failure message (§6.2.5).
 *
 * The sequence is xorshift64*, the same one the dataset generator uses, so
 * both sides of the project agree on what a seed means.
 */
#ifndef YAMD_TESTS_FIXTURE_RANDOM_H
#define YAMD_TESTS_FIXTURE_RANDOM_H

#include <stddef.h>
#include <stdint.h>

typedef struct yamd_random {
    uint64_t state;
    uint64_t seed;      /* kept, so a failure can print what to replay */
} yamd_random;

void yamd_random_seed(yamd_random *r, uint64_t seed);
/* Uniform in [0, n); n must be positive. */
uint32_t yamd_random_below(yamd_random *r, uint32_t n);
/* Uniform in [lo, hi]. */
int yamd_random_range(yamd_random *r, int lo, int hi);
/* True with probability numerator/denominator. */
int yamd_random_chance(yamd_random *r, uint32_t numerator, uint32_t denominator);

/* Appends a random document of roughly `size` bytes to `out`; returns the
 * length written, or 0 when it does not fit. The text is valid UTF-8 and mixes
 * Latin, Chinese and Markdown syntax, so the result exercises the byte, the
 * character and the syntax layers at once. */
size_t yamd_random_document(yamd_random *r, char *out, size_t cap, size_t size);

/* One random edit instruction, for the property tests that check invariants
 * after a sequence of them. */
typedef enum yamd_random_op_kind {
    YAMD_RAND_OP_INSERT = 0,
    YAMD_RAND_OP_DELETE,
    YAMD_RAND_OP_BACKSPACE,
    YAMD_RAND_OP_LEFT,
    YAMD_RAND_OP_END
} yamd_random_op_kind;

typedef struct yamd_random_op {
    yamd_random_op_kind kind;
    const char *text;      /* for INSERT; points at a static string */
    size_t len;
} yamd_random_op;

/* Produces one operation. TEXT_BYTES is the number of insertable strings the
 * generator knows, so a test can bound what it has to handle. */
yamd_random_op yamd_random_op_next(yamd_random *r);

#endif /* YAMD_TESTS_FIXTURE_RANDOM_H */
