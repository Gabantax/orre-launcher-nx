/* Gate test of the in-game screens in the Orre Launcher's look (games/tests/panels/run.sh): host/settingsmenu.c,
 * quitmenu.c and saveslots.c as the Switch builds them (the patched tree's, -D__SWITCH__, with games/src/host/orre*.h),
 * driven through their controller functions as the game drives them, the panel they hand the renderer checked where the
 * look puts things (the gold line under the chosen row, the veil, the size), the sounds they ask for counted, the draw
 * timed, and each screen written as a PNG over a picture of the game (PANELS_BACKDROP=<P6 .ppm>, else a made-up one)
 * into $PANELS_OUT for a look by eye. */
#include "harness.h"
#include "orrepanel.h"
#include "quitmenu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { B_LEFT = 0x0001, B_RIGHT = 0x0002, B_DOWN = 0x0004, B_UP = 0x0008, B_R = 0x0020, B_L = 0x0040,
       B_A = 0x0100, B_B = 0x0200, B_Y = 0x0800, B_START = 0x1000 };
int colo_saves_new_game(void);
int colo_saves_continue(void);
int colo_saves_pad(u16 buttons, int sx, int sy);

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------------------------------------------------------------- the picture as the console shows it, to a PNG */
static unsigned crc_table[256];
static unsigned crc(unsigned c, const u8* p, size_t n)
{
    if (!crc_table[1]) for (unsigned i = 0; i < 256; i++) { unsigned k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ k >> 1 : k >> 1; crc_table[i] = k; }
    c ^= 0xFFFFFFFFu;
    while (n--) c = crc_table[(c ^ *p++) & 255] ^ c >> 8;
    return c ^ 0xFFFFFFFFu;
}
static void be32(FILE* f, unsigned v) { const u8 b[4] = {(u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v}; fwrite(b, 1, 4, f); }
static void chunk(FILE* f, const char* type, const u8* data, size_t n)
{
    be32(f, (unsigned)n);
    u8* all = malloc(n + 4);
    memcpy(all, type, 4); memcpy(all + 4, data, n);
    fwrite(all, 1, n + 4, f);
    be32(f, crc(0, all, n + 4));
    free(all);
}
/* RGB rows as a PNG, the zlib stream stored (no compression: a test picture) */
static void write_png(const char* path, const u8* rgb, int w, int h)
{
    FILE* f = fopen(path, "wb");
    if (!f) { printf("note: can't write %s\n", path); return; }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    const u8 ihdr[13] = {(u8)(w >> 24), (u8)(w >> 16), (u8)(w >> 8), (u8)w, (u8)(h >> 24), (u8)(h >> 16), (u8)(h >> 8), (u8)h, 8, 2, 0, 0, 0};
    chunk(f, "IHDR", ihdr, 13);
    const size_t raw_n = (size_t)h * (1 + (size_t)w * 3);
    u8* raw = malloc(raw_n);
    for (int y = 0; y < h; y++) { raw[(size_t)y * (1 + w * 3)] = 0; memcpy(raw + (size_t)y * (1 + w * 3) + 1, rgb + (size_t)y * w * 3, (size_t)w * 3); }
    const size_t blocks = (raw_n + 65534) / 65535, z_n = 2 + raw_n + blocks * 5 + 4;
    u8* z = malloc(z_n), *o = z;
    *o++ = 0x78; *o++ = 0x01;
    unsigned a = 1, b = 0;
    for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw_n; off += 65535) {
        const size_t n = raw_n - off < 65535 ? raw_n - off : 65535;
        *o++ = off + n >= raw_n;
        *o++ = (u8)n; *o++ = (u8)(n >> 8); *o++ = (u8)~n; *o++ = (u8)(~n >> 8);
        memcpy(o, raw + off, n); o += n;
    }
    const unsigned adler = b << 16 | a;
    *o++ = (u8)(adler >> 24); *o++ = (u8)(adler >> 16); *o++ = (u8)(adler >> 8); *o++ = (u8)adler;
    chunk(f, "IDAT", z, (size_t)(o - z));
    chunk(f, "IEND", (const u8*)"", 0);
    fclose(f);
    free(raw); free(z);
}
/* the game's picture: the backdrop (or a sky over ground), the veil (the panel's dim), the panel */
static void shot(const char* name)
{
    const char* dir = getenv("PANELS_OUT");
    if (!dir || !panel_shown) return;
    const int w = pic_w, h = pic_h;
    u8* rgb = malloc((size_t)w * h * 3);
    static u8* bd; static int bw, bh, tried;
    if (!tried) {
        tried = 1;
        const char* p = getenv("PANELS_BACKDROP");
        FILE* f = p ? fopen(p, "rb") : NULL;
        if (f && fscanf(f, "P6 %d %d 255", &bw, &bh) == 2) { fgetc(f); bd = malloc((size_t)bw * bh * 3); if (fread(bd, 3, (size_t)bw * bh, f) != (size_t)bw * bh) { free(bd); bd = NULL; } }
        if (f) fclose(f);
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            u8* d = rgb + ((size_t)y * w + x) * 3;
            if (bd) { const u8* s = bd + ((size_t)(y * bh / h) * bw + x * bw / w) * 3; memcpy(d, s, 3); }
            else if (y < h / 2) { d[0] = 90 + 60 * y / h; d[1] = 140 + 40 * y / h; d[2] = 200; }
            else { d[0] = 150 - 40 * y / h; d[1] = 120 - 30 * y / h; d[2] = 80; }
            const float da = (panel_dim & 255) / 255.0f;
            for (int k = 0; k < 3; k++) d[k] = (u8)(d[k] * (1 - da) + (panel_dim >> (24 - 8 * k) & 255) * da + 0.5f);
            const int px = x - (panel_left >= 0 ? panel_left : (w - panel_w) / 2), py = y - (panel_top >= 0 ? panel_top : (h - panel_h) / 2);
            if (px < 0 || py < 0 || px >= panel_w || py >= panel_h) continue;
            const u8* s = panel_px + ((size_t)py * panel_w + px) * 4;
            for (int k = 0; k < 3; k++) d[k] = (u8)(d[k] * (1 - s[3] / 255.0f) + s[k] * s[3] / 255.0f + 0.5f);
        }
    char path[512];
    snprintf(path, sizeof path, "%s/%s-%dx%d.png", dir, name, w, h);
    write_png(path, rgb, w, h);
    free(rgb);
}

