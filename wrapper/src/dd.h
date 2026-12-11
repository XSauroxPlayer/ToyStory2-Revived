/* Our own DirectDraw + Direct3D 6 (DirectDraw4 / Direct3D3, with the DirectDraw2 / Direct3D2 interfaces underneath)
   for Toy Story 2: shared types. */
#pragma once
#define CINTERFACE
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
#include "log.h"

const char *fmt_sd(const void *sd);      /* hook.c */

/* Every COM interface of ours is a pointer to a vtable stored at the start of a field of the object. */
typedef struct { const void *const *vtbl; } Iface;
#define CONTAINER(ptr, type, field) ((type *)((BYTE *)(ptr) - offsetof(type, field)))

/* A method we do not implement: logs its name once and fails. N is the number of arguments after `this`. */
void dd_unimplemented(const char *name);
#define UNIMPL0(fn) static HRESULT WINAPI fn(void *s) { dd_unimplemented(#fn); return E_NOTIMPL; }
#define UNIMPL1(fn) static HRESULT WINAPI fn(void *s, void *a) { dd_unimplemented(#fn); return E_NOTIMPL; }
#define UNIMPL2(fn) static HRESULT WINAPI fn(void *s, void *a, void *b) { dd_unimplemented(#fn); return E_NOTIMPL; }
#define UNIMPL3(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c) { dd_unimplemented(#fn); return E_NOTIMPL; }
#define UNIMPL4(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d) { dd_unimplemented(#fn); return E_NOTIMPL; }
#define UNIMPL5(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e) { dd_unimplemented(#fn); return E_NOTIMPL; }
#define UNIMPL7(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e, void *f, void *g) { dd_unimplemented(#fn); return E_NOTIMPL; }

typedef struct DDraw DDraw;
typedef struct Surface Surface;
typedef struct Palette Palette;
typedef struct Device Device;

/* ---- DirectDraw ---- */

struct DDraw {
    Iface dd1, dd2, dd4, d3d2, d3d3;
    LONG ref;
    HWND hwnd;
    DWORD coop;
    int width, height, bpp;     /* the display mode the game set (0 = desktop) */
    Surface *primary;
};

struct Palette {
    Iface iface;
    LONG ref;
    PALETTEENTRY entries[256];
    DWORD rgb565[256];          /* entries converted to the surface format, refreshed on change */
    DWORD version;              /* bumped on every change */
};

typedef struct Clipper {
    Iface iface;
    LONG ref;
    HWND hwnd;
} Clipper;

/* Pixel memory: a DIB section, so GetDC works on every surface. Front and back buffers swap these on Flip. */
typedef struct {
    BYTE *bits;
    HBITMAP dib;
    HDC dc;
    HGDIOBJ old_bmp;
    /* 3D targets: the same picture at g_render_scale times the size, where the 3D is drawn. When hi_live, hi
       holds the current picture and bits is stale; 2D access brings it back down (surface_lowres). */
    WORD *hi;                   /* bits of hi_dib, so GDI can draw on it too */
    HBITMAP hi_dib;
    HDC hi_dc;
    HGDIOBJ hi_old_bmp;
    int hi_k;
    BOOL hi_live;
    /* GPU back end (gpu.c): the picture as a GPU render target; when gpu_live it is the current one */
    void *gpu;
    BOOL gpu_live;
    /* times in a row (every frame or every other) the game took the GPU picture back for 2D (the menus draw their page over the 3D every
       frame): then the picture ends up low-res anyway, and the 3D is drawn at the mode's size (low_res) */
    LONG readback_frame;
    int readback_streak;
    BOOL low_res;
} Buffer;

typedef struct PrivData {     /* IDirectDrawSurface4::SetPrivateData */
    struct PrivData *next;
    GUID tag;
    DWORD size;
    BOOL iunknown;
    BYTE data[];
} PrivData;

struct Surface {
    Iface dds;                  /* IDirectDrawSurface, 2 and 3: same pointer, one vtable */
    Iface dds4;                 /* IDirectDrawSurface4 (DDSURFACEDESC2, DDSCAPS2) */
    Iface tex2, tex1;
    LONG ref;
    DDraw *dd;
    DWORD caps;
    int w, h, pitch, bpp;
    DDPIXELFORMAT pf;
    Buffer buf;
    WORD *zbits;                /* z-buffers keep plain memory */
    WORD *hi_z;                 /* z-buffer at hi_zk times the size, for high-resolution 3D */
    int hi_zk;
    DWORD caps2;                /* DDSCAPS2 dwCaps2 (DirectDraw4 surfaces) */
    Surface *mip;               /* next smaller level of a mipmap chain */
    PrivData *priv;
    Surface *back;              /* flipping chain: primary -> back buffer */
    Surface *zbuffer;           /* attached z-buffer */
    Surface *chain_owner;       /* back buffer: the primary that owns it */
    Palette *pal;
    Clipper *clipper;
    DWORD ck_flags;             /* DDCKEY_SRCBLT etc. that are set */
    DDCOLORKEY ck_src, ck_dst;
    int dc_count;
    DWORD tex_handle;
    DWORD version;              /* bumped whenever the pixels or the color key may have changed */
    /* texture decoded to ARGB8888 for the rasterizer, valid while the versions match */
    DWORD *tex_argb;
    BYTE *tex_keyed;            /* 1 where the texel matches the source color key (NULL: no key) */
    DWORD tex_version, tex_pal_version;
    BOOL tex_alpha;             /* the format has an alpha channel */
    void *gpu_tex;              /* gpu.c: the texture on the GPU */
    void *gpu_depth;            /* gpu.c: z-buffer surfaces, the depth buffer on the GPU */
    void *gpu_sprite;           /* gpu.c: the picture as a source of 2D copies onto a GPU picture */
};

