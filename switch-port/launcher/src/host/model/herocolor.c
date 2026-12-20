/* src/hero-colors.js in C, for the models that are coloured by where a texel is and not only by its colour (Rui,
 * the motorcycle). Names and order follow the JS; what neither model uses (follows, strays, part) is not here, and
 * gen.js stops the build if one of them gains it. */
#include "herocolor.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "hero-colors-data.h"

#define SMALLEST (32 * 32)      /* disc textures this small are left as they are */
#define FACE_SHARE 0.6
#define SMALL_FACE (64 * 64)
#define IRIS_MIDDLE 0.6
#define IRIS_HEIGHT 0.3
#define GREY_CHROMA 12.0

typedef struct { double L, a, b; } Lab;

static double js_round(double x) { return floor(x + 0.5); }

static double linear(int i) { const double v = i / 255.0; return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static double f_lab(double t) { return t > 0.008856 ? cbrt(t) : 7.787 * t + 16.0 / 116; }
static Lab lab_of(const uint8_t* c)
{
    static double LINEAR[256];
    static int made;
    if (!made) { for (int i = 0; i < 256; i++) LINEAR[i] = linear(i); made = 1; }
    const double R = LINEAR[c[0]], G = LINEAR[c[1]], B = LINEAR[c[2]];
    const double x = f_lab((0.4124 * R + 0.3576 * G + 0.1805 * B) / 0.95047), y = f_lab(0.2126 * R + 0.7152 * G + 0.0722 * B);
    const double z = f_lab((0.0193 * R + 0.1192 * G + 0.9505 * B) / 1.08883);
    return (Lab){116 * y - 16, 500 * (x - y), 200 * (y - z)};
}
/* a texture's colours and the seeds repeat for every texel: each is worked out once (the JS's labCache). For one thread at
 * a time: the preview's (ui/heroload.h), then Play's env_save once launcher_stop_workers has joined it. */
static Lab lab(const uint8_t* c)
{
    enum { N = 4096 };
    static struct { uint32_t key; Lab value; } cache[N];
    const uint32_t key = 0x1000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2], at = (key * 2654435761u) >> 20;
    if (cache[at].key != key) { cache[at].value = lab_of(c); cache[at].key = key; }
    return cache[at].value;
}
static double distance(Lab a, Lab b)
{
    const double l = (a.L - b.L) * 0.5, x = a.a - b.a, y = a.b - b.b;
    return l * l + x * x + y * y;
}
static double inv_lab(double t) { return t * t * t > 0.008856 ? t * t * t : (t - 16.0 / 116) / 7.787; }
static void rgb_from_lab(double L, double a, double b, uint8_t* out)
{
    const double fy = (L + 16) / 116, fx = fy + a / 500, fz = fy - b / 200;
    const double X = inv_lab(fx) * 0.95047, Y = inv_lab(fy), Z = inv_lab(fz) * 1.08883;
    const double v[3] = {3.2406 * X - 1.5372 * Y - 0.4986 * Z, -0.9689 * X + 1.8758 * Y + 0.0415 * Z, 0.0557 * X - 0.204 * Y + 1.057 * Z};
    for (int k = 0; k < 3; k++) {
        const double c = v[k] > 0 ? v[k] : 0, g = 255 * (c <= 0.0031308 ? 12.92 * c : 1.055 * pow(c, 1 / 2.4) - 0.055);
        const double r = js_round(g);
        out[k] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
    }
}

/* ---- the sorting */

typedef struct { const uint8_t (*s)[3]; size_t n; } Seeds;

/* the region (of `allowed`, a bit each) whose seed is nearest, or 255: nearer a keep colour */
static int nearest(const ColoHeroColorHero* hero, const uint8_t* texel, unsigned allowed, const Seeds* keep, int nkeep)
{
    const Lab c = lab(texel);
    int best = 255;
    double best_distance = INFINITY;
    for (size_t r = 0; r < hero->nregions; r++) {
        if (!(allowed & (1u << r))) continue;
        for (size_t s = 0; s < hero->regions[r].nseeds; s++) {
            const double d = distance(c, lab(hero->regions[r].seeds[s]));
            if (d < best_distance) { best_distance = d; best = (int)r; }
        }
    }
    for (int k = 0; k < nkeep; k++)
        for (size_t s = 0; s < keep[k].n; s++) {
            const double d = distance(c, lab(keep[k].s[s]));
            if (d < best_distance) { best_distance = d; best = 255; }
        }
    return best;
}

