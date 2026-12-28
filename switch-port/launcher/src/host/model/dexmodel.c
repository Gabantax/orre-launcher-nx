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
#include "dexpose.h"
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
    X(void, PolygonOffset, (GLfloat, GLfloat)) X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) GL_FUNCS_OF_BUILD(X)
#if DX_LGFX   /* (3.3 core: a vertex array object to draw from, a named fragment output; glClearDepthf is 4.1) */
#define GL_FUNCS_OF_BUILD(X) \
    X(void, ClearDepth, (double)) X(void, GenVertexArrays, (GLsizei, GLuint*)) X(void, BindVertexArray, (GLuint)) \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint*)) X(void, BindFragDataLocation, (GLuint, GLuint, const GLchar*)) \
    X(void*, MapBufferRange, (GLenum, GLintptr, GLsizeiptr, GLbitfield)) X(GLboolean, UnmapBuffer, (GLenum)) \
    X(void*, FenceSync, (GLenum, GLbitfield)) X(GLenum, ClientWaitSync, (void*, GLbitfield, uint64_t)) X(void, DeleteSync, (void*))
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
    int zpre;     /* drawn in the depth pre-pass too (COLO_DX_ZPREPASS): solid, depth test LEQUAL, depth written, no discard */
    int zbad;     /* solid with a depth test other than LESS / LEQUAL: no pre-pass while its model is drawn (render) */
} Program;
#define DX_RING 4   /* (send_moved: the buffers a moving mesh turns through, the model's ring) */
typedef struct {
    int program, n, nidx, wide, color, nuv, uvsrc[8];
    float *pos, *nrm, *uv[8], *col;
    unsigned short* draw;
    void* idx;
    GLuint vbo_dyn, vbo_static, ibo;
    float* moved;   /* this frame's positions and normals, interleaved */
    int motion;      /* 0 not looked at yet, 1 the same in every frame, 2 moves */
    int at_frame;   /* the frame vbo_dyn holds (-1: none yet): a still model (a map, model/mapbg.c) is moved and sent once */
    int moved_at;   /* the frame `moved` holds (-1: none yet); ahead of at_frame while the mesh is culled (not sent) */
    float lo[3], hi[3];   /* `moved`'s box (in the model's space), for the culling */
    GLuint own;     /* (not lgfx) its own buffer of moved vertices */
    size_t off_own;   /* (lgfx) where its first vertices sit in the model's dyn_buf */
    size_t off_st, off_idx, off_dyn, dyn_at;   /* where it sits in the model's buffers (pack_make, ring_make); dyn_at: in vbo_dyn */
    int warm;       /* drawn once (or found with nothing to draw): its first draw's work is done (dexmodel_warm) */
} Mesh;
typedef struct { int nprog, *prog, layer; float* xform; } TexTrack;
typedef struct { int nprog, *prog; float* alpha; } AlphaTrack;
struct DexModel {
    float center[3], radius;
    int fitted; float back[16];   /* dexmodel_fit: how much further off at 16 turns */
    int fit_pass;                 /* (dexmodel_fit_step: the passes done, of 23) */
    GLuint* tex; int ntex;
    struct TexSrc { const void* px; int w, h, ws, wt, mip, sharp, same; }* tsrc; int tup;   /* (dexmodel_defer_meshes: the pictures to send, tup sent) */
    Program* prog; int nprog;
    Mesh* mesh; int nmesh;
    int draws, frames; float fps; float* mats;
    float* pose_mats; int pose_key;   /* (dexpose.h: the blended draw matrices of pose_key, made once a render) */
    TexTrack* tt; int ntt;
    AlphaTrack* at; int nat;
    unsigned char* data;   /* the payload, which the arrays above point into */
    int ready;             /* every program of it is done (compiled or not): it can be drawn (dexmodel_ready) */
    int up;                /* its meshes' buffers made, of nmesh (dexmodel_defer_meshes: the rest by dexmodel_upload) */
    int zbad;              /* one of its programs is zbad */
    int cold;              /* meshes not warm yet (dexmodel_warm) */
    GLuint st_buf, idx_buf;   /* every mesh's still vertex data and indexes, one buffer each (pack_make; 0 not yet) */
    GLuint dyn_buf;           /* lgfx: every mesh's first moved vertices, one buffer (pack_make) */
    GLuint ring[DX_RING]; int ring_made, ring_slot, ring_free; unsigned ring_render;   /* lgfx: the moving meshes' later ones (ring_make) */
    void* ring_sync[DX_RING];    /* (a fence after each ring buffer's last render: send_moved writes it straight only once passed) */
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
    /* the depth pre-pass's twin (gp_zprog): this vertex shader with a fragment shader that writes nothing. zstate: 1 linked,
     * -1 it can't be, 0 not asked for or still compiling */
    GLuint zid; int zstate; GLint z_mv, z_proj; GLuint zsh[2]; unsigned long long z_stamp;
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
/* why: gldk links on its own compile thread (KHR_parallel_shader_compile): a program given back while its compile still
 * runs went away under that thread, and the launcher's exit after Play hung (HW 2026-12-22: the last line was "programs
 * of models not freed outlive the GL", then nothing; the renderer's teardown joins that thread). A program is deleted
 * only once its compile is over: waited for here, 2 s at most (a compile is 100-350 ms). */
static void prog_settle(GLuint id)
{
#if DX_LGFX
    if (!id || gl_parallel != 1) return;
    for (int t = 0; t < 2000; t++) {
        GLint done = 0; glGetProgramiv(id, 0x91B1 /* GL_COMPLETION_STATUS_KHR */, &done);
        if (done) return;
        SDL_Delay(1);
    }
    colo_log("dexmodel: a program still compiling after 2 s is deleted\n");
#else
    (void)id;
#endif
}
static void gp_delete(GlProg* g)
{
    prog_settle(g->id); prog_settle(g->zid);
    glDeleteProgram(g->id);
    for (int k = 0; k < 2; k++) if (g->sh[k]) glDeleteShader(g->sh[k]);
    if (g->zid) glDeleteProgram(g->zid);
    for (int k = 0; k < 2; k++) if (g->zsh[k]) glDeleteShader(g->zsh[k]);
}
static void gp_release(int i)
{
    if (i < 0 || i >= gl_nprogs || gl_progs[i].refs <= 0) return;
    if (--gl_progs[i].refs) return;
    if (gl_ready == 1) {
        gp_delete(&gl_progs[i]);
    }
    free(gl_progs[i].vs); free(gl_progs[i].fs);
    memset(&gl_progs[i], 0, sizeof gl_progs[i]);
}
#if DX_LGFX
/* why: the title's solid pass is fill-bound on the console (2026-12-22 A/B: 4.3 ms at 1920x1080, 2.2 at 1280x720), and its
 * meshes come in the file's order, the ground before what stands on it, so every hidden pixel of the ground is shaded too
 * (three textures, trilinear, 8x anisotropic). COLO_DX_ZPREPASS=1: the solid meshes that can (Program.zpre) are drawn once
 * before the solid pass with colour writes off and a fragment shader that writes nothing, leaving the nearest depth; the
 * solid pass then shades a hidden pixel no more (its depth test LEQUAL fails there).
 * The same picture to the bit: every solid fragment overwrites its pixel whole (no blending in that pass), so the pixel ends
 * with the last fragment that passed. The pre-pass only adds fragments that are themselves drawn later in the solid pass at
 * the same depth, a mesh's own LEQUAL test then passes at its own depth, and a fragment it makes fail lies behind one that
 * passes after it, which overwrites it anyway (a LESS fragment at exactly that depth: drawn first it is overwritten by the
 * LEQUAL one, drawn after it fails, as before). So it holds only while every depth-tested solid mesh tests LESS or LEQUAL
 * (render() checks Program.zbad) and the pre-pass's depth is the solid pass's own: the twin keeps the program's vertex
 * shader text and every declaration of its fragment shader (gldk puts all of a program's loose uniforms in one block in
 * each stage, so the vertex stage's text, its cache key and code are the same; only main's body differs).
 * Console A/B 2026-12-22 (title idle, run E): GPU 4.82 -> 4.37 ms a frame (pre-pass 0.83 + solid 2.86 against solid 4.23),
 * the CPU 2.15 -> 2.70 ms for ~125 more draws: on by default. Only meshes whose box covers at least zprepass_share() of
 * the screen go into it (box_share; COLO_DX_ZPREPASS_SHARE in percent, default 1): the small ones hide little and cost a
 * draw each; any subset keeps the picture. COLO_DX_ZPREPASS=0: off. */
/* why: the motion between its baked frames (dexpose.h), so the menus' and the Pokédex's Pokémon move at 60 fps, not 30
 * (2026-12-23). dexmodel_lerp: the caller's choice for the next renders (mapbg behind a menu page: 0, the motion's own 30
 * fps, its skinning on every second frame only); COLO_DX_LERP=0 turns it off for all. */
int dexmodel_lerp = 1;
static int lerp_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("COLO_DX_LERP");
        on = !(e && e[0] == '0');
        colo_log("dexmodel: motion between its frames %s (COLO_DX_LERP)\n", on ? "on (60 fps)" : "off (the motion's own fps)");
    }
    return on && dexmodel_lerp;
}
static int zprepass_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("COLO_DX_ZPREPASS");
        on = !(e && e[0] == '0');
        colo_log("dexmodel: depth pre-pass %s (COLO_DX_ZPREPASS)\n", on ? "on" : "off");
    }
    return on;
}
static float zprepass_share(void)
{
    static float v = -1;
    if (v < 0) {
        const char* e = getenv("COLO_DX_ZPREPASS_SHARE");
        v = e && *e ? (float)atof(e) : 1.0f;
        if (!(v >= 0)) v = 0;
        colo_log("dexmodel: depth pre-pass for meshes covering %.1f %% of the screen and more (COLO_DX_ZPREPASS_SHARE)\n", v);
        v /= 100;
    }
    return v;
}
/* 1 once the entry's twin can draw; asked for (compiled without waiting) at the first call */
static int gp_zprog(GlProg* g)
{
    if (g->zstate) return g->zstate > 0;
    char why[600] = "";
    if (!g->zid) {
        const char* body = strstr(g->fs, "void main() {");
        char* fs = body ? malloc((size_t)(body - g->fs) + 64) : NULL;
        if (!fs) { g->zstate = -1; return 0; }
        memcpy(fs, g->fs, (size_t)(body - g->fs));
        strcpy(fs + (body - g->fs), "void main() {\n  gl_FragColor = vec4(0.0);\n}");
        unsigned inputs;
        g->zid = program_make(VERTEX_PREFIX, g->vs, FRAGMENT_PREFIX, fs, &inputs, g->zsh, why, sizeof why);
        free(fs);
        if (!g->zid) { colo_log("dexmodel: no depth pre-pass program: %s\n", why); g->zstate = -1; return 0; }
    }
    const int done = program_done(g->zid, g->zsh, why, sizeof why);
    if (!done) return 0;
    if (done < 0) { colo_log("dexmodel: no depth pre-pass program: %s\n", why); glDeleteProgram(g->zid); g->zid = 0; g->zstate = -1; return 0; }
    g->z_mv = glGetUniformLocation(g->zid, "modelViewMatrix"); g->z_proj = glGetUniformLocation(g->zid, "projectionMatrix");
    g->zstate = 1;
    return 1;
}
#endif
#if !DX_LGFX
static float zprepass_share(void) { return 0; }   /* (no pre-pass in the SDL builds: render's pass -1 never runs) */
#endif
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
    if (m->up < m->nmesh || m->tup < m->ntex) return 0;   /* (buffers or pictures still to be made: dexmodel_upload) */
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
            if (s->own) glDeleteBuffers(1, &s->own);
        }
        GLuint b[3] = {m->st_buf, m->idx_buf, m->dyn_buf};
        glDeleteBuffers(3, b);
        if (m->ring[0]) glDeleteBuffers(DX_RING, m->ring);