/* ---------------------------------------------------------------- what is on the panel */
/* pixels of the gold (opaque) in the 1280 x 720 rectangle, as the screen's u scales it */
static int gold_in(float x0, float y0, float x1, float y1)
{
    const float u = pic_w / 1280.0f < pic_h / 720.0f ? pic_w / 1280.0f : pic_h / 720.0f;
    const float ox = (pic_w - 1280 * u) / 2, oy = (pic_h - 720 * u) / 2;
    int n = 0;
    for (int y = (int)(oy + y0 * u); y < (int)(oy + y1 * u); y++)
        for (int x = (int)(ox + x0 * u); x < (int)(ox + x1 * u); x++) {
            if (x < 0 || y < 0 || x >= panel_w || y >= panel_h) continue;
            const u8* p = panel_px + ((size_t)y * panel_w + x) * 4;
            n += p[0] == (ORRE_GOLD >> 16 & 255) && p[1] == (ORRE_GOLD >> 8 & 255) && p[2] == (ORRE_GOLD & 255) && p[3] == 255;
        }
    return n;
}
/* pixels drawn (alpha > 128) in a 1280 x 720 rectangle */
static int ink_in(float x0, float y0, float x1, float y1)
{
    const float u = pic_w / 1280.0f < pic_h / 720.0f ? pic_w / 1280.0f : pic_h / 720.0f;
    const float ox = (pic_w - 1280 * u) / 2, oy = (pic_h - 720 * u) / 2;
    int n = 0;
    for (int y = (int)(oy + y0 * u); y < (int)(oy + y1 * u); y++)
        for (int x = (int)(ox + x0 * u); x < (int)(ox + x1 * u); x++)
            if (x >= 0 && y >= 0 && x < panel_w && y < panel_h) n += panel_px[((size_t)y * panel_w + x) * 4 + 3] > 128;
    return n;
}
/* the gold line under list row i (the Settings list: 52 high from 116) */
static int row_gold(int i, float top, float h) { return gold_in(84, top + (i + 1) * h - 3, 1196, top + (i + 1) * h); }

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double slowest;
/* one frame of the controller: the screen's function with these buttons held */
static int settings(u16 b) { retrace++; const double t = now_ms(); const int r = colo_settings_pad(b, 0, 0); const double ms = now_ms() - t; if (ms > slowest) slowest = ms; return r; }
static void settings_press(u16 b) { settings(b); settings(0); }
static int quit(u16 b) { retrace++; const double t = now_ms(); const int r = colo_quitmenu_pad(b, 0, 0); const double ms = now_ms() - t; if (ms > slowest) slowest = ms; return r; }
static void quit_press(u16 b) { quit(b); quit(0); }
static int SE_MOVE, SE_OK, SE_BACK;   /* the game's ids: Colosseum 0x23-0x25, XD 0x10-0x12 (host/saveslots.c) */

