/* The launcher's Jukebox: the game's songs from the player's own disc image, made without the game.
 *
 * This is the PC launcher's Jukebox (src/jukebox-songs.js, jukebox-render.js, musyx-music.js, xd-disc.js, fsys.js and
 * disc.js at the launcher's pinned release) in C, for the Switch's launcher:
 *   - Colosseum's music is MusyX sequenced music: a song (bgm_archive.fsys) is note patterns on MIDI channels played on
 *     the music project's instruments (common.fsys snd_music_proj/_pool/_sdir and sound/snd_music.samp). It is rendered
 *     here as musyx-music.js renders it: macros, envelopes, volume programs, pitch bend, vibrato, the sustain pedal,
 *     volume, pan and expression automation, the game's reverb, then a peak limiter.
 *   - XD's music is streams (stm_*.fsys): two channels of DSP-ADPCM with an "I_SF" header, decoded.
 * Nothing of the disc is kept on the SD card or shipped: each song is made from the disc when it is picked (only the songs'
 * lengths are cached, see "song lengths, kept").
 *
 * Threading and ownership: the whole file is single-threaded state (the open disc D, the track list, the cached banks are
 * statics). launcher.c runs jb_load, jb_render and jb_unload only on its one Jukebox worker thread (jb_worker), one call at a
 * time; the UI and the audio callback never call in here. They get a JbSong whose pcm they own and free. The disc offsets
 * below (sound tables, song table) are those of the retail North American discs (GC6E01, GXXE01); another disc lists no songs. */
#include <ctype.h>
#include "jukebox.h"
#include "disc.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "bytes.h"
#include "bake.h"
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

typedef unsigned char u8;
typedef uint32_t u32;

/* ------------------------------------------------------------------ bytes, read safely */

typedef struct { const u8* p; size_t n; } Buf;
static u32 be32b(Buf b, size_t o) { return be32_at(b.p, b.n, o); }   /* (bytes.h, on a Buf) */
static int be16b(Buf b, size_t o) { return (int)be16_at(b.p, b.n, o); }
static int s16be(Buf b, size_t o) { return (int16_t)be16b(b, o); }
static int u8at(Buf b, size_t o) { return o < b.n ? b.p[o] : 0; }
static int s8at(Buf b, size_t o) { return (int8_t)u8at(b, o); }
static int le16b(Buf b, size_t o) { return (int)le16_at(b.p, b.n, o); }
static int32_t le32s(Buf b, size_t o) { return o + 4 <= b.n ? (int32_t)le32(b.p + o) : 0; }
static Buf sub(Buf b, size_t o, size_t n) { if (o > b.n) o = b.n; if (n > b.n - o) n = b.n - o; return (Buf){ b.p + o, n }; }

/* ------------------------------------------------------------------ the disc (disc.c reads it) */

static Disc D;   /* the open disc: one at a time (jb_load); every table lookup below goes through it */

/* a whole file of the disc, malloc'd */
static u8* disc_whole(const char* name, u32* size)
{
    const DFile* f = disc_file(&D, name);
    if (!f) return NULL;
    u8* out = malloc(f->size ? f->size : 1);
    if (out && !disc_read(&D, out, f->offset, f->size)) { free(out); return NULL; }
    if (size) *size = f->size;
    return out;
}

/* ------------------------------------------------------------------ FSYS archives (disc.c: fsys_open, fsys_data, lzss) */

/* an XD stream archive holds its song as the entry of this file type */
static const FEntry* fsys_type(const Fsys* a, u32 type) { for (int i = 0; i < a->n; i++) if (a->e[i].type == type) return &a->e[i]; return NULL; }

/* common_rel's data section (pokedex.js relData, xd-disc.js relOf), malloc'd */
static u8* rel_data(Buf* out)
{
    Fsys a;
    if (!fsys_open(&D, &a, "common.fsys")) return NULL;
    const FEntry* e = fsys_named(&a, "common_rel");
    u32 n = 0;
    u8* rel = e ? fsys_data(&D, &a, e, &n) : NULL;
    fsys_close(&a);
    if (!rel) return NULL;
    Buf r = { rel, n };
    const u32 at = be32b(r, be32b(r, 0x10) + 4 * 8) & ~1u;
    if (at >= n) { free(rel); return NULL; }
    out->p = rel + at; out->n = n - at;
    return rel;
}

/* ------------------------------------------------------------------ the song list */

/* Each track is a sound id, a display name and its length in seconds (from the length cache below, or measured once). */

#define SHORT_SONG 20.0f
static JbTrack* tracks;
static int ntracks, is_xd;
static u8* rel_mem;  /* common_rel, kept while the disc is open */
static Buf rel;

typedef struct { const char* file; const char* name; } Name;
/* Colosseum's song names (jukebox-names.js: fan names, matched by length and file name) */
static const Name COLO_NAMES[] = {
    {"null_bgm", "Silence"}, {"title", "Title Screen"}, {"gs_logo", "Genius Sonority Logo"}, {"demo_roll", "Game Demo"},
    {"open_roll", "Wes Steals the Snatching Machine"}, {"end_roll_b", "Staff Roll (JP)"}, {"end_roll_c", "Staff Roll (US/EU)"},
    {"end_ev_1", "Ending A"}, {"end_ev_2", "Ending B"}, {"watercity", "Phenac City"}, {"windycity", "Agate Village"},
    {"stand", "Outskirt Stand"}, {"darkunder", "The Under"}, {"wind_atmos_loop", "Wind (SFX)"}, {"tool_music", "Battle Mode Menu"},
    {"mt_battle", "Mt. Battle"}, {"battle7", "Cipher Peon Battle (Colosseum Round 2)"}, {"battle6", "Final Battle"},
    {"battle8", "Normal Battle"}, {"battle5", "Team Snagem Battle (Colosseum Round 1)"}, {"battle2", "Colosseum Round 3 Battle"},
    {"battle9", "4th Colosseum Battle"}, {"battle9plus", "Cipher Admin Battle"}, {"darkside", "Pyrite Town"},
    {"dungeon", "Pyrite Building"}, {"saint", "Relic Forest"}, {"country", "Realgam Tower"}, {"darkside4", "Shadow Pokémon Lab"},
    {"gtsolo", "Mt. Battle Rest Room"}, {"worldmap", "World Map"}, {"worldmap2", "World Map 2"},
    {"ev_shadow", "Cipher Syndicate's Theme"}, {"jyakira", "Nascour's Theme"}, {"hyper_shiccho", "Evice Theme"},
    {"ev_shiccho", "Es Cade Theme"}, {"ev_snatch", "Snagem Hideout"}, {"pokecen", "Pokémon Center"},
    {"mirrorbo", "Miror B.'s Retro Groove"}, {"miraclebo", "Mirakle B.'s Imitation Groove"}, {"shinpi", "Fadeen the Fortuneteller"},
    {"ev_kinpaku", "Relic Forest in Danger"}, {"tretre", "Trainers School"}, {"virtual", "Virtual (unused)"},
    {"me_winwin", "winwin (unused)"}, {"me_ex_tre", "ex tre (unused)"}, {"agb_shinka", "Pokémon is Evolving"},
    {"agb_me_shinka", "Evolution Jingle"}, {"level_up", "Level Up"}, {"agb_me_asa", "Heal Pokémon"}, {"me_welcome", "Rui Joins Wes"},
    {"agb_fanfa1b", "Get Item"}, {"agb_fanfa5", "Congratulations (Evolution Success)"}, {"me_win", "Win Battle"},
    {"me_snatch", "Snatch Shadow Pokémon"}, {"me_relive", "Shadow Pokémon is Purified"}, {"me_fue", "Time Flute"},
    {"siren_atmos", "Shadow Pokémon Lab Alarm"}, {"me_news", "News 1"}, {"me_undertime", "News 2"}, {"me_chukei", "News 3"},
    {"tool_battle1", "Vs. Mode Battle #1"}, {"tool_battle2", "Vs. Mode Battle #2"}, {"tool_battle3", "Vs. Mode Battle #3"},
    {"fanfare00", "Colosseum Round Intro 1"}, {"fanfare01", "Colosseum Round Intro 2"}, {"fanfare02", "Colosseum Round Intro 3"},
    {"fanfare03", "Colosseum Round Intro 4"},
    {"chakumelo00", "PDA Mail Ringtone 1"}, {"chakumelo01", "PDA Mail Ringtone 2"}, {"chakumelo02", "PDA Mail Ringtone 3"},
    {"chakumelo03", "PDA Mail Ringtone 4"}, {"chakumelo04", "PDA Mail Ringtone 5"}, {"chakumelo05", "PDA Mail Ringtone 6"},
    {"chakumelo06", "PDA Mail Ringtone 7"}, {"chakumelo07", "PDA Mail Ringtone 8"}, {"chakumelo08", "PDA Mail Ringtone 9"},
    {"chakumelo09", "PDA Mail Ringtone 10"}, {NULL, NULL}
};
/* XD's (xd-disc.js SONG_NAMES) */
static const Name XD_NAMES[] = {
    {"title", "Demo Opening"}, {"open_roll", "Title Screen"}, {"stand", "Outskirt Stand"}, {"pokelabo", "Pokémon HQ Lab"},
    {"ioport", "Gateon Port"}, {"pokecen", "Pokémon Center"}, {"watercity", "Phenac City"}, {"watercity2", "Phenac City Crisis"},
    {"libra", "S.S. Libra"}, {"worldmap", "World Map"}, {"mt_battle", "Mt. Battle"}, {"mt_battle_uketsuke", "Mt. Battle - Reception Counter"},
    {"mt_battle_kyukei", "Mt. Battle - Break Room"}, {"relivehall", "Purification Chamber"}, {"relive_ceremony", "Purification Ceremony"},
    {"stage_perfect", "Purification Chamber - Perfect"}, {"stage_verygood", "Purification Chamber - Very Good"},
    {"stage_good", "Purification Chamber - Good"}, {"stage_bad", "Purification Chamber - Bad"}, {"esaba", "Poké Spot"},
    {"b_esaba", "Wild Pokémon Battle"}, {"bingo", "Battle Bingo - Board"}, {"b_bingo", "Battle Bingo - Battle"},
    {"mirrorbo", "Miror B.'s Theme"}, {"b_mirrorbo", "Miror B. Battle"}, {"snatch_ajito", "Snagem Hideout"}, {"orecolosseum", "Orre Colosseum"},
    {"b_colosseum1", "Colosseum - 1st Round"}, {"b_colosseum2", "Colosseum - 2nd Round"}, {"b_colosseum3", "Colosseum - Semi-Finals"},
    {"b_colosseum4", "Colosseum - Finals"}, {"nikeldark", "Citadark Isle"}, {"dark_factory", "Cipher Key Lair"}, {"darkside4", "Cipher Lab"},
    {"country", "Realgam Tower"}, {"windycity", "Agate Village"},
    {"saint", "Relic Forest"}, {"shinpi", "Fateen's Fortune Telling"}, {"tretre", "Pre Gym"}, {"kaminko", "Dr. Kaminko's Manor"},
    {"kaminko2", "Dr. Kaminko's Yard"}, {"ev_mechagradon", "Robo Groudon"}, {"ev_6brothers", "The Hexagon Brothers"},
    {"ev_ketsui", "We'll Finish the Purify Chamber Ourselves!"}, {"ev_ketsui2", "Our Pride as Scientists"},
    {"ev_kinkyu", "Prof. Krane's Kidnap"}, {"ev_fuan", "Trouble"}, {"ev_honobono", "Jovi's Theme"}, {"ev_sad", "Jovi Is Sad (unused)"},
    {"ev_last", "Master Greevil Defeated"}, {"ev_last2", "Master Greevil Redeemed"}, {"ev_end", "Ending"},
    {"chr_rugia", "Shadow Lugia's Theme"}, {"chr_helgonza", "Gonzap's Theme"}, {"chr_mecha", "Mr. Verich's Theme"},
    {"chr_mecha2", "Master Greevil's Theme"}, {"chr_chiriru", "Kandee's Theme"}, {"chr_boss01", "Cipher Admin's Theme"},
    {"b_rugia", "Shadow Lugia Battle"}, {"b_lastboss", "Master Greevil Final Battle"}, {"b_virtual", "Battle Sim"},
    {"b_wirie", "Rider Willie Battle"}, {"xdbattle01", "Normal Battle"}, {"xdbattle02", "Cipher Battle"},
    {"xdbattle03", "Cipher Admin Battle"}, {"tool_minnade", "VS Battle Mode (Version 1)"}, {"tool_imasugu", "VS Battle Mode (Version 3)"},
    {"tool_imasugu2", "VS Battle Mode (Version 2)"}, {"tool_music", "VS Mode Menu"}, {"tool_battle", "VS Selection Screen"},
    {"clubtea", "Krabby Klub"}, {"darkside", "Pyrite Town"}, {"ev_ore", "ONBS"},
    {"b_paira", "Colosseum - 1st Round (Pyrite)"}, {"b_raruga", "Colosseum - 2nd Round (Realgam)"},
    {"b_nikeldark", "Rider Willie Battle (Citadark)"}, {"xd_battle8", "Rider Willie Battle (copy)"}, {"xd_battle0", "Battle Sim (copy)"},
    {"musicsoft", "VS Mode Menu (copy)"}, {"me_win", "Win Battle"}, {"me_level_up", "Level Up"}, {"me_snatch", "Snatch Shadow Pokémon"},
    {"me_relive", "Shadow Pokémon is Purified"}, {"me_welcome", "Welcome"}, {"me_agb_fanfa1b", "Get Item"},
    {"me_agb_fanfa5", "Congratulations (Evolution Success)"}, {"me_agb_me_asa", "Heal Pokémon"}, {"me_agb_me_shinka", "Evolution Jingle"},
    {"me_agb_shinka", "Pokémon is Evolving"}, {"me_fue", "Time Flute"}, {"me_news", "ONBS News Broadcast"},
    {"me_snatchmachine", "Snag Machine"}, {"me_fanfare00", "VS Battle Fanfare 1"}, {"me_fanfare01", "VS Battle Fanfare 2"},
    {"me_fanfare02", "VS Battle Fanfare 3"}, {"me_fanfare03", "VS Battle Fanfare 4"}, {NULL, NULL}
};

