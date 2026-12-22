// fseq: are two sets of sms_gx fragment shaders the same function? (games/tests/tevconvert: odd rounds read the same
// texels from RGBA32F copies, filtered linearly, so a texture read lands between two of them, ties of round()
// included, as the console's filtering gives them: llvmpipe filters RGBA8 in 8 bits and only ever returns k/255; the
// indirect matrices are k/1024 with whole exponents, as gx_render.cpp uploads them) For each NAME.frag in DIR_A and DIR_B, both
// programs draw the same 64x64 grid of random varyings with the same random uniforms and textures (several rounds)
// into an RGBA32F target; every output float (and every discard) must match bit for bit.
//   fseq DIR_A DIR_B [rounds]   (host GL via EGL surfaceless; LIBGL_ALWAYS_SOFTWARE=1 for llvmpipe)
#include <EGL/egl.h>
#include <EGL/eglext.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// FSEQ_Z1=1: every coordinate's z is 1.0 (patch 99zzzzzw: with it, a program that divides by z and one that does not
// must agree; a point's varyings are not interpolated, so z is exactly 1.0 there)
static const char* VS_Z1 =
    "#version 330 core\n"
    "in vec2 a_pos; in vec4 a_c0; in vec4 a_c1; in vec4 a_t0; in vec4 a_t1;\n"
    "out vec4 v_c0; out vec4 v_c1;\n"
    "out vec3 v_tc0; out vec3 v_tc1; out vec3 v_tc2; out vec3 v_tc3; out vec3 v_tc4; out vec3 v_tc5; out vec3 v_tc6; out vec3 v_tc7;\n"
    "void main() { gl_Position = vec4(a_pos, a_t1.w, 1.0); v_c0 = a_c0; v_c1 = a_c1;\n"
    "  v_tc0 = vec3(a_t0.xy, 1.0); v_tc1 = vec3(a_t0.yz, 1.0); v_tc2 = vec3(a_t1.xy, 1.0); v_tc3 = vec3(a_t0.zw, 1.0);\n"
    "  v_tc4 = vec3(a_t1.yz, 1.0); v_tc5 = vec3(a_t0.wx, 1.0); v_tc6 = vec3(a_t1.xy, 1.0); v_tc7 = vec3(a_t0.xy, 1.0); }\n";
static const char* VS =
    "#version 330 core\n"
    "in vec2 a_pos; in vec4 a_c0; in vec4 a_c1; in vec4 a_t0; in vec4 a_t1;\n"
    "out vec4 v_c0; out vec4 v_c1;\n"
    "out vec3 v_tc0; out vec3 v_tc1; out vec3 v_tc2; out vec3 v_tc3; out vec3 v_tc4; out vec3 v_tc5; out vec3 v_tc6; out vec3 v_tc7;\n"
    "void main() { gl_Position = vec4(a_pos, a_t1.w, 1.0); v_c0 = a_c0; v_c1 = a_c1;\n"
    "  v_tc0 = a_t0.xyz; v_tc1 = a_t0.yzw; v_tc2 = a_t1.xyz; v_tc3 = a_t0.zwx; v_tc4 = a_t1.yzx; v_tc5 = a_t0.wxy;\n"
    "  v_tc6 = vec3(a_t1.xy, 1.0); v_tc7 = vec3(a_t0.xy, 0.0); }\n";

static uint32_t rs = 12345;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() & 0xFFFFFF) / 16777215.0f; }
// a value that is often an edge
static int irand(int lo, int hi) {
    switch (rnd() % 6) {
    case 0: return lo;
    case 1: return hi;
    default: return lo + (int)(rnd() % (uint32_t)(hi - lo + 1));
    }
}

