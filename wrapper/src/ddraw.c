/* IDirectDraw / IDirectDraw2 / IDirectDraw4, palettes and clippers. The display is virtual: the game's mode becomes
   the size of the picture that present.c scales into its window. */
#include "dd.h"
#include <stdlib.h>

DDraw *g_dd;

void dd_unimplemented(const char *name)
{
    log_once("UNIMPLEMENTED %s", name);
}

/* Modes offered to the game, all 16-bit RGB565 (the game lists only 16-bit modes of 640x480 and up), each shown scaled
   into the window: the 4:3 sizes, then, on a wider monitor, the monitor's shape 480, 600 and 768 lines high, then the
   monitor's own size. The 2D (cockpit gauges, map) has a fixed size in pixels, so the lower modes show it as large
   as in 2002; the 3D is drawn at the screen's resolution in any case. 640x480 stays the first: the game's mode=0. */
static struct { int w, h; } modes[16];
static int nmodes;

static void add_mode(int w, int h)
{
    for (int i = 0; i < nmodes; i++)
        if (modes[i].w == w && modes[i].h == h) return;
    if (nmodes == ARRAYSIZE(modes)) return;
    modes[nmodes].w = w;
    modes[nmodes++].h = h;
}

static void list_modes(void)
{
    static const struct { int w, h; } four3[] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 960 }, { 1600, 1200 } };
    if (nmodes) return;
    /* 4:3 modes only: the game projects every mode as 4:3, so a wider one stretches its picture (the widescreen
       setting widens the 3D instead) */
    int dw = GetSystemMetrics(SM_CXSCREEN), dh = GetSystemMetrics(SM_CYSCREEN);
    for (int i = 0; i < ARRAYSIZE(four3); i++)
        if (i == 0 || (four3[i].w <= dw && four3[i].h <= dh)) add_mode(four3[i].w, four3[i].h);
}

int ddraw_mode_count(void) { list_modes(); return nmodes; }

static void mode_desc(DDSURFACEDESC2 *sd, int w, int h)
{
    memset(sd, 0, sizeof *sd);
    sd->dwSize = sizeof *sd;
    sd->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_REFRESHRATE;
    sd->dwWidth = w;
    sd->dwHeight = h;
    sd->lPitch = w * 2;
    sd->dwRefreshRate = 60;
    sd->ddpfPixelFormat.dwSize = sizeof sd->ddpfPixelFormat;
    sd->ddpfPixelFormat.dwFlags = DDPF_RGB;
    sd->ddpfPixelFormat.dwRGBBitCount = 16;
    sd->ddpfPixelFormat.dwRBitMask = 0xF800;
    sd->ddpfPixelFormat.dwGBitMask = 0x07E0;
    sd->ddpfPixelFormat.dwBBitMask = 0x001F;
}

/* ---- IUnknown, shared by every interface of the object ---- */

HRESULT ddraw_query(DDraw *dd, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirectDraw)) *out = &dd->dd1;
    else if (IsEqualGUID(iid, &IID_IDirectDraw2)) *out = &dd->dd2;
    else if (IsEqualGUID(iid, &IID_IDirectDraw4)) *out = &dd->dd4;
    else if (IsEqualGUID(iid, &IID_IDirect3D2)) *out = &dd->d3d2;
    else if (IsEqualGUID(iid, &IID_IDirect3D3)) *out = &dd->d3d3;
    else {
        *out = NULL;
        log_once("DirectDraw::QueryInterface %s: not supported", fmt_guid(iid));
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&dd->ref);
    return S_OK;
}

ULONG ddraw_release(DDraw *dd)
{
    LONG r = InterlockedDecrement(&dd->ref);
    if (r == 0) {
        log_debug("DirectDraw %p destroyed", dd);
        if (g_dd == dd) g_dd = NULL;
        free(dd);
    }
    return r;
}