/* a file's stem shown as a title: its known name, else the words of its name ("battle2" -> "Battle2", "me_win" -> "Me win") */
/* a song's title: the table's name for its file stem when there is one, else the stem with "_" as spaces; "me_" files are jingles */
static void titled(const Name* names, const char* stem, const char* jingle_prefix, char* out, size_t size)
{
    for (const Name* n = names; n->file; n++) if (!strcmp(n->file, stem)) { snprintf(out, size, "%s", n->name); return; }
    char t[96];
    if (jingle_prefix && !strncmp(stem, "me_", 3)) snprintf(t, sizeof t, "%s%s", jingle_prefix, stem + 3);
    else snprintf(t, sizeof t, "%s", stem);
    for (char* c = t; *c; c++) if (*c == '_') *c = ' ';
    if (t[0] >= 'a' && t[0] <= 'z') t[0] -= 32;
    snprintf(out, size, "%s", t);
}

/* appends to the growing track list; 0 when out of memory (the list so far stays valid) */
static int add_track(int sound, const char* name, float seconds, int* cap)
{
    if (ntracks == *cap) {
        JbTrack* more = realloc(tracks, sizeof *tracks * (size_t)(*cap = *cap ? *cap * 2 : 64));
        if (!more) return 0;
        tracks = more;
    }
    JbTrack* t = &tracks[ntracks++];
    memset(t, 0, sizeof *t);
    t->sound = sound; t->seconds = seconds;
    snprintf(t->name, sizeof t->name, "%s", name);
    return 1;
}

/* the track just added: its file's stem in small letters (jukebox-songs.js, xd-disc.js: a track's `file`) */
static void track_file(const char* stem)
{
    char* out = tracks[ntracks - 1].file;
    size_t n = 0;
    for (; stem[n] && n + 1 < sizeof tracks->file; n++) out[n] = (char)tolower((unsigned char)stem[n]);
    out[n] = 0;
}

/* --- Colosseum: the sound table, the song table and bgm_archive.fsys (jukebox-songs.js) */
#define C_SOUNDS_OFF 0x13fe08
#define C_SOUNDS_N 1236
#define C_SOUND_ROW 12
#define SOUND_EFFECT 0x80
#define C_SONG_TABLE 0x111B8C
#define C_SONG_COUNT_AT 0x14A6BC

typedef struct Song Song;
static Song* song_read(Buf d);
static void song_free(Song* s);
static double song_seconds(const Song* s, double* region_start, double* region_end);

/* ------------------------------------------------------------------ song lengths, kept
 * A song's length costs a decode (Colosseum: ~90 songs, megabytes of disc reads) or its archive's head (XD: ~100 archives).
 * They are kept in <disc folder>/cache/jukebox-lengths.txt, valid for that disc (its fingerprint, bake.h: a
 * PC's file from launcher/export is taken), so only the first open of a disc pays. A file without its "end" line (a write that was cut short) counts as missing. */
typedef struct { u32 key; float seconds; } Len;
static Len* lens; static int nlens, caplens, lens_new;
static char lens_path[640];

const char* jb_cache_dir;   /* (launcher/export: the folder whose cache/ it is; NULL: the disc's) */
static void lens_stamp(const char* iso, char* out, size_t n)
{
    const uint64_t disc = bake_disc_key(iso);
    if (disc) snprintf(out, n, "jukebox-lengths 2 %016llx", (unsigned long long)disc);
    else out[0] = 0;
}
static void lens_open(const char* iso)
{
    free(lens); lens = NULL; nlens = caplens = lens_new = 0;
    const char* slash = strrchr(iso, '/');
    if (jb_cache_dir) snprintf(lens_path, sizeof lens_path, "%s/cache/jukebox-lengths.txt", jb_cache_dir);
    else snprintf(lens_path, sizeof lens_path, "%.*s/cache/jukebox-lengths.txt", slash ? (int)(slash - iso) : 1, slash ? iso : ".");
    char stamp[96], line[96];
    lens_stamp(iso, stamp, sizeof stamp);
    FILE* f = stamp[0] ? fopen(lens_path, "r") : NULL;
    if (!f) return;
    int whole = 0;
    if (fgets(line, sizeof line, f) && !strncmp(line, stamp, strlen(stamp)) && line[strlen(stamp)] == '\n') {
        while (fgets(line, sizeof line, f)) {
            unsigned key; float sec;
            if (!strcmp(line, "end\n")) { whole = 1; break; }
            if (sscanf(line, "%u %f", &key, &sec) != 2) break;
            if (nlens == caplens) { caplens = caplens ? caplens * 2 : 128; Len* g = realloc(lens, sizeof *lens * (size_t)caplens); if (!g) break; lens = g; }
            lens[nlens++] = (Len){ key, sec };
        }
    }
    fclose(f);
    if (!whole) nlens = 0;
}
/* keys are sound ids (Colosseum) or stream archive indexes (XD); linear, the list has ~100 entries */
static int lens_get(u32 key, float* seconds)
{
    for (int i = 0; i < nlens; i++) if (lens[i].key == key) { *seconds = lens[i].seconds; return 1; }
    return 0;
}
static void lens_put(u32 key, float seconds)
{
    if (nlens == caplens) { caplens = caplens ? caplens * 2 : 128; Len* g = realloc(lens, sizeof *lens * (size_t)caplens); if (!g) return; lens = g; }
    lens[nlens++] = (Len){ key, seconds };
    lens_new = 1;
}
/* writes the lengths back when this open added any (it needs no more than the cache folder, which the launcher makes) */
static void lens_save(const char* iso)
{
    if (lens_new) {
        char stamp[96], dir[640];
        lens_stamp(iso, stamp, sizeof stamp);
        snprintf(dir, sizeof dir, "%s", lens_path);
        *strrchr(dir, '/') = 0;
        mkdir(dir, 0777);
        FILE* f = stamp[0] ? fopen(lens_path, "w") : NULL;
        if (f) {
            fprintf(f, "%s\n", stamp);
            for (int i = 0; i < nlens; i++) fprintf(f, "%u %.9g\n", lens[i].key, (double)lens[i].seconds);
            fputs("end\n", f);
            fclose(f);
        }
    }
    free(lens); lens = NULL; nlens = caplens = lens_new = 0;
}

static Fsys bgm;   /* bgm_archive.fsys, Colosseum's songs */

static int colo_list(char* why, size_t ws)
{
    const u32 count = be32b(rel, C_SONG_COUNT_AT);
    if (!count || count > 256) { snprintf(why, ws, "the game disc has no song list"); return 0; }
    if (!fsys_open(&D, &bgm, "bgm_archive.fsys")) { snprintf(why, ws, "the game disc has no songs"); return 0; }
    float* lengths = calloc((size_t)bgm.n + 1, sizeof *lengths);
    for (int i = 0; i < bgm.n && lengths; i++) {
        if (lens_get(bgm.e[i].id, &lengths[i])) continue;
        u32 n = 0;
        u8* data = fsys_data(&D, &bgm, &bgm.e[i], &n);
        Song* s = data ? song_read((Buf){ data, n }) : NULL;
        if (s) lengths[i] = (float)song_seconds(s, NULL, NULL);
        song_free(s);
        free(data);
        lens_put(bgm.e[i].id, lengths[i]);
    }
    char* seen = calloc((size_t)bgm.n + 1, 1);
    int cap = 0;
    for (int sound = 1; sound < C_SOUNDS_N && seen; sound++) {
        const size_t row = C_SOUNDS_OFF + (size_t)sound * C_SOUND_ROW;
        if (u8at(rel, row) & SOUND_EFFECT) continue;
        const u32 wave = (u32)u8at(rel, row + 3);
        if (wave >= count) continue;
        const u32 id = be32b(rel, C_SONG_TABLE + wave * 8);
        if (!id) continue;
        int k = -1;
        for (int i = 0; i < bgm.n; i++) if (bgm.e[i].id == id) { k = i; break; }
        if (k < 0 || seen[k] || !bgm.e[k].name[0]) continue;
        seen[k] = 1;
        char stem[64], name[80];
        snprintf(stem, sizeof stem, "%s", bgm.e[k].name);
        char* tail = strstr(stem, "_song");
        if (tail && !tail[5]) *tail = 0;
        titled(COLO_NAMES, stem, NULL, name, sizeof name);
        if (!add_track(sound, name, lengths ? lengths[k] : 0, &cap)) break;
        track_file(stem);
    }
    free(seen);
    free(lengths);
    return 1;
}

/* --- XD: the sound test's songs, each a stream archive (xd-disc.js readSongs) */
#define X_SOUNDS_OFF 0x45ff0
#define X_SOUNDS_COUNT_AT 0xa63cc
#define X_FILES_OFF 0x4a694
#define X_FILES_COUNT_AT 0xa63d0
#define X_MUSIC_OFF 0x4bffc
#define X_MUSIC_COUNT_AT 0xa63d8
#define SOUND_STREAM 0x40

typedef struct { u32 archive, head, data; } Stream;
static int x_stream(int sound, Stream* out)
{
    const u32 nsounds = be32b(rel, X_SOUNDS_COUNT_AT), nfiles = be32b(rel, X_FILES_COUNT_AT);
    if (!nsounds || nsounds > 8192 || !nfiles || nfiles > 8192 || sound < 0 || (u32)sound >= nsounds) return 0;
    const size_t row = X_SOUNDS_OFF + (size_t)sound * 12;
    if (!(u8at(rel, row + 2) & SOUND_STREAM)) return 0;
    const u32 file = (u32)be16b(rel, row + 6);
    if (file >= nfiles) return 0;
    const size_t at = X_FILES_OFF + (size_t)file * 12;
    out->archive = be32b(rel, at); out->head = be32b(rel, at + 4); out->data = be32b(rel, at + 8);
    return out->archive != 0;
}

/* the stm_*.fsys archives by their FSYS id */
typedef struct { u32 id; const DFile* file; } Arch;
static Arch* archs; static int narchs;
static const DFile* x_archive(u32 id) { for (int i = 0; i < narchs; i++) if (archs[i].id == id) return archs[i].file; return NULL; }

/* the number gsfsys.toc gives an archive, which is the one the game opens it by (xd-disc.js tocNumbers): Agate Village's and
 * Realgam Tower's songs have another in their own head. 0: not listed. "GLLA", at +8 how many 16-byte rows, at +0x10 where
 * they start; a row: the number, then where its name (without .fsys) is. */
static u32 toc_number(Buf toc, const char* file)
{
    const size_t len = strlen(file) - 5;
    if (toc.n < 0x14 || memcmp(toc.p, "GLLA", 4)) return 0;
    const u32 count = be32b(toc, 8), rows = be32b(toc, 0x10);
    for (u32 i = 0; i < count && (size_t)rows + (size_t)i * 16 + 8 <= toc.n; i++) {
        const u32 at = be32b(toc, (size_t)rows + (size_t)i * 16 + 4);
        if (at < toc.n && toc.n - at > len && !memcmp(toc.p + at, file, len) && !toc.p[at + len]) return be32b(toc, (size_t)rows + (size_t)i * 16);
    }
    return 0;
}

static int x_list(char* why, size_t ws)
{
    free(archs); archs = calloc((size_t)D.n * 2 + 1, sizeof *archs); narchs = 0;
    const DFile* tf = disc_file(&D, "gsfsys.toc");
    Buf toc = { tf && tf->size < (1u << 20) ? malloc(tf->size + 1) : NULL, 0 };
    if (toc.p && disc_read(&D, (u8*)toc.p, tf->offset, tf->size)) toc.n = tf->size;
    for (int i = 0; i < D.n && archs; i++) {
        const DFile* f = &D.files[i];
        const size_t len = strlen(f->name);
        if (strncmp(f->name, "stm_", 4) || len < 5 || strcmp(f->name + len - 5, ".fsys") || f->size < 0x60) continue;
        u8 h[16];
        if (disc_read(&D, h, f->offset, 16) && !memcmp(h, "FSYS", 4)) {
            archs[narchs++] = (Arch){ be32b((Buf){ h, 16 }, 8), f };
            const u32 number = toc_number(toc, f->name);
            if (number && !x_archive(number)) archs[narchs++] = (Arch){ number, f };
        }
    }
    free((u8*)toc.p);
    const u32 count = be32b(rel, X_MUSIC_COUNT_AT);
    if (!count || count > 1024) { snprintf(why, ws, "the game disc has no song list"); return 0; }
    int cap = 0;
    u32* seen = calloc(count, sizeof *seen); int nseen = 0;
    for (u32 i = 0; i < count && seen; i++) {
        const int sound = be16b(rel, X_MUSIC_OFF + i * 2);
        Stream st;
        if (!x_stream(sound, &st)) continue;
        const DFile* file = x_archive(st.archive);
        if (!file) continue;
        int dup = 0;
        for (int k = 0; k < nseen; k++) if (seen[k] == st.archive) dup = 1;
        if (dup) continue;
        seen[nseen++] = st.archive;
        /* its length: the archive's I_SF header (rate, samples), or 0 when it isn't a song (under 2 seconds, or no header) */
        float seconds;
        if (!lens_get(st.archive, &seconds)) {
            Fsys a;
            if (!fsys_open(&D, &a, file->name)) { fsys_close(&a); continue; }
            const FEntry* he = fsys_type(&a, 0x14);
            u32 hn = 0;
            u8* head = he ? fsys_data(&D, &a, he, &hn) : NULL;
            fsys_close(&a);
            if (!head) continue;
            Buf h = { head, hn };
            const u32 rate = be32b(h, 8), samples = be32b(h, 0x0c);
            const int ok = hn >= 0x80 && !memcmp(head, "I_SF", 4) && rate && samples >= 2 * rate;
            free(head);
            seconds = ok ? (float)samples / (float)rate : 0;
            lens_put(st.archive, seconds);
        }
        if (seconds <= 0) continue;
        /* the file's stem: stm_bgm_ and stm_ off the front, me_me_ as me_, .fsys off the end */
        char stem[64];
        const char* s = file->name;
        if (!strncmp(s, "stm_bgm_", 8)) s += 8; else if (!strncmp(s, "stm_", 4)) s += 4;
        snprintf(stem, sizeof stem, "%s%s", !strncmp(s, "me_me_", 6) ? "me_" : "", !strncmp(s, "me_me_", 6) ? s + 6 : s);
        char* dot = strstr(stem, ".fsys");
        if (dot) *dot = 0;
        char name[80];
        titled(XD_NAMES, stem, "Jingle ", name, sizeof name);
        if (!add_track(sound, name, seconds, &cap)) break;
        track_file(stem);
    }
    free(seen);
    return 1;
}