/* ---- Direct3D ---- */

typedef struct Material {
    Iface iface;
    LONG ref;
    D3DMATERIAL m;
    DWORD handle;
} Material;

typedef struct Light {
    Iface iface;
    LONG ref;
    D3DLIGHT2 l;
    struct Viewport *vp;
} Light;

#define MAX_LIGHTS 16
typedef struct Viewport {
    Iface iface;
    LONG ref;
    D3DVIEWPORT2 v2;
    BOOL is_v2;                 /* last set with SetViewport2 */
    D3DVIEWPORT v1;
    DWORD background;           /* material handle */
    Light *lights[MAX_LIGHTS];
    int nlights;
    Device *dev;
} Viewport;

#define MAX_VIEWPORTS 8
#define MAX_STAGES 8
struct Device {
    Iface iface;                /* IDirect3DDevice2 */
    Iface iface3;               /* IDirect3DDevice3 */
    LONG ref;
    DDraw *dd;
    Surface *target;
    Viewport *viewports[MAX_VIEWPORTS];
    int nviewports;
    Viewport *current;
    DWORD rs[256];              /* render states */
    DWORD ls[16];               /* light states */
    D3DMATRIX world, view, proj;
    /* Begin / Vertex / End */
    D3DPRIMITIVETYPE imm_prim;
    D3DVERTEXTYPE imm_vt;
    BYTE *imm_verts;
    int imm_count, imm_cap;
    /* Direct3D 6: textures and texture stage states, turned into the Direct3D 5 render states above */
    Surface *stage_tex[MAX_STAGES];
    DWORD tss[MAX_STAGES][32];
    BOOL tss_filters;           /* the game set the stage 0 filters; else its D3D5 TEXTUREMAG/MIN states stand */
};

/* ---- shared functions ---- */

/* activity counters, logged by the watchdog in dd_main.c */
extern volatile LONG g_stat_frames, g_stat_draws, g_stat_zdraws, g_stat_blts, g_stat_locks, g_stat_rt2d, g_stat_readbacks,
    g_stat_uploads;
void stat_2d_write(Surface *s);         /* a 2D write (Blt, Lock, GetDC) to a surface */

extern DDraw *g_dd;                      /* the DirectDraw object the game uses */
HRESULT ddraw_create(DDraw **out);
HRESULT ddraw_query(DDraw *dd, REFIID iid, void **out);
ULONG ddraw_release(DDraw *dd);
extern ULONG_PTR g_text_overlay_caller;  /* surface.c: GetDC from there over the 3D draws on a GPU layer */
Surface *surface_from(void *iface);      /* NULL if not one of ours */
Surface *surface_from_tex2(void *iface);
HRESULT surface_create(DDraw *dd, const DDSURFACEDESC2 *sd, Surface **out);
DWORD texture_handle(Surface *s);
void surface_addref(Surface *s);
void surface_release(Surface *s);
Palette *palette_from(void *iface);
HRESULT palette_create(DWORD flags, const PALETTEENTRY *entries, Palette **out);
HRESULT clipper_create(Clipper **out);
void palette_release(Palette *p);
void clipper_release(Clipper *c);
const void *const *surface_vtbl(void);

extern const void *const d3d2_vtbl[], *const d3d3_vtbl[];
Material *material_from_handle(DWORD handle);
Surface *texture_from_handle(DWORD handle);
void texture_set_handle(Surface *s, DWORD handle);
void matrix_multiply(D3DMATRIX *out, const D3DMATRIX *a, const D3DMATRIX *b);

/* High-resolution 3D: 3D targets are drawn at g_render_scale times the display mode (1 = original). */
extern int g_render_scale;
int surface_hires(Surface *s);           /* scale to draw s at (1 = low res); makes the hi buffer current */
WORD *surface_hires_z(Surface *z, int k);
void surface_lowres(Surface *s);         /* before 2D access: brings the picture back to the low-res buffer */

void present_frame(Surface *front);      /* shows a frame of the primary surface */
extern BOOL g_game_paces;                /* the game waits for its frames itself: Flip does not pace */
extern int g_max_fps;                    /* Flip paces the game to this many frames a second; 0 = monitor refresh */
void present_set_mode(HWND hwnd, int w, int h);

void raster_draw(Device *dev, D3DPRIMITIVETYPE prim, D3DVERTEXTYPE vt, const void *verts, DWORD nverts,
                 const WORD *indices, DWORD nindices, DWORD flags);
void raster_clear(Device *dev, DWORD count, const D3DRECT *rects, DWORD flags);
void raster_clear_color(Device *dev, DWORD count, const D3DRECT *rects, DWORD flags, DWORD argb);
void raster_flush(void);                 /* draws the queued triangles: before anything touches pixels */
HRESULT raster_transform_vertices(Viewport *vp, DWORD n, D3DTRANSFORMDATA *td, DWORD flags, DWORD *offscreen);
/* DX6 ProcessVertices: n vertices of src (format src_fvf, untransformed) transformed and lit into dst (dst_fvf,
   pre-transformed; may be NULL) and into clip (RASTER_CLIP_FLOATS each, clip space), drawn by raster_draw_clip */
#define RASTER_CLIP_FLOATS 14
HRESULT raster_process(Device *d, DWORD op, const BYTE *src, DWORD src_fvf, DWORD n, float *clip, BYTE *dst, DWORD dst_fvf);
void raster_draw_clip(Device *d, D3DPRIMITIVETYPE prim, const float *clip, const BYTE *tl, DWORD tl_fvf, DWORD nverts,
                      const WORD *indices, DWORD nindices);

static inline WORD rgb_to_565(DWORD r, DWORD g, DWORD b) { return (WORD)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }
