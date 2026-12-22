/* Gate test of port patch 99zzzzzzu-host-switch-language-ahead (tests/loadspikes/run.sh builds it twice: hdmodels.c as
 * patched and as it was). A made-up language pack (argv[1]/files/<archive>/<member>.gtx, written here from a fixed seed)
 * and made-up FSYS archives on a fake disc; prepare_archive serves each (patched: members the thread made are
 * taken from it, unread), and every overlay it makes (head, then tail) is
 * written to argv[2]/<archive>.bin for run.sh to compare. The first archive goes before the thread can have made
 * anything, the rest after it has (patched build: it must have made every file), and one member is not in the pack folder
 * (always compressed in place). With LANG_POISON=1 the thread's results are spoilt: run.sh then wants other overlays
 * (proof that they were taken from the thread). No game data. */
#include "hdmodels.c"
#include <stdarg.h>
#include <sys/stat.h>
#include <unistd.h>

int colo_det;
static char pack_dir[1024], out_dir[1024];
static volatile int ahead_done;
void colo_log(const char* fmt, ...)
{
    char b[1024];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (strstr(b, "compressed ahead")) ahead_done = 1;
    fprintf(stderr, "log: %s", b);
}
/* the thread's first call: held here until the first archive is served, so that it has made none of that one's members */
static volatile int go;
u32 svcSetThreadPriority(u32 h, u32 p) { (void)h; (void)p; while (!go) usleep(1000); return 0; }
const char* colo_language_dir(void) { return pack_dir; }
const char* colo_language_type_ext(u32 type) { return type == 0x12 ? "gtx" : "??"; }
int colo_language_archive(const char* a) { (void)a; return 1; }
u8* colo_online_look(const char* a, u32* n) { (void)a; (void)n; return NULL; }
int colo_online_look_archive(const char* a) { (void)a; return 0; }
u8* colo_player_snag(const char* a, u32* n) { (void)a; (void)n; return NULL; }
u8* colo_player_model_battle(const char* a, u32* n) { (void)a; (void)n; return NULL; }
u8* colo_player_model_field(const char* a, u32 id, u32* n) { (void)a; (void)id; (void)n; return NULL; }
u8* colo_player_vehicle(const char* a, u32 id, u32* n) { (void)a; (void)id; (void)n; return NULL; }

/* menu-picture-like bytes: runs, repeats and noise, so LZSS has matches of every length */
static u32 rng = 12345;
static u32 rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static u8* make_bytes(u32 n)
{
    u8* p = malloc(n);
    for (u32 i = 0; i < n;) {
        u32 kind = rnd() % 4, len = 1 + rnd() % 300;
        for (u32 k = 0; k < len && i < n; k++, i++)
            p[i] = kind == 0 ? 0 : kind == 1 ? (u8)rnd() : kind == 2 ? (u8)(i & 0x3F) : (i >= 64 ? p[i - 64] : 0x7F);
    }
    return p;
}

#define NARCH 3
static const char* ARCH[NARCH] = {"topmenu.fsys", "common.fsys", "title.fsys"};
static const u32 SIZES[NARCH][4] = {{219264, 655491, 7, 0}, {245888, 1, 8, 64}, {219264, 0, 0, 0}};   /* 0: no member */
static u8* disc;
static u32 arch_off[NARCH], arch_n[NARCH];

static void put_file(const char* a, const char* m, const u8* p, u32 n)
{
    char path[1400];
    snprintf(path, sizeof path, "%s/files/%s", pack_dir, a); mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/files/%s/%s.gtx", pack_dir, a, m);
    FILE* f = fopen(path, "wb"); fwrite(p, 1, n, f); fclose(f);
}

/* an archive of 5 members (types 0x12, gtx), m0..m4: m0-m3 are the pack's where SIZES has them, m4 never */
static u32 make_archive(u8* f, int a)
{
    const u32 count = 5, toc = 0x2E0;
    memset(f, 0, 0x2000);
    memcpy(f, "FSYS", 4); put_be32(f + 0xC, count); put_be32(f + 0x10, 0x80000000u); put_be32(f + 0x18, 0x40); put_be32(f + 0x1C, toc);
    put_be32(f + 0x40, 0x50);
    u32 data = toc;
    for (u32 k = 0; k < count; k++) {
        u32 e = 0x80 + k * 0x40;
        put_be32(f + 0x50 + 4 * k, e);
        put_be32(f + e, (k + 1) << 16 | 0x12u << 8); put_be32(f + e + 4, data); put_be32(f + e + 8, 0x100); put_be32(f + e + 0xC, 0x80000000u);
        put_be32(f + e + 0x14, 0x40); put_be32(f + e + 0x24, 0x200 + k * 0x10);
        snprintf((char*)f + 0x200 + k * 0x10, 0x10, "m%u", k);
        for (u32 i = 0; i < 0x40; i++) f[data + i] = (u8)(a * 31 + k * 7 + i);
        data += 0x40;
    }
    u32 n = data + 0x20;
    memcpy(f + n - 4, "FSYS", 4);
    put_be32(f + 0x20, n);
    return n;
}

