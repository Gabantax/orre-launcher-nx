/* See dexpacks.h. Only chunk heads, rows and names are read; every model and sprite is skipped with a seek. */
#include "dexpacks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ROW = 0x11C, MAX_MONS = 4096 };

static uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t pad4(uint32_t n) { return (n + 3u) & ~3u; }

/* a reader of one chunk: nothing is read or skipped past its end (bad stays set) */
typedef struct { FILE* f; uint32_t at, end; int bad; const volatile int* quit; } R;
static void take(R* r, void* out, uint32_t n)
{
    if (r->bad || (r->quit && *r->quit) || n > r->end - r->at || fread(out, 1, n, r->f) != n) { r->bad = 1; memset(out, 0, n); return; }
    r->at += n;
}
static uint32_t take32(R* r) { uint8_t b[4]; take(r, b, 4); return be32(b); }
static void skip(R* r, uint32_t n)
{
    if (r->bad || n > r->end - r->at || fseek(r->f, (long)n, SEEK_CUR)) { r->bad = 1; return; }
    r->at += n;
}
/* a u32 size, then that many bytes (padded to 4): where they are */
static DexBlob blob(R* r)
{
    const uint32_t len = take32(r);
    const DexBlob b = { r->at, len };
    if (r->bad || len > r->end - r->at) { r->bad = 1; return (DexBlob){ 0, 0 }; }
    skip(r, pad4(len) <= r->end - r->at ? pad4(len) : len);
    return b;
}

/* UTF-16BE (n units, read from r, padded to 4) as UTF-8 into out; title: BULBASAUR to Bulbasaur, MR. MIME to Mr. Mime */
static void name16(R* r, uint32_t n, char* out, size_t size, int title)
{
    uint8_t b[132];
    size_t o = 0;
    uint32_t before = ' ';
    out[0] = 0;
    if (n > 64) { r->bad = 1; return; }
    take(r, b, pad4(n * 2));
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = be16(b + i * 2);
        if (!c) break;
        if (title) {
            if ((c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7)) c += 32;
            if ((before == ' ' || before == '.' || before == '-') && ((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7))) { before = c; c -= 32; }
            else before = c;
        }
        char u[3]; size_t k = 0;
        if (c < 0x80) u[k++] = (char)c;
        else if (c < 0x800) { u[k++] = (char)(0xc0 | c >> 6); u[k++] = (char)(0x80 | (c & 63)); }
        else { u[k++] = (char)(0xe0 | c >> 12); u[k++] = (char)(0x80 | ((c >> 6) & 63)); u[k++] = (char)(0x80 | (c & 63)); }
        if (o + k >= size) break;
        memcpy(out + o, u, k); o += k;
        out[o] = 0;
    }
}

static DexPackEvo evo_of(const uint8_t* e) { return (DexPackEvo){ e[0], be16(e + 2), be16(e + 4) }; }

static DexPackMon* add(DexPacks* p, int* cap)
{
    if (p->n >= MAX_MONS) return NULL;
    if (p->n == *cap) {
        const int more = *cap ? *cap * 2 : 256;
        DexPackMon* m = realloc(p->mon, (size_t)more * sizeof *m);
        if (!m) return NULL;
        p->mon = m; *cap = more;
    }
    DexPackMon* m = &p->mon[p->n++];
    memset(m, 0, sizeof *m);
    return m;
}

/* SPEC: u16 species, base, name length, flags, the row (the game's species row), the name, six blobs (model, shiny model,
 * body sprite, shiny, faces, one empty) */
static void read_spec(DexPacks* p, int* cap, R* r)
{
    const uint32_t count = take32(r);
    for (uint32_t i = 0; i < count && !r->bad; i++) {
        uint8_t h[8], row[ROW];
        take(r, h, 8);
        take(r, row, ROW);
        DexPackMon* m = add(p, cap);
        if (!m) { r->bad = 1; return; }
        m->id = be16(h);
        name16(r, be16(h + 4), m->name, sizeof m->name, 1);
        m->has_row = 1;
        m->height = be16(row + 0x0a); m->weight = be16(row + 0x0c); m->national = be16(row + 0x12);
        m->types[0] = row[0x30]; m->types[1] = row[0x31];
        m->abilities[0] = row[0x32]; m->abilities[1] = row[0x33];
        for (int k = 0; k < 6; k++) m->stats[k] = be16(row + 0x84 + k * 2);
        for (int k = 0; k < 5; k++) {
            const uint8_t* e = row + 0x9c + k * 6;
            if (e[0] && be16(e + 4)) m->evo[m->nevo++] = evo_of(e);
        }
        for (int a = 0; a < 6; a++) {
            const DexBlob b = blob(r);
            if (a == 0) m->model = b;
            else if (a == 1) m->shiny_model = b;
            else if (a == 2) m->sprite = b;
            else if (a == 3) m->shiny_sprite = b;
        }
    }
    if (r->bad && p->n) p->n--;   /* (the one cut short) */
}

