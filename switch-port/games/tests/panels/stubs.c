/* The game and renderer the in-game screens talk to, faked for the PC (games/tests/panels/run.sh): the panel the renderer
 * would show is kept (panel_px, panel_dim), the sounds asked for are counted, the clock is a counter, the controller is
 * the test's (pad_script), and the settings and saves are made up. Built with -D__SWITCH__, as on the console. */
#include "harness.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the font, as host/hdfont.c builds it in */
__asm__(".section .rodata\n.balign 16\n.globl colo_inter_ttf\ncolo_inter_ttf:\n.incbin \"Inter-SemiBold.ttf\"\n.text\n");

volatile int colo_quit;
int log_lines;
void colo_log(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (getenv("PANELS_LOG")) vfprintf(stderr, fmt, ap);
    va_end(ap);
    log_lines++;
}

/* ---- the renderer */
u8* panel_px;
int panel_w, panel_h, panel_shown, pic_w = 1280, pic_h = 720, panel_left = -1, panel_top = -1;
u32 panel_dim;
void GXPC_GamePanel(const u8* rgba, int w, int h, u32 dim)
{
    free(panel_px);
    panel_px = NULL;
    panel_shown = rgba && w > 0 && h > 0;
    if (panel_shown) { panel_px = malloc((size_t)w * h * 4); memcpy(panel_px, rgba, (size_t)w * h * 4); }
    panel_w = panel_shown ? w : 0;
    panel_h = panel_shown ? h : 0;
    panel_dim = dim;
}
void GXPC_GamePanelSize(int* w, int* h) { *w = pic_w; *h = pic_h; }
void GXPC_GamePanelTop(int y) { panel_top = y; }
void GXPC_GamePanelLeft(int x) { panel_left = x; }
void GXPC_SettingsMenuOpen(int open) { (void)open; }
void GXPC_Shutdown(void) {}

/* ---- the clock and the sounds */
u32 retrace;
u32 VIGetRetraceCount(void) { return retrace; }
int sounds[64], last_sound = -1;   /* by the game's sound id */
static void sound(u32 id) { last_sound = (int)id; if (id < 64) sounds[id]++; }
void soundStartSE(u32 id) { sound(id); }
void GSsndPlayNow(u16 id) { sound(id); }

int original_buttons;
int colo_original_buttons(void) { return original_buttons; }

/* ---- online play (none) and the card */
int colo_online_enabled(void) { return 0; }
int colo_netcoop_live_state(void) { return 0; }
const char* colo_netcoop_code(void) { return ""; }
const char* colo_netcoop_error(void) { return ""; }
void colo_netcoop_peer(char* out, size_t n) { if (n) out[0] = 0; }
int colo_netcoop_can_host(const char** why) { if (why) *why = NULL; return 0; }
int colo_netcoop_public(void) { return 0; }
int colo_netcoop_guest(void) { return 0; }
void colo_pad_coop_shortcut_prompt(char* out, size_t n, int* is_gc) { snprintf(out, n, "-"); if (is_gc) *is_gc = 0; }
int has_save = 1;
int colo_card_has_save(void) { return has_save; }
void colo_gba_shutdown(void) {}
void colo_switch_close_game(void) {}

/* ---- the shader packs' renderer side (gx_shaderpack.cpp): one pack with two options; the page itself is the real one */
int pack_on, pack_saves, pack_level = 100, pack_value[2] = {3, 1};
ShaderPackStatus pack_status;
void shaderpack_status(ShaderPackStatus* out) { *out = pack_status; }
int shaderpack_count(void) { return 2; }
const char* shaderpack_name(int i) { return i ? "Vivid colours" : "Off"; }
const char* shaderpack_author(int i) { return i ? "Orre Launcher" : ""; }
const char* shaderpack_about(int i) { return i ? "Stronger colours and deeper shadows, as on a well set TV." : ""; }
int shaderpack_chosen(void) { return pack_on; }
void shaderpack_choose(int i) { pack_on = i; }
int shaderpack_last(void) { return 1; }
int shaderpack_strength(void) { return pack_level; }
void shaderpack_set_strength(int v) { pack_level = v; }
static int pack_guard = 1;
int shaderpack_guard(void) { return pack_guard; }
void shaderpack_set_guard(int on) { pack_guard = on; }
int pack_world = 1;
int shaderpack_has_world(void) { return pack_on; }
int shaderpack_world(void) { return pack_world; }
void shaderpack_set_world(int on) { pack_world = on; }
int shaderpack_options(void) { return pack_on ? 2 : 0; }
const char* shaderpack_option_label(int o) { return o ? "Curved" : "Colour"; }
int shaderpack_option_count(int o) { return o ? 2 : 21; }
int shaderpack_option_get(int o) { return pack_value[o]; }
void shaderpack_option_set(int o, int v) { pack_value[o] = v; }
void shaderpack_option_name(int o, int v, char* out, int size) { if (o) snprintf(out, (size_t)size, "%s", v ? "On" : "Off"); else snprintf(out, (size_t)size, "%d", v * 5); }
void shaderpack_reload(void) {}
void shaderpack_save(void) { pack_saves++; }

