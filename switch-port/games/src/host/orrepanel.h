/* Switch only. The Orre Launcher's look for the screens the games draw themselves (host/orrepanel.c): the pieces the
 * launcher's pages are made of (launcher/src/host/ui/skin.h, widgets.h, home.h), drawn in software into an RGBA picture
 * that the renderer shows over the game (GXPC_GamePanel, or an sms_gx overlay), with the launcher's Inter at its sizes.
 *
 * A screen is laid out in the launcher's 1280 x 720 (orrelook.h): OrreScreen scales that to the picture (u, the smaller
 * of width / 1280 and height / 720) and centres it, so docked 1080p is the same screen, sharper. Every text given is
 * looked up in the menu language (host/i18n.h) unless the function says _raw. The foot line names the game's buttons
 * (A, B, L, R, START ...) and draws the Switch buttons they are on after the player's bindings (orre_button).
 *
 * Plain C, callable from C++ (the sms_gx overlays). Drawing is CPU work: draw a screen when something on it changes,
 * never each frame for an animation the renderer can do (the fade: sms_gx gx_game_panel.cpp). */
#ifndef ORREPANEL_H
#define ORREPANEL_H
#include "orrelook.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { unsigned char* px; int w, h; } OrreCanvas;   /* straight (not premultiplied) RGBA, as panelkit.h's Canvas */
typedef struct { OrreCanvas* c; float u, ox, oy; } OrreScreen; /* 1280 x 720 on the canvas: x -> ox + x * u */
enum { ORRE_LEFT, ORRE_CENTER, ORRE_RIGHT };
enum { ORRE_SE_MOVE, ORRE_SE_OK, ORRE_SE_BACK };   /* the menus' cursor, confirm and back sounds */

/* ---- the picture */
/* c made w x h (its buffer kept when the size is the same) and cleared to transparent; 0: no memory */
int orre_canvas(OrreCanvas* c, int w, int h);
/* orre_canvas with the shades under the top and foot lines drawn (orre_shades: a screen over the game starts so; the
 * shaded picture is kept a size and copied) */
int orre_canvas_shaded(OrreCanvas* c, int w, int h);
/* the launcher's screen on c: u, and the 16:9 area centred */
OrreScreen orre_screen(OrreCanvas* c);
/* the same, with u given (a panel smaller than the screen: u = window height / 720, ox = oy = 0) */
OrreScreen orre_screen_u(OrreCanvas* c, float u);

/* ---- shapes, in the screen's 1280 x 720 */
void orre_fill(const OrreScreen* s, float x, float y, float w, float h, unsigned rgb, int a);
/* a from a0 to a1 down (vertical) or across */
void orre_gradient(const OrreScreen* s, float x, float y, float w, float h, unsigned rgb, int a0, int a1, int vertical);
/* round corners, each its own radius (top left, top right, bottom right, bottom left) */
void orre_blob(const OrreScreen* s, float x, float y, float w, float h, float tl, float tr, float br, float bl, unsigned rgb, int a);
void orre_box(const OrreScreen* s, float x, float y, float w, float h, float r, unsigned rgb, int a);
/* the outline of a round box, t wide, inside it */
void orre_ring(const OrreScreen* s, float x, float y, float w, float h, float r, float t, unsigned rgb, int a);
/* a thin line, one picture pixel high, on the pixel grid (the rows' separators) */
void orre_hair(const OrreScreen* s, float x, float y, float w, unsigned rgb, int a);
/* a line from (x0, y0) to (x1, y1), t wide */
void orre_line(const OrreScreen* s, float x0, float y0, float x1, float y1, float t, unsigned rgb, int a);
/* the launcher's thin arrow (ui_chevron): pointing right (dir 1) or left (-1), its tip at x */
void orre_chevron(const OrreScreen* s, float x, float mid, int dir, unsigned rgb, int a);

/* ---- text: Inter SemiBold at the launcher's pixel sizes (ORRE_F_*), placed by its middle (a capital's) as the
 * launcher's text_mid does; returns the width drawn */
