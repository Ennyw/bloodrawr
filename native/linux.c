// What Blood's window can't do on Linux yet: a file picker, showing a file in its folder, files dragged in, and
// the files the app was opened with. Pickers belong to the desktop, so this asks KDE's or GNOME's for one.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// The app runs on systems a few years older than the one it was built on. These four came with newer ones.
#if defined(__x86_64__) && defined(__GLIBC__)
#include <sys/random.h>
double old_fmod(double, double);
float old_fmodf(float, float);
long old_strtol(const char *, char **, int);
unsigned long old_strtoul(const char *, char **, int);
__asm__(".symver old_fmod,fmod@GLIBC_2.2.5\n.symver old_fmodf,fmodf@GLIBC_2.2.5\n.symver old_strtol,strtol@GLIBC_2.2.5\n.symver old_strtoul,strtoul@GLIBC_2.2.5");
#define OURS __attribute__((used, visibility("hidden")))
OURS double fmod(double a, double b) { return old_fmod(a, b); }
OURS float fmodf(float a, float b) { return old_fmodf(a, b); }
OURS long __isoc23_strtol(const char *s, char **end, int base) { return old_strtol(s, end, base); }
OURS unsigned long __isoc23_strtoul(const char *s, char **end, int base) { return old_strtoul(s, end, base); }
OURS void arc4random_buf(void *out, size_t n) {
    for (char *p = out; n;) {
        ssize_t got = getrandom(p, n, 0);
        if (got < 0 && errno != EINTR) abort();
        if (got > 0) { p += got; n -= (size_t)got; }
    }
}
#endif

extern char **environ;
uint64_t blood_linux_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);
enum { KEY = 7, F12 = 0xF70F };

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char *paths;
static size_t used;
static int asking;

static char *copy(const uint8_t *s, size_t n) {
    char *out = malloc(n + 1);
    if (out) { memcpy(out, s, n); out[n] = 0; }
    return out;
}

// Presses F12 until the app collects what's waiting. The window may not be up yet, or may not be listening.
static void wake(void) {
    for (int i = 0; i < 150; i++) {
        pthread_mutex_lock(&mu);
        int waiting = used > 0;
        pthread_mutex_unlock(&mu);
        if (!waiting) return;
        // The app opens one window, which gets the first number.
        (void)blood_linux_post_event((1ull << 32) | 1u, KEY, 0, F12, 0);
        usleep(100000);
    }
}

static void hand_over(char *text, size_t n) {
    pthread_mutex_lock(&mu);
    free(paths);
    paths = text;
    used = n;
    pthread_mutex_unlock(&mu);
    wake();
}