#if DX_LGFX
        for (int k = 0; k < DX_RING; k++) if (m->ring_sync[k]) glDeleteSync(m->ring_sync[k]);
#endif
    }
    for (int i = 0; i < m->nprog; i++) { for (int k = 0; k < m->prog[i].nu; k++) free(m->prog[i].u[k].name); free(m->prog[i].u); }
    for (int i = 0; i < m->nmesh; i++) free(m->mesh[i].moved);
    for (int i = 0; i < m->ntt; i++) free(m->tt[i].prog);
    for (int i = 0; i < m->nat; i++) free(m->at[i].prog);
    free(m->tex); free(m->tsrc); free(m->prog); free(m->mesh); free(m->tt); free(m->at); free(m->data); free(m->pose_mats);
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

/* why: XD's title spends ~3.0 ms of its 8 ms GPU frame in the see-through pass (console 2026-12-22, run G: 320 draws), every
 * one of its blended materials SRC_ALPHA / ONE_MINUS_SRC_ALPHA without depth writes: map part 0's layers whose boxes reach
 * the whole screen, ~45 small cards of part 6, a few larger ones (PC test, a per-draw log since removed). A blended material shades
 * and blends every pixel it covers, also those its texture leaves fully clear. Where a fragment of alpha 0 can't change the
 * target it is left out: blending adds (no reverse subtract), the source factor is 0 at alpha 0 (ZERO, SRC_ALPHA) and the
 * destination's 1 (ONE, ONE_MINUS_SRC_ALPHA), for colour and alpha alike, and the material writes no depth. Then the
 * picture is the same to the bit (src * 0 + dst * 1 = dst; PC test 42/42 pictures equal). Exactly 0 only. On Colosseum's
 * title it gained nothing (see-through 0.19 ms there, A/B 5.66 / 5.67 ms), so it is an A/B for XD's: COLO_DX_ALPHA0=1 on,
 * off by default. Takes fs (malloc'd) and gives the text to use. */
static char* alpha0_discard(const Program* p, char* fs)
{
    static int on = -1;
    if (on < 0) { const char* e = getenv("COLO_DX_ALPHA0"); on = e && e[0] == '1'; colo_log("dexmodel: alpha-0 fragments of blended materials %s (COLO_DX_ALPHA0)\n", on ? "left out" : "drawn"); }
    if (!on || !fs || p->blend != 1 || p->depth_write) return fs;
    const int s0 = p->src == 0 || p->src == 4, d1 = p->dst == 1 || p->dst == 5, sa0 = p->src_a == 0 || p->src_a == 4, da1 = p->dst_a == 1 || p->dst_a == 5;
    if (!(s0 && d1 && sa0 && da1)) return fs;
    char* end = strrchr(fs, '}');   /* (main is the shader's last function: dexhsd.c writes it so, glsl330 checks it) */
    if (!end) return fs;
    static const char ADD[] = "  if (gl_FragColor.a == 0.0) discard;\n";
    const size_t at = (size_t)(end - fs), n = strlen(fs);
    char* o = malloc(n + sizeof ADD);
    if (!o) return fs;
    memcpy(o, fs, at); memcpy(o + at, ADD, sizeof ADD - 1); memcpy(o + at + sizeof ADD - 1, fs + at, n - at + 1);
    free(fs);
    return o;
}
static DexLoadStats load_stats;
void dexmodel_load_stats(DexLoadStats* out) { *out = load_stats; }
static double ms_since(Uint64 from) { return (double)(SDL_GetPerformanceCounter() - from) * 1000.0 / (double)SDL_GetPerformanceFrequency(); }
static int is_pow2(int v) { return v > 0 && !(v & (v - 1)); }

/* A mesh's buffers: the moved positions and normals (vbo_dyn), the uv sets and colours, which don't move (one buffer, one
 * after another), the indices. On deko3d (gldk) each buffer is a memory block of its own: ~0.3 ms each on the console,
 * the HQ Lab's 330 meshes 307 ms in one frame, hence dexmodel_defer_meshes / dexmodel_upload. */
