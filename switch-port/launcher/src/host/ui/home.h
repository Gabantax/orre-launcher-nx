/* The menu (Switch only): title screen, main menu and Settings, in the manner of a console's music player: the black
 * column on the left (the game's cover, its name, the save, a description), a numbered list on the right, the game's
 * place in 3D behind it, a gold line under the chosen thing, the controller's buttons only in the foot line. All of it
 * drawn here (skin.h, widgets.h); from the player's disc come only the game's logo and, on the title screen, its Pokémon
 * (titlestage.h's models). COLO_LAUNCHER_UI=classic in the shown game's settings.txt gives the pages from before; the
 * other pages are those for now. Included by launcher.c after the pages it calls into; draw() asks nui_here() and calls
 * nui_draw() instead. */

enum { I_TILE = 420 };   /* a way to a page, or (arg -1) the title screen's A; beside launcher.c's I_* kinds */

static struct {
    int on, xd;
    const LData* of;     /* whose settings.txt */
    int menu;            /* 0 the title screen, 1 the main menu (after A) */
    int sel;             /* the main menu's focus, kept while away */
    int shown;           /* which screen last frame: 0 title, 1 menu, 2 settings */
    double since, last;
    int first;           /* settings: the list's first row */
    float drag;
    int style;           /* the main menu's and Settings' look: 0 All-Stars (tiles, plain rows), 1 Let's Go (home_letsgo.h) */
    float out[9];        /* Let's Go: how far each menu bar has slid out */
    float slide;         /* All-Stars: where the row of tiles is (eases to the chosen one) */
} nui;


/* the shown game's switch, once for each game */
static void nui_ready(void)
{
    if (nui.of == ld) return;
    nui.of = ld;
    nui.xd = !strcmp(gm->id, "xd");
    nui.on = 1;
    FILE* f = fopen(gpath("/settings.txt"), "r");
    if (f) {
        char l[1024];
        nui.style = 0;
        while (fgets(l, sizeof l, f)) {
            if (!strncmp(l, "COLO_LAUNCHER_UI=classic", 24)) nui.on = 0;
            if (!strncmp(l, "COLO_LAUNCHER_MENU=letsgo", 25)) nui.style = 1;   /* (else allstars, the default) */
        }
        fclose(f);
    }
    if (nui.on) slots_list();   /* (the Play panel says which save is played) */
}
/* each frame before C is taken: the skin for the shown game; ld->pal follows it */
static const LPalette* nui_classic_pal[2];
/* why: nui_place (and nui_prepare_other, for the other game) read card-slot from the SD card every frame, 4-43 ms in most
 * slow frames of the console's menu (2026-12-23 HW log, "place: the save's path"). While the launcher runs only it writes
 * card-slot (slot_use; no game runs beside it), so a game's path is read again only after a slot_use; a new start reads
 * each once. Kept per game (gctx), so a game switch takes the other game's own. */
static const char* nui_save_path(const typeof(*gm)* g)
{
    static char save[2][460];
    static unsigned writes[2];
    static int read[2];
    const int k = g == &gctx[1];
    if (!read[k] || writes[k] != card_slot_writes) {
#ifdef ORRE_LAUNCHER
        save_dat_path_of(g, save[k], sizeof save[k]);
#else
        save_dat_path(save[k], sizeof save[k]);   /* (one game: gm) */
#endif
        writes[k] = card_slot_writes; read[k] = 1;
    }
    return save[k];
}
/* The file of the disc's Pokémon's models as Settings → Pokémon models says for a game ("original": none), for its title */
static void nui_looks(const char* own, int xd)
{
    char f[300] = "";
    if (!strcmp(own, "3ds") || !strcmp(own, "pbr")) snprintf(f, sizeof f, ORRE_DIR "/generations/own-%s.bin", own);
    mapbg_looks(xd, f);
}
#ifdef ORRE_LAUNCHER
static void nui_looks_other(const LGameCtx* g)   /* (the game not shown: from its launcher.txt) */
{
    char path[400], line[256], own[16] = "";
    snprintf(path, sizeof path, "%s/launcher.txt", g->dir);
    FILE* f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) sscanf(line, "ownModels=%15s", own);
    if (f) fclose(f);
    nui_looks(own, !strcmp(g->id, "xd"));
}
#endif
/* The Orre Launcher: the other game's title made beside the shown one (model/mapbg.c mapbg_prepare), from 1.5 s after
 * the shown one came up (its start isn't slowed), or at once while a switch waits for it; its disc looked for once.
 * Then the switch (Y) shows it at once. gsw_other_ready: launcher.c's game switch waits for it. */
