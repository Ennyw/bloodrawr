// Native Windows integration for BloodRawr:
// - Single-instance mutex + WM_COPYDATA IPC (coalesces multi-file Explorer selections)
// - HKCU Explorer cascading context menu ("BloodRawr > Unzip here / Unzip to folder / Add to archive")
// - System tray icon & menu; closing the window hides to tray instead of quitting
// - Background archive job queue with compact dark-crimson native progress popup (>350ms jobs)
// - Drag-and-drop, native file pickers, reveal-in-Explorer, local timezone, and registry settings
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef NIIF_NOSOUND
#define NIIF_NOSOUND 0x00000010
#endif

// From native/unpack.c
extern uint32_t blood_rawr_work(uint32_t kind, const uint8_t *path, size_t path_n,
                                const uint8_t *into, size_t into_n,
                                const uint8_t *names, size_t names_n);
extern uint32_t blood_rawr_state(uint32_t wait_ms);
extern uint32_t blood_rawr_permille(void);
extern uint32_t blood_rawr_skipped(void);
extern uint64_t blood_rawr_why(uint8_t *out, size_t cap);
extern void blood_rawr_stop(void);
extern uint32_t blood_rawr_look(const uint8_t *path, size_t path_n);

// ------------------------------------------------------------------ constants

static const WCHAR *MUTEX_NAME = L"Local\\BloodRawrSingleInstance_v2";
static const WCHAR *IPC_CLASS = L"BloodRawrIpcWindow";
static const WCHAR *PROG_CLASS = L"BloodRawrProgressWindow";
static const WCHAR *REG_APP = L"Software\\BloodRawr";
static const WCHAR *REG_RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

static const WCHAR *ARCHIVE_APPLIES_TO =
    L"System.FileExtension:=\".zip\" OR System.FileExtension:=\".rar\" OR "
    L"System.FileExtension:=\".7z\" OR System.FileExtension:=\".tar\" OR "
    L"System.FileExtension:=\".gz\" OR System.FileExtension:=\".tgz\" OR "
    L"System.FileExtension:=\".xz\" OR System.FileExtension:=\".txz\" OR "
    L"System.FileExtension:=\".bz2\" OR System.FileExtension:=\".tbz2\" OR "
    L"System.FileExtension:=\".zst\" OR System.FileExtension:=\".tzst\" OR "
    L"System.FileExtension:=\".iso\" OR System.FileExtension:=\".cab\" OR "
    L"System.FileExtension:=\".deb\" OR System.FileExtension:=\".lha\" OR "
    L"System.FileExtension:=\".lzh\" OR System.FileExtension:=\".cpio\" OR "
    L"System.FileExtension:=\".ar\" OR System.FileExtension:=\".jar\" OR "
    L"System.FileExtension:=\".001\" OR System.FileExtension:=\".z\"";

enum {
    IPC_SHOW_UI = 1,
    IPC_OPEN_PATH = 2,
    IPC_EXTRACT_HERE = 3,
    IPC_EXTRACT_FOLDER = 4,
    IPC_PACK = 5,
    IPC_QUIT = 6
};

enum {
    TRAY_OPEN = 1001,
    TRAY_UNZIP_PICK = 1002,
    TRAY_PACK_PICK = 1003,
    TRAY_TOGGLE_MENU = 1004,
    TRAY_TOGGLE_STARTUP = 1005,
    TRAY_QUIT = 1006
};

#define WM_RAWR_TRAY      (WM_APP + 10)
#define WM_RAWR_SHOW_UI   (WM_APP + 11)
#define WM_RAWR_QUIT_UI   (WM_APP + 12)
#define WM_RAWR_ENQUEUE   (WM_APP + 13)

#define TIMER_BG_POLL       1
#define TIMER_PACK_COALESCE 2

// ------------------------------------------------------------------ globals

static HHOOK hook;
static WNDPROC before;
static volatile HWND g_ui_hwnd;
static volatile HWND g_ipc_hwnd;
static HWND g_prog_hwnd;
static HANDLE g_mutex;
static HANDLE g_ipc_ready;
static HANDLE g_ui_wake;
static HANDLE g_tray_thread;
static volatile LONG g_quitting;
static volatile LONG g_want_ui;
static UINT g_taskbar_msg;
static NOTIFYICONDATAW g_nid;
static int g_tray_added;

static CRITICAL_SECTION g_drop_cs;
static int g_cs_init;
static char *paths;
static size_t used;

static void ensure_cs(void) {
    if (!g_cs_init) {
        InitializeCriticalSection(&g_drop_cs);
        g_cs_init = 1;
    }
}

// ------------------------------------------------------------------ UTF-8 / path helpers

static char *wide_to_utf8(const WCHAR *w) {
    if (!w) return NULL;
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *u = (char *)malloc((size_t)n);
    if (u) WideCharToMultiByte(CP_UTF8, 0, w, -1, u, n, NULL, NULL);
    return u;
}

static WCHAR *utf8_to_wide(const char *u, size_t len) {
    if (!u) return NULL;
    int in_len = (len == (size_t)-1) ? -1 : (int)len;
    int n = MultiByteToWideChar(CP_UTF8, 0, u, in_len, NULL, 0);
    if (n <= 0) return NULL;
    int alloc = (in_len < 0) ? n : n + 1;
    WCHAR *w = (WCHAR *)malloc((size_t)alloc * sizeof(WCHAR));
    if (w) {
        MultiByteToWideChar(CP_UTF8, 0, u, in_len, w, n);
        if (in_len >= 0) w[n] = 0;
    }
    return w;
}

static void get_exe_path(WCHAR *out, DWORD cap) {
    DWORD n = GetModuleFileNameW(NULL, out, cap);
    if (n >= cap) out[cap - 1] = 0;
}

static const char *leaf_of(const char *p) {
    const char *at = p;
    for (const char *s = p; *s; s++) {
        if (*s == '/' || *s == '\\') at = s + 1;
    }
    return at;
}

static char *folder_of_c(const char *path) {
    const char *leaf = leaf_of(path);
    size_t total = strlen(path);
    size_t l = strlen(leaf);
    if (l >= total) return _strdup(".");
    size_t cut = total - l - 1;
    if (cut == 0 || path[cut - 1] == ':') {
        char *out = (char *)malloc(cut + 2);
        if (out) { memcpy(out, path, cut + 1); out[cut + 1] = 0; }
        return out;
    }
    char *out = (char *)malloc(cut + 1);
    if (out) { memcpy(out, path, cut); out[cut] = 0; }
    return out;
}

static char *join_win(const char *dir, const char *name) {
    size_t a = strlen(dir), b = strlen(name);
    int need = (a > 0 && dir[a - 1] != '\\' && dir[a - 1] != '/');
    char *out = (char *)malloc(a + (size_t)need + b + 1);
    if (!out) return NULL;
    memcpy(out, dir, a);
    if (need) out[a++] = '\\';
    memcpy(out + a, name, b + 1);
    for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
    return out;
}

