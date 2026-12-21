/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Helpers shared by C tests: fixtures, temp dirs, byte patching. */
#ifndef PSARC_TESTUTIL_H
#define PSARC_TESTUTIL_H
#include "test.h"
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifndef PSARC_TEST_DIR
#error PSARC_TEST_DIR must be defined
#endif

static inline const char *fx(const char *name) {
    static char buf[8][600]; static int i;
    i = (i + 1) % 8;
    snprintf(buf[i], sizeof buf[i], "%s/fixtures/%s", PSARC_TEST_DIR, name);
    return buf[i];
}

static inline char *make_tmpdir(const char *tag) {
    static char d[8][300]; static int i;
    i = (i + 1) % 8;
    snprintf(d[i], sizeof d[i], "%s/psarc_%s_XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", tag);
    if (!mkdtemp(d[i])) { perror("mkdtemp"); exit(1); }
    return d[i];
}

static inline char *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)len + 1); size_t r = fread(b, 1, (size_t)len, f); fclose(f);
    b[r] = 0; if (n) *n = r; return b;
}

static inline void spit(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(1); }
    fwrite(data, 1, n, f); fclose(f);
}

/* Copies src to dst, then overwrites `n` bytes at `off` with `patch` (patch may be NULL = no patch);
   if trunc_to > 0 the copy is cut to that length. */
static inline void copy_patched(const char *src, const char *dst, size_t off, const void *patch, size_t n, size_t trunc_to) {
    size_t len; char *b = slurp(src, &len);
    if (!b) { fprintf(stderr, "cannot read %s\n", src); exit(1); }
    if (patch) memcpy(b + off, patch, n);
    if (trunc_to && trunc_to < len) len = trunc_to;
    spit(dst, b, len); free(b);
}

static inline void rm_rf(const char *dir) {
    char cmd[700]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd)) {}
}

static inline int files_equal(const char *a, const char *b) {
    size_t la, lb; char *x = slurp(a, &la), *y = slurp(b, &lb);
    int eq = x && y && la == lb && !memcmp(x, y, la);
    free(x); free(y); return eq;
}
#endif
