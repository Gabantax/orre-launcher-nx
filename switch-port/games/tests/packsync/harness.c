/* Gate test of port patches 99zzzzzn-host-switch-packs-sync-on-change and -box-walk: host/pokemonpacks.c, mechanics.c, types.c,
 * species.c and evolutions.c as the game links them, built once with __SWITCH__ (the patch's gate and box walk) and once
 * without (the code as it was), run on a stand-in game: a packs file with later-generation Pokemon and moves, rules,
 * Fairy types, base stats and evolutions, common_rel's tables at a fixed home, a party, eight PC boxes and the Day-Care.
 * Each step is one pad read (colo_pokemon_packs_sync); between steps the game does what changes the syncs' inputs:
 * links common_rel again (its tables the disc's again at the same address, the prolog publishing them at once or a
 * few pad reads later), lends a move row (a Z-Move's name, Crafty Shield's flag) and gives it back, gets the sound
 * table copied, hands a Pokemon a move past the table. After every step the memory the syncs touch is hashed and
 * printed: run.sh compares the two builds' lines. PACKSYNC_STRAY=1 also writes a species row behind the syncs' back
 * (a writer the gate does not know): there the builds must differ, or the comparison proves nothing. */
#include "colo.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

u8* colo_test_mem;
void colo_test_bad_address(gptr a) { fprintf(stderr, "packsync: address %08x outside the test's memory\n", a); abort(); }
void colo_log(const char* fmt, ...) { (void)fmt; }

/* the game's addresses (host/pokemonpacks.c, packcries.c) */
enum {
    SPECIES_TABLE = 0x80478F94u, SPECIES_COUNT = 0x80478F90u, MOVE_TABLE = 0x80478DFCu, MOVE_COUNT = 0x80478DF8u,
    FACE_TABLE = 0x80478E74u, FACE_COUNT = 0x80478E70u, FUNC_TABLE = 0x8035C430u, FUNC_COUNT = 0x80478B50u,
    SOUND_TABLE = 0x80478FACu, SOUND_COUNT = 0x80478FA8u,
    SPECIES_SIZE = 0x11C, MOVE_ROW = 0x38, FACE_ROW = 8, FUNC_ROW = 0x14, POKEMON = 0x138, POKEMON_MOVES = 0x78,
    RETAIL_SPECIES = 413, RETAIL_MOVES = 358, RETAIL_FACES = 413,
    /* common_rel's home (host/rel.c places a module at a fixed address) */
    REL = 0x81C00000u, R_SPECIES = REL, R_SPECIES_N = REL + 0x20000, R_MOVES = REL + 0x21000, R_MOVES_N = REL + 0x26000,
    R_FACES = REL + 0x27000, R_FACES_N = REL + 0x28000, REL_END = REL + 0x29000,
    SOUND_RETAIL = 0x81D00000u, SOUND_COPY = 0x81D01000u,
    LOW = 0x81000000u, LOW_END = 0x81C00000u,
    SAVE = 0x80600000u, HERO = SAVE, PC = SAVE + 0x1000, BOXES = 8, BOX = 0x24A4, CARE = SAVE + 0x20000, SAVE_END = SAVE + 0x21000,
    ZMOVE = 33, CRAFTY = 45, BAD_BOX = 7
};

static u64 rng = 0x9E3779B97F4A7C15ull;
static u32 rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (u32)(rng >> 16); }

static u32 low_next = LOW;
gptr colo_low_alloc(u32 size)
{
    gptr a = low_next;
    low_next += (size + 31) & ~31u;
    if (low_next > LOW_END) { fprintf(stderr, "packsync: low memory used up\n"); abort(); }
    return a;
}

/* ---- the game's functions the syncs call ---- */
u32 colo_rel_links;   /* (host/rel.c's: the old build doesn't read it) */
static u32 z_lent, crafty_lent;
u32 colo_gen6_z_row_lent(void) { return z_lent; }
u32 colo_gen6_crafty_lent(void) { return crafty_lent; }
extern int colo_packs_tables_settled __attribute__((weak));
static long settled_calls;
void colo_gen4_sync(void) { if (&colo_packs_tables_settled && colo_packs_tables_settled) settled_calls++; }
/* host/packcries.c's: the sound table copied once the game has published it and its count */
void colo_pack_cries_sync(u16 (*voice_of)(u32 species)) { (void)voice_of; if (rd32(SOUND_TABLE) == SOUND_RETAIL && rd32(SOUND_COUNT)) wr32(SOUND_TABLE, SOUND_COPY); }
u16 colo_pack_cry_voice_of(u32 species, u16 base) { (void)base; return rd32(SOUND_TABLE) == SOUND_COPY ? (u16)(0x200 + species) : 0; }
void colo_pack_cries_load(const u8* d, u32 n) { (void)d; (void)n; }
u32 colo_move_doc_bytes(u32 units) { return (units + 1) * 2; }
int colo_pack_form_faces_count(void) { return 0; }
int colo_pack_form_boxes_count(void) { return 0; }
void colo_pack_looks_own_reader(void* read) { (void)read; }
u32 colo_pack_looks_add(u32 first, u16 handles_from, void* make) { (void)first; (void)handles_from; (void)make; return 0; }
void colo_preload_progress(const char* t, const char* n, unsigned long long d, unsigned long long all) { (void)t; (void)n; (void)d; (void)all; }
void colo_preload_done(void) {}
void colo_form_rows_load(const u8* d, u32 n) { (void)d; (void)n; }