static int ends_with_ci(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    if (a <= b) return 0;
    const char *p = s + (a - b);
    for (size_t i = 0; i < b; i++) {
        char ca = p[i], cb = suf[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0;
    }
    return 1;
}

static const char *ARCHIVE_EXTS[] = {
    ".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tar.z", ".7z.001", ".zip.001",
    ".tgz", ".txz", ".tbz2", ".tzst", ".zip", ".rar", ".7z", ".tar", ".jar",
    ".iso", ".cab", ".deb", ".lha", ".lzh", ".cpio", ".ar", NULL
};

static const char *archive_ending_c(const char *name) {
    for (int i = 0; ARCHIVE_EXTS[i]; i++) {
        if (ends_with_ci(name, ARCHIVE_EXTS[i])) return ARCHIVE_EXTS[i];
    }
    return "";
}

static char *archive_stem_c(const char *name) {
    const char *end = archive_ending_c(name);
    size_t len = strlen(name) - strlen(end);
    // Strip .partN for split RARs
    size_t p = len;
    while (p > 0 && name[p - 1] >= '0' && name[p - 1] <= '9') p--;
    if (p < len && p > 5) {
        char tag[6];
        for (int i = 0; i < 5; i++) {
            char c = name[p - 5 + i];
            tag[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        }
        tag[5] = 0;
        if (!strcmp(tag, ".part")) len = p - 5;
    }
    if (len == 0) return _strdup("Unpacked");
    char *out = (char *)malloc(len + 1);
    if (out) { memcpy(out, name, len); out[len] = 0; }
    return out;
}

static char *free_path_c(const char *folder, const char *stem, const char *ext) {
    size_t base_n = strlen(stem) + strlen(ext) + 32;
    char *cand = (char *)malloc(base_n);
    if (!cand) return NULL;
    snprintf(cand, base_n, "%s%s", stem, ext);
    char *full = join_win(folder, cand);
    if (full && blood_rawr_look((const uint8_t *)full, strlen(full)) == 0) {
        free(cand);
        return full;
    }
    for (int n = 2; n < 10000; n++) {
        free(full);
        snprintf(cand, base_n, "%s (%d)%s", stem, n, ext);
        full = join_win(folder, cand);
        if (full && blood_rawr_look((const uint8_t *)full, strlen(full)) == 0) {
            free(cand);
            return full;
        }
    }
    free(cand);
    return full;
}

static void notify_explorer_dir(const char *utf8_dir) {
    if (!utf8_dir || !*utf8_dir) return;
    WCHAR *w = utf8_to_wide(utf8_dir, (size_t)-1);
    if (w) {
        SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, w, NULL);
        free(w);
    }
}

// ------------------------------------------------------------------ drop/open staging for UI

static void wake_ui_drop(HWND top) {
    if (!top) return;
    PostMessageW(top, WM_KEYDOWN, VK_F12, 1);
    PostMessageW(top, WM_KEYUP, VK_F12, (LPARAM)0xC0000001);
}

static void stage_drop_bytes(const char *data, size_t len, int show_ui) {
    ensure_cs();
    EnterCriticalSection(&g_drop_cs);
    HeapFree(GetProcessHeap(), 0, paths);
    paths = NULL;
    used = 0;
    if (data && len > 0) {
        paths = (char *)HeapAlloc(GetProcessHeap(), 0, len);
        if (paths) {
            memcpy(paths, data, len);
            used = len;
        }
    }
    LeaveCriticalSection(&g_drop_cs);

    if (show_ui) {
        InterlockedExchange(&g_want_ui, 1);
        if (g_ui_wake) SetEvent(g_ui_wake);
    }
    HWND top = g_ui_hwnd;
    if (top && IsWindow(top)) {
        if (show_ui) PostMessageW(top, WM_RAWR_SHOW_UI, 0, 0);
        if (len > 0) wake_ui_drop(top);
    }
}

static void request_show_ui(void) {
    InterlockedExchange(&g_want_ui, 1);
    if (g_ui_wake) SetEvent(g_ui_wake);
    HWND top = g_ui_hwnd;
    if (top && IsWindow(top)) {
        PostMessageW(top, WM_RAWR_SHOW_UI, 0, 0);
    }
}

static void request_quit_all(void) {
    InterlockedExchange(&g_quitting, 1);
    blood_rawr_stop();
    if (g_ui_wake) SetEvent(g_ui_wake);
    HWND top = g_ui_hwnd;
    if (top && IsWindow(top)) {
        PostMessageW(top, WM_RAWR_QUIT_UI, 0, 0);
    }
    HWND ipc = g_ipc_hwnd;
    if (ipc && IsWindow(ipc)) {
        PostMessageW(ipc, WM_CLOSE, 0, 0);
    }
}

// ------------------------------------------------------------------ Registry: Explorer menu & Startup

static int set_reg_sz(HKEY root, const WCHAR *subkey, const WCHAR *name, const WCHAR *val) {
    HKEY k = NULL;
    if (RegCreateKeyExW(root, subkey, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS) return 0;
    DWORD cb = (DWORD)((wcslen(val) + 1) * sizeof(WCHAR));
    LSTATUS st = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)val, cb);
    RegCloseKey(k);
    return st == ERROR_SUCCESS;
}

static int install_verb(const WCHAR *parent_root, const WCHAR *verb_key, const WCHAR *label,
                        const WCHAR *icon_val, const WCHAR *applies_to, const WCHAR *cmd) {
    WCHAR key[512], cmd_key[540];
    swprintf(key, 512, L"%s\\shell\\%s", parent_root, verb_key);
    swprintf(cmd_key, 540, L"%s\\command", key);
    int ok = set_reg_sz(HKEY_CURRENT_USER, key, L"MUIVerb", label);
    ok &= set_reg_sz(HKEY_CURRENT_USER, key, L"Icon", icon_val);
    ok &= set_reg_sz(HKEY_CURRENT_USER, key, L"MultiSelectModel", L"Player");
    if (applies_to && *applies_to) {
        ok &= set_reg_sz(HKEY_CURRENT_USER, key, L"AppliesTo", applies_to);
    }
    ok &= set_reg_sz(HKEY_CURRENT_USER, cmd_key, NULL, cmd);
    return ok;
}

static int install_shell_menu(void) {
    WCHAR exe[MAX_PATH];
    get_exe_path(exe, MAX_PATH);
    WCHAR icon_val[MAX_PATH + 8];
    swprintf(icon_val, MAX_PATH + 8, L"\"%s\",0", exe);

    WCHAR cmd_here[MAX_PATH + 64];
    WCHAR cmd_folder[MAX_PATH + 64];
    WCHAR cmd_pack[MAX_PATH + 64];
    swprintf(cmd_here, MAX_PATH + 64, L"\"%s\" --extract-here \"%%1\"", exe);
    swprintf(cmd_folder, MAX_PATH + 64, L"\"%s\" --extract-folder \"%%1\"", exe);
    swprintf(cmd_pack, MAX_PATH + 64, L"\"%s\" --pack \"%%1\"", exe);

    const WCHAR *files_root = L"Software\\Classes\\*\\shell\\BloodRawr";
    const WCHAR *dir_root = L"Software\\Classes\\Directory\\shell\\BloodRawr";

    // Clean stale subkeys before writing fresh ones.
    RegDeleteTreeW(HKEY_CURRENT_USER, files_root);
    RegDeleteTreeW(HKEY_CURRENT_USER, dir_root);

    int ok = 1;
    // Files: Unzip here (archives), Unzip to folder (archives), Add to archive (all files)
    ok &= set_reg_sz(HKEY_CURRENT_USER, files_root, L"MUIVerb", L"BloodRawr");
    ok &= set_reg_sz(HKEY_CURRENT_USER, files_root, L"Icon", icon_val);
    ok &= set_reg_sz(HKEY_CURRENT_USER, files_root, L"SubCommands", L"");
    ok &= install_verb(files_root, L"01_unzip_here", L"Unzip here", icon_val, ARCHIVE_APPLIES_TO, cmd_here);
    ok &= install_verb(files_root, L"02_unzip_to_folder", L"Unzip to folder", icon_val, ARCHIVE_APPLIES_TO, cmd_folder);
    ok &= install_verb(files_root, L"03_add_to_archive", L"Add to archive", icon_val, NULL, cmd_pack);

    // Folders: Add to archive
    ok &= set_reg_sz(HKEY_CURRENT_USER, dir_root, L"MUIVerb", L"BloodRawr");
    ok &= set_reg_sz(HKEY_CURRENT_USER, dir_root, L"Icon", icon_val);
    ok &= set_reg_sz(HKEY_CURRENT_USER, dir_root, L"SubCommands", L"");
    ok &= install_verb(dir_root, L"03_add_to_archive", L"Add to archive", icon_val, NULL, cmd_pack);

    DWORD disabled = 0;
    RegSetKeyValueW(HKEY_CURRENT_USER, REG_APP, L"ShellMenuDisabled", REG_DWORD, &disabled, sizeof(disabled));
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return ok;
}

