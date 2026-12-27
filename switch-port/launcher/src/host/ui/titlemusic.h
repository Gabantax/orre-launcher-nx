/* The start screen's music (Switch only): one menu theme of Colosseum's (the user's choice), decoded from the player's disc on a thread of its
 * own (model/titlejuke.c) and played through SDL's audio, faded in and out. Only one audio device is ever open beside
 * none: the launcher closes the Jukebox's before this one opens, and the Jukebox calls title_music_yield() before it
 * opens its own. Included by launcher.c and by the PC test (launcher/test/titlemusic-test.sh). */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <SDL.h>
#include "jukebox.h"
#include "bake.h"
#include "fsutil.h"
#include "audiothread.h"

/* titlejuke.c */
extern int title_juke_quit;
int title_jb_load(const char* iso, char* why, size_t why_size);
const JbTrack* title_jb_tracks(int* count);
int title_jb_render(int sound, double most, JbSong* out, char* why, size_t why_size);
void title_jb_unload(void);

/* The one song of both games' start screens, from the Colosseum disc (the user's choice): its tool_music, "Battle Mode
 * Menu" in the Jukebox, by the disc's sound id. COLO_TITLE_SONG=<id> in settings.txt plays another of that disc. */
enum { TM_SONG = 30 };
#define TM_HEAD 15.0      /* seconds made first of a Colosseum song, played while the rest is made */
#define TM_FADE 0.4f      /* seconds to full or to silence */
#define TM_VOLUME 0.6f    /* behind the page, not over it */

typedef struct {
    JbSong head, full;    /* head: the first TM_HEAD seconds; full: the whole, loop points set */
    int have;             /* the thread's: 0 nothing, 1 head, 2 full (published with release) */
    int failed, done;
} TmSong;
static TmSong tm_song;
static struct { pthread_t thread; int on, sound; char iso[512]; } tm_job;
static struct {
    pthread_mutex_t mu;           /* the device: the main thread's, and title_music_yield from the Jukebox's */
    SDL_AudioDeviceID dev;
    int want;                     /* atomic: 1 heard, 0 fading out */
    int silent;                   /* atomic: faded out */
    float gain;                   /* the callback's */
    long long pos;                /* the callback's; kept while the device is closed */
} tm = {PTHREAD_MUTEX_INITIALIZER, 0, 0, 0, 0, 0};

/* The song loops between its own points; one without them starts over after its last sound. */
static void tm_loop_points(JbSong* s)
{
    if (s->loop_end > 0 && s->loop_end <= s->frames && s->loop_start >= 0 && s->loop_start < s->loop_end) return;
    int last = s->frames;
    while (last > 1 && s->pcm[(last - 1) * 2] < 200 && s->pcm[(last - 1) * 2] > -200 &&
           s->pcm[(last - 1) * 2 + 1] < 200 && s->pcm[(last - 1) * 2 + 1] > -200) last--;
    s->loop_start = 0; s->loop_end = last;
}

/* The song as it was made, kept beside the disc (<its folder>/cache/title-music-<sound>.bin, ~14 MB): making it takes
 * 20 s and more on the console, reading it back well under one; launcher/export/orre-export.sh makes the same file on a
 * PC. Told apart by the disc's size and fingerprint (bake.h bake_disc_key: a PC's copy is taken on the console) and
 * TM_CACHE_V (raised whenever the Jukebox's renderer changes what it makes; 2: the fingerprint instead of the disc
 * file's time). Head: magic, version, disc size, disc fingerprint (folded to 32 bits), sound, frames, rate, loop start,
 * loop end (u32 each, the machine's order), then the stereo PCM. */
