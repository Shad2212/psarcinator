/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"

typedef struct { uint8_t *buf; size_t len, cap; } mbuf;
static int msink(const void *b, size_t n, void *ud) {
    mbuf *m = ud;
    if (n > m->cap - m->len) return 1;
    memcpy(m->buf + m->len, b, n); m->len += n; return 0;
}

static void free_entries(psarc_t *p) {
    for (size_t i = 0; i < p->n_entries; i++) { free(p->entries[i].path); free(p->entries[i].disk_path); }
    free(p->entries); free(p->bsizes);
    p->entries = NULL; p->bsizes = NULL; p->n_entries = p->n_bsizes = 0;
}

void psarc_release_contents(psarc_t *p) {
    free_entries(p); pio_close(p->src); p->src = NULL;
    memset(&p->info, 0, sizeof p->info);
    p->cap_entries = 0; p->modified = 0;
}

void psarc_close(psarc_t *p) {
    if (!p) return;
    psarc_release_contents(p); free(p->path); free(p->store_exts); free(p);
}

int psarc_is_unverified(const psarc_info *i) {
    return i->version_major != 1 || i->version_minor != 4 || i->flags != 3 || i->comp == PSARC_COMP_LZMA || i->block_size > 65536;
}

void psarc_get_info(const psarc_t *p, psarc_info *out) { *out = p->info; }
size_t psarc_entry_count(const psarc_t *p) { return p->n_entries; }

static int cmp_share(const void *a, const void *b) {
    const entry *x = *(const entry *const *)a, *y = *(const entry *const *)b;
    if (x->first_block != y->first_block) return x->first_block < y->first_block ? -1 : 1;
    if (x->offset != y->offset) return x->offset < y->offset ? -1 : 1;
    return 0;
}

void psarc_recount_shared(psarc_t *p) {
    size_t n = 0, m = 0;
    for (size_t i = 0; i < p->n_entries; i++) p->entries[i].shared = 0;
    entry **v = psarc_malloc((p->n_entries + 1) * sizeof *v);
    if (!v) { p->info.shared_entry_count = 0; return; }
    for (size_t i = 0; i < p->n_entries; i++) if (p->entries[i].size > 0 && !p->entries[i].from_disk) v[m++] = &p->entries[i];
    qsort(v, m, sizeof *v, cmp_share);
    for (size_t i = 0; i < m;) {
        size_t j = i + 1;
        while (j < m && cmp_share(&v[i], &v[j]) == 0) j++;
        if (j - i > 1) { n += j - i; for (size_t q = i; q < j; q++) v[q]->shared = 1; }
        i = j;
    }
    free(v);
    p->info.shared_entry_count = n;
}

/* Reads and validates the header, TOC, block table and manifest (entry 0) of an opened archive, detects the
   path hash rule and fills the in-memory entry list. Nothing of the entry data is read. */
