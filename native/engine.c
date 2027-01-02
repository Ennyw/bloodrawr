// Starts the engine, and turns what it says into an archive that `unpack.c` can read like any other. So names are made
// safe, folders made and files written by the same code for a `.rawr` as for everything else.
#define _GNU_SOURCE
#define __LIBARCHIVE_BUILD 1
#include <archive_platform.h>
#include "engine.h"
#include <archive_entry.h>
#include <archive_read_private.h>
#include <archive_private.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

static char *other;
void blood_rawr_engine(const uint8_t *path, size_t n) {
    free(other);
    other = n ? malloc(n + 1) : NULL;
    if (other) { memcpy(other, path, n); other[n] = 0; }
}

// Everything it's told, each part with a nought after it.
static char *told(const char *parts[4], const char *names, size_t *n) {
    size_t all = strlen(names) + 2;
    for (int i = 0; i < 4; i++) all += strlen(parts[i]) + 1;
    char *out = malloc(all), *at = out;
    if (!out) return NULL;
    for (int i = 0; i < 4; i++) { size_t k = strlen(parts[i]) + 1; memcpy(at, parts[i], k); at += k; }
    while (*names) {
        size_t k = strcspn(names, "\n");
        if (k) { memcpy(at, names, k); at += k; *at++ = 0; }
        names += k;
        if (*names) names++;
    }
    *n = (size_t)(at - out);
    return out;
}

#ifdef _WIN32
static CRITICAL_SECTION guard;
static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK set_up(PINIT_ONCE o, PVOID p, PVOID *c) { (void)o; (void)p; (void)c; InitializeCriticalSection(&guard); return TRUE; }
static void lock(void) { InitOnceExecuteOnce(&once, set_up, NULL, NULL); EnterCriticalSection(&guard); }
static void unlock_(void) { LeaveCriticalSection(&guard); }
static HANDLE child, ear;

int engine_start(const char *verb, const char *path, const char *into, const char *password, const char *names) {
    const char *parts[4] = {verb, path, into, password};
    size_t n;
    static wchar_t exe[32768], line[32800];
    HANDLE in_r = NULL, in_w = NULL, out_r = NULL, out_w = NULL, nul = INVALID_HANDLE_VALUE;
    SECURITY_ATTRIBUTES pass = {sizeof pass, NULL, TRUE};
    STARTUPINFOEXW si = {0};
    PROCESS_INFORMATION pi = {0};
    SIZE_T room = 0;
    int ok = 0;
    char *text = told(parts, names, &n);
    if (!text) return 0;
    if (other) MultiByteToWideChar(CP_UTF8, 0, other, -1, exe, 32768);
    else if (!GetModuleFileNameW(NULL, exe, 32768)) goto out;
    swprintf(line, 32800, L"\"%ls\" --engine", exe);
    if (!CreatePipe(&in_r, &in_w, &pass, 65536) || !CreatePipe(&out_r, &out_w, &pass, 1 << 20)) goto out;
    nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &pass, OPEN_EXISTING, 0, NULL);
    SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    // It gets these three and nothing else that happens to be open.
    HANDLE only[3] = {in_r, out_w, nul};
    InitializeProcThreadAttributeList(NULL, 1, 0, &room);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = in_r;
    si.StartupInfo.hStdOutput = out_w;
    si.StartupInfo.hStdError = nul;
    si.lpAttributeList = malloc(room);
    if (!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &room)) goto out;
    UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, only, sizeof only, NULL, NULL);
    ok = CreateProcessW(exe, line, NULL, NULL, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!ok) goto out;
    CloseHandle(pi.hThread);
    lock(); child = pi.hProcess; unlock_();
    ear = out_r;
    out_r = NULL;
    CloseHandle(in_r); in_r = NULL;
    CloseHandle(out_w); out_w = NULL;
    for (size_t at = 0; at < n;) {
        DWORD put = 0;
        if (!WriteFile(in_w, text + at, (DWORD)(n - at > 60000 ? 60000 : n - at), &put, NULL)) break;
        at += put;
    }
