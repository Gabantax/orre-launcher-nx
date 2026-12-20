/* The PC launcher's src/model-import.js in C: the same numbers in doubles, the same orders, the same bytes. The .glb is
 * untrusted: every index, count and offset is checked before use, all memory is in one arena, and a bad file ends in
 * fail() (a longjmp out, the arena freed). Where the PC would make NaNs or throw, this refuses. */
#include "glbimport.h"
#include "words.h"
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "ext/sms_gx/src/third_party/stb_image.h"
#pragma GCC diagnostic pop

#define PI 3.141592653589793
#define PKX_HEADER 0x40
#define FRAME_RATE 30
#define MAX_FRAMES 3600
#define MAX_TEXTURE 1024
#define MAX_ALPHA_TEXTURE 512
#define ENVELOPES_PER_MESH 10
#define TRIANGLES_PER_MESH 20000
#define MAX_NODES 8192
#define MAX_ELEMENTS 2000000            /* an accessor's count */
#define MAX_VERTICES 600000
#define MAX_JOINT_FRAMES 1500000        /* joints x frames over all animations */
#define MAX_JSON (8u << 20)

/* ------------------------------------------------------------------ arena and failing */

typedef struct Block { struct Block* next; size_t pad; } Block;
typedef struct {
    Block* blocks;
    jmp_buf out;
    char* why; size_t ws;
    char warnings[1024];
    size_t used;
} Ctx;

static void fail(Ctx* c, const char* fmt, ...) __attribute__((noreturn, format(printf, 2, 3)));
static void fail(Ctx* c, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (c->why) vsnprintf(c->why, c->ws, words(fmt), ap);
    va_end(ap);
    longjmp(c->out, 1);
}
#define DAMAGED(c) fail(c, "That model is damaged (%s:%d).", "glb", __LINE__)
static void* get(Ctx* c, size_t n, size_t size)
{
    if (size && n > (384u << 20) / size) fail(c, "That model is too big to import.");
    const size_t bytes = n * size;
    c->used += bytes;
    if (c->used > (768u << 20)) fail(c, "That model is too big to import.");
    Block* b = calloc(1, sizeof *b + (bytes ? bytes : 1));
    if (!b) fail(c, "Not enough memory to import that model.");
    b->next = c->blocks; c->blocks = b;
    return b + 1;
}
static void warn(Ctx* c, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
static void warn(Ctx* c, const char* fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line - 1, words(fmt), ap);
    va_end(ap);
    for (char* p = line; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
    strcat(line, "\n");
    if (!strstr(c->warnings, line) && strlen(c->warnings) + strlen(line) < sizeof c->warnings) strcat(c->warnings, line);
}

/* ------------------------------------------------------------------ JSON */

enum { J_NULL, J_FALSE, J_TRUE, J_NUMBER, J_STRING, J_ARRAY, J_OBJECT };
typedef struct JVal { int type, n; double num; const char* str; const char* key; struct JVal* first; struct JVal* next; struct JVal** items; } JVal;
typedef struct { Ctx* c; const char* p; const char* end; int values; } JP;

static void j_space(JP* j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++; }
static int j_hex(JP* j)
{
    int v = 0;
    for (int i = 0; i < 4; i++) {
        if (j->p >= j->end) DAMAGED(j->c);
        const int ch = *j->p++;
        v = v * 16 + (ch >= '0' && ch <= '9' ? ch - '0' : (ch | 32) >= 'a' && (ch | 32) <= 'f' ? (ch | 32) - 'a' + 10 : 0);
    }
    return v;
}
static const char* j_string(JP* j)
{
    if (j->p >= j->end || *j->p != '"') DAMAGED(j->c);
    j->p++;
    const char* scan = j->p;
    while (scan < j->end && *scan != '"') scan += *scan == '\\' && scan + 1 < j->end ? 2 : 1;
    if (scan >= j->end) DAMAGED(j->c);
    char* out = get(j->c, (size_t)(scan - j->p) * 2 + 1, 1);
    size_t n = 0;
    while (j->p < scan) {
        unsigned ch = (unsigned char)*j->p++;
        if (ch != '\\') { out[n++] = (char)ch; continue; }
        ch = (unsigned char)*j->p++;
        if (ch == 'n') ch = '\n'; else if (ch == 't') ch = '\t'; else if (ch == 'r') ch = '\r'; else if (ch == 'b') ch = 8; else if (ch == 'f') ch = 12;
        else if (ch == 'u') {
            unsigned u = (unsigned)j_hex(j);
            if (u >= 0xd800 && u < 0xdc00 && j->p + 6 <= scan && j->p[0] == '\\' && j->p[1] == 'u') {
                j->p += 2;
                u = 0x10000 + ((u - 0xd800) << 10) + (((unsigned)j_hex(j) - 0xdc00) & 0x3ff);
            }
            if (u < 0x80) out[n++] = (char)u;
            else if (u < 0x800) { out[n++] = (char)(0xc0 | u >> 6); out[n++] = (char)(0x80 | (u & 63)); }
            else if (u < 0x10000) { out[n++] = (char)(0xe0 | u >> 12); out[n++] = (char)(0x80 | (u >> 6 & 63)); out[n++] = (char)(0x80 | (u & 63)); }
            else { out[n++] = (char)(0xf0 | (u >> 18 & 7)); out[n++] = (char)(0x80 | (u >> 12 & 63)); out[n++] = (char)(0x80 | (u >> 6 & 63)); out[n++] = (char)(0x80 | (u & 63)); }
            continue;
        }
        out[n++] = (char)ch;
    }
    j->p = scan + 1;
    return out;
}
static JVal* j_value(JP* j, int depth)
{
    if (depth > 64 || ++j->values > 600000) fail(j->c, "That model's description is too deep or too big.");
    j_space(j);
    if (j->p >= j->end) DAMAGED(j->c);
    JVal* v = get(j->c, 1, sizeof *v);
    const char ch = *j->p;
    if (ch == '{' || ch == '[') {
        const char close = ch == '{' ? '}' : ']';
        v->type = ch == '{' ? J_OBJECT : J_ARRAY;
        j->p++;
        JVal** at = &v->first;
        j_space(j);
        while (j->p < j->end && *j->p != close) {
            const char* key = NULL;
            if (v->type == J_OBJECT) {
                j_space(j);
                key = j_string(j);
                j_space(j);
                if (j->p >= j->end || *j->p++ != ':') DAMAGED(j->c);
            }
            JVal* item = j_value(j, depth + 1);
            item->key = key;
            *at = item; at = &item->next; v->n++;
            j_space(j);
            if (j->p < j->end && *j->p == ',') { j->p++; j_space(j); } else break;
        }
        if (j->p >= j->end || *j->p != close) DAMAGED(j->c);
        j->p++;
        if (v->type == J_ARRAY && v->n) {
            v->items = get(j->c, (size_t)v->n, sizeof *v->items);
            int i = 0;
            for (JVal* it = v->first; it; it = it->next) v->items[i++] = it;
        }
    } else if (ch == '"') {
        v->type = J_STRING; v->str = j_string(j);
    } else if (j->end - j->p >= 4 && !memcmp(j->p, "true", 4)) {
        v->type = J_TRUE; j->p += 4;
    } else if (j->end - j->p >= 5 && !memcmp(j->p, "false", 5)) {
        v->type = J_FALSE; j->p += 5;
    } else if (j->end - j->p >= 4 && !memcmp(j->p, "null", 4)) {
        v->type = J_NULL; j->p += 4;
    } else {
        char num[64];
        size_t n = 0;
        while (j->p < j->end && n < sizeof num - 1 && *j->p && strchr("+-.eE0123456789", *j->p)) num[n++] = *j->p++;
        num[n] = 0;
        char* stop;
        v->type = J_NUMBER; v->num = strtod(num, &stop);
        if (!n || *stop || !isfinite(v->num)) DAMAGED(j->c);
    }
    return v;
}
/* a member (the last of its name, as JSON.parse keeps it) */
static const JVal* jo(const JVal* o, const char* key)
{
    const JVal* found = NULL;
    if (o && o->type == J_OBJECT) for (const JVal* v = o->first; v; v = v->next) if (!strcmp(v->key, key)) found = v;
    return found && found->type != J_NULL ? found : NULL;
}
static const JVal* ja(const JVal* a, int i) { return a && a->type == J_ARRAY && i >= 0 && i < a->n ? a->items[i] : NULL; }
static int jlen(const JVal* a) { return a && a->type == J_ARRAY ? a->n : 0; }
/* an index into `of` entries: -1 when absent; anything else refuses the model */
static int jindex(Ctx* c, const JVal* v, int of)
{
    if (!v) return -1;
    if (v->type != J_NUMBER || v->num < 0 || v->num >= of || v->num != floor(v->num)) DAMAGED(c);
    return (int)v->num;
}
static double jsize(Ctx* c, const JVal* v, double none)
{
    if (!v) return none;
    if (v->type != J_NUMBER || v->num < 0 || v->num > 4294967295.0 || v->num != floor(v->num)) DAMAGED(c);
    return v->num;
}
static const char* jstr(const JVal* v) { return v && v->type == J_STRING ? v->str : NULL; }
/* n numbers of an array into out: 1 when it is there */
static int jnums(Ctx* c, const JVal* a, double* out, int n)
{
    if (!a) return 0;
    if (a->type != J_ARRAY || a->n < n) DAMAGED(c);
    for (int i = 0; i < n; i++) { if (a->items[i]->type != J_NUMBER || fabs(a->items[i]->num) > 1e12) DAMAGED(c); out[i] = a->items[i]->num; }
    return 1;
}

/* ------------------------------------------------------------------ the .glb */

typedef struct { const JVal* json; const unsigned char* bin; size_t nbin; } Gltf;
static uint32_t le32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static Gltf read_glb(Ctx* c, const unsigned char* f, size_t n)
{
    if (n > GLB_MAX_FILE) fail(c, "That .glb is over %u MB, more than the Switch can take. Make it smaller first.", GLB_MAX_FILE >> 20);
    if (n < 20 || le32(f) != 0x46546c67) fail(c, "That isn't a .glb file (a binary glTF model).");
    if (le32(f + 4) != 2) fail(c, "That .glb isn't glTF 2.0.");
    Gltf g = {0};
    for (size_t at = 12; at + 8 <= n;) {
        const size_t length = le32(f + at), have = n - at - 8;
        const uint32_t type = le32(f + at + 4);
        const size_t body = length < have ? length : have;
        if (type == 0x4e4f534a) {
            if (body > MAX_JSON) fail(c, "That model's description is too big.");
            JP j = { c, (const char*)f + at + 8, (const char*)f + at + 8 + body, 0 };
            g.json = j_value(&j, 0);
            j_space(&j);
            while (j.p < j.end && !*j.p) j.p++;
            if (j.p != j.end) DAMAGED(c);
        } else if (type == 0x004e4942) { g.bin = f + at + 8; g.nbin = body; }
        if (length > have) break;
        at += 8 + length;
    }
    if (!g.json || g.json->type != J_OBJECT) fail(c, "That .glb has no model in it.");
    const JVal* required = jo(g.json, "extensionsRequired");
    for (int i = 0; i < jlen(required); i++) {
        const char* name = jstr(ja(required, i));
        if (!name || (strcmp(name, "KHR_materials_unlit") && strcmp(name, "KHR_texture_transform")))
            fail(c, "That model needs %.80s, which this can't read. Export it again without compression.", name ? name : "an extension");
    }
    const JVal* buffers = jo(g.json, "buffers");
    for (int i = 0; i < jlen(buffers); i++)
        if (i > 0 || jo(ja(buffers, i), "uri")) fail(c, "That model keeps its data in other files. Export it as a single .glb.");
    return g;
}

typedef struct { double* v; int count, size; } Acc;

static Acc accessor(Ctx* c, const Gltf* g, const JVal* index)
{
    const JVal* list = jo(g->json, "accessors");
    const int i = jindex(c, index, jlen(list));
    if (i < 0) fail(c, "That model is damaged (an accessor is missing).");
    const JVal* a = ja(list, i);
    if (jo(a, "sparse")) fail(c, "That model uses sparse accessors, which this can't read.");
    const int ctype = (int)jsize(c, jo(a, "componentType"), 0);
    const int bytes = ctype == 5120 || ctype == 5121 ? 1 : ctype == 5122 || ctype == 5123 ? 2 : ctype == 5125 || ctype == 5126 ? 4 : 0;
    if (!bytes) fail(c, "That model is damaged (an accessor's type).");
    const char* type = jstr(jo(a, "type"));
    const int size = !type ? 0 : !strcmp(type, "SCALAR") ? 1 : !strcmp(type, "VEC2") ? 2 : !strcmp(type, "VEC3") ? 3 : !strcmp(type, "VEC4") ? 4 : !strcmp(type, "MAT4") ? 16 : 0;
    if (!size) DAMAGED(c);
    const double count = jsize(c, jo(a, "count"), 0);
    if (count > MAX_ELEMENTS) fail(c, "That model is too big to import.");
    Acc out = { get(c, (size_t)count * size, sizeof(double)), (int)count, size };
    const JVal* views = jo(g->json, "bufferViews");
    const int vi = jindex(c, jo(a, "bufferView"), jlen(views));
    if (vi < 0) return out;
    const JVal* view = ja(views, vi);
    const double given = jsize(c, jo(view, "byteStride"), 0), stride = given ? given : bytes * size;
    const double base = jsize(c, jo(view, "byteOffset"), 0) + jsize(c, jo(a, "byteOffset"), 0);
    if (stride > 65536 || (count && base + stride * (count - 1) + bytes * size > (double)g->nbin)) fail(c, "That model is damaged (its data ends early).");
    const int normalized = jo(a, "normalized") && jo(a, "normalized")->type == J_TRUE;
    const double max = ctype == 5120 ? 127 : ctype == 5121 ? 255 : ctype == 5122 ? 32767 : ctype == 5123 ? 65535 : 0;
    for (int e = 0; e < out.count; e++) for (int k = 0; k < size; k++) {
        const unsigned char* p = g->bin + (size_t)base + (size_t)e * (size_t)stride + (size_t)k * bytes;
        double v;
        if (ctype == 5120) v = (int8_t)p[0];
        else if (ctype == 5121) v = p[0];
        else if (ctype == 5122) v = (int16_t)(p[0] | p[1] << 8);
        else if (ctype == 5123) v = p[0] | p[1] << 8;
        else if (ctype == 5125) v = le32(p);
        else { const uint32_t u = le32(p); float x; memcpy(&x, &u, 4); v = x; }
        if (!isfinite(v) || fabs(v) > 1e12) DAMAGED(c);
        out.v[(size_t)e * size + k] = normalized && max ? fmax(v / max, -1) : v;
    }
    return out;
}

/* ------------------------------------------------------------------ 4x4 matrices, column-major */

typedef struct { double m[16]; } M;
static M identity(void) { M r = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}; return r; }
static M multiply(M a, M b)
{
    M o;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++)
        o.m[c * 4 + r] = a.m[r] * b.m[c * 4] + a.m[4 + r] * b.m[c * 4 + 1] + a.m[8 + r] * b.m[c * 4 + 2] + a.m[12 + r] * b.m[c * 4 + 3];
    return o;
}
static M invert(M in)
{
    const double* m = in.m;
    const double a = m[0], b = m[1], cc = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const double A = e * i - f * h, B = f * g - d * i, C = d * h - e * g, det = a * A + b * B + cc * C;
    if (det == 0 || det != det) return identity();
    const double s = 1 / det;
    M r = {{A * s, (cc * h - b * i) * s, (b * f - cc * e) * s, 0, B * s, (a * i - cc * g) * s, (cc * d - a * f) * s, 0,
            C * s, (b * g - a * h) * s, (a * e - b * d) * s, 0, 0, 0, 0, 1}};
    const double t[3] = {m[12], m[13], m[14]};
    for (int k = 0; k < 3; k++) r.m[12 + k] = -(r.m[k] * t[0] + r.m[4 + k] * t[1] + r.m[8 + k] * t[2]);
    return r;
}
static void point(const M* m, const double* p, double* o)
{
    const double x = p[0], y = p[1], z = p[2];
    for (int k = 0; k < 3; k++) o[k] = m->m[k] * x + m->m[4 + k] * y + m->m[8 + k] * z + m->m[12 + k];
}
static void direction(const M* m, const double* p, double* o)
{
    const double x = p[0], y = p[1], z = p[2];
    for (int k = 0; k < 3; k++) o[k] = m->m[k] * x + m->m[4 + k] * y + m->m[8 + k] * z;
}
static M normal_matrix(M m)
{
    const M v = invert(m);
    M r = {{v.m[0], v.m[4], v.m[8], 0, v.m[1], v.m[5], v.m[9], 0, v.m[2], v.m[6], v.m[10], 0, 0, 0, 0, 1}};
    return r;
}
/* V8's Math.hypot, not libm's: scaled by the largest, summed with compensation */
static double js_hypot(const double* v, int n)
{
    double max = 0, sum = 0, comp = 0;
    for (int i = 0; i < n; i++) if (fabs(v[i]) > max) max = fabs(v[i]);
    if (max == 0) return 0;
    for (int i = 0; i < n; i++) {
        const double x = fabs(v[i]) / max, summand = x * x - comp, preliminary = sum + summand;
        comp = (preliminary - sum) - summand;
        sum = preliminary;
    }
    return sqrt(sum) * max;
}
static void unit(double* v) { double l = js_hypot(v, 3); if (l == 0 || l != l) l = 1; for (int k = 0; k < 3; k++) v[k] /= l; }
/* Math.round: halves up, and -0 for what rounds to zero from below */
static double js_round(double v) { const double f = floor(v), r = v - f >= 0.5 ? f + 1 : f; return r == 0 && signbit(v) ? -0.0 : r; }

