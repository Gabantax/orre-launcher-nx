/* imported-hero.js, imported-moves.js and the parts of hero-field.js they use, in C (launcher/test/glbimport-test.sh compares
 * the files with the PC's). Wes's models come from the player's disc; the character's from glbimport.c. */
#include "herofiles.h"
#include "herofiles_int.h"
#include "dexdisc.h"
#define WES_FIELD_ENTRY 0x00f70400u
#include "disc.h"
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

uint32_t rd(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
void wr(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
float rdf(const uint8_t* p) { const uint32_t u = rd(p); float f; memcpy(&f, &u, 4); return f; }
void wrf(uint8_t* p, float f) { uint32_t u; memcpy(&u, &f, 4); wr(p, u); }
size_t align32(size_t n) { return (n + 31) & ~(size_t)31; }

/* ------------------------------------------------------------------ a .dat, as it can be added to */


void dat_free(Dat* t) { free(t->data); free(t->pointers); free(t->has); free(t->tables); memset(t, 0, sizeof *t); }
int dat_mark(Dat* t)
{
    free(t->has);
    if (!(t->has = calloc(t->n + 1, 1))) return 0;
    for (size_t i = 0; i < t->np; i++) if ((size_t)t->pointers[i] + 4 <= t->n) t->has[t->pointers[i]] = 1;
    return 1;
}
int dat_read(Dat* t, const uint8_t* file, size_t n)
{
    memset(t, 0, sizeof *t);
    if (n < 0x20) return 0;
    const size_t size = rd(file), data = rd(file + 4), rel = rd(file + 8);
    if (size > n || data > n || rel > n / 4 || 0x20 + data + rel * 4 > size) return 0;
    const size_t table = 0x20 + data + rel * 4;
    memcpy(t->header, file, 0x20);
    t->n = data; t->np = rel; t->nt = size - table;
    t->data = malloc(data + 1); t->pointers = malloc(rel * 4 + 4); t->tables = malloc(t->nt + 1);
    if (!t->data || !t->pointers || !t->tables) { dat_free(t); return 0; }
    memcpy(t->data, file + 0x20, data);
    memcpy(t->tables, file + table, t->nt);
    for (size_t i = 0; i < rel; i++) t->pointers[i] = rd(file + 0x20 + data + i * 4);
    if (!dat_mark(t)) { dat_free(t); return 0; }
    return 1;
}
uint32_t dat_u32(const Dat* t, size_t at) { return at + 4 <= t->n ? rd(t->data + at) : 0; }
uint32_t dat_pointer(const Dat* t, size_t at) { return at + 4 <= t->n && t->has[at] ? rd(t->data + at) : 0; }
int by_u32(const void* a, const void* b) { const uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b; return x < y ? -1 : x > y; }
/* the file: header, data, relocations, tables; `pointers` sorted here */
uint8_t* dat_write(const Dat* t, const uint8_t* data, size_t nd, uint32_t* pointers, size_t np, size_t* size)
{
    qsort(pointers, np, 4, by_u32);
    const size_t total = 0x20 + nd + np * 4 + t->nt;
    uint8_t* out = malloc(total);
    if (!out) return NULL;
    memcpy(out, t->header, 0x20);
    wr(out, (uint32_t)total); wr(out + 4, (uint32_t)nd); wr(out + 8, (uint32_t)np);
    memcpy(out + 0x20, data, nd);
    for (size_t i = 0; i < np; i++) wr(out + 0x20 + nd + i * 4, pointers[i]);
    memcpy(out + 0x20 + nd + np * 4, t->tables, t->nt);
    *size = total;
    return out;
}

/* bytes added after a .dat's data */
/* -> the offset in the whole data */
size_t add_alloc(Added* a, size_t bytes, size_t align)
{
    const size_t pad = (align - ((a->base + a->n) % align)) % align, need = a->n + pad + bytes;
    if (need > GLB_MAX_PKX * 2u) a->bad = 1;
    if (!a->bad && need > a->cap) {
        size_t cap = a->cap ? a->cap : 65536;
        while (cap < need) cap *= 2;
        uint8_t* grown = realloc(a->d, cap);
        if (grown) { memset(grown + a->cap, 0, cap - a->cap); a->d = grown; a->cap = cap; } else a->bad = 1;
    }
    if (a->bad) return 0;
    const size_t at = a->n + pad;
    a->n = need;
    return a->base + at;
}
void add_u32(Added* a, size_t at, uint32_t v) { if (!a->bad) wr(a->d + (at - a->base), v); }
void add_pointer(Added* a, size_t at, size_t target)
{
    if (!target || a->bad) return;
    add_u32(a, at, (uint32_t)target);
    if (a->np == a->cp) {
        a->cp = a->cp ? a->cp * 2 : 4096;
        uint32_t* grown = realloc(a->pointers, a->cp * 4);
        if (!grown) { a->bad = 1; return; }
        a->pointers = grown;
    }
    a->pointers[a->np++] = (uint32_t)(at - a->base);
}

/* the model set of the scene_data root, 0: none */
uint32_t scene_set(const Dat* t)
{
    const size_t roots = rd(t->header + 12), strings = (roots + rd(t->header + 16)) * 8;
    if (roots > t->nt / 8 || strings > t->nt) return 0;
    for (size_t i = 0; i < roots; i++) {
        const size_t name = strings + rd(t->tables + i * 8 + 4);
        if (name + sizeof "scene_data" > t->nt || memcmp(t->tables + name, "scene_data", sizeof "scene_data")) continue;
        const uint32_t set = dat_pointer(t, dat_pointer(t, rd(t->tables + i * 8)));
        if (set) return set;
    }
    return 0;
}
/* how many JObjs the set's tree has, -1: not a tree this reads */
int joint_count(const Dat* t, uint32_t first, int depth, int count)
{
    for (uint32_t at = first; at; at = dat_pointer(t, at + 0x0c)) {
        if (depth > 256 || ++count > 4096) return -1;
        count = joint_count(t, dat_pointer(t, at + 0x08), depth + 1, count);
        if (count < 0) return -1;
    }
    return count;
}

/* a .dat's data cut into objects: each from where a pointer (or a root) points to where the next one does */
int objects_of(const Dat* t, const uint32_t* extra, int nextra, Objects* o)
{
    const size_t roots = (size_t)rd(t->header + 12) + rd(t->header + 16);
    if (roots > t->nt / 8) return 0;
    o->starts = malloc((1 + t->np + roots + (size_t)nextra) * 4);
    if (!o->starts) return 0;
    size_t n = 0;
    o->starts[n++] = 0;
    for (size_t i = 0; i < t->np; i++) if ((size_t)t->pointers[i] + 4 <= t->n) o->starts[n++] = rd(t->data + t->pointers[i]);
    for (size_t i = 0; i < roots; i++) o->starts[n++] = rd(t->tables + i * 8);
    for (int i = 0; i < nextra; i++) o->starts[n++] = extra[i];
    qsort(o->starts, n, 4, by_u32);
    size_t kept = 0;
    for (size_t i = 0; i < n; i++) if (o->starts[i] < t->n && (!kept || o->starts[kept - 1] != o->starts[i])) o->starts[kept++] = o->starts[i];
    o->n = (int)kept;
    return o->n > 0;
}
int object_of(const Objects* o, uint32_t at)
{
    int lo = 0, hi = o->n - 1;
    while (lo < hi) { const int mid = (lo + hi + 1) >> 1; if (o->starts[mid] <= at) lo = mid; else hi = mid - 1; }
    return lo;
}
size_t object_end(const Dat* t, const Objects* o, int r) { return r + 1 < o->n ? o->starts[r + 1] : t->n; }
/* adds to `seen` the objects reached from the `count` offsets in `from` by their pointers */
int reach(const Dat* t, const Objects* o, const uint32_t* from, int count, uint8_t* seen)
{
    int* stack = malloc(sizeof(int) * ((size_t)t->n / 4 + (size_t)count + 2));
    if (!stack) return 0;
    size_t top = 0;
    for (int i = 0; i < count; i++) { const int r = object_of(o, from[i]); if (!seen[r]) { seen[r] = 1; stack[top++] = r; } }
    while (top) {
        const int r = stack[--top];
        for (size_t at = o->starts[r]; at < object_end(t, o, r); at += 4) {
            if (at + 4 > t->n || !t->has[at]) continue;
            const int next = object_of(o, rd(t->data + at));
            if (!seen[next]) { seen[next] = 1; stack[top++] = next; }
        }
    }
    free(stack);
    return 1;
}

/* hero-field.js compactDat: without the objects starting at `removable` that nothing kept points to */
uint8_t* compact_dat(const uint8_t* file, size_t nfile, const uint32_t* starts, int nstarts, const uint32_t* removable, int nremovable, size_t* size)
{
    Dat t;
    Objects o = {0};
    uint8_t* result = NULL, *reached = NULL, *data = NULL;
    uint32_t* list = NULL, *place = NULL, *rel = NULL;
    if (!dat_read(&t, file, nfile)) return NULL;
    if (!objects_of(&t, starts, nstarts, &o)) goto done;
    const size_t roots = (size_t)rd(t.header + 12) + rd(t.header + 16);
    reached = calloc((size_t)o.n, 1);
    list = malloc(4 * ((size_t)o.n + roots + 1));
    if (!reached || !list) goto done;
    for (size_t i = 0; i < roots; i++) list[i] = rd(t.tables + i * 8);
    if (!reach(&t, &o, list, (int)roots, reached)) goto done;
    int n = 0;
    for (int r = 0; r < o.n; r++)
        if (!reached[r] && !(nremovable && bsearch(&o.starts[r], removable, (size_t)nremovable, 4, by_u32))) list[n++] = o.starts[r];
    if (!reach(&t, &o, list, n, reached)) goto done;
    place = malloc(4 * (size_t)o.n);
    data = calloc(1, t.n + 32 * (size_t)o.n + 1);
    rel = malloc(4 * t.np + 4);
    if (!place || !data || !rel) goto done;
    size_t at = 0;
    for (int r = 0; r < o.n; r++) {
        if (!reached[r]) continue;
        at += ((o.starts[r] % 32) + 32 - (at % 32)) % 32;
        place[r] = (uint32_t)at;
        const size_t len = object_end(&t, &o, r) - o.starts[r];
        memcpy(data + at, t.data + o.starts[r], len);
        at += len;
    }
#define MOVED(v_, out_) do { const int r_ = object_of(&o, (v_)); if (!reached[r_]) goto done; (out_) = place[r_] + (v_) - o.starts[r_]; } while (0)
    size_t nrel = 0;
    for (size_t i = 0; i < t.np; i++) {
        const uint32_t p = t.pointers[i];
        if ((size_t)p + 4 > t.n || !reached[object_of(&o, p)]) continue;
        uint32_t here, to;
        MOVED(p, here); MOVED(rd(t.data + p), to);
        if ((size_t)here + 4 > at) goto done;
        wr(data + here, to);
        rel[nrel++] = here;
    }
    for (size_t i = 0; i < roots; i++) { uint32_t to; MOVED(rd(t.tables + i * 8), to); wr(t.tables + i * 8, to); }
#undef MOVED
    result = dat_write(&t, data, at, rel, nrel, size);
done:
    free(o.starts); free(reached); free(list); free(place); free(data); free(rel); dat_free(&t);
    return result;
}

/* ------------------------------------------------------------------ the clips */


typedef struct { Added* added; const Dat* t; const OutClip* clip; int njoints, next; const uint16_t* keyed; const double* tol; float* values; uint32_t after; } Walk;
static size_t clip_node(Walk* w)
{
    Added* a = w->added;
    const int j = w->next++;
    const size_t anim = add_alloc(a, 0x14, 4);
    if (j >= w->njoints) { a->bad = 1; return 0; }
    if (!w->keyed[j]) return anim;
    const size_t aobj = add_alloc(a, 0x10, 4);
    add_u32(a, aobj, w->clip->flags);
    { uint32_t u; memcpy(&u, &w->clip->end, 4); add_u32(a, aobj + 4, u); }
    size_t previous = 0;
    for (int channel = 0; channel < 9; channel++) {
        static const uint8_t TYPE[9] = {8, 9, 10, 1, 2, 3, 5, 6, 7};
        if (!(w->keyed[j] >> channel & 1)) continue;
        for (int f = 0; f < w->clip->samples; f++) w->values[f] = w->clip->values[((size_t)f * w->njoints + j) * 9 + channel];
        size_t len = 0;
        uint8_t* keys = glb_encode_track(w->values, w->clip->samples, w->tol[channel / 3], &len);
        if (!keys) { a->bad = 1; return 0; }
        const size_t fobj = add_alloc(a, 0x14, 4), data = add_alloc(a, len, 1);
        if (!a->bad) memcpy(a->d + (data - a->base), keys, len);
        free(keys);
        add_u32(a, fobj + 4, (uint32_t)len);
        if (!a->bad) a->d[fobj - a->base + 0x0c] = TYPE[channel];
        add_pointer(a, fobj + 0x10, data);
        add_pointer(a, previous ? previous : aobj + 8, fobj);
        previous = fobj;
    }
    add_pointer(a, anim + 8, aobj);
    return anim;
}
static size_t clip_walk(Walk* w, uint32_t first, int depth)
{
    size_t head = 0, previous = 0;
    if (depth > 256) { w->added->bad = 1; return 0; }
    for (uint32_t joint = first; joint && !w->added->bad; joint = dat_pointer(w->t, joint + 0x0c)) {
        const size_t anim = clip_node(w), child = clip_walk(w, dat_pointer(w->t, joint + 0x08), depth + 1);
        if (child) add_pointer(w->added, anim, child);
        if (previous) add_pointer(w->added, previous + 4, anim); else head = anim;
        previous = anim;
        if (joint == w->after) {
            const size_t extra = clip_node(w);
            add_pointer(w->added, previous + 4, extra);
            previous = extra;
        }
    }
    return head;
}
size_t add_clip(Added* added, const Dat* t, uint32_t set, const OutClip* clip, int njoints, const uint16_t* keyed, const double* tolerances, uint32_t after)
{
    float* values = malloc(sizeof(float) * (size_t)(clip->samples > 0 ? clip->samples : 1));
    if (!values) { added->bad = 1; return 0; }
    Walk w = { added, t, clip, njoints, 0, keyed, tolerances, values, after };
    const size_t root = clip_walk(&w, dat_pointer(t, set), 0);
    if (w.next != njoints) added->bad = 1;
    free(values);
    return root;
}

/* a set's JObjs in the order they are numbered (a joint, its children, then its next): their offsets; -1: too many */
int joint_offsets(const Dat* t, uint32_t first, uint32_t* out, int count, int depth)
{
    for (uint32_t at = first; at; at = dat_pointer(t, at + 0x0c)) {
        if (depth > 256 || count >= 4096) return -1;
        out[count++] = at;
        count = joint_offsets(t, dat_pointer(t, at + 0x08), out, count, depth + 1);
        if (count < 0) return -1;
    }
    return count;
}
/* rig[j] 1: joint j's leg flags off (the game would bend it itself) and its constraints; 2: its constraints (a pin) */
int rig_apply(Dat* t, const uint32_t* joints, int njoints, const uint8_t* rig)
{
    for (int j = 0; j < njoints; j++) {
        if (!rig[j]) continue;
        if (rig[j] == 1 && (size_t)joints[j] + 8 <= t->n) wr(t->data + joints[j] + 4, rd(t->data + joints[j] + 4) & ~0x600000u);
        const uint32_t at = joints[j] + 0x3c;
        if (!dat_pointer(t, at)) continue;
        wr(t->data + at, 0);
        size_t np = 0;
        for (size_t i = 0; i < t->np; i++) if (t->pointers[i] != at) t->pointers[np++] = t->pointers[i];
        t->np = np;
        t->has[at] = 0;
    }
    return 1;
}

/* hero-field.js fieldDat, compacted: hero_dat (a bare .dat) with its animation list made `clips` */
uint8_t* field_dat(const uint8_t* hero_dat, size_t n, const OutClip* clips, int nclips, int njoints, const uint16_t* keyed, const double* tolerances, const uint8_t* rig, size_t* size)
{
    Dat t;
    Objects o = {0};
    Added added = {0};
    uint8_t* result = NULL, *goes = NULL, *data = NULL, *file = NULL;
    uint32_t* roots = NULL, *rel = NULL, *removable = NULL, *joints = NULL, *taken = NULL;
    if (!dat_read(&t, hero_dat, n)) return NULL;
    const uint32_t set = scene_set(&t);
    if (!set || (size_t)set + 12 > t.n || joint_count(&t, dat_pointer(&t, set), 0, 0) != njoints) goto done;
    if (!objects_of(&t, NULL, 0, &o)) goto done;
    joints = malloc(4 * (size_t)njoints + 4); taken = malloc(4 * (size_t)njoints + 16);
    if (!joints || !taken || joint_offsets(&t, dat_pointer(&t, set), joints, 0, 0) != njoints) goto done;
    int ntaken = 0;
    if (dat_pointer(&t, set + 4)) taken[ntaken++] = dat_pointer(&t, set + 4);
    if (dat_pointer(&t, set + 8)) taken[ntaken++] = dat_pointer(&t, set + 8);
    for (int j = 0; rig && j < njoints; j++)
        if (rig[j] && dat_pointer(&t, joints[j] + 0x3c)) taken[ntaken++] = dat_pointer(&t, joints[j] + 0x3c);
    goes = calloc((size_t)o.n, 1);
    removable = malloc(4 * (size_t)o.n);
    if (!goes || !removable || !reach(&t, &o, taken, ntaken, goes)) goto done;
    int nremovable = 0;
    for (int r = 0; r < o.n; r++) if (goes[r]) removable[nremovable++] = o.starts[r];
    /* the material animations go */
    wr(t.data + set + 8, 0);
    size_t np = 0;
    for (size_t i = 0; i < t.np; i++) if (t.pointers[i] != set + 8) t.pointers[np++] = t.pointers[i];
    t.np = np;
    if (rig && !rig_apply(&t, joints, njoints, rig)) goto done;
    if (!dat_mark(&t)) goto done;

    added.base = align32(t.n);
    const size_t lead = added.base - t.n;
    const size_t empty = add_alloc(&added, 0x14, 4);
    roots = malloc(4 * (size_t)nclips + 4);
    if (!roots) goto done;
    for (int i = 0; i < nclips && !added.bad; i++) roots[i] = (uint32_t)(clips[i].values ? add_clip(&added, &t, set, &clips[i], njoints, keyed, tolerances, 0) : empty);
    const size_t list = add_alloc(&added, ((size_t)nclips + 1) * 4, 4);
    for (int i = 0; i < nclips; i++) add_pointer(&added, list + i * 4, roots[i]);
    if (added.bad) goto done;
    wr(t.data + set + 4, (uint32_t)list);
    const size_t nd = t.n + lead + added.n;
    data = calloc(1, nd);
    rel = malloc(4 * (t.np + added.np + 1));
    if (!data || !rel) goto done;
    memcpy(data, t.data, t.n);
    memcpy(data + t.n + lead, added.d, added.n);
    np = 0;
    for (size_t i = 0; i < t.np; i++) rel[np++] = t.pointers[i];
    if (!t.has[set + 4]) rel[np++] = set + 4;
    for (size_t i = 0; i < added.np; i++) rel[np++] = (uint32_t)(t.n + lead + added.pointers[i]);
    size_t nfile = 0;
    if ((file = dat_write(&t, data, nd, rel, np, &nfile))) result = compact_dat(file, nfile, o.starts, o.n, removable, nremovable, size);
done:
    free(joints); free(taken); free(o.starts); free(goes); free(removable); free(roots); free(data); free(rel); free(file); free(added.d); free(added.pointers); dat_free(&t);
    return result;
}

/* hero-field.js clipSlots: each of a model's clip slots, empty (no joint animated) or its AObjs' end and flags */
static void slot_walk(const Dat* t, uint32_t first, Slot* slot, uint8_t* longer, int depth, int* budget)
{
    if (depth > 256) return;
    for (uint32_t at = first; at && --*budget > 0; at = dat_pointer(t, at + 4)) {
        const uint32_t aobj = dat_pointer(t, at + 8);
        if (aobj && (size_t)aobj + 8 <= t->n) {
            const float end = rdf(t->data + aobj + 4);
            if (!slot->used) { slot->used = 1; slot->end = end; slot->flags = dat_u32(t, aobj); }
            else if (end > slot->end) slot->end = end;
            /* (the copy whose clips run one frame longer, longerClips: the frame a looping clip comes back to) */
            if (longer) wrf(longer + 0x20 + aobj + 4, slot->end + 1);
        }
        slot_walk(t, dat_pointer(t, at), slot, longer, depth + 1, budget);
    }
}
/* the slots (malloc'd), and with `longer` (a copy of the file) every AObj's end one more there; NULL: unreadable */
Slot* clip_slots(const uint8_t* file, size_t n, int* nslots, uint8_t* longer)
{
    Dat t;
    if (!dat_read(&t, file, n)) return NULL;
    const uint32_t set = scene_set(&t), list = set ? dat_pointer(&t, set + 4) : 0;
    int count = 0;
    while (list && count < 512 && dat_pointer(&t, list + count * 4)) count++;
    Slot* slots = set ? calloc((size_t)count + 1, sizeof *slots) : NULL;
    if (slots) {
        int budget = 200000;
        for (int i = 0; i < count; i++) {
            const uint32_t root = dat_pointer(&t, list + i * 4);
            slot_walk(&t, root, &slots[i], NULL, 0, &budget);
            if (longer && slots[i].used) slot_walk(&t, root, &slots[i], longer, 0, &budget);   /* (the slot's end known) */
        }
        *nslots = count;
    }
    dat_free(&t);
    return slots;
}

/* ------------------------------------------------------------------ poses */

void joint_local(const double* s, const double* r, const double* t, M4 m)
{
    const double sx = sin(r[0]), cx = cos(r[0]), sy = sin(r[1]), cy = cos(r[1]), sz = sin(r[2]), cz = cos(r[2]), a = s[0], b = s[1], c = s[2];
    const M4 o = {cz * cy * a, sz * cy * a, -sy * a, 0,
        (cz * sx * sy - cx * sz) * b, (sz * sx * sy + cx * cz) * b, cy * sx * b, 0,
        (cz * cx * sy + sx * sz) * c, (sz * cx * sy - sx * cz) * c, cy * cx * c, 0,
        t[0], t[1], t[2], 1};
    memcpy(m, o, sizeof o);
}
void worlds(const HrModel* m, const float* values, M4* out)
{
    for (int j = 0; j < m->nj; j++) {
        const float* v = values + j * 9;
        const double s[3] = {v[0], v[1], v[2]}, r[3] = {v[3], v[4], v[5]}, t[3] = {v[6], v[7], v[8]};
        M4 local;
        joint_local(s, r, t, local);
        const int p = m->joints[j].parent;
        if (p < 0) { memcpy(out[j], local, sizeof local); continue; }
        for (int c = 0; c < 4; c++) for (int q = 0; q < 4; q++)
            out[j][c * 4 + q] = out[p][q] * local[c * 4] + out[p][4 + q] * local[c * 4 + 1] + out[p][8 + q] * local[c * 4 + 2] + out[p][12 + q] * local[c * 4 + 3];
    }
}
void turn_of(const double* r, double* out)
{
    static const double one[3] = {1, 1, 1}, zero[3] = {0, 0, 0};
    M4 m;
    joint_local(one, r, zero, m);
    for (int c = 0; c < 3; c++) {
        double l = js_hypot3(m[c * 4], m[c * 4 + 1], m[c * 4 + 2]);
        if (l == 0) l = 1;
        for (int q = 0; q < 3; q++) out[c * 3 + q] = m[c * 4 + q] / l;
    }
}
/* Math.round: halves up, and -0 for what rounds to zero from below */
double js_round(double v) { const double f = floor(v), r = v - f >= 0.5 ? f + 1 : f; return r == 0 && signbit(v) ? -0.0 : r; }
/* hero-field.js steadyTurns: each turn as the angles nearest the frame before's */
void steady_turns(float* values, int samples, const float* rest, int count)
{
    const double turn = 2 * PI;
    for (int j = 0; j < count; j++) {
        const double rest_angles[3] = {rest[j * 9 + 3], rest[j * 9 + 4], rest[j * 9 + 5]};
        double rest_turn[9], previous[3];
        turn_of(rest_angles, rest_turn);
        memcpy(previous, rest_angles, sizeof previous);
        for (int f = 0; f < samples; f++) {
            float* at = values + ((size_t)f * count + j) * 9 + 3;
            const double x = at[0], y = at[1], z = at[2];
            double chosen[3], mine[9], t = 0;
            const double angles[3] = {x, y, z};
            turn_of(angles, mine);
            for (int k = 0; k < 9; k++) t += mine[k] * rest_turn[k];
            if (acos(fmax(-1, fmin(1, (t - 1) / 2))) < 1e-5) memcpy(chosen, rest_angles, sizeof chosen);
            else {
                double a[3] = {x, y, z}, b[3] = {x + PI, PI - y, z + PI}, da = 0, db = 0;
                for (int k = 0; k < 3; k++) {
                    a[k] -= turn * js_round((a[k] - previous[k]) / turn);
                    b[k] -= turn * js_round((b[k] - previous[k]) / turn);
                    da += fabs(a[k] - previous[k]); db += fabs(b[k] - previous[k]);
                }
                memcpy(chosen, da <= db ? a : b, sizeof chosen);
            }
            for (int k = 0; k < 3; k++) at[k] = (float)chosen[k];
            memcpy(previous, chosen, sizeof previous);
        }
    }
}
float* rest_values(const HrModel* m)
{
    float* rest = malloc(sizeof(float) * 9 * (size_t)(m->nj ? m->nj : 1));
    if (rest) for (int j = 0; j < m->nj; j++) memcpy(rest + j * 9, m->joints[j].v, sizeof(float) * 9);
    return rest;
}
/* values with the joints of `held` (a byte a joint) at rest */
void held_at_rest(float* values, int frames, const float* rest, const uint8_t* held, int count)
{
    for (int f = 0; f < frames; f++) for (int j = 0; j < count; j++)
        if (held && held[j]) memcpy(values + ((size_t)f * count + j) * 9, rest + j * 9, sizeof(float) * 9);
}

/* ------------------------------------------------------------------ the character's own animations (imported-moves.js) */

static int word(char c) { return isalnum((unsigned char)c) || c == '_'; }
static int has(const char* name, const char* what, int whole)
{
    const size_t n = strlen(what);
    for (const char* p = name; *p; p++) {
        if (strncasecmp(p, what, n)) continue;
        if (!whole || ((p == name || !word(p[-1])) && !word(p[n]))) return 1;
    }
    return 0;
}
void herofiles_default_roles(const GlbClip* clips, int nclips, int roles[HERO_ROLES])
{
    static const char* const IDLE[] = {"idle", "stand", "standing", "breathe", "breathing"};
    roles[HERO_IDLE] = roles[HERO_WALK] = roles[HERO_RUN] = -1;
    for (int i = 0; i < nclips; i++) {
        if (clips[i].frames <= 1) continue;
        const char* n = clips[i].name;
        int idle = 0;
        for (size_t k = 0; k < sizeof IDLE / sizeof *IDLE; k++) idle |= has(n, IDLE[k], 1);
        if (idle && roles[HERO_IDLE] < 0) roles[HERO_IDLE] = i;
        if (has(n, "walk", 0) && roles[HERO_WALK] < 0) roles[HERO_WALK] = i;
        if ((has(n, "run", 0) || has(n, "jog", 0) || has(n, "sprint", 0)) && roles[HERO_RUN] < 0) roles[HERO_RUN] = i;
    }
}


/* imported-moves.js withoutTravel: the hips' move across the ground taken off evenly */
static int without_travel(const HrModel* m, float* values, int frames)
{
    const int hips = hr_hips(m), count = m->nj;
    if (hips < 0) return 0;
    if (frames < 2) return 1;
    M4* world = malloc(sizeof(M4) * (size_t)(count ? count : 1));
    if (!world) return 0;
    worlds(m, values, world);
    const double sx = world[hips][12], sz = world[hips][14];
    worlds(m, values + (size_t)(frames - 1) * count * 9, world);
    const double travel[3] = {world[hips][12] - sx, 0, world[hips][14] - sz};
    if (hypot(travel[0], travel[2]) >= 1e-6) {
        const int parent = m->joints[hips].parent;
        for (int f = 0; f < frames; f++) {
            const double share = (double)f / (frames - 1);
            double offset[3] = {-travel[0] * share, -travel[1] * share, -travel[2] * share};
            float* v = values + (size_t)f * count * 9;
            if (parent >= 0) {
                worlds(m, v, world);
                const double* p = world[parent];
                double o[3];
                for (int c = 0; c < 3; c++) {
                    const double x = p[c * 4], y = p[c * 4 + 1], z = p[c * 4 + 2];
                    double l2 = x * x + y * y + z * z;
                    if (l2 == 0) l2 = 1;
                    o[c] = (x * offset[0] + y * offset[1] + z * offset[2]) / l2;
                }
                memcpy(offset, o, sizeof o);
            }
            for (int k = 0; k < 3; k++) v[hips * 9 + 6 + k] = (float)(v[hips * 9 + 6 + k] + offset[k]);
        }
    }
    free(world);
    return 1;
}
/* imported-moves.js atPace over `target` frames' time */
static float* at_pace(const float* values, int frames, int count, int target, int* length)
{
    const double pace = (double)(frames - 1) / (target - 1), turn = 2 * PI;
    const double l = js_round((frames - 1) / pace) + 1;
    const int len = l < 2 ? 2 : (int)l;
    float* out = malloc(sizeof(float) * (size_t)len * (size_t)count * 9);
    if (!out) return NULL;
    for (int f = 0; f < len; f++) {
        const double t = (double)f * (frames - 1) / (len - 1);
        const int a = (int)floor(t) < frames - 1 ? (int)floor(t) : frames - 1, b = a + 1 < frames - 1 ? a + 1 : frames - 1;
        const double u = t - a;
        for (int i = 0; i < count * 9; i++) {
            const double x = values[(size_t)a * count * 9 + i], y = values[(size_t)b * count * 9 + i];
            const int angle = i % 9 >= 3 && i % 9 < 6;
            const double step = angle ? y - x - turn * js_round((y - x) / turn) : y - x;
            out[(size_t)f * count * 9 + i] = (float)(x + step * u);
        }
    }
    *length = len;
    return out;
}

/* imported-moves.js fieldClips: the picked animations, ready, by Colosseum's clip numbers (1 standing, 2 walking, 3 running) */
int own_clips(DexHr* hero, const int roles[HERO_ROLES], const int AT[HERO_ROLES], const Slot* people, int npeople, Own own[HERO_ROLES], int* nown, char* why, size_t ws)
{
    const HrModel* m = dexhsd_hr_model(hero);
    *nown = 0;
    for (int r = 0; roles && r < HERO_ROLES; r++) {
        const int index = roles[r];
        if (index < 0 || index >= dexhsd_hr_clips(hero)) continue;
        int frames = 0;
        float* values = dexhsd_hr_clip(hero, index, &frames);
        if (!values) { snprintf(why, ws, "an animation of the model can't be read"); return 0; }
        if (!without_travel(m, values, frames)) { free(values); snprintf(why, ws, "out of memory"); return 0; }
        /* walking and running take as long as the game's hero's: the game moves the character by their lengths */
        const int target = r != HERO_IDLE && AT[r] < npeople && people[AT[r]].used && people[AT[r]].end < 100000 ? (int)ceilf(people[AT[r]].end) + 1 : 0;
        if (target > 1 && frames >= 2 && target != frames) {
            int length = 0;
            float* paced = at_pace(values, frames, m->nj, target, &length);
            free(values);
            if (!paced) { snprintf(why, ws, "out of memory"); return 0; }
            values = paced; frames = length;
        }
        own[*nown].slot = AT[r]; own[*nown].frames = frames; own[(*nown)++].values = values;
    }
    return 1;
}

/* ------------------------------------------------------------------ Wes's clips on the character (imported-hero.js) */

void moved_free(Moved* m)
{
    for (int i = 0; m->clips && i < m->nclips; i++) free(m->clips[i].values);
    free(m->clips); free(m->keyed); free(m->joint_map);
    memset(m, 0, sizeof *m);
}

void pair_close(Pair* p)
{
    hr_match_free(p->pair); free(p->source.joints); free(p->target.joints); dexhsd_hr_close(p->wes); dexhsd_hr_close(p->hero);
    memset(p, 0, sizeof *p);
}
/* both models read, set as the game draws them, and matched */
int pair_open(Pair* p, const uint8_t* wes, size_t nw, const uint8_t* hero, size_t nh, char* why, size_t ws)
{
    memset(p, 0, sizeof *p);
    if (!(p->wes = dexhsd_hr_open(wes, nw, why, ws)) || !(p->hero = dexhsd_hr_open(hero, nh, why, ws))) return 0;
    if (!hr_as_drawn(dexhsd_hr_model(p->wes), &p->source) || !hr_as_drawn(dexhsd_hr_model(p->hero), &p->target)) { snprintf(why, ws, "out of memory"); return 0; }
    return (p->pair = hr_match(&p->source, &p->target, why, ws)) != NULL;
}

uint8_t* as_pkx(const uint8_t* dat, size_t n)
{
    uint8_t* pkx = calloc(1, PKX_HEADER + n);
    if (!pkx) return NULL;
    wr(pkx, (uint32_t)n);
    memcpy(pkx + PKX_HEADER, dat, n);
    return pkx;
}

/* imported-hero.js movedClips: every clip of Wes's model (`wes`, a bare .dat) on the character's, at its own index */
int moved_clips(const uint8_t* wes, size_t nw, const uint8_t* model, size_t nm, const Own* own, int nown, const uint8_t* folded, Moved* out, char* why, size_t ws)
{
    Pair p = {0};
    uint8_t* wes_pkx = as_pkx(wes, nw), *longer_dat = malloc(nw), *longer_pkx = NULL;
    Slot* slots = NULL;
    float* rest = NULL;
    DexHr* longer = NULL;
    int ok = 0, nslots = 0;
    memset(out, 0, sizeof *out);
    snprintf(why, ws, "out of memory");
    if (!wes_pkx || !longer_dat) goto done;
    memcpy(longer_dat, wes, nw);
    if (!(slots = clip_slots(wes, nw, &nslots, longer_dat))) { snprintf(why, ws, "Wes's model on the disc can't be read"); goto done; }
    if (!(longer_pkx = as_pkx(longer_dat, nw))) goto done;
    if (!pair_open(&p, wes_pkx, PKX_HEADER + nw, model, nm, why, ws)) goto done;
    if (!(longer = dexhsd_hr_open(longer_pkx, PKX_HEADER + nw, why, ws))) goto done;
    const HrModel* raw = dexhsd_hr_model(p.wes), *hero = dexhsd_hr_model(p.hero);
    const int nj = hero->nj;
    snprintf(why, ws, "out of memory");
    if (!(rest = rest_values(hero))) goto done;
    out->nclips = nslots; out->njoints = nj;
    out->clips = calloc((size_t)nslots + 1, sizeof *out->clips);
    out->keyed = calloc((size_t)nj + 1, sizeof *out->keyed);
    if (!out->clips || !out->keyed) goto done;
    double total = 0;
    for (int i = 0; i < nslots; i++) {
        OutClip* clip = &out->clips[i];
        if (!slots[i].used) continue;
        clip->flags = slots[i].flags;
        const Own* mine = NULL;
        for (int k = 0; k < nown; k++) if (own[k].slot == i) mine = &own[k];
        if (mine) {
            clip->samples = mine->frames;
            if (!(clip->values = malloc(sizeof(float) * (size_t)mine->frames * (size_t)nj * 9))) goto done;
            memcpy(clip->values, mine->values, sizeof(float) * (size_t)mine->frames * (size_t)nj * 9);
            held_at_rest(clip->values, mine->frames, rest, folded, nj);
            steady_turns(clip->values, mine->frames, rest, nj);
            clip->end = mine->frames == (int)ceilf(slots[i].end) + 1 ? slots[i].end : (float)(mine->frames - 1);
        } else {
            int frames = 0;
            float* his = dexhsd_hr_clip(longer, i, &frames);
            if (!his) { snprintf(why, ws, "Wes's motions on the disc can't be read"); goto done; }
            if (!hr_limbs_set(raw, his, frames, 1)) { free(his); goto done; }
            total += (double)frames * nj;
            if (total > 4e6) { free(his); snprintf(why, ws, "the model's skeleton is too big for Wes's motions"); goto done; }
            clip->values = hr_match_retarget(p.pair, his, frames);
            free(his);
            if (!clip->values) goto done;
            clip->samples = frames; clip->end = slots[i].end;
            steady_turns(clip->values, frames, rest, nj);
        }
    }
    /* movedChannels, never the root joint or the mesh owner */
    for (int i = 0; i < nslots; i++) {
        const OutClip* clip = &out->clips[i];
        for (int f = 0; clip->values && f < clip->samples; f++) for (int j = 2; j < nj; j++) for (int channel = 3; channel < 9; channel++) {
            const double value = clip->values[((size_t)f * nj + j) * 9 + channel], at = rest[j * 9 + channel];
            if (fabs(value - at) > 1e-6) out->keyed[j] |= channel < 6 ? 0x38 : 0x1c0;
        }
    }
    const double height = hr_match_target_height(p.pair);
    out->tolerances[0] = 1e-4; out->tolerances[1] = PI / 3600; out->tolerances[2] = fmax(height, 1) * 1e-4;
    out->nsource = raw->nj;
    if (!(out->joint_map = malloc(sizeof(int) * (size_t)(raw->nj ? raw->nj : 1)))) goto done;
    for (int s = 0; s < raw->nj; s++) {
        const double* from = hr_match_source_at(p.pair, s);
        int best = -1;
        double best_d = INFINITY;
        for (int t = 2; t < nj; t++) {
            const double* to = hr_match_target_at(p.pair, t);
            const double d = js_hypot3(from[0] - to[0], from[1] - to[1], from[2] - to[2]);
            if (d < best_d) { best_d = d; best = t; }
        }
        out->joint_map[s] = best;
    }
    ok = 1;
done:
    free(wes_pkx); free(longer_dat); free(longer_pkx); free(slots); free(rest); dexhsd_hr_close(longer); pair_close(&p);
    if (!ok) moved_free(out);
    return ok;
}

/* imported-hero.js modelFor: the character made again with the joints Wes's (`source`, a bare .dat) moves none of weighted
 * to the ones above them; *folded (by joint of the model, malloc'd) says which */
int model_for(const uint8_t* source, size_t ns, const uint8_t* glb, size_t nglb, const uint8_t* pkx, size_t npkx,
                     const Own* own, int nown, GlbModel* out, uint8_t** folded, char* why, size_t ws)
{
    Pair p = {0};
    uint8_t* source_pkx = as_pkx(source, ns), *turning = NULL, *leads = NULL, *still = NULL, *moved = NULL;
    float* rest = NULL;
    int ok = 0;
    snprintf(why, ws, "out of memory");
    memset(out, 0, sizeof *out);
    *folded = NULL;
    if (!source_pkx || !pair_open(&p, source_pkx, PKX_HEADER + ns, pkx, npkx, why, ws)) goto done;
    const HrModel* hero = dexhsd_hr_model(p.hero);
    const int nj = hero->nj;
    snprintf(why, ws, "out of memory");
    turning = calloc((size_t)nj + 1, 1); leads = calloc((size_t)nj + 1, 1); still = calloc((size_t)nj + 1, 1); moved = calloc((size_t)nj + 1, 1);
    *folded = calloc((size_t)nj + 1, 1);
    rest = rest_values(hero);
    if (!turning || !leads || !still || !moved || !*folded || !rest) goto done;
    if (nown) {
        /* the joints the character's own animations turn that lie between joints Wes's moves do turn */
        for (int i = 0; i < nown; i++) for (int f = 0; f < own[i].frames; f++) for (int j = 0; j < nj; j++)
            for (int k = 3; k < 9 && !moved[j]; k++) if (fabs((double)own[i].values[((size_t)f * nj + j) * 9 + k] - rest[j * 9 + k]) > 1e-4) moved[j] = 1;
        for (int j = nj - 1; j >= 0; j--)
            if (hr_match_map(p.pair, j) >= 0 || leads[j]) { const int parent = hero->joints[j].parent; if (parent >= 0) leads[parent] = 1; }
        for (int j = 0; j < nj; j++) turning[j] = moved[j] && hr_match_map(p.pair, j) < 0 && leads[j];
    }
    for (int j = 2; j < nj; j++) if (hr_match_map(p.pair, j) < 0 && !turning[j]) { still[j - 2] = 1; (*folded)[j] = 1; }
    const GlbOptions game = { still, nj - 2, 5, 2 };   /* GAME_WEIGHTS */
    if (!glb_convert(glb, nglb, &game, out, why, ws)) goto done;
    if (out->joints != nj - 2) { snprintf(why, ws, "The character's model changed as it was made again."); goto done; }
    ok = 1;
done:
    free(source_pkx); free(turning); free(leads); free(still); free(moved); free(rest); pair_close(&p);
    if (!ok) { glb_model_free(out); free(*folded); *folded = NULL; }
    return ok;
}

/* the model's .dat within its pkx, 0: not one */
size_t dat_of(const uint8_t* pkx, size_t n) { return n >= PKX_HEADER + 0x20 && rd(pkx) >= 0x20 && rd(pkx) <= n - PKX_HEADER ? rd(pkx) : 0; }

int build_field(const uint8_t* wes, size_t nw, const uint8_t* glb, size_t nglb, const uint8_t* pkx, size_t npkx,
                       const int roles[HERO_ROLES], HeroBuf* field, char* why, size_t ws)
{
    GlbModel model = {0};
    Moved m = {0};
    Own own[HERO_ROLES];
    uint8_t* folded = NULL;
    int nown = 0, npeople = 0, ok = 0;
    DexHr* hero = dexhsd_hr_open(pkx, npkx, why, ws);
    Slot* people = clip_slots(wes, nw, &npeople, NULL);
    if (!hero || !people) goto done;
    static const int AT[HERO_ROLES] = {1, 2, 3};
    if (!own_clips(hero, roles, AT, people, npeople, own, &nown, why, ws)) goto done;
    if (!model_for(wes, nw, glb, nglb, pkx, npkx, own, nown, &model, &folded, why, ws)) goto done;
    const size_t n = dat_of(model.pkx, model.size);
    if (!n || !moved_clips(wes, nw, model.pkx, model.size, own, nown, folded, &m, why, ws)) goto done;
    field->data = field_dat(model.pkx + PKX_HEADER, n, m.clips, m.nclips, m.njoints, m.keyed, m.tolerances, NULL, &field->size);
    if (!field->data) { snprintf(why, ws, "the character's field model can't be made"); goto done; }
    ok = 1;
done:
    for (int i = 0; i < nown; i++) free(own[i].values);
    free(people); free(folded); dexhsd_hr_close(hero); glb_model_free(&model); moved_free(&m);
    return ok;
}

int build_battle(const uint8_t* wes, size_t nw, const uint8_t* glb, size_t nglb, const uint8_t* pkx, size_t npkx, HeroBuf* battle, char* why, size_t ws)
{
    GlbModel model = {0};
    Moved m = {0};
    uint8_t* folded = NULL, *dat = NULL;
    int ok = 0;
    snprintf(why, ws, "Wes's battle model isn't as expected.");
    if (nw < PKX_HEADER || rd(wes + 0x10) != 5 || !dat_of(wes, nw)) return 0;
    const size_t wn = dat_of(wes, nw), gpt = rd(wes + 4), count = rd(wes + 8);
    if (gpt > nw || count > 32) return 0;
    const size_t from = PKX_HEADER + align32(wn) + align32(gpt);
    if (from > nw || count * SLOT > nw - from) return 0;
    if (!model_for(wes + PKX_HEADER, wn, glb, nglb, pkx, npkx, NULL, 0, &model, &folded, why, ws)) goto done;
    const size_t n = dat_of(model.pkx, model.size);
    if (!n || !moved_clips(wes + PKX_HEADER, wn, model.pkx, model.size, NULL, 0, NULL, &m, why, ws)) goto done;
    size_t dn = 0;
    dat = field_dat(model.pkx + PKX_HEADER, n, m.clips, m.nclips, m.njoints, m.keyed, m.tolerances, NULL, &dn);
    snprintf(why, ws, "the character's battle model can't be made");
    if (!dat) goto done;
    battle->size = PKX_HEADER + align32(dn) + (nw - from);
    if (!(battle->data = calloc(1, battle->size))) goto done;
    uint8_t* head = battle->data;
    memcpy(head, wes, PKX_HEADER);
    wr(head, (uint32_t)dn);
    wr(head + 4, 0);   /* (Wes's model has no particles of its own) */
    wr(head + 0x18, 0xffffffffu); wr(head + 0x1c, 0xffffffffu); wr(head + 0x20, 0xffffffffu);   /* no eye clips */
    memcpy(head + PKX_HEADER, dat, dn);
    uint8_t* slots = head + PKX_HEADER + align32(dn);
    memcpy(slots, wes + from, nw - from);
    for (size_t i = 0; i < count; i++) for (int k = 0; k < 16; k++) {
        uint8_t* at = slots + i * SLOT + SLOT_JOINTS + k * 4;
        const int32_t joint = (int32_t)rd(at);
        if (joint >= 0) wr(at, (uint32_t)(joint < m.nsource && m.joint_map[joint] >= 0 ? m.joint_map[joint] : 2));
    }
    ok = 1;
done:
    free(dat); free(folded); glb_model_free(&model); moved_free(&m);
    return ok;
}

/* an archive's entry by id (0: its first), malloc'd */
uint8_t* disc_entry(Disc* d, const char* archive, uint32_t id, uint32_t* n)
{
    Fsys a = {0};
    uint8_t* data = NULL;
    if (fsys_open(d, &a, archive)) {
        const FEntry* e = id ? fsys_id(&a, id) : a.n ? &a.e[0] : NULL;
        if (e) data = fsys_data(d, &a, e, n);
    }
    fsys_close(&a);
    return data;
}

int herofiles_stands(const unsigned char* pkx, size_t n, char* why, size_t ws)
{
    DexHr* h = dexhsd_hr_open(pkx, n, why, ws);
    if (!h) return 0;
    const int ok = hr_stands(dexhsd_hr_model(h), why, ws);
    dexhsd_hr_close(h);
    return ok;
}

void herofiles_free(HeroOut* out)
{
    for (int i = 0; i < out->n; i++) free(out->file[i].data.data);
    memset(out, 0, sizeof *out);
}
int herofiles_add(HeroOut* out, const char* path, HeroBuf data)
{
    if (out->n >= HERO_FILES || !data.data) { free(data.data); return 0; }
    snprintf(out->file[out->n].path, sizeof out->file[0].path, "%s", path);
    out->file[out->n++].data = data;
    return 1;
}

int herofiles_build(const char* iso, int xd, const unsigned char* glb, size_t nglb, const unsigned char* pkx, size_t npkx,
                    const int roles[HERO_ROLES], HeroOut* out, char* why, size_t ws)
{
    Disc d = {0};
    uint8_t* wes_field = NULL, *wes_battle = NULL, *colosseum = NULL;
    size_t nc = 0;
    uint32_t nf = 0, nb = 0;
    HeroBuf field = {0}, battle = {0}, fit = {0};
    int ok = 0;
    memset(out, 0, sizeof *out);
    if (!disc_open(&d, iso, why, ws)) goto done;
    if (memcmp(d.id, xd ? "GXXE01" : "GC6E01", 6)) { snprintf(why, ws, "That isn't the game's disc."); goto done; }
    if (xd) ok = hf_build_xd(&d, glb, nglb, pkx, npkx, roles, &field, &battle, &fit, why, ws);
    else {
        wes_field = disc_entry(&d, "field_common.fsys", WES_FIELD_ENTRY, &nf);
        wes_battle = disc_entry(&d, "pkx_ken_a1.fsys", 0, &nb);
        if (!wes_field || !wes_battle) snprintf(why, ws, "The hero's models aren't on this disc.");
        else ok = build_field(wes_field, nf, glb, nglb, pkx, npkx, roles, &field, why, ws)
            && build_battle(wes_battle, nb, glb, nglb, pkx, npkx, &battle, why, ws);
    }
    if (!ok) { free(field.data); free(battle.data); free(fit.data); goto done; }
    /* the rides, from the battle model (the mesh the game can hold); one that can't be made shows the disc's */
    if (xd) colosseum = dexdisc_colosseum_pkx(battle.data, battle.size, &nc);
    if (!xd || colosseum) hf_build_rides(&d, xd, xd ? colosseum : battle.data, xd ? nc : battle.size, out);
    ok = herofiles_add(out, "field.dat", field) & herofiles_add(out, "battle.pkx", battle);
    if (fit.data) ok &= herofiles_add(out, "fit.txt", fit);
    if (!ok) snprintf(why, ws, "out of memory");
done:
    disc_close(&d);
    free(wes_field); free(wes_battle); free(colosseum);
    if (!ok) herofiles_free(out);
    return ok;
}
