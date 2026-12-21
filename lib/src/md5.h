/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PSARC_MD5_H
#define PSARC_MD5_H
#include <stddef.h>
#include <stdint.h>
void psarc_md5(const void *data, size_t len, uint8_t out[16]);
typedef struct { uint32_t a, b, c, d; uint64_t len; uint8_t buf[64]; size_t n; } psarc_md5_ctx;
void psarc_md5_init(psarc_md5_ctx *);
void psarc_md5_update(psarc_md5_ctx *, const void *data, size_t len);
void psarc_md5_final(psarc_md5_ctx *, uint8_t out[16]);
#endif
