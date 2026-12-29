/* What the title keeps in <game folder>/cache/ (mapbg.c's head lists the files), without a screen: also built into the PC
 * program launcher/export, which makes the same files. */
#ifndef COLO_TITLEBAKE_H
#define COLO_TITLEBAKE_H
#include <stddef.h>
#include <stdint.h>
#include "dexpacks.h"
enum { DEX_IDS = 2048 };   /* the Pokédex's index: its arrays' size */
#define BAKE_MODELS_V 1   /* raise it when dexhsd.c's payload changes */
#define POKEMON_V (BAKE_MODELS_V * 100 + 1)   /* cache/pokemon/<national>.bin: dexdisc_model's payload */
/* What the background keeps of the disc in <dir>/cache/ (bake.h), made the same way by launcher/export on a PC: the
 * Pokédex's index (species to National number, heights) and one Pokémon's model; both open *dx only when the cache lacks
 * them. mapbg_export makes all of it (and the title's own cast, titlemodels.c) for Pokémon 1 to `last`: how many files
 * are there for the disc now; why: the first that failed. */
#include "bake.h"
struct DexDisc;
int mapbg_pokedex_index(const char* iso, const char* dir, uint64_t disc, struct DexDisc** dx, BakeSet* out, char* why, size_t ws);
int mapbg_export(int xd, const char* iso, const char* dir, int last, char* why, size_t ws);
unsigned char* mapbg_pokemon_model(const char* iso, const char* dir, uint64_t disc, struct DexDisc** dx, int national, size_t* size, char* why, size_t ws);

/* The later generations' file as the title needs it (dexpacks_species), from <dir>/cache/packs-index.bin or made and kept
 * there: dexpacks_open is ~4150 small reads on the console's SD card, up to ~4 s; dexpacks_species 951 (25 MB), an
 * estimated 1-2 s; the cache one. Keyed by the file's name, size, first and last bytes. *s malloc'd; *reads: 0 from the
 * cache; *kept: 0 when it couldn't be written. */
int mapbg_packs_index(const char* path, const char* dir, const volatile int* quit, DexPackSpec** s, int* n, int* reads, int* kept, char* why, size_t ws);
/* the fullest file of `folder` for it (the largest rules* or pokemon*.bin): 1, its path in best */
int mapbg_packs_pick(const char* folder, char* best, size_t bs);
#endif