/* ---- the settings: three pages, made up */
static int v_res = 1, v_hd = 1, v_vol = 8, v_aa = 2, v_more[12];
void stubs_reset(void) { v_res = 1; v_hd = 1; v_vol = 8; v_aa = 2; memset(v_more, 0, sizeof v_more); }
static const char* res_name(int v) { static const char* n[] = {"1x", "2x", "3x"}; return n[v]; }
static const char* onoff(int v) { return v ? "On" : "Off"; }
static const char* vol_name(int v) { static char b[16]; snprintf(b, sizeof b, "%d%%", v * 10); return b; }
static const char* aa_name(int v) { static const char* n[] = {"Off", "2x", "4x", "8x"}; return n[v]; }
static int c3(void) { return 3; }
static int c2(void) { return 2; }
static int c11(void) { return 11; }
static int c4(void) { return 4; }
static int g_res(void) { return v_res; }
static int g_hd(void) { return v_hd; }
static int g_vol(void) { return v_vol; }
static int g_aa(void) { return v_aa; }
static int s_res(int v) { v_res = v; return 1; }
static int s_hd(int v) { v_hd = v; return 1; }
static int s_vol(int v) { v_vol = v; return 1; }
static int s_aa(int v) { v_aa = v; return 1; }
static int g_more(void) { return v_more[0]; }
static int s_more(int v) { v_more[0] = v; return 1; }
static const PortSetting S_RES = {"scale", 0, 0, "Internal resolution", "", 0, NULL, c3, res_name, g_res, s_res};
static const PortSetting S_HD = {"hd", 0, 1, "HD textures", "", 0, NULL, c2, onoff, g_hd, s_hd};
static const PortSetting S_VOL = {"music", 0, 2, "Music", "", 0, NULL, c11, vol_name, g_vol, s_vol};
static const PortSetting S_AA = {"msaa", 0, 3, "Anti-aliasing", "", 0, NULL, c4, aa_name, g_aa, s_aa};
static const PortSetting S_MORE = {"more", 0, 4, "More", "", 0, NULL, c2, onoff, g_more, s_more};
static const ColoSettingRow display[] = {
    {"Internal resolution", "How sharp the 3D picture is drawn. Higher costs frame rate in busy places.", COLO_ROW_LIST, &S_RES},
    {"HD textures", "The HD texture packs on the SD card, in place of the game's own.", COLO_ROW_SWITCH, &S_HD},
    {"Anti-aliasing", "Smooths the edges of 3D models.", COLO_ROW_LIST, &S_AA},
    {"Performance overlay", "Shows the frame rate and where each frame's time goes.", COLO_ROW_SWITCH, &S_MORE},
    {"Widescreen", "Shows more to the sides.", COLO_ROW_SWITCH, &S_MORE},
    {"Frame rate", "60 or 30.", COLO_ROW_LIST, &S_RES},
    {"Brightness", "", COLO_ROW_LIST, &S_AA},
    {"Sharpening", "", COLO_ROW_LIST, &S_AA},
    {"Colour", "", COLO_ROW_LIST, &S_AA},
    {"Show the clock", "", COLO_ROW_SWITCH, &S_MORE},
};
static const ColoSettingRow sound_rows[] = {
    {"Music", "The music's volume.", COLO_ROW_SLIDER, &S_VOL},
    {"Reset to defaults", "Every setting back to how it was.", COLO_ROW_ACTION, &S_HD},
};
const char* colo_settings_page_name(int page) { static const char* n[] = {"Display", "Graphics", "Sound", "Shaders", "Co-op"}; return n[page]; }
int colo_settings_rows(int page) { return page == COLO_SETTINGS_SHADERS ? colo_shaderpage_rows() : page == 0 ? 10 : page == 2 ? 2 : 0; }
const ColoSettingRow* colo_settings_row(int page, int i)
{
    if (page == COLO_SETTINGS_SHADERS) return colo_shaderpage_row(i);
    if (page == 0 && i < 10) return &display[i];
    if (page == 2 && i < 2) return &sound_rows[i];
    return NULL;
}
int colo_settings_set(const ColoSettingRow* row, int value) { return row->s->set(value); }
int colo_settings_kept(void) { return 1; }

/* ---- the saves: three */
static ColoCardSlot slots[3] = {
    {1, 1, 1734000000, "WES", "Lv. 34 Espeon, Umbreon, Quilava, Croconaw, Bayleef, Makuhita"},
    {2, 1, 1734600000, "RUI", "Lv. 12 Espeon, Umbreon"},
    {3, 1, 1733000000, "MICHAEL", "Lv. 48 Eevee, Teddiursa, Togepi"},
};
int colo_card_slot(void) { return 1; }
int colo_card_slots(ColoCardSlot* out, int max) { int n = max < 3 ? max : 3; memcpy(out, slots, sizeof *out * (size_t)n); return n; }
int colo_card_free_slot(void) { return 4; }
int colo_card_use_slot(int n) { (void)n; return 1; }
u32 gamedatasaveGetStatus(void* save, s32 kind) { (void)save; (void)kind; return 1; }
s32 fn_801D0748(s32 kind, s32 work, s32 chan) { (void)kind; (void)work; (void)chan; return 3; }
s32 memcardTaskCall(s32 kind, s32 type, s32 arg) { (void)kind; (void)type; (void)arg; return 3; }
void savedataCreate(u32 save, const void* name) { (void)save; (void)name; }
/* the title's thread waits on the list: each wait is a frame of the test's (harness.c saves_frame) */
void _threadSwitch(void) { retrace++; saves_frame(); }
void GSthreadSwitch(void) { retrace++; saves_frame(); }
