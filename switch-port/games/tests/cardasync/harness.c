/* Gate test of port patch 200-host-switch-card-writes-beside (host/card.c), run by run.sh against the card.c
 * as patched and as before it. Modes:
 *   ops    a save as Colosseum makes it (create, header, the 112 KiB slot write, its last 8 KiB, CARDSetStatusAsync), the
 *          card's thread held at its first write (ct_gate) to see the game's view while it writes; prints what it saw
 *   exit   an asked-for write, then exit() at once while the card's thread is still held: the write must still land
 *   check  prints the hash of the bytes exit wrote, as the file on the card holds them */
#include "colo.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

u8 ct_mem[CT_MEM_SIZE];
int colo_det;
s32 CARDCreate(s32 chan, gptr name, u32 size, gptr fi);
s32 CARDOpen(s32 chan, s32 n, gptr fi);
s32 CARDWriteAsync(gptr fi, gptr buf, s32 len, s32 off, gptr cb);
s32 CARDWrite(gptr fi, gptr buf, s32 len, s32 off);
s32 CARDRead(gptr fi, gptr buf, s32 len, s32 off);
s32 CARDGetResultCode(s32 chan);
s32 CARDSetStatusAsync(s32 chan, s32 n, gptr st, gptr cb);
s32 CARDGetStatus(s32 chan, s32 n, gptr st);
s32 CARDProbeEx(s32 chan, gptr memSize, gptr sectorSize);