/* FORM: u16 species, u16 form, its model and shiny model */
static void read_form(DexPacks* p, int* cap, R* r)
{
    const uint32_t count = take32(r);
    for (uint32_t i = 0; i < count && !r->bad; i++) {
        uint8_t h[4];
        take(r, h, 4);
        const DexBlob model = blob(r), shiny = blob(r);
        if (r->bad) return;
        DexPackMon* m = add(p, cap);
        if (!m) { r->bad = 1; return; }
        m->id = m->base = be16(h); m->form = be16(h + 2);
        m->model = model; m->shiny_model = shiny;
    }
}

/* FFAC: u16 species, u16 form, u16 name length, u16 0, the name, the face sprite */
static void read_face_names(DexPacks* p, R* r)
{
    const uint32_t count = take32(r);
    for (uint32_t i = 0; i < count && !r->bad; i++) {
        uint8_t h[8];
        char label[40];
        take(r, h, 8);
        name16(r, be16(h + 4), label, sizeof label, 1);
        blob(r);
        for (int k = 0; k < p->n && !r->bad; k++) {
            DexPackMon* m = &p->mon[k];
            if (m->id == be16(h) && m->form == be16(h + 2)) snprintf(m->label, sizeof m->label, "%s", label);
            else if (!be16(h + 2) && m->has_row && m->base && m->id == be16(h)) snprintf(m->label, sizeof m->label, "%s", label);
        }
    }
}

/* FROW: u16 row, u16 base, u8 form, three 0 */
static void read_form_rows(DexPacks* p, R* r)
{
    const uint32_t count = take32(r);
    for (uint32_t i = 0; i < count && !r->bad; i++) {
        uint8_t h[8];
        take(r, h, 8);
        for (int k = 0; k < p->n && !r->bad; k++)
            if (p->mon[k].has_row && p->mon[k].id == be16(h)) { p->mon[k].base = be16(h + 2); p->mon[k].form = h[4]; }
    }
}

/* ROWS: u32 count, u32 flags, then u16 species, u16 0, 5 evolutions, u16 0, 20 level-up moves */
static void read_rows(DexPacks* p, R* r)
{
    const uint32_t count = take32(r);
    take32(r);
    if (r->bad || count > 1024 || p->row) return;
    p->row = calloc(count ? count : 1, sizeof *p->row);
    for (uint32_t i = 0; p->row && i < count && !r->bad; i++) {
        uint8_t e[116];
        take(r, e, sizeof e);
        if (r->bad) return;
        DexPackRow* row = &p->row[p->nrow++];
        row->id = be16(e);
        for (int k = 0; k < 5; k++) if (e[4 + k * 6] && be16(e + 8 + k * 6)) row->evo[row->nevo++] = evo_of(e + 4 + k * 6);
    }
}

static void add_evos(DexPackEvo* out, uint8_t* n, const uint8_t* e, int count)
{
    for (int k = 0; k < count && *n < DEXPACK_EVOS; k++) if (e[k * 6] && be16(e + k * 6 + 4)) out[(*n)++] = evo_of(e + k * 6);
}
/* MORE: u32 count, then each: u16 species, u8 evolutions, u8 moves, those evolutions (6 bytes) and moves (4) past a row's */
static void read_more(DexPacks* p, R* r)
{
    const uint32_t count = take32(r);
    for (uint32_t i = 0; i < count && !r->bad; i++) {
        uint8_t h[4], e[255 * 6];
        take(r, h, 4);
        take(r, e, h[2] * 6u);
        skip(r, h[3] * 4u);
        if (r->bad) return;
        const int id = be16(h);
        for (int k = 0; k < p->n; k++) if (p->mon[k].has_row && p->mon[k].id == id) add_evos(p->mon[k].evo, &p->mon[k].nevo, e, h[2]);
        for (int k = 0; k < p->nrow; k++) if (p->row[k].id == id) add_evos(p->row[k].evo, &p->row[k].nevo, e, h[2]);
    }
}

