/* The Pokédex's Walking and Running (src/walks.js on a PC), kept by sd-extras.js in <game folder>/walks.bin (walks-data.js has the layout). */
#ifndef DEXWALK_H
#define DEXWALK_H
#include <stddef.h>

typedef struct DexWalk DexWalk;

/* The file's tables; NULL with why when it isn't there or isn't the file's layout. */
DexWalk* dexwalk_open(const char* path, char* why, size_t ws);
void dexwalk_close(DexWalk* w);
/* Whether a Pokémon (National Pokédex number) has a walk in it. */
int dexwalk_has(const DexWalk* w, int national);
/* A Pokémon's walk (run = 0) or run (a Pokémon that runs as it walks plays its walk) as frames x joints x 9 floats, malloc'd;
 * NULL with why. Its joints are checked against `joints` (the model's): another count is another skeleton. */
float* dexwalk_values(const DexWalk* w, int national, int run, int joints, int* frames, char* why, size_t ws);

#endif
