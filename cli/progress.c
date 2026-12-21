/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "progress.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#define ISATTY(f) _isatty(_fileno(f))
#else
#include <unistd.h>
#include <time.h>
#define ISATTY(f) isatty(fileno(f))
#endif

#define BAR 20

static void size_str(char *b, size_t n, uint64_t v) {
    static const char *u[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    int k = 0; double d = (double)v;
    while (d >= 1024.0 && k < 4) { d /= 1024.0; k++; }
    if (k == 0) snprintf(b, n, "%llu B", (unsigned long long)v);
    else snprintf(b, n, "%.1f %s", d, u[k]);
}

void cli_progress_format(char *buf, size_t cap, uint64_t done, uint64_t total, const char *current, int width) {
    if (!cap) return;
    if (done > total) done = total;
    int pct = total ? (int)((double)done * 100.0 / (double)total) : 100;
    int fill = total ? (int)((double)done * BAR / (double)total) : BAR;
    char bar[BAR + 1];
    for (int i = 0; i < BAR; i++) bar[i] = i < fill ? '#' : '-';
    bar[BAR] = 0;
    char a[32], b[32], line[1200];
    size_str(a, sizeof a, done); size_str(b, sizeof b, total);
    int n = snprintf(line, sizeof line, "[%s] %3d%%  %s / %s  ", bar, pct, a, b);
    int avail = width - n;
    const char *p = current ? current : "";
    size_t pl = strlen(p);
    if (avail > 0 && pl) {
        if ((int)pl <= avail) n += snprintf(line + n, sizeof line - (size_t)n, "%s", p);
        else if (avail >= 4) {
            const char *t = p + pl - (size_t)(avail - 1);
            while (((unsigned char)*t & 0xC0) == 0x80) t++;                     /* land on a character boundary */
            n += snprintf(line + n, sizeof line - (size_t)n, "\xe2\x80\xa6%s", t);
        }
    }
    snprintf(buf, cap, "%s", line);
}

static int g_active, g_width = 80, g_drawn;
static FILE *g_out;
static unsigned g_count;
static size_t g_prev_cols;
static unsigned long long g_last_ms;

static unsigned long long now_ms(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
#endif
}

void cli_progress_set(int enabled, int is_tty, int width, FILE *stream) {
    g_active = enabled && is_tty; g_width = width < 20 ? 20 : width > 300 ? 300 : width;
    g_out = stream; g_drawn = 0; g_count = 0; g_prev_cols = 0; g_last_ms = 0;
}

void cli_progress_init(int enabled) {
    int w = 80; const char *c = getenv("COLUMNS");
    if (c && atoi(c) > 0) w = atoi(c);
    cli_progress_set(enabled, ISATTY(stderr), w, stderr);
}

int cli_progress_cb(uint64_t done, uint64_t total, const char *current, void *ud) {
    (void)ud;
    if (!g_active || !g_out) return 0;
    unsigned long long t = now_ms();
    if (g_drawn && done < total && t - g_last_ms < 100) return 0;
    char line[1300];
    cli_progress_format(line, sizeof line, done, total, current, g_width - 1);
    size_t cols = 0;                                       /* columns, counting a UTF-8 sequence once */
    for (const unsigned char *s = (const unsigned char *)line; *s; s++) if ((*s & 0xC0) != 0x80) cols++;
    fprintf(g_out, "\r%s", line);
    for (size_t i = cols; i < g_prev_cols; i++) fputc(' ', g_out);
    fflush(g_out);
    g_prev_cols = cols; g_drawn = 1; g_last_ms = t; g_count++;
    return 0;
}

void cli_progress_done(void) {
    if (!g_active || !g_out || !g_drawn) return;
    fputc('\r', g_out);
    for (size_t i = 0; i < g_prev_cols; i++) fputc(' ', g_out);
    fputc('\r', g_out); fflush(g_out);
    g_drawn = 0; g_prev_cols = 0;
}

unsigned cli_progress_draw_count(void) { return g_count; }
