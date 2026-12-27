// Test stand-in for sms_gx's gx_gxthread.h (scope_test.cpp): forward() as NFX_FORWARD says, post() runs nothing but
// records what it queued, so the test sees what host/nativefx.cpp hands the GX thread and in which order.
#pragma once
#include <stdlib.h>
#include <string.h>
#include <type_traits>
#include <vector>
namespace gx {
void gxFxScope(int on);
namespace gxt {
struct Queued { void (*run)(const void*); unsigned char bytes[16]; };
extern std::vector<Queued> g_queue;
inline bool forward() { const char* e = getenv("NFX_FORWARD"); return e && e[0] == '1'; }
template <class F> void post(const F& f) {
    static_assert(std::is_trivially_copyable<F>::value && sizeof(F) <= 16, "queued commands are copied bytewise");
    Queued q;
    q.run = [](const void* p) { (*static_cast<const F*>(p))(); };
    memcpy(q.bytes, &f, sizeof(F));
    g_queue.push_back(q);
}
}  // namespace gxt
}  // namespace gx
