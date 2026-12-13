/* Online battles' parties and rooms on the Switch: the PC launcher's team builder (src/team-sets.js, src/parties.js) and
 * room rules (src/formats.js) in C, without SDL, so switch-port/launcher/test/teambuild-test.sh checks it on a PC against
 * the launcher's own code. What a party is built from is read from ORRE_DIR/battle/data.txt, which switch-port/sd-extras.js
 * writes from the player's disc (team-data.js); the parties and room options are kept in ORRE_DIR/battle/online.txt
 * (both games share them, as the PC launcher does), and the PC's own (battle/import.txt) are added at the next start.
 * Species, moves and items are the game's numbers (Colosseum's), as the room and both games take them. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define TB_PARTY 6
#define TB_MAX_PARTIES 32
#define TB_NICK 10
#define TB_IDS 1024          /* species, moves and items are all below it (team-sets.js LATER) */

typedef struct { int16_t move; const char* how; } TbLearn;
typedef struct { int16_t slot, id; char name[32]; } TbAbility;
typedef struct {
    int id, national, gender, stats[6], nab, nlearn;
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
int tb_species_generation(int id), tb_move_generation(int id), tb_item_generation(int id);
int tb_genders(int ratio, char out[2]);       /* how many: 0, 1 or 2 */
void tb_stats(const int base[6], const TbSet* s, int level, int out[6]);
void tb_hidden_power(const int16_t ivs[6], const char** type, int* power);
uint32_t tb_personality(const TbSet* s, int ratio, int slot);
/* the set as the room's member (story-party.js wireMember): JSON array text */
void tb_wire(const TbSet* s, int ratio, int slot, char* out, size_t n);
void tb_nick_utf8(const TbSet* s, char* out, size_t n);
void tb_nick_set(TbSet* s, const char* utf8);   /* cleanNickname */
const char* tb_nature_label(int nature, char* buf, size_t n);

/* ---- room rules (formats.js) */
enum { TBF_CASUAL, TBF_ORRE, TBF_HOENN, TBF_GEN3OU, TBF_N };
enum { TBP_ANY, TBP_RESTRICTED, TBP_LEGENDS, TBP_OU };
enum { TBS_OFF, TBS_STADIUM, TBS_SMOGON };
typedef struct {
    int format, level, dbl, size, preview, pool, soul_dew, species_clause, item_clause, sleep, freeze, self_ko, last_mon,
        hide_hp, ohko, evasion, smogon_bans, legal, turn, battle, rules, fairy, stage;
} TbRules;
extern const char* const TB_FORMAT_IDS[TBF_N];
extern const char* const TB_FORMAT_NAMES[TBF_N];
extern const int TB_TURN_TIMES[8], TB_BATTLE_TIMES[8];
void tb_format_base(int format, TbRules* r);
void tb_rules_normalize(TbRules* r);
/* a room's rules from its JSON (normalized): 1, or 2 when the room changes its rules' mechanics (unsupported here) */
int tb_rules_parse(const char* json, TbRules* r);
int tb_rules_json(const TbRules* r, char* out, size_t n);
int tb_rules_line(const TbRules* r, char* out, size_t n);       /* 0: none (formats.js rulesLine null) */
void tb_describe(const TbRules* r, char* out, size_t n);         /* the room list's summary */
int tb_rules_text(const TbRules* r, char lines[][96], int max);  /* rulesText */
int tb_to_win(int best_of);

/* ---- the player's online setup (parties.js) */
typedef struct {
    char trainer[16], selected[41];
    int level, size, turn, battle, rules, best_of, listed, crossplay, fairy, format;
    TbRules custom[TBF_N];   /* each competitive format as the player changed it */
    TbParty parties[TB_MAX_PARTIES]; int n;
} TbOnline;
void tb_online_default(TbOnline* o);
int tb_online_load(TbOnline* o, const char* path);          /* 0: none there */
int tb_online_merge(TbOnline* o, const char* path);         /* the PC's: its parties not here yet (and everything, when new); how many */
int tb_online_save(const TbOnline* o, const char* path);
TbParty* tb_selected(TbOnline* o);                          /* the chosen party, when it has six */
void tb_room_rules(const TbOnline* o, TbRules* r);          /* roomRules */
void tb_new_party_id(const TbOnline* o, char* out, size_t n);
char* tb_trainer_name(const char* in, char* out, size_t n); /* parties.js trainerName */

/* why a party can't play these rules (formats.js problems, and parties.js rulesProblem): lines, how many */
int tb_problems(const TbData* d, const TbRules* r, const TbParty* p, char lines[][160], int max);

/* ---- Showdown's text (team-sets.js parseShowdown, formatShowdown) */
char* tb_showdown_text(const TbData* d, const TbParty* p, int level);   /* malloc'd */
int tb_showdown_parse(const TbData* d, const char* text, int generation, TbParty* out, char problems[][160], int max, int* nproblems);

/* ---- the Story party (story-party.js readStoryParty, wireMember): the party in the save that can battle. Shadow Pokémon
 * (until purified), eggs and Pokémon packs' own stay home, as on a PC. Forms kept as their base and form are their rows. */
#define TB_STORY "story"     /* TbOnline.selected when the Story party battles (parties.js STORY) */
#define TB_WIRE_NUMBERS 27
typedef struct {
    int n, left_out, packs_left_out;
    int level[TB_PARTY];
    int variant[TB_PARTY];      /* the look its save forces on it (0-255), or -1 (story-party.js wireVariants) */
    TbSet sets[TB_PARTY];       /* as the team builder sees them: names, sprites, a room's problems */
    long long num[TB_PARTY][TB_WIRE_NUMBERS];
    char wire[TB_PARTY][400];   /* each whole, as the room passes it on */
} TbStory;
/* Colosseum's pokemon_colosseum.dat, or XD's PokemonXD.dat (xd): 1 read; 0 no save there, or none with progress; -1 damaged (why) */
int tb_story_read(const char* dat_path, int xd, TbStory* s, char* why, size_t why_n);
/* a room for both games (crossplay.js storyMembers): which members go as they are (keep), and why each other stays home
 * (its first reason, in order); how many go */
int tb_story_cross(const TbData* d, const TbRules* r, const TbStory* s, int keep[TB_PARTY], char why[][160], int max, int* nwhy);