#define TM_CACHE_V 2
/* (dir: the game's folder; NULL: the disc's) */
static void tm_cache_path_in(const char* dir, const char* iso, int sound, char* out, size_t n)
{
    snprintf(out, n, "%s%s", dir ? dir : iso, dir ? "/" : "");
    char* slash = strrchr(out, '/');
    const size_t at = slash ? (size_t)(slash - out) + 1 : 0;
    snprintf(out + at, n - at, "cache/title-music-%d.bin", sound);
}
static void tm_cache_path(const char* iso, int sound, char* out, size_t n) { tm_cache_path_in(NULL, iso, sound, out, n); }
static int tm_cache_key(const char* iso, int sound, uint32_t key[5])
{
    struct stat st;
    const uint64_t disc = bake_disc_key(iso);
    if (stat(iso, &st) != 0 || !disc) return 0;
    key[0] = 0x31534d54u; key[1] = TM_CACHE_V; key[2] = (uint32_t)st.st_size; key[3] = (uint32_t)(disc ^ disc >> 32); key[4] = (uint32_t)sound;
    return 1;
}
/* head (the first TM_HEAD seconds, published at once) and then the whole from the cache: 2; 1 when only the head could
 * be read (it stays, it may be playing), 0 when nothing */
static int tm_cache_read(const char* iso, int sound, TmSong* s)
{
    uint32_t key[5], h[9];
    char path[600];
    if (!tm_cache_key(iso, sound, key)) return 0;
    tm_cache_path(iso, sound, path, sizeof path);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    int ok = fread(h, sizeof h, 1, f) == 1 && !memcmp(h, key, sizeof key) && h[5] > 0 && h[5] < 32000u * 600 && h[6] >= 8000 && h[6] <= 48000;
    JbSong* full = &s->full;
    if (ok) {
        full->frames = (int)h[5]; full->rate = (int)h[6]; full->loop_start = (int)h[7]; full->loop_end = (int)h[8];
        full->pcm = malloc(sizeof(int16_t) * 2 * (size_t)full->frames);
        const int head = full->frames < (int)(TM_HEAD * full->rate) ? full->frames : (int)(TM_HEAD * full->rate);
        ok = full->pcm && fread(full->pcm, 4, (size_t)head, f) == (size_t)head;
        if (ok) {   /* (the head is the whole's first part: played while the rest is read) */
            s->head = *full; s->head.frames = head; s->head.pcm = NULL;
            s->head.pcm = malloc(sizeof(int16_t) * 2 * (size_t)head);
            ok = s->head.pcm != NULL;
            if (ok) { memcpy(s->head.pcm, full->pcm, 4 * (size_t)head); __atomic_store_n(&s->have, 1, __ATOMIC_RELEASE); }
        }
        ok = ok && fread(full->pcm + 2 * (size_t)head, 4, (size_t)(full->frames - head), f) == (size_t)(full->frames - head);
    }
    fclose(f);
    if (!ok) { free(full->pcm); memset(full, 0, sizeof *full); }
    return ok ? 2 : __atomic_load_n(&s->have, __ATOMIC_ACQUIRE);
}
/* dir: where its cache/ goes (NULL: beside the disc) */
static int tm_cache_write_in(const char* dir, const char* iso, int sound, const JbSong* song)
{
    uint32_t h[9];
    char path[600], tmp[620];
    if (!tm_cache_key(iso, sound, h)) return 0;
    h[5] = (uint32_t)song->frames; h[6] = (uint32_t)song->rate; h[7] = (uint32_t)song->loop_start; h[8] = (uint32_t)song->loop_end;
    tm_cache_path_in(dir, iso, sound, path, sizeof path);
    { char dir[600]; snprintf(dir, sizeof dir, "%s", path); char* slash = strrchr(dir, '/'); if (slash) { *slash = 0; mkdir(dir, 0755); } }
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) return 0;
    const int ok = fwrite(h, sizeof h, 1, f) == 1 && fwrite(song->pcm, 4, (size_t)song->frames, f) == (size_t)song->frames;
    if (fclose(f) != 0 || !ok) { remove(tmp); return 0; }
    return fs_replace(tmp, path);   /* (Horizon's rename doesn't replace a file: fsutil.h) */
}
static void tm_cache_write(const char* iso, int sound, const JbSong* song) { tm_cache_write_in(NULL, iso, sound, song); }

/* How much of the song is made first. The whole is made again from its start after the head (jukebox.c renders a song
 * whole), at ~4.6 times its speed on the console beside the title's drawing: a 15 s head of the 107 s song 30 ran out
 * 8 s before the whole was there (the first console start, 2026-12-20: silence from 19 s to 27 s). A third of the song
 * outlasts that render down to 3 times its speed. */
