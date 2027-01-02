// Walks an archive one entry at a time, and into the archives inside it. It only reads: nothing here writes to
// the disk. An inner archive is held in memory, so there's a limit on its size. One walk at a time.
#include "unpack.c"
#include "locked.h"
extern unsigned long crc32(unsigned long crc, const unsigned char *p, unsigned n);

// How deep archives can be inside each other.
enum { DEEP = 6 };
enum { ENTRY = 1, OVER = 0, UP = 2, UP_BROKEN = 3, BROKEN = 4 };
enum { IS_DIR = 1, IS_FILE = 2, IS_LINK = 4, IS_LOCKED = 8 };

typedef struct {
    struct archive *a;
    struct archive_entry *e;
    char *name;
    uint8_t *mem;
    size_t mem_n, mem_at;
    // The first entry has been read already, with this result.
    int early, early_r;
    // The one name to use when the format has none.
    char *only;
} level;
static level deck[DEEP];
static int depth;
static char *secret;

// A locked RAR or 7z on disk, read as if it wasn't.
int rawr_just_listing;
static veil *bare;
static int64_t under_at;
static unsigned long crc_now;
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

static la_ssize_t mem_read(struct archive *a, void *with, const void **out) {
    level *l = with;
    (void)a;
    size_t n = l->mem_n - l->mem_at;
    if (n > 65536) n = 65536;
    *out = l->mem + l->mem_at;
    l->mem_at += n;
    return (la_ssize_t)n;
}
static la_int64_t mem_seek(struct archive *a, void *with, la_int64_t by, int from) {
    level *l = with;
    (void)a;
    int64_t to = by + (from == SEEK_CUR ? (int64_t)l->mem_at : from == SEEK_END ? (int64_t)l->mem_n : 0);
    if (to < 0 || to > (int64_t)l->mem_n) return ARCHIVE_FATAL;
    l->mem_at = (size_t)to;
    return to;
}

static struct archive *new_reader(int raw) {
    struct archive *a = archive_read_new();
    if (!a) return NULL;
    archive_read_support_filter_gzip(a);
    archive_read_support_filter_bzip2(a);
    archive_read_support_filter_xz(a);
    archive_read_support_filter_zstd(a);
    archive_read_support_filter_compress(a);
    if (raw) archive_read_support_format_raw(a);
    else {
        archive_read_support_format_rar(a);
        archive_read_support_format_rar5(a);
        archive_read_support_format_7zip(a);
        archive_read_support_format_zip(a);
        archive_read_support_format_tar(a);
        archive_read_support_format_cab(a);
        archive_read_support_format_iso9660(a);
        archive_read_support_format_lha(a);
        archive_read_support_format_cpio(a);
        archive_read_support_format_ar(a);
    }
    if (secret && *secret) archive_read_add_passphrase(a, secret);
    return a;
}

static void close_level(void) {
    level *l = &deck[--depth];
    if (l->a) archive_read_free(l->a);
    free(l->name);
    free(l->only);
    free(l->mem);
    memset(l, 0, sizeof *l);
}

static int fine(int r) { return r == ARCHIVE_OK || r == ARCHIVE_WARN; }

// "logs/app.log.gz" -> "app.log"
static char *squeezed_name(const char *path) {
    const char *slash = path ? strrchr(path, '/') : NULL, *leaf = slash ? slash + 1 : path ? path : "";
    char *out = strdup(*leaf ? leaf : "data"), *dot = out ? strrchr(out, '.') : NULL;
    if (dot && dot > out) *dot = 0;
    return out;
}

