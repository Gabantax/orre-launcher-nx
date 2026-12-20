/* Pokémon, move, item, ability and nature names in the menu's language, from a Colosseum language pack the player already
 * has on the SD card (<Colosseum folder>/languages/<code>/text.txt, the launcher's language download). Nothing is shipped:
 * without that pack the names stay the disc's (English). The pack's text.txt has, over each line, a comment with the
 * English it replaces ("# common_rel: BULBASAUR" then "003e9<tab>BISASAM"); the English is looked up there, by the
 * message key's range (so the move PSYCHIC and the type PSYCHIC don't meet):
 *   names 1001-1599, moves 2001-2399, abilities 3100-3199, natures 3200-3229, items 5001-5599; and for the model code's
 *   own sentences only (dl_word: a Pokédex note's "A reward from Mt. Battle"), places 3500-3599 and people 4000-4899.
 * A pack leaves out a line whose words are the English ones (ABRA, TACKLE, MILD in German): those stay as they are.
 * Types are not taken: the pack's are cut to fit the game's boxes (PFLAN., DRACH.); the menu language file has them.
 * English is matched without case, spaces, dashes, dots or apostrophes, as the disc writes it (DOUBLESLAP, THUNDERPUNCH)
 * and as the team builder's data does (Double Slap, Thunder Punch).
 * dl_any / dl_show: any of those for a text the menu language file (lang/<code>.txt) has no line for; the launcher's shown()
 * and the model code's words() ask it, so every page that draws a Pokémon's, move's, item's, ability's or nature's
 * English name draws the pack's. Only for showing: saves, nicknames and exports keep the English (teambuild.c).
 * A name is shown as the disc's are (dexdisc.c display_name): each word's first letter capital, the rest small, but a
 * word of one or two letters before a dash or with a digit stays capital (KP-Plus, H2O-Absorber, ID-Marke).
 * The later generations (Gen 4-7: Pokémon, moves, abilities, items, form names) aren't in Colosseum's pack: they come from
 * a second file, ORRE_DIR/generations/names/<code>.txt, made on the player's PC from their own Ultra Sun / Ultra Moon ROM
 * (switch-port/rom-names.py, sd-extras.js --names): "<N|M|A|I|T|F><tab>English<tab>translation". Where both have a name
 * the pack's goes first (the disc's era), written as the ROM writes it when the two are the same word (Mäßig, KP-Plus).
 * Form names (F) are only for the Pokédex's form labels (dl_apply), never dl_any: a word like Normal is a type too.
 * Self-contained (stdio, stdlib, string): included by launcher.c before the Pokédex, and by launcher/test/dexlang_test.c. */
#ifndef DEXLANG_H
#define DEXLANG_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DL_NAME, DL_ABILITY, DL_MOVE, DL_ITEM, DL_NATURE, DL_PLACE, DL_PERSON, DL_FORM, DL_SECTIONS };
typedef struct { char key[40], tr[40]; unsigned char sect, rom; } DlEntry;   /* key: the English, dl_key's form; rom: the ROM's file */
static DlEntry* dl_list;
static int dl_n;
static char dl_from[1200];   /* the files read ("|": none) */
static char (*dl_shown)[40];   /* every translation, dl_key's form, sorted: a name already shown isn't looked up again */

/* the English as it is matched: small ASCII letters and digits, the other bytes as they are, no ' -.' or apostrophes */
static void dl_key(const char* en, char* out, size_t n)
{
    size_t k = 0;
    for (const unsigned char* s = (const unsigned char*)en; *s && k + 1 < n; s++) {
        if (*s == ' ' || *s == '-' || *s == '.' || *s == '\'') continue;
        if (s[0] == 0xe2 && s[1] == 0x80 && s[2] == 0x99) { s += 2; continue; }   /* ’ */
        out[k++] = (char)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
    }
    out[k] = 0;
}