static double tm_head_seconds(int sound)
{
    int n = 0;
    const JbTrack* t = title_jb_tracks(&n);
    double whole = 0;
    for (int i = 0; t && i < n; i++) if (t[i].sound == sound) whole = t[i].seconds;
    if (!(whole > 0)) whole = 120;   /* (unknown: as a long one) */
    const double head = whole / 3;
    return head < TM_HEAD ? TM_HEAD : head;
}

static void* tm_worker(void* arg)
{
    (void)arg;
    TmSong* s = &tm_song;
#ifdef __SWITCH__
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);   /* (beside the launcher and the start screen's models) */
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x30);
#endif
    char why[200] = "";
    const Uint64 from = SDL_GetTicks64();
    const int cached = tm_cache_read(tm_job.iso, tm_job.sound, s);
    if (cached == 2) {
        __atomic_store_n(&s->have, 2, __ATOMIC_RELEASE);
        colo_log("launcher: title music: song %d read from the cache in %d ms\n", tm_job.sound, (int)(SDL_GetTicks64() - from));
        __atomic_store_n(&s->done, 1, __ATOMIC_RELEASE);
        return NULL;
    }
    int ok = title_jb_load(tm_job.iso, why, sizeof why) >= 0;
    if (ok && !cached) {
        const double head = tm_head_seconds(tm_job.sound);
        ok = title_jb_render(tm_job.sound, head, &s->head, why, sizeof why);
        if (ok && !__atomic_load_n(&title_juke_quit, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&s->have, 1, __ATOMIC_RELEASE);
            colo_log("launcher: title music: its first %.0f s made in %d ms\n", head, (int)(SDL_GetTicks64() - from));
        }
    }
    if (ok && !__atomic_load_n(&title_juke_quit, __ATOMIC_ACQUIRE)) {
        ok = title_jb_render(tm_job.sound, 0, &s->full, why, sizeof why);
        if (ok && !__atomic_load_n(&title_juke_quit, __ATOMIC_ACQUIRE)) {
            tm_loop_points(&s->full);
            __atomic_store_n(&s->have, 2, __ATOMIC_RELEASE);
            colo_log("launcher: title music: song %d made in %d ms (%d frames at %d Hz)\n", tm_job.sound,
                     (int)(SDL_GetTicks64() - from), s->full.frames, s->full.rate);
            tm_cache_write(tm_job.iso, tm_job.sound, &s->full);
        }
    }
    title_jb_unload();
    if (!ok) { s->failed = 1; colo_log("launcher: no title music: %s\n", why); }
    __atomic_store_n(&s->done, 1, __ATOMIC_RELEASE);
    return NULL;
}

/* SDL's audio thread: the whole song once it is there (the head until then, silent past its end), looped, faded */
static void tm_audio(void* user, Uint8* stream, int len)
{
    audio_thread_settle();   /* (ui/audiothread.h) */
    TmSong* s = user;
    int16_t* out = (int16_t*)stream;
    const int have = __atomic_load_n(&s->have, __ATOMIC_ACQUIRE), want = __atomic_load_n(&tm.want, __ATOMIC_ACQUIRE);
    const JbSong* song = have == 2 ? &s->full : &s->head;
    const float step = TM_VOLUME / (TM_FADE * song->rate);
    for (int i = 0; i < len / 4; i++) {
        tm.gain = want ? SDL_min(tm.gain + step, TM_VOLUME) : SDL_max(tm.gain - step, 0.0f);
        if (have == 2 && tm.pos >= song->loop_end) tm.pos = song->loop_start;
        if (tm.pos >= song->frames) { out[i * 2] = out[i * 2 + 1] = 0; continue; }
        out[i * 2] = (int16_t)(song->pcm[tm.pos * 2] * tm.gain);
        out[i * 2 + 1] = (int16_t)(song->pcm[tm.pos * 2 + 1] * tm.gain);
        tm.pos++;
    }
    cry_mix(out, len / 4, song->rate);   /* (crymix.h: a Pokédex cry over it, the song turned down) */
#ifdef PF_S
    pf_audio(out, len / 4, song->rate);   /* (launcher.c's playfade.h: Play's fade; not in the PC test) */
#endif
    __atomic_store_n(&tm.silent, !want && tm.gain <= 0, __ATOMIC_RELEASE);
}

