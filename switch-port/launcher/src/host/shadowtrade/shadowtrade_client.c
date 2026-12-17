/* Shadowtrade, part 2b (shadowtrade_client.h): src/shadowtrade.js's Shadowtrade class and cardAccess in C. The comments
 * name the JavaScript each part follows. */
#include "shadowtrade_client.h"
#include "bytes.h"
#include "fsutil.h"
#include "shadowtrade_convert.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define STATE_VERSION 1
#define HISTORY 30
#define MSG 1024


int sh_url_is_https(const char* url) { return url && !strncasecmp(url, "https://", 8) && url[8]; }

static const char* game_name(int xd) { return xd ? "xd" : "colosseum"; }
static int game_is_xd(const char* name) { return name && !strcmp(name, "xd"); }

static void logf_(ShClient* c, const char* fmt, ...)
{
    char line[MSG];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (c->log) c->log(c->env, line);
}

/* JavaScript's String(value) of a journal value, as a template literal prints it */
static const char* js_text(const Json* v, char* buf, size_t n)
{
    if (!v) return "undefined";
    switch (v->type) {
    case J_NULL: return "null";
    case J_STR: return v->str;
    case J_BOOL: return v->num ? "true" : "false";
    case J_NUM: snprintf(buf, n, "%.0f", v->num); return buf;
    default: return "[object Object]";
    }
}

/* UTF-16 units (a game's text, up to a 0 or `max`) as UTF-8 */
static void units_utf8(const uint8_t* b, size_t max, char* out, size_t n)
{
    size_t o = 0;
    for (size_t i = 0; i < max && o + 5 < n; i++) {
        uint32_t u = be16(b + 2 * i);
        if (!u) break;
        if (u >= 0xd800 && u < 0xdc00 && i + 1 < max) {
            const uint32_t low = be16(b + 2 * (i + 1));
            if (low >= 0xdc00 && low < 0xe000) { u = 0x10000 + ((u - 0xd800) << 10) + (low - 0xdc00); i++; }
        }
        if (u < 0x80) out[o++] = (char)u;
        else if (u < 0x800) { out[o++] = (char)(0xc0 | u >> 6); out[o++] = (char)(0x80 | (u & 0x3f)); }
        else if (u < 0x10000) { out[o++] = (char)(0xe0 | u >> 12); out[o++] = (char)(0x80 | ((u >> 6) & 0x3f)); out[o++] = (char)(0x80 | (u & 0x3f)); }
        else { out[o++] = (char)(0xf0 | u >> 18); out[o++] = (char)(0x80 | ((u >> 12) & 0x3f)); out[o++] = (char)(0x80 | ((u >> 6) & 0x3f)); out[o++] = (char)(0x80 | (u & 0x3f)); }
    }
    out[o] = 0;
}

/* ---- the journal file */
static void state_path(const ShClient* c, char* out, size_t n) { snprintf(out, n, "%s/state.json", c->folder); }


