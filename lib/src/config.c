/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <ctype.h>
#include <errno.h>

static psarc_err put(char *buf, size_t cap, const char *s) {
    size_t n = strlen(s);
    if (n + 1 > cap) return psarc_fail(PSARC_E_ARG, "path does not fit in the buffer");
    memcpy(buf, s, n + 1);
    return PSARC_OK;
}

/* Default config location for the given app directory name ("psarcinator" = current, "psarc" = pre-1.0 name). */
static psarc_err default_path(const char *app, char *buf, size_t cap) {
    char tmp[2048];
#if defined(_WIN32)
    const char *ad = getenv("APPDATA");
    if (!ad || !*ad) return psarc_fail(PSARC_E_NOTFOUND, "APPDATA is not set");
    snprintf(tmp, sizeof tmp, "%s\\%s\\config.ini", ad, app);
#elif defined(__APPLE__)
    const char *home = getenv("HOME");
    if (!home || !*home) return psarc_fail(PSARC_E_NOTFOUND, "HOME is not set");
    snprintf(tmp, sizeof tmp, "%s/Library/Application Support/%s/config.ini", home, app);
#else
    const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (xdg && *xdg) snprintf(tmp, sizeof tmp, "%s/%s/config.ini", xdg, app);
    else if (home && *home) snprintf(tmp, sizeof tmp, "%s/.config/%s/config.ini", home, app);
    else return psarc_fail(PSARC_E_NOTFOUND, "neither XDG_CONFIG_HOME nor HOME is set");
#endif
    return put(buf, cap, tmp);
}

static const char *env_path(void) {
    const char *e = getenv("PSARCINATOR_CONFIG");
    if (e && *e) return e;
    e = getenv("PSARC_CONFIG");
    return e && *e ? e : NULL;
}

psarc_err psarc_settings_path(char *buf, size_t cap) {
    const char *env = env_path();
    if (env) return put(buf, cap, env);
    return default_path("psarcinator", buf, cap);
}

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

void psarc_settings_defaults(psarc_settings *s) {
    memset(s, 0, sizeof *s);
    s->save_mode = PSARC_SAVE_IN_PLACE;
    s->log_enabled = 1;
    s->expand_levels = 2;
    s->size_units = PSARC_UNITS_SI_BINARY;
}

static const char *const unit_names[] = { "bytes", "iec", "si_binary", "decimal" };
static const char *const mode_names[] = { "in_place", "build_dir" };

/* Compares a user-typed key with a canonical one, treating '-' as '_'. */
static int key_is(const char *given, const char *canon) {
    for (; *given && *canon; given++, canon++)
        if ((*given == '-' ? '_' : *given) != *canon) return 0;
    return !*given && !*canon;
}

static psarc_err parse_int(const char *v, long lo, long hi, long *out) {
    char *end; errno = 0;
    long n = strtol(v, &end, 10);
    if (!*v || *end || errno || n < lo || n > hi) return psarc_fail(PSARC_E_ARG, "value out of range: %s", v);
    *out = n;
    return PSARC_OK;
}

static psarc_err parse_enum(const char *v, const char *const *names, int count, int *out) {
    for (int i = 0; i < count; i++) if (!strcmp(v, names[i])) { *out = i; return PSARC_OK; }
    return psarc_fail(PSARC_E_ARG, "unknown value: %s", v);
}

static psarc_err set_dir(char *dst, const char *v) {
    if (strlen(v) >= 1024) return psarc_fail(PSARC_E_ARG, "folder name too long");
    if (strpbrk(v, "\r\n")) return psarc_fail(PSARC_E_ARG, "folder names cannot contain line breaks");
    strcpy(dst, v);
    return PSARC_OK;
}

psarc_err psarc_settings_set(psarc_settings *s, const char *key, const char *v) {
    long n = 0; int i = 0; psarc_err e;
    if (key_is(key, "extract_dir")) return set_dir(s->extract_dir, v);
    if (key_is(key, "build_dir")) return set_dir(s->build_dir, v);
    if (key_is(key, "save_mode")) { if ((e = parse_enum(v, mode_names, 2, &i))) return e; s->save_mode = (psarc_save_mode)i; return PSARC_OK; }
    if (key_is(key, "log_enabled")) { if ((e = parse_int(v, 0, 1, &n))) return e; s->log_enabled = (int)n; return PSARC_OK; }
    if (key_is(key, "expand_levels")) { if ((e = parse_int(v, -1, 10, &n))) return e; s->expand_levels = (int)n; return PSARC_OK; }
    if (key_is(key, "size_units")) { if ((e = parse_enum(v, unit_names, 4, &i))) return e; s->size_units = (psarc_size_units)i; return PSARC_OK; }
    return psarc_fail(PSARC_E_ARG, "unknown setting: %s", key);
}

psarc_err psarc_settings_get(const psarc_settings *s, const char *key, char *buf, size_t cap) {
    char t[1100];
    if (key_is(key, "extract_dir")) snprintf(t, sizeof t, "%s", s->extract_dir);
    else if (key_is(key, "build_dir")) snprintf(t, sizeof t, "%s", s->build_dir);
    else if (key_is(key, "save_mode")) snprintf(t, sizeof t, "%s", mode_names[s->save_mode == PSARC_SAVE_BUILD_DIR]);
    else if (key_is(key, "log_enabled")) snprintf(t, sizeof t, "%d", s->log_enabled ? 1 : 0);
    else if (key_is(key, "expand_levels")) snprintf(t, sizeof t, "%d", s->expand_levels);
    else if (key_is(key, "size_units")) snprintf(t, sizeof t, "%s", unit_names[(unsigned)s->size_units < 4 ? s->size_units : PSARC_UNITS_SI_BINARY]);
    else return psarc_fail(PSARC_E_ARG, "unknown setting: %s", key);
    return put(buf, cap, t);
}

