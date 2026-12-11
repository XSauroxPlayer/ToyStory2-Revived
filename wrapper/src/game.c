/* Toy Story 2: what the port changes in the game, without touching the executables on disk.

   - Builds: toy2_en.exe (1999-10, English) and toy2_it.exe (2000-02, Italian), recognized by the PE time stamp. The
     language of the data follows the executable.
   - Install: the game reads HKLM\Software\TravellersTalesToyStory2 (values "path", the installed data folder, and
     "cdpath", the CD's game folder) and then opens cdpath + "validate.tta". The registry functions it imports answer
     from here, nothing is read from or written to the real registry: path = "?:\data\", cdpath = "?:\data\cd\".
   - "?:\" is our virtual game folder: the file functions the game imports resolve it.
       ?:\data\X  -> <game>\save\<lang>\X when written or already saved there,
                     else <game>\data\<lang>\X, else <game>\data\common\X
     A bare file name (the saved games Toy2NN.sav, the settings toy2.cfg, the error log toy2.err: the game opens them
     in the current folder) goes the same way, so the settings start from the disc's toy2.cfg.
   - FMV: the game converts the path with MultiByteToWideChar and gives it to IAMMultiMediaStream::OpenFile.
*/
#include "dd.h"
#include "game.h"
#include "present.h"
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>

static char g_dir[MAX_PATH];            /* the game folder */
static const char *g_lang = "en";
static const char VROOT[] = "?:";
static BOOL g_allow32;