#define DD1(p) CONTAINER(p, DDraw, dd1)
#define DD2(p) CONTAINER(p, DDraw, dd2)
#define DD4(p) CONTAINER(p, DDraw, dd4)

static HRESULT WINAPI dd1_QueryInterface(void *s, REFIID iid, void **out) { return ddraw_query(DD1(s), iid, out); }
static ULONG WINAPI dd1_AddRef(void *s) { return InterlockedIncrement(&DD1(s)->ref); }
static ULONG WINAPI dd1_Release(void *s) { return ddraw_release(DD1(s)); }
static HRESULT WINAPI dd2_QueryInterface(void *s, REFIID iid, void **out) { return ddraw_query(DD2(s), iid, out); }
static ULONG WINAPI dd2_AddRef(void *s) { return InterlockedIncrement(&DD2(s)->ref); }
static ULONG WINAPI dd2_Release(void *s) { return ddraw_release(DD2(s)); }
static HRESULT WINAPI dd4_QueryInterface(void *s, REFIID iid, void **out) { return ddraw_query(DD4(s), iid, out); }
static ULONG WINAPI dd4_AddRef(void *s) { return InterlockedIncrement(&DD4(s)->ref); }
static ULONG WINAPI dd4_Release(void *s) { return ddraw_release(DD4(s)); }

/* ---- methods (implemented once, on the DDraw object) ---- */

static HRESULT do_CreateClipper(DDraw *dd, DWORD flags, void **out, IUnknown *outer)
{
    Clipper *c;
    HRESULT hr = clipper_create(&c);
    *out = SUCCEEDED(hr) ? &c->iface : NULL;
    return hr;
}

static HRESULT do_CreatePalette(DDraw *dd, DWORD flags, PALETTEENTRY *entries, void **out, IUnknown *outer)
{
    Palette *p;
    HRESULT hr = palette_create(flags, entries, &p);
    *out = SUCCEEDED(hr) ? &p->iface : NULL;
    return hr;
}

/* DDSURFACEDESC and DDSURFACEDESC2 have the same fields up to ddsCaps.dwCaps: surface_create reads only those,
   plus ddsCaps.dwCaps2 when the description is a DDSURFACEDESC2. */
static HRESULT do_CreateSurface(DDraw *dd, DDSURFACEDESC2 *sd, void **out, BOOL v4)
{
    Surface *s;
    DDSURFACEDESC2 d;
    memset(&d, 0, sizeof d);
    memcpy(&d, sd, min(sd->dwSize, sizeof d));
    HRESULT hr = surface_create(dd, &d, &s);
    *out = SUCCEEDED(hr) ? (v4 ? &s->dds4 : &s->dds) : NULL;
    log_debug("CreateSurface %s => 0x%08lx %p", fmt_sd(sd), (unsigned long)hr, *out);
    return hr;
}

static HRESULT do_EnumDisplayModes(DDraw *dd, DWORD flags, DDSURFACEDESC *filter, void *ctx, LPDDENUMMODESCALLBACK cb, BOOL v4)
{
    list_modes();
    for (int i = 0; i < nmodes; i++) {
        DDSURFACEDESC2 sd;
        mode_desc(&sd, modes[i].w, modes[i].h);
        if (!v4) sd.dwSize = sizeof(DDSURFACEDESC);
        if (filter && (filter->dwFlags & DDSD_WIDTH) && filter->dwWidth != sd.dwWidth) continue;
        if (filter && (filter->dwFlags & DDSD_HEIGHT) && filter->dwHeight != sd.dwHeight) continue;
        if (filter && (filter->dwFlags & DDSD_PIXELFORMAT) && filter->ddpfPixelFormat.dwRGBBitCount != 16) continue;
        if (cb((DDSURFACEDESC *)&sd, ctx) == DDENUMRET_CANCEL) break;
    }
    return DD_OK;
}

