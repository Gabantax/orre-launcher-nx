/* The Pokédex's 3D models (dexmodel.h): the PC launcher's turntable (src/model-viewer.js) on the Switch.
 *
 * dexhsd.c makes each model on the Switch from the player's disc, as the PC launcher's own code does: its textures, the
 * shaders src/hsd-material.js makes for its materials (GLSL ES 1.00), its meshes in their rest space and, for each frame
 * of its opening motion, the matrix each vertex is moved by (src/model-rig.js's draw matrices). Here each frame moves
 * the vertices by those matrices (as model-rig.js pose does) and draws the meshes with the shaders, the view and lights
 * model-viewer.js has, into a framebuffer of its own with a depth buffer: its colour is the SDL texture the launcher
 * then shows like any other.
 *
 * What dexhsd.c gives (little-endian):
 *   u32 version (2); f32 center[3], radius                  (framed from its first pose, as model-viewer.js does)
 *   u32 textures; each: u16 width, height; u8 wrapS, wrapT (0 clamp, 1 repeat, 2 mirror), mipmap, 0; RGBA
 *   u32 programs; each: str vertex, str fragment (GLSL ES 1.00, without the prefix given them here);
 *       u8 doubleSided, depthTest, depthWrite, depthFunc (GL_NEVER + n), blend (0 none, 1 add, 2 reverse subtract),
 *       srcColor, dstColor, srcAlpha, dstAlpha (an index into DX_FACTOR); u32 uniforms;
 *       each: str name, u8 kind (0 float, 1 vec3, 2 vec4, 3 sampler: its value is a texture's index), f32 values
 *   u32 meshes; each: u32 program, vertices, indices; u8 flags (1 colours, 2 32-bit indices), uv sets;
 *       u8 each uv set's source; f32 position[3n], normal[3n]; f32 uv[2n] for each set; f32 colour[4n] (flag 1);
 *       u16 drawIndex[n]; u16 or u32 index[indices]
 *   u32 draw matrices, frames; f32 fps; f32 matrix[frames][draws][12] (columns 0-2 and the translation, as three.js
 *       stores a Matrix4's elements 0-2, 4-6, 8-10, 12-14)
 *   u32 texture tracks; each: u32 programs, u32 program[], u8 layer; f32 xform[frames][4]
 *   u32 alpha tracks; each: u32 programs, u32 program[]; f32 alpha[frames]
 * str: u32 length, then the UTF-8 text. Every array of numbers starts 4-byte aligned in the payload (zeros before it).
 *
 * Two GLs, by the build:
 *  - SDL's GLES2 renderer (the OpenGL NRO, LAUNCHER_GL=1 in launcher/orre/build.sh): SDL keeps its own idea of the GL state
 *    (the program, the texture, blending, the viewport, the scissor box, the vertex arrays, the framebuffer). SDL's queue is
 *    flushed first, and every piece of state changed here is put back as it was after, so SDL's idea stays true.
 *  - lgfx (gfx/lgfx.h, force-included as gfx/lgfx_remap.h: LGFX_REMAP_H): GL 3.3 core, on deko3d on the console (gldk) and on
 *    desktop GL in the PC tests. lgfx sets all of its state again at each flush, so nothing is read back or put back here.
 *    The shaders are GLSL ES 1.00 as hsd-material.js writes them; glsl330() turns them into 3.30 core at compile time (dexhsd.c's
 *    payload stays as the PC launcher's). gldk compiles a program on a thread of its own (uam, 100-140 ms each on the console,
 *    then kept in the launcher's shader cache): nothing here waits for one. The vertex inputs get fixed locations before the
 *    link, and a model is drawn once all of its programs are done (dexmodel_ready); until then it is left out. */
#include "dexmodel.h"
#include "colo.h"
#define GL_GLES_PROTOTYPES 0   /* (the functions are pointers here, from SDL / lgfx) */
#include <GLES2/gl2.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef LGFX_REMAP_H
#define DX_LGFX 1
#else
#define DX_LGFX 0
#endif

/* ---- GL, through SDL (the renderer's own library) or lgfx
 * All of this runs on the launcher's main (render) thread, the one whose GL context the renderer owns; the file's globals (the
 * function pointers, the framebuffer) are not locked. The pointers are fetched once because the NRO links no GL library. */
#define GL_FUNCS(X) \
    X(void, ActiveTexture, (GLenum)) X(void, AttachShader, (GLuint, GLuint)) X(void, BindAttribLocation, (GLuint, GLuint, const GLchar*)) \
    X(void, BindBuffer, (GLenum, GLuint)) X(void, BindFramebuffer, (GLenum, GLuint)) X(void, BindRenderbuffer, (GLenum, GLuint)) \
    X(void, BindTexture, (GLenum, GLuint)) X(void, BlendEquationSeparate, (GLenum, GLenum)) \
    X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) X(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
    X(GLenum, CheckFramebufferStatus, (GLenum)) X(void, Clear, (GLbitfield)) X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, CompileShader, (GLuint)) X(GLuint, CreateProgram, (void)) X(GLuint, CreateShader, (GLenum)) \
    X(void, CullFace, (GLenum)) X(void, DeleteBuffers, (GLsizei, const GLuint*)) X(void, DeleteFramebuffers, (GLsizei, const GLuint*)) \
    X(void, DeleteProgram, (GLuint)) X(void, DeleteRenderbuffers, (GLsizei, const GLuint*)) X(void, DeleteShader, (GLuint)) \
    X(void, DeleteTextures, (GLsizei, const GLuint*)) X(void, DepthFunc, (GLenum)) X(void, DepthMask, (GLboolean)) \
    X(void, Disable, (GLenum)) X(void, DisableVertexAttribArray, (GLuint)) X(void, DrawElements, (GLenum, GLsizei, GLenum, const void*)) \
    X(void, Enable, (GLenum)) X(void, EnableVertexAttribArray, (GLuint)) \
    X(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(void, FrontFace, (GLenum)) X(void, GenBuffers, (GLsizei, GLuint*)) X(void, GenFramebuffers, (GLsizei, GLuint*)) \
    X(void, GenRenderbuffers, (GLsizei, GLuint*)) X(void, GenTextures, (GLsizei, GLuint*)) X(void, GenerateMipmap, (GLenum)) \
    X(GLint, GetAttribLocation, (GLuint, const GLchar*)) X(void, GetBooleanv, (GLenum, GLboolean*)) X(void, GetFloatv, (GLenum, GLfloat*)) \
    X(void, GetIntegerv, (GLenum, GLint*)) X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void, GetProgramiv, (GLuint, GLenum, GLint*)) X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
    X(void, GetShaderiv, (GLuint, GLenum, GLint*)) X(GLint, GetUniformLocation, (GLuint, const GLchar*)) \
    X(void, GetVertexAttribiv, (GLuint, GLenum, GLint*)) X(GLboolean, IsEnabled, (GLenum)) X(void, LinkProgram, (GLuint)) \
    X(void, RenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) X(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
    X(void, TexParameteri, (GLenum, GLenum, GLint)) X(void, Uniform1f, (GLint, GLfloat)) X(void, Uniform1i, (GLint, GLint)) \
    X(void, Uniform3fv, (GLint, GLsizei, const GLfloat*)) X(void, Uniform4fv, (GLint, GLsizei, const GLfloat*)) \
    X(void, UniformMatrix3fv, (GLint, GLsizei, GLboolean, const GLfloat*)) X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat*)) \
    X(void, UseProgram, (GLuint)) X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) X(void, BlendColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) X(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*)) \
    X(void, StencilFunc, (GLenum, GLint, GLuint)) X(void, StencilOp, (GLenum, GLenum, GLenum)) X(void, ClearStencil, (GLint)) \
    X(void, PolygonOffset, (GLfloat, GLfloat)) GL_FUNCS_OF_BUILD(X)
#if DX_LGFX   /* (3.3 core: a vertex array object to draw from, a named fragment output; glClearDepthf is 4.1) */
#define GL_FUNCS_OF_BUILD(X) \
    X(void, ClearDepth, (double)) X(void, GenVertexArrays, (GLsizei, GLuint*)) X(void, BindVertexArray, (GLuint)) \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint*)) X(void, BindFragDataLocation, (GLuint, GLuint, const GLchar*))
#else
#define GL_FUNCS_OF_BUILD(X) X(void, ClearDepthf, (GLfloat))
#endif
#define GL_PTR(ret, name, args) static ret (*gl##name) args;
GL_FUNCS(GL_PTR)
static int gl_ready = -1;
static int gl_load(void)
{
    if (gl_ready >= 0) return gl_ready;
    gl_ready = 1;
#define GL_GET(ret, name, args) if (!(gl##name = (ret (*) args)SDL_GL_GetProcAddress("gl" #name))) { colo_log("dexmodel: no gl" #name "\n"); gl_ready = 0; }
    GL_FUNCS(GL_GET)
    return gl_ready;
}
#if DX_LGFX
#define CLEAR_DEPTH(d) glClearDepth(d)
#else
#define CLEAR_DEPTH(d) glClearDepthf(d)
#endif

/* ---- GLSL ES 1.00 as 3.30 core (lgfx builds; static, so launcher/test/dexshaders.c checks this very code on every shader the
 * discs make). The ES text is hsd-material.js's dialect, as dexhsd.c writes it and the prefixes below: declarations one to a
 * line, "void main() {" ending its line, no preprocessor. gldk's rewrite (games/src/ext/sms_gx/src/gldk/gldk_rewrite.cpp) reads
 * those lines as lines, so a shader that doesn't keep to it is refused here, by name, instead of failing later on the console.
 * Line by line: precision statements go; attribute -> in; varying -> out (vertex) / in (fragment); texture2D( -> texture(;
 * gl_FragColor -> o_color, the fragment output (location 0). The vertex inputs are only the ones dexmodel.c feeds; *inputs gets
 * the ones declared (DX_IN_*). Returns malloc'd text, or NULL with why. */