// Opens what's in `mem`, or the file at `job.path`, as a new level. Something like `log.txt.gz` holds no names,
// just one squeezed file: `raw` is for those.
static int open_level(uint8_t *mem, size_t mem_n) {
    level *l = &deck[depth++];
    memset(l, 0, sizeof *l);
    l->mem = mem; l->mem_n = mem_n;
    for (int raw = 0; raw < 2; raw++) {
        l->mem_at = 0;
        l->a = new_reader(raw);
        if (!l->a) { blame("memory", NULL); break; }
        int r;
        if (mem) {
            archive_read_set_seek_callback(l->a, mem_seek);
            r = archive_read_open(l->a, l, NULL, mem_read, NULL);
        } else {
            pc *parts[1001] = {0};
            static int64_t sizes[1001];
            size_t n = 0;
            entry_no = 0;
            crc_now = 0;
            job.packed = 0;
            for (; n < 1000; n++) {
                char *name = volume(job.path, (int)n);
                pc *p = name ? native(name) : NULL;
                int64_t size, when;
                int dir;
                free(name);
                if (!p || !look(p, &size, &when, &dir) || dir) { free(p); break; }
                job.packed += size;
                sizes[n] = size;
                parts[n] = p;
            }
            if (!n) { blame("gone", NULL); break; }
            int done = secret && *secret && !raw ? unlock(l->a, parts, sizes, n) : 0;
            if (done) {
                while (n) free(parts[--n]);
                if (done < 0) break;
                r = ARCHIVE_OK;
            } else
#ifdef _WIN32
            r = archive_read_open_filenames_w(l->a, (const wchar_t **)parts, 262144);
#else
            r = archive_read_open_filenames(l->a, (const char **)parts, 262144);
#endif
            while (n) free(parts[--n]);
        }
        if (fine(r)) {
            do r = archive_read_next_header(l->a, &l->e); while (r == ARCHIVE_RETRY);
            if (fine(r) || r == ARCHIVE_EOF) {
                if (raw) l->only = squeezed_name(depth > 1 ? deck[depth - 2].name : job.path);
                l->early = 1; l->early_r = r;
                return 1;
            }
        }
        blame(bare && !mem && !veil_sure(bare) ? "incorrect passphrase" : archive_read_has_encrypted_entries(l->a) > 0 ? "password" : archive_error_string(l->a), NULL);
        int squeezed = archive_filter_count(l->a) > 1 && strstr(job.why, "nrecognized");
        archive_read_free(l->a);
        l->a = NULL;
        if (!squeezed) break;
    }
    close_level();
    return 0;
}

void blood_rawr_close(void) { while (depth) close_level(); }

// Starts a walk through the archive at `path`. 0 when it won't open.
uint32_t blood_rawr_open(const uint8_t *path, size_t path_n, const uint8_t *pass, size_t pass_n) {
    blood_rawr_close();
#ifndef _WIN32
    setlocale(LC_CTYPE, "C.UTF-8");
#endif
    free(job.path); free(secret);
    job.path = copy(path, path_n);
    secret = copy(pass, pass_n);
    job.why[0] = 0;
    if (!job.path || !secret) { blame("memory", NULL); return 0; }
#ifdef _WIN32
    for (char *p = job.path; *p; p++) if (*p == '\\') *p = '/';
#endif
    return (uint32_t)open_level(NULL, 0);
}

// Moves to the next entry. `UP` is the end of an inner archive, back in the one that holds it.
uint32_t blood_rawr_next(void) {
    if (!depth) return OVER;
    level *l = &deck[depth - 1];
    int r = l->early_r;
    if (!l->early) do r = archive_read_next_header(l->a, &l->e); while (r == ARCHIVE_RETRY);
    l->early = 0;
    if (depth == 1) { entry_no++; crc_now = 0; }
    if (fine(r)) {
        free(l->name);
        l->name = l->only ? strdup(l->only) : name_of(l->e, 0);
        return ENTRY;
    }
    int broken = r != ARCHIVE_EOF, inner = depth > 1;
    if (broken) blame(archive_read_has_encrypted_entries(l->a) > 0 ? "password" : archive_error_string(l->a), NULL);
    close_level();
    return inner ? broken ? UP_BROKEN : UP : broken ? BROKEN : OVER;
}

uint64_t blood_rawr_name(uint8_t *out, size_t cap) {
    const char *s = depth ? deck[depth - 1].name : NULL;
    size_t n = s ? strlen(s) : 0;
    if (n > cap) n = cap;
    if (n) memcpy(out, s, n);
    return n;
}
uint32_t blood_rawr_flags(void) {
    struct archive_entry *e = depth ? deck[depth - 1].e : NULL;
    if (!e) return 0;
    int t = archive_entry_filetype(e);
    uint32_t f = t == AE_IFDIR ? IS_DIR : t == AE_IFREG || !t ? IS_FILE : IS_LINK;
    if (f == IS_FILE && archive_entry_hardlink_is_set(e)) f = IS_LINK;
    return f | (archive_entry_is_encrypted(e) ? IS_LOCKED : 0);
}
// -1 when the archive doesn't say.
int64_t blood_rawr_size(void) {
    struct archive_entry *e = depth ? deck[depth - 1].e : NULL;
    return e && archive_entry_size_is_set(e) ? archive_entry_size(e) : -1;
}
int64_t blood_rawr_when(void) {
    struct archive_entry *e = depth ? deck[depth - 1].e : NULL;
    return e && archive_entry_mtime_is_set(e) ? archive_entry_mtime(e) : 0;
}
// What a link points at.
uint64_t blood_rawr_target(uint8_t *out, size_t cap) {
    struct archive_entry *e = depth ? deck[depth - 1].e : NULL;
    const char *s = e ? archive_entry_symlink_utf8(e) : NULL;
    if (!s && e) s = archive_entry_hardlink_utf8(e);
    size_t n = s ? strlen(s) : 0;
    if (n > cap) n = cap;
    if (n) memcpy(out, s, n);
    return n;
}
uint64_t blood_rawr_kind(uint8_t *out, size_t cap) {
    if (!depth) return 0;
    struct archive *a = deck[depth - 1].a;
    char s[160];
    const char *f = archive_format_name(a), *z = archive_filter_count(a) > 1 ? archive_filter_name(a, 0) : NULL;
    int k = snprintf(s, sizeof s, "%s%s%s", f ? f : "", z ? " + " : "", z ? z : "");
    size_t n = k < 0 ? 0 : (size_t)k >= sizeof s ? sizeof s - 1 : (size_t)k;
    if (n > cap) n = cap;
    memcpy(out, s, n);
    return n;
}

