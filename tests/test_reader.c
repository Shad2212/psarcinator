/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "testutil.h"
#include <unistd.h>
#include "psarc/psarc.h"

static char *tmp;
static const char *tp(const char *n) { static char b[8][700]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", tmp, n); return b[i]; }

static void compare_tree(psarc_t *a, const char *expected_root, const char *out_root) {
    for (size_t i = 0; i < psarc_entry_count(a); i++) {
        psarc_entry_info ei; CHECK(psarc_entry_get(a, i, &ei) == PSARC_OK);
        const char *rel = ei.path[0] == '/' ? ei.path + 1 : ei.path;
        char e[900], o[900];
        snprintf(e, sizeof e, "%s/%s", expected_root, rel); snprintf(o, sizeof o, "%s/%s", out_root, rel);
        if (!files_equal(e, o)) fprintf(stderr, "content mismatch: %s\n", rel);
        CHECK(files_equal(e, o));
    }
}

static void test_extract_all_matches_expected(void) {
    const char *names[] = { "basic_zlib_f3", "lzma_f3", "flags0" };
    for (int k = 0; k < 3; k++) {
        char f[100]; snprintf(f, sizeof f, "%s.psarc", names[k]);
        psarc_t *a = NULL; CHECK(psarc_open(fx(f), &a) == PSARC_OK);
        if (!a) continue;
        char out[700]; snprintf(out, sizeof out, "%s/out_%s", tmp, names[k]);
        CHECK(psarc_extract_all(a, out, NULL, NULL) == PSARC_OK);
        char ex[700]; snprintf(ex, sizeof ex, "%s.expected", fx(f) ); /* ".psarc.expected" is wrong; rebuild */
        snprintf(f, sizeof f, "%s.expected", names[k]);
        compare_tree(a, fx(f), out);
        psarc_close(a);
    }
}

static void test_store_modes(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    struct { const char *p; psarc_store s; int shared; uint64_t size; } want[] = {
        { "/a.txt", PSARC_STORE_RAW, 0, 6 }, { "/dir/big.bin", PSARC_STORE_COMPRESSED, 1, 150000 },
        { "/dir/rand.bin", PSARC_STORE_RAW, 0, 70000 }, { "/dir/dup.bin", PSARC_STORE_COMPRESSED, 1, 150000 },
        { "/empty.txt", PSARC_STORE_EMPTY, 0, 0 }, { "/exact.bin", PSARC_STORE_RAW, 0, 131072 } };
    for (size_t i = 0; i < 6; i++) {
        psarc_entry_info e; CHECK(psarc_entry_get(a, i, &e) == PSARC_OK);
        CHECK_STR(e.path, want[i].p); CHECK(e.store == want[i].s); CHECK(e.shared == want[i].shared);
        CHECK_EQ_U64(e.size, want[i].size); CHECK(e.modified == 0);
    }
    psarc_entry_info e; CHECK(psarc_entry_get(a, 6, &e) == PSARC_E_ARG);
    psarc_close(a);
}

static void test_find_case_insensitive(void) {
    psarc_t *a = NULL; size_t idx[4];
    CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (a) {
        CHECK(psarc_find(a, "/DIR/BIG.BIN", idx, 4) == 1 && idx[0] == 1);
        CHECK(psarc_find(a, "dir/big.bin", idx, 4) == 1);       /* leading slash optional */
        CHECK(psarc_find(a, "/missing", idx, 4) == 0);
        psarc_close(a);
    }
    CHECK(psarc_open(fx("flags0.psarc"), &a) == PSARC_OK);
    if (a) {
        CHECK(psarc_find(a, "sub/Y.bin", idx, 4) == 1);
        CHECK(psarc_find(a, "SUB/y.bin", idx, 4) == 0);         /* case-sensitive archive */
        psarc_close(a);
    }
}

static int abort_sink(const void *b, size_t n, void *ud) { (void)b; (void)n; (void)ud; return 1; }
static int count_sink(const void *b, size_t n, void *ud) { (void)b; *(uint64_t *)ud += n; return 0; }

static void test_sink_abort_and_count(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    CHECK(psarc_read_entry(a, 1, abort_sink, NULL) == PSARC_E_CANCELLED);
    uint64_t total = 0; CHECK(psarc_read_entry(a, 1, count_sink, &total) == PSARC_OK); CHECK_EQ_U64(total, 150000);
    total = 0; CHECK(psarc_read_entry(a, 4, count_sink, &total) == PSARC_OK); CHECK_EQ_U64(total, 0);
    CHECK(psarc_read_entry(a, 99, count_sink, &total) == PSARC_E_ARG);
    psarc_close(a);
}

typedef struct { uint64_t first, last, total, prev; int calls, mono, cancel_after; } prog;
static int prog_cb(uint64_t done, uint64_t total, const char *cur, void *ud) {
    prog *p = ud; (void)cur;
    if (p->calls == 0) p->first = done;
    if (done < p->prev) p->mono = 0;
    p->prev = done; p->last = done; p->total = total; p->calls++;
    return p->cancel_after && p->calls >= p->cancel_after;
}

static void test_progress_and_cancel(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    prog p = { 0, 0, 0, 0, 0, 1, 0 };
    CHECK(psarc_extract_all(a, tp("prog_out"), prog_cb, &p) == PSARC_OK);
    CHECK_EQ_U64(p.first, 0); CHECK_EQ_U64(p.last, p.total); CHECK_EQ_U64(p.total, 6 + 150000 + 70000 + 150000 + 0 + 131072);
    CHECK(p.mono); CHECK(p.calls >= 5);
    prog c = { 0, 0, 0, 0, 0, 1, 3 };
    CHECK(psarc_extract_all(a, tp("prog_cancel"), prog_cb, &c) == PSARC_E_CANCELLED);
    psarc_close(a);
}

static void test_path_traversal(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("evil.psarc"), &a) == PSARC_OK);
    if (!a) return;
    char dest[700]; snprintf(dest, sizeof dest, "%s/evil_out", tmp);
    CHECK(psarc_extract_all(a, dest, NULL, NULL) == PSARC_E_FORMAT);
    CHECK(psarc_extract_entry(a, 0, dest) == PSARC_E_FORMAT);
    CHECK(psarc_extract_entry(a, 1, dest) == PSARC_E_FORMAT);
    CHECK(psarc_extract_entry(a, 2, dest) == PSARC_OK);             /* the harmless one still works */
    CHECK(access(tp("escape.txt"), F_OK) != 0);
    CHECK(access(tp("escape2.txt"), F_OK) != 0);
    CHECK(access(tp("evil_out/ok.txt"), F_OK) == 0);
    CHECK(access(tp("evil_out/escape.txt"), F_OK) != 0);
    psarc_close(a);
}

