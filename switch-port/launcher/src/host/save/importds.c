/* Import from a DS or 3DS save: see importds.h. The readers follow src/ds-save.js, gen5-save.js, gen6-save.js and gen7-save.js, the
 * Pokémon src/save-import.js (fromDs, fromLater, fromGen5, fromGen6, fromGen7, gamePersonality, laterAbility) and the first half of its
 * judge. Every lookup goes by the key the JS uses (a National number, a form's row + 10000), against tables made from the same files. */
#include "importds.h"
#include "bytes.h"
#include "words.h"   /* (its messages in the menu language) */
#include "teambuild.h"   /* tb_cap_evs: the EV cap, once for both imports */
#include "launcher_tables.h"   /* GROWTH_NAMES, DS_ORDERS (gen.js from the PC launcher) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ tables (import-data.js) */
#define NAT_MAX 11000    /* National numbers and forms' rows + 10000 (gen7.json's last: 10887) */
#define MOVE_MAX 1100
#define ITEM_MAX 2048
enum { GR_MEDIUM_FAST, GR_ERRATIC, GR_FLUCTUATING, GR_MEDIUM_SLOW, GR_FAST, GR_SLOW };   /* GROWTH_NAMES' order */
typedef struct {
    int has, has_y;
    char name[40];
    int growth;
    int stats[6];
    double gender;   /* -1 none, -2 genderless, else the percent female */
    int nab; char ab[3][32];
    int ny; char yab[3][32];
    char hidden[32];
} DsSpecies;
struct DsTables {
    DsSpecies* sp;                 /* NAT_MAX */
    int16_t pp[MOVE_MAX];          /* by National move number, -1 none */
    char a4[512][32], a6[512][32];
    uint16_t text[65536];          /* a DS character code's character, 0 none */
    int16_t d_item[ITEM_MAX], l_item[ITEM_MAX];
    int16_t gba_of_nat[1024], nat_of_gba[1024];
    uint8_t hidden_ok[1200], known[65536];
};

static int split(char* line, char* f[], int max)
{
    int n = 0;
    for (char* p = line; n < max;) {
        f[n++] = p;
        p = strchr(p, '\t');
        if (!p) break;
        *p++ = 0;
    }
    return n;
}
/* src into dst (n bytes), cut at a character's edge */
static void copy_utf8(char* dst, size_t n, const char* src)
{
    size_t k = strlen(src);
    if (k > n - 1) { k = n - 1; while (k && ((unsigned char)src[k] & 0xc0) == 0x80) k--; }
    memcpy(dst, src, k);
    dst[k] = 0;
}
static int split_pipe(char* s, char out[][32], int max)
{
    int n = 0;
    if (!strcmp(s, "-")) return 0;
    for (char* tok = strtok(s, "|"); tok && n < max; tok = strtok(NULL, "|")) snprintf(out[n++], 32, "%s", tok);
    return n;
}

DsTables* ds_tables_load(const char* path, char* why, size_t why_n)
{
    FILE* f = fopen(path, "rb");
    if (!f) { snprintf(why, why_n, words("Can't read %s."), path); return NULL; }
    DsTables* t = calloc(1, sizeof *t);
    t->sp = calloc(NAT_MAX, sizeof *t->sp);
    if (!t->sp) { fclose(f); free(t); snprintf(why, why_n, "Out of memory."); return NULL; }
    memset(t->pp, 0xff, sizeof t->pp); memset(t->d_item, 0, sizeof t->d_item);
    memset(t->gba_of_nat, 0, sizeof t->gba_of_nat); memset(t->nat_of_gba, 0, sizeof t->nat_of_gba);
    char line[1024];
    int header = 0;
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        char* w[8];
        const int nw = split(line, w, 8);
        if (!nw || !n) continue;
        if (!strcmp(w[0], "LI")) { header = nw > 1 && atoi(w[1]) == 1; continue; }
        if (!strcmp(w[0], "S") && nw >= 7) {
            const int nat = atoi(w[1]);
            if (nat < 0 || nat >= NAT_MAX) continue;
            DsSpecies* s = &t->sp[nat];
            s->has = 1; snprintf(s->name, sizeof s->name, "%s", w[2]);
            for (int g = 0; g < 6; g++) if (!strcmp(w[3], GROWTH_NAMES[g])) s->growth = g;
            char* st[6];
            char stats[64]; snprintf(stats, sizeof stats, "%s", w[4]);
            char* p = stats;
            for (int i = 0; i < 6; i++) { st[i] = p; p = strchr(p, ','); if (p) *p++ = 0; else p = stats + strlen(stats); s->stats[i] = atoi(st[i]); }
            s->gender = !strcmp(w[5], "-") ? -1 : !strcmp(w[5], "genderless") ? -2 : strtod(w[5], NULL);
            s->nab = split_pipe(w[6], s->ab, 3);
        } else if (!strcmp(w[0], "Y") && nw >= 3) {
            const int nat = atoi(w[1]);
            if (nat < 0 || nat >= NAT_MAX) continue;
            t->sp[nat].has_y = 1; t->sp[nat].ny = split_pipe(w[2], t->sp[nat].yab, 3);
        } else if (!strcmp(w[0], "H") && nw >= 3) {
            const int nat = atoi(w[1]);
            if (nat >= 0 && nat < NAT_MAX) snprintf(t->sp[nat].hidden, sizeof t->sp[nat].hidden, "%s", w[2]);
        } else if (!strcmp(w[0], "P") && nw >= 3) {
            const int nat = atoi(w[1]), gba = atoi(w[2]);
            if (nat > 0 && nat < 1024 && gba > 0 && gba < 1024) { t->gba_of_nat[nat] = (int16_t)gba; t->nat_of_gba[gba] = (int16_t)nat; }
        } else if (!strcmp(w[0], "V") && nw >= 3) {
            const int id = atoi(w[1]);
            if (id >= 0 && id < MOVE_MAX) t->pp[id] = (int16_t)atoi(w[2]);
        } else if ((!strcmp(w[0], "A4") || !strcmp(w[0], "A6")) && nw >= 3) {
            const int id = atoi(w[1]);
            if (id >= 0 && id < 512) snprintf(w[0][1] == '4' ? t->a4[id] : t->a6[id], 32, "%s", w[2]);
        } else if (!strcmp(w[0], "T") && nw >= 3) {
            const int code = atoi(w[1]);
            if (code >= 0 && code < 65536) t->text[code] = (uint16_t)strtoul(w[2], NULL, 16);
        } else if ((!strcmp(w[0], "D") || !strcmp(w[0], "L")) && nw >= 3) {
            const int id = atoi(w[1]);
            if (id >= 0 && id < ITEM_MAX) (w[0][0] == 'D' ? t->d_item : t->l_item)[id] = (int16_t)atoi(w[2]);
        } else if (!strcmp(w[0], "W") && nw >= 2) {
            const int id = atoi(w[1]);
            if (id >= 0 && id < 1200) t->hidden_ok[id] = 1;
        } else if (!strcmp(w[0], "K") && nw >= 2) t->known[strtoul(w[1], NULL, 16) & 0xffff] = 1;
    }
    fclose(f);
    if (!header) { ds_tables_free(t); snprintf(why, why_n, words("%s isn't a later-import file."), path); return NULL; }
    return t;
}
void ds_tables_free(DsTables* t)
{
    if (!t) return;
    free(t->sp);
    free(t);
}
static const DsSpecies* species_data(const DsTables* t, int nat)   /* speciesData(): null when the PC's tables have none */
{
    return nat >= 0 && nat < NAT_MAX && t->sp[nat].has ? &t->sp[nat] : NULL;
}

