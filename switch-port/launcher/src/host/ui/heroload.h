/* Customize's preview model, made off the drawing path: a thread reads it from the disc and repaints it (Rui and the
 * motorcycle's exact colours take a moment), the frame only loads the result into GL and swaps it for the one shown,
 * which stays on screen until then. Included by launcher.c after hero_preview_recolor. One job at a time. */
#include <pthread.h>

typedef struct { int hero, ms, xd; char iso[512]; } HpKey;   /* what the model is of (ms: HERO_MOTIONS' slot) */
static struct {
    pthread_t th;
    int on, done;
    HpKey key;
    uint8_t rgb[COLO_HERO_COLOR_MAX_REGIONS * 3], set[COLO_HERO_COLOR_MAX_REGIONS];
    /* kept from job to job (the worker's while on): the disc, and the last model as read */
    DexDisc* disc; char disc_iso[512];
    unsigned char* base; size_t nbase; HpKey base_key;
    /* the result */
    unsigned char* payload; size_t size;
    int avail[16], have_refs; HcRef refs[HC_REGIONS];
    char why[160];
} hp;
static int hp_revision;   /* the preview revision the last job was started for */
static HpKey hp_wanted;

static int hp_same(const HpKey* a, const HpKey* b) { return a->hero == b->hero && a->ms == b->ms && a->xd == b->xd && !strcmp(a->iso, b->iso); }

static void* hp_worker(void* arg)
{
    (void)arg;
    const HpKey* k = &hp.key;
    const int ms = k->ms;
    hp.payload = NULL; hp.why[0] = 0; hp.have_refs = 0;
    if (!hp.disc || strcmp(hp.disc_iso, k->iso)) {
        if (hp.disc) dexdisc_close(hp.disc);
        free(hp.base); hp.base = NULL;
        hp.disc = dexdisc_open(k->iso, hp.why, sizeof hp.why);
        snprintf(hp.disc_iso, sizeof hp.disc_iso, "%s", k->iso);
    }
    if (hp.disc && (!hp.base || !hp_same(&hp.base_key, k))) {
        if (!hp.base || hp.base_key.hero != k->hero || hp.base_key.xd != k->xd) heroretarget_slots(hp.disc, k->xd, k->hero, hp.avail);
        free(hp.base); hp.base = NULL;
        dexhsd_force_clip = ms <= -2 ? colo_hero_field_clip[k->xd][-2 - ms] : -1;
        dexhsd_keep_textures = colo_hero_colors[k->hero].preview_textures;
        const ColoHeroColorHero* h = &colo_hero_colors[k->hero];
        const int stands = (k->xd ? h->stand_xd.file : h->stand_colosseum.file)[0] != 0;
        /* walking and running on the hero's own standing model, else the field hero's moved onto its battle model; a battle
         * slot on its battle model, with its own clip or Wes's moved over (heroretarget.c, hero-look.js fromWes) */
        if (ms >= 0 || (ms <= -2 && !stands)) hp.base = heroretarget_model(hp.disc, k->xd, k->hero, ms, &hp.nbase, hp.why, sizeof hp.why);
        else hp.base = dexdisc_hero_model(hp.disc, k->hero, ms <= -2, &hp.nbase, hp.why, sizeof hp.why);
        dexhsd_force_clip = -1;
        dexhsd_keep_textures = 0;
        hp.base_key = *k;
        if (!hp.base && !hp.why[0]) snprintf(hp.why, sizeof hp.why, "%s", "The hero model can't be read.");   /* (English here: TR on the UI thread) */
    }
    if (hp.base) {
        hp.payload = malloc(hp.nbase);
        if (!hp.payload) snprintf(hp.why, sizeof hp.why, "%s", "There's not enough memory to show the model.");
        else {
            memcpy(hp.payload, hp.base, hp.nbase);
            hp.size = hp.nbase;
            if (!hero_preview_recolor(hp.payload, hp.size, k->hero, hp.rgb, hp.set, hp.refs)) {
                snprintf(hp.why, sizeof hp.why, "%s", "The hero model data is damaged.");
                free(hp.payload); hp.payload = NULL;
            } else hp.have_refs = hero_appearance(k->hero);
        }
    }
    __atomic_store_n(&hp.done, 1, __ATOMIC_RELEASE);
    return NULL;
}

