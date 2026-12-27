// gldk: the GL objects (buffers, textures, samplers, framebuffers, queries, sync objects, shaders, programs and
// their uniforms) and the entry points that make them. State, draws and the table of entry points are in
// gldk_draw.cpp. See gldk.h.
#include <stdlib.h>

#include <algorithm>

#include "gldk_gl.h"
#include "../../../../host/bottleneck.h"

namespace gldk {

State S;
bool g_zcullDirty = false;
Table<Buffer> g_buffers;
Table<Texture> g_textures;  // renderbuffer names come from here too, so they never collide with texture names
Table<Sampler> g_samplers;
Table<Vao> g_vaos;
Table<Fbo> g_fbos;
Table<Query> g_queries;
Table<Program> g_programs;
Table<Shader> g_shaders;

void note(const std::string& what) {
    static std::map<std::string, int> seen;
    if (seen[what]++ == 0) logmsg("gldk: %s", what.c_str());
}

// ------------------------------------------------------------------ buffers

bool bufferBusy(const Buffer* b) { return b->lastUse >= currentSerial() || !serialDone(b->lastUse); }

Buffer* boundBuffer(GLenum target) {
    GLuint n = 0;
    switch (target) {
        case GL_ARRAY_BUFFER: n = S.arrayBuf; break;
        case GL_ELEMENT_ARRAY_BUFFER: {
            Vao* v = g_vaos.get(S.vao);
            n = v ? v->elem : 0;
            break;
        }
        case GL_PIXEL_PACK_BUFFER: n = S.packBuf; break;
        case GL_PIXEL_UNPACK_BUFFER: n = S.unpackBuf; break;
        case GL_UNIFORM_BUFFER: n = S.uniformBuf; break;
        default: break;
    }
    return g_buffers.get(n);
}

namespace {

// (Re)allocates b's storage. The old block goes when the GPU is done with it.
bool allocBuffer(Buffer* b, uint32_t size, bool readback) {
    if (b->m.b) deferMem(b->m);
    b->m = newMem(std::max<uint32_t>(size, 16), readback ? kCpuRead : kCpuGpu);
    b->size = size;
    b->readback = readback;
    b->lastUse = b->lastWrite = 0;
    b->conv.clear();
    return b->m.b != nullptr;
}

void flushBuffer(Buffer* b, uint32_t off, uint32_t len) {
    if (b->readback && b->m.b) dkMemBlockFlushCpuCache(b->m.b, off, len);
}

void x_glGenBuffers(GLsizei n, GLuint* out) {
    for (GLsizei i = 0; i < n; i++) out[i] = g_buffers.gen();
}

void x_glDeleteBuffers(GLsizei n, const GLuint* names) {
    for (GLsizei i = 0; i < n; i++) {
        Buffer* b = g_buffers.get(names[i]);
        if (!b) continue;
        if (b->m.b) deferMem(b->m);
        if (S.arrayBuf == names[i]) S.arrayBuf = 0;
        if (S.packBuf == names[i]) S.packBuf = 0;
        if (S.unpackBuf == names[i]) S.unpackBuf = 0;
        if (S.uniformBuf == names[i]) S.uniformBuf = 0;
        for (Range& r : S.ubo)
            if (r.buf == names[i]) r = Range{};
        g_buffers.erase(names[i]);
    }
}

void x_glBindBuffer(GLenum target, GLuint b) {
    if (b) g_buffers.make(b);
    switch (target) {
        case GL_ARRAY_BUFFER: S.arrayBuf = b; break;
        case GL_ELEMENT_ARRAY_BUFFER: g_vaos.make(S.vao)->elem = b; break;
        case GL_PIXEL_PACK_BUFFER: S.packBuf = b; break;
        case GL_PIXEL_UNPACK_BUFFER: S.unpackBuf = b; break;
        case GL_UNIFORM_BUFFER: S.uniformBuf = b; break;
        default: note("glBindBuffer target " + std::to_string(target) + " left out");
    }
}

void x_glBufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage) {
    Buffer* b = boundBuffer(target);
    if (!b || size < 0) return;
    const bool readback = usage == GL_STREAM_READ || usage == GL_STATIC_READ || usage == GL_DYNAMIC_READ;
    if (!b->m.b || bufferBusy(b) || b->size != uint32_t(size) || b->readback != readback) {
        if (!allocBuffer(b, uint32_t(size), readback)) return;
    }
    b->conv.clear();
    if (data && size > 0) {
        memcpy(b->m.cpu, data, size_t(size));
        flushBuffer(b, 0, uint32_t(size));
    }
}

void x_glBufferStorage(GLenum target, GLsizeiptr size, const void* data, GLbitfield flags) {
    Buffer* b = boundBuffer(target);
    if (!b || size < 0) return;
    const bool readback = (flags & GL_MAP_READ_BIT) && !(flags & GL_MAP_WRITE_BIT);
    if (!allocBuffer(b, uint32_t(size), readback)) return;
    if (data && size > 0) {
        memcpy(b->m.cpu, data, size_t(size));
        flushBuffer(b, 0, uint32_t(size));
    }
}

void x_glBufferSubData(GLenum target, GLintptr off, GLsizeiptr size, const void* data) {
    Buffer* b = boundBuffer(target);
    if (!b || !b->m.b || size <= 0 || off < 0 || uint64_t(off) + uint64_t(size) > b->size) return;
    if (!bufferBusy(b)) {
        memcpy(b->m.cpu + off, data, size_t(size));
        flushBuffer(b, uint32_t(off), uint32_t(size));
        return;
    }
    // draws that are recorded or still running read it: copy in order on the GPU
    uint8_t* cpu;
    const DkGpuAddr a = stageTake(uint32_t(size), 16, cpu);
    if (!a) return;
    memcpy(cpu, data, size_t(size));
    barrier(DkBarrier_Full, DkInvalidateFlags_L2Cache);
    dkCmdBufCopyBuffer(cmd(), a, b->m.gpu + uint64_t(off), uint32_t(size));
    barrier(DkBarrier_Full, DkInvalidateFlags_L2Cache);
    b->lastUse = b->lastWrite = currentSerial();
}

void x_glBindBufferBase(GLenum target, GLuint index, GLuint b) {
    if (target != GL_UNIFORM_BUFFER) {
        note("glBindBufferBase on a target other than uniforms left out");
        return;
    }
    if (b) g_buffers.make(b);
    S.uniformBuf = b;
    if (index >= kGlUbos) {
        note("a uniform buffer binding past 13 left out");
        return;
    }
    S.ubo[index] = Range{b, 0, 0};  // size 0: the whole buffer
}

void x_glBindBufferRange(GLenum target, GLuint index, GLuint b, GLintptr off, GLsizeiptr size) {
    if (target != GL_UNIFORM_BUFFER) {
        note("glBindBufferRange on a target other than uniforms left out");
        return;
    }
    if (b) g_buffers.make(b);
    S.uniformBuf = b;
    if (index >= kGlUbos) {
        note("a uniform buffer binding past 13 left out");
        return;
    }
    S.ubo[index] = Range{b, uint64_t(off), uint64_t(size)};
}

void applyConversions(Buffer* b) {
    for (const Buffer::Conv& c : b->conv) {
        if (uint64_t(c.off) + uint64_t(c.count) * 4 > b->size) continue;
        uint32_t* p = reinterpret_cast<uint32_t*>(b->m.cpu + c.off);
        for (uint32_t i = 0; i < c.count; i++) {
            const uint32_t d = p[i] & 0xFFFFFF;  // Z24S8: the depth is the low 24 bits
            p[i] = d << 8 | d >> 16;
        }
    }
    b->conv.clear();
}

void* x_glMapBufferRange(GLenum target, GLintptr off, GLsizeiptr len, GLbitfield access) {
    Buffer* b = boundBuffer(target);
    if (!b || !b->m.b || off < 0 || len < 0 || uint64_t(off) + uint64_t(len) > b->size) return nullptr;
    if (!(access & GL_MAP_UNSYNCHRONIZED_BIT)) {
        if (access & GL_MAP_READ_BIT) waitSerial(b->lastWrite);
        if (access & GL_MAP_WRITE_BIT) {
            if ((access & GL_MAP_INVALIDATE_BUFFER_BIT) && bufferBusy(b)) allocBuffer(b, b->size, b->readback);
            else waitSerial(b->lastUse);
        }
    }
    if (access & GL_MAP_READ_BIT) {
        flushBuffer(b, uint32_t(off), uint32_t(len));
        if (!b->conv.empty()) applyConversions(b);
    }
    b->mapOff = uint64_t(off);
    b->mapLen = uint64_t(len);
    b->mapAccess = access;
    return b->m.cpu + off;
}

GLboolean x_glUnmapBuffer(GLenum target) {
    Buffer* b = boundBuffer(target);
    if (!b || !b->m.b) return GL_FALSE;
    if (b->mapAccess & GL_MAP_WRITE_BIT) flushBuffer(b, uint32_t(b->mapOff), uint32_t(b->mapLen));
    b->mapAccess = 0;
    return GL_TRUE;
}

// ------------------------------------------------------------------ vertex arrays

void x_glGenVertexArrays(GLsizei n, GLuint* out) {
    for (GLsizei i = 0; i < n; i++) out[i] = g_vaos.gen();
}
void x_glBindVertexArray(GLuint v) {
    g_vaos.make(v);
    S.vao = v;
}
void x_glDeleteVertexArrays(GLsizei n, const GLuint* names) {
    for (GLsizei i = 0; i < n; i++) {
        if (S.vao == names[i]) S.vao = 0;
        g_vaos.erase(names[i]);
    }
}

void attribPointer(GLuint i, GLint size, GLenum type, bool norm, bool integer, GLsizei stride, const void* ptr) {
    Vao* v = g_vaos.make(S.vao);
    if (i >= kAttribs) return;
    Attr& a = v->a[i];
    a.size = uint32_t(size);
    a.type = type;
    a.norm = norm;
    a.integer = integer;
    a.stride = uint32_t(stride);
    a.off = uint64_t(uintptr_t(ptr));
    a.buf = S.arrayBuf;
}
void x_glVertexAttribPointer(GLuint i, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void* ptr) {
    attribPointer(i, size, type, norm != GL_FALSE, false, stride, ptr);
}
void x_glVertexAttribIPointer(GLuint i, GLint size, GLenum type, GLsizei stride, const void* ptr) {
    attribPointer(i, size, type, false, true, stride, ptr);
}
void x_glEnableVertexAttribArray(GLuint i) {
    if (i < kAttribs) g_vaos.make(S.vao)->a[i].on = true;
}
void x_glDisableVertexAttribArray(GLuint i) {
    if (i < kAttribs) g_vaos.make(S.vao)->a[i].on = false;
}
void x_glVertexAttrib4f(GLuint i, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    if (i >= kAttribs) return;
    const float f[4] = {x, y, z, w};
    memcpy(S.attrConst[i], f, 16);
    S.attrConstInt[i] = false;
}
void x_glVertexAttribI4ui(GLuint i, GLuint x, GLuint y, GLuint z, GLuint w) {
    if (i >= kAttribs) return;
    const uint32_t u[4] = {x, y, z, w};
    memcpy(S.attrConst[i], u, 16);
    S.attrConstInt[i] = true;
}

// ------------------------------------------------------------------ textures

uint32_t levelBytes(const Texture& t, uint32_t w, uint32_t h) {
    return t.compressed ? ((w + 3) / 4) * ((h + 3) / 4) * t.bpp : w * h * t.bpp;
}

void setFormat(Texture& t, GLenum ifmt) {
    t.ifmt = ifmt;
    t.fmt = dkFormat(ifmt, t.compressed, t.depth, t.bpp);
}

Texture* boundTex2D(GLenum target) {
    if (target != GL_TEXTURE_2D) {
        note("a texture target other than 2D: left out");
        return nullptr;
    }
    const GLuint name = S.unitTex[S.activeUnit];
    return name ? g_textures.make(name) : nullptr;
}

void x_glGenTextures(GLsizei n, GLuint* out) {
    for (GLsizei i = 0; i < n; i++) out[i] = g_textures.gen();
}

void x_glDeleteTextures(GLsizei n, const GLuint* names) {
    for (GLsizei i = 0; i < n; i++) {
        Texture* t = g_textures.get(names[i]);
        if (!t) continue;
        releaseImage(*t);
        for (GLuint& u : S.unitTex)
            if (u == names[i]) u = 0;
        for (auto& f : g_fbos.m) {
            if (f.second->color == names[i]) f.second->color = 0;
            if (f.second->depth == names[i]) f.second->depth = 0;
        }
        g_textures.erase(names[i]);
        g_rtDirty = true;
    }
}

void x_glActiveTexture(GLenum unit) { S.activeUnit = std::min<uint32_t>(unit - GL_TEXTURE0, kUnits - 1); }

void x_glBindTexture(GLenum target, GLuint name) {
    if (target != GL_TEXTURE_2D) {
        note("a texture target other than 2D bound: left out");
        return;
    }
    if (name) g_textures.make(name);
    S.unitTex[S.activeUnit] = name;
}

const uint8_t* unpackSource(const void* pixels) {
    if (S.unpackBuf) {
        Buffer* b = g_buffers.get(S.unpackBuf);
        return b && b->m.b ? b->m.cpu + uintptr_t(pixels) : nullptr;
    }
    return static_cast<const uint8_t*>(pixels);
}

// The game's rows into tight texels of the texture's own format: RGBA8 and RGBA32F as they are, depth as the 24 bits
// the Z24S8 image takes (the game gives GL_UNSIGNED_INT: the depth in the high bits).
bool convertRows(const Texture& t, uint32_t w, uint32_t h, GLenum format, GLenum type, const uint8_t* src, uint8_t* dst) {
    uint32_t sbpp = 4;
    if (format == GL_RGBA && type == GL_FLOAT) sbpp = 16;
    const uint32_t rowLen = S.unpackRow > 0 ? uint32_t(S.unpackRow) : w;
    const uint32_t stride = alignUp(rowLen * sbpp, uint32_t(std::max(1, S.unpackAlign)));
    if (t.depth) {
        for (uint32_t y = 0; y < h; y++) {
            const uint8_t* s = src + size_t(y) * stride;
            uint32_t* d = reinterpret_cast<uint32_t*>(dst) + size_t(y) * w;
            for (uint32_t x = 0; x < w; x++) {
                uint32_t z;
                memcpy(&z, s + x * 4, 4);
                if (type == GL_FLOAT) {
                    float f;
                    memcpy(&f, &z, 4);
                    z = uint32_t(std::clamp(f, 0.0f, 1.0f) * 16777215.0f);
                } else {
                    z >>= 8;
                }
                d[x] = z;
            }
        }
        return true;
    }
    if (sbpp != t.bpp) {
        note("a texture upload whose pixel type does not match the texture's format: left out");
        return false;
    }
    for (uint32_t y = 0; y < h; y++) memcpy(dst + size_t(y) * w * t.bpp, src + size_t(y) * stride, size_t(w) * t.bpp);
    return true;
}

// a rectangle of an image that is made: through staging memory
void uploadRect(Texture& t, uint32_t level, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t* tight, uint32_t bytes) {
    if (level >= t.levels) {
        note("a texture upload into a level the image does not have: left out");
        return;
    }
    const uint64_t bn0 = colo_bn_tick();
    uint8_t* cpu;
    const DkGpuAddr a = stageTake(bytes, 256, cpu);
    if (!a) {
        note("a texture upload that fits no staging memory: left out");
        return;
    }
    memcpy(cpu, tight, bytes);
    DkImageView lv = t.view;
    lv.mipLevelOffset = uint8_t(level);
    lv.mipLevelCount = 1;
    const DkImageRect r = {x, y, 0, w, h, 1};
    const DkCopyBuf src = {a, 0, 0};
    dkCmdBufCopyBufferToImage(cmd(), &src, &lv, &r, 0);
    g_imagesDirty = true;
    if (bn0) {
        colo_bn_since(BN_UPLOAD, bn0);
        colo_bn_add(BN_UPLOAD_B, bytes);
        colo_bn_add(BN_UPLOAD_N, 1);
    }
}

void x_glTexImage2D(GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint, GLenum format, GLenum type,
                    const void* pixels) {
    Texture* t = boundTex2D(target);
    if (!t || level < 0 || level >= 16 || w <= 0 || h <= 0) return;
    if (level == 0) {
        if (t->made && (t->w != uint32_t(w) || t->h != uint32_t(h) || t->ifmt != GLenum(ifmt))) {
            releaseImage(*t);  // defined again with another size or format: a new image at the next use
            t->lv.clear();
            t->failed = false;
        }
        setFormat(*t, GLenum(ifmt));
    }
    if (t->lv.size() <= size_t(level)) t->lv.resize(size_t(level) + 1);
    Level& v = t->lv[size_t(level)];
    v.w = uint32_t(w);
    v.h = uint32_t(h);
    v.set = true;
    v.data.clear();
    const uint8_t* src = pixels || S.unpackBuf ? unpackSource(pixels) : nullptr;
    if (!src) return;
    std::vector<uint8_t> tight(levelBytes(*t, uint32_t(w), uint32_t(h)));
    if (!convertRows(*t, uint32_t(w), uint32_t(h), format, type, src, tight.data())) return;
    if (t->made) uploadRect(*t, uint32_t(level), 0, 0, uint32_t(w), uint32_t(h), tight.data(), uint32_t(tight.size()));
    else v.data = std::move(tight);
}

void x_glTexSubImage2D(GLenum target, GLint level, GLint xo, GLint yo, GLsizei w, GLsizei h, GLenum format, GLenum type,
                       const void* pixels) {
    Texture* t = boundTex2D(target);
    if (!t || level < 0 || size_t(level) >= t->lv.size() || !t->lv[size_t(level)].set || w <= 0 || h <= 0) {
        note("a glTexSubImage2D into a level that is not defined: left out");
        return;
    }
    Level& v = t->lv[size_t(level)];
    if (xo < 0 || yo < 0 || uint32_t(xo + w) > v.w || uint32_t(yo + h) > v.h) {
        note("a glTexSubImage2D outside its level: left out");
        return;
    }
    const uint8_t* src = unpackSource(pixels);
    if (!src) {
        note("a glTexSubImage2D without a source: left out");
        return;
    }
    std::vector<uint8_t> tight(levelBytes(*t, uint32_t(w), uint32_t(h)));
    if (!convertRows(*t, uint32_t(w), uint32_t(h), format, type, src, tight.data())) return;
    if (t->made) {
        uploadRect(*t, uint32_t(level), uint32_t(xo), uint32_t(yo), uint32_t(w), uint32_t(h), tight.data(), uint32_t(tight.size()));
        return;
    }
    if (v.data.empty()) v.data.assign(levelBytes(*t, v.w, v.h), 0);  // levels the game defined empty and fills in pieces
    for (int32_t y = 0; y < h; y++)
        memcpy(&v.data[(size_t(yo + y) * v.w + size_t(xo)) * t->bpp], &tight[size_t(y) * uint32_t(w) * t->bpp], size_t(w) * t->bpp);
}

void x_glCompressedTexImage2D(GLenum target, GLint level, GLenum ifmt, GLsizei w, GLsizei h, GLint, GLsizei size, const void* data) {
    Texture* t = boundTex2D(target);
    if (!t || level < 0 || level >= 16 || w <= 0 || h <= 0) return;
    if (level == 0) {
        if (t->made && (t->w != uint32_t(w) || t->h != uint32_t(h) || t->ifmt != ifmt)) {
            releaseImage(*t);
            t->lv.clear();
            t->failed = false;
        }
        setFormat(*t, ifmt);
    }
    if (t->lv.size() <= size_t(level)) t->lv.resize(size_t(level) + 1);
    Level& v = t->lv[size_t(level)];
    v.w = uint32_t(w);
    v.h = uint32_t(h);
    v.set = true;
    v.data.clear();
    const uint8_t* src = data || S.unpackBuf ? unpackSource(data) : nullptr;
    const uint32_t need = levelBytes(*t, uint32_t(w), uint32_t(h));
    if (!src) return;
    // fewer bytes than the level needs (the PC port's glvk does the same): what came, zeros after it. Dropping the level left the
    // texture empty, which BC1 shows black.
    std::vector<uint8_t> padded;
    if (uint32_t(size) < need) {
        note("glCompressedTexImage2D: " + std::to_string(size) + " bytes for a " + std::to_string(w) + "x" + std::to_string(h) + " level that needs " +
             std::to_string(need) + " (padded with zeros)");
        padded.assign(src, src + std::max(0, int(size)));
        padded.resize(need);
        src = padded.data();
    }
    if (t->made) uploadRect(*t, uint32_t(level), 0, 0, uint32_t(w), uint32_t(h), src, need);
    else v.data.assign(src, src + need);
}

void x_glCompressedTexSubImage2D(GLenum target, GLint level, GLint xo, GLint yo, GLsizei w, GLsizei h, GLenum, GLsizei size,
                                 const void* data) {
    Texture* t = boundTex2D(target);
    if (!t || level < 0 || size_t(level) >= t->lv.size() || !t->lv[size_t(level)].set || w <= 0 || h <= 0) return;
    Level& v = t->lv[size_t(level)];
    const uint8_t* src = unpackSource(data);
    const uint32_t need = levelBytes(*t, uint32_t(w), uint32_t(h));
    if (!src || (xo & 3) || (yo & 3)) {
        note("glCompressedTexSubImage2D left out (no source, or an offset that is not a multiple of 4)");
        return;
    }
    std::vector<uint8_t> padded;
    if (uint32_t(size) < need) {
        note("glCompressedTexSubImage2D: " + std::to_string(size) + " bytes for a " + std::to_string(w) + "x" + std::to_string(h) + " piece that needs " +
             std::to_string(need) + " (padded with zeros)");
        padded.assign(src, src + std::max(0, int(size)));
        padded.resize(need);
        src = padded.data();
    }
    if (t->made) {
        uploadRect(*t, uint32_t(level), uint32_t(xo), uint32_t(yo), uint32_t(w), uint32_t(h), src, need);
        return;
    }
    if (v.data.empty()) v.data.assign(levelBytes(*t, v.w, v.h), 0);
    const uint32_t bw = (uint32_t(w) + 3) / 4, bh = (uint32_t(h) + 3) / 4, stride = (v.w + 3) / 4;
    for (uint32_t by = 0; by < bh; by++) {
        const size_t d = (size_t(yo / 4 + by) * stride + size_t(xo / 4)) * t->bpp;
        if (d + size_t(bw) * t->bpp > v.data.size()) return;
        memcpy(&v.data[d], src + size_t(by) * bw * t->bpp, size_t(bw) * t->bpp);
    }
}

void setSamplerParam(SamplerParams& p, GLenum pname, uint32_t iv, float fv, bool isFloat) {
    const uint32_t v = isFloat ? uint32_t(fv) : iv;
    const float f = isFloat ? fv : float(int32_t(iv));
    switch (pname) {
        case GL_TEXTURE_MIN_FILTER: p.minF = v; break;
        case GL_TEXTURE_MAG_FILTER: p.magF = v; break;
        case GL_TEXTURE_WRAP_S: p.wrapS = v; break;
        case GL_TEXTURE_WRAP_T: p.wrapT = v; break;
        case GL_TEXTURE_MIN_LOD: p.minLod = f; break;
        case GL_TEXTURE_MAX_LOD: p.maxLod = f; break;
        case GL_TEXTURE_LOD_BIAS: p.bias = f; break;
        case kMaxAniso: p.aniso = f; break;
        case GL_TEXTURE_WRAP_R: break;
        default: note("sampler/texture parameter " + std::to_string(pname) + " left out");
    }
}

void texParam(GLenum target, GLenum pname, uint32_t iv, float fv, bool isFloat) {
    Texture* t = boundTex2D(target);
    if (!t) return;
    if (pname >= GL_TEXTURE_SWIZZLE_R && pname <= GL_TEXTURE_SWIZZLE_A && !isFloat) {  // (patch 127)
        DkImageSwizzle s = DkImageSwizzle_Red;
        switch (iv) {
            case GL_RED: s = DkImageSwizzle_Red; break;
            case GL_GREEN: s = DkImageSwizzle_Green; break;
            case GL_BLUE: s = DkImageSwizzle_Blue; break;
            case GL_ALPHA: s = DkImageSwizzle_Alpha; break;
            case GL_ZERO: s = DkImageSwizzle_Zero; break;
            case GL_ONE: s = DkImageSwizzle_One; break;
            default: note("a texture swizzle gldk does not know: left as it was"); return;
        }
        DkImageSwizzle& at = t->swz[pname - GL_TEXTURE_SWIZZLE_R];
        if (at != s) {
            at = s;
            for (auto& d : t->descs) freeImageDesc(d.second);  // descriptors made with the old swizzle
            t->descs.clear();
        }
        return;
    }
    if (pname == GL_TEXTURE_BASE_LEVEL) t->baseLevel = int(isFloat ? fv : float(int32_t(iv)));
    else if (pname == GL_TEXTURE_MAX_LEVEL) t->maxLevel = int(isFloat ? fv : float(int32_t(iv)));
    else setSamplerParam(t->p, pname, iv, fv, isFloat);
}
void x_glTexParameteri(GLenum target, GLenum pname, GLint v) { texParam(target, pname, uint32_t(v), 0, false); }
void x_glTexParameterf(GLenum target, GLenum pname, GLfloat v) { texParam(target, pname, 0, v, true); }

void x_glGenerateMipmap(GLenum target) {
    Texture* t = boundTex2D(target);
    if (!t) return;
    t->genMips = true;
    if (!t->made || t->levels < 2 || t->compressed) return;
    for (uint32_t l = 1; l < t->levels; l++) {
        DkImageView s = t->view, d = t->view;
        s.mipLevelOffset = uint8_t(l - 1);
        s.mipLevelCount = 1;
        d.mipLevelOffset = uint8_t(l);
        d.mipLevelCount = 1;
        const DkImageRect sr = {0, 0, 0, std::max(1u, t->w >> (l - 1)), std::max(1u, t->h >> (l - 1)), 1};
        const DkImageRect dr = {0, 0, 0, std::max(1u, t->w >> l), std::max(1u, t->h >> l), 1};
        barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
        dkCmdBufBlitImage(cmd(), &s, &sr, &d, &dr, DkBlitFlag_FilterLinear, 0);
    }
    g_imagesDirty = true;
}

// samplers
void x_glGenSamplers(GLsizei n, GLuint* out) {
    for (GLsizei i = 0; i < n; i++) out[i] = g_samplers.gen();
}
void x_glDeleteSamplers(GLsizei n, const GLuint* names) {
    for (GLsizei i = 0; i < n; i++) {
        for (GLuint& u : S.unitSmp)
            if (u == names[i]) u = 0;
        g_samplers.erase(names[i]);
    }
}
void x_glBindSampler(GLuint unit, GLuint s) {
    if (unit >= kUnits) return;
    if (s) g_samplers.make(s);
    S.unitSmp[unit] = s;
}
void x_glSamplerParameteri(GLuint s, GLenum pname, GLint v) { setSamplerParam(g_samplers.make(s)->p, pname, uint32_t(v), 0, false); }
void x_glSamplerParameterf(GLuint s, GLenum pname, GLfloat v) { setSamplerParam(g_samplers.make(s)->p, pname, 0, v, true); }

// ------------------------------------------------------------------ framebuffers and renderbuffers

void x_glGenFramebuffers(GLsizei n, GLuint* out) {
    for (GLsizei i = 0; i < n; i++) out[i] = g_fbos.gen();
}
void x_glDeleteFramebuffers(GLsizei n, const GLuint* names) {
    for (GLsizei i = 0; i < n; i++) {
        if (S.drawFbo == names[i]) {
            S.drawFbo = 0;
            g_rtDirty = true;
        }
        if (S.readFbo == names[i]) S.readFbo = 0;
        g_fbos.erase(names[i]);
    }
}
void x_glBindFramebuffer(GLenum target, GLuint fbo) {
    if (fbo) g_fbos.make(fbo);
    if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER) {
        if (S.drawFbo != fbo) g_rtDirty = true;
        S.drawFbo = fbo;
    }
    if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER) S.readFbo = fbo;
}

