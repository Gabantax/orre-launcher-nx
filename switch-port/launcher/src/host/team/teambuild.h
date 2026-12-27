/* The save's Pokémon and what can be done with them, in C without SDL (the PC launcher's save-pokemon.js, team-sets.js,
 * trade-convert.js, save-import.js and ecards.js): reading party and boxes, editing, trading between the games' saves,
 * importing and the e-Reader cards. What a Pokémon can be is read from ORRE_DIR/battle/data.txt, which
 * switch-port/sd-extras.js writes from the player's disc (team-data.js). Species, moves and items are Colosseum's numbers. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define TB_PARTY 6
#define TB_NICK 10
#define TB_IDS 1024          /* species, moves and items are all below it (team-sets.js LATER) */

typedef struct { int16_t move; const char* how; } TbLearn;
typedef struct { int16_t slot, id; char name[32]; } TbAbility;
typedef struct {
    int id, national, gender, growth, stats[6], nab, nlearn;   /* growth: GROWTH_NAMES' index (launcher_tables.h), -1 unknown (data made before it was kept) */
    char name[40], types[2][12];
    TbAbility ab[3];
    TbLearn* learn;
} TbSpecies;
typedef struct { int id, power, accuracy, pp; char type[12], cat[12], name[40]; } TbMove;
typedef struct { int id, berry, gen; char name[40]; } TbItem;
typedef struct {
    int present;
    TbSpecies* sp; int nsp;
    TbMove* mv; int nmv;
    TbItem* it; int nit;
    int16_t sp_index[TB_IDS], mv_index[TB_IDS], it_index[TB_IDS];   /* by id, or -1 */
} TbGen;
enum { TB_G3, TB_G4, TB_G6, TB_G7, TB_GFAIRY, TB_NGEN };
typedef struct {
    TbGen g[TB_NGEN];
    struct { int id; char name[32]; } balls[16]; int nballs;
    int retyped[32]; int nretyped;   /* the moves the Fairy type made Fairy types */
    char* text;                      /* the file, which the learnsets' words point into */
} TbData;

int tb_load(TbData* d, const char* path, char* why, size_t why_n);
void tb_free(TbData* d);
int tb_gen_index(int generation);   /* 3, 4, 6, 7 → TB_G*; -1 */
const TbGen* tb_gen(const TbData* d, int generation);   /* the party generation's, or NULL */
const TbSpecies* tb_species(const TbData* d, int generation, int id);
const TbMove* tb_move(const TbData* d, int generation, int id);   /* the Fairy type's too */
const TbItem* tb_item(const TbData* d, int generation, int id);
/* by id from the newest list that has it (the later generations' lists hold the earlier ones' too) */
const TbSpecies* tb_species_any(const TbData* d, int id);
const TbMove* tb_move_any(const TbData* d, int id);
const TbItem* tb_item_any(const TbData* d, int id);
const char* tb_learns(const TbData* d, int generation, int fairy, int species, int move);   /* how, or NULL */

/* ---- a set (team-sets.js) */
typedef struct {
    int16_t species, item, ability, nature, friendship, ball, moves[4], evs[6], ivs[6];
    char gender;             /* 'M', 'F', or 0 */
    uint8_t shiny, nnick;
    uint16_t nick[TB_NICK];  /* UTF-16 units */
} TbSet;
typedef struct { char id[41], name[25]; int gen, n; TbSet sets[TB_PARTY]; } TbParty;

