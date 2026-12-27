/* Switch only. The later generations' models stay on the SD card until the game wants one, as the game's own models
 * stay on the disc. A generations file with the 3DS models (sd-extras.js --models) is ~800 MB, ~690 MB of it models
 * (SPEC's 950, FORM's 512 at rules7-pokemon4-pokemon6-pokemon7.bin); the game read it whole into memory at each start
 * and made every pack Pokemon's model archive there (Colosseum: compressed), behind a loading screen
 * (host/preload.cpp). Now colo_packsd_read reads the file without its model bytes, each model blob a stub naming where
 * it lies, so the readers (host/pokemonpacks.c, host/xd/packs.c, host/packlooks.c) walk the same chunks as before. A
 * model's archive is made when the game opens its file (the packs' open hook, before DVDFastOpen reads its size), from
 * the model read from the SD card then (or by the prefetch thread, at a battle's start: the parties' Pokemon), and
 * kept up to a memory cap; one let go is made again into the same place on the disc when it is opened again.
 * Port patch 198-host-switch-packs-models-on-sd. */
#if defined(__SWITCH__) || defined(COLO_PACKSD_TEST)
#include "packsd.h"
#include <malloc.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

int colo_disc_swap(int entry, const u8* head, u32 head_n);   /* host/dvd.c (port patch 197) */

enum {
    TAG_SPEC = 0x53504543, TAG_FORM = 0x464F524D, TAG_LOOK = 0x4C4F4F4B,
    STUB_MAGIC = 0x504B5344 /* PKSD */, MIN_STUBBED = 0x40, SPECIES_SIZE = 0x11C, ASSETS = 6,
    WIN = 256 << 10, AHEAD = 64 << 10, SMALL = 4 << 10,
    RAW_CAP = 32 << 20, QUEUE = 64
};

