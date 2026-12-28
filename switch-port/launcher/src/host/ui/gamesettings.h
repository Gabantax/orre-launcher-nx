/* launcher.c's side of sharedsettings.h: the games shown, their in-game values as read at the last choices_load, and the
 * hooks (choices_load, choices_save, a row changed, env_save, the row's note). Included once by launcher.c, before
 * choices_load; it uses gctx, gm, ld and choice. */
#include "sharedsettings.h"

static SsGame ss_games[2];
static IgList ss_own[2];
static int ss_cur(void) { return (int)(gm - gctx); }

static void ss_setup(void)
{
    for (int g = 0; g < ngctx; g++) {
        const LData* d = &gctx[g].d;
        ss_games[g] = (SsGame){ d->rows, d->nrows, d->tabs, d->ntabs, d->override_id, gctx[g].dir,
                                !strcmp(gctx[g].id, "xd") ? "XD" : "Colosseum" };
    }
}
static void ss_reload(void)
{
    char path[320];
    for (int g = 0; g < ngctx; g++) ig_load(ss_ingame_path(&ss_games[g], path), &ss_own[g]);
}
/* after launcher.txt: the first start's migration, then the shared values over the game's choices */
static void shared_load(void)
{
    static IgList shared;
    char path[320];
    ss_setup();
    const int kept = ss_migrate(ss_games, ngctx, ss_cur(), ORRE_DIR);
    if (kept) colo_log("launcher: graphics settings are shared now; %d values stay as a game's own\n", kept);
    for (int g = 0; g < ngctx; g++)
        if (ss_forget_console(&ss_games[g])) colo_log("launcher: %s's own Frame Tap/output size/language dropped: shared\n", ss_games[g].name);
    ig_load(ss_shared_path(ORRE_DIR, path), &shared);
    ss_apply(&ss_games[ss_cur()], &shared, choice);
    ss_reload();
}
static void shared_save(void)
{
    ss_setup();
    ss_store(&ss_games[ss_cur()], ORRE_DIR, choice);
}
static void shared_user_changed(int row)
{
    if (ss_changed(ss_games, ngctx, ss_cur(), row)) ss_reload();
}
/* at the launcher's end: the console rows' values (ss_console_rows) into each game's launcher.env (Play then writes the
 * chosen game's whole file anew), so the other game, started directly, has them too */
static void shared_env_sync(void)
{
    char path[320];
    for (int g = 0; g < ngctx; g++)
        for (int i = 0; i < ld->nrows; i++)
            if (ss_console(ld->rows[i].id)) {
                snprintf(path, sizeof path, "%s/launcher.env", gctx[g].dir);
                if (ss_env_patch(path, &ld->rows[i], choice[i]) == 1) colo_log("launcher: %s set in %s\n", ld->rows[i].id, path);   /* (2: already so) */
            }
}
static int own_entry(const char* id) { return ig_find(&ss_own[ss_cur()], id); }
/* what env_save writes for row i when the game has its own value: its variable, else NULL */
static const char* own_env(int i)
{
    const int k = own_entry(ld->rows[i].id), o = k < 0 ? -1 : ss_option(&ld->rows[i], ss_own[ss_cur()].e[k].value);
    if (o < 0) return NULL;
    return ss_own[ss_cur()].e[k].env[0] ? ss_own[ss_cur()].e[k].env : ld->rows[i].opts[o].env;
}
static const char* rz_row_note(void);   /* (randpage.h) */
static const char* own_note(int i) { return !strcmp(ld->rows[i].id, "randomizer-apply") ? rz_row_note() : ss_note(ss_games, ngctx, ss_cur(), ss_own, ld->rows[i].id, TR("Set in-game:"), TR("Change it here to replace that.")); }
