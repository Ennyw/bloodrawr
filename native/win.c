// The one thing Blood's window can't do yet: files dragged in from Explorer.
// A message hook on this thread turns each window into a drop target, keeps the dropped paths as
// UTF-8 lines, then presses F12 so the app wakes up and collects them with take_drop.
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static HHOOK hook;
static char *paths;
static size_t used;

static ULONGLONG woke;
static void wake(HWND top) {
    woke = GetTickCount64();
    PostMessageW(top, WM_KEYDOWN, VK_F12, 1);
    PostMessageW(top, WM_KEYUP, VK_F12, (LPARAM)0xC0000001);
}

static void keep(HDROP drop) {
    UINT n = DragQueryFileW(drop, 0xFFFFFFFFu, NULL, 0);
    HeapFree(GetProcessHeap(), 0, paths);
    paths = NULL;
    used = 0;
    for (UINT i = 0; i < n; i++) {
        UINT w = DragQueryFileW(drop, i, NULL, 0);
        WCHAR *name = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ((size_t)w + 1) * sizeof(WCHAR));
        if (!name) continue;
        DragQueryFileW(drop, i, name, w + 1);
        int bytes = WideCharToMultiByte(CP_UTF8, 0, name, (int)w, NULL, 0, NULL, NULL);
        size_t want = used + (size_t)(bytes > 0 ? bytes : 0) + 1;
        char *grown = paths ? HeapReAlloc(GetProcessHeap(), 0, paths, want) : HeapAlloc(GetProcessHeap(), 0, want);
        if (grown && bytes > 0) {
            paths = grown;
            WideCharToMultiByte(CP_UTF8, 0, name, (int)w, paths + used, bytes, NULL, NULL);
            used += (size_t)bytes;
            paths[used++] = '\n';
        } else if (grown) {
            paths = grown;
        }
        HeapFree(GetProcessHeap(), 0, name);
    }
    DragFinish(drop);
}

// Smaller than this and the buttons run out of room.
static WNDPROC before;
static LRESULT CALLBACK keep_size(HWND w, UINT m, WPARAM a, LPARAM b) {
    LRESULT r = CallWindowProcW(before, w, m, a, b);
    if (m == WM_GETMINMAXINFO) {
        MINMAXINFO *i = (MINMAXINFO *)b;
        int dpi = (int)GetDpiForWindow(w);
        i->ptMinTrackSize.x = 640 * dpi / 96;
        i->ptMinTrackSize.y = 480 * dpi / 96;
    }
    return r;
}

static LRESULT CALLBACK on_message(int code, WPARAM removed, LPARAM data) {
    MSG *m = (MSG *)data;
    if (code == HC_ACTION && m->hwnd) {
        HWND top = GetAncestor(m->hwnd, GA_ROOT);
        if (top && !GetPropW(top, L"rawr.drop")) {
            SetPropW(top, L"rawr.drop", (HANDLE)1);
            DragAcceptFiles(top, TRUE);
            if (!before) before = (WNDPROC)SetWindowLongPtrW(top, GWLP_WNDPROC, (LONG_PTR)keep_size);
            // Files the app was started with have been waiting for a window. The timer keeps this coming round.
            if (used) SetTimer(top, 0xB100D, 150, NULL);
        }
        // One key press can go missing, as the window may not be ready for it. So it's pressed again until somebody comes.
        if (removed == PM_REMOVE && used && GetTickCount64() - woke > 200) wake(top);
        if (removed == PM_REMOVE && m->message == WM_TIMER && m->wParam == 0xB100D) {
            if (!used) KillTimer(top, 0xB100D);
            m->message = WM_NULL;
        }
        if (removed == PM_REMOVE && m->message == WM_DROPFILES) {
            keep((HDROP)m->wParam);
            SetForegroundWindow(top);
            SetTimer(top, 0xB100D, 150, NULL);
            wake(top);
            m->message = WM_NULL;
        }
    }
    return CallNextHookEx(hook, code, removed, data);
}

// Gets ready for drops. `text` holds the files the app was started with, a line each.
void blood_rawr_start(const uint8_t *text, size_t len) {
    if (len && (paths = HeapAlloc(GetProcessHeap(), 0, len))) {
        memcpy(paths, text, len);
        used = len;
    }
    if (!hook) hook = SetWindowsHookExW(WH_GETMESSAGE, on_message, NULL, GetCurrentThreadId());
}

