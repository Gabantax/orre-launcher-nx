/* Online battles on the Switch, as a player who joins a room, or hosts one (COLO_ONLINE_HOST, below).
 *
 * On a PC the launcher stands between the game and the room server (the launcher's src/online.js): it joins the room
 * over a WebSocket, starts the game with COLO_ONLINE=<port>, and passes lines between the game (host/online.c,
 * host/xd/online.c) and the room. The Switch has no such launcher beside its game, so this does the launcher's part
 * in the game's own process: COLO_ONLINE_JOIN=<room code> (settings.txt or the launcher's launcher.env) joins that
 * room before the game boots, then a thread of its own is the local port the game's online code connects to, and
 * relays the lines both ways, as src/online.js's Session does for a joiner:
 *
 *   room -> here   start (the battle's seed, both players, the rules) / game (the other player's line, numbered) /
 *                  peer-lost / peer-back / resumed / left / refused
 *   here -> room   hello (name, build, version, launcher, protocol, party) / game (this game's lines, numbered) /
 *                  result (the winner) / ping
 *   here -> game   rules ... / config SIDE LEVEL SIZE STAGE / member ... / start SEED NAME0 NAME1 12xSPECIES /
 *                  the other game's lines / lost / back / left
 *   game -> here   hello / act / irekae / pick / end / desync / stalled / timeup / restart
 *
 * The room lets in only the room's very build: the game's battle version (host/battleversion.h), "xd-battle-N" or
 * "colosseum-battle-N" ("cross-battle-N" for a room both games join), and the launcher's protocol (src/online.js
 * PROTOCOL). Every format, team preview (picked on the game's screen), best-of sets (the game starts again for each
 * battle, as on a PC) and the later battle rules (the room's file of sd-extras.js's, COLO_ONLINE_PACKS) play; a room
 * with its mechanics changed from them plays too (the file's features come from the room's, COLO_MECHANICS_FEATURES). COLO_ONLINE_WATCH=<code> watches a room's battle instead.
 *
 * The party is COLO_ONLINE_PARTY (species, comma separated) and COLO_ONLINE_MEMBERS (each Pokemon whole, as the room
 * passes it: the launcher's team builder, teambuild.c tb_wire), the name COLO_ONLINE_NAME. COLO_TELEMETRY_URL moves the room server, as on a
 * PC. Switch only. */
#ifdef __SWITCH__
#include <switch.h>
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>   /* (its error codes only: the sockets are libnx's) */
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include "bytes.h"
#include "fsutil.h"
#include "colo.h"
#include "battleversion.h"
#include "launcher.h"
#include "swonline.h"
#include "ca_roots.h"   /* (the room server's trust anchors) */
#include "horizon.h"   /* (COLO_SWITCH_DIR) */
#include "teambuild.h"   /* (the rooms' rules: formats.js in C) */

#ifdef ORRE_LAUNCHER   /* (the Orre Launcher: the Online page's part only, without the game) */
#pragma GCC diagnostic ignored "-Wunused-function"
#endif

#include "netparse.h"   /* (the JSON reader, the HTTP head and the WebSocket framing: tested on a PC) */
#include "launcher_text.h"
#if LNC_GAME_PICKTIME   /* (the hello says it only when the game has a time to choose, as src/online.js) */
#define PICK_TIMER "\"pickTimer\":true,"
#else
#define PICK_TIMER ""
#endif
#define PROTOCOL LNC_ONLINE_PROTOCOL   /* src/online.js PROTOCOL of the launcher the port is pinned with (gen.js) */
#define DEFAULT_SERVER "https://colosseum-launcher-telemetry.chasemdev.workers.dev"
#define REPLY_WAIT_MS 8000       /* src/online.js REPLY_WAIT */
#define PING_EVERY_MS 30000      /* PING_EVERY */
#define RECONNECT_FOR_MS 40000   /* RECONNECT_FOR: the room waits 45 s */
#define RECONNECT_EVERY_MS 2000
#define GAME_PORT 28774          /* the local port the game connects to (COLO_ONLINE) */
#define MAX_LINES 4096
#define ONLINE_LINE 1024

static u64 now_ms(void) { return armTicksToNs(armGetSystemTick()) / 1000000ull; }

/* ------------------------------------------------------------------ TLS and the WebSocket */

typedef struct {
    int fd;
    int tls_ready;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_entropy_context entropy;
    mbedtls_x509_crt ca;   /* CA_ROOTS_PEM */
    WsMsg in;            /* the message being read; in.op / in.len: the last one's kind (1 text, 2 binary: co-op's packets) and length */
} Ws;

static int entropy_source(void* data, unsigned char* out, size_t len, size_t* olen)
{
    (void)data;
    randomGet(out, len);   /* the kernel's random numbers */
    *olen = len;
    return 0;
}

static int bio_send(void* ctx, const unsigned char* buf, size_t len)
{
    const int n = (int)send(*(int*)ctx, buf, len, 0);
    if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
    return n;
}

static int bio_recv(void* ctx, unsigned char* buf, size_t len)
{
    const int n = (int)recv(*(int*)ctx, buf, len, 0);
    if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
    return n;
}

static void ws_close(Ws* w)
{
    if (w->tls_ready) {
        mbedtls_ssl_close_notify(&w->ssl);
        mbedtls_ssl_free(&w->ssl);
        mbedtls_ssl_config_free(&w->conf);
        mbedtls_ctr_drbg_free(&w->drbg);
        mbedtls_entropy_free(&w->entropy);
        mbedtls_x509_crt_free(&w->ca);
        w->tls_ready = 0;
    }
    if (w->fd >= 0) close(w->fd);
    w->fd = -1;
    w->in.frame_len = 0; w->in.open = 0;
}

static int tls_write_all(Ws* w, const void* data, size_t len)
{
    const unsigned char* p = data;
    while (len) {
        const int n = mbedtls_ssl_write(&w->ssl, p, len);
        if (n == MBEDTLS_ERR_SSL_WANT_WRITE || n == MBEDTLS_ERR_SSL_WANT_READ) continue;
        if (n <= 0) return 0;
        p += n; len -= (size_t)n;
    }
    return 1;
}

static int tls_read_all(Ws* w, void* data, size_t len)
{
    unsigned char* p = data;
    while (len) {
        const int n = mbedtls_ssl_read(&w->ssl, p, len);
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (n <= 0) return 0;
        p += n; len -= (size_t)n;
    }
    return 1;
}

/* the room server's host and whether it is https, from COLO_TELEMETRY_URL or the default */
static void server_host(char* host, size_t size, int* tls, int* port)
{
    const char* url = getenv("COLO_TELEMETRY_URL");
    if (!url || !*url) url = DEFAULT_SERVER;
    *tls = strncmp(url, "http://", 7) != 0;
    const char* h = strstr(url, "://");
    h = h ? h + 3 : url;
    size_t n = strcspn(h, "/:");
    if (n >= size) n = size - 1;
    memcpy(host, h, n);
    host[n] = 0;
    *port = h[n] == ':' ? atoi(h + n + 1) : (*tls ? 443 : 80);
}

/* A TLS connection to the room server (its host in host). 0 and a reason in why on failure. */
static int tls_open_to(Ws* w, const char* host, int port, int verify, char* why, size_t why_size);

static int tls_open(Ws* w, char* host, size_t host_size, char* why, size_t why_size)
{
    int tls, port;
    server_host(host, host_size, &tls, &port);
    if (!tls) { snprintf(why, why_size, "the room server has to be https"); return 0; }
    return tls_open_to(w, host, port, 1, why, why_size);
}

/* CA_ROOTS_PEM parsed once for the whole run (every request used to parse its 5 certificates again); NULL if it fails */
static mbedtls_x509_crt* ca_roots(void)
{
    static mbedtls_x509_crt crt;
    static int state;   /* 0 not tried, 1 ok, -1 failed */
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&lock);
    if (!state) {
        mbedtls_x509_crt_init(&crt);
        state = mbedtls_x509_crt_parse(&crt, (const unsigned char*)CA_ROOTS_PEM, sizeof CA_ROOTS_PEM) < 0 ? -1 : 1;
    }
    pthread_mutex_unlock(&lock);
    return state > 0 ? &crt : NULL;
}

/* verify 0: the server's certificate is not checked (a download whose content the caller checks by its hash) */
static int tls_open_to(Ws* w, const char* host, int port, int verify, char* why, size_t why_size)
{
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char port_text[8]; snprintf(port_text, sizeof port_text, "%d", port);
    if (getaddrinfo(host, port_text, &hints, &res) || !res) { snprintf(why, why_size, "no internet (%s not found)", host); return 0; }
    w->fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    /* why: an offline console must not hold the UI thread for the OS's connect timeout (minutes): non blocking connect,
     * 4 s; the handshake gets receive/send timeouts and a deadline (a WANT_READ after the timeout ends it), then blocking
     * again as the callers expect. shortcut: getaddrinfo itself has no timeout (offline it fails at once in practice) */
    int connected = 0;
    if (w->fd >= 0) {
        const int fl = fcntl(w->fd, F_GETFL, 0);
        fcntl(w->fd, F_SETFL, fl | O_NONBLOCK);
        connected = !connect(w->fd, res->ai_addr, res->ai_addrlen);
        if (!connected && errno == EINPROGRESS) {
            struct pollfd cp = { w->fd, POLLOUT, 0 };
            int err = 0; socklen_t el = sizeof err;
            connected = poll(&cp, 1, 4000) > 0 && !getsockopt(w->fd, SOL_SOCKET, SO_ERROR, &err, &el) && !err;
        }
        fcntl(w->fd, F_SETFL, fl);
    }
    struct timeval tmo = { 5, 0 };
    if (connected) { setsockopt(w->fd, SOL_SOCKET, SO_RCVTIMEO, &tmo, sizeof tmo); setsockopt(w->fd, SOL_SOCKET, SO_SNDTIMEO, &tmo, sizeof tmo); }
    if (!connected) {
        freeaddrinfo(res);
        snprintf(why, why_size, "couldn't reach the room server");
        ws_close(w);
        return 0;
    }
    freeaddrinfo(res);
    int on = 1;
    setsockopt(w->fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);

    mbedtls_ssl_init(&w->ssl);
    mbedtls_ssl_config_init(&w->conf);
    mbedtls_ctr_drbg_init(&w->drbg);
    mbedtls_entropy_init(&w->entropy);
    mbedtls_x509_crt_init(&w->ca);
    w->tls_ready = 1;
    mbedtls_entropy_add_source(&w->entropy, entropy_source, NULL, 32, MBEDTLS_ENTROPY_SOURCE_STRONG);
    if (mbedtls_ctr_drbg_seed(&w->drbg, mbedtls_entropy_func, &w->entropy, (const unsigned char*)"colo-online", 11)
        || mbedtls_ssl_config_defaults(&w->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) {
        snprintf(why, why_size, "TLS couldn't start");
        ws_close(w);
        return 0;
    }
    /* The server's certificate chain is checked against CA_ROOTS_PEM, the host name and the dates. A console whose clock is far
     * off is shut out too: it can't tell a valid certificate from an expired one, and its message says to set the clock. */
    if (verify && !ca_roots()) {
        snprintf(why, why_size, "TLS couldn't start (the trusted certificates)");
        ws_close(w);
        return 0;
    }
    if (verify) mbedtls_ssl_conf_ca_chain(&w->conf, ca_roots(), NULL);
    mbedtls_ssl_conf_authmode(&w->conf, verify ? MBEDTLS_SSL_VERIFY_OPTIONAL : MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&w->conf, mbedtls_ctr_drbg_random, &w->drbg);
    if (mbedtls_ssl_setup(&w->ssl, &w->conf) || mbedtls_ssl_set_hostname(&w->ssl, host)) {
        snprintf(why, why_size, "TLS couldn't start");
        ws_close(w);
        return 0;
    }
    mbedtls_ssl_set_bio(&w->ssl, &w->fd, bio_send, bio_recv, NULL);
    const u64 hs_until = now_ms() + 10000;
    for (int r; (r = mbedtls_ssl_handshake(&w->ssl)) != 0;)
        if ((r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) || now_ms() > hs_until) {
            snprintf(why, why_size, "TLS handshake with the room server failed (-0x%04x)", (unsigned)-r);
            ws_close(w);
            return 0;
        }
    tmo.tv_sec = 0;   /* blocking again: tls_read_all/write_all would spin on a timeout's WANT_READ */
    setsockopt(w->fd, SOL_SOCKET, SO_RCVTIMEO, &tmo, sizeof tmo);
    setsockopt(w->fd, SOL_SOCKET, SO_SNDTIMEO, &tmo, sizeof tmo);
    const uint32_t bad = verify ? mbedtls_ssl_get_verify_result(&w->ssl) : 0;
    if (bad) {
        if (bad & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
            snprintf(why, why_size, "the room server's certificate isn't valid at this date (0x%x): set the console's date and time", (unsigned)bad);
        else
            snprintf(why, why_size, "the room server's certificate isn't trusted (0x%x): someone may be posing as it", (unsigned)bad);
        ws_close(w);
        return 0;
    }
    return 1;
}

/* Connects to path on the room server and upgrades to a WebSocket. 0 and a reason in why on failure. */
static int ws_open(Ws* w, const char* path, char* why, size_t why_size)
{
    char host[256];
    if (!tls_open(w, host, sizeof host, why, why_size)) return 0;
    unsigned char nonce[16]; unsigned char key[32]; size_t key_len = 0;
    randomGet(nonce, sizeof nonce);
    mbedtls_base64_encode(key, sizeof key, &key_len, nonce, sizeof nonce);
    key[key_len] = 0;
    char req[768];
    const int n = snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                           "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nUser-Agent: colosseum-switch\r\n\r\n",
                           path, host, (const char*)key);
    if (!tls_write_all(w, req, (size_t)n)) { snprintf(why, why_size, "the room server closed the connection"); ws_close(w); return 0; }
    /* the answer's head, byte by byte up to its blank line */
    char head[2048]; size_t h = 0;
    while (h < sizeof head - 1) {
        if (!tls_read_all(w, head + h, 1)) break;
        h++;
        if (h >= 4 && !memcmp(head + h - 4, "\r\n\r\n", 4)) break;
    }
    head[h] = 0;
    if (strncmp(head, "HTTP/1.1 101", 12)) {
        /* a room that's gone, or a refusal before the socket opens */
        const char* status = strchr(head, ' ');
        snprintf(why, why_size, "the room server answered %.40s", status ? status + 1 : "nothing");
        char* eol = strpbrk(why, "\r\n"); if (eol) *eol = 0;
        ws_close(w);
        return 0;
    }
    return 1;
}

static int ws_send_frame(Ws* w, int opcode, const void* data, size_t len)
{
    unsigned char hdr[14]; size_t h = 0;
    hdr[h++] = (unsigned char)(0x80 | opcode);
    if (len < 126) hdr[h++] = (unsigned char)(0x80 | len);
    else if (len < 65536) { hdr[h++] = 0x80 | 126; hdr[h++] = (unsigned char)(len >> 8); hdr[h++] = (unsigned char)len; }
    else { hdr[h++] = 0x80 | 127; for (int i = 7; i >= 0; i--) hdr[h++] = (unsigned char)((u64)len >> (8 * i)); }
    unsigned char mask[4];
    randomGet(mask, 4);
    memcpy(hdr + h, mask, 4); h += 4;
    unsigned char* body = malloc(len + 1);
    if (!body) return 0;
    for (size_t i = 0; i < len; i++) body[i] = ((const unsigned char*)data)[i] ^ mask[i & 3];
    const int ok = tls_write_all(w, hdr, h) && tls_write_all(w, body, len);
    free(body);
    return ok;
}

static int ws_send_text(Ws* w, const char* text) { return w->fd >= 0 && ws_send_frame(w, 1, text, strlen(text)); }

/* Is there something to read (TLS may hold a record already read)? */
static int ws_readable(Ws* w, int timeout_ms)
{
    if (w->fd < 0) return 0;
    if (mbedtls_ssl_get_bytes_avail(&w->ssl)) return 1;
    struct pollfd p = { w->fd, POLLIN, 0 };
    return poll(&p, 1, timeout_ms) > 0;
}

/* wsmsg_read's reader: the socket is blocking, so a frame whose length was announced but whose bytes never come
   would hang the thread. Each wait for more bytes is capped (a silent server = a closed connection). */
#define WS_STALL_MS 20000
static int ws_rd(void* wp, void* data, size_t len)
{
    Ws* w = wp;
    unsigned char* p = data;
    while (len) {
        if (!mbedtls_ssl_get_bytes_avail(&w->ssl)) {
            struct pollfd pf = { w->fd, POLLIN, 0 };
            if (poll(&pf, 1, WS_STALL_MS) <= 0) return 0;
        }
        const int n = mbedtls_ssl_read(&w->ssl, p, len);
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (n <= 0) return 0;
        p += n; len -= (size_t)n;
    }
    return 1;
}
static void ws_reply(void* w, int opcode, const void* data, size_t len) { ws_send_frame(w, opcode, data, len); }

/* One message's text (netparse.h wsmsg_read), valid until the next call: see there for what NULL means. */
static const char* ws_read(Ws* w, int* closed) { return wsmsg_read(&w->in, ws_rd, ws_reply, w, closed); }

/* ------------------------------------------------------------------ the launcher's Online page (swonline.h) */

/* The body of an https URL (malloc'd), at most max bytes, or NULL and why. Follows up to 4 redirects (GitHub's release files
 * come from another host). The certificate is not checked: the caller checks the file's hash (language packs). */
unsigned char* colo_https_get(const char* url, size_t max, size_t* out_len, char* why, size_t why_size)
{
    char cur[2048];
    snprintf(cur, sizeof cur, "%s", url);
    for (int hop = 0; hop < 5; hop++) {
        if (strncmp(cur, "https://", 8)) { snprintf(why, why_size, "the download isn't an https address"); return NULL; }
        char host[256];
        const char* path = strchr(cur + 8, '/');
        const size_t hl = path ? (size_t)(path - (cur + 8)) : strlen(cur + 8);
        if (!hl || hl >= sizeof host) { snprintf(why, why_size, "the download address is wrong"); return NULL; }
        memcpy(host, cur + 8, hl);
        host[hl] = 0;
        if (!path) path = "/";
        Ws w = { .fd = -1 };
        if (!tls_open_to(&w, host, 443, 0, why, why_size)) return NULL;
        char req[2600];
        const int n = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: colosseum-switch\r\nAccept: */*\r\n\r\n", path, host);
        if (n >= (int)sizeof req || !tls_write_all(&w, req, (size_t)n)) { snprintf(why, why_size, "the download address is too long or the connection closed"); ws_close(&w); return NULL; }
        const size_t cap = max + 16384;   /* the body and its headers */
        unsigned char* buf = malloc(cap + 1);
        size_t len = 0;
        if (!buf) { snprintf(why, why_size, "out of memory"); ws_close(&w); return NULL; }
        for (;;) {
            if (!mbedtls_ssl_get_bytes_avail(&w.ssl)) {   /* (a server that stops answering doesn't hold the launcher) */
                struct pollfd p = { w.fd, POLLIN, 0 };
                if (poll(&p, 1, 20000) <= 0) { snprintf(why, why_size, "the download stopped (no data for 20 s)"); free(buf); ws_close(&w); return NULL; }
            }
            if (len == cap) { snprintf(why, why_size, "the download is bigger than it should be"); free(buf); ws_close(&w); return NULL; }
            const int r = mbedtls_ssl_read(&w.ssl, buf + len, cap - len);
            if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
            if (r <= 0) break;   /* closed: HTTP/1.0 ends the body so */
            len += (size_t)r;
        }
        ws_close(&w);
        buf[len] = 0;
        int status = 0;
        char* body = http_split((char*)buf, len, &status);
        if (!body) { snprintf(why, why_size, "the server didn't answer"); free(buf); return NULL; }
        if (status >= 300 && status < 400) {
            char loc[2048];
            if (!http_location((char*)buf, body, loc, sizeof loc)) { snprintf(why, why_size, "the server moved the file without saying where"); free(buf); return NULL; }
            const char* at = loc;
            if (*at == '/') snprintf(cur, sizeof cur, "https://%s%s", host, at);
            else snprintf(cur, sizeof cur, "%s", at);
            free(buf);
            continue;
        }
        if (status != 200) { snprintf(why, why_size, "the server answered %d", status); free(buf); return NULL; }
        *out_len = len - (size_t)(body - (char*)buf);
        memmove(buf, body, *out_len);
        return buf;
    }
    snprintf(why, why_size, "too many redirects");
    return NULL;
}

/* One request to the room server (method GET or POST with a JSON body): the answer's body (malloc'd, NUL ended) and its
 * status, or NULL and why. HTTP/1.0: the answer comes whole, not in chunks, and ends as the server closes. */
static char* http_req(const char* method, const char* path, const char* json, int* status_out, char* why, size_t why_size)
{
    Ws w = { .fd = -1 };
    char host[256];
    if (!tls_open(&w, host, sizeof host, why, why_size)) return NULL;
    char req[1536];
    int n = snprintf(req, sizeof req, "%s %s HTTP/1.0\r\nHost: %s\r\nAccept: application/json\r\nUser-Agent: colosseum-switch\r\n", method, path, host);
    if (json) n += snprintf(req + n, sizeof req - (size_t)n, "Content-Type: application/json\r\nContent-Length: %zu\r\n", strlen(json));
    n += snprintf(req + n, sizeof req - (size_t)n, "\r\n");
    if (!tls_write_all(&w, req, (size_t)n) || (json && !tls_write_all(&w, json, strlen(json)))) { snprintf(why, why_size, "the room server closed the connection"); ws_close(&w); return NULL; }
    size_t cap = 32768, len = 0;
    char* buf = malloc(cap + 1);
    const u64 until = now_ms() + REPLY_WAIT_MS;
    while (buf) {
        if (len == cap) {
            if (cap >= (1u << 20)) break;
            char* more = realloc(buf, cap * 2 + 1);
            if (!more) break;
            buf = more; cap *= 2;
        }
        if (!mbedtls_ssl_get_bytes_avail(&w.ssl)) {   /* (a server that stops answering doesn't hold the launcher) */
            struct pollfd p = { w.fd, POLLIN, 0 };
            const s64 left = (s64)until - (s64)now_ms();
            if (left <= 0 || poll(&p, 1, (int)left) <= 0) break;
        }
        const int r = mbedtls_ssl_read(&w.ssl, (unsigned char*)buf + len, cap - len);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) break;
        len += (size_t)r;
    }
    ws_close(&w);
    if (!buf) { snprintf(why, why_size, "out of memory"); return NULL; }
    buf[len] = 0;
    char* body = http_split(buf, len, status_out);
    if (!body) { snprintf(why, why_size, "the room server didn't answer"); free(buf); return NULL; }
    memmove(buf, body, strlen(body) + 1);
    return buf;
}

