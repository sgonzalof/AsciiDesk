/* AsciiDesk for Windows: the window behind the desktop icons, the tray icon with its menu, pausing and
 * the main loop. The wallpapers and everything else that does not depend on Windows are in src/common.
 *
 * Usage: asciidesk.exe                   shows the last wallpaper chosen (menu in the tray icon)
 *        asciidesk.exe clock             shows that wallpaper
 *        asciidesk.exe --window clock    opens it in a normal window, for testing
 *        --demo                          sample data for the layouts with system data
 */
#include "win.h"
#include <shellapi.h>
#include <dwmapi.h>
#include <wtsapi32.h>

#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#define WM_TRAY (WM_APP + 1)
enum { M_PAUSE = 1, M_SETTINGS, M_RELOAD, M_STARTUP, M_QUIT, M_DIAGNOSTICS, M_WALLPAPER = 100, M_LANGUAGE = 200 };

static const wchar_t *APP_NAME = L"AsciiDesk";
static const wchar_t *KEY_RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t *KEY_APP = L"Software\\AsciiDesk";

static const Wallpaper *wallpaperNamed(const wchar_t *id) {
    char t[32];
    return toUtf8(t, sizeof t, id) ? findWallpaper(t) : NULL;
}

/* The chosen wallpaper is remembered in the registry */
static const Wallpaper *savedWallpaper(void) {
    wchar_t v[32];
    DWORD n = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, KEY_APP, L"Wallpaper", RRF_RT_REG_SZ, NULL, v, &n) != ERROR_SUCCESS) {
        n = sizeof v;                   /* where the first versions kept it */
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\ASCII-WP", L"Fondo", RRF_RT_REG_SZ, NULL, v, &n) != ERROR_SUCCESS) return NULL;
    }
    return wallpaperNamed(v);
}

static void saveWallpaper(void) {
    wchar_t v[32];
    int n = toWide(v, 32, wallpaper->id);
    if (n) RegSetKeyValueW(HKEY_CURRENT_USER, KEY_APP, L"Wallpaper", REG_SZ, v, (DWORD)n * sizeof *v);
}

/* ------------------------------- View ------------------------------- */

/* One per monitor */
typedef struct {
    View view;
    HWND window;
    RECT screen;                        /* in desktop coordinates */
    HMONITOR monitor;
    int covered;
} Screen;

static Screen screens[MAX_VIEWS];
static int nScreens;
static HWND control;                    /* hidden window: tray icon and system messages */
static HBRUSH brush;
static int windowed, paused, locked, retries;
static UINT taskbarMsg;

