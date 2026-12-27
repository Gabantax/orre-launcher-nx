// Shader packs: folders on the SD card with shaders of the player's own for the finished picture (docs/shader-packs.md).
//
// What keeps them cheap on the Switch's GPU:
//  - No pack chosen: one load and a branch a frame.
//  - The pack's final shader is put into the pass that scales the picture to the screen (gx_shaderpack_format.h
//    finalSource). That pass runs every frame anyway and is bound by the memory, so what the pack computes there runs
//    mostly beside it; a pass of its own would read and write the whole screen once more (~0.45 ms handheld).
//  - The world shader (optional, and the player can turn it off) runs once a frame on the 3D picture, before the menus are
//    drawn over it (gx_render.cpp says when). The GPU blends it on: no copy of the picture, one full-screen step.
//  - The other passes draw into images of half size and less, all together at most one screen (kMaxPixels). Each is one
//    triangle larger than the image, not two that meet in a diagonal where the GPU shades pixels twice, and no image is
//    cleared: all of it is drawn over.
//  - uam compiles on its own thread (gldk_shader.cpp) and its code is kept in dk-shaders.bin: the picture goes on as it
//    was until the pack is ready, and a start with a known pack compiles nothing.
//  - The guard (shaderpack::Guard): the GPU's own timestamps say what each frame and the pack took. Where the pack
//    makes the game run slower for 10 s on end it fades out, and back in once there is room again.
//
// A shader can hang the GPU (an endless loop), and the game would then start into the same picture again. So before a pack
// whose shaders have not run yet is drawn, a file says so; the pack is proven after kProven frames and the file goes. A
// start that finds the file leaves the pack off and says why.
#include "gx_shaderpack.h"

#include <dirent.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>

#include "gx_internal.h"
#include "gl_funcs.h"
#include "gx_shaderpack_format.h"
#include "sms_gx/gx_pc.h"
#ifdef SMS_GX_DEKO3D
#include "gldk/gldk.h"
#endif

extern "C" int colo_fps(void);

namespace {

using shaderpack::Pack;

constexpr int kProven = 120;       // frames shown before a pack counts as one that works
constexpr float kFadeStep = 1.0f / 24.0f;
constexpr GLenum kCompletion = 0x91B1, kTimestamp = 0x8E28;  // GL_COMPLETION_STATUS_KHR, GL_TIMESTAMP

// ------------------------------------------------------------------ the choices: the menu's threads write, the GL thread reads

std::mutex s_mu;       // everything in this block
std::vector<Pack> s_packs;
bool s_scanned = false, s_changed = false;
std::string s_choice;  // the folder in force, "": off
std::string s_last;    // the one chosen last: stays when it is turned off, and comes back with the menu's On
int s_strength = 100, s_guardOn = 1, s_worldOn = 1;
std::map<std::string, float> s_values;  // "folder/OPTION"
std::map<std::string, uint64_t> s_proven;
ShaderPackStatus s_status;
std::atomic<uint32_t> s_asked{1};       // moves on with every change the GL thread has to look at
std::atomic<bool> s_reload{false};

std::string packsDir, choicesFile, tryFile;
int s_game = 0;

bool readWhole(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0 && out.size() <= shaderpack::kMaxFile;) out.append(buf, n);
    fclose(f);
    return true;
}

Pack readPack(const std::string& folder) {
    return shaderpack::load(folder, [&](const std::string& file, std::string& out) {
        return readWhole(packsDir + "/" + folder + "/" + file, out);
    });
}