/* ASCII and Latin-1 letters in UTF-8, small or capital (the packs' names are capitals: BISASAM, ÄQUITORE...) */
static int dl_letter(const unsigned char* s) { return (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s == 0xc3 && s[1] >= 0x80 && s[1] <= 0xbf && s[1] != 0x97 && s[1] != 0xb7); }
static void dl_case(unsigned char* s, int upper)
{
    if (*s >= 'a' && *s <= 'z' && upper) *s -= 32;
    else if (*s >= 'A' && *s <= 'Z' && !upper) *s += 32;
    else if (*s == 0xc3 && s[1] >= 0x80 && s[1] <= 0x9e && s[1] != 0x97 && !upper) s[1] += 0x20;
    else if (*s == 0xc3 && s[1] >= 0xa0 && s[1] <= 0xbe && s[1] != 0xb7 && upper) s[1] -= 0x20;
}
static int dl_len(const unsigned char* s) { return *s < 0x80 ? 1 : (*s & 0xe0) == 0xc0 ? 2 : (*s & 0xf0) == 0xe0 ? 3 : 4; }
/* as the disc's names: a capital after a space, a dot or a dash (or at the start), small letters else; a short word
 * before a dash or with a digit (an abbreviation: KP-, EP-, H2O) as it is */
static void dl_display(char* text)
{
    unsigned char* s = (unsigned char*)text;
    while (*s) {
        unsigned char* end = s;   /* the word: to a space, a dot or a dash */
        int letters = 0, digit = 0;
        while (*end && *end != ' ' && *end != '.' && *end != '-') {
            letters += dl_letter(end); digit |= *end >= '0' && *end <= '9';
            for (int k = dl_len(end); k > 0 && *end; k--) end++;
        }
        const int keep = letters <= 2 && (digit || *end == '-');
        for (int first = 1; s < end; first = 0) {
            if (!keep && dl_letter(s)) dl_case(s, first);
            for (int k = dl_len(s); k > 0 && *s; k--) s++;
        }
        if (*s) s++;
    }
}
/* the launcher's fonts draw Latin-1 and a few signs (launcher.c font_bake): a name with other letters (a Japanese pack's)
 * isn't taken, so it shows in English rather than as empty boxes */
static int dl_drawable(const char* text)
{
    for (const unsigned char* s = (const unsigned char*)text; *s;) {
        if (*s < 0x80) { s++; continue; }
        if ((*s == 0xc2 || *s == 0xc3) && s[1] >= 0x80 && s[1] <= 0xbf) { s += 2; continue; }
        if (s[0] == 0xe2 && s[1] == 0x99 && (s[2] == 0x80 || s[2] == 0x82)) { s += 3; continue; }   /* ♀ ♂ */
        if (s[0] == 0xe2 && s[1] == 0x80 && s[2] >= 0x98 && s[2] <= 0x9e) { s += 3; continue; }   /* ‘ ’ “ ” „ */
        return 0;   /* (another letter, or bytes that aren't UTF-8) */
    }
    return 1;
}
static int dl_cmp(const void* a, const void* b)
{
    const DlEntry *x = a, *y = b;
    return x->sect != y->sect ? x->sect - y->sect : strcmp(x->key, y->key);
}
static int dl_cmp_rom(const void* a, const void* b)   /* (and the pack's before the ROM's) */
{
    const int c = dl_cmp(a, b);
    return c ? c : ((const DlEntry*)a)->rom - ((const DlEntry*)b)->rom;
}
/* the same word, whatever the case (the pack's are capitals): ASCII and Latin-1 letters made capital, ß as SS */
static void dl_fold(const char* text, char* out, size_t n)
{
    size_t k = 0;
    for (const unsigned char* s = (const unsigned char*)text; *s && k + 3 < n; s++) {
        if (s[0] == 0xc3 && s[1] == 0x9f) { out[k++] = 'S'; out[k++] = 'S'; s++; continue; }
        if (s[0] == 0xc3 && s[1] >= 0xa0 && s[1] <= 0xbe && s[1] != 0xb7) { out[k++] = (char)0xc3; out[k++] = (char)(s[1] - 0x20); s++; continue; }
        out[k++] = (char)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
    }
    out[k] = 0;
}
static int dl_cap;
static DlEntry* dl_new(void)
{
    if (dl_n == dl_cap) { const int cap = dl_cap ? dl_cap * 2 : 1024; DlEntry* m = realloc(dl_list, sizeof *m * (size_t)cap); if (!m) return NULL; dl_list = m; dl_cap = cap; }
    return &dl_list[dl_n];
}
/* the ROM's names file (see the top) */
static void dl_load_names(FILE* f)
{
    char line[512];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        const char* at = strchr("NAMIT", line[0]);   /* (DL_NAME, DL_ABILITY, DL_MOVE, DL_ITEM, DL_NATURE in turn) */
        const int sect = line[0] == 'F' ? DL_FORM : at && line[0] ? (int)(at - "NAMIT") : -1;
        char* en = line[1] == '\t' ? line + 2 : NULL;
        char* tab = en ? strchr(en, '\t') : NULL;
        if (sect < 0 || !tab) continue;
        *tab = 0;
        const char* tr = tab + 1;
        if (!*en || !*tr || strchr(tr, '%') || strchr(tr, '{') || !dl_drawable(tr) || strlen(en) >= 40 || strlen(tr) >= sizeof dl_list->tr) continue;
        DlEntry* e = dl_new();
        if (!e) break;
        dl_key(en, e->key, sizeof e->key);
        snprintf(e->tr, sizeof e->tr, "%s", tr);
        e->sect = (unsigned char)sect; e->rom = 1;
        if (e->key[0]) dl_n++;
    }
}
static int dl_finish(void);
/* Reads a pack's text.txt and the ROM's names file (either NULL or "": none; both: the ones read are forgotten).
 * 1: names read; 0: neither file (the disc's names stay). */