/* why: each mesh had three buffers of its own, and a moving one three more (send_moved's ring): under gldk every buffer is
 * a memory block of its own (dkMemBlockCreate in, dkMemBlockDestroy out: kernel calls each). A large Pokémon was hundreds
 * of them: its upload took seconds of frames, and the frees of the one before stood 48-2005 ms in single frames
 * (console 2026-12-23, run17; no GPU wait over 50 ms logged). Now the model's still data and indexes are one buffer each
 * (pack_make, at offsets), the moving meshes share DX_RING more (ring_make). The model is not drawn before every mesh is
 * in (dexmodel_ready), so these are written while the GPU reads none.
 * why (2026-12-23, console, build 1b5b8b4c): a mesh still kept a buffer of its own for its moved vertices, so a model
 * was still a memory block a mesh: its upload went 12-27 frames at 5 ms each (shown 270-590 ms after asked) and the
 * frees of the model before stood 21-60 ms in one frame ("gldk: 228 deferred frees took 48 ms"). On lgfx those are one
 * buffer too now (dyn_buf, a mesh at off_own): a model is 3 buffers and the ring's, whatever its meshes. */
static size_t st_bytes(const Mesh* s) { return ((size_t)s->n * 8 * s->nuv + (s->color ? (size_t)s->n * 16 : 0) + 4 + 15) & ~(size_t)15; }
static size_t idx_bytes(const Mesh* s) { return ((size_t)s->nidx * (s->wide ? 4 : 2) + 15) & ~(size_t)15; }
static void pack_make(DexModel* m)
{
    if (m->st_buf) return;
    size_t st = 0, ix = 0;
    for (int i = 0; i < m->nmesh; i++) { m->mesh[i].off_st = st; m->mesh[i].off_idx = ix; st += st_bytes(&m->mesh[i]); ix += idx_bytes(&m->mesh[i]); }
    GLuint b[2]; glGenBuffers(2, b);
    m->st_buf = b[0]; m->idx_buf = b[1];
#if DX_LGFX
    size_t own = 0;
    for (int i = 0; i < m->nmesh; i++) { m->mesh[i].off_own = own; own += ((size_t)m->mesh[i].n * 24 + 15) & ~(size_t)15; }
    glGenBuffers(1, &m->dyn_buf);
    glBindBuffer(GL_ARRAY_BUFFER, m->dyn_buf);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(own ? own : 16), NULL, GL_DYNAMIC_DRAW);
#endif
    glBindBuffer(GL_ARRAY_BUFFER, m->st_buf);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(st ? st : 16), NULL, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->idx_buf);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ix ? ix : 16), NULL, GL_STATIC_DRAW);
}
static void mesh_upload(DexModel* m, Mesh* s)
{
    pack_make(m);
#if DX_LGFX
    s->vbo_dyn = m->dyn_buf; s->dyn_at = s->off_own;
#else
    glGenBuffers(1, &s->own);
    s->vbo_dyn = s->own; s->dyn_at = 0;
#endif
    s->vbo_static = m->st_buf; s->ibo = m->idx_buf;
    const size_t uvb = (size_t)s->n * 2 * 4, colb = s->color ? (size_t)s->n * 16 : 0;
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo_static);
    for (int k = 0; k < s->nuv; k++) glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)(s->off_st + uvb * k), (GLsizeiptr)uvb, s->uv[k]);
    if (colb) glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)(s->off_st + uvb * s->nuv), (GLsizeiptr)colb, s->col);
#if !DX_LGFX
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)s->n * 24), NULL, GL_DYNAMIC_DRAW);
#endif
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)s->off_idx, (GLsizeiptr)((size_t)s->nidx * (s->wide ? 4 : 2)), s->idx);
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
/* sends picture i of m (m->tsrc), or names it as the picture it repeats */
static void tex_upload(DexModel* m, int i)
{
    const struct TexSrc* t = &m->tsrc[i];
    if (!t->px) return;
    if (t->same >= 0) { glDeleteTextures(1, &m->tex[i]); m->tex[i] = m->tex[t->same]; return; }
    GLint was_unit = GL_TEXTURE0, was_tex0 = 0;   /* (SDL's state, put back below; lgfx sets its own again at each flush) */
    if (!DX_LGFX) glGetIntegerv(GL_ACTIVE_TEXTURE, &was_unit);
    glActiveTexture(GL_TEXTURE0);
    if (!DX_LGFX) glGetIntegerv(GL_TEXTURE_BINDING_2D, &was_tex0);
    const int pot = is_pow2(t->w) && is_pow2(t->h);   /* (OpenGL ES 2 repeats and mipmaps only those) */
    static const GLint WRAP[3] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT};
    glBindTexture(GL_TEXTURE_2D, m->tex[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t->w, t->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, t->px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, pot && t->ws < 3 ? WRAP[t->ws] : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, pot && t->wt < 3 ? WRAP[t->wt] : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if ((t->mip || t->sharp) && pot) {
        glGenerateMipmap(GL_TEXTURE_2D); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        if (t->sharp && SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic"))
            glTexParameteri(GL_TEXTURE_2D, 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */, 8);
    }
    else glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, (GLuint)was_tex0);
    glActiveTexture((GLenum)was_unit);
}
static int mesh_moves(const DexModel* m, const Mesh* s);
/* why (lgfx build): send_moved turns a moving mesh through DX_RING buffers (its own, then the model's ring: one per slot,
 * every moving mesh at its offset), made once its motion is known: with dexmodel_upload's last mesh piece, or at the first
 * second send of one when the meshes were sent at the load (before the motion was read). Made at a draw they stood
 * 895 ms in one frame (console 2026-12-23), one set a mesh. */
static void ring_make(DexModel* m)
{
#if DX_LGFX
    if (m->ring_made) return;
    m->ring_made = 1;
    size_t dyn = 0;
    for (int i = 0; i < m->nmesh; i++) {
        Mesh* s = &m->mesh[i];
        if (!s->motion) s->motion = mesh_moves(m, s) ? 2 : 1;
        if (s->motion == 2) { s->off_dyn = dyn; dyn += ((size_t)s->n * 24 + 15) & ~(size_t)15; }
    }
    if (!dyn) return;
    m->ring_slot = -1;
    glGenBuffers(DX_RING, m->ring);
    for (int k = 0; k < DX_RING; k++) { glBindBuffer(GL_ARRAY_BUFFER, m->ring[k]); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)dyn, NULL, GL_DYNAMIC_DRAW); }
#else
    (void)m;
