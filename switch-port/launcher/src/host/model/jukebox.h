/* The launcher's Jukebox: the game's songs, read from the player's disc image and made playable without the game
 * (jukebox.c: the PC launcher's src/jukebox-songs.js, jukebox-render.js, musyx-music.js and xd-disc.js, in C). */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int sound;          /* the game's sound id */
    char name[80];
    float seconds;      /* played once through (0: unknown) */
    int is_short;       /* a jingle: under 20 seconds (listed after the tunes) */
    int is_sfx;         /* a sound effect (the Jukebox's second tab: jukebox-effects.js), listed after the songs */
} JbTrack;

typedef struct {
    int16_t* pcm;       /* stereo, interleaved */
    int frames, rate;
    int loop_start, loop_end;   /* the part that repeats, in frames, or -1 */
} JbSong;

/* The disc's songs, then its sound effects: how many, or -1 and why. Replaces the list read before. */
int jb_load(const char* iso, char* why, size_t why_size);
const JbTrack* jb_tracks(int* count);
/* One song made playable: 1, or 0 and why. The caller frees out->pcm. most: only its first so many seconds (0: whole),
 * for a long song to start from while the rest is made (jukebox-page.js HEAD). */
int jb_render(int sound, double most, JbSong* out, char* why, size_t why_size);
void jb_unload(void);
