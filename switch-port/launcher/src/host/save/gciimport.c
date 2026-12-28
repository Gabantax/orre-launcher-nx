/* gci-save.js in C (gciimport.h). Function for function: convertGci, convertOtherGci, gciSizeError, newestPlain, summary,
 * importGci, gciHeader, readCardSaveFor, writeGci. Change this when that file changes, and run launcher/test/gci-test.sh. */
#include "gciimport.h"
#include "bytes.h"
#include "colo_sha1.h"
#include "words.h"
#include "fsutil.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define HEADER 0x40
#define BLOCK 0x2000
#define BLOCKS 48
#define SIZE (BLOCKS * BLOCK)
#define CARD_BLOCKS 59      /* host/card.c */
#define SLOT_START 0x6000
#define SLOT_SIZE 0x1e000
#define SLOTS 3
#define SCRAMBLED_START 0x18
#define HASHED 0x1dfd8
#define HASH 0x1dfec
#define TRAINER 0x78
#define PARTY 0xa8
#define PARTY_SIZE 6
#define POKEMON 0x138
#define NICKNAME 0x2e
#define NAME_LENGTH 10

static const struct { const char* name; const char* game; const char* title; int blocks; } GAMES[2] = {
    { "pokemon_colosseum", "GC6E01", "Pok\xc3\xa9mon Colosseum", BLOCKS },
    { "PokemonXD", "GXXE01", "Pok\xc3\xa9mon XD: Gale of Darkness", 43 },
};

#define FAIL(text, ...) do { snprintf(why, GCI_WHY, words(text), ##__VA_ARGS__); return 0; } while (0)   /* (in the menu language) */


/* 1234567 -> "1,234,567" (toLocaleString('en-US')) */
static const char* commas(size_t n, char out[32])
{
    char d[24];
    const int len = snprintf(d, sizeof d, "%zu", n);
    int k = 0;
    for (int i = 0; i < len; i++) { if (i && (len - i) % 3 == 0) out[k++] = ','; out[k++] = d[i]; }
    out[k] = 0;
    return out;
}

static int size_error(const char* title, int blocks, size_t length, char why[GCI_WHY])
{
    char a[32], b[32];
    if (length == (size_t)blocks * BLOCK)
        FAIL("Choose a %s .gci export (64-byte header and %d save blocks). This file is a raw save without the .gci header: save or export it from your save editor as a .gci file.", title, blocks);
    FAIL("Choose a %s .gci export (64-byte header and %d save blocks). This file is %s bytes, where a .gci export is %s.",
         title, blocks, commas(length, a), commas(HEADER + (size_t)blocks * BLOCK, b));
}