gptr savedataGetStatus(u32 index, u32 type) { (void)index; return type == 2 ? HERO : type == 3 ? PC : type == 11 ? CARE : 0; }
gptr heroBiosGetPokemonPtr(gptr hero, u16 slot) { return slot < 6 ? hero + slot * POKEMON : 0; }
s8 pcboxGetNbPokemonBox(void) { return BOXES; }
/* box + 0x14 + slot * 0x138 (the game's), but the last box answers 0 for its last slot: the walk asks each slot there */
gptr getPokemon__5PCBOXFScSc(gptr base, s8 box, s8 slot)
{
    if (!base) base = PC;
    if (box < 0 || box >= BOXES || slot < 0 || slot >= 30 || (box == BAD_BOX && slot == 29)) return 0;
    return base + (u32)box * BOX + (u32)slot * POKEMON + 0x14;
}
u32 pokemonCheckValid(gptr p) { return rd16(p) != 0; }
u32 pokemonGetStatus(gptr p, u32 a, u32 field, u32 k) { (void)a; return field == 0x6E ? rd16(p) : field == 0x7F ? rd16(p + POKEMON_MOVES + k * 4) : 0; }
void pokemonWazaCreate(gptr p, u32 slot, u32 move) { wr16(p + POKEMON_MOVES + slot * 4, (u16)move); wr8(p + POKEMON_MOVES + slot * 4 + 2, 35); }

/* ---- the packs file ---- */
static u8 file[1 << 20];
static u32 fn;
static void put8(u32 v) { file[fn++] = (u8)v; }
static void put16(u32 v) { put8(v >> 8); put8(v); }
static void put32(u32 v) { put16(v >> 16); put16(v); }
static void pad4(void) { while (fn & 3) put8(0); }
static void randoms(u32 n) { for (u32 i = 0; i < n; i++) put8(rnd()); }
static u32 chunk_at;
static void chunk(u32 tag) { put32(tag); chunk_at = fn; put32(0); }
static void chunk_end(void) { u32 size = fn - chunk_at - 4; file[chunk_at] = (u8)(size >> 24); file[chunk_at + 1] = (u8)(size >> 16); file[chunk_at + 2] = (u8)(size >> 8); file[chunk_at + 3] = (u8)size; pad4(); }

enum { NPACK = 40, NNEW = 20 };
static u32 pack_species(u32 i) { return i < 12 ? 252 + i : RETAIL_SPECIES + (i - 12); }
static u32 some_species(void) { return rnd() % 3 ? 1 + rnd() % 411 : pack_species(rnd() % NPACK); }
static void make_file(const char* path)
{
    put32(0x43504B4D); put32(2); put32(7); put32(0);
    chunk(0x53504543);   /* SPEC */
    put32(NPACK);
    for (u32 i = 0; i < NPACK; i++) {
        put16(pack_species(i)); put16(1); put16(3); put16(i % 5 == 0);
        randoms(SPECIES_SIZE); put16('A'); put16('b' + i % 20); put16('c'); pad4();
        for (int a = 0; a < 6; a++) put32(0);
    }
    chunk_end();
    chunk(0x4D4F5645);   /* MOVE */
    put32(NNEW);
    for (u32 i = 0; i < NNEW; i++) {
        put16(RETAIL_MOVES + i); put16(2); put16(2); put16(i % 3 ? 1 + rnd() % 354 : 0);
        randoms(MOVE_ROW); put16('M'); put16('v'); put16('D'); put16('c'); pad4();
    }
    chunk_end();
    chunk(0x4D454348);   /* MECH: generation 7, the split, 4 categories, 30 moves' rows (Z-Move's and Crafty Shield's lent rows among them), 50 Pokemon's abilities */
    put8(7); put8(0); put8(0); put8(0); put32(1); put16(4); put16(30); randoms(4);
    for (u32 i = 0; i < 30; i++) { put16(i == 0 ? ZMOVE : i == 1 ? CRAFTY : 1 + rnd() % 354); put16(0); randoms(MOVE_ROW); }
    put16(50); put16(0);
    for (u32 i = 0; i < 50; i++) { put16(some_species()); put8(rnd() % 120); put8(rnd() % 120); }
    chunk_end();
    chunk(0x54595045);   /* TYPE */
    put8(1); put8(19); put16(0); put16(40); put16(20);
    for (u32 i = 0; i < 40; i++) { put16(some_species()); put8(rnd() % 19); put8(rnd() % 19); }
    for (u32 i = 0; i < 20; i++) { put16(i < 4 ? RETAIL_MOVES + i : 1 + rnd() % 354); put8(rnd() % 19); put8(0); }
    chunk_end();
    chunk(0x53504348);   /* SPCH */
    put32(30);
    for (u32 i = 0; i < 30; i++) { put16(some_species()); put8(1); put8(0); for (int k = 0; k < 6; k++) put16(rnd() % 200); randoms(0); }
    chunk_end();
    chunk(0x53504558);   /* SPEX */
    put32(10);
    for (u32 i = 0; i < 10; i++) { put16(some_species()); put16(1 + rnd() % 300); }
    chunk_end();
    chunk(0x524F5753);   /* ROWS */
    put32(40); put32(0);
    for (u32 i = 0; i < 40; i++) { put16(some_species()); put16(0); randoms(5 * 6 + 2 + 20 * 4); }
    chunk_end();
    FILE* f = fopen(path, "wb");
    if (!f || fwrite(file, 1, fn, f) != fn || fclose(f)) { perror(path); exit(1); }
}

