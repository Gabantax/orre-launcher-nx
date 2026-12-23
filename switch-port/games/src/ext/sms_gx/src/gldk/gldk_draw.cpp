// gldk: GL state, draws, clears, blits, pixel readback, GL queries and the table of entry points. See gldk.h.
#include <set>
#include <stdlib.h>
#include <switch.h>

#include <algorithm>

#include "gldk_gl.h"

namespace gldk {

namespace {

// ------------------------------------------------------------------ state

void x_glEnable(GLenum cap);

bool* capFlag(GLenum cap) {
    switch (cap) {
        case GL_BLEND: return &S.blend;
        case GL_DEPTH_TEST: return &S.depthTest;
        case GL_CULL_FACE: return &S.cull;
        case GL_SCISSOR_TEST: return &S.scissor;
        case GL_COLOR_LOGIC_OP: return &S.logicOp;
        case GL_DEPTH_CLAMP: return &S.depthClamp;
        case GL_STENCIL_TEST: return &S.stencil;
        case GL_POLYGON_OFFSET_FILL: return &S.polyFill;
        case GL_POLYGON_OFFSET_LINE: return &S.polyLine;
        case GL_POLYGON_OFFSET_POINT: return &S.polyPoint;
        default: return nullptr;
    }
}

void setCap(GLenum cap, bool on) {
    if (bool* f = capFlag(cap)) {
        *f = on;
        if (on && cap == GL_COLOR_LOGIC_OP) note("glEnable(" + std::to_string(cap) + ") left out");
    } else if (cap >= GL_CLIP_DISTANCE0 && cap < GL_CLIP_DISTANCE0 + 8) {
        const uint32_t bit = 1u << (cap - GL_CLIP_DISTANCE0);
        S.clip = on ? S.clip | bit : S.clip & ~bit;
    } else if (on) {
        note("glEnable(" + std::to_string(cap) + ") left out");
    }
}
void x_glEnable(GLenum cap) { setCap(cap, true); }
void x_glDisable(GLenum cap) { setCap(cap, false); }
void x_glViewport(GLint x, GLint y, GLsizei w, GLsizei h) {
    S.vp[0] = x; S.vp[1] = y; S.vp[2] = w; S.vp[3] = h;
}
void x_glScissor(GLint x, GLint y, GLsizei w, GLsizei h) {
    S.sc[0] = x; S.sc[1] = y; S.sc[2] = w; S.sc[3] = h;
}
void x_glBlendFuncSeparate(GLenum sr, GLenum dr, GLenum sa, GLenum da) {
    S.bsrc = sr; S.bdst = dr; S.bsrcA = sa; S.bdstA = da;
}
void x_glBlendEquationSeparate(GLenum rgb, GLenum a) { S.beq = rgb; S.beqA = a; }
void x_glBlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    S.blendColor[0] = r; S.blendColor[1] = g; S.blendColor[2] = b; S.blendColor[3] = a;
}
void x_glLogicOp(GLenum) { note("glLogicOp left out"); }
void x_glDepthFunc(GLenum f) { S.depthFunc = f; }
void x_glDepthMask(GLboolean m) { S.depthMask = m != GL_FALSE; }
void x_glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
    S.colorMask = (r ? 1u : 0u) | (g ? 2u : 0u) | (b ? 4u : 0u) | (a ? 8u : 0u);
}
void x_glCullFace(GLenum m) { S.cullFace = m; }
void x_glFrontFace(GLenum m) { S.frontFace = m; }
void x_glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) {
    S.clearColor[0] = r; S.clearColor[1] = g; S.clearColor[2] = b; S.clearColor[3] = a;
}
void x_glClearDepth(GLdouble d) { S.clearDepth = d; }
void x_glClearDepthf(GLfloat d) { S.clearDepth = d; }
void x_glClearStencil(GLint v) { S.clearStencil = v; }
void x_glStencilFunc(GLenum f, GLint ref, GLuint mask) {
    S.stencilFunc = f; S.stencilRef = ref; S.stencilValueMask = mask;
}
void x_glStencilOp(GLenum fail, GLenum zfail, GLenum zpass) {
    S.stencilFail = fail; S.stencilZFail = zfail; S.stencilZPass = zpass;
}
void x_glStencilMask(GLuint m) { S.stencilWriteMask = m; }
void x_glPolygonOffset(GLfloat factor, GLfloat units) { S.polyFactor = factor; S.polyUnits = units; }
GLboolean x_glIsEnabled(GLenum cap) {
    if (bool* f = capFlag(cap)) return *f ? GL_TRUE : GL_FALSE;
    if (cap >= GL_CLIP_DISTANCE0 && cap < GL_CLIP_DISTANCE0 + 8) return (S.clip >> (cap - GL_CLIP_DISTANCE0)) & 1 ? GL_TRUE : GL_FALSE;
    return GL_FALSE;
}
void x_glDepthRange(GLdouble n, GLdouble f) { S.depthRange[0] = float(n); S.depthRange[1] = float(f); }
void x_glLineWidth(GLfloat w) { S.lineWidth = w; }
void x_glPointSize(GLfloat s) { S.pointSize = s; }
void x_glFinish() { waitSerial(currentSerial()); }
GLenum x_glGetError() { return GL_NO_ERROR; }
void x_glPixelStorei(GLenum pname, GLint v) {
    switch (pname) {
        case GL_PACK_ALIGNMENT: S.packAlign = v; break;
        case GL_UNPACK_ALIGNMENT: S.unpackAlign = v; break;
        case GL_UNPACK_ROW_LENGTH: S.unpackRow = v; break;
        case GL_PACK_ROW_LENGTH: S.packRow = v; break;
        default: break;
    }
}
void x_glReadBuffer(GLenum) {}

std::vector<std::string> extensions() {
    return {"GL_ARB_shader_image_load_store", "GL_ARB_buffer_storage", "GL_ARB_sampler_objects", "GL_KHR_parallel_shader_compile",
            "GL_EXT_texture_compression_s3tc", "GL_ARB_texture_compression_bptc", "GL_ARB_texture_filter_anisotropic"};
}