static void test_extract_selected(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    size_t pick[2] = { 1, 5 };                                     /* big.bin and exact.bin */
    prog p = { 0, 0, 0, 0, 0, 1, 0 };
    CHECK(psarc_extract_entries(a, pick, 2, tp("sel_out"), prog_cb, &p) == PSARC_OK);
    CHECK_EQ_U64(p.total, 150000 + 131072); CHECK_EQ_U64(p.last, p.total); CHECK(p.mono); CHECK(p.calls >= 6);
    CHECK(access(tp("sel_out/dir/big.bin"), F_OK) == 0); CHECK(access(tp("sel_out/exact.bin"), F_OK) == 0);
    CHECK(access(tp("sel_out/a.txt"), F_OK) != 0);
    size_t bad[1] = { 99 };
    CHECK(psarc_extract_entries(a, bad, 1, tp("sel_out2"), NULL, NULL) == PSARC_E_ARG);
    psarc_close(a);
    CHECK(psarc_open(fx("evil.psarc"), &a) == PSARC_OK);           /* one unsafe path anywhere aborts before writing */
    size_t both[2] = { 2, 0 };
    CHECK(psarc_extract_entries(a, both, 2, tp("sel_evil"), NULL, NULL) == PSARC_E_FORMAT);
    CHECK(access(tp("sel_evil/ok.txt"), F_OK) != 0);
    psarc_close(a);
}

static void test_corrupt_block(void) {
    size_t len; char *b = slurp(fx("basic_zlib_f3.psarc"), &len);
    const uint8_t *t = (const uint8_t *)b + 32 + 30 * 2 + 25;       /* big.bin offset (5 bytes) */
    size_t off = ((size_t)t[0] << 32) | ((size_t)t[1] << 24) | ((size_t)t[2] << 16) | ((size_t)t[3] << 8) | t[4];
    free(b);
    uint8_t flip = 0xFF; copy_patched(fx("basic_zlib_f3.psarc"), tp("corrupt.psarc"), off + 8, &flip, 1, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("corrupt.psarc"), &a) == PSARC_OK);
    if (!a) return;
    uint64_t total = 0;
    CHECK(psarc_read_entry(a, 1, count_sink, &total) == PSARC_E_FORMAT);
    CHECK(strlen(psarc_last_message()) > 0);
    psarc_close(a);
}

static void test_write_error_is_io_not_cancelled(void) {
    if (access("/dev/full", W_OK) != 0) { fprintf(stderr, "skipped: no /dev/full\n"); return; }
    char *d = make_tmpdir("full");
    char cmd[800]; snprintf(cmd, sizeof cmd, "ln -s /dev/full '%s/a.txt'", d);
    CHECK(system(cmd) == 0);
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    size_t idx; CHECK(psarc_find(a, "/a.txt", &idx, 1) == 1);
    psarc_err e = psarc_extract_entries(a, &idx, 1, d, NULL, NULL);
    CHECK(e == PSARC_E_IO);                                     /* a full disk is not a cancellation */
    CHECK(strstr(psarc_last_message(), "cancel") == NULL);
    psarc_close(a); rm_rf(d);
}

int main(void) {
    tmp = make_tmpdir("reader");
    RUN(test_extract_all_matches_expected); RUN(test_store_modes); RUN(test_find_case_insensitive);
    RUN(test_sink_abort_and_count); RUN(test_progress_and_cancel); RUN(test_path_traversal); RUN(test_extract_selected); RUN(test_corrupt_block); RUN(test_write_error_is_io_not_cancelled);
    rm_rf(tmp);
    return TEST_RESULT();
}
