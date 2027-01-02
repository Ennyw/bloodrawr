// Passwords on RAR and 7z. libarchive can't do them, so this sits underneath it: it gives the same archive back with the
// lock taken off, a piece at a time as it's asked for, and nothing unlocked ever touches the disk.
// Made from RARLAB's published description of RAR 5 (technote.txt), the 7z format notes, and how RAR 3 keys are known to
// be made. AES is FIPS 197, SHA-256 is FIPS 180-4, PBKDF2 is RFC 8018.
#include "locked.h"
#include "crypto.h"
#include <stdlib.h>
#include <string.h>
#if defined(__x86_64__) || defined(_M_X64)
#include <cpuid.h>
#include <wmmintrin.h>
#define CHIP 1
#endif
#ifdef _WIN32
#define seek_to _fseeki64
#else
#define seek_to fseeko
#endif

extern unsigned long crc32(unsigned long crc, const unsigned char *p, unsigned n);
void rawr_sha1_start(rawr_sha1 *s);
void rawr_sha1_add(rawr_sha1 *s, const uint8_t *p, size_t n);
void rawr_sha1_end(rawr_sha1 *s, uint8_t *out);
int rawr_aes_init(rawr_aes *c, const uint8_t *key, size_t n);

// ---------------------------------------------------------------- SHA-256

typedef struct { uint32_t h[8]; uint64_t n; uint8_t part[64]; } sha2;
static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static uint32_t ror(uint32_t v, int n) { return v >> n | v << (32 - n); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void sha2_block(sha2 *s, const uint8_t *p) {
    uint32_t w[64], v[8];
    memcpy(v, s->h, 32);
    for (int i = 0; i < 16; i++) w[i] = be32(p + i * 4);
    for (int i = 16; i < 64; i++) {
        uint32_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (ror(a, 7) ^ ror(a, 18) ^ a >> 3) + w[i - 7] + (ror(b, 17) ^ ror(b, 19) ^ b >> 10);
    }
    for (int i = 0; i < 64; i++) {
        uint32_t t = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        uint32_t u = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 28);
        v[4] += t; v[0] = t + u;
    }
    for (int i = 0; i < 8; i++) s->h[i] += v[i];
}
static void sha2_start(sha2 *s) {
    static const uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(s->h, h, 32); s->n = 0;
}
static void sha2_add(sha2 *s, const uint8_t *p, size_t n) {
    while (n) {
        size_t at = s->n % 64, take = 64 - at < n ? 64 - at : n;
        memcpy(s->part + at, p, take);
        s->n += take; p += take; n -= take;
        if (s->n % 64 == 0) sha2_block(s, s->part);
    }
}
static void sha2_end(sha2 *s, uint8_t *out) {
    uint64_t bits = s->n * 8;
    uint8_t one = 0x80, zero = 0, len[8];
    sha2_add(s, &one, 1);
    while (s->n % 64 != 56) sha2_add(s, &zero, 1);
    for (int i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - i * 8));
    sha2_add(s, len, 8);
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(s->h[i / 4] >> (24 - i % 4 * 8));
}
typedef struct { sha2 in, out; } hmac2;
static void hmac2_start(hmac2 *m, const uint8_t *key, size_t n) {
    uint8_t k[64] = {0}, x[64];
    if (n > 64) { sha2_start(&m->in); sha2_add(&m->in, key, n); sha2_end(&m->in, k); } else memcpy(k, key, n);
    sha2_start(&m->in); sha2_start(&m->out);
    for (int i = 0; i < 64; i++) x[i] = k[i] ^ 0x36;
    sha2_add(&m->in, x, 64);
    for (int i = 0; i < 64; i++) x[i] = k[i] ^ 0x5c;
    sha2_add(&m->out, x, 64);
}
static void hmac2_once(const hmac2 *from, const uint8_t *p, size_t n, uint8_t *out) {
    hmac2 m = *from;
    uint8_t d[32];
    sha2_add(&m.in, p, n); sha2_end(&m.in, d);
    sha2_add(&m.out, d, 32); sha2_end(&m.out, out);
}

// ---------------------------------------------------------------- AES, undoing CBC