/* ---------------------------------------------------------------- Settings */
static void test_settings(int w, int h)
{
    pic_w = w; pic_h = h;
    memset(sounds, 0, sizeof sounds);
    stubs_reset();
    colo_settings_open_page(0);
    settings(0);
    CHECK(panel_shown && panel_w == w && panel_h == h, "settings: a whole-screen panel (%dx%d, wanted %dx%d)", panel_w, panel_h, w, h);
    CHECK(panel_dim == ORRE_VEIL, "settings: the veil is 0x%08x, wanted 0x%08x", panel_dim, ORRE_VEIL);
    CHECK(row_gold(0, 116, 52) > 900, "settings: no gold line under the first row (%d)", row_gold(0, 116, 52));
    CHECK(row_gold(1, 116, 52) == 0, "settings: a gold line under the second row");
    CHECK(ink_in(84, 55, 400, 100) > 200, "settings: no page name at the top left");
    CHECK(ink_in(54, 678, 400, 702) > 100, "settings: no foot line");
    shot("settings-display");
    settings_press(B_DOWN);
    CHECK(sounds[SE_MOVE] == 1, "settings: down made no cursor sound");
    CHECK(row_gold(1, 116, 52) > 900 && row_gold(0, 116, 52) == 0, "settings: the gold line did not move down");
    settings_press(B_LEFT);   /* (HD textures: On to Off) */
    CHECK(sounds[SE_MOVE] == 2, "settings: a change made no sound");
    settings_press(B_LEFT);   /* (Off already: nothing changes, no sound) */
    CHECK(sounds[SE_MOVE] == 2, "settings: a change that did nothing made a sound");
    for (int i = 0; i < 8; i++) settings_press(B_DOWN);   /* (to the ninth row: the list scrolls by one) */
    CHECK(row_gold(7, 116, 52) > 900, "settings: the last row shown is not the chosen one after scrolling");
    shot("settings-scrolled");
    settings_press(B_R);
    CHECK(ink_in(84, 130, 900, 160) > 100, "settings: an empty page says so");
    settings_press(B_R);
    shot("settings-sound");
    settings_press(B_R);
    /* the Shaders page: on/off, the pack and "Read the packs again"; a pack turned on brings strength, its options and the guard */
    memset(&pack_status, 0, sizeof pack_status);
    pack_on = 0; pack_level = 100; pack_saves = 0;
    settings(0);
    CHECK(colo_shaderpage_rows() == 3 && row_gold(0, 116, 52) > 900, "shaders: not three rows with the first chosen");
    settings_press(B_RIGHT);
    pack_status = (ShaderPackStatus){SHADERPACK_ON, 0.6f, ""};
    settings(0);
    CHECK(pack_on == 1 && colo_shaderpage_rows() == 8, "shaders: the first row does not turn the pack on");
    shot("settings-shaders");
    settings_press(B_A);
    CHECK(pack_on == 0 && colo_shaderpage_rows() == 3, "shaders: the first row does not turn the pack off");
    CHECK(!strcmp(colo_shaderpage_row(1)->s->valueName(colo_shaderpage_row(1)->s->get()), "Vivid colours"), "shaders: the pack turned off is not remembered");
    settings_press(B_A);
    CHECK(pack_on == 1, "shaders: the first row does not bring the pack back");
    settings_press(B_DOWN); settings_press(B_DOWN); settings_press(B_LEFT);
    CHECK(pack_level == 95, "shaders: the strength is %d, wanted 95", pack_level);
    settings_press(B_DOWN); settings_press(B_LEFT);
    CHECK(pack_world == 0, "shaders: the 3D effects row does not turn them off");
    settings_press(B_DOWN); settings_press(B_RIGHT);
    CHECK(pack_value[0] == 4, "shaders: the option did not move");
    settings(B_Y);
    CHECK(!panel_shown, "shaders: Y held does not show the game");
    settings(0);
    CHECK(panel_shown, "shaders: the menu is not back after Y");
    settings_press(B_UP); settings_press(B_UP); settings_press(B_UP);   /* (the pack's row) */
    pack_status = (ShaderPackStatus){SHADERPACK_FAILED, 0, "final.glsl:3: 'vec33' : undeclared identifier"};
    settings(0);
    CHECK(strstr(colo_shaderpage_row(1)->hint, "final.glsl:3:"), "shaders: a pack's error is not under its row");
    shot("settings-shaders-error");
    pack_status = (ShaderPackStatus){SHADERPACK_STOPPED, 0, "vivid"};
    CHECK(strstr(colo_shaderpage_row(0)->hint, ": vivid") && strstr(colo_shaderpage_row(1)->hint, ": vivid"), "shaders: the pack the game stopped with is not named");
    pack_status = (ShaderPackStatus){0};
    pack_value[0] = 3;
    settings_press(B_UP);   /* (the first row: the next run starts there) */
    settings_press(B_R);   /* (no Co-op page: back to Display) */
    CHECK(row_gold(7, 116, 52) > 900, "settings: R from Shaders is not Display (the Co-op page is shown?)");
    settings_press(B_DOWN);   /* (from the tenth row round to the first: the next run starts there) */
    CHECK(row_gold(0, 116, 52) > 900, "settings: down from the last row is not the first");
    settings_press(B_B);
    CHECK(sounds[SE_BACK] == 1, "settings: B made no back sound");
    CHECK(!panel_shown, "settings: B did not close it");
    CHECK(pack_saves > 0, "shaders: closing did not keep the choices");
    for (int i = 0; i < 3; i++) settings(0);
}

