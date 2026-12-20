/* The launcher's converted data ("bake"), kept beside the game in <game folder>/cache/: what is slow to make from the
 * player's disc (the Pokémon's models, the Pokédex's index, the title's song) made once and read back on the next start.
 * The console makes it at its first start; launcher/export/orre-export.sh makes the same files on a PC from the same
 * disc and the same code, to copy onto the SD card. Nothing of the game is shipped: the files come from the player's disc.
 *
 * A file names the disc it was made from by its fingerprint (bake_disc_key: the disc's size, header and file table, so a
 * copy made on a PC is taken on the console, whatever times the copy left on it) and the format version of its maker. A
 * file of another disc or version, cut short, or with a checksum that doesn't match is not taken (and removed): the caller
 * then converts again. Written whole to <file>.tmp, then moved over the old one (fsutil.h fs_replace: Horizon's rename
 * doesn't replace a file), so a start that ends mid-write leaves the old file or none, never half of one.
 *
 * File: "ORBK", u32 1 (this layout), u32 the maker's version, u32 parts, u64 disc key, then per part u64 size and u64
 * FNV-1a 64 of its bytes, then the parts' bytes one after another (little-endian, as the Switch and PCs are). */
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { BAKE_PARTS = 64 };
typedef struct { unsigned char* data[BAKE_PARTS]; size_t size[BAKE_PARTS]; int n; } BakeSet;

/* the disc's fingerprint (never 0), or 0 when it can't be read; reads its header and file table (tens of KB) each call */
uint64_t bake_disc_key(const char* iso);
/* FNV-1a 64 of n bytes, carried on from h (start with BAKE_FNV) */
#define BAKE_FNV 0xcbf29ce484222325ull
uint64_t bake_fnv(uint64_t h, const void* p, size_t n);

/* <dir>/cache/<name> (name may hold one folder: "pokemon/25.bin") into *out: 1 when it is this disc's and this version's
 * and whole; 0 otherwise (*out empty; a file that is there but wrong is removed) */
int bake_read(const char* dir, const char* name, uint32_t version, uint64_t disc, BakeSet* out);
/* writes it (folders made); 1 done */
int bake_write(const char* dir, const char* name, uint32_t version, uint64_t disc, const BakeSet* in);
void bake_free(BakeSet* s);
