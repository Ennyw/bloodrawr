// The bridge to libarchive (BSD licence, in `vendor/`), which reads and writes the archives.
// One job runs at a time on its own thread, so the window never waits. Paths are UTF-8 with either slash.
#include <archive.h>
#include <archive_entry.h>
#include <errno.h>
#include <locale.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "engine.h"
#include "locked.h"
#include "many.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef wchar_t pc;
#else
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
typedef char pc;
#endif

// bzip2 calls this only when it has found a bug in itself.
void bz_internal_error(int code) { (void)code; abort(); }

enum { EXTRACT = 0, TEST = 1, PACK = 2, LIST = 3, MEND = 4, BITE = 5 };
enum { BUSY = 0, DONE = 1, FAILED = 2, STOPPED = 3 };

static struct {
    int kind;
    char *path, *into, *names;
    atomic_int state, stop, permille;
    // Links and other odd things that were left out.
    uint32_t skipped;
    // The size of the archive, every volume of it.
    int64_t packed;
    // Whether `into` is a folder this job made, rather than one that was there.
    int made_into;
    char why[512];
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
    int running;
} job;

static char *copy(const uint8_t *s, size_t n) {
    char *out = malloc(n + 1);
    if (out) { memcpy(out, s, n); out[n] = 0; }
    return out;
}

// What went wrong, and which file it was about.
static void blame(const char *text, const char *name) {
    snprintf(job.why, sizeof job.why, name ? "%s\n%s" : "%s", text ? text : "unknown", name);
}

// A growing piece of text: the contents of an archive or a folder, a line each: size, time since 1970
// (0 when unknown), `d` or `f`, name.
typedef struct { char *at; size_t n, cap; } text;
static text list;
static int put(text *t, const char *s, size_t n) {
    if (t->n + n + 1 > t->cap) {
        size_t cap = (t->n + n) * 2 + 4096;
        char *g = realloc(t->at, cap);
        if (!g) return 0;
        t->at = g; t->cap = cap;
    }
    memcpy(t->at + t->n, s, n);
    t->n += n;
    t->at[t->n] = 0;
    return 1;
}
static int put_line(text *t, int64_t size, int64_t when, int dir, const char *name) {
    char head[80];
    int n = snprintf(head, sizeof head, "%lld %lld %c ", (long long)size, (long long)when, dir ? 'd' : 'f');
    return put(t, head, (size_t)n) && put(t, name, strlen(name)) && put(t, "\n", 1);
}

// ---------------------------------------------------------------- files

#ifdef _WIN32
// A wide path in Windows' long form, so names past 260 letters work.
static pc *native(const char *u) {
    int n = MultiByteToWideChar(CP_UTF8, 0, u, -1, NULL, 0);
    pc *w = malloc(((size_t)n + 5) * sizeof(pc)), *at = w;
    if (!w) return NULL;
    if (u[0] && u[1] == ':') { memcpy(w, L"\\\\?\\", 4 * sizeof(pc)); at = w + 4; }
    MultiByteToWideChar(CP_UTF8, 0, u, -1, at, n);
    for (pc *p = at; *p; p++) if (*p == L'/') *p = L'\\';
    return w;
}
static int make_dir(const pc *p) { return CreateDirectoryW(p, NULL) || GetLastError() == ERROR_ALREADY_EXISTS; }
static FILE *open_file(const pc *p) { return _wfopen(p, L"rb"); }
// Fails when there is already something there.
static FILE *new_file(const pc *p) { return _wfopen(p, L"wbx"); }
static void set_time(const pc *p, int64_t t) {
    ULARGE_INTEGER v; v.QuadPart = (ULONGLONG)(t + 11644473600LL) * 10000000ULL;
    FILETIME ft = {v.LowPart, v.HighPart};
    HANDLE h = CreateFileW(p, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) { SetFileTime(h, NULL, NULL, &ft); CloseHandle(h); }
}
static int64_t unix_time(FILETIME t) {
    return (int64_t)((((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime) / 10000000ULL) - 11644473600LL;
}
static int look(const pc *p, int64_t *size, int64_t *when, int *dir) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &d)) return 0;
    *size = ((int64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    *when = unix_time(d.ftLastWriteTime);
    *dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return 1;
}
static void drop_file(const pc *p) { DeleteFileW(p); }
static void drop_empty_dir(const pc *p) { RemoveDirectoryW(p); }

// Windows marks files from the internet with a hidden note, and warns before running them. What comes out
// of a marked archive gets the same note, so unpacking never washes a download clean.
static char note[2048];
static DWORD note_n;
static HANDLE open_note(const pc *p, int write) {
    size_t n = wcslen(p);
    pc *w = malloc((n + 17) * sizeof(pc));
    if (!w) return INVALID_HANDLE_VALUE;
    memcpy(w, p, n * sizeof(pc));
    memcpy(w + n, L":Zone.Identifier", 17 * sizeof(pc));
    HANDLE h = CreateFileW(w, write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ, NULL, write ? CREATE_ALWAYS : OPEN_EXISTING, 0, NULL);
    free(w);
    return h;
}
static void read_note(const pc *p) {
    HANDLE h = open_note(p, 0);
    note_n = 0;
    if (h == INVALID_HANDLE_VALUE) return;
    if (!ReadFile(h, note, sizeof note, &note_n, NULL)) note_n = 0;
    CloseHandle(h);
}
static int runs(const pc *p) { (void)p; return 0; }
static void let_run(FILE *f) { (void)f; }
static void write_note(const pc *p) {
    DWORD done;
    HANDLE h = note_n ? open_note(p, 1) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, note, note_n, &done, NULL);
    CloseHandle(h);
}
#else
static pc *native(const char *u) { return strdup(u); }
static int make_dir(const pc *p) { return mkdir(p, 0755) == 0 || errno == EEXIST; }
static FILE *open_file(const pc *p) { return fopen(p, "rb"); }
static FILE *new_file(const pc *p) { return fopen(p, "wbx"); }
static void set_time(const pc *p, int64_t t) { struct timeval v[2] = {{t, 0}, {t, 0}}; utimes(p, v); }
static int look(const pc *p, int64_t *size, int64_t *when, int *dir) {
    struct stat s;
    if (stat(p, &s)) return 0;
    *size = s.st_size; *when = s.st_mtime; *dir = S_ISDIR(s.st_mode);
    return 1;
}
static void drop_file(const pc *p) { unlink(p); }
static void drop_empty_dir(const pc *p) { rmdir(p); }
static void read_note(const pc *p) { (void)p; }
static void write_note(const pc *p) { (void)p; }
// Whether a file is a program, to anyone at all. Windows goes by the name instead.
static int runs(const pc *p) { struct stat s; return !stat(p, &s) && (s.st_mode & 0111); }
static void let_run(FILE *f) { struct stat s; if (!fstat(fileno(f), &s)) (void)fchmod(fileno(f), (s.st_mode & 0777) | ((s.st_mode & 0444) >> 2)); }
#endif