/* ------------------------------------------------------------------ numbers (save-import.js) */
#define LATER_OFFSET 26
#define FIRST_HOENN 277
#define LAST_HOENN 411
#define LAST_NATIONAL 721
#define GEN7_OFFSET 70
#define LAST_GEN7_NATIONAL 807
#define LAST_GEN7_ROW 887
#define DS_GAME 12
static int species_from_national(const DsTables* t, int n)
{
    if (n >= 1 && n <= 251) return n;
    if (n > 0 && n < 1024 && t->gba_of_nat[n]) return t->gba_of_nat[n];
    if (n >= 387 && n <= LAST_NATIONAL) return n + LATER_OFFSET;
    if (n >= 722 && n <= LAST_GEN7_NATIONAL) return n + GEN7_OFFSET;
    return 0;
}
static int national_of(const DsTables* t, int s)
{
    if (s >= 1 && s <= 251) return s;
    if (s >= FIRST_HOENN && s <= LAST_HOENN) return t->nat_of_gba[s];
    if (s >= 387 + LATER_OFFSET && s <= LAST_NATIONAL + LATER_OFFSET) return s - LATER_OFFSET;
    if (s >= 722 + LATER_OFFSET && s <= 765 + LATER_OFFSET) return s + 10000;
    if (s >= 722 + GEN7_OFFSET && s <= LAST_GEN7_NATIONAL + GEN7_OFFSET) return s - GEN7_OFFSET;
    if (s >= LAST_GEN7_NATIONAL + GEN7_OFFSET + 1 && s <= LAST_GEN7_ROW) return s + 10000;
    return 0;
}
static int move_from_national(int n) { return n >= 355 ? n + 3 : n; }
static int move_national(int id) { return id >= 358 ? id - 3 : id; }
static int max_pp(const DsTables* t, int id, int ups)
{
    const int n = move_national(id);
    return n >= 0 && n < MOVE_MAX && t->pp[n] >= 0 ? t->pp[n] * (5 + ups) / 5 : 0;
}

/* The games' region and language by the DS language (LANGUAGE: Japanese 1, English 2, French 3, Italian 4, German 5, Spanish 7, Korean 8) */
static void lang_of(int code, int* region, int* lang)
{
    static const int L[9][2] = {{2, 2}, {1, 1}, {2, 2}, {3, 4}, {3, 5}, {3, 3}, {2, 2}, {3, 6}, {2, 8}};
    *region = code >= 0 && code <= 8 ? L[code][0] : 2; *lang = code >= 0 && code <= 8 ? L[code][1] : 2;
}
static int version_of(int hometown)   /* the attest game of a GBA game's number, else a DS game (12) */
{
    static const int V[16] = {0, 8, 9, 10, 1, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11};
    return hometown >= 0 && hometown < 16 && V[hometown] ? V[hometown] : DS_GAME;
}

/* ---- level and stats (save-import.js expAt, levelOf, statsOf, finish) */
static long long exp_at(int growth, long long n)
{
    if (n <= 1) return 0;
    const long long cube = n * n * n;
    switch (growth) {
    case GR_FAST: return 4 * cube / 5;
    case GR_SLOW: return 5 * cube / 4;
    case GR_MEDIUM_SLOW: return 6 * cube / 5 - 15 * n * n + 100 * n - 140;
    case GR_ERRATIC:
        if (n <= 50) return cube * (100 - n) / 50;
        if (n <= 68) return cube * (150 - n) / 100;
        if (n <= 98) return cube * ((1911 - 10 * n) / 3) / 500;
        return cube * (160 - n) / 100;
    case GR_FLUCTUATING:
        if (n <= 15) return cube * ((n + 1) / 3 + 24) / 50;
        if (n <= 36) return cube * (n + 14) / 50;
        return cube * (n / 2 + 32) / 50;
    default: return cube;
    }
}
static void finish(const DsTables* t, DsMon* p, int national)
{
    const DsSpecies* s = species_data(t, national);
    if (!s) return;
    int level = 1;
    while (level < 100 && exp_at(s->growth, level + 1) <= p->exp) level++;
    p->level = level;
    const int nature = (int)(p->rnd % 25), up = nature / 5, down = nature % 5;
    static const int BY_NATURE[5] = {1, 2, 5, 3, 4};
    for (int i = 0; i < 6; i++) {
        const int core = (2 * s->stats[i] + p->ivs[i] + p->evs[i] / 4) * level / 100;
        if (i == 0) { p->stats[0] = national == 292 ? 1 : core + level + 10; continue; }
        int k = 0;
        while (BY_NATURE[k] != i) k++;
        const int v = core + 5;
        p->stats[i] = up == down ? v : k == up ? v * 11 / 10 : k == down ? v * 9 / 10 : v;
    }
    p->hp = p->stats[0];
    for (int i = 0; i < p->nmoves; i++) {
        const int max = max_pp(t, p->moves[i].id, p->moves[i].ups);
        if (p->moves[i].pp > max) p->moves[i].pp = max;
    }
}

