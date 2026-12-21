/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "test.h"
#include "md5.h"
#include "pio.h"
#include "be.h"
#include "psarc/psarc.h"
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>

static void hexs(const uint8_t d[16], char out[33]) {
    for (int i = 0; i < 16; i++) sprintf(out + 2 * i, "%02x", d[i]);
}

static void test_md5_vectors(void) {
    uint8_t d[16]; char h[33];
    psarc_md5("", 0, d); hexs(d, h); CHECK_STR(h, "d41d8cd98f00b204e9800998ecf8427e");
    psarc_md5("abc", 3, d); hexs(d, h); CHECK_STR(h, "900150983cd24fb0d6963f7d28e17f72");
    char *m = malloc(1000000); memset(m, 'a', 1000000);
    psarc_md5(m, 1000000, d); hexs(d, h); CHECK_STR(h, "7707d6ae4e027c70eea2a935c2296f21");
    free(m);
}

static void test_u40_roundtrip(void) {
    uint64_t vals[] = {0, 0xFFFFFFFFull, 0x100000001ull, 0xFFFFFFFFFFull};
    for (size_t i = 0; i < 4; i++) {
        uint8_t b[5]; be_put_u40(b, vals[i]); CHECK_EQ_U64(be_get_u40(b), vals[i]);
    }
    uint8_t b[5]; be_put_u40(b, 0x100000001ull);
    CHECK(b[0] == 1 && b[1] == 0 && b[2] == 0 && b[3] == 0 && b[4] == 1);
}

static void test_md5_incremental(void) {
    const char *msg = "The quick brown fox jumps over the lazy dog";   /* 43 bytes */
    uint8_t whole[16], inc[16]; char h1[33], h2[33];
    psarc_md5(msg, strlen(msg), whole);
    size_t chunks[] = { 1, 2, 3, 7, 13, 17 };
    for (size_t c = 0; c < 6; c++) {
        psarc_md5_ctx ctx; psarc_md5_init(&ctx);
        for (size_t off = 0; off < strlen(msg); off += chunks[c]) {
            size_t n = strlen(msg) - off < chunks[c] ? strlen(msg) - off : chunks[c];
            psarc_md5_update(&ctx, msg + off, n);
        }
        psarc_md5_final(&ctx, inc); hexs(whole, h1); hexs(inc, h2); CHECK_STR(h1, h2);
    }
    CHECK_STR(h1, "9e107d9d372bb6826bd81d3542a419d6");
    /* a message that straddles the 55/56/64-byte padding boundaries */
    for (size_t len = 54; len <= 66; len++) {
        char *m = malloc(len); memset(m, 'x', len);
        psarc_md5_ctx ctx; psarc_md5_init(&ctx); psarc_md5_update(&ctx, m, len / 2); psarc_md5_update(&ctx, m + len / 2, len - len / 2);
        psarc_md5_final(&ctx, inc); psarc_md5(m, len, whole); hexs(whole, h1); hexs(inc, h2); CHECK_STR(h1, h2); free(m);
    }
}

static char tmpdir[256];
static void mk_tmp(void) { snprintf(tmpdir, sizeof tmpdir, "%s/psarc_t_basics_XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp"); if (!mkdtemp(tmpdir)) { perror("mkdtemp"); exit(1);} }

static void test_io_large_offset(void) {
    char p[300]; snprintf(p, sizeof p, "%s/sparse.bin", tmpdir);
    FILE *f = fopen(p, "wb"); if (!f) SKIP("cannot create file");
    if (fseeko(f, (off_t)5 * 1024 * 1024 * 1024, SEEK_SET) != 0) { fclose(f); SKIP("no large file support"); }
    fputc(0x5A, f); fclose(f);
    pio *io = NULL; CHECK(pio_open(p, "rb", &io) == PSARC_OK);
    if (!io) return;
    CHECK_EQ_U64(pio_size(io), (uint64_t)5 * 1024 * 1024 * 1024 + 1);
    uint8_t b = 0; CHECK(pio_read_at(io, (uint64_t)5 * 1024 * 1024 * 1024, &b, 1) == PSARC_OK);
    CHECK(b == 0x5A);
    CHECK(pio_read_at(io, (uint64_t)5 * 1024 * 1024 * 1024 + 1, &b, 1) != PSARC_OK); /* past EOF */
    pio_close(io); remove(p);
}

static void test_replace_file(void) {
    char a[300], b[300]; snprintf(a, sizeof a, "%s/a.tmp", tmpdir); snprintf(b, sizeof b, "%s/b.dat", tmpdir);
    FILE *f = fopen(a, "wb"); fputs("new", f); fclose(f);
    f = fopen(b, "wb"); fputs("old-content", f); fclose(f);
    CHECK(pio_replace_file(a, b) == PSARC_OK);
    f = fopen(b, "rb"); char buf[16] = {0}; size_t n = fread(buf, 1, 15, f); fclose(f);
    CHECK(n == 3 && !strcmp(buf, "new"));
    CHECK(access(a, F_OK) != 0);
    remove(b);
}