GLuint* attachSlot(GLenum target, GLenum attachment) {
    static GLuint none;
    const GLuint f = target == GL_READ_FRAMEBUFFER ? S.readFbo : S.drawFbo;
    if (!f) {
        note("an attachment to the window: left out");
        return &(none = 0);
    }
    Fbo* fb = g_fbos.make(f);
    if (attachment == GL_COLOR_ATTACHMENT0) return &fb->color;
    if (attachment == GL_DEPTH_ATTACHMENT || attachment == GL_DEPTH_STENCIL_ATTACHMENT) return &fb->depth;
    if (attachment == GL_STENCIL_ATTACHMENT) return &fb->stencil;  // (the depth image's stencil is the one used: Fbo::stencil)
    note("a framebuffer attachment other than color 0 and depth: left out");
    return &(none = 0);
}
void x_glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum, GLuint tex, GLint level) {
    if (level != 0) note("an attachment of a level other than 0: taken as level 0");
    if (tex) g_textures.make(tex)->rt = true;
    *attachSlot(target, attachment) = tex;
    if (target != GL_READ_FRAMEBUFFER) g_rtDirty = true;
}
void x_glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum, GLuint rb) {
    if (rb) g_textures.make(rb)->rt = true;
    *attachSlot(target, attachment) = rb;
    if (target != GL_READ_FRAMEBUFFER) g_rtDirty = true;
}
GLenum x_glCheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }

void x_glGenRenderbuffers(GLsizei n, GLuint* out) {
    for (GLsizei i = 0; i < n; i++) out[i] = g_textures.gen();
}
void x_glDeleteRenderbuffers(GLsizei n, const GLuint* names) { x_glDeleteTextures(n, names); }
void x_glBindRenderbuffer(GLenum, GLuint r) { S.rbo = r; }
void renderbufferStorage(GLenum ifmt, GLsizei w, GLsizei h) {
    if (!S.rbo || w <= 0 || h <= 0) return;
    Texture* t = g_textures.make(S.rbo);
    if (t->made) {
        releaseImage(*t);
        t->failed = false;
    }
    t->lv.clear();
    t->lv.resize(1);
    t->lv[0].w = uint32_t(w);
    t->lv[0].h = uint32_t(h);
    t->lv[0].set = true;
    t->rb = true;
    t->maxLevel = 0;
    setFormat(*t, ifmt);
}
void x_glRenderbufferStorage(GLenum, GLenum ifmt, GLsizei w, GLsizei h) { renderbufferStorage(ifmt, w, h); }
void x_glRenderbufferStorageMultisample(GLenum, GLsizei, GLenum ifmt, GLsizei w, GLsizei h) {
    renderbufferStorage(ifmt, w, h);  // one sample: a blit out of it is a plain copy
}

// ------------------------------------------------------------------ queries and sync objects

void x_glGenQueries(GLsizei n, GLuint* out) {
    for (GLsizei i = 0; i < n; i++) out[i] = g_queries.gen();
}
void x_glDeleteQueries(GLsizei n, const GLuint* names) {
    for (GLsizei i = 0; i < n; i++) {
        Query* q = g_queries.get(names[i]);
        if (!q) continue;
        if (q->haveSlot) {
            const uint32_t slot = q->slot;
            deferDelete([slot] { queryFree(slot); });
        }
        g_queries.erase(names[i]);
    }
}

GLuint g_activeQuery;
GLenum g_activeQueryTarget;
void x_glBeginQuery(GLenum target, GLuint id) {
    Query* q = g_queries.make(id);
    if (!q->haveSlot) {
        q->slot = queryAlloc();
        q->haveSlot = q->slot != ~0u;
    }
    if (!q->haveSlot) {
        note("out of query slots");
        return;
    }
    q->active = true;
    q->issued = false;
    g_activeQuery = id;
    g_activeQueryTarget = target;
    dkCmdBufResetCounter(cmd(), DkCounter_SamplesPassed);
}
void x_glEndQuery(GLenum) {
    Query* q = g_queries.get(g_activeQuery);
    if (!q || !q->active) return;
    dkCmdBufReportCounter(cmd(), DkCounter_SamplesPassed, queryGpu(q->slot));
    q->active = false;
    q->issued = true;
    q->serial = currentSerial();
    g_activeQuery = 0;
}
void x_glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint* v) {
    Query* q = g_queries.get(id);
    *v = 0;
    if (!q || !q->issued) {
        if (pname == GL_QUERY_RESULT_AVAILABLE) *v = q && q->haveSlot && !q->active ? 1 : 0;
        return;
    }
    if (pname == GL_QUERY_RESULT_AVAILABLE) {
        *v = serialDone(q->serial) ? 1 : 0;
        return;
    }
    waitSerial(q->serial);
    queryInvalidate(q->slot);
    uint64_t samples;
    memcpy(&samples, queryCpu(q->slot), 8);
    *v = uint32_t(std::min<uint64_t>(samples, 0xFFFFFFFFull));
}

