// gldk: the GLSL rewrite for uam, free of deko3d and libnx so that a host test can run it (tools/rewrite_check.*).
#ifndef SMS_GX_GLDK_REWRITE_H
#define SMS_GX_GLDK_REWRITE_H

#include <stdint.h>

#include <map>
#include <string>
#include <vector>

namespace gldk {
namespace rw {

enum { VS = 0, GS = 3, FS = 4 };  // DkStage
constexpr uint32_t kLooseBinding = 14;

struct StageSrc {
    uint32_t st;
    std::string src;
};

struct Item {
    std::string name, type;
    uint32_t kind = 0;  // 0 value, 1 sampler
    int n = 0;          // array length (0: single)
    uint32_t off = 0, comps = 1, count = 1;
    uint32_t cols = 0;     // a matrix (mat3, mat4): its columns, each one vec4 in std140; 0: not a matrix
    uint32_t stride = 16;  // bytes from one array element to the next (std140: 16, a matrix 16 per column)
};

struct Rewritten {
    std::vector<StageSrc> stages;
    std::vector<Item> items;
    std::vector<std::string> blocks;
    uint32_t looseBytes = 0, slots = 0;
    int32_t clipOff = -1;
    std::map<std::string, int> attribs;  // every vertex input and the location it got (glGetAttribLocation)
    std::string error;
};


// Rewrites a program's stages (any order). Fails with out.error.
bool rewriteProgram(const std::map<std::string, int>& attribLoc, const std::map<std::string, int>& fragLoc, std::vector<StageSrc> in,
                    Rewritten& out);

}  // namespace rw
}  // namespace gldk

#endif