static int dl_load(const char* path, const char* names)
{
    char from[sizeof dl_from];
    snprintf(from, sizeof from, "%s|%s", path ? path : "", names ? names : "");
    if (!strcmp(from, dl_from)) return dl_n > 0;
    free(dl_list); dl_list = NULL; dl_n = dl_cap = 0;
    free(dl_shown); dl_shown = NULL;
    snprintf(dl_from, sizeof dl_from, "%s", from);
    FILE* nf = names && *names ? fopen(names, "r") : NULL;
    if (nf) { dl_load_names(nf); fclose(nf); }
    FILE* f = path && *path ? fopen(path, "r") : NULL;
    if (!f) return dl_finish();
    char line[1024], en[64] = "";
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "# common_rel: ", 14)) { snprintf(en, sizeof en, "%s", line + 14); continue; }
        if (line[0] == '#') { en[0] = 0; continue; }   /* (another place's line: not a name) */
        if (!en[0]) continue;
        char* tab = strchr(line, '\t');
        if (!tab) { en[0] = 0; continue; }
        *tab = 0;
        const long key = strtol(line, NULL, 16);
        char* tr = tab + 1;
        while (*tr == '{') { char* c = strchr(tr, '}'); if (!c) break; tr = c + 1; }   /* (a leading colour code: {07:03}SEED) */
        const int sect = key >= 1001 && key < 1600 ? DL_NAME : key >= 2001 && key < 2400 ? DL_MOVE : key >= 3100 && key < 3200 ? DL_ABILITY
                       : key >= 3200 && key < 3230 ? DL_NATURE : key >= 5001 && key < 5600 ? DL_ITEM
                       : key >= 3500 && key < 3600 ? DL_PLACE : key >= 4000 && key < 4900 ? DL_PERSON : -1;
        if (sect >= 0 && *tr && !strchr(tr, '{') && !strchr(tr, '\\') && !strchr(tr, '%') && dl_drawable(tr) && strlen(en) < sizeof dl_list->key && strlen(tr) < sizeof dl_list->tr) {
            DlEntry* e = dl_new();
            if (!e) break;
            dl_key(en, e->key, sizeof e->key);
            snprintf(e->tr, sizeof e->tr, "%s", tr); e->sect = (unsigned char)sect; e->rom = 0;
            dl_display(e->tr);
            if (e->key[0]) dl_n++;
        }
        en[0] = 0;
    }
    fclose(f);
    return dl_finish();
}
/* sorted, one a name: the pack's where both files have it, in the ROM's letters when it is the same word */
static int dl_finish(void)
{
    if (dl_n) qsort(dl_list, (size_t)dl_n, sizeof *dl_list, dl_cmp_rom);
    int k = 0;
    for (int i = 0; i < dl_n; i++) {
        if (k && !dl_cmp(&dl_list[k - 1], &dl_list[i])) {
            char a[96], b[96];
            dl_fold(dl_list[k - 1].tr, a, sizeof a); dl_fold(dl_list[i].tr, b, sizeof b);
            if (!dl_list[k - 1].rom && dl_list[i].rom && !strcmp(a, b)) memcpy(dl_list[k - 1].tr, dl_list[i].tr, sizeof dl_list[k - 1].tr);   /* (k - 1 < i: two entries) */
            continue;
        }
        dl_list[k++] = dl_list[i];
    }
    dl_n = k;
    dl_shown = dl_n ? malloc(sizeof *dl_shown * (size_t)dl_n) : NULL;
    for (int i = 0; dl_shown && i < dl_n; i++) dl_key(dl_list[i].tr, dl_shown[i], sizeof dl_shown[i]);
    if (dl_shown) qsort(dl_shown, (size_t)dl_n, sizeof *dl_shown, (int (*)(const void*, const void*))strcmp);
    return dl_n > 0;
}
/* the pack's words for an English one in that section, or NULL */
static const char* dl_tr(int sect, const char* en)
{
    if (!dl_n || !en || !*en || strlen(en) >= 80) return NULL;
    DlEntry key = {{0}, {0}, (unsigned char)sect, 0};
    dl_key(en, key.key, sizeof key.key);
    const DlEntry* e = bsearch(&key, dl_list, (size_t)dl_n, sizeof *dl_list, dl_cmp);
    return e ? e->tr : NULL;
}
/* is it a pack's translation (a name the pages show already in the menu language)? Then it isn't English to look up:
 * French CHARGE is Tackle, and also the English of another move. */