const GLubyte* x_glGetString(GLenum name) {
    static std::string renderer, version;
    switch (name) {
        case GL_VENDOR: return reinterpret_cast<const GLubyte*>("gldk");
        case GL_RENDERER:
            renderer = std::string(D.name);
            return reinterpret_cast<const GLubyte*>(renderer.c_str());
        case GL_VERSION:
            version = "3.3 gldk 1 (deko3d)";
            return reinterpret_cast<const GLubyte*>(version.c_str());
        case GL_SHADING_LANGUAGE_VERSION: return reinterpret_cast<const GLubyte*>("3.30");
        default: return reinterpret_cast<const GLubyte*>("");
    }
}

const GLubyte* x_glGetStringi(GLenum name, GLuint i) {
    static const std::vector<std::string> ext = extensions();
    if (name != GL_EXTENSIONS || i >= ext.size()) return nullptr;
    return reinterpret_cast<const GLubyte*>(ext[i].c_str());
}

// the renderer's loader asks for the indexed queries, but nothing calls them (no indexed state here): 0
void x_glGetIntegeri_v(GLenum, GLuint, GLint* v) { *v = 0; }
void x_glGetInteger64i_v(GLenum, GLuint, GLint64* v) { *v = 0; }

void x_glGetIntegerv(GLenum pname, GLint* v) {
    if (bool* f = capFlag(pname)) {
        *v = *f ? 1 : 0;
        return;
    }
    if (pname == GL_CLIP_DISTANCE0) {
        *v = S.clip & 1;
        return;
    }
    switch (pname) {
        case GL_NUM_EXTENSIONS: *v = GLint(extensions().size()); break;
        case GL_MAJOR_VERSION: *v = 3; break;
        case GL_MINOR_VERSION: *v = 3; break;
        case GL_MAX_SAMPLES: *v = 1; break;
        case GL_MAX_TEXTURE_SIZE: *v = 16384; break;
        case GL_MAX_VIEWPORT_DIMS: v[0] = v[1] = 16384; break;
        case GL_MAX_TEXTURE_IMAGE_UNITS: case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: *v = GLint(kUnits); break;
        case GL_MAX_VERTEX_ATTRIBS: *v = GLint(kAttribs); break;
        case GL_MAX_UNIFORM_BUFFER_BINDINGS: *v = GLint(kGlUbos); break;
        case GL_MAX_UNIFORM_BLOCK_SIZE: *v = 65536; break;
        case GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT: *v = GLint(DK_UNIFORM_BUF_ALIGNMENT); break;
        case GL_PIXEL_PACK_BUFFER_BINDING: *v = GLint(S.packBuf); break;
        case GL_PIXEL_UNPACK_BUFFER_BINDING: *v = GLint(S.unpackBuf); break;
        case GL_ARRAY_BUFFER_BINDING: *v = GLint(S.arrayBuf); break;
        case GL_UNIFORM_BUFFER_BINDING: *v = GLint(S.uniformBuf); break;
        case GL_ELEMENT_ARRAY_BUFFER_BINDING: {
            Vao* va = g_vaos.get(S.vao);
            *v = va ? GLint(va->elem) : 0;
            break;
        }
        case kMaxAnisoLimit: *v = 16; break;
        case GL_NUM_PROGRAM_BINARY_FORMATS: *v = 0; break;
        case GL_CURRENT_PROGRAM: *v = GLint(S.prog); break;
        case GL_DRAW_FRAMEBUFFER_BINDING: *v = GLint(S.drawFbo); break;
        case GL_READ_FRAMEBUFFER_BINDING: *v = GLint(S.readFbo); break;
        case GL_RENDERBUFFER_BINDING: *v = GLint(S.rbo); break;
        case GL_VIEWPORT: memcpy(v, S.vp, sizeof S.vp); break;
        case GL_SCISSOR_BOX: memcpy(v, S.sc, sizeof S.sc); break;
        case GL_ACTIVE_TEXTURE: *v = GLint(GL_TEXTURE0 + S.activeUnit); break;
        case GL_TEXTURE_BINDING_2D: *v = GLint(S.unitTex[S.activeUnit]); break;
        case GL_SAMPLER_BINDING: *v = GLint(S.unitSmp[S.activeUnit]); break;
        case GL_UNPACK_ROW_LENGTH: *v = S.unpackRow; break;
        case GL_UNPACK_ALIGNMENT: *v = S.unpackAlign; break;
        case GL_PACK_ALIGNMENT: *v = S.packAlign; break;
        case GL_PACK_ROW_LENGTH: *v = S.packRow; break;
        case GL_VERTEX_ARRAY_BINDING: *v = GLint(S.vao); break;
        case GL_COLOR_WRITEMASK:
            for (int i = 0; i < 4; i++) v[i] = (S.colorMask >> i) & 1;
            break;
        case GL_DEPTH_WRITEMASK: *v = S.depthMask ? 1 : 0; break;
        case GL_DEPTH_FUNC: *v = GLint(S.depthFunc); break;
        case GL_BLEND_SRC_RGB: *v = GLint(S.bsrc); break;
        case GL_BLEND_DST_RGB: *v = GLint(S.bdst); break;
        case GL_BLEND_SRC_ALPHA: *v = GLint(S.bsrcA); break;
        case GL_BLEND_DST_ALPHA: *v = GLint(S.bdstA); break;
        case GL_BLEND_EQUATION_RGB: *v = GLint(S.beq); break;
        case GL_BLEND_EQUATION_ALPHA: *v = GLint(S.beqA); break;
        case GL_CULL_FACE_MODE: *v = GLint(S.cullFace); break;
        case GL_FRONT_FACE: *v = GLint(S.frontFace); break;
        case GL_STENCIL_FUNC: *v = GLint(S.stencilFunc); break;
        case GL_STENCIL_REF: *v = S.stencilRef; break;
        case GL_STENCIL_VALUE_MASK: *v = GLint(S.stencilValueMask); break;
        case GL_STENCIL_WRITEMASK: *v = GLint(S.stencilWriteMask); break;
        case GL_STENCIL_FAIL: *v = GLint(S.stencilFail); break;
        case GL_STENCIL_PASS_DEPTH_FAIL: *v = GLint(S.stencilZFail); break;
        case GL_STENCIL_PASS_DEPTH_PASS: *v = GLint(S.stencilZPass); break;
        case GL_STENCIL_CLEAR_VALUE: *v = S.clearStencil; break;
        case 0x0D57: *v = 8; break;   // GL_STENCIL_BITS (compatibility profile: not in glcorearb.h)
        case 0x0D56: *v = 24; break;  // GL_DEPTH_BITS
        default: *v = 0; break;
    }
}