// Bytes waiting. Copies them, and forgets them, only when they all fit.
uint64_t blood_rawr_take_drop(uint8_t *out, size_t cap) {
    uint64_t n = used;
    if (n && n <= cap) {
        memcpy(out, paths, used);
        used = 0;
    }
    return n;
}

void blood_rawr_alert(const uint8_t *text, size_t len) {
    WCHAR wide[512];
    int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, wide, 511);
    wide[n > 0 ? n : 0] = 0;
    MessageBoxW(NULL, wide, L"BloodRawr", MB_OK | MB_ICONINFORMATION);
}

// Blood has both of these on Windows already.
void blood_rawr_choose(const uint8_t *dir, size_t len) { (void)dir; (void)len; }
void blood_rawr_show(const uint8_t *path, size_t len) { (void)path; (void)len; }

// Which drive letters exist, as bits: A is 1, B is 2, C is 4.
uint32_t blood_rawr_drives(void) { return GetLogicalDrives(); }

// Seconds to add to a UTC time to get the clock on this PC's wall at that moment.
int64_t blood_rawr_zone(int64_t unix_seconds) {
    ULARGE_INTEGER t;
    t.QuadPart = (ULONGLONG)(unix_seconds + 11644473600LL) * 10000000ULL;
    FILETIME utc = {t.LowPart, t.HighPart}, back;
    SYSTEMTIME a, b;
    if (!FileTimeToSystemTime(&utc, &a) || !SystemTimeToTzSpecificLocalTime(NULL, &a, &b) || !SystemTimeToFileTime(&b, &back)) return 0;
    ULARGE_INTEGER l = {.LowPart = back.dwLowDateTime, .HighPart = back.dwHighDateTime};
    return ((int64_t)l.QuadPart - (int64_t)t.QuadPart) / 10000000;
}

// Bytes free on the drive that holds a folder, or its whole size.
uint64_t blood_rawr_disk(const uint8_t *path, size_t n, uint32_t whole) {
    WCHAR wide[1024];
    int got = MultiByteToWideChar(CP_UTF8, 0, (const char *)path, (int)n, wide, 1022);
    if (got <= 0) return 0;
    wide[got] = 0;
    ULARGE_INTEGER free_now, total;
    if (!GetDiskFreeSpaceExW(wide, &free_now, &total, NULL)) return 0;
    return whole ? total.QuadPart : free_now.QuadPart;
}

// The Downloads folder, wherever this person keeps it.
uint64_t blood_rawr_downloads(uint8_t *out, size_t cap) {
    PWSTR wide = NULL;
    int n = 0;
    static const GUID downloads = {0x374DE290, 0x123F, 0x4565, {0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B}};
    if (SUCCEEDED(SHGetKnownFolderPath(&downloads, 0, NULL, &wide))) n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, (char *)out, (int)cap, NULL, NULL);
    CoTaskMemFree(wide);
    return n > 0 ? (uint64_t)n - 1 : 0;
}

// Remembers whether the lights are on: 1 on, 0 off, anything else just asks.
uint32_t blood_rawr_light(uint32_t want) {
    DWORD on = want, n = sizeof on;
    if (want < 2) RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\BloodRawr", L"Light", REG_DWORD, &on, n);
    else if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\BloodRawr", L"Light", RRF_RT_REG_DWORD, NULL, &on, &n)) on = 0;
    return on;
}

// Whether the popup's due: the first time ever, then after `gap` days without one. Saying yes starts the count again.
uint32_t blood_rawr_due(uint32_t today, uint32_t gap) {
    DWORD last = 0, n = sizeof last;
    int had = !RegGetValueW(HKEY_CURRENT_USER, L"Software\\BloodRawr", L"Popup", RRF_RT_REG_DWORD, NULL, &last, &n);
    if (had && last <= today && today - last < gap) return 0;
    last = today;
    return !RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\BloodRawr", L"Popup", REG_DWORD, &last, sizeof last);
}

// ------------------------------------------------------------------ Explorer's right-click menu
// Having one, and waiting for the other files, are M2AF's work:
// https://github.com/Ennyw/bloodrawr/pull/4

static const WCHAR *ENDINGS[] = {L".rawr", L".zip", L".rar", L".7z", L".tar", L".gz", L".tgz", L".xz", L".txz", L".bz2", L".tbz2", L".zst", L".tzst",
                                 L".iso", L".cab", L".deb", L".lha", L".lzh", L".cpio", L".ar", L".jar", L".001", L".z"};

