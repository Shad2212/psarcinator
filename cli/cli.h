/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PSARC_CLI_H
#define PSARC_CLI_H
#include "args.h"
int cli_fail(const char *what, psarc_err e);        /* prints "psarc: error: ..." and returns 1 */
int cmd_list(const cli_args *);
int cmd_dump(const cli_args *);
int cmd_extract(const cli_args *);
int cmd_config(const cli_args *);
int cmd_create(const cli_args *);
int cmd_add(const cli_args *);
int cmd_remove(const cli_args *);
int cmd_replace(const cli_args *);
int cmd_check(const cli_args *);
#endif
