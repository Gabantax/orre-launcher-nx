/* A Dolphin .gci into the game's card folder and back: the PC launcher's gci-save.js (convertGci / convertGciFor, importGci,
 * readCardSaveFor, writeGci) in C.
 * The same checks in the same order, the same sentences, the same .dat and .stat byte for byte. No screen and no libnx here:
 * launcher/test/gci-test.sh runs it against the JS on the PC. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define GCI_WHY 400
typedef struct {
    const char* name;      /* the card file's name: <name>.dat and <name>.stat */
    const char* title;
    uint8_t* data;         /* the card file (malloc'd) */
    size_t size;
    uint8_t stat[0x6c];    /* the game's CARDStat, big-endian (host/card.c) */
    int blocks;            /* card blocks it takes */
    int damaged;           /* newer copies that could not be read (Colosseum) */
    char trainer[32];      /* UTF-8; "" for XD, whose save gci-save.js doesn't read */
    char party[6][32];
    int nparty;
} GciSave;

/* Reads and checks the .gci at `path` as Colosseum's save (xd: XD's). 1: `out` is filled (gci_free it). 0: `why` says why not. */
int gci_read(const char* path, int xd, GciSave* out, char why[GCI_WHY]);
void gci_free(GciSave* s);

/* Puts a checked save into the card folder. `backup(card_dir, "before-dolphin-import")` runs first and must not return < 0:
 * nothing is written without it. Then the card's free blocks are checked, and .stat and .dat are written (the .dat last:
 * the game finds a save by it); a failure puts both back as they were. 1 done, else `why`. */
int gci_import(const GciSave* s, const char* card_dir, int (*backup)(const char* dir, const char* reason), char why[GCI_WHY]);

typedef struct {
    char file[64];         /* the name it got in the folder */
    char trainer[32];      /* Colosseum's; "" for XD */
    int damaged;           /* newer copies that could not be read (Colosseum) */
} GciExport;
/* The save in the card folder as a .gci in the folder `to` (made if it isn't there), under Dolphin's name, numbered when that is
 * taken: it never writes over a file. `clock` gives a file time as the console's clock shows it, in seconds since 2000 began.
 * 1 done and read back, else `why`. */
int gci_export(const char* card_dir, int xd, uint32_t (*clock)(time_t modified), const char* to, GciExport* out, char why[GCI_WHY]);
