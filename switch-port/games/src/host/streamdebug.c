/* DEBUG (patch 59b, removable with it): MusyX's streamKill, called when a stream voice is killed. XD then drops
 * its music stream ("--- Drop Stream Voice!! ---", sndStream.cpp) and starts the song again: the music restarted or
 * jumped on the console (2026-11-24), when a new area loaded. The voice dies of its envelope's end (VoiceDone in
 * salBuildCommandList), so something gave it a break (hwBreak) or a key-off (hwKeyOff): those are kept in a ring, and
 * at a kill the ones for that voice are logged with their callers (frame records; resolve with link/game.elf:
 * address - game image start + 0x4020000000; the start is in "horizon: ..., game image <start>-..."). */
#include "colo.h"
#include <stdint.h>

static void callers(uintptr_t ra[5])
{
    uintptr_t fp = (uintptr_t)__builtin_frame_address(0), sp = fp;
    for (int i = 0; i < 5; i++) ra[i] = 0;
    for (int i = 0; i < 5; i++) {
        if (!fp || (fp & 7) || fp < sp || fp > sp + (1u << 20)) break;
        ra[i] = ((const uintptr_t*)fp)[1];
        fp = ((const uintptr_t*)fp)[0];
    }
}

typedef struct { u32 voice, what; u64 tick; uintptr_t ra[5]; } StopRec;
static StopRec ring[128];
static unsigned ring_n;
static void note(u32 voice, u32 what)
{
    StopRec* r = &ring[ring_n++ & 127];
    r->voice = voice; r->what = what; r->tick = colo_time_ticks();
    callers(r->ra);
    /* (the ring's own frame first: skip it, it is this function) */
}

extern void __real_hwBreak(s32 vid);
void __wrap_hwBreak(s32 vid) { note((u32)vid, 1); __real_hwBreak(vid); }
extern void __real_hwKeyOff(u32 v);
void __wrap_hwKeyOff(u32 v) { note(v, 2); __real_hwKeyOff(v); }

/* the envelope's release (salBuildCommandList: a break or key-off flag) and a voice's start (salActivateVoice): kept
 * with the struct's address, the last of them logged at a kill */
typedef struct { uintptr_t ptr; u32 what; u64 tick; uintptr_t ra[5]; } EnvRec;
static EnvRec envring[64];
static unsigned env_n;
static void env_note(gptr p, u32 what)
{
    EnvRec* r = &envring[env_n++ & 63];
    r->ptr = p; r->what = what; r->tick = colo_time_ticks();
    callers(r->ra);
}
extern u32 __real_adsrStartRelease(gptr adsr, u32 rtime);
u32 __wrap_adsrStartRelease(gptr adsr, u32 rtime) { env_note(adsr, 1); return __real_adsrStartRelease(adsr, rtime); }
extern u32 __real_adsrRelease(gptr adsr);
u32 __wrap_adsrRelease(gptr adsr) { env_note(adsr, 2); return __real_adsrRelease(adsr); }
extern void __real_salActivateVoice(gptr dsp_vptr, u32 studio);
void __wrap_salActivateVoice(gptr dsp_vptr, u32 studio) { env_note(dsp_vptr, 3); __real_salActivateVoice(dsp_vptr, studio); }

extern void __real_streamKill(u32 voice);
void __wrap_streamKill(u32 voice)
{
    static int n;
    if (n < 40) {
        n++;
        uintptr_t ra[5];
        callers(ra);
        colo_log("streamKill: voice %u, callers %lx %lx %lx %lx %lx\n", voice, (unsigned long)ra[0], (unsigned long)ra[1],
                 (unsigned long)ra[2], (unsigned long)ra[3], (unsigned long)ra[4]);
        const u64 now = colo_time_ticks();
        for (unsigned i = 0; i < 128; i++) {
            const StopRec* r = &ring[(ring_n + i) & 127];
            if (r->tick && r->voice == voice)
                colo_log("streamKill:  %s %.1f ms before, callers %lx %lx %lx %lx %lx\n", r->what == 1 ? "hwBreak" : "hwKeyOff",
                         (double)(now - r->tick) / 40500.0, (unsigned long)r->ra[0], (unsigned long)r->ra[1],
                         (unsigned long)r->ra[2], (unsigned long)r->ra[3], (unsigned long)r->ra[4]);
        }
        for (unsigned i = 0; i < 64; i++) {
            const EnvRec* r = &envring[(env_n + i) & 63];
            if (r->tick && now - r->tick < 40500 * 300)   /* (the last 300 ms) */
                colo_log("streamKill:  %s %08lx %.1f ms before, callers %lx %lx %lx %lx\n",
                         r->what == 1 ? "adsrStartRelease" : r->what == 2 ? "adsrRelease" : "salActivateVoice",
                         (unsigned long)r->ptr, (double)(now - r->tick) / 40500.0, (unsigned long)r->ra[0],
                         (unsigned long)r->ra[1], (unsigned long)r->ra[2], (unsigned long)r->ra[3]);
        }
    }
    __real_streamKill(voice);
}
