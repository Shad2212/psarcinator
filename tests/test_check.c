/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "testutil.h"
#include "psarc/psarc.h"

static char *tmp;
static const char *tp(const char *n) { static char b[8][700]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", tmp, n); return b[i]; }

static void test_check_clean(void) {
    struct { const char *f; size_t n; } c[] = { { "basic_zlib_f3.psarc", 6 }, { "lzma_f3.psarc", 2 }, { "flags0.psarc", 2 }, { "empty.psarc", 0 }, { "dup_path.psarc", 3 } };
    for (int k = 0; k < 5; k++) {
        copy_patched(fx(c[k].f), tp("c.psarc"), 0, NULL, 0, 0);
        psarc_t *a = NULL; CHECK(psarc_open(tp("c.psarc"), &a) == PSARC_OK);
        if (!a) continue;
        psarc_check_report r;
        CHECK(psarc_check(a, 1, &r, NULL, NULL) == PSARC_OK);
        CHECK_EQ_U64(r.entries_checked, c[k].n); CHECK_EQ_U64(r.entries_failed, 0);
        CHECK(r.content_identical == 1 && r.bytes_identical == 1 && r.rebuilt == 1);
        psarc_close(a);
    }
}

static void test_check_does_not_clobber_check_file(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("k.psarc"), 0, NULL, 0, 0);
    spit(tp("k.psarc.check"), "KEEP", 4);
    psarc_t *a = NULL; CHECK(psarc_open(tp("k.psarc"), &a) == PSARC_OK);
    if (!a) return;
    psarc_check_report r; CHECK(psarc_check(a, 1, &r, NULL, NULL) == PSARC_OK); CHECK(r.rebuilt == 1);
    size_t n; char *b = slurp(tp("k.psarc.check"), &n); CHECK(n == 4 && !memcmp(b, "KEEP", 4)); free(b);
    psarc_close(a);
}

static void test_check_detects_corruption(void) {
    size_t len; char *b = slurp(fx("basic_zlib_f3.psarc"), &len);
    const uint8_t *t = (const uint8_t *)b + 32 + 30 * 2 + 25;
    size_t off = ((size_t)t[0] << 32) | ((size_t)t[1] << 24) | ((size_t)t[2] << 16) | ((size_t)t[3] << 8) | t[4];
    free(b);
    uint8_t flip = 0xFF; copy_patched(fx("basic_zlib_f3.psarc"), tp("bad.psarc"), off + 8, &flip, 1, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("bad.psarc"), &a) == PSARC_OK);
    if (!a) return;
    psarc_check_report r;
    CHECK(psarc_check(a, 1, &r, NULL, NULL) == PSARC_E_FORMAT);
    CHECK_EQ_U64(r.entries_checked, 6); CHECK_EQ_U64(r.entries_failed, 2);      /* big.bin and dup.bin share the bad data */
    CHECK(strstr(r.first_failure, "/dir/big.bin") != NULL);
    CHECK(r.rebuilt == 0 && r.content_identical == 0);
    psarc_close(a);
}

static void test_check_no_rebuild(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("nr.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("nr.psarc"), &a) == PSARC_OK);
    if (!a) return;
    psarc_check_report r;
    CHECK(psarc_check(a, 0, &r, NULL, NULL) == PSARC_OK);
    CHECK(r.rebuilt == 0 && r.entries_failed == 0 && r.content_identical == 1);
    CHECK(access(tp("nr.psarc.check"), F_OK) != 0);
    psarc_close(a);
}

typedef struct { uint64_t first, last, total, prev; int calls, mono; } pst;
static int pcb(uint64_t d, uint64_t t, const char *c, void *ud) { pst *p = ud; (void)c; if (!p->calls) p->first = d; if (d < p->prev) p->mono = 0; p->prev = d; p->last = d; p->total = t; p->calls++; return 0; }

static void test_check_cleans_temp_and_progress(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("ct.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("ct.psarc"), &a) == PSARC_OK);
    if (!a) return;
    pst p = { 0, 0, 0, 0, 0, 1 }; psarc_check_report r;
    CHECK(psarc_check(a, 1, &r, pcb, &p) == PSARC_OK);
    CHECK(access(tp("ct.psarc.check"), F_OK) != 0); CHECK(access(tp("ct.psarc.check.tmp"), F_OK) != 0);
    CHECK(files_equal(fx("basic_zlib_f3.psarc"), tp("ct.psarc")));            /* the archive itself is untouched */
    CHECK_EQ_U64(p.first, 0); CHECK_EQ_U64(p.last, p.total); CHECK(p.mono); CHECK(p.calls >= 10);
    psarc_close(a);
}

static void test_check_rejects_edited_or_unsaved(void) {
    psarc_t *a = NULL; psarc_check_report r;
    CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (a) { psarc_remove(a, "/a.txt", NULL); CHECK(psarc_check(a, 1, &r, NULL, NULL) == PSARC_E_ARG); psarc_close(a); }
    psarc_create_options o; psarc_create_defaults(&o);
    CHECK(psarc_new(&o, &a) == PSARC_OK);
    if (a) { CHECK(psarc_check(a, 0, &r, NULL, NULL) == PSARC_E_ARG); psarc_close(a); }
}

static void test_check_real_sample(void) {
    const char *s = getenv("PSARC_SAMPLE");
    if (!s) return;
    copy_patched(s, tp("sample.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("sample.psarc"), &a) == PSARC_OK);
    if (!a) return;
    psarc_check_report r;
    CHECK(psarc_check(a, 1, &r, NULL, NULL) == PSARC_OK);
    CHECK_EQ_U64(r.entries_checked, 77); CHECK_EQ_U64(r.entries_failed, 0);
    CHECK(r.content_identical && r.bytes_identical);
    psarc_close(a);
}

int main(void) {
    tmp = make_tmpdir("check");
    RUN(test_check_clean); RUN(test_check_does_not_clobber_check_file); RUN(test_check_detects_corruption); RUN(test_check_no_rebuild);
    RUN(test_check_cleans_temp_and_progress); RUN(test_check_rejects_edited_or_unsaved); RUN(test_check_real_sample);
    rm_rf(tmp);
    return TEST_RESULT();
}
