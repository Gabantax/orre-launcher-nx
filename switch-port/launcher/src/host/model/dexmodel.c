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
 * The launcher draws everything else with SDL's renderer, which keeps its own idea of the GL state (the program, the
 * texture, blending, the viewport, the scissor box, the vertex arrays, the framebuffer). SDL's queue is flushed first,
 * and every piece of state changed here is put back as it was after, so SDL's idea stays true. */
#include "dexmodel.h"
#include "colo.h"
#define GL_GLES_PROTOTYPES 0   /* (the functions are pointers here, from SDL) */
#include <GLES2/gl2.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- GL, through SDL (the renderer's own library)
 * All of this runs on the launcher's main (render) thread, the one whose GL context SDL's renderer owns; the file's globals (the
 * function pointers, the framebuffer) are not locked. The pointers are fetched once because the NRO links no GLES library. */
#define GL_FUNCS(X) \
    X(void, ActiveTexture, (GLenum)) X(void, AttachShader, (GLuint, GLuint)) X(void, BindAttribLocation, (GLuint, GLuint, const GLchar*)) \
    X(void, BindBuffer, (GLenum, GLuint)) X(void, BindFramebuffer, (GLenum, GLuint)) X(void, BindRenderbuffer, (GLenum, GLuint)) \
    X(void, BindTexture, (GLenum, GLuint)) X(void, BlendEquationSeparate, (GLenum, GLenum)) \
    X(void, BlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) X(void, BufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
    X(GLenum, CheckFramebufferStatus, (GLenum)) X(void, Clear, (GLbitfield)) X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, ClearDepthf, (GLfloat)) X(void, CompileShader, (GLuint)) X(GLuint, CreateProgram, (void)) X(GLuint, CreateShader, (GLenum)) \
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
    X(void, ColorMask, (GLboolean, GLboolean, GLboolean, GLboolean)) X(void, BufferSubData, (GLenum, GLintptr, GLsizeiptr, const void*))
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