static M from_trs(const double* t, const double* q, const double* s)
{
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    M r = {{(1 - 2 * (y * y + z * z)) * s[0], (2 * (x * y + z * w)) * s[0], (2 * (x * z - y * w)) * s[0], 0,
            (2 * (x * y - z * w)) * s[1], (1 - 2 * (x * x + z * z)) * s[1], (2 * (y * z + x * w)) * s[1], 0,
            (2 * (x * z + y * w)) * s[2], (2 * (y * z - x * w)) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0, t[0], t[1], t[2], 1}};
    return r;
}
static M rigid(M in, double scale)
{
    const double* m = in.m;
    double x[3] = {m[0], m[1], m[2]}, y[3] = {m[4], m[5], m[6]}, z[3];
    unit(x);
    const double d = x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
    for (int k = 0; k < 3; k++) y[k] -= d * x[k];
    unit(y);
    z[0] = x[1] * y[2] - x[2] * y[1]; z[1] = x[2] * y[0] - x[0] * y[2]; z[2] = x[0] * y[1] - x[1] * y[0];
    M r = {{x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, z[0], z[1], z[2], 0, m[12] * scale, m[13] * scale, m[14] * scale, 1}};
    return r;
}

/* ------------------------------------------------------------------ the scene and the skeleton */

typedef struct {
    int nnodes;
    const JVal* nodes;
    int* parent;     /* -1 a root, -2 not in the scene */
    int* order; int norder;
    M* world;
} Scene;

typedef struct { int node; const JVal* matrix; double t[3], r[4], s[3]; int has_t, has_r, has_s; } Node;

static Node* read_nodes(Ctx* c, Scene* s)
{
    Node* out = get(c, (size_t)s->nnodes, sizeof *out);
    for (int i = 0; i < s->nnodes; i++) {
        const JVal* n = ja(s->nodes, i);
        Node* o = &out[i];
        o->node = i;
        o->matrix = jo(n, "matrix");
        o->has_t = jnums(c, jo(n, "translation"), o->t, 3);
        o->has_r = jnums(c, jo(n, "rotation"), o->r, 4);
        o->has_s = jnums(c, jo(n, "scale"), o->s, 3);
        if (!o->has_t) o->t[0] = o->t[1] = o->t[2] = 0;
        if (!o->has_r) { o->r[0] = o->r[1] = o->r[2] = 0; o->r[3] = 1; }
        if (!o->has_s) o->s[0] = o->s[1] = o->s[2] = 1;
    }
    return out;
}

static void scene_nodes(Ctx* c, const Gltf* g, Scene* s)
{
    s->nodes = jo(g->json, "nodes");
    s->nnodes = jlen(s->nodes);
    if (s->nnodes > MAX_NODES) fail(c, "That model has too many parts to import.");
    s->parent = get(c, (size_t)s->nnodes, sizeof(int));
    s->order = get(c, (size_t)s->nnodes, sizeof(int));
    s->world = get(c, (size_t)s->nnodes, sizeof(M));
    for (int i = 0; i < s->nnodes; i++) s->parent[i] = -2;
    int nchild = 0;
    for (int i = 0; i < s->nnodes; i++) nchild += jlen(jo(ja(s->nodes, i), "children"));
    if (nchild > MAX_NODES * 4) DAMAGED(c);

    const JVal* scenes = jo(g->json, "scenes");
    const int chosen = jo(g->json, "scene") ? jindex(c, jo(g->json, "scene"), jlen(scenes)) : 0;
    const JVal* given = jo(ja(scenes, chosen), "nodes");
    int* roots = get(c, (size_t)(jlen(given) + s->nnodes), sizeof(int));
    int nroots = 0;
    if (given) for (int i = 0; i < jlen(given); i++) roots[nroots++] = jindex(c, ja(given, i), s->nnodes);
    else {
        char* child = get(c, (size_t)s->nnodes, 1);
        for (int i = 0; i < s->nnodes; i++) {
            const JVal* kids = jo(ja(s->nodes, i), "children");
            for (int k = 0; k < jlen(kids); k++) child[jindex(c, ja(kids, k), s->nnodes)] = 1;
        }
        for (int i = 0; i < s->nnodes; i++) if (!child[i]) roots[nroots++] = i;
    }
    /* depth first, a node before its children, each once (a stack of { node, from }) */
    const int most = nroots + nchild + 1;
    int (*stack)[2] = get(c, (size_t)most, sizeof *stack);
    int top = 0;
    for (int i = nroots - 1; i >= 0; i--) { if (roots[i] < 0) DAMAGED(c); stack[top][0] = roots[i]; stack[top++][1] = -1; }
    while (top) {
        const int node = stack[--top][0], from = stack[top][1];
        if (s->parent[node] != -2) continue;
        s->parent[node] = from;
        s->order[s->norder++] = node;
        const JVal* kids = jo(ja(s->nodes, node), "children");
        for (int k = jlen(kids) - 1; k >= 0; k--) {
            const int child = jindex(c, ja(kids, k), s->nnodes);
            if (child < 0 || top >= most) DAMAGED(c);
            stack[top][0] = child; stack[top++][1] = node;
        }
    }
}

