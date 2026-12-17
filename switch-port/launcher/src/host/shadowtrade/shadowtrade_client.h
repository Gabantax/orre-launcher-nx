/* Shadowtrade, part 2b: the trades. The PC launcher's src/shadowtrade.js (class Shadowtrade, cardAccess) in C, step for
 * step, so the journal and the server's calls are the same: a Pokémon is written into the journal before it is taken out of
 * the save, counts as sent only when the server's answer says so for this trade id (anything else calls the trade off, and
 * it comes back), and is acknowledged only after it is in the save. After a crash at any step, sync() picks the trade up
 * where it was by looking at the save itself. launcher/test/shadowtrade-client-test.sh runs both on the same scripts.
 *
 * The server is always spoken to over HTTPS. A url that isn't https:// is refused before anything is sent, and the
 * transport (ShHttp) has to check the server's certificate against the trusted roots and the host name, as swonline.c's
 * TLS connection does (tls_open_to with verify): without that, anyone could pose as the Shadowtrade server and take the
 * Pokémon that are sent to it. A server whose certificate fails is a failed call, so the trade is called off.
 *
 * Scope: only the card (the game closed); the PC's LiveGame is left out, as every exit of a game ends the Switch launcher's
 * process. The journal is JSON in the PC's shape (<folder>/state.json), written with the old file stepped aside rather than
 * renamed over (Horizon's rename() doesn't replace). The save is reached through ShAccess, which the card layer
 * (teambuild.c TbCard) provides. Not thread safe: one call at a time. */
#pragma once
#include "shadowtrade_json.h"
#include "shadowtrade_pool.h"
#include <stddef.h>
#include <stdint.h>

/* The transport: POST `body` (JSON) to `url`. Returns 1 with the HTTP status and the reply's text (malloc'd), or 0 and why
 * when the server couldn't be reached or its certificate wasn't trusted. */
typedef struct {
    void* user;
    int (*post)(void* user, const char* url, const char* body, int* status, char** reply, char* why, size_t why_n);
} ShHttp;

/* A game's save, as the PC's cardAccess reaches it. read: the newest copy (NULL: no save yet), read only. edit: backs the
 * save up (the reason says why), runs fn on every copy of it newest first (copy 0 is the newest), and writes the card
 * when fn says the newest copy changed (returns 1 written, 0 nothing to write, -1 the write failed). */
typedef struct {
    void* user;
    int xd;
    ShCtx* (*read)(void* user);
    int (*edit)(void* user, int (*fn)(ShCtx* ctx, void* arg, int copy), void* arg, const char* backup_reason);
} ShAccess;
typedef ShAccess* (*ShAccessFor)(void* user, int xd);   /* a game's save now, or NULL when it can't be reached */

typedef struct {
    char folder[1024];                 /* where state.json is kept */
    char url[256];                     /* the server, https://... without a trailing slash */
    ShHttp http;
    void* env;                         /* given back to the callbacks below */
    void (*log)(void* env, const char* line);
    int (*takes)(void* env, int xd, int what);   /* whether that game takes Generation 4 (what 0), 5-6 (1), 7 (2) Pokémon */
    void (*rand_bytes)(void* env, uint8_t* out, size_t n);
    int64_t (*now_ms)(void* env);
    Json* state;                       /* { version, key, journal: [], history: [] } */
    Json* grave;                       /* entries finished during a call, freed when it ends (the walk over them goes on) */
} ShClient;

int sh_client_open(ShClient* c);       /* loads state.json (or makes a new journal); 1 */
void sh_client_close(ShClient* c);
/* Sends the Shadow Pokémon at a place: 1, or 0 with the message the player sees in err */
int sh_client_offer(ShClient* c, ShAccess* access, int area, int box, int slot, char* err, size_t err_n);
/* Everything not finished, moved on (sync) */
void sh_client_sync(ShClient* c, ShAccessFor access_for, void* user);
/* Takes a waiting Pokémon back out of the pool: 1, or 0 and why */
int sh_client_cancel(ShClient* c, const char* trade_id, ShAccessFor access_for, void* user, char* err, size_t err_n);
/* the PC's journal as written now (malloc'd), for the page and for tests */
char* sh_client_state_text(const ShClient* c);
/* an https url (the only kind the client talks to) */
int sh_url_is_https(const char* url);
