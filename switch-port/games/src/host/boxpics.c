/* (decomp patches 9985-switch-box-pictures-at-once and XD's 9992-switch-box-pictures-at-once) The PC box's pictures
 * without the game's file chain. Both games read them one at a time, each a whole request (asked for, read, unpacked,
 * handed over: 3-4 frames), so a box filled up in seconds, and XD draws a "?" for every one still missing. Here the
 * pictures' archive (Colosseum's poke_body.fsys, 2.5 MB; XD's poke_dance.fsys, 5 MB; the packs' entries in it) is read
 * whole on a thread of its own as the box screen starts, and the game then unpacks a picture into its own resource in
 * a fraction of a millisecond. An entry that isn't there or isn't LZSS is left to the game's way.
 *
 * colo_box_pictures_begin / _end: the box screen opens / has closed (the archive is let go).
 * colo_box_picture_size: a picture's size unpacked, 0: not to be had here, -1: the archive is still being read.
 * colo_box_picture_read: unpacks it to dst (that size). COLO_BOX_PICTURES=0: the game's way. */
#include "colo.h"
#include "boxpics.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#if COLO_XD
#define ARCHIVE "/poke_dance.fsys"
#else
#define ARCHIVE "/poke_body.fsys"
#endif

extern int colo_fst_find(const char* path, u32* off, u32* len);
extern int colo_fst_entry(int e, u32* off, u32* len, int* dir);
extern s64 colo_disc_read(void* dst, u64 off, u64 len);
extern void colo_pokemon_packs_open(int entry);
extern void colo_hd_models_open(int entry);
extern void colo_gx_invalidate(gptr addr, u32 len);
#ifdef __SWITCH__
void colo_horizon_set_core(int core);
#endif

static u8* file;
static u32 file_n, file_off;
static int started;
static int state;   /* (the thread's, atomic) 0: reading, 1: read, 2: failed */
static int stop;
static pthread_t reader;

static void* read_main(void* arg)
{
    (void)arg;
#ifdef __SWITCH__
    colo_horizon_set_core(2);   /* (mostly waiting on the file service, as dvd.c's reader) */
#endif
    u32 at = 0;
    while (at < file_n && !__atomic_load_n(&stop, __ATOMIC_ACQUIRE)) {   /* in pieces: the game's own reads get in between */
        const u32 n = file_n - at < 0x40000 ? file_n - at : 0x40000;
        if (colo_disc_read(file + at, (u64)file_off + at, n) != (s64)n) break;
        at += n;
    }
    __atomic_store_n(&state, at == file_n && bp_ok(file, file_n) ? 1 : 2, __ATOMIC_RELEASE);
    return NULL;
}

void colo_box_pictures_begin(void)
{
    if (started) return;
    const char* e = getenv("COLO_BOX_PICTURES");
    if (e ? e[0] == '0' : colo_det) return;   /* (a deterministic run: only when asked, the reader has its own time) */
    int dir;
    const int entry = colo_fst_find(ARCHIVE, &file_off, &file_n);
    if (entry < 0) return;
    colo_pokemon_packs_open(entry);   /* (as DVDFastOpen: the packs' entries added) */
    colo_hd_models_open(entry);
    if (!colo_fst_entry(entry, &file_off, &file_n, &dir) || dir || file_n < 0x60) return;
    if (!(file = malloc(file_n))) return;
    state = 0; stop = 0;
    if (pthread_create(&reader, NULL, read_main, NULL)) { free(file); file = NULL; return; }
    started = 1;
}

void colo_box_pictures_end(void)
{
    if (!started) return;
    __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
    pthread_join(reader, NULL);
    free(file); file = NULL;
    started = 0;
}

s32 colo_box_picture_size(u32 id)
{
    if (!started) return 0;
    const int s = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
    if (s != 1) return s ? 0 : -1;
    const u8* p; u32 stored;
    return (s32)bp_find(file, file_n, id, &p, &stored);
}

s32 colo_box_picture_read(u32 id, gptr dst)
{
    const u8* p; u32 stored;
    if (colo_box_picture_size(id) <= 0) return 0;
    const u32 size = bp_find(file, file_n, id, &p, &stored);
    if (!bp_unpack(p, stored, G(dst), size)) return 0;
    colo_gx_invalidate(dst, size);
    return 1;
}
