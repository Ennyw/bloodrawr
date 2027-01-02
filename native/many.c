// A file is cut into blocks, and each core squashes one at a time. Every block can look back at the end of the one
// before it, as it would have in one piece, so the result is hardly any bigger. Anything can unpack it.
#include "many.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { BLOCK = 262144, BACK = 32768, MOST = 16, ROOM = BLOCK + BLOCK / 1000 + 1024 };
enum { FREE, FULL, TAKEN, DONE };

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static SRWLOCK mu = SRWLOCK_INIT;
static CONDITION_VARIABLE work_cv = CONDITION_VARIABLE_INIT, done_cv = CONDITION_VARIABLE_INIT;
static HANDLE thread[MOST];
#define LOCK() AcquireSRWLockExclusive(&mu)
#define UNLOCK() ReleaseSRWLockExclusive(&mu)
#define WAIT(cv) SleepConditionVariableSRW(&cv, &mu, INFINITE, 0)
#define WAKE(cv) WakeAllConditionVariable(&cv)
static int cores(void) { SYSTEM_INFO i; GetSystemInfo(&i); return (int)i.dwNumberOfProcessors; }
#else
#include <pthread.h>
#include <unistd.h>
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t work_cv = PTHREAD_COND_INITIALIZER, done_cv = PTHREAD_COND_INITIALIZER;
static pthread_t thread[MOST];
#define LOCK() pthread_mutex_lock(&mu)
#define UNLOCK() pthread_mutex_unlock(&mu)
#define WAIT(cv) pthread_cond_wait(&cv, &mu)
#define WAKE(cv) pthread_cond_broadcast(&cv)
static int cores(void) { return (int)sysconf(_SC_NPROCESSORS_ONLN); }
#endif

typedef struct {
    uint8_t *in, *out;      // `in` starts with the end of the block before
    size_t back, n, got, given;
    int state, last, bad;
} block;
static block ring[MOST * 2];
static int slots, threads, quit, level_now;
// Blocks are filled at `fill`, and come out at `take`, in order.
static unsigned fill, take;
static z_stream own;        // for files too small to share out
static int own_ready, own_level, sharing, failed, finished;

static void squash(z_stream *z, block *b) {
    b->bad = deflateReset(z) != Z_OK || (b->back && deflateSetDictionary(z, b->in + BACK - b->back, (uInt)b->back) != Z_OK);
    z->next_in = b->in + BACK; z->avail_in = (uInt)b->n;
    z->next_out = b->out; z->avail_out = ROOM;
    if (!b->bad) {
        int r = deflate(z, b->last ? Z_FINISH : Z_SYNC_FLUSH);
        b->bad = b->last ? r != Z_STREAM_END : r != Z_OK || z->avail_in || !z->avail_out;
    }
    b->got = ROOM - z->avail_out;
    b->given = 0;
}

static
#ifdef _WIN32
DWORD WINAPI
#else
void *
#endif
worker(void *with) {
    z_stream z;
    int level = -100;
    (void)with;
    LOCK();
    for (;;) {
        block *b = NULL;
        for (unsigned i = take; i != fill && !b; i++) if (ring[i % (unsigned)slots].state == FULL) b = &ring[i % (unsigned)slots];
        if (!b) { if (quit) break; WAIT(work_cv); continue; }
        b->state = TAKEN;
        int want = level_now;
        UNLOCK();
        if (want != level) {
            if (level != -100) deflateEnd(&z);
            memset(&z, 0, sizeof z);
            level = deflateInit2(&z, want, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) == Z_OK ? want : -100;
        }
        if (level == -100) b->bad = 1; else squash(&z, b);
        LOCK();
        b->state = DONE;
        WAKE(done_cv);
    }
    UNLOCK();
    if (level != -100) deflateEnd(&z);
    return 0;
}

// Two blocks for every thread, so none has to wait. 0 when there's only the one core, or not enough memory.
static int gather(void) {
    if (threads) return 1;
    int n = cores();
    if (n < 2) return 0;
    if (n > MOST) n = MOST;
    slots = n * 2;
    for (int i = 0; i < slots; i++) {
        block *b = &ring[i];
        if (!b->in) b->in = malloc(BACK + BLOCK);
        if (!b->out) b->out = malloc(ROOM);
        if (!b->in || !b->out) return 0;
    }
    quit = 0;
    for (; threads < n; threads++) {
#ifdef _WIN32
        if (!(thread[threads] = CreateThread(NULL, 0, worker, NULL, 0, NULL))) break;
        SetThreadPriority(thread[threads], THREAD_PRIORITY_BELOW_NORMAL);
#else
        if (pthread_create(&thread[threads], NULL, worker, NULL)) break;
#endif
    }
    return threads > 0;
}

// Waits for whatever is still being squashed, and forgets it.
static void settle(void) {
    LOCK();
    for (unsigned i = take; i != fill; i++) {
        block *b = &ring[i % (unsigned)slots];
        if (b->state == FULL) b->state = DONE;
        while (b->state != DONE) WAIT(done_cv);
    }
    for (int i = 0; i < slots; i++) ring[i].state = FREE;
    fill = take = 0;
    UNLOCK();
}

