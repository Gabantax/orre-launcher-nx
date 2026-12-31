/* The Story editor on the Switch (launcher.c's Story editor page): the PC launcher's (src/story-edits.js,
 * src/story-editor-page.js) in C, without SDL so switch-port/launcher/test/storyedit-test.sh checks it on a PC against
 * the launcher's own compileEdits. What it edits is read from <game dir>/story/data.txt, which switch-port/sd-extras.js
 * writes from the player's disc (story-data.js); the versions are kept in story/versions.txt, and the chosen one is
 * compiled at each Play into story-edits.txt for the game (host/storyedits.c, COLO_STORY_EDITS). */
#pragma once
#include <stdint.h>
#include <stddef.h>

#define SE_TEAM 6
#define SE_MAX_SHOPS 32
#define SE_MAX_SHOP_ITEMS 100
#define SE_MAX_SHADOW_ID 256
#define SE_MAX_VERSIONS 50
#define SE_NAME_UNITS 40   /* a version's name, as the PC counts it (UTF-16 units) */
#define SE_NAME 121        /* ... in UTF-8 */
#define SE_MAX_CHEST 128   /* a chest's id (the field's item boxes are numbered below 128) */
#define SE_MAX_TM 51       /* TM01-50 */
#define SE_MAX_SPOT 8
#define SE_MAX_VISITORS 32
#define SE_QUOTE 88        /* a battle quote's line: 28 letters, up to 3 bytes each, UTF-8 */

/* Whether the game takes battle quotes, shiny opponents, chests, TMs and Poké Spots (main.js onlineFeatures storyExtras).
 * A game without them reads row, team, dark, shadow, addshadow, shop and price lines only; the editor keeps the other
 * edits either way. se_load starts SeData.extras with it. */
#ifdef __SWITCH__
#include "launcher_text.h"   /* (LNC_GAME_*: what the pinned game can do, gen.js) */
#define SE_GAME_EXTRAS LNC_GAME_STORYEXTRAS
#ifndef SE_XD_GAME_EXTRAS    /* (the Orre Launcher's is XD's own launcher_text.h value: orre/build.sh; it has Colosseum's header) */
#define SE_XD_GAME_EXTRAS SE_GAME_EXTRAS
#endif
#else                        /* (the PC tests: everything on) */
#define SE_GAME_EXTRAS 1
#define SE_XD_GAME_EXTRAS 1
#endif

/* A Pokémon: species 0 is no Pokémon, or (shadow > 0) a version's place for the story's Shadow Pokémon, which the
 * version keeps in shadows. ability/nature/gender -1: random (null). */
typedef struct {
    int16_t species, level, item, moves[4], ability, nature, gender, ivs[6], evs[6], sm[4];
    int16_t shadow, row;
    uint8_t has_ivs, has_sm, add_shadow, shared, shiny;
} SeMember;

typedef struct { int id, national, gen, name_id, learn, nlearn; char name[40], abil[2][32]; } SeSpecies;
typedef struct { int id, shadow; char name[32]; } SeMove;
/* group: later items' ("gen4", "mega", ...), the Game Corner's "machines" (a TM, whose move it is) and "balls"; kind: the disc's item type
 * (a chest holds 1, 2, 3, 4 and 6); bag: a Bag item only, never held (the Game Corner's) */
