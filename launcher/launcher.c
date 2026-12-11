/* ToyStory2.exe: picks the language and starts the matching original executable (toy2_en.exe or toy2_it.exe).
   The release holds only our files: the same window copies the game from the player's original disc (an image or the
   CD drive, see disc.c), once per language.

   ToyStory2.exe [--lang en|it] [--ask] [game arguments...]
   ToyStory2.exe --add-disc <image or folder>      copies a disc without the window; exit code 0 when done
   The choice can be remembered in ToyStory2Revived.ini ([launcher] language=en|it|ask); --ask shows the window anyway.
   Arguments it does not know are passed to the game (e.g. -log). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include "disc.h"

#define ID_EN 101
#define ID_IT 102
#define ID_REMEMBER 103
#define ID_IMAGE 104
#define ID_FOLDER 105
#define ID_STATUS 106
#define WM_PROGRESS (WM_APP + 1)   /* wp: percent */
#define WM_IMPORTED (WM_APP + 2)   /* lp: error message or NULL */

static char g_dir[MAX_PATH], g_ini[MAX_PATH];
static const char *g_choice;
static BOOL g_remember;
static HFONT g_font, g_big;
static char g_src[MAX_PATH], g_lang[3];
static BOOL g_busy;

/* the texts are UTF-8 (the source is compiled with /utf-8): shown through the wide functions */
static void set_text(HWND hwnd, int id, const char *utf8)
{
    WCHAR w[256];
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, 256);
    SetDlgItemTextW(hwnd, id, w);
}

static void message(HWND hwnd, const char *utf8, UINT icon)
{
    WCHAR w[512];
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, 512);
    MessageBoxW(hwnd, w, L"Toy Story 2", icon);
}

static BOOL installed(const char *lang)
{
    char exe[MAX_PATH];
    wsprintfA(exe, "%s\\toy2_%s.exe", g_dir, lang);
    return GetFileAttributesA(exe) != INVALID_FILE_ATTRIBUTES;
}

/* ---- copying a disc, on a thread so the window keeps answering ---- */

static void on_progress(unsigned long long done, unsigned long long total, void *ctx)
{
    static int last = -1;
    int pct = total ? (int)(done * 100 / total) : 0;
    if (pct != last) PostMessageA((HWND)ctx, WM_PROGRESS, last = pct, 0);
}

static DWORD WINAPI import_thread(void *hwnd)
{
    const char *err = disc_import(g_src, g_dir, on_progress, hwnd, g_lang);
    PostMessageA(hwnd, WM_IMPORTED, 0, (LPARAM)err);
    return 0;
}

static void show_state(HWND hwnd)
{
    BOOL en = installed("en"), it = installed("it");
    EnableWindow(GetDlgItem(hwnd, ID_EN), en && !g_busy);
    EnableWindow(GetDlgItem(hwnd, ID_IT), it && !g_busy);
    EnableWindow(GetDlgItem(hwnd, ID_IMAGE), !g_busy);
    EnableWindow(GetDlgItem(hwnd, ID_FOLDER), !g_busy);
    if (g_busy) return;
    set_text(hwnd, ID_STATUS, en && it ? "" : en || it
        ? "Per l'altra lingua aggiungi il suo disco. / For the other language, add its disc."
        : "Aggiungi il disco originale (inglese o italiano). / Add the original disc (English or Italian).");
}

static BOOL pick_source(HWND hwnd, BOOL folder)
{
    g_src[0] = 0;
    if (folder) {
        BROWSEINFOW bi = { hwnd, NULL, NULL, L"Unit\u00e0 CD o cartella con i file del disco / CD drive or folder with the "
                           L"disc's files", BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE };
        PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi);
        if (!id) return FALSE;
        WCHAR w[MAX_PATH];
        BOOL ok = SHGetPathFromIDListW(id, w);
        CoTaskMemFree(id);
        return ok && WideCharToMultiByte(CP_ACP, 0, w, -1, g_src, MAX_PATH, NULL, NULL);
    }
    OPENFILENAMEA ofn = { sizeof ofn };
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = "Immagini disco / Disc images (*.iso;*.bin;*.img;*.mdf)\0*.iso;*.bin;*.img;*.mdf\0"
                      "Tutti i file / All files\0*.*\0";
    ofn.lpstrFile = g_src;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = "Immagine del disco di Toy Story 2 / Toy Story 2 disc image";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameA(&ofn);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == ID_EN || LOWORD(wp) == ID_IT) {
            g_choice = LOWORD(wp) == ID_EN ? "en" : "it";
            g_remember = IsDlgButtonChecked(hwnd, ID_REMEMBER) == BST_CHECKED;
            DestroyWindow(hwnd);
        } else if ((LOWORD(wp) == ID_IMAGE || LOWORD(wp) == ID_FOLDER) && !g_busy &&
                   pick_source(hwnd, LOWORD(wp) == ID_FOLDER)) {
            g_busy = TRUE;
            show_state(hwnd);
            set_text(hwnd, ID_STATUS, "Copia in corso... / Copying...");
            HANDLE t = CreateThread(NULL, 0, import_thread, hwnd, 0, NULL);
            if (t) CloseHandle(t);
            else g_busy = FALSE, show_state(hwnd);
        }
        return 0;
    case WM_PROGRESS: {
        char text[96];
        wsprintfA(text, "Copia in corso... / Copying... %d%%", (int)wp);
        set_text(hwnd, ID_STATUS, text);
        return 0;
    }
    case WM_IMPORTED:
        g_busy = FALSE;
        show_state(hwnd);
        if (lp) {
            set_text(hwnd, ID_STATUS, "");
            message(hwnd, (const char *)lp, MB_ICONWARNING);
        } else {
            SetFocus(GetDlgItem(hwnd, !lstrcmpA(g_lang, "it") ? ID_IT : ID_EN));
            set_text(hwnd, ID_STATUS, !lstrcmpA(g_lang, "it") ? "Disco italiano copiato. / Italian disc copied."
                                                                     : "Disco inglese copiato. / English disc copied.");
        }
        return 0;
    case WM_CLOSE:
        if (!g_busy) DestroyWindow(hwnd);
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
    WCHAR wcls[32], wtext[128];
    MultiByteToWideChar(CP_UTF8, 0, cls, -1, wcls, 32);
    MultiByteToWideChar(CP_UTF8, 0, text, -1, wtext, 128);
    HWND c = CreateWindowExW(0, wcls, wtext, WS_CHILD | WS_VISIBLE | style, MulDiv(x, dpi, 96), MulDiv(y, dpi, 96),
                             MulDiv(w, dpi, 96), MulDiv(h, dpi, 96), parent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, FALSE);
    return c;
}

