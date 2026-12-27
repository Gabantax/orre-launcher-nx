// Shader packs (docs/shader-packs.md), the part without a GPU: a pack's pack.txt read and checked, its shaders put
// together, and the frame rate guard's arithmetic. Header only, no libnx and no GL: games/tests/shaderpacks runs it on a PC.
#ifndef SMS_GX_SHADERPACK_FORMAT_H
#define SMS_GX_SHADERPACK_FORMAT_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>

namespace shaderpack {

// The limits, chosen for the Tegra X1 (handheld: 21 GB/s for the CPU, the GPU and the screen together). A full-screen pass
// reads and writes 7 MB, ~0.45 ms at the handheld clocks, whatever it computes. So the final shader is no pass of its own
// (it is put into the pass that scales the picture to the screen, which runs anyway), and all other passes together may
// write kMaxPixels screens: four at half size, or one whole one.
//
// The world shader is a step of its own, on the 3D picture before the game draws its menus and texts over it. It only adds
// to the picture and dims it (the GPU's blending), so the picture need not be copied for it to read.
constexpr int kFormat = 1, kMaxPasses = 6, kMaxOptions = 8;
constexpr int kDepthUnit = kMaxPasses + 1;  // the texture units: the picture 0, the passes from 1
constexpr double kMaxPixels = 1.0;
constexpr size_t kMaxFile = 64 * 1024;

struct Option {
    std::string id, label;
    float def = 0, lo = 0, hi = 1, step = 1;
    int count() const { return int((hi - lo) / step + 0.5f) + 1; }
    int index(float v) const {
        const int i = int((v - lo) / step + 0.5f);
        return i < 0 ? 0 : i >= count() ? count() - 1 : i;
    }
    float value(int i) const { return i + 1 >= count() ? hi : lo + step * float(i); }
};
struct Pass {
    std::string file, source;
    double size = 0.5;    // of the picture's place on the screen, both ways
    bool r8 = false;      // one channel: a quarter of the bytes
    bool nearest = false;
    bool world = false;   // drawn before the world shader, from the 3D picture and its depth
};
struct Pack {
    std::string folder, name, author, about;
    std::vector<Pass> passes;
    std::string finalFile = "final.glsl", finalSource;
    std::string worldFile, worldSource;  // "": the pack has none
    std::vector<Option> options;
    std::string error;  // why it cannot be used ("": it can)
};

typedef std::function<bool(const std::string& file, std::string& out)> ReadFile;  // a file of the pack's folder

inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
inline std::vector<std::string> split(const std::string& s, char at) {
    std::vector<std::string> v;
    size_t b = 0;
    for (size_t e; (e = s.find(at, b)) != std::string::npos; b = e + 1) v.push_back(trim(s.substr(b, e - b)));
    v.push_back(trim(s.substr(b)));
    return v;
}
inline bool number(const std::string& s, float& out) {
    char* end = nullptr;
    const float v = strtof(s.c_str(), &end);
    if (s.empty() || *end || !std::isfinite(v)) return false;
    out = v;
    return true;
}
// a plain file name of the pack's own folder: no way out of it
inline bool plainFile(const std::string& f) {
    return !f.empty() && f.size() <= 64 && f[0] != '.' && f.find_first_of("/\\:") == std::string::npos;
}
inline bool optionId(const std::string& s) {
    if (s.empty() || s.size() > 24 || s[0] < 'A' || s[0] > 'Z') return false;
    for (char c : s)
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
    if (s.compare(0, 4, "PASS") == 0 || s.find("__") != std::string::npos) return false;
    for (const char* taken : {"SIZE", "IMAGE_SIZE", "IMAGE", "TIME", "GAME", "UP", "FAR"})
        if (s == taken) return false;
    return true;
}

// The words a pack's shader leaves to us, outside comments ("": none). Its inputs are declared for it, and gldk's
// rewrite (gldk_rewrite.cpp) reads the declarations line by line.
inline std::string forbidden(const std::string& src) {
    std::string word, line;
    bool lineComment = false, block = false;
    for (size_t i = 0; i <= src.size(); i++) {
        const char c = i < src.size() ? src[i] : '\n', n = i + 1 < src.size() ? src[i + 1] : '\0';
        if (c == '\0') return "a zero byte";
        if (lineComment) { if (c != '\n') continue; lineComment = false; }
        else if (block) { if (c == '*' && n == '/') { block = false; i++; } continue; }
        else if (c == '/' && n == '/') { lineComment = true; }
        else if (c == '/' && n == '*') { block = true; i++; }
        const bool w = !lineComment && !block && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '#');
        if (w) { word += c; continue; }
        for (const char* bad : {"#version", "#extension", "#line", "uniform", "layout", "main", "discard", "gl_FragDepth", "o_color"})
            if (word == bad) return word;
        if (word.compare(0, 5, "gldk_") == 0 || word.compare(0, 3, "gx_") == 0) return word;
        word.clear();
    }
    return block ? "a comment without an end" : "";
}

