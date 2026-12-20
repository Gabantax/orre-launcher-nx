/* The Pokédex's search and sort, as the Black / White Pokédex's: an order (number, A to Z, heaviest, lightest, tallest,
 * smallest) and what to look for (the name's first letter group or a part of it, up to two types, a colour, a body shape;
 * that games' habitat is left out). Pure: no drawing, no SDL, so dexsearch-test.sh runs it alone. The page (ui/dexpage.h)
 * fills a DqMon from each entry and keeps its order with dq_cmp. Colours and shapes: dextraits.h (not on the discs). */
#ifndef DEXSEARCH_H
#define DEXSEARCH_H

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "dextraits.h"

enum { DQ_NUMBER, DQ_AZ, DQ_HEAVIEST, DQ_LIGHTEST, DQ_TALLEST, DQ_SMALLEST, DQ_ORDERS };
static const char* const DQ_ORDER_NAME[DQ_ORDERS] = {"Number", "A to Z", "Heaviest", "Lightest", "Tallest", "Smallest"};
enum { DQ_GROUPS = 9, DQ_TYPES = 18 };
static const char* const DQ_GROUP_NAME[DQ_GROUPS] = {"ABC", "DEF", "GHI", "JKL", "MNO", "PQR", "STU", "VWX", "YZ"};
static const char* const DQ_TYPE_NAME[DQ_TYPES] = {"Normal", "Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel",
    "Fire", "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark", "Fairy"};

/* What is looked for; 0 in a field: anything. group 1-9, type 1-18, colour 1-10, shape 1-14 (the names' index + 1). */
typedef struct { int order, group, type[2], colour, shape; char name[32]; } DexQuery;
/* one Pokémon as the search sees it: inches and tenths of a pound, -1 when not known */
typedef struct { int national, inches, tenths; const char* name; const char* types[2]; } DqMon;

static int dq_on(const DexQuery* q) { return q->group || q->type[0] || q->type[1] || q->colour || q->shape || q->name[0]; }

/* "5'07\"" -> 67, "—" -> -1 */
static int dq_inches(const char* s)
{
    int feet = 0, inches = 0;
    if (!s || sscanf(s, "%d'%d", &feet, &inches) < 1) return -1;
    return feet * 12 + inches;
}
/* "199.5 lbs" (or "199,5") -> 1995, "—" -> -1 */
static int dq_tenths(const char* s)
{
    if (!s || !isdigit((unsigned char)*s)) return -1;
    char* end;
    const long whole = strtol(s, &end, 10);
    const int tenth = (*end == '.' || *end == ',') && isdigit((unsigned char)end[1]) ? end[1] - '0' : 0;
    return (int)(whole * 10 + tenth);
}
/* the Pokédex's height ("2'04\"") or weight ("15.2 lbs") with the metric value after it, to one decimal as the games list
 * them ("2'04\"  (0.7 m)", "15.2 lbs  (6.9 kg)"); anything it cannot read stays as it is */
static void dq_with_metric(const char* imp, int weight, char* out, size_t n)
{
    const int v = weight ? dq_tenths(imp) : dq_inches(imp);
    if (v < 0) { snprintf(out, n, "%s", imp ? imp : ""); return; }
    const int t = weight ? (int)(v * 0.45359237 + 0.5) : (int)(v * 0.254 + 0.5);   /* tenths of a kg, of a metre */
    snprintf(out, n, "%s  (%d.%d %s)", imp, t / 10, t % 10, weight ? "kg" : "m");
}
/* a name's first letter, plain and upper case (É -> E, Ä -> A, ...); 0 for none */
static int dq_first(const char* s)
{
    const unsigned char* u = (const unsigned char*)s;
    if (!u || !*u) return 0;
    if (u[0] == 0xc3 && u[1]) {   /* Latin-1 letters with marks */
        static const char FOLD[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
        return toupper((unsigned char)FOLD[(u[1] - 0x80) & 63]);
    }
    return toupper(u[0]);
}
/* which of DQ_GROUP_NAME the name starts in (1-9), 0 for none */
static int dq_group(const char* name)
{
    const int c = dq_first(name);
    if (c < 'A' || c > 'Z') return 0;
    for (int g = 0; g < DQ_GROUPS; g++) if (strchr(DQ_GROUP_NAME[g], c)) return g + 1;
    return 0;
}
/* a part of the name, letters' case not minded */
static int dq_contains(const char* name, const char* part)
{
    if (!*part) return 1;
    for (const char* h = name; *h; h++) {
        size_t k = 0;
        while (part[k] && h[k] && tolower((unsigned char)h[k]) == tolower((unsigned char)part[k])) k++;
        if (!part[k]) return 1;
    }
    return 0;
}
static int dq_colour(int national) { return national >= 1 && national <= DEX_TRAITS_LAST ? DEX_COLOUR_OF[national] - 'a' + 1 : 0; }
static int dq_shape(int national) { return national >= 1 && national <= DEX_TRAITS_LAST ? DEX_SHAPE_OF[national] - 'a' + 1 : 0; }
static int dq_has_type(const DqMon* m, int t)
{
    for (int k = 0; k < 2; k++) if (m->types[k] && !strcmp(m->types[k], DQ_TYPE_NAME[t - 1])) return 1;
    return 0;
}

/* 1 when the Pokémon is one looked for */
static int dq_match(const DexQuery* q, const DqMon* m)
{
    if (q->group && dq_group(m->name) != q->group) return 0;
    if (q->name[0] && !dq_contains(m->name, q->name)) return 0;
    for (int k = 0; k < 2; k++) if (q->type[k] && !dq_has_type(m, q->type[k])) return 0;
    if (q->colour && dq_colour(m->national) != q->colour) return 0;
    if (q->shape && dq_shape(m->national) != q->shape) return 0;
    return 1;
}
/* the order: <0 when a comes first. Unknown heights and weights go last; equal ones by number. */
static int dq_cmp(int order, const DqMon* a, const DqMon* b)
{
    int d = 0;
    switch (order) {
    case DQ_AZ: d = strcasecmp(a->name, b->name); break;
    case DQ_HEAVIEST: case DQ_LIGHTEST: case DQ_TALLEST: case DQ_SMALLEST: {
        const int weight = order == DQ_HEAVIEST || order == DQ_LIGHTEST;
        const int va = weight ? a->tenths : a->inches, vb = weight ? b->tenths : b->inches;
        if ((va < 0) != (vb < 0)) return va < 0 ? 1 : -1;
        d = order == DQ_HEAVIEST || order == DQ_TALLEST ? vb - va : va - vb;
        break;
    }
    default: break;
    }
    return d ? d : a->national - b->national;
}

#endif