psarc_err psarc_settings_unset(psarc_settings *s, const char *key) {
    psarc_settings d; psarc_settings_defaults(&d);
    char v[1100];
    psarc_err e = psarc_settings_get(&d, key, v, sizeof v);
    return e ? e : psarc_settings_set(s, key, v);
}

/* Parses one config file into *out. Lines are read whole: an over-long line is skipped to its newline so its
   tail is never mistaken for a new line. Unknown keys and bad values are ignored. */
static void parse_file(FILE *f, psarc_settings *out) {
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        size_t len = strlen(line);
        if (len && line[len - 1] != '\n' && !feof(f)) {
            int ch; while ((ch = fgetc(f)) != EOF && ch != '\n') {}
            continue;
        }
        char *l = trim(line);
        if (!*l || *l == '#' || *l == ';') continue;
        char *eq = strchr(l, '=');
        if (!eq) continue;
        *eq = 0;
        (void)psarc_settings_set(out, trim(l), trim(eq + 1));
    }
}

psarc_err psarc_settings_load(psarc_settings *out) {
    psarc_settings_defaults(out);
    char path[2048];
    psarc_err e = psarc_settings_path(path, sizeof path);
    if (e) return e;
    FILE *f = pio_fopen(path, "rb");
    if (!f && !env_path()) {                       /* new default missing: read the pre-1.0 location */
        char old[2048];
        if (!default_path("psarc", old, sizeof old)) f = pio_fopen(old, "rb");
    }
    if (!f) return PSARC_OK;                       /* no file = defaults */
    parse_file(f, out);
    fclose(f);
    return PSARC_OK;
}

psarc_err psarc_settings_save(const psarc_settings *s) {
    if (strpbrk(s->extract_dir, "\r\n") || strpbrk(s->build_dir, "\r\n"))
        return psarc_fail(PSARC_E_ARG, "folder names cannot contain line breaks");
    char path[2048];
    psarc_err e = psarc_settings_path(path, sizeof path);
    if (e) return e;
    char dir[2048]; strcpy(dir, path);
    char *sl = strrchr(dir, '/'), *bs = strrchr(dir, '\\');
    if (bs && (!sl || bs > sl)) sl = bs;
    if (sl) { *sl = 0; if (*dir && (e = pio_mkdirs(dir))) return e; }
    char tmp[2100]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    pio *o = NULL;
    if ((e = pio_open(tmp, "wb", &o))) return e;
    char body[4608]; int n = snprintf(body, sizeof body, "# PSARCinator settings\n%s%s%s%s%s%s"
        "save_mode=%s\nlog_enabled=%d\nexpand_levels=%d\nsize_units=%s\n",
        s->extract_dir[0] ? "extract_dir=" : "", s->extract_dir, s->extract_dir[0] ? "\n" : "",
        s->build_dir[0] ? "build_dir=" : "", s->build_dir, s->build_dir[0] ? "\n" : "",
        mode_names[s->save_mode == PSARC_SAVE_BUILD_DIR], s->log_enabled ? 1 : 0, s->expand_levels,
        unit_names[(unsigned)s->size_units < 4 ? s->size_units : PSARC_UNITS_SI_BINARY]);
    e = pio_write(o, body, (size_t)n);
    if (!e) e = pio_flush(o);
    pio_close(o);
    if (!e) e = pio_replace_file(tmp, path);
    if (e) pio_remove(tmp);
    return e;
}

static int is_sep(char c) { return c == '/' || c == '\\'; }

psarc_err psarc_resolve_extract_dir(const psarc_settings *s, const char *archive_path, const char *explicit_out, char *buf, size_t cap) {
    if (explicit_out && *explicit_out) return put(buf, cap, explicit_out);
    const char *base = archive_path;
    for (const char *c = archive_path; *c; c++) if (is_sep(*c)) base = c + 1;
    size_t n = strlen(base);
    const char *dot = strrchr(base, '.');
    if (dot && dot > base) n = (size_t)(dot - base);
    char out[3200];
    const char *dir = s && s->extract_dir[0] ? s->extract_dir : ".";
    size_t dl = strlen(dir);
    if (dl + n + 2 >= sizeof out) return psarc_fail(PSARC_E_ARG, "path too long");
    snprintf(out, sizeof out, "%s%s%.*s", dir, dl && is_sep(dir[dl - 1]) ? "" : "/", (int)n, base);
    return put(buf, cap, out);
}

psarc_err psarc_resolve_build_path(const psarc_settings *s, const char *requested, char *buf, size_t cap) {
    int has_dir = 0;
    for (const char *c = requested; *c; c++) if (is_sep(*c)) has_dir = 1;
    if (has_dir || !s || !s->build_dir[0]) return put(buf, cap, requested);
    char out[3200];
    size_t dl = strlen(s->build_dir);
    if (dl + strlen(requested) + 2 >= sizeof out) return psarc_fail(PSARC_E_ARG, "path too long");
    int n = snprintf(out, sizeof out, "%s%s%s", s->build_dir, is_sep(s->build_dir[dl - 1]) ? "" : "/", requested);
    if (n < 0 || (size_t)n >= sizeof out) return psarc_fail(PSARC_E_ARG, "path too long");
    return put(buf, cap, out);
}
