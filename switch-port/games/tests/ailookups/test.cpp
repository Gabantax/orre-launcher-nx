/* Prints what the AI's lookups return, a digest for each group; run.sh compares the two builds' prints. */
#include <dolphin/types.h>
#include <game/pcret.h>
#include <game/statusval.h>
#include <game/fightfloor.h>
#include <game/pxdvs/app/fight/fightData.h>
#include <game/pxdvs/app/pokemon/pokemon.hpp>
#include <game/pxdvs/app/fight/fightTrainerData.h>
#define FightJoutai FloorJoutai   /* (each header has its own) */
#include <game/pxdvs/app/fight/fightFloorData.h>
#undef FightJoutai

struct Gamedata;
extern "C" {
int printf(const char*, ...);
void* memset(void*, int, __SIZE_TYPE__);
void* fightTargetGetPtr(u16 slotType, void* ptr, u16 type);
u16 fightTargetGetTragetPtrToRelativeFightTargetId(void* ptr, void* target, u16 type);
PCRET(u8) fightEncountDataBiosGetFightType(FightEncountData* data);
u32 gamedataAttestCheckValid(Gamedata* ptr);
const char* pokemonDB_GetName(u16 id);
FIGHT_FLOOR* fightFloorGetNowPtr(void);
void fightSetFightResultId(u16 value);
u32 heroCheckValid(struct Hero* hero);
bool pokemonCheckValid(Pokemon*);
bool fightPokemonCheckValid(FightPokemon*);
bool fightOutPokemonCheckValid(FightOutPokemon*);
bool fightOutPokemonCheckFightOut(FightOutPokemon*);
PCRET(u16) figthOutPokemonGetPokemonDataId(FightOutPokemon*);
typedef s32 (*LoopFunc)(FightOutPokemon*, u16, void*);
u8 fightFloorLoopValidFightOutPokemon(FIGHT_FLOOR*, LoopFunc, void*, u8);
extern u32* fight_encount_data_number;
extern FightEncountData* fight_encount_data;
}

static u8* floorMem;
static FightEncountData encounts[4];
static u32 encountNumber = 4;
static FightTypeData types[6] = {{0, 6, 1}, {1, 6, 2}, {2, 3, 1}, {0, 9, 2}, {7, 6, 2}, {1, 0, 9}};
static u32 typeNumber = 5;   /* the sixth: id == number, which fightTypeDataBiosGetPtr lets through */
static u8 species[600 * 0x200];
static u32 speciesNumber = 412;
static int swapped;

extern "C" {
u32* fight_type_data_number = &typeNumber;
FightTypeData* fight_type_data = types;
u32* pokemon_data_number = &speciesNumber;
struct PokemonData* pokemon_data = (struct PokemonData*)species;
struct FightTargetData { u8 kid, relativeFlag; u16 pad; void* buff; };
extern FightTargetData fight_target_data[];
FightTargetData fight_target_data[0x1e];
u32 fight_target_data_number = 0x1e;
u32* fight_encount_data_number = &encountNumber;
FightEncountData* fight_encount_data = encounts;
unsigned int colo_gen6_ally_slot(unsigned int side, unsigned int j) { return j >= 2 ? j : j ^ ((swapped >> side) & 1); }
}

static unsigned rs = 7;
static unsigned rnd(unsigned n) { rs = rs * 1103515245u + 12345u; return (rs >> 16) % n; }
static unsigned long long h = 1469598103934665603ull, calls, hits;
static void put(unsigned long long v) { calls++; hits += v != 0; for (int i = 0; i < 8; i++) { h = (h ^ (v >> (i * 8) & 255)) * 1099511628211ull; } }
static void place(void* p) { put(p ? (unsigned long)p - (unsigned long)floorMem + 1 : 0); }
static void show(const char* n) { printf("%s: %llu calls, %llu not 0, digest %016llx\n", n, calls, hits, h); calls = hits = 0; }

static s32 seen(FightOutPokemon* p, u16 type, void* data) { put((unsigned long)p - (unsigned long)floorMem); put(type); return --*(int*)data != 0; }

static void some(Pokemon* p)
{
    static const u16 id[8] = {1, 25, 0x19C, 0x19B, 411, 412, 0, 65535};
    p->dataID = rnd(12) ? 1 + rnd(411) : id[rnd(8)];
    for (int i = 0; i < 4; i++) p->attest.unk[i] = rnd(24) ? 1 + rnd(255) : 0;
    p->flags.bits.fusei = !rnd(12);
    p->flags.bits.tamago = !rnd(12);
    p->hp = rnd(4) ? rnd(300) : 0;
    p->condition = rnd(12);
}