static void fx_free(void);
/* frees every table and closes the disc; safe to call twice */
void jb_unload(void)
{
    fx_free();
    free(tracks); tracks = NULL; ntracks = 0;
    free(archs); archs = NULL; narchs = 0;
    fsys_close(&bgm);
    free(rel_mem); rel_mem = NULL; rel = (Buf){0};
    disc_close(&D);
}
static void banks_free(void);
static void fx_list(void);

/* Opens the disc and lists its songs, then the effects. The disc stays open until jb_unload, jb_render reads from it.
 * -1 and why when the disc has no sound data (it is not a retail disc) or can't be read. */
int jb_load(const char* iso, char* why, size_t ws)
{
    banks_free();
    jb_unload();
    if (!disc_open(&D, iso, why, ws)) { jb_unload(); return -1; }
    is_xd = !strncmp(D.id, "GXX", 3);
    rel_mem = rel_data(&rel);
    if (!rel_mem) { snprintf(why, ws, "the game disc has no sound data"); jb_unload(); return -1; }
    lens_open(iso);
    const int listed = is_xd ? x_list(why, ws) : colo_list(why, ws);
    lens_save(iso);
    if (!listed) { jb_unload(); return -1; }
    /* the tunes first, then the short ones, each in the disc's order (jukebox-songs.js arrange, both games) */
    if (ntracks) {
        JbTrack* sorted = malloc(sizeof *sorted * (size_t)ntracks);
        int k = 0;
        for (int pass = 0; pass < 2 && sorted; pass++)
            for (int i = 0; i < ntracks; i++) {
                const int sh = tracks[i].seconds < SHORT_SONG;   /* (a song of length 0, Silence, too: arrange) */
                if (sh == pass) { sorted[k] = tracks[i]; sorted[k++].is_short = sh; }
            }
        if (sorted) { free(tracks); tracks = sorted; }
    }
    fx_list();
    return ntracks;
}

const JbTrack* jb_tracks(int* count) { *count = ntracks; return tracks; }

/* ------------------------------------------------------------------ DSP-ADPCM (pokemon-cries.js decodeAdpcm, xd-disc.js decodeChannel) */

/* DSP-ADPCM (the GameCube DSP's codec): 8-byte frames of a header (predictor, scale) and 14 four-bit samples; the 16 coefficients
 * pair up per predictor, yn1/yn2 are the two previous output samples */
static void adpcm(Buf bytes, int count, const int coef[16], int yn1, int yn2, int16_t* out)
{
    int previous = yn1, before = yn2, n = 0;
    for (size_t frame = 0; n < count && frame < bytes.n; frame += 8) {
        const int header = bytes.p[frame], scale = 1 << (header & 0x0f), predictor = (header >> 4) & 7;
        const int c1 = coef[predictor * 2], c2 = coef[predictor * 2 + 1];
        for (int k = 0; k < 14 && n < count; k++) {
            const int byte = frame + 1 + (size_t)(k >> 1) < bytes.n ? bytes.p[frame + 1 + (k >> 1)] : 0;
            int nibble = k & 1 ? byte & 0x0f : byte >> 4;
            if (nibble >= 8) nibble -= 16;
            double v = floor(((double)nibble * scale * 2048 + (double)c1 * previous + (double)c2 * before + 1024) / 2048);
            const int value = v < -32768 ? -32768 : v > 32767 ? 32767 : (int)v;
            before = previous; previous = value;
            out[n++] = (int16_t)value;
        }
    }
    while (n < count) out[n++] = 0;
}

/* ------------------------------------------------------------------ XD: a stream decoded (xd-disc.js decodeStream) */

static int sample_at(u32 address) { const int r = (int)(address % 16) - 2; return (int)(address / 16) * 14 + (r > 0 ? r : 0); }

static int x_render(int sound, JbSong* out, char* why, size_t ws)
{
    Stream st;
    const DFile* file = x_stream(sound, &st) ? x_archive(st.archive) : NULL;
    Fsys a;
    if (!file || !fsys_open(&D, &a, file->name)) { snprintf(why, ws, "that song is not on the disc"); return 0; }
    const FEntry* he = st.head ? fsys_id(&a, st.head) : fsys_type(&a, 0x14);
    const FEntry* de = st.data ? fsys_id(&a, st.data) : fsys_type(&a, 0x15);
    u32 hn = 0, dn = 0;
    u8* head = he ? fsys_data(&D, &a, he, &hn) : NULL;
    u8* data = de ? fsys_data(&D, &a, de, &dn) : NULL;
    fsys_close(&a);
    int ok = 0;
    Buf h = { head, hn };
    if (head && data && hn >= 0x80 && !memcmp(head, "I_SF", 4)) {
        const u32 rate = be32b(h, 8), channels = be32b(h, 0x14), block = be32b(h, 0x18);
        u32 count = be32b(h, 0x0c);
        if (count > rate * 600) count = rate * 600;
        if (rate && channels && channels <= 2 && block && count) {
            const u32 bytes = (count + 13) / 14 * 8;
            int16_t* ch[2] = { malloc(sizeof(int16_t) * count), channels > 1 ? malloc(sizeof(int16_t) * count) : NULL };
            u8* own = malloc(bytes);
            ok = ch[0] && own && (channels == 1 || ch[1]);
            for (u32 c = 0; c < channels && ok; c++) {
                memset(own, 0, bytes);
                for (u32 done = 0, index = c; done < bytes; index += channels) {
                    const size_t from = (size_t)index * block;
                    if (from >= dn) break;
                    u32 take = block;
                    if (take > bytes - done) take = bytes - done;
                    if (take > dn - from) take = (u32)(dn - from);
                    memcpy(own + done, data + from, take);
                    done += take;
                }
                const size_t at = 0x40 + c * 0x40;
                int coef[16];
                for (int i = 0; i < 16; i++) coef[i] = s16be(h, at + (size_t)i * 2);
                adpcm((Buf){ own, bytes }, (int)count, coef, s16be(h, at + 0x24), s16be(h, at + 0x26), ch[c]);
            }
            if (ok) out->pcm = malloc(sizeof(int16_t) * 2 * count);
            if (ok && out->pcm) {
                for (u32 i = 0; i < count; i++) { out->pcm[i * 2] = ch[0][i]; out->pcm[i * 2 + 1] = ch[channels > 1 ? 1 : 0][i]; }
                out->frames = (int)count; out->rate = (int)rate; out->loop_start = out->loop_end = -1;
                if (be32b(h, 0x1c) == 1) {
                    const int start = sample_at(be32b(h, 0x20));
                    int end = sample_at(be32b(h, 0x24)) + 1;
                    if (end > (int)count) end = (int)count;
                    if (end > start) { out->loop_start = start; out->loop_end = end; }
                }
            } else ok = 0;
            free(ch[0]); free(ch[1]); free(own);
        }
    }
    free(head); free(data);
    if (!ok) snprintf(why, ws, "that song isn't on the disc as it should be");
    return ok;
}

/* ------------------------------------------------------------------ Colosseum: MusyX (musyx-music.js) */

/* Colosseum's music is rendered at 32 kHz; ticks are MusyX's 384 per beat, TAIL the seconds of reverb/release added after the end */
#define RATE 32000
#define DEFAULT_GAIN 0.95
#define TICKS_PER_BEAT 384
#define TAIL 4.0
#define END_MARK 0xffffffffu

/* a 7-bit controller value to an envelope time in milliseconds (attack, decay, release in run_macro; 0 = none) */
static const int MIDI_TIME[128] = {
    0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 110, 120, 130, 140, 150, 160, 170, 190, 200, 220, 230, 250,
    270, 290, 310, 330, 350, 380, 410, 440, 470, 500, 540, 580, 620, 660, 710, 760, 820, 880, 940, 1000, 1000, 1100, 1200, 1300,
    1400, 1500, 1600, 1700, 1800, 2000, 2100, 2300, 2400, 2600, 2800, 3000, 3200, 3500, 3700, 4000, 4300, 4600, 4900, 5300, 5700, 6100, 6500, 7000,
    7500, 8100, 8600, 9300, 9900, 10000, 11000, 12000, 13000, 14000, 15000, 16000, 17000, 18000, 19000, 21000, 22000, 24000, 26000, 28000, 30000, 32000, 34000, 37000,
    39000, 42000, 45000, 49000, 50000, 55000, 60000, 65000, 70000, 75000, 80000, 85000, 90000, 95000, 100000, 105000, 110000, 115000, 120000, 125000, 130000, 135000, 140000, 145000,
    150000, 155000, 160000, 165000, 170000, 175000, 180000, 0
};
/* MusyX macro opcodes: the sample/envelope programs an instrument runs (only those musyx-music.js handles are listed) */
enum { OP_END = 0x00, OP_STOP = 0x01, OP_WAIT = 0x04, OP_WAITMS = 0x07, OP_SETADSR = 0x0c, OP_SCALEVOL = 0x0d, OP_ENVELOPE = 0x0f,
       OP_STARTSAMPLE = 0x10, OP_STOPSAMPLE = 0x11, OP_KEYOFF = 0x12, OP_FADEIN = 0x14, OP_ADSRCTRL = 0x16, OP_ADDKEY = 0x18,
       OP_SETKEY = 0x19, OP_VIBRATO = 0x1c };

/* --- the project (loadBank) */
/* the project (.proj) is a list of objects by id; an Obj is one object's bytes inside it (not copied) */
typedef struct { const u8* p; u32 n; } Obj;
typedef struct { int macro, index; } PageRow;
typedef struct { PageRow rows[256]; int nrows; u8 translate[128]; } Pages;
typedef struct { int offset, root, rate, format, count, loop_start, loop_length, has_coef; int coef[16]; } SampleRow;
typedef struct { int16_t* pcm; int count, rate, root, loop_start, loop_end; } Pcm;
typedef struct {
    u8 *proj_mem, *pool_mem, *sdir_mem, *samp; u32 proj_n, pool_n, sdir_n, samp_n;
    Buf proj;
    u32 midi_setup;
    Obj *macros, *curves, *keymaps, *layers;   /* by id: 65536 each */
    SampleRow* samples; u8* has_sample;        /* by id */
    Pcm** pcm;                                  /* decoded, by id */
    Pages normal, drums;
} Bank;
static Bank* banks[2];   /* the two sound groups' banks, loaded when a song first needs them and kept until banks_free */

static void bank_free(Bank* b)
{
    if (!b) return;
    free(b->proj_mem); free(b->pool_mem); free(b->sdir_mem); free(b->samp);
    free(b->macros); free(b->curves); free(b->keymaps); free(b->layers);
    free(b->samples); free(b->has_sample);
    if (b->pcm) for (int i = 0; i < 65536; i++) if (b->pcm[i]) { free(b->pcm[i]->pcm); free(b->pcm[i]); }
    free(b->pcm);
    free(b);
}
static void banks_free(void) { for (int i = 0; i < 2; i++) { bank_free(banks[i]); banks[i] = NULL; } }

static void pool_chain(Buf pool, u32 start, Obj* out)
{
    for (u32 at = start; start && at + 8 <= pool.n;) {
        const u32 next = be32b(pool, at);
        if (next == END_MARK) break;
        const u32 end = next ? at + next : (u32)pool.n;
        out[be16b(pool, at + 4)] = (Obj){ pool.p + at + 8, (end > at + 8 && end <= pool.n ? end : (u32)pool.n) - (at + 8) };
        if (!next) break;
        at += next;
    }
}

static void page_table(Buf proj, u32 offset, Pages* pg)
{
    memset(pg->translate, 0xff, sizeof pg->translate);
    pg->nrows = 0;
    for (u32 at = offset; at + 6 <= proj.n && u8at(proj, at + 4) != 0xff && pg->nrows < 256; at += 6) {
        pg->rows[pg->nrows] = (PageRow){ be16b(proj, at), u8at(proj, at + 4) };
        pg->translate[u8at(proj, at + 4) & 0x7f] = (u8)pg->nrows;
        pg->nrows++;
    }
}