void many_rest(void) {
    if (threads) {
        settle();
        LOCK(); quit = 1; WAKE(work_cv); UNLOCK();
        while (threads) {
#ifdef _WIN32
            WaitForSingleObject(thread[--threads], INFINITE); CloseHandle(thread[threads]);
#else
            pthread_join(thread[--threads], NULL);
#endif
        }
    }
    for (int i = 0; i < MOST * 2; i++) { free(ring[i].in); free(ring[i].out); memset(&ring[i], 0, sizeof ring[i]); }
    if (own_ready) deflateEnd(&own);
    own_ready = 0;
}

int many_start(z_stream *s, int level) {
    if (own_ready && own_level != level) { deflateEnd(&own); own_ready = 0; }
    if (!own_ready) {
        memset(&own, 0, sizeof own);
        int r = deflateInit2(&own, level, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
        if (r != Z_OK) return r;
        own_ready = 1; own_level = level;
    } else if (deflateReset(&own) != Z_OK) return Z_STREAM_ERROR;
    sharing = -1;
    failed = finished = 0;
    if (slots) settle();
    LOCK(); level_now = level; UNLOCK();
    ring[0].n = ring[0].back = 0;
    s->total_in = s->total_out = 0;
    return Z_OK;
}

static void hand_over(block *b, int last) {
    // The next block starts by knowing how this one ended.
    block *next = &ring[(fill + 1) % (unsigned)slots];
    LOCK();
    b->last = last;
    b->state = FULL;
    fill++;
    WAKE(work_cv);
    if (!last) {
        // That slot has been emptied already: there are never more than `slots - 1` waiting.
        while (next->state != FREE) WAIT(done_cv);
        UNLOCK();
        next->back = b->n < BACK ? b->n : BACK;
        memcpy(next->in + BACK - next->back, b->in + BACK + b->n - next->back, next->back);
        next->n = 0;
        return;
    }
    UNLOCK();
}

// Gives out what's ready. Waits for it when `must`.
static int drain(z_stream *s, int must) {
    while (s->avail_out) {
        LOCK();
        if (take == fill) { UNLOCK(); return 0; }
        block *b = &ring[take % (unsigned)slots];
        while (must && b->state != DONE) WAIT(done_cv);
        int ready = b->state == DONE;
        UNLOCK();
        if (!ready) return 0;
        if (b->bad) { failed = 1; return 0; }
        size_t n = b->got - b->given;
        if (n > s->avail_out) n = s->avail_out;
        memcpy(s->next_out, b->out + b->given, n);
        s->next_out += n; s->avail_out -= (uInt)n; s->total_out += n; b->given += n;
        if (b->given == b->got) { LOCK(); b->state = FREE; take++; UNLOCK(); must = 0; }
    }
    return 1;
}

static int alone(z_stream *s, int flush) {
    own.next_in = s->next_in; own.avail_in = s->avail_in; own.next_out = s->next_out; own.avail_out = s->avail_out;
    int r = deflate(&own, flush);
    s->total_in += s->avail_in - own.avail_in; s->total_out += s->avail_out - own.avail_out;
    s->next_in = own.next_in; s->avail_in = own.avail_in; s->next_out = own.next_out; s->avail_out = own.avail_out;
    return r;
}

int many_deflate(z_stream *s, int flush) {
    if (failed) return Z_STREAM_ERROR;
    if (sharing < 0) {
        // The first look at it. A file that's all here already, or nearly, isn't worth sharing out.
        sharing = flush != Z_FINISH && s->avail_in >= BLOCK && gather();
        if (sharing) { settle(); ring[0].n = ring[0].back = 0; }
    }
    if (!sharing) return alone(s, flush);
    if (finished == 2) return Z_STREAM_END;
    for (;;) {
        drain(s, 0);
        if (failed) return Z_STREAM_ERROR;
        if (!s->avail_out) return Z_OK;
        if (!s->avail_in) break;
        block *b = &ring[fill % (unsigned)slots];
        if (b->n == BLOCK) {
            if (fill - take >= (unsigned)slots - 1) { drain(s, 1); continue; }
            hand_over(b, 0);
            continue;
        }
        size_t n = BLOCK - b->n;
        if (n > s->avail_in) n = s->avail_in;
        memcpy(b->in + BACK + b->n, s->next_in, n);
        b->n += n; s->next_in += n; s->avail_in -= (uInt)n; s->total_in += n;
    }
    if (flush != Z_FINISH) return Z_OK;
    if (!finished) { hand_over(&ring[fill % (unsigned)slots], 1); finished = 1; }
    while (s->avail_out) {
        if (take == fill) { finished = 2; return Z_STREAM_END; }
        drain(s, 1);
        if (failed) return Z_STREAM_ERROR;
    }
    return Z_OK;
}

int many_end(z_stream *s) { (void)s; if (slots) settle(); return Z_OK; }
