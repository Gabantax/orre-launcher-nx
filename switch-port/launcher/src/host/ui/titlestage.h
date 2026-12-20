/* The Play page's animated start screen (Switch only), as the title screens from Pokémon X and Y on: the chosen game's
 * actors in 3D, idling on one stage under a slowly swinging camera. Their models come from the player's own disc on a
 * thread of their own (model/titlemodels.c); until they are there, and when they can't be, the Play page is as before.
 * It never takes input: Play is launcher.c's, at once, loading or not. Included by launcher.c and by the PC test
 * (launcher/test/titlestage_test.c). */
#include <pthread.h>
#include <math.h>
#include "dexmodel.h"
#include "titlemodels.h"

enum { TITLE_IDLE, TITLE_READING, TITLE_PAYLOADS, TITLE_SHOWN, TITLE_FAILED };
typedef struct {
    int state, next;            /* next: the actor whose model is made next */
    int done;                   /* the thread's: set when it has finished */
    int remade;                 /* a cache that didn't load was thrown away (once) */
    TitleSet set;
    DexModel* model[TITLE_ACTORS];
    float place[TITLE_ACTORS][16], foot[TITLE_ACTORS][3], reach[TITLE_ACTORS];   /* where it stands, and its shadow */
    double since;               /* when it came up */
} TitleGame;
static TitleGame title_game[2];
static struct { pthread_t thread; int on, quit, game, xd; char iso[512], dir[320], why[160]; } title_job;
static SDL_Texture* title_tex, * title_dot;
static int title_tw, title_th, title_wait;