static Bank* bank_load(int group)
{
    if (group < 0 || group > 1) return NULL;
    if (banks[group]) return banks[group];
    const char* base = group ? "snd_music_atmos" : "snd_music";
    const char* samples = group ? "sound/snd_music_atmos.samp" : "sound/snd_music.samp";
    Bank* b = calloc(1, sizeof *b);
    if (!b) return NULL;
    Fsys a;
    if (!fsys_open(&D, &a, "common.fsys")) { fsys_close(&a); free(b); return NULL; }
    char nm[64];
    const FEntry* e;
    snprintf(nm, sizeof nm, "%s_proj", base); e = fsys_named(&a, nm); b->proj_mem = e ? fsys_data(&D, &a, e, &b->proj_n) : NULL;
    snprintf(nm, sizeof nm, "%s_pool", base); e = fsys_named(&a, nm); b->pool_mem = e ? fsys_data(&D, &a, e, &b->pool_n) : NULL;
    snprintf(nm, sizeof nm, "%s_sdir", base); e = fsys_named(&a, nm); b->sdir_mem = e ? fsys_data(&D, &a, e, &b->sdir_n) : NULL;
    fsys_close(&a);
    b->samp = disc_whole(samples, &b->samp_n);
    b->macros = calloc(65536, sizeof(Obj)); b->curves = calloc(65536, sizeof(Obj));
    b->keymaps = calloc(65536, sizeof(Obj)); b->layers = calloc(65536, sizeof(Obj));
    b->samples = calloc(65536, sizeof(SampleRow)); b->has_sample = calloc(65536, 1); b->pcm = calloc(65536, sizeof(Pcm*));
    if (!b->proj_mem || !b->pool_mem || !b->sdir_mem || !b->samp || !b->macros || !b->curves || !b->keymaps || !b->layers
        || !b->samples || !b->has_sample || !b->pcm) { bank_free(b); return NULL; }
    b->proj = (Buf){ b->proj_mem, b->proj_n };
    /* the group: its page tables and MIDI setups */
    int found = 0;
    for (u32 at = 0; at + 0x28 <= b->proj.n;) {
        const u32 next = be32b(b->proj, at);
        if (next == END_MARK) break;
        if (be16b(b->proj, at + 4) == group) {
            page_table(b->proj, be32b(b->proj, at + 28), &b->normal);
            page_table(b->proj, be32b(b->proj, at + 32), &b->drums);
            b->midi_setup = be32b(b->proj, at + 36);
            found = 1;
            break;
        }
        if (!next) break;
        at += next;
    }
    if (!found) { bank_free(b); return NULL; }
    Buf pool = { b->pool_mem, b->pool_n }, sdir = { b->sdir_mem, b->sdir_n };
    pool_chain(pool, be32b(pool, 0), b->macros);
    pool_chain(pool, be32b(pool, 4), b->curves);
    pool_chain(pool, be32b(pool, 8), b->keymaps);
    pool_chain(pool, be32b(pool, 12), b->layers);
    for (u32 at = 0; at + 0x20 <= sdir.n && be16b(sdir, at) != 0xffff; at += 0x20) {
        const int id = be16b(sdir, at);
        const u32 info = be32b(sdir, at + 12), length = be32b(sdir, at + 16), extra = be32b(sdir, at + 28);
        SampleRow* r = &b->samples[id];
        r->offset = (int)be32b(sdir, at + 4); r->root = (int)(info >> 24); r->rate = (int)(info & 0xffffff);
        r->format = (int)(length >> 24); r->count = (int)(length & 0xffffff);
        r->loop_start = (int)be32b(sdir, at + 20); r->loop_length = (int)be32b(sdir, at + 24);
        r->has_coef = extra && extra + 0x28 <= sdir.n;
        for (int i = 0; i < 16 && r->has_coef; i++) r->coef[i] = s16be(sdir, extra + 8 + (u32)i * 2);
        b->has_sample[id] = 1;
    }
    banks[group] = b;
    return b;
}

static const Pcm* sample_pcm(Bank* b, int id)
{
    if (id < 0 || id > 0xffff || !b->has_sample[id]) return NULL;
    if (b->pcm[id]) return b->pcm[id]->pcm ? b->pcm[id] : NULL;
    Pcm* p = calloc(1, sizeof *p);
    if (!p) return NULL;
    b->pcm[id] = p;
    const SampleRow* r = &b->samples[id];
    if (r->count <= 0) return NULL;
    Buf samp = { b->samp, b->samp_n };
    if (r->format == 0 && r->has_coef) {
        p->pcm = malloc(sizeof(int16_t) * (size_t)r->count);
        if (p->pcm) adpcm(sub(samp, (size_t)r->offset, (size_t)((r->count + 13) / 14) * 8), r->count, r->coef, 0, 0, p->pcm);
    } else if (r->format == 2 || r->format == 3) {
        p->pcm = malloc(sizeof(int16_t) * (size_t)r->count);
        for (int i = 0; i < r->count && p->pcm; i++)
            p->pcm[i] = (int16_t)(r->format == 2 ? s16be(samp, (size_t)r->offset + (size_t)i * 2) : s8at(samp, (size_t)r->offset + (size_t)i) << 8);
    }
    if (!p->pcm) return NULL;
    p->count = r->count; p->rate = r->rate; p->root = r->root;
    p->loop_start = r->loop_length > 1 ? r->loop_start : -1;
    p->loop_end = r->loop_length > 1 ? (r->loop_start + r->loop_length < r->count ? r->loop_start + r->loop_length : r->count) : -1;
    return p;
}

/* --- the song (readSong, readPattern, readStream)
 * A song file: a tempo map, then up to 64 tracks, each a list of entries (pattern, transpose, start time, loop flag) that point to
 * event streams in the pattern table (ptab). Seconds come from the tempo map (clock). */
typedef struct { int loop; u32 time; int target, program, velocity, pattern, transpose, velocity_add; } Entry;
typedef struct { int present, midi, nentries; Entry* entries; } Track;
typedef struct { u32 tick; double bpm; } Tempo;
typedef struct { u32 tick; double seconds, bpm; } ClockPt;
struct Song {
    Buf d;
    double initial_bpm;
    Tempo* tempo; int ntempo;
    Track tracks[64];
    u32 ptab, loop_point;
    ClockPt* clock; int nclock;
};

static void song_free(Song* s)
{
    if (!s) return;
    free(s->tempo); free(s->clock);
    for (int t = 0; t < 64; t++) free(s->tracks[t].entries);
    free(s);
}

static double clock_at(const Song* s, double tick)
{
    const ClockPt* p = &s->clock[0];
    for (int i = 0; i < s->nclock; i++) { if (s->clock[i].tick <= tick) p = &s->clock[i]; else break; }
    return p->seconds + (tick - p->tick) * 60.0 / (TICKS_PER_BEAT * p->bpm);
}

static Song* song_read(Buf d)
{
    if (d.n < 24) return NULL;
    Song* s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->d = d;
    const u32 ttab = be32b(d, 0), ptab = be32b(d, 4), tmtab = be32b(d, 8), mtrack = be32b(d, 12), info = be32b(d, 16);
    #define BPM_OF(raw) ((info & 0x40000000u) ? (double)((raw) >> 10) : (double)(raw))
    s->initial_bpm = BPM_OF(info & 0x0fffffffu);
    if (mtrack) {
        int cap = 0;
        for (u32 at = mtrack; at + 8 <= d.n && be32b(d, at) != END_MARK; at += 8) {
            if (s->ntempo == cap) { cap = cap ? cap * 2 : 16; Tempo* m = realloc(s->tempo, sizeof *m * (size_t)cap); if (!m) break; s->tempo = m; }
            s->tempo[s->ntempo++] = (Tempo){ be32b(d, at), BPM_OF(be32b(d, at + 4)) };
        }
    }
    #undef BPM_OF
    for (int t = 0; t < 64; t++) {
        const u32 offset = be32b(d, ttab + (u32)t * 4);
        Track* tr = &s->tracks[t];
        if (!offset) continue;
        tr->present = 1;
        tr->midi = u8at(d, tmtab + (u32)t);
        int cap = 0;
        for (u32 at = offset; at + 12 <= d.n; at += 12) {
            const int pattern = be16b(d, at + 8);
            if (pattern == 0xffff) break;
            if (tr->nentries == cap) { cap = cap ? cap * 2 : 16; Entry* m = realloc(tr->entries, sizeof *m * (size_t)cap); if (!m) break; tr->entries = m; }
            Entry* e = &tr->entries[tr->nentries++];
            memset(e, 0, sizeof *e);
            e->time = be32b(d, at);
            if (pattern == 0xfffe) { e->loop = 1; e->target = be16b(d, at + 10); break; }
            e->program = u8at(d, at + 4); e->velocity = u8at(d, at + 5); e->pattern = pattern;
            e->transpose = s8at(d, at + 10); e->velocity_add = s8at(d, at + 11);
        }
    }
    s->ptab = ptab; s->loop_point = be32b(d, 20);
    /* the tick clock (tickClock) */
    s->clock = malloc(sizeof *s->clock * (size_t)(s->ntempo + 1));
    if (!s->clock || s->initial_bpm <= 0) { song_free(s); return NULL; }
    s->clock[0] = (ClockPt){ 0, 0, s->initial_bpm }; s->nclock = 1;
    for (int i = 0; i < s->ntempo; i++) {
        ClockPt* last = &s->clock[s->nclock - 1];
        if (s->tempo[i].bpm <= 0) continue;
        if (s->tempo[i].tick == last->tick) { last->bpm = s->tempo[i].bpm; continue; }
        if (s->tempo[i].tick < last->tick) continue;
        s->clock[s->nclock++] = (ClockPt){ s->tempo[i].tick, last->seconds + (s->tempo[i].tick - last->tick) * 60.0 / (TICKS_PER_BEAT * last->bpm), s->tempo[i].bpm };
    }
    return s;
}

typedef struct { u32 time; int control, value, flag, key, velocity, length, is_control; } PEvent;

/* a pattern's events, malloc'd; their count in *n */
static PEvent* pattern_events(const Song* s, int index, int* n)
{
    Buf d = s->d;
    const u32 at = be32b(d, s->ptab + (u32)index * 4);
    PEvent* ev = NULL; int cap = 0;
    *n = 0;
    u32 time = 0;
    for (u32 o = at + 12; at && o + 4 <= d.n;) {
        const int delta = be16b(d, o), key = u8at(d, o + 2), velocity = u8at(d, o + 3);
        if (key == 0xff && velocity == 0xff) break;
        if (*n == cap) { cap = cap ? cap * 2 : 64; PEvent* m = realloc(ev, sizeof *m * (size_t)cap); if (!m) break; ev = m; }
        if (key & 0x80) { time += (u32)delta; ev[(*n)++] = (PEvent){ time, velocity & 0x7f, key & 0x7f, velocity, 0, 0, 0, 1 }; o += 4; continue; }
        if ((key | velocity) == 0) { o += 4; continue; }
        time += (u32)delta;
        ev[(*n)++] = (PEvent){ time, 0, 0, 0, key, velocity, be16b(d, o + 4), 0 };
        o += 6;
    }
    return ev;
}

typedef struct { double time; int value; } Point;
typedef struct { Point* p; int n, cap; } Points;
static void points_add(Points* l, double time, int value)
{
    if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 32; Point* m = realloc(l->p, sizeof *m * (size_t)l->cap); if (!m) return; l->p = m; }
    l->p[l->n++] = (Point){ time, value };
}
static int point_cmp(const void* a, const void* b)
{
    const Point *x = a, *y = b;
    return x->time < y->time ? -1 : x->time > y->time;
}
/* a stable sort by time: the points' own order breaks ties (JavaScript's sort is stable) */
static void points_sort(Points* l)
{
    for (int i = 1; i < l->n; i++) {
        Point v = l->p[i]; int j = i - 1;
        while (j >= 0 && point_cmp(&l->p[j], &v) > 0) { l->p[j + 1] = l->p[j]; j--; }
        l->p[j + 1] = v;
    }
}

static void read_stream(const Song* s, u32 offset, int initial, double base_tick, Points* out, int midi_pass)
{
    (void)midi_pass;
    if (!offset) return;
    Buf d = s->d;
    u32 at = offset, time = 0;
    int value = initial;
    while (at + 2 <= d.n) {
        int b1 = u8at(d, at), b2 = u8at(d, at + 1);
        if (b1 == 0x80 && b2 == 0) break;
        u32 delta;
        if (b1 & 0x80) { delta = (u32)(((b1 & 0x7f) << 8) | b2); at += 2; } else { delta = (u32)b1; at += 1; }
        b1 = u8at(d, at); b2 = u8at(d, at + 1);
        int step;
        if (b1 & 0x80) { step = ((b1 & 0x7f) << 8) | b2; step |= (step & 0x4000) << 1; step = (int16_t)step; at += 2; }
        else { step = (int8_t)(b1 | ((b1 & 0x40) << 1)); at += 1; }
        time += delta; value += step;
        points_add(out, clock_at(s, base_tick + time), value);
    }
}

static double song_seconds(const Song* s, double* region_start, double* region_end)
{
    double end = 0;
    int has_loop = 0; u32 loop_end = 0;
    for (int t = 0; t < 64; t++) {
        const Track* tr = &s->tracks[t];
        if (!tr->present || tr->midi == 0xff) continue;
        for (int i = 0; i < tr->nentries; i++) {
            const Entry* e = &tr->entries[i];
            if (e->loop) {
                if (!has_loop || e->time > loop_end) loop_end = e->time;
                has_loop = 1;
                const double c = clock_at(s, e->time);
                if (c > end) end = c;
                break;
            }
            int n;
            PEvent* ev = pattern_events(s, e->pattern, &n);
            for (int k = 0; k < n; k++) if (!ev[k].is_control) {
                const double c = clock_at(s, (double)e->time + ev[k].time + ev[k].length);
                if (c > end) end = c;
            }
            free(ev);
        }
    }
    if (region_start) {
        if (has_loop && loop_end > s->loop_point) { *region_start = clock_at(s, s->loop_point); *region_end = clock_at(s, loop_end); }
        else *region_start = *region_end = -1;
    }
    return end;
}