static void nui_prepare_other(double t)
{
#ifdef ORRE_LAUNCHER
    static char iso[2][512]; static int looked[2];
    if (ngctx < 2 || page != P_PLAY) { mapbg_hold(0); return; }
#ifdef PF_S
    if (pf_busy()) return;   /* (why: Play's fade: the launcher is leaving, the other title's 60-360 ms frames would only make the fade jerk) */
#endif
    const int o = gm == &gctx[0] ? 1 : 0;
    if (!looked[o]) { looked[o] = 1; if (!disc_in(gctx[o].dir, iso[o], sizeof iso[o])) iso[o][0] = 0; }
    const char* save = nui_save_path(&gctx[o]);
    static TitleHeroSpec hero;   /* (read once a switch: two small files) */
    static int hero_of = -1;
    if (hero_of != o) { title_hero_other(&gctx[o], &hero); nui_looks_other(&gctx[o]); hero_of = o; }
    gsw_other_ready = mapbg_prepare(ren, !strcmp(gctx[o].id, "xd"), iso[o], gctx[o].dir, save, !nui.menu, &TITLE_HERO, &hero, sizeof hero, t, px);
    mapbg_hold(!mapbg_revealed() && !gsw_other_ready);   /* (at the start: both titles are made behind the black, then the first fades in) */
#else
    (void)t;
#endif
}
static int nui_place(double t)   /* (model/mapbg.c) */
{
    if (disc_problem || applet_mode || !disc[0]) return 0;
    frame_step("page");   /* (why: the slow-frame line names the place's own steps apart, 2026-12-23: "page 39" before it) */
    const char* save = nui_save_path(gm);
    frame_step("place: the save's path");
    mapbg_generations(ORRE_DIR "/generations");   /* (its later generations' Pokémon with their models: both games') */
    nui_looks(row_value("ownModels"), !strcmp(gm->id, "xd"));   /* (the disc's Pokémon with the models chosen) */
    mapbg_party(save);   /* (the title shows this save's party) */
    title_hero_push();   /* (and the hero Customize says the story is played as: titlehero.h) */
    /* (1 also while it is on its way: the shade alone until then, not the drifting rounds for a moment and then the place) */
    frame_step("place: party and hero");
    mapbg_step_hook(frame_step);   /* (its parts by name: "place: warm" ...) */
    /* why: the place's Pokémon move at 60 fps only while the title or the main menu is in front; behind a page (the
     * user, 2026-12-23: performance) and for the other game's title made unseen beside it, at their motion's own 30 fps,
     * skinned on every second frame. The time runs on the same: a page's change steps the pose by half a frame at most.
     * dexmodel_lerp back to 1 after it: the Pokédex's and the Story editor's models keep 60. */
    dexmodel_lerp = page == P_PLAY;
    const int up = mapbg_draw(ren, !strcmp(gm->id, "xd"), disc, gpath(""), t, 1, px);
    frame_step("place");
    dexmodel_lerp = 0;
    nui_prepare_other(t);
    dexmodel_lerp = 1;
    frame_step("other place");
    return up || mapbg_coming();   /* (1: the dark look, the only one now) */
}
static void nui_apply(void)
{
    nui_scene = nui_place;
    nui_ready();
    const int g = (int)(gm - gctx);
    if (!nui_classic_pal[g]) nui_classic_pal[g] = gm->d.pal;
    skin = nui.on ? &NUI_SKINS[nui.xd] : NULL;
    gm->d.pal = skin ? &skin->pal : nui_classic_pal[g];
    ui_soft = skin != NULL;
}
static int nui_here(void) { return nui.on && (page == P_PLAY || page == P_SETTINGS); }

/* ---------------------------------------------------------------- the title screen */
/* who stands on it: the game's own Pokémon, nothing else (which of titlestage.h's models, and where) */
static const struct { int actor; float x, y, turn, height; } NUI_STARS[2][2] = {
    {{1, -0.66f, 0, 0.42f, 0.98f}, {2, 0.66f, 0, -0.42f, 1.0f}},   /* Umbreon and Espeon */
    {{0, 0.02f, 0.02f, -0.22f, 0.88f}, {-1, 0, 0, 0, 0}},           /* Shadow Lugia */
};
static int nui_stars(int xd, double now, float in)
{
    TitleGame* t = &title_game[xd];
    const int tw = (int)(1280 * px), th = (int)(720 * px);
    if (!title_tex || title_tw != tw || title_th != th) {
        if (title_tex) SDL_DestroyTexture(title_tex);
        title_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, tw, th);
        if (!title_tex) return 0;
        SDL_SetTextureBlendMode(title_tex, SDL_BLENDMODE_BLEND);
        title_tw = tw; title_th = th;
    }
    DexActor actor[2];
    float foot[2][2], reach[2];
    int n = 0;
    for (int i = 0; i < 2 && NUI_STARS[xd][i].actor >= 0; i++) {
        const int a = NUI_STARS[xd][i].actor;
        float lo[3], hi[3];
        dexmodel_bounds(t->model[a], lo, hi);
        const float tall = hi[1] - lo[1], s = tall > 0 ? NUI_STARS[xd][i].height / tall : 0;
        const float c = cosf(NUI_STARS[xd][i].turn) * s, q = sinf(NUI_STARS[xd][i].turn) * s;
        const float mx = (lo[0] + hi[0]) / 2, mz = (lo[2] + hi[2]) / 2;
        float* m = actor[n].place;
        memset(m, 0, sizeof actor[n].place);
        m[0] = c; m[2] = -q; m[5] = s; m[8] = q; m[10] = c; m[15] = 1;
        m[12] = NUI_STARS[xd][i].x - (c * mx + q * mz);
        m[13] = NUI_STARS[xd][i].y - s * lo[1];
        m[14] = -(-q * mx + c * mz);
        actor[n].m = t->model[a];
        actor[n].seconds = now - t->since + i * 0.6;
        foot[n][0] = NUI_STARS[xd][i].x; foot[n][1] = 0;
        reach[n] = fminf((hi[0] - lo[0]) * s * 0.42f, NUI_STARS[xd][i].height * 0.55f);
        n++;
    }
    /* a camera swaying a little, coming closer at first */
    const float age = (float)(now - t->since);
    const float swing = 0.2f * sinf(age * 6.2831853f / 22), pitch = 0.05f + 0.03f * sinf(age * 6.2831853f / 15);
    const float dist = 2.95f * (1.25f - 0.25f * nui_ease(age / 2.5f));
    const float cy = cosf(swing), sy = sinf(swing), cp = cosf(pitch), sp = sinf(pitch);
    const float back[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -dist, 1};
    const float tilt[16] = {1, 0, 0, 0, 0, cp, sp, 0, 0, -sp, cp, 0, 0, 0, 0, 1};
    const float turn[16] = {cy, 0, sy, 0, 0, 1, 0, 0, -sy, 0, cy, 0, 0, 0, 0, 1};
    const float down[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -0.52f, 0, 1};
    float view[16], proj[16], vp[16];
    title_mul(view, back, tilt);
    title_mul(view, view, turn);
    title_mul(view, view, down);
    const float f = 1 / tanf(15 * 3.14159265f / 180), nz = 0.3f, fz = 40;
    memset(proj, 0, sizeof proj);
    proj[0] = f * 9 / 16; proj[5] = f; proj[10] = (fz + nz) / (nz - fz); proj[11] = -1; proj[14] = 2 * fz * nz / (nz - fz);
    if (!dexmodel_draw_scene(ren, title_tex, tw, th, view, proj, actor, n)) return 0;
    title_mul(vp, proj, view);
    for (int i = 0; i < n; i++) {   /* a pool of shade under each */
        SDL_Vertex v[25];
        int idx[72];
        v[0] = (SDL_Vertex){title_screen(vp, foot[i][0], 0, foot[i][1]), {0, 0, 0, (Uint8)(170 * in)}, {0, 0}};
        for (int q = 0; q < 24; q++) {
            const float a = q * 6.2831853f / 24;
            v[q + 1] = (SDL_Vertex){title_screen(vp, foot[i][0] + cosf(a) * reach[i], 0, foot[i][1] + sinf(a) * reach[i] * 0.7f), {0, 0, 0, 0}, {0, 0}};
            idx[q * 3] = 0; idx[q * 3 + 1] = q + 1; idx[q * 3 + 2] = (q + 1) % 24 + 1;
        }
        SDL_RenderGeometry(ren, NULL, v, 25, idx, 72);
    }
    SDL_SetTextureAlphaMod(title_tex, (Uint8)(255 * in));
    SDL_RenderCopyF(ren, title_tex, NULL, &(SDL_FRect){0, 30 * (1 - in), 1280, 720});
    return 1;
}