typedef struct { double t[3], r[4], s[3]; int posed; } Pose;

static void worlds_of(Ctx* c, const Scene* s, const Node* nodes, const Pose* poses, M* world)
{
    for (int i = 0; i < s->norder; i++) {
        const int n = s->order[i], p = s->parent[n];
        const Node* node = &nodes[n];
        M local;
        if (poses && poses[n].posed) local = from_trs(poses[n].t, poses[n].r, poses[n].s);
        else if (node->matrix) { if (!jnums(c, node->matrix, local.m, 16)) DAMAGED(c); }
        else local = from_trs(node->t, node->r, node->s);
        world[n] = p >= 0 ? multiply(world[p], local) : local;
    }
}

typedef struct { int node, parent, depth; char name[64]; } Joint;
typedef struct { Joint* joints; int n; int* index; char* is_joint; } Skeleton;

static int above(const Scene* s, const Skeleton* k, int node)
{
    for (int p = s->parent[node]; p >= 0; p = s->parent[p]) if (k->is_joint[p]) return p;
    return -1;
}

static void read_joints(Ctx* c, const Gltf* g, const Scene* s, Skeleton* k)
{
    const JVal* skins = jo(g->json, "skins");
    k->is_joint = get(c, (size_t)s->nnodes, 1);
    k->index = get(c, (size_t)s->nnodes, sizeof(int));
    for (int i = 0; i < s->nnodes; i++) k->index[i] = -1;
    for (int i = 0; i < jlen(skins); i++) {
        const JVal* list = jo(ja(skins, i), "joints");
        for (int j = 0; j < jlen(list); j++) {
            const int node = jindex(c, ja(list, j), s->nnodes);
            if (node < 0 || s->parent[node] == -2) DAMAGED(c);
            k->is_joint[node] = 1;
        }
    }
    /* each joint under the nearest joint above its node, the lists of children in scene order */
    int* first = get(c, (size_t)s->nnodes + 1, sizeof(int));
    int* last = get(c, (size_t)s->nnodes + 1, sizeof(int));
    int* next = get(c, (size_t)s->nnodes, sizeof(int));
    for (int i = 0; i <= s->nnodes; i++) first[i] = last[i] = -1;
    int total = 0;
    for (int i = 0; i < s->norder; i++) {
        const int n = s->order[i];
        if (!k->is_joint[n]) continue;
        const int p = above(s, k, n) + 1;   /* 0: no joint above */
        next[n] = -1;
        if (first[p] < 0) first[p] = n; else next[last[p]] = n;
        last[p] = n;
        total++;
    }
    if (total > GLB_MAX_JOINTS) fail(c, "That model has %d joints, more than the %d this can take.", total, GLB_MAX_JOINTS);
    k->joints = get(c, (size_t)total, sizeof *k->joints);
    int* stack = get(c, (size_t)total * 2 + 2, sizeof(int));
    int top = 0;
    if (first[0] >= 0) stack[top++] = first[0];
    while (top) {
        const int node = stack[--top];
        if (next[node] >= 0) stack[top++] = next[node];
        const int from = above(s, k, node), index = k->n++;
        Joint* j = &k->joints[index];
        k->index[node] = index;
        j->node = node;
        j->parent = from >= 0 ? k->index[from] : -1;
        j->depth = j->parent >= 0 ? k->joints[j->parent].depth + 1 : 0;
        if (j->depth > 200) fail(c, "That model's skeleton is too deep.");
        const char* name = jstr(jo(ja(s->nodes, node), "name"));
        if (name && *name) snprintf(j->name, sizeof j->name, "%s", name); else snprintf(j->name, sizeof j->name, "joint %d", index);
        if (first[node + 1] >= 0) stack[top++] = first[node + 1];
    }
}

/* ------------------------------------------------------------------ the meshes */

typedef struct { int n, joint[3], share[3]; } Envelope;   /* weights: share / steps */
typedef struct { int v[3], material; } Tri;
typedef struct {
    double *positions, *normals, *uvs;
    Envelope* envelopes; int nv;
    Tri* tris; int nt;
    int steps;
} Mesh;

typedef struct { int key; double w; } Weight;

/* a stable sort, heaviest first (the few a vertex has) */
static void by_weight(Weight* v, int n)
{
    for (int i = 1; i < n; i++) {
        const Weight x = v[i];
        int j = i;
        for (; j && v[j - 1].w < x.w; j--) v[j] = v[j - 1];
        v[j] = x;
    }
}
static Envelope quantize(Weight* parts, int n, int steps, int per_vertex)
{
    by_weight(parts, n);
    const int top = n < per_vertex ? n : per_vertex;
    double total = 0, shares[3];
    int whole[3], left = steps, order[3];
    for (int i = 0; i < top; i++) total += parts[i].w;
    if (total == 0 || total != total) total = 1;
    for (int i = 0; i < top; i++) { shares[i] = parts[i].w / total * steps; whole[i] = (int)floor(shares[i]); left -= whole[i]; order[i] = i; }
    for (int i = 1; i < top; i++) {
        const int x = order[i];
        int j = i;
        for (; j && shares[order[j - 1]] - whole[order[j - 1]] < shares[x] - whole[x]; j--) order[j] = order[j - 1];
        order[j] = x;
    }
    for (int i = 0; i < top && left-- > 0; i++) whole[order[i]]++;
    Envelope e = {0};
    for (int i = 0; i < top; i++) {
        if (whole[i] <= 0) continue;
        int j = e.n++;
        for (; j && e.joint[j - 1] > parts[i].key; j--) { e.joint[j] = e.joint[j - 1]; e.share[j] = e.share[j - 1]; }
        e.joint[j] = parts[i].key; e.share[j] = whole[i];
    }
    if (!e.n) { e.n = 1; e.joint[0] = top ? parts[0].key : -1; e.share[0] = steps; }
    return e;
}

typedef struct { const uint8_t* still; int nstill; const Skeleton* k; } Fold;
static int still(const Fold* f, int j) { return f->still && j >= 0 && j < f->nstill && f->still[j]; }
static int fold(const Fold* f, int j)
{
    if (!f->still) return j;
    int k = j;
    while (k >= 0 && still(f, k) && f->k->joints[k].parent >= 0) k = f->k->joints[k].parent;
    return still(f, k) ? -1 : k;
}