static COLORREF toRef(int c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

static int prepareScreen(Screen *s) {
    RECT t;
    GetClientRect(s->window, &t);
    return viewPrepare(&s->view, t.right, t.bottom, 1);
}

typedef struct { const Screen *s; HDC dc; } Target;

static void copyArea(void *p, int x, int y, int w, int h) {
    const Target *t = p;
    const Grid *r = &t->s->view.r;
    BitBlt(t->dc, r->c0 * r->cw + x, r->f0 * r->ch + y, w, h, canvasDC(&t->s->view.frames[0].canvas), x, y, SRCCOPY);
}

/* Sends to the window only the areas that changed */
static void drawScreen(Screen *s, float dt) {
    if (!s->view.state) return;
    viewAdvance(&s->view, dt);
    Target t = {s, GetDC(s->window)};
    GdiFlush();
    viewPaint(&s->view, 0, copyArea, &t);
    ReleaseDC(s->window, t.dc);
}

/* Full repaint: Windows asks for it when the window is uncovered */
static void repaint(const Screen *s, HDC dc) {
    const Grid *r = &s->view.r;
    RECT t = {0, 0, r->W, r->H};
    if (s->view.state) {
        int x = r->c0 * r->cw, y = r->f0 * r->ch, w = r->cols * r->cw, h = r->rows * r->ch;
        BitBlt(dc, x, y, w, h, canvasDC(&s->view.frames[0].canvas), 0, 0, SRCCOPY);
        ExcludeClipRect(dc, x, y, x + w, y + h);
    }
    FillRect(dc, &t, brush);
}

static Screen *screenOf(HWND h) {
    for (int i = 0; i < nScreens; i++) if (screens[i].window == h) return &screens[i];
    return NULL;
}

/* ------------------------- Behind the icons ------------------------- */

static BOOL CALLBACK findLayer(HWND h, LPARAM p) {
    if (FindWindowExW(h, NULL, L"SHELLDLL_DefView", NULL)) {
        HWND w = FindWindowExW(NULL, h, L"WorkerW", NULL);
        if (w) *(HWND *)p = w;
    }
    return TRUE;
}

/* Windows has no official way to do this. There are two possible desktops:
 *   up to 23H2:   icons in one window, and behind it another one (WorkerW) that we join
 *   since 24H2:   icons and wallpaper are children of Progman; we go between them */
static int attachToDesktop(Screen *v) {
    HWND progman = FindWindowW(L"Progman", NULL), layer = NULL;
    DWORD_PTR x;
    if (!progman) return 0;
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0, SMTO_NORMAL, 1000, &x);
    SendMessageTimeoutW(progman, 0x052C, 0xD, 1, SMTO_NORMAL, 1000, &x);

    HWND icons = FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL);
    int raised = icons && (GetWindowLongPtrW(progman, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP);
    LONG_PTR e = GetWindowLongPtrW(v->window, GWL_STYLE);
    SetWindowLongPtrW(v->window, GWL_STYLE, (e & ~(LONG_PTR)WS_POPUP) | WS_CHILD);

    if (raised) layer = progman;
    else {
        EnumWindows(findLayer, (LPARAM)&layer);
        if (!layer && icons) layer = progman;  /* desktop not split yet */
    }
    if (!layer) return 0;
    SetParent(v->window, layer);
    if (GetAncestor(v->window, GA_PARENT) != layer) return 0;

    POINT o = {v->screen.left, v->screen.top};
    MapWindowPoints(NULL, layer, &o, 1);
    int w = v->screen.right - v->screen.left, h = v->screen.bottom - v->screen.top;
    SetWindowPos(v->window, layer == progman ? icons : HWND_TOP, o.x, o.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    if (raised) {
        HWND backdrop = FindWindowExW(progman, NULL, L"WorkerW", NULL);
        if (backdrop) SetWindowPos(backdrop, v->window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return 1;
}

static void removeViews(void) {
    for (int i = 0; i < nScreens; i++) {
        HWND h = screens[i].window, parent = h && IsWindow(h) ? GetAncestor(h, GA_PARENT) : NULL;
        viewFree(&screens[i].view);
        screens[i].window = NULL;
        if (h && IsWindow(h)) DestroyWindow(h);
        if (parent && !windowed) RedrawWindow(parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    nScreens = 0;
    forgetGlyphs();
}

static BOOL CALLBACK addMonitor(HMONITOR m, HDC dc, LPRECT r, LPARAM p) {
    MONITORINFO mi = {0};
    mi.cbSize = sizeof mi;
    (void)dc; (void)r; (void)p;
    if (nScreens < MAX_VIEWS && GetMonitorInfoW(m, &mi) && (allMonitors || (mi.dwFlags & MONITORINFOF_PRIMARY))) {
        Screen *v = &screens[nScreens++];
        memset(v, 0, sizeof *v);
        v->monitor = m;
        v->screen = mi.rcMonitor;
    }
    return TRUE;
}

static int createViews(void) {
    HINSTANCE self = GetModuleHandleW(NULL);
    removeViews();
    if (brush) DeleteObject(brush);
    brush = CreateSolidBrush(toRef(*wallpaper->color));

    if (windowed) {
        nScreens = 1;
        memset(screens, 0, sizeof *screens);
        screens->window = CreateWindowExW(0, L"AsciiDeskWallpaper", APP_NAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 700, NULL, NULL, self, NULL);
        return screens->window && prepareScreen(screens);
    }
    EnumDisplayMonitors(NULL, NULL, addMonitor, 0);
    for (int i = 0; i < nScreens; i++) {
        Screen *v = &screens[i];
        /* Since 24H2, Windows only composes windows with WS_EX_LAYERED here */
        v->window = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"AsciiDeskWallpaper", APP_NAME, WS_POPUP,
                                     v->screen.left, v->screen.top, 1, 1, NULL, NULL, self, NULL);
        if (!v->window) { removeViews(); return 0; }
        SetLayeredWindowAttributes(v->window, 0, 255, LWA_ALPHA);
        if (!attachToDesktop(v) || !prepareScreen(v)) { removeViews(); return 0; }
        InvalidateRect(v->window, NULL, FALSE);
    }
    return nScreens > 0;
}

/* The desktop may take a while to be ready when Windows starts: retry for a minute */
static void showWallpaper(void) {
    if (createViews()) { retries = 0; KillTimer(control, 1); return; }
    if (++retries <= 60) { SetTimer(control, 1, 1000, NULL); return; }
    KillTimer(control, 1);
    retries = 0;
    MessageBoxW(NULL, L"AsciiDesk could not place itself behind the desktop icons.\n\n"
                      L"Try: asciidesk.exe --window", APP_NAME, MB_ICONWARNING);
    DestroyWindow(control);
}

static void reload(void) {
    readSettings();
    if (windowed) {                     /* same window, new contents */
        DeleteObject(brush);
        brush = CreateSolidBrush(toRef(*wallpaper->color));
        forgetGlyphs();
        prepareScreen(screens);
        InvalidateRect(screens->window, NULL, FALSE);
    }
    else showWallpaper();
}

/* -------------------------------- Pausing -------------------------------- */

/* Is any window covering the whole monitor (maximized or full screen)? */
static BOOL CALLBACK checkCovered(HWND h, LPARAM p) {
    (void)p;
    RECT r;
    DWORD cloaked = 0;
    wchar_t className[32];
    if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) return TRUE;  /* floating overlays */
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked || !GetWindowRect(h, &r)) return TRUE;  /* another virtual desktop */
    GetClassNameW(h, className, 32);
    if (!wcscmp(className, L"Progman") || !wcscmp(className, L"WorkerW") || !wcscmp(className, L"Shell_TrayWnd")) return TRUE;
    for (int i = 0; i < nScreens; i++) {
        MONITORINFO mi = {0};
        mi.cbSize = sizeof mi;
        if (screens[i].covered || !GetMonitorInfoW(screens[i].monitor, &mi)) continue;
        RECT t = mi.rcWork;
        if (r.left <= t.left && r.top <= t.top && r.right >= t.right && r.bottom >= t.bottom) screens[i].covered = 1;
    }
    return TRUE;
}

/* Returns whether any monitor needs drawing */
static int isVisible(void) {
    SYSTEM_POWER_STATUS s;
    int any = 0;
    if (paused || locked || !nScreens) return 0;
    if (windowed) return !IsIconic(screens->window);
    if (pauseOnBattery && GetSystemPowerStatus(&s) && s.ACLineStatus == 0) return 0;
    for (int i = 0; i < nScreens; i++) screens[i].covered = 0;
    EnumWindows(checkCovered, 0);
    for (int i = 0; i < nScreens; i++) any |= !screens[i].covered;
    return any;
}

/* ------------------------------ Tray icon and menu ------------------------------ */

static void trayIcon(DWORD what) {
    NOTIFYICONDATAW n = {0};
    n.cbSize = sizeof n;
    n.hWnd = control;
    n.uID = 1;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
    wcscpy(n.szTip, paused ? L"AsciiDesk (paused)" : APP_NAME);
    Shell_NotifyIconW(what, &n);
}

static int startsWithWindows(void) {
    return RegGetValueW(HKEY_CURRENT_USER, KEY_RUN, L"AsciiDesk", RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static void toggleStartup(void) {
    wchar_t r[MAX_PATH], v[MAX_PATH + 4];
    if (startsWithWindows()) { RegDeleteKeyValueW(HKEY_CURRENT_USER, KEY_RUN, L"AsciiDesk"); return; }
    GetModuleFileNameW(NULL, r, MAX_PATH);
    int n = swprintf(v, MAX_PATH + 4, L"\"%ls\"", r);
    if (n <= 0) return;
    RegSetKeyValueW(HKEY_CURRENT_USER, KEY_RUN, L"AsciiDesk", REG_SZ, v, (DWORD)(n + 1) * sizeof(wchar_t));
    RegDeleteKeyValueW(HKEY_CURRENT_USER, KEY_RUN, L"DonutASCII");  /* the first version, with only the donut */
}

static void menu(void) {
    POINT p;
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < N_WALLPAPERS; i++)
        AppendMenuW(m, MF_STRING | (WALLPAPERS[i] == wallpaper ? MF_CHECKED : 0), M_WALLPAPER + i, WALLPAPERS[i]->name);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_PAUSE, paused ? L"Resume" : L"Pause");
    HMENU languages = CreatePopupMenu();
    for (int i = 0; languageName(i); i++)
        AppendMenuW(languages, MF_STRING | (i == languageChosen() ? MF_CHECKED : 0), M_LANGUAGE + i, languageName(i));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)languages, L"Wallpaper language");
    AppendMenuW(m, MF_STRING, M_SETTINGS, L"Settings...");
    AppendMenuW(m, MF_STRING, M_DIAGNOSTICS, L"Sensor diagnostics...");
    AppendMenuW(m, MF_STRING | (startsWithWindows() ? MF_CHECKED : 0), M_STARTUP, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_QUIT, L"Quit");
    GetCursorPos(&p);
    SetForegroundWindow(control);       /* otherwise the menu does not close when clicking elsewhere */
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, control, NULL);
    PostMessageW(control, WM_NULL, 0, 0);
    DestroyMenu(m);
}

