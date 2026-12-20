/* trtext.h: the texts the port adds inside the games (Custom Start's starter choice, the hero picker, Remember Moves,
 * the Move Deleter's lines, the pause menu's SETTINGS and QUIT, the Game Corner's lines, co-op's and online's notes)
 * through the menu language (i18n.c: ORRE_DIR/lang/<file>, COLO_UI_LANGUAGE), as the launcher's and the in-game
 * Settings screen's. Switch only: the files that use it include it under __SWITCH__ and keep the English on a PC.
 *
 *   TR("text")      the translation of a text, or the text
 *   TRF("fmt %d")   the translation of a printf format whose conversions match the English, or the format
 *   tr_msg("{07:01}TEXT")   TR for a game message: leading control codes ({XX} or {XX:YY}, a row's spacing) are kept
 *                   out of the key, so the file's line is "TEXT => ..."; the result stays valid for good
 *   tr_char(&s)     the next character of UTF-8 text (1 to 3 bytes) as the game's 16-bit code, s moved past it: the
 *                   game's fonts have Latin-1 (ä ö ü ß é ...), which the translations use
 *
 * The keys are listed in template.txt's "In-game texts" section by launcher/i18n-template.js (ingameTexts), which
 * reads the same files; launcher/test/i18n-ingame-test.sh checks that every language file has them. */
#ifndef COLO_TRTEXT_H
#define COLO_TRTEXT_H
#include "i18n.h"
#include <stdlib.h>
#include <string.h>

#define TR(s) i18n_tr(s)
#define TRF(s) i18n_trf(s)

static inline unsigned tr_char(const char** s)
{
    const unsigned char* c = (const unsigned char*)*s;
    unsigned u = *c++;
    if ((u & 0xE0) == 0xC0 && (c[0] & 0xC0) == 0x80) u = (u & 0x1F) << 6 | (c[0] & 0x3F), c += 1;
    else if ((u & 0xF0) == 0xE0 && (c[0] & 0xC0) == 0x80 && (c[1] & 0xC0) == 0x80)
        u = (u & 0x0F) << 12 | (c[0] & 0x3F) << 6 | (c[1] & 0x3F), c += 2;
    *s = (const char*)c;
    return u & 0xFFFF;
}

/* the length of the control codes a message starts with: {XX} or {XX:YY}, any number of them */
static inline size_t tr_msg_lead(const char* s)
{
    size_t n = 0;
    for (;;) {
        if (s[n] != '{' || !s[n + 1] || !s[n + 2]) return n;
        if (s[n + 3] == '}') n += 4;
        else if (s[n + 3] == ':' && s[n + 4] && s[n + 5] && s[n + 6] == '}') n += 7;
        else return n;
    }
}

static inline const char* tr_msg(const char* text)
{
    const size_t lead = tr_msg_lead(text);
    if (!lead) return TR(text);
    const char* t = TR(text + lead);
    if (t == text + lead) return text;
    /* the controls put back before the translation; made once for each text (a few dozen at most), kept for good,
     * as the callers measure a text and then write it */
    enum { KEPT = 64 };
    static struct { char* from; char* to; } kept[KEPT];
    static int n;
    for (int i = 0; i < n; i++)
        if (!strcmp(kept[i].from, text)) return kept[i].to;
    const size_t a = strlen(text) + 1, b = lead + strlen(t) + 1;
    char* m = (char*)malloc(a + b);
    if (!m || n == KEPT) { free(m); return text; }
    memcpy(m, text, a);
    memcpy(m + a, text, lead);
    memcpy(m + a + lead, t, b - lead);
    kept[n].from = m;
    kept[n].to = m + a;
    return kept[n++].to;
}

#endif
