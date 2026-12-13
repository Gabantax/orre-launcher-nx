#include "title_logo.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <new>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <unordered_set>
#include <utility>
#include <vector>

// (the backdrop's JPEG: the port's own copy, its functions kept to this file as sms_gx has its own)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../ext/sms_gx/src/third_party/stb_image.h"
#pragma GCC diagnostic pop

namespace {

struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};

static void set_error(char* error, size_t size, const char* message)
{
    if (error && size) snprintf(error, size, "%s", message);
}

static uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }
static int16_t bes16(const uint8_t* p) { return (int16_t)be16(p); }
static uint32_t be32(const uint8_t* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static int32_t bes32(const uint8_t* p) { return (int32_t)be32(p); }

static bool read_at(FILE* file, uint64_t file_size, uint64_t offset, size_t size,
                    std::vector<uint8_t>& out)
{
    if (offset > file_size || size > file_size - offset || offset > (uint64_t)INT64_MAX) return false;
    out.resize(size);
    if (fseeko(file, (off_t)offset, SEEK_SET) != 0) return false;
    return !size || fread(out.data(), 1, size, file) == size;
}

// Where a file of the disc is (its path from the root, as "movie/openingdemo.thp"): its offset and size in the ISO.
static bool disc_file(FILE* iso, uint64_t iso_size, const char* game_id, const char* wanted,
                      uint32_t& file_offset, uint32_t& file_size, char* error, size_t error_size)
{
    std::vector<uint8_t> header;
    if (!read_at(iso, iso_size, 0, 0x440, header) || header.size() < 0x440) {
        set_error(error, error_size, "the disc header is incomplete");
        return false;
    }
    if (memcmp(header.data(), game_id, 6) || be32(header.data() + 0x1c) != 0xc2339f3d) {
        set_error(error, error_size, "the ISO is not the expected GameCube disc");
        return false;
    }

    const uint32_t fst_offset = be32(header.data() + 0x424);
    const uint32_t fst_size = be32(header.data() + 0x428);
    if (!fst_size || fst_size > 0x1000000) {
        set_error(error, error_size, "the disc file table is invalid");
        return false;
    }
    std::vector<uint8_t> fst;
    if (!read_at(iso, iso_size, fst_offset, fst_size, fst) || fst.size() < 12) {
        set_error(error, error_size, "the disc file table is incomplete");
        return false;
    }
    const uint32_t count = be32(fst.data() + 8);
    const uint64_t entries_size = (uint64_t)count * 12;
    if (!count || entries_size > fst.size()) {
        set_error(error, error_size, "the disc file table is damaged");
        return false;
    }

    struct Directory { uint32_t end; std::string path; };
    std::vector<Directory> dirs;
    dirs.push_back({count, ""});
    file_offset = file_size = 0;
    const size_t strings = (size_t)entries_size;
    for (uint32_t i = 1; i < count; i++) {
        while (!dirs.empty() && i >= dirs.back().end) dirs.pop_back();
        if (dirs.empty()) {
            set_error(error, error_size, "the disc file table has invalid directories");
            return false;
        }
        const uint8_t* entry = fst.data() + (size_t)i * 12;
        const uint32_t word = be32(entry), name_offset = word & 0x00ffffff;
        const size_t name_at = strings + name_offset;
        if (name_at >= fst.size()) {
            set_error(error, error_size, "the disc file table has an invalid filename");
            return false;
        }
        const uint8_t* nul = (const uint8_t*)memchr(fst.data() + name_at, 0, fst.size() - name_at);
        if (!nul) {
            set_error(error, error_size, "the disc file table has an unterminated filename");
            return false;
        }
        const std::string name((const char*)fst.data() + name_at, (size_t)(nul - (fst.data() + name_at)));
        const bool is_dir = (word >> 24) == 1;
        if (!is_dir && dirs.back().path + name == wanted) {
            file_offset = be32(entry + 4);
            file_size = be32(entry + 8);
            break;
        }
        if (is_dir) {
            const uint32_t end = be32(entry + 8);
            if (end <= i || end > count) {
                set_error(error, error_size, "the disc file table has an invalid directory range");
                return false;
            }
            dirs.push_back({end, dirs.back().path + name + "/"});
        }
    }
    if (!file_size || (uint64_t)file_offset + file_size > iso_size) {
        if (error && error_size) snprintf(error, error_size, "%s is missing from the disc", wanted);
        return false;
    }
    return true;
}

static bool title_archive(FILE* iso, uint64_t iso_size, const char* game_id,
                          std::vector<uint8_t>& archive, char* error, size_t error_size)
{
    uint32_t offset, size;
    if (!disc_file(iso, iso_size, game_id, "title.fsys", offset, size, error, error_size)) return false;
    if (!read_at(iso, iso_size, offset, size, archive)) {
        set_error(error, error_size, "title.fsys is incomplete");
        return false;
    }
    return true;
}

static bool lzss(const uint8_t* source, size_t source_size, size_t expected,
                 std::vector<uint8_t>& out)
{
    if (source_size < 8 || memcmp(source, "LZSS", 4)) return false;
    const uint32_t declared = be32(source + 4);
    if (!declared || declared > 32 * 1024 * 1024 || declared != expected) return false;
    out.resize(declared);
    uint8_t ring[4096] = {};
    size_t from = 16, to = 0;
    unsigned write = 0xfee, flags = 0;
    while (from < source_size && to < out.size()) {
        flags >>= 1;
        if (!(flags & 0x100)) {
            if (from >= source_size) break;
            flags = source[from++] | 0xff00;
            if (from >= source_size) break;
        }
        if (flags & 1) {
            const uint8_t byte = source[from++];
            out[to++] = byte;
            ring[write] = byte;
            write = (write + 1) & 0xfff;
        } else {
            if (from + 1 >= source_size) break;
            const uint8_t low = source[from++], high = source[from++];
            const unsigned offset = low | ((high & 0xf0) << 4);
            const unsigned length = (high & 0x0f) + 3;
            for (unsigned k = 0; k < length && to < out.size(); k++) {
                const uint8_t byte = ring[(offset + k) & 0xfff];
                out[to++] = byte;
                ring[write] = byte;
                write = (write + 1) & 0xfff;
            }
        }
    }
    return to == out.size();
}

static bool fsys_member(const std::vector<uint8_t>& archive, const char* wanted,
                       std::vector<uint8_t>& member, char* error, size_t error_size)
{
    if (archive.size() < 0x40 || memcmp(archive.data(), "FSYS", 4)) {
        set_error(error, error_size, "title.fsys is damaged");
        return false;
    }
    const uint32_t count = be32(archive.data() + 0x0c);
    const uint32_t table = be32(archive.data() + 0x18);
    if (!count || table > archive.size() - 4) {
        set_error(error, error_size, "title.fsys has an invalid entry table");
        return false;
    }
    const uint32_t list = be32(archive.data() + table);
    if ((uint64_t)list + (uint64_t)count * 4 > archive.size()) {
        set_error(error, error_size, "title.fsys has a truncated entry table");
        return false;
    }

    for (uint32_t i = 0; i < count; i++) {
        const uint32_t record = be32(archive.data() + list + i * 4);
        if ((uint64_t)record + 40 > archive.size()) {
            set_error(error, error_size, "title.fsys has an invalid entry");
            return false;
        }
        const uint32_t name_offset = be32(archive.data() + record + 36);
        if (name_offset >= archive.size()) continue;
        const uint8_t* name_end = (const uint8_t*)memchr(archive.data() + name_offset, 0, archive.size() - name_offset);
        if (!name_end || strcmp((const char*)archive.data() + name_offset, wanted)) continue;

        const uint32_t offset = be32(archive.data() + record + 4);
        const uint32_t size = be32(archive.data() + record + 8);
        const uint32_t flags = be32(archive.data() + record + 12);
        const uint32_t stored_size = be32(archive.data() + record + 20);
        const bool compressed = (flags & 0x80000000u) != 0;
        const uint32_t read_size = compressed ? stored_size : size;
        if (!size || size > 32 * 1024 * 1024 || (uint64_t)offset + read_size > archive.size()) {
            set_error(error, error_size, "the title asset has an invalid size");
            return false;
        }
        const uint8_t* source = archive.data() + offset;
        if (compressed && read_size >= 8 && !memcmp(source, "LZSS", 4)) {
            if (!lzss(source, read_size, size, member)) {
                set_error(error, error_size, "the title asset could not be decompressed");
                return false;
            }
        } else {
            if (read_size < size) {
                set_error(error, error_size, "the title asset is truncated");
                return false;
            }
            member.assign(source, source + size);
        }
        return true;
    }
    set_error(error, error_size, "the title logo asset is missing from title.fsys");
    return false;
}

static size_t rgba8_size(int width, int height)
{
    if (width <= 0 || height <= 0) return 0;
    return (size_t)((width + 3) / 4) * ((height + 3) / 4) * 64;
}

static Image decode_rgba8(const uint8_t* source, size_t source_size, int width, int height)
{
    Image out;
    const size_t needed = rgba8_size(width, height);
    if (!needed || source_size < needed || width > 1024 || height > 1024) return out;
    out.width = width;
    out.height = height;
    out.rgba.resize((size_t)width * height * 4);
    size_t from = 0;
    for (int top = 0; top < height; top += 4) {
        for (int left = 0; left < width; left += 4) {
            for (int i = 0; i < 16; i++) {
                const int x = left + (i & 3), y = top + (i >> 2);
                if (x >= width || y >= height) continue;
                const size_t at = ((size_t)y * width + x) * 4;
                out.rgba[at + 3] = source[from + i * 2];
                out.rgba[at] = source[from + i * 2 + 1];
                out.rgba[at + 1] = source[from + 32 + i * 2];
                out.rgba[at + 2] = source[from + 33 + i * 2];
            }
            from += 64;
        }
    }
    return out;
}

static bool colosseum_logo(const std::vector<uint8_t>& file, Image& logo)
{
    if (file.size() < 0x20) return false;
    const uint32_t data_size = be32(file.data() + 4), relocations = be32(file.data() + 8);
    if ((uint64_t)0x20 + data_size + (uint64_t)relocations * 4 > file.size()) return false;
    const uint8_t* data = file.data() + 0x20;
    std::vector<uint32_t> pointers;
    std::unordered_set<uint32_t> pointer_set, seen;
    pointers.reserve(relocations);
    for (uint32_t i = 0; i < relocations; i++) {
        const uint32_t pointer = be32(file.data() + 0x20 + data_size + (size_t)i * 4);
        if (pointer_set.insert(pointer).second) pointers.push_back(pointer);
    }

    uint64_t best_area = 0;
    for (uint32_t at : pointers) {
        if (at < 0x4c || (uint64_t)at + 4 > data_size) continue;
        const uint32_t image = be32(data + at);
        if (!pointer_set.count(image) || seen.count(image) || (uint64_t)image + 12 > data_size) continue;
        const uint16_t width = be16(data + image + 4), height = be16(data + image + 6);
        const uint32_t format = be32(data + image + 8);
        if (!width || !height || width > 1024 || height > 1024 || format != 6 || width <= height * 1.5) continue;
        seen.insert(image);
        const uint32_t pixels = be32(data + image);
        const size_t size = rgba8_size(width, height);
        if (!size || (uint64_t)pixels + size > data_size) continue;
        Image candidate = decode_rgba8(data + pixels, data_size - pixels, width, height);
        if (candidate.rgba.empty()) continue;
        const size_t corners[] = {
            3,
            ((size_t)width - 1) * 4 + 3,
            ((size_t)(height - 1) * width) * 4 + 3,
            ((size_t)height * width - 1) * 4 + 3
        };
        if (candidate.rgba[corners[0]] || candidate.rgba[corners[1]] ||
            candidate.rgba[corners[2]] || candidate.rgba[corners[3]]) continue;
        const uint64_t area = (uint64_t)width * height;
        if (area > best_area) {
            best_area = area;
            logo = std::move(candidate);
        }
    }
    return !logo.rgba.empty();
}

static void rgb565(uint16_t value, uint8_t* out)
{
    const unsigned r = value >> 11, g = (value >> 5) & 63, b = value & 31;
    out[0] = (uint8_t)((r << 3) | (r >> 2));
    out[1] = (uint8_t)((g << 2) | (g >> 4));
    out[2] = (uint8_t)((b << 3) | (b >> 2));
    out[3] = 255;
}

static void rgb5a3(uint16_t value, uint8_t* out)
{
    if (value & 0x8000) {
        const unsigned r = (value >> 10) & 31, g = (value >> 5) & 31, b = value & 31;
        out[0] = (uint8_t)((r << 3) | (r >> 2));
        out[1] = (uint8_t)((g << 3) | (g >> 2));
        out[2] = (uint8_t)((b << 3) | (b >> 2));
        out[3] = 255;
    } else {
        const unsigned a = (value >> 12) & 7;
        out[0] = (uint8_t)(((value >> 8) & 15) * 17);
        out[1] = (uint8_t)(((value >> 4) & 15) * 17);
        out[2] = (uint8_t)((value & 15) * 17);
        out[3] = (uint8_t)((a << 5) | (a << 2) | (a >> 1));
    }
}

static bool decode_ci8(const uint8_t* file, size_t file_size, Image& out)
{
    if (file_size < 0x80 || file[0x0b] != 0x01) return false;
    const int width = be16(file), height = be16(file + 2);
    const uint8_t palette_kind = file[0x0f];
    const uint32_t palette_at = be32(file + 0x48);
    if (!width || !height || width > 1024 || height > 1024 ||
        palette_kind < 1 || palette_kind > 3 || palette_at > file_size ||
        (uint64_t)palette_at + 512 > file_size) return false;
    const size_t needed = (size_t)((width + 7) / 8) * ((height + 3) / 4) * 32;
    if (needed > file_size - 0x80) return false;

    uint8_t palette[256][4];
    for (unsigned i = 0; i < 256; i++) {
        const uint16_t color = be16(file + palette_at + i * 2);
        if (palette_kind == 1) {
            palette[i][0] = palette[i][1] = palette[i][2] = (uint8_t)color;
            palette[i][3] = (uint8_t)(color >> 8);
        } else if (palette_kind == 2) rgb565(color, palette[i]);
        else rgb5a3(color, palette[i]);
    }

    out.width = width;
    out.height = height;
    out.rgba.resize((size_t)width * height * 4);
    size_t from = 0;
    const uint8_t* source = file + 0x80;
    for (int top = 0; top < height; top += 4) {
        for (int left = 0; left < width; left += 8) {
            for (int y = 0; y < 4; y++) {
                for (int x = 0; x < 8; x++) {
                    const int px = left + x, py = top + y;
                    if (px >= width || py >= height) continue;
                    const uint8_t* color = palette[source[from + y * 8 + x]];
                    memcpy(out.rgba.data() + ((size_t)py * width + px) * 4, color, 4);
                }
            }
            from += 32;
        }
    }
    return true;
}

struct FlashTag {
    enum Kind { ShowFrame, Remove, Place } kind;
    int32_t show = 0;
    uint16_t remove = 0;
    uint8_t flags = 0;
    uint32_t character = 0, depth = 0;
    int32_t matrix[6] = {};
    int32_t cxform[8] = {};
};

struct FlashLabel { int frame; std::string name; };
struct Flash {
    std::vector<FlashTag> timeline;
    std::map<uint32_t, size_t> shapes;
    std::map<uint16_t, Image> bitmaps;
    std::map<uint16_t, std::vector<FlashTag>> sprites;
    std::vector<FlashLabel> labels;
};

static bool read_flash(const std::vector<uint8_t>& movie, Flash& flash,
                       char* error, size_t error_size)
{
    if (movie.size() < 0x30) {
        set_error(error, error_size, "XD's title menu file is incomplete");
        return false;
    }
    size_t pos = 0x30;
    int frame = 0, depth = 0;
    std::vector<FlashTag>* tags = &flash.timeline;
    while (pos + 8 <= movie.size()) {
        const uint32_t tag = be32(movie.data() + pos), length = be32(movie.data() + pos + 4);
        const size_t at = pos + 8;
        if (tag == 0) {
            if (--depth < 0) break;
            tags = &flash.timeline;
            pos = at + length;
            continue;
        }
        if ((uint64_t)at + length > movie.size()) {
            set_error(error, error_size, "XD's title menu file is damaged");
            return false;
        }
        const uint8_t* body = movie.data() + at;
        switch (tag) {
        case 1: {
            FlashTag item{};
            item.kind = FlashTag::ShowFrame;
            item.show = bes32(body);
            tags->push_back(item);
            if (!depth) frame++;
            break;
        }
        case 2: case 22: case 32:
            if (length >= 4) flash.shapes[be32(body)] = at;
            break;
        case 20: case 36: {
            const size_t bitmap_body = (at + 0x1f) & ~(size_t)0x1f;
            if (bitmap_body + 0x14 > at + length) break;
            const uint32_t texture_offset = be32(movie.data() + bitmap_body + 0x10);
            const size_t texture = bitmap_body + texture_offset;
            if (texture > at + length || bitmap_body + 4 > at + length) break;
            Image image;
            if (decode_ci8(movie.data() + texture, at + length - texture, image))
                flash.bitmaps[be16(movie.data() + bitmap_body + 2)] = std::move(image);
            break;
        }
        case 39: {
            if (length < 2) break;
            std::vector<FlashTag>& sprite = flash.sprites[be16(body)];
            sprite.clear();
            tags = &sprite;
            depth++;
            break;
        }
        case 26: {
            if (length < 0x34) break;
            FlashTag item{};
            item.kind = FlashTag::Place;
            item.flags = body[0];
            item.character = be32(body + 4);
            item.depth = be32(body + 8);
            for (int i = 0; i < 6; i++) item.matrix[i] = bes32(body + 0x0c + i * 4);
            for (int i = 0; i < 8; i++) item.cxform[i] = bes16(body + 0x24 + i * 2);
            tags->push_back(item);
            break;
        }
        case 28: {
            if (length < 2) break;
            FlashTag item{};
            item.kind = FlashTag::Remove;
            item.remove = be16(body);
            tags->push_back(item);
            break;
        }
        case 43: {
            if (length < 4) break;
            const uint64_t name_at = (uint64_t)at + be32(body);
            if (name_at >= at + length) break;
            const uint8_t* end = (const uint8_t*)memchr(movie.data() + name_at, 0, at + length - name_at);
            if (end) flash.labels.push_back({frame, std::string((const char*)movie.data() + name_at, (size_t)(end - (movie.data() + name_at)))});
            break;
        }
        default:
            break;
        }
        pos = at + length;
    }
    return true;
}

struct Point { double x, y; };
struct Matrix { double a, b, c, d, tx, ty; };
struct RawQuad {
    uint32_t bitmap;
    Point points[4];
    Matrix fill;
};
struct Quad {
    RawQuad raw;
    Matrix matrix;
    int32_t cxform[8];
};

struct ShapeRecord { uint8_t type; size_t data; };

static bool shape_quads(const std::vector<uint8_t>& movie, size_t shape,
                        std::vector<RawQuad>& quads)
{
    if (shape + 0x1c > movie.size()) return false;
    uint64_t styles64 = (uint64_t)shape + be32(movie.data() + shape + 8);
    uint64_t record64 = (uint64_t)shape + be32(movie.data() + shape + 0x18);
    if (styles64 >= movie.size() || record64 + 12 > movie.size()) return false;
    size_t styles = (size_t)styles64, record = (size_t)record64;
    std::vector<ShapeRecord> records;
    for (size_t guard = 0; guard < 100000; guard++) {
        if (record + 12 > movie.size()) return false;
        const uint32_t next = be32(movie.data() + record + 8);
        if (!next) break;
        const uint64_t data = (uint64_t)shape + be32(movie.data() + record + 4);
        if (data + 0x18 > movie.size()) return false;
        records.push_back({movie[record], (size_t)data});
        const uint64_t next_record = (uint64_t)shape + next;
        if (next_record <= record || next_record + 12 > movie.size()) return false;
        record = (size_t)next_record;
        if (guard == 99999) return false;
    }

    int64_t x = 0, y = 0;
    int fill = -1, line = -1;
    for (size_t i = 0; i < records.size(); i++) {
        const uint8_t type = records[i].type;
        const size_t data = records[i].data;
        if (type == 2) {
            x += bes32(movie.data() + data + 4);
            y += bes32(movie.data() + data + 8);
            continue;
        }
        if (type != 1) continue;

        const uint8_t flags = movie[data];
        if (flags & 1) {
            x = bes32(movie.data() + data + 4);
            y = bes32(movie.data() + data + 8);
        }
        if (flags & 4) fill = (int)movie[data + 0x0d] - 1;
        if (flags & 2) line = (int)movie[data + 0x0c] - 1;
        const uint32_t new_styles = be32(movie.data() + data + 0x14);
        if ((flags & 0x10) && new_styles) {
            const uint64_t new_styles_at = (uint64_t)shape + new_styles;
            if (new_styles_at >= movie.size()) return false;
            styles = (size_t)new_styles_at;
            fill = line = -1;
            continue;
        }

        const int indexes[] = {line, fill};
        for (int index : indexes) {
            if (index < 0) continue;
            const uint64_t style64 = (uint64_t)styles + (uint64_t)index * 0x80;
            if (style64 + 0x80 > movie.size()) continue;
            const size_t style = (size_t)style64;
            if (!(movie[style] & 0x40)) continue;
            if (!(flags & 1)) x = y = 0;
            Point points[4];
            int npoints = 0;
            while (i + 1 < records.size() && records[i + 1].type == 2 && npoints < 4) {
                const size_t edge = records[++i].data;
                x += bes32(movie.data() + edge + 4);
                y += bes32(movie.data() + edge + 8);
                points[npoints++] = {(double)x / 20.0, (double)y / 20.0};
            }
            if (npoints != 4) continue;
            RawQuad quad{};
            quad.bitmap = be32(movie.data() + style + 0x64);
            memcpy(quad.points, points, sizeof points);
            quad.fill = {
                (double)bes32(movie.data() + style + 0x68) / 1310720.0,
                (double)bes32(movie.data() + style + 0x6c) / 1310720.0,
                (double)bes32(movie.data() + style + 0x70) / 1310720.0,
                (double)bes32(movie.data() + style + 0x74) / 1310720.0,
                (double)bes32(movie.data() + style + 0x78) / 20.0,
                (double)bes32(movie.data() + style + 0x7c) / 20.0
            };
            quads.push_back(quad);
        }
    }
    return true;
}

struct DisplayEntry {
    uint32_t depth = 0, character = 0;
    int32_t matrix[6] = {65536, 0, 0, 65536, 0, 0};
    int32_t cxform[8] = {256, 0, 256, 0, 256, 0, 256, 0};
};

static void display_list(const std::vector<FlashTag>& tags, int frame,
                         std::vector<DisplayEntry>& entries)
{
    std::map<uint32_t, DisplayEntry> depths;
    for (const FlashTag& tag : tags) {
        if (tag.kind == FlashTag::ShowFrame) {
            if (tag.show > frame) break;
            continue;
        }
        if (tag.kind == FlashTag::Remove) {
            depths.erase(tag.remove);
            continue;
        }
        DisplayEntry entry;
        auto found = depths.find(tag.depth);
        if (found != depths.end()) entry = found->second;
        entry.depth = tag.depth;
        if (tag.flags & 2) entry.character = tag.character;
        if (tag.flags & 4) memcpy(entry.matrix, tag.matrix, sizeof entry.matrix);
        if (tag.flags & 8) memcpy(entry.cxform, tag.cxform, sizeof entry.cxform);
        depths[tag.depth] = entry;
    }
    entries.clear();
    entries.reserve(depths.size());
    for (const auto& pair : depths) entries.push_back(pair.second);
}

static Matrix to_matrix(const int32_t* m)
{
    return {(double)m[0] / 65536.0, (double)m[1] / 65536.0,
            (double)m[2] / 65536.0, (double)m[3] / 65536.0,
            (double)m[4] / 20.0, (double)m[5] / 20.0};
}

static Matrix multiply(const Matrix& child, const Matrix& parent)
{
    return {
        child.a * parent.a + child.b * parent.c,
        child.a * parent.b + child.b * parent.d,
        child.c * parent.a + child.d * parent.c,
        child.c * parent.b + child.d * parent.d,
        child.tx * parent.a + child.ty * parent.c + parent.tx,
        child.tx * parent.b + child.ty * parent.d + parent.ty
    };
}

static void combine_cxform(const int32_t* cxform, const int32_t* parent, int32_t* out)
{
    for (int i = 0; i < 8; i++)
        out[i] = (i & 1) ? cxform[i] + parent[i] : (int32_t)((int64_t)cxform[i] * parent[i] / 256);
}

static bool frame_quads(const std::vector<uint8_t>& movie, const Flash& flash,
                        const std::vector<FlashTag>& tags, int frame,
                        const Matrix& parent, const int32_t* parent_cxform,
                        std::vector<Quad>& out, int depth)
{
    std::vector<DisplayEntry> entries;
    display_list(tags, frame, entries);
    for (const DisplayEntry& entry : entries) {
        const Matrix matrix = multiply(to_matrix(entry.matrix), parent);
        int32_t cxform[8];
        combine_cxform(entry.cxform, parent_cxform, cxform);
        auto shape = flash.shapes.find(entry.character);
        if (shape != flash.shapes.end()) {
            std::vector<RawQuad> raw;
            if (!shape_quads(movie, shape->second, raw)) return false;
            for (const RawQuad& quad : raw) out.push_back({quad, matrix, {cxform[0], cxform[1], cxform[2], cxform[3], cxform[4], cxform[5], cxform[6], cxform[7]}});
        } else if (depth < 8) {
            auto sprite = flash.sprites.find((uint16_t)entry.character);
            if (sprite != flash.sprites.end() &&
                !frame_quads(movie, flash, sprite->second, 0, matrix, cxform, out, depth + 1)) return false;
        }
    }
    return true;
}

static void sample(const Image& image, double u, double v, double out[4])
{
    const double fx = std::min(std::max(u - 0.5, 0.0), (double)image.width - 1);
    const double fy = std::min(std::max(v - 0.5, 0.0), (double)image.height - 1);
    const int x0 = (int)floor(fx), y0 = (int)floor(fy);
    const int x1 = std::min(x0 + 1, image.width - 1), y1 = std::min(y0 + 1, image.height - 1);
    const double wx = fx - x0, wy = fy - y0;
    for (int c = 0; c < 4; c++) {
        const double top = image.rgba[((size_t)y0 * image.width + x0) * 4 + c] * (1 - wx) +
                           image.rgba[((size_t)y0 * image.width + x1) * 4 + c] * wx;
        const double bottom = image.rgba[((size_t)y1 * image.width + x0) * 4 + c] * (1 - wx) +
                              image.rgba[((size_t)y1 * image.width + x1) * 4 + c] * wx;
        out[c] = top * (1 - wy) + bottom * wy;
    }
}

static double channel(double value, int32_t multiplier, int32_t addition)
{
    return std::min(255.0, std::max(0.0, value * multiplier / 256.0 + addition));
}

static Point apply(const Matrix& matrix, Point point)
{
    return {matrix.a * point.x + matrix.c * point.y + matrix.tx,
            matrix.b * point.x + matrix.d * point.y + matrix.ty};
}

static void draw_quad(std::vector<double>& canvas, const Quad& quad, const Image& image)
{
    const int32_t* cx = quad.cxform;
    if (cx[0] <= 0 && cx[1] <= 0) return;
    const Matrix& m = quad.matrix;
    const double determinant = m.a * m.d - m.b * m.c;
    if (fabs(determinant) < 1e-9) return;
    const Matrix& fill = quad.raw.fill;
    const double sx = hypot(fill.a, fill.b), sy = hypot(fill.c, fill.d);
    if (!sx || !sy) return;

    double min_x = quad.raw.points[0].x, max_x = min_x;
    double min_y = quad.raw.points[0].y, max_y = min_y;
    Point corners[4];
    for (int i = 0; i < 4; i++) {
        min_x = std::min(min_x, quad.raw.points[i].x);
        max_x = std::max(max_x, quad.raw.points[i].x);
        min_y = std::min(min_y, quad.raw.points[i].y);
        max_y = std::max(max_y, quad.raw.points[i].y);
        corners[i] = apply(m, quad.raw.points[i]);
    }
    double corner_min_x = corners[0].x, corner_max_x = corners[0].x;
    double corner_min_y = corners[0].y, corner_max_y = corners[0].y;
    for (int i = 1; i < 4; i++) {
        corner_min_x = std::min(corner_min_x, corners[i].x);
        corner_max_x = std::max(corner_max_x, corners[i].x);
        corner_min_y = std::min(corner_min_y, corners[i].y);
        corner_max_y = std::max(corner_max_y, corners[i].y);
    }
    const int left = (int)std::max(0.0, std::min(640.0, floor(corner_min_x)));
    const int right = (int)std::max(0.0, std::min(640.0, ceil(corner_max_x)));
    const int top = (int)std::max(0.0, std::min(480.0, floor(corner_min_y)));
    const int bottom = (int)std::max(0.0, std::min(480.0, ceil(corner_max_y)));
    double texel[4];
    for (int py = top; py < bottom; py++) {
        for (int px = left; px < right; px++) {
            const double X = px + 0.5 - m.tx, Y = py + 0.5 - m.ty;
            const double lx = (m.d * X - m.c * Y) / determinant;
            const double ly = (m.a * Y - m.b * X) / determinant;
            if (lx < min_x || lx > max_x || ly < min_y || ly > max_y) continue;
            sample(image, std::min(fabs(lx - fill.tx) / sx, (double)image.width),
                   std::min(fabs(ly - fill.ty) / sy, (double)image.height), texel);
            const double alpha = channel(texel[3], cx[0], cx[1]) / 255.0;
            if (alpha <= 0) continue;
            const size_t at = ((size_t)py * 640 + px) * 4;
            const double keep = 1 - alpha;
            canvas[at] = channel(texel[0], cx[2], cx[3]) * alpha + canvas[at] * keep;
            canvas[at + 1] = channel(texel[1], cx[4], cx[5]) * alpha + canvas[at + 1] * keep;
            canvas[at + 2] = channel(texel[2], cx[6], cx[7]) * alpha + canvas[at + 2] * keep;
            canvas[at + 3] = alpha * 255 + canvas[at + 3] * keep;
        }
    }
}

static int js_round(double value)
{
    return (int)floor(value + 0.5);
}

static bool crop_canvas(const std::vector<double>& canvas, Image& image)
{
    int left = 640, right = -1, top = 480, bottom = -1;
    for (int y = 0; y < 480; y++) {
        for (int x = 0; x < 640; x++) {
            if (canvas[((size_t)y * 640 + x) * 4 + 3] < 1) continue;
            left = std::min(left, x); right = std::max(right, x);
            top = std::min(top, y); bottom = std::max(bottom, y);
        }
    }
    if (right < 0) return false;
    image.width = right - left + 1;
    image.height = bottom - top + 1;
    image.rgba.assign((size_t)image.width * image.height * 4, 0);
    for (int y = 0; y < image.height; y++) {
        for (int x = 0; x < image.width; x++) {
            const size_t from = ((size_t)(y + top) * 640 + x + left) * 4;
            const size_t to = ((size_t)y * image.width + x) * 4;
            const double alpha = canvas[from + 3];
            if (alpha < 1) continue;
            for (int c = 0; c < 3; c++)
                image.rgba[to + c] = (uint8_t)js_round(std::min(255.0, canvas[from + c] * 255.0 / alpha));
            image.rgba[to + 3] = (uint8_t)js_round(alpha);
        }
    }
    return true;
}

static bool xd_logo(const std::vector<uint8_t>& movie, Image& logo,
                    char* error, size_t error_size)
{
    Flash flash;
    if (!read_flash(movie, flash, error, error_size)) return false;
    const FlashLabel* back = nullptr;
    for (const FlashLabel& label : flash.labels)
        if (label.name == "back") { back = &label; break; }
    if (!back || back->frame < 1) {
        set_error(error, error_size, "XD's title menu has no logo frame");
        return false;
    }
    const Matrix unit = {1, 0, 0, 1, 0, 0};
    const int32_t unit_cxform[8] = {256, 0, 256, 0, 256, 0, 256, 0};
    std::vector<Quad> quads;
    if (!frame_quads(movie, flash, flash.timeline, back->frame - 1, unit, unit_cxform, quads, 0)) {
        set_error(error, error_size, "XD's title menu contains a damaged shape");
        return false;
    }
    std::vector<double> canvas((size_t)640 * 480 * 4, 0.0);
    for (const Quad& quad : quads) {
        auto bitmap = flash.bitmaps.find((uint16_t)quad.raw.bitmap);
        if (bitmap != flash.bitmaps.end()) draw_quad(canvas, quad, bitmap->second);
    }
    if (!crop_canvas(canvas, logo) || logo.width < 64 || logo.height < 32) {
        set_error(error, error_size, "XD's title menu drew no logo");
        return false;
    }
    return true;
}

// --- The Play page's backdrop: one frame of the game's own movie --------------------------------------------------
// The PC launcher paints its own backdrops (src/assets); the Switch ships no pictures, so each game's side shows a
// frame of its movie from the player's disc instead: Colosseum's opening (movie/openingdemo.thp, frame 120: the desert
// and Team Snagem's hideout), XD's attract demo (movie_auto_demo.fsys, frame 770: Cipher's lair under smoke). XD keeps
// its THP in an archive of two members, the header and the frames, and the header's frame offsets count from the
// frames. A THP frame is a JPEG whose scan data has no 0xFF00 stuffing (the console's decoder knows where it ends):
// stuffed again here, the standard decoder reads it.
struct Movie {
    std::vector<uint8_t> header;   // the THP header with its component list (0x60 bytes)
    uint64_t base = 0;             // what the header's offsets count from
};

static bool open_movie(FILE* iso, uint64_t iso_size, const char* game_id, int xd, Movie& movie,
                       char* error, size_t error_size)
{
    uint32_t at, size;
    if (!disc_file(iso, iso_size, game_id, xd ? "movie_auto_demo.fsys" : "movie/openingdemo.thp", at, size,
                   error, error_size)) return false;
    if (!xd) {
        movie.base = at;
        if (!read_at(iso, iso_size, at, 0x60, movie.header)) { set_error(error, error_size, "the movie is truncated"); return false; }
    } else {
        std::vector<uint8_t> head, list, record;
        if (!read_at(iso, iso_size, at, 0x40, head) || memcmp(head.data(), "FSYS", 4)) {
            set_error(error, error_size, "the movie archive is damaged");
            return false;
        }
        const uint32_t count = be32(head.data() + 0x0c), table = be32(head.data() + 0x18);
        if (count != 2 || !read_at(iso, iso_size, (uint64_t)at + table, 4, list) ||
            !read_at(iso, iso_size, (uint64_t)at + be32(list.data()), 8, list)) {
            set_error(error, error_size, "the movie archive has an unexpected table");
            return false;
        }
        uint32_t offset[2], length[2];
        for (int i = 0; i < 2; i++) {
            if (!read_at(iso, iso_size, (uint64_t)at + be32(list.data() + 4 * i), 40, record)) {
                set_error(error, error_size, "the movie archive has an invalid entry");
                return false;
            }
            offset[i] = be32(record.data() + 4);
            length[i] = be32(record.data() + 8);
            if (be32(record.data() + 12) & 0x80000000u) { set_error(error, error_size, "the movie is compressed"); return false; }
        }
        if (length[0] < 0x60 || !read_at(iso, iso_size, (uint64_t)at + offset[0], 0x60, movie.header)) {
            set_error(error, error_size, "the movie header is truncated");
            return false;
        }
        movie.base = (uint64_t)at + offset[1];
    }
    if (memcmp(movie.header.data(), "THP", 4) || be32(movie.header.data() + 0x20) > 0x40) {
        set_error(error, error_size, "the movie is not a THP file");
        return false;
    }
    return true;
}

// Frame `wanted`'s video picture as RGBA: walked to through the frame sizes, each frame starting with the next one's.
static bool movie_frame(FILE* iso, uint64_t iso_size, const Movie& movie, uint32_t wanted, Image& picture,
                        char* error, size_t error_size)
{
    const uint8_t* h = movie.header.data();
    const uint32_t frames = be32(h + 0x14), components = be32(h + 0x20);
    const uint32_t count = be32(h + components);
    if (wanted >= frames || count < 1 || count > 16) { set_error(error, error_size, "the movie is shorter than expected"); return false; }
    int video = -1;
    for (uint32_t k = 0; k < count && video < 0; k++) if (h[components + 4 + k] == 0) video = (int)k;
    if (video < 0) { set_error(error, error_size, "the movie has no picture"); return false; }
    uint64_t at = movie.base + be32(h + 0x28);
    uint32_t size = be32(h + 0x18);
    std::vector<uint8_t> word;
    for (uint32_t i = 0; i < wanted; i++) {
        if (!read_at(iso, iso_size, at, 4, word)) { set_error(error, error_size, "the movie is truncated"); return false; }
        at += size;
        size = be32(word.data());
    }
    std::vector<uint8_t> frame;
    if (size < 8 + 4 * count || size > 1024 * 1024 || !read_at(iso, iso_size, at, size, frame)) {
        set_error(error, error_size, "the movie frame is truncated");
        return false;
    }
    size_t from = 8 + 4 * (size_t)count;
    for (int k = 0; k < video; k++) from += be32(frame.data() + 8 + 4 * k);
    const size_t length = be32(frame.data() + 8 + 4 * video);
    if (from + length > frame.size() || length < 4) { set_error(error, error_size, "the movie frame is damaged"); return false; }
    const uint8_t* jpeg = frame.data() + from;
    // the scan: after the SOS segment, up to the last EOI (a few bytes of padding follow it)
    size_t sos = 0, eoi = 0;
    for (size_t i = 0; i + 1 < length && !sos; i++) if (jpeg[i] == 0xff && jpeg[i + 1] == 0xda) sos = i;
    for (size_t i = length - 1; i > sos && !eoi; i--) if (jpeg[i - 1] == 0xff && jpeg[i] == 0xd9) eoi = i - 1;
    if (!sos || !eoi || sos + 4 > eoi) { set_error(error, error_size, "the movie frame is not a picture"); return false; }
    const size_t scan = sos + 2 + be16(jpeg + sos + 2);
    std::vector<uint8_t> fixed(jpeg, jpeg + scan);
    for (size_t i = scan; i < eoi; i++) {
        fixed.push_back(jpeg[i]);
        if (jpeg[i] == 0xff) fixed.push_back(0x00);
    }
    fixed.push_back(0xff);
    fixed.push_back(0xd9);
    int w = 0, hh = 0, n = 0;
    uint8_t* rgba = stbi_load_from_memory(fixed.data(), (int)fixed.size(), &w, &hh, &n, 4);
    if (!rgba) { set_error(error, error_size, "the movie frame could not be decoded"); return false; }
    picture.width = w;
    picture.height = hh;
    picture.rgba.assign(rgba, rgba + (size_t)w * hh * 4);
    stbi_image_free(rgba);
    return true;
}

} // namespace