/* ---- the file */
enum { MAX_LAYERS = 8 };
typedef struct { char* name; int kind, n; float v[4]; GLint at; } Uniform;
typedef struct {
    GLuint id;
    int double_sided, depth_test, depth_write, depth_func, blend, src, dst, src_a, dst_a;
    Uniform* u; int nu;
    GLint mv, proj, nrm, amb, ldir, lcol, a_pos, a_nrm, a_col, a_uv[8];
    int opaque;
} Program;
typedef struct {
    int program, n, nidx, wide, color, nuv, uvsrc[8];
    float *pos, *nrm, *uv[8], *col;
    unsigned short* draw;
    void* idx;
    GLuint vbo_dyn, vbo_static, ibo;
    float* moved;   /* this frame's positions and normals, interleaved */
} Mesh;
typedef struct { int nprog, *prog, layer; float* xform; } TexTrack;
typedef struct { int nprog, *prog; float* alpha; } AlphaTrack;
struct DexModel {
    float center[3], radius;
    GLuint* tex; int ntex;
    Program* prog; int nprog;
    Mesh* mesh; int nmesh;
    int draws, frames; float fps; float* mats;
    TexTrack* tt; int ntt;
    AlphaTrack* at; int nat;
    unsigned char* data;   /* the payload, which the arrays above point into */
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

static const char VERTEX_PREFIX[] =
    "precision highp float;\nuniform mat4 modelViewMatrix;\nuniform mat4 projectionMatrix;\nuniform mat3 normalMatrix;\n"
    "attribute vec3 position;\nattribute vec3 normal;\n";
static const char FRAGMENT_PREFIX[] = "precision highp float;\n";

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

void dexmodel_free(DexModel* m)
{
    if (!m) return;
    if (gl_ready == 1) {
        if (m->tex) glDeleteTextures(m->ntex, m->tex);
        for (int i = 0; i < m->nprog; i++) if (m->prog[i].id) glDeleteProgram(m->prog[i].id);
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

static int is_pow2(int v) { return v > 0 && !(v & (v - 1)); }

DexModel* dexmodel_load(SDL_Renderer* ren, unsigned char* payload, size_t size, char* why, size_t why_size)
{
    (void)ren;
    if (!gl_load()) { free(payload); snprintf(why, why_size, "no OpenGL ES functions"); return NULL; }
    DexModel* m = calloc(1, sizeof *m);
    if (!m) { free(payload); snprintf(why, why_size, "out of memory"); return NULL; }
    m->data = payload;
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
    GLint was_tex; glGetIntegerv(GL_TEXTURE_BINDING_2D, &was_tex);
    GLint was_unit; glGetIntegerv(GL_ACTIVE_TEXTURE, &was_unit);
    glActiveTexture(GL_TEXTURE0);
    GLint was_tex0; glGetIntegerv(GL_TEXTURE_BINDING_2D, &was_tex0);
    for (int i = 0; i < m->ntex && !r.bad; i++) {
        const int w = (int)rd_u16(&r), h = (int)rd_u16(&r), ws = (int)rd_u8(&r), wt = (int)rd_u8(&r), mip = (int)rd_u8(&r);
        rd_u8(&r);
        rd_align(&r);
        const void* px = take(&r, (size_t)w * h * 4);
        if (!px) break;
        const int pot = is_pow2(w) && is_pow2(h);   /* (OpenGL ES 2 repeats and mipmaps only those) */
        static const GLint WRAP[3] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT};
        glBindTexture(GL_TEXTURE_2D, m->tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, pot && ws < 3 ? WRAP[ws] : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, pot && wt < 3 ? WRAP[wt] : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        if (mip && pot) { glGenerateMipmap(GL_TEXTURE_2D); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); }
        else glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)was_tex0);
    glActiveTexture((GLenum)was_unit);
    (void)was_tex;
    /* programs */
    m->nprog = (int)rd_u32(&r);
    if (m->nprog > 1024) r.bad = 1;
    m->prog = calloc(m->nprog ? m->nprog : 1, sizeof *m->prog);
    GLint was_prog; glGetIntegerv(GL_CURRENT_PROGRAM, &was_prog);
    for (int i = 0; i < m->nprog && !r.bad; i++) {
        Program* p = &m->prog[i];
        char* vs = rd_str(&r); char* fs = rd_str(&r);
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
        if (vs && fs && !r.bad) {
            char err[600] = "";
            GLuint v = shader(GL_VERTEX_SHADER, VERTEX_PREFIX, vs, err, sizeof err), fr = v ? shader(GL_FRAGMENT_SHADER, FRAGMENT_PREFIX, fs, err, sizeof err) : 0;
            if (v && fr) {
                p->id = glCreateProgram();
                glAttachShader(p->id, v); glAttachShader(p->id, fr);
                glLinkProgram(p->id);
                GLint linked = 0; glGetProgramiv(p->id, GL_LINK_STATUS, &linked);
                if (!linked) { char log[400] = ""; glGetProgramInfoLog(p->id, sizeof log, NULL, log); colo_log("dexmodel: a program didn't link: %s\n", log); glDeleteProgram(p->id); p->id = 0; }
            } else colo_log("dexmodel: %s\n", err);
            if (v) glDeleteShader(v);
            if (fr) glDeleteShader(fr);
            if (p->id) {
                p->mv = glGetUniformLocation(p->id, "modelViewMatrix"); p->proj = glGetUniformLocation(p->id, "projectionMatrix");
                p->nrm = glGetUniformLocation(p->id, "normalMatrix"); p->amb = glGetUniformLocation(p->id, "ambientLight");
                p->ldir = glGetUniformLocation(p->id, "lightDir"); p->lcol = glGetUniformLocation(p->id, "lightColor");
                p->a_pos = glGetAttribLocation(p->id, "position"); p->a_nrm = glGetAttribLocation(p->id, "normal");
                p->a_col = glGetAttribLocation(p->id, "hsdColor");
                for (int s = 0; s < 8; s++) { char n[16]; snprintf(n, sizeof n, "hsdUv%d", s); p->a_uv[s] = glGetAttribLocation(p->id, n); }
                for (int k = 0; k < p->nu; k++) p->u[k].at = p->u[k].name ? glGetUniformLocation(p->id, p->u[k].name) : -1;
            }
        }
        free(vs); free(fs);
    }
    glUseProgram((GLuint)was_prog);
    /* meshes */
    m->nmesh = (int)rd_u32(&r);
    if (m->nmesh > 4096) r.bad = 1;
    m->mesh = calloc(m->nmesh ? m->nmesh : 1, sizeof *m->mesh);
    GLint was_ab, was_eab; glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &was_ab); glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &was_eab);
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
        /* the uv sets and colours, which don't move: one buffer, one after another */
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
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)was_ab); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)was_eab);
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
    return m;
}

/* ---- drawing
 * Rendering is offscreen: the model goes into one shared framebuffer (a colour texture, the SDL target, and a depth buffer), which
 * is resized when w/h change and freed by dexmodel_shutdown before SDL destroys its context. */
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
static int fbo_w, fbo_h;
void dexmodel_shutdown(void)
{
    if (gl_ready != 1) return;
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (depth_rb) glDeleteRenderbuffers(1, &depth_rb);
    fbo = depth_rb = 0; fbo_w = fbo_h = 0;
}