/* ---- text */
static int is_space(uint32_t c)   /* what JavaScript's \s matches */
{
    return (c >= 9 && c <= 13) || c == 0x20 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f
        || c == 0x205f || c == 0x3000 || c == 0xfeff;
}
static int utf8_put(char* out, size_t n, size_t* at, uint32_t c)
{
    char b[4]; int k;
    if (c < 0x80) { b[0] = (char)c; k = 1; }
    else if (c < 0x800) { b[0] = (char)(0xc0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); k = 2; }
    else { b[0] = (char)(0xe0 | c >> 12); b[1] = (char)(0x80 | ((c >> 6) & 63)); b[2] = (char)(0x80 | (c & 63)); k = 3; }
    if (*at + (size_t)k + 1 > n) return 0;
    memcpy(out + *at, b, (size_t)k); *at += (size_t)k; out[*at] = 0;
    return 1;
}
/* `count` characters as UTF-8, trimmed as JavaScript's trim() does */
static void text_out(char* out, size_t n, const uint32_t* c, int count)
{
    int a = 0, b = count;
    while (a < b && is_space(c[a])) a++;
    while (b > a && is_space(c[b - 1])) b--;
    size_t at = 0;
    out[0] = 0;
    for (int i = a; i < b; i++) if (!utf8_put(out, n, &at, c[i])) break;
}
static void append(char* out, size_t n, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
#include <stdarg.h>
static void append(char* out, size_t n, const char* fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    vsnprintf(out, n, fmt, ap);
    va_end(ap);
}
/* a DS name's codes as the games' characters (dsText): what neither game's font has becomes "?" */
static void ds_text(const DsTables* t, uint16_t* out, const uint16_t* codes, int ncodes, int count)
{
    memset(out, 0, 11 * sizeof *out);
    for (int i = 0; i < ncodes && i < count && i < 10; i++) {
        const int code = codes[i];
        if (code == 0) { out[i] = 0x20; continue; }
        const uint16_t ch = t->text[code];
        out[i] = !ch ? 0x3f : is_space(ch) ? 0x20 : t->known[ch] || (ch >= 0x20 && ch < 0x7f) ? ch : 0x3f;
    }
}
/* a later game's name (Unicode, its own male and female signs) as the games' characters (unicodeText) */
static uint16_t uni_char(const DsTables* t, uint16_t raw)
{
    const uint16_t code = raw == 0x246D || raw == 0xE08E ? 0x2642 : raw == 0x246E || raw == 0xE08F ? 0x2640 : raw;
    if (is_space(code)) return 0x20;
    return t->known[code] || (code >= 0x20 && code < 0x7f) ? code : 0x3f;
}
static void uni_text(const DsTables* t, uint16_t* out, const uint16_t* codes, int ncodes, int count)
{
    memset(out, 0, 11 * sizeof *out);
    for (int i = 0; i < ncodes && i < count && i < 10; i++) out[i] = uni_char(t, codes[i]);
}

/* ------------------------------------------------------------------ the saves' readers */
static unsigned crc16(const uint8_t* p, size_t n)   /* CRC-16/CCITT-FALSE, as ds-save.js */
{
    unsigned crc = 0xffff;
    for (size_t i = 0; i < n; i++) {
        crc ^= (unsigned)p[i] << 8;
        for (int k = 0; k < 8; k++) crc = crc & 0x8000 ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff;
    }
    return crc;
}
static void cipher(const uint8_t* in, uint8_t* out, size_t n, uint32_t seed)   /* the PRNG the games encipher a Pokémon with */
{
    uint32_t state = seed;
    for (size_t i = 0; i + 1 < n; i += 2) {
        state = state * 0x41C64E6Du + 0x6073u;
        const unsigned v = le16(in + i) ^ (state >> 16);
        out[i] = (uint8_t)v; out[i + 1] = (uint8_t)(v >> 8);
    }
}
/* codes of a name: until 0xFFFF (stop_ffff) or 0 (stop_zero), at most count */
static int name_codes(const uint8_t* b, int len, int count, int stop_ffff, int stop_zero, uint16_t* out)
{
    int n = 0;
    for (int i = 0; i < count && i * 2 + 1 < len; i++) {
        const unsigned c = le16(b + i * 2);
        if ((stop_ffff && c == 0xffff) || (stop_zero && c == 0)) break;
        out[n++] = (uint16_t)c;
    }
    return n;
}

typedef struct { int present, whole; uint8_t d[232]; } Raw;
/* a Generation 4 or 5 Pokémon deciphered (136 bytes A, B, C, D); present 0 for an empty slot (ds-save.js decipher) */
static void decipher4(const uint8_t* raw, size_t len, Raw* out)
{
    memset(out, 0, sizeof *out);
    const uint32_t personality = le32(raw);
    const unsigned checksum = le16(raw + 6);
    int zero = 1;
    for (int i = 8; i < 136; i++) if (raw[i]) { zero = 0; break; }
    (void)len;
    if (!personality && !checksum && zero) return;
    uint8_t blocks[128];
    cipher(raw + 8, blocks, 128, checksum);
    const uint8_t* order = DS_ORDERS[((personality & 0x3E000) >> 13) % 24];
    memcpy(out->d, raw, 8);
    for (int id = 0; id < 4; id++) memcpy(out->d + 8 + id * 32, blocks + order[id] * 32, 32);
    unsigned sum = 0;
    for (int i = 8; i < 136; i += 2) sum = (sum + le16(out->d + i)) & 0xffff;
    out->whole = sum == checksum && !(le16(raw + 4) & 4);
    if (out->whole && !le16(out->d + 8)) return;
    out->present = 1;
}
/* a Generation 6 or 7 Pokémon (232 bytes; blocks of 56) */
static void decipher6(const uint8_t* raw, Raw* out)
{
    memset(out, 0, sizeof *out);
    int zero = 1;
    for (int i = 0; i < 232; i++) if (raw[i]) { zero = 0; break; }
    if (zero) return;
    const uint32_t ec = le32(raw);
    const unsigned checksum = le16(raw + 6);
    uint8_t blocks[224];
    cipher(raw + 8, blocks, 224, ec);
    const uint8_t* order = DS_ORDERS[((ec >> 13) & 31) % 24];
    memcpy(out->d, raw, 8);
    for (int id = 0; id < 4; id++) memcpy(out->d + 8 + id * 56, blocks + order[id] * 56, 56);
    unsigned sum = 0;
    for (int i = 8; i < 232; i += 2) sum = (sum + le16(out->d + i)) & 0xffff;
    out->whole = sum == checksum && !(le16(raw + 4) & 4);
    if (out->whole && !le16(out->d + 8)) return;
    out->present = 1;
}

#define MAX_BOXES 32
#define PER_BOX 30
typedef struct {
    char kind[4], game[32];
    uint16_t trainer[16]; int ntrainer;
    Raw party[6]; int nparty;
    uint16_t boxname[MAX_BOXES][20]; int nboxname[MAX_BOXES];
    Raw* box;   /* nbox * PER_BOX */
    int nbox;
} Parsed;

/* ---- Diamond, Pearl, Platinum (ds-save.js) */
typedef struct { int ok; size_t at; uint32_t save, blk; } Blk;
static Blk ds_block(const uint8_t* b, size_t len, size_t at, size_t size)
{
    Blk r = {0, at, 0, 0};
    const size_t footer = at + size - 0x14;
    if (footer + 0x14 > len) return r;
    if (le32(b + footer + 12) != 0x20060623u || le32(b + footer + 8) != size) return r;
    if (crc16(b + at, footer - at) != le16(b + footer + 0x12)) return r;
    r.ok = 1; r.save = le32(b + footer); r.blk = le32(b + footer + 4);
    return r;
}
static Blk newest(Blk a, Blk b)
{
    if (!b.ok) return a;
    if (!a.ok) return b;
    return b.save > a.save || (b.save == a.save && b.blk > a.blk) ? b : a;
}
static int parse_ds(const uint8_t* b, size_t len, Parsed* o, char* why, size_t wn)
{
    static const struct { const char* name; size_t general, storage, trainer, party, boxes; } G[2] = {
        {"Diamond/Pearl", 0xC100, 0x121E0, 0x64, 0x98, 4}, {"Platinum", 0xCF2C, 0x121E4, 0x68, 0xA0, 4}};
    static const char* const IDS[2] = {"Diamond/Pearl", "Platinum"};
    for (int gi = 0; gi < 2; gi++) {
        const Blk general = newest(ds_block(b, len, 0, G[gi].general), ds_block(b, len, 0x40000, G[gi].general));
        if (!general.ok) continue;
        const Blk storage = newest(ds_block(b, len, G[gi].general, G[gi].storage), ds_block(b, len, 0x40000 + G[gi].general, G[gi].storage));
        if (!storage.ok) { snprintf(why, wn, words("This %s save's PC boxes are damaged."), G[gi].name); return 0; }
        const uint8_t* g = b + general.at;
        const uint8_t* s = b + storage.at;
        snprintf(o->kind, sizeof o->kind, "ds"); snprintf(o->game, sizeof o->game, "%s", IDS[gi]);
        unsigned count = le32(g + G[gi].party - 4);
        if (count > 6) count = 6;
        for (unsigned i = 0; i < count; i++) {
            Raw m;
            decipher4(g + G[gi].party + i * 236, 236, &m);
            if (m.present) o->party[o->nparty++] = m;
        }
        o->nbox = 18;
        o->box = calloc((size_t)o->nbox * PER_BOX, sizeof *o->box);
        const size_t names = G[gi].boxes + 18 * 30 * 136;
        for (int bx = 0; bx < 18; bx++) {
            o->nboxname[bx] = name_codes(s + names + (size_t)bx * 40, 40, 20, 1, 0, o->boxname[bx]);
            for (int i = 0; i < PER_BOX; i++) decipher4(s + G[gi].boxes + (size_t)(bx * 30 + i) * 136, 136, &o->box[bx * PER_BOX + i]);
        }
        o->ntrainer = name_codes(g + G[gi].trainer, 16, 8, 1, 0, o->trainer);
        return 1;
    }
    snprintf(why, wn, "This isn't a Pokémon Diamond, Pearl, Platinum, Black, White, Black 2 or White 2 save, or it's damaged. (HeartGold and SoulSilver saves can't be read yet.)");
    return 0;
}

/* ---- Black, White, Black 2, White 2 (gen5-save.js) */
static int g5_whole(const uint8_t* b, size_t len, size_t at, size_t length)
{
    return at + length + 4 <= len && crc16(b + at, length) == le16(b + at + length + 2);
}
static int gen5_detect(const uint8_t* b, size_t len)   /* 1 bw, 2 b2w2, 0 neither */
{
    static const struct { size_t size, table; } G[2] = {{0x24000, 0x8C}, {0x26000, 0x94}};
    if (len < 0x80000) return 0;
    for (int i = 0; i < 2; i++) {
        const size_t at = G[i].size - 0x100;
        if (crc16(b + at, G[i].table) == le16(b + at + G[i].table + 0x0E)) return i + 1;
    }
    return 0;
}
static int parse_gen5(const uint8_t* b, size_t len, int id, Parsed* o, char* why, size_t wn)
{
    const char* name = id == 1 ? "Black/White" : "Black 2/White 2";
    const size_t trainer_len = id == 1 ? 0x68 : 0xB0, T = 0x19400, P = 0x18E00;
    if (!g5_whole(b, len, T, trainer_len) || !g5_whole(b, len, P, 0x534)) { snprintf(why, wn, words("This %s save's trainer or party is damaged."), name); return 0; }
    int ok = g5_whole(b, len, 0, 0x3E0);
    for (int bx = 0; bx < 24 && ok; bx++) ok = g5_whole(b, len, 0x400 + (size_t)bx * 0x1000, 0xFF0);
    if (!ok) { snprintf(why, wn, words("This %s save's PC boxes are damaged."), name); return 0; }
    snprintf(o->kind, sizeof o->kind, "bw");
    static const char* const VERSIONS[4] = {"White", "Black", "White 2", "Black 2"};
    const int v = b[T + 0x1F];
    snprintf(o->game, sizeof o->game, "%s", v >= 20 && v <= 23 ? VERSIONS[v - 20] : name);
    unsigned count = b[P + 4];
    if (count > 6) count = 6;
    for (unsigned i = 0; i < count; i++) {
        Raw m;
        decipher4(b + P + 8 + i * 220, 220, &m);
        if (m.present) o->party[o->nparty++] = m;
    }
    o->nbox = 24;
    o->box = calloc((size_t)o->nbox * PER_BOX, sizeof *o->box);
    for (int bx = 0; bx < 24; bx++) {
        o->nboxname[bx] = name_codes(b + 4 + (size_t)bx * 0x28, 0x14, 10, 1, 1, o->boxname[bx]);
        for (int i = 0; i < PER_BOX; i++) decipher4(b + 0x400 + (size_t)bx * 0x1000 + (size_t)i * 136, 136, &o->box[bx * PER_BOX + i]);
    }
    o->ntrainer = name_codes(b + T + 4, 16, 8, 1, 1, o->trainer);
    return 1;
}

/* ---- X, Y, Omega Ruby, Alpha Sapphire, Sun, Moon, Ultra Sun, Ultra Moon (gen6-save.js, gen7-save.js) */
#define BEEF 0x42454546u
typedef struct { int id; size_t at, length; } G6Block;
static int g6_whole(const uint8_t* b, size_t size, G6Block k)
{
    const size_t entry = size - 0x200 + 0x14 + (size_t)k.id * 8;
    return le32(b + entry) == k.length && le16(b + entry + 4) == (unsigned)k.id && crc16(b + k.at, k.length) == le16(b + entry + 6);
}
static int g7_listed(const uint8_t* b, size_t size, int id, size_t length)
{
    const size_t entry = size - 0x200 + 0x14 + (size_t)id * 8;
    return le32(b + entry) == length && le16(b + entry + 4) == (unsigned)id;
}
static int parse_later(const uint8_t* b, size_t len, Parsed* o, char* why, size_t wn)
{
    static const struct { size_t size; int gen; const char* name; } G[4] = {{0x65600, 6, "X/Y"}, {0x76000, 6, "Omega Ruby/Alpha Sapphire"},
        {0x6BE00, 7, "Sun/Moon"}, {0x6CC00, 7, "Ultra Sun/Ultra Moon"}};
    int gi = -1;
    for (int i = 0; i < 4; i++) if (len == G[i].size && le32(b + G[i].size - 0x1F0) == BEEF) gi = i;
    if (gi < 0) {
        for (int i = 0; i < 4; i++) if (len == G[i].size) gi = i;
        snprintf(why, wn, gi >= 0 && G[gi].gen == 6 ? "This isn't a decrypted Pokémon X, Y, Omega Ruby or Alpha Sapphire save (the \"main\" file), or it's damaged."
                                                  : "This isn't a decrypted Pokémon Sun, Moon, Ultra Sun or Ultra Moon save (the \"main\" file), or it's damaged.");
        return 0;
    }
    const size_t size = G[gi].size;
    size_t status_at, party_at, layout_at, box_at;
    int boxes;
    if (G[gi].gen == 6) {
        const G6Block layout = {12, 0x04400, 0x00440}, status = {17, 0x14000, 0x00170}, party = {18, 0x14200, 0x0061C};
        const G6Block box = gi == 0 ? (G6Block){53, 0x22600, 0x34AD0} : (G6Block){56, 0x33000, 0x34AD0};
        if (!g6_whole(b, size, status) || !g6_whole(b, size, party)) { snprintf(why, wn, words("This %s save's trainer or party is damaged."), G[gi].name); return 0; }
        if (!g6_whole(b, size, layout) || !g6_whole(b, size, box)) { snprintf(why, wn, words("This %s save's PC boxes are damaged."), G[gi].name); return 0; }
        status_at = status.at; party_at = party.at; layout_at = layout.at; box_at = box.at; boxes = 31;
    } else {
        status_at = gi == 2 ? 0x01200 : 0x01400; party_at = gi == 2 ? 0x01400 : 0x01600; layout_at = gi == 2 ? 0x04800 : 0x04C00; box_at = gi == 2 ? 0x04E00 : 0x05200;
        if (!g7_listed(b, size, 3, 0xC0) || !g7_listed(b, size, 4, 0x61C)) { snprintf(why, wn, words("This %s save's trainer or party is damaged."), G[gi].name); return 0; }
        if (!g7_listed(b, size, 13, 0x5E6) || !g7_listed(b, size, 14, 0x36600)) { snprintf(why, wn, words("This %s save's PC boxes are damaged."), G[gi].name); return 0; }
        boxes = 32;
    }
    snprintf(o->kind, sizeof o->kind, "3ds");
    static const char* const V6[4] = {"X", "Y", "Alpha Sapphire", "Omega Ruby"}, *const V7[4] = {"Sun", "Moon", "Ultra Sun", "Ultra Moon"};
    const int v = b[status_at + 4];
    const char* shown = G[gi].gen == 6 ? (v >= 24 && v <= 27 ? V6[v - 24] : NULL) : (v >= 30 && v <= 33 ? V7[v - 30] : NULL);
    snprintf(o->game, sizeof o->game, "%s", shown ? shown : G[gi].name);
    unsigned count = b[party_at + 6 * 0x104];
    if (count > 6) count = 6;
    for (unsigned i = 0; i < count; i++) {
        Raw m;
        decipher6(b + party_at + i * 0x104, &m);
        if (m.present) o->party[o->nparty++] = m;
    }
    o->nbox = boxes;
    o->box = calloc((size_t)boxes * PER_BOX, sizeof *o->box);
    for (int bx = 0; bx < boxes; bx++) {
        o->nboxname[bx] = name_codes(b + layout_at + (size_t)bx * 0x22, 0x22, 16, 0, 1, o->boxname[bx]);
        for (int i = 0; i < PER_BOX; i++) decipher6(b + box_at + (size_t)(bx * 30 + i) * 0xE8, &o->box[bx * PER_BOX + i]);
    }
    o->ntrainer = name_codes(b + status_at + (G[gi].gen == 6 ? 0x48 : 0x38), 0x1A, 12, 0, 1, o->trainer);
    return 1;
}

/* ------------------------------------------------------------------ a Pokémon made TradeMon's form (save-import.js) */
static uint32_t shiny_xor(uint32_t ot, uint32_t pid) { return (ot >> 16) ^ (ot & 0xffff) ^ (pid >> 16) ^ (pid & 0xffff); }
static int unown_letter(uint32_t pid) { return (int)(((((pid >> 24) & 3) << 6) | (((pid >> 16) & 3) << 4) | (((pid >> 8) & 3) << 2) | (pid & 3)) % 28); }
static int silcoon(uint32_t v) { return ((v >> 16) % 10) < 5; }
static int gender_ratio(const DsTables* t, int national)   /* out of 256 as the game keeps it; 255 genderless, -1 unknown */
{
    const DsSpecies* s = species_data(t, national);
    if (!s || s->gender == -1) return -1;
    if (s->gender == -2) return 255;
    const double r = floor(s->gender * 2.56 + 0.5) - 1;
    return (int)(r < 0 ? 0 : r > 254 ? 254 : r);
}
typedef struct { int nature, shiny, female, ratio, unown, silcoon; } Want;   /* female, unown, silcoon: -1 for "any" */
static int fits(uint32_t c, uint32_t ot, const Want* w)
{
    return (int)(c % 25) == w->nature && (shiny_xor(ot, c) < 8) == (w->shiny != 0)
        && (w->female < 0 || (((int)(c & 0xff) < w->ratio) == (w->female != 0)))
        && (w->unown < 0 || unown_letter(c) == w->unown) && (w->silcoon < 0 || silcoon(c) == (w->silcoon != 0));
}
/* A personality the GameCube games read as `want` says: the Pokémon's own if it does, else one found from it with the games' generator */
static uint32_t game_personality(uint32_t pid, uint32_t ot, const Want* w)
{
    if (fits(pid, ot, w)) return pid;
    const uint32_t ids = ((ot >> 16) ^ (ot & 0xffff)) & 0xffff;
    uint32_t state = pid;
    for (int i = 0; i < 0x100000; i++) {
        state = state * 0x41C64E6Du + 0x6073u;
        uint32_t high = state >> 16;
        state = state * 0x41C64E6Du + 0x6073u;
        uint32_t low = state >> 16;
        if (w->female >= 0) low = (low & 0xff00) | (uint32_t)(w->female ? (int)(low & 0xff) % w->ratio : w->ratio + (int)(low & 0xff) % (256 - w->ratio));
        if (w->shiny) high = (ids ^ low ^ (high & 7)) & 0xffff;
        const uint32_t c = (high << 16) | low;
        if (fits(c, ot, w)) return c;
    }
    return pid;
}
/* Its ability as the game has its species' (laterAbility) */
static void later_ability(const DsTables* t, int national, int id, int hidden, DsAbility* a)
{
    memset(a, 0, sizeof *a);
    const char* name = id >= 0 && id < 512 && t->a6[id][0] ? t->a6[id] : "";
    const DsSpecies* s = species_data(t, national);
    const char* hidden_name = national >= 0 && national < NAT_MAX ? t->sp[national].hidden : "";
    int in_list = -1;
    for (int i = 0; s && i < s->nab; i++) if (!strcmp(s->ab[i], name)) { in_list = i; break; }
    snprintf(a->name, sizeof a->name, "%s", name);
    if (hidden || (name[0] && !strcmp(name, hidden_name) && in_list < 0)) {
        a->slot = 0;
        snprintf(a->hidden, sizeof a->hidden, "%s", name[0] ? name : hidden_name);
        return;
    }
    a->slot = in_list > 0 ? in_list : 0;
    if (in_list < 0 && name[0] && s && s->nab && s->ab[0][0]) snprintf(a->missing, sizeof a->missing, "%s", s->ab[0]);
}

static void note_add(DsEntry* e, const char* text) { if (e->nnotes < 2) snprintf(e->notes[e->nnotes++], DS_NOTE, "%s", text); }
static int popcount4(uint32_t v, int shift) { int n = 0; for (int i = 0; i < 4; i++) n += (int)((v >> (shift + i)) & 1); return n; }

/* a Pokémon read from a DS save (fromDs): b is the 136 deciphered bytes */
static void from_ds(const DsTables* t, const Raw* raw, DsEntry* e)
{
    const uint8_t* b = raw->d;
    memset(e, 0, sizeof *e);
    e->present = 1;
    DsMon* p = &e->p;
    const int national = (int)le16(b + 0x08), species = species_from_national(t, national);
    const uint32_t iv_word = le32(b + 0x38), hoenn = le32(b + 0x3C);
    int region, lang;
    lang_of(b[0x17], &region, &lang);
    const int held_gen4 = (int)le16(b + 0x0A), held = held_gen4 && held_gen4 < ITEM_MAX ? t->d_item[held_gen4] : 0;
    uint16_t codes[16];
    int n = name_codes(b + 0x48, 0x16, 11, 1, 0, codes);
    ds_text(t, p->nick, codes, n, 10);
    memcpy(p->nick_org, p->nick, sizeof p->nick_org);
    n = name_codes(b + 0x68, 0x10, 8, 1, 0, codes);
    ds_text(t, p->ot_name, codes, n, 7);
    p->species = species; p->rnd = le32(b);
    p->attest[0] = (uint8_t)version_of(b[0x5F]); p->attest[1] = 3; p->attest[2] = (uint8_t)region; p->attest[3] = (uint8_t)lang;
    p->met_level = b[0x84] & 0x7f; p->ball = b[0x83]; p->ot_gender = b[0x84] >> 7; p->ot = le32(b + 0x0C);
    p->exp = le32(b + 0x10);
    for (int i = 0; i < 4; i++) {
        const int id = move_from_national((int)le16(b + 0x28 + 2 * i));
        if (!id) continue;
        p->moves[p->nmoves].id = id; p->moves[p->nmoves].pp = b[0x30 + i]; p->moves[p->nmoves].ups = b[0x34 + i] < 3 ? b[0x34 + i] : 3;
        p->nmoves++;
    }
    p->item = held;
    const int ev_at[6] = {0x18, 0x19, 0x1A, 0x1C, 0x1D, 0x1B}, iv_shift[6] = {0, 5, 10, 20, 25, 15};
    for (int i = 0; i < 6; i++) { p->evs[i] = b[ev_at[i]]; p->ivs[i] = (int)((iv_word >> iv_shift[i]) & 31); }
    p->friendship = b[0x14];
    for (int i = 0; i < 5; i++) { p->contest[i] = b[0x1E + i]; p->ranks[i] = (uint8_t)popcount4(hoenn, 4 * i); }
    p->sheen = b[0x23];
    for (int i = 0; i < 12; i++) p->ribbons[i] = (int)((hoenn >> (20 + i)) & 1);
    p->pokerus = b[0x82];
    p->egg = (int)((iv_word >> 30) & 1);
    /* abilitySlot: where gen4.json's own list has the ability's name */
    const DsSpecies* g4 = species_data(t, national);
    const char* ab = t->a4[b[0x15]];
    p->ability_slot = 0;
    for (int i = 0; g4 && g4->has_y && i < g4->ny; i++) if (!strcmp(g4->yab[i], ab)) { p->ability_slot = i; break; }
    p->invalid = !raw->whole || !species;
    p->markings = b[0x16] & 0x0f;
    p->event = b[0x40] & 1;
    finish(t, p, national);
    e->form = b[0x40] >> 3;
    e->held_lost = held_gen4 && !held;
}

typedef struct {
    int generation, whole, national;
    uint32_t pid, ec, ot_id;
    int item; uint32_t exp; int friendship, ability, hidden, markings, language;
    int evs[6], contest[5], sheen;
    int moves[4], pp[4], ups[4];
    uint32_t iv_word, hoenn; int flags, nature;
    uint16_t nick[16]; int nnick;
    int hometown; uint16_t ot_name[16]; int not_name;
    int pokerus, ball, met, ribbons_lost;
} Later;

/* Generation 5 to 7's Pokémon (fromLater) */
static void from_later(const DsTables* t, const Later* f, DsEntry* e)
{
    memset(e, 0, sizeof *e);
    e->present = 1; e->later = 1;
    DsMon* p = &e->p;
    const int species = f->national >= 1 && f->national <= (f->generation >= 7 ? LAST_GEN7_NATIONAL : LAST_NATIONAL) ? species_from_national(t, f->national) : 0;
    int region, lang;
    lang_of(f->language, &region, &lang);
    const int held = f->item > 0 && f->item < ITEM_MAX ? t->l_item[f->item] : 0;
    const int gender = (f->flags >> 1) & 3, form = f->flags >> 3, ratio = gender_ratio(t, f->national);
    Want w;
    w.nature = f->nature < 25 ? f->nature : (int)(f->pid % 25);
    w.shiny = shiny_xor(f->ot_id, f->pid) < (f->generation >= 6 ? 16u : 8u);
    w.female = ratio > 0 && ratio < 254 && gender < 2 ? gender == 1 : -1;
    w.ratio = ratio;
    w.unown = f->national == 201 && form < 28 ? form : -1;
    w.silcoon = f->national == 265 ? silcoon(f->generation >= 6 ? f->ec : f->pid) : -1;
    const uint32_t rnd = game_personality(f->pid, f->ot_id, &w);
    later_ability(t, f->national, f->ability, f->hidden, &e->ability);
    uni_text(t, p->nick, f->nick, f->nnick, 10);
    memcpy(p->nick_org, p->nick, sizeof p->nick_org);
    uni_text(t, p->ot_name, f->ot_name, f->not_name, 7);
    if (f->nnick > 10) {
        char nick[128] = "Its name is cut to 10 letters, as the game has them: ";
        size_t at = strlen(nick);
        for (int i = 0; i < 10 && p->nick[i]; i++) utf8_put(nick, sizeof nick, &at, p->nick[i]);
        utf8_put(nick, sizeof nick, &at, '.');
        note_add(e, nick);
    }
    if (f->ribbons_lost) note_add(e, "Its ribbons stay behind: the game has only the GBA games' ribbons.");
    p->species = species; p->rnd = rnd;
    p->attest[0] = (uint8_t)version_of(f->hometown); p->attest[1] = 3; p->attest[2] = (uint8_t)region; p->attest[3] = (uint8_t)lang;
    p->met_level = f->met & 0x7f; p->ball = f->ball; p->ot_gender = f->met >> 7; p->ot = f->ot_id;
    p->exp = f->exp;
    for (int i = 0; i < 4; i++) {
        const int id = move_from_national(f->moves[i]);
        if (!id) continue;
        p->moves[p->nmoves].id = id; p->moves[p->nmoves].pp = f->pp[i]; p->moves[p->nmoves].ups = f->ups[i] < 3 ? f->ups[i] : 3;
        p->nmoves++;
    }
    p->item = held;
    const int iv_shift[6] = {0, 5, 10, 20, 25, 15};
    for (int i = 0; i < 6; i++) { p->evs[i] = f->evs[i]; p->ivs[i] = (int)((f->iv_word >> iv_shift[i]) & 31); }
    p->friendship = f->friendship;
    for (int i = 0; i < 5; i++) { p->contest[i] = (uint8_t)f->contest[i]; p->ranks[i] = (uint8_t)popcount4(f->hoenn, 4 * i); }
    p->sheen = f->sheen;
    for (int i = 0; i < 12; i++) p->ribbons[i] = (int)((f->hoenn >> (20 + i)) & 1);
    p->pokerus = f->pokerus;
    p->egg = (int)((f->iv_word >> 30) & 1);
    p->ability_slot = e->ability.slot;
    p->invalid = !f->whole || !species;
    p->markings = f->markings & 0x0f;
    p->event = f->flags & 1;
    finish(t, p, f->national);
    e->form = form;
    e->held_lost = f->item && !held;
}
static void fill_moves(const uint8_t* b, int at, int pp, int ups, Later* f)
{
    for (int i = 0; i < 4; i++) { f->moves[i] = (int)le16(b + at + 2 * i); f->pp[i] = b[pp + i]; f->ups[i] = b[ups + i]; }
}
static void from_gen5(const DsTables* t, const Raw* raw, DsEntry* e)
{
    const uint8_t* b = raw->d;
    Later f;
    memset(&f, 0, sizeof f);
    f.generation = 5; f.whole = raw->whole; f.national = (int)le16(b + 0x08);
    f.pid = le32(b); f.ec = f.pid; f.ot_id = le32(b + 0x0C); f.item = (int)le16(b + 0x0A);
    f.exp = le32(b + 0x10); f.friendship = b[0x14]; f.ability = b[0x15]; f.hidden = b[0x42] & 1; f.markings = b[0x16]; f.language = b[0x17];
    const int ev_at[6] = {0x18, 0x19, 0x1A, 0x1C, 0x1D, 0x1B};
    for (int i = 0; i < 6; i++) f.evs[i] = b[ev_at[i]];
    for (int i = 0; i < 5; i++) f.contest[i] = b[0x1E + i];
    f.sheen = b[0x23];
    fill_moves(b, 0x28, 0x30, 0x34, &f);
    f.iv_word = le32(b + 0x38); f.hoenn = le32(b + 0x3C); f.flags = b[0x40]; f.nature = b[0x41];
    f.nnick = name_codes(b + 0x48, 0x16, 11, 1, 1, f.nick);
    f.hometown = b[0x5F];
    f.not_name = name_codes(b + 0x68, 0x10, 8, 1, 1, f.ot_name);
    f.pokerus = b[0x82]; f.ball = b[0x83]; f.met = b[0x84];
    from_later(t, &f, e);
}
static void from_gen6(const DsTables* t, const Raw* raw, int generation, DsEntry* e)
{
    const uint8_t* b = raw->d;
    Later f;
    memset(&f, 0, sizeof f);
    f.generation = generation; f.whole = raw->whole; f.national = (int)le16(b + 0x08);
    f.pid = le32(b + 0x18); f.ec = le32(b); f.ot_id = le32(b + 0x0C);
    f.item = (int)le16(b + 0x0A); f.exp = le32(b + 0x10); f.ability = b[0x14]; f.hidden = b[0x15] == 4; f.nature = b[0x1C]; f.flags = b[0x1D];
    const int ev_at[6] = {0x1E, 0x1F, 0x20, 0x22, 0x23, 0x21};
    for (int i = 0; i < 6; i++) f.evs[i] = b[ev_at[i]];
    for (int i = 0; i < 5; i++) f.contest[i] = b[0x24 + i];
    f.sheen = b[0x29]; f.markings = b[0x2A]; f.pokerus = b[0x2B];
    for (int i = 0x30; i < 0x3A; i++) if (b[i]) f.ribbons_lost = 1;
    f.hoenn = 0;
    f.nnick = name_codes(b + 0x40, 0x1A, 13, 0, 1, f.nick);
    fill_moves(b, 0x5A, 0x62, 0x66, &f);
    f.iv_word = le32(b + 0x74);
    f.friendship = b[0x93] ? b[0xA2] : b[0xCA];   /* the friendship of whoever has it now (0x93: 0 its original trainer) */
    f.not_name = name_codes(b + 0xB0, 0x1A, 13, 0, 1, f.ot_name);
    f.ball = b[0xDC]; f.met = b[0xDD]; f.hometown = b[0xDF]; f.language = b[0xE3];
    from_later(t, &f, e);
}

/* ------------------------------------------------------------------ the file */
struct DsImport {
    char kind[4], game[32], trainer[64], boxname[MAX_BOXES][64];
    int nparty, nbox;
    DsEntry party[6];
    DsEntry* box;   /* nbox * PER_BOX */
};

int ds_import_handles(size_t len)
{
    return (len >= 0x80000 && len <= 0x81000) || len == 0x65600 || len == 0x76000 || len == 0x6BE00 || len == 0x6CC00;
}
DsImport* ds_import_parse(const DsTables* t, const uint8_t* buf, size_t len, char* why, size_t why_n)
{
    Parsed pr;
    memset(&pr, 0, sizeof pr);
    int gen5 = len >= 0x80000 && len <= 0x81000 ? gen5_detect(buf, len) : 0;
    int ok;
    if (gen5) ok = parse_gen5(buf, len, gen5, &pr, why, why_n);
    else if (len == 0x65600 || len == 0x76000 || len == 0x6BE00 || len == 0x6CC00) ok = parse_later(buf, len, &pr, why, why_n);
    else if (len >= 0x80000 && len <= 0x81000) ok = parse_ds(buf, len, &pr, why, why_n);
    else {
        snprintf(why, why_n, "That file isn't a DS or a decrypted 3DS save: it's the wrong size.");
        return NULL;
    }
    if (!ok) { free(pr.box); return NULL; }
    DsImport* im = calloc(1, sizeof *im);
    if (im) im->box = calloc((size_t)pr.nbox * PER_BOX, sizeof *im->box);
    if (!im || !im->box) { free(pr.box); if (im) free(im->box); free(im); snprintf(why, why_n, "Out of memory."); return NULL; }
    memcpy(im->kind, pr.kind, sizeof im->kind); snprintf(im->game, sizeof im->game, "%s", pr.game);
    const int ds_kind = !strcmp(pr.kind, "ds"), later7 = pr.nbox == 32, later = !strcmp(pr.kind, "3ds");
    /* text(): a DS save's names through the DS's characters, a later game's through unicodeText */
    uint32_t chars[32];
    #define NAME_OUT(dst, codes, n) do { int k = 0; \
        for (int i = 0; i < (n) && i < 32; i++) chars[k++] = ds_kind ? (t->text[(codes)[i]] ? t->text[(codes)[i]] : '?') : uni_char(t, (codes)[i]); \
        text_out(dst, sizeof dst, chars, k); } while (0)
    NAME_OUT(im->trainer, pr.trainer, pr.ntrainer);
    for (int b = 0; b < pr.nbox; b++) NAME_OUT(im->boxname[b], pr.boxname[b], pr.nboxname[b]);
    #undef NAME_OUT
    im->nparty = pr.nparty; im->nbox = pr.nbox;
    #define READ(dst, raw) do { if (!(raw)->present) memset(dst, 0, sizeof *(dst)); \
        else if (ds_kind) from_ds(t, raw, dst); else if (!later) from_gen5(t, raw, dst); \
        else from_gen6(t, raw, later7 ? 7 : 6, dst); } while (0)   /* (32 boxes: Sun, Moon, Ultra Sun, Ultra Moon) */
    for (int i = 0; i < pr.nparty; i++) READ(&im->party[i], &pr.party[i]);
    for (int i = 0; i < pr.nbox * PER_BOX; i++) READ(&im->box[i], &pr.box[i]);
    #undef READ
    free(pr.box);
    return im;
}
DsImport* ds_import_open(const DsTables* t, const char* file, char* why, size_t why_n)
{
    FILE* f = fopen(file, "rb");
    if (!f) { snprintf(why, why_n, "Can't read the file."); return NULL; }
    uint8_t* buf = malloc(0x81000 + 1);
    const size_t len = buf ? fread(buf, 1, 0x81000 + 1, f) : 0;
    fclose(f);
    DsImport* im = NULL;
    if (!buf) snprintf(why, why_n, "Out of memory.");
    else im = ds_import_parse(t, buf, len, why, why_n);
    free(buf);
    return im;
}
void ds_import_free(DsImport* im) { if (im) { free(im->box); free(im); } }
const char* ds_import_kind(const DsImport* im) { return im->kind; }
const char* ds_import_game(const DsImport* im) { return im->game; }
const char* ds_import_trainer(const DsImport* im) { return im->trainer; }
int ds_import_nparty(const DsImport* im) { return im->nparty; }
int ds_import_nbox(const DsImport* im) { return im->nbox; }
const char* ds_import_boxname(const DsImport* im, int b) { return im->boxname[b]; }
const DsEntry* ds_import_entry(const DsImport* im, int area, int box, int slot)
{
    const DsEntry* e = area == 0 ? (slot >= 0 && slot < im->nparty ? &im->party[slot] : NULL)
                                 : (box >= 0 && box < im->nbox && slot >= 0 && slot < PER_BOX ? &im->box[box * PER_BOX + slot] : NULL);
    return e && e->present ? e : NULL;
}
int ds_import_peek(const DsImport* im, int area, int box, int slot, TbImportInfo* out)
{
    const DsEntry* e = ds_import_entry(im, area, box, slot);
    if (!e) return 0;
    out->species = e->p.species; out->level = e->p.level; out->egg = e->p.egg; out->damaged = e->p.invalid;
    int n = 0;
    for (int i = 0; i < 10 && e->p.nick[i]; i++) out->name[n++] = e->p.nick[i] < 0x7f ? (char)e->p.nick[i] : '?';
    out->name[n] = 0;
    return 1;
}

