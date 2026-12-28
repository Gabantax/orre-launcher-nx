/* Custom soundtrack: the player's files moved between the library and a game's folder (soundtrack.h). */
#include "soundtrack.h"
#include "../core/fsutil.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static const char* extension(const char* name)   /* ".ogg" and so on, as the name has it; NULL: not one the game reads */
{
    static const char* const READ[] = {".ogg", ".mp3", ".flac", ".wav"};
    const char* dot = strrchr(name, '.');
    for (int i = 0; dot && dot != name && i < 4; i++) if (!strcasecmp(dot, READ[i])) return dot;
    return NULL;
}

int st_stem(const char* name, char* out, size_t size)
{
    const char* dot = name[0] == '.' ? NULL : extension(name);
    if (!dot || (size_t)(dot - name) >= size) return 0;
    size_t n = 0;
    for (; name + n < dot; n++) out[n] = (char)tolower((unsigned char)name[n]);
    out[n] = 0;
    return 1;
}

static int by_name(const void* a, const void* b) { return strcmp(((const StFile*)a)->file, ((const StFile*)b)->file); }
static int by_name_nocase(const void* a, const void* b)
{
    const int d = strcasecmp(((const StFile*)a)->file, ((const StFile*)b)->file);
    return d ? d : by_name(a, b);
}

/* the folder's files the game reads; stems: only those named for a song, with it */
static int files_of(const char* folder, int stems, StFile** out)
{
    *out = NULL;
    DIR* d = opendir(folder);
    if (!d) return 0;
    int n = 0, cap = 0;
    for (struct dirent* e; (e = readdir(d));) {
        StFile f = {0};
        if (e->d_name[0] == '.' || !extension(e->d_name) || strlen(e->d_name) >= sizeof f.file) continue;
        if (stems && !st_stem(e->d_name, f.song, sizeof f.song)) continue;
        strcpy(f.file, e->d_name);
        char path[1100];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", folder, f.file);
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (n == cap) {
            StFile* more = realloc(*out, sizeof *more * (size_t)(cap = cap ? cap * 2 : 32));
            if (!more) break;
            *out = more;
        }
        (*out)[n++] = f;
    }
    closedir(d);
    return n;
}

int st_list(const char* folder, StFile** out)
{
    const int all = files_of(folder, 1, out);
    if (all > 1) qsort(*out, (size_t)all, sizeof **out, by_name);
    int n = 0;
    for (int i = 0; i < all; i++) {   /* (two files for one song: the game takes the first by name) */
        int seen = 0;
        for (int k = 0; k < n && !seen; k++) seen = !strcmp((*out)[k].song, (*out)[i].song);
        if (!seen) (*out)[n++] = (*out)[i];
    }
    return n;
}

int st_library(const char* library, StFile** out)
{
    const int n = files_of(library, 0, out);
    if (n > 1) qsort(*out, (size_t)n, sizeof **out, by_name_nocase);
    return n;
}

/* ---- names.txt in the game's folder: "<song>\t<the file's own name>" a line */

static int name_line(const char** at, char* song, size_t ss, char* name, size_t ns)
{
    while (**at) {
        const char* line = *at;
        const size_t len = strcspn(line, "\r\n");
        *at += len + strspn(line + len, "\r\n");
        const char* tab = memchr(line, '\t', len);
        if (!tab || (size_t)(tab - line) >= ss || len - (size_t)(tab + 1 - line) >= ns) continue;
        snprintf(song, ss, "%.*s", (int)(tab - line), line);
        snprintf(name, ns, "%.*s", (int)(len - (size_t)(tab + 1 - line)), tab + 1);
        return 1;
    }
    return 0;
}
/* a song's file's own name, its name in the folder when the list hasn't it */
static void own_name(const char* names, const char* song, const char* file, char* out, size_t size)
{
    char s[64], n[256];
    snprintf(out, size, "%s", file);
    while (names && name_line(&names, s, sizeof s, n, sizeof n))
        if (!strcmp(s, song) && extension(n) && !strchr(n, '/') && !strcasecmp(extension(n), extension(file))) snprintf(out, size, "%s", n);   /* (another kind of file: put there by hand since) */
}
/* the list with the song's line changed (name NULL: taken out) */
static int names_put(const char* folder, const char* names, const char* song, const char* name)
{
    char path[1100], s[64], n[256];
    snprintf(path, sizeof path, "%s/names.txt", folder);
    char* t = malloc((names ? strlen(names) : 0) + 340);
    if (!t) return 0;
    size_t l = 0;
    while (names && name_line(&names, s, sizeof s, n, sizeof n)) if (strcmp(s, song)) l += (size_t)sprintf(t + l, "%s\t%s\n", s, n);
    if (name) l += (size_t)sprintf(t + l, "%s\t%s\n", song, name);
    const int ok = fs_write_atomic(path, t, l);
    free(t);
    return ok;
}

