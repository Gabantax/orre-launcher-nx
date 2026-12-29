/* The start screens' song as a file (ui/titlemusic.h plays it; launcher/export makes the file on a PC). */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "bake.h"
#include "fsutil.h"
#include "jukebox.h"

/* The one song of both games' start screens, from the Colosseum disc (the user's choice): its tool_music, "Battle Mode
 * Menu" in the Jukebox, by the disc's sound id. COLO_TITLE_SONG=<id> in settings.txt plays another of that disc. */
enum { TM_SONG = 30 };

/* The song loops between its own points; one without them starts over after its last sound. */
static void tm_loop_points(JbSong* s)
{
    if (s->loop_end > 0 && s->loop_end <= s->frames && s->loop_start >= 0 && s->loop_start < s->loop_end) return;
    int last = s->frames;
    while (last > 1 && s->pcm[(last - 1) * 2] < 200 && s->pcm[(last - 1) * 2] > -200 &&
           s->pcm[(last - 1) * 2 + 1] < 200 && s->pcm[(last - 1) * 2 + 1] > -200) last--;
    s->loop_start = 0; s->loop_end = last;
}

/* The song as it was made, kept beside the disc (<its folder>/cache/title-music-<sound>.bin, ~14 MB): making it takes
 * 20 s and more on the console, reading it back well under one; launcher/export/orre-export.sh makes the same file on a
 * PC. Told apart by the disc's size and fingerprint (bake.h bake_disc_key: a PC's copy is taken on the console) and
 * TM_CACHE_V (raised whenever the Jukebox's renderer changes what it makes; 2: the fingerprint instead of the disc
 * file's time). Head: magic, version, disc size, disc fingerprint (folded to 32 bits), sound, frames, rate, loop start,
 * loop end (u32 each, the machine's order), then the stereo PCM. */
#define TM_CACHE_V 2
/* (dir: the game's folder; NULL: the disc's) */
static void tm_cache_path_in(const char* dir, const char* iso, int sound, char* out, size_t n)
{
    snprintf(out, n, "%s%s", dir ? dir : iso, dir ? "/" : "");
    char* slash = strrchr(out, '/');
    const size_t at = slash ? (size_t)(slash - out) + 1 : 0;
    snprintf(out + at, n - at, "cache/title-music-%d.bin", sound);
}
static int tm_cache_key(const char* iso, int sound, uint32_t key[5])
{
    struct stat st;
    const uint64_t disc = bake_disc_key(iso);
    if (stat(iso, &st) != 0 || !disc) return 0;
    key[0] = 0x31534d54u; key[1] = TM_CACHE_V; key[2] = (uint32_t)st.st_size; key[3] = (uint32_t)(disc ^ disc >> 32); key[4] = (uint32_t)sound;
    return 1;
}
/* dir: where its cache/ goes (NULL: beside the disc) */
static int tm_cache_write_in(const char* dir, const char* iso, int sound, const JbSong* song)
{
    uint32_t h[9];
    char path[600], tmp[620];
    if (!tm_cache_key(iso, sound, h)) return 0;
    h[5] = (uint32_t)song->frames; h[6] = (uint32_t)song->rate; h[7] = (uint32_t)song->loop_start; h[8] = (uint32_t)song->loop_end;
    tm_cache_path_in(dir, iso, sound, path, sizeof path);
    { char dir[600]; snprintf(dir, sizeof dir, "%s", path); char* slash = strrchr(dir, '/'); if (slash) { *slash = 0; mkdir(dir, 0755); } }
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) return 0;
    const int ok = fwrite(h, sizeof h, 1, f) == 1 && fwrite(song->pcm, 4, (size_t)song->frames, f) == (size_t)song->frames;
    if (fclose(f) != 0 || !ok) { remove(tmp); return 0; }
    return fs_replace(tmp, path);   /* (Horizon's rename doesn't replace a file: fsutil.h) */
}