static psarc_err load(psarc_t *p) {
    uint8_t h[32];
    uint64_t fsz = pio_size(p->src);
    if (fsz < 32) return psarc_fail(PSARC_E_FORMAT, "file too small to be a PSARC archive");
    psarc_err e = pio_read_at(p->src, 0, h, 32);
    if (e) return e;
    if (memcmp(h, "PSAR", 4)) return psarc_fail(PSARC_E_FORMAT, "bad magic (not a PSARC archive)");
    psarc_info *i = &p->info;
    i->version_major = be_get_u16(h + 4); i->version_minor = be_get_u16(h + 6);
    if (i->version_major != 1) return psarc_fail(PSARC_E_UNSUPPORTED, "unsupported PSARC version %u.%u", i->version_major, i->version_minor);
    if (!memcmp(h + 8, "zlib", 4)) i->comp = PSARC_COMP_ZLIB;
    else if (!memcmp(h + 8, "lzma", 4)) i->comp = PSARC_COMP_LZMA;
    else return psarc_fail(PSARC_E_UNSUPPORTED, "unsupported compression tag");
    i->toc_length = be_get_u32(h + 12); i->toc_entry_size = be_get_u32(h + 16);
    uint32_t cnt = be_get_u32(h + 20);
    i->block_size = be_get_u32(h + 24); i->flags = be_get_u32(h + 28);
    i->file_size = fsz;
    if (i->toc_entry_size != 30) return psarc_fail(PSARC_E_UNSUPPORTED, "unsupported TOC entry size %u", i->toc_entry_size);
    if (i->block_size == 0 || i->block_size > (1u << 24)) return psarc_fail(PSARC_E_FORMAT, "implausible block size %u", i->block_size);
    if (cnt == 0) return psarc_fail(PSARC_E_FORMAT, "archive has no manifest entry");
    if (i->toc_length > fsz || (uint64_t)cnt * 30 > (uint64_t)i->toc_length || 32 + (uint64_t)cnt * 30 > i->toc_length)
        return psarc_fail(PSARC_E_FORMAT, "TOC does not fit in the file");
    i->block_width = i->block_size <= 65536 ? 2 : i->block_size <= 16777216 ? 3 : 4;
    uint64_t tbl_bytes = i->toc_length - 32 - (uint64_t)cnt * 30;
    if (tbl_bytes % (uint64_t)i->block_width) return psarc_fail(PSARC_E_FORMAT, "block-size table has a partial entry");
    size_t toc_bytes = i->toc_length - 32;
    uint8_t *toc = psarc_malloc(toc_bytes ? toc_bytes : 1);
    if (!toc) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    if ((e = pio_read_at(p->src, 32, toc, toc_bytes))) { free(toc); return e; }

    p->n_bsizes = (size_t)(tbl_bytes / (uint64_t)i->block_width);
    p->bsizes = psarc_malloc((p->n_bsizes ? p->n_bsizes : 1) * sizeof *p->bsizes);
    p->entries = psarc_calloc(cnt, sizeof *p->entries);   /* cnt - 1 used; one spare */
    if (!p->bsizes || !p->entries) { free(toc); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    const uint8_t *tb = toc + (size_t)cnt * 30;
    for (size_t k = 0; k < p->n_bsizes; k++) {
        uint32_t v = 0;
        for (int b = 0; b < i->block_width; b++) v = (v << 8) | tb[k * (size_t)i->block_width + (size_t)b];
        p->bsizes[k] = v;
    }
    /* TOC entries: [0] is the manifest */
    entry man; memset(&man, 0, sizeof man);
    p->n_entries = cnt - 1;
    for (uint32_t k = 0; k < cnt; k++) {
        const uint8_t *t = toc + (size_t)k * 30;
        entry *en = k == 0 ? &man : &p->entries[k - 1];
        memcpy(en->digest, t, 16);
        en->first_block = be_get_u32(t + 16);
        en->size = be_get_u40(t + 20);
        en->offset = be_get_u40(t + 25);
        if (en->offset > fsz) { free(toc); return psarc_fail(PSARC_E_FORMAT, "entry %u starts past the end of the file", k); }
    }
    free(toc);
    /* validate geometry of every entry before trusting sizes */
    if ((e = psarc_entry_geometry(p, &man, NULL))) return e;
    for (size_t k = 0; k < p->n_entries; k++) {
        p->entries[k].path = NULL;
        if ((e = psarc_entry_geometry(p, &p->entries[k], NULL))) return e;
    }
    if (man.size > ((uint64_t)1 << 31)) return psarc_fail(PSARC_E_FORMAT, "manifest is implausibly large");
    /* manifest */
    mbuf m = { psarc_malloc((size_t)man.size + 1), 0, (size_t)man.size };
    if (!m.buf) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    if ((e = psarc_stream_entry(p, &man, msink, &m))) { free(m.buf); return e; }
    m.buf[m.len] = 0;
    size_t start = 0, idx = 0;
    /* Tolerate one trailing newline (LF or CRLF); a CR before any LF is dropped from that path below. */
    if (m.len && m.buf[m.len - 1] == '\n') m.buf[--m.len] = 0;
    if (m.len && m.buf[m.len - 1] == '\r' && m.len < man.size) m.buf[--m.len] = 0;
    if (m.len) {
        for (size_t k = 0; k <= m.len; k++) {
            if (k == m.len || m.buf[k] == '\n') {
                if (idx >= p->n_entries) { free(m.buf); return psarc_fail(PSARC_E_FORMAT, "manifest lists more paths than TOC entries"); }
                m.buf[k] = 0;
                if (k > start && m.buf[k - 1] == '\r') m.buf[k - 1] = 0;
                p->entries[idx].path = psarc_strdup((char *)m.buf + start);
                if (!p->entries[idx].path) { free(m.buf); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
                idx++; start = k + 1;
            }
        }
    }
    free(m.buf);
    if (idx != p->n_entries) return psarc_fail(PSARC_E_FORMAT, "manifest lists %zu paths for %zu TOC entries", idx, p->n_entries);
    i->entry_count = p->n_entries;

    /* hash rule: first candidate that matches every entry; else a flags-based default */
    static const psarc_hash_rule cands[] = {
        {1, 1, 1}, {0, 1, 1}, {2, 1, 1}, {1, 0, 1}, {0, 0, 1}, {2, 0, 1}};
    i->hash_rule.detected = 0;
    if (p->n_entries) {
        for (size_t c = 0; c < sizeof cands / sizeof *cands && !i->hash_rule.detected; c++) {
            int ok = 1;
            for (size_t k = 0; k < p->n_entries && ok; k++) {
                uint8_t d[16]; psarc_hash_path(&cands[c], p->entries[k].path, d);
                ok = !memcmp(d, p->entries[k].digest, 16);
            }
            if (ok) i->hash_rule = cands[c];
        }
    }
    if (!i->hash_rule.detected) {
        i->hash_rule.case_mode = (i->flags & PSARC_FLAG_IGNORECASE) ? 1 : 0;
        i->hash_rule.leading_slash = (i->flags & PSARC_FLAG_ABSOLUTE) ? 1 : 0;
        if (p->n_entries) psarc_logf("warning: no hash rule matched this archive's entries; using flags-based default");
    }
    p->cap_entries = cnt;
    i->unverified = psarc_is_unverified(i);
    psarc_recount_shared(p);
    return PSARC_OK;
}

psarc_err psarc_parse(psarc_t *p) { return load(p); }

psarc_err psarc_open(const char *path, psarc_t **out) {
    *out = NULL;
    psarc_t *p = psarc_calloc(1, sizeof *p);
    if (!p) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    p->level = -1; p->path = psarc_strdup(path); p->store_exts = psarc_strdup("bik,mp3");
    psarc_err e = p->path && p->store_exts ? PSARC_OK : psarc_fail(PSARC_E_NOMEM, "out of memory");
    if (!e) e = pio_open(path, "rb", &p->src);
    if (!e) e = psarc_parse(p);
    if (e) { psarc_close(p); return e; }
    *out = p;
    return PSARC_OK;
}
