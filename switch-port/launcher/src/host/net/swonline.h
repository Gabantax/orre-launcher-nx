/* The launcher's Online page: the room server's rooms, and whether this game can join one (swonline.c). */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char code[8];            /* "KQ7M2D" */
    char name[48];           /* the host's */
    char build[40];          /* "xd-battle-1", "colosseum-battle-1", "cross-battle-1" */
    char version[48];        /* the host's game, "XD 2026.11.25.xd2" */
    char launcher[24];
    char status[16];         /* "waiting", "playing" */
    char format[16];         /* "casual", ... */
    char battle[16];         /* "single", "double" */
    char rules_problem[120]; /* what the Switch doesn't do yet of its rules, or "" */
    char rules_json[1024];   /* its rules, as the room says them (teambuild.h tb_rules_parse) */
    int protocol, best_of, minutes, level, size, turn_time, battle_time;
    int cross, xd;           /* a room for both games; the host plays XD */
} ColoRoom;

int colo_online_rooms(ColoRoom* out, int max, char* why, size_t why_size);              /* how many, or -1 and why */
int colo_online_room(const char* code, ColoRoom* out, char* why, size_t why_size);      /* 1, or 0 and why */
int colo_online_code(const char* in, char out[8]);                                      /* a code's six characters */
const char* colo_online_fit(const ColoRoom* r, int xd, char* why, size_t why_size);    /* NULL, or why this game can't */
unsigned char* colo_https_get(const char* url, size_t max, size_t* out_len, char* why, size_t why_size);   /* an https file (language packs): its bytes or NULL and why */
void colo_online_server_url(char* out, size_t n);                                      /* [Shadowtrade] the server's url, no trailing slash */
char* colo_post_json(const char* path, const char* json, int* status, char* why, size_t why_size);   /* [Shadowtrade] one https POST: the body (malloc'd) or NULL and why */
int colo_online_bestof_experimental(void);                                          /* sets allowed: battle/bestof-experimental.txt exists (default off) */
void colo_online_net(int on);                                                           /* the launcher's sockets */

/* Online co-op, the story (the PC launcher's src/coop-relay.js, the game's host/netcoop.c): a friend's co-op room */
typedef struct {
    char code[8];            /* "KQ7M2D" */
    char host[48];           /* the host's name */
    char game[16];           /* "colosseum", "xd" */
    char build[72];          /* "colosseum-8e2c11e1cfd86ba7": the game at the very same commit plays together */
    char version[48];        /* the host's game, "2026.11.25.2" */
    char status[16];         /* "waiting", "playing" */
    /* the host's Pokemon and battle rules, as its launcher says them (src/together.js pokemonRules: the room's
     * "pokemon"); none from a launcher before them */
    int pokemon_known;
    int battle_rules;        /* 3: the GameCube's; 4: Generation 4's */
    int pokemon4;            /* with Generation 4's Pokemon */
    char unsupported[96];    /* what of them the Switch has no file for, or "" */
} ColoCoopRoom;

int colo_coop_rooms(ColoCoopRoom* out, int max, char* why, size_t why_size);           /* the public ones, or -1 and why */
int colo_coop_room(const char* code, ColoCoopRoom* out, char* why, size_t why_size);   /* 1, or 0 and why */
void colo_coop_build(int xd, char* out, size_t size);                                   /* this game's co-op build */
const char* colo_coop_fit(const ColoCoopRoom* r, int xd, char* why, size_t why_size); /* NULL, or why this game can't */

/* Replays of online battles (the PC launcher's src/replays.js files, "*.replay" in COLO_SWITCH_DIR/replays): the
 * battles this console played, and any a PC saved and the player copied there. */
typedef struct {
    char file[320];
    char players[2][40];
    char when[24];           /* "2026-12-09 14:30" (UTC) */
    int turns, winner;       /* the last game's winner side, or -1 */
    int ended;               /* the last game has its result */
    int kept, xd, cross, games;
    char why[96];            /* why this game can't play it, or "" */
} ColoReplay;
/* The replays in folder, newest first, at most max; those the player hasn't kept, past the newest 50, are deleted. */
int colo_replays_list(const char* folder, int xd, ColoReplay* out, int max);
int colo_replay_set_kept(const char* file, int kept);   /* 1, or 0 */

/* Online Trades (the PC launcher's src/online-trades.js and trade-session.js): a trade code made or joined, each side offers a
 * Pokemon from its save, and once both are ready the two swap. Pokemon are the saves' rows (0xC4 for XD, 0x138 for
 * Colosseum). The save is the page's: it gives what the room needs as hooks, each for the game xd says. A trade is in the
 * journal (ORRE_DIR/trades) before the save changes, and finished later by colo_trade_sync when it was cut short. */
typedef struct {
    int (*take)(int xd, const uint8_t* row, int area, int box, int slot, char* err, size_t n);   /* 1 taken, -1 it changed since, 0 err */
    int (*has)(int xd, const uint8_t* row);                                                       /* is it in the save: 1, 0, -1 the save can't be read */
    int (*give)(int xd, const uint8_t* row, int* area, int* box, int* slot, char* err, size_t n);   /* 1 given, 2 already there, 0 err */
    int (*convert)(int to_xd, int from_xd, const uint8_t* row, uint8_t* out, char* problem, size_t n);   /* 0: out is to_xd's bytes, else why not */
    void (*arrive)(int xd, const uint8_t* row, int area, int box, int slot, const char* from, const uint8_t* partner);   /* the game shows it */
} ColoTradeHooks;
typedef struct {
    int open, lost, host;
    char code[8], notice[200], message[200], stage[16];
    char peer_name[40];
    int peer_present, peer_ready, peer_xd, peer_offer, you_ready, mine_offered;
    uint8_t peer_made[0x138];   /* the other's Pokemon as this game's, when it can take it */
    int peer_made_len;
    char peer_problem[160];
    int accepted;               /* the other's verdict on mine: -1 none, 1, 0 */
    char refused[160];
    int can_ready, pending;     /* pending: trades in the journal not finished */
} ColoTrade;
int colo_trade_open(const ColoTradeHooks* hooks, int xd, const char* name, const char* code, char* why, size_t why_size);   /* code NULL: makes one */
void colo_trade_poll(void);
const ColoTrade* colo_trade_view(void);
int colo_trade_offer(const uint8_t* row, int len, int area, int box, int slot, char* why, size_t why_size);
void colo_trade_unoffer(void);
int colo_trade_ready(char* why, size_t why_size);
void colo_trade_unready(void);
void colo_trade_leave(void);
int colo_trade_sync(const ColoTradeHooks* hooks);   /* the journal's unfinished trades as far as they go now: how many are left */
