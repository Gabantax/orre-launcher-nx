// See run.sh. $1: the packs' folder, $2: where the finished shaders go.
#include <array>
#include <cstdlib>
#include <dirent.h>

#include "gldk/gldk_rewrite.h"
#include "gx_shaderpack_format.h"
#include "present.inc"

using namespace shaderpack;
static int failed = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); failed++; } } while (0)

static bool readFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char b[4096];
    out.clear();
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) out.append(b, n);
    fclose(f);
    return true;
}
static void write(const std::string& path, const std::string& s) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) exit(1);
    fwrite(s.data(), 1, s.size(), f);
    fclose(f);
}
static const char* kVs = "#version 330 core\nuniform int u_flip;\nout vec2 v_uv;\nvoid main() {\n"
    "  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "  v_uv = u_flip != 0 ? vec2(p.x, 1.0 - p.y) : p;\n  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n}\n";

static void toSwitch(const std::string& name, const std::string& fs, const std::string& out) {
    gldk::rw::Rewritten r;
    const bool ok = gldk::rw::rewriteProgram({}, {{"o_color", 0}}, {{gldk::rw::VS, kVs}, {gldk::rw::FS, fs}}, r);
    if (!ok) printf("%s: %s\n", name.c_str(), r.error.c_str());
    CHECK(ok);
    for (const auto& s : r.stages) write(out + "/" + name + (s.st == gldk::rw::VS ? ".vert" : ".frag"), s.src);
}

static std::string err(const std::string& pack) { return parse("x", pack).error; }
static std::string word(const std::string& src) { return forbidden(src); }