#endif
}
int dexmodel_defer_meshes;
int dexmodel_upload(DexModel* m, double budget_ms)
{
    if (!m || (m->up >= m->nmesh && m->tup >= m->ntex)) return 1;
    /* (one piece at least; another only if it fits in what is left, judged by the last piece's time: the budget was overrun
     * by a whole piece, 10-13 ms for 8 on the console) */
    const Uint64 from = SDL_GetPerformanceCounter();
    double last = 0;
    while (m->tup < m->ntex) {   /* (the pictures first) */
        const double at = ms_since(from);
        if (at && at + last > budget_ms) return 0;
        tex_upload(m, m->tup++);
        last = ms_since(from) - at;
    }
    if (m->up >= m->nmesh) return 1;
    GLint was_ab = 0, was_eab = 0;
    mesh_bind_begin(&was_ab, &was_eab);
    for (;;) {
        const double at = ms_since(from);
        if (m->up >= m->nmesh || (at && at + last > budget_ms)) break;
        Mesh* x = &m->mesh[m->up++];
        mesh_upload(m, x);
        if (!x->motion) x->motion = mesh_moves(m, x) ? 2 : 1;   /* (each piece its own mesh's: a map's 276 at once were 2 ms on a PC) */
        if (m->up >= m->nmesh) ring_make(m);
        last = ms_since(from) - at;
    }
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
    /* A model can carry one picture many times (the motorcycle's atlas, 14): uploaded once, the rest share its name (deleting
     * a name twice is nothing to GL). The pictures are sent here, or with dexmodel_defer_meshes a frame's share at a time
     * by dexmodel_upload (why: a large Pokémon's pictures and their mip levels took one frame of hundreds of ms in the
     * console's Pokédex, 2026-12-23). */
    m->tsrc = calloc(m->ntex ? m->ntex : 1, sizeof *m->tsrc);
    if (!m->tsrc) r.bad = 1;
    for (int i = 0; i < m->ntex && !r.bad; i++) {
        const int w = (int)rd_u16(&r), h = (int)rd_u16(&r), ws = (int)rd_u8(&r), wt = (int)rd_u8(&r), mip = (int)rd_u8(&r);
        rd_u8(&r);
        rd_align(&r);
        const void* px = take(&r, (size_t)w * h * 4);
        if (!px) break;
        struct TexSrc* t = &m->tsrc[i];
        t->px = px; t->w = w; t->h = h; t->ws = ws; t->wt = wt; t->mip = mip; t->sharp = dexmodel_sharp; t->same = -1;
        for (int k = 0; k < i && t->same < 0; k++) {
            const struct TexSrc* o = &m->tsrc[k];
            if (o->w == w && o->h == h && o->ws == ws && o->wt == wt && o->mip == mip && !memcmp(o->px, px, (size_t)w * h * 4)) t->same = k;
        }
    }
    if (!dexmodel_defer_meshes || r.bad) while (m->tsrc && m->tup < m->ntex) tex_upload(m, m->tup++);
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
        int* st[9] = {&p->double_sided, &p->depth_test, &p->depth_write, &p->depth_func, &p->blend, &p->src, &p->dst, &p->src_a, &p->dst_a};
        for (int k = 0; k < 9; k++) *st[k] = (int)rd_u8(&r);
        fs = alpha0_discard(p, fs);
        int same = -1;
        for (int k = 0; vs && fs && k < i && same < 0; k++)
            if (srcs[k * 2] && m->prog[k].id && !strcmp(srcs[k * 2], vs) && !strcmp(srcs[k * 2 + 1], fs)) same = k;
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
        {   /* (the depth pre-pass: zprepass_on) */
            const int f = p->depth_func & 7;
            p->zpre = p->opaque && p->depth_test && p->depth_write && f == 3 && fs && !strstr(fs, "discard");
            p->zbad = p->opaque && p->depth_test && f != 1 && f != 3;
            m->zbad |= p->zbad;
        }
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
    m->cold = m->nmesh;   /* (only a valid count once the meshes are read; a model that failed is freed) */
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
        s->at_frame = s->moved_at = -1;
    }
    /* (all at once unless deferred: after the loop, as pack_make needs every mesh's size) */
    for (int i = 0; i < m->nmesh && !r.bad && !dexmodel_defer_meshes; i++) { mesh_upload(m, &m->mesh[i]); m->up = i + 1; }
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
    /* the programs of models still held (none should be: video_down frees them first) go with this GL too, each once its
     * compile is over (prog_settle): nothing of ours is left on gldk's compile thread when the renderer stops it. Their
     * entries are emptied, so a model freed later gives back nothing (gp_release: refs 0). */
    int left = 0;
    for (int i = 0; i < gl_nprogs; i++) {
        if (gl_progs[i].refs <= 0) continue;
        left++;
        gp_delete(&gl_progs[i]);
        free(gl_progs[i].vs); free(gl_progs[i].fs);
        memset(&gl_progs[i], 0, sizeof gl_progs[i]);
    }
    if (left) colo_log("dexmodel: %d programs of models not freed: deleted with the GL\n", left);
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
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)s->dyn_at);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
            glDrawElements(GL_TRIANGLES, s->nidx, s->wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (void*)s->off_idx);
        }
    }
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_POLYGON_OFFSET_FILL);
}

/* ---- what drawing costs (dexmodel_stats) */
static struct { Uint64 flush, skin, draw, shadow; int renders, draws, zdraws, uploads, fresh, culled; long long verts, upload_bytes; double gpu, gpu_part[5]; int gpu_n; } st;
void dexmodel_stats(DexStats* out)
{
    const double k = 1000.0 / (double)SDL_GetPerformanceFrequency();
    out->flush_ms = st.flush * k; out->skin_ms = st.skin * k; out->draw_ms = st.draw * k; out->shadow_ms = st.shadow * k;
    out->renders = st.renders; out->draws = st.draws; out->verts = st.verts; out->gpu_ms = st.gpu; out->gpu_n = st.gpu_n;
    memcpy(out->gpu_part_ms, st.gpu_part, sizeof st.gpu_part);
    out->zdraws = st.zdraws; out->uploads = st.uploads; out->upload_bytes = st.upload_bytes; out->fresh = st.fresh; out->culled = st.culled;
    memset(&st, 0, sizeof st);
}
/* The GPU's time for a render, a few in flight, each read once the GPU has it (never waited on).
 * why (lgfx build): gldk (deko3d) has no EXT_disjoint_timer_query, so the console's "mapbg: a frame" line always said "gpu not
 * measured". gldk has glQueryCounter(GL_TIMESTAMP) (games/src/ext/sms_gx/src/gldk/gldk_objects.cpp, 99zn; core in GL 3.3, so
 * the PC's lgfx test has it too): a timestamp before the render and one after it, their difference is the GPU's time. The
 * SDL/GLES2 builds keep EXT_disjoint_timer_query's TIME_ELAPSED. Measurement only: nothing drawn changes. */
enum { GPU_QUERIES = 4, GPU_MARKS = 6 };   /* (lgfx: a render's start, after its clear, depth pre-pass, solid pass, see-through pass, its end) */
static struct { int ok; GLuint q[GPU_QUERIES * GPU_MARKS]; int busy[GPU_QUERIES]; int open;
    void (*gen)(GLsizei, GLuint*); void (*begin)(GLenum, GLuint); void (*end)(GLenum); void (*counter)(GLuint, GLenum);
    void (*getuiv)(GLuint, GLenum, GLuint*); void (*getui64v)(GLuint, GLenum, uint64_t*); } gq = {-1};
static void gq_reset(void) { memset(&gq, 0, sizeof gq); gq.ok = -1; }   /* (the queries were the old GL's) */
static void gpu_poll(void)
{
    if (gq.ok < 0) {
#if DX_LGFX
        gq.gen = (void (*)(GLsizei, GLuint*))SDL_GL_GetProcAddress("glGenQueries");
        gq.counter = (void (*)(GLuint, GLenum))SDL_GL_GetProcAddress("glQueryCounter");
        gq.getuiv = (void (*)(GLuint, GLenum, GLuint*))SDL_GL_GetProcAddress("glGetQueryObjectuiv");
        gq.getui64v = (void (*)(GLuint, GLenum, uint64_t*))SDL_GL_GetProcAddress("glGetQueryObjectui64v");
        gq.ok = gq.gen && gq.counter && gq.getuiv && gq.getui64v;
        if (gq.ok) gq.gen(GPU_QUERIES * GPU_MARKS, gq.q);
        colo_log("dexmodel: the GPU's time %s\n", gq.ok ? "measured (two GL_TIMESTAMP counters a render)" : "not measured: no glQueryCounter");
#else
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
#endif
    }
    if (!gq.ok) return;
    for (int i = 0; i < GPU_QUERIES; i++) {
        if (!gq.busy[i]) continue;
        GLuint ready = 0;
        uint64_t ns = 0;
#if DX_LGFX
        gq.getuiv(gq.q[i * GPU_MARKS + GPU_MARKS - 1], 0x8867 /* GL_QUERY_RESULT_AVAILABLE */, &ready);   /* (the last one: all are then written) */
        if (!ready) continue;
        uint64_t t[GPU_MARKS];
        for (int k = 0; k < GPU_MARKS; k++) gq.getui64v(gq.q[i * GPU_MARKS + k], 0x8866 /* GL_QUERY_RESULT */, &t[k]);
        ns = t[GPU_MARKS - 1] > t[0] ? t[GPU_MARKS - 1] - t[0] : 0;
        /* why: where a render's GPU time goes (the clear, the solid pass, the see-through pass, the shadows), for the log */
        for (int k = 0; k + 1 < GPU_MARKS; k++) st.gpu_part[k] += t[k + 1] > t[k] ? (t[k + 1] - t[k]) / 1e6 : 0;
#else
        gq.getuiv(gq.q[i], 0x8867 /* GL_QUERY_RESULT_AVAILABLE_EXT */, &ready);
        if (!ready) continue;
        gq.getui64v(gq.q[i], 0x8866 /* GL_QUERY_RESULT_EXT */, &ns);
#endif
        gq.busy[i] = 0;
        st.gpu += ns / 1e6; st.gpu_n++;
    }
}
static void gpu_begin(void)
{
    gq.open = -1;
    if (gq.ok != 1) return;
    for (int i = 0; i < GPU_QUERIES; i++) if (!gq.busy[i]) {
#if DX_LGFX
        gq.counter(gq.q[i * GPU_MARKS], 0x8E28 /* GL_TIMESTAMP */);
#else
        gq.begin(0x88BF /* GL_TIME_ELAPSED_EXT */, gq.q[i]);
#endif
        gq.open = i;
        return;
    }
}
/* lgfx: a timestamp between a render's parts (k 1 to GPU_MARKS - 2) */
static void gpu_mark(int k)
{
#if DX_LGFX
    if (gq.open >= 0) gq.counter(gq.q[gq.open * GPU_MARKS + k], 0x8E28 /* GL_TIMESTAMP */);
#else
    (void)k;
#endif
}
static void gpu_end(void)
{
    if (gq.open < 0) return;
#if DX_LGFX
    gq.counter(gq.q[gq.open * GPU_MARKS + GPU_MARKS - 1], 0x8E28 /* GL_TIMESTAMP */);
#else
    gq.end(0x88BF);
#endif
    gq.busy[gq.open] = 1;
    gq.open = -1;
}

