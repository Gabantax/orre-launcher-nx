#!/bin/sh
# The playing clocks' rules (horizon.c, cut out of it) against a stood-in clock service: sh clocks.sh   (gcc, python3)
set -e
H=$(cd "$(dirname "$0")" && pwd); O=$(mktemp -d); trap 'rm -rf "$O"' EXIT
python3 - "$H/../../src/host/horizon.c" "$O/cut.h" <<'PY'
import sys
s = open(sys.argv[1], encoding='utf-8').read()
def cut(a, b): i = s.index(a); return s[i:s.index(b, i)]
open(sys.argv[2], 'w').write(cut('static volatile int tap_now;', '/* -----') + cut('enum { CK_OFF', 'static int ck_parse') + cut('static int clk_ok = -1;', 'static int clk_open(void)') + cut('static int ck_play = -1', 'static int ck_load = -1')
    + cut('static u32 stock_cpu(void)', 'static void ck_set(') + 'static int ck_bg = CK_CPU;\n' + cut('static void bg_cpu(int on)\n{', 'static void port_boost_bg_locked'))
PY
cat > "$O/t.c" <<'C'
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
typedef uint32_t u32;
typedef int Mutex, ClkrstSession, PcvModuleId, Result;
enum { PcvModuleId_CpuBus, PcvModuleId_GPU, PcvModuleId_EMC };
#define mutexLock(m) (void)(m)
#define mutexUnlock(m) (void)(m)
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)
#define colo_log(...) (void)0
static u32 rate[3] = {1020000000, 307200000, 1331200000};
static int docked, bad, open_, most;   /* open_: sessions and services held now */
static void held(int d) { open_ += d; if (open_ > most) most = open_; }
static int clkrstInitialize(void) { held(1); return 0; }
static void clkrstExit(void) { held(-1); }
static int clkrstOpenSession(ClkrstSession* s, int m, int n) { (void)n; *s = m; held(1); return 0; }
static void clkrstCloseSession(ClkrstSession* s) { (void)s; held(-1); }
static int clkrstSetClockRate(ClkrstSession* s, u32 hz) { rate[*s] = hz; return 0; }
static int clkrstGetClockRate(ClkrstSession* s, u32* hz) { *hz = rate[*s]; return 0; }
static int console_docked(void) { return docked; }
#include "cut.h"
#define IS(mhz10, what) do { ck_play_apply(); if (rate[1] != (mhz10) * 100000u) { printf("FAIL %s: %.1f MHz\n", what, rate[1] / 1e6); bad = 1; } } while (0)
int main(void)
{
    ck_play = CK_GPU; clk_ok = 1;
    IS(3840, "handheld");
    tap_now = 1; IS(7680, "Frame Tap on");
    rate[1] = 460800000; IS(7680, "set back by the system, Frame Tap on");
    tap_now = 0; IS(3840, "Frame Tap off again");
    docked = 1; IS(7680, "docked");
    docked = 0; rate[1] = 307200000; IS(3840, "out of the dock");
    rate[1] = 460800000; IS(4608, "a higher clock of the player's own stays");
    for (int i = 0; i < 300; i++) { rate[1] = 307200000; ck_play_apply(); }
    IS(3072, "set back again and again: left alone");
    tap_now = 1; IS(7680, "...but Frame Tap is a new start");
    shbg_on = 1; bg_cpu(1); IS(3840, "the shaders loading, Frame Tap on");
    if (rate[0] != 1785000000) { puts("FAIL CPU while loading"); bad = 1; }
    shbg_on = 0; bg_cpu(0); IS(7680, "loaded");
    if (rate[0] != 1020000000) { puts("FAIL CPU after loading"); bad = 1; }
    tap_now = 0; shbg_on = 1; bg_cpu(1); IS(3840, "loading, handheld"); shbg_on = 0; bg_cpu(0); IS(3840, "loaded, handheld");
    ck_play_exit(); if (rate[1] != 307200000) { puts("FAIL exit"); bad = 1; }
    ck_play = CK_OFF; play_raised = 0; IS(3072, "off: the console's own");
    tap_now = 1; IS(7680, "off, Frame Tap on"); tap_now = 0; IS(3072, "off, Frame Tap gone");
    if (rate[2] != 1331200000) { puts("FAIL memory"); bad = 1; }
    if (open_ || most != 2) { printf("FAIL sessions: %d left open, %d at once\n", open_, most); bad = 1; }
    puts(bad ? "clocks: FAILED" : "clocks: PASS");
    return bad;
}
C
${CC:-cc} -std=gnu11 -Wall -Wno-unused-function -Wno-unused-const-variable -I"$O" -o "$O/t" "$O/t.c" && "$O/t"
