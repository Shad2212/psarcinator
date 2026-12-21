/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <ctype.h>

/* MD5 of the path after the rule's slash/case transform, fed to the hasher in small chunks so no allocation is needed. */
void psarc_hash_path(const psarc_hash_rule *rule, const char *path, uint8_t out[16]) {
    psarc_md5_ctx c; psarc_md5_init(&c);
    if (rule->leading_slash) { if (path[0] != '/') psarc_md5_update(&c, "/", 1); }
    else if (path[0] == '/') path++;
    char buf[256]; size_t k = 0;
    for (; *path; path++) {
        unsigned char ch = (unsigned char)*path;
        buf[k++] = (char)(rule->case_mode == 1 ? psarc_ascii_upper(ch) : rule->case_mode == 2 ? psarc_ascii_lower(ch) : ch);
        if (k == sizeof buf) { psarc_md5_update(&c, buf, k); k = 0; }
    }
    psarc_md5_update(&c, buf, k);
    psarc_md5_final(&c, out);
}
