/* A language pack downloaded and installed as the PC launcher does it (src/language-packs.js): HTTPS only, the catalog's
 * size and SHA-256 checked before the zip is opened, unpacked into <languages>/.<code>-new and renamed into place only
 * when complete, with the .release marker the PC writes. Portable (libcurl, zlib): test/langpack-test.sh runs it on a PC. */
#pragma once
#include <stddef.h>

typedef struct { const char *code, *name, *version, *url, *sha256; size_t size; } LangPack;

typedef struct {
    volatile int cancel;       /* set by the caller: the download or install stops */
    volatile size_t have;      /* bytes downloaded */
    volatile int installing;   /* the download is complete and checked: files being written */
    char error[200];
} LangJob;

/* 1: <languages>/<code> can be played: the marker names the catalog's download, or it is a pack put there by hand (no
 * marker, pack.json or text.txt: left alone). 0: missing, or an older download. */
int lp_ready(const char* languages, const LangPack* p);
/* Downloads and installs. 1 done; 0: job->error says why (cancelled: job->cancel), an earlier copy left as it was.
 * cafile (PC): the PEM roots to trust (NULL: the system's). The Switch ignores it and adds langpack_ca.h's roots to
 * the console's store. curl_global_init is the caller's. */
int lp_install(const char* languages, const LangPack* p, const char* cafile, LangJob* job);
/* the next certificate of a PEM bundle from *at (moved past it): 1, or 0 at the end */
int lp_pem_next(const char** at, const char** block, size_t* n);
/* (for the test) the zip's files into <languages>/<code> */
int lp_unpack(const char* languages, const LangPack* p, const unsigned char* zip, size_t n, LangJob* job);
