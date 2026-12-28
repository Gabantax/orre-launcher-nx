/* (port patch 201) Colosseum on the Switch at 16:9: the summary, the PC and the PC box laid out on an
 * 848-wide screen, as a community widescreen patch for the disc lays out the game's 2D (its numbers, in
 * host/ws848.h, made by games/ws848_table.py; none of its code).
 *
 * The patch makes all 2D 848 columns wide: the sprite camera's x scale lbl_80478B10 is 640/848 (spriteSetEnv makes
 * its camera 848/480 wide, which the renderer shows across the whole 16:9 frame), and the menu items, the windows'
 * slide targets and the full-screen sprites get 16:9 places and widths (the party menu's own are left out: it stays
 * 4:3). Here that holds only while one of those three screens is open (user, 2026-12-23: the rest, the title, menus,
 * battle and the world map, stays as the port drew it). Their first window's opening writes every one of the
 * patch's values (before the window makes its sprites from them). They go back when the last of the screens' windows
 * is closed (windowClose), so nothing that opens after it reads them; the camera's scale goes back once that window
 * has gone from the list (the sprite camera, set up for every 2D pass, looks), so the closing screen keeps its shape.
 * A value that is not what the 4:3 game has (another fix changed it) is left alone.
 *
 * COLO_WIDESCREEN_848=0: off. Only at a wide frame (COLO_WIDESCREEN). */
#include "colo.h"
#if defined(__SWITCH__) && !COLO_XD
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ws848.h"

/* the screens' windows: the summary's pages, a Shadow Pokemon's info page (0x55) and the page to learn a move (0x56)
 * among them; the PC's backdrop (0x18, opened with its menu, "Which would you like to
 * access?", and open under the box too); the PC box; the P*DA (0x71: its frame, open under its menu, the Snag List, the
 * Strategy Memo and the e-mail); the world map (0xbd: its picture and markers as ws848_table.py's MAP_* say) */
static const u32 kScreens[] = {0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x18, 0x90, 0x8f, 0x71, 0xbd};

static int s_tab, s_cam, s_seen;   /* the layout's values written; the camera's scale written; a screen's window found open since */

static int enabled(void)
{
    static int e = -1;
    if (e < 0) {
        float a = 0, b = 0;   /* (as host/widescreen.c's widened()) */
        const char* w = getenv("COLO_WIDESCREEN");
        const char* o = getenv("COLO_WIDESCREEN_848");
        e = w && (!strcmp(w, "auto") || (sscanf(w, "%f:%f", &a, &b) == 2 && b > 0 && a / b > 4.0f / 3.0f + 0.01f))
            && !(o && !strcmp(o, "0"));
    }
    return e;
}

static int screen_window(u32 id)
{
    for (u32 i = 0; i < sizeof kScreens / sizeof kScreens[0]; i++)
        if (kScreens[i] == id) return 1;
    return 0;
}

/* Whether a screen's window is in the game's window list (lbl_80404ACC's, +0xC; a window: id +4, being closed +0xA,
 * next +0x10); `staying`: those being closed don't count. */
static int screen_open(int staying)
{
    for (gptr w = rd32(0x80404ACCu + 0xC); w; w = rd32(w + 0x10))
        if (screen_window(rd32(w + 4)) && !(staying && rd8(w + 0xA))) return 1;
    return 0;
}

#define CAMERA(a) ((a) == 0x80478B10u || (a) == 0x80478B12u)   /* lbl_80478B10, the 2D x scale */

/* The summary's prompts (window 0x53): the B button's picture stands 28 columns before its word, whose item is as wide as
 * "Back". A longer word is drawn about the same middle, so it ran over the button (user, 2026-12-28, "Zurück"): the button
 * goes left by half of what the word is wider. From the word's own place, at 4:3 and 16:9. */
#define PROMPT_B     0x802F0D34u   /* menu item 261: +2 x */
#define PROMPT_BACK  0x802F8D2Cu   /* menu item 1431: +2 x, +6 width */
#define MSG_BACK     0x1B5Eu
extern u32 GSmsgGetRect(u32 key);
static void place_back_button(void)
{
    const s32 word = (s32)(GSmsgGetRect(MSG_BACK) >> 16), room = (s16)rd16(PROMPT_BACK + 6);
    const s32 over = word > room ? (word - room + 1) / 2 : 0;
    wr16(PROMPT_B + 2, (u16)((s16)rd16(PROMPT_BACK + 2) - 28 - over));
}

