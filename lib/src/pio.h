/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PSARC_IO_H
#define PSARC_IO_H
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include "psarc/psarc.h"

typedef struct pio pio;
/* mode: "rb", "wb" or "r+b" */
psarc_err pio_open(const char *path, const char *mode, pio **out);
void pio_close(pio *);
psarc_err pio_read_at(pio *, uint64_t off, void *buf, size_t n);
psarc_err pio_write(pio *, const void *buf, size_t n);
psarc_err pio_seek(pio *, uint64_t off);
uint64_t pio_size(pio *);
/* Atomically replaces dest with tmp (dest may exist). */
psarc_err pio_replace_file(const char *tmp, const char *dest);
/* mkdir -p */
psarc_err pio_mkdirs(const char *path);
/* Size of a regular file (PSARC_E_IO if missing or not a regular file). */
psarc_err pio_stat_regular(const char *path, uint64_t *size);
/* Calls cb(relative path with '/' separators, full path) for each regular file under root, in sorted
   order, recursing into subdirectories. A nonzero cb return stops the walk with PSARC_E_CANCELLED. */
typedef int (*pio_walk_cb)(const char *rel, const char *full, void *ud);
psarc_err pio_walk_files(const char *root, pio_walk_cb cb, void *ud);
/* Flushes buffered data; reports write errors (disk full) that fclose would hide. */
psarc_err pio_flush(pio *);
/* Creates a new, uniquely named file "<near_path>.<random>.tmp" (exclusive create: an existing file of any name is
   never touched) and opens it for writing. The chosen name is copied to out. */
psarc_err pio_make_temp(const char *near_path, char *out, size_t cap, pio **f);
/* Forces written data to stable storage (fsync / FlushFileBuffers) so a crash after the rename cannot lose both files. */
psarc_err pio_sync(pio *);
/* Gives `to` the permission bits of the existing file `from` (POSIX only; a missing `from` or other platforms: no-op). */
void pio_copy_mode(const char *from, const char *to);
/* fopen/remove with UTF-8 paths on every platform (wide-char APIs on Windows). Invalid UTF-8 on Windows: errno EINVAL. */
FILE *pio_fopen(const char *path, const char *mode);
int pio_remove(const char *path);
/* Offset just past the root of a path that cannot be created with mkdir ("/", "C:/", "C:", "//server/share/"); 0 if none. */
size_t pio_skip_root(const char *path);
#endif