enum { DX_IN_POSITION = 0, DX_IN_NORMAL = 1, DX_IN_COLOR = 2, DX_IN_UV = 3 };   /* the locations bound; hsdUvN at DX_IN_UV + N */
static int dx_input_location(const char* name, size_t n)
{
    if (n == 8 && !memcmp(name, "position", 8)) return DX_IN_POSITION;
    if (n == 6 && !memcmp(name, "normal", 6)) return DX_IN_NORMAL;
    if (n == 8 && !memcmp(name, "hsdColor", 8)) return DX_IN_COLOR;
    if (n == 6 && !memcmp(name, "hsdUv", 5) && name[5] >= '0' && name[5] <= '7') return DX_IN_UV + (name[5] - '0');
    return -1;
}
static int dx_word(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
typedef struct { char* p; size_t n, cap; int bad; } DxText;
static void dx_put(DxText* t, const char* s, size_t n)
{
    if (t->bad) return;
    if (t->n + n + 1 > t->cap) {
        size_t cap = t->cap ? t->cap * 2 : 4096;
        while (cap < t->n + n + 1) cap *= 2;
        char* more = realloc(t->p, cap);
        if (!more) { t->bad = 1; return; }
        t->p = more; t->cap = cap;
    }
    memcpy(t->p + t->n, s, n);
    t->n += n;
    t->p[t->n] = 0;
}
static void dx_puts(DxText* t, const char* s) { dx_put(t, s, strlen(s)); }
/* a declaration line's one name: "<kw> <type> <name>;" (an array's [n] after it allowed); 0 when it holds more than one */
static int dx_decl_name(const char* rest, const char** name, size_t* n)
{
    const char* semi = strchr(rest, ';');
    if (!semi || strchr(rest, ',') || strchr(semi + 1, ';')) return 0;
    for (const char* q = semi + 1; *q; q++) if (*q != ' ' && *q != '\t' && *q != '\r') return 0;
    const char* e = semi;
    while (e > rest && (e[-1] == ' ' || e[-1] == '\t')) e--;
    if (e > rest && e[-1] == ']') { while (e > rest && e[-1] != '[') e--; if (e > rest) e--; }
    const char* b = e;
    while (b > rest && dx_word(b[-1])) b--;
    if (b == e) return 0;
    *name = b; *n = (size_t)(e - b);
    return 1;
}
__attribute__((unused)) static char* glsl330(int vertex, const char* prefix, const char* src, unsigned* inputs, char* why, size_t ws)
{
    /* names that are GLSL ES 1.00 only, or words 4.60 (uam's dialect after gldk's rewrite) keeps for itself */
    static const char* const REFUSED[] = {"gl_FragData", "gl_FragDepthEXT", "gl_LastFragData", "texture2DProj", "texture2DLod",
        "texture2DProjLod", "textureCube", "textureCubeLod", "in", "out", "layout", "centroid", "flat", "smooth", "noperspective",
        "sample", "patch", "texture", "buffer", "shared", "coherent", "volatile", "restrict", "readonly", "writeonly", "precise",
        "subroutine", "o_color", "gldk_clip", NULL};
    DxText t = {0};
    *inputs = 0;
    dx_puts(&t, vertex ? "#version 330 core\n" : "#version 330 core\nout vec4 o_color;\n");
    int mains = 0;
    for (int part = 0; part < 2; part++) {
        const char* s = part ? src : prefix;
        while (s && *s) {
            const char* e = strchr(s, '\n');
            const size_t len = e ? (size_t)(e - s) : strlen(s);
            char line[1024];
            if (len >= sizeof line) { snprintf(why, ws, "a shader line of %zu characters", len); free(t.p); return NULL; }
            memcpy(line, s, len); line[len] = 0;
            s += len + (e ? 1 : 0);
            const char* l = line;
            while (*l == ' ' || *l == '\t') l++;
            const size_t indent = (size_t)(l - line);
            if (*l == '#') { snprintf(why, ws, "a preprocessor line: %.60s", l); free(t.p); return NULL; }
            if (!strncmp(l, "precision ", 10)) continue;
            if (strstr(l, "main") && strstr(l, "void")) {
                if (strcmp(l, "void main() {")) { snprintf(why, ws, "main isn't \"void main() {\" on its own line: %.60s", l); free(t.p); return NULL; }
                mains++;
            }
            const char* kw = NULL; size_t kwlen = 0;
            if (!strncmp(l, "attribute ", 10)) {
                if (!vertex) { snprintf(why, ws, "an attribute in a fragment shader"); free(t.p); return NULL; }
                kw = "in "; kwlen = 10;
            } else if (!strncmp(l, "varying ", 8)) { kw = vertex ? "out " : "in "; kwlen = 8; }
            else if (!strncmp(l, "uniform ", 8)) { kw = "uniform "; kwlen = 8; }
            if (kw) {
                const char* name; size_t n;
                if (!dx_decl_name(l + kwlen, &name, &n)) { snprintf(why, ws, "not one declaration on its line: %.60s", l); free(t.p); return NULL; }
                if (kwlen == 10) {
                    const int at = dx_input_location(name, n);
                    if (at < 0) { snprintf(why, ws, "a vertex input dexmodel.c doesn't feed: %.*s", (int)n, name); free(t.p); return NULL; }
                    *inputs |= 1u << at;
                }
            }
            /* the line, word by word */
            dx_put(&t, line, indent);
            const char* q = l;
            if (kw) { dx_puts(&t, kw); q = l + kwlen; }
            while (*q) {
                if (!dx_word(*q) || (q > l && dx_word(q[-1]))) { dx_put(&t, q, 1); q++; continue; }
                const char* b = q;
                while (dx_word(*q)) q++;
                const size_t n = (size_t)(q - b);
                for (int k = 0; REFUSED[k]; k++)
                    if (strlen(REFUSED[k]) == n && !memcmp(b, REFUSED[k], n)) {
                        snprintf(why, ws, "\"%s\" isn't taken over to GLSL 3.30: %.60s", REFUSED[k], l); free(t.p); return NULL;
                    }
                const char* p = q;
                while (*p == ' ') p++;
                if (n == 9 && !memcmp(b, "texture2D", 9) && *p == '(') dx_puts(&t, "texture");
                else if (n == 12 && !memcmp(b, "gl_FragColor", 12)) {
                    if (vertex) { snprintf(why, ws, "gl_FragColor in a vertex shader"); free(t.p); return NULL; }
                    dx_puts(&t, "o_color");
                } else dx_put(&t, b, n);
            }
            dx_puts(&t, "\n");
        }
    }
    if (mains != 1) { snprintf(why, ws, "%d main functions", mains); free(t.p); return NULL; }
    if (t.bad) { snprintf(why, ws, "out of memory"); free(t.p); return NULL; }
    return t.p;
}

/* ---- the file */
enum { MAX_LAYERS = 8 };
typedef struct { char* name; int kind, n; float v[4]; GLint at; int track; } Uniform;   /* track: its texture (xform) or alpha track, -1 none */
typedef struct {
    GLuint id;
    int double_sided, depth_test, depth_write, depth_func, blend, src, dst, src_a, dst_a;
    Uniform* u; int nu;
    GLint mv, proj, nrm, amb, ldir, lcol, a_pos, a_nrm, a_col, a_uv[8];
    int opaque;
    int shared;   /* its GL program is an earlier one's of the same model (same shaders: a map's 276 materials are 17 programs) */
    int sp;       /* its GL program's entry in the process's table (gl_progs), -1 none */
    int located;  /* its uniforms' locations are read (its GL program is done: prog_locate) */
} Program;
typedef struct {
    int program, n, nidx, wide, color, nuv, uvsrc[8];
    float *pos, *nrm, *uv[8], *col;
    unsigned short* draw;
    void* idx;
    GLuint vbo_dyn, vbo_static, ibo;
    float* moved;   /* this frame's positions and normals, interleaved */
    int motion;      /* 0 not looked at yet, 1 the same in every frame, 2 moves */
    int at_frame;   /* the frame vbo_dyn holds (-1: none yet): a still model (a map, model/mapbg.c) is moved and sent once */
} Mesh;
typedef struct { int nprog, *prog, layer; float* xform; } TexTrack;
typedef struct { int nprog, *prog; float* alpha; } AlphaTrack;
struct DexModel {
    float center[3], radius;
    int fitted; float back[16];   /* dexmodel_fit: how much further off at 16 turns */
    GLuint* tex; int ntex;
    Program* prog; int nprog;
    Mesh* mesh; int nmesh;
    int draws, frames; float fps; float* mats;
    TexTrack* tt; int ntt;
    AlphaTrack* at; int nat;
    unsigned char* data;   /* the payload, which the arrays above point into */
    int ready;             /* every program of it is done (compiled or not): it can be drawn (dexmodel_ready) */
    int up;                /* its meshes' buffers made, of nmesh (dexmodel_defer_meshes: the rest by dexmodel_upload) */
};

typedef struct { const unsigned char* p; size_t left; int bad; const unsigned char* start; } Reader;
/* (each array of numbers starts 4-byte aligned in the payload: sd-models.mjs Writer align) */
static void rd_align(Reader* r) { const size_t off = (size_t)(r->p - r->start) & 3; if (off && !r->bad) { if (4 - off > r->left) r->bad = 1; else { r->p += 4 - off; r->left -= 4 - off; } } }
static const void* take(Reader* r, size_t n)
{
    if (r->bad || n > r->left) { r->bad = 1; return NULL; }
    const void* at = r->p; r->p += n; r->left -= n; return at;
}
static unsigned rd_u8(Reader* r) { const unsigned char* p = take(r, 1); return p ? p[0] : 0; }
static unsigned rd_u16(Reader* r) { const unsigned char* p = take(r, 2); return p ? p[0] | p[1] << 8 : 0; }
static unsigned rd_u32(Reader* r) { const unsigned char* p = take(r, 4); return p ? p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24 : 0; }
static float rd_f32(Reader* r) { unsigned u = rd_u32(r); float f; memcpy(&f, &u, 4); return f; }
/* n floats in place (the payload is little-endian, as the Switch is), or NULL */
static float* rd_f32s(Reader* r, size_t n) { if (n > (1u << 26)) { r->bad = 1; return NULL; } rd_align(r); return (float*)take(r, n * 4); }
static char* rd_str(Reader* r)
{
    unsigned n = rd_u32(r);
    const char* s = take(r, n);
    if (!s) return NULL;
    char* out = malloc(n + 1);
    if (out) { memcpy(out, s, n); out[n] = 0; }
    return out;
}

static const char VERTEX_PREFIX[] =
    "precision highp float;\nuniform mat4 modelViewMatrix;\nuniform mat4 projectionMatrix;\nuniform mat3 normalMatrix;\n"
    "attribute vec3 position;\nattribute vec3 normal;\n";
static const char FRAGMENT_PREFIX[] = "precision highp float;\n";

#if !DX_LGFX
static GLuint shader(GLenum kind, const char* prefix, const char* src, char* why, size_t why_size)
{
    GLuint s = glCreateShader(kind);
    const char* parts[2] = {prefix, src};
    glShaderSource(s, 2, parts, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = ""; glGetShaderInfoLog(s, sizeof log, NULL, log);
        snprintf(why, why_size, "a %s shader didn't compile: %s", kind == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
#endif

/* A GL program of two ES shaders (each after its prefix): 0 and why when it can't be made.
 * ES build: compiled and linked here, as it always was (0 too when it didn't link; *sh stays 0).
 * lgfx build: made 3.30 (glsl330), the vertex inputs bound at DX_IN_* (*inputs: the ones declared), linked without waiting:
 * program_done says when it is ready. sh[2]: its shaders, kept for program_done's message. */
static GLuint program_make(const char* vprefix, const char* vs, const char* fprefix, const char* fs, unsigned* inputs, GLuint sh[2], char* why, size_t ws)
{
    *inputs = 0;
    sh[0] = sh[1] = 0;
#if DX_LGFX
    unsigned fin = 0;
    char* v = glsl330(1, vprefix, vs, inputs, why, ws);
    char* f = v ? glsl330(0, fprefix, fs, &fin, why, ws) : NULL;
    if (!f) { free(v); return 0; }
    const GLuint id = glCreateProgram();
    const char* src[2] = {v, f};
    for (int k = 0; k < 2; k++) {
        sh[k] = glCreateShader(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(sh[k], 1, &src[k], NULL);
        glCompileShader(sh[k]);
        glAttachShader(id, sh[k]);
    }
    static const char* const INPUT[DX_IN_UV + 8] = {"position", "normal", "hsdColor", "hsdUv0", "hsdUv1", "hsdUv2", "hsdUv3", "hsdUv4", "hsdUv5", "hsdUv6", "hsdUv7"};
    for (int a = 0; a < DX_IN_UV + 8; a++) if (*inputs >> a & 1) glBindAttribLocation(id, (GLuint)a, INPUT[a]);
    glBindFragDataLocation(id, 0, "o_color");
    glLinkProgram(id);   /* (gldk: the sources are read here, uam runs on its own thread) */
    free(v); free(f);
    return id;
#else
    GLuint v = shader(GL_VERTEX_SHADER, vprefix, vs, why, ws), fr = v ? shader(GL_FRAGMENT_SHADER, fprefix, fs, why, ws) : 0;
    GLuint id = 0;
    if (v && fr) {
        id = glCreateProgram();
        glAttachShader(id, v); glAttachShader(id, fr);
        if (!vprefix[0]) glBindAttribLocation(id, 0, "position");   /* (the shadows': one input, at 0) */
        glLinkProgram(id);
        GLint linked = 0; glGetProgramiv(id, GL_LINK_STATUS, &linked);
        if (!linked) { char log[400] = ""; glGetProgramInfoLog(id, sizeof log, NULL, log); snprintf(why, ws, "a program didn't link: %s", log); glDeleteProgram(id); id = 0; }
    }
    if (v) glDeleteShader(v);
    if (fr) glDeleteShader(fr);
    return id;
#endif
}

/* lgfx build: 1 once the program is linked, -1 when it didn't (why: the GL's words), 0 while it still compiles (asked without
 * waiting: GL_COMPLETION_STATUS_KHR, where the GL has KHR_parallel_shader_compile; gldk has it). Its shaders go once it's done.
 * ES build: program_make did it all: 1. */
static int gl_parallel = -1;
static int program_done(GLuint id, GLuint sh[2], char* why, size_t ws)
{
#if DX_LGFX
    if (gl_parallel < 0) gl_parallel = SDL_GL_ExtensionSupported("GL_KHR_parallel_shader_compile") ? 1 : 0;
    if (gl_parallel) { GLint done = 0; glGetProgramiv(id, 0x91B1 /* GL_COMPLETION_STATUS_KHR */, &done); if (!done) return 0; }
    GLint linked = 0; glGetProgramiv(id, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[400] = "";
        glGetProgramInfoLog(id, sizeof log, NULL, log);
        for (int k = 0; k < 2 && sh[k]; k++) {   /* (a stage that didn't compile says more than the link) */
            GLint ok = 1; glGetShaderiv(sh[k], GL_COMPILE_STATUS, &ok);
            if (!ok) { glGetShaderInfoLog(sh[k], sizeof log, NULL, log); break; }
        }
        snprintf(why, ws, "a program didn't link: %s", log);
    }
    for (int k = 0; k < 2; k++) if (sh[k]) { glDeleteShader(sh[k]); sh[k] = 0; }
    return linked ? 1 : -1;
#else
    (void)id; (void)sh; (void)why; (void)ws;
    return 1;
#endif
}

/* Story editor portrait (model-viewer.js portrait viewer): frames the model on its head and shoulders, the top 40 % of its
 * height (PORTRAIT.span), by the first pose's top. Call once after dexmodel_load; draw with zoom 1.08 / 1.3 (PORTRAIT.margin). */
void dexmodel_portrait(DexModel* m)
{
    if (!m || !m->mats || m->draws <= 0) return;
    float lo = INFINITY, hi = -INFINITY;
    for (int i = 0; i < m->nmesh; i++) {
        const Mesh* s = &m->mesh[i];
        if (!s->pos || !s->draw || m->prog[s->program].a_pos < 0) continue;
        for (int v = 0; v < s->n; v++) {
            if (s->draw[v] >= m->draws) continue;
            const float* t = m->mats + (size_t)s->draw[v] * 12;
            const float y = t[1] * s->pos[v * 3] + t[4] * s->pos[v * 3 + 1] + t[7] * s->pos[v * 3 + 2] + t[10];
            if (y < lo) lo = y;
            if (y > hi) hi = y;
        }
    }
    if (!(hi > lo)) return;
    m->radius = (hi - lo) * 0.4f / 2;
    m->center[1] = hi - m->radius;
}

/* The GL programs of every model loaded, by their shaders' source: one compiled once a run however many models use it (a
 * compile is 160-350 ms on the console with Mesa, 100-140 with uam; the map's parts and the cast share most). Each model's
 * programs hold a reference. Also what was last set on each (render()): the actor its view is for, the material whose values
 * it holds. state: 1 linked (the uniforms' locations read), -1 it didn't, 0 still compiling (lgfx build: gp_poll). */
typedef struct {
    GLuint id; char* vs; char* fs; int refs;
    GLint mv, proj, nrm, amb, ldir, lcol, a_pos, a_nrm, a_col, a_uv[8];
    unsigned long long frame_stamp, mat_stamp; const DexModel* mat_model; int mat_last;
    int state; GLuint sh[2];
} GlProg;
static GlProg* gl_progs;
static int gl_nprogs;
static int gp_find(const char* vs, const char* fs)
{
    for (int i = 0; i < gl_nprogs; i++) if (gl_progs[i].refs > 0 && !strcmp(gl_progs[i].vs, vs) && !strcmp(gl_progs[i].fs, fs)) return i;
    return -1;
}
static void g_refs_add(int i) { gl_progs[i].refs++; }
static void gp_uniforms(GlProg* g)
{
    g->mv = glGetUniformLocation(g->id, "modelViewMatrix"); g->proj = glGetUniformLocation(g->id, "projectionMatrix");
    g->nrm = glGetUniformLocation(g->id, "normalMatrix"); g->amb = glGetUniformLocation(g->id, "ambientLight");
    g->ldir = glGetUniformLocation(g->id, "lightDir"); g->lcol = glGetUniformLocation(g->id, "lightColor");
}
/* a new entry for a program program_make made: its vertex inputs where they are (ES build: as the GL says, it linked already;
 * lgfx build: where they were bound, for those its vertex shader declares) */
static int gp_add(const char* vs, const char* fs, GLuint id, unsigned inputs, const GLuint sh[2])
{
    int i = 0;
    while (i < gl_nprogs && gl_progs[i].refs > 0) i++;
    if (i == gl_nprogs) {
        GlProg* more = realloc(gl_progs, sizeof *more * (size_t)(gl_nprogs + 1));
        if (!more) return -1;
        gl_progs = more; gl_nprogs++;
    }
    GlProg* g = &gl_progs[i];
    memset(g, 0, sizeof *g);
    g->vs = strdup(vs); g->fs = strdup(fs);
    if (!g->vs || !g->fs) { free(g->vs); free(g->fs); g->vs = g->fs = NULL; return -1; }
    g->id = id; g->refs = 1; g->mat_last = -1;
    g->sh[0] = sh[0]; g->sh[1] = sh[1];
#if DX_LGFX
    g->a_pos = inputs >> DX_IN_POSITION & 1 ? DX_IN_POSITION : -1;
    g->a_nrm = inputs >> DX_IN_NORMAL & 1 ? DX_IN_NORMAL : -1;
    g->a_col = inputs >> DX_IN_COLOR & 1 ? DX_IN_COLOR : -1;
    for (int s = 0; s < 8; s++) g->a_uv[s] = inputs >> (DX_IN_UV + s) & 1 ? DX_IN_UV + s : -1;
    g->state = 0;
#else
    (void)inputs;
    g->a_pos = glGetAttribLocation(id, "position"); g->a_nrm = glGetAttribLocation(id, "normal");
    g->a_col = glGetAttribLocation(id, "hsdColor");
    for (int s = 0; s < 8; s++) { char n[16]; snprintf(n, sizeof n, "hsdUv%d", s); g->a_uv[s] = glGetAttribLocation(id, n); }
    gp_uniforms(g);
    g->state = 1;
#endif
    return i;
}
/* 1 once the entry's program is done (state set), 0 while it compiles */
static int gp_poll(GlProg* g)
{
    if (g->state) return 1;
    char why[600] = "";
    const int done = program_done(g->id, g->sh, why, sizeof why);
    if (!done) return 0;
    if (done < 0) colo_log("dexmodel: %s\n", why);
    else gp_uniforms(g);
    g->state = done;
    return 1;
}
static void gp_release(int i)
{
    if (i < 0 || i >= gl_nprogs || gl_progs[i].refs <= 0) return;
    if (--gl_progs[i].refs) return;
    if (gl_ready == 1) {
        glDeleteProgram(gl_progs[i].id);
        for (int k = 0; k < 2; k++) if (gl_progs[i].sh[k]) glDeleteShader(gl_progs[i].sh[k]);
    }
    free(gl_progs[i].vs); free(gl_progs[i].fs);
    memset(&gl_progs[i], 0, sizeof gl_progs[i]);
}
/* A model's program, once its GL program is done: the uniforms' locations read (or, when it didn't link, not drawn). 1 then,
 * 0 while it compiles. */
static int prog_locate(Program* p)
{
    if (p->located) return 1;
    if (p->id && p->sp >= 0) {
        GlProg* g = &gl_progs[p->sp];
        if (!gp_poll(g)) return 0;
        if (g->state < 0) p->id = 0;
        else {
            p->mv = g->mv; p->proj = g->proj; p->nrm = g->nrm; p->amb = g->amb; p->ldir = g->ldir; p->lcol = g->lcol;
            for (int k = 0; k < p->nu; k++) p->u[k].at = p->u[k].name ? glGetUniformLocation(p->id, p->u[k].name) : -1;
        }
    }
    p->located = 1;
    return 1;
}
int dexmodel_ready(DexModel* m)
{
    if (!m) return 0;
    if (m->up < m->nmesh) return 0;   /* (buffers still to be made: dexmodel_upload) */
    if (m->ready || gl_ready != 1) return 1;
    int all = 1;
    for (int i = 0; i < m->nprog; i++) if (!prog_locate(&m->prog[i])) all = 0;
    m->ready = all;
    return all;
}

void dexmodel_free(DexModel* m)
{
    if (!m) return;
    if (gl_ready == 1) {
        if (m->tex) glDeleteTextures(m->ntex, m->tex);
        for (int i = 0; i < m->nprog; i++) if (!m->prog[i].shared) gp_release(m->prog[i].sp);
        for (int i = 0; i < m->nmesh; i++) {
            Mesh* s = &m->mesh[i];
            GLuint b[3] = {s->vbo_dyn, s->vbo_static, s->ibo};
            glDeleteBuffers(3, b);
        }
    }
    for (int i = 0; i < m->nprog; i++) { for (int k = 0; k < m->prog[i].nu; k++) free(m->prog[i].u[k].name); free(m->prog[i].u); }
    for (int i = 0; i < m->nmesh; i++) free(m->mesh[i].moved);
    for (int i = 0; i < m->ntt; i++) free(m->tt[i].prog);
    for (int i = 0; i < m->nat; i++) free(m->at[i].prog);
    free(m->tex); free(m->prog); free(m->mesh); free(m->tt); free(m->at); free(m->data);
    free(m);
}

/* lgfx build: the one vertex array object every model draws from (and the slots enabled on it: it keeps them) */
static GLuint dx_vao;
static uint32_t dx_vao_on;
#if DX_LGFX
static void vao_bind(void)
{
    if (!dx_vao) { glGenVertexArrays(1, &dx_vao); dx_vao_on = 0; }
    glBindVertexArray(dx_vao);
}
#endif

int dexmodel_sharp;
static DexLoadStats load_stats;
void dexmodel_load_stats(DexLoadStats* out) { *out = load_stats; }
static double ms_since(Uint64 from) { return (double)(SDL_GetPerformanceCounter() - from) * 1000.0 / (double)SDL_GetPerformanceFrequency(); }
static int is_pow2(int v) { return v > 0 && !(v & (v - 1)); }

/* A mesh's buffers: the moved positions and normals (vbo_dyn), the uv sets and colours, which don't move (one buffer, one
 * after another), the indices. On deko3d (gldk) each buffer is a memory block of its own: ~0.3 ms each on the console,
 * the HQ Lab's 330 meshes 307 ms in one frame, hence dexmodel_defer_meshes / dexmodel_upload. */
static void mesh_upload(Mesh* s)
{
    GLuint b[3]; glGenBuffers(3, b);
    s->vbo_dyn = b[0]; s->vbo_static = b[1]; s->ibo = b[2];
    const size_t uvb = (size_t)s->n * 2 * 4, colb = s->color ? (size_t)s->n * 16 : 0;
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo_static);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(uvb * s->nuv + colb + 4), NULL, GL_STATIC_DRAW);
    for (int k = 0; k < s->nuv; k++) glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)(uvb * k), (GLsizeiptr)uvb, s->uv[k]);
    if (colb) glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)(uvb * s->nuv), (GLsizeiptr)colb, s->col);
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)s->n * 24), NULL, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)((size_t)s->nidx * (s->wide ? 4 : 2)), s->idx, GL_STATIC_DRAW);
}
static void mesh_bind_begin(GLint* was_ab, GLint* was_eab)
{
#if DX_LGFX
    (void)was_ab; (void)was_eab;
    vao_bind();   /* (an element buffer binds to the bound vertex array: 3.3 core has no default one) */
#else
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, was_ab); glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, was_eab);
#endif
}
static void mesh_bind_end(GLint was_ab, GLint was_eab)
{
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)was_ab);
#if DX_LGFX
    glBindVertexArray(0);
    (void)was_eab;
