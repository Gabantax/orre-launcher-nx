/* The game disc reader the launcher shares: ISO/GCM file table, FSYS archives and LZSS (see disc.h).
 * It is the PC launcher's src/disc.js and src/fsys.js in C; dexdisc.c (Pokédex), jukebox.c (songs) and title_logo.cpp
 * (the Play page's pictures) read the disc through it. Reads are bounds-checked; nothing here writes.
 *
 * Ownership: a Disc owns its FILE* and the file table; the caller closes it with disc_close. There are no globals and no
 * locking, so a Disc must be used by one thread at a time (the seek+read in disc_read is not atomic). All numbers on a
 * GameCube disc are big-endian. */
#include "disc.h"

#include <stdlib.h>
#include "bytes.h"   /* be32_at: 0 past a buffer's end (a damaged disc reads as zeros, not as a crash) */
#include <string.h>
#include <strings.h>

typedef uint8_t u8;
typedef uint32_t u32;

/* seek + read in one step; 0 on a short read, so callers never see half a table */
/* why: the Pokédex's models are read from the page's disc on its worker while the page reads sprites from it (2026-12-23):
 * the seek and the read under the file's own lock, so two threads never split them */
int disc_read(Disc* d, void* out, u32 offset, u32 size)
{
    if (!d->f) return 0;
    flockfile(d->f);
    const int ok = !fseeko(d->f, (off_t)offset, SEEK_SET) && fread(out, 1, size, d->f) == size;
    funlockfile(d->f);
    return ok;
}

void disc_close(Disc* d)
{
    if (d->f) fclose(d->f);
    for (int i = 0; i < d->n; i++) free(d->files[i].name);
    free(d->files);
    memset(d, 0, sizeof *d);
}

/* GCM layout: the header's 0x424/0x428 hold the file table (FST) offset and size. The FST is 12-byte entries (flag/name offset,
 * file offset or parent, size or end) followed by a name string table; entry 0 is the root and its size field is the entry count. */
