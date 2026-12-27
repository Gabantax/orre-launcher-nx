#include <curl/curl.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#include "langpack.h"
#ifdef __SWITCH__
#include <switch.h>
#include "langpack_ca.h"
static void sha256(const void* p, size_t n, unsigned char h[32]) { sha256CalculateHash(h, p, n); }
#else
#include <openssl/sha.h>
static void sha256(const void* p, size_t n, unsigned char h[32]) { SHA256(p, n, h); }
#endif

/* (the real packs: under 4 MB zipped, 64 files, 20 MB unpacked) */
#define MAX_ZIP (16u << 20)
#define MAX_UNPACKED (64u << 20)
#define MAX_ENTRY (8u << 20)
#define MAX_ENTRIES 512
#define MAX_NAME 200

static int fail(LangJob* j, const char* why)
{
    if (!j->error[0]) snprintf(j->error, sizeof j->error, "%s", j->cancel ? "cancelled" : why);
    return 0;
}

static void remove_tree(const char* path)
{
    DIR* d = opendir(path);
    if (!d) { unlink(path); return; }
    for (struct dirent* e; (e = readdir(d));) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1024];
        if (snprintf(p, sizeof p, "%s/%s", path, e->d_name) < (int)sizeof p) remove_tree(p);
    }
    closedir(d);
    rmdir(path);
}

static int exists(const char* path) { struct stat st; return stat(path, &st) == 0; }

/* The pack's folders: the one played, the one being made, the earlier one stepped aside. */
typedef struct { char target[600], staging[600], old[600]; } Dirs;
static Dirs dirs(const char* languages, const LangPack* p)
{
    Dirs d;
    snprintf(d.target, sizeof d.target, "%s/%s", languages, p->code);
    snprintf(d.staging, sizeof d.staging, "%s/.%s-new", languages, p->code);
    snprintf(d.old, sizeof d.old, "%s/.%s-old", languages, p->code);
    return d;
}

int lp_ready(const char* languages, const LangPack* p)
{
    const Dirs d = dirs(languages, p);
    if (!exists(d.target) && exists(d.old)) rename(d.old, d.target);   /* (stopped between the two renames) */
    char path[700], mark[256] = "";
    snprintf(path, sizeof path, "%s/.release", d.target);
    FILE* f = fopen(path, "rb");
    if (f) {
        mark[fread(mark, 1, sizeof mark - 1, f)] = 0;
        fclose(f);
        return strstr(mark, p->sha256) != NULL;
    }
    snprintf(path, sizeof path, "%s/pack.json", d.target);
    if (exists(path)) return 1;
    snprintf(path, sizeof path, "%s/text.txt", d.target);
    return exists(path);
}

/* ---- download */
typedef struct { unsigned char* p; size_t n, max; LangJob* job; } Sink;

static size_t take(char* data, size_t size, size_t count, void* user)
{
    Sink* s = user;
    const size_t n = size * count;
    if (s->job->cancel || n > s->max - s->n) return 0;   /* (more than the catalog says: stopped) */
    memcpy(s->p + s->n, data, n);
    s->n += n;
    s->job->have = s->n;
    return n;
}

static int cancelled(void* user, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d)
{
    (void)a; (void)b; (void)c; (void)d;
    return ((LangJob*)user)->cancel;
}

int lp_pem_next(const char** at, const char** block, size_t* n)
{
    const char* a = strstr(*at, "-----BEGIN CERTIFICATE-----");
    const char* b = a ? strstr(a, "-----END CERTIFICATE-----") : NULL;
    if (!b) return 0;
    b += strlen("-----END CERTIFICATE-----");
    if (*b == '\n') b++;
    *block = a; *n = (size_t)(b - a); *at = b;
    return 1;
}

#ifdef __SWITCH__
/* The console's curl reads CURLOPT_CAINFO with one import of the whole file: here each shipped root goes in by itself,
 * beside the console's own store. Verification stays on: a root it won't take only isn't added. */
static CURLcode add_roots(CURL* c, void* context, void* user)
{
    (void)c; (void)user;
    const char *at = LANG_CA_PEM, *block;
    size_t n;
    while (lp_pem_next(&at, &block, &n)) sslContextImportServerPki(context, block, (u32)n, SslCertificateFormat_Pem, NULL);
    return CURLE_OK;
}
#endif

