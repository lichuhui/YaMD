/* A bump arena: one allocation, freed all at once.
 *
 * docs/04 §4.4.3 puts syntax-tree nodes in a per-document pool and reclaims a
 * re-parsed group in one step. The same shape serves the frame's temporary
 * strings. Nothing is ever freed individually, so the arena has no per-object
 * header.
 */
#ifndef YAMD_SUPPORT_ARENA_H
#define YAMD_SUPPORT_ARENA_H

#include <stddef.h>

typedef struct yamd_arena_block yamd_arena_block;

typedef struct yamd_arena {
    yamd_arena_block *head;
    size_t default_block;
} yamd_arena;

void yamd_arena_init(yamd_arena *a, size_t default_block);
/* Allocates size bytes aligned for any object; NULL when out of memory. */
void *yamd_arena_alloc(yamd_arena *a, size_t size);
/* Allocates size bytes and zeroes them. */
void *yamd_arena_calloc(yamd_arena *a, size_t size);
/* Copies a string into the arena; NULL when out of memory. */
char *yamd_arena_strdup(yamd_arena *a, const char *s);
/* Frees every block, keeping the arena usable for the next round. */
void yamd_arena_reset(yamd_arena *a);
/* Bytes currently held in blocks. */
size_t yamd_arena_used(const yamd_arena *a);

#endif /* YAMD_SUPPORT_ARENA_H */