static void* title_worker(void* arg)
{
    (void)arg;
    TitleGame* t = &title_game[title_job.game];
#ifdef __SWITCH__
    /* a core of its own, below the launcher: threads of one priority on one core aren't time sliced, and the page would
     * stand still until the models are made */
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1u << 1);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
#endif
    const Uint64 from = SDL_GetTicks64();
    const int ok = titlemodels_load(title_job.xd, title_job.iso, title_job.dir, &t->set, &title_job.quit, title_job.why, sizeof title_job.why);
    if (ok) colo_log("launcher: start screen: models %s in %d ms\n", t->set.cached ? "read from the cache" : "made from the disc", (int)(SDL_GetTicks64() - from));
    __atomic_store_n(&t->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

/* Joins the reader: before the NRO ends (the Homebrew loader reuses the process). Waits for the actor in the making. */
static void title_stop(void)
{
    if (!title_job.on) return;
    __atomic_store_n(&title_job.quit, 1, __ATOMIC_RELEASE);
    const Uint64 from = SDL_GetTicks64();
    pthread_join(title_job.thread, NULL);
    colo_log("launcher: start screen: waited %d ms for the reader\n", (int)(SDL_GetTicks64() - from));
    title_job.on = 0;
    TitleGame* t = &title_game[title_job.game];
    if (t->state == TITLE_READING) { titlemodels_free(&t->set); t->state = TITLE_IDLE; }
}

/* the models and textures (the renderer goes, or the screen changes size): they are read again from the cache */
static void title_free(void)
{
    title_stop();
    for (int g = 0; g < 2; g++) {
        TitleGame* t = &title_game[g];
        for (int i = 0; i < TITLE_ACTORS; i++) if (t->model[i]) dexmodel_free(t->model[i]);
        titlemodels_free(&t->set);
        memset(t, 0, sizeof *t);
    }
    if (title_tex) SDL_DestroyTexture(title_tex);
    if (title_dot) SDL_DestroyTexture(title_dot);
    title_tex = title_dot = NULL;
    title_tw = title_th = title_wait = 0;
}

/* ---- where they stand. The unit is Wes's height over 1.7; x right, y up, z towards the camera. */
static const struct { float x, y, z, turn, height; } TITLE_PLACE[2][TITLE_ACTORS] = {
    {{0, 0, -0.45f, 0, 1.75f}, {-1.1f, 0, 0.3f, 0.42f, 1.08f}, {1.1f, 0, 0.3f, -0.42f, 1.08f}},                   /* Wes, Umbreon, Espeon */
    {{0.25f, 0.2f, -2.4f, -0.12f, 2.6f}, {-1.25f, 0, 0.3f, 0.38f, 1.7f}, {1.2f, 0, 0.2f, -0.45f, 0.82f}},         /* Shadow Lugia, Michael, Eevee */
};

/* a model's place: its feet's middle on (x, y, z), `height` tall, turned by `turn` */
static void title_stand(TitleGame* t, int g, int i)
{
    float lo[3], hi[3];
    dexmodel_bounds(t->model[i], lo, hi);
    const float tall = hi[1] - lo[1], s = tall > 0 ? TITLE_PLACE[g][i].height / tall : 0;
    const float c = cosf(TITLE_PLACE[g][i].turn) * s, n = sinf(TITLE_PLACE[g][i].turn) * s;
    const float mx = tall > 0 ? (lo[0] + hi[0]) / 2 : 0, my = tall > 0 ? lo[1] : 0, mz = tall > 0 ? (lo[2] + hi[2]) / 2 : 0;
    float* m = t->place[i];
    memset(m, 0, sizeof t->place[i]);
    m[0] = c; m[2] = -n; m[5] = s; m[8] = n; m[10] = c; m[15] = 1;
    m[12] = TITLE_PLACE[g][i].x - (c * mx + n * mz);
    m[13] = TITLE_PLACE[g][i].y - s * my;
    m[14] = TITLE_PLACE[g][i].z - (-n * mx + c * mz);
    t->foot[i][0] = TITLE_PLACE[g][i].x; t->foot[i][1] = 0; t->foot[i][2] = TITLE_PLACE[g][i].z;
    t->reach[i] = tall > 0 ? fminf((hi[0] - lo[0]) * s * 0.42f, TITLE_PLACE[g][i].height * 0.6f) : 0;
}

/* Called every frame the Play page shows game g (1 XD) with its disc: starts the reader, then makes one model a frame
 * (textures and shaders need the renderer's thread). Waits a few frames first, so the page is up and Play answers. */
static void title_poll(SDL_Renderer* ren, int g, const char* iso, const char* dir, double now)
{
    TitleGame* t = &title_game[g];
    if (title_job.on && __atomic_load_n(&title_game[title_job.game].done, __ATOMIC_ACQUIRE)) {
        pthread_join(title_job.thread, NULL);
        title_job.on = 0;
        TitleGame* r = &title_game[title_job.game];
        r->state = r->set.payload[0] ? TITLE_PAYLOADS : TITLE_FAILED;
        if (r->state == TITLE_FAILED) colo_log("launcher: no animated start screen: %s\n", title_job.why);
    }
    if (title_wait < 20) { title_wait++; return; }
    if (t->state == TITLE_IDLE && !title_job.on) {
        title_job.quit = 0; title_job.game = g; title_job.xd = g;
        snprintf(title_job.iso, sizeof title_job.iso, "%s", iso);
        snprintf(title_job.dir, sizeof title_job.dir, "%s", dir);
        t->done = 0; t->state = TITLE_READING;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 512 * 1024);
        title_job.on = pthread_create(&title_job.thread, &a, title_worker, NULL) == 0;
        pthread_attr_destroy(&a);
        if (!title_job.on) t->state = TITLE_FAILED;
    } else if (t->state == TITLE_PAYLOADS) {
        const int i = t->next++;
        char why[160] = "";
        const Uint64 from = SDL_GetTicks64();
        t->model[i] = dexmodel_load(ren, t->set.payload[i], t->set.size[i], why, sizeof why);
        t->set.payload[i] = NULL;   /* (the model's now, or freed) */
        colo_log("launcher: start screen: actor %d loaded in %d ms\n", i, (int)(SDL_GetTicks64() - from));
        if (!t->model[i] && t->set.cached && !t->remade) {   /* (a cache of another payload version: made again) */
            char file[400];
            snprintf(file, sizeof file, "%s/cache/title-models.bin", dir);
            remove(file);
            for (int k = 0; k < i; k++) { dexmodel_free(t->model[k]); t->model[k] = NULL; }
            titlemodels_free(&t->set);
            t->state = TITLE_IDLE; t->next = 0; t->remade = 1;
            return;
        }
        if (!t->model[i]) {
            colo_log("launcher: no animated start screen: %s\n", why);
            titlemodels_free(&t->set);
            t->state = TITLE_FAILED;
            return;
        }
        title_stand(t, g, i);
        if (t->next == TITLE_ACTORS) { t->state = TITLE_SHOWN; t->since = now; }
    }
}

