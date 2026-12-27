/* The start screen's actors (titlemodels.h). */
#include "titlemodels.h"
#include "dexdisc.h"
#include "dexhsd.h"
#include "bake.h"
#include "fsutil.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* a model file of the disc: a pkx archive, or entry `id` of an archive (dexdisc_model_pkx) */
typedef struct { const char* file; uint32_t id; int has_entry; } Actor;
/* ui/titlestage.h places them in this order. Change a list: raise CACHE_VERSION. */
static const Actor ACTORS[2][TITLE_ACTORS] = {
    {{"pkx_ken_a1.fsys", 0, 0}, {"pkx_blacky.fsys", 0, 0}, {"pkx_eifie.fsys", 0, 0}},                   /* Wes, Umbreon, Espeon */
    {{"pkx_darklugia.fsys", 0, 0}, {"people_archive.fsys", 0x169f0400, 1}, {"pkx_eievui.fsys", 0, 0}},  /* Shadow Lugia, Michael, Eevee */
};
/* (also raise it when dexhsd.c's payload changes: the cache is otherwise only remade for another disc. 2: the disc by
 * bake_disc_key, not its file's time, so a cache made on a PC by launcher/export is taken on the console) */
enum { CACHE_VERSION = 2, ACTOR_MAX = 64 << 20 };

void titlemodels_free(TitleSet* s)
{
    for (int i = 0; i < TITLE_ACTORS; i++) free(s->payload[i]);
    memset(s, 0, sizeof *s);
}

/* "LTTL", version, xd, the disc's size and fingerprint (bake.h), then each actor's size and payload */
typedef struct { int64_t size; uint64_t key; } Disc_;
static void cache_head(int64_t head[4], int xd, const Disc_* st)
{
    head[0] = CACHE_VERSION; head[1] = xd; head[2] = st->size; head[3] = (int64_t)st->key;
}

static int cache_read(const char* file, int xd, const Disc_* st, TitleSet* out)
{
    FILE* f = fopen(file, "rb");
    if (!f) return 0;
    char magic[4];
    int64_t head[4], want[4];
    cache_head(want, xd, st);
    int ok = fread(magic, 4, 1, f) == 1 && !memcmp(magic, "LTTL", 4) && fread(head, sizeof head, 1, f) == 1 && !memcmp(head, want, sizeof head);
    for (int i = 0; ok && i < TITLE_ACTORS; i++) {
        uint32_t n = 0;
        ok = fread(&n, 4, 1, f) == 1 && n && n <= ACTOR_MAX && (out->payload[i] = malloc(n)) && fread(out->payload[i], n, 1, f) == 1;
        out->size[i] = n;
    }
    fclose(f);
    if (!ok) titlemodels_free(out);
    return ok;
}

static void cache_write(const char* dir, const char* file, int xd, const Disc_* st, const TitleSet* s)
{
    char path[400];
    snprintf(path, sizeof path, "%s/cache", dir);
    mkdir(path, 0755);
    char tmp[420];
    snprintf(tmp, sizeof tmp, "%s.tmp", file);   /* (whole, then moved over: fsutil.h) */
    FILE* f = fopen(tmp, "wb");
    if (!f) return;
    int64_t head[4];
    cache_head(head, xd, st);
    int ok = fwrite("LTTL", 4, 1, f) == 1 && fwrite(head, sizeof head, 1, f) == 1;
    for (int i = 0; ok && i < TITLE_ACTORS; i++) {
        const uint32_t n = (uint32_t)s->size[i];
        ok = fwrite(&n, 4, 1, f) == 1 && fwrite(s->payload[i], n, 1, f) == 1;
    }
    if (fclose(f) != 0 || !ok) remove(tmp);
    else fs_replace(tmp, file);
}

/* One actor's payload, playing its battle idle (slot 0's clip, as the Story editor's portraits) where it has one. */
static unsigned char* actor_payload(DexDisc* dx, const Actor* a, size_t* size, char* why, size_t ws)
{
    size_t n = 0;
    unsigned char* pkx = dexdisc_model_pkx(dx, a->file, a->id, a->has_entry, &n, why, ws);
    if (!pkx) return NULL;
    dexhsd_force_clip = -1;
    unsigned char* p = dexhsd_payload(pkx, n, size, why, ws);   /* (this notes the model's motion slots) */
    if (p && !a->has_entry && dexhsd_slot_count > 0 && dexhsd_slot_clip[0] >= 0) {
        free(p);
        dexhsd_force_clip = dexhsd_slot_clip[0];
        p = dexhsd_payload(pkx, n, size, why, ws);
        dexhsd_force_clip = -1;
    }
    free(pkx);
    return p;
}

static int quitting(const int* quit) { return quit && __atomic_load_n(quit, __ATOMIC_ACQUIRE); }

int titlemodels_load(int xd, const char* iso, const char* dir, TitleSet* out, const int* quit, char* why, size_t ws)
{
    memset(out, 0, sizeof *out);
    why[0] = 0;
    xd = xd != 0;
    struct stat fst;
    Disc_ st = {0, 0};
    if (stat(iso, &fst) || !(st.key = bake_disc_key(iso))) { snprintf(why, ws, "no disc"); return 0; }
    st.size = (int64_t)fst.st_size;
    char file[400];
    snprintf(file, sizeof file, "%s/cache/title-models.bin", dir);
    if (cache_read(file, xd, &st, out)) { out->cached = 1; return 1; }
    if (quitting(quit)) return 0;
    DexDisc* dx = dexdisc_open(iso, why, ws);
    if (!dx) return 0;
    int ok = 1;
    for (int i = 0; ok && i < TITLE_ACTORS; i++)
        ok = !quitting(quit) && (out->payload[i] = actor_payload(dx, &ACTORS[xd][i], &out->size[i], why, ws)) != NULL;
    dexdisc_close(dx);
    if (ok) cache_write(dir, file, xd, &st, out);
    else titlemodels_free(out);
    return ok;
}