static void read_meshes(Ctx* c, const Gltf* g, const Scene* s, const Skeleton* k, const Fold* f, int steps, int per_vertex, Mesh* out)
{
    const JVal* meshes = jo(g->json, "meshes");
    const JVal* skins = jo(g->json, "skins");
    int capv = 0, capt = 0;
    out->steps = steps;
    for (int o = 0; o < s->norder; o++) {
        const int n = s->order[o];
        const JVal* node = ja(s->nodes, n);
        const int mi = jindex(c, jo(node, "mesh"), jlen(meshes));
        if (mi < 0) continue;
        const int si = jindex(c, jo(node, "skin"), jlen(skins));
        const JVal* skin = si >= 0 ? ja(skins, si) : NULL;
        const JVal* joints = skin ? jo(skin, "joints") : NULL;
        const int nsj = jlen(joints);
        M* skin_matrices = NULL;
        int* slot_joint = NULL;
        double* slot_weight = NULL;
        if (skin) {
            if (!nsj) DAMAGED(c);
            Acc binds = {0};
            if (jo(skin, "inverseBindMatrices")) {
                binds = accessor(c, g, jo(skin, "inverseBindMatrices"));
                if ((size_t)binds.count * binds.size < (size_t)nsj * 16) DAMAGED(c);
            }
            skin_matrices = get(c, (size_t)nsj, sizeof(M));
            slot_joint = get(c, (size_t)nsj, sizeof(int));
            slot_weight = get(c, (size_t)nsj, sizeof(double));
            for (int q = 0; q < nsj; q++) {
                const int jn = jindex(c, ja(joints, q), s->nnodes);
                if (jn < 0 || k->index[jn] < 0) DAMAGED(c);
                M bind = identity();
                if (binds.v) memcpy(bind.m, binds.v + (size_t)q * 16, sizeof bind.m);
                skin_matrices[q] = multiply(s->world[jn], bind);
                slot_joint[q] = k->index[jn];
            }
        }
        const int rider = skin ? -1 : above(s, k, n), rider_joint = rider >= 0 ? k->index[rider] : -1;
        const M mesh_world = s->world[n];
        const JVal* primitives = jo(ja(meshes, mi), "primitives");
        for (int p = 0; p < jlen(primitives); p++) {
            const JVal* prim = ja(primitives, p);
            const int mode = (int)jsize(c, jo(prim, "mode"), 4);
            if (mode < 4) { warn(c, "A mesh drawn as points or lines was left out."); continue; }
            if (mode > 6) DAMAGED(c);
            if (jo(jo(prim, "extensions"), "KHR_draco_mesh_compression")) fail(c, "That model's meshes are compressed (Draco). Export it again without compression.");
            const JVal* attr = jo(prim, "attributes");
            const Acc pos = accessor(c, g, jo(attr, "POSITION"));
            if (pos.size != 3) DAMAGED(c);
            const int count = pos.count;
            Acc nrm = {0}, uv = {0};
            if (jo(attr, "NORMAL")) { nrm = accessor(c, g, jo(attr, "NORMAL")); if (nrm.size != 3 || nrm.count < count) DAMAGED(c); }
            if (jo(attr, "TEXCOORD_0")) { uv = accessor(c, g, jo(attr, "TEXCOORD_0")); if (uv.size != 2 || uv.count < count) DAMAGED(c); }
            Acc sj[4], sw[4];
            int nsets = 0;
            for (;; nsets++) {
                char jn[16], wn[16];
                snprintf(jn, sizeof jn, "JOINTS_%d", nsets); snprintf(wn, sizeof wn, "WEIGHTS_%d", nsets);
                if (!jo(attr, jn) || !jo(attr, wn)) break;
                if (nsets == 4) { warn(c, "A vertex has more than 16 weights; the first 16 are used."); break; }
                sj[nsets] = accessor(c, g, jo(attr, jn)); sw[nsets] = accessor(c, g, jo(attr, wn));
                if (sj[nsets].size != 4 || sw[nsets].size != 4 || sj[nsets].count < count || sw[nsets].count < count) DAMAGED(c);
            }
            double* index;
            int ni;
            if (jo(prim, "indices")) {
                const Acc a = accessor(c, g, jo(prim, "indices"));
                if (a.size != 1) DAMAGED(c);
                index = a.v; ni = a.count;
            } else {
                index = get(c, (size_t)count, sizeof(double)); ni = count;
                for (int i = 0; i < count; i++) index[i] = i;
            }
            for (int i = 0; i < ni; i++) if (index[i] < 0 || index[i] >= count || index[i] != floor(index[i])) DAMAGED(c);
            /* strips and fans as triangles */
            const int ntri = mode == 4 ? ni / 3 : ni > 2 ? ni - 2 : 0;
            if ((double)out->nt + ntri > GLB_MAX_TRIANGLES)
                fail(c, "That model has more than %d triangles, more than this can take. Reduce it first (Blender's Decimate modifier does), then import it again.", GLB_MAX_TRIANGLES);
            int* tri = get(c, (size_t)ntri * 3, sizeof(int));
            for (int t = 0; t < ntri; t++) {
                int a, b, d;
                if (mode == 4) { a = t * 3; b = a + 1; d = a + 2; }
                else if (mode == 5) { a = t & 1 ? t + 1 : t; b = t & 1 ? t : t + 1; d = t + 2; }
                else { a = 0; b = t + 1; d = t + 2; }
                tri[t * 3] = (int)index[a]; tri[t * 3 + 1] = (int)index[b]; tri[t * 3 + 2] = (int)index[d];
            }
            double* own = nrm.v;
            if (!own) {
                own = get(c, (size_t)count * 3, sizeof(double));
                for (int t = 0; t < ntri; t++) {
                    const int a = tri[t * 3], b = tri[t * 3 + 1], d = tri[t * 3 + 2];
                    double e1[3], e2[3], fn[3];
                    for (int q = 0; q < 3; q++) { e1[q] = pos.v[b * 3 + q] - pos.v[a * 3 + q]; e2[q] = pos.v[d * 3 + q] - pos.v[a * 3 + q]; }
                    fn[0] = e1[1] * e2[2] - e1[2] * e2[1]; fn[1] = e1[2] * e2[0] - e1[0] * e2[2]; fn[2] = e1[0] * e2[1] - e1[1] * e2[0];
                    for (int q = 0; q < 3; q++) { own[a * 3 + q] += fn[q]; own[b * 3 + q] += fn[q]; own[d * 3 + q] += fn[q]; }
                }
            }
            const int base = out->nv;
            if ((double)base + count > MAX_VERTICES) fail(c, "That model has too many vertices to import.");
            if (base + count > capv) {
                capv = (base + count) * 2;
                double* np = get(c, (size_t)capv * 3, sizeof(double)), *nn = get(c, (size_t)capv * 3, sizeof(double)), *nu = get(c, (size_t)capv * 2, sizeof(double));
                Envelope* ne = get(c, (size_t)capv, sizeof *ne);
                if (base) { memcpy(np, out->positions, sizeof(double) * 3 * base); memcpy(nn, out->normals, sizeof(double) * 3 * base); memcpy(nu, out->uvs, sizeof(double) * 2 * base); memcpy(ne, out->envelopes, sizeof *ne * base); }
                out->positions = np; out->normals = nn; out->uvs = nu; out->envelopes = ne;
            }
            for (int v = 0; v < count; v++) {
                double* at = out->positions + (size_t)(base + v) * 3;
                double* normal = out->normals + (size_t)(base + v) * 3;
                const double* pv = pos.v + (size_t)v * 3, *q = own + (size_t)v * 3;
                if (skin) {
                    /* the joints it is weighted to, in the order first named */
                    int order[64], no = 0;
                    for (int set = 0; set < nsets; set++) for (int e = 0; e < 4; e++) {
                        const double w = sw[set].v[v * 4 + e], js = sj[set].v[v * 4 + e];
                        if (!(w > 0)) continue;
                        if (js < 0 || js >= nsj || js != floor(js)) DAMAGED(c);
                        const int slot = (int)js;
                        if (slot_weight[slot] == 0) order[no++] = slot;
                        slot_weight[slot] += w;
                    }
                    if (!no) { order[no++] = 0; slot_weight[0] = 1; }
                    double total = 0;
                    for (int i = 0; i < no; i++) total += slot_weight[order[i]];
                    M m = {{0}};
                    for (int i = 0; i < no; i++) for (int e = 0; e < 16; e++) m.m[e] += skin_matrices[order[i]].m[e] * slot_weight[order[i]] / total;
                    point(&m, pv, at);
                    const M nm = normal_matrix(m);
                    direction(&nm, q, normal);
                    Weight folded[64];
                    int nf = 0;
                    for (int i = 0; i < no; i++) {
                        const int j = fold(f, slot_joint[order[i]]);
                        int x = 0;
                        while (x < nf && folded[x].key != j) x++;
                        if (x == nf) { folded[nf].key = j; folded[nf++].w = 0; }
                        folded[x].w += slot_weight[order[i]] / total;
                    }
                    out->envelopes[base + v] = quantize(folded, nf, steps, per_vertex);
                    for (int i = 0; i < no; i++) slot_weight[order[i]] = 0;
                } else {
                    point(&mesh_world, pv, at);
                    const M nm = normal_matrix(mesh_world);
                    direction(&nm, q, normal);
                    Envelope e = {1, {rider_joint >= 0 ? fold(f, rider_joint) : -1}, {steps}};
                    out->envelopes[base + v] = e;
                }
                unit(normal);
                for (int i = 0; i < 3; i++) if (!isfinite(at[i]) || !isfinite(normal[i]) || fabs(at[i]) > 1e9) DAMAGED(c);
                out->uvs[(base + v) * 2] = uv.v ? uv.v[v * 2] : 0;
                out->uvs[(base + v) * 2 + 1] = uv.v ? uv.v[v * 2 + 1] : 0;
            }
            out->nv = base + count;
            const JVal* mat = jo(prim, "material");
            const int material = mat ? jindex(c, mat, 1 << 20) : -1;
            if (out->nt + ntri > capt) {
                capt = (out->nt + ntri) * 2;
                Tri* nt = get(c, (size_t)capt, sizeof *nt);
                if (out->nt) memcpy(nt, out->tris, sizeof *nt * out->nt);
                out->tris = nt;
            }
            for (int t = 0; t < ntri; t++) {
                Tri* x = &out->tris[out->nt++];
                for (int q = 0; q < 3; q++) x->v[q] = base + tri[t * 3 + q];
                x->material = material;
            }
        }
    }
}

/* ------------------------------------------------------------------ textures */

enum { GX_CLAMP = 0, GX_REPEAT = 1, GX_MIRROR = 2, GX_RGB5A3 = 5, GX_CMPR = 14 };
enum { ALPHA_OPAQUE, ALPHA_MASK, ALPHA_BLEND };
typedef struct { int material; unsigned char* data; size_t size; int width, height, format, wrap_s, wrap_t, alpha_mode, double_sided; } Material;

static uint32_t floor_pow2(int n) { uint32_t p = 1; while ((int)(p * 2) <= n) p *= 2; return p; }

static unsigned char* resize(Ctx* c, const unsigned char* rgba, int iw, int ih, int width, int height)
{
    unsigned char* out = get(c, (size_t)width * height, 4);
    if (iw == width && ih == height) { memcpy(out, rgba, (size_t)width * height * 4); return out; }
    const double sx = (double)iw / width, sy = (double)ih / height;
    for (int y = 0; y < height; y++) {
        const int y0 = (int)floor(y * sy), y1 = (int)fmax(y0 + 1, floor((y + 1) * sy));
        for (int x = 0; x < width; x++) {
            const int x0 = (int)floor(x * sx), x1 = (int)fmax(x0 + 1, floor((x + 1) * sx));
            uint32_t sum[4] = {0};
            for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++) {
                const unsigned char* p = rgba + ((size_t)(v < ih - 1 ? v : ih - 1) * iw + (u < iw - 1 ? u : iw - 1)) * 4;
                for (int q = 0; q < 4; q++) sum[q] += p[q];
            }
            const int n = (y1 - y0) * (x1 - x0);
            for (int q = 0; q < 4; q++) out[((size_t)y * width + x) * 4 + q] = (unsigned char)js_round((double)sum[q] / n);
        }
    }
    return out;
}

static unsigned channel(double v, int most) { return (unsigned)js_round(fmin(255, fmax(0, v)) * most / 255); }
static unsigned to565(const double* v) { return channel(v[0], 31) << 11 | channel(v[1], 63) << 5 | channel(v[2], 31); }
static void from565(unsigned v, double* o) { o[0] = ((v >> 11) & 31) * 255.0 / 31; o[1] = ((v >> 5) & 63) * 255.0 / 63; o[2] = (v & 31) * 255.0 / 31; }
static void be16(unsigned char* p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void be32(unsigned char* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void bef(unsigned char* p, double v) { const float f = (float)v; uint32_t u; memcpy(&u, &f, 4); be32(p, u); }

static void cmpr_block(const unsigned char* rgba, int width, int left, int top, unsigned char* out)
{
    double px[16][3], mean[3] = {0}, cov[6] = {0};
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
        const unsigned char* p = rgba + ((size_t)(top + y) * width + left + x) * 4;
        for (int k = 0; k < 3; k++) px[y * 4 + x][k] = p[k];
    }
    for (int k = 0; k < 3; k++) { for (int i = 0; i < 16; i++) mean[k] += px[i][k]; mean[k] /= 16; }
    for (int i = 0; i < 16; i++) {
        const double d0 = px[i][0] - mean[0], d1 = px[i][1] - mean[1], d2 = px[i][2] - mean[2];
        cov[0] += d0 * d0; cov[1] += d0 * d1; cov[2] += d0 * d2; cov[3] += d1 * d1; cov[4] += d1 * d2; cov[5] += d2 * d2;
    }
    const double columns[3][3] = {{cov[0], cov[1], cov[2]}, {cov[1], cov[3], cov[4]}, {cov[2], cov[4], cov[5]}};
    double axis[3];
    memcpy(axis, columns[0], sizeof axis);
    for (int i = 1; i < 3; i++) if (js_hypot(columns[i], 3) > js_hypot(axis, 3)) memcpy(axis, columns[i], sizeof axis);
    if (js_hypot(axis, 3) < 1e-9) axis[0] = axis[1] = axis[2] = 1;
    for (int k = 0; k < 8; k++) {
        const double v[3] = {cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2], cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2], cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2]};
        const double l = js_hypot(v, 3);
        if (l < 1e-9) break;
        for (int i = 0; i < 3; i++) axis[i] = v[i] / l;
    }
    double lo = INFINITY, hi = -INFINITY;
    for (int i = 0; i < 16; i++) {
        const double t = (px[i][0] - mean[0]) * axis[0] + (px[i][1] - mean[1]) * axis[1] + (px[i][2] - mean[2]) * axis[2];
        lo = fmin(lo, t); hi = fmax(hi, t);
    }
    const double inset = (hi - lo) / 32;
    double a[3], b[3];
    for (int k = 0; k < 3; k++) { a[k] = mean[k] + axis[k] * (hi - inset); b[k] = mean[k] + axis[k] * (lo + inset); }
    unsigned c0 = to565(a), c1 = to565(b);
    if (c0 < c1) { const unsigned t = c0; c0 = c1; c1 = t; }
    if (c0 == c1) { if (c0 > 0) c1 = c0 - 1; else c0 = 1; }
    double shades[4][3];
    from565(c0, shades[0]); from565(c1, shades[1]);
    for (int k = 0; k < 3; k++) { shades[2][k] = (2 * shades[0][k] + shades[1][k]) / 3; shades[3][k] = (shades[0][k] + 2 * shades[1][k]) / 3; }
    uint32_t bits = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0;
        double best_d = INFINITY;
        for (int k = 0; k < 4; k++) {
            const double r = px[i][0] - shades[k][0], g = px[i][1] - shades[k][1], bl = px[i][2] - shades[k][2], d = r * r + g * g + bl * bl;
            if (d < best_d) { best_d = d; best = k; }
        }
        bits |= (uint32_t)best << (30 - 2 * i);
    }
    be16(out, c0); be16(out + 2, c1); be32(out + 4, bits);
}