void x_glGetFloatv(GLenum pname, GLfloat* v) {
    switch (pname) {
        case GL_COLOR_CLEAR_VALUE: memcpy(v, S.clearColor, sizeof S.clearColor); return;
        case GL_BLEND_COLOR: memcpy(v, S.blendColor, sizeof S.blendColor); return;
        case GL_DEPTH_CLEAR_VALUE: *v = float(S.clearDepth); return;
        case GL_DEPTH_RANGE: v[0] = S.depthRange[0]; v[1] = S.depthRange[1]; return;
        case GL_LINE_WIDTH: *v = S.lineWidth; return;
        case GL_POINT_SIZE: *v = S.pointSize; return;
        case GL_POLYGON_OFFSET_FACTOR: *v = S.polyFactor; return;
        case GL_POLYGON_OFFSET_UNITS: *v = S.polyUnits; return;
        case GL_VIEWPORT: case GL_SCISSOR_BOX: case GL_COLOR_WRITEMASK: {
            GLint i[4];
            x_glGetIntegerv(pname, i);
            for (int k = 0; k < 4; k++) v[k] = float(i[k]);
            return;
        }
        default: {
            GLint i = 0;
            x_glGetIntegerv(pname, &i);
            *v = float(i);
        }
    }
}
void x_glGetBooleanv(GLenum pname, GLboolean* v) {
    GLint i[4] = {};
    x_glGetIntegerv(pname, i);
    const int n = pname == GL_COLOR_WRITEMASK ? 4 : 1;  // (the only multi-valued one asked as booleans)
    for (int k = 0; k < n; k++) v[k] = i[k] ? GL_TRUE : GL_FALSE;
}
void x_glGetVertexAttribiv(GLuint index, GLenum pname, GLint* v) {
    *v = 0;
    Vao* vao = g_vaos.peek(S.vao);
    if (index >= kAttribs) return;
    if (pname == GL_CURRENT_VERTEX_ATTRIB) {
        if (S.attrConstInt[index]) {
            memcpy(v, S.attrConst[index], 16);
        } else {
            for (int k = 0; k < 4; k++) {
                float f;
                memcpy(&f, &S.attrConst[index][k], 4);
                v[k] = GLint(f);
            }
        }
        return;
    }
    if (!vao) return;
    const Attr& a = vao->a[index];
    switch (pname) {
        case GL_VERTEX_ATTRIB_ARRAY_ENABLED: *v = a.on ? 1 : 0; break;
        case GL_VERTEX_ATTRIB_ARRAY_SIZE: *v = GLint(a.size); break;
        case GL_VERTEX_ATTRIB_ARRAY_STRIDE: *v = GLint(a.stride); break;
        case GL_VERTEX_ATTRIB_ARRAY_TYPE: *v = GLint(a.type); break;
        case GL_VERTEX_ATTRIB_ARRAY_NORMALIZED: *v = a.norm ? 1 : 0; break;
        case GL_VERTEX_ATTRIB_ARRAY_INTEGER: *v = a.integer ? 1 : 0; break;
        case GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING: *v = GLint(a.buf); break;
        default: break;
    }
}

// ------------------------------------------------------------------ draws

DkBlendFactor factorOf(GLenum f) {
    switch (f) {
        case GL_ZERO: return DkBlendFactor_Zero;
        case GL_ONE: return DkBlendFactor_One;
        case GL_SRC_COLOR: return DkBlendFactor_SrcColor;
        case GL_ONE_MINUS_SRC_COLOR: return DkBlendFactor_InvSrcColor;
        case GL_SRC_ALPHA: return DkBlendFactor_SrcAlpha;
        case GL_ONE_MINUS_SRC_ALPHA: return DkBlendFactor_InvSrcAlpha;
        case GL_DST_ALPHA: return DkBlendFactor_DstAlpha;
        case GL_ONE_MINUS_DST_ALPHA: return DkBlendFactor_InvDstAlpha;
        case GL_DST_COLOR: return DkBlendFactor_DstColor;
        case GL_ONE_MINUS_DST_COLOR: return DkBlendFactor_InvDstColor;
        case GL_SRC_ALPHA_SATURATE: return DkBlendFactor_SrcAlphaSaturate;
        case GL_CONSTANT_COLOR: return DkBlendFactor_ConstColor;
        case GL_ONE_MINUS_CONSTANT_COLOR: return DkBlendFactor_InvConstColor;
        case GL_CONSTANT_ALPHA: return DkBlendFactor_ConstAlpha;
        case GL_ONE_MINUS_CONSTANT_ALPHA: return DkBlendFactor_InvConstAlpha;
        default: note("blend factor " + std::to_string(f) + " not handled"); return DkBlendFactor_One;
    }
}

DkBlendOp opOf(GLenum e) {
    switch (e) {
        case GL_FUNC_SUBTRACT: return DkBlendOp_Sub;
        case GL_FUNC_REVERSE_SUBTRACT: return DkBlendOp_RevSub;
        case GL_MIN: return DkBlendOp_Min;
        case GL_MAX: return DkBlendOp_Max;
        default: return DkBlendOp_Add;
    }
}

DkStencilOp stencilOpOf(GLenum o) {
    switch (o) {
        case GL_ZERO: return DkStencilOp_Zero;
        case GL_REPLACE: return DkStencilOp_Replace;
        case GL_INCR: return DkStencilOp_Incr;
        case GL_DECR: return DkStencilOp_Decr;
        case GL_INVERT: return DkStencilOp_Invert;
        case GL_INCR_WRAP: return DkStencilOp_IncrWrap;
        case GL_DECR_WRAP: return DkStencilOp_DecrWrap;
        default: return DkStencilOp_Keep;
    }
}