typedef struct { int id, price, coupons, move, kind, bag; char group[12], name[40]; } SeItem;
typedef struct { int id, item, count; char name[48]; } SeChest;
typedef struct { int id, move; char name[8]; } SeTm;
typedef struct { int id, n; uint16_t species[SE_MAX_VISITORS]; char name[48]; } SeSpot;
typedef struct { char key[16]; int deck, index, first, story, model; char cls[40], name[40], shared[160]; SeMember team[SE_TEAM]; } SeTrainer;
typedef struct { int id, fixed, nrows, rows[16]; SeMember member; char note[160]; } SeShadow;
typedef struct { int id, kind, locked, n; char name[64]; uint16_t items[SE_MAX_SHOP_ITEMS]; } SeShop;
typedef struct { int t[2]; char with[96]; } SeStage;   /* t: trainers (t[1] -1: none), the battle and the one once its Shadow Pokémon is snagged */
typedef struct { char name[40], cls[40]; int stage, nstage, area, room; } SeCard;
typedef struct { char name[64]; int card, ncard, area; } SeRoom;
typedef struct { char name[64]; int other, room, nroom; } SeArea;
typedef struct { int rules, gens[3], hidden, nspecies, nmoves, nitems; int *species, *moves, *items; } SeChoice;
typedef struct { int key; const uint8_t* bytes; } SeRaw;
/* competitive movesets (story-edits.js competitiveSets; data.txt's K and J lines, older ones have none): a species' moves of an
 * era and the levels they are learned at, most used first (at, n: pairs in SeData.sets); a battle rule's era, attacking
 * moves and those that can make the user's own partner faint */
typedef struct { int era, species, at, n; } SeSet;
typedef struct { int rules, era, nattack, npartner; int *attack, *partner; } SeSetRules;

typedef struct {
    char game[12];
    int xd, iv_random, ability_random, ev_max;
    int extras;   /* the game takes the field edits (SE_GAME_EXTRAS); the test sets it */
    int mints;    /* the Nature mints switch is on: se_avail has them (they need no battle rules) */
    SeChest* chests; int nchests; SeTm* tms; int ntms; SeSpot* spots; int nspots;
    SeSpecies* species; int nspecies, ndisc_species;
    int16_t (*learn)[2]; int nlearn;
    SeMove* moves; int nmoves, ndisc_moves;
    SeItem* items; int nitems, ndisc_items;
    SeTrainer* trainers; int ntrainers;
    SeShadow* shadows; int nshadows;
    SeShop shops[SE_MAX_SHOPS]; int nshops;
    int deck_count[8];
    SeRaw* raw; int nraw; uint8_t* blob;
    SeArea* areas; int nareas; SeRoom* rooms; int nrooms; SeCard* cards; int ncards; SeStage* stages; int nstages;
    SeChoice* choices; int nchoices;
    SeSet* setlists; int nsetlists; int16_t (*sets)[2]; int nsets; SeSetRules* setrules; int nsetrules;
    int16_t shadow_index[SE_MAX_SHADOW_ID];   /* a Shadow id's place in shadows, or -1 */
    int16_t* species_index; int16_t* move_index; int16_t* item_index;   /* by id (65536 each), or -1 */
    int16_t* pair;   /* a trainer's paired one (a stage's other), or -1 */
} SeData;

typedef struct { int item, price, coupons; } SePrice;
typedef struct { int trainer; char line[3][SE_QUOTE]; } SeQuote;   /* a trainer's three lines: before the battle, when it wins, when it loses ("" the original) */
typedef struct {
    char id[44], name[SE_NAME];
    long long created, updated;
    SeMember (*teams)[SE_TEAM]; uint8_t* has_team;   /* by trainer */
    SeMember shadows[SE_MAX_SHADOW_ID]; uint8_t has_shadow[SE_MAX_SHADOW_ID];
    uint16_t shop_items[SE_MAX_SHOPS][SE_MAX_SHOP_ITEMS]; int shop_n[SE_MAX_SHOPS]; uint8_t has_shop[SE_MAX_SHOPS];
    SePrice* prices; int nprices;
    SeQuote* quotes; int nquotes;
    uint16_t chest_item[SE_MAX_CHEST]; uint8_t chest_count[SE_MAX_CHEST];   /* by chest id; item 0: not edited */
    uint16_t tm_move[SE_MAX_TM];                                            /* by TM number; 0: not edited */
    uint8_t spot_n[SE_MAX_SPOT]; uint16_t spot_species[SE_MAX_SPOT][SE_MAX_VISITORS];   /* by spot id; 0 visitors: not edited */
    long long imported;   /* the PC's `updated` this version last took from import.txt (versions.txt "i"); 0: never */
} SeVersion;
typedef struct { SeVersion* v[SE_MAX_VERSIONS]; int n; char active[44]; } SeStore;