/* --- instruments (volumeGain, panGains, envelopes, runMacro, voicesFor) */
static const double VOLUME_CURVE[129] = {
    0.0, 3.052e-05, 0.00015259, 0.00039674, 0.00070193, 0.00112918, 0.001648, 0.00222785,
    0.00292978, 0.00372326, 0.00460829, 0.00558489, 0.00665304, 0.00784326, 0.00912503, 0.0104984,
    0.0119633, 0.0135502, 0.0151982, 0.0169988, 0.0188604, 0.0208441, 0.0229194, 0.0251167,
    0.0274056, 0.0298166, 0.0323191, 0.0349437, 0.0376598, 0.0404675, 0.0434278, 0.0464797,
    0.0496231, 0.0528886, 0.0562761, 0.0597858, 0.0633869, 0.0671102, 0.0709555, 0.0749229,
    0.0789819, 0.0831629, 0.087466, 0.0919218, 0.096469, 0.101138, 0.10593, 0.110843,
    0.115879, 0.121036, 0.12634701, 0.13174801, 0.13730299, 0.142979, 0.14877801, 0.15472899,
    0.160772, 0.166997, 0.173315, 0.179785, 0.186407, 0.193121, 0.200018, 0.20700701,
    0.21417899, 0.22147299, 0.228919, 0.236488, 0.24420901, 0.252083, 0.260079, 0.26825801,
    0.276559, 0.28501201, 0.29364899, 0.30240801, 0.31131899, 0.32038301, 0.32960001, 0.33899999,
    0.34852099, 0.358226, 0.36808401, 0.37809399, 0.38828701, 0.398633, 0.40913099, 0.41981301,
    0.43064699, 0.44166401, 0.45286399, 0.46421701, 0.47575301, 0.48744199, 0.499313, 0.51139897,
    0.523606, 0.53602701, 0.54863101, 0.56141901, 0.57438898, 0.587542, 0.60087901, 0.61439902,
    0.62813199, 0.64201802, 0.65614802, 0.67043102, 0.68492699, 0.699637, 0.71452999, 0.72963703,
    0.74492598, 0.76042998, 0.77614701, 0.792077, 0.808191, 0.82454902, 0.84109002, 0.85784501,
    0.87484401, 0.89205599, 0.90945202, 0.927122, 0.94500601, 0.96307302, 0.98141402, 1.0,
    1.0
};
static double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static double volume_gain(double volume)
{
    const double position = clamp(volume, 0, 1) * 127, f = position - floor(position);
    const int i = (int)floor(position);
    return (1 - f) * VOLUME_CURVE[i] + f * VOLUME_CURVE[i + 1];
}
static double pan_at(double x)
{
    static const double PAN_TAB[4] = { 0, 0.7079, 1, 1 };
    int i = (int)floor(x); if (i > 2) i = 2; if (i < 0) i = 0;
    const double f = x - i;
    return (1 - f) * PAN_TAB[i] + f * PAN_TAB[i + 1];
}
static void pan_gains(double pan, double* l, double* r)
{
    const double p = clamp(pan, 0, 127) / 127;
    *l = pan_at(2 * (1 - p)); *r = pan_at(2 * p);
}
#define DECIBEL_STEP (2.302585092994046 / 40)
static double attenuation(double index) { return exp(-index * DECIBEL_STEP); }
static double attenuation_index(double gain) { double v = round(-40 * log10(gain > 1e-6 ? gain : 1e-6)); return v < 0 ? 0 : v > 193 ? 193 : v; }
static double dls_volume(int index) { const double x = index / 128.0; return x * x; }

typedef struct {
    int present, linear;
    double atk, dec, sus, rel;
    int fixed; double target, span, hold, release_at, from, from_index, duration;
} Env;

static Env envelope_of(Obj curve, int dls, int velocity, int key)
{
    Env e = {0};
    if (!curve.p) return e;
    Buf c = { curve.p, curve.n };
    e.present = 1;
    if (!dls) {
        if (c.n < 8) { e.present = 0; return e; }
        e.linear = 1;
        e.atk = le16b(c, 0) / 1000.0; e.dec = le16b(c, 2) / 1000.0;
        const int s = le16b(c, 4) << 3;
        e.sus = (s < 0x7fff ? s : 0x7fff) / (double)0x7fff;
        e.rel = le16b(c, 6) / 1000.0;
        return e;
    }
    if (c.n < 20) { e.present = 0; return e; }
    double atk = le32s(c, 0), dec = le32s(c, 4);
    const int slevel = le16b(c, 8), rel = le16b(c, 10);
    const int32_t ascale = le32s(c, 12), dscale = le32s(c, 16);
    if (ascale != INT32_MIN) atk += trunc((double)velocity * ascale / 128);
    if (dscale != INT32_MIN) dec += trunc((double)key * dscale / 128);
    e.atk = pow(2, atk / 65536 / 1200); e.dec = pow(2, dec / 65536 / 1200);
    e.sus = dls_volume((slevel >> 5) < 128 ? slevel >> 5 : 128);
    e.rel = rel / 1000.0;
    return e;
}

static double envelope_level(const Env* e, double time)
{
    if (time < e->atk) return e->atk > 0 ? time / e->atk : 1;
    const double since = time - e->atk;
    if (e->linear) return since < e->dec ? 1 - (1 - e->sus) * (since / (e->dec ? e->dec : 1)) : e->sus;
    return e->span > 0 && since < e->span ? attenuation(e->target * since / e->span) : e->hold;
}

/* the envelope's gain at t since the note began (the note ending at release_at); < 0 once it has died away */
static double gain_at(Env* e, double t, double release_at)
{
    if (!e->present) return t < release_at ? 1 : (t - release_at < 0.05 ? 1 - (t - release_at) / 0.05 : -1);
    if (!e->fixed) {
        e->fixed = 1;
        e->target = e->linear ? 0 : attenuation_index(e->sus);
        e->span = e->linear ? 0 : e->dec * (e->target / 193);
        e->hold = !e->linear && e->sus > 0 ? attenuation(e->target) : 0;
        e->release_at = NAN;
    }
    if (t < release_at) return envelope_level(e, t);
    if (e->rel <= 0) return -1;
    const double since = t - release_at;
    if (e->release_at != release_at) {
        e->release_at = release_at;
        e->from = envelope_level(e, release_at);
        if (!e->linear) { e->from_index = attenuation_index(e->from); e->duration = e->rel * ((193 - e->from_index) / 193); }
    }
    if (e->linear) { const double v = e->from * (1 - since / e->rel); return v > 0 ? v : -1; }
    return since < e->duration ? attenuation(e->from_index + (193 - e->from_index) * since / e->duration) : -1;
}

typedef struct { double t0, t1, v0, v1; } Ramp;
typedef struct {
    int sample, note, detune;
    Env env;
    double start_at, release_at;
    int has_release;
    double volume0;
    Ramp ramps[48]; int nramps;
    int vibrato; double vib_semis, vib_period, vib_phase, vib_start; int vib_modulated;
} Voice;

static double volume_at(const Voice* v, double t)
{
    double x = v->volume0;
    for (int i = 0; i < v->nramps; i++) {
        const Ramp* r = &v->ramps[i];
        if (t < r->t0) break;
        x = t >= r->t1 ? r->v1 : r->v0 + (r->v1 - r->v0) * (t - r->t0) / (r->t1 - r->t0);
    }
    return x;
}

static double translate(const Bank* b, double v, int curve_id)
{
    const Obj c = curve_id == 0xffff ? (Obj){0} : b->curves[curve_id & 0xffff];
    if (!c.p || c.n < 128) return v;
    const double at = clamp(v * 127, 0, 127);
    const int i = (int)floor(at);
    return (i < 127 ? c.p[i] + (c.p[i + 1] - c.p[i]) * (at - i) : c.p[127]) / 127.0;
}

static void push_ramp(Voice* v, double t0, double t1, double v0, double v1)
{
    if (v->nramps < 48) v->ramps[v->nramps++] = (Ramp){ t0, t1, v0, v1 };
}

static int run_macro(const Bank* b, int id, int key, int velocity, double note_length, double tick_seconds, const int* ctrls, Voice* v)
{
    const Obj steps = b->macros[id & 0xffff];
    if (!steps.p) return 0;
    Buf s = { steps.p, steps.n };
    memset(v, 0, sizeof *v);
    v->sample = -1; v->note = key; v->volume0 = velocity / 127.0;
    double time = 0;
    for (u32 at = 0; at + 8 <= s.n; at += 8) {
        const u32 a = be32b(s, at), bw = be32b(s, at + 4), op = a & 0x7f;
        if (op == OP_END || op == OP_STOP) break;
        if (op == OP_STARTSAMPLE) { v->sample = (int)((a >> 8) & 0xffff); v->start_at = time; }
        else if (op == OP_SETADSR) v->env = envelope_of(b->curves[(a >> 8) & 0xffff], (a >> 24) != 0, velocity, key);
        else if (op == OP_ADSRCTRL) {
            Env e = {0};
            e.present = 1; e.linear = 0;
            e.atk = MIDI_TIME[ctrls[(a >> 8) & 0x7f] & 127] / 1000.0;
            e.dec = MIDI_TIME[ctrls[(a >> 16) & 0x7f] & 127] / 1000.0;
            const int sv = ctrls[(a >> 24) & 0x7f];
            e.sus = dls_volume(sv < 128 ? sv : 128);
            e.rel = MIDI_TIME[ctrls[bw & 0x7f] & 127] / 1000.0;
            v->env = e;
        }
        else if (op == OP_SCALEVOL) {
            const int scale = (int)((a >> 8) & 0xff), add = (int)((a >> 16) & 0xff), from_start = ((bw >> 8) & 0xff) != 0;
            double x = (from_start ? v->volume0 : volume_at(v, time)) * scale / 127 + add / 127.0;
            x = translate(b, x < 1 ? x : 1, (int)((a >> 24) | ((bw & 0xff) << 8)));
            push_ramp(v, time, time, x, x);
        }
        else if (op == OP_ENVELOPE || op == OP_FADEIN) {
            const int scale = (int)((a >> 8) & 0xff), add = (int)((a >> 16) & 0xff);
            const u32 ticks = bw >> 16;
            const double seconds = ((bw >> 8) & 1) ? ticks / 1000.0 : ticks * tick_seconds;
            double x = volume_at(v, time) * scale / 128 + add / 127.0;
            const double target = translate(b, x < 1 ? x : 1, (int)((a >> 24) | ((bw & 0xff) << 8)));
            push_ramp(v, time, time + (seconds > 0.001 ? seconds : 0.001), op == OP_FADEIN ? 0 : volume_at(v, time), target);
        }
        else if (op == OP_KEYOFF || op == OP_STOPSAMPLE) { if (!v->has_release) { v->release_at = time; v->has_release = 1; } }
        else if (op == OP_SETKEY) { v->note = (int)((a >> 8) & 0x7f); v->detune = (int8_t)((a >> 16) & 0xff); }
        else if (op == OP_ADDKEY) {
            const int n = ((a >> 24) == 0 ? v->note : key) + (int8_t)((a >> 8) & 0xff);
            v->note = n < 0 ? 0 : n > 127 ? 127 : n;
            v->detune = (int8_t)((a >> 16) & 0xff);
        }
        else if (op == OP_VIBRATO) {
            const int kr = (int8_t)((a >> 8) & 0xff), cr = (int8_t)((a >> 16) & 0xff);
            const u32 ticks = bw >> 16;
            const double period = ((bw >> 8) & 1) ? ticks / 1000.0 : ticks * tick_seconds;
            if (ticks) {
                int keys = kr, cents = cr; double phase = 0;
                if (kr < 0) { keys = -kr; cents = cr < 0 ? -cr : cr; phase = period / 2; }
                else if (cr < 0) { if (kr == 0) { cents = -cr; phase = period / 2; } else { keys = kr - 1; cents = 100 - cr; } }
                v->vibrato = 1; v->vib_semis = keys + cents / 100.0; v->vib_period = period; v->vib_phase = phase;
                v->vib_modulated = ((a >> 24) & 3) != 0; v->vib_start = time;
            } else v->vibrato = 0;
        }
        else if (op == OP_WAITMS || op == OP_WAIT) {
            const u32 ms = bw >> 16, until_key_off = (a >> 8) & 1;
            if (until_key_off && !v->has_release) {
                const double target = ms == 0xffff ? note_length : (time + ms / 1000.0 < note_length ? time + ms / 1000.0 : note_length);
                if (target > time) time = target;
            } else if (ms && ms != 0xffff) time += ms / 1000.0;
        }
    }
    if (!v->has_release) { v->release_at = time > note_length ? time : note_length; v->has_release = 1; }
    return 1;
}

static int voices_for(const Bank* b, int id, int key, int velocity, double length, double tick_seconds, const int* ctrls, int depth, Voice* out, int room)
{
    if (id == 0xffff || depth > 4 || room <= 0) return 0;
    switch (id & 0xc000) {
    case 0:
        if (!run_macro(b, id, key, velocity, length, tick_seconds, ctrls, out) || out->sample < 0) return 0;
        return 1;
    case 0x4000: {
        const Obj m = b->keymaps[id & 0xffff];
        if (!m.p || (u32)key * 8 + 8 > m.n) return 0;
        Buf map = { m.p, m.n };
        const int sub = be16b(map, (size_t)key * 8), tr = s8at(map, (size_t)key * 8 + 2);
        const int k = key + tr;
        return voices_for(b, sub, k < 0 ? 0 : k > 127 ? 127 : k, velocity, length, tick_seconds, ctrls, depth + 1, out, room);
    }
    case 0x8000: {
        const Obj l = b->layers[id & 0xffff];
        if (!l.p || l.n < 4) return 0;
        Buf layer = { l.p, l.n };
        const u32 count = be32b(layer, 0);
        int made = 0;
        for (u32 i = 0; i < count && 4 + i * 12 + 12 <= layer.n; i++) {
            const size_t at = 4 + i * 12;
            const int sub = be16b(layer, at), low = u8at(layer, at + 2), high = u8at(layer, at + 3), tr = s8at(layer, at + 4), vol = u8at(layer, at + 5);
            if (sub == 0xffff || key < low || key > high) continue;
            const int k = key + tr;
            made += voices_for(b, sub, k < 0 ? 0 : k > 127 ? 127 : k, (int)floor(velocity * vol / 127.0), length, tick_seconds, ctrls, depth + 1, out + made, room - made);
        }
        return made;
    }
    }
    return 0;
}

