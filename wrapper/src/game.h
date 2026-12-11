#pragma once
#include <windows.h>
/* game.c: Toy Story 2 (toy2_en.exe, toy2_it.exe): builds, install keys, virtual CD and per-language data */
void game_init(HMODULE game, const char *dir, const char *ini);
const char *game_language(void);        /* "en" or "it" */
/* writes a jump to fn over the first bytes at addr when they are expect (n bytes, at least 5) */
BOOL patch_jump(DWORD addr, const BYTE *expect, int n, void *fn);
/* widescreen: the picture is this many times as wide as 4:3 (1 = not wider) */
void game_wide_cull(float wide);
