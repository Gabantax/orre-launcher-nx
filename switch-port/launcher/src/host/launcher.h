/* The launcher on the Switch (launcher.c): what switch-port/launcher/gen.js takes from the launcher (src/) and writes
 * as launcher_data.c. */
#ifndef COLO_LAUNCHER_H
#define COLO_LAUNCHER_H
#ifdef __SWITCH__

/* a choice: the launcher's value, its label, and what it sets for the game (KEY=VALUE lines) */
typedef struct { const char* value; const char* label; const char* env; } LOpt;
enum { LK_SWITCH, LK_SELECT, LK_RANGE };
typedef struct {
    const char* id;       /* the launcher's setting (port.js normalizeSettings) */
    const char* label;
    const char* help;
    const char* group;    /* the heading it is under */
    unsigned char kind;
    unsigned char launcher_only;   /* the launcher's own setting: nothing for the game */
    short nopts, def;
    short lock;           /* the Switch's value, held until the override row is on (-1: free) */
    const LOpt* opts;
    short dep;            /* the row it only matters with (renderer.js renderDependents), -1: none */
    unsigned dep_mask;    /* that row's options that enable it */
} LRow;
typedef struct { const char* name; short first, n; } LTab;
typedef struct { const char* version; const char* date; const char* title; const char* game_version; const char* launcher; const char* game; } LRelease;
typedef struct { const char* id; const char* label; } LReason;
/* a part of the randomizer's run (src/randomizer.js): a row that sets an option bit (generation 0), one of the game's own
 * generations (1), or a later one (4, 6 or 7: the generation whose Pokémon row it needs in the game; the fifth's is 6) */
typedef struct { const char* id; unsigned bit; int generation; } LRandBit;
/* a game of the launcher's (src/games.js), its picker tab's lines (src/index.html) and its NRO on the SD card (switch.json) */
typedef struct { const char *id, *name, *short_name, *title, *disc_id, *tab_small, *tab_strong, *tab_subtitle, *nro; } LGame;
typedef struct {
    const char *launcher_version, *shown_version, *game_pin, *decomp_pin, *colosseum_commit, *xd_commit, *eyebrow, *home_title, *ready, *play, *settings, *saves_title, *saves_intro,
        *saved_games, *backup_saves, *restore_saves, *restore_pick, *changelog_title, *changelog_subtitle, *brand, *about;
} LStrings;
typedef struct { unsigned sheet, group, group_line, row_line, text, label, muted, title, tab, tab_active, tab_active_bg, nav, toggle_on, toggle_off, focus; } LColors;
typedef struct { unsigned backdrop, topbar, launch_from, launch_to, play, play_text, play_shadow; LColors light, dark; } LPalette;

extern const LRow lnc_rows[];
extern const LTab lnc_tabs[];
extern const int lnc_ntabs, lnc_nrows;
extern const char* const lnc_override_id;   /* the row that frees the held ones */
extern const char* const lnc_locked_note;
extern const short lnc_env_order[];   /* the order the rows' variables are written in: the one that wins last */
extern const LRelease lnc_releases[];
extern const int lnc_nreleases;
extern const LStrings lnc_str;
extern const LPalette lnc_pal;
extern const char* const lnc_autobackup_label;
extern const char* const lnc_autobackup_help;
extern const LRandBit lnc_rand[];
extern const int lnc_nrand, lnc_rand_parts, lnc_rand_game_gens;
extern const int lnc_generations;   /* the game reads COLO_POKEMON_PACKS: the later generations' rows are there */
extern const unsigned char lnc_relearner_bin[];   /* the Move Relearner's file of Pokémon alone (gen.js: pokemon-packs.js compile) */
extern const int lnc_relearner_len;
/* a button prompt icon (src/prompts.js icon): its kind (0 empty, 1 face, 2 shoulder, 3 trigger, 4 pill, 5 stick, 6 d-pad,
 * 7 none), text, fill and ink (0xRRGGBB, -1: none), PlayStation symbol (1 cross, 2 circle, 3 square, 4 triangle) and
 * d-pad direction (0 up, 1 down, 2 left, 3 right); a style's strip of them (prompts.js CELLS) */
typedef struct { int kind; const char* text; int fill, ink, symbol, dir; } LPromptIcon;
typedef struct { const char* style; LPromptIcon cells[14]; } LPromptStrip;
extern const LPromptStrip lnc_prompts[];
extern const int lnc_nprompts;
extern const char* const lnc_prompts_stamp;
extern const LGame lnc_games[];
extern const int lnc_ngames;
extern const char* const lnc_switch_label;   /* the other game's pill ("Switch ›") */
extern const LReason lnc_reasons[];
extern const int lnc_nreasons;
extern const int lnc_extra_cp[];
extern const int lnc_nextra;
extern const unsigned char lnc_mark_rgba[];
extern const int lnc_mark_w, lnc_mark_h;
extern const unsigned char lnc_bg_colosseum_z[], lnc_bg_xd_z[];
extern const unsigned int lnc_bg_colosseum_z_size, lnc_bg_colosseum_rgba_size, lnc_bg_xd_z_size, lnc_bg_xd_rgba_size;
extern const int lnc_bg_colosseum_w, lnc_bg_colosseum_h, lnc_bg_xd_w, lnc_bg_xd_h;
/* the Play page's stage (gen.js: src/play-stage.js for this screen): for chosen game g and logo shape k (width / height
 * a0 + k / steps, n of them), lnc_stage[((g * n + k) * ngames + game) * 4] is that game's logo {cx, cy, w, h} and
 * lnc_stage_headline[(g * n + k) * 3] the headline {cx, top, max width}; and the Play panel it was worked out for */
typedef struct { float a0; int steps, n; float play_left, play_right, play_top, play_height; } LStage;
extern const float lnc_stage[], lnc_stage_headline[];
extern const LStage lnc_stage_info;

#endif
#endif
