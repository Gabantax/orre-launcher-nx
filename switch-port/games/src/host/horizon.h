/* Nintendo Switch (Horizon, libnx homebrew) host pieces (horizon.c). */
#ifndef COLO_HORIZON_H
#define COLO_HORIZON_H
#ifdef __SWITCH__
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* where everything of the port lives on the SD card: the Orre Launcher's folder (its NRO, the one entry in the Homebrew
 * Menu, which shows a folder's own NRO and nothing deeper), and in it each game's folder with its NRO and all its files */
#define ORRE_DIR "sdmc:/switch/orre-launcher"
#if COLO_XD
#define COLO_SWITCH_DIR ORRE_DIR "/pokemon-xd"
#else
#define COLO_SWITCH_DIR ORRE_DIR "/colosseum"
#endif

/* Picks the game's 4 GiB window (colo_base), maps MEM1 and its views and mirrors into it, then the
 * game image (the ELF tools/link_switch.py builds into the NRO): before anything touches game memory. */
void colo_horizon_init(void);
extern uint64_t colo_game_lo, colo_game_hi;   /* the image's range at run time (crash reports) */

/* map size bytes of fresh read/write memory at addr, which must be free and inside the window */
int colo_horizon_map_rw(void* addr, size_t size);

/* run fn(arg) on another stack (in the window, from colo_low_alloc) and return its result */
void* colo_run_on_stack(uint32_t stack, uint32_t size, void* (*fn)(void*), void* arg);
/* leave the stack of colo_run_on_stack's (instead of pthread_exit) */
void colo_thread_exit(void) __attribute__((noreturn));

/* a coroutine context: its saved stack pointer */
typedef struct { void* sp; } ColoCtx;
void colo_ctx_make(ColoCtx* c, uint32_t stack, uint32_t size, void (*fn)(void*), void* arg);
void colo_ctx_swap(ColoCtx* from, ColoCtx* to);

struct timespec;
void colo_sleep_until(const struct timespec* t);   /* CLOCK_MONOTONIC */

/* the CPU core the calling thread runs on (0-2 are the application's): the game's threads, the
 * renderer's and the audio's each get their own */
void colo_horizon_set_core(int core);

/* disc and file reads: the CPU runs at its boost clock while they come in (applications only) */
void colo_horizon_io_begin(void);
void colo_horizon_io_end(void);

/* the console's state, polled by the game's retrace: docked or handheld, focus, exit request */
int colo_horizon_docked(void);
int colo_horizon_tap_on(void);   /* Switch Frame Tap is on (frametap.h), a viewer there or not */
int colo_horizon_poll(void);   /* 0: the system asks the game to close */
/* the log file (written by a thread of its own, not by whoever logs) and the playing clock's keeper; main, first */
void colo_horizon_background(int log_to_sd);
/* waits for the display's next field and a little more; 0 where there is none to wait for (the retrace thread) */
int colo_horizon_vsync_tick(void);
int colo_horizon_field_wait(void);   /* the display's next field (+COLO_BOOST_TICK_MS): 1, or 0 without one */

/* the launcher (launcher.c): its pages before the game; 1 Play, 0 back to the Homebrew Menu */
int colo_switch_launcher(void);
extern int colo_switch_session;               /* this start came from the Orre Launcher's Play (it left launcher.go) */
int colo_switch_session_key(const char* line);   /* a launcher.env line for one start only: a room, a co-op, a replay */
void colo_horizon_release(void);   /* the game's memory back, before an exit from the launcher */

#ifdef __cplusplus
}
#endif
#endif
#endif
