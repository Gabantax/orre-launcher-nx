/* The Story editor's trainer portraits (Switch only; src/trainer-portraits.js on the PC): a trainer's battle model held at
 * its idle, framed on the head and shoulders (dexmodel_portrait), drawn once into a small texture and kept for every card
 * with that model. Made from the player's disc as the Pokédex's models are (dexdisc_trainer_model, dexmodel.c). One
 * translation unit with launcher.c, included before storypage.h (it uses dx_load and dx_disc).
 * A model is made when a card first shows it: a thread of its own reads it from the disc (its own DexDisc, as heroload.h's;
 * the console took ~40 ms a model there plus the first one's scan of every pkx_ file, all of it on the drawing path before),
 * one at a time; the frame only loads the result into GL. Until then, and for a trainer with no model on the disc, the
 * picture's place is a plain round. */
#define TF_MAX 128        /* a model number's most (Colosseum 76, XD 68) */
#define TF_SIZE 160       /* the texture's side in pixels */
static SDL_Texture* tf_tex[TF_MAX];
static signed char tf_state[TF_MAX];   /* 0 not tried, 1 made, -1 it couldn't be, 2 loaded, its programs still compiling, 3 being read */
static DexModel* tf_model[TF_MAX];     /* (state 2: the model, drawn once dexmodel_ready) */
static u64 tf_since[TF_MAX];
static char tf_game[16];

/* the reader: one model at a time, the disc kept open from job to job (the worker's while on) */
static struct {
    pthread_t th;
    int on, done, model;
    char iso[512], disc_iso[512];
    DexDisc* disc;
    unsigned char* payload; size_t size;
    char why[200];
    u64 ms;   /* the read's own time, in ms */
} tf_job;

static void* tf_worker(void* arg)
{
    (void)arg;
    const u64 t0 = armGetSystemTick();
    tf_job.payload = NULL; tf_job.size = 0; tf_job.why[0] = 0;
    if (!tf_job.disc || strcmp(tf_job.disc_iso, tf_job.iso)) {
        if (tf_job.disc) dexdisc_close(tf_job.disc);
        tf_job.disc = dexdisc_open(tf_job.iso, tf_job.why, sizeof tf_job.why);
        snprintf(tf_job.disc_iso, sizeof tf_job.disc_iso, "%s", tf_job.iso);
    }
    if (tf_job.disc) tf_job.payload = dexdisc_trainer_model(tf_job.disc, tf_job.model, &tf_job.size, tf_job.why, sizeof tf_job.why);
    tf_job.ms = armTicksToNs(armGetSystemTick() - t0) / 1000000;
    __atomic_store_n(&tf_job.done, 1, __ATOMIC_RELEASE);
    return NULL;
}
static int tf_start(int model)
{
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);
    tf_job.model = model; tf_job.done = 0;
    snprintf(tf_job.iso, sizeof tf_job.iso, "%s", disc);
    tf_job.on = pthread_create(&tf_job.th, &a, tf_worker, NULL) == 0;
    pthread_attr_destroy(&a);
    return tf_job.on;
}
/* waits for the reader and drops what it read (and its disc: another game's next) */
static void tf_stop(void)
{
    if (tf_job.on) { pthread_join(tf_job.th, NULL); tf_job.on = 0; }
    free(tf_job.payload); tf_job.payload = NULL;
    if (tf_job.disc) dexdisc_close(tf_job.disc);
    tf_job.disc = NULL; tf_job.disc_iso[0] = 0;
}

static void tf_free(void)
{
    tf_stop();
    for (int i = 0; i < TF_MAX; i++) { if (tf_tex[i]) SDL_DestroyTexture(tf_tex[i]); dexmodel_free(tf_model[i]); }
    memset(tf_tex, 0, sizeof tf_tex);
    memset(tf_model, 0, sizeof tf_model);
    memset(tf_state, 0, sizeof tf_state);
    tf_game[0] = 0;
}

