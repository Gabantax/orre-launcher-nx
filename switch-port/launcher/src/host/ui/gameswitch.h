/* The Orre Launcher's switch between the games (Y) as one short move, the timing only (launcher.c runs it, the PC test
 * launcher/test/gameswitch-test.sh drives it frame by frame). The other game's title is made beside the shown one
 * (model/mapbg.c mapbg_prepare: at the start, or from Y on); until it is ready the shown game stays on the screen,
 * moving (GSW_WAIT, at most GSW_WAIT_MAX_S, then the switch goes on and the new title comes up as at a start). Then a dip
 * through black: GSW_OUT_S down over the shown game, still moving; one black frame in which launcher.c's select_game runs
 * (GSW_PICK); GSW_IN_S up over the other, which moves already. Buttons wait while it runs (gsw_busy). */
#ifndef ORRE_GAMESWITCH_H
#define ORRE_GAMESWITCH_H

enum { GSW_OFF, GSW_WAIT, GSW_OUT, GSW_PICK, GSW_IN };
#define GSW_OUT_S 0.07
#define GSW_IN_S 0.09
#define GSW_WAIT_MAX_S 4.0

typedef struct { int phase, to; double at; } GameSwitch;

static int gsw_busy(const GameSwitch* g) { return g->phase != GSW_OFF; }
/* Y: the switch to game `to` begins (0 while one runs) */
static int gsw_begin(GameSwitch* g, int to, double now)
{
    if (g->phase != GSW_OFF) return 0;
    g->phase = GSW_WAIT; g->to = to; g->at = now;
    return 1;
}
/* Each frame before the draw; ready: the other game's title can be shown at once (or there is none to wait for). The game
 * to choose now (once, in the black frame's turn), else -1. */
static int gsw_step(GameSwitch* g, double now, int ready)
{
    switch (g->phase) {
    case GSW_WAIT: if (ready || now - g->at >= GSW_WAIT_MAX_S) { g->phase = GSW_OUT; g->at = now; } return -1;
    case GSW_OUT: if (now - g->at >= GSW_OUT_S) g->phase = GSW_PICK; return -1;   /* (this turn's frame is all black) */
    case GSW_PICK: g->phase = GSW_IN; g->at = -1; return g->to;                       /* (the fade up counts from the next turn: the choosing's time isn't in it) */
    case GSW_IN:
        if (g->at < 0) g->at = now;
        if (now - g->at >= GSW_IN_S) g->phase = GSW_OFF;
        return -1;
    default: return -1;
    }
}
static float gsw_ease(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
/* how black the frame is, 0 to 1 */
static float gsw_black(const GameSwitch* g, double now)
{
    switch (g->phase) {
    case GSW_OUT: return gsw_ease((float)((now - g->at) / GSW_OUT_S));
    case GSW_PICK: return 1;
    case GSW_IN: return g->at < 0 ? 1 : 1 - gsw_ease((float)((now - g->at) / GSW_IN_S));
    default: return 0;
    }
}

#endif
