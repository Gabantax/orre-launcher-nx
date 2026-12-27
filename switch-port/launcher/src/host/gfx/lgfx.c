/* lgfx: SDL2's 2D renderer calls the launcher uses, on GL 3.3 core. See lgfx.h for what it keeps of SDL's behaviour. */
#include "lgfx.h"

#include <GL/glcorearb.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#if SDL_BYTEORDER != SDL_LIL_ENDIAN
#error "lgfx reads SDL's packed pixel formats as little-endian bytes"
#endif

/* ---------------------------------------------------------------- GL */

#define LGFX_GL(X) \
    X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLDELETEBUFFERSPROC, DeleteBuffers) X(PFNGLBINDBUFFERPROC, BindBuffer) \
    X(PFNGLBUFFERDATAPROC, BufferData) X(PFNGLBUFFERSUBDATAPROC, BufferSubData) \
    X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
    X(PFNGLGENTEXTURESPROC, GenTextures) X(PFNGLDELETETEXTURESPROC, DeleteTextures) X(PFNGLBINDTEXTUREPROC, BindTexture) \
    X(PFNGLACTIVETEXTUREPROC, ActiveTexture) X(PFNGLTEXIMAGE2DPROC, TexImage2D) X(PFNGLTEXSUBIMAGE2DPROC, TexSubImage2D) \
    X(PFNGLTEXPARAMETERIPROC, TexParameteri) X(PFNGLPIXELSTOREIPROC, PixelStorei) X(PFNGLBINDSAMPLERPROC, BindSampler) \
    X(PFNGLCREATESHADERPROC, CreateShader) X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLCOMPILESHADERPROC, CompileShader) \
    X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X(PFNGLDELETESHADERPROC, DeleteShader) \
    X(PFNGLCREATEPROGRAMPROC, CreateProgram) X(PFNGLATTACHSHADERPROC, AttachShader) \
    X(PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation) X(PFNGLBINDFRAGDATALOCATIONPROC, BindFragDataLocation) \
    X(PFNGLLINKPROGRAMPROC, LinkProgram) X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) \
    X(PFNGLDELETEPROGRAMPROC, DeleteProgram) X(PFNGLUSEPROGRAMPROC, UseProgram) \
    X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) X(PFNGLUNIFORM1IPROC, Uniform1i) X(PFNGLUNIFORM4FVPROC, Uniform4fv) \
    X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) X(PFNGLVIEWPORTPROC, Viewport) X(PFNGLSCISSORPROC, Scissor) \
    X(PFNGLENABLEPROC, Enable) X(PFNGLDISABLEPROC, Disable) X(PFNGLBLENDFUNCSEPARATEPROC, BlendFuncSeparate) \
    X(PFNGLBLENDEQUATIONSEPARATEPROC, BlendEquationSeparate) X(PFNGLCOLORMASKPROC, ColorMask) \
    X(PFNGLCLEARCOLORPROC, ClearColor) X(PFNGLCLEARPROC, Clear) X(PFNGLDRAWARRAYSPROC, DrawArrays) \
    X(PFNGLREADPIXELSPROC, ReadPixels)

typedef struct {
#define LGFX_PTR(type, name) type name;
    LGFX_GL(LGFX_PTR)
#undef LGFX_PTR
} Gl;

/* ---------------------------------------------------------------- the renderer */

typedef struct { float x, y; Uint8 c[4]; float u, v; } Vtx;   /* 20 bytes: a_pos, a_col (normalized), a_uv */

enum { CMD_DRAW, CMD_CLEAR };
typedef struct {
    int kind;
    LgfxTexture* tex;        /* NULL: the solid program */
    int blend;               /* SDL_BlendMode */
    int clipOn;
    int sc[4];               /* scissor, GL window coordinates */
    int vp[4];               /* viewport, GL window coordinates */
    float xf[4];             /* logical position -> clip space: xy scale, zw offset */
    float clear[4];
    int first, count;        /* vertices */
} Cmd;

/* a buffer is written again 3 presents after its last use: the GPU is done with it by then (gldk polls its fences, so the write
 * is a plain copy; a busy one would cost two full barriers and a GPU copy). 32 cover ~10 flushes a frame (each 3D stage flushes). */
enum { NVBO = 32, VBO_AGE = 3 };

struct LgfxTexture {
    LgfxRenderer* r;
    GLuint name;
    Uint32 format;
    int access, w, h;
    Uint8 mod[4];
    SDL_BlendMode blend;
    SDL_ScaleMode scale;
    int queued;   /* a draw in the queue reads it */
    LgfxTexture *prev, *next;
};

struct LgfxRenderer {
    LgfxPlatform p;
    Gl gl;
    GLuint prog[2];   /* 0 solid, 1 textured */
    GLint xfLoc[2];
    float xfSet[2][4];
    GLuint vao, vbo[NVBO];
    size_t vboCap[NVBO];
    unsigned vboFrame[NVBO];
    int vboUsed[NVBO], nvbo;
    Vtx* v;
    int nv, capv;
    Cmd* cmd;
    int ncmd, capcmd;
    Uint8 draw[4];
    SDL_BlendMode drawBlend;
    int logW, logH;
    float scale;
    SDL_Rect view;       /* the viewport in output pixels, top-left origin */
    int vp[4];
    float xf[4];
    int clipOn;
    SDL_Rect clip;       /* logical */
    unsigned frame;
    LgfxTexture* textures;
    LgfxStats st;
};