static void tm_close_locked(void)
{
    if (!tm.dev) return;
    SDL_CloseAudioDevice(tm.dev);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    colo_log("launcher: title music: device closed\n");
    tm.dev = 0; tm.gain = 0;
}

/* the device while the music is open, else 0 (a cry goes into it) */
static SDL_AudioDeviceID title_music_device(void) { return tm.dev; }

/* at once, no fade: the Jukebox is about to open its device (its thread), or the video is going */
static void title_music_yield(void)
{
    pthread_mutex_lock(&tm.mu);
    tm_close_locked();
    pthread_mutex_unlock(&tm.mu);
}

/* whether the next title_music_tick(wanted) is about to open a device (the caller closes any other first) */
static int title_music_opening(int wanted)
{
    return wanted && !tm.dev && __atomic_load_n(&tm_song.have, __ATOMIC_ACQUIRE);
}

/* Every frame. wanted: the song is to be heard (else it fades out, then the device is closed); it goes on through a
 * change of game. iso: the Colosseum disc, "" when it isn't there (silence); sound: COLO_TITLE_SONG, or 0. */
static void title_music_tick(int wanted, const char* iso, int sound)
{
    TmSong* s = &tm_song;
    if (tm_job.on && __atomic_load_n(&s->done, __ATOMIC_ACQUIRE)) { pthread_join(tm_job.thread, NULL); tm_job.on = 0; }
    if (wanted && !tm_job.on && __atomic_load_n(&s->have, __ATOMIC_ACQUIRE) != 2 && !s->failed && iso && iso[0]) {
        tm_job.sound = sound > 0 ? sound : TM_SONG;
        snprintf(tm_job.iso, sizeof tm_job.iso, "%s", iso);
        s->done = 0;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 512 * 1024);
        tm_job.on = pthread_create(&tm_job.thread, &a, tm_worker, NULL) == 0;
        pthread_attr_destroy(&a);
        if (!tm_job.on) s->failed = 1;
    }
    pthread_mutex_lock(&tm.mu);
    if (tm.dev) {
        __atomic_store_n(&tm.want, wanted, __ATOMIC_RELEASE);
        if (!wanted && __atomic_load_n(&tm.silent, __ATOMIC_ACQUIRE)) tm_close_locked();   /* faded out: the device let go */
    } else if (title_music_opening(wanted)) {
        const int rate = __atomic_load_n(&s->have, __ATOMIC_ACQUIRE) == 2 ? s->full.rate : s->head.rate;
        const Uint64 opening = SDL_GetTicks64();   /* (the log says how long the main thread waited for the device) */
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            SDL_AudioSpec want = {0}, got;
            want.freq = rate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512; want.callback = tm_audio; want.userdata = s;
            tm.want = 1; tm.silent = 0; tm.gain = 0;
            tm.dev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
            if (tm.dev) {
                SDL_PauseAudioDevice(tm.dev, 0);
                colo_log("launcher: title music: playing (%d Hz, %d frames a buffer; the device opened in %d ms)\n", got.freq, got.samples, (int)(SDL_GetTicks64() - opening));
            }
            else {   /* (another device still open, or none to be had: tried again next frame, said once) */
                static int said_;
                if (!said_++) colo_log("launcher: no title music: %s\n", SDL_GetError());
                SDL_QuitSubSystem(SDL_INIT_AUDIO);
            }
        }
    }
    pthread_mutex_unlock(&tm.mu);
}

/* the reader joined (a render stops at its next note), the device closed, the song freed */
static void title_music_free(void)
{
    if (tm_job.on) {
        __atomic_store_n(&title_juke_quit, 1, __ATOMIC_RELEASE);
        pthread_join(tm_job.thread, NULL);
        tm_job.on = 0;
        __atomic_store_n(&title_juke_quit, 0, __ATOMIC_RELEASE);
    }
    title_music_yield();
    free(tm_song.head.pcm); free(tm_song.full.pcm);
    memset(&tm_song, 0, sizeof tm_song);
    tm.pos = 0;
}