typedef struct { uint8_t enc[240], dec[240]; int rounds; } lockpick;
static uint8_t unbox[256];
static uint32_t T[4][256];
static uint8_t twice(uint8_t v) { return (uint8_t)(v << 1 ^ (v >> 7) * 0x1b); }
static uint8_t times(uint8_t v, int by) { uint8_t r = 0; while (by) { if (by & 1) r ^= v; v = twice(v); by >>= 1; } return r; }
static void unmix(uint8_t *v) {
    uint8_t a = v[0], b = v[1], c = v[2], d = v[3];
    v[0] = times(a, 14) ^ times(b, 11) ^ times(c, 13) ^ times(d, 9); v[1] = times(a, 9) ^ times(b, 14) ^ times(c, 11) ^ times(d, 13);
    v[2] = times(a, 13) ^ times(b, 9) ^ times(c, 14) ^ times(d, 11); v[3] = times(a, 11) ^ times(b, 13) ^ times(c, 9) ^ times(d, 14);
}
static void make_tables(void) {
    if (unbox[0]) return;
    uint8_t p = 1, q = 1;
    do {
        p = p ^ twice(p);
        q ^= q << 1; q ^= q << 2; q ^= q << 4;
        if (q & 0x80) q ^= 0x09;
        uint8_t x = q ^ (uint8_t)(q << 1 | q >> 7) ^ (uint8_t)(q << 2 | q >> 6) ^ (uint8_t)(q << 3 | q >> 5) ^ (uint8_t)(q << 4 | q >> 4);
        unbox[x ^ 0x63] = p;
    } while (p != 1);
    unbox[0x63] = 0;
    for (int i = 0; i < 256; i++) for (int k = 0; k < 4; k++) {
        uint8_t v[4] = {0};
        v[k] = unbox[i];
        unmix(v);
        T[k][i] = le32(v);
    }
}
static int chip_can(void) {
#ifdef CHIP
    static int can = -1;
    unsigned a, b, c = 0, d;
    if (can < 0) can = __get_cpuid(1, &a, &b, &c, &d) && (c >> 25 & 1);
    return can;
#else
    return 0;
#endif
}
static void pick_init(lockpick *l, const uint8_t *key, size_t n) {
    rawr_aes c;
    rawr_aes_init(&c, key, n);
    make_tables();
    l->rounds = c.rounds;
    memcpy(l->enc, c.round, 240);
    // The rounds the other way about, which is how both the chip and the tables want them.
    for (int r = 0; r <= l->rounds; r++) {
        memcpy(l->dec + r * 16, l->enc + (l->rounds - r) * 16, 16);
        if (r && r < l->rounds) for (int k = 0; k < 16; k += 4) unmix(l->dec + r * 16 + k);
    }
    memset(&c, 0, sizeof c);
}
#ifdef CHIP
__attribute__((target("aes,sse2"))) static void chip_cbc(const lockpick *l, uint8_t *iv, uint8_t *p, size_t blocks) {
    __m128i k[15], last = _mm_loadu_si128((const __m128i *)iv);
    for (int r = 0; r <= l->rounds; r++) k[r] = _mm_loadu_si128((const __m128i *)(l->dec + r * 16));
    while (blocks) {
        __m128i in[8], x[8];
        int many = blocks < 8 ? (int)blocks : 8;
        for (int i = 0; i < many; i++) { in[i] = _mm_loadu_si128((const __m128i *)(p + i * 16)); x[i] = _mm_xor_si128(in[i], k[0]); }
        for (int r = 1; r < l->rounds; r++) for (int i = 0; i < many; i++) x[i] = _mm_aesdec_si128(x[i], k[r]);
        for (int i = 0; i < many; i++) {
            x[i] = _mm_xor_si128(_mm_aesdeclast_si128(x[i], k[l->rounds]), last);
            _mm_storeu_si128((__m128i *)(p + i * 16), x[i]);
            last = in[i];
        }
        p += many * 16; blocks -= (size_t)many;
    }
    _mm_storeu_si128((__m128i *)iv, last);
}
#endif
static void plain_cbc(const lockpick *l, uint8_t *iv, uint8_t *p, size_t blocks) {
    for (; blocks; blocks--, p += 16) {
        uint8_t in[16];
        uint32_t s[4], t[4];
        memcpy(in, p, 16);
        for (int i = 0; i < 4; i++) s[i] = le32(p + i * 4) ^ le32(l->dec + i * 4);
        for (int r = 1; r < l->rounds; r++) {
            for (int i = 0; i < 4; i++) t[i] = T[0][s[i] & 255] ^ T[1][s[(i + 3) & 3] >> 8 & 255] ^ T[2][s[(i + 2) & 3] >> 16 & 255] ^ T[3][s[(i + 1) & 3] >> 24] ^ le32(l->dec + r * 16 + i * 4);
            memcpy(s, t, 16);
        }
        for (int i = 0; i < 4; i++)
            put32(p + i * 4, ((uint32_t)unbox[s[i] & 255] | (uint32_t)unbox[s[(i + 3) & 3] >> 8 & 255] << 8 | (uint32_t)unbox[s[(i + 2) & 3] >> 16 & 255] << 16 | (uint32_t)unbox[s[(i + 1) & 3] >> 24] << 24) ^ le32(l->dec + l->rounds * 16 + i * 4));
        for (int i = 0; i < 16; i++) p[i] ^= iv[i];
        memcpy(iv, in, 16);
    }
}
static void cbc(const lockpick *l, uint8_t *iv, uint8_t *p, size_t blocks) {
#ifdef CHIP
    if (chip_can()) { chip_cbc(l, iv, p, blocks); return; }
#endif
    plain_cbc(l, iv, p, blocks);
}

// ---------------------------------------------------------------- the archive with its lock off

