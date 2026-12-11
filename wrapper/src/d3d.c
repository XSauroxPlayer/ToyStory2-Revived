/* IDirect3D2 / IDirect3D3 (on the DirectDraw object), IDirect3DDevice2 / IDirect3DDevice3,
   IDirect3DViewport2 / 3, IDirect3DMaterial2 / 3, IDirect3DLight. Drawing goes to raster.c.
   Direct3D 6 texture stages are turned into the Direct3D 5 render states raster.c and gpu.c understand. */
#include "dd.h"
#include <stdlib.h>
#include <math.h>

#define D3D2(p) CONTAINER(p, DDraw, d3d2)
#define D3D3(p) CONTAINER(p, DDraw, d3d3)
#define DEV(p) CONTAINER(p, Device, iface)
#define DEV3(p) CONTAINER(p, Device, iface3)
#define VP(p) CONTAINER(p, Viewport, iface)
#define MAT(p) CONTAINER(p, Material, iface)
#define LIGHT(p) CONTAINER(p, Light, iface)

static const void *const dev_vtbl[33], *const dev3_vtbl[42], *const vp_vtbl[21], *const mat_vtbl[6], *const light_vtbl[6];

/* ---- device description ---- */

static void fill_primcaps(D3DPRIMCAPS *c)
{
    memset(c, 0, sizeof *c);
    c->dwSize = sizeof *c;
    c->dwMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW;
    c->dwRasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_SUBPIXEL | D3DPRASTERCAPS_FOGVERTEX;
    c->dwZCmpCaps = c->dwAlphaCmpCaps = 0xFF;
    c->dwSrcBlendCaps = c->dwDestBlendCaps = 0x1FFF;
    c->dwShadeCaps = D3DPSHADECAPS_COLORFLATRGB | D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARFLATRGB |
                     D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAFLATBLEND | D3DPSHADECAPS_ALPHAGOURAUDBLEND |
                     D3DPSHADECAPS_FOGFLAT | D3DPSHADECAPS_FOGGOURAUD;
    c->dwTextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TRANSPARENCY;
    c->dwTextureFilterCaps = D3DPTFILTERCAPS_NEAREST | D3DPTFILTERCAPS_LINEAR;
    c->dwTextureBlendCaps = D3DPTBLENDCAPS_DECAL | D3DPTBLENDCAPS_MODULATE | D3DPTBLENDCAPS_DECALALPHA |
                            D3DPTBLENDCAPS_MODULATEALPHA | D3DPTBLENDCAPS_COPY | D3DPTBLENDCAPS_ADD;
    c->dwTextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP;
}

/* hardware: the HAL device's description (hw) or the software one (hel); dx6: with the Direct3D 6 fields */
static void fill_devdesc(D3DDEVICEDESC *d, BOOL present, BOOL dx6)
{
    memset(d, 0, sizeof *d);
    d->dwSize = dx6 ? sizeof *d : offsetof(D3DDEVICEDESC, dwMaxTextureRepeat); /* the DirectX 6 or 5 size */
    if (!present) return;
    d->dwFlags = D3DDD_COLORMODEL | D3DDD_DEVCAPS | D3DDD_TRANSFORMCAPS | D3DDD_LIGHTINGCAPS | D3DDD_BCLIPPING |
                 D3DDD_LINECAPS | D3DDD_TRICAPS | D3DDD_DEVICERENDERBITDEPTH | D3DDD_DEVICEZBUFFERBITDEPTH |
                 D3DDD_MAXBUFFERSIZE | D3DDD_MAXVERTEXCOUNT;
    d->dcmColorModel = D3DCOLOR_RGB;
    d->dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                   D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX |
                   D3DDEVCAPS_CANRENDERAFTERFLIP;
    d->dtcTransformCaps.dwSize = sizeof d->dtcTransformCaps;
    d->dtcTransformCaps.dwCaps = D3DTRANSFORMCAPS_CLIP;
    d->bClipping = TRUE;
    d->dlcLightingCaps.dwSize = sizeof d->dlcLightingCaps;
    d->dlcLightingCaps.dwCaps = D3DLIGHTCAPS_POINT | D3DLIGHTCAPS_SPOT | D3DLIGHTCAPS_DIRECTIONAL;
    d->dlcLightingCaps.dwLightingModel = D3DLIGHTINGMODEL_RGB;
    d->dlcLightingCaps.dwNumLights = MAX_LIGHTS;
    fill_primcaps(&d->dpcLineCaps);
    fill_primcaps(&d->dpcTriCaps);
    d->dwDeviceRenderBitDepth = DDBD_16;
    d->dwDeviceZBufferBitDepth = DDBD_16;
    d->dwMaxVertexCount = 65535;
    d->dwMinTextureWidth = d->dwMinTextureHeight = 1;
    d->dwMaxTextureWidth = d->dwMaxTextureHeight = 2048;
    if (!dx6) return;
    d->dwMaxTextureRepeat = 2048;
    d->dwMaxTextureAspectRatio = 2048;
    d->dwMaxAnisotropy = 1;
    d->dvGuardBandLeft = d->dvGuardBandTop = -4096;
    d->dvGuardBandRight = d->dvGuardBandBottom = 4096;
    d->dwFVFCaps = 1; /* one set of texture coordinates */
    d->dwTextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 | D3DTEXOPCAPS_SELECTARG2 |
                         D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_ADD;
    d->wMaxTextureBlendStages = 1;
    d->wMaxSimultaneousTextures = 1;
    d->dpcTriCaps.dwTextureFilterCaps |= D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR |
                                         D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR;
    d->dpcTriCaps.dwRasterCaps |= D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_ZBIAS;
    d->dpcLineCaps = d->dpcTriCaps;
}

static void copy_desc(D3DDEVICEDESC *dst, const D3DDEVICEDESC *src)
{
    if (!dst) return;
    DWORD size = dst->dwSize && dst->dwSize < src->dwSize ? dst->dwSize : src->dwSize;
    memcpy(dst, src, size);
    dst->dwSize = size;
}

/* ---- material handles ---- */

#define MAX_MATERIALS 4096
static Material *g_materials[MAX_MATERIALS];

Material *material_from_handle(DWORD h) { return h && h < MAX_MATERIALS ? g_materials[h] : NULL; }

/* ---- IDirect3D2 ---- */

static HRESULT WINAPI d3d_QueryInterface(void *s, REFIID iid, void **out) { return ddraw_query(D3D2(s), iid, out); }
static ULONG WINAPI d3d_AddRef(void *s) { return InterlockedIncrement(&D3D2(s)->ref); }
static ULONG WINAPI d3d_Release(void *s) { return ddraw_release(D3D2(s)); }

static HRESULT WINAPI d3d_EnumDevices(void *s, LPD3DENUMDEVICESCALLBACK cb, void *ctx)
{
    D3DDEVICEDESC full, none;
    fill_devdesc(&full, TRUE, FALSE);
    fill_devdesc(&none, FALSE, FALSE);
    /* The game picks the primary driver's RGB device unless a 3Dfx-style secondary driver has a HAL one, and
       treats a device as hardware (blending, shadows, filtering) when its hardware description is filled.
       So both devices get the full hardware description. The game keeps the GUID pointers: they must stay valid. */
    static GUID hal, rgb;
    hal = IID_IDirect3DHALDevice;
    rgb = IID_IDirect3DRGBDevice;
    if (cb(&hal, "Toy Story 2 Revived renderer", "Direct3D HAL", &full, &none, ctx) == D3DENUMRET_CANCEL) return D3D_OK;
    cb(&rgb, "Toy Story 2 Revived renderer", "RGB Emulation", &full, &none, ctx);
    return D3D_OK;
}

static HRESULT WINAPI d3d_CreateLight(void *s, void **out, IUnknown *outer)
{
    Light *l = calloc(1, sizeof *l);
    l->iface.vtbl = light_vtbl;
    l->ref = 1;
    *out = &l->iface;
    return D3D_OK;
}

static HRESULT WINAPI d3d_CreateMaterial(void *s, void **out, IUnknown *outer)
{
    Material *m = calloc(1, sizeof *m);
    m->iface.vtbl = mat_vtbl;
    m->ref = 1;
    m->m.dwSize = sizeof m->m;
    *out = &m->iface;
    return D3D_OK;
}

