/* i18n.h: the menu language file, read and looked up. Plain C with nothing of the port's in it, so that the games, the
 * launcher (launcher/src/host/ui/uilang.c includes this file) and the test (launcher/test/i18n-test.sh) build it. */
#include "i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *key, *val; int line, format_ok; } Entry;
/* a loaded file; the ones before stay allocated (next): a caller may still hold one of their strings */
typedef struct Table { struct Table* next; char* text; Entry* e; int n; } Table;

static Table* tables;   /* the one in use first */
static int loaded;

/* ---------------------------------------------------------------- printf conversions */

/* The arguments `s` takes, as text ("d;.*s;"): 0 when it holds a % that is not a safe conversion (%n, %1$d, a lone %).
 * `plain` is set when a conversion with no space flag is there: the English text is then a format, not "50% of". */
static int signature(const char* s, char* out, size_t cap, int* plain)
{
    size_t o = 0;
    if (plain) *plain = 0;
    while ((s = strchr(s, '%')) != NULL) {
        s++;
        if (*s == '%') { s++; continue; }
        int space = 0, precision = -1;
        for (; *s && strchr("-+ #0", *s); s++) space |= *s == ' ';
        if (*s == '*') { if (o + 2 >= cap) return 0; out[o++] = '*'; s++; }
        else { int k = 0; while (*s >= '0' && *s <= '9') s++, k++; if (k > 3) return 0; }
        if (*s == '.') {
            s++;
            if (*s == '*') { if (o + 2 >= cap) return 0; out[o++] = '.'; out[o++] = '*'; s++; }
            else { int k = 0; precision = 0; while (*s >= '0' && *s <= '9') precision = precision * 10 + (*s++ - '0'), k++; if (k > 3) return 0; }
        }
        const char* len = s;
        if (*s == 'h' || *s == 'l') s += s[1] == *s ? 2 : 1;
        else if (*s && strchr("jztL", *s)) s++;
        const size_t nl = (size_t)(s - len);
        if (!*s || !strchr("diouxXeEfFgGaAcsp", *s)) return 0;
        if (o + nl + 8 >= cap) return 0;
        memcpy(out + o, len, nl); o += nl;
        out[o++] = *s == 'i' ? 'd' : *s;
        /* a %s's precision says how much of the string is read (it may have no end): it must stay. %.0s reads nothing. */
        if (*s == 's' && precision > 0) o += (size_t)snprintf(out + o, cap - o, "%d", precision);
        out[o++] = ';';
        if (plain && !space) *plain = 1;
        s++;
    }
    out[o] = 0;
    return 1;
}

/* ---------------------------------------------------------------- the file */

static int utf8_ok(const unsigned char* s)
{
    while (*s) {
        unsigned c = *s++, min;
        int more;
        if (c < 0x80) { if (c < 0x20 && c != '\t') return 0; continue; }
        if ((c & 0xE0) == 0xC0) more = 1, c &= 31, min = 0x80;
        else if ((c & 0xF0) == 0xE0) more = 2, c &= 15, min = 0x800;
        else if ((c & 0xF8) == 0xF0) more = 3, c &= 7, min = 0x10000;
        else return 0;
        while (more--) { if ((*s & 0xC0) != 0x80) return 0; c = c << 6 | (*s++ & 63); }
        if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return 0;
    }
    return 1;
}

/* one side of the "=>": its end spaces trimmed, then its escapes taken (in place) */
static char* side(char* s, char* end)
{
    while (s < end && (*s == ' ' || *s == '\t')) s++;
    while (end > s && (end[-1] == ' ' || end[-1] == '\t')) end--;
    char* o = s;
    for (const char* p = s; p < end; p++) {
        if (*p == '\\' && p + 1 < end) {
            p++;
            if (*p == 'n') *o++ = '\n';
            else if (*p == 's') *o++ = ' ';
            else if (*p == '\\' || *p == '#' || *p == '>') *o++ = *p;
            else *o++ = '\\', *o++ = *p;
        } else *o++ = *p;
    }
    *o = 0;
    return s;
}

static int by_key(const void* a, const void* b)
{
    const Entry *x = a, *y = b;
    const int c = strcmp(x->key, y->key);
    return c ? c : x->line - y->line;
}