static const GLenum FACTOR[10] = {GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                                  GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR};
/* the file's blend factor index to GL's; an unknown index draws as GL_ONE rather than failing */
static GLenum factor(int i) { return i >= 0 && i < 10 ? FACTOR[i] : GL_ONE; }

int dexmodel_draw(SDL_Renderer* ren, DexModel* m, SDL_Texture* target, int w, int h, float yaw, float pitch, float zoom, double seconds)
{
    if (!m || !target || gl_ready != 1 || w <= 0 || h <= 0) return 0;
    SDL_RenderFlush(ren);   /* SDL's own drawing first */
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
    GLint attrib_on[8];
    for (int a = 0; a < 8; a++) glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &attrib_on[a]);

    /* ---- the framebuffer: the target texture's colour, a depth buffer of its own */
    float tw, th;
    int ok = 0;
    GLint target_id = 0;
    if (SDL_GL_BindTexture(target, &tw, &th) == 0) { glGetIntegerv(GL_TEXTURE_BINDING_2D, &target_id); SDL_GL_UnbindTexture(target); }
    glBindTexture(GL_TEXTURE_2D, (GLuint)tex0);
    if (target_id) {
        if (!fbo) glGenFramebuffers(1, &fbo);
        if (!depth_rb) glGenRenderbuffers(1, &depth_rb);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (fbo_w != w || fbo_h != h) {
            glBindRenderbuffer(GL_RENDERBUFFER, depth_rb);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
            fbo_w = w; fbo_h = h;
        }
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, (GLuint)target_id, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_rb);
        ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!ok) { static int said; if (!said++) colo_log("dexmodel: the framebuffer isn't complete\n"); }
    }
    if (ok) {
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0, 0, 0, 0);
        glClearDepthf(1);
        glDepthMask(GL_TRUE);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        /* ---- the view (model-viewer.js place): the camera above and in front, the Pokémon turned on its turntable
         * about its own middle; the texture's rows run top down, so the picture is drawn upside down */
        const float fov = 30.0f * (float)M_PI / 180.0f, aspect = (float)w / h, half = fov / 2;
        const float home = m->radius / tanf(fminf(half, atanf(tanf(half) * aspect))) * 1.3f, dist = home * zoom;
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
        const M4 mv = m4_mul(view, model);
        float nm[9];   /* the normal matrix: modelView's rotation (it has no scale) */
        for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) nm[c * 3 + r] = mv.m[c * 4 + r];
        /* the lights, fixed in the room, in the camera's space (model-viewer.js SCENE_LIGHTS) */
        static const float AMB[3] = {0.8f, 0.8f, 0.82f};
        static const float DIRS[2][3] = {{-0.6f, 1.4f, 1.6f}, {0.7f, -0.5f, -1.2f}}, COLS[2][3] = {{0.78f, 0.78f, 0.76f}, {0.22f, 0.22f, 0.26f}};
        float ldir[6];
        for (int l = 0; l < 2; l++) {
            float d[3], len = sqrtf(DIRS[l][0] * DIRS[l][0] + DIRS[l][1] * DIRS[l][1] + DIRS[l][2] * DIRS[l][2]);
            for (int k = 0; k < 3; k++) d[k] = DIRS[l][k] / len;
            for (int r = 0; r < 3; r++) ldir[l * 3 + r] = view.m[0 * 4 + r] * d[0] + view.m[1 * 4 + r] * d[1] + view.m[2 * 4 + r] * d[2];
        }

        /* ---- this frame: each vertex moved by its draw matrix (model-rig.js pose) */
        const int frame = m->frames > 1 ? (int)fmod(seconds * m->fps, m->frames) : 0;
        const float* mats = m->mats + (size_t)frame * m->draws * 12;
        glFrontFace(GL_CW);   /* (upside down, the front faces turn the other way round) */
        glDisable(GL_BLEND);
        for (int pass = 0; pass < 2; pass++)   /* the solid meshes, then the see-through ones over them */
            for (int i = 0; i < m->nmesh; i++) {
                Mesh* s = &m->mesh[i];
                Program* p = &m->prog[s->program];
                if (!p->id || p->opaque != !pass || p->a_pos < 0) continue;
                for (int v = 0; v < s->n; v++) {
                    const float* t = mats + (size_t)s->draw[v] * 12;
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
                glUseProgram(p->id);
                glUniformMatrix4fv(p->mv, 1, GL_FALSE, mv.m);
                glUniformMatrix4fv(p->proj, 1, GL_FALSE, proj.m);
                glUniformMatrix3fv(p->nrm, 1, GL_FALSE, nm);
                if (p->amb >= 0) glUniform3fv(p->amb, 1, AMB);
                if (p->ldir >= 0) glUniform3fv(p->ldir, 2, ldir);
                if (p->lcol >= 0) glUniform3fv(p->lcol, 2, &COLS[0][0]);
                int sampler = 0;
                for (int k = 0; k < p->nu; k++) {
                    Uniform* u = &p->u[k];
                    if (u->at < 0) continue;
                    if (u->kind == 3) {
                        const int t = (int)u->v[0];
                        glActiveTexture(GL_TEXTURE0 + sampler);
                        glBindTexture(GL_TEXTURE_2D, t >= 0 && t < m->ntex ? m->tex[t] : 0);
                        glUniform1i(u->at, sampler++);
                        continue;
                    }
                    float v[4]; memcpy(v, u->v, sizeof v);
                    /* this frame's texture placement and alpha (model-viewer.js placeLayers, the alpha tracks) */
                    if (u->kind == 2 && !strncmp(u->name, "xform", 5))
                        for (int q = 0; q < m->ntt; q++) {
                            if (m->tt[q].layer != atoi(u->name + 5)) continue;
                            for (int z = 0; z < m->tt[q].nprog; z++) if (m->tt[q].prog[z] == s->program) memcpy(v, m->tt[q].xform + frame * 4, 16);
                        }
                    if (u->kind == 0 && !strcmp(u->name, "alpha"))
                        for (int q = 0; q < m->nat; q++) for (int z = 0; z < m->at[q].nprog; z++) if (m->at[q].prog[z] == s->program) v[0] = m->at[q].alpha[frame];
                    if (u->kind == 0) glUniform1f(u->at, v[0]);
                    else if (u->kind == 1) glUniform3fv(u->at, 1, v);
                    else glUniform4fv(u->at, 1, v);
                }
                glActiveTexture(GL_TEXTURE0);
                /* how it lands (hsd-material.js createMaterial) */
                if (p->double_sided) glDisable(GL_CULL_FACE); else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
                if (p->depth_test) { glEnable(GL_DEPTH_TEST); glDepthFunc(GL_NEVER + (p->depth_func & 7)); } else glDisable(GL_DEPTH_TEST);
                glDepthMask(p->depth_write ? GL_TRUE : GL_FALSE);
                if (p->blend) {
                    glEnable(GL_BLEND);
                    const GLenum eq = p->blend == 2 ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD;
                    glBlendEquationSeparate(eq, eq);
                    glBlendFuncSeparate(factor(p->src), factor(p->dst), factor(p->src_a), factor(p->dst_a));
                } else glDisable(GL_BLEND);
                /* the vertices */
                for (int a = 0; a < 8; a++) glDisableVertexAttribArray(a);
                glBindBuffer(GL_ARRAY_BUFFER, s->vbo_dyn);
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)s->n * 24), s->moved, GL_DYNAMIC_DRAW);
                glEnableVertexAttribArray(p->a_pos);
                glVertexAttribPointer(p->a_pos, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
                if (p->a_nrm >= 0) { glEnableVertexAttribArray(p->a_nrm); glVertexAttribPointer(p->a_nrm, 3, GL_FLOAT, GL_FALSE, 24, (void*)12); }
                glBindBuffer(GL_ARRAY_BUFFER, s->vbo_static);
                const size_t uvb = (size_t)s->n * 8;
                for (int k = 0; k < s->nuv; k++) {
                    const int src = s->uvsrc[k];
                    if (src < 8 && p->a_uv[src] >= 0) { glEnableVertexAttribArray(p->a_uv[src]); glVertexAttribPointer(p->a_uv[src], 2, GL_FLOAT, GL_FALSE, 0, (void*)(uvb * k)); }
                }
                if (s->color && p->a_col >= 0) { glEnableVertexAttribArray(p->a_col); glVertexAttribPointer(p->a_col, 4, GL_FLOAT, GL_FALSE, 0, (void*)(uvb * s->nuv)); }
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
                glDrawElements(GL_TRIANGLES, s->nidx, s->wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (void*)0);
            }
    }

    /* ---- SDL's state, back as it was */
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fb);
    glUseProgram((GLuint)prog);
    for (int a = 0; a < 8; a++) { if (attrib_on[a]) glEnableVertexAttribArray(a); else glDisableVertexAttribArray(a); }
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
    return ok;
}
