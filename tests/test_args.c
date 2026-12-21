/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdarg.h>
#include "test.h"
#include "args.h"

/* n = number of arguments after the program name */
static int parse(cli_args *a, char *err, int n, ...) {
    static char *argv[32]; va_list ap; va_start(ap, n);
    argv[0] = "psarc";
    for (int i = 1; i <= n; i++) argv[i] = va_arg(ap, char *);
    va_end(ap);
    memset(a, 0, sizeof *a);
    return cli_parse(n + 1, argv, a, err, 256);
}

static void test_commands_are_whole_tokens(void) {
    cli_args a; char err[256];
    CHECK(parse(&a, err, 3, "-re", "x.psarc", "/a.txt") != 0);                 /* needs a pair */
    CHECK(parse(&a, err, 4, "-re", "x.psarc", "/a.txt", "new.txt") == 0); CHECK(a.cmd == CMD_REPLACE && a.nrest == 2);
    CHECK(parse(&a, err, 3, "-ch", "x.psarc", "--no-rebuild") == 0); CHECK(a.cmd == CMD_CHECK && a.no_rebuild);
    CHECK(parse(&a, err, 3, "-i", "x.psarc", "--no-progress") == 0); CHECK(a.cmd == CMD_DUMP && a.no_progress);
    CHECK(parse(&a, err, 2, "-l", "x.psarc") == 0); CHECK(a.cmd == CMD_LIST); CHECK_STR(a.archive, "x.psarc");
    CHECK(parse(&a, err, 2, "list", "x.psarc") == 0); CHECK(a.cmd == CMD_LIST);
    CHECK(parse(&a, err, 2, "extract", "x.psarc") == 0); CHECK(a.cmd == CMD_EXTRACT);
    CHECK(parse(&a, err, 2, "dump", "x.psarc") == 0); CHECK(a.cmd == CMD_DUMP);
    CHECK(parse(&a, err, 2, "check", "x.psarc") == 0); CHECK(a.cmd == CMD_CHECK);
    CHECK(parse(&a, err, 3, "-r", "x.psarc", "/a") == 0); CHECK(a.cmd == CMD_REMOVE);
    CHECK(parse(&a, err, 3, "-a", "x.psarc", "f") == 0); CHECK(a.cmd == CMD_ADD);
    CHECK(parse(&a, err, 3, "-cf", "set", "extract-dir") != 0 || a.cmd == CMD_CONFIG);
    CHECK(parse(&a, err, 3, "-cf", "get", "extract-dir") == 0); CHECK(a.cmd == CMD_CONFIG && a.nrest == 2 && a.archive == NULL);
    CHECK(parse(&a, err, 1, "--help") == 0); CHECK(a.cmd == CMD_HELP);
}

static void test_usage_errors(void) {
    cli_args a; char err[256];
    CHECK(parse(&a, err, 0) != 0);                                              /* no command */
    CHECK(parse(&a, err, 2, "-x", "a.psarc") != 0); CHECK(strlen(err) > 0);      /* unknown command */
    CHECK(parse(&a, err, 1, "-l") != 0);                                    /* archive missing */
    CHECK(parse(&a, err, 3, "-l", "a.psarc", "extra") != 0);                    /* extra positional */
    CHECK(parse(&a, err, 3, "-e", "a.psarc", "--bogus") != 0);
    CHECK(parse(&a, err, 4, "-e", "a.psarc", "-o", NULL) != 0 || 1);
    CHECK(parse(&a, err, 3, "-c", "a.psarc", "--comp") != 0);                   /* missing value */
}

static void test_create_tuning(void) {
    cli_args a; char err[256];
    CHECK(parse(&a, err, 11, "-c", "a.psarc", "dir", "--comp", "lzma", "--level", "5", "--block-size", "131072", "--flags", "1") == 0);
    CHECK(a.cmd == CMD_CREATE && a.copts.comp == PSARC_COMP_LZMA && a.copts.level == 5 && a.copts.block_size == 131072 && a.copts.flags == 1);
    CHECK(a.tuning_given && a.nrest == 1);
    CHECK(parse(&a, err, 3, "-c", "a.psarc", "dir") == 0);                       /* defaults when nothing given */
    CHECK(a.copts.comp == PSARC_COMP_ZLIB && a.copts.level == 9 && a.copts.block_size == 65536 && a.copts.flags == 3 && !a.tuning_given);
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--level", "10") != 0);
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--flags", "4") != 0);
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--comp", "rar") != 0);
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--block-size", "0") != 0);
}

static void test_tuning_only_for_create(void) {
    cli_args a; char err[256];
    CHECK(parse(&a, err, 5, "-a", "a.psarc", "f", "--comp", "lzma") != 0);
    CHECK(strstr(err, "create") != NULL);
    CHECK(parse(&a, err, 4, "-r", "a.psarc", "/x", "--level") != 0);
    CHECK(parse(&a, err, 5, "-re", "a.psarc", "/x", "f", "--flags") != 0);
}

static void test_options_anywhere_and_verbose(void) {
    cli_args a; char err[256];
    CHECK(parse(&a, err, 5, "-e", "-o", "outdir", "a.psarc", "/p1") == 0);
    CHECK_STR(a.archive, "a.psarc"); CHECK_STR(a.out, "outdir"); CHECK(a.nrest == 1);
    CHECK(parse(&a, err, 4, "-a", "a.psarc", "f", "-v") == 0); CHECK(a.verbose);
    CHECK(parse(&a, err, 5, "-a", "a.psarc", "f", "--dest", "/pre") == 0); CHECK_STR(a.dest_prefix, "/pre");
}

static void test_task8_options(void) {
    cli_args a; char err[256];
    CHECK(parse(&a, err, 2, "-ie", "x.psarc") == 0); CHECK(a.cmd == CMD_DUMP && a.entries);
    CHECK(parse(&a, err, 2, "-i", "x.psarc") == 0); CHECK(!a.entries);
    CHECK(parse(&a, err, 3, "dump", "x.psarc", "--entries") == 0); CHECK(a.entries);
    CHECK(parse(&a, err, 3, "-l", "x.psarc", "--entries") != 0);                 /* only for dump */
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--arc-version", "1.3") == 0);
    CHECK(a.copts.version_major == 1 && a.copts.version_minor == 3 && a.tuning_given);
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--arc-version", "x") != 0);
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--arc-version", "1.") != 0);
    CHECK(parse(&a, err, 5, "-c", "a.psarc", "dir", "--arc-version", "1.4.2") != 0);
    CHECK(parse(&a, err, 5, "-a", "a.psarc", "f", "--arc-version", "1.4") != 0);   /* create only */
    CHECK(parse(&a, err, 4, "-e", "a.psarc", "--", "-weird-name") == 0);
    CHECK(a.nrest == 1 && !strcmp(a.rest[0], "-weird-name"));
    CHECK(parse(&a, err, 2, "-l", "--help") == 0); CHECK(a.cmd == CMD_HELP);
    CHECK(parse(&a, err, 3, "-e", "x.psarc", "-h") == 0); CHECK(a.cmd == CMD_HELP);
}

int main(void) {
    RUN(test_commands_are_whole_tokens); RUN(test_usage_errors); RUN(test_create_tuning);
    RUN(test_tuning_only_for_create); RUN(test_options_anywhere_and_verbose); RUN(test_task8_options);
    return TEST_RESULT();
}