static void nui_title(float age)
{
    const NuiSkin* k = skin;
    const int cur = this_game();
    const double now = nui_clock();
    mapbg_title();   /* (the place's title shot, its Pokémon in it) */
    nui_backdrop(2);
    /* the place with its Pokémon: once it is up; a stand-in only when there will be none (switched off, or it failed),
     * never for the moment before it */
    const int placed = mapbg_up(nui.xd) || (disc[0] && !disc_problem && !applet_mode && mapbg_coming());
    if (placed && mapbg_coming() && !mapbg_revealed()) {   /* (still loading: black, then the whole title fades in once) */
        nui.since = now;
        fill(0, 0, 1280, 720, 0x000000, 255);
        item(I_TILE, -1, 0, 0, 1280, 720, 0);
        return;
    }
    if (!placed) { nui_disc(640, 430, 620, k->accent, 140); nui_disc(640, 430, 320, k->light, 110); }
    const char* why = applet_mode ? "Started from the Album: there isn't enough memory for the game. Hold R while starting a game to open the Homebrew Menu, and start the port from there."
                    : disc_problem;
    if (!why && disc[0] && !placed) {
        char dir[320];
        snprintf(dir, sizeof dir, "%s", gpath(""));
        title_poll(ren, nui.xd, disc, dir, now);
        float up;
        if (title_up(nui.xd, now, &up)) nui_stars(nui.xd, now, nui_ease(up / 0.6f));
    }
    for (int i = 0; i < 26 && !placed; i++) {   /* motes rising */
        const float s = (float)((i * 37 + 11) % 101) / 101;
        const float x = (float)((i * 197) % 1280), y = 720 - (float)fmod(s * 760 + now * (18 + 40 * s), 760.0);
        nui_disc(x, y, 4 + 9 * s, k->line, 150);
    }
    /* the logo and the prompt */
    const Art* a = &art[cur];
    const float drop = nui_ease(age / 0.5f);
    if (a->logo && a->aspect > 0) {
        const float tall = nui.xd ? 150 : 180, w = fminf(600, tall * a->aspect), h = w / a->aspect;
        const SDL_FRect r = {640 - w / 2, 28 - 60 * (1 - drop), w, h};
        if (a->logo_shadow) {
            const float m = 12.0f * r.w / a->logo_w;
            SDL_SetTextureAlphaMod(a->logo_shadow, (Uint8)(255 * drop));
            SDL_RenderCopyF(ren, a->logo_shadow, NULL, &(SDL_FRect){r.x - m, r.y - m + 3, r.w + 2 * m, r.h + 2 * m});
        }
        SDL_SetTextureAlphaMod(a->logo, (Uint8)(255 * drop));
        SDL_RenderCopyF(ren, a->logo, NULL, &r);
        SDL_SetTextureAlphaMod(a->logo, 255);
    } else nui_head(F_H1, 640, 90, C->text, 255, CENTER, ld->games[cur].name, 3);
    if (!why) {   /* the start: one line, spaced capitals, a soft shade under it, breathing (no buttons bar here) */
        const float pulse = 0.5f + 0.5f * sinf((float)fmod(now * 2.4, 6.2831853));
        const int a = (int)(255 * (0.45f + 0.55f * pulse) * nui_ease((age - 0.4f) / 0.6f));
        const char* go_line = TR("Press A to start");
        upper = 1; spacing = 6;
        for (int k = 0; k < 3; k++) nui_disc(640 + (k - 1) * 150, 640, 190, 0x000000, a * 70 / 255);   /* (a soft dark under it, no edge) */
        text_raw(F_H2, 642, 625, 0x000000, a * 150 / 255, CENTER, go_line);
        text_raw(F_H2, 640, 622, 0xffffff, a, CENTER, go_line);
        upper = 0; spacing = 0;
    }
    if (why) {   /* on a dark band, no box */
        const float h = text_wrap(F_BODY, 0, 0, 1080, 0, 0, why, 0);
        gradient(0, 560 - h / 2, 1280, 40, rgba(0x000000, 0), rgba(0x000000, 210), 1);
        fill(0, 600 - h / 2, 1280, h + 20, 0x000000, 210);
        wrap_center = 1;
        text_wrap(F_BODY, 100, 610 - h / 2, 1080, C->text, 255, why, 1);
        wrap_center = 0;
    }
    item(I_TILE, -1, 0, 0, 1280, 720, 0);   /* A, or a touch anywhere */
}

