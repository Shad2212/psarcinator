/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <ctype.h>

/* Normalises a user-supplied archive path into a malloc'd string: PSARC_E_ARG if invalid, PSARC_E_NOMEM if out of memory. */
static psarc_err norm_path(const psarc_t *p, const char *in, char **res) {
    *res = NULL;
    size_t n = strlen(in);
    if (strpbrk(in, "\n\r")) return psarc_fail(PSARC_E_ARG, "invalid archive path (line break)");   /* would corrupt the manifest */
    char *out = psarc_malloc(n + 2);
    if (!out) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    size_t k = 0, comp = 0, ncomp = 0;
    int absolute = (p->info.flags & PSARC_FLAG_ABSOLUTE) != 0;
    if (absolute) out[k++] = '/';
    for (size_t i = 0; i <= n; i++) {
        char c = i < n ? in[i] : 0;
        if (c == '\\') c = '/';
        if (c != '/' && c != 0) continue;
        size_t len = i - comp;
        if (len == 2 && in[comp] == '.' && in[comp + 1] == '.') { free(out); return psarc_fail(PSARC_E_ARG, "invalid archive path '%s'", in); }
        if (len > 0 && !(len == 1 && in[comp] == '.')) {
            if (ncomp++) out[k++] = '/';
            memcpy(out + k, in + comp, len); k += len;
        }
        comp = i + 1;
    }
    if (ncomp == 0) { free(out); return psarc_fail(PSARC_E_ARG, "invalid archive path '%s'", in); }
    for (size_t i = 0; i < k; i++) if (out[i] == '\\') out[i] = '/';
    out[k] = 0;
    *res = out;
    return PSARC_OK;
}

static psarc_err grow(psarc_t *p) {
    if (p->n_entries < p->cap_entries) return PSARC_OK;
    size_t nc = p->cap_entries ? p->cap_entries * 2 : 16;
    entry *ne = psarc_realloc(p->entries, nc * sizeof *ne);
    if (!ne) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    p->entries = ne; p->cap_entries = nc;
    return PSARC_OK;
}

