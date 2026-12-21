/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "testutil.h"
#include "psarc/psarc.h"
#include "internal.h"
#include <dirent.h>
#include <sys/stat.h>

static char *tmp;
static const char *tp(const char *n) { static char b[8][700]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", tmp, n); return b[i]; }

#ifndef PSARC_PYTHON
#define PSARC_PYTHON ""
#endif
/* Independent validation by the Python reference reader; returns 1 ok (or no python available). */
static int ref_valid(const char *file) {
    if (!PSARC_PYTHON[0]) return 1;
    char cmd[1600];
    snprintf(cmd, sizeof cmd, "\"%s\" -I \"%s/tools/psarc_ref.py\" validate \"%s\" > /dev/null 2>&1", PSARC_PYTHON, PSARC_TEST_DIR, file);
    return system(cmd) == 0;
}

typedef struct { char *buf; size_t n; } mem;
static int mem_sink(const void *b, size_t n, void *ud) { mem *m = ud; m->buf = realloc(m->buf, m->n + n + 1); memcpy(m->buf + m->n, b, n); m->n += n; return 0; }
static mem read_idx(psarc_t *a, size_t i) { mem m = { NULL, 0 }; psarc_read_entry(a, i, mem_sink, &m); if (!m.buf) m.buf = calloc(1, 1); return m; }

/* snapshot of every entry (path, content) for before/after comparison */
typedef struct { char *path; mem data; } snap;
static snap *take(psarc_t *a, size_t *n) {
    *n = psarc_entry_count(a); snap *s = calloc(*n + 1, sizeof *s);
    for (size_t i = 0; i < *n; i++) { psarc_entry_info e; psarc_entry_get(a, i, &e); s[i].path = strdup(e.path); s[i].data = read_idx(a, i); }
    return s;
}
static void release(snap *s, size_t n) { for (size_t i = 0; i < n; i++) { free(s[i].path); free(s[i].data.buf); } free(s); }
static int same(snap *x, snap *y, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (strcmp(x[i].path, y[i].path) || x[i].data.n != y[i].data.n || memcmp(x[i].data.buf, y[i].data.buf, x[i].data.n)) return 0;
    return 1;
}

static void test_roundtrip_content(void) {
    const char *names[] = { "basic_zlib_f3.psarc", "lzma_f3.psarc", "flags0.psarc", "empty.psarc", "dup_path.psarc" };
    for (int k = 0; k < 5; k++) {
        psarc_t *a = NULL; CHECK(psarc_open(fx(names[k]), &a) == PSARC_OK);
        if (!a) continue;
        size_t n; snap *before = take(a, &n);
        const char *out = tp(names[k]);
        CHECK(psarc_save(a, out, NULL, NULL) == PSARC_OK);
        if (!ref_valid(out)) fprintf(stderr, "reference reader rejected %s\n", names[k]);
        CHECK(ref_valid(out));
        size_t n2; snap *after = take(a, &n2);                 /* handle now reads the rebuilt file */
        CHECK_EQ_U64(n, n2); CHECK(same(before, after, n));
        psarc_info i; psarc_get_info(a, &i); CHECK(!psarc_is_modified(a));
        release(before, n); release(after, n2); psarc_close(a);
    }
}

static void test_unmodified_rebuild_bytes(void) {
    const char *names[] = { "basic_zlib_f3.psarc", "lzma_f3.psarc", "flags0.psarc", "empty.psarc" };
    for (int k = 0; k < 4; k++) {
        psarc_t *a = NULL; CHECK(psarc_open(fx(names[k]), &a) == PSARC_OK);
        if (!a) continue;
        CHECK(psarc_save(a, tp("same.psarc"), NULL, NULL) == PSARC_OK);
        if (!files_equal(fx(names[k]), tp("same.psarc"))) fprintf(stderr, "not byte-identical: %s\n", names[k]);
        CHECK(files_equal(fx(names[k]), tp("same.psarc")));
        psarc_close(a);
    }
}

static void test_shared_preserved(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    CHECK(psarc_save(a, tp("shared.psarc"), NULL, NULL) == PSARC_OK);
    psarc_info i; psarc_get_info(a, &i); CHECK_EQ_U64(i.shared_entry_count, 2);
    psarc_close(a);
}

static void mkfile(const char *path, size_t n, int mode /*0 text,1 random*/, unsigned seed) {
    char *b = malloc(n + 1); unsigned x = seed * 2654435761u + 1;
    for (size_t i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; b[i] = mode ? (char)(x >> 24) : "psarc "[i % 6]; }
    spit(path, b, n); free(b);
}

static void test_new_archive_defaults(void) {
    char root[700]; snprintf(root, sizeof root, "%s/newroot", tmp); mkdir(root, 0777);
    char p[760];
    snprintf(p, sizeof p, "%s/small.txt", root); mkfile(p, 50, 0, 1);
    snprintf(p, sizeof p, "%s/movie.bik", root); mkfile(p, 3000, 0, 2);
    snprintf(p, sizeof p, "%s/big.txt", root); mkfile(p, 10000, 0, 3);
    psarc_create_options o; psarc_create_defaults(&o);
    CHECK(o.comp == PSARC_COMP_ZLIB && o.level == 9 && o.block_size == 65536 && o.flags == 3);
    psarc_t *a = NULL; CHECK(psarc_new(&o, &a) == PSARC_OK);
    if (!a) return;
    psarc_info i; psarc_get_info(a, &i); CHECK(!i.unverified);
    size_t added; CHECK(psarc_add_tree(a, "/", root, &added) == PSARC_OK); CHECK_EQ_U64(added, 3);
    CHECK(psarc_save(a, tp("new.psarc"), NULL, NULL) == PSARC_OK);
    CHECK(ref_valid(tp("new.psarc")));
    psarc_get_info(a, &i);
    CHECK(i.comp == PSARC_COMP_ZLIB && i.block_size == 65536 && i.flags == 3 && i.hash_rule.detected == 1);
    size_t idx; psarc_entry_info e;
    CHECK(psarc_find(a, "/small.txt", &idx, 1) == 1); psarc_entry_get(a, idx, &e); CHECK(e.store == PSARC_STORE_RAW);
    CHECK(psarc_find(a, "/movie.bik", &idx, 1) == 1); psarc_entry_get(a, idx, &e); CHECK(e.store == PSARC_STORE_RAW);
    CHECK(psarc_find(a, "/big.txt", &idx, 1) == 1); psarc_entry_get(a, idx, &e); CHECK(e.store == PSARC_STORE_COMPRESSED);
    psarc_close(a);
}

static void test_boundary_sizes(void) {
    char root[700]; snprintf(root, sizeof root, "%s/bound", tmp); mkdir(root, 0777);
    size_t sizes[] = { 0, 65536, 131072, 131073, 1 };
    char p[760];
    for (int k = 0; k < 5; k++) { snprintf(p, sizeof p, "%s/f%d_%zu.bin", root, k, sizes[k]); mkfile(p, sizes[k], k % 2, (unsigned)k + 10); }
    psarc_create_options o; psarc_create_defaults(&o);
    psarc_t *a = NULL; CHECK(psarc_new(&o, &a) == PSARC_OK);
    if (!a) return;
    CHECK(psarc_add_tree(a, "/", root, NULL) == PSARC_OK);
    size_t n; snap *before = take(a, &n);                    /* read from disk sources */
    CHECK(psarc_save(a, tp("bound.psarc"), NULL, NULL) == PSARC_OK);
    CHECK(ref_valid(tp("bound.psarc")));
    size_t n2; snap *after = take(a, &n2);
    CHECK_EQ_U64(n, 5); CHECK_EQ_U64(n2, 5); CHECK(same(before, after, n));
    for (size_t i = 0; i < n; i++) { psarc_entry_info e; psarc_entry_get(a, i, &e); size_t want; sscanf(strrchr(e.path, '_') + 1, "%zu", &want); CHECK_EQ_U64(e.size, want); }
    release(before, n); release(after, n2); psarc_close(a);
}

static void test_replace_then_save(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    spit(tp("r.txt"), "twelve bytes", 12);
    CHECK(psarc_replace(a, "/a.txt", tp("r.txt"), NULL) == PSARC_OK);
    CHECK(psarc_save(a, tp("rep.psarc"), NULL, NULL) == PSARC_OK);
    CHECK(ref_valid(tp("rep.psarc")));
    size_t la, lb; char *x = slurp(fx("basic_zlib_f3.psarc"), &la), *y = slurp(tp("rep.psarc"), &lb);
    CHECK_EQ_U64(lb, la + 6);                                /* a.txt: 6 raw bytes -> 12 raw bytes, nothing else moved */
    /* a.txt is the first data entry after the manifest: its stored bytes start at its TOC offset */
    size_t off = ((size_t)(uint8_t)x[32 + 30 + 25] << 32) | ((size_t)(uint8_t)x[32 + 30 + 26] << 24) | ((size_t)(uint8_t)x[32 + 30 + 27] << 16) | ((size_t)(uint8_t)x[32 + 30 + 28] << 8) | (uint8_t)x[32 + 30 + 29];
    /* layout is [manifest][a.txt 6 bytes][rest] -> [manifest][rest][a.txt 12 bytes]: replaced data is appended,
       and every other entry's stored blocks are byte-for-byte untouched, merely moved up by 6 */
    size_t rest = la - off - 6;
    CHECK(!memcmp(x + off + 6, y + off, rest));
    CHECK(!memcmp(y + off + rest, "twelve bytes", 12));
    free(x); free(y);
    /* mixed edit: add + remove + replace, then save */
    spit(tp("add.txt"), "added", 5);
    CHECK(psarc_add_file(a, "/added/x.txt", tp("add.txt")) == PSARC_OK);
    CHECK(psarc_remove(a, "/empty.txt", NULL) == PSARC_OK);
    CHECK(psarc_save(a, tp("mixed.psarc"), NULL, NULL) == PSARC_OK);
    CHECK(ref_valid(tp("mixed.psarc")));
    CHECK_EQ_U64(psarc_entry_count(a), 6);
    psarc_close(a);
}

typedef struct { int calls, cancel_at; uint64_t first, last, total; } cbst;
static int cancel_cb(uint64_t done, uint64_t total, const char *cur, void *ud) {
    cbst *c = ud; (void)cur; if (!c->calls) c->first = done; c->calls++; c->last = done; c->total = total;
    return c->cancel_at && c->calls >= c->cancel_at;
}

/* Number of leftover "*.tmp" files in dir. */
static int count_tmp_files(const char *dir) {
    int n = 0; DIR *d = opendir(dir); struct dirent *e;
    while (d && (e = readdir(d))) { size_t l = strlen(e->d_name); if (l > 4 && !strcmp(e->d_name + l - 4, ".tmp")) n++; }
    if (d) closedir(d);
    return n;
}

static void test_save_null_dest_in_place(void) {
    /* regression: saving in place with a NULL destination used a freed path string to reopen the file */
    copy_patched(fx("basic_zlib_f3.psarc"), tp("inplace.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("inplace.psarc"), &a) == PSARC_OK);
    if (!a) return;
    spit(tp("added.txt"), "added", 5);
    CHECK(psarc_add_file(a, "/added.txt", tp("added.txt")) == PSARC_OK);
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_OK);
    CHECK_EQ_U64(psarc_entry_count(a), 7);
    size_t idx; CHECK(psarc_find(a, "/added.txt", &idx, 1) == 1);
    mem m = read_idx(a, idx); CHECK(m.n == 5 && !memcmp(m.buf, "added", 5)); free(m.buf);
    CHECK(!psarc_is_modified(a));
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_OK);          /* the handle stays usable for a second save */
    CHECK(count_tmp_files(tmp) == 0);
    CHECK(ref_valid(tp("inplace.psarc")));
    psarc_close(a);
}

static void test_save_does_not_clobber_existing_tmp(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("keep.psarc"), 0, NULL, 0, 0);
    spit(tp("keep.psarc.tmp"), "KEEP", 4);
    psarc_t *a = NULL; CHECK(psarc_open(tp("keep.psarc"), &a) == PSARC_OK);
    if (!a) return;
    spit(tp("n.txt"), "n", 1); psarc_add_file(a, "/n.txt", tp("n.txt"));
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_OK);
    size_t n; char *b = slurp(tp("keep.psarc.tmp"), &n); CHECK(n == 4 && !memcmp(b, "KEEP", 4)); free(b);
    psarc_close(a);
    remove(tp("keep.psarc.tmp"));
}