// One thing in a folder. `link` is a shortcut the disk itself follows, which could lead anywhere.
typedef struct { const char *name; int64_t size, when; int dir, link, hidden; } spot;

// Shows `see` everything in a folder until it says 0. 0 when the folder can't be read or `see` gave up.
static int each(const char *folder, int (*see)(void *, const spot *), void *with) {
    int ok = 1;
#ifdef _WIN32
    size_t n = strlen(folder);
    char *all = malloc(n + 3), name[1024];
    if (!all) return 0;
    memcpy(all, folder, n);
    strcpy(all + n, n && (folder[n - 1] == '/' || folder[n - 1] == '\\') ? "*" : "/*");
    pc *w = native(all);
    free(all);
    WIN32_FIND_DATAW d;
    HANDLE h = w ? FindFirstFileExW(w, FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH) : INVALID_HANDLE_VALUE;
    free(w);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    do {
        if (!WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, name, sizeof name, NULL, NULL)) continue;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        DWORD a = d.dwFileAttributes;
        // Files kept in OneDrive look a bit like links but aren't.
        int link = (a & FILE_ATTRIBUTE_REPARSE_POINT) && (d.dwReserved0 == IO_REPARSE_TAG_SYMLINK || d.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
        spot s = {name, ((int64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow, unix_time(d.ftLastWriteTime), (a & FILE_ATTRIBUTE_DIRECTORY) != 0, link,
            (a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0};
        ok = see(with, &s);
    } while (ok && FindNextFileW(h, &d));
    FindClose(h);
#else
    DIR *dir = opendir(folder);
    if (!dir) return 0;
    for (struct dirent *d; ok && (d = readdir(dir));) {
        if (!strcmp(d->d_name, ".") || !strcmp(d->d_name, "..")) continue;
        size_t n = strlen(folder) + strlen(d->d_name) + 2;
        char *full = malloc(n);
        struct stat st, at;
        snprintf(full, n, "%s/%s", folder, d->d_name);
        if (!lstat(full, &st) && !stat(full, &at)) {
            spot s = {d->d_name, at.st_size, at.st_mtime, S_ISDIR(at.st_mode), S_ISLNK(st.st_mode), d->d_name[0] == '.'};
            ok = see(with, &s);
        }
        free(full);
    }
    closedir(dir);
#endif
    return ok;
}

// Makes every folder in `path` after its first `from` letters. The last part is included when `all`.
static int make_dirs(char *path, size_t from, int all) {
    for (size_t i = from + 1; ; i++) {
        char c = path[i];
        if (c == '/' || (c == 0 && all)) {
            path[i] = 0;
            pc *p = native(path);
            int ok = p && make_dir(p);
            free(p);
            path[i] = c;
            if (!ok) return 0;
        }
        if (c == 0) return 1;
    }
}

// ---------------------------------------------------------------- names

#ifdef _WIN32
// Whether `s` has anything beyond plain English letters.
static int has_marks(const char *s) {
    int more = 0;
    for (; *s; s++) if ((unsigned char)*s > 127) more = 1;
    return more;
}
#endif

// The entry's name as UTF-8 with forward slashes, or that of the file it's a `twin` of. Or NULL.
static char *name_of(struct archive_entry *e, int twin) {
    char *out = NULL;
#ifdef _WIN32
    // Plenty of ZIPs and TARs hold UTF-8 names without saying so. Windows would misread those.
    const char *raw = twin ? archive_entry_hardlink(e) : archive_entry_pathname(e);
    if (raw && has_marks(raw) && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw, -1, NULL, 0) > 0) out = strdup(raw);
    const wchar_t *w = out ? NULL : twin ? archive_entry_hardlink_w(e) : archive_entry_pathname_w(e);
    if (w) {
        int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
        out = malloc((size_t)n + 1);
        if (out) WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL);
    }
#endif
    if (!out) {
        const char *s = twin ? archive_entry_hardlink_utf8(e) : archive_entry_pathname_utf8(e);
        if (!s) s = twin ? archive_entry_hardlink(e) : archive_entry_pathname(e);
        if (!s) return NULL;
        out = strdup(s);
    }
    if (!out) return NULL;
    for (char *p = out; *p; p++) if (*p == '\\' || *p == '\n' || *p == '\r') *p = *p == '\\' ? '/' : '_';
    while (out[0] == '.' && out[1] == '/') memmove(out, out + 2, strlen(out + 2) + 1);
    // ISOs and some TARs list the folder everything's in.
    if (!strcmp(out, ".")) { free(out); return NULL; }
    return out;
}

static int reserved(const char *s, size_t n) {
    char t[5] = {0};
    size_t k = 0;
    while (k < n && s[k] != '.') k++;
    while (k && s[k - 1] == ' ') k--;
    if (k != 3 && k != 4) return 0;
    for (size_t i = 0; i < k; i++) t[i] = (char)(s[i] | 32);
    if (k == 3) return !strcmp(t, "con") || !strcmp(t, "prn") || !strcmp(t, "aux") || !strcmp(t, "nul");
    return (!strncmp(t, "com", 3) || !strncmp(t, "lpt", 3)) && s[3] >= '0' && s[3] <= '9';
}

// A name inside an archive, made safe to write under a folder: it can't climb out, name a drive or a
// device, or use anything Windows refuses. Empty when nothing is left.
// `out` needs room for twice the name plus one.
static size_t safe(const char *in, char *out) {
    size_t o = 0;
    while (*in) {
        size_t n = strcspn(in, "/"), end = n;
        while (end && (in[end - 1] == '.' || in[end - 1] == ' ')) end--;
        if (end) {
            if (o) out[o++] = '/';
            if (reserved(in, end)) out[o++] = '_';
            for (size_t i = 0; i < end; i++) {
                unsigned char c = (unsigned char)in[i];
                out[o++] = (c < 32 || c == 127 || strchr("<>:\"|?*", c)) ? '_' : (char)c;
            }
        }
        in += n;
        if (*in) in++;
    }
    out[o] = 0;
    return o;
}

// `list` holds one name a line. An empty list wants everything; a folder's name wants what's in it.
static int wanted(const char *name, const char *list) {
    if (!*list) return 1;
    size_t have = strlen(name);
    while (*list) {
        size_t n = strcspn(list, "\n");
        if (n && have >= n && !memcmp(name, list, n) && (name[n] == 0 || name[n] == '/')) return 1;
        list += n;
        if (*list) list++;
    }
    return 0;
}

// ---------------------------------------------------------------- reading

// The path of volume `n`, from 0, of the archive `path` belongs to: `x.part1.rar`, `x.part2.rar`..., or
// `x.rar`, `x.r00`, `x.r01`..., or `x.7z.001`, `x.7z.002`... NULL when there can't be one.
static char *volume(const char *path, int n) {
    size_t len = strlen(path);
    char *out = malloc(len + 16);
    if (!out) return NULL;
    int rar = len > 4 && path[len - 4] == '.' && (path[len - 3] | 32) == 'r' && (path[len - 2] | 32) == 'a' && (path[len - 1] | 32) == 'r';
    size_t end = rar ? len - 4 : len, from = end;
    while (from && path[from - 1] >= '0' && path[from - 1] <= '9') from--;
    size_t digits = end - from;
    int numbered = rar && digits && digits < 6 && from >= 5 && path[from - 5] == '.' && (path[from - 4] | 32) == 'p' &&
        (path[from - 3] | 32) == 'a' && (path[from - 2] | 32) == 'r' && (path[from - 1] | 32) == 't';
    if (numbered || (!rar && digits == 3 && from && path[from - 1] == '.')) {
        memcpy(out, path, from);
        snprintf(out + from, len + 16 - from, "%0*d%s", (int)digits, n + 1, path + end);
    } else if (!n) {
        memcpy(out, path, len + 1);
    } else if (rar) {
        memcpy(out, path, end);
        snprintf(out + end, len + 16 - end, ".%c%02d", (path[len - 3] & 32 ? 'r' : 'R') + (n - 1) / 100, (n - 1) % 100);
    } else {
        free(out);
        return NULL;
    }
    return out;
}

// Windows' own discs are UDF, which libarchive can't read. All it finds is a note saying so.
static int only_udf(const pc *p) {
    FILE *f = open_file(p);
    char id[6] = {0};
    int udf = 0;
    if (!f) return 0;
    for (long at = 16; at < 32 && !udf; at++)
        udf = !fseek(f, at * 2048 + 1, SEEK_SET) && fread(id, 1, 5, f) == 5 && (!strcmp(id, "NSR02") || !strcmp(id, "NSR03"));
    fclose(f);
    if (!udf) return 0;
    struct archive *a = archive_read_new();
    struct archive_entry *e;
    int files = 0, note = 0;
    archive_read_support_format_iso9660(a);
#ifdef _WIN32
    int r = archive_read_open_filename_w(a, p, 65536);
#else
    int r = archive_read_open_filename(a, p, 65536);
#endif
    while (r == ARCHIVE_OK && files < 2) {
        int got = archive_read_next_header(a, &e);
        if (got != ARCHIVE_OK && got != ARCHIVE_WARN) break;
        if (archive_entry_filetype(e) == AE_IFDIR) continue;
        char *name = name_of(e, 0);
        files++;
        note = name && strlen(name) == 10 && (name[0] | 32) == 'r' && !strcmp(name + 6, name[0] == 'R' ? ".TXT" : ".txt");
        free(name);
    }
    archive_read_free(a);
    return files == 0 || (files == 1 && note);
}

// What the person typed to get into a ZIP. It's wiped as soon as it's done with, and goes nowhere else.
static char *secret;
void blood_rawr_secret(const uint8_t *text, size_t n) {
    if (secret) { for (volatile char *p = secret; *p; p++) *p = 0; free(secret); secret = NULL; }
    if (n) secret = copy(text, n);
}

// The locked RAR or 7z being read, where in it, and how many things have come out of it.
static veil *bare;
static int64_t under_at;
static uint64_t entry_no;
static la_ssize_t under_read(struct archive *a, void *with, const void **out) {
    static char room[262144];
    int64_t n = veil_read(bare, under_at, room, sizeof room);
    (void)with;
    if (n < 0) { archive_set_error(a, -1, "Truncated"); return -1; }
    under_at += n;
    *out = room;
    return (la_ssize_t)n;
}
static la_int64_t under_seek(struct archive *a, void *with, la_int64_t to, int from) {
    (void)a; (void)with;
    int64_t at = from == SEEK_SET ? to : from == SEEK_CUR ? under_at + to : veil_size(bare) + to;
    if (at < 0) return ARCHIVE_FATAL;
    return under_at = at;
}
static la_int64_t under_skip(struct archive *a, void *with, la_int64_t n) {
    (void)a; (void)with;
    if (n > veil_size(bare) - under_at) n = veil_size(bare) - under_at;
    under_at += n;
    return n;
}
static int under_close(struct archive *a, void *with) { (void)a; (void)with; veil_close(bare); bare = NULL; return ARCHIVE_OK; }

// Opens the volumes with their lock off. 1 when it did, 0 when there isn't one, -1 with `why` filled in.
static int unlock(struct archive *a, pc **parts, const int64_t *sizes, size_t n) {
    FILE **files = calloc(n, sizeof *files);
    size_t k = 0;
    int why = VEIL_NONE, r;
    if (!files) return 0;
    while (k < n && (files[k] = open_file(parts[k]))) k++;
    bare = k == n ? veil_open(files, sizes, n, secret, &why) : NULL;
    if (!bare) while (k) fclose(files[--k]);
    free(files);
    if (why == VEIL_WRONG) { blame("incorrect passphrase", NULL); return -1; }
    if (why == VEIL_OLD) { blame("ancient lock", NULL); return -1; }
    if (!bare) return 0;
    under_at = 0;
    archive_read_set_read_callback(a, under_read);
    archive_read_set_seek_callback(a, under_seek);
    archive_read_set_skip_callback(a, under_skip);
    archive_read_set_close_callback(a, under_close);
    archive_read_set_callback_data(a, NULL);
    r = archive_read_open1(a);
    if (r == ARCHIVE_OK) return 1;
    blame(veil_sure(bare) ? archive_error_string(a) : "incorrect passphrase", NULL);
    return -1;
}

// Something like `notes.txt.gz`: one squeezed file, which doesn't say what it's called.
static size_t lone(const char *path) {
    static const char *ends[] = {".gz", ".bz2", ".xz", ".zst"};
    size_t n = strlen(path);
    for (int i = 0; i < 4; i++) {
        size_t k = strlen(ends[i]), j = 0;
        if (n <= k) continue;
        while (j < k && (path[n - k + j] | 32) == (ends[i][j] | 32)) j++;
        if (j == k) return k;
    }
    return 0;
}
static char *lone_name(const char *path) {
    const char *slash = strrchr(path, '/'), *leaf = slash ? slash + 1 : path;
    size_t k = lone(path), n = strlen(leaf);
    char *out = strdup(n > k ? leaf : "file");
    if (out && n > k) out[n - k] = 0;
    return out;
}

// `all` gets the size of every volume together.
static struct archive *open_archive(int64_t *all) {
    struct archive *a = archive_read_new();
    if (secret) archive_read_add_passphrase(a, secret);
    archive_read_support_filter_gzip(a);
    archive_read_support_filter_bzip2(a);
    archive_read_support_filter_xz(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    archive_read_support_format_7zip(a);
    archive_read_support_format_zip(a);
    archive_read_support_format_tar(a);
    archive_read_support_filter_zstd(a);
    archive_read_support_filter_compress(a);
    archive_read_support_format_iso9660(a);
    archive_read_support_format_cab(a);
    archive_read_support_format_lha(a);
    archive_read_support_format_cpio(a);
    archive_read_support_format_ar(a);
    if (lone(job.path)) archive_read_support_format_raw(a);
    pc *parts[1001] = {0};
    static int64_t sizes[1001];
    entry_no = 0;
    size_t n = 0;
    *all = 0;
    for (; n < 1000; n++) {
        char *name = volume(job.path, (int)n);
        if (!name) break;
        pc *p = native(name);
        int64_t size, when;
        int dir;
        free(name);
        if (!p || !look(p, &size, &when, &dir)) { free(p); break; }
        if (!n) {
            if (only_udf(p)) { blame("udf", NULL); free(p); archive_read_free(a); return NULL; }
            read_note(p);
        }
        *all += size;
        sizes[n] = size;
        parts[n] = p;
    }
    if (secret && n) {
        int done = unlock(a, parts, sizes, n);
        if (done) {
            while (n) free(parts[--n]);
            if (done > 0) { *all = veil_size(bare); return a; }
            archive_read_free(a);
            return NULL;
        }
    }
#ifdef _WIN32
    int r = n ? archive_read_open_filenames_w(a, (const wchar_t **)parts, 262144) : ARCHIVE_FATAL;
#else
    int r = n ? archive_read_open_filenames(a, (const char **)parts, 262144) : ARCHIVE_FATAL;
#endif
    blame(n ? archive_error_string(a) : "gone", NULL);
    while (n) free(parts[--n]);
    if (r == ARCHIVE_OK) return a;
    archive_read_free(a);
    return NULL;
}

// 1 with an entry, 0 at the end, -1 with `why` filled in.
static int next(struct archive *a, struct archive_entry **e) {
    int r;
    do r = archive_read_next_header(a, e); while (r == ARCHIVE_RETRY);
    if (r == ARCHIVE_EOF) return 0;
    if (r == ARCHIVE_OK || r == ARCHIVE_WARN) {
        entry_no++;
        if (!archive_entry_is_encrypted(*e) || job.kind == LIST || secret) return 1;
        blame("password", NULL);
        return -1;
    }
    // A 7z with hidden names only shows it was the wrong password by making no sense.
    blame(bare && !veil_sure(bare) && !entry_no ? "incorrect passphrase" : archive_read_has_encrypted_entries(a) > 0 && !secret ? "password" : archive_error_string(a), NULL);
    return -1;
}

static char block[262144];
// Tells the RAR readers not to unpack a solid archive just to get to the next name.
int rawr_just_listing;
extern unsigned long crc32(unsigned long crc, const unsigned char *p, unsigned n);

// Reads one file out of the archive, into `f` when there is one. 0 when that went wrong.
static int pour(struct archive *a, FILE *f, const char *name, int64_t all) {
    unsigned long crc = 0;
    int again = 0;
    while (!job.stop) {
        la_ssize_t n = archive_read_data(a, block, sizeof block);
        if (!n) {
            if (!bare || veil_good(bare, entry_no - 1, (uint32_t)crc)) return 1;
            blame("data: crc", name);
            return 0;
        }
        // Some broken files say "try again" for ever.
        if (n == ARCHIVE_RETRY && again++ < 50) continue;
        if (n < 0) {
            char text[256];
            const char *said = archive_error_string(a);
            snprintf(text, sizeof text, "data: %s", said ? said : "");
            blame(text, name);
            return 0;
        }
        if (bare) crc = crc32(crc, (const unsigned char *)block, (unsigned)n);
        if (f && fwrite(block, 1, (size_t)n, f) != (size_t)n) { blame("no space", NULL); return 0; }
        if (all > 0) job.permille = (int)(archive_filter_bytes(a, -1) * 1000 / all);
    }
    return 0;
}

// A new file at `full`, whose folders exist, and its path. The folder was empty to begin with, so when the
// name is taken it's by this same archive: Windows sees `Me.txt` and `me.txt` as one. Then it's `me (2).txt`.
static FILE *fresh_file(const char *full, pc **out) {
    const char *leaf = strrchr(full, '/'), *dot = strrchr(leaf, '.');
    size_t len = strlen(full), stem = dot && dot > leaf + 1 ? (size_t)(dot - full) : len;
    char *other = malloc(len + 16);
    FILE *f = NULL;
    *out = native(full);
    if (*out) f = new_file(*out);
    for (int n = 2; !f && errno == EEXIST && other && n < 1000; n++) {
        free(*out);
        snprintf(other, len + 16, "%.*s (%d)%s", (int)stem, full, n, full + stem);
        *out = native(other);
        if (!*out) break;
        f = new_file(*out);
    }
    free(other);
    return f;
}

// How much of `into` goes before the slash. Only a root such as `C:/` comes with one of its own.
static size_t into_len(void) {
    size_t n = strlen(job.into);
    while (n && job.into[n - 1] == '/') n--;
    return n;
}

// `into` and a safe version of `name`, with room to spare. NULL when there's no safe version.
static char *place_for(const char *name) {
    size_t base = into_len();
    char *full = malloc(base + strlen(name) * 2 + 3);
    if (!full) return NULL;
    memcpy(full, job.into, base);
    full[base] = '/';
    if (safe(name, full + base + 1)) return full;
    free(full);
    return NULL;
}

// Puts one entry on disk bare `into`. `twin` is an earlier file it's a copy of, or NULL. 0 when that went wrong.
static int unpack(struct archive *a, struct archive_entry *e, const char *name, const char *twin, int dir, int64_t all) {
    char *full = place_for(name), *from = twin ? place_for(twin) : NULL;
    FILE *f = NULL, *source = NULL;
    pc *out = NULL;
    int ok = 1;
    if (from) {
        pc *p = native(from);
        source = p ? open_file(p) : NULL;
        free(p);
    }
    // The file it copies may not have been asked for.
    if (twin && !source) job.skipped++;
    else if (full) {
        if (!make_dirs(full, into_len(), dir)) { blame("mkdir", NULL); ok = 0; }
        else if (!dir && !(f = fresh_file(full, &out))) { blame("write", name); ok = 0; }
    }
    if (f) {
        if (source) {
            size_t n;
            while (ok && !job.stop && (n = fread(block, 1, sizeof block, source)) > 0)
                if (fwrite(block, 1, n, f) != n) { blame("no space", NULL); ok = 0; }
        } else ok = pour(a, f, name, all);
        if (ok && archive_entry_perm(e) & 0111) let_run(f);
        if (fclose(f) && ok) { blame("no space", NULL); ok = 0; }
        // Half a file is worse than none.
        if (!ok || job.stop) drop_file(out);
        else {
            write_note(out);
            if (archive_entry_mtime_is_set(e)) set_time(out, archive_entry_mtime(e));
        }
    }
    if (source) fclose(source);
    free(out); free(from); free(full);
    return ok;
}

// Whether an archive is locked and `secret` doesn't open it. Asked before anything is written, so that being wrong leaves nothing behind.
static int locked_out(void) {
    int64_t all = 0;
    struct archive *a = open_archive(&all);
    struct archive_entry *e;
    int out = 0, r = 0;
    // `why` says what's the matter.
    if (!a) return 1;
    int format = 0, sure = bare && veil_sure(bare);
    while (!job.stop && !out && !sure && (r = archive_read_next_header(a, &e)) >= ARCHIVE_WARN && r != ARCHIVE_EOF) {
        entry_no++;
        format = archive_format(a) & ARCHIVE_FORMAT_BASE_MASK;
        if (format != ARCHIVE_FORMAT_ZIP && format != ARCHIVE_FORMAT_7ZIP && format != ARCHIVE_FORMAT_RAR && format != ARCHIVE_FORMAT_RAR_V5) break;
        int shut = archive_entry_is_encrypted(e);
        if ((!shut && !bare) || archive_entry_filetype(e) == AE_IFDIR || (archive_entry_size_is_set(e) && archive_entry_size(e) == 0)) continue;
        if (!secret) { blame("password", NULL); out = 1; break; }
        // Only unpacking something tells. A few megabytes of sense is enough.
        la_ssize_t n = 0;
        unsigned long crc = 0;
        for (size_t had = 0; had < 8000000 && !job.stop; had += (size_t)n) {
            if ((n = archive_read_data(a, block, sizeof block)) <= 0) break;
            crc = crc32(crc, (const unsigned char *)block, (unsigned)n);
        }
        if (!n && bare && !veil_good(bare, entry_no - 1, (uint32_t)crc)) n = -1;
        if (n < 0 && n != ARCHIVE_RETRY) { blame("incorrect passphrase", NULL); out = 1; }
        break;
    }
    if (r < ARCHIVE_WARN && !out && !sure) {
        if (bare && !entry_no) { blame("incorrect passphrase", NULL); out = 1; }
        else if (!secret && archive_read_has_encrypted_entries(a) > 0) { blame("password", NULL); out = 1; }
    }
    archive_read_free(a);
    return out;
}

// ---------------------------------------------------------------- `.rawr` files, which the Blood side sees to

static int salvage;
static int is_rawr(const char *path) {
    size_t n = strlen(path);
    const char *e = n > 5 ? path + n - 5 : "";
    return e[0] == '.' && (e[1] | 32) == 'r' && (e[2] | 32) == 'a' && (e[3] | 32) == 'w' && (e[4] | 32) == 'r';
}

// What it said was wrong, after an `E`.
static void hear_sorry(char *out, size_t cap) {
    uint8_t b[4];
    out[0] = 0;
    if (!engine_hear(b, 4)) return;
    size_t n = b[0] | b[1] << 8 | b[2] << 16 | (size_t)b[3] << 24;
    if (n >= cap || !engine_hear(out, n)) n = 0;
    out[n] = 0;
}

// Has the engine do something and waits, minding how far it's got. 1 when it did, 0 with `why` filled in, -1 when it has to be stopped or went missing.
static int engine_job(const char *verb, const char *path, const char *into, const char *names) {
    char said[480];
    uint8_t b[8];
    int ok = -1;
    if (!engine_start(verb, path, into, secret ? secret : "", names)) { blame("trouble", NULL); return 0; }
    while (!job.stop && engine_hear(b, 1)) {
        if (b[0] == 'P' && engine_hear(b, 2)) job.permille = b[0] | b[1] << 8;
        else if (b[0] == 'L' && engine_hear(b, 4)) job.skipped = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
        else if (b[0] == 'Z') { ok = 1; break; }
        else if (b[0] == 'E') { hear_sorry(said, sizeof said); blame(said, NULL); ok = 0; break; }
        else break;
    }
    if (ok < 0) { engine_kill(); blame("trouble", NULL); }
    engine_end();
    return ok;
}

// Makes one, or mends one, at `out`, where there's nothing yet.
static int engine_make(const char *verb, const char *path, const char *out, const char *names) {
    pc *p = native(out);
    int64_t size, when;
    int dir, there = !p || look(p, &size, &when, &dir), ok = 0;
    if (there) blame("write", NULL);
    else {
        if (!strcmp(verb, "mend")) { pc *from = native(path); if (from) read_note(from); free(from); }
        ok = engine_job(verb, path, out, names);
        // It clears up after itself, unless it was cut off.
        if (ok < 0) drop_file(p);
        // A mended download is still a download.
        if (ok > 0 && !strcmp(verb, "mend")) write_note(p);
    }
    free(p);
    return ok > 0;
}

// Opens one for reading. 1 when it did, 0 when it's some other kind of archive with that name, -1 with `why` filled in.
static int engine_open(struct archive **a, int64_t *all) {
    char said[480];
    uint8_t b[8];
    int64_t when;
    int dir, r = 0;
    pc *p = native(job.path);
    *a = NULL;
    if (!p || !look(p, all, &when, &dir)) { free(p); blame("gone", NULL); return -1; }
    read_note(p);
    free(p);
    // Poking one is a chance to check the spare parts as well. Before unpacking all of one, it's worth knowing that it's
    // whole, so that it can be healed before anything is written. When it's past that, whatever's still good comes out.
    salvage = 0;
    if ((job.kind == TEST || (job.kind == EXTRACT && !*job.names)) && (r = engine_job(job.kind == TEST ? "check" : "look", job.path, "", "")) < 1) {
        if (r == 0 && !strcmp(job.why, "foreign")) { job.why[0] = 0; return 0; }
        if (r < 0 || job.kind == TEST || strcmp(job.why, "beyond")) return -1;
        salvage = 1;
    }
    job.permille = 0;
    bare = NULL;
    entry_no = 0;
    if (!engine_start(job.kind == LIST ? "list" : "read", job.path, "", secret ? secret : "", job.names)) { blame("trouble", NULL); return -1; }
    if (!engine_hear(b, 1) || (b[0] != 'K' && b[0] != 'E')) { engine_kill(); engine_end(); blame("damaged", NULL); return -1; }
    if (b[0] == 'E') {
        hear_sorry(said, sizeof said);
        engine_end();
        blame(said, NULL);
        return strcmp(said, "foreign") ? -1 : 0;
    }
    if (!engine_hear(b, 8)) { engine_kill(); engine_end(); blame("damaged", NULL); return -1; }
    if (job.kind != LIST) { *all = 0; for (int i = 7; i >= 0; i--) *all = *all << 8 | b[i]; }
    *a = engine_archive(job.kind == LIST);
    if (!*a) blame("memory", NULL);
    return *a ? 1 : -1;
}

static int read_job(void) {
    rawr_just_listing = job.kind == LIST;
    int64_t all;
    struct archive *a = NULL;
    int ours = is_rawr(job.path) ? engine_open(&a, &all) : 0;
    if (ours < 0) return 0;
    if (!ours) {
        if (job.kind != LIST && locked_out()) return 0;
        a = open_archive(&all);
    }
    if (!a) return 0;
    job.packed = all;
    if (job.kind == EXTRACT) {
        pc *p = native(job.into);
        int64_t size = 0, when = 0;
        int dir = 0;
        int there = p && look(p, &size, &when, &dir) && dir;
        int made = there || (p && make_dir(p));
        job.made_into = made && !there;
        free(p);
        if (!made) { blame("mkdir", NULL); archive_read_free(a); return 0; }
    }
    struct archive_entry *e;
    int r = 0, ok = 1, lost = 0;
    list.n = 0;
    while (ok && !job.stop && (r = next(a, &e)) > 0) {
        if (archive_format(a) == ARCHIVE_FORMAT_RAW && archive_filter_count(a) < 2) { blame("Unrecognized archive format", NULL); ok = 0; break; }
        char *name = archive_format(a) == ARCHIVE_FORMAT_RAW ? lone_name(job.path) : name_of(e, 0), *twin = NULL;
        // Some old archives don't say what a file is.
        int type = archive_entry_filetype(e), dir = type == AE_IFDIR, plain = type == AE_IFREG || !type;
        if (plain && archive_entry_hardlink_is_set(e) && archive_entry_size(e) == 0) twin = name_of(e, 1);
        if (all > 0) job.permille = (int)(archive_filter_bytes(a, -1) * 1000 / all);
        if (job.kind == LIST) {
            if (name && (dir || plain)) {
                ok = put_line(&list, archive_entry_size_is_set(e) ? archive_entry_size(e) : 0, archive_entry_mtime_is_set(e) ? archive_entry_mtime(e) : 0, dir, name);
                if (!ok) blame("memory", NULL);
            }
        } else if (name && wanted(name, job.names)) {
            // Links could point anywhere, so they are left out.
            if (!dir && !plain) job.skipped++;
            else if (job.kind == EXTRACT) ok = unpack(a, e, name, twin, dir, all);
            else if (plain && !twin) ok = pour(a, NULL, name, all);
        }
        if (!ok && ours && salvage && !job.stop && !strncmp(job.why, "data: crc", 9)) { lost++; ok = 1; }
        free(twin);
        free(name);
    }
    archive_read_free(a);
    if (lost && ok && r == 0) {
        char many[16];
        snprintf(many, sizeof many, "%d", lost);
        blame("lost", many);
        return 0;
    }
    return ok && r == 0;
}

// ---------------------------------------------------------------- writing a ZIP

// What goes in, as pairs of texts one after the other: where the file is, then its name in the ZIP. A name
// ending in `/` is an empty folder.
static text plan;
static int64_t plan_size;
typedef struct { const char *path, *name; int things; } place;

static int plan_put(const char *path, const char *name, const char *end) {
    int ok = put(&plan, path, strlen(path) + 1) && put(&plan, name, strlen(name)) && put(&plan, end, strlen(end) + 1);
    if (!ok) blame("memory", NULL);
    return ok;
}

static char *under(const char *folder, const char *name) {
    size_t n = strlen(folder), all = n + strlen(name) + 2;
    char *out = malloc(all);
    if (out) snprintf(out, all, n && folder[n - 1] == '/' ? "%s%s" : "%s/%s", folder, name);
    return out;
}

static int plan_spot(void *with, const spot *s) {
    place *in = with;
    if (job.stop) return 0;
    in->things++;
    if (s->link) { job.skipped++; return 1; }
    char *path = under(in->path, s->name), *name = under(in->name, s->name);
    int ok = 0;
    if (!path || !name) blame("memory", NULL);
    else if (s->dir) {
        place here = {path, name, 0};
        ok = each(path, plan_spot, &here);
        if (!ok && !job.why[0]) blame("read", s->name);
        if (ok && !here.things) ok = plan_put(path, name, "/");
    } else if (strcmp(path, job.path)) {
        plan_size += s->size;
        ok = plan_put(path, name, "");
    } else ok = 1;
    free(path);
    free(name);
    return ok;
}

// Follows every name in `job.names`, a line each, down to its files.
static int make_plan(void) {
    plan.n = 0;
    plan_size = 0;
    for (char *at = job.names; *at;) {
        size_t n = strcspn(at, "\n");
        int more = at[n] != 0;
        at[n] = 0;
#ifdef _WIN32
        for (char *p = at; *p; p++) if (*p == '\\') *p = '/';
#endif
        if (*at) {
            int64_t size, when;
            int dir;
            char *slash = strrchr(at, '/');
            const char *name = slash ? slash + 1 : at;
            pc *w = native(at);
            int ok = w && look(w, &size, &when, &dir);
            free(w);
            if (!ok) { blame("read", name); return 0; }
            if (dir) {
                place here = {at, name, 0};
                if (!each(at, plan_spot, &here)) { if (!job.why[0]) blame("read", name); return 0; }
                if (!here.things && !plan_put(at, name, "/")) return 0;
            } else {
                plan_size += size;
                if (!plan_put(at, name, "")) return 0;
            }
        }
        at += n + (size_t)more;
    }
    if (!plan.n) { blame("empty", NULL); return 0; }
    return 1;
}

static int pack_one(struct archive *a, struct archive_entry *e, const char *path, const char *name, int64_t *sofar) {
    size_t len = strlen(name);
    int64_t size, when;
    int dir, ok = 1;
    pc *w = native(path);
    if (!w || !look(w, &size, &when, &dir)) { free(w); blame("read", name); return 0; }
    int folder = len && name[len - 1] == '/';
    FILE *f = folder ? NULL : open_file(w);
    int program = !folder && runs(w);
    free(w);
    if (!f && !folder) { blame("read", name); return 0; }
    archive_entry_clear(e);
    archive_entry_set_pathname_utf8(e, name);
    archive_entry_set_filetype(e, folder ? AE_IFDIR : AE_IFREG);
    archive_entry_set_perm(e, folder || program ? 0755 : 0644);
    archive_entry_set_size(e, folder ? 0 : size);
    archive_entry_set_mtime(e, when, 0);
    if (archive_write_header(a, e) < ARCHIVE_WARN) { blame(archive_error_string(a), name); ok = 0; }
    size_t got;
    while (ok && f && !job.stop && (got = fread(block, 1, sizeof block, f)) > 0) {
        if (archive_write_data(a, block, got) < 0) { blame("no space", NULL); ok = 0; }
        *sofar += (int64_t)got;
        if (plan_size > 0) job.permille = (int)(*sofar * 1000 / plan_size);
    }
    if (f && ferror(f) && ok) { blame("read", name); ok = 0; }
    if (f) fclose(f);
    return ok;
}

static int pack_job(void) {
    if (is_rawr(job.path)) return engine_make("make", "", job.path, job.names);
    if (!make_plan() || job.stop) return 0;
    struct archive *a = archive_write_new();
    struct archive_entry *e = archive_entry_new2(a);
    archive_write_set_format_zip(a);
    archive_write_set_options(a, "zip:hdrcharset=UTF-8");
    // With a password everything in it is locked with AES-256. The names still show, as they do in any ZIP.
    int shut = secret != NULL;
    if (shut && (archive_write_set_options(a, "zip:encryption=aes256") != ARCHIVE_OK || archive_write_set_passphrase(a, secret) != ARCHIVE_OK)) {
        blame("no lock", NULL);
        archive_entry_free(e);
        archive_write_free(a);
        return 0;
    }
    archive_write_set_bytes_in_last_block(a, 1);
    pc *p = native(job.path);
#ifdef _WIN32
    int ok = archive_write_open_filename_w(a, p) == ARCHIVE_OK;
#else
    int ok = archive_write_open_filename(a, p) == ARCHIVE_OK;
#endif
    if (!ok) blame("write", NULL);
    int64_t sofar = 0;
    for (size_t at = 0; ok && !job.stop && at < plan.n;) {
        const char *path = plan.at + at, *name = path + strlen(path) + 1;
        at = (size_t)(name - plan.at) + strlen(name) + 1;
        ok = pack_one(a, e, path, name, &sofar);
    }
    if (archive_write_close(a) != ARCHIVE_OK && ok) { blame("no space", NULL); ok = 0; }
    archive_entry_free(e);
    archive_write_free(a);
    many_rest();
    ok = ok && !job.stop;
    if (!ok) drop_file(p);
    free(p);
    return ok;
}

// ---------------------------------------------------------------- what Blood calls

#ifdef _WIN32
static DWORD WINAPI work(LPVOID unused)
#else
static void *work(void *unused)
#endif
{
    (void)unused;
    int ok = job.kind == PACK ? pack_job() : job.kind == MEND ? engine_make("mend", job.path, job.into, "") : job.kind == BITE ? engine_make("bite", job.path, job.into, "") : read_job();
    if (!ok && job.kind == EXTRACT && job.made_into) {
        // Goes only when nothing was put in it.
        pc *p = native(job.into);
        if (p) drop_empty_dir(p);
        free(p);
    }
    job.state = job.stop ? STOPPED : ok ? DONE : FAILED;
    return 0;
}

// Asks the job to stop at the next chance. It has when `state` says so.
void blood_rawr_stop(void) { job.stop = 1; if (job.state == BUSY) engine_kill(); }

// How the job is doing, once it's finished or after waiting this long.
uint32_t blood_rawr_state(uint32_t wait_ms) {
    if (job.running && wait_ms) {
#ifdef _WIN32
        WaitForSingleObject(job.thread, wait_ms);
#else
        for (uint32_t i = 0; i < wait_ms && job.state == BUSY; i++) usleep(1000);
#endif
    }
    return (uint32_t)job.state;
}

// Starts a job. The one before must have finished.
uint32_t blood_rawr_work(uint32_t kind, const uint8_t *path, size_t path_n, const uint8_t *into, size_t into_n, const uint8_t *names, size_t names_n) {
    if (job.running) {
        if (job.state == BUSY) return 0;
#ifdef _WIN32
        WaitForSingleObject(job.thread, INFINITE);
        CloseHandle(job.thread);
#else
        pthread_join(job.thread, NULL);
#endif
        job.running = 0;
    }
    free(job.path); free(job.into); free(job.names);
    job.kind = (int)kind;
    job.path = copy(path, path_n);
    job.into = copy(into, into_n);
    job.names = copy(names, names_n);
    if (!job.path || !job.into || !job.names) return 0;
    for (char *p = job.path; *p; p++) if (*p == '\\') *p = '/';
    for (char *p = job.into; *p; p++) if (*p == '\\') *p = '/';
    job.state = BUSY; job.stop = 0; job.permille = 0; job.skipped = 0; job.made_into = 0; job.why[0] = 0;
#ifdef _WIN32
    job.thread = CreateThread(NULL, 4 << 20, work, NULL, 0, NULL);
    job.running = job.thread != NULL;
#else
    setlocale(LC_CTYPE, "C.UTF-8");
    job.running = pthread_create(&job.thread, NULL, work, NULL) == 0;
#endif
    return (uint32_t)job.running;
}

uint32_t blood_rawr_permille(void) { int p = job.permille; return p < 0 ? 0 : p > 1000 ? 1000 : (uint32_t)p; }
uint32_t blood_rawr_skipped(void) { return job.skipped; }
uint64_t blood_rawr_packed(void) { return (uint64_t)job.packed; }

uint64_t blood_rawr_why(uint8_t *out, size_t cap) {
    size_t n = strlen(job.why);
    if (n > cap) n = cap;
    memcpy(out, job.why, n);
    return n;
}

// What's at a path: 0 nothing, 1 a file, 2 a folder.
uint32_t blood_rawr_look(const uint8_t *path, size_t path_n) {
    int64_t size, when;
    int dir = 0;
    char *u = copy(path, path_n);
    pc *p = u ? native(u) : NULL;
    int found = p && look(p, &size, &when, &dir);
    free(p);
    free(u);
    return found ? dir ? 2 : 1 : 0;
}

static int seen(void *with, const spot *s) { return s->hidden || put_line(with, s->size, s->when, s->dir, s->name); }

// Lists a folder. How many bytes `take_list` will give, or all ones when it can't be read.
uint64_t blood_rawr_folder(const uint8_t *path, size_t path_n) {
    list.n = 0;
    char *p = copy(path, path_n);
    int ok = p && each(p, seen, &list);
    free(p);
    return ok ? list.n : UINT64_MAX;
}

// The last list made, by a folder or a `LIST` job. Copied only when it all fits.
uint64_t blood_rawr_take_list(uint8_t *out, size_t cap) {
    if (list.n <= cap && list.n) memcpy(out, list.at, list.n);
    return list.n;
}
