/* The Pokédex read on the Switch from the player's own disc image: nothing is made on a PC first (see dexdisc.c). */
#ifndef DEXDISC_H
#define DEXDISC_H
#include <stddef.h>
#include <stdint.h>

typedef struct DexDisc DexDisc;

/* Opens the disc (Colosseum's GC6E01 or XD's GXXE01) and reads its Pokémon. NULL, with why, when it can't. */
DexDisc* dexdisc_open(const char* iso, char* why, size_t ws);
void dexdisc_close(DexDisc* d);

/* Every Pokémon, as text (the launcher's Pokédex page reads it; malloc'd), one line a Pokémon and one a way it evolves:
 *   P <national> <name> <types,> <stats,> <height> <weight> <abilities,> <kind> <label> <locked 0/1> <note>
 *   E <into's national> <how> <note>
 * tab-separated, by National Pokédex number. */
char* dexdisc_text(DexDisc* d);

/* A Pokémon's sprite, RGBA (malloc'd); 0 when it has none. */
int dexdisc_sprite(DexDisc* d, int national, int* w, int* h, unsigned char** rgba);

/* A Pokémon's 3D model as dexmodel.c draws it (dexhsd.c's payload, malloc'd), or NULL with why. */
unsigned char* dexdisc_model(DexDisc* d, int national, size_t* size, char* why, size_t ws);

/* A playable hero's idle model as dexmodel.c draws it (malloc'd), or NULL with why. */
unsigned char* dexdisc_hero_model(DexDisc* d, int hero, size_t* size, char* why, size_t ws);
/* A model on the disc (an archive's first entry, a pkx, or its entry `id`, a bare .dat) as a Colosseum-layout pkx (XD's
 * made Colosseum's), malloc'd, as hero-story.js readModels reads it; NULL with why. */
unsigned char* dexdisc_model_pkx(DexDisc* d, const char* file, uint32_t id, int has_entry, size_t* size, char* why, size_t ws);

#endif
