/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <ctype.h>

psarc_err psarc_entry_get(const psarc_t *p, size_t idx, psarc_entry_info *out) {
    if (idx >= p->n_entries) return psarc_fail(PSARC_E_ARG, "entry index %zu out of range", idx);
    const entry *e = &p->entries[idx];
    out->path = e->path; out->size = e->size; out->shared = e->shared; out->modified = e->dirty;
    if (e->size == 0) { out->store = PSARC_STORE_EMPTY; return PSARC_OK; }
    if (e->from_disk) { out->store = PSARC_STORE_RAW; return PSARC_OK; }
    uint32_t bs = p->info.block_size;
    uint64_t rem = e->size, nb = e->size / bs + (e->size % bs ? 1 : 0);
    int raw = 0, comp = 0;
    for (uint64_t i = 0; i < nb; i++) {
        uint64_t want = rem < bs ? rem : bs;
        uint64_t c = p->bsizes[e->first_block + i] ? p->bsizes[e->first_block + i] : bs;
        if (c == want) raw = 1; else comp = 1;
        rem -= want;
    }
    out->store = raw && comp ? PSARC_STORE_MIXED : comp ? PSARC_STORE_COMPRESSED : PSARC_STORE_RAW;
    return PSARC_OK;
}

static const char *strip_slash(const char *s) { while (*s == '/') s++; return s; }

size_t psarc_find(const psarc_t *p, const char *path, size_t *idx_out, size_t cap) {
    int ic = (p->info.flags & PSARC_FLAG_IGNORECASE) != 0;
    const char *want = strip_slash(path);
    size_t found = 0;
    for (size_t i = 0; i < p->n_entries; i++) {
        const char *a = strip_slash(p->entries[i].path), *b = want;
        int eq = 1;
        for (; *a && *b; a++, b++)
            if (ic ? psarc_ascii_lower((unsigned char)*a) != psarc_ascii_lower((unsigned char)*b) : *a != *b) { eq = 0; break; }
        if (eq && *a == 0 && *b == 0) { if (idx_out && found < cap) idx_out[found] = i; found++; }
    }
    return found;
}

psarc_err psarc_read_entry(psarc_t *p, size_t idx, psarc_sink_fn sink, void *ud) {
    if (idx >= p->n_entries) return psarc_fail(PSARC_E_ARG, "entry index %zu out of range", idx);
    return psarc_stream_entry(p, &p->entries[idx], sink, ud);
}

/* Builds dest/<path> after rejecting unsafe manifest paths. */
static psarc_err safe_join(const char *dest, const char *path, char **out) {
    const char *s = strip_slash(path);
    if (isalpha((unsigned char)s[0]) && s[1] == ':')
        return psarc_fail(PSARC_E_FORMAT, "unsafe path '%s' (drive prefix)", path);
    if (*s == 0) return psarc_fail(PSARC_E_FORMAT, "empty path in manifest");
    size_t n = strlen(s), dn = strlen(dest);
    char *r = psarc_malloc(dn + n + 2);
    if (!r) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    memcpy(r, dest, dn);
    size_t k = dn;
    if (k && r[k - 1] != '/' && r[k - 1] != '\\') r[k++] = '/';
    size_t comp = 0;
    for (size_t i = 0; i <= n; i++) {
        char c = i < n ? s[i] : 0;
        if (c == '\\') c = '/';
        if (c == '/' || c == 0) {
            size_t len = i - comp;
            if (len == 2 && s[comp] == '.' && s[comp + 1] == '.') { free(r); return psarc_fail(PSARC_E_FORMAT, "unsafe path '%s' (.. component)", path); }
            if (len == 0 && c == '/') { comp = i + 1; continue; }     /* collapse // */
            if (len == 1 && s[comp] == '.') { comp = i + 1; continue; }
            memcpy(r + k, s + comp, len); k += len;
            if (c == '/') r[k++] = '/';
            comp = i + 1;
        }
    }
    r[k] = 0;
    *out = r;
    return PSARC_OK;
}

typedef struct {
    pio *out; psarc_progress_fn cb; void *ud; uint64_t done, total; const char *cur; int cancelled, io_failed;
} xctx;

static int xsink(const void *b, size_t n, void *ud) {
    xctx *x = ud;
    if (pio_write(x->out, b, n)) { x->io_failed = 1; return 1; }
    x->done += n;
    if (x->cb && x->cb(x->done, x->total, x->cur, x->ud)) { x->cancelled = 1; return 1; }
    return 0;
}

static psarc_err extract_one(psarc_t *p, size_t idx, const char *dest, xctx *x) {
    char *full = NULL;
    psarc_err e = safe_join(dest, p->entries[idx].path, &full);
    if (e) return e;
    char *dir = psarc_strdup(full);
    if (!dir) { free(full); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    char *slash = dir ? strrchr(dir, '/') : NULL;
    if (slash) { *slash = 0; e = pio_mkdirs(dir); }
    free(dir);
    if (e) { free(full); return e; }
    pio *out = NULL;
    if ((e = pio_open(full, "wb", &out))) { free(full); return e; }
    x->out = out; x->cur = p->entries[idx].path;
    e = psarc_stream_entry(p, &p->entries[idx], xsink, x);
    if (x->io_failed) e = psarc_fail(PSARC_E_IO, "cannot write %s (disk full?)", full);
    else if (!e && (e = pio_flush(out)) != PSARC_OK) { /* flush failure: message already set */ }
    pio_close(out);
    free(full);
    return e;
}

psarc_err psarc_extract_entry(psarc_t *p, size_t idx, const char *dest_dir) {
    if (idx >= p->n_entries) return psarc_fail(PSARC_E_ARG, "entry index %zu out of range", idx);
    xctx x = { 0 };
    return extract_one(p, idx, dest_dir, &x);
}

psarc_err psarc_extract_entries(psarc_t *p, const size_t *idx, size_t n, const char *dest_dir, psarc_progress_fn cb, void *ud) {
    uint64_t total = 0;
    for (size_t k = 0; k < n; k++) {        /* validate everything before writing anything */
        if (idx[k] >= p->n_entries) return psarc_fail(PSARC_E_ARG, "entry index %zu out of range", idx[k]);
        char *tmp = NULL; psarc_err e = safe_join(dest_dir, p->entries[idx[k]].path, &tmp);
        if (e) return e;
        free(tmp); total += p->entries[idx[k]].size;
    }
    psarc_err e = pio_mkdirs(dest_dir);
    if (e) return e;
    xctx x = { NULL, cb, ud, 0, total, "", 0, 0 };
    if (cb && cb(0, total, "", ud)) return psarc_fail(PSARC_E_CANCELLED, "cancelled");
    for (size_t k = 0; k < n; k++) {
        e = extract_one(p, idx[k], dest_dir, &x);
        if (e) return e;
    }
    if (cb && cb(x.done, total, "", ud)) return psarc_fail(PSARC_E_CANCELLED, "cancelled");
    return PSARC_OK;
}

psarc_err psarc_extract_all(psarc_t *p, const char *dest_dir, psarc_progress_fn cb, void *ud) {
    size_t *all = psarc_malloc((p->n_entries + 1) * sizeof *all);
    if (!all) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    for (size_t i = 0; i < p->n_entries; i++) all[i] = i;
    psarc_err e = psarc_extract_entries(p, all, p->n_entries, dest_dir, cb, ud);
    free(all);
    return e;
}