static u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u16 be16(const u8* p) { return (u16)(p[0] << 8 | p[1]); }
static void put32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static u64 align4(u64 v) { return (v + 3) & ~3ull; }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* ---- the file: one handle, reads at an offset under a lock (the game's thread and the prefetch thread) ---- */
static FILE* sd;
static u64 sd_n;
static pthread_mutex_t io_lock = PTHREAD_MUTEX_INITIALIZER;
static int sd_pread(void* dst, u64 off, u32 n)
{
    if (!sd || off > sd_n || n > sd_n - off) return 0;
    pthread_mutex_lock(&io_lock);
    int ok = fseeko(sd, (off_t)off, SEEK_SET) == 0 && fread(dst, 1, n, sd) == n;
    pthread_mutex_unlock(&io_lock);
    return ok;
}
/* memory for a read of the file service: whole pages of its own. While the service writes into pages the kernel takes
 * them from the process, and another thread touching a neighbour on one of them faults (CLAUDE.md, patch 163) */
static u8* page_alloc(u32 n) { return memalign(0x1000, ((size_t)n + 0xFFF) & ~(size_t)0xFFF); }

/* ---- the image ---- */
typedef struct { u8* d; u64 n, cap; } Out;
static u8* out_room(Out* o, u64 n)
{
    if (o->n + n > o->cap) {
        u64 cap = o->cap ? o->cap : 16u << 20;
        while (cap < o->n + n) cap += cap / 2;
        u8* d = realloc(o->d, (size_t)cap);
        if (!d) return NULL;
        o->d = d; o->cap = cap;
    }
    u8* p = o->d + o->n;
    o->n += n;
    return p;
}
typedef struct { u8* buf; u64 off; u32 len; u64 reads, bytes; } Win;
/* [off, off + len) of the file, from the window or read into it (at least `ahead` bytes from off) */
static const u8* need(Win* w, u64 off, u32 len, u32 ahead)
{
    if (w->len && off >= w->off && off + len <= w->off + w->len) return w->buf + (off - w->off);
    if (len > WIN || off > sd_n || len > sd_n - off) return NULL;
    u32 want = len > ahead ? len : ahead;
    if (want > WIN) want = WIN;
    if (want > sd_n - off) want = (u32)(sd_n - off);
    w->len = 0;
    if (!sd_pread(w->buf, off, want)) return NULL;
    w->off = off; w->len = want; w->reads++; w->bytes += want;
    return w->buf;
}
static int copy(Win* w, Out* o, u64 off, u64 len, u32 ahead)
{
    if (!len) return 1;
    if (len <= SMALL || (w->len && off >= w->off && off + len <= w->off + w->len)) {
        const u8* p = need(w, off, (u32)len, ahead);
        u8* q = p ? out_room(o, len) : NULL;
        if (q) memcpy(q, p, len);
        return q != NULL;
    }
    /* (a big blob or chunk: through the window's pages, WIN at a time, as the disc's reads go through a buffer of their
     * own, patch 31: the image's ends share pages with other memory) */
    u8* q = out_room(o, len);
    for (u64 done = 0; q && done < len;) {
        u32 part = len - done > WIN ? WIN : (u32)(len - done);
        w->len = 0;
        if (!sd_pread(w->buf, off + done, part)) return 0;
        memcpy(q + done, w->buf, part);
        w->reads++; w->bytes += part;
        done += part;
    }
    return q != NULL;
}
static int pad(Out* o) { u64 k = align4(o->n) - o->n; u8* q = k ? out_room(o, k) : o->d; if (q && k) memset(q, 0, k); return q != NULL; }

static u64 stubs, stub_bytes;
/* a blob at `at` (its size word there): a model's is a stub, any other copied */
static int blob(Win* w, Out* o, u64* at, u64 end, int model)
{
    const u8* s = *at + 4 <= end ? need(w, *at, 4, model ? SMALL : AHEAD) : NULL;
    if (!s) return 0;
    u32 size = be32(s);
    *at += 4;
    if (size > end - *at) return 0;
    if (model && size >= MIN_STUBBED) {
        const u8* head = need(w, *at, 16, SMALL);
        u8* q = head ? out_room(o, 4 + PACKSD_STUB) : NULL;
        if (!q) return 0;
        put32(q, PACKSD_STUB);
        put32(q + 4, STUB_MAGIC); put32(q + 8, size); put32(q + 12, (u32)(*at >> 32)); put32(q + 16, (u32)*at);
        memcpy(q + 20, head, 16);
        stubs++; stub_bytes += size;
    } else {
        u8* q = out_room(o, 4);
        if (!q) return 0;
        put32(q, size);
        if (!copy(w, o, *at, size, AHEAD) || !pad(o)) return 0;
    }
    *at = align4(*at + size);
    return 1;
}
/* SPEC (two model blobs of six), FORM and LOOK (two of two): the entries as host/pokemonpacks.c read_species and
 * host/packlooks.c read them; what follows the last entry, as it is */
static int entries(Win* w, Out* o, u32 tag, u64 at, u64 end)
{
    const u8* c = at + 4 <= end ? need(w, at, 4, AHEAD) : NULL;
    if (!c || !copy(w, o, at, 4, AHEAD)) return 0;
    u32 count = be32(c);
    at += 4;
    for (u32 i = 0; i < count; i++) {
        if (tag == TAG_SPEC) {
            const u8* h = at + 8 + SPECIES_SIZE <= end ? need(w, at, 8, AHEAD) : NULL;
            if (!h) return 0;
            u64 next = align4(at + 8 + SPECIES_SIZE + be16(h + 4) * 2u);
            if (next > end || !copy(w, o, at, next - at, AHEAD)) return 0;
            at = next;
            for (int a = 0; a < ASSETS; a++) if (!blob(w, o, &at, end, a < 2)) return 0;
        } else {
            if (at + 4 > end || !copy(w, o, at, 4, SMALL)) return 0;
            at += 4;
            for (int a = 0; a < 2; a++) if (!blob(w, o, &at, end, 1)) return 0;
        }
    }
    return copy(w, o, at, end - at, AHEAD);
}

/* ---- the index beside the file (<file>.index): the image as made above, once, so a start reads it in one go ----
 * "PKSI", version, the file's size, mtime and FNV-64 of its first 64 KiB, the image's size and FNV-64, then the image.
 * Made at the first start with that file (and again when the file changed or the index doesn't check out). */
enum { IDX_MAGIC = 0x504B5349 /* PKSI */, IDX_VERSION = 1, IDX_HEAD = 48, IDX_PROBE = 64 << 10 };
static u64 fnv64(u64 h, const u8* p, size_t n) { for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }
static void put64(u8* p, u64 v) { put32(p, (u32)(v >> 32)); put32(p + 4, (u32)v); }
static u64 be64(const u8* p) { return (u64)be32(p) << 32 | be32(p + 4); }
/* the key of the file: its size, mtime and its first bytes' hash (o: IDX_HEAD bytes, the image's fields left 0) */
static int index_key(const char* path, u8* o)
{
    struct stat st;
    u8* b = page_alloc(IDX_PROBE);
    u32 probe = sd_n < IDX_PROBE ? (u32)sd_n : IDX_PROBE;
    int ok = b && stat(path, &st) == 0 && sd_pread(b, 0, probe);
    memset(o, 0, IDX_HEAD);
    if (ok) {
        put32(o, IDX_MAGIC); put32(o + 4, IDX_VERSION); put64(o + 8, sd_n); put64(o + 16, (u64)st.st_mtime);
        put64(o + 24, fnv64(1469598103934665603ull, b, probe));
    }
    free(b);
    return ok;
}
static u8* index_read(const char* ipath, const u8* key, u32* out_n)
{
    FILE* f = fopen(ipath, "rb");
    if (!f) return NULL;
    setvbuf(f, NULL, _IONBF, 0);
    u8 h[IDX_HEAD];
    u8* img = NULL;
    u8* buf = page_alloc(WIN);
    u32 n = 0;
    int ok = buf && fread(h, 1, IDX_HEAD, f) == IDX_HEAD && !memcmp(h, key, 32) && (n = be32(h + 32)) >= 16 && (img = malloc(n));
    u64 hash = 1469598103934665603ull;
    for (u32 at = 0; ok && at < n;) {   /* (through pages of its own, as every read here) */
        u32 part = n - at > WIN ? WIN : n - at;
        ok = fread(buf, 1, part, f) == part;
        if (ok) { memcpy(img + at, buf, part); hash = fnv64(hash, buf, part); at += part; }
    }
    ok = ok && hash == be64(h + 40) && fgetc(f) == EOF;
    fclose(f);
    free(buf);
    if (!ok) { free(img); return NULL; }
    *out_n = n;
    return img;
}
static void index_write(const char* ipath, u8* key, const u8* img, u32 n)
{
    char tmp[600];
    snprintf(tmp, sizeof tmp, "%s.new", ipath);
    put32(key + 32, n); put64(key + 40, fnv64(1469598103934665603ull, img, n));
    FILE* f = fopen(tmp, "wb");
    int ok = f && fwrite(key, 1, IDX_HEAD, f) == IDX_HEAD && fwrite(img, 1, n, f) == n;
    if (f && fclose(f) != 0) ok = 0;
    remove(ipath);   /* (Horizon's rename doesn't replace a file: patch 86) */
    ok = ok && rename(tmp, ipath) == 0;
    if (!ok) remove(tmp);
    if (ok) colo_log("pokemon packs: index made: %s (%.1f MiB)\n", ipath, n / 1048576.0);
    else colo_log("pokemon packs: index can't be written: %s\n", ipath);
}

void port_boost(int on);   /* (host/horizon.c: the shader screen's clocks) */
static u8* scan(FILE* f, long long n, u32* out_n);
u8* colo_packsd_read(const char* path, FILE* f, long long n, u32* out_n)
{
    const double t0 = now_ms();
    sd = f; sd_n = (u64)n;
    setvbuf(f, NULL, _IONBF, 0);   /* (each read straight into its buffer) */
    char ipath[600];
    snprintf(ipath, sizeof ipath, "%s.index", path);
    u8 key[IDX_HEAD];
    const int keyed = index_key(path, key);
    u8* img = keyed ? index_read(ipath, key, out_n) : NULL;
    if (img) {
        colo_log("pokemon packs: %.1f MiB read from the index %s in %.0f ms; the models stay on the SD card\n", *out_n / 1048576.0, ipath, now_ms() - t0);
        return img;
    }
    port_boost(1);   /* (the first start with this file walks ~73 MiB of it, no screen: at the shader screen's clocks) */
    img = scan(f, n, out_n);
    port_boost(0);
    if (img && keyed) index_write(ipath, key, img, *out_n);
    return img;
}
static u8* scan(FILE* f, long long n, u32* out_n)
{
    const double t0 = now_ms();
    Out o = { 0 };
    Win w = { 0 };
    (void)n;
    w.buf = page_alloc(WIN);
    const u8* h = w.buf ? need(&w, 0, 16, AHEAD) : NULL;
    int ok = h && copy(&w, &o, 0, 16, AHEAD);
    u32 chunks = ok ? be32(h + 8) : 0;
    u64 at = 16;
    for (u32 c = 0; ok && c < chunks; c++) {
        const u8* t = at + 8 <= sd_n ? need(&w, at, 8, AHEAD) : NULL;
        if (!t) { ok = 0; break; }
        u32 tag = be32(t), size = be32(t + 4);
        u64 d = at + 8;
        if (size > sd_n - d) { ok = 0; break; }
        u8* head = out_room(&o, 8);
        if (!head) { ok = 0; break; }
        u64 head_at = o.n - 8, from = o.n;
        put32(head, tag);
        if (tag == TAG_SPEC || tag == TAG_FORM || tag == TAG_LOOK) ok = entries(&w, &o, tag, d, d + size);
        else ok = copy(&w, &o, d, size, AHEAD);
        if (ok && o.n - from > 0xFFFFFFFFull) ok = 0;
        if (ok) { put32(o.d + head_at + 4, (u32)(o.n - from)); ok = pad(&o); }
        at = align4(d + size);
    }
    free(w.buf);
    if (!ok || o.n > 0xFFFFFFFFull) {
        colo_log("pokemon packs: the file isn't laid out as expected: read whole\n");
        free(o.d);
        sd = NULL; sd_n = 0; stubs = stub_bytes = 0;
        setvbuf(f, NULL, _IOFBF, BUFSIZ);
        fseeko(f, 0, SEEK_SET);
        return NULL;
    }
    u8* img = realloc(o.d, (size_t)o.n);
    if (!img) img = o.d;
    *out_n = (u32)o.n;
    colo_log("pokemon packs: %.1f MiB of the file's %.1f MiB read in %.0f ms (%llu reads); %llu models (%.1f MiB) stay on the SD card\n",
             o.n / 1048576.0, sd_n / 1048576.0, now_ms() - t0, (unsigned long long)w.reads, (unsigned long long)stubs, stub_bytes / 1048576.0);
    return img;
}

int colo_packsd_is_stub(const u8* b, u32 n) { return b && n == PACKSD_STUB && be32(b) == STUB_MAGIC; }
u32 colo_packsd_size(const u8* b, u32 n) { return colo_packsd_is_stub(b, n) ? be32(b + 4) : n; }
const u8* colo_packsd_head(const u8* b, u32 n) { return colo_packsd_is_stub(b, n) ? b + 16 : b; }
static u8* read_blob(const u8* b, u32 n, u32* out_n)
{
    u32 size = colo_packsd_size(b, n);
    u8* m = size ? page_alloc(size) : NULL;
    if (!m) return NULL;
    if (colo_packsd_is_stub(b, n)) {
        u64 off = (u64)be32(b + 8) << 32 | be32(b + 12);
        if (!sd_pread(m, off, size)) { free(m); return NULL; }
    } else memcpy(m, b, size);
    *out_n = size;
    return m;
}

u8* colo_packsd_fetch(const u8* b, u32 n, u32* out_n) { return read_blob(b, n, out_n); }

/* ---- the models made when they're opened ---- */
typedef struct {
    int entry;
    const u8* blob; u32 blob_n;
    PacksdMake make; u32 ctx;
    char label[28];
    u8* archive; u32 archive_n;   /* the archive the file reads as now, or NULL */
    u32 placed_n;                 /* the size of the place on the disc it was put in (0: never made) */
    double used;                  /* when it was last opened */
    /* the prefetch's (under pf_lock) */
    u8* raw; u32 raw_n; double raw_at;
    u8 queued, reading;
} Lazy;
static Lazy* lz;
static int nlz, lz_cap;
static int* by_entry;   /* entry -> index + 1 */
static int by_entry_n;
static u64 kept_bytes;
static int kept;
static double cap_bytes = -1, keep_ms;

static Lazy* find(int entry) { return entry >= 0 && entry < by_entry_n && by_entry[entry] ? &lz[by_entry[entry] - 1] : NULL; }

void colo_packsd_lazy(int entry, const u8* b, u32 n, PacksdMake make, u32 ctx, const char* label)
{
    if (entry < 0 || !make) return;
    if (nlz == lz_cap) {
        int cap = lz_cap ? lz_cap * 2 : 1024;
        Lazy* g = realloc(lz, (size_t)cap * sizeof *g);
        if (!g) return;
        lz = g; lz_cap = cap;
    }
    if (entry >= by_entry_n) {
        int cap = entry + 1024;
        int* g = realloc(by_entry, (size_t)cap * sizeof *g);
        if (!g) return;
        memset(g + by_entry_n, 0, (size_t)(cap - by_entry_n) * sizeof *g);
        by_entry = g; by_entry_n = cap;
    }
    Lazy* z = &lz[nlz];
    memset(z, 0, sizeof *z);
    z->entry = entry; z->blob = b; z->blob_n = n; z->make = make; z->ctx = ctx;
    snprintf(z->label, sizeof z->label, "%s", label ? label : "a model");
    by_entry[entry] = ++nlz;
}

static pthread_mutex_t pf_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pf_cv = PTHREAD_COND_INITIALIZER;
static int pf_queue[QUEUE], pf_head, pf_n, pf_started;
static u64 raw_bytes;

/* what the prefetch read of it, waiting if it reads it now; NULL if nothing */
static u8* take_raw(Lazy* z, u32* n)
{
    if (!pf_started) return NULL;
    pthread_mutex_lock(&pf_lock);
    while (z->reading) pthread_cond_wait(&pf_cv, &pf_lock);
    u8* r = z->raw;
    if (r) { *n = z->raw_n; raw_bytes -= z->raw_n; z->raw = NULL; }
    z->queued = 0;   /* (the thread passes over one taken off) */
    pthread_mutex_unlock(&pf_lock);
    return r;
}

static void settings(void)
{
    if (cap_bytes >= 0) return;
    const char* c = getenv("COLO_PACK_MODEL_CACHE_MB");
    const char* k = getenv("COLO_PACK_MODEL_KEEP_S");
    cap_bytes = (c && *c ? atof(c) : 64) * 1048576.0;
    keep_ms = (k && *k ? atof(k) : 60) * 1000.0;
    if (cap_bytes < 0) cap_bytes = 0;
}

/* archives past the cap let go, the longest unopened first; none opened in the last keep_ms, nor `now` */
static void let_go(const Lazy* now)
{
    if (cap_bytes <= 0) return;
    const double t = now_ms();
    while (kept_bytes > cap_bytes) {
        Lazy* old = NULL;
        for (int i = 0; i < nlz; i++) {
            Lazy* z = &lz[i];
            if (z->archive && z != now && t - z->used >= keep_ms && (!old || z->used < old->used)) old = z;
        }
        if (!old || !colo_disc_swap(old->entry, NULL, old->placed_n)) break;
        free(old->archive);
        old->archive = NULL;
        kept_bytes -= old->archive_n; kept--;
        colo_log("pokemon packs: %s let go (unopened %.0f s); %d models kept, %.1f MiB\n", old->label, (t - old->used) / 1000.0,
                 kept, kept_bytes / 1048576.0);
    }
}

int colo_packsd_open(int entry)
{
    Lazy* z = find(entry);
    if (!z) return 0;
    settings();
    z->used = now_ms();
    if (z->archive) return 1;
    const double t0 = z->used;
    u32 n = 0;
    u8* raw = take_raw(z, &n);
    const int ahead = raw != NULL;
    if (!raw) raw = read_blob(z->blob, z->blob_n, &n);
    const double t1 = now_ms();
    u32 an = 0;
    u8* a = raw ? z->make(z->ctx, raw, n, &an) : NULL;
    free(raw);
    const double t2 = now_ms();
    if (!a) { colo_log("pokemon packs: %s can't be made (%s)\n", z->label, raw ? "its model" : "not read from the SD card"); return 1; }
    int placed;
    if (z->placed_n == an) placed = colo_disc_swap(entry, a, an);   /* (made before: the same bytes, into its place) */
    else {
        u32 off, len; int dir;
        placed = colo_fst_entry(entry, &off, &len, &dir) && !dir && colo_disc_rebuild(entry, a, an, len, NULL, 0);
        if (placed) z->placed_n = an;
    }
    if (!placed) { free(a); colo_log("pokemon packs: %s can't be put on the disc\n", z->label); return 1; }
    z->archive = a; z->archive_n = an;
    kept_bytes += an; kept++;
    colo_log("pokemon packs: %s made: %s %.1f ms, made %.1f ms, %u KiB; %d models kept, %.1f MiB\n", z->label,
             ahead ? "read ahead, waited" : "read", t1 - t0, t2 - t1, an >> 10, kept, kept_bytes / 1048576.0);
    let_go(z);
    return 1;
}

/* ---- the prefetch: a thread that only reads (the archives, the disc's table and the game's memory are the game
 * thread's) ---- */
static void* pf_main(void* arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&pf_lock);
        while (!pf_n) pthread_cond_wait(&pf_cv, &pf_lock);
        Lazy* z = &lz[pf_queue[pf_head]];
        pf_head = (pf_head + 1) % QUEUE; pf_n--;
        if (!z->queued) { pthread_mutex_unlock(&pf_lock); continue; }
        z->queued = 0; z->reading = 1;
        const u8* b = z->blob; u32 bn = z->blob_n;
        pthread_mutex_unlock(&pf_lock);
        u32 n = 0;
        u8* raw = read_blob(b, bn, &n);
        pthread_mutex_lock(&pf_lock);
        z->reading = 0;
        if (raw) { z->raw = raw; z->raw_n = n; z->raw_at = now_ms(); raw_bytes += n; }
        pthread_cond_broadcast(&pf_cv);
        pthread_mutex_unlock(&pf_lock);
    }
    return NULL;
}