#else
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)was_eab);
#endif
}
int dexmodel_defer_meshes;
int dexmodel_upload(DexModel* m, double budget_ms)
{
    if (!m || m->up >= m->nmesh) return 1;
    const Uint64 from = SDL_GetPerformanceCounter();
    GLint was_ab = 0, was_eab = 0;
    mesh_bind_begin(&was_ab, &was_eab);
    do mesh_upload(&m->mesh[m->up++]);
    while (m->up < m->nmesh && ms_since(from) < budget_ms);
    mesh_bind_end(was_ab, was_eab);
    return m->up >= m->nmesh;
}

DexModel* dexmodel_load(SDL_Renderer* ren, unsigned char* payload, size_t size, char* why, size_t why_size)
{
    (void)ren;
    if (!gl_load()) { free(payload); snprintf(why, why_size, "no OpenGL ES functions"); return NULL; }
    DexModel* m = calloc(1, sizeof *m);
    if (!m) { free(payload); snprintf(why, why_size, "out of memory"); return NULL; }
    m->data = payload;
    memset(&load_stats, 0, sizeof load_stats);
    Uint64 step = SDL_GetPerformanceCounter();
    const size_t plain = size;
    Reader r = {m->data, plain, 0, m->data};
    if (rd_u32(&r) != 2) { dexmodel_free(m); snprintf(why, why_size, "a model file of another version"); return NULL; }
    for (int k = 0; k < 3; k++) m->center[k] = rd_f32(&r);
    m->radius = rd_f32(&r);
    /* textures */
    m->ntex = (int)rd_u32(&r);
    if (m->ntex > 256) r.bad = 1;
    m->tex = calloc(m->ntex ? m->ntex : 1, sizeof *m->tex);
    if (m->ntex && !r.bad) glGenTextures(m->ntex, m->tex);
    GLint was_unit = GL_TEXTURE0, was_tex0 = 0;   /* (SDL's state, put back below; lgfx sets its own again at each flush) */
    if (!DX_LGFX) glGetIntegerv(GL_ACTIVE_TEXTURE, &was_unit);
    glActiveTexture(GL_TEXTURE0);
    if (!DX_LGFX) glGetIntegerv(GL_TEXTURE_BINDING_2D, &was_tex0);
    /* A model can carry one picture many times (the motorcycle's atlas, 14): uploaded once, the rest share its name (deleting
     * a name twice is nothing to GL). */
    struct { const void* px; int w, h, ws, wt, mip; } seen[256];
    for (int i = 0; i < m->ntex && !r.bad; i++) {
        const int w = (int)rd_u16(&r), h = (int)rd_u16(&r), ws = (int)rd_u8(&r), wt = (int)rd_u8(&r), mip = (int)rd_u8(&r);
        rd_u8(&r);
        rd_align(&r);
        const void* px = take(&r, (size_t)w * h * 4);
        if (!px) break;
        seen[i].px = px; seen[i].w = w; seen[i].h = h; seen[i].ws = ws; seen[i].wt = wt; seen[i].mip = mip;
        int same = -1;
        for (int j = 0; j < i && same < 0; j++)
            if (seen[j].w == w && seen[j].h == h && seen[j].ws == ws && seen[j].wt == wt && seen[j].mip == mip && !memcmp(seen[j].px, px, (size_t)w * h * 4)) same = j;
        if (same >= 0) { glDeleteTextures(1, &m->tex[i]); m->tex[i] = m->tex[same]; continue; }
        const int pot = is_pow2(w) && is_pow2(h);   /* (OpenGL ES 2 repeats and mipmaps only those) */
        static const GLint WRAP[3] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT};
        glBindTexture(GL_TEXTURE_2D, m->tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, pot && ws < 3 ? WRAP[ws] : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, pot && wt < 3 ? WRAP[wt] : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        if ((mip || dexmodel_sharp) && pot) {
            glGenerateMipmap(GL_TEXTURE_2D); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            if (dexmodel_sharp && SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic"))
                glTexParameteri(GL_TEXTURE_2D, 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */, 8);
        }
        else glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)was_tex0);
    glActiveTexture((GLenum)was_unit);
    load_stats.textures = m->ntex; load_stats.tex_ms = ms_since(step); step = SDL_GetPerformanceCounter();
    /* programs */
    m->nprog = (int)rd_u32(&r);
    if (m->nprog > 1024) r.bad = 1;
    m->prog = calloc(m->nprog ? m->nprog : 1, sizeof *m->prog);
    char** srcs = calloc((size_t)(m->nprog ? m->nprog : 1) * 2, sizeof *srcs);   /* each program's shaders, to find one made already */
    if (!srcs) r.bad = 1;
    for (int i = 0; i < m->nprog && !r.bad; i++) {
        Program* p = &m->prog[i];
        p->sp = -1;
        char* vs = rd_str(&r); char* fs = rd_str(&r);
        int same = -1;
        for (int k = 0; vs && fs && k < i && same < 0; k++)
            if (srcs[k * 2] && m->prog[k].id && !strcmp(srcs[k * 2], vs) && !strcmp(srcs[k * 2 + 1], fs)) same = k;
        int* st[9] = {&p->double_sided, &p->depth_test, &p->depth_write, &p->depth_func, &p->blend, &p->src, &p->dst, &p->src_a, &p->dst_a};
        for (int k = 0; k < 9; k++) *st[k] = (int)rd_u8(&r);
        p->nu = (int)rd_u32(&r);
        if (p->nu > 64) { r.bad = 1; free(vs); free(fs); break; }
        p->u = calloc(p->nu ? p->nu : 1, sizeof *p->u);
        for (int k = 0; k < p->nu && !r.bad; k++) {
            Uniform* u = &p->u[k];
            u->name = rd_str(&r);
            u->kind = (int)rd_u8(&r);
            u->n = u->kind == 0 || u->kind == 3 ? 1 : u->kind == 1 ? 3 : 4;
            for (int c = 0; c < u->n; c++) u->v[c] = rd_f32(&r);
        }
        p->opaque = !p->blend;
        const GlProg* g = NULL;
        if (same >= 0 && !r.bad) {   /* (the same locations: the uniforms are all set at each draw) */
            const Program* o = &m->prog[same];
            p->id = o->id; p->shared = 1; p->sp = o->sp;
            g = &gl_progs[p->sp];
        } else if (vs && fs && !r.bad && (p->sp = gp_find(vs, fs)) >= 0) {   /* (made for an earlier model: the map's parts, the cast) */
            g_refs_add(p->sp);
            g = &gl_progs[p->sp];
            p->id = g->id;
        } else if (vs && fs && !r.bad) {
            char err[600] = "";
            unsigned inputs = 0;
            GLuint sh[2];
            load_stats.compiled++;
            p->id = program_make(VERTEX_PREFIX, vs, FRAGMENT_PREFIX, fs, &inputs, sh, err, sizeof err);
            if (!p->id) colo_log("dexmodel: %s\n", err);
            else if ((p->sp = gp_add(vs, fs, p->id, inputs, sh)) < 0) {   /* (out of memory: not drawn) */
                glDeleteProgram(p->id); p->id = 0;
                for (int k = 0; k < 2; k++) if (sh[k]) glDeleteShader(sh[k]);
            } else g = &gl_progs[p->sp];
        }
        if (g) {   /* (the vertex inputs are known now; the uniforms once the program is done: prog_locate) */
            p->a_pos = g->a_pos; p->a_nrm = g->a_nrm; p->a_col = g->a_col;
            memcpy(p->a_uv, g->a_uv, sizeof p->a_uv);
        }
        if (!DX_LGFX) prog_locate(p);   /* (ES: done already, as it always was) */
        srcs[i * 2] = vs; srcs[i * 2 + 1] = fs;
    }
    for (int i = 0; srcs && i < m->nprog * 2; i++) free(srcs[i]);
    free(srcs);
    load_stats.programs = m->nprog; load_stats.prog_ms = ms_since(step); step = SDL_GetPerformanceCounter();
    /* meshes */
    m->nmesh = (int)rd_u32(&r);
    if (m->nmesh > 4096) r.bad = 1;
    m->mesh = calloc(m->nmesh ? m->nmesh : 1, sizeof *m->mesh);
    GLint was_ab = 0, was_eab = 0;
    mesh_bind_begin(&was_ab, &was_eab);
    for (int i = 0; i < m->nmesh && !r.bad; i++) {
        Mesh* s = &m->mesh[i];
        s->program = (int)rd_u32(&r); s->n = (int)rd_u32(&r); s->nidx = (int)rd_u32(&r);
        const unsigned flags = rd_u8(&r);
        s->color = flags & 1; s->wide = (flags & 2) != 0; s->nuv = (int)rd_u8(&r);
        if (s->program >= m->nprog || s->nuv > 8 || s->n > (1 << 20) || s->nidx > (1 << 22)) { r.bad = 1; break; }
        for (int k = 0; k < s->nuv; k++) s->uvsrc[k] = (int)rd_u8(&r);
        s->pos = rd_f32s(&r, (size_t)s->n * 3); s->nrm = rd_f32s(&r, (size_t)s->n * 3);
        for (int k = 0; k < s->nuv; k++) s->uv[k] = rd_f32s(&r, (size_t)s->n * 2);
        if (s->color) s->col = rd_f32s(&r, (size_t)s->n * 4);
        rd_align(&r);
        s->draw = (unsigned short*)take(&r, (size_t)s->n * 2);
        rd_align(&r);
        s->idx = (void*)take(&r, (size_t)s->nidx * (s->wide ? 4 : 2));
        if (r.bad) break;
        s->moved = malloc((size_t)s->n * 6 * sizeof(float));
        s->at_frame = -1;
        if (!dexmodel_defer_meshes) { mesh_upload(s); m->up = i + 1; }
    }
    mesh_bind_end(was_ab, was_eab);
    load_stats.mesh_ms = ms_since(step);
    /* the motion */
    m->draws = (int)rd_u32(&r); m->frames = (int)rd_u32(&r); m->fps = rd_f32(&r);
    if (m->draws > 4096 || m->frames < 1 || m->frames > 2000) r.bad = 1;
    else m->mats = rd_f32s(&r, (size_t)m->frames * m->draws * 12);
    m->ntt = (int)rd_u32(&r);
    if (m->ntt > 256) r.bad = 1;
    m->tt = calloc(m->ntt ? m->ntt : 1, sizeof *m->tt);
    for (int i = 0; i < m->ntt && !r.bad; i++) {
        TexTrack* t = &m->tt[i];
        t->nprog = (int)rd_u32(&r);
        if (t->nprog > m->nprog) { r.bad = 1; break; }
        t->prog = calloc(t->nprog ? t->nprog : 1, sizeof *t->prog);
        for (int k = 0; k < t->nprog; k++) t->prog[k] = (int)rd_u32(&r);
        t->layer = (int)rd_u8(&r);
        t->xform = rd_f32s(&r, (size_t)m->frames * 4);
    }
    m->nat = (int)rd_u32(&r);
    if (m->nat > 256) r.bad = 1;
    m->at = calloc(m->nat ? m->nat : 1, sizeof *m->at);
    for (int i = 0; i < m->nat && !r.bad; i++) {
        AlphaTrack* t = &m->at[i];
        t->nprog = (int)rd_u32(&r);
        if (t->nprog > m->nprog) { r.bad = 1; break; }
        t->prog = calloc(t->nprog ? t->nprog : 1, sizeof *t->prog);
        for (int k = 0; k < t->nprog; k++) t->prog[k] = (int)rd_u32(&r);
        t->alpha = rd_f32s(&r, (size_t)m->frames);
    }
    for (int i = 0; i < m->nmesh && !r.bad; i++)
        for (int v = 0; v < m->mesh[i].n; v++) if (m->mesh[i].draw[v] >= m->draws) { r.bad = 1; break; }
    if (r.bad) { dexmodel_free(m); snprintf(why, why_size, "the model file is damaged"); return NULL; }
    /* each uniform's track, looked up once (render() used to compare names at every draw): the last one naming its
     * material wins, as there */
    for (int i = 0; i < m->nprog; i++)
        for (int k = 0; k < m->prog[i].nu; k++) {
            Uniform* u = &m->prog[i].u[k];
            u->track = -1;
            if (!u->name) continue;
            if (u->kind == 2 && !strncmp(u->name, "xform", 5)) {
                const int layer = atoi(u->name + 5);
                for (int q = 0; q < m->ntt; q++)
                    if (m->tt[q].layer == layer) for (int z = 0; z < m->tt[q].nprog; z++) if (m->tt[q].prog[z] == i) u->track = q;
            } else if (u->kind == 0 && !strcmp(u->name, "alpha"))
                for (int q = 0; q < m->nat; q++) for (int z = 0; z < m->at[q].nprog; z++) if (m->at[q].prog[z] == i) u->track = q;
        }
    return m;
}

