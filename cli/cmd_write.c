/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cli.h"
#include "progress.h"
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & 0170000) == 0040000)
#endif
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir((p), 0777)
#endif

static int is_dir(const char *p) { struct stat st; return !stat(p, &st) && S_ISDIR(st.st_mode); }

/* Creates the parent directories of path (not path itself). */
static int make_parents(const char *path) {
    char buf[2048]; size_t n = strlen(path);
    if (n >= sizeof buf) return -1;
    memcpy(buf, path, n + 1);
    for (size_t i = 1; i < n; i++) {
        if (buf[i] != '/' && buf[i] != '\\') continue;
        char c = buf[i]; buf[i] = 0;
        if (!is_dir(buf) && MKDIR(buf) && errno != EEXIST) { buf[i] = c; return -1; }
        buf[i] = c;
    }
    return 0;
}

static int resolve_out(const char *requested, char *buf, size_t cap) {
    psarc_settings s; psarc_settings_load(&s);
    psarc_err e = psarc_resolve_build_path(&s, requested, buf, cap);
    if (e) return cli_fail("output path", e);
    if (make_parents(buf)) { fprintf(stderr, "psarcinator: error: cannot create the directory for %s\n", buf); return 1; }
    return 0;
}

static int save_and_report(psarc_t *p, const char *dest, const char *verb) {
    psarc_err e = psarc_save(p, dest, cli_progress_cb, NULL);
    cli_progress_done();
    if (e) return cli_fail("save failed", e);
    printf("%s -> %s\n", verb, dest ? dest : "(in place)");
    return 0;
}

static void warn_unverified(psarc_t *p) {
    psarc_info i; psarc_get_info(p, &i);
    if (i.unverified) fprintf(stderr, "psarcinator: warning: these settings are unverified against real archives (flags other than 3, lzma, or block sizes above 65536)\n");
}

int cmd_create(const cli_args *a) {
    char out[2048];
    int rc = resolve_out(a->archive, out, sizeof out);
    if (rc) return rc;
    psarc_t *p = NULL; psarc_err e = psarc_new(&a->copts, &p);
    if (e) return cli_fail(NULL, e);
    warn_unverified(p);
    size_t added = 0;
    e = psarc_add_tree(p, "/", a->rest[0], &added);
    if (e) { rc = cli_fail(a->rest[0], e); psarc_close(p); return rc; }
    char verb[64]; snprintf(verb, sizeof verb, "created (%zu files)", added);
    rc = save_and_report(p, out, verb);
    psarc_close(p);
    return rc;
}

/* add: opens the archive, adds each file or folder under --dest, then saves in place or to -o. */
int cmd_add(const cli_args *a) {
    psarc_t *p = NULL; psarc_err e = psarc_open(a->archive, &p);
    if (e) return cli_fail(NULL, e);
    const char *prefix = a->dest_prefix ? a->dest_prefix : "/";
    size_t total = 0;
    for (int k = 0; k < a->nrest; k++) {
        size_t n = 0;
        if (is_dir(a->rest[k])) e = psarc_add_tree(p, prefix, a->rest[k], &n);
        else {
            const char *base = strrchr(a->rest[k], '/');
#ifdef _WIN32
            const char *b2 = strrchr(a->rest[k], '\\'); if (b2 && (!base || b2 > base)) base = b2;
#endif
            base = base ? base + 1 : a->rest[k];
            char arc[2048];
            size_t pl = strlen(prefix);
            if (pl + strlen(base) + 2 >= sizeof arc) { psarc_close(p); fprintf(stderr, "psarcinator: error: path too long\n"); return 1; }
            int w = snprintf(arc, sizeof arc, "%s%s%s", prefix, pl && prefix[pl - 1] != '/' ? "/" : "", base);
            if (w < 0 || (size_t)w >= sizeof arc) { psarc_close(p); fprintf(stderr, "psarcinator: error: path too long\n"); return 1; }
            e = psarc_add_file(p, arc, a->rest[k]); n = e ? 0 : 1;
        }
        if (e) { int rc = cli_fail(a->rest[k], e); psarc_close(p); return rc; }
        total += n;
    }
    char out[2048]; const char *dest = NULL; int rc;
    if (a->out) { if ((rc = resolve_out(a->out, out, sizeof out))) { psarc_close(p); return rc; } dest = out; }
    char verb[64]; snprintf(verb, sizeof verb, "added %zu file%s", total, total == 1 ? "" : "s");
    rc = save_and_report(p, dest ? dest : a->archive, verb);
    psarc_close(p);
    return rc;
}

/* remove: each argument may be a file or a folder prefix; a path already gone as a duplicate twin is ignored. */
int cmd_remove(const cli_args *a) {
    psarc_t *p = NULL; psarc_err e = psarc_open(a->archive, &p);
    if (e) return cli_fail(NULL, e);
    size_t total = 0;
    for (int k = 0; k < a->nrest; k++) {
        /* an argument may be a folder: collect the paths first (indices shift as entries go), then remove them */
        size_t *sel = NULL, cnt = psarc_select(p, a->rest[k], &sel);
        if (!cnt) { fprintf(stderr, "psarcinator: error: not in the archive: %s\n", a->rest[k]); free(sel); psarc_close(p); return 1; }
        char **paths = calloc(cnt, sizeof *paths);
        for (size_t j = 0; paths && j < cnt; j++) { psarc_entry_info en; psarc_entry_get(p, sel[j], &en); paths[j] = strdup(en.path); }
        for (size_t j = 0; paths && j < cnt; j++) {
            size_t n = 0;
            e = paths[j] ? psarc_remove(p, paths[j], &n) : PSARC_E_NOMEM;
            if (e == PSARC_E_NOTFOUND) e = PSARC_OK;     /* a duplicate path already went with its twin */
            if (e) break;
            total += n;
        }
        if (paths) for (size_t j = 0; j < cnt; j++) free(paths[j]);
        free(paths); free(sel);
        if (!paths) e = PSARC_E_NOMEM;
        if (e) { int rc = cli_fail(a->rest[k], e); psarc_close(p); return rc; }
    }
    char out[2048]; const char *dest = a->archive; int rc;
    if (a->out) { if ((rc = resolve_out(a->out, out, sizeof out))) { psarc_close(p); return rc; } dest = out; }
    char verb[64]; snprintf(verb, sizeof verb, "removed %zu entr%s", total, total == 1 ? "y" : "ies");
    rc = save_and_report(p, dest, verb);
    psarc_close(p);
    return rc;
}

int cmd_replace(const cli_args *a) {
    psarc_t *p = NULL; psarc_err e = psarc_open(a->archive, &p);
    if (e) return cli_fail(NULL, e);
    size_t total = 0;
    for (int k = 0; k + 1 < a->nrest; k += 2) {
        size_t n = 0; e = psarc_replace(p, a->rest[k], a->rest[k + 1], &n);
        if (e) { int rc = cli_fail(a->rest[k], e); psarc_close(p); return rc; }
        total += n;
    }
    char out[2048]; const char *dest = a->archive; int rc;
    if (a->out) { if ((rc = resolve_out(a->out, out, sizeof out))) { psarc_close(p); return rc; } dest = out; }
    char verb[64]; snprintf(verb, sizeof verb, "replaced %zu entr%s", total, total == 1 ? "y" : "ies");
    rc = save_and_report(p, dest, verb);
    psarc_close(p);
    return rc;
}
