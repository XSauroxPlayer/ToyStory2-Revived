/* Entry point of our ddraw.dll: exports, game patches (game.c), user32 hooks, crash report.
   toy2_en.exe / toy2_it.exe import DirectDrawCreate from ddraw.dll, so Windows loads ours from the game folder with the game. */
#include "dd.h"
#include "present.h"
#include "game.h"
#include <psapi.h>
#include <intrin.h>
#include <mmsystem.h>
#include <stdlib.h>

static HMODULE g_real;
static char g_game_dir[MAX_PATH], g_ini[MAX_PATH];
static BYTE *g_game_lo, *g_game_hi;     /* the game module (toy2_en.exe or toy2_it.exe) in memory */

/* ---- the system ddraw.dll, for the exports we do not implement (other modules may import them) ---- */

static FARPROC real_proc(const char *name)
{
    if (!g_real) {
        char path[MAX_PATH];
        GetSystemDirectoryA(path, MAX_PATH);
        lstrcatA(path, "\\ddraw.dll");
        g_real = LoadLibraryA(path);
        if (!g_real) {
            log_line("cannot load %s", path);
            ExitProcess(2);
        }
    }
    return GetProcAddress(g_real, name);
}

static const char *const fwd_names[] = {
    "AcquireDDThreadLock", "CompleteCreateSysmemSurface", "D3DParseUnknownCommand", "DDGetAttachedSurfaceLcl",
    "DDInternalLock", "DDInternalUnlock", "DSoundHelp", "DirectDrawEnumerateExA", "DirectDrawEnumerateExW",
    "DirectDrawEnumerateW", "DllCanUnloadNow", "DllGetClassObject", "GetDDSurfaceLocal", "GetOLEThunkData",
    "GetSurfaceFromDC", "RegisterSpecialCase", "ReleaseDDThreadLock", "SetAppCompatData",
};
static FARPROC fwd_procs[ARRAYSIZE(fwd_names)];

FARPROC __cdecl fwd_resolve(int i)
{
    if (!fwd_procs[i]) {
        fwd_procs[i] = real_proc(fwd_names[i]);
        log_debug("forwarding %s to the system ddraw.dll", fwd_names[i]);
    }
    return fwd_procs[i];
}

#define FWD(i, name) __declspec(naked) void fwd_##name(void) \
    { __asm push i __asm call fwd_resolve __asm add esp, 4 __asm jmp eax }
FWD(0, AcquireDDThreadLock)
FWD(1, CompleteCreateSysmemSurface)
FWD(2, D3DParseUnknownCommand)
FWD(3, DDGetAttachedSurfaceLcl)
FWD(4, DDInternalLock)
FWD(5, DDInternalUnlock)
FWD(6, DSoundHelp)
FWD(7, DirectDrawEnumerateExA)
FWD(8, DirectDrawEnumerateExW)
FWD(9, DirectDrawEnumerateW)
FWD(10, DllCanUnloadNow)
FWD(11, DllGetClassObject)
FWD(12, GetDDSurfaceLocal)
FWD(13, GetOLEThunkData)
FWD(14, GetSurfaceFromDC)
FWD(15, RegisterSpecialCase)
FWD(16, ReleaseDDThreadLock)
FWD(17, SetAppCompatData)

/* ---- our exports ---- */

const char *caller_of(void *ret)
{
    HMODULE m;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, ret, &m)) {
        GetModuleBaseNameA(GetCurrentProcess(), m, name, sizeof name);
        return fmt("%s+0x%lx", name, (unsigned long)((BYTE *)ret - (BYTE *)m));
    }
    return fmt("%p", ret);
}

/* Every DirectDraw call is the game's, whoever passes it on: Windows' compatibility engine (apphelp.dll) may sit
   between the game and its DirectDraw imports. */
static BOOL game_attached(void)
{
    return g_game_lo != NULL;
}

HRESULT WINAPI px_DirectDrawCreate(GUID *guid, void **out, IUnknown *outer)
{
    void *ret = _ReturnAddress();
    log_debug("DirectDrawCreate(%s) from %s", fmt_guid(guid), caller_of(ret));
    if (!game_attached())
        return ((HRESULT (WINAPI *)(GUID *, void **, IUnknown *))real_proc("DirectDrawCreate"))(guid, out, outer);
    DDraw *dd;
    HRESULT hr = ddraw_create(&dd);
    *out = SUCCEEDED(hr) ? &dd->dd1 : NULL;
    return hr;
}

HRESULT WINAPI px_DirectDrawCreateEx(GUID *guid, void **out, REFIID iid, IUnknown *outer)
{
    void *ret = _ReturnAddress();
    if (!game_attached())
        return ((HRESULT (WINAPI *)(GUID *, void **, REFIID, IUnknown *))real_proc("DirectDrawCreateEx"))(guid, out, iid, outer);
    log_line("DirectDrawCreateEx(%s) from %s: not supported", fmt_guid(iid), caller_of(ret));
    *out = NULL;
    return DDERR_UNSUPPORTED;
}

