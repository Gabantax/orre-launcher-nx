/* XD's Shadow moves' animations for Colosseum, made on the Switch from the player's XD disc (shadowanim.h). The PC launcher's
 * src/xd-shadow-animations.js, step by step: the 18 moves' attack and impact sequences (wzx) with their particle banks laid
 * out as Colosseum's sequence player reads them, one after the other behind a table of where each begins. The JS knows the
 * disc's files by their SHA-256; here the finished pack is checked by its size and checksum, the ones the game checks
 * (host/shadowmoves.inc import_shadow_animations), and every read stays inside its file. Big-endian throughout. */
#include "shadowanim.h"
#include "bytes.h"
#include "disc.h"
#include "fsutil.h"
#include <math.h>
#include <sys/stat.h>

enum { PACK_SIZE = 7422240, FILES = 36 };
#define PACK_SUM 0x7e41d5a7u
static const char* const MOVES[FILES / 2] = {"attack", "rush2", "break", "end", "wave", "rave", "storm", "fire", "thunder", "freeze",
    "brast", "weather", "hold", "mist", "panic", "down", "remove", "half"};

typedef struct { uint8_t* p; size_t at; int bad; } Out;   /* the pack, zeroed; at: written so far */

static size_t round32(size_t n) { return (n + 31) & ~(size_t)31; }
/* n more bytes of the pack: from `src` (the source's `at`, inside its n), or zeros without one */
static uint8_t* put(Out* o, const uint8_t* src, size_t src_n, size_t at, size_t n)
{
    static uint8_t nowhere[0x200];
    if (n > PACK_SIZE - o->at || (src && (at > src_n || n > src_n - at))) { o->bad = 1; return nowhere; }
    uint8_t* d = o->p + o->at;
    if (src) memcpy(d, src + at, n);
    o->at += n;
    return d;
}
static float f32_at(const uint8_t* p) { const uint32_t u = be32(p); float f; memcpy(&f, &u, 4); return f; }
static void frames(uint8_t* p) { put32(p, (uint32_t)(int32_t)floor((double)f32_at(p) * 60 + 0.5)); }   /* seconds to frames */

/* a particle bank: as it is, then its definitions again in the later format's layout, its table pointing at those */
static void particles(Out* o, const uint8_t* b, size_t n)
{
    if (n < 16 || be32(b) != 0x01f056da || be32(b + 4) != 0x30002) { o->bad = 1; return; }
    const size_t base = o->at, count = be16(b + 8), table = 16 + 12 * (size_t)be16(b + 10);
    if (table + count * 16 > n) { o->bad = 1; return; }
    uint8_t* bank = put(o, b, n, 0, n);
    for (size_t i = 0; i < count && !o->bad; i++) {
        const uint8_t* row = b + table + i * 16;
        const uint32_t type = be32(row + 4), def = be32(row + 8), next = (uint32_t)(o->at - base);
        if (type == 0) {   /* (XD has a single emission duration: the later format adds a random range) */
            if ((size_t)def + 0x13c > n) { o->bad = 1; return; }
            uint8_t* d = put(o, NULL, 0, 0, 0x158);
            memcpy(d, b + def, 0x20);
            memcpy(d + 0x24, b + def + 0x20, 0x13c - 0x20);
            put32(bank + table + i * 16 + 8, next);
        } else if (type == 1) {
            if ((size_t)def + 0x58 > n) { o->bad = 1; return; }
            uint8_t* d = put(o, NULL, 0, 0, 0x5c);
            memcpy(d, b + def, 0x24);
            memcpy(d + 0x2c, b + def + 0x24, 0x20);
            if (be32(b + def) & 8) memcpy(d + 0x4c, b + def + 0x44, 8);
            else for (int k = 0; k < 4; k++) put16(d + 0x4c + k * 2, (uint32_t)(int32_t)(1024 * (double)f32_at(b + def + 0x44 + k * 4)) & 0xffff);
            put32(d + 0x54, be32(b + def + 0x54));
            put32(bank + table + i * 16 + 8, next);
        }
    }
    put(o, NULL, 0, 0, round32(o->at - base) - (o->at - base));
}