// why (99zn): SMS_GX_GPU_TIMES (gx_gputime.cpp) took glQueryCounter from SDL, i.e. Mesa's, which has no context under deko3d:
// every "gpu times" line read 0.00 ms. A timestamp is deko3d's ROP-side timer report (written once the work before it has
// passed the ROP, as a GL timestamp); kFragmentInvocations reports the fragment shader invocations counter there instead.
void x_glQueryCounter(GLuint id, GLenum target) {
    Query* q = g_queries.make(id);
    if (!q->haveSlot) {
        q->slot = queryAlloc();
        q->haveSlot = q->slot != ~0u;
    }
    if (!q->haveSlot) {
        note("out of query slots");
        return;
    }
    q->timestamp = target == GL_TIMESTAMP;
    dkCmdBufReportCounter(cmd(), q->timestamp ? DkCounter_Timestamp : DkCounter_FragmentShaderInvocations, queryGpu(q->slot));
    q->active = false;
    q->issued = true;
    q->serial = currentSerial();
}
void x_glGetQueryObjectui64v(GLuint id, GLenum pname, GLuint64* v) {
    Query* q = g_queries.get(id);
    *v = 0;
    if (!q || !q->issued) return;
    if (pname == GL_QUERY_RESULT_AVAILABLE) {
        *v = serialDone(q->serial) ? 1 : 0;
        return;
    }
    waitSerial(q->serial);
    queryInvalidate(q->slot);
    uint64_t r[2];  // (a four-word report: the value, then the GPU timer)
    memcpy(r, queryCpu(q->slot), 16);
    // the timer ticks at 384/625 GHz (bottleneck.c measures 1.6273 ns a tick against the CPU's clock)
    *v = q->timestamp ? GLuint64(r[1] / 384u * 625u + r[1] % 384u * 625u / 384u) : GLuint64(r[0]);
}

GLsync x_glFenceSync(GLenum, GLbitfield) {
    Sync* s = new Sync;
    s->serial = currentSerial();
    return reinterpret_cast<GLsync>(s);
}
GLenum x_glClientWaitSync(GLsync sync, GLbitfield, GLuint64 timeout) {
    Sync* s = reinterpret_cast<Sync*>(sync);
    if (!s) return GL_WAIT_FAILED;
    if (serialDone(s->serial)) return GL_ALREADY_SIGNALED;
    if (s->serial >= currentSerial()) submit();  // the fence is in what is only recorded: send it, or nothing ever signals it
    if (timeout == 0) return serialDone(s->serial) ? GL_ALREADY_SIGNALED : GL_TIMEOUT_EXPIRED;
    waitSerial(s->serial);
    return GL_CONDITION_SATISFIED;
}
void x_glDeleteSync(GLsync sync) { delete reinterpret_cast<Sync*>(sync); }

// ------------------------------------------------------------------ shaders and programs

