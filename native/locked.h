// Reads a RAR or 7z that has a password as if it hadn't.
#ifndef RAWR_LOCKED_H
#define RAWR_LOCKED_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
typedef struct veil veil;
enum { VEIL_OK = 0, VEIL_NONE = 1, VEIL_WRONG = 2, VEIL_OLD = 3 };
// `files` are the volumes, in order, and belong to the veil if it opens. `*why` is VEIL_NONE when there's nothing locked.
veil *veil_open(FILE **files, const int64_t *sizes, size_t n, const char *secret, int *why);
int64_t veil_size(const veil *v);
// Bytes read, 0 at the end, -1 when that went wrong.
int64_t veil_read(veil *v, int64_t at, void *to, size_t n);
// Whether the password is known to be right. Some kinds only find out by unpacking something.
int veil_sure(const veil *v);
// Whether the `entry`th thing came out as it went in. Only RAR 5 needs asking; the rest check themselves.
int veil_good(const veil *v, uint64_t entry, uint32_t crc);
void veil_close(veil *v);
#endif