static void encode_texture(Ctx* c, const unsigned char* rgba, Material* m)
{
    const int width = m->width, height = m->height;
    if (m->format == GX_CMPR) {
        static const int AT[4][2] = {{0, 0}, {4, 0}, {0, 4}, {4, 4}};
        m->size = (size_t)width * height / 2;
        m->data = get(c, m->size, 1);
        size_t at = 0;
        for (int ty = 0; ty < height; ty += 8) for (int tx = 0; tx < width; tx += 8)
            for (int i = 0; i < 4; i++) { cmpr_block(rgba, width, tx + AT[i][0], ty + AT[i][1], m->data + at); at += 8; }
        return;
    }
    m->size = (size_t)width * height * 2;
    m->data = get(c, m->size, 1);
    size_t at = 0;
    for (int ty = 0; ty < height; ty += 4) for (int tx = 0; tx < width; tx += 4) for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
        const unsigned char* p = rgba + ((size_t)(ty + y) * width + tx + x) * 4;
        const unsigned r = p[0], g = p[1], b = p[2], a = p[3];
        be16(m->data + at, a >= 0xe0 ? 0x8000 | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3) : (a >> 5) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4));
        at += 2;
    }
}

static int wrap_of(const JVal* v) { const double w = v && v->type == J_NUMBER ? v->num : 0; return w == 33071 ? GX_CLAMP : w == 33648 ? GX_MIRROR : GX_REPEAT; }

/* the materials the triangles use, in the order they first use them */
static void read_materials(Ctx* c, const Gltf* g, Material* mats, int nmats)
{
    const JVal* materials = jo(g->json, "materials"), *textures = jo(g->json, "textures"), *images = jo(g->json, "images");
    const JVal* samplers = jo(g->json, "samplers"), *views = jo(g->json, "bufferViews");
    for (int i = 0; i < nmats; i++) {
        Material* out = &mats[i];
        const JVal* material = out->material >= 0 ? ja(materials, out->material) : NULL;
        const JVal* pbr = jo(material, "pbrMetallicRoughness");
        double factor[4] = {1, 1, 1, 1};
        jnums(c, jo(pbr, "baseColorFactor"), factor, 4);
        for (int k = 0; k < 4; k++) factor[k] = fmin(1, fmax(0, factor[k]));
        const JVal* base = jo(pbr, "baseColorTexture");
        const JVal* texture = base ? ja(textures, jindex(c, jo(base, "index"), jlen(textures))) : NULL;
        if (jsize(c, jo(base, "texCoord"), 0)) warn(c, "A material uses a second set of texture coordinates; the first is used.");
        const JVal* sampler = jo(texture, "sampler") ? ja(samplers, jindex(c, jo(texture, "sampler"), jlen(samplers))) : NULL;
        unsigned char* image = NULL;
        int iw = 0, ih = 0;
        if (jo(texture, "source")) {
            const JVal* img = ja(images, jindex(c, jo(texture, "source"), jlen(images)));
            const JVal* view = ja(views, jindex(c, jo(img, "bufferView"), jlen(views)));
            const char* problem = NULL;
            if (!view) problem = "it isn't inside the .glb";
            else {
                const double off = jsize(c, jo(view, "byteOffset"), 0), len = jsize(c, jo(view, "byteLength"), 0);
                if (off + len > (double)g->nbin || len < 8 || len > (double)GLB_MAX_FILE) problem = "its data ends early";
                else {
                    int comp;
                    if (!stbi_info_from_memory(g->bin + (size_t)off, (int)len, &iw, &ih, &comp)) problem = "it isn't a PNG or JPEG";
                    else if (iw > 4096 || ih > 4096 || iw < 1 || ih < 1) problem = "it is over 4096 pixels a side";
                    else if (!(image = stbi_load_from_memory(g->bin + (size_t)off, (int)len, &iw, &ih, &comp, 4))) problem = "it is damaged";
                }
            }
            if (problem) warn(c, "A texture couldn't be read (%s), so its material is drawn in its plain colour.", problem);
        }
        static const unsigned char WHITE[8 * 8 * 4] = {[0 ... 8 * 8 * 4 - 1] = 255};
        const unsigned char* pixels = image;
        if (!pixels) { pixels = WHITE; iw = ih = 8; }
        const char* mode = jstr(jo(material, "alphaMode"));
        out->alpha_mode = !mode || !*mode || !strcmp(mode, "OPAQUE") ? ALPHA_OPAQUE : !strcmp(mode, "MASK") ? ALPHA_MASK : ALPHA_BLEND;
        const int alpha = out->alpha_mode != ALPHA_OPAQUE, limit = alpha ? MAX_ALPHA_TEXTURE : MAX_TEXTURE;
        const int pw = (int)floor_pow2(iw), ph = (int)floor_pow2(ih);
        out->width = pw < 8 ? 8 : pw > limit ? limit : pw;
        out->height = ph < 8 ? 8 : ph > limit ? limit : ph;
        unsigned char* rgba = resize(c, pixels, iw, ih, out->width, out->height);
        stbi_image_free(image);
        const size_t n = (size_t)out->width * out->height * 4;
        for (size_t p = 0; p < n; p += 4) for (int k = 0; k < 4; k++) rgba[p + k] = (unsigned char)js_round(rgba[p + k] * factor[k]);
        if (out->alpha_mode == ALPHA_MASK) {
            const JVal* cutoff = jo(material, "alphaCutoff");
            const double cut = (cutoff && cutoff->type == J_NUMBER ? cutoff->num : 0.5) * 255;
            for (size_t p = 3; p < n; p += 4) rgba[p] = rgba[p] >= cut ? 255 : 0;
        }
        out->format = alpha ? GX_RGB5A3 : GX_CMPR;
        out->wrap_s = wrap_of(jo(sampler, "wrapS")); out->wrap_t = wrap_of(jo(sampler, "wrapT"));
        out->double_sided = jo(material, "doubleSided") && jo(material, "doubleSided")->type == J_TRUE;
        encode_texture(c, rgba, out);
    }
}

/* ------------------------------------------------------------------ animations */

typedef struct { int node, path; Acc input, output; int cubic, step, cursor; } Channel;
typedef struct { M world; double rotation[3], translation[3]; } Rest;
typedef struct { char name[64]; int frames; float* values; } Clip;

static void euler_of(const M* m, double* out)
{
    /* (of the 3x3: r[0..8] = m columns 0..2) */
    const double r1 = m->m[1], r2 = m->m[2], r0 = m->m[0], r4 = m->m[5], r5 = m->m[6], r7 = m->m[9], r8 = m->m[10];
    const double sy = fmax(-1, fmin(1, -r2));
    if (fabs(sy) < 0.99999) { out[0] = atan2(r5, r8); out[1] = asin(sy); out[2] = atan2(r1, r0); }
    else { out[0] = atan2(-r7, r4); out[1] = asin(sy); out[2] = 0; }
}

static void joint_locals(const Skeleton* k, const M* world, double scale, M* w, Rest* out)
{
    for (int j = 0; j < k->n; j++) w[j] = rigid(world[k->joints[j].node], scale);
    for (int j = 0; j < k->n; j++) {
        const int p = k->joints[j].parent;
        const M local = p >= 0 ? multiply(invert(w[p]), w[j]) : w[j];
        out[j].world = w[j];
        euler_of(&local, out[j].rotation);
        for (int i = 0; i < 3; i++) out[j].translation[i] = local.m[12 + i];
    }
}

static void sample(Channel* ch, double t, int rotation, double* out)
{
    const int size = ch->output.size, n = ch->input.count;
    const double* in = ch->input.v, *v = ch->output.v;
#define AT(k_) (v + (size_t)(ch->cubic ? (k_) * 3 + 1 : (k_)) * size)
    if (t <= in[0] || n == 1) { memcpy(out, AT(0), sizeof(double) * size); return; }
    if (t >= in[n - 1]) { memcpy(out, AT(n - 1), sizeof(double) * size); return; }
    while (ch->cursor + 1 < n && in[ch->cursor + 1] <= t) ch->cursor++;
    const int k = ch->cursor < n - 1 ? ch->cursor : n - 2;
    const double t0 = in[k], t1 = in[k + 1], d = t1 - t0, u = d > 0 ? (t - t0) / d : 0;
    if (ch->step) memcpy(out, AT(k), sizeof(double) * size);
    else if (ch->cubic) {
        const double* p0 = AT(k), *p1 = AT(k + 1), *m0 = v + (size_t)(k * 3 + 2) * size, *m1 = v + (size_t)(k + 1) * 3 * size;
        const double u2 = u * u, u3 = u2 * u;
        for (int i = 0; i < size; i++) out[i] = (2 * u3 - 3 * u2 + 1) * p0[i] + (u3 - 2 * u2 + u) * d * m0[i] + (-2 * u3 + 3 * u2) * p1[i] + (u3 - u2) * d * m1[i];
    } else {
        const double* a = AT(k), *b = AT(k + 1);
        double sign = 1;
        if (rotation && a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0) sign = -1;
        for (int i = 0; i < size; i++) out[i] = a[i] + (b[i] * sign - a[i]) * u;
    }
    if (rotation) { double l = js_hypot(out, size); if (l == 0 || l != l) l = 1; for (int i = 0; i < size; i++) out[i] /= l; }
#undef AT
}

static void quat_of(const double* m, const double* s, double* q)
{
    const double r[9] = {m[0] / s[0], m[1] / s[0], m[2] / s[0], m[4] / s[1], m[5] / s[1], m[6] / s[1], m[8] / s[2], m[9] / s[2], m[10] / s[2]};
    const double trace = r[0] + r[4] + r[8];
    if (trace > 0) { const double k = 0.5 / sqrt(trace + 1); q[0] = (r[5] - r[7]) * k; q[1] = (r[6] - r[2]) * k; q[2] = (r[1] - r[3]) * k; q[3] = 0.25 / k; }
    else if (r[0] > r[4] && r[0] > r[8]) { const double k = 2 * sqrt(1 + r[0] - r[4] - r[8]); q[0] = 0.25 * k; q[1] = (r[3] + r[1]) / k; q[2] = (r[6] + r[2]) / k; q[3] = (r[5] - r[7]) / k; }
    else if (r[4] > r[8]) { const double k = 2 * sqrt(1 + r[4] - r[0] - r[8]); q[0] = (r[3] + r[1]) / k; q[1] = 0.25 * k; q[2] = (r[7] + r[5]) / k; q[3] = (r[6] - r[2]) / k; }
    else { const double k = 2 * sqrt(1 + r[8] - r[0] - r[4]); q[0] = (r[6] + r[2]) / k; q[1] = (r[7] + r[5]) / k; q[2] = 0.25 * k; q[3] = (r[1] - r[3]) / k; }
}

static void nearest_euler(const double* e, const double* previous, double* out)
{
    double a[3], b[3] = {e[0] + PI, PI - e[1], e[2] + PI}, fa = 0, fb = 0;
    for (int k = 0; k < 3; k++) {
        a[k] = e[k] + 2 * PI * js_round((previous[k] - e[k]) / (2 * PI));
        b[k] = b[k] + 2 * PI * js_round((previous[k] - b[k]) / (2 * PI));
        fa += fabs(a[k] - previous[k]); fb += fabs(b[k] - previous[k]);
    }
    memcpy(out, fa <= fb ? a : b, sizeof a);
}