inline Pack parse(const std::string& folder, const std::string& text) {
    Pack p;
    p.folder = p.name = folder;
    double pixels = 0;
    int lineNo = 0;
    auto fail = [&](const std::string& why) {
        if (p.error.empty()) p.error = "pack.txt:" + std::to_string(lineNo) + ": " + why;
    };
    std::string all = text;
    if (all.compare(0, 3, "\xEF\xBB\xBF") == 0) all.erase(0, 3);
    for (const std::string& line : split(all, '\n')) {
        lineNo++;
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) { fail("no = in the line"); continue; }
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (key == "format") {
            if (atoi(value.c_str()) != kFormat) fail("format " + value + " is for another version of the game (this one: 1)");
        } else if (key == "name") { if (!value.empty()) p.name = value.substr(0, 60);
        } else if (key == "author") { p.author = value.substr(0, 60);
        } else if (key == "about") { p.about = value.substr(0, 200);
        } else if (key == "final") {
            if (!plainFile(value)) fail("final: not a file name");
            else p.finalFile = value;
        } else if (key == "world") {
            if (!plainFile(value)) fail("world: not a file name");
            else p.worldFile = value;
        } else if (key == "pass") {
            // pass = file | size=1/2 | store=r8 | filter=nearest | at=world
            const std::vector<std::string> v = split(value, '|');
            Pass s;
            s.file = v[0];
            if (!plainFile(s.file)) { fail("pass: not a file name"); continue; }
            for (size_t i = 1; i < v.size(); i++) {
                if (v[i] == "size=1") s.size = 1;
                else if (v[i] == "size=1/2") s.size = 0.5;
                else if (v[i] == "size=1/4") s.size = 0.25;
                else if (v[i] == "size=1/8") s.size = 0.125;
                else if (v[i] == "store=r8") s.r8 = true;
                else if (v[i] == "store=rgba8") s.r8 = false;
                else if (v[i] == "filter=nearest") s.nearest = true;
                else if (v[i] == "filter=linear") s.nearest = false;
                else if (v[i] == "at=world") s.world = true;
                else fail("pass: \"" + v[i] + "\" (size=1, 1/2, 1/4, 1/8; store=rgba8, r8; filter=linear, nearest; at=world)");
            }
            pixels += s.size * s.size;
            if (int(p.passes.size()) >= kMaxPasses) fail("more than 6 passes");
            else if (s.world && !p.passes.empty() && !p.passes.back().world) fail("the passes with at=world come first");
            else if (pixels > kMaxPixels + 1e-6) fail("the passes together draw more than one screen: make them smaller (size=1/2, 1/4)");
            else p.passes.push_back(s);
        } else if (key == "option") {
            // option = NAME | Label | default | lowest | highest | step
            const std::vector<std::string> v = split(value, '|');
            Option o;
            if (v.size() != 6) { fail("option: NAME | Label | default | lowest | highest | step"); continue; }
            o.id = v[0];
            o.label = v[1].empty() ? v[0] : v[1].substr(0, 40);
            if (!optionId(o.id)) { fail("option: \"" + o.id + "\" is no free name (capitals, digits and _)"); continue; }
            for (const Option& x : p.options)
                if (x.id == o.id) fail("option " + o.id + " twice");
            if (!number(v[2], o.def) || !number(v[3], o.lo) || !number(v[4], o.hi) || !number(v[5], o.step) || o.step <= 0 ||
                o.hi <= o.lo || o.def < o.lo || o.def > o.hi || (o.hi - o.lo) / o.step > 200) {
                fail("option " + o.id + ": the numbers do not fit (default within lowest to highest, at most 200 steps)");
                continue;
            }
            if (int(p.options.size()) >= kMaxOptions) fail("more than 8 options");
            else p.options.push_back(o);
        } else {
            fail("\"" + key + "\" is not known");
        }
    }
    if (p.worldFile.empty() && !p.passes.empty() && p.passes[0].world) fail("a pass with at=world needs a line world = file");
    return p;
}

// pack.txt and every shader it names
inline Pack load(const std::string& folder, const ReadFile& read) {
    std::string text;
    if (!read("pack.txt", text)) {
        Pack p;
        p.folder = p.name = folder;
        p.error = "pack.txt cannot be read";
        return p;
    }
    Pack p = parse(folder, text);
    auto shader = [&](const std::string& file, std::string& out) {
        if (!p.error.empty()) return;
        if (!read(file, out)) { p.error = file + " cannot be read"; return; }
        if (out.compare(0, 3, "\xEF\xBB\xBF") == 0) out.erase(0, 3);
        if (out.size() > kMaxFile) { p.error = file + " is larger than 64 KiB"; return; }
        const std::string bad = forbidden(out);
        if (!bad.empty()) p.error = file + ": \"" + bad + "\" cannot be used in a pack";
    };
    for (Pass& s : p.passes) shader(s.file, s.source);
    if (!p.worldFile.empty()) shader(p.worldFile, p.worldSource);
    shader(p.finalFile, p.finalSource);
    return p;
}

inline uint64_t hash(const Pack& p) {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const std::string& s) {
        for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
        h = (h ^ 0xFF) * 1099511628211ull;
    };
    for (const Pass& s : p.passes) { add(s.source); add(std::to_string(s.size) + (s.r8 ? "r" : "c") + (s.world ? "w" : "")); }
    if (!p.worldFile.empty()) add(p.worldSource);
    add(p.finalSource);
    return h;
}