static HRESULT do_GetCaps(DDraw *dd, DDCAPS *drv, DDCAPS *hel)
{
    DDCAPS c;
    memset(&c, 0, sizeof c);
    c.dwSize = sizeof c;
    c.dwCaps = DDCAPS_3D | DDCAPS_BLT | DDCAPS_BLTCOLORFILL | DDCAPS_BLTDEPTHFILL | DDCAPS_BLTSTRETCH |
               DDCAPS_COLORKEY | DDCAPS_CANBLTSYSMEM | DDCAPS_CANCLIP | DDCAPS_CANCLIPSTRETCHED | DDCAPS_PALETTE;
    c.dwCaps2 = DDCAPS2_NOPAGELOCKREQUIRED | DDCAPS2_WIDESURFACES;
    c.dwCKeyCaps = DDCKEYCAPS_SRCBLT;
    c.dwPalCaps = DDPCAPS_8BIT | DDPCAPS_ALLOW256;
    c.dwZBufferBitDepths = DDBD_16;
    c.dwVidMemTotal = c.dwVidMemFree = 256 << 20;
    c.ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_BACKBUFFER | DDSCAPS_COMPLEX | DDSCAPS_FLIP | DDSCAPS_FRONTBUFFER |
                       DDSCAPS_OFFSCREENPLAIN | DDSCAPS_PALETTE | DDSCAPS_PRIMARYSURFACE | DDSCAPS_SYSTEMMEMORY |
                       DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_ZBUFFER | DDSCAPS_LOCALVIDMEM | DDSCAPS_MIPMAP;
    for (int i = 0; i < 2; i++) {
        DDCAPS *d = i ? hel : drv;
        if (!d) continue;
        DWORD size = d->dwSize && d->dwSize < sizeof c ? d->dwSize : sizeof c;
        memcpy(d, &c, size);
        d->dwSize = size;
    }
    return DD_OK;
}

static HRESULT do_GetDisplayMode(DDraw *dd, DDSURFACEDESC *sd)
{
    int w = dd->width ? dd->width : 640, h = dd->height ? dd->height : 480;
    DDSURFACEDESC2 m;
    mode_desc(&m, w, h);
    DWORD size = sd->dwSize && sd->dwSize <= sizeof m ? sd->dwSize : sizeof(DDSURFACEDESC);
    memcpy(sd, &m, size);
    sd->dwSize = size;
    return DD_OK;
}

static HRESULT do_SetCooperativeLevel(DDraw *dd, HWND hwnd, DWORD flags)
{
    log_debug("SetCooperativeLevel hwnd %p flags 0x%lx", hwnd, flags);
    if (hwnd) dd->hwnd = hwnd;
    dd->coop = flags;
    return DD_OK;
}

static HRESULT do_SetDisplayMode(DDraw *dd, DWORD w, DWORD h, DWORD bpp)
{
    log_debug("SetDisplayMode %lux%lux%lu", w, h, bpp);
    if (bpp != 16) return DDERR_INVALIDMODE;
    dd->width = w;
    dd->height = h;
    dd->bpp = bpp;
    present_set_mode(dd->hwnd, w, h);
    return DD_OK;
}