static void uninstall_shell_menu(void) {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\*\\shell\\BloodRawr");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Directory\\shell\\BloodRawr");
    DWORD disabled = 1;
    RegSetKeyValueW(HKEY_CURRENT_USER, REG_APP, L"ShellMenuDisabled", REG_DWORD, &disabled, sizeof(disabled));
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
}

static int is_shell_menu_installed(void) {
    HKEY k = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\*\\shell\\BloodRawr", 0, KEY_READ, &k) != ERROR_SUCCESS) {
        return 0;
    }
    RegCloseKey(k);
    return 1;
}

static int is_shell_menu_user_disabled(void) {
    DWORD val = 0, cb = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_APP, L"ShellMenuDisabled", RRF_RT_REG_DWORD, NULL, &val, &cb) == ERROR_SUCCESS) {
        return val != 0;
    }
    return 0;
}

static int is_startup_enabled(void) {
    WCHAR buf[MAX_PATH + 32];
    DWORD cb = sizeof(buf);
    return RegGetValueW(HKEY_CURRENT_USER, REG_RUN, L"BloodRawr", RRF_RT_REG_SZ, NULL, buf, &cb) == ERROR_SUCCESS;
}

static void set_startup_enabled(int on) {
    if (on) {
        WCHAR exe[MAX_PATH], cmd[MAX_PATH + 32];
        get_exe_path(exe, MAX_PATH);
        swprintf(cmd, MAX_PATH + 32, L"\"%s\" --background", exe);
        set_reg_sz(HKEY_CURRENT_USER, REG_RUN, L"BloodRawr", cmd);
    } else {
        HKEY k = NULL;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN, 0, KEY_WRITE, &k) == ERROR_SUCCESS) {
            RegDeleteValueW(k, L"BloodRawr");
            RegCloseKey(k);
        }
    }
}

uint32_t blood_rawr_menu_state(uint32_t want) {
    if (want == 1) { install_shell_menu(); return 1; }
    if (want == 0) { uninstall_shell_menu(); return 0; }
    return (uint32_t)is_shell_menu_installed();
}

uint32_t blood_rawr_startup_state(uint32_t want) {
    if (want == 1) { set_startup_enabled(1); return 1; }
    if (want == 0) { set_startup_enabled(0); return 0; }
    return (uint32_t)is_startup_enabled();
}

// ------------------------------------------------------------------ Tray icon & balloon notifications

static void tray_add(HWND hwnd) {
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_RAWR_TRAY;
    HINSTANCE inst = GetModuleHandleW(NULL);
    g_nid.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                    GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    if (!g_nid.hIcon) g_nid.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wcscpy_s(g_nid.szTip, sizeof(g_nid.szTip) / sizeof(WCHAR), L"BloodRawr (running in background)");
    g_tray_added = Shell_NotifyIconW(NIM_ADD, &g_nid) ? 1 : 0;
}

static void tray_remove(void) {
    if (g_tray_added) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_tray_added = 0;
    }
}

