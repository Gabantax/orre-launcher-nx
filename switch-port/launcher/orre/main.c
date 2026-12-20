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

static FILE* logf;
void colo_log(const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    if (logf) { vfprintf(logf, fmt, a); fflush(logf); }
    va_end(a);
}
int colo_horizon_docked(void) { return colo_output_1080(); }   /* (docked, or Switch Frame Tap running) */

int colo_switch_launcher(void);

int main(int argc, char** argv)
{
    (void)argc; (void)argv;
    mkdir(ORRE_DIR, 0755);
    mkdir(ORRE_DIR "/logs", 0755);
    logf = fopen(ORRE_DIR "/logs/orre-launcher.log", "w");
    colo_log("Orre Launcher (%s)\n", ORRE_DIR);
    const int play = colo_switch_launcher();
    colo_log("exit: %s\n", play ? "the game next" : "back to the Homebrew Menu");
    if (logf) fclose(logf);
    return 0;
}
