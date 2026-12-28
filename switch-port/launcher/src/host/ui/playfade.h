/* Play's fade (Switch launcher). why: Play ended the loop at once: the picture was cut (video_down took the window), the
 * title music cut with it (title_music_free closes its device without a fade), and the launcher then did its leaving work
 * on a black screen (hero paint ~2.5 s, the save backup, the env file) before the Homebrew loader could start the game.
 * Now Play starts a fade instead: PF_S seconds, the picture down to black over the page (drawn each frame, buttons
 * waiting as during the game switch) and every sound the launcher plays (title music, Jukebox, cries, menu sounds) down to
 * silence with it, sample by sample in the audio callbacks from the same clock, so the device closes on silence (no
 * click). Meanwhile a worker (core 2, below the audio) makes the save backup and the hero paint (heropaintkeep.h) that
 * the leaving would have made after the cut. The loop ends once a whole black frame was shown and the sound is silent.
 *
 * What can't be overlapped: the game's NRO is another process. envSetNextLoad only takes effect when this one has
 * exited, the loader then reads the NRO and starts it fresh; no memory, GPU object or open file carries over, and the
 * SD card's file system keeps no cache between processes that a read ahead here could warm.
 *
 * The timeline goes into the log in ms since the console's start (armGetSystemTick, one clock for every process): the
 * game's log has "start: ... first picture at boot+..." (host/bottleneck.c), so Play -> first game picture is one
 * subtraction. COLO_PLAY_FADE=0 in ORRE_DIR/launcher-env.txt: the old cut (and the hero paint made every time), with the
 * same timeline lines, for an A/B. */
#pragma once
#include <stdint.h>
#ifndef __SWITCH__
/* (the PC tests' cut of launcher.c: only the Jukebox's callback reaches here; no fade off the Switch) */
static void pf_audio(int16_t* out, int frames, int rate) { (void)out; (void)frames; (void)rate; }
#else
#include <pthread.h>
#include <switch.h>
#include "heropaintkeep.h"

#define PF_S 0.65          /* the fade's length */
#define PF_SILENCE_S 0.30  /* at most this much longer for the audio to report silence (a device that stopped calling) */

static struct {
    int knob;              /* COLO_PLAY_FADE: -1 not read, 1 the fade, 0 the old cut */
    int on;                /* the fade runs (Play was pressed) */
    int black_shown;       /* a frame drawn all black */
    int timing;            /* Play was pressed: the leaving's steps are logged */
    u64 t0, step;          /* Play's tick; the last step's */
    pthread_t worker;
    int worker_on, worker_done;   /* (done: atomic) */
    int backups, backups_made;   /* the worker's backup_saves answer; whether it ran */
    int paint, paint_made; /* the worker's hero paint answer; whether it is there */
    char paint_path[340];
} pf = {.knob = -1};
static u64 pf_audio_t0;    /* (atomic) Play's tick for the audio callbacks, 0: no fade */
static u64 pf_cb_tick;     /* (atomic) the last callback's tick */
static int pf_silent;      /* (atomic) a callback's whole buffer came out at gain 0 */