/* --- reverb (reverbSide) */
typedef struct { float* buf; int size, in_at, out_at; float last; } Delay;
static int delay_init(Delay* d, int length)
{
    d->size = length + 2;
    d->buf = calloc((size_t)d->size, sizeof(float));
    d->in_at = 0; d->out_at = ((d->size - length) % d->size + d->size) % d->size; d->last = 0;
    return d->buf != NULL;
}
static void dl_write(Delay* d, float v) { d->buf[d->in_at] = v; if (++d->in_at >= d->size) d->in_at = 0; }
static float dl_read(Delay* d) { const float v = d->buf[d->out_at]; if (++d->out_at >= d->size) d->out_at = 0; d->last = v; return v; }

/* adds the wet signal of one side's aux sends into out */
/* (its state kept, so a song's sound can be finished piece by piece: from..to of `input` into `out`) */
typedef struct { Delay comb[3], ap0, ap1, ap2; double coef[3], low; float* pre_line; int pre, pre_pos, ok; } Reverb;
static void reverb_init(Reverb* r, double time, double pre_delay, int side)
{
    static const int lens[8] = { 1789, 1999, 2333, 433, 149, 47, 73, 67 };
    memset(r, 0, sizeof *r);
    r->ok = 1;
    for (int i = 0; i < 3; i++) { r->ok &= delay_init(&r->comb[i], lens[i]); r->coef[i] = pow(10, (lens[i] * -3.0) / (32000 * time)); }
    r->ok &= delay_init(&r->ap0, lens[3]); r->ok &= delay_init(&r->ap1, lens[4]); r->ok &= delay_init(&r->ap2, lens[side + 5]);
    r->pre = (int)round(pre_delay * 32000);
    r->pre_line = calloc((size_t)(r->pre > 1 ? r->pre : 1), sizeof(float));
}
static void reverb_free(Reverb* r)
{
    for (int i = 0; i < 3; i++) free(r->comb[i].buf);
    free(r->ap0.buf); free(r->ap1.buf); free(r->ap2.buf); free(r->pre_line);
}
static void reverb_run(Reverb* st, const float* input, float* out, int from, int to)
{
    const double coloration = 0, damping = 1 - (0.05 * 0.8 + 0.05), wet = 0.6;
    if (!st->ok || !st->pre_line) return;
    Reverb r = *st;   /* (its numbers in registers; the lines' samples are behind pointers) */
    for (int k = from; k < to; k++) {
        const float sample = input[k];
        float delayed = sample;
        if (r.pre) { delayed = r.pre_line[r.pre_pos]; r.pre_line[r.pre_pos] = sample; if (++r.pre_pos >= r.pre) r.pre_pos = 0; }
        double sum = 0;
        for (int i = 0; i < 3; i++) { dl_write(&r.comb[i], (float)(r.coef[i] * r.comb[i].last + delayed)); sum += dl_read(&r.comb[i]); }
        double last = r.ap0.last, in_value = coloration * last + sum;
        dl_write(&r.ap0, (float)in_value); double x = last - coloration * in_value; dl_read(&r.ap0);
        last = r.ap1.last; in_value = coloration * last + x;
        dl_write(&r.ap1, (float)in_value); x = last - coloration * in_value; dl_read(&r.ap1);
        x *= 0.3;
        r.low = damping * r.low + x;
        last = r.ap2.last; in_value = coloration * last + r.low;
        dl_write(&r.ap2, (float)in_value); const double all_pass = last - coloration * in_value; dl_read(&r.ap2);
        out[k] += (float)(wet * all_pass);
    }
    *st = r;
}

/* --- the limiter (limit): want and low are scratch buffers as long as the song, queue one of to - from + LOOK ints */
/* a peak limiter with look-ahead (jukebox-render.js limit): the gain falls ahead of a loud peak instead of clipping. Limits
 * from..to (its state kept between the calls); left and right are ready up to `ready`: to + LOOK, or the song's end. */
#define LOOK 160
typedef struct { double sum, gain; int wanted; } Limiter;
static void limiter_run(Limiter* m, float* left, float* right, int from, int to, int ready, float* want, float* low, int* queue)
{
    const double ceiling = 0.97;
    const double release = pow(0.001, 1 / (0.12 * RATE));
    for (int i = m->wanted; i < ready; i++) {
        const double peak = fmax(fabs(left[i]), fabs(right[i]));
        want[i] = peak > ceiling ? (float)(ceiling / peak) : 1;
    }
    m->wanted = ready;
    int head = 0, tail = 0;
    for (int i = ready - 1; i >= from; i--) {
        while (tail > head && want[queue[tail - 1]] >= want[i]) tail--;
        queue[tail++] = i;
        while (queue[head] > i + LOOK) head++;
        if (i < to) low[i] = want[queue[head]];
    }
    for (int i = from; i < to; i++) {
        m->sum += low[i] - (i >= LOOK ? low[i - LOOK] : 1);
        m->gain = fmin(m->sum / LOOK, m->gain / release);
        if (m->gain < 1) { left[i] *= (float)m->gain; right[i] *= (float)m->gain; } else m->gain = 1;
    }
}

/* A song's sound being finished: its notes are added in the order they begin, so all before the next note's beginning is
 * final. finish_to takes left and right through reverb and limiter up to there, into pcm. */
typedef struct {
    float *left, *right, *aux_l, *aux_r;
    int16_t* pcm;
    int frames, wet, done;   /* the song's length; through the reverb; in pcm */
    Reverb rl, rr; Limiter lim;
} Finish;
static int finish_to(Finish* f, int ready)
{
    if (ready > f->frames) ready = f->frames;
    if (ready <= f->wet) return 1;
    reverb_run(&f->rl, f->aux_l, f->left, f->wet, ready);
    reverb_run(&f->rr, f->aux_r, f->right, f->wet, ready);
    f->wet = ready;
    const int to = ready == f->frames ? ready : ready - LOOK;
    if (to <= f->done) return 1;
    int* queue = malloc(sizeof(int) * (size_t)(ready - f->done));
    if (!queue) return 0;
    limiter_run(&f->lim, f->left, f->right, f->done, to, ready, f->aux_l, f->aux_r, queue);   /* (what the reverb has read is free to write in) */
    free(queue);
    for (int i = f->done; i < to; i++) {
        const float l = f->left[i] > 1 ? 1 : f->left[i] < -1 ? -1 : f->left[i], r = f->right[i] > 1 ? 1 : f->right[i] < -1 ? -1 : f->right[i];
        f->pcm[i * 2] = (int16_t)lrintf(l * 32767); f->pcm[i * 2 + 1] = (int16_t)lrintf(r * 32767);
    }
    f->done = to;
    return 1;
}
static void finish_free(Finish* f)
{
    free(f->left); free(f->right); free(f->aux_l); free(f->aux_r);
    reverb_free(&f->rl); reverb_free(&f->rr);
}

/* --- the render */
enum { SET_PROGRAM = 1, SET_VOLUME, SET_PAN, SET_EXPRESSION, SET_REVERB, SET_CTRL };
typedef struct { double time; u32 tick; int order, seq, midi, set, value, ctrl, key, velocity, length; } Ev;
static int ev_cmp(const void* a, const void* b)
{
    const Ev *x = a, *y = b;
    if (x->time != y->time) return x->time < y->time ? -1 : 1;
    if (x->order != y->order) return x->order - y->order;
    return x->seq - y->seq;
}

static double value_at(const Points* l, double time, int initial, int* cursor)
{
    int i = *cursor;
    while (i < l->n && l->p[i].time <= time) i++;
    *cursor = i;
    return i ? l->p[i - 1].value : initial;
}

static const double REVERB_PRESETS[12][2] = { {1.8, 0.02}, {1.8, 0.02}, {2.0, 0.02}, {1.6, 0.06}, {1.6, 0.1}, {3.0, 0.1},
                                              {1.2, 0.04}, {1.8, 0.06}, {2.0, 0.1}, {2.5, 0.04}, {2.0, 0.04}, {1.0, 0.1} };

/* A song to PCM: look up its song-table row in common_rel, load the sound group's instruments (bank), read the song, turn its events
 * into voices (macros, envelopes), mix them with pan and reverb, then limit. `most` > 0 stops after that many seconds (the first part
 * of a long song, so it can start playing while the rest is made). */
