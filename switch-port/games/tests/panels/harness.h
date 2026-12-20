/* games/tests/panels: what stubs.c fakes and harness.c checks */
#ifndef PANELS_HARNESS_H
#define PANELS_HARNESS_H
#include "colo.h"
#include "settings.h"
#include "saveslots.h"
extern u8* panel_px;
extern int panel_w, panel_h, panel_shown, pic_w, pic_h, panel_left, panel_top, log_lines, has_save;
extern u32 panel_dim, retrace;
extern int sounds[64], last_sound;
void saves_frame(void);
void stubs_reset(void);   /* the made-up settings back to their first values */
#endif
