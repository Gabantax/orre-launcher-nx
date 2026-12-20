/* The Orre Launcher's converted data made on a PC (orre-export.sh): what the console otherwise makes at its first start
 * from the player's disc, by the same code (core/bake.c, model/mapbg.c, model/titlemodels.c, ui/titlemusic.h), into the
 * same files, to copy onto the SD card. The console takes them as its own: they name the disc by its fingerprint, not by
 * the file's time. Nothing of the game is in this program: it reads the player's discs.
 *
 *   export <colosseum iso or -> <xd iso or -> <out: the SD card's switch folder, or one to copy onto it>
 *
 * Writes <out>/orre-launcher/colosseum/cache/ and <out>/orre-launcher/pokemon-xd/cache/: title-models.bin, pokedex.bin and, from the
 * Colosseum disc, title-music-30.bin (14 MB). ALL_POKEMON=1 adds every Pokémon's model, pokemon/<n>.bin (~170 MB
 * a game): a party on the title is then never made on the console, not even the first time it is seen. */
#include <SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "mapbg.h"

void colo_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); }
static void cry_mix(short* out, int frames, int rate) { (void)out; (void)frames; (void)rate; }   /* (ui/crymix.h: no sound here) */
#include "titlemusic.h"

static double secs(Uint64 from) { return (double)(SDL_GetPerformanceCounter() - from) / (double)SDL_GetPerformanceFrequency(); }

/* the size of everything under a folder, bytes */
static long long du(const char* dir);
#include <dirent.h>
static long long du(const char* dir)
{
    long long n = 0;
    DIR* d = opendir(dir);
    if (!d) return 0;
    struct dirent* e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1024];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(p, &st)) continue;
        n += S_ISDIR(st.st_mode) ? du(p) : (long long)st.st_size;
    }
    closedir(d);
    return n;
}

int main(int argc, char** argv)
{
    if (argc != 4) { fprintf(stderr, "use: export <colosseum iso or -> <xd iso or -> <the SD card's switch folder>\n"); return 2; }
    if (SDL_Init(0) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    char out[700];
    mkdir(argv[3], 0755);
    snprintf(out, sizeof out, "%s/orre-launcher", argv[3]);
    mkdir(out, 0755);
    int bad = 0;
    for (int g = 0; g < 2; g++) {
        const char* iso = argv[1 + g];
        if (!strcmp(iso, "-")) continue;
        char dir[900], cache[960], why[200] = "";
        snprintf(dir, sizeof dir, "%s/%s", out, g ? "pokemon-xd" : "colosseum");
        mkdir(dir, 0755);
        const Uint64 t = SDL_GetPerformanceCounter();
        const int files = mapbg_export(g, iso, dir, getenv("ALL_POKEMON") ? 386 : 0, why, sizeof why);
        printf("%s: %d files in %.1f s%s%s\n", g ? "XD" : "Colosseum", files, secs(t), why[0] ? "; " : "", why);
        if (why[0] || files < 2) bad = 1;
        if (!g) {   /* the start screens' song (both games play it from the Colosseum disc) */
            const Uint64 m = SDL_GetPerformanceCounter();
            JbSong song = {0};
            if (title_jb_load(iso, why, sizeof why) < 0 || !title_jb_render(TM_SONG, 0, &song, why, sizeof why)) { printf("title music: %s\n", why); bad = 1; }
            else {
                tm_loop_points(&song);
                const int ok = tm_cache_write_in(dir, iso, TM_SONG, &song);
                printf("title music: song %d, %.1f s of sound, made in %.1f s%s\n", TM_SONG, (double)song.frames / song.rate, secs(m), ok ? "" : ", NOT written");
                bad |= !ok;
            }
            free(song.pcm);
            title_jb_unload();
        }
        snprintf(cache, sizeof cache, "%s/cache", dir);
        printf("%s: %.1f MB\n", cache, du(cache) / 1e6);
    }
    SDL_Quit();
    printf(bad ? "DONE WITH ERRORS\n" : "DONE\n");
    return bad;
}