// Runs a program and keeps what it prints. Its exit code, or -1 when it isn't installed.
static int run(char *const argv[], char **out, size_t *n) {
    int pipes[2] = {-1, -1}, status = 0;
    if (pipe2(pipes, O_CLOEXEC)) return -1;
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_adddup2(&act, pipes[1], 1);
    posix_spawn_file_actions_addopen(&act, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid;
    int bad = posix_spawnp(&pid, argv[0], &act, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&act);
    close(pipes[1]);
    size_t len = 0, cap = 0;
    char *text = NULL;
    while (!bad) {
        if (cap - len < 4096) {
            char *more = realloc(text, cap = cap * 2 + 8192);
            if (!more) break;
            text = more;
        }
        ssize_t got = read(pipes[0], text + len, cap - len - 1);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        len += (size_t)got;
    }
    close(pipes[0]);
    if (!bad) while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (out) { *out = text; *n = len; } else free(text);
    if (bad || !WIFEXITED(status) || WEXITSTATUS(status) == 127) return -1;
    return WEXITSTATUS(status);
}

static void *arrived(void *none) { (void)none; wake(); return NULL; }

static void in_background(void *(*what)(void *), void *with) {
    pthread_t t;
    if (!pthread_create(&t, NULL, what, with)) pthread_detach(t);
}

#if __has_include(<xcb/xcb.h>)
#include <xcb/xcb.h>
// Files dragged in, under X11. Blood's window doesn't listen for them, but XDND lets a window name another to
// answer for it, so this keeps a tiny hidden one on a connection of its own.
static xcb_connection_t *x;
enum { PID, AWARE, PROXY, ENTER, POSITION, STATUS, DROP, FINISHED, SELECTION, TYPES, COPY, URIS, HERE, ATOMS };
static xcb_atom_t atom[ATOMS];

static xcb_get_property_reply_t *prop(xcb_window_t w, xcb_atom_t what, uint32_t words) {
    return xcb_get_property_reply(x, xcb_get_property(x, 0, w, what, XCB_ATOM_ANY, 0, words), NULL);
}

// This app's window, somewhere under `at`.
static xcb_window_t find_window(xcb_window_t at, int deep) {
    xcb_query_tree_reply_t *t = xcb_query_tree_reply(x, xcb_query_tree(x, at), NULL);
    xcb_window_t found = 0;
    for (int i = 0; t && !found && i < xcb_query_tree_children_length(t); i++) {
        xcb_window_t w = xcb_query_tree_children(t)[i];
        xcb_get_property_reply_t *p = prop(w, atom[PID], 1);
        if (p && p->format == 32 && p->value_len == 1 && *(uint32_t *)xcb_get_property_value(p) == (uint32_t)getpid()) found = w;
        free(p);
        if (!found && deep) found = find_window(w, deep - 1);
    }
    free(t);
    return found;
}

static void tell(xcb_window_t to, xcb_atom_t what, xcb_window_t from, uint32_t yes, uint32_t third, uint32_t last) {
    xcb_client_message_event_t e = {.response_type = XCB_CLIENT_MESSAGE, .format = 32, .window = to, .type = what};
    e.data.data32[0] = from; e.data.data32[1] = yes; e.data.data32[2] = third; e.data.data32[4] = last;
    xcb_send_event(x, 0, to, 0, (const char *)&e);
    xcb_flush(x);
}

static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

// Turns `file://` addresses, a line each, into paths and hands them over.
static void drop(const char *s, size_t n) {
    char *out = malloc(n + 2), *o = out;
    for (size_t at = 0; out && at < n;) {
        const char *line = s + at, *end = memchr(line, '\n', n - at), *p;
        size_t w = end ? (size_t)(end - line) : n - at;
        at += w + 1;
        while (w && (line[w - 1] == '\r' || !line[w - 1])) w--;
        if (w < 8 || memcmp(line, "file://", 7) || !(p = memchr(line + 7, '/', w - 7))) continue;
        for (end = line + w; p < end; p++) {
            int a = *p == '%' && end - p > 2 ? hex(p[1]) : -1, b = a < 0 ? -1 : hex(p[2]);
            if (b >= 0) p += 2;
            *o++ = b >= 0 ? (char)(a * 16 + b) : *p;
        }
        if (o[-1] == '/' && o - out > 1 && o[-2] != '\n') o--;
        *o++ = '\n';
    }
    if (o > out) hand_over(out, (size_t)(o - out)); else free(out);
}

static void *listen_for_drops(void *none) {
    (void)none;
    x = xcb_connect(NULL, NULL);
    if (xcb_connection_has_error(x)) return NULL;
    const char *names[ATOMS] = {"_NET_WM_PID", "XdndAware", "XdndProxy", "XdndEnter", "XdndPosition", "XdndStatus", "XdndDrop", "XdndFinished",
        "XdndSelection", "XdndTypeList", "XdndActionCopy", "text/uri-list", "BLOODRAWR_DROP"};
    for (int i = 0; i < ATOMS; i++) {
        xcb_intern_atom_reply_t *a = xcb_intern_atom_reply(x, xcb_intern_atom(x, 0, (uint16_t)strlen(names[i]), names[i]), NULL);
        if (a) atom[i] = a->atom;
        free(a);
    }
    xcb_screen_t *screen = xcb_setup_roots_iterator(xcb_get_setup(x)).data;
    xcb_window_t top = 0, me = xcb_generate_id(x), source = 0;
    for (int i = 0; i < 300 && !(top = find_window(screen->root, 3)); i++) usleep(100000);
    if (!top) return NULL;
    uint32_t five = 5;
    xcb_create_window(x, 0, me, screen->root, -9, -9, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, screen->root_visual, 0, NULL);
    for (int i = 0; i < 2; i++) {
        xcb_change_property(x, XCB_PROP_MODE_REPLACE, i ? top : me, atom[PROXY], XCB_ATOM_WINDOW, 32, 1, &me);
        xcb_change_property(x, XCB_PROP_MODE_REPLACE, i ? top : me, atom[AWARE], XCB_ATOM_ATOM, 32, 1, &five);
    }
    // Smaller than this and the buttons run out of room. Word 0 says which of the others count.
    uint32_t hints[18] = {0};
    xcb_get_property_reply_t *old = prop(top, XCB_ATOM_WM_NORMAL_HINTS, 18);
    if (old && old->format == 32) memcpy(hints, xcb_get_property_value(old), old->value_len * 4);
    free(old);
    hints[0] |= 1 << 4; hints[5] = 640; hints[6] = 480;
    xcb_change_property(x, XCB_PROP_MODE_REPLACE, top, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 32, 18, hints);
    xcb_flush(x);
    int good = 0;
    xcb_generic_event_t *e;
    while ((e = xcb_wait_for_event(x))) {
        int kind = e->response_type & 0x7f;
        if (kind == XCB_CLIENT_MESSAGE) {
            xcb_client_message_event_t *m = (void *)e;
            uint32_t *d = m->data.data32;
            if (m->type == atom[ENTER]) {
                source = d[0];
                good = d[2] == atom[URIS] || d[3] == atom[URIS] || d[4] == atom[URIS];
                xcb_get_property_reply_t *p = d[1] & 1 ? prop(source, atom[TYPES], 256) : NULL;
                for (uint32_t i = 0; p && p->format == 32 && i < p->value_len; i++) good |= ((uint32_t *)xcb_get_property_value(p))[i] == atom[URIS];
                free(p);
            } else if (m->type == atom[POSITION]) tell(d[0], atom[STATUS], top, good ? 3 : 0, 0, good ? atom[COPY] : 0);
            else if (m->type == atom[DROP]) {
                source = d[0];
                if (good) xcb_convert_selection(x, me, atom[SELECTION], atom[URIS], atom[HERE], d[2]);
                else tell(source, atom[FINISHED], top, 0, 0, 0);
                xcb_flush(x);
            }
        } else if (kind == XCB_SELECTION_NOTIFY) {
            xcb_get_property_reply_t *p = ((xcb_selection_notify_event_t *)e)->property ? prop(me, atom[HERE], 1 << 20) : NULL;
            int n = p && p->format == 8 ? xcb_get_property_value_length(p) : 0;
            xcb_delete_property(x, me, atom[HERE]);
            tell(source, atom[FINISHED], top, n > 0, n > 0 ? atom[COPY] : 0, 0);
            if (n > 0) drop(xcb_get_property_value(p), (size_t)n);
            free(p);
        }
        free(e);
    }
    return NULL;
}
#endif

// `text` holds the files the app was started with, a line each.
// The first line is the name of a job, not a file.
static int named;
void blood_rawr_start(const uint8_t *text, size_t len) {
    // GNOME on Wayland leaves title bars to the app, and this one hasn't got any. Through X11 it draws one.
    const char *desk = getenv("XDG_CURRENT_DESKTOP"), *show = getenv("DISPLAY"), *way;
    if (desk && strstr(desk, "GNOME") && show && *show) unsetenv("WAYLAND_DISPLAY");
    way = getenv("WAYLAND_DISPLAY");
#if __has_include(<xcb/xcb.h>)
    if (show && *show && !(way && *way)) in_background(listen_for_drops, NULL);
#endif
    // A file manager gives whole paths, but a person in a terminal may not.
    char here[4096], *out = malloc(len + 1);
    size_t n = 0, cap = len + 1;
    if (!getcwd(here, sizeof here)) here[0] = 0;
    for (size_t at = 0; out && at < len;) {
        const char *line = (const char *)text + at, *end = memchr(line, '\n', len - at);
        size_t w = end ? (size_t)(end - line) : len - at, h = strlen(here);
        if (w) {
            char *more = realloc(out, cap += h + 2);
            if (!more) break;
            out = more;
            if (line[0] != '/' && h && !(named && !at)) { memcpy(out + n, here, h); n += h; out[n++] = '/'; }
            memcpy(out + n, line, w); n += w;
            out[n++] = '\n';
        }
        at += w + 1;
    }
    if (!n) { free(out); return; }
    paths = out; used = n;
    in_background(arrived, NULL);
}

// Bytes waiting. Copies them, and forgets them, only when they all fit.
uint64_t blood_rawr_take_drop(uint8_t *out, size_t cap) {
    pthread_mutex_lock(&mu);
    uint64_t n = used;
    if (n && n <= cap) { memcpy(out, paths, used); used = 0; }
    pthread_mutex_unlock(&mu);
    return n;
}

static void *ask(void *with) {
    char *dir = with, *got = NULL, *slashed = NULL;
    size_t n = 0;
    if (asprintf(&slashed, "%s/", dir) < 0) slashed = NULL;
    const char *title = "Choose files to squash", *desk = getenv("XDG_CURRENT_DESKTOP");
    char *kde[] = {"kdialog", "--title", (char *)title, "--multiple", "--separate-output", "--getopenfilename", dir, NULL};
    char *gnome[] = {"zenity", "--file-selection", "--multiple", "--separator=\n", "--title", (char *)title, "--filename", slashed ? slashed : dir, NULL};
    int kde_first = desk && strstr(desk, "KDE"), code = run(kde_first ? kde : gnome, &got, &n);
    if (code < 0) { free(got); got = NULL; n = 0; code = run(kde_first ? gnome : kde, &got, &n); }
    // The first line says what this is: `+` files to add, `!` no picker to be found.
    char *text = NULL;
    size_t all = 0;
    if (code < 0) { text = strdup("!\n"); all = 2; }
    else if (code == 0 && n && (text = malloc(n + 3))) {
        memcpy(text, "+\n", 2); memcpy(text + 2, got, n); all = n + 2;
        if (text[all - 1] != '\n') text[all++] = '\n';
    }
    free(got); free(dir); free(slashed);
    if (text) hand_over(text, all);
    pthread_mutex_lock(&mu); asking = 0; pthread_mutex_unlock(&mu);
    return NULL;
}

// Asks for files to add, without stopping the window. They arrive like a drop.
void blood_rawr_choose(const uint8_t *dir, size_t len) {
    pthread_mutex_lock(&mu);
    int busy = asking;
    asking = 1;
    pthread_mutex_unlock(&mu);
    if (busy) return;
    char *where = copy(dir, len);
    if (where) in_background(ask, where);
}

static void *show(void *with) {
    char *path = with, *uri = malloc(strlen(path) * 3 + 32), *o = uri;
    if (uri) {
        o += sprintf(o, "array:string:file://");
        for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
            int plain = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr("/-_.~", *p);
            o += plain ? sprintf(o, "%c", *p) : sprintf(o, "%%%02X", *p);
        }
        char *files[] = {"dbus-send", "--session", "--print-reply", "--dest=org.freedesktop.FileManager1", "--type=method_call",
            "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1.ShowItems", uri, "string:", NULL};
        if (run(files, NULL, NULL) != 0) {
            struct stat s;
            char *slash = strrchr(path, '/');
            if ((stat(path, &s) || !S_ISDIR(s.st_mode)) && slash && slash != path) *slash = 0;
            char *open[] = {"xdg-open", path, NULL};
            (void)run(open, NULL, NULL);
        }
    }
    free(uri); free(path);
    return NULL;
}

