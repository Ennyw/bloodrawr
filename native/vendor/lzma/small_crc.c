// Not part of XZ Utils: its two checksums without their 16 KB of tables. CRC32 is borrowed from zlib, and
// the table for CRC64 is worked out the first time it's needed. Only one thread at a time reads archives.
#include "check.h"
#include <zlib.h>

extern LZMA_API(uint32_t) lzma_crc32(const uint8_t *buf, size_t size, uint32_t crc) {
    while (size > 1u << 30) { crc = (uint32_t)crc32(crc, buf, 1u << 30); buf += 1u << 30; size -= 1u << 30; }
    return size ? (uint32_t)crc32(crc, buf, (uInt)size) : crc;
}

static uint64_t table[256];

extern LZMA_API(uint64_t) lzma_crc64(const uint8_t *buf, size_t size, uint64_t crc) {
    if (!table[1]) for (uint32_t i = 0; i < 256; i++) {
        uint64_t v = i;
        for (int k = 0; k < 8; k++) v = v >> 1 ^ (v & 1 ? 0xC96C5795D7870F42u : 0);
        table[i] = v;
    }
    crc = ~crc;
    while (size--) crc = table[*buf++ ^ (crc & 0xFF)] ^ crc >> 8;
    return ~crc;
}