/* whether game g's stage can be drawn, and how long it has been up */
static int title_up(int g, double now, float* age)
{
    if (title_game[g].state != TITLE_SHOWN) return 0;
    *age = (float)(now - title_game[g].since);
    return 1;
}

/* column-major a * b */
static void title_mul(float* o, const float* a, const float* b)
{
    float r[16];
    for (int c = 0; c < 4; c++) for (int y = 0; y < 4; y++)
        r[c * 4 + y] = a[y] * b[c * 4] + a[4 + y] * b[c * 4 + 1] + a[8 + y] * b[c * 4 + 2] + a[12 + y] * b[c * 4 + 3];
    memcpy(o, r, sizeof r);
}

/* the camera `age` seconds after the stage came up: it closes in from further off, then swings slowly to and fro */
static void title_camera(int g, float age, float* view, float* proj)
{
    const float in = age < 3 ? 1 - powf(1 - age / 3, 3) : 1;
    const float swing = 0.26f * sinf(age * 6.2831853f / 26), pitch = 0.07f + 0.035f * sinf(age * 6.2831853f / 17);
    const float dist = (g ? 8.0f : 6.8f) * (1.35f - 0.35f * in) * (1 - 0.04f * sinf(age * 6.2831853f / 21));
    const float cy = cosf(swing), sy = sinf(swing), cp = cosf(pitch), sp = sinf(pitch);
    const float back[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -dist, 1};
    const float tilt[16] = {1, 0, 0, 0, 0, cp, sp, 0, 0, -sp, cp, 0, 0, 0, 0, 1};
    const float turn[16] = {cy, 0, sy, 0, 0, 1, 0, 0, -sy, 0, cy, 0, 0, 0, 0, 1};
    const float down[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, g ? -1.17f : -1.13f, 0, 1};   /* what it looks at */
    title_mul(view, back, tilt);
    title_mul(view, view, turn);
    title_mul(view, view, down);
    const float f = 1 / tanf(15 * 3.14159265f / 180), nz = 0.5f, fz = 60;   /* 30 degrees, 16:9 */
    memset(proj, 0, 16 * sizeof *proj);
    proj[0] = f * 9 / 16; proj[5] = f; proj[10] = (fz + nz) / (nz - fz); proj[11] = -1; proj[14] = 2 * fz * nz / (nz - fz);
}

/* a point of the stage on the 1280x720 screen */
static SDL_FPoint title_screen(const float* vp, float x, float y, float z)
{
    const float w = vp[3] * x + vp[7] * y + vp[11] * z + vp[15];
    const float sx = (vp[0] * x + vp[4] * y + vp[8] * z + vp[12]) / w, sy = (vp[1] * x + vp[5] * y + vp[9] * z + vp[13]) / w;
    return (SDL_FPoint){(sx + 1) * 640, (1 - sy) * 360};
}

