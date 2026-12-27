// texpak: the HD texture pack (Dolphin's tex1_*.png files) as ONE file for the Switch: textures.pak.
//
// What the Switch needs and the pack's 7500 PNG files are not: one file (a copy of one is quick, the game opens nothing per
// texture), GPU formats (no PNG decoding on the console, a quarter to an eighth of the memory) and every mip level made.
// The Switch's screen is 720p handheld, so 2x the original texture size is plenty (the pack is 4x): --scale 2 is the default.
//
// Each image becomes a DDS: BC1 when no pixel is transparent, BC7 when one is, all mip levels down to 1x1. The file is the
// executable bundle's format (host/bundle.c, "COLOPAK1"), named mods/textures/<pack folder>/<name>.dds, so gx_hires.cpp's
// loader reads it as it reads a pack; the Switch's port patch opens it from the SD card (textures.pak beside the NRO).
//
//   texpak <pack folder> <out.pak> [--scale 2|4] [--threads N] [--limit N] [--bc1 LEVEL] [--leave-out names.txt]
//
// Encoders: bc7enc_rdo (BC7, BC1: rgbcx), public domain / MIT-like, fetched by build.sh into work/deps.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"
#include "bc7enc.h"
#include "rgbcx.h"

namespace fs = std::filesystem;

static int g_scale = 2, g_bc1_level = 10;
static FILE* g_out;
static std::mutex g_lock;
static uint64_t g_pos;
struct Entry { std::string name; uint64_t off, size; };
static std::vector<Entry> g_entries;
static double g_psnr_sum, g_psnr_min = 1e9;
static std::string g_psnr_min_name;
static size_t g_n_bc1, g_n_bc7, g_done;
static uint64_t g_pixels_in, g_pixels_out;

static void put32(std::vector<uint8_t>& v, size_t at, uint32_t x) { memcpy(&v[at], &x, 4); }

// the level below: each pixel the average of up to 2x2 (an odd size's last row or column counts once)
static std::vector<uint8_t> halve(const std::vector<uint8_t>& s, int w, int h, int nw, int nh) {
    std::vector<uint8_t> d(size_t(nw) * nh * 4);
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++) {
            int x0 = std::min(x * 2, w - 1), x1 = std::min(x * 2 + 1, w - 1), y0 = std::min(y * 2, h - 1), y1 = std::min(y * 2 + 1, h - 1);
            for (int c = 0; c < 4; c++) {
                int sum = s[(size_t(y0) * w + x0) * 4 + c] + s[(size_t(y0) * w + x1) * 4 + c] + s[(size_t(y1) * w + x0) * 4 + c] +
                          s[(size_t(y1) * w + x1) * 4 + c];
                d[(size_t(y) * nw + x) * 4 + c] = uint8_t((sum + 2) / 4);
            }
        }
    return d;
}

// one level as blocks (edge pixels repeated into the padding)
static void encodeLevel(const std::vector<uint8_t>& px, int w, int h, bool bc7, std::vector<uint8_t>& out, const bc7enc_compress_block_params& p) {
    const int bw = (w + 3) / 4, bh = (h + 3) / 4, bsz = bc7 ? 16 : 8;
    const size_t base = out.size();
    out.resize(base + size_t(bw) * bh * bsz);
    uint8_t blk[64];
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    const int sx = std::min(bx * 4 + x, w - 1), sy = std::min(by * 4 + y, h - 1);
                    memcpy(blk + (y * 4 + x) * 4, &px[(size_t(sy) * w + sx) * 4], 4);
                }
            uint8_t* dst = &out[base + (size_t(by) * bw + bx) * bsz];
            if (bc7) bc7enc_compress_block(dst, blk, &p);
            else rgbcx::encode_bc1(uint32_t(g_bc1_level), dst, blk, false, false);
        }
}