out:
    SecureZeroMemory(text, n);
    free(text);
    free(si.lpAttributeList);
    if (in_r) CloseHandle(in_r);
    if (in_w) CloseHandle(in_w);
    if (out_r) CloseHandle(out_r);
    if (out_w) CloseHandle(out_w);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    return ok;
}
static long hear_some(void *out, size_t n) {
    DWORD got = 0;
    return ear && ReadFile(ear, out, (DWORD)(n > 1 << 20 ? 1 << 20 : n), &got, NULL) ? (long)got : 0;
}
void engine_kill(void) { lock(); if (child) TerminateProcess(child, 9); unlock_(); }
void engine_end(void) {
    if (ear) { CloseHandle(ear); ear = NULL; }
    lock(); HANDLE c = child; child = NULL; unlock_();
    if (!c) return;
    // With nobody listening it stops by itself. This is for when it doesn't.
    if (WaitForSingleObject(c, 5000) != WAIT_OBJECT_0) { TerminateProcess(c, 9); WaitForSingleObject(c, 5000); }
    CloseHandle(c);
}
#else
static pthread_mutex_t guard = PTHREAD_MUTEX_INITIALIZER;
static pid_t child;
static int ear = -1;

int engine_start(const char *verb, const char *path, const char *into, const char *password, const char *names) {
    const char *parts[4] = {verb, path, into, password};
    size_t n;
    int in[2], out[2], ok;
    pid_t pid = 0;
    char *text = told(parts, names, &n);
    if (!text) return 0;
    if (pipe2(in, O_CLOEXEC)) { free(text); return 0; }
    if (pipe2(out, O_CLOEXEC)) { close(in[0]); close(in[1]); free(text); return 0; }
    posix_spawn_file_actions_t to;
    posix_spawn_file_actions_init(&to);
    posix_spawn_file_actions_adddup2(&to, in[0], 0);
    posix_spawn_file_actions_adddup2(&to, out[1], 1);
    posix_spawn_file_actions_addopen(&to, 2, "/dev/null", O_WRONLY, 0);
    char *args[] = {"BloodRawr", "--engine", NULL};
    ok = posix_spawn(&pid, other ? other : "/proc/self/exe", &to, NULL, args, environ) == 0;
    posix_spawn_file_actions_destroy(&to);
    close(in[0]);
    close(out[1]);
    if (ok) {
        pthread_mutex_lock(&guard); child = pid; pthread_mutex_unlock(&guard);
        ear = out[0];
        // If it's gone already, writing to it mustn't take us with it.
        sigset_t pipes, before;
        sigemptyset(&pipes); sigaddset(&pipes, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &pipes, &before);
        for (size_t at = 0; at < n;) {
            ssize_t put = write(in[1], text + at, n - at);
            if (put < 0 && errno == EINTR) continue;
            if (put <= 0) break;
            at += (size_t)put;
        }
        struct timespec now = {0, 0};
        sigtimedwait(&pipes, NULL, &now);
        pthread_sigmask(SIG_SETMASK, &before, NULL);
    } else close(out[0]);
    close(in[1]);
    for (size_t i = 0; i < n; i++) ((volatile char *)text)[i] = 0;
    free(text);
    return ok;
}
static long hear_some(void *out, size_t n) {
    ssize_t got;
    do got = ear < 0 ? 0 : read(ear, out, n); while (got < 0 && errno == EINTR);
    return got > 0 ? (long)got : 0;
}
void engine_kill(void) { pthread_mutex_lock(&guard); if (child) kill(child, SIGKILL); pthread_mutex_unlock(&guard); }
void engine_end(void) {
    if (ear >= 0) { close(ear); ear = -1; }
    pthread_mutex_lock(&guard);
    pid_t c = child;
    pthread_mutex_unlock(&guard);
    if (!c) return;
    int how, gone = 0;
    for (int i = 0; i < 5000 && !(gone = waitpid(c, &how, WNOHANG) != 0); i++) usleep(1000);
    if (!gone) { kill(c, SIGKILL); waitpid(c, &how, 0); }
    pthread_mutex_lock(&guard); child = 0; pthread_mutex_unlock(&guard);
}
#endif

int engine_hear(void *out, size_t n) {
    for (char *at = out; n;) {
        long got = hear_some(at, n);
        if (got <= 0) return 0;
        at += got;
        n -= (size_t)got;
    }
    return 1;
}

// ---------------------------------------------------------------- as an archive

