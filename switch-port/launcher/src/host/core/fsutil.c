/* File helpers shared by the save, party and trade code (fsutil.h). */
#include "fsutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

char* fs_read_all(const char* path, size_t* n)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* b = len >= 0 ? malloc((size_t)len + 1) : NULL;
    if (b && fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[len] = 0; if (n) *n = (size_t)len; }
    return b;
}

int fs_replace(const char* tmp, const char* path)
{
    char old[1100];
    snprintf(old, sizeof old, "%s.old", path);
    fs_recover(path);   /* (a replace cut short before: .old is the only copy, not a leftover) */
    remove(old);
    const int had = access(path, F_OK) == 0;
    if (had && rename(path, old) != 0) { remove(tmp); return 0; }
    if (rename(tmp, path) != 0) { if (had) rename(old, path); remove(tmp); return 0; }
    if (had) remove(old);
    return 1;
}

int fs_write_atomic(const char* path, const void* data, size_t n)
{
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) return 0;
    const int ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) || !ok) { remove(tmp); return 0; }
    return fs_replace(tmp, path);
}

void fs_recover(const char* path)
{
    char old[1100];
    snprintf(old, sizeof old, "%s.old", path);
    if (access(path, F_OK) != 0 && access(old, F_OK) == 0) rename(old, path);
}