/* a mesh's vertices moved by this frame's draw matrices (model-rig.js pose): positions and normals, interleaved */
static void skin(Mesh* s, const float* mats)
{
    const float* t = NULL;
    int last = -1;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (int v = 0; v < s->n; v++) {
        if (s->draw[v] != last) { last = s->draw[v]; t = mats + (size_t)last * 12; }   /* (runs of one matrix: loaded once) */
        const float x = s->pos[v * 3], y = s->pos[v * 3 + 1], z = s->pos[v * 3 + 2];
        float* o = s->moved + (size_t)v * 6;
        o[0] = t[0] * x + t[3] * y + t[6] * z + t[9];
        o[1] = t[1] * x + t[4] * y + t[7] * z + t[10];
        o[2] = t[2] * x + t[5] * y + t[8] * z + t[11];
        for (int k = 0; k < 3; k++) { if (o[k] < lo[k]) lo[k] = o[k]; if (o[k] > hi[k]) hi[k] = o[k]; }
        const float nx = s->nrm[v * 3], ny = s->nrm[v * 3 + 1], nz = s->nrm[v * 3 + 2];
        float a = t[0] * nx + t[3] * ny + t[6] * nz, b = t[1] * nx + t[4] * ny + t[7] * nz, c = t[2] * nx + t[5] * ny + t[8] * nz;
        const float l = sqrtf(a * a + b * b + c * c);
        if (l > 0) { a /= l; b /= l; c /= l; }
        o[3] = a; o[4] = b; o[5] = c;
    }
    memcpy(s->lo, lo, sizeof lo); memcpy(s->hi, hi, sizeof hi);
}

/* why: render() drew every mesh, those off the screen too (a place's title shot sees a part of its map; the log on the
 * console: 234-469 draws a frame, the GPU's time following the draws, not the pixels). A mesh whose moved box lies wholly
 * outside one side of the view (clip space, -w..w: right for points behind the camera too) is left out. Conservative:
 * only what can't reach the picture goes. */
/* How much of the screen (0-1) the box's projection's rectangle covers, clipped to it; 1 when a corner lies behind the eye */
static float box_share(const M4* mvp, const float lo[3], const float hi[3])
{
    if (!(lo[0] <= hi[0])) return 1;
    float x0 = 1, x1 = -1, y0 = 1, y1 = -1;
    for (int c = 0; c < 8; c++) {
        const float x = c & 1 ? hi[0] : lo[0], y = c & 2 ? hi[1] : lo[1], z = c & 4 ? hi[2] : lo[2];
        const float* m = mvp->m;
        const float cw = m[3] * x + m[7] * y + m[11] * z + m[15];
        if (!(cw > 1e-6f)) return 1;
        const float nx = (m[0] * x + m[4] * y + m[8] * z + m[12]) / cw, ny = (m[1] * x + m[5] * y + m[9] * z + m[13]) / cw;
        x0 = fminf(x0, nx); x1 = fmaxf(x1, nx); y0 = fminf(y0, ny); y1 = fmaxf(y1, ny);
    }
    x0 = fmaxf(x0, -1); x1 = fminf(x1, 1); y0 = fmaxf(y0, -1); y1 = fminf(y1, 1);
    return x1 > x0 && y1 > y0 ? (x1 - x0) * (y1 - y0) / 4 : 0;
}
static int box_outside(const M4* mvp, const float lo[3], const float hi[3])
{
    if (!(lo[0] <= hi[0])) return 0;   /* (no box: never skinned, or NaN) */
    int out[6] = {1, 1, 1, 1, 1, 1};
    for (int c = 0; c < 8; c++) {
        const float x = c & 1 ? hi[0] : lo[0], y = c & 2 ? hi[1] : lo[1], z = c & 4 ? hi[2] : lo[2];
        const float* m = mvp->m;
        const float cx = m[0] * x + m[4] * y + m[8] * z + m[12], cy = m[1] * x + m[5] * y + m[9] * z + m[13];
        const float cz = m[2] * x + m[6] * y + m[10] * z + m[14], cw = m[3] * x + m[7] * y + m[11] * z + m[15];
        out[0] &= cx < -cw; out[1] &= cx > cw; out[2] &= cy < -cw; out[3] &= cy > cw; out[4] &= cz < -cw; out[5] &= cz > cw;
    }
    return out[0] | out[1] | out[2] | out[3] | out[4] | out[5];
}

/* A mesh's moved vertices into vbo_dyn (bound when done).
 * why (lgfx build): a glBufferData on a buffer the GPU may still read makes a new memory block under gldk
 * (gldk_objects.cpp x_glBufferData -> allocBuffer -> dkMemBlockCreate, ~0.3 ms each on the console, see mesh_upload), and a
 * moving mesh's buffer is always still read by the frame before: the console's title sent 43-69 of them a frame. A moving
 * mesh now turns through DX_RING buffers made once, each written with glBufferSubData: by the time one comes round the GPU
 * is past it (gldk keeps at most three presents ahead), so gldk copies straight into it. Were it still busy, gldk copies
 * in order on the GPU instead: right either way. A still mesh (sent once) keeps its one buffer. The SDL/GLES2 builds keep
 * glBufferData (Mesa orphans the old storage). */
