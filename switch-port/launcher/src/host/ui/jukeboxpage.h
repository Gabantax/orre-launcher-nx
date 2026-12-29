/* The Jukebox page: a music player. In the look (skin): the black column on the left with the album's cover (the game's
 * logo from the player's disc on its colours), its name, how many songs and how long, a few words on it and the player
 * (song, spectrum, progress, transport); right the tabs and the numbered track list. Classic: the player left (the
 * game's sleeve with the disc sliding out of it), the albums, tabs and list right. Both: search and order right of the
 * tabs, the Jukebox's own volume between the player's two times, the note beside the song's name for the player's own
 * music in the game (model/soundtrack.h). Included by launcher.c after the
 * jukebox's worker and transport (jb_*) and ui.h. All art is drawn here or is the game's logo from the player's disc
 * (art[], launcher.c art_load); nothing of the games is shipped. */

enum { I_JB_SHUFFLE = 400, I_JB_ALBUM, I_JB_SEARCH, I_JB_SORT, I_JB_SEEK, I_JB_VOLUME, I_JB_OWN, I_JB_OWN_SEARCH, I_JB_OWN_PICK };   /* (beside launcher.c's I_* kinds; far above its enum's end) */

static void clock_text(double seconds, char* out, size_t size)
{
    const int whole = seconds > 0 ? (int)(seconds + 0.5) : 0;
    snprintf(out, size, "%d:%02d", whole / 60, whole % 60);
}

/* ---- queue ---- */

/* Prev / Next: through the shown tab's list from the playing song, wrapping; with shuffle on, a random other one, and
 * Prev goes back the way it came. */
static void jb_step(int direction)
{
    pthread_mutex_lock(&jb_mu);
    if (jb_state != 2 || jb_vn <= 0) { pthread_mutex_unlock(&jb_mu); return; }
    int from = -1;
    for (int i = 0; i < jb_vn; i++) if (jb_view[i] == jb_playing) { from = i; break; }
    int next = -1;
    if (jb_shuffle && direction < 0)
        while (next < 0 && jb_nhist > 0) {   /* (a song no longer in the tab is skipped) */
            const int was = jb_hist[--jb_nhist];
            for (int i = 0; i < jb_vn; i++) if (jb_view[i] == was) { next = i; break; }
        }
    if (next < 0 && jb_shuffle && jb_vn > 1) {
        if (direction > 0 && jb_playing >= 0) {
            if (jb_nhist == JB_HIST) { memmove(jb_hist, jb_hist + 1, sizeof *jb_hist * (JB_HIST - 1)); jb_nhist--; }
            jb_hist[jb_nhist++] = jb_playing;
        }
        next = (int)(randomGet64() % (uint64_t)(from < 0 ? jb_vn : jb_vn - 1));
        if (from >= 0 && next >= from) next++;
    }
    if (next < 0) next = ((from < 0 ? jb_sel : from) + direction + jb_vn) % jb_vn;
    const int index = jb_view[next];
    jb_sel = next;
    pthread_mutex_unlock(&jb_mu);
    jb_pick(index);
}

/* Loop (the song's own loop, as the game plays it) -> In order (on to the next one at the end) -> Once. */
static void jb_repeat_next(void)
{
    if (jb_loop) { jb_loop = 0; jb_advance = 1; }
    else if (jb_advance) jb_advance = 0;
    else jb_loop = 1;
}

static void jb_shuffle_toggle(void)
{
    jb_shuffle = !jb_shuffle;
    jb_nhist = 0;
    /* (a looping song never ends, so shuffle would only change Next) */
    if (jb_shuffle && jb_loop) { jb_loop = 0; jb_advance = 1; }
    say(jb_shuffle ? "Shuffle on." : "Shuffle off.");
}

/* the other album: its disc is read once the worker is idle (jb_tick), so a song being made doesn't stall the screen */
static void jb_album_pick(int album)
{
    if (album < 0 || album >= ld->ngames || album >= 2) return;
    jb_album_want = album == jb_album_shown() ? -1 : album;
}

/* Every turn of the main loop, on any page (playback goes on there): the album change, and the next song. */
static void jb_tick(void)
{
    if (jb_album_want >= 0) {
        pthread_mutex_lock(&jb_mu);
        jb_want = -1; jb_give_up();
        const int busy = jb_making >= 0 || jb_state == 1;
        pthread_mutex_unlock(&jb_mu);
        if (!busy) {
            const int album = jb_album_want;
            jb_close(1);   /* (stops the song; forgets the album) */
            jb_album = album;
            jb_open();
        }
        return;
    }
    static int done_for = -1;   /* the song already moved on from: a next one that can't be made doesn't retry */
    if (jb_playing < 0 || !jb_ended) { done_for = -1; return; }
    if (!jb_advance || jb_loop || done_for == jb_playing) return;
    pthread_mutex_lock(&jb_mu);
    const int busy = jb_want >= 0 || jb_making >= 0;   /* (also: a long song's head ran out before the rest came) */
    pthread_mutex_unlock(&jb_mu);
    if (busy) return;
    done_for = jb_playing;
    jb_step(1);
}

/* ---- what the launcher keeps of the page, for both games: the volume and the order (the PC's browser storage) ---- */

#define JB_PREFS ORRE_DIR "/jukebox.txt"
static const char* const JB_SORT_KEY[JB_SORTS] = {"game", "name", "name-desc", "type", "length", "length-desc"};
static int jb_prefs_read;   /* (not yet: what is kept is still on the card, and saving would put the defaults over it) */
static void jb_prefs_load(void)
{
    if (jb_prefs_read) return;
    jb_prefs_read = 1;
    fs_recover(JB_PREFS);
    char* t = fs_read_all(JB_PREFS, NULL);
    const char *v = t ? strstr(t, "volume=") : NULL, *o = t ? strstr(t, "sort=") : NULL;
    if (v) { const int n = atoi(v + 7); jb_volume = n < 0 ? 0 : n > 100 ? 100 : n; }
    if (o) for (int i = 0; i < JB_SORTS; i++) if (strcspn(o + 5, "\r\n") == strlen(JB_SORT_KEY[i]) && !strncmp(o + 5, JB_SORT_KEY[i], strlen(JB_SORT_KEY[i]))) jb_sort = i;
    free(t);
}
static void jb_prefs_save(void)   /* (as the page is left, and at Play: not at each step of the slider) */
{
    if (!jb_prefs_read) return;
    char t[64];
    snprintf(t, sizeof t, "volume=%d\nsort=%s\n", jb_volume, JB_SORT_KEY[jb_sort]);
    if ((jb_volume != 100 || jb_sort || access(JB_PREFS, F_OK) == 0) && !write_file(JB_PREFS, t)) colo_log("launcher: cannot keep the jukebox's volume\n");
}

/* ---- seeking ---- */

static double jb_total(void)   /* the playing song's length; the head is shorter than the song */
{
    if (jb_playing < 0 || jb_playing >= jb_n || jb_song.rate <= 0) return 0;
    return fmax(jb_song.frames / (double)jb_song.rate, jb_list[jb_playing].seconds);
}
static double jb_now(void) { return jb_song.rate > 0 ? (jb_seek_to >= 0 ? jb_seek_to : jb_pos) / (double)jb_song.rate : 0; }
/* the song goes to that second (jb_audio, with a short fade). The song is whole in memory, so that costs nothing; past the
 * part made so far of a long one it waits there until the rest is made (jb_worker lets an ended song go on). */
static void jb_seek(double seconds)
{
    const double total = jb_total();
    if (!(total > 0) || !jb_song.pcm) return;
    seconds = fmax(0, fmin(seconds, total - 0.05));
    if (!jb_dev) {   /* (played out, and the title music has the sound: made again, as jb_pick does, from there) */
        pthread_mutex_lock(&jb_mu);
        if (jb_making < 0) { jb_want = jb_playing; jb_start_at = seconds; }
        pthread_mutex_unlock(&jb_mu);
        jb_wake();
        return;
    }
    SDL_LockAudioDevice(jb_dev);
    const long long to = (long long)(seconds * jb_song.rate);
    if (jb_paused || jb_ended) { jb_pos = to; jb_seek_to = -1; jb_ended = 0; }
    else jb_seek_to = to;
    SDL_UnlockAudioDevice(jb_dev);
}
static int jb_waiting(void) { return jb_playing >= 0 && jb_ended && jb_making == jb_playing; }   /* (for the rest of it) */
static void jb_volume_set(int v) { jb_volume = v < 0 ? 0 : v > 100 ? 100 : v; }

/* ---- the player's own music in the game (soundtrack.h) ---- */

#define JB_LIBRARY ORRE_DIR "/music"
static const char* jb_own_dir(void)   /* the album's game's */
{
    static char dir[400];
    if (jb_album_shown() == this_game()) snprintf(dir, sizeof dir, "%s", gpath("/music"));
    else { jb_album_dir(jb_album_shown(), dir, sizeof dir - 8); strcat(dir, "/music"); }
    return dir;
}
static StFile* jb_owned; static int jb_nowned, jb_owned_for = -1;   /* the songs replaced, of that album */
static void jb_owned_read(void)
{
    free(jb_owned);
    jb_nowned = st_list(jb_own_dir(), &jb_owned);
    jb_owned_for = jb_album_shown();
}
/* the player's file that plays in place of the track, or NULL */
static const char* jb_own_file(const JbTrack* t)
{
    if (jb_owned_for != jb_album_shown()) jb_owned_read();
    for (int i = 0; t && t->file[0] && i < jb_nowned; i++) if (!strcmp(jb_owned[i].song, t->file)) return jb_owned[i].file;
    return NULL;
}
static int jb_own_which(void) { const int i = jb_playing >= 0 ? jb_playing : jb_at(jb_sel); return i >= 0 && i < jb_n && jb_list[i].file[0] ? i : -1; }

