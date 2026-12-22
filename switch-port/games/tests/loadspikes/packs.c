/* Gate test of port patch 99zzzzzzv-host-switch-pack-sprites-into-tail (tests/loadspikes/run.sh builds it twice:
 * pokemonpacks.c as patched and as it was). Made-up pack Pokemon (faces and bodies of sizes 0..9 and up to 70 KB, some
 * missing), forms' faces and box pictures, and made-up poke_face.fsys / poke_body.fsys tables of contents on a fake disc;
 * extend_archive adds the entries, and what it hands colo_disc_rebuild (head, then tail) goes to argv[1]/<face|body>.bin
 * for run.sh to compare. No game data. */
#include "pokemonpacks.c"
#include <stdarg.h>

void colo_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); }
static u32 rng = 777;
static u32 rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static u8* bytes(u32 n) { u8* p = malloc(n ? n : 1); for (u32 i = 0; i < n; i++) p[i] = (u8)rnd(); return p; }

static u8 disc[2][0x400];
static const char* out;
int colo_fst_entry(int entry, u32* off, u32* len, int* isdir) { *off = entry * 0x400; *len = 0x400; *isdir = 0; return 1; }
s64 colo_disc_read(void* dst, u64 off, u64 len) { memcpy(dst, (u8*)disc + off, len); return (s64)len; }
const char* colo_fst_name(int entry) { return entry ? "poke_body.fsys" : "poke_face.fsys"; }
int colo_disc_rebuild(int entry, const u8* head, u32 head_n, u32 from, const u8* tail, u32 tail_n)
{
    char path[1100];
    snprintf(path, sizeof path, "%s/%s.bin", out, entry ? "body" : "face");
    FILE* f = fopen(path, "wb");
    fwrite(&from, 4, 1, f); fwrite(head, 1, head_n, f); fwrite(tail, 1, tail_n, f); fclose(f);
    return 1;
}
/* the forms' faces and box pictures (packlooks.c in the game) */
#define NFF 7
#define NFB 6
static u8* ff[NFF]; static u32 ff_n[NFF], ff_id[NFF];
static u8* fb[NFB][2]; static u32 fb_n[NFB][2], fb_id[NFB][2];
int colo_pack_form_faces_count(void) { return NFF; }
u32 colo_pack_form_face_get_id(int i) { return ff_id[i]; }
const u8* colo_pack_form_face_data(int i, u32* size, u16* species, u16* form)
{ if (size) *size = ff_n[i]; if (species) *species = (u16)(500 + i); if (form) *form = (u16)(i + 1); return ff[i]; }
int colo_pack_form_boxes_count(void) { return NFB; }
u32 colo_pack_form_box_get_id(int i, int s) { return fb_id[i][s]; }
const u8* colo_pack_form_box_body(int i, int s, u32* size, u16* species, u16* form)
{ if (size) *size = fb_n[i][s]; if (species) *species = (u16)(600 + i); if (form) *form = (u16)i; return fb[i][s]; }

/* a table of contents as the disc's: count entries of RECORD bytes, the list after the header, the data past it */
static void make_toc(u8* f, u32 count)
{
    const u32 toc_n = 0x200;
    memcpy(f, "FSYS", 4); put32(f + 0xC, count); put32(f + 0x18, 0x40); put32(f + 0x1C, toc_n); put32(f + 0x20, 0x400);
    put32(f + 0x40, 0x60); put32(f + 0x48, toc_n);
    for (u32 k = 0; k < count; k++) {
        u32 r = 0x80 + k * RECORD;
        put32(f + 0x60 + 4 * k, r);
        put32(f + r, (0x100 + k) << 16 | 0x1200u); put32(f + r + 4, toc_n + k * 0x40); put32(f + r + 8, 0x40); put32(f + r + 0xC, 0x01000000u);
        put32(f + r + 0x14, 0x40);
    }
    memcpy(f + 0x400 - 4, "FSYS", 4);
}

int main(int argc, char** argv)
{
    (void)argc; out = argv[1];
    static const u32 sizes[] = {0, 1, 7, 8, 9, 15, 16, 17, 4096, 8192 + 3, 70000, 32768, 31, 33, 64, 100};
    npacked = 40;
    packed = calloc(npacked, sizeof *packed);
    for (int i = 0; i < npacked; i++) {
        Packed* p = &packed[i];
        p->species = (u16)(400 + i);
        for (int s = 0; s < 2; s++) {
            if ((i + s) % 9 == 4) continue;   /* (no sprite: no entry) */
            u32 nb = sizes[(i * 2 + s) % 16], nf = sizes[(i * 3 + s + 5) % 16];
            p->asset[A_BODY + s] = bytes(nb); p->asset_n[A_BODY + s] = nb; p->body[s] = BODY_ID(i * 2 + s);
            p->asset[A_FACE + s] = bytes(nf); p->asset_n[A_FACE + s] = nf; p->face[s] = FACE_ID(i * 2 + s);
        }
    }
    for (int i = 0; i < NFF; i++) { ff_n[i] = i == 3 ? 0 : sizes[(i + 3) % 16] + 1; ff[i] = bytes(ff_n[i]); ff_id[i] = i == 5 ? 0 : FACE_ID(200 + i); }
    form_faces_added = NFF - 1;
    for (int i = 0; i < NFB; i++) for (int s = 0; s < 2; s++) {
        fb_n[i][s] = sizes[(i * 5 + s) % 16] + 2; fb[i][s] = bytes(fb_n[i][s]);
        fb_id[i][s] = s && i % 2 ? fb_id[i][0] : BODY_ID(300 + i * 2 + s);   /* (a shiny one with the normal one's picture) */
    }
    form_bodies_added = NFB + NFB / 2;
    make_toc(disc[0], 5); make_toc(disc[1], 3);
    extend_archive(0, A_FACE);
    extend_archive(1, A_BODY);
    return 0;
}
