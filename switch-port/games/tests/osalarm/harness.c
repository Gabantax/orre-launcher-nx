/* Gate test of port patch 99zzzzzzs-host-switch-alarm-next-fire: host/os.c's alarms (alarm_set, OSCancelAlarm, alarm_due,
 * next_deadline, deliver_locked, det_advance_locked), built for the Switch from the patched os.c and from the one without
 * the patch, driven the same way: os.c is included here (its statics in reach), in deterministic time (colo_det: the clock
 * is det_field_start + det_step, which the test moves), on guest memory mapped at 0x80000000. Each step does one thing:
 * sets an alarm (relative, absolute, periodic; one already set is set again), cancels one, moves the clock, asks
 * alarm_due and next_deadline, runs det_advance_locked or delivers (deliver_locked, L held, as colo_poll does). Handlers
 * (colo_call) log what fired and when, and set or cancel alarms themselves, as the game's do. Every step prints a line;
 * run.sh compares the two builds. OSALARM_STRAY=1 (patched build only) spoils alarm_next once: then the lines must
 * differ, or the comparison proves nothing. */
#include <sys/mman.h>
#include OS_C

u64 colo_base;   /* (colo.h on the Switch: the window's base; 0 here, guest addresses are host ones) */
volatile int colo_battle_tenths = 10;
void colo_vi_retrace_locked(void) {}
static u64 rng = 0x2545F4914F6CDD1Dull;
static u32 rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (u32)(rng >> 16); }
enum { NALARMS = 40, ALARM_BASE = 0x80001000u, HANDLER = 0x80100000u };
static gptr alarm_at(u32 k) { return ALARM_BASE + k * 0x28; }
static u64 fired;
/* a handler: the game's code at h (colo_call -> colo_fn_host), with the alarm as its argument */
static gptr calling;
static u32 handler(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 i)
{
    (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)i;
    const gptr h = calling;
    fired++;
    printf("  fire %08x alarm %08x at %llu\n", h, a, (unsigned long long)colo_time_ticks());
    const u32 r = rnd() % 10;
    if (r < 3) OSSetAlarm(alarm_at(rnd() % NALARMS), (s64)(rnd() % 4000), HANDLER + rnd() % 8 * 4);
    else if (r < 4) OSCancelAlarm(alarm_at(rnd() % NALARMS));
    else if (r < 5) OSCancelAlarm(a);   /* (a periodic one stopping itself) */
    return 0;
}
void* colo_fn_host(gptr addr) { calling = addr; return (void*)handler; }

int main(void)
{
    if (mmap((void*)0x80000000ul, 0x200000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void*)0x80000000ul) {
        perror("osalarm: guest memory at 0x80000000"); return 1;
    }
    const int stray = getenv("OSALARM_STRAY") && !strcmp(getenv("OSALARM_STRAY"), "1");
    colo_det = 1;
    const int steps = 20000;
    long due = 0, delivered = 0;
    for (int step = 0; step < steps; step++) {
        const u32 r = rnd() % 100, k = rnd() % NALARMS;
        const u64 now = colo_time_ticks();
        if (r < 12) OSSetAlarm(alarm_at(k), (s64)(rnd() % 20000), HANDLER + k * 4);
        else if (r < 16) OSSetAbsAlarm(alarm_at(k), (s64)(now + rnd() % 30000) - 5000, HANDLER + k * 4);   /* (some already past) */
        else if (r < 19) OSSetPeriodicAlarm(alarm_at(k), (s64)now, (s64)(500 + rnd() % 5000), HANDLER + k * 4);
        else if (r < 27) OSCancelAlarm(alarm_at(k));
        else if (r < 60) det_step += rnd() % 3000;
        else if (r < 63) { pthread_mutex_lock(&L); det_advance_locked(); pthread_mutex_unlock(&L); }
        else if (r < 80) { pthread_mutex_lock(&L); deliver_locked(); pthread_mutex_unlock(&L); delivered++; }
#ifdef ALARM_SLOTS
        if (stray && step == steps / 2) alarm_next = ~0ull;   /* (patched os.c only) */
#endif
#ifdef ALARM_SLOTS
        /* (patched os.c: with L free, alarm_next is the earliest used alarm exactly, every used slot below alarm_hi;
         * a stale alarm_next would still fire the same, only scan more: this sees it) */
        u64 exact = ~0ull;
        for (int i = 0; i < 256; i++) {
            if (!alarms[i].used) continue;
            if (i >= alarm_hi) { fprintf(stderr, "osalarm: step %d: slot %d used, above alarm_hi %d\n", step, i, alarm_hi); return 1; }
            if (alarms[i].fire < exact) exact = alarms[i].fire;
        }
        if (!(stray && step == steps / 2) && alarm_next != exact) {
            fprintf(stderr, "osalarm: step %d: alarm_next %llu, the earliest alarm %llu\n", step, (unsigned long long)alarm_next, (unsigned long long)exact);
            return 1;
        }
#endif
        const int d = alarm_due();
        due += d;
        printf("%d: op %u due %d deadline %llu pending %d retraces %u clock %llu\n", step, r, d,
               (unsigned long long)next_deadline(), pending, retrace_pending, (unsigned long long)colo_time_ticks());
    }
    (void)stray;
    fprintf(stderr, "osalarm: %d steps, %ld with an alarm due, %ld deliveries, %llu handlers run\n", steps, due, delivered, (unsigned long long)fired);
    return 0;
}
