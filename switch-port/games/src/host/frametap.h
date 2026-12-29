/* What size to output and draw for: 1080p (and the game at 2x) when the console is docked, or when Switch Frame Tap is running
 * (github.com/TomasUribe/switch-frame-tap, a sysmodule): it streams the picture a game outputs in the size
 * the game outputs it, so a game that outputs 1080p in handheld streams 1080p. COLO_OUTPUT=720 or 1080 (the launcher's Output size
 * row) decides it either way. Used by the games (horizon.c) and the Orre Launcher (orre/main.c), which then open at that size. */
#pragma once
#include <stdlib.h>
#include <string.h>
#include <switch.h>

/* Whether a viewer is connected: Frame Tap's own service "sftap" (its overlay reads it the same way): command 0 gives a 64-byte status,
 * state 0 starting, 1 off, 2 waiting for a viewer, 3 waiting for a game, 4 streaming, 5 wedged, 6 not armed. A viewer is there in
 * 3 and 4. (Its sysmodule and its memory helper run all the time or stay after a viewer left, so a process doesn't say.) Asked once a second. */
extern void colo_log(const char* fmt, ...);
typedef struct { u32 version, state, enabled, width, height, fps_x10, game_fps_x10, sessions, shot_enabled, shots, shot_fails, reserved; u64 app_tid; u32 app_excluded, reserved3; } ColoSftapStatus;
static inline int colo_frame_tap_state(void)   /* (-1: not there, or the row is off) */
{
    const char* off = getenv("COLO_FRAME_TAP");   /* (the launcher's Switch Frame Tap row: off never asks the sysmodule) */
    if (off && !strcmp(off, "0")) return -1;
    static Service srv;
    static int open_;
    static u64 checked_at;
    static int last_state = -2;
    const u64 now = armTicksToNs(armGetSystemTick());
    if (checked_at && now - checked_at < 1000000000ull) return last_state;   /* (the service call isn't free, and this is asked 60 times a second) */
    checked_at = now;
    int state = -1;
    /* (a name nobody registered would make smGetService wait for ever: only when the sysmodule, 0100000000000C20, is running) */
    static int pm_started, pm_ok;
    if (!pm_started) { pm_started = 1; pm_ok = R_SUCCEEDED(pmdmntInitialize()); }
    u64 pid = 0;
    if (pm_ok && R_SUCCEEDED(pmdmntGetProcessId(&pid, 0x0100000000000C20ull))) {
        if (!open_) open_ = R_SUCCEEDED(smGetService(&srv, "sftap"));
        ColoSftapStatus st;
        if (open_ && R_SUCCEEDED(serviceDispatchOut(&srv, 0, st))) {
            state = (int)st.state;
            if (state != last_state) colo_log("frame tap: state %d, %u viewers, %ux%u\n", state, st.sessions, st.width, st.height);
        } else if (open_) {
            serviceClose(&srv);
            open_ = 0;
        }
    }
    if (state != last_state && state < 0) colo_log("frame tap: not there\n");
    last_state = state;
    return state;
}
/* a viewer is there: the game outputs 1080p */
static inline int colo_frame_tap_running(void) { const int s = colo_frame_tap_state(); return s == 3 || s == 4; }
/* it is on, with or without a viewer yet: the GPU's dock clock (the user, 2026-12-29) */
static inline int colo_frame_tap_on(void) { const int s = colo_frame_tap_state(); return s >= 2 && s <= 4; }

static inline int colo_output_1080(void)
{
    const char* o = getenv("COLO_OUTPUT");
    if (o && !strcmp(o, "720")) return 0;
    if (o && !strcmp(o, "1080")) return 1;
    return appletGetOperationMode() == AppletOperationMode_Console || colo_frame_tap_running();
}
