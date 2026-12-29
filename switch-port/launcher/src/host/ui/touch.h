/* One finger on the screen, as launcher.c's main loop reads it: a press-and-release that stayed within TOUCH_SLOP of
 * where it went down is a tap; past it the finger drags (a list scrolls, a model turns, the main menu swipes). Along the
 * main menu's row a sideways drag is one entry each `step` of the way, the first after a little over half a step, the way the finger
 * pushes the row (to the left: the next entry, on the right, comes in); back where it went down, back on the entry it
 * started on, unless the row's end stopped it: a step the row refused moves the start with the finger (swipe_refused), so
 * turning back moves at once. One step a frame, so each has its sound; a finger resting on a step's edge doesn't flicker.
 * Pure; launcher.c includes it, launcher/test/touch-test.c too. */
#define TOUCH_SLOP 24.0f

/* went down at (x0, y0), let go at (x, y): a tap */
static int touch_tap(float x0, float y0, float x, float y) { return fabsf(x - x0) < TOUCH_SLOP && fabsf(y - y0) < TOUCH_SLOP; }

typedef struct { int on, done, shift; } Swipe;   /* on: the finger swipes (its release is no tap); done: the steps given; shift: refused */
static void swipe_down(Swipe* s) { s->on = s->done = s->shift = 0; }
/* the finger from (x0, y0) now at (x, y): 1 an entry on, -1 one back, 0 none. A swipe only once it went TOUCH_SLOP
 * sideways, more sideways than up or down (s->on). */
static int swipe_step(Swipe* s, float x0, float y0, float x, float y, float step)
{
    if (!s->on) {
        if (fabsf(x - x0) < TOUCH_SLOP || fabsf(x - x0) < fabsf(y - y0)) return 0;
        s->on = 1;
    }
    const float way = (x0 - x) / step - s->shift;   /* in entries, + to the next */
    const int k = way >= s->done + 0.6f ? 1 : way <= s->done - 0.6f ? -1 : 0;   /* (a tenth of a step past the half: no flicker) */
    s->done += k;
    return k;
}
/* the step k swipe_step gave didn't move (the row's end) */
static void swipe_refused(Swipe* s, int k) { s->done -= k; s->shift += k; }

/* The cursor's sound while a finger drags a list (the Settings', the Jukebox's), as the d-pad's steps have it: one as rows go
 * by, at most every TOUCH_TICK_MS (the sound lasts 64 ms: closer together it is a buzz), the last row's always, also just
 * after the finger left. at: the list's place; dragged: a finger drags it in this frame. A place that changes otherwise is
 * silent here. The Settings move their place a frame after the finger did, so the frame after a drag still counts.
 * why: a drag moved the lists without their sound (the user, 2026-12-29). */
#define TOUCH_TICK_MS 50
typedef struct { int at, left, owed; unsigned long long last; } ScrollTick;
static int scroll_tick(ScrollTick* t, int at, int dragged, unsigned long long ms)
{
    if (dragged) t->left = 2;
    if (t->left > 0 && at != t->at) t->owed = 1;
    if (t->left > 0) t->left--;
    t->at = at;
    if (!t->owed || ms - t->last < TOUCH_TICK_MS) return 0;
    t->owed = 0; t->last = ms;
    return 1;
}