extern "C" int title_backdrop_extract(const char* iso_path, const char* game_id, int xd,
                                      uint8_t** rgba, int* width, int* height,
                                      char* error, size_t error_size)
{
    if (error && error_size) error[0] = 0;
    if (!iso_path || !game_id || !rgba || !width || !height) {
        set_error(error, error_size, "invalid backdrop extraction arguments");
        return 0;
    }
    *rgba = nullptr;
    *width = *height = 0;
    FILE* iso = fopen(iso_path, "rb");
    if (!iso) {
        set_error(error, error_size, "could not open the game ISO");
        return 0;
    }
    bool ok = false;
    try {
        Movie movie;
        Image picture;
        const off_t end = fseeko(iso, 0, SEEK_END) == 0 ? ftello(iso) : -1;
        if (end < 0) set_error(error, error_size, "could not read the ISO size");
        else ok = open_movie(iso, (uint64_t)end, game_id, xd, movie, error, error_size) &&
                  movie_frame(iso, (uint64_t)end, movie, xd ? 770 : 120, picture, error, error_size);
        if (ok) {
            uint8_t* result = (uint8_t*)malloc(picture.rgba.size());
            if (!result) {
                set_error(error, error_size, "not enough memory for the backdrop");
                ok = false;
            } else {
                memcpy(result, picture.rgba.data(), picture.rgba.size());
                *rgba = result;
                *width = picture.width;
                *height = picture.height;
            }
        }
    } catch (const std::bad_alloc&) {
        set_error(error, error_size, "not enough memory to read the backdrop");
        ok = false;
    }
    fclose(iso);
    return ok ? 1 : 0;
}