float orre_text(const OrreScreen* s, float x, float mid, float size, unsigned rgb, int a, int align, const char* text);
float orre_text_raw(const OrreScreen* s, float x, float mid, float size, unsigned rgb, int a, int align, const char* text);
float orre_text_width(const OrreScreen* s, float size, const char* text);
float orre_text_width_raw(const OrreScreen* s, float size, const char* text);
/* the text (translated) cut to w with an ellipsis; good until the fourth call after */
const char* orre_fit(const OrreScreen* s, float size, const char* text, float w);
/* the text (translated) in lines no wider than width (and at its \n), at most max; returns how many. Draw them _raw. */
int orre_wrap(const OrreScreen* s, float size, float width, const char* text, char lines[][256], int max);

/* ---- the launcher's pieces */
/* the shades under the top line and the foot line (nui_backdrop, nui_foot_shade), across the whole picture */
void orre_shades(const OrreScreen* s);
/* the small line at the top (dim) and the page's name under it (F_H1, white), at the list's left */
void orre_header(const OrreScreen* s, const char* caption, const char* title);
/* the gold line under the chosen thing (nui_focus) */
void orre_focus(const OrreScreen* s, float x, float y, float w, float h);
/* a row of the Settings list at its top y (ui_list_row_draw + nui_value): its label, its value at the right end (NULL:
 * none), white when on (with the gold line, and thin arrows around the value when arrows), grey else, dim when off;
 * returns its middle. x, w: the list's (ORRE_LIST_X, ORRE_LIST_W) */
float orre_row(const OrreScreen* s, float x, float w, float y, float h, const char* label, const char* value, int on, int off, int arrows);
/* the list's place shown (ui_list_scroll): a thin line at its right edge */
void orre_scroll(const OrreScreen* s, float x, float top, float h, int first, int rows, int n);
/* one entry of a foot line: its buttons ("A", "L / R", "↑↓") and word; returns its width (draw 0: only measured) */
float orre_key(const OrreScreen* s, float x, float mid, const char* keys, const char* word, unsigned rgb, int draw);
/* the foot line: "A  Change   B  Back" (entries 3 spaces apart, buttons and word 2), the game's buttons as the Switch
 * buttons they are on; each word translated; the last entries go when it is too long */
void orre_hints(const OrreScreen* s, const char* hints);
void orre_hints_at(const OrreScreen* s, const char* hints, float x, float mid, float room);
/* the same with the Switch's own buttons named (a screen that reads the controller itself, not the game's buttons) */
void orre_hints_switch(const OrreScreen* s, const char* hints);
/* a question over the page (ui_dialog_draw): the black, the words, two choices; which: the chosen one (0 or 1) */
void orre_dialog(const OrreScreen* s, const char* text, const char* first, const char* second, int which);
/* a short message band (ui_toast_draw) with its middle at y + 30 */
void orre_toast(const OrreScreen* s, float y, const char* text);
/* a progress line: the thin line, its done part gold */
void orre_progress(const OrreScreen* s, float x, float y, float w, double done);

/* a whole loading screen (the shader screen, the packs' loading): black, the title, a note, the progress line and a count
 * ("412 / 1768"), as the launcher draws its waits. c made w x h, opaque. */
void orre_loading(OrreCanvas* c, int w, int h, const char* title, const char* note, const char* count, double done);

/* ---- the rest */
/* a clock in ms; and the log line of a screen drawn since then: the first after it opened, and any slow one (> 16 ms) */
double orre_ms(void);
void orre_drawn(const char* what, double since, int first);
/* the menus' sound (the game's own: what its menus play, and the launcher's) */
void orre_sound(int se);
/* the Switch button a game's button ("A", "B", "X", "Y", "Z", "L", "R", "START") is on, as the foot line names it ("A",
 * "ZL", "+" ...), or its GameCube name while the player wants those: host/pad.cpp's bindings (port patch 140-host-switch-pad-button-labels); a name it doesn't know as
 * it is */
const char* orre_button(const char* game_button);

#ifdef __cplusplus
}
#endif
#endif