static int dl_is_shown(const char* text)
{
    char k[40];
    dl_key(text, k, sizeof k);
    return dl_shown && bsearch(k, dl_shown, (size_t)dl_n, sizeof *dl_shown, (int (*)(const void*, const void*))strcmp) != NULL;
}
/* the pack's words for an English name of any kind (a Pokémon's first, then an item's, an ability's, a nature's, a
 * move's), or NULL; "Adamant (+Atk, -SpA)" (tb_nature_label) by its first word. The result lives until 4 more calls.
 * NULL too for a name that is one of the pack's own (dl_is_shown). */
static const char* dl_any(const char* en)
{
    if (!dl_n || !en || !*en || strlen(en) >= 40 || dl_is_shown(en)) return NULL;
    static const int ORDER[] = {DL_NAME, DL_ITEM, DL_ABILITY, DL_NATURE, DL_MOVE};
    for (int i = 0; i < 5; i++) { const char* t = dl_tr(ORDER[i], en); if (t) return t; }
    const char* paren = strstr(en, " (");
    if (!paren) return NULL;
    char word[40];
    snprintf(word, sizeof word, "%.*s", (int)(paren - en), en);
    const char* t = dl_tr(DL_NATURE, word);
    if (!t) return NULL;
    static char out[4][80];
    static int k;
    k = (k + 1) & 3;
    snprintf(out[k], sizeof out[k], "%s%s", t, paren);
    return out[k];
}
/* dl_any, or a place's or a person's name (only the model code's sentences ask: a menu text is never one) */
static const char* dl_word(const char* en)
{
    const char* t = dl_any(en);
    if (!t) t = dl_tr(DL_PLACE, en);
    if (!t) t = dl_tr(DL_PERSON, en);
    return t;
}
/* a name to show: the pack's, else as it is */
static const char* dl_show(const char* en) { const char* t = dl_any(en); return t ? t : en; }
/* in a section only (a move's name, not the Pokémon of that name): the pack's, else as it is */
static const char* dl_show_as(int sect, const char* en) { const char* t = dl_tr(sect, en); return t ? t : en; }
/* in place, a field that fits n: a name, or a "a/b" list of abilities */
static void dl_apply(int sect, char* text, size_t n)
{
    if (!dl_n) return;
    if (sect != DL_ABILITY) { const char* t = dl_tr(sect, text); if (t) snprintf(text, n, "%s", t); return; }
    char out[160] = "", part[64];
    const char* s = text;
    while (*s) {
        const size_t l = strcspn(s, "/");
        snprintf(part, sizeof part, "%.*s", (int)l, s);
        const char* t = dl_tr(DL_ABILITY, part);
        const size_t at = strlen(out);
        snprintf(out + at, sizeof out - at, "%s%s", at ? "/" : "", t ? t : part);
        s += l + (s[l] == '/');
    }
    snprintf(text, n, "%s", out);
}
#endif
