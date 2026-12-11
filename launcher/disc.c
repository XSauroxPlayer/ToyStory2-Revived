/* Copies the game from an original Toy Story 2 disc into the game folder, as tools/build.py does for the release
   builder, but per disc and without Python: the release holds only our files, the player brings the disc.

   The source is a disc image (.iso, or a raw .bin/.img/.mdf with 2352-byte sectors) read directly, or a folder:
   the CD drive or a copy of the disc. Written, for a disc in language <l> (told by its executable's PE timestamp):
       toy2_<l>.exe          Setup/Toy2/HD/toy2.exe, unchanged; written last, so it marks a complete import
       data/<l>/...          Setup/Toy2/HD/data (the installed files)
       data/<l>/cd/...       Setup/Toy2/CD (what the game read from the CD: music, films, validate.tta)
   Our ddraw.dll resolves game files through data/<l>, then data/common (where tools/build.py puts what both discs
   share). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "disc.h"

#define SECTOR 2048
#define TS_EN 0x381979b4
#define TS_IT 0x38aaefb0

typedef struct {
    char rel[MAX_PATH];      /* destination under data/<l>/, or "" for the executable */
    char path[MAX_PATH];     /* folder source: full path */
    DWORD lba, size;         /* image source */
} Entry;

typedef struct {
    HANDLE f;
    DWORD raw, offset;       /* bytes per sector in the file and where the 2048 data bytes start */
    Entry *e;
    int n, cap;
    BOOL has_exe;
    Entry exe;
} Source;

/* ---- the files the game needs ---- */

static BOOL skipped(const char *name)
{
    static const char *const suffixes[] = { ".exe", ".bak", ".btm", ".67", ".93", ".cnf" };
    /* leftovers of the developers' tools and of the PlayStation version; toy200.sav is a developer's saved game */
    if (!lstrcmpiA(name, "toy200.sav")) return TRUE;
    const char *dot = strrchr(name, '.');
    for (int i = 0; dot && i < (int)(sizeof suffixes / sizeof *suffixes); i++)
        if (!lstrcmpiA(dot, suffixes[i])) return TRUE;
    return FALSE;
}

static BOOL starts(const char *s, const char *prefix)
{
    int n = lstrlenA(prefix);
    return CompareStringA(LOCALE_INVARIANT, NORM_IGNORECASE, s, min(lstrlenA(s), n), prefix, n) == CSTR_EQUAL;
}

/* takes a file of the disc by its path below Setup/Toy2 ("HD/data/x", "CD/y", "HD/toy2.exe") */
static void add(Source *s, const char *disc, const char *path, DWORD lba, DWORD size)
{
    Entry e = { "", "", lba, size };
    const char *name = strrchr(disc, '/');
    name = name ? name + 1 : disc;
    if (path) lstrcpynA(e.path, path, MAX_PATH);
    if (!lstrcmpiA(disc, "HD/toy2.exe")) {
        s->exe = e;
        s->has_exe = TRUE;
        return;
    }
    if (skipped(name)) return;
    if (starts(disc, "HD/data/")) lstrcpynA(e.rel, disc + 8, MAX_PATH);
    else if (starts(disc, "CD/")) wsprintfA(e.rel, "cd/%s", disc + 3);
    else return;
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 256;
        Entry *grown = s->e ? HeapReAlloc(GetProcessHeap(), 0, s->e, s->cap * sizeof *s->e)
                            : HeapAlloc(GetProcessHeap(), 0, s->cap * sizeof *s->e);
        if (!grown) return;
        s->e = grown;
    }
    s->e[s->n++] = e;
}

/* ---- disc image ---- */

static BOOL read_sectors(Source *s, DWORD lba, DWORD len, BYTE *out)
{
    DWORD got;
    LARGE_INTEGER at;
    if (s->raw == SECTOR) {
        at.QuadPart = (LONGLONG)lba * SECTOR;
        return SetFilePointerEx(s->f, at, NULL, FILE_BEGIN) && ReadFile(s->f, out, len, &got, NULL) && got == len;
    }
    for (DWORD done = 0; done < len; done += SECTOR, lba++) {
        DWORD n = min(SECTOR, len - done);
        at.QuadPart = (LONGLONG)lba * s->raw + s->offset;
        if (!SetFilePointerEx(s->f, at, NULL, FILE_BEGIN) || !ReadFile(s->f, out + done, n, &got, NULL) || got != n)
            return FALSE;
    }
    return TRUE;
}