void colo_packsd_prefetch(int entry)
{
    Lazy* z = find(entry);
    if (!z || z->archive) return;
    const u32 size = colo_packsd_size(z->blob, z->blob_n);
    pthread_mutex_lock(&pf_lock);
    if (!pf_started) {
        static pthread_t thread;
        pf_started = pthread_create(&thread, NULL, pf_main, NULL) == 0;
        if (!pf_started) { pthread_mutex_unlock(&pf_lock); return; }
    }
    if (z->raw || z->queued || z->reading || pf_n == QUEUE) { pthread_mutex_unlock(&pf_lock); return; }
    while (raw_bytes + size > RAW_CAP) {   /* (read ahead and never opened: the oldest given up) */
        Lazy* old = NULL;
        for (int i = 0; i < nlz; i++) if (lz[i].raw && (!old || lz[i].raw_at < old->raw_at)) old = &lz[i];
        if (!old) break;
        free(old->raw); old->raw = NULL; raw_bytes -= old->raw_n;
    }
    if (raw_bytes + size <= RAW_CAP) {
        z->queued = 1;
        pf_queue[(pf_head + pf_n) % QUEUE] = (int)(z - lz);
        pf_n++;
        pthread_cond_broadcast(&pf_cv);
    }
    pthread_mutex_unlock(&pf_lock);
}