static char room[262144];
static la_ssize_t from_ear(struct archive *a, void *with, const void **out) {
    (void)a; (void)with;
    *out = room;
    return (la_ssize_t)hear_some(room, sizeof room);
}
static int close_ear(struct archive *a, void *with) { (void)a; (void)with; engine_end(); return ARCHIVE_OK; }

static int just_names, in_file;
static uint32_t left;
static int64_t at_byte;
static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const unsigned char *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }

static int cut_short(struct archive_read *a) { archive_set_error(&a->archive, 84, "Truncated"); return ARCHIVE_FATAL; }
static int bid(struct archive_read *a, int best) { (void)a; (void)best; return 99; }
static int give(struct archive_read *a, const void **out, size_t *n, int64_t *at) {
    *out = NULL; *n = 0; *at = at_byte;
    if (!in_file) return ARCHIVE_EOF;
    if (!left) {
        const unsigned char *p = __archive_read_ahead(a, 4, NULL);
        if (!p) return cut_short(a);
        left = le32(p);
        __archive_read_consume(a, 4);
        if (!left) {
            in_file = 0;
            p = __archive_read_ahead(a, 1, NULL);
            if (!p) return cut_short(a);
            int good = p[0] == 'G';
            __archive_read_consume(a, 1);
            if (good) return ARCHIVE_EOF;
            // Only this one's spoilt. Whatever comes after it may be fine.
            archive_set_error(&a->archive, 84, "crc");
            return ARCHIVE_FAILED;
        }
    }
    ssize_t have = 0;
    const void *p = __archive_read_ahead(a, 1, &have);
    if (!p || have <= 0) return cut_short(a);
    if (have > left) have = left;
    left -= (uint32_t)have;
    at_byte += have;
    *out = p;
    *n = (size_t)have;
    __archive_read_consume(a, have);
    return ARCHIVE_OK;
}
static int skip(struct archive_read *a) {
    const void *p;
    size_t n;
    int64_t at;
    int r;
    while ((r = give(a, &p, &n, &at)) == ARCHIVE_OK) {}
    return r == ARCHIVE_EOF || r == ARCHIVE_FAILED ? ARCHIVE_OK : r;
}
static int head(struct archive_read *a, struct archive_entry *e) {
    a->archive.archive_format = ARCHIVE_FORMAT_7ZIP;
    a->archive.archive_format_name = "rawr";
    const unsigned char *p = __archive_read_ahead(a, 1, NULL);
    if (!p) return cut_short(a);
    if (p[0] == 'Z') return ARCHIVE_EOF;
    if (p[0] != 'F' && p[0] != 'D') return cut_short(a);
    if (!(p = __archive_read_ahead(a, 22, NULL))) return cut_short(a);
    int dir = p[0] == 'D', runs = p[1];
    uint64_t size = le64(p + 2), when = le64(p + 10);
    uint32_t n = le32(p + 18);
    __archive_read_consume(a, 22);
    if (n > 1 << 20 || size > INT64_MAX || (n && !(p = __archive_read_ahead(a, n, NULL)))) return cut_short(a);
    char *name = malloc(n + 1);
    if (!name) return ARCHIVE_FATAL;
    memcpy(name, p, n);
    name[n] = 0;
    __archive_read_consume(a, n);
    archive_entry_set_pathname_utf8(e, name);
#ifndef _WIN32
    archive_entry_set_pathname(e, name);
#endif
    free(name);
    archive_entry_set_filetype(e, dir ? AE_IFDIR : AE_IFREG);
    archive_entry_set_perm(e, dir || runs ? 0755 : 0644);
    archive_entry_set_size(e, (la_int64_t)size);
    if (when) archive_entry_set_mtime(e, (time_t)when, 0);
    in_file = !just_names;
    left = 0;
    at_byte = 0;
    return ARCHIVE_OK;
}

struct archive *engine_archive(int listing) {
    struct archive *a = archive_read_new();
    just_names = listing;
    in_file = 0;
    if (a && __archive_read_register_format((struct archive_read *)a, NULL, "rawr", bid, NULL, head, give, skip, NULL, NULL, NULL, NULL) == ARCHIVE_OK
        && archive_read_open(a, NULL, NULL, from_ear, close_ear) == ARCHIVE_OK) return a;
    if (a) archive_read_free(a);
    engine_end();
    return NULL;
}
