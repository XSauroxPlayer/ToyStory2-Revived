/* Shows the game's 16-bit picture scaled into its window (borderless full screen or a normal window) and
   maps the mouse between the real window and the game's virtual screen (the display mode it set). */
#include "dd.h"
#include "present.h"
#include "game.h"
#include "gpu.h"
#include <stdlib.h>

static struct {
    BOOL windowed;
    BOOL smooth;
    BOOL integer_scale;
    BOOL capture_mouse;         /* honor the game's ClipCursor and exclusive mouse */
    int render_scale;           /* 3D at this many times the game's resolution; 0 = fit the screen */
    BOOL topmost;               /* the game window stays above the others */
    BOOL widescreen;            /* Hor+: the 3D fills a window wider than 4:3, the 2D stays in the 4:3 middle */
} cfg = { FALSE, FALSE, TRUE, TRUE, 0, TRUE, TRUE };

static HWND g_hwnd;
static int g_vw = 640, g_vh = 480;      /* virtual screen = the game's display mode */
static RECT g_dst;                      /* picture rect in client coordinates */
static BOOL g_placing;                  /* we are moving the window ourselves */
static DWORD g_last_pump;               /* last time the game's thread read its messages */

static BOOL (WINAPI *real_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);
static BOOL (WINAPI *real_MoveWindow)(HWND, int, int, int, int, BOOL);
static LONG (WINAPI *real_SetWindowLongA)(HWND, int, LONG);
static BOOL (WINAPI *real_ShowWindow)(HWND, int);
static WNDPROC g_game_proc;             /* the game's window procedure, under ours */
static LRESULT CALLBACK window_proc(HWND, UINT, WPARAM, LPARAM);
static BOOL (WINAPI *real_GetCursorPos)(POINT *);
static BOOL (WINAPI *real_ClipCursor)(const RECT *);
static BOOL (WINAPI *real_ScreenToClient)(HWND, POINT *);
static BOOL (WINAPI *real_ClientToScreen)(HWND, POINT *);
static BOOL (WINAPI *real_PeekMessageA)(MSG *, HWND, UINT, UINT, UINT);

void present_config(const char *ini)
{
    char buf[32];
    GetPrivateProfileStringA("display", "mode", "fullscreen", buf, sizeof buf, ini);
    cfg.windowed = !lstrcmpiA(buf, "window") || !lstrcmpiA(buf, "windowed");
    GetPrivateProfileStringA("display", "filter", "sharp", buf, sizeof buf, ini);
    cfg.smooth = !lstrcmpiA(buf, "smooth");
    cfg.integer_scale = GetPrivateProfileIntA("display", "integer_scale", 0, ini) != 0;
    cfg.render_scale = GetPrivateProfileIntA("display", "render_scale", 0, ini);
    cfg.topmost = GetPrivateProfileIntA("display", "topmost", 1, ini) != 0;
    cfg.widescreen = GetPrivateProfileIntA("display", "widescreen", 1, ini) != 0;
    GetPrivateProfileStringA("display", "renderer", "gpu", buf, sizeof buf, ini);
    g_gpu = lstrcmpiA(buf, "cpu") != 0;
    g_fill_cracks = GetPrivateProfileIntA("display", "fill_cracks", 1, ini) != 0;
    g_max_fps = GetPrivateProfileIntA("display", "max_fps", 60, ini);
    GetPrivateProfileStringA("mouse", "capture", "auto", buf, sizeof buf, ini);
    cfg.capture_mouse = !lstrcmpiA(buf, "auto") ? !cfg.windowed : !lstrcmpiA(buf, "on") || !lstrcmpiA(buf, "1");
    log_line("display: %s%s, %s, filter %s, integer scale %d, render scale %d (0 = fit), widescreen %d, mouse capture %d",
             cfg.windowed ? "window" : "fullscreen", cfg.topmost ? " on top" : "", g_gpu ? "GPU" : "CPU", cfg.smooth ? "smooth" : "sharp",
             cfg.integer_scale, cfg.render_scale, cfg.widescreen, cfg.capture_mouse);
}

