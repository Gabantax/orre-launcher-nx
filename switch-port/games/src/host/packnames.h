/* packnames.h (Switch): the later generations' names in the game's language. The launcher's file (COLO_POKEMON_PACKS)
 * names them in English; a language pack (COLO_LANGUAGE, host/language.c) translates only the disc's own. Beside the
 * generations files, names/<code>.txt (made on the player's PC from their own 3DS ROM: switch-port/rom-names.py,
 * sd-extras.js --names; the Orre Launcher's Pokedex reads the same files, launcher/src/host/ui/dexlang.h) has lines
 * "N<tab>English<tab>translation", and M for a move (cut to 12 letters, its spaces and dashes given up first: TAUSENDPFEIL). A pack Pokemon whose English is there gets the translation, written as the language
 * pack writes the disc's names: capitals, German's Ä Ö Ü and Spanish's Ñ kept, ß as SS, other accents left off (the French pack's
 * SALAMECHE), ’ as ', cut to the game's 10 letters as the launcher cuts the English (a cut English name, CRABOMINAB or
 * FLETCHINDR, finds the one line whose English has its letters in order). A translation with a letter the game's fonts
 * lack (past Latin-1) keeps the English. Without a language pack, or without the file, nothing changes. Included by
 * host/pokemonpacks.c and host/xd/packs.c (make_names). Self-contained (stdio, stdlib, string);
 * launcher/test/packnames-test.sh tests it on the PC. */
#ifndef COLO_PACKNAMES_H
#define COLO_PACKNAMES_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PN_MAX_UNITS = 32,     /* a pack name's longest (the packs' readers refuse longer) */
       PN_GAME_UNITS = 10,     /* a name the game holds: 10 letters, as the launcher cuts the English (CRABOMINAB) */
       PN_MOVE_UNITS = 12,     /* a move's: 12, as the disc's (src/generations.js newMoves) */
       PN_TEXT_UNITS = 16 };   /* an added ability's or item's, as wide as the longest English one (POWER OF ALCHEMY) */
typedef struct { char key[40]; unsigned short tr[PN_MAX_UNITS]; unsigned char tr_n; } PnEntry;

/* English as it is matched: small ASCII letters and digits, other bytes as they are, no spaces, dashes, dots or
 * apostrophes (' and ’): the packs' TURTWIG, MIME JR. and the file's Turtwig, Mime Jr. meet (as dexlang.h dl_key) */
static void pn_key(const char* en, char* out, size_t n)
{
    size_t k = 0;
    for (const unsigned char* s = (const unsigned char*)en; *s && k + 1 < n; s++) {
        if (*s == ' ' || *s == '-' || *s == '.' || *s == '\'') continue;
        if (s[0] == 0xe2 && s[1] == 0x80 && s[2] == 0x99) { s += 2; continue; }
        out[k++] = (char)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
    }
    out[k] = 0;
}

/* a letter as the language pack writes a name's: capitals, Ä Ö Ü Ñ (and ß) kept, other accents off; 0 for none the
 * game's fonts have */
static unsigned pn_game_char(unsigned u)
{
    if (u >= 'a' && u <= 'z') return u - 32;
    if (u < 0x80) return u;
    if (u == 0x2019) return '\'';
    if (u > 0xFF) return 0;
    if (u >= 0xE0 && u != 0xF7 && u != 0xFF) u -= 0x20;   /* small to capital (ß stays) */
    switch (u) {
    case 0xC4: case 0xD6: case 0xDC: case 0xD1: case 0xDF: return u;   /* Ä Ö Ü Ñ ß (pn_encode: SS) */
    case 0xC0: case 0xC1: case 0xC2: case 0xC3: case 0xC5: return 'A';
    case 0xC7: return 'C';
    case 0xC8: case 0xC9: case 0xCA: case 0xCB: return 'E';
    case 0xCC: case 0xCD: case 0xCE: case 0xCF: return 'I';
    case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD8: return 'O';
    case 0xD9: case 0xDA: case 0xDB: return 'U';
    case 0xDD: case 0xFF: return 'Y';
    }
    return u >= 0xA0 ? u : 0;
}