static void test_save_keeps_file_mode(void) {
#ifndef _WIN32
    copy_patched(fx("basic_zlib_f3.psarc"), tp("mode.psarc"), 0, NULL, 0, 0);
    CHECK(chmod(tp("mode.psarc"), 0640) == 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("mode.psarc"), &a) == PSARC_OK);
    if (!a) return;
    spit(tp("m.txt"), "m", 1); psarc_add_file(a, "/m.txt", tp("m.txt"));
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_OK);
    struct stat st; CHECK(stat(tp("mode.psarc"), &st) == 0);
    CHECK((st.st_mode & 07777) == 0640);
    psarc_close(a);
#endif
}

static void test_failed_reopen_keeps_handle_usable(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("reopen.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("reopen.psarc"), &a) == PSARC_OK);
    if (!a) return;
    spit(tp("r1.txt"), "r", 1); psarc_add_file(a, "/r1.txt", tp("r1.txt"));
    psarc__test_fail_reopen = 1;                    /* the first reopen after the rename fails, the retry works */
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_OK);
    psarc__test_fail_reopen = 0;
    CHECK_EQ_U64(psarc_entry_count(a), 7);
    CHECK(psarc_find(a, "/r1.txt", NULL, 0) == 1);
    psarc_close(a);
}

/* Both reopen attempts fail after the rename: the file on disk is good, so the caller must be told to reload
   (PSARC_E_REOPEN), and the emptied handle must refuse a further save instead of dividing by zero. */
