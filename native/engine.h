// The other end of `rawr/engine.blood`: a second BloodRawr with no window, which makes, reads and mends `.rawr` files.
#pragma once
#include <archive.h>
#include <stddef.h>
#include <stdint.h>
// Starts one and tells it what to do. 0 when it couldn't.
int engine_start(const char *verb, const char *path, const char *into, const char *password, const char *names);
// Exactly `n` bytes of what it says. 0 when it has nothing more to say.
int engine_hear(void *out, size_t n);
// Ends it, whatever it's doing. Any thread can ask.
void engine_kill(void);
// Waits for it to go, and tidies up.
void engine_end(void);
// An archive to read from what it says, in the same way as from any other. `listing` when it's only sending names.
struct archive *engine_archive(int listing);
// Which BloodRawr to start, when it isn't this one. For tests.
void blood_rawr_engine(const uint8_t *path, size_t n);