BOOL present_capture_mouse(void) { return cfg.capture_mouse; }

/* Widescreen (Hor+): a GPU picture of the screen's size, drawn k times larger, gets this many extra columns on each
   side so that it has the window's shape (up to three times as wide as 4:3). 0: none. */
int present_wide_pad(const Surface *s, int k)
{
    if (!cfg.widescreen || !g_hwnd || s->w != g_vw || s->h != g_vh) return 0;
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return 0;
    int w = MulDiv(rc.right, s->h * k, rc.bottom); /* the window's shape at the picture's height */
    int pad = min(max(0, (w - s->w * k) / 2), s->w * k);
    game_wide_cull((float)(s->w * k + 2 * pad) / (s->w * k));
    return pad;
}

/* ---- geometry ---- */

static void fit_picture(void)
{
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    int aw = rc.right, ah = rc.bottom, w, h;
    int k = min(aw / g_vw, ah / g_vh);
    if (cfg.integer_scale && k >= 1) {
        w = g_vw * k;
        h = g_vh * k;
    } else if (aw * g_vh > ah * g_vw) {
        h = ah;
        w = ah * g_vw / g_vh;
    } else {
        w = aw;
        h = aw * g_vh / g_vw;
    }
    SetRect(&g_dst, (aw - w) / 2, (ah - h) / 2, (aw - w) / 2 + w, (ah - h) / 2 + h);
}