static LgfxRenderer* g_cur;   /* lgfx_GL_GetProcAddress's */

#define GL (r->gl)

static void view_update(LgfxRenderer* r)
{
    const int W = r->p.width, H = r->p.height;
    r->scale = 1.0f;
    r->view = (SDL_Rect){0, 0, W, H};
    if (r->logW > 0 && r->logH > 0) {   /* SDL2's UpdateLogicalSize, letterbox */
        const float want = (float)r->logW / r->logH, real = (float)W / H;
        if (fabsf(want - real) < 0.0001f) {
            r->scale = (float)W / r->logW;
        } else if (want > real) {
            r->scale = (float)W / r->logW;
            r->view.h = (int)floorf(r->logH * r->scale);
            r->view.y = (H - r->view.h) / 2;
        } else {
            r->scale = (float)H / r->logH;
            r->view.w = (int)floorf(r->logW * r->scale);
            r->view.x = (W - r->view.w) / 2;
        }
    }
    r->vp[0] = r->view.x;
    r->vp[1] = H - (r->view.y + r->view.h);
    r->vp[2] = r->view.w;
    r->vp[3] = r->view.h;
    r->xf[0] = 2.0f * r->scale / (r->view.w > 0 ? r->view.w : 1);
    r->xf[1] = -2.0f * r->scale / (r->view.h > 0 ? r->view.h : 1);
    r->xf[2] = -1.0f;
    r->xf[3] = 1.0f;
}

/* the clip rect (logical) as a GL scissor box, as SDL2 scales it */
static void scissor_of(const LgfxRenderer* r, int sc[4])
{
    int x = r->view.x + (int)floorf(r->clip.x * r->scale), y = r->view.y + (int)floorf(r->clip.y * r->scale);
    int w = (int)ceilf(r->clip.w * r->scale), h = (int)ceilf(r->clip.h * r->scale);
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    sc[0] = x;
    sc[1] = r->p.height - (y + h);
    sc[2] = w;
    sc[3] = h;
}

static int grow(void** p, int* cap, int need, size_t size)
{
    if (need <= *cap) return 1;
    int n = *cap ? *cap : 256;
    while (n < need) n *= 2;
    void* q = realloc(*p, (size_t)n * size);
    if (!q) return 0;
    *p = q;
    *cap = n;
    return 1;
}

/* n vertices drawn with this texture and blend mode, under the current clip and view */
static Vtx* push(LgfxRenderer* r, LgfxTexture* tex, int blend, int n)
{
    if (n <= 0) return NULL;
    if (!grow((void**)&r->v, &r->capv, r->nv + n, sizeof(Vtx))) return NULL;
    Cmd c;
    memset(&c, 0, sizeof c);
    c.kind = CMD_DRAW;
    c.tex = tex;
    c.blend = blend;
    c.clipOn = r->clipOn;
    if (c.clipOn) scissor_of(r, c.sc);
    memcpy(c.vp, r->vp, sizeof c.vp);
    memcpy(c.xf, r->xf, sizeof c.xf);
    Cmd* last = r->ncmd ? &r->cmd[r->ncmd - 1] : NULL;
    if (last && last->kind == CMD_DRAW && last->tex == tex && last->blend == blend && last->clipOn == c.clipOn &&
        (!c.clipOn || !memcmp(last->sc, c.sc, sizeof c.sc)) && !memcmp(last->vp, c.vp, sizeof c.vp) && !memcmp(last->xf, c.xf, sizeof c.xf) &&
        last->first + last->count == r->nv) {
        last->count += n;
    } else {
        if (!grow((void**)&r->cmd, &r->capcmd, r->ncmd + 1, sizeof(Cmd))) return NULL;
        c.first = r->nv;
        c.count = n;
        r->cmd[r->ncmd++] = c;
    }
    if (tex) tex->queued = 1;
    Vtx* out = r->v + r->nv;
    r->nv += n;
    return out;
}

static void blend_set(LgfxRenderer* r, int mode)
{
    if (mode == SDL_BLENDMODE_NONE) { GL.Disable(GL_BLEND); return; }
    GL.Enable(GL_BLEND);
    switch (mode) {
        case SDL_BLENDMODE_ADD:
            GL.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
            break;
        case SDL_BLENDMODE_MOD:
            GL.BlendFuncSeparate(GL_ZERO, GL_SRC_COLOR, GL_ZERO, GL_ONE);
            break;
        case SDL_BLENDMODE_MUL:
            GL.BlendFuncSeparate(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            break;
        default:   /* SDL_BLENDMODE_BLEND */
            GL.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            break;
    }
    GL.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
}

/* a vertex buffer the GPU is done with, holding at least `bytes` */
static GLuint vbo_take(LgfxRenderer* r, size_t bytes)
{
    int pick = -1;
    for (int i = 0; i < r->nvbo && pick < 0; i++)
        if (!r->vboUsed[i] || r->frame - r->vboFrame[i] >= VBO_AGE) pick = i;
    if (pick < 0 && r->nvbo < NVBO) {
        pick = r->nvbo++;
        GL.GenBuffers(1, &r->vbo[pick]);
        r->vboCap[pick] = 0;
    }
    if (pick < 0) {   /* all in use (many flushes a frame): the oldest; correct, but may make the GPU copy */
        pick = 0;
        for (int i = 1; i < r->nvbo; i++)
            if (r->vboFrame[i] < r->vboFrame[pick]) pick = i;
    }
    GL.BindBuffer(GL_ARRAY_BUFFER, r->vbo[pick]);
    if (r->vboCap[pick] < bytes) {
        size_t cap = 64 * 1024;
        while (cap < bytes) cap *= 2;
        GL.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)cap, NULL, GL_STREAM_DRAW);
        r->vboCap[pick] = cap;
    }
    r->vboUsed[pick] = 1;
    r->vboFrame[pick] = r->frame;
    return r->vbo[pick];
}