static int read_animations(Ctx* c, const Gltf* g, const Scene* s, const Node* nodes, const Skeleton* k, double scale, Clip** out)
{
    const JVal* animations = jo(g->json, "animations");
    const int na = jlen(animations);
    if (na > 256) fail(c, "That model has more than 256 animations.");
    Clip* clips = get(c, (size_t)na, sizeof *clips);
    int nclips = 0;
    double total = 0;
    M* world = get(c, (size_t)s->nnodes, sizeof(M)), *w = get(c, (size_t)k->n, sizeof(M));
    Rest* locals = get(c, (size_t)k->n, sizeof *locals);
    double* previous = get(c, (size_t)k->n * 3, sizeof(double));
    Pose* poses = get(c, (size_t)s->nnodes, sizeof *poses);
    for (int i = 0; i < na; i++) {
        const JVal* animation = ja(animations, i), *list = jo(animation, "channels"), *samplers = jo(animation, "samplers");
        const int most = jlen(list);
        if (most > MAX_NODES * 3) DAMAGED(c);
        Channel* channels = get(c, (size_t)most, sizeof *channels);
        int n = 0;
        double end = -INFINITY;
        for (int q = 0; q < most; q++) {
            const JVal* channel = ja(list, q), *target = jo(channel, "target");
            const char* path = jstr(jo(target, "path"));
            const int kind = !path ? -1 : !strcmp(path, "translation") ? 0 : !strcmp(path, "rotation") ? 1 : !strcmp(path, "scale") ? 2 : -1;
            if (!jo(target, "node") || kind < 0) continue;
            Channel* ch = &channels[n++];
            ch->node = jindex(c, jo(target, "node"), s->nnodes);
            ch->path = kind;
            const JVal* sampler = ja(samplers, jindex(c, jo(channel, "sampler"), jlen(samplers)));
            ch->input = accessor(c, g, jo(sampler, "input"));
            ch->output = accessor(c, g, jo(sampler, "output"));
            const char* interpolation = jstr(jo(sampler, "interpolation"));
            ch->cubic = interpolation && !strcmp(interpolation, "CUBICSPLINE");
            ch->step = interpolation && !strcmp(interpolation, "STEP");
            if (ch->input.size != 1 || ch->input.count < 1 || ch->output.size != (kind == 1 ? 4 : 3) || ch->output.count < ch->input.count * (ch->cubic ? 3 : 1)) DAMAGED(c);
            end = fmax(end, ch->input.v[ch->input.count - 1]);
        }
        if (!n) continue;
        if (end < 0 || end > 1e7) DAMAGED(c);
        const char* name = jstr(jo(animation, "name"));
        Clip* clip = &clips[nclips];
        if (name && *name) snprintf(clip->name, sizeof clip->name, "%s", name); else snprintf(clip->name, sizeof clip->name, words("Animation %d"), i + 1);
        double frames = js_round(end * FRAME_RATE) + 1;
        if (frames > MAX_FRAMES) { warn(c, "The animation \"%s\" is cut to %d seconds.", clip->name, MAX_FRAMES / FRAME_RATE); frames = MAX_FRAMES; }
        total += frames * k->n;
        if (total > MAX_JOINT_FRAMES) fail(c, "That model's animations are too long to import. Keep fewer or shorter ones.");
        /* (every frame walks every node: bounded too) */
        if (frames * (s->norder + n) > 4e7) fail(c, "That model's animations are too long to import. Keep fewer or shorter ones.");
        clip->frames = (int)frames;
        clip->values = get(c, (size_t)clip->frames * k->n * 6, sizeof(float));
        for (int f = 0; f < clip->frames; f++) {
            const double t = (double)f / FRAME_RATE;
            for (int q = 0; q < n; q++) poses[channels[q].node].posed = 0;
            for (int q = 0; q < n; q++) {
                Channel* ch = &channels[q];
                Pose* pose = &poses[ch->node];
                if (!pose->posed) {
                    const Node* node = &nodes[ch->node];
                    if (node->matrix) {   /* a joint given as a matrix: its parts, for the animation to replace */
                        double m[16];
                        if (!jnums(c, node->matrix, m, 16)) DAMAGED(c);
                        for (int a = 0; a < 3; a++) { pose->s[a] = js_hypot(m + a * 4, 3); if (pose->s[a] == 0) DAMAGED(c); pose->t[a] = m[12 + a]; }
                        quat_of(m, pose->s, pose->r);
                    } else {
                        memcpy(pose->t, node->t, sizeof pose->t); memcpy(pose->r, node->r, sizeof pose->r); memcpy(pose->s, node->s, sizeof pose->s);
                    }
                    pose->posed = 1;
                }
                double value[4];
                sample(ch, t, ch->path == 1, value);
                if (ch->path == 0) memcpy(pose->t, value, sizeof pose->t);
                else if (ch->path == 1) memcpy(pose->r, value, sizeof pose->r);
                else memcpy(pose->s, value, sizeof pose->s);
            }
            worlds_of(c, s, nodes, poses, world);
            joint_locals(k, world, scale, w, locals);
            for (int j = 0; j < k->n; j++) {
                double e[3];
                if (f) nearest_euler(locals[j].rotation, previous + j * 3, e); else memcpy(e, locals[j].rotation, sizeof e);
                memcpy(previous + j * 3, e, sizeof e);
                float* v = clip->values + ((size_t)f * k->n + j) * 6;
                for (int a = 0; a < 3; a++) { v[a] = (float)e[a]; v[3 + a] = (float)locals[j].translation[a]; }
            }
        }
        for (int q = 0; q < n; q++) poses[channels[q].node].posed = 0;
        nclips++;
    }
    *out = clips;
    return nclips;
}

/* ------------------------------------------------------------------ keys (hero-field.js keyFrames, encodeTrack) */

static int key_frames(const float* values, int n, double tolerance, int* keys)
{
    int nk = 0;
    keys[nk++] = 0;
    for (int from = 0; from < n - 1;) {
        int to = from + 1;
        while (to + 1 < n) {
            int fits = 1;
            const int far = to + 1;
            for (int k = from + 1; k < far; k++) {
                const double line = (double)values[from] + ((double)values[far] - values[from]) * (k - from) / (far - from);
                if (fabs(values[k] - line) > tolerance) { fits = 0; break; }
            }
            if (!fits) break;
            to++;
        }
        keys[nk++] = to;
        from = to;
    }
    if (nk == 1) keys[nk++] = n - 1 > 1 ? n - 1 : 1;
    return nk;
}
static size_t varint(unsigned char* out, size_t at, unsigned v)
{
    do { unsigned byte = v & 0x7f; v /= 128; if (v) byte |= 0x80; out[at++] = (unsigned char)byte; } while (v);
    return at;
}
unsigned char* glb_encode_track(const float* values, int n, double tolerance, size_t* len)
{
    int* keys = malloc(sizeof(int) * ((size_t)n + 2));
    unsigned char* out = malloc(16 + 14 * ((size_t)n + 2));
    if (!keys || !out) { free(keys); free(out); return NULL; }
    const int nk = key_frames(values, n, tolerance, keys), count = nk - 1;
    size_t at = 0;
    out[at++] = (unsigned char)(2 | (count & 7) << 4 | (count > 7 ? 0x80 : 0));
    if (count > 7) at = varint(out, at, (unsigned)(count >> 3));
    for (int i = 0; i < nk; i++) {
        const float v = values[keys[i] < n - 1 ? keys[i] : n - 1];
        uint32_t u;
        memcpy(&u, &v, 4);
        for (int b = 0; b < 4; b++) out[at++] = (unsigned char)(u >> (b * 8));
        at = varint(out, at, (unsigned)(i + 1 < nk ? keys[i + 1] - keys[i] : 0));
    }
    free(keys);
    *len = at;
    return out;
}

/* ------------------------------------------------------------------ the .dat */

typedef struct { Ctx* c; unsigned char* data; size_t size, cap; uint32_t* rel; int nrel, caprel; } Writer;

static size_t w_alloc(Writer* w, size_t bytes, size_t align)
{
    const size_t at = (w->size + align - 1) / align * align;
    if (at + bytes > GLB_MAX_PKX) fail(w->c, "The converted model is over %u MB, more than the game reads. Use smaller textures, fewer triangles or shorter animations.", GLB_MAX_PKX >> 20);
    if (at + bytes > w->cap) {
        size_t cap = w->cap ? w->cap : 1 << 20;
        while (at + bytes > cap) cap *= 2;
        unsigned char* grown = get(w->c, cap, 1);
        if (w->size) memcpy(grown, w->data, w->size);
        w->data = grown; w->cap = cap;
    }
    w->size = at + bytes;
    return at;
}
static void w_u32(Writer* w, size_t at, uint32_t v) { be32(w->data + at, v); }
static void w_u16(Writer* w, size_t at, unsigned v) { be16(w->data + at, v); }
static void w_f32(Writer* w, size_t at, double v) { bef(w->data + at, v); }
static size_t w_put(Writer* w, const unsigned char* src, size_t n, size_t align) { const size_t at = w_alloc(w, n, align); if (n) memcpy(w->data + at, src, n); return at; }
static void w_pointer(Writer* w, size_t at, size_t target)
{
    w_u32(w, at, (uint32_t)target);
    if (w->nrel == w->caprel) {
        w->caprel = w->caprel ? w->caprel * 2 : 4096;
        uint32_t* grown = get(w->c, (size_t)w->caprel, sizeof *grown);
        if (w->nrel) memcpy(grown, w->rel, sizeof *grown * w->nrel);
        w->rel = grown;
    }
    w->rel[w->nrel++] = (uint32_t)at;
}
static int by_u32(const void* a, const void* b) { const uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b; return x < y ? -1 : x > y; }

static size_t write_matrix(Writer* w, const M* m)
{
    const size_t at = w_alloc(w, 0x30, 4);
    for (int row = 0; row < 3; row++) for (int col = 0; col < 4; col++) w_f32(w, at + (size_t)(row * 4 + col) * 4, m->m[col * 4 + row]);
    return at;
}

/* a key as writeDat's `j:w,j:w` */
static void key_of(const Envelope* e, int steps, char* out)
{
    int n = 0;
    for (int i = 0; i < e->n; i++) {
        if (e->share[i] == steps) n += sprintf(out + n, "%s%d:1", i ? "," : "", e->joint[i]);
        else n += sprintf(out + n, "%s%d:0.%d", i ? "," : "", e->joint[i], e->share[i] * 10 / steps);
    }
    out[n] = 0;
}
/* String.localeCompare on those keys: ICU's order of the characters in them is - , : . then the digits */
static int weight_of(char ch) { return ch == 0 ? 0 : ch == '-' ? 1 : ch == ',' ? 2 : ch == ':' ? 3 : ch == '.' ? 4 : 5 + ch - '0'; }
static int locale_compare(const char* a, const char* b)
{
    while (*a && *a == *b) a++, b++;
    return weight_of(*a) - weight_of(*b);
}
typedef struct { Tri t; int dominant; const char* key; int at; } Sorted;
static int by_envelope(const void* a, const void* b)
{
    const Sorted* x = a, *y = b;
    if (x->dominant != y->dominant) return x->dominant - y->dominant;
    const int k = locale_compare(x->key, y->key);
    return k ? k : x->at - y->at;   /* (Array.prototype.sort keeps equals in order) */
}
static int dominant(const Envelope* e)
{
    int best = 0;
    for (int i = 1; i < e->n; i++) if (e->share[i] > e->share[best]) best = i;
    return e->joint[best];
}