static void place_window(void)
{
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    g_placing = TRUE;
    if (cfg.windowed) {
        RECT work = mi.rcWork;
        int k = max(1, min((work.right - work.left) * 9 / 10 / g_vw, (work.bottom - work.top) * 9 / 10 / g_vh));
        RECT r = { 0, 0, g_vw * k, g_vh * k };
        DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
        SetWindowLongA(g_hwnd, GWL_STYLE, style);
        AdjustWindowRect(&r, style, FALSE);
        int w = r.right - r.left, h = r.bottom - r.top;
        real_SetWindowPos(g_hwnd, cfg.topmost ? HWND_TOPMOST : HWND_NOTOPMOST, work.left + ((work.right - work.left) - w) / 2,
                          work.top + ((work.bottom - work.top) - h) / 2, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        RECT m = mi.rcMonitor;
        SetWindowLongA(g_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        real_SetWindowPos(g_hwnd, cfg.topmost ? HWND_TOPMOST : HWND_NOTOPMOST, m.left, m.top, m.right - m.left, m.bottom - m.top,
                          SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    g_placing = FALSE;
    fit_picture();
    InvalidateRect(g_hwnd, NULL, TRUE);
}

/* debug log: who moves or resizes the game window */
static LRESULT CALLBACK trace_window(int code, WPARAM wp, LPARAM lp)
{
    const CWPSTRUCT *m = (const CWPSTRUCT *)lp;
    if (code == HC_ACTION && m->hwnd == g_hwnd) {
        if (m->message == WM_WINDOWPOSCHANGING || m->message == WM_WINDOWPOSCHANGED) {
            const WINDOWPOS *p = (const WINDOWPOS *)m->lParam;
            log_line("window %s %d,%d %dx%d flags 0x%x", m->message == WM_WINDOWPOSCHANGING ? "pos changing" : "pos changed",
                     p->x, p->y, p->cx, p->cy, p->flags);
            if (m->message == WM_WINDOWPOSCHANGING) {
                void *frames[24];
                USHORT n = RtlCaptureStackBackTrace(0, 24, frames, NULL);
                char line[1024] = "", name[64];
                for (USHORT i = 0; i < n; i++) {
                    HMODULE mod;
                    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                            frames[i], &mod) || !GetModuleFileNameA(mod, name, sizeof name)) continue;
                    const char *base = strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name;
                    char one[96];
                    wsprintfA(one, " %s+%lx", base, (unsigned long)((BYTE *)frames[i] - (BYTE *)mod));
                    if (lstrlenA(line) + lstrlenA(one) < sizeof line) lstrcatA(line, one);
                }
                log_line("  from%s", line);
            }
        } else if (m->message == WM_DPICHANGED || m->message == WM_DISPLAYCHANGE || m->message == WM_SIZE ||
                   m->message == WM_ACTIVATE || m->message == WM_ACTIVATEAPP || m->message == WM_SETFOCUS ||
                   m->message == WM_KILLFOCUS) {
            log_line("window message 0x%x wp 0x%lx lp 0x%lx", m->message, (unsigned long)m->wParam, (unsigned long)m->lParam);
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

void present_set_mode(HWND hwnd, int w, int h)
{
    static HHOOK trace;
    if (!trace && g_log_level >= 2) trace = SetWindowsHookExA(WH_CALLWNDPROC, trace_window, NULL, GetCurrentThreadId());
    if (hwnd) g_hwnd = hwnd;
    if (g_hwnd && !g_game_proc)
        g_game_proc = (WNDPROC)SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, (LONG_PTR)window_proc);
    g_vw = w;
    g_vh = h;
    if (g_hwnd) place_window();
    /* the 3D at the shown size or above: the GPU averages it down to the screen (1024x768 on 1440 lines: drawn at
       2048x1536) */
    int shown = g_hwnd ? g_dst.right - g_dst.left : g_vw;
    int fit = g_gpu ? (shown + g_vw - 1) / g_vw : shown / g_vw;
    g_render_scale = max(1, min(g_gpu ? 8 : 4, cfg.render_scale > 0 ? cfg.render_scale : fit));
    log_debug("mode %dx%d: 3D drawn at %dx%d", w, h, w * g_render_scale, h * g_render_scale);
}

/* client point of the game window -> virtual screen point */
static POINT to_virtual(POINT c)
{
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    POINT v = { 0, 0 };
    if (dw > 0 && dh > 0) {
        v.x = MulDiv(c.x - g_dst.left, g_vw, dw);
        v.y = MulDiv(c.y - g_dst.top, g_vh, dh);
    }
    v.x = max(0, min(g_vw - 1, v.x));
    v.y = max(0, min(g_vh - 1, v.y));
    return v;
}

/* ---- frames ---- */

/* Tests: with TS2_SHOTS=n in the environment, every n seconds (0.1 and up) the shown frame is saved as
   shots\<ms>.bmp next to the game, so tests can see the game even when its window is covered; TS2_SHOTS_FROM=s
   starts them s seconds after the start. */
BOOL present_shot_due(void)
{
    static DWORD every, next;
    if (!every) {
        char v[16];
        every = GetEnvironmentVariableA("TS2_SHOTS", v, sizeof v) ? max(100, (DWORD)(atof(v) * 1000)) : MAXDWORD;
        next = GetTickCount() + every;
        if (GetEnvironmentVariableA("TS2_SHOTS_FROM", v, sizeof v)) next = GetTickCount() + (DWORD)(atof(v) * 1000);
    }
    if (every == MAXDWORD || GetTickCount() < next) return FALSE;
    next += every;
    return TRUE;
}

void present_save_shot(const WORD *px, int w, int h)
{
    char path[MAX_PATH];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    lstrcpyA(strrchr(path, '\\') + 1, "shots");
    CreateDirectoryA(path, NULL);
    wsprintfA(path + lstrlenA(path), "\\%06lu.bmp", log_ms());
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    int row = (w * 3 + 3) & ~3;
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof(BITMAPINFOHEADER) + row * h, 0, 0, sizeof fh + sizeof(BITMAPINFOHEADER) };
    BITMAPINFOHEADER ih = { sizeof ih, w, -h, 1, 24, BI_RGB };
    BYTE *line = calloc(1, row);
    DWORD n;
    WriteFile(f, &fh, sizeof fh, &n, NULL);
    WriteFile(f, &ih, sizeof ih, &n, NULL);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            WORD p = px[y * w + x];
            line[x * 3] = (BYTE)((p & 31) << 3);
            line[x * 3 + 1] = (BYTE)(((p >> 5) & 63) << 2);
            line[x * 3 + 2] = (BYTE)((p >> 11) << 3);
        }
        WriteFile(f, line, row, &n, NULL);
    }
    free(line);
    CloseHandle(f);
}

/* With capture on, the cursor stays inside the picture while the game is in front. The game's exclusive
   DirectInput mouse would do it too, but on Windows 11 it freezes the cursor the game reads its position from. */
static void confine_cursor(void)
{
    static BOOL clipped;
    if (!cfg.capture_mouse) return;
    if (GetForegroundWindow() != g_hwnd || IsIconic(g_hwnd)) {
        if (clipped) real_ClipCursor(NULL);
        clipped = FALSE;
        return;
    }
    POINT a = { g_dst.left, g_dst.top }, b = { g_dst.right, g_dst.bottom };
    real_ClientToScreen(g_hwnd, &a);
    real_ClientToScreen(g_hwnd, &b);
    RECT want = { a.x, a.y, b.x, b.y }, now;
    GetClipCursor(&now);
    if (!clipped || !EqualRect(&want, &now)) real_ClipCursor(&want);
    clipped = TRUE;
}

void present_frame(Surface *front)
{
    g_stat_frames++;
    /* A game screen that loops on Flip without reading messages: after 5 s Windows takes
       the window for hung and may end the process (exit code 0xCFFFFFFF). Peeking without removing anything keeps
       it responsive; the game's own messages stay queued for it. */
    if (GetTickCount() - g_last_pump > 250) {
        MSG m;
        PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE);
        g_last_pump = GetTickCount();
    }
    /* Alt+F4 in the pause menu destroys the window, but the game never reads the WM_QUIT that follows: it went on
       drawing without a window, on the CPU. A game that keeps presenting for a second without its window ends. */
    static DWORD gone_since, close_at = 1;
    if (close_at == 1) { /* tests: TS2_TEST_CLOSE_AT=s destroys the window after s seconds, as Alt+F4 does */
        char buf[16];
        close_at = GetEnvironmentVariableA("TS2_TEST_CLOSE_AT", buf, sizeof buf) ? GetTickCount() + atoi(buf) * 1000 : 0;
    }
    if (close_at && g_hwnd && (LONG)(GetTickCount() - close_at) > 0) {
        close_at = 0;
        DestroyWindow(g_hwnd);
    }
    if (g_hwnd && !IsWindow(g_hwnd)) {
        if (!gone_since) gone_since = GetTickCount();
        else if (GetTickCount() - gone_since > 1000) {
            log_line("the game window was closed: ending the game");
            ExitProcess(0);
        }
        return;
    }
    gone_since = 0;
    if (!g_hwnd || !front->buf.bits) return;
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    static RECT last_client;
    if (!EqualRect(&rc, &last_client)) {
        last_client = rc;
        fit_picture();
    }
    confine_cursor();
    RECT dst = g_dst;
    if (g_gpu && gpu_present(front, g_hwnd, &dst, cfg.smooth)) return;
    if (front->buf.gpu_live) gpu_to_cpu(front);
    BOOL hi = front->buf.hi_live;
    int sw = hi ? front->w * front->buf.hi_k : front->w, sh = hi ? front->h * front->buf.hi_k : front->h;
    const void *bits = hi ? (const void *)front->buf.hi : front->buf.bits;
    if ((hi || front->pitch == front->w * 2) && present_shot_due()) present_save_shot(bits, sw, sh);
    struct { BITMAPINFOHEADER h; DWORD masks[3]; } bi = { { sizeof bi.h, sw, -sh, 1, 16, BI_BITFIELDS } };
    bi.masks[0] = 0xF800;
    bi.masks[1] = 0x07E0;
    bi.masks[2] = 0x001F;
    HDC dc = GetDC(g_hwnd);
    HBRUSH black = GetStockObject(BLACK_BRUSH);
    RECT bars[4] = {
        { 0, 0, rc.right, dst.top }, { 0, dst.bottom, rc.right, rc.bottom },
        { 0, dst.top, dst.left, dst.bottom }, { dst.right, dst.top, rc.right, dst.bottom },
    };
    for (int i = 0; i < 4; i++) if (!IsRectEmpty(&bars[i])) FillRect(dc, &bars[i], black);
    SetStretchBltMode(dc, cfg.smooth ? HALFTONE : COLORONCOLOR);
    if (cfg.smooth) SetBrushOrgEx(dc, 0, 0, NULL);
    StretchDIBits(dc, dst.left, dst.top, dst.right - dst.left, dst.bottom - dst.top, 0, 0, sw, sh, bits,
                  (BITMAPINFO *)&bi, DIB_RGB_COLORS, SRCCOPY);
    ReleaseDC(g_hwnd, dc);
}