bool attribFormat(const Attr& a, DkVtxAttribSize& size, DkVtxAttribType& type, uint32_t& bytes) {
    static const DkVtxAttribSize k32[4] = {DkVtxAttribSize_1x32, DkVtxAttribSize_2x32, DkVtxAttribSize_3x32, DkVtxAttribSize_4x32};
    static const DkVtxAttribSize k16[4] = {DkVtxAttribSize_1x16, DkVtxAttribSize_2x16, DkVtxAttribSize_3x16, DkVtxAttribSize_4x16};
    static const DkVtxAttribSize k8[4] = {DkVtxAttribSize_1x8, DkVtxAttribSize_2x8, DkVtxAttribSize_3x8, DkVtxAttribSize_4x8};
    if (a.size < 1 || a.size > 4) return false;
    const bool sign = a.type == GL_BYTE || a.type == GL_SHORT || a.type == GL_INT;
    switch (a.type) {
        case GL_FLOAT: bytes = 4; size = k32[a.size - 1]; type = DkVtxAttribType_Float; return true;
        case GL_UNSIGNED_BYTE: case GL_BYTE: bytes = 1; size = k8[a.size - 1]; break;
        case GL_UNSIGNED_SHORT: case GL_SHORT: bytes = 2; size = k16[a.size - 1]; break;
        case GL_UNSIGNED_INT: case GL_INT: bytes = 4; size = k32[a.size - 1]; break;
        default: return false;
    }
    type = a.integer ? (sign ? DkVtxAttribType_Sint : DkVtxAttribType_Uint)
           : a.norm  ? (sign ? DkVtxAttribType_Snorm : DkVtxAttribType_Unorm)
                     : (sign ? DkVtxAttribType_Sscaled : DkVtxAttribType_Uscaled);
    return true;
}

}  // namespace

bool bindTargets() {
    Texture* c = colorOf(S.drawFbo);
    Texture* z = depthOf(S.drawFbo);
    if (!c && !z) {
        note("a draw or clear into a framebuffer without attachments: left out");
        return false;
    }
    imageBarrier();
    if (!g_rtDirty) return true;
    // what was drawn before is read by later draws or copies
    // why (99zo, SMS_GX_DK_LEAN_BARRIERS=0 off): g_rtDirty is also set at every segment's start (every 256 draws) and the
    // barrier came with an L2 flush and invalidate each time. The GPU's own units (ROP, texture, copy and 2D engines) all go
    // through the L2, so a target read after it was drawn needs the fragment barrier and the texture cache dropped only;
    // what the CPU wrote is made visible by deko3d itself after every queue flush (Queue::postSubmitFlush). A segment
    // that goes on drawing into the same images needs no barrier at all.
    const DkGpuAddr ca = c ? dkImageGetGpuAddr(&c->img) : 0, za = z ? dkImageGetGpuAddr(&z->img) : 0;
    if (!leanBarriers() || ca != g_lastColor || za != g_lastDepth)
        barrier(DkBarrier_Fragments, DkInvalidateFlags_Image | (leanBarriers() ? 0 : DkInvalidateFlags_L2Cache));
    g_lastColor = ca;
    g_lastDepth = za;
    const DkImageView* colors[1] = {c ? &c->view : nullptr};
    dkCmdBufBindRenderTargets(cmd(), colors, c ? 1 : 0, z ? &z->view : nullptr);
    g_rtDirty = false;
    return true;
}

void setViewScissor() {
    const DkViewport v = {float(S.vp[0]), float(S.vp[1]), float(S.vp[2]), float(S.vp[3]), S.depthRange[0], S.depthRange[1]};
    dkCmdBufSetViewports(cmd(), 0, &v, 1);
    DkScissor s = {0, 0, 16384, 16384};
    if (S.scissor)
        s = {uint32_t(std::max(0, S.sc[0])), uint32_t(std::max(0, S.sc[1])), uint32_t(std::max(0, S.sc[2])),
             uint32_t(std::max(0, S.sc[3]))};
    dkCmdBufSetScissors(cmd(), 0, &s, 1);
}

