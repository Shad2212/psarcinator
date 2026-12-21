/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "test.h"
#include "progress.h"

static void test_format_line(void) {
    char b[256];
    cli_progress_format(b, sizeof b, 0, 100, "f", 80);
    CHECK(strstr(b, "[--------------------]") != NULL); CHECK(strstr(b, "  0%") != NULL);
    cli_progress_format(b, sizeof b, 50, 100, "f", 80);
    CHECK(strstr(b, "[##########----------]") != NULL); CHECK(strstr(b, " 50%") != NULL);
    cli_progress_format(b, sizeof b, 100, 100, "f", 80);
    CHECK(strstr(b, "[####################]") != NULL); CHECK(strstr(b, "100%") != NULL);
    cli_progress_format(b, sizeof b, 0, 0, "", 80);               /* total 0: no division by zero, reads as complete */
    CHECK(strstr(b, "100%") != NULL);
    cli_progress_format(b, sizeof b, 500, 100, "f", 80);          /* done > total is clamped */
    CHECK(strstr(b, "100%") != NULL);
}

static void test_format_size_units(void) {
    char b[256];
    cli_progress_format(b, sizeof b, (uint64_t)(1.2 * 1073741824.0), (uint64_t)(2.9 * 1073741824.0), "", 120);
    CHECK(strstr(b, "1.2 GiB / 2.9 GiB") != NULL);
    cli_progress_format(b, sizeof b, 512, 1024, "", 120);
    CHECK(strstr(b, "512 B / 1.0 KiB") != NULL);
    cli_progress_format(b, sizeof b, 3 * 1048576, 5 * 1048576, "", 120);
    CHECK(strstr(b, "3.0 MiB / 5.0 MiB") != NULL);
}

static void test_format_truncates_path(void) {
    char b[512];
    const char *p = "/some/very/long/directory/structure/that/goes/on/and/on/file_name.bin";
    cli_progress_format(b, sizeof b, 1, 2, p, 70);
    CHECK(strlen(b) <= 70 + 2);                                    /* the ellipsis is one column but three bytes */
    size_t l = strlen(b); CHECK(l >= 13 && !strcmp(b + l - 13, "file_name.bin"));
    CHECK(strstr(b, "\xe2\x80\xa6") != NULL);
    cli_progress_format(b, sizeof b, 1, 2, "/short.bin", 70);
    CHECK(strstr(b, "\xe2\x80\xa6") == NULL); CHECK(strstr(b, "/short.bin") != NULL);
}

static void test_format_small_buffer(void) {
    char b[8]; memset(b, 'Z', sizeof b);
    cli_progress_format(b, sizeof b, 50, 100, "/a/long/path/name.bin", 80);
    CHECK(memchr(b, 0, sizeof b) != NULL);                          /* always terminated, never overruns */
    char c[1] = { 'Z' }; cli_progress_format(c, 1, 1, 2, "x", 80); CHECK(c[0] == 0);
}

static void test_cb_disabled_prints_nothing(void) {
    FILE *f = tmpfile();
    cli_progress_set(0, 1, 80, f);                                  /* disabled by the user */
    for (int i = 0; i <= 10; i++) CHECK(cli_progress_cb((uint64_t)i, 10, "x", NULL) == 0);
    CHECK_EQ_U64(cli_progress_draw_count(), 0);
    cli_progress_set(1, 0, 80, f);                                  /* enabled but not a terminal */
    for (int i = 0; i <= 10; i++) CHECK(cli_progress_cb((uint64_t)i, 10, "x", NULL) == 0);
    CHECK_EQ_U64(cli_progress_draw_count(), 0);
    cli_progress_done();
    fseek(f, 0, SEEK_END); CHECK(ftell(f) == 0);
    fclose(f);
}

static void test_cb_draws_throttled_and_final(void) {
    FILE *f = tmpfile();
    cli_progress_set(1, 1, 80, f);
    for (int i = 0; i <= 1000; i++) cli_progress_cb((uint64_t)i, 1000, "file.bin", NULL);   /* tight loop: throttled */
    CHECK(cli_progress_draw_count() >= 2 && cli_progress_draw_count() < 200);                 /* first and final always draw */
    cli_progress_done();
    fflush(f); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = calloc((size_t)n + 1, 1); size_t rd = fread(buf, 1, (size_t)n, f); (void)rd;
    CHECK(strchr(buf, '\r') != NULL); CHECK(strstr(buf, "100%") != NULL);
    char *last_cr = strrchr(buf, '\r'); CHECK(last_cr && strspn(last_cr + 1, " ") == strlen(last_cr + 1));   /* cleared at the end */
    free(buf); fclose(f);
}

int main(void) {
    RUN(test_format_line); RUN(test_format_size_units); RUN(test_format_truncates_path);
    RUN(test_format_small_buffer); RUN(test_cb_disabled_prints_nothing); RUN(test_cb_draws_throttled_and_final);
    return TEST_RESULT();
}