/* ---- hooks on the game's user32 imports ---- */

static BOOL is_game(HWND h) { return g_hwnd && h == g_hwnd; }

static BOOL WINAPI my_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    if (is_game(h) && !g_placing) {
        log_debug("game SetWindowPos %d,%d %dx%d flags 0x%x: keeping our placement", x, y, cx, cy, flags);
        return TRUE;
    }
    return real_SetWindowPos(h, after, x, y, cx, cy, flags);
}

static BOOL WINAPI my_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL repaint)
{
    if (is_game(h) && !g_placing) {
        log_debug("game MoveWindow %d,%d %dx%d: keeping our placement", x, y, cx, cy);
        return TRUE;
    }
    return real_MoveWindow(h, x, y, cx, cy, repaint);
}

/* the window's frame is ours too (a popup in fullscreen, a normal window in window mode) */
static LONG WINAPI my_SetWindowLongA(HWND h, int index, LONG value)
{
    if (is_game(h) && !g_placing && (index == GWL_STYLE || index == GWL_EXSTYLE)) {
        log_debug("game SetWindowLong %d 0x%lx: keeping our window style", index, value);
        return GetWindowLongA(h, index);
    }
    return real_SetWindowLongA(h, index, value);
}

/* The game maximizes its window when it gets the focus and minimizes it when it loses it. Maximized, its window
   took the display mode's size (640x480 in the top left corner, see window_proc): it is restored to our placement
   instead. In window mode it is not minimized either. */