extern const char* const TB_NATURES[25];
extern const char* const TB_STATS[6];
extern const char* const TB_STAT_NAMES[6];
void tb_default_set(TbSet* s, int species);
void tb_clean_set(TbSet* s, int generation);   /* normalizeSet: kept to what the game accepts */
int tb_valid_species(int id, int generation);
int tb_last_move(int generation);
int tb_genders(int ratio, char out[2]);       /* how many: 0, 1 or 2 */
void tb_stats(const int base[6], const TbSet* s, int level, int out[6]);
void tb_hidden_power(const int16_t ivs[6], const char** type, int* power);
/* the same with the power fixed at 60 (Gen 6 move effects) */
void tb_hidden_power_fixed(const int16_t ivs[6], int fixed_power, const char** type, int* power);
const char* tb_hp_type_name(int i);   /* Hidden Power's 16 types, 0..15 */
#define TB_HP_MAX 64
#define TB_HP_GROUP_N 4
extern const char* const TB_HP_GROUPS[TB_HP_GROUP_N];
/* the IV spreads that give Hidden Power `type` (team-sets.js hiddenPowerPatterns / hiddenPowerSpreads); the count */
int tb_hp_patterns(const char* type, int16_t out[TB_HP_MAX][6]);
int tb_hp_spreads(const char* type, int fixed_power, int group, int16_t out[TB_HP_MAX][6]);
void tb_nick_utf8(const TbSet* s, char* out, size_t n);
void tb_nick_set(TbSet* s, const char* utf8);   /* cleanNickname */
const char* tb_nature_label(int nature, char* buf, size_t n);

/* the party of Colosseum's pokemon_colosseum.dat, or XD's PokemonXD.dat (xd): how many can battle, and their lowest and
 * highest level; 0: no save there, none with progress, or damaged */
int tb_party_levels(const char* dat_path, int xd, int* lo, int* hi);

/* ---- the whole save: party and every box (save-pokemon.js colosseumModel / xdModel, pc-boxes.js readExtra), for the Pokémon page.
 * Numbers are Colosseum's, as the team builder's data has them (XD's are turned into them). species 0: an empty slot. */
#define TB_BOX 30
typedef struct {
    int species, level, item, friendship, ball, ability, hp, max_hp, egg, shiny, shadow, edited;
    int moves[4], ups[4], ivs[6], evs[6];
    uint32_t rnd, trainer;
    int variant;   /* the look its save forces on it (0-255), or -1 */
    uint16_t nick[TB_NICK]; int nnick;
} TbMon;
typedef struct { char name[24]; TbMon mon[TB_BOX]; } TbBox;
typedef struct {
    int xd, nbox;
    char trainer[24]; uint32_t trainer_id;
    TbMon party[TB_PARTY];
    TbBox* box;   /* nbox of them (malloc'd): the game's own, then the port's extra ones from the box files beside the save */
    int hero;     /* the hero it plays the story as (tb_hero_stamp) */
} TbSave;
/* 1 read, 0 no save there (or none with progress), -1 damaged (why) */
int tb_save_read(const char* dat_path, int xd, TbSave* s, char* why, size_t why_n);
void tb_save_free(TbSave* s);
/* The hero a save's plain body is stamped with (the port's play-as stamp, host/player.c and host/xd/player.c; the PC's
 * hero-bake.js stampedHero): 0 Wes, 1 Brendan, 2 May, 3 Red, 4 Leaf, 5 Michael (TB_HERO_IDS). A save without a stamp, or
 * with a damaged one, is the game's own hero's: Colosseum's Wes, XD's Michael. n: the plain's size. */
#define TB_HERO_IDS {"wes", "brendan", "may", "red", "leaf", "michael"}
int tb_hero_stamp(const uint8_t* plain, size_t n, int xd);

/* ---- editing a Pokémon of the save (save-pokemon-edit.js applyEdit). -1 / 0 in a field: as it is. */
typedef struct {
    int later_species, gen6_species, gen7_species, later_moves, gen6_moves, gen7_moves, fairy_type, hidden_abilities,
        later_items, gen6_items, mega_items, z_items, gen7_items;   /* what the game takes (the PC's receiver) */
} TbReceiver;
typedef struct {
    int species, level, nature, ball, friendship, ability, item, shiny;   /* Colosseum's numbers; -1 as it is */
    int clear_item;
    char gender;                                                         /* 'M', 'F' */
    int nick_set, nnick; uint16_t nick[TB_NICK];
    int moves_set, move[4], ups[4];                                     /* ups -1: as it was */
    int evs_set, evs[6], ivs_set, ivs[6];
} TbEdit;
void tb_edit_none(TbEdit* e);   /* nothing changed */
/* bytes: one Pokémon as the game keeps it, in row form (xd: 0xC4 bytes, else 0x138); shadow: 1 when it is one now. NULL when done
 * (changed says whether any byte moved), else the reason, in err */