/* ---------------------------------------------------------------- Quit */
static void test_quit(int w, int h)
{
    pic_w = w; pic_h = h;
    memset(sounds, 0, sizeof sounds);
    colo_quitmenu_open();
    quit(0);
    CHECK(panel_shown && panel_w == w && panel_dim == ORRE_VEIL, "quit: not a whole-screen veiled panel");
    CHECK(row_gold(0, 116, 52) > 900, "quit: Close Game not chosen with the gold line");
    shot("quit");
    quit_press(B_DOWN);
    CHECK(sounds[SE_MOVE] == 1 && row_gold(1, 116, 52) > 900, "quit: down");
    quit_press(B_A);
    CHECK(sounds[SE_OK] == 1, "quit: A made no confirm sound");
    CHECK(gold_in(330, 469, 610, 472) > 200, "quit: Cancel is not the dialog's chosen one");
    shot("quit-confirm");
    quit_press(B_RIGHT);
    CHECK(gold_in(670, 469, 950, 472) > 200 && gold_in(330, 469, 610, 472) == 0, "quit: right did not choose the second");
    quit_press(B_B);
    CHECK(sounds[SE_BACK] == 1 && row_gold(1, 116, 52) > 900, "quit: B in the question goes back to the list");
    has_save = 0;
    quit_press(B_DOWN);
    shot("quit-no-save");
    has_save = 1;
    quit_press(B_B);
    CHECK(!panel_shown && colo_quitmenu_result() == COLO_QUIT_CANCEL, "quit: B did not close it with Cancel");
    for (int i = 0; i < 3; i++) quit(0);
}