static BOOL WINAPI my_ShowWindow(HWND h, int cmd)
{
    if (is_game(h)) {
        BOOL minimize = cmd == SW_SHOWMINIMIZED || cmd == SW_MINIMIZE || cmd == SW_SHOWMINNOACTIVE || cmd == SW_FORCEMINIMIZE;
        if (cfg.windowed && minimize) {
            log_debug("game ShowWindow %d: not minimized in window mode", cmd);
            return IsWindowVisible(h);
        }
        if (cmd == SW_MAXIMIZE) cmd = SW_RESTORE;
    }
    return real_ShowWindow(h, cmd);
}

/* The game limits its window to the display mode's size (WM_GETMINMAXINFO): ours is the screen or larger */
static LRESULT CALLBACK window_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_GETMINMAXINFO) return DefWindowProcA(h, msg, wp, lp);
    return CallWindowProcA(g_game_proc, h, msg, wp, lp);
}

/* The game believes its window is the whole screen at the display mode size: screen == client == virtual. */
static BOOL WINAPI my_GetCursorPos(POINT *p)
{
    if (g_hwnd && input_test_cursor(p)) return TRUE;
    if (!real_GetCursorPos(p)) return FALSE;
    if (g_hwnd) {
        real_ScreenToClient(g_hwnd, p);
        *p = to_virtual(*p);
    }
    return TRUE;
}