/* 8-connected patches of one region's texels, each in one group (none where it is below 0). texels and border are in
 * the JS's order; part p's are texels[from[p] .. from[p + 1]] and border[bfrom[p] .. bfrom[p + 1]]. */
typedef struct { int *texels, *border, *from, *bfrom, n; } Parts;
static void parts_free(Parts* p) { free(p->texels); free(p->border); free(p->from); free(p->bfrom); }
static int components(const uint8_t* mask, const uint8_t* rgba, int width, int height, int region, const int8_t* group, Parts* out)
{
    const int n = width * height;
    memset(out, 0, sizeof *out);
    uint8_t* seen = calloc((size_t)n, 1);
    int *stack = malloc(sizeof(int) * (size_t)n), *marked = calloc((size_t)n, sizeof(int));
    int cap = n, nt = 0, nb = 0;
    out->texels = malloc(sizeof(int) * (size_t)n);
    out->border = malloc(sizeof(int) * (size_t)cap);
    out->from = malloc(sizeof(int) * (size_t)(n + 1));
    out->bfrom = malloc(sizeof(int) * (size_t)(n + 1));
    int ok = seen && stack && marked && out->texels && out->border && out->from && out->bfrom;
    for (int start = 0; ok && start < n; start++) {
        if (seen[start] || mask[start] != region || rgba[start * 4 + 3] < 8 || (group && group[start] < 0)) continue;
        const int part = out->n;
        int top = 0;
        out->from[part] = nt; out->bfrom[part] = nb;
        seen[start] = 1; stack[top++] = start;
        while (ok && top) {
            const int i = stack[--top], x = i % width, y = (i - x) / width;
            out->texels[nt++] = i;
            for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                const int nx = x + dx, ny = y + dy;
                if ((!dx && !dy) || nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                const int k = ny * width + nx;
                if (rgba[k * 4 + 3] < 8) continue;
                if (mask[k] == region && (!group || group[k] == group[i])) {
                    if (!seen[k]) { seen[k] = 1; stack[top++] = k; }
                } else if (marked[k] != part + 1) {
                    marked[k] = part + 1;
                    if (nb == cap) {
                        int* more = realloc(out->border, sizeof(int) * (size_t)(cap * 2));
                        if (!more) { ok = 0; break; }
                        out->border = more; cap *= 2;
                    }
                    out->border[nb++] = k;
                }
            }
        }
        out->n = part + 1;
        if (ok) { out->from[out->n] = nt; out->bfrom[out->n] = nb; }
    }
    free(seen); free(stack); free(marked);
    if (!ok) parts_free(out);
    return ok;
}

/* specks take the region most of their neighbours have */
static int tidy(uint8_t* mask, const uint8_t* rgba, int width, int height)
{
    const int n = width * height;
    int smallest = (int)js_round((double)n / 12000);
    if (smallest < 3) smallest = 3;
    for (int pass = 0; pass < 2; pass++) {
        int labels[256], nlabels = 0, changed = 0;
        uint8_t has[256] = {0};
        for (int i = 0; i < n; i++) if (!has[mask[i]]) { has[mask[i]] = 1; labels[nlabels++] = mask[i]; }
        for (int l = 0; l < nlabels; l++) {
            const int region = labels[l];
            Parts p;
            if (!components(mask, rgba, width, height, region, NULL, &p)) return 0;
            for (int k = 0; k < p.n; k++) {
                if (p.from[k + 1] - p.from[k] >= smallest || p.bfrom[k + 1] == p.bfrom[k]) continue;
                int votes[256] = {0}, order[256], norder = 0, best = region, most = 0;
                for (int b = p.bfrom[k]; b < p.bfrom[k + 1]; b++) {
                    const int label = mask[p.border[b]];
                    if (!votes[label]++) order[norder++] = label;
                }
                for (int o = 0; o < norder; o++) if (votes[order[o]] > most) { most = votes[order[o]]; best = order[o]; }
                if (best != region) { for (int t = p.from[k]; t < p.from[k + 1]; t++) mask[p.texels[t]] = (uint8_t)best; changed = 1; }
            }
            parts_free(&p);
        }
        if (!changed) break;
    }
    return 1;
}