/* [Shadowtrade] the room server's url (COLO_TELEMETRY_URL or the default), and one POST of a JSON body to it over the same
 * https connection the rooms use (tls_open: the certificate is checked against ca_roots.h and the host name; an http server is
 * refused): the answer's body (malloc'd) and status, or NULL and why. shadowtrade_client.c speaks to the server through these. */
void colo_online_server_url(char* out, size_t n)
{
    const char* url = getenv("COLO_TELEMETRY_URL");
    if (!url || !*url) url = DEFAULT_SERVER;
    size_t len = strlen(url);
    while (len && url[len - 1] == '/') len--;
    snprintf(out, n, "%.*s", (int)len, url);
}
char* colo_post_json(const char* path, const char* json, int* status, char* why, size_t why_size)
{
    return http_req("POST", path, json, status, why, why_size);
}

/* path on the room server, its body (malloc'd, NUL ended) or NULL and why */
static char* http_get(const char* path, char* why, size_t why_size)
{
    int status = 0;
    char* body = http_req("GET", path, NULL, &status, why, why_size);
    if (body && status != 200) {
        snprintf(why, why_size, status == 404 ? "there's no such room (a wrong code, or it has closed)" : "the room server answered %d", status);
        free(body);
        return NULL;
    }
    return body;
}

/* Best-of sets are experimental on the Switch: each game of a set ends the whole process (horizon.c userAppExit) and
 * the player starts the Homebrew menu again between games (launcher.go, RESUME_FILE; the room keeps a seat 45 s). Only
 * with the file battle/bestof-experimental.txt on the SD card; without it rooms with sets are refused as before. */
int colo_online_bestof_experimental(void)
{
    return access(ORRE_DIR "/battle/bestof-experimental.txt", F_OK) == 0;
}

static void room_from(const char* j, ColoRoom* r)
{
    memset(r, 0, sizeof *r);
    long long v;
    jstr(jfield(j, "code"), r->code, sizeof r->code);
    if (!jstr(jfield(j, "name"), r->name, sizeof r->name) || !r->name[0]) snprintf(r->name, sizeof r->name, "Trainer");
    jstr(jfield(j, "build"), r->build, sizeof r->build);
    jstr(jfield(j, "version"), r->version, sizeof r->version);
    jstr(jfield(j, "launcher"), r->launcher, sizeof r->launcher);
    jstr(jfield(j, "status"), r->status, sizeof r->status);
    if (jint(jfield(j, "protocol"), &v)) r->protocol = (int)v;
    r->best_of = jint(jfield(j, "bestOf"), &v) ? (int)v : 1;
    if (jint(jfield(j, "minutes"), &v)) r->minutes = (int)v;
    const char* rules = jfield(j, "rules");
    r->level = jint(jfield(rules, "level"), &v) ? (int)v : 50;
    r->size = jint(jfield(rules, "size"), &v) ? (int)v : 6;
    if (jint(jfield(rules, "turnTime"), &v)) r->turn_time = (int)v;
    if (jint(jfield(rules, "battleTime"), &v)) r->battle_time = (int)v;
    jstr(jfield(rules, "format"), r->format, sizeof r->format);
    jstr(jfield(rules, "battle"), r->battle, sizeof r->battle);
    r->cross = !strncmp(r->build, "cross-", 6);
    r->xd = !strncmp(r->version, "XD ", 3);
    object_text(rules, r->rules_json, sizeof r->rules_json);
    const char* p = NULL;
    /* shortcut: no sets unless battle/bestof-experimental.txt: each battle of one ends the game, which on the Switch
     * ends its process (horizon.c userAppExit) and the player starts the Homebrew menu again by hand */
    if (!p && r->best_of > 1 && !colo_online_bestof_experimental()) p = "best-of sets can't be played on the Switch yet, only single battles";
    snprintf(r->rules_problem, sizeof r->rules_problem, "%s", p ? p : "");
}

int colo_online_rooms(ColoRoom* out, int max, char* why, size_t why_size)
{
    char* body = http_get("/v1/rooms", why, why_size);
    if (!body) return -1;
    int n = 0;
    for (const char* it = jnext(jfield(body, "rooms"), NULL); it && n < max; it = jnext(jfield(body, "rooms"), it)) room_from(it, &out[n++]);
    free(body);
    return n;
}

int colo_online_room(const char* code, ColoRoom* out, char* why, size_t why_size)
{
    char c[8], path[64];
    if (!parse_code(code, c)) { snprintf(why, why_size, "that isn't a room code (one is six letters and digits, like KQ7-M2D)"); return 0; }
    snprintf(path, sizeof path, "/v1/rooms/%s", c);
    char* body = http_get(path, why, why_size);
    if (!body) return 0;
    room_from(body, out);
    if (!out->code[0]) snprintf(out->code, sizeof out->code, "%s", c);
    free(body);
    return 1;
}

int colo_online_code(const char* in, char out[8]) { return parse_code(in, out); }

/* Why this game can't join the room (as the room server and this file would turn it away), or NULL. */
const char* colo_online_fit(const ColoRoom* r, int xd, char* why, size_t why_size)
{
    char mine[40];
    const char* game = xd ? "xd" : "colosseum";
    if (strcmp(r->status, "waiting")) return snprintf(why, why_size, "Its battle has begun."), why;
    if (r->protocol != PROTOCOL)
        return snprintf(why, why_size, "The host's launcher (v%s) battles another way than this one (room protocol %d, this one's %d).", r->launcher[0] ? r->launcher : "?", r->protocol, PROTOCOL), why;
    snprintf(mine, sizeof mine, "%s-battle-%d", game, COLO_BATTLE_VERSION);
    char cross[40]; snprintf(cross, sizeof cross, "cross-battle-%d", COLO_BATTLE_VERSION);
    if (strcmp(r->build, mine) && strcmp(r->build, cross)) {
        const int other_game = !strncmp(r->build, xd ? "colosseum-" : "xd-", xd ? 10 : 3);
        if (other_game) return snprintf(why, why_size, "A room for %s only: switch the game with Y.", xd ? "Colosseum" : "Pokemon XD"), why;
        return snprintf(why, why_size, "The host has another version of the game (%s).", r->version[0] ? r->version : r->build), why;
    }
    if (r->rules_problem[0]) return snprintf(why, why_size, "%c%s.", r->rules_problem[0] - 32, r->rules_problem + 1), why;
    return NULL;
}

/* ---- online co-op, the story (the PC launcher's src/coop-relay.js and src/together.js) */

static void coop_room_from(const char* j, ColoCoopRoom* r)
{
    memset(r, 0, sizeof *r);
    jstr(jfield(j, "code"), r->code, sizeof r->code);
    if (!jstr(jfield(j, "host"), r->host, sizeof r->host) || !r->host[0]) snprintf(r->host, sizeof r->host, "Trainer");
    jstr(jfield(j, "game"), r->game, sizeof r->game);
    jstr(jfield(j, "build"), r->build, sizeof r->build);
    jstr(jfield(j, "version"), r->version, sizeof r->version);
    jstr(jfield(j, "status"), r->status, sizeof r->status);
    /* the host's Pokemon (src/together.js pokemonRules): only what switch-port/sd-extras.js makes files of, Generation 4's
     * battle rules and Pokemon with nothing changed from them, can be played here */
    const char* pk = jws(jfield(j, "pokemon"));
    if (!pk || *pk != '{') return;
    r->pokemon_known = 1;
    long long rules = 3, v;
    jint(jfield(pk, "battleRules"), &rules);
    r->battle_rules = (int)rules;
    int newest = 0;
    const char* gens = jfield(pk, "generationPokemon");
    for (const char* it = jnext(gens, NULL); it; it = jnext(gens, it))
        if (jint(it, &v)) {
            if (v == 4) r->pokemon4 = 1;
            else if (!r->unsupported[0]) snprintf(r->unsupported, sizeof r->unsupported, "Generation %lld Pokemon", v);
            if (v > newest) newest = (int)v;
        }
    if (rules != 3 && rules != 4) snprintf(r->unsupported, sizeof r->unsupported, "Generation %lld battle rules", rules);
    const char* changes = jws(jfield(pk, "mechanicChanges"));
    if (changes && *changes == '{' && *jws(changes + 1) != '}') snprintf(r->unsupported, sizeof r->unsupported, "mechanics changed from its battle rules");
    if (jbool(jfield(pk, "fairyType"))) snprintf(r->unsupported, sizeof r->unsupported, "the Fairy type");
    /* learnsets "auto" is src/generations.js learnsetGeneration's: the rules' from 6 on, else the newest Pokemon's */
    const long long learnsets_auto = rules >= 6 ? rules : newest ? newest : 3;
    if (jint(jfield(pk, "learnsets"), &v) && v != learnsets_auto) snprintf(r->unsupported, sizeof r->unsupported, "Generation %lld learnsets", v);
}

int colo_coop_rooms(ColoCoopRoom* out, int max, char* why, size_t why_size)
{
    char* body = http_get("/v1/coop", why, why_size);
    if (!body) return -1;
    int n = 0;
    for (const char* it = jnext(jfield(body, "rooms"), NULL); it && n < max; it = jnext(jfield(body, "rooms"), it)) coop_room_from(it, &out[n++]);
    free(body);
    return n;
}

int colo_coop_room(const char* code, ColoCoopRoom* out, char* why, size_t why_size)
{
    char c[8], path[64];
    if (!parse_code(code, c)) { snprintf(why, why_size, "that isn't a co-op code (one is six letters and digits, like KQ7-M2D)"); return 0; }
    snprintf(path, sizeof path, "/v1/coop/%s", c);
    char* body = http_get(path, why, why_size);
    if (!body) {
        if (strstr(why, "no such room")) snprintf(why, why_size, "there's no co-op game with that code: check it, or ask the host to host again");
        return 0;
    }
    coop_room_from(body, out);
    if (!out->code[0]) snprintf(out->code, sizeof out->code, "%s", c);
    free(body);
    return 1;
}

/* as src/together.js coopBuild: the game's id and the first 16 characters of its commit (pins.env, launcher/gen.js) */
#ifdef ORRE_LAUNCHER   /* (the Orre Launcher has both games' launcher data, its names prefixed: launcher/orre/build.sh) */
extern const LStrings colo_lnc_str, xd_lnc_str;
#define COOP_STRINGS(xd) ((xd) ? &xd_lnc_str : &colo_lnc_str)
#else
#define COOP_STRINGS(xd) (&lnc_str)
#endif
void colo_coop_build(int xd, char* out, size_t size)
{
    const LStrings* str = COOP_STRINGS(xd);
    snprintf(out, size, "%s-%s", xd ? "xd" : "colosseum", xd ? str->xd_commit : str->colosseum_commit);
}

/* as src/coop-relay.js join turns a room away, with its words */
const char* colo_coop_fit(const ColoCoopRoom* r, int xd, char* why, size_t why_size)
{
    char mine[72];
    colo_coop_build(xd, mine, sizeof mine);
    if (strcmp(r->game, xd ? "xd" : "colosseum"))
        return snprintf(why, why_size, "A %s story: switch the game with Y.", !strcmp(r->game, "xd") ? "Pokemon XD" : "Colosseum"), why;
    if (strcmp(r->build, mine))
        return snprintf(why, why_size, "The host has another build of the game (%s): both players need the very same one.", r->version[0] ? r->version : r->build), why;
    if (strcmp(r->status, "waiting")) return snprintf(why, why_size, "%s is playing with someone already.", r->host), why;
    return NULL;
}

/* ------------------------------------------------------------------ replays (src/replays.js): the shared part */
#define REPLAY_KEEP 50          /* KEEP: replays kept that the player hasn't chosen to keep */
#define REPLAY_MAX_BYTES (4 * 1024 * 1024)