// Where a stretch of it comes from: memory, the files as they are, or one locked stream.
typedef struct { int64_t out, len; uint8_t *mem; int64_t in; int stream; int64_t stream_at; } stretch;
// One thing that was locked in one go, though it may lie in several places.
typedef struct { lockpick key; uint8_t iv[16]; struct { int64_t in, len; } *parts; size_t n; int64_t len; } stream;
typedef struct { int has, tweaked; uint32_t crc; uint8_t key[32]; } sum;
struct veil {
    FILE **files;
    int64_t *ends;
    size_t volumes;
    int64_t whole, size;
    stretch *map;
    size_t n, cap;
    stream *streams;
    size_t stream_n;
    sum *sums;
    size_t sum_n;
    int sure, broken;
    char *secret;
    uint16_t *wide;
    size_t wide_n;
    struct { int kind; uint8_t salt[16]; size_t salt_n; int power; uint8_t key[32], iv[16], hash[32], check[32]; } cache[4];
    unsigned cached;
};
static veil *now;

static int64_t raw(veil *v, int64_t at, uint8_t *to, int64_t n) {
    int64_t done = 0;
    for (size_t k = 0; k < v->volumes && done < n; k++) {
        int64_t from = k ? v->ends[k - 1] : 0;
        if (at + done >= v->ends[k]) continue;
        int64_t take = v->ends[k] - (at + done);
        if (take > n - done) take = n - done;
        if (seek_to(v->files[k], at + done - from, SEEK_SET)) return -1;
        size_t got = fread(to + done, 1, (size_t)take, v->files[k]);
        done += (int64_t)got;
        if ((int64_t)got != take) return -1;
    }
    return done;
}

static stretch *more(veil *v) {
    if (v->n == v->cap) {
        size_t cap = v->cap * 2 + 64;
        stretch *g = realloc(v->map, cap * sizeof *g);
        if (!g) { v->broken = 1; return NULL; }
        v->map = g; v->cap = cap;
    }
    stretch *s = &v->map[v->n++];
    memset(s, 0, sizeof *s);
    s->stream = -1;
    s->out = v->size;
    return s;
}
static void add_raw(veil *v, int64_t in, int64_t len) {
    if (len <= 0) return;
    stretch *s = more(v);
    if (s) { s->in = in; s->len = len; v->size += len; }
}
static void add_mem(veil *v, const uint8_t *p, size_t len) {
    uint8_t *m = malloc(len + 1);
    stretch *s = m ? more(v) : NULL;
    if (!s) { free(m); v->broken = 1; return; }
    memcpy(m, p, len);
    s->mem = m; s->len = (int64_t)len; v->size += (int64_t)len;
}
static int new_stream(veil *v, const uint8_t *key, size_t key_n, const uint8_t *iv) {
    stream *g = realloc(v->streams, (v->stream_n + 1) * sizeof *g);
    if (!g) { v->broken = 1; return -1; }
    v->streams = g;
    memset(&g[v->stream_n], 0, sizeof *g);
    pick_init(&g[v->stream_n].key, key, key_n);
    memcpy(g[v->stream_n].iv, iv, 16);
    return (int)v->stream_n++;
}
// Adds a part to a stream, and says where in the stream it starts.
static int64_t new_part(veil *v, int k, int64_t in, int64_t len) {
    stream *s = &v->streams[k];
    void *g = realloc(s->parts, (s->n + 1) * sizeof *s->parts);
    int64_t at = s->len;
    if (!g) { v->broken = 1; return 0; }
    s->parts = g;
    s->parts[s->n].in = in; s->parts[s->n++].len = len;
    s->len += len;
    return at;
}
static int64_t stream_raw(veil *v, const stream *s, int64_t at, uint8_t *to, int64_t n) {
    int64_t done = 0, from = 0;
    for (size_t k = 0; k < s->n && done < n; from += s->parts[k++].len) {
        int64_t off = at + done - from;
        if (off < 0 || off >= s->parts[k].len) continue;
        int64_t take = s->parts[k].len - off;
        if (take > n - done) take = n - done;
        if (raw(v, s->parts[k].in + off, to + done, take) != take) return -1;
        done += take;
    }
    return done;
}
static int64_t unlocked(veil *v, int k, int64_t at, uint8_t *to, int64_t n) {
    static uint8_t room[65536 + 32];
    const stream *s = &v->streams[k];
    int64_t done = 0;
    while (done < n) {
        int64_t from = (at + done) & ~(int64_t)15, skip = at + done - from, take = n - done;
        uint8_t iv[16];
        if (take > 65536 - skip) take = 65536 - skip;
        int64_t want = (skip + take + 15) & ~(int64_t)15;
        if (from) { if (stream_raw(v, s, from - 16, iv, 16) != 16) return -1; } else memcpy(iv, s->iv, 16);
        int64_t got = stream_raw(v, s, from, room, want);
        // A lock works on whole blocks, so a stream that stops short of one was cut off.
        if (got < skip + take || got & 15) return -1;
        cbc(&s->key, iv, room, (size_t)(got / 16));
        memcpy(to + done, room + skip, (size_t)take);
        done += take;
    }
    return done;
}

