/* ToyStory2.exe: picks the language and starts the matching original executable (toy2_en.exe or toy2_it.exe).

   ToyStory2.exe [--lang en|it] [--ask] [game arguments...]
   The choice can be remembered in ToyStory2Revived.ini ([launcher] language=en|it|ask); --ask shows the window anyway.
   Arguments it does not know are passed to the game (e.g. -log). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>

#define ID_EN 101
#define ID_IT 102
#define ID_REMEMBER 103

static char g_dir[MAX_PATH], g_ini[MAX_PATH];
static const char *g_choice;
static BOOL g_remember;
static HFONT g_font, g_big;

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == ID_EN || LOWORD(wp) == ID_IT) {
            g_choice = LOWORD(wp) == ID_EN ? "en" : "it";
            g_remember = IsDlgButtonChecked(hwnd, ID_REMEMBER) == BST_CHECKED;
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static HWND child(HWND parent, const char *cls, const char *text, DWORD style, int x, int y, int w, int h, int id,
                  HFONT font, UINT dpi)
{
    HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, MulDiv(x, dpi, 96), MulDiv(y, dpi, 96),
                             MulDiv(w, dpi, 96), MulDiv(h, dpi, 96), parent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageA(c, WM_SETFONT, (WPARAM)font, FALSE);
    return c;
}

/* The window: title, two buttons, "remember" box. Returns "en", "it" or NULL if closed. */
static const char *ask(HINSTANCE inst)
{
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    UINT dpi = GetDpiForSystem();
    NONCLIENTMETRICSW ncm = { sizeof ncm };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfHeight = -MulDiv(10, dpi, 72);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    ncm.lfMessageFont.lfHeight = -MulDiv(13, dpi, 72);
    ncm.lfMessageFont.lfWeight = FW_SEMIBOLD;
    g_big = CreateFontIndirectW(&ncm.lfMessageFont);

    char exe[MAX_PATH];
    wsprintfA(exe, "%s\\toy2_en.exe", g_dir);
    HICON icon = ExtractIconA(inst, exe, 0);
    WNDCLASSEXA wc = { sizeof wc, 0, wnd_proc, 0, 0, inst, icon, LoadCursor(NULL, IDC_ARROW),
                       GetSysColorBrush(COLOR_WINDOW), NULL, "ToyStory2Launcher", icon };
    RegisterClassExA(&wc);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = { 0, 0, MulDiv(360, dpi, 96), MulDiv(190, dpi, 96) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "Toy Story 2", style,
                                (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h,
                                NULL, NULL, inst, NULL);
    child(hwnd, "STATIC", "Lingua / Language", SS_CENTER, 20, 18, 320, 28, 0, g_big, dpi);
    HWND en = child(hwnd, "BUTTON", "English", BS_DEFPUSHBUTTON | WS_TABSTOP, 30, 62, 140, 48, ID_EN, g_big, dpi);
    child(hwnd, "BUTTON", "Italiano", BS_PUSHBUTTON | WS_TABSTOP, 190, 62, 140, 48, ID_IT, g_big, dpi);
    child(hwnd, "BUTTON", "Ricorda la scelta / Remember my choice", BS_AUTOCHECKBOX | WS_TABSTOP, 30, 130, 300, 24,
          ID_REMEMBER, g_font, dpi);
    char last[8];
    GetPrivateProfileStringA("launcher", "last", "en", last, sizeof last, g_ini);
    SetFocus(!lstrcmpiA(last, "it") ? GetDlgItem(hwnd, ID_IT) : en);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd);

    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageA(hwnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    return g_choice;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GetModuleFileNameA(NULL, g_dir, MAX_PATH);
    char *slash = strrchr(g_dir, '\\');
    if (slash) *slash = 0;
    wsprintfA(g_ini, "%s\\ToyStory2Revived.ini", g_dir);

    /* our options; the rest goes to the game */
    const char *lang = NULL;
    BOOL force_ask = FALSE;
    char game_args[1024] = "";
    int argc;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; i++) {
        char a[256];
        WideCharToMultiByte(CP_ACP, 0, argv[i], -1, a, sizeof a, NULL, NULL);
        if (!lstrcmpiA(a, "--lang") && i + 1 < argc) {
            WideCharToMultiByte(CP_ACP, 0, argv[++i], -1, a, sizeof a, NULL, NULL);
            lang = !lstrcmpiA(a, "it") ? "it" : !lstrcmpiA(a, "en") ? "en" : NULL;
        } else if (!lstrcmpiA(a, "--ask")) {
            force_ask = TRUE;
        } else if (lstrlenA(game_args) + lstrlenA(a) + 2 < (int)sizeof game_args) {
            lstrcatA(game_args, " ");
            lstrcatA(game_args, a);
        }
    }
    LocalFree(argv);

    if (!lang && !force_ask) {
        char saved[8];
        GetPrivateProfileStringA("launcher", "language", "ask", saved, sizeof saved, g_ini);
        lang = !lstrcmpiA(saved, "it") ? "it" : !lstrcmpiA(saved, "en") ? "en" : NULL;
    }
    if (!lang) {
        lang = ask(inst);
        if (!lang) return 0;
        WritePrivateProfileStringA("launcher", "last", lang, g_ini);
        if (g_remember) WritePrivateProfileStringA("launcher", "language", lang, g_ini);
    }

    char exe[MAX_PATH], line[MAX_PATH + 1100];
    wsprintfA(exe, "%s\\toy2_%s.exe", g_dir, lang);
    wsprintfA(line, "\"%s\"%s", exe, game_args);
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    AllowSetForegroundWindow(ASFW_ANY);       /* the game window may take the front */
    if (!CreateProcessA(exe, line, NULL, NULL, FALSE, 0, NULL, g_dir, &si, &pi)) {
        char msg[MAX_PATH + 128];
        wsprintfA(msg, "Cannot start %s (error %lu).", exe, GetLastError());
        MessageBoxA(NULL, msg, "Toy Story 2", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
