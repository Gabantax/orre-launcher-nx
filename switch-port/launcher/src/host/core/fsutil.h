/* File helpers the launcher's save, party and trade code share. Horizon's rename() does not replace a file (port patch 86),
 * so every write that must survive a crash goes through fs_replace: the old file steps aside as <file>.old and comes
 * back if the new one can't be moved in. */
#pragma once
#include <stddef.h>

/* the whole file, NUL-terminated and malloc'd (text and bytes alike); NULL if it can't be read. *n (may be NULL): its size */
char* fs_read_all(const char* path, size_t* n);
/* replaces `path` by the finished file `tmp`; 1 done, 0 failed (tmp is removed, the old file kept) */
int fs_replace(const char* tmp, const char* path);
/* writes the bytes to <path>.tmp and fs_replace's them over `path`; 1 done */
int fs_write_atomic(const char* path, const void* data, size_t n);
/* a replace that stopped between its two renames left only <path>.old: take it back (call before reading `path`) */
void fs_recover(const char* path);