static void tray_notify(const WCHAR *title, const WCHAR *body, DWORD flags) {
    if (!g_tray_added) return;
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = flags | NIIF_NOSOUND;
    wcsncpy_s(n.szInfoTitle, sizeof(n.szInfoTitle) / sizeof(WCHAR), title ? title : L"BloodRawr", _TRUNCATE);
    wcsncpy_s(n.szInfo, sizeof(n.szInfo) / sizeof(WCHAR), body ? body : L"", _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

// ------------------------------------------------------------------ Compact Background Progress Popup

static WCHAR g_prog_title[256];
static WCHAR g_prog_sub[256];
static int g_prog_permille;
static int g_prog_visible;
static RECT g_cancel_rc;
static int g_cancel_hover;
static HFONT g_font_title;
static HFONT g_font_sub;
static int g_prog_dpi = 96;

static int dp(int v) { return MulDiv(v, g_prog_dpi, 96); }

static void progress_paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);

    // Background (#181315) + border (#3D282E)
    HBRUSH bg = CreateSolidBrush(RGB(24, 19, 21));
    FillRect(mem, &rc, bg);
    DeleteObject(bg);
    HPEN border = CreatePen(PS_SOLID, 1, RGB(65, 42, 49));
    HGDIOBJ old_pen = SelectObject(mem, border);
    HGDIOBJ old_br = SelectObject(mem, GetStockObject(HOLLOW_BRUSH));
    Rectangle(mem, 0, 0, w, h);
    SelectObject(mem, old_br);
    SelectObject(mem, old_pen);
    DeleteObject(border);

    // Top crimson accent bar
    RECT accent = { 1, 1, w - 1, dp(3) };
    HBRUSH red_br = CreateSolidBrush(RGB(232, 38, 60));
    FillRect(mem, &accent, red_br);

    SetBkMode(mem, TRANSPARENT);

    // Title
    HGDIOBJ old_font = SelectObject(mem, g_font_title);
    SetTextColor(mem, RGB(246, 241, 242));
    RECT tr = { dp(16), dp(14), w - dp(84), dp(36) };
    DrawTextW(mem, g_prog_title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    // Cancel pill button
    g_cancel_rc.left = w - dp(76);
    g_cancel_rc.top = dp(13);
    g_cancel_rc.right = w - dp(14);
    g_cancel_rc.bottom = dp(37);
    HBRUSH cbr = CreateSolidBrush(g_cancel_hover ? RGB(78, 36, 44) : RGB(44, 34, 38));
    HPEN cpen = CreatePen(PS_SOLID, 1, g_cancel_hover ? RGB(232, 38, 60) : RGB(78, 62, 67));
    old_br = SelectObject(mem, cbr);
    old_pen = SelectObject(mem, cpen);
    RoundRect(mem, g_cancel_rc.left, g_cancel_rc.top, g_cancel_rc.right, g_cancel_rc.bottom, dp(10), dp(10));
    SelectObject(mem, old_br);
    SelectObject(mem, old_pen);
    DeleteObject(cbr);
    DeleteObject(cpen);

    SelectObject(mem, g_font_sub);
    SetTextColor(mem, RGB(238, 224, 228));
    DrawTextW(mem, L"Cancel", -1, &g_cancel_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Subtitle + percentage
    WCHAR sub_line[300];
    int pct = g_prog_permille / 10;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    swprintf(sub_line, 300, L"%s", g_prog_sub);
    SetTextColor(mem, RGB(156, 144, 149));
    RECT sr = { dp(16), dp(40), w - dp(60), dp(58) };
    DrawTextW(mem, sub_line, -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    WCHAR pct_txt[16];
    swprintf(pct_txt, 16, L"%d%%", pct);
    SetTextColor(mem, RGB(246, 241, 242));
    RECT pr = { w - dp(58), dp(40), w - dp(16), dp(58) };
    DrawTextW(mem, pct_txt, -1, &pr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    // Progress track & crimson fill
    int tx = dp(16), ty = dp(68), tw = w - dp(32), th = dp(12);
    HBRUSH track_br = CreateSolidBrush(RGB(58, 46, 51));
    old_br = SelectObject(mem, track_br);
    old_pen = SelectObject(mem, GetStockObject(NULL_PEN));
    RoundRect(mem, tx, ty, tx + tw, ty + th, dp(6), dp(6));
    DeleteObject(track_br);

    int fw = (tw * g_prog_permille) / 1000;
    if (fw < dp(12) && g_prog_permille > 0) fw = dp(12);
    if (fw > tw) fw = tw;
    if (fw > 0) {
        SelectObject(mem, red_br);
        RoundRect(mem, tx, ty, tx + fw, ty + th, dp(6), dp(6));
    }
    SelectObject(mem, old_br);
    SelectObject(mem, old_pen);
    DeleteObject(red_br);
    SelectObject(mem, old_font);

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK progress_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: progress_paint(hwnd); return 0;
        case WM_MOUSEMOVE: {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            int over = PtInRect(&g_cancel_rc, pt) ? 1 : 0;
            if (over != g_cancel_hover) {
                g_cancel_hover = over;
                InvalidateRect(hwnd, NULL, FALSE);
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (g_cancel_hover) {
                g_cancel_hover = 0;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
            if (PtInRect(&g_cancel_rc, pt)) {
                blood_rawr_stop();
                wcscpy_s(g_prog_sub, 256, L"Stopping...");
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void progress_ensure_window(void) {
    if (g_prog_hwnd) return;
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = progress_wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = PROG_CLASS;
    RegisterClassExW(&wc);

    HDC scr = GetDC(NULL);
    g_prog_dpi = scr ? GetDeviceCaps(scr, LOGPIXELSX) : 96;
    if (scr) ReleaseDC(NULL, scr);
    if (g_prog_dpi < 96) g_prog_dpi = 96;

    g_font_title = CreateFontW(-dp(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_font_sub = CreateFontW(-dp(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    int w = dp(364), h = dp(96);
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = wa.right - w - dp(16);
    int y = wa.bottom - h - dp(16);

    g_prog_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        PROG_CLASS, L"BloodRawr",
        WS_POPUP, x, y, w, h, NULL, NULL, inst, NULL);

    if (g_prog_hwnd) {
        DWORD pref = DWMWCP_ROUND;
        DwmSetWindowAttribute(g_prog_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
    }
}

static void progress_show(const WCHAR *title, const WCHAR *sub, int permille) {
    progress_ensure_window();
    if (!g_prog_hwnd) return;
    wcsncpy_s(g_prog_title, 256, title, _TRUNCATE);
    wcsncpy_s(g_prog_sub, 256, sub, _TRUNCATE);
    g_prog_permille = permille;
    if (!g_prog_visible) {
        RECT wa;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int w = dp(364), h = dp(96);
        SetWindowPos(g_prog_hwnd, HWND_TOPMOST, wa.right - w - dp(16), wa.bottom - h - dp(16),
                     w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        g_prog_visible = 1;
    }
    InvalidateRect(g_prog_hwnd, NULL, FALSE);
}

static void progress_hide(void) {
    if (g_prog_hwnd && g_prog_visible) {
        ShowWindow(g_prog_hwnd, SW_HIDE);
        g_prog_visible = 0;
        g_cancel_hover = 0;
    }
}

// ------------------------------------------------------------------ Background job queue

typedef struct BgJob {
    int kind;       // IPC_EXTRACT_HERE, IPC_EXTRACT_FOLDER, IPC_PACK
    char *target;   // archive path (for extract) or output zip path (for pack)
    char *into;     // output folder (for extract) or parent folder (for notify)
    char *names;    // newline-separated source paths (for pack)
    struct BgJob *next;
} BgJob;

static BgJob *g_bg_head;
static BgJob *g_bg_tail;
static BgJob *g_bg_cur;
static int g_bg_running;
static ULONGLONG g_bg_started_ms;
static int g_bg_shown_popup;

// Pending Explorer multi-select --pack paths coalesced over 240ms
typedef struct PackItem {
    char *path;
    struct PackItem *next;
} PackItem;

static PackItem *g_pack_head;
static PackItem *g_pack_tail;
static int g_pack_count;

static void bg_free(BgJob *j) {
    if (!j) return;
    free(j->target);
    free(j->into);
    free(j->names);
    free(j);
}

static void bg_push(BgJob *j) {
    j->next = NULL;
    if (g_bg_tail) g_bg_tail->next = j;
    else g_bg_head = j;
    g_bg_tail = j;
}

static BgJob *bg_pop(void) {
    BgJob *j = g_bg_head;
    if (!j) return NULL;
    g_bg_head = j->next;
    if (!g_bg_head) g_bg_tail = NULL;
    j->next = NULL;
    return j;
}

static void translate_error(const char *raw, WCHAR *out, size_t cap) {
    char low[256] = {0};
    const char *nl = strchr(raw, '\n');
    size_t n = nl ? (size_t)(nl - raw) : strlen(raw);
    if (n >= sizeof(low)) n = sizeof(low) - 1;
    for (size_t i = 0; i < n; i++) {
        char c = raw[i];
        low[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    const char *msg = "That archive refused to open.";
    if (strstr(low, "encrypt") || strstr(low, "passphrase") || strstr(low, "password") || strstr(low, "crypto"))
        msg = "It's got a password. BloodRawr doesn't do passwords.";
    else if (!strcmp(low, "read")) msg = "Windows won't let BloodRawr read one of those files.";
    else if (!strcmp(low, "write")) msg = "Windows won't let BloodRawr write there.";
    else if (!strcmp(low, "mkdir")) msg = "Windows won't let BloodRawr create a folder there.";
    else if (!strcmp(low, "empty")) msg = "Nothing to pack or extract.";
    else if (!strcmp(low, "gone")) msg = "That file is gone, or its first volume is missing.";
    else if (!strcmp(low, "udf")) msg = "That ISO is UDF-only. Double-click it in Windows instead.";
    else if (strstr(low, "no space")) msg = "Your disk is full.";
    else if (strstr(low, "unrecognized archive")) msg = "That doesn't look like a supported archive.";
    else if (strstr(low, "unsupported") || strstr(low, "not supported")) msg = "Unsupported compression format.";
    else if (strstr(low, "truncated") || strstr(low, "damaged") || strstr(low, "crc") || strstr(low, "checksum") || !strncmp(low, "data:", 5))
        msg = "That archive appears to be damaged.";
    WCHAR *w = utf8_to_wide(msg, (size_t)-1);
    if (w) { wcsncpy_s(out, cap, w, _TRUNCATE); free(w); }
    else wcsncpy_s(out, cap, L"Operation failed.", _TRUNCATE);
}

static void enqueue_extract(int kind, const char *archive_path) {
    if (!archive_path || !*archive_path) return;
    char *parent = folder_of_c(archive_path);
    if (!parent) return;
    char *into = NULL;
    if (kind == IPC_EXTRACT_HERE) {
        into = _strdup(parent);
    } else {
        char *stem = archive_stem_c(leaf_of(archive_path));
        into = free_path_c(parent, stem ? stem : "Unpacked", "");
        free(stem);
    }
    free(parent);
    if (!into) return;

    BgJob *j = (BgJob *)calloc(1, sizeof(BgJob));
    if (!j) { free(into); return; }
    j->kind = kind;
    j->target = _strdup(archive_path);
    j->into = into;
    j->names = _strdup("");
    bg_push(j);
}

static void flush_pack_batch(void) {
    if (!g_pack_head) return;
    size_t total = 1;
    for (PackItem *it = g_pack_head; it; it = it->next) total += strlen(it->path) + 1;
    char *names = (char *)malloc(total);
    if (!names) return;
    size_t pos = 0;
    for (PackItem *it = g_pack_head; it; it = it->next) {
        size_t l = strlen(it->path);
        memcpy(names + pos, it->path, l);
        pos += l;
        names[pos++] = '\n';
    }
    names[pos] = 0;

    const char *first = g_pack_head->path;
    char *parent = folder_of_c(first);
    char *stem = NULL;
    if (g_pack_count == 1) {
        const char *lf = leaf_of(first);
        uint32_t kind = blood_rawr_look((const uint8_t *)first, strlen(first));
        if (kind == 1) {
            // Single file: strip last extension so "notes.txt" -> "notes.zip"
            const char *dot = strrchr(lf, '.');
            if (dot && dot > lf) {
                size_t sl = (size_t)(dot - lf);
                stem = (char *)malloc(sl + 1);
                if (stem) { memcpy(stem, lf, sl); stem[sl] = 0; }
            }
        }
        if (!stem) stem = _strdup(*lf ? lf : "Archive");
    } else {
        const char *plf = parent ? leaf_of(parent) : "";
        stem = _strdup((plf && *plf && plf[1] != ':') ? plf : "Archive");
    }

    char *out_zip = free_path_c(parent ? parent : ".", stem ? stem : "Archive", ".zip");
    free(stem);

    while (g_pack_head) {
        PackItem *next = g_pack_head->next;
        free(g_pack_head->path);
        free(g_pack_head);
        g_pack_head = next;
    }
    g_pack_tail = NULL;
    g_pack_count = 0;

    if (!out_zip) { free(parent); free(names); return; }
    BgJob *j = (BgJob *)calloc(1, sizeof(BgJob));
    if (!j) { free(parent); free(names); free(out_zip); return; }
    j->kind = IPC_PACK;
    j->target = out_zip;
    j->into = parent ? parent : _strdup(".");
    j->names = names;
    bg_push(j);
}

static void bg_pump(HWND ipc_hwnd) {
    if (g_bg_running && g_bg_cur) {
        uint32_t st = blood_rawr_state(0);
        if (st == 0) {
            ULONGLONG elapsed = GetTickCount64() - g_bg_started_ms;
            if (elapsed >= 350) {
                WCHAR title[256], sub[256];
                WCHAR *wleaf = utf8_to_wide(leaf_of(g_bg_cur->target), (size_t)-1);
                if (g_bg_cur->kind == IPC_PACK) {
                    swprintf(title, 256, L"Zipping %s", wleaf ? wleaf : L"archive");
                    wcscpy_s(sub, 256, L"Add to archive");
                } else {
                    swprintf(title, 256, L"Unzipping %s", wleaf ? wleaf : L"archive");
                    wcscpy_s(sub, 256, g_bg_cur->kind == IPC_EXTRACT_HERE ? L"Unzip here" : L"Unzip to folder");
                }
                free(wleaf);
                progress_show(title, sub, (int)blood_rawr_permille());
                g_bg_shown_popup = 1;
            }
            return;
        }

        // Finished (1=done, 2=failed, 3=stopped)
        progress_hide();
        if (st == 1) {
            char *refresh_dir = (g_bg_cur->kind == IPC_EXTRACT_FOLDER) ? folder_of_c(g_bg_cur->into) : _strdup(g_bg_cur->into);
            if (refresh_dir) {
                notify_explorer_dir(refresh_dir);
                free(refresh_dir);
            }
            if (g_bg_shown_popup) {
                WCHAR body[256];
                WCHAR *wname = utf8_to_wide(
                    leaf_of(g_bg_cur->kind == IPC_PACK ? g_bg_cur->target : g_bg_cur->into), (size_t)-1);
                if (g_bg_cur->kind == IPC_PACK)
                    swprintf(body, 256, L"Created %s", wname ? wname : L"archive");
                else if (g_bg_cur->kind == IPC_EXTRACT_HERE)
                    swprintf(body, 256, L"Unzipped here");
                else
                    swprintf(body, 256, L"Unzipped to %s", wname ? wname : L"folder");
                free(wname);
                tray_notify(L"BloodRawr", body, NIIF_INFO);
            }
        } else if (st == 2) {
            uint8_t raw[512] = {0};
            uint64_t rn = blood_rawr_why(raw, sizeof(raw) - 1);
            raw[rn < sizeof(raw) ? rn : sizeof(raw) - 1] = 0;
            WCHAR msg[300];
            translate_error((const char *)raw, msg, 300);
            tray_notify(L"BloodRawr couldn't finish", msg, NIIF_ERROR);
        }

        bg_free(g_bg_cur);
        g_bg_cur = NULL;
        g_bg_running = 0;
        g_bg_shown_popup = 0;
    }

    // Start next queued job if engine is free
    if (!g_bg_running && g_bg_head) {
        BgJob *next = g_bg_head;
        uint32_t work_kind = (next->kind == IPC_PACK) ? 2u : 0u;
        const char *into = (next->kind == IPC_PACK) ? "" : next->into;
        if (blood_rawr_work(work_kind,
                            (const uint8_t *)next->target, strlen(next->target),
                            (const uint8_t *)into, strlen(into),
                            (const uint8_t *)next->names, strlen(next->names)) == 1) {
            g_bg_cur = bg_pop();
            g_bg_running = 1;
            g_bg_started_ms = GetTickCount64();
            g_bg_shown_popup = 0;
            SetTimer(ipc_hwnd, TIMER_BG_POLL, 40, NULL);
        } else {
            // Engine currently busy with UI job; retry shortly
            SetTimer(ipc_hwnd, TIMER_BG_POLL, 100, NULL);
        }
    } else if (!g_bg_running && !g_bg_head) {
        KillTimer(ipc_hwnd, TIMER_BG_POLL);
    }
}

// ------------------------------------------------------------------ Native File Pickers

typedef struct PickTask {
    int mode; // 0 = pack (for UI), 1 = open archive (for UI), 2 = bg unzip pick, 3 = bg pack pick
} PickTask;

static DWORD WINAPI picker_thread(LPVOID param) {
    PickTask *t = (PickTask *)param;
    int mode = t ? t->mode : 0;
    free(t);

    size_t buf_chars = 65536;
    WCHAR *buf = (WCHAR *)calloc(buf_chars, sizeof(WCHAR));
    if (!buf) return 0;

    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = (mode <= 1 && g_ui_hwnd && IsWindowVisible(g_ui_hwnd)) ? g_ui_hwnd : NULL;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)buf_chars;

    if (mode == 1 || mode == 2) {
        ofn.lpstrTitle = (mode == 1) ? L"Open archive" : L"Choose an archive to unzip";
        ofn.lpstrFilter =
            L"Archives (*.zip;*.rar;*.7z;*.tar;*.gz;*.xz;*.bz2;*.zst;*.iso;*.cab)\0"
            L"*.zip;*.rar;*.7z;*.tar;*.gz;*.tgz;*.xz;*.txz;*.bz2;*.tbz2;*.zst;*.tzst;*.iso;*.cab;*.deb;*.lha;*.lzh;*.cpio;*.ar;*.jar;*.001\0"
            L"All files (*.*)\0*.*\0";
        ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    } else {
        ofn.lpstrTitle = L"Choose files to add to archive";
        ofn.lpstrFilter = L"All files (*.*)\0*.*\0";
        ofn.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    }

    if (GetOpenFileNameW(&ofn)) {
        // Parse single or multi-select buffer
        const WCHAR *first = buf;
        const WCHAR *second = first + wcslen(first) + 1;

        if (mode == 2) {
            char *u = wide_to_utf8(first);
            if (u && g_ipc_hwnd) {
                COPYDATASTRUCT cds = { IPC_EXTRACT_FOLDER, (DWORD)(strlen(u) + 1), u };
                SendMessageW(g_ipc_hwnd, WM_COPYDATA, 0, (LPARAM)&cds);
            }
            free(u);
        } else if (mode == 3) {
            if (*second == 0) {
                char *u = wide_to_utf8(first);
                if (u && g_ipc_hwnd) {
                    COPYDATASTRUCT cds = { IPC_PACK, (DWORD)(strlen(u) + 1), u };
                    SendMessageW(g_ipc_hwnd, WM_COPYDATA, 0, (LPARAM)&cds);
                }
                free(u);
            } else {
                for (const WCHAR *p = second; *p; p += wcslen(p) + 1) {
                    WCHAR full[4096];
                    swprintf(full, 4096, L"%s\\%s", first, p);
                    char *u = wide_to_utf8(full);
                    if (u && g_ipc_hwnd) {
                        COPYDATASTRUCT cds = { IPC_PACK, (DWORD)(strlen(u) + 1), u };
                        SendMessageW(g_ipc_hwnd, WM_COPYDATA, 0, (LPARAM)&cds);
                    }
                    free(u);
                }
            }
        } else {
            // Deliver to Blood UI via drop channel
            size_t cap = 4096, n = 0;
            char *out = (char *)malloc(cap);
            if (out) {
                if (mode == 0) { out[n++] = '+'; out[n++] = '\n'; }
                if (*second == 0) {
                    char *u = wide_to_utf8(first);
                    if (u) {
                        size_t ul = strlen(u);
                        if (n + ul + 2 > cap) { cap = (n + ul + 2) * 2; out = (char *)realloc(out, cap); }
                        if (out) { memcpy(out + n, u, ul); n += ul; out[n++] = '\n'; }
                        free(u);
                    }
                } else {
                    for (const WCHAR *p = second; *p && out; p += wcslen(p) + 1) {
                        WCHAR full[4096];
                        swprintf(full, 4096, L"%s\\%s", first, p);
                        char *u = wide_to_utf8(full);
                        if (u) {
                            size_t ul = strlen(u);
                            if (n + ul + 2 > cap) { cap = (n + ul + 2) * 2; out = (char *)realloc(out, cap); }
                            if (out) { memcpy(out + n, u, ul); n += ul; out[n++] = '\n'; }
                            free(u);
                        }
                    }
                }
                if (out && n > 0) stage_drop_bytes(out, n, 1);
                free(out);
            }
        }
    }

    free(buf);
    return 0;
}

static void launch_picker(int mode) {
    PickTask *t = (PickTask *)malloc(sizeof(PickTask));
    if (!t) return;
    t->mode = mode;
    HANDLE h = CreateThread(NULL, 0, picker_thread, t, 0, NULL);
    if (h) CloseHandle(h);
    else free(t);
}

// ------------------------------------------------------------------ Tray menu & IPC WndProc

static void show_tray_menu(HWND hwnd) {
    HMENU m = CreatePopupMenu();
    if (!m) return;
    AppendMenuW(m, MF_STRING, TRAY_OPEN, L"Open BloodRawr");
    SetMenuDefaultItem(m, TRAY_OPEN, FALSE);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, TRAY_UNZIP_PICK, L"Unzip an archive...");
    AppendMenuW(m, MF_STRING, TRAY_PACK_PICK, L"Add files to archive...");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (is_shell_menu_installed() ? MF_CHECKED : 0),
                TRAY_TOGGLE_MENU, L"Explorer Right-Click Menu");
    AppendMenuW(m, MF_STRING | (is_startup_enabled() ? MF_CHECKED : 0),
                TRAY_TOGGLE_STARTUP, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, TRAY_QUIT, L"Quit BloodRawr");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    UINT cmd = (UINT)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                    pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);

    switch (cmd) {
        case TRAY_OPEN:
            request_show_ui();
            break;
        case TRAY_UNZIP_PICK:
            launch_picker(2);
            break;
        case TRAY_PACK_PICK:
            launch_picker(3);
            break;
        case TRAY_TOGGLE_MENU:
            if (is_shell_menu_installed()) uninstall_shell_menu();
            else install_shell_menu();
            break;
        case TRAY_TOGGLE_STARTUP:
            set_startup_enabled(!is_startup_enabled());
            break;
        case TRAY_QUIT:
            request_quit_all();
            break;
    }
}

static void handle_ipc_cmd(HWND hwnd, ULONG_PTR cmd, const char *payload, size_t len) {
    char *text = NULL;
    if (payload && len > 0) {
        text = (char *)malloc(len + 1);
        if (text) {
            memcpy(text, payload, len);
            text[len] = 0;
            // Strip trailing nulls
            while (len > 0 && text[len - 1] == 0) len--;
            text[len] = 0;
        }
    }

    switch (cmd) {
        case IPC_SHOW_UI:
            request_show_ui();
            break;
        case IPC_OPEN_PATH:
            if (text && *text) {
                size_t tl = strlen(text);
                char *buf = (char *)malloc(tl + 2);
                if (buf) {
                    memcpy(buf, text, tl);
                    buf[tl] = '\n';
                    buf[tl + 1] = 0;
                    stage_drop_bytes(buf, tl + 1, 1);
                    free(buf);
                }
            } else {
                request_show_ui();
            }
            break;
        case IPC_EXTRACT_HERE:
            if (text && *text) {
                enqueue_extract(IPC_EXTRACT_HERE, text);
                bg_pump(hwnd);
            }
            break;
        case IPC_EXTRACT_FOLDER:
            if (text && *text) {
                enqueue_extract(IPC_EXTRACT_FOLDER, text);
                bg_pump(hwnd);
            }
            break;
        case IPC_PACK:
            if (text && *text) {
                PackItem *it = (PackItem *)malloc(sizeof(PackItem));
                if (it) {
                    it->path = _strdup(text);
                    it->next = NULL;
                    if (g_pack_tail) g_pack_tail->next = it;
                    else g_pack_head = it;
                    g_pack_tail = it;
                    g_pack_count++;
                    SetTimer(hwnd, TIMER_PACK_COALESCE, 240, NULL);
                }
            }
            break;
        case IPC_QUIT:
            request_quit_all();
            break;
    }

    free(text);
}

static LRESULT CALLBACK ipc_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_taskbar_msg && msg == g_taskbar_msg) {
        tray_add(hwnd);
        return 0;
    }
    switch (msg) {
        case WM_COPYDATA: {
            const COPYDATASTRUCT *cds = (const COPYDATASTRUCT *)lp;
            if (cds) handle_ipc_cmd(hwnd, cds->dwData, (const char *)cds->lpData, cds->cbData);
            return TRUE;
        }
        case WM_RAWR_TRAY:
            if (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK) {
                request_show_ui();
            } else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
                show_tray_menu(hwnd);
            }
            return 0;
        case WM_TIMER:
            if (wp == TIMER_PACK_COALESCE) {
                KillTimer(hwnd, TIMER_PACK_COALESCE);
                flush_pack_batch();
                bg_pump(hwnd);
            } else if (wp == TIMER_BG_POLL) {
                bg_pump(hwnd);
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            progress_hide();
            if (g_prog_hwnd) { DestroyWindow(g_prog_hwnd); g_prog_hwnd = NULL; }
            tray_remove();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static DWORD WINAPI tray_thread_proc(LPVOID unused) {
    (void)unused;
    HINSTANCE inst = GetModuleHandleW(NULL);
    g_taskbar_msg = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ipc_wndproc;
    wc.hInstance = inst;
    wc.lpszClassName = IPC_CLASS;
    RegisterClassExW(&wc);

    // Must be a top-level hidden window (not HWND_MESSAGE) so TaskbarCreated and WM_COPYDATA work reliably.
    HWND hwnd = CreateWindowExW(0, IPC_CLASS, L"BloodRawr", 0, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    g_ipc_hwnd = hwnd;
    if (hwnd) tray_add(hwnd);
    if (g_ipc_ready) SetEvent(g_ipc_ready);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    g_ipc_hwnd = NULL;
    return 0;
}

// ------------------------------------------------------------------ Boot & Single-instance IPC

static void send_ipc(HWND target, ULONG_PTR cmd, const char *utf8_path) {
    COPYDATASTRUCT cds;
    cds.dwData = cmd;
    cds.lpData = (void *)(utf8_path ? utf8_path : "");
    cds.cbData = (DWORD)(utf8_path ? strlen(utf8_path) + 1 : 0);
    SendMessageTimeoutW(target, WM_COPYDATA, 0, (LPARAM)&cds, SMTO_ABORTIFHUNG, 3000, NULL);
}

// Returns: 0 = exit immediately (forwarded to running instance or --install/uninstall-menu),
//          1 = stay in background tray mode (wait_ui before opening Blood UI),
//          2 = open Blood UI immediately.
uint32_t blood_rawr_boot(void) {
    ensure_cs();

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    int flag_bg = 0;
    int flag_install = 0;
    int flag_uninstall = 0;
    int flag_quit = 0;
    ULONG_PTR action = 0; // IPC_EXTRACT_HERE, IPC_EXTRACT_FOLDER, IPC_PACK, IPC_OPEN_PATH

    // Collect path args
    char **items = NULL;
    int n_items = 0;
    if (argv && argc > 1) {
        items = (char **)calloc((size_t)argc, sizeof(char *));
        for (int i = 1; i < argc; i++) {
            const WCHAR *a = argv[i];
            if (!wcscmp(a, L"--background")) flag_bg = 1;
            else if (!wcscmp(a, L"--install-menu")) flag_install = 1;
            else if (!wcscmp(a, L"--uninstall-menu")) flag_uninstall = 1;
            else if (!wcscmp(a, L"--quit")) flag_quit = 1;
            else if (!wcscmp(a, L"--extract-here")) action = IPC_EXTRACT_HERE;
            else if (!wcscmp(a, L"--extract-folder")) action = IPC_EXTRACT_FOLDER;
            else if (!wcscmp(a, L"--pack")) action = IPC_PACK;
            else if (!wcscmp(a, L"--open")) action = IPC_OPEN_PATH;
            else if (a[0] != L'-') {
                char *u = wide_to_utf8(a);
                if (u && items) items[n_items++] = u;
            }
        }
    }
    if (argv) LocalFree(argv);

    if (flag_install) {
        install_shell_menu();
        for (int i = 0; i < n_items; i++) free(items[i]);
        free(items);
        return 0;
    }
    if (flag_uninstall) {
        uninstall_shell_menu();
        for (int i = 0; i < n_items; i++) free(items[i]);
        free(items);
        return 0;
    }

    // Single-instance mutex
    g_mutex = CreateMutexW(NULL, FALSE, MUTEX_NAME);
    if (g_mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = NULL;
        for (int tries = 0; tries < 250 && !existing; tries++) {
            existing = FindWindowW(IPC_CLASS, NULL);
            if (!existing) Sleep(10);
        }
        if (existing) {
            if (flag_quit) {
                send_ipc(existing, IPC_QUIT, NULL);
            } else if (action == IPC_EXTRACT_HERE || action == IPC_EXTRACT_FOLDER || action == IPC_PACK) {
                for (int i = 0; i < n_items; i++) send_ipc(existing, action, items[i]);
            } else if (n_items > 0) {
                // Join all plain args for UI
                size_t tot = 1;
                for (int i = 0; i < n_items; i++) tot += strlen(items[i]) + 1;
                char *joined = (char *)malloc(tot);
                if (joined) {
                    size_t pos = 0;
                    for (int i = 0; i < n_items; i++) {
                        size_t l = strlen(items[i]);
                        memcpy(joined + pos, items[i], l);
                        pos += l;
                        joined[pos++] = '\n';
                    }
                    joined[pos] = 0;
                    send_ipc(existing, IPC_OPEN_PATH, joined);
                    free(joined);
                }
            } else if (!flag_bg) {
                send_ipc(existing, IPC_SHOW_UI, NULL);
            }
        }
        CloseHandle(g_mutex);
        g_mutex = NULL;
        for (int i = 0; i < n_items; i++) free(items[i]);
        free(items);
        return 0;
    }

    if (flag_quit) {
        for (int i = 0; i < n_items; i++) free(items[i]);
        free(items);
        return 0;
    }

    // Primary instance: auto-register/update Explorer menu unless user explicitly disabled it
    if (!is_shell_menu_user_disabled()) {
        install_shell_menu();
    }

    g_ipc_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_ui_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_tray_thread = CreateThread(NULL, 0, tray_thread_proc, NULL, 0, NULL);
    if (g_ipc_ready) WaitForSingleObject(g_ipc_ready, 3000);

    int is_bg_action = (action == IPC_EXTRACT_HERE || action == IPC_EXTRACT_FOLDER || action == IPC_PACK);
    if (is_bg_action && g_ipc_hwnd) {
        for (int i = 0; i < n_items; i++) send_ipc(g_ipc_hwnd, action, items[i]);
    } else if (n_items > 0) {
        size_t tot = 1;
        for (int i = 0; i < n_items; i++) tot += strlen(items[i]) + 1;
        char *joined = (char *)malloc(tot);
        if (joined) {
            size_t pos = 0;
            for (int i = 0; i < n_items; i++) {
                size_t l = strlen(items[i]);
                memcpy(joined + pos, items[i], l);
                pos += l;
                joined[pos++] = '\n';
            }
            joined[pos] = 0;
            stage_drop_bytes(joined, pos, 0);
            free(joined);
        }
    }

    for (int i = 0; i < n_items; i++) free(items[i]);
    free(items);

    return (flag_bg || is_bg_action) ? 1u : 2u;
}

// Blocks in zero-GPU background mode until UI is requested (returns 1) or Quit (returns 0).
uint32_t blood_rawr_wait_ui(void) {
    while (!g_quitting) {
        if (InterlockedExchange(&g_want_ui, 0) != 0) return 1u;
        if (g_ui_wake) WaitForSingleObject(g_ui_wake, 250);
        else Sleep(100);
    }
    return 0u;
}

uint32_t blood_rawr_should_quit(void) {
    return g_quitting ? 1u : 0u;
}

void blood_rawr_shutdown(void) {
    InterlockedExchange(&g_quitting, 1);
    HWND ipc = g_ipc_hwnd;
    if (ipc && IsWindow(ipc)) PostMessageW(ipc, WM_CLOSE, 0, 0);
    if (g_tray_thread) {
        WaitForSingleObject(g_tray_thread, 2000);
        CloseHandle(g_tray_thread);
        g_tray_thread = NULL;
    }
    if (g_ipc_ready) { CloseHandle(g_ipc_ready); g_ipc_ready = NULL; }
    if (g_ui_wake) { CloseHandle(g_ui_wake); g_ui_wake = NULL; }
    if (g_mutex) { CloseHandle(g_mutex); g_mutex = NULL; }
    if (g_font_title) { DeleteObject(g_font_title); g_font_title = NULL; }
    if (g_font_sub) { DeleteObject(g_font_sub); g_font_sub = NULL; }
}

// ------------------------------------------------------------------ UI window subclass & drag-drop

static void keep_hdrop(HDROP drop) {
    UINT n = DragQueryFileW(drop, 0xFFFFFFFFu, NULL, 0);
    size_t cap = 1024, len = 0;
    char *buf = (char *)malloc(cap);
    for (UINT i = 0; buf && i < n; i++) {
        UINT w = DragQueryFileW(drop, i, NULL, 0);
        WCHAR *name = (WCHAR *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ((size_t)w + 1) * sizeof(WCHAR));
        if (!name) continue;
        DragQueryFileW(drop, i, name, w + 1);
        int bytes = WideCharToMultiByte(CP_UTF8, 0, name, (int)w, NULL, 0, NULL, NULL);
        if (bytes > 0) {
            if (len + (size_t)bytes + 2 > cap) {
                cap = (len + (size_t)bytes + 2) * 2;
                buf = (char *)realloc(buf, cap);
            }
            if (buf) {
                WideCharToMultiByte(CP_UTF8, 0, name, (int)w, buf + len, bytes, NULL, NULL);
                len += (size_t)bytes;
                buf[len++] = '\n';
            }
        }
        HeapFree(GetProcessHeap(), 0, name);
    }
    DragFinish(drop);
    if (buf && len > 0) stage_drop_bytes(buf, len, 0);
    free(buf);
}

static LRESULT CALLBACK keep_size(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_CLOSE && !g_quitting) {
        // Hide to system tray instead of exiting!
        ShowWindow(w, SW_HIDE);
        return 0;
    }
    if (m == WM_RAWR_SHOW_UI) {
        ShowWindow(w, SW_SHOW);
        if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
        SetForegroundWindow(w);
        return 0;
    }
    if (m == WM_RAWR_QUIT_UI) {
        InterlockedExchange(&g_quitting, 1);
        return CallWindowProcW(before, w, WM_CLOSE, 0, 0);
    }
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
        if (top && top != g_ipc_hwnd && top != g_prog_hwnd && !GetPropW(top, L"rawr.drop")) {
            SetPropW(top, L"rawr.drop", (HANDLE)1);
            g_ui_hwnd = top;
            DragAcceptFiles(top, TRUE);
            if (!before) before = (WNDPROC)SetWindowLongPtrW(top, GWLP_WNDPROC, (LONG_PTR)keep_size);
            ensure_cs();
            EnterCriticalSection(&g_drop_cs);
            int has = used > 0;
            LeaveCriticalSection(&g_drop_cs);
            if (has) wake_ui_drop(top);
        }
        if (removed == PM_REMOVE && m->message == WM_DROPFILES && top == g_ui_hwnd) {
            keep_hdrop((HDROP)m->wParam);
            SetForegroundWindow(top);
            wake_ui_drop(top);
            m->message = WM_NULL;
        }
    }
    return CallNextHookEx(hook, code, removed, data);
}

// Gets ready for drops. `text` holds any paths passed when starting the UI.
void blood_rawr_start(const uint8_t *text, size_t len) {
    ensure_cs();
    if (len > 0) {
        EnterCriticalSection(&g_drop_cs);
        if (used == 0) {
            paths = (char *)HeapAlloc(GetProcessHeap(), 0, len);
            if (paths) { memcpy(paths, text, len); used = len; }
        }
        LeaveCriticalSection(&g_drop_cs);
    }
    if (!hook) hook = SetWindowsHookExW(WH_GETMESSAGE, on_message, NULL, GetCurrentThreadId());
}

// Bytes waiting. Copies them, and forgets them, only when they all fit.
uint64_t blood_rawr_take_drop(uint8_t *out, size_t cap) {
    ensure_cs();
    EnterCriticalSection(&g_drop_cs);
    uint64_t n = used;
    if (n && n <= cap && paths) {
        memcpy(out, paths, used);
        used = 0;
    }
    LeaveCriticalSection(&g_drop_cs);
    return n;
}

void blood_rawr_alert(const uint8_t *text, size_t len) {
    WCHAR wide[512];
    int n = MultiByteToWideChar(CP_UTF8, 0, (const char *)text, (int)len, wide, 511);
    wide[n > 0 ? n : 0] = 0;
    MessageBoxW(NULL, wide, L"BloodRawr", MB_OK | MB_ICONINFORMATION);
}

void blood_rawr_choose(const uint8_t *dir, size_t len) {
    (void)dir; (void)len;
    launch_picker(0);
}

void blood_rawr_choose_archive(void) {
    launch_picker(1);
}

void blood_rawr_show(const uint8_t *path, size_t len) {
    WCHAR *w = utf8_to_wide((const char *)path, len);
    if (!w) return;
    for (WCHAR *p = w; *p; p++) if (*p == L'/') *p = L'\\';
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(w);
    if (pidl) {
        SHOpenFolderAndSelectItems(pidl, 0, NULL, 0);
        ILFree(pidl);
    } else {
        ShellExecuteW(NULL, L"open", w, NULL, NULL, SW_SHOWNORMAL);
    }
    if (SUCCEEDED(hr)) CoUninitialize();
    free(w);
}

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
    if (want < 2) RegSetKeyValueW(HKEY_CURRENT_USER, REG_APP, L"Light", REG_DWORD, &on, n);
    else if (RegGetValueW(HKEY_CURRENT_USER, REG_APP, L"Light", RRF_RT_REG_DWORD, NULL, &on, &n)) on = 0;
    return on;
}