/* ---------------------------------------------------------------- the top line: what is playing */
/* a small note, drawn (the font has none), its foot at (x, mid) */
static void nui_note(float x, float mid, unsigned c)
{
    nui_box(x, mid + 1, 9, 7, 3.5f, c, 255);
    fill(x + 7, mid - 11, 2, 15, c, 255);
    nui_tri(x + 9, mid - 11, x + 15, mid - 6, x + 9, mid - 5, c, 255);
}
/* "song / game ♪" at the top right: the Jukebox's song, else the start screen's music while it is heard (its song is
 * named only when it is the one titlemusic.h plays by default), "Music off" when the music is switched off */
static void nui_now_playing(float room)
{
    char line[240] = "";
    unsigned ink = 0xffffff;
    if (jb_list && jb_playing >= 0 && jb_playing < jb_n && !jb_ended) {
        const int g = jb_album_shown();
        snprintf(line, sizeof line, "%s / %s", jb_list[jb_playing].name, g < ld->ngames ? ld->games[g].name : "");
    } else if (!title_music_enabled()) {
        snprintf(line, sizeof line, "%s", TR("Music off"));
        ink = NUI_DIM;
    } else if (tm.dev && __atomic_load_n(&tm.want, __ATOMIC_ACQUIRE)) {
        const char* game = "";
        for (int i = 0; i < ld->ngames; i++) if (!strcmp(ld->games[i].id, "colosseum")) game = ld->games[i].name;
        if (title_music_song) snprintf(line, sizeof line, "%s", game);
        else snprintf(line, sizeof line, TRF("Battle Mode Menu / %s"), game);   /* (TM_SONG: the Jukebox's name for it) */
    }
    if (!line[0]) return;
    if (room < 60) return;
    text_mid(F_BODY, 1230, 30, ink, 255, RIGHT, fit(F_BODY, line, room));
    if (ink == 0xffffff) nui_note(1238, 32, ink);
}

/* ---------------------------------------------------------------- the main menu */
static void nui_activate_home(int kind, int arg, int dir)
{
    (void)dir;
    if (kind != I_TILE) return;
    if (arg < 0) { nui.menu = 1; focus[P_PLAY] = 0; slots_list(); }   /* (the menu comes back on its entry: nui.sel) */
    else { nui.sel = focus[P_PLAY]; go(arg); }   /* (B comes back here; a tap moved the focus this turn, after the draw that keeps nui.sel) */
}

#define NUI_ENTRIES 8   /* the main menu: Play, then the seven places */
/* the other game chosen (Y): the main menu keeps its place, on the same tile or bar (launcher.c select_game) */
static void nui_keep_place(int f) { nui.sel = f >= 0 && f < NUI_ENTRIES ? f : 0; }
/* The main menu's directions. All-Stars: left and right along the tiles (to the ends); Let's Go: left to Play, right
 * back to the bars, up and down along them (round). 1: taken. */
static int nui_direction(int d)
{
    if (page != P_PLAY || !nui.on) return 0;
    if (!nui.menu) return 1;
    int f = focus[P_PLAY];
    if (nui.style == 1) {
        const int bars = NUI_ENTRIES - 1;   /* the focus: 0 Play, 1.. the bars */
        static int bar = 1;
        if (f) bar = f;
        if (d == D_LEFT) f = 0;
        else if (d == D_RIGHT) f = f ? f : bar;
        else if (d == D_UP) f = f > 1 ? f - 1 : bars;
        else if (d == D_DOWN) f = f < bars ? f + 1 : 1;
    } else if (d == D_LEFT && f > 0) f--;
    else if (d == D_RIGHT && f < NUI_ENTRIES - 1) f++;
    focus[P_PLAY] = f;
    return 1;
}

static const int NUI_PLACE[NUI_ENTRIES - 1] = {P_SAVES, P_POKEMON, P_POKEDEX, P_CUSTOMIZE, P_STORY, P_JUKEBOX, P_SETTINGS};
/* what each place is for: the column says it while its row is chosen */
static const char* nui_place_note(int p)
{
    switch (p) {
    case P_SAVES: return "Your saves on the SD card: choose the one that is played, back them up and bring a backup back.";
    case P_POKEMON: return "The party and every box of the save that is played, with each Pokémon's stats and moves.";
    case P_POKEDEX: return "Every Pokémon on your disc, as a model you can turn, with its moves, evolutions and cry.";
    case P_CUSTOMIZE: return "Your hero's colours and motions, and characters of your own to play as.";
    case P_STORY: return "Change the story's trainers, Shadow Pokémon and shops, and keep each version you make.";
    case P_JUKEBOX: return "Every song and sound effect on your disc, played here without starting the game.";
    default: return "How the game plays, looks and sounds, section by section. Changes count at the next Play.";
    }
}

