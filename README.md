# Toy Story 2 Revived

*[Leggi in italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![Andy's House, drawn at 1920x1440](docs/screenshot.png)

**Toy Story 2: Buzz Lightyear to the Rescue** (1999, Traveller's Tales / Activision) for PC, running on Windows 10
and 11 from a folder, in English and Italian. The game was made for DirectDraw and Direct3D 6 on Windows 95/98 and
installed itself from the CD, with its paths in the registry. On Windows 11 it stops at "Unable to enumerate a suitable device".
This project gives it a new `ddraw.dll`, written from scratch, that draws the game with Direct3D 11 at the
resolution of your monitor, and lets it run without installer, CD or registry.

The original executables of both discs (English 1999-10-29, Italian 2000-02-16) are unchanged: the fix is one DLL
next to them, a small language launcher and a settings file.

## Play

You need the original PC disc, English or Italian (or both, for both languages): the CD itself, a copy of its files
or a disc image (`.iso`, or a raw `.bin`/`.img`/`.mdf`). The game is not included.

1. Download `ToyStory2-Revived.zip` from the [Releases](../../releases) page and unzip it.
2. Run `Toy Story 2\ToyStory2.exe`. The first time, click **From a disc image...** or **From the CD or a folder...**
   and pick your disc: the launcher copies the game into the folder (about 600 MB a disc, a minute or less).
   Repeat with the other disc to add its language.
3. Pick the language.

You don't need to install anything, and nothing is written to the registry or outside the folder. The game runs in a
borderless full-screen window at the size of your monitor. Saved games and the game's own settings are kept in
`save\en` and `save\it`, one per language.

## What it fixes

- **Graphics.** `ddraw.dll` implements what the game uses from DirectDraw 4 and Direct3D 6 on Direct3D 11,
  including the Direct3D 6 vertex pipeline (vertex buffers, `ProcessVertices` with transform, lighting and clipping).
  A software renderer stays as a fallback.
- **High resolution.** The 3D is drawn at the size it has on screen (1920x1440 on a 1440p monitor); menus, films and
  the HUD are scaled sharp.
- **No installation.** The game read its data and CD folders from the registry and checked for the CD: our DLL
  answers those registry reads itself and points them at the folder. The films, the music and the data of each
  language come from the folder.
- **Screen mode window.** The game asked for the 3D card and the resolution at every start in a small window that
  is unreadable on today's monitors. It is skipped; the resolution is set in the ini (`resolution=ask` shows it).
- **Speed.** The game timed its frames with `Sleep(1)`, which takes up to 15.6 ms on Windows 10 and 11: it ran in
  slow motion. Its wait is replaced by a precise one.
- **Draw distance.** The game drew objects and pieces of the scenery only up to 3500-12000 units (its detail
  setting), far short of its fog at 48000, and the coins only within 6656: things popped up in plain sight. They
  are now drawn as far as the fog, the coins (not fogged) as far as the fog starts (`draw_distance`).
- **Saves.** The game wrote its saves, settings and error log next to its executable; each language now has its own
  `save` folder.
- **Wide screens (optional).** `widescreen=1` fills the whole width of 16:9 and 21:9 monitors with the 3D.

## Settings

`ToyStory2Revived.ini`, next to the game. The game's own options (controls, sound, music) stay in its menus.

| Section | Key | Values (default first) | Effect |
| --- | --- | --- | --- |
| `[display]` | `mode` | `fullscreen`, `window` | fullscreen is a borderless window scaled to the monitor |
| `[display]` | `topmost` | `1`, `0` | keep the game window above other windows |
| `[display]` | `filter` | `sharp`, `smooth` | scaling of the 2D pictures (menus, films, HUD) |
| `[display]` | `integer_scale` | `0`, `1` | scale the 2D pictures by whole numbers only |
| `[display]` | `render_scale` | `0`, `1`..`8` | 3D resolution: 0 = as high as the screen allows, 1 = the game's, n = n times |
| `[display]` | `renderer` | `gpu`, `cpu` | Direct3D 11, or the software renderer if the graphics card gives trouble |
| `[display]` | `fill_cracks` | `1`, `0` | close the thin gaps between polygons that show at high resolution |
| `[display]` | `widescreen` | `0`, `1` | 4:3 with black borders, or 3D across the whole width of wide screens |
| `[game]` | `resolution` | `640x480`, `800x600`, `1024x768`, `1280x960`, `1600x1200`, `ask` | the game's own screen size; `ask` shows its screen mode window |
| `[game]` | `draw_distance` | `48000`, `0` | how far objects and scenery are drawn; `0` = the game's own limits |
| `[mouse]` | `capture` | `auto`, `on`, `off` | keep the cursor in the game (auto = in fullscreen only) |
| `[keys]` | `GameKey=YourKey, ...` | e.g. `Space=Enter` | extra physical keys for a game key (names as `Left`, `LCtrl`, `Numpad5`, `A`) |
| `[launcher]` | `language` | `ask`, `en`, `it` | show the language choice, or always start that language |
| `[debug]` | `log` | `1`, `0`, `2` | `ddraw_log.txt`: 0 none, 1 problems, 2 everything |

## Building

Needs 7-Zip and Visual Studio 2022 with C++.

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
```

It runs `build.bat` (the DLL and the launcher) and writes `dist\Toy Story 2\` and `dist\ToyStory2-Revived.zip`, which
hold only the port's files.

For development (Python 3 too), `python tools\build.py` builds `game\` from both disc images at once, read straight
from the ISOs: put them in `iso\en\ToyStory2.iso` (655,325,184 bytes, MD5 `5b1ab2835aeb31025a74aa1b75f2bc55`) and
`iso\it\ToyStory2.iso` (624,023,552 bytes, MD5 `8298bf386c241ddaa241ecc03d59d51f`), or pass `--en` / `--it`.
`build.bat` then copies the DLL and the launcher into it.

| Path | Contents |
| --- | --- |
| `wrapper\src\` | the `ddraw.dll` sources (C): DirectDraw, Direct3D, the GPU and software renderers |
| `wrapper\src\game.c` | what is specific to the game: registry, paths, saves, the screen mode window |
| `wrapper\ToyStory2Revived.ini` | the default settings |
| `launcher\` | `ToyStory2.exe`, the language choice; `disc.c` copies the game from the player's disc (image or folder) |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` and `deskrun.c` (test runs on a hidden desktop), `contact.py`, `fn.py`, `findsig.py`, `disasm.py`, `ghidra\` |
| `NOTES.md` | how the game and the port work, and the findings behind each fix |

## Testing

`tools\run_test.ps1` runs the game on a hidden desktop, muted, so it neither covers the screen nor takes the focus,
feeds it scripted keys and prints the log; the frames it saves go to `game\shots` (`tools\contact.py` makes a contact
sheet of them):

```
powershell -ExecutionPolicy Bypass -File tools/run_test.ps1 -Lang it -Seconds 66 -ShotsEvery 4 -Keys "22:Esc 26:Esc 30:Space 35:Space 40:Space 45:Space 50:Space 55:Space 58:Up+2500"
```

Environment variables read by `ddraw.dll`:

| Variable | Effect |
| --- | --- |
| `TS2_LOG_LEVEL=n` | log level, overrides `[debug] log` |
| `TS2_LOG=path` | log file instead of `ddraw_log.txt` |
| `TS2_TEST_KEYS=...` | scripted keys; the real keyboard is ignored: `s:Key`, `s:Key+ms`, `s:Key~Key` |
| `TS2_BACKGROUND_INPUT=1` | keyboard input also when the window is not in front |
| `TS2_MUTE=1` | silence the sound and the films |
| `TS2_SHOTS=n` | save the shown frame every n seconds in `shots\` (BMP) |
| `TS2_DUMP_FRAME=n` / `key` | write every 3D draw of frame n (or of the frame after F12) to `dump_frame.txt` |

## License

The code in this repository is under the [MIT License](LICENSE). Toy Story 2 and its data belong to their rights
holders. This is a fan project, not affiliated with or endorsed by Disney, Pixar, Activision or Traveller's Tales.

## Support

This project is free. If it is useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).
