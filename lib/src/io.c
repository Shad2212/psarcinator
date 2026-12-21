/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <io.h>
#define fseek64 _fseeki64
#define ftell64 _ftelli64
#else
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#define fseek64 fseeko
#define ftell64 ftello
#endif

struct pio { FILE *f; uint64_t size; };

#ifdef _WIN32
/* Windows file APIs take UTF-16; the library speaks UTF-8 everywhere else, so every path is converted here.
   Invalid UTF-8 is rejected instead of being reinterpreted in the ANSI code page. */
static wchar_t *widen(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) { errno = EINVAL; return NULL; }
    wchar_t *w = psarc_malloc((size_t)n * sizeof *w);
    if (!w) { errno = ENOMEM; return NULL; }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n);
    return w;
}
static char *narrow(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = n > 0 ? psarc_malloc((size_t)n) : NULL;
    if (s) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}
#endif

FILE *pio_fopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t *w = widen(path), wm[8];
    if (!w) return NULL;
    size_t i = 0;
    for (; mode[i] && i < 7; i++) wm[i] = (wchar_t)mode[i];       /* modes are plain ASCII */
    wm[i] = 0;
    FILE *f = _wfopen(w, wm);
    free(w);
    return f;
#else
    return fopen(path, mode);
#endif
}

int pio_remove(const char *path) {
#ifdef _WIN32
    wchar_t *w = widen(path);
    if (!w) return -1;
    int r = _wremove(w);
    free(w);
    return r;
#else
    return remove(path);
#endif
}

/* Length of the root part of a path that mkdir must not try to create: "/", "C:/", "C:\\", "C:", or the
   "//server/share/" of a UNC path. 0 for ordinary relative paths. */
size_t pio_skip_root(const char *p) {
    if (!p[0]) return 0;
    int s0 = p[0] == '/' || p[0] == '\\', s1 = p[1] == '/' || p[1] == '\\';   /* p[1] is safe: p[0] != 0 */
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':')
        return p[2] == '/' || p[2] == '\\' ? 3 : 2;
    if (s0 && s1 && p[2] && p[2] != '/' && p[2] != '\\') {          /* UNC: skip server and share names */
        size_t i = 2;
        for (int part = 0; part < 2; part++) {
            while (p[i] && p[i] != '/' && p[i] != '\\') i++;
            if (p[i]) i++;
            if (part == 0 && !p[i]) return i;
        }
        return i;
    }
    return s0 ? 1 : 0;
}