static HANDLE (WINAPI *real_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static BOOL (WINAPI *real_DeleteFileA)(LPCSTR);
static HMMIO (WINAPI *real_mmioOpenA)(LPSTR, LPMMIOINFO, DWORD);
static int (WINAPI *real_MultiByteToWideChar)(UINT, DWORD, LPCCH, int, LPWSTR, int);
static void (WINAPI *real_OutputDebugStringA)(LPCSTR);
static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static LSTATUS (WINAPI *real_RegOpenKeyExA)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
static LSTATUS (WINAPI *real_RegQueryValueExA)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
static LSTATUS (WINAPI *real_RegCloseKey)(HKEY);
static HANDLE (WINAPI *real_LoadImageA)(HINSTANCE, LPCSTR, UINT, int, int, UINT);

const char *game_language(void) { return g_lang; }

static BOOL exists(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL starts_with(const char *s, const char *prefix)
{
    int n = lstrlenA(prefix);
    return CompareStringA(LOCALE_INVARIANT, NORM_IGNORECASE, s, min(lstrlenA(s), n), prefix, n) == CSTR_EQUAL;
}

/* Real path of a game path, in out (MAX_PATH). Returns FALSE when the path is not one of ours. */
static BOOL resolve(const char *path, BOOL write, char *out)
{
    if (!path) return FALSE;
    const char *name;
    if (starts_with(path, VROOT)) {
        const char *rest = path + 2;
        while (*rest == '\\' || *rest == '/') rest++;
        if (!starts_with(rest, "data\\")) {
            wsprintfA(out, "%s\\%s", g_dir, rest);
            return TRUE;
        }
        name = rest + 5;
    } else if (!strpbrk(path, ":\\/")) {
        name = path;    /* a bare name: the saved games (Toy2NN.sav), toy2.cfg and toy2.err, in the current folder */
    } else {
        return FALSE;
    }
    wsprintfA(out, "%s\\save\\%s\\%s", g_dir, g_lang, name);
    if (write || exists(out)) return TRUE;
    wsprintfA(out, "%s\\data\\%s\\%s", g_dir, g_lang, name);
    if (!exists(out)) wsprintfA(out, "%s\\data\\common\\%s", g_dir, name);
    return TRUE;
}

/* save\<lang>\ and the folders of name below it, before a file is written there */
static void make_save_dirs(const char *real)
{
    char dir[MAX_PATH];
    int base = wsprintfA(dir, "%s\\save", g_dir);
    lstrcpynA(dir, real, sizeof dir);
    for (char *p = dir + base; *p; p++) {
        if (*p != '\\') continue;
        *p = 0;
        CreateDirectoryA(dir, NULL);
        *p = '\\';
    }
}

static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                    DWORD flags, HANDLE tmpl)
{
    char real[MAX_PATH];
    BOOL write = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0;
    if (!resolve(name, write, real)) {
        HANDLE h = real_CreateFileA(name, access, share, sa, disp, flags, tmpl);
        log_debug("open %s (not ours): %s", name ? name : "(null)", h == INVALID_HANDLE_VALUE ? "failed" : "ok");
        return h;
    }
    if (write) {
        char saved[MAX_PATH];
        make_save_dirs(real);
        /* a file opened for update starts from the disc's copy */
        if ((disp == OPEN_EXISTING || disp == OPEN_ALWAYS) && !exists(real) && resolve(name, FALSE, saved) &&
            lstrcmpiA(saved, real))
            CopyFileA(saved, real, TRUE);
    }
    HANDLE h = real_CreateFileA(real, access, share, sa, disp, flags, tmpl);
    if (h == INVALID_HANDLE_VALUE) log_debug("open %s (%s) failed: %lu", name, real, GetLastError());
    else log_trace("open %s -> %s", name, real);
    return h;
}

static BOOL WINAPI my_DeleteFileA(LPCSTR name)
{
    char real[MAX_PATH];
    return real_DeleteFileA(resolve(name, TRUE, real) ? real : name);
}

static HMMIO WINAPI my_mmioOpenA(LPSTR name, LPMMIOINFO info, DWORD flags)
{
    char real[MAX_PATH];
    BOOL write = (flags & (MMIO_WRITE | MMIO_READWRITE | MMIO_CREATE)) != 0;
    if (!resolve(name, write, real)) return real_mmioOpenA(name, info, flags);
    if (write) make_save_dirs(real);
    HMMIO h = real_mmioOpenA(real, info, flags);
    if (!h) log_debug("mmioOpen %s (%s) failed", name, real);
    else log_trace("mmioOpen %s -> %s", name, real);
    return h;
}

static int WINAPI my_MultiByteToWideChar(UINT cp, DWORD flags, LPCCH src, int n, LPWSTR dst, int cap)
{
    char real[MAX_PATH];
    if (n == -1 && src && starts_with(src, VROOT) && resolve(src, FALSE, real)) {
        log_debug("movie %s -> %s", src, real);
        return real_MultiByteToWideChar(cp, flags, real, -1, dst, cap);
    }
    return real_MultiByteToWideChar(cp, flags, src, n, dst, cap);
}

/* the screen mode choice loads its background picture (pcbits\rezsel.bmp) from a file */
static HANDLE WINAPI my_LoadImageA(HINSTANCE inst, LPCSTR name, UINT type, int w, int h, UINT flags)
{
    char real[MAX_PATH];
    if ((flags & LR_LOADFROMFILE) && HIWORD(name) && resolve(name, FALSE, real)) {
        log_debug("image %s -> %s", name, real);
        return real_LoadImageA(inst, real, type, w, h, flags);
    }
    return real_LoadImageA(inst, name, type, w, h, flags);
}

static void WINAPI my_OutputDebugStringA(LPCSTR s)
{
    char buf[512];
    lstrcpynA(buf, s ? s : "", sizeof buf);
    for (char *e = buf + lstrlenA(buf); e > buf && (e[-1] == '\n' || e[-1] == '\r'); ) *--e = 0;
    log_debug("game: %s", buf);
}

/* ---- the install keys, answered without the registry ---- */

#define KEY_SOFTWARE ((HKEY)(ULONG_PTR)0x7a570001)
#define KEY_TOY2     ((HKEY)(ULONG_PTR)0x7a570002)

static LSTATUS WINAPI my_RegOpenKeyExA(HKEY key, LPCSTR sub, DWORD opts, REGSAM sam, PHKEY out)
{
    if (key == HKEY_LOCAL_MACHINE && sub && !lstrcmpiA(sub, "Software")) {
        *out = KEY_SOFTWARE;
        return ERROR_SUCCESS;
    }
    if (key == KEY_SOFTWARE) {
        if (sub && !lstrcmpiA(sub, "TravellersTalesToyStory2")) {
            *out = KEY_TOY2;
            return ERROR_SUCCESS;
        }
        log_debug("registry: Software\\%s not found", sub ? sub : "");
        return ERROR_FILE_NOT_FOUND;
    }
    return real_RegOpenKeyExA(key, sub, opts, sam, out);
}

static LSTATUS reg_answer(const void *value, DWORD size, DWORD type, LPDWORD type_out, LPBYTE data, LPDWORD cb)
{
    if (type_out) *type_out = type;
    if (!cb) return data ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;
    DWORD room = *cb;
    *cb = size;
    if (!data) return ERROR_SUCCESS;
    if (room < size) return ERROR_MORE_DATA;
    memcpy(data, value, size);
    return ERROR_SUCCESS;
}

static LSTATUS WINAPI my_RegQueryValueExA(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD cb)
{
    if (key != KEY_TOY2) {
        if (key == KEY_SOFTWARE) return ERROR_FILE_NOT_FOUND;
        return real_RegQueryValueExA(key, name, reserved, type, data, cb);
    }
    /* the game sets the string's end itself at data[*cb]: the size goes without the terminating zero */
    static const char path[] = "?:\\data\\", cdpath[] = "?:\\data\\cd\\";
    LSTATUS r = ERROR_FILE_NOT_FOUND;
    if (name && !lstrcmpiA(name, "path")) r = reg_answer(path, sizeof path - 1, REG_SZ, type, data, cb);
    else if (name && !lstrcmpiA(name, "cdpath")) r = reg_answer(cdpath, sizeof cdpath - 1, REG_SZ, type, data, cb);
    else if (name && !lstrcmpiA(name, "allow32bit")) {
        DWORD v = g_allow32;
        r = reg_answer(&v, sizeof v, REG_DWORD, type, data, cb);
    }
    log_debug("registry: %s -> %s", name ? name : "(default)", r == ERROR_SUCCESS ? "answered" : "not found");
    return r;
}

static LSTATUS WINAPI my_RegCloseKey(HKEY key)
{
    if (key == KEY_SOFTWARE || key == KEY_TOY2) return ERROR_SUCCESS;
    return real_RegCloseKey(key);
}

/* ---- the window ---- */

/* Brought to the front with the keyboard focus, except in tests (they run in the background). */
static void bring_to_front(HWND hwnd)
{
    if (GetEnvironmentVariableA("TS2_TEST_KEYS", NULL, 0)) return;
    HWND fg = GetForegroundWindow();
    DWORD fg_thread = fg ? GetWindowThreadProcessId(fg, NULL) : 0, me = GetCurrentThreadId();
    /* Windows lets a process take the foreground only in some cases: sharing the input state of the thread that
       has it lifts the restriction */
    BOOL attached = fg_thread && fg_thread != me && AttachThreadInput(me, fg_thread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    if (attached) AttachThreadInput(me, fg_thread, FALSE);
}

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                     HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    /* an undocumented extended style bit some games of the time ask for makes Windows 10/11 fail the call */
    DWORD fixed = ex & ~0x01000000;
    HWND hwnd = real_CreateWindowExA(fixed, cls, title, style, x, y, w, h, parent, menu, inst, param);
    log_debug("CreateWindowExA(ex 0x%lx -> 0x%lx, %s, \"%s\", style 0x%lx, %d,%d %dx%d) = %p, error %lu", ex, fixed,
              HIWORD(cls) ? cls : "#atom", title ? title : "", style, x, y, w, h, hwnd, hwnd ? 0 : GetLastError());
    if (hwnd && !parent) bring_to_front(hwnd);
    return hwnd;
}

/* ---- code replaced by ours ---- */

/* writes a jump to fn over the start of the game function at addr, if its first bytes are as expected */
BOOL patch_jump(DWORD addr, const BYTE *expect, int n, void *fn)
{
    BYTE *p = (BYTE *)(ULONG_PTR)addr;
    if (memcmp(p, expect, n)) {
        log_line("patch at %08lx: unexpected bytes, left alone", addr);
        return FALSE;
    }
    DWORD old;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9;
    *(DWORD *)(p + 1) = (DWORD)((BYTE *)fn - (p + 5));
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return TRUE;
}

/* replaces "mov eax, [var]" (A1 var) at addr with "mov eax, value" (B8 value), if it is there */
static BOOL patch_load(DWORD addr, DWORD var, DWORD value)
{
    BYTE *p = (BYTE *)(ULONG_PTR)addr;
    if (p[0] != 0xA1 || *(DWORD *)(p + 1) != var) {
        log_line("patch at %08lx: unexpected bytes, left alone", addr);
        return FALSE;
    }
    DWORD old;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xB8;
    *(DWORD *)(p + 1) = value;
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return TRUE;
}

/* widescreen: nothing to widen in the game's own culling yet */
void game_wide_cull(float wide)
{
}

/* ---- frame timing ----
   The game paces itself: each frame it counts the 60 Hz ticks since the last one (its logic moves that many), then
   waits for the rest of them with Sleep(1) in a loop timed by rdtsc, and takes the time again after the wait. On
   Windows 98 Sleep(1) took about a millisecond; since Windows 10 2004 the timer resolution is per process, so it takes
   up to 15.6 ms. The overshoot was lost every frame: the logic ran at about 36 ticks a second instead of 60, the
   whole game in slow motion. The wait is replaced by a precise one: a high-resolution timer to a millisecond before
   the end, then a spin. Our own frame limit in Flip is then off (g_game_paces). */
static void __cdecl game_delay(int ms)       /* signed, as the game's: a late frame asks for less than nothing */
{
    if (ms <= 0) return;
    static LARGE_INTEGER freq;
    static HANDLE timer;
    LARGE_INTEGER start, now;
    QueryPerformanceCounter(&start);
    if (!freq.QuadPart) {
        QueryPerformanceFrequency(&freq);
        timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
    LONGLONG end = start.QuadPart + (LONGLONG)ms * freq.QuadPart / 1000;
    if (timer && ms > 2) {
        LARGE_INTEGER due = { .QuadPart = -(LONGLONG)(ms - 1) * 10000 };
        if (SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(timer, INFINITE);
    }
    do {
        YieldProcessor();
        QueryPerformanceCounter(&now);
    } while (now.QuadPart < end);
}

/* ---- builds ---- */

typedef struct {
    DWORD timestamp;
    const char *lang;
    const char *name;
    /* The screen mode choice (it: FUN_00432030, modesel.cpp), shown at every start: its window, its state (0 device,
       1 renderer, 2 resolution, 4 done), the chosen renderer (a D3D driver of the device) and its index, the chosen
       mode's index; the functions that select the first hardware driver (it: FUN_00431d50) and the mode of an index
       (it: FUN_00431db0). */
    DWORD ms_window, ms_state, ms_driver, ms_driver_index, ms_mode_index, ms_hardware, ms_mode;
    /* the game's wait of n milliseconds (it: FUN_004acdf0, cdecl) and its first bytes */
    DWORD delay;
    BYTE delay_bytes[5];
    /* the detail levels' distances (it: 0x50bd28, read by FUN_004cf1d0): 3 x { background pass from, foreground pass
       to, background near plane, foreground near plane, level pieces drawn within, other pieces drawn beyond } */
    DWORD detail;
    /* the level's view radius (it: 0x54ef00, 0x680 in levels) and where the frame (it: FUN_00441050) loads it for
       the coins (radius 4 x it) and the other pickups (8 x it) */
    DWORD view, view_coins, view_pickups;
} Build;

static const Build builds[] = {
    { 0x381979b4, "en", "English, 1999-10-29", 0x53c598, 0x53c5b0, 0x53c588, 0x53c590, 0x53c594, 0x431d40, 0x431da0,
      0x4ab950, { 0xa0, 0xf8, 0x3f, 0x88, 0x00 }, 0x508d28, 0x54bef0, 0x4412ea, 0x44163c },
    { 0x38aaefb0, "it", "Italian, 2000-02-16", 0x53f598, 0x53f5b0, 0x53f588, 0x53f590, 0x53f594, 0x431d50, 0x431db0,
      0x4acdf0, { 0xa0, 0x88, 0x70, 0x88, 0x00 }, 0x50bd28, 0x54ef00, 0x4413ca, 0x44171c },
};
static const Build *g_build;

/* ---- draw distance ----
   The game draws objects only up to 3500, 6500 or 12000 units (its detail setting: low, medium, high; medium by
   default) and the pieces of a level up to 10000 or 12000, while its fog only hides things at 48000: objects and
   pieces of the scenery popped up in plain sight. [game] draw_distance raises those limits in all three levels,
   and the coins' own. */
static void set_draw_distance(const Build *b, float dist)
{
    /* coins and pickups: sprites without fog, so as far as the fog starts (half the distance); before 6656 and
       13312 units, they appeared out of nothing a few steps ahead */
    DWORD radius = (DWORD)(dist / 2);
    if (radius > 4 * 0x680) patch_load(b->view_coins, b->view, radius / 4);
    if (radius > 8 * 0x680) patch_load(b->view_pickups, b->view, radius / 8);
    DWORD table = b->detail;
    static const float orig[18] = { 3000, 3500, 50, 55, 10000, 0, 5000, 6500, 40, 60, 10000, 0,
                                    10000, 12000, 40, 60, 12000, 1000 };
    float *t = (float *)(ULONG_PTR)table;
    if (memcmp(t, orig, sizeof orig)) {
        log_line("draw distance: the game's table differs, left alone");
        return;
    }
    for (int i = 0; i < 3; i++) {
        float *e = t + 6 * i;
        if (e[1] < dist) e[1] = dist;
        if (e[4] < dist) e[4] = dist;
    }
    log_line("draw distance: %.0f", dist);
}

/* ---- the screen mode choice ---- */

#define G(addr) (*(volatile DWORD *)(ULONG_PTR)(addr))
static int g_want_w, g_want_h;          /* [game] resolution; 0: ask (the game's own screen) */
static BOOL (WINAPI *real_PeekMessageA)(LPMSG, HWND, UINT, UINT, UINT);

/* A driver's modes: a list from driver + 0x148, next at + 0xa4, a DDSURFACEDESC2 (height at + 8, width at + 0xc). The chosen one is the
   largest that fits the wanted size. */
static int pick_mode(DWORD driver)
{
    int best = 0, best_area = -1, i = 0;
    for (DWORD m = G(driver + 0x148); m; m = G(m + 0xa4), i++) {
        int w = G(m + 0xc), h = G(m + 8), area = w * h;
        log_debug("screen mode %d: %dx%d", i, w, h);
        if (w <= g_want_w && h <= g_want_h && area > best_area) best = i, best_area = area;
    }
    return best;
}

/* The choice runs its own message loop and reads a key on each turn: on its first turn it is ended with the
   hardware renderer and the mode of [game] resolution, as if the player had chosen them. */
static BOOL WINAPI my_PeekMessageA(LPMSG msg, HWND hwnd, UINT lo, UINT hi, UINT remove)
{
    const Build *b = g_build;
    if (g_want_w && G(b->ms_window) && G(b->ms_state) < 4) {
        int driver = ((int (__cdecl *)(void))(ULONG_PTR)b->ms_hardware)();
        G(b->ms_driver_index) = driver;
        int mode = pick_mode(G(b->ms_driver));
        G(b->ms_mode_index) = ((int (__cdecl *)(int))(ULONG_PTR)b->ms_mode)(mode);
        G(b->ms_state) = 4;
        log_line("screen mode choice skipped: renderer %d, mode %d", driver, mode);
    }
    return real_PeekMessageA(msg, hwnd, lo, hi, remove);
}

void game_init(HMODULE exe, const char *dir, const char *ini)
{
    lstrcpynA(g_dir, dir, sizeof g_dir);
    BYTE *base = (BYTE *)exe;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    const Build *b = NULL;
    for (int i = 0; i < ARRAYSIZE(builds); i++)
        if (builds[i].timestamp == nt->FileHeader.TimeDateStamp) b = &builds[i];
    if (!b) {
        log_line("unknown executable (time stamp 0x%08lx): not patched", nt->FileHeader.TimeDateStamp);
        return;
    }
    g_build = b;
    g_lang = b->lang;
    log_line("Toy Story 2, %s build", b->name);
    if (patch_jump(b->delay, b->delay_bytes, sizeof b->delay_bytes, game_delay)) g_game_paces = TRUE;
    int dist = GetPrivateProfileIntA("game", "draw_distance", 48000, ini);
    if (dist > 0) set_draw_distance(b, (float)dist);
    g_allow32 = GetPrivateProfileIntA("game", "allow32bit", 1, ini) != 0;
    char res[32];
    GetPrivateProfileStringA("game", "resolution", "640x480", res, sizeof res, ini);
    if (lstrcmpiA(res, "ask") && sscanf(res, "%dx%d", &g_want_w, &g_want_h) != 2) g_want_w = 640, g_want_h = 480;
    log_line("screen mode: %s", g_want_w ? fmt("%dx%d or the largest below", g_want_w, g_want_h) : "the game's choice screen");
    hook_iat(exe, "USER32.dll", "PeekMessageA", my_PeekMessageA, (void **)&real_PeekMessageA);

    hook_iat(exe, "ADVAPI32.dll", "RegOpenKeyExA", my_RegOpenKeyExA, (void **)&real_RegOpenKeyExA);
    hook_iat(exe, "ADVAPI32.dll", "RegQueryValueExA", my_RegQueryValueExA, (void **)&real_RegQueryValueExA);
    hook_iat(exe, "ADVAPI32.dll", "RegCloseKey", my_RegCloseKey, (void **)&real_RegCloseKey);
    hook_iat(exe, "KERNEL32.dll", "CreateFileA", my_CreateFileA, (void **)&real_CreateFileA);
    hook_iat(exe, "KERNEL32.dll", "DeleteFileA", my_DeleteFileA, (void **)&real_DeleteFileA);
    hook_iat(exe, "KERNEL32.dll", "MultiByteToWideChar", my_MultiByteToWideChar, (void **)&real_MultiByteToWideChar);
    hook_iat(exe, "WINMM.dll", "mmioOpenA", my_mmioOpenA, (void **)&real_mmioOpenA);
    hook_iat(exe, "USER32.dll", "CreateWindowExA", my_CreateWindowExA, (void **)&real_CreateWindowExA);
    hook_iat(exe, "USER32.dll", "LoadImageA", my_LoadImageA, (void **)&real_LoadImageA);
    if (g_log_level >= 2)
        hook_iat(exe, "KERNEL32.dll", "OutputDebugStringA", my_OutputDebugStringA, (void **)&real_OutputDebugStringA);
    log_line("data: %s\\data\\%s over %s\\data\\common, saves in %s\\save\\%s", g_dir, g_lang, g_dir, g_dir, g_lang);
}