// Shows a file or folder where it lives, in whatever this desktop uses to look at files.
void blood_rawr_show(const uint8_t *path, size_t len) {
    char *p = copy(path, len);
    if (p) in_background(show, p);
}

void blood_rawr_alert(const uint8_t *text, size_t len) {
    char *t = copy(text, len);
    if (!t) return;
    fprintf(stderr, "%s\n", t);
    char *gnome[] = {"zenity", "--info", "--title", "BloodRawr", "--text", t, NULL}, *kde[] = {"kdialog", "--title", "BloodRawr", "--msgbox", t, NULL};
    if (run(gnome, NULL, NULL) < 0) (void)run(kde, NULL, NULL);
    free(t);
}

uint32_t blood_rawr_drives(void) { return 0; }

// Seconds to add to a UTC time to get the clock on this PC's wall at that moment.
int64_t blood_rawr_zone(int64_t unix_seconds) {
    time_t t = (time_t)unix_seconds;
    struct tm at;
    return localtime_r(&t, &at) ? (int64_t)at.tm_gmtoff : 0;
}

// Bytes free on the disk that holds a folder, or its whole size.
uint64_t blood_rawr_disk(const uint8_t *path, size_t n, uint32_t whole) {
    char *p = copy(path, n);
    struct statvfs v;
    int bad = !p || statvfs(p, &v);
    free(p);
    return bad ? 0 : (uint64_t)(whole ? v.f_blocks : v.f_bavail) * v.f_frsize;
}