static char* read_whole(const char* file, size_t most)
{
    FILE* f = fopen(file, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* text = n > 0 && (size_t)n <= most ? malloc((size_t)n + 1) : NULL;
    if (text && fread(text, 1, (size_t)n, f) != (size_t)n) { free(text); text = NULL; }
    fclose(f);
    if (text) text[n] = 0;
    return text;
}

/* a game's turns: the host's choices, one a turn (turnsOf) */
static int replay_turns(const char* lines)
{
    int turns = 0;
    for (const char* e = jnext(lines, NULL); e; e = jnext(lines, e)) {
        const char* side = jnext(e, NULL);
        long long sd = -1; char line[16] = "";
        const char* text = side ? jnext(e, side) : NULL;
        if (jint(side, &sd) && sd == 0 && text && *jws(text) == '"' && !strncmp(jws(text) + 1, "act ", 4)) turns++;
        (void)line;
    }
    return turns;
}

/* why this game can't play a replay's battle, or NULL (as joining a room: the Switch plays Casual battles on the
 * GameCube's rules) */
static const char* replay_unplayable(const char* replay, int xd)
{
    char game[16] = "";
    long long format = 0;
    jstr(jfield(replay, "game"), game, sizeof game);
    if (!jint(jfield(replay, "format"), &format) || format < 1) return "isn't a replay";
    if (format > 1) return "was saved by a newer launcher";
    if (!jbool(jfield(replay, "cross")) && strcmp(game, xd ? "xd" : "colosseum"))
        return xd ? "is of a battle in Pokémon Colosseum" : "is of a battle in Pokémon XD";
    const char* g = jnext(jfield(replay, "games"), NULL);
    const char* start = g ? jfield(g, "start") : NULL;
    if (!start || !jfield(start, "players")) return "is damaged";
    return NULL;
}

static int replay_cmp(const void* a, const void* b) { return strcmp(((const ColoReplay*)b)->when, ((const ColoReplay*)a)->when); }

int colo_replays_list(const char* folder, int xd, ColoReplay* out, int max)
{
    DIR* d = opendir(folder);
    if (!d) return 0;
    int n = 0, cap = 64;
    ColoReplay* all = malloc(sizeof *all * (size_t)cap);
    struct dirent* e;
    while (all && (e = readdir(d)) != NULL) {
        const size_t len = strlen(e->d_name);
        if (len < 8 || strcmp(e->d_name + len - 7, ".replay")) continue;
        if (n == cap) { ColoReplay* more = realloc(all, sizeof *all * (size_t)(cap *= 2)); if (!more) break; all = more; }
        ColoReplay* r = &all[n];
        memset(r, 0, sizeof *r);
        r->winner = -1;
        snprintf(r->file, sizeof r->file, "%s/%s", folder, e->d_name);
        char* text = read_whole(r->file, REPLAY_MAX_BYTES);
        if (!text) continue;
        char when[40] = "";
        jstr(jfield(text, "savedAt"), when, sizeof when);
        if (strlen(when) >= 16) snprintf(r->when, sizeof r->when, "%.10s %.5s", when, when + 11);
        r->kept = jbool(jfield(text, "kept"));
        r->cross = jbool(jfield(text, "cross"));
        char game[16] = ""; jstr(jfield(text, "game"), game, sizeof game);
        r->xd = !strcmp(game, "xd");
        const char* players = jfield(text, "players");
        const char* p0 = jnext(players, NULL), *p1 = p0 ? jnext(players, p0) : NULL;
        if (!jstr(p0, r->players[0], sizeof r->players[0])) snprintf(r->players[0], sizeof r->players[0], "Host");
        if (!jstr(p1, r->players[1], sizeof r->players[1])) snprintf(r->players[1], sizeof r->players[1], "Challenger");
        const char* games = jfield(text, "games"), *last = NULL;
        for (const char* g = jnext(games, NULL); g; g = jnext(games, g)) { r->games++; r->turns += replay_turns(jfield(g, "lines")); last = g; }
        const char* result = last ? jfield(last, "result") : NULL;
        char reason[16] = "";
        long long winner = -1;
        if (result && jstr(jfield(result, "reason"), reason, sizeof reason) && !strcmp(reason, "over")) {
            r->ended = 1;
            if (jint(jfield(result, "winner"), &winner) && (winner == 0 || winner == 1)) r->winner = (int)winner;
        }
        const char* no = replay_unplayable(text, xd);
        if (no) snprintf(r->why, sizeof r->why, "This replay %s.", no);
        free(text);
        n++;
    }
    closedir(d);
    if (!all) return 0;
    qsort(all, (size_t)n, sizeof *all, replay_cmp);
    /* the ones not kept, past the newest REPLAY_KEEP, go (src/replays.js prune) */
    int loose = 0, k = 0;
    for (int i = 0; i < n; i++) {
        if (!all[i].kept && ++loose > REPLAY_KEEP) { remove(all[i].file); continue; }
        if (k < max) out[k++] = all[i];
    }
    free(all);
    return k;
}

int colo_replay_set_kept(const char* file, int kept)
{
    char* text = read_whole(file, REPLAY_MAX_BYTES);
    if (!text) return 0;
    char* at = strstr(text, "\"kept\":");
    int ok = 0;
    if (at) {
        char* v = (char*)jws(at + 7);
        const size_t old = !strncmp(v, "true", 4) ? 4 : !strncmp(v, "false", 5) ? 5 : 0;
        if (old) {
            char tmp[400];
            snprintf(tmp, sizeof tmp, "%s.tmp", file);
            FILE* f = fopen(tmp, "wb");
            if (f) {
                ok = fwrite(text, 1, (size_t)(v - text), f) == (size_t)(v - text) && fputs(kept ? "true" : "false", f) >= 0
                     && fputs(v + old, f) >= 0;
                ok = fclose(f) == 0 && ok;
                if (ok) ok = fs_replace(tmp, file); else remove(tmp);
            }
        }
    }
    free(text);
    return ok;
}

/* The launcher's sockets: opened for the Online page, closed before the game starts (which opens its own). Sockets
 * already open (nxlink's, for the log) are left as they are. */
static int launcher_sockets;
void colo_online_net(int on)
{
    if (on && !launcher_sockets) launcher_sockets = R_SUCCEEDED(socketInitializeDefault()) ? 1 : 2;
    else if (!on && launcher_sockets) { if (launcher_sockets == 1) socketExit(); launcher_sockets = 0; }
}

/* ------------------------------------------------------------------ Online Trades (src/online-trades.js, trade-session.js) */

#define ROW_LEN(xd) ((xd) ? 0xc4 : 0x138)
#define TRADE_PROTOCOL 1
enum { J_TAKING, J_TAKEN, J_RECEIVED, J_GIVING, J_GIVEN };   /* a journal entry's stage */

typedef struct {
    char id[48], code[8], key[64], from[40], message[160];
    int host, xd, stage, recv_xd, returned, placed_area, placed_box, placed_slot, has_placed;
    uint8_t sent[0x138], recv[0x138], placed[0x138];
    int recv_len;
} TradeJournal;

static ColoTradeHooks TH;
static struct {
    int open, host, xd, retries;
    Ws ws;
    char code[8], key[64], name[40], last_done[48];
    u64 ping_at, retry_at;
    char* state;
    int mine, mine_len, mine_area, mine_box, mine_slot, mine_confirmed;
    uint8_t mine_row[0x138];
    char judged[80];
    ColoTrade view;
} T = { .ws = { .fd = -1 } };

static int b64_get(const char* v, uint8_t* out, int max)
{
    char text[700];
    if (!jstr(v, text, sizeof text)) return 0;
    size_t n = 0;
    if (mbedtls_base64_decode(out, (size_t)max, &n, (const unsigned char*)text, strlen(text))) return 0;
    return (int)n;
}
static void b64_put(char* out, size_t size, const uint8_t* b, int n) { size_t o = 0; mbedtls_base64_encode((unsigned char*)out, size - 1, &o, b, (size_t)n); out[o] = 0; }
static int id_ok(const char* id) { if (!*id) return 0; for (; *id; id++) if (!isalnum((unsigned char)*id) && *id != '-' && *id != '_') return 0; return 1; }

static void jr_path(const char* id, char* out, size_t n) { snprintf(out, n, ORRE_DIR "/trades/%s.txt", id); }
static void jr_save(const TradeJournal* j)
{
    mkdir(ORRE_DIR "/trades", 0755);
    char path[200], tmp[210];
    jr_path(j->id, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) return;
    char hex[0x138 * 2 + 1];
    fprintf(f, "id=%s\ncode=%s\nkey=%s\nhost=%d\nxd=%d\nstage=%d\nrecv_xd=%d\nreturned=%d\nfrom=%s\nmessage=%s\nplaced_at=%d,%d,%d,%d\n",
            j->id, j->code, j->key, j->host, j->xd, j->stage, j->recv_xd, j->returned, j->from, j->message, j->has_placed, j->placed_area, j->placed_box, j->placed_slot);
    hex_encode(hex, j->sent, ROW_LEN(j->xd)); fprintf(f, "sent=%s\n", hex);
    if (j->recv_len) { hex_encode(hex, j->recv, j->recv_len); fprintf(f, "recv=%s\n", hex); }
    if (j->has_placed) { hex_encode(hex, j->placed, ROW_LEN(j->xd)); fprintf(f, "placed=%s\n", hex); }
    fclose(f);
    fs_replace(tmp, path);
}
static void jr_remove(const TradeJournal* j) { char path[200]; jr_path(j->id, path, sizeof path); unlink(path); }
static int jr_load(const char* file, TradeJournal* j)
{
    fs_recover(file);   /* (a save cut between fs_replace's two renames left only <id>.txt.old) */
    FILE* f = fopen(file, "rb");
    if (!f) return 0;
    memset(j, 0, sizeof *j);
    char line[0x138 * 2 + 64];
    int sent = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char* v = strchr(line, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(line, "id")) snprintf(j->id, sizeof j->id, "%s", v);
        else if (!strcmp(line, "code")) snprintf(j->code, sizeof j->code, "%s", v);
        else if (!strcmp(line, "key")) snprintf(j->key, sizeof j->key, "%s", v);
        else if (!strcmp(line, "from")) snprintf(j->from, sizeof j->from, "%s", v);
        else if (!strcmp(line, "message")) snprintf(j->message, sizeof j->message, "%s", v);
        else if (!strcmp(line, "host")) j->host = atoi(v);
        else if (!strcmp(line, "xd")) j->xd = atoi(v);
        else if (!strcmp(line, "stage")) j->stage = atoi(v);
        else if (!strcmp(line, "recv_xd")) j->recv_xd = atoi(v);
        else if (!strcmp(line, "returned")) j->returned = atoi(v);
        else if (!strcmp(line, "placed_at")) sscanf(v, "%d,%d,%d,%d", &j->has_placed, &j->placed_area, &j->placed_box, &j->placed_slot);
        else if (!strcmp(line, "sent")) sent = hex_decode(v, j->sent, 0x138);
        else if (!strcmp(line, "recv")) j->recv_len = hex_decode(v, j->recv, 0x138);
        else if (!strcmp(line, "placed")) hex_decode(v, j->placed, 0x138);
    }
    fclose(f);
    return id_ok(j->id) && sent == ROW_LEN(j->xd) && j->key[0];
}

/* a POST to this trade's room (online-trades.js post): the answer's body or NULL; *status */
static char* trade_post(const char* code, const char* action, const char* json, int* status)
{
    char path[64], why[120];
    snprintf(path, sizeof path, "/v1/trades/%s/%s", code, action);
    *status = 0;
    return http_req("POST", path, json, status, why, sizeof why);
}

static void jr_body(char* out, size_t n, const TradeJournal* j, const char* extra)
{
    snprintf(out, n, "{\"key\":\"%s\",\"tradeId\":\"%s\"%s}", j->key, j->id, extra);
}

/* the Pokemon that came (or this side's own, called off) into the save, made this game's */
static void trade_give(TradeJournal* j)
{
    uint8_t made[0x138];
    char problem[160], err[160] = "";
    if (j->returned) memcpy(made, j->sent, ROW_LEN(j->xd));
    else if (TH.convert(j->xd, j->recv_xd, j->recv, made, problem, sizeof problem)) {
        snprintf(j->message, sizeof j->message, "Your game can't take it: %s", problem);
        jr_save(j);
        return;
    }
    j->stage = J_GIVING; jr_save(j);
    int a = 0, b = 0, s = 0;
    const int here = TH.has(j->xd, made);
    if (here < 0) { j->stage = J_RECEIVED; snprintf(j->message, sizeof j->message, "The save can't be read now."); jr_save(j); return; }
    const int given = here ? 2 : TH.give(j->xd, made, &a, &b, &s, err, sizeof err);
    if (!given) { j->stage = J_RECEIVED; snprintf(j->message, sizeof j->message, "%s", err); jr_save(j); return; }
    j->stage = J_GIVEN;
    memcpy(j->placed, made, ROW_LEN(j->xd));
    j->has_placed = given == 1; j->placed_area = a; j->placed_box = b; j->placed_slot = s;
    j->message[0] = 0;
    jr_save(j);
}

/* One trade's next steps from where its journal entry is, given the room's view of it (trade: its JSON, or NULL) */
static void trade_step(TradeJournal* j, const char* trade)
{
    char body[400];
    int status;
    if (j->stage == J_TAKING) {
        const int here = TH.has(j->xd, j->sent);
        if (here < 0) return;   /* (the save can't be read now: finished later) */
        if (here) {   /* the take never happened: the trade can't go on without it */
            jr_remove(j);
            jr_body(body, sizeof body, j, ",\"reason\":\"not taken\"");
            free(trade_post(j->code, "abort", body, &status));
            return;
        }
        j->stage = J_TAKEN; jr_save(j);
    }
    if (j->stage == J_TAKEN) {
        char* reply = NULL;
        const char* r = NULL;
        const int deposited = trade && jbool(jfield(jfield(trade, "deposited"), "you"));
        if (deposited) r = trade;
        else {
            static char big[1600];
            char data[700];
            b64_put(data, sizeof data, j->sent, ROW_LEN(j->xd));
            char extra[800];
            snprintf(extra, sizeof extra, ",\"pokemon\":{\"game\":\"%s\",\"data\":\"%s\"}", j->xd ? "xd" : "colosseum", data);
            jr_body(big, sizeof big, j, extra);
            reply = trade_post(j->code, "deposit", big, &status);
            if (reply && (status == 409 || status == 404)) { free(reply); jr_body(body, sizeof body, j, ""); reply = trade_post(j->code, "status", body, &status); }
            if (!reply || status != 200) {
                snprintf(j->message, sizeof j->message, "Not sent yet. It's kept safe and finished when the server can be reached.");
                jr_save(j); free(reply); return;
            }
            r = reply;
        }
        char stage[24] = "", tmp[100];
        jstr(jfield(r, "stage"), stage, sizeof stage);
        const char* pk = jfield(r, "pokemon");
        if (!strcmp(stage, "released") && pk && *jws(pk) == '{') {
            char game[16] = "";
            jstr(jfield(pk, "game"), game, sizeof game);
            j->recv_xd = !strcmp(game, "xd");
            j->recv_len = b64_get(jfield(pk, "data"), j->recv, 0x138);
            snprintf(j->from, sizeof j->from, "%s", T.view.peer_name[0] ? T.view.peer_name : "a trainer");
            if (jstr(jfield(r, "from"), tmp, sizeof tmp) && tmp[0]) snprintf(j->from, sizeof j->from, "%s", tmp);
            j->stage = J_RECEIVED;
        } else if (!strcmp(stage, "returned") || (!strcmp(stage, "aborted") && !deposited)) {
            j->returned = 1; j->recv_xd = j->xd; j->recv_len = ROW_LEN(j->xd); j->stage = J_RECEIVED;
        } else if (!strcmp(stage, "done")) j->stage = J_GIVEN;
        else { j->message[0] = 0; jr_save(j); free(reply); return; }   /* waiting for the other side's deposit */
        free(reply);
        j->message[0] = 0;
        jr_save(j);
    }
    if (j->stage == J_RECEIVED || j->stage == J_GIVING) trade_give(j);
    if (j->stage == J_GIVEN) {
        jr_body(body, sizeof body, j, "");
        char* r = trade_post(j->code, "ack", body, &status);
        if (!r || (status != 200 && status != 404)) { free(r); return; }
        free(r);
        if (j->has_placed && !j->returned && TH.arrive)   /* the game shows it (and does its trade evolution) when it starts */
            TH.arrive(j->xd, j->placed, j->placed_area, j->placed_box, j->placed_slot, j->from[0] ? j->from : "a trade", j->sent);
        snprintf(T.last_done, sizeof T.last_done, "%s", j->id);
        jr_remove(j);
    }
}

static void trade_view_text(const char* trade)
{
    ColoTrade* v = &T.view;
    char tmp[200];
    v->peer_present = v->peer_ready = v->peer_offer = v->you_ready = 0;
    v->accepted = -1; v->refused[0] = 0; v->can_ready = 0; v->stage[0] = 0;
    const char* you = jfield(T.state, "you"), *peer = jfield(T.state, "peer");
    v->you_ready = jbool(jfield(you, "ready"));
    const char* verdict = jfield(you, "verdict");
    if (verdict && *jws(verdict) == '{') {
        v->accepted = jbool(jfield(verdict, "ok"));
        if (!v->accepted) jstr(jfield(verdict, "reason"), v->refused, sizeof v->refused);
    }
    v->peer_present = jbool(jfield(peer, "present"));
    v->peer_ready = jbool(jfield(peer, "ready"));
    if (jstr(jfield(peer, "name"), tmp, sizeof tmp)) snprintf(v->peer_name, sizeof v->peer_name, "%s", tmp);
    if (jstr(jfield(peer, "game"), tmp, sizeof tmp)) v->peer_xd = !strcmp(tmp, "xd");
    const char* po = jfield(peer, "offer"), *yo = jfield(you, "offer");
    v->peer_offer = po && *jws(po) == '{';
    if (trade) jstr(jfield(trade, "stage"), v->stage, sizeof v->stage);
    v->can_ready = T.mine && yo && *jws(yo) == '{' && v->peer_offer && !v->peer_problem[0] && v->accepted == 1 && !trade;
}

/* what the room said: its state (the other's offer judged; a committed trade taken, deposited, given, acknowledged) */
static void trade_on_state(const char* msg)
{
    free(T.state);
    T.state = strdup(msg);
    if (!T.state) return;
    ColoTrade* v = &T.view;
    const char* you = jfield(T.state, "you"), *peer = jfield(T.state, "peer"), *trade = jfield(T.state, "trade");
    if (trade && *jws(trade) != '{') trade = NULL;
    char hash[80];
    const char* yo = jfield(you, "offer");
    if (yo && *jws(yo) == '{') { if (T.mine) T.mine_confirmed = 1; }
    else if (T.mine_confirmed) { T.mine = 0; T.mine_confirmed = 0; v->mine_offered = 0; }   /* the room forgot the offers: a trade finished */
    /* the other's offer: can this save take it? */
    const char* po = jfield(peer, "offer");
    if (po && *jws(po) == '{' && jstr(jfield(po, "hash"), hash, sizeof hash)) {
        if (strcmp(hash, T.judged)) {
            snprintf(T.judged, sizeof T.judged, "%s", hash);
            uint8_t row[0x138];
            char game[16] = "";
            jstr(jfield(po, "game"), game, sizeof game);
            const int from_xd = !strcmp(game, "xd"), len = b64_get(jfield(po, "data"), row, 0x138);
            v->peer_problem[0] = 0; v->peer_made_len = 0;
            if (len != ROW_LEN(from_xd)) snprintf(v->peer_problem, sizeof v->peer_problem, "That Pokemon's data is damaged.");
            else if (!TH.convert(T.xd, from_xd, row, v->peer_made, v->peer_problem, sizeof v->peer_problem)) v->peer_made_len = ROW_LEN(T.xd);
            char esc[400], hesc[170], text[700];
            jescape(esc, sizeof esc, v->peer_problem);
            jescape(hesc, sizeof hesc, hash);   /* (the room's own word, back to it: a quote in it would end the string) */
            snprintf(text, sizeof text, "{\"type\":\"verdict\",\"hash\":\"%s\",\"ok\":%s%s%s%s}", hesc, v->peer_problem[0] ? "false" : "true",
                     v->peer_problem[0] ? ",\"reason\":\"" : "", esc, v->peer_problem[0] ? "\"" : "");
            ws_send_text(&T.ws, text);
        }
    } else { T.judged[0] = 0; v->peer_made_len = 0; v->peer_problem[0] = 0; }
    trade_view_text(trade);
    if (!trade) return;
    char id[48] = "", stage[24] = "", path[200];
    jstr(jfield(trade, "tradeId"), id, sizeof id);
    jstr(jfield(trade, "stage"), stage, sizeof stage);
    if (!id_ok(id)) return;
    TradeJournal j;
    jr_path(id, path, sizeof path);
    int have = jr_load(path, &j);
    if (!have && !strcmp(stage, "committed") && !jbool(jfield(jfield(trade, "deposited"), "you")) && T.mine && strcmp(id, T.last_done)) {
        memset(&j, 0, sizeof j);
        snprintf(j.id, sizeof j.id, "%s", id); snprintf(j.code, sizeof j.code, "%s", T.code); snprintf(j.key, sizeof j.key, "%s", T.key);
        j.host = T.host; j.xd = T.xd; j.stage = J_TAKING;
        memcpy(j.sent, T.mine_row, (size_t)T.mine_len);
        jr_save(&j);   /* in the journal before the save changes */
        char err[160] = "";
        const int taken = TH.take(T.xd, T.mine_row, T.mine_area, T.mine_box, T.mine_slot, err, sizeof err);
        if (taken != 1) {
            jr_remove(&j);
            char body[400], extra[240], esc[200];
            jescape(esc, sizeof esc, taken < 0 ? "changed" : err);
            snprintf(extra, sizeof extra, ",\"reason\":\"%s\"", esc);
            jr_body(body, sizeof body, &j, extra);
            int st;
            free(trade_post(T.code, "abort", body, &st));
            snprintf(v->notice, sizeof v->notice, "%s", taken < 0 ? "Your Pokemon changed in the game since you offered it, so the trade was called off. Offer it again." : err);
            return;
        }
        j.stage = J_TAKEN; jr_save(&j);
        have = 1;
    }
    if (have) { trade_step(&j, trade); snprintf(v->message, sizeof v->message, "%s", j.message); }
}

static int trade_connect(const char* path, char* why, size_t why_size)
{
    ws_close(&T.ws);
    memset(&T.ws, 0, sizeof T.ws);
    T.ws.fd = -1;
    return ws_open(&T.ws, path, why, why_size);
}

static void trade_path(char* out, size_t n, int rejoin)
{
    if (T.host) snprintf(out, n, rejoin ? "/v1/trades/new?code=%s&key=%s" : "/v1/trades/new", T.code, T.key);
    else snprintf(out, n, rejoin ? "/v1/trades/%s/join?key=%s" : "/v1/trades/%s/join", T.code, T.key);
}

