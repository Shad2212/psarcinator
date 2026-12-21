/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "testutil.h"
#include "psarc/psarc.h"

static char *tmp;
static const char *tp(const char *n) { static char b[8][700]; static int i; i = (i + 1) % 8; snprintf(b[i], sizeof b[i], "%s/%s", tmp, n); return b[i]; }
static void use_cfg(const char *name) { setenv("PSARC_CONFIG", tp(name), 1); }

static void test_missing_file_is_empty(void) {
    use_cfg("nope/config.ini");
    psarc_settings s; memset(&s, 'x', sizeof s);
    CHECK(psarc_settings_load(&s) == PSARC_OK);
    CHECK_STR(s.extract_dir, ""); CHECK_STR(s.build_dir, "");
}

static void test_save_load_roundtrip(void) {
    use_cfg("sub/dir/config.ini");                       /* directories are created on save */
    psarc_settings s; memset(&s, 0, sizeof s);
    strcpy(s.extract_dir, "/data/my games/Motor\xc3\xbcStorm \xe6\x97\xa5\xe6\x9c\xac");
    strcpy(s.build_dir, "/builds out");
    CHECK(psarc_settings_save(&s) == PSARC_OK);
    psarc_settings t; CHECK(psarc_settings_load(&t) == PSARC_OK);
    CHECK_STR(t.extract_dir, s.extract_dir); CHECK_STR(t.build_dir, s.build_dir);
    strcpy(s.build_dir, "");                              /* unset keys are dropped */
    CHECK(psarc_settings_save(&s) == PSARC_OK);
    CHECK(psarc_settings_load(&t) == PSARC_OK); CHECK_STR(t.build_dir, "");
    strcpy(s.extract_dir, "bad\nvalue");
    CHECK(psarc_settings_save(&s) == PSARC_E_ARG);
}

static void test_ignores_unknown_keys_and_comments(void) {
    use_cfg("c2.ini");
    const char *txt = "# note\n; other\n\nfoo=bar\n  extract_dir =  /a b  \r\nbuild_dir=/x\nnoequals\n";
    spit(tp("c2.ini"), txt, strlen(txt));
    psarc_settings s; CHECK(psarc_settings_load(&s) == PSARC_OK);
    CHECK_STR(s.extract_dir, "/a b"); CHECK_STR(s.build_dir, "/x");
}

static void test_path_resolution_of_config_file(void) {
    char b[600];
    unsetenv("PSARC_CONFIG"); unsetenv("PSARCINATOR_CONFIG");
#if !defined(__APPLE__) && !defined(_WIN32)
    setenv("XDG_CONFIG_HOME", "/xdg", 1); setenv("HOME", "/home/u", 1);
    CHECK(psarc_settings_path(b, sizeof b) == PSARC_OK); CHECK_STR(b, "/xdg/psarcinator/config.ini");   /* the write path */
    unsetenv("XDG_CONFIG_HOME");
    CHECK(psarc_settings_path(b, sizeof b) == PSARC_OK); CHECK_STR(b, "/home/u/.config/psarcinator/config.ini");
#endif
    setenv("PSARC_CONFIG", "/explicit.ini", 1);
    CHECK(psarc_settings_path(b, sizeof b) == PSARC_OK); CHECK_STR(b, "/explicit.ini");
    CHECK(psarc_settings_path(b, 4) == PSARC_E_ARG);
}

static void test_extract_explicit_wins(void) {
    psarc_settings s; memset(&s, 0, sizeof s); strcpy(s.extract_dir, "/data/out");
    char b[600];
    CHECK(psarc_resolve_extract_dir(&s, "/g/ms3.psarc", "/tmp/x", b, sizeof b) == PSARC_OK); CHECK_STR(b, "/tmp/x");
}

static void test_extract_uses_default(void) {
    psarc_settings s; memset(&s, 0, sizeof s); strcpy(s.extract_dir, "/data/out");
    char b[600];
    CHECK(psarc_resolve_extract_dir(&s, "/games/ms3patchv0106.psarc", NULL, b, sizeof b) == PSARC_OK); CHECK_STR(b, "/data/out/ms3patchv0106");
    strcpy(s.extract_dir, "/data/out/");                   /* no doubled slash */
    CHECK(psarc_resolve_extract_dir(&s, "ms3.psarc", NULL, b, sizeof b) == PSARC_OK); CHECK_STR(b, "/data/out/ms3");
}