static void test_double_reopen_failure_is_reported(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("reopen2.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("reopen2.psarc"), &a) == PSARC_OK);
    if (!a) return;
    spit(tp("r2.txt"), "r", 1); psarc_add_file(a, "/r2.txt", tp("r2.txt"));
    psarc__test_fail_reopen = 2;
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_E_REOPEN);
    psarc__test_fail_reopen = 0;
    CHECK(psarc_save(a, NULL, NULL, NULL) != PSARC_OK);          /* must not crash */
    psarc_close(a);
    psarc_t *b = NULL; CHECK(psarc_open(tp("reopen2.psarc"), &b) == PSARC_OK);   /* the saved file is valid */
    if (b) { CHECK(psarc_find(b, "/r2.txt", NULL, 0) == 1); psarc_close(b); }
}

static void test_save_failure_atomic(void) {
    psarc_t *a = NULL; CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK);
    if (!a) return;
    spit(tp("r.txt"), "x", 1);
    psarc_replace(a, "/a.txt", tp("r.txt"), NULL);
    CHECK(psarc_save(a, "/nonexistent_dir_psarc/out.psarc", NULL, NULL) == PSARC_E_IO);
    
    psarc_close(a);
    /* cancel while overwriting the opened archive itself */
    copy_patched(fx("basic_zlib_f3.psarc"), tp("victim.psarc"), 0, NULL, 0, 0);
    CHECK(psarc_open(tp("victim.psarc"), &a) == PSARC_OK);
    psarc_replace(a, "/a.txt", tp("r.txt"), NULL);
    cbst st = { 0, 3, 0, 0, 0 };
    CHECK(psarc_save(a, tp("victim.psarc"), cancel_cb, &st) == PSARC_E_CANCELLED);
    CHECK(files_equal(fx("basic_zlib_f3.psarc"), tp("victim.psarc")));
    CHECK(count_tmp_files(tmp) == 0);                       /* the cancelled save left no temp file */
    CHECK(psarc_is_modified(a));                              /* edits are still pending */
    cbst ok = { 0, 0, 0, 0, 0 };
    CHECK(psarc_save(a, tp("victim.psarc"), cancel_cb, &ok) == PSARC_OK);   /* and a retry works */
    CHECK_EQ_U64(ok.first, 0); CHECK_EQ_U64(ok.last, ok.total); CHECK(ok.calls >= 5);
    CHECK(ref_valid(tp("victim.psarc")));
    psarc_close(a);
}