/* a translation (UTF-8) as the game's 16-bit codes: their count, 0 if a letter can't be shown or it is too long */
static unsigned pn_encode(const char* s, unsigned short* out, unsigned most)
{
    unsigned n = 0;
    for (const unsigned char* c = (const unsigned char*)s; *c;) {
        unsigned u = *c++;
        if ((u & 0xE0) == 0xC0 && (c[0] & 0xC0) == 0x80) u = (u & 0x1F) << 6 | (c[0] & 0x3F), c += 1;
        else if ((u & 0xF0) == 0xE0 && (c[0] & 0xC0) == 0x80 && (c[1] & 0xC0) == 0x80)
            u = (u & 0x0F) << 12 | (c[0] & 0x3F) << 6 | (c[1] & 0x3F), c += 2;
        else if (u >= 0x80) return 0;   /* a 4-byte letter or a stray byte */
        unsigned g = pn_game_char(u);
        if (!g) return 0;
        if (g == 0xDF && n < most) out[n++] = 'S', g = 'S';   /* ß in capitals: SS, as the disc writes MÄSSIG */
        if (n < most) out[n++] = (unsigned short)g;
    }
    return n;
}

/* a move's: one too long for the game gives up its spaces and dashes before its last letters */
static unsigned pn_encode_move(const char* s, unsigned short* out)
{
    unsigned short all[PN_MAX_UNITS];
    unsigned n = pn_encode(s, all, PN_MAX_UNITS), k = 0;
    for (unsigned i = 0; i < n && k < PN_MOVE_UNITS; i++)
        if (n <= PN_MOVE_UNITS || (all[i] != ' ' && all[i] != '-')) out[k++] = all[i];
    return k;
}

/* the file's lines of `section` (N Pokemon, M moves, A abilities, I items), sorted by key; *count of them. NULL without a file or a line. */
static int pn_cmp(const void* a, const void* b) { return strcmp(((const PnEntry*)a)->key, ((const PnEntry*)b)->key); }
static PnEntry* pn_load(const char* path, char section, int* count)
{
    *count = 0;
    FILE* f = path ? fopen(path, "rb") : NULL;
    if (!f) return NULL;
    int cap = 0, n = 0;
    PnEntry* list = NULL;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        if (line[0] != section || line[1] != '\t') continue;
        char* en = line + 2;
        char* tr = strchr(en, '\t');
        if (!tr) continue;
        *tr++ = 0;
        tr[strcspn(tr, "\r\n")] = 0;
        if (!*en || !*tr) continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 1024;
            PnEntry* grown = (PnEntry*)realloc(list, (size_t)cap * sizeof *list);
            if (!grown) break;
            list = grown;
        }
        PnEntry* e = &list[n];
        pn_key(en, e->key, sizeof e->key);
        unsigned k = section == 'M' ? pn_encode_move(tr, e->tr) : pn_encode(tr, e->tr, section == 'N' ? PN_GAME_UNITS : PN_TEXT_UNITS);
        if (!k || !e->key[0]) continue;   /* (kept in English) */
        e->tr_n = (unsigned char)k;
        n++;
    }
    fclose(f);
    if (!n) { free(list); return NULL; }
    qsort(list, (size_t)n, sizeof *list, pn_cmp);
    *count = n;
    return list;
}

/* 16-bit codes as UTF-8, up to n - 1 bytes */
static void pn_utf8(const unsigned short* units, unsigned count, char* out, size_t n)
{
    size_t k = 0;
    for (unsigned i = 0; i < count && k + 4 < n; i++) {
        const unsigned u = units[i];
        if (u < 0x80) out[k++] = (char)u;
        else if (u < 0x800) { out[k++] = (char)(0xC0 | u >> 6); out[k++] = (char)(0x80 | (u & 0x3F)); }
        else { out[k++] = (char)(0xE0 | u >> 12); out[k++] = (char)(0x80 | (u >> 6 & 0x3F)); out[k++] = (char)(0x80 | (u & 0x3F)); }
    }
    out[k] = 0;
}

