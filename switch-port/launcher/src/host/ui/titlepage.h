/* The Play page as a start screen, once the actors are up (titlestage.h): the game's picture, the actors in 3D, the
 * game's logo and "Press A". Included by launcher.c, after the Play page's art and widgets. Until then, or when there
 * are no actors (no disc, applet memory, a model that can't be made), draw_play draws the page as before. */
#include "titlestage.h"

/* 1: drawn (draw_play is done) */
static int draw_title(float split)
{
    const int cur = this_game();
    if (applet_mode || disc_problem || !disc[0]) return 0;
    const int xd = !strcmp(ld->games[cur].id, "xd");
    /* the line between the games still moving (the other game was just chosen): the page as before */
    if (ld->ngames > 1 && fabsf(split - (cur == 1 ? 30.0f : 70.0f)) > 0.5f) return 0;
    const double now = armTicksToNs(armGetSystemTick()) / 1e9;
    char dir[320];
    snprintf(dir, sizeof dir, "%s", gpath(""));
    title_poll(ren, xd, disc, dir, now);
    float age;
    if (!title_up(xd, now, &age)) return 0;

    static const float screen[] = {0, 0, 1280, 0, 1280, 720, 0, 720};
    stage_scene(cur, cur == 1 ? 30.0f : 70.0f, 0, screen, 4);
    /* the actors, the logo and Press A come up over the picture each time the start screen does (first load, the other
     * game chosen, back from another page), not only when the models are first made */
    static double from, last;
    static int game = -1;
    if (game != xd || now - last > 0.25) { game = xd; from = now; }
    last = now;
    const float t = fminf(1, (float)(now - from) / 0.55f), in = t * t * (3 - 2 * t);
    fill(0, 0, 1280, 720, 0x000000, (int)(0x40 * in));
    if (!title_draw(ren, xd, px, now, in)) return 0;

    /* the logo at the top left, clear of the actors (XD's Lugia rises into the middle), breathing a little */
    const Art* a = &art[cur];
    if (a->logo && a->aspect > 0) {
        const float grow = 1 + 0.012f * sinf(age * 1.8f);
        const float w = fminf(430, 165 * a->aspect), h = w / a->aspect;
        const SDL_FRect r = {36 + w / 2 * (1 - grow), 86 + h / 2 * (1 - grow), w * grow, h * grow};
        SDL_SetTextureAlphaMod(a->logo, (Uint8)(255 * in));
        if (a->logo_shadow) {
            SDL_SetTextureAlphaMod(a->logo_shadow, (Uint8)(255 * in));
            const float m = 12.0f * r.w / a->logo_w;
            SDL_RenderCopyF(ren, a->logo_shadow, NULL, &(SDL_FRect){r.x - m, r.y - m + 3, r.w + 2 * m, r.h + 2 * m});
        }
        SDL_RenderCopyF(ren, a->logo, NULL, &r);
    } else text(F_H1, 40, 110, 0xffffff, (int)(255 * in), LEFT, ld->games[cur].name);

    /* Press A: Play, which has the focus as on the page before */
    const float pulse = 0.5f + 0.5f * sinf(age * 3.6f);
    const float bw = 260, bh = 50, bx = 640 - bw / 2, by = 622;
    if (is_focused(I_PLAY, 0)) fill_round(bx - 3, by - 3, bw + 6, bh + 6, 28, ld->pal->play, (int)(255 * in));   /* a ring of its own shape */
    fill_round(bx, by, bw, bh, 25, 0x141416, (int)(0xe0 * in));
    spacing = 4; upper = 1;
    text(F_H2, 640, by + 11, 0xffffff, (int)((120 + 135 * pulse) * in), CENTER, "Press A");
    spacing = 0; upper = 0;
    item(I_PLAY, 0, bx, by, bw, bh, 0);

    if (ld->ngames > 1) {   /* the other game: Y, or a tap */
        const int other = (cur + 1) % ld->ngames;
        char label[96];
        snprintf(label, sizeof label, "Y  %s", ld->games[other].name);
        const float w = text_width(F_TINY, label) + 28;
        fill_round(24, 688, w, 26, 13, 0x000000, 0x66);
        text(F_TINY, 24 + w / 2, 692, 0xffffff, 235, CENTER, label);
        hit(I_GAME, other, 24, 676, w, 44);
    }
    text(F_TINY, 640, 680, 0xd4d4d8, 200, CENTER,
         save_files ? (auto_backups ? "Your saves are backed up before each start." : "Back up automatically is off (Saves).") : "No saved game yet.");

    return 1;
}
