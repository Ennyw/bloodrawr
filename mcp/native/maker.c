// Makes a `.rawr` in the background, by way of the engine: this same program, started again. One at a time, and it may take a
// while, so it can be asked how it's getting on.
#include "engine.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif

enum { NOTHING = 0, BUSY = 1, DONE = 2, FAILED = 3 };
static struct { atomic_int state, permille; uint32_t links; char why[600], *out, *password, *names; } job;

static char *copy(const uint8_t *s, size_t n) {
    char *t = malloc(n + 1);
    if (t) { memcpy(t, s, n); t[n] = 0; }
    return t;
}
static void forget(char **s) { if (*s) for (volatile char *p = *s; *p; p++) *p = 0; free(*s); *s = NULL; }

#ifdef _WIN32
static DWORD WINAPI work(LPVOID unused)
#else
static void *work(void *unused)
#endif
{
    (void)unused;
    uint8_t b[4];
    int ok = 0;
    strcpy(job.why, "trouble");
    if (engine_start("make", "", job.out, job.password, job.names)) {
        while (engine_hear(b, 1)) {
            if (b[0] == 'P' && engine_hear(b, 2)) job.permille = b[0] | b[1] << 8;
            else if (b[0] == 'L' && engine_hear(b, 4)) job.links = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
            else if (b[0] == 'Z') { ok = 1; break; }
            else if (b[0] == 'E' && engine_hear(b, 4)) {
                size_t n = b[0] | b[1] << 8 | b[2] << 16 | (size_t)b[3] << 24;
                char said[sizeof job.why];
                if (n < sizeof said && engine_hear(said, n)) { said[n] = 0; strcpy(job.why, said); }
                break;
            } else break;
        }
        engine_end();
    }
    forget(&job.password);
    job.state = ok ? DONE : FAILED;
    return 0;
}

// Starts making `out` from `names`, a line each. 0 when one's being made already.
uint32_t blood_rawr_make(const uint8_t *out, size_t out_n, const uint8_t *password, size_t password_n, const uint8_t *names, size_t names_n) {
    if (job.state == BUSY) return 0;
    free(job.out); free(job.names);
    forget(&job.password);
    job.out = copy(out, out_n);
    job.password = copy(password, password_n);
    job.names = copy(names, names_n);
    if (!job.out || !job.password || !job.names) return 0;
    job.permille = 0; job.links = 0; job.state = BUSY;
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, work, NULL, 0, NULL);
    if (t) CloseHandle(t); else job.state = FAILED;
#else
    pthread_t t;
    if (!pthread_create(&t, NULL, work, NULL)) pthread_detach(t); else job.state = FAILED;
#endif
    return 1;
}

// Waits up to `ms` for it to finish: 0 nothing's been made, 1 busy, 2 done, 3 it went wrong.
uint32_t blood_rawr_made(uint32_t ms) {
    for (uint32_t i = 0; job.state == BUSY && i < ms; i += 20) {
#ifdef _WIN32
        Sleep(20);
#else
        usleep(20000);
#endif
    }
    return (uint32_t)job.state;
}
uint32_t blood_rawr_made_permille(void) { return (uint32_t)job.permille; }
uint32_t blood_rawr_made_links(void) { return job.links; }
uint64_t blood_rawr_made_why(uint8_t *out, size_t cap) {
    size_t n = strlen(job.why);
    if (n > cap) n = cap;
    memcpy(out, job.why, n);
    return n;
}