int colo_fst_entry(int entry, u32* off, u32* len, int* isdir) { *off = arch_off[entry]; *len = arch_n[entry]; *isdir = 0; return 1; }
s64 colo_disc_read(void* dst, u64 off, u64 len) { memcpy(dst, disc + off, len); return (s64)len; }
int colo_disc_overlay(int entry, const u8* head, u32 head_n, const u8* tail, u32 tail_n)
{
    char path[1100];
    snprintf(path, sizeof path, "%s/%s.bin", out_dir, ARCH[entry]);
    FILE* f = fopen(path, "wb"); fwrite(head, 1, head_n, f); fwrite(tail, 1, tail_n, f); fclose(f);
    return 1;   /* (kept: the real one keeps them too) */
}
static u8* extra; static u32 extra_n;
u8* colo_language_member(const char* archive, const char* member, u32 type, u32* n)
{
    if (type != 0x12) { fprintf(stderr, "lang: type %#x\n", type); exit(1); }
    if (!strcmp(archive, "common.fsys") && !strcmp(member, "m4")) {   /* the pack folder doesn't have it: made in place */
        u8* p = malloc(extra_n); memcpy(p, extra, extra_n); *n = extra_n; return p;
    }
    char path[1400];
    snprintf(path, sizeof path, "%s/files/%s/%s.gtx", pack_dir, archive, member);
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    u8* p = malloc(len + 1); if (fread(p, 1, len, f) != (size_t)len) exit(1); fclose(f);
    *n = (u32)len; return p;
}

int main(int argc, char** argv)
{
    snprintf(pack_dir, sizeof pack_dir, "%s", argv[1]); snprintf(out_dir, sizeof out_dir, "%s", argv[2]);
    char path[1100]; snprintf(path, sizeof path, "%s/files", pack_dir); mkdir(pack_dir, 0755); mkdir(path, 0755);
    u8* shared = NULL; u32 nfiles = 0;
    for (int a = 0; a < NARCH; a++)
        for (int k = 0; k < 4; k++) {
            u32 n = SIZES[a][k];
            if (!n) continue;
            char m[8]; snprintf(m, sizeof m, "m%d", k);
            if (a == 2 && k == 0) { put_file(ARCH[a], m, shared, n); nfiles++; continue; }   /* the same bytes as topmenu's m0 */
            u8* p = make_bytes(n);
            put_file(ARCH[a], m, p, n); nfiles++;
            if (a == 0 && k == 0) shared = p; else free(p);
        }
    extra_n = 77777; extra = make_bytes(extra_n);
    disc = calloc(1, NARCH * 0x2000);
    for (int a = 0; a < NARCH; a++) { arch_off[a] = a * 0x2000; arch_n[a] = make_archive(disc + arch_off[a], a); }
    prepare_archive(0, ARCH[0], 0);   /* (the thread has only just started, and waits) */
    go = 1;
#ifdef LANG_AHEAD
    for (int i = 0; i < 3000 && !ahead_done; i++) usleep(10000);
    if (!ahead_done) { fprintf(stderr, "lang: FAIL: the thread never finished\n"); return 1; }
    u32 made = 0;
    for (LangMade* m = lang_made; m; m = m->next) made++;
    if (made != nfiles) { fprintf(stderr, "lang: FAIL: the thread made %u of %u files\n", made, nfiles); return 1; }
    /* LANG_POISON=1: every made member off by a byte, so that the overlays differ if (and only if) they come from the thread */
    if (getenv("LANG_POISON")) for (LangMade* m = lang_made; m; m = m->next) m->stored[m->stored_n - 1] ^= 0x5A;
    fprintf(stderr, "lang: the thread made all %u files\n", made);
#endif
    prepare_archive(1, ARCH[1], 0);
    prepare_archive(2, ARCH[2], 0);
#ifdef LANG_AHEAD
    /* common.fsys's three and title.fsys's one were taken (no read, no compressing); topmenu.fsys's three are left */
    made = 0;
    for (LangMade* m = lang_made; m; m = m->next) made++;
    if (made != 3) { fprintf(stderr, "lang: FAIL: %u made ones left, not 3\n", made); return 1; }
#endif
    return 0;
}