const char* tb_edit_apply(const TbData* d, const TbReceiver* r, uint8_t* bytes, int xd, int shadow, const TbEdit* e, int* changed, char* err, size_t en);

/* ---- the card save, written (save-pokemon.js editCard): every copy the game could load changes the same way */
typedef struct TbCard TbCard;
TbCard* tb_card_open(const char* dat_path, int xd, char* why, size_t why_n);   /* NULL: why */
void tb_card_close(TbCard* c);
/* area 0 the party (slot 0-5), 1 a box (box, slot 0-29). NULL: done (changed: a byte moved), else the reason */
const char* tb_card_edit(TbCard* c, const TbData* d, const TbReceiver* r, int area, int box, int slot, int species, uint32_t rnd, uint32_t trainer,
                         const TbEdit* e, int* changed, char* err, size_t en);
int tb_card_commit(TbCard* c, char* why, size_t why_n);   /* the changed copies, their banks' files, the .dat: 1 written */
int tb_species_in_game(int xd, int colosseum_id);   /* a species' number in the game's own (XD's are two on for the later generations) */

/* ---- trading between the games' saves (trade-convert.js convert): one game's Pokémon bytes (row form) made the other's.
 * Returns how many problems it has (lines in problems), 0 when out holds the other game's bytes (0xC4 for XD, 0x138). */
int tb_trade_convert(int from_xd, const uint8_t* bytes, const TbReceiver* receiver, int to_xd, uint8_t* out, char problems[][160], int max);
int tb_card_get(TbCard* c, int area, int box, int slot, uint8_t* out);   /* the Pokémon there as a row: its size, 0 for none */
int tb_card_take(TbCard* c, int area, int box, int slot, int species, uint32_t rnd, uint32_t trainer, uint8_t* out, char* err, size_t en);   /* 1 taken */
int tb_card_give(TbCard* c, const uint8_t* bytes, int* area, int* box, int* slot);   /* 1 given, 2 already there, 0 no room */

/* ---- a trade's arrival (the PC launcher's "arrive" command text for the game: where it is, whether it evolves, what the card shows) */
int tb_trade_evolution(int xd, const uint8_t* bytes, const uint8_t* partner);   /* Colosseum's number it evolves into, or 0 */
void tb_arrival_command(const TbData* d, const char id_hex[17], int xd, const uint8_t* bytes, int area, int box, int slot, const char* from,
                        const uint8_t* partner, char* out, size_t n);

/* ---- import from a GBA save (save-import.js): read only, one Pokémon at a time made the game's */
typedef struct TbImport TbImport;
typedef struct { int species, level, egg, damaged; char name[12]; } TbImportInfo;
TbImport* tb_import_open(const TbData* d, const char* file, char* why, size_t why_n);   /* NULL: why */
void tb_import_free(TbImport* im);
const char* tb_import_game(const TbImport* im);
const char* tb_import_trainer(const TbImport* im);
int tb_import_peek(const TbImport* im, int area, int box, int slot, TbImportInfo* out);   /* area 0 party, 1 box: 1 when a Pokémon is there */
int tb_import_judge(const TbData* d, const TbImport* im, int area, int box, int slot, const TbReceiver* r, int to_xd, uint8_t* out,
                    char problems[][160], int max, char notes[][160], int* nnotes);   /* problems (0: out has its bytes) */
void tb_import_save(const TbImport* im, TbSave* s);   /* the file as a save to look through (tb_save_free frees it)  */
int tb_cap_evs(int evs[6]);   /* save-import.js judge's EV cap: over 510 in all, scaled down to 510 in place; returns the old total, 0 when untouched */

/* ---- e-Reader cards (ecards.js list): the .raw dumps in a folder, in name order, with the levels the save has won */
typedef struct {
    char file[64], name[96], trainer[48], level_names[3][40];
    int stadium, series, number, levels, won[3], next;   /* next: the level that plays next, -1 none (every level won) */
} TbEcard;
int tb_ecard_list(const char* folder, const char* dat_path, TbEcard* out, int max);   /* Colosseum's save: how many cards */
int tb_ecard_list_plain(const char* folder, const uint8_t* plain, size_t plain_len, TbEcard* out, int max);

