/* Tests in the background: runs a program on a desktop of its own, which is never shown, so its windows cannot cover
   the screen or take the keyboard while the user works. Captures the program's windows with PrintWindow every few
   seconds, lists them (catches message boxes), then ends the program.

   Usage: deskrun <seconds> <shot every s, 0 = none> <output folder> <program> [arguments]
   The program starts in its own folder and inherits the environment (FELIX_LOG_LEVEL, FELIX_SHOTS...).
   DESKRUN_WINDOW="x y w h": an ordinary captioned window of ours on the test desktop (something to stand on).
   DESKRUN_ACTIONS="<s>:<action>;...", messages posted to the program's windows (no real input):
     rclick <class> / lclick <class> / dblclick <class>   at the middle of its first visible window of that class
     cmd <class> <id>                                      WM_COMMAND id to its first window of that class
     key <class> <vk, decimal>                             WM_KEYDOWN + WM_KEYUP
     close <class>                                         WM_CLOSE
   Exit code: the program's exit code, or 259 when it was still running and got ended. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static DWORD g_pid;

typedef struct { const char *cls; HWND found; BOOL visible_only; } Find;

static BOOL CALLBACK find_proc(HWND hwnd, LPARAM lp)
{
    Find *f = (Find *)lp;
    DWORD pid;
    char cls[128];
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != g_pid || (f->visible_only && !IsWindowVisible(hwnd))) return TRUE;
    GetClassNameA(hwnd, cls, sizeof cls);
    if (lstrcmpiA(cls, f->cls)) return TRUE;
    f->found = hwnd;
    return FALSE;
}

static HWND find_window(const char *cls, BOOL visible_only)
{
    Find f = { cls, NULL, visible_only };
    EnumWindows(find_proc, (LPARAM)&f);
    return f.found;
}

static void do_action(const char *a)
{
    char verb[32] = "", cls[128] = "";
    int arg = 0;
    sscanf(a, "%31s %127s %d", verb, cls, &arg);
    BOOL mouse = !strcmp(verb, "rclick") || !strcmp(verb, "lclick") || !strcmp(verb, "dblclick");
    HWND h = find_window(cls, mouse);
    printf("action \"%s\": window %p\n", a, (void *)h);
    if (!h) return;
    RECT r;
    GetClientRect(h, &r);
    LPARAM mid = MAKELPARAM(r.right / 2, r.bottom / 2);
    if (!strcmp(verb, "rclick")) {
        PostMessageA(h, WM_RBUTTONDOWN, MK_RBUTTON, mid);
        PostMessageA(h, WM_RBUTTONUP, 0, mid);
    } else if (!strcmp(verb, "lclick")) {
        PostMessageA(h, WM_LBUTTONDOWN, MK_LBUTTON, mid);
        PostMessageA(h, WM_LBUTTONUP, 0, mid);
    } else if (!strcmp(verb, "dblclick")) {
        PostMessageA(h, WM_LBUTTONDBLCLK, MK_LBUTTON, mid);
        PostMessageA(h, WM_LBUTTONUP, 0, mid);
    } else if (!strcmp(verb, "cmd")) {
        PostMessageA(h, WM_COMMAND, (WPARAM)arg, 0);
    } else if (!strcmp(verb, "key")) {
        PostMessageA(h, WM_KEYDOWN, (WPARAM)arg, 1);
        PostMessageA(h, WM_KEYUP, (WPARAM)arg, 0xC0000001);
    } else if (!strcmp(verb, "close")) {
        PostMessageA(h, WM_CLOSE, 0, 0);
    }
}

/* waits up to ms while keeping our own test window alive */
/* a process still running in the job, or NULL */
static HANDLE job_process(HANDLE job)
{
    struct { JOBOBJECT_BASIC_PROCESS_ID_LIST h; ULONG_PTR more[63]; } list = { 0 };
    if (!QueryInformationJobObject(job, JobObjectBasicProcessIdList, &list, sizeof list, NULL)) return NULL;
    for (DWORD i = 0; i < list.h.NumberOfProcessIdsInList; i++) {
        HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE,
                               (DWORD)list.h.ProcessIdList[i]);
        if (p && WaitForSingleObject(p, 0) == WAIT_TIMEOUT) return p;
        if (p) CloseHandle(p);
    }
    return NULL;
}