static int put(const WCHAR *key, const WCHAR *name, const WCHAR *value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value, (DWORD)((wcslen(value) + 1) * sizeof(WCHAR))) == ERROR_SUCCESS;
}

// The choices sit straight in the menu, the way WinRAR's do, rather than one step further in. Explorer keeps them in
// the order of their keys.
static const struct { const WCHAR *key, *label, *flag; int archives; } CHOICES[] = {
    {L"BloodRawr.1open", L"Open with BloodRawr", L"", 1},
    {L"BloodRawr.2here", L"Extract here", L"--unzip-here ", 1},
    {L"BloodRawr.3folder", L"Extract to a new folder", L"--unzip ", 1},
    {L"BloodRawr.3rawr", L"Add to a .rawr", L"--rawr ", 0},
    {L"BloodRawr.4zip", L"Add to a ZIP", L"--zip ", 0},
    {L"BloodRawr.5seal", L"Add with a password", L"--zip-locked ", 0},
};
static const WCHAR *PLACES[] = {L"Software\\Classes\\*\\shell\\", L"Software\\Classes\\Directory\\shell\\"};

static int put_choice(int place, int n, const WCHAR *only, const WCHAR *exe) {
    WCHAR at[128], inner[150], command[MAX_PATH + 64], icon[MAX_PATH + 8];
    wcscpy(at, PLACES[place]); wcscat(at, CHOICES[n].key);
    wcscpy(inner, at); wcscat(inner, L"\\command");
    wcscpy(command, L"\""); wcscat(command, exe); wcscat(command, L"\" "); wcscat(command, CHOICES[n].flag); wcscat(command, L"\"%1\"");
    wcscpy(icon, L"\""); wcscat(icon, exe); wcscat(icon, L"\",0");
    return put(at, L"MUIVerb", CHOICES[n].label) && put(at, L"Icon", icon) && put(at, L"MultiSelectModel", n ? L"Player" : L"Single")
        && (!CHOICES[n].archives || put(at, L"AppliesTo", only)) && put(inner, NULL, command);
}

// Lets Windows offer BloodRawr for archives, under `Open with` and in Default apps. Which one opens them stays the person's choice.
static const WCHAR *KIND = L"Software\\Classes\\BloodRawr.Archive", *ABOUT = L"Software\\BloodRawr\\Capabilities";
static const WCHAR *OURS = L"Software\\Classes\\.rawr";
static int put_kinds(const WCHAR *exe) {
    WCHAR command[MAX_PATH + 16], icon[MAX_PATH + 8], key[80];
    wcscpy(command, L"\""); wcscat(command, exe); wcscat(command, L"\" \"%1\"");
    wcscpy(icon, L"\""); wcscat(icon, exe); wcscat(icon, L"\",0");
    int ok = put(KIND, NULL, L"Archive") && put(L"Software\\Classes\\BloodRawr.Archive\\DefaultIcon", NULL, icon)
        && put(L"Software\\Classes\\BloodRawr.Archive\\shell\\open\\command", NULL, command)
        && put(ABOUT, L"ApplicationName", L"BloodRawr") && put(ABOUT, L"ApplicationDescription", L"Opens archives, and makes ZIP and .rawr files")
        && put(L"Software\\RegisteredApplications", L"BloodRawr", ABOUT);
    for (size_t i = 0; ok && i < sizeof ENDINGS / sizeof *ENDINGS; i++) {
        wcscpy(key, L"Software\\Classes\\"); wcscat(key, ENDINGS[i]); wcscat(key, L"\\OpenWithProgids");
        ok = put(key, L"BloodRawr.Archive", L"") && put(L"Software\\BloodRawr\\Capabilities\\FileAssociations", ENDINGS[i], L"BloodRawr.Archive");
    }
    // Nothing else makes these, so they open here unless somebody says otherwise.
    ok = ok && put(OURS, NULL, L"BloodRawr.Archive");
    return ok;
}