static LRESULT CALLBACK procControl(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == taskbarMsg && taskbarMsg) {  /* Explorer has restarted */
        trayIcon(NIM_ADD);
        showWallpaper();
        return 0;
    }
    switch (m) {
    case WM_TRAY:
        if (l == WM_RBUTTONUP || l == WM_LBUTTONUP) menu();
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) >= M_WALLPAPER && LOWORD(w) < M_WALLPAPER + N_WALLPAPERS) {
            removeViews();              /* before switching: free what the current wallpaper owns */
            wallpaper = WALLPAPERS[LOWORD(w) - M_WALLPAPER];
            saveWallpaper();
            showWallpaper();
            return 0;
        }
        if (LOWORD(w) >= M_LANGUAGE && languageName(LOWORD(w) - M_LANGUAGE)) {
            char id[16];
            toUtf8(id, sizeof id, languageId(LOWORD(w) - M_LANGUAGE));
            if (writeGeneral("language", id)) { settingsChanged(); reload(); }
            else MessageBoxW(NULL, L"The language could not be saved in asciidesk.ini.", APP_NAME, MB_ICONWARNING);
            return 0;
        }
        switch (LOWORD(w)) {
        case M_PAUSE: paused = !paused; trayIcon(NIM_MODIFY); break;
        case M_SETTINGS: { wchar_t r[MAX_PATH + 16]; settingsCreate(); iniPath(r); ShellExecuteW(NULL, L"open", L"notepad.exe", r, NULL, SW_SHOWNORMAL); break; }
        case M_RELOAD: reload(); break;
        case M_DIAGNOSTICS: runDiagnostics(); break;
        case M_STARTUP: toggleStartup(); break;
        case M_QUIT: DestroyWindow(h); break;
        }
        return 0;
    case WM_TIMER: showWallpaper(); return 0;
    case WM_DISPLAYCHANGE: SetTimer(h, 1, 700, NULL); return 0;  /* resolution or monitors changed */
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_LOCK) locked = 1;
        if (w == WTS_SESSION_UNLOCK) locked = 0;
        return 0;
    case WM_DESTROY:
        removeViews();
        trayIcon(NIM_DELETE);
        WTSUnRegisterSessionNotification(h);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK procWallpaper(HWND h, UINT m, WPARAM w, LPARAM l) {
    Screen *v = screenOf(h);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (v) repaint(v, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE:
        if (windowed && v && w != SIZE_MINIMIZED) { prepareScreen(v); InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_DESTROY:
        if (windowed && v) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* -------------------------------- Main loop -------------------------------- */

static int mainLoop(void) {
    HANDLE t = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!t) t = CreateWaitableTimerW(NULL, FALSE, NULL);
    double nextCheck = 0, spentTotal = 0;
    int visible = 1, measured = 0;
    paceReset(seconds());
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { CloseHandle(t); return (int)m.wParam; }
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        double now = seconds(), wait;
        if (now >= nextCheck) {
            if (settingsChanged()) reload();  /* saving the .ini is enough */
            visible = isVisible();
            nextCheck = now + 0.5;
        }
        if (paused || locked) visible = 0;
        if (!visible) {
            paceReset(now);
            wait = 0.5;                 /* asleep: only checks whether it becomes visible again */
        } else {
            float dt;
            if (paceDue(now, &dt)) {
                for (int i = 0; i < nScreens; i++) if (!screens[i].covered) drawScreen(&screens[i], dt);
                spentTotal += seconds() - now;
                if (windowed && ++measured >= (int)*wallpaper->fps * 2) {
                    wchar_t s[96];
                    swprintf(s, 96, L"%ls: %.2f ms per frame", wallpaper->name, spentTotal * 1000 / measured);
                    SetWindowTextW(screens->window, s);
                    spentTotal = measured = 0;
                }
            }
            wait = paceWait(seconds());
        }
        if (wait > 0) {
            LARGE_INTEGER d;
            d.QuadPart = -(LONGLONG)(wait * 1e7);
            SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE);
            MsgWaitForMultipleObjects(1, &t, FALSE, INFINITE, QS_ALLINPUT);
        }
    }
}