/* ---- drawing
 * Rendering is offscreen: the model goes into one shared framebuffer (a colour texture, the SDL target, and a depth buffer), which
 * is resized when w/h change and freed by dexmodel_shutdown before SDL destroys its context. */
static int mesh_moves(const DexModel* m, const Mesh* s)
{
    for (int v = 0; m->frames > 1 && v < s->n; v++) {
        if (v && s->draw[v] == s->draw[v - 1]) continue;
        const float* first = m->mats + (size_t)s->draw[v] * 12;
        for (int f = 1; f < m->frames; f++)
            if (memcmp(first, first + (size_t)f * m->draws * 12, 12 * sizeof(float))) return 1;
    }
    return 0;
}
typedef struct { float m[16]; } M4;   /* column-major, as GL and three.js */
static M4 m4_mul(M4 a, M4 b)
{
    M4 o;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) {
        float s = 0; for (int k = 0; k < 4; k++) s += a.m[k * 4 + r] * b.m[c * 4 + k];
        o.m[c * 4 + r] = s;
    }
    return o;
}
static M4 m4_identity(void) { M4 o = {{0}}; o.m[0] = o.m[5] = o.m[10] = o.m[15] = 1; return o; }

static GLuint fbo, depth_rb;   /* the shared offscreen framebuffer and its depth buffer */
static int fbo_w, fbo_h, stencil;
static GLuint shadow_prog, shadow_sh[2];
static int shadow_state;   /* 0 not made, 1 made (compiling, or linked), -1 none */
static int shadow_linked;
static GLint shadow_mvp;
static void gq_reset(void);
void dexmodel_shutdown(void)
{
    if (gl_ready != 1) return;
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (depth_rb) glDeleteRenderbuffers(1, &depth_rb);
    if (shadow_prog) glDeleteProgram(shadow_prog);
    for (int k = 0; k < 2; k++) if (shadow_sh[k]) glDeleteShader(shadow_sh[k]);
#if DX_LGFX
    if (dx_vao) glDeleteVertexArrays(1, &dx_vao);
#endif
    dx_vao = 0; dx_vao_on = 0;
    fbo = depth_rb = 0; fbo_w = fbo_h = 0; shadow_prog = 0; shadow_sh[0] = shadow_sh[1] = 0;
    shadow_state = 0; shadow_linked = 0;   /* (made again on the next GL: a dock change makes a new one) */
    int left = 0;
    for (int i = 0; i < gl_nprogs; i++) left += gl_progs[i].refs > 0;
    if (left) colo_log("dexmodel: %d programs of models not freed outlive the GL\n", left);
    gq_reset();
    gl_parallel = -1;
    gl_ready = -1;   /* (the next renderer's functions fetched again) */
}

