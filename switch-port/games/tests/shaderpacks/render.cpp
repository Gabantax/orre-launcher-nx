// See run.sh: each pack drawn over a picture of the game (P6) with this PC's OpenGL, at 1280x720. $1 packs, $2 picture, $3 out
#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <dirent.h>

#include <algorithm>

#include "gx_shaderpack_format.h"
#include "present.inc"

using namespace shaderpack;
static const char* kVs = "#version 330 core\nuniform int u_flip;\nout vec2 v_uv;\nvoid main() {\n"
    "  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "  v_uv = u_flip != 0 ? vec2(p.x, 1.0 - p.y) : p;\n  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n}\n";
static bool readFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char b[4096];
    out.clear();
    for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) out.append(b, n);
    fclose(f);
    return true;
}
static GLuint program(const std::string& fs) {
    const GLuint p = glCreateProgram();
    const char* src[2] = {kVs, fs.c_str()};
    for (int i = 0; i < 2; i++) {
        const GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(s, 1, &src[i], nullptr);
        glCompileShader(s);
        char log[4096] = "";
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        if (log[0]) printf("%s\n", log);
        glAttachShader(p, s);
    }
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { printf("FAIL: does not link\n"); exit(1); }
    return p;
}
static GLuint image(int w, int h, const void* px, GLenum format = GL_RGB) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, format, GL_UNSIGNED_BYTE, px);
    for (GLenum k : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, k, GL_LINEAR);
    for (GLenum k : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, k, GL_CLAMP_TO_EDGE);
    return t;
}
int main(int, char** v) {
    const EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(d, nullptr, nullptr)) { printf("no EGL here (try EGL_PLATFORM=surfaceless)\n"); return 1; }
    eglBindAPI(EGL_OPENGL_API);
    const EGLint want[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    const EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, want);
    if (!c || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) { printf("no OpenGL 3.3 here\n"); return 1; }
    // a picture (P6), or shader-world-1.bin of the game (gx_shaderpack.cpp dumpWorld): the 3D picture with depth and camera
    std::string ppm;
    int w = 0, h = 0, at = 0;
    if (!readFile(v[2], ppm)) return 1;
    const bool world = sscanf(ppm.c_str(), "WORLD %d %d%n", &w, &h, &at) == 2;
    if (!world && sscanf(ppm.c_str(), "P6 %d %d 255%n", &w, &h, &at) != 2) return 1;
    const size_t n = size_t(w) * size_t(h);
    float cam[9] = {};
    if (ppm.size() < size_t(at) + 1 + (world ? 36 + n * 8 : n * 3)) return 1;
    if (world) memcpy(cam, ppm.data() + at + 1, sizeof cam);
    const char* px0 = ppm.data() + at + 1 + (world ? 36 : 0);
    const GLuint first = image(w, h, px0, world ? GL_RGBA : GL_RGB);
    GLuint deep = 0;
    if (world) {
        glGenTextures(1, &deep);
        glBindTexture(GL_TEXTURE_2D, deep);
        std::vector<uint32_t> z(n);
        memcpy(z.data(), px0 + n * 4, n * 4);
        uint32_t most = 0;
        for (uint32_t x : z) most = std::max(most, x);
        if (most < 0x80010000u) for (uint32_t& x : z) x = x > 0x7FFFFFFFu ? 0xFFFFFFFFu : x * 2;  // (Citron hands out halves)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, z.data());
        for (GLenum k : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, k, GL_NEAREST);
        for (GLenum k : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, k, GL_CLAMP_TO_EDGE);
    }
    GLuint vao;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    const int W = 1280, H = 720;
    DIR* dir = opendir(v[1]);
    while (dirent* e = dir ? readdir(dir) : nullptr) {
        const std::string name = e->d_name;
        if (name[0] == '.') continue;
        const Pack k = load(name, [&](const std::string& f, std::string& o) { return readFile(std::string(v[1]) + "/" + name + "/" + f, o); });
        if (!k.error.empty()) { printf("%s: %s\n", name.c_str(), k.error.c_str()); return 1; }
        const GLuint game = image(w, h, px0, world ? GL_RGBA : GL_RGB);  // (the world step draws into it)
        std::vector<GLuint> tex{first};
        auto draw = [&](const std::string& source, GLuint into, int pw, int ph) {
            const GLuint p = program(source);
            GLuint fbo;
            glGenFramebuffers(1, &fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, into, 0);
            glViewport(0, 0, pw, ph);
            glUseProgram(p);
            auto u = [&](const std::string& name) { return glGetUniformLocation(p, name.c_str()); };
            for (size_t j = 0; j < tex.size(); j++) {
                glActiveTexture(GLenum(GL_TEXTURE0 + j));
                glBindTexture(GL_TEXTURE_2D, tex[j]);
                glUniform1i(u(j ? "PASS" + std::to_string(j) : "u_tex"), GLint(j));
            }
            glActiveTexture(GLenum(GL_TEXTURE0 + kDepthUnit));
            glBindTexture(GL_TEXTURE_2D, deep);
            glUniform1i(u("u_depth"), kDepthUnit);
            glUniform4fv(u("gx_lens"), 1, cam);
            glUniform4f(u("gx_depth"), cam[4], cam[5], 0, 0);
            glUniform4f(u("gx_up"), cam[6], cam[7], cam[8], 0);
            glUniform4f(u("SIZE"), float(pw), float(ph), 1.f / float(pw), 1.f / float(ph));
            glUniform4f(u("IMAGE_SIZE"), float(w), float(h), 1.f / float(w), 1.f / float(h));
            glUniform1f(u("TIME"), 1.0f);
            for (const Option& o : k.options) glUniform1f(u(o.id), getenv(o.id.c_str()) ? float(atof(getenv(o.id.c_str()))) : o.def);
            glUniform1f(u("gx_fade"), getenv("FADE") ? float(atof(getenv("FADE"))) : 1.0f);
            glUniform1f(u("u_gamma"), 1.0f);
            glUniform2f(u("u_src"), float(w), float(h));
            glUniform2f(u("u_dst"), float(W), float(H));
            glDrawArrays(GL_TRIANGLES, 0, 3);
        };
        bool step = !k.worldFile.empty();  // still to be drawn
        for (size_t i = 0; i <= k.passes.size(); i++) {
            const bool last = i == k.passes.size();
            if (step && (last || !k.passes[i].world)) {
                step = false;
                if (world) {
                    glEnable(GL_BLEND);
                    glBlendFuncSeparate(GL_ONE, GL_SRC_ALPHA, GL_ZERO, GL_ONE);
                    draw(worldSource(k), game, w, h);
                    glDisable(GL_BLEND);
                }
                tex[0] = game;
            }
            const int pw = last ? W : int(W * k.passes[i].size + 0.5), ph = last ? H : int(H * k.passes[i].size + 0.5);
            const GLuint t = image(pw, ph, nullptr, GL_RGBA);
            draw(last ? finalSource(k, kScaleFs) : passSource(k, i), t, pw, ph);
            tex.push_back(t);
        }
        std::vector<unsigned char> px(size_t(W) * H * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_BYTE, px.data());
        FILE* f = fopen((std::string(v[3]) + "/" + name + ".ppm").c_str(), "wb");
        if (!f) return 1;
        fprintf(f, "P6\n%d %d\n255\n", W, H);
        fwrite(px.data(), 1, px.size(), f);
        fclose(f);
        printf("drawn: %s (GL error %x)\n", name.c_str(), glGetError());
    }
}
