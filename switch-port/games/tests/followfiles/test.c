/* (run.sh) prints "walk <hash> <joints> <size> <sum>" for every row found, and draws every item picture */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64;
#define colo_log(...) ((void)0)
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static u32 be32(const u8* p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static const char* items_file;
static const char* folder(void) { return items_file; }
#include "walks.inc"
#ifdef __SWITCH__
#include "items.inc"
#endif

static void broken(const char* dir, const char* from, size_t keep, size_t at, int value)
{
    char path[600];
    snprintf(path, sizeof path, "%s/broken-%zu-%zu-%d.bin", dir, keep, at, value);
    u8* d = malloc(keep);
    FILE* f = fopen(from, "rb"); CHECK(f && fread(d, 1, keep, f) == keep); fclose(f);
    if (at < keep) d[at] = (u8)value;
    f = fopen(path, "wb"); CHECK(f && fwrite(d, 1, keep, f) == keep); fclose(f);
    free(d);
    setenv("COLO_POKEMON_WALKS", path, 1);
    walks_open();
    u32 n;
    for (u32 i = 0; i < walks_count; i++) {
        const u8* r = walks + 16 + i * 16;
        walks_find((u64)be32(r) << 32 | be32(r + 4), 3, &n);
    }
}

int main(int argc, char** argv)
{
    CHECK(argc == 4);
    setenv("COLO_POKEMON_WALKS", argv[1], 1);
    CHECK(walks_open() == 1 && walks_count > 0 && walks_open() == 0);
    FILE* f = fopen(argv[1], "rb");
    for (u32 i = 0; i < walks_count; i++) {
        u8 r[16], head[0x40];
        CHECK(!fseek(f, 16 + i * 16, SEEK_SET) && fread(r, 1, 16, f) == 16 && !fseek(f, be32(r + 8), SEEK_SET) && fread(head, 1, 0x40, f) == 0x40);
        const u64 hash = (u64)be32(r) << 32 | be32(r + 4);
        u32 n = 0, sum = 0;
        CHECK(!walks_find(hash, be32(head + 0x14) + 1, &n));   /* (another skeleton's) */
        const u8* b = walks_find(hash, be32(head + 0x14), &n);
        CHECK(b && n == be32(r + 12) && be32(b + 4) > 0);
        for (u32 k = 0; k < n; k++) sum = sum * 31 + b[k];
        printf("walk %016llx %u %u %08x\n", (unsigned long long)hash, be32(head + 0x14), n, sum);
    }
    u32 n;
    CHECK(!walks_find(1, 10, &n));
    fclose(f);
    broken(argv[3], argv[1], 10, 0, 0);          /* cut */
    broken(argv[3], argv[1], 16 + 16 * 3, 0, 0x43);
    broken(argv[3], argv[1], 200000, 0, 0x43);   /* rows that point past its end */
    broken(argv[3], argv[1], 200000, 0, 7);      /* another file */
    broken(argv[3], argv[1], 200000, 8, 0xff);   /* more rows than it has */
#ifdef __SWITCH__
    items_file = argv[2];
    f = fopen(items_file, "rb");
    u32 head[2];
    CHECK(f && fread(head, 4, 2, f) == 2 && head[1] > 0);
    for (u32 i = 0; i < head[1]; i++) {
        char name[48], path[1200];
        int w = 0, h = 0, c = 0;
        CHECK(!fseek(f, 8 + i * 48, SEEK_SET) && fread(name, 1, 48, f) == 48);
        snprintf(path, sizeof path, "%s/%s.png", items_file, name);
        u8* px = pack_load(path, &w, &h, &c);
        CHECK(px && w == 32 && h == 32);
        stbi_image_free(px);
    }
    int w, h, c;
    static const char* OURS[] = {"potion", "master-ball", "exp-share", "tm-electric", "kings-rock"};
    for (int i = 0; i < 5; i++) { char p[1200]; snprintf(p, sizeof p, "%s/%s.png", items_file, OURS[i]); u8* px = pack_load(p, &w, &h, &c); CHECK(px); stbi_image_free(px); }
    CHECK(!pack_load("x/potio.png", &w, &h, &c) && !pack_load("x/no-such-item.png", &w, &h, &c) && !pack_load("x/.png", &w, &h, &c));
    printf("%u item pictures drawn\n", head[1]);
#endif
    return 0;
}