static unsigned render_no;   /* (render: one more a render; the model's ring turns once a render) */
static void send_moved(DexModel* m, Mesh* s)
{
    const GLsizeiptr bytes = (GLsizeiptr)((size_t)s->n * 24);
#if DX_LGFX
    if (s->motion == 2 && s->at_frame >= 0) {   /* (its second send on: it moves) */
        ring_make(m);
        if (m->ring[0] && m->ring_render != render_no) {   /* (the ring turns once a render; the slot left is fenced) */
            m->ring_render = render_no;
            if (m->ring_slot >= 0) {
                void** f = &m->ring_sync[m->ring_slot];
                if (*f) glDeleteSync(*f);
                *f = glFenceSync(0x9117 /* GL_SYNC_GPU_COMMANDS_COMPLETE */, 0);
            }
            m->ring_slot = (m->ring_slot + 1) % DX_RING;
            void* f = m->ring_sync[m->ring_slot];
            const GLenum r = f ? glClientWaitSync(f, 0, 0) : 0x911A;
            m->ring_free = r == 0x911A /* GL_ALREADY_SIGNALED */ || r == 0x911C /* GL_CONDITION_SATISFIED */;
        }
        if (m->ring[0]) {
            s->vbo_dyn = m->ring[m->ring_slot];
            s->dyn_at = s->off_dyn;
            glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
            /* why: a ring buffer is read by this render's earlier draws (other meshes, other places in it): gldk would take
             * any write into it for busy and copy it on the GPU between two full barriers. The GPU is past its last render
             * (the fence): written straight, unsynchronized; else gldk's ordered copy. */
            void* to = m->ring_free ? glMapBufferRange(GL_ARRAY_BUFFER, (GLintptr)s->dyn_at, bytes, 0x0002 | 0x0020 /* WRITE | UNSYNCHRONIZED */) : NULL;
            if (to) { memcpy(to, s->moved, (size_t)bytes); glUnmapBuffer(GL_ARRAY_BUFFER); }
            else glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)s->dyn_at, bytes, s->moved);
            return;
        }
    }
    /* its first vertices (a still mesh's only ones), into the model's dyn_buf at its place: no draw has read that place
     * yet, so written straight (the buffer itself is read by this render's other meshes: gldk would copy on the GPU) */
    s->vbo_dyn = m->dyn_buf; s->dyn_at = s->off_own;
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
    void* to = glMapBufferRange(GL_ARRAY_BUFFER, (GLintptr)s->dyn_at, bytes, 0x0002 | 0x0020 /* WRITE | UNSYNCHRONIZED */);
    if (to) { memcpy(to, s->moved, (size_t)bytes); glUnmapBuffer(GL_ARRAY_BUFFER); }
    else glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)s->dyn_at, bytes, s->moved);
#else
    (void)m;
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
    glBufferData(GL_ARRAY_BUFFER, bytes, s->moved, GL_DYNAMIC_DRAW);
    st.fresh++;
#endif
}

/* A mesh's vertices for p's inputs (its depth pre-pass twin has the same ones): only the attribute slots that change are
 * switched (*on: the ones enabled); moved_now: this frame's moved vertices are sent first (once a frame: the twin's draw
 * sends them, the solid pass's then finds them there). The element buffer bound last, ready for glDrawElements. */
static void mesh_vertices(DexModel* m, const Program* p, Mesh* s, uint32_t* on, int moved_now)
{
    uint32_t want = 1u << p->a_pos;
    if (p->a_nrm >= 0) want |= 1u << p->a_nrm;
    for (int k = 0; k < s->nuv; k++) if (s->uvsrc[k] < 8 && p->a_uv[s->uvsrc[k]] >= 0) want |= 1u << p->a_uv[s->uvsrc[k]];
    if (s->color && p->a_col >= 0) want |= 1u << p->a_col;
    for (uint32_t d = want ^ *on; d; d &= d - 1) {
        const int a = __builtin_ctz(d);
        if (want >> a & 1) glEnableVertexAttribArray((GLuint)a); else glDisableVertexAttribArray((GLuint)a);
    }
    *on = want;
    if (moved_now) {
        send_moved(m, s);
        s->at_frame = s->moved_at;
        st.uploads++; st.upload_bytes += (long long)s->n * 24;
    } else glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
    glVertexAttribPointer(p->a_pos, 3, GL_FLOAT, GL_FALSE, 24, (void*)s->dyn_at);
    if (p->a_nrm >= 0) glVertexAttribPointer(p->a_nrm, 3, GL_FLOAT, GL_FALSE, 24, (void*)(s->dyn_at + 12));
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo_static);
    const size_t uvb = (size_t)s->n * 8;
    for (int k = 0; k < s->nuv; k++) {
        const int src = s->uvsrc[k];
        if (src < 8 && p->a_uv[src] >= 0) glVertexAttribPointer(p->a_uv[src], 2, GL_FLOAT, GL_FALSE, 0, (void*)(s->off_st + uvb * k));
    }
    if (s->color && p->a_col >= 0) glVertexAttribPointer(p->a_col, 4, GL_FLOAT, GL_FALSE, 0, (void*)(s->off_st + uvb * s->nuv));
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
}

static int waiting;   /* actors the last render left out: their programs still compile */
/* dexmodel_warm's render: only meshes not warm, none culled, until the deadline (at least one); no pre-pass, shadows, GPU times */
static int warm_mode, warm_drew;
static Uint64 warm_until;
static void mesh_warmed(DexModel* m, Mesh* s) { if (!s->warm) { s->warm = 1; m->cold--; } }
int dexmodel_waiting(void) { return waiting; }

/* The actors into `target`, seen by `view` and `proj` (proj already upside down, as the texture's rows run): one depth
 * buffer for all of them, the solid meshes of every actor first, then the see-through ones. */
static int render(SDL_Renderer* ren, SDL_Texture* target, int w, int h, const M4* view, const M4* proj, const DexActor* actor, int n)
{
    if (!target || gl_ready != 1 || w <= 0 || h <= 0 || n <= 0 || n > 64) return 0;
    /* the actors whose programs are all done (lgfx build: the others are left out this frame, dexmodel_waiting) */
    unsigned char drawn[64];
    render_no++;
    waiting = 0;
    for (int who = 0; who < n; who++) {
        drawn[who] = actor[who].m && dexmodel_ready(actor[who].m);
        waiting += actor[who].m && !drawn[who];
    }
    int models = 0;
    for (int who = 0; who < n; who++) models += actor[who].m != NULL;
    if (models && waiting == models) return 0;   /* (none to draw yet: the target is left as it was, the caller shows what it shows meanwhile) */
    Uint64 t0 = SDL_GetPerformanceCounter();
#if DX_LGFX
    /* why: the flush sent the page's drawing so far (the backdrop) into the window first, and the window's first draw of a
     * frame is where gldk takes the display's next image (gldk_device.cpp acquireDefaultFramebuffer): the GPU queue waits
     * there for the display, and this render (into a texture of its own) queued behind that wait could not start before it.
     * The console's title spent up to 10 ms of a frame in this flush. lgfx sets all its state again at each flush and its
     * queue draws into the window only, so the order between the two matters only when the queue reads this target. */
    if (lgfx_TextureQueued(target)) SDL_RenderFlush(ren);
#else
    SDL_RenderFlush(ren);   /* SDL's own drawing first */
#endif
    const Uint64 t1 = SDL_GetPerformanceCounter();
    st.flush += t1 - t0;
    st.renders += !warm_mode;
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
        if (warm_mode) gq.open = -1;   /* (no GPU times: the marks and the end then do nothing) */
        else gpu_begin();
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0, 0, 0, 0);
        CLEAR_DEPTH(1);
        glDepthMask(GL_TRUE);
        glClearStencil(0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | (stencil ? GL_STENCIL_BUFFER_BIT : 0));
        gpu_mark(1);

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
        int zpass = 0;   /* the depth pre-pass first (zprepass_on), unless a drawn model has a solid test it can't go with */
#if DX_LGFX
        if (zprepass_on() && !warm_mode) { zpass = 1; for (int who = 0; who < n; who++) if (actor[who].m && drawn[who] && actor[who].m->zbad) zpass = 0; }