void readChoices() {  // once, s_mu held
    static bool done = false;
    if (done) return;
    done = true;
    const char *dir = "", *file = "";
    colo_shaderpack_paths(&dir, &file, &s_game);
    packsDir = dir;
    choicesFile = file;
    tryFile = choicesFile + ".try";
    std::string text;
    if (!readWhole(choicesFile, text)) readWhole(choicesFile + ".tmp", text);  // (a save the power went off in)
    for (const std::string& line : shaderpack::split(text, '\n')) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || line[0] == '#') continue;
        const std::string key = shaderpack::trim(line.substr(0, eq)), v = shaderpack::trim(line.substr(eq + 1));
        float f;
        if (key == "pack") s_choice = v;
        else if (key == "last") s_last = v;
        else if (key == "strength") s_strength = std::max(0, std::min(100, atoi(v.c_str())));
        else if (key == "guard") s_guardOn = atoi(v.c_str()) != 0;
        else if (key == "world") s_worldOn = atoi(v.c_str()) != 0;
        else if (key.compare(0, 3, "ok/") == 0) s_proven[key.substr(3)] = strtoull(v.c_str(), nullptr, 16);
        else if (key.find('/') != std::string::npos && shaderpack::number(v, f)) s_values[key] = f;
    }
    if (!s_choice.empty()) s_last = s_choice;
    if (const char* e = getenv("SMS_SHADER_PACK")) s_choice = !strcmp(e, "0") ? "" : e;  // (settings.txt wins)
    std::string tried;
    if (!s_choice.empty() && readWhole(tryFile, tried) && shaderpack::trim(tried) == s_choice) {
        gx::logmsg("shader pack %s: the game stopped while it was tried, left off", s_choice.c_str());
        s_status.state = SHADERPACK_STOPPED;
        snprintf(s_status.error, sizeof s_status.error, "%s", s_choice.c_str());
        s_choice.clear();
        s_changed = true;
    }
    remove(tryFile.c_str());
    if (!s_choice.empty()) gx::logmsg("shader pack: %s", s_choice.c_str());
}

void scan() {  // s_mu held
    if (s_scanned) return;
    s_scanned = true;
    readChoices();
    s_packs.clear();
    std::vector<std::string> names;
    if (DIR* d = opendir(packsDir.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            std::string text;
            if (n[0] != '.' && n[0] != '_' && n.size() <= 80 && readWhole(packsDir + "/" + n + "/pack.txt", text)) names.push_back(n);
            if (names.size() >= 100) break;
        }
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) s_packs.push_back(readPack(n));
}

const Pack* packAt(int i) { return i >= 1 && i <= int(s_packs.size()) ? &s_packs[size_t(i - 1)] : nullptr; }
int chosen() {
    for (size_t i = 0; i < s_packs.size(); i++)
        if (s_packs[i].folder == s_choice) return int(i) + 1;
    return 0;
}
const shaderpack::Option* optionAt(int o) {
    const Pack* p = packAt(chosen());
    return p && o >= 0 && o < int(p->options.size()) ? &p->options[size_t(o)] : nullptr;
}
float valueOf(const std::string& folder, const shaderpack::Option& o) {
    const auto it = s_values.find(folder + "/" + o.id);
    return it == s_values.end() ? o.def : std::max(o.lo, std::min(o.hi, it->second));
}
void ask() {
    s_changed = true;
    s_asked.fetch_add(1, std::memory_order_release);
}
void setStatus(int state, const std::string& error = "") {
    std::lock_guard<std::mutex> g(s_mu);
    s_status.state = state;
    snprintf(s_status.error, sizeof s_status.error, "%s", error.c_str());
}

// ------------------------------------------------------------------ the GL thread's

struct Program {
    GLuint prog = 0, frag = 0;    // (frag: deleted with prog; until then its log can be read)
    GLint flip = -1, size = -1, imageSize = -1, time = -1, game = -1, fade = -1;
    GLint lens = -1, depth = -1, up = -1;
    GLint src = -1, dst = -1, filter = -1, sharpen = -1, gamma = -1, cc = -1;
    std::vector<GLint> options;
};
struct Live {
    Pack pack;
    std::vector<Program> passes;  // the final one last
    Program world;                // (prog 0: the pack has none)
    std::vector<GLuint> tex, fbo;
    int w = 0, h = 0;             // the images are for a picture of this size on the screen
    std::vector<float> values;
    bool ready = false;
    int shown = 0;
    bool proven = false;
};
std::unique_ptr<Live> s_live, s_next;  // in force; still compiling
uint32_t s_seen = 0;
float s_level = 0.0f;                  // 0..1: how far it is faded in
float s_strengthNow = 1.0f;
bool s_guardNow = true, s_worldNow = true;
std::atomic<bool> s_worldWanted{false};  // the GX thread: whether to look for the 3D picture's end at all
GLuint s_worldFbo = 0;                   // the EFB's colour alone (its depth is read meanwhile)
shaderpack::Guard s_guard;
uint32_t s_time = 0;                   // frames