/* CRYS: u32 count, then each: u16 species, u16 form (0: its own), u32 rate, u32 samples, the samples padded to 4 */
static void read_cries(DexPacks* p, R* r)
{
    const uint32_t count = take32(r);
    if (r->bad || count > MAX_MONS || p->cry) return;
    p->cry = calloc(count ? count : 1, sizeof *p->cry);
    for (uint32_t i = 0; p->cry && i < count && !r->bad; i++) {
        uint8_t h[12];
        take(r, h, 12);
        if (r->bad) return;
        const uint32_t rate = be32(h + 4), samples = be32(h + 8), at = r->at;
        if (samples > (r->end - r->at) / 2) { r->bad = 1; return; }
        skip(r, pad4(samples * 2) <= r->end - r->at ? pad4(samples * 2) : samples * 2);
        if (!r->bad && samples && rate && rate <= 48000) p->cry[p->ncry++] = (DexPackCry){ be16(h), be16(h + 2), rate, samples, at };
    }
}

int dexpacks_open(DexPacks* p, const char* path, const volatile int* quit, char* why, size_t ws)
{
    memset(p, 0, sizeof *p);
    snprintf(p->path, sizeof p->path, "%s", path);
    FILE* f = fopen(path, "rb");
    if (!f) { snprintf(why, ws, "it can't be opened"); return 0; }
    uint8_t h[16];
    long end = -1;
    if (fread(h, 1, 16, f) == 16 && !fseek(f, 0, SEEK_END)) end = ftell(f);
    if (end < 16 || (unsigned long)end > 0xffffffffu || memcmp(h, "CPKM", 4) || be32(h + 4) != 2) {
        snprintf(why, ws, "it isn't a later generations file");
        fclose(f);
        return 0;
    }
    /* each chunk's place first: the forms' rows and names want the Pokémon read, whatever order they lie in */
    static const char TAG[7][5] = {"SPEC", "FORM", "FROW", "FFAC", "ROWS", "MORE", "CRYS"};
    uint32_t at[7] = {0}, size[7] = {0};
    uint32_t pos = 16;
    int bad = 0;
    for (uint32_t c = 0, n = be32(h + 8); c < n && !bad; c++) {
        uint8_t t[8];
        if ((uint32_t)end - pos < 8 || fseek(f, (long)pos, SEEK_SET) || fread(t, 1, 8, f) != 8) { bad = 1; break; }
        const uint32_t len = be32(t + 4);
        pos += 8;
        if (len > (uint32_t)end - pos) { bad = 1; break; }
        for (int k = 0; k < 7; k++) if (!memcmp(t, TAG[k], 4)) { at[k] = pos; size[k] = len; }
        pos += pad4(len) <= (uint32_t)end - pos ? pad4(len) : len;
    }
    int cap = 0;
    for (int k = 0; k < 7 && !bad; k++) {
        if (!at[k]) continue;
        R r = { f, at[k], at[k] + size[k], 0, quit };
        if (fseek(f, (long)at[k], SEEK_SET)) { bad = 1; break; }
        if (k == 0) read_spec(p, &cap, &r);
        else if (k == 1) read_form(p, &cap, &r);
        else if (k == 2) read_form_rows(p, &r);
        else if (k == 3) read_face_names(p, &r);
        else if (k == 4) read_rows(p, &r);
        else if (k == 5) read_more(p, &r);
        else read_cries(p, &r);
        bad = r.bad;
    }
    fclose(f);
    if (bad) {
        snprintf(why, ws, quit && *quit ? "stopped" : "it is cut short or damaged");
        dexpacks_close(p);
        return 0;
    }
    return 1;
}

void dexpacks_close(DexPacks* p)
{
    free(p->mon); free(p->row); free(p->cry);
    memset(p, 0, sizeof *p);
}

/* a window of the file: a read fetches `ahead` bytes (or n, if more) from off into its buffer; most of what follows a
 * Pokémon's two big models (its sprites, faces, the next one's head: ~48 KB in the 3DS file) comes in one read */
enum { WIN = 64 << 10 };
typedef struct { FILE* f; uint8_t* buf; uint32_t at, have, end; int reads; } Win;
static const uint8_t* win_get(Win* w, uint32_t off, uint32_t n, uint32_t ahead)
{
    if (off >= w->at && n <= w->have && off - w->at <= w->have - n) return w->buf + (off - w->at);
    if (n > WIN || off > w->end || n > w->end - off) return NULL;
    uint32_t want = ahead > n ? ahead : n;
    if (want > WIN) want = WIN;
    if (want > w->end - off) want = w->end - off;
    w->reads++;
    if (fseek(w->f, (long)off, SEEK_SET) || fread(w->buf, 1, want, w->f) != want) { w->have = 0; return NULL; }
    w->at = off; w->have = want;
    return w->buf;
}

