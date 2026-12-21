/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cli.h"
#include "progress.h"

int cmd_check(const cli_args *a) {
    psarc_t *p = NULL; psarc_err e = psarc_open(a->archive, &p);
    if (e == PSARC_E_FORMAT) { cli_fail("cannot open", e); puts("result: FAILED"); return 3; }
    if (e) return cli_fail(NULL, e);
    psarc_check_report r;
    e = psarc_check(p, !a->no_rebuild, &r, cli_progress_cb, NULL);
    cli_progress_done();
    printf("%s\nentries checked: %zu\nfailed: %zu\n", a->archive, r.entries_checked, r.entries_failed);
    printf("content identical: %s\n", r.content_identical ? "yes" : "no");
    if (r.rebuilt) printf("bytes identical: %s%s\n", r.bytes_identical ? "yes" : "no", r.bytes_identical ? "" : " (informational)");
    else printf("bytes identical: not compared (--no-rebuild)\n");
    int rc = 0;
    if (e == PSARC_E_FORMAT || r.entries_failed || !r.content_identical) {
        if (r.first_failure[0]) printf("first failure: %s\n", r.first_failure);
        puts("result: FAILED");
        rc = 3;
    } else if (e) rc = cli_fail("check", e);
    else puts("result: OK");
    psarc_close(p);
    return rc;
}
