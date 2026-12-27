/* (port patch 206, with decomp patches 9982 and 9983) Colosseum on the Switch: the bag's list shows 10 rows instead of
 * 8 and the shop's buy list 12 instead of 10 (user, 2026-12-23: more items in view, a clean margin kept). The game code
 * draws and scrolls the rows (gs_pokemon_summary.c: BAG_ROWS from y BAG_TOP, 0x95 - 31; menuShop.c: SHOP_ROWS from its
 * window's row items); this makes the frames match, in the menu item table (lbl_802EF0A8, 0x1C bytes an item: y at +4,
 * height at +8): the header, pockets, title, up arrow and the first row 31 higher, the bottom and the down arrow 31
 * lower, the sides, the panel, the list area and its clip area 62 taller. Both frames from y 13 to 478 of 480 (were 44
 * to 447). Only the right column (the list); the description panel, the money and the title on the left stay.
 * Written once, at the game's first window (the shop copies its rows' places from the table before its window opens,
 * lbl_802E4F68); a value that is not the game's (another fix changed it) is left alone. */
#include "colo.h"
#if defined(__SWITCH__) && !COLO_XD

#define ITEMS 0x802EF0A8u
#define UP 31            /* one row (0x1F): the list starts this much higher ... */
#define DOWN 31          /* ... and ends this much lower: 2 rows more (BAG_ROWS 10 in decomp patch 9982) */

/* item, field (+4 y, +8 height), the game's value, the new one */
static const struct { u16 item, field; s16 was, now; } kRows[] = {
    {505, 4, 137, 137 - UP}, {505, 8, 283, 283 + UP + DOWN},   /* the list's dark panel */
    {506, 4, 149, 149 - UP}, {507, 4, 149, 149 - UP}, {508, 4, 149, 149 - UP}, {509, 4, 149, 149 - UP},   /* cursor row */
    {510, 4, 153, 153 - UP}, {510, 8, 240, 240 + UP + DOWN},   /* the list's area (its drawers' origin) */
    {511, 4, 164, 164 - UP}, {511, 8, 219, 219 + UP + DOWN},   /* left side */
    {512, 4, 164, 164 - UP}, {512, 8, 219, 219 + UP + DOWN},   /* right side */
    {513, 4, 383, 383 + DOWN}, {514, 4, 383, 383 + DOWN},     /* bottom */
    {515, 4, 72, 72 - UP}, {516, 4, 72, 72 - UP}, {517, 4, 72, 72 - UP}, {518, 4, 72, 72 - UP},   /* pockets */
    {519, 4, 72, 72 - UP}, {520, 4, 72, 72 - UP}, {523, 4, 72, 72 - UP}, {524, 4, 72, 72 - UP},
    {525, 4, 72, 72 - UP}, {526, 4, 72, 72 - UP}, {527, 4, 72, 72 - UP}, {528, 4, 72, 72 - UP},
    {521, 4, 44, 44 - UP}, {522, 4, 44, 44 - UP},             /* header */
    {529, 4, 413, 413 + DOWN},                                 /* down arrow */
    {530, 4, 115, 115 - UP},                                   /* up arrow */
    {531, 4, 149, 149 - UP},                                   /* cursor ring */
    {532, 4, 50, 50 - UP},                                     /* pocket title */
    {546, 4, 139, 139 - UP}, {546, 8, 269, 269 + UP + DOWN},   /* the list's clip area */
    /* the shop (window 0x60, SHOP_ROWS 12 in decomp patch 9983) */
    {641, 4, 69, 69 - UP}, {641, 8, 351, 351 + UP + DOWN},     /* the list's panel */
    {642, 4, 85, 85 - UP}, {643, 4, 85, 85 - UP}, {644, 4, 85, 85 - UP}, {645, 4, 85, 85 - UP},   /* cursor row */
    {646, 4, 89, 89 - UP}, {646, 8, 302, 302 + UP + DOWN},     /* the list's area */
    {647, 4, 100, 100 - UP}, {647, 8, 283, 283 + UP + DOWN},   /* left side */
    {648, 4, 100, 100 - UP}, {648, 8, 283, 283 + UP + DOWN},   /* right side */
    {649, 4, 383, 383 + DOWN}, {650, 4, 383, 383 + DOWN},     /* bottom */
    {651, 4, 44, 44 - UP}, {652, 4, 44, 44 - UP},             /* header */
    {653, 4, 413, 413 + DOWN},                                 /* down arrow */
    {654, 4, 51, 51 - UP},                                     /* up arrow */
    {655, 4, 85, 85 - UP},                                     /* cursor ring */
    {669, 4, 75, 75 - UP}, {669, 8, 333, 333 + UP + DOWN},     /* the list's clip area */
};

void colo_bag_rows_window_open(u32 id)
{
    static int done;
    (void)id;
    if (done) return;
    done = 1;
    for (unsigned i = 0; i < sizeof kRows / sizeof kRows[0]; i++) {
        const u32 a = ITEMS + kRows[i].item * 0x1Cu + kRows[i].field;
        if ((s16)rd16(a) == kRows[i].was) wr16(a, (u16)kRows[i].now);
    }
}
#endif
