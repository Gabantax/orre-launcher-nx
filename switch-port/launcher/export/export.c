/* The Orre Launcher's converted data made on a PC (orre-export, in the SD Maker as orre-bake): what the console otherwise
 * makes at its first start, by the same code into the same files, to copy onto the SD card. The console takes them as its
 * own: they name the disc by its fingerprint, not by the file's time. Nothing of the game is in this program: it reads
 * the player's discs.
 *
 *   orre-bake disc colosseum|xd <iso> <the game's folder on the card>
 *       cache/: title-models.bin, pokedex.bin, jukebox-lengths.txt, launcher-art.bin (the logo) and, from the Colosseum
 *       disc, title-music-30.bin (14 MB). ALL_POKEMON=1 adds every Pokémon's model, pokemon/<n>.bin (~150 MB a game): a
 *       party on the title is then never made on the console, not even the first time it is seen.
 *   orre-bake shadow <xd iso> <Colosseum's folder>
 *       cache/xd-shadow-animations.bin (Settings: XD's Shadow moves with their own animations)
 *   orre-bake packs <the generations folder> <a game's folder>...
 *       <file>.index beside each big generations file (host/packsd.c), and cache/packs-index.bin in each game's folder
 *
 * What is there already for these files is kept. Ends with 1 when something couldn't be made. */
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "logobake.h"
#include "shadowanim.h"
#include "titlebake.h"
#include "titlesong.h"

int colo_packsd_export(const char* path);   /* host/packsd.c */
int title_jb_load(const char* iso, char* why, size_t why_size);   /* titlejuke.c */
int title_jb_render(int sound, double most, JbSong* out, char* why, size_t why_size);
void title_jb_unload(void);
extern const char* title_jb_cache_dir;

void colo_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); }
/* host/packsd.c's clocks and overlays: the console's */
void port_boost(int on) { (void)on; }

static int bad;
static void result(const char* what, int ok, const char* why)
{
    printf("%s: %s%s\n", what, ok ? "done" : "NOT made: ", ok ? "" : why);
    if (!ok) bad = 1;
}

static int song_there(const char* dir, const char* iso)
{
    uint32_t key[5], head[5];
    char path[600];
    tm_cache_path_in(dir, iso, TM_SONG, path, sizeof path);
    FILE* f = tm_cache_key(iso, TM_SONG, key) ? fopen(path, "rb") : NULL;
    const int ok = f && fread(head, sizeof head, 1, f) == 1 && !memcmp(head, key, sizeof key);
    if (f) fclose(f);
    return ok;
}
static void disc(int xd, const char* iso, const char* dir)
{
    char why[200] = "";
    mapbg_export(xd, iso, dir, getenv("ALL_POKEMON") ? 386 : 0, why, sizeof why);
    result("the title's models and the Pokédex's index", !why[0], why);
    unsigned char* rgba = NULL;
    int w, h, made;
    result("the logo", logo_load(iso, xd ? "GXXE01" : "GC6E01", xd, dir, &rgba, &w, &h, &made, why, sizeof why), why);
    free(rgba);
    title_jb_cache_dir = dir;   /* (nothing is written beside the player's disc) */
    int ok = title_jb_load(iso, why, sizeof why) >= 0;
    result("the Jukebox's lengths", ok, why);
    if (ok && !xd && !song_there(dir, iso)) {   /* (both games play it from the Colosseum disc) */
        JbSong song = {0};
        ok = title_jb_render(TM_SONG, 0, &song, why, sizeof why);
        if (ok) {
            tm_loop_points(&song);
            ok = tm_cache_write_in(dir, iso, TM_SONG, &song);
            snprintf(why, sizeof why, "the file can't be written");
        }
        result("the title's music", ok, why);
        free(song.pcm);
    }
    title_jb_unload();
}

/* A small file is read whole in no time: only those with models have an index made here */
enum { BIG = 16 << 20 };
static void packs(const char* folder, char** games, int n)
{
    DIR* d = opendir(folder);
    for (struct dirent* e; d && (e = readdir(d));) {
        char f[1024], what[300];
        struct stat st;
        const size_t l = strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".bin")) continue;
        if (strncmp(e->d_name, "rules", 5) && strncmp(e->d_name, "own-", 4) && strncmp(e->d_name, "gen4-", 5) && strncmp(e->d_name, "packs", 5) &&
            !(!strncmp(e->d_name, "pokemon", 7) && e->d_name[7] >= '0' && e->d_name[7] <= '9')) continue;   /* (pokemon-walks.bin isn't one) */
        snprintf(f, sizeof f, "%s/%s", folder, e->d_name);
        if (stat(f, &st) || st.st_size < BIG) continue;
        snprintf(what, sizeof what, "the index of %.200s", e->d_name);
        result(what, colo_packsd_export(f), "the file isn't as expected, or the index can't be written");
    }
    if (d) closedir(d);
    char best[600];
    for (int i = 0; i < n && mapbg_packs_pick(folder, best, sizeof best); i++) {
        DexPackSpec* s = NULL;
        int count, reads, kept;
        char why[200] = "the file can't be written";
        const int ok = mapbg_packs_index(best, games[i], NULL, &s, &count, &reads, &kept, why, sizeof why) && kept;
        result("the title's index of the later generations", ok, why);
        free(s);
    }
}

int main(int argc, char** argv)
{
#ifdef _WIN32
    _fmode = _O_BINARY;   /* (the lines of jukebox-lengths.txt end as the console's do) */
#endif
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 0; i < argc; i++) for (char* c = argv[i]; *c; c++) if (*c == '\\') *c = '/';   /* (Windows takes both, the code looks for this one) */
    if (argc == 5 && !strcmp(argv[1], "disc") && (!strcmp(argv[2], "xd") || !strcmp(argv[2], "colosseum"))) disc(!strcmp(argv[2], "xd"), argv[3], argv[4]);
    else if (argc == 4 && !strcmp(argv[1], "shadow")) {
        char out[700], why[200] = "";
        snprintf(out, sizeof out, "%s/cache", argv[3]);
        mkdir(out, 0755);
        snprintf(out, sizeof out, "%s/cache/xd-shadow-animations.bin", argv[3]);
        result("XD's Shadow animations", shadowanim_there(out) || shadowanim_make(argv[2], out, why, sizeof why), why);
    } else if (argc >= 4 && !strcmp(argv[1], "packs")) packs(argv[2], argv + 3, argc - 3);
    else { fprintf(stderr, "use: orre-bake disc colosseum|xd <iso> <game folder> | shadow <xd iso> <Colosseum's folder> | packs <generations folder> <game folder>...\n"); return 2; }
    return bad;
}
