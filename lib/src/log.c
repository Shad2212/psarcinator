/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <stdarg.h>
#include <stdio.h>

#if defined(_MSC_VER)
#define TLS __declspec(thread)
#else
#define TLS _Thread_local
#endif

static TLS char last_msg[512];
static psarc_log_fn log_fn;
static void *log_ud;

psarc_err psarc_fail(psarc_err code, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(last_msg, sizeof last_msg, fmt, ap);
    va_end(ap);
    return code;
}

const char *psarc_last_message(void) { return last_msg; }

const char *psarc_strerror(psarc_err e) {
    switch (e) {
    case PSARC_OK: return "ok";
    case PSARC_E_IO: return "I/O error";
    case PSARC_E_FORMAT: return "invalid or corrupt archive";
    case PSARC_E_UNSUPPORTED: return "unsupported";
    case PSARC_E_NOTFOUND: return "not found";
    case PSARC_E_EXISTS: return "already exists";
    case PSARC_E_CANCELLED: return "cancelled";
    case PSARC_E_ARG: return "invalid argument";
    case PSARC_E_NOMEM: return "out of memory";
    case PSARC_E_REOPEN: return "saved, but the archive could not be reopened";
    }
    return "unknown error";
}

void psarc_set_log(psarc_log_fn fn, void *ud) { log_fn = fn; log_ud = ud; }

void psarc_logf(const char *fmt, ...) {
    if (!log_fn) return;
    char b[512]; va_list ap; va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    log_fn(b, log_ud);
}