GLuint x_glCreateShader(GLenum type) {
    const GLuint n = g_shaders.gen();
    g_shaders.make(n)->type = type;
    return n;
}
void x_glShaderSource(GLuint sh, GLsizei count, const GLchar* const* str, const GLint* len) {
    Shader* s = g_shaders.get(sh);
    if (!s) return;
    s->source.clear();
    for (GLsizei i = 0; i < count; i++) {
        if (!str[i]) continue;
        if (len && len[i] >= 0) s->source.append(str[i], size_t(len[i]));
        else s->source.append(str[i]);
    }
}
void x_glCompileShader(GLuint) {}  // compiled with the program it is linked into
void x_glGetShaderiv(GLuint, GLenum pname, GLint* v) {
    *v = pname == GL_COMPILE_STATUS ? GL_TRUE : pname == GL_INFO_LOG_LENGTH ? 1 : 0;
}
void x_glGetShaderInfoLog(GLuint, GLsizei size, GLsizei* len, GLchar* log) {
    if (len) *len = 0;
    if (log && size > 0) log[0] = 0;
}
void x_glDeleteShader(GLuint s) { g_shaders.erase(s); }
GLuint x_glCreateProgram() {
    const GLuint n = g_programs.gen();
    g_programs.make(n);
    return n;
}
void x_glAttachShader(GLuint p, GLuint s) {
    if (Program* pr = g_programs.get(p)) pr->shaders.push_back(s);
}
void x_glLinkProgram(GLuint p) {
    Program* pr = g_programs.get(p);
    if (!pr) return;
    if (!linkProgram(*pr, p)) logmsg("gldk: program %u does not link: %.400s", p, pr->log.c_str());
}
void x_glGetProgramiv(GLuint p, GLenum pname, GLint* v) {
    *v = 0;
    if (pname == 0x91B1) {  // GL_COMPLETION_STATUS_KHR: asked without waiting (SMS_GX_DK_ASYNC_LINK, shader.cpp)
        Program* pr = g_programs.peek(p);
        *v = pr && !linkDone(*pr) ? GL_FALSE : GL_TRUE;
        return;
    }
    Program* pr = g_programs.get(p);
    if (!pr) return;
    switch (pname) {
        case GL_LINK_STATUS: *v = pr->linked ? GL_TRUE : GL_FALSE; break;
        case GL_INFO_LOG_LENGTH: *v = GLint(pr->log.size() + 1); break;
        default: break;
    }
}
void x_glGetProgramInfoLog(GLuint p, GLsizei size, GLsizei* len, GLchar* log) {
    Program* pr = g_programs.get(p);
    const std::string s = pr ? pr->log : std::string();
    const GLsizei n = size > 0 ? GLsizei(std::min(s.size(), size_t(size - 1))) : 0;
    if (log && size > 0) {
        memcpy(log, s.data(), size_t(n));
        log[n] = 0;
    }
    if (len) *len = n;
}
void x_glUseProgram(GLuint p) { S.prog = p; }
void x_glDeleteProgram(GLuint p) {
    if (S.prog == p) S.prog = 0;
    g_programs.erase(p);
}
void x_glBindAttribLocation(GLuint p, GLuint index, const GLchar* name) {
    if (Program* pr = g_programs.get(p)) pr->attribLoc[name] = GLint(index);
}
void x_glBindFragDataLocation(GLuint p, GLuint color, const GLchar* name) {
    if (Program* pr = g_programs.get(p)) pr->fragLoc[name] = GLint(color);
}
GLint x_glGetUniformLocation(GLuint p, const GLchar* name) {
    Program* pr = g_programs.get(p);
    if (!pr || !name) return -1;
    std::string base(name);
    int idx = 0;
    const size_t br = base.find('[');
    if (br != std::string::npos) {
        idx = atoi(base.c_str() + br + 1);
        base.resize(br);
    }
    auto it = pr->uniformLoc.find(base);
    auto n = pr->uniformNames.find(base);
    if (it == pr->uniformLoc.end() || n == pr->uniformNames.end() || idx < 0 || idx >= n->second) return -1;
    return it->second + idx;
}
GLint x_glGetAttribLocation(GLuint p, const GLchar* name) {
    Program* pr = g_programs.get(p);
    if (!pr || !name || !pr->linked) return -1;
    auto it = pr->attribOut.find(name);
    return it == pr->attribOut.end() ? -1 : GLint(it->second);
}
GLuint x_glGetUniformBlockIndex(GLuint p, const GLchar* name) {
    Program* pr = g_programs.get(p);
    if (!pr || !name) return GL_INVALID_INDEX;
    for (size_t i = 0; i < pr->blockNames.size(); i++)
        if (pr->blockNames[i] == name) return GLuint(i);
    return GL_INVALID_INDEX;
}
void x_glUniformBlockBinding(GLuint p, GLuint index, GLuint binding) {
    if (Program* pr = g_programs.get(p)) pr->blockBinding[index] = binding;
}

void setUniform(GLint loc, uint32_t comps, uint32_t count, const uint32_t* words) {
    Program* p = g_programs.get(S.prog);
    if (!p || loc < 0) return;
    auto it = p->locs.find(loc);
    if (it == p->locs.end()) {
        note("a glUniform at a location the program has no entry for");
        return;
    }
    const Loc& L = it->second;
    if (L.cols) {
        note("a glUniform*v at a matrix's location (glUniformMatrix*fv sets those)");
        return;
    }
    count = std::min(count, L.remaining);
    for (uint32_t e = 0; e < count; e++) {
        if (L.kind == 1) {
            if (L.off + e < 32) p->unit[L.off + e] = words[e * comps];
        } else {
            const size_t at = L.off + size_t(e) * 16;
            const size_t n = std::min(comps, L.comps) * 4;
            if (at + n <= p->shadow.size() && memcmp(&p->shadow[at], &words[e * comps], n)) {
                memcpy(&p->shadow[at], &words[e * comps], n);
                p->dirty = true;
            }
        }
    }
}
// glUniformMatrix*fv: count matrices of cols x cols floats (column-major, or row-major with transpose), each column into its
// std140 vec4
void setUniformMatrix(GLint loc, uint32_t cols, uint32_t count, GLboolean transpose, const GLfloat* v) {
    Program* p = g_programs.get(S.prog);
    if (!p || loc < 0 || !v) return;
    auto it = p->locs.find(loc);
    if (it == p->locs.end() || it->second.cols != cols) {
        note("a glUniformMatrix at a location that is not a matrix of that size");
        return;
    }
    const Loc& L = it->second;
    count = std::min(count, L.remaining);
    for (uint32_t e = 0; e < count; e++) {
        const GLfloat* m = v + size_t(e) * cols * cols;
        for (uint32_t c = 0; c < cols; c++) {
            float col[4] = {0, 0, 0, 0};
            for (uint32_t r = 0; r < cols; r++) col[r] = transpose ? m[r * cols + c] : m[c * cols + r];
            const size_t at = L.off + size_t(e) * L.stride + size_t(c) * 16;
            const size_t n = size_t(cols) * 4;
            if (at + n <= p->shadow.size() && memcmp(&p->shadow[at], col, n)) {
                memcpy(&p->shadow[at], col, n);
                p->dirty = true;
            }
        }
    }
}
void x_glUniformMatrix3fv(GLint loc, GLsizei n, GLboolean t, const GLfloat* v) { setUniformMatrix(loc, 3, uint32_t(n), t, v); }
void x_glUniformMatrix4fv(GLint loc, GLsizei n, GLboolean t, const GLfloat* v) { setUniformMatrix(loc, 4, uint32_t(n), t, v); }
void x_glUniform3fv(GLint loc, GLsizei n, const GLfloat* v) { setUniform(loc, 3, uint32_t(n), reinterpret_cast<const uint32_t*>(v)); }
void x_glUniform1i(GLint loc, GLint v) { setUniform(loc, 1, 1, reinterpret_cast<const uint32_t*>(&v)); }
void x_glUniform1f(GLint loc, GLfloat v) { setUniform(loc, 1, 1, reinterpret_cast<const uint32_t*>(&v)); }
void x_glUniform2f(GLint loc, GLfloat a, GLfloat b) {
    const float v[2] = {a, b};
    setUniform(loc, 2, 1, reinterpret_cast<const uint32_t*>(v));
}
void x_glUniform1iv(GLint loc, GLsizei n, const GLint* v) { setUniform(loc, 1, uint32_t(n), reinterpret_cast<const uint32_t*>(v)); }
void x_glUniform2iv(GLint loc, GLsizei n, const GLint* v) { setUniform(loc, 2, uint32_t(n), reinterpret_cast<const uint32_t*>(v)); }
void x_glUniform4iv(GLint loc, GLsizei n, const GLint* v) { setUniform(loc, 4, uint32_t(n), reinterpret_cast<const uint32_t*>(v)); }
void x_glUniform1fv(GLint loc, GLsizei n, const GLfloat* v) { setUniform(loc, 1, uint32_t(n), reinterpret_cast<const uint32_t*>(v)); }
void x_glUniform2fv(GLint loc, GLsizei n, const GLfloat* v) { setUniform(loc, 2, uint32_t(n), reinterpret_cast<const uint32_t*>(v)); }
void x_glUniform4fv(GLint loc, GLsizei n, const GLfloat* v) { setUniform(loc, 4, uint32_t(n), reinterpret_cast<const uint32_t*>(v)); }

