#!/usr/bin/env python3
"""The fast return in host/types.c's forget_unknown (port patch 99zf) against the function without it: the function's text
is taken from the patched file (argv[1]) and run on a stand-in game, random slots, both switches. Same bytes, same calls of
pokemonWazaCreate. Prints a C file."""
import sys
s = open(sys.argv[1]).read()
body = s[s.index('static void forget_unknown('):s.index('void colo_types_forget_unknown_moves(void)')]
assert 'COLO_MOVE_CHECK_FAST' in body
fn = lambda name, env: body.replace('forget_unknown(', name + '(').replace('getenv("COLO_MOVE_CHECK_FAST")', env).replace('static int fast = -1;', 'static int fast = -1; fast = -1;')
print(r'''
#define __SWITCH__ 1
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint32_t gptr;
enum { POKEMON_MOVES = 0x78, SP_LEVEL_MOVES = 0xBA, ST_SPECIES = 0x6E, ST_MOVE = 0x7F, SPECIES_ROW = 0x10C, SPECIES_TABLE = 0x400 };
static u8 mem[65536];
static int valid, lie, packs, created;
#define G(p) (mem + (p))
static u16 rd16(gptr p) { return (u16)(mem[p] << 8 | mem[p + 1]); }
static u32 rd32(gptr p) { (void)p; return 0x1000; }
static void colo_log(const char* f, ...) { (void)f; }
static u32 pokemonCheckValid(gptr p) { (void)p; return valid; }
static u32 pokemonGetStatus(gptr p, u32 a, u32 field, u32 k) { (void)a; return field == ST_SPECIES ? 1 : (u32)rd16(p + POKEMON_MOVES + k * 4) ^ (u32)lie; }
static void pokemonWazaCreate(gptr p, u32 slot, u32 w) { (void)p; (void)slot; created = (int)w; }
int colo_packs_brings_move(u32 m) { return packs && m % 7 == 0; }
''')
print(fn('with_fast', 'NULL'))
print(fn('without', '"0"'))
print(r'''
int main(void)
{
    static u8 before[65536], want[65536];
    long changed = 0;
    srand(1);
    for (int it = 0; it < 200000; it++) {
        const gptr p = 0x2000;
        const u32 count = 355;
        for (int k = 0; k < 4; k++) {
            u16 v = rand() % 3 ? (u16)(rand() % count) : rand() % 2 ? (u16)(count + rand() % 100) : 0;
            mem[p + POKEMON_MOVES + k * 4] = (u8)(v >> 8); mem[p + POKEMON_MOVES + k * 4 + 1] = (u8)v;
            mem[p + POKEMON_MOVES + k * 4 + 2] = (u8)rand();
        }
        valid = rand() % 5 != 0; lie = rand() % 10 == 0 ? 1 << (rand() % 10) : 0; packs = rand() % 4 == 0;
        memcpy(before, mem, sizeof mem);
        created = 0; without(p, count, "t"); int c = created; memcpy(want, mem, sizeof mem);
        changed += memcmp(before, want, sizeof mem) != 0;
        memcpy(mem, before, sizeof mem);
        created = 0; with_fast(p, count, "t");
        assert(created == c && !memcmp(mem, want, sizeof mem));
    }
    with_fast(0, 355, "t");
    assert(changed > 1000);
    printf("movecheck: PASS (200000 Pokemon, %ld changed, the same with and without)\n", changed);
    return 0;
}''')
