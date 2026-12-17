/* Shadowtrade on the Switch, part 1: what a save does when a Shadow Pokémon leaves it or comes into it. The PC launcher's
 * src/shadow-entries.js and the Shadowtrade parts of src/save-pokemon.js (shadowAccepts, offerProblem, takeFrom, giveTo,
 * restoreTo, outgoing, mergeXdRecord), byte for byte: a save edited here and one edited on the PC end up alike, which
 * launcher/test/shadowtrade-pool-test.sh checks against the PC's code.
 *
 * Scope on purpose: the PC's LiveGame/liveAccess (a running game over the launcher link) is left out, as every exit of a
 * game ends the Switch launcher's process; only the card (the game closed) is ever edited, which is cardAccess.
 *
 * What this file does NOT do is read or write the card file itself (Colosseum's scramble, XD's cipher, boxes 4 to 32 in
 * their bank files, forms as rows): that is the card layer (teambuild.c TbCard). It fills a ShCtx from its copy, calls
 * these, and writes its copy back. ShCtx is the PC's ctx: the plain bytes the game would load, in the form-row form the
 * PC's cardCopies gives. The entries past the save's tables are kept here, in the file beside the save (.shadows),
 * which sh_side_read/sh_side_write read and write with the PC's own format and hash. Nothing here edits a save in
 * place on the card: a failed write must not lose a Pokémon, so files are replaced by stepping the old one aside (Horizon's
 * rename() does not replace a file). */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define SH_COLO_SIZE 0x138   /* a Pokémon as Colosseum keeps it */
#define SH_XD_SIZE 0xc4      /* ... as XD does */
#define SH_XD_RECORD 0x48    /* XD's record for each Shadow id */
#define SH_PARTY 6
#define SH_SIDE_FIRST 0x100  /* entry ids from here on live in the file beside the save */
#define SH_SIDE_MAX 2048
#define SH_NONE 0xffffffffu

typedef struct {
    int xd;
    uint8_t* plain; size_t plain_n;   /* Colosseum: the slot as the card lays it out; XD: the deciphered pack */
    uint8_t* extra; size_t extra_n;   /* boxes 4 to 32 (Colosseum) or 9 to 32 (XD) as the card layer holds them; NULL: none (not owned) */
    uint8_t* side; size_t side_n;     /* the entries past the tables (malloc'd, grown here; sh_ctx_free frees it) */
    uint32_t hero, pc_box, dark, day_care, chamber;   /* XD: where each section is in plain (SH_NONE: absent) */
} ShCtx;
void sh_ctx_free(ShCtx* c);           /* frees side only */

enum { SH_AREA_PARTY, SH_AREA_BOX };
typedef struct { int area, box, slot; } ShPlace;
typedef struct { uint32_t species, rnd, trainer; } ShIdentity;

/* the result of sh_give / sh_restore */
enum { SH_OK, SH_ALREADY, SH_FULL, SH_ENTRIES };
typedef struct { ShPlace at; int entry; /* the entry id given, or -1 */ } ShGiven;
typedef struct {
    ShPlace at;
    uint8_t bytes[SH_COLO_SIZE];      /* as it left the save (size by ctx->xd) */
    uint8_t record[SH_XD_RECORD]; int has_record;
    int entry;                        /* the traded-in entry it was on (freed), or -1 */
} ShTaken;

/* which kind of Shadow a species is (shadowtradeKind): the game's own, Generation 4, 5-6, 7, or none (a pack's) */
enum { SH_KIND_NONE, SH_KIND_BASE, SH_KIND_LATER, SH_KIND_GEN6, SH_KIND_GEN7 };
int sh_kind(int xd, int species);

/* every Pokémon a Shadow id can be on (slots, the day care, XD's Purify Chamber): fn gets its bytes; the card layer turns forms with it */
void sh_each(ShCtx* c, void (*fn)(uint8_t* bytes, void* arg), void* arg);

/* the story id a traded-in Pokémon on this Shadow id came from, or 0 when the id isn't an entry of a traded-in one (withEntry) */
int sh_story_id(ShCtx* c, int shadow_id);

/* the card layer's view of a context: how many boxes it has, the bytes of one slot (NULL: not there), XD's record for a Shadow id */
int sh_nboxes(const ShCtx* c);
uint8_t* sh_slot(const ShCtx* c, int area, int box, int slot);
uint8_t* sh_record(ShCtx* c, int id);

/* why the Pokémon at a place can't go to Shadowtrade (offerProblem), or NULL when it can */
const char* sh_offer_problem(ShCtx* c, int area, int box, int slot);

/* the Shadow ids the save can take a Pokémon of (shadowAccepts): none while no entry is free; n written to out, how many */
int sh_accepts(ShCtx* c, int* out, int max);

/* findPokemon: where an identity is (hint first), 1 found */
int sh_find(ShCtx* c, const ShIdentity* id, const ShPlace* hint, ShPlace* out);
/* takeFrom: 1 taken, 0 this copy doesn't have it */
int sh_take(ShCtx* c, const ShIdentity* id, const ShPlace* hint, ShTaken* out);
/* the copy to send (outgoing): a traded-in one with its story id again; out_record may be NULL */
void sh_outgoing(ShCtx* c, const uint8_t* bytes, const uint8_t* record, uint8_t* out_bytes, uint8_t* out_record);
/* giveTo: a received Pokémon (its story id N) onto an entry of its own. record: XD's, from the sender (required for XD) */
int sh_give(ShCtx* c, const uint8_t* bytes, const uint8_t* record, ShGiven* out);
/* restoreTo: one of the save's own story Shadows back as it was (a cancelled trade) */
int sh_restore(ShCtx* c, const uint8_t* bytes, ShGiven* out);
/* mergeXdRecord (exposed for the tests): out = B's record for the received Pokémon */
void sh_merge_xd_record(const uint8_t* b, const uint8_t* a, int n, int party, int box, int next_index, uint8_t* out);

/* ---- the file beside the save (<save>.shadows) and the stamp that names its entries */
uint64_t sh_side_hash(const uint8_t* bytes, size_t n);       /* the game's hash of the entries in use, | 1 */
size_t sh_side_used(const ShCtx* c);                          /* the entries in use: c->side trimmed to its last non-zero entry */
uint64_t sh_stamp_read(const ShCtx* c);                       /* 0: none */
int sh_stamp_write(ShCtx* c, uint64_t hash);                  /* 1 written */
/* the entries a save's stamp names: 1 read into c->side (malloc'd), 0 the file doesn't have them (c->side empty) */
int sh_side_load(ShCtx* c, const char* save_dir);
typedef struct { uint64_t hash; const uint8_t* data; size_t n; } ShSideAdd;
/* the file again: the entries the save's copies name (keep) and the new ones, up to 6; 1 written */
int sh_side_write(const char* save_dir, int xd, const ShSideAdd* added, int nadded, const uint64_t* keep, int nkeep);
