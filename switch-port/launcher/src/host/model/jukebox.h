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
    char file[64];      /* a song's name for a file of the player's that replaces it in the game (soundtrack.h); "": an effect */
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

/* The list's search and order (jukebox-page.js plain, typeOf, COMPARE). */
/* text without case and accents ("Pokémon" is "pokemon"), as the search compares it */
void jb_plain(const char* text, char* out, size_t size);
/* two names in a list's order: case and accents don't count, numbers go by their value ("effect 9" before "effect 10") */
int jb_name_cmp(const char* a, const char* b);
/* what a track is: "Tune", "Battle" or "Jingle"; an effect's group ("General", "Battle", "Motion") */
void jb_type(const JbTrack* t, char* out, size_t size);
enum { JB_SORT_GAME, JB_SORT_NAME, JB_SORT_NAME_DESC, JB_SORT_TYPE, JB_SORT_LENGTH, JB_SORT_LENGTH_DESC, JB_SORTS };
/* order: n places in list, put into that order; names: each place's shown name (the translated one), beside it */
void jb_sort_view(const JbTrack* list, int* order, const char** names, int n, int sort);
