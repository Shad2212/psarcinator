/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <ctype.h>
#include <zlib.h>

/* ---------- creation ---------- */

void psarc_create_defaults(psarc_create_options *o) {
    o->comp = PSARC_COMP_ZLIB; o->level = 9; o->block_size = 65536; o->flags = 3; o->store_exts = "bik,mp3";
    o->version_major = 1; o->version_minor = 4;
}

psarc_err psarc_new(const psarc_create_options *o, psarc_t **out) {
    *out = NULL;
    if (!o || (o->comp != PSARC_COMP_ZLIB && o->comp != PSARC_COMP_LZMA) || o->level < 0 || o->level > 9)
        return psarc_fail(PSARC_E_ARG, "invalid compression settings");
    if (o->block_size == 0 || o->block_size > (1u << 30)) return psarc_fail(PSARC_E_ARG, "invalid block size");
    if (o->version_major != 1) return psarc_fail(PSARC_E_ARG, "only PSARC major version 1 is supported");
    if (o->flags & ~3u) return psarc_fail(PSARC_E_ARG, "invalid archive flags (only ignore-case=1 and absolute=2 exist)");
    psarc_t *p = psarc_calloc(1, sizeof *p);
    if (!p) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    p->store_exts = psarc_strdup(o->store_exts ? o->store_exts : "");
    if (!p->store_exts) { free(p); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    p->level = o->level;
    psarc_info *i = &p->info;
    i->version_major = o->version_major; i->version_minor = o->version_minor; i->comp = o->comp; i->flags = o->flags; i->block_size = o->block_size;
    i->toc_entry_size = 30;
    i->block_width = o->block_size <= 65536 ? 2 : o->block_size <= 16777216 ? 3 : 4;
    i->hash_rule.case_mode = (o->flags & PSARC_FLAG_IGNORECASE) ? 1 : 0;
    i->hash_rule.leading_slash = (o->flags & PSARC_FLAG_ABSOLUTE) ? 1 : 0;
    i->hash_rule.detected = 0;
    i->unverified = psarc_is_unverified(i);
    if (i->unverified) psarc_logf("warning: these archive settings are unverified against real archives (version != 1.4, flags != 3, lzma, or block size > 65536)");
    *out = p;
    return PSARC_OK;
}

/* ---------- TOC encoding ---------- */

psarc_err psarc_encode_toc_entry(uint8_t out[30], const uint8_t digest[16], uint32_t first_block, uint64_t size, uint64_t offset) {
    const uint64_t lim = (uint64_t)1 << 40;
    if (size >= lim || offset >= lim) return psarc_fail(PSARC_E_UNSUPPORTED, "archive too large: sizes and offsets are limited to 40 bits");
    memcpy(out, digest, 16);
    be_put_u32(out + 16, first_block);
    be_put_u40(out + 20, size);
    be_put_u40(out + 25, offset);
    return PSARC_OK;
}

/* ---------- helpers ---------- */

static int store_raw(const char *path, uint64_t size, const char *exts) {
    if (size < 100) return 1;
    const char *dot = strrchr(path, '.'), *slash = strrchr(path, '/');
    if (!dot || (slash && dot < slash) || !exts) return 0;
    dot++;
    size_t dl = strlen(dot);
    for (const char *s = exts; *s;) {
        const char *e = strchr(s, ','); size_t l = e ? (size_t)(e - s) : strlen(s);
        if (l == dl) { size_t k = 0; while (k < l && psarc_ascii_lower((unsigned char)s[k]) == psarc_ascii_lower((unsigned char)dot[k])) k++; if (k == l) return 1; }
        if (!e) break;
        s = e + 1;
    }
    return 0;
}

/* Level used for rewritten files: the one the opened archive was written with (read from the first
   compressed zlib block's header), else 9. */
static int detect_level(psarc_t *p) {
    if (p->level >= 0) return p->level;
    int lvl = 9;
    if (p->info.comp == PSARC_COMP_ZLIB && p->src) {
        uint32_t bs = p->info.block_size;
        for (size_t i = 0; i < p->n_entries; i++) {
            const entry *e = &p->entries[i];
            if (e->from_disk || e->size == 0) continue;
            uint64_t want = e->size < bs ? e->size : bs;
            uint64_t c = p->bsizes[e->first_block] ? p->bsizes[e->first_block] : bs;
            uint8_t h[2];
            if (c < want && c >= 2 && pio_read_at(p->src, e->offset, h, 2) == PSARC_OK) {
                int flevel = h[1] >> 6;
                lvl = flevel == 3 ? 9 : flevel == 2 ? 6 : flevel == 1 ? 3 : 1;
                break;
            }
        }
    }
    p->level = lvl;
    return lvl;
}

typedef struct { uint8_t disk; uint64_t off; uint32_t fb; size_t idx; } okey;
static int cmp_okey(const void *a, const void *b) {
    const okey *x = a, *y = b;
    if (x->disk != y->disk) return x->disk < y->disk ? -1 : 1;
    if (x->off != y->off) return x->off < y->off ? -1 : 1;
    if (x->fb != y->fb) return x->fb < y->fb ? -1 : 1;
    return x->idx < y->idx ? -1 : x->idx > y->idx ? 1 : 0;
}

typedef struct { size_t rep; uint64_t size; uint32_t new_fb; uint64_t new_off; uint32_t blocks; } unit;

typedef struct {
    pio *out; uint32_t *tbl; size_t ntbl; uint32_t bs; psarc_comp comp; int level;
    psarc_progress_fn cb; void *ud; uint64_t done, total; const char *cur;
    uint8_t *inbuf, *outbuf; uint64_t cursor;      /* cursor = data bytes written so far (relative to data start) */
} wctx;

static psarc_err wprogress(wctx *w, uint64_t add) {
    w->done += add;
    if (w->cb && w->cb(w->done, w->total, w->cur, w->ud)) return psarc_fail(PSARC_E_CANCELLED, "cancelled");
    return PSARC_OK;
}

static psarc_err emit_block(wctx *w, const uint8_t *data, size_t n, int allow_compress) {
    const uint8_t *src = data; size_t c = n;
    if (allow_compress && n >= 2) {
        size_t cl;
        psarc_err e = codec_encode_block(w->comp, w->level, data, n, w->outbuf, n - 1, &cl);
        if (e) return e;
        if (cl != SIZE_MAX && cl < n) { src = w->outbuf; c = cl; }
    }
    psarc_err e = pio_write(w->out, src, c);
    if (e) return e;
    w->tbl[w->ntbl++] = (c == w->bs) ? 0 : (uint32_t)c;
    w->cursor += c;
    return PSARC_OK;
}

/* ---------- save ---------- */

int psarc__test_fail_reopen = 0;

/* Rebuild-on-save: writes the whole archive to a unique temp file beside dest (reading unchanged entries from
   the original, compressing new data block by block), then renames it over dest. Any failure or cancel
   removes the temp file and leaves the original untouched; the handle is reopened on the saved file. */
psarc_err psarc_save(psarc_t *p, const char *dest, psarc_progress_fn cb, void *ud) {
    if (!dest) dest = p->path;
    if (!dest) return psarc_fail(PSARC_E_ARG, "no destination path");
    /* Private copy: dest may alias p->path, which is freed and replaced once the new file is in place. */
    char *dest_copy = psarc_strdup(dest);
    if (!dest_copy) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    dest = dest_copy;
    const psarc_info *inf = &p->info;
    uint32_t bs = inf->block_size;
    size_t n = p->n_entries;
    psarc_err err = PSARC_OK;
    okey *ord = NULL; unit *U = NULL; size_t *unit_of = NULL; char *manifest = NULL; uint8_t *tocbuf = NULL;
    wctx w; memset(&w, 0, sizeof w);
    char *tmpname = NULL, *keep_path = NULL; pio *out = NULL; int tmp_created = 0;
    if (bs == 0) { err = psarc_fail(PSARC_E_ARG, "the archive handle is not open (reopen it)"); goto done; }

    /* 1. layout: archive-sourced data in original offset order (shared data once), disk-sourced data after */
    ord = psarc_malloc((n + 1) * sizeof *ord); U = psarc_malloc((n + 1) * sizeof *U); unit_of = psarc_malloc((n + 1) * sizeof *unit_of);
    if (!ord || !U || !unit_of) { err = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }
    for (size_t i = 0; i < n; i++) {
        const entry *e = &p->entries[i];
        ord[i].disk = e->from_disk; ord[i].off = e->from_disk ? 0 : e->offset; ord[i].fb = e->from_disk ? 0 : e->first_block; ord[i].idx = i;
    }
    qsort(ord, n, sizeof *ord, cmp_okey);
    size_t nu = 0, last = SIZE_MAX; uint64_t last_off = 0; uint32_t last_fb = 0;
    for (size_t k = 0; k < n; k++) {
        size_t i = ord[k].idx; const entry *e = &p->entries[i];
        if (e->size > 0 && !e->from_disk && last != SIZE_MAX && e->offset == last_off && e->first_block == last_fb) { unit_of[i] = last; continue; }
        U[nu].rep = i; U[nu].size = e->size; U[nu].blocks = (uint32_t)(e->size / bs + (e->size % bs ? 1 : 0));
        unit_of[i] = nu;
        if (e->size > 0 && !e->from_disk) { last = nu; last_off = e->offset; last_fb = e->first_block; }
        nu++;
    }
    /* manifest */
    size_t mlen = 0;
    for (size_t i = 0; i < n; i++) mlen += strlen(p->entries[i].path) + 1;
    manifest = psarc_malloc(mlen + 1);
    if (!manifest) { err = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }
    { size_t k = 0; for (size_t i = 0; i < n; i++) { size_t l = strlen(p->entries[i].path); memcpy(manifest + k, p->entries[i].path, l); k += l; if (i + 1 < n) manifest[k++] = '\n'; } mlen = k; }
    uint64_t total_blocks = mlen / bs + (mlen % bs ? 1 : 0), total_bytes = 0;
    for (size_t u = 0; u < nu; u++) { total_blocks += U[u].blocks; total_bytes += U[u].size; }
    if (total_blocks > 0xFFFFFFFFu) { err = psarc_fail(PSARC_E_UNSUPPORTED, "too many blocks for a PSARC block index"); goto done; }
    uint64_t toc_len64 = 32 + (uint64_t)(n + 1) * 30 + total_blocks * (uint64_t)inf->block_width;
    if (toc_len64 > 0xFFFFFFFFu) { err = psarc_fail(PSARC_E_UNSUPPORTED, "table of contents too large"); goto done; }
    uint32_t toc_len = (uint32_t)toc_len64;

    /* 2. open the temp file and stream the data */
    size_t tmpcap = strlen(dest) + 32;
    tmpname = psarc_malloc(tmpcap);
    if (!tmpname) { err = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }
    if ((err = pio_make_temp(dest, tmpname, tmpcap, &out))) goto done;
    tmp_created = 1;
    w.out = out; w.bs = bs; w.comp = inf->comp; w.level = detect_level(p); w.cb = cb; w.ud = ud; w.total = total_bytes + mlen; w.cur = "";
    w.tbl = psarc_malloc((total_blocks ? total_blocks : 1) * sizeof *w.tbl);
    w.inbuf = psarc_malloc(bs); w.outbuf = psarc_malloc(bs);
    if (!w.tbl || !w.inbuf || !w.outbuf) { err = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }
    if ((err = pio_seek(out, toc_len))) goto done;
    if (cb && cb(0, w.total, "", ud)) { err = psarc_fail(PSARC_E_CANCELLED, "cancelled"); goto done; }

    for (size_t off = 0; off < mlen; off += bs) {                    /* manifest first */
        size_t c = mlen - off < bs ? mlen - off : bs;
        if ((err = emit_block(&w, (const uint8_t *)manifest + off, c, 1)) || (err = wprogress(&w, c))) goto done;
    }
    for (size_t u = 0; u < nu; u++) {
        entry *e = &p->entries[U[u].rep];
        U[u].new_fb = (uint32_t)w.ntbl; U[u].new_off = w.cursor;
        w.cur = e->path;
        if (e->size == 0) continue;
        if (e->from_disk) {
            pio *f = NULL;
            if ((err = pio_open(e->disk_path, "rb", &f))) goto done;
            if (pio_size(f) != e->size) { pio_close(f); err = psarc_fail(PSARC_E_IO, "'%s' changed on disk since it was added", e->disk_path); goto done; }
            int raw = store_raw(e->path, e->size, p->store_exts);
            for (uint64_t pos = 0; pos < e->size && !err;) {
                size_t c = e->size - pos < bs ? (size_t)(e->size - pos) : bs;
                if (!(err = pio_read_at(f, pos, w.inbuf, c))) err = emit_block(&w, w.inbuf, c, !raw);
                if (!err) err = wprogress(&w, c);
                pos += c;
            }
            pio_close(f);
            if (err) goto done;
        } else {
            uint64_t pos = e->offset, rem = e->size;
            for (uint32_t b = 0; b < U[u].blocks; b++) {
                uint32_t sv = p->bsizes[e->first_block + b];
                size_t c = sv ? sv : bs;
                uint64_t want = rem < bs ? rem : bs;
                if ((err = pio_read_at(p->src, pos, w.inbuf, c)) || (err = pio_write(out, w.inbuf, c))) goto done;
                w.tbl[w.ntbl++] = sv; w.cursor += c; pos += c; rem -= want;
                if ((err = wprogress(&w, want))) goto done;
            }
        }
    }

    /* 3. header, TOC and block table */
    tocbuf = psarc_malloc(toc_len);
    if (!tocbuf) { err = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }
    memcpy(tocbuf, "PSAR", 4);
    be_put_u16(tocbuf + 4, inf->version_major); be_put_u16(tocbuf + 6, inf->version_minor);
    memcpy(tocbuf + 8, inf->comp == PSARC_COMP_ZLIB ? "zlib" : "lzma", 4);
    be_put_u32(tocbuf + 12, toc_len); be_put_u32(tocbuf + 16, 30); be_put_u32(tocbuf + 20, (uint32_t)(n + 1));
    be_put_u32(tocbuf + 24, bs); be_put_u32(tocbuf + 28, inf->flags);
    uint8_t zero[16] = { 0 };
    if ((err = psarc_encode_toc_entry(tocbuf + 32, zero, 0, mlen, toc_len))) goto done;
    for (size_t i = 0; i < n; i++) {
        const unit *un = &U[unit_of[i]];
        if ((err = psarc_encode_toc_entry(tocbuf + 32 + (i + 1) * 30, p->entries[i].digest, un->new_fb, p->entries[i].size, (uint64_t)toc_len + un->new_off))) goto done;
    }
    uint8_t *tb = tocbuf + 32 + (n + 1) * 30;
    for (size_t k = 0; k < w.ntbl; k++)
        for (int b = 0; b < inf->block_width; b++) tb[k * (size_t)inf->block_width + (size_t)b] = (uint8_t)(w.tbl[k] >> (8 * (inf->block_width - 1 - b)));
    if ((err = pio_seek(out, 0)) || (err = pio_write(out, tocbuf, toc_len)) || (err = pio_sync(out))) goto done;
    pio_close(out); out = NULL;
    if (cb && cb(w.total, w.total, "", ud)) { err = psarc_fail(PSARC_E_CANCELLED, "cancelled"); goto done; }

    /* 4. replace the destination, then make the handle represent it */
    int reopened_needed = 0;
    if (!(keep_path = psarc_strdup(dest))) { err = psarc_fail(PSARC_E_NOMEM, "out of memory"); goto done; }   /* before the point of no return */
#ifdef _WIN32
    if (p->src && p->path && !strcmp(p->path, dest)) { pio_close(p->src); p->src = NULL; reopened_needed = 1; }
#endif
    pio_copy_mode(dest, tmpname);                    /* the rebuilt file keeps the original's permissions */
    if ((err = pio_replace_file(tmpname, dest))) {
        if (reopened_needed) pio_open(p->path, "rb", &p->src);
        goto done;
    }
    tmp_created = 0;
    psarc_release_contents(p);
    free(p->path); p->path = keep_path; keep_path = NULL;
    /* The file is already replaced; reopen and re-parse it. One retry covers a transient failure (antivirus, sharing
       violation) so the handle does not end up empty after a save that actually succeeded. */
    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt) psarc_release_contents(p);
        if (psarc__test_fail_reopen && (psarc__test_fail_reopen == 2 || attempt == 0)) { err = psarc_fail(PSARC_E_IO, "reopen failed (test hook)"); continue; }
        if ((err = pio_open(dest, "rb", &p->src))) continue;
        if (!(err = psarc_parse(p))) break;
    }
    if (err) {                                       /* the file on disk is good; only this handle is unusable */
        psarc_release_contents(p);
        err = psarc_fail(PSARC_E_REOPEN, "saved to %s, but it could not be reopened; open it again", dest);
    }

done:
    if (out) pio_close(out);
    if (tmp_created && tmpname) pio_remove(tmpname);
    free(w.tbl); free(w.inbuf); free(w.outbuf); free(tocbuf); free(manifest); free(ord); free(U); free(unit_of); free(tmpname); free(keep_path); free(dest_copy);
    return err;
}