static void test_u40_encode_over_4gib(void) {
    uint8_t d[16]; memset(d, 0xAB, 16); uint8_t t[30];
    CHECK(psarc_encode_toc_entry(t, d, 7, 0x100000001ull, 0x100000002ull) == PSARC_OK);
    CHECK(!memcmp(t, d, 16));
    CHECK(t[16] == 0 && t[19] == 7);
    CHECK(t[20] == 1 && t[21] == 0 && t[22] == 0 && t[23] == 0 && t[24] == 1);   /* size  = 2^32 + 1 */
    CHECK(t[25] == 1 && t[26] == 0 && t[27] == 0 && t[28] == 0 && t[29] == 2);   /* offset = 2^32 + 2 */
    CHECK(psarc_encode_toc_entry(t, d, 0, 1, (uint64_t)1 << 40) == PSARC_E_UNSUPPORTED);
    CHECK(psarc_encode_toc_entry(t, d, 0, (uint64_t)1 << 40, 1) == PSARC_E_UNSUPPORTED);
}

static void test_lzma_create(void) {
    char root[700]; snprintf(root, sizeof root, "%s/lz", tmp); mkdir(root, 0777);
    char p[760]; snprintf(p, sizeof p, "%s/t.txt", root); mkfile(p, 200000, 0, 5);
    psarc_create_options o; psarc_create_defaults(&o); o.comp = PSARC_COMP_LZMA;
    psarc_t *a = NULL; CHECK(psarc_new(&o, &a) == PSARC_OK);
    if (!a) return;
    psarc_info i; psarc_get_info(a, &i); CHECK(i.unverified);
    CHECK(psarc_add_tree(a, "/", root, NULL) == PSARC_OK);
    size_t n; snap *b = take(a, &n);
    CHECK(psarc_save(a, tp("lz.psarc"), NULL, NULL) == PSARC_OK);
    CHECK(ref_valid(tp("lz.psarc")));
    size_t n2; snap *c = take(a, &n2); CHECK(same(b, c, n));
    release(b, n); release(c, n2); psarc_close(a);
}