static void flush(LgfxRenderer* r)
{
    if (!r->ncmd) return;
    GL.BindFramebuffer(GL_FRAMEBUFFER, r->p.fbo);
    GL.Disable(GL_DEPTH_TEST);
    GL.Disable(GL_CULL_FACE);
    GL.Disable(GL_STENCIL_TEST);
    GL.Disable(GL_POLYGON_OFFSET_FILL);
    GL.Disable(GL_SCISSOR_TEST);
    GL.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    GL.ActiveTexture(GL_TEXTURE0);
    GL.BindSampler(0, 0);
    GL.BindVertexArray(r->vao);
    if (r->nv) {
        vbo_take(r, (size_t)r->nv * sizeof(Vtx));
        GL.BufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)((size_t)r->nv * sizeof(Vtx)), r->v);
        GL.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (const void*)offsetof(Vtx, x));
        GL.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (const void*)offsetof(Vtx, c));
        GL.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (const void*)offsetof(Vtx, u));
    }
    /* what is set within this flush (-1: not yet) */
    int prog = -1, blend = -1, scissorOn = 0, vp[4] = {-1, -1, -1, -1}, sc[4] = {-1, -1, -1, -1};
    GLuint tex = (GLuint)-1;
    for (int i = 0; i < r->ncmd; i++) {
        const Cmd* c = &r->cmd[i];
        if (c->kind == CMD_CLEAR) {   /* the whole output: no scissor */
            if (scissorOn) { GL.Disable(GL_SCISSOR_TEST); scissorOn = 0; }
            GL.ClearColor(c->clear[0], c->clear[1], c->clear[2], c->clear[3]);
            GL.Clear(GL_COLOR_BUFFER_BIT);
            continue;
        }
        if (memcmp(vp, c->vp, sizeof vp)) { memcpy(vp, c->vp, sizeof vp); GL.Viewport(vp[0], vp[1], vp[2], vp[3]); }
        if (c->clipOn != scissorOn) { if (c->clipOn) GL.Enable(GL_SCISSOR_TEST); else GL.Disable(GL_SCISSOR_TEST); scissorOn = c->clipOn; }
        if (c->clipOn && memcmp(sc, c->sc, sizeof sc)) { memcpy(sc, c->sc, sizeof sc); GL.Scissor(sc[0], sc[1], sc[2], sc[3]); }
        if (c->blend != blend) { blend_set(r, c->blend); blend = c->blend; }
        const int want = c->tex ? 1 : 0;
        if (want != prog) { GL.UseProgram(r->prog[want]); prog = want; }
        if (memcmp(r->xfSet[want], c->xf, sizeof c->xf)) {
            memcpy(r->xfSet[want], c->xf, sizeof c->xf);
            GL.Uniform4fv(r->xfLoc[want], 1, c->xf);
        }
        if (c->tex && c->tex->name != tex) { tex = c->tex->name; GL.BindTexture(GL_TEXTURE_2D, tex); }
        GL.DrawArrays(GL_TRIANGLES, c->first, c->count);
        r->st.draws++;
    }
    if (scissorOn) GL.Disable(GL_SCISSOR_TEST);
    GL.BindVertexArray(0);
    GL.BindBuffer(GL_ARRAY_BUFFER, 0);
    for (int i = 0; i < r->ncmd; i++)
        if (r->cmd[i].tex) r->cmd[i].tex->queued = 0;
    r->st.flushes++;
    r->st.vertices += (unsigned)r->nv;
    r->nv = r->ncmd = 0;
}

/* ---------------------------------------------------------------- shaders */

static const char VS[] =
    "#version 330 core\n"
    "uniform vec4 u_xf;\n"
    "in vec2 a_pos;\n"
    "in vec4 a_col;\n"
    "in vec2 a_uv;\n"
    "out vec4 v_col;\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "  v_col = a_col;\n"
    "  v_uv = a_uv;\n"
    "  gl_Position = vec4(a_pos * u_xf.xy + u_xf.zw, 0.0, 1.0);\n"
    "}\n";
static const char FS_SOLID[] =
    "#version 330 core\n"
    "in vec4 v_col;\n"
    "out vec4 o_color;\n"
    "void main() {\n"
    "  o_color = v_col;\n"
    "}\n";
static const char FS_TEX[] =
    "#version 330 core\n"
    "uniform sampler2D u_tex;\n"
    "in vec4 v_col;\n"
    "in vec2 v_uv;\n"
    "out vec4 o_color;\n"
    "void main() {\n"
    "  o_color = texture(u_tex, v_uv) * v_col;\n"
    "}\n";