void colo_packsd_prefetch_party(gptr hero)
{
    extern gptr heroBiosGetPokemonPtr(gptr hero, u16 index);
    extern u16 pokemonBiosGetPokemonDataId(gptr pokemon);
    extern void colo_pokemon_packs_prefetch_species(u32 species);
    if (!hero || !nlz) return;
    for (u16 i = 0; i < 6; i++) {
        gptr p = heroBiosGetPokemonPtr(hero, i);
        u32 species = p ? pokemonBiosGetPokemonDataId(p) & 0xFFFF : 0;
        if (species) colo_pokemon_packs_prefetch_species(species);
    }
}

/* A battle's trainer is made (fightTrainerCreate): its party's models and the player's read ahead, a few seconds before
 * the first is sent out (port patch 199-host-switch-packs-models-prefetch) */
void colo_packsd_battle_trainer(gptr hero)
{
    extern gptr savedataGetStatus(u32 index, u32 type);
    if (!nlz) return;
    colo_packsd_prefetch_party(hero);
    colo_packsd_prefetch_party(savedataGetStatus(0, 2));
}
#if !COLO_XD && defined(__SWITCH__)
/* Colosseum's (XD's is host/coopbattle.c's, which calls colo_packsd_battle_trainer) */
extern void __real_fightTrainerCreate(gptr trainer, gptr hero, u16 id, u16 device, u32 sequence);
void __wrap_fightTrainerCreate(gptr trainer, gptr hero, u16 id, u16 device, u32 sequence)
{
    __real_fightTrainerCreate(trainer, hero, id, device, sequence);
    colo_packsd_battle_trainer(hero);
}
#endif
#endif