static const GLenum FACTOR[10] = {GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                                  GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR};
/* the file's blend factor index to GL's; an unknown index draws as GL_ONE rather than failing */
static GLenum factor(int i) { return i >= 0 && i < 10 ? FACTOR[i] : GL_ONE; }

/* ---- the actors' shadows: their solid meshes drawn once more, pressed flat onto the ground under each, along the
 * light. The stencil lets every pixel be darkened once, however many triangles land on it. */
static const float* shadow_floor;   /* the ground under each actor from `shadow_first` on; for the next scene only */
static int shadow_first;
static float shadow_dx, shadow_dz;   /* how far the shadow lies from its point, per unit of height */
void dexmodel_shadows(int first, const float* floor, float dx, float dz) { shadow_first = first; shadow_floor = floor; shadow_dx = dx; shadow_dz = dz; }
static const char SHADOW_VS[] = "attribute vec3 position;\nuniform mat4 mvp;\nvoid main() {\n  gl_Position = mvp * vec4(position, 1.0);\n}\n";
static const char SHADOW_FS[] = "precision mediump float;\nvoid main() {\n  gl_FragColor = vec4(0.0, 0.0, 0.0, 0.46);\n}\n";
/* 1 when the shadows' program can draw (made once; lgfx build: not waited for, no shadows until it's done) */
static int shadow_program(void)
{
    if (shadow_state < 0) return 0;
    char why[600] = "";
    if (!shadow_state) {
        unsigned inputs;
        shadow_prog = program_make("", SHADOW_VS, "", SHADOW_FS, &inputs, shadow_sh, why, sizeof why);
        shadow_state = shadow_prog ? 1 : -1;
        if (!shadow_prog) { colo_log("dexmodel: no shadows: %s\n", why); return 0; }
    }
    if (!shadow_linked) {
        const int done = program_done(shadow_prog, shadow_sh, why, sizeof why);
        if (!done) return 0;
        if (done < 0) {
            colo_log("dexmodel: no shadows: %s\n", why);
            glDeleteProgram(shadow_prog); shadow_prog = 0; shadow_state = -1;
            return 0;
        }
        shadow_mvp = glGetUniformLocation(shadow_prog, "mvp");
        shadow_linked = 1;
    }
    return 1;
}
/* drawn: the actors render() drew (their programs done) */
static void draw_shadows(const M4* view, const M4* proj, const DexActor* actor, int n, int slots, const unsigned char* drawn, uint32_t* on)
{
    if (!shadow_floor || !shadow_program()) return;
    glUseProgram(shadow_prog);
    for (int a = 0; a < slots; a++) if (*on >> a & 1 && a) glDisableVertexAttribArray(a);
    if (!(*on & 1)) glEnableVertexAttribArray(0);
    *on = 1;
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-2, -8);
    glEnable(GL_STENCIL_TEST); glStencilFunc(GL_EQUAL, 0, 0xff); glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    glEnable(GL_BLEND); glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    for (int who = shadow_first; who < n; who++) {
        DexModel* m = actor[who].m;
        if (!m || !drawn[who]) continue;
        const float f = shadow_floor[who - shadow_first];
        M4 flat = m4_identity();
        flat.m[4] = shadow_dx; flat.m[12] = -shadow_dx * f;
        flat.m[5] = 0;         flat.m[13] = f + 0.2f;   /* (a little over the ground: the map's layered surfaces) */
        flat.m[6] = shadow_dz; flat.m[14] = -shadow_dz * f;
        M4 place;
        memcpy(place.m, actor[who].place, sizeof place.m);
        const M4 mvp = m4_mul(*proj, m4_mul(*view, m4_mul(flat, place)));
        glUniformMatrix4fv(shadow_mvp, 1, GL_FALSE, mvp.m);
        for (int i = 0; i < m->nmesh; i++) {
            Mesh* s = &m->mesh[i];
            const Program* p = &m->prog[s->program];
            if (!p->id || !p->opaque || p->a_pos < 0 || s->at_frame < 0) continue;   /* (posed in the solid pass) */
            glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
            glDrawElements(GL_TRIANGLES, s->nidx, s->wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (void*)0);
        }
    }
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_POLYGON_OFFSET_FILL);
}

