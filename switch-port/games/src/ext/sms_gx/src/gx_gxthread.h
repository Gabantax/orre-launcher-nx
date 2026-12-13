// The GX thread (Nintendo Switch, SMS_GX_THREAD=1): the GameCube's GPU front end on a thread of its own.
//
// The game's thread only hands its GX work over: every call into sms_gx that touches the renderer's
// state (GX register writes, draws, copies, the port's own GXPC_* switches) is queued here as a command,
// and the bytes the game writes through the write-gather pipe are queued between them in the order they
// came. The GX thread runs the commands as the game's thread ran them before: it parses the pipe,
// decodes vertices, batches, uploads and hands GL to the GL thread (gx_glthread.h), whose only producer
// it then is. Calls that return something wait for the GX thread to get there (sync), as do the game's
// GXDrawDone and its peeks. GXSetDrawDone is done for the game once the frame's texture copies are (the
// GX thread finishes the frame meanwhile); the draw sync token's callback is delivered back on the game's
// thread as an interrupt (port_gx_defer), as the console's GPU raises it.
//
// The calls are queued by the linker: tools/link_switch.py links with --wrap=<name> for every
// __wrap_<name> in gx_gxthread.cpp, so the game's and the host's calls go through the wrappers there,
// and sms_gx's own calls inside its objects (on the GX thread) go straight to the functions.
//
// One producer at a time: the game's threads run one at a time (host/os.c).
#ifndef SMS_GX_GXTHREAD_H
#define SMS_GX_GXTHREAD_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <atomic>
#include <type_traits>

namespace gx {
// gx_fifo.cpp: the GX thread's end of the pipe (bytes as the game wrote them, in order)
void pipeConsume(const uint8_t* bytes, uint32_t n);
// gx_fifo.cpp: the pipe's buffer becomes the GX thread's (the game's writes are queued from now on)
void pipeTakeOver();

namespace gxt {

extern std::atomic<bool> g_running;
// Pokémon XD: the game's thread is recording into a FIFO the GPU runs later (gx_api.cpp GXPC_FifoRecord). The API
// only encodes then, into the game's memory (and its own copy of the state), so its calls run on the game's thread,
// at once; what the FIFO does when it runs (GXPC_FifoRun) is queued, with a copy of its bytes.
extern std::atomic<bool> g_fifoRec;
extern thread_local bool t_onGx;

// The GX thread runs and the caller is not it: the call is to be queued.
inline bool forwardAlways() { return g_running.load(std::memory_order_relaxed) && !t_onGx; }
// (the recording flag first: while Pokemon XD records, every word it writes asked for the thread-local t_onGx, a call
// to __aarch64_read_tp each, ~2 % of the game's thread on the console; the result is the same)
inline bool forward() {
    return !g_fifoRec.load(std::memory_order_relaxed) && forwardAlways();
}
// the pipe's bytes (GXPC_Write*): to the GX thread unless a FIFO is recorded
inline bool forwardPipe() { return !g_fifoRec.load(std::memory_order_relaxed) && forwardAlways(); }
// calls that touch the renderer itself even while a FIFO is recorded (the port's GXPC_ switches, waits for the GPU,
// peeks, the texture cache): queued always
constexpr bool sameName(const char* a, const char* b) { return *a == *b && (!*a || sameName(a + 1, b + 1)); }
constexpr bool alwaysQueued(const char* n) {
    return (n[0] == 'G' && n[1] == 'X' && n[2] == 'P' && n[3] == 'C' && n[4] == '_') || sameName(n, "GXInvalidateTexAll") ||
           sameName(n, "GXPeekARGB") || sameName(n, "GXPeekZ") || sameName(n, "GXWaitDrawDone") || sameName(n, "GXDrawDone");
}
inline bool onGxThread() { return t_onGx; }

typedef void (*Thunk)(void* payload);
// A command of `bytes` payload (16-byte aligned) that the GX thread passes to fn.
void* reserve(Thunk fn, size_t bytes);
void publish();
void waitFlag(const std::atomic<int>& done);
void signalFlag(std::atomic<int>& done);
void finish();  // waits until everything queued so far has run
// Pokemon XD polls a draw sync token while it records: the token the GX thread has reached, once it differs from `last`
// (the game's thread sleeps until the GX thread passes the next token, or everything queued has run); SMS_GX_TOKEN_SLEEP=0:
// finish() as before
bool tokenSleep();
uint16_t waitToken(uint16_t last);
// gx_fifo.cpp: the GX thread passed a draw sync token
void tokenPassed();
// wakes the GX thread for what is queued (it wakes by itself only after 16 KiB of commands)
void wake();
// the game's writes through the pipe, queued in order with the commands
void pipeBytes(const void* bytes, uint32_t n);
// counts a wait of the game's thread for the GX thread (SMS_GX_THREAD_LOG)
void noteSync(const char* what);
// the renderer's state touched from another thread while the GX thread runs: a call that is not
// queued (a wrapper missing). Logged once per place, with the caller.
void stray(const char* where, void* caller);
#define GXT_CHECK(where)                                                                 \
    do {                                                                                 \
        if (::gx::gxt::forward()) ::gx::gxt::stray(where, __builtin_return_address(0)); \
    } while (0)

template <class F> void callThunk(void* p) { (*static_cast<F*>(p))(); }

template <class F> void post(const F& f) {
    static_assert(std::is_trivially_copyable<F>::value, "queued commands are copied bytewise");
    void* p = reserve(&callThunk<F>, sizeof(F));
    memcpy(p, &f, sizeof(F));
    publish();
}

// Runs f on the GX thread and waits for it (f may use the caller's locals by reference).
template <class F> void sync(const char* what, F&& f) {
    typedef typename std::remove_reference<F>::type Fn;
    struct Call {
        Fn* f;
        std::atomic<int>* done;
        void operator()() const {
            (*f)();
            signalFlag(*done);
        }
    };
    noteSync(what);
    std::atomic<int> done(0);
    post(Call{&f, &done});
    waitFlag(done);
}

}  // namespace gxt
}  // namespace gx

#endif
