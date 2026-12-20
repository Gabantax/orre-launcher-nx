// gldk: the GLSL rewrite for uam. See gldk_shader.cpp for what it does and why.
#include "gldk_rewrite.h"

#include <string.h>

#include <algorithm>

namespace gldk {
namespace rw {

namespace {

inline uint32_t alignUp(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }

struct TypeInfo {
    const char* name;
    uint32_t bytes, align, comps;
    uint32_t cols = 0;  // a matrix: its columns (std140: each one a vec4)
};
const TypeInfo kTypes[] = {
    {"float", 4, 4, 1}, {"int", 4, 4, 1}, {"uint", 4, 4, 1}, {"bool", 4, 4, 1},
    {"vec2", 8, 8, 2},  {"ivec2", 8, 8, 2}, {"uvec2", 8, 8, 2},
    {"vec3", 12, 16, 3}, {"ivec3", 12, 16, 3}, {"uvec3", 12, 16, 3},
    {"vec4", 16, 16, 4}, {"ivec4", 16, 16, 4}, {"uvec4", 16, 16, 4},
    // (the launcher's model shaders, model/dexmodel.c: column-major, comps = the rows of a column)
    {"mat3", 48, 16, 3, 3}, {"mat4", 64, 16, 4, 4},
};
const TypeInfo* typeOf(const std::string& t) {
    for (const TypeInfo& i : kTypes)
        if (t == i.name) return &i;
    return nullptr;
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }
bool isWord(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

void skipWs(const std::string& s, size_t& i) {
    while (i < s.size() && isSpace(s[i])) i++;
}
bool readWord(const std::string& s, size_t& i, std::string& out) {
    const size_t b = i;
    while (i < s.size() && isWord(s[i])) i++;
    out.assign(s, b, i - b);
    return i > b;
}
bool eat(const std::string& s, size_t& i, const char* lit) {
    const size_t n = strlen(lit);
    if (s.compare(i, n, lit) != 0) return false;
    i += n;
    return true;
}

struct UDecl {
    std::string indent, type, name;
    int n = 0;  // array length, 0: not an array
};

// ^(\s*)uniform\s+(\w+)\s+(\w+)\s*(?:\[(\d+)\])?\s*;\s*(//.*)?$
bool parseUniform(const std::string& line, UDecl& u) {
    size_t i = 0;
    skipWs(line, i);
    u.indent.assign(line, 0, i);
    if (!eat(line, i, "uniform") || i >= line.size() || !isSpace(line[i])) return false;
    skipWs(line, i);
    if (!readWord(line, i, u.type)) return false;
    if (i >= line.size() || !isSpace(line[i])) return false;
    skipWs(line, i);
    if (!readWord(line, i, u.name)) return false;
    skipWs(line, i);
    u.n = 0;
    if (i < line.size() && line[i] == '[') {
        i++;
        std::string d;
        if (!readWord(line, i, d) || d.find_first_not_of("0123456789") != std::string::npos) return false;
        u.n = atoi(d.c_str());
        if (i >= line.size() || line[i] != ']') return false;
        i++;
        skipWs(line, i);
    }
    if (i >= line.size() || line[i] != ';') return false;
    i++;
    skipWs(line, i);
    return i == line.size() || line.compare(i, 2, "//") == 0;
}

// ^(\s*)layout\(std140\)\s+uniform\s+(\w+)
bool parseBlock(const std::string& line, std::string& name, size_t& layoutAt) {
    size_t i = 0;
    skipWs(line, i);
    layoutAt = i;
    if (!eat(line, i, "layout(std140)") || i >= line.size() || !isSpace(line[i])) return false;
    skipWs(line, i);
    if (!eat(line, i, "uniform") || i >= line.size() || !isSpace(line[i])) return false;
    skipWs(line, i);
    return readWord(line, i, name);
}

// ^(\s*)gl_ClipDistance\[(\d)\]\s*=\s*(.+);\s*$
bool parseClip(const std::string& line, std::string& indent, int& idx, std::string& expr) {
    size_t i = 0;
    skipWs(line, i);
    indent.assign(line, 0, i);
    if (!eat(line, i, "gl_ClipDistance[")) return false;
    if (i >= line.size() || line[i] < '0' || line[i] > '9') return false;
    idx = line[i++] - '0';
    if (i >= line.size() || line[i] != ']') return false;
    i++;
    skipWs(line, i);
    if (i >= line.size() || line[i] != '=') return false;
    i++;
    skipWs(line, i);
    size_t e = line.size();
    while (e > i && isSpace(line[e - 1])) e--;
    if (e <= i + 1 || line[e - 1] != ';') return false;
    expr.assign(line, i, e - 1 - i);
    return !expr.empty();
}

bool isSampler(const std::string& t) {
    return t.compare(0, 7, "sampler") == 0 || t.compare(0, 8, "isampler") == 0 || t.compare(0, 8, "usampler") == 0;
}

bool startsWord(const std::string& line, const char* w) {
    size_t i = 0;
    skipWs(line, i);
    const size_t n = strlen(w);
    return line.compare(i, n, w) == 0 && i + n < line.size() && isSpace(line[i + n]);
}

std::string normVary(const std::string& n) { return n.compare(0, 3, "vl_") == 0 ? "v_" + n.substr(3) : n; }

struct InOut {
    size_t start, end;  // the match in the line (qualifier included)
    bool out;
    std::string type, name;
};

// \b((?:flat|noperspective|smooth|centroid)\s+)?(in|out)\s+(\w+)\s+(\w+)(\[\])?\s*;  (all of them in a line)
std::vector<InOut> findInOut(const std::string& line) {
    std::vector<InOut> r;
    size_t i = 0;
    std::string prev;
    size_t prevStart = std::string::npos, prevEnd = 0;
    while (i < line.size()) {
        if (!isWord(line[i])) { i++; continue; }
        const size_t ws = i;
        std::string w;
        readWord(line, i, w);
        const bool wordStart = ws == 0 || !isWord(line[ws - 1]);
        if (wordStart && (w == "in" || w == "out")) {
            size_t j = i;
            if (j < line.size() && isSpace(line[j])) {
                skipWs(line, j);
                std::string type, name;
                if (readWord(line, j, type) && j < line.size() && isSpace(line[j])) {
                    skipWs(line, j);
                    if (readWord(line, j, name)) {
                        if (j + 1 < line.size() && line[j] == '[' && line[j + 1] == ']') j += 2;
                        skipWs(line, j);
                        if (j < line.size() && line[j] == ';') {
                            size_t start = ws;
                            if ((prev == "flat" || prev == "noperspective" || prev == "smooth" || prev == "centroid") &&
                                prevStart != std::string::npos) {
                                bool gap = true;
                                for (size_t k = prevEnd; k < ws; k++) gap = gap && isSpace(line[k]);
                                if (gap && ws > prevEnd) start = prevStart;
                            }
                            r.push_back({start, j + 1, w == "out", type, name});
                            i = j + 1;
                            prev.clear();
                            continue;
                        }
                    }
                }
            }
        }
        prev = w;
        prevStart = ws;
        prevEnd = i;
    }
    return r;
}

std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> v;
    size_t b = 0;
    for (;;) {
        const size_t e = s.find('\n', b);
        if (e == std::string::npos) {
            v.push_back(s.substr(b));
            break;
        }
        v.push_back(s.substr(b, e - b));
        b = e + 1;
    }
    return v;
}

}  // namespace

bool rewriteProgram(const std::map<std::string, int>& attribLoc, const std::map<std::string, int>& fragLoc, std::vector<StageSrc> in,
                    Rewritten& out) {
    std::stable_sort(in.begin(), in.end(), [](const StageSrc& a, const StageSrc& b) { return a.st < b.st; });
    std::vector<std::vector<std::string>> lines;
    for (const StageSrc& s : in) lines.push_back(splitLines(s.src));
    // the program's loose uniforms and samplers, in declaration order (vertex, geometry, fragment); blocks by name
    std::vector<Item>& items = out.items;
    std::vector<std::string> samplerNames;
    bool clip = false;
    for (size_t k = 0; k < in.size(); k++) {
        if (in[k].st == VS && in[k].src.find("gl_ClipDistance") != std::string::npos) clip = true;
        for (const std::string& line : lines[k]) {
            UDecl u;
            std::string bname;
            size_t at;
            if (parseBlock(line, bname, at)) {
                if (std::find(out.blocks.begin(), out.blocks.end(), bname) == out.blocks.end()) out.blocks.push_back(bname);
                continue;
            }
            if (!parseUniform(line, u)) continue;
            bool seen = false;
            for (const Item& it : items) seen = seen || it.name == u.name;
            if (seen) continue;
            Item it;
            it.name = u.name;
            it.type = u.type;
            it.n = u.n;
            it.count = u.n ? uint32_t(u.n) : 1;
            if (isSampler(u.type)) {
                it.kind = 1;
            } else if (const TypeInfo* t = typeOf(u.type)) {
                it.comps = t->comps;
                it.cols = t->cols;
                if (t->cols) it.stride = 16 * t->cols;
            } else {
                out.error = "uniform type " + u.type + " not handled: " + line;
                return false;
            }
            items.push_back(it);
        }
    }
    if (clip) {
        Item c;
        c.name = "gldk_clip";
        c.type = "int";
        items.push_back(c);
    }
    // std140 offsets; sampler slots
    uint32_t off = 0, slot = 0;
    for (Item& it : items) {
        if (it.kind == 1) {
            it.off = slot;
            slot += it.count;
            continue;
        }
        const TypeInfo* t = typeOf(it.type);
        if (it.n) {
            off = alignUp(off, 16);
            it.off = off;
            off += it.stride * uint32_t(it.n);
        } else {
            off = alignUp(off, t->align);
            it.off = off;
            off += t->bytes;
        }
        if (it.name == "gldk_clip") out.clipOff = int32_t(it.off);
    }
    out.looseBytes = alignUp(off, 16);
    out.slots = slot;
    bool anyLoose = false;
    std::string block = "layout(std140, binding = " + std::to_string(kLooseBinding) + ") uniform GldkLoose {\n";
    for (const Item& it : items) {
        if (it.kind == 1) continue;
        anyLoose = true;
        block += "  layout(offset = " + std::to_string(it.off) + ") " + it.type + " " + it.name;
        if (it.n) block += "[" + std::to_string(it.n) + "]";
        block += ";\n";
    }
    block += "};";
    // varying locations: the vertex shader's outputs, in order
    std::map<std::string, int> vary;
    for (size_t k = 0; k < in.size(); k++)
        if (in[k].st == VS)
            for (const std::string& line : lines[k])
                for (const InOut& io : findInOut(line))
                    if (io.out) vary.emplace(normVary(io.name), int(vary.size()));
    std::map<std::string, int> freeAttr;
    for (size_t k = 0; k < in.size(); k++) {
        const uint32_t st = in[k].st;
        std::vector<std::string>& ls = lines[k];
        if (ls.empty() || ls[0].compare(0, 8, "#version") != 0) {
            out.error = "a shader without #version";
            return false;
        }
        ls[0] = "#version 460";
        std::string res;
        res.reserve(in[k].src.size() + 1024);
        size_t blockAt = std::string::npos;
        bool wroteBlock = false;
        auto put = [&](const std::string& l) {
            res += l;
            res += '\n';
        };
        for (const std::string& line0 : ls) {
            std::string line = line0;
            UDecl u;
            if (parseUniform(line, u)) {
                size_t slotOf = ~size_t(0);
                for (const Item& it : items)
                    if (it.kind == 1 && it.name == u.name) slotOf = it.off;
                if (slotOf != ~size_t(0)) {
                    put(u.indent + "layout(binding = " + std::to_string(slotOf) + ") uniform " + u.type + " " + u.name +
                        (u.n ? "[" + std::to_string(u.n) + "]" : std::string()) + ";");
                } else if (blockAt == std::string::npos) {
                    blockAt = res.size();
                }
                continue;
            }
            std::string bname;
            size_t layoutAt;
            if (parseBlock(line, bname, layoutAt)) {
                const size_t idx = size_t(std::find(out.blocks.begin(), out.blocks.end(), bname) - out.blocks.begin());
                line.replace(layoutAt, 14, "layout(std140, binding = " + std::to_string(idx) + ")");
            }
            std::string indent, expr;
            int ci;
            std::string tail;
            if (parseClip(line, indent, ci, expr) && st == VS) {
                line = indent + "gl_ClipDistance[" + std::to_string(ci) + "] = ((gldk_clip & " + std::to_string(1 << ci) +
                       ") != 0) ? (" + expr + ") : 1.0;";
            }
            // why: deko3d turns all 8 clip distances on (ClipDistanceEnable 0xFF, no API to change it); a stage that
            // writes only [0] and [1] leaves [2..7] as old register contents
            if (parseClip(line0, indent, ci, expr) && ci == 1 && (st == VS || st == GS)) {
                const size_t g = expr.find("gl_in[");
                for (int c = 2; c < 8; c++) {
                    tail += indent + "gl_ClipDistance[" + std::to_string(c) + "] = ";
                    if (st == GS && g != std::string::npos && g + 6 < expr.size())
                        tail += "gl_in[" + std::string(1, expr[g + 6]) + "].gl_ClipDistance[" + std::to_string(c) + "];\n";
                    else
                        tail += "1.0;\n";
                }
            }
            if (startsWord(line, "flat") || startsWord(line, "noperspective") || startsWord(line, "smooth") ||
                startsWord(line, "centroid") || startsWord(line, "in") || startsWord(line, "out")) {
                const std::vector<InOut> ios = findInOut(line);
                if (!ios.empty()) {
                    std::string nl;
                    size_t at = 0;
                    for (const InOut& io : ios) {
                        int l = -1;
                        if (st == VS && !io.out) {
                            auto a = attribLoc.find(io.name);
                            if (a != attribLoc.end()) {
                                l = a->second;
                            } else {
                                auto f = freeAttr.find(io.name);
                                if (f == freeAttr.end()) {
                                    int c = 0;
                                    for (;; c++) {
                                        bool used = false;
                                        for (auto& x : attribLoc) used = used || x.second == c;
                                        for (auto& x : freeAttr) used = used || x.second == c;
                                        if (!used) break;
                                    }
                                    f = freeAttr.emplace(io.name, c).first;
                                }
                                l = f->second;
                            }
                        } else if (st == FS && io.out) {
                            auto f = fragLoc.find(io.name);
                            l = f == fragLoc.end() ? 0 : f->second;
                        } else {
                            auto v = vary.find(normVary(io.name));
                            if (v == vary.end()) {
                                out.error = "no location for " + io.name;
                                return false;
                            }
                            l = v->second;
                        }
                        if (st == VS && !io.out) out.attribs[io.name] = l;  // for glGetAttribLocation
                        nl.append(line, at, io.start - at);
                        nl += "layout(location = " + std::to_string(l) + ") ";
                        nl.append(line, io.start, io.end - io.start);
                        at = io.end;
                    }
                    nl.append(line, at, std::string::npos);
                    line = nl;
                }
            }
            put(line);
            res += tail;
            // a vertex stage without clip distances still has to write all 8
            if (st == VS && !clip) {
                size_t i = 0;
                skipWs(line, i);
                if (eat(line, i, "void")) {
                    skipWs(line, i);
                    if (eat(line, i, "main")) {
                        skipWs(line, i);
                        if (eat(line, i, "(")) {
                            skipWs(line, i);
                            if (eat(line, i, ")")) {
                                skipWs(line, i);
                                if (i < line.size() && line[i] == '{') {
                                    i++;
                                    skipWs(line, i);
                                }
                                if (i >= line.size()) {
                                    for (int c = 0; c < 8; c++) res += "  gl_ClipDistance[" + std::to_string(c) + "] = 1.0;\n";
                                }
                            }
                        }
                    }
                }
            }
        }
        if (blockAt == std::string::npos && st == VS && clip) {
            // the first line after #version
            blockAt = res.find('\n') + 1;
        }
        if (blockAt != std::string::npos && anyLoose) {
            res.insert(blockAt, block + "\n");
            wroteBlock = true;
        }
        (void)wroteBlock;
        out.stages.push_back({st, std::move(res)});
    }
    return true;
}

}  // namespace rw
}  // namespace gldk
