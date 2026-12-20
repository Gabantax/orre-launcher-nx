/* The Pokédex's cries (A on the Pokémon whose model is shown): decoded by a thread from the player's disc (model/dexcry.c)
 * or, for later generations and forms, taken from the generations files (CRYS), and played by crymix.h. The cry is made
 * when the model is asked for, so it is there at the next A. A form without one of its own has its Pokémon's, as in the
 * game. Included by dexpage.h. */
#include "dexcry.h"

static struct {
    pthread_t th;
    int on, done, ok, key;       /* key: which cry (dc_key) */
    int national; char path[300];   /* the disc's ISO, or (samples > 0) the generations file */
    uint32_t off, samples, rate;
    DexCry out;
    char why[160];
} dc;
static void* dc_worker(void* arg)
{
    (void)arg;
    memset(&dc.out, 0, sizeof dc.out);
    if (!dc.samples) dc.ok = dexcry_disc(dc.path, dc.national, &dc.out, dc.why, sizeof dc.why);
    else {
        DexPacks file;
        memset(&file, 0, sizeof file);
        snprintf(file.path, sizeof file.path, "%s", dc.path);
        unsigned char* d = dexpacks_blob(&file, (DexBlob){ dc.off, dc.samples * 2 });
        if (d) for (uint32_t i = 0; i < dc.samples; i++) { int16_t v = (int16_t)(d[i * 2] << 8 | d[i * 2 + 1]); memcpy(d + i * 2, &v, 2); }
        dc.ok = d != NULL;
        if (d) dc.out = (DexCry){ (int16_t*)d, (int)dc.samples, (int)dc.rate };
        else snprintf(dc.why, sizeof dc.why, "the generations file can't be read");
    }
    /* at the own device's rate, its gain taken in: crymix.h then copies it sample for sample (its linear step from
     * 11025 Hz mirrored the top octave into the audible band). Colosseum's Bulbasaur stays harsh: its disc sample is unlike
     * every other cry (dexcry.c, dexpage_test.c) and the PC launcher decodes it the same. */
    if (dc.ok) dexcry_resample(&dc.out, CM_RATE);
    __atomic_store_n(&dc.done, 1, __ATOMIC_RELEASE);
    return NULL;
}

/* the files' cry of a National number's form (0: the Pokémon's own), the chosen file first; which file in *k */
static const DexPackCry* dc_find(int national, int form, int* k)
{
    for (int pass = 0; pass < 2; pass++) {
        const int f = pass ^ (dp_chosen == 1);
        const DexPacks* p = &dp_pk[f];
        for (int i = 0; i < p->ncry; i++) {
            const DexPackCry* c = &p->cry[i];
            /* a form with a row of its own has a species number of its own, and its cry is that number's (form 0) */
            int n = 0, of = c->form;
            for (int m = 0; m < p->n && !n; m++) if (p->mon[m].has_row && p->mon[m].id == c->id) {
                n = p->mon[m].national;
                if (p->mon[m].base) of = c->form ? c->form : p->mon[m].form;
            }
            if (!n) n = dp_national(p, c->id);
            if (n == national && of == form) { *k = f; return c; }
        }
    }
    return NULL;
}

static int disc_in(const char* dir, char* out, size_t n);   /* (launcher.c) */
static int cry_xd_disc(char* out, size_t n) { return disc_in(ORRE_DIR "/pokemon-xd", out, n); }

/* Plays the shown look's cry: at once when it's the one kept, else once the thread has it (dex_cry_tick). */
static int dc_play;   /* the cry being made is to be heard (A, not just made ahead) */
static void dex_cry_get(int play)
{
    const DpEnt* e = dp_current();
    const DpLook* l = dp_current_look();
    if (!e || !l) return;
    if (dc.on) { dc_play |= play && dc.key == l->m.national * 65536 + l->form + 1; return; }
    const int key = l->m.national * 65536 + l->form + 1;
    if (key == dc_key) { if (play && !cry_start(jb_dev ? jb_dev : title_music_device())) say("No sound."); return; }
    dc_play = play;
    int k = 0;
    const DexPackCry* c = dc_find(l->m.national, l->form, &k);
    if (!c && l->form) c = dc_find(l->m.national, 0, &k);
    if (!c && e->later) {
        colo_log("launcher: the Pokédex: no cry for #%d form %d in %s (%d cries) or %s (%d)\n", l->m.national, l->form, dp_path[0], dp_pk[0].ncry, dp_path[1], dp_pk[1].ncry);
        if (play) say("No cry for %s in the generations files.", l->m.name);
        return;
    }
    dc.key = key; dc.done = 0; dc.national = l->m.national; dc.samples = 0;
    if (c) { snprintf(dc.path, sizeof dc.path, "%s", dp_path[k]); dc.off = c->off; dc.samples = c->samples; dc.rate = c->rate; }
    /* Colosseum's Bulbasaur is unlike every other cry on its disc (harsh, clipped: dexcry.c, dexpage_test.c): with an XD disc
     * in its folder the Pokédex plays XD's, the same species' clean one (the user's choice). Only #1 crosses that mark. */
    else if (l->m.national == 1 && !strcmp(gm->id, "colosseum") && cry_xd_disc(dc.path, sizeof dc.path)) {}
    else snprintf(dc.path, sizeof dc.path, "%s", disc);
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);
    dc.on = pthread_create(&dc.th, &a, dc_worker, NULL) == 0;
    pthread_attr_destroy(&a);
}

/* each frame: the thread's cry taken and played */
static void dex_cry_tick(void)
{
    if (!dc.on || !__atomic_load_n(&dc.done, __ATOMIC_ACQUIRE)) return;
    pthread_join(dc.th, NULL);
    dc.on = 0;
    if (!dc.ok) { colo_log("launcher: the Pokédex: no cry for #%d: %s\n", dc.national, dc.why); if (dc_play) say("No cry: %s.", TR(dc.why)); return; }
    cry_set(dc.out.pcm, dc.out.frames, dc.out.rate);
    dc_key = dc.key;
    if (dc_play && !cry_start(jb_dev ? jb_dev : title_music_device())) { colo_log("launcher: the Pokédex: no sound device for the cry\n"); say("No sound."); }
}

/* the page left, the list given back, the launcher ending */
static void dex_cry_stop(void)
{
    if (dc.on) { pthread_join(dc.th, NULL); dc.on = 0; if (dc.ok) free(dc.out.pcm); }
    cry_stop();
    dc_key = 0;
}
