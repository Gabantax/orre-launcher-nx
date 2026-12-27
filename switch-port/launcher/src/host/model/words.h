/* The messages the model code makes itself (dexdisc.c, glbimport.c) in the menu language: launcher.c sets colo_words to
 * i18n_trf (a printf format is translated only when its % conversions match); NULL, as in the tests: English. */
#ifndef COLO_WORDS_H
#define COLO_WORDS_H
__attribute__((weak)) const char* (*colo_words)(const char*);
static inline __attribute__((format_arg(1))) const char* words(const char* format) { return colo_words ? colo_words(format) : format; }
/* A game's name (a Pokémon, an item, a place, a person) put into such a message: launcher.c sets colo_names to the menu
 * language's from the player's language pack (ui/dexlang.h), never from a menu language file; NULL: English.
 * PKNAME marks a name literal so launcher/i18n-template.js doesn't list it for the translators (it is the pack's). */
__attribute__((weak)) const char* (*colo_names)(const char*);
static inline const char* game_name(const char* english) { return colo_names ? colo_names(english) : english; }
#define PKNAME(s) (s)
#endif
