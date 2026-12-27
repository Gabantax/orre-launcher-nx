/* Play's hero paint kept (Switch launcher). why: env_save repainted the Customize colours into cache/hero-paint.bin at
 * every Play, from the disc: "hero colors: 9 textures repainted in 2463 ms" (console log 2026-12-22), on a black screen,
 * the same bytes each time the colours stay the same. Now the file is kept with a key beside it (<file>.key) over everything
 * hero_paint_make reads: the game, the disc (path, size, time), the colours of every hero, which heroes this game has,
 * whether a hero is repainted exactly, and this build (its tables and code). Same key, file still there at its size: no
 * repaint. Any change: made again as before. COLO_PLAY_FADE=0 (launcher-env.txt) repaints every time, as before.
 * Thread-safe as hero_paint_make is: it may run on playfade.h's worker. */
#pragma once
#include <inttypes.h>
#include <sys/stat.h>

static uint64_t hpk_mix(uint64_t h, const void* p, size_t n)
{
    const uint8_t* b = p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}
static uint64_t hpk_key(void)
{
    static const char build[] = __DATE__ " " __TIME__;
    uint64_t h = hpk_mix(0xcbf29ce484222325ull, build, sizeof build);
    h = hpk_mix(h, gm->id, strlen(gm->id) + 1);
    h = hpk_mix(h, disc, strlen(disc) + 1);
    const int problem = disc_problem != NULL;
    h = hpk_mix(h, &problem, sizeof problem);
    struct stat st;
    if (disc[0] && stat(disc, &st) == 0) {
        const int64_t s[2] = {(int64_t)st.st_size, (int64_t)st.st_mtime};
        h = hpk_mix(h, s, sizeof s);
    }
    for (int k = 0; k < COLO_HERO_COLOR_HERO_COUNT; k++) {
        const int v[3] = {hero_color_available(k), (int)colo_hero_colors[k].nregions, hero_appearance(k)};
        h = hpk_mix(h, v, sizeof v);
        for (int r = 0; r < COLO_HERO_COLOR_MAX_REGIONS; r++) {
            const HeroColorChoice* c = &hero_color_choice[k][r];
            h = hpk_mix(h, c->rgb, 3);
            h = hpk_mix(h, &c->set, 1);
        }
    }
    return h;
}
/* hero_paint_make's answer (textures repainted, 0: no file), from the kept file when nothing it reads changed */
static int hero_paint_keep(const char* path)
{
    const u64 t0 = armGetSystemTick();
    char kp[360];
    snprintf(kp, sizeof kp, "%s.key", path);
    const uint64_t key = hpk_key();
    unsigned long long had = 0; long long size = -1; int count = 0;
    FILE* f = fopen(kp, "r");
    if (f) { if (fscanf(f, "%llx %lld %d", &had, &size, &count) != 3) count = 0; fclose(f); }
    struct stat st;
    if (count > 0 && had == key && stat(path, &st) == 0 && (long long)st.st_size == size) {
        colo_log("launcher: hero colors: %d textures kept from the last Play (%s, %llu ms)\n", count, path, (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000));
        return count;
    }
    remove(kp);
    const int n = hero_paint_make(path);
    if (n > 0 && stat(path, &st) == 0 && (f = fopen(kp, "w"))) {
        fprintf(f, "%016" PRIx64 " %lld %d\n", key, (long long)st.st_size, n);
        fclose(f);
    }
    return n;
}