/* ------------------------------------------------------------------ what the game can take (the first half of judge) */
static const struct { int national; const char* name; } FORM_SPECIES[] = {{386, "Deoxys"}, {413, "Wormadam"}, {479, "Rotom"}, {487, "Giratina"},
    {492, "Shaymin"}, {641, "Tornadus"}, {642, "Thundurus"}, {645, "Landorus"}, {646, "Kyurem"}, {670, "Floette"}, {710, "Pumpkaboo"},
    {711, "Gourgeist"}, {720, "Hoopa"}};
/* the forms the game has as Pokémon of their own, by the National number and the save's form number: its row plus 10000 (FORM_ROWS) */
static int form_row(int national, int form)
{
    static const struct { int national, form, row; } R[] = {
        {386, 1, 10748}, {386, 2, 10749}, {386, 3, 10750}, {413, 1, 10751}, {413, 2, 10752}, {479, 1, 10753}, {479, 2, 10754}, {479, 3, 10755},
        {479, 4, 10756}, {479, 5, 10757}, {487, 1, 10758}, {492, 1, 10759}, {550, 1, 10760}, {641, 1, 10761}, {642, 1, 10762}, {645, 1, 10763},
        {646, 1, 10765}, {646, 2, 10764}, {678, 1, 10766}, {710, 1, 10767}, {710, 2, 10768}, {710, 3, 10769}, {711, 1, 10770}, {711, 2, 10771},
        {711, 3, 10772}, {720, 1, 10773},
        /* the Alola forms (form 1, rows 774 to 791) */
        {19, 1, 10774}, {20, 1, 10775}, {26, 1, 10776}, {27, 1, 10777}, {28, 1, 10778}, {37, 1, 10779}, {38, 1, 10780}, {50, 1, 10781},
        {51, 1, 10782}, {52, 1, 10783}, {53, 1, 10784}, {74, 1, 10785}, {75, 1, 10786}, {76, 1, 10787}, {88, 1, 10788}, {89, 1, 10789},
        {103, 1, 10790}, {105, 1, 10791},
        /* generation 7's forms (rows 878 to 887) */
        {745, 1, 10878}, {745, 2, 10879}, {744, 1, 10880}, {741, 1, 10881}, {741, 2, 10882}, {741, 3, 10883}, {800, 1, 10884}, {800, 2, 10885},
        {718, 1, 10886}, {718, 2, 10886}, {658, 1, 10887}, {658, 2, 10887}};
    if (!form) return 0;
    for (size_t i = 0; i < sizeof R / sizeof *R; i++) if (R[i].national == national && R[i].form == form) return R[i].row;
    return 0;
}
/* a form the game hasn't got: the Pokémon has other forms with their own stats or types, and this one has no row (Floette: only its Eternal Flower, form 5) */
static const char* form_missing(int national, int form)
{
    if (!form || form_row(national, form)) return NULL;
    for (size_t i = 0; i < sizeof FORM_SPECIES / sizeof *FORM_SPECIES; i++)
        if (FORM_SPECIES[i].national == national) return national == 670 && form != 5 ? NULL : FORM_SPECIES[i].name;
    return NULL;
}