psarc_err pio_open(const char *path, const char *mode, pio **out) {
    *out = NULL;
    FILE *f = pio_fopen(path, mode);
    if (!f) return psarc_fail(errno == EINVAL ? PSARC_E_ARG : PSARC_E_IO, "cannot open '%s': %s", path, strerror(errno));
    pio *p = psarc_calloc(1, sizeof *p);
    if (!p) { fclose(f); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    p->f = f;
    if (fseek64(f, 0, SEEK_END) == 0) { long long s = (long long)ftell64(f); p->size = s < 0 ? 0 : (uint64_t)s; }
    fseek64(f, 0, SEEK_SET);
    *out = p;
    return PSARC_OK;
}

void pio_close(pio *p) { if (p) { if (p->f) fclose(p->f); free(p); } }

psarc_err pio_seek(pio *p, uint64_t off) {
    if (fseek64(p->f, (long long)off, SEEK_SET) != 0) return psarc_fail(PSARC_E_IO, "seek failed: %s", strerror(errno));
    return PSARC_OK;
}

psarc_err pio_read_at(pio *p, uint64_t off, void *buf, size_t n) {
    if (n == 0) return PSARC_OK;
    if (off > p->size || n > p->size - off) return psarc_fail(PSARC_E_FORMAT, "read past end of file (offset %llu, %zu bytes)", (unsigned long long)off, n);
    psarc_err e = pio_seek(p, off);
    if (e) return e;
    if (fread(buf, 1, n, p->f) != n) return psarc_fail(PSARC_E_IO, "read failed: %s", strerror(errno));
    return PSARC_OK;
}

psarc_err pio_write(pio *p, const void *buf, size_t n) {
    if (n && fwrite(buf, 1, n, p->f) != n) return psarc_fail(PSARC_E_IO, "write failed: %s", strerror(errno));
    long long pos = (long long)ftell64(p->f);
    if (pos > 0 && (uint64_t)pos > p->size) p->size = (uint64_t)pos;
    return PSARC_OK;
}

uint64_t pio_size(pio *p) { return p->size; }

psarc_err pio_replace_file(const char *tmp, const char *dest) {
#ifdef _WIN32
    wchar_t *wt = widen(tmp), *wd = widen(dest);
    BOOL ok = wt && wd && MoveFileExW(wt, wd, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    free(wt); free(wd);
    if (!ok) return psarc_fail(PSARC_E_IO, "cannot replace '%s' (error %lu)", dest, GetLastError());
#else
    if (rename(tmp, dest) != 0) return psarc_fail(PSARC_E_IO, "cannot replace '%s': %s", dest, strerror(errno));
#endif
    return PSARC_OK;
}

psarc_err pio_mkdirs(const char *path) {
    size_t n = strlen(path);
    char *b = psarc_malloc(n + 2);
    if (!b) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    memcpy(b, path, n + 1);
    size_t root = pio_skip_root(path);                    /* never try to create "C:" or a UNC share */
    for (size_t i = root > 1 ? root : 1; i <= n; i++) {
        if (b[i] != '/' && b[i] != '\\' && b[i] != 0) continue;
        char c = b[i]; b[i] = 0;
#ifdef _WIN32
        wchar_t *wb = widen(b);
        int r = wb ? _wmkdir(wb) : -1;
        free(wb);
#else
        int r = mkdir(b, 0777);
#endif
        if (r != 0 && errno != EEXIST) { psarc_err e = psarc_fail(PSARC_E_IO, "cannot create directory '%s': %s", b, strerror(errno)); free(b); return e; }
        b[i] = c;
    }
    free(b);
    return PSARC_OK;
}

psarc_err pio_stat_regular(const char *path, uint64_t *size) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;
    wchar_t *wp = widen(path);
    BOOL ok = wp && GetFileAttributesExW(wp, GetFileExInfoStandard, &a);
    free(wp);
    if (!ok || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return psarc_fail(PSARC_E_IO, "'%s' is not a readable file", path);
    *size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
#else
    struct stat st;
    if (stat(path, &st) != 0) return psarc_fail(PSARC_E_IO, "cannot read '%s': %s", path, strerror(errno));
    if (!S_ISREG(st.st_mode)) return psarc_fail(PSARC_E_IO, "'%s' is not a regular file", path);
    *size = (uint64_t)st.st_size;
#endif
    return PSARC_OK;
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* Recursive directory walk calling cb for each file with its path relative to root. Uses wide-character
   APIs on Windows; the pattern buffer is heap allocated so deep paths do not overflow. */
static psarc_err walk(const char *root, const char *rel, pio_walk_cb cb, void *ud) {
    size_t rl = strlen(root), ql = strlen(rel);
    char *dir = psarc_malloc(rl + ql + 2);
    if (!dir) return psarc_fail(PSARC_E_NOMEM, "out of memory");
    snprintf(dir, rl + ql + 2, "%s%s%s", root, ql ? "/" : "", rel);
    char **names = NULL; size_t n = 0, cap = 0; int oom = 0;
#ifdef _WIN32
    size_t dl = strlen(dir);
    char *pat = psarc_malloc(dl + 3);                    /* heap: no fixed path-length limit */
    if (!pat) { free(dir); return psarc_fail(PSARC_E_NOMEM, "out of memory"); }
    snprintf(pat, dl + 3, "%s/*", dir);
    wchar_t *wpat = widen(pat);
    free(pat);
    WIN32_FIND_DATAW fd; HANDLE h = wpat ? FindFirstFileW(wpat, &fd) : INVALID_HANDLE_VALUE;
    free(wpat);
    if (h == INVALID_HANDLE_VALUE) { psarc_err e = psarc_fail(PSARC_E_IO, "cannot read directory '%s'", dir); free(dir); return e; }
    do {
        char *nm8 = narrow(fd.cFileName);
        if (!nm8) { oom = 1; break; }
        const char *nm = nm8;
#else
    DIR *d = opendir(dir);
    if (!d) { psarc_err e = psarc_fail(PSARC_E_IO, "cannot read directory '%s': %s", dir, strerror(errno)); free(dir); return e; }
    struct dirent *de;
    while ((de = readdir(d))) {
        const char *nm = de->d_name;
#endif
        if (!strcmp(nm, ".") || !strcmp(nm, "..")) {
#ifdef _WIN32
            free(nm8);
#endif
            continue;
        }
        if (n == cap) {
            char **nn = psarc_realloc(names, (cap ? cap * 2 : 16) * sizeof *names);
            if (!nn) { oom = 1;
#ifdef _WIN32
                free(nm8);
#endif
                break; }
            names = nn; cap = cap ? cap * 2 : 16;
        }
#ifdef _WIN32
        names[n] = nm8;                                  /* already a private copy */
#else
        if (!(names[n] = psarc_strdup(nm))) { oom = 1; break; }
#endif
        n++;
#ifdef _WIN32
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    }
    closedir(d);
#endif
    psarc_err e = oom ? psarc_fail(PSARC_E_NOMEM, "out of memory") : PSARC_OK;
    if (!oom) qsort(names, n, sizeof *names, cmp_str);
    for (size_t i = 0; i < n && !e; i++) {
        size_t nl = strlen(names[i]);
        char *crel = psarc_malloc(ql + nl + 2), *cfull = psarc_malloc(rl + ql + nl + 3);
        if (!crel || !cfull) { free(crel); free(cfull); e = psarc_fail(PSARC_E_NOMEM, "out of memory"); break; }
        snprintf(crel, ql + nl + 2, "%s%s%s", rel, ql ? "/" : "", names[i]);
        snprintf(cfull, rl + ql + nl + 3, "%s/%s", root, crel);
        uint64_t sz;
        if (pio_stat_regular(cfull, &sz) == PSARC_OK) { if (cb(crel, cfull, ud)) e = psarc_fail(PSARC_E_CANCELLED, "cancelled"); }
        else e = walk(root, crel, cb, ud) ;   /* directories recurse; unreadable specials are errors */
        free(crel); free(cfull);
    }
    for (size_t i = 0; i < n; i++) free(names[i]);
    free(names); free(dir);
    return e;
}

psarc_err pio_walk_files(const char *root, pio_walk_cb cb, void *ud) { return walk(root, "", cb, ud); }

/* Unique-name temp file: random suffix from the clock, pid and a counter; "wbx" makes creation fail instead of
   truncating a file that already has that name, so we simply try another name. */
psarc_err pio_make_temp(const char *near_path, char *out, size_t cap, pio **f) {
    static unsigned counter;
    for (int attempt = 0; attempt < 100; attempt++) {
#ifdef _WIN32
        unsigned long pid = GetCurrentProcessId();
#else
        unsigned long pid = (unsigned long)getpid();
#endif
        unsigned long long mix = (unsigned long long)time(NULL) * 6364136223846793005ULL + pid * 1442695040888963407ULL + (++counter) * 2654435761ULL + (unsigned long long)attempt;
        mix ^= mix >> 29;
        int n = snprintf(out, cap, "%s.%08llx.tmp", near_path, mix & 0xffffffffULL);
        if (n < 0 || (size_t)n >= cap) return psarc_fail(PSARC_E_ARG, "path too long");
        psarc_err e = pio_open(out, "wbx", f);
        if (e == PSARC_OK) return PSARC_OK;
        if (errno != EEXIST) return e;
    }
    return psarc_fail(PSARC_E_IO, "cannot create a temporary file next to '%s'", near_path);
}

psarc_err pio_sync(pio *p) {
    psarc_err e = pio_flush(p);
    if (e) return e;
#ifdef _WIN32
    if (!FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(p->f)))) return psarc_fail(PSARC_E_IO, "cannot sync file (error %lu)", GetLastError());
#else
    if (fsync(fileno(p->f)) != 0) return psarc_fail(PSARC_E_IO, "cannot sync file: %s", strerror(errno));
#endif
    return PSARC_OK;
}

void pio_copy_mode(const char *from, const char *to) {
#ifndef _WIN32
    struct stat st;
    if (stat(from, &st) == 0) (void)chmod(to, st.st_mode & 07777);
#else
    (void)from; (void)to;
#endif
}

psarc_err pio_flush(pio *p) {
    if (fflush(p->f) != 0 || ferror(p->f)) return psarc_fail(PSARC_E_IO, "write failed (disk full?): %s", strerror(errno));
    return PSARC_OK;
}