#endif
        if (zpass) glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        else gpu_mark(2);
        for (int pass = zpass ? -1 : 0; pass < 2; pass++) {  /* (the pre-pass,) the solid meshes, then the see-through ones over them */
          for (int who = 0; who < n; who++) {
            DexModel* m = actor[who].m;
            if (!m || !drawn[who]) continue;
            const unsigned long long stamp = serial * 64 + (unsigned)who;   /* (n <= 64: mapbg.c's 39 at most) */
            M4 place;
            memcpy(place.m, actor[who].place, sizeof place.m);
            const M4 mv = m4_mul(*view, place);
            const M4 mvp = m4_mul(*proj, mv);
            /* (an actor that casts a shadow keeps all its meshes: the shadow pass draws what this pass sent, and a shadow
             * can lie on the screen while its caster doesn't) */
            const int cullable = !(shadow_floor && who >= shadow_first);
            float nm[9];   /* the normal matrix: modelView's rotation (a placement's even scale taken out) */
            for (int c = 0; c < 3; c++) {
                const float* a = mv.m + c * 4;
                float len = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
                if (!(len > 0) || fabsf(len - 1) < 1e-3f) len = 1;
                for (int r = 0; r < 3; r++) nm[c * 3 + r] = a[r] / len;
            }
            /* this frame: each vertex is moved by its draw matrix (model-rig.js pose) */
            const DexPose pose = dexpose_at(actor[who].seconds, m->fps, m->frames, 1, lerp_on());
            const int frame = pose.f0, key = pose.key;   /* (frame: the texture and alpha tracks' own, at the motion's fps) */
            if (pose.t > 0 && !m->pose_mats) m->pose_mats = malloc(sizeof(float) * (size_t)m->draws * 12);
            const float* mats = pose.t > 0 && m->pose_mats ? m->pose_mats : m->mats + (size_t)frame * m->draws * 12;
            if (pose.t > 0 && m->pose_mats && m->pose_key != key + 1) {   /* (blended once a pose: pose_key is key + 1, 0 none) */
                dexpose_mats(m->mats, m->draws, pose, m->pose_mats);
                m->pose_key = key + 1;
            }
            for (int i = 0; i < m->nmesh; i++) {
                Mesh* s = &m->mesh[i];
                Program* p = &m->prog[s->program];
                if (pass < 0 ? !p->zpre || !s->warm : p->opaque != !pass) continue;   /* (pre-pass: only meshes the solid pass draws for certain) */
                if (!p->id || p->a_pos < 0 || !s->nidx) { mesh_warmed(m, s); continue; }   /* (not drawn ever; hidden: dexmodel_hide) */
                if (warm_mode && (s->warm || (warm_drew && SDL_GetPerformanceCounter() > warm_until))) continue;
                if (!s->motion) s->motion = mesh_moves(m, s) ? 2 : 1;
                if (s->moved_at < 0 || (s->motion == 2 && s->moved_at != key)) {   /* (an animated map: only its moving parts) */
                    const Uint64 t0 = SDL_GetPerformanceCounter();
                    skin(s, mats);
                    s->moved_at = key;
                    st.skin += SDL_GetPerformanceCounter() - t0;
                    st.verts += s->n;
                }
                if (cullable && !warm_mode && box_outside(&mvp, s->lo, s->hi)) { st.culled += pass >= 0; continue; }   /* (moved, not sent: at the next draw) */
                if (pass < 0 && box_share(&mvp, s->lo, s->hi) < zprepass_share()) continue;   /* (too small to hide much) */
                const int moved_now = s->at_frame != s->moved_at;
                GlProg* o = &gl_progs[p->sp];   /* (what its GL program holds) */
#if DX_LGFX
                if (pass < 0 && !gp_zprog(o)) continue;   /* (its twin still compiling: the solid pass alone draws it) */
#endif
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
#if DX_LGFX
                if (pass < 0) {   /* the twin: this actor's view, the vertices, depth only */
                    if (cur_prog != o->zid) { glUseProgram(o->zid); cur_prog = o->zid; }
                    if (o->z_stamp != stamp) {
                        glUniformMatrix4fv(o->z_mv, 1, GL_FALSE, mv.m);
                        glUniformMatrix4fv(o->z_proj, 1, GL_FALSE, proj->m);
                        o->z_stamp = stamp;
                    }
                    mesh_vertices(m, p, s, &on, moved_now);
                    glDrawElements(GL_TRIANGLES, s->nidx, s->wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (void*)s->off_idx);
                    st.zdraws++;
                    continue;
                }
#endif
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
                mesh_vertices(m, p, s, &on, moved_now);
                glDrawElements(GL_TRIANGLES, s->nidx, s->wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (void*)s->off_idx);
                st.draws += !warm_mode;
                warm_drew = 1;
                mesh_warmed(m, s);
            }
          }
          if (pass < 0) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
          gpu_mark(3 + pass);
        }
        glActiveTexture(GL_TEXTURE0);
        const Uint64 t2 = SDL_GetPerformanceCounter();
        if (stencil && !warm_mode) draw_shadows(view, proj, actor, n, slots, drawn, &on);   /* (last: a map lays see-through ground over its own) */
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

/* why: gldk makes a texture's image (memory block, upload, a blit and a full barrier for each mip level) at its first draw, and a
 * mesh's first draw also moves and sends its vertices: the other game's title place came up on the console with its first
 * render taking 229 ms of one frame (2026-12-22, run A2: "a slow frame: 245 ms (place 14, other place 229)"), the cast's
 * new members up to 98 ms ("place 98"). dexmodel_warm draws the meshes not drawn yet, all of them, none culled, until
 * budget_ms is spent (at least one), into target as the caller's view sees them; the caller draws its real picture after
 * it (render clears the target first). 1 once every mesh of m is warm. What is drawn never changes: only when. */
int dexmodel_warm(SDL_Renderer* ren, SDL_Texture* target, int w, int h, const float view[16], const float proj[16], DexModel* m, double budget_ms)
{
    if (!m || m->cold <= 0) return 1;
    if (!dexmodel_ready(m)) return 0;
    DexActor one;
    memset(&one, 0, sizeof one);
    one.m = m;
    one.place[0] = one.place[5] = one.place[10] = one.place[15] = 1;
    warm_mode = 1; warm_drew = 0;
    warm_until = SDL_GetPerformanceCounter() + (Uint64)(budget_ms > 1e5 ? 1e5 : budget_ms) * SDL_GetPerformanceFrequency() / 1000;
    const int was = waiting;
    dexmodel_draw_scene(ren, target, w, h, view, proj, &one, 1);
    waiting = was;   /* (the caller's own render says what waits) */
    warm_mode = 0;
    return m->cold <= 0;
}
int dexmodel_cold(const DexModel* m) { return m ? m->cold : 0; }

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

/* why: the framing runs over every vertex 23 times (its bounds, 6 passes for the size, 16 turns): 12-24 ms of one frame
 * for a large Pokémon in the Pokédex (console 2026-12-23). In steps: whole passes while budget_ms lasts (one at least),
 * 1 when done; the same result as in one go. */
int dexmodel_fit_step(DexModel* m, float aspect, float share, double budget_ms)
{
    if (!m || m->fitted) return 1;
    const Uint64 from = SDL_GetPerformanceCounter();
    do {
        const int p = m->fit_pass;
        if (p == 0) {
            float lo[3], hi[3];
            dexmodel_bounds(m, lo, hi);
            if (!(hi[0] >= lo[0]) || !(hi[1] >= lo[1]) || aspect <= 0 || share <= 0) return 1;
            for (int k = 0; k < 3; k++) m->center[k] = (lo[k] + hi[k]) / 2;
            m->radius = fmaxf(hypotf(hi[0] - lo[0], hi[2] - lo[2]) / 2, (hi[1] - lo[1]) / 2) + 1e-3f;
        } else if (p <= 6) {   /* as it first stands: its larger side is `share` of 0.78 of the view */
            const float k = shown_side(m, aspect, DEXMODEL_YAW) / (0.78f * share);
            if (!(k > 0)) return 1;
            m->radius *= k;
        } else {   /* turned, a long body would leave the view: then it is seen from further off */
            const int i = p - 7;
            m->back[i] = fmaxf(1, shown_side(m, aspect, i * (float)M_PI / 8) / 0.97f);
        }
        if (++m->fit_pass == 23) { m->fitted = 1; return 1; }
    } while (ms_since(from) < budget_ms);
    return 0;
}
void dexmodel_fit(DexModel* m, float aspect, float share) { if (m) m->fitted = m->fit_pass = 0; dexmodel_fit_step(m, aspect, share, 1e9); }

static void bounds_at(const DexModel* m, int frame, float lo[3], float hi[3]);
/* The payload walked as dexmodel_load reads it, keeping only what the framing looks at (each mesh's positions and draw
 * matrices' numbers, the first pose's matrices), in a model of its own that owns nothing. Every mesh counts as drawn
 * (dexmodel_load leaves out one whose program has no position input: none has). */