static GLuint shader(LgfxRenderer* r, GLenum type, const char* src)
{
    GLuint s = GL.CreateShader(type);
    GL.ShaderSource(s, 1, &src, NULL);
    GL.CompileShader(s);
    GLint ok = 0;
    GL.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = "";
        GL.GetShaderInfoLog(s, sizeof log, NULL, log);
        SDL_SetError("lgfx: shader: %s", log);
        GL.DeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint program(LgfxRenderer* r, const char* fs_src)
{
    GLuint vs = shader(r, GL_VERTEX_SHADER, VS), fs = shader(r, GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) return 0;
    GLuint p = GL.CreateProgram();
    GL.AttachShader(p, vs);
    GL.AttachShader(p, fs);
    GL.BindAttribLocation(p, 0, "a_pos");
    GL.BindAttribLocation(p, 1, "a_col");
    GL.BindAttribLocation(p, 2, "a_uv");
    GL.BindFragDataLocation(p, 0, "o_color");
    GL.LinkProgram(p);
    GL.DeleteShader(vs);
    GL.DeleteShader(fs);
    GLint ok = 0;
    GL.GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512] = "";
        GL.GetProgramInfoLog(p, sizeof log, NULL, log);
        SDL_SetError("lgfx: program: %s", log);
        GL.DeleteProgram(p);
        return 0;
    }
    return p;
}

/* ---------------------------------------------------------------- renderer */

LgfxRenderer* lgfx_CreateRendererOn(const LgfxPlatform* platform)
{
    if (!platform || !platform->getProc || platform->width <= 0 || platform->height <= 0) {
        SDL_SetError("lgfx: no platform");
        return NULL;
    }
    LgfxRenderer* r = calloc(1, sizeof *r);
    if (!r) { SDL_OutOfMemory(); return NULL; }
    r->p = *platform;
#define LGFX_GET(type, name) \
    if (!(r->gl.name = (type)platform->getProc("gl" #name))) { SDL_SetError("lgfx: no gl" #name); free(r); return NULL; }
    LGFX_GL(LGFX_GET)
#undef LGFX_GET
    r->prog[0] = program(r, FS_SOLID);
    r->prog[1] = r->prog[0] ? program(r, FS_TEX) : 0;
    if (!r->prog[1]) {
        if (r->prog[0]) GL.DeleteProgram(r->prog[0]);
        free(r);
        return NULL;
    }
    for (int i = 0; i < 2; i++) {
        r->xfLoc[i] = GL.GetUniformLocation(r->prog[i], "u_xf");
        memset(r->xfSet[i], 0, sizeof r->xfSet[i]);
        GL.UseProgram(r->prog[i]);
        GL.Uniform4fv(r->xfLoc[i], 1, r->xfSet[i]);
        if (i == 1) GL.Uniform1i(GL.GetUniformLocation(r->prog[1], "u_tex"), 0);
    }
    GL.UseProgram(0);
    GL.GenVertexArrays(1, &r->vao);
    GL.BindVertexArray(r->vao);
    for (GLuint a = 0; a < 3; a++) GL.EnableVertexAttribArray(a);
    GL.BindVertexArray(0);
    r->draw[0] = r->draw[1] = r->draw[2] = 0;
    r->draw[3] = 255;
    r->drawBlend = SDL_BLENDMODE_NONE;
    view_update(r);
    g_cur = r;
    return r;
}

void lgfx_DestroyRenderer(LgfxRenderer* r)
{
    if (!r) return;
    while (r->textures) lgfx_DestroyTexture(r->textures);
    r->ncmd = r->nv = 0;
    GL.DeleteProgram(r->prog[0]);
    GL.DeleteProgram(r->prog[1]);
    GL.DeleteVertexArrays(1, &r->vao);
    if (r->nvbo) GL.DeleteBuffers(r->nvbo, r->vbo);
    if (r->p.shutdown) r->p.shutdown(r->p.user);
    free(r->v);
    free(r->cmd);
    if (g_cur == r) g_cur = NULL;
    free(r);
}

int lgfx_GetRendererOutputSize(LgfxRenderer* r, int* w, int* h)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    if (w) *w = r->p.width;
    if (h) *h = r->p.height;
    return 0;
}

int lgfx_RenderSetLogicalSize(LgfxRenderer* r, int w, int h)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    r->logW = w > 0 && h > 0 ? w : 0;
    r->logH = w > 0 && h > 0 ? h : 0;
    view_update(r);
    return 0;
}

int lgfx_RenderSetClipRect(LgfxRenderer* r, const SDL_Rect* rect)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    r->clipOn = rect != NULL;
    if (rect) r->clip = *rect;
    return 0;
}

int lgfx_SetRenderDrawColor(LgfxRenderer* r, Uint8 red, Uint8 green, Uint8 blue, Uint8 alpha)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    r->draw[0] = red; r->draw[1] = green; r->draw[2] = blue; r->draw[3] = alpha;
    return 0;
}

int lgfx_SetRenderDrawBlendMode(LgfxRenderer* r, SDL_BlendMode mode)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    r->drawBlend = mode;
    return 0;
}

