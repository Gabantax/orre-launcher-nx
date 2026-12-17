/* shadowtrade_json.h */
#include "shadowtrade_json.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void* xmalloc(size_t n) { void* p = malloc(n ? n : 1); if (!p) abort(); return p; }
static char* xdup(const char* s) { const size_t n = strlen(s); char* p = xmalloc(n + 1); memcpy(p, s, n + 1); return p; }
static Json* make(JType t) { Json* j = xmalloc(sizeof *j); memset(j, 0, sizeof *j); j->type = t; return j; }

Json* j_null(void) { return make(J_NULL); }
Json* j_bool(int b) { Json* j = make(J_BOOL); j->num = b ? 1 : 0; return j; }
Json* j_num(double d) { Json* j = make(J_NUM); j->num = d; return j; }
Json* j_str(const char* s) { Json* j = make(J_STR); j->str = xdup(s ? s : ""); return j; }
Json* j_arr(void) { return make(J_ARR); }
Json* j_obj(void) { return make(J_OBJ); }

void j_free(Json* j)
{
    if (!j) return;
    free(j->str);
    for (int i = 0; i < j->n; i++) { j_free(j->v[i]); if (j->k) free(j->k[i]); }
    free(j->v); free(j->k); free(j);
}

Json* j_clone(const Json* j)
{
    if (!j) return NULL;
    Json* c = make(j->type);
    c->num = j->num;
    if (j->str) c->str = xdup(j->str);
    for (int i = 0; i < j->n; i++) {
        if (j->type == J_OBJ) j_set(c, j->k[i], j_clone(j->v[i])); else j_push(c, j_clone(j->v[i]));
    }
    return c;
}

static void grow(Json* j)
{
    if (j->n < j->cap) return;
    j->cap = j->cap ? j->cap * 2 : 4;
    j->v = realloc(j->v, sizeof *j->v * (size_t)j->cap);
    if (j->type == J_OBJ) j->k = realloc(j->k, sizeof *j->k * (size_t)j->cap);
    if (!j->v || (j->type == J_OBJ && !j->k)) abort();
}

static int index_of(const Json* o, const char* key)
{
    for (int i = 0; o && o->type == J_OBJ && i < o->n; i++) if (!strcmp(o->k[i], key)) return i;
    return -1;
}

void j_set(Json* o, const char* key, Json* value)
{
    const int i = index_of(o, key);
    if (!value) {
        if (i < 0) return;
        j_free(o->v[i]); free(o->k[i]);
        memmove(o->v + i, o->v + i + 1, sizeof *o->v * (size_t)(o->n - i - 1));
        memmove(o->k + i, o->k + i + 1, sizeof *o->k * (size_t)(o->n - i - 1));
        o->n--;
        return;
    }
    if (i >= 0) { j_free(o->v[i]); o->v[i] = value; return; }
    grow(o);
    o->v[o->n] = value; o->k[o->n] = xdup(key); o->n++;
}

Json* j_get(const Json* o, const char* key) { const int i = index_of(o, key); return i < 0 ? NULL : o->v[i]; }
void j_push(Json* a, Json* value) { grow(a); a->v[a->n++] = value; }
void j_unshift(Json* a, Json* value) { grow(a); memmove(a->v + 1, a->v, sizeof *a->v * (size_t)a->n); a->v[0] = value; a->n++; }
void j_truncate(Json* a, int n) { while (a->n > n) j_free(a->v[--a->n]); }

const char* j_text(const Json* o, const char* key, const char* fallback) { const Json* v = j_get(o, key); return v && v->type == J_STR ? v->str : fallback; }
double j_number(const Json* o, const char* key, double fallback) { const Json* v = j_get(o, key); return v && v->type == J_NUM ? v->num : fallback; }
int j_truthy(const Json* o, const char* key)
{
    const Json* v = j_get(o, key);
    if (!v) return 0;
    switch (v->type) {
    case J_NULL: return 0;
    case J_BOOL: case J_NUM: return v->num != 0 && !isnan(v->num);
    case J_STR: return v->str[0] != 0;
    default: return 1;
    }
}