/* a thick line, for the gear's teeth */
static void tri_line(float ax, float ay, float bx, float by, float t, unsigned c)
{
    const float dx = bx - ax, dy = by - ay, l = fmaxf(1, hypotf(dx, dy)), nx = -dy / l * t / 2, ny = dx / l * t / 2;
    nui_tri(ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, c, 255);
    nui_tri(ax + nx, ay + ny, bx - nx, by - ny, ax - nx, ay - ny, c, 255);
}
/* a small picture for a place, drawn white, s times its size (24 across at 1), its holes in colour hole */
static void nui_icon_s(int p, float cx, float cy, float s, unsigned hole)
{
    const unsigned c = 0xffffff;
#define Q(v) ((v) * s)
    switch (p) {
    case P_SAVES: nui_box(cx - Q(10), cy - Q(11), Q(20), Q(22), Q(4), c, 255); nui_box(cx - Q(6), cy - Q(11), Q(12), Q(8), Q(1), hole, 255); nui_box(cx - Q(6), cy + Q(2), Q(12), Q(9), Q(2), hole, 255); break;
    case P_POKEMON: nui_box(cx - Q(11), cy - Q(11), Q(22), Q(22), Q(11), c, 255); fill(cx - Q(11), cy - Q(1.5f), Q(22), Q(3), hole, 255); nui_box(cx - Q(4), cy - Q(4), Q(8), Q(8), Q(4), hole, 255); nui_box(cx - Q(2), cy - Q(2), Q(4), Q(4), Q(2), c, 255); break;
    case P_POKEDEX: nui_box(cx - Q(10), cy - Q(12), Q(20), Q(24), Q(4), c, 255); nui_box(cx - Q(6), cy - Q(8), Q(8), Q(8), Q(4), hole, 255); fill(cx - Q(6), cy + Q(3), Q(12), Q(2.5f), hole, 255); fill(cx - Q(6), cy + Q(7), Q(12), Q(2.5f), hole, 255); break;
    case P_CUSTOMIZE: nui_box(cx - Q(6), cy - Q(12), Q(12), Q(12), Q(6), c, 255); nui_blob(cx - Q(11), cy + Q(2), Q(22), Q(11), Q(11), Q(11), Q(3), Q(3), c, 255); break;
    case P_STORY: nui_box(cx - Q(12), cy - Q(9), Q(11.5f), Q(19), Q(2), c, 255); nui_box(cx + Q(0.5f), cy - Q(9), Q(11.5f), Q(19), Q(2), c, 255); break;
    case P_JUKEBOX: nui_box(cx - Q(9), cy + Q(3), Q(9), Q(8), Q(4), c, 255); nui_box(cx + Q(2), cy, Q(9), Q(8), Q(4), c, 255); fill(cx - Q(3), cy - Q(10), Q(3), Q(17), c, 255); fill(cx + Q(8), cy - Q(12), Q(3), Q(16), c, 255); fill(cx - Q(3), cy - Q(12), Q(14), Q(4), c, 255); break;
    default:
        for (int i = 0; i < 4; i++) {
            const float a = i * (float)M_PI / 4, dx = Q(11) * cosf(a), dy = Q(11) * sinf(a);
            tri_line(cx - dx, cy - dy, cx + dx, cy + dy, Q(5), c);
        }
        nui_box(cx - Q(8), cy - Q(8), Q(16), Q(16), Q(8), c, 255); nui_box(cx - Q(3.5f), cy - Q(3.5f), Q(7), Q(7), Q(3.5f), hole, 255); break;
    }
#undef Q
}
static void nui_icon(int p, float cx, float cy) { nui_icon_s(p, cx, cy, 1, skin->accent); }

/* the save that is played: its trainer (or number) and its line, for the menus */
static void nui_save_lines(char* name, size_t nn, char* detail, size_t dn)
{
    const SaveSlot* slot = NULL;
    for (int i = 0; i < nsslots; i++) if (sslots[i].active) slot = &sslots[i];
    if (slot && slot->has_save) {
        if (slot->trainer[0]) snprintf(name, nn, "%s", slot->trainer); else snprintf(name, nn, TRF("Save %d"), slot->n);
        snprintf(detail, dn, "%s", slot->detail);
    } else { snprintf(name, nn, "%s", TR("No saved game yet.")); detail[0] = 0; }
}

/* All-Stars: the main menu as a row of large picture tiles, the chosen one raised and framed, its name and what it is for
 * under the row (a console's game selection). Play's tile is the game's cover (its backdrop and logo), the places' are
 * the backdrop darkened with their picture drawn large. */