// the GPU's clock around the present pass, read a few frames later (never waited for)
typedef void(APIENTRY* QueryCounterFn)(GLuint, GLenum);
typedef void(APIENTRY* GetQuery64Fn)(GLuint, GLenum, GLuint64*);
QueryCounterFn s_queryCounter;
GetQuery64Fn s_getQuery64;
constexpr int kRing = 8;
GLuint s_query[kRing * 2];
char s_kind[kRing];                    // 0: nothing asked, 1: the present pass alone, 2: with the pack
uint32_t s_ring = 0;
bool s_begun = false;                 // this frame has its first timestamp
double s_base = 0, s_with = 0;         // ms, a running mean
int s_baseN = 0, s_withN = 0;
GLuint s_worldQuery[kRing * 2];        // the world step's own two
bool s_worldAsked[kRing];
double s_worldMs = 0;
int s_worldN = 0;
double packMs() { return s_withN >= 8 && s_baseN >= 8 ? std::max(0.0, s_with - s_base) + (s_worldNow ? s_worldMs : 0.0) : 0.0; }

void freeImages(Live& l) {
    if (!l.fbo.empty()) glDeleteFramebuffers(GLsizei(l.fbo.size()), l.fbo.data());
    if (!l.tex.empty()) glDeleteTextures(GLsizei(l.tex.size()), l.tex.data());
    l.fbo.clear();
    l.tex.clear();
    l.w = l.h = 0;
}
void freeLive(std::unique_ptr<Live>& l) {
    if (!l) return;
    freeImages(*l);
    for (Program& p : l->passes) glDeleteProgram(p.prog);
    if (l->world.prog) glDeleteProgram(l->world.prog);
    l.reset();
}