/* what a play's settings give the game: the disc's and these later ones (compileEdits's `available`) */
typedef struct { uint8_t *species, *moves, *items; int hidden, extras; int rules; } SeAvail;

int se_load(SeData* d, const char* path, char* why, size_t why_n);
void se_free(SeData* d);
int se_trainer(const SeData* d, const char* key);
int se_member_species(const SeData* d, int species);   /* an edit's number in this game (XD: Bonsly, Munchlax) */
const SeSpecies* se_species(const SeData* d, int id);
const SeMove* se_move(const SeData* d, int id);
const SeItem* se_item(const SeData* d, int id);
const SeShadow* se_shadow(const SeData* d, int id);

/* the available sets for battle rules and the later generations' Pokémon (gens: 4, 6, 7 on); 0 when no V line matches */
int se_avail(const SeData* d, SeAvail* a, int rules, int g4, int g6, int g7);
void se_avail_free(SeAvail* a);

SeVersion* se_version_new(const SeData* d, const char* name);
SeVersion* se_version_copy(const SeData* d, const SeVersion* from, const char* name);
void se_version_free(SeVersion* v);
int se_store_load(const SeData* d, SeStore* s, const char* path);      /* 0: none there */
/* the PC's (import.txt): a new id is added; a known one is replaced when the PC changed it since it was last taken and the
 * Switch didn't, or (both changed) goes in beside it as "<name> (PC)", id "<id>-pc", so no edit is lost; a PC version
 * already taken changes nothing. How many were added or replaced. */
int se_store_merge(const SeData* d, SeStore* s, const char* path);
int se_store_save(const SeData* d, const SeStore* s, const char* path);
void se_store_free(SeStore* s);
SeVersion* se_store_active(const SeStore* s);
void se_unique_name(const SeStore* s, const char* base, char* out, size_t n);

/* compileEdits: the file for the game, malloc'd (NULL on no memory); changes: its lines past the two first */
char* se_compile(const SeData* d, const SeVersion* v, const SeAvail* a, int* changes);

/* the editor (story-editor-page.js) */
int se_same(const SeMember* a, const SeMember* b);   /* memberFields equal (both empty: equal) */
const SeMember* se_member_of(const SeData* d, const SeVersion* v, int t, int k);   /* what the version has at t's place k (NULL: none) */
const SeMember* se_original_of(const SeData* d, int t, int k);
SeMember* se_member_to_change(const SeData* d, SeVersion* v, int t, int k);   /* a Shadow Pokémon's is the version's shadows' */
SeMember* se_team_for(const SeData* d, SeVersion* v, int t);
int se_teams_match(const SeData* d, const SeVersion* v, int a, int b);
int se_linked_partner(const SeData* d, const SeVersion* v, int t, int k, const uint8_t* unlinked);   /* -1: none */
void se_mirror(const SeData* d, SeVersion* v, int t, int partner, int k);
void se_level_up_moves(const SeData* d, int species, int level, int16_t out[4]);
void se_new_member(const SeData* d, const SeVersion* v, int t, SeMember* m);
int se_trainer_edited(const SeData* d, const SeVersion* v, int t);
int se_shadow_edited(const SeData* d, const SeVersion* v, int id);
int se_added_shadows(const SeData* d, const SeVersion* v);
int se_added_limit(const SeData* d);
int se_shop_items(const SeData* d, const SeVersion* v, int shop, const uint16_t** items);
int se_shop_edited(const SeData* d, const SeVersion* v, int shop);
void se_shop_set(SeVersion* v, int shop, const uint16_t* items, int n);
void se_item_price(const SeData* d, const SeVersion* v, int item, int* price, int* coupons);
void se_set_price(const SeData* d, SeVersion* v, int item, int price, int coupons);
void se_reset_trainer(const SeData* d, SeVersion* v, int t, int partner);

