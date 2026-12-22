/* why: a third reader for pkxstrip's proof, the Switch launcher's own C model loader (launcher/src/host/model/dexhsd.c,
   the Pokédex's 3D models): it reads a .pkx into its shapes (vertices deduplicated, triangles as indices) and this prints,
   per shape, how many triangles it has and a hash of their multiset by decoded values (position, normal, colour, each
   texture coordinate set and the vertex's matrix placement), each triangle taken up to cyclic rotation (winding kept).
   An original and its stripped copy must print the same lines. Built and run by dexhsd-check.sh. */
#include "dexhsd.c"

static uint64_t fnv(const void* p, size_t n, uint64_t h)
{
    const unsigned char* b = p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}

static const Model* cur;   /* (the model whose draw table a vertex's placement is in) */

static uint64_t corner(const Shape* s, u32 v)
{
    uint64_t h = 1469598103934665603ull;
    h = fnv(s->pos + 3 * (size_t)v, 12, h);
    h = fnv(s->nrm + 3 * (size_t)v, 12, h);
    if (s->color) h = fnv(s->color + 4 * (size_t)v, 16, h);
    for (int k = 0; k < s->nsrc; k++) h = fnv(s->uv[k] + 2 * (size_t)v, 8, h);
    /* its placement by what it is (joints and weights), not by its number: the table is numbered in the order corners come */
    const Draw* d = &cur->draws[s->draw[v]];
    const int head[4] = { d->nparts, d->has_node, d->has_node ? d->owner : 0, d->kind };
    h = fnv(head, sizeof head, h);
    for (int k = 0; k < d->nparts; k++) {
        h = fnv(&d->parts[k].joint, sizeof(int), h); h = fnv(&d->parts[k].inverse, sizeof(int), h); h = fnv(&d->parts[k].weight, sizeof(double), h);
    }
    return h;
}

static int cmp64(const void* a, const void* b)
{
    const uint64_t x = *(const uint64_t*)a, y = *(const uint64_t*)b;
    return x < y ? -1 : x > y;
}

int main(int argc, char** argv)
{
    for (int f = 1; f < argc; f++) {
        FILE* fp = fopen(argv[f], "rb");
        if (!fp) { printf("%s: can't open\n", argv[f]); return 1; }
        fseek(fp, 0, SEEK_END); long n = ftell(fp); fseek(fp, 0, SEEK_SET);
        u8* buf = malloc((size_t)n);
        if (!buf || fread(buf, 1, (size_t)n, fp) != (size_t)n) return 1;
        fclose(fp);
        Model m; char why[256] = "";
        if (!model_read(&m, buf, (size_t)n, why, sizeof why)) { printf("not read: %s\n", why); return 1; }
        cur = &m;
        printf("shapes %d\n", m.nshape);
        for (int i = 0; i < m.nshape; i++) {
            const Shape* s = &m.shapes[i];
            const int nt = s->nidx / 3;
            uint64_t* t = malloc(sizeof *t * (size_t)(nt ? nt : 1));
            for (int k = 0; k < nt; k++) {
                uint64_t c[3] = { corner(s, s->index[3 * k]), corner(s, s->index[3 * k + 1]), corner(s, s->index[3 * k + 2]) };
                int r = 0;   /* (the rotation starting at the smallest corner) */
                if (c[1] < c[r]) r = 1;
                if (c[2] < c[r]) r = 2;
                uint64_t rot[3] = { c[r], c[(r + 1) % 3], c[(r + 2) % 3] };
                t[k] = fnv(rot, sizeof rot, 1469598103934665603ull);
            }
            qsort(t, (size_t)nt, sizeof *t, cmp64);
            printf("shape %d material %d triangles %d hash %016llx\n", i, s->material, nt,
                   (unsigned long long)fnv(t, sizeof *t * (size_t)nt, 1469598103934665603ull));
            free(t);
        }
        model_free(&m);
        free(buf);
    }
    return 0;
}
