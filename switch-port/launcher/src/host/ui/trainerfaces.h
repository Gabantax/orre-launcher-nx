/* The Story editor's trainer portraits (Switch only; src/trainer-portraits.js on the PC): a trainer's battle model held at
 * its idle, framed on the head and shoulders (dexmodel_portrait), drawn once into a small texture and kept for every card
 * with that model. Made from the player's disc as the Pokédex's models are (dexdisc_trainer_model, dexmodel.c). One
 * translation unit with launcher.c, included before storypage.h (it uses dx_load and dx_disc).
 * A model is made when a card first shows it, one a frame (each takes a disc read); until then, and for a trainer with no
 * model on the disc, the picture's place is a plain round. */
#define TF_MAX 128        /* a model number's most (Colosseum 76, XD 68) */
#define TF_SIZE 160       /* the texture's side in pixels */
static SDL_Texture* tf_tex[TF_MAX];
static signed char tf_state[TF_MAX];   /* 0 not tried, 1 made, -1 it couldn't be */
static char tf_game[16];
static Uint32 tf_last = (Uint32)-1;

static void tf_free(void)
{
    for (int i = 0; i < TF_MAX; i++) if (tf_tex[i]) SDL_DestroyTexture(tf_tex[i]);
    memset(tf_tex, 0, sizeof tf_tex);
    memset(tf_state, 0, sizeof tf_state);
    tf_game[0] = 0;
}

/* The portrait of a trainer's model number (0: none), or NULL while it's not made / when it can't be. */
static SDL_Texture* tf_face(int model)
{
    if (model <= 0 || model >= TF_MAX) return NULL;
    if (strcmp(tf_game, gm->id)) { tf_free(); snprintf(tf_game, sizeof tf_game, "%s", gm->id); }
    if (tf_state[model]) return tf_tex[model];
    const Uint32 now = SDL_GetTicks();
    if (now == tf_last || !dx_disc) return NULL;   /* one a frame; the disc open (dx_load) */
    tf_last = now;
    tf_state[model] = -1;
    char why[200] = "";
    size_t size = 0;
    const u64 t0 = armGetSystemTick();
    unsigned char* payload = dexdisc_trainer_model(dx_disc, model, &size, why, sizeof why);
    DexModel* m = payload ? dexmodel_load(ren, payload, size, why, sizeof why) : NULL;
    if (m) {
        dexmodel_portrait(m);
        SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, TF_SIZE, TF_SIZE);
        if (t) {
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
            /* yaw -0.3, pitch 0.06 and a margin of 1.08 (trainer-portraits.js PORTRAIT), at the Pokédex's 1.3 home distance */
            if (dexmodel_draw(ren, m, t, TF_SIZE, TF_SIZE, -0.3f, 0.06f, 1.08f / 1.3f, 0)) { tf_tex[model] = t; tf_state[model] = 1; }
            else { SDL_DestroyTexture(t); snprintf(why, sizeof why, "the model couldn't be drawn"); }
        }
        dexmodel_free(m);
    }
    colo_log("launcher: the Story editor: trainer model %d %s in %llu ms%s%s\n", model, tf_state[model] > 0 ? "made" : "not made",
             (unsigned long long)(armTicksToNs(armGetSystemTick() - t0) / 1000000), tf_state[model] > 0 ? "" : ": ", tf_state[model] > 0 ? "" : why);
    return tf_tex[model];
}

/* A trainer's portrait in a square of side s at (x, y): the picture, else a round in the list's own colour. */
static void tf_draw(int model, float x, float y, float s)
{
    fill_round(x, y, s, s, s / 2, C->group_line, 255);
    SDL_Texture* t = tf_face(model);
    if (t) SDL_RenderCopyF(ren, t, NULL, &(SDL_FRect){x, y, s, s});
}