bool drawPrepare() {
    if (g_dead) return false;
    Program* p = g_programs.get(S.prog);
    if (!p || !p->ok) {
        note("a draw with program " + std::to_string(S.prog) + ", which has no deko3d shaders: left out");
        return false;
    }
    // everything that can make images, descriptors or take a segment's turn comes first: it may submit
    Texture* c = colorOf(S.drawFbo);
    Texture* z = depthOf(S.drawFbo);
    (void)c;
    (void)z;
    DkResHandle h[32];
    for (uint32_t s = 0; s < p->slots; s++) {
        h[s] = 0;
        const uint32_t unit = p->unit[s] < kUnits ? p->unit[s] : 0;
        const GLuint tn = S.unitTex[unit];
        Texture* t = tn ? g_textures.get(tn) : nullptr;
        if (!t || !makeTexture(*t, tn)) {
            continue;
        }
        const SamplerParams* sp = &t->p;
        if (S.unitSmp[unit]) {
            Sampler* so = g_samplers.get(S.unitSmp[unit]);
            if (so) sp = &so->p;
        }
        h[s] = dkMakeTextureHandle(imageDescriptor(*t), samplerDescriptor(*sp));
    }
    if (!bindTargets()) return false;
    if (g_codeDirty) {  // code written since the last draw: the instruction cache is dropped before it runs
        barrier(DkBarrier_None, DkInvalidateFlags_Shader);
        g_codeDirty = false;
    }
    if (g_boundProg != p) {
        dkCmdBufBindShaders(cmd(), DkStageFlag_GraphicsMask, p->shp, p->nsh);
        g_boundProg = p;
    }
    // the loose uniforms, then the program's blocks with the buffers the game bound to them
    if (p->looseBytes) {
        const uint32_t clip = S.clip;
        if (p->clipOff >= 0 && memcmp(&p->shadow[size_t(p->clipOff)], &clip, 4)) {
            memcpy(&p->shadow[size_t(p->clipOff)], &clip, 4);
            p->dirty = true;
        }
        if (p->dirty || p->looseSerial != currentSerial()) {
            uint8_t* cpu;
            const DkGpuAddr a = uniTake(p->looseBytes, DK_UNIFORM_BUF_ALIGNMENT, cpu);
            if (!a) {
                note("no memory for the uniforms");
                return false;
            }
            memcpy(cpu, p->shadow.data(), p->looseBytes);
            p->looseAddr = a;
            p->looseSerial = currentSerial();
            p->dirty = false;
        }
        for (uint32_t st = 0; st < 5; st++)
            if (p->stageMask >> st & 1) dkCmdBufBindUniformBuffer(cmd(), DkStage(st), kLooseBinding, p->looseAddr, alignUp(p->looseBytes, 16));
    }
    for (uint32_t i = 0; i < p->blockNames.size() && i < kLooseBinding; i++) {
        auto bb = p->blockBinding.find(i);
        const uint32_t glb = bb == p->blockBinding.end() ? 0 : bb->second;
        if (glb >= kGlUbos) continue;
        const Range& r = S.ubo[glb];
        Buffer* b = g_buffers.get(r.buf);
        if (!b || !b->m.b) continue;
        const uint64_t off = std::min<uint64_t>(r.off, b->size);
        uint64_t size = r.size ? r.size : b->size - off;
        size = std::min<uint64_t>(std::min<uint64_t>(size, b->size - off), DK_UNIFORM_BUF_MAX_SIZE);
        b->lastUse = currentSerial();
        for (uint32_t st = 0; st < 5; st++)
            if (p->stageMask >> st & 1) dkCmdBufBindUniformBuffer(cmd(), DkStage(st), i, b->m.gpu + off, alignUp(uint32_t(size), 16));
    }
    if (p->slots)
        for (uint32_t st = 0; st < 5; st++)
            if (p->stageMask >> st & 1) dkCmdBufBindTextures(cmd(), DkStage(st), 0, h, p->slots);
    if (D.descDirty) {
        barrier(DkBarrier_None, DkInvalidateFlags_Descriptors);
        D.descDirty = false;
    }
    // vertex attributes: one vertex buffer each; attributes left off take glVertexAttrib*'s value from fresh memory
    DkVtxAttribState at[kAttribs];
    DkVtxBufferState bs[kAttribs];
    DkBufExtents ex[kAttribs];
    Vao* vao = g_vaos.get(S.vao);
    for (uint32_t i = 0; i < kAttribs; i++) {
        const Attr* a = vao ? &vao->a[i] : nullptr;
        at[i] = DkVtxAttribState{};
        at[i].bufferId = i;
        DkVtxAttribSize size;
        DkVtxAttribType type;
        uint32_t bytes = 4;
        Buffer* b = a && a->on && a->buf ? g_buffers.get(a->buf) : nullptr;
        if (b && b->m.b && attribFormat(*a, size, type, bytes)) {
            at[i].size = size;
            at[i].type = type;
            bs[i] = {a->stride ? a->stride : bytes * a->size, 0};
            const uint64_t off = std::min<uint64_t>(a->off, b->size);
            ex[i] = {b->m.gpu + off, uint32_t(b->size - off)};
            b->lastUse = currentSerial();
        } else {
            if (a && a->on) note("an attribute array gldk cannot read (client memory or format): its constant is used");
            uint8_t* cpu;
            const DkGpuAddr cst = uniTake(16, 16, cpu);
            if (!cst) return false;
            memcpy(cpu, S.attrConst[i], 16);
            at[i].size = DkVtxAttribSize_4x32;
            at[i].type = S.attrConstInt[i] ? DkVtxAttribType_Uint : DkVtxAttribType_Float;
            bs[i] = {0, 0};
            ex[i] = {cst, 16};
        }
    }
    dkCmdBufBindVtxAttribState(cmd(), at, kAttribs);
    dkCmdBufBindVtxBufferState(cmd(), bs, kAttribs);
    dkCmdBufBindVtxBuffers(cmd(), 0, ex, kAttribs);
    // fixed function
    DkRasterizerState rs;
    dkRasterizerStateDefaults(&rs);
    rs.cullMode = !S.cull ? DkFace_None
                  : S.cullFace == GL_FRONT ? DkFace_Front
                  : S.cullFace == GL_FRONT_AND_BACK ? DkFace_FrontAndBack
                                                    : DkFace_Back;
    rs.frontFace = S.frontFace == GL_CW ? DkFrontFace_CW : DkFrontFace_CCW;
    rs.depthClampEnable = S.depthClamp;
    // (polygon offset and stencil: recorded only while on, so a draw without them records what it did before they existed)
    const uint32_t bias = (S.polyFill ? DkPolygonFlag_Fill : 0u) | (S.polyLine ? DkPolygonFlag_Line : 0u) | (S.polyPoint ? DkPolygonFlag_Point : 0u);
    rs.depthBiasEnableMask = bias;
    dkCmdBufBindRasterizerState(cmd(), &rs);
    if (bias) dkCmdBufSetDepthBias(cmd(), S.polyUnits, 0.0f, S.polyFactor);  // (deko3d doubles the units as Mesa's nvc0 does)
    DkDepthStencilState ds;
    dkDepthStencilStateDefaults(&ds);
    ds.depthTestEnable = S.depthTest;
    ds.depthWriteEnable = S.depthTest && S.depthMask;
    ds.depthCompareOp = DkCompareOp(S.depthFunc - GL_NEVER + DkCompareOp_Never);
    if (S.stencil) {
        ds.stencilTestEnable = 1;
        ds.stencilFrontFailOp = ds.stencilBackFailOp = stencilOpOf(S.stencilFail);
        ds.stencilFrontDepthFailOp = ds.stencilBackDepthFailOp = stencilOpOf(S.stencilZFail);
        ds.stencilFrontPassOp = ds.stencilBackPassOp = stencilOpOf(S.stencilZPass);
        ds.stencilFrontCompareOp = ds.stencilBackCompareOp = DkCompareOp(S.stencilFunc - GL_NEVER + DkCompareOp_Never);
    }
    dkCmdBufBindDepthStencilState(cmd(), &ds);
    if (S.stencil)
        dkCmdBufSetStencil(cmd(), DkFace_FrontAndBack, uint8_t(S.stencilWriteMask), uint8_t(std::clamp(S.stencilRef, 0, 255)), uint8_t(S.stencilValueMask));
    DkColorState cs;
    dkColorStateDefaults(&cs);
    dkColorStateSetBlendEnable(&cs, 0, S.blend);
    dkCmdBufBindColorState(cmd(), &cs);
    DkColorWriteState cw;
    dkColorWriteStateDefaults(&cw);
    dkColorWriteStateSetMask(&cw, 0, S.colorMask);
    dkCmdBufBindColorWriteState(cmd(), &cw);
    DkBlendState bl;
    dkBlendStateDefaults(&bl);
    dkBlendStateSetOps(&bl, opOf(S.beq), opOf(S.beqA));
    dkBlendStateSetFactors(&bl, factorOf(S.bsrc), factorOf(S.bdst), factorOf(S.bsrcA), factorOf(S.bdstA));
    dkCmdBufBindBlendState(cmd(), 0, &bl);
    dkCmdBufSetBlendConst(cmd(), S.blendColor[0], S.blendColor[1], S.blendColor[2], S.blendColor[3]);
    setViewScissor();
    dkCmdBufSetLineWidth(cmd(), S.lineWidth);
    dkCmdBufSetPointSize(cmd(), S.pointSize);
    return true;
}

