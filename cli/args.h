/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PSARC_CLI_ARGS_H
#define PSARC_CLI_ARGS_H
#include <stdio.h>
#include "psarc/psarc.h"

typedef enum { CMD_LIST, CMD_EXTRACT, CMD_CREATE, CMD_ADD, CMD_REMOVE, CMD_REPLACE, CMD_DUMP, CMD_CHECK, CMD_CONFIG, CMD_HELP } cmd_id;

#define CLI_MAX_REST 4096
typedef struct {
    cmd_id cmd;
    const char *archive;
    const char *out;
    const char **rest;                 /* points into rest_buf */
    int nrest;
    psarc_create_options copts;        /* defaults unless tuning options were given (create only) */
    int tuning_given;
    int no_rebuild, no_progress, verbose;   /* verbose: accepted and ignored by the CLI (-v belongs to the GUI) */
    int entries;                       /* dump: also print one line per entry (-ie / --entries) */
    const char *dest_prefix;
    const char *rest_buf[CLI_MAX_REST];
} cli_args;

/* The command is the first argument and a whole token (-l -e -c -a -r -re -i -ie -ch -cf, or the long names).
   Returns 0 on success; nonzero (usage error) with a message in err. */
int cli_parse(int argc, char **argv, cli_args *out, char *err, size_t errlen);
void cli_usage(FILE *f);
#endif