/* UTF-16BE, up to NAME_LENGTH units or a zero, as UTF-8 (a lone surrogate: U+FFFD) */
static void text(const uint8_t* p, char out[32])
{
    int k = 0;
    for (int i = 0; i < NAME_LENGTH && be16(p + 2 * i); i++) {
        uint32_t c = be16(p + 2 * i);
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < NAME_LENGTH && be16(p + 2 * i + 2) >= 0xdc00 && be16(p + 2 * i + 2) < 0xe000)
            c = 0x10000 + ((c - 0xd800) << 10) + (be16(p + 2 * ++i) - 0xdc00);
        else if (c >= 0xd800 && c < 0xe000) c = 0xfffd;
        if (c < 0x80) out[k++] = (char)c;
        else if (c < 0x800) { out[k++] = (char)(0xc0 | c >> 6); out[k++] = (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { out[k++] = (char)(0xe0 | c >> 12); out[k++] = (char)(0x80 | (c >> 6 & 63)); out[k++] = (char)(0x80 | (c & 63)); }
        else { out[k++] = (char)(0xf0 | c >> 18); out[k++] = (char)(0x80 | (c >> 12 & 63)); out[k++] = (char)(0x80 | (c >> 6 & 63)); out[k++] = (char)(0x80 | (c & 63)); }
    }
    out[k] = 0;
}

static int header_valid(const uint8_t* slot)
{
    uint32_t sum = 0;
    for (int w = 0; w < 8; w++) sum += be32(slot + 4 * w);
    return sum == 0 && slot[0] == 1 && slot[1] == 1;
}

/* each 20 bytes are masked with the SHA-1 of the 20 before them as stored, the first with the inverted hash */
static int unscramble(const uint8_t* slot, uint8_t* plain)
{
    memcpy(plain, slot, SLOT_SIZE);
    memset(plain + 0x0c, 0, 4);
    uint8_t key[20], next[20], hash[20];
    for (int i = 0; i < 20; i++) key[i] = slot[HASH + i] ^ 0xff;
    for (int at = SCRAMBLED_START; at < HASHED; at += 20) {
        sha1(slot + at, 20, next);
        for (int i = 0; i < 20; i++) plain[at + i] ^= key[i];
        memcpy(key, next, 20);
    }
    sha1(plain, HASHED, hash);
    return !memcmp(hash, slot + HASH, 20);
}

/* the slot the game will load (the newest whose hash holds): its trainer and party into `out` */
static int read_progress(const uint8_t* data, const char* fix, GciSave* out, char why[GCI_WHY])
{
    int order[SLOTS], n = 0;
    int32_t count[SLOTS];
    for (int i = 0; i < SLOTS; i++) {
        const uint8_t* slot = data + SLOT_START + (size_t)i * SLOT_SIZE;
        if (!header_valid(slot)) FAIL("This save is damaged: the game would not open it. %s", fix);
        count[i] = (int32_t)be32(slot + 4);
        if (count[i] <= 0) continue;
        int at = n++;                       /* newest first, equal counts in card order */
        while (at && count[order[at - 1]] < count[i]) { order[at] = order[at - 1]; at--; }
        order[at] = i;
    }
    if (!n) FAIL("This %s save has no saved progress.", GAMES[0].title);
    uint8_t* plain = malloc(SLOT_SIZE);
    if (!plain) FAIL("Not enough memory to read the save.");
    for (int k = 0; k < n; k++) {
        if (!unscramble(data + SLOT_START + (size_t)order[k] * SLOT_SIZE, plain)) continue;
        out->damaged = k;
        text(plain + TRAINER, out->trainer);
        for (int i = 0; i < PARTY_SIZE; i++)
            if (be16(plain + PARTY + i * POKEMON)) text(plain + PARTY + i * POKEMON + NICKNAME, out->party[out->nparty++]);
        free(plain);
        return 1;
    }
    free(plain);
    FAIL("This save is damaged: none of its three copies can be read. %s", fix);
}

/* `bytes` holds the file's first min(length, HEADER + SIZE) bytes */
static int convert(const uint8_t* bytes, size_t length, int xd, GciSave* out, char why[GCI_WHY])
{
    const char* title = GAMES[xd].title;
    const int want = GAMES[xd].blocks;
    if (length < HEADER) return size_error(title, want, length, why);
    char name[33] = "";
    memcpy(name, bytes + 8, 32);
    const int blocks = (int)be16(bytes + 0x38);
    const int same_game = !memcmp(bytes, GAMES[xd].game, 6), same_name = !strcmp(name, GAMES[xd].name);
    const int whole = length == HEADER + (size_t)blocks * BLOCK;
    if (!xd && (length == HEADER + SIZE || whole)) {
        /* /^GC6.01$/ */
        if (!memcmp(bytes, "GC6", 3) && bytes[3] != '\n' && bytes[3] != '\r' && !memcmp(bytes + 4, "01", 2) && !same_game)
            FAIL("This save is from another region's %s. The game here is the North American version (GC6E01), so export a save from that version.", title);
        if (!same_game || !same_name)
            FAIL("This is not a %s save. Choose the 01-GC6E-pokemon_colosseum.gci save exported from Dolphin.", title);
    }
    if (xd && whole && (!same_game || !same_name)) {
        if (!memcmp(bytes, GAMES[1].game, 3) && same_name)
            FAIL("This save is from another region's %s. The game here is the North American version (%s), so export a save from that version.", title, GAMES[1].game);
        FAIL("This is not a %s save. Choose the 01-GXXE-PokemonXD.gci save exported from Dolphin.", title);
    }
    if (length != HEADER + (size_t)want * BLOCK) return size_error(title, want, length, why);
    if (blocks != want) FAIL("The GCI block count does not match its save data. Export the save again from Dolphin.");

    const uint8_t* data = bytes + HEADER;
    out->size = (size_t)want * BLOCK;
    if (!xd && !read_progress(data, words("Export the save again from Dolphin."), out, why)) return 0;
    out->data = malloc(out->size);
    if (!out->data) FAIL("Not enough memory to read the save.");
    memcpy(out->data, data, out->size);
    out->name = GAMES[xd].name;
    out->title = title;
    out->blocks = want;
    uint8_t* st = out->stat;
    memcpy(st, out->name, strlen(out->name));
    put32(st + 0x20, (uint32_t)out->size);
    memcpy(st + 0x24, bytes + 0x28, 4);     /* last modified */
    memcpy(st + 0x28, bytes, 6);
    st[0x2e] = bytes[7];                    /* banner format */
    memcpy(st + 0x30, bytes + 0x2c, 8);     /* icon address, format and speed */
    memcpy(st + 0x38, bytes + 0x3c, 4);     /* comment address */
    return 1;
}

int gci_read(const char* path, int xd, GciSave* out, char why[GCI_WHY])
{
    memset(out, 0, sizeof *out);
    xd = xd != 0;
    const size_t k = strlen(path);
    struct stat st;
    if (k < 4 || strcasecmp(path + k - 4, ".gci") || stat(path, &st) || !S_ISREG(st.st_mode)) FAIL("Choose a Dolphin .gci save file.");
    /* gci-save.js reads no further than this, and says this length of a bigger file */
    const size_t cap = HEADER + (xd ? (size_t)2048 * BLOCK : (size_t)SIZE) + 1;
    const size_t length = (size_t)st.st_size < cap ? (size_t)st.st_size : cap;
    const size_t need = length < HEADER + SIZE ? length : HEADER + SIZE;
    uint8_t* bytes = malloc(need ? need : 1);
    FILE* f = bytes ? fopen(path, "rb") : NULL;
    const int got = f && fread(bytes, 1, need, f) == need;
    if (f) fclose(f);
    if (!got) { free(bytes); FAIL("Could not read the file."); }
    const int ok = convert(bytes, length, xd, out, why);
    free(bytes);
    return ok;
}

void gci_free(GciSave* s)
{
    free(s->data);
    s->data = NULL;
}

int gci_import(const GciSave* s, const char* card_dir, int (*backup)(const char* dir, const char* reason), char why[GCI_WHY])
{
    char target[2][600], temp[2][600], file[2][64];
    snprintf(file[0], sizeof file[0], "%s.stat", s->name);
    snprintf(file[1], sizeof file[1], "%s.dat", s->name);     /* last */
    for (int i = 0; i < 2; i++) {
        snprintf(target[i], sizeof target[i], "%s/%s", card_dir, file[i]);
        snprintf(temp[i], sizeof temp[i], "%s/.%s.import", card_dir, file[i]);
        fs_recover(target[i]);              /* a replace cut short earlier: back before it is backed up */
    }
    if (backup(card_dir, "before-dolphin-import") < 0) FAIL("Your current saves could not be backed up, so nothing was imported: is the SD card full?");

    int blocks = s->blocks;
    DIR* d = opendir(card_dir);
    if (d) {
        struct dirent* e;
        char p[600];
        while ((e = readdir(d))) {
            const size_t n = strlen(e->d_name);
            if (n < 4 || strcmp(e->d_name + n - 4, ".dat") || !strcmp(e->d_name, file[1])) continue;
            struct stat st;
            snprintf(p, sizeof p, "%s/%s", card_dir, e->d_name);
            if (!stat(p, &st)) blocks += (int)((st.st_size + BLOCK - 1) / BLOCK);
        }
        closedir(d);
    }
    if (blocks > CARD_BLOCKS) FAIL("The memory card needs %d free blocks for this save.", s->blocks);

    char dir[600];                          /* mkdir -p; what fails shows at the writes */
    snprintf(dir, sizeof dir, "%s/", card_dir);
    for (char* c = strchr(dir + 1, '/'); c; c = strchr(c + 1, '/')) { *c = 0; mkdir(dir, 0755); *c = '/'; }

    const void* bytes[2] = { s->stat, s->data };
    const size_t len[2] = { sizeof s->stat, s->size };
    char* original[2] = { NULL, NULL };
    size_t original_len[2] = { 0, 0 };
    int ok = 1, replaced = 0, restored = 1;
    for (int i = 0; i < 2 && ok; i++) {
        struct stat st;
        if (!stat(target[i], &st) && (!S_ISREG(st.st_mode) || !(original[i] = fs_read_all(target[i], &original_len[i])))) ok = 0;
        FILE* f = ok ? fopen(temp[i], "wb") : NULL;
        if (!f) ok = 0;
        else {
            if (fwrite(bytes[i], 1, len[i], f) != len[i]) ok = 0;
            if (fclose(f)) ok = 0;
        }
    }
    while (ok && replaced < 2) {
        if (fs_replace(temp[replaced], target[replaced])) replaced++;
        else ok = 0;
    }
    if (!ok)
        for (int i = replaced - 1; i >= 0; i--) {
            if (original[i]) restored &= fs_write_atomic(target[i], original[i], original_len[i]);
            else restored &= !remove(target[i]);
        }
    for (int i = 0; i < 2; i++) { remove(temp[i]); free(original[i]); }
    if (!ok) FAIL("%s", restored ? "Importing failed, and your save is as it was: is the SD card full?"
                                 : "Import failed and could not restore every file. Your saves from before are in the newest backup.");
    return 1;
}

int gci_export(const char* card_dir, int xd, uint32_t (*clock)(time_t modified), const char* to, GciExport* out, char why[GCI_WHY])
{
    const char* const FIX = words("Restore a backup from the Saves tab, then try again.");
    xd = xd != 0;
    memset(out, 0, sizeof *out);
    const char* name = GAMES[xd].name;
    const size_t size = (size_t)GAMES[xd].blocks * BLOCK;
    char path[600], temp[700];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s.dat", card_dir, name);
    fs_recover(path);
    if (stat(path, &st)) FAIL("There is no %s save to export yet.", GAMES[xd].title);
    size_t n = 0, sn = 0;
    uint8_t* data = (uint8_t*)fs_read_all(path, &n);
    if (!data) FAIL("Could not read the file.");
    if (n != size) { free(data); FAIL("This save is damaged: it isn't the size the game writes. %s", FIX); }
    GciSave s = {0};
    if (!xd && !read_progress(data, FIX, &s, why)) { free(data); return 0; }
    snprintf(out->trainer, sizeof out->trainer, "%s", s.trainer);
    out->damaged = s.damaged;

    uint8_t h[HEADER] = {0};
    memcpy(h, GAMES[xd].game, 6);
    h[6] = 0xff;
    h[7] = 2;                               /* banner format */
    memcpy(h + 8, name, strlen(name));
    put32(h + 0x28, clock(st.st_mtime));
    put32(h + 0x2c, 0x40);                  /* icon address */
    put16(h + 0x30, 0x5555);                /* icon format */
    put16(h + 0x32, 0xaaaa);                /* icon speed */
    h[0x34] = 0x1c;                         /* public, no copy, no move, as the game sets it */
    put16(h + 0x36, 5);                     /* the first block after a card's system blocks */
    put16(h + 0x38, (unsigned)GAMES[xd].blocks);
    put16(h + 0x3a, 0xffff);
    if (xd) {                               /* (its icon and comment, as the game told the card) */
        snprintf(path, sizeof path, "%s/%s.stat", card_dir, name);
        uint8_t* stat_file = (uint8_t*)fs_read_all(path, &sn);
        if (stat_file && sn >= 0x3c) { h[7] = stat_file[0x2e]; memcpy(h + 0x2c, stat_file + 0x30, 8); memcpy(h + 0x3c, stat_file + 0x38, 4); }
        free(stat_file);
    }

    /* Dolphin's name for it, numbered when there is one already: nothing is written over */
    mkdir(to, 0755);
    int k = 1;
    for (; k < 100; k++) {
        if (k == 1) snprintf(out->file, sizeof out->file, "01-%.4s-%s.gci", GAMES[xd].game, name);
        else snprintf(out->file, sizeof out->file, "01-%.4s-%s-%d.gci", GAMES[xd].game, name, k);
        snprintf(path, sizeof path, "%s/%s", to, out->file);
        if (stat(path, &st)) break;
    }
    if (k == 100) { free(data); FAIL("There are already 99 exports in %s: move some away first.", to); }
    snprintf(temp, sizeof temp, "%s/.%s.export", to, out->file);
    FILE* f = fopen(temp, "wb");
    int ok = f && fwrite(h, 1, HEADER, f) == HEADER && fwrite(data, 1, size, f) == size;
    if (f && fclose(f)) ok = 0;
    uint8_t* back = ok ? (uint8_t*)fs_read_all(temp, &n) : NULL;   /* (what the SD card holds, before it gets its name) */
    ok = back && n == HEADER + size && !memcmp(back, h, HEADER) && !memcmp(back + HEADER, data, size);
    free(back);
    free(data);
    if (ok) ok = fs_replace(temp, path);
    if (!ok) { remove(temp); FAIL("Exporting failed: is the SD card full?"); }
    return 1;
}
