/* The Orre Launcher on the Switch: one entry in the Homebrew Menu for both games. It is the launcher the games' NROs
 * have built in (launcher/src/host/launcher.c, ORRE_LAUNCHER), with both games' settings, saves and discs (each game's
 * launcher_data.c, by launcher/gen.js), the game picker switching between them in place. Play writes the chosen game's
 * launcher.env, leaves launcher.go beside it and has the Homebrew loader start the game's NRO (in its folder, which the
 * Homebrew Menu doesn't list), which then opens without a launcher of its own. Built by launcher/orre/build.sh (setup.sh orre). */
#include <switch.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include "horizon.h"
#include "frametap.h"

/* the launcher's typeface, as hdfont.c has it in the games */
__asm__(".section .rodata\n.balign 16\n.globl colo_inter_ttf\ncolo_inter_ttf:\n.incbin \"" INTER_TTF "\"\n"
        ".globl colo_inter_ttf_end\ncolo_inter_ttf_end:\n.text\n");

/* why: each line was written and flushed to the SD by the caller, and an SD flush takes 2-15 ms, at times 400 ms (2026-12-22
 * HW log: "focus 413" on the frame after a logged slow frame, every "focus" over 4 ms followed a logged line). Now the
 * caller copies the line into a ring and a thread of its own writes and flushes it: nobody waits on the SD. A full ring
 * drops lines (counted, told at the next write) rather than wait. log_end writes what is left before the file closes. */
static FILE* logf;
static char lg_ring[1 << 16];
static size_t lg_head, lg_tail;   /* (written up to head, the thread has written up to tail; both grow, index & mask) */
static unsigned lg_dropped;
static int lg_quit, lg_on;
static Mutex lg_mu;
static CondVar lg_cv;
static Thread lg_th;
static void lg_write(void* arg)
{
    (void)arg;
    static char out[4096];
    mutexLock(&lg_mu);
    for (;;) {
        while (lg_head == lg_tail && !lg_quit) condvarWait(&lg_cv, &lg_mu);
        if (lg_head == lg_tail && lg_quit) break;
        size_t n = 0;
        while (lg_tail != lg_head && n < sizeof out) out[n++] = lg_ring[lg_tail++ & (sizeof lg_ring - 1)];
        const unsigned dropped = lg_dropped; lg_dropped = 0;
        mutexUnlock(&lg_mu);
        if (dropped) fprintf(logf, "(log: %u lines dropped, the SD was slow)\n", dropped);
        fwrite(out, 1, n, logf);
        fflush(logf);
        mutexLock(&lg_mu);
    }
    mutexUnlock(&lg_mu);
}
void colo_log(const char* fmt, ...)
{
    if (!logf) return;
    char l[1024];
    va_list a;
    va_start(a, fmt);
    int n = vsnprintf(l, sizeof l, fmt, a);
    va_end(a);
    if (n < 0) return;
    if (n >= (int)sizeof l) n = sizeof l - 1;
    if (!lg_on) { fwrite(l, 1, (size_t)n, logf); fflush(logf); return; }   /* (no thread: as before) */
    mutexLock(&lg_mu);
    if (sizeof lg_ring - (lg_head - lg_tail) < (size_t)n) lg_dropped++;
    else { for (int i = 0; i < n; i++) lg_ring[lg_head++ & (sizeof lg_ring - 1)] = l[i]; condvarWakeOne(&lg_cv); }
    mutexUnlock(&lg_mu);
}
static void log_start(void)
{
    mutexInit(&lg_mu); condvarInit(&lg_cv);
    /* (below the UI's priority 0x2C: it writes when the UI thread waits) */
    if (logf && R_SUCCEEDED(threadCreate(&lg_th, lg_write, NULL, NULL, 0x4000, 0x30, -2))) {
        if (R_SUCCEEDED(threadStart(&lg_th))) lg_on = 1; else threadClose(&lg_th);
    }
}
static void log_end(void)
{
    if (!lg_on) return;
    mutexLock(&lg_mu); lg_quit = 1; condvarWakeOne(&lg_cv); mutexUnlock(&lg_mu);
    threadWaitForExit(&lg_th); threadClose(&lg_th);
    lg_on = 0;
}
int colo_horizon_tap_on(void) { return colo_frame_tap_on(); }
int colo_horizon_docked(void) { return colo_output_1080(); }   /* (docked, or Switch Frame Tap running) */

int colo_switch_launcher(void);

int main(int argc, char** argv)
{
    (void)argc; (void)argv;
    mkdir(ORRE_DIR, 0755);
    mkdir(ORRE_DIR "/logs", 0755);
    /* why: each start wrote over the log, so a run's log was gone once the player came back from the game into the
     * launcher (2026-12-22, a 25 s test run lost). The one before is kept as orre-launcher.prev.log (one copy only).
     * Horizon's rename doesn't replace a file (patch 86), so the old copy goes first. */
    remove(ORRE_DIR "/logs/orre-launcher.prev.log");
    rename(ORRE_DIR "/logs/orre-launcher.log", ORRE_DIR "/logs/orre-launcher.prev.log");
    logf = fopen(ORRE_DIR "/logs/orre-launcher.log", "w");
    log_start();
    colo_log("Orre Launcher (%s)\n", ORRE_DIR);
    const int play = colo_switch_launcher();
    /* why: the end of the launcher's process in the start's timeline (ms since the console's start, as the game's "start:" line) */
    colo_log("exit: %s (boot+%llu ms)\n", play ? "the game next" : "back to the Homebrew Menu", (unsigned long long)(armTicksToNs(armGetSystemTick()) / 1000000));
    log_end();
    if (logf) fclose(logf);
    return 0;
}