/* ---- what drawing costs (dexmodel_stats) */
static struct { Uint64 flush, skin, draw, shadow; int renders, draws; long long verts; double gpu; int gpu_n; } st;
void dexmodel_stats(DexStats* out)
{
    const double k = 1000.0 / (double)SDL_GetPerformanceFrequency();
    out->flush_ms = st.flush * k; out->skin_ms = st.skin * k; out->draw_ms = st.draw * k; out->shadow_ms = st.shadow * k;
    out->renders = st.renders; out->draws = st.draws; out->verts = st.verts; out->gpu_ms = st.gpu; out->gpu_n = st.gpu_n;
    memset(&st, 0, sizeof st);
}
/* The GPU's time for a render: EXT_disjoint_timer_query, a few in flight, each read once the GPU has it (never waited on) */
enum { GPU_QUERIES = 4 };
static struct { int ok; GLuint q[GPU_QUERIES]; int busy[GPU_QUERIES]; int open;
    void (*gen)(GLsizei, GLuint*); void (*begin)(GLenum, GLuint); void (*end)(GLenum);
    void (*getuiv)(GLuint, GLenum, GLuint*); void (*getui64v)(GLuint, GLenum, uint64_t*); } gq = {-1};
static void gq_reset(void) { memset(&gq, 0, sizeof gq); gq.ok = -1; }   /* (the queries were the old GL's) */
static void gpu_poll(void)
{
    if (gq.ok < 0) {
        gq.ok = SDL_GL_ExtensionSupported("GL_EXT_disjoint_timer_query");
        if (gq.ok) {
            gq.gen = (void (*)(GLsizei, GLuint*))SDL_GL_GetProcAddress("glGenQueriesEXT");
            gq.begin = (void (*)(GLenum, GLuint))SDL_GL_GetProcAddress("glBeginQueryEXT");
            gq.end = (void (*)(GLenum))SDL_GL_GetProcAddress("glEndQueryEXT");
            gq.getuiv = (void (*)(GLuint, GLenum, GLuint*))SDL_GL_GetProcAddress("glGetQueryObjectuivEXT");
            gq.getui64v = (void (*)(GLuint, GLenum, uint64_t*))SDL_GL_GetProcAddress("glGetQueryObjectui64vEXT");
            gq.ok = gq.gen && gq.begin && gq.end && gq.getuiv && gq.getui64v;
            if (gq.ok) gq.gen(GPU_QUERIES, gq.q);
        }
        colo_log("dexmodel: the GPU's time %s\n", gq.ok ? "measured (EXT_disjoint_timer_query)" : "not measured: no EXT_disjoint_timer_query");
    }
    if (!gq.ok) return;
    for (int i = 0; i < GPU_QUERIES; i++) {
        if (!gq.busy[i]) continue;
        GLuint ready = 0;
        gq.getuiv(gq.q[i], 0x8867 /* GL_QUERY_RESULT_AVAILABLE_EXT */, &ready);
        if (!ready) continue;
        uint64_t ns = 0;
        gq.getui64v(gq.q[i], 0x8866 /* GL_QUERY_RESULT_EXT */, &ns);
        gq.busy[i] = 0;
        st.gpu += ns / 1e6; st.gpu_n++;
    }
}
static void gpu_begin(void)
{
    gq.open = -1;
    if (gq.ok != 1) return;
    for (int i = 0; i < GPU_QUERIES; i++) if (!gq.busy[i]) { gq.begin(0x88BF /* GL_TIME_ELAPSED_EXT */, gq.q[i]); gq.open = i; return; }
}
static void gpu_end(void)
{
    if (gq.open < 0) return;
    gq.end(0x88BF);
    gq.busy[gq.open] = 1;
    gq.open = -1;
}

/* a mesh's vertices moved by this frame's draw matrices (model-rig.js pose): positions and normals, interleaved */
static void skin(Mesh* s, const float* mats)
{
    const float* t = NULL;
    int last = -1;
    for (int v = 0; v < s->n; v++) {
        if (s->draw[v] != last) { last = s->draw[v]; t = mats + (size_t)last * 12; }   /* (runs of one matrix: loaded once) */
        const float x = s->pos[v * 3], y = s->pos[v * 3 + 1], z = s->pos[v * 3 + 2];
        float* o = s->moved + (size_t)v * 6;
        o[0] = t[0] * x + t[3] * y + t[6] * z + t[9];
        o[1] = t[1] * x + t[4] * y + t[7] * z + t[10];
        o[2] = t[2] * x + t[5] * y + t[8] * z + t[11];
        const float nx = s->nrm[v * 3], ny = s->nrm[v * 3 + 1], nz = s->nrm[v * 3 + 2];
        float a = t[0] * nx + t[3] * ny + t[6] * nz, b = t[1] * nx + t[4] * ny + t[7] * nz, c = t[2] * nx + t[5] * ny + t[8] * nz;
        const float l = sqrtf(a * a + b * b + c * c);
        if (l > 0) { a /= l; b /= l; c /= l; }
        o[3] = a; o[4] = b; o[5] = c;
    }
}

static int waiting;   /* actors the last render left out: their programs still compile */
int dexmodel_waiting(void) { return waiting; }

/* The actors into `target`, seen by `view` and `proj` (proj already upside down, as the texture's rows run): one depth
 * buffer for all of them, the solid meshes of every actor first, then the see-through ones. */
static int render(SDL_Renderer* ren, SDL_Texture* target, int w, int h, const M4* view, const M4* proj, const DexActor* actor, int n)
{
    if (!target || gl_ready != 1 || w <= 0 || h <= 0 || n <= 0 || n > 64) return 0;
    /* the actors whose programs are all done (lgfx build: the others are left out this frame, dexmodel_waiting) */
    unsigned char drawn[64];
    waiting = 0;
    for (int who = 0; who < n; who++) {
        drawn[who] = actor[who].m && dexmodel_ready(actor[who].m);
        waiting += actor[who].m && !drawn[who];
    }
    int models = 0;
    for (int who = 0; who < n; who++) models += actor[who].m != NULL;
    if (models && waiting == models) return 0;   /* (none to draw yet: the target is left as it was, the caller shows what it shows meanwhile) */
    Uint64 t0 = SDL_GetPerformanceCounter();
    SDL_RenderFlush(ren);   /* SDL's own drawing first */
    const Uint64 t1 = SDL_GetPerformanceCounter();
    st.flush += t1 - t0;
    st.renders++;
    const Uint64 skin_before = st.skin;
#if DX_LGFX
    /* ---- lgfx sets all of its state again at its next flush: nothing to read or put back. The attribute slots are the
     * vertex array's own (dx_vao keeps which are on). */
    enum { slots = DX_IN_UV + 8 };
    vao_bind();
#else
    /* ---- the state SDL keeps, as it is (read here, restored at the end: SDL's renderer assumes nobody else touched GL) */
    GLint fb, prog, ab, eab, unit, tex0, vp[4], sc[4], src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a, front;
    GLfloat clear[4];
    GLboolean blend = glIsEnabled(GL_BLEND), scissor = glIsEnabled(GL_SCISSOR_TEST), depth = glIsEnabled(GL_DEPTH_TEST), cull = glIsEnabled(GL_CULL_FACE);
    GLboolean dmask; glGetBooleanv(GL_DEPTH_WRITEMASK, &dmask);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb); glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &ab); glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &eab);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit); glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(GL_SCISSOR_BOX, sc);
    glGetIntegerv(GL_BLEND_SRC_RGB, &src_rgb); glGetIntegerv(GL_BLEND_DST_RGB, &dst_rgb); glGetIntegerv(GL_BLEND_SRC_ALPHA, &src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &dst_a); glGetIntegerv(GL_BLEND_EQUATION_RGB, &eq_rgb); glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &eq_a);
    glGetIntegerv(GL_FRONT_FACE, &front); glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    GLint units_bound[8];
    for (int u = 0; u < 8; u++) { glActiveTexture(GL_TEXTURE0 + u); glGetIntegerv(GL_TEXTURE_BINDING_2D, &units_bound[u]); }
    glActiveTexture(GL_TEXTURE0);
    tex0 = units_bound[0];
    /* every attribute slot the GL has, not only 8: a program with many uv sets takes locations past 8, and one left
     * enabled there (pointing into this file's buffers) made Mesa drop SDL's next draws (the title's cast vanished) */
    static GLint slots = 0;
    if (!slots) { glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &slots); if (slots > 32) slots = 32; if (slots < 8) slots = 8; }
    GLint attrib_on[32];
    for (int a = 0; a < slots; a++) glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &attrib_on[a]);

#endif
    /* ---- the framebuffer: the target texture's colour, a depth buffer of its own */
    float tw, th;
    int ok = 0;
    GLint target_id = 0;
    uint32_t on = DX_LGFX ? dx_vao_on : 0;   /* the attribute slots enabled */
#if DX_LGFX
    (void)tw; (void)th;
    target_id = (GLint)lgfx_GL_TextureName(target);
#else
    if (SDL_GL_BindTexture(target, &tw, &th) == 0) { glGetIntegerv(GL_TEXTURE_BINDING_2D, &target_id); SDL_GL_UnbindTexture(target); }
    glBindTexture(GL_TEXTURE_2D, (GLuint)tex0);