/* ---- parse */
typedef struct { const char* p; char why[96]; } Parser;

static void skip(Parser* s) { while (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r') s->p++; }
static int fail(Parser* s, const char* why) { if (!s->why[0]) snprintf(s->why, sizeof s->why, "%s", why); return 0; }

static void put_utf8(char** out, size_t* n, size_t* cap, uint32_t c)
{
    if (*n + 5 > *cap) { *cap = *cap * 2 + 8; *out = realloc(*out, *cap); if (!*out) abort(); }
    char* o = *out + *n;
    if (c < 0x80) { *o = (char)c; *n += 1; }
    else if (c < 0x800) { o[0] = (char)(0xc0 | c >> 6); o[1] = (char)(0x80 | (c & 0x3f)); *n += 2; }
    else if (c < 0x10000) { o[0] = (char)(0xe0 | c >> 12); o[1] = (char)(0x80 | ((c >> 6) & 0x3f)); o[2] = (char)(0x80 | (c & 0x3f)); *n += 3; }
    else { o[0] = (char)(0xf0 | c >> 18); o[1] = (char)(0x80 | ((c >> 12) & 0x3f)); o[2] = (char)(0x80 | ((c >> 6) & 0x3f)); o[3] = (char)(0x80 | (c & 0x3f)); *n += 4; }
}

static int hex4(const char* p, uint32_t* v)
{
    *v = 0;
    for (int i = 0; i < 4; i++) {
        const char c = p[i];
        *v <<= 4;
        if (c >= '0' && c <= '9') *v |= (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') *v |= (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') *v |= (uint32_t)(c - 'A' + 10);
        else return 0;
    }
    return 1;
}

static char* parse_string(Parser* s)
{
    char* out = NULL; size_t n = 0, cap = 0;
    s->p++;   /* the opening quote */
    for (;;) {
        const unsigned char c = (unsigned char)*s->p;
        if (!c) { free(out); fail(s, "unterminated string"); return NULL; }
        if (c == '"') { s->p++; break; }
        if (c < 0x20) { free(out); fail(s, "control character in string"); return NULL; }
        if (c != '\\') {   /* a byte of the text as it is (UTF-8 passes through) */
            if (n + 2 > cap) { cap = cap * 2 + 8; out = realloc(out, cap); if (!out) abort(); }
            out[n++] = (char)c; s->p++; continue;
        }
        s->p++;
        const char e = *s->p++;
        switch (e) {
        case '"': put_utf8(&out, &n, &cap, '"'); break;
        case '\\': put_utf8(&out, &n, &cap, '\\'); break;
        case '/': put_utf8(&out, &n, &cap, '/'); break;
        case 'b': put_utf8(&out, &n, &cap, '\b'); break;
        case 'f': put_utf8(&out, &n, &cap, '\f'); break;
        case 'n': put_utf8(&out, &n, &cap, '\n'); break;
        case 'r': put_utf8(&out, &n, &cap, '\r'); break;
        case 't': put_utf8(&out, &n, &cap, '\t'); break;
        case 'u': {
            uint32_t u;
            if (!hex4(s->p, &u)) { free(out); fail(s, "bad \\u escape"); return NULL; }
            s->p += 4;
            if (u >= 0xd800 && u < 0xdc00 && s->p[0] == '\\' && s->p[1] == 'u') {
                uint32_t low;
                if (hex4(s->p + 2, &low) && low >= 0xdc00 && low < 0xe000) { u = 0x10000 + ((u - 0xd800) << 10) + (low - 0xdc00); s->p += 6; }
            }
            put_utf8(&out, &n, &cap, u);   /* (a lone surrogate stays as its 3 bytes, which j_dump writes as \udXXX again) */
            break;
        }
        default: free(out); fail(s, "bad escape"); return NULL;
        }
    }
    if (n + 1 > cap) { cap = n + 1; out = realloc(out, cap); }
    if (!out) out = xmalloc(1);
    out[n] = 0;
    return out;
}

static Json* parse_value(Parser* s, int depth)
{
    skip(s);
    if (depth > 64) { fail(s, "too deep"); return NULL; }
    const char c = *s->p;
    if (c == '{') {
        s->p++;
        Json* o = j_obj();
        skip(s);
        if (*s->p == '}') { s->p++; return o; }
        for (;;) {
            skip(s);
            if (*s->p != '"') { j_free(o); fail(s, "expected a key"); return NULL; }
            char* key = parse_string(s);
            if (!key) { j_free(o); return NULL; }
            skip(s);
            if (*s->p++ != ':') { free(key); j_free(o); fail(s, "expected :"); return NULL; }
            Json* v = parse_value(s, depth + 1);
            if (!v) { free(key); j_free(o); return NULL; }
            j_set(o, key, v);
            free(key);
            skip(s);
            if (*s->p == ',') { s->p++; continue; }
            if (*s->p == '}') { s->p++; return o; }
            j_free(o); fail(s, "expected , or }"); return NULL;
        }
    }
    if (c == '[') {
        s->p++;
        Json* a = j_arr();
        skip(s);
        if (*s->p == ']') { s->p++; return a; }
        for (;;) {
            Json* v = parse_value(s, depth + 1);
            if (!v) { j_free(a); return NULL; }
            j_push(a, v);
            skip(s);
            if (*s->p == ',') { s->p++; continue; }
            if (*s->p == ']') { s->p++; return a; }
            j_free(a); fail(s, "expected , or ]"); return NULL;
        }
    }
    if (c == '"') { char* t = parse_string(s); if (!t) return NULL; Json* j = make(J_STR); j->str = t; return j; }
    if (!strncmp(s->p, "true", 4)) { s->p += 4; return j_bool(1); }
    if (!strncmp(s->p, "false", 5)) { s->p += 5; return j_bool(0); }
    if (!strncmp(s->p, "null", 4)) { s->p += 4; return j_null(); }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char* end;
        const double d = strtod(s->p, &end);
        if (end == s->p) { fail(s, "bad number"); return NULL; }
        s->p = end;
        return j_num(d);
    }
    fail(s, "unexpected character");
    return NULL;
}

Json* j_parse(const char* text, char* why, size_t why_n)
{
    Parser s = { text, { 0 } };
    Json* j = parse_value(&s, 0);
    if (j) { skip(&s); if (*s.p) { j_free(j); j = NULL; fail(&s, "text after the value"); } }
    if (!j && why && why_n) snprintf(why, why_n, "%s", s.why);
    return j;
}

/* ---- dump */
typedef struct { char* b; size_t n, cap; } Out;
static void cat(Out* o, const char* s, size_t n)
{
    if (o->n + n + 1 > o->cap) { o->cap = (o->n + n + 1) * 2; o->b = realloc(o->b, o->cap); if (!o->b) abort(); }
    memcpy(o->b + o->n, s, n); o->n += n; o->b[o->n] = 0;
}
static void cats(Out* o, const char* s) { cat(o, s, strlen(s)); }

static void dump_string(Out* o, const char* s)
{
    cat(o, "\"", 1);
    for (const unsigned char* p = (const unsigned char*)s; *p; p++) {
        char t[8];
        if (*p == '"') cats(o, "\\\"");
        else if (*p == '\\') cats(o, "\\\\");
        else if (*p == '\b') cats(o, "\\b");
        else if (*p == '\f') cats(o, "\\f");
        else if (*p == '\n') cats(o, "\\n");
        else if (*p == '\r') cats(o, "\\r");
        else if (*p == '\t') cats(o, "\\t");
        else if (*p < 0x20) { snprintf(t, sizeof t, "\\u%04x", *p); cats(o, t); }
        else if (p[0] == 0xed && p[1] >= 0xa0 && p[1] <= 0xbf && p[2]) {   /* a lone surrogate (WTF-8): JSON.stringify writes it escaped */
            snprintf(t, sizeof t, "\\u%04x", 0xd000u | ((p[1] & 0x3fu) << 6) | (p[2] & 0x3fu));
            cats(o, t); p += 2;
        } else cat(o, (const char*)p, 1);
    }
    cat(o, "\"", 1);
}

static int by_key(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }

static void dump(Out* o, const Json* j, int indent, int level)
{
    char t[40];
    const int pretty = indent > 0;
    switch (j->type) {
    case J_NULL: cats(o, "null"); break;
    case J_BOOL: cats(o, j->num ? "true" : "false"); break;
    case J_NUM:
        if (j->num == floor(j->num) && fabs(j->num) < 1e21) snprintf(t, sizeof t, "%.0f", j->num); else snprintf(t, sizeof t, "%.17g", j->num);
        cats(o, t); break;
    case J_STR: dump_string(o, j->str); break;
    case J_ARR:
        if (!j->n) { cats(o, "[]"); break; }
        cats(o, "[");
        for (int i = 0; i < j->n; i++) {
            if (i) cats(o, ",");
            if (pretty) { cats(o, "\n"); for (int k = 0; k < (level + 1) * indent; k++) cats(o, " "); }
            dump(o, j->v[i], indent, level + 1);
        }
        if (pretty) { cats(o, "\n"); for (int k = 0; k < level * indent; k++) cats(o, " "); }
        cats(o, "]");
        break;
    case J_OBJ: {
        if (!j->n) { cats(o, "{}"); break; }
        int* order = xmalloc(sizeof *order * (size_t)j->n);
        for (int i = 0; i < j->n; i++) order[i] = i;
        if (pretty) {   /* sorted by key (insertion sort: a handful of keys) */
            for (int i = 1; i < j->n; i++) { const int x = order[i]; int k = i; while (k > 0 && by_key(&j->k[order[k - 1]], &j->k[x]) > 0) { order[k] = order[k - 1]; k--; } order[k] = x; }
        }
        cats(o, "{");
        for (int i = 0; i < j->n; i++) {
            if (i) cats(o, ",");
            if (pretty) { cats(o, "\n"); for (int k = 0; k < (level + 1) * indent; k++) cats(o, " "); }
            dump_string(o, j->k[order[i]]);
            cats(o, pretty ? ": " : ":");
            dump(o, j->v[order[i]], indent, level + 1);
        }
        if (pretty) { cats(o, "\n"); for (int k = 0; k < level * indent; k++) cats(o, " "); }
        cats(o, "}");
        free(order);
        break;
    }
    }
}

char* j_dump(const Json* j, int indent)
{
    Out o = { NULL, 0, 0 };
    cats(&o, "");
    dump(&o, j, indent, 0);
    return o.b;
}

/* ---- base64 */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

char* b64_encode(const uint8_t* d, size_t n)
{
    char* out = xmalloc((n + 2) / 3 * 4 + 1);
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t)d[i] << 16 | (i + 1 < n ? (uint32_t)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0u);
        out[o++] = B64[v >> 18]; out[o++] = B64[(v >> 12) & 63];
        out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? B64[v & 63] : '=';
    }
    out[o] = 0;
    return out;
}

uint8_t* b64_decode(const char* text, size_t* n)
{
    uint8_t* out = xmalloc(strlen(text) / 4 * 3 + 3);
    size_t o = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (const char* p = text; *p && *p != '='; p++) {
        int v;
        if (*p >= 'A' && *p <= 'Z') v = *p - 'A';
        else if (*p >= 'a' && *p <= 'z') v = *p - 'a' + 26;
        else if (*p >= '0' && *p <= '9') v = *p - '0' + 52;
        else if (*p == '+' || *p == '-') v = 62;
        else if (*p == '/' || *p == '_') v = 63;
        else continue;
        acc = acc << 6 | (uint32_t)v; bits += 6;
        if (bits >= 8) { bits -= 8; out[o++] = (uint8_t)(acc >> bits); acc &= (1u << bits) - 1; }
    }
    *n = o;
    return out;
}
