/* The settings changed on the game's own Settings screen, kept per game in <game folder>/ingame.txt, one line each:
 * id=value|KEY=VALUE (the launcher's id and value, then the game's variable). Written by the game at each change
 * (host/settings.c), read by it at each start after launcher.env and before settings.txt (host/main.c), so a settings.txt
 * line still wins; the Orre Launcher reads it too (launcher/src/host/ui/sharedsettings.h) and drops an entry when the player
 * changes that setting there. Header only: both games and the launcher build it, and test it on the host. */
#ifndef COLO_INGAME_H
#define COLO_INGAME_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IG_MAX 64
typedef struct { char id[32], value[32], env[192]; } IgEntry;
typedef struct { int n; IgEntry e[IG_MAX]; } IgList;

static inline int ig_find(const IgList* l, const char* id)
{
    for (int i = 0; i < l->n; i++) if (!strcmp(l->e[i].id, id)) return i;
    return -1;
}
static inline void ig_put(IgList* l, const char* id, const char* value, const char* env)
{
    int i = ig_find(l, id);
    if (i < 0) { if (l->n >= IG_MAX) return; i = l->n++; }
    snprintf(l->e[i].id, sizeof l->e[i].id, "%s", id);
    snprintf(l->e[i].value, sizeof l->e[i].value, "%s", value);
    snprintf(l->e[i].env, sizeof l->e[i].env, "%.*s", (int)strcspn(env, "\n"), env);
}
static inline int ig_del(IgList* l, const char* id)
{
    const int i = ig_find(l, id);
    if (i < 0) return 0;
    memmove(&l->e[i], &l->e[i + 1], sizeof l->e[0] * (size_t)(--l->n - i));
    return 1;
}

/* 1 when the file (or the .tmp a stopped save left) was there */
static inline int ig_load(const char* path, IgList* l)
{
    l->n = 0;
    FILE* f = fopen(path, "r");
    if (!f) {
        char tmp[400];
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        f = fopen(tmp, "r");
    }
    if (!f) return 0;
    char line[300];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char* v = strchr(line, '=');
        if (line[0] == '#' || !v) continue;
        *v++ = 0;
        char* env = strchr(v, '|');
        if (env) *env++ = 0;
        ig_put(l, line, v, env ? env : "");
    }
    fclose(f);
    return 1;
}
static inline int ig_save(const char* path, const IgList* l)
{
    char tmp[400];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "w");
    if (!f) return 0;
    fputs("# Settings by id (id=value, then the game's variable). Written by the game and the launcher.\n", f);
    for (int i = 0; i < l->n; i++)
        fprintf(f, l->e[i].env[0] ? "%s=%s|%s\n" : "%s=%s%s\n", l->e[i].id, l->e[i].value, l->e[i].env);
    if (fclose(f)) return 0;
    remove(path);   /* (the Switch's rename doesn't replace a file) */
    return rename(tmp, path) == 0;
}

/* "On"/"Off" */
static inline int ig_onoff(const char* name) { return !strcmp(name, "On") ? 1 : !strcmp(name, "Off") ? 0 : -1; }
/* "Off" 0, "4x" 4; -1 for anything else */
static inline int ig_times(const char* name)
{
    if (!strcmp(name, "Off")) return 0;
    char* end;
    const long v = strtol(name, &end, 10);
    return end != name && !strcmp(end, "x") && v > 0 && v <= 16 ? (int)v : -1;
}
static inline int ig_number(const char* name, int lo, int hi)
{
    char* end;
    const long v = strtol(name, &end, 10);
    return end != name && !*end && v >= lo && v <= hi ? (int)v : -1;
}

/* The in-game screen's name of a value (settings.c, as src/game-settings.js reads them on a PC) as the launcher's value and
 * the game's variable. dir: the game's folder. 0: not a setting kept on the Switch (those its launcher hides: fullscreen,
 * monitor, V-Sync, shader warm-up), or a value the Switch has no choice for (120 fps). */
