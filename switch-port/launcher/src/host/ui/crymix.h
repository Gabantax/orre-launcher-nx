/* One short sound over whatever is heard: the Pokédex's cries. While the Jukebox has its device open the cry is mixed into
 * it with the song turned down (jb_audio calls cry_mix); else it has a device of its own, so there's only ever one.
 * Included by launcher.c before jb_audio; the page's side is crypage.h. */
#include "audiothread.h"
static void title_music_yield(void);
static struct {
    pthread_mutex_t dev_mu;      /* the own device: the page's thread, and jb_start's */
    SDL_AudioDeviceID dev;
    SDL_SpinLock lock;           /* what follows: the audio thread's too */
    int16_t* pcm; int frames, rate;   /* mono; kept after it ended, to play again */
    double pos;                  /* at frames: ended */
    float duck;                  /* the other sound's volume, eased down and back */
    const int16_t* se;           /* a menu sound on top (uisound.h's, mono): its place, frames and rate */
    double se_pos; int se_frames, se_rate;
    float se_gain;               /* its own volume (the game's) times the launcher's effects volume */
    const int16_t* tail;         /* the one before it, fading out over CM_TAIL frames */
    double tail_pos; int tail_frames, tail_rate; float tail_gain, tail_fade;
} cm = {.dev_mu = PTHREAD_MUTEX_INITIALIZER, .duck = 1};

/* The own device's rate: the DSP's, the menu sounds' and the title music's, so nothing is converted twice. */
#define CM_RATE 32000
/* Past CM_KNEE a sum is bent towards full scale instead of cut off there: music, cry and menu sound together may go over
 * it now and then, and a hard cut is heard as crackle. Below the knee nothing changes. */
#define CM_KNEE 24576
#define CM_TAIL 96   /* 3 ms */
/* under cm.lock: the menu sound playing becomes the tail */
static void cry_se_tail(void)
{
    if (!cm.se || cm.se_pos >= cm.se_frames) return;
    cm.tail = cm.se; cm.tail_pos = cm.se_pos; cm.tail_frames = cm.se_frames; cm.tail_rate = cm.se_rate;
    cm.tail_gain = cm.se_gain; cm.tail_fade = 1;
}
static float cm_se_at(const int16_t* p, int frames, double pos)
{
    const int j = (int)pos;
    const int from = p[j], to = j + 1 < frames ? p[j + 1] : 0;
    return from + (float)((to - from) * (pos - j));
}
static int16_t cm_limit(float v)
{
    const float a = fabsf(v);
    if (a <= CM_KNEE) return (int16_t)v;
    const float room = 32767 - CM_KNEE, bent = CM_KNEE + room * tanhf((a - CM_KNEE) / room);
    return (int16_t)(v < 0 ? -bent : bent);
}

static void cry_mix(int16_t* out, int frames, int dev_rate)
{
    SDL_AtomicLock(&cm.lock);
    for (int i = 0; i < frames; i++) {
        const int on = cm.pcm && cm.pos < cm.frames, se = cm.se && cm.se_pos < cm.se_frames;
        const int tail = cm.tail && cm.tail_fade > 0 && cm.tail_pos < cm.tail_frames;
        if (!on && !se && !tail && cm.duck >= 1) break;
        cm.duck = on ? fmaxf(0.25f, cm.duck - 0.002f) : fminf(1, cm.duck + 0.0001f);
        int s = 0;
        if (on) {
            const int k = (int)cm.pos;
            const int a = cm.pcm[k], b = k + 1 < cm.frames ? cm.pcm[k + 1] : 0;
            s = a + (int)((b - a) * (cm.pos - k));
            cm.pos += (double)cm.rate / dev_rate;
        }
        float click = 0;
        if (se) {   /* (between two samples when the device's rate is another: a Jukebox song's) */
            click = cm_se_at(cm.se, cm.se_frames, cm.se_pos) * cm.se_gain;
            cm.se_pos += (double)cm.se_rate / dev_rate;
        }
        if (tail) {
            click += cm_se_at(cm.tail, cm.tail_frames, cm.tail_pos) * cm.tail_gain * cm.tail_fade;
            cm.tail_pos += (double)cm.tail_rate / dev_rate;
            cm.tail_fade -= 1.0f / CM_TAIL;
        }
        for (int c = 0; c < 2; c++) {
            out[i * 2 + c] = cm_limit(out[i * 2 + c] * cm.duck + (float)s + click);
        }
    }
    SDL_AtomicUnlock(&cm.lock);
}
static void cry_own_audio(void* user, Uint8* stream, int len)
{
    audio_thread_settle();   /* (ui/audiothread.h) */
    (void)user;
    memset(stream, 0, (size_t)len);
    cry_mix((int16_t*)stream, len / 4, CM_RATE);
#ifdef PF_S
    pf_audio((int16_t*)stream, len / 4, CM_RATE);   /* (launcher.c's playfade.h: Play's fade) */
#endif
}
/* the own device closed: before the Jukebox or the title music opens one */
static void cry_release(void)
{
    pthread_mutex_lock(&cm.dev_mu);
    if (cm.dev) { SDL_CloseAudioDevice(cm.dev); SDL_QuitSubSystem(SDL_INIT_AUDIO); cm.dev = 0; }
    pthread_mutex_unlock(&cm.dev_mu);
}
/* a device that will mix: other (the Jukebox's or the title music's), else one of its own */
static int cry_device(SDL_AudioDeviceID other)
{
    if (other) { cry_release(); return 1; }
    title_music_yield();   /* (still fading out after the start screen) */
    pthread_mutex_lock(&cm.dev_mu);
    if (!cm.dev && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want = {0}, got;
        want.freq = CM_RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512; want.callback = cry_own_audio;
        const Uint64 t0 = SDL_GetTicks64();
        cm.dev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
        if (cm.dev) {
            SDL_PauseAudioDevice(cm.dev, 0);
            colo_log("launcher: sound: own device open in %d ms (%d Hz, %d frames a buffer)\n", (int)(SDL_GetTicks64() - t0), got.freq, got.samples);
        } else { colo_log("launcher: sound: no device: %s\n", SDL_GetError()); SDL_QuitSubSystem(SDL_INIT_AUDIO); }
    }
    const int ok = cm.dev != 0;
    pthread_mutex_unlock(&cm.dev_mu);
    return ok;
}
/* from the start; other: the device already open, or 0 */
static int cry_start(SDL_AudioDeviceID other)
{
    SDL_AtomicLock(&cm.lock);
    cm.pos = 0;
    SDL_AtomicUnlock(&cm.lock);
    return cry_device(other);
}
/* a new cry (pcm is taken over; NULL: none) */
static void cry_set(int16_t* pcm, int frames, int rate)
{
    SDL_AtomicLock(&cm.lock);
    int16_t* old = cm.pcm;
    cm.pcm = pcm; cm.frames = frames; cm.rate = rate; cm.pos = 0;
    SDL_AtomicUnlock(&cm.lock);
    free(old);
}
static void cry_stop(void) { cry_release(); cry_set(NULL, 0, 0); cm.duck = 1; }