static pthread_t main_thread;
static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int gate_armed, gate_open, gate_waiting;
/* the card's thread reads the clock first thing in a write: held there while the gate is armed and shut */
uint64_t armGetSystemTick(void)
{
    if (!pthread_equal(pthread_self(), main_thread)) {
        pthread_mutex_lock(&lk);
        if (gate_armed) { gate_waiting = 1; pthread_cond_broadcast(&cv); while (!gate_open) pthread_cond_wait(&cv, &lk); gate_armed = 0; }
        pthread_mutex_unlock(&lk);
    }
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static void gate(int open) { pthread_mutex_lock(&lk); if (open) gate_open = 1; else { gate_armed = 1; gate_open = 0; gate_waiting = 0; } pthread_cond_broadcast(&cv); pthread_mutex_unlock(&lk); }
void colo_log(const char* fmt, ...) { va_list a; va_start(a, fmt); fprintf(stderr, "  log: "); vfprintf(stderr, fmt, a); va_end(a); }
void colo_gx_invalidate(gptr addr, u32 len) { (void)addr; (void)len; }
void colo_pc_boxes_write(const char* name, s32 off, s32 len) { (void)name; (void)off; (void)len; }
int colo_netcoop_guest(void) { return 0; }
void colo_horizon_set_core(int core) { (void)core; }
typedef struct { void (*fn)(void*); void* arg; } Def;
static Def dq[64]; static int dn;
void colo_defer(void (*fn)(void*), void* arg) { pthread_mutex_lock(&lk); if (dn < 64) dq[dn++] = (Def){fn, arg}; pthread_mutex_unlock(&lk); }
static void deliver(void) { for (;;) { pthread_mutex_lock(&lk); if (!dn) { pthread_mutex_unlock(&lk); return; } Def d = dq[0]; memmove(dq, dq + 1, --dn * sizeof *dq); pthread_mutex_unlock(&lk); d.fn(d.arg); } }
static int calls, call_res[16];
u32 colo_call(gptr fn, u32 a, u32 b, u32 c, u32 d) { (void)fn; (void)a; (void)c; (void)d; if (calls < 16) call_res[calls] = (s32)b; calls++; return 0; }

enum { NAME = 0x80001000, FI = 0x80001100, ST = 0x80001200, CB = 0x80001300, BUF = 0x80010000, SIZE = 0x60000 };
static void fill(u32 seed, u32 len) { u8* p = G(BUF); for (u32 i = 0; i < len; i++) { seed = seed * 1103515245u + 12345u; p[i] = (u8)(seed >> 16); } }
static u64 fnv(const u8* p, u32 n) { u64 h = 1469598103934665603ull; for (u32 i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull; return h; }
/* the game's poll: as memcardPollResult, a frame at a time (interrupts delivered between) */
static int poll_done(void) { int frames = 0; s32 r; while ((r = CARDGetResultCode(0)) == -1) { deliver(); usleep(1000); if (++frames > 10000) { printf("FAIL: still busy after 10 s\n"); exit(1); } } deliver(); if (r) { printf("FAIL: result %d\n", r); exit(1); } return frames; }
static int open_save(void)
{
    strcpy(G(NAME), "pokemon_colosseum");
    s32 r = CARDProbeEx(0, 0, 0);
    if (r) { printf("FAIL: probe %d\n", r); exit(1); }
    for (int n = 0; n < 127; n++) if (!CARDOpen(0, n, FI)) return n;
    if ((r = CARDCreate(0, NAME, SIZE, FI))) { printf("FAIL: create %d\n", r); exit(1); }
    return (int)rd32(FI + 4);
}
static void* open_late(void* a) { (void)a; usleep(300000); gate(1); return NULL; }
int main(int argc, char** argv)
{
    main_thread = pthread_self();
    const char* mode = argc > 1 ? argv[1] : "ops";
    int n = open_save();
    if (!strcmp(mode, "check")) {
        CARDRead(FI, BUF, SIZE, 0);
        printf("slot %016llx\n", fnv(G(BUF) + 0x6000, 0x1C000));
        return 0;
    }
    if (!strcmp(mode, "exit")) {
        fill(3, 0x1C000);
        u8 want[0x1C000]; memcpy(want, G(BUF), sizeof want);
        gate(0);
        if (CARDWriteAsync(FI, BUF, 0x1C000, 0x6000, 0)) { printf("FAIL: write not asked\n"); return 1; }
        /* the card's thread held at the write; a thread opens the gate a little later, while exit() waits for the write */
        pthread_t opener; pthread_create(&opener, NULL, open_late, NULL); pthread_detach(opener);
        printf("expect %016llx\n", fnv(want, sizeof want));
        fflush(stdout);
        exit(0);
    }
    /* ops: a save as Colosseum makes it (memcard.c states 21, 38, 41, then the CARDStat) */
    fill(1, 0x2000);
    if (CARDWrite(FI, BUF, 0x2000, 0x6000)) { printf("FAIL: header write\n"); return 1; }
    fill(2, 0x1C000);
    u8* keep = malloc(0x1C000); memcpy(keep, G(BUF), 0x1C000);
    gate(0);
    s32 r = CARDWriteAsync(FI, BUF, 0x1C000, 0x6000, CB);
    int busy = CARDGetResultCode(0) == -1;
    memset(G(BUF), 0xEE, 0x1C000);   /* the game's buffer changed after the call: the card must get the bytes as asked */
    s32 st = CARDGetStatus(0, n, ST);  /* (a call that doesn't touch the files: answered while it writes) */
    int cb_early = calls;
    gate(1);
    int frames = poll_done();
    memcpy(G(BUF), keep, 0x1C000);
    printf("asked %d, busy while written %d, status %d, callback before written %d, after %d (result %d)\n", r, busy, st, cb_early, calls, calls ? call_res[0] : 99);
    (void)frames;
    fill(4, 0x2000);
    r = CARDWriteAsync(FI, BUF, 0x2000, 0x22000, 0);
    poll_done();
    memset(G(ST), 0x5A, 0x6C);
    r |= CARDSetStatusAsync(0, n, ST, 0);
    poll_done();
    /* a read right after asking for a write gets the bytes written (it waits for the write) */
    fill(5, 0x2000);
    r |= CARDWriteAsync(FI, BUF, 0x2000, 0x24000, 0);
    memset(G(BUF), 0, 0x2000);
    r |= CARDRead(FI, BUF, 0x2000, 0x24000);
    u64 h = fnv(G(BUF), 0x2000); fill(5, 0x2000);
    printf("read after write %s, asked %d\n", h == fnv(G(BUF), 0x2000) ? "same" : "DIFFERENT", r);
    CARDRead(FI, BUF, SIZE, 0);
    printf("save %016llx\n", fnv(G(BUF), SIZE));
    return 0;
}