void drawArrays(GLenum mode, GLint first, GLsizei count) {
    if (count <= 0 || !drawPrepare()) return;
    dkCmdBufDraw(cmd(), DkPrimitive(mode), uint32_t(count), 1, uint32_t(first), 0);
    noteDraw();
    if (colo_bn_on) { colo_bn_add(BN_DRAW, 1); colo_bn_add(BN_DRAW_BLEND, S.blend); }
}

void drawElements(GLenum mode, GLsizei count, GLenum type, uint64_t off, int32_t base) {
    if (count <= 0) return;
    Vao* vao = g_vaos.get(S.vao);
    Buffer* eb = vao && vao->elem ? g_buffers.get(vao->elem) : nullptr;
    if (!eb || !eb->m.b) {
        note("an indexed draw without an element buffer: left out");
        return;
    }
    if (!drawPrepare()) return;
    DkIdxFormat f = DkIdxFormat_Uint32;
    if (type == GL_UNSIGNED_BYTE) f = DkIdxFormat_Uint8;
    else if (type == GL_UNSIGNED_SHORT) f = DkIdxFormat_Uint16;
    eb->lastUse = currentSerial();
    dkCmdBufBindIdxBuffer(cmd(), f, eb->m.gpu + off);
    // why (SMS_GX_DK_PREPASS, default 0 = off, else the least sampler count; HW 2026-12-21: no gain, the batch still cost 5 ms): an opaque arena batch with 5 TEV
    // stages shaded 2.3x the screen in one draw (4.7 ms of GPU, HW 2026-12-21): it covers itself. Its depth is
    // drawn first with a stage that shades nothing, then the batch once with depth EQUAL, so each pixel runs the
    // costly stage once. The picture is the same: LEQUAL's last fragment at the nearest depth is EQUAL's last too
    // (same vertex stage and data, so the same depth), and the stage neither discards nor writes depth.
    static const int prepassSlots = getenv("SMS_GX_DK_PREPASS") ? atoi(getenv("SMS_GX_DK_PREPASS")) : 0;
    const Program* pp = g_boundProg;
    const DkShader* nofs = nullptr;
    if (prepassSlots > 0 && pp && pp->fsPlain && pp->vs && pp->nsh == 2 && int(pp->slots) >= prepassSlots && !S.blend && S.depthTest &&
        S.depthMask && S.depthFunc == GL_LEQUAL && !S.stencil && S.colorMask && mode == GL_TRIANGLES)
        nofs = prepassFs();
    if (nofs) {
        if (g_codeDirty) {  // (prepassFs may just have written its code)
            barrier(DkBarrier_None, DkInvalidateFlags_Shader);
            g_codeDirty = false;
        }
        const DkShader* two[2] = {pp->vs, nofs};
        DkColorWriteState cw;
        dkColorWriteStateDefaults(&cw);
        dkColorWriteStateSetMask(&cw, 0, 0);
        dkCmdBufBindColorWriteState(cmd(), &cw);
        dkCmdBufBindShaders(cmd(), DkStageFlag_GraphicsMask, two, 2);
        dkCmdBufDrawIndexed(cmd(), DkPrimitive(mode), uint32_t(count), 1, 0, base, 0);
        dkCmdBufBindShaders(cmd(), DkStageFlag_GraphicsMask, pp->shp, pp->nsh);
        dkColorWriteStateSetMask(&cw, 0, S.colorMask);
        dkCmdBufBindColorWriteState(cmd(), &cw);
        DkDepthStencilState ds;
        dkDepthStencilStateDefaults(&ds);
        ds.depthTestEnable = 1;
        ds.depthWriteEnable = 0;
        ds.depthCompareOp = DkCompareOp_Equal;
        dkCmdBufBindDepthStencilState(cmd(), &ds);  // (the next draw binds its own)
        static uint32_t n;
        if (!(n++ % 6000)) logmsg("gldk: depth pre-pass: %u batches so far", n);
    }
    dkCmdBufDrawIndexed(cmd(), DkPrimitive(mode), uint32_t(count), 1, 0, base, 0);
    noteDraw();
    if (colo_bn_on) { colo_bn_add(BN_DRAW, 1); colo_bn_add(BN_DRAW_BLEND, S.blend); }
}

namespace {

void x_glDrawArrays(GLenum mode, GLint first, GLsizei count) { drawArrays(mode, first, count); }
void x_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void* off) { drawElements(mode, count, type, uint64_t(uintptr_t(off)), 0); }
void x_glDrawElementsBaseVertex(GLenum mode, GLsizei count, GLenum type, const void* off, GLint base) {
    drawElements(mode, count, type, uint64_t(uintptr_t(off)), base);
}
void x_glMultiDrawElementsBaseVertex(GLenum mode, const GLsizei* counts, GLenum type, const void* const* offs, GLsizei n,
                                     const GLint* bases) {
    for (GLsizei k = 0; k < n; k++) drawElements(mode, counts[k], type, uint64_t(uintptr_t(offs[k])), bases[k]);
}

}  // namespace