HRESULT WINAPI px_DirectDrawEnumerateA(LPDDENUMCALLBACKA cb, void *ctx)
{
    if (!game_attached())
        return ((HRESULT (WINAPI *)(LPDDENUMCALLBACKA, void *))real_proc("DirectDrawEnumerateA"))(cb, ctx);
    cb(NULL, "Primary Display Driver", "display", ctx);
    return DD_OK;
}

/* Toy Story 2 looks DirectDrawEnumerateExA up with GetProcAddress and creates a DirectDraw object for every device
   listed: only the primary display, ours. */
HRESULT WINAPI px_DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA cb, void *ctx, DWORD flags)
{
    if (!game_attached())
        return ((HRESULT (WINAPI *)(LPDDENUMCALLBACKEXA, void *, DWORD))real_proc("DirectDrawEnumerateExA"))(cb, ctx, flags);
    cb(NULL, "Primary Display Driver", "display", ctx, NULL);
    return DD_OK;
}

HRESULT WINAPI px_DirectDrawEnumerateExW(LPDDENUMCALLBACKEXW cb, void *ctx, DWORD flags)
{
    if (!game_attached())
        return ((HRESULT (WINAPI *)(LPDDENUMCALLBACKEXW, void *, DWORD))real_proc("DirectDrawEnumerateExW"))(cb, ctx, flags);
    cb(NULL, L"Primary Display Driver", L"display", ctx, NULL);
    return DD_OK;
}

HRESULT WINAPI px_DirectDrawEnumerateW(LPDDENUMCALLBACKW cb, void *ctx)
{
    if (!game_attached())
        return ((HRESULT (WINAPI *)(LPDDENUMCALLBACKW, void *))real_proc("DirectDrawEnumerateW"))(cb, ctx);
    cb(NULL, L"Primary Display Driver", L"display", ctx);
    return DD_OK;
}

HRESULT WINAPI px_DirectDrawCreateClipper(DWORD flags, void **out, IUnknown *outer)
{
    if (!game_attached())
        return ((HRESULT (WINAPI *)(DWORD, void **, IUnknown *))real_proc("DirectDrawCreateClipper"))(flags, out, outer);
    Clipper *c;
    HRESULT hr = clipper_create(&c);
    *out = SUCCEEDED(hr) ? &c->iface : NULL;
    return hr;
}

/* ---- watchdog ---- */

volatile LONG g_stat_frames, g_stat_draws, g_stat_zdraws, g_stat_blts, g_stat_locks, g_stat_rt2d, g_stat_readbacks, g_stat_uploads;

/* 2D writes to a 3D render target matter for rendering the 3D at a higher resolution */
void stat_2d_write(Surface *s)
{
    if (s->caps & DDSCAPS_3DDEVICE) g_stat_rt2d++;
}
static HANDLE g_main_thread;

static DWORD WINAPI watchdog(void *arg)
{
    LONG last[8] = { 0 };
    for (;;) {
        Sleep(2000);
        LONG now[8] = { g_stat_frames, g_stat_draws, g_stat_blts, g_stat_locks, g_stat_rt2d, g_stat_zdraws,
                        g_stat_readbacks, g_stat_uploads };
        LONG d[8];
        for (int i = 0; i < 8; i++) d[i] = now[i] - last[i], last[i] = now[i];
        if (d[0] || d[1] || d[2] || d[3]) {
            log_line("last 2 s: %ld frames, %ld draws (%ld z-buffered), %ld blits, %ld locks, %ld 2D writes to 3D targets, "
                     "GPU pictures: %ld read back, %ld uploaded", d[0], d[1], d[5], d[2], d[3], d[4], d[6], d[7]);
            continue;
        }
        CONTEXT c = { 0 };
        c.ContextFlags = CONTEXT_CONTROL;
        if (SuspendThread(g_main_thread) != (DWORD)-1) {
            GetThreadContext(g_main_thread, &c);
            ResumeThread(g_main_thread);
            const ULONG_PTR *sp = (const ULONG_PTR *)c.Esp;
            char trail[512] = "";
            int n = 0;
            for (int i = 0; i < 48 && n < 6; i++) {
                if (!IsBadReadPtr(sp + i, 4) && (BYTE *)sp[i] >= g_game_lo && (BYTE *)sp[i] < g_game_hi) {
                    lstrcatA(trail, fmt(" %08lx", (unsigned long)sp[i]));
                    n++;
                }
            }
            log_line("idle 2 s: main thread at %s, game addresses on stack:%s", caller_of((void *)c.Eip), trail);
        }
    }
}

/* Tests: TS2_PROFILE=s samples the main thread every millisecond for 10 s from second s, then logs where it was
   (code address in 64-byte steps, and the nearest game return address on its stack). */
