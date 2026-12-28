/* XD's Shadow moves' animations for Colosseum (COLO_XD_SHADOW_ANIMATIONS), made from the player's XD disc: src/xd-shadow-animations.js in C. */
#ifndef COLO_SHADOWANIM_H
#define COLO_SHADOWANIM_H
#include <stddef.h>
/* The pack from the XD ISO into the file `out` (its folder there): 1, or 0 with why. Only one the game takes is written. */
int shadowanim_make(const char* xd_iso, const char* out, char* why, size_t ws);
/* 1 when `out` is a finished one (by its size: the game checks its contents) */
int shadowanim_there(const char* out);
#endif
