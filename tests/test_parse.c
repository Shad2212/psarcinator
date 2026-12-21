/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "testutil.h"
#include "psarc/psarc.h"

static void test_open_basic(void) {
    psarc_t *a = NULL;
    CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    psarc_info i; psarc_get_info(a, &i);
    CHECK(i.version_major == 1 && i.version_minor == 4);
    CHECK(i.comp == PSARC_COMP_ZLIB);
    CHECK_EQ_U64(i.flags, 3);
    CHECK_EQ_U64(i.block_size, 65536);
    CHECK_EQ_U64(i.block_width, 2);
    CHECK_EQ_U64(i.entry_count, 6);
    CHECK_EQ_U64(psarc_entry_count(a), 6);
    CHECK(i.hash_rule.case_mode == 1 && i.hash_rule.leading_slash == 1 && i.hash_rule.detected == 1);
    CHECK_EQ_U64(i.shared_entry_count, 2);
    psarc_close(a);
}

static void test_open_lzma_and_flags0(void) {
    psarc_t *a = NULL; psarc_info i;
    CHECK(psarc_open(fx("lzma_f3.psarc"), &a) == PSARC_OK);
    if (a) { psarc_get_info(a, &i); CHECK(i.comp == PSARC_COMP_LZMA); CHECK_EQ_U64(i.entry_count, 2); psarc_close(a); }
    a = NULL;
    CHECK(psarc_open(fx("flags0.psarc"), &a) == PSARC_OK);
    if (a) {
        psarc_get_info(a, &i);
        CHECK_EQ_U64(i.flags, 0);
        CHECK(i.hash_rule.case_mode == 0 && i.hash_rule.leading_slash == 0 && i.hash_rule.detected == 1);
        psarc_close(a);
    }
}

static void test_open_empty(void) {
    psarc_t *a = NULL; psarc_info i;
    CHECK(psarc_open(fx("empty.psarc"), &a) == PSARC_OK);
    if (a) { psarc_get_info(a, &i); CHECK_EQ_U64(i.entry_count, 0); psarc_close(a); }
}

static char *tmp;
static const char *tp(const char *n) { static char b[600]; snprintf(b, sizeof b, "%s/%s", tmp, n); return b; }

static void test_truncated_toc(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("trunc.psarc"), 0, NULL, 0, 40);
    psarc_t *a = NULL;
    CHECK(psarc_open(tp("trunc.psarc"), &a) == PSARC_E_FORMAT);
    CHECK(a == NULL);
    CHECK(strlen(psarc_last_message()) > 0);
}

static void test_offset_past_eof(void) {
    size_t len; char *b = slurp(fx("basic_zlib_f3.psarc"), &len); free(b);
    uint8_t off[5] = { 0, 0, 0, 0, 0 };
    uint64_t v = len + 1; for (int k = 0; k < 5; k++) off[k] = (uint8_t)(v >> (8 * (4 - k)));
    copy_patched(fx("basic_zlib_f3.psarc"), tp("off.psarc"), 32 + 30 * 1 + 25, off, 5, 0);
    psarc_t *a = NULL;
    CHECK(psarc_open(tp("off.psarc"), &a) == PSARC_E_FORMAT);
}

static void test_absurd_counts(void) {
    uint8_t ff[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
    copy_patched(fx("basic_zlib_f3.psarc"), tp("cnt.psarc"), 0x14, ff, 4, 0);
    psarc_t *a = NULL;
    CHECK(psarc_open(tp("cnt.psarc"), &a) == PSARC_E_FORMAT);
    /* absurd toc_length too */
    copy_patched(fx("basic_zlib_f3.psarc"), tp("len.psarc"), 0x0C, ff, 4, 0);
    CHECK(psarc_open(tp("len.psarc"), &a) == PSARC_E_FORMAT);
    /* absurd block size */
    uint8_t zero[4] = { 0, 0, 0, 0 };
    copy_patched(fx("basic_zlib_f3.psarc"), tp("bs.psarc"), 0x18, zero, 4, 0);
    CHECK(psarc_open(tp("bs.psarc"), &a) == PSARC_E_FORMAT);
}

static void test_bad_magic(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("magic.psarc"), 0, "NOPE", 4, 0);
    psarc_t *a = NULL;
    CHECK(psarc_open(tp("magic.psarc"), &a) == PSARC_E_FORMAT);
    CHECK(psarc_open(tp("does_not_exist.psarc"), &a) == PSARC_E_IO);
}