static void test_extract_fallback_cwd(void) {
    psarc_settings s; memset(&s, 0, sizeof s); char b[600];
    CHECK(psarc_resolve_extract_dir(&s, "/games/ms3patchv0106.psarc", NULL, b, sizeof b) == PSARC_OK); CHECK_STR(b, "./ms3patchv0106");
}

static void test_stem_edge_cases(void) {
    psarc_settings s; memset(&s, 0, sizeof s); char b[600];
    CHECK(psarc_resolve_extract_dir(&s, "a.tar.psarc", NULL, b, sizeof b) == PSARC_OK); CHECK_STR(b, "./a.tar");
    CHECK(psarc_resolve_extract_dir(&s, "/p/noext", NULL, b, sizeof b) == PSARC_OK); CHECK_STR(b, "./noext");
    CHECK(psarc_resolve_extract_dir(&s, "C:\\g\\x.psarc", NULL, b, sizeof b) == PSARC_OK); CHECK_STR(b, "./x");
    CHECK(psarc_resolve_extract_dir(&s, "/p/.hidden", NULL, b, sizeof b) == PSARC_OK); CHECK_STR(b, "./.hidden");
}

static void test_build_bare_name_goes_to_build_dir(void) {
    psarc_settings s; memset(&s, 0, sizeof s); strcpy(s.build_dir, "/builds"); char b[600];
    CHECK(psarc_resolve_build_path(&s, "out.psarc", b, sizeof b) == PSARC_OK); CHECK_STR(b, "/builds/out.psarc");
    strcpy(s.build_dir, "/builds/");
    CHECK(psarc_resolve_build_path(&s, "out.psarc", b, sizeof b) == PSARC_OK); CHECK_STR(b, "/builds/out.psarc");
}

static void test_build_with_dir_untouched(void) {
    psarc_settings s; memset(&s, 0, sizeof s); strcpy(s.build_dir, "/builds"); char b[600];
    CHECK(psarc_resolve_build_path(&s, "sub/out.psarc", b, sizeof b) == PSARC_OK); CHECK_STR(b, "sub/out.psarc");
    CHECK(psarc_resolve_build_path(&s, "/abs/out.psarc", b, sizeof b) == PSARC_OK); CHECK_STR(b, "/abs/out.psarc");
    CHECK(psarc_resolve_build_path(&s, ".\\w.psarc", b, sizeof b) == PSARC_OK); CHECK_STR(b, ".\\w.psarc");
}

static void test_build_unset_uses_cwd(void) {
    psarc_settings s; memset(&s, 0, sizeof s); char b[600];
    CHECK(psarc_resolve_build_path(&s, "out.psarc", b, sizeof b) == PSARC_OK); CHECK_STR(b, "out.psarc");
}

static void test_buffer_too_small(void) {
    psarc_settings s; memset(&s, 0, sizeof s); strcpy(s.extract_dir, "/data/out"); strcpy(s.build_dir, "/builds"); char b[8];
    CHECK(psarc_resolve_extract_dir(&s, "/g/long_archive_name.psarc", NULL, b, sizeof b) == PSARC_E_ARG);
    CHECK(psarc_resolve_extract_dir(&s, "/g/x.psarc", "/very/long/explicit/output", b, sizeof b) == PSARC_E_ARG);
    CHECK(psarc_resolve_build_path(&s, "long_output_name.psarc", b, sizeof b) == PSARC_E_ARG);
}

static void clear_env(void) { unsetenv("PSARC_CONFIG"); unsetenv("PSARCINATOR_CONFIG"); }