/* the whole body of an HTTPS address, exactly p->size bytes, into s */
static int fetch(const LangPack* p, const char* cafile, Sink* s)
{
    LangJob* j = s->job;
    CURL* c = curl_easy_init();
    if (!c) return fail(j, "no memory");
    char why[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(c, CURLOPT_URL, p->url);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS);         /* (the Switch's curl is 7.69: no _STR options) */
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
#ifdef __SWITCH__
    (void)cafile;
    curl_easy_setopt(c, CURLOPT_SSL_CTX_FUNCTION, add_roots);
#else
    if (cafile) curl_easy_setopt(c, CURLOPT_CAINFO, cafile);
#endif
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);                       /* (GitHub sends releases to its file host) */
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "colosseum-launcher");          /* (the PC launcher's; nothing about the player) */
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 100L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, take);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, s);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, cancelled);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, j);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, why);
    const CURLcode rc = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (rc != CURLE_OK) return fail(j, why[0] ? why : curl_easy_strerror(rc));
    if (s->n != p->size) return fail(j, "the download is incomplete");
    return 1;
}

/* ---- zip (stored or deflated entries, as make_language_packs.py writes) */
static unsigned le16(const unsigned char* p) { return p[0] | p[1] << 8; }
static unsigned le32(const unsigned char* p) { return le16(p) | (unsigned)le16(p + 2) << 16; }

/* <code>/a/b: no empty, "." or ".." part, no \ or :, nothing outside the code's folder (language-packs.js packFiles) */
static int safe_name(const char* name, const char* code)
{
    const size_t k = strlen(code);
    if (strncmp(name, code, k) || name[k] != '/') return 0;
    for (const char* part = name + k + 1;; ) {
        const char* end = strchr(part, '/');
        const size_t n = end ? (size_t)(end - part) : strlen(part);
        if (!n || (n <= 2 && !strncmp(part, "..", n))) return 0;
        for (size_t i = 0; i < n; i++)
            if ((unsigned char)part[i] < 32 || part[i] == '\\' || part[i] == ':') return 0;
        if (!end) return 1;
        part = end + 1;
    }
}

static int write_file(const char* path, const void* data, size_t n)
{
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    const int ok = fwrite(data, 1, n, f) == n;
    return !fclose(f) && ok;
}

/* `rel` under `root`, its folders made */
static int write_in(const char* root, const char* rel, const void* data, size_t n)
{
    char path[1024];
    if (snprintf(path, sizeof path, "%s/%s", root, rel) >= (int)sizeof path) return 0;
    for (char* s = path + strlen(root) + 1; (s = strchr(s, '/')); s++) {
        *s = 0;
        mkdir(path, 0755);
        *s = '/';
    }
    return write_file(path, data, n);
}

static int inflate_raw(const unsigned char* in, size_t n, unsigned char* out, size_t size)
{
    z_stream z = {0};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return 0;
    z.next_in = (Bytef*)in; z.avail_in = (uInt)n;
    z.next_out = out; z.avail_out = (uInt)size;
    const int rc = inflate(&z, Z_FINISH);
    const int ok = rc == Z_STREAM_END && z.total_out == size;
    inflateEnd(&z);
    return ok;
}