static int is_folder(const char *p) { struct stat s; return !stat(p, &s) && S_ISDIR(s.st_mode); }

// The Downloads folder, wherever this person keeps it. Home when there isn't one.
uint64_t blood_rawr_downloads(uint8_t *out, size_t cap) {
    const char *home = getenv("HOME"), *config = getenv("XDG_CONFIG_HOME");
    if (!home || !*home) return 0;
    char file[4096], line[4096], best[4096];
    snprintf(best, sizeof best, "%s/Downloads", home);
    if (config && *config) snprintf(file, sizeof file, "%s/user-dirs.dirs", config);
    else snprintf(file, sizeof file, "%s/.config/user-dirs.dirs", home);
    FILE *f = fopen(file, "re");
    while (f && fgets(line, sizeof line, f)) {
        char *at = strstr(line, "XDG_DOWNLOAD_DIR=\""), *end;
        if (at != line || !(end = strrchr(line, '"')) || end < at + 18) continue;
        *end = 0;
        at += 18;
        if (!strncmp(at, "$HOME", 5)) snprintf(best, sizeof best, "%s%s", home, at + 5);
        else if (*at == '/') snprintf(best, sizeof best, "%s", at);
    }
    if (f) fclose(f);
    if (!is_folder(best)) snprintf(best, sizeof best, "%s", home);
    size_t n = strlen(best);
    while (n > 1 && best[n - 1] == '/') n--;
    if (n > cap) return 0;
    memcpy(out, best, n);
    return n;
}