typedef struct { ULONG_PTR key; int n; } Bin;
static void add_bin(Bin *t, int size, ULONG_PTR key)
{
    for (int i = (int)((key * 2654435761u) % size), k = 0; k < size; i = (i + 1) % size, k++)
        if (t[i].key == key || !t[i].n) { t[i].key = key; t[i].n++; return; }
}
static int cmp_bin(const void *a, const void *b) { return ((const Bin *)b)->n - ((const Bin *)a)->n; }
static void log_bins(const char *what, Bin *t, int size, int total)
{
    qsort(t, size, sizeof *t, cmp_bin);
    for (int i = 0; i < 25 && t[i].n; i++)
        log_line("profile %s: %5.1f%% %s", what, t[i].n * 100.0 / total, caller_of((void *)t[i].key));
}
static DWORD WINAPI profiler(void *arg)
{
    Sleep((DWORD)(ULONG_PTR)arg * 1000);
    enum { SIZE = 8192 };
    static Bin pc[SIZE], game[SIZE];
    int total = 0;
    timeBeginPeriod(1);
    DWORD end = GetTickCount() + 10000;
    while (GetTickCount() < end) {
        Sleep(1);
        CONTEXT c = { 0 };
        c.ContextFlags = CONTEXT_CONTROL;
        if (SuspendThread(g_main_thread) == (DWORD)-1) continue;
        GetThreadContext(g_main_thread, &c);
        ULONG_PTR ret = 0;
        if ((BYTE *)c.Eip >= g_game_lo && (BYTE *)c.Eip < g_game_hi) ret = c.Eip;
        const ULONG_PTR *sp = (const ULONG_PTR *)c.Esp;
        for (int i = 0; i < 256 && !ret; i++)
            if (!IsBadReadPtr(sp + i, 4) && (BYTE *)sp[i] >= g_game_lo && (BYTE *)sp[i] < g_game_hi) ret = sp[i];
        ResumeThread(g_main_thread);
        add_bin(pc, SIZE, c.Eip & ~63u);
        add_bin(game, SIZE, ret);
        total++;
    }
    timeEndPeriod(1);
    log_line("profile: %d samples", total);
    log_bins("code", pc, SIZE, total);
    log_bins("game", game, SIZE, total);
    return 0;
}

/* ---- crash report ---- */

static LONG g_crashes;

static LONG CALLBACK on_exception(EXCEPTION_POINTERS *ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_STACK_OVERFLOW)
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_crashes) > 3) return EXCEPTION_CONTINUE_SEARCH;
    const CONTEXT *c = ep->ContextRecord;
    const ULONG_PTR *info = ep->ExceptionRecord->ExceptionInformation;
    log_line("EXCEPTION 0x%08lx at %s (%s address %p)", code, caller_of(ep->ExceptionRecord->ExceptionAddress),
             info[0] == 1 ? "writing" : info[0] == 8 ? "executing" : "reading", (void *)info[1]);
    log_line("  eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx ebp %08lx esp %08lx",
             c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    const ULONG_PTR *sp = (const ULONG_PTR *)c->Esp;
    for (int i = 0; i < 64; i++) {
        HMODULE m;
        if (!IsBadReadPtr(sp + i, 4) &&
            GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (void *)sp[i], &m))
            log_line("  stack[%d] %s", i, caller_of((void *)sp[i]));
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* Our hooks go into the game's import table, before its code runs. */
static void attach(HMODULE game)
{
    MODULEINFO mi;
    if (GetModuleInformation(GetCurrentProcess(), game, &mi, sizeof mi)) {
        g_game_lo = mi.lpBaseOfDll;
        g_game_hi = g_game_lo + mi.SizeOfImage;
    }
    log_line("game module at %p", game);
    game_init(game, g_game_dir, g_ini);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    if (g_log_level >= 2) CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    char prof[16];
    if (GetEnvironmentVariableA("TS2_PROFILE", prof, sizeof prof))
        CloseHandle(CreateThread(NULL, 0, profiler, (void *)(ULONG_PTR)atoi(prof), 0, NULL));
    present_install_hooks(game);
    input_install_hooks(game, FALSE, g_ini);
    audio_install_hooks(game);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        GetModuleFileNameA(NULL, g_game_dir, MAX_PATH);
        char *slash = strrchr(g_game_dir, '\\');
        if (slash) *slash = 0;
        SetCurrentDirectoryA(g_game_dir);
        char level[8];
        wsprintfA(g_ini, "%s\\ToyStory2Revived.ini", g_game_dir);
        g_log_level = GetEnvironmentVariableA("TS2_LOG_LEVEL", level, sizeof level) ? atoi(level)
                                                                                    : GetPrivateProfileIntA("debug", "log", 1, g_ini);
        if (g_log_level > 0) log_open();
        log_line("Toy Story 2 Revived ddraw.dll attached, game folder %s", g_game_dir);
        present_config(g_ini);
        AddVectoredExceptionHandler(1, on_exception);
        attach(GetModuleHandleA(NULL));
    } else if (reason == DLL_PROCESS_DETACH) {
        log_close();
    }
    return TRUE;
}
