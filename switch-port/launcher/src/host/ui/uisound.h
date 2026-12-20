/* The menus' own sounds, from the player's disc at runtime (model/dexcry.c dexcry_effects; nothing of them is shipped): the
 * cursor, confirm and cancel the game's menus play, each game its own. Which ids: menu.c menuDaemon plays event 1 when the
 * cursor moved, 2 when a window closes with A, 3 when it goes back (menuSeTableLookup: fields 04, 06, 08); the menus'
 * sound set 1 of common_rel's table (Colosseum rel+0x14a602: 39 40 35 36 37, XD rel+0x2420c: 20 21 16 17 18 16) gives
 * these. Each is played at its macro's own volume (dexcry.c: the confirm sound is a full-scale square wave the game
 * plays at half its MIDI volume, about a fifth of full scale), mixed by crymix.h into whichever device is open.
 * Made on a thread of its own as soon as a game is shown, so the first press is heard at once. Included by launcher.c
 * after crymix.h and titlemusic.h; the PC test is launcher/test/musicflow-test.sh. */
enum { UI_SE_MOVE, UI_SE_OK, UI_SE_BACK, UI_SE_N };
static const int UI_SE_IDS[2][UI_SE_N] = {{35, 36, 37}, {16, 17, 18}};   /* Colosseum, XD */
#define UI_SE_RATE CM_RATE   /* the DSP's: what the game's sounds come out at, and the own device's and the title music's */

static struct {
    int16_t* pcm[UI_SE_N]; int frames[UI_SE_N]; float gain[UI_SE_N];   /* the main thread's, once made */
    const void* of; char iso[512];     /* what they were made for */
    int volume;                        /* the launcher's effects volume, 0 to 100 */
    struct { pthread_t th; int on, done, xd; char iso[512]; int16_t* pcm[UI_SE_N]; int frames[UI_SE_N]; float gain[UI_SE_N]; } job;
} uise = {.volume = 100};

/* pcm (rate) at UI_SE_RATE through a windowed sinc low-pass at UI_SE_CUT: the DSP plays every voice through its 4-tap
 * polyphase converter with the 12 kHz coefficients (hardware.c hwInitSamplePlayback: hwSetSRCType 0,
 * hwSetPolyPhaseFilter 1), and picking the nearest sample instead folded the highs back as crackle (the cursor is played
 * at 88.2 kHz). Kept at half scale (UI_SE_HEADROOM): the filter rings past full scale on the confirm sound's square
 * wave, which would be cut off there. NULL: no memory. */
