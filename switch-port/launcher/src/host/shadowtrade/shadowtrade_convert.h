/* Shadowtrade, part 2a: a Pokémon of one game made the other's. The PC launcher's src/trade-convert.js (read, problems,
 * write) and src/shadow-convert.js (shadowFor, storyIdFor, shadowState) in C, byte for byte (launcher/test/
 * shadowtrade-convert-test.sh). A Pokémon is read into one form in Colosseum's numbering, checked against what the
 * receiving game takes, and written afresh in its layout; a Shadow keeps how full its heart gauge is, not the gauge's size.
 * The story table (shadowtrade_story.h) is made from src/generations/shadow-story.json by shadow-story-gen.js. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct { int id, shadow, pp, pp_ups; } ShMove;
typedef struct {
    int xd;
    int species;                       /* Colosseum's numbering */
    uint32_t rnd, ot_id, exp, condition_amari;
    uint8_t attest[4];
    int met_location, met_level, ball, ot_gender, level, hp, friendship, sheen, ribbon_spare, pokerus, egg, ability_slot, invalid;
    int flag_amari, markings, para1_amari, amari, event, shadow_id, shadow_now;
    uint16_t ot_name[11], nickname[11], nickname_org[11];
    ShMove moves[4]; int nmoves;
    int item;                          /* negative: a key item, none can travel */
    int stats[6], evs[6], ivs[6];
    uint8_t contest[5], ranks[5];
    uint8_t ribbons[12];
} ShMon;

/* what the receiving game takes (trade-convert.js problems' `receiver`) */
typedef struct {
    int xd;
    int later_pokemon, later_moves, later_items, gen6_pokemon, gen6_moves, gen6_items, gen7_pokemon, gen7_moves, gen7_items;
} ShReceiver;
typedef struct { const char* code; const char* text; } ShProblem;

int sh_read(int xd, const uint8_t* bytes, size_t n, ShMon* p);   /* 1, or 0: not this game's size */
int sh_problems(const ShMon* p, const ShReceiver* r, ShProblem* out, int max);
void sh_write(int xd, const ShMon* p, uint8_t* out);             /* SH_COLO_SIZE or SH_XD_SIZE bytes */

/* the numbers of the games */
int sh_species_to_colosseum(int xd, int id);
int sh_species_from_colosseum(int xd, int id);

typedef struct { uint8_t data[0x138]; uint8_t record[0x48]; int has_record; int story_id; } ShMade;
/* shadowFor: a Shadow Pokémon (from_xd's, with its record when XD) made to_xd's; 1, or 0 with the reason in err */
int sh_shadow_for(int from_xd, const uint8_t* data, size_t n, const uint8_t* record, size_t record_n, int to_xd, const ShReceiver* r,
    ShMade* out, char* err, size_t err_n);
int sh_story_id_for(int to_xd, int species, int level);
