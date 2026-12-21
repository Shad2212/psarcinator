/* SPDX-License-Identifier: GPL-3.0-or-later */
/* libpsarc public API. Grows task by task. */
#ifndef PSARC_H
#define PSARC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PSARC_OK = 0,
    PSARC_E_IO,
    PSARC_E_FORMAT,
    PSARC_E_UNSUPPORTED,
    PSARC_E_NOTFOUND,
    PSARC_E_EXISTS,
    PSARC_E_CANCELLED,
    PSARC_E_ARG,
    PSARC_E_NOMEM,
    PSARC_E_REOPEN        /* psarc_save wrote the file correctly but could not reopen it: the handle is empty, reopen the path */
} psarc_err;

const char *psarc_strerror(psarc_err e);
/* Message describing the most recent failure on this thread. */
const char *psarc_last_message(void);

typedef void (*psarc_log_fn)(const char *msg, void *ud);
void psarc_set_log(psarc_log_fn fn, void *ud);

/* ---- Archives ---- */
typedef struct psarc psarc_t;
typedef enum { PSARC_COMP_ZLIB, PSARC_COMP_LZMA } psarc_comp;
enum { PSARC_FLAG_IGNORECASE = 1, PSARC_FLAG_ABSOLUTE = 2 };

/* How a manifest path is turned into the string whose MD5 is the TOC digest.
   case_mode: 0 as stored, 1 upper, 2 lower. leading_slash: 1 = hashed string starts with '/'
   (added if missing), 0 = no leading '/' (stripped if present). detected: 1 if verified against
   the archive's own entries, 0 if this is only a flags-based default. */
typedef struct { int case_mode; int leading_slash; int detected; } psarc_hash_rule;

typedef struct {
    uint16_t version_major, version_minor;
    psarc_comp comp;
    uint32_t flags, block_size;
    uint32_t toc_length, toc_entry_size;
    size_t entry_count;          /* excludes the manifest */
    int block_width;             /* bytes per block-table entry */
    psarc_hash_rule hash_rule;
    size_t shared_entry_count;   /* entries whose data is also referenced by another entry */
    uint64_t file_size;
    int unverified;              /* settings not verified against real archives: version != 1.4, flags != 3, lzma, or block size > 65536 */
} psarc_info;

psarc_err psarc_open(const char *path, psarc_t **out);
void psarc_close(psarc_t *);
void psarc_get_info(const psarc_t *, psarc_info *out);
size_t psarc_entry_count(const psarc_t *);
void psarc_hash_path(const psarc_hash_rule *, const char *path, uint8_t out[16]);

/* ---- Entries and extraction ---- */
typedef enum { PSARC_STORE_EMPTY, PSARC_STORE_RAW, PSARC_STORE_COMPRESSED, PSARC_STORE_MIXED } psarc_store;
typedef struct { const char *path; uint64_t size; psarc_store store; int shared; int modified; } psarc_entry_info;
/* sink returns nonzero to abort the read (-> PSARC_E_CANCELLED) */
typedef int (*psarc_sink_fn)(const void *buf, size_t n, void *ud);
/* progress returns nonzero to cancel. Called at the start (done = 0), after every block, and at the end. */
typedef int (*psarc_progress_fn)(uint64_t done, uint64_t total, const char *current, void *ud);

psarc_err psarc_entry_get(const psarc_t *, size_t idx, psarc_entry_info *out);
/* Number of entries matching path (case-insensitively in ignore-case archives; leading '/' optional).
   Up to cap indices are written to idx_out. */
size_t psarc_find(const psarc_t *, const char *path, size_t *idx_out, size_t cap);
psarc_err psarc_read_entry(psarc_t *, size_t idx, psarc_sink_fn sink, void *ud);
/* Extracts one entry to dest_dir/<path>, creating parent directories. Unsafe paths (.. components,
   drive prefixes) are rejected with PSARC_E_FORMAT. */