static void classify_bike(const ColoHeroColorHero* hero, const uint8_t* rgba, int width, int height, uint8_t* mask)
{
    static const char* const ids[] = {"body", "decals", "seat", "tires", "engine", "grilles", "exhaust", "metal", "lamps", "chrome", "blueReflection"};
    enum { BODY, DECALS, SEAT, TIRES, ENGINE, GRILLES, EXHAUST, METAL, LAMPS, CHROME, BLUE, NIDS };
    int region[NIDS];
    for (int k = 0; k < NIDS; k++) {
        region[k] = 255;
        for (size_t r = 0; r < hero->nregions; r++) if (!strcmp(hero->regions[r].id, ids[k])) region[k] = (int)r;
    }
    const int atlas = width == 256 && height == 256;
    for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
        const int i = y * width + x, o = i * 4;
        if (rgba[o + 3] < 8) continue;
        const int r = rgba[o], g = rgba[o + 1], b = rgba[o + 2], most = r > g ? (r > b ? r : b) : (g > b ? g : b);
        const double u = (x + 0.5) / width, v = (y + 0.5) / height;
        int id;
        if (!atlas) id = width == 32 && height == 16 ? CHROME : b > r + 3 && b > g ? BLUE : CHROME;
        else if (r > g * 1.22 + 8 && r > b * 1.10 + 5) id = BODY;
        else if (b > g * 1.14 + 4 && b > r * 1.08 + 3) id = DECALS;
        else if (v < 0.075 && u > 0.36 && u < 0.80) id = EXHAUST;
        else if (u > 0.11 && u < 0.245 && v > 0.675 && v < 0.79) id = LAMPS;
        else if (u > 0.51 && u < 0.9 && v > 0.70) id = TIRES;
        else if (((u < 0.38 && v > 0.43 && v < 0.54) || (u > 0.80 && u < 0.91 && v < 0.08)) && most < 105) id = SEAT;
        else if ((u > 0.41 && u < 0.69 && v > 0.07 && v < 0.21) || (u < 0.11 && v > 0.51 && v < 0.80) || (u > 0.90 && v > 0.21 && v < 0.86)) id = GRILLES;
        else if (u < 0.40 && v > 0.50) id = ENGINE;
        else id = METAL;
        mask[i] = (uint8_t)region[id];
    }
}

static int region_of(const ColoHeroColorHero* hero, const char* id)
{
    for (size_t r = 0; r < hero->nregions; r++) if (!strcmp(hero->regions[r].id, id)) return (int)r;
    return -1;
}

static int in_ellipse(const double* e, double u, double v, double scale)
{
    const double a = (u - e[0]) / e[2], b = (v - e[1]) / e[3];
    return a * a + b * b <= scale * scale;
}

