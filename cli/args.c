/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "args.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static int usage_err(char *err, size_t n, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(err, n, fmt, ap); va_end(ap);
    return 2;
}

static const struct { const char *s, *l; cmd_id id; } CMDS[] = {
    { "-l", "list", CMD_LIST }, { "-e", "extract", CMD_EXTRACT }, { "-c", "create", CMD_CREATE },
    { "-a", "add", CMD_ADD }, { "-r", "remove", CMD_REMOVE }, { "-re", "replace", CMD_REPLACE },
    { "-i", "dump", CMD_DUMP }, { "-ie", NULL, CMD_DUMP }, { "-ch", "check", CMD_CHECK }, { "-cf", "config", CMD_CONFIG },
};

static int parse_num(const char *s, long lo, long hi, long *out) {
    char *end; if (!s || !*s) return 0;
    long v = strtol(s, &end, 10);
    if (*end || v < lo || v > hi) return 0;
    *out = v; return 1;
}

void cli_usage(FILE *f) {
    fputs(
"Usage: psarcinator COMMAND ARCHIVE [options]\n\n"
"commands (the command is always the first argument):\n"
"  -l,  list     ARCHIVE                         list entries\n"
"  -e,  extract  ARCHIVE [-o DIR] [PATH...]      extract everything, or only the given files/folders\n"
"  -c,  create   ARCHIVE DIR [tuning]            build a new archive from a directory\n"
"  -a,  add      ARCHIVE PATH... [--dest PREFIX] add files or directories\n"
"  -r,  remove   ARCHIVE ARCPATH...              remove files or whole folders (no confirmation)\n"
"  -re, replace  ARCHIVE ARCPATH FILE [...]      replace the contents of entries\n"
"  -i,  dump     ARCHIVE                         show header, hash rule and shared-data summary\n"
"  -ie, dump --entries ARCHIVE                   the same plus one line per entry:\n"
"                                                INDEX SIZE raw|compressed|mixed|empty shared|- PATH\n"
"  -ch, check    ARCHIVE [--no-rebuild]          verify every entry; rebuild and compare unless --no-rebuild\n"
"  -cf, config   show | get KEY | set KEY VALUE | unset KEY   (keys: extract-dir, build-dir, save-mode,\n                                                   log-enabled, expand-levels, size-units)\n\n"
"options:\n"
"  -o PATH            output folder (extract) or output archive (add/remove/replace) instead of in place\n"
"  --comp zlib|lzma   --level 0-9   --block-size N   --flags 0-3   --arc-version MAJ.MIN\n"
"                     (create only; defaults zlib 9 65536 3, version 1.4 as used by MotorStorm Apocalypse)\n"
"  --                 end of options: everything after it is a file name\n"
"  --no-progress      do not draw the progress bar\n"
"  -h, --help         this text\n\n"
"exit codes: 0 ok, 1 error, 2 usage, 3 check failed\n", f);
}

/* Parses argv into a cli_args: the first argument picks the command (short or long form), then options and
   positionals. Numeric-looking arguments such as "-1" stay positional; "--" ends option parsing. Returns 0, or 2 with err set. */