static void nui_tile(int i, int kind, int arg, float cx, float cy, float s, int on, int cur)
{
    const float x = cx - s / 2, y = cy - s / 2;
    if (on) { nui_box(x - 4, y - 4, s + 8, s + 8, 6, 0xffffff, 255); }
    else fill(x + 4, y + 8, s, s, 0x000000, 90);   /* (a shade under it) */
    if (!i) ui_game_cover(cur, x, y, s, 255);
    else {
        const Art* a = cur >= 0 && cur < 2 ? &art[cur] : NULL;
        if (a && a->bg && a->bg_w > 0 && a->bg_h > 0) {   /* the backdrop, each place a part of it */
            const int side = a->bg_h < a->bg_w ? a->bg_h : a->bg_w;
            const int step = (a->bg_w - side) / (NUI_ENTRIES - 1);
            SDL_RenderCopyF(ren, a->bg, &(SDL_Rect){step * i, (a->bg_h - side) / 2, side, side}, &(SDL_FRect){x, y, s, s});
            fill(x, y, s, s, 0x000000, 150);
        } else gradient(x, y, s, s, rgba(NUI_SKINS[nui.xd].tint0, 255), rgba(NUI_SKINS[nui.xd].tint1, 255), 1);
        nui_icon_s(arg, cx, cy - s * 0.06f, s / 80, 0x2a2a30);
        text_mid(F_BODY, cx, y + s - 22, 0xffffff, 255, CENTER, fit(F_BODY, page_name(arg), s - 20));
    }
    if (!on) fill(x, y, s, s, 0x000000, 80);
    item(kind, arg, x, y, s, s, 0);
}
static void nui_menu_allstars(float age)
{
    const int cur = this_game();
    nui_backdrop(0);
    if (!focus[P_PLAY] && nui.sel && age < 0.05f) focus[P_PLAY] = nui.sel;   /* back where it was */
    int sel = focus[P_PLAY];
    if (sel < 0 || sel >= NUI_ENTRIES) sel = 0;
    if (age < 0.05f) nui.slide = (float)sel;
    nui.slide += ((float)sel - nui.slide) * 0.25f;
    const float gap = 248, mid = 330;   /* the chosen tile in the middle, the others beside it */
    for (int i = 0; i < NUI_ENTRIES; i++) {
        const float d = i - nui.slide, cx = 640 + d * gap;
        const int kind = i ? I_TILE : I_PLAY, arg = i ? NUI_PLACE[i - 1] : 0;
        const int on = is_focused(kind, arg);
        const float s = on ? 236 : 200;
        nui_tile(i, kind, arg, cx, mid, s, on, cur);
    }
    if (focused_kind == I_TILE || focused_kind == I_PLAY) nui.sel = focus[P_PLAY];
    /* the chosen one's name and what it is for */
    char name[96], detail[200];
    nui_save_lines(name, sizeof name, detail, sizeof detail);
    /* (a place's tile: not the title's I_TILE -1, which is last frame's focus on the first frame after A; its name would be
     * PAGES[-1].name(), a call through whatever lies before the table: the jump to 0x0 seen in Citron) */
    const int place = focused_kind == I_TILE && focused_arg >= 0 && focused_arg < NPAGES;
    text_mid(F_H1, 640, 500, 0xffffff, 255, CENTER, place ? page_name(focused_arg) : ld->str->play);
    wrap_center = 1;
    if (place) text_wrap(F_BODY, 290, 534, 700, 0xc8c8cc, 255, nui_place_note(focused_arg), 1);
    else {
        char line[300];
        snprintf(line, sizeof line, "%s%s%s", name, detail[0] ? "  ·  " : "", detail);
        text_wrap(F_BODY, 290, 534, 700, 0xc8c8cc, 255, line, 1);
    }
    wrap_center = 0;
    /* the top: the game, and what plays */
    text_mid(F_LABEL, NUI_HINT_X, 30, 0xffffff, 255, LEFT, ld->games[cur].name);
    nui_now_playing(1230 - (NUI_HINT_X + text_width(F_LABEL, ld->games[cur].name) + 60));
}

/* A setting's description in w x h layout pixels: in `font`, smaller when it needs more lines than fit, and moving slowly
 * up to its end and back when even F_SMALL does (the longest German ones: 734 characters) */
static void help_draw(int font, float x, float y, float w, float h, unsigned c, const char* s)
{
    static char last[80];
    static double since;
    if (strncmp(last, s, sizeof last - 1)) { snprintf(last, sizeof last, "%s", s); since = nui_clock(); }
    /* (without the space under the last line) */
    float all = text_wrap(font, 0, 0, w, 0, 0, s, 0) - fonts[font].size * 0.3f;
    while (all > h && font > F_SMALL) { font--; all = text_wrap(font, 0, 0, w, 0, 0, s, 0) - fonts[font].size * 0.3f; }
    float up = 0;
    if (all > h) {
        const float way = all - h, wait = 4, speed = 12;   /* seconds at each end; pixels a second */
        const float t = (float)fmod(nui_clock() - since, 2 * wait + way / speed);
        up = t < wait ? 0 : fminf((t - wait) * speed, way);
    }
    const SDL_Rect clip = {(int)x, (int)y, (int)w + 8, (int)h};   /* (in layout pixels: SDL scales it; times px it lay off the text at 1080p) */
    SDL_RenderSetClipRect(ren, &clip);
    text_wrap(font, x, y - up, w, c, 255, s, 1);
    SDL_RenderSetClipRect(ren, NULL);
}
#include "home_letsgo.h"   /* the Let's Go look of the menu and Settings (COLO_LAUNCHER_MENU=letsgo) */

/* ---------------------------------------------------------------- Settings */
/* a row's value at the list's right end, in the CTRL_W tap() takes as the value (a touch's left half: "less"): its word,
 * thin arrows around it while the row is chosen */
static void nui_value(const LRow* r, int i, float mid, int on, int off)
{
    const LOpt* o = &r->opts[effective(i)];
    const char* v = r->kind == LK_SWITCH ? (!strcmp(o->value, "true") ? "On" : "Off") : r->kind >= LK_TEXT ? row_shown(i) : o->label;
    const float right = UI_LIST_X + UI_LIST_W, end = right - (on && r->kind < LK_TEXT ? 26 : 0);
    const char* shown_v = fit(F_BODY, v, CTRL_W - 50);
    const float w = text_width(F_BODY, shown_v);
    text_mid(F_BODY, end, mid, off ? 0x6c6c72 : on ? 0xffffff : NUI_GREY, 255, RIGHT, shown_v);
    if (on && !off && r->kind < LK_TEXT) { ui_chevron(right - 6, mid, 1, 0xffffff, 255); ui_chevron(end - w - 14, mid, -1, 0xffffff, 255); }   /* (Seed, New seed: A, no left / right) */
}

