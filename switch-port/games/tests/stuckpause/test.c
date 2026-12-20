/* src/host/stuckpause.h, driven as host/os.c's stuck_thread drives it (patch 99zzzzi-host-switch-stuck-check-paused): a look
 * every 0.25 s; a paused look sets the timer to now and skips the rest; otherwise new controller reads set it to now, and the
 * Switch's hang file is made by the first note: "checks alive" (reads seen and 2 s still) or the stuck report (reads seen: 10 s,
 * none yet: 60 s). Those rules are os.c's (run.sh checks they are still there). */
#include <assert.h>
#include <stdio.h>
#include "stuckpause.h"

#define LIMIT 10
#define NONE -1, -1
#define FOREVER 1e9

typedef struct {
    double load_from, load_to;    /* a loading screen (prep_on) */
    double away_from, away_to;    /* out of focus */
    double sleep_from, sleep_to;  /* the console asleep: the check's thread does not run */
    double read_from, read_to;    /* the game reads its controllers each frame then */
    double again_from, again_to;  /* and then */
    int paused;                   /* 0: the check as upstream has it */
} Run;

static int in(double t, double a, double b) { return t >= a && t < b; }

/* when the hang file is made, or -1 */
static double hang_at(const Run* r, double end)
{
    StuckPause p = {0};
    unsigned reads = 0, last = 0;
    double changed = 0;
    for (double now = 0.25; now <= end; now += 0.25) {
        if (in(now, r->sleep_from, r->sleep_to)) continue;
        if (in(now, r->read_from, r->read_to) || in(now, r->again_from, r->again_to)) reads += 15;
        if (r->paused && stuck_paused(&p, now, in(now, r->load_from, r->load_to), !in(now, r->away_from, r->away_to))) {
            changed = now;
            continue;
        }
        if (reads != last) { last = reads; changed = now; }
        const double still = now - changed;
        if ((reads && still >= 2) || (reads ? still >= LIMIT : still >= 6 * LIMIT)) return now;
    }
    return -1;
}

static void at(const char* what, double got, double want)
{
    const int ok = want < 0 ? got < 0 : got > want - 0.3 && got < want + 0.3;
    if (got < 0) printf("%s %s: no hang file\n", ok ? "PASS" : "FAIL", what);
    else printf("%s %s: hang file at %.2f s\n", ok ? "PASS" : "FAIL", what, got);
    assert(ok);
}

int main(void)
{
    /* XD at a first start: reads its pads, then 5 min behind the shader screen (reads stop), then plays */
    Run load = {10, 310, NONE, NONE, 0, 10, 311, FOREVER, 1};
    at("300 s loading screen, then the game plays", hang_at(&load, 1000), -1);
    Run old = load; old.paused = 0;
    at("  the same start without the pause (what every XD start did)", hang_at(&old, 1000), 12);
    /* the screen ends, the game never reads again: the first note 2 s after it */
    Run hung = {10, 310, NONE, NONE, 0, 10, NONE, 1};
    at("loading screen, then no input", hang_at(&hung, 1000), 312);
    /* no read yet before a 5 min screen (60 s for a first read) */
    Run first = {0.1, 300, NONE, NONE, 305, FOREVER, NONE, 1};
    at("no reads yet, 300 s screen, the first read 5 s after it", hang_at(&first, 1000), -1);
    Run never = first; never.read_from = never.read_to = -1;
    at("no reads yet, 300 s screen, never a read", hang_at(&never, 1000), 360);
    /* HOME menu for 2 min while playing: no reads there */
    Run away = {NONE, 60, 180, NONE, 0, 60, 181, FOREVER, 1};
    at("120 s out of focus (HOME menu), reads 1 s after it", hang_at(&away, 1000), -1);
    Run away_hung = away; away_hung.again_from = away_hung.again_to = -1;
    at("out of focus, then in focus and no input", hang_at(&away_hung, 1000), 182);
    /* asleep 30 min: no looks; the first look after the wake still says in focus; reads 1 s after the wake */
    Run sleep = {NONE, NONE, 100, 1900, 0, 100, 1901, FOREVER, 1};
    at("30 min asleep, reads 1 s after the wake", hang_at(&sleep, 3000), -1);
    Run sleep_hung = sleep; sleep_hung.again_from = sleep_hung.again_to = -1;
    at("asleep, then no input", hang_at(&sleep_hung, 3000), 1902);
    /* a hang while playing, nothing paused: as upstream */
    Run plain = {NONE, NONE, NONE, 0, 50, NONE, 1};
    at("no pause, reads stop at 50 s", hang_at(&plain, 1000), 52);
    printf("stuckpause: PASS\n");
    return 0;
}