/* the face regions drawn in the same places on every copy of the face (their `at`): see classify in hero-colors.js */
static int place_face(const ColoHeroColorHero* hero, const uint8_t* rgba, int width, int height, uint8_t* mask, unsigned face_regions, int skin)
{
    const int n = width * height;
    int8_t* where[HC_REGIONS] = {0};
    int ok = 1;
    for (size_t r = 0; ok && r < hero->nregions; r++) {
        const ColoHeroColorRegion* region = &hero->regions[r];
        if (!(face_regions & (1u << r)) || !region->nat) continue;
        where[r] = malloc((size_t)n);
        if (!where[r]) { ok = 0; break; }
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
            int8_t in = -1;
            for (size_t e = 0; in < 0 && e < region->nat; e++)
                if (in_ellipse(region->at[e], (x + 0.5) / width, (y + 0.5) / height, 1)) in = (int8_t)e;
            where[r][y * width + x] = in;
        }
    }
    const Seeds keep = {hero->keep, hero->nkeep};
    for (size_t r = 0; ok && r < hero->nregions; r++) {
        if (!where[r]) continue;
        const ColoHeroColorRegion* region = &hero->regions[r];
        const int8_t* inside = where[r];
        /* a texel sorted again without this region */
#define SORT_AGAIN(i) do { \
        unsigned allowed = 0; \
        for (size_t q = 0; q < hero->nregions; q++) \
            if ((face_regions & (1u << q)) && q != r && (!hero->regions[q].nat || where[q][i] >= 0)) allowed |= 1u << q; \
        const Seeds kept[2] = {keep, {region->seeds, region->nseeds}}; \
        const int best = nearest(hero, rgba + (i) * 4, allowed, kept, region->one_patch ? 2 : 1); \
        mask[i] = (uint8_t)(best == (int)r ? 255 : best); } while (0)
        for (int i = 0; i < n; i++) if (mask[i] == r && inside[i] < 0) SORT_AGAIN(i);
        if (!region->one_patch) continue;
        unsigned no_skin = 0;
        for (size_t q = 0; q < hero->nregions; q++)
            if ((face_regions & (1u << q)) && (int)q != skin && (!hero->regions[q].nat || q == r)) no_skin |= 1u << q;
        if (n <= SMALL_FACE) for (int i = 0; i < n; i++) if (mask[i] == skin && inside[i] >= 0) {
            if (in_ellipse(region->at[inside[i]], (i % width + 0.5) / width, (i / width + 0.5) / height, IRIS_MIDDLE))
                mask[i] = (uint8_t)nearest(hero, rgba + i * 4, no_skin, &keep, 1);
        }
        Parts p;
        if (!components(mask, rgba, width, height, (int)r, inside, &p)) { ok = 0; break; }
        int largest[8];
        for (int e = 0; e < 8; e++) largest[e] = -1;
        for (int k = 0; k < p.n; k++) {
            const int e = inside[p.texels[p.from[k]]];
            if (largest[e] < 0 || p.from[k + 1] - p.from[k] > p.from[largest[e] + 1] - p.from[largest[e]]) largest[e] = k;
        }
        uint8_t* kept = calloc((size_t)n, 1);
        if (!kept) { parts_free(&p); ok = 0; break; }
        for (int k = 0; k < p.n; k++) {
            const int e = inside[p.texels[p.from[k]]], count = p.from[k + 1] - p.from[k];
            double u = 0, v = 0;
            int top = height, bottom = -1;
            for (int t = p.from[k]; t < p.from[k + 1]; t++) {
                const int i = p.texels[t], y = i / width;
                u += (i % width + 0.5) / width; v += (y + 0.5) / height;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
            }
            const int centred = in_ellipse(region->at[e], u / count, v / count, 0.5);
            const int tall = n <= SMALL_FACE || bottom - top + 1 >= IRIS_HEIGHT * 2 * region->at[e][3] * height;
            if ((k == largest[e] || centred) && tall) for (int t = p.from[k]; t < p.from[k + 1]; t++) kept[p.texels[t]] = 1;
        }
        parts_free(&p);
        for (int i = 0; i < n; i++) if (mask[i] == r && !kept[i]) SORT_AGAIN(i);
#undef SORT_AGAIN
        /* an iris's shade under the lid: a patch of skin touching the iris and wholly inside its ellipse */
        if (skin >= 0) {
            if (!components(mask, rgba, width, height, skin, inside, &p)) { free(kept); ok = 0; break; }
            for (int k = 0; k < p.n; k++) {
                int touches = 0, rim = 0;
                for (int b = p.bfrom[k]; b < p.bfrom[k + 1]; b++) {
                    const int i = p.border[b];
                    if (kept[i]) touches = 1;
                    else if (inside[i] != inside[p.texels[p.from[k]]]) { rim = 1; break; }
                }
                if (!rim && touches) for (int t = p.from[k]; t < p.from[k + 1]; t++) mask[p.texels[t]] = (uint8_t)r;
            }
            parts_free(&p);
        }
        free(kept);
    }
    for (int r = 0; r < HC_REGIONS; r++) free(where[r]);
    return ok;
}

