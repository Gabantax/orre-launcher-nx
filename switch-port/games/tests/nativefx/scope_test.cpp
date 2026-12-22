// COLO_NATIVE_FX's host side (games/src/host/nativefx.cpp) with a stand-in GX thread (include/gx_gxthread.h): what the
// particle pass's marks become. Run by run.sh three times, as the env decides: NFX_CASE=off (COLO_NATIVE_FX unset:
// nothing at all, the old way), queued (=1, GX thread running: 1 then 0 queued in order, nothing run on the caller),
// direct (=1, no GX thread: gxFxScope called at once).
#include <stdarg.h>
#include <stdio.h>
#include <string>
#define __SWITCH__ 1
#include "../../src/host/nativefx.cpp"

std::vector<gx::gxt::Queued> gx::gxt::g_queue;
static std::vector<int> s_calls;
void gx::gxFxScope(int on) { s_calls.push_back(on); }
extern "C" void colo_log(const char* fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); }

int main() {
    const char* c = getenv("NFX_CASE");
    const std::string mode = c ? c : "";
    colo_fx_scope(1);   // psDispMain's start ...
    colo_fx_scope(0);   // ... and end
    bool ok = false;
    if (mode == "off") ok = gx::gxt::g_queue.empty() && s_calls.empty();
    else if (mode == "queued") {
        ok = gx::gxt::g_queue.size() == 2 && s_calls.empty();   // nothing on the game's thread
        for (auto& q : gx::gxt::g_queue) q.run(q.bytes);         // the GX thread plays the queue in order
        ok = ok && s_calls == std::vector<int>{1, 0};
    } else if (mode == "direct") ok = gx::gxt::g_queue.empty() && s_calls == std::vector<int>{1, 0};
    printf("%s: scope marks, %s\n", ok ? "ok  " : "FAIL", mode.c_str());
    return ok ? 0 : 1;
}