static HRESULT WINAPI d3d_CreateViewport(void *s, void **out, IUnknown *outer)
{
    Viewport *v = calloc(1, sizeof *v);
    v->iface.vtbl = vp_vtbl;
    v->ref = 1;
    *out = &v->iface;
    return D3D_OK;
}

static HRESULT WINAPI d3d_FindDevice(void *s, D3DFINDDEVICESEARCH *search, D3DFINDDEVICERESULT *res)
{
    D3DFINDDEVICERESULT r;
    memset(&r, 0, sizeof r);
    r.dwSize = res->dwSize;
    r.guid = IID_IDirect3DHALDevice;
    BOOL dx6 = res->dwSize >= sizeof r;
    fill_devdesc(&r.ddHwDesc, TRUE, dx6);
    fill_devdesc(&r.ddSwDesc, FALSE, dx6);
    memcpy(res, &r, min(res->dwSize, sizeof r));
    return D3D_OK;
}

static void stages_reset(Device *d);

static Device *device_create(DDraw *dd, Surface *target)
{
    Device *d = calloc(1, sizeof *d);
    d->iface.vtbl = dev_vtbl;
    d->iface3.vtbl = dev3_vtbl;
    d->ref = 1;
    d->dd = dd;
    InterlockedIncrement(&d->dd->ref);
    d->target = target;
    surface_addref(target);
    DWORD *rs = d->rs;
    rs[D3DRENDERSTATE_TEXTUREADDRESS] = rs[D3DRENDERSTATE_TEXTUREADDRESSU] = rs[D3DRENDERSTATE_TEXTUREADDRESSV] = D3DTADDRESS_WRAP;
    rs[D3DRENDERSTATE_TEXTUREPERSPECTIVE] = TRUE;
    rs[D3DRENDERSTATE_ZENABLE] = target->zbuffer != NULL;
    rs[D3DRENDERSTATE_FILLMODE] = D3DFILL_SOLID;
    rs[D3DRENDERSTATE_SHADEMODE] = D3DSHADE_GOURAUD;
    rs[D3DRENDERSTATE_ZWRITEENABLE] = TRUE;
    rs[D3DRENDERSTATE_LASTPIXEL] = TRUE;
    rs[D3DRENDERSTATE_TEXTUREMAG] = rs[D3DRENDERSTATE_TEXTUREMIN] = D3DFILTER_NEAREST;
    rs[D3DRENDERSTATE_SRCBLEND] = D3DBLEND_ONE;
    rs[D3DRENDERSTATE_DESTBLEND] = D3DBLEND_ZERO;
    rs[D3DRENDERSTATE_TEXTUREMAPBLEND] = D3DTBLEND_MODULATE;
    rs[D3DRENDERSTATE_CULLMODE] = D3DCULL_CCW;
    rs[D3DRENDERSTATE_ZFUNC] = D3DCMP_LESSEQUAL;
    rs[D3DRENDERSTATE_ALPHAFUNC] = D3DCMP_ALWAYS;
    rs[D3DRENDERSTATE_SPECULARENABLE] = TRUE;
    d->ls[D3DLIGHTSTATE_COLORMODEL] = D3DCOLOR_RGB;
    D3DMATRIX id = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    d->world = d->view = d->proj = id;
    d->ls[8] = TRUE;                    /* D3DLIGHTSTATE_COLORVERTEX (Direct3D 6): on by default */
    stages_reset(d);
    return d;
}

static HRESULT WINAPI d3d_CreateDevice(void *s, REFCLSID guid, void *surface, void **out)
{
    Surface *target = surface_from(surface);
    log_debug("CreateDevice %s on surface %p", fmt_guid(guid), target);
    if (!target) return DDERR_INVALIDPARAMS;
    *out = &device_create(D3D2(s), target)->iface;
    return D3D_OK;
}

const void *const d3d2_vtbl[] = {
    d3d_QueryInterface, d3d_AddRef, d3d_Release, d3d_EnumDevices, d3d_CreateLight, d3d_CreateMaterial,
    d3d_CreateViewport, d3d_FindDevice, d3d_CreateDevice,
};

/* ---- IDirect3DDevice2 ---- */

static HRESULT WINAPI dev_QueryInterface(void *s, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3DDevice2) || IsEqualGUID(iid, &IID_IDirect3DDevice3)) {
        InterlockedIncrement(&DEV(s)->ref);
        *out = IsEqualGUID(iid, &IID_IDirect3DDevice3) ? (void *)&DEV(s)->iface3 : (void *)&DEV(s)->iface;
        return S_OK;
    }
    log_once("Device::QueryInterface %s: not supported", fmt_guid(iid));
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI dev_AddRef(void *s) { return InterlockedIncrement(&DEV(s)->ref); }
static ULONG WINAPI dev_Release(void *s)
{
    Device *d = DEV(s);
    LONG r = InterlockedDecrement(&d->ref);
    if (!r) {
        for (int i = 0; i < d->nviewports; i++) ((IUnknownVtbl *)d->viewports[i]->iface.vtbl)->Release((IUnknown *)&d->viewports[i]->iface);
        surface_release(d->target);
        for (int i = 0; i < MAX_STAGES; i++) if (d->stage_tex[i]) surface_release(d->stage_tex[i]);
        ddraw_release(d->dd);
        free(d->imm_verts);
        free(d);
    }
    return r;
}
static HRESULT WINAPI dev_GetCaps(void *s, D3DDEVICEDESC *hw, D3DDEVICEDESC *hel)
{
    D3DDEVICEDESC full, none;
    fill_devdesc(&full, TRUE, FALSE);
    fill_devdesc(&none, FALSE, FALSE);
    copy_desc(hw, &full);
    copy_desc(hel, &none);
    return D3D_OK;
}
static HRESULT WINAPI dev_SwapTextureHandles(void *s, void *a, void *b)
{
    Surface *x = surface_from_tex2(a), *y = surface_from_tex2(b);
    if (!x || !y) return DDERR_INVALIDPARAMS;
    DWORD hx = x->tex_handle, hy = y->tex_handle;
    texture_set_handle(x, hy);
    texture_set_handle(y, hx);
    return D3D_OK;
}
static HRESULT WINAPI dev_GetStats(void *s, D3DSTATS *st) { DWORD n = st->dwSize; memset(st, 0, n); st->dwSize = n; return D3D_OK; }
static HRESULT WINAPI dev_AddViewport(void *s, void *vp_iface)
{
    Device *d = DEV(s);
    Viewport *v = VP(vp_iface);
    if (d->nviewports == MAX_VIEWPORTS) return DDERR_OUTOFMEMORY;
    InterlockedIncrement(&v->ref);
    v->dev = d;
    d->viewports[d->nviewports++] = v;
    return D3D_OK;
}
static HRESULT WINAPI dev_DeleteViewport(void *s, void *vp_iface)
{
    Device *d = DEV(s);
    for (int i = 0; i < d->nviewports; i++)
        if (&d->viewports[i]->iface == vp_iface) {
            Viewport *v = d->viewports[i];
            memmove(d->viewports + i, d->viewports + i + 1, (d->nviewports - i - 1) * sizeof *d->viewports);
            d->nviewports--;
            if (d->current == v) d->current = NULL;
            v->dev = NULL;
            ((IUnknownVtbl *)v->iface.vtbl)->Release((IUnknown *)&v->iface);
            return D3D_OK;
        }
    return DDERR_INVALIDPARAMS;
}
UNIMPL3(dev_NextViewport)
static HRESULT WINAPI dev_EnumTextureFormats(void *s, LPD3DENUMTEXTUREFORMATSCALLBACK cb, void *ctx)
{
    /* The game takes the first format that fits, so 4444 comes before 1555: the soft character shadows need more
       than one bit of alpha, or they vanish. It rejects 32-bit formats. */
    static const struct { DWORD flags, bits, r, g, b, a; } fmts[] = {
        { DDPF_RGB, 16, 0xF800, 0x07E0, 0x001F, 0 },
        { DDPF_RGB | DDPF_ALPHAPIXELS, 16, 0x0F00, 0x00F0, 0x000F, 0xF000 },
        { DDPF_RGB | DDPF_ALPHAPIXELS, 16, 0x7C00, 0x03E0, 0x001F, 0x8000 },
        { DDPF_RGB | DDPF_PALETTEINDEXED8, 8, 0, 0, 0, 0 },
    };
    for (int i = 0; i < ARRAYSIZE(fmts); i++) {
        DDSURFACEDESC sd;
        memset(&sd, 0, sizeof sd);
        sd.dwSize = sizeof sd;
        sd.dwFlags = DDSD_CAPS | DDSD_PIXELFORMAT;
        sd.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
        sd.ddpfPixelFormat.dwSize = sizeof sd.ddpfPixelFormat;
        sd.ddpfPixelFormat.dwFlags = fmts[i].flags;
        sd.ddpfPixelFormat.dwRGBBitCount = fmts[i].bits;
        sd.ddpfPixelFormat.dwRBitMask = fmts[i].r;
        sd.ddpfPixelFormat.dwGBitMask = fmts[i].g;
        sd.ddpfPixelFormat.dwBBitMask = fmts[i].b;
        sd.ddpfPixelFormat.dwRGBAlphaBitMask = fmts[i].a;
        HRESULT r = cb(&sd, ctx);
        if (r == D3DENUMRET_CANCEL) break;
    }
    return D3D_OK;
}
static HRESULT WINAPI dev_BeginScene(void *s) { return D3D_OK; }
static HRESULT WINAPI dev_EndScene(void *s) { return D3D_OK; }
static HRESULT WINAPI dev_GetDirect3D(void *s, void **out)
{
    DDraw *dd = DEV(s)->dd;
    InterlockedIncrement(&dd->ref);
    *out = &dd->d3d2;
    return D3D_OK;
}
static HRESULT WINAPI dev_SetCurrentViewport(void *s, void *vp_iface)
{
    DEV(s)->current = vp_iface ? VP(vp_iface) : NULL;
    return D3D_OK;
}
static HRESULT WINAPI dev_GetCurrentViewport(void *s, void **out)
{
    Device *d = DEV(s);
    if (!d->current) { *out = NULL; return D3DERR_NOCURRENTVIEWPORT; }
    InterlockedIncrement(&d->current->ref);
    *out = &d->current->iface;
    return D3D_OK;
}
static HRESULT WINAPI dev_SetRenderTarget(void *s, void *surface, DWORD flags)
{
    Device *d = DEV(s);
    Surface *t = surface_from(surface);
    if (!t) return DDERR_INVALIDPARAMS;
    surface_addref(t);
    surface_release(d->target);
    d->target = t;
    return D3D_OK;
}
static HRESULT WINAPI dev_GetRenderTarget(void *s, void **out)
{
    Device *d = DEV(s);
    surface_addref(d->target);
    *out = &d->target->dds;
    return D3D_OK;
}