static int pf_enabled(void)
{
    if (pf.knob < 0) { const char* e = getenv("COLO_PLAY_FADE"); pf.knob = !(e && e[0] == '0'); }
    return pf.knob;
}
static unsigned long long pf_boot_ms(u64 tick) { return (unsigned long long)(armTicksToNs(tick) / 1000000); }
static double pf_since(u64 tick) { return armTicksToNs(armGetSystemTick() - tick) / 1e9; }
static float pf_ease(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
/* the sound's gain s seconds after Play: the picture's curve, squared (the ear hears loudness, not amplitude: the music
 * is at a quarter in the fade's middle, where the picture is half dark, so both seem to go down together) */
static float pf_gain(double s) { const float k = 1 - pf_ease((float)(s / PF_S)); return k * k; }

/* In each audio callback, last: the buffer faded from the gain at its start to the gain at its end */
static void pf_audio(int16_t* out, int frames, int rate)
{
    const u64 t0 = __atomic_load_n(&pf_audio_t0, __ATOMIC_ACQUIRE);
    if (!t0 || frames <= 0 || rate <= 0) return;
    const u64 now = armGetSystemTick();
    const double s = armTicksToNs(now - t0) / 1e9;
    const float g0 = pf_gain(s), g1 = pf_gain(s + (double)frames / rate);
    for (int i = 0; i < frames; i++) {
        const float g = g0 + (g1 - g0) * ((float)i / frames);
        out[i * 2] = (int16_t)(out[i * 2] * g);
        out[i * 2 + 1] = (int16_t)(out[i * 2 + 1] * g);
    }
    __atomic_store_n(&pf_cb_tick, now, __ATOMIC_RELEASE);
    if (g0 <= 0) __atomic_store_n(&pf_silent, 1, __ATOMIC_RELEASE);
}

/* one step of the leaving, in the log: its time and the time since Play */
static void pf_step(const char* what)
{
    if (!pf.timing) return;
    const u64 now = armGetSystemTick();
    colo_log("launcher: play: %s in %llu ms (boot+%llu ms, %llu ms after Play)\n", what, pf_boot_ms(now - pf.step), pf_boot_ms(now),
             pf_boot_ms(now - pf.t0));
    pf.step = now;
}

/* why: the screen's teardown after Play took 1093 ms on the console (2026-12-22): each of its parts that takes 10 ms or
 * more in the log ("screen part: ..."), to find which. pf_part(NULL) starts the clock. Only after a Play. */
static void pf_part(const char* what)
{
    static u64 t;
    const u64 now = armGetSystemTick();
    if (what && pf.timing && armTicksToNs(now - t) >= 10000000ull)
        colo_log("launcher: play: screen part: %s %llu ms\n", what, pf_boot_ms(now - t));
    t = now;
}

/* why: right before the launcher's last teardown (the game next, or back to the Homebrew Menu): gldk's lean exit
 * (gldk_draw.cpp shutdown, SMS_GX_DK_EXIT_LEAN) leaves the buffers' memory blocks to the device's end instead of 558 ms of
 * one-by-one frees (console 2026-12-22). Only here: a dock change's teardown makes the device again.
 * Off by default since 2026-12-23: with it every Play crashed hbloader right after the launcher (2001-0106, kernel
 * InvalidCurrentMemory, while it swaps the launcher's NRO for the game's), the games started fine from the Homebrew Menu;
 * the last working hand-over (2026-12-22, run4) had no lean exit. COLO_EXIT_LEAN=1 in launcher-env.txt: lean again. */
static void pf_exit_lean(void)
{
    const char* e = getenv("COLO_EXIT_LEAN");
    setenv("SMS_GX_DK_EXIT_LEAN", e && e[0] == '1' ? "1" : "0", 1);
}
/* after the last teardown: heap memory still mapped for the GPU or uncached (the next NRO, the game, maps its code over
 * heap pages: a page left device-mapped broke its start once, with Mesa; deko3d's blocks not freed leave pages uncached).
 * Borrowed / IPC-mapped pages are the services' transfer memory (still open here, given back when libnx ends after
 * main): told apart, not a risk (console 2026-12-23: ~31 MiB of them, the games started). Logged either way. */
static void pf_heap_check(void)
{
    u64 lo = 0, size = 0, at[4] = {0};
    if (R_FAILED(svcGetInfo(&lo, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0)) ||
        R_FAILED(svcGetInfo(&size, InfoType_HeapRegionSize, CUR_PROCESS_HANDLE, 0))) return;
    for (u64 a = lo; a < lo + size;) {
        MemoryInfo mi; u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, a)) || !mi.size) break;
        const u64 end = mi.addr + mi.size, n = (end < lo + size ? end : lo + size) - (mi.addr > a ? mi.addr : a);
        for (int b = 0; b < 4; b++) if (mi.attr & (1u << b)) at[b] += n;   /* (borrowed, IPC, device-mapped, uncached) */
        a = end;
    }
    colo_log("launcher: heap after the teardown: %llu KiB mapped for the GPU, %llu KiB uncached%s (services' memory: %llu KiB "
             "borrowed, %llu KiB IPC)\n", (unsigned long long)(at[2] >> 10), (unsigned long long)(at[3] >> 10),
             at[2] | at[3] ? " (the game's start may fail: check COLO_EXIT_LEAN)" : "",
             (unsigned long long)(at[0] >> 10), (unsigned long long)(at[1] >> 10));
}

