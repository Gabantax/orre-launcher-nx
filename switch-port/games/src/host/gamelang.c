/* gamelang.c (Switch, the games only): the language the games' own screens are in. The port's in-game texts (Custom Start's
 * starter picker, the hero picker, Remember Moves, the pause menu's Settings and Quit, the Orre panel, co-op and online notes:
 * everything through i18n.c, trtext.h's TR) follow the game's language, not the launcher's menu language (COLO_UI_LANGUAGE):
 * the launcher in German with the game in English showed those screens in German among English dialogue (user, 2026-12-22).
 * The game's language is its language pack's (COLO_LANGUAGE: a code or a pack's folder, its last part the code, as
 * host/language.c reads it); none, "en" or "0" is the disc's English. Its texts are the menu language file of that code,
 * ORRE_DIR/lang/<code>.txt (de.txt for a German pack); without such a file, English. Read here from the setting itself, not
 * through language.c, so the first text drawn (the pause menu, before any message is opened) loads nothing of the pack.
 * i18n.c asks for it the first time a text is looked up (a weak function: the launcher and the host tests don't have it). */
#ifndef ORRE_DIR   /* (a host test gives its own) */
#include "horizon.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char* colo_game_language_file(void)
{
    static char path[600];
    const char* e = getenv("COLO_LANGUAGE");
    if (!e || !*e || !strcmp(e, "en") || !strcmp(e, "0")) return NULL;
    const char* code = strrchr(e, '/');
    code = code ? code + 1 : e;
    if (!*code || strlen(code) > 32) return NULL;
    snprintf(path, sizeof path, "%s/lang/%s.txt", ORRE_DIR, code);
    fprintf(stderr, "i18n: the games' own screens in the game's language: %s\n", path);
    return path;
}