int cli_parse(int argc, char **argv, cli_args *out, char *err, size_t errlen) {
    memset(out, 0, sizeof *out);
    psarc_create_defaults(&out->copts);
    out->rest = out->rest_buf;
    if (argc < 2 || !argv[1]) return usage_err(err, errlen, "no command given");
    if (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) { out->cmd = CMD_HELP; return 0; }
    int found = 0;
    for (size_t k = 0; k < sizeof CMDS / sizeof *CMDS; k++)
        if (!strcmp(argv[1], CMDS[k].s) || (CMDS[k].l && !strcmp(argv[1], CMDS[k].l))) { out->cmd = CMDS[k].id; found = 1; if (!strcmp(argv[1], "-ie")) out->entries = 1; }
    if (!found) return usage_err(err, errlen, "unknown command '%s'", argv[1]);

    int tuning = 0, opts_done = 0;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (!a) return usage_err(err, errlen, "missing argument");
        if (!opts_done && !strcmp(a, "--")) { opts_done = 1; continue; }
        if (!opts_done && (!strcmp(a, "-h") || !strcmp(a, "--help"))) { out->cmd = CMD_HELP; return 0; }   /* "<command> --help" */
        if (opts_done) goto positional;
#define NEED() do { if (i + 1 >= argc || !argv[i + 1]) return usage_err(err, errlen, "option %s needs a value", a); } while (0)
        long v;
        if (!strcmp(a, "-o")) {
            NEED(); out->out = argv[++i];
        } else if (!strcmp(a, "--dest")) {
            NEED(); out->dest_prefix = argv[++i];
        }
        else if (!strcmp(a, "--comp")) {
            NEED(); tuning = 1;
            const char *c = argv[++i];
            if (!strcmp(c, "zlib")) out->copts.comp = PSARC_COMP_ZLIB;
            else if (!strcmp(c, "lzma")) out->copts.comp = PSARC_COMP_LZMA;
            else return usage_err(err, errlen, "--comp must be zlib or lzma");
        } else if (!strcmp(a, "--level")) {
            NEED(); tuning = 1;
            if (!parse_num(argv[++i], 0, 9, &v)) return usage_err(err, errlen, "--level must be 0-9");
            out->copts.level = (int)v;
        } else if (!strcmp(a, "--block-size")) {
            NEED(); tuning = 1;
            if (!parse_num(argv[++i], 1, 1 << 30, &v)) return usage_err(err, errlen, "--block-size must be between 1 and 1073741824");
            out->copts.block_size = (uint32_t)v;
        } else if (!strcmp(a, "--flags")) {
            NEED(); tuning = 1;
            if (!parse_num(argv[++i], 0, 3, &v)) return usage_err(err, errlen, "--flags must be 0-3 (1 = ignore case, 2 = absolute)");
            out->copts.flags = (uint32_t)v;
        }
        else if (!strcmp(a, "--arc-version")) {
            NEED(); tuning = 1;
            unsigned ma, mi; char tail; const char *vs = argv[++i];
            /* strictly MAJ.MIN: digits, one dot, nothing else */
            if (sscanf(vs, "%u.%u%c", &ma, &mi, &tail) != 2 || vs[0] == '.' || ma > 65535 || mi > 65535 || strspn(vs, "0123456789.") != strlen(vs))
                return usage_err(err, errlen, "--arc-version must look like 1.4");
            out->copts.version_major = (uint16_t)ma; out->copts.version_minor = (uint16_t)mi;
        }
        else if (!strcmp(a, "--entries")) out->entries = 1;
        else if (!strcmp(a, "--no-rebuild")) out->no_rebuild = 1;
        else if (!strcmp(a, "--no-progress")) out->no_progress = 1;
        else if (!strcmp(a, "-v")) out->verbose = 1;
        else if (a[0] == '-' && a[1] && !(a[1] >= '0' && a[1] <= '9')) return usage_err(err, errlen, "unknown option '%s'", a);   /* "-1" is a value (config expand-levels), not an option */
        else
positional:
        if (!out->archive && out->cmd != CMD_CONFIG) out->archive = a;
        else {
            if (out->nrest >= CLI_MAX_REST) return usage_err(err, errlen, "too many arguments");
            out->rest_buf[out->nrest++] = a;
        }
#undef NEED
    }
    out->tuning_given = tuning;
    if (tuning && out->cmd != CMD_CREATE) return usage_err(err, errlen, "tuning options (--comp, --level, --block-size, --flags, --arc-version) only apply to create; add/remove/replace keep the archive's own settings");
    if (out->entries && out->cmd != CMD_DUMP) return usage_err(err, errlen, "--entries only applies to dump");
    if (out->no_rebuild && out->cmd != CMD_CHECK) return usage_err(err, errlen, "--no-rebuild only applies to check");
    if (out->dest_prefix && out->cmd != CMD_ADD) return usage_err(err, errlen, "--dest only applies to add");
    if (out->out && (out->cmd == CMD_LIST || out->cmd == CMD_DUMP || out->cmd == CMD_CHECK || out->cmd == CMD_CONFIG || out->cmd == CMD_CREATE))
        return usage_err(err, errlen, "-o does not apply to this command");
    if (out->cmd != CMD_CONFIG && !out->archive) return usage_err(err, errlen, "no archive given");
    switch (out->cmd) {
    case CMD_LIST: case CMD_DUMP: case CMD_CHECK:
        if (out->nrest) return usage_err(err, errlen, "unexpected argument '%s'", out->rest[0]);
        break;
    case CMD_CREATE:
        if (out->nrest != 1) return usage_err(err, errlen, "create needs exactly one source directory");
        break;
    case CMD_ADD: case CMD_REMOVE:
        if (out->nrest < 1) return usage_err(err, errlen, "give at least one path");
        break;
    case CMD_REPLACE:
        if (out->nrest < 2 || out->nrest % 2) return usage_err(err, errlen, "replace takes pairs: ARCPATH FILE [ARCPATH FILE ...]");
        break;
    case CMD_CONFIG:
        if (out->nrest < 1) return usage_err(err, errlen, "config needs show, get, set or unset");
        break;
    default: break;
    }
    return 0;
}