/* ---- the game ---- */
static u8 disc[REL_END - REL];   /* common_rel's tables as the disc has them */
static void link_rel(int publish)
{
    memcpy(G(REL), disc, sizeof disc);
    colo_rel_links++;
    if (!publish) return;
    wr32(SPECIES_TABLE, R_SPECIES); wr32(SPECIES_COUNT, R_SPECIES_N);
    wr32(MOVE_TABLE, R_MOVES); wr32(MOVE_COUNT, R_MOVES_N);
    wr32(FACE_TABLE, R_FACES); wr32(FACE_COUNT, R_FACES_N);
}
static gptr any_pokemon(void)
{
    u32 k = rnd() % 20;
    if (k < 6) return HERO + k * POKEMON;
    if (k == 6) return CARE + 8;
    return PC + (rnd() % BOXES) * BOX + (rnd() % 30) * POKEMON + 0x14;
}
static void make_pokemon(gptr p, u32 count)
{
    memset(G(p), 0, POKEMON);
    if (rnd() % 4 == 0) return;   /* an empty slot */
    wr16(p, (u16)some_species());
    for (u32 k = 0; k < 4; k++) if (k == 0 || rnd() % 3) { wr16(p + POKEMON_MOVES + k * 4, (u16)(1 + rnd() % (count - 1))); wr8(p + POKEMON_MOVES + k * 4 + 2, rnd()); }
}

