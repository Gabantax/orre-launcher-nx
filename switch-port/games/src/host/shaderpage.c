/* The Shaders page of the in-game Settings screen: on or off, the packs on the SD card, how strong, the chosen pack's own options,
 * the frame rate guard and "Load again". The packs themselves: ext/sms_gx/src/gx_shaderpack.cpp. */
#include "colo.h"
#include "horizon.h"
#include "i18n.h"
#include "shaderpage.h"
#include "../ext/sms_gx/src/gx_shaderpack.h"
#include <stdio.h>
#include <string.h>

void colo_shaderpack_paths(const char** packs, const char** choices, int* game)
{
    *packs = ORRE_DIR "/shaderpacks";
    *choices = COLO_SWITCH_DIR "/shaderpack.txt";
#if defined(COLO_XD) && COLO_XD
    *game = 1;
#else
    *game = 0;
#endif
}

enum { STRENGTH_STEP = 5, OPTIONS = 8 };

static int two(void) { return 2; }
static int one(void) { return 1; }
static int zero(void) { return 0; }
static int has_pack(void) { return shaderpack_chosen() > 0; }
static const char* onoff(int v) { return v ? "On" : "Off"; }

/* off and on again brings the same pack back; choosing a pack turns it on */
static int has_packs(void) { return shaderpack_count() > 1; }
static int power_set(int v) { shaderpack_choose(v ? shaderpack_last() : 0); return 1; }
static const PortSetting power = {"pack.on", 0, 0, "", "", 0, has_packs, two, onoff, has_pack, power_set};

static int pack_count(void) { return has_packs() ? shaderpack_count() - 1 : 1; }
static const char* pack_name(int v) { return has_packs() ? shaderpack_name(v + 1) : i18n_tr("Off"); }   /* (never translated) */
static int pack_get(void) { return has_packs() ? shaderpack_last() - 1 : 0; }
static int pack_set(int v) { if (!has_packs()) return 0; shaderpack_choose(v + 1); return 1; }
static const PortSetting pack = {SHADERPAGE_PACK, 0, 0, "", "", 0, NULL, pack_count, pack_name, pack_get, pack_set};

static int strength_count(void) { return 100 / STRENGTH_STEP + 1; }
static int strength_get(void) { return (shaderpack_strength() + STRENGTH_STEP / 2) / STRENGTH_STEP; }
static int strength_set(int v) { shaderpack_set_strength(v * STRENGTH_STEP); return 1; }
static const char* strength_name(int v)
{
    static char t[8];
    snprintf(t, sizeof t, "%d", v * STRENGTH_STEP);
    return t;
}
static const PortSetting strength = {"pack.strength", 0, 0, "", "", 0, has_pack, strength_count, strength_name, strength_get, strength_set};

static int guard_set(int v) { shaderpack_set_guard(v); return 1; }
static const PortSetting guard = {"pack.guard", 0, 0, "", "", 0, has_pack, two, onoff, shaderpack_guard, guard_set};

static int has_world(void) { return has_pack() && shaderpack_has_world(); }
static int world_set(int v) { shaderpack_set_world(v); return 1; }
static const PortSetting world = {"pack.world", 0, 0, "", "", 0, has_world, two, onoff, shaderpack_world, world_set};

static const char* reload_name(int v) { (void)v; return "Load"; }
static int reload_set(int v) { (void)v; shaderpack_reload(); return 1; }
static const PortSetting reload = {"pack.reload", 0, 0, "", "", 0, NULL, one, reload_name, zero, reload_set};

/* (a PortSetting's functions take no row: one set of them for each option there can be) */
#define OPTION(N)                                                                                       \
    static int has_##N(void) { return shaderpack_options() > N; }                                       \
    static int count_##N(void) { return shaderpack_option_count(N); }                                   \
    static int get_##N(void) { return shaderpack_option_get(N); }                                       \
    static int set_##N(int v) { shaderpack_option_set(N, v); return 1; }                                \
    static const char* name_##N(int v) { static char t[32]; shaderpack_option_name(N, v, t, sizeof t); return t; }
OPTION(0) OPTION(1) OPTION(2) OPTION(3) OPTION(4) OPTION(5) OPTION(6) OPTION(7)
#define ROW(N) {"pack.option" #N, 0, 0, "", "", 0, has_##N, count_##N, name_##N, get_##N, set_##N}
static const PortSetting option[OPTIONS] = {ROW(0), ROW(1), ROW(2), ROW(3), ROW(4), ROW(5), ROW(6), ROW(7)};