static void menu_off(void) {
    WCHAR key[80];
    for (size_t i = 0; i < sizeof ENDINGS / sizeof *ENDINGS; i++) {
        wcscpy(key, L"Software\\Classes\\"); wcscat(key, ENDINGS[i]); wcscat(key, L"\\OpenWithProgids");
        RegDeleteKeyValueW(HKEY_CURRENT_USER, key, L"BloodRawr.Archive");
    }
    WCHAR whose[64];
    DWORD n = sizeof whose;
    if (!RegGetValueW(HKEY_CURRENT_USER, OURS, NULL, RRF_RT_REG_SZ, NULL, whose, &n) && !wcscmp(whose, L"BloodRawr.Archive")) RegDeleteTreeW(HKEY_CURRENT_USER, OURS);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"BloodRawr");
    RegDeleteTreeW(HKEY_CURRENT_USER, ABOUT);
    RegDeleteTreeW(HKEY_CURRENT_USER, KIND);
    for (int p = 0; p < 2; p++) for (int n = -1; n < 6; n++) {
        // The first test builds had one entry that opened into the rest.
        WCHAR at[128];
        wcscpy(at, PLACES[p]); wcscat(at, n < 0 ? L"BloodRawr" : CHOICES[n].key);
        RegDeleteTreeW(HKEY_CURRENT_USER, at);
    }
}

static int menu_on(const WCHAR *exe) {
    WCHAR only[1400] = L"";
    for (size_t i = 0; i < sizeof ENDINGS / sizeof *ENDINGS; i++) {
        if (i) wcscat(only, L" OR ");
        wcscat(only, L"System.FileExtension:=\""); wcscat(only, ENDINGS[i]); wcscat(only, L"\"");
    }
    menu_off();
    int ok = put_choice(1, 3, NULL, exe) && put_choice(1, 4, NULL, exe) && put_choice(1, 5, NULL, exe) && put_kinds(exe);
    for (int n = 0; n < 6; n++) ok = ok && put_choice(0, n, only, exe);
    if (!ok) menu_off();
    return ok;
}

// Puts BloodRawr in the right-click menu and `Open with` with 1, takes it out with 0, and anything else just asks. Only for this
// person, and only ever because they pressed the button.
uint32_t blood_rawr_menu(uint32_t want) {
    WCHAR exe[MAX_PATH], icon[MAX_PATH + 8], now[MAX_PATH + 8];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH), size = sizeof now;
    if (!n || n >= MAX_PATH) return 2;
    int there = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Classes\\*\\shell\\BloodRawr.4zip", L"Icon", RRF_RT_REG_SZ, NULL, now, &size) == ERROR_SUCCESS;
    HKEY first;
    if (!there && !RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\*\\shell\\BloodRawr", 0, KEY_READ, &first)) { RegCloseKey(first); there = 1; now[0] = 0; }
    wcscpy(icon, L"\""); wcscat(icon, exe); wcscat(icon, L"\",0");
    // It's only a download, so it gets moved about. The menu follows it.
    // So does one that has since grown a choice.
    HKEY newest;
    int whole = there && !RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\*\\shell\\BloodRawr.3rawr", 0, KEY_READ, &newest);
    if (whole) RegCloseKey(newest);
    if (want > 1 && (!there || (whole && !_wcsicmp(icon, now)))) return there;
    if (want) there = menu_on(exe); else { menu_off(); there = 0; }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return there;
}

static char *heap;
static size_t heaped;
static ULONGLONG last;

static int add(const char *text, size_t len) {
    char *grown = heap ? HeapReAlloc(GetProcessHeap(), 0, heap, heaped + len) : HeapAlloc(GetProcessHeap(), 0, len);
    if (!grown) return 0;
    memcpy(grown + heaped, text, len);
    heap = grown;
    heaped += len;
    last = GetTickCount64();
    return 1;
}

static LRESULT CALLBACK collector(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_COPYDATA) {
        COPYDATASTRUCT *d = (COPYDATASTRUCT *)b;
        return d->cbData && d->cbData < 65536 && add(d->lpData, d->cbData);
    }
    return DefWindowProcW(w, m, a, b);
}