static psarc_err add_entry(psarc_t *p, char *arc_path /* owned */, const char *disk_path, uint64_t size) {
    psarc_err e = grow(p);
    char *dp = psarc_strdup(disk_path);
    if (e || !dp) { free(arc_path); free(dp); return e ? e : psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    entry *en = &p->entries[p->n_entries++];
    memset(en, 0, sizeof *en);
    en->path = arc_path; en->disk_path = dp; en->from_disk = 1; en->dirty = 1; en->size = size;
    psarc_hash_path(&p->info.hash_rule, arc_path, en->digest);
    p->modified = 1;
    return PSARC_OK;
}

static psarc_err check_absent(psarc_t *p, const char *norm) {
    if (psarc_find(p, norm, NULL, 0))
        return psarc_fail(PSARC_E_EXISTS, "'%s' already exists in the archive; use replace", norm);
    return PSARC_OK;
}

psarc_err psarc_add_file(psarc_t *p, const char *arc_path, const char *disk_path) {
    char *norm;
    psarc_err e = norm_path(p, arc_path, &norm);
    if (e) return e;
    uint64_t size;
    e = pio_stat_regular(disk_path, &size);
    if (!e) e = check_absent(p, norm);
    if (e) { free(norm); return e; }
    return add_entry(p, norm, disk_path, size);
}

typedef struct { char *arc, *full; uint64_t size; } item;
typedef struct { psarc_t *p; const char *prefix; item *v; size_t n, cap; psarc_err err; } treectx;

static int collect(const char *rel, const char *full, void *ud) {
    treectx *t = ud;
    size_t pl = strlen(t->prefix), rl = strlen(rel);
    char *joined = psarc_malloc(pl + rl + 2);
    if (!joined) { t->err = psarc_fail(PSARC_E_NOMEM, "out of memory"); return 1; }
    snprintf(joined, pl + rl + 2, "%s/%s", t->prefix, rel);
    char *norm;
    t->err = norm_path(t->p, joined, &norm);
    free(joined);
    if (t->err) return 1;
    uint64_t size;
    if ((t->err = pio_stat_regular(full, &size))) { free(norm); return 1; }
    if (t->n == t->cap) {
        item *nv = psarc_realloc(t->v, (t->cap ? t->cap * 2 : 32) * sizeof *t->v);
        if (!nv) { free(norm); t->err = psarc_fail(PSARC_E_NOMEM, "out of memory"); return 1; }
        t->v = nv; t->cap = t->cap ? t->cap * 2 : 32;
    }
    char *fp = psarc_strdup(full);
    if (!fp) { free(norm); t->err = psarc_fail(PSARC_E_NOMEM, "out of memory"); return 1; }
    t->v[t->n].arc = norm; t->v[t->n].full = fp; t->v[t->n].size = size; t->n++;
    return 0;
}

static int ic_global;
static int cmp_item(const void *a, const void *b) {
    const char *x = ((const item *)a)->arc, *y = ((const item *)b)->arc;
    for (;; x++, y++) {
        int cx = ic_global ? psarc_ascii_lower((unsigned char)*x) : (unsigned char)*x;
        int cy = ic_global ? psarc_ascii_lower((unsigned char)*y) : (unsigned char)*y;
        if (cx != cy) return cx < cy ? -1 : 1;
        if (!cx) return 0;
    }
}

psarc_err psarc_add_tree(psarc_t *p, const char *arc_prefix, const char *disk_dir, size_t *added) {
    if (added) *added = 0;
    treectx t = { p, arc_prefix, NULL, 0, 0, PSARC_OK };
    psarc_err e = pio_walk_files(disk_dir, collect, &t);
    if (!e) e = t.err;
    if (!e) {                       /* collisions with the archive, then among the new files */
        for (size_t i = 0; i < t.n && !e; i++) e = check_absent(p, t.v[i].arc);
        ic_global = (p->info.flags & PSARC_FLAG_IGNORECASE) != 0;
        qsort(t.v, t.n, sizeof *t.v, cmp_item);
        for (size_t i = 1; i < t.n && !e; i++)
            if (cmp_item(&t.v[i - 1], &t.v[i]) == 0)
                e = psarc_fail(PSARC_E_EXISTS, "'%s' would be added twice; use replace", t.v[i].arc);
    }
    size_t done = 0;
    for (size_t i = 0; i < t.n; i++) {
        if (!e) {
            psarc_err r = add_entry(p, t.v[i].arc, t.v[i].full, t.v[i].size);   /* frees arc on failure */
            if (r) e = r; else done++;
        } else free(t.v[i].arc);
        free(t.v[i].full);
    }
    free(t.v);
    if (!e && added) *added = done;
    return e;
}

psarc_err psarc_remove(psarc_t *p, const char *arc_path, size_t *removed) {
    if (removed) *removed = 0;
    size_t cnt = psarc_find(p, arc_path, NULL, 0);
    if (!cnt) return psarc_fail(PSARC_E_NOTFOUND, "'%s' is not in the archive", arc_path);
    size_t *idx = psarc_malloc(cnt * sizeof *idx);
    if (!idx) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    psarc_find(p, arc_path, idx, cnt);
    size_t w = 0, r = 0, k = 0;
    for (; r < p->n_entries; r++) {
        if (k < cnt && idx[k] == r) { free(p->entries[r].path); free(p->entries[r].disk_path); k++; continue; }
        if (w != r) p->entries[w] = p->entries[r];
        w++;
    }
    p->n_entries = w;
    free(idx);
    p->modified = 1;
    psarc_recount_shared(p);
    if (removed) *removed = cnt;
    return PSARC_OK;
}

psarc_err psarc_replace(psarc_t *p, const char *arc_path, const char *disk_path, size_t *replaced) {
    if (replaced) *replaced = 0;
    size_t cnt = psarc_find(p, arc_path, NULL, 0);
    if (!cnt) return psarc_fail(PSARC_E_NOTFOUND, "'%s' is not in the archive", arc_path);
    uint64_t size;
    psarc_err e = pio_stat_regular(disk_path, &size);
    if (e) return e;
    size_t *idx = psarc_malloc(cnt * sizeof *idx);
    if (!idx) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    psarc_find(p, arc_path, idx, cnt);
    char **dps = psarc_calloc(cnt, sizeof *dps);        /* every copy is made first so a failure changes nothing */
    for (size_t k = 0; dps && k < cnt; k++) if (!(dps[k] = psarc_strdup(disk_path))) { for (size_t j = 0; j < k; j++) free(dps[j]); free(dps); dps = NULL; }
    if (!dps) { free(idx); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    for (size_t k = 0; k < cnt; k++) {
        entry *en = &p->entries[idx[k]];
        char *dp = dps[k];
        free(en->disk_path);
        en->disk_path = dp; en->from_disk = 1; en->dirty = 1; en->size = size;
        en->first_block = 0; en->offset = 0;
    }
    free(idx); free(dps);
    p->modified = 1;
    psarc_recount_shared(p);
    if (replaced) *replaced = cnt;
    return PSARC_OK;
}

int psarc_is_modified(const psarc_t *p) { return p->modified; }

static const char *skip_slashes(const char *s) { while (*s == '/' || *s == '\\') s++; return s; }

/* ASCII case-insensitive (or exact) compare of the first n bytes of a and b. */
static int same_prefix(int ic, const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (ic ? psarc_ascii_lower(x) != psarc_ascii_lower(y) : x != y) return 0;
    }
    return 1;
}

/* If `path` equals `dir` or lies under it (component boundary), returns the length of the matched part of
   `path` (so path + len is "" or "/rest"); otherwise -1. Both arguments are slash-stripped, dir without trailing '/'. */
static long under_dir(int ic, const char *path, const char *dir, size_t dir_len) {
    if (strlen(path) < dir_len || !same_prefix(ic, path, dir, dir_len)) return -1;
    return path[dir_len] == 0 || path[dir_len] == '/' ? (long)dir_len : -1;
}

static size_t select_impl(const psarc_t *p, const char *path_or_dir, size_t **idx_out, int *oom) {
    if (idx_out) *idx_out = NULL;
    int ic = (p->info.flags & PSARC_FLAG_IGNORECASE) != 0;
    const char *want = skip_slashes(path_or_dir);
    size_t wl = strlen(want);
    while (wl && (want[wl - 1] == '/' || want[wl - 1] == '\\')) wl--;
    if (!wl) return 0;
    size_t cnt = 0, *idx = NULL;
    for (int pass = 0; pass < 2; pass++) {                 /* pass 0 counts, pass 1 fills the array */
        size_t k = 0;
        for (size_t i = 0; i < p->n_entries; i++)
            if (under_dir(ic, skip_slashes(p->entries[i].path), want, wl) >= 0) { if (pass) idx[k] = i; k++; }
        if (!pass) {
            cnt = k;
            if (!cnt || !idx_out) return cnt;
            if (!(idx = psarc_malloc(cnt * sizeof *idx))) { if (oom) *oom = 1; return 0; }
        }
    }
    *idx_out = idx;
    return cnt;
}

size_t psarc_select(const psarc_t *p, const char *path_or_dir, size_t **idx_out) { return select_impl(p, path_or_dir, idx_out, NULL); }

/* Renames one entry or a whole folder. Pass 1 builds and checks every new path (nothing is modified), pass 2
   swaps them in and recomputes digests, so a failure at any point leaves the archive untouched. */
psarc_err psarc_rename(psarc_t *p, const char *from, const char *to, size_t *renamed) {
    if (renamed) *renamed = 0;
    char *nf, *nt;
    psarc_err e = norm_path(p, from, &nf);
    if (e) return e;
    if ((e = norm_path(p, to, &nt))) { free(nf); return e; }
    size_t *sel = NULL, cnt = 0, n_new = 0;
    char **np = NULL;
    int ic = (p->info.flags & PSARC_FLAG_IGNORECASE) != 0;
    const char *f = skip_slashes(nf), *t = skip_slashes(nt);
    size_t fl = strlen(f), tl = strlen(t);

    int oom = 0;
    cnt = select_impl(p, nf, &sel, &oom);
    if (oom) { e = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }
    if (!cnt) { e = psarc_fail(PSARC_E_NOTFOUND, "'%s' is not in the archive", from); goto done; }
    if (fl == tl && same_prefix(0, f, t, fl)) goto done;                    /* onto itself: nothing to do */
    if (tl > fl && under_dir(ic, t, f, fl) >= 0) { e = psarc_fail(PSARC_E_ARG, "cannot move '%s' into itself", from); goto done; }
    if (!p->info.hash_rule.detected && p->n_entries) {
        e = psarc_fail(PSARC_E_UNSUPPORTED, "hash rule not detected for this archive; renaming would break its lookup table");
        goto done;
    }

    np = psarc_calloc(cnt, sizeof *np);
    char *selected = psarc_calloc(p->n_entries ? p->n_entries : 1, 1);          /* marks entries that are being renamed */
    if (!np || !selected) { free(selected); e = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }
    for (size_t k = 0; k < cnt; k++) selected[sel[k]] = 1;
    for (size_t k = 0; k < cnt && !e; k++) {
        const char *old = p->entries[sel[k]].path;
        const char *rest = skip_slashes(old) + fl;                          /* "" or "/child/..." */
        size_t lead = nt[0] == '/' ? 1 : 0, rl = strlen(rest);
        char *np_k = psarc_malloc(lead + tl + rl + 1);
        if (!np_k) { e = psarc_fail(PSARC_E_NOMEM, "out of memory"); break; }
        memcpy(np_k, nt, lead + tl); memcpy(np_k + lead + tl, rest, rl + 1);
        np[n_new++] = np_k;
        /* the new path may not equal, contain or sit inside any entry that is staying put */
        const char *nn = skip_slashes(np_k); size_t nl = strlen(nn);
        for (size_t i = 0; i < p->n_entries; i++) {
            if (selected[i]) continue;
            const char *o = skip_slashes(p->entries[i].path); size_t ol = strlen(o);
            if ((ol == nl && same_prefix(ic, o, nn, nl)) || (ol > nl && o[nl] == '/' && same_prefix(ic, o, nn, nl)) ||
                (nl > ol && nn[ol] == '/' && same_prefix(ic, o, nn, ol))) {
                e = psarc_fail(PSARC_E_EXISTS, "'%s' already exists in the archive", np_k); break;
            }
        }
    }
    free(selected);
    if (e) goto done;
    for (size_t k = 0; k < cnt; k++) {
        entry *en = &p->entries[sel[k]];
        free(en->path); en->path = np[k]; np[k] = NULL;
        psarc_hash_path(&p->info.hash_rule, en->path, en->digest);
    }
    p->modified = 1;
    if (renamed) *renamed = cnt;
done:
    if (np) { for (size_t k = 0; k < n_new; k++) free(np[k]); free(np); }
    free(sel); free(nf); free(nt);
    return e;
}