static void trade_hello(void)
{
    char esc[100], text[400];
    const char* launcher = COOP_STRINGS(T.xd)->launcher_version;
    if (launcher && *launcher == 'v') launcher++;
    jescape(esc, sizeof esc, T.name);
    snprintf(text, sizeof text, "{\"type\":\"hello\",\"name\":\"%s\",\"game\":\"%s\",\"launcher\":\"%s\",\"protocol\":%d}", esc, T.xd ? "xd" : "colosseum", launcher ? launcher : "", TRADE_PROTOCOL);
    ws_send_text(&T.ws, text);
}

/* one message from the room; 0 when the room is over */
static int trade_message(const char* msg)
{
    if (!strcmp(msg, "pong")) return 1;
    char type[24] = "", tmp[200];
    jstr(jfield(msg, "type"), type, sizeof type);
    if (!strcmp(type, "room")) {
        jstr(jfield(msg, "code"), T.code, sizeof T.code);
        jstr(jfield(msg, "key"), T.key, sizeof T.key);
        snprintf(T.view.code, sizeof T.view.code, "%s", T.code);
        trade_hello();
    } else if (!strcmp(type, "state")) trade_on_state(msg);
    else if (!strcmp(type, "refused")) {
        jstr(jfield(msg, "reason"), tmp, sizeof tmp);
        snprintf(T.view.notice, sizeof T.view.notice, "%s", !strcmp(tmp, "launcher") ? "That trade room's player has another version of the launcher. Both players need the newest one."
                 : !strcmp(tmp, "game") ? "That trade room can't take this game." : "The trade room turned you away.");
        return 0;
    } else if (!strcmp(type, "closed")) { snprintf(T.view.notice, sizeof T.view.notice, "The other player closed the trade room."); return 0; }
    return 1;
}

static void trade_close(void)
{
    ws_close(&T.ws);
    T.open = 0; T.view.open = 0; T.mine = 0; T.mine_confirmed = 0; T.judged[0] = 0;
    free(T.state); T.state = NULL;
}

int colo_trade_open(const ColoTradeHooks* hooks, int xd, const char* name, const char* code, char* why, size_t why_size)
{
    if (T.open) colo_trade_leave();
    colo_online_net(1);
    TH = *hooks;
    char c[8], path[96];
    if (code && !parse_code(code, c)) { snprintf(why, why_size, "That isn't a trade code: it has six letters and numbers."); return 0; }
    memset(&T.view, 0, sizeof T.view);
    T.view.accepted = -1;
    T.xd = xd; T.host = !code; T.mine = 0; T.mine_confirmed = 0; T.judged[0] = 0; T.code[0] = 0; T.key[0] = 0;
    snprintf(T.name, sizeof T.name, "%s", name && *name ? name : "Switch");
    if (code) snprintf(T.code, sizeof T.code, "%s", c);
    trade_path(path, sizeof path, 0);
    if (!trade_connect(path, why, why_size)) {
        if (code) snprintf(why, why_size, "No trade room has that code, or it's full. Check the code with the other player.");
        return 0;
    }
    T.open = 1; T.view.open = 1; T.view.host = T.host; T.retries = 0; T.ping_at = now_ms() + PING_EVERY_MS;
    /* the room's first word (its code) and its first state */
    const u64 until = now_ms() + REPLY_WAIT_MS;
    while (now_ms() < until && !T.state && T.open) {
        if (!ws_readable(&T.ws, 200)) continue;
        int closed;
        const char* m = ws_read(&T.ws, &closed);
        if (closed || (m && !trade_message(m))) { snprintf(why, why_size, "%s", T.view.notice[0] ? T.view.notice : "The trade room turned you away."); trade_close(); return 0; }
    }
    if (!T.state) { snprintf(why, why_size, "The trade server didn't answer."); trade_close(); return 0; }
    return 1;
}

void colo_trade_poll(void)
{
    if (!T.open) return;
    const u64 now = now_ms();
    if (T.ws.fd < 0) {   /* the connection dropped: back in with this player's key, for five minutes */
        if (now < T.retry_at) return;
        T.retry_at = now + 10000;   /* a failed try can cost seconds on the UI thread: not more often than every 10 s */
        char path[160], why[120];
        if (++T.retries > 30) { snprintf(T.view.notice, sizeof T.view.notice, "The connection to the trade room was lost."); trade_close(); return; }
        trade_path(path, sizeof path, 1);
        if (trade_connect(path, why, sizeof why)) { T.view.lost = 0; T.retries = 0; T.ping_at = now + PING_EVERY_MS; }
        return;
    }
    if (now >= T.ping_at) { ws_send_text(&T.ws, "ping"); T.ping_at = now + PING_EVERY_MS; }
    for (int i = 0; i < 8 && T.open && T.ws.fd >= 0 && ws_readable(&T.ws, 0); i++) {
        int closed;
        const char* m = ws_read(&T.ws, &closed);
        if (closed) { ws_close(&T.ws); T.view.lost = 1; T.retry_at = now; return; }
        if (m && !trade_message(m)) { trade_close(); return; }
    }
}

const ColoTrade* colo_trade_view(void) { return &T.view; }

int colo_trade_offer(const uint8_t* row, int len, int area, int box, int slot, char* why, size_t why_size)
{
    if (!T.open) { snprintf(why, why_size, "Make or join a trade room first."); return 0; }
    if (T.view.stage[0]) { snprintf(why, why_size, "A trade is under way."); return 0; }
    if (len != ROW_LEN(T.xd)) { snprintf(why, why_size, "That Pokemon can't be read."); return 0; }
    memcpy(T.mine_row, row, (size_t)len);
    T.mine_len = len; T.mine_area = area; T.mine_box = box; T.mine_slot = slot; T.mine = 1; T.mine_confirmed = 0; T.view.mine_offered = 1;
    char data[700], text[900];
    b64_put(data, sizeof data, row, len);
    snprintf(text, sizeof text, "{\"type\":\"offer\",\"pokemon\":{\"game\":\"%s\",\"data\":\"%s\"}}", T.xd ? "xd" : "colosseum", data);
    ws_send_text(&T.ws, text);
    return 1;
}

void colo_trade_unoffer(void)
{
    if (!T.open || T.view.stage[0]) return;
    T.mine = 0; T.view.mine_offered = 0;
    ws_send_text(&T.ws, "{\"type\":\"offer\",\"pokemon\":null}");
}

int colo_trade_ready(char* why, size_t why_size)
{
    char mine[80], theirs[80], text[300];
    const char* you = T.state ? jfield(T.state, "you") : NULL, *peer = T.state ? jfield(T.state, "peer") : NULL;
    if (!T.view.can_ready || !jstr(jfield(jfield(you, "offer"), "hash"), mine, sizeof mine) || !jstr(jfield(jfield(peer, "offer"), "hash"), theirs, sizeof theirs)) {
        snprintf(why, why_size, "Both of you need a Pokemon the other's game can take.");
        return 0;
    }
    snprintf(text, sizeof text, "{\"type\":\"ready\",\"mine\":\"%s\",\"theirs\":\"%s\"}", mine, theirs);
    ws_send_text(&T.ws, text);
    return 1;
}

void colo_trade_unready(void) { if (T.open) ws_send_text(&T.ws, "{\"type\":\"unready\"}"); }

void colo_trade_leave(void)
{
    if (T.open) ws_send_text(&T.ws, "{\"type\":\"leave\"}");
    trade_close();
}

/* the journal's trades, each as far as it goes now (a launcher closed in the middle, a save that was busy) */
int colo_trade_sync(const ColoTradeHooks* hooks)
{
    DIR* d = opendir(ORRE_DIR "/trades");
    if (!d) return 0;
    colo_online_net(1);
    TH = *hooks;
    int left = 0;
    struct dirent* e;
    while ((e = readdir(d))) {   /* first a journal that exists only as <id>.txt.old comes back (the listing below knows only .txt) */
        const size_t n = strlen(e->d_name);
        if (n < 9 || strcmp(e->d_name + n - 8, ".txt.old")) continue;
        char base[300];
        snprintf(base, sizeof base, ORRE_DIR "/trades/%.*s", (int)n - 4, e->d_name);
        fs_recover(base);
    }
    rewinddir(d);
    while ((e = readdir(d))) {
        const size_t n = strlen(e->d_name);
        if (n < 5 || strcmp(e->d_name + n - 4, ".txt")) continue;
        char path[300];
        TradeJournal j;
        snprintf(path, sizeof path, ORRE_DIR "/trades/%s", e->d_name);
        if (!jr_load(path, &j)) continue;
        trade_step(&j, NULL);
        if (jr_load(path, &j)) left++;
    }
    closedir(d);
    T.view.pending = left;
    return left;
}


#ifndef ORRE_LAUNCHER
/* ------------------------------------------------------------------ the room and the game */

static struct {
    Ws ws;
    char code[16];          /* the room's code, its letters only */
    char key[128];          /* this player's key in the room, to come back in */
    long long game;         /* the game of the set (1) */
    int side;
    char* outbox[MAX_LINES];   /* this game's lines, as numbered for the room */
    int sent;
    int received;           /* the other game's lines had so far */
    int listen_fd, game_fd;
    char* to_game[MAX_LINES];  /* lines for the game, until it connects */
    int queued;
    char partial[ONLINE_LINE]; size_t partial_len;
    int over;
    u64 pinged;
} R = { .ws = { .fd = -1 }, .listen_fd = -1, .game_fd = -1, .game = 1 };

static void to_game(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void to_game(const char* fmt, ...)
{
    char line[ONLINE_LINE * 2];
    va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof line - 2, fmt, ap); va_end(ap);
    one_line(line);   /* (a name or the other game's line with a newline in it would be a command of its own) */
    if (R.game_fd >= 0) {
        const size_t n = strlen(line);
        line[n] = '\n'; line[n + 1] = 0;
        send(R.game_fd, line, n + 1, 0);
    } else if (R.queued < MAX_LINES) R.to_game[R.queued++] = strdup(line);
}

