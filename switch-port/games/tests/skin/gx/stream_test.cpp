// Gate test of port patch 99zzzzzk's parser side: parse() as the patched gx_fifo.cpp has it (run.sh takes it out into
// parse_extract.inc), with everything it calls stubbed to record what ran. Checks, for native skin's 0x50 commands:
// - fed through a pipe in two pieces split at every byte, and byte by byte (pipeRun's way: parse when `need` is
//   there), every command runs once, whole, in order, as when the stream comes in one piece;
// - `need` for every prefix of a command: 8 until the header is there, then the whole command;
// - a palette float 7.0f (0x40E00000, a display-list call's bytes) is never taken for a call;
// - an unknown sub-command with a sound header is skipped by its length (the rest of a whole stretch still runs);
// - a 0x50 byte whose header is not one (bytes 2-3 set, odd or huge length) is an unknown opcode as before: in a whole
//   stretch the rest is left out, in the pipe the byte is skipped, and the pipe never waits for a huge length;
// - a skin command inside a display list is never run (an XD list copy it had rewritten): a list a FIFO calls (0x40,
//   s_dlDepth) and one called directly (GXCallDisplayList: callDisplayListAt's ListScope, which run.sh checks is there)
//   leave their rest out, and the stretch that called the list goes on after the call.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "gx_internal.h"

namespace gx {
static std::vector<std::string> s_ev;   // what ran
static void ev(const char* fmt, ...) {
    char b[160];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    s_ev.push_back(b);
}

// ---- what parse() calls
struct VtxLayout { uint32_t size; };
static const VtxLayout& layoutFor(int) { static VtxLayout l{4}; return l; }
static const uint8_t* decodeVertices(uint8_t op, const uint8_t* p, uint32_t cnt, const VtxLayout& L, int) {
    ev("prim %02x %u", op, cnt);
    return p + cnt * L.size;
}
static void* s_dlRec = nullptr;
static bool s_dlRecFail = false;
static uint32_t s_dlDepth = 0;
enum : uint32_t { kSnapHandle = 0xE0000000u };
struct SrcScope { SrcScope(const char*, uint32_t) {} };
static const char* s_src = "the pipe";
static uint32_t s_srcList = 0;
uint32_t g_traceLastVat;
bool g_gxStats = false;
double g_flushSeconds, g_decodeSeconds;
double monoSeconds() { return 0; }
static const uint8_t* dlSnapResolve(uint32_t, const uint8_t**, uint32_t*, uint32_t*) { ev("snap"); return nullptr; }
static void callDisplayListAt(const uint8_t*, const uint8_t*, uint32_t, uint32_t) { ev("snapcall"); }
static const uint8_t* s_list = nullptr;   // what a call (0x40) by address finds
static uint32_t s_listBroken = 0;
static const uint8_t* callableList(uint32_t phys, uint32_t) { ev("call %08x", phys); return s_list; }
void callDisplayList(const uint8_t* data, uint32_t size);   // (below: it needs parse())
void writeCP(uint8_t reg, uint32_t v) { ev("cp %02x %08x", reg, v); }
void writeBP(uint32_t v) { ev("bp %08x", v); }
void writeXF(uint16_t a, uint32_t n, const uint32_t*) { ev("xf %04x %u", a, n); }
static void loadIndexedXF(uint8_t op, uint32_t, uint32_t) { ev("ixf %02x", op); }
uint32_t ptrToPhys(const void*) { return 0; }
static int s_unknown = 0;
void logmsg(const char* fmt, ...) {
    if (strstr(fmt, "unknown FIFO opcode")) s_unknown++;
}
void skinCommand(const uint8_t* p, uint32_t len) {
    uint32_t sum = 0;
    for (uint32_t i = 0; i < len; i++) sum = sum * 31 + p[i];
    ev("skin %u %u %08x", p[1], len, sum);
}

#include "parse_extract.inc"
void callDisplayList(const uint8_t* data, uint32_t size) {   // (as callDisplayListAt's recording: a whole parse)
    ev("calldl");
    WholeScope w;
    uint32_t need = 0;
    parse(data, size, &need);
    s_listBroken += s_wholeBroken;
}
}  // namespace gx

using namespace gx;
static int s_fail = 0;
#define CHECK(c, ...)                         \
    do {                                      \
        if (!(c)) {                           \
            printf("FAIL %d: ", __LINE__);    \
            printf(__VA_ARGS__);              \
            printf("\n");                     \
            s_fail++;                         \
        }                                     \
    } while (0)

static void put8(std::vector<uint8_t>& s, uint8_t v) { s.push_back(v); }
static void put32be(std::vector<uint8_t>& s, uint32_t v) { for (int i = 3; i >= 0; i--) s.push_back(uint8_t(v >> (8 * i))); }
static void putNative(std::vector<uint8_t>& s, const void* p, size_t n) { s.insert(s.end(), (const uint8_t*)p, (const uint8_t*)p + n); }
static void bp(std::vector<uint8_t>& s, uint32_t v) { put8(s, 0x61); put32be(s, v); }
static void skin(std::vector<uint8_t>& s, uint8_t sub, const std::vector<uint8_t>& payload) {
    put8(s, 0x50); put8(s, sub); put8(s, 0); put8(s, 0);
    put32be(s, uint32_t(payload.size()));
    s.insert(s.end(), payload.begin(), payload.end());
}

