/* games/tests/itemnames/run.sh */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32, gptr;
static u8 mem[0x1000];   /* game memory, big-endian */
__attribute__((unused)) static u8 rd8(gptr a) { return mem[a]; }
static u16 rd16(gptr a) { return (u16)(mem[a] << 8 | mem[a + 1]); }
static u32 rd32(gptr a) { return (u32)rd16(a) << 16 | rd16(a + 2); }
static void w16(gptr a, u32 v) { mem[a] = (u8)(v >> 8); mem[a + 1] = (u8)v; }
static void w32(gptr a, u32 v) { w16(a, v >> 16); w16(a + 2, v); }
#define MSG_SYSTEM 0x10u
#define MSG_GROUPS (COLO_XD ? 4u : 8u)
#define GROUP_TAG (COLO_XD ? "US" : "LP")
static gptr groups[4]; static int ngroups;
#include "cut.inc"

/* a group of three messages, 0x1395 (Potion), 0x139E and 0x13A0, whose first letters are given */
static void group(gptr g, gptr next, u32 id, const char* tag, const char* letters)
{
    static const u32 keys[3] = {0x1395, 0x139E, 0x13A0};
    w16(g, id); w16(g + 4, 3); mem[g + 6] = (u8)tag[0]; mem[g + 7] = (u8)tag[1]; w32(g + 8, next);
    for (int i = 0; i < 3; i++) { w32(g + 0x10 + 8 * i, keys[i]); w32(g + 0x14 + 8 * i, 0x40 + 4 * i); w16(g + 0x40 + 4 * i, letters[i]); }
}
static int fails;
static void check(int ok, const char* what) { if (!ok) { fails++; printf("FAIL: %s\n", what); } }
static int letter(u32 key) { gptr t = colo_language_disc_text(key); return t ? rd16(t) : 0; }

int main(void)
{
    check(!letter(0x1395), "no message system yet: none");
    w32(MSG_SYSTEM, 0x20); w32(0x20 + MSG_GROUPS, 0x100);
    group(0x100, 0x200, 0, GROUP_TAG, "TSB");    /* the pack's, in front */
    group(0x200, 0x300, 1, GROUP_TAG, "xyz");    /* another id */
    group(0x300, 0x400, 0, COLO_XD ? "JP" : GROUP_TAG, COLO_XD ? "jjj" : "PSR");
    group(0x400, 0, 0, GROUP_TAG, "PSR");
    check(letter(0x1395) == 'T', "without a pack the first group counts, as in the game");
    groups[ngroups++] = 0x100;
    check(letter(0x1395) == 'P' && letter(0x139E) == 'S' && letter(0x13A0) == 'R', "under the pack: the disc's names");
    check(letter(0x101395) == 'x', "a key's top bits are its group's id");
    check(!letter(0) && !letter(0x1396), "none for a key nobody has");
    printf("%s: item names under a language pack (%s)\n", fails ? "FAIL" : "PASS", COLO_XD ? "XD" : "Colosseum");
    return fails != 0;
}