static u64 hash_range(u64 h, gptr from, gptr to)
{
    const u8* p = G(from);
    for (u32 i = 0; i + 8 <= to - from; i += 8) { u64 v; memcpy(&v, p + i, 8); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
    return h;
}

int main(int argc, char** argv)
{
    if (argc < 2) { fprintf(stderr, "usage: harness <temp dir>\n"); return 2; }
    const int stray = getenv("PACKSYNC_STRAY") && !strcmp(getenv("PACKSYNC_STRAY"), "1");
    colo_test_mem = calloc(1, COLO_TEST_MEM_SIZE);
    char path[512];
    snprintf(path, sizeof path, "%s/packs.bin", argv[1]);
    make_file(path);
    setenv("COLO_POKEMON_PACKS", path, 1);
    /* the disc's tables, the game's function rows, the save */
    for (u32 i = 0; i < sizeof disc; i++) disc[i] = (u8)rnd();
    memset(disc + (R_SPECIES_N - REL), 0, 0x1000); disc[R_SPECIES_N - REL + 2] = RETAIL_SPECIES >> 8; disc[R_SPECIES_N - REL + 3] = RETAIL_SPECIES & 0xFF;
    memset(disc + (R_MOVES_N - REL), 0, 0x1000); disc[R_MOVES_N - REL + 2] = RETAIL_MOVES >> 8; disc[R_MOVES_N - REL + 3] = RETAIL_MOVES & 0xFF;
    memset(disc + (R_FACES_N - REL), 0, 0x1000); disc[R_FACES_N - REL + 2] = RETAIL_FACES >> 8; disc[R_FACES_N - REL + 3] = RETAIL_FACES & 0xFF;
    for (u32 i = 0; i < RETAIL_MOVES * FUNC_ROW; i++) wr8(FUNC_TABLE + i, (u8)rnd());
    wr32(FUNC_COUNT, RETAIL_MOVES);
    for (u32 i = 0; i < 6; i++) make_pokemon(HERO + i * POKEMON, RETAIL_MOVES);
    for (u32 b = 0; b < BOXES; b++) for (u32 i = 0; i < 30; i++) make_pokemon(PC + b * BOX + i * POKEMON + 0x14, RETAIL_MOVES);
    wr8(CARE, 1); make_pokemon(CARE + 8, RETAIL_MOVES);
    extern void colo_pokemon_packs_init(void);
    extern void colo_pokemon_packs_sync(void);
    colo_pokemon_packs_init();
    memcpy(G(REL), disc, sizeof disc);   /* (common_rel is read; its prolog publishes the tables at step 20) */

    int publish_at = 20, steps = 1500;
    u8 z_was[4], crafty_was;
    long events[6] = { 0 };
    for (int step = 0; step < steps; step++) {
        if (step == publish_at) { link_rel(1); publish_at = -1; }
        if (step > 20) {
            u32 r = rnd() % 1000;
            if (r < 12) { link_rel(1); events[0]++; }                                   /* linked again, published at once */
            else if (r < 18 && publish_at < 0) { link_rel(0); publish_at = step + 1 + (int)(rnd() % 3); events[1]++; }   /* linked; the prolog a few pad reads later */
            else if (r < 30) {                                                           /* a Z-Move lends its move's name, then gives it back */
                gptr row = rd32(MOVE_TABLE) + ZMOVE * MOVE_ROW + 4;
                if (!z_lent) { memcpy(z_was, G(row), 4); wr32(row, 0xC0DE0000u | rnd() % 0xFFFF); z_lent = ZMOVE; }
                else { memcpy(G(row), z_was, 4); z_lent = 0; }
                events[2]++;
            } else if (r < 42) {                                                         /* Crafty Shield lends a move Protect's flag */
                gptr row = rd32(MOVE_TABLE) + CRAFTY * MOVE_ROW + 0x0E;
                if (!crafty_lent) { crafty_was = rd8(row); wr8(row, 1); crafty_lent = CRAFTY; }
                else { wr8(row, crafty_was); crafty_lent = 0; }
                events[3]++;
            } else if (r < 70) {                                                         /* a Pokemon with a move the game hasn't */
                gptr p = any_pokemon();
                if (!rd16(p)) wr16(p, (u16)some_species());
                const u32 moves = rd32(rd32(MOVE_COUNT));
                wr16(p + POKEMON_MOVES + (rnd() % 4) * 4, (u16)(rnd() % 2 ? moves + rnd() % 50 : RETAIL_MOVES + rnd() % NNEW));
                events[4]++;
            } else if (r < 120) make_pokemon(any_pokemon(), rd32(rd32(MOVE_COUNT)));     /* a Pokemon caught, moved, traded */
            else if (stray && r < 130) { wr8(rd32(SPECIES_TABLE) + some_species() * SPECIES_SIZE + 0x30, (u8)rnd()); events[5]++; }
        }
        if (step > 20 && step % 25 == 0) {   /* a save loaded: a move past the table in a slot of each box, a different slot each time */
            const u32 moves = rd32(rd32(MOVE_COUNT));
            for (u32 b = 0; b < BOXES; b++) {
                gptr p = PC + b * BOX + ((u32)step / 25 % 30) * POKEMON + 0x14;
                wr16(p, (u16)some_species());
                wr16(p + POKEMON_MOVES + (rnd() % 4) * 4, (u16)(moves + rnd() % 50));
            }
            events[4]++;
        }
        if (step == 300) wr32(SOUND_TABLE, SOUND_RETAIL);   /* soundInit publishes the sound table, then its count */
        if (step == 304) wr32(SOUND_COUNT, SOUND_RETAIL + 0x800);
        colo_pokemon_packs_sync();
        u64 h = 0xCBF29CE484222325ull;
        h = hash_range(h, 0x80478000u, 0x8047A000u);
        h = hash_range(h, REL, REL_END);
        h = hash_range(h, LOW, low_next);
        h = hash_range(h, SAVE, SAVE_END);
        printf("%d %016llx\n", step, (unsigned long long)h);
    }
    fprintf(stderr, "packsync: %d pad reads, %ld with the rows settled; links %ld, late prologs %ld, Z-Move lends %ld, Crafty Shield %ld, bad moves %ld, stray writes %ld\n",
            steps, settled_calls, events[0], events[1], events[2], events[3], events[4], events[5]);
    return 0;
}