int dexmodel_fit_payload(const unsigned char* payload, size_t size, float aspect, float share, DexFit* out)
{
    memset(out, 0, sizeof *out);
    DexModel m;
    memset(&m, 0, sizeof m);
    Program prog;
    memset(&prog, 0, sizeof prog);   /* (a_pos 0: has a position) */
    Reader r = {payload, size, 0, payload};
    if (rd_u32(&r) != 2) return 0;
    for (int k = 0; k < 4; k++) rd_f32(&r);
    const unsigned ntex = rd_u32(&r);
    if (ntex > 256) return 0;
    for (unsigned i = 0; i < ntex && !r.bad; i++) {
        const size_t w = rd_u16(&r), h = rd_u16(&r);
        rd_u32(&r);
        rd_align(&r);
        take(&r, w * h * 4);
    }
    const unsigned nprog = rd_u32(&r);
    if (nprog > 1024) return 0;
    for (unsigned i = 0; i < nprog && !r.bad; i++) {
        take(&r, rd_u32(&r)); take(&r, rd_u32(&r));   /* (the shaders) */
        take(&r, 9);
        const unsigned nu = rd_u32(&r);
        if (nu > 64) return 0;
        for (unsigned k = 0; k < nu && !r.bad; k++) {
            take(&r, rd_u32(&r));
            const unsigned kind = rd_u8(&r);
            take(&r, (size_t)(kind == 0 || kind == 3 ? 1 : kind == 1 ? 3 : 4) * 4);
        }
    }
    m.nmesh = (int)rd_u32(&r);
    if (r.bad || m.nmesh > 4096) return 0;
    m.mesh = calloc(m.nmesh ? m.nmesh : 1, sizeof *m.mesh);
    if (!m.mesh) return 0;
    m.prog = &prog; m.nprog = 1;
    for (int i = 0; i < m.nmesh && !r.bad; i++) {
        Mesh* s = &m.mesh[i];
        const unsigned program = rd_u32(&r);
        s->n = (int)rd_u32(&r);
        const int nidx = (int)rd_u32(&r);
        const unsigned flags = rd_u8(&r);
        const int nuv = (int)rd_u8(&r);
        if (program >= nprog || nuv > 8 || s->n > (1 << 20) || nidx > (1 << 22)) { r.bad = 1; break; }
        take(&r, (size_t)nuv);
        s->pos = rd_f32s(&r, (size_t)s->n * 3); rd_f32s(&r, (size_t)s->n * 3);
        for (int k = 0; k < nuv; k++) rd_f32s(&r, (size_t)s->n * 2);
        if (flags & 1) rd_f32s(&r, (size_t)s->n * 4);
        rd_align(&r);
        s->draw = (unsigned short*)take(&r, (size_t)s->n * 2);
        rd_align(&r);
        take(&r, (size_t)nidx * (flags & 2 ? 4 : 2));
    }
    m.draws = (int)rd_u32(&r); m.frames = (int)rd_u32(&r); rd_f32(&r);
    if (r.bad || m.draws > 4096 || m.frames < 1 || m.frames > 2000) r.bad = 1;
    else m.mats = rd_f32s(&r, (size_t)m.frames * m.draws * 12);
    for (int i = 0; i < m.nmesh && !r.bad; i++)
        for (int v = 0; v < m.mesh[i].n; v++) if (m.mesh[i].draw[v] >= m.draws) { r.bad = 1; break; }
    if (!r.bad && m.mats) {
        dexmodel_fit_step(&m, aspect, share, 1e9);
        if (m.fitted) {
            memcpy(out->center, m.center, sizeof out->center); out->radius = m.radius;
            memcpy(out->back, m.back, sizeof out->back);
            out->aspect = aspect; out->share = share; out->ok = 1;
        }
    }
    free(m.mesh);
    return out->ok;
}
void dexmodel_fit_set(DexModel* m, const DexFit* f)
{
    if (!m || !f || !f->ok) return;
    memcpy(m->center, f->center, sizeof m->center); m->radius = f->radius;
    memcpy(m->back, f->back, sizeof m->back);
    m->fitted = 1; m->fit_pass = 23;
}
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

/* A model's head alone (miror-render.js frameHead): the meshes not in it left out, of the cut ones only the triangles wholly
 * above the cut in the first pose, and the camera 11 in front of the face, its near plane the square around the head. */
int dexmodel_head(DexModel* m, const DexHead* h, float place[16], float view[16], float proj[16])
{
    if (!m || !m->mats || m->draws <= 0 || m->up) return 0;   /* (before its indexes are sent) */
    const float cp = cosf(h->pitch), sp = sinf(h->pitch), cr = cosf(h->roll), sr = sinf(h->roll);
    M4 turn = m4_identity();   /* about X by the pitch, of about Z by the roll (three.js's XYZ) */
    turn.m[0] = cr; turn.m[1] = cp * sr; turn.m[2] = sp * sr;
    turn.m[4] = -sr; turn.m[5] = cp * cr; turn.m[6] = sp * cr;
    turn.m[8] = 0; turn.m[9] = -sp; turn.m[10] = cp;
    float eye[3], lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    for (int k = 0; k < 3; k++) eye[k] = turn.m[k] * h->face[0] + turn.m[4 + k] * h->face[1] + turn.m[8 + k] * h->face[2];
    eye[2] += 11;
    for (int i = 0; i < m->nmesh; i++) {
        Mesh* s = &m->mesh[i];
        if (i >= 32 || !(h->meshes >> i & 1) || !s->pos || !s->draw || !s->idx) { s->nidx = 0; continue; }
        const float cut = i == h->cut[0].mesh ? h->cut[0].y : i == h->cut[1].mesh ? h->cut[1].y : -INFINITY;
        int kept = 0;
        for (int t = 0; t + 2 < s->nidx; t += 3) {
            unsigned v[3];
            float p[3][3];
            int in = !(i == h->skip_mesh && t >= h->skip_from && t < h->skip_to);
            for (int c = 0; c < 3 && in; c++) {
                v[c] = s->wide ? ((const unsigned*)s->idx)[t + c] : ((const unsigned short*)s->idx)[t + c];
                if (v[c] >= (unsigned)s->n || s->draw[v[c]] >= m->draws) { in = 0; break; }
                posed(m, s, v[c], p[c]);
                in = p[c][1] >= cut;
            }
            if (!in) continue;
            for (int c = 0; c < 3; c++, kept++) {
                if (s->wide) ((unsigned*)s->idx)[kept] = v[c]; else ((unsigned short*)s->idx)[kept] = (unsigned short)v[c];
                float q[3];
                for (int k = 0; k < 3; k++) q[k] = turn.m[k] * p[c][0] + turn.m[4 + k] * p[c][1] + turn.m[8 + k] * p[c][2] - eye[k];
                for (int k = 0; k < 2; k++) { const float at = -q[k] / q[2]; if (at < lo[k]) lo[k] = at; if (at > hi[k]) hi[k] = at; }
            }
        }
        s->nidx = kept;
    }
    if (!(hi[0] > lo[0]) || !(hi[1] > lo[1])) return 0;
    const float r = fmaxf(hi[0] - lo[0], hi[1] - lo[1]) * 0.522f;
    M4 v = m4_identity(), p = {{0}};
    for (int k = 0; k < 3; k++) v.m[12 + k] = -eye[k];
    p.m[0] = p.m[5] = 1 / r;   /* (makePerspective of the square of side 2 r, near 1, far 100) */
    p.m[8] = (hi[0] + lo[0]) / 2 / r; p.m[9] = (hi[1] + lo[1]) / 2 / r;
    p.m[10] = -101.0f / 99; p.m[11] = -1; p.m[14] = -200.0f / 99;
    memcpy(place, turn.m, sizeof turn.m);
    memcpy(view, v.m, sizeof v.m);
    memcpy(proj, p.m, sizeof p.m);
    return 1;
}

void dexmodel_read(int w, int h, unsigned char* rgba)
{
    GLint was = 0;
    if (!DX_LGFX) glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)was);
}