static int classify(const ColoHeroColorHero* hero, HcTexture* t)
{
    const int width = t->w, height = t->h, n = width * height;
    const uint8_t* rgba = t->rgba;
    uint8_t* mask = t->mask;
    memset(mask, 255, (size_t)n);
    t->face = 0;
    if (!strcmp(hero->id, "bike")) { classify_bike(hero, rgba, width, height, mask); return 1; }
    if (n <= SMALLEST) return 1;
    const Seeds keep = {hero->keep, hero->nkeep}, keep_body = {hero->keep_body, hero->nkeep_body};
    unsigned body = 0, face_regions = 0;
    const int skin = region_of(hero, "skin");
    for (size_t r = 0; r < hero->nregions; r++) {
        if (hero->regions[r].body) body |= 1u << r;
        if (hero->regions[r].face) face_regions |= 1u << r;
    }
    int opaque = 0, skin_count = 0;
    for (int i = 0; i < n; i++) {
        if (rgba[i * 4 + 3] < 8) continue;
        /* (the same colour as the texel before is the same region: most of a flat texture) */
        if (i && rgba[i * 4 - 1] >= 8 && !memcmp(rgba + i * 4, rgba + i * 4 - 4, 3)) mask[i] = mask[i - 1];
        else mask[i] = (uint8_t)nearest(hero, rgba + i * 4, body, &keep_body, 1);
        opaque++;
        if (mask[i] == skin) skin_count++;
    }
    t->face = opaque > 0 && (double)skin_count / opaque >= FACE_SHARE;
    if (t->face) {
        for (int i = 0; i < n; i++) mask[i] = rgba[i * 4 + 3] < 8 ? 255 : (uint8_t)nearest(hero, rgba + i * 4, face_regions, &keep, 1);
        if (!place_face(hero, rgba, width, height, mask, face_regions, skin)) return 0;
    }
    if (!tidy(mask, rgba, width, height)) return 0;
    if (!strcmp(hero->id, "rui") && !t->face) {
        /* the white mini-skirt is the upper-right panel of the body atlas; the dark sock panel has the jacket's blue */
        const int skirt = region_of(hero, "skirt"), socks = region_of(hero, "socks");
        const unsigned other = body & ~(1u << skirt);
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
            const int i = y * width + x, o = i * 4;
            const double u = (x + 0.5) / width, v = (y + 0.5) / height;
            if (rgba[o + 3] < 8) continue;
            if (mask[i] == skirt && !(u >= 0.60 && v <= 0.41)) mask[i] = (uint8_t)nearest(hero, rgba + o, other, &keep_body, 1);
            if (u >= 0.895 && v >= 0.72 && v <= 0.88 && rgba[o] < 110 && rgba[o + 1] < 110 && rgba[o + 2] < 110) mask[i] = (uint8_t)socks;
        }
    }
    return 1;
}

/* each region's typical colour: the texel of median lightness across every texture */
static void references(int count, const HcTexture* t, int n, HcRef* refs)
{
    for (int region = 0; region < HC_REGIONS; region++) {
        refs[region].has = 0;
        if (region >= count) continue;
        uint32_t levels[256] = {0}, total = 0, before = 0;
        for (int k = 0; k < n; k++)
            for (int i = 0; i < t[k].w * t[k].h; i++) if (t[k].mask[i] == region) { levels[t[k].light[i]]++; total++; }
        if (!total) continue;
        int level = 0;
        while (before + levels[level] <= total >> 1) before += levels[level++];
        uint32_t skip = (total >> 1) - before;
        for (int k = 0; k < n && !refs[region].has; k++)
            for (int i = 0; i < t[k].w * t[k].h; i++)
                if (t[k].mask[i] == region && t[k].light[i] == level && !skip--) {
                    memcpy(refs[region].rgb, t[k].rgba + i * 4, 3);
                    refs[region].lightness = level / 2.55;
                    refs[region].has = 1;
                    break;
                }
    }
}

/* texels on a border between two regions are a blend of both */
static void blend_edges(HcTexture* t, const HcRef* refs)
{
    const int width = t->w, height = t->h;
    Lab ref[256];
    uint8_t has[256] = {0};
    for (int r = 0; r < HC_REGIONS; r++) if (refs[r].has) { ref[r] = lab(refs[r].rgb); has[r] = 1; }
    memset(t->second, 255, (size_t)width * height);
    memset(t->mix, 0, (size_t)width * height);
    for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
        const int i = y * width + x, own = t->mask[i];
        if (own == 255 || !has[own]) continue;
        const Lab c = lab(t->rgba + i * 4), A = ref[own];
        int best = -1;
        double best_t = 0, best_off = 0;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            const int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
            const int other = t->mask[ny * width + nx];
            if (other == own || other == 255 || !has[other]) continue;
            const double a = ref[other].a - A.a, b = ref[other].b - A.b, length2 = a * a + b * b;
            if (length2 < 100) continue;
            double s = ((c.a - A.a) * a + (c.b - A.b) * b) / length2;
            s = s < 0 ? 0 : s > 1 ? 1 : s;
            const double ea = c.a - A.a - a * s, eb = c.b - A.b - b * s, off = ea * ea + eb * eb;
            if (best < 0 || off < best_off) { best = other; best_t = s; best_off = off; }
        }
        if (best >= 0 && best_t > 0.04) { t->second[i] = (uint8_t)best; t->mix[i] = (uint8_t)js_round(best_t * 255); }
    }
}

