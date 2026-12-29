/* The start screen's song (ui/titlemusic.h) is decoded by a second copy of the Jukebox's decoder: jukebox.c keeps one
 * open disc and its tables in globals, and the Jukebox may be at work beside us. The same source compiled again under
 * other names has its own; nothing of jukebox.c is copied. */
int title_juke_quit;   /* set: a render in progress stops at its next note */
#define JB_CANCELLED() __atomic_load_n(&title_juke_quit, __ATOMIC_ACQUIRE)
#define jb_load title_jb_load
#define jb_tracks title_jb_tracks
#define jb_render title_jb_render
#define jb_render_parts title_jb_render_parts
#define jb_unload title_jb_unload
#define jb_cache_dir title_jb_cache_dir
#define jb_cancel title_jb_cancel   /* (its header's; title_juke_quit is this copy's) */
#include "jukebox.c"