int64_t veil_size(const veil *v) { return v->size; }
int veil_sure(const veil *v) { return v && v->sure; }
int64_t veil_read(veil *v, int64_t at, void *to, size_t n) {
    size_t low = 0, high = v->n;
    int64_t done = 0;
    if (at < 0 || at >= v->size) return 0;
    while (high - low > 1) { size_t mid = (low + high) / 2; if (v->map[mid].out <= at) low = mid; else high = mid; }
    for (; low < v->n && done < (int64_t)n; low++) {
        const stretch *s = &v->map[low];
        int64_t off = at + done - s->out, take = s->len - off, got;
        if (take <= 0) continue;
        if (take > (int64_t)n - done) take = (int64_t)n - done;
        uint8_t *into = (uint8_t *)to + done;
        if (s->mem) { memcpy(into, s->mem + off, (size_t)take); got = take; }
        else if (s->stream >= 0) got = unlocked(v, s->stream, s->stream_at + off, into, take);
        else got = raw(v, s->in + off, into, take);
        if (got != take) return done ? done : -1;
        done += take;
    }
    return done;
}
void veil_close(veil *v) {
    if (!v) return;
    if (now == v) now = NULL;
    for (size_t i = 0; i < v->n; i++) free(v->map[i].mem);
    for (size_t i = 0; i < v->stream_n; i++) free(v->streams[i].parts);
    for (size_t i = 0; i < v->volumes; i++) fclose(v->files[i]);
    if (v->secret) memset(v->secret, 0, strlen(v->secret));
    if (v->wide) memset(v->wide, 0, v->wide_n * 2);
    if (v->streams) memset(v->streams, 0, v->stream_n * sizeof *v->streams);
    free(v->files); free(v->ends); free(v->map); free(v->streams); free(v->sums); free(v->secret); free(v->wide);
    memset(v, 0, sizeof *v);
    free(v);
}

// ---------------------------------------------------------------- keys

static void widen(veil *v) {
    const uint8_t *p = (const uint8_t *)v->secret;
    v->wide = calloc(strlen(v->secret) + 1, 2);
    if (!v->wide) { v->broken = 1; return; }
    while (*p) {
        uint32_t c = *p++;
        int tail = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        if (tail) c &= 0x3fu >> tail;
        while (tail-- && (*p & 0xc0) == 0x80) c = c << 6 | (*p++ & 0x3f);
        if (c > 0xffff) { c -= 0x10000; v->wide[v->wide_n++] = (uint16_t)(0xd800 | c >> 10); c = 0xdc00 | (c & 0x3ff); }
        v->wide[v->wide_n++] = (uint16_t)c;
    }
}

// Making a key is slow on purpose, and most of an archive shares one.
static int key_for(veil *v, int kind, const uint8_t *salt, size_t salt_n, int power) {
    for (int i = 0; i < 4; i++)
        if (v->cache[i].kind == kind && v->cache[i].salt_n == salt_n && v->cache[i].power == power && !memcmp(v->cache[i].salt, salt, salt_n)) return i;
    int k = (int)(v->cached++ % 4);
    v->cache[k].kind = kind; v->cache[k].salt_n = salt_n; v->cache[k].power = power;
    memcpy(v->cache[k].salt, salt, salt_n);
    if (kind == 5) {
        // RAR 5: PBKDF2, with two more keys from a few rounds further on.
        hmac2 start;
        uint8_t first[20], u[32], t[32];
        hmac2_start(&start, (const uint8_t *)v->secret, strlen(v->secret));
        memcpy(first, salt, 16); first[16] = first[17] = first[18] = 0; first[19] = 1;
        hmac2_once(&start, first, 20, u);
        memcpy(t, u, 32);
        uint32_t rounds = (uint32_t)1 << power;
        for (uint32_t r = 1; r < rounds + 32; r++) {
            if (r == rounds) memcpy(v->cache[k].key, t, 32);
            if (r == rounds + 16) memcpy(v->cache[k].hash, t, 32);
            hmac2_once(&start, u, 32, u);
            for (int i = 0; i < 32; i++) t[i] ^= u[i];
        }
        memcpy(v->cache[k].check, t, 32);
    } else if (kind == 3) {
        // RAR 3: a quarter of a million rounds of SHA-1, and a bit of every 16th part for the start.
        size_t n = v->wide_n * 2 + 8;
        uint8_t *seed = malloc(n), d[20];
        rawr_sha1 s, peek;
        if (!seed) { v->broken = 1; return k; }
        for (size_t i = 0; i < v->wide_n; i++) { seed[i * 2] = (uint8_t)v->wide[i]; seed[i * 2 + 1] = (uint8_t)(v->wide[i] >> 8); }
        memcpy(seed + n - 8, salt, 8);
        rawr_sha1_start(&s);
        for (uint32_t i = 0; i < 0x40000; i++) {
            uint8_t count[3] = {(uint8_t)i, (uint8_t)(i >> 8), (uint8_t)(i >> 16)};
            size_t had = s.n % 64;
            rawr_sha1_add(&s, seed, n);
            // RAR 3 scribbled on a long password while it was hashing it. To open what it made, so must this.
            if (n > 64) for (size_t at = 64 - had; at + 64 <= n; at += 64) {
                uint32_t w[16];
                for (int j = 0; j < 16; j++) w[j] = be32(seed + at + j * 4);
                for (int j = 16; j < 80; j++) { uint32_t x = w[(j - 3) & 15] ^ w[(j - 8) & 15] ^ w[(j - 14) & 15] ^ w[j & 15]; w[j & 15] = x << 1 | x >> 31; }
                for (int j = 0; j < 16; j++) put32(seed + at + j * 4, w[j]);
            }
            rawr_sha1_add(&s, count, 3);
            if (i % 0x4000 == 0) { peek = s; rawr_sha1_end(&peek, d); v->cache[k].iv[i / 0x4000] = d[19]; }
        }
        rawr_sha1_end(&s, d);
        for (int i = 0; i < 16; i++) v->cache[k].key[i] = d[i ^ 3];
        memset(seed, 0, n);
        free(seed);
    } else {
        // 7z: SHA-256 over the password and a counter, again and again.
        sha2 s;
        uint8_t *pw = malloc(v->wide_n * 2 + 1);
        if (!pw) { v->broken = 1; return k; }
        for (size_t i = 0; i < v->wide_n; i++) { pw[i * 2] = (uint8_t)v->wide[i]; pw[i * 2 + 1] = (uint8_t)(v->wide[i] >> 8); }
        if (power == 0x3f) {
            memset(v->cache[k].key, 0, 32);
            for (size_t i = 0; i < 32; i++) v->cache[k].key[i] = i < salt_n ? salt[i] : i - salt_n < v->wide_n * 2 ? pw[i - salt_n] : 0;
        } else {
            sha2_start(&s);
            for (uint64_t i = 0; i < (uint64_t)1 << power; i++) {
                uint8_t count[8];
                for (int j = 0; j < 8; j++) count[j] = (uint8_t)(i >> (j * 8));
                sha2_add(&s, salt, salt_n); sha2_add(&s, pw, v->wide_n * 2); sha2_add(&s, count, 8);
            }
            sha2_end(&s, v->cache[k].key);
        }
        memset(pw, 0, v->wide_n * 2);
        free(pw);
    }
    return k;
}