int lgfx_RenderClear(LgfxRenderer* r)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    if (!grow((void**)&r->cmd, &r->capcmd, r->ncmd + 1, sizeof(Cmd))) return SDL_OutOfMemory();
    Cmd* c = &r->cmd[r->ncmd++];
    memset(c, 0, sizeof *c);
    c->kind = CMD_CLEAR;
    for (int k = 0; k < 4; k++) c->clear[k] = r->draw[k] / 255.0f;
    return 0;
}

static void quad(Vtx* v, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const Uint8 c[4])
{
    /* two triangles: (x0,y0) (x1,y0) (x1,y1), (x0,y0) (x1,y1) (x0,y1) */
    const float px[6] = {x0, x1, x1, x0, x1, x0}, py[6] = {y0, y0, y1, y0, y1, y1};
    const float pu[6] = {u0, u1, u1, u0, u1, u0}, pv[6] = {v0, v0, v1, v0, v1, v1};
    for (int i = 0; i < 6; i++) {
        v[i].x = px[i]; v[i].y = py[i]; v[i].u = pu[i]; v[i].v = pv[i];
        memcpy(v[i].c, c, 4);
    }
}

int lgfx_RenderFillRectsF(LgfxRenderer* r, const SDL_FRect* rects, int count)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    if (!rects || count <= 0) return 0;
    Vtx* v = push(r, NULL, r->drawBlend, 6 * count);
    if (!v) return SDL_OutOfMemory();
    for (int i = 0; i < count; i++)
        quad(v + 6 * i, rects[i].x, rects[i].y, rects[i].x + rects[i].w, rects[i].y + rects[i].h, 0, 0, 0, 0, r->draw);
    return 0;
}

int lgfx_RenderFillRectF(LgfxRenderer* r, const SDL_FRect* rect)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    if (rect) return lgfx_RenderFillRectsF(r, rect, 1);
    const SDL_FRect all = {0, 0, r->view.w / r->scale, r->view.h / r->scale};   /* NULL: the whole viewport */
    return lgfx_RenderFillRectsF(r, &all, 1);
}

/* 1-pixel lines (logical) as quads through the pixels' centres, ends included */
int lgfx_RenderDrawLinesF(LgfxRenderer* r, const SDL_FPoint* pts, int count)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    if (!pts || count <= 0) return 0;
    if (count == 1) {
        const SDL_FRect dot = {pts[0].x, pts[0].y, 1, 1};
        return lgfx_RenderFillRectsF(r, &dot, 1);
    }
    Vtx* v = push(r, NULL, r->drawBlend, 6 * (count - 1));
    if (!v) return SDL_OutOfMemory();
    for (int i = 0; i + 1 < count; i++, v += 6) {
        const float ax = pts[i].x + 0.5f, ay = pts[i].y + 0.5f, bx = pts[i + 1].x + 0.5f, by = pts[i + 1].y + 0.5f;
        float dx = bx - ax, dy = by - ay;
        const float len = sqrtf(dx * dx + dy * dy);
        if (len > 0) { dx /= len; dy /= len; } else { dx = 1; dy = 0; }
        const float ex = dx * 0.5f, ey = dy * 0.5f, nx = -dy * 0.5f, ny = dx * 0.5f;
        const float x[4] = {ax - ex + nx, bx + ex + nx, bx + ex - nx, ax - ex - nx};
        const float y[4] = {ay - ey + ny, by + ey + ny, by + ey - ny, ay - ey - ny};
        static const int k[6] = {0, 1, 2, 0, 2, 3};
        for (int j = 0; j < 6; j++) {
            v[j].x = x[k[j]]; v[j].y = y[k[j]]; v[j].u = v[j].v = 0;
            memcpy(v[j].c, r->draw, 4);
        }
    }
    return 0;
}

/* the source rectangle clipped to the texture, in texture coordinates; 0: nothing to draw */
static int src_uv(const LgfxTexture* t, const SDL_Rect* src, float uv[4])
{
    SDL_Rect s = {0, 0, t->w, t->h};
    if (src) {
        const SDL_Rect all = {0, 0, t->w, t->h};
        if (!SDL_IntersectRect(src, &all, &s)) return 0;
    }
    uv[0] = (float)s.x / t->w;
    uv[1] = (float)s.y / t->h;
    uv[2] = (float)(s.x + s.w) / t->w;
    uv[3] = (float)(s.y + s.h) / t->h;
    return 1;
}

int lgfx_RenderCopyExF(LgfxRenderer* r, LgfxTexture* t, const SDL_Rect* src, const SDL_FRect* dst, double angle,
                       const SDL_FPoint* center, SDL_RendererFlip flip)
{
    if (!r || !t) return SDL_SetError("lgfx: no renderer or texture");
    float uv[4];
    if (!src_uv(t, src, uv)) return 0;
    const SDL_FRect d = dst ? *dst : (SDL_FRect){0, 0, r->view.w / r->scale, r->view.h / r->scale};
    if (flip & SDL_FLIP_HORIZONTAL) { const float s = uv[0]; uv[0] = uv[2]; uv[2] = s; }
    if (flip & SDL_FLIP_VERTICAL) { const float s = uv[1]; uv[1] = uv[3]; uv[3] = s; }
    Vtx* v = push(r, t, t->blend, 6);
    if (!v) return SDL_OutOfMemory();
    quad(v, d.x, d.y, d.x + d.w, d.y + d.h, uv[0], uv[1], uv[2], uv[3], t->mod);
    if (angle != 0.0) {   /* clockwise on the screen (y down), around the centre (relative to dst; NULL: its middle) */
        const float cx = d.x + (center ? center->x : d.w / 2), cy = d.y + (center ? center->y : d.h / 2);
        const double a = angle * (3.14159265358979323846 / 180.0);
        const float c = (float)cos(a), s = (float)sin(a);
        for (int i = 0; i < 6; i++) {
            const float x = v[i].x - cx, y = v[i].y - cy;
            v[i].x = cx + x * c - y * s;
            v[i].y = cy + x * s + y * c;
        }
    }
    return 0;
}