static HRESULT WINAPI dd1_Compact(void *s) { return DD_OK; }
static HRESULT WINAPI dd1_CreateClipper(void *s, DWORD f, void **o, IUnknown *u) { return do_CreateClipper(DD1(s), f, o, u); }
static HRESULT WINAPI dd1_CreatePalette(void *s, DWORD f, PALETTEENTRY *e, void **o, IUnknown *u) { return do_CreatePalette(DD1(s), f, e, o, u); }
static HRESULT WINAPI dd1_CreateSurface(void *s, DDSURFACEDESC *sd, void **o, IUnknown *u) { return do_CreateSurface(DD1(s), (DDSURFACEDESC2 *)sd, o, FALSE); }
UNIMPL2(dd1_DuplicateSurface)
static HRESULT WINAPI dd1_EnumDisplayModes(void *s, DWORD f, DDSURFACEDESC *sd, void *ctx, LPDDENUMMODESCALLBACK cb) { return do_EnumDisplayModes(DD1(s), f, sd, ctx, cb, FALSE); }
UNIMPL4(dd1_EnumSurfaces)
static HRESULT WINAPI dd1_FlipToGDISurface(void *s) { return DD_OK; }
static HRESULT WINAPI dd1_GetCaps(void *s, DDCAPS *a, DDCAPS *b) { return do_GetCaps(DD1(s), a, b); }
static HRESULT WINAPI dd1_GetDisplayMode(void *s, DDSURFACEDESC *sd) { return do_GetDisplayMode(DD1(s), sd); }
static HRESULT WINAPI dd1_GetFourCCCodes(void *s, DWORD *n, DWORD *codes) { if (n) *n = 0; return DD_OK; }
static HRESULT WINAPI dd1_GetGDISurface(void *s, void **o)
{
    DDraw *dd = DD1(s);
    if (!dd->primary) { *o = NULL; return DDERR_NOTFOUND; }
    surface_addref(dd->primary);
    *o = &dd->primary->dds;
    return DD_OK;
}
static HRESULT WINAPI dd1_GetMonitorFrequency(void *s, DWORD *f) { *f = 60; return DD_OK; }
static HRESULT WINAPI dd1_GetScanLine(void *s, DWORD *l) { *l = 0; return DD_OK; }
static HRESULT WINAPI dd1_GetVerticalBlankStatus(void *s, BOOL *b) { *b = TRUE; return DD_OK; }
static HRESULT WINAPI dd1_Initialize(void *s, GUID *g) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI dd1_RestoreDisplayMode(void *s) { return DD_OK; }
static HRESULT WINAPI dd1_SetCooperativeLevel(void *s, HWND h, DWORD f) { return do_SetCooperativeLevel(DD1(s), h, f); }
static HRESULT WINAPI dd1_SetDisplayMode(void *s, DWORD w, DWORD h, DWORD bpp) { return do_SetDisplayMode(DD1(s), w, h, bpp); }
static HRESULT WINAPI dd1_WaitForVerticalBlank(void *s, DWORD f, HANDLE e) { return DD_OK; }

static HRESULT WINAPI dd2_SetDisplayMode(void *s, DWORD w, DWORD h, DWORD bpp, DWORD refresh, DWORD flags)
{
    return do_SetDisplayMode(DD2(s), w, h, bpp);
}

static HRESULT WINAPI dd2_GetAvailableVidMem(void *s, DDSCAPS *caps, DWORD *total, DWORD *free_)
{
    if (total) *total = 64 << 20;
    if (free_) *free_ = 48 << 20;
    return DD_OK;
}

/* IDirectDraw2 methods are the IDirectDraw ones but `this` points at dd2: thin adapters. */
static HRESULT WINAPI dd2_Compact(void *s) { return DD_OK; }
static HRESULT WINAPI dd2_CreateClipper(void *s, DWORD f, void **o, IUnknown *u) { return do_CreateClipper(DD2(s), f, o, u); }
static HRESULT WINAPI dd2_CreatePalette(void *s, DWORD f, PALETTEENTRY *e, void **o, IUnknown *u) { return do_CreatePalette(DD2(s), f, e, o, u); }
static HRESULT WINAPI dd2_CreateSurface(void *s, DDSURFACEDESC *sd, void **o, IUnknown *u) { return do_CreateSurface(DD2(s), (DDSURFACEDESC2 *)sd, o, FALSE); }
UNIMPL2(dd2_DuplicateSurface)
static HRESULT WINAPI dd2_EnumDisplayModes(void *s, DWORD f, DDSURFACEDESC *sd, void *ctx, LPDDENUMMODESCALLBACK cb) { return do_EnumDisplayModes(DD2(s), f, sd, ctx, cb, FALSE); }
UNIMPL4(dd2_EnumSurfaces)
static HRESULT WINAPI dd2_GetCaps(void *s, DDCAPS *a, DDCAPS *b) { return do_GetCaps(DD2(s), a, b); }
static HRESULT WINAPI dd2_GetDisplayMode(void *s, DDSURFACEDESC *sd) { return do_GetDisplayMode(DD2(s), sd); }
static HRESULT WINAPI dd2_GetGDISurface(void *s, void **o) { return dd1_GetGDISurface(&DD2(s)->dd1, o); }
static HRESULT WINAPI dd2_SetCooperativeLevel(void *s, HWND h, DWORD f) { return do_SetCooperativeLevel(DD2(s), h, f); }