int disc_open(Disc* d, const char* path, char* why, size_t ws)
{
    memset(d, 0, sizeof *d);
    d->f = fopen(path, "rb");
    if (!d->f) { snprintf(why, ws, "the game disc can't be opened"); return 0; }
    u8 head[0x440];
    if (!disc_read(d, head, 0, sizeof head)) { snprintf(why, ws, "the game disc file is incomplete"); return 0; }
    memcpy(d->id, head, 6);
    const u32 fst_off = be32_at(head, sizeof head, 0x424), fst_size = be32_at(head, sizeof head, 0x428);
    if (!fst_size || fst_size > 0x1000000) { snprintf(why, ws, "the game disc's file table appears to be damaged"); return 0; }
    u8* fst = malloc(fst_size);
    if (!fst || !disc_read(d, fst, fst_off, fst_size)) { free(fst); snprintf(why, ws, "the game disc's file table can't be read"); return 0; }
    const u32 count = be32_at(fst, fst_size, 8), strings = count * 12;
    if (!count || strings > fst_size) { free(fst); snprintf(why, ws, "the game disc's file table appears to be damaged"); return 0; }
    d->files = calloc(count, sizeof *d->files);
    /* the table lists a directory's entries after it, up to the entry `end`: a stack of open directories gives each path */
    struct { u32 end; char path[512]; } dirs[32];
    int depth = 0;
    dirs[0].end = count; dirs[0].path[0] = 0;
    for (u32 i = 1; i < count && d->files; i++) {
        while (depth > 0 && i >= dirs[depth].end) depth--;
        const u32 word = be32_at(fst, fst_size, i * 12), is_dir = word >> 24 == 1, at = strings + (word & 0xffffff);
        const char* nm = at < fst_size ? (const char*)fst + at : "";
        char full[480];
        snprintf(full, sizeof full, "%s%.*s", dirs[depth].path, (int)strnlen(nm, fst_size - (at < fst_size ? at : fst_size)), nm);
        for (char* c = full; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
        if (is_dir) {
            if (depth + 1 < 32) { depth++; dirs[depth].end = be32_at(fst, fst_size, i * 12 + 8); snprintf(dirs[depth].path, sizeof dirs[depth].path, "%s/", full); }
        } else d->files[d->n++] = (DFile){ strdup(full), be32_at(fst, fst_size, i * 12 + 4), be32_at(fst, fst_size, i * 12 + 8) };
    }
    free(fst);
    if (!d->files) { snprintf(why, ws, "out of memory"); return 0; }
    return 1;
}

/* linear scan: the table has a few thousand entries and callers look up a handful of names per run */
const DFile* disc_file(const Disc* d, const char* name)
{
    for (int i = 0; i < d->n; i++) if (!strcasecmp(d->files[i].name, name)) return &d->files[i];
    return NULL;
}

/* Header: "LZSS", big-endian unpacked size at 4, data from 16. The ring starts at 0xfee (the classic LZSS variant, 4 KiB window,
 * lengths 3..18); a flag byte's bits are read low to high, 1 = literal. Truncated input stops early and returns what was made. */
u8* lzss(const u8* src, size_t n, u32* out_size)
{
    if (n < 16 || memcmp(src, "LZSS", 4)) {
        u8* copy = malloc(n ? n : 1);
        if (copy) memcpy(copy, src, n);
        *out_size = (u32)n;
        return copy;
    }
    const u32 size = be32_at(src, n, 4);
    u8* out = malloc(size ? size : 1);
    if (!out) return NULL;
    /* a 4 KiB ring of the last bytes out; a flag byte tells for each of 8 items a literal byte or a (ring offset, length) pair */
    u8 ring[4096] = {0};
    size_t from = 16; u32 to = 0, write = 0xfee, flags = 0;
    while (from < n && to < size) {
        flags >>= 1;
        if (!(flags & 0x100)) { flags = src[from++] | 0xff00; if (from >= n) break; }
        if (flags & 1) { const u8 byte = src[from++]; out[to++] = byte; ring[write] = byte; write = (write + 1) & 0xfff; continue; }
        if (from + 1 >= n) break;
        const u32 low = src[from], high = src[from + 1];
        from += 2;
        const u32 offset = low | ((high & 0xf0) << 4), length = (high & 0x0f) + 3;
        for (u32 k = 0; k < length && to < size; k++) { const u8 byte = ring[(offset + k) & 0xfff]; out[to++] = byte; ring[write] = byte; write = (write + 1) & 0xfff; }
    }
    *out_size = to;
    return out;
}

/* ---- FSYS archives: a 0x40+ byte header ("FSYS", entry count at 0xc, list of record offsets at the offset kept at 0x18); each
 * record holds id, data offset, size, flags (top bit: LZSS-packed), packed size, file type and the offset of its name string. */
void fsys_close(Fsys* a) { free(a->e); memset(a, 0, sizeof *a); }

/* The record and name tables sit anywhere in the head, so the head is read in growing steps (64 KiB, x4, up to 16 MiB) until
 * every record and name lies inside it. */
int fsys_open(Disc* d, Fsys* a, const char* name)
{
    memset(a, 0, sizeof *a);
    a->file = disc_file(d, name);
    if (!a->file) return 0;
    u8* head = NULL;
    for (u32 want = 0x10000;; want *= 4) {
        const u32 n = want < a->file->size ? want : a->file->size;
        free(head);
        head = malloc(n ? n : 1);
        if (!head || !disc_read(d, head, a->file->offset, n) || n < 0x40 || memcmp(head, "FSYS", 4)) { free(head); return 0; }
        const u32 count = be32_at(head, n, 0x0c), list = be32_at(head, n, be32_at(head, n, 0x18));
        int complete = (size_t)list + (size_t)count * 4 <= n && count < 100000;
        if (complete) {
            free(a->e);
            a->e = calloc(count ? count : 1, sizeof *a->e);
            a->n = (int)count;
            for (u32 i = 0; i < count && complete && a->e; i++) {
                const u32 rec = be32_at(head, n, list + i * 4);
                if ((size_t)rec + 40 > n) { complete = 0; break; }
                FEntry* e = &a->e[i];
                e->id = be32_at(head, n, rec); e->offset = be32_at(head, n, rec + 4); e->size = be32_at(head, n, rec + 8); e->flags = be32_at(head, n, rec + 12);
                e->stored = be32_at(head, n, rec + 20); e->type = be32_at(head, n, rec + 32);
                const u32 nm = be32_at(head, n, rec + 36);
                if (nm < a->file->size && nm >= n) { complete = 0; break; }   /* a name past what is read: read more */
                if (nm < n) snprintf(e->name, sizeof e->name, "%.*s", (int)strnlen((const char*)head + nm, n - nm), (const char*)head + nm);
            }
        }
        if (complete && a->e) { free(head); return 1; }
        if (n >= a->file->size || want > (1u << 24)) { free(head); return 0; }
    }
}

/* Packed entries (flags top bit) are read at their packed size and run through lzss; plain ones are returned as stored. */
u8* fsys_data(Disc* d, const Fsys* a, const FEntry* e, u32* size)
{
    const int packed = (e->flags & 0x80000000u) != 0;
    const u32 n = packed ? e->stored : e->size;
    if (e->offset > a->file->size || n > a->file->size - e->offset) return NULL;
    u8* raw = malloc(n ? n : 1);
    if (!raw || !disc_read(d, raw, a->file->offset + e->offset, n)) { free(raw); return NULL; }
    if (!packed) { *size = n; return raw; }
    u8* out = lzss(raw, n, size);
    free(raw);
    return out;
}

/* the last match wins: a later duplicate overrides an earlier one, as in fsys.js */
const FEntry* fsys_named(const Fsys* a, const char* name) { const FEntry* f = NULL; for (int i = 0; i < a->n; i++) if (!strcmp(a->e[i].name, name)) f = &a->e[i]; return f; }
const FEntry* fsys_id(const Fsys* a, u32 id) { const FEntry* f = NULL; for (int i = 0; i < a->n; i++) if (a->e[i].id == id) f = &a->e[i]; return f; }