/* The window: title, two buttons, "remember" box, and the two ways to add a disc. Returns "en", "it" or NULL. */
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
    wsprintfA(exe, "%s\\toy2_%s.exe", g_dir, installed("en") || !installed("it") ? "en" : "it");
    HICON icon = ExtractIconA(inst, exe, 0);
    WNDCLASSEXA wc = { sizeof wc, 0, wnd_proc, 0, 0, inst, icon, LoadCursor(NULL, IDC_ARROW),
                       GetSysColorBrush(COLOR_WINDOW), NULL, "ToyStory2Launcher", icon };
    RegisterClassExA(&wc);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = { 0, 0, MulDiv(400, dpi, 96), MulDiv(318, dpi, 96) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "Toy Story 2", style,
                                (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h,
                                NULL, NULL, inst, NULL);
    child(hwnd, "STATIC", "Lingua / Language", SS_CENTER, 20, 18, 360, 28, 0, g_big, dpi);
    HWND en = child(hwnd, "BUTTON", "English", BS_DEFPUSHBUTTON | WS_TABSTOP, 40, 62, 150, 48, ID_EN, g_big, dpi);
    child(hwnd, "BUTTON", "Italiano", BS_PUSHBUTTON | WS_TABSTOP, 210, 62, 150, 48, ID_IT, g_big, dpi);
    child(hwnd, "BUTTON", "Ricorda la scelta / Remember my choice", BS_AUTOCHECKBOX | WS_TABSTOP, 40, 130, 320, 24,
          ID_REMEMBER, g_font, dpi);
    child(hwnd, "STATIC", "", SS_CENTER, 20, 168, 360, 40, ID_STATUS, g_font, dpi);
    child(hwnd, "BUTTON", "Da un'immagine del disco... / From a disc image...", BS_PUSHBUTTON | WS_TABSTOP, 30, 214, 340,
          32, ID_IMAGE, g_font, dpi);
    child(hwnd, "BUTTON", "Dal CD o da una cartella... / From the CD or a folder...",
          BS_PUSHBUTTON | WS_TABSTOP, 30, 254, 340, 32, ID_FOLDER, g_font, dpi);
    show_state(hwnd);
    char last[8];
    GetPrivateProfileStringA("launcher", "last", "en", last, sizeof last, g_ini);
    BOOL it_first = installed("it") && (!lstrcmpiA(last, "it") || !installed("en"));
    SetFocus(it_first ? GetDlgItem(hwnd, ID_IT) : installed("en") ? en : GetDlgItem(hwnd, ID_IMAGE));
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
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);   /* for the folder picker */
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
        } else if (!lstrcmpiA(a, "--add-disc") && i + 1 < argc) {
            WideCharToMultiByte(CP_ACP, 0, argv[++i], -1, g_src, sizeof g_src, NULL, NULL);
            LocalFree(argv);
            return disc_import(g_src, g_dir, NULL, NULL, g_lang) ? 1 : 0;
        } else if (!lstrcmpiA(a, "--ask")) {
            force_ask = TRUE;
        } else if (lstrlenA(game_args) + lstrlenA(a) + 2 < (int)sizeof game_args) {
            lstrcatA(game_args, " ");
            lstrcatA(game_args, a);
        }
    }
    LocalFree(argv);

    if (lang && !installed(lang)) lang = NULL;   /* its disc is not copied (yet): the window offers it */
    if (!lang && !force_ask) {
        char saved[8];
        GetPrivateProfileStringA("launcher", "language", "ask", saved, sizeof saved, g_ini);
        lang = !lstrcmpiA(saved, "it") ? "it" : !lstrcmpiA(saved, "en") ? "en" : NULL;
        if (lang && !installed(lang)) lang = NULL;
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