int lgfx_RenderCopyF(LgfxRenderer* r, LgfxTexture* t, const SDL_Rect* src, const SDL_FRect* dst)
{
    return lgfx_RenderCopyExF(r, t, src, dst, 0.0, NULL, SDL_FLIP_NONE);
}

int lgfx_RenderGeometry(LgfxRenderer* r, LgfxTexture* t, const SDL_Vertex* vs, int nv, const int* idx, int ni)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    if (!vs || nv <= 0) return 0;
    const int n = idx ? ni - ni % 3 : nv - nv % 3;
    if (n <= 0) return 0;
    if (idx)
        for (int i = 0; i < n; i++)
            if (idx[i] < 0 || idx[i] >= nv) return SDL_SetError("lgfx: RenderGeometry index %d out of range", idx[i]);
    Vtx* v = push(r, t, t ? t->blend : r->drawBlend, n);   /* (per-vertex colour only: SDL2 ignores the texture's mods here) */
    if (!v) return SDL_OutOfMemory();
    for (int i = 0; i < n; i++) {
        const SDL_Vertex* s = &vs[idx ? idx[i] : i];
        v[i].x = s->position.x;
        v[i].y = s->position.y;
        v[i].c[0] = s->color.r; v[i].c[1] = s->color.g; v[i].c[2] = s->color.b; v[i].c[3] = s->color.a;
        v[i].u = t ? s->tex_coord.x : 0;
        v[i].v = t ? s->tex_coord.y : 0;
    }
    return 0;
}

int lgfx_RenderFlush(LgfxRenderer* r)
{
    if (!r) return SDL_SetError("lgfx: no renderer");
    flush(r);
    return 0;
}

void lgfx_RenderPresent(LgfxRenderer* r)
{
    if (!r) return;
    flush(r);
    if (r->p.present) r->p.present(r->p.user);
    r->frame++;
    r->st.frames++;
}

int lgfx_RenderReadPixels(LgfxRenderer* r, const SDL_Rect* rect, Uint32 format, void* pixels, int pitch)
{
    if (!r || !pixels) return SDL_SetError("lgfx: no renderer or pixels");
    if (format != SDL_PIXELFORMAT_ABGR8888 && format != SDL_PIXELFORMAT_ARGB8888)
        return SDL_SetError("lgfx: RenderReadPixels into a format other than RGBA32 / ARGB8888");
    SDL_Rect a = r->view;   /* SDL2: the viewport, intersected with rect */
    if (rect && !SDL_IntersectRect(rect, &r->view, &a)) return 0;
    flush(r);
    Uint8* tmp = malloc((size_t)a.w * a.h * 4);
    if (!tmp) return SDL_OutOfMemory();
    GL.BindFramebuffer(GL_FRAMEBUFFER, r->p.fbo);
    GL.PixelStorei(GL_PACK_ALIGNMENT, 4);
    GL.PixelStorei(GL_PACK_ROW_LENGTH, 0);
    GL.ReadPixels(a.x, r->p.height - (a.y + a.h), a.w, a.h, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
    for (int y = 0; y < a.h; y++) {   /* GL's rows run bottom up */
        const Uint8* s = tmp + (size_t)(a.h - 1 - y) * a.w * 4;
        Uint8* d = (Uint8*)pixels + (size_t)y * pitch;
        if (format == SDL_PIXELFORMAT_ABGR8888) {
            memcpy(d, s, (size_t)a.w * 4);
        } else {
            for (int x = 0; x < a.w; x++) { d[4 * x] = s[4 * x + 2]; d[4 * x + 1] = s[4 * x + 1]; d[4 * x + 2] = s[4 * x]; d[4 * x + 3] = s[4 * x + 3]; }
        }
    }
    free(tmp);
    return 0;
}

LgfxStats lgfx_TakeStats(LgfxRenderer* r)
{
    LgfxStats s = {0, 0, 0, 0};
    if (!r) return s;
    s = r->st;
    memset(&r->st, 0, sizeof r->st);
    return s;
}

/* ---------------------------------------------------------------- textures */

static void filter_set(LgfxRenderer* r, SDL_ScaleMode m)
{
    const GLint f = m == SDL_ScaleModeNearest ? GL_NEAREST : GL_LINEAR;
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, f);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f);
}