// Remembers whether the lights are on: 1 on, 0 off, anything else just asks.
uint32_t blood_rawr_light(uint32_t want) {
    const char *home = getenv("HOME"), *config = getenv("XDG_CONFIG_HOME");
    char dir[4000], file[4096];
    if (config && *config) snprintf(dir, sizeof dir, "%s", config);
    else if (home && *home) snprintf(dir, sizeof dir, "%s/.config", home);
    else return 0;
    if (want < 2) {
        (void)mkdir(dir, 0700);
        snprintf(file, sizeof file, "%s/bloodrawr", dir);
        FILE *f = fopen(file, "we");
        if (f) { fputs(want ? "light\n" : "dark\n", f); fclose(f); }
        return want;
    }
    snprintf(file, sizeof file, "%s/bloodrawr", dir);
    FILE *f = fopen(file, "re");
    int c = f ? fgetc(f) : 0;
    if (f) fclose(f);
    return c == 'l';
}

// Whether the popup's due: the first time ever, then after `gap` days without one. Saying yes starts the count again.
uint32_t blood_rawr_due(uint32_t today, uint32_t gap) {
    const char *home = getenv("HOME"), *config = getenv("XDG_CONFIG_HOME");
    char dir[4000], file[4096];
    if (config && *config) snprintf(dir, sizeof dir, "%s", config);
    else if (home && *home) snprintf(dir, sizeof dir, "%s/.config", home);
    else return 0;
    snprintf(file, sizeof file, "%s/bloodrawr-popup", dir);
    unsigned last = 0;
    FILE *f = fopen(file, "re");
    int had = f && fscanf(f, "%u", &last) == 1;
    if (f) fclose(f);
    if (had && last <= today && today - last < gap) return 0;
    (void)mkdir(dir, 0700);
    f = fopen(file, "we");
    if (!f) return 0;
    fprintf(f, "%u\n", today);
    fclose(f);
    return 1;
}