static void battles(void)
{
    FIGHT_FLOOR* f = (FIGHT_FLOOR*)floorMem;
    static Pokemon moto[24];
    for (int round = 0; round < 200000; round++) {
        f->encountDataId = rnd(16) ? rnd(4) : rnd(6);
        fightSetFightResultId(rnd(16) ? 0 : rnd(4));
        for (int s = 0; s < 2; s++) {
            f->sides[s].fightSideDataId = rnd(16);
            for (int t = 0; t < 2; t++) {
                FightTrainer* tr = (FightTrainer*)&f->sides[s].fightTrainer[t];
                u16* name = (u16*)tr->hero;
                tr->fightTrainerDataId = rnd(16);
                for (int i = 0; i < 11; i++) name[i] = 1 + rnd(0xFFFE);
                /* a control code, and no end within the name, are the message system's to read: its end is after them */
                if (!rnd(12)) name[rnd(11)] = 0xFFFF;
                name[rnd(3) ? 1 + rnd(10) : 0] = 0;
                name[10] = rnd(20) ? 0 : 65; name[11] = 0;
                tr->hero[0x8E0] = rnd(8) ? rnd(2) : rnd(256);
                put(heroCheckValid((struct Hero*)tr->hero));
                for (int k = 0; k < 2; k++) {
                    FightPokemon* fp = &tr->fightPokemon[k];
                    FightOutPokemon* o = &tr->fightoutPokemon[k];
                    Pokemon* m = &moto[s * 4 + t * 2 + k];
                    some(m); some(&fp->pokemonBuff);
                    fp->motoPokemon = rnd(20) ? m : 0;
                    fp->entryId = (s16)(rnd(12) ? rnd(6) : -1);
                    fp->hokakuFlag = rnd(8) ? 0 : rnd(3);
                    o->kizetuFlag = rnd(8) ? 0 : rnd(3);
                    o->fightPokemon = rnd(20) ? fp : 0;
                    f->fightOutPokemon[s * 4 + t * 2 + k] = rnd(6) ? o : 0;
                    put(pokemonCheckValid(m)); put(fightPokemonCheckValid(fp)); put(fightOutPokemonCheckValid(o));
                    put(fightOutPokemonCheckFightOut(o)); put(figthOutPokemonGetPokemonDataId(o));
                }
            }
        }
        for (int ary = 0; ary < 2; ary++) {
            int left = 1 + rnd(8);
            put(fightFloorLoopValidFightOutPokemon(round & 1 ? f : 0, seen, &left, ary));
        }
    }
    put(pokemonCheckValid(0)); put(fightPokemonCheckValid(0)); put(fightOutPokemonCheckValid(0));
    put(fightOutPokemonCheckFightOut(0)); put(figthOutPokemonGetPokemonDataId(0));
}

extern "C" int run(void)
{
    floorMem = (u8*)fightFloorGetNowPtr();
    for (int i = 0; i < 4; i++) { encounts[i].trainer = types[i].type; encounts[i].pokemon = types[i].fightoutPokemonNum; encounts[i].entry = types[i].entryPokemonNum; }
    static void* at[512];
    int n = 0;
    at[n++] = 0;
    at[n++] = floorMem;
    at[n++] = &typeNumber;
    for (int s = 0; s < 2; s++) {
        u8* side = floorMem + 0x14 + s * FIGHT_SIDE_SIZE;
        at[n++] = side; at[n++] = side + 4;
        for (int t = 0; t < 3; t++) {   /* one more of each than there is: the bounds */
            u8* tr = side + 0x64 + t * FIGHT_TRAINER_SIZE;
            at[n++] = tr; at[n++] = tr + 8;
            for (int k = 0; k < 10; k++) at[n++] = tr + FIGHT_TRAINER_FIGHT_POKEMON + k * FIGHT_TRAINER_FIGHT_POKEMON_SIZE;
            for (int k = 0; k < 4; k++) at[n++] = tr + FIGHT_TRAINER_FIGHTOUT_POKEMON + k * FIGHT_TRAINER_FIGHTOUT_POKEMON_SIZE;
        }
    }
    for (int i = 0; i < 0x1e; i++) fight_target_data[i].relativeFlag = i >= 2 && i <= 0x10;
    for (swapped = 0; swapped < 4; swapped++)
        for (int type = 0; type < 8; type++)
            for (int p = 0; p < n; p++) {
                for (int slot = 0; slot < 0x11; slot++) place(fightTargetGetPtr(slot, at[p], type));
                for (int slot = 0x1e; slot < 0x24; slot++) place(fightTargetGetPtr(slot, at[p], type));
            }
    show("target");
    for (int type = 0; type < 6; type++)
        for (int p = 0; p < n; p++) for (int q = 0; q < n; q++) put(fightTargetGetTragetPtrToRelativeFightTargetId(at[p], at[q], type));
    show("relative");
    put(fightEncountDataBiosGetFightType(0));
    for (typeNumber = 0; typeNumber <= 6; typeNumber++)
        for (int v = 0; v < 10 * 12 * 12; v++) {
            FightEncountData e; memset(&e, 0, sizeof e);
            e.trainer = v % 10; e.pokemon = v / 10 % 12; e.entry = v / 120;
            put(fightEncountDataBiosGetFightType(&e));
        }
    show("fight type");
    put(gamedataAttestCheckValid(0));
    static const u8 b[5] = {0, 1, 2, 128, 255};
    for (int v = 0; v < 625; v++) {
        u8 a[8] = {b[v % 5], b[v / 5 % 5], b[v / 25 % 5], b[v / 125], 9, 9, 9, 9};
        put(gamedataAttestCheckValid((Gamedata*)a));
    }
    show("attest");
    unsigned x = 1;
    for (unsigned i = 0; i < sizeof species; i++) { x = x * 1103515245u + 12345u; species[i] = x >> 16; }
    for (int i = 0; i < 0x10000; i++) put((unsigned long)pokemonDB_GetName(i));
    show("name");
    typeNumber = 5;
    battles();
    show("battles");
    return 0;
}