static void test_u40_boundary(void) {
    uint8_t big[5] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    copy_patched(fx("basic_zlib_f3.psarc"), tp("big.psarc"), 32 + 30 * 2 + 20, big, 5, 0); /* size of entry 2 */
    psarc_t *a = NULL;
    psarc_err e = psarc_open(tp("big.psarc"), &a);
    CHECK(e == PSARC_OK || e == PSARC_E_FORMAT);
    if (a) psarc_close(a);
}

static void test_real_sample(void) {
    const char *s = getenv("PSARC_SAMPLE");
    if (!s) SKIP("PSARC_SAMPLE not set");
    psarc_t *a = NULL; psarc_info i;
    CHECK(psarc_open(s, &a) == PSARC_OK);
    if (!a) return;
    psarc_get_info(a, &i);
    CHECK_EQ_U64(i.entry_count, 77);
    CHECK(i.hash_rule.case_mode == 1 && i.hash_rule.leading_slash == 1 && i.hash_rule.detected == 1);
    CHECK_EQ_U64(i.shared_entry_count, 10);
    psarc_close(a);
}

static void test_huge_block_size_rejected(void) {
    char *tmp = make_tmpdir("hbs"); char dst[800]; snprintf(dst, sizeof dst, "%s/big.psarc", tmp);
    /* a self-consistent 62-byte archive: manifest only, empty, block size 2^30 (4-byte block table) */
    uint8_t f[62] = { 'P', 'S', 'A', 'R', 0, 1, 0, 4, 'z', 'l', 'i', 'b' };
    f[15] = 62; f[19] = 30; f[23] = 1; f[24] = 0x40;            /* toc_length, entry size, entries, block size = 1<<30 */
    spit(dst, f, sizeof f);
    psarc_t *a = NULL;
    CHECK(psarc_open(dst, &a) == PSARC_E_FORMAT);               /* implausible: later 1 GiB buffers from a 62-byte file */
    if (a) psarc_close(a);
    rm_rf(tmp);
}

static void check_two_entry_manifest(const char *fxname) {
    psarc_t *a = NULL;
    CHECK(psarc_open(fx(fxname), &a) == PSARC_OK);
    if (!a) return;
    psarc_info i; psarc_get_info(a, &i);
    CHECK_EQ_U64(psarc_entry_count(a), 2); CHECK(i.hash_rule.detected == 1);
    psarc_entry_info e;
    CHECK(psarc_entry_get(a, 0, &e) == PSARC_OK); CHECK_STR(e.path, "/a.txt");       /* no stray '\r' */
    CHECK(psarc_entry_get(a, 1, &e) == PSARC_OK); CHECK_STR(e.path, "/b/c.txt");
    psarc_close(a);
}
static void test_manifest_trailing_newline_opens(void) { check_two_entry_manifest("trailing_nl.psarc"); }
static void test_manifest_crlf_opens(void) { check_two_entry_manifest("crlf.psarc"); }

int main(void) {
    tmp = make_tmpdir("parse");
    RUN(test_open_basic); RUN(test_open_lzma_and_flags0); RUN(test_open_empty);
    RUN(test_truncated_toc); RUN(test_offset_past_eof); RUN(test_absurd_counts);
    RUN(test_manifest_trailing_newline_opens); RUN(test_manifest_crlf_opens);
    RUN(test_bad_magic); RUN(test_u40_boundary); RUN(test_huge_block_size_rejected);
    if (getenv("PSARC_SAMPLE")) RUN(test_real_sample);
    rm_rf(tmp);
    return TEST_RESULT();
}
