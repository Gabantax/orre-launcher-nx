/* Is the player's disc the original release? (the launcher's src/disc-check.js, read here from the ISO). A fan hack keeps the
 * retail game ID, and the port is made for the original disc's code and data: a changed one can crash where it isn't (later
 * generations' Pokémon and moves, the Story editor). Told once for each disc file, logged each run; playing isn't refused.
 * Each file's SHA-256 against the retail North American disc's: main.dol, common.fsys and XD's deck_archive.fsys (the same
 * hashes as disc-check.js RETAIL: a trimmed or NKit image keeps them whole). One translation unit with launcher.c, which
 * includes this; test/discheck-test.sh builds it on the host (DCHK_HOST, OpenSSL's SHA-256) and compares with disc-check.js. */
#ifndef COLO_DISCHECK_H
#define COLO_DISCHECK_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef DCHK_HOST
#include <openssl/sha.h>
typedef SHA256_CTX DchkSha;
static void dchk_begin(DchkSha* c) { SHA256_Init(c); }
static void dchk_add(DchkSha* c, const unsigned char* p, size_t n) { SHA256_Update(c, p, n); }
static void dchk_end(DchkSha* c, unsigned char h[32]) { SHA256_Final(h, c); }
#else
typedef Sha256Context DchkSha;
static void dchk_begin(DchkSha* c) { sha256ContextCreate(c); }
static void dchk_add(DchkSha* c, const unsigned char* p, size_t n) { sha256ContextUpdate(c, p, n); }
static void dchk_end(DchkSha* c, unsigned char h[32]) { sha256ContextGetHash(c, h); }
#endif

/* the retail files to check (lower-case hex SHA-256), NULL-terminated; the same values as disc-check.js RETAIL */
typedef struct { const char* name; const char* sha; } DchkFile;
static const DchkFile DCHK_COLOSSEUM[] = {
    {"main.dol", "7e6c00a3bd632126d5466cbab856c63ac3c52a5da20b60dba7e756538152c9f4"},
    {"common.fsys", "f83b73c524498c1ec3ea1c04d06d391bcd6ca7e1ddd318fa33bcca0d6cf5b19a"}, {0, 0}};
static const DchkFile DCHK_XD[] = {
    {"main.dol", "c8659341c252d1b088753d508769344eb6f092b5da5cc7cc0ce1560b32478c15"},
    {"common.fsys", "f791b64124db08ba97ce498be862160f264bcd8555114141a146ca698f08fc21"},
    {"deck_archive.fsys", "8b94a8850f74462e636d5b8fb1c56bd026007b62c7195512dd6b60c93ecc687e"}, {0, 0}};

static uint32_t dchk_be32(const unsigned char* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* where a file of the disc's root is (the file table: 12-byte entries, names after them); 1 found. Folders are skipped whole: only
 * the root's own files are checked, which is where these three live. Separate from disc.c on purpose: this file also builds on the
 * host for the test with no other dependency. */
static int dchk_root_file(FILE* f, const char* name, uint32_t* offset, uint32_t* size)
{
    unsigned char head[0x440];
    if (fseek(f, 0, SEEK_SET) || fread(head, 1, sizeof head, f) != sizeof head) return 0;
    const uint32_t fst_off = dchk_be32(head + 0x424), fst_size = dchk_be32(head + 0x428);
    if (!fst_size || fst_size > 0x1000000) return 0;
    unsigned char* fst = malloc(fst_size);
    if (!fst) return 0;
    int found = 0;
    if (!fseek(f, (long)fst_off, SEEK_SET) && fread(fst, 1, fst_size, f) == fst_size && fst_size >= 12) {
        const uint32_t count = dchk_be32(fst + 8);
        if (count && (uint64_t)count * 12 <= fst_size) {
            for (uint32_t i = 1; i < count;) {
                const uint32_t word = dchk_be32(fst + i * 12), at = count * 12 + (word & 0xffffff);
                if (word >> 24 == 1) { const uint32_t next = dchk_be32(fst + i * 12 + 8); i = next > i ? next : i + 1; continue; }   /* (a folder: past it) */
                if (at < fst_size && !strncasecmp((const char*)fst + at, name, fst_size - at) && strlen(name) == strnlen((const char*)fst + at, fst_size - at)) {
                    *offset = dchk_be32(fst + i * 12 + 4); *size = dchk_be32(fst + i * 12 + 8); found = 1; break;
                }
                i++;
            }
        }
    }
    free(fst);
    return found;
}

/* disc.js dolExtent: main.dol is at the header's 0x420, as long as its last section ends */
static int dchk_dol(FILE* f, uint32_t* offset, uint32_t* size)
{
    unsigned char head[0x440], dol[0x100];
    if (fseek(f, 0, SEEK_SET) || fread(head, 1, sizeof head, f) != sizeof head) return 0;
    *offset = dchk_be32(head + 0x420);
    if (fseek(f, (long)*offset, SEEK_SET) || fread(dol, 1, sizeof dol, f) != sizeof dol) return 0;
    uint32_t end = 0x100;
    for (int i = 0; i < 18; i++) {
        const uint32_t sz = dchk_be32(dol + 0x90 + i * 4);
        if (sz && dchk_be32(dol + i * 4) + sz > end) end = dchk_be32(dol + i * 4) + sz;
    }
    *size = end;
    return 1;
}

/* (streamed through a 64 KiB static buffer, so main.dol and the fsys files, tens of MB, need no memory; not thread-safe because of it) */
/* a disc file's SHA-256 as hex: 1 read, 0 the disc has no such file, -1 it can't be read */
static int dchk_hash(FILE* f, const char* name, char hex[65])
{
    uint32_t offset = 0, size = 0;
    if (!strcmp(name, "main.dol")) { if (!dchk_dol(f, &offset, &size)) return -1; }
    else if (!dchk_root_file(f, name, &offset, &size)) return 0;
    if (fseek(f, (long)offset, SEEK_SET)) return -1;
    DchkSha c;
    dchk_begin(&c);
    static unsigned char buf[64 << 10];
    for (uint32_t done = 0; done < size;) {
        const size_t want = size - done < sizeof buf ? size - done : sizeof buf;
        if (fread(buf, 1, want, f) != want) return -1;
        dchk_add(&c, buf, want);
        done += (uint32_t)want;
    }
    unsigned char h[32];
    dchk_end(&c, h);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", h[i]);
    return 1;
}

/* The checked files of the disc that aren't the retail disc's, "main.dol, common.fsys" in out: how many, -1 when it can't be read.
 * (a file the disc lacks counts as changed, as disc-check.js: its hash is null) */
static int dchk_changed(const char* iso, int xd, char* out, size_t n)
{
    FILE* f = fopen(iso, "rb");
    out[0] = 0;
    if (!f) return -1;
    int changed = 0;
    for (const DchkFile* r = xd ? DCHK_XD : DCHK_COLOSSEUM; r->name; r++) {
        char hex[65] = "";
        const int got = dchk_hash(f, r->name, hex);
        if (got < 0) { fclose(f); return -1; }
        if (got == 1 && !strcmp(hex, r->sha)) continue;
        size_t l = strlen(out);
        snprintf(out + l, n - l, "%s%s", changed++ ? ", " : "", r->name);
    }
    fclose(f);
    return changed;
}
#endif