/* walks an ISO 9660 directory; prefix is the path so far ("" at the root, "Setup/Toy2/HD/" further down) */
static void walk(Source *s, DWORD lba, DWORD size, const char *prefix, BOOL joliet, int depth)
{
    if (depth > 16 || size > 4 << 20) return;
    BYTE *d = HeapAlloc(GetProcessHeap(), 0, size);
    if (!d) return;
    if (read_sectors(s, lba, size, d)) {
        for (DWORD pos = 0; pos < size;) {
            BYTE n = d[pos];
            if (!n) {                             /* records do not cross sectors: on to the next one */
                pos = (pos / SECTOR + 1) * SECTOR;
                continue;
            }
            if (pos + n > size || n < 34) break;
            const BYTE *r = d + pos;
            pos += n;
            BYTE flags = r[25], len = r[32];
            if (len == 1 && (r[33] == 0 || r[33] == 1)) continue;   /* . and .. */
            char name[256];
            if (joliet) {
                WCHAR w[128];
                int k = 0;
                for (; k < len / 2 && k < 127; k++) w[k] = (WCHAR)(r[33 + 2 * k] << 8 | r[34 + 2 * k]);
                w[k] = 0;
                WideCharToMultiByte(CP_ACP, 0, w, -1, name, sizeof name, NULL, NULL);
            } else {
                lstrcpynA(name, (const char *)r + 33, len + 1);
            }
            char *semi = strchr(name, ';');
            if (semi) *semi = 0;
            int l = lstrlenA(name);
            if (l && name[l - 1] == '.') name[l - 1] = 0;
            char path[MAX_PATH];
            if (lstrlenA(prefix) + lstrlenA(name) + 2 >= MAX_PATH) continue;
            wsprintfA(path, "%s%s", prefix, name);
            DWORD extent = *(const DWORD *)(r + 2), length = *(const DWORD *)(r + 10);
            if (flags & 2) {
                /* only Setup/Toy2 and the folders on the way there */
                if (starts("Setup/Toy2/", path) || starts(path, "Setup/Toy2/")) {
                    lstrcatA(path, "/");
                    walk(s, extent, length, path, joliet, depth + 1);
                }
            } else if (starts(path, "Setup/Toy2/")) {
                add(s, path + 11, NULL, extent, length);
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, d);
}

static const char *open_image(Source *s, const char *file)
{
    s->f = CreateFileA(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (s->f == INVALID_HANDLE_VALUE) return "The disc image cannot be opened. / Impossibile aprire l'immagine del disco.";
    /* raw sectors start with a sync pattern: 00, ten FF, 00; then the mode (1: data at 16, 2: data at 24) */
    BYTE head[16];
    DWORD got;
    static const BYTE sync[12] = { 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0 };
    s->raw = SECTOR;
    if (ReadFile(s->f, head, 16, &got, NULL) && got == 16 && !memcmp(head, sync, 12)) {
        s->raw = 2352;
        s->offset = head[15] == 2 ? 24 : 16;
    }
    BYTE vd[SECTOR], root[34];
    BOOL found = FALSE, joliet = FALSE;
    for (DWORD lba = 16; lba < 64 && read_sectors(s, lba, SECTOR, vd); lba++) {
        if (vd[0] == 255 || memcmp(vd + 1, "CD001", 5)) break;
        if (vd[0] == 1 && !found) {
            memcpy(root, vd + 156, 34);
            found = TRUE;
        } else if (vd[0] == 2 && vd[88] == '%' && vd[89] == '/' && (vd[90] == '@' || vd[90] == 'C' || vd[90] == 'E')) {
            memcpy(root, vd + 156, 34);
            found = joliet = TRUE;
        }
    }
    if (!found) return "This is not a CD image (ISO 9660). / Non è un'immagine di CD (ISO 9660).";
    walk(s, *(DWORD *)(root + 2), *(DWORD *)(root + 10), "", joliet, 0);
    return NULL;
}

/* ---- folder: the CD drive or a copy of the disc ---- */

static void walk_folder(Source *s, const char *dir, const char *disc, int depth)
{
    char pattern[MAX_PATH];
    if (depth > 16 || lstrlenA(dir) + 3 >= MAX_PATH) return;
    wsprintfA(pattern, "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!lstrcmpA(fd.cFileName, ".") || !lstrcmpA(fd.cFileName, "..")) continue;
        char path[MAX_PATH], sub[MAX_PATH];
        if (lstrlenA(dir) + lstrlenA(fd.cFileName) + 2 >= MAX_PATH ||
            lstrlenA(disc) + lstrlenA(fd.cFileName) + 2 >= MAX_PATH) continue;
        wsprintfA(path, "%s\\%s", dir, fd.cFileName);
        wsprintfA(sub, "%s%s%s", disc, *disc ? "/" : "", fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) walk_folder(s, path, sub, depth + 1);
        else add(s, sub, path, 0, fd.nFileSizeLow);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static BOOL is_dir(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static const char *open_folder(Source *s, const char *dir)
{
    /* the disc's root, its Setup folder or Setup\Toy2 itself */
    static const char *const below[] = { "\\Setup\\Toy2", "\\Toy2", "" };
    char base[MAX_PATH];
    for (int i = 0; i < 3; i++) {
        lstrcpynA(base, dir, MAX_PATH - 16);
        int l = lstrlenA(base);
        if (l && base[l - 1] == '\\') base[l - 1] = 0;
        lstrcatA(base, below[i]);
        char hd[MAX_PATH];
        wsprintfA(hd, "%s\\HD", base);
        if (is_dir(hd)) {
            walk_folder(s, base, "", 0);
            return NULL;
        }
    }
    return NULL;   /* nothing found: reported as "not a Toy Story 2 disc" */
}

/* ---- copying ---- */

static BOOL make_dirs(char *path)
{
    for (char *p = path + 3; *p; p++) {
        if (*p != '\\') continue;
        *p = 0;
        CreateDirectoryA(path, NULL);
        *p = '\\';
    }
    return TRUE;
}

static BOOL copy_entry(Source *s, const Entry *e, const char *dst, BYTE *buf, DWORD bufsize, DiscProgress progress,
                       void *ctx, ULONGLONG *done, ULONGLONG total)
{
    char path[MAX_PATH];
    lstrcpynA(path, dst, MAX_PATH);
    for (char *p = path; *p; p++) if (*p == '/') *p = '\\';
    make_dirs(path);
    HANDLE in = INVALID_HANDLE_VALUE;
    if (*e->path) {
        in = CreateFileA(e->path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (in == INVALID_HANDLE_VALUE) return FALSE;
    }
    HANDLE out = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL ok = out != INVALID_HANDLE_VALUE;
    for (DWORD pos = 0; ok && pos < e->size;) {
        DWORD n = min(bufsize, e->size - pos), got = 0, put;
        if (*e->path) ok = ReadFile(in, buf, n, &got, NULL) && got == n;
        else ok = read_sectors(s, e->lba + pos / SECTOR, n, buf);
        ok = ok && WriteFile(out, buf, n, &put, NULL) && put == n;
        pos += n;
        *done += n;
        if (progress) progress(*done, total, ctx);
    }
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    if (!ok) DeleteFileA(path);
    return ok;
}

static DWORD pe_timestamp(Source *s)
{
    BYTE head[4096];
    DWORD n = min(sizeof head, s->exe.size), got = 0;
    if (*s->exe.path) {
        HANDLE f = CreateFileA(s->exe.path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) return 0;
        BOOL ok = ReadFile(f, head, n, &got, NULL) && got == n;
        CloseHandle(f);
        if (!ok) return 0;
    } else if (!read_sectors(s, s->exe.lba, n, head)) {
        return 0;
    }
    DWORD pe = *(DWORD *)(head + 0x3c);
    if (n < 64 || pe + 12 > n || memcmp(head + pe, "PE\0\0", 4)) return 0;
    return *(DWORD *)(head + pe + 8);
}

const char *disc_import(const char *src, const char *game_dir, DiscProgress progress, void *ctx, char lang[3])
{
    Source s = { INVALID_HANDLE_VALUE };
    const char *err = is_dir(src) ? open_folder(&s, src) : open_image(&s, src);
    DWORD ts = err ? 0 : s.has_exe ? pe_timestamp(&s) : 0;
    if (!err && ts != TS_EN && ts != TS_IT)
        err = "This is not an English or Italian Toy Story 2 disc. / "
              "Non è un disco di Toy Story 2 in inglese o in italiano.";
    if (!err) {
        lstrcpyA(lang, ts == TS_EN ? "en" : "it");
        ULONGLONG total = s.exe.size, done = 0;
        for (int i = 0; i < s.n; i++) total += s.e[i].size;
        DWORD bufsize = 64 * SECTOR;
        BYTE *buf = HeapAlloc(GetProcessHeap(), 0, bufsize);
        char dst[MAX_PATH];
        for (int i = 0; buf && !err && i < s.n; i++) {
            if (lstrlenA(game_dir) + lstrlenA(s.e[i].rel) + 12 >= MAX_PATH) continue;
            wsprintfA(dst, "%s\\data\\%s\\%s", game_dir, lang, s.e[i].rel);
            if (!copy_entry(&s, &s.e[i], dst, buf, bufsize, progress, ctx, &done, total))
                err = "A file could not be copied: is there room on the disk? / "
                      "Impossibile copiare un file: c'è spazio sul disco?";
        }
        wsprintfA(dst, "%s\\toy2_%s.exe", game_dir, lang);
        if (!buf) err = "Out of memory. / Memoria esaurita.";
        else if (!err && !copy_entry(&s, &s.exe, dst, buf, bufsize, progress, ctx, &done, total))
            err = "The game's executable could not be copied. / Impossibile copiare l'eseguibile del gioco.";
        if (buf) HeapFree(GetProcessHeap(), 0, buf);
    }
    if (s.f != INVALID_HANDLE_VALUE && s.f) CloseHandle(s.f);
    if (s.e) HeapFree(GetProcessHeap(), 0, s.e);
    return err;
}