static char* slurp(const char* p) {
    FILE* f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* b = malloc(n + 1);
    fread(b, 1, n, f);
    b[n] = 0;
    fclose(f);
    return b;
}
static GLuint sh(GLenum t, const char* src) {
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "compile: %s\n", log);
        return 0;
    }
    return s;
}
static GLuint prog(const char* fs) {
    GLuint v = sh(GL_VERTEX_SHADER, getenv("FSEQ_Z1") ? VS_Z1 : VS), f = sh(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_c0");
    glBindAttribLocation(p, 2, "a_c1");
    glBindAttribLocation(p, 3, "a_t0");
    glBindAttribLocation(p, 4, "a_t1");
    glBindFragDataLocation(p, 0, "o_color");
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { fprintf(stderr, "link failed\n"); return 0; }
    return p;
}

enum { W = 64, H = 64 };
struct Uni {
    GLint tevreg[16], konst[16], alpharef[2];
    float texscale[16], texsize[16], fog[4], fogcolor[4], indmtx[24];
};
static void setUniforms(GLuint p, const struct Uni* u) {
    glUseProgram(p);
    for (int i = 0; i < 8; i++) {
        char n[32];
        snprintf(n, sizeof n, "u_tex[%d]", i);
        glUniform1i(glGetUniformLocation(p, n), i);
    }
    glUniform4iv(glGetUniformLocation(p, "u_tevreg"), 4, u->tevreg);
    glUniform4iv(glGetUniformLocation(p, "u_konst"), 4, u->konst);
    glUniform2iv(glGetUniformLocation(p, "u_alpharef"), 1, u->alpharef);
    glUniform2fv(glGetUniformLocation(p, "u_texscale"), 8, u->texscale);
    glUniform2fv(glGetUniformLocation(p, "u_texsize"), 8, u->texsize);
    glUniform4fv(glGetUniformLocation(p, "u_fog"), 1, u->fog);
    glUniform4fv(glGetUniformLocation(p, "u_fogcolor"), 1, u->fogcolor);
    glUniform4fv(glGetUniformLocation(p, "u_indmtx"), 6, u->indmtx);
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "fseq DIR_A DIR_B [rounds]\n"); return 2; }
    const int rounds = argc > 3 ? atoi(argv[3]) : 4;
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    PFNEGLGETPLATFORMDISPLAYEXTPROC gpd = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (gpd) d = gpd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(d, NULL, NULL)) { fprintf(stderr, "egl init\n"); return 1; }
    eglBindAPI(EGL_OPENGL_API);
    const EGLint ca[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
                         EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext c = eglCreateContext(d, NULL, EGL_NO_CONTEXT, ca);
    if (!c || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) { fprintf(stderr, "egl context\n"); return 1; }
    fprintf(stderr, "renderer: %s\n", glGetString(GL_RENDERER));

    GLuint fb, rt, depth;
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glGenTextures(1, &rt);
    glBindTexture(GL_TEXTURE_2D, rt);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, W, H, 0, GL_RGBA, GL_FLOAT, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt, 0);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    glViewport(0, 0, W, H);

    // textures: 8 units, 16x16 RGBA8 with edge-heavy random texels, nearest
    GLuint tex[8], texf[8];
    glGenTextures(8, tex);
    glGenTextures(8, texf);
    for (int i = 0; i < 8; i++) {
        uint8_t px[16 * 16 * 4];
        for (int k = 0; k < (int)sizeof px; k++) px[k] = (uint8_t)irand(0, 255);
        static float pf[16 * 16 * 4];
        for (int k = 0; k < (int)sizeof px; k++) pf[k] = px[k] / 255.0f;
        glBindTexture(GL_TEXTURE_2D, texf[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 16, 16, 0, GL_RGBA, GL_FLOAT, pf);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    // a grid of W x H points (one fragment each): per-point random varyings
    enum { N = W * H, STRIDE = 2 + 4 * 4 };
    static float vb[N * STRIDE];
    GLuint vao, vbo;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, STRIDE * 4, (void*)0);
    for (int a = 1; a <= 4; a++) glVertexAttribPointer(a, 4, GL_FLOAT, GL_FALSE, STRIDE * 4, (void*)(uintptr_t)((2 + (a - 1) * 4) * 4));
    for (int a = 0; a <= 4; a++) glEnableVertexAttribArray(a);

    DIR* dir = opendir(argv[1]);
    if (!dir) { perror(argv[1]); return 1; }
    struct dirent* e;
    int files = 0, diffFiles = 0, failed = 0;
    static float outA[N * 4], outB[N * 4];
    while ((e = readdir(dir))) {
        size_t L = strlen(e->d_name);
        if (L < 6 || strcmp(e->d_name + L - 5, ".frag")) continue;
        char pa[4096], pb[4096];
        snprintf(pa, sizeof pa, "%s/%s", argv[1], e->d_name);
        snprintf(pb, sizeof pb, "%s/%s", argv[2], e->d_name);
        char *sa = slurp(pa), *sb = slurp(pb);
        if (!sa || !sb) { fprintf(stderr, "%s: missing in one dir\n", e->d_name); failed++; free(sa); free(sb); continue; }
        files++;
        if (!strcmp(sa, sb)) { free(sa); free(sb); continue; }  // same text: same function
        GLuint A = prog(sa), B = prog(sb);
        free(sa);
        free(sb);
        if (!A || !B) { fprintf(stderr, "%s: did not build\n", e->d_name); failed++; continue; }
        long bad = 0;
        for (int r = 0; r < rounds && !bad; r++) {
            for (int i = 0; i < N; i++) {
                float* v = vb + i * STRIDE;
                v[0] = ((i % W) + 0.5f) / W * 2.0f - 1.0f;
                v[1] = ((i / W) + 0.5f) / H * 2.0f - 1.0f;
                for (int k = 0; k < 8; k++) {  // colours: in and past 0..1, often exactly on a step
                    const int m = rnd() % 4;
                    v[2 + k] = m == 0 ? (float)irand(0, 255) / 255.0f : m == 1 ? frand(-0.2f, 1.2f) : (float)(rnd() & 1);
                }
                for (int k = 0; k < 8; k++) v[10 + k] = (rnd() % 8 == 0) ? 0.0f : frand(-4.0f, 4.0f);
                v[17] = frand(-0.9f, 0.9f);  // depth
            }
            glBufferData(GL_ARRAY_BUFFER, sizeof vb, vb, GL_STREAM_DRAW);
            struct Uni u;
            for (int k = 0; k < 16; k++) { u.tevreg[k] = irand(-1024, 1023); u.konst[k] = irand(0, 255); }
            u.alpharef[0] = irand(0, 255);
            u.alpharef[1] = irand(0, 255);
            for (int k = 0; k < 16; k++) { u.texscale[k] = frand(0.25f, 4.0f); u.texsize[k] = (float)(16 << (rnd() % 3)); }
            u.fog[0] = frand(-2, 2); u.fog[1] = frand(1.5f, 3); u.fog[2] = frand(-1, 1); u.fog[3] = (float)(rnd() & 1);
            for (int k = 0; k < 4; k++) u.fogcolor[k] = frand(0, 1);
            for (int k = 0; k < 24; k++) u.indmtx[k] = (k % 4 == 3) ? (float)((rnd() & 1) ? irand(-4, 12) : irand(-17, 46)) : (float)irand(-1024, 1023) / 1024.0f;
            for (int i = 0; i < 8; i++) {
                glActiveTexture(GL_TEXTURE0 + i);
                glBindTexture(GL_TEXTURE_2D, (r & 1) ? texf[i] : tex[i]);
            }
            float* outs[2] = {outA, outB};
            GLuint ps[2] = {A, B};
            for (int w = 0; w < 2; w++) {
                const float sentinel[4] = {-7.0f, -7.0f, -7.0f, -7.0f};  // a discarded fragment leaves it
                glClearBufferfv(GL_COLOR, 0, sentinel);
                glClear(GL_DEPTH_BUFFER_BIT);
                setUniforms(ps[w], &u);
                glDrawArrays(GL_POINTS, 0, N);
                glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, outs[w]);
            }
            for (int k = 0; k < N * 4; k++)
                if (memcmp(&outA[k], &outB[k], 4)) {
                    if (!bad) fprintf(stderr, "%s: round %d texel %d channel %d: %.9g vs %.9g\n", e->d_name, r, k / 4, k % 4, outA[k], outB[k]);
                    bad++;
                }
        }
        if (bad) diffFiles++;
        glDeleteProgram(A);
        glDeleteProgram(B);
    }
    closedir(dir);
    printf("%d programs, %d differ, %d failed\n", files, diffFiles, failed);
    return diffFiles || failed ? 1 : 0;
}
