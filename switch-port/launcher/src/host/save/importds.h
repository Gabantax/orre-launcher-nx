/* Import from a DS or 3DS save on the Switch: save-import.js's fromDs, fromGen5, fromGen6, fromGen7 and the form, ability and item
 * steps of its judge, with the saves' readers (src/ds-save.js, gen5-save.js, gen6-save.js, gen7-save.js) in C, without SDL. The GBA
 * saves stay in teambuild.c (tb_import_*); this file reads Diamond, Pearl, Platinum, Black, White, Black 2, White 2 and the decrypted
 * "main" files of X, Y, Omega Ruby, Alpha Sapphire, Sun, Moon, Ultra Sun and Ultra Moon.
 *
 * What a Pokémon is read against comes from ORRE_DIR/battle/later-import.txt, which switch-port/import-data.js writes from the
 * PC launcher's own tables (no disc needed). Checked against save-import.js by launcher/test/importds-test.sh.
 *
 * Hooking it up (teambuild.c does the last steps, which need its static TradeMon / trade_problems / trade_write):
 *   1. ds_import_handles(len) says whether this file is a DS or 3DS save by its size; if so ds_import_open reads it.
 *   2. ds_import_entry gives each Pokémon as DsEntry (its DsMon is TradeMon's layout, field for field: memcpy into a TradeMon).
 *   3. ds_import_prepare does what save-import.js judge does before the items: the form, the hidden ability, the notes, the effort
 *      values' cap. It fills `out` (a DsMon again); the caller copies that into a TradeMon and runs the rest (trade_problems, the
 *      held item coming off, trade_write) and, when mark_hidden is set and the write worked, marks the ability: XD's flags byte
 *      (0x1D) |= 0x10, Colosseum's byte 0xCC = 2. Not tb_import_judge's own EV cap: that finishes a Pokémon with data.txt's
 *      species, this with the PC's tables as save-import.js does. launcher/test/importds_test.c is the reference glue. */
#pragma once
#include "teambuild.h"
#include <stddef.h>
#include <stdint.h>

/* teambuild.c's TradeMon but for its last field, the size: same fields in the same order (it asserts that) */
typedef struct {
    int xd, species; uint32_t rnd, ot;
    uint8_t attest[4]; int met_location, met_level, ball, ot_gender;
    uint16_t ot_name[11], nick[11], nick_org[11];
    uint32_t exp; int level; uint32_t condition;
    struct { int id, pp, ups, shadow; } moves[4]; int nmoves;
    int item, hp, stats[6], evs[6], ivs[6], friendship;
    uint8_t contest[5], ranks[5]; int sheen, ribbon_spare, pokerus, egg, ability_slot, invalid, flag, markings, para1, amari, event, shadow_id, shadow_now;
    int ribbons[12];
} DsMon;

#define DS_NOTE 256   /* a note's bytes: the hidden ability's longest is about 190 */
typedef struct DsTables DsTables;
DsTables* ds_tables_load(const char* path, char* why, size_t why_n);   /* NULL: why */
void ds_tables_free(DsTables* t);

typedef struct {
    int slot;                    /* its first (0) or second (1) ability */
    char name[40];
    char hidden[40];             /* the hidden ability's name, "" if it hasn't got it */
    char missing[40];            /* the ability it comes with instead, when the game's species hasn't got its own; "" otherwise */
} DsAbility;
typedef struct {
    int present;                 /* a Pokémon is there */
    DsMon p;
    int form;                    /* the save's form number (its own, not a row) */
    int held_lost;               /* it held an item the game hasn't got */
    int later;                   /* from a Generation 5 to 7 save: ability and notes are set */
    DsAbility ability;
    int nnotes; char notes[2][DS_NOTE];
} DsEntry;

typedef struct DsImport DsImport;
int ds_import_handles(size_t len);   /* 1: the file's size is a DS or 3DS save's (not a GBA save's) */
DsImport* ds_import_parse(const DsTables* t, const uint8_t* buf, size_t len, char* why, size_t why_n);   /* NULL: why, as save-import.js says it */
DsImport* ds_import_open(const DsTables* t, const char* file, char* why, size_t why_n);
void ds_import_free(DsImport* im);
const char* ds_import_kind(const DsImport* im);      /* "ds", "bw" or "3ds" (save-import.js's kind) */
const char* ds_import_game(const DsImport* im);      /* "Platinum", "Black 2", ... */
const char* ds_import_trainer(const DsImport* im);   /* UTF-8 */
int ds_import_nparty(const DsImport* im);
int ds_import_nbox(const DsImport* im);              /* 18, 24, 31 or 32 */
const char* ds_import_boxname(const DsImport* im, int b);   /* UTF-8 */
const DsEntry* ds_import_entry(const DsImport* im, int area, int box, int slot);   /* area 0 party, 1 box; NULL when none is there */
int ds_import_peek(const DsImport* im, int area, int box, int slot, TbImportInfo* out);   /* 1 when a Pokémon is there */
void ds_import_refinish(const DsTables* t, DsMon* p);   /* its level and stats worked out afresh (finish) */
int ds_import_prepare(const DsTables* t, const DsEntry* e, const TbReceiver* r, int to_xd, DsMon* out, char problems[][160], int max,
                      char notes[][DS_NOTE], int max_notes, int* nnotes, int* mark_hidden);   /* the problems it has so far */
void ds_import_save(const DsImport* im, TbSave* s);   /* the file as a save to look through (tb_save_free frees it) */
/* teambuild.c: the game's own checks after ds_import_prepare, the held item and the write (the rest of save-import.js judge): the problems (0: out has its bytes) */
int tb_ds_judge(const DsTables* t, const DsEntry* e, const TbReceiver* r, int to_xd, uint8_t* out, char problems[][160], int max, char notes[][DS_NOTE], int* nnotes);