static int vertex_size(D3DVERTEXTYPE vt) { return vt == D3DVT_TLVERTEX ? sizeof(D3DTLVERTEX) : vt == D3DVT_LVERTEX ? sizeof(D3DLVERTEX) : sizeof(D3DVERTEX); }

static HRESULT WINAPI dev_Begin(void *s, D3DPRIMITIVETYPE prim, D3DVERTEXTYPE vt, DWORD flags)
{
    Device *d = DEV(s);
    d->imm_prim = prim;
    d->imm_vt = vt;
    d->imm_count = 0;
    return D3D_OK;
}
UNIMPL5(dev_BeginIndexed)
static HRESULT WINAPI dev_Vertex(void *s, void *v)
{
    Device *d = DEV(s);
    int size = vertex_size(d->imm_vt);
    if (d->imm_count == d->imm_cap) {
        d->imm_cap = d->imm_cap ? d->imm_cap * 2 : 64;
        d->imm_verts = realloc(d->imm_verts, d->imm_cap * size);
    }
    memcpy(d->imm_verts + d->imm_count++ * size, v, size);
    return D3D_OK;
}
UNIMPL1(dev_Index)
static HRESULT WINAPI dev_End(void *s, DWORD flags)
{
    Device *d = DEV(s);
    raster_draw(d, d->imm_prim, d->imm_vt, d->imm_verts, d->imm_count, NULL, 0, flags);
    d->imm_count = 0;
    return D3D_OK;
}
static HRESULT WINAPI dev_GetRenderState(void *s, D3DRENDERSTATETYPE st, DWORD *v)
{
    if ((DWORD)st >= 256) return DDERR_INVALIDPARAMS;
    *v = DEV(s)->rs[st];
    return D3D_OK;
}
static HRESULT WINAPI dev_SetRenderState(void *s, D3DRENDERSTATETYPE st, DWORD v)
{
    Device *d = DEV(s);
    if ((DWORD)st >= 256) return DDERR_INVALIDPARAMS;
    d->rs[st] = v;
    if (st == D3DRENDERSTATE_TEXTUREADDRESS) d->rs[D3DRENDERSTATE_TEXTUREADDRESSU] = d->rs[D3DRENDERSTATE_TEXTUREADDRESSV] = v;
    return D3D_OK;
}
static HRESULT WINAPI dev_GetLightState(void *s, D3DLIGHTSTATETYPE st, DWORD *v)
{
    if ((DWORD)st >= 16) return DDERR_INVALIDPARAMS;
    *v = DEV(s)->ls[st];
    return D3D_OK;
}
static HRESULT WINAPI dev_SetLightState(void *s, D3DLIGHTSTATETYPE st, DWORD v)
{
    if ((DWORD)st >= 16) return DDERR_INVALIDPARAMS;
    if (g_log_level >= 2 && DEV(s)->ls[st] != v) log_once("SetLightState %d = 0x%lx", st, v);
    DEV(s)->ls[st] = v;
    return D3D_OK;
}
static D3DMATRIX *matrix_of(Device *d, D3DTRANSFORMSTATETYPE t)
{
    return t == D3DTRANSFORMSTATE_WORLD ? &d->world : t == D3DTRANSFORMSTATE_VIEW ? &d->view :
           t == D3DTRANSFORMSTATE_PROJECTION ? &d->proj : NULL;
}
static HRESULT WINAPI dev_SetTransform(void *s, D3DTRANSFORMSTATETYPE t, D3DMATRIX *m)
{
    D3DMATRIX *dst = matrix_of(DEV(s), t);
    if (!dst || !m) return DDERR_INVALIDPARAMS;
    *dst = *m;
    return D3D_OK;
}
static HRESULT WINAPI dev_GetTransform(void *s, D3DTRANSFORMSTATETYPE t, D3DMATRIX *m)
{
    D3DMATRIX *src = matrix_of(DEV(s), t);
    if (!src || !m) return DDERR_INVALIDPARAMS;
    *m = *src;
    return D3D_OK;
}
void matrix_multiply(D3DMATRIX *out, const D3DMATRIX *a, const D3DMATRIX *b)
{
    const float *x = &a->_11, *y = &b->_11;
    float r[16];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r[i * 4 + j] = x[i * 4] * y[j] + x[i * 4 + 1] * y[4 + j] + x[i * 4 + 2] * y[8 + j] + x[i * 4 + 3] * y[12 + j];
    memcpy(&out->_11, r, sizeof r);
}
static HRESULT WINAPI dev_MultiplyTransform(void *s, D3DTRANSFORMSTATETYPE t, D3DMATRIX *m)
{
    D3DMATRIX *dst = matrix_of(DEV(s), t);
    if (!dst || !m) return DDERR_INVALIDPARAMS;
    matrix_multiply(dst, m, dst);
    return D3D_OK;
}
static HRESULT WINAPI dev_DrawPrimitive(void *s, D3DPRIMITIVETYPE prim, D3DVERTEXTYPE vt, void *verts, DWORD n, DWORD flags)
{
    raster_draw(DEV(s), prim, vt, verts, n, NULL, 0, flags);
    return D3D_OK;
}
static HRESULT WINAPI dev_DrawIndexedPrimitive(void *s, D3DPRIMITIVETYPE prim, D3DVERTEXTYPE vt, void *verts, DWORD n,
                                               WORD *idx, DWORD nidx, DWORD flags)
{
    raster_draw(DEV(s), prim, vt, verts, n, idx, nidx, flags);
    return D3D_OK;
}
static HRESULT WINAPI dev_SetClipStatus(void *s, D3DCLIPSTATUS *c) { return D3D_OK; }
static HRESULT WINAPI dev_GetClipStatus(void *s, D3DCLIPSTATUS *c) { memset(c, 0, sizeof *c); return D3D_OK; }

