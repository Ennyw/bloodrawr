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
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static HHOOK hook;
static char *paths;
static size_t used;

static void wake(HWND top) {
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
            // Files the app was started with have been waiting for a window.
            if (used) wake(top);
        }
        if (removed == PM_REMOVE && m->message == WM_DROPFILES) {
            keep((HDROP)m->wParam);
            SetForegroundWindow(top);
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

// ------------------------------------------------------------------ Explorer's right-click menu
// The menu's shape, and waiting for the other files, are M2AF's work:
// https://github.com/Ennyw/bloodrawr/pull/4

static const WCHAR *FILES = L"Software\\Classes\\*\\shell\\BloodRawr", *FOLDERS = L"Software\\Classes\\Directory\\shell\\BloodRawr";
static const WCHAR *ENDINGS[] = {L".zip", L".rar", L".7z", L".tar", L".gz", L".tgz", L".xz", L".txz", L".bz2", L".tbz2", L".zst", L".tzst",
                                 L".iso", L".cab", L".deb", L".lha", L".lzh", L".cpio", L".ar", L".jar", L".001", L".z"};

static int put(const WCHAR *key, const WCHAR *name, const WCHAR *value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value, (DWORD)((wcslen(value) + 1) * sizeof(WCHAR))) == ERROR_SUCCESS;
}

static int put_choice(const WCHAR *menu, const WCHAR *key, const WCHAR *label, const WCHAR *only, const WCHAR *exe, const WCHAR *flag) {
    WCHAR at[256], inner[280], command[MAX_PATH + 64];
    wcscpy(at, menu); wcscat(at, L"\\shell\\"); wcscat(at, key);
    wcscpy(inner, at); wcscat(inner, L"\\command");
    wcscpy(command, L"\""); wcscat(command, exe); wcscat(command, L"\" "); wcscat(command, flag); wcscat(command, L" \"%1\"");
    return put(at, L"MUIVerb", label) && put(at, L"MultiSelectModel", L"Player") && (!only || put(at, L"AppliesTo", only)) && put(inner, NULL, command);
}

static int put_menu(const WCHAR *menu, const WCHAR *exe) {
    WCHAR icon[MAX_PATH + 8];
    wcscpy(icon, L"\""); wcscat(icon, exe); wcscat(icon, L"\",0");
    return put(menu, L"MUIVerb", L"BloodRawr") && put(menu, L"Icon", icon) && put(menu, L"SubCommands", L"")
        && put_choice(menu, L"3zip", L"Add to a ZIP", NULL, exe, L"--zip");
}

static void menu_off(void) {
    RegDeleteTreeW(HKEY_CURRENT_USER, FILES);
    RegDeleteTreeW(HKEY_CURRENT_USER, FOLDERS);
}

static int menu_on(const WCHAR *exe) {
    WCHAR only[1400] = L"";
    for (size_t i = 0; i < sizeof ENDINGS / sizeof *ENDINGS; i++) {
        if (i) wcscat(only, L" OR ");
        wcscat(only, L"System.FileExtension:=\""); wcscat(only, ENDINGS[i]); wcscat(only, L"\"");
    }
    menu_off();
    int ok = put_menu(FILES, exe) && put_menu(FOLDERS, exe)
        && put_choice(FILES, L"1here", L"Unzip here", only, exe, L"--unzip-here")
        && put_choice(FILES, L"2folder", L"Unzip to a new folder", only, exe, L"--unzip");
    if (!ok) menu_off();
    return ok;
}

// Puts BloodRawr in the right-click menu with 1, takes it out with 0, and anything else just asks. Only for this
// person, and only ever because they pressed the button.
uint32_t blood_rawr_menu(uint32_t want) {
    WCHAR exe[MAX_PATH], icon[MAX_PATH + 8], now[MAX_PATH + 8];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH), size = sizeof now;
    if (!n || n >= MAX_PATH) return 2;
    int there = RegGetValueW(HKEY_CURRENT_USER, FILES, L"Icon", RRF_RT_REG_SZ, NULL, now, &size) == ERROR_SUCCESS;
    wcscpy(icon, L"\""); wcscat(icon, exe); wcscat(icon, L"\",0");
    // It's only a download, so it gets moved about. The menu follows it.
    if (want > 1 && (!there || !_wcsicmp(icon, now))) return there;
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