// ---------------------------------------------------------------- RAR 5

// Numbers are seven bits a byte, the smallest first.
static uint64_t num(const uint8_t **p, const uint8_t *end, int *bad) {
    uint64_t v = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        if (*p >= end) { *bad = 1; return 0; }
        uint8_t b = *(*p)++;
        v |= (uint64_t)(b & 127) << shift;
        if (!(b & 128)) return v;
    }
    *bad = 1;
    return 0;
}
static uint8_t *put_num(uint8_t *p, uint64_t v) { do { *p++ = (uint8_t)((v & 127) | (v > 127 ? 128 : 0)); v >>= 7; } while (v); return p; }
static uint32_t crc_of(const uint8_t *p, size_t n) { return (uint32_t)crc32(0, p, (unsigned)n); }

// Checks a password against the eight bytes RAR 5 keeps for it. 1 right, 0 wrong, -1 when those bytes are themselves damaged.
static int fits(const uint8_t *check, const uint8_t *kept) {
    uint8_t eight[8] = {0}, d[32];
    sha2 s;
    sha2_start(&s); sha2_add(&s, kept, 8); sha2_end(&s, d);
    if (memcmp(d, kept + 8, 4)) return -1;
    for (int i = 0; i < 32; i++) eight[i & 7] ^= check[i];
    return !memcmp(eight, kept, 8);
}