/* IDirectDraw4: the same, with DDSURFACEDESC2 and IDirectDrawSurface4 */
static HRESULT WINAPI dd4_Compact(void *s) { return DD_OK; }
static HRESULT WINAPI dd4_CreateClipper(void *s, DWORD f, void **o, IUnknown *u) { return do_CreateClipper(DD4(s), f, o, u); }
static HRESULT WINAPI dd4_CreatePalette(void *s, DWORD f, PALETTEENTRY *e, void **o, IUnknown *u) { return do_CreatePalette(DD4(s), f, e, o, u); }
static HRESULT WINAPI dd4_CreateSurface(void *s, DDSURFACEDESC2 *sd, void **o, IUnknown *u) { return do_CreateSurface(DD4(s), sd, o, TRUE); }
UNIMPL2(dd4_DuplicateSurface)
static HRESULT WINAPI dd4_EnumDisplayModes(void *s, DWORD f, DDSURFACEDESC2 *sd, void *ctx, LPDDENUMMODESCALLBACK2 cb)
{
    return do_EnumDisplayModes(DD4(s), f, (DDSURFACEDESC *)sd, ctx, (LPDDENUMMODESCALLBACK)cb, TRUE);
}
UNIMPL4(dd4_EnumSurfaces)
static HRESULT WINAPI dd4_GetCaps(void *s, DDCAPS *a, DDCAPS *b) { return do_GetCaps(DD4(s), a, b); }
static HRESULT WINAPI dd4_GetDisplayMode(void *s, DDSURFACEDESC2 *sd) { return do_GetDisplayMode(DD4(s), (DDSURFACEDESC *)sd); }
static HRESULT WINAPI dd4_GetGDISurface(void *s, void **o)
{
    DDraw *dd = DD4(s);
    if (!dd->primary) { *o = NULL; return DDERR_NOTFOUND; }
    surface_addref(dd->primary);
    *o = &dd->primary->dds4;
    return DD_OK;
}
static HRESULT WINAPI dd4_SetCooperativeLevel(void *s, HWND h, DWORD f) { return do_SetCooperativeLevel(DD4(s), h, f); }
static HRESULT WINAPI dd4_SetDisplayMode(void *s, DWORD w, DWORD h, DWORD bpp, DWORD refresh, DWORD flags)
{
    return do_SetDisplayMode(DD4(s), w, h, bpp);
}
static HRESULT WINAPI dd4_GetAvailableVidMem(void *s, DDSCAPS2 *caps, DWORD *total, DWORD *free_)
{
    if (total) *total = 256 << 20;
    if (free_) *free_ = 192 << 20;
    return DD_OK;
}
UNIMPL2(dd4_GetSurfaceFromDC)
static HRESULT WINAPI dd4_RestoreAllSurfaces(void *s) { return DD_OK; }
static HRESULT WINAPI dd4_TestCooperativeLevel(void *s) { return DD_OK; }
static HRESULT WINAPI dd4_GetDeviceIdentifier(void *s, DDDEVICEIDENTIFIER *id, DWORD flags)
{
    memset(id, 0, sizeof *id);
    lstrcpyA(id->szDriver, "ddraw.dll");
    lstrcpyA(id->szDescription, "Toy Story 2 Revived (Direct3D 11)");
    id->liDriverVersion.QuadPart = 0x0004000600000000LL; /* 4.6.0.0: a DirectX 6 driver */
    return DD_OK;
}