static void nui_manage(const char** help, char* meta, size_t meta_n)
{
    if (mn_for != gm || mn_dirty) mn_start(0);
    pthread_mutex_lock(&mn_mu);
    const int busy = mn_busy, deleting = mn_deleting, verdict = mn_verdict;
    mn_verdict = 0;
    pthread_mutex_unlock(&mn_mu);
    if (verdict) say(verdict == 1 ? "Deleted." : "Some files could not be deleted.");
    static const char* const title[MN_N] = {"Logs", "Crash reports", "Shader cache", "Launcher pictures"};
    static const char* const note[MN_N] = {
        "What each start of the game wrote. The newest log stays.",
        "Written when the game crashes.",
        "The prepared shaders. The first start after deleting takes a few minutes.",
        "The game's logo and backdrop, read from your disc again at the next start."};
    const char* const wait = deleting ? "deleting..." : "counting...";
    char s[32];
    for (int c = 0; c <= MN_N; c++) {
        const int kind = c < MN_N ? I_MN_DELETE : I_MN_CLEAN, arg = c < MN_N ? c : 0;
        const int on = ui_list_row_item(kind, arg, c, 0);
        const int can = c == MN_N || (!busy && mn[c].files > 0);
        if (c < MN_N) mn_fmt(mn[c].bytes, s, sizeof s);
        ui_list_row_draw(&(UiListRow){UI_LIST_Y + c * UI_LIST_ROW, NULL, 0, c < MN_N ? title[c] : T_clean,
                                      c == MN_N ? "" : busy ? wait : mn[c].files ? s : TR("none"), on, !can});
        if (on) *help = c < MN_N ? note[c] : "The logs, the crash reports and the launcher's picture cache.";
    }
    if (busy) snprintf(meta, meta_n, "%s", TR("Counting the SD card..."));
    else {
        char fr[32], tot[32];
        mn_fmt(mn_free, fr, sizeof fr); mn_fmt(mn_total, tot, sizeof tot);
        if (mn_free >= 0) snprintf(meta, meta_n, TRF("%s free of %s on the SD card"), fr, tot);
        else snprintf(meta, meta_n, "%s", TR("The SD card's size could not be read."));
    }
}

/* All-Stars: Settings as plain rows across the screen, the section named at the top, what the chosen row does under
 * them */
static void nui_settings(float age)
{
    (void)age;
    in_nav = 0;   /* (no list of sections to be in: ZL / ZR change them) */
    nui_backdrop(0);
    ui_list = (UiListPlace){0, 84, 1112, 116, 52};

    const int n = nsections();
    static short list[1024], tab_of[1024];
    int nl = 0;
    static int man_shown;
    const char* help = NULL;
    char where[240] = "", meta[200] = "", backups[200] = "";
    const int manage = !set_search[0] && subtab == ld->ntabs;
    if (manage) {
        if (!man_shown) man_enter();
        man_shown = 1;
        nui_manage(&help, meta, sizeof meta);
        char bk[32];
        mn_fmt(mn_backups, bk, sizeof bk);
        snprintf(backups, sizeof backups, TRF("Save backups take %s (Saves page). They are never deleted here."), bk);
    } else {
        man_shown = 0;
        if (set_search[0]) {
            for (int t = 0; t < ld->ntabs; t++)
                for (int j = 0; j < ld->tabs[t].n && nl < 1024; j++)
                    if (search_hit(t, ld->tabs[t].first + j)) { list[nl] = (short)(ld->tabs[t].first + j); tab_of[nl++] = (short)t; }
        } else
            for (int j = 0; j < ld->tabs[subtab].n && nl < 1024; j++) { list[nl] = (short)(ld->tabs[subtab].first + j); tab_of[nl++] = (short)subtab; }
        const int rows = 8;
        int sel = 0;
        for (int j = 0; j < nl; j++) if (focused_kind == I_ROW && list[j] == focused_arg) sel = j;
        static int of_tab = -1;
        if (of_tab != subtab) { of_tab = subtab; nui.first = 0; }
        /* a finger dragging the list: launcher.c moves settings_scroll, taken here as steps of the focus */
        if (fabsf(settings_scroll - nui.drag) < 600) {
            static float left;
            left += settings_scroll - nui.drag;
            while (left > 40) { focus[page]++; left -= UI_LIST_ROW; }
            while (left < -40 && focus[page] > 0) { focus[page]--; left += UI_LIST_ROW; }
        }
        settings_scroll = nui.drag = 1000;
        list_follow(I_ROW, &nui.first, sel, rows, nl);
        if (nui.first > nl - rows) nui.first = nl > rows ? nl - rows : 0;
        if (!nl) text_wrap(F_LABEL, UI_LIST_X, UI_LIST_Y + 14, UI_LIST_W, NUI_GREY, 255, "No settings match. Try another word, like \"shiny\", \"speed\" or \"seed\".", 1);
        LIST_EACH(j, nui.first, rows, nl) {
            const int i = list[j];
            const LRow* r = &ld->rows[i];
            const int off = held(i) || !dep_on(i);
            const int on = ui_list_row_item(I_ROW, i, j, nui.first);
            const float vx = UI_LIST_X + UI_LIST_W - CTRL_W - 20;   /* (tap() takes the value at the item's right end less CTRL_W + 20) */
            const float mid = ui_list_row_draw(&(UiListRow){UI_LIST_Y + (j - nui.first) * UI_LIST_ROW, NULL, 0,
                                                            fit(F_LABEL, r->label, vx - UI_LIST_X - 10), NULL, on, off});
            nui_value(r, i, mid, on, off);
            if (on) {
                const char* note = own_note(i);
                help = note[0] ? note : held(i) ? ld->locked_note : r->help[0] ? r->help : "Changes count at the next Play.";
                if (!strcmp(ld->tabs[tab_of[j]].name, r->group)) snprintf(where, sizeof where, "%s", TR(r->group));
                else snprintf(where, sizeof where, "%s  /  %s", TR(ld->tabs[tab_of[j]].name), TR(r->group));
            }
        }
        ui_list_scroll(nui.first, rows, nl, UI_LIST_Y + 8, rows * UI_LIST_ROW - 16);
    }

    ui_list = UI_LIST_PLAYER;

    /* the top: which section (ZL / ZR, or a touch on the arrows) */
    char caption[160], title[160];
    if (set_search[0]) {
        snprintf(caption, sizeof caption, "%s", ld->str->settings);
        snprintf(title, sizeof title, TRF("Search: %s"), set_search);
    } else {
        snprintf(caption, sizeof caption, "%s  ·  %d / %d", TR(ld->str->settings), subtab + 1, n);
        snprintf(title, sizeof title, "%s", TR(subtab < ld->ntabs ? ld->tabs[subtab].name : T_tab_manage));
        const float cw = text_width(F_BODY, caption), cx = 84;
        ui_chevron(cx + cw + 22, 30, -1, NUI_GREY, 255);
        ui_chevron(cx + cw + 48, 30, 1, NUI_GREY, 255);
        item(I_SUBTAB, (subtab + n - 1) % n, cx + cw + 6, 6, 26, 48, 0);
        item(I_SUBTAB, (subtab + 1) % n, cx + cw + 34, 6, 26, 48, 0);
    }
    text_mid(F_BODY, 84, 30, NUI_DIM, 255, LEFT, caption);
    text_mid(F_H1, 84, 78, 0xffffff, 255, LEFT, fit(F_H1, title, 700));
    /* under the rows: where the chosen row is and what it does */
    char desc[1200];
    snprintf(desc, sizeof desc, "%s%s%s", help ? TR(help) : "", help && backups[0] ? "  " : "", backups);
    const char* head = manage ? meta : where;
    if (*head) text(F_BODY, 84, 540, 0xffffff, 255, LEFT, fit(F_BODY, head, 1112));
    help_draw(F_BODY, 84, 564, 1112, 107, 0xb9b9be, desc);
    nui_now_playing(1230 - (84 + text_width(F_BODY, caption) + 120));
}