/* motes of light rising through the scene: each one's path is its number's */
static void title_motes(SDL_Renderer* ren, int g, double now)
{
    if (!title_dot) {
        unsigned char p[32 * 32 * 4];
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
            const float d = hypotf(x - 15.5f, y - 15.5f) / 15.5f, a = d < 1 ? (1 - d) * (1 - d) : 0;
            unsigned char* o = p + (y * 32 + x) * 4;
            o[0] = o[1] = o[2] = 255; o[3] = (unsigned char)(a * 255);
        }
        title_dot = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, 32, 32);
        if (!title_dot) return;
        SDL_UpdateTexture(title_dot, NULL, p, 32 * 4);
        SDL_SetTextureBlendMode(title_dot, SDL_BLENDMODE_ADD);
    }
    if (g) SDL_SetTextureColorMod(title_dot, 170, 150, 255); else SDL_SetTextureColorMod(title_dot, 255, 205, 120);
    for (int i = 0; i < 46; i++) {
        const unsigned h = (unsigned)(i + 1) * 2654435761u;
        const float speed = 14 + (h % 29), size = 5 + (h >> 7) % 13;
        const float y = 740 - (float)fmod(now * speed + (h >> 11) % 780, 780);
        const float x = (float)((h >> 3) % 1280) + 22 * sinf((float)now * 0.6f + i);
        const float glow = 0.55f + 0.45f * sinf((float)now * 1.7f + i * 2.1f);
        SDL_SetTextureAlphaMod(title_dot, (Uint8)(150 * glow * fmaxf(0, fminf(1, y / 200))));
        SDL_RenderCopyF(ren, title_dot, NULL, &(SDL_FRect){x - size / 2, y - size / 2, size, size});
    }
}

/* Game g's stage over what is on the screen: shadows, the actors, the motes. px: output pixels per layout pixel.
 * in: 0 to 1 as it fades in. 0 when the actors couldn't be drawn. */
static int title_draw(SDL_Renderer* ren, int g, float px, double now, float in)
{
    TitleGame* t = &title_game[g];
    if (t->state != TITLE_SHOWN) return 0;
    const int tw = (int)(1280 * px), th = (int)(720 * px);
    if (!title_tex || title_tw != tw || title_th != th) {
        if (title_tex) SDL_DestroyTexture(title_tex);
        title_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, tw, th);
        if (!title_tex) return 0;
        SDL_SetTextureBlendMode(title_tex, SDL_BLENDMODE_BLEND);
        title_tw = tw; title_th = th;
    }
    float view[16], proj[16], vp[16];
    title_camera(g, (float)(now - t->since), view, proj);
    DexActor actor[TITLE_ACTORS];
    for (int i = 0; i < TITLE_ACTORS; i++) {
        actor[i].m = t->model[i];
        actor[i].seconds = now - t->since + i * 0.37;   /* (not all breathing in step) */
        memcpy(actor[i].place, t->place[i], sizeof actor[i].place);
    }
    if (!dexmodel_draw_scene(ren, title_tex, tw, th, view, proj, actor, TITLE_ACTORS)) return 0;
    title_mul(vp, proj, view);
    for (int i = 0; i < TITLE_ACTORS; i++) {   /* soft shadows on the ground */
        enum { N = 24 };
        SDL_Vertex v[N + 1];
        int idx[N * 3];
        v[0] = (SDL_Vertex){title_screen(vp, t->foot[i][0], 0, t->foot[i][2]), {0, 0, 0, (Uint8)(150 * in)}, {0, 0}};
        for (int k = 0; k < N; k++) {
            const float a = k * 6.2831853f / N;
            v[k + 1] = (SDL_Vertex){title_screen(vp, t->foot[i][0] + cosf(a) * t->reach[i], 0, t->foot[i][2] + sinf(a) * t->reach[i] * 0.7f), {0, 0, 0, 0}, {0, 0}};
            idx[k * 3] = 0; idx[k * 3 + 1] = k + 1; idx[k * 3 + 2] = (k + 1) % N + 1;
        }
        SDL_RenderGeometry(ren, NULL, v, N + 1, idx, N * 3);
    }
    SDL_SetTextureAlphaMod(title_tex, (Uint8)(255 * in));
    SDL_RenderCopyF(ren, title_tex, NULL, &(SDL_FRect){0, 28 * (1 - in), 1280, 720});   /* (rising as they fade in) */
    title_motes(ren, g, now);
    return 1;
}
