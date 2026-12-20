/* The later generations' file (generations/<name>.bin, sd-extras.js; its format: the game's host/pokemonpacks.c) as the Pokédex
 * reads it: an index of its Pokémon and forms. Models and sprites stay in the file, named by where they lie: a file with the
 * 3DS models is ~800 MB and is never read whole. Pure C. */
#ifndef COLO_DEXPACKS_H
#define COLO_DEXPACKS_H
#include <stddef.h>
#include <stdint.h>

typedef struct { uint32_t off, len; } DexBlob;   /* len 0: the file has none */
enum { DEXPACK_EVOS = 12 };   /* a row's 5, and those past it (MORE) */
typedef struct { uint8_t method; uint16_t cond, target; } DexPackEvo;   /* target: the game's species number */

/* a Pokémon (SPEC), a form with a row of its own (SPEC + FROW) or a form that is a model only (FORM) */
typedef struct {
    uint16_t id, base;       /* the game's species number; base: the species a form belongs to, else 0 */
    uint16_t form;           /* the 3DS games' form number (0x8000: female), 0 for the species itself */
    uint16_t national;       /* 0 for a model-only form */
    uint8_t has_row;         /* types, stats and traits below */
    uint8_t types[2], abilities[2], nevo;
    uint16_t stats[6];       /* HP, Attack, Defense, Sp. Atk, Sp. Def, Speed */
    uint16_t height, weight; /* feet * 100 + inches, pounds * 10 */
    DexPackEvo evo[DEXPACK_EVOS];
    char name[24];           /* "Turtwig" ("" for a model-only form) */
    char label[40];          /* the form's own name, when the file has one (FFAC) */
    DexBlob model, sprite;
} DexPackMon;

/* the evolutions one of the disc's own Pokémon has under these settings (ROWS, MORE) */
typedef struct { uint16_t id; uint8_t nevo; DexPackEvo evo[DEXPACK_EVOS]; } DexPackRow;

/* a cry of the file (CRYS): samples mono 16-bit big-endian at off */
typedef struct { uint16_t id, form; uint32_t rate, samples, off; } DexPackCry;

typedef struct { char path[300]; DexPackMon* mon; int n; DexPackRow* row; int nrow; DexPackCry* cry; int ncry; } DexPacks;

/* Indexes a file: 1, or 0 with why (then nothing is held). quit (may be NULL): stops early once nonzero. */
int dexpacks_open(DexPacks* p, const char* path, const volatile int* quit, char* why, size_t ws);
void dexpacks_close(DexPacks* p);
/* a model or sprite of the file (malloc'd), or NULL */
unsigned char* dexpacks_blob(const DexPacks* p, DexBlob b);

#endif