psarc_err psarc_extract_entry(psarc_t *, size_t idx, const char *dest_dir);
/* Validates every path first (nothing is written if any is unsafe), then extracts everything. */
psarc_err psarc_extract_all(psarc_t *, const char *dest_dir, psarc_progress_fn, void *ud);
/* Same for a selection of entry indices (PSARC_E_ARG if one is out of range). */
psarc_err psarc_extract_entries(psarc_t *, const size_t *idx, size_t n, const char *dest_dir, psarc_progress_fn, void *ud);

/* ---- Editing (in memory; nothing touches the archive on disk until psarc_save) ---- */
/* PSARC_E_EXISTS if the path is already present (case-insensitively in ignore-case archives) —
   the message says to use replace. Paths are normalised ('\\' -> '/', leading '/' per the archive's
   absolute flag); empty paths and '..' components are PSARC_E_ARG. Modified entries report
   PSARC_STORE_RAW until they are saved. */
psarc_err psarc_add_file(psarc_t *, const char *arc_path, const char *disk_path);
/* Adds every regular file under disk_dir as arc_prefix/<relative path>. All-or-nothing:
   any collision aborts with nothing added (*added = 0). */
psarc_err psarc_add_tree(psarc_t *, const char *arc_prefix, const char *disk_dir, size_t *added);
/* Remove/replace affect only the matching path(s) (all copies if a path is listed more than once);
   PSARC_E_NOTFOUND if none. Data shared with other entries is never touched: those entries keep it. */
psarc_err psarc_remove(psarc_t *, const char *arc_path, size_t *removed);
/* Renames/moves an entry, or a whole folder when `from` is a directory prefix (component-boundary match); `to`
   is the new path or prefix, normalised like add paths. Atomic: all new paths are validated first and nothing
   changes on failure. Entries keep their manifest position and data; digests are recomputed with the detected
   hash rule (PSARC_E_UNSUPPORTED if it was not detected). PSARC_E_EXISTS when a target already exists (also
   case-folded on ignore-case archives, unless that entry is itself being renamed, so case-only renames work) or
   would clash with a folder of the same name; PSARC_E_ARG for invalid names or moving a folder into itself;
   PSARC_E_NOTFOUND when nothing matches; to == from is OK with *renamed = 0. */
psarc_err psarc_rename(psarc_t *, const char *from, const char *to, size_t *renamed);
/* Indices of every entry matching an exact path or a directory prefix (component boundary: "/dir" matches
   "/dir/x" but not "/dirx/y"; leading and trailing slashes optional). Returns the count; *idx_out receives a
   malloc'd array (caller frees; NULL when 0 or out of memory with count 0). No cap. */
size_t psarc_select(const psarc_t *, const char *path_or_dir, size_t **idx_out);
psarc_err psarc_replace(psarc_t *, const char *arc_path, const char *disk_path, size_t *replaced);
int psarc_is_modified(const psarc_t *);

/* ---- Creating and saving ---- */
typedef struct {
    psarc_comp comp;
    int level;                   /* 0-9 */
    uint32_t block_size;
    uint32_t flags;              /* PSARC_FLAG_* bits only */
    const char *store_exts;      /* comma-separated extensions stored raw, no dots ("bik,mp3") */
    uint16_t version_major, version_minor;   /* header version; major must be 1; anything but 1.4 is unverified */
} psarc_create_options;
/* zlib, level 9, 65536, flags 3, "bik,mp3", version 1.4 (the version MotorStorm Apocalypse uses) */
void psarc_create_defaults(psarc_create_options *out);
/* New empty in-memory archive. PSARC_E_ARG for invalid options. Unverified settings are reported in
   psarc_info.unverified and logged through the log hook. */
psarc_err psarc_new(const psarc_create_options *, psarc_t **out);
/* Rebuilds the archive into dest_path (NULL = the path it was opened/last saved from): writes dest_path+".tmp",
   then replaces dest_path. Untouched entries' stored blocks are copied verbatim (no recompression); new and
   replaced files use the archive's compression, level and block size; files under 100 bytes, empty files and
   files whose extension is in store_exts are stored raw. On success the handle represents the saved file
   (edits cleared). On any failure, including cancellation, dest_path is untouched, no temp file is left, and
   the handle keeps its pending edits. */