static const void *const dd1_vtbl[] = {
    dd1_QueryInterface, dd1_AddRef, dd1_Release, dd1_Compact, dd1_CreateClipper, dd1_CreatePalette,
    dd1_CreateSurface, dd1_DuplicateSurface, dd1_EnumDisplayModes, dd1_EnumSurfaces, dd1_FlipToGDISurface,
    dd1_GetCaps, dd1_GetDisplayMode, dd1_GetFourCCCodes, dd1_GetGDISurface, dd1_GetMonitorFrequency,
    dd1_GetScanLine, dd1_GetVerticalBlankStatus, dd1_Initialize, dd1_RestoreDisplayMode,
    dd1_SetCooperativeLevel, dd1_SetDisplayMode, dd1_WaitForVerticalBlank,
};

static const void *const dd2_vtbl[] = {
    dd2_QueryInterface, dd2_AddRef, dd2_Release, dd2_Compact, dd2_CreateClipper, dd2_CreatePalette,
    dd2_CreateSurface, dd2_DuplicateSurface, dd2_EnumDisplayModes, dd2_EnumSurfaces, dd1_FlipToGDISurface,
    dd2_GetCaps, dd2_GetDisplayMode, dd1_GetFourCCCodes, dd2_GetGDISurface, dd1_GetMonitorFrequency,
    dd1_GetScanLine, dd1_GetVerticalBlankStatus, dd1_Initialize, dd1_RestoreDisplayMode,
    dd2_SetCooperativeLevel, dd2_SetDisplayMode, dd1_WaitForVerticalBlank, dd2_GetAvailableVidMem,
};

static const void *const dd4_vtbl[] = {
    dd4_QueryInterface, dd4_AddRef, dd4_Release, dd4_Compact, dd4_CreateClipper, dd4_CreatePalette,
    dd4_CreateSurface, dd4_DuplicateSurface, dd4_EnumDisplayModes, dd4_EnumSurfaces, dd1_FlipToGDISurface,
    dd4_GetCaps, dd4_GetDisplayMode, dd1_GetFourCCCodes, dd4_GetGDISurface, dd1_GetMonitorFrequency,
    dd1_GetScanLine, dd1_GetVerticalBlankStatus, dd1_Initialize, dd1_RestoreDisplayMode,
    dd4_SetCooperativeLevel, dd4_SetDisplayMode, dd1_WaitForVerticalBlank, dd4_GetAvailableVidMem,
    dd4_GetSurfaceFromDC, dd4_RestoreAllSurfaces, dd4_TestCooperativeLevel, dd4_GetDeviceIdentifier,
};

HRESULT ddraw_create(DDraw **out)
{
    DDraw *dd = calloc(1, sizeof *dd);
    dd->dd1.vtbl = dd1_vtbl;
    dd->dd2.vtbl = dd2_vtbl;
    dd->dd4.vtbl = dd4_vtbl;
    dd->d3d2.vtbl = d3d2_vtbl;
    dd->d3d3.vtbl = d3d3_vtbl;
    dd->ref = 1;
    g_dd = dd;
    *out = dd;
    return DD_OK;
}

/* ---- palettes ---- */

#define PAL(p) CONTAINER(p, Palette, iface)

static void palette_convert(Palette *p)
{
    for (int i = 0; i < 256; i++) p->rgb565[i] = rgb_to_565(p->entries[i].peRed, p->entries[i].peGreen, p->entries[i].peBlue);
}