#ifndef JB_CANCELLED   /* (titlejuke.c: the start screen's copy stops a render when the launcher goes) */
int jb_cancel;
#define JB_CANCELLED() __atomic_load_n(&jb_cancel, __ATOMIC_ACQUIRE)
#endif
static int colo_render(int sound, double most, void (*give)(void*, JbSong*), void* user, JbSong* out, char* why, size_t ws)
{
    if (sound < 1 || sound >= C_SOUNDS_N) { snprintf(why, ws, "that song is not on the disc"); return 0; }
    const size_t row = C_SOUNDS_OFF + (size_t)sound * C_SOUND_ROW;
    const u32 count = be32b(rel, C_SONG_COUNT_AT), wave = (u32)u8at(rel, row + 3);
    const FEntry* entry = wave < count ? fsys_id(&bgm, be32b(rel, C_SONG_TABLE + wave * 8)) : NULL;
    if (!entry) { snprintf(why, ws, "that song is not on the disc"); return 0; }
    Bank* bank = bank_load(u8at(rel, row + 1));
    if (!bank) { snprintf(why, ws, "that song has no instruments on the disc"); return 0; }
    u32 dn = 0;
    u8* data = fsys_data(&D, &bgm, entry, &dn);
    Song* song = data ? song_read((Buf){ data, dn }) : NULL;
    if (!song) { free(data); snprintf(why, ws, "that song isn't on the disc as it should be"); return 0; }

    /* the song's MIDI setup (midiSetupFor) */
    int setup_program[16], setup_volume[16], setup_pan[16], setup_reverb[16];
    for (int c = 0; c < 16; c++) { setup_program[c] = 0; setup_volume[c] = 100; setup_pan[c] = 64; setup_reverb[c] = 0; }
    const int song_id = be16b(rel, row + 4);
    for (u32 at = bank->midi_setup; at + 0x54 <= bank->proj.n && be16b(bank->proj, at) != 0xffff; at += 0x54) {
        if (be16b(bank->proj, at) != song_id) continue;
        for (int c = 0; c < 16; c++) {
            setup_program[c] = u8at(bank->proj, at + 4 + c * 5); setup_volume[c] = u8at(bank->proj, at + 5 + c * 5);
            setup_pan[c] = u8at(bank->proj, at + 6 + c * 5); setup_reverb[c] = u8at(bank->proj, at + 7 + c * 5);
        }
        break;
    }
    double region_start, region_end;
    const double played = song_seconds(song, &region_start, &region_end);
    double seconds = played + TAIL;
    if (seconds > 600) seconds = 600;
    if (most > 0 && seconds > most) { seconds = most; out->part = 1; }

    /* every event in time order: program changes and controllers, then notes */
    Ev* tl = NULL; int ntl = 0, cap = 0;
    Points pedals[16] = {{0}}, bends[16] = {{0}}, mods[16] = {{0}};
    Points lv_volume[16] = {{0}}, lv_expression[16] = {{0}}, lv_pan[16] = {{0}}, lv_reverb[16] = {{0}};
    #define PUSH(...) do { if (ntl == cap) { cap = cap ? cap * 2 : 1024; Ev* m = realloc(tl, sizeof *m * (size_t)cap); if (!m) goto oom; tl = m; } \
                           tl[ntl] = (Ev){ __VA_ARGS__ }; tl[ntl].seq = ntl; ntl++; } while (0)
    for (int t = 0; t < 64; t++) {
        const Track* tr = &song->tracks[t];
        if (!tr->present || tr->midi == 0xff) continue;
        const int midi = tr->midi;
        for (int i = 0; i < tr->nentries; i++) {
            const Entry* e = &tr->entries[i];
            if (e->loop) break;
            const u32 base = e->time;
            const double bt = clock_at(song, base);
            if (e->program != 0xff) PUSH(.time = bt, .tick = base, .order = 0, .midi = midi, .set = SET_PROGRAM, .value = e->program);
            if (e->velocity != 0xff) PUSH(.time = bt, .tick = base, .order = 0, .midi = midi, .set = SET_VOLUME, .value = e->velocity);
            const u32 pat = be32b(song->d, song->ptab + (u32)e->pattern * 4);
            read_stream(song, be32b(song->d, pat + 4), 0x2000, base, &bends[midi & 15], 0);
            read_stream(song, be32b(song->d, pat + 8), 0, base, &mods[midi & 15], 0);
            int n;
            PEvent* ev = pattern_events(song, e->pattern, &n);
            for (int k = 0; k < n; k++) {
                const u32 tick = base + ev[k].time;
                const double time = clock_at(song, tick);
                if (ev[k].is_control) {
                    const int c = ev[k].control, v = ev[k].value;
                    if (ev[k].flag == 0) PUSH(.time = time, .tick = tick, .midi = midi, .set = SET_PROGRAM, .value = v);
                    else if (c == 7) PUSH(.time = time, .tick = tick, .midi = midi, .set = SET_VOLUME, .value = v);
                    else if (c == 10) PUSH(.time = time, .tick = tick, .midi = midi, .set = SET_PAN, .value = v);
                    else if (c == 11) PUSH(.time = time, .tick = tick, .midi = midi, .set = SET_EXPRESSION, .value = v);
                    else if (c == 91) PUSH(.time = time, .tick = tick, .midi = midi, .set = SET_REVERB, .value = v);
                    else if (c == 20 || c == 22 || c == 23 || c == 24) PUSH(.time = time, .tick = tick, .midi = midi, .set = SET_CTRL, .ctrl = c, .value = v);
                    else if (c == 64) points_add(&pedals[midi & 15], time, v >= 64);
                } else {
                    const int key = ev[k].key + e->transpose, vel = ev[k].velocity + e->velocity_add;
                    PUSH(.time = time, .tick = tick, .order = 1, .midi = midi, .key = key < 0 ? 0 : key > 127 ? 127 : key,
                         .velocity = vel < 0 ? 0 : vel > 127 ? 127 : vel, .length = ev[k].length);
                }
            }
            free(ev);
        }
    }
    #undef PUSH
    qsort(tl, (size_t)ntl, sizeof *tl, ev_cmp);
    for (int c = 0; c < 16; c++) { points_sort(&bends[c]); points_sort(&mods[c]); points_sort(&pedals[c]); }
    for (int i = 0; i < ntl; i++) {
        const Ev* e = &tl[i];
        const int c = e->midi & 15;
        if (e->set == SET_VOLUME) points_add(&lv_volume[c], e->time, e->value);
        else if (e->set == SET_EXPRESSION) points_add(&lv_expression[c], e->time, e->value);
        else if (e->set == SET_PAN) points_add(&lv_pan[c], e->time, e->value);
        else if (e->set == SET_REVERB) points_add(&lv_reverb[c], e->time, e->value);
    }

    const int total = (int)floor(seconds * RATE) + RATE;
    Finish fin = {0};
    fin.frames = (int)floor(seconds * RATE);
    fin.lim = (Limiter){ LOOK, 1, 0 };
    {
        const int preset = u8at(rel, row + 2) % 12;
        reverb_init(&fin.rl, REVERB_PRESETS[preset][0], REVERB_PRESETS[preset][1], 0);
        reverb_init(&fin.rr, REVERB_PRESETS[preset][0], REVERB_PRESETS[preset][1], 1);
    }
    float *left = fin.left = calloc((size_t)total, sizeof(float)), *right = fin.right = calloc((size_t)total, sizeof(float));
    float *aux_l = fin.aux_l = calloc((size_t)total, sizeof(float)), *aux_r = fin.aux_r = calloc((size_t)total, sizeof(float));
    fin.pcm = malloc(sizeof(int16_t) * 2 * (size_t)(fin.frames > 0 ? fin.frames : 1));
    if (!left || !right || !aux_l || !aux_r || !fin.pcm) { finish_free(&fin); free(fin.pcm); goto oom; }
    double give_at = give && seconds >= JB_FIRST_MIN ? JB_FIRST : INFINITY;   /* (the next part handed over once so much is made) */
    int program[16], ctrls[16][128];
    for (int c = 0; c < 16; c++) { program[c] = setup_program[c]; memset(ctrls[c], 0, sizeof ctrls[c]); }
    static Voice made[64];
    for (int i = 0; i < ntl; i++) {
        const Ev* e = &tl[i];
        const int c = e->midi & 15, drums = c == 9;
        if (e->set) {
            if (e->set == SET_CTRL) ctrls[c][e->ctrl & 127] = e->value;
            else if (e->set == SET_PROGRAM) program[c] = e->value;
            continue;
        }
        const double start = e->time;
        if (JB_CANCELLED()) goto stopped;
        if (start >= seconds) continue;
        if (start >= give_at + LOOK / (double)RATE) {   /* (every note before this one is in) */
            if (!finish_to(&fin, (int)floor(start * RATE))) { finish_free(&fin); free(fin.pcm); goto oom; }
            JbSong part = { .frames = fin.done, .rate = RATE, .loop_start = -1, .loop_end = -1, .part = 1 };
            if ((part.pcm = malloc(sizeof(int16_t) * 2 * (size_t)fin.done))) {
                memcpy(part.pcm, fin.pcm, sizeof(int16_t) * 2 * (size_t)fin.done);
                give(user, &part);
            }
            give_at = fin.done / (double)RATE * 2;
        }
        double length = clock_at(song, (double)e->tick + e->length) - clock_at(song, e->tick);
        /* a note ending under the sustain pedal rings on until the pedal comes up */
        const Points* pedal = &pedals[c];
        if (pedal->n) {
            const double end_at = start + length;
            int down = 0, has_release = 0; double release = 0;
            for (int k = 0; k < pedal->n; k++) {
                if (pedal->p[k].time <= end_at) down = pedal->p[k].value;
                else if (down && !pedal->p[k].value) { release = pedal->p[k].time; has_release = 1; break; }
            }
            if (down && has_release) length = release - start;
        }
        const Pages* pg = drums ? &bank->drums : &bank->normal;
        const int prow = pg->translate[program[c] & 0x7f];
        if (prow == 0xff || prow >= pg->nrows) continue;
        const double tick_seconds = (clock_at(song, (double)e->tick + TICKS_PER_BEAT) - clock_at(song, e->tick)) / TICKS_PER_BEAT;
        const int nv = voices_for(bank, pg->rows[prow].macro, e->key, e->velocity, length, tick_seconds, ctrls[c], 0, made, 64);
        for (int vi = 0; vi < nv; vi++) {
            Voice* voice = &made[vi];
            const Pcm* sample = sample_pcm(bank, voice->sample);
            if (!sample) continue;
            int cur_vol = 0, cur_exp = 0, cur_pan = 0, cur_rev = 0, cur_bend = 0, cur_mod = 0, cur_vol2 = 0, cur_exp2 = 0;
            double gl = 0, gr = 0, al = 0, ar = 0, ratio = 0, position = 0;
            const int first = (int)floor((start + voice->start_at) * RATE);
            if (first >= total || first < 0) continue;
            const double base_semis = voice->note + voice->detune / 100.0 - sample->root, start_time = start + voice->start_at;
            const int looping = sample->loop_end > 0;
            const int rings_out = !voice->env.present && !looping;
            const double release_at = rings_out ? INFINITY : voice->release_at - voice->start_at;
            const int loop_start = sample->loop_start, loop_end = sample->loop_end, loop_span = loop_end - loop_start > 1 ? loop_end - loop_start : 1;
            const int16_t* pcm = sample->pcm;
            for (int n = first; n < total; n++) {
                const double t = (double)(n - first) / RATE;
                const double g = gain_at(&voice->env, t, release_at);
                if (g < 0) break;
                if (((n - first) & 31) == 0) {   /* the pitch and volume each millisecond, as the game works them out */
                    const double at = start_time + t;
                    const double velocity = volume_at(voice, voice->start_at + t);
                    const double vol = value_at(&lv_volume[c], at, setup_volume[c], &cur_vol), expr = value_at(&lv_expression[c], at, 127, &cur_exp);
                    const double gain_now = volume_gain(velocity * vol / 127 * expr / 127) * DEFAULT_GAIN;
                    double pl, pr;
                    pan_gains(value_at(&lv_pan[c], at, setup_pan[c], &cur_pan), &pl, &pr);
                    gl = gain_now * pl; gr = gain_now * pr;
                    const double send_volume = velocity * value_at(&lv_volume[c], at, setup_volume[c], &cur_vol2) / 127
                        * value_at(&lv_expression[c], at, 127, &cur_exp2) / 127 * value_at(&lv_reverb[c], at, setup_reverb[c], &cur_rev) / 127 * (128.0 / 127);
                    const double send = volume_gain(send_volume) * DEFAULT_GAIN;
                    al = send * pl; ar = send * pr;
                    const double bend = value_at(&bends[c], at, 0x2000, &cur_bend);
                    double semis = base_semis + (bend - 0x2000) * 2 / 8192;
                    if (voice->vibrato && voice->vib_period > 0) {
                        const double depth = voice->vib_modulated ? (double)((int)value_at(&mods[c], at, 0, &cur_mod) >> 7) / 128 : 1;
                        semis += voice->vib_semis * depth * sin(2 * M_PI * ((t - (voice->vib_start - voice->start_at) + voice->vib_phase) / voice->vib_period));
                    }
                    ratio = ((double)sample->rate / RATE) * pow(2, semis / 12);
                }
                int index = (int)floor(position);
                if (looping && index >= loop_end) { position = loop_start + fmod(position - loop_end, loop_span); index = (int)floor(position); }
                if (!looping && index + 1 >= sample->count) break;
                if (index < 0 || index >= sample->count) break;
                const int next = looping && index + 1 >= loop_end ? loop_start : index + 1;
                if (next < 0 || next >= sample->count) break;
                const double frac = position - index;
                const double value = (pcm[index] * (1 - frac) + pcm[next] * frac) / 32768 * g;
                left[n] += (float)(value * gl); right[n] += (float)(value * gr);
                if (al != 0 || ar != 0) { aux_l[n] += (float)(value * al); aux_r[n] += (float)(value * ar); }
                position += ratio;
            }
        }
    }
    if (JB_CANCELLED()) goto stopped;
    const int frames = fin.frames, finished = finish_to(&fin, frames);
    finish_free(&fin);
    if (finished) {
        out->pcm = fin.pcm;
        out->frames = frames; out->rate = RATE;
        out->loop_start = region_start >= 0 ? (int)lround(region_start * RATE) : -1;
        out->loop_end = region_end > region_start && region_start >= 0 ? (int)lround(region_end * RATE) : -1;
        if (out->loop_end > frames) out->loop_end = frames;
    } else free(fin.pcm);
    free(tl);
    for (int c = 0; c < 16; c++) {
        free(pedals[c].p); free(bends[c].p); free(mods[c].p);
        free(lv_volume[c].p); free(lv_expression[c].p); free(lv_pan[c].p); free(lv_reverb[c].p);
    }
    song_free(song); free(data);
    if (!out->pcm) { snprintf(why, ws, "out of memory"); return 0; }
    return 1;
stopped:
    finish_free(&fin); free(fin.pcm);
    snprintf(why, ws, "stopped");
    goto undo;
oom:
    snprintf(why, ws, "out of memory");
undo:
    free(tl);
    for (int c = 0; c < 16; c++) {
        free(pedals[c].p); free(bends[c].p); free(mods[c].p);
        free(lv_volume[c].p); free(lv_expression[c].p); free(lv_pan[c].p); free(lv_reverb[c].p);
    }
    song_free(song); free(data);
    return 0;
}

/* ------------------------------------------------------------------ the sound effects (jukebox-effects.js)
 * Both games play them from MusyX projects in common.fsys, snd_se (the menus' and field's) and snd_se_battle (the
 * battle's), their samples in sound/snd_se.samp and sound/snd_se_battle.samp (Colosseum also has the Pokemon's
 * movements, snd_se_motion). The sound table's row gives the group and FX id -> the group's FX table (a macro and a key)
 * -> the macro's first StartSample -> the sample directory's DSP-ADPCM sample, played at its rate raised by the key's
 * distance from its root. A row: Colosseum the flags (0x80 an effect), the group (6 general, 5 battle, 8 motion), FX id
 * at +4; XD the group in the first byte's high nibble (2 general, 3 battle), the flags at +2 (0x40 a stream), FX id +4. */
#define FX_RATE 32000          /* played at (resampled): the device stays at one rate */
#define FX_LONGEST (48000 * 30)
typedef struct { int id, macro, key; } FxRow;
typedef struct { int id; const u8* p; u32 n; } FxMacro;
typedef struct { int group; const char* label; const char* samples; u8 *proj, *pool, *sdir; u32 proj_n, pool_n, sdir_n;
                 FxRow* fx; int nfx; FxMacro* mac; int nmac; } FxBank;
static FxBank fxb[3]; static int nfxb;
static const u8* fx_rows; static u32 fx_nrows;

static void fx_free(void)
{
    for (int i = 0; i < nfxb; i++) { free(fxb[i].proj); free(fxb[i].pool); free(fxb[i].sdir); free(fxb[i].fx); free(fxb[i].mac); }
    memset(fxb, 0, sizeof fxb); nfxb = 0; fx_rows = NULL; fx_nrows = 0;
}

static void fx_bank(Fsys* a, int group, const char* base, const char* samples, const char* label)
{
    FxBank* b = &fxb[nfxb];
    memset(b, 0, sizeof *b);
    char nm[64]; const FEntry* e;
    snprintf(nm, sizeof nm, "%s_proj", base); e = fsys_named(a, nm); b->proj = e ? fsys_data(&D, a, e, &b->proj_n) : NULL;
    snprintf(nm, sizeof nm, "%s_pool", base); e = fsys_named(a, nm); b->pool = e ? fsys_data(&D, a, e, &b->pool_n) : NULL;
    snprintf(nm, sizeof nm, "%s_sdir", base); e = fsys_named(a, nm); b->sdir = e ? fsys_data(&D, a, e, &b->sdir_n) : NULL;
    if (!b->proj || !b->pool || !b->sdir || !disc_file(&D, samples)) { free(b->proj); free(b->pool); free(b->sdir); memset(b, 0, sizeof *b); return; }
    b->group = group; b->label = label; b->samples = samples;
    /* the group's FX table (pokemon-cries.js fxTable) */
    Buf proj = { b->proj, b->proj_n };
    for (u32 at = 0; at + 0x20 <= proj.n && be32b(proj, at) != END_MARK;) {
        if (be16b(proj, at + 4) == group && be16b(proj, at + 6) == 1) {
            const u32 start = be32b(proj, at + 0x1c);
            const int count = be16b(proj, start);
            b->fx = calloc((size_t)count + 1, sizeof *b->fx);
            for (int i = 0; i < count && b->fx; i++) {
                const u32 row = start + 4 + (u32)i * 10;
                if (row + 10 > proj.n) break;
                b->fx[b->nfx++] = (FxRow){ be16b(proj, row), be16b(proj, row + 2), u8at(proj, row + 8) };
            }
            break;
        }
        const u32 next = be32b(proj, at);
        if (next <= at) break;   /* (an absolute offset, as fxTable reads it) */
        at = next;
    }
    /* the macros (pokemon-cries.js macros) */
    Buf pool = { b->pool, b->pool_n };
    int cap = 0;
    for (u32 at = be32b(pool, 0); at + 8 <= pool.n && be32b(pool, at) != END_MARK;) {
        const u32 next = be32b(pool, at);
        if (next < 8) break;
        if (b->nmac == cap) { FxMacro* m = realloc(b->mac, sizeof *m * (size_t)(cap = cap ? cap * 2 : 128)); if (!m) break; b->mac = m; }
        const u32 end = at + next <= pool.n ? at + next : (u32)pool.n;
        b->mac[b->nmac++] = (FxMacro){ be16b(pool, at + 4), b->pool + at + 8, end - (at + 8) };
        at += next;
    }
    nfxb++;
}