static void test_defaults(void) {
    psarc_settings s; memset(&s, 'x', sizeof s); psarc_settings_defaults(&s);
    CHECK_STR(s.extract_dir, ""); CHECK_STR(s.build_dir, "");
    CHECK(s.save_mode == PSARC_SAVE_IN_PLACE); CHECK(s.log_enabled == 1); CHECK(s.expand_levels == 2); CHECK(s.size_units == PSARC_UNITS_SI_BINARY);
    use_cfg("missing/none.ini");                                  /* an absent file loads as the defaults */
    psarc_settings t; memset(&t, 'x', sizeof t); CHECK(psarc_settings_load(&t) == PSARC_OK);
    CHECK(t.log_enabled == 1 && t.expand_levels == 2 && t.size_units == PSARC_UNITS_SI_BINARY);
}

static void test_all_keys_roundtrip(void) {
    use_cfg("all/config.ini");
    psarc_settings s; psarc_settings_defaults(&s);
    strcpy(s.extract_dir, "/e"); strcpy(s.build_dir, "/b");
    s.save_mode = PSARC_SAVE_BUILD_DIR; s.log_enabled = 0; s.expand_levels = -1; s.size_units = PSARC_UNITS_DECIMAL;
    CHECK(psarc_settings_save(&s) == PSARC_OK);
    psarc_settings t; CHECK(psarc_settings_load(&t) == PSARC_OK);
    CHECK_STR(t.extract_dir, "/e"); CHECK_STR(t.build_dir, "/b");
    CHECK(t.save_mode == PSARC_SAVE_BUILD_DIR); CHECK(t.log_enabled == 0); CHECK(t.expand_levels == -1); CHECK(t.size_units == PSARC_UNITS_DECIMAL);
    size_t n; char *txt = slurp(tp("all/config.ini"), &n);
    CHECK(strstr(txt, "save_mode=build_dir") && strstr(txt, "log_enabled=0") && strstr(txt, "expand_levels=-1") && strstr(txt, "size_units=decimal"));
    free(txt);
}

static void test_set_validates(void) {
    psarc_settings s; psarc_settings_defaults(&s); char b[64];
    CHECK(psarc_settings_set(&s, "expand_levels", "10") == PSARC_OK); CHECK(s.expand_levels == 10);
    CHECK(psarc_settings_set(&s, "expand-levels", "-1") == PSARC_OK); CHECK(s.expand_levels == -1);   /* hyphen spelling */
    CHECK(psarc_settings_set(&s, "expand_levels", "11") == PSARC_E_ARG);
    CHECK(psarc_settings_set(&s, "expand_levels", "-2") == PSARC_E_ARG);
    CHECK(psarc_settings_set(&s, "expand_levels", "two") == PSARC_E_ARG);
    CHECK(psarc_settings_set(&s, "size_units", "iec") == PSARC_OK); CHECK(s.size_units == PSARC_UNITS_IEC);
    CHECK(psarc_settings_set(&s, "size-units", "si_binary") == PSARC_OK);
    CHECK(psarc_settings_set(&s, "size_units", "furlongs") == PSARC_E_ARG);
    CHECK(psarc_settings_set(&s, "save_mode", "build_dir") == PSARC_OK); CHECK(s.save_mode == PSARC_SAVE_BUILD_DIR);
    CHECK(psarc_settings_set(&s, "save_mode", "sideways") == PSARC_E_ARG);
    CHECK(psarc_settings_set(&s, "log_enabled", "0") == PSARC_OK); CHECK(s.log_enabled == 0);
    CHECK(psarc_settings_set(&s, "log_enabled", "2") == PSARC_E_ARG);
    CHECK(psarc_settings_set(&s, "extract_dir", "bad\nvalue") == PSARC_E_ARG);
    CHECK(psarc_settings_set(&s, "nonsense", "1") == PSARC_E_ARG);
    CHECK(psarc_settings_get(&s, "size-units", b, sizeof b) == PSARC_OK); CHECK_STR(b, "si_binary");
    CHECK(psarc_settings_get(&s, "expand_levels", b, sizeof b) == PSARC_OK); CHECK_STR(b, "-1");
    CHECK(psarc_settings_get(&s, "log_enabled", b, sizeof b) == PSARC_OK); CHECK_STR(b, "0");
    CHECK(psarc_settings_get(&s, "nonsense", b, sizeof b) == PSARC_E_ARG);
    CHECK(psarc_settings_unset(&s, "expand_levels") == PSARC_OK); CHECK(s.expand_levels == 2);   /* unset = default */
    CHECK(psarc_settings_unset(&s, "build_dir") == PSARC_OK);
}