int dexpacks_species(const char* path, const volatile int* quit, DexPackSpec** out, int* n, int* reads, char* why, size_t ws)
{
    *out = NULL; *n = 0;
    if (reads) *reads = 0;
    FILE* f = fopen(path, "rb");
    if (!f) { snprintf(why, ws, "it can't be opened"); return 0; }
    setvbuf(f, NULL, _IONBF, 0);   /* (the window is the buffer: stdio's would read again after every seek) */
    Win w = { f, malloc(WIN), 0, 0, 0, 0 };
    long end = -1;
    if (!fseek(f, 0, SEEK_END)) end = ftell(f);
    const char* bad = NULL;
    if (!w.buf) bad = "out of memory";
    else if (end < 16 || (unsigned long)end > 0xffffffffu) bad = "it isn't a later generations file";
    w.end = bad ? 0 : (uint32_t)end;
    const uint8_t* h = bad ? NULL : win_get(&w, 0, 16, 4096);
    if (!bad && (!h || memcmp(h, "CPKM", 4) || be32(h + 4) != 2)) bad = "it isn't a later generations file";
    uint32_t at = 0, size = 0;
    int look = 0;   /* (own-3ds.bin, own-pbr.bin: no SPEC, the disc's own Pokémon's models in LOOK) */
    for (uint32_t c = 0, chunks = bad ? 0 : be32(h + 8), pos = 16; c < chunks && !at; c++) {   /* (SPEC: the first, in every file so far) */
        const uint8_t* t = win_get(&w, pos, 8, 4096);
        if (!t || be32(t + 4) > w.end - pos - 8) { bad = "it is cut short or damaged"; break; }
        const uint32_t len = be32(t + 4);
        look = !memcmp(t, "LOOK", 4);
        if (look || !memcmp(t, "SPEC", 4)) { at = pos + 8; size = len; }
        pos += 8 + (pad4(len) <= w.end - pos - 8 ? pad4(len) : len);
    }
    if (!bad && !at) bad = "it has no Pokémon (no SPEC)";
    const uint32_t stop = at + size;
    w.end = bad ? 0 : stop;   /* (nothing past the chunk) */
    const uint8_t* c = bad ? NULL : win_get(&w, at, 4, 4096);
    const uint32_t count = c ? be32(c) : 0;
    if (!bad && (!c || count > MAX_MONS)) bad = "it is cut short or damaged";
    DexPackSpec* s = bad ? NULL : malloc((count ? count : 1) * sizeof *s);
    if (!bad && !s) bad = "out of memory";
    uint32_t p = at + 4;
    for (uint32_t i = 0; !bad && i < count; i++) {   /* as read_spec: u16 species, base, name length, flags, the row, the name, six blobs */
        if (quit && *quit) { bad = "stopped"; break; }
        const uint8_t* e = win_get(&w, p, look ? 4 : 8 + ROW, look ? 64 : 1024);   /* (LOOK: u16 species, u16 0, the two models) */
        if (!e || (!look && be16(e + 4) > 64)) { bad = "it is cut short or damaged"; break; }
        s[i].id = be16(e); s[i].height = look ? 0 : be16(e + 8 + 0x0a);
        p += look ? 4 : 8 + ROW + pad4(be16(e + 4) * 2u);
        for (int a = 0; a < (look ? 2 : 6) && !bad; a++) {
            /* (after a model the next length lies ~1 MB on: read just it; after the shiny model what is left of this one
             * and the next one's head lie together) */
            const uint8_t* l = p <= stop ? win_get(&w, p, 4, look ? 64 : a == 1 ? 512 : 52 << 10) : NULL;
            const uint32_t len = l ? be32(l) : 0;
            if (!l || len > stop - p - 4) { bad = "it is cut short or damaged"; break; }
            if (a == 0) s[i].model = (DexBlob){ p + 4, len };
            p += 4 + (pad4(len) <= stop - p - 4 ? pad4(len) : len);
        }
    }
    if (reads) *reads = w.reads;
    free(w.buf);
    fclose(f);
    if (bad) { snprintf(why, ws, "%s", bad); free(s); return 0; }
    *out = s; *n = (int)count;
    return 1;
}

unsigned char* dexpacks_blob(const DexPacks* p, DexBlob b)
{
    if (!b.len || b.len > (16u << 20)) return NULL;   /* (the game's models are far under this) */
    FILE* f = fopen(p->path, "rb");
    if (!f) return NULL;
    unsigned char* d = malloc(b.len);
    if (d && (fseek(f, (long)b.off, SEEK_SET) || fread(d, 1, b.len, f) != b.len)) { free(d); d = NULL; }
    fclose(f);
    return d;
}
