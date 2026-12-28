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

/* The National number of the game's species number (0: none), and the name of one of its 77 abilities ("" past them). */
int dexdisc_national(DexDisc* d, int id);
const char* dexdisc_ability(const DexDisc* d, int ability);
/* How a Colosseum species row's evolution (its method and condition) reads; note: more to say, or NULL. */
void dexdisc_evolution(int kind, int cond, char* text, size_t n, const char** note);

/* While set, the sprite and the models of a Pokémon read next are its shiny look (pokedex.js shinyLook): its own shiny model
 * (rare_<name>, or XD's <name>_c), else its usual one through its file's shiny filter (dexhsd_shiny; dexhsd_shiny_plain:
 * the filter changes nothing). Per thread. */
extern __thread int dexdisc_shiny;

/* A Pokémon's sprite, RGBA (malloc'd); 0 when it has none. */
int dexdisc_sprite(DexDisc* d, int national, int* w, int* h, unsigned char** rgba);

/* A Pokémon's 3D model as dexmodel.c draws it (dexhsd.c's payload, malloc'd), or NULL with why. */
unsigned char* dexdisc_model(DexDisc* d, int national, size_t* size, char* why, size_t ws);

/* The archive that look's model is in, byte for byte as the disc has it (Save model, model-file.js), and its file name into
 * name; malloc'd, or NULL with why. */
unsigned char* dexdisc_model_archive(DexDisc* d, int national, char* name, size_t nn, size_t* size, char* why, size_t ws);

/* The same playing a Pokémon's walk or run from walks.bin (dexwalk.h), as the Pokédex's Walking and Running (src/walks.js); NULL with why. */
struct DexWalk;
unsigned char* dexdisc_model_walk(DexDisc* d, int national, const struct DexWalk* walks, int run, size_t* size, char* why, size_t ws);

/* A playable hero's idle model as dexmodel.c draws it (malloc'd), or NULL with why. */
unsigned char* dexdisc_hero_model(DexDisc* d, int hero, int stand, size_t* size, char* why, size_t ws);   /* stand: its standing model (walking and running), else the preview one */
/* A model on the disc (an archive's first entry, a pkx, or its entry `id`, a bare .dat) as a Colosseum-layout pkx (XD's
 * made Colosseum's), malloc'd, as hero-story.js readModels reads it; NULL with why. */
unsigned char* dexdisc_model_pkx(DexDisc* d, const char* file, uint32_t id, int has_entry, size_t* size, char* why, size_t ws);

/* A trainer's battle model (a Story editor trainer's model number, 1 up) held at its idle, as dexmodel.c draws it
 * (dexhsd.c's payload, malloc'd), or NULL with why. */
unsigned char* dexdisc_trainer_model(DexDisc* d, int model, size_t* size, char* why, size_t ws);
/* the same of a battle model by its archive's name */
unsigned char* dexdisc_idle_model(DexDisc* d, const char* file, size_t* size, char* why, size_t ws);

/* XD's .pkx as Colosseum's (xd-disc.js colosseumPkx), malloc'd, or NULL */
unsigned char* dexdisc_colosseum_pkx(const unsigned char* x, size_t n, size_t* out_n);
#endif
