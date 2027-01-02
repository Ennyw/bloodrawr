// The password side of ZIP: AES in counter mode and HMAC-SHA1, small and for reading only.
#ifndef RAWR_CRYPTO_H
#define RAWR_CRYPTO_H
#include <stddef.h>
#include <stdint.h>
typedef struct { uint32_t h[5]; uint64_t n; uint8_t part[64]; } rawr_sha1;
typedef struct { rawr_sha1 in, out; } rawr_hmac;
typedef struct { uint8_t round[240], count[16], pad[16]; int rounds; unsigned at; } rawr_aes;
#endif