static int entries(const char* staging, const LangPack* p, const unsigned char* zip, size_t n, LangJob* j)
{
    const char* damaged = "the zip file is damaged";
    size_t e = n < 22 ? 0 : n - 22;
    while (e && le32(zip + e) != 0x06054b50 && n - e < 22 + 0xffff) e--;
    if (n < 22 || le32(zip + e) != 0x06054b50) return fail(j, damaged);
    const unsigned count = le16(zip + e + 10);
    if (count > MAX_ENTRIES) return fail(j, "the zip has too many files");
    size_t at = le32(zip + e + 16), total = 0;
    int text = 0;
    for (unsigned k = 0; k < count; k++) {
        if (j->cancel) return fail(j, "cancelled");
        if (at > n || n - at < 46 || le32(zip + at) != 0x02014b50) return fail(j, damaged);
        const unsigned method = le16(zip + at + 10), crc = le32(zip + at + 16), packed = le32(zip + at + 20), size = le32(zip + at + 24);
        const unsigned len = le16(zip + at + 28), extra = le16(zip + at + 30), comment = le16(zip + at + 32);
        const size_t local = le32(zip + at + 42);
        if (n - at - 46 < len || len > MAX_NAME) return fail(j, damaged);
        char name[MAX_NAME + 1];
        memcpy(name, zip + at + 46, len); name[len] = 0;
        at += 46 + (size_t)len + extra + comment;
        if (strlen(name) != len) return fail(j, damaged);
        const int folder = len && name[len - 1] == '/';
        if (folder) name[len - 1] = 0;
        char top[40];
        snprintf(top, sizeof top, "%s", p->code);
        if (!(folder && !strcmp(name, top)) && !safe_name(name, p->code)) return fail(j, "the zip has a file outside its folder");
        if (folder) continue;
        if (size > MAX_ENTRY || (total += size) > MAX_UNPACKED) return fail(j, "the zip unpacks too large");
        if (local > n || n - local < 30 || le32(zip + local) != 0x04034b50) return fail(j, damaged);
        const size_t start = local + 30 + le16(zip + local + 26) + le16(zip + local + 28);
        if (start > n || packed > n - start) return fail(j, damaged);
        unsigned char* data = malloc(size ? size : 1);
        if (!data) return fail(j, "no memory");
        const int got = method == 0 && packed == size ? (memcpy(data, zip + start, size), 1)
                      : method == 8 && inflate_raw(zip + start, packed, data, size);
        const char* rel = name + strlen(p->code) + 1;
        const int ok = got && crc32(0, data, size) == crc;
        const int wrote = ok && write_in(staging, rel, data, size);
        free(data);
        if (!ok) return fail(j, damaged);
        if (!wrote) return fail(j, "the SD card can't be written (full?)");
        text |= !strcmp(rel, "text.txt");
    }
    return text ? 1 : fail(j, "the pack has no text");
}

int lp_unpack(const char* languages, const LangPack* p, const unsigned char* zip, size_t n, LangJob* j)
{
    const Dirs d = dirs(languages, p);
    mkdir(languages, 0755);
    remove_tree(d.staging);
    remove_tree(d.old);
    if (mkdir(d.staging, 0755)) return fail(j, "the SD card can't be written");
    char mark[256];
    const int len = snprintf(mark, sizeof mark, "{\"version\":\"%s\",\"sha256\":\"%s\"}\n", p->version, p->sha256);
    int ok = entries(d.staging, p, zip, n, j) && (write_in(d.staging, ".release", mark, (size_t)len) || fail(j, "the SD card can't be written"));
    if (ok && j->cancel) ok = fail(j, "cancelled");
    if (ok) {   /* (Horizon's rename() doesn't replace: the earlier copy steps aside, and back if the new one can't move in) */
        const int had = exists(d.target);
        if (had && rename(d.target, d.old)) ok = fail(j, "the earlier pack can't be moved");
        else if (rename(d.staging, d.target)) {
            if (had) rename(d.old, d.target);
            ok = fail(j, "the pack can't be moved into place");
        } else remove_tree(d.old);
    }
    if (!ok) remove_tree(d.staging);
    return ok;
}

int lp_install(const char* languages, const LangPack* p, const char* cafile, LangJob* j)
{
    j->error[0] = 0; j->have = 0; j->installing = 0;
    if (!p->size || p->size > MAX_ZIP) return fail(j, "the pack is too large");
    Sink s = { malloc(p->size), 0, p->size, j };
    if (!s.p) return fail(j, "no memory");
    int ok = fetch(p, cafile, &s);
    if (ok) {
        unsigned char h[32];
        char hex[65];
        sha256(s.p, s.n, h);
        for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
        if (strcmp(hex, p->sha256)) ok = fail(j, "the download's checksum is wrong");
    }
    if (ok) {
        j->installing = 1;
        ok = lp_unpack(languages, p, s.p, s.n, j);
    }
    free(s.p);
    return ok;
}