const char* const kVs = R"(#version 330 core
uniform int u_flip;
out vec2 v_uv;
void main() {
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  v_uv = u_flip != 0 ? vec2(p.x, 1.0 - p.y) : p;
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

GLuint startProgram(const std::string& fs, GLuint& frag) {  // returns before the compile is done (gldk_shader.cpp)
    auto sh = [](GLenum type, const char* src) {
        const GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        return s;
    };
    const GLuint v = sh(GL_VERTEX_SHADER, kVs), f = sh(GL_FRAGMENT_SHADER, fs.c_str()), p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindFragDataLocation(p, 0, "o_color");
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    frag = f;
    return p;
}

void failed(const std::string& why) {
    gx::logmsg("shader pack: %s", why.c_str());
    setStatus(SHADERPACK_FAILED, why);
}

// the pack `folder` read again and its programs handed to the compiler
void start(const std::string& folder, const char* fs) {
    freeLive(s_next);
    if (folder.empty()) {
        freeLive(s_live);
        return;
    }
    auto l = std::make_unique<Live>();
    l->pack = readPack(folder);
    if (!l->pack.error.empty()) {
        freeLive(s_live);
        failed(l->pack.error);
        return;
    }
    const std::string last = shaderpack::finalSource(l->pack, fs);
    if (last.empty()) {
        failed("this version's picture pass has no place for packs");
        return;
    }
    for (size_t i = 0; i <= l->pack.passes.size(); i++) {
        Program p;
        p.prog = startProgram(i < l->pack.passes.size() ? shaderpack::passSource(l->pack, i) : last, p.frag);
        l->passes.push_back(p);
    }
    if (!l->pack.worldFile.empty()) l->world.prog = startProgram(shaderpack::worldSource(l->pack), l->world.frag);
    s_next = std::move(l);
    setStatus(SHADERPACK_LOADING);
}

// the pack being compiled: takes the old one's place once every program is there
void finish() {
    if (!s_next) return;
    Live& l = *s_next;
    const size_t programs = l.passes.size() + (l.world.prog ? 1 : 0);
    auto program = [&](size_t i) -> Program& { return i < l.passes.size() ? l.passes[i] : l.world; };
    for (size_t i = 0; i < programs; i++) {
        GLint done = GL_TRUE;
        glGetProgramiv(program(i).prog, kCompletion, &done);
        if (!done) return;
    }
    for (size_t i = 0; i < programs; i++) {
        Program& p = program(i);
        const bool last = i + 1 == l.passes.size(), world = i == l.passes.size();
        GLint ok = 0;
        glGetProgramiv(p.prog, GL_LINK_STATUS, &ok);
        if (!ok) {
            std::vector<char> log(4096);
            glGetShaderInfoLog(p.frag, GLsizei(log.size()), nullptr, log.data());  // (OpenGL: the line is here; deko3d: empty)
            if (!log[0]) glGetProgramInfoLog(p.prog, GLsizei(log.size()), nullptr, log.data());
            gx::logmsg("shader pack: %s", log.data());
            const std::string why = shaderpack::shortError(world ? l.pack.worldFile : last ? l.pack.finalFile : l.pack.passes[i].file, log.data());
            freeLive(s_next);
            freeLive(s_live);
            failed(why);
            return;
        }
        glUseProgram(p.prog);
        auto at = [&](const std::string& n) { return glGetUniformLocation(p.prog, n.c_str()); };
        glUniform1i(at("u_tex"), 0);
        for (size_t k = 0; k < std::min(i, l.pack.passes.size()); k++) glUniform1i(at("PASS" + std::to_string(k + 1)), GLint(k) + 1);
        p.flip = at("u_flip"); p.size = at("SIZE"); p.imageSize = at("IMAGE_SIZE"); p.time = at("TIME"); p.game = at("GAME");
        glUniform1i(at("u_depth"), shaderpack::kDepthUnit);
        p.lens = at("gx_lens"); p.depth = at("gx_depth"); p.up = at("gx_up");
        if (world) p.fade = at("gx_fade");
        for (const shaderpack::Option& o : l.pack.options) p.options.push_back(at(o.id));
        if (last) {
            p.fade = at("gx_fade"); p.src = at("u_src"); p.dst = at("u_dst"); p.filter = at("u_filter");
            p.sharpen = at("u_sharpen"); p.gamma = at("u_gamma"); p.cc = at("u_cc");
        }
    }
    freeLive(s_live);
    s_live = std::move(s_next);
    s_with = 0;
    s_withN = 0;
    s_worldMs = 0;
    s_worldN = 0;
    s_guard = shaderpack::Guard();
    s_level = 0.0f;
    {
        std::lock_guard<std::mutex> g(s_mu);
        const auto it = s_proven.find(l.pack.folder);
        l.proven = it != s_proven.end() && it->second == shaderpack::hash(l.pack);
    }
    if (!l.proven)
        if (FILE* f = fopen(tryFile.c_str(), "wb")) {
            fputs(l.pack.folder.c_str(), f);
            fclose(f);
        }
    setStatus(SHADERPACK_ON);
    gx::logmsg("shader pack %s: %zu passes and the final one%s, ready", l.pack.folder.c_str(), l.pack.passes.size(), l.world.prog ? ", and the world's" : "");
}

bool images(Live& l, int vw, int vh) {
    if (l.w == vw && l.h == vh) return true;
    freeImages(l);
    const size_t n = l.pack.passes.size();
    l.tex.resize(n);
    l.fbo.resize(n);
    if (n) {
        glGenTextures(GLsizei(n), l.tex.data());
        glGenFramebuffers(GLsizei(n), l.fbo.data());
    }
    for (size_t i = 0; i < n; i++) {
        const shaderpack::Pass& s = l.pack.passes[i];
        const int w = std::max(1, int(vw * s.size + 0.5)), h = std::max(1, int(vh * s.size + 0.5));
        glBindTexture(GL_TEXTURE_2D, l.tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, s.r8 ? GL_R8 : GL_RGBA8, w, h, 0, s.r8 ? GL_RED : GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        const GLint f = s.nearest ? GL_NEAREST : GL_LINEAR;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, l.fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, l.tex[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
    }
    l.w = vw;
    l.h = vh;
    return true;
}

bool canMeasure() {
#ifdef SMS_GX_DEKO3D
    return gldk::active();
#else
    return false;
#endif
}

void measure() {  // what the frames a few back took
#ifdef SMS_GX_DEKO3D
    if (!gldk::active()) return;
    const bool want = s_live != nullptr;
    gldk::wantFrameTimes(want);
    if (!want) return;
    if (!s_queryCounter) {
        s_queryCounter = reinterpret_cast<QueryCounterFn>(gldk::getProc("glQueryCounter"));
        s_getQuery64 = reinterpret_cast<GetQuery64Fn>(gldk::getProc("glGetQueryObjectui64v"));
        glGenQueries(kRing * 2, s_query);
        glGenQueries(kRing * 2, s_worldQuery);
    }
    const uint32_t at = s_ring % kRing;  // (the slot this frame writes: eight frames old, the GPU is never more than three behind)
    if (s_kind[at]) {
        GLuint64 ready = 0, a = 0, b = 0;
        s_getQuery64(s_query[at * 2 + 1], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (ready) {
            s_getQuery64(s_query[at * 2], GL_QUERY_RESULT, &a);
            s_getQuery64(s_query[at * 2 + 1], GL_QUERY_RESULT, &b);
            const double ms = b > a ? double(b - a) / 1e6 : 0;
            if (ms > 0 && ms < 50) {
                double& mean = s_kind[at] == 2 ? s_with : s_base;
                int& n = s_kind[at] == 2 ? s_withN : s_baseN;
                n = std::min(n + 1, 30);
                mean += (ms - mean) / n;
            }
        }
        s_kind[at] = 0;
    }
    const double pack = packMs();
    const double step = colo_fps() <= 30 ? shaderpack::Guard::kStep * 2 : shaderpack::Guard::kStep;
    double gpu;
    while (gldk::frameTime(&gpu)) {
        if (!s_guardNow || s_withN < 8) continue;
        if (s_guard.frame(gpu, pack, step))
            gx::logmsg("shader pack: %s (the frame %.1f ms on the GPU, the pack %.2f)", s_guard.away ? "faded out for the frame rate" : "back", gpu, pack);
    }
    if (!s_guardNow) s_guard = shaderpack::Guard();
#endif
}

// what a frame's programs have in common; w, h: the image drawn into, iw, ih: the game's picture
void common(const Live& l, const Program& p, int w, int h, int iw, int ih) {
    glUseProgram(p.prog);
    const float size[4] = {float(w), float(h), 1.0f / float(w), 1.0f / float(h)};
    const float image[4] = {float(iw), float(ih), 1.0f / float(iw), 1.0f / float(ih)};
    glUniform4fv(p.size, 1, size);
    glUniform4fv(p.imageSize, 1, image);
    glUniform1f(p.time, float(s_time % (3600 * 60)) / 60.0f);
    glUniform1i(p.game, s_game);
    for (size_t o = 0; o < p.options.size() && o < l.values.size(); o++) glUniform1f(p.options[o], l.values[o]);
}
int passW(const Live& l, size_t i) { return std::max(1, int(l.w * l.pack.passes[i].size + 0.5)); }
int passH(const Live& l, size_t i) { return std::max(1, int(l.h * l.pack.passes[i].size + 0.5)); }
void textures(const Live& l, GLuint picture) {
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, picture);
    for (size_t i = 0; i < l.tex.size(); i++) {
        glActiveTexture(GLenum(GL_TEXTURE1 + i));
        glBindSampler(GLuint(i) + 1, 0);
        glBindTexture(GL_TEXTURE_2D, l.tex[i]);
    }
}
void noTextures(const Live& l) {  // (nothing drawn later may still read an image that is drawn into next frame)
    for (size_t i = l.tex.size(); i > 0; i--) {
        glActiveTexture(GLenum(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glActiveTexture(GL_TEXTURE0);
}

// SMS_SHADER_PACK_DUMP=n or n:from (a test aid): every n-th 3D picture with a world pack on (after the first `from`), its depth and camera,
// as shader-world-1.bin to -20.bin beside the choices: what games/tests/shaderpacks/run.sh draws a pack over on a PC
void dumpWorld(const gx::WorldJob& j, const shaderpack::Lens& k) {
    static int at = -1, from = 0;
    if (at < 0) {
        const char* s = getenv("SMS_SHADER_PACK_DUMP");
        at = 0;
        if (s) sscanf(s, "%d:%d", &at, &from);
    }
    static int seen = 0, made = 0;
    if (at <= 0 || made >= 20 || ++seen <= from || seen % at) return;
    made++;
    std::vector<uint8_t> px(size_t(j.w) * size_t(j.h) * 4);
    std::vector<uint32_t> z(size_t(j.w) * size_t(j.h));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, j.read);
    glReadPixels(0, 0, j.w, j.h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glReadPixels(0, 0, j.w, j.h, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, z.data());
    if (FILE* f = fopen((choicesFile.substr(0, choicesFile.rfind('/') + 1) + "shader-world-" + std::to_string(made) + ".bin").c_str(), "wb")) {
        fprintf(f, "WORLD %d %d\n", j.w, j.h);
        const float cam[9] = {k.lens[0], k.lens[1], k.lens[2], k.lens[3], k.depth[0], k.depth[1], j.up[0], j.up[1], j.up[2]};
        fwrite(cam, 4, 9, f);
        fwrite(px.data(), 1, px.size(), f);
        fwrite(z.data(), 4, z.size(), f);
        fclose(f);
        gx::logmsg("shader pack: shader-world-%d.bin written (%dx%d)", made, j.w, j.h);
    }
}

}  // namespace

// ------------------------------------------------------------------ the 3D picture, before the menus

bool gx::shaderpackWantsWorld() { return s_worldWanted.load(std::memory_order_relaxed); }

void gx::shaderpackWorld(const WorldJob& j) {
    if (!s_live || !s_live->world.prog || !s_worldNow || s_level <= 0.0f || !s_live->w) return;
    Live& l = *s_live;
    const shaderpack::Lens k = shaderpack::lensOf(j.proj, j.vp, j.efbW, j.efbH);
    dumpWorld(j, k);
    const uint32_t at = s_ring % kRing;
    if (s_queryCounter) {
        if (s_worldAsked[at]) {  // (eight pictures old, as in measure())
            GLuint64 ready = 0, a = 0, b = 0;
            s_getQuery64(s_worldQuery[at * 2 + 1], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (ready) {
                s_getQuery64(s_worldQuery[at * 2], GL_QUERY_RESULT, &a);
                s_getQuery64(s_worldQuery[at * 2 + 1], GL_QUERY_RESULT, &b);
                const double ms = b > a ? double(b - a) / 1e6 : 0;
                if (ms > 0 && ms < 50) {
                    s_worldN = std::min(s_worldN + 1, 30);
                    s_worldMs += (ms - s_worldMs) / s_worldN;
                }
            }
        }
        s_queryCounter(s_worldQuery[at * 2], kTimestamp);
        s_worldAsked[at] = true;
    }
    for (int off : {GL_SCISSOR_TEST, GL_BLEND, GL_COLOR_LOGIC_OP, GL_DEPTH_TEST, GL_CULL_FACE, GL_CLIP_DISTANCE0, GL_CLIP_DISTANCE0 + 1}) glDisable(GLenum(off));
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_FALSE);
    glBindVertexArray(j.vao);
    textures(l, j.color);
    glActiveTexture(GLenum(GL_TEXTURE0 + shaderpack::kDepthUnit));
    glBindSampler(shaderpack::kDepthUnit, 0);
    glBindTexture(GL_TEXTURE_2D, j.depth);
    auto camera = [&](const Program& p) {
        glUniform4fv(p.lens, 1, k.lens);
        glUniform4fv(p.depth, 1, k.depth);
        const float up[4] = {j.up[0], j.up[1], j.up[2], 0.0f};
        glUniform4fv(p.up, 1, up);
        glUniform1i(p.flip, 0);  // (an EFB picture's row 0 is its top, and so is a pass's)
    };
    for (size_t i = 0; i < l.tex.size() && l.pack.passes[i].world; i++) {
        glBindFramebuffer(GL_FRAMEBUFFER, l.fbo[i]);
        glViewport(0, 0, passW(l, i), passH(l, i));
        common(l, l.passes[i], passW(l, i), passH(l, i), j.w, j.h);
        camera(l.passes[i]);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    if (j.target) {  // (with MSAA the picture read is another one than the picture drawn into)
        glBindFramebuffer(GL_FRAMEBUFFER, j.target);
    } else {
        if (!s_worldFbo) glGenFramebuffers(1, &s_worldFbo);
        glBindFramebuffer(GL_FRAMEBUFFER, s_worldFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, j.color, 0);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);  // (drawn into now)
    glViewport(0, 0, j.w, j.h);
    glEnable(GL_BLEND);
    glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ONE, GL_SRC_ALPHA, GL_ZERO, GL_ONE);  // picture * a + rgb; the EFB's own alpha stays
    common(l, l.world, j.w, j.h, j.w, j.h);
    camera(l.world);
    glUniform1f(l.world.fade, s_level * s_strengthNow);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_BLEND);
    glActiveTexture(GLenum(GL_TEXTURE0 + shaderpack::kDepthUnit));
    glBindTexture(GL_TEXTURE_2D, 0);
    noTextures(l);
    if (s_queryCounter) s_queryCounter(s_worldQuery[at * 2 + 1], kTimestamp);
}

// ------------------------------------------------------------------ the present pass

void gx::shaderpackBegin() {
    s_begun = false;
    measure();
    if (!s_live || !s_queryCounter) return;
    s_begun = true;
    s_queryCounter(s_query[s_ring % kRing * 2], kTimestamp);
    s_kind[s_ring % kRing] = 1;  // (shaderpackDraw makes it 2)
}
void gx::shaderpackEnd() {
    if (!s_live || !s_begun) return;
    s_queryCounter(s_query[s_ring % kRing * 2 + 1], kTimestamp);
    s_ring++;
    if (s_time % 30 == 0) {
        std::lock_guard<std::mutex> g(s_mu);
        s_status.ms = float(packMs());
        if (s_status.state == SHADERPACK_ON || s_status.state == SHADERPACK_AWAY) s_status.state = s_guard.away ? SHADERPACK_AWAY : SHADERPACK_ON;
    }
}

bool gx::shaderpackDraw(const char* vs, const char* fs, unsigned tex, int w, int h, int ox, int oy, int vw, int vh,
                        unsigned vao, unsigned target, const PostSettings& post, const float cc[16]) {
    (void)vs;
    const uint32_t asked = s_asked.load(std::memory_order_acquire);
    if (asked != s_seen) {
        static std::string folder;
        std::string now;
        const bool again = s_reload.exchange(false);
        {
            std::lock_guard<std::mutex> g(s_mu);
            readChoices();
            now = s_choice;
            s_strengthNow = float(s_strength) / 100.0f;
            s_guardNow = s_guardOn != 0;
            s_worldNow = s_worldOn != 0;
        }
        if (now != folder || again) {
            folder = now;
            start(folder, fs);
        }
        std::lock_guard<std::mutex> g(s_mu);
        for (Live* l : {s_live.get(), s_next.get()})
            if (l) {
                l->values.clear();
                for (const shaderpack::Option& o : l->pack.options) l->values.push_back(valueOf(l->pack.folder, o));
            }
        s_seen = asked;
    }
    finish();
    s_worldWanted.store(s_live && s_live->world.prog && s_worldNow && s_strengthNow > 0.0f && !(s_guard.away && s_level <= 0.0f), std::memory_order_relaxed);
    if (!s_live || vw <= 0 || vh <= 0) return false;
    Live& l = *s_live;
    s_time++;
    // the present pass alone is measured first: the pack's cost is what comes on top of it
    if (canMeasure() && s_baseN < 8) return false;
    s_level = s_guard.away ? std::max(0.0f, s_level - kFadeStep) : std::min(1.0f, s_level + kFadeStep);
    const float fade = s_level * s_strengthNow;
    if (fade <= 0.0f) return false;
    if (!images(l, vw, vh)) {
        freeLive(s_live);
        failed("no memory for the pack's images");
        return false;
    }
    if (s_begun) s_kind[s_ring % kRing] = 2;
    glBindVertexArray(vao);
    textures(l, tex);
    for (size_t i = 0; i < l.passes.size(); i++) {
        const bool last = i + 1 == l.passes.size();
        if (!last && l.pack.passes[i].world) continue;
        const Program& p = l.passes[i];
        const int pw = last ? vw : passW(l, i), ph = last ? vh : passH(l, i);
        glBindFramebuffer(GL_FRAMEBUFFER, last ? target : l.fbo[i]);
        glViewport(last ? ox : 0, last ? oy : 0, pw, ph);
        common(l, p, pw, ph, w, h);
        glUniform1i(p.flip, last ? 1 : 0);  // the picture's row 0 is its top, the window's its bottom
        if (last) {
            glUniform1f(p.fade, fade);
            glUniform2f(p.src, float(w), float(h));
            glUniform2f(p.dst, float(vw), float(vh));
            glUniform1i(p.filter, post.filter >= 3 ? 0 : post.filter);  // (FSR and NIS are passes of their own: bilinear)
            glUniform1f(p.sharpen, post.sharpen);
            glUniform1f(p.gamma, post.gamma);
            glUniform4fv(p.cc, 4, cc);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    noTextures(l);
    if (!l.proven && ++l.shown >= kProven) {
        l.proven = true;
        remove(tryFile.c_str());
        {
            std::lock_guard<std::mutex> g(s_mu);
            s_proven[l.pack.folder] = shaderpack::hash(l.pack);
            s_changed = true;
        }
        shaderpack_save();
    }
    return true;
}

// ------------------------------------------------------------------ the menu's side

#define LOCKED std::lock_guard<std::mutex> lock(s_mu); scan()

extern "C" {

void shaderpack_status(ShaderPackStatus* out) {
    LOCKED;
    *out = s_status;
}
int shaderpack_count(void) { LOCKED; return int(s_packs.size()) + 1; }
// (the strings stay until the next reload, which only the menu's own thread asks for)
const char* shaderpack_name(int i) { LOCKED; const Pack* p = packAt(i); return p ? p->name.c_str() : "Off"; }
const char* shaderpack_author(int i) { LOCKED; const Pack* p = packAt(i); return p ? p->author.c_str() : ""; }
const char* shaderpack_about(int i) { LOCKED; const Pack* p = packAt(i); return p ? p->about.c_str() : ""; }
int shaderpack_chosen(void) { LOCKED; return chosen(); }
void shaderpack_choose(int i) {
    LOCKED;
    const Pack* p = packAt(i);
    s_choice = p ? p->folder : "";
    if (p) s_last = p->folder;
    s_status = ShaderPackStatus{};
    if (p) s_status.state = SHADERPACK_LOADING;
    ask();
}
int shaderpack_last(void) {
    LOCKED;
    if (const int c = chosen()) return c;
    for (size_t i = 0; i < s_packs.size(); i++)
        if (s_packs[i].folder == s_last) return int(i) + 1;
    return s_packs.empty() ? 0 : 1;
}
int shaderpack_strength(void) { LOCKED; return s_strength; }
void shaderpack_set_strength(int percent) { LOCKED; s_strength = std::max(0, std::min(100, percent)); ask(); }
int shaderpack_guard(void) { LOCKED; return s_guardOn; }
void shaderpack_set_guard(int on) { LOCKED; s_guardOn = on != 0; ask(); }
int shaderpack_has_world(void) {
    LOCKED;
    const Pack* p = packAt(chosen());
    return p && p->error.empty() && !p->worldFile.empty();
}
int shaderpack_world(void) { LOCKED; return s_worldOn; }
void shaderpack_set_world(int on) { LOCKED; s_worldOn = on != 0; ask(); }
int shaderpack_options(void) {
    LOCKED;
    const Pack* p = packAt(chosen());
    return p && p->error.empty() ? int(p->options.size()) : 0;
}
const char* shaderpack_option_label(int o) { LOCKED; const auto* x = optionAt(o); return x ? x->label.c_str() : ""; }
int shaderpack_option_count(int o) { LOCKED; const auto* x = optionAt(o); return x ? x->count() : 0; }
int shaderpack_option_get(int o) { LOCKED; const auto* x = optionAt(o); return x ? x->index(valueOf(s_choice, *x)) : 0; }
void shaderpack_option_set(int o, int value) {
    LOCKED;
    const auto* x = optionAt(o);
    if (!x || value < 0 || value >= x->count()) return;
    s_values[s_choice + "/" + x->id] = x->value(value);
    ask();
}
void shaderpack_option_name(int o, int value, char* out, int size) {
    LOCKED;
    const auto* x = optionAt(o);
    if (!x) snprintf(out, size_t(size), "%s", "");
    else if (x->lo == 0 && x->hi == 1 && x->step == 1) snprintf(out, size_t(size), "%s", value ? "On" : "Off");
    else snprintf(out, size_t(size), "%.4g", double(x->value(value)));
}
void shaderpack_reload(void) {
    std::lock_guard<std::mutex> lock(s_mu);
    s_scanned = false;
    scan();
    s_status = ShaderPackStatus{};
    if (!s_choice.empty()) s_status.state = SHADERPACK_LOADING;
    s_reload.store(true);
    ask();
}
void shaderpack_save(void) {
    std::lock_guard<std::mutex> lock(s_mu);
    if (!s_changed || choicesFile.empty()) return;
    s_changed = false;
    const std::string tmp = choicesFile + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) {
        gx::logmsg("shader pack: cannot write %s", tmp.c_str());
        return;
    }
    fprintf(f, "# The shader pack chosen in the game's Settings, and its options.\npack=%s\nlast=%s\nstrength=%d\nguard=%d\nworld=%d\n", s_choice.c_str(), s_last.c_str(), s_strength, s_guardOn, s_worldOn);
    for (const auto& v : s_values) fprintf(f, "%s=%.6g\n", v.first.c_str(), double(v.second));
    for (const auto& v : s_proven) fprintf(f, "ok/%s=%llx\n", v.first.c_str(), (unsigned long long)v.second);
    const bool ok = fclose(f) == 0;
    remove(choicesFile.c_str());  // (the Switch's rename does not replace a file)
    if (!ok || rename(tmp.c_str(), choicesFile.c_str())) gx::logmsg("shader pack: cannot write %s", choicesFile.c_str());
}

}  // extern "C"