void x_glProgramParameteri(GLuint, GLenum, GLint) {}
void x_glMaxShaderCompilerThreadsKHR(GLuint) {}

#define P(n) {#n, reinterpret_cast<void*>(&x_##n)}
}  // namespace

const ProcEntry kObjectProcs[] = {
    P(glGenBuffers), P(glDeleteBuffers), P(glBindBuffer), P(glBufferData), P(glBufferStorage), P(glBufferSubData),
    P(glBindBufferBase), P(glBindBufferRange), P(glMapBufferRange), P(glUnmapBuffer),
    P(glGenVertexArrays), P(glBindVertexArray), P(glDeleteVertexArrays), P(glVertexAttribPointer), P(glVertexAttribIPointer),
    P(glEnableVertexAttribArray), P(glDisableVertexAttribArray), P(glVertexAttrib4f), P(glVertexAttribI4ui),
    P(glGenTextures), P(glDeleteTextures), P(glActiveTexture), P(glBindTexture), P(glTexImage2D), P(glTexSubImage2D),
    P(glCompressedTexImage2D), P(glCompressedTexSubImage2D), P(glTexParameteri), P(glTexParameterf), P(glGenerateMipmap),
    P(glGenSamplers), P(glDeleteSamplers), P(glBindSampler), P(glSamplerParameteri), P(glSamplerParameterf),
    P(glGenFramebuffers), P(glDeleteFramebuffers), P(glBindFramebuffer), P(glFramebufferTexture2D),
    P(glFramebufferRenderbuffer), P(glCheckFramebufferStatus), P(glGenRenderbuffers), P(glDeleteRenderbuffers),
    P(glBindRenderbuffer), P(glRenderbufferStorage), P(glRenderbufferStorageMultisample),
    P(glGenQueries), P(glDeleteQueries), P(glBeginQuery), P(glEndQuery), P(glGetQueryObjectuiv),
    P(glQueryCounter), P(glGetQueryObjectui64v),
    P(glFenceSync), P(glClientWaitSync), P(glDeleteSync),
    P(glCreateShader), P(glShaderSource), P(glCompileShader), P(glGetShaderiv), P(glGetShaderInfoLog), P(glDeleteShader),
    P(glCreateProgram), P(glAttachShader), P(glLinkProgram), P(glGetProgramiv), P(glGetProgramInfoLog), P(glUseProgram),
    P(glDeleteProgram), P(glBindAttribLocation), P(glBindFragDataLocation), P(glGetUniformLocation),
    P(glGetUniformBlockIndex), P(glUniformBlockBinding), P(glUniform1i), P(glUniform1iv), P(glUniform2iv), P(glUniform4iv),
    P(glUniform1f), P(glUniform2f), P(glUniform1fv), P(glUniform2fv), P(glUniform4fv),
    P(glGetAttribLocation), P(glUniform3fv), P(glUniformMatrix3fv), P(glUniformMatrix4fv),
    P(glProgramParameteri), P(glMaxShaderCompilerThreadsKHR),
};
#undef P
const size_t kObjectProcCount = sizeof kObjectProcs / sizeof kObjectProcs[0];

// ------------------------------------------------------------------ the images behind the textures (used by draws)

DkImageFormat dkFormat(GLenum f, bool& compressed, bool& depth, uint32_t& bpp) {
    compressed = depth = false;
    bpp = 4;
    switch (f) {
        case GL_RGBA8: case GL_RGBA: return DkImageFormat_RGBA8_Unorm;
        case GL_RGBA32F: bpp = 16; return DkImageFormat_RGBA32_Float;
        case GL_R8: bpp = 1; return DkImageFormat_R8_Unorm;  // (patch 127) single-channel EFB copies (SMS_GX_COPY_R8)
        case GL_DEPTH_COMPONENT24: case GL_DEPTH_COMPONENT: case GL_DEPTH24_STENCIL8: case GL_DEPTH_COMPONENT32:
        case GL_DEPTH_COMPONENT16: case GL_DEPTH_COMPONENT32F:
            depth = true;
            return DkImageFormat_Z24S8;
        case kDXT1: compressed = true; bpp = 8; return DkImageFormat_RGB_BC1;
        case kDXT1A: compressed = true; bpp = 8; return DkImageFormat_RGBA_BC1;
        // (16 bytes a block: texture packs in DDS, tools/texpak makes BC1 and BC7)
        case kDXT3: compressed = true; bpp = 16; return DkImageFormat_RGBA_BC2;
        case kDXT5: compressed = true; bpp = 16; return DkImageFormat_RGBA_BC3;
        case kBPTC: compressed = true; bpp = 16; return DkImageFormat_RGBA_BC7_Unorm;
        default: return DkImageFormat_None;
    }
}

DkGpuAddr g_lastColor = ~DkGpuAddr(0), g_lastDepth = ~DkGpuAddr(0);
static bool envOn(const char* name, bool def) {
    const char* e = getenv(name);
    return e && *e ? atoi(e) != 0 : def;
}
bool leanBarriers() {
    static int on = -1;
    if (on < 0) {
        on = envOn("SMS_GX_DK_LEAN_BARRIERS", true) ? 1 : 0;
        logmsg("gldk: barriers %s (SMS_GX_DK_LEAN_BARRIERS)", on ? "without L2 flushes, none within a render pass" : "as before (L2 flushed at each)");
    }
    return on != 0;
}
bool leanClears() {
    static int on = -1;
    if (on < 0) {
        on = envOn("SMS_GX_DK_LEAN_CLEARS", true) ? 1 : 0;
        logmsg("gldk: clears %s (SMS_GX_DK_LEAN_CLEARS)", on ? "without a full barrier after them" : "with a full barrier after them, as before");
    }
    return on != 0;
}
bool compressTargets() {
    static int on = -1;
    if (on < 0) {
        on = envOn("SMS_GX_DK_COMPRESS", false) ? 1 : 0;
        logmsg("gldk: render targets %s (SMS_GX_DK_COMPRESS)", on ? "compressed by the GPU" : "uncompressed");
    }
    return on != 0;
}

