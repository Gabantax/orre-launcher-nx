// Gate test of games/src/host/particlebulk.cpp itself (run.sh), with stand-ins for colo.h and the GX thread's queue:
// COLO_PARTICLE_BULK unset or 1 = 1, 0 = 0 (read once); a block goes to the GX thread's pipe (gxt::pipeBytes) while
// the pipe is forwarded, else to the pipe itself (gx::pipeWrite, what __real_GXPC_Write* do), whole and unchanged;
// an empty block writes nothing.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "../../src/host/particlebulk.cpp"

static std::string s_queued, s_direct, s_logged;
bool gx::gxt::t_forward;
void gx::gxt::pipeBytes(const void* b, uint32_t n) { s_queued.append(static_cast<const char*>(b), n); }
void gx::pipeWrite(const uint8_t* b, uint32_t n) { s_direct.append(reinterpret_cast<const char*>(b), n); }
void colo_log(const char* fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    s_logged += line;
}

#define CHECK(c)                                                       \
    do {                                                               \
        if (!(c)) {                                                    \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            return 1;                                                  \
        }                                                              \
    } while (0)

int main() {
    const char* want = getenv("PB_WANT");
    CHECK(want);
    CHECK(colo_particle_bulk() == atoi(want));
    setenv("COLO_PARTICLE_BULK", want[0] == '0' ? "1" : "0", 1);
    CHECK(colo_particle_bulk() == atoi(want));  // (read once: the game caches it too)
    CHECK(s_logged.find(std::string("COLO_PARTICLE_BULK=") + want) != std::string::npos);
    CHECK(s_logged.find('\n') == s_logged.size() - 1);  // one line

    unsigned char b[300];
    for (unsigned i = 0; i < sizeof b; i++) b[i] = (unsigned char)(i * 37 + 1);
    gx::gxt::t_forward = true;
    colo_wgpipe_bulk(reinterpret_cast<gptr>(b), 240);
    CHECK(s_queued == std::string(reinterpret_cast<char*>(b), 240) && s_direct.empty());
    gx::gxt::t_forward = false;
    colo_wgpipe_bulk(reinterpret_cast<gptr>(b + 240), 60);
    CHECK(s_direct == std::string(reinterpret_cast<char*>(b + 240), 60) && s_queued.size() == 240);
    colo_wgpipe_bulk(reinterpret_cast<gptr>(b), 0);
    gx::gxt::t_forward = true;
    colo_wgpipe_bulk(reinterpret_cast<gptr>(b), 0);
    CHECK(s_direct.size() == 60 && s_queued.size() == 240);
    printf("PASS host (COLO_PARTICLE_BULK %s -> %s)\n", getenv("PB_ENV") ? getenv("PB_ENV") : "unset", want);
    return 0;
}
