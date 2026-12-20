/* The launcher's converted data (bake.h). */
#include "bake.h"
#include "fsutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

uint64_t bake_fnv(uint64_t h, const void* p, size_t n)
{
    const unsigned char* b = p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001b3ull; }
    return h;
}

static uint32_t be32(const unsigned char* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

uint64_t bake_disc_key(const char* iso)
{
    struct stat st;
    if (!iso || stat(iso, &st) != 0 || st.st_size < 0x440) return 0;
    FILE* f = fopen(iso, "rb");
    if (!f) return 0;
    unsigned char head[0x440];
    uint64_t h = BAKE_FNV;
    const long long size = (long long)st.st_size;
    h = bake_fnv(h, &size, sizeof size);
    int ok = fread(head, sizeof head, 1, f) == 1;
    if (ok) {
        h = bake_fnv(h, head, sizeof head);   /* (the game's id, version, name and where its files lie) */
        const uint32_t fst = be32(head + 0x424), n = be32(head + 0x428);
        if (fst && n && n <= (8u << 20) && (long long)fst + n <= size) {   /* the file table: every file's place and size */
            unsigned char* t = malloc(n);
            ok = t && fseek(f, (long)fst, SEEK_SET) == 0 && fread(t, n, 1, f) == 1;
            if (ok) h = bake_fnv(h, t, n);
            free(t);
        }
    }
    fclose(f);
    if (!ok) return 0;
    return h ? h : 1;
}

void bake_free(BakeSet* s)
{
    for (int i = 0; i < s->n && i < BAKE_PARTS; i++) free(s->data[i]);
    memset(s, 0, sizeof *s);
}

static void path_of(const char* dir, const char* name, char* out, size_t n) { snprintf(out, n, "%s/cache/%s", dir, name); }

typedef struct { char magic[4]; uint32_t layout, version, parts; uint64_t disc; } Head;

int bake_read(const char* dir, const char* name, uint32_t version, uint64_t disc, BakeSet* out)
{
    memset(out, 0, sizeof *out);
    if (!disc) return 0;   /* (the disc not readable just now: the file may well be its, so it stays) */
    char path[700];
    path_of(dir, name, path, sizeof path);
    fs_recover(path);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    Head h;
    uint64_t sz[BAKE_PARTS], sum[BAKE_PARTS];
    int ok = disc && fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.magic, "ORBK", 4) && h.layout == 1 && h.version == version &&
             h.disc == disc && h.parts >= 1 && h.parts <= BAKE_PARTS;
    for (uint32_t i = 0; ok && i < h.parts; i++)
        ok = fread(&sz[i], 8, 1, f) == 1 && fread(&sum[i], 8, 1, f) == 1 && sz[i] <= (512ull << 20);
    for (uint32_t i = 0; ok && i < h.parts; i++) {
        out->data[i] = malloc(sz[i] ? (size_t)sz[i] : 1);
        out->size[i] = (size_t)sz[i];
        out->n = (int)i + 1;
        ok = out->data[i] && (!sz[i] || fread(out->data[i], (size_t)sz[i], 1, f) == 1) && bake_fnv(BAKE_FNV, out->data[i], (size_t)sz[i]) == sum[i];
    }
    if (ok) { unsigned char extra; ok = fread(&extra, 1, 1, f) == 0; }   /* (more after it: not what was written) */
    fclose(f);
    if (!ok) { bake_free(out); remove(path); }
    return ok;
}

int bake_write(const char* dir, const char* name, uint32_t version, uint64_t disc, const BakeSet* in)
{
    if (!disc || in->n < 1 || in->n > BAKE_PARTS) return 0;
    char path[700], tmp[720];
    path_of(dir, name, path, sizeof path);
    {   /* the folders: cache/ and the name's own */
        char d[700];
        snprintf(d, sizeof d, "%s/cache", dir);
        mkdir(d, 0755);
        snprintf(d, sizeof d, "%s", path);
        char* slash = strrchr(d, '/');
        if (slash) { *slash = 0; mkdir(d, 0755); }
    }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) return 0;
    Head h = {{'O', 'R', 'B', 'K'}, 1, version, (uint32_t)in->n, disc};
    int ok = fwrite(&h, sizeof h, 1, f) == 1;
    for (int i = 0; ok && i < in->n; i++) {
        const uint64_t s = in->size[i], sum = bake_fnv(BAKE_FNV, in->data[i], in->size[i]);
        ok = fwrite(&s, 8, 1, f) == 1 && fwrite(&sum, 8, 1, f) == 1;
    }
    for (int i = 0; ok && i < in->n; i++) ok = !in->size[i] || fwrite(in->data[i], in->size[i], 1, f) == 1;
    if (fclose(f) != 0 || !ok) { remove(tmp); return 0; }
    return fs_replace(tmp, path);
}
