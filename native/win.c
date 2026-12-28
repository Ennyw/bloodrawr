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