void ds_import_refinish(const DsTables* t, DsMon* p) { finish(t, p, national_of(t, p->species)); }
int ds_import_prepare(const DsTables* t, const DsEntry* e, const TbReceiver* r, int to_xd, DsMon* out, char problems[][160], int max,
                      char notes[][DS_NOTE], int max_notes, int* nnotes, int* mark_hidden)
{
    int n = 0;
    *out = e->p; *nnotes = 0; *mark_hidden = 0;
#define NOTE(...) do { if (*nnotes < max_notes) append(notes[(*nnotes)++], DS_NOTE, __VA_ARGS__); } while (0)
#define PROBLEM(...) do { if (n < max) append(problems[n++], 160, __VA_ARGS__); } while (0)
    const int national = national_of(t, out->species);
    const DsSpecies* sp = species_data(t, national);
    const char* species_name = sp && sp->name[0] ? sp->name : "It";
    const char* missing_form = form_missing(national, e->form);
    if (missing_form) PROBLEM("Only %s's usual form is in the game.", missing_form);
    /* a form the game has as a Pokémon of its own (Rotom's Wash Rotom, Landorus's Therian Forme, a female Meowstic) */
    const int row = form_row(national, e->form);
    if (row) {
        const DsSpecies* rs = species_data(t, row);
        const char* form_name = rs && rs->name[0] ? rs->name : "form";
        if (row >= 10878 && !r->gen7_species) PROBLEM("Its %s needs Generation 7 Pokémon (Settings → Later generations).", form_name);
        else if (row < 10878 && !r->gen6_species) PROBLEM("Its %s needs Generation 5 and 6 Pokémon (Settings → Later generations).", form_name);
        else { out->species = row - 10000; finish(t, out, row); }
    }
    for (int i = 0; i < e->nnotes; i++) NOTE("%s", e->notes[i]);
    if (e->held_lost) NOTE("It comes without its held item: the game doesn't have it.");
    /* a later game's ability: its hidden one marked as the port marks one (host/species.c), where the game has it */
    const char* first = sp && sp->nab && sp->ab[0][0] ? sp->ab[0] : "its first ability";
    if (e->later && e->ability.hidden[0]) {
        const int has_hidden = out->species >= 0 && out->species < 1200 && t->hidden_ok[out->species];
        if (!has_hidden || (national == 678 && e->form))
            NOTE("Its hidden ability, %s, isn't one the game gives %s: it comes with %s.", e->ability.hidden, species_name, first);
        else if (r->hidden_abilities) { *mark_hidden = 1; NOTE("It keeps its hidden ability, %s.", e->ability.hidden); }
        else if (to_xd) {
            *mark_hidden = 1;
            NOTE("It keeps its hidden ability, %s, for when Hidden abilities is on (Settings → Later generations → Customize rules); until then it has %s.", e->ability.hidden, first);
        } else NOTE("It comes with %s, not its hidden ability %s: turn on Hidden abilities (Settings → Later generations → Customize rules) before you bring it to keep that.", first, e->ability.hidden);
    } else if (e->later && e->ability.missing[0]) NOTE("It comes with %s: %s can't have %s in the game.", e->ability.missing, species_name, e->ability.name);
    /* effort values past the 510 the games allow (a cheat, or Diamond and Pearl's Pomeg glitch): lowered to 510, each in proportion */
    const int total = tb_cap_evs(out->evs);
    if (total) {
        ds_import_refinish(t, out);
        NOTE("Its effort values add up to %d, more than the 510 the games allow: they're lowered to 510, and its stats with them.", total);
    }
#undef NOTE
#undef PROBLEM
    return n;
}

