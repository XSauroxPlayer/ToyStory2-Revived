/* Copies the game from an original disc (image or folder) into the game folder: see disc.c. */
#pragma once

typedef void (*DiscProgress)(unsigned long long done, unsigned long long total, void *ctx);

/* Returns NULL when done (lang then holds "en" or "it"), else a message for the player. progress may be NULL. */
const char *disc_import(const char *src, const char *game_dir, DiscProgress progress, void *ctx, char lang[3]);
