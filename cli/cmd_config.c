/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "cli.h"
#include <string.h>

/* config show|get|set|unset over the six shared settings; invalid keys or values exit 2. */
int cmd_config(const cli_args *a) {
    const char *sub = a->rest[0];
    psarc_settings s; psarc_err e = psarc_settings_load(&s);
    if (e) return cli_fail("cannot read settings", e);
    if (!strcmp(sub, "show")) {
        char path[2048];
        if (psarc_settings_path(path, sizeof path)) strcpy(path, "(unknown)");
        static const char *const keys[] = { "extract-dir", "build-dir", "save-mode", "log-enabled", "expand-levels", "size-units" };
        printf("config file: %s\n", path);
        for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
            char v[1100];
            if (!psarc_settings_get(&s, keys[i], v, sizeof v)) printf("%s: %s\n", keys[i], v);
        }
        return 0;
    }
    int need = !strcmp(sub, "get") || !strcmp(sub, "unset") ? 2 : !strcmp(sub, "set") ? 3 : 0;
    if (!need) { fprintf(stderr, "psarcinator: config needs show, get KEY, set KEY VALUE or unset KEY\n"); return 2; }
    if (a->nrest != need) { fprintf(stderr, "psarcinator: config %s takes %d argument%s\n", sub, need - 1, need == 2 ? "" : "s"); return 2; }
    char v[1100];
    if (!strcmp(sub, "get")) {
        if (psarc_settings_get(&s, a->rest[1], v, sizeof v)) goto bad_key;
        printf("%s\n", v);
        return 0;
    }
    e = !strcmp(sub, "unset") ? psarc_settings_unset(&s, a->rest[1]) : psarc_settings_set(&s, a->rest[1], a->rest[2]);
    if (e) {
        if (psarc_settings_get(&s, a->rest[1], v, sizeof v)) goto bad_key;
        fprintf(stderr, "psarcinator: invalid value for '%s'\n", a->rest[1]);
        return 2;
    }
    if ((e = psarc_settings_save(&s))) return cli_fail("cannot save settings", e);
    return 0;
bad_key:
    fprintf(stderr, "psarcinator: unknown setting '%s' (use extract-dir, build-dir, save-mode, log-enabled, expand-levels or size-units)\n", a->rest[1]);
    return 2;
}
