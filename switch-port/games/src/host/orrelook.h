/* Switch only. The Orre Launcher's look as numbers, for the screens the games draw themselves (the in-game Settings, Quit,
 * save list, Exp All, Game Corner, notices, the performance panel, the warp menu, the shader and loading screens): one
 * place, so the games' screens and the launcher stay one look.
 *
 * The colours, sizes and places are the launcher's (launcher/src/host/ui/skin.h NUI_*, widgets.h UI_LIST_*, launcher.c
 * font_size): games/tests/panels/run.sh checks that they still agree, so a change there shows up here. Places are in the
 * launcher's 1280 x 720; a screen of another size scales them (orrepanel.h OrreScreen). Plain C and C++, no other header. */
#ifndef ORRELOOK_H
#define ORRELOOK_H

/* ---- colours (0xRRGGBB) */
#define ORRE_GOLD 0xd6b26aU         /* NUI_GOLD: the one accent, the chosen thing's line */
#define ORRE_GOLD_LIGHT 0xe9cd8eU   /* NUI_GOLD_LIGHT: a note that wants to be read */
#define ORRE_WHITE 0xffffffU        /* the chosen row, a title */
#define ORRE_GREY 0xb4b4b8U         /* NUI_GREY: a row not chosen */
#define ORRE_DIM 0x8a8a90U          /* NUI_DIM: a number, a second line, the caption */
#define ORRE_OFF 0x6c6c72U          /* a row that can't be used (ui_list_row_draw's off) */
#define ORRE_LINE 0x4a4a50U         /* the thin line under each row (skin->line) */
#define ORRE_HELP 0xb9b9beU         /* what the chosen row does, under the list */
#define ORRE_HINT_WORD 0xe4e4e8U    /* a word in the foot line */
#define ORRE_KEY_FACE 0xf2f2f4U     /* a button's face in the foot line (skin->barink: white, as the Switch draws them) */
#define ORRE_KEY_INK 0x16161aU      /* its letter (skin->bar) */
#define ORRE_BLACK 0x000000U

/* ---- the veil over the game: nui_backdrop(0)'s even black (120) over the launcher's own quieting veil (105) of its 3D
 * place, 1 - (1 - 105/255)(1 - 120/255) = 0.69, as one black over the game's picture */
#define ORRE_VEIL 0x000000B0U       /* 0xRRGGBBAA, GXPC_GamePanel's dim */
#define ORRE_DIALOG_ALPHA 225       /* ui_dialog_draw's black over the page */

/* ---- type: the launcher's fonts (launcher.c font_size, Inter SemiBold at its pixel height) */
#define ORRE_F_TINY 14.0f
#define ORRE_F_SMALL 16.0f
#define ORRE_F_BODY 18.0f
#define ORRE_F_LABEL 21.0f
#define ORRE_F_H2 27.0f
#define ORRE_F_PLAY 34.0f
#define ORRE_F_H1 46.0f

/* ---- places, in 1280 x 720 */
#define ORRE_W 1280.0f
#define ORRE_H 720.0f
#define ORRE_HINT_MID 690.0f        /* NUI_HINT_MID: the foot line's middle */
#define ORRE_HINT_X 54.0f           /* NUI_HINT_X: where it starts */
#define ORRE_KEY_H 24.0f            /* NUI_BTN: every button drawn is this high */
#define ORRE_FOCUS_LINE 2.0f        /* NUI_FOCUS_LINE: the gold line's height */
#define ORRE_LIST_X 84.0f           /* the Settings page's list (home.h nui_settings: ui_list = {0, 84, 1112, 116, 52}) */
#define ORRE_LIST_W 1112.0f
#define ORRE_LIST_Y 116.0f
#define ORRE_LIST_ROW 52.0f
#define ORRE_LIST_ROWS 8
#define ORRE_CAPTION_MID 30.0f      /* the small line at the top ("Settings  ·  1 / 3") */
#define ORRE_TITLE_MID 78.0f        /* the page's name under it, F_H1 */
#define ORRE_WHERE_Y 540.0f         /* under the list: the chosen row's group, white */
#define ORRE_HELP_Y 566.0f          /* and what it does, wrapped */
#define ORRE_TOP_SHADE 64.0f        /* nui_backdrop's shade under the top line, black 150 to 0 */
#define ORRE_FOOT_SHADE 84.0f       /* nui_foot_shade: 636 to 720, black 0 to 235 */

/* ---- motion: a page comes up out of the dark in 0.2 s (home.h nui_fade, an ease out), and goes in 0.15 s */
#define ORRE_FADE_IN_MS 200
#define ORRE_FADE_OUT_MS 150

#endif
