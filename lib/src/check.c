/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"

typedef struct {
    psarc_progress_fn cb; void *ud;
    uint64_t done, overall, S;   /* S = sum of entry sizes (one phase's worth of work) */
    const char *cur; int cancelled;
} prog;

static int tick(prog *g) {
    if (g->cb && g->cb(g->done, g->overall, g->cur, g->ud)) { g->cancelled = 1; return 1; }
    return 0;
}

/* ---- phase 1: decode everything ---- */
typedef struct { prog *g; uint64_t n; } rd;
static int read_sink(const void *b, size_t n, void *ud) { (void)b; rd *r = ud; r->n += n; r->g->done += n; return tick(r->g); }

/* ---- phase 2: the save's own progress, scaled into this check's progress ---- */
typedef struct { prog *g; uint64_t base; } sv;
static int save_cb(uint64_t d, uint64_t t, const char *cur, void *ud) {
    sv *s = ud; s->g->cur = cur;
    s->g->done = s->base + (t ? (uint64_t)((double)d / (double)t * (double)s->g->S) : 0);
    return tick(s->g);
}

/* ---- phase 3: compare entry content by MD5 of the decoded stream ---- */
typedef struct { psarc_md5_ctx m; uint64_t n; prog *g; } hs;
static int hash_sink(const void *b, size_t n, void *ud) { hs *h = ud; psarc_md5_update(&h->m, b, n); h->n += n; return 0; }
static int hash_sink_prog(const void *b, size_t n, void *ud) { hs *h = ud; psarc_md5_update(&h->m, b, n); h->n += n; h->g->done += n; return tick(h->g); }

static void fail(psarc_check_report *r, const char *path, const char *why) {
    if (!r->entries_failed++) snprintf(r->first_failure, sizeof r->first_failure, "%s: %s", path, why);
}

static int files_identical(const char *a, const char *b) {
    pio *x = NULL, *y = NULL; int same = 0;
    if (pio_open(a, "rb", &x) || pio_open(b, "rb", &y)) { pio_close(x); pio_close(y); return 0; }
    if (pio_size(x) == pio_size(y)) {
        uint8_t *bx = psarc_malloc(1 << 16), *by = psarc_malloc(1 << 16); same = bx && by;
        for (uint64_t off = 0; same && off < pio_size(x); off += 1 << 16) {
            size_t n = pio_size(x) - off < (1 << 16) ? (size_t)(pio_size(x) - off) : (1 << 16);
            same = !pio_read_at(x, off, bx, n) && !pio_read_at(y, off, by, n) && !memcmp(bx, by, n);
        }
        free(bx); free(by);
    }
    pio_close(x); pio_close(y);
    return same;
}

/* Verifies an archive: decodes every entry, and unless do_rebuild is 0 rebuilds it to a unique temp file beside
   it and compares each entry's content. Byte identity is reported separately and is informational only. */
psarc_err psarc_check(psarc_t *p, int do_rebuild, psarc_check_report *out, psarc_progress_fn cb, void *ud) {
    psarc_check_report dummy; if (!out) out = &dummy;
    memset(out, 0, sizeof *out);
    if (p->modified || !p->path) return psarc_fail(PSARC_E_ARG, "check needs a saved archive without pending edits");
    prog g = { cb, ud, 0, 0, 0, "", 0 };
    for (size_t i = 0; i < p->n_entries; i++) g.S += p->entries[i].size;
    g.overall = g.S * (do_rebuild ? 3 : 1);
    if (tick(&g)) return psarc_fail(PSARC_E_CANCELLED, "cancelled");

    /* phase 1: every entry must decode to exactly its recorded size */
    for (size_t i = 0; i < p->n_entries; i++) {
        const entry *e = &p->entries[i];
        rd r = { &g, 0 }; g.cur = e->path;
        psarc_err er = psarc_stream_entry(p, e, read_sink, &r);
        if (g.cancelled) return psarc_fail(PSARC_E_CANCELLED, "cancelled");
        out->entries_checked++;
        if (er) fail(out, e->path, psarc_last_message());
        else if (r.n != e->size) fail(out, e->path, "decoded size differs from the recorded size");
    }
    if (out->entries_failed) return psarc_fail(PSARC_E_FORMAT, "%zu of %zu entries failed to read (first: %s)", out->entries_failed, out->entries_checked, out->first_failure);
    if (!do_rebuild) {
        out->content_identical = 1;
        g.done = g.overall; g.cur = ""; if (tick(&g)) return psarc_fail(PSARC_E_CANCELLED, "cancelled");
        return PSARC_OK;
    }

    /* phase 2: rebuild on a fresh handle so p itself stays on the original file */
    psarc_err e = PSARC_OK;
    size_t pl = strlen(p->path);
    size_t chkcap = pl + 32;
    char *chk = psarc_malloc(chkcap);
    if (!chk) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    {   /* a uniquely named scratch file beside the archive; an existing "<archive>.check" is never touched */
        pio *placeholder = NULL;
        if ((e = pio_make_temp(p->path, chk, chkcap, &placeholder))) { free(chk); return e; }
        pio_close(placeholder);
    }
    psarc_t *q = NULL;
    if ((e = psarc_open(p->path, &q))) { pio_remove(chk); free(chk); return e; }
    sv s = { &g, g.S };
    if ((e = psarc_save(q, chk, save_cb, &s))) { pio_remove(chk); psarc_close(q); free(chk); return e; }
    out->rebuilt = 1;

    /* phase 3: compare every entry, in order, by streaming both sides */
    g.done = g.S * 2;
    if (q->n_entries != p->n_entries) fail(out, "(archive)", "entry count differs after rebuild");
    for (size_t i = 0; i < p->n_entries && i < q->n_entries && !e; i++) {
        hs a, b; psarc_md5_init(&a.m); psarc_md5_init(&b.m); a.n = b.n = 0; a.g = b.g = &g; g.cur = p->entries[i].path;
        psarc_err ea = psarc_stream_entry(p, &p->entries[i], hash_sink_prog, &a);
        psarc_err eb = psarc_stream_entry(q, &q->entries[i], hash_sink, &b);
        if (g.cancelled) { e = psarc_fail(PSARC_E_CANCELLED, "cancelled"); break; }
        uint8_t da[16], db[16]; psarc_md5_final(&a.m, da); psarc_md5_final(&b.m, db);
        if (strcmp(p->entries[i].path, q->entries[i].path)) fail(out, p->entries[i].path, "path differs after rebuild");
        else if (ea || eb || a.n != b.n || memcmp(da, db, 16)) fail(out, p->entries[i].path, "content differs after rebuild");
    }
    if (!e) out->bytes_identical = files_identical(p->path, chk);
    pio_remove(chk); psarc_close(q); free(chk);
    if (e) return e;
    out->content_identical = out->entries_failed == 0;
    g.done = g.overall; g.cur = ""; if (tick(&g)) return psarc_fail(PSARC_E_CANCELLED, "cancelled");
    if (!out->content_identical) return psarc_fail(PSARC_E_FORMAT, "rebuilt archive differs (first: %s)", out->first_failure);
    return PSARC_OK;
}