static void test_error_message(void) {
    pio *io = NULL;
    CHECK(pio_open("/nonexistent/dir/x", "rb", &io) == PSARC_E_IO);
    CHECK(strlen(psarc_last_message()) > 0);
    CHECK(strlen(psarc_strerror(PSARC_E_FORMAT)) > 0);
}

static int count_cb(const char *rel, const char *full, void *ud) { (void)rel; (void)full; (*(int *)ud)++; return 0; }

static void test_walk_deep_path(void) {
    char path[2600]; int n = snprintf(path, sizeof path, "%s/deep", tmpdir);
    CHECK(mkdir(path, 0777) == 0);
    for (int i = 0; n < 1600; i++) {                       /* a tree whose full path is well past 1024 bytes */
        int before = n;
        n += snprintf(path + n, sizeof path - (size_t)n, "/seg%04d_padpadpadpadpadpadpadpadpadpad", i);
        if (mkdir(path, 0777) != 0) {
            /* BSD and macOS cap paths at 1024 bytes: stop at the OS limit, the walk is still checked below */
            CHECK(errno == ENAMETOOLONG);
            path[before] = 0; n = before; break;
        }
    }
    snprintf(path + n, sizeof path - (size_t)n, "/leaf.txt");
    FILE *f = fopen(path, "wb");
    if (!f && errno == ENAMETOOLONG) {                    /* no room for the leaf at the OS limit: put it one level up */
        path[n] = 0; rmdir(path);
        while (n > 0 && path[n - 1] != '/') n--;
        n--; snprintf(path + n, sizeof path - (size_t)n, "/leaf.txt");
        f = fopen(path, "wb");
    }
    CHECK(f != NULL); if (f) { fputs("x", f); fclose(f); }
    int seen = 0;
    CHECK(pio_walk_files(tmpdir, count_cb, &seen) == PSARC_OK);
    CHECK(seen >= 1);
    /* leave no mess: remove the chain bottom-up */
    remove(path);
    while (n > (int)strlen(tmpdir) + 5) { path[n] = 0; rmdir(path); while (n > 0 && path[n - 1] != '/') n--; n--; }
    path[n] = 0; rmdir(path);
}

static void test_mkdirs_drive_prefix_logic(void) {
    CHECK_EQ_U64(pio_skip_root("C:/x/y"), 3);
    CHECK_EQ_U64(pio_skip_root("C:\\x\\y"), 3);
    CHECK_EQ_U64(pio_skip_root("c:rel"), 2);
    CHECK_EQ_U64(pio_skip_root("//server/share/dir"), 15);
    CHECK_EQ_U64(pio_skip_root("\\\\server\\share\\dir"), 15);
    CHECK_EQ_U64(pio_skip_root("//server/share"), 14);
    CHECK_EQ_U64(pio_skip_root("/usr/lib"), 1);
    CHECK_EQ_U64(pio_skip_root("rel/path"), 0);
    CHECK_EQ_U64(pio_skip_root("x"), 0);
    CHECK_EQ_U64(pio_skip_root(""), 0);
}

static void test_utf8_filename_roundtrip(void) {
    const char *name = "\xc3\xbcn\xc3\xaf-\xe6\x97\xa5\xe6\x9c\xac.txt";      /* ünï-日本.txt */
    char src[400], arc[64], out[400], dst[500];
    snprintf(src, sizeof src, "%s/%s", tmpdir, name); snprintf(arc, sizeof arc, "/%s", name);
    snprintf(out, sizeof out, "%s/utf8.psarc", tmpdir);
    FILE *f = pio_fopen(src, "wb"); CHECK(f != NULL); if (!f) return; fputs("utf8 payload", f); fclose(f);
    psarc_create_options o; psarc_create_defaults(&o);
    psarc_t *a = NULL; CHECK(psarc_new(&o, &a) == PSARC_OK);
    CHECK(psarc_add_file(a, arc, src) == PSARC_OK);
    CHECK(psarc_save(a, out, NULL, NULL) == PSARC_OK);
    psarc_close(a);
    CHECK(psarc_open(out, &a) == PSARC_OK);
    snprintf(dst, sizeof dst, "%s/utf8_out", tmpdir);
    CHECK(psarc_extract_all(a, dst, NULL, NULL) == PSARC_OK);
    psarc_close(a);
    snprintf(dst, sizeof dst, "%s/utf8_out/%s", tmpdir, name);
    f = pio_fopen(dst, "rb"); CHECK(f != NULL);
    if (f) { char buf[32] = {0}; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); CHECK(n == 12 && !memcmp(buf, "utf8 payload", 12)); }
    pio_remove(dst); snprintf(dst, sizeof dst, "%s/utf8_out", tmpdir); rmdir(dst);
    pio_remove(src); pio_remove(out);
}

int main(void) {
    mk_tmp();
    RUN(test_md5_vectors); RUN(test_md5_incremental); RUN(test_u40_roundtrip); RUN(test_io_large_offset);
    RUN(test_replace_file); RUN(test_error_message);
    RUN(test_walk_deep_path); RUN(test_mkdirs_drive_prefix_logic); RUN(test_utf8_filename_roundtrip);
    rmdir(tmpdir);
    return TEST_RESULT();
}