/* ---- the moves */

/* a free name in the library: "song.ogg", else "song (2).ogg" */
static int free_name(const char* library, const char* name, char* path, size_t size)
{
    const int stem = (int)(extension(name) - name);
    snprintf(path, size, "%s/%s", library, name);
    for (int i = 2; i < 1000 && access(path, F_OK) == 0; i++) snprintf(path, size, "%s/%.*s (%d)%s", library, stem, name, i, name + stem);
    return access(path, F_OK) != 0;
}

/* The song's files (any spelling and extension) to the library. All of them or, failing one, none. */
static int files_back(const char* folder, const char* library, const char* names, const char* song, char* why, size_t size)
{
    StFile* f;
    const int n = files_of(folder, 1, &f);
    int ok = 1;
    char (*to)[1100] = calloc((size_t)(n ? n : 1), sizeof *to);
    if (!to) { free(f); snprintf(why, size, "out of memory"); return 0; }
    for (int i = 0; i < n && ok; i++) {
        char from[1100], own[256];
        if (strcmp(f[i].song, song)) continue;
        snprintf(from, sizeof from, "%s/%s", folder, f[i].file);
        own_name(names, song, f[i].file, own, sizeof own);
        if (!free_name(library, own, to[i], sizeof *to) || rename(from, to[i]) != 0) {
            snprintf(why, size, "%s", strerror(errno));
            to[i][0] = 0; ok = 0;
        }
    }
    for (int i = 0; i < n && !ok; i++) {
        char from[1100];
        if (!to[i][0]) continue;
        snprintf(from, sizeof from, "%s/%s", folder, f[i].file);
        rename(to[i], from);
    }
    free(to); free(f);
    return ok;
}

static int song_ok(const char* song, char* why, size_t size)   /* soundtrack.js checkStem */
{
    if (song[0] && !song[strspn(song, "abcdefghijklmnopqrstuvwxyz0123456789_")]) return 1;
    snprintf(why, size, "that song cannot be replaced");
    return 0;
}

static char* names_read(const char* folder)
{
    char path[1100];
    snprintf(path, sizeof path, "%s/names.txt", folder);
    fs_recover(path);
    return fs_read_all(path, NULL);
}

int st_restore(const char* folder, const char* library, const char* song, char* why, size_t size)
{
    if (!song_ok(song, why, size)) return 0;
    mkdir(library, 0755);
    char* names = names_read(folder);
    const int ok = files_back(folder, library, names, song, why, size);
    if (ok) names_put(folder, names, song, NULL);
    free(names);
    return ok;
}

int st_assign(const char* folder, const char* library, const char* song, const char* file, char* why, size_t size)
{
    if (!song_ok(song, why, size)) return 0;
    const char* ext = extension(file);
    if (!ext || strchr(file, '/')) { snprintf(why, size, "that is not a music file"); return 0; }
    char from[1100], to[1100];
    snprintf(from, sizeof from, "%s/%s", library, file);
    snprintf(to, sizeof to, "%s/%s", folder, song);
    for (size_t l = strlen(to); *ext; ext++) { to[l++] = (char)tolower((unsigned char)*ext); to[l] = 0; }
    if (access(from, F_OK) != 0) { snprintf(why, size, "%s", strerror(errno)); return 0; }
    mkdir(folder, 0755);
    char* names = names_read(folder);
    int ok = files_back(folder, library, names, song, why, size);
    if (ok) {
        /* (first: a stop between the two leaves a line nobody reads; without it the file would lose its name) */
        if (!names_put(folder, names, song, file)) { snprintf(why, size, "%s", strerror(errno)); ok = 0; }
        else if (rename(from, to) != 0) {   /* (both files are in the library then, the song is the game's own) */
            snprintf(why, size, "%s", strerror(errno));
            names_put(folder, names, song, NULL);
            ok = 0;
        }
    }
    free(names);
    return ok;
}