/* writes the camera's scale (camera) or everything else: the 16:9 values (on) or the game's */
static void set(int camera, int on)
{
    int* const state = camera ? &s_cam : &s_tab;
    if (*state == on) return;
    *state = on;
    if (!camera) wr16(PROMPT_B + 2, on ? 527 : 735);   /* (place_back_button's: the value the table knows) */
    int skipped = 0;
    for (int i = 0; i < WS848_ROWS; i++) {
        if (CAMERA(kWs848[i].addr) != camera) continue;
        const u16 from = on ? kWs848[i].was : kWs848[i].now, to = on ? kWs848[i].now : kWs848[i].was;
        if (rd16(kWs848[i].addr) == from) wr16(kWs848[i].addr, to);
        else skipped++;
    }
    colo_log("widescreen: 848 %s %s (%d values not the game's, left)\n", camera ? "camera" : "layout", on ? "on" : "off", skipped);
}

/* host/test.c's windowOpen wrap: before the window makes its sprites */
void colo_ws848_window_open(u32 id)
{
    if (enabled() && screen_window(id)) {
        if (!s_cam || !screen_open(1)) s_seen = 0;   /* (this one is not in the list yet) */
        set(0, 1);
        set(1, 1);
    }
    if (id == 0x53) place_back_button();
}

/* A screen's last window closing: the layout's values go back at once. Whatever opens next (the party menu coming
 * back from the summary, the field menu after the PC) reads the game's own; waiting until the window had gone, the
 * party menu's Exit slid to the 16:9 place and the field menu's added buttons (host/saveanywhere.c: copies of ITEMS,
 * made at its first opening) were made off the screen (console, 2026-12-23). A close marks the window and those it is
 * the parent of, so any close is looked at. The camera stays until the window has gone. */
extern s32 __real_windowClose(gptr window, u32 flags);
s32 __wrap_windowClose(gptr window, u32 flags)
{
    const s32 r = __real_windowClose(window, flags);
    if (s_tab && s_seen && !screen_open(1)) set(0, 0);
    return r;
}

/* The Strategy Memo's Pokemon. fn_800492CC draws its picture (the model drawn into a texture, sprite +0x54 columns
 * wide) at lbl_804788CC's offset while the list is shown (modes 1 and 2), so that it stands on the round floor of the
 * 3D room behind. That room is drawn through a 4:3 camera and the renderer shows it across the 16:9 frame, 848/640
 * as wide about the middle (patch 203): a place at column x of 640 is at 424 + (x - 320) * 848/640 of the 848, which
 * is x * 208/640 further right than x. The picture's middle goes there with it. (The community patch adds a fixed
 * 104 in code, for its own widened camera; with it the Pokemon stood right of the floor's middle, and without any
 * left of it: console, 2026-12-23.) Only while the layout is on and the P*DA's word at 0x803A6948 is set, as there. */
extern void __real_fn_800492CC(gptr context, gptr sprite);
void __wrap_fn_800492CC(gptr context, gptr sprite)
{
    const u32 mode = rd32(0x803A6818u + 0x1C);
    const int on = s_tab && sprite && (mode == 1 || mode == 2) && rd32(0x803A6948u) != 0;
    const u16 was = rd16(0x804788CCu);
    if (on) {
        const int middle = (s16)was + (s16)rd16(sprite + 0x54) / 2;
        wr16(0x804788CCu, (u16)((s16)was + (middle * 208 + 320) / 640));
    }
    __real_fn_800492CC(context, sprite);
    if (on) wr16(0x804788CCu, was);
}

extern void __real_spriteSetEnv(void);
void __wrap_spriteSetEnv(void)
{
    if (s_cam) {
        if (screen_open(0)) s_seen = 1;
        else if (s_seen) { set(0, 0); set(1, 0); }   /* (not before the window that turned it on is in the list) */
    }
    __real_spriteSetEnv();
}
#endif