// what every shader of a pack may use, declared line by line (gldk_rewrite.cpp). passes: how many passes come before it;
// it can read those of its own step (world or picture)
enum class Step { Picture, Final, WorldPass, World };
inline std::string inputs(const Pack& p, size_t passes, Step step) {
    const bool world = step == Step::WorldPass || step == Step::World;
    std::string s;
    if (step == Step::Picture || step == Step::WorldPass) s += "uniform sampler2D u_tex;\n";  // (Final: the present pass has it)
    for (size_t i = 0; i < passes; i++)
        if (p.passes[i].world == world) s += "uniform sampler2D PASS" + std::to_string(i + 1) + ";\n";
    s += "uniform vec4 SIZE;\nuniform vec4 IMAGE_SIZE;\nuniform float TIME;\nuniform int GAME;\n";
    for (const Option& o : p.options) s += "uniform float " + o.id + ";\n";
    if (step != Step::World)  // (the world shader draws into the picture: it cannot read it)
        s += "vec3 image(vec2 uv) { return texture(u_tex, uv).rgb; }\n"
             "vec3 imageSmooth(vec2 uv) {\n"
             "  vec2 d = IMAGE_SIZE.zw;\n"
             "  return 0.25 * (texture(u_tex, uv + vec2(-d.x, -d.y)).rgb + texture(u_tex, uv + vec2(d.x, -d.y)).rgb +\n"
             "                 texture(u_tex, uv + vec2(-d.x, d.y)).rgb + texture(u_tex, uv + vec2(d.x, d.y)).rgb);\n"
             "}\n";
    s += "float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }\n";
    if (world)
        // gx_lens: uv = xy + zw * place.xy / distance. gx_depth: distance = y / (depth - x)
        s += "uniform sampler2D u_depth;\nuniform vec4 gx_lens;\nuniform vec4 gx_depth;\nuniform vec4 gx_up;\n"
             "#define UP gx_up.xyz\n"
             "const float FAR = 1.0e6;\n"
             "float distanceAt(vec2 uv) {\n"
             "  float d = texture(u_depth, uv).r;\n"
             "  return d > 0.999998 ? FAR : clamp(gx_depth.y / (d - gx_depth.x), 0.0, FAR);\n"
             "}\n"
             "vec3 placeOf(vec2 uv, float away) { return vec3((uv - gx_lens.xy) / gx_lens.zw * away, -away); }\n"
             "vec3 placeAt(vec2 uv) { return placeOf(uv, distanceAt(uv)); }\n"
             "vec2 uvOf(vec3 place) { return gx_lens.xy + gx_lens.zw * place.xy / max(-place.z, 0.001); }\n"
             "vec3 normalAt(vec2 uv) {\n"
             "  vec2 d = IMAGE_SIZE.zw;\n"
             "  vec3 c = placeAt(uv);\n"
             "  vec3 l = c - placeAt(uv - vec2(d.x, 0.0)), r = placeAt(uv + vec2(d.x, 0.0)) - c;\n"
             "  vec3 u = c - placeAt(uv - vec2(0.0, d.y)), b = placeAt(uv + vec2(0.0, d.y)) - c;\n"
             "  vec3 x = abs(l.z) < abs(r.z) ? l : r, y = abs(u.z) < abs(b.z) ? u : b;\n"
             "  vec3 n = cross(y, x);\n"
             "  return n / max(length(n), 1.0e-9);\n"
             "}\n";
    return s;
}
inline std::string passSource(const Pack& p, size_t i) {
    return "#version 330 core\n" + inputs(p, i, p.passes[i].world ? Step::WorldPass : Step::Picture) +
           "in vec2 v_uv;\nout vec4 o_color;\n#line 1\n" + p.passes[i].source + "\nvoid main() {\n  o_color = pass(v_uv);\n}\n";
}
// world(): what is added to the 3D picture, and in the fourth channel how much of the picture stays. Blended by the GPU.
inline std::string worldSource(const Pack& p) {
    return "#version 330 core\n" + inputs(p, p.passes.size(), Step::World) +
           "uniform float gx_fade;\nin vec2 v_uv;\nout vec4 o_color;\n#line 1\n" + p.worldSource +
           "\nvoid main() {\n  vec4 w = clamp(world(v_uv), 0.0, 1.0);\n  o_color = vec4(w.rgb * gx_fade, mix(1.0, w.a, gx_fade));\n}\n";
}
// The game's camera as the shaders above take it. proj: XF's six projection values (perspective); vp: XF's viewport
// (scale x y z, centre x y z, the centre in EFB pixels without the 342 offset); w, h: the EFB in its own pixels.
// Inverts the vertex shader's transform (gx_shader.cpp).
struct Lens { float lens[4], depth[4]; };
inline Lens lensOf(const float proj[6], const float vp[6], float w, float h) {
    Lens l{};
    l.lens[0] = (vp[3] - vp[0] * proj[1]) / w;
    l.lens[1] = (vp[4] - vp[1] * proj[3]) / h;
    l.lens[2] = vp[0] * proj[0] / w;
    l.lens[3] = vp[1] * proj[2] / h;
    const double full = 16777215.0;
    l.depth[0] = float((double(vp[5]) - double(vp[2]) * proj[4]) / full);
    l.depth[1] = float(double(vp[2]) * proj[5] / full);
    return l;
}
// The present pass (gx_render.cpp kScaleFs) with the pack's shade() in it: after the picture is scaled and sharpened,
// before the colour correction and the brightness. "": the present pass no longer has the two places this goes to.
inline std::string finalSource(const Pack& p, const std::string& present) {
    const std::string mainAt = "void main() {", colourAt = "  c = colorCorrect(c);";
    std::string s = present;
    const size_t m = s.find(mainAt);
    if (m == std::string::npos || s.find(colourAt, m) == std::string::npos || s.find("vec3 c = ", m) == std::string::npos) return "";
    // (the present pass's own functions keep their names; a pack may use them for its own)
    static const char* const own[] = {"fetch", "areaSample", "colorCorrect"};
    std::string user = inputs(p, p.passes.size(), Step::Final) + "uniform float gx_fade;\n";
    for (const char* n : own) user += std::string("#define ") + n + " pack_" + n + "\n";
    user += "#line 1\n" + p.finalSource + "\n";
    for (const char* n : own) user += std::string("#undef ") + n + "\n";
    s.insert(s.find(colourAt, m), "  c = mix(c, clamp(shade(v_uv, c), 0.0, 1.0), gx_fade);\n");
    s.insert(m, user);
    return s;
}

