/* The game disc as the launcher reads it: a GameCube ISO's file table (disc.js), FSYS archives (fsys.js) and their LZSS.
 * One reader for dexdisc.c, jukebox.c and title_logo.cpp (it was copied into each). Pure C, no globals: callers hold the Disc. */
#ifndef COLO_DISC_H
#define COLO_DISC_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* a file of the disc: its path from the root, lower-cased ("movie/openingdemo.thp"), and where it lies in the ISO */
typedef struct { char* name; uint32_t offset, size; } DFile;   /* offset is absolute in the ISO */
typedef struct { FILE* f; char id[8]; DFile* files; int n; } Disc;   /* id: the 6-byte game ID (GC6E01, GXXE01) */

/* Opens the ISO and reads its file table: 1, or 0 with why. A failed open still needs disc_close. */
int disc_open(Disc* d, const char* path, char* why, size_t ws);
void disc_close(Disc* d);
/* size bytes from the ISO's offset: 1 when all of them were read */
int disc_read(Disc* d, void* out, uint32_t offset, uint32_t size);
/* a file by its path (any case), or NULL */
const DFile* disc_file(const Disc* d, const char* name);

/* LZSS (Genius Sonority's): src with its "LZSS" header unpacked into a malloc'd buffer; anything without the header is
 * copied as it is. *out_size is its length. */
uint8_t* lzss(const uint8_t* src, size_t n, uint32_t* out_size);

/* an FSYS archive's table: one entry per file inside */
/* offset is inside the archive; size is the unpacked length, stored the packed one; flags' top bit marks LZSS */
typedef struct { uint32_t id, offset, size, flags, stored, type; char name[64]; } FEntry;
typedef struct { const DFile* file; FEntry* e; int n; } Fsys;

/* An archive's entries, read from the head of its file (read larger until the table is whole): 1, or 0 (then fsys_close). */
int fsys_open(Disc* d, Fsys* a, const char* name);
void fsys_close(Fsys* a);
/* an entry's data, unpacked (malloc'd), or NULL */
uint8_t* fsys_data(Disc* d, const Fsys* a, const FEntry* e, uint32_t* size);
/* an entry by its name or id, the last one when several share it; NULL when none does */
const FEntry* fsys_named(const Fsys* a, const char* name);
const FEntry* fsys_id(const Fsys* a, uint32_t id);

#ifdef __cplusplus
}
#endif
#endif
