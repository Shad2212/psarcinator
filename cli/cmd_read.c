/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cli.h"
#include "progress.h"
#include <stdlib.h>
#include <string.h>

int cli_fail(const char *what, psarc_err e) {
    const char *m = psarc_last_message();
    fprintf(stderr, "psarcinator: error: %s%s%s\n", what ? what : "", what && *m ? ": " : "", *m ? m : psarc_strerror(e));
    return 1;
}

int cmd_list(const cli_args *a) {
    psarc_t *p = NULL; psarc_err e = psarc_open(a->archive, &p);
    if (e) return cli_fail(NULL, e);
    for (size_t i = 0; i < psarc_entry_count(p); i++) {
        psarc_entry_info en; psarc_entry_get(p, i, &en);
        printf("%llu %s\n", (unsigned long long)en.size, en.path);
    }
    psarc_close(p);
    return 0;
}

int cmd_dump(const cli_args *a) {
    psarc_t *p = NULL; psarc_err e = psarc_open(a->archive, &p);
    if (e) return cli_fail(NULL, e);
    psarc_info i; psarc_get_info(p, &i);
    static const char *cases[] = { "as stored", "upper", "lower" };
    printf("file: %s\nsize: %llu bytes\nversion: %u.%u\ncompression: %s\n", a->archive, (unsigned long long)i.file_size,
           i.version_major, i.version_minor, i.comp == PSARC_COMP_ZLIB ? "zlib" : "lzma");
    printf("flags: %u%s%s%s\n", i.flags, i.flags & PSARC_FLAG_IGNORECASE ? " ignorecase" : "", i.flags & PSARC_FLAG_ABSOLUTE ? " absolute" : "", i.flags ? "" : " (relative, case-sensitive)");
    printf("block size: %u\nblock table entry width: %d\ntoc length: %u\n", i.block_size, i.block_width, i.toc_length);
    printf("hash rule: %s, %s (%s)\n", cases[i.hash_rule.case_mode], i.hash_rule.leading_slash ? "leading slash" : "no leading slash",
           i.hash_rule.detected ? "detected from this archive" : "not detected: default for its flags");
    printf("entries: %zu\nshared entries: %zu\n", i.entry_count, i.shared_entry_count);
    if (i.unverified) printf("warning: unverified settings: flags other than 3, lzma or block sizes above 65536 have not been checked against real archives\n");
    if (a->entries) {                                 /* -ie: one line per entry: INDEX SIZE STORAGE SHARED PATH */
        static const char *st[] = { "empty", "raw", "compressed", "mixed" };
        for (size_t k = 0; k < psarc_entry_count(p); k++) {
            psarc_entry_info en; psarc_entry_get(p, k, &en);
            printf("%zu %llu %s %s %s\n", k, (unsigned long long)en.size, st[en.store], en.shared ? "shared" : "-", en.path);
        }
    }
    psarc_close(p);
    return 0;
}

int cmd_extract(const cli_args *a) {
    psarc_settings s; psarc_settings_load(&s);
    psarc_t *p = NULL; psarc_err e = psarc_open(a->archive, &p);
    if (e) return cli_fail(NULL, e);
    char dest[2048];
    if ((e = psarc_resolve_extract_dir(&s, a->archive, a->out, dest, sizeof dest))) { psarc_close(p); return cli_fail(NULL, e); }
    size_t total = psarc_entry_count(p), n = a->nrest ? 0 : total;
    size_t *idx = malloc((total + 1) * sizeof *idx);
    char *seen = calloc(total + 1, 1);                 /* an entry named by two arguments is extracted once */
    if (!idx || !seen) { free(idx); free(seen); psarc_close(p); return cli_fail(NULL, PSARC_E_NOMEM); }
    if (!a->nrest) for (size_t i = 0; i < n; i++) idx[i] = i;
    for (int k = 0; k < a->nrest; k++) {               /* each argument is a file or a folder (prefix on a component boundary) */
        size_t *found = NULL, cnt = psarc_select(p, a->rest[k], &found);
        if (!cnt) { fprintf(stderr, "psarcinator: error: not in the archive: %s\n", a->rest[k]); free(found); free(idx); free(seen); psarc_close(p); return 1; }
        for (size_t j = 0; j < cnt; j++) if (!seen[found[j]]) { seen[found[j]] = 1; idx[n++] = found[j]; }
        free(found);
    }
    free(seen);
    uint64_t bytes = 0;
    for (size_t k = 0; k < n; k++) { psarc_entry_info en; psarc_entry_get(p, idx[k], &en); bytes += en.size; }
    e = psarc_extract_entries(p, idx, n, dest, cli_progress_cb, NULL);
    cli_progress_done();
    free(idx);
    if (e) { int r = cli_fail("extract failed", e); psarc_close(p); return r; }
    printf("extracted %zu file%s (%llu bytes) to %s\n", n, n == 1 ? "" : "s", (unsigned long long)bytes, dest);
    psarc_close(p);
    return 0;
}