#define UI_SE_CUT 12000.0
#define UI_SE_HEADROOM 0.5
static int16_t* ui_resample(const int16_t* pcm, int frames, int rate, int* out_frames)
{
    const int n = (int)((long long)frames * UI_SE_RATE / rate);
    int16_t* out = n > 0 ? malloc(sizeof *out * (size_t)n) : NULL;
    if (!out) return NULL;
    const double step = (double)rate / UI_SE_RATE, cut = UI_SE_CUT / (rate / 2.0);   /* of the input's half rate */
    const int half = (int)(12 / cut);
    for (int i = 0; i < n; i++) {
        const double at = i * step;
        double sum = 0, weight = 0;
        for (int k = (int)at - half + 1; k <= (int)at + half; k++) {
            const double d = k - at, x = M_PI * d * cut;
            const double w = (fabs(x) < 1e-9 ? 1 : sin(x) / x) * (0.5 + 0.5 * cos(M_PI * d / half));
            weight += w;
            if (k >= 0 && k < frames) sum += w * pcm[k];
        }
        const double v = sum / weight * UI_SE_HEADROOM;
        out[i] = (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
    }
    *out_frames = n;
    return out;
}

static void* ui_sound_worker(void* arg)
{
    (void)arg;
    /* (not on core 2: the title music's thread fills it for 20 s and more at the first start, and these waited behind it) */
    DexCry s[UI_SE_N];
    char why[160] = "";
    dexcry_effects(uise.job.iso, UI_SE_IDS[uise.job.xd], UI_SE_N, s, why, sizeof why);
    for (int i = 0; i < UI_SE_N; i++) {
        uise.job.pcm[i] = NULL;
        if (!s[i].pcm) { colo_log("launcher: menu sound %d: %s\n", UI_SE_IDS[uise.job.xd][i], why); continue; }
        uise.job.pcm[i] = ui_resample(s[i].pcm, s[i].frames, s[i].rate, &uise.job.frames[i]);
        uise.job.gain[i] = s[i].gain;
        free(s[i].pcm);
    }
    __atomic_store_n(&uise.job.done, 1, __ATOMIC_RELEASE);
    return NULL;
}

/* the sounds let go (the mixer first); a thread still at work is waited for */
static void ui_sound_free(void)
{
    if (uise.job.on) {
        pthread_join(uise.job.th, NULL);
        uise.job.on = 0;
        for (int i = 0; i < UI_SE_N; i++) free(uise.job.pcm[i]);
    }
    SDL_AtomicLock(&cm.lock);
    cm.se = NULL; cm.tail = NULL;
    SDL_AtomicUnlock(&cm.lock);
    for (int i = 0; i < UI_SE_N; i++) free(uise.pcm[i]);
    const int volume = uise.volume;
    memset(&uise, 0, sizeof uise);
    uise.volume = volume;
}

/* the shown game's three (of: what tells the games apart): made on the thread when they are another game's; volume 0 to
 * 100, taken at once. Never waits. */
static void ui_sound_load(const void* of, const char* iso, int xd, int volume)
{
    uise.volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    if (uise.job.on && __atomic_load_n(&uise.job.done, __ATOMIC_ACQUIRE)) {   /* made: taken over */
        pthread_join(uise.job.th, NULL);
        uise.job.on = 0;
        for (int i = 0; i < UI_SE_N; i++) { uise.pcm[i] = uise.job.pcm[i]; uise.frames[i] = uise.job.frames[i]; uise.gain[i] = uise.job.gain[i]; }
        colo_log("launcher: menu sounds made (%d %d %d frames)\n", uise.frames[0], uise.frames[1], uise.frames[2]);
    }
    if (uise.job.on || (uise.of == of && !strcmp(uise.iso, iso))) return;
    ui_sound_free();   /* (another game's, or none: a game without its disc is silent) */
    uise.of = of;
    snprintf(uise.iso, sizeof uise.iso, "%s", iso);
    if (!iso[0]) return;
    snprintf(uise.job.iso, sizeof uise.job.iso, "%s", iso);
    uise.job.xd = !!xd; uise.job.done = 0;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);
    uise.job.on = pthread_create(&uise.job.th, &a, ui_sound_worker, NULL) == 0;
    pthread_attr_destroy(&a);
}

/* other: the device already open (the Jukebox's or the title music's), or 0: one of its own is opened and kept */
static void ui_sound(int which, SDL_AudioDeviceID other)
{
    if (which < 0 || which >= UI_SE_N || !uise.pcm[which] || !uise.volume || !cry_device(other)) return;
    SDL_AtomicLock(&cm.lock);
    cry_se_tail();   /* (one still sounding fades out instead of stopping dead: the cursor is pressed quicker than it lasts) */
    cm.se = uise.pcm[which]; cm.se_frames = uise.frames[which]; cm.se_rate = UI_SE_RATE; cm.se_pos = 0;
    cm.se_gain = uise.gain[which] * uise.volume / 100.0f / UI_SE_HEADROOM;
    SDL_AtomicUnlock(&cm.lock);
}

/* Each frame (titlemusicpage.h, after the music's turn, under jb_mu): the shown game's sounds made ahead, and a device
 * held open while no other is, so a press is never kept waiting for SDL to open one. jukebox: a song asked for or being
 * made (its thread opens the Jukebox's device: none of ours then). */
static void ui_sound_frame(int jukebox)
{
    ui_sound_load(ld, disc, gm->id[0] == 'x', uise.volume);
    static Uint64 tried;   /* (a device that can't be had is asked for once a second, not every frame) */
    if (uise.pcm[UI_SE_OK] && !jukebox && !jb_dev && !title_music_device() && !cm.dev && !applet_mode && SDL_GetTicks64() - tried > 1000) {
        tried = SDL_GetTicks64();
        cry_device(0);
    }
}