// Explorer starts a BloodRawr for every file picked. The first one waits a moment for the rest, and they hand theirs over.
// `text` is the job, such as `?zip`, then a path, a line each. 0 when somebody else has it, 1 when it's ready to collect with take_drop.
uint32_t blood_rawr_gather(const uint8_t *text, size_t len) {
    WCHAR name[64] = L"BloodRawr.";
    size_t at = 10, head = 0;
    while (head < len && text[head] != '\n') { if (at < 62) name[at++] = text[head] == '?' ? L'-' : text[head]; head++; }
    name[at] = 0;
    if (head < len) head++;
    HANDLE one = CreateMutexW(NULL, FALSE, name);
    for (int tries = 0; one; tries++) {
        DWORD got = WaitForSingleObject(one, tries ? 20 : 0);
        if (got == WAIT_OBJECT_0 || got == WAIT_ABANDONED) break;
        HWND other = FindWindowExW(HWND_MESSAGE, NULL, name, NULL);
        COPYDATASTRUCT d = {0, (DWORD)(len - head), (void *)(text + head)};
        DWORD_PTR took = 0;
        if (other && SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&d, SMTO_ABORTIFHUNG, 2000, &took) && took) { CloseHandle(one); return 0; }
        if (tries > 200) { CloseHandle(one); one = NULL; }
    }
    add((const char *)text, len);
    if (one) {
        WNDCLASSW c = {.lpfnWndProc = collector, .hInstance = GetModuleHandleW(NULL), .lpszClassName = name};
        RegisterClassW(&c);
        HWND w = CreateWindowExW(0, name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, c.hInstance, NULL);
        while (w && GetTickCount64() - last < 400) {
            MSG m;
            MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
            while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        }
        if (w) DestroyWindow(w);
        ReleaseMutex(one);
        CloseHandle(one);
    }
    paths = heap;
    used = heaped;
    return 1;
}

// ------------------------------------------------------------------ new versions
// Nothing here goes online until the person presses the update arrow. From then on it also looks once a day. It only
// ever asks GitHub which version is newest, and fetches that.
#include <winhttp.h>
#ifndef RAWR_REPO
#define RAWR_REPO L"/Ennyw/bloodrawr"
#define RAWR_FILE L"BloodRawr.exe"
#endif
enum { NOTHING = 0, LOOKING = 1, NEWEST = 2, NEWER = 3, SWAPPED = 4, TROUBLE = 5 };
static volatile LONG fresh_state;
static WCHAR fresh_tag[24], my_version[24];
static HANDLE fresh_thread;

