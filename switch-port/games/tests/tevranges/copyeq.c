// copyeq: patch 99zzzzzr's per-mode EFB copy programs against the shared one. COPY.frag is kCopyFs as the tree has it;
// for every mode 0-63 the shared program (u_mode set as a uniform) and kCopyFs with "uniform int u_mode;" made
// "const int u_mode = N;" (what copyProgFor does) copy the same random colour and depth textures, full-size
// (texelFetch) and filtered, alpha forced and not, into an RGBA32F target; every output float must match.
//   copyeq COPY.vert COPY.frag   (host GL via EGL surfaceless; LIBGL_ALWAYS_SOFTWARE=1 for llvmpipe)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rs = 777;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static char* slurp(const char* p) {
    FILE* f = fopen(p, "rb");
    if (!f) { perror(p); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* b = calloc(1, n + 64);
    fread(b, 1, n, f);
    fclose(f);
    return b;
}
static GLuint sh(GLenum t, const char* src) {
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[2048]; glGetShaderInfoLog(s, sizeof log, NULL, log); fprintf(stderr, "compile: %s\n", log); exit(1); }
    return s;
}
static GLuint prog(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    glAttachShader(p, sh(GL_VERTEX_SHADER, vs));
    glAttachShader(p, sh(GL_FRAGMENT_SHADER, fs));
    glBindFragDataLocation(p, 0, "o_color");
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { fprintf(stderr, "link failed\n"); exit(1); }
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "u_color"), 0);
    glUniform1i(glGetUniformLocation(p, "u_depth"), 1);
    return p;
}

enum { SW = 37, SH = 29, W = 64, H = 48 };
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "copyeq COPY.vert COPY.frag\n"); return 2; }
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (gpd) d = gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(d, NULL, NULL)) { fprintf(stderr, "egl init\n"); return 1; }
    eglBindAPI(EGL_OPENGL_API);
    const EGLint ca[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
                         EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext c = eglCreateContext(d, NULL, EGL_NO_CONTEXT, ca);
    if (!c || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) { fprintf(stderr, "egl context\n"); return 1; }
    const char* vs = slurp(argv[1]);
    const char* fs = slurp(argv[2]);
    const char* decl = strstr(fs, "uniform int u_mode;");
    if (!decl) { fprintf(stderr, "no 'uniform int u_mode;' in %s\n", argv[2]); return 1; }
    GLuint shared = prog(vs, fs);

    GLuint tex[2];
    glGenTextures(2, tex);
    static uint8_t col[SW * SH * 4];
    static uint32_t dep[SW * SH];
    for (int i = 0; i < SW * SH * 4; i++) col[i] = (uint8_t)(rnd() % 4 == 0 ? (rnd() & 1) * 255 : rnd());
    for (int i = 0; i < SW * SH; i++) dep[i] = rnd();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SW, SH, 0, GL_RGBA, GL_UNSIGNED_BYTE, col);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SW, SH, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, dep);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    GLuint fb, rt, vao;
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glGenTextures(1, &rt);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, rt);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, W, H, 0, GL_RGBA, GL_FLOAT, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt, 0);
    glViewport(0, 0, W, H);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    static float a[W * H * 4], b[W * H * 4];
    int differ = 0, cases = 0;
    for (int mode = 0; mode < 64; mode++) {
        char* v = calloc(1, strlen(fs) + 64);
        memcpy(v, fs, (size_t)(decl - fs));
        sprintf(v + (decl - fs), "const int u_mode = %d;%s", mode, decl + strlen("uniform int u_mode;"));
        GLuint own = prog(vs, v);
        free(v);
        for (int kind = 0; kind < 4; kind++) {
            const float rect[4] = {0.05f, 0.1f, 0.8f, 0.85f};
            const float full[4] = {1.3f, 0.7f, (float)SW / W, (float)SH / H};
            const float half[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (int w = 0; w < 2; w++) {
                GLuint p = w ? own : shared;
                glUseProgram(p);
                glUniform4fv(glGetUniformLocation(p, "u_rect"), 1, rect);
                glUniform4fv(glGetUniformLocation(p, "u_src"), 1, kind & 1 ? full : half);
                glUniform1i(glGetUniformLocation(p, "u_alphaOne"), kind >> 1);
                if (!w) glUniform1i(glGetUniformLocation(p, "u_mode"), mode);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, w ? b : a);
            }
            cases++;
            if (memcmp(a, b, sizeof a)) {
                for (int k = 0; k < W * H * 4; k++)
                    if (memcmp(&a[k], &b[k], 4)) { fprintf(stderr, "mode %d case %d texel %d: %.9g vs %.9g\n", mode, kind, k / 4, a[k], b[k]); break; }
                differ++;
            }
        }
        glDeleteProgram(own);
    }
    printf("copy programs: %d cases (64 modes x full/filtered x alpha), %d differ\n", cases, differ);
    return differ ? 1 : 0;
}