/* names/<code>.txt beside the generations file `packs` */
static void pn_path(const char* packs, const char* code, char* out, size_t n)
{
    const char* slash = packs ? strrchr(packs, '/') : NULL;
    if (!slash || !code || !*code) { out[0] = 0; return; }
    snprintf(out, n, "%.*s/names/%s.txt", (int)(slash - packs), packs, code);
}

/* The line of a pack name (UTF-16 big-endian, `units` long) in `list`, or NULL. A name of the game's full 10 letters may be
 * the launcher's cut of a longer one: then the one line whose English starts with it. */
static const PnEntry* pn_find(const PnEntry* list, int count, const unsigned char* name_be, unsigned units)
{
    char en[PN_MAX_UNITS * 3 + 4], key[40];
    unsigned short all[PN_MAX_UNITS];
    if (units > PN_MAX_UNITS) units = PN_MAX_UNITS;
    for (unsigned i = 0; i < units; i++) all[i] = (unsigned short)(name_be[i * 2] << 8 | name_be[i * 2 + 1]);
    pn_utf8(all, units, en, sizeof en);
    pn_key(en, key, sizeof key);
    if (!list || !key[0]) return NULL;
    PnEntry probe;
    memset(&probe, 0, sizeof probe);
    memcpy(probe.key, key, sizeof probe.key);
    const PnEntry* hit = (const PnEntry*)bsearch(&probe, list, (size_t)count, sizeof *list, pn_cmp);
    if (hit || units < PN_GAME_UNITS) return hit;
    /* the launcher's 10 letters of a longer name (12 at most): its start (CRABOMINAB) or its letters in order
     * (FLETCHINDR), with the same first 6; only when one line has them */
    const PnEntry* only = NULL;
    for (int i = 0; i < count; i++) {
        const char* a = key;
        const char* b = list[i].key;
        size_t bn = strlen(b);
        if (bn <= strlen(a) || bn > 12 || strncmp(a, b, 6)) continue;
        for (; *a && *b; b++) if (*a == *b) a++;
        if (*a) continue;
        if (only) return NULL;
        only = &list[i];
    }
    return only;
}

/* The line of a pack move's name. The launcher shortens a long one by hand (HYPRSPC HOLE, THOUS.WAVES): it is then the one
 * line whose English starts with the same letter and has its letters in order. */
static const PnEntry* pn_find_move(const PnEntry* list, int count, const unsigned char* name_be, unsigned units)
{
    char en[PN_MAX_UNITS + 1], key[40];
    if (units > PN_MAX_UNITS) return NULL;
    for (unsigned i = 0; i < units; i++) en[i] = name_be[i * 2] ? '?' : (char)name_be[i * 2 + 1];   /* (all ASCII) */
    en[units] = 0;
    pn_key(en, key, sizeof key);
    if (!strcmp(key, "sparklearia")) strcpy(key, "sparklingaria");   /* (reworded, not shortened) */
    if (!list || !key[0]) return NULL;
    const PnEntry* only = NULL;
    for (int i = 0; i < count; i++) if (!strcmp(key, list[i].key)) return &list[i];
    if (units + 1 < PN_MOVE_UNITS) return NULL;   /* (a short name is no shortened one) */
    for (int i = 0; i < count; i++) {
        const char *a = key, *b = list[i].key;
        if (*a != *b) continue;
        for (; *a && *b; b++) if (*a == *b) a++;
        if (*a) continue;
        if (only) return NULL;
        only = &list[i];
    }
    return only;
}

/* A name of the packs file (UTF-16 big-endian) replaced by its translation, which is written to `to` (PN_MAX_UNITS * 2 bytes) */
static int pn_put(const PnEntry* e, unsigned char* to, const unsigned char** name, unsigned short* name_n)
{
    if (!e) return 0;
    for (unsigned k = 0; k < e->tr_n; k++) { to[k * 2] = (unsigned char)(e->tr[k] >> 8); to[k * 2 + 1] = (unsigned char)e->tr[k]; }
    *name = to;
    *name_n = e->tr_n;
    return 1;
}

#endif