/* the worker: what the leaving needs and doesn't depend on the picture (the page waits, nothing changes these) */
static void* pf_work(void* arg)
{
    (void)arg;
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);   /* (beside the audio, below it: audiothread.h has it at 0x28) */
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x31);
    u64 t = armGetSystemTick();
    if (auto_backups) {
        pf.backups = backup_saves("before-play");
        pf.backups_made = 1;
        colo_log("launcher: play: the save backup (%d files) in %llu ms, behind the fade\n", pf.backups, pf_boot_ms(armGetSystemTick() - t));
        t = armGetSystemTick();
    }
    else card_recover(SAVES);
    pf.paint = hero_paint_keep(pf.paint_path);
    pf.paint_made = 1;
    colo_log("launcher: play: the hero paint in %llu ms, behind the fade\n", pf_boot_ms(armGetSystemTick() - t));
    shadow_animations();   /* (launcher.c: once, when its rows are on) */
    __atomic_store_n(&pf.worker_done, 1, __ATOMIC_RELEASE);
    return NULL;
}

/* play()'s end: the fade begins (or, COLO_PLAY_FADE=0, the loop ends at once as before) */
static void pf_begin(void)
{
    if (pf.on || result >= 0) return;   /* (a fade already running) */
    pf.t0 = pf.step = armGetSystemTick();
    pf.timing = 1;
    if (!pf_enabled()) {
        colo_log("launcher: play: Play at boot+%llu ms, no fade (COLO_PLAY_FADE=0)\n", pf_boot_ms(pf.t0));
        result = 1;
        return;
    }
    pf.on = 1;
    __atomic_store_n(&pf_audio_t0, pf.t0, __ATOMIC_RELEASE);
    snprintf(pf.paint_path, sizeof pf.paint_path, "%s", gpath("/cache/hero-paint.bin"));
    mkdir(gpath("/cache"), 0755);
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 1024 * 1024);
    pf.worker_on = pthread_create(&pf.worker, &a, pf_work, NULL) == 0;
    pthread_attr_destroy(&a);
    colo_log("launcher: play: Play at boot+%llu ms, fading out over %d ms (backup and hero paint %s)\n", pf_boot_ms(pf.t0),
             (int)(PF_S * 1000), pf.worker_on ? "behind it" : "after it: no worker");
}
static int pf_busy(void) { return pf.on; }

/* in draw(), over everything: how far down the picture is */
static void pf_draw(void)
{
    if (!pf.on) return;
    const float b = pf_ease((float)(pf_since(pf.t0) / PF_S));
    if (b >= 1) pf.black_shown = 1;
    fill(0, 0, 1280, 720, 0x000000, (int)(255 * b + 0.5f));
}

/* each loop turn before the draw: 1 once the fade is over (a black frame shown, the sound silent) */
static int pf_tick(void)
{
    if (!pf.on) return 0;
    const double s = pf_since(pf.t0);
    if (s < PF_S || !pf.black_shown) return 0;
    const u64 cb = __atomic_load_n(&pf_cb_tick, __ATOMIC_ACQUIRE);
    const int quiet = __atomic_load_n(&pf_silent, __ATOMIC_ACQUIRE) || !cb || pf_since(cb) > 0.1;   /* (no device calling: nothing to hear) */
    if (!quiet && s < PF_S + PF_SILENCE_S) return 0;
    colo_log("launcher: play: faded out at boot+%llu ms (%d ms after Play, sound %s, worker %s)\n", pf_boot_ms(armGetSystemTick()), (int)(s * 1000),
             quiet ? "silent" : "not silent yet: closed anyway", !pf.worker_on ? "none" : __atomic_load_n(&pf.worker_done, __ATOMIC_ACQUIRE) ? "done" : "still running");
    pf.step = armGetSystemTick();
    return 1;
}

/* launcher_stop_workers: the worker joined (what it still does is waited for here, on the black screen) */
static void pf_stop(void)
{
    if (!pf.worker_on) return;
    const u64 t = armGetSystemTick();
    const int done = __atomic_load_n(&pf.worker_done, __ATOMIC_ACQUIRE);
    pthread_join(pf.worker, NULL);
    pf.worker_on = 0;
    if (!done) colo_log("launcher: play: waited %llu ms for the worker\n", pf_boot_ms(armGetSystemTick() - t));
}

/* the leaving's backup: 1 when the worker made it (its answer in *n) */
static int pf_backups_taken(int* n) { if (!pf.backups_made) return 0; *n = pf.backups; return 1; }

/* env_save's hero paint: the worker's, else made (kept when nothing changed; COLO_PLAY_FADE=0: made every time) */
static int hero_paint_for_play(const char* path)
{
    if (pf.paint_made && !strcmp(path, pf.paint_path)) return pf.paint;
    return pf_enabled() ? hero_paint_keep(path) : hero_paint_make(path);
}
#endif