static void test_unverified_flag(void) {
    psarc_create_options o; psarc_create_defaults(&o); o.flags = 0;
    psarc_t *a = NULL; psarc_info i;
    CHECK(psarc_new(&o, &a) == PSARC_OK); if (a) { psarc_get_info(a, &i); CHECK(i.unverified); psarc_close(a); }
    psarc_create_defaults(&o); o.block_size = 131072;
    CHECK(psarc_new(&o, &a) == PSARC_OK); if (a) { psarc_get_info(a, &i); CHECK(i.unverified); psarc_close(a); }
    psarc_create_defaults(&o); o.flags = 9;
    CHECK(psarc_new(&o, &a) == PSARC_E_ARG);
    psarc_create_defaults(&o); o.block_size = 0;
    CHECK(psarc_new(&o, &a) == PSARC_E_ARG);
    CHECK(psarc_open(fx("basic_zlib_f3.psarc"), &a) == PSARC_OK); psarc_get_info(a, &i); CHECK(!i.unverified); psarc_close(a);
    CHECK(psarc_open(fx("flags0.psarc"), &a) == PSARC_OK); psarc_get_info(a, &i); CHECK(i.unverified); psarc_close(a);
}

static void test_real_sample_rebuild(void) {
    const char *s = getenv("PSARC_SAMPLE");
    if (!s) return;
    psarc_t *a = NULL; CHECK(psarc_open(s, &a) == PSARC_OK);
    if (!a) return;
    CHECK(psarc_save(a, tp("sample.psarc"), NULL, NULL) == PSARC_OK);
    CHECK(ref_valid(tp("sample.psarc")));
    fprintf(stderr, "real sample rebuild byte-identical: %s\n", files_equal(s, tp("sample.psarc")) ? "yes" : "no");
    psarc_close(a);
}

static void test_new_default_version_is_1_4(void) {
    psarc_create_options o; psarc_create_defaults(&o);
    CHECK(o.version_major == 1 && o.version_minor == 4);
    psarc_t *a = NULL; CHECK(psarc_new(&o, &a) == PSARC_OK);
    psarc_info i; psarc_get_info(a, &i);
    CHECK(i.version_major == 1 && i.version_minor == 4 && !i.unverified);
    psarc_close(a);
}

