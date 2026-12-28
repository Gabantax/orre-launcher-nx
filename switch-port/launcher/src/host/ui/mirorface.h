/* Miror B.'s face for the Game Corner's slots (COLO_MIROR_ICON, host/gamecornerui.h; Switch only; src/miror-icon.js and
 * miror-render.js on the PC, which draw it in a hidden browser window). Made here once for each game, from the player's
 * disc: his battle model at its idle, the head alone, drawn into a texture and read back, kept as <game>/cache/miror-icon.rgba.
 * It is made beside the pages a few seconds after the launcher shows a game (the disc is read by a thread of its own, the
 * programs compile beside the drawing, trainerfaces.h's way); until then, or if it can't be, the slots have the Snagem sign.
 * One translation unit with launcher.c. */
#include <math.h>
enum { MI_LARGE = 128, MI_SMALL = 32, MI_DRAWN = 512, MI_BYTES = 4 + (MI_LARGE * MI_LARGE + MI_SMALL * MI_SMALL) * 4 };
static const struct { const char *file, *tag; DexHead head; } MI_GAME[2] = {   /* (miror-render.js HEADS) */
    {"pkx_boss555_a1.fsys", "MB1C", {1u << 1 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 12, {{1, 18}, {4, 17.67f}}, -1, 0, 0, -0.105f, 0, {0, 18.6f, 2.1f}}},
    {"pkx_mirrabo_0101.fsys", "MB1X", {1u << 1 | 1u << 4 | 0xffu << 7, {{4, 18.05f}, {8, 18.3f}}, 4, 420, 522, -0.16f, -0.102f, {-0.42f, 19.05f, 1.8f}}},
};

static struct {
    enum { MI_LOOK, MI_WAIT, MI_READ, MI_LOAD, MI_DONE } state;
    char game[16], iso[512], out[340], why[200];
    int xd, done;
    pthread_t th;
    unsigned char* payload; size_t size;
    DexModel* m;
    float view[16], proj[16];
    DexActor actor;
    u64 since;
} mi;

/* the picture drawn (side MI_DRAWN, its colours times its alpha) made smaller: straight alpha, side by side */
static void mi_shrink(const unsigned char* from, unsigned char* to, int side)
{
    const int k = MI_DRAWN / side;
    for (int y = 0; y < side; y++) for (int x = 0; x < side; x++, to += 4) {
        unsigned sum[4] = {0};
        for (int j = 0; j < k; j++) for (int i = 0; i < k; i++)
            for (int c = 0; c < 4; c++) sum[c] += from[((size_t)(y * k + j) * MI_DRAWN + x * k + i) * 4 + c];
        for (int c = 0; c < 3; c++) { const unsigned v = sum[3] ? (sum[c] * 255u + sum[3] / 2) / sum[3] : 0; to[c] = (unsigned char)(v > 255 ? 255 : v); }
        to[3] = (unsigned char)((sum[3] + (unsigned)(k * k) / 2) / (unsigned)(k * k));
    }
}
/* the model's head drawn and written as the game reads it (its programs are done): 1, or 0 */
static int mi_make(void)
{
    int ok = 0;
    unsigned char *px = malloc((size_t)MI_DRAWN * MI_DRAWN * 4), *file = malloc(MI_BYTES);
    SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, MI_DRAWN, MI_DRAWN);
    if (t && px && file && dexmodel_draw_scene(ren, t, MI_DRAWN, MI_DRAWN, mi.view, mi.proj, &mi.actor, 1)) {
        memset(px, 0, (size_t)MI_DRAWN * MI_DRAWN * 4);
        dexmodel_read(MI_DRAWN, MI_DRAWN, px);
        memcpy(file, MI_GAME[mi.xd].tag, 4);
        mi_shrink(px, file + 4, MI_LARGE);
        mi_shrink(px, file + 4 + MI_LARGE * MI_LARGE * 4, MI_SMALL);
        for (int i = 4 + 3; i < MI_BYTES; i += 4) ok |= file[i];
        ok = ok && fs_write_atomic(mi.out, file, MI_BYTES);
    }
    if (t) SDL_DestroyTexture(t);
    free(px); free(file);
    return ok;
}