int hc_prepare(int hero, HcTexture* t, int n, HcRef refs[HC_REGIONS])
{
    const ColoHeroColorHero* h = &colo_hero_colors[hero];
    if (h->nregions > HC_REGIONS) return 0;
    for (int k = 0; k < n; k++) t[k].mask = t[k].second = t[k].mix = t[k].light = NULL;
    int same[n > 0 ? n : 1];   /* (the motorcycle's atlas is in its model many times: sorted once) */
    for (int k = 0; k < n; k++) {
        const size_t size = (size_t)t[k].w * t[k].h;
        t[k].mask = malloc(size); t[k].second = malloc(size); t[k].mix = malloc(size); t[k].light = malloc(size);
        if (!t[k].mask || !t[k].second || !t[k].mix || !t[k].light) { hc_free(t, n); return 0; }
        same[k] = -1;
        for (int j = 0; j < k && same[k] < 0; j++)
            if (t[j].w == t[k].w && t[j].h == t[k].h && !memcmp(t[j].rgba, t[k].rgba, size * 4)) same[k] = j;
        if (same[k] >= 0) {
            memcpy(t[k].mask, t[same[k]].mask, size); memcpy(t[k].light, t[same[k]].light, size);
            t[k].face = t[same[k]].face;
            continue;
        }
        if (!classify(h, &t[k])) { hc_free(t, n); return 0; }
        for (size_t i = 0; i < size; i++) t[k].light[i] = (uint8_t)js_round(lab(t[k].rgba + i * 4).L * 2.55);
    }
    references((int)h->nregions, t, n, refs);
    for (int k = 0; k < n; k++) {
        if (same[k] < 0) blend_edges(&t[k], refs);
        else { memcpy(t[k].second, t[same[k]].second, (size_t)t[k].w * t[k].h); memcpy(t[k].mix, t[same[k]].mix, (size_t)t[k].w * t[k].h); }
    }
    return 1;
}

/* a region's colour for every original lightness */
static void ramp(const uint8_t* color, const HcRef* ref, uint8_t* out)
{
    const Lab to = lab(color), from = lab(ref->rgb);
    const double chroma = hypot(from.a, from.b), reference = ref->lightness;
    double glossy = (chroma / GREY_CHROMA) * (chroma / GREY_CHROMA);
    if (glossy > 1) glossy = 1;
    for (int q = 0; q < 256; q++) {
        const double level = q / 2.55, k = (level + 10) / (reference + 10);
        if (level <= reference) rgb_from_lab(to.L * k, to.a * k, to.b * k, out + q * 3);
        else {
            double s = (level - reference) / (100 - reference > 1 ? 100 - reference : 1);
            if (s > 1) s = 1;
            const double u = glossy * s * s, lit = to.L * k < 100 ? to.L * k : 100;
            rgb_from_lab(lit + (100 - lit) * u, to.a * k * (1 - u), to.b * k * (1 - u), out + q * 3);
        }
    }
}

void hc_recolor(int hero, const HcTexture* t, const HcRef refs[HC_REGIONS], const uint8_t* rgb, const uint8_t* set, uint8_t* out)
{
    const int count = (int)colo_hero_colors[hero].nregions, n = t->w * t->h;
    uint8_t ramps[HC_REGIONS][256 * 3], chosen[256] = {0};
    int any = 0;
    if (out != t->rgba) memcpy(out, t->rgba, (size_t)n * 4);
    for (int r = 0; r < count && r < HC_REGIONS; r++)
        if (refs[r].has && set[r]) { ramp(rgb + r * 3, &refs[r], ramps[r]); chosen[r] = 1; any = 1; }
    if (!any) return;
    for (int i = 0; i < n; i++) {
        const int r1 = t->mask[i], r2 = t->second[i];
        if (!chosen[r1] && !chosen[r2]) continue;
        const int o = i * 4, q = t->light[i] * 3;
        const double w = t->mix[i] / 255.0;
        for (int c = 0; c < 3; c++) {
            const double one = chosen[r1] ? ramps[r1][q + c] : t->rgba[o + c];
            const double two = chosen[r2] ? ramps[r2][q + c] : t->rgba[o + c];
            out[o + c] = (uint8_t)nearbyint(one + (two - one) * w);   /* (a Uint8ClampedArray rounds half to even) */
        }
    }
}

void hc_free(HcTexture* t, int n)
{
    for (int k = 0; k < n; k++) {
        free(t[k].mask); free(t[k].second); free(t[k].mix); free(t[k].light);
        t[k].mask = t[k].second = t[k].mix = t[k].light = NULL;
    }
}