static std::vector<uint8_t> makeDds(int w, int h, int levels, bool bc7) {
    const size_t hdr = bc7 ? 148 : 128;
    std::vector<uint8_t> d(hdr, 0);
    memcpy(d.data(), "DDS ", 4);
    put32(d, 4, 124);
    put32(d, 8, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000);
    put32(d, 12, uint32_t(h));
    put32(d, 16, uint32_t(w));
    put32(d, 20, uint32_t(((w + 3) / 4) * ((h + 3) / 4) * (bc7 ? 16 : 8)));
    put32(d, 28, uint32_t(levels));
    put32(d, 76, 32);
    put32(d, 80, 4);
    memcpy(&d[84], bc7 ? "DX10" : "DXT1", 4);
    put32(d, 108, 0x1000 | 0x400000);
    if (bc7) { put32(d, 128, 98); put32(d, 132, 3); put32(d, 140, 1); }   // DXGI_FORMAT_BC7_UNORM, 2D, one image
    return d;
}

static void convert(const fs::path& file, const std::string& name) {
    int w, h, n;
    uint8_t* src = stbi_load(file.string().c_str(), &w, &h, &n, 4);
    if (!src) { fprintf(stderr, "texpak: cannot read %s\n", file.string().c_str()); return; }
    std::vector<uint8_t> px(src, src + size_t(w) * h * 4);
    stbi_image_free(src);
    const uint64_t pixelsIn = uint64_t(w) * h;
    // 4x pack to 2x: the average of 2x2 (twice if --scale 1 ever asks, never above what a side leaves)
    for (int f = 4; f > g_scale && w >= 8 && h >= 8; f /= 2) { px = halve(px, w, h, w / 2, h / 2); w /= 2; h /= 2; }
    bool bc7 = false;
    for (size_t i = 3; i < px.size(); i += 4) if (px[i] != 255) { bc7 = true; break; }
    bc7enc_compress_block_params p;
    bc7enc_compress_block_params_init(&p);
    bc7enc_compress_block_params_init_linear_weights(&p);
    p.m_uber_level = 0;
    p.m_max_partitions = 16;
    int levels = 1;
    for (int m = std::max(w, h); m > 1; m >>= 1) levels++;
    std::vector<uint8_t> dds = makeDds(w, h, levels, bc7);
    std::vector<uint8_t> cur = px;
    int lw = w, lh = h;
    for (int l = 0; l < levels; l++) {
        encodeLevel(cur, lw, lh, bc7, dds, p);
        if (l + 1 < levels) {
            const int nw = std::max(1, lw / 2), nh = std::max(1, lh / 2);
            cur = halve(cur, lw, lh, nw, nh);
            lw = nw; lh = nh;
        }
    }
    // check: level 0 decoded against what went in (PSNR over RGB, and alpha when BC7)
    const size_t hdr = bc7 ? 148 : 128;
    const int bw = (w + 3) / 4;
    double se = 0; size_t cnt = 0;
    std::vector<uint8_t> tile(64);
    for (int by = 0; by < (h + 3) / 4; by++)
        for (int bx = 0; bx < bw; bx++) {
            const uint8_t* b = &dds[hdr + (size_t(by) * bw + bx) * (bc7 ? 16 : 8)];
            if (bc7) bcdec_bc7(b, tile.data(), 16); else bcdec_bc1(b, tile.data(), 16);
            for (int y = 0; y < 4 && by * 4 + y < h; y++)
                for (int x = 0; x < 4 && bx * 4 + x < w; x++)
                    for (int c = 0; c < (bc7 ? 4 : 3); c++) {
                        const double e = double(tile[(y * 4 + x) * 4 + c]) - px[(size_t(by * 4 + y) * w + bx * 4 + x) * 4 + c];
                        se += e * e; cnt++;
                    }
        }
    const double psnr = se > 0 ? 10 * log10(255.0 * 255.0 / (se / double(cnt))) : 99;
    std::lock_guard<std::mutex> lk(g_lock);
    const uint64_t pad = (32 - g_pos % 32) % 32;
    static const uint8_t zero[32] = {0};
    if (pad) fwrite(zero, 1, pad, g_out);
    g_pos += pad;
    g_entries.push_back({name, g_pos, dds.size()});
    fwrite(dds.data(), 1, dds.size(), g_out);
    g_pos += dds.size();
    (bc7 ? g_n_bc7 : g_n_bc1)++;
    g_psnr_sum += psnr;
    if (psnr < g_psnr_min) { g_psnr_min = psnr; g_psnr_min_name = name; }
    g_pixels_in += pixelsIn; g_pixels_out += uint64_t(w) * h;
    if (++g_done % 25 == 0) { fprintf(stderr, "texpak: %zu done, %.0f MB, %s\n", g_done, g_pos / 1e6, file.filename().string().c_str()); }   // (sdmaker shows it)
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: texpak <pack folder> <out.pak> [--scale 2|4] [--threads N] [--limit N] [--bc1 LEVEL] [--leave-out names.txt]\n"); return 1; }
    int threads = int(std::max(1u, std::thread::hardware_concurrency())), limit = 0;
    std::set<std::string> leave;
    for (int i = 3; i + 1 < argc; i += 2) {
        const std::string k = argv[i];
        if (k == "--scale") g_scale = atoi(argv[i + 1]);
        else if (k == "--threads") threads = atoi(argv[i + 1]);
        else if (k == "--limit") limit = atoi(argv[i + 1]);
        else if (k == "--bc1") g_bc1_level = atoi(argv[i + 1]);
        else if (k == "--leave-out") { std::ifstream f(argv[i + 1]); for (std::string s; std::getline(f, s);) if (!s.empty()) leave.insert(s); }
        else { fprintf(stderr, "texpak: unknown option %s\n", k.c_str()); return 1; }
    }
    if (g_scale != 2 && g_scale != 4) { fprintf(stderr, "texpak: --scale is 2 or 4\n"); return 1; }
    const fs::path root = argv[1];
    std::vector<std::pair<fs::path, std::string>> files;
    for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
        if (it->is_directory() && it->path().filename() == "widescreen_stars_fix") { it.disable_recursion_pending(); continue; }
        const fs::path p = it->path();
        if (!it->is_regular_file() || p.extension() != ".png" || p.stem().string().compare(0, 5, "tex1_") != 0) continue;
        if (leave.count(p.filename().string())) continue;
        files.push_back({p, "mods/textures/" + root.filename().string() + "/" + p.stem().string() + ".dds"});
    }
    std::sort(files.begin(), files.end());
    if (limit > 0 && size_t(limit) < files.size()) files.resize(size_t(limit));
    fprintf(stderr, "texpak: %zu images, scale %dx, %d threads\n", files.size(), g_scale, threads);
    bc7enc_compress_block_init();
    rgbcx::init();
    g_out = fopen(argv[2], "wb");
    if (!g_out) { fprintf(stderr, "texpak: cannot write %s\n", argv[2]); return 1; }
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++)
        pool.emplace_back([&] { for (size_t i; (i = next++) < files.size();) convert(files[i].first, files[i].second); });
    for (auto& t : pool) t.join();
    // the index and the trailer: host/bundle.c's layout
    std::sort(g_entries.begin(), g_entries.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
    const uint64_t ioff = g_pos;
    uint64_t isize = 0;
    for (const Entry& e : g_entries) {
        const uint32_t nl = uint32_t(e.name.size());
        fwrite(&e.off, 8, 1, g_out); fwrite(&e.size, 8, 1, g_out); fwrite(&nl, 4, 1, g_out); fwrite(e.name.data(), 1, nl, g_out);
        isize += 20 + nl;
    }
    const uint64_t count = g_entries.size();
    fwrite("COLOPAK1", 1, 8, g_out); fwrite(&ioff, 8, 1, g_out); fwrite(&isize, 8, 1, g_out); fwrite(&count, 8, 1, g_out);
    const uint64_t total = ioff + isize + 32;
    const bool bad = ferror(g_out);
    if (fclose(g_out) || bad) { fprintf(stderr, "texpak: writing failed (disk full?)\n"); return 1; }
    fprintf(stderr, "texpak: %zu files (%zu BC1, %zu BC7), %.1f MB; %.0f MP in, %.0f MP out\n", g_entries.size(), g_n_bc1, g_n_bc7, total / 1e6,
            g_pixels_in / 1e6, g_pixels_out / 1e6);
    if (g_done) fprintf(stderr, "texpak: PSNR of the top level against its source: average %.1f dB, lowest %.1f dB (%s)\n", g_psnr_sum / double(g_done), g_psnr_min, g_psnr_min_name.c_str());
    return 0;
}