static BOOL WINAPI my_ScreenToClient(HWND h, POINT *p) { return is_game(h) ? TRUE : real_ScreenToClient(h, p); }
static BOOL WINAPI my_ClientToScreen(HWND h, POINT *p) { return is_game(h) ? TRUE : real_ClientToScreen(h, p); }

static BOOL WINAPI my_ClipCursor(const RECT *r)
{
    if (!cfg.capture_mouse) return TRUE;
    if (!r || !g_hwnd) return real_ClipCursor(r);
    /* clip to the picture: the virtual rect scaled into the window */
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    RECT s = { g_dst.left + MulDiv(r->left, dw, g_vw), g_dst.top + MulDiv(r->top, dh, g_vh),
               g_dst.left + MulDiv(r->right + 1, dw, g_vw), g_dst.top + MulDiv(r->bottom + 1, dh, g_vh) };
    POINT a = { s.left, s.top }, b = { s.right, s.bottom };
    real_ClientToScreen(g_hwnd, &a);
    real_ClientToScreen(g_hwnd, &b);
    RECT out = { a.x, a.y, b.x, b.y };
    return real_ClipCursor(&out);
}

static BOOL WINAPI my_PeekMessageA(MSG *m, HWND h, UINT mn, UINT mx, UINT rm)
{
    g_last_pump = GetTickCount();
    BOOL r = real_PeekMessageA(m, h, mn, mx, rm);
    if (g_hwnd) confine_cursor();
    if (r && is_game(m->hwnd) && m->message >= WM_MOUSEFIRST && m->message <= WM_MOUSELAST && m->message != WM_MOUSEWHEEL) {
        POINT c = { (short)LOWORD(m->lParam), (short)HIWORD(m->lParam) }, v;
        if (!input_test_cursor(&v)) v = to_virtual(c);
        m->lParam = MAKELPARAM(v.x, v.y);
        m->pt = v;
    }
    return r;
}

void present_install_hooks(HMODULE exe)
{
    hook_iat(exe, "user32.dll", "SetWindowPos", my_SetWindowPos, (void **)&real_SetWindowPos);
    hook_iat(exe, "user32.dll", "MoveWindow", my_MoveWindow, (void **)&real_MoveWindow);
    hook_iat(exe, "user32.dll", "SetWindowLongA", my_SetWindowLongA, (void **)&real_SetWindowLongA);
    hook_iat(exe, "user32.dll", "ShowWindow", my_ShowWindow, (void **)&real_ShowWindow);
    hook_iat(exe, "user32.dll", "GetCursorPos", my_GetCursorPos, (void **)&real_GetCursorPos);
    hook_iat(exe, "user32.dll", "ClipCursor", my_ClipCursor, (void **)&real_ClipCursor);
    hook_iat(exe, "user32.dll", "ScreenToClient", my_ScreenToClient, (void **)&real_ScreenToClient);
    hook_iat(exe, "user32.dll", "ClientToScreen", my_ClientToScreen, (void **)&real_ClientToScreen);
    hook_iat(exe, "user32.dll", "PeekMessageA", my_PeekMessageA, (void **)&real_PeekMessageA);
    /* functions we need even if the exe does not import them */
    HMODULE u = GetModuleHandleA("user32.dll");
    if (!real_SetWindowPos) real_SetWindowPos = (void *)GetProcAddress(u, "SetWindowPos");
    if (!real_GetCursorPos) real_GetCursorPos = (void *)GetProcAddress(u, "GetCursorPos");
    if (!real_ClipCursor) real_ClipCursor = (void *)GetProcAddress(u, "ClipCursor");
    if (!real_ScreenToClient) real_ScreenToClient = (void *)GetProcAddress(u, "ScreenToClient");
    if (!real_ClientToScreen) real_ClientToScreen = (void *)GetProcAddress(u, "ClientToScreen");
    if (!real_PeekMessageA) real_PeekMessageA = (void *)GetProcAddress(u, "PeekMessageA");
}