void doClear(GLbitfield mask) {
    if (!bindTargets()) return;
    setViewScissor();
    Texture* c = colorOf(S.drawFbo);
    Texture* z = depthOf(S.drawFbo);
    if ((mask & GL_COLOR_BUFFER_BIT) && S.colorMask && c)
        dkCmdBufClearColorFloat(cmd(), 0, S.colorMask, S.clearColor[0], S.clearColor[1], S.clearColor[2], S.clearColor[3]);
    // (every depth image is Z24S8: the stencil bit clears its stencil, under glStencilMask)
    const bool clearZ = (mask & GL_DEPTH_BUFFER_BIT) && S.depthMask;
    const uint8_t clearS = (mask & GL_STENCIL_BUFFER_BIT) ? uint8_t(S.stencilWriteMask) : 0;
    if ((clearZ || clearS) && z) dkCmdBufClearDepthStencil(cmd(), clearZ, float(S.clearDepth), clearS, uint8_t(S.clearStencil));
    // why (99zs, SMS_GX_DK_LEAN_CLEARS=0 off): this made the next draw wait for the whole GPU (a full barrier), at every EFB
    // copy's clear (4-7 a frame in a battle, 2026-12-20 log). A clear writes the bound targets through the ROP, in order with
    // the draws into them; a texture read of a cleared image comes only after a bind of other targets, whose barrier
    // (bindTargets: fragments, texture cache) orders it. Needs the lean barriers' rule of a barrier at each change of targets,
    // which the old rule (a barrier at every bind) also gives.
    if (!leanClears()) g_imagesDirty = true;
}

void doBlit(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter) {
    auto rect = [](int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t& flip) {
        if (x1 < x0) { std::swap(x0, x1); flip ^= DkBlitFlag_FlipX; }
        if (y1 < y0) { std::swap(y0, y1); flip ^= DkBlitFlag_FlipY; }
        return DkImageRect{uint32_t(x0), uint32_t(y0), 0, uint32_t(x1 - x0), uint32_t(y1 - y0), 1};
    };
    if (mask & GL_COLOR_BUFFER_BIT) {
        Texture* s = colorOf(S.readFbo);
        Texture* d = colorOf(S.drawFbo);
        if (!s || !d) {
            note("a blit between framebuffers without color textures: left out");
        } else {
            uint32_t flip = 0;
            const DkImageRect sr = rect(sx0, sy0, sx1, sy1, flip);
            const DkImageRect dr = rect(dx0, dy0, dx1, dy1, flip);
            barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
            if (colo_bn_on) { colo_bn_add(BN_BLIT, 1); colo_bn_add(BN_BLIT_FULL, dr.width >= d->w && dr.height >= d->h); }
            dkCmdBufBlitImage(cmd(), &s->view, &sr, &d->view, &dr, flip | (filter == GL_LINEAR ? DkBlitFlag_FilterLinear : DkBlitFlag_FilterNearest), 0);
            barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
        }
    }
    if (mask & GL_DEPTH_BUFFER_BIT) {
        Texture* s = depthOf(S.readFbo);
        Texture* d = depthOf(S.drawFbo);
        uint32_t flip = 0;
        const DkImageRect sr = rect(sx0, sy0, sx1, sy1, flip);
        const DkImageRect dr = rect(dx0, dy0, dx1, dy1, flip);
        if (s && d && !flip && sr.width == dr.width && sr.height == dr.height) {
            barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache | DkInvalidateFlags_Zcull);  // a depth copy: Zcull's view of it
            if (colo_bn_on) { colo_bn_add(BN_BLIT, 1); colo_bn_add(BN_BLIT_FULL, dr.width >= d->w && dr.height >= d->h); }
            dkCmdBufCopyImage(cmd(), &s->view, &sr, &d->view, &dr, 0);
            barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache | DkInvalidateFlags_Zcull);
        } else {
            note("a depth blit that is not a same-size copy: left out");
        }
    }
    if (S.scissor) note("a blit with the scissor test on: deko3d's blit ignores it");
}

void doReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void* pixels) {
    if (w <= 0 || h <= 0 || x < 0 || y < 0) return;
    const bool depth = format == GL_DEPTH_COMPONENT;
    Texture* t = depth ? depthOf(S.readFbo) : colorOf(S.readFbo);
    if (!t || t->compressed) {
        note("a glReadPixels of a framebuffer without that attachment: left out");
        return;
    }
    if (uint32_t(x + w) > t->w || uint32_t(y + h) > t->h) return;
    const DkImageRect r = {uint32_t(x), uint32_t(y), 0, uint32_t(w), uint32_t(h), 1};
    DkImageView v = t->view;
    v.mipLevelOffset = 0;
    v.mipLevelCount = 1;
    const uint32_t rowLen = S.packRow > 0 ? uint32_t(S.packRow) : uint32_t(w);
    const uint32_t bytes = rowLen * uint32_t(h) * 4;
    imageBarrier();
    if (S.packBuf) {
        Buffer* b = g_buffers.get(S.packBuf);
        const uint64_t off = uint64_t(uintptr_t(pixels));
        if (!b || !b->m.b || off + bytes > b->size) return;
        barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
        const DkCopyBuf dst = {b->m.gpu + off, S.packRow > 0 ? rowLen : 0, 0};  // 0: rows as wide as the rectangle (a rowLength equal to it hung the GPU)
        if (colo_bn_on) colo_bn_add(BN_READBACK, 1);
        dkCmdBufCopyImageToBuffer(cmd(), &v, &r, &dst, 0);
        b->lastUse = b->lastWrite = currentSerial();
        if (depth) b->conv.push_back({uint32_t(off), rowLen * uint32_t(h), true});
        return;
    }
    // into the caller's memory: copy, run, wait
    uint8_t* cpu;
    const DkGpuAddr a = stageTake(bytes, 256, cpu);
    if (!a) return;
    barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
    const DkCopyBuf dst = {a, S.packRow > 0 ? rowLen : 0, 0};
    if (colo_bn_on) colo_bn_add(BN_READBACK, 1);
    dkCmdBufCopyImageToBuffer(cmd(), &v, &r, &dst, 0);
    waitSerial(currentSerial());
    const uint32_t outStride = alignUp(uint32_t(w) * 4, uint32_t(std::max(1, S.packAlign)));
    for (GLsizei row = 0; row < h; row++) {
        const uint8_t* s = cpu + size_t(row) * rowLen * 4;
        uint8_t* d = static_cast<uint8_t*>(pixels) + size_t(row) * outStride;
        if (depth) {
            for (GLsizei col = 0; col < w; col++) {
                uint32_t z;
                memcpy(&z, s + col * 4, 4);
                z &= 0xFFFFFF;
                z = z << 8 | z >> 16;
                memcpy(d + col * 4, &z, 4);
            }
        } else {
            memcpy(d, s, size_t(w) * 4);
        }
    }
    (void)type;
}

