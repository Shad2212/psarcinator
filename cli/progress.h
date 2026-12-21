/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PSARC_CLI_PROGRESS_H
#define PSARC_CLI_PROGRESS_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

/* "[#####-----]  42%  1.2 GiB / 2.9 GiB  path" — the path is cut from the left (with an ellipsis) to fit `width`
   columns. Pure; never writes more than cap bytes and always terminates. total 0 reads as 100%. */
void cli_progress_format(char *buf, size_t cap, uint64_t done, uint64_t total, const char *current, int width);
/* A psarc_progress_fn. Draws only when enabled and the stream is a terminal, at most 10 times a second
   (the first and the final update always draw). Never cancels. */
int cli_progress_cb(uint64_t done, uint64_t total, const char *current, void *ud);
/* Enabled only if `enabled` and stderr is a terminal; width from COLUMNS (default 80). */
void cli_progress_init(int enabled);
/* Explicit setup, mainly for tests. */
void cli_progress_set(int enabled, int is_tty, int width, FILE *stream);
/* Erases the bar (if one was drawn). */
void cli_progress_done(void);
unsigned cli_progress_draw_count(void);
#endif