static int rar5(veil *v) {
    int locked = 0, heads = -1, open = -1, missed = 0;
    int64_t left = 0, pos = 0;
    uint8_t head_key[32];
    uint8_t *room = malloc(2100000), *out = malloc(2100100);
    int why = VEIL_NONE;
    if (!room || !out) goto done;
    for (size_t vol = 0; vol < v->volumes; vol++) {
        pos = vol ? v->ends[vol - 1] : 0;
        int64_t stop = v->ends[vol];
        heads = -1;
        add_raw(v, pos, 8);
        pos += 8;
        while (pos + 7 <= stop) {
            // First how long the header is, then the header.
            int64_t at = pos;
            uint8_t iv[16];
            size_t have;
            lockpick key;
            if (heads >= 0) {
                if (raw(v, at, iv, 16) != 16 || raw(v, at + 16, room, 16) != 16) { why = VEIL_NONE; goto done; }
                at += 16;
                pick_init(&key, head_key, 32);
                cbc(&key, iv, room, 1);
                have = 16;
            } else {
                have = (size_t)(stop - at < 16 ? stop - at : 16);
                if (raw(v, at, room, (int64_t)have) != (int64_t)have) goto done;
            }
            const uint8_t *p = room + 4, *end = room + have;
            int bad = 0;
            uint64_t size = num(&p, end, &bad);
            size_t lead = (size_t)(p - room), all = lead + (size_t)size;
            if (bad || !size || size > 2000000) { why = heads >= 0 ? VEIL_WRONG : VEIL_NONE; goto done; }
            if (heads >= 0) {
                size_t padded = (all + 15) & ~(size_t)15;
                if (padded > 16) { if (raw(v, at + 16, room + 16, (int64_t)padded - 16) != (int64_t)padded - 16) goto done; cbc(&key, iv, room + 16, padded / 16 - 1); }
                at += (int64_t)padded;
            } else {
                if (raw(v, at, room, (int64_t)all) != (int64_t)all) goto done;
                at += (int64_t)all;
            }
            if (crc_of(room + 4, all - 4) != le32(room)) { why = heads >= 0 ? VEIL_WRONG : VEIL_NONE; goto done; }
            p = room + lead; end = room + all;
            uint64_t type = num(&p, end, &bad), flags = num(&p, end, &bad);
            uint64_t extra = flags & 1 ? num(&p, end, &bad) : 0, data = flags & 2 ? num(&p, end, &bad) : 0;
            if (bad || extra > (uint64_t)(end - p) || data > (uint64_t)(stop - at)) goto done;
            pos = at + (int64_t)data;
            if (type == 4) {
                // Everything from here on is locked, names and all.
                (void)num(&p, end, &bad);
                uint64_t f = num(&p, end, &bad);
                if (bad || end - p < 17 + (f & 1 ? 12 : 0) || p[0] > 24) goto done;
                heads = key_for(v, 5, p + 1, 16, p[0]);
                locked = 1;
                if (f & 1) { int ok = fits(v->cache[heads].check, p + 17); if (!ok) { why = VEIL_WRONG; goto done; } if (ok > 0) v->sure = 1; }
                memcpy(head_key, v->cache[heads].key, 32);
                continue;
            }
            if (type == 3) continue;
            if (type != 2) {
                add_mem(v, room, all);
                add_raw(v, at, (int64_t)data);
                if (type == 5) break;
                continue;
            }
            const uint8_t *tail = end - extra, *q = p, *crc = NULL;
            uint64_t file = num(&q, tail, &bad), unpacked = num(&q, tail, &bad), attr = num(&q, tail, &bad);
            const uint8_t *when = q;
            if (file & 2) q += 4;
            if (file & 4) { crc = q; q += 4; }
            const uint8_t *after = q;
            uint64_t how = num(&q, tail, &bad);
            if (bad || q > tail) goto done;
            // Look through the extras for the lock.
            const uint8_t *lock = NULL, *lock_end = NULL;
            uint8_t *keep = out + 1000000, *k = keep;
            for (const uint8_t *e = tail; e < end;) {
                const uint8_t *from = e;
                uint64_t n = num(&e, end, &bad);
                if (bad || n > (uint64_t)(end - e)) goto done;
                const uint8_t *fin = e + n, *inside = e;
                uint64_t what = num(&inside, fin, &bad);
                if (what == 1) { lock = inside; lock_end = fin; }
                else if (what != 2) { memcpy(k, from, (size_t)(fin - from)); k += fin - from; }
                e = fin;
            }
            int first = !(flags & 8), last = !(flags & 16);
            if (first) {
                sum *g = realloc(v->sums, (v->sum_n + 1) * sizeof *g);
                if (!g) goto done;
                v->sums = g;
                memset(&g[v->sum_n++], 0, sizeof *g);
                open = -1;
            }
            if (!lock) { add_mem(v, room, all); add_raw(v, at, (int64_t)data); continue; }
            locked = 1;
            (void)num(&lock, lock_end, &bad);
            uint64_t f = num(&lock, lock_end, &bad);
            if (bad || lock_end - lock < 33 + (f & 1 ? 12 : 0) || lock[0] > 24) goto done;
            int slot = key_for(v, 5, lock + 1, 16, lock[0]);
            if (f & 1) {
                int ok = fits(v->cache[slot].check, lock + 33);
                // Files can each have their own password. One this doesn't open stays locked.
                if (!ok) { missed = 1; add_mem(v, room, all); add_raw(v, at, (int64_t)data); continue; }
                if (ok > 0) v->sure = 1;
            }
            if (first || open < 0) { open = new_stream(v, v->cache[slot].key, 32, lock + 17); left = (int64_t)unpacked; }
            if (open < 0) goto done;
            // What's only stored has padding on the end, which isn't part of it.
            int64_t show = (int64_t)data;
            if (!(how >> 7 & 7) && !(file & 8)) { if (show > left) show = left; left -= show; }
            if (last && crc && v->sum_n) {
                sum *s = &v->sums[v->sum_n - 1];
                s->has = 1; s->tweaked = f >> 1 & 1; s->crc = le32(crc); memcpy(s->key, v->cache[slot].hash, 32);
            }
            // Until the last part the checksum is of the locked bytes, and then it may be locked too. So it's checked here instead.
            int drop = crc != NULL;
            uint8_t *b = out + 16, *w = b;
            w = put_num(w, 2);
            w = put_num(w, (flags & ~(uint64_t)1) | (k > keep ? 1 : 0));
            if (k > keep) w = put_num(w, (uint64_t)(k - keep));
            w = put_num(w, (uint64_t)show);
            w = put_num(w, drop ? file & ~(uint64_t)4 : file);
            w = put_num(w, unpacked);
            w = put_num(w, attr);
            if (file & 2) { memcpy(w, when, 4); w += 4; }
            if (crc && !drop) { memcpy(w, crc, 4); w += 4; }
            memcpy(w, after, (size_t)(tail - after)); w += tail - after;
            memmove(w, keep, (size_t)(k - keep)); w += k - keep;
            uint8_t lens[10], *le = put_num(lens, (uint64_t)(w - b));
            memcpy(b - (le - lens), lens, (size_t)(le - lens));
            uint8_t *start = b - (le - lens) - 4;
            put32(start, crc_of(start + 4, (size_t)(w - start) - 4));
            add_mem(v, start, (size_t)(w - start));
            int64_t where = new_part(v, open, at, (int64_t)data);
            stretch *s = show ? more(v) : NULL;
            if (s) { s->stream = open; s->stream_at = where; s->len = show; v->size += show; }
        }
    }
    why = missed && !v->stream_n ? VEIL_WRONG : locked ? VEIL_OK : VEIL_NONE;
done:
    free(room); free(out);
    return why;
}

