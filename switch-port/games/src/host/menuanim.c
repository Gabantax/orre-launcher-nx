/* (decomp patches 9984-switch-menu-anim-speed and XD's 9991-switch-menu-anim-speed) The menus' animations faster than the
 * game plays them (user, 2026-12-26: the animation stays, but a chosen entry's menu should come in at once). The time
 * between two menus is the game's own, not loading: a window slides out to its end before the next one is opened, the
 * screen fades to black and back in 0.3-0.5 s each and is waited for, the picture behind the menu darkens in a third
 * of a second (Colosseum's bag took 33 frames to open; with its files unpacked three times as fast it took 34).
 *
 * The game's menuDaemon calls colo_menu_anim_frame once a frame, saying whether a menu is on the screen: a menu floor
 * (kind 5 or 6: bag, party, PC, summary) or the frozen picture behind a menu. Then a window that opens or closes takes
 * colo_menu_anim_steps steps of its animation instead of one, and fades run colo_menu_anim_tenths / 10 times as fast.
 * An open window's own animations (the cursor's blinking) stay as they are, and so does everything in a battle, in the
 * field and between places. COLO_MENU_ANIM: how many times as fast (2.5; 1: the game's; at most 8). The Settings row
 * "Original menu speed" (host/settings.c) changes it while the game runs. */
#include "colo.h"
#include <stdlib.h>

#if COLO_XD
extern int colo_gsthread_entry_running(gptr entry);
static int in_battle(void) { return colo_gsthread_entry_running(0x801EEFC4u); }   /* fightMain: the battle's GS thread */
#else
extern u8 fightIsBattleActive(void);
static int in_battle(void) { return fightIsBattleActive() != 0; }
#endif

static int tenths = 10, steps = 1, left, shown, set;   /* set: the setting in tenths, 0: not read yet */
extern s8 fadeCheck(u8 wait);
static int moving, moved;   /* a window opens or closes: in this frame so far, in the last one */

int colo_menu_anim_setting(const char* e)   /* the setting in tenths */
{
    const double v = e && *e ? atof(e) : 2.5;
    return v >= 1.0 && v <= 8.0 ? (int)(v * 10 + 0.5) : v > 8.0 ? 80 : 10;
}

static int setting(void) { return set ? set : (set = colo_menu_anim_setting(getenv("COLO_MENU_ANIM"))); }
int colo_menu_anim_original(void) { return setting() == 10; }
void colo_menu_anim_original_set(int on)
{
    const int own = colo_menu_anim_setting(getenv("COLO_MENU_ANIM"));   /* (off: a speed of the player's own, else 2.5) */
    set = on ? 10 : own > 10 ? own : colo_menu_anim_setting(NULL);
}

/* menu: 2: a menu floor, or one asked for; 1: the frozen picture; busy: the floor is being changed or loaded. Back from
 * a menu floor the room loads and fades in: that still belongs to the menu, until neither goes on for a few frames (the
 * fade starts a little after the load), at most ROOM_MOST. */
#define ROOM_FRAMES 12
#define ROOM_MOST 240
static int back_to_room(int menu, int busy)
{
    static int left_over, most;
    if (menu == 2) { left_over = ROOM_FRAMES; most = ROOM_MOST; return 1; }
    if (menu || !left_over) return menu;
    if (busy) left_over = ROOM_FRAMES; else left_over--;
    if (--most <= 0) left_over = 0;
    return left_over > 0;
}

void colo_menu_anim_frame(s32 menu, s32 busy)
{
    menu = back_to_room(menu, busy || fadeCheck(0));
    shown = menu && !in_battle();
    moved = moving; moving = 0;
    tenths = shown ? setting() : 10;
    if (tenths == 10) { steps = 1; left = 0; return; }
    left += tenths;   /* (whole steps: 2.5 times as fast is 2, 3, 2, 3) */
    steps = left / 10;
    left %= 10;
}

/* phase: menuDaemon's of the window (0, 1: opening, 2: open, 3: closing); an open one whose own sequence still runs
 * is asked for as opening (both games' field menu counts as open at once and slides in after that) */
s32 colo_menu_anim_steps(s32 phase)
{
    if (phase == 2) return 1;
    moving = 1;
    return steps;
}
s32 colo_menu_anim_tenths(void) { return tenths; }
/* a menu is on the screen, outside a battle: horizon.c gives its files more of a frame */
int colo_menu_anim_shown(void) { return shown; }
/* and none of its windows opens or closes, nor does the screen fade: a long frame doesn't show */
int colo_menu_anim_still(void)
{
    return shown && !moving && !moved && !fadeCheck(0);
}