/* the list to choose from (picker()): the game's own song when it is replaced, then the files waiting in the library */
static int jb_own_on;
static StFile* jb_own_files; static int jb_own_nfiles;
static char jb_own_song[64], jb_own_title[160], jb_own_query[48];
static int* jb_own_rows; static int jb_own_n, jb_own_first, jb_own_sel;   /* a row's file, -1: the game's own song */
static void jb_own_filter(void)
{
    char want[96], name[300];
    jb_plain(jb_own_query, want, sizeof want);
    jb_own_n = jb_own_first = jb_own_sel = 0;
    int back = 0;
    for (int i = 0; i < jb_nowned; i++) back |= !strcmp(jb_owned[i].song, jb_own_song);
    if (back && !*want) jb_own_rows[jb_own_n++] = -1;
    for (int i = 0; i < jb_own_nfiles; i++) { jb_plain(jb_own_files[i].file, name, sizeof name); if (strstr(name, want)) jb_own_rows[jb_own_n++] = i; }
}
static void jb_own_free(void) { free(jb_own_files); free(jb_own_rows); jb_own_files = NULL; jb_own_rows = NULL; jb_own_nfiles = jb_own_n = 0; }
static void jb_own_close(void)
{
    if (!jb_own_on) return;
    jb_own_on = 0;
    jb_own_free();
    focus_want(I_JB_OWN, 0);
}
static void jb_own_open(void)
{
    const int which = jb_own_which();
    if (which < 0) return;
    const JbTrack* t = &jb_list[which];
    jb_owned_read();   /* (as the card is now: files can come and go beside the launcher) */
    jb_own_free();
    jb_own_nfiles = st_library(JB_LIBRARY, &jb_own_files);
    if (!jb_own_nfiles && !jb_own_file(t)) {
        mkdir(JB_LIBRARY, 0755);
        say("Put your .ogg, .mp3, .flac or .wav files into switch/orre-launcher/music on the SD card first.");
        return;
    }
    jb_own_rows = malloc(sizeof *jb_own_rows * (size_t)(jb_own_nfiles + 1));
    if (!jb_own_rows) { jb_own_free(); return; }
    snprintf(jb_own_song, sizeof jb_own_song, "%s", t->file);
    snprintf(jb_own_title, sizeof jb_own_title, TRF("Your music for %s"), TR(t->name));
    jb_own_query[0] = 0;
    jb_own_filter();
    jb_own_on = 1;
    focus[page] = 1;   /* (the first row; the search field is before it) */
    focus_want(-1, -1);
}
static void jb_own_pick(int row)
{
    if (row < 0 || row >= jb_own_n) return;
    const int file = jb_own_rows[row];
    char why[160] = "";
    const int ok = file < 0 ? st_restore(jb_own_dir(), JB_LIBRARY, jb_own_song, why, sizeof why)
                            : st_assign(jb_own_dir(), JB_LIBRARY, jb_own_song, jb_own_files[file].file, why, sizeof why);
    colo_log("launcher: jukebox: %s plays %s%s%s\n", jb_own_song, file < 0 ? "the game's own song" : jb_own_files[file].file, ok ? "" : ": failed: ", why);
    if (!ok) say("Your music could not be changed: %s", why);
    else say(file < 0 ? "The game plays its own song again." : "The game plays your file for this song.");
    jb_owned_read();
    jb_own_close();
}
static void jb_own_row(int i, float ry, float lx, float lw)
{
    const int file = jb_own_rows[i];
    text(F_BODY, lx + 18, ry + 7, C->text, 255, LEFT, fit(F_BODY, file < 0 ? "Play the game's own song again" : jb_own_files[file].file, lw - 36));
}
static void jb_own_draw(void)   /* over the page */
{
    if (!jb_own_on) return;
    nitems = 0;
    if (focused_kind == I_JB_OWN_PICK) jb_own_sel = focused_arg;
    picker(600, jb_own_title, I_JB_OWN_SEARCH, jb_own_query, I_JB_OWN_PICK, &jb_own_first, jb_own_sel, jb_own_n, jb_own_row,
           "A  Choose     -  Search     B  Cancel");
}

/* ---- search and order ---- */

static const char* const JB_SORT_NAME_[JB_SORTS] = {"Game order", "Name, A to Z", "Name, Z to A", "Type", "Shortest first", "Longest first"};
/* the list made again, on the same song when it is still there */
static void jb_view_again(void)
{
    pthread_mutex_lock(&jb_mu);
    const int was = jb_at(jb_sel);
    jb_stale = 1; jb_sel = 0;
    if (jb_state == 2) jb_view_make();
    for (int i = 0; i < jb_vn; i++) if (jb_view[i] == was) jb_sel = i;
    pthread_mutex_unlock(&jb_mu);
    jb_first = jb_sel - jb_rows / 2;
    if (jb_first > jb_vn - jb_rows) jb_first = jb_vn - jb_rows;
    if (jb_first < 0) jb_first = 0;
    jb_nhist = 0;
}
/* A or a tap on one of the page's newer controls */
static void jb_activate(int kind, int arg)
{
    char s[48] = "";
    switch (kind) {
    case I_JB_SEARCH:
        keyboard("Search the Jukebox", NULL, "A name, or part of one", jb_query, 30, s, sizeof s);
        snprintf(jb_query, sizeof jb_query, "%s", s);   /* (emptied or cancelled: the whole list) */
        jb_view_again();
        if (jb_query[0] && jb_state == 2 && !jb_vn) {   /* nothing in this tab (no favorites yet): the first one that has it */
            const int was = jb_tab;
            for (int tab = 0; tab < 3 && !jb_vn; tab++) { jb_tab_set(tab); jb_view_again(); }
            if (!jb_vn) { jb_tab_set(was); jb_view_again(); }
        }
        if (jb_query[0]) colo_log("launcher: jukebox: search \"%s\": %d in tab %d (of %d, state %d)\n", jb_query, jb_vn, jb_tab, jb_n, jb_state);
        break;
    case I_JB_SORT: jb_sort = (jb_sort + 1) % JB_SORTS; jb_view_again(); break;
    case I_JB_SEEK: jb_pick(jb_playing); break;   /* (as Play / Pause; left and right move it) */
    case I_JB_OWN: jb_own_open(); break;
    case I_JB_OWN_SEARCH:
        keyboard("Search", NULL, "A name, or part of one", jb_own_query, 30, s, sizeof s);
        snprintf(jb_own_query, sizeof jb_own_query, "%s", s);
        jb_own_filter();
        break;
    case I_JB_OWN_PICK: jb_own_pick(arg); break;
    }
}

/* ---- the list's place in the focus order, and dragging it ---- */

/* the items drawn before the first row: the albums, the three tabs, search and order */
static int jb_list_focus(void) { return (ld->ngames > 1 ? 2 : 0) + 3 + 2; }

/* the progress line and the volume's as they were drawn (w 0: not there), for a finger on them */
static SDL_FRect jb_seek_at, jb_volume_at;
static int jb_on_bar(const SDL_FRect* r, float x, float y) { return r->w > 0 && x >= r->x - 14 && x < r->x + r->w + 14 && y >= r->y - 11 && y < r->y + r->h + 11; }

/* where the list is (the page's draw sets it: the look's or the classic one), for the drag */
static float jb_lx = 520, jb_ly = 254, jb_lw = 716, jb_lh = 410, jb_rh = 40;
#define JB_LIST_X jb_lx
#define JB_LIST_Y jb_ly
#define JB_LIST_W jb_lw
#define JB_LIST_H jb_lh
#define JB_ROW_H jb_rh

/* a finger that began on the list drags it, one on the progress or volume line moves that (1: taken, so the release is no tap) */
static int jb_touch(float x0, float y0, float x, float y)
{
    static float from_y; static int from_first, bar;   /* bar: 1 the song's place, 2 the volume */
    if (jb_own_on) return 0;
    if (x0 > -999) bar = jb_playing >= 0 && jb_on_bar(&jb_seek_at, x0, y0) ? 1 : jb_on_bar(&jb_volume_at, x0, y0) ? 2 : 0;
    if (bar) {
        const SDL_FRect r = bar == 1 ? jb_seek_at : jb_volume_at;
        const float f = fmaxf(0, fminf(1, (x - r.x) / r.w));
        if (bar == 2) jb_volume_set((int)(f * 100 + 0.5f));
        else if (fabs(f * jb_total() - jb_now()) > 0.2) jb_seek(f * jb_total());   /* (a finger lying still: once) */
        focus_want(bar == 1 ? I_JB_SEEK : I_JB_VOLUME, 0);
        return 1;
    }
    if (x0 > -999) {
        if (x0 < JB_LIST_X || x0 >= JB_LIST_X + JB_LIST_W || y0 < JB_LIST_Y || y0 >= JB_LIST_Y + JB_LIST_H || fabsf(y - y0) <= 24) return 0;
        from_y = y0; from_first = jb_first;
    }
    int first = from_first + (int)((from_y - y) / JB_ROW_H);
    first = first > jb_vn - jb_rows ? jb_vn - jb_rows : first;
    jb_first = first < 0 ? 0 : first;
    /* the cursor to the middle of what is shown, else keeping it in view would pull the list back */
    const int place = jb_vn < jb_rows ? 0 : jb_rows / 2;
    jb_sel = jb_first + place;
    focus[P_JUKEBOX] = jb_list_focus() + place;
    focus_want(I_TRACK, jb_sel);   /* (focuskeep.h: the same place may be another song now) */
    return 1;
}

/* ---- the d-pad and stick ----
 * Where each direction goes, from every control (the nearest-item rule took left from a song to a tab): the player is on
 * the left, the albums over the tabs over the list on the right. Up and down inside the list are launcher.c's. */
