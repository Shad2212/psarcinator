/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <zlib.h>
#include <lzma.h>

psarc_err codec_decode_block(psarc_comp comp, const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen) {
    if (inlen == outlen) { memcpy(out, in, outlen); return PSARC_OK; }
    if (inlen > outlen) return psarc_fail(PSARC_E_FORMAT, "stored block larger than its decoded size");
    if (comp == PSARC_COMP_ZLIB) {
        uLongf dl = (uLongf)outlen;
        int r = uncompress(out, &dl, in, (uLong)inlen);
        if (r != Z_OK || dl != outlen) return psarc_fail(PSARC_E_FORMAT, "zlib block failed to decode (code %d)", r);
        return PSARC_OK;
    }
    lzma_stream st = LZMA_STREAM_INIT;
    if (lzma_alone_decoder(&st, 64u << 20)   /* 64 MiB cap: a crafted header may not demand gigabytes */ != LZMA_OK) return psarc_fail(PSARC_E_NOMEM, "lzma init failed");
    st.next_in = in; st.avail_in = inlen; st.next_out = out; st.avail_out = outlen;
    lzma_ret r = lzma_code(&st, LZMA_FINISH);
    size_t got = st.total_out;
    lzma_end(&st);
    if ((r != LZMA_STREAM_END && !(r == LZMA_OK || r == LZMA_BUF_ERROR)) || got != outlen)
        return psarc_fail(PSARC_E_FORMAT, "lzma block failed to decode (code %d)", (int)r);
    return PSARC_OK;
}

psarc_err codec_encode_block(psarc_comp comp, int level, const uint8_t *in, size_t inlen, uint8_t *out, size_t cap, size_t *outlen) {
    *outlen = SIZE_MAX;
    if (cap == 0) return PSARC_OK;
    if (comp == PSARC_COMP_ZLIB) {
        uLongf dl = (uLongf)cap;
        int r = compress2(out, &dl, in, (uLong)inlen, level);
        if (r == Z_OK) *outlen = dl;
        else if (r != Z_BUF_ERROR) return psarc_fail(PSARC_E_IO, "zlib compression failed (code %d)", r);
        return PSARC_OK;
    }
    /* Preset 6 regardless of the zlib-style level; the dictionary never needs to exceed the block (min 4 KiB),
       which keeps encoder and decoder memory small. */
    lzma_options_lzma opt;
    (void)level;
    if (lzma_lzma_preset(&opt, 6)) return psarc_fail(PSARC_E_ARG, "lzma preset unavailable");
    if (opt.dict_size > inlen) opt.dict_size = inlen > 4096 ? (uint32_t)inlen : 4096;
    lzma_stream st = LZMA_STREAM_INIT;
    if (lzma_alone_encoder(&st, &opt) != LZMA_OK) return psarc_fail(PSARC_E_NOMEM, "lzma init failed");
    st.next_in = in; st.avail_in = inlen; st.next_out = out; st.avail_out = cap;
    lzma_ret r = lzma_code(&st, LZMA_FINISH);
    size_t got = st.total_out;
    lzma_end(&st);
    if (r == LZMA_STREAM_END) *outlen = got;
    else if (r != LZMA_OK && r != LZMA_BUF_ERROR) return psarc_fail(PSARC_E_IO, "lzma compression failed (code %d)", (int)r);
    return PSARC_OK;
}
