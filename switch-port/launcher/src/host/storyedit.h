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
#define SE_NAME 41

/* A Pokémon: species 0 is no Pokémon, or (shadow > 0) a version's place for the story's Shadow Pokémon, which the
 * version keeps in shadows. ability/nature/gender -1: random (null). */
typedef struct {
    int16_t species, level, item, moves[4], ability, nature, gender, ivs[6], evs[6], sm[4];
    int16_t shadow, row;
    uint8_t has_ivs, has_sm, add_shadow, shared;
} SeMember;

typedef struct { int id, national, gen, name_id, learn, nlearn; char name[40], abil[2][32]; } SeSpecies;
typedef struct { int id, shadow; char name[32]; } SeMove;
typedef struct { int id, price, coupons; char group[8], name[40]; } SeItem;
typedef struct { char key[16]; int deck, index, first, story; char cls[40], name[40], shared[160]; SeMember team[SE_TEAM]; } SeTrainer;
typedef struct { int id, fixed, nrows, rows[16]; SeMember member; char note[160]; } SeShadow;
typedef struct { int id, kind, locked, n; char name[64]; uint16_t items[SE_MAX_SHOP_ITEMS]; } SeShop;
typedef struct { int t[2]; char with[96]; } SeStage;   /* t: trainers (t[1] -1: none), the battle and the one once its Shadow Pokémon is snagged */
typedef struct { char name[40], cls[40]; int stage, nstage, area, room; } SeCard;
typedef struct { char name[64]; int card, ncard, area; } SeRoom;
typedef struct { char name[64]; int other, room, nroom; } SeArea;
typedef struct { int rules, gens[3], hidden, nspecies, nmoves, nitems; int *species, *moves, *items; } SeChoice;
typedef struct { int key; const uint8_t* bytes; } SeRaw;

typedef struct {
    char game[12];
    int xd, iv_random, ability_random, ev_max;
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
    int16_t shadow_index[SE_MAX_SHADOW_ID];   /* a Shadow id's place in shadows, or -1 */
    int16_t* species_index; int16_t* move_index; int16_t* item_index;   /* by id (65536 each), or -1 */
    int16_t* pair;   /* a trainer's paired one (a stage's other), or -1 */
} SeData;

typedef struct { int item, price, coupons; } SePrice;
typedef struct {
    char id[44], name[SE_NAME];
    long long created, updated;
    SeMember (*teams)[SE_TEAM]; uint8_t* has_team;   /* by trainer */
    SeMember shadows[SE_MAX_SHADOW_ID]; uint8_t has_shadow[SE_MAX_SHADOW_ID];
    uint16_t shop_items[SE_MAX_SHOPS][SE_MAX_SHOP_ITEMS]; int shop_n[SE_MAX_SHOPS]; uint8_t has_shop[SE_MAX_SHOPS];
    SePrice* prices; int nprices;
} SeVersion;
typedef struct { SeVersion* v[SE_MAX_VERSIONS]; int n; char active[44]; } SeStore;

/* what a play's settings give the game: the disc's and these later ones (compileEdits's `available`) */
typedef struct { uint8_t *species, *moves, *items; int hidden; } SeAvail;

int se_load(SeData* d, const char* path, char* why, size_t why_n);
void se_free(SeData* d);
int se_trainer(const SeData* d, const char* key);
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
int se_store_merge(const SeData* d, SeStore* s, const char* path);     /* the PC's (import.txt): the versions not here yet; how many */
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
typedef struct { int trainers, shadows, shops, prices; } SeSummary;
SeSummary se_summarize(const SeData* d, const SeVersion* v);
