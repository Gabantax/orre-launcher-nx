/* host/menuanim.c: the menus' animation speed. */
#include <stdio.h>
#include <stdlib.h>
static int battle;
unsigned char fightIsBattleActive(void) { return (unsigned char)battle; }
static int fading;
signed char fadeCheck(unsigned char wait) { (void)wait; return (signed char)fading; }
#include "../../src/host/menuanim.c"
static void check(int ok, const char* what) { if (!ok) { printf("FAIL: %s\n", what); exit(1); } }
static int run(int menu, int frames, int phase) { int n = 0; while (frames--) { colo_menu_anim_frame(menu, 0); n += colo_menu_anim_steps(phase); } return n; }
int main(int argc, char** argv)
{
    (void)argv;
    if (argc > 1) {   /* COLO_MENU_ANIM=1 */
        check(run(1, 10, 1) == 10 && colo_menu_anim_tenths() == 10, "1: the game's speed");
        check(colo_menu_anim_original(), "the Settings row says so");
        colo_menu_anim_original_set(0);
        check(!colo_menu_anim_original() && run(1, 10, 1) == 25, "turned off in the game: fast at once, started slow");
        printf("PASS: switched off\n"); return 0;
    }
    check(run(1, 10, 1) == 25, "2.5 steps a frame while a window opens");
    check(run(1, 10, 3) == 25, "and while it closes");
    check(run(1, 10, 2) == 10, "an open window's own animations keep their speed");
    check(colo_menu_anim_tenths() == 25, "fades 2.5 times as fast");
    check(run(0, 10, 1) == 10 && colo_menu_anim_tenths() == 10, "no menu: the game's speed");
    colo_menu_anim_frame(1, 0); check(colo_menu_anim_shown(), "a menu is shown");
    colo_menu_anim_frame(0, 0); check(!colo_menu_anim_shown(), "and not in the field");
    run(1, 2, 2); check(colo_menu_anim_still(), "a menu whose windows stand still");
    fading = 1; check(!colo_menu_anim_still(), "not while the screen fades"); fading = 0;
    run(1, 1, 3); check(!colo_menu_anim_still(), "not while a window closes");
    colo_menu_anim_frame(1, 0); check(!colo_menu_anim_still(), "nor in the frame after");
    colo_menu_anim_frame(1, 0); check(colo_menu_anim_still(), "then it does again");
    /* back from a menu floor: the room loads, a pause, fades in */
    colo_menu_anim_frame(2, 0);
    for (int i = 0; i < 40; i++) colo_menu_anim_frame(0, 1);
    check(colo_menu_anim_tenths() == 25, "the room behind a menu loads at the menu's speed");
    for (int i = 0; i < 5; i++) colo_menu_anim_frame(0, 0);
    fading = 1; for (int i = 0; i < 12; i++) colo_menu_anim_frame(0, 0);
    check(colo_menu_anim_tenths() == 25, "and fades in at it");
    fading = 0; for (int i = 0; i < 12; i++) colo_menu_anim_frame(0, 0);
    check(colo_menu_anim_tenths() == 10, "then the game's speed");
    fading = 1; colo_menu_anim_frame(0, 1); check(colo_menu_anim_tenths() == 10, "a change of place keeps the game's speed"); fading = 0;
    colo_menu_anim_frame(2, 0); for (int i = 0; i < 300; i++) colo_menu_anim_frame(0, 1);
    check(colo_menu_anim_tenths() == 10, "not for ever");
    /* the Settings row, while a menu is open */
    check(!colo_menu_anim_original(), "not the original speed by default");
    colo_menu_anim_original_set(1); run(1, 1, 1);
    check(colo_menu_anim_original() && run(1, 10, 1) == 10 && colo_menu_anim_tenths() == 10, "original menu speed");
    check(colo_menu_anim_shown(), "the menu's files still get their time");
    colo_menu_anim_original_set(0); left = 0;
    check(run(1, 10, 1) == 25 && colo_menu_anim_tenths() == 25, "and fast again");
    setenv("COLO_MENU_ANIM", "4", 1);
    colo_menu_anim_original_set(1); colo_menu_anim_original_set(0); left = 0;
    check(run(1, 10, 1) == 40, "a speed of the player's own comes back");
    unsetenv("COLO_MENU_ANIM"); colo_menu_anim_original_set(0); left = 0;
    battle = 1;
    colo_menu_anim_frame(1, 0); check(!colo_menu_anim_shown(), "nor in a battle");
    check(run(1, 10, 1) == 10 && colo_menu_anim_tenths() == 10, "a battle's menus: the game's speed");
    check(colo_menu_anim_setting("3") == 30 && colo_menu_anim_setting("") == 25 && colo_menu_anim_setting("0") == 10 &&
          colo_menu_anim_setting("x") == 10 && colo_menu_anim_setting("99") == 80, "the setting");
    printf("PASS: menu animation speed\n");
    return 0;
}
