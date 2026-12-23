/* packsd.h (Switch): the generations file's models stay on the SD card until the game wants one (host/packsd.c). */
#ifndef PACKSD_H
#define PACKSD_H
#include <stdio.h>
#include "colo.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The file (f, its size n) read as the game's code reads it, but each model blob (SPEC's two, FORM's two, LOOK's two)
 * is a stub of PACKSD_STUB bytes naming where the model lies in the file: the same chunks, entries and order, so the
 * readers walk it as before. f stays open for the models (colo_packsd_fetch). The image is kept beside the file as
 * <path>.index after the first start and read from there while it checks out (the file's size, mtime and first bytes;
 * the image's hash); no screen either way (the first start's walk at the shader screen's clocks). The image
 * (malloc'd) and its size, or NULL where the file isn't laid out as expected (f is left as it was, rewound: the caller
 * reads the file whole, as before). */
enum { PACKSD_STUB = 32 };
u8* colo_packsd_read(const char* path, FILE* f, long long n, u32* out_n);

int colo_packsd_is_stub(const u8* blob, u32 n);
/* the model's size and its first 16 bytes (a stub's or the blob's own) */
u32 colo_packsd_size(const u8* blob, u32 n);
const u8* colo_packsd_head(const u8* blob, u32 n);
/* the whole model (the caller's to free), read from the SD card for a stub (or taken from what the prefetch read), a
 * copy of an inline blob; NULL if it can't be read */
u8* colo_packsd_fetch(const u8* blob, u32 n, u32* out_n);

/* A model's file on the disc (entry, made by colo_disc_add_file with a placeholder) whose archive is made when the game
 * opens it: make(ctx, model, model_n, &archive_n) gives the archive (malloc'd; NULL: it can't be made, the caller's
 * make says why). blob/blob_n: the model's stub or bytes in the image. label: for the log. Archives made are kept up
 * to COLO_PACK_MODEL_CACHE_MB (default 64; 0 keeps every one): beyond, the longest unopened are let go (the file
 * reads as zeros until it's opened again and made again, into the same place), but none opened in the last
 * COLO_PACK_MODEL_KEEP_S seconds (default 60). */
typedef u8* (*PacksdMake)(u32 ctx, const u8* model, u32 model_n, u32* out_n);
void colo_packsd_lazy(int entry, const u8* blob, u32 blob_n, PacksdMake make, u32 ctx, const char* label);
/* The game opens a file (the packs' open hook): 1 if it is one of these, made now if it wasn't */
int colo_packsd_open(int entry);
/* A model the game will likely open soon: read from the SD card on a thread of its own (only read: the archive is made
 * at the open, on the game's thread) */
void colo_packsd_prefetch(int entry);
/* every model of the Pokemon of a party (a HeroBios), each game's colo_pokemon_packs_prefetch_species (game thread) */
void colo_packsd_prefetch_party(gptr hero);
/* a battle's trainer made: its party's models and the player's (host/coopbattle.c, XD; Colosseum: its own wrap) */
void colo_packsd_battle_trainer(gptr hero);

#ifdef __cplusplus
}
#endif
#endif