/* what the pack is and how it does, under the rows */
static const char* pack_hint(void)
{
    static char t[640];
    ShaderPackStatus s;
    shaderpack_status(&s);
    if (s.state == SHADERPACK_FAILED) return s.error[0] ? (snprintf(t, sizeof t, "%s", s.error), t) : "";
    if (s.state == SHADERPACK_STOPPED) {
        snprintf(t, sizeof t, i18n_trf("The game stopped while this pack was tried, so it is off now: %s"), s.error);
        return t;
    }
    if (shaderpack_count() <= 1) return "No packs found. Put them on the SD card, one folder each: switch/orre-launcher/shaderpacks";
    const int c = shaderpack_chosen();
    if (!c) return "Changes the finished picture: colours, an old TV, outlines. Hold Y to see the game without this menu.";
    int n = snprintf(t, sizeof t, "%s", i18n_tr(shaderpack_about(c)));
    if (shaderpack_author(c)[0] && n < (int)sizeof t) n += snprintf(t + n, sizeof t - (size_t)n, "%s(%s)", n ? " " : "", shaderpack_author(c));
    if (n >= (int)sizeof t) return t;
    const char* sep = n ? "  ·  " : "";
    if (s.state == SHADERPACK_LOADING) snprintf(t + n, sizeof t - (size_t)n, "%s%s", sep, i18n_tr("Getting ready..."));
    else if (s.state == SHADERPACK_AWAY) snprintf(t + n, sizeof t - (size_t)n, "%s%s", sep, i18n_tr("Resting: the game needs the time here."));
    else if (s.ms > 0) {
        n += snprintf(t + n, sizeof t - (size_t)n, "%s", sep);
        if (n < (int)sizeof t) snprintf(t + n, sizeof t - (size_t)n, i18n_trf("Costs %.1f ms of the 16.7 a picture has."), (double)s.ms);
    }
    return t;
}

static const char* power_hint(void)
{
    ShaderPackStatus s;
    shaderpack_status(&s);
    return s.state == SHADERPACK_STOPPED ? pack_hint() : "Off: the game's own picture. The chosen pack stays for when you turn it on again.";
}

/* [on/off] pack [strength [3D effects] options... frame rate first] read again */
int colo_shaderpage_rows(void) { return has_packs() + 2 + (has_pack() ? 2 + has_world() + shaderpack_options() : 0); }

const ColoSettingRow* colo_shaderpage_row(int i)
{
    static ColoSettingRow rows[6 + OPTIONS];
    const int n = colo_shaderpage_rows();
    if (i < 0 || i >= n || n > 6 + OPTIONS) return NULL;
    ColoSettingRow* r = &rows[i];
    if (i == n - 1) {
        *r = (ColoSettingRow){"Read the packs again", "For makers: after a change to a pack on the SD card, without leaving the game.", COLO_ROW_ACTION, &reload};
        return r;
    }
    int at = i - has_packs();   /* 0: the pack's row */
    if (at < 0) *r = (ColoSettingRow){"Shaders", power_hint(), COLO_ROW_SWITCH, &power};
    else if (at == 0) *r = (ColoSettingRow){"Shader pack", pack_hint(), COLO_ROW_LIST, &pack};
    else if (at == 1) *r = (ColoSettingRow){"Strength", "How much of the pack is mixed into the picture. Hold Y to see the game without this menu.", COLO_ROW_SLIDER, &strength};
    else if (at == 2 && has_world())
        *r = (ColoSettingRow){"3D effects", "This pack's reflections and shadows in the 3D picture, under menus and texts. They cost the most: off, the rest of the pack stays.", COLO_ROW_SWITCH, &world};
    else if (i == n - 2)
        *r = (ColoSettingRow){"Frame rate first", "Fades the pack out where the game would drop frames because of it, and back in afterwards.", COLO_ROW_SWITCH, &guard};
    else {
        const int o = at - 2 - has_world(), c = shaderpack_option_count(o);
        *r = (ColoSettingRow){shaderpack_option_label(o), "An option of this pack. Hold Y to see the game without this menu.",
                              c == 2 ? COLO_ROW_SWITCH : c > 6 ? COLO_ROW_SLIDER : COLO_ROW_LIST, &option[o]};
    }
    return r;
}

int colo_shaderpage_owns(const char* id) { return !strncmp(id, "pack.", 5); }

unsigned colo_shaderpage_state(void)
{
    ShaderPackStatus s;
    shaderpack_status(&s);
    unsigned h = 2166136261u;
    h = (h ^ (unsigned)s.state) * 16777619u;
    h = (h ^ (unsigned)(s.ms * 10 + 0.5f)) * 16777619u;
    for (const char* p = s.error; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    return h;
}

void colo_shaderpage_leave(void) { shaderpack_save(); }
