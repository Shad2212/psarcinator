/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Tiny test harness. Each test file has its own main(); exit 77 = skip. */
#ifndef PSARC_TEST_H
#define PSARC_TEST_H
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

static int t_failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    t_failures++; } } while (0)
#define CHECK_EQ_U64(a, b) do { uint64_t _a = (uint64_t)(a), _b = (uint64_t)(b); \
    if (_a != _b) { fprintf(stderr, "%s:%d: %s == %s failed: %llu vs %llu\n", \
    __FILE__, __LINE__, #a, #b, (unsigned long long)_a, (unsigned long long)_b); \
    t_failures++; } } while (0)
#define CHECK_STR(a, b) do { const char *_a = (a), *_b = (b); \
    if (!_a || !_b || strcmp(_a, _b)) { fprintf(stderr, "%s:%d: \"%s\" != \"%s\"\n", \
    __FILE__, __LINE__, _a ? _a : "(null)", _b ? _b : "(null)"); t_failures++; } } while (0)
#define SKIP(msg) do { fprintf(stderr, "SKIP: %s\n", msg); exit(77); } while (0)
#define RUN(fn) do { int _before = t_failures; fn(); \
    fprintf(stderr, "%s %s\n", t_failures == _before ? "ok  " : "FAIL", #fn); } while (0)
#define TEST_RESULT() (t_failures ? 1 : 0)
#endif