void imageBarrier() {
    if (!g_imagesDirty) return;
    // Zcull only after a depth was filled by a clear (g_zcullDirty): the invalidate with render targets bound hung the GPU
    // (99zo: the L2 only for SMS_GX_DK_LEAN_BARRIERS=0: uploads come from memory the CPU wrote before the segment was
    // submitted, which deko3d's flush makes visible; the copy engine writes through the L2 like the other GPU units)
    barrier(DkBarrier_Full, DkInvalidateFlags_Image | (leanBarriers() ? 0 : DkInvalidateFlags_L2Cache) |
                                (g_zcullDirty ? DkInvalidateFlags_Zcull : 0));
    g_imagesDirty = g_zcullDirty = false;
}

namespace {

void uploadLevel(Texture& t, uint32_t l) {
    const Level& v = t.lv[l];
    if (v.data.empty()) return;
    const uint32_t bytes = uint32_t(v.data.size());
    // a depth level holding one value (what a glClear left) is filled by a depth clear: a copy into a depth image passes
    // by Zcull and the depth compression, and the depth test then reads other values than the copied ones
    if (t.depth && t.levels == 1) {
        uint32_t z0;
        memcpy(&z0, v.data.data(), 4);
        bool same = true;
        for (uint32_t i = 1; i < v.w * v.h && same; i++) {
            uint32_t z;
            memcpy(&z, &v.data[size_t(i) * 4], 4);
            same = z == z0;
        }
        if (same) {
            const DkImageView* none = nullptr;
            dkCmdBufBindRenderTargets(cmd(), &none, 0, &t.view);
            const DkScissor all = {0, 0, v.w, v.h};
            dkCmdBufSetScissors(cmd(), 0, &all, 1);
            dkCmdBufClearDepthStencil(cmd(), true, float(z0 & 0xFFFFFF) / 16777215.0f, 0xFF, 0);
            g_rtDirty = true;
            g_imagesDirty = g_zcullDirty = true;
            return;
        }
    }
    uploadRect(t, l, 0, 0, v.w, v.h, v.data.data(), bytes);
}

}  // namespace

bool makeTexture(Texture& t, GLuint name) {
    if (t.made) return true;
    if (t.failed) return false;
    t.failed = true;
    if (t.lv.empty() || !t.lv[0].set) {
        note("texture " + std::to_string(name) + " used without a level 0");
        return false;
    }
    if (t.fmt == DkImageFormat_None) {
        note("texture format " + std::to_string(t.ifmt) + " not handled");
        return false;
    }
    uint32_t n = 0;
    while (n < t.lv.size() && t.lv[n].set && int(n) <= t.maxLevel) n++;
    if (t.genMips && !t.compressed) {
        uint32_t chain = 1;
        for (uint32_t d = std::max(t.lv[0].w, t.lv[0].h); d > 1; d >>= 1) chain++;
        n = std::max(n, std::min<uint32_t>(chain, uint32_t(t.maxLevel) + 1));
    }
    uint32_t flags = t.compressed ? DkImageFlags_Usage2DEngine : DkImageFlags_UsageRender | DkImageFlags_Usage2DEngine;  // the 2D engine does the uploads' copies
    // why (99zp, SMS_GX_DK_COMPRESS=1 on, off by default until measured on the console): Mesa (nouveau) never used the
    // GPU's colour and depth compression on the Switch. The EFB, the XFB and their depth take it here: fewer bytes per
    // depth test, blend and clear at 1.5x and 2x. Only big render targets the game never fills from the CPU (each image
    // becomes a big page, 128 KiB, of the heap; small EFB copies stay as they were); the GPU's own units read and write a
    // compressed image through its L2 like any other, only the CPU (never here: the heap has no CPU mapping) and the
    // display could not, and the window's images are not among them.
    if (!t.compressed && t.rt && n == 1 && t.lv[0].w >= 512 && t.lv[0].h >= 256 && t.lv[0].data.empty() && compressTargets())
        flags |= DkImageFlags_HwCompression;
    if (!makeImage(t, t.fmt, t.lv[0].w, t.lv[0].h, n, flags)) return false;
    for (uint32_t l = 0; l < n && l < t.lv.size(); l++) {
        if (t.lv[l].set) uploadLevel(t, l);
        t.lv[l].data.clear();
        t.lv[l].data.shrink_to_fit();
    }
    t.failed = false;
    if (t.genMips && n > 1) {
        t.genMips = true;
        GLuint keep = S.unitTex[S.activeUnit];
        (void)keep;
        // the levels above 0 from level 0
        for (uint32_t l = 1; l < n; l++) {
            DkImageView s = t.view, d = t.view;
            s.mipLevelOffset = uint8_t(l - 1);
            s.mipLevelCount = 1;
            d.mipLevelOffset = uint8_t(l);
            d.mipLevelCount = 1;
            const DkImageRect sr = {0, 0, 0, std::max(1u, t.w >> (l - 1)), std::max(1u, t.h >> (l - 1)), 1};
            const DkImageRect dr = {0, 0, 0, std::max(1u, t.w >> l), std::max(1u, t.h >> l), 1};
            barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_L2Cache);
            dkCmdBufBlitImage(cmd(), &s, &sr, &d, &dr, DkBlitFlag_FilterLinear, 0);
        }
    }
    g_imagesDirty = true;
    return true;
}

Texture* colorOf(GLuint fbo) {
    if (!fbo) return acquireDefaultFramebuffer() ? &g_fb0 : nullptr;
    Fbo* f = g_fbos.get(fbo);
    if (!f || !f->color) return nullptr;
    Texture* t = g_textures.get(f->color);
    return t && makeTexture(*t, f->color) ? t : nullptr;
}

Texture* depthOf(GLuint fbo) {
    if (!fbo) return g_fb0z.made ? &g_fb0z : nullptr;
    Fbo* f = g_fbos.get(fbo);
    if (!f || !f->depth) return nullptr;
    Texture* t = g_textures.get(f->depth);
    return t && makeTexture(*t, f->depth) ? t : nullptr;
}

void glInit() {
    S = State{};
    for (auto& v : S.attrConst) {
        const float one = 1.0f;
        memcpy(&v[3], &one, 4);
    }
    S.vp[2] = S.sc[2] = int32_t(D.winW);
    S.vp[3] = S.sc[3] = int32_t(D.winH);
}

void glShutdown() {
    for (auto& b : g_buffers.m) freeMem(b.second->m);
    for (auto& t : g_textures.m) releaseImage(*t.second);
    for (auto& q : g_queries.m)
        if (q.second->haveSlot) queryFree(q.second->slot);
    g_buffers = Table<Buffer>{};
    g_textures = Table<Texture>{};
    g_samplers = Table<Sampler>{};
    g_vaos = Table<Vao>{};
    g_fbos = Table<Fbo>{};
    g_queries = Table<Query>{};
    g_programs = Table<Program>{};
    g_shaders = Table<Shader>{};
}

}  // namespace gldk