static int jb_to(int kind, int arg)   /* the focus on that control, if it is there (a greyed button isn't) */
{
    int k = 0;
    for (int j = 0; j < nitems; j++) {
        if (!focusable(&items[j])) continue;
        if (items[j].kind == kind && items[j].arg == arg) {
            focus[page] = k; focused_kind = kind; focused_arg = arg;   /* (or the list, scrolling this frame, moves it on) */
            if (kind == I_TRACK) jb_sel = arg;
            return 1;
        }
        k++;
    }
    return 0;
}
static const int jb_keys[2][5] = {{I_JB_SHUFFLE, I_JBPREV, I_JBPLAY, I_JBNEXT, I_JBLOOP}, {I_JBFAV, I_JBSTOP, I_JBVIZ, -1, -1}};
static int jb_player = I_JBPLAY;   /* the player's button last left: left from the list goes back to it */
static void jb_to_player(void) { if (!jb_to(jb_player, 0) && !jb_to(I_JBPLAY, 0)) jb_to(I_JB_SHUFFLE, 0); }
static int jb_to_list(void)   /* the song the list is on */
{
    if (jb_to(I_TRACK, jb_sel)) return 1;
    for (int i = jb_first; i < jb_first + jb_rows; i++) if (jb_to(I_TRACK, i)) return 1;
    return 0;
}
/* d: -1 / 1 across (dx) or down (dy). 1: the step is taken care of. */
static int jb_up_to(int from)   /* up the column from there: the volume, the song's place, the player's own music */
{
    static const int up[] = {I_JB_VOLUME, I_JB_SEEK, I_JB_OWN};
    for (int i = 0, on = from < 0; i < 3; i++) { if (on && jb_to(up[i], 0)) return 1; if (up[i] == from) on = 1; }
    return 0;
}
static int jb_down_to(int from)
{
    static const int down[] = {I_JB_OWN, I_JB_SEEK, I_JB_VOLUME};
    for (int i = 0, on = from < 0; i < 3; i++) { if (on && jb_to(down[i], 0)) return 1; if (down[i] == from) on = 1; }
    return 0;
}
static int jb_direction(int dx, int dy)
{
    const int kind = focused_kind, arg = focused_arg;
    if (jb_own_on) return 0;
    if (kind == I_JB_SEEK || kind == I_JB_VOLUME || kind == I_JB_OWN) {
        if (dx && kind == I_JB_SEEK) jb_seek(jb_now() + dx * 5);
        else if (dx && kind == I_JB_VOLUME) jb_volume_set(jb_volume + dx * 5);
        else if (dx > 0) { if (!jb_to_list()) jb_to(I_JBTAB, jb_tab); }
        if (dy < 0 && !jb_up_to(kind) && (!skin || !jb_to(I_JB_ALBUM, jb_album_shown()))) jb_to(I_JBTAB, jb_tab);
        if (dy > 0 && !jb_down_to(kind)) jb_to_player();
        return 1;
    }
    if (kind == I_JB_SEARCH || kind == I_JB_SORT) {   /* right of the tabs */
        if (dx) jb_to(kind == I_JB_SORT ? (dx < 0 ? I_JB_SEARCH : I_JB_SORT) : dx > 0 ? I_JB_SORT : I_JBTAB, kind == I_JB_SEARCH && dx < 0 ? 2 : 0);
        if (dy < 0 && !skin) jb_to(I_JB_ALBUM, ld->ngames > 1 ? 1 : 0);
        if (dy > 0) jb_to_list();
        return 1;
    }
    if (kind == I_TRACK) {
        if (dx < 0) jb_to_player();
        else if (dx > 0) jb_to(I_JB_SEARCH, 0);   /* (over the list's right; up goes round the songs) */
        return dx != 0;
    }
    if (kind == I_JBTAB) {
        if (skin && dx < 0 && !arg) { if (!jb_to(I_JB_ALBUM, ld->ngames > 1 ? 1 : 0)) jb_to_player(); return 1; }   /* (the look: the covers are left of the tabs) */
        if (dx && !jb_to(I_JBTAB, arg + dx)) { if (dx < 0) jb_to_player(); else jb_to(I_JB_SEARCH, 0); }
        if (dy < 0) jb_to(I_JB_ALBUM, jb_album_shown());
        if (dy > 0) jb_to_list();
        return 1;
    }
    if (kind == I_JB_ALBUM) {
        if (skin) {   /* the look: the two albums named one over the other beside the record, the player under them, the tabs right */
            if (dx > 0) jb_to(I_JBTAB, 0);
            if (dy && !jb_to(I_JB_ALBUM, arg + dy) && dy > 0 && !jb_down_to(-1)) jb_to_player();
            return 1;
        }
        if (dx && !jb_to(I_JB_ALBUM, arg + dx) && dx < 0) jb_to_player();
        if (dy > 0) jb_to(I_JBTAB, jb_tab);
        return 1;
    }
    for (int row = 0; row < 2; row++) for (int c = 0; c < (row ? 3 : 5); c++) {
        if (jb_keys[row][c] != kind) continue;
        jb_player = kind;
        if (dx) {
            for (int k = c + dx; k >= 0 && k < (row ? 3 : 5); k += dx) if (jb_to(jb_keys[row][k], 0)) return 1;
            if (dx > 0 && !jb_to_list()) jb_to(I_JBTAB, jb_tab);
        } else if (!row && dy < 0) { if (jb_up_to(-1)) return 1; if (!skin || !jb_to(I_JB_ALBUM, jb_album_shown())) jb_to(I_JBTAB, jb_tab); }
        else if ((!row && dy > 0) || (row && dy < 0)) {   /* between the player's two rows: the button under or over */
            static const int under[5] = {0, 0, 1, 2, 2}, over[3] = {0, 2, 4};
            if (!jb_to(jb_keys[!row][row ? over[c] : under[c]], 0)) {
                if (row) jb_to_player();
                else jb_to(I_JBVIZ, 0);
            }
        }
        return 1;
    }
    return 0;
}

/* ---- drawing: the disc ---- */

/* Case-insensitive substring test, used to sort track names into kinds. */
static int jb_disc_has(const char* s, const char* word)
{
    if (!s || !word || !*word) return 0;
    for (size_t i = 0; s[i]; i++) {
        size_t j = 0;
        while (word[j] && s[i + j] && tolower((unsigned char)s[i + j]) == tolower((unsigned char)word[j])) j++;
        if (!word[j]) return 1;
    }
    return 0;
}

/* HSL (hue in degrees) to 0xRRGGBB. */
static unsigned jb_disc_hsl(float hue, float sat, float light)
{
    hue = fmodf(hue, 360.f);
    if (hue < 0) hue += 360.f;
    const float c = (1.f - fabsf(2.f * light - 1.f)) * sat;
    const float h = hue / 60.f, x = c * (1.f - fabsf(fmodf(h, 2.f) - 1.f)), m = light - c * 0.5f;
    float r = 0, g = 0, b = 0;
    if (h < 1) { r = c; g = x; }
    else if (h < 2) { r = x; g = c; }
    else if (h < 3) { g = c; b = x; }
    else if (h < 4) { g = x; b = c; }
    else if (h < 5) { r = x; b = c; }
    else { r = c; b = x; }
    return ((unsigned)((r + m) * 255.f + 0.5f) << 16)
         | ((unsigned)((g + m) * 255.f + 0.5f) << 8)
         | (unsigned)((b + m) * 255.f + 0.5f);
}

/* A track's disc colours: the hue is stable (FNV-1a of its name), the kind (battle, jingle, effect, music, unused) picks
 * saturation, brightness and emblem, as the PC page does. */
static void jb_disc_palette(const JbTrack* track, unsigned* light, unsigned* mid, unsigned* dark, const char** emblem)
{
    *light = 0xe4e1ea; *mid = 0xb9b2c8; *dark = 0x1c1a22; *emblem = "";
    if (!track) return;
    uint32_t hash = 0x811c9dc5u;
    for (const unsigned char* p = (const unsigned char*)track->name; *p; p++) hash = (hash ^ *p) * 0x01000193u;
    const int battle = !track->is_short && (jb_disc_has(track->name, "battle") || jb_disc_has(track->name, "vs. mode")
        || jb_disc_has(track->name, "admin") || jb_disc_has(track->name, "peon") || jb_disc_has(track->name, "final fight"))
        && !jb_disc_has(track->name, "mt. battle") && !jb_disc_has(track->name, "battle mode menu")
        && !jb_disc_has(track->name, "battle bingo") && !jb_disc_has(track->name, "'s theme");
    const int kind = track->is_sfx ? 3 : jb_disc_has(track->name, "silence") ? 5
        : jb_disc_has(track->name, "(unused)") ? 4 : battle ? 1 : track->is_short ? 2 : 0;
    float hue, sat, value;
    if (kind == 1) { hue = (float)((350 + hash % 45) % 360); sat = 0.72f; value = 0.56f; *emblem = "★"; }
    else if (kind == 3) { hue = 150.f + hash % 50; sat = 0.55f; value = 0.52f; *emblem = "♪"; }
    else if (kind == 2) { hue = 185.f + hash % 85; sat = 0.62f; value = 0.62f; *emblem = "★"; }
    else if (kind == 0) { hue = 28.f + hash % 290; sat = 0.58f; value = 0.55f; *emblem = "♪"; }
    else if (kind == 4) { hue = 250.f; sat = 0.06f; value = 0.55f; *emblem = "—"; }
    else { hue = 250.f; sat = 0.06f; value = 0.55f; }
    *light = jb_disc_hsl(hue, sat, fminf(0.8f, value + 0.14f));
    *mid = jb_disc_hsl(hue, sat, value);
    *dark = jb_disc_hsl(hue + 28.f, sat, fmaxf(0.14f, value - 0.3f));
}

enum { JB_SEG = 96 };

/* a ring of the given width centred on radius (width 2 * radius: a filled circle), a0 .. a1 of the turn, the colour
 * going from c0 to c1 along it */
static void jb_arc(float cx, float cy, float radius, float width, float a0, float a1, unsigned c0, unsigned c1, int alpha)
{
    SDL_Vertex v[(JB_SEG + 1) * 2];
    int idx[JB_SEG * 6];
    const float out = radius + width * 0.5f, in = fmaxf(0, radius - width * 0.5f);
    const SDL_Color from = rgba(c0, alpha), to = rgba(c1, alpha);
    for (int i = 0; i <= JB_SEG; i++) {
        const float t = (float)i / JB_SEG, a = a0 + (a1 - a0) * t, cs = cosf(a), sn = sinf(a);
        const SDL_Color c = {(Uint8)(from.r + (to.r - from.r) * t), (Uint8)(from.g + (to.g - from.g) * t),
                             (Uint8)(from.b + (to.b - from.b) * t), (Uint8)alpha};
        v[i * 2] = (SDL_Vertex){{cx + cs * out, cy + sn * out}, c, {0, 0}};
        v[i * 2 + 1] = (SDL_Vertex){{cx + cs * in, cy + sn * in}, c, {0, 0}};
    }
    for (int i = 0; i < JB_SEG; i++) {
        const int at = i * 6;
        idx[at] = i * 2; idx[at + 1] = i * 2 + 1; idx[at + 2] = i * 2 + 2;
        idx[at + 3] = i * 2 + 2; idx[at + 4] = i * 2 + 1; idx[at + 5] = i * 2 + 3;
    }
    SDL_RenderGeometry(ren, NULL, v, (JB_SEG + 1) * 2, idx, JB_SEG * 6);
}
#define JB_TURN 6.28318531f
static void jb_circle(float cx, float cy, float radius, unsigned c, int alpha) { jb_arc(cx, cy, radius * 0.5f, radius, 0, JB_TURN, c, c, alpha); }
static void jb_ring(float cx, float cy, float radius, float width, unsigned c, int alpha) { jb_arc(cx, cy, radius, width, 0, JB_TURN, c, c, alpha); }

