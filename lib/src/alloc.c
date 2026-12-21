/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"

/* Test hook: n >= 0 makes the (n+1)th allocation fail once (then the hook disarms); -1 = off. */
long psarc__fail_alloc_after = -1;

static int should_fail(void) {
    if (psarc__fail_alloc_after < 0) return 0;
    if (psarc__fail_alloc_after-- == 0) { psarc__fail_alloc_after = -1; return 1; }
    return 0;
}

void *psarc_malloc(size_t n) { return should_fail() ? NULL : malloc(n); }
void *psarc_calloc(size_t n, size_t sz) { return should_fail() ? NULL : calloc(n, sz); }
void *psarc_realloc(void *p, size_t n) { return should_fail() ? NULL : realloc(p, n); }
char *psarc_strdup(const char *s) {
    if (should_fail()) return NULL;
    size_t n = strlen(s) + 1; char *r = malloc(n);
    return r ? memcpy(r, s, n) : NULL;
}