/* text: the file's n bytes with a 0 after them, taken over */
static I18nStats parse(Table* t, char* text, size_t n)
{
    I18nStats st = {0, 0, 0};
    t->text = text;
    t->e = malloc(sizeof *t->e * I18N_MAX_ENTRIES);
    if (!t->e) return st;
    char *p = text, *end = text + n;
    if (n >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    for (int line = 1; p < end; line++) {
        char* nl = memchr(p, '\n', (size_t)(end - p));
        char* stop = nl ? nl : end;
        char* s = p;
        p = stop + 1;
        if (stop > s && stop[-1] == '\r') stop--;
        *stop = 0;
        while (*s == ' ' || *s == '\t') s++;
        if (s >= stop && strlen(s) == 0) continue;
        if (*s == '#') continue;
        /* (strlen short of the line: a 0 byte in it) */
        if (stop - s >= I18N_MAX_LINE || (size_t)(stop - s) != strlen(s) || !utf8_ok((unsigned char*)s)) { st.bad_lines++; continue; }
        char* arrow = strstr(s, "=>");
        if (!arrow) { st.bad_lines++; continue; }
        const char* key = side(s, arrow);
        const char* val = side(arrow + 2, stop);
        if (!*key) { st.bad_lines++; continue; }
        if (!*val) continue;   /* (a line of the template left as it was) */
        char a[64], b[64];
        int plain, vplain;
        const int ka = signature(key, a, sizeof a, &plain), va = signature(val, b, sizeof b, &vplain);
        const int same = ka && va && !strcmp(a, b);
        /* a format whose arguments differ is dropped; so is a %n, in any text */
        if ((ka && plain && !same) || strstr(val, "%n")) { st.rejected++; continue; }
        if (t->n == I18N_MAX_ENTRIES) { st.bad_lines++; continue; }
        t->e[t->n++] = (Entry){key, val, line, same};
    }
    qsort(t->e, (size_t)t->n, sizeof *t->e, by_key);
    int out = 0;   /* a text given twice: the later line */
    for (int i = 0; i < t->n; i++)
        if (i + 1 == t->n || strcmp(t->e[i].key, t->e[i + 1].key)) t->e[out++] = t->e[i];
    t->n = st.entries = out;
    return st;
}

I18nStats i18n_load(const char* path)
{
    I18nStats st = {0, 0, 0};
    loaded = 1;
    Table* t = calloc(1, sizeof *t);
    if (!t) return st;
    FILE* f = path && *path ? fopen(path, "rb") : NULL;
    if (f) {
        char* text = malloc(I18N_MAX_FILE + 2);
        const size_t n = text ? fread(text, 1, I18N_MAX_FILE + 1, f) : 0;
        if (text && !ferror(f) && n <= I18N_MAX_FILE) {
            text[n] = 0;
            st = parse(t, text, n);
        } else {
            free(text);
            fprintf(stderr, "i18n: %s: too large or unreadable, English\n", path);
        }
        fclose(f);
        if (st.bad_lines || st.rejected)
            fprintf(stderr, "i18n: %s: %d texts, %d lines not understood, %d rejected (%% differs from the English)\n",
                    path, st.entries, st.bad_lines, st.rejected);
    } else if (path && *path) {
        fprintf(stderr, "i18n: %s can't be opened, English\n", path);
    }
    t->next = tables;
    tables = t;
    return st;
}

/* The file loaded when nobody chose one: the menu language's (COLO_UI_LANGUAGE), but inside a game the game's language
 * (gamelang.c, which only the games link: the games' own screens follow the game's text, not the launcher's) */
extern const char* colo_game_language_file(void) __attribute__((weak));
static const char* default_file(void) { return colo_game_language_file ? colo_game_language_file() : getenv("COLO_UI_LANGUAGE"); }

static const Entry* find(const char* key)
{
    if (!loaded) i18n_load(default_file());
    if (!key || !tables) return NULL;
    int lo = 0, hi = tables->n;
    while (lo < hi) {
        const int mid = (lo + hi) / 2, c = strcmp(key, tables->e[mid].key);
        if (!c) return &tables->e[mid];
        if (c < 0) hi = mid; else lo = mid + 1;
    }
    return NULL;
}

const char* i18n_tr(const char* text)
{
    const Entry* e = find(text);
    return e ? e->val : text;
}

const char* i18n_trf(const char* format)
{
    const Entry* e = find(format);
    return e && e->format_ok ? e->val : format;
}

static int by_int(const void* a, const void* b) { return *(const int*)a - *(const int*)b; }

int i18n_codepoints(int* out, int max)
{
    if (!loaded) i18n_load(default_file());
    int n = 0;
    for (int i = 0; tables && i < tables->n; i++)
        for (const unsigned char* s = (const unsigned char*)tables->e[i].val; *s;) {   /* (valid UTF-8: parse checked) */
            int c = *s++;
            const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            if (more) c &= 0x3F >> more;
            for (int k = 0; k < more && (*s & 0xC0) == 0x80; k++) c = c << 6 | (*s++ & 63);
            if (c < 256) continue;
            int at = 0;
            while (at < n && out[at] != c) at++;
            if (at == n && n < max) out[n++] = c;
        }
    qsort(out, (size_t)n, sizeof *out, by_int);
    return n;
}