#endif
    if (target_id) {
        if (!fbo) glGenFramebuffers(1, &fbo);
        if (!depth_rb) glGenRenderbuffers(1, &depth_rb);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (fbo_w != w || fbo_h != h) {
            glBindRenderbuffer(GL_RENDERBUFFER, depth_rb);
            /* 24 bits where there are (a map's ground layers fought in 16: model/mapbg.c) */
            static int deep = -1;
            static int packed = -1;   /* (a stencil beside the depth: the shadows') */
            if (DX_LGFX) deep = packed = 1;   /* (3.3 core: DEPTH24_STENCIL8 is core) */
            if (deep < 0) deep = SDL_GL_ExtensionSupported("GL_OES_depth24");
            if (packed < 0) packed = SDL_GL_ExtensionSupported("GL_OES_packed_depth_stencil");
            glRenderbufferStorage(GL_RENDERBUFFER, packed ? 0x88F0 /* GL_DEPTH24_STENCIL8_OES */ : deep ? 0x81A6 /* GL_DEPTH_COMPONENT24_OES */ : GL_DEPTH_COMPONENT16, w, h);
            stencil = packed;
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
            fbo_w = w; fbo_h = h;
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)target_id, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_rb);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, stencil ? depth_rb : 0);
        ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!ok) { static int said; if (!said++) colo_log("dexmodel: the framebuffer isn't complete\n"); }
    }
    if (ok) {
        gpu_poll();
        gpu_begin();
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0, 0, 0, 0);
        CLEAR_DEPTH(1);
        glDepthMask(GL_TRUE);
        glClearStencil(0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | (stencil ? GL_STENCIL_BUFFER_BIT : 0));

        /* the lights, fixed in the room, in the camera's space (model-viewer.js SCENE_LIGHTS) */
        static const float AMB[3] = {0.8f, 0.8f, 0.82f};
        static const float DIRS[2][3] = {{-0.6f, 1.4f, 1.6f}, {0.7f, -0.5f, -1.2f}}, COLS[2][3] = {{0.78f, 0.78f, 0.76f}, {0.22f, 0.22f, 0.26f}};
        float ldir[6];
        for (int l = 0; l < 2; l++) {
            float d[3], len = sqrtf(DIRS[l][0] * DIRS[l][0] + DIRS[l][1] * DIRS[l][1] + DIRS[l][2] * DIRS[l][2]);
            for (int k = 0; k < 3; k++) d[k] = DIRS[l][k] / len;
            for (int r = 0; r < 3; r++) ldir[l * 3 + r] = view->m[0 * 4 + r] * d[0] + view->m[1 * 4 + r] * d[1] + view->m[2 * 4 + r] * d[2];
        }

        glFrontFace(GL_CW);   /* (upside down, the front faces turn the other way round) */
        glDisable(GL_BLEND);
        /* GL state as last set here, so a call that changes nothing isn't made (each draw used to set all of it: ~70
         * calls, 32 of them attribute switches, and every program's every uniform; Mesa's cost on the console is per
         * call and per change). -1: not known. */
        static unsigned long long serial;
        serial++;
        GLuint cur_prog = 0;
        int cull = -1, dtest = -1, dfunc = -1, dmask = -1, blending = 0, eq = -1, bf[4] = {-1, -1, -1, -1}, active = 0, cullface = 0;
        GLuint unit_tex[8];
#if DX_LGFX
        for (int u = 0; u < 8; u++) unit_tex[u] = (GLuint)-1;   /* (what lgfx left bound isn't known) */
#else
        for (int a = 0; a < slots; a++) if (attrib_on[a]) on |= 1u << a;
        for (int u = 0; u < 8; u++) unit_tex[u] = (GLuint)units_bound[u];
#endif
        for (int pass = 0; pass < 2; pass++) {  /* the solid meshes, then the see-through ones over them */
          for (int who = 0; who < n; who++) {
            DexModel* m = actor[who].m;
            if (!m || !drawn[who]) continue;
            const unsigned long long stamp = serial * 64 + (unsigned)who;   /* (n <= 64: mapbg.c's 39 at most) */
            M4 place;
            memcpy(place.m, actor[who].place, sizeof place.m);
            const M4 mv = m4_mul(*view, place);
            float nm[9];   /* the normal matrix: modelView's rotation (a placement's even scale taken out) */
            for (int c = 0; c < 3; c++) {
                const float* a = mv.m + c * 4;
                float len = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                if (!(len > 0) || fabsf(len - 1) < 1e-3f) len = 1;
                for (int r = 0; r < 3; r++) nm[c * 3 + r] = a[r] / len;
            }
            /* this frame: each vertex is moved by its draw matrix (model-rig.js pose) */
            const int frame = m->frames > 1 ? (int)fmod(actor[who].seconds * m->fps, m->frames) : 0;
            const float* mats = m->mats + (size_t)frame * m->draws * 12;
            for (int i = 0; i < m->nmesh; i++) {
                Mesh* s = &m->mesh[i];
                Program* p = &m->prog[s->program];
                if (!p->id || p->opaque != !pass || p->a_pos < 0) continue;
                if (!s->motion) s->motion = mesh_moves(m, s) ? 2 : 1;
                const int moved_now = s->at_frame < 0 || (s->motion == 2 && s->at_frame != frame);   /* (an animated map: only its moving parts) */
                if (moved_now) {
                    const Uint64 t0 = SDL_GetPerformanceCounter();
                    skin(s, mats);
                    st.skin += SDL_GetPerformanceCounter() - t0;
                    st.verts += s->n;
                }
                GlProg* o = &gl_progs[p->sp];   /* (what its GL program holds) */
                if (cur_prog != p->id) { glUseProgram(p->id); cur_prog = p->id; }
                if (o->frame_stamp != stamp) {   /* this actor's view, once a program */
                    glUniformMatrix4fv(p->mv, 1, GL_FALSE, mv.m);
                    glUniformMatrix4fv(p->proj, 1, GL_FALSE, proj->m);
                    glUniformMatrix3fv(p->nrm, 1, GL_FALSE, nm);
                    if (p->amb >= 0) glUniform3fv(p->amb, 1, AMB);
                    if (p->ldir >= 0) glUniform3fv(p->ldir, 2, ldir);
                    if (p->lcol >= 0) glUniform3fv(p->lcol, 2, &COLS[0][0]);
                    o->frame_stamp = stamp;
                }
                const int values = o->mat_model != m || o->mat_last != s->program || o->mat_stamp != stamp;   /* (another material's were set on it since) */
                int sampler = 0;
                for (int k = 0; k < p->nu; k++) {
                    Uniform* u = &p->u[k];
                    if (u->at < 0) continue;
                    if (u->kind == 3) {
                        const int t = (int)u->v[0];
                        const GLuint tex = t >= 0 && t < m->ntex ? m->tex[t] : 0;
                        if (sampler >= 8 || unit_tex[sampler] != tex) {
                            if (active != sampler) { glActiveTexture(GL_TEXTURE0 + sampler); active = sampler; }
                            glBindTexture(GL_TEXTURE_2D, tex);
                            if (sampler < 8) unit_tex[sampler] = tex;
                        }
                        if (values) glUniform1i(u->at, sampler);
                        sampler++;
                        continue;
                    }
                    if (!values) continue;
                    float v[4]; memcpy(v, u->v, sizeof v);
                    /* this frame's texture placement and alpha (model-viewer.js placeLayers, the alpha tracks) */
                    if (u->track >= 0 && u->kind == 2) memcpy(v, m->tt[u->track].xform + frame * 4, 16);
                    if (u->track >= 0 && u->kind == 0) v[0] = m->at[u->track].alpha[frame];
                    if (u->kind == 0) glUniform1f(u->at, v[0]);
                    else if (u->kind == 1) glUniform3fv(u->at, 1, v);
                    else glUniform4fv(u->at, 1, v);
                }
                o->mat_model = m; o->mat_last = s->program; o->mat_stamp = stamp;
                /* how it lands (hsd-material.js createMaterial) */
                const int want_cull = !p->double_sided;
                if (cull != want_cull) { if (want_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE); cull = want_cull; }
                if (want_cull && !cullface) { glCullFace(GL_BACK); cullface = 1; }
                if (dtest != (p->depth_test != 0)) { if (p->depth_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST); dtest = p->depth_test != 0; }
                if (p->depth_test && dfunc != (p->depth_func & 7)) { glDepthFunc(GL_NEVER + (p->depth_func & 7)); dfunc = p->depth_func & 7; }
                if (dmask != (p->depth_write != 0)) { glDepthMask(p->depth_write ? GL_TRUE : GL_FALSE); dmask = p->depth_write != 0; }
                if (p->blend) {
                    if (!blending) { glEnable(GL_BLEND); blending = 1; }
                    const int e = p->blend == 2 ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD;
                    if (eq != e) { glBlendEquationSeparate((GLenum)e, (GLenum)e); eq = e; }
                    const int f[4] = {(int)factor(p->src), (int)factor(p->dst), (int)factor(p->src_a), (int)factor(p->dst_a)};
                    if (memcmp(f, bf, sizeof f)) { glBlendFuncSeparate((GLenum)f[0], (GLenum)f[1], (GLenum)f[2], (GLenum)f[3]); memcpy(bf, f, sizeof f); }
                } else if (blending) { glDisable(GL_BLEND); blending = 0; }
                /* the vertices: only the slots that change are switched */
                uint32_t want = 1u << p->a_pos;
                if (p->a_nrm >= 0) want |= 1u << p->a_nrm;
                for (int k = 0; k < s->nuv; k++) if (s->uvsrc[k] < 8 && p->a_uv[s->uvsrc[k]] >= 0) want |= 1u << p->a_uv[s->uvsrc[k]];
                if (s->color && p->a_col >= 0) want |= 1u << p->a_col;
                for (uint32_t d = want ^ on; d; d &= d - 1) {
                    const int a = __builtin_ctz(d);
                    if (want >> a & 1) glEnableVertexAttribArray((GLuint)a); else glDisableVertexAttribArray((GLuint)a);
                }
                on = want;
                glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
                if (moved_now) { glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)s->n * 24), s->moved, GL_DYNAMIC_DRAW); s->at_frame = frame; }
                glVertexAttribPointer(p->a_pos, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
                if (p->a_nrm >= 0) glVertexAttribPointer(p->a_nrm, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
                glBindBuffer(GL_ARRAY_BUFFER, s->vbo_static);
                const size_t uvb = (size_t)s->n * 8;
                for (int k = 0; k < s->nuv; k++) {
                    const int src = s->uvsrc[k];
                    if (src < 8 && p->a_uv[src] >= 0) glVertexAttribPointer(p->a_uv[src], 2, GL_FLOAT, GL_FALSE, 0, (void*)(uvb * k));
                }
                if (s->color && p->a_col >= 0) glVertexAttribPointer(p->a_col, 4, GL_FLOAT, GL_FALSE, 0, (void*)(uvb * s->nuv));
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
                glDrawElements(GL_TRIANGLES, s->nidx, s->wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (void*)0);
                st.draws++;
            }
          }
        }
        glActiveTexture(GL_TEXTURE0);
        const Uint64 t2 = SDL_GetPerformanceCounter();
        if (stencil) draw_shadows(view, proj, actor, n, slots, drawn, &on);   /* (last: a map lays see-through ground over its own) */
        gpu_end();
        t0 = SDL_GetPerformanceCounter();
        st.shadow += t0 - t2;
        st.draw += (t2 - t1) - (st.skin - skin_before);
    } else t0 = SDL_GetPerformanceCounter();
    shadow_floor = NULL;