static int newer(const WCHAR *a, const WCHAR *b) {
    for (int i = 0; i < 3; i++) {
        unsigned x = 0, y = 0;
        while (*a >= '0' && *a <= '9') x = x * 10 + (*a++ - '0');
        while (*b >= '0' && *b <= '9') y = y * 10 + (*b++ - '0');
        if (x != y) return x > y;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

typedef struct { HINTERNET web, site, ask; } visit;
static void leave(visit *v) { if (v->ask) WinHttpCloseHandle(v->ask); if (v->site) WinHttpCloseHandle(v->site); if (v->web) WinHttpCloseHandle(v->web); }
// Asks github.com for a page, and gives back the answer's number, or 0.
static DWORD call(visit *v, const WCHAR *page, DWORD redirects) {
    DWORD code = 0, n = sizeof code;
    memset(v, 0, sizeof *v);
    v->web = WinHttpOpen(L"BloodRawr", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (v->web) WinHttpSetTimeouts(v->web, 10000, 10000, 15000, 30000);
    if (v->web) v->site = WinHttpConnect(v->web, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (v->site) v->ask = WinHttpOpenRequest(v->site, L"GET", page, NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
    if (!v->ask || !WinHttpSetOption(v->ask, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects)) return 0;
    if (!WinHttpSendRequest(v->ask, NULL, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(v->ask, NULL)) return 0;
    if (!WinHttpQueryHeaders(v->ask, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &n, NULL)) return 0;
    return code;
}

static DWORD WINAPI look_for_newer(void *unused) {
    (void)unused;
    visit v;
    WCHAR to[512];
    DWORD n = sizeof to;
    LONG end = TROUBLE;
    // "Latest" sends you on to the page of the newest version, which has its number in the address.
    DWORD code = call(&v, RAWR_REPO L"/releases/latest", WINHTTP_OPTION_REDIRECT_POLICY_NEVER);
    if (code >= 300 && code < 400 && WinHttpQueryHeaders(v.ask, WINHTTP_QUERY_LOCATION, NULL, to, &n, NULL)) {
        WCHAR *tag = wcsstr(to, L"/releases/tag/");
        end = NEWEST;
        if (tag) {
            tag += 14;
            size_t i = tag[0] == 'v';
            while (i < 23 && ((tag[i] >= '0' && tag[i] <= '9') || tag[i] == '.')) i++;
            if (i > 1 && !tag[i]) { wcscpy(fresh_tag, tag); if (newer(tag + (tag[0] == 'v'), my_version)) end = NEWER; }
        }
    }
    leave(&v);
    InterlockedExchange(&fresh_state, end);
    return 0;
}

static int me(WCHAR *exe, WCHAR *next, WCHAR *old) {
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!n || n + 5 >= MAX_PATH) return 0;
    wcscpy(next, exe); wcscat(next, L".new");
    wcscpy(old, exe); wcscat(old, L".old");
    return 1;
}

// Downloads the new one beside this one, and only when all of it has arrived swaps the two. Windows lets a running
// program be renamed, though not replaced.
static DWORD WINAPI swap_for_newer(void *unused) {
    (void)unused;
    visit v = {0};
    WCHAR page[200], exe[MAX_PATH], next[MAX_PATH], old[MAX_PATH];
    static char room[65536];
    DWORD size = 0, n = sizeof size, got = 0, all = 0, put_in = 0;
    int ok = 0;
    wcscpy(page, RAWR_REPO L"/releases/download/"); wcscat(page, fresh_tag); wcscat(page, L"/" RAWR_FILE);
    if (me(exe, next, old) && call(&v, page, WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP) == 200
        && WinHttpQueryHeaders(v.ask, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, NULL, &size, &n, NULL)
        && size > 200000 && size < 100000000) {
        HANDLE f = CreateFileW(next, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            ok = 1;
            while (ok && all < size && WinHttpReadData(v.ask, room, sizeof room, &got) && got) {
                if (!all && (got < 2 || room[0] != 'M' || room[1] != 'Z')) ok = 0;
                ok = ok && WriteFile(f, room, got, &put_in, NULL) && put_in == got;
                all += got;
            }
            ok = ok && all == size && FlushFileBuffers(f);
            CloseHandle(f);
            DeleteFileW(old);
            ok = ok && MoveFileExW(exe, old, MOVEFILE_REPLACE_EXISTING);
            if (ok && !MoveFileExW(next, exe, 0)) { MoveFileExW(old, exe, 0); ok = 0; }
            if (!ok) DeleteFileW(next);
        }
    }
    leave(&v);
    InterlockedExchange(&fresh_state, ok ? SWAPPED : TROUBLE);
    return 0;
}

static uint32_t today(void) { FILETIME t; GetSystemTimeAsFileTime(&t); return (uint32_t)((((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime) / 864000000000ULL); }

// 0 asks how it's going, 1 looks, 2 fetches, and 3 looks if it may and hasn't today.
uint32_t blood_rawr_update(uint32_t want, const uint8_t *version, size_t len) {
    const WCHAR *ours = L"Software\\BloodRawr";
    DWORD day = today(), then = 0, n = sizeof then;
    if (fresh_state == LOOKING || !want) return (uint32_t)fresh_state;
    if (want == 3) {
        WCHAR exe[MAX_PATH], next[MAX_PATH], old[MAX_PATH];
        if (me(exe, next, old)) DeleteFileW(old);
        if (RegGetValueW(HKEY_CURRENT_USER, ours, L"Looked", RRF_RT_REG_DWORD, NULL, &then, &n) || then == day) return 0;
    }
    if (want == 2 && fresh_state != NEWER) return (uint32_t)fresh_state;
    if (want != 2) {
        size_t i = 0;
        for (; i < len && i < 23; i++) my_version[i] = version[i];
        my_version[i] = 0;
        RegSetKeyValueW(HKEY_CURRENT_USER, ours, L"Looked", REG_DWORD, &day, sizeof day);
    }
    InterlockedExchange(&fresh_state, LOOKING);
    if (fresh_thread) CloseHandle(fresh_thread);
    fresh_thread = CreateThread(NULL, 0, want == 2 ? swap_for_newer : look_for_newer, NULL, 0, NULL);
    if (!fresh_thread) InterlockedExchange(&fresh_state, TROUBLE);
    return (uint32_t)fresh_state;
}

// The newest version's number.
uint64_t blood_rawr_newest(uint8_t *out, size_t cap) {
    size_t n = 0;
    for (const WCHAR *p = fresh_tag + (fresh_tag[0] == 'v'); *p && n < cap; p++) out[n++] = (uint8_t)*p;
    return n;
}

// Starts the program again, which by now is the new one.
void blood_rawr_restart(void) {
    WCHAR exe[MAX_PATH], next[MAX_PATH], old[MAX_PATH], line[MAX_PATH + 3];
    STARTUPINFOW how = {.cb = sizeof how};
    PROCESS_INFORMATION it;
    if (!me(exe, next, old)) return;
    wcscpy(line, L"\""); wcscat(line, exe); wcscat(line, L"\"");
    if (CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, NULL, &how, &it)) { CloseHandle(it.hThread); CloseHandle(it.hProcess); }
}

// ------------------------------------------------------------------ opening a file without extracting it

// Somewhere of our own under the temporary folder. What's in it goes when the window does, and anything still open
// then goes the next day.
static WCHAR made[64][MAX_PATH];
static int made_n;
static void empty(const WCHAR *dir, int deep) {
    WCHAR at[MAX_PATH * 2];
    WIN32_FIND_DATAW f;
    if (wcslen(dir) + 4 >= MAX_PATH || deep > 64) return;
    wcscpy(at, dir); wcscat(at, L"\\*");
    HANDLE h = FindFirstFileW(at, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..") || wcslen(dir) + wcslen(f.cFileName) + 2 >= MAX_PATH) continue;
        wcscpy(at, dir); wcscat(at, L"\\"); wcscat(at, f.cFileName);
        // Never through a link: only what's really in here.
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY && !(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) empty(at, deep + 1);
        else if (!(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) DeleteFileW(at);
    } while (FindNextFileW(h, &f));
    FindClose(h);
    RemoveDirectoryW(dir);
}
uint64_t blood_rawr_scratch(uint8_t *out, size_t cap) {
    WCHAR base[MAX_PATH], dir[MAX_PATH], num[12];
    DWORD n = GetTempPathW(MAX_PATH - 64, base);
    if (!n || n > MAX_PATH - 64 || made_n == 64) return 0;
    for (int i = 0; i < 50; i++) {
        uint32_t v = (uint32_t)GetTickCount64() * 2654435761u + GetCurrentProcessId() * 40503u + (uint32_t)i * 7919u + (uint32_t)made_n;
        for (int k = 0; k < 8; k++) num[k] = L"0123456789abcdef"[v >> (k * 4) & 15];
        num[8] = 0;
        wcscpy(dir, base); wcscat(dir, L"BloodRawr-open-"); wcscat(dir, num);
        if (!CreateDirectoryW(dir, NULL)) continue;
        wcscpy(made[made_n++], dir);
        int got = WideCharToMultiByte(CP_UTF8, 0, dir, -1, (char *)out, (int)cap, NULL, NULL);
        return got > 0 ? (uint64_t)got - 1 : 0;
    }
    return 0;
}
void blood_rawr_tidy(void) {
    WCHAR base[MAX_PATH], look[MAX_PATH];
    WIN32_FIND_DATAW f;
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    uint64_t now = (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime;
    while (made_n) empty(made[--made_n], 0);
    DWORD n = GetTempPathW(MAX_PATH - 64, base);
    if (!n || n > MAX_PATH - 64) return;
    wcscpy(look, base); wcscat(look, L"BloodRawr-open-*");
    HANDLE h = FindFirstFileW(look, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        uint64_t then = (uint64_t)f.ftCreationTime.dwHighDateTime << 32 | f.ftCreationTime.dwLowDateTime;
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT || now < then + 864000000000ULL || wcslen(f.cFileName) != 23) continue;
        wcscpy(look, base); wcscat(look, f.cFileName);
        empty(look, 0);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}
// Opens a file in whatever program it opens in.
uint32_t blood_rawr_open(const uint8_t *path, size_t n) {
    WCHAR wide[MAX_PATH * 2];
    int got = MultiByteToWideChar(CP_UTF8, 0, (const char *)path, (int)n, wide, MAX_PATH * 2 - 1);
    if (got <= 0) return 0;
    wide[got] = 0;
    WCHAR *dot = NULL;
    for (WCHAR *p = wide; *p; p++) { if (*p == L'/') *p = L'\\'; if (*p == L'\\') dot = NULL; else if (*p == L'.') dot = p; }
    // Windows keeps a list of what can do harm when opened. Ours isn't as long.
    if (dot && AssocIsDangerous(dot)) return 0;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if ((INT_PTR)ShellExecuteW(NULL, NULL, wide, NULL, NULL, SW_SHOWNORMAL) == SE_ERR_NOASSOC) {
        // Nothing opens it yet, so Windows asks what should.
        OPENASINFO ask = {wide, NULL, OAIF_EXEC};
        SHOpenWithDialog(NULL, &ask);
    }
    return 1;
}
