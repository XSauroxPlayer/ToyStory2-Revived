#pragma once
#include <windows.h>

void present_config(const char *ini);
void present_install_hooks(HMODULE exe);
BOOL present_capture_mouse(void);
struct Surface;
int present_wide_pad(const struct Surface *s, int k);
void input_install_hooks(HMODULE exe, BOOL exclusive_mouse, const char *ini);
BOOL input_test_cursor(POINT *p);

/* Replaces the address of an imported function in mod's import table; *orig gets the old one. */
void hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig);
void hook_iat_ordinal(HMODULE mod, const char *dll, WORD ordinal, void *repl, void **orig);
/* audio.c: tests in the background (TS2_MUTE=1) are silent */
void audio_install_hooks(HMODULE exe);
BOOL test_muted(void);