int main(int, char** v) {
    // pack.txt
    Pack p = parse("dir", "\xEF\xBB\xBF# a\r\nformat = 1\r\nname = R\xC3\xB6hre\r\npass = a.glsl | size=1/4 | store=r8 | filter=nearest\r\noption = AMOUNT | How much | 5 | 0 | 10 | 0.5\r\n");
    CHECK(p.error.empty() && p.name == "R\xC3\xB6hre" && p.passes.size() == 1 && p.passes[0].size == 0.25 && p.passes[0].r8 && p.passes[0].nearest);
    CHECK(p.options.size() == 1 && p.options[0].count() == 21 && p.options[0].index(5) == 10 && p.options[0].value(20) == 10);
    CHECK(p.options[0].index(-99) == 0 && p.options[0].index(99) == 20);
    CHECK(err("nonsense") != "" && err("colour = 1") != "" && err("format = 2") != "");
    CHECK(err("pass = ../secret") != "" && err("pass = /etc/passwd") != "" && err("final = a/b.glsl") != "" && err("pass = sdmc:x") != "");
    CHECK(err("pass = a | size=2") != "" && err("pass = a | size=1") == "");
    // the pixel budget: four halves fit, a whole one and an eighth do not
    CHECK(err("pass=a\npass=a\npass=a\npass=a") == "");
    CHECK(err("pass=a|size=1\npass=a|size=1/8") != "");
    std::string six;
    for (int i = 0; i < 6; i++) six += "pass=a|size=1/8\n";
    CHECK(err(six) == "" && err(six + "pass=a|size=1/8") != "");
    // the world step: its passes come first and need it
    const Pack q = parse("w", "pass = m | size=1/4 | at=world\nworld = w.glsl\npass = b | size=1/4\n");
    CHECK(q.error.empty() && q.worldFile == "w.glsl" && q.passes[0].world && !q.passes[1].world);
    CHECK(err("pass = m | at=world") != "" && err("world = ../x") != "" && err("world=w\npass=a\npass=b|at=world") != "");
    // each step reads its own passes only, and the world shader never the picture it draws into
    CHECK(worldSource(q).find("sampler2D PASS1") != std::string::npos && worldSource(q).find("PASS2") == std::string::npos);
    CHECK(worldSource(q).find("u_tex") == std::string::npos && passSource(q, 1).find("PASS1") == std::string::npos);
    CHECK(passSource(q, 1).find("u_depth") == std::string::npos && passSource(q, 0).find("u_depth") != std::string::npos);
    // the camera: a place put on the screen as the port's vertex shader does (gx_shader.cpp), and found again
    {
        const float proj[6] = {1.3f, 0.02f, 1.8f, -0.01f, -1.0f / 4095.0f, -4096.0f / 4095.0f};
        const float vp[6] = {427.0f, -240.0f, 16777215.0f, 427.0f, 240.0f, 16777215.0f};
        const Lens k = lensOf(proj, vp, 854, 480);
        for (const auto& c : {std::array<double, 3>{3, -2, -20}, {-100, 40, -300}, {0, 0, -3000}}) {
            const double w = -c[2], X = vp[3] + vp[0] * (proj[0] * c[0] + proj[1] * c[2]) / w, Y = vp[4] + vp[1] * (proj[2] * c[1] + proj[3] * c[2]) / w;
            const double d = (vp[5] + vp[2] * (proj[4] * c[2] + proj[5]) / w) / 16777215.0;
            const double away = k.depth[1] / (d - k.depth[0]);
            CHECK(fabs(away / w - 1) < 0.01);
            CHECK(fabs((X / 854 - k.lens[0]) / k.lens[2] * w - c[0]) < 0.01 && fabs((Y / 480 - k.lens[1]) / k.lens[3] * w - c[1]) < 0.01);
        }
    }
    CHECK(err("option = a | x | 0 | 0 | 1 | 1") != "" && err("option = TIME | x | 0 | 0 | 1 | 1") != "" && err("option = PASS1 | x | 0 | 0 | 1 | 1") != "");
    CHECK(err("option = A | x | 2 | 0 | 1 | 1") != "" && err("option = A | x | 0 | 0 | 1 | 0") != "" && err("option = A | x | nan | 0 | 1 | 1") != "");
    CHECK(err("option = A | x | 0 | 0 | 1000 | 1") != "" && err("option = A | x | 0 | 0 | 1") != "");
    CHECK(err("option = A | x | 0 | 0 | 1 | 1\noption = A | x | 0 | 0 | 1 | 1") != "");
    std::string many;
    for (int i = 0; i < 9; i++) many += "option = A" + std::to_string(i) + " | x | 0 | 0 | 1 | 1\n";
    CHECK(err(many) != "");
    // the words
    CHECK(word("vec3 shade(vec2 uv, vec3 c) { return c; }") == "" && word("// uniform main\n/* layout */ float domain;") == "");
    CHECK(word("uniform float x;") == "uniform" && word("void main() {}") == "main" && word("#extension GL_x") == "#extension");
    CHECK(word("float gx_fade;") == "gx_fade" && word("/* open") != "" && word(std::string("a\0b", 3)) != "");
    // files that are not there, too big, not allowed
    CHECK(load("x", [](const std::string&, std::string&) { return false; }).error != "");
    CHECK(load("x", [](const std::string& f, std::string& o) { o = "name=x"; return f == "pack.txt"; }).error == "final.glsl cannot be read");
    CHECK(load("x", [](const std::string& f, std::string& o) { o = f == "pack.txt" ? "name=x" : std::string(70000, ' '); return true; }).error != "");
    // errors as the menu shows them
    CHECK(shortError("final.glsl", "stage 4 does not compile: 0:12(5): error: `foo' undeclared\n0:13(1): error: x\n") == "final.glsl:12: `foo' undeclared");
    CHECK(shortError("a", "") == "a: ");
    // a present pass without the places: refused, not garbage
    CHECK(finalSource(p, "void main() { }") == "" && finalSource(p, "") == "");
    // random bytes never crash the reader (ASan, UBSan)
    uint32_t x = 1;
    auto rnd = [&] { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; };
    const std::string seed = "format=1\npass=a|size=1/4\noption=A|b|1|0|2|1\nfinal=f\nname=n\n";
    for (int i = 0; i < 20000; i++) {
        std::string s = seed;
        for (int k = 0; k < 4; k++) s[rnd() % s.size()] = char(rnd());
        parse("x", s);
        forbidden(s);
        shortError("f", s);
    }

    // the guard, 60 fps. A frame with room: nothing happens
    Guard g;
    for (int i = 0; i < 3000; i++) CHECK(!g.frame(12.0, 1.6));
    // the console, 2026-12-27: single frames past the step, 13.5 ms on average, all shown in time. The pack stays
    for (int i = 0; i < 6000; i++) CHECK(!g.frame(i % 6 == 0 ? 17.4 : 12.7, 1.6));
    // a battle: an attack of 5 s too much for the GPU, 5 s of quiet, again and again. The pack stays
    for (int r = 0; r < 20; r++) {
        for (int i = 0; i < 300; i++) CHECK(!g.frame(17.5, 1.6));
        for (int i = 0; i < 300; i++) CHECK(!g.frame(12.0, 1.6));
    }
    // far too much with or without the pack: not the pack's doing
    for (int i = 0; i < 6000; i++) CHECK(!g.frame(24.0, 1.6));
    // the pack makes a place run slower, on and on: gone after 10 s
    Guard f;
    int n = 0;
    while (!f.frame(17.5, 1.6) && n < 5000) n++;
    CHECK(f.away && n == Guard::kWindow * Guard::kLate - 1);
    // without it 15.5 ms: it would be too much again, so it stays away
    for (int i = 0; i < 5000; i++) CHECK(!f.frame(15.5, 1.6));
    // room again: back
    n = 0;
    while (!f.frame(12.0, 1.6) && n < 5000) n++;
    CHECK(!f.away && n < Guard::kWindow * (Guard::kHold + 1));
    // too much again right away: the wait doubles, and has an end
    for (int r = 0; r < 10; r++) {
        while (!f.away) f.frame(17.5, 1.6);
        while (f.away) f.frame(12.0, 1.6);
    }
    CHECK(f.hold == Guard::kMostHold);
    // a dear pack, 5 ms: without it nearly in time, so it goes
    Guard h;
    for (int i = 0; i < 700; i++) h.frame(22.0, 5.0);
    CHECK(h.away);
    // at 30 fps the same frame has room
    Guard t;
    for (int i = 0; i < 3000; i++) CHECK(!t.frame(22.0, 6.0, Guard::kStep * 2));

    // the packs that come with the port
    int packs = 0;
    if (DIR* d = opendir(v[1])) {
        while (dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            if (name[0] == '.') continue;
            const Pack k = load(name, [&](const std::string& f, std::string& o) { return readFile(std::string(v[1]) + "/" + name + "/" + f, o); });
            if (!k.error.empty()) printf("%s: %s\n", name.c_str(), k.error.c_str());
            CHECK(k.error.empty());
            for (size_t i = 0; i < k.passes.size(); i++) toSwitch(name + "-" + std::to_string(i + 1), passSource(k, i), v[2]);
            if (!k.worldFile.empty()) toSwitch(name + "-world", worldSource(k), v[2]);
            const std::string last = finalSource(k, kScaleFs);
            CHECK(!last.empty());
            toSwitch(name + "-final", last, v[2]);
            packs++;
        }
        closedir(d);
    }
    CHECK(packs >= (getenv("PACKS") ? 1 : 4));  // (PACKS: a folder of your own, run.sh)
    if (failed) return 1;
    printf("format, words, guard: right; %d packs read\n", packs);
}