static void room_send(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void room_send(const char* fmt, ...)
{
    char text[ONLINE_LINE * 4];   /* (a hello with the party's members and the rules) */
    va_list ap; va_start(ap, fmt); vsnprintf(text, sizeof text, fmt, ap); va_end(ap);
    if (!ws_send_text(&R.ws, text)) colo_log("online: a message to the room didn't go (the connection dropped)\n");
}

static void send_game_line(int seq, const char* line)
{
    char esc[ONLINE_LINE * 2];
    jescape(esc, sizeof esc, line);
    room_send("{\"type\":\"game\",\"game\":%lld,\"seq\":%d,\"line\":\"%s\"}", R.game, seq, esc);
}



/* A party member's line from the room (src/story-party.js validWireMember, memberLine), or 0 if it isn't one. */
static int member_line(int side, int slot, const char* member, long long species, const char* variants, char* out, size_t size)
{
    size_t o = (size_t)snprintf(out, size, "member %d %d", side, slot);
    const char* e = NULL; int i = 0;
    while ((e = jnext(member, e)) != NULL) {
        if (i < 27) {
            long long v;
            if (!jint(e, &v) || v < 0 || v > 0xffffffffll || (i == 0 && v != species)) return 0;
            o += (size_t)snprintf(out + o, size - o, " %lld", v);
        } else if (i == 27) {
            char nick[64];
            if (!jstr(e, nick, sizeof nick) || !*nick || strspn(nick, "0123456789abcdef-") != strlen(nick)) return 0;
            o += (size_t)snprintf(out + o, size - o, " %s", nick);
        } else return 0;
        i++;
    }
    if (i != 28) return 0;
    long long look;
    const char* var = NULL; int k = 0;
    if (variants) for (var = jnext(variants, NULL); var && k < slot; var = jnext(variants, var)) k++;
    if (var && jint(var, &look) && look >= 0 && look <= 0xff) snprintf(out + o, size - o, " look=%lld", look);
    return 1;
}

/* A player's name for a line of the game's: no spaces (src/online.js lineName) */
static void line_name(const char* player, char* out, size_t size)
{
    if (!jstr(jfield(player, "name"), out, size) || !*out) snprintf(out, size, "Trainer");
    for (char* p = out; *p; p++) if (*p == ' ') *p = '_';
}

static int online_hero_number(const char* id)
{
    static const char* const heroes[] = {"wes", "brendan", "may", "red", "leaf"};
    for (int i = 0; id && i < (int)(sizeof heroes / sizeof heroes[0]); i++)
        if (!strcmp(id, heroes[i])) return i;
    return -1;
}

/* The room is for both games' players (src/online.js crossBuildId): the game is told crossplay=1, and XD plays by
 * Colosseum's rules where the two battles differ. */
static int cross_room;
static int hosting;   /* this console hosts the room (COLO_ONLINE_HOST: host_begin) */

/* The battle's start, as the joiner's game is told it (src/online.js prepareGame, configLine, startLines). */
static void game_start_lines(const char* start)
{
    char text[1024], line[700];
    TbRules rules;
    object_text(jfield(start, "rules"), text, sizeof text);
    tb_rules_parse(text, &rules);
    /* the rules line (src/online.js prepareGame): the rules' own, the players pick on the game's screen (team preview,
     * gamePicks), and the room is for both games */
    const int has = tb_rules_line(&rules, line, sizeof line);
    if (!has) snprintf(line, sizeof line, "rules");
    const int picks = jbool(jfield(start, "gamePicks")) && rules.preview;
    if (picks) strncat(line, " pick=1", sizeof line - strlen(line) - 1);
    if (cross_room) strncat(line, " crossplay=1", sizeof line - strlen(line) - 1);
    if (has || picks || cross_room) to_game("%s", line);
    char code[16];
    if (jstr(jfield(start, "code"), code, sizeof code) && *code)
        to_game("config %d %d %d %d %s", R.side, rules.level, rules.size, rules.stage, code);
    else to_game("config %d %d %d %d", R.side, rules.level, rules.size, rules.stage);
    long long seed = 0;
    jint(jfield(start, "seed"), &seed);
    const char* players = jfield(start, "players");
    const char* player[2] = { jnext(players, NULL), NULL };
    player[1] = player[0] ? jnext(players, player[0]) : NULL;
    long long party[2][6] = {{0}};
    for (int side = 0; side < 2; side++) {
        const char* list = jfield(player[side], "party");
        const char* e = NULL;
        for (int slot = 0; slot < 6 && (e = jnext(list, e)) != NULL; slot++) jint(e, &party[side][slot]);
        const char* members = jfield(player[side], "members");
        const char* variants = jfield(player[side], "variants");
        const char* m = NULL;
        for (int slot = 0; slot < 6 && members && (m = jnext(members, m)) != NULL; slot++) {
            char line[ONLINE_LINE];
            if (member_line(side, slot, m, party[side][slot], variants, line, sizeof line)) to_game("%s", line);
        }
    }
    for (int side = 0; side < 2; side++) {
        const char* look = jfield(player[side], "look");
        char hero[32];
        if (jstr(jfield(look, "hero"), hero, sizeof hero)) {
            const int number = online_hero_number(hero);
            if (number >= 0) to_game("look %d %d", side, number);
        }
    }
    char name[2][64];
    line_name(player[0], name[0], sizeof name[0]);
    line_name(player[1], name[1], sizeof name[1]);
    to_game("start %lld %s %s %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld", seed, name[0], name[1],
            party[0][0], party[0][1], party[0][2], party[0][3], party[0][4], party[0][5],
            party[1][0], party[1][1], party[1][2], party[1][3], party[1][4], party[1][5]);
}

/* ------------------------------------------------------------------ the battle's replay (src/replays.js Recorder)
 * What this game saw of its room's battle: the start the room sent (without this player's key and side) and every line
 * both games sent, saved as the PC launcher saves one, in COLO_SWITCH_DIR/replays, after each turn and at the end
 * (the game ends with _exit, which runs no atexit). The Online page's Replays tab plays it (colo_switch_replay). */
static struct {
    char* start;              /* the room's start message, as it came */
    int side[MAX_LINES]; char* line[MAX_LINES]; int n;
    int winner, ended;
    int next;                 /* the set goes on after this battle (on_game_line) */
    char file[320];
    char saved_at[32];
} REC = { .winner = -1 };

/* an object's text without some of its keys */
static char* jwithout(const char* obj, const char* const* drop, int ndrop)
{
    const size_t len = strlen(obj);
    char* out = malloc(len + 3);
    if (!out) return NULL;
    size_t o = 0;
    out[o++] = '{';
    const char* p = jws(obj);
    if (!p || *p != '{') { free(out); return NULL; }
    p = jws(p + 1);
    int first = 1;
    while (p && *p == '"') {
        const char* key = p;
        const char* after = jskip(p);
        if (!after) break;
        const char* colon = jws(after);
        if (!colon || *colon != ':') break;
        const char* value = jws(colon + 1);
        const char* end = jskip(value);
        if (!end) break;
        int skip = 0;
        for (int i = 0; i < ndrop; i++) if ((size_t)(after - key - 2) == strlen(drop[i]) && !memcmp(key + 1, drop[i], strlen(drop[i]))) skip = 1;
        if (!skip) {
            if (!first) out[o++] = ',';
            first = 0;
            memcpy(out + o, key, (size_t)(after - key)); o += (size_t)(after - key);
            out[o++] = ':';
            memcpy(out + o, value, (size_t)(end - value)); o += (size_t)(end - value);
        }
        p = jws(end);
        if (!p || *p != ',') break;
        p = jws(p + 1);
    }
    out[o++] = '}'; out[o] = 0;
    return out;
}

/* a name for the file: letters, digits, spaces and _.- (src/replays.js fileName) */
static void file_word(const char* in, char* out, size_t size)
{
    size_t o = 0;
    for (; *in && o + 1 < size && o < 16; in++) {
        const unsigned char c = (unsigned char)*in;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '_' || c == '.' || c == '-' || c >= 0x80)
            out[o++] = (char)c;
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    if (!o) snprintf(out, size, "Trainer");
}

static void rec_save(void)
{
    if (!REC.start) return;
    int turns = 0;
    for (int i = 0; i < REC.n; i++) if (REC.side[i] == 0 && !strncmp(REC.line[i], "act ", 4)) turns++;
    if (!turns) return;   /* (no game got as far as a turn: nothing worth keeping) */
    static const char* const drop[] = { "type", "key", "side" };
    char* start = jwithout(REC.start, drop, 3);
    if (!start) return;
    const char* players = jfield(start, "players");
    const char* p0 = jnext(players, NULL), *p1 = p0 ? jnext(players, p0) : NULL;
    char name[2][64] = { "Trainer", "Trainer" }, esc[2][160];
    jstr(jfield(p0, "name"), name[0], sizeof name[0]);
    jstr(jfield(p1, "name"), name[1], sizeof name[1]);
    jescape(esc[0], sizeof esc[0], name[0]);
    jescape(esc[1], sizeof esc[1], name[1]);
    if (!REC.file[0]) {
        const time_t now = time(NULL);
        struct tm t; gmtime_r(&now, &t);
        strftime(REC.saved_at, sizeof REC.saved_at, "%Y-%m-%dT%H:%M:%S.000Z", &t);
        char stamp[32], w0[24], w1[24];
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H%M%S", &t);
        file_word(name[0], w0, sizeof w0);
        file_word(name[1], w1, sizeof w1);
        mkdir(COLO_SWITCH_DIR "/replays", 0777);
        snprintf(REC.file, sizeof REC.file, COLO_SWITCH_DIR "/replays/%s %s vs %s.replay", stamp, w0, w1);
    }
    const char* rules = jfield(start, "rules");
    const char* rules_end = rules ? jskip(rules) : NULL;
    long long best = 1, game = 1;
    jint(jfield(start, "bestOf"), &best);
    jint(jfield(start, "game"), &game);
    char build[64], version[64];
    if (cross_room) snprintf(build, sizeof build, "cross-battle-%d", COLO_BATTLE_VERSION);
    else snprintf(build, sizeof build, "%s-battle-%d", COLO_XD ? "xd" : "colosseum", COLO_BATTLE_VERSION);
    snprintf(version, sizeof version, "%sSwitch", COLO_XD ? "XD " : "");
    const char* launcher = lnc_str.launcher_version;
    if (launcher && *launcher == 'v') launcher++;
    char tmp[340];
    snprintf(tmp, sizeof tmp, "%s.tmp", REC.file);
    FILE* f = fopen(tmp, "w");
    if (!f) { free(start); colo_log("online: the replay can't be written (%s)\n", REC.file); return; }
    fprintf(f, "{\"format\":1,\"kind\":\"orre-replay\",\"savedAt\":\"%s\",\"kept\":false,\"game\":\"%s\",\"cross\":%s,"
               "\"build\":\"%s\",\"version\":\"%s\",\"launcher\":\"%s\",\"role\":\"%s\",\"protocol\":%d,"
               "\"players\":[\"%s\",\"%s\"],\"rules\":%.*s,\"bestOf\":%lld,\"set\":null,\"games\":[{\"game\":%lld,\"start\":%s,\"lines\":[",
            REC.saved_at, COLO_XD ? "xd" : "colosseum", cross_room ? "true" : "false", build, version, launcher ? launcher : "", hosting ? "host" : "joiner", PROTOCOL,
            esc[0], esc[1], rules_end ? (int)(rules_end - rules) : 2, rules_end ? rules : "{}", best, game, start);
    for (int i = 0; i < REC.n; i++) {
        char e[ONLINE_LINE * 2];
        jescape(e, sizeof e, REC.line[i]);
        fprintf(f, "%s[%d,\"%s\"]", i ? "," : "", REC.side[i], e);
    }
    if (REC.ended) fprintf(f, "],\"result\":{\"reason\":\"over\",\"winner\":%s}}]}\n", REC.winner == 0 ? "0" : REC.winner == 1 ? "1" : "null");
    else fprintf(f, "],\"result\":null}]}\n");
    const int ok = fclose(f) == 0;
    free(start);
    if (!ok) { remove(tmp); return; }
    if (!fs_replace(tmp, REC.file)) colo_log("online: the replay can't be saved (%s)\n", REC.file);
}

static void rec_line(int side, const char* line)
{
    if (REC.start && REC.n < MAX_LINES && (side == 0 || side == 1)) { REC.side[REC.n] = side; REC.line[REC.n++] = strdup(line); }
}

/* ------------------------------------------------------------------ hosting, sets, and the way back (src/online.js Session)
 * COLO_ONLINE_HOST=1 opens a room with the launcher's room settings: COLO_ONLINE_RULES (the rules' JSON, teambuild.c
 * tb_rules_json), COLO_ONLINE_BEST_OF, COLO_ONLINE_CROSSPLAY (0: this game's players only), COLO_ONLINE_LISTED (1: in
 * the public list). The game waits in the stadium with the room's code. That stadium can't start a battle
 * (host/online.c: a host's game starts again for it), and a game of a best-of set ends its process as a PC's does, so
 * this game ends and is started again for each battle (exit_to): RESUME_FILE says which room, this player's key
 * (the room keeps the seat 45 s), the set's score so far and, once it has come, the battle's start. The room is opened
 * (and come back into) only once the game has loaded its shaders and connected (relay). When the room is done the
 * game goes back to the launcher (the Orre Launcher, or this game's own), and RESULT_FILE tells it how it went. */
#define RESUME_FILE COLO_SWITCH_DIR "/online-resume.txt"
#define RESULT_FILE COLO_SWITCH_DIR "/online-result.txt"
static int resumed;
static TbRules host_rules;
static int best_of = 1, wins[2], watching;
static int read_party(long long party[6]);   /* (below) */
static int reconnect(void);
static void exit_lock(int on);
static u64 host_status_at;

/* this game's party as the room takes it, "[6,9,...]" */
static void party_text(char* out, size_t size)
{
    long long party[6]; const int count = read_party(party);
    size_t o = (size_t)snprintf(out, size, "[");
    for (int i = 0; i < count; i++) o += (size_t)snprintf(out + o, size - o, "%s%lld", i ? "," : "", party[i]);
    snprintf(out + o, size - o, "]");
}
/* the party's members whole (the launcher's team builder: tb_wire for each), as the hello's ",\"members\":[...]", or "" */
static const char* members_text(void)
{
    static char out[ONLINE_LINE * 2];
    const char* m = getenv("COLO_ONLINE_MEMBERS");
    if (!m || *m != '[') return "";
    const char* v = getenv("COLO_ONLINE_VARIANTS");   /* a Story party's looks its save forces (story-party.js wireVariants) */
    snprintf(out, sizeof out, ",\"members\":%s%s%s", m, v && *v == '[' ? ",\"variants\":" : "", v && *v == '[' ? v : "");
    return out;
}

/* What the next start does when this game ends. A game's exit ends its whole process on the Switch (games/src/host/
 * horizon.c userAppExit: the Homebrew loader can't load an NRO over a game that ran), so the player starts the Homebrew
 * menu again: launcher.go left beside the game (again: the set's next battle, or the battle a host's waiting game makes
 * way for) has the Orre Launcher, or this game's own, start the game at once; without it the launcher shows. */
static void exit_to(int again)
{
    if (!again) { remove(COLO_SWITCH_DIR "/launcher.go"); return; }
    FILE* f = fopen(COLO_SWITCH_DIR "/launcher.go", "w");
    if (f) fclose(f);
}

/* the other player's name, from a start */
static void other_name(const char* start, char* out, size_t n)
{
    const char* players = jfield(start, "players");
    const char* p = jnext(players, NULL);
    if (R.side == 0 && p) p = jnext(players, p);
    if (!jstr(jfield(p, "name"), out, n) || !*out) snprintf(out, n, "The other player");
}

/* how the room went, for the launcher (RESULT_FILE: one line), and the way back to it */
static void room_done(const char* text)
{
    remove(RESUME_FILE);
    FILE* f = fopen(RESULT_FILE, "w");
    if (f) { fprintf(f, "%s\n", text); fclose(f); }
    colo_log("online: %s\n", text);
    exit_to(0);
}

/* the room, this player's key and the set so far, for the game started again; with the battle's start once it's here */
static int resume_write(const char* start)
{
    FILE* f = fopen(RESUME_FILE, "w");
    if (!f) { colo_log("online: can't write %s\n", RESUME_FILE); return 0; }
    const int ok = fprintf(f, "%s\n%s\n%s\n%lld %d %d %d %d\n%s\n", R.code, R.key, hosting ? "host" : "join", R.game, R.side, best_of,
                           wins[0], wins[1], start ? start : "") > 0;
    return !fclose(f) && ok;
}

/* The game connected with nobody to fight yet. It waits where it is (host/online.c colo_online_title: until its config),
 * the room's code over its picture, and goes into the battle at the start as a joiner's game does. A PC's waits in the
 * stadium and starts again for the battle, which the Switch can't do in place (games/src/host/horizon.c userAppExit),
 * and a game started again by hand came in late (HW 2026-12-13). */
static void host_wait_shown(int on)
{
    extern void GXPC_ExtOverlaySet(int panel, const char* text);
    char t[96];
    snprintf(t, sizeof t, "Room %.3s-%.3s\nWaiting for a challenger", R.code, R.code + 3);
    GXPC_ExtOverlaySet(2 /* GXPC_EXT_OVERLAY_BANNER: big, in the middle */, on ? t : "");
}

/* the battle's start: this game plays it (src/online.js onStart, prepareGame) */
static void begin_game(const char* start)
{
    long long v;
    if (!watching && jint(jfield(start, "side"), &v) && (v == 0 || v == 1)) R.side = (int)v;   /* (R.side indexes wins[]: only the room's 0 and 1) */
    R.game = jint(jfield(start, "game"), &v) && v >= 1 ? v : 1;
    if (jint(jfield(start, "bestOf"), &v) && (v == 3 || v == 5)) best_of = (int)v;
    char key[128];
    if (jstr(jfield(start, "key"), key, sizeof key) && *key) snprintf(R.key, sizeof R.key, "%s", key);
    char other[64];
    other_name(start, other, sizeof other);
    if (watching) colo_log("online: watching game %lld\n", R.game);
    else if (best_of > 1) colo_log("online: game %lld of a best of %d against %s (%d-%d so far), this game is side %d\n", R.game, best_of, other, wins[R.side], wins[1 - R.side], R.side);
    else colo_log("online: the battle against %s starts, this game is side %d\n", other, R.side);
    if (hosting) host_wait_shown(0);
    game_start_lines(start);
    free(REC.start);
    REC.start = strdup(start);
}

/* Started again (RESUME_FILE): back into the room, with the battle's start if it came before this game ended. 0: none. */
static int resume_begin(void)
{
    char* saved = read_whole(RESUME_FILE, REPLAY_MAX_BYTES);
    if (!saved) return 0;
    remove(RESUME_FILE);
    char* line[5] = {saved};
    for (int i = 1; i < 5; i++) { line[i] = line[i - 1] ? strchr(line[i - 1], '\n') : NULL; if (line[i]) *line[i]++ = 0; }
    if (!line[4] || !parse_code(line[0], R.code)) colo_fatal("online: %s is damaged\n", RESUME_FILE);
    char* end = strchr(line[4], '\n');
    if (end) *end = 0;
    snprintf(R.key, sizeof R.key, "%s", line[1]);
    hosting = !strcmp(line[2], "host");
    resumed = 1;
    sscanf(line[3], "%lld %d %d %d %d", &R.game, &R.side, &best_of, &wins[0], &wins[1]);
    colo_log("online: back into room %.3s-%.3s for the battle%s\n", R.code, R.code + 3, line[4][0] ? "" : " (its start comes from the room)");
    if (!reconnect()) colo_fatal("online: room %.3s-%.3s couldn't be reached again for the battle\n", R.code, R.code + 3);
    if (line[4][0]) begin_game(line[4]);
    free(saved);
    return 1;
}

/* team preview, from a room whose host lets the launcher pick (a launcher before gamePicks): the first ones of the
 * party, in order. shortcut: no picking screen of the Switch's own; the game's (gamePicks, every launcher since
 * protocol 7) is the usual way */
static void preview_pick(const char* msg)
{
    long long size = 3;
    char text[1024];
    TbRules r;
    object_text(jfield(msg, "rules"), text, sizeof text);
    if (tb_rules_parse(text, &r)) size = r.size;
    long long party[6];
    const int n = read_party(party);
    if (size > n) size = n;
    char order[64] = "[";
    for (int i = 0; i < size; i++) snprintf(order + strlen(order), sizeof order - strlen(order), "%s%d", i ? "," : "", i);
    strncat(order, "]", sizeof order - strlen(order) - 1);
    colo_log("online: team preview: the first %lld of the party go\n", size);
    room_send("{\"type\":\"pick\",\"order\":%s}", order);
}

/* Opens the room (relay's thread, once the game is ready: the code shows in the stadium). Stops with why on failure
 * (colo_fatal). */
static void host_begin(void)
{
    const char* crossplay = getenv("COLO_ONLINE_CROSSPLAY");
    cross_room = !crossplay || strcmp(crossplay, "0");
    const char* rules_env = getenv("COLO_ONLINE_RULES");
    tb_rules_parse(rules_env && *rules_env == '{' ? rules_env : "{\"format\":\"casual\"}", &host_rules);
    u32 r; randomGet(&r, sizeof r);
    host_rules.stage = (int)(r % 6);   /* (src/online.js STAGES: a stadium at random) */
    const char* best = getenv("COLO_ONLINE_BEST_OF");
    best_of = best && (atoi(best) == 3 || atoi(best) == 5) ? atoi(best) : 1;
    char name[64], esc_name[160], version[64], build[64], party[96], look[96] = "", why[160], rules[1024];
    tb_rules_json(&host_rules, rules, sizeof rules);
    const char* nm = getenv("COLO_ONLINE_NAME");
    snprintf(name, sizeof name, "%s", nm && *nm ? nm : "Switch");
    jescape(esc_name, sizeof esc_name, name);
    if (cross_room) snprintf(build, sizeof build, "cross-battle-%d", COLO_BATTLE_VERSION);
    else snprintf(build, sizeof build, "%s-battle-%d", COLO_XD ? "xd" : "colosseum", COLO_BATTLE_VERSION);
    snprintf(version, sizeof version, "%sSwitch", COLO_XD ? "XD " : "");
    const char* launcher = lnc_str.launcher_version;
    if (launcher && *launcher == 'v') launcher++;
    party_text(party, sizeof party);
    const char* hero = getenv("COLO_ONLINE_HERO");
    if (online_hero_number(hero) >= 0) snprintf(look, sizeof look, ",\"look\":{\"hero\":\"%s\",\"colors\":{}}", hero);
    const char* listed = getenv("COLO_ONLINE_LISTED");
    const int pub = !listed || strcmp(listed, "0");
    colo_log("online: hosting a room as %s (build %s, protocol %d, launcher %s, %s), best of %d, party %s, rules %s\n", name, build, PROTOCOL,
             launcher ? launcher : "?", pub ? "public" : "by code only", best_of, party, rules);
    if (!ws_open(&R.ws, "/v1/rooms/new", why, sizeof why)) colo_fatal("online: the room server: %s\n", why);
    room_send("{\"type\":\"hello\",\"name\":\"%s\",\"build\":\"%s\",\"version\":\"%s\",\"launcher\":\"%s\",\"protocol\":%d," PICK_TIMER ""
              "\"rules\":%s,\"bestOf\":%d,\"party\":%s%s%s,\"public\":%s,\"gamePicks\":true}",
              esc_name, build, version, launcher ? launcher : "", PROTOCOL, rules, best_of, party, members_text(), look, pub ? "true" : "false");
    for (const u64 until = now_ms() + REPLY_WAIT_MS; !R.code[0] && now_ms() < until;) {
        if (!ws_readable(&R.ws, 200)) continue;
        int closed;
        const char* msg = ws_read(&R.ws, &closed);
        if (closed) colo_fatal("online: the room server closed the connection\n");
        if (!msg) continue;
        char type[32] = {0}, code[16] = "";
        jstr(jfield(msg, "type"), type, sizeof type);
        if (!strcmp(type, "refused")) {
            char reason[64] = "?", problem[200] = "";
            jstr(jfield(msg, "reason"), reason, sizeof reason);
            jstr(jnext(jfield(msg, "problems"), NULL), problem, sizeof problem);
            colo_fatal("online: the room server didn't open a room (%s)%s%s\n", reason, problem[0] ? ": " : "", problem);
        }
        if (!strcmp(type, "room") && jstr(jfield(msg, "code"), code, sizeof code) && parse_code(code, R.code))
            jstr(jfield(msg, "key"), R.key, sizeof R.key);
    }
    if (!R.code[0]) colo_fatal("online: the room server didn't open a room in time\n");
    host_status_at = now_ms();
    colo_log("online: room %.3s-%.3s is open: waiting for a challenger\n", R.code, R.code + 3);
}

/* A message from the room in the battle (src/online.js onMessage for a player, onWatched for a spectator). */
static int heard[2];   /* a spectator's: the last line of each player's passed to its game */
static void on_room(const char* msg)
{
    char type[32];
    if (!jstr(jfield(msg, "type"), type, sizeof type)) return;
    if (!strcmp(type, "start")) {
        long long game = 1;
        jint(jfield(msg, "game"), &game);
        if (!REC.start) {   /* this game's battle: a host's first, or the one a game started again waits for */
            if (!resumed || game > R.game) begin_game(msg);
        } else if (!watching && game > R.game && REC.ended) {   /* the set's next: this game starts again for it */
            R.game = game - 1;   /* (the one played, as the file keeps it) */
            if (resume_write(msg)) exit_to(1);
        }
        return;
    }
    if (!strcmp(type, "preview")) { if (!watching) preview_pick(msg); return; }
    if (!strcmp(type, "game")) {
        long long game = R.game, seq, resume, side = -1;
        jint(jfield(msg, "game"), &game);
        if (game != R.game) return;
        char line[ONLINE_LINE];
        if (watching) {   /* each player's lines, once and in order, for the spectator's game */
            if (!jint(jfield(msg, "side"), &side) || side < 0 || side > 1 || !jint(jfield(msg, "seq"), &seq) || seq != heard[side] + 1
                || !jstr(jfield(msg, "line"), line, sizeof line)) return;
            heard[side] = (int)seq;
            to_game("from %lld %s", side, line);
            return;
        }
        if (jint(jfield(msg, "resume"), &resume)) {   /* the other side is back: the rest of this game's lines */
            for (int s = (int)resume + 1; s <= R.sent; s++) send_game_line(s, R.outbox[s - 1]);
            return;
        }
        if (!jint(jfield(msg, "seq"), &seq) || seq != R.received + 1 || !jstr(jfield(msg, "line"), line, sizeof line)) return;
        R.received = (int)seq;
        to_game("%s", line);
        rec_line(1 - R.side, line);
        if (!strncmp(line, "act ", 4)) rec_save();
    } else if (!strcmp(type, "peer-lost")) { if (!watching) to_game("lost"); }
    else if (!strcmp(type, "peer-back")) {
        if (watching) return;
        to_game("back");
        room_send("{\"type\":\"game\",\"game\":%lld,\"resume\":%d}", R.game, R.received);
    } else if (!strcmp(type, "resumed")) room_send("{\"type\":\"game\",\"game\":%lld,\"resume\":%d}", R.game, R.received);
    else if (!strcmp(type, "left")) {
        to_game("left");
        R.over = 1;
        if (REC.ended && !REC.next) return;   /* (gone after the last battle: the result stands) */
        char other[64] = "The other player";
        if (REC.start) other_name(REC.start, other, sizeof other);
        char t[160];
        if (watching) snprintf(t, sizeof t, "A player left the room you watched.");
        else snprintf(t, sizeof t, "%s left the room.", other);
        room_done(t);
    } else if (!strcmp(type, "set")) {
        R.over = 1;
        if (watching) return;
        const char* w = jfield(msg, "wins");
        long long a = wins[0], b = wins[1];
        const char* e = jnext(w, NULL);
        if (e) { jint(e, &a); e = jnext(w, e); if (e) jint(e, &b); }
        wins[0] = (int)a; wins[1] = (int)b;
        char other[64] = "the other player", t[160];
        if (REC.start) other_name(REC.start, other, sizeof other);
        const int mine = wins[R.side], theirs = wins[1 - R.side];
        snprintf(t, sizeof t, "%s the set %d-%d against %s.", mine > theirs ? "You won" : mine < theirs ? "You lost" : "You drew", mine, theirs, other);
        room_done(t);
    }
}

/* A line from the game (src/online.js onGameLine). */
static void on_game_line(const char* line)
{
    char word[16] = {0};
    sscanf(line, "%15s", word);
    if (watching) {   /* a spectator's game says only how it ended */
        if (!strcmp(word, "end")) room_done("The battle you watched is over.");
        return;
    }
    if (!strcmp(word, "act") || !strcmp(word, "irekae") || !strcmp(word, "pick")) {
        if (R.sent >= MAX_LINES) return;
        R.outbox[R.sent++] = strdup(line);
        send_game_line(R.sent, line);
        rec_line(R.side, line);
        if (!strcmp(word, "act")) rec_save();
    } else if (!strcmp(word, "end")) {
        int winner = -1;
        sscanf(line, "end %d", &winner);
        room_send("{\"type\":\"result\",\"winner\":%d}", winner);
        REC.ended = 1; REC.winner = winner;
        rec_save();
        if (REC.file[0]) colo_log("online: the battle's replay is %s\n", REC.file);
        colo_log("online: the battle ended, winner side %d (this game is side %d)\n", winner, R.side);
        if (winner == 0 || winner == 1) wins[winner]++;
        const int need = tb_to_win(best_of);
        char other[64], t[160];
        other_name(REC.start, other, sizeof other);
        if (best_of > 1 && wins[0] < need && wins[1] < need) {
            /* the set goes on: this game starts again for the next battle (its start may come after this game ends:
             * the room sends it again as the game comes back) */
            REC.next = 1;
            if (resume_write(NULL)) exit_to(1);
            colo_log("online: %d-%d in the set: the game starts again for the next battle\n", wins[R.side], wins[1 - R.side]);
        } else if (best_of > 1) {
            snprintf(t, sizeof t, "%s the set %d-%d against %s.", wins[R.side] > wins[1 - R.side] ? "You won" : "You lost", wins[R.side], wins[1 - R.side], other);
            room_done(t);
        } else {
            snprintf(t, sizeof t, winner < 0 ? "The battle against %s was a draw." : winner == R.side ? "You won the battle against %s." : "You lost the battle against %s.", other);
            room_done(t);
        }
    } else if (!strcmp(word, "desync")) colo_log("online: the two games no longer agree (desync)\n");
    else if (!strcmp(word, "hello")) colo_log("online: the game is connected (%s)\n", line);
}

/* Back into the room after a dropped connection, with this player's key (src/online.js onClose). */
/* The game is closing (exit, colo_fatal's too): the relay stops and joins. A thread left running as the Homebrew loader
 * takes the NRO's memory back, and sockets of this game's left open, brought the whole console down (hbloader, a
 * fatal 2349-0004) at the first exit after a room. */
static volatile int quitting;
static pthread_t relay_thread;
static int relay_running, own_sockets;

static int reconnect(void)
{
    char path[256], why[160];
    if (hosting) snprintf(path, sizeof path, "/v1/rooms/new?code=%s&key=%s", R.code, R.key);
    else snprintf(path, sizeof path, "/v1/rooms/%s/join?key=%s", R.code, R.key);
    const u64 until = now_ms() + RECONNECT_FOR_MS;
    while (now_ms() < until && !quitting) {
        ws_close(&R.ws);
        if (ws_open(&R.ws, path, why, sizeof why)) { colo_log("online: back in the room\n"); return 1; }
        svcSleepThread((s64)RECONNECT_EVERY_MS * 1000000ll);
    }
    colo_log("online: the room couldn't be reached again: %s\n", why);
    return 0;
}

static void room_join(void);   /* (below) */
static void watch_join(void);
static void room_leave(void);
static void exit_lock(int on);
/* The thread that relays: the room's messages to the game, the game's lines to the room. */
/* A network thread (this relay's, the game's multiplayer one: mp_net.cpp run, port patch 82) above the renderer's:
 * at the default priority (0x2C) it shared cores 1 and 2 with the GL thread (~95 % busy) and waited for it to block,
 * a frame and more for each packet (the Switch lagged behind the PC in co-op, the user, 2026-12-09). They block in
 * poll or select nearly all the time, so they take little; under the sound's (0x20), which must not come late. */
#define NET_PRIORITY 0x24
void colo_switch_net_thread(const char* name)
{
    const Result rc = svcSetThreadPriority(CUR_THREAD_HANDLE, NET_PRIORITY);
    colo_log("online: %s thread at priority %#x%s\n", name, NET_PRIORITY, R_SUCCEEDED(rc) ? "" : " (refused)");
}

static void* relay(void* arg)
{
    colo_switch_net_thread("battle relay");
    (void)arg;
    /* the game first: it connects once it has booted (shaders loaded), and only then is the room joined, opened, or
     * come back into: no room hears of this console while its shaders still load (the user, 2026-12-12) */
    colo_log("online: the room is %s once the game has loaded\n", hosting ? "opened" : "joined");
    while (!quitting && R.game_fd < 0) {
        struct pollfd p = { R.listen_fd, POLLIN, 0 };
        if (poll(&p, 1, 100) > 0) R.game_fd = accept(R.listen_fd, NULL, NULL);
    }
    if (quitting) return NULL;
    { int on = 1; setsockopt(R.game_fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on); }
    colo_log("online: the game is ready: %s the room\n", hosting ? "opening" : "joining");
    exit_to(0);   /* (back to the launcher when the game ends, unless a battle of a set comes next: exit_to(1)) */
    if (resume_begin()) {}
    else if (watching) watch_join();
    else if (hosting) { host_begin(); if (!REC.start && !R.over) host_wait_shown(1); }
    else room_join();
    exit_lock(1);
    R.pinged = now_ms();
    u64 asked = 0;
    while (!quitting) {
        /* closed from the HOME menu: the game doesn't read the console's messages, so this thread does (four times a
         * second). Leave the room, then let the console close the game. */
        if (now_ms() - asked >= 250) {
            asked = now_ms();
            u32 m;
            while (R_SUCCEEDED(appletGetMessage(&m)))
                if (m == AppletMessage_ExitRequest) {
                    colo_log("online: the game is closed from the HOME menu\n");
                    room_leave();
                    R.over = 1; quitting = 1;   /* (no reconnect for a room left on purpose) */
                    exit_lock(0);   /* the console closes the game now */
                }
            if (quitting) break;
        }
        if (R.game_fd < 0) {   /* the game connects as it boots (host/online.c connect_launcher) */
            struct pollfd p = { R.listen_fd, POLLIN, 0 };
            if (poll(&p, 1, 0) > 0) {
                R.game_fd = accept(R.listen_fd, NULL, NULL);
                if (R.game_fd >= 0) {
                    int on = 1;
                    setsockopt(R.game_fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
                    for (int i = 0; i < R.queued; i++) { to_game("%s", R.to_game[i]); free(R.to_game[i]); }
                    R.queued = 0;
                }
            }
        }
        if (ws_readable(&R.ws, 20)) {
            int closed;
            const char* msg = ws_read(&R.ws, &closed);
            if (msg && strcmp(msg, "pong")) on_room(msg);
            if (closed && !R.over) { colo_log("online: the room's connection dropped\n"); if (!reconnect()) { to_game("left"); R.over = 1; } }
        }
        if (R.game_fd >= 0) {
            struct pollfd p = { R.game_fd, POLLIN, 0 };
            if (poll(&p, 1, 0) > 0) {
                char buf[1024];
                const int n = (int)recv(R.game_fd, buf, sizeof buf, 0);
                if (n <= 0) { colo_log("online: the game closed its connection\n"); break; }
                for (int i = 0; i < n; i++) {
                    if (buf[i] == '\n') {
                        R.partial[R.partial_len] = 0;
                        char* line = R.partial;
                        while (*line == '\r' || *line == ' ') line++;
                        if (*line) on_game_line(line);
                        R.partial_len = 0;
                    } else if (buf[i] != '\r' && R.partial_len < ONLINE_LINE - 1) R.partial[R.partial_len++] = buf[i];
                }
            }
        }
        if (now_ms() - R.pinged >= PING_EVERY_MS) { R.pinged = now_ms(); ws_send_text(&R.ws, "ping"); }
        /* a host's row on the room list stays while it waits (src/online.js STATUS_EVERY) */
        if (hosting && !REC.start && R.ws.fd >= 0 && now_ms() - host_status_at >= 30000) { host_status_at = now_ms(); room_send("{\"type\":\"status\"}"); }
        if (R.game_fd < 0 && R.ws.fd < 0 && R.over) break;
        svcSleepThread(2000000ll);   /* 2 ms */
    }
    ws_close(&R.ws);
    return NULL;
}

/* COLO_ONLINE_PARTY: up to six species, comma separated; else six that any game has (Kanto's, the same number in
 * every generation's games) */
static int read_party(long long party[6])
{
    const char* p = getenv("COLO_ONLINE_PARTY");
    static const long long fallback[6] = { 6, 9, 3, 143, 65, 94 };   /* Charizard, Blastoise, Venusaur, Snorlax, Alakazam, Gengar */
    int n = 0;
    while (p && *p && n < 6) {
        char* end;
        const long v = strtol(p, &end, 10);
        if (end == p) break;
        if (v > 0 && v < 1024) party[n++] = v;
        p = end;
        while (*p == ',' || *p == ' ') p++;
    }
    if (!n) { memcpy(party, fallback, sizeof fallback); n = 6; }
    return n;
}

/* Leaves the room as the PC launcher does (src/online.js close: a WebSocket close, 1000): the other player hears at
 * once that this one has gone, instead of waiting for a connection that only dropped. */
static int coop_mode;   /* the room is a co-op story's (coop_join): it is left as src/coop-relay.js close does */
static void room_leave(void)
{
    if (R.ws.fd < 0) return;
    if (coop_mode) ws_send_text(&R.ws, "{\"type\":\"leave\"}");
    static const unsigned char done[] = {0x03, 0xE8, 'D', 'o', 'n', 'e'};
    ws_send_frame(&R.ws, 8, done, sizeof done);
    ws_close(&R.ws);
    colo_log("online: left the room\n");
}

/* The battle's exit lock: the console asks before it closes the game from the HOME menu, and the room hears it first */
static int exit_locked;
static void exit_lock(int on)
{
    if (on && !exit_locked && R_SUCCEEDED(appletLockExit())) exit_locked = 1;
    else if (!on && exit_locked) { exit_locked = 0; appletUnlockExit(); }
}

static void online_exit(void)
{
    quitting = 1;
    if (relay_running && !pthread_equal(pthread_self(), relay_thread)) pthread_join(relay_thread, NULL);
    relay_running = 0;
    if (R.game_fd >= 0) { close(R.game_fd); R.game_fd = -1; }
    if (R.listen_fd >= 0) { close(R.listen_fd); R.listen_fd = -1; }
    room_leave();
    exit_lock(0);
    if (own_sockets) { own_sockets = 0; socketExit(); }
    colo_log("online: closed\n");
}

/* Joins the room of COLO_ONLINE_JOIN (relay's thread, once the game has connected). A room that can't be joined
 * stops with what went wrong (colo_fatal, which the crash screen shows). */
static void room_join(void)
{
    char name[64], esc_name[160], version[64], build[64];
    const char* nm = getenv("COLO_ONLINE_NAME");
    snprintf(name, sizeof name, "%s", nm && *nm ? nm : "Switch");
    jescape(esc_name, sizeof esc_name, name);
    snprintf(build, sizeof build, "%s-battle-%d", COLO_XD ? "xd" : "colosseum", COLO_BATTLE_VERSION);
    snprintf(version, sizeof version, "%sSwitch", COLO_XD ? "XD " : "");
    const char* launcher = lnc_str.launcher_version;
    if (launcher && *launcher == 'v') launcher++;
    char party_json[96];
    party_text(party_json, sizeof party_json);

    char path[64], why[160];
    snprintf(path, sizeof path, "/v1/rooms/%s/join", R.code);
    char* start = NULL;
    /* First as this game's build; a room for both games turns that away as another version, and is joined again as
     * the build both games share, "cross-battle-N". */
    for (cross_room = 0; !start; cross_room++) {
    if (cross_room) snprintf(build, sizeof build, "cross-battle-%d", COLO_BATTLE_VERSION);
    colo_log("online: joining room %.3s-%.3s as %s (build %s, protocol %d, launcher %s), party %s\n", R.code, R.code + 3, name,
             build, PROTOCOL, launcher ? launcher : "?", party_json);
    if (!ws_open(&R.ws, path, why, sizeof why)) colo_fatal("online: room %.3s-%.3s: %s\n", R.code, R.code + 3, why);
    const char* look_hero = getenv("COLO_ONLINE_HERO");
    if (online_hero_number(look_hero) >= 0)
        room_send("{\"type\":\"hello\",\"name\":\"%s\",\"build\":\"%s\",\"version\":\"%s\",\"launcher\":\"%s\",\"protocol\":%d," PICK_TIMER "\"party\":%s%s,\"look\":{\"hero\":\"%s\",\"colors\":{}}}",
                  esc_name, build, version, launcher ? launcher : "", PROTOCOL, party_json, members_text(), look_hero);
    else
        room_send("{\"type\":\"hello\",\"name\":\"%s\",\"build\":\"%s\",\"version\":\"%s\",\"launcher\":\"%s\",\"protocol\":%d," PICK_TIMER "\"party\":%s%s}",
                  esc_name, build, version, launcher ? launcher : "", PROTOCOL, party_json, members_text());

    /* the room's first answer: the battle's start (a room with team preview whose host's launcher picks sends its
     * preview first: then the start comes once both have picked) */
    u64 until = now_ms() + REPLY_WAIT_MS * 4;
    int again = 0;
    while (!start && !again && now_ms() < until) {
        if (!ws_readable(&R.ws, 200)) continue;
        int closed;
        const char* msg = ws_read(&R.ws, &closed);
        if (closed) colo_fatal("online: room %.3s-%.3s closed the connection (a wrong code, or its battle has begun)\n", R.code, R.code + 3);
        if (!msg) continue;
        char type[32] = {0};
        jstr(jfield(msg, "type"), type, sizeof type);
        if (!strcmp(type, "refused")) {
            char reason[64] = "?";
            jstr(jfield(msg, "reason"), reason, sizeof reason);
            if (!strcmp(reason, "version") && !cross_room) { ws_close(&R.ws); again = 1; break; }
            char problem[200] = "";
            jstr(jnext(jfield(msg, "problems"), NULL), problem, sizeof problem);
            if (problem[0]) colo_fatal("online: room %.3s-%.3s turned the party away: %s\n", R.code, R.code + 3, problem);
            colo_fatal("online: room %.3s-%.3s turned this game away (%s): %s\n", R.code, R.code + 3, reason,
                       !strcmp(reason, "version") ? "it's on another battle version of the game"
                       : !strcmp(reason, "launcher") ? "its launcher battles another way (another protocol)"
                       : !strcmp(reason, "full") ? "its battle has already started"
                       : !strcmp(reason, "party") || !strcmp(reason, "rules") ? "it didn't accept the party" : "see the reason");
        }
        if (!strcmp(type, "preview")) { preview_pick(msg); until = now_ms() + 600000; }   /* (the other player picks too) */
        if (!strcmp(type, "start")) start = strdup(msg);
    }
    if (start) break;
    if (!again) break;
    }
    if (cross_room) colo_log("online: a room for both games: the battle goes by Colosseum's rules where they differ\n");
    if (!start) colo_fatal("online: room %.3s-%.3s didn't start a battle in time\n", R.code, R.code + 3);
    begin_game(start);
    free(start);
}

/* Watches the room of COLO_ONLINE_WATCH (src/online.js Session watch): its battle's start, then each player's lines,
 * which the game (side 2: host/online.c's spectator) plays as they come. shortcut: one battle of a set only; the PC
 * plays the set's next ones after it */
static void watch_join(void)
{
    char version[64], build[64], path[64], why[160];
    snprintf(version, sizeof version, "%sSwitch", COLO_XD ? "XD " : "");
    const char* launcher = lnc_str.launcher_version;
    if (launcher && *launcher == 'v') launcher++;
    snprintf(path, sizeof path, "/v1/rooms/%s/watch", R.code);
    R.side = 2;
    for (cross_room = 0; cross_room < 2; cross_room++) {
        if (cross_room) snprintf(build, sizeof build, "cross-battle-%d", COLO_BATTLE_VERSION);
        else snprintf(build, sizeof build, "%s-battle-%d", COLO_XD ? "xd" : "colosseum", COLO_BATTLE_VERSION);
        colo_log("online: watching room %.3s-%.3s (build %s)\n", R.code, R.code + 3, build);
        if (!ws_open(&R.ws, path, why, sizeof why)) colo_fatal("online: room %.3s-%.3s: %s\n", R.code, R.code + 3, why);
        room_send("{\"type\":\"hello\",\"build\":\"%s\",\"version\":\"%s\",\"launcher\":\"%s\",\"protocol\":%d}",
                  build, version, launcher ? launcher : "", PROTOCOL);
        int again = 0, in = 0;
        for (const u64 until = now_ms() + REPLY_WAIT_MS; !in && !again && now_ms() < until;) {
            if (!ws_readable(&R.ws, 200)) continue;
            int closed;
            const char* msg = ws_read(&R.ws, &closed);
            if (closed) colo_fatal("online: room %.3s-%.3s closed the connection (a wrong code?)\n", R.code, R.code + 3);
            if (!msg) continue;
            char type[32] = {0}, reason[64] = "?";
            jstr(jfield(msg, "type"), type, sizeof type);
            if (!strcmp(type, "refused")) {
                jstr(jfield(msg, "reason"), reason, sizeof reason);
                if (!strcmp(reason, "version") && !cross_room) { ws_close(&R.ws); again = 1; break; }
                colo_fatal("online: room %.3s-%.3s can't be watched (%s)\n", R.code, R.code + 3, reason);
            }
            if (!strcmp(type, "watching")) in = 1;
            else if (!strcmp(type, "start")) { in = 1; on_room(msg); }
        }
        if (in) return;
        if (!again) colo_fatal("online: room %.3s-%.3s didn't answer in time\n", R.code, R.code + 3);
    }
}

/* ------------------------------------------------------------------ online co-op: joining a friend's story
 * The PC launcher's src/coop-relay.js as a joiner, in the game's process: the co-op room (COLO_COOP_JOIN) over the
 * WebSocket, and a UDP port of this console only that the game's co-op (host/netcoop.c, host/mp_net.cpp) joins as if it
 * were the host's game. Every packet goes through the room untouched, in batches: a binary message holds what the game
 * sent in the last 15 ms, each packet as its length (2 bytes, big-endian) and its bytes. The battle's R.ws is the room's
 * connection (a game is in a battle or a story, never both), so that leaving and the exit lock are the battle's. */
#define COOP_PROTOCOL 1          /* src/coop-relay.js COOP_PROTOCOL */
#define COOP_BATCH_MS 15         /* BATCH_MS */
#define COOP_BATCH_BYTES 12000   /* BATCH_BYTES: the room takes messages of 16 KB at most */

static struct {
    int udp;                     /* this console's side of the game's packets (127.0.0.1) */
    struct sockaddr_in game;     /* where the game's packets come from: its replies go there */
    int have_game;
    int hosting, listed;         /* this console hosts the story (coop_host); its room is in the public lobby */
    volatile int stop;           /* the game stopped hosting (colo_switch_coop_send coop-stop): the relay ends */
    volatile int listed_told;    /* 0: the game changed listed, the relay tells the room */
    unsigned char batch[COOP_BATCH_BYTES];
    size_t batch_len;
    u64 batch_at, up, down;
} C = { .udp = -1, .listed_told = 1 };

/* host/netcoop.c take_rules (patch 81): the host's game has `theirs` Pokemon, this one `mine`. A guest plays by the
 * host's rules: this game starts again with the host's later generations (Generation 4: their Pokemon and battle rules,
 * rules4-pokemon4.bin as switch-port/sd-extras.js makes it) or none, and joins the story again. Once: a second start
 * that still differs (a host with packs the Switch doesn't have) follows the host's battles as netcoop.c does. */
void colo_switch_coop_species(unsigned theirs, unsigned mine)
{
    if (!coop_mode) return;
    const char* tried = getenv("COLO_COOP_PACKS");
    if (tried && *tried) { colo_log("online co-op: started again with %s and the host's game still has other Pokemon (%u, here %u)\n", tried, theirs, mine); return; }
    char packs[256] = "none";
    if (theirs > mine) {
        static const char* const files[] = { "rules4-pokemon4.bin", "pokemon4.bin" };
        for (u32 i = 0; i < sizeof files / sizeof files[0]; i++) {
            char f[256]; struct stat st;
            snprintf(f, sizeof f, ORRE_DIR "/generations/%s", files[i]);
            if (stat(f, &st) == 0) { snprintf(packs, sizeof packs, "%s", f); break; }
        }
        if (!strcmp(packs, "none")) { colo_log("online co-op: the host plays with Generation 4, which isn't on the SD card (switch-port/sd-extras.js)\n"); return; }
    }
    colo_log("online co-op: the host's game has %u Pokemon, this one %u: starting again with %s\n", theirs, mine, packs);
    /* launcher.env as the launcher wrote it, with the host's Pokemon in place of the player's */
    char env[8192] = ""; size_t n = 0;
    FILE* f = fopen(COLO_SWITCH_DIR "/launcher.env", "r");
    if (f) {
        char l[512];
        while (fgets(l, sizeof l, f))
            if (strncmp(l, "COLO_POKEMON_PACKS=", 19) && strncmp(l, "COLO_COOP_PACKS=", 16) && n + strlen(l) < sizeof env - 300)
                n += (size_t)snprintf(env + n, sizeof env - n, "%s", l);
        fclose(f);
    }
    snprintf(env + n, sizeof env - n, "COLO_COOP_PACKS=%s\n", packs);
    f = fopen(COLO_SWITCH_DIR "/launcher.env", "w");
    if (!f || fputs(env, f) < 0) { if (f) fclose(f); colo_log("online co-op: can't write launcher.env\n"); return; }
    fclose(f);
    f = fopen(COLO_SWITCH_DIR "/launcher.go", "w");   /* (the launcher starts the game at once: launcher.c) */
    if (f) fclose(f);
    /* the room left first; the game ends, and launcher.go starts it again (exit_to) */
    quitting = 1;
    if (relay_running && !pthread_equal(pthread_self(), relay_thread)) { pthread_join(relay_thread, NULL); relay_running = 0; }
    room_leave();
    exit_lock(0);
    exit(0);
}

static void coop_flush(void)
{
    if (!C.batch_len) return;
    if (R.ws.fd >= 0 && !ws_send_frame(&R.ws, 2, C.batch, C.batch_len)) colo_log("online co-op: packets to the room didn't go\n");
    C.batch_len = 0;
}

/* a message of the room's: each packet in it to the game */
static void coop_deliver(const unsigned char* m, size_t len)
{
    for (size_t at = 0; at + 2 <= len;) {
        const size_t size = (size_t)m[at] << 8 | m[at + 1];
        if (at + 2 + size > len) break;
        if (C.have_game) sendto(C.udp, m + at + 2, size, 0, (struct sockaddr*)&C.game, sizeof C.game);
        C.down++;
        at += 2 + size;
    }
}

static void coop_text(const char* msg)
{
    char type[32] = {0}, who[64] = "";
    jstr(jfield(msg, "type"), type, sizeof type);
    jstr(jfield(msg, "name"), who, sizeof who);
    const char* other = C.hosting ? "the other player" : "the host";
    if (!strcmp(type, "peer-lost")) colo_log("online co-op: %s's connection dropped: they have a minute to come back\n", other);
    else if (!strcmp(type, "peer")) colo_log("online co-op: %s is playing with you\n", who[0] ? who : other);
    else if (!strcmp(type, "left")) colo_log("online co-op: %s has left\n", other);
    else if (!strcmp(type, "listed")) colo_log("online co-op: the room is %s\n", strstr(msg, "true") ? "in the public lobby" : "private");
}

static void live_answer(const char* line, const char* data);
static void* coop_relay(void* arg)
{
    (void)arg;
    colo_switch_net_thread("co-op relay");
    unsigned char packet[2048];
    u64 pinged = now_ms(), asked = 0, told = now_ms(), beat = now_ms(), rtt_sum = 0, rtt_max = 0, rtt_n = 0;
    exit_lock(1);
    while (!quitting && !C.stop) {
        /* the game's packets, and the room's messages: whichever comes first */
        struct pollfd p[2] = { { C.udp, POLLIN, 0 }, { R.ws.fd, POLLIN, 0 } };
        int wait = C.batch_len ? (int)(COOP_BATCH_MS - (now_ms() - C.batch_at)) : 50;
        if (wait < 0) wait = 0;
        if (mbedtls_ssl_get_bytes_avail(&R.ws.ssl)) { p[1].revents = POLLIN; wait = 0; poll(p, 1, 0); }
        else poll(p, 2, wait);
        if (p[0].revents & POLLIN) {
            for (;;) {
                struct sockaddr_in from; socklen_t from_len = sizeof from;
                const int n = (int)recvfrom(C.udp, packet, sizeof packet, MSG_DONTWAIT, (struct sockaddr*)&from, &from_len);
                if (n <= 0) break;
                if (from.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) continue;
                if (C.hosting && from.sin_port != C.game.sin_port) continue;   /* a host's packets: its game's only */
                C.game = from; C.have_game = 1;   /* the joining game, whichever port it took */
                if (C.batch_len + (size_t)n + 2 > sizeof C.batch) coop_flush();
                if (!C.batch_len) C.batch_at = now_ms();
                C.batch[C.batch_len++] = (unsigned char)(n >> 8);
                C.batch[C.batch_len++] = (unsigned char)n;
                memcpy(C.batch + C.batch_len, packet, (size_t)n);
                C.batch_len += (size_t)n;
                C.up++;
            }
        }
        if (C.batch_len && now_ms() - C.batch_at >= COOP_BATCH_MS) coop_flush();
        if (p[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            int closed;
            const char* msg = ws_read(&R.ws, &closed);
            if (closed) {
                colo_log("online co-op: the room closed the connection\n");
                if (C.hosting && !C.stop) live_answer("coop-closed", "");   /* (the game stops hosting) */
                break;
            }
            if (msg && R.ws.in.op == 2) coop_deliver((const unsigned char*)msg, R.ws.in.len);
            else if (msg && !strcmp(msg, "pong")) {   /* the room server's round trip, as this console sees it */
                const u64 rtt = now_ms() - pinged;
                rtt_sum += rtt; rtt_n++; if (rtt > rtt_max) rtt_max = rtt;
            } else if (msg) coop_text(msg);
        }
        if (now_ms() - pinged >= 5000) { pinged = now_ms(); ws_send_text(&R.ws, "ping"); }   /* (every 5 s: the round trip's measure) */
        /* a listed room says it's still there (src/coop-relay.js syncHeartbeat, HEARTBEAT_EVERY) */
        if (!C.listed_told) {   /* (src/coop-relay.js setListed) */
            C.listed_told = 1;
            ws_send_text(&R.ws, C.listed ? "{\"type\":\"listed\",\"listed\":true}" : "{\"type\":\"listed\",\"listed\":false}");
        }
        if (C.hosting && C.listed && now_ms() - beat >= 45000) { beat = now_ms(); ws_send_text(&R.ws, "{\"type\":\"heartbeat\"}"); }
        if (now_ms() - told >= 60000) {
            told = now_ms();
            colo_log("online co-op: %llu packets to the room, %llu from it; the room server's round trip %llu ms (most %llu)\n",
                     (unsigned long long)C.up, (unsigned long long)C.down, (unsigned long long)(rtt_n ? rtt_sum / rtt_n : 0), (unsigned long long)rtt_max);
            rtt_sum = rtt_max = rtt_n = 0;
        }
        /* closed from the HOME menu (as the battle's relay): leave the room first */
        if (now_ms() - asked >= 250) {
            asked = now_ms();
            u32 m;
            while (R_SUCCEEDED(appletGetMessage(&m)))
                if (m == AppletMessage_ExitRequest) {
                    colo_log("online co-op: the game is closed from the HOME menu\n");
                    room_leave();
                    quitting = 1;
                    exit_lock(0);
                }
        }
    }
    return NULL;
}

/* a UDP socket of this console only (127.0.0.1), on a free port: its port */
static int local_udp(int* fd)
{
    *fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in at = {0};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t at_len = sizeof at;
    if (*fd < 0 || bind(*fd, (struct sockaddr*)&at, sizeof at) || getsockname(*fd, (struct sockaddr*)&at, &at_len)) return 0;
    return ntohs(at.sin_port);
}

/* A co-op room for this console's story, as src/coop-relay.js host does: the room's code (as shown: "KQ7-M2D"), and a
 * free port of this console only for the game to host on (COLO_MULTIPLAYER_LOCAL), its packets to the room and the
 * room's to it (coop_relay). 0 with why when there's no room; R.ws is then closed. */
static int coop_open(char* shown, int* game_port, char* build, char* name, char* why, size_t why_size)
{
    static int once;
    if (!once) { once = 1; own_sockets = R_SUCCEEDED(socketInitializeDefault()); atexit(online_exit); }
    coop_mode = 1;
    C.hosting = 1;

    char esc_name[160];
    const int xd = COLO_XD;
    colo_coop_build(xd, build, 72);
    const char* nm = getenv("COLO_ONLINE_NAME");
    snprintf(name, 64, "%s", nm && *nm ? nm : "Switch");
    jescape(esc_name, sizeof esc_name, name);
    const char* launcher = lnc_str.launcher_version;
    if (launcher && *launcher == 'v') launcher++;

    colo_log("online co-op: hosting as %s (build %s%s)\n", name, build, C.listed ? ", in the public lobby" : "");
    char server_why[160];
    if (!ws_open(&R.ws, "/v1/coop/new", server_why, sizeof server_why)) { snprintf(why, why_size, "The room server: %s", server_why); return 0; }
    /* the room's first word: its code */
    char code[16] = "";
    for (const u64 until = now_ms() + REPLY_WAIT_MS; !code[0] && now_ms() < until;) {
        if (!ws_readable(&R.ws, 200)) continue;
        int closed;
        const char* msg = ws_read(&R.ws, &closed);
        if (closed) { snprintf(why, why_size, "The room server closed the room."); ws_close(&R.ws); return 0; }
        if (!msg || R.ws.in.op != 1) continue;
        char type[32] = {0};
        jstr(jfield(msg, "type"), type, sizeof type);
        if (!strcmp(type, "room")) jstr(jfield(msg, "code"), code, sizeof code);
    }
    if (strlen(code) != 6) { snprintf(why, why_size, "The room server didn't open a room."); ws_close(&R.ws); return 0; }
    /* its Pokemon and battle rules, as src/together.js pokemonRules: a joining launcher makes its game's with them
     * (withHostPokemon). The later generations' file is sd-extras.js's, named for them ("rules4-pokemon4.bin"). */
    const char* packs = getenv("COLO_POKEMON_PACKS");
    const char* base = packs ? strrchr(packs, '/') : NULL;
    base = base ? base + 1 : packs ? packs : "";
    const char* rules_at = strstr(base, "rules");
    const int rules = rules_at && atoi(rules_at + 5) > 3 ? atoi(rules_at + 5) : 3, pokemon4 = strstr(base, "pokemon4") != NULL;
    colo_log("online co-op: the story's battle rules are Generation %d's%s\n", rules, pokemon4 ? ", with Generation 4 Pokemon" : "");
    char text[768];
    snprintf(text, sizeof text, "{\"type\":\"hello\",\"protocol\":%d,\"name\":\"%s\",\"game\":\"%s\",\"build\":\"%s\",\"version\":\"Switch\",\"launcher\":\"%s\",\"listed\":%s,"
             "\"pokemon\":{\"battleRules\":%d,\"generationPokemon\":[%s],\"mechanicChanges\":{},\"learnsets\":\"auto\",\"fairyType\":false}}",
             COOP_PROTOCOL, esc_name, xd ? "xd" : "colosseum", build, launcher ? launcher : "", C.listed ? "true" : "false", rules, pokemon4 ? "4" : "");
    ws_send_text(&R.ws, text);

    /* the game's port (free: a socket bound there and let go, as src/coop-relay.js freePort), and this relay's */
    int probe;
    *game_port = local_udp(&probe);
    if (probe >= 0) close(probe);
    if (!*game_port || !local_udp(&C.udp)) {
        if (C.udp >= 0) { close(C.udp); C.udp = -1; }
        snprintf(why, why_size, "No local port for the game.");
        room_leave();
        return 0;
    }
    R.listen_fd = C.udp;   /* (online_exit closes it) */
    memset(&C.game, 0, sizeof C.game);
    C.game.sin_family = AF_INET;
    C.game.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    C.game.sin_port = htons((u16)*game_port);
    C.have_game = 1;
    C.up = C.down = 0;
    C.batch_len = 0;
    snprintf(shown, 8, "%.3s-%.3s", code, code + 3);
    colo_log("online co-op: hosting, the co-op code is %s; the game hosts on port %d\n", shown, *game_port);
    return 1;
}

/* COLO_COOP_HOST=1: this console hosts its story from the start (the launcher's Co-op page). COLO_COOP_LISTED=1: in
 * the public lobby. */
static void coop_host(void)
{
    C.listed = getenv("COLO_COOP_LISTED") && !strcmp(getenv("COLO_COOP_LISTED"), "1");
    char shown[8], build[72], name[64], why[200], port_text[8];
    int game_port;
    if (!coop_open(shown, &game_port, build, name, why, sizeof why)) colo_fatal("online co-op: %s\n", why);
    snprintf(port_text, sizeof port_text, "%d", game_port);
    /* as src/together.js environment does for a host */
    setenv("COLO_MULTIPLAYER", "host", 1);
    setenv("COLO_MULTIPLAYER_NAME", name, 1);
    setenv("COLO_MULTIPLAYER_PORT", port_text, 1);
    setenv("COLO_MULTIPLAYER_LOCAL", "1", 1);
    setenv("COLO_MULTIPLAYER_CODE", shown, 1);
    if (C.listed) setenv("COLO_MULTIPLAYER_LISTED", "1", 1);
    setenv("COLO_GAME_VERSION", build, 1);
    if (pthread_create(&relay_thread, NULL, coop_relay, NULL)) colo_fatal("online co-op: the relay couldn't start\n");
    relay_running = 1;
}

/* ---- hosting from inside the game (START -> Settings -> Co-op, or the pause menu's Host Online Game): the PC
 * launcher's src/together.js part. The game asks over the launcher link there; on the Switch no launcher runs beside
 * the game, so host/netcoop.c asks here (port patch 89): colo_switch_coop_send takes its coop-host, coop-listed and
 * coop-stop, and colo_switch_coop_poll gives it the launcher's answers (coop-hosted, coop-error, coop-closed) on the
 * game's thread. The room is opened on a thread of its own: the room server can take seconds. */
static pthread_mutex_t live_lock = PTHREAD_MUTEX_INITIALIZER;
static char live_line[160], live_data[64];
static int live_ready, live_opening;
static pthread_t live_opener;

static void live_answer(const char* line, const char* data)
{
    pthread_mutex_lock(&live_lock);
    snprintf(live_line, sizeof live_line, "%s", line);
    snprintf(live_data, sizeof live_data, "%s", data ? data : "");
    live_ready = 1;
    pthread_mutex_unlock(&live_lock);
}

/* the room's relay stopped and joined, its room left (also one the room server closed); the console exits freely */
static void live_close(void)
{
    C.stop = 1;
    if (live_opening) { pthread_join(live_opener, NULL); live_opening = 0; }
    if (relay_running) { pthread_join(relay_thread, NULL); relay_running = 0; }
    room_leave();
    if (C.udp >= 0) { close(C.udp); C.udp = -1; }
    R.listen_fd = -1;
    C.have_game = 0;
    C.hosting = 0;
    coop_mode = 0;
    exit_lock(0);
    pthread_mutex_lock(&live_lock);
    live_ready = 0;   /* (an answer the game no longer waits for) */
    pthread_mutex_unlock(&live_lock);
}

static void* live_open(void* arg)
{
    (void)arg;
    char shown[8], build[72], name[64], why[200], line[160];
    int game_port;
    if (!coop_open(shown, &game_port, build, name, why, sizeof why)) {
        colo_log("online co-op: %s\n", why);
        coop_mode = 0; C.hosting = 0;
        live_answer("coop-error", why);
        return NULL;
    }
    if (C.stop) { room_leave(); return NULL; }   /* (stopped while the room opened: live_close leaves the rest) */
    if (pthread_create(&relay_thread, NULL, coop_relay, NULL)) {
        room_leave();
        live_answer("coop-error", "The relay couldn't start.");
        return NULL;
    }
    relay_running = 1;
    snprintf(line, sizeof line, "coop-hosted code=%s port=%d build=%s listed=%d", shown, game_port, build, C.listed);
    live_answer(line, name);
    return NULL;
}

int colo_switch_coop_send(const char* text)
{
    if (!strncmp(text, "coop-host", 9) && (text[9] == ' ' || !text[9])) {
        live_close();   /* (a room before this one, closed by the room server) */
        C.listed = strstr(text, "listed=1") != NULL;
        C.stop = 0;
        if (pthread_create(&live_opener, NULL, live_open, NULL)) return 0;
        live_opening = 1;
        return 1;
    }
    if (!strncmp(text, "coop-listed", 11)) {   /* (the relay's thread tells the room: it owns R.ws) */
        C.listed = strstr(text, "listed=1") != NULL;
        C.listed_told = 0;
        return 1;
    }
    if (!strcmp(text, "coop-stop")) { live_close(); return 1; }
    return 0;   /* (coop-copy: no clipboard on the Switch) */
}

int colo_switch_coop_poll(char* line, size_t line_size, char* data, size_t data_size)
{
    if (!live_ready) return 0;
    pthread_mutex_lock(&live_lock);
    snprintf(line, line_size, "%s", live_line);
    snprintf(data, data_size, "%s", live_data);
    live_ready = 0;
    pthread_mutex_unlock(&live_lock);
    if (strncmp(line, "coop-closed", 11) && live_opening)   /* (the opener's answer: it has ended) */ { pthread_join(live_opener, NULL); live_opening = 0; }
    return 1;
}

/* The SD card's later generations' file for the host's battle rules and Pokemon (as launcher.c generations_file names
 * sd-extras.js's), with the player's own Move Relearner when there is one with it: 1 and the file ("none": without
 * any), or 0 and the file that isn't there. */
static int host_generations(const ColoCoopRoom* r, char* out, size_t n)
{
    char name[48] = "";
    struct stat st;
    if (r->battle_rules > 3) snprintf(name, sizeof name, "rules%d", r->battle_rules);
    if (r->pokemon4) snprintf(name + strlen(name), sizeof name - strlen(name), "%spokemon4", name[0] ? "-" : "");
    const char* own = getenv("COLO_POKEMON_PACKS");
    if (own && strstr(own, "relearner")) {
        snprintf(out, n, ORRE_DIR "/generations/%s%srelearner.bin", name, name[0] ? "-" : "");
        if (stat(out, &st) == 0) return 1;
    }
    if (!name[0]) { snprintf(out, n, "none"); return 1; }
    snprintf(out, n, ORRE_DIR "/generations/%s.bin", name);
    return stat(out, &st) == 0;
}

/* COLO_COOP_JOIN=<code>: the friend's co-op room joined before the game boots, as src/coop-relay.js join does; the game
 * then joins the room's port as the host's (COLO_MULTIPLAYER=join). A room that can't be joined stops with why. */
static void coop_join(const char* input)
{
    char code[8];
    if (!parse_code(input, code)) colo_fatal("online co-op: \"%s\" isn't a co-op code (one looks like KQ7-M2D)\n", input);
    own_sockets = R_SUCCEEDED(socketInitializeDefault());
    atexit(online_exit);
    coop_mode = 1;

    char build[72], why[200], name[64], esc_name[160], path[64];
    const int xd = COLO_XD;
    colo_coop_build(xd, build, sizeof build);
    const char* nm = getenv("COLO_ONLINE_NAME");
    snprintf(name, sizeof name, "%s", nm && *nm ? nm : "Switch");
    jescape(esc_name, sizeof esc_name, name);
    const char* launcher = lnc_str.launcher_version;
    if (launcher && *launcher == 'v') launcher++;

    ColoCoopRoom info;
    if (!colo_coop_room(code, &info, why, sizeof why)) colo_fatal("online co-op: %.3s-%.3s: %s\n", code, code + 3, why);
    const char* no = colo_coop_fit(&info, xd, why, sizeof why);
    if (no) colo_fatal("online co-op: %.3s-%.3s: %s\n", code, code + 3, no);

    colo_log("online co-op: joining %s's story %.3s-%.3s as %s (build %s)\n", info.host, code, code + 3, name, build);
    snprintf(path, sizeof path, "/v1/coop/%s/join", code);
    if (!ws_open(&R.ws, path, why, sizeof why)) colo_fatal("online co-op: %.3s-%.3s: %s\n", code, code + 3, why);
    /* the room's first word (its code), then the hello, then the host: in, or turned away */
    int in = 0, room = 0;
    for (const u64 until = now_ms() + REPLY_WAIT_MS * 2; !in && now_ms() < until;) {
        if (!ws_readable(&R.ws, 200)) continue;
        int closed;
        const char* msg = ws_read(&R.ws, &closed);
        if (closed) colo_fatal("online co-op: %.3s-%.3s closed the connection (the host may have stopped hosting)\n", code, code + 3);
        if (!msg || R.ws.in.op != 1) continue;
        char type[32] = {0};
        jstr(jfield(msg, "type"), type, sizeof type);
        if (!strcmp(type, "room") && !room) {
            room = 1;
            char text[512];
            snprintf(text, sizeof text, "{\"type\":\"hello\",\"protocol\":%d,\"name\":\"%s\",\"game\":\"%s\",\"build\":\"%s\",\"version\":\"Switch\",\"launcher\":\"%s\"}",
                     COOP_PROTOCOL, esc_name, xd ? "xd" : "colosseum", build, launcher ? launcher : "");
            ws_send_text(&R.ws, text);
        } else if (!strcmp(type, "peer")) in = 1;
        else if (!strcmp(type, "refused")) {
            char reason[32] = "?";
            jstr(jfield(msg, "reason"), reason, sizeof reason);
            colo_fatal("online co-op: %.3s-%.3s turned this game away (%s): %s\n", code, code + 3, reason,
                       !strcmp(reason, "game") ? "that story is on the other game"
                       : !strcmp(reason, "version") ? "the host has another build of the game: both players need the very same one"
                       : !strcmp(reason, "launcher") ? "the host's launcher plays co-op another way" : "see the reason");
        }
    }
    if (!in) colo_fatal("online co-op: %.3s-%.3s: the host didn't answer\n", code, code + 3);
    colo_log("online co-op: in %s's story\n", info.host);

    /* the console's port the game joins */
    C.udp = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in at = {0};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    at.sin_port = 0;
    socklen_t at_len = sizeof at;
    if (C.udp < 0 || bind(C.udp, (struct sockaddr*)&at, sizeof at) || getsockname(C.udp, (struct sockaddr*)&at, &at_len))
        colo_fatal("online co-op: no local port for the game\n");
    R.listen_fd = C.udp;   /* (online_exit closes it) */
    char address[32];
    snprintf(address, sizeof address, "127.0.0.1:%u", (unsigned)ntohs(at.sin_port));
    /* as src/together.js environment does for a joiner */
    setenv("COLO_MULTIPLAYER", "join", 1);
    setenv("COLO_MULTIPLAYER_NAME", name, 1);
    setenv("COLO_MULTIPLAYER_ADDRESS", address, 1);
    setenv("COLO_GAME_VERSION", build, 1);
    /* The guest plays by the host's rules only (the user, 2026-12-09): its own later generations and their battle
     * rules (launcher.env's packs file) would have its battles draw otherwise than the host's, and they parted at the
     * first turn ("draws 6 here, 2 there", the guest only following the host's battle). The host's game says what it
     * has only once it plays (netcoop.c K_RULES, the number of its Pokemon): the first join is without any, and a host
     * with more starts this game again with them (colo_switch_coop_species, COLO_COOP_PACKS). */
    if (info.pokemon_known && !getenv("COLO_COOP_PACKS")) {
        char f[320];
        if (info.unsupported[0])
            colo_log("online co-op: the host plays with %s, which the Switch has no file for: battles that part follow the host's\n", info.unsupported);
        else if (!host_generations(&info, f, sizeof f))
            colo_log("online co-op: the host plays with Generation %d battle rules%s, and %s isn't on the SD card (switch-port/sd-extras.js)\n",
                     info.battle_rules, info.pokemon4 ? " and Generation 4 Pokemon" : "", f);
        else {
            colo_log("online co-op: the host plays with Generation %d battle rules%s: so does this game\n", info.battle_rules,
                     info.pokemon4 ? " and Generation 4 Pokemon" : "");
            setenv("COLO_COOP_PACKS", f, 1);   /* (and the game isn't started again for them: colo_switch_coop_species) */
        }
    }
    const char* host_packs = getenv("COLO_COOP_PACKS");
    if (host_packs && *host_packs && strcmp(host_packs, "none")) {
        setenv("COLO_POKEMON_PACKS", host_packs, 1);
        colo_log("online co-op: the host's Pokemon and battle rules: %s\n", host_packs);
    } else {
        if (getenv("COLO_POKEMON_PACKS")) colo_log("online co-op: the player's Pokemon packs and battle rules are left out for the host's game\n");
        unsetenv("COLO_POKEMON_PACKS");
    }
    colo_log("online co-op: the game joins on %s\n", address);
    if (pthread_create(&relay_thread, NULL, coop_relay, NULL)) colo_fatal("online co-op: the relay couldn't start\n");
    relay_running = 1;
}

/* ------------------------------------------------------------------ a replay played (src/replays.js ReplaySession)
 * COLO_REPLAY=<file>: the game plays the saved battle as a spectator's game plays a room's (host/replay.c): `replay
 * TURNS`, the start a watcher's game is sent, then every line at once; it says which turn it is at. A turn ahead is
 * played fast to (seek); one already played, or the set's next game, starts the game again (a battle can't go back):
 * launcher.env with COLO_REPLAY_GAME, _SEEK and _SPEED, and the game itself again by the Homebrew loader, as the
 * launcher's restart does (launcher.go). */
static void game_port(void);
static struct { char* text; const char* game; int index, ngames, turns, turn, seek, speed, over; char file[320]; } P;

static void replay_relaunch(int index, int seek)
{
    /* shortcut: the game can't start itself again on the Switch yet: its exit left its threads, the GPU and its code
     * memory live in the Homebrew loader's process, which loaded the NRO again over them and froze the whole console
     * (HW 2026-12-12). Until the game can shut down cleanly, going back and a set's next game are left out. */
    colo_log("replay: game %d turn %d needs the game started again, which the Switch can't do yet\n", index + 1, seek);
    return;
    if (!envHasNextLoad()) { colo_log("replay: can't start the game again here (no Homebrew loader)\n"); return; }
    char env[8192] = ""; size_t n = 0;
    FILE* f = fopen(COLO_SWITCH_DIR "/launcher.env", "r");
    if (f) {
        char l[512];
        while (fgets(l, sizeof l, f))
            if (strncmp(l, "COLO_REPLAY_", 12) && n + strlen(l) < sizeof env - 200) n += (size_t)snprintf(env + n, sizeof env - n, "%s", l);
        fclose(f);
    }
    snprintf(env + n, sizeof env - n, "COLO_REPLAY_GAME=%d\nCOLO_REPLAY_SEEK=%d\nCOLO_REPLAY_SPEED=%d\n", index, seek, P.speed);
    f = fopen(COLO_SWITCH_DIR "/launcher.env", "w");
    if (!f || fputs(env, f) < 0) { if (f) fclose(f); colo_log("replay: can't write launcher.env\n"); return; }
    fclose(f);
    f = fopen(COLO_SWITCH_DIR "/launcher.go", "w");
    if (f) fclose(f);
    char self[256];
    snprintf(self, sizeof self, COLO_SWITCH_DIR "/%s", COLO_XD ? "xd.nro" : "colosseum.nro");
    envSetNextLoad(self, self);
    colo_log("replay: the game starts again, at game %d turn %d\n", index + 1, seek);
    to_game("quit");   /* (the game closes at once: host/replay.c) */
}

static void replay_game_line(const char* line)
{
    char word[16] = "";
    int number = -1;
    sscanf(line, "%15s %d", word, &number);
    if (!strcmp(word, "turn") && number >= 0) {
        P.turn = number;
        if (P.seek <= number) P.seek = 0;
        /* a battle saved before its end: the game ends it where its lines do */
        char reason[16] = "";
        jstr(jfield(jfield(P.game, "result"), "reason"), reason, sizeof reason);
        if (number >= P.turns && strcmp(reason, "over")) to_game("left");
    } else if (!strcmp(word, "goto") && number >= 0) {
        const int target = number > P.turns ? P.turns : number;
        if (target > P.turn && !P.over) { P.seek = target; to_game("seek %d", target); }
        /* back while a seek runs: the seek stops at the turn it is at (going back itself needs replay_relaunch) */
        else if (P.seek > P.turn) { P.seek = 0; to_game("seek %d", P.turn); }
        else replay_relaunch(P.index, target);
    } else if (!strcmp(word, "speed") && number > 0) P.speed = number;
    else if (!strcmp(word, "desync")) colo_log("replay: the game no longer agreed with the replay at turn %d (another version of the game?)\n", P.turn);
    else if (!strcmp(word, "end")) {
        P.over = 1;
        colo_log("replay: game %d ended, winner side %d\n", P.index + 1, number);
        if (P.index + 1 < P.ngames) replay_relaunch(P.index + 1, 0);
    }
}

static void* replay_relay(void* arg)
{
    (void)arg;
    colo_switch_net_thread("replay");
    while (!quitting && R.game_fd < 0) {
        struct pollfd p = { R.listen_fd, POLLIN, 0 };
        if (poll(&p, 1, 100) > 0) R.game_fd = accept(R.listen_fd, NULL, NULL);
    }
    if (quitting) return NULL;
    { int on = 1; setsockopt(R.game_fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on); }
    /* what the game is sent as it starts (prepareGame) */
    const char* start = jfield(P.game, "start");
    to_game("replay %d", P.turns);
    R.side = 2;   /* WATCHING */
    game_start_lines(start);
    if (P.seek > 0) to_game("seek %d", P.seek);
    if (P.speed != 10) to_game("speed %d", P.speed);
    int count = 0;
    for (const char* e = jnext(jfield(P.game, "lines"), NULL); e; e = jnext(jfield(P.game, "lines"), e)) {
        const char* side = jnext(e, NULL);
        long long sd = -1; char line[ONLINE_LINE];
        if (!jint(side, &sd) || (sd != 0 && sd != 1) || !jstr(jnext(e, side), line, sizeof line)) continue;
        to_game("from %lld %s", sd, line);
        count++;
    }
    colo_log("replay: game %d of %d, %d turns, %d lines%s\n", P.index + 1, P.ngames, P.turns, count, P.seek ? " (going to a turn)" : "");
    while (!quitting) {
        struct pollfd p = { R.game_fd, POLLIN, 0 };
        if (poll(&p, 1, 100) <= 0) continue;
        char buf[1024];
        const int n = (int)recv(R.game_fd, buf, sizeof buf, 0);
        if (n <= 0) { colo_log("replay: the game closed its connection\n"); break; }
        for (int i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                R.partial[R.partial_len] = 0;
                if (R.partial_len) replay_game_line(R.partial);
                R.partial_len = 0;
            } else if (buf[i] != '\r' && R.partial_len < ONLINE_LINE - 1) R.partial[R.partial_len++] = buf[i];
        }
    }
    return NULL;
}

static void replay_play(const char* file)
{
    snprintf(P.file, sizeof P.file, "%s", file);
    P.text = read_whole(file, REPLAY_MAX_BYTES);
    if (!P.text) colo_fatal("replay: %s can't be read\n", file);
    const char* no = replay_unplayable(P.text, COLO_XD);
    if (no) colo_fatal("replay: this replay %s\n", no);
    const char* idx = getenv("COLO_REPLAY_GAME"), *seek = getenv("COLO_REPLAY_SEEK"), *speed = getenv("COLO_REPLAY_SPEED");
    P.index = idx ? atoi(idx) : 0;
    P.seek = seek ? atoi(seek) : 0;
    P.speed = speed && atoi(speed) > 0 ? atoi(speed) : 10;
    const char* games = jfield(P.text, "games");
    for (const char* g = jnext(games, NULL); g; g = jnext(games, g)) { if (P.ngames == P.index) P.game = g; P.ngames++; }
    if (!P.game) { P.index = 0; P.game = jnext(games, NULL); }
    if (!P.game) colo_fatal("replay: this replay has no battle in it\n");
    P.turns = replay_turns(jfield(P.game, "lines"));
    cross_room = jbool(jfield(P.text, "cross"));
    colo_log("replay: %s\n", file);
    own_sockets = R_SUCCEEDED(socketInitializeDefault());
    atexit(online_exit);
    game_port();
    if (pthread_create(&relay_thread, NULL, replay_relay, NULL)) colo_fatal("replay: the relay couldn't start\n");
    relay_running = 1;
}

/* Readies the online battle of COLO_ONLINE_JOIN before the game boots: the local port the game's online code connects
 * to (COLO_ONLINE), and the relay's thread. The room is joined only once the game has connected, after its shader
 * loading and boot: joined before, the room started the battle at once, and the other player's game was in it while
 * this one still loaded (the user, 2026-12-09). The game waits for the room's lines at the title floor
 * (host/online.c colo_online_title). Called by main.c once the launcher says Play. */
static void replay_play(const char* file);
void colo_switch_online_join(void)
{
    const char* replay = getenv("COLO_REPLAY");
    if (replay && *replay) { replay_play(replay); return; }
    const char* coop = getenv("COLO_COOP_JOIN");
    if (coop && *coop) { coop_join(coop); return; }
    const char* host = getenv("COLO_COOP_HOST");
    if (host && !strcmp(host, "1")) { coop_host(); return; }
    const char* input = getenv("COLO_ONLINE_JOIN");
    const char* watch = getenv("COLO_ONLINE_WATCH");
    if (watch && *watch && !(input && *input)) { input = watch; watching = 1; }
    const char* host_battle = getenv("COLO_ONLINE_HOST");
    hosting = host_battle && !strcmp(host_battle, "1") && !(input && *input);
    if (!hosting && (!input || !*input)) return;
    if (!hosting && !parse_code(input, R.code)) colo_fatal("online: \"%s\" isn't a room code (one looks like KQ7-M2D)\n", input);
    /* main.c leaves the sockets closed when nxlink isn't listening (an error here means they're open, and its own
     * atexit closes them); those opened here close in online_exit, which runs before that one (atexit's order) */
    own_sockets = R_SUCCEEDED(socketInitializeDefault());
    atexit(online_exit);
    game_port();
    if (pthread_create(&relay_thread, NULL, relay, NULL)) colo_fatal("online: the relay couldn't start\n");
    relay_running = 1;
}

/* the local port the game's online code connects to (COLO_ONLINE), and the game started as the PC launcher starts an
 * online one (or a replay's) */
static void game_port(void)
{
    R.listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in at = {0};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int port = GAME_PORT;
    for (; port < GAME_PORT + 16; port++) {
        at.sin_port = htons((u16)port);
        if (!bind(R.listen_fd, (struct sockaddr*)&at, sizeof at)) break;
    }
    if (port >= GAME_PORT + 16 || listen(R.listen_fd, 1)) colo_fatal("online: no local port for the game\n");
    char port_text[8];
    snprintf(port_text, sizeof port_text, "%d", port);
    setenv("COLO_ONLINE", port_text, 1);
    /* as the PC launcher starts an online game (src/main.js): no memory card and no movies. With the card,
     * Colosseum's boot goes the save's way and never comes to the title the battle starts from: a black screen */
    setenv("COLO_NOCARD", "1", 1);
    setenv("COLO_SKIP_MOVIES", "1", 1);
    /* An online battle plays the room's battle rules and Pokemon, never the player's own (src/main.js
     * prepareBattleRules): both games must have the same, or they part at the first turn. The launcher chose the
     * room's file (COLO_ONLINE_PACKS, from switch-port/sd-extras.js's); a room on the GameCube's rules has none. */
    const char* packs = getenv("COLO_ONLINE_PACKS");
    if (getenv("COLO_POKEMON_PACKS")) colo_log("online: the player's Pokemon packs and battle rules are left out for the room's\n");
    if (packs && *packs) { setenv("COLO_POKEMON_PACKS", packs, 1); colo_log("online: the room's battle rules: %s\n", packs); }
    else unsetenv("COLO_POKEMON_PACKS");
}
#endif /* ORRE_LAUNCHER */
#endif
