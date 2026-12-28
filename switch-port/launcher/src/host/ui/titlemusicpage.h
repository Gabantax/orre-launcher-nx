/* When the start screen's music (titlemusic.h) is heard: on every page, switched on (Minus; kept across starts), and
 * only while the Jukebox has no song of its own, which goes on across the pages and the game switch (a Pokédex cry is mixed into it). Included by launcher.c after the Jukebox, whose state it reads. */

#ifdef ORRE_LAUNCHER
#define TITLE_MUSIC_FILE ORRE_DIR "/title-music.txt"
#else
#define TITLE_MUSIC_FILE gpath("/title-music.txt")
#endif
static int title_music_on = -1;   /* -1: not read yet */
static int title_music_song;      /* COLO_TITLE_SONG (settings.txt), 0: titlemusic.h's */
static int jb_drop;               /* (jb_leave below) */

static int title_music_enabled(void)
{
    if (title_music_on < 0) {
        char l[16] = "";
        FILE* f = fopen(TITLE_MUSIC_FILE, "r");
        if (f) { if (!fgets(l, sizeof l, f)) l[0] = 0; fclose(f); }
        title_music_on = strncmp(l, "off", 3) != 0;
    }
    return title_music_on;
}

static void title_music_toggle(void)
{
    title_music_on = !title_music_enabled();
    if (!title_music_on) {   /* (off is all music off: a Jukebox song that goes on beside the pages stops too) */
        pthread_mutex_lock(&jb_mu); jb_drop = jb_want >= 0 || jb_making >= 0; jb_want = -1; pthread_mutex_unlock(&jb_mu);
        if (jb_playing >= 0) jb_stop();
    }
    if (!write_file(TITLE_MUSIC_FILE, title_music_on ? "on\n" : "off\n")) colo_log("launcher: cannot keep the title music setting\n");
    say(title_music_on ? "Title music on." : "Title music off.");
}

/* the Colosseum disc, in its own folder, whichever game is shown (looked for once); "" when it isn't there */
static const char* title_music_iso(void)
{
    static char iso[512];
    static int looked;
    if (!looked) {
        looked = 1;
        for (int i = 0; i < ld->ngames; i++) {
            char dir[320];
            if (strcmp(ld->games[i].id, "colosseum")) continue;
            jb_album_dir(i, dir, sizeof dir);
            if (!disc_in(dir, iso, sizeof iso)) iso[0] = 0;
        }
    }
    return iso;
}

/* whether the Jukebox has the sound: a song asked for, being made or running; a paused one only while its page is up */
static int title_music_blocked(int want, int making, int playing, int ended, int paused, int on_page)
{
    return want >= 0 || making >= 0 || (playing >= 0 && !ended && (!paused || on_page));
}

/* The Jukebox left: its song goes on (and one still being made starts when it is made), on every page, until it is
 * stopped or another is picked on the page, or the music is switched off (Minus, title_music_toggle). It used to be
 * stopped here: the song was cut, the title music's device opened again (SDL's audio started anew, then its 0.4 s fade):
 * seconds of silence, then the Battle Mode Menu theme. jb_drop: a song being made when the music was switched off is
 * stopped as soon as its thread starts it (title_music_frame). */
static void jb_leave(void) { jb_prefs_save(); jb_own_close(); jb_owned_for = -1; }

static void ui_sound_frame(int jukebox);   /* (uisound.h) */

static void title_music_frame(void)
{
    frame_step("loop");   /* (launcher.c: input, the pages' work) */
    pthread_mutex_lock(&jb_mu);   /* (the Jukebox's thread opens its device only while jb_making, set under this) */
    int stop = 0;
    if (jb_drop && jb_want >= 0) jb_drop = 0;   /* (another picked since: wanted) */
    else if (jb_drop) { stop = jb_playing >= 0; if (!stop && jb_making < 0) jb_drop = 0; }
    const int jukebox = title_music_blocked(jb_want, jb_making, jb_playing, jb_ended, jb_paused, page == P_JUKEBOX);
    const char* iso = title_music_iso();
    /* (a cry with a device of its own, the music having been off: it ends first) */
    const int crying = cm.dev && cm.pos < cm.frames;
    /* (not before the title is on the screen: at the start the picture is black while it is made; 8 s at most) */
    const int wanted = !jukebox && !stop && !crying && title_music_enabled() && !applet_mode && iso[0] && (mapbg_revealed() || SDL_GetTicks64() > 8000);
    if (title_music_opening(wanted)) cry_release();
    if (title_music_opening(wanted) && jb_dev) { SDL_CloseAudioDevice(jb_dev); jb_dev = 0; jb_dev_rate = 0; }   /* (idle) */
    title_music_tick(wanted, iso, title_music_song);
    ui_sound_frame(jb_want >= 0 || jb_making >= 0);
    pthread_mutex_unlock(&jb_mu);
    if (stop) jb_stop();   /* (made after the page was left; the music comes back next frame) */
    frame_step("music");
}