// The next part of this entry, filling `out` when there's enough. 0 at its end, -1 when it won't read.
int64_t blood_rawr_read(uint8_t *out, size_t cap) {
    if (!depth) return -1;
    size_t got = 0;
    int again = 0;
    while (got < cap) {
        la_ssize_t n = archive_read_data(deck[depth - 1].a, out + got, cap - got);
        // Some broken files say "try again" for ever.
        if (n == ARCHIVE_RETRY && again++ < 50) continue;
        if (n < 0) {
            if (got) break;
            struct archive *a = deck[depth - 1].a;
            blame(depth == 1 && bare && !veil_sure(bare) ? "incorrect passphrase" : blood_rawr_flags() & IS_LOCKED && !(secret && *secret) ? "password" : archive_error_string(a), NULL);
            return -1;
        }
        if (!n) {
            if (depth == 1 && bare && !veil_good(bare, entry_no - 1, (uint32_t)crc_now)) { blame("incorrect passphrase", NULL); return -1; }
            break;
        }
        if (depth == 1 && bare) crc_now = crc32(crc_now, out + got, (unsigned)n);
        got += (size_t)n;
    }
    return (int64_t)got;
}

// Goes into this entry, an archive itself, unless it's over `most` bytes or won't open. The walk carries on in
// there, and comes back with `UP`.
uint32_t blood_rawr_enter(uint64_t most) {
    if (!depth) return 0;
    if (depth == DEEP) { blame("deep", NULL); return 0; }
    int64_t said = blood_rawr_size();
    if (said > 0 && (uint64_t)said > most) { blame("big", NULL); return 0; }
    size_t cap = said > 0 ? (size_t)said + 1 : 262144, n = 0;
    uint8_t *mem = malloc(cap);
    while (mem) {
        int64_t got = blood_rawr_read(mem + n, cap - n);
        if (got < 0) { free(mem); return 0; }
        n += (size_t)got;
        if (n < cap) break;
        if (n > most) { blame("big", NULL); free(mem); return 0; }
        uint8_t *more = realloc(mem, cap * 2);
        if (!more) free(mem);
        mem = more;
        cap *= 2;
    }
    if (!mem) { blame("memory", NULL); return 0; }
    return (uint32_t)open_level(mem, n);
}

// The two loops that searching spends its time in, sixteen bytes at a step.
#include <emmintrin.h>

static uint8_t small_letter(uint8_t c) { return c >= 'A' && c <= 'Z' ? c | 32 : c; }

// Where `needle`, in small letters, first is in `b` from `from`, whatever the case. `n` when it isn't.
uint64_t blood_rawr_seek(const uint8_t *b, size_t n, const uint8_t *needle, size_t k, uint64_t from) {
    if (!k || n < k) return n;
    uint8_t c = needle[0], C = c >= 'a' && c <= 'z' ? c ^ 32 : c;
    __m128i lo = _mm_set1_epi8((char)c), hi = _mm_set1_epi8((char)C);
    size_t end = n - k + 1, i = from;
    while (i < end) {
        unsigned hits;
        size_t step = 16;
        if (i + 16 <= n) {
            __m128i v = _mm_loadu_si128((const __m128i *)(b + i));
            hits = (unsigned)_mm_movemask_epi8(_mm_or_si128(_mm_cmpeq_epi8(v, lo), _mm_cmpeq_epi8(v, hi)));
        } else { hits = b[i] == c || b[i] == C; step = 1; }
        for (; hits; hits &= hits - 1) {
            size_t at = i + (size_t)__builtin_ctz(hits), j = 1;
            if (at >= end) return n;
            while (j < k && small_letter(b[at + j]) == needle[j]) j++;
            if (j == k) return at;
        }
        i += step;
    }
    return n;
}

// How many new lines there are.
uint64_t blood_rawr_lines(const uint8_t *b, size_t n) {
    uint64_t all = 0;
    size_t i = 0;
    __m128i nl = _mm_set1_epi8('\n');
    for (; i + 16 <= n; i += 16) all += (unsigned)__builtin_popcount((unsigned)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)(b + i)), nl)));
    for (; i < n; i++) all += b[i] == '\n';
    return all;
}
