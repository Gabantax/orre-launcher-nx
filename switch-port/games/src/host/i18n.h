/* The menu language: a text file the player puts on the SD card (ORRE_DIR/lang/de.txt) translates the Orre Launcher and the
 * in-game Settings and Quit screens. The English text is the key, so a text with no line (or no file) shows in English.
 * Nothing to do with the dialogue language packs (COLO_LANGUAGE).
 *
 * File format, UTF-8, one entry a line:    English => Translation
 * A line starting with # is a comment; an empty translation is "not translated". Escapes: \n newline, \s space (at an
 * end, where spaces are trimmed), \\ backslash, \# a leading #, \> in "=\>" for a => inside a text.
 * The file is untrusted: a translation is used as a printf format only when its % conversions are the English ones
 * (same count, order and types; a %s may be written %.0s to leave that word out). */
#ifndef COLO_I18N_H
#define COLO_I18N_H
#ifdef __cplusplus
extern "C" {
#endif

enum { I18N_MAX_FILE = 256 * 1024, I18N_MAX_LINE = 8192, I18N_MAX_ENTRIES = 4000 };

typedef struct { int entries, bad_lines, rejected; } I18nStats;   /* rejected: % conversions that differ */

/* The translation of a text to show, or the text itself. Never use the result as a printf format. */
const char* i18n_tr(const char* text);
/* The translation of a printf format when its conversions match, else the format itself. */
const char* i18n_trf(const char* format)
#if defined(__GNUC__)
    __attribute__((format_arg(1)))
#endif
    ;
/* Loads a file; NULL, "" or a file that can't be read: English. Without a call, the first lookup loads the file
 * COLO_UI_LANGUAGE names. Strings returned before stay valid. */
I18nStats i18n_load(const char* path);
/* The code points past Latin-1 (>= 256) the translations use, sorted: for a font atlas. Returns how many (<= max). */
int i18n_codepoints(int* out, int max);

#ifdef __cplusplus
}
#endif
#endif