static void test_old_config_fallback(void) {
#if !defined(__APPLE__) && !defined(_WIN32)
    clear_env();
    setenv("XDG_CONFIG_HOME", tp("xdg"), 1);
    const char *old = "extract_dir=/old/ex\nbuild_dir=/old/bd\n";
    char oldp[700]; snprintf(oldp, sizeof oldp, "%s/psarc/config.ini", tp("xdg"));
    char mk[800]; snprintf(mk, sizeof mk, "mkdir -p '%s/psarc'", tp("xdg")); CHECK(system(mk) == 0);
    spit(oldp, old, strlen(old));
    psarc_settings s; CHECK(psarc_settings_load(&s) == PSARC_OK);           /* old file is read when the new one is absent */
    CHECK_STR(s.extract_dir, "/old/ex"); CHECK_STR(s.build_dir, "/old/bd");
    strcpy(s.extract_dir, "/changed");
    CHECK(psarc_settings_save(&s) == PSARC_OK);
    char newp[700]; snprintf(newp, sizeof newp, "%s/psarcinator/config.ini", tp("xdg"));
    psarc_settings t; CHECK(psarc_settings_load(&t) == PSARC_OK);
    CHECK_STR(t.extract_dir, "/changed"); CHECK_STR(t.build_dir, "/old/bd");   /* old keys carried over */
    CHECK(access(newp, F_OK) == 0);
    size_t n; char *after = slurp(oldp, &n); CHECK(n == strlen(old) && !memcmp(after, old, n)); free(after);   /* old file untouched */
    unsetenv("XDG_CONFIG_HOME");
#endif
}

static void test_env_order(void) {
    clear_env();
    spit(tp("new.ini"), "extract_dir=/from_new\n", 22); spit(tp("old.ini"), "extract_dir=/from_old\n", 22);
    setenv("PSARC_CONFIG", tp("old.ini"), 1);
    psarc_settings s; CHECK(psarc_settings_load(&s) == PSARC_OK); CHECK_STR(s.extract_dir, "/from_old");
    setenv("PSARCINATOR_CONFIG", tp("new.ini"), 1);                         /* the new variable wins when both are set */
    CHECK(psarc_settings_load(&s) == PSARC_OK); CHECK_STR(s.extract_dir, "/from_new");
    char b[700]; CHECK(psarc_settings_path(b, sizeof b) == PSARC_OK); CHECK_STR(b, tp("new.ini"));
    clear_env();
}

static void test_long_line_is_one_line(void) {
    use_cfg("long.ini");
    char *txt = malloc(10000);
    int n = snprintf(txt, 10000, "extract_dir=/keep\nbuild_dir=");
    memset(txt + n, 'a', 5000); n += 5000;
    n += snprintf(txt + n, 10000 - n, "\nextract_dir=/second\nbuild_dir=/real\n");
    spit(tp("long.ini"), txt, (size_t)n); free(txt);
    psarc_settings s; CHECK(psarc_settings_load(&s) == PSARC_OK);
    CHECK_STR(s.build_dir, "/real");                           /* the over-long line is skipped whole, its tail is not parsed as a new line */
    CHECK_STR(s.extract_dir, "/second");
}

int main(void) {
    tmp = make_tmpdir("config");
    RUN(test_missing_file_is_empty); RUN(test_save_load_roundtrip); RUN(test_ignores_unknown_keys_and_comments);
    RUN(test_path_resolution_of_config_file); RUN(test_extract_explicit_wins); RUN(test_extract_uses_default);
    RUN(test_extract_fallback_cwd); RUN(test_stem_edge_cases); RUN(test_build_bare_name_goes_to_build_dir);
    RUN(test_defaults); RUN(test_all_keys_roundtrip); RUN(test_set_validates); RUN(test_old_config_fallback);
    RUN(test_env_order); RUN(test_long_line_is_one_line);
    RUN(test_build_with_dir_untouched); RUN(test_build_unset_uses_cwd); RUN(test_buffer_too_small);
    rm_rf(tmp);
    return TEST_RESULT();
}