/* The preview model is made again (colours, motion, hero); the one shown stays until the new one is there.
 * (source_changed: kept for its callers, the worker knows by the key what to read again.) */
static void hero_preview_invalidate(int source_changed)
{
    (void)source_changed;
    hero_preview_revision++;
}

/* The thread joined, everything given back: the launcher closing, or the game changing. */
static void hero_preview_stop(void)
{
    if (hp.on) pthread_join(hp.th, NULL);
    if (hp.disc) dexdisc_close(hp.disc);
    free(hp.base); free(hp.payload);
    memset(&hp, 0, sizeof hp);
    if (hero_preview_model) dexmodel_free(hero_preview_model);
    hero_preview_model = NULL;
    hero_preview_why[0] = 0;
    hp_wanted.hero = -1;
    hp_revision = 0;
}

/* Another game: Customize starts over at its first entry (the last one chosen may not be on this disc, as Rui and the
 * motorcycle aren't in XD), its first region and motion, the focus at the top, nothing of the other game on screen. */
static void hero_customize_reset(void)
{
    hero_preview_stop();
    hc_shown_hero = -1;
    hero_color_hero = 0;
    while (hero_color_hero < COLO_HERO_COLOR_HERO_COUNT - 1 && !hero_color_available(hero_color_hero)) hero_color_hero++;
    hero_color_region = hero_motion = hero_motion_menu = 0;
    focus[P_CUSTOMIZE] = 0;
}

/* Each frame of the page: the finished model swapped in, the next one asked for. Runs on the UI thread. */
static void hero_preview_prepare(void)
{
    static int last_hero = -1;
    if (!hero_color_available(hero_color_hero)) hero_customize_reset();   /* (never another game's entry) */
    const int new_hero = last_hero != hero_color_hero;
    if (new_hero) { hero_motion = 0; last_hero = hero_color_hero; memset(hero_avail, 0, sizeof hero_avail); }
    HpKey now = {hero_color_hero, HERO_MOTIONS[hero_motion].slot, gm->id[0] == 'x', ""};
    snprintf(now.iso, sizeof now.iso, "%s", disc);
    if (disc_problem || !disc[0]) {
        hero_preview_stop();
        snprintf(hero_preview_why, sizeof hero_preview_why, "%s", disc_problem ? disc_problem : TR("The game disc can't be read."));
        return;
    }
    if (!hp_same(&now, &hp_wanted)) { hp_wanted = now; hero_preview_revision++; }

    if (hp.on && __atomic_load_n(&hp.done, __ATOMIC_ACQUIRE)) {
        pthread_join(hp.th, NULL);
        hp.on = 0;
        if (hp_same(&hp.key, &now)) {   /* (still the one wanted; older colours show until the next job is done) */
            memcpy(hero_avail, hp.avail, sizeof hero_avail);
            if (hp.have_refs) { memcpy(hc_shown, hp.refs, sizeof hc_shown); hc_shown_hero = now.hero; }
            DexModel* made = NULL;
            snprintf(hero_preview_why, sizeof hero_preview_why, "%s", hp.why[0] ? TR(hp.why) : "");
            if (hp.payload) made = dexmodel_load(ren, hp.payload, hp.size, hero_preview_why, sizeof hero_preview_why);
            hp.payload = NULL;   /* (the model's now, or freed) */
            if (hero_preview_model) dexmodel_free(hero_preview_model);
            hero_preview_model = made;
            if (made) stage_start(&hero_stage, hero_stage.held);
            else colo_log("launcher: hero %d: no preview: %s\n", now.hero, hero_preview_why);
        }
        free(hp.payload); hp.payload = NULL;
    }
    if (hp.on || hp_revision == hero_preview_revision) return;
    hp.key = now;
    for (int r = 0; r < COLO_HERO_COLOR_MAX_REGIONS; r++) {
        const HeroColorChoice* c = &hero_color_choice[now.hero][r];
        hp.set[r] = r < (int)colo_hero_colors[now.hero].nregions && c->set;
        memcpy(hp.rgb + r * 3, c->rgb, 3);
    }
    hp.done = 0;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);
    hp.on = pthread_create(&hp.th, &a, hp_worker, NULL) == 0;
    pthread_attr_destroy(&a);
    hp_revision = hero_preview_revision;
    if (!hp.on) snprintf(hero_preview_why, sizeof hero_preview_why, "%s", TR("The hero model can't be read."));
}