/* The disc: rim, two tinted halves, grooves, two glints that stay put, the game's logo turning on the label, hub. */
static void jb_draw_disc(float cx, float cy, float radius, const JbTrack* track, float angle, SDL_Texture* logo, float aspect)
{
    unsigned light, mid, dark;
    const char* emblem;
    jb_disc_palette(track, &light, &mid, &dark, &emblem);
    jb_circle(cx + 3, cy + 5, radius, 0x000000, 0x40);
    jb_circle(cx, cy, radius, 0xc9c3d6, 255);
    jb_arc(cx, cy, radius * 0.475f, radius * 0.95f, angle, angle + JB_TURN / 2, light, mid, 255);
    jb_arc(cx, cy, radius * 0.475f, radius * 0.95f, angle + JB_TURN / 2, angle + JB_TURN, dark, mid, 255);
    for (int i = 0; i < 5; i++) jb_ring(cx, cy, radius * (0.52f + 0.09f * i), 1, 0x000000, 34);
    jb_arc(cx, cy, radius * 0.69f, radius * 0.48f, -2.35f, -1.75f, 0xffffff, 0xffffff, 40);
    jb_arc(cx, cy, radius * 0.69f, radius * 0.48f, 0.8f, 1.4f, 0xffffff, 0xffffff, 28);
    jb_circle(cx, cy, radius * 0.43f, 0x24202e, 255);
    jb_ring(cx, cy, radius * 0.43f, 3, mid, 255);
    if (logo && aspect > 0) {
        const float w = fminf(radius * 0.74f, radius * 0.5f * aspect), h = w / aspect;
        const SDL_FRect r = {cx - w / 2, cy - h / 2, w, h};
        SDL_RenderCopyExF(ren, logo, NULL, &r, angle * 57.29578, NULL, SDL_FLIP_NONE);
    } else if (*emblem) text(F_H2, cx, cy - 16, 0xffffff, 230, CENTER, emblem);
    jb_circle(cx, cy, radius * 0.075f, 0xebe8f1, 255);
    jb_circle(cx, cy, radius * 0.035f, C->group, 255);
}

/* The spin angle from the frame clock (one turn per 3.2 s, only while playing); a frame gap is capped at 0.1 s so a hitch
 * doesn't jump. *out: how far the disc is out of its sleeve, 0 .. 1. */
static float jb_disc_motion(float* out)
{
    static uint64_t last_tick;
    static double angle;
    static float slide;
    const uint64_t now = armGetSystemTick();
    const int spinning = jb_playing >= 0 && !jb_paused && !jb_ended;
    /* Audio position advances in callback-sized chunks; use the frame clock to keep the spin smooth. */
    if (last_tick) {
        double elapsed = (double)armTicksToNs(now - last_tick) / 1e9;
        if (elapsed > 0.1) elapsed = 0.1;
        if (spinning) angle += elapsed * 6.28318530718 / 3.2;
        slide += ((jb_playing >= 0 ? 1.f : 0.f) - slide) * (float)fmin(1.0, elapsed * 7);
    } else slide = jb_playing >= 0;
    last_tick = now;
    angle = fmod(angle, 6.28318530718);
    *out = slide;
    return (float)angle;
}

/* ---- drawing: the games, the icons, the spectrum ---- */

/* each album's two colours (our own: a warm one for the first game, a violet one for the second) */
static void jb_album_colors(int album, SDL_Color* a, SDL_Color* b)
{
    *a = rgba(album ? 0x5a3db0 : 0xc2701f, 255);
    *b = rgba(album ? 0x171033 : 0x3a170a, 255);
}

/* the game's logo from its disc, fitted into the box; without a disc its name */
static void jb_album_logo(int album, float cx, float cy, float maxw, float maxh)
{
    const Art* g = &art[album];
    if (g->logo && g->aspect > 0) {
        const float w = fminf(maxw, maxh * g->aspect), h = w / g->aspect;
        const SDL_FRect r = {cx - w / 2, cy - h / 2, w, h};
        SDL_RenderCopyF(ren, g->logo, NULL, &r);
    } else text(F_LABEL, cx, cy - 14, 0xffffff, 255, CENTER, fit(F_LABEL, ld->games[album].name, maxw));
}

/* ---- the albums' pictures: a band of each game's launcher painting (gen.js tileArt writes <id>-tile.png to the SD's
 * orre-launcher/art/; nothing of it is in the NRO). Read once; a missing or unreadable file leaves the album's colours. */
#ifndef JB_ART_DIR
#define JB_ART_DIR ORRE_DIR "/art"
#endif
static const char* jb_art_dir = JB_ART_DIR;

/* a PNG as gen.js writes it (8-bit RGB or RGBA, not interlaced, every line filter 0) to RGBA; anything else: NULL */
static unsigned char* jb_png(const char* path, int* width, int* height)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* file = size > 33 && size < (8 << 20) ? malloc((size_t)size) : NULL;
    const int read_ok = file && fread(file, 1, (size_t)size, f) == (size_t)size;
    fclose(f);
    unsigned char *idat = NULL, *raw = NULL, *out = NULL;
    size_t nidat = 0;
    int w = 0, h = 0, bpp = 0;
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};   /* (bytes: the i18n template reads string literals) */
    if (!read_ok || memcmp(file, sig, 8)) goto done;
    for (long at = 8; at + 12 <= size;) {
        const unsigned len = (unsigned)file[at] << 24 | file[at + 1] << 16 | file[at + 2] << 8 | file[at + 3];
        const unsigned char* d = file + at + 8;
        if (len > (unsigned)(size - at - 12)) goto done;
        if (!memcmp(file + at + 4, "IHDR", 4) && len >= 13) {
            w = d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3];
            h = d[4] << 24 | d[5] << 16 | d[6] << 8 | d[7];
            bpp = d[8] != 8 || d[12] ? 0 : d[9] == 2 ? 3 : d[9] == 6 ? 4 : 0;
            if (!bpp || w <= 0 || h <= 0 || w > 2048 || h > 2048) goto done;
            idat = malloc((size_t)size);
            if (!idat) goto done;
        } else if (!memcmp(file + at + 4, "IDAT", 4) && idat) { memcpy(idat + nidat, d, len); nidat += len; }
        at += 12 + len;
    }
    if (!idat) goto done;
    const size_t stride = (size_t)w * bpp + 1;
    uLongf nraw = (uLongf)(stride * h);
    raw = malloc(nraw);
    if (!raw || uncompress(raw, &nraw, idat, (uLong)nidat) != Z_OK || nraw != stride * h) goto done;
    out = malloc((size_t)w * h * 4);
    if (!out) goto done;
    for (int y = 0; y < h; y++) {
        const unsigned char* line = raw + y * stride;
        if (line[0]) { free(out); out = NULL; goto done; }   /* (a filtered line: not gen.js's) */
        for (int x = 0; x < w; x++) {
            unsigned char* o = out + ((size_t)y * w + x) * 4;
            o[0] = line[1 + x * bpp]; o[1] = line[2 + x * bpp]; o[2] = line[3 + x * bpp]; o[3] = bpp == 4 ? line[4 + x * bpp] : 255;
        }
    }
    *width = w; *height = h;
done:
    free(file); free(idat); free(raw);
    return out;
}

/* each album's picture, and how dark its middle is made under the logo (from the picture: a bright sky needs more) */
static struct { SDL_Texture* tex; int mid, edge, tried; } jb_tiles[2];
static SDL_Texture* jb_tile(int album)
{
    if (album < 0 || album >= 2 || album >= ld->ngames) return NULL;
    if (jb_tiles[album].tried) return jb_tiles[album].tex;
    jb_tiles[album].tried = 1;
    char path[400];
    snprintf(path, sizeof path, "%s/%s-tile.png", jb_art_dir, ld->games[album].id);
    int w = 0, h = 0;
    unsigned char* px_ = jb_png(path, &w, &h);
    if (!px_) { colo_log("jukebox: no album picture %s (its colours instead)\n", path); return NULL; }
    double light = 0;   /* the mean brightness of the logo's place, the middle half */
    int n = 0;
    for (int y = h / 4; y < h * 3 / 4; y++) for (int x = w / 4; x < w * 3 / 4; x++, n++) {
        const unsigned char* p = px_ + ((size_t)y * w + x) * 4;
        light += (0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]) / 255.0;
    }
    light = n ? light / n : 0;
    const double want = 0.3;   /* brought down to this, so the logo's white and colours stand out */
    const int mid = light > want ? (int)(255 * (1 - want / light)) : 0;
    jb_tiles[album].mid = mid < 40 ? 40 : mid;
    jb_tiles[album].edge = jb_tiles[album].mid / 4;
    jb_tiles[album].tex = image(px_, w, h);
    free(px_);
    return jb_tiles[album].tex;
}

/* a rounded box filled from its middle out: with a texture the picture (uv over the box), else colour c, alpha a_mid in
 * the middle going to a_edge at the edge; the edge fades out over a pixel as nui_blob's */
static void jb_tile_fan(float x, float y, float w, float h, float r, SDL_Texture* tex, unsigned c, int a_mid, int a_edge)
{
    SDL_FPoint p[NUI_PTS];
    const int n = nui_outline(p, x, y, w, h, r, r, r, r);
    SDL_Vertex v[2 * NUI_PTS + 1];
    int idx[9 * NUI_PTS], k = 0;
    const float cx = x + w / 2, cy = y + h / 2;
    for (int i = 0; i < n; i++) {
        const float dx = p[i].x - cx, dy = p[i].y - cy, l = fmaxf(1, hypotf(dx, dy));
        const SDL_FPoint uv = {(p[i].x - x) / w, (p[i].y - y) / h};
        v[i] = (SDL_Vertex){p[i], rgba(c, a_edge), uv};
        v[n + i] = (SDL_Vertex){{p[i].x + dx / l / px, p[i].y + dy / l / px}, rgba(c, 0), uv};
    }
    v[2 * n] = (SDL_Vertex){{cx, cy}, rgba(c, a_mid), {0.5f, 0.5f}};
    for (int i = 0; i < n; i++) {
        const int j = (i + 1) % n, t[9] = {2 * n, i, j, i, n + i, n + j, i, n + j, j};
        memcpy(idx + k, t, sizeof t); k += 9;
    }
    SDL_RenderGeometry(ren, tex, v, 2 * n + 1, idx, k);
}