#if DX_LGFX
    dx_vao_on = on;
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);   /* (lgfx binds its own at the flush) */
#else
    /* ---- SDL's state, back as it was */
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fb);
    glUseProgram((GLuint)prog);
    for (int a = 0; a < slots; a++) { if (attrib_on[a]) glEnableVertexAttribArray(a); else glDisableVertexAttribArray(a); }
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)ab); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)eab);
    for (int u = 7; u >= 0; u--) { glActiveTexture(GL_TEXTURE0 + u); glBindTexture(GL_TEXTURE_2D, (GLuint)units_bound[u]); }
    glActiveTexture((GLenum)unit);
    glViewport(vp[0], vp[1], vp[2], vp[3]); glScissor(sc[0], sc[1], sc[2], sc[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    glDepthMask(dmask);
    glBlendFuncSeparate((GLenum)src_rgb, (GLenum)dst_rgb, (GLenum)src_a, (GLenum)dst_a);
    glBlendEquationSeparate((GLenum)eq_rgb, (GLenum)eq_a);
    glFrontFace((GLenum)front);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
#endif
    st.draw += SDL_GetPerformanceCounter() - t0;   /* (the state put back: the draw's) */
    return ok;
}

static float turned_back(const DexModel* m, float yaw)
{
    if (!m->fitted) return 1;
    const float at = fmodf(fmodf(yaw, 2 * (float)M_PI) + 2 * (float)M_PI, 2 * (float)M_PI) * 8 / (float)M_PI;
    const int i = (int)at % 16;
    return m->back[i] + (m->back[(i + 1) % 16] - m->back[i]) * (at - (int)at);
}

int dexmodel_draw(SDL_Renderer* ren, DexModel* m, SDL_Texture* target, int w, int h, float yaw, float pitch, float zoom, double seconds)
{
    if (!m || w <= 0 || h <= 0) return 0;
    /* ---- the view (model-viewer.js place): the camera above and in front, the Pokémon turned on its turntable
     * about its own middle; the texture's rows run top down, so the picture is drawn upside down */
    const float fov = 30.0f * (float)M_PI / 180.0f, aspect = (float)w / h, half = fov / 2;
    const float home = m->radius / tanf(fminf(half, atanf(tanf(half) * aspect))) * 1.3f, dist = home * zoom * turned_back(m, yaw);
    const float near_ = home / 50, far_ = home * 12;
    M4 model = m4_identity();
    {   /* turntable: rotation about Y by yaw, times the move of its middle to the origin */
        M4 ry = m4_identity(), t = m4_identity();
        ry.m[0] = cosf(yaw); ry.m[2] = -sinf(yaw); ry.m[8] = sinf(yaw); ry.m[10] = cosf(yaw);
        t.m[12] = -m->center[0]; t.m[13] = -m->center[1]; t.m[14] = -m->center[2];
        model = m4_mul(ry, t);
    }
    M4 view = m4_identity();
    {   /* lookAt from (0, sin p, cos p) * dist to the origin: the camera turned down by pitch, moved back */
        const float c = cosf(pitch), s = sinf(pitch);
        M4 rx = m4_identity();
        rx.m[5] = c; rx.m[6] = s; rx.m[9] = -s; rx.m[10] = c;   /* rotation about X by +pitch: the inverse of the camera's turn down */
        M4 back = m4_identity(); back.m[14] = -dist;
        view = m4_mul(back, rx);
    }
    M4 proj = {{0}};
    {
        const float f = 1.0f / tanf(half);
        proj.m[0] = f / aspect; proj.m[5] = -f;   /* (upside down) */
        proj.m[10] = (far_ + near_) / (near_ - far_); proj.m[11] = -1; proj.m[14] = 2 * far_ * near_ / (near_ - far_);
    }
    DexActor one = {m, {0}, seconds};
    memcpy(one.place, model.m, sizeof one.place);
    return render(ren, target, w, h, &view, &proj, &one, 1);
}

int dexmodel_draw_scene(SDL_Renderer* ren, SDL_Texture* target, int w, int h, const float view[16], const float proj[16], const DexActor* actor, int n)
{
    M4 v, p;
    memcpy(v.m, view, sizeof v.m);
    memcpy(p.m, proj, sizeof p.m);
    for (int c = 0; c < 4; c++) p.m[c * 4 + 1] = -p.m[c * 4 + 1];   /* (upside down) */
    return render(ren, target, w, h, &v, &p, actor, n);
}

int dexmodel_frames(const DexModel* m) { return m ? m->frames : 0; }

/* The larger side (of the view's height: width or height) of what dexmodel_draw would cover at this yaw and zoom 1. */
static float shown_side(const DexModel* m, float aspect, float yaw)
{
    const float half = 15.0f * (float)M_PI / 180.0f, f = 1 / tanf(half);
    const float dist = m->radius / tanf(fminf(half, atanf(tanf(half) * aspect))) * 1.3f;
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(DEXMODEL_PITCH), sp = sinf(DEXMODEL_PITCH);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < m->nmesh; i++) {
        const Mesh* s = &m->mesh[i];
        if (!s->pos || !s->draw || m->prog[s->program].a_pos < 0) continue;
        for (int v = 0; v < s->n; v++) {
            if (s->draw[v] >= m->draws) continue;
            const float* t = m->mats + (size_t)s->draw[v] * 12, * q = s->pos + v * 3;
            float p[3];
            for (int k = 0; k < 3; k++) p[k] = t[k] * q[0] + t[3 + k] * q[1] + t[6 + k] * q[2] + t[9 + k] - m->center[k];
            const float x = cy * p[0] + sy * p[2], z = -sy * p[0] + cy * p[2];   /* the turntable, then the look from above */
            const float yv = cp * p[1] - sp * z, zv = sp * p[1] + cp * z - dist;
            const float d = fmaxf(-zv, dist / 8), px_ = f * x / d / 2, py_ = f * yv / d / 2;
            x0 = fminf(x0, px_); x1 = fmaxf(x1, px_); y0 = fminf(y0, py_); y1 = fmaxf(y1, py_);
        }
    }
    return x1 >= x0 ? fmaxf(x1 - x0, y1 - y0) : 0;
}

void dexmodel_fit(DexModel* m, float aspect, float share)
{
    float lo[3], hi[3];
    dexmodel_bounds(m, lo, hi);
    if (!m || !(hi[0] >= lo[0]) || !(hi[1] >= lo[1]) || aspect <= 0 || share <= 0) return;
    for (int k = 0; k < 3; k++) m->center[k] = (lo[k] + hi[k]) / 2;
    m->radius = fmaxf(hypotf(hi[0] - lo[0], hi[2] - lo[2]) / 2, (hi[1] - lo[1]) / 2) + 1e-3f;
    for (int pass = 0; pass < 6; pass++) {   /* as it first stands: its larger side is `share` of 0.78 of the view */
        const float k = shown_side(m, aspect, DEXMODEL_YAW) / (0.78f * share);
        if (!(k > 0)) return;
        m->radius *= k;
    }
    for (int i = 0; i < 16; i++)   /* turned, a long body would leave the view: then it is seen from further off */
        m->back[i] = fmaxf(1, shown_side(m, aspect, i * (float)M_PI / 8) / 0.97f);
    m->fitted = 1;
}

static void bounds_at(const DexModel* m, int frame, float lo[3], float hi[3]);
void dexmodel_hide(DexModel* m, int mesh) { if (m && mesh >= 0 && mesh < m->nmesh) m->mesh[mesh].nidx = 0; }
void dexmodel_bounds(const DexModel* m, float lo[3], float hi[3])
{
    for (int k = 0; k < 3; k++) { lo[k] = INFINITY; hi[k] = -INFINITY; }
    if (m && m->mats && m->draws > 0) bounds_at(m, 0, lo, hi);
}
/* the same over the whole animation (eight poses of it): how far it reaches while it moves */
void dexmodel_reach(const DexModel* m, float lo[3], float hi[3])
{
    dexmodel_bounds(m, lo, hi);
    if (!m || !m->mats || m->draws <= 0) return;
    for (int i = 1; i < 8; i++) if (m->frames * i / 8 > 0) bounds_at(m, m->frames * i / 8, lo, hi);
}
static void bounds_at(const DexModel* m, int frame, float lo[3], float hi[3])
{
    for (int i = 0; i < m->nmesh; i++) {
        const Mesh* s = &m->mesh[i];
        if (!s->pos || !s->draw || m->prog[s->program].a_pos < 0) continue;
        for (int v = 0; v < s->n; v++) {
            if (s->draw[v] >= m->draws) continue;
            const float* t = m->mats + ((size_t)frame * m->draws + s->draw[v]) * 12, * q = s->pos + v * 3;
            for (int k = 0; k < 3; k++) {
                const float c = t[k] * q[0] + t[3 + k] * q[1] + t[6 + k] * q[2] + t[9 + k];
                if (c < lo[k]) lo[k] = c;
                if (c > hi[k]) hi[k] = c;
            }
        }
    }
}

/* the first pose's vertex v of mesh s, where it is drawn */
static void posed(const DexModel* m, const Mesh* s, unsigned v, float* o)
{
    const float* t = m->mats + (size_t)s->draw[v] * 12, * q = s->pos + (size_t)v * 3;
    for (int k = 0; k < 3; k++) o[k] = t[k] * q[0] + t[3 + k] * q[1] + t[6 + k] * q[2] + t[9 + k];
}
int dexmodel_ground(const DexModel* m, float x, float z, float below, float* y)
{
    int found = 0;
    if (!m || !m->mats || m->draws <= 0) return 0;
    for (int i = 0; i < m->nmesh; i++) {
        const Mesh* s = &m->mesh[i];
        if (!s->pos || !s->draw || !s->idx || m->prog[s->program].a_pos < 0 || !m->prog[s->program].opaque) continue;
        for (int t = 0; t + 2 < s->nidx; t += 3) {
            unsigned k[3];
            for (int c = 0; c < 3; c++) k[c] = s->wide ? ((const unsigned*)s->idx)[t + c] : ((const unsigned short*)s->idx)[t + c];
            if (k[0] >= (unsigned)s->n || k[1] >= (unsigned)s->n || k[2] >= (unsigned)s->n) continue;
            if (s->draw[k[0]] >= m->draws || s->draw[k[1]] >= m->draws || s->draw[k[2]] >= m->draws) continue;
            float a[3], b[3], c[3];
            posed(m, s, k[0], a); posed(m, s, k[1], b); posed(m, s, k[2], c);
            const float d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
            if (fabsf(d) < 1e-6f) continue;   /* (a wall, seen from above) */
            const float u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d;
            const float w = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
            if (u < 0 || w < 0 || u + w > 1) continue;
            const float h = u * a[1] + w * b[1] + (1 - u - w) * c[1];
            if (h <= below && (!found || h > *y)) { *y = h; found = 1; }
        }
    }
    return found;
}