int veil_good(const veil *v, uint64_t entry, uint32_t crc) {
    if (!v || entry >= v->sum_n || !v->sums[entry].has) return 1;
    if (!v->sums[entry].tweaked) return crc == v->sums[entry].crc;
    hmac2 m;
    uint8_t c[4], d[32];
    uint32_t t = 0;
    put32(c, crc);
    hmac2_start(&m, v->sums[entry].key, 32);
    hmac2_once(&m, c, 4, d);
    for (int i = 0; i < 32; i++) t ^= (uint32_t)d[i] << (i & 3) * 8;
    return t == v->sums[entry].crc;
}

// ---------------------------------------------------------------- RAR 3 and 4

static int rar3(veil *v) {
    int locked = 0, heads = 0, open = -1, why = VEIL_NONE;
    int64_t left = 0;
    static uint8_t h[65536 + 32];
    for (size_t vol = 0; vol < v->volumes; vol++) {
        int64_t pos = vol ? v->ends[vol - 1] : 0, stop = v->ends[vol];
        add_raw(v, pos, 7);
        pos += 7;
        heads = 0;
        while (pos + 7 <= stop) {
            int64_t at = pos;
            size_t size;
            if (heads) {
                uint8_t salt[8], iv[16];
                lockpick key;
                // An archive may simply stop here.
                if (stop - pos < 24) break;
                if (raw(v, at, salt, 8) != 8 || raw(v, at + 8, h, 16) != 16) return why;
                int k = key_for(v, 3, salt, 8, 0);
                pick_init(&key, v->cache[k].key, 16);
                memcpy(iv, v->cache[k].iv, 16);
                cbc(&key, iv, h, 1);
                size = h[5] | (size_t)h[6] << 8;
                size_t padded = (size + 15) & ~(size_t)15;
                if (size < 7 || at + 8 + (int64_t)padded > stop) return VEIL_WRONG;
                if (padded > 16) { if (raw(v, at + 24, h + 16, (int64_t)padded - 16) != (int64_t)padded - 16) return why; cbc(&key, iv, h + 16, padded / 16 - 1); }
                if ((crc_of(h + 2, size - 2) & 0xffff) != (h[0] | (uint32_t)h[1] << 8)) return VEIL_WRONG;
                v->sure = 1;
                at += 8 + (int64_t)padded;
            } else {
                if (raw(v, at, h, 7) != 7) return why;
                size = h[5] | (size_t)h[6] << 8;
                if (size < 7 || at + (int64_t)size > stop) return why;
                if (raw(v, at, h, (int64_t)size) != (int64_t)size) return why;
                at += (int64_t)size;
            }
            uint8_t type = h[2];
            uint32_t flags = h[3] | (uint32_t)h[4] << 8;
            int64_t data = 0;
            if (type == 0x74 || type == 0x7a) {
                if (size < 32) return why;
                data = le32(h + 7);
                if (flags & 0x100) { if (size < 40) return why; data |= (int64_t)le32(h + 32) << 32; }
            } else if (flags & 0x8000 && size >= 11) data = le32(h + 7);
            if (data < 0 || data > stop - at) return why;
            pos = at + data;
            if (type == 0x73 && flags & 0x80) {
                heads = 1; locked = 1;
                h[3] &= 0x7f;
                uint32_t c = crc_of(h + 2, size - 2);
                h[0] = (uint8_t)c; h[1] = (uint8_t)(c >> 8);
                add_mem(v, h, size);
                continue;
            }
            if (type == 0x7a) continue;
            if (type == 0x74 && !(flags & 1)) {
                sum *g = realloc(v->sums, (v->sum_n + 1) * sizeof *g);
                if (!g) return why;
                v->sums = g;
                memset(&g[v->sum_n++], 0, sizeof *g);
            }
            if (type != 0x74 || !(flags & 4)) { add_mem(v, h, size); add_raw(v, at, data); if (type == 0x7b) break; continue; }
            locked = 1;
            if (h[24] < 29) return VEIL_OLD;
            size_t name = h[26] | (size_t)h[27] << 8, salt_at = (flags & 0x100 ? 40 : 32) + name;
            if (!(flags & 0x400) || salt_at + 8 > size) return VEIL_OLD;
            int64_t unpacked = le32(h + 11);
            if (flags & 0x100) unpacked |= (int64_t)le32(h + 36) << 32;
            if (!(flags & 1) || open < 0) {
                int k = key_for(v, 3, h + salt_at, 8, 0);
                open = new_stream(v, v->cache[k].key, 16, v->cache[k].iv);
                left = unpacked;
                if (open < 0) return why;
            }
            int64_t show = data;
            if (h[25] == 0x30) { if (show > left) show = left; left -= show; }
            // libarchive lets some of these by, so they're checked here as well.
            if (!(flags & 2) && v->sum_n) { v->sums[v->sum_n - 1].has = 1; v->sums[v->sum_n - 1].crc = le32(h + 16); }
            memmove(h + salt_at, h + salt_at + 8, size - salt_at - 8);
            size -= 8;
            flags &= ~(uint32_t)0x404;
            h[3] = (uint8_t)flags; h[4] = (uint8_t)(flags >> 8);
            h[5] = (uint8_t)size; h[6] = (uint8_t)(size >> 8);
            put32(h + 7, (uint32_t)show);
            if (flags & 0x100) put32(h + 32, (uint32_t)(show >> 32));
            uint32_t c = crc_of(h + 2, size - 2);
            h[0] = (uint8_t)c; h[1] = (uint8_t)(c >> 8);
            add_mem(v, h, size);
            int64_t where = new_part(v, open, at, data);
            stretch *s = show ? more(v) : NULL;
            if (s) { s->stream = open; s->stream_at = where; s->len = show; v->size += show; }
        }
    }
    return locked ? VEIL_OK : VEIL_NONE;
}

