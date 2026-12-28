#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
void blood_rawr_start(const uint8_t *text, size_t len) { (void)text; (void)len; }
uint64_t blood_rawr_take_drop(uint8_t *out, size_t cap) { (void)out; (void)cap; return 0; }
void blood_rawr_alert(const uint8_t *text, size_t len) { (void)text; (void)len; }
uint32_t blood_rawr_drives(void) { return 0; }
int64_t blood_rawr_zone(int64_t unix_seconds) { (void)unix_seconds; return 0; }
uint64_t blood_rawr_disk(const uint8_t *path, size_t n, uint32_t whole) { (void)path; (void)n; return whole ? 1000204886016ULL : 412316860416ULL; }
uint64_t blood_rawr_downloads(uint8_t *out, size_t cap) {
    const char *h = getenv("HOME");
    size_t n = h ? strlen(h) : 0;
    if (n > cap) n = 0;
    memcpy(out, h, n);
    return n;
}
uint32_t blood_rawr_light(uint32_t want) { return want == 1; }