// Explorer's menu is a Windows thing. Here one program already gets every file at once, so there's nobody to wait for.
uint32_t blood_rawr_menu(uint32_t want) { (void)want; return 2; }
uint32_t blood_rawr_gather(const uint8_t *text, size_t len) { named = 1; blood_rawr_start(text, len); return 1; }

// On Linux the browser does the going online: people get programs there in too many ways to go swapping them.
uint32_t blood_rawr_update(uint32_t want, const uint8_t *version, size_t len) {
    (void)version; (void)len;
    if (want == 1 && !fork()) {
        if (!fork()) { execlp("xdg-open", "xdg-open", "https://github.com/Ennyw/bloodrawr/releases/latest", (char *)NULL); _exit(1); }
        _exit(0);
    }
    return want == 1 ? 6 : 0;
}
uint64_t blood_rawr_newest(uint8_t *out, size_t cap) { (void)out; (void)cap; return 0; }
void blood_rawr_restart(void) {}

// Somewhere of our own to put a file that's only being opened. It goes when the window does.
static char *made[64];
static int made_n;
static void empty(const char *dir, int deep) {
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d || deep > 64) { if (d) closedir(d); return; }
    while ((e = readdir(d))) {
        char *at = NULL;
        struct stat s;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || asprintf(&at, "%s/%s", dir, e->d_name) < 0) continue;
        if (!lstat(at, &s) && S_ISDIR(s.st_mode)) empty(at, deep + 1); else unlink(at);
        free(at);
    }
    closedir(d);
    rmdir(dir);
}
uint64_t blood_rawr_scratch(uint8_t *out, size_t cap) {
    const char *base = getenv("TMPDIR");
    char *dir = NULL;
    if (made_n == 64 || asprintf(&dir, "%s/BloodRawr-open-XXXXXX", base && *base ? base : "/tmp") < 0) return 0;
    size_t n = strlen(dir);
    if (n > cap || !mkdtemp(dir)) { free(dir); return 0; }
    memcpy(out, dir, n);
    made[made_n++] = dir;
    return n;
}
void blood_rawr_tidy(void) { while (made_n) { empty(made[--made_n], 0); free(made[made_n]); } }
uint32_t blood_rawr_open(const uint8_t *path, size_t n) {
    char *p = copy(path, n);
    if (!p) return 0;
    pid_t kid = fork();
    if (!kid) { if (!fork()) { execlp("xdg-open", "xdg-open", p, (char *)NULL); _exit(1); } _exit(0); }
    if (kid > 0) waitpid(kid, NULL, 0);
    free(p);
    return kid > 0;
}
