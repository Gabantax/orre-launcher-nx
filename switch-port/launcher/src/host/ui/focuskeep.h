/* The focus is a place among the items drawn (focus[page]), so when a page's items change under it (a button that the
 * other hero doesn't have, Stop going grey) the same place is another control. These keep it on the control: unless the
 * place was moved on purpose, it follows the item of the same kind and arg, and when that is gone it goes to the nearest
 * one. Pure over items / nitems / focus / page; launcher.c includes it, launcher/test/focus-test.c too. */
static struct { int page, place, kind, arg; float x, y; } kept_focus = {-1, 0, -1, -1, 0, 0};

/* before the frame's focus is resolved */
static void focus_keep(void)
{
    if (kept_focus.page != page || kept_focus.kind < 0 || focus[page] != kept_focus.place) return;
    int k = 0, near = -1;
    float best = 1e18f;
    for (int j = 0; j < nitems; j++) {
        const Item* it = &items[j];
        if (!focusable(it)) continue;
        if (it->kind == kept_focus.kind && it->arg == kept_focus.arg) { focus[page] = k; return; }
        const float dx = it->r.x + it->r.w / 2 - kept_focus.x, dy = it->r.y + it->r.h / 2 - kept_focus.y, d = dx * dx + dy * dy;
        if (d < best) { best = d; near = k; }
        k++;
    }
    if (near >= 0) focus[page] = near;
}

/* the next frame's focus goes to this control (a menu closing), or with kind -1 stays where the page puts it (one opening) */
static void focus_want(int kind, int arg)
{
    kept_focus.page = page; kept_focus.place = focus[page]; kept_focus.kind = kind; kept_focus.arg = arg;
}

/* after it: what has the focus now (NULL: nothing) */
static void focus_kept(const Item* it)
{
    if (!it) { kept_focus.page = -1; return; }
    kept_focus.x = it->r.x + it->r.w / 2; kept_focus.y = it->r.y + it->r.h / 2;
    kept_focus.page = page; kept_focus.place = focus[page]; kept_focus.kind = it->kind; kept_focus.arg = it->arg;
}