static inline int ig_convert(const char* dir, const char* id, const char* name, char value[32], char env[192])
{
    int v;
    if (!strcmp(id, "resolution")) {
        if (!strcmp(name, "Native")) { strcpy(value, "1"); strcpy(env, "SMS_GX_SCALE=1"); return 1; }
        if (!strcmp(name, "1.5x")) { strcpy(value, "auto"); strcpy(env, "SMS_GX_SCALE=1.5"); return 1; }
        v = ig_times(name);
        if (v < 2 || v > 6) return 0;
        snprintf(value, 32, "%d", v); snprintf(env, 192, "SMS_GX_SCALE=%d", v); return 1;
    }
    static const struct { const char *id, *key; } times[] = {{"msaa", "SMS_MSAA"}, {"anisotropic", "SMS_ANISO"}};
    for (int i = 0; i < 2; i++)
        if (!strcmp(id, times[i].id)) {
            if ((v = ig_times(name)) < 0) return 0;
            snprintf(value, 32, "%d", v); snprintf(env, 192, "%s=%d", times[i].key, v); return 1;
        }
    static const struct { const char *id, *key; } switches[] = {{"fxaa", "SMS_FXAA"}, {"overlay", "SMS_OVERLAY"}};
    for (int i = 0; i < 2; i++)
        if (!strcmp(id, switches[i].id)) {
            if ((v = ig_onoff(name)) < 0) return 0;
            snprintf(value, 32, "%s", v ? "true" : "false"); snprintf(env, 192, "%s=%d", switches[i].key, v); return 1;
        }
    if (!strcmp(id, "textures")) {
        if ((v = ig_onoff(name)) < 0) return 0;
        snprintf(value, 32, "%s", v ? "true" : "false");
        if (v) snprintf(env, 192, "SMS_TEXTURE_PACKS=%s/textures", dir); else strcpy(env, "SMS_TEXTURE_PACKS=0");
        return 1;
    }
    if (!strcmp(id, "brightness")) {
        if ((v = ig_number(name, 50, 200)) < 0) return 0;
        snprintf(value, 32, "%d", v); snprintf(env, 192, "SMS_GAMMA=%d.%02d", v / 100, v % 100); return 1;
    }
    static const struct { const char *id, *key; int lo; } numbers[] = {
        {"sharpen", "SMS_SHARPEN", 0}, {"volumeMaster", "COLO_VOLUME", 0}, {"volumeMusic", "COLO_MUSIC_VOLUME", 0}, {"volumeEffects", "COLO_SFX_VOLUME", 0}};
    for (int i = 0; i < 4; i++)
        if (!strcmp(id, numbers[i].id)) {
            if ((v = !strcmp(name, "Off") ? 0 : ig_number(name, numbers[i].lo, 100)) < 0) return 0;
            snprintf(value, 32, "%d", v); snprintf(env, 192, "%s=%d", numbers[i].key, v); return 1;
        }
    static const struct { const char *id, *name, *value, *env; } words[] = {
        {"aspect", "Keep", "keep", "SMS_ASPECT=keep"}, {"aspect", "Stretch", "stretch", "SMS_ASPECT=stretch"},
        {"aspect", "Whole Multiples", "integer", "SMS_ASPECT=integer"},
        {"frameRate", "30 fps", "30", "COLO_FPS=30"}, {"frameRate", "60 fps", "60", "COLO_FPS=60"},
        {"presentFilter", "Bilinear", "bilinear", "SMS_PRESENT_FILTER=bilinear"}, {"presentFilter", "Sharp", "sharp", "SMS_PRESENT_FILTER=sharp"},
        {"presentFilter", "Nearest", "nearest", "SMS_PRESENT_FILTER=nearest"}, {"presentFilter", "FSR 1", "fsr", "SMS_PRESENT_FILTER=fsr"},
        {"presentFilter", "NIS", "nis", "SMS_PRESENT_FILTER=nis"},
        {"switch.originalButtons", "Off", "0", "SMS_GX_SWITCH_BUTTONS=1"}, {"switch.originalButtons", "On", "1", "SMS_GX_SWITCH_BUTTONS=0"},
        {"switch.originalMenuSpeed", "Off", "0", "COLO_MENU_ANIM=2.5"}, {"switch.originalMenuSpeed", "On", "1", "COLO_MENU_ANIM=1"},
        {"fsrMode", "Native", "native", "SMS_FSR_MODE=native"}, {"fsrMode", "Quality", "quality", "SMS_FSR_MODE=quality"},
        {"fsrMode", "Balanced", "balanced", "SMS_FSR_MODE=balanced"}, {"fsrMode", "Performance", "performance", "SMS_FSR_MODE=performance"},
        {"fsrMode", "Ultra Performance", "ultraperformance", "SMS_FSR_MODE=ultraperformance"},
    };
    for (size_t i = 0; i < sizeof words / sizeof words[0]; i++)
        if (!strcmp(id, words[i].id) && !strcmp(name, words[i].name)) {
            snprintf(value, 32, "%s", words[i].value); snprintf(env, 192, "%s", words[i].env); return 1;
        }
    return 0;
}

/* The game: one change on its Settings screen. A value that isn't kept drops the setting's entry. */
static inline int ig_keep(const char* dir, const char* id, const char* name)
{
    static IgList l;
    char path[320], value[32], env[192];
    snprintf(path, sizeof path, "%s/ingame.txt", dir);
    ig_load(path, &l);
    if (ig_convert(dir, id, name, value, env)) ig_put(&l, id, value, env);
    else if (!ig_del(&l, id)) return 1;
    return ig_save(path, &l);
}

/* The game, at its start: the kept settings' variables, over launcher.env's */
static inline void ig_apply(const char* dir)
{
    static IgList l;
    char path[320];
    snprintf(path, sizeof path, "%s/ingame.txt", dir);
    ig_load(path, &l);
    for (int i = 0; i < l.n; i++) {
        char* v = strchr(l.e[i].env, '=');
        if (!v) continue;
        *v++ = 0;
        setenv(l.e[i].env, v, 1);
    }
}
#endif
