#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
// Any read that touches a bad 4 KB of a file called *bad.rawr fails, as on a dying disk.
static int bad(int fd, off_t at, size_t n) {
    char l[64], p[4096]; snprintf(l, 64, "/proc/self/fd/%d", fd);
    ssize_t k = readlink(l, p, 4095); if (k < 8) return 0; p[k] = 0;
    if (strcmp(p + k - 8, "bad.rawr")) return 0;
    const char *e = getenv("BADS"); char *q;
    while (e && *e) { long a = strtol(e, &q, 10) * 4096; if (at < a + 4096 && at + (off_t)n > a) return 1; e = *q ? q + 1 : q; }
    return 0;
}
#define W(name) ssize_t name(int fd, void *b, size_t n, off_t at) { static ssize_t (*r)(int, void *, size_t, off_t); if (!r) r = dlsym(RTLD_NEXT, #name); if (bad(fd, at, n)) { errno = EIO; return -1; } return r(fd, b, n, at); }
W(pread) W(pread64)
ssize_t read(int fd, void *b, size_t n) { static ssize_t (*r)(int, void *, size_t); if (!r) r = dlsym(RTLD_NEXT, "read"); off_t at = lseek(fd, 0, SEEK_CUR); if (at >= 0 && bad(fd, at, n)) { errno = EIO; return -1; } return r(fd, b, n); }