typedef struct {
    const Skeleton* k; const Rest* rest; const Mesh* mesh; Material* mats; int nmats; const Clip* clips; int nclips;
} Scene3;

static size_t write_anim_tree(Writer* w, const Scene3* s, const Clip* clip, int j, float* values)
{
    /* a joint's animation node, its children's as its child list (the skeleton's order is depth first already) */
    const size_t anim = w_alloc(w, 0x14, 4);
    if (j >= 0) {
        struct { int type; unsigned char* keys; size_t len; } tracks[6];
        int nt = 0;
        for (int q = 0; q < 6; q++) {
            static const int TYPE[6] = {1, 2, 3, 5, 6, 7};
            for (int f = 0; f < clip->frames; f++) values[f] = clip->values[((size_t)f * s->k->n + j) * 6 + q];
            const double rest = q < 3 ? s->rest[j].rotation[q] : s->rest[j].translation[q - 3], tolerance = 0.002;
            int moves = 0;
            for (int f = 0; f < clip->frames && !moves; f++) moves = !(fabs(values[f] - rest) <= tolerance);
            if (!moves) continue;
            size_t len = 0;
            unsigned char* keys = glb_encode_track(values, clip->frames, tolerance, &len);
            if (!keys) fail(w->c, "Not enough memory to import that model.");
            unsigned char* kept = get(w->c, len, 1);
            memcpy(kept, keys, len);
            free(keys);
            tracks[nt].type = TYPE[q]; tracks[nt].keys = kept; tracks[nt++].len = len;
        }
        if (nt) {
            const size_t aobj = w_alloc(w, 0x10, 4);
            w_f32(w, aobj + 4, clip->frames - 1 > 1 ? clip->frames - 1 : 1);
            size_t previous = 0;
            for (int q = 0; q < nt; q++) {
                const size_t fobj = w_alloc(w, 0x14, 4), data = w_put(w, tracks[q].keys, tracks[q].len, 4);
                w_u32(w, fobj + 4, (uint32_t)tracks[q].len); w->data[fobj + 0x0c] = (unsigned char)tracks[q].type; w_pointer(w, fobj + 0x10, data);
                if (previous) w_pointer(w, previous, fobj); else w_pointer(w, aobj + 8, fobj);
                previous = fobj;
            }
            w_pointer(w, anim + 8, aobj);
        }
    }
    return anim;
}

static size_t write_anim(Writer* w, const Scene3* s, const Clip* clip, float* values)
{
    const int n = s->k->n;
    const size_t root = write_anim_tree(w, s, clip, -1, values), owner = write_anim_tree(w, s, clip, -1, values);
    /* depth first: a node, then its subtree, linked to its parent (child) or elder sibling (next) */
    size_t* at = get(w->c, (size_t)n, sizeof *at), *last = get(w->c, (size_t)n + 1, sizeof *last);
    for (int j = 0; j < n; j++) {   /* (the joints are in depth-first order, so this is the tree's order) */
        const int p = s->k->joints[j].parent;
        at[j] = write_anim_tree(w, s, clip, j, values);
        if (last[p + 1]) w_pointer(w, last[p + 1] + 4, at[j]);
        else w_pointer(w, p >= 0 ? at[p] : owner, at[j]);
        last[p + 1] = at[j];
    }
    w_pointer(w, root, owner);
    return root;
}

static void write_dat(Ctx* c, const Scene3* s, unsigned char** pkx, size_t* size, int* triangles, int* meshes)
{
    Writer w = { c };
    w_alloc(&w, 0x20, 1);
    const Skeleton* k = s->k;
    const Mesh* mesh = s->mesh;
    const size_t root = w_alloc(&w, 0x40, 4), owner = w_alloc(&w, 0x40, 4);
    size_t* offsets = get(c, (size_t)k->n, sizeof *offsets);
    for (int j = 0; j < k->n; j++) offsets[j] = w_alloc(&w, 0x40, 4);
    int any_xlu = 0;
    for (int i = 0; i < s->nmats; i++) any_xlu |= s->mats[i].alpha_mode != ALPHA_OPAQUE;
    static const double ZERO[3] = {0, 0, 0};
#define SET_JOINT(at_, flags_, rot_, tr_) do { w_u32(&w, (at_) + 4, (flags_)); \
        for (int q = 0; q < 3; q++) { w_f32(&w, (at_) + 0x14 + q * 4, (rot_)[q]); w_f32(&w, (at_) + 0x20 + q * 4, 1); w_f32(&w, (at_) + 0x2c + q * 4, (tr_)[q]); } } while (0)
    SET_JOINT(root, 0x10000000u | (any_xlu ? 0x20000000u : 0), ZERO, ZERO);
    SET_JOINT(owner, 0x40186u | (any_xlu ? 0x80000u : 0), ZERO, ZERO);
    w_pointer(&w, root + 8, owner);
    const M id = identity();
    w_pointer(&w, owner + 0x38, write_matrix(&w, &id));
    size_t* last_child = get(c, (size_t)k->n + 1, sizeof *last_child);
    for (int j = 0; j < k->n; j++) {
        SET_JOINT(offsets[j], 0x1u, s->rest[j].rotation, s->rest[j].translation);
        const M inverse = invert(s->rest[j].world);
        w_pointer(&w, offsets[j] + 0x38, write_matrix(&w, &inverse));
        const int p = k->joints[j].parent;
        const size_t parent_at = p >= 0 ? offsets[p] : owner;
        if (!last_child[p + 1]) w_pointer(&w, parent_at + 8, offsets[j]);
        else w_pointer(&w, last_child[p + 1] + 0x0c, offsets[j]);
        last_child[p + 1] = offsets[j];
    }

    size_t* mobjs = get(c, (size_t)s->nmats, sizeof *mobjs), *descs = get(c, (size_t)s->nmats, sizeof *descs);
    for (int i = 0; i < s->nmats; i++) {
        const Material* t = &s->mats[i];
        for (int q = 0; q < i && !descs[i]; q++) {   /* the same image once */
            const Material* o = &s->mats[q];
            if (o->format == t->format && o->width == t->width && o->height == t->height && o->size == t->size && !memcmp(o->data, t->data, t->size < 64 ? t->size : 64)) descs[i] = descs[q];
        }
        if (!descs[i]) {
            const size_t pixels = w_put(&w, t->data, t->size, 32), desc = w_alloc(&w, 0x18, 4);
            w_pointer(&w, desc, pixels); w_u16(&w, desc + 4, (unsigned)t->width); w_u16(&w, desc + 6, (unsigned)t->height); w_u32(&w, desc + 8, (uint32_t)t->format);
            descs[i] = desc;
        }
        const size_t tobj = w_alloc(&w, 0x5c, 4);
        w_u32(&w, tobj + 0x0c, 4);
        for (int q = 0; q < 3; q++) w_f32(&w, tobj + 0x1c + q * 4, 1);
        w_u32(&w, tobj + 0x34, (uint32_t)t->wrap_s); w_u32(&w, tobj + 0x38, (uint32_t)t->wrap_t);
        w.data[tobj + 0x3c] = 1; w.data[tobj + 0x3d] = 1;
        w_u32(&w, tobj + 0x40, t->alpha_mode == ALPHA_OPAQUE ? 0x00040010u : 0x00340010u);
        w_f32(&w, tobj + 0x44, 1); w_u32(&w, tobj + 0x48, 1);
        w_pointer(&w, tobj + 0x4c, descs[i]);
        const size_t colors = w_alloc(&w, 0x14, 4);
        w_u32(&w, colors, 0x808080ffu); w_u32(&w, colors + 4, 0xffffffffu); w_u32(&w, colors + 8, 0x000000ffu); w_f32(&w, colors + 0x0c, 1); w_f32(&w, colors + 0x10, 50);
        const size_t mobj = w_alloc(&w, 0x18, 4);
        w_u32(&w, mobj + 4, t->alpha_mode == ALPHA_OPAQUE ? 0x2015u : 0x2015u | 0x40000000u | (t->alpha_mode == ALPHA_BLEND ? 0x20000000u : 0));
        w_pointer(&w, mobj + 8, tobj); w_pointer(&w, mobj + 0x0c, colors);
        mobjs[i] = mobj;
    }

    /* meshes: a display object a material, its meshes cut by envelopes */
    char (*keys)[48] = get(c, (size_t)mesh->nv, sizeof *keys);
    for (int v = 0; v < mesh->nv; v++) key_of(&mesh->envelopes[v], mesh->steps, keys[v]);
    Sorted* list = get(c, (size_t)mesh->nt, sizeof *list);
    int* vertex_index = get(c, (size_t)mesh->nv, sizeof(int)), *part_of = get(c, (size_t)mesh->nv, sizeof(int));
    int* env_of = get(c, (size_t)mesh->nv, sizeof(int));   /* this part's envelope index of a vertex */
    size_t previous_dobj = 0;
    int part_number = 0;
    for (int i = 0; i < s->nmats; i++) {
        int n = 0;
        for (int t = 0; t < mesh->nt; t++) if (mesh->tris[t].material == s->mats[i].material) {
            list[n].t = mesh->tris[t]; list[n].at = n;
            list[n].dominant = dominant(&mesh->envelopes[mesh->tris[t].v[0]]);
            list[n].key = keys[mesh->tris[t].v[0]];
            n++;
        }
        qsort(list, (size_t)n, sizeof *list, by_envelope);
        size_t previous_pobj = 0, first_pobj = 0;
        for (int from = 0; from < n;) {
            /* cutMeshes: triangles while the part has at most ENVELOPES_PER_MESH envelopes */
            const char* env[ENVELOPES_PER_MESH + 4];
            int env_vertex[ENVELOPES_PER_MESH + 4], nenv = 0, to = from;
            part_number++;
            for (; to < n; to++) {
                const int* tv = list[to].t.v;
                int need = 0;
                for (int q = 0; q < 3; q++) {
                    int seen = 0;
                    for (int e = 0; e < nenv && !seen; e++) seen = !strcmp(env[e], keys[tv[q]]);
                    for (int r = 0; r < q && !seen; r++) seen = !strcmp(keys[tv[r]], keys[tv[q]]);
                    need += !seen;
                }
                if (to > from && (nenv + need > ENVELOPES_PER_MESH || to - from >= TRIANGLES_PER_MESH)) break;
                for (int q = 0; q < 3; q++) {
                    int e = 0;
                    while (e < nenv && strcmp(env[e], keys[tv[q]])) e++;
                    if (e == nenv) { env[nenv] = keys[tv[q]]; env_vertex[nenv++] = tv[q]; }
                    env_of[tv[q]] = e;
                }
            }
            const int nt = to - from;
            const size_t dl_size = ((size_t)(3 + nt * 3 * 7) + 31) / 32 * 32;
            unsigned char* dl = get(c, dl_size, 1), *pos = get(c, (size_t)nt * 9, 4), *nrm = get(c, (size_t)nt * 9, 4), *tex = get(c, (size_t)nt * 6, 4);
            dl[0] = 0x90; be16(dl + 1, (unsigned)nt * 3);
            int nvi = 0;
            size_t o = 3;
            for (int t = from; t < to; t++) for (int q = 0; q < 3; q++) {
                static const int WINDING[3] = {0, 2, 1};
                const int v = list[t].t.v[WINDING[q]];
                if (part_of[v] != part_number) {
                    part_of[v] = part_number;
                    vertex_index[v] = nvi;
                    const Envelope* e = &mesh->envelopes[v];
                    double p[3], d[3];
                    if (e->n == 1 && e->joint[0] >= 0) {
                        const M inv = invert(s->rest[e->joint[0]].world);
                        point(&inv, mesh->positions + (size_t)v * 3, p);
                        direction(&inv, mesh->normals + (size_t)v * 3, d);
                        unit(d);
                    } else { memcpy(p, mesh->positions + (size_t)v * 3, sizeof p); memcpy(d, mesh->normals + (size_t)v * 3, sizeof d); }
                    for (int a = 0; a < 3; a++) { bef(pos + (nvi * 3 + a) * 4, p[a]); bef(nrm + (nvi * 3 + a) * 4, d[a]); }
                    for (int a = 0; a < 2; a++) bef(tex + (nvi * 2 + a) * 4, mesh->uvs[v * 2 + a]);
                    nvi++;
                }
                dl[o] = (unsigned char)(env_of[v] * 3);
                for (int a = 0; a < 3; a++) be16(dl + o + 1 + a * 2, (unsigned)vertex_index[v]);
                o += 7;
            }
            const size_t pos_at = w_put(&w, pos, (size_t)nvi * 12, 32), nrm_at = w_put(&w, nrm, (size_t)nvi * 12, 32);
            const size_t tex_at = w_put(&w, tex, (size_t)nvi * 8, 32), dl_at = w_put(&w, dl, dl_size, 32);
            const size_t attrs = w_alloc(&w, 0x18 * 5, 4);
#define ATTR(i_, name_, kind_, comp_, type_, stride_, base_) do { const size_t a_ = attrs + (i_) * 0x18; \
            w_u32(&w, a_, name_); w_u32(&w, a_ + 4, kind_); w_u32(&w, a_ + 8, comp_); w_u32(&w, a_ + 12, type_); w_u16(&w, a_ + 0x12, stride_); \
            if (base_) w_pointer(&w, a_ + 0x14, base_); } while (0)
            ATTR(0, 0, 1, 0, 4, 0, (size_t)0);
            ATTR(1, 9, 3, 1, 4, 12, pos_at);
            ATTR(2, 10, 3, 0, 4, 12, nrm_at);
            ATTR(3, 13, 3, 1, 4, 8, tex_at);
#undef ATTR
            w_u32(&w, attrs + 4 * 0x18, 0xff);
            size_t envelopes[ENVELOPES_PER_MESH + 4];
            for (int e = 0; e < nenv; e++) {
                const Envelope* v = &mesh->envelopes[env_vertex[e]];
                const size_t at = w_alloc(&w, (size_t)v->n * 8 + 8, 4);
                for (int q = 0; q < v->n; q++) {
                    w_pointer(&w, at + q * 8, v->joint[q] >= 0 ? offsets[v->joint[q]] : owner);
                    w_f32(&w, at + q * 8 + 4, (double)v->share[q] / mesh->steps);
                }
                envelopes[e] = at;
            }
            const size_t env_list = w_alloc(&w, (size_t)nenv * 4 + 4, 4);
            for (int e = 0; e < nenv; e++) w_pointer(&w, env_list + e * 4, envelopes[e]);
            const size_t pobj = w_alloc(&w, 0x18, 4);
            w_pointer(&w, pobj + 8, attrs);
            w_u16(&w, pobj + 0x0c, 0x2000 | 0x0002 | (s->mats[i].double_sided ? 0 : 0x8000));
            w_u16(&w, pobj + 0x0e, (unsigned)(dl_size / 32));
            w_pointer(&w, pobj + 0x10, dl_at); w_pointer(&w, pobj + 0x14, env_list);
            if (previous_pobj) w_pointer(&w, previous_pobj + 4, pobj); else first_pobj = pobj;
            previous_pobj = pobj;
            *triangles += nt; (*meshes)++;
            from = to;
        }
        const size_t dobj = w_alloc(&w, 0x10, 4);
        w_pointer(&w, dobj + 8, mobjs[i]); w_pointer(&w, dobj + 0x0c, first_pobj);
        if (previous_dobj) w_pointer(&w, previous_dobj + 4, dobj); else w_pointer(&w, owner + 0x10, dobj);
        previous_dobj = dobj;
    }

    size_t* clip_roots = get(c, (size_t)s->nclips, sizeof *clip_roots);
    int most = 1;
    for (int i = 0; i < s->nclips; i++) if (s->clips[i].frames > most) most = s->clips[i].frames;
    float* values = get(c, (size_t)most, sizeof(float));
    for (int i = 0; i < s->nclips; i++) clip_roots[i] = write_anim(&w, s, &s->clips[i], values);

    const size_t set = w_alloc(&w, 0x10, 4);
    w_pointer(&w, set, root);
    if (s->nclips) {
        const size_t roots = w_alloc(&w, (size_t)s->nclips * 4 + 4, 4);
        for (int i = 0; i < s->nclips; i++) w_pointer(&w, roots + i * 4, clip_roots[i]);
        w_pointer(&w, set + 4, roots);
    }
    const size_t sets = w_alloc(&w, 8, 4);
    w_pointer(&w, sets, set);
    const size_t scene = w_alloc(&w, 0x10, 4);
    w_pointer(&w, scene, sets);

    /* the file: header, data, relocations, the one root and its name */
    const size_t ndata = (w.size + 3) / 4 * 4;
    qsort(w.rel, (size_t)w.nrel, sizeof *w.rel, by_u32);
    int nrel = 0;
    for (int i = 0; i < w.nrel; i++) if (!nrel || w.rel[nrel - 1] != w.rel[i]) w.rel[nrel++] = w.rel[i];
    static const char NAME[] = "scene_data";
    const size_t file = 0x20 + ndata + (size_t)nrel * 4 + 8 + sizeof NAME;
    if (PKX_HEADER + file >= GLB_MAX_PKX) fail(c, "The converted model is over %u MB, more than the game reads. Use smaller textures, fewer triangles or shorter animations.", GLB_MAX_PKX >> 20);
    unsigned char* out = calloc(1, PKX_HEADER + file);
    if (!out) fail(c, "Not enough memory to import that model.");
    be32(out, (uint32_t)file);
    unsigned char* h = out + PKX_HEADER;
    be32(h, (uint32_t)file); be32(h + 4, (uint32_t)ndata); be32(h + 8, (uint32_t)nrel); be32(h + 12, 1);
    memcpy(h + 0x20, w.data, w.size);
    for (int i = 0; i < nrel; i++) be32(h + 0x20 + ndata + i * 4, w.rel[i]);
    be32(h + 0x20 + ndata + nrel * 4, (uint32_t)scene);
    memcpy(h + 0x20 + ndata + nrel * 4 + 8, NAME, sizeof NAME);
    *pkx = out; *size = PKX_HEADER + file;