extern "C" int title_logo_extract(const char* iso_path, const char* game_id, int xd,
                                  uint8_t** rgba, int* width, int* height,
                                  char* error, size_t error_size)
{
    if (error && error_size) error[0] = 0;
    if (!iso_path || !game_id || !rgba || !width || !height) {
        set_error(error, error_size, "invalid logo extraction arguments");
        return 0;
    }
    *rgba = nullptr;
    *width = *height = 0;
    FILE* iso = fopen(iso_path, "rb");
    if (!iso) {
        set_error(error, error_size, "could not open the game ISO");
        return 0;
    }
    bool ok = false;
    try {
        if (fseeko(iso, 0, SEEK_END) != 0) {
            set_error(error, error_size, "could not read the ISO size");
        } else {
            const off_t end = ftello(iso);
            std::vector<uint8_t> archive, source;
            Image logo;
            if (end < 0) set_error(error, error_size, "could not read the ISO size");
            else if (title_archive(iso, (uint64_t)end, game_id, archive, error, error_size) &&
                     fsys_member(archive, xd ? "title_start_00" : "logo_demo", source, error, error_size)) {
                if (xd) ok = xd_logo(source, logo, error, error_size);
                else if (!colosseum_logo(source, logo)) set_error(error, error_size, "Colosseum's title scene has no logo picture");
                else ok = true;
            }
            if (ok) {
                const size_t bytes = logo.rgba.size();
                uint8_t* result = (uint8_t*)malloc(bytes);
                if (!result) {
                    set_error(error, error_size, "not enough memory for the extracted logo");
                    ok = false;
                } else {
                    memcpy(result, logo.rgba.data(), bytes);
                    *rgba = result;
                    *width = logo.width;
                    *height = logo.height;
                }
            }
        }
    } catch (const std::bad_alloc&) {
        set_error(error, error_size, "not enough memory to extract the title logo");
        ok = false;
    } catch (const std::length_error&) {
        set_error(error, error_size, "the title asset has an invalid size");
        ok = false;
    }
    fclose(iso);
    return ok ? 1 : 0;
}

extern "C" void title_logo_free(void* rgba)
{
    free(rgba);
}