static int key_ok(const char* k)
{
    if (!k || strlen(k) != 64) return 0;
    for (int i = 0; i < 64; i++) if (!((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return 0;
    return 1;
}

/* load(): the journal on disk, or a new one with a key of its own */
int sh_client_open(ShClient* c)
{
    char path[1100];
    state_path(c, path, sizeof path);
    fs_recover(path);
    c->state = NULL; c->grave = j_arr();
    char* text = fs_read_all(path, NULL);
    Json* s = text ? j_parse(text, NULL, 0) : NULL;
    free(text);
    if (s && s->type == J_OBJ && j_number(s, "version", 0) == STATE_VERSION && key_ok(j_text(s, "key", NULL))) {
        if (!j_get(s, "journal")) j_set(s, "journal", j_arr());
        if (!j_get(s, "history")) j_set(s, "history", j_arr());
        c->state = s;
        return 1;
    }
    j_free(s);
    uint8_t key[32];
    char hex[65];
    c->rand_bytes(c->env, key, sizeof key);
    hex_encode(hex, key, sizeof key);
    c->state = j_obj();
    j_set(c->state, "version", j_num(STATE_VERSION));
    j_set(c->state, "key", j_str(hex));
    j_set(c->state, "journal", j_arr());
    j_set(c->state, "history", j_arr());
    return 1;
}

void sh_client_close(ShClient* c) { j_free(c->state); j_free(c->grave); c->state = c->grave = NULL; }

char* sh_client_state_text(const ShClient* c) { return j_dump(c->state, 2); }

static Json* journal(ShClient* c) { return j_get(c->state, "journal"); }

/* save(): the file written next to itself and put in place */
static void save(ShClient* c)
{
    char path[1100], tmp[1200];
    state_path(c, path, sizeof path);
    mkdir(c->folder, 0700);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    char* text = j_dump(c->state, 2);
    FILE* f = fopen(tmp, "wb");
    int ok = f && fwrite(text, 1, strlen(text), f) == strlen(text);
    if (f) ok = fclose(f) == 0 && ok;
    free(text);
    if (ok) ok = fs_replace(tmp, path);
    if (!ok) { remove(tmp); logf_(c, "Shadowtrade: the journal couldn't be written (%s).", path); }
}

/* an entry leaves the journal but stays alive until the call ends (the PC keeps the object while it walks over a copy of the list) */
static void journal_remove(ShClient* c, Json* entry)
{
    Json* j = journal(c);
    for (int i = 0; i < j->n; i++)
        if (j->v[i] == entry) {
            memmove(j->v + i, j->v + i + 1, sizeof *j->v * (size_t)(j->n - i - 1));
            j->n--;
            j_push(c->grave, entry);
            return;
        }
}
static int journal_has(ShClient* c, const Json* entry)
{
    const Json* j = journal(c);
    for (int i = 0; i < j->n; i++) if (j->v[i] == entry) return 1;
    return 0;
}
static void end_call(ShClient* c) { j_truncate(c->grave, 0); }

/* ---- the server */
typedef struct { Json* reply; int status; char err[MSG]; } Answer;

/* post(): `{ key, ...body }` to /v1/shadowtrade/<action>; 1 with the reply (NULL when it wasn't JSON), or 0 with err and status */
static int post(ShClient* c, const char* action, Json* body, Answer* a)
{
    memset(a, 0, sizeof *a);
    Json* all = j_obj();
    j_set(all, "key", j_str(j_text(c->state, "key", "")));
    for (int i = 0; i < body->n; i++) j_set(all, body->k[i], j_clone(body->v[i]));
    j_free(body);
    char* text = j_dump(all, 0);
    j_free(all);
    char url[512];
    snprintf(url, sizeof url, "%s/v1/shadowtrade/%s", c->url, action);
    if (!sh_url_is_https(c->url)) {
        snprintf(a->err, sizeof a->err, "The Shadowtrade server has to be reached over https (%s).", c->url);
        free(text);
        return 0;
    }
    char* reply = NULL;
    int status = 0;
    char why[256] = "";
    const int sent = c->http.post(c->http.user, url, text, &status, &reply, why, sizeof why);
    free(text);
    if (!sent) { snprintf(a->err, sizeof a->err, "%s", why[0] ? why : "The Shadowtrade server couldn't be reached."); free(reply); return 0; }
    a->status = status;
    a->reply = reply ? j_parse(reply, NULL, 0) : NULL;
    free(reply);
    if (status < 200 || status > 299) {
        const Json* e = a->reply ? j_get(a->reply, "error") : NULL;
        if (e && e->type == J_STR && e->str[0]) snprintf(a->err, sizeof a->err, "%s", e->str);
        else snprintf(a->err, sizeof a->err, "The Shadowtrade server answered %d.", status);
        j_free(a->reply); a->reply = NULL;
        return 0;
    }
    return 1;
}

/* a message as the PC's send() turns it for the player: no final dot, a lower case start, Pokemon with its accent */
static void soften(const char* in, char* out, size_t n)
{
    size_t len = strlen(in);
    if (len && in[len - 1] == '.') len--;
    char tmp[MSG];
    snprintf(tmp, sizeof tmp, "%.*s", (int)len, in);
    if (tmp[0] >= 'A' && tmp[0] <= 'Z' && tmp[1] >= 'a' && tmp[1] <= 'z') tmp[0] = (char)(tmp[0] + 32);
    size_t o = 0;
    for (const char* p = tmp; *p && o + 8 < n;) {
        if (!strncmp(p, "Pokemon", 7)) { memcpy(out + o, "Pokémon", 8); o += 8; p += 7; } else out[o++] = *p++;
    }
    out[o] = 0;
}

/* ---- what the player is told */
static const char* command_error(const char* code, char* buf, size_t n)
{
    static const struct { const char* code; const char* text; } T[] = {
        { "last-pokemon", "You can't trade your last Pokémon that can battle: keep one in your party." },
        { "not-shadow", "Only Shadow Pokémon can go to Shadowtrade." },
        { "lugia", "XD-001 can't be traded." },
        { "full", "Your party and PC boxes are full: make room for the Pokémon you'll receive." },
        { "save", "The game couldn't save, so nothing was traded." },
        { "timeout", "The game didn't reach a moment it could trade in: walk around in the field, outside menus and battles, and try again." },
        { "unknown", "The game didn't say whether it traded. Shadowtrade looks at your save and tries again." },
        { "invalid", "The game refused the Pokémon received. Update the game if Shadowtrade is new to it." },
        { "entries", "Your save holds as many traded-in Shadow Pokémon as it can: purify some, and the next one comes." },
        { "missing", "That Pokémon isn't in the save any more." } };
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(T[i].code, code)) return T[i].text;
    snprintf(buf, n, "The game couldn't trade (%s).", code);
    return buf;
}

/* ---- the save: cardAccess */
typedef struct { ShIdentity id; ShPlace place; int ok; } TakeArg;
static int take_fn(ShCtx* ctx, void* a, int copy)
{
    TakeArg* t = a;
    ShTaken tk;
    const int ok = sh_take(ctx, &t->id, &t->place, &tk);
    if (copy == 0) t->ok = ok;
    return ok;
}
typedef struct { const uint8_t* bytes; const uint8_t* record; int code; ShGiven at; int restore; } GiveArg;
static int give_fn(ShCtx* ctx, void* a, int copy)
{
    GiveArg* g = a;
    ShGiven at;
    const int r = g->restore ? sh_restore(ctx, g->bytes, &at) : sh_give(ctx, g->bytes, g->record, &at);
    if (copy == 0) { g->code = r; g->at = at; }
    return r == SH_OK;
}

static int access_has(ShAccess* a, const ShIdentity* id)
{
    ShCtx* ctx = a->read(a->user);
    ShPlace p;
    return ctx && sh_find(ctx, id, NULL, &p);
}

/* ---- trades */
static Json* summary_of_bytes(ShCtx* ctx, const uint8_t* b, int xd)
{
    Json* s = j_obj();
    const uint32_t trainer = be32(b + (xd ? 0x24 : 0x14)), rnd = be32(b + (xd ? 0x28 : 0x04));
    const int sid = be16(b + (xd ? 0xba : 0xd8)), story = sh_story_id(ctx, sid);
    char nick[64];
    units_utf8(b + (xd ? 0x4e : 0x2e), 10, nick, sizeof nick);
    j_set(s, "species", j_num(be16(b)));
    j_set(s, "shadowId", j_num(story ? story : sid));
    j_set(s, "level", j_num(b[xd ? 0x11 : 0x60]));
    j_set(s, "nickname", j_str(nick));
    j_set(s, "shiny", j_bool((((trainer >> 16) ^ (trainer & 0xffff) ^ (rnd >> 16) ^ (rnd & 0xffff)) & 0xffffffffu) < 8));
    return s;
}

/* summary(received) of a Pokémon as the server's answer has it */
static Json* summary_of_server(const Json* r)
{
    Json* s = j_obj();
    const Json* sp = j_get(r, "species");
    if (sp) j_set(s, "species", j_clone(sp));
    const Json* story = j_get(r, "storyId");
    const Json* sid = j_truthy(r, "storyId") ? story : j_get(r, "shadowId");
    if (sid) j_set(s, "shadowId", j_clone(sid));
    if (j_get(r, "level")) j_set(s, "level", j_clone(j_get(r, "level")));
    if (j_get(r, "nickname")) j_set(s, "nickname", j_clone(j_get(r, "nickname")));
    j_set(s, "shiny", j_bool(j_truthy(r, "shiny")));
    return s;
}

static Json* nonnull_clone(const Json* v) { return v ? j_clone(v) : j_null(); }
static Json* received_for(ShClient* c, Json* entry, const Json* received);

static void apply(ShClient* c, Json* entry, const Json* trade)
{
    (void)c;
    if (!trade) return;
    j_set(entry, "message", j_null());
    const char* status = j_text(trade, "status", "");
    char stage[16];
    snprintf(stage, sizeof stage, "%s", j_text(entry, "stage", ""));   /* (a copy: the entry's own string is replaced below) */
    const int open = !strcmp(stage, "taken") || !strcmp(stage, "waiting");
    if (!strcmp(status, "waiting") && !strcmp(stage, "taken")) { j_set(entry, "stage", j_str("waiting")); snprintf(stage, sizeof stage, "waiting"); }
    if (!strcmp(status, "received") && j_get(trade, "received") && open) {
        j_set(entry, "stage", j_str("received"));
        j_set(entry, "received", received_for(c, entry, j_get(trade, "received")));
    }
    if (!strcmp(status, "cancelled") && j_truthy(trade, "returned") && (!strcmp(stage, "taken") || !strcmp(stage, "waiting"))) {
        const Json* p = j_get(j_get(trade, "returned"), "pokemon");
        j_set(entry, "stage", j_str("received"));
        Json* r = j_obj();
        j_set(r, "data", nonnull_clone(j_get(p, "data")));
        j_set(r, "record", j_truthy(p, "record") ? j_clone(j_get(p, "record")) : j_null());
        j_set(r, "from", j_str(j_text(entry, "trainerName", "")));
        j_set(r, "returned", j_bool(1));
        j_set(r, "own", j_bool(!j_truthy(j_get(entry, "sent"), "traded")));
        j_set(r, "summary", j_clone(j_get(j_get(entry, "sent"), "summary")));
        j_set(entry, "received", r);
    }
}

/* receivedFor(): the journal's view of a Pokémon the server matched this trade with; one from the other game is made this game's */
static Json* received_for(ShClient* c, Json* entry, const Json* received)
{
    const Json* pk = j_get(received, "pokemon");
    Json* raw = j_obj();
    j_set(raw, "data", nonnull_clone(j_get(pk, "data")));
    j_set(raw, "record", j_truthy(pk, "record") ? j_clone(j_get(pk, "record")) : j_null());
    if (j_get(received, "from")) j_set(raw, "from", j_clone(j_get(received, "from")));
    j_set(raw, "summary", summary_of_server(received));
    const char* other = j_text(received, "game", NULL);
    const int xd = game_is_xd(j_text(entry, "game", ""));
    if (!j_truthy(received, "game") || (other && !strcmp(other, game_name(xd)))) return raw;
    char err[MSG] = "";
    ShMade made;
    int ok = 0;
    {
        ShReceiver r;
        memset(&r, 0, sizeof r);
        r.xd = xd;
        r.later_pokemon = r.later_moves = c->takes(c->env, xd, 0) != 0;
        r.gen6_pokemon = r.gen6_moves = c->takes(c->env, xd, 1) != 0;
        r.gen7_pokemon = r.gen7_moves = c->takes(c->env, xd, 2) != 0;
        size_t dn = 0, rn = 0;
        uint8_t* data = b64_decode(j_text(pk, "data", ""), &dn);
        const int has_record = j_truthy(pk, "record");
        uint8_t* record = has_record ? b64_decode(j_text(pk, "record", ""), &rn) : NULL;
        ok = sh_shadow_for(game_is_xd(other), data, dn, record, rn, xd, &r, &made, err, sizeof err);
        free(data); free(record);
    }
    if (!ok) {
        j_set(raw, "crossed", j_str(other ? other : ""));
        j_set(raw, "problem", j_str(err));
        return raw;
    }
    const uint8_t* d = made.data;
    const uint32_t trainer = be32(d + (xd ? 0x24 : 0x14)), rnd = be32(d + (xd ? 0x28 : 0x04));
    Json* out = j_obj();
    char* b = b64_encode(d, xd ? SH_XD_SIZE : SH_COLO_SIZE);
    j_set(out, "data", j_str(b)); free(b);
    if (made.has_record) { b = b64_encode(made.record, SH_XD_RECORD); j_set(out, "record", j_str(b)); free(b); } else j_set(out, "record", j_null());
    if (j_get(received, "from")) j_set(out, "from", j_clone(j_get(received, "from")));
    j_set(out, "crossed", j_str(other ? other : ""));
    Json* sm = summary_of_server(received);
    j_set(sm, "species", j_num(be16(d)));
    j_set(sm, "shadowId", j_num(made.story_id));
    j_set(sm, "level", j_num(d[xd ? 0x11 : 0x60]));
    j_set(sm, "shiny", j_bool((((trainer >> 16) ^ (trainer & 0xffff) ^ (rnd >> 16) ^ (rnd & 0xffff)) & 0xffffffffu) < 8));
    j_set(out, "summary", sm);
    j_free(raw);
    return out;
}

/* callOff(): asks the server to take a trade back out of the pool. 1 done (the entry moved on), 0 with err when it can't be reached */
static int call_off(ShClient* c, Json* entry, char* err, size_t en)
{
    Json* body = j_obj();
    j_set(body, "pool", j_str(j_text(entry, "pool", "")));
    j_set(body, "tradeId", j_str(j_text(entry, "tradeId", "")));
    Answer a;
    if (!post(c, "cancel", body, &a)) {
        if (a.status != 404) { snprintf(err, en, "%s", a.err); return 0; }
        Json* sent = j_get(entry, "sent");
        j_set(entry, "stage", j_str("received"));
        Json* r = j_obj();
        j_set(r, "data", nonnull_clone(j_get(sent, "data")));
        j_set(r, "record", nonnull_clone(j_get(sent, "record")));
        j_set(r, "from", j_str(j_text(entry, "trainerName", "")));
        j_set(r, "returned", j_bool(1));
        j_set(r, "own", j_bool(!j_truthy(sent, "traded")));
        j_set(r, "summary", j_clone(j_get(sent, "summary")));
        j_set(entry, "received", r);
        return 1;
    }
    apply(c, entry, a.reply ? j_get(a.reply, "trade") : NULL);
    j_free(a.reply);
    return 1;
}

/* recall(): calls off a trade the server never confirmed */
static void recall(ShClient* c, Json* entry)
{
    char err[MSG];
    if (!call_off(c, entry, err, sizeof err)) {
        char why[MSG], msg[MSG * 2];
        const char* r = j_text(entry, "recall", NULL);
        if (r && r[0]) snprintf(why, sizeof why, "%s", r);
        else { size_t n = strlen(err); if (n && err[n - 1] == '.') n--; snprintf(why, sizeof why, "%.*s", (int)n, err); }
        snprintf(msg, sizeof msg, "It couldn't be sent (%s), so it's coming back: as soon as the Shadowtrade server can be reached, it's back in your save.", why);
        j_set(entry, "message", j_str(msg));
        save(c);
        return;
    }
    if (strcmp(j_text(entry, "stage", ""), "taken")) { j_set(entry, "recall", NULL); j_set(entry, "message", j_null()); }
    save(c);
}

/* send(): 1 sent; 0 with why (the server's own words when it refused it) */
static int send_entry(ShClient* c, Json* entry, char* why, size_t wn)
{
    const int xd = game_is_xd(j_text(entry, "game", ""));
    Json* body = j_obj();
    j_set(body, "pool", j_str(j_text(entry, "pool", "")));
    j_set(body, "tradeId", j_str(j_text(entry, "tradeId", "")));
    j_set(body, "trainerName", j_str(j_text(entry, "trainerName", "")));
    j_set(body, "accepts", j_clone(j_get(entry, "accepts")));
    j_set(body, "later", j_bool(c->takes(c->env, xd, 0)));
    j_set(body, "gen6", j_bool(c->takes(c->env, xd, 1)));
    j_set(body, "gen7", j_bool(c->takes(c->env, xd, 2)));
    j_set(body, "crossplay", j_bool(1));
    Json* pk = j_obj();
    Json* sent = j_get(entry, "sent");
    j_set(pk, "data", j_clone(j_get(sent, "data")));
    if (j_truthy(sent, "record")) j_set(pk, "record", j_clone(j_get(sent, "record")));
    j_set(body, "pokemon", pk);
    Answer a;
    why[0] = 0;
    Json* trade = NULL;
    if (post(c, "offer", body, &a)) {
        Json* t = a.reply ? j_get(a.reply, "trade") : NULL;
        const char* st = j_text(t, "status", "");
        if (t && !strcmp(j_text(t, "tradeId", ""), j_text(entry, "tradeId", "")) && (!strcmp(st, "waiting") || !strcmp(st, "received"))) trade = t;
        else snprintf(why, wn, "the server didn't confirm it");
    } else soften(a.err, why, wn);
    if (trade) { apply(c, entry, trade); j_free(a.reply); save(c); return 1; }
    j_free(a.reply);
    const Json* sm = j_get(sent, "summary");
    const char* nick = j_truthy(sm, "nickname") ? j_text(sm, "nickname", "") : "the Pokémon";
    logf_(c, "Shadowtrade: %s wasn't sent (%s): calling the trade off.", nick, why);
    j_set(entry, "recall", j_str(why));
    save(c);
    recall(c, entry);
    return 0;
}

/* finish(): tells the server the Pokémon is in the save, then forgets the trade */
static void finish(ShClient* c, Json* entry)
{
    Json* body = j_obj();
    j_set(body, "pool", j_str(j_text(entry, "pool", "")));
    j_set(body, "tradeId", j_str(j_text(entry, "tradeId", "")));
    Answer a;
    if (!post(c, "ack", body, &a)) {
        j_set(entry, "message", j_null());
        logf_(c, "Shadowtrade: couldn't tell the server yet (%s).", a.err);
        save(c);
        return;
    }
    j_free(a.reply);
    journal_remove(c, entry);
    Json* received = j_get(entry, "received");
    Json* h = j_obj();
    j_set(h, "tradeId", j_str(j_text(entry, "tradeId", "")));
    j_set(h, "game", j_str(j_text(entry, "game", "")));
    j_set(h, "sent", j_clone(j_get(j_get(entry, "sent"), "summary")));
    j_set(h, "received", j_clone(j_get(received, "summary")));
    if (j_get(received, "from")) j_set(h, "from", j_clone(j_get(received, "from")));
    j_set(h, "crossed", j_truthy(received, "crossed") ? j_clone(j_get(received, "crossed")) : j_null());
    j_set(h, "returned", j_bool(j_truthy(received, "returned")));
    if (j_get(entry, "placedAt")) j_set(h, "placedAt", j_clone(j_get(entry, "placedAt")));
    j_set(h, "at", j_num((double)c->now_ms(c->env)));
    Json* hist = j_get(c->state, "history");
    j_unshift(hist, h);
    j_truncate(hist, HISTORY);
    save(c);
}

/* checkReceived(): 1, or 0 with why. data and record are the decoded bytes */
static int check_received(int xd, const uint8_t* data, size_t dn, const uint8_t* record, size_t rn, int returned, int later, int gen6, int gen7, char* why, size_t wn)
{
    if (dn != (xd ? SH_XD_SIZE : SH_COLO_SIZE) || (xd && (!record || rn != SH_XD_RECORD))) { snprintf(why, wn, "The Pokémon received is damaged."); return 0; }
    const int species = be16(data);
    const int kind = sh_kind(xd, species);
    if (!returned && !kind) { snprintf(why, wn, "The Pokémon received isn't one this game has."); return 0; }
    if (!returned && kind == SH_KIND_LATER && !later) { snprintf(why, wn, "The Pokémon received is a Generation 4 Pokémon: turn Generation 4 Pokémon back on to take it."); return 0; }
    if (!returned && kind == SH_KIND_GEN6 && !gen6) { snprintf(why, wn, "The Pokémon received is a Generation 5 or 6 Pokémon: turn Generation 5 and 6 Pokémon back on to take it."); return 0; }
    if (!returned && kind == SH_KIND_GEN7 && !gen7) { snprintf(why, wn, "The Pokémon received is a Generation 7 Pokémon: turn Generation 7 Pokémon back on to take it."); return 0; }
    if (xd) {
        const int id = be16(data + 0xba);
        if ((data[0x1d] & 0x80) || id < 1 || id > 0x53 || id == 73 || (record[0] >> 5) != 3) { snprintf(why, wn, "The Pokémon received isn't a Shadow Pokémon."); return 0; }
    } else {
        const int id = be16(data + 0xd8);
        const int story = (id >= 1 && id <= 44) || id == 0x37 || id == 0x38 || id == 0x39 || id == 0x43;
        if (data[0xcb] || !story || (int32_t)be32(data + 0xdc) < 0) { snprintf(why, wn, "The Pokémon received isn't a Shadow Pokémon."); return 0; }
    }
    return 1;
}

/* deliver(): puts a received Pokémon into the save, then tells the server it's there */
static void deliver(ShClient* c, Json* entry, ShAccess* access)
{
    if (!access) return;
    const int xd = game_is_xd(j_text(entry, "game", ""));
    Json* received = j_get(entry, "received");
    char why[MSG];
    size_t dn = 0, rn = 0;
    uint8_t* data = b64_decode(j_text(received, "data", ""), &dn);
    uint8_t* record = j_truthy(received, "record") ? b64_decode(j_text(received, "record", ""), &rn) : NULL;
    if (j_truthy(received, "problem")) { j_set(entry, "message", j_str(j_text(received, "problem", ""))); save(c); free(data); free(record); return; }
    if (!check_received(xd, data, dn, record, rn, j_truthy(received, "returned"), c->takes(c->env, xd, 0) != 0, c->takes(c->env, xd, 1) != 0, c->takes(c->env, xd, 2) != 0, why, sizeof why)) {
        j_set(entry, "message", j_str(why));
        save(c);
        free(data); free(record);
        return;
    }
    if (!strcmp(j_text(entry, "stage", ""), "received")) { j_set(entry, "stage", j_str("giving")); save(c); }
    if (!strcmp(j_text(entry, "stage", ""), "giving")) {
        const ShIdentity id = { be16(data), be32(data + (xd ? 0x28 : 0x04)), be32(data + (xd ? 0x24 : 0x14)) };
        int ok = 1, area = -1, box = 0, slot = 0;
        const char* code = "full";
        if (!access_has(access, &id)) {
            GiveArg g = { data, record, SH_FULL, { { 0, 0, 0 }, -1 }, j_truthy(received, "own") };
            const int w = access->edit(access->user, give_fn, &g, "before-shadowtrade");
            if (w < 0) { ok = 0; code = "save"; }
            else if (g.code == SH_OK || g.code == SH_ALREADY) { area = g.at.at.area; box = g.at.at.box; slot = g.at.at.slot; }
            else { ok = 0; code = g.code == SH_ENTRIES ? "entries" : "full"; }
        }
        if (!ok) {
            char buf[MSG];
            j_set(entry, "stage", j_str("received"));
            j_set(entry, "message", j_str(command_error(code, buf, sizeof buf)));
            save(c);
            free(data); free(record);
            return;
        }
        j_set(entry, "stage", j_str("given"));
        if (area >= 0) {
            Json* p = j_obj();
            j_set(p, "area", j_str(area == SH_AREA_PARTY ? "party" : "box"));
            j_set(p, "box", j_num(box));
            j_set(p, "slot", j_num(slot));
            j_set(entry, "placedAt", p);
        } else j_set(entry, "placedAt", j_truthy(entry, "placedAt") ? j_clone(j_get(entry, "placedAt")) : j_null());
        save(c);
        char b1[64], b2[64];
        const Json* sm = j_get(received, "summary");
        logf_(c, "Shadowtrade: %s from %s is in the save.", js_text(j_get(sm, "nickname"), b1, sizeof b1),
            j_truthy(received, "from") ? js_text(j_get(received, "from"), b2, sizeof b2) : "another player");
    }
    free(data); free(record);
    finish(c, entry);
}

/* ---- offer() */
int sh_client_offer(ShClient* c, ShAccess* access, int area, int box, int slot, char* err, size_t en)
{
    int result = 0;
    err[0] = 0;
    ShCtx* ctx = access->read(access->user);
    if (!ctx) { snprintf(err, en, "There is no save to trade from yet."); return 0; }
    const char* problem = sh_offer_problem(ctx, area, box, slot);
    if (problem) { snprintf(err, en, "%s", problem); return 0; }
    const int xd = access->xd;
    const uint8_t* mon = sh_slot(ctx, area, box, slot);
    uint8_t bytes[SH_COLO_SIZE];
    memcpy(bytes, mon, xd ? SH_XD_SIZE : SH_COLO_SIZE);
    const ShIdentity id = { be16(bytes), be32(bytes + (xd ? 0x28 : 0x04)), be32(bytes + (xd ? 0x24 : 0x14)) };
    const ShPlace place = { area, box, slot };
    ShPlace found;
    if (!sh_find(ctx, &id, &place, &found)) { snprintf(err, en, "That Pokémon isn't in the save any more."); return 0; }
    const uint8_t* fb = sh_slot(ctx, found.area, found.box, found.slot);
    const int sid = be16(fb + (xd ? 0xba : 0xd8));
    uint8_t record[SH_XD_RECORD], out_bytes[SH_COLO_SIZE], out_record[SH_XD_RECORD];
    const uint8_t* rec = xd ? sh_record(ctx, sid) : NULL;
    if (rec) memcpy(record, rec, SH_XD_RECORD);
    sh_outgoing(ctx, fb, rec ? record : NULL, out_bytes, out_record);

    uint8_t rid[16];
    char tid[33], nick[64];
    c->rand_bytes(c->env, rid, sizeof rid);
    hex_encode(tid, rid, sizeof rid);
    units_utf8(fb + (xd ? 0x4e : 0x2e), 10, nick, sizeof nick);
    Json* entry = j_obj();
    j_set(entry, "tradeId", j_str(tid));
    j_set(entry, "game", j_str(game_name(xd)));
    j_set(entry, "pool", j_str(game_name(xd)));
    j_set(entry, "stage", j_str("taking"));
    j_set(entry, "createdAt", j_num((double)c->now_ms(c->env)));
    char trainer[64];
    units_utf8(ctx->plain + (xd ? ctx->hero : 0x78), 10, trainer, sizeof trainer);
    j_set(entry, "trainerName", j_str(trainer));
    Json* acc = j_arr();
    int list[128];
    const int na = sh_accepts(ctx, list, 128);
    for (int i = 0; i < na; i++) j_push(acc, j_num(list[i]));
    j_set(entry, "accepts", acc);
    Json* sent = j_obj();
    char* b = b64_encode(out_bytes, xd ? SH_XD_SIZE : SH_COLO_SIZE);
    j_set(sent, "data", j_str(b)); free(b);
    if (xd && rec) { b = b64_encode(out_record, SH_XD_RECORD); j_set(sent, "record", j_str(b)); free(b); } else j_set(sent, "record", j_null());
    Json* ident = j_obj();
    j_set(ident, "species", j_num(id.species)); j_set(ident, "rnd", j_num(id.rnd)); j_set(ident, "trainer", j_num(id.trainer));
    j_set(sent, "identity", ident);
    Json* pl = j_obj();
    j_set(pl, "area", j_str(area == SH_AREA_PARTY ? "party" : "box")); j_set(pl, "box", j_num(box)); j_set(pl, "slot", j_num(slot));
    j_set(sent, "place", pl);
    j_set(sent, "summary", summary_of_bytes(ctx, fb, xd));
    j_set(sent, "traded", j_bool(sh_story_id(ctx, sid) != 0));
    j_set(entry, "sent", sent);
    Json* jr = journal(c);
    j_push(jr, entry);
    save(c);

    TakeArg t = { id, place, 0 };
    const int w = access->edit(access->user, take_fn, &t, "before-shadowtrade");
    if (w < 0) { snprintf(err, en, "The save couldn't be written: nothing was traded. Shadowtrade looks at your save again at the next sync."); goto done; }
    if (!t.ok) {
        if (!access_has(access, &id)) logf_(c, "Shadowtrade: the Pokémon had already left the save.");
        else {
            journal_remove(c, entry);
            save(c);
            char buf[MSG];
            snprintf(err, en, "%s", command_error("missing", buf, sizeof buf));
            goto done;
        }
    }
    j_set(entry, "stage", j_str("taken"));
    save(c);
    logf_(c, "Shadowtrade: %s left the save for the %s pool.", nick, game_name(xd));
    char unsent[MSG];
    const int sent_ok = send_entry(c, entry, unsent, sizeof unsent);
    const int returned = j_truthy(j_get(entry, "received"), "returned");
    if (!strcmp(j_text(entry, "stage", ""), "received")) deliver(c, entry, access);
    if (returned) {
        const int back = !strcmp(j_text(entry, "stage", ""), "given") || !journal_has(c, entry);
        const char* because = !sent_ok && unsent[0] ? unsent : j_truthy(entry, "recall") ? j_text(entry, "recall", "") : "the server didn't confirm it";
        char tail[MSG];
        if (back) snprintf(tail, sizeof tail, " and it's back in your save");
        else snprintf(tail, sizeof tail, ": %s", j_truthy(entry, "message") ? j_text(entry, "message", "") : "it's coming back to your save");
        snprintf(err, en, "%s couldn't be sent to Shadowtrade (%s), so the trade was called off%s.", nick, because, tail);
        goto done;
    }
    if (!strcmp(j_text(entry, "stage", ""), "taken")) {
        char b1[64];
        snprintf(err, en, "%s", j_get(entry, "message") ? js_text(j_get(entry, "message"), b1, sizeof b1) : "");   /* (new Error(undefined) has no message) */
        goto done;
    }
    result = 1;
done:
    end_call(c);
    return result;
}

/* ---- sync() */
void sh_client_sync(ShClient* c, ShAccessFor access_for, void* user)
{
    ShAccess* acc[2] = { NULL, NULL };
    int have[2] = { 0, 0 };
#define ACCESS(g) (have[(g)] ? acc[(g)] : (have[(g)] = 1, acc[(g)] = access_for(user, (g))))
    Json* jr = journal(c);
    Json* copy[512];
    int n = jr->n < 512 ? jr->n : 512;
    memcpy(copy, jr->v, sizeof *copy * (size_t)n);
    for (int i = 0; i < n; i++) {
        Json* entry = copy[i];
        const int xd = game_is_xd(j_text(entry, "game", ""));
        ShAccess* a = ACCESS(xd);
        if (!strcmp(j_text(entry, "stage", ""), "taking")) {
            if (!a) continue;
            const Json* ident = j_get(j_get(entry, "sent"), "identity");
            const ShIdentity id = { (uint32_t)j_number(ident, "species", 0), (uint32_t)j_number(ident, "rnd", 0), (uint32_t)j_number(ident, "trainer", 0) };
            if (access_has(a, &id)) { journal_remove(c, entry); save(c); continue; }   /* the take was cut short and never happened */
            j_set(entry, "stage", j_str("taken"));
            save(c);
        }
        if (!strcmp(j_text(entry, "stage", ""), "taken")) recall(c, entry);
    }
    Json* pools = j_arr();
    for (int i = 0; i < jr->n; i++) {
        if (strcmp(j_text(jr->v[i], "stage", ""), "waiting")) continue;
        int seen = 0;
        for (int k = 0; k < pools->n; k++) if (!strcmp(pools->v[k]->str, j_text(jr->v[i], "pool", ""))) seen = 1;
        if (!seen) j_push(pools, j_str(j_text(jr->v[i], "pool", "")));
    }
    if (pools->n) {
        Json* accepts = j_obj(); Json* later = j_obj(); Json* gen6 = j_obj(); Json* gen7 = j_obj();
        for (int k = 0; k < pools->n; k++) {
            const char* pool = pools->v[k]->str;
            const int xd = game_is_xd(pool);   /* (the pool is its game's: gameOfPool) */
            ShAccess* a = ACCESS(xd);
            ShCtx* ctx = a ? a->read(a->user) : NULL;
            if (ctx) {
                Json* list = j_arr();
                int ids[128];
                const int na = sh_accepts(ctx, ids, 128);
                for (int q = 0; q < na; q++) j_push(list, j_num(ids[q]));
                j_set(accepts, pool, list);
            }
            j_set(later, pool, j_bool(c->takes(c->env, xd, 0) != 0));
            j_set(gen6, pool, j_bool(c->takes(c->env, xd, 1) != 0));
            j_set(gen7, pool, j_bool(c->takes(c->env, xd, 2) != 0));
        }
        Json* body = j_obj();
        j_set(body, "accepts", accepts); j_set(body, "later", later); j_set(body, "gen6", gen6); j_set(body, "gen7", gen7);
        j_set(body, "crossplay", j_bool(1));
        Answer a;
        if (post(c, "status", body, &a)) {
            const Json* trades = a.reply ? j_get(a.reply, "trades") : NULL;
            for (int i = 0; trades && trades->type == J_ARR && i < trades->n; i++) {
                for (int k = 0; k < jr->n; k++)
                    if (!strcmp(j_text(jr->v[k], "tradeId", ""), j_text(trades->v[i], "tradeId", "\x01"))) { apply(c, jr->v[k], trades->v[i]); break; }
            }
            save(c);
            j_free(a.reply);
        } else logf_(c, "Shadowtrade: %s", a.err);
    }
    j_free(pools);
    n = jr->n < 512 ? jr->n : 512;
    memcpy(copy, jr->v, sizeof *copy * (size_t)n);
    for (int i = 0; i < n; i++) {
        Json* entry = copy[i];
        const char* stage = j_text(entry, "stage", "");
        if (!strcmp(stage, "received") || !strcmp(stage, "giving")) deliver(c, entry, ACCESS(game_is_xd(j_text(entry, "game", ""))));
        else if (!strcmp(stage, "given")) finish(c, entry);
    }
#undef ACCESS
    end_call(c);
}

/* ---- cancel() */
int sh_client_cancel(ShClient* c, const char* trade_id, ShAccessFor access_for, void* user, char* err, size_t en)
{
    int result = 0;
    err[0] = 0;
    Json* entry = NULL;
    Json* jr = journal(c);
    for (int i = 0; i < jr->n && !entry; i++) if (!strcmp(j_text(jr->v[i], "tradeId", ""), trade_id)) entry = jr->v[i];
    if (!entry) { snprintf(err, en, "That trade is finished."); return 0; }
    const char* stage = j_text(entry, "stage", "");
    if (!strcmp(stage, "taken") || !strcmp(stage, "waiting")) {
        char why[MSG];
        if (!call_off(c, entry, why, sizeof why)) { snprintf(err, en, "The Shadowtrade server can't be reached, so it can't be cancelled yet: %s", why); goto done; }
        stage = j_text(entry, "stage", "");
        if (!strcmp(stage, "waiting")) { save(c); snprintf(err, en, "It has already gone to another player: yours is on its way."); goto done; }
        if (!strcmp(stage, "taken")) { save(c); snprintf(err, en, "The Shadowtrade server didn't answer the cancel: try again in a moment."); goto done; }
    } else { snprintf(err, en, "That trade can't be cancelled now."); goto done; }
    save(c);
    deliver(c, entry, access_for(user, game_is_xd(j_text(entry, "game", ""))));
    result = 1;
done:
    end_call(c);
    return result;
}