psarc_err psarc_save(psarc_t *, const char *dest_path, psarc_progress_fn, void *ud);

/* ---- Integrity check ---- */
typedef struct {
    size_t entries_checked, entries_failed;
    int content_identical;   /* every path reads back identically (after a rebuild, if one was done) */
    int bytes_identical;     /* the rebuilt file is byte-for-byte the original (informational, never a failure) */
    int rebuilt;             /* a rebuild comparison was performed */
    char first_failure[512];
} psarc_check_report;
/* Reads and decodes every entry. With do_rebuild, also rebuilds the archive to a temporary file beside it
   ("<path>.check", removed afterwards; needs one extra archive of disk space) and compares every entry by
   streaming. Returns PSARC_OK when nothing failed and content is identical; PSARC_E_FORMAT when an entry is
   corrupt or differs; PSARC_E_ARG for a handle with pending edits or no file. The handle itself is untouched. */
psarc_err psarc_check(psarc_t *, int do_rebuild, psarc_check_report *out, psarc_progress_fn, void *ud);

/* ---- Shared user settings (CLI and GUI use the same file) ---- */
typedef enum { PSARC_SAVE_IN_PLACE = 0, PSARC_SAVE_BUILD_DIR = 1 } psarc_save_mode;
typedef enum { PSARC_UNITS_BYTES = 0, PSARC_UNITS_IEC, PSARC_UNITS_SI_BINARY, PSARC_UNITS_DECIMAL } psarc_size_units;
typedef struct {
    char extract_dir[1024];       /* empty string = unset */
    char build_dir[1024];         /* empty string = unset */
    psarc_save_mode save_mode;    /* where the GUI's Save writes; default in place */
    int log_enabled;              /* GUI log files; default 1 */
    int expand_levels;            /* GUI tree depth: -1 collapse all, 0 expand all, 1..10 levels; default 2 */
    psarc_size_units size_units;  /* GUI size display; default PSARC_UNITS_SI_BINARY */
} psarc_settings;
/* Fills every field with its default. Callers load (or default) first and change only their own keys. */
void psarc_settings_defaults(psarc_settings *out);
/* Text access by key name ("save_mode", "expand-levels" ...; '-' and '_' are interchangeable). set validates the
   value and returns PSARC_E_ARG for an unknown key or a bad value; unset restores the key's default;
   get writes the textual value (PSARC_E_ARG for an unknown key or a small buffer). */
psarc_err psarc_settings_get(const psarc_settings *, const char *key, char *buf, size_t cap);
psarc_err psarc_settings_set(psarc_settings *, const char *key, const char *value);
psarc_err psarc_settings_unset(psarc_settings *, const char *key);
/* Config file used for writing: env PSARCINATOR_CONFIG, else PSARC_CONFIG, else
   $XDG_CONFIG_HOME/psarcinator/config.ini or ~/.config/psarcinator/config.ini (Linux/BSD),
   ~/Library/Application Support/psarcinator/config.ini (macOS), %APPDATA%\\psarcinator\\config.ini (Windows).
   Loading additionally falls back to the old default location (same places, "psarc" instead of "psarcinator")
   when the new file does not exist; the old file is never modified. */
psarc_err psarc_settings_path(char *buf, size_t cap);
psarc_err psarc_settings_load(psarc_settings *out);          /* a missing file gives the defaults and PSARC_OK */
psarc_err psarc_settings_save(const psarc_settings *);       /* creates the directory; temp file + rename; writes every key */
/* Where to extract: explicit_out as given; else <extract_dir>/<archive name without extension>; else
   ./<archive name without extension>. PSARC_E_ARG if buf is too small. Creates nothing. */
psarc_err psarc_resolve_extract_dir(const psarc_settings *, const char *archive_path, const char *explicit_out, char *buf, size_t cap);
/* Where to write a new archive: a path with a directory part is used as given; a bare file name goes to
   <build_dir>/<name> when build_dir is set, else stays as given (current directory). */
psarc_err psarc_resolve_build_path(const psarc_settings *, const char *requested, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