/* the portrait drawn from its loaded model (which is freed), tf_state 1 or -1 */
static void tf_make(int model, DexModel* m, u64 t0)
{
    const u64 d0 = armGetSystemTick();
    char why[200] = "";
    tf_state[model] = -1;
    SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, TF_SIZE, TF_SIZE);
    if (t) {
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        /* yaw -0.3, pitch 0.06 and a margin of 1.08 (trainer-portraits.js PORTRAIT), at the Pokédex's 1.3 home distance */
        if (dexmodel_draw(ren, m, t, TF_SIZE, TF_SIZE, -0.3f, 0.06f, 1.08f / 1.3f, 0)) { tf_tex[model] = t; tf_state[model] = 1; }
        else { SDL_DestroyTexture(t); snprintf(why, sizeof why, TRF("the model couldn't be drawn")); }
    }
    dexmodel_free(m);
    colo_log("launcher: the Story editor: trainer model %d %s in %llu ms (drawn in %llu ms)%s%s\n", model, tf_state[model] > 0 ? "made" : "not made",
             (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000), (unsigned long long)(armTicksToNs(armGetSystemTick() - d0) / 1000000),
             tf_state[model] > 0 ? "" : ": ", tf_state[model] > 0 ? "" : why);
}

/* the reader's model taken, when it's done: loaded into GL here (the drawing path's only part of it) */
static void tf_take(void)
{
    if (!tf_job.on || !__atomic_load_n(&tf_job.done, __ATOMIC_ACQUIRE)) return;
    pthread_join(tf_job.th, NULL);
    tf_job.on = 0;
    const int model = tf_job.model;
    unsigned char* payload = tf_job.payload;
    tf_job.payload = NULL;
    if (tf_state[model] != 3) { free(payload); return; }
    tf_state[model] = -1;
    char why[200];
    snprintf(why, sizeof why, "%s", tf_job.why);
    const u64 t0 = tf_since[model], l0 = armGetSystemTick();
    /* why: its mesh buffers took 33-43 ms of one frame on the console (2026-12-22 log, trainer models 34 and 14): made in
     * the next frames instead, 4 ms a frame (tf_face, as mapbg's cast) */
    dexmodel_defer_meshes = 1;
    DexModel* m = payload ? dexmodel_load(ren, payload, tf_job.size, why, sizeof why) : NULL;   /* (it takes the payload) */
    dexmodel_defer_meshes = 0;
    DexLoadStats ls;
    dexmodel_load_stats(&ls);
    colo_log("launcher: the Story editor: trainer model %d read in %llu ms (its thread), loaded in %llu ms (textures %.1f, programs %.1f, meshes %.1f)\n",
             model, (unsigned long long)tf_job.ms, (unsigned long long)(armTicksToNs(armGetSystemTick() - l0) / 1000000), ls.tex_ms, ls.prog_ms, ls.mesh_ms);
    if (m) {
        dexmodel_portrait(m);
        if (!dexmodel_ready(m)) { tf_state[model] = 2; tf_model[model] = m; return; }
        tf_make(model, m, t0);
        return;
    }
    colo_log("launcher: the Story editor: trainer model %d not made in %llu ms: %s\n", model,
             (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000), why);
}

/* The portrait of a trainer's model number (0: none), or NULL while it's not made / when it can't be. */
static SDL_Texture* tf_face(int model)
{
    if (model <= 0 || model >= TF_MAX) return NULL;
    if (strcmp(tf_game, gm->id)) { tf_free(); snprintf(tf_game, sizeof tf_game, "%s", gm->id); }
    tf_take();
    if (tf_state[model] == 2) {   /* (lgfx build: its programs compile beside the drawing; drawn once they are done) */
        dexmodel_upload(tf_model[model], 4);   /* (its mesh buffers: tf_take) */
        if (!dexmodel_ready(tf_model[model])) return NULL;
        tf_make(model, tf_model[model], tf_since[model]);
        tf_model[model] = NULL;
        return tf_tex[model];
    }
    if (tf_state[model]) return tf_tex[model];
    if (tf_job.on || !dx_disc || !disc[0]) return NULL;   /* one at a time; the disc readable (dx_load) */
    tf_since[model] = armGetSystemTick();
    tf_state[model] = tf_start(model) ? 3 : -1;
    return NULL;
}

/* A trainer's portrait in a square of side s at (x, y): the picture, else a round in the list's own colour. */
static void tf_draw(int model, float x, float y, float s)
{
    fill_round(x, y, s, s, s / 2, C->group_line, 255);
    SDL_Texture* t = tf_face(model);
    if (t) SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){x, y, s, s});
}
