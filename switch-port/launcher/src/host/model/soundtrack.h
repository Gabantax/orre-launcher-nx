/* Custom soundtrack: the player's own music files, each played by the game in place of one of its songs (the port's
 * host/music.c, COLO_SOUNDTRACK). The PC launcher's src/soundtrack.js in C, with one difference: a file is moved, not
 * copied. The player's files wait in one folder for both games (the library); one given to a song is renamed into the
 * game's folder as <song>.<its extension>, and goes back to the library under its own name (names.txt there keeps it)
 * when the song is given another or the game's own is wanted again. A rename is quick at any size and a file is always in
 * one of the two places. So a file plays for one song; a second copy of it plays for a second.
 * Why a file of its own: no page and no SDL in it, so soundtrack-test.sh runs it alone, beside the PC's. */
#pragma once
#include <stddef.h>

typedef struct { char song[64]; char file[256]; } StFile;

/* a file's song: its name in small letters without its extension; 0 for one the game doesn't read (soundtrack.js stemOf) */
int st_stem(const char* name, char* out, size_t size);
/* the songs replaced in a game's folder, in the files' order (soundtrack.js list): how many; *out is the caller's to free */
int st_list(const char* folder, StFile** out);
/* the files waiting in the library, A to Z (.song is not set) */
int st_library(const char* library, StFile** out);
/* the library's `file` plays in place of `song`; the one it had goes back to the library. 0 and why: it
 * doesn't, and no file is lost (the one it had may be back in the library) */
int st_assign(const char* folder, const char* library, const char* song, const char* file, char* why, size_t size);
/* the game's own song again: its file back to the library */
int st_restore(const char* folder, const char* library, const char* song, char* why, size_t size);
