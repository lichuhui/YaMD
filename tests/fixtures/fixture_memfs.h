/* A file-system stand-in: files live in memory, and a write can be made to
 * fail at a chosen point (docs/06 §6.3.2 "内存文件系统", TC-INFRA-004).
 */
#ifndef YAMD_TESTS_FIXTURE_MEMFS_H
#define YAMD_TESTS_FIXTURE_MEMFS_H

#include <stddef.h>

#include "service/file.h"

typedef enum yamd_memfs_fault {
    YAMD_MEMFS_FAULT_NONE = 0,
    YAMD_MEMFS_FAULT_WRITE,     /* write_temp fails before creating anything */
    YAMD_MEMFS_FAULT_REPLACE,   /* replace fails, the original stays */
    YAMD_MEMFS_FAULT_DISCARD,   /* replace fails, and discard is what cleans up */
    YAMD_MEMFS_FAULT_ACCESS,    /* the destination is read-only: write_temp fails */
    YAMD_MEMFS_FAULT_PARTIAL    /* write_temp leaves a half-written temporary file, then fails */
} yamd_memfs_fault;

/* Installs a fresh stand-in and returns its interface. The stand-in is freed
 * by the next call or by yamd_memfs_reset. */
const yamd_fs *yamd_memfs_install(void);
void yamd_memfs_reset(void);

/* Creates or replaces a file's contents. */
int yamd_memfs_put(const char *path, const void *data, size_t len);
/* Reads a file's contents; returns NULL when it does not exist. */
const char *yamd_memfs_get(const char *path, size_t *len);
int yamd_memfs_exists(const char *path);
/* Makes the next write fail at `stage`. */
void yamd_memfs_fail_next(yamd_memfs_fault stage);
/* How many temporary files the last failed save left behind. */
int yamd_memfs_temp_count(void);
/* How many times each operation was called. */
int yamd_memfs_writes(void);
int yamd_memfs_replaces(void);

#endif /* YAMD_TESTS_FIXTURE_MEMFS_H */