/* ------------------- Coming from the versions called fondos.exe ------------------- */

static void adoptOldIni(void) {
    wchar_t now[MAX_PATH + 16], old[MAX_PATH + 16];
    iniPath(now);
    wcscpy(old, now);
    wcscpy(wcsrchr(old, L'\\') + 1, L"fondos.ini");
    CopyFileW(old, now, TRUE);          /* does nothing if there is no old file or the new one exists */
}

static void adoptOldStartup(void) {
    if (RegGetValueW(HKEY_CURRENT_USER, KEY_RUN, L"FondosASCII", RRF_RT_REG_SZ, NULL, NULL, NULL) != ERROR_SUCCESS) return;
    RegDeleteKeyValueW(HKEY_CURRENT_USER, KEY_RUN, L"FondosASCII");
    if (!startsWithWindows()) toggleStartup();
}

/* Otherwise there would be two wallpapers, one on top of the other */
static void quitOldVersion(void) {
    HWND old = FindWindowW(L"FondosControl", NULL);
    if (old) PostMessageW(old, WM_COMMAND, 5, 0);
    for (int i = 0; i < 30 && old && IsWindow(old); i++) Sleep(100);
}

int WINAPI wWinMain(HINSTANCE self, HINSTANCE x, PWSTR args, int showMode) {
    (void)x; (void)showMode;
    windowed = args && (wcsstr(args, L"--window") || wcsstr(args, L"--ventana"));
    demo = args && wcsstr(args, L"--demo") != NULL;
    HANDLE single = CreateMutexW(NULL, FALSE, windowed ? L"AsciiDeskWindow" : L"AsciiDeskWallpaper");
    if (single && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(NULL, L"AsciiDesk is already running: look for its icon next to the clock.", APP_NAME, MB_ICONINFORMATION);
        return 0;
    }
    if (!windowed) quitOldVersion();
    adoptOldIni();
    settingsChanged();
    readSettings();
    wallpaper = savedWallpaper();
    if (!wallpaper) wallpaper = WALLPAPERS[0];
    for (const wchar_t *a = args ? args : L""; *a; ) {  /* wallpaper named on the command line */
        wchar_t id[32];
        size_t n = wcscspn(a, L" \t");
        if (n && n < 32) {
            wcsncpy(id, a, n);
            id[n] = 0;
            if (wallpaperNamed(id)) wallpaper = wallpaperNamed(id);
        }
        a += n + wcsspn(a + n, L" \t");
    }
    if (!windowed) { saveWallpaper(); adoptOldStartup(); }

    WNDCLASSW c = {0};
    c.hInstance = self;
    c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    c.hIcon = LoadIconW(self, MAKEINTRESOURCEW(1));
    c.lpfnWndProc = procWallpaper;
    c.lpszClassName = L"AsciiDeskWallpaper";
    RegisterClassW(&c);
    c.lpfnWndProc = procControl;
    c.lpszClassName = L"AsciiDeskControl";
    RegisterClassW(&c);

    if (windowed) {
        if (!createViews()) return 1;
    } else {
        taskbarMsg = RegisterWindowMessageW(L"TaskbarCreated");
        control = CreateWindowExW(WS_EX_TOOLWINDOW, L"AsciiDeskControl", APP_NAME, WS_POPUP, 0, 0, 0, 0, NULL, NULL, self, NULL);
        if (!control) return 1;
        WTSRegisterSessionNotification(control, NOTIFY_FOR_THIS_SESSION);
        trayIcon(NIM_ADD);
        showWallpaper();
    }
    int r = mainLoop();
    if (single) CloseHandle(single);
    return r;
}
