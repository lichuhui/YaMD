#include "support/arena.h"

#include <stdlib.h>
#include <string.h>

struct yamd_arena_block {
    yamd_arena_block *next;
    size_t size;
    size_t used;
    unsigned char data[1];
};

#define ARENA_ALIGN 16

static size_t align_up(size_t n) {
    return (n + (ARENA_ALIGN - 1)) & ~(size_t)(ARENA_ALIGN - 1);
}

void yamd_arena_init(yamd_arena *a, size_t default_block) {
    a->head = NULL;
    a->default_block = default_block ? default_block : 4096;
}

void *yamd_arena_alloc(yamd_arena *a, size_t size) {
    yamd_arena_block *b = a->head;
    size_t want = align_up(size ? size : 1);

    if (b && b->size - b->used >= want) {
        void *p = b->data + b->used;
        b->used += want;
        return p;
    }
    {
        size_t block_size = a->default_block;
        yamd_arena_block *nb;
        if (block_size < want) block_size = want;
        nb = (yamd_arena_block *)malloc(sizeof(yamd_arena_block) + block_size);
        if (!nb) return NULL;
        nb->next = b;
        nb->size = block_size;
        nb->used = want;
        a->head = nb;
        return nb->data;
    }
}

void *yamd_arena_calloc(yamd_arena *a, size_t size) {
    void *p = yamd_arena_alloc(a, size);
    if (p) memset(p, 0, size);
    return p;
}

char *yamd_arena_strdup(yamd_arena *a, const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)yamd_arena_alloc(a, n);
    if (p) memcpy(p, s, n);
    return p;
}

void yamd_arena_reset(yamd_arena *a) {
    yamd_arena_block *b = a->head;
    while (b) {
        yamd_arena_block *next = b->next;
        free(b);
        b = next;
    }
    a->head = NULL;
}

size_t yamd_arena_used(const yamd_arena *a) {
    const yamd_arena_block *b = a->head;
    size_t n = 0;
    while (b) {
        n += b->used;
        b = b->next;
    }
    return n;
}