static const void *const dev_vtbl[33] = {
    dev_QueryInterface, dev_AddRef, dev_Release, dev_GetCaps, dev_SwapTextureHandles, dev_GetStats,
    dev_AddViewport, dev_DeleteViewport, dev_NextViewport, dev_EnumTextureFormats, dev_BeginScene, dev_EndScene,
    dev_GetDirect3D, dev_SetCurrentViewport, dev_GetCurrentViewport, dev_SetRenderTarget, dev_GetRenderTarget,
    dev_Begin, dev_BeginIndexed, dev_Vertex, dev_Index, dev_End, dev_GetRenderState, dev_SetRenderState,
    dev_GetLightState, dev_SetLightState, dev_SetTransform, dev_GetTransform, dev_MultiplyTransform,
    dev_DrawPrimitive, dev_DrawIndexedPrimitive, dev_SetClipStatus, dev_GetClipStatus,
};

/* ---- IDirect3DViewport2 ---- */

static HRESULT WINAPI vp_QueryInterface(void *s, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3DViewport) || IsEqualGUID(iid, &IID_IDirect3DViewport2) ||
        IsEqualGUID(iid, &IID_IDirect3DViewport3)) {
        InterlockedIncrement(&VP(s)->ref);
        *out = s;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI vp_AddRef(void *s) { return InterlockedIncrement(&VP(s)->ref); }
static ULONG WINAPI vp_Release(void *s)
{
    Viewport *v = VP(s);
    LONG r = InterlockedDecrement(&v->ref);
    if (!r) {
        for (int i = 0; i < v->nlights; i++) ((IUnknownVtbl *)v->lights[i]->iface.vtbl)->Release((IUnknown *)&v->lights[i]->iface);
        free(v);
    }
    return r;
}
static HRESULT WINAPI vp_Initialize(void *s, void *d3d) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI vp_GetViewport(void *s, D3DVIEWPORT *v) { DWORD n = v->dwSize; *v = VP(s)->v1; if (n) v->dwSize = n; return D3D_OK; }
static HRESULT WINAPI vp_SetViewport(void *s, D3DVIEWPORT *v)
{
    Viewport *vp = VP(s);
    vp->v1 = *v;
    vp->is_v2 = FALSE;
    vp->v2.dwX = v->dwX; vp->v2.dwY = v->dwY; vp->v2.dwWidth = v->dwWidth; vp->v2.dwHeight = v->dwHeight;
    vp->v2.dvMinZ = v->dvMinZ; vp->v2.dvMaxZ = v->dvMaxZ;
    return D3D_OK;
}
static HRESULT WINAPI vp_TransformVertices(void *s, DWORD n, D3DTRANSFORMDATA *td, DWORD flags, DWORD *offscreen)
{
    return raster_transform_vertices(VP(s), n, td, flags, offscreen);
}
UNIMPL2(vp_LightElements)
static HRESULT WINAPI vp_SetBackground(void *s, DWORD h) { VP(s)->background = h; return D3D_OK; }
static HRESULT WINAPI vp_GetBackground(void *s, DWORD *h, BOOL *valid) { *h = VP(s)->background; *valid = VP(s)->background != 0; return D3D_OK; }
UNIMPL1(vp_SetBackgroundDepth)
UNIMPL2(vp_GetBackgroundDepth)
static HRESULT WINAPI vp_Clear(void *s, DWORD count, D3DRECT *rects, DWORD flags)
{
    Viewport *v = VP(s);
    if (!v->dev) return D3DERR_VIEWPORTHASNODEVICE;
    Viewport *saved = v->dev->current;
    v->dev->current = v;
    raster_clear(v->dev, count, rects, flags);
    v->dev->current = saved;
    return D3D_OK;
}
static HRESULT WINAPI vp_AddLight(void *s, void *light)
{
    Viewport *v = VP(s);
    if (v->nlights == MAX_LIGHTS) return DDERR_OUTOFMEMORY;
    Light *l = LIGHT(light);
    InterlockedIncrement(&l->ref);
    l->vp = v;
    v->lights[v->nlights++] = l;
    return D3D_OK;
}
static HRESULT WINAPI vp_DeleteLight(void *s, void *light)
{
    Viewport *v = VP(s);
    for (int i = 0; i < v->nlights; i++)
        if (&v->lights[i]->iface == light) {
            Light *l = v->lights[i];
            memmove(v->lights + i, v->lights + i + 1, (v->nlights - i - 1) * sizeof *v->lights);
            v->nlights--;
            l->vp = NULL;
            ((IUnknownVtbl *)l->iface.vtbl)->Release((IUnknown *)&l->iface);
            return D3D_OK;
        }
    return DDERR_INVALIDPARAMS;
}
UNIMPL3(vp_NextLight)
static HRESULT WINAPI vp_GetViewport2(void *s, D3DVIEWPORT2 *v) { DWORD n = v->dwSize; *v = VP(s)->v2; if (n) v->dwSize = n; return D3D_OK; }
static HRESULT WINAPI vp_SetViewport2(void *s, D3DVIEWPORT2 *v)
{
    Viewport *vp = VP(s);
    if (memcmp(&vp->v2.dwX, &v->dwX, 4 * sizeof(DWORD)))
        log_debug("viewport %lu,%lu %lux%lu", v->dwX, v->dwY, v->dwWidth, v->dwHeight);
    vp->v2 = *v;
    vp->is_v2 = TRUE;
    return D3D_OK;
}

/* IDirect3DViewport3 */
UNIMPL1(vp_SetBackgroundDepth2)
UNIMPL2(vp_GetBackgroundDepth2)
static HRESULT WINAPI vp_Clear2(void *s, DWORD count, D3DRECT *rects, DWORD flags, D3DCOLOR color, D3DVALUE z, DWORD stencil)
{
    Viewport *v = VP(s);
    if (!v->dev) return D3DERR_VIEWPORTHASNODEVICE;
    Viewport *saved = v->dev->current;
    v->dev->current = v;
    raster_clear_color(v->dev, count, rects, flags, color);
    v->dev->current = saved;
    return D3D_OK;
}

/* one vtable for IDirect3DViewport2 and 3: the third adds three methods at the end */
static const void *const vp_vtbl[21] = {
    vp_QueryInterface, vp_AddRef, vp_Release, vp_Initialize, vp_GetViewport, vp_SetViewport,
    vp_TransformVertices, vp_LightElements, vp_SetBackground, vp_GetBackground, vp_SetBackgroundDepth,
    vp_GetBackgroundDepth, vp_Clear, vp_AddLight, vp_DeleteLight, vp_NextLight, vp_GetViewport2, vp_SetViewport2,
    vp_SetBackgroundDepth2, vp_GetBackgroundDepth2, vp_Clear2,
};

/* ---- IDirect3DMaterial2 ---- */

static HRESULT WINAPI mat_QueryInterface(void *s, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3DMaterial2) || IsEqualGUID(iid, &IID_IDirect3DMaterial3)) {
        InterlockedIncrement(&MAT(s)->ref);
        *out = s;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI mat_AddRef(void *s) { return InterlockedIncrement(&MAT(s)->ref); }
static ULONG WINAPI mat_Release(void *s)
{
    Material *m = MAT(s);
    LONG r = InterlockedDecrement(&m->ref);
    if (!r) {
        if (m->handle) g_materials[m->handle] = NULL;
        free(m);
    }
    return r;
}
static HRESULT WINAPI mat_SetMaterial(void *s, D3DMATERIAL *m)
{
    MAT(s)->m = *m;
    if (g_log_level >= 2)
        log_once("SetMaterial: diffuse %.2f %.2f %.2f %.2f ambient %.2f %.2f %.2f specular %.2f %.2f %.2f power %.1f emissive %.2f %.2f %.2f",
                 m->diffuse.r, m->diffuse.g, m->diffuse.b, m->diffuse.a, m->ambient.r, m->ambient.g, m->ambient.b,
                 m->specular.r, m->specular.g, m->specular.b, m->power, m->emissive.r, m->emissive.g, m->emissive.b);
    return D3D_OK;
}
static HRESULT WINAPI mat_GetMaterial(void *s, D3DMATERIAL *m) { *m = MAT(s)->m; return D3D_OK; }
static HRESULT WINAPI mat_GetHandle(void *s, void *dev, DWORD *h)
{
    Material *m = MAT(s);
    if (!m->handle)
        for (DWORD i = 1; i < MAX_MATERIALS; i++)
            if (!g_materials[i]) {
                g_materials[i] = m;
                m->handle = i;
                break;
            }
    *h = m->handle;
    return m->handle ? D3D_OK : DDERR_OUTOFMEMORY;
}

static const void *const mat_vtbl[6] = {
    mat_QueryInterface, mat_AddRef, mat_Release, mat_SetMaterial, mat_GetMaterial, mat_GetHandle,
};

/* ---- IDirect3DLight ---- */

static HRESULT WINAPI light_QueryInterface(void *s, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3DLight)) {
        InterlockedIncrement(&LIGHT(s)->ref);
        *out = s;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI light_AddRef(void *s) { return InterlockedIncrement(&LIGHT(s)->ref); }
static ULONG WINAPI light_Release(void *s)
{
    LONG r = InterlockedDecrement(&LIGHT(s)->ref);
    if (!r) free(LIGHT(s));
    return r;
}
static HRESULT WINAPI light_Initialize(void *s, void *d3d) { return DDERR_ALREADYINITIALIZED; }
static HRESULT WINAPI light_SetLight(void *s, D3DLIGHT *l)
{
    Light *x = LIGHT(s);
    memset(&x->l, 0, sizeof x->l);
    memcpy(&x->l, l, min(l->dwSize, sizeof x->l));
    if (l->dwSize < sizeof(D3DLIGHT2)) x->l.dwFlags = D3DLIGHT_ACTIVE; /* D3DLIGHT: always on */
    if (g_log_level >= 2)
        log_once("SetLight: type %d color %.2f %.2f %.2f dir %.2f %.2f %.2f range %.1f att %.2f %.2f %.2f flags 0x%lx",
                 x->l.dltType, x->l.dcvColor.r, x->l.dcvColor.g, x->l.dcvColor.b, x->l.dvDirection.x, x->l.dvDirection.y,
                 x->l.dvDirection.z, x->l.dvRange, x->l.dvAttenuation0, x->l.dvAttenuation1, x->l.dvAttenuation2, x->l.dwFlags);
    return D3D_OK;
}
static HRESULT WINAPI light_GetLight(void *s, D3DLIGHT *l)
{
    DWORD n = l->dwSize ? l->dwSize : sizeof(D3DLIGHT);
    memcpy(l, &LIGHT(s)->l, min(n, sizeof(D3DLIGHT2)));
    l->dwSize = n;
    return D3D_OK;
}

static const void *const light_vtbl[6] = {
    light_QueryInterface, light_AddRef, light_Release, light_Initialize, light_SetLight, light_GetLight,
};

/* ---- IDirect3D3 ---- */

static HRESULT WINAPI d3d3_QueryInterface(void *s, REFIID iid, void **out) { return ddraw_query(D3D3(s), iid, out); }
static ULONG WINAPI d3d3_AddRef(void *s) { return InterlockedIncrement(&D3D3(s)->ref); }
static ULONG WINAPI d3d3_Release(void *s) { return ddraw_release(D3D3(s)); }

static HRESULT WINAPI d3d3_EnumDevices(void *s, LPD3DENUMDEVICESCALLBACK cb, void *ctx)
{
    D3DDEVICEDESC full, none;
    fill_devdesc(&full, TRUE, TRUE);
    fill_devdesc(&none, FALSE, TRUE);
    static GUID hal;
    hal = IID_IDirect3DHALDevice;
    cb(&hal, "Toy Story 2 Revived renderer", "Direct3D HAL", &full, &none, ctx);
    return D3D_OK;
}
static HRESULT WINAPI d3d3_CreateDevice(void *s, REFCLSID guid, void *surface, void **out, IUnknown *outer)
{
    Surface *target = surface_from(surface);
    log_debug("CreateDevice3 %s on surface %p", fmt_guid(guid), target);
    if (!target) return DDERR_INVALIDPARAMS;
    Device *d = device_create(D3D3(s), target);
    /* Direct3D 5 started with specular on, Direct3D 6 off. Toy Story 2 never sets it, and its fades and loading
       screens leave stray specular colors in their pre-transformed vertices: added, they made green and blue
       gradients over the whole screen. */
    d->rs[D3DRENDERSTATE_SPECULARENABLE] = FALSE;
    *out = &d->iface3;
    return D3D_OK;
}
static int fvf_size(DWORD fvf);
static void log_states(Device *d, DWORD fvf);

/* ---- IDirect3DVertexBuffer (DX6): vertices in system memory, drawn through DrawPrimitiveVB ---- */

typedef struct {
    const void *vtbl;
    LONG ref;
    DWORD fvf, count, caps;
    BYTE *data;
    float *clip;                /* ProcessVertices: the vertices in clip space, RASTER_CLIP_FLOATS each */
    float *pos;                 /* and the screen position (x, y, z, rhw) it wrote in data */
    BYTE *clip_ok;              /* per vertex: clip holds it */
} VertexBuffer;

static const void *const vb_vtbl[8];

static VertexBuffer *vb_from(void *p) { return p && ((VertexBuffer *)p)->vtbl == vb_vtbl ? p : NULL; }

static HRESULT WINAPI vb_QueryInterface(void *s, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirect3DVertexBuffer)) {
        InterlockedIncrement(&((VertexBuffer *)s)->ref);
        *out = s;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI vb_AddRef(void *s) { return InterlockedIncrement(&((VertexBuffer *)s)->ref); }
static ULONG WINAPI vb_Release(void *s)
{
    VertexBuffer *vb = s;
    LONG r = InterlockedDecrement(&vb->ref);
    if (r == 0) {
        free(vb->data);
        free(vb->clip);
        free(vb->pos);
        free(vb->clip_ok);
        free(vb);
    }
    return r;
}
static HRESULT WINAPI vb_Lock(void *s, DWORD flags, void **ptr, DWORD *size)
{
    VertexBuffer *vb = s;
    *ptr = vb->data;
    if (size) *size = vb->count * fvf_size(vb->fvf);
    return D3D_OK;
}
static HRESULT WINAPI vb_Unlock(void *s) { return D3D_OK; }
/* Draws from a processed buffer go through the clip space copy (so they are clipped, as Direct3D clipped them) when
   every vertex they use was processed and still has the screen position ProcessVertices gave it: the game may Lock
   the buffer afterwards to change colors (kept: raster_draw_clip reads them from data), or fill it anew. */
static BOOL vb_clipped(VertexBuffer *vb, DWORD start, DWORD n, const WORD *idx)
{
    if (!vb->clip_ok) return FALSE;
    int size = fvf_size(vb->fvf);
    for (DWORD k = 0; k < n; k++) {
        DWORD i = idx ? idx[k] : start + k;
        if (i >= vb->count || !vb->clip_ok[i] || memcmp(vb->pos + 4 * i, vb->data + i * size, 4 * sizeof(float)))
            return FALSE;
    }
    return TRUE;
}

static HRESULT WINAPI vb_ProcessVertices(void *s, DWORD op, DWORD dst, DWORD n, void *src, DWORD src_index, void *dev, DWORD flags)
{
    VertexBuffer *vb = s, *in = vb_from(src);
    if (!in || !dev || dst + n > vb->count || src_index + n > in->count) return DDERR_INVALIDPARAMS;
    if ((vb->fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW) return DDERR_INVALIDPARAMS;
    if (!vb->clip) {
        vb->clip = malloc(vb->count * RASTER_CLIP_FLOATS * sizeof(float));
        vb->pos = malloc(vb->count * 4 * sizeof(float));
        vb->clip_ok = calloc(vb->count, 1);
    }
    if (g_log_level >= 2) log_once("ProcessVertices: op 0x%lx, 0x%lx -> 0x%lx", op, in->fvf, vb->fvf);
    HRESULT hr = raster_process(DEV3(dev), op, in->data + src_index * fvf_size(in->fvf), in->fvf, n,
                                vb->clip + dst * RASTER_CLIP_FLOATS, vb->data + dst * fvf_size(vb->fvf), vb->fvf);
    memset(vb->clip_ok + dst, SUCCEEDED(hr), n);
    int size = fvf_size(vb->fvf);
    for (DWORD i = dst; i < dst + n; i++) memcpy(vb->pos + 4 * i, vb->data + i * size, 4 * sizeof(float));
    return hr;
}
static HRESULT WINAPI vb_GetVertexBufferDesc(void *s, D3DVERTEXBUFFERDESC *d)
{
    VertexBuffer *vb = s;
    d->dwCaps = vb->caps;
    d->dwFVF = vb->fvf;
    d->dwNumVertices = vb->count;
    return D3D_OK;
}
static HRESULT WINAPI vb_Optimize(void *s, void *dev, DWORD flags) { return D3D_OK; }

static const void *const vb_vtbl[8] = {
    vb_QueryInterface, vb_AddRef, vb_Release, vb_Lock, vb_Unlock, vb_ProcessVertices, vb_GetVertexBufferDesc, vb_Optimize,
};

static HRESULT WINAPI d3d3_CreateVertexBuffer(void *s, D3DVERTEXBUFFERDESC *desc, void **out, DWORD flags, IUnknown *outer)
{
    VertexBuffer *vb = calloc(1, sizeof *vb);
    vb->vtbl = vb_vtbl;
    vb->ref = 1;
    vb->fvf = desc->dwFVF;
    vb->count = desc->dwNumVertices;
    vb->caps = desc->dwCaps;
    vb->data = calloc(vb->count ? vb->count : 1, fvf_size(vb->fvf));
    log_debug("CreateVertexBuffer: %lu vertices, fvf 0x%lx, caps 0x%lx", vb->count, vb->fvf, vb->caps);
    *out = vb;
    return D3D_OK;
}
static HRESULT WINAPI d3d3_EnumZBufferFormats(void *s, REFCLSID guid, LPD3DENUMPIXELFORMATSCALLBACK cb, void *ctx)
{
    DDPIXELFORMAT pf = { sizeof pf, DDPF_ZBUFFER };
    pf.dwZBufferBitDepth = 16;
    pf.dwZBitMask = 0xFFFF;
    cb(&pf, ctx);
    return D3D_OK;
}
static HRESULT WINAPI d3d3_EvictManagedTextures(void *s) { return D3D_OK; }

const void *const d3d3_vtbl[] = {
    d3d3_QueryInterface, d3d3_AddRef, d3d3_Release, d3d3_EnumDevices, d3d_CreateLight, d3d_CreateMaterial,
    d3d_CreateViewport, d3d_FindDevice, d3d3_CreateDevice, d3d3_CreateVertexBuffer, d3d3_EnumZBufferFormats,
    d3d3_EvictManagedTextures,
};

/* ---- IDirect3DDevice3 ---- */

/* Texture stage states, as a Direct3D 6 device starts */
static void stages_reset(Device *d)
{
    memset(d->tss, 0, sizeof d->tss);
    for (int i = 0; i < MAX_STAGES; i++) {
        DWORD *t = d->tss[i];
        t[D3DTSS_COLOROP] = i ? D3DTOP_DISABLE : D3DTOP_MODULATE;
        t[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
        t[D3DTSS_COLORARG2] = D3DTA_CURRENT;
        t[D3DTSS_ALPHAOP] = i ? D3DTOP_DISABLE : D3DTOP_SELECTARG1;
        t[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
        t[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
        t[D3DTSS_TEXCOORDINDEX] = i;
        t[D3DTSS_ADDRESS] = t[D3DTSS_ADDRESSU] = t[D3DTSS_ADDRESSV] = D3DTADDRESS_WRAP;
        t[D3DTSS_MAGFILTER] = D3DTFG_POINT;
        t[D3DTSS_MINFILTER] = D3DTFN_POINT;
        t[D3DTSS_MIPFILTER] = D3DTFP_NONE;
    }
}

static BOOL is_diffuse(DWORD arg) { arg &= D3DTA_SELECTMASK; return arg == D3DTA_DIFFUSE || arg == D3DTA_CURRENT; }

/* Stage 0 as the Direct3D 5 states raster.c reads: texture handle, blend, filters, addressing. Later stages are
   not supported (the device says it has one). */
static void stages_apply(Device *d)
{
    DWORD *rs = d->rs, *t = d->tss[0];
    DWORD cop = t[D3DTSS_COLOROP], aop = t[D3DTSS_ALPHAOP];
    BOOL c_tex1 = (t[D3DTSS_COLORARG1] & D3DTA_SELECTMASK) == D3DTA_TEXTURE;
    BOOL a_tex1 = (t[D3DTSS_ALPHAARG1] & D3DTA_SELECTMASK) == D3DTA_TEXTURE;
    Surface *tex = d->stage_tex[0];
    BOOL use_tex = tex && cop != D3DTOP_DISABLE &&
                   !(cop == D3DTOP_SELECTARG1 && !c_tex1) && !(cop == D3DTOP_SELECTARG2 && is_diffuse(t[D3DTSS_COLORARG2]));
    DWORD blend = D3DTBLEND_MODULATE;
    if (use_tex) {
        BOOL alpha_tex = (aop == D3DTOP_SELECTARG1 && a_tex1) || (aop == D3DTOP_SELECTARG2 && !is_diffuse(t[D3DTSS_ALPHAARG2]));
        BOOL alpha_mod = aop == D3DTOP_MODULATE;
        if (cop == D3DTOP_SELECTARG1 || cop == D3DTOP_SELECTARG2) blend = alpha_tex ? D3DTBLEND_DECAL : D3DTBLEND_DECALALPHA;
        else if (cop == D3DTOP_ADD) blend = D3DTBLEND_ADD;
        else if (cop == D3DTOP_MODULATE) blend = alpha_mod ? D3DTBLEND_MODULATEALPHA : alpha_tex ? D3DTBLEND_MODULATE : D3DTBLEND_MODULATEALPHA;
        else log_once("texture stage 0: color op %lu not supported, modulating", cop);
        if (blend == D3DTBLEND_DECALALPHA) log_once("texture stage 0: texture color with vertex alpha (op %lu/%lu): approximated", cop, aop);
    }
    rs[D3DRENDERSTATE_TEXTUREHANDLE] = use_tex ? texture_handle(tex) : 0;
    rs[D3DRENDERSTATE_TEXTUREMAPBLEND] = blend;
    if (d->tss_filters) {   /* Toy Story 2 picks the filter per material with the D3D5 states instead */
        rs[D3DRENDERSTATE_TEXTUREMAG] = t[D3DTSS_MAGFILTER] >= D3DTFG_LINEAR ? D3DFILTER_LINEAR : D3DFILTER_NEAREST;
        rs[D3DRENDERSTATE_TEXTUREMIN] = t[D3DTSS_MINFILTER] >= D3DTFN_LINEAR ? D3DFILTER_LINEAR : D3DFILTER_NEAREST;
    }
    rs[D3DRENDERSTATE_TEXTUREADDRESSU] = t[D3DTSS_ADDRESSU];
    rs[D3DRENDERSTATE_TEXTUREADDRESSV] = t[D3DTSS_ADDRESSV];
    if (d->tss[1][D3DTSS_COLOROP] != D3DTOP_DISABLE && d->stage_tex[1])
        log_once("texture stage 1 in use (color op %lu): not supported", d->tss[1][D3DTSS_COLOROP]);
}

/* Flexible vertex formats: the three fixed ones go straight to raster.c, other pre-transformed ones (XYZRHW) are
   copied into D3DTLVERTEX. */
static int fvf_size(DWORD fvf)
{
    int n = 0;
    switch (fvf & D3DFVF_POSITION_MASK) {
    case D3DFVF_XYZ: n = 12; break;
    case D3DFVF_XYZRHW: n = 16; break;
    default: n = 12 + 4 * (((fvf & D3DFVF_POSITION_MASK) - D3DFVF_XYZB1) / 2 + 1); break;
    }
    if (fvf & D3DFVF_NORMAL) n += 12;
    if (fvf & D3DFVF_RESERVED1) n += 4;
    if (fvf & D3DFVF_DIFFUSE) n += 4;
    if (fvf & D3DFVF_SPECULAR) n += 4;
    n += 8 * ((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT);
    return n;
}

static const void *fvf_vertices(DWORD fvf, const void *verts, DWORD n, D3DVERTEXTYPE *vt)
{
    if (fvf == D3DFVF_TLVERTEX) { *vt = D3DVT_TLVERTEX; return verts; }
    if (fvf == D3DFVF_LVERTEX) { *vt = D3DVT_LVERTEX; return verts; }
    if (fvf == D3DFVF_VERTEX) { *vt = D3DVT_VERTEX; return verts; }
    if ((fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW || (fvf & D3DFVF_NORMAL)) {
        log_once("vertex format 0x%lx not supported", fvf);
        return NULL;
    }
    static D3DTLVERTEX *buf;
    static DWORD cap;
    if (n > cap) {
        cap = n + 256;
        buf = realloc(buf, cap * sizeof *buf);
    }
    int stride = fvf_size(fvf);
    for (DWORD i = 0; i < n; i++) {
        const BYTE *p = (const BYTE *)verts + i * stride;
        D3DTLVERTEX *o = &buf[i];
        memcpy(&o->sx, p, 16);
        p += 16;
        if (fvf & D3DFVF_RESERVED1) p += 4;
        o->color = 0xFFFFFFFF;
        o->specular = 0xFF000000;
        if (fvf & D3DFVF_DIFFUSE) { o->color = *(const DWORD *)p; p += 4; }
        if (fvf & D3DFVF_SPECULAR) { o->specular = *(const DWORD *)p; p += 4; }
        o->tu = o->tv = 0;
        if (fvf & D3DFVF_TEXCOUNT_MASK) { o->tu = ((const float *)p)[0]; o->tv = ((const float *)p)[1]; }
    }
    *vt = D3DVT_TLVERTEX;
    return buf;
}

/* debug log: each combination of texture stage and blending states the game draws with, once */
static void log_states(Device *d, DWORD fvf)
{
    static DWORD seen[64][12];
    static int nseen;
    const DWORD *t = d->tss[0], *rs = d->rs;
    DWORD k[12] = { fvf, d->stage_tex[0] != NULL, t[D3DTSS_COLOROP], t[D3DTSS_COLORARG1], t[D3DTSS_COLORARG2],
                    t[D3DTSS_ALPHAOP], t[D3DTSS_ALPHAARG1], t[D3DTSS_ALPHAARG2], rs[D3DRENDERSTATE_ALPHABLENDENABLE],
                    rs[D3DRENDERSTATE_SRCBLEND], rs[D3DRENDERSTATE_DESTBLEND],
                    rs[D3DRENDERSTATE_ALPHATESTENABLE] | rs[D3DRENDERSTATE_COLORKEYENABLE] << 1 | d->tss[1][D3DTSS_COLOROP] << 4 |
                    rs[D3DRENDERSTATE_SPECULARENABLE] << 8 | rs[D3DRENDERSTATE_FOGENABLE] << 9 };
    for (int i = 0; i < nseen; i++)
        if (!memcmp(seen[i], k, sizeof k)) return;
    if (nseen == ARRAYSIZE(seen)) return;
    memcpy(seen[nseen++], k, sizeof k);
    log_line("states: fvf 0x%lx tex %lu color %lu(%lx,%lx) alpha %lu(%lx,%lx) blend %lu %lu/%lu test|ckey|stage1<<4|spec<<8|fog<<9 0x%lx",
             k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], k[8], k[9], k[10], k[11]);
}

static void draw3(Device *d, D3DPRIMITIVETYPE prim, DWORD fvf, const void *verts, DWORD n, const WORD *idx, DWORD nidx, DWORD flags)
{
    D3DVERTEXTYPE vt;
    const void *v = fvf_vertices(fvf, verts, n, &vt);
    if (!v) return;
    stages_apply(d);
    if (g_log_level >= 2) log_states(d, fvf);
    raster_draw(d, prim, vt, v, n, idx, nidx, flags);
}

static HRESULT WINAPI dev3_QueryInterface(void *s, REFIID iid, void **out) { return dev_QueryInterface(&DEV3(s)->iface, iid, out); }
static ULONG WINAPI dev3_AddRef(void *s) { return dev_AddRef(&DEV3(s)->iface); }
static ULONG WINAPI dev3_Release(void *s) { return dev_Release(&DEV3(s)->iface); }
static HRESULT WINAPI dev3_GetCaps(void *s, D3DDEVICEDESC *hw, D3DDEVICEDESC *hel)
{
    D3DDEVICEDESC full, none;
    fill_devdesc(&full, TRUE, TRUE);
    fill_devdesc(&none, FALSE, TRUE);
    copy_desc(hw, &full);
    copy_desc(hel, &none);
    return D3D_OK;
}
static HRESULT WINAPI dev3_GetStats(void *s, D3DSTATS *st) { return dev_GetStats(&DEV3(s)->iface, st); }
static HRESULT WINAPI dev3_AddViewport(void *s, void *vp) { return dev_AddViewport(&DEV3(s)->iface, vp); }
static HRESULT WINAPI dev3_DeleteViewport(void *s, void *vp) { return dev_DeleteViewport(&DEV3(s)->iface, vp); }
UNIMPL3(dev3_NextViewport)
static HRESULT WINAPI dev3_EnumTextureFormats(void *s, LPD3DENUMPIXELFORMATSCALLBACK cb, void *ctx)
{
    static const struct { DWORD flags, bits, r, g, b, a; } fmts[] = {
        { DDPF_RGB | DDPF_ALPHAPIXELS, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000 },
        { DDPF_RGB, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0 },
        { DDPF_RGB, 16, 0xF800, 0x07E0, 0x001F, 0 },
        { DDPF_RGB | DDPF_ALPHAPIXELS, 16, 0x7C00, 0x03E0, 0x001F, 0x8000 },
        { DDPF_RGB | DDPF_ALPHAPIXELS, 16, 0x0F00, 0x00F0, 0x000F, 0xF000 },
    };
    for (int i = 0; i < ARRAYSIZE(fmts); i++) {
        DDPIXELFORMAT pf = { sizeof pf, fmts[i].flags };
        pf.dwRGBBitCount = fmts[i].bits;
        pf.dwRBitMask = fmts[i].r;
        pf.dwGBitMask = fmts[i].g;
        pf.dwBBitMask = fmts[i].b;
        pf.dwRGBAlphaBitMask = fmts[i].a;
        if (cb(&pf, ctx) == D3DENUMRET_CANCEL) break;
    }
    return D3D_OK;
}
static HRESULT WINAPI dev3_BeginScene(void *s) { return D3D_OK; }
static HRESULT WINAPI dev3_EndScene(void *s) { return D3D_OK; }
static HRESULT WINAPI dev3_GetDirect3D(void *s, void **out)
{
    DDraw *dd = DEV3(s)->dd;
    InterlockedIncrement(&dd->ref);
    *out = &dd->d3d3;
    return D3D_OK;
}
static HRESULT WINAPI dev3_SetCurrentViewport(void *s, void *vp) { return dev_SetCurrentViewport(&DEV3(s)->iface, vp); }
static HRESULT WINAPI dev3_GetCurrentViewport(void *s, void **out) { return dev_GetCurrentViewport(&DEV3(s)->iface, out); }
static HRESULT WINAPI dev3_SetRenderTarget(void *s, void *surface, DWORD flags) { return dev_SetRenderTarget(&DEV3(s)->iface, surface, flags); }
static HRESULT WINAPI dev3_GetRenderTarget(void *s, void **out)
{
    Device *d = DEV3(s);
    surface_addref(d->target);
    *out = &d->target->dds4;
    return D3D_OK;
}

static DWORD g_imm_fvf;
static HRESULT WINAPI dev3_Begin(void *s, D3DPRIMITIVETYPE prim, DWORD fvf, DWORD flags)
{
    Device *d = DEV3(s);
    d->imm_prim = prim;
    g_imm_fvf = fvf;
    d->imm_count = 0;
    return D3D_OK;
}
UNIMPL5(dev3_BeginIndexed)
static HRESULT WINAPI dev3_Vertex(void *s, void *v)
{
    Device *d = DEV3(s);
    int size = fvf_size(g_imm_fvf);
    if (d->imm_count == d->imm_cap) {
        d->imm_cap = d->imm_cap ? d->imm_cap * 2 : 64;
        d->imm_verts = realloc(d->imm_verts, d->imm_cap * 128); /* the largest flexible vertex is 104 bytes */
    }
    memcpy(d->imm_verts + d->imm_count++ * size, v, size);
    return D3D_OK;
}
UNIMPL1(dev3_Index)
static HRESULT WINAPI dev3_End(void *s, DWORD flags)
{
    Device *d = DEV3(s);
    draw3(d, d->imm_prim, g_imm_fvf, d->imm_verts, d->imm_count, NULL, 0, flags);
    d->imm_count = 0;
    return D3D_OK;
}
static HRESULT WINAPI dev3_GetRenderState(void *s, D3DRENDERSTATETYPE st, DWORD *v) { return dev_GetRenderState(&DEV3(s)->iface, st, v); }
static HRESULT WINAPI dev3_SetRenderState(void *s, D3DRENDERSTATETYPE st, DWORD v)
{
    if (st == D3DRENDERSTATE_TEXTUREHANDLE || st == D3DRENDERSTATE_TEXTUREMAPBLEND)
        log_once("Device3: legacy render state %d set: texture stages win", st);
    return dev_SetRenderState(&DEV3(s)->iface, st, v);
}
static HRESULT WINAPI dev3_GetLightState(void *s, D3DLIGHTSTATETYPE st, DWORD *v) { return dev_GetLightState(&DEV3(s)->iface, st, v); }
static HRESULT WINAPI dev3_SetLightState(void *s, D3DLIGHTSTATETYPE st, DWORD v) { return dev_SetLightState(&DEV3(s)->iface, st, v); }
static HRESULT WINAPI dev3_SetTransform(void *s, D3DTRANSFORMSTATETYPE t, D3DMATRIX *m) { return dev_SetTransform(&DEV3(s)->iface, t, m); }
static HRESULT WINAPI dev3_GetTransform(void *s, D3DTRANSFORMSTATETYPE t, D3DMATRIX *m) { return dev_GetTransform(&DEV3(s)->iface, t, m); }
static HRESULT WINAPI dev3_MultiplyTransform(void *s, D3DTRANSFORMSTATETYPE t, D3DMATRIX *m) { return dev_MultiplyTransform(&DEV3(s)->iface, t, m); }
static HRESULT WINAPI dev3_DrawPrimitive(void *s, D3DPRIMITIVETYPE prim, DWORD fvf, void *verts, DWORD n, DWORD flags)
{
    draw3(DEV3(s), prim, fvf, verts, n, NULL, 0, flags);
    return D3D_OK;
}
static HRESULT WINAPI dev3_DrawIndexedPrimitive(void *s, D3DPRIMITIVETYPE prim, DWORD fvf, void *verts, DWORD n,
                                                WORD *idx, DWORD nidx, DWORD flags)
{
    draw3(DEV3(s), prim, fvf, verts, n, idx, nidx, flags);
    return D3D_OK;
}
static HRESULT WINAPI dev3_SetClipStatus(void *s, D3DCLIPSTATUS *c) { return D3D_OK; }
static HRESULT WINAPI dev3_GetClipStatus(void *s, D3DCLIPSTATUS *c) { memset(c, 0, sizeof *c); return D3D_OK; }
UNIMPL5(dev3_DrawPrimitiveStrided)
UNIMPL7(dev3_DrawIndexedPrimitiveStrided)
static HRESULT WINAPI dev3_DrawPrimitiveVB(void *s, D3DPRIMITIVETYPE prim, void *buf, DWORD start, DWORD n, DWORD flags)
{
    VertexBuffer *vb = vb_from(buf);
    if (!vb || start + n > vb->count) return DDERR_INVALIDPARAMS;
    if (vb_clipped(vb, start, n, NULL)) {
        stages_apply(DEV3(s));      /* the texture stages into the render states raster.c reads, as draw3 does */
        if (g_log_level >= 2) log_states(DEV3(s), 0x10000 | vb->fvf);
        raster_draw_clip(DEV3(s), prim, vb->clip + start * RASTER_CLIP_FLOATS, vb->data + start * fvf_size(vb->fvf),
                         vb->fvf, n, NULL, 0);
    } else {
        if (g_log_level >= 2) log_once("DrawPrimitiveVB without clip data: fvf 0x%lx, %lu vertices from %lu%s", vb->fvf, n, start,
                                       vb->clip_ok ? " (processed buffer, positions changed or not processed)" : "");
        draw3(DEV3(s), prim, vb->fvf, vb->data + start * fvf_size(vb->fvf), n, NULL, 0, flags);
    }
    return D3D_OK;
}
static HRESULT WINAPI dev3_DrawIndexedPrimitiveVB(void *s, D3DPRIMITIVETYPE prim, void *buf, WORD *idx, DWORD nidx, DWORD flags)
{
    VertexBuffer *vb = vb_from(buf);
    if (!vb) return DDERR_INVALIDPARAMS;
    BOOL clip = vb_clipped(vb, 0, nidx, idx);
    if (clip) stages_apply(DEV3(s));
    if (clip && g_log_level >= 2) log_states(DEV3(s), 0x10000 | vb->fvf);
    if (clip) raster_draw_clip(DEV3(s), prim, vb->clip, vb->data, vb->fvf, vb->count, idx, nidx);
    else {
        if (g_log_level >= 2) log_once("DrawIndexedPrimitiveVB without clip data: fvf 0x%lx%s", vb->fvf,
                                       vb->clip_ok ? " (processed buffer, positions changed or not processed)" : "");
        draw3(DEV3(s), prim, vb->fvf, vb->data, vb->count, idx, nidx, flags);
    }
    return D3D_OK;
}
UNIMPL5(dev3_ComputeSphereVisibility)
static HRESULT WINAPI dev3_GetTexture(void *s, DWORD stage, void **out)
{
    Device *d = DEV3(s);
    if (stage >= MAX_STAGES) return DDERR_INVALIDPARAMS;
    Surface *t = d->stage_tex[stage];
    if (t) surface_addref(t);
    *out = t ? &t->tex2 : NULL;
    return D3D_OK;
}
static HRESULT WINAPI dev3_SetTexture(void *s, DWORD stage, void *tex)
{
    Device *d = DEV3(s);
    if (stage >= MAX_STAGES) return DDERR_INVALIDPARAMS;
    Surface *t = surface_from_tex2(tex);
    if (tex && !t) log_once("SetTexture: not one of our textures");
    if (t) surface_addref(t);
    if (d->stage_tex[stage]) surface_release(d->stage_tex[stage]);
    d->stage_tex[stage] = t;
    return D3D_OK;
}
static HRESULT WINAPI dev3_GetTextureStageState(void *s, DWORD stage, D3DTEXTURESTAGESTATETYPE st, DWORD *v)
{
    if (stage >= MAX_STAGES || (DWORD)st >= 32) return DDERR_INVALIDPARAMS;
    *v = DEV3(s)->tss[stage][st];
    return D3D_OK;
}
static HRESULT WINAPI dev3_SetTextureStageState(void *s, DWORD stage, D3DTEXTURESTAGESTATETYPE st, DWORD v)
{
    Device *d = DEV3(s);
    if (stage >= MAX_STAGES || (DWORD)st >= 32) return DDERR_INVALIDPARAMS;
    d->tss[stage][st] = v;
    if (stage == 0 && (st == D3DTSS_MAGFILTER || st == D3DTSS_MINFILTER)) d->tss_filters = TRUE;
    if (st == D3DTSS_ADDRESS) d->tss[stage][D3DTSS_ADDRESSU] = d->tss[stage][D3DTSS_ADDRESSV] = v;
    return D3D_OK;
}
static HRESULT WINAPI dev3_ValidateDevice(void *s, DWORD *passes) { if (passes) *passes = 1; return D3D_OK; }

static const void *const dev3_vtbl[42] = {
    dev3_QueryInterface, dev3_AddRef, dev3_Release, dev3_GetCaps, dev3_GetStats, dev3_AddViewport,
    dev3_DeleteViewport, dev3_NextViewport, dev3_EnumTextureFormats, dev3_BeginScene, dev3_EndScene,
    dev3_GetDirect3D, dev3_SetCurrentViewport, dev3_GetCurrentViewport, dev3_SetRenderTarget, dev3_GetRenderTarget,
    dev3_Begin, dev3_BeginIndexed, dev3_Vertex, dev3_Index, dev3_End, dev3_GetRenderState, dev3_SetRenderState,
    dev3_GetLightState, dev3_SetLightState, dev3_SetTransform, dev3_GetTransform, dev3_MultiplyTransform,
    dev3_DrawPrimitive, dev3_DrawIndexedPrimitive, dev3_SetClipStatus, dev3_GetClipStatus,
    dev3_DrawPrimitiveStrided, dev3_DrawIndexedPrimitiveStrided, dev3_DrawPrimitiveVB, dev3_DrawIndexedPrimitiveVB,
    dev3_ComputeSphereVisibility, dev3_GetTexture, dev3_SetTexture, dev3_GetTextureStageState,
    dev3_SetTextureStageState, dev3_ValidateDevice,
};
