/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PSARC_INTERNAL_H
#define PSARC_INTERNAL_H
#include "psarc/psarc.h"
#include "be.h"
#include "pio.h"
#include "md5.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *path;
    uint8_t digest[16];
    uint64_t size;
    uint64_t offset;
    uint32_t first_block;
    uint8_t shared;          /* data also referenced by another entry */
    uint8_t from_disk;       /* data comes from disk_path, not from the source archive */
    uint8_t dirty;           /* added or replaced since open */
    char *disk_path;
} entry;

struct psarc {
    pio *src;
    psarc_info info;
    entry *entries;          /* manifest excluded */
    size_t n_entries, cap_entries;
    int modified;
    uint32_t *bsizes;        /* block-size table as stored (0 = full block) */
    size_t n_bsizes;
    char *path;              /* file this handle was opened from / last saved to (NULL for new archives) */
    char *store_exts;        /* extensions stored raw when files are (re)written */
    int level;               /* compression level for rewritten files; -1 = detect from the archive */
};

psarc_err psarc_parse(psarc_t *);
/* Frees entries, block table and the source file; keeps path, store_exts and level. */
void psarc_release_contents(psarc_t *);
int psarc_is_unverified(const psarc_info *);
/* Encodes one 30-byte TOC entry; PSARC_E_UNSUPPORTED if size or offset needs more than 40 bits. */
psarc_err psarc_encode_toc_entry(uint8_t out[30], const uint8_t digest[16], uint32_t first_block, uint64_t size, uint64_t offset);
/* Compresses in[0..inlen) into out (capacity cap). *outlen = compressed size, or SIZE_MAX if it did not fit in cap. */
psarc_err codec_encode_block(psarc_comp comp, int level, const uint8_t *in, size_t inlen, uint8_t *out, size_t cap, size_t *outlen);
void psarc_recount_shared(psarc_t *);   /* recomputes entry.shared and info.shared_entry_count */
/* Decodes one block: raw if inlen == outlen, else zlib/lzma. Output must be exactly outlen bytes. */
psarc_err codec_decode_block(psarc_comp comp, const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen);
/* Streams an entry's decoded bytes, one block at a time. sink returns nonzero to abort (PSARC_E_CANCELLED). */
typedef int (*stream_sink)(const void *buf, size_t n, void *ud);
psarc_err psarc_stream_entry(psarc_t *, const entry *, stream_sink sink, void *ud);
/* Same walk without decoding: validates geometry against file size, returns total stored bytes. */
psarc_err psarc_entry_geometry(const psarc_t *, const entry *, uint64_t *stored_total);

/* Sets the thread-local message and returns the code. */
psarc_err psarc_fail(psarc_err code, const char *fmt, ...);
/* Emits a message through the log hook (verbose mode). */
void psarc_logf(const char *fmt, ...);
/* Test hook: 1 = the first reopen after a save's rename fails, 2 = every reopen fails. */
extern int psarc__test_fail_reopen;

/* ASCII-only case folding: the C library's toupper/tolower follow the locale and would corrupt UTF-8 bytes. */
static inline int psarc_ascii_upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static inline int psarc_ascii_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* Allocation wrappers (alloc.c): identical to the C ones, but the test hook can make the nth call fail. */
extern long psarc__fail_alloc_after;
void *psarc_malloc(size_t n);
void *psarc_calloc(size_t n, size_t sz);
void *psarc_realloc(void *p, size_t n);
char *psarc_strdup(const char *s);

#endif
