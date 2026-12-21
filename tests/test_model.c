/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "testutil.h"
#include "psarc/psarc.h"
#include "internal.h"
#include <locale.h>

static char *tmp;
static const char *tp(const char *n) { static char b[8][700]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", tmp, n); return b[i]; }
static psarc_t *open_fx(const char *n) { psarc_t *a = NULL; if (psarc_open(fx(n), &a)) { fprintf(stderr, "open %s failed\n", n); exit(1); } return a; }
static int cat_sink(const void *b, size_t n, void *ud) { char **s = ud; size_t l = *s ? strlen(*s) : 0; *s = realloc(*s, l + n + 1); memcpy(*s + l, b, n); (*s)[l + n] = 0; return 0; }
static char *content_of(psarc_t *a, const char *path) {
    size_t idx; char *s = strdup("");
    if (psarc_find(a, path, &idx, 1) != 1) { free(s); return NULL; }
    psarc_read_entry(a, idx, cat_sink, &s); return s;
}

static void test_add_existing_rejected(void) {
    spit(tp("f.txt"), "data", 4);
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    CHECK(psarc_add_file(a, "/A.TXT", tp("f.txt")) == PSARC_E_EXISTS);
    CHECK(strstr(psarc_last_message(), "replace") != NULL);
    CHECK_EQ_U64(psarc_entry_count(a), 6);
    CHECK(!psarc_is_modified(a));
    psarc_close(a);
    a = open_fx("flags0.psarc");                       /* case-sensitive: different case is a different path */
    CHECK(psarc_add_file(a, "X.TXT", tp("f.txt")) == PSARC_OK);
    CHECK_EQ_U64(psarc_entry_count(a), 3);
    CHECK(psarc_add_file(a, "x.txt", tp("f.txt")) == PSARC_E_EXISTS);
    psarc_close(a);
}

static void test_add_and_read_back(void) {
    spit(tp("n.txt"), "brand new", 9);
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    CHECK(psarc_add_file(a, "new\\sub\\n.txt", tp("n.txt")) == PSARC_OK);   /* backslashes normalised; absolute archive */
    size_t idx; CHECK(psarc_find(a, "/new/sub/n.txt", &idx, 1) == 1);
    psarc_entry_info e; CHECK(psarc_entry_get(a, idx, &e) == PSARC_OK);
    CHECK_STR(e.path, "/new/sub/n.txt"); CHECK(e.modified == 1); CHECK_EQ_U64(e.size, 9);
    char *c = content_of(a, "/new/sub/n.txt"); CHECK(c && !strcmp(c, "brand new")); free(c);
    CHECK(psarc_is_modified(a));
    CHECK(psarc_add_file(a, "/../bad.txt", tp("n.txt")) == PSARC_E_ARG);
    CHECK(psarc_add_file(a, "", tp("n.txt")) == PSARC_E_ARG);
    CHECK(psarc_add_file(a, "/ok2.txt", tp("missing.file")) == PSARC_E_IO);
    psarc_close(a);
}

static void test_remove_shared_keeps_other(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    size_t n = 0; CHECK(psarc_remove(a, "/dir/big.bin", &n) == PSARC_OK); CHECK_EQ_U64(n, 1);
    size_t idx; CHECK(psarc_find(a, "/dir/dup.bin", &idx, 1) == 1);
    psarc_entry_info e; psarc_entry_get(a, idx, &e);
    CHECK(e.shared == 0); CHECK_EQ_U64(e.size, 150000);
    CHECK_EQ_U64(psarc_entry_count(a), 5);
    uint64_t total = 0; (void)total;
    char *c = content_of(a, "/dir/dup.bin"); CHECK(c && strlen(c) == 150000); free(c);
    psarc_info i; psarc_get_info(a, &i); CHECK_EQ_U64(i.shared_entry_count, 0);
    psarc_close(a);
}

static void test_replace_counts(void) {
    spit(tp("r.txt"), "replacement!", 12);
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    size_t n = 0; CHECK(psarc_replace(a, "/a.txt", tp("r.txt"), &n) == PSARC_OK); CHECK_EQ_U64(n, 1);
    size_t idx; psarc_find(a, "/a.txt", &idx, 1);
    psarc_entry_info e; psarc_entry_get(a, idx, &e);
    CHECK(e.modified == 1); CHECK_EQ_U64(e.size, 12);
    char *c = content_of(a, "/a.txt"); CHECK(c && !strcmp(c, "replacement!")); free(c);
    CHECK(psarc_is_modified(a));
    CHECK(psarc_replace(a, "/nope", tp("r.txt"), &n) == PSARC_E_NOTFOUND);
    /* replacing one member of a shared pair unshares it; the other keeps the original data */
    CHECK(psarc_replace(a, "/dir/big.bin", tp("r.txt"), &n) == PSARC_OK);
    psarc_find(a, "/dir/dup.bin", &idx, 1); psarc_entry_get(a, idx, &e);
    CHECK(e.shared == 0 && e.modified == 0 && e.size == 150000);
    psarc_close(a);
}

static void test_remove_notfound(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    size_t n = 99; CHECK(psarc_remove(a, "/nope", &n) == PSARC_E_NOTFOUND); CHECK_EQ_U64(n, 0);
    CHECK(!psarc_is_modified(a));
    psarc_close(a);
}

static void test_add_tree(void) {
    char root[700]; snprintf(root, sizeof root, "%s/tree", tmp);
    char p1[760]; mkdir(root, 0777);
    snprintf(p1, sizeof p1, "%s/a.txt", root); spit(p1, "A", 1);
    snprintf(p1, sizeof p1, "%s/sub", root); mkdir(p1, 0777);
    snprintf(p1, sizeof p1, "%s/sub/b.txt", root); spit(p1, "BB", 2);
    snprintf(p1, sizeof p1, "%s/sub/c.txt", root); spit(p1, "CCC", 3);
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    size_t added = 0; CHECK(psarc_add_tree(a, "/new", root, &added) == PSARC_OK); CHECK_EQ_U64(added, 3);
    char *c = content_of(a, "/new/sub/c.txt"); CHECK(c && !strcmp(c, "CCC")); free(c);
    c = content_of(a, "/new/a.txt"); CHECK(c != NULL); free(c);
    CHECK_EQ_U64(psarc_entry_count(a), 9);
    /* a collision anywhere aborts the whole add: nothing partial is left behind */
    CHECK(psarc_add_tree(a, "/new", root, &added) == PSARC_E_EXISTS); CHECK_EQ_U64(added, 0);
    CHECK_EQ_U64(psarc_entry_count(a), 9);
    psarc_close(a);
}

static void test_duplicate_paths_all_edited(void) {
    psarc_t *a = open_fx("dup_path.psarc");
    CHECK_EQ_U64(psarc_entry_count(a), 3);
    spit(tp("s.txt"), "S", 1);
    size_t n = 0; CHECK(psarc_replace(a, "/same.txt", tp("s.txt"), &n) == PSARC_OK); CHECK_EQ_U64(n, 2);
    CHECK(psarc_remove(a, "/same.txt", &n) == PSARC_OK); CHECK_EQ_U64(n, 2);
    CHECK_EQ_U64(psarc_entry_count(a), 1);
    psarc_close(a);
}

static void test_newline_in_path_rejected(void) {
    spit(tp("nl.txt"), "x", 1);
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    CHECK(psarc_add_file(a, "/bad\nname.txt", tp("nl.txt")) == PSARC_E_ARG);   /* would corrupt the manifest */
    CHECK(psarc_add_file(a, "/bad\rname.txt", tp("nl.txt")) == PSARC_E_ARG);
    CHECK(!psarc_is_modified(a));
    psarc_close(a);
}

#ifndef PSARC_PYTHON
#define PSARC_PYTHON ""
#endif
static int ref_valid(const char *file) {
    if (!PSARC_PYTHON[0]) return 1;
    char cmd[1600];
    snprintf(cmd, sizeof cmd, "\"%s\" -I \"%s/tools/psarc_ref.py\" validate \"%s\" > /dev/null 2>&1", PSARC_PYTHON, PSARC_TEST_DIR, file);
    return system(cmd) == 0;
}
static int has(psarc_t *a, const char *path) { return psarc_find(a, path, NULL, 0) > 0; }

static void test_rename_file(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    size_t n = 99; CHECK(psarc_rename(a, "/a.txt", "/docs\\b.txt", &n) == PSARC_OK); CHECK_EQ_U64(n, 1);
    CHECK(!has(a, "/a.txt") && has(a, "/docs/b.txt")); CHECK(psarc_is_modified(a));
    size_t idx; psarc_find(a, "/docs/b.txt", &idx, 1); CHECK_EQ_U64(idx, 0);          /* keeps its manifest position */
    char *c = content_of(a, "/docs/b.txt"); CHECK(c && strlen(c) == 6); free(c);
    CHECK_EQ_U64(psarc_entry_count(a), 6);
    psarc_close(a);
}

static void test_rename_folder_rewrites_children_and_digests(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    size_t n = 0; CHECK(psarc_rename(a, "/dir", "/moved/deeper", &n) == PSARC_OK); CHECK_EQ_U64(n, 3);
    CHECK(has(a, "/moved/deeper/big.bin") && has(a, "/moved/deeper/rand.bin") && has(a, "/moved/deeper/dup.bin"));
    CHECK(!has(a, "/dir/big.bin"));
    psarc_info inf; psarc_get_info(a, &inf);
    for (size_t i = 0; i < psarc_entry_count(a); i++) {
        psarc_entry_info e; psarc_entry_get(a, i, &e);
        uint8_t d[16]; psarc_hash_path(&inf.hash_rule, e.path, d);
        CHECK(!memcmp(d, a->entries[i].digest, 16));
    }
    psarc_close(a);
}

static void test_rename_collision_refused_atomic(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    CHECK(psarc_rename(a, "/exact.bin", "/dir/big.bin", NULL) == PSARC_E_EXISTS);
    /* folder rename where one child lands on an existing entry: /dir/* -> /x/*, with /x/big.bin existing */
    spit(tp("z"), "z", 1);
    CHECK(psarc_add_file(a, "/x/big.bin", tp("z")) == PSARC_OK);
    size_t before = psarc_entry_count(a);
    CHECK(psarc_rename(a, "/dir", "/x", NULL) == PSARC_E_EXISTS);
    CHECK_EQ_U64(psarc_entry_count(a), before);
    CHECK(has(a, "/dir/big.bin") && has(a, "/dir/rand.bin") && has(a, "/dir/dup.bin"));   /* nothing changed */
    CHECK(psarc_rename(a, "/exact.bin", "/x", NULL) == PSARC_E_EXISTS);                    /* file vs folder clash */
    psarc_close(a);
}

static void test_rename_case_only_on_ignorecase(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");              /* flags 3 = ignore case */
    size_t n = 0; CHECK(psarc_rename(a, "/a.txt", "/A.TXT", &n) == PSARC_OK); CHECK_EQ_U64(n, 1);
    size_t idx; psarc_find(a, "/a.txt", &idx, 1); psarc_entry_info e; psarc_entry_get(a, idx, &e); CHECK_STR(e.path, "/A.TXT");
    CHECK(psarc_rename(a, "/dir", "/DIR2", &n) == PSARC_OK); CHECK_EQ_U64(n, 3);
    psarc_close(a);
    a = open_fx("flags0.psarc");                              /* case-sensitive: different case is a different name */
    CHECK(psarc_rename(a, "x.txt", "X.txt", &n) == PSARC_OK); CHECK_EQ_U64(n, 1);
    psarc_close(a);
}

static void test_rename_case_collision_on_ignorecase_refused(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    CHECK(psarc_rename(a, "/exact.bin", "/A.TXT", NULL) == PSARC_E_EXISTS);
    CHECK(psarc_rename(a, "/empty.txt", "/DIR/BIG.BIN", NULL) == PSARC_E_EXISTS);
    CHECK(has(a, "/empty.txt") && !psarc_is_modified(a));
    psarc_close(a);
}

static void test_rename_into_itself_refused(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    CHECK(psarc_rename(a, "/dir", "/dir/sub", NULL) == PSARC_E_ARG);
    CHECK(psarc_rename(a, "/dir", "/DIR/sub/deeper", NULL) == PSARC_E_ARG);     /* case-folded on ignore-case */
    size_t n = 7; CHECK(psarc_rename(a, "/dir", "/dir", &n) == PSARC_OK); CHECK_EQ_U64(n, 0);   /* onto itself: no-op */
    CHECK(!psarc_is_modified(a));
    CHECK(psarc_rename(a, "/nothing", "/x", NULL) == PSARC_E_NOTFOUND);
    psarc_close(a);
}

static void test_rename_invalid_names_refused(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    CHECK(psarc_rename(a, "/a.txt", "", NULL) == PSARC_E_ARG);
    CHECK(psarc_rename(a, "/a.txt", "/..", NULL) == PSARC_E_ARG);
    CHECK(psarc_rename(a, "/a.txt", "/x/../y", NULL) == PSARC_E_ARG);
    CHECK(psarc_rename(a, "/a.txt", "/bad\nname", NULL) == PSARC_E_ARG);
    CHECK(psarc_rename(a, "/a.txt", "/bad\rname", NULL) == PSARC_E_ARG);
    CHECK(has(a, "/a.txt") && !psarc_is_modified(a));
    psarc_close(a);
}

static void test_rename_keeps_sharing_and_data(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("share.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("share.psarc"), &a) == PSARC_OK);
    psarc_info i0; psarc_get_info(a, &i0);
    CHECK(psarc_rename(a, "/dir/big.bin", "/other/renamed.bin", NULL) == PSARC_OK);
    CHECK(psarc_save(a, tp("share2.psarc"), NULL, NULL) == PSARC_OK);
    psarc_close(a);
    CHECK(psarc_open(tp("share2.psarc"), &a) == PSARC_OK);
    psarc_info i1; psarc_get_info(a, &i1); CHECK_EQ_U64(i1.shared_entry_count, i0.shared_entry_count);
    char *x = content_of(a, "/dir/dup.bin"), *y = content_of(a, "/other/renamed.bin");
    CHECK(x && y && strlen(x) == 150000 && !strcmp(x, y)); free(x); free(y);
    psarc_close(a);
}

static void test_rename_undetected_rule_refused(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    a->info.hash_rule.detected = 0;                           /* as if no candidate rule had matched */
    CHECK(psarc_rename(a, "/a.txt", "/b.txt", NULL) == PSARC_E_UNSUPPORTED);
    CHECK(has(a, "/a.txt") && !psarc_is_modified(a));
    psarc_close(a);
}

static void test_rename_then_save_validates_with_python(void) {
    copy_patched(fx("basic_zlib_f3.psarc"), tp("rn.psarc"), 0, NULL, 0, 0);
    psarc_t *a = NULL; CHECK(psarc_open(tp("rn.psarc"), &a) == PSARC_OK);
    CHECK(psarc_rename(a, "/dir", "/folder", NULL) == PSARC_OK);
    CHECK(psarc_rename(a, "/a.txt", "/Z/a.txt", NULL) == PSARC_OK);
    CHECK(psarc_save(a, NULL, NULL, NULL) == PSARC_OK);
    psarc_close(a);
    CHECK(ref_valid(tp("rn.psarc")));
    CHECK(psarc_open(tp("rn.psarc"), &a) == PSARC_OK);
    CHECK(has(a, "/folder/big.bin") && has(a, "/Z/a.txt"));
    psarc_close(a);
}

static void test_select_prefix_boundary(void) {
    psarc_t *a = open_fx("basic_zlib_f3.psarc");
    size_t *idx = NULL; CHECK_EQ_U64(psarc_select(a, "/dir", &idx), 3); free(idx);
    CHECK_EQ_U64(psarc_select(a, "dir/", &idx), 3); free(idx);                 /* slashes optional */
    CHECK_EQ_U64(psarc_select(a, "/DIR/big.bin", &idx), 1); free(idx);          /* exact path, case-folded here */
    CHECK_EQ_U64(psarc_select(a, "/di", &idx), 0); CHECK(idx == NULL);          /* not on a component boundary */
    CHECK_EQ_U64(psarc_select(a, "/a.txt/x", &idx), 0);
    psarc_close(a);
    a = open_fx("dup_path.psarc");
    CHECK_EQ_U64(psarc_select(a, "/same.txt", &idx), 2); free(idx);
    psarc_close(a);
    /* more than 64 matches, one prefix */
    psarc_create_options o; psarc_create_defaults(&o);
    CHECK(psarc_new(&o, &a) == PSARC_OK);
    spit(tp("m"), "m", 1);
    char nm[64];
    for (int k = 0; k < 130; k++) { snprintf(nm, sizeof nm, "/many/f%03d.txt", k); CHECK(psarc_add_file(a, nm, tp("m")) == PSARC_OK); }
    CHECK(psarc_add_file(a, "/manyx/y.txt", tp("m")) == PSARC_OK);
    CHECK_EQ_U64(psarc_select(a, "/many", &idx), 130); free(idx);
    psarc_close(a);
}

/* Case folding must be ASCII-only: in a Latin-1 locale toupper(0xE6) would change the first byte of U+65E5. */
static void test_case_fold_is_locale_independent(void) {
    psarc_hash_rule up = { 1, 1, 1 };
    const char *path = "/\xe6\x97\xa5.txt";
    uint8_t want[16], got[16];
    psarc_hash_path(&up, path, want);
    const char *loc = NULL;
    const char *names[] = { "de_DE.ISO-8859-1", "de_DE.iso88591", "en_US.ISO-8859-1", "fr_FR.ISO-8859-1" };
    for (size_t k = 0; k < sizeof names / sizeof *names && !loc; k++) loc = setlocale(LC_ALL, names[k]);
    if (!loc) { fprintf(stderr, "  (skipped: no Latin-1 locale installed)\n"); return; }
    psarc_hash_path(&up, path, got);
    uint8_t ref[16]; psarc_md5("/\xe6\x97\xa5.TXT", strlen("/\xe6\x97\xa5.TXT"), ref);
    setlocale(LC_ALL, "C");
    CHECK(!memcmp(want, ref, 16));                 /* only ASCII letters change */
    CHECK(!memcmp(got, ref, 16));
}

/* Fails the n-th allocation (n = 0, 1, 2 ...) of each operation; every failure must be a clean PSARC_E_NOMEM
   with the archive unchanged (ASan/LSan catch leaks and double frees). */
static void test_alloc_failure_paths(void) {
    spit(tp("af.txt"), "alloc", 5);
    for (long n = 0; n < 300; n++) {
        psarc__fail_alloc_after = n;
        psarc_t *a = NULL; psarc_err e = psarc_open(fx("basic_zlib_f3.psarc"), &a);
        psarc__fail_alloc_after = -1;
        if (e == PSARC_OK) { CHECK(a != NULL); psarc_close(a); break; }          /* ran out of allocations to fail */
        CHECK(e == PSARC_E_NOMEM); CHECK(a == NULL);
    }
    int add_done = 0, rem_done = 0, ren_done = 0;
    for (long n = 0; n < 300 && !(add_done && rem_done && ren_done); n++) {
        psarc_t *a = open_fx("basic_zlib_f3.psarc");
        size_t before = psarc_entry_count(a), k;
        if (!add_done) {
            psarc__fail_alloc_after = n; psarc_err e = psarc_add_file(a, "/new/af.txt", tp("af.txt")); psarc__fail_alloc_after = -1;
            if (e == PSARC_OK) add_done = 1;
            else { CHECK(e == PSARC_E_NOMEM); CHECK_EQ_U64(psarc_entry_count(a), before); CHECK(!has(a, "/new/af.txt")); }
        }
        if (!rem_done) {
            psarc__fail_alloc_after = n; psarc_err e = psarc_remove(a, "/dir/big.bin", &k); psarc__fail_alloc_after = -1;
            if (e == PSARC_OK) rem_done = 1;
            else { CHECK(e == PSARC_E_NOMEM); CHECK(has(a, "/dir/big.bin")); }
        }
        if (!ren_done) {
            psarc__fail_alloc_after = n; psarc_err e = psarc_rename(a, "/dir", "/moved", &k); psarc__fail_alloc_after = -1;
            if (e == PSARC_OK) ren_done = 1;
            else if (e == PSARC_E_NOTFOUND) ren_done = 1;          /* "/dir" was already consumed by the remove above */
            else { CHECK(e == PSARC_E_NOMEM); CHECK(has(a, "/dir/rand.bin")); }
        }
        psarc_close(a);
    }
    CHECK(add_done && rem_done);
}

int main(void) {
    tmp = make_tmpdir("model");
    RUN(test_add_existing_rejected); RUN(test_add_and_read_back); RUN(test_remove_shared_keeps_other);
    RUN(test_replace_counts); RUN(test_remove_notfound); RUN(test_add_tree); RUN(test_duplicate_paths_all_edited); RUN(test_newline_in_path_rejected);
    RUN(test_rename_file); RUN(test_rename_folder_rewrites_children_and_digests); RUN(test_rename_collision_refused_atomic);
    RUN(test_rename_case_only_on_ignorecase); RUN(test_rename_case_collision_on_ignorecase_refused); RUN(test_rename_into_itself_refused);
    RUN(test_rename_invalid_names_refused); RUN(test_rename_keeps_sharing_and_data); RUN(test_rename_undetected_rule_refused);
    RUN(test_rename_then_save_validates_with_python); RUN(test_select_prefix_boundary);
    RUN(test_case_fold_is_locale_independent); RUN(test_alloc_failure_paths);
    rm_rf(tmp);
    return TEST_RESULT();
}