static void* mi_worker(void* arg)
{
    (void)arg;
    DexDisc* d = dexdisc_open(mi.iso, mi.why, sizeof mi.why);
    if (d) {
        mi.payload = dexdisc_idle_model(d, MI_GAME[mi.xd].file, &mi.size, mi.why, sizeof mi.why);
        dexdisc_close(d);
    }
    __atomic_store_n(&mi.done, 1, __ATOMIC_RELEASE);
    return NULL;
}
/* the reader joined and everything given back (another game, a screen taken down, the launcher's end): it starts again */
static void mi_stop(void)
{
    if (mi.state == MI_READ) pthread_join(mi.th, NULL);
    free(mi.payload); mi.payload = NULL;
    dexmodel_free(mi.m); mi.m = NULL;
    mi.state = MI_LOOK;
}
static void mi_end(int ok)
{
    dexmodel_free(mi.m); mi.m = NULL;
    colo_log("launcher: the Game Corner's Miror B. for %s %s in %llu ms%s%s\n", mi.game, ok ? "made" : "not made",
             (unsigned long long)(armTicksToNs(armGetSystemTick() - mi.since) / 1000000), ok ? "" : ": ", ok ? "" : mi.why);
    mi.state = MI_DONE;   /* (not tried again before the next start) */
}

/* each frame, before the page is drawn: one step at most */
static void mi_frame(void)
{
    if (pf_busy()) return;   /* (Play's fade: the launcher is leaving) */
    if (mi.state != MI_LOOK && strcmp(mi.game, gm->id)) mi_stop();
    switch (mi.state) {
    case MI_LOOK: {
        struct stat st;
        if (!disc[0] || disc_problem || applet_mode) return;
        snprintf(mi.game, sizeof mi.game, "%s", gm->id);
        snprintf(mi.iso, sizeof mi.iso, "%s", disc);
        snprintf(mi.out, sizeof mi.out, "%s", gpath("/cache/miror-icon.rgba"));
        mi.xd = gm->id[0] == 'x';
        mi.since = armGetSystemTick();
        mi.state = stat(mi.out, &st) == 0 && st.st_size == MI_BYTES ? MI_DONE : MI_WAIT;
        return;
    }
    case MI_WAIT:   /* (the start screen's own models first) */
        if (armTicksToNs(armGetSystemTick() - mi.since) < 5000000000ull || asking) return;
        mkdir(gpath("/cache"), 0755);
        mi.since = armGetSystemTick();
        mi.done = 0; mi.why[0] = 0;
        {
            pthread_attr_t a;
            pthread_attr_init(&a);
            pthread_attr_setstacksize(&a, 512 * 1024);
            const int on = pthread_create(&mi.th, &a, mi_worker, NULL) == 0;
            pthread_attr_destroy(&a);
            mi.state = on ? MI_READ : MI_DONE;
        }
        return;
    case MI_READ: {
        if (!__atomic_load_n(&mi.done, __ATOMIC_ACQUIRE)) return;
        pthread_join(mi.th, NULL);
        mi.state = MI_LOAD;
        unsigned char* payload = mi.payload;
        mi.payload = NULL;
        dexmodel_defer_meshes = 1;
        mi.m = payload ? dexmodel_load(ren, payload, mi.size, mi.why, sizeof mi.why) : NULL;   /* (it takes the payload) */
        dexmodel_defer_meshes = 0;
        mi.actor = (DexActor){mi.m, {0}, 0};
        if (!mi.m) mi_end(0);
        else if (!dexmodel_head(mi.m, &MI_GAME[mi.xd].head, mi.actor.place, mi.view, mi.proj)) { snprintf(mi.why, sizeof mi.why, "the model has no such head"); mi_end(0); }
        return;
    }
    case MI_LOAD:
        if (!dexmodel_upload(mi.m, 4) || !dexmodel_ready(mi.m)) return;
        snprintf(mi.why, sizeof mi.why, "it couldn't be drawn or written");
        mi_end(mi_make());
        return;
    default: return;
    }
}
