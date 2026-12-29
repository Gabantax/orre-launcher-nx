/* Put before every source of the PC program: what Windows and the Mac call otherwise */
#pragma once
#include <stdlib.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <malloc.h>
#include <stdio.h>
#define flockfile _lock_file
#define funlockfile _unlock_file
#define mkdir(path, mode) _mkdir(path)
static inline void* memalign(size_t to, size_t n) { (void)to; return malloc(n); }   /* (whole pages are the console's need) */
#elif defined(__APPLE__)
static inline void* memalign(size_t to, size_t n) { (void)to; return malloc(n); }
#endif