LgfxTexture* lgfx_CreateTexture(LgfxRenderer* r, Uint32 format, int access, int w, int h)
{
    if (!r) { SDL_SetError("lgfx: no renderer"); return NULL; }
    if (w <= 0 || h <= 0) { SDL_SetError("lgfx: texture size %dx%d", w, h); return NULL; }
    if (format != SDL_PIXELFORMAT_ABGR8888 && format != SDL_PIXELFORMAT_ARGB8888 && format != SDL_PIXELFORMAT_XRGB8888 &&
        format != SDL_PIXELFORMAT_XBGR8888) {
        SDL_SetError("lgfx: texture format %s", SDL_GetPixelFormatName(format));
        return NULL;
    }
    LgfxTexture* t = calloc(1, sizeof *t);
    if (!t) { SDL_OutOfMemory(); return NULL; }
    t->r = r;
    t->format = format;
    t->access = access;
    t->w = w;
    t->h = h;
    t->mod[0] = t->mod[1] = t->mod[2] = t->mod[3] = 255;
    t->blend = SDL_BLENDMODE_NONE;   /* (SDL2 2.32 SDL_CreateTexture: calloc'd, none; SDL3 differs) */
    const char* q = SDL_GetHint(SDL_HINT_RENDER_SCALE_QUALITY);   /* SDL2: "0"/"nearest", "1"/"linear", "2"/"best" */
    t->scale = !q || !*q || !SDL_strcasecmp(q, "0") || !SDL_strcasecmp(q, "nearest") ? SDL_ScaleModeNearest : SDL_ScaleModeLinear;
    GL.GenTextures(1, &t->name);
    GL.BindTexture(GL_TEXTURE_2D, t->name);
    filter_set(r, t->scale);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    GL.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    GL.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    t->next = r->textures;
    if (r->textures) r->textures->prev = t;
    r->textures = t;
    return t;
}

/* a draw still queued reads it: those go out before it changes (SDL does the same) */
static void before_change(LgfxTexture* t)
{
    if (t->queued) flush(t->r);
}

void lgfx_DestroyTexture(LgfxTexture* t)
{
    if (!t) return;
    LgfxRenderer* r = t->r;
    before_change(t);
    GL.DeleteTextures(1, &t->name);
    if (t->prev) t->prev->next = t->next; else r->textures = t->next;
    if (t->next) t->next->prev = t->prev;
    free(t);
}

int lgfx_UpdateTexture(LgfxTexture* t, const SDL_Rect* rect, const void* pixels, int pitch)
{
    if (!t || !pixels) return SDL_SetError("lgfx: no texture or pixels");
    LgfxRenderer* r = t->r;
    SDL_Rect a = {0, 0, t->w, t->h};
    if (rect) {
        const SDL_Rect all = a;
        if (!SDL_IntersectRect(rect, &all, &a)) return 0;
    }
    if (pitch < a.w * 4) return SDL_SetError("lgfx: pitch %d for %d pixels", pitch, a.w);
    before_change(t);
    Uint8* conv = NULL;
    const void* src = pixels;
    int row = pitch / 4;
    if (t->format != SDL_PIXELFORMAT_ABGR8888 || pitch % 4) {   /* to R, G, B, A bytes */
        conv = malloc((size_t)a.w * a.h * 4);
        if (!conv) return SDL_OutOfMemory();
        const int bgr = t->format == SDL_PIXELFORMAT_ARGB8888 || t->format == SDL_PIXELFORMAT_XRGB8888;
        const int opaque = t->format == SDL_PIXELFORMAT_XRGB8888 || t->format == SDL_PIXELFORMAT_XBGR8888;
        for (int y = 0; y < a.h; y++) {
            const Uint8* s = (const Uint8*)pixels + (size_t)y * pitch;
            Uint8* d = conv + (size_t)y * a.w * 4;
            for (int x = 0; x < a.w; x++) {
                d[4 * x] = s[4 * x + (bgr ? 2 : 0)];
                d[4 * x + 1] = s[4 * x + 1];
                d[4 * x + 2] = s[4 * x + (bgr ? 0 : 2)];
                d[4 * x + 3] = opaque ? 255 : s[4 * x + 3];
            }
        }
        src = conv;
        row = a.w;
    }
    GL.ActiveTexture(GL_TEXTURE0);
    GL.BindTexture(GL_TEXTURE_2D, t->name);
    GL.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    GL.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    GL.PixelStorei(GL_UNPACK_ROW_LENGTH, row == a.w ? 0 : row);
    GL.TexSubImage2D(GL_TEXTURE_2D, 0, a.x, a.y, a.w, a.h, GL_RGBA, GL_UNSIGNED_BYTE, src);
    GL.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    free(conv);
    return 0;
}

int lgfx_QueryTexture(LgfxTexture* t, Uint32* format, int* access, int* w, int* h)
{
    if (!t) return SDL_SetError("lgfx: no texture");
    if (format) *format = t->format;
    if (access) *access = t->access;
    if (w) *w = t->w;
    if (h) *h = t->h;
    return 0;
}

int lgfx_SetTextureAlphaMod(LgfxTexture* t, Uint8 alpha)
{
    if (!t) return SDL_SetError("lgfx: no texture");
    t->mod[3] = alpha;
    return 0;
}

int lgfx_SetTextureColorMod(LgfxTexture* t, Uint8 red, Uint8 green, Uint8 blue)
{
    if (!t) return SDL_SetError("lgfx: no texture");
    t->mod[0] = red; t->mod[1] = green; t->mod[2] = blue;
    return 0;
}