/* the field (story-editor-page.js fieldView, normalizeExtras): quotes, chests, TMs, Poké Spots */
void se_quote_clean(const char* in, char* out, size_t n);   /* quoteText: only the letters a battle window shows, at most 28 */
const char* se_quote_of(const SeVersion* v, int t, int slot);   /* "" when none */
int se_quote_set(const SeData* d, SeVersion* v, int t, int slot, const char* text);   /* cleaned; the trainer's edit goes when all three are empty */
int se_quoted(const SeVersion* v, int t);
int se_chest_chestable(const SeItem* it);   /* chestItem: an ordinary item box may hold it */
void se_chest_get(const SeData* d, const SeVersion* v, int i, int* item, int* count);   /* the version's, or the disc's, of d->chests[i] */
void se_chest_set(const SeData* d, SeVersion* v, int i, int item, int count);           /* equal to the disc's: not an edit */
int se_chest_edited(const SeVersion* v, int id);   /* by the chest's id */
int se_tm_get(const SeData* d, const SeVersion* v, int i);                               /* the move of d->tms[i] */
void se_tm_set(const SeData* d, SeVersion* v, int i, int move);
int se_tm_edited(const SeVersion* v, int id);      /* by the TM's number */
int se_spot_get(const SeData* d, const SeVersion* v, int i, const uint16_t** species);  /* the version's visitors, else the disc's */
int se_spot_edited(const SeVersion* v, int id);    /* by the spot's id */
int se_spot_add(const SeData* d, SeVersion* v, int i, int species);                      /* 0: it is there, or 32 are */
void se_spot_remove(const SeData* d, SeVersion* v, int i, int k);
void se_spot_reset(const SeData* d, SeVersion* v, int i);
typedef struct { int trainers, shadows, shops, prices, quotes, spots, chests, tms; } SeSummary;
SeSummary se_summarize(const SeData* d, const SeVersion* v);

/* "Use competitive moves" (competitive-moves.js): whether the species has a list under a's battle rules, and the four moves
 * for a member of trainer t; 0: none it can know */
int se_has_set(const SeData* d, const SeAvail* a, int species);
int se_competitive_moves(const SeData* d, const SeVersion* v, const SeAvail* a, int t, const SeMember* m, int16_t out[4]);

/* a version's values as normalizeVersion keeps them; se_normalize_member: one member (shadow: a story Shadow Pokémon's edit) */
void se_normalize_member(const SeData* d, SeMember* m, int shadow);
void se_normalize_version(const SeData* d, SeVersion* v);
void se_name_cut(const char* in, int units, char* out, size_t n);   /* the first UTF-16 units of a UTF-8 name, no letter cut in two */

/* a version as the PC launcher's own file, both ways (storyshare.c) */
char* se_export_text(const SeData* d, const SeVersion* v, long long now_ms);   /* exportVersion as main.js writes it; malloc'd */
void se_export_name(const char* name, const char* game, char* out, size_t n);  /* the file name main.js offers */
SeVersion* se_import_text(const SeData* d, const SeStore* s, const char* text, size_t len, char* why, size_t why_n);   /* importVersion; NULL: why */

/* "Your run" (story-edits.js parseRunTeams, runTeams; main.js storyRunView): the trainers' Pokémon as the game last wrote them
 * for the save's run (COLO_STORY_TEAMS) */
typedef struct {
    SeMember (*teams)[SE_TEAM]; uint8_t* has_team;      /* by trainer */
    SeMember shadows[SE_MAX_SHADOW_ID]; uint8_t has_shadow[SE_MAX_SHADOW_ID];
    uint8_t decks[8];                                   /* the decks a file was there for (Colosseum: 0) */
    int files;
    long long when;                                     /* the newest file's time, seconds */
} SeRun;
/* file: COLO_STORY_TEAMS; seed, options, gens: the save's run ("00000000", 0, 0: none); key: COLO_STORY_TEAMS_KEY. NULL: no
 * memory; files 0: none of this run and these settings yet */
SeRun* se_run_read(const SeData* d, const char* file, const char* seed, int options, int gens, const char* key);
void se_run_free(SeRun* r);
const SeMember* se_run_member(const SeRun* r, int t, int k);   /* NULL: none there, or no team of this trainer */