static BOOL wait_process(HANDLE proc, DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    for (;;) {
        DWORD now = GetTickCount(), left = (int)(end - now) > 0 ? end - now : 0;
        DWORD r = MsgWaitForMultipleObjects(1, &proc, FALSE, left, QS_ALLINPUT);
        if (r == WAIT_OBJECT_0) return TRUE;
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        if (r == WAIT_TIMEOUT || left == 0) return FALSE;
    }
}

static void save_bmp(HWND hwnd, const char *path)
{
    RECT r;
    GetWindowRect(hwnd, &r);
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB } };
    void *bits;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(dc, bmp);
    BOOL ok = PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT);
    SelectObject(dc, old);
    if (ok) {
        FILE *f = fopen(path, "wb");
        if (f) {
            BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bi.bmiHeader + w * h * 4, 0, 0, sizeof fh + sizeof bi.bmiHeader };
            fwrite(&fh, sizeof fh, 1, f);
            fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f);
            fwrite(bits, 4, (size_t)w * h, f);
            fclose(f);
        }
    }
    DeleteObject(bmp);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
}

typedef struct { const char *dir; double at; int n; } Shot;

/* the texts inside a window (a message box's message and buttons) */
static BOOL CALLBACK each_child(HWND hwnd, LPARAM unused)
{
    char text[512];
    if (IsWindowVisible(hwnd) && GetWindowTextA(hwnd, text, sizeof text) > 0) printf("    text \"%s\"\n", text);
    return TRUE;
}

/* creates the folder and its parents */
static void make_dirs(const char *path)
{
    char p[MAX_PATH];
    lstrcpynA(p, path, MAX_PATH);
    for (char *c = p + 3; *c; c++)
        if (*c == '\\' || *c == '/') {
            char keep = *c;
            *c = 0;
            CreateDirectoryA(p, NULL);
            *c = keep;
        }
    CreateDirectoryA(p, NULL);
}