int lgfx_SetTextureBlendMode(LgfxTexture* t, SDL_BlendMode mode)
{
    if (!t) return SDL_SetError("lgfx: no texture");
    t->blend = mode;
    return 0;
}

int lgfx_SetTextureScaleMode(LgfxTexture* t, SDL_ScaleMode mode)
{
    if (!t) return SDL_SetError("lgfx: no texture");
    if (t->scale == mode) return 0;
    LgfxRenderer* r = t->r;
    before_change(t);
    t->scale = mode;
    GL.ActiveTexture(GL_TEXTURE0);
    GL.BindTexture(GL_TEXTURE_2D, t->name);
    filter_set(r, mode);
    return 0;
}

/* ---------------------------------------------------------------- GL access */

int lgfx_GL_BindTexture(LgfxTexture* t, float* tw, float* th)
{
    if (!t) return SDL_SetError("lgfx: no texture");
    LgfxRenderer* r = t->r;
    flush(r);
    GL.BindTexture(GL_TEXTURE_2D, t->name);
    if (tw) *tw = 1.0f;
    if (th) *th = 1.0f;
    return 0;
}

int lgfx_GL_UnbindTexture(LgfxTexture* t)
{
    if (!t) return SDL_SetError("lgfx: no texture");
    LgfxRenderer* r = t->r;
    GL.BindTexture(GL_TEXTURE_2D, 0);
    return 0;
}

unsigned lgfx_GL_TextureName(LgfxTexture* t) { return t ? t->name : 0; }
int lgfx_TextureQueued(const LgfxTexture* t) { return t && t->queued; }

void* lgfx_GL_GetProcAddress(const char* name) { return g_cur && name ? g_cur->p.getProc(name) : NULL; }

SDL_bool lgfx_GL_ExtensionSupported(const char* name)
{
    return g_cur && g_cur->p.extension && name && g_cur->p.extension(g_cur->p.user, name) ? SDL_TRUE : SDL_FALSE;
}

/* ---------------------------------------------------------------- the platforms */

static unsigned g_cacheHeapMiB;
static const char* g_cacheDir;
void lgfx_SetDeviceOptions(const char* cacheDir, unsigned heapMiB)
{
    g_cacheDir = cacheDir;
    g_cacheHeapMiB = heapMiB;
}

static int want_vsync(Uint32 flags)
{
    return (flags & SDL_RENDERER_PRESENTVSYNC) || SDL_GetHintBoolean(SDL_HINT_RENDER_VSYNC, SDL_FALSE);
}

#ifdef __SWITCH__
/* gfx/gldk_glue.cpp */
int lgfx_gldk_init(int w, int h, int vsync, unsigned heapMiB, const char* cacheDir);
void* lgfx_gldk_get_proc(const char* name);
void lgfx_gldk_present(void* user);
void lgfx_gldk_shutdown(void* user);
int lgfx_gldk_extension(void* user, const char* name);

LgfxRenderer* lgfx_CreateRenderer(SDL_Window* window, int index, Uint32 flags)
{
    (void)index;
    int w = 1280, h = 720;
    if (window) SDL_GetWindowSize(window, &w, &h);
    if (!lgfx_gldk_init(w, h, want_vsync(flags), g_cacheHeapMiB ? g_cacheHeapMiB : 256, g_cacheDir)) {
        SDL_SetError("lgfx: gldk did not start");
        return NULL;
    }
    LgfxPlatform p = {lgfx_gldk_get_proc, lgfx_gldk_present, lgfx_gldk_shutdown, lgfx_gldk_extension, NULL, w, h, 0};
    LgfxRenderer* r = lgfx_CreateRendererOn(&p);
    if (!r) lgfx_gldk_shutdown(NULL);
    return r;
}
#else
/* an SDL window made with SDL_WINDOW_OPENGL: a GL 3.3 core context on it */
typedef struct { SDL_Window* win; SDL_GLContext ctx; } SdlGl;
static void* sdl_get_proc(const char* name) { return SDL_GL_GetProcAddress(name); }
static void sdl_present(void* user) { SDL_GL_SwapWindow(((SdlGl*)user)->win); }
static void sdl_shutdown(void* user)
{
    SdlGl* s = user;
    SDL_GL_DeleteContext(s->ctx);
    free(s);
}
static int sdl_extension(void* user, const char* name) { (void)user; return SDL_GL_ExtensionSupported(name); }

LgfxRenderer* lgfx_CreateRenderer(SDL_Window* window, int index, Uint32 flags)
{
    (void)index;
    (void)g_cacheDir;
    if (!window) { SDL_SetError("lgfx: no window"); return NULL; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SdlGl* s = calloc(1, sizeof *s);
    if (!s) { SDL_OutOfMemory(); return NULL; }
    s->win = window;
    s->ctx = SDL_GL_CreateContext(window);
    if (!s->ctx) { free(s); return NULL; }
    SDL_GL_SetSwapInterval(want_vsync(flags) ? 1 : 0);
    LgfxPlatform p = {sdl_get_proc, sdl_present, sdl_shutdown, sdl_extension, s, 0, 0, 0};
    SDL_GL_GetDrawableSize(window, &p.width, &p.height);
    LgfxRenderer* r = lgfx_CreateRendererOn(&p);
    if (!r) sdl_shutdown(s);
    return r;
}
#endif
