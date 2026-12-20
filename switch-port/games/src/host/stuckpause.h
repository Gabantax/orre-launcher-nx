/* Switch only. When host/os.c's stuck check (upstream 29e01b4) must not count time (port patch 99zzzzi-host-switch-stuck-check-paused).
 * The check reports a hang ("the game stopped answering", crashes/crash-<time>-hang.txt) when the game has not read its
 * controllers for 2-10 s. On the Switch the game's thread waits that long, and minutes at a first start, behind the host's
 * loading screens (the shader screen: os.c's wait_quiet; the packs and cries screen: horizon.c port_boost's prep_on), and a game that is not in
 * focus (HOME menu, an applet over it) or a console that sleeps stops reading the controllers too. A paused look restarts the
 * check's timer, so after a pause the game has the full time again; a real hang after it is still reported.
 * A look more than STUCK_GAP_S after the one before is paused too: the check's own thread did not run (sleep, the process held),
 * and its first look after the wake may come before the focus state says so.
 * Test: games/tests/stuckpause/run.sh. */
#ifndef COLO_STUCKPAUSE_H
#define COLO_STUCKPAUSE_H

#define STUCK_GAP_S 2.0   /* the check looks every 0.25 s */

typedef struct { double last_look; int looked; } StuckPause;

/* 1: this look does not count (the caller sets its timer to now) */
static inline int stuck_paused(StuckPause* p, double now, int loading, int in_focus)
{
    const int gap = p->looked && now - p->last_look > STUCK_GAP_S;
    p->last_look = now;
    p->looked = 1;
    return loading || !in_focus || gap;
}

#endif