static void test_new_version_roundtrip(void) {
    char f[760]; snprintf(f, sizeof f, "%s", tp("v13.txt")); mkfile(f, 200, 0, 5);
    psarc_create_options o; psarc_create_defaults(&o); o.version_minor = 3;
    psarc_t *a = NULL; CHECK(psarc_new(&o, &a) == PSARC_OK);
    psarc_info i; psarc_get_info(a, &i); CHECK(i.unverified);              /* anything but 1.4 is unverified */
    CHECK(psarc_add_file(a, "/v13.txt", f) == PSARC_OK);
    CHECK(psarc_save(a, tp("v13.psarc"), NULL, NULL) == PSARC_OK);
    psarc_close(a);
    size_t n; unsigned char *h = (unsigned char *)slurp(tp("v13.psarc"), &n);
    CHECK(n > 8 && h[4] == 0 && h[5] == 1 && h[6] == 0 && h[7] == 3);       /* header bytes 4..8 = 0001 0003 */
    free(h);
    CHECK(psarc_open(tp("v13.psarc"), &a) == PSARC_OK);
    psarc_get_info(a, &i); CHECK(i.version_major == 1 && i.version_minor == 3 && i.unverified);
    psarc_close(a);
    CHECK(ref_valid(tp("v13.psarc")));
}

static void test_new_bad_major_rejected(void) {
    psarc_create_options o; psarc_create_defaults(&o); o.version_major = 2; o.version_minor = 0;
    psarc_t *a = NULL; CHECK(psarc_new(&o, &a) == PSARC_E_ARG); CHECK(a == NULL);
    o.version_major = 0; CHECK(psarc_new(&o, &a) == PSARC_E_ARG);
}

static void test_edit_keeps_original_version(void) {
    char f[760]; snprintf(f, sizeof f, "%s", tp("add.txt")); mkfile(f, 100, 0, 6);
    copy_patched(fx("basic_zlib_f3.psarc"), tp("keep.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("keep.psarc"), &a) == PSARC_OK);
    CHECK(psarc_add_file(a, "/add.txt", f) == PSARC_OK);
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_OK);
    psarc_info i; psarc_get_info(a, &i); CHECK(i.version_major == 1 && i.version_minor == 4);
    psarc_close(a);
    CHECK(psarc_open(tp("keep.psarc"), &a) == PSARC_OK);
    psarc_get_info(a, &i); CHECK(i.version_major == 1 && i.version_minor == 4);
    psarc_close(a);
}

static void test_lzma_roundtrip_small_dictionary(void) {
    uint8_t in[4000], out[8000], back[4000];
    for (size_t i = 0; i < sizeof in; i++) in[i] = (uint8_t)("PSARC lzma block "[i % 17]);
    size_t n = 0;
    CHECK(codec_encode_block(PSARC_COMP_LZMA, 9, in, sizeof in, out, sizeof out, &n) == PSARC_OK);
    CHECK(n != SIZE_MAX && n > 13);
    uint32_t dict = (uint32_t)out[1] | (uint32_t)out[2] << 8 | (uint32_t)out[3] << 16 | (uint32_t)out[4] << 24;   /* .lzma header: props, dict size LE */
    CHECK(dict <= 4096);                         /* dictionary never larger than the block (min 4 KiB) */
    CHECK(codec_decode_block(PSARC_COMP_LZMA, out, n, back, sizeof back) == PSARC_OK);
    CHECK(!memcmp(in, back, sizeof in));
}

static void test_lzma_decoder_memlimit(void) {
    uint8_t blk[40] = { 0x5D, 0, 0, 0, 0x40, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };   /* 1 GiB dictionary, unknown size */
    uint8_t out[100];
    CHECK(codec_decode_block(PSARC_COMP_LZMA, blk, sizeof blk, out, sizeof out) == PSARC_E_FORMAT);
}

int main(void) {
    tmp = make_tmpdir("writer");
    RUN(test_u40_encode_over_4gib); RUN(test_unverified_flag); RUN(test_roundtrip_content);
    RUN(test_unmodified_rebuild_bytes); RUN(test_shared_preserved); RUN(test_new_archive_defaults);
    RUN(test_boundary_sizes); RUN(test_replace_then_save); RUN(test_save_failure_atomic);
    RUN(test_save_null_dest_in_place); RUN(test_save_does_not_clobber_existing_tmp); RUN(test_save_keeps_file_mode); RUN(test_failed_reopen_keeps_handle_usable); RUN(test_double_reopen_failure_is_reported); RUN(test_lzma_create); RUN(test_real_sample_rebuild);
    RUN(test_lzma_roundtrip_small_dictionary); RUN(test_lzma_decoder_memlimit);
    RUN(test_new_default_version_is_1_4); RUN(test_new_version_roundtrip); RUN(test_new_bad_major_rejected); RUN(test_edit_keeps_original_version);
    rm_rf(tmp);
    return TEST_RESULT();
}