#undef SET_JOINT
}

/* ------------------------------------------------------------------ all of it */

static void convert(Ctx* c, const unsigned char* file, size_t n, const GlbOptions* opt, GlbModel* out)
{
    const Gltf g = read_glb(c, file, n);
    if (!jlen(jo(g.json, "meshes"))) fail(c, "That model has no meshes.");
    if (jlen(jo(g.json, "skins")) > 1) warn(c, "That model has more than one skin; each joint keeps the first one's rest pose.");
    Scene s = {0};
    scene_nodes(c, &g, &s);
    const Node* nodes = read_nodes(c, &s);
    worlds_of(c, &s, nodes, NULL, s.world);
    Skeleton k = {0};
    read_joints(c, &g, &s, &k);
    const Fold f = { opt->still, opt->nstill, &k };
    Mesh mesh = {0};
    read_meshes(c, &g, &s, &k, &f, opt->steps, opt->per_vertex, &mesh);
    if (!mesh.nt) fail(c, "That model has no triangles to draw.");
    double lo = INFINITY, hi = -INFINITY;
    for (int v = 0; v < mesh.nv; v++) { lo = fmin(lo, mesh.positions[v * 3 + 1]); hi = fmax(hi, mesh.positions[v * 3 + 1]); }
    const double height = hi - lo != 0 ? hi - lo : 1;
    const int metres = height >= 0.3 && height <= 3.5;
    const double scale = metres ? 10 : 16 / height;
    if (!metres) warn(c, "The model is %.3g units tall, too tall or short to be in metres, so it's made Wes's height.", height);
    for (int i = 0; i < mesh.nv * 3; i++) mesh.positions[i] *= scale;
    M* w = get(c, (size_t)k.n, sizeof(M));
    Rest* rest = get(c, (size_t)k.n, sizeof *rest);
    joint_locals(&k, s.world, scale, w, rest);
    Material* mats = get(c, (size_t)mesh.nt < 1024 ? (size_t)mesh.nt : 1024, sizeof *mats);
    int nmats = 0;
    for (int t = 0, last = -2; t < mesh.nt; t++) {
        const int m = mesh.tris[t].material;
        if (m == last) continue;
        last = m;
        int i = 0;
        while (i < nmats && mats[i].material != m) i++;
        if (i < nmats) continue;
        if (nmats == 256) fail(c, "That model has more than 256 materials.");
        mats[nmats++].material = m;
    }
    read_materials(c, &g, mats, nmats);
    Clip* clips = NULL;
    const int nclips = k.n ? read_animations(c, &g, &s, nodes, &k, scale, &clips) : 0;
    if (!k.n) warn(c, "The model has no skeleton, so it can't move. Rig it (Mixamo does this for free), then import it again.");
    const Scene3 all = { &k, rest, &mesh, mats, nmats, clips, nclips };
    GlbClip* names = nclips ? calloc((size_t)nclips, sizeof *names) : NULL;
    if (nclips && !names) fail(c, "Not enough memory to import that model.");
    for (int i = 0; i < nclips; i++) { memcpy(names[i].name, clips[i].name, sizeof names[i].name); names[i].frames = clips[i].frames; }
    out->clips = names;
    out->nclips = nclips;
    write_dat(c, &all, &out->pkx, &out->size, &out->triangles, &out->meshes);
    out->vertices = mesh.nv;
    out->joints = k.n;
    out->height = height * scale;
    memcpy(out->warnings, c->warnings, sizeof out->warnings);
}

int glb_convert(const unsigned char* glb, size_t n, const GlbOptions* opt, GlbModel* out, char* why, size_t ws)
{
    static const GlbOptions PLAIN = { NULL, 0, 10, 3 };
    Ctx* c = calloc(1, sizeof *c);
    memset(out, 0, sizeof *out);
    if (why && ws) why[0] = 0;
    if (!c) { if (why) snprintf(why, ws, "out of memory"); return 0; }
    c->why = why; c->ws = ws;
    if (!opt) opt = &PLAIN;
    int ok = 0;
    if (!setjmp(c->out)) {
        if (opt->steps < 1 || opt->steps > 10 || 10 % opt->steps || opt->per_vertex < 1 || opt->per_vertex > 3) fail(c, "bad weights");
        convert(c, glb, n, opt, out);
        ok = 1;
    }
    for (Block* b = c->blocks; b;) { Block* next = b->next; free(b); b = next; }
    free(c);
    if (!ok) glb_model_free(out);
    return ok;
}

void glb_model_free(GlbModel* m)
{
    free(m->pkx);
    free(m->clips);
    memset(m, 0, sizeof *m);
}
