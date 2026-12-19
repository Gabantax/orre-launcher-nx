/* The minimal port's whole "launcher" (./setup.sh minimal): a text menu before the game, and the few functions the game's patches
 * call in the launcher, all answering "no online". No PC launcher code, no JavaScript, no generated files.
 * The choices go to launcher.env (port patch 39 reads it, then settings.txt, where a line wins). A new setting is one row below. */
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "horizon.h"

typedef struct { const char* name; const char* key; int n, def; const char* value[5]; const char* label[5]; } Row;
static const Row rows[] = {
    {"Resolution",          "SMS_GX_SCALE",      4, 0, {"", "1", "1.5", "2"}, {"auto", "480p", "720p", "960p"}},
    {"Widescreen",          "COLO_WIDESCREEN",   2, 0, {"auto", "0"}, {"on", "off"}},
    {"Frames per second",   "COLO_FPS",          2, 0, {"60", "30"}, {"60", "30"}},
    {"Anti-aliasing",       "SMS_MSAA",          3, 0, {"0", "2", "4"}, {"off", "2x", "4x"}},
    {"Anisotropic filter",  "SMS_ANISO",         2, 0, {"4", "1"}, {"4x", "off"}},
    {"Master volume",       "COLO_VOLUME",       5, 4, {"0", "25", "50", "75", "100"}, {"0 %", "25 %", "50 %", "75 %", "100 %"}},
    {"Music",               "COLO_MUSIC_VOLUME", 5, 4, {"0", "25", "50", "75", "100"}, {"0 %", "25 %", "50 %", "75 %", "100 %"}},
    {"Sound effects",       "COLO_SFX_VOLUME",   5, 4, {"0", "25", "50", "75", "100"}, {"0 %", "25 %", "50 %", "75 %", "100 %"}},
    {"Skip intro movies",   "COLO_SKIP_MOVIES",  2, 0, {"0", "1"}, {"no", "yes"}},
    {"Renderer",            "SMS_GX_BACKEND",    2, 0, {"opengl", "deko3d"}, {"OpenGL", "deko3d (experimental)"}},
};
#define NROWS ((int)(sizeof rows / sizeof rows[0]))

/* KEY=VALUE files: calls line(key, value) for each */
static void read_env(const char* path, void (*line)(const char*, const char*, int*), int* out)
{
    FILE* f = fopen(path, "r");
    if (!f) return;
    char l[512];
    while (fgets(l, sizeof l, f)) {
        char* e = strchr(l, '=');
        if (l[0] == '#' || !e) continue;
        *e = 0;
        e[1 + strcspn(e + 1, "\r\n")] = 0;
        line(l, e + 1, out);
    }
    fclose(f);
}
static void take_choice(const char* k, const char* v, int* choice)
{
    for (int i = 0; i < NROWS; i++)
        if (!strcmp(k, rows[i].key))
            for (int o = 0; o < rows[i].n; o++) if (!strcmp(v, rows[i].value[o])) choice[i] = o;
}
static void take_fixed(const char* k, const char* v, int* fixed)
{
    (void)v;
    for (int i = 0; i < NROWS; i++) if (!strcmp(k, rows[i].key)) fixed[i] = 1;
}
static void save(const int* choice)
{
    FILE* f = fopen(COLO_SWITCH_DIR "/launcher.env", "w");
    if (!f) return;   /* (no card to write: the game's defaults) */
    for (int i = 0; i < NROWS; i++)
        if (rows[i].value[choice[i]][0]) fprintf(f, "%s=%s\n", rows[i].key, rows[i].value[choice[i]]);
    fclose(f);
}

int colo_switch_launcher(void)
{
    int choice[NROWS], fixed[NROWS] = {0}, at = 0, result = -1;
    for (int i = 0; i < NROWS; i++) choice[i] = rows[i].def;
    mkdir(COLO_SWITCH_DIR, 0755);
    read_env(COLO_SWITCH_DIR "/launcher.env", take_choice, choice);
    read_env(COLO_SWITCH_DIR "/settings.txt", take_fixed, fixed);
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    consoleInit(NULL);
    while (result < 0 && appletMainLoop()) {
        padUpdate(&pad);
        const u64 down = padGetButtonsDown(&pad);
        if (down & HidNpadButton_AnyUp) at = (at + NROWS) % (NROWS + 1);
        if (down & HidNpadButton_AnyDown) at = (at + 1) % (NROWS + 1);
        if (at < NROWS && (down & (HidNpadButton_AnyRight | HidNpadButton_A))) choice[at] = (choice[at] + 1) % rows[at].n;
        if (at < NROWS && (down & HidNpadButton_AnyLeft)) choice[at] = (choice[at] + rows[at].n - 1) % rows[at].n;
        if ((down & HidNpadButton_Plus) || (at == NROWS && (down & HidNpadButton_A))) result = 1;
        if (down & (HidNpadButton_B | HidNpadButton_Minus)) result = 0;
        consoleClear();
#ifdef COLO_XD
        printf("\n  Pokemon XD: Gale of Darkness\n\n");
#else
        printf("\n  Pokemon Colosseum\n\n");
#endif
        for (int i = 0; i < NROWS; i++)
            printf("  %c %-22s %s%s\n", at == i ? '>' : ' ', rows[i].name, rows[i].label[choice[i]], fixed[i] ? "   (set in settings.txt)" : "");
        printf("\n  %c Start game\n\n  Up/Down select   Left/Right change   + start   B quit\n", at == NROWS ? '>' : ' ');
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
    if (result == 1) save(choice);
    else colo_horizon_release();   /* no game ran: the next NRO needs its memory */
    return result == 1;
}

/* ---- what the game's patches ask the launcher for: there is no online here */
int colo_switch_session = 1;
int colo_switch_session_key(const char* line) { (void)line; return 0; }
void colo_switch_online_join(void) {}
void colo_switch_net_thread(const char* name) { (void)name; }
int colo_switch_coop_linked(void) { return 0; }
int colo_switch_coop_send(const char* text) { (void)text; return 0; }
int colo_switch_coop_poll(char* line, size_t line_size, char* data, size_t data_size)
{
    (void)line; (void)line_size; (void)data; (void)data_size;
    return 0;
}
