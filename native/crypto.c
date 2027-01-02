// What libarchive asks for when a ZIP has a password. Writing passwords isn't offered, so there's no other half.
// AES is FIPS 197, HMAC is RFC 2104, PBKDF2 is RFC 8018.
#include "archive_platform.h"
#include "archive.h"
#include "archive_cryptor_private.h"
#include "archive_hmac_private.h"
#include <string.h>

static uint32_t rol(uint32_t v, int n) { return v << n | v >> (32 - n); }

static void sha1_block(rawr_sha1 *s, const uint8_t *p) {
    uint32_t w[80], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (int i = 0; i < 80; i++) {
        uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
        uint32_t k = i < 20 ? 0x5a827999 : i < 40 ? 0x6ed9eba1 : i < 60 ? 0x8f1bbcdc : 0xca62c1d6;
        uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
static void sha1_start(rawr_sha1 *s) {
    *s = (rawr_sha1){{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0}, 0, {0}};
}
static void sha1_add(rawr_sha1 *s, const uint8_t *p, size_t n) {
    while (n) {
        size_t at = s->n % 64, take = 64 - at < n ? 64 - at : n;
        memcpy(s->part + at, p, take);
        s->n += take; p += take; n -= take;
        if (s->n % 64 == 0) sha1_block(s, s->part);
    }
}
static void sha1_end(rawr_sha1 *s, uint8_t *out) {
    uint64_t bits = s->n * 8;
    uint8_t one = 0x80, zero = 0, len[8];
    sha1_add(s, &one, 1);
    while (s->n % 64 != 56) sha1_add(s, &zero, 1);
    for (int i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - i * 8));
    sha1_add(s, len, 8);
    for (int i = 0; i < 20; i++) out[i] = (uint8_t)(s->h[i / 4] >> (24 - i % 4 * 8));
}

static int hmac_init(rawr_hmac *m, const uint8_t *key, size_t n) {
    uint8_t k[64] = {0}, x[64];
    if (n > 64) { sha1_start(&m->in); sha1_add(&m->in, key, n); sha1_end(&m->in, k); } else memcpy(k, key, n);
    sha1_start(&m->in); sha1_start(&m->out);
    for (int i = 0; i < 64; i++) x[i] = k[i] ^ 0x36;
    sha1_add(&m->in, x, 64);
    for (int i = 0; i < 64; i++) x[i] = k[i] ^ 0x5c;
    sha1_add(&m->out, x, 64);
    return 0;
}
static void hmac_update(rawr_hmac *m, const uint8_t *p, size_t n) { sha1_add(&m->in, p, n); }
static void hmac_final(rawr_hmac *m, uint8_t *out, size_t *n) {
    uint8_t d[20];
    sha1_end(&m->in, d);
    sha1_add(&m->out, d, 20);
    sha1_end(&m->out, d);
    if (*n > 20) *n = 20;
    memcpy(out, d, *n);
}
static void hmac_done(rawr_hmac *m) { memset(m, 0, sizeof *m); }

static int stretch(const char *pw, size_t pw_n, const uint8_t *salt, size_t salt_n, unsigned rounds, uint8_t *key, size_t key_n) {
    rawr_hmac start;
    hmac_init(&start, (const uint8_t *)pw, pw_n);
    for (uint32_t b = 1; key_n; b++) {
        uint8_t u[20], t[20], num[4] = {b >> 24, b >> 16, b >> 8, b};
        size_t n = 20, take = key_n < 20 ? key_n : 20;
        rawr_hmac m = start;
        hmac_update(&m, salt, salt_n); hmac_update(&m, num, 4); hmac_final(&m, u, &n);
        memcpy(t, u, 20);
        for (unsigned r = 1; r < rounds; r++) {
            m = start;
            hmac_update(&m, u, 20); hmac_final(&m, u, &n);
            for (int i = 0; i < 20; i++) t[i] ^= u[i];
        }
        memcpy(key, t, take);
        key += take; key_n -= take;
    }
    return 0;
}

static uint8_t box[256];
static uint8_t twice(uint8_t v) { return (uint8_t)(v << 1 ^ (v >> 7) * 0x1b); }
static void make_box(void) {
    uint8_t p = 1, q = 1;
    do {
        p = p ^ twice(p);
        q ^= q << 1; q ^= q << 2; q ^= q << 4;
        if (q & 0x80) q ^= 0x09;
        uint8_t x = q ^ (uint8_t)(q << 1 | q >> 7) ^ (uint8_t)(q << 2 | q >> 6) ^ (uint8_t)(q << 3 | q >> 5) ^ (uint8_t)(q << 4 | q >> 4);
        box[p] = x ^ 0x63;
    } while (p != 1);
    box[0] = 0x63;
}

static int aes_init(rawr_aes *c, const uint8_t *key, size_t n) {
    if (n != 16 && n != 24 && n != 32) return -1;
    if (!box[0]) make_box();
    memset(c, 0, sizeof *c);
    c->rounds = (int)n / 4 + 6;
    memcpy(c->round, key, n);
    uint8_t spin = 1;
    for (size_t i = n; i < 16u * (unsigned)(c->rounds + 1); i += 4) {
        uint8_t t[4];
        memcpy(t, c->round + i - 4, 4);
        if (i % n == 0) {
            uint8_t first = t[0];
            t[0] = box[t[1]] ^ spin; t[1] = box[t[2]]; t[2] = box[t[3]]; t[3] = box[first];
            spin = twice(spin);
        } else if (n == 32 && i % n == 16) for (int j = 0; j < 4; j++) t[j] = box[t[j]];
        for (int j = 0; j < 4; j++) c->round[i + j] = c->round[i - n + j] ^ t[j];
    }
    c->at = 16;
    return 0;
}
static void aes_block(const rawr_aes *c, const uint8_t *in, uint8_t *out) {
    uint8_t s[16], t[16];
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ c->round[i];
    for (int r = 1; r <= c->rounds; r++) {
        for (int i = 0; i < 16; i++) t[i] = box[s[(i + i % 4 * 4) % 16]];
        for (int k = 0; k < 16; k += 4) {
            uint8_t *v = t + k, all = v[0] ^ v[1] ^ v[2] ^ v[3], first = v[0];
            if (r < c->rounds) {
                v[0] ^= all ^ twice(v[0] ^ v[1]); v[1] ^= all ^ twice(v[1] ^ v[2]);
                v[2] ^= all ^ twice(v[2] ^ v[3]); v[3] ^= all ^ twice(v[3] ^ first);
            }
        }
        for (int i = 0; i < 16; i++) s[i] = t[i] ^ c->round[r * 16 + i];
    }
    memcpy(out, s, 16);
}
static int aes_update(rawr_aes *c, const uint8_t *in, size_t in_n, uint8_t *out, size_t *out_n) {
    size_t n = in_n < *out_n ? in_n : *out_n;
    for (size_t i = 0; i < n; i++) {
        if (c->at == 16) {
            for (int j = 0; j < 8 && !++c->count[j]; j++) {}
            aes_block(c, c->count, c->pad);
            c->at = 0;
        }
        out[i] = in[i] ^ c->pad[c->at++];
    }
    *out_n = n;
    return 0;
}
static int aes_done(rawr_aes *c) { memset(c, 0, sizeof *c); return 0; }

const struct archive_cryptor __archive_cryptor = {stretch, aes_init, aes_update, aes_done, aes_init, aes_update, aes_done};
const struct archive_hmac __archive_hmac = {hmac_init, hmac_update, hmac_final, hmac_done};

// The same pieces, for `locked.c`.
void rawr_sha1_start(rawr_sha1 *s) { sha1_start(s); }
void rawr_sha1_add(rawr_sha1 *s, const uint8_t *p, size_t n) { sha1_add(s, p, n); }
void rawr_sha1_end(rawr_sha1 *s, uint8_t *out) { sha1_end(s, out); }
int rawr_aes_init(rawr_aes *c, const uint8_t *key, size_t n) { return aes_init(c, key, n); }
