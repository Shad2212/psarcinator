/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PSARC_BE_H
#define PSARC_BE_H
#include <stdint.h>
static inline uint16_t be_get_u16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline uint32_t be_get_u32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static inline uint64_t be_get_u40(const uint8_t *p) {
    return ((uint64_t)p[0] << 32) | be_get_u32(p + 1);
}
static inline void be_put_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void be_put_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline void be_put_u40(uint8_t *p, uint64_t v) {
    p[0] = (uint8_t)(v >> 32); be_put_u32(p + 1, (uint32_t)v);
}
#endif
