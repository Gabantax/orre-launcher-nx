/* A game's logo for the Play page (title_logo.cpp), from <its folder>/cache/launcher-art.bin or made from the disc and kept
 * there (bake.h: told apart by the disc's fingerprint, so launcher/export's from a PC is taken). */
#pragma once
#include <stddef.h>
/* 1 with *rgba (malloc'd), else 0 with why; *made: it was made now (0: from the file) */
int logo_load(const char* iso, const char* disc_id, int xd, const char* dir, unsigned char** rgba, int* w, int* h, int* made, char* why, size_t ws);