/* ---------------------------------------------------------------- the save list (the title's thread waits: stubs.c) */
static int saves_f, saves_step;
static const char* saves_name;
void saves_frame(void)
{
    saves_f++;
    u16 b = 0;
    if (saves_f == 16) { shot(saves_name); CHECK(panel_shown && panel_dim == ORRE_VEIL, "saves: not a veiled panel"); const float y = saves_step ? 116 : 190; CHECK(gold_in(128, y, 1196, y + 89) > 900, "saves: the chosen row (Continue: the save in use, the second newest; New Game: a new save) has no gold line"); }
    if (saves_f == 17) b = B_DOWN;
    if (saves_f == 19 && !saves_step) CHECK(gold_in(128, 264, 1196, 353) > 900 && sounds[SE_MOVE] >= 1, "saves: down did not move the gold line");
    if (saves_f == 21) b = saves_step ? B_B : B_A;
    const double t = now_ms();
    colo_saves_pad(b, 0, 0);
    const double ms = now_ms() - t;
    if (ms > slowest) slowest = ms;
}
static void test_saves(int w, int h)
{
    pic_w = w; pic_h = h;
    char name[32];
    snprintf(name, sizeof name, "saves-continue");
    saves_name = name; saves_f = 0; saves_step = 0;
    memset(sounds, 0, sizeof sounds);
    colo_saves_continue();
    CHECK(sounds[SE_OK] == 1, "saves: A made no confirm sound");
    snprintf(name, sizeof name, "saves-new-game");
    saves_f = 0; saves_step = 1;
    colo_saves_new_game();
    CHECK(sounds[SE_BACK] == 1, "saves: B made no back sound");
    for (int i = 0; i < 3; i++) colo_saves_pad(0, 0, 0);
}

/* ---------------------------------------------------------------- the kit by itself */
extern int original_buttons;   /* (stubs.c) */
static void test_kit(void)
{
    /* the foot line names the Switch buttons the game's are on (here the weak default: the shipped bindings) */
    CHECK(!strcmp(orre_button("L"), "ZL") && !strcmp(orre_button("R"), "ZR") && !strcmp(orre_button("A"), "A") &&
          !strcmp(orre_button("START"), "+") && !strcmp(orre_button("Z"), "R") && !strcmp(orre_button("/"), "/"),
          "orre_button: the default bindings");
    original_buttons = 1;   /* (the Settings row "GameCube buttons") */
    CHECK(!strcmp(orre_button("L"), "L") && !strcmp(orre_button("Z"), "Z") && !strcmp(orre_button("START"), "START"), "orre_button: the GameCube's names");
    original_buttons = 0;
    /* a loading screen: opaque, its line gold up to the part done */
    OrreCanvas c = {0};
    orre_loading(&c, 1280, 720, "Preparing shaders", "This happens only on the first start and after new content.", "412 / 1768", 0.25);
    panel_px = c.px; panel_w = c.w; panel_h = c.h; pic_w = 1280; pic_h = 720; panel_shown = 1; panel_dim = 0; panel_left = panel_top = 0;
    CHECK(c.px && c.px[3] == 255 && c.px[(size_t)(720 * 1280 - 1) * 4 + 3] == 255, "loading: not opaque");
    CHECK(gold_in(84, 340, 84 + 1112 * 0.25f - 2, 420) > 300 && gold_in(84 + 1112 * 0.25f + 2, 340, 1196, 420) == 0, "loading: the gold line is not a quarter long");
    shot("loading");
    panel_px = NULL; panel_shown = 0;
    free(c.px);
}

int main(void)
{
    SE_MOVE = COLO_XD ? 0x10 : 0x23; SE_OK = SE_MOVE + 1; SE_BACK = SE_MOVE + 2;
    test_kit();
    const int sizes[2][2] = {{1280, 720}, {1920, 1080}};
    for (int k = 0; k < 2; k++) {
        slowest = 0;
        test_settings(sizes[k][0], sizes[k][1]);
        test_quit(sizes[k][0], sizes[k][1]);
        test_saves(sizes[k][0], sizes[k][1]);
        printf("%s: %dx%d: slowest frame with a redraw %.1f ms (PC)\n", COLO_XD ? "xd" : "colosseum", sizes[k][0], sizes[k][1], slowest);
    }
    if (failures) { printf("FAILED: %d\n", failures); return 1; }
    printf("PASS\n");
    return 0;
}
