/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "cli.h"
#include "progress.h"

static void log_cb(const char *msg, void *ud) { (void)ud; fprintf(stderr, "[psarcinator] %s\n", msg); }

#ifndef PSARCINATOR_VERSION
#define PSARCINATOR_VERSION "0.0.0"
#endif

int main(int argc, char **argv) {
    if (argc == 2 && argv[1] && !strcmp(argv[1], "--version")) { printf("PSARCinator %s\n", PSARCINATOR_VERSION); return 0; }
    static cli_args a;            /* large; keep off the stack */
    char err[256];
    if (cli_parse(argc, argv, &a, err, sizeof err)) {
        fprintf(stderr, "psarcinator: %s\n(run 'psarcinator --help' for usage)\n", err);
        return 2;
    }
    if (a.cmd == CMD_HELP) { cli_usage(stdout); return 0; }
    if (a.verbose) psarc_set_log(log_cb, NULL);
    cli_progress_init(!a.no_progress);
    switch (a.cmd) {
    case CMD_LIST: return cmd_list(&a);
    case CMD_DUMP: return cmd_dump(&a);
    case CMD_EXTRACT: return cmd_extract(&a);
    case CMD_CONFIG: return cmd_config(&a);
    case CMD_CREATE: return cmd_create(&a);
    case CMD_ADD: return cmd_add(&a);
    case CMD_REMOVE: return cmd_remove(&a);
    case CMD_REPLACE: return cmd_replace(&a);
    case CMD_CHECK: return cmd_check(&a);
    default: fprintf(stderr, "psarcinator: this command is not available yet\n"); return 1;
    }
}