namespace {

void x_glClear(GLbitfield mask) {
    doClear(mask);
}
void x_glBlitFramebuffer(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask,
                         GLenum filter) {
    doBlit(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
}
void x_glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void* pixels) {
    doReadPixels(x, y, w, h, format, type, pixels);
}

#define P(n) {#n, reinterpret_cast<void*>(&x_##n)}
const ProcEntry kDrawProcs[] = {
    P(glClearDepthf), P(glClearStencil), P(glStencilFunc), P(glStencilOp), P(glStencilMask), P(glPolygonOffset), P(glIsEnabled),
    P(glGetFloatv), P(glGetBooleanv), P(glGetVertexAttribiv),
    P(glGetError), P(glGetString), P(glGetStringi), P(glGetIntegerv), P(glGetIntegeri_v), P(glGetInteger64i_v), P(glEnable), P(glDisable), P(glViewport), P(glScissor),
    P(glBlendFuncSeparate), P(glBlendEquationSeparate), P(glBlendColor), P(glLogicOp), P(glDepthFunc), P(glDepthMask),
    P(glColorMask), P(glCullFace), P(glFrontFace), P(glClearColor), P(glClearDepth), P(glClear), P(glDepthRange),
    P(glLineWidth), P(glPointSize), P(glFinish), P(glDrawArrays), P(glDrawElements), P(glDrawElementsBaseVertex),
    P(glMultiDrawElementsBaseVertex), P(glBlitFramebuffer), P(glReadPixels), P(glPixelStorei), P(glReadBuffer),
};
#undef P

}  // namespace

void* procAddress(const char* name) {
    for (const ProcEntry& e : kDrawProcs)
        if (!strcmp(e.name, name)) return e.fn;
    for (size_t i = 0; i < kObjectProcCount; i++)
        if (!strcmp(kObjectProcs[i].name, name)) return kObjectProcs[i].fn;
    return nullptr;  // glGetProgramBinary, glProgramBinary: the renderer checks for them
}

// ------------------------------------------------------------------ the public interface

bool g_active = false;

}  // namespace gldk

namespace gldk {

bool init(const InitInfo& info) {
    if (g_active) return true;
    if (!deviceInit(info)) {
        deviceShutdown();
        return false;
    }
    glInit();
    shaderCacheOpen(info.cacheDir);
    g_active = true;
    logmsg("gldk: deko3d, %u MiB for images, window %ux%u%s", D.heapMiB, D.winW, D.winH, D.headless ? " (headless)" : "");
    return true;
}

void shutdown() {
    if (!g_active) return;
    // why: the Orre Launcher's leaving after Play spent 451 ms in its renderer's teardown (console log 2026-12-22), and
    // a later run's log ended inside it (the game never started): each part's start is logged before it runs, so a hang
    // names its part, and the times after
    // why (lean exit): the launcher's last teardown spent 558 ms in the wait's garbage run alone (console log 2026-12-22:
    // the fence wait itself was short, no "waited" line): one dkMemBlockDestroy (2-4 ioctls) for every buffer the title,
    // its place and models had. SMS_GX_DK_EXIT_LEAN=1, set by the Orre Launcher only right before its final teardown (never
    // a game, never a dock change, which makes the device again): those blocks are left to the device's end, whose
    // nvLibExit closes the nvmap and nvdrv sessions, and nvservices then drops every handle of this client at once, as it
    // does for a process that ends. The GPU is still waited for; the queue, swapchain, heap, code and device go as before.
    const char* leanEnv = getenv("SMS_GX_DK_EXIT_LEAN");
    const bool lean = leanEnv && leanEnv[0] == '1';
    size_t leftBlocks = 0;
    if (lean) { leftBlocks = D.garbage.size(); D.garbage.clear(); }
    const uint64_t t0 = armGetSystemTick();
    logmsg("gldk: shutting down: waiting for the GPU%s", lean ? " (lean exit)" : "");
    waitIdle();
    const uint64_t t1 = armGetSystemTick();
    logmsg("gldk: shutting down: objects");
    if (lean) logmsg("gldk: lean exit: %u deferred frees and the objects' memory left to the device's end", unsigned(leftBlocks));
    else glShutdown();
    const uint64_t t2 = armGetSystemTick();
    logmsg("gldk: shutting down: shader thread");
    shaderShutdown();
    const uint64_t t3 = armGetSystemTick();
    logmsg("gldk: shutting down: device");
    deviceShutdown();
    const uint64_t t4 = armGetSystemTick();
    logmsg("gldk: shut down in %llu ms (GPU idle %llu, objects %llu, shaders %llu, device %llu)",
           (unsigned long long)(armTicksToNs(t4 - t0) / 1000000), (unsigned long long)(armTicksToNs(t1 - t0) / 1000000),
           (unsigned long long)(armTicksToNs(t2 - t1) / 1000000), (unsigned long long)(armTicksToNs(t3 - t2) / 1000000),
           (unsigned long long)(armTicksToNs(t4 - t3) / 1000000));
    g_active = false;
}

bool active() { return g_active; }
void* getProc(const char* name) { return procAddress(name); }

void setDefaultFramebufferSize(int w, int h) {
    if (w <= 0 || h <= 0 || (uint32_t(w) == D.winW && uint32_t(h) == D.winH)) return;
    D.winW = uint32_t(w);
    D.winH = uint32_t(h);
    if (g_active) recreateWindowTargets();
}

void present() {
    shaderFlush();
    presentFrame();
}

bool gpuFailed() { return g_dead; }

void setSwapInterval(int vsync) {
    D.vsync = vsync;
    if (D.swapchain) dkSwapchainSetSwapInterval(D.swapchain, vsync ? 1 : 0);
}

const char* deviceName() { return D.name; }
const char* failure() { return failureText(); }
const Stats& stats() { return g_stats; }

}  // namespace gldk

// gx_hires.cpp asks glvk (the Vulkan backend) for the device's video-memory budget; deko3d has no such heap query, the image heap has its own size (gldk_device.cpp kHeapMiB)
namespace glvk { bool videoMemory(uint64_t*, uint64_t*) { return false; } }