static void nui_overlays(void)   /* the question and the toast, in this look */
{
    if (asking) {
        ui_dialog_draw(&(UiDialog){asking, {330, 420, 280, 52}, {670, 420, 280, 52}});
        item(I_YES, 0, 330, 420, 280, 52, 1);
        item(I_NO, 0, 670, 420, 280, 52, 1);
    }
    if (toast[0] && armGetSystemTick() < toast_until) ui_toast_draw(&(UiToast){toast, 560});
}

/* ---------------------------------------------------------------- the other pages: the line at the top and the foot */
static const char* nui_page_title(int p) { return p == P_PLAY ? "Main menu" : page_name(p); }
/* a page arrived at comes up out of the dark */
static void nui_fade(void)
{
    static int at = -1;
    static double since;
    if (at != page) { at = page; since = nui_clock(); }
    const float t = (float)(nui_clock() - since) / 0.2f;
    if (t < 1) fill(0, 0, 1280, 720, 0x000000, (int)(255 * (1 - nui_ease(t))));
}
/* the page's name at the top left, what plays at the top right; a tap on the name goes back to the main menu */
static void nui_pagebar(void)
{
    if (skin_dialog) return;
    if (page == P_JUKEBOX) return;   /* (its column names the page and the song; tabs, search and order are on this line) */
    nui_header(nui_page_title(page), 74);
    item(I_NAV, P_PLAY, 0, 0, 60 + text_width(F_LABEL, nui_page_title(page)), 60, 0);
    nui_now_playing(1230 - (60 + text_width(F_LABEL, nui_page_title(page)) + 60));
}
/* the foot line: the page's buttons; - is Music where the page has no use of its own for it */
static const char* nui_foot_line(const char* hints)
{
    static char line[700];
    const int minus_free = page != P_JUKEBOX && page != P_STORY && page != P_SETTINGS && page != P_POKEDEX && !tp_modal && !strstr(hints, "-  Music");
    snprintf(line, sizeof line, minus_free && !asking ? "%s     %s" : "%s", TR(hints), TR("-  Music"));
    return line;
}
static void nui_page_foot(const char* hints)
{
    nui_focus_flush();
    nui_overlays();
    nui_hints(nui_foot_line(hints));
}

/* ---------------------------------------------------------------- one frame */
static void nui_draw(void)
{
    const double now = nui_clock();
    const int screen = page == P_SETTINGS ? 2 : nui.menu;
    if (nui.shown != screen || now - nui.last > 0.3) { nui.shown = screen; nui.since = now; memset(nui.out, 0, sizeof nui.out); }
    nui.last = now;
    const float age = (float)(now - nui.since);
    const char* hints = asking ? "A  Yes     B  Cancel"
                      : screen == 2 ? hints_settings()
                      : screen ? "A  OK     B  Title screen     Y  Switch game     L / R  Pages     -  Music     +  Start game"
                      : "";
    if (screen == 2) { if (nui.style == 1) lg_settings(age); else nui_settings(age); }
    else if (screen) { if (nui.style == 1) lg_menu(age); else nui_menu_allstars(age); }
    else nui_title(age);
    if (screen == 2) rz_draw();   /* (randpage.h: the spoiler list over the Settings) */
    nui_focus_flush();
    if (age < 0.18f) fill(0, 0, 1280, 720, 0x000000, (int)(200 * (1 - age / 0.18f)));   /* a short fade between screens */
    nui_overlays();
    if (screen || asking) nui_hints(hints);   /* (the title screen has its start line, no buttons bar) */
}