// pipeRun's way: bytes collect until `need` are there, then whatever is whole runs
struct Pipe {
    std::vector<uint8_t> buf;
    uint32_t need = 1;
    void put(const uint8_t* b, size_t n) {
        buf.insert(buf.end(), b, b + n);
        if (buf.size() < need) return;
        uint32_t nd = 1;
        const uint32_t used = parse(buf.data(), uint32_t(buf.size()), &nd);
        buf.erase(buf.begin(), buf.begin() + used);
        need = buf.empty() ? 1 : nd;
    }
};

int main() {
    // ---- a stream: state, every skin command, an unknown one, a primitive, state
    std::vector<uint8_t> st, pay;
    bp(st, 0x41000001);
    pay.clear();
    {   // BUILD: id, npobj 2, two 32-byte parts
        uint32_t id = 0x00030005, n = 2;
        putNative(pay, &id, 4); putNative(pay, &n, 4);
        for (int i = 0; i < 64; i++) pay.push_back(uint8_t(i * 7));
    }
    skin(st, 1, pay);
    bp(st, 0x41000002);
    pay.clear();
    {   // PALETTE: 40 entries of 7.0f (0x40E00000: a call's opcode and a snapshot handle's nibble)
        uint32_t id = 0x00030005;
        uint16_t first = 0, n = 40;
        putNative(pay, &id, 4); putNative(pay, &first, 2); putNative(pay, &n, 2);
        const float f = 7.0f;
        for (int i = 0; i < 40 * 24; i++) putNative(pay, &f, 4);
    }
    skin(st, 2, pay);
    pay.assign(8, 0x40);   // DRAW (its bytes all 0x40)
    skin(st, 3, pay);
    pay.assign(4, 0xE0);   // FREE
    skin(st, 4, pay);
    pay.assign(12, 0x61);  // a sub-command this parser does not know: skipped by its length
    skin(st, 9, pay);
    put8(st, 0x90); put8(st, 0); put8(st, 3);   // GX_TRIANGLES, 3 vertices of 4 bytes
    for (int i = 0; i < 12; i++) put8(st, uint8_t(0x50 + i));
    bp(st, 0x41000003);

    // ---- in one piece, as a whole stretch
    s_ev.clear();
    s_unknown = 0;
    {
        WholeScope w;
        uint32_t need = 0;
        const uint32_t used = parse(st.data(), uint32_t(st.size()), &need);
        CHECK(used == st.size(), "whole: %u of %zu used", used, st.size());
        CHECK(!s_wholeBroken, "whole: an unknown sub-command broke the stretch");
    }
    const std::vector<std::string> ref = s_ev;
    int skins = 0, bps = 0, calls = 0;
    for (const std::string& e : ref) {
        skins += !e.compare(0, 5, "skin ");
        bps += !e.compare(0, 3, "bp ");
        calls += !e.compare(0, 4, "call") || !e.compare(0, 4, "snap");
    }
    CHECK(skins == 5 && bps == 3 && calls == 0 && s_unknown == 0 && ref.size() == 9, "whole: %d skin, %d bp, %d calls, %d unknown, %zu events",
          skins, bps, calls, s_unknown, ref.size());
    CHECK(ref.size() > 1 && ref[1].compare(0, 10, "skin 1 80 ") == 0, "BUILD's length: %s", ref.size() > 1 ? ref[1].c_str() : "");
    CHECK(ref.size() > 3 && ref[3].compare(0, 12, "skin 2 3856 ") == 0, "PALETTE's length: %s", ref.size() > 3 ? ref[3].c_str() : "");

    // ---- through the pipe, split in two at every byte, and byte by byte
    long splits = 0;
    for (size_t k = 0; k <= st.size(); k++) {
        s_ev.clear();
        Pipe pp;
        pp.put(st.data(), k);
        pp.put(st.data() + k, st.size() - k);
        CHECK(s_ev == ref && pp.buf.empty(), "split at %zu: %zu events, %zu bytes left", k, s_ev.size(), pp.buf.size());
        splits++;
    }
    {
        s_ev.clear();
        Pipe pp;
        for (size_t i = 0; i < st.size(); i++) pp.put(&st[i], 1);
        CHECK(s_ev == ref && pp.buf.empty(), "byte by byte: %zu events", s_ev.size());
    }
    CHECK(s_unknown == 0, "%d unknown opcodes in the pipe runs", s_unknown);

    // ---- need for every prefix of one command
    {
        std::vector<uint8_t> c;
        pay.assign(20, 0);
        skin(c, 3, pay);
        for (size_t k = 1; k < c.size(); k++) {
            uint32_t need = 0;
            s_ev.clear();
            const uint32_t used = parse(c.data(), uint32_t(k), &need);
            CHECK(used == 0 && s_ev.empty() && need == (k < 8 ? 8u : uint32_t(c.size())), "prefix %zu: used %u need %u", k, used, need);
        }
    }

    // ---- 0x50 that is not a skin header
    struct Bad { const char* what; uint8_t h[8]; };
    const Bad bad[] = {
        {"byte 2 set", {0x50, 1, 1, 0, 0, 0, 0, 0}},
        {"byte 3 set", {0x50, 1, 0, 1, 0, 0, 0, 0}},
        {"odd length", {0x50, 1, 0, 0, 0, 0, 0, 2}},
        {"huge length", {0x50, 1, 0, 0, 0, 1, 0, 0}},
    };
    for (const Bad& b : bad) {
        std::vector<uint8_t> s;
        bp(s, 0x41000004);
        s.insert(s.end(), b.h, b.h + 8);
        for (int i = 0; i < 8; i++) s.push_back(0);   // (NOPs after it)
        bp(s, 0x41000005);
        {   // a whole stretch: the rest is left out
            s_ev.clear();
            s_unknown = 0;
            WholeScope w;
            uint32_t need = 0;
            const uint32_t used = parse(s.data(), uint32_t(s.size()), &need);
            CHECK(used == s.size() && s_wholeBroken && s_unknown == 1 && s_ev.size() == 1, "%s, whole: used %u, %zu events, %d unknown",
                  b.what, used, s_ev.size(), s_unknown);
        }
        {   // the pipe: the byte is skipped, nothing waits, the state after it runs
            s_ev.clear();
            s_unknown = 0;
            uint32_t need = 1;
            const uint32_t used = parse(s.data(), uint32_t(s.size()), &need);
            int skinsHere = 0;
            for (const std::string& e : s_ev) skinsHere += !e.compare(0, 5, "skin ");
            CHECK(used == s.size() && skinsHere == 0 && s_unknown >= 1 && !s_ev.empty() && s_ev.back() == "bp 41000005",
                  "%s, pipe: used %u of %zu, %zu events, %d unknown", b.what, used, s.size(), s_ev.size(), s_unknown);
        }
    }
    // ---- a skin command in a display list: never run, the list's rest left out, the caller goes on
    {
        std::vector<uint8_t> list, fifo;
        bp(list, 0x41000010);
        pay.assign(8, 0);
        skin(list, 3, pay);   // a sound DRAW header
        bp(list, 0x41000011);
        s_list = list.data();
        bp(fifo, 0x41000012);
        put8(fifo, 0x40); put32be(fifo, 0x00100000); put32be(fifo, uint32_t(list.size()));
        bp(fifo, 0x41000013);
        s_ev.clear();
        s_unknown = 0;
        s_listBroken = 0;
        bool outerBroken;
        uint32_t used;
        {   // a FIFO stretch calls it (s_dlDepth)
            WholeScope w;
            uint32_t need = 0;
            used = parse(fifo.data(), uint32_t(fifo.size()), &need);
            outerBroken = s_wholeBroken;
        }
        const std::vector<std::string> want = {"bp 41000012", "call 00100000", "calldl", "bp 41000010", "bp 41000013"};
        CHECK(used == fifo.size() && s_ev == want && s_unknown == 1 && s_listBroken == 1 && !outerBroken && s_dlDepth == 0,
              "FIFO-called list: used %u, %zu events, %d unknown, list broken %u, stretch broken %d", used, s_ev.size(), s_unknown,
              s_listBroken, outerBroken);
        s_list = nullptr;
        // called directly (GXCallDisplayList, depth 0): callDisplayListAt's ListScope
        s_ev.clear();
        s_unknown = 0;
        {
            ListScope l;
            WholeScope w;
            uint32_t need = 0;
            used = parse(list.data(), uint32_t(list.size()), &need);
            CHECK(used == list.size() && s_wholeBroken && s_unknown == 1 && s_ev.size() == 1 && s_ev[0] == "bp 41000010",
                  "direct list: used %u, %zu events, %d unknown", used, s_ev.size(), s_unknown);
        }
        // after it, the same bytes in a stretch run (the scopes are left)
        s_ev.clear();
        {
            WholeScope w;
            uint32_t need = 0;
            used = parse(list.data(), uint32_t(list.size()), &need);
            CHECK(used == list.size() && !s_wholeBroken && s_ev.size() == 3 && s_ev[1].compare(0, 7, "skin 3 ") == 0 && s_listDepth == 0,
                  "stretch after a list: %zu events", s_ev.size());
        }
    }
    if (s_fail) return printf("FAIL stream_test: %d\n", s_fail), 1;
    printf("PASS stream_test: %zu-byte stream, %ld splits and byte by byte, every prefix's need, %zu bad headers, none run in a list\n", st.size(), splits,
           sizeof bad / sizeof bad[0]);
    return 0;
}