// ---------------------------------------------------------------- 7z

// libarchive finds the locked stretches of a 7z itself, and points them out as it does, before it reads them. They're the
// same length unlocked, so nothing moves. 0 when there's no password to try.
int rawr_unveil(int64_t at, int64_t len, const unsigned char *how, size_t n) {
    veil *v = now;
    if (!v || n < 1 || len <= 0) return 0;
    uint8_t salt[16] = {0}, iv[16] = {0};
    size_t salt_n = 0, iv_n = 0, skip = 1;
    int power = how[0] & 0x3f;
    if (how[0] & 0xc0) {
        if (n < 2) return 0;
        salt_n = (size_t)(how[0] >> 7 & 1) + (how[1] >> 4);
        iv_n = (size_t)(how[0] >> 6 & 1) + (how[1] & 15);
        skip = 2;
    }
    if (n < skip + salt_n + iv_n || (power > 24 && power != 0x3f)) return 0;
    memcpy(salt, how + skip, salt_n);
    memcpy(iv, how + skip + salt_n, iv_n);
    // It may have been pointed out already.
    for (size_t i = 0; i < v->n; i++) if (v->map[i].out == at && v->map[i].len == len && v->map[i].stream >= 0) return 1;
    for (size_t i = 0; i < v->n; i++) {
        stretch whole = v->map[i];
        if (whole.stream >= 0 || at < whole.out || at + len > whole.out + whole.len) continue;
        int k = new_stream(v, v->cache[key_for(v, 7, salt, salt_n, power)].key, 32, iv);
        if (k < 0 || !more(v) || !more(v)) return 0;
        v->n -= 2;
        memmove(&v->map[i + 3], &v->map[i + 1], (v->n - i - 1) * sizeof *v->map);
        v->n += 2;
        int64_t before = at - whole.out;
        v->map[i].len = before;
        v->map[i + 1] = (stretch){.out = at, .len = len, .stream = k, .stream_at = new_part(v, k, whole.in + before, len)};
        v->map[i + 2] = (stretch){.out = at + len, .len = whole.len - before - len, .in = whole.in + before + len, .stream = -1};
        return !v->broken;
    }
    return 0;
}

// ----------------------------------------------------------------

veil *veil_open(FILE **files, const int64_t *sizes, size_t n, const char *secret, int *why) {
    veil *v = calloc(1, sizeof *v);
    uint8_t id[8] = {0};
    *why = VEIL_NONE;
    if (!v) return NULL;
    v->ends = calloc(n, sizeof *v->ends);
    v->files = calloc(n, sizeof *v->files);
    v->secret = malloc(strlen(secret) + 1);
    if (!v->ends || !v->files || !v->secret) { veil_close(v); return NULL; }
    memcpy(v->files, files, n * sizeof *files);
    for (size_t i = 0; i < n; i++) { v->whole += sizes[i]; v->ends[i] = v->whole; }
    v->volumes = n;
    strcpy(v->secret, secret);
    widen(v);
    if (raw(v, 0, id, 8) == 8) {
        if (!memcmp(id, "Rar!\x1a\x07\x01\x00", 8)) *why = rar5(v);
        else if (!memcmp(id, "Rar!\x1a\x07\x00", 7)) *why = rar3(v);
        else if (!memcmp(id, "7z\xbc\xaf\x27\x1c", 6)) { add_raw(v, 0, v->whole); *why = VEIL_OK; }
    }
    if (v->broken && *why == VEIL_OK) *why = VEIL_NONE;
    if (*why == VEIL_OK) { now = v; return v; }
    // The files go back to whoever opened them.
    v->volumes = 0;
    veil_close(v);
    return NULL;
}
