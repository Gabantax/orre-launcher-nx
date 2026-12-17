/* What the room server (and a file server) sends, read where it lies: JSON without allocation, the head of an HTTP answer,
 * and WebSocket frames. All of it is data from the network, so it is kept apart from the sockets and TLS (no mbedtls, no
 * libnx): launcher/test/swonline-parser-test.sh compiles this header alone and fuzzes it on a PC. Header-only, used by
 * swonline.c only. Every reader stops at its buffer's end and at a NUL, and every writer NUL-ends what it fills. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ------------------------------------------------------------------ JSON, read where it lies */

#define JSON_DEPTH 64   /* nesting jskip follows: a reply of "[[[[..." must not run the stack out (it recurses) */

static inline const char* jws(const char* p) { while (p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; return p; }

static inline const char* jskip_at(const char* p, int depth)
{
    p = jws(p);
    if (!p || !*p || depth > JSON_DEPTH) return NULL;
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
        return *p ? p + 1 : NULL;
    }
    if (*p == '{' || *p == '[') {
        const char close = *p == '{' ? '}' : ']';
        p = jws(p + 1);
        if (*p == close) return p + 1;
        for (;;) {
            if (close == '}') {   /* a key, then its value */
                p = jskip_at(p, depth + 1);
                p = jws(p);
                if (!p || *p != ':') return NULL;
                p++;
            }
            p = jskip_at(p, depth + 1);
            p = jws(p);
            if (!p) return NULL;
            if (*p == ',') { p = jws(p + 1); continue; }
            return *p == close ? p + 1 : NULL;
        }
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\r' && *p != '\n' && *p != '\t') p++;
    return p;
}

/* past one value: a string, a number, true/false/null, an array or an object; NULL if it is cut off or nested too deep */
static inline const char* jskip(const char* p) { return jskip_at(p, 0); }

/* an object's value for key, or NULL */
static inline const char* jfield(const char* obj, const char* key)
{
    const char* p = jws(obj);
    if (!p || *p != '{') return NULL;
    p = jws(p + 1);
    const size_t n = strlen(key);
    while (p && *p == '"') {
        const char* k = p + 1;
        const char* after = jskip(p);
        if (!after) return NULL;
        const int match = (size_t)(after - 1 - k) == n && !memcmp(k, key, n);
        p = jws(after);
        if (!p || *p != ':') return NULL;
        const char* value = jws(p + 1);
        if (match) return value;
        p = jws(jskip(value));
        if (!p || *p != ',') return NULL;
        p = jws(p + 1);
    }
    return NULL;
}

/* a whole number up to 2^53 (a double's exact range: strtod reads it, and nan, inf and 1e999 are none) */
static inline int jint(const char* v, long long* out)
{
    v = jws(v);
    if (!v || (*v != '-' && (*v < '0' || *v > '9'))) return 0;
    char* end;
    const double d = strtod(v, &end);
    if (end == v || !(d > -9007199254740992.0 && d < 9007199254740992.0) || d != (double)(long long)d) return 0;
    *out = (long long)d;
    return 1;
}

static inline int jbool(const char* v) { v = jws(v); return v && !strncmp(v, "true", 4); }

static inline void put_utf8(char** o, char* end, unsigned c)
{
    char b[4]; int n;
    if (!c) return;   /* (a NUL would end the string early) */
    if (c < 0x80) { b[0] = (char)c; n = 1; }
    else if (c < 0x800) { b[0] = (char)(0xC0 | c >> 6); b[1] = (char)(0x80 | (c & 0x3F)); n = 2; }
    else { b[0] = (char)(0xE0 | c >> 12); b[1] = (char)(0x80 | ((c >> 6) & 0x3F)); b[2] = (char)(0x80 | (c & 0x3F)); n = 3; }
    for (int i = 0; i < n && *o < end; i++) *(*o)++ = b[i];
}

/* a string's text, unescaped, cut to size-1 bytes; 0 if v isn't a string */
static inline int jstr(const char* v, char* out, size_t size)
{
    v = jws(v);
    if (!v || *v != '"' || !size) return 0;
    char* o = out; char* end = out + size - 1;
    for (v++; *v && *v != '"'; v++) {
        unsigned c = (unsigned char)*v;
        if (c == '\\' && v[1]) {
            v++;
            switch (*v) {
            case 'n': c = '\n'; break; case 't': c = '\t'; break; case 'r': c = '\r'; break;
            case 'b': c = '\b'; break; case 'f': c = '\f'; break;
            case 'u': { unsigned u = 0; int i;   /* (up to four hex digits: a quote or a letter ends them, as jskip sees the string) */
                for (i = 1; i <= 4; i++) { const char h = v[i];
                    if (h >= '0' && h <= '9') u = u * 16 + (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') u = u * 16 + (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') u = u * 16 + (unsigned)(h - 'A' + 10);
                    else break; }
                v += i - 1; put_utf8(&o, end, u); continue; }
            default: c = (unsigned char)*v;
            }
        }
        if (o < end) *o++ = (char)c;
    }
    *o = 0;
    return 1;
}

/* an array's next element: first with prev == NULL, after that the element given back before; NULL at the end */
static inline const char* jnext(const char* arr, const char* prev)
{
    const char* p;
    if (!prev) { p = jws(arr); if (!p || *p != '[') return NULL; p = jws(p + 1); return *p == ']' ? NULL : p; }
    p = jws(jskip(prev));
    if (!p || *p != ',') return NULL;
    return jws(p + 1);
}

/* text for a JSON string (quotes, backslashes and control characters escaped) */
static inline void jescape(char* out, size_t size, const char* text)
{
    size_t o = 0;
    for (const unsigned char* p = (const unsigned char*)text; *p && o + 7 < size; p++) {
        if (*p == '"' || *p == '\\') { out[o++] = '\\'; out[o++] = (char)*p; }
        else if (*p < 0x20) o += (size_t)snprintf(out + o, size - o, "\\u%04x", *p);
        else out[o++] = (char)*p;
    }
    out[o] = 0;
}

/* s as one line for the game: a newline or CR in it (a JSON \n in a name, or in a line the other player's game sent) would be a
 * command of its own to the game (start, rules, member ...), so each becomes a space */
static inline void one_line(char* s) { for (; *s; s++) if (*s == '\n' || *s == '\r') *s = ' '; }

/* "KQ7-M2D" or "kq7m2d": the code's six letters and digits, upper case; 0 if it isn't one */
static inline int parse_code(const char* in, char* out)
{
    int n = 0;
    for (; *in && n < 6; in++) {
        if (*in == '-' || *in == ' ') continue;
        char c = (char)(*in >= 'a' && *in <= 'z' ? *in - 32 : *in);
        if (c == 'I' || c == 'L') c = '1';   /* as src/online.js parseRoomCode: the codes have neither, nor O */
        else if (c == 'O') c = '0';
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
        out[n++] = c;
    }
    out[n] = 0;
    return n == 6 && !*in;
}

/* a JSON object's text on its own (a room's rules), "{}" when there is none */
static inline void object_text(const char* obj, char* out, size_t n)
{
    const char* end = obj ? jskip(obj) : NULL;
    size_t len = end && end > obj ? (size_t)(end - obj) : 0;
    if (!len) { snprintf(out, n, "{}"); return; }
    if (len >= n) len = n - 1;
    memcpy(out, obj, len);
    out[len] = 0;
}

/* ------------------------------------------------------------------ HTTP: the head of an answer */

/* An HTTP/1.x answer in buf (len bytes, buf[len] is NUL): its status and where its body starts, NULL if it isn't one. The
 * requests are HTTP/1.0, so the body runs to the connection's end and no Content-Length or chunk size is ever read. */
static inline char* http_split(char* buf, size_t len, int* status)
{
    if (len < 12 || strncmp(buf, "HTTP/1.", 7)) return NULL;
    char* body = strstr(buf, "\r\n\r\n");
    if (!body) return NULL;
    *status = 0;
    for (const char* d = buf + 9; d < buf + 12 && *d >= '0' && *d <= '9'; d++) *status = *status * 10 + (*d - '0');
    return body + 4;
}

/* The Location header of a redirect (the head is buf up to body) into out; 0 when there is none, it is longer than size or
 * holds a control character (it goes into the next request line, and a CR or LF there would add headers of its own). */
static inline int http_location(const char* buf, const char* body, char* out, size_t size)
{
    for (const char* l = strstr(buf, "\r\n"); l && l + 2 < body; l = strstr(l + 2, "\r\n"))
        if (!strncasecmp(l + 2, "Location:", 9)) {
            const char* v = l + 11;
            const char* end = strstr(v, "\r\n");
            if (!end) return 0;
            while (v < end && *v == ' ') v++;
            const size_t n = (size_t)(end - v);
            if (!n || n >= size) return 0;
            for (size_t i = 0; i < n; i++) if ((unsigned char)v[i] < 0x20) return 0;
            memcpy(out, v, n);
            out[n] = 0;
            return 1;
        }
    return 0;
}

/* ------------------------------------------------------------------ WebSocket: one message out of frames */

#define WS_MAX_MESSAGE (8u << 20)   /* a frame, and the fragments of one message together: a server could otherwise grow it without end */

typedef struct {
    char* frame;                  /* the message's text being put together (fragments), NUL ended */
    size_t frame_len, frame_cap;
    int open;                     /* fragments of a message have come, its last one not yet */
    int op;                       /* the last message given: 1 text, 2 binary (co-op's packets) */
    size_t len;                   /* and its length */
} WsMsg;

typedef int (*WsRead)(void* ctx, void* data, size_t len);                         /* exactly len bytes; 0 if the connection ended */
typedef void (*WsReply)(void* ctx, int opcode, const void* data, size_t len);     /* a frame back (pong, close) */

/* One message's text (a pointer into m->frame, valid until the next call), NULL with *closed when the connection is over
 * (also when the server breaks the framing: a frame of 8 MiB or more, a continuation with nothing to continue, a data frame
 * inside fragments, a reserved opcode), NULL alone when a control frame was all there was. */
static inline const char* wsmsg_read(WsMsg* m, WsRead rd, WsReply reply, void* ctx, int* closed)
{
    *closed = 0;
    for (;;) {
        unsigned char hdr[2];
        if (!rd(ctx, hdr, 2)) { *closed = 1; return NULL; }
        const int fin = hdr[0] & 0x80, opcode = hdr[0] & 0x0F;
        uint64_t len = hdr[1] & 0x7F;
        if (len == 126) { unsigned char b[2]; if (!rd(ctx, b, 2)) { *closed = 1; return NULL; } len = (uint64_t)b[0] << 8 | b[1]; }
        else if (len == 127) { unsigned char b[8]; if (!rd(ctx, b, 8)) { *closed = 1; return NULL; } len = 0; for (int i = 0; i < 8; i++) len = len << 8 | b[i]; }
        unsigned char mask[4] = {0};
        if (hdr[1] & 0x80 && !rd(ctx, mask, 4)) { *closed = 1; return NULL; }
        if (len > WS_MAX_MESSAGE || (opcode < 8 && (opcode != 0 ? 0 : m->frame_len) + len > WS_MAX_MESSAGE)) { *closed = 1; return NULL; }
        if (opcode >= 8) {   /* control: close, ping, pong */
            unsigned char body[126];
            if (opcode > 10 || len > sizeof body || (len && !rd(ctx, body, (size_t)len))) { *closed = 1; return NULL; }
            for (uint64_t i = 0; i < len; i++) body[i] ^= mask[i & 3];
            if (opcode == 8) { reply(ctx, 8, body, len >= 2 ? 2 : 0); *closed = 1; return NULL; }
            if (opcode == 9) reply(ctx, 10, body, (size_t)len);
            return NULL;
        }
        if (opcode > 2 || (opcode == 0) != m->open) { *closed = 1; return NULL; }
        if (opcode != 0) { m->frame_len = 0; m->op = opcode; }   /* a new message */
        if (m->frame_len + len + 1 > m->frame_cap) {
            const size_t cap = (size_t)(m->frame_len + len + 1) * 2;
            char* grown = realloc(m->frame, cap);
            if (!grown) { *closed = 1; return NULL; }
            m->frame = grown; m->frame_cap = cap;
        }
        if (len && !rd(ctx, m->frame + m->frame_len, (size_t)len)) { *closed = 1; return NULL; }
        for (uint64_t i = 0; i < len; i++) m->frame[m->frame_len + i] ^= (char)mask[i & 3];
        m->frame_len += (size_t)len;
        m->frame[m->frame_len] = 0;
        m->open = !fin;
        if (fin) { m->len = m->frame_len; m->frame_len = 0; return m->frame; }
    }
}