/* the file as the Pokémon page shows a save (its party and boxes), to look through before one is picked */
static void import_mon(TbMon* m, const DsEntry* e)
{
    memset(m, 0, sizeof *m);
    m->variant = -1;
    if (!e || !e->present) return;
    const DsMon* p = &e->p;
    m->species = p->species; m->level = p->level; m->item = p->item; m->friendship = p->friendship; m->ball = p->ball; m->ability = p->ability_slot;
    m->hp = p->hp; m->max_hp = p->stats[0]; m->egg = p->egg; m->rnd = p->rnd; m->trainer = p->ot;
    m->shiny = (((p->ot >> 16) ^ (p->ot & 0xffff) ^ (p->rnd >> 16) ^ (p->rnd & 0xffff)) < 8);
    for (int i = 0; i < p->nmoves; i++) { m->moves[i] = p->moves[i].id; m->ups[i] = p->moves[i].ups; }
    for (int i = 0; i < 6; i++) { m->ivs[i] = p->ivs[i]; m->evs[i] = p->evs[i]; }
    while (m->nnick < TB_NICK && p->nick[m->nnick]) { m->nick[m->nnick] = p->nick[m->nnick]; m->nnick++; }
}
void ds_import_save(const DsImport* im, TbSave* s)
{
    memset(s, 0, sizeof *s);
    copy_utf8(s->trainer, sizeof s->trainer, im->trainer);
    for (int i = 0; i < TB_PARTY; i++) import_mon(&s->party[i], i < im->nparty ? &im->party[i] : NULL);
    s->nbox = im->nbox;
    s->box = calloc((size_t)im->nbox, sizeof *s->box);
    for (int b = 0; b < im->nbox; b++) {
        copy_utf8(s->box[b].name, sizeof s->box[b].name, im->boxname[b][0] ? im->boxname[b] : "BOX");
        for (int i = 0; i < TB_BOX; i++) import_mon(&s->box[b].mon[i], &im->box[b * PER_BOX + i]);
    }
}