/* the list's count: "93 songs", or while searching how many of them */
static void jb_count(int n, char* out, size_t size)
{
    if (!jb_query[0]) { snprintf(out, size, jb_tab == 1 ? TRF("%d sound effects") : jb_tab == 2 ? TRF("%d favorites") : TRF("%d songs"), n); return; }
    int all = 0;
    for (int i = 0; i < jb_n; i++) all += jb_tab == 2 ? jb_is_fav(jb_list[i].sound) : jb_tab == 1 ? jb_list[i].is_sfx : !jb_list[i].is_sfx;
    snprintf(out, size, TRF("%d of %d found"), n, all);
}
static const char* jb_card_note = "";
static const char* jb_card_line(void)
{
    static char l[96];
    snprintf(l, sizeof l, "%s%s%s", TR("SOUNDTRACK"), *jb_card_note ? "  ·  " : "", jb_card_note);
    return l;
}
static void jb_stroke(float x0, float y0, float x1, float y1, float width, unsigned c);
static void jb_album_card(int album, float x, float y, float w, float h, int on)
{
    SDL_Color a, b;
    jb_album_colors(album, &a, &b);
    SDL_Texture* pic = jb_tile(album);
    if (skin) {   /* the game's picture, its middle darkened for the logo; the other album dimmed, the chosen one tagged */
        const float r = 20;
        if (pic) {
            nui_box(x + 2, y + 7, w - 4, h, r, 0x000000, 16);   /* (nui_card's shadow) */
            nui_box(x, y + 3, w, h, r, 0x000000, 26);
            jb_tile_fan(x, y, w, h, r, pic, 0xffffff, 255, 255);
            jb_tile_fan(x, y, w, h, r, NULL, 0x000000, jb_tiles[album].mid, jb_tiles[album].edge);
        } else nui_card(x, y, w, h, r, (unsigned)a.r << 16 | (unsigned)a.g << 8 | a.b, 255);
        jb_album_logo(album, x + w / 2, y + h / 2, w - 90, h - 24);
        if (!on) nui_box(x, y, w, h, r, 0x000000, 0x8c);
        else {   /* the tag: a check in the game's colour, top right */
            nui_box(x + w - 42, y + 10, 32, 32, 16, 0xffffff, 255);
            nui_box(x + w - 39, y + 13, 26, 26, 13, skin->accent, 255);
            const float cx = x + w - 26, cy = y + 26;   /* (drawn: the font's check is too small to read here) */
            jb_stroke(cx - 6.5f, cy + 0.5f, cx - 2, cy + 5, 3, 0xffffff);
            jb_stroke(cx - 3, cy + 5, cx + 6.5f, cy - 5, 3, 0xffffff);
        }
        focus_r = r;
        hit(I_JB_ALBUM, album, x, y, w, h);
        focus_r = -1;
        return;
    }
    if (on) fill_round(x - 3, y - 3, w + 6, h + 6, 6, ld->pal->play, 255);
    if (pic) {
        jb_tile_fan(x, y, w, h, 4, pic, 0xffffff, 255, 255);
        jb_tile_fan(x, y, w, h, 4, NULL, 0x000000, jb_tiles[album].mid, jb_tiles[album].edge);
        jb_album_logo(album, x + w / 2, y + h / 2 - 6, w - 80, h - 40);
        text(F_TINY, x + 12, y + h - 22, 0xffffff, 200, LEFT, on ? jb_card_line() : "SOUNDTRACK");
        if (!on) fill_round(x, y, w, h, 4, 0x000000, 0x66);
        hit(I_JB_ALBUM, album, x, y, w, h);
        return;
    }
    gradient(x, y, w, h, a, b, 0);
    for (int i = 0; i < 4; i++) {   /* the sleeve's print: slanted bands */
        const float bx = x + w - 130 + i * 30;
        const SDL_Color ink = {255, 255, 255, (Uint8)(26 - i * 5)};
        const SDL_Vertex v[4] = {{{bx + 34, y}, ink, {0, 0}}, {{bx + 48, y}, ink, {0, 0}}, {{bx + 14, y + h}, ink, {0, 0}}, {{bx, y + h}, ink, {0, 0}}};
        const int idx[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(ren, NULL, v, 4, idx, 6);
    }
    jb_album_logo(album, x + w / 2, y + h / 2 - 6, w - 80, h - 40);
    text(F_TINY, x + 12, y + h - 22, 0xffffff, 200, LEFT, on ? jb_card_line() : "SOUNDTRACK");
    if (!on) fill(x, y, w, h, 0x000000, 0x66);
    hit(I_JB_ALBUM, album, x, y, w, h);
}

static void jb_tri(float x0, float y0, float x1, float y1, float x2, float y2, unsigned c)
{
    const SDL_Color ink = rgba(c, 255);
    const SDL_Vertex v[3] = {{{x0, y0}, ink, {0, 0}}, {{x1, y1}, ink, {0, 0}}, {{x2, y2}, ink, {0, 0}}};
    SDL_RenderGeometry(ren, NULL, v, 3, NULL, 0);
}
static void jb_stroke(float x0, float y0, float x1, float y1, float width, unsigned c)
{
    const float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    const float nx = -dy / len * width / 2, ny = dx / len * width / 2;
    jb_tri(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c);
    jb_tri(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
}

enum { JB_IC_PREV, JB_IC_PLAY, JB_IC_PAUSE, JB_IC_NEXT, JB_IC_SHUFFLE, JB_IC_LOOP, JB_IC_NOTE, JB_IC_SPEAKER };

/* the transport's signs, drawn (the font has none), centred on (x, y) */
static void jb_icon(int icon, float x, float y, unsigned c)
{
    switch (icon) {
    case JB_IC_PLAY: jb_tri(x - 8, y - 13, x + 14, y, x - 8, y + 13, c); break;
    case JB_IC_PAUSE: fill(x - 9, y - 12, 6, 24, c, 255); fill(x + 3, y - 12, 6, 24, c, 255); break;
    case JB_IC_NEXT: jb_tri(x - 11, y - 10, x + 6, y, x - 11, y + 10, c); fill(x + 7, y - 10, 4, 20, c, 255); break;
    case JB_IC_PREV: jb_tri(x + 11, y - 10, x - 6, y, x + 11, y + 10, c); fill(x - 11, y - 10, 4, 20, c, 255); break;
    case JB_IC_SHUFFLE:
        jb_stroke(x - 14, y - 8, x - 6, y - 8, 3, c); jb_stroke(x - 7, y - 8, x + 5, y + 8, 3, c); jb_stroke(x + 4, y + 8, x + 9, y + 8, 3, c);
        jb_stroke(x - 14, y + 8, x - 6, y + 8, 3, c); jb_stroke(x - 7, y + 8, x + 5, y - 8, 3, c); jb_stroke(x + 4, y - 8, x + 9, y - 8, 3, c);
        jb_tri(x + 8, y - 13, x + 15, y - 8, x + 8, y - 3, c); jb_tri(x + 8, y + 3, x + 15, y + 8, x + 8, y + 13, c);
        break;
    case JB_IC_LOOP:
        jb_arc(x, y, 10, 3, 0.45f, 5.6f, c, c, 255);
        jb_tri(x + 4, y - 11, x + 14, y - 8, x + 7, y - 1, c);
        break;
    case JB_IC_NOTE:
        jb_circle(x - 6, y + 7, 4, c, 255); jb_circle(x + 6, y + 5, 4, c, 255);
        jb_stroke(x - 3, y + 7, x - 3, y - 8, 2, c); jb_stroke(x + 9, y + 5, x + 9, y - 10, 2, c); jb_stroke(x - 4, y - 7, x + 10, y - 10, 4, c);
        break;
    case JB_IC_SPEAKER:
        fill(x - 8, y - 3, 5, 6, c, 255); jb_tri(x - 6, y, x + 1, y - 7, x + 1, y + 7, c);
        jb_arc(x + 1, y, 6, 1.5f, -0.8f, 0.8f, c, c, 255);
        break;
    }
}

/* a transport button: a chosen (on) one is filled; disabled it takes no focus or touch */
static void jb_button(int kind, float x, float y, float w, float h, float rad, int on, int enabled, int icon, const char* caption)
{
    if (skin) nui_card(x, y, w, h, fminf(rad, 20) + 8, on ? ld->pal->play : enabled ? C->group : C->nav, 255);
    else if (on) fill_round(x, y, w, h, rad, ld->pal->play, 255);
    else framed(x, y, w, h, rad, 1.5f, C->group_line, enabled ? C->group : C->nav);
    const unsigned ink = on ? ld->pal->play_text : enabled ? C->tab_active : C->muted;
    jb_icon(icon, x + w / 2, y + h / 2 - (caption ? 7 : 0), ink);
    if (caption) text(F_TINY, x + w / 2, y + h - 19, ink, 255, CENTER, caption);
    if (enabled) { focus_r = fminf(rad, 20) + 8; hit(kind, 0, x, y, w, h); focus_r = -1; }
}

/* Visualizer bands: RMS of the PCM at the playback position (read under the audio lock), fast attack, slow decay. */
static void jb_visual_update(void)
{
    SDL_AudioDeviceID device = jb_dev;
    if (device) SDL_LockAudioDevice(device);
    if (jb_song.pcm && jb_song.frames > 0 && !jb_paused && !jb_ended) {
        const int window = jb_dev_rate > 0 ? jb_dev_rate / 120 : 256;
        for (int band = 0; band < JB_VIS_BANDS; band++) {
            double energy = 0;
            for (int sample = 0; sample < window; sample++) {
                const long long frame = (jb_pos + (long long)band * window + sample) % jb_song.frames;
                const float left = jb_song.pcm[frame * 2] / 32768.f;
                const float right = jb_song.pcm[frame * 2 + 1] / 32768.f;
                energy += (left * left + right * right) * 0.5;
            }
            const float rms = sqrtf((float)(energy / window));
            const float target = fminf(1.f, rms * 4.5f);
            jb_visual_bands[band] = target > jb_visual_bands[band]
                ? jb_visual_bands[band] + (target - jb_visual_bands[band]) * 0.7f
                : jb_visual_bands[band] * 0.88f;
        }
    } else {
        for (int band = 0; band < JB_VIS_BANDS; band++) jb_visual_bands[band] *= 0.9f;
    }
    if (device) SDL_UnlockAudioDevice(device);
}

/* ---- the page ---- */

/* the line under the song's name: what it does, and that the game plays the player's own music for it */
static const char* jb_status(const JbTrack* t, int preparing)
{
    static char line[200];
    const char* sub = t ? jb_waiting() ? "Preparing..." : jb_ended ? "Played to its end." : jb_paused ? "Paused." : !jb_loop ? jb_advance ? "Goes on to the next one." : "Plays to its end."
                          : jb_song.loop_end > 0 ? "Its loop repeats while Loop is on." : "Plays once."
                        : preparing ? "Preparing..." : "Pick a song";
    const int own = jb_own_which();
    if (is_focused(I_JB_OWN, 0) && own >= 0) return jb_own_file(&jb_list[own]) ? "Your music plays in the game for this song" : "Play your own music in the game for this song";
    if (!t || !jb_own_file(t)) return sub;
    snprintf(line, sizeof line, "%s · %s", TR(sub), TR("Yours in the game"));
    return line;
}
/* search and order, right of the tabs up to `right`: what is looked for and the order in effect are their words */
static void jb_list_tools(float right, float y, float h)
{
    const char* order = JB_SORT_NAME_[jb_sort];
    const float sw = text_width(F_SMALL, order) + 20, room = 250 - sw - 10;
    const char* find = jb_query[0] ? fit(F_SMALL, jb_query, room - 20) : "Search";
    const float fw = text_width(F_SMALL, find) + 20;
    tab(I_JB_SEARCH, 0, right - sw - 10 - fw, y, fw, h, 9, F_SMALL, (h - 24) / 2 + 1, find, jb_query[0] != 0);
    tab(I_JB_SORT, 0, right - sw, y, sw, h, 9, F_SMALL, (h - 24) / 2 + 1, order, jb_sort != 0);
}
/* the progress line's item, the volume between the times, the note button: placed by each look */
static void jb_volume_draw(float x, float mid, float w)
{
    char v[8]; snprintf(v, sizeof v, "%d%%", jb_volume);
    const int on = is_focused(I_JB_VOLUME, 0);
    const unsigned ink = skin ? (on ? 0xffffff : NUI_DIM) : on ? C->tab_active : C->muted;
    jb_volume_at = (SDL_FRect){x + 22, mid - 2, w - 22 - 46, 4};
    const SDL_FRect r = jb_volume_at;
    jb_icon(JB_IC_SPEAKER, x + 8, mid, ink);
    fill(r.x, mid - 1, r.w, 2, skin ? 0xffffff : C->group_line, skin ? 60 : 255);
    fill(r.x, mid - 1, r.w * jb_volume / 100, 2, ink, 255);
    jb_circle(r.x + r.w * jb_volume / 100, mid, on ? 5 : 4, ink, 255);
    text_mid(F_TINY, x + w, mid, ink, 255, RIGHT, v);
    focus_r = 6;
    hit(I_JB_VOLUME, 0, x - 4, mid - 11, w + 8, 22);
    focus_r = -1;
}
static void jb_seek_item(float x, float y, float w, int playing)
{
    jb_seek_at = (SDL_FRect){x, y - 2, playing ? w : 0, 4};
    if (!playing) return;
    focus_r = 6;
    hit(I_JB_SEEK, 0, x - 8, y - 11, w + 16, 22);
    focus_r = -1;
}
static void jb_own_button(float x, float y, float w, float h, const JbTrack* t)
{
    const int own = jb_own_file(t) != NULL;
    if (!skin) framed(x, y, w, h, 9, 1.5f, C->group_line, C->group);
    jb_icon(JB_IC_NOTE, x + w / 2, y + h / 2, skin ? (own ? NUI_GOLD : is_focused(I_JB_OWN, 0) ? 0xffffff : NUI_GREY) : own ? 0xe0a020 : C->tab_active);
    focus_r = 9;
    hit(I_JB_OWN, 0, x, y, w, h);
    focus_r = -1;
}

static void draw_jukebox_nui(void);
/* The state is copied under jb_mu, then drawn from the copy. */
static void draw_jukebox(void)
{
    jb_prefs_load();
    if (skin) { draw_jukebox_nui(); jb_own_draw(); return; }
    jb_lx = 520; jb_ly = 254; jb_lw = 716; jb_lh = 410; jb_rh = 40;
    float sx, sy, sw, sh;
    sheet(&sx, &sy, &sw, &sh);
    pthread_mutex_lock(&jb_mu);
    const int state = jb_state, all = jb_n, making = jb_making, wanted = jb_want;
    if (state == 2) jb_view_make();
    const int n = state == 2 ? jb_vn : 0;
    char why[200]; snprintf(why, sizeof why, "%s", jb_why);
    pthread_mutex_unlock(&jb_mu);
    if (state == 0 && jb_album_want < 0) jb_open();   /* (the launcher's game changed under the page) */

    const int album = jb_album_want >= 0 ? jb_album_want : jb_album_shown();
    const int playing = jb_playing >= 0 && jb_playing < all ? jb_playing : -1;
    const int selected = state == 2 ? jb_at(jb_sel) : -1;
    const JbTrack* shown = playing >= 0 ? &jb_list[playing] : selected >= 0 && selected < all ? &jb_list[selected] : NULL;
    const int running = playing >= 0 && !jb_paused && !jb_ended;
    float out;
    const float angle = jb_disc_motion(&out);

    /* the albums, over the list; how many are listed on the chosen one */
    char cnt[64] = "";
    if (state == 2) jb_count(n, cnt, sizeof cnt);
    jb_card_note = cnt;
    if (ld->ngames > 1) for (int i = 0; i < 2; i++) jb_album_card(i, JB_LIST_X + i * 364, 96, 352, 96, i == album);
    else text(F_SMALL, JB_LIST_X + JB_LIST_W, 170, C->muted, 255, RIGHT, cnt);

    static const char* const tab_name[3] = {T_jukebox_tab_music, T_jukebox_tab_sfx, T_jukebox_tab_favorites};
    tabs(I_JBTAB, tab_name, 3, jb_tab, JB_LIST_X, 204, 0, 0, 10, 8);   /* (ZL / ZR change them too) */
    jb_list_tools(JB_LIST_X + JB_LIST_W, 208, 32);

    /* the list */
    group_box(JB_LIST_X, JB_LIST_Y, JB_LIST_W, JB_LIST_H);
    const float lx = JB_LIST_X, ly = JB_LIST_Y, lw = JB_LIST_W;
    if (state == 1 || state == 0) text(F_BODY, lx + 24, ly + 24, C->muted, 255, LEFT, "Reading the songs on your disc...");
    else if (state < 0) text_wrap(F_BODY, lx + 24, ly + 24, lw - 48, 0xd06a3a, 255, why, 1);
    else if (!n) text_wrap(F_BODY, lx + 24, ly + 24, lw - 48, C->muted, 255, jb_query[0] ? "Nothing matches that search." : jb_tab == 2
             ? "No favorites yet. Pick a song or a sound effect and press Favorite under the player to add it here."
             : jb_tab == 1 ? "This disc has no sound effects the Jukebox can play." : "This disc has no songs.", 1);
    else {
        const int rows = list_fit(JB_LIST_H, JB_ROW_H);
        jb_rows = rows;
        /* The focused song kept in view, a row of the next ones showing. The focus is a place among the rows drawn,
         * so when they move it moves back with them: kept on the same song (it ran on to the end of the list once,
         * each frame's scroll taking the next song) */
        list_follow(I_TRACK, &jb_first, jb_sel, rows, n);
        if (jb_first > n - rows) jb_first = n > rows ? n - rows : 0;
        const int first = jb_first;
        LIST_EACH(i, first, rows, n) {
            const int at = jb_view[i];
            const JbTrack* t = &jb_list[at];
            const int on = at == playing;
            const float ry = list_row(I_TRACK, i, lx, ly, lw, JB_ROW_H, i, first, on, 1);
            const unsigned ink = on ? C->tab_active : t->is_short ? C->muted : C->label;
            if (on) {   /* three little bars, moving while it plays */
                const double now = armTicksToNs(armGetSystemTick()) / 1e9;
                for (int k = 0; k < 3; k++) {
                    const float bh = running ? 7 + 9 * fabsf(sinf((float)fmod(now * (5 + k), 6.2831853) + k)) : 8;
                    fill(lx + 24 + k * 7, ry + 28 - bh, 4, bh, C->tab_active, 255);
                }
            } else {
                char num[12]; snprintf(num, sizeof num, "%d", i + 1);
                text(F_SMALL, lx + 34, ry + 11, C->muted, 255, CENTER, at == making || at == wanted ? "…" : num);
            }
            char len[16] = ""; if (t->seconds > 0) clock_text(t->seconds, len, sizeof len);
            text(F_BODY, lx + 62, ry + 8, ink, 255, LEFT, fit(F_BODY, t->name, lw - 290));
            if (jb_tab != 2 && jb_is_fav(t->sound)) text(F_BODY, lx + lw - 200, ry + 8, 0xe0a020, 255, CENTER, "★");
            text(F_SMALL, lx + lw - 176, ry + 11, C->muted, 255, LEFT, jb_own_file(t) ? "Yours" : t->is_sfx ? "Sound effect" : t->is_short ? "Jingle" : "Music");
            text(F_SMALL, lx + lw - 24, ry + 11, C->muted, 255, RIGHT, len);
        }
        if (n > rows) {   /* where in the list */
            const float track_h = JB_LIST_H - 16, knob = fmaxf(30, track_h * rows / n);
            fill_round(lx + lw - 10, ly + 8 + (track_h - knob) * first / (n - rows), 4, knob, 2, C->muted, 180);
        }
    }

    /* the player */
    framed(44, 96, 460, 568, 14, 1, C->group_line, C->group);
    group_title(64, 110, T_jukebox_title);
    text(F_TINY, 484, 110, C->muted, 255, RIGHT, playing < 0 ? "" : running ? "NOW PLAYING" : jb_ended ? "ENDED" : "PAUSED");
    jb_draw_disc(262 + 108 * out, 244, 104, shown, angle, art[album].logo, art[album].aspect);
    {   /* the sleeve, over the disc */
        SDL_Color a, b;
        jb_album_colors(album, &a, &b);
        const float x = 64, y = 134, s = 220;
        fill(x + 5, y + 7, s, s, 0x000000, 0x38);
        gradient(x, y, s, s, a, b, 1);
        const SDL_Rect clip = {(int)x, (int)y, (int)s, (int)s};
        SDL_RenderSetClipRect(ren, &clip);
        for (int i = 0; i < 5; i++) jb_ring(x + s, y + s, 46 + 34 * i, 12, 0xffffff, 22 - i * 3);
        SDL_RenderSetClipRect(ren, NULL);
        jb_album_logo(album, x + s / 2, y + s / 2 - 16, s - 36, s - 100);
        text(F_TINY, x + 14, y + s - 24, 0xffffff, 210, LEFT, "ORIGINAL SOUNDTRACK");
        fill(x + s - 4, y, 4, s, 0x000000, 0x50);   /* (the opening the disc comes out of) */
    }
    if (jb_visual_on) {
        jb_visual_update();
        const float gap = 420.0f / JB_VIS_BANDS;
        for (int i = 0; i < JB_VIS_BANDS; i++) {
            const float h = 3 + jb_visual_bands[i] * 37;
            fill_round(64 + i * gap + 1, 406 - h, gap - 3, h, 2, i % 4 ? C->toggle_on : ld->pal->play, 235);
        }
    }

    const JbTrack* t = playing >= 0 ? &jb_list[playing] : NULL;
    const int own = jb_own_which();
    text(F_H2, 274, 414, t ? C->text : C->muted, 255, CENTER, fit(F_H2, t ? t->name : T_jukebox_now, own >= 0 ? 330 : 420));
    if (own >= 0) jb_own_button(446, 414, 38, 34, &jb_list[own]);
    const char* sub = jb_status(t, making >= 0 || wanted >= 0 || jb_album_want >= 0);
    if (why[0]) text(F_SMALL, 274, 448, 0xd06a3a, 255, CENTER, fit(F_SMALL, why, 420));
    else text(F_SMALL, 274, 448, C->muted, 255, CENTER, fit(F_SMALL, sub, 420));

    {   /* how far */
        const double at = t ? jb_now() : 0, total = t ? jb_total() : 0;
        const float done = total > 0 ? 420 * (float)fmin(1, at / total) : 0;
        fill_round(64, 478, 420, 8, 4, C->group_line, 255);
        if (done > 0) fill_round(64, 478, fmaxf(8, done), 8, 4, ld->pal->play, 255);
        if (t) jb_circle(64 + done, 482, 8, ld->pal->play, 255);
        char a[16], b[16]; clock_text(at, a, sizeof a); clock_text(total, b, sizeof b);
        text(F_SMALL, 64, 492, C->muted, 255, LEFT, a);
        text(F_SMALL, 484, 492, C->muted, 255, RIGHT, b);
        jb_seek_item(64, 482, 420, t != NULL);
        jb_volume_draw(164, 504, 220);
    }

    jb_button(I_JB_SHUFFLE, 68, 526, 70, 58, 12, jb_shuffle, 1, JB_IC_SHUFFLE, jb_shuffle ? "Shuffle" : "In turn");
    jb_button(I_JBPREV, 154, 526, 70, 58, 12, 0, n > 0, JB_IC_PREV, NULL);
    jb_button(I_JBPLAY, 238, 519, 72, 72, 36, 1, state == 2, running ? JB_IC_PAUSE : JB_IC_PLAY, NULL);
    jb_button(I_JBNEXT, 324, 526, 70, 58, 12, 0, n > 0, JB_IC_NEXT, NULL);
    jb_button(I_JBLOOP, 410, 526, 70, 58, 12, jb_loop || jb_advance, 1, JB_IC_LOOP, jb_loop ? "Loop" : jb_advance ? "In order" : "Once");

    {   /* the star: the playing track's, else the focused one's */
        const int which = playing >= 0 ? playing : selected;
        const int fav = which >= 0 && jb_is_fav(jb_list[which].sound);
        button(I_JBFAV, 0, 68, 608, 148, 42, fav ? "★ Favorite" : "☆ Favorite", state == 2 && which >= 0);
    }
    button(I_JBSTOP, 0, 228, 608, 92, 42, "Stop", playing >= 0);
    button(I_JBVIZ, 0, 332, 608, 148, 42, jb_visual_on ? "Spectrum: on" : "Spectrum: off", 1);

    if (jb_autoplay >= 0 && state == 2) { jb_sel = jb_autoplay < n ? jb_autoplay : 0; jb_pick(jb_at(jb_sel)); jb_autoplay = -1; }
    jb_own_draw();
}

/* ---- the page in the look (skin.h): the music player's column and list ---- */

/* game g's cover (ld->games): its backdrop and its logo (art[], launcher.c art_load), its colours without a backdrop; the
 * main menu's too
 * (home.h) */
static void ui_game_cover(int g, float x, float y, float s, int alpha)
{
    const NuiSkin* k = &NUI_SKINS[g >= 0 && g < ld->ngames && !strcmp(ld->games[g].id, "xd")];
    const Art* a = g >= 0 && g < 2 ? &art[g] : NULL;
    ui_cover_draw(&(UiCover){x, y, s, a ? a->logo : NULL, a ? a->aspect : 0, k->tint0, k->tint1, g >= 0 && g < ld->ngames ? ld->games[g].name : "", alpha,
                             a ? a->bg : NULL, a ? a->bg_w : 0, a ? a->bg_h : 0});
}


/* h:mm:ss, or m:ss under an hour */
static void jb_long_clock(double seconds, char* out, size_t size)
{
    const long whole = seconds > 0 ? (long)(seconds + 0.5) : 0;
    if (whole >= 3600) snprintf(out, size, "%ld:%02ld:%02ld", whole / 3600, whole / 60 % 60, whole % 60);
    else snprintf(out, size, "%ld:%02ld", whole / 60, whole % 60);
}
/* the shown tab's length in all: 1 and *total when every song's length is known (the disc's own data), else 0 */
static int jb_view_length(int n, double* total)
{
    double t = 0;
    for (int i = 0; i < n; i++) {
        const double s = jb_list[jb_view[i]].seconds;
        if (!(s > 0)) return 0;
        t += s;
    }
    *total = t;
    return n > 0;
}
/* a few words on the album and the tab: only what is so (from the disc, played here, which songs) */
static const char* jb_about(int album, int tab)
{
    const int xd = album >= 0 && album < ld->ngames && !strcmp(ld->games[album].id, "xd");
    if (tab == 1) return "The game's sound effects one by one: menu sounds, battle sounds and jingles, read from your own disc.";
    if (tab == 2) return "The songs and sounds of this game you marked as favorites. Mark more with Favorite under the player.";
    return xd ? "The music of Orre five years on, from Gateon Port to Cipher's last stand, read straight from your own disc and played by the launcher itself."
              : "Battle themes, town music and jingles of Orre's desert, read straight from your own disc and played by the launcher itself, without starting the game.";
}
/* a transport button in the look: its sign alone, white (gold when its mode is on, dim when it can't be used) */
static void jb_key(int kind, float cx, float mid, int on, int enabled, int icon, float size)
{
    const float w = 54, h = 46;
    const unsigned ink = !enabled ? 0x56565c : on ? NUI_GOLD : 0xffffff;
    if (size != 1) {   /* (Play: larger) */
        if (icon == JB_IC_PLAY) jb_tri(cx - 10, mid - 16, cx + 17, mid, cx - 10, mid + 16, ink);
        else { fill(cx - 11, mid - 15, 7, 30, ink, 255); fill(cx + 4, mid - 15, 7, 30, ink, 255); }
    } else jb_icon(icon, cx, mid, ink);
    if (enabled) hit(kind, 0, cx - w / 2, mid - h / 2, w, h);
}

/* a vinyl record: black, its grooves, two still glints, a label of the game's colour with its logo turning, the hole */
static void jb_vinyl(float cx, float cy, float r, float angle, int g)
{
    const NuiSkin* k = &NUI_SKINS[g >= 0 && g < ld->ngames && !strcmp(ld->games[g].id, "xd")];
    jb_circle(cx + 2, cy + 4, r, 0x000000, 0x60);
    jb_circle(cx, cy, r, 0x101012, 255);
    for (int i = 0; i < 9; i++) jb_ring(cx, cy, r * (0.46f + 0.058f * i), 1, 0x3a3a40, 150);
    jb_ring(cx, cy, r - 1, 2, 0x2a2a2e, 255);
    jb_arc(cx, cy, r * 0.72f, r * 0.5f, -2.3f, -1.8f, 0xffffff, 0xffffff, 26);
    jb_arc(cx, cy, r * 0.72f, r * 0.5f, 0.85f, 1.35f, 0xffffff, 0xffffff, 18);
    jb_circle(cx, cy, r * 0.38f, k->tint0, 255);
    jb_ring(cx, cy, r * 0.38f, 2, k->tint1, 255);
    const Art* a = g >= 0 && g < 2 ? &art[g] : NULL;
    if (a && a->logo && a->aspect > 0) {
        const float w = fminf(r * 0.62f, r * 0.45f * a->aspect), h = w / a->aspect;
        SDL_RenderCopyExF(ren, a->logo, NULL, &(SDL_FRect){cx - w / 2, cy - h / 2, w, h}, angle * 57.29578, NULL, SDL_FLIP_NONE);
    }
    jb_circle(cx, cy, r * 0.045f, 0x050506, 255);
}

static void draw_jukebox_nui(void)
{
    nui_backdrop(1);
    pthread_mutex_lock(&jb_mu);
    const int state = jb_state, all = jb_n, making = jb_making, wanted = jb_want;
    if (state == 2) jb_view_make();
    const int n = state == 2 ? jb_vn : 0;
    char why[200]; snprintf(why, sizeof why, "%s", jb_why);
    pthread_mutex_unlock(&jb_mu);
    if (state == 0 && jb_album_want < 0) jb_open();   /* (the launcher's game changed under the page) */

    const int album = jb_album_want >= 0 ? jb_album_want : jb_album_shown();
    const int playing = jb_playing >= 0 && jb_playing < all ? jb_playing : -1;
    const int selected = state == 2 ? jb_at(jb_sel) : -1;
    const int running = playing >= 0 && !jb_paused && !jb_ended;
    ui_list = UI_LIST_PLAYER;
    jb_lx = UI_LIST_X - 50; jb_ly = UI_LIST_Y; jb_lw = UI_LIST_W + 50; jb_rh = UI_LIST_ROW; jb_lh = 10 * UI_LIST_ROW;

    /* The album: its sleeve (the cover) with its record half out of it, the label the game's logo, turning while a song
     * plays. Another album chosen (X, or A on the record): the record slides into its sleeve, the sleeve changes, the
     * new record slides out. The sleeve is the shown album's item, the record the other album's. */
    {
        static int sleeve = -1;
        static float out;
        static double last;
        const double t = nui_clock();
        const float dt = last > 0 ? (float)fmin(0.1, t - last) : 0;
        last = t;
        if (sleeve < 0 || sleeve >= ld->ngames) { sleeve = album; out = 0; }
        if (sleeve != album) { out -= dt * 4; if (out <= 0) { out = 0; sleeve = album; } }
        else out = fminf(1, out + dt * 2.5f);
        const float s = 140, sx = UI_COLUMN_X, sy = 36, r = 62;
        const float cx = sx + s / 2 + 92 * nui_ease(out), cy = sy + s / 2;
        float spin_out;
        const float angle = jb_disc_motion(&spin_out);
        const JbTrack* now = jb_playing >= 0 && jb_playing < all ? &jb_list[jb_playing] : NULL;
        (void)now;
        if (out > 0.01f) jb_vinyl(cx, cy, r, angle, sleeve);
        fill(sx + 6, sy + 10, s, s, 0x000000, 120);   /* (the sleeve's shade on the record) */
        ui_game_cover(sleeve, sx, sy, s, 255);
        if (ld->ngames > 1)   /* the two albums named beside the record: the one playing white, A (or X anywhere) takes the other */
            for (int i = 0; i < 2; i++) {
                const float ex = sx + s + 112, ey = sy + 30 + i * 44;
                const char* name = ld->games[i].short_name && *ld->games[i].short_name ? ld->games[i].short_name : ld->games[i].name;
                text_mid(F_LABEL, ex, ey + 17, i == album ? 0xffffff : NUI_GREY, 255, LEFT, fit(F_LABEL, name, 430 - ex));
                hit(I_JB_ALBUM, i, ex - 4, ey, 430 - ex + 8, 34);
            }
    }

    /* the tabs over the list */
    static const char* const tab_name[3] = {T_jukebox_tab_music, T_jukebox_tab_sfx, T_jukebox_tab_favorites};
    tabs_s(I_JBTAB, tab_name, 3, jb_tab, UI_LIST_X, 6, 0, 0, 0, 0, TAB_STYLE(.h = 34, .gap = 26, .pad = 4));   /* (ZL / ZR change them too) */
    jb_list_tools(UI_LIST_X + UI_LIST_W, 6, 34);

    /* the list */
    const float lx = UI_LIST_X;
    if (state == 1 || state == 0) text_mid(F_LABEL, lx, UI_LIST_Y + 26, NUI_GREY, 255, LEFT, "Reading the songs on your disc...");
    else if (state < 0) text_wrap(F_BODY, lx, UI_LIST_Y + 14, UI_LIST_W, 0xd06a3a, 255, why, 1);
    else if (!n) text_wrap(F_LABEL, lx, UI_LIST_Y + 14, UI_LIST_W, NUI_GREY, 255, jb_query[0] ? "Nothing matches that search." : jb_tab == 2
             ? "No favorites yet. Pick a song or a sound effect and press Favorite under the player to add it here."
             : jb_tab == 1 ? "This disc has no sound effects the Jukebox can play." : "This disc has no songs.", 1);
    else {
        const int rows = 10;
        jb_rows = rows;
        list_follow(I_TRACK, &jb_first, jb_sel, rows, n);
        if (jb_first > n - rows) jb_first = n > rows ? n - rows : 0;
        const int first = jb_first;
        LIST_EACH(i, first, rows, n) {
            const int at = jb_view[i];
            const JbTrack* t = &jb_list[at];
            const int on = ui_list_row_item(I_TRACK, i, i, first);
            char num[12], value[64] = "", len[16] = "";
            snprintf(num, sizeof num, "%02d", i + 1);
            if (at == making || at == wanted) snprintf(num, sizeof num, "...");
            if (t->seconds > 0) clock_text(t->seconds, len, sizeof len);
            const int star = jb_tab != 2 && jb_is_fav(t->sound), own = jb_own_file(t) != NULL;
            snprintf(value, sizeof value, "%s%s%s%s", star ? "★   " : "", own ? TR("Yours") : "", own ? "   " : "", len);
            ui_list_row_draw(&(UiListRow){UI_LIST_Y + (i - first) * UI_LIST_ROW, num, at == playing ? (running ? 1 : 2) : 0, t->name, value, on || at == playing, 0});
        }
        ui_list_scroll(first, rows, n, UI_LIST_Y + 8, rows * UI_LIST_ROW - 16);
    }

    /* the column: the album's name, how many and how long, a few words on it */
    char meta[96] = "";
    if (state == 2) {
        jb_count(n, meta, sizeof meta);
        double total;
        if (jb_view_length(n, &total)) {
            char t[24];
            jb_long_clock(total, t, sizeof t);
            const size_t l = strlen(meta);
            snprintf(meta + l, sizeof meta - l, " / %s", t);
        }
    }
    const float lh = fonts[F_PLAY].size * 1.38f;
    const char* name = album >= 0 && album < ld->ngames ? ld->games[album].name : "";
    const int two = text_wrap(F_PLAY, 0, 0, UI_COLUMN_W, 0, 0, name, 0) > lh + 1;
    ui_column_draw(&(UiColumn){UI_COLUMN_X, 196, UI_COLUMN_W, name, meta, jb_about(album, jb_tab), two ? 3 : 4});

    /* the player */
    const JbTrack* t = playing >= 0 ? &jb_list[playing] : NULL;
    const float px0 = UI_COLUMN_X, pw = UI_COLUMN_W;
    const int own = jb_own_which();
    text_mid(F_LABEL, px0, 432, t ? 0xffffff : NUI_DIM, 255, LEFT, fit(F_LABEL, t ? t->name : T_jukebox_now, own >= 0 ? pw - 50 : pw));
    if (own >= 0) jb_own_button(px0 + pw - 40, 415, 40, 32, &jb_list[own]);
    const char* sub = jb_status(t, making >= 0 || wanted >= 0 || jb_album_want >= 0);
    if (why[0]) text_mid(F_SMALL, px0, 460, 0xd06a3a, 255, LEFT, fit(F_SMALL, why, pw));
    else text_mid(F_SMALL, px0, 460, NUI_DIM, 255, LEFT, fit(F_SMALL, sub, pw));
    if (jb_visual_on) {   /* the spectrum: thin gold bars over the progress line */
        jb_visual_update();
        const float gap = pw / JB_VIS_BANDS;
        for (int i = 0; i < JB_VIS_BANDS; i++) {
            const float h = 1 + jb_visual_bands[i] * 26;
            fill(px0 + i * gap + 1, 508 - h, gap - 3, h, NUI_GOLD, 150);
        }
    }
    {   /* how far */
        const double at = t ? jb_now() : 0, total = t ? jb_total() : 0;
        const float done = total > 0 ? pw * (float)fmin(1, at / total) : 0;
        fill(px0, 513, pw, 2, 0xffffff, 60);
        if (done > 0) fill(px0, 513, done, 2, NUI_GOLD, 255);
        if (t) nui_box(px0 + done - 5, 509, 10, 10, 5, 0xffffff, 255);
        char a[16], b[16]; clock_text(at, a, sizeof a); clock_text(total, b, sizeof b);
        text_mid(F_SMALL, px0, 534, NUI_DIM, 255, LEFT, a);
        text_mid(F_SMALL, px0 + pw, 534, NUI_DIM, 255, RIGHT, b);
        jb_seek_item(px0, 514, pw, t != NULL);
        jb_volume_draw(px0 + 90, 536, pw - 180);
    }
    const float mid = 578;
    jb_key(I_JB_SHUFFLE, px0 + 22, mid, jb_shuffle, 1, JB_IC_SHUFFLE, 1);
    jb_key(I_JBPREV, px0 + 96, mid, 0, n > 0, JB_IC_PREV, 1);
    jb_key(I_JBPLAY, px0 + 170, mid, 0, state == 2, running ? JB_IC_PAUSE : JB_IC_PLAY, 1.4f);
    jb_key(I_JBNEXT, px0 + 244, mid, 0, n > 0, JB_IC_NEXT, 1);
    jb_key(I_JBLOOP, px0 + 318, mid, jb_loop || jb_advance, 1, JB_IC_LOOP, 1);
    if (jb_loop) text_mid(F_TINY, px0 + 332, mid + 11, NUI_GOLD, 255, CENTER, "1");   /* (Loop: this one song again; In order: the sign alone) */
    {   /* the star: the playing track's, else the focused one's */
        const int which = playing >= 0 ? playing : selected;
        const int fav = which >= 0 && jb_is_fav(jb_list[which].sound);
        button(I_JBFAV, 0, px0, 612, 128, 32, fav ? "★ Favorite" : "☆ Favorite", state == 2 && which >= 0);
    }
    button(I_JBSTOP, 0, px0 + 146, 612, 84, 32, "Stop", playing >= 0);
    button(I_JBVIZ, 0, px0 + 248, 612, 132, 32, jb_visual_on ? "Spectrum: on" : "Spectrum: off", 1);

    if (jb_autoplay >= 0 && state == 2) { jb_sel = jb_autoplay < n ? jb_autoplay : 0; jb_pick(jb_at(jb_sel)); jb_autoplay = -1; }
}