// The compiler's first error, short enough for the menu ("final.glsl:12: ..."): Mesa writes "0:12(5): error: ..."
inline std::string shortError(const std::string& file, const std::string& log) {
    const size_t e = log.find("error");
    if (e == std::string::npos) return file + ": " + trim(log.substr(0, 120));
    size_t b = log.rfind('\n', e), end = log.find('\n', e);
    b = b == std::string::npos ? 0 : b + 1;
    std::string line = log.substr(b, end == std::string::npos ? end : end - b);
    int source = 0, no = 0;
    const size_t at = line.find("0:");
    const size_t msg = line.find("error");
    std::string where = file;
    if (at != std::string::npos && at < msg && sscanf(line.c_str() + at, "%d:%d", &source, &no) == 2) where += ":" + std::to_string(no);
    std::string what = line.substr(msg + 5);
    while (!what.empty() && (what[0] == ':' || what[0] == ' ')) what.erase(0, 1);
    return where + ": " + what.substr(0, 160);
}

// The frame rate guard. A single frame whose GPU work goes past the screen's step (16.7 ms) is shown in time all the same:
// two pictures wait in the queue before it. Only a place where the GPU takes longer than a step on average runs slower. So the
// guard looks at the mean of kWindow frames, and fades the pack out where kLate such windows in a row (10 s) are over the
// step and would (nearly) not be without the pack: a pack that comes and goes with each attack of a battle is worse to look
// at than a few late frames. It comes back after `hold` windows with room for it; hold doubles when it had to go again soon.
struct Guard {
    static constexpr double kStep = 1000.0 / 60.0, kSpare = 0.7;  // (ms the display side needs of a step)
    static constexpr int kWindow = 120, kLate = 5, kHold = 2, kMostHold = 30, kSoon = 10;
    bool away = false;
    int seen = 0, late = 0, calm = 0, hold = kHold, sinceBack = 1 << 20;  // seen: frames; the others: windows
    double sum = 0;
    // gpu: the frame's GPU time, with the pack in it unless `away`; pack: what the pack costs; step: 16.7, or 33.3 at 30 fps
    // true: `away` changed
    bool frame(double gpu, double pack, double step = kStep) {
        sum += gpu;
        if (++seen < kWindow) return false;
        const double mean = sum / kWindow;
        seen = 0;
        sum = 0;
        if (sinceBack < (1 << 20)) sinceBack++;
        if (away) {
            calm = mean + pack + kSpare <= step ? calm + 1 : 0;
            if (calm < hold) return false;
            away = false;
            late = calm = sinceBack = 0;
            return true;
        }
        late = mean > step && mean - pack <= step * 1.1 ? late + 1 : 0;
        if (late < kLate) return false;
        away = true;
        hold = sinceBack < kSoon + kLate ? (hold * 2 > kMostHold ? kMostHold : hold * 2) : kHold;
        late = calm = 0;
        return true;
    }
};

}  // namespace shaderpack
#endif