/* where a sound id's effect is (jukebox-effects.js locate): 1, its bank, sample row and rate */
typedef struct { int offset, root, rate, count; int coef[16]; } FxSample;
static int fx_locate(int sound, FxBank** bank, FxSample* smp, int* rate)
{
    if (sound < 1 || (u32)sound >= fx_nrows) return 0;
    Buf rows = { fx_rows, (size_t)fx_nrows * 12 };
    const size_t at = (size_t)sound * 12;
    int group;
    if (is_xd) { if (u8at(rows, at + 2) & 0x40) return 0; group = u8at(rows, at) >> 4; }
    else { if (!(u8at(rows, at) & SOUND_EFFECT)) return 0; group = u8at(rows, at + 1); }
    FxBank* b = NULL;
    for (int i = 0; i < nfxb; i++) if (fxb[i].group == group) b = &fxb[i];
    if (!b) return 0;
    const int fx_id = be16b(rows, at + 4);
    const FxRow* fx = NULL;
    for (int i = 0; i < b->nfx; i++) if (b->fx[i].id == fx_id) { fx = &b->fx[i]; break; }
    if (!fx) return 0;
    const FxMacro* m = NULL;
    for (int i = 0; i < b->nmac; i++) if (b->mac[i].id == fx->macro) { m = &b->mac[i]; break; }
    if (!m) return 0;
    Buf steps = { m->p, m->n };
    int id = -1;
    for (u32 k = 0; k + 8 <= steps.n; k += 8) {   /* (pokemon-cries.js macroSample) */
        const u32 word = be32b(steps, k), op = word & 0x7f;
        if (op == OP_STARTSAMPLE) { id = (int)((word >> 8) & 0xffff); break; }
        if (op == OP_END || op == OP_STOP) break;
    }
    if (id < 0) return 0;
    Buf sdir = { b->sdir, b->sdir_n };
    for (u32 k = 0; k + 0x20 <= sdir.n && be16b(sdir, k) != 0xffff; k += 0x20) {
        if (be16b(sdir, k) != id) continue;
        const u32 info = be32b(sdir, k + 12), length = be32b(sdir, k + 16), extra = be32b(sdir, k + 28);
        if ((length >> 24) != 0 || !extra || extra + 0x28 > sdir.n) return 0;   /* DSP-ADPCM, with its coefficients */
        smp->offset = (int)be32b(sdir, k + 4); smp->root = (int)(info >> 24); smp->rate = (int)(info & 0xffffff);
        smp->count = (int)(length & 0xffffff);
        for (int i = 0; i < 16; i++) smp->coef[i] = s16be(sdir, extra + 8 + (u32)i * 2);
        if (!smp->count || smp->count > FX_LONGEST || !smp->rate) return 0;
        *bank = b;
        *rate = (int)lround(smp->rate * pow(2, (fx->key - smp->root) / 12.0));
        return *rate > 0;
    }
    return 0;
}

/* the effects as tracks, after the songs: the general ones, then the battle's and the movements', each in sound id
 * order and numbered from 1 in its group (jukebox-effects.js list) */
static void fx_list(void)
{
    if (is_xd) {
        const u32 n = be32b(rel, X_SOUNDS_COUNT_AT);
        if (!n || n > 8192 || X_SOUNDS_OFF + (size_t)n * 12 > rel.n) return;
        fx_rows = rel.p + X_SOUNDS_OFF; fx_nrows = n;
    } else {
        if (C_SOUNDS_OFF + (size_t)C_SOUNDS_N * C_SOUND_ROW > rel.n) return;
        fx_rows = rel.p + C_SOUNDS_OFF; fx_nrows = C_SOUNDS_N;
    }
    Fsys a;
    if (!fsys_open(&D, &a, "common.fsys")) { fsys_close(&a); return; }
    if (is_xd) {
        fx_bank(&a, 2, "snd_se", "sound/snd_se.samp", "General");
        fx_bank(&a, 3, "snd_se_battle", "sound/snd_se_battle.samp", "Battle");
    } else {
        fx_bank(&a, 6, "snd_se", "sound/snd_se.samp", "General");
        fx_bank(&a, 5, "snd_se_battle", "sound/snd_se_battle.samp", "Battle");
        fx_bank(&a, 8, "snd_se_motion", "sound/snd_se_motion.samp", "Motion");
    }
    fsys_close(&a);
    int cap = ntracks;   /* (add_track grows from here: the songs' array was made to fit them) */
    for (int g = 0; g < nfxb; g++) {
        int number = 0;
        for (u32 sound = 1; sound < fx_nrows; sound++) {
            FxBank* b; FxSample smp; int rate;
            if (!fx_locate((int)sound, &b, &smp, &rate) || b != &fxb[g]) continue;
            char name[80];
            snprintf(name, sizeof name, "%s effect %d", b->label, ++number);
            if (!add_track((int)sound, name, (float)smp.count / (float)rate, &cap)) return;
            tracks[ntracks - 1].is_sfx = 1;
        }
    }
}

static int fx_render(int sound, JbSong* out, char* why, size_t ws)
{
    FxBank* b; FxSample smp; int rate;
    if (!fx_locate(sound, &b, &smp, &rate)) { snprintf(why, ws, "that sound effect isn't on the disc"); return 0; }
    const DFile* f = disc_file(&D, b->samples);
    const u32 bytes = (u32)((smp.count + 13) / 14) * 8;
    if (!f || (u32)smp.offset + bytes > f->size) { snprintf(why, ws, "the sound effect's samples are incomplete"); return 0; }
    u8* raw = malloc(bytes);
    int16_t* mono = malloc(sizeof *mono * (size_t)smp.count);
    if (!raw || !mono || !disc_read(&D, raw, f->offset + (u32)smp.offset, bytes)) { free(raw); free(mono); snprintf(why, ws, "the sound effect can't be read"); return 0; }
    adpcm((Buf){ raw, bytes }, smp.count, smp.coef, 0, 0, mono);
    free(raw);
    /* at FX_RATE, both channels (linear) */
    const int frames = (int)((double)smp.count * FX_RATE / rate);
    out->pcm = malloc(sizeof(int16_t) * 2 * (size_t)(frames > 0 ? frames : 1));
    if (!out->pcm) { free(mono); snprintf(why, ws, "out of memory"); return 0; }
    for (int i = 0; i < frames; i++) {
        const double x = (double)i * rate / FX_RATE;
        const int k = (int)x;
        const double t = x - k;
        const int a = mono[k < smp.count ? k : smp.count - 1], c = mono[k + 1 < smp.count ? k + 1 : smp.count - 1];
        out->pcm[i * 2] = out->pcm[i * 2 + 1] = (int16_t)lround(a + (c - a) * t);
    }
    free(mono);
    out->frames = frames; out->rate = FX_RATE; out->loop_start = out->loop_end = -1;
    return 1;
}

/* A sound effect is told apart by its table row (fx_locate), anything else is a song. The caller frees out->pcm. */
static int render(int sound, double most, void (*part)(void*, JbSong*), void* user, JbSong* out, char* why, size_t ws)
{
    memset(out, 0, sizeof *out);
    if (!D.f) { snprintf(why, ws, "no game disc is open"); return 0; }
    {   /* a sound effect's row is never a song's (a song is a non-effect row in Colosseum, a stream in XD) */
        FxBank* b; FxSample smp; int rate;
        if (fx_locate(sound, &b, &smp, &rate)) return fx_render(sound, out, why, ws);
    }
    return is_xd ? x_render(sound, out, why, ws) : colo_render(sound, most, part, user, out, why, ws);   /* (XD's are decoded at once) */
}
int jb_render(int sound, double most, JbSong* out, char* why, size_t ws) { return render(sound, most, NULL, NULL, out, why, ws); }
int jb_render_parts(int sound, void (*part)(void*, JbSong*), void* user, JbSong* out, char* why, size_t ws) { return render(sound, 0, part, user, out, why, ws); }

/* ---- the list's search and order (jukebox-page.js) ---- */
#ifndef jb_load   /* (titlejuke.c's second copy only makes a song) */

void jb_plain(const char* text, char* out, size_t size)
{
    size_t n = 0;
    for (const unsigned char* s = (const unsigned char*)text; *s && n + 2 < size; s++) {
        if (s[0] == 0xcc || (s[0] == 0xcd && s[1] < 0xb0)) { if (s[1]) s++; continue; }   /* (a mark of its own, U+0300 on) */
        if (s[0] == 0xc3 && s[1] >= 0x80) {   /* the Latin-1 letters; those without a plain one stay, made small */
            static const char FOLD[] = "aaaaaa\0ceeeeiiii\0nooooo\0\0uuuuy\0\0";   /* (À-ß; à-ÿ are 0x20 on) */
            const int c = *++s - 0x80, small = c & 31;
            if (FOLD[small]) out[n++] = FOLD[small];
            else if (c == 63) out[n++] = 'y';   /* ÿ */
            else { out[n++] = (char)0xc3; out[n++] = (char)(0x80 + (c == 31 || c == 23 ? c : c | 32)); }
            continue;
        }
        out[n++] = (char)tolower(*s);
    }
    out[n] = 0;
}

/* a letter's place in a list: spaces, then signs, digits, letters (as localeCompare has them) */
static int name_rank(unsigned char c)
{
    static const char SIGNS[] = " _-,;:!?.'\"()[]{}@*/\\&#%`^+<=>|~$";
    if (c >= 0x80) return 512 + c;
    if (isalpha(c)) return 256 + c;
    const char* at = c ? strchr(SIGNS, c) : NULL;
    return at ? 1 + (int)(at - SIGNS) : isdigit(c) ? 128 : 0;
}

int jb_name_cmp(const char* a, const char* b)
{
    char x[256], y[256];
    jb_plain(a, x, sizeof x); jb_plain(b, y, sizeof y);
    const char *p = x, *q = y;
    while (*p && *q) {
        if (isdigit((unsigned char)*p) && isdigit((unsigned char)*q)) {
            while (*p == '0' && isdigit((unsigned char)p[1])) p++;
            while (*q == '0' && isdigit((unsigned char)q[1])) q++;
            const size_t m = strspn(p, "0123456789"), n = strspn(q, "0123456789");
            if (m != n) return m < n ? -1 : 1;   /* (more digits: larger) */
            const int d = strncmp(p, q, m);
            if (d) return d;
            p += m; q += n;
            continue;
        }
        const int d = name_rank((unsigned char)*p) - name_rank((unsigned char)*q);
        if (d) return d;
        p++; q++;
    }
    return (*p != 0) - (*q != 0);
}

/* a battle's music by its name; not a place, a menu or a theme named for one (jukebox-cover.js kind) */
static int battle_name(const char* name)
{
    char s[96];
    jb_plain(name, s, sizeof s);
    const size_t n = strlen(s);
    if (strstr(s, "silence") || strstr(s, "(unused)")) return 0;
    if (!strstr(s, "battle") && !strstr(s, "vs. mode") && !strstr(s, "admin") && !strstr(s, "peon") && !strstr(s, "final fight")) return 0;
    if (!strncmp(s, "mt. battle", 10) && !isalnum((unsigned char)s[10]) && s[10] != '_') return 0;
    return !strstr(s, "battle mode menu") && strcmp(s, "battle bingo") && strcmp(s, "battle bingo - board") && !(n >= 8 && !strcmp(s + n - 8, "'s theme"));
}

void jb_type(const JbTrack* t, char* out, size_t size)
{
    if (t->is_sfx) snprintf(out, size, "%.*s", (int)strcspn(t->name, " "), t->name);   /* (fx_list: "<group> effect <n>") */
    else snprintf(out, size, "%s", t->is_short ? "Jingle" : battle_name(t->name) ? "Battle" : "Tune");
}

typedef struct { int track, place; const char* name; float seconds; char type[16]; } SortRow;
static int by_shown(const void* a, const void* b)
{
    const SortRow *x = a, *y = b;
    const int d = jb_name_cmp(x->name, y->name);
    return d ? d : x->place - y->place;   /* (ties keep the game's order) */
}
static int by_type(const void* a, const void* b)
{
    const SortRow *x = a, *y = b;
    const int d = strcmp(x->type, y->type);
    return d ? d : x->place - y->place;
}
static int by_length(const void* a, const void* b)
{
    const SortRow *x = a, *y = b;
    return x->seconds != y->seconds ? (x->seconds < y->seconds ? -1 : 1) : x->place - y->place;
}

void jb_sort_view(const JbTrack* list, int* order, const char** names, int n, int sort)
{
    if (sort <= JB_SORT_GAME || sort >= JB_SORTS || n < 2) return;
    SortRow* rows = malloc(sizeof *rows * (size_t)n);
    if (!rows) return;   /* (the game's order) */
    for (int i = 0; i < n; i++) {
        rows[i] = (SortRow){order[i], i, names[i], list[order[i]].seconds, ""};
        if (sort == JB_SORT_TYPE) jb_type(&list[order[i]], rows[i].type, sizeof rows[i].type);
    }
    qsort(rows, (size_t)n, sizeof *rows, sort == JB_SORT_TYPE ? by_type : sort == JB_SORT_LENGTH || sort == JB_SORT_LENGTH_DESC ? by_length : by_shown);
    const int back = sort == JB_SORT_NAME_DESC || sort == JB_SORT_LENGTH_DESC;   /* (the same list from its end, as the PC's) */
    for (int i = 0; i < n; i++) { const SortRow* r = &rows[back ? n - 1 - i : i]; order[i] = r->track; names[i] = r->name; }
    free(rows);
}
#endif