static BOOL CALLBACK each_window(HWND hwnd, LPARAM lp)
{
    Shot *s = (Shot *)lp;
    DWORD pid;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != g_pid || !IsWindowVisible(hwnd)) return TRUE;
    char title[256], cls[128], path[MAX_PATH];
    RECT r;
    GetWindowTextA(hwnd, title, sizeof title);
    GetClassNameA(hwnd, cls, sizeof cls);
    GetWindowRect(hwnd, &r);
    if (r.right <= r.left || r.bottom <= r.top) return TRUE;
    printf("  window \"%s\" class %s at %ld,%ld %ldx%ld\n", title, cls, r.left, r.top, r.right - r.left, r.bottom - r.top);
    EnumChildWindows(hwnd, each_child, 0);
    if (s->dir) {
        sprintf(path, "%s\\win_%g_%d.bmp", s->dir, s->at, s->n++);
        save_bmp(hwnd, path);
    }
    return TRUE;
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "usage: deskrun <seconds> <shot every s> <output folder> <program> [arguments]\n");
        return 64;
    }
    double seconds = atof(argv[1]), every = atof(argv[2]);
    const char *out = argv[3], *exe = argv[4];
    char cmd[4096], dir[MAX_PATH], desk_name[64];
    snprintf(cmd, sizeof cmd, "\"%s\"", exe);
    for (int i = 5; i < argc; i++) {
        strncat(cmd, " ", sizeof cmd - strlen(cmd) - 1);
        strncat(cmd, argv[i], sizeof cmd - strlen(cmd) - 1);
    }
    lstrcpynA(dir, exe, MAX_PATH);
    char *slash = strrchr(dir, '\\');
    if (slash) *slash = 0;
    make_dirs(out);

    sprintf(desk_name, "deskrun_%lu", GetCurrentProcessId());
    HDESK desk = CreateDesktopA(desk_name, NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!desk) {
        fprintf(stderr, "CreateDesktop failed: %lu\n", GetLastError());
        return 1;
    }
    /* this thread has no windows yet: it can move to the test desktop, where EnumWindows and PrintWindow then work */
    SetThreadDesktop(desk);

    char full_desk[80];
    sprintf(full_desk, "WinSta0\\%s", desk_name);
    STARTUPINFOA si = { sizeof si };
    si.lpDesktop = full_desk;
    PROCESS_INFORMATION pi;
    /* the game lives in a job that ends with this process: if deskrun is killed, the game on the hidden desktop
       (which nobody could see or close) goes too */
    HANDLE job = CreateJobObjectA(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim = { 0 };
    lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof lim);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, slash ? dir : NULL, &si, &pi)) {
        fprintf(stderr, "CreateProcess failed: %lu\n", GetLastError());
        CloseDesktop(desk);
        return 1;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess))
        fprintf(stderr, "AssignProcessToJobObject failed: %lu\n", GetLastError());
    ResumeThread(pi.hThread);
    g_pid = pi.dwProcessId;
    printf("started %s on hidden desktop %s, pid %lu\n", exe, desk_name, g_pid);
    fflush(stdout);

    char env[1024];
    if (GetEnvironmentVariableA("DESKRUN_WINDOW", env, sizeof env)) {
        int x, y, w, h;
        if (sscanf(env, "%d %d %d %d", &x, &y, &w, &h) == 4) {
            HWND tw = CreateWindowExA(0, "STATIC", "deskrun test window", WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, y, w, h,
                                      NULL, NULL, NULL, NULL);
            printf("test window %p at %d,%d %dx%d\n", (void *)tw, x, y, w, h);
        }
    }
    double act_at[32];
    char act[32][160];
    int nact = 0, next_act = 0;
    if (GetEnvironmentVariableA("DESKRUN_ACTIONS", env, sizeof env)) {
        for (char *tok = strtok(env, ";"); tok && nact < 32; tok = strtok(NULL, ";")) {
            char *colon = strchr(tok, ':');
            if (!colon) continue;
            act_at[nact] = atof(tok);
            lstrcpynA(act[nact++], colon + 1, sizeof act[0]);
        }
    }

    DWORD t0 = GetTickCount(), code = STILL_ACTIVE;
    double next = every > 0 ? every : seconds + 1;
    for (;;) {
        double now = (GetTickCount() - t0) / 1000.0;
        double until = next < seconds ? next : seconds;
        if (next_act < nact && act_at[next_act] < until) until = act_at[next_act];
        DWORD wait = until > now ? (DWORD)((until - now) * 1000) : 0;
        if (wait_process(pi.hProcess, wait)) {
            /* a launcher that started the program and left: follow the program, still in the job */
            HANDLE next_proc = job ? job_process(job) : NULL;
            if (!next_proc) break;
            CloseHandle(pi.hProcess);
            pi.hProcess = next_proc;
            g_pid = GetProcessId(next_proc);
            printf("following pid %lu\n", g_pid);
            continue;
        }
        now = (GetTickCount() - t0) / 1000.0;
        if (now >= seconds) break;
        if (next_act < nact && now >= act_at[next_act]) {
            printf("at %g s\n", act_at[next_act]);
            do_action(act[next_act++]);
            fflush(stdout);
            continue;
        }
        if (now < next) continue;
        printf("at %g s\n", next);
        Shot s = { out, next, 0 };
        EnumWindows(each_window, (LPARAM)&s);
        fflush(stdout);
        next += every;
    }
    GetExitCodeProcess(pi.hProcess, &code);
    if (code == STILL_ACTIVE) {
        printf("still running after %g s: ending it\n", seconds);
        Shot s = { NULL, 0, 0 };
        EnumWindows(each_window, (LPARAM)&s);
        TerminateProcess(pi.hProcess, STILL_ACTIVE);
        WaitForSingleObject(pi.hProcess, 5000);
    } else {
        printf("exited after %.1f s with code 0x%08lX\n", (GetTickCount() - t0) / 1000.0, code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseDesktop(desk);
    return (int)code;
}
