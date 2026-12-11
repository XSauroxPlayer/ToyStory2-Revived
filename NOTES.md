# Toy Story 2: notes

Toy Story 2: Buzz Lightyear to the Rescue (Traveller's Tales / Activision, PC 1999). Findings behind the port.
Addresses are of the Italian build unless said otherwise.

## Discs and builds

| | English | Italian |
| --- | --- | --- |
| ISO | 655,325,184 bytes, MD5 `5b1ab2835aeb31025a74aa1b75f2bc55` | 624,023,552 bytes, MD5 `8298bf386c241ddaa241ecc03d59d51f` |
| `toy2.exe` | PE timestamp `0x381979b4` (1999-10-29), MD5 `9a0b9432ac4dd8c06e7e46d4ceaec3cf` | `0x38aaefb0` (2000-02-16), MD5 `0434f70e599c7129bd021c7150559a59` |

Disc layout: `Setup\Toy2\HD\toy2.exe` and `HD\data\*` (what the installer copied), `Setup\Toy2\CD\` (`audio\*.wav`
music, `rtlibs\*.dll` films, `validate.tta` the CD check). The two discs share 563 files (194 MB); about 157 differ
(speech under the same `us*` names, pictures with text, films, some levels). `tools\build.py` writes the shared ones
to `game\data\common` and the others to `game\data\en` and `game\data\it`, the CD files under `cd\`.

The films are MPEG-1 system streams named `.dll`; the game plays them with DirectShow (`AMMultiMediaStream`), which
Windows 11 still has.

The data globals of the English build are those of the Italian minus `0x3000` around `0x53f000`; its code around
`0x431d50` is `0x10` lower (`tools\findsig.py en <addr>` finds a function in the other build).

## Registry, paths, CD

`FUN_004a7830` reads `HKLM\Software\TravellersTalesToyStory2`: `path` (the installed data, with a trailing `\`),
`cdpath` (the CD folder), `allow32bit`. It then opens `cdpath + "validate.tta"` and stops with "Unable to find file"
without it. The game only reads the registry (`RegOpenKeyExA`, `RegQueryValueExA`, `RegCloseKey`).

`game.c` answers the key itself (no real key is opened): `path = ?:\data\`, `cdpath = ?:\data\cd\`. Every file
function the game uses (`CreateFileA`, `DeleteFileA`, `mmioOpenA`, `LoadImageA`, and `MultiByteToWideChar` for the
film names given to DirectShow) maps `?:\data\X` to `save\<lang>\X` if there, else `data\<lang>\X`, else
`data\common\X`. A file opened for writing goes to `save\<lang>`, copied there first when opened for update.

Saves (`Toy200.sav`..`Toy299.sav`), settings (`toy2.cfg`) and the error log (`toy2.err`) are opened by bare name in
the current folder: the same mapping sends them to `save\<lang>`, so the settings start from the disc's `toy2.cfg`.
The game also tries `c:\toy2.ini` and `\cd\toy2.ini` (debug settings, read only); they are left alone.

## Device and screen mode

`FUN_00412b60` (direct6.cpp) enumerates with `DirectDrawEnumerateExA` (taken with `GetProcAddress` from
`DDRAW.DLL`), creates DirectDraw, asks for `IDirectDraw4` and `IDirect3D3` and enumerates the devices. The system
DirectDraw gave it nothing it liked: "Soft Abort direct6.cpp line 103 Unable to enumerate a suitable device". Our
`ddraw.dll` exports its own `DirectDrawEnumerateEx*` (the primary display only).

At every start `FUN_00432030` (modesel.cpp) shows "Screen Mode Select", a small window with `pcbits\rezsel.bmp`
(through `LoadImageA`) and keyboard choices. State in `0x53f5b0` (0 device, 1 renderer, 2 resolution, 3 window,
4 done), window `0x53f598`, driver `0x53f588`; `FUN_00431d50` selects the first hardware driver, `FUN_00431db0(i)`
mode i. The driver's mode list starts at driver+0x148, one DDSURFACEDESC2 every 0xa4 bytes (height +8, width +0xc).
`game.c` hooks `PeekMessageA`: once the window exists it selects the hardware driver and the largest mode not above
`[game] resolution`, and sets the state to 4. The game offers 4:3 modes 640x480 to 1600x1200.

## Direct3D 6 vertex pipeline

The 2D, the HUD and the backdrop are pre-transformed vertices; the level geometry and the characters go through
`IDirect3DVertexBuffer::ProcessVertices` (operations `0x405` = transform, light, clip, and `0x401`) from untransformed
buffers (`D3DFVF_XYZ|NORMAL|DIFFUSE|TEX1`) into TL buffers (`0x1c4`), then `DrawIndexedPrimitiveVB`.

`raster_process` transforms by world, view and projection, lights and fogs, and keeps each vertex in clip space next
to the TL result. `DrawPrimitiveVB` / `DrawIndexedPrimitiveVB` draw from clip space (so the GPU clips, as Direct3D
clipped them) while the TL positions are still those ProcessVertices wrote; colours, fog and texture coordinates are
read from the TL data, which the game may change after a `Lock`. A vertex behind the eye gets its true projection
with a negative rhw, as in Direct3D: it used to be (0, 0) with rhw 1, and the game draws some of these TL vertices
itself, so triangles reached out to the top left corner as long diagonal slivers. Pre-transformed triangles with
only some corners without a valid rhw are left out (the game's own effect lists also have all-zero unused slots).

Pre-transformed corners with a negative rhw (behind the eye) are not drawn at all: the game projects parts of its
scenery itself and sends those too (grey spikes in the Etch A Sketch level's sky when drawn flat). rhw 0 on all
three corners is a 2D triangle.

Texture filtering: the game picks it per material with the Direct3D 5 render states TEXTUREMAG/TEXTUREMIN (material
flag 0x200, `FUN_004ad810(0x11, 1|2)`) and never sets the stage filters, so the stage states may only override
them once the game has set one itself (`tss_filters`). Before, every draw was point sampled.

Specular: a Direct3D 6 device starts with SPECULARENABLE off (Direct3D 5: on). The game never sets it, and its
fade and loading quads carry stray specular colours: added, they were the green and blue gradients between
screens.

The vertex buffer draws must apply the texture stage states like the other draws: without it every VB draw used
the texture of the draw before it, and the levels came out with wrong textures everywhere (green patchwork walls,
a pink carpet in Andy's room; black patches in the Etch A Sketch level preview).

Lighting: the material is diffuse 1.96, ambient 1, specular 2 with power 1, four directional lights, and
`D3DLIGHTSTATE_COLORVERTEX` (8) on, which Direct3D 6 has on by default: the vertex's diffuse and specular colors
replace the material's. Without it Buzz came out plain white.

## Draw distance

Detail table (it 0x50bd28, en 0x508d28; `FUN_004cf1d0(level)` copies one entry, the level from `toy2.cfg`'s second
dword, "configurazione grafica" in the options; medium by default): 3 x { background pass from, foreground pass
to, background near, foreground near, level pieces within, other pieces beyond } = low {3000, 3500, 50, 55, 10000,
0}, medium {5000, 6500, 40, 60, 10000, 0}, high {10000, 12000, 40, 60, 12000, 1000}. The pieces distances go
squared to `FUN_004bd8d0` (0x50b8b0/b4), used by the level piece loop `FUN_004bd920`. Camera far plane 48000
(fog 24000-48000, `FUN_004b4190`). `[game] draw_distance` (default 48000) raises "foreground to" and "pieces within"
in all three entries; the depth buffer is 32-bit float, so one pass to 48000 keeps its precision.

Coins and pickups have their own radius: the frame (it `FUN_00441050`) loads the level's view radius
(it 0x54ef00 / en 0x54bef0, 0x680 in levels, also the size of a table at 0x55ac30, so it must stay) and draws
coins within 4x it (6656) and the other pickups within 8x it, fading in at the edge. Those two
`mov eax, [0x54ef00]` (it 0x4413ca, 0x44171c; en 0x4412ea, 0x44163c) become `mov eax, imm` for a radius of half the
draw distance: the sprites are drawn without fog.

## Frame timing

The game paces itself (it `FUN_00490950`): each frame it counts the 60 Hz ticks since the last one, moves its logic
that many, then waits for the rest with `FUN_004acdf0(ms)` (en `0x4ab950`, cdecl, signed): `Sleep(1)` in a loop
timed with `rdtsc`, calibrated against `Sleep(1000)` at start. The time is taken again after the wait, so the
overshoot is lost. On Windows 98 `Sleep(1)` was about 1 ms; since Windows 10 2004 the timer resolution is per
process and `Sleep(1)` takes up to 15.6 ms: the logic ran at about 36 ticks a second, the game in slow motion.
`game.c` replaces the wait with a precise one (high-resolution waitable timer, then a spin; a negative wait returns
at once) and turns off the wrapper's own frame limit. Levels run at 56-62 frames a second, one tick each.

Films: `FUN_004dce10` calls `IDirectDrawStreamSample::Update` (continuous) for every frame and blits the sample
surface to the back buffer; they play at 30 frames a second.

Between screens the game shows for a moment a full-screen quad with coloured corners (a gradient): drawn by the game
itself, not a rendering fault.

## Sound

DirectSound and DirectShow, both still in Windows. `audio.c` silences both for test runs only (`TS2_MUTE=1`):
volume control added to every secondary buffer and held at the minimum, and the films' graph muted through
`IBasicAudio`.

## Release without the game

The release zip holds only the port (ddraw.dll, ToyStory2.exe, ini, readme). The launcher copies the game from the
player's disc (`launcher/disc.c`): an ISO 9660 image read directly (Joliet names when present; raw 2352-byte
sectors of .bin/.img/.mdf too, mode 1 or 2) or a folder (the CD drive or a copy). It takes `Setup/Toy2/HD/data` to
`data/<l>/`, `Setup/Toy2/CD` to `data/<l>/cd/` and `Setup/Toy2/HD/toy2.exe` to `toy2_<l>.exe`, with the same skip
list as `tools/build.py`. The language comes from the exe's PE timestamp (en 0x381979b4, it 0x38aaefb0); the exe is
written last, so a language counts as present only after a complete copy. Nothing goes to `data/common` (that
sharing is only `tools/build.py`'s), and the DLL's lookup (`data/<l>`, then `data/common`) finds everything.
Checked: both images imported this way are byte-identical to the `tools/build.py` folder, and the game runs in both
languages. `ToyStory2.exe --add-disc <image or folder>` does it without the window (exit code 0 when done).
