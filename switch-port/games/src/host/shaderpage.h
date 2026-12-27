/* The Shaders page of the in-game Settings screen (docs/shader-packs.md): its rows, asked for by host/settings.c in place
 * of that file's own table, because a pack brings its options along. Switch only. */
#ifndef COLO_SHADERPAGE_H
#define COLO_SHADERPAGE_H
#include "settings.h"
#define SHADERPAGE_PACK "pack.choice"          /* the id of the row whose values are the packs' own names: shown as they are, in every language */
int colo_shaderpage_rows(void);
const ColoSettingRow* colo_shaderpage_row(int i);
int colo_shaderpage_owns(const char* id);     /* a row of this page: kept in the pack's own file, not in ingame.txt */
unsigned colo_shaderpage_state(void);         /* changes when the page has something new to say */
void colo_shaderpage_leave(void);             /* the page was left: the choices are written */
#endif