/* one sequence: its times from seconds to frames, its camera, filter, sound and particle entries as Colosseum has them */
static void convert(Out* o, const uint8_t* b, size_t n, int damage)
{
    const size_t base = o->at;
    uint8_t* head = put(o, b, n, 0, 160);
    const uint32_t count = be32(head + 116);
    put32(head + 104, 2); put16(head + 112, 0); put32(head + 128, 5);
    size_t at = 160;
    for (uint32_t i = 1; i < count && !o->bad; i++) {
        uint8_t* node = put(o, b, n, at, 112);
        const uint32_t kind = be32(node + 4);
        if (be32(node) != i || be32(node + 104) != 3) { o->bad = 1; return; }
        put32(node + 104, 2);
        for (int t = 32; t < 96; t += 4) frames(node + t);
        at += 112;
        if (kind == 3) {   /* a particle bank (one several joints share is there once, named by its node) */
            const uint32_t size = be32_at(b, n, at + 8);
            at = round32(at + 20);
            if (at > n || size > n - at) { o->bad = 1; return; }
            put32(node + 4, 7);
            const size_t end = o->at - base;
            uint8_t* desc = put(o, NULL, 0, 0, round32(end + 4) - end);
            const size_t from = o->at;
            if (size) particles(o, b + at, size);
            put32(desc, (uint32_t)(o->at - from));
            at += round32(size);
        } else if (kind == 1) {
            frames(put(o, b, n, at, 12) + 4);
            at += 12;
        } else if (kind == 4) {
            uint8_t* filter = put(o, b, n, at, 60);
            frames(filter + 4);
            for (int key = 28; key <= 44; key += 16) { frames(filter + key + 8); put32(filter + key + 12, 1); }
            at += 60;
        } else if (kind == 5) {   /* (sound ids are the game's own: Colosseum's Shadow Rush cues) */
            uint8_t* sound = put(o, NULL, 0, 0, 12);
            put32(sound, damage ? 1187 : 1208); put32(sound + 4, 3);
            at += 20;
        } else o->bad = 1;
    }
    if (at != n) o->bad = 1;
}

int shadowanim_there(const char* out)
{
    struct stat st;
    return stat(out, &st) == 0 && st.st_size == PACK_SIZE;
}

int shadowanim_make(const char* xd_iso, const char* out, char* why, size_t ws)
{
    Disc d;
    Out o = {calloc(1, PACK_SIZE), 160, 0};
    int ok = disc_open(&d, xd_iso, why, ws) && o.p;
    if (ok && memcmp(d.id, "GXXE01", 6)) { snprintf(why, ws, "not a North American Pokemon XD disc"); ok = 0; }
    if (ok) memcpy(o.p, "XWZ1", 4);
    for (int i = 0; ok && i < FILES; i++) {
        char name[64];
        snprintf(name, sizeof name, "wzx_dark%s_%s.fsys", MOVES[i / 2], i % 2 ? "damage" : "attack");
        Fsys a;
        uint32_t n = 0;
        uint8_t* b = fsys_open(&d, &a, name) && a.n ? fsys_data(&d, &a, &a.e[0], &n) : NULL;
        fsys_close(&a);
        if (b) {
            put32(o.p + 4 + i * 4, (uint32_t)o.at);
            convert(&o, b, n, i % 2);
            put(&o, NULL, 0, 0, round32(o.at) - o.at);
        }
        if (!b || o.bad) { snprintf(why, ws, "%s isn't as on the original disc", name); ok = 0; }
        free(b);
    }
    if (ok) {
        uint32_t sum = 2166136261u;
        for (size_t i = 0; i < PACK_SIZE; i++) sum = (sum ^ o.p[i]) * 16777619u;
        if (o.at != PACK_SIZE || sum != PACK_SUM) { snprintf(why, ws, "the animations made aren't the game's"); ok = 0; }
    }
    if (ok && !fs_write_atomic(out, o.p, PACK_SIZE)) { snprintf(why, ws, "the file can't be written"); ok = 0; }
    disc_close(&d);
    free(o.p);
    return ok;
}