static HRESULT WINAPI pal_QueryInterface(void *s, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirectDrawPalette)) {
        InterlockedIncrement(&PAL(s)->ref);
        *out = s;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI pal_AddRef(void *s) { return InterlockedIncrement(&PAL(s)->ref); }
void palette_release(Palette *p)
{
    if (!InterlockedDecrement(&p->ref)) free(p);
}
static ULONG WINAPI pal_Release(void *s)
{
    LONG r = PAL(s)->ref - 1;
    palette_release(PAL(s));
    return r;
}
static HRESULT WINAPI pal_GetCaps(void *s, DWORD *caps) { *caps = DDPCAPS_8BIT | DDPCAPS_ALLOW256; return DD_OK; }
static HRESULT WINAPI pal_GetEntries(void *s, DWORD flags, DWORD first, DWORD count, PALETTEENTRY *e)
{
    if (first + count > 256) return DDERR_INVALIDPARAMS;
    memcpy(e, PAL(s)->entries + first, count * sizeof *e);
    return DD_OK;
}
static HRESULT WINAPI pal_Initialize(void *s, void *dd, DWORD f, PALETTEENTRY *e) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI pal_SetEntries(void *s, DWORD flags, DWORD first, DWORD count, PALETTEENTRY *e)
{
    if (first + count > 256) return DDERR_INVALIDPARAMS;
    memcpy(PAL(s)->entries + first, e, count * sizeof *e);
    palette_convert(PAL(s));
    PAL(s)->version++;
    return DD_OK;
}

static const void *const pal_vtbl[] = {
    pal_QueryInterface, pal_AddRef, pal_Release, pal_GetCaps, pal_GetEntries, pal_Initialize, pal_SetEntries,
};

Palette *palette_from(void *iface)
{
    return iface && ((Iface *)iface)->vtbl == pal_vtbl ? PAL(iface) : NULL;
}

HRESULT palette_create(DWORD flags, const PALETTEENTRY *entries, Palette **out)
{
    Palette *p = calloc(1, sizeof *p);
    p->iface.vtbl = pal_vtbl;
    p->ref = 1;
    if (entries) memcpy(p->entries, entries, (flags & DDPCAPS_8BIT ? 256 : 16) * sizeof *entries);
    palette_convert(p);
    *out = p;
    return DD_OK;
}

/* ---- clippers: only remember the window ---- */

#define CLIP(p) CONTAINER(p, Clipper, iface)

static HRESULT WINAPI clip_QueryInterface(void *s, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirectDrawClipper)) {
        InterlockedIncrement(&CLIP(s)->ref);
        *out = s;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI clip_AddRef(void *s) { return InterlockedIncrement(&CLIP(s)->ref); }
void clipper_release(Clipper *c)
{
    if (!InterlockedDecrement(&c->ref)) free(c);
}
static ULONG WINAPI clip_Release(void *s)
{
    LONG r = CLIP(s)->ref - 1;
    clipper_release(CLIP(s));
    return r;
}
UNIMPL3(clip_GetClipList)
static HRESULT WINAPI clip_GetHWnd(void *s, HWND *h) { *h = CLIP(s)->hwnd; return DD_OK; }
static HRESULT WINAPI clip_Initialize(void *s, void *dd, DWORD f) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI clip_IsClipListChanged(void *s, BOOL *b) { *b = FALSE; return DD_OK; }
static HRESULT WINAPI clip_SetClipList(void *s, RGNDATA *r, DWORD f) { return DD_OK; }
static HRESULT WINAPI clip_SetHWnd(void *s, DWORD f, HWND h) { CLIP(s)->hwnd = h; return DD_OK; }

static const void *const clip_vtbl[] = {
    clip_QueryInterface, clip_AddRef, clip_Release, clip_GetClipList, clip_GetHWnd, clip_Initialize,
    clip_IsClipListChanged, clip_SetClipList, clip_SetHWnd,
};

HRESULT clipper_create(Clipper **out)
{
    Clipper *c = calloc(1, sizeof *c);
    c->iface.vtbl = clip_vtbl;
    c->ref = 1;
    *out = c;
    return DD_OK;
}
