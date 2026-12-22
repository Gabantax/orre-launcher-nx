// games/tests/dkring: port patch 99zzzzzzzc's command list ring (ext/sms_gx/src/gldk/gldk_ring.h), on the PC.
// 1. SMS_GX_DK_SEGMENTS as gldk reads it.  2. PresentRing.  3. A MODEL (not the console) of the GL thread's lists
// behind a GPU parked at the present's swapchain acquire, from the console's numbers (2026-12-21, Phenac battle: GPU
// parked 10-11 ms of a 16.7 ms frame, 6-9 ms of work, 500-870 draws, a list per 256 draws plus the acquire's and the
// present's).  4. A model of the vertex stream ring's rule (a fence four presents old is passed) with the GPU as late
// as the lists allow.
#include "gldk_ring.h"
#include <stdio.h>
#include <vector>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

using namespace gldk;

// ---- 3. the ring behind a parked GPU
// Lists in the order sent (k = 0, 1, ...); list k goes into slot k % K, and before recording list k + 1 the GL thread
// waits for list k + 1 - K (gldk_device.cpp submit -> beginSegment). Worst case of the console's: everything sent
// before frame N's present list is done (the GPU's work is 6-9 ms of 16.7), the present list and all after it stay
// parked while the GL thread records frame N + 1. Where does the GL thread first need a parked list in frame N + 1?
enum Where { NONE, MID_FRAME, AT_ACQUIRE, AT_PRESENT };
static Where firstParkedWait(uint32_t K, uint32_t draws) {
    const long P = 1000;                       // frame N's present list
    const uint32_t lists = draws / 256;        // kSubmitDraws
    long k = P;
    for (uint32_t i = 0; i < lists + 2; i++) { // frame N + 1: its draw lists, the acquire's, the present's
        k++;
        const long need = k + 1 - long(K);     // waited for before recording the list after k
        if (need >= P) return i < lists ? MID_FRAME : i == lists ? AT_ACQUIRE : AT_PRESENT;
    }
    return NONE;
}

// ---- 4. the stream ring's rule with the GPU as late as possible
// The GPU finishes a list only when the GL thread waits for it (then all before it too). Frame f sends `subs[f]` lists,
// the last one at its present; the frame's draws (what reads the stream) are in the lists before it, or in that one
// list when it sent only one. After each present (1, 2, ...) the GL thread returns; the stream ring then takes a write
// of frame f as read once it has returned from present f + 3. Checks that the GPU is past frame f's draws then (with
// the guard: past its present's list too). guard: PresentRing as presentFrame uses it.
static bool streamRuleHolds(uint32_t K, const std::vector<int>& subs, bool guard) {
    long sent = -1, done = -1;                 // last list sent, last one the GPU finished
    std::vector<long> drawn;                   // the list frame f's draws end in (with the guard: its present's)
    PresentRing ring;
    for (size_t f = 0; f < subs.size(); f++) {
        for (int i = 0; i < subs[f]; i++) {
            sent++;
            const long need = sent + 1 - long(K);
            if (need > done) done = need;      // beginSegment's wait
        }
        drawn.push_back(guard || subs[f] == 1 ? sent : sent - 1);
        const uint32_t p = uint32_t(f + 1);
        if (guard) {
            const uint64_t w = ring.sent(p, uint64_t(sent) + 1);   // (serials start at 1)
            if (w && long(w) - 1 > done) done = long(w) - 1;
        }
        if (f >= 3 && done < drawn[f - 3]) return false;           // returned from present f + 1 = (f - 3) + 4
    }
    return true;
}

int main() {
    // ---- 1. the setting
    CHECK(ringSegments(nullptr) == 8, "unset");
    CHECK(ringSegments("") == 8, "empty");
    CHECK(ringSegments("abc") == 8, "not a number");
    CHECK(ringSegments("3") == 3, "3, the old count");
    CHECK(ringSegments("2") == 3 && ringSegments("0") == 3 && ringSegments("-4") == 3, "below 3");
    CHECK(ringSegments("6") == 6 && ringSegments("6x") == 6, "6");
    CHECK(ringSegments("8") == 8 && ringSegments("9") == 8 && ringSegments("99999999999") == 8, "above 8");
    static_assert(kMinSegments == 3 && kDefaultSegments <= kMaxSegments, "range");

    // ---- 2. PresentRing: present p waits for present p - 3's list
    {
        PresentRing r;
        CHECK(r.sent(1, 10) == 0 && r.sent(2, 20) == 0 && r.sent(3, 30) == 0, "the first three wait for nothing");
        CHECK(r.sent(4, 40) == 10 && r.sent(5, 50) == 20 && r.sent(6, 60) == 30 && r.sent(7, 70) == 40, "p - 3");
    }

    // ---- 3. the console's case and the new default
    CHECK(firstParkedWait(3, 520) == MID_FRAME, "3 lists, 520 draws: the GL thread stands mid-frame (the console's ring 11-13 ms)");
    CHECK(firstParkedWait(3, 870) == MID_FRAME, "3 lists, 870 draws");
    CHECK(firstParkedWait(3, 480) == AT_ACQUIRE, "3 lists, under 512 draws: at the acquire");
    for (uint32_t d = 0; d < 1280; d++) CHECK(firstParkedWait(8, d) == NONE, "8 lists, %u draws: no wait on the park", d);
    for (uint32_t d = 1280; d < 1536; d++) CHECK(firstParkedWait(8, d) == AT_PRESENT, "8 lists, %u draws: at its present", d);
    // the closed form gldk_ring.h states: a frame sends S = draws / 256 + 2 lists; no wait on the park iff K >= S + 1
    // (at its present) or K >= S + 2 (none at all); mid-frame iff K - 1 <= its draw lists (S - 2)
    for (uint32_t K = kMinSegments; K <= kMaxSegments; K++)
        for (uint32_t d = 0; d < 4096; d++) {
            const uint32_t S = d / 256 + 2;
            const Where w = firstParkedWait(K, d);
            CHECK((w == NONE) == (K >= S + 2), "K=%u draws=%u: none", K, d);
            CHECK((w == NONE || w == AT_PRESENT) == (K >= S + 1), "K=%u draws=%u: at the end at most", K, d);
            CHECK((w == MID_FRAME) == (K - 1 <= S - 2), "K=%u draws=%u: mid-frame", K, d);
        }

    // ---- 4. the stream ring's rule
    const std::vector<int> two(40, 2), mixed = {2, 3, 4, 2, 5, 6, 2, 2, 3, 2, 4, 2, 2, 2, 6, 5, 2, 2, 2, 2};
    std::vector<int> ones(40, 1);
    for (uint32_t K = kMinSegments; K <= kMaxSegments; K++) {
        CHECK(streamRuleHolds(K, two, true) && streamRuleHolds(K, mixed, true) && streamRuleHolds(K, ones, true),
              "K=%u with the guard", K);
        CHECK(streamRuleHolds(K, two, false) && streamRuleHolds(K, mixed, false), "K=%u, two lists a frame, no guard", K);
    }
    CHECK(streamRuleHolds(3, ones, false), "3 lists hold the rule by themselves");
    CHECK(!streamRuleHolds(8, ones, false), "8 lists without the guard break it for frames of one list (why the guard)");

    if (fails) { printf("dkring: %d FAILED\n", fails); return 1; }
    printf("dkring: PASS\n");
    return 0;
}
