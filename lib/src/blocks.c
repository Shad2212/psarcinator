/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"

static uint64_t block_count(uint64_t size, uint32_t bs) { return size / bs + (size % bs ? 1 : 0); }

psarc_err psarc_entry_geometry(const psarc_t *p, const entry *e, uint64_t *stored_total) {
    uint32_t bs = p->info.block_size;
    uint64_t nb = block_count(e->size, bs);
    if (nb > p->n_bsizes || e->first_block > p->n_bsizes - nb)
        return psarc_fail(PSARC_E_FORMAT, "entry '%s' references blocks outside the block table", e->path ? e->path : "(manifest)");
    uint64_t pos = e->offset, total = 0, rem = e->size;
    for (uint64_t i = 0; i < nb; i++) {
        uint64_t want = rem < bs ? rem : bs;
        uint64_t c = p->bsizes[e->first_block + i] ? p->bsizes[e->first_block + i] : bs;
        if (c > want || pos > p->info.file_size || c > p->info.file_size - pos)
            return psarc_fail(PSARC_E_FORMAT, "entry '%s' has a block outside the file", e->path ? e->path : "(manifest)");
        pos += c; total += c; rem -= want;
    }
    if (stored_total) *stored_total = total;
    return PSARC_OK;
}

static psarc_err stream_disk(const entry *e, uint32_t bs, stream_sink sink, void *ud) {
    pio *f = NULL;
    psarc_err err = pio_open(e->disk_path, "rb", &f);
    if (err) return err;
    if (pio_size(f) != e->size) { pio_close(f); return psarc_fail(PSARC_E_IO, "'%s' changed on disk since it was added", e->disk_path); }
    uint8_t *buf = psarc_malloc(bs);
    if (!buf) { pio_close(f); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    for (uint64_t pos = 0; pos < e->size && !err;) {
        size_t n = e->size - pos < bs ? (size_t)(e->size - pos) : bs;
        if ((err = pio_read_at(f, pos, buf, n))) break;
        if (sink && sink(buf, n, ud)) { err = psarc_fail(PSARC_E_CANCELLED, "cancelled"); break; }
        pos += n;
    }
    free(buf); pio_close(f);
    return err;
}

psarc_err psarc_stream_entry(psarc_t *p, const entry *e, stream_sink sink, void *ud) {
    uint32_t bs = p->info.block_size;
    if (e->from_disk) return stream_disk(e, bs, sink, ud);
    uint64_t nb = block_count(e->size, bs);
    if (nb > p->n_bsizes || e->first_block > p->n_bsizes - nb)
        return psarc_fail(PSARC_E_FORMAT, "entry references blocks outside the block table");
    uint8_t *in = psarc_malloc(bs), *out = psarc_malloc(bs);
    if (!in || !out) { free(in); free(out); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    uint64_t pos = e->offset, rem = e->size;
    psarc_err err = PSARC_OK;
    for (uint64_t i = 0; i < nb && !err; i++) {
        uint64_t want = rem < bs ? rem : bs;
        uint64_t c = p->bsizes[e->first_block + i] ? p->bsizes[e->first_block + i] : bs;
        if (c > want) { err = psarc_fail(PSARC_E_FORMAT, "stored block larger than its decoded size"); break; }
        if ((err = pio_read_at(p->src, pos, in, (size_t)c))) break;
        if ((err = codec_decode_block(p->info.comp, in, (size_t)c, out, (size_t)want))) break;
        if (sink && sink(out, (size_t)want, ud)) { err = psarc_fail(PSARC_E_CANCELLED, "cancelled"); break; }
        pos += c; rem -= want;
    }
    free(in); free(out);
    return err;
}
