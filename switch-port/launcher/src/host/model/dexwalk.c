/* The Pokédex's Walking and Running on the Switch: reads walks.bin (see dexwalk.h, walks-data.js).
 *
 * walks.bin layout (little-endian, version 1):
 *   16-byte header: "OWLK", version, mon count, blob count
 *   mon table:  mon count x (uint16 National number, uint16 blob index)
 *   blob table: blob count x (uint32 file offset, uint32 size)
 *   blobs: uint16 joints, walk frames, run frames (0 = no run), 2 pad bytes, then the walk clip, then the run clip.
 *   A clip is joints x 9 channels; each channel is float low, float step, and when step != 0 one uint16 per frame
 *   (value = low + n * step), else it is constant.
 * Only the two tables are kept in RAM; a blob is read from the file when its Pokémon is shown (the page's thread only). */
#include "dexwalk.h"
#include "bytes.h"
#include "words.h"   /* (its messages in the menu language) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

struct DexWalk { char* path; int nmon, nblob; uint16_t* mon; uint32_t* blob; };   /* mon: pairs (national, blob); blob: pairs (at, size) */

static float rdf(const unsigned char* p) { const uint32_t u = le32(p); float f; memcpy(&f, &u, 4); return f; }

DexWalk* dexwalk_open(const char* path, char* why, size_t ws)
{
    FILE* f = fopen(path, "rb");
    if (!f) { snprintf(why, ws, "there is no walks.bin (sd-extras.js --colosseum ... makes it)"); return NULL; }
    unsigned char h[16];
    DexWalk* w = NULL;
    if (fread(h, 1, 16, f) != 16 || memcmp(h, "OWLK", 4) || le32(h + 4) != 1) { snprintf(why, ws, "walks.bin is of another version"); goto fail; }
    const uint32_t nmon = le32(h + 8), nblob = le32(h + 12);
    if (nmon > 4096 || nblob > 4096) { snprintf(why, ws, "walks.bin is damaged"); goto fail; }
    w = calloc(1, sizeof *w);
    unsigned char* t = malloc((size_t)nmon * 4 + (size_t)nblob * 8 + 1);
    if (!w || !t) { free(t); snprintf(why, ws, "out of memory"); goto fail; }
    w->path = strdup(path);
    w->mon = malloc(sizeof(uint16_t) * 2 * (nmon + 1)); w->blob = malloc(sizeof(uint32_t) * 2 * (nblob + 1));
    if (!w->path || !w->mon || !w->blob || fread(t, 1, (size_t)nmon * 4 + (size_t)nblob * 8, f) != (size_t)nmon * 4 + (size_t)nblob * 8) {
        free(t); snprintf(why, ws, "walks.bin is cut short"); goto fail;
    }
    for (uint32_t i = 0; i < nmon; i++) { w->mon[i * 2] = (uint16_t)le16(t + i * 4); w->mon[i * 2 + 1] = (uint16_t)le16(t + i * 4 + 2); if (w->mon[i * 2 + 1] >= nblob) { free(t); snprintf(why, ws, "walks.bin is damaged"); goto fail; } }
    for (uint32_t i = 0; i < nblob; i++) { w->blob[i * 2] = le32(t + nmon * 4 + i * 8); w->blob[i * 2 + 1] = le32(t + nmon * 4 + i * 8 + 4); }
    free(t);
    w->nmon = (int)nmon; w->nblob = (int)nblob;
    fclose(f);
    return w;
fail:
    fclose(f);
    dexwalk_close(w);
    return NULL;
}

void dexwalk_close(DexWalk* w)
{
    if (!w) return;
    free(w->path); free(w->mon); free(w->blob); free(w);
}

/* a Pokémon's blob index, -1 when it has none (a linear scan: at most a few hundred entries) */
static int blob_of(const DexWalk* w, int national)
{
    for (int i = 0; i < w->nmon; i++) if (w->mon[i * 2] == national) return w->mon[i * 2 + 1];
    return -1;
}

int dexwalk_has(const DexWalk* w, int national) { return w && blob_of(w, national) >= 0; }

/* one clip's bytes (frames x joints x 9 values, each a lowest and a step, and a 16-bit number a frame when it moves) as floats (out NULL: only counted); the bytes used, or 0 when cut short */
static size_t clip_read(const unsigned char* p, size_t n, int frames, int joints, float* out)
{
    size_t at = 0;
    for (int k = 0; k < joints * 9; k++) {
        if (at + 8 > n) return 0;
        const float low = rdf(p + at), step = rdf(p + at + 4);
        at += 8;
        if (step != 0) {
            if (at + (size_t)frames * 2 > n) return 0;
            if (out) for (int f = 0; f < frames; f++) out[(size_t)f * joints * 9 + k] = low + (float)le16(p + at + (size_t)f * 2) * step;
            at += (size_t)frames * 2;
        } else if (out) for (int f = 0; f < frames; f++) out[(size_t)f * joints * 9 + k] = low;
    }
    return at;
}

float* dexwalk_values(const DexWalk* w, int national, int run, int joints, int* frames, char* why, size_t ws)
{
    const int b = w ? blob_of(w, national) : -1;
    if (b < 0) { snprintf(why, ws, "it has no walk in walks.bin"); return NULL; }
    const uint32_t at = w->blob[b * 2], size = w->blob[b * 2 + 1];
    unsigned char* p = size >= 8 && size < (256u << 20) ? malloc(size) : NULL;
    FILE* f = p ? fopen(w->path, "rb") : NULL;
    float* out = NULL;
    if (!f || fseek(f, (long)at, SEEK_SET) || fread(p, 1, size, f) != size) { snprintf(why, ws, "walks.bin can't be read"); goto done; }
    const int nj = (int)le16(p), wf = (int)le16(p + 2), rf = (int)le16(p + 4);
    if (nj != joints) { snprintf(why, ws, words("its walk is for a model of %d joints, not %d"), nj, joints); goto done; }
    if (wf < 1 || nj < 1) { snprintf(why, ws, "walks.bin is damaged"); goto done; }
    const size_t per = (size_t)nj * 9;
    const int have_run = rf > 0, take = run && have_run ? rf : wf;
    out = malloc(sizeof(float) * per * (size_t)take);
    if (!out) { snprintf(why, ws, "out of memory"); goto done; }
    size_t pos = 8;
    if (run && have_run) {   /* (the walk's bytes first: its length is only known by reading it) */
        const size_t used = clip_read(p + pos, size - pos, wf, nj, NULL);
        if (!used) { free(out); out = NULL; snprintf(why, ws, "walks.bin is cut short"); goto done; }
        pos += used;
    }
    if (!clip_read(p + pos, size - pos, take, nj, out)) { free(out); out = NULL; snprintf(why, ws, "walks.bin is cut short"); goto done; }
    *frames = take;
done:
    if (f) fclose(f);
    free(p);
    return out;
}
