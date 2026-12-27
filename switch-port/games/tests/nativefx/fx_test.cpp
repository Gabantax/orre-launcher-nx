// COLO_NATIVE_FX (port patch 162, stage 3 of patch 133): the same particle draws, old way and new way, in software.
//   old: every draw blended into the frame at the internal resolution (scale 1.5: 1281x792), 8 bits a channel after each
//   new: the draws into a layer of the EFB's own size (854x528), which starts at colour 0 / alpha 255 with the frame's
//        depth point-sampled down; each draw C' = C*f + src*s, T' = T*f (subtracting draws: C' = C + src), 8 bits each;
//        then filtered up (bilinear, as GL_LINEAR at the composite) and put over the frame as frame*T + C (frame - C)
// The particles are an attack's: soft 64x64 I8 blobs, TEV alpha = tex.a * prim.a (lerp1), alpha test > 0, depth test
// LEQUAL without writes, in front of and behind a foreground box. Checks:
//   1. no particle draw: new == old, every byte (the switch changes nothing without them)
//   2. layer at the frame's own size (scale 1): only 8-bit rounding between them (the composite's algebra is exact)
//   3. scale 1.5: how far 1x particles are from the internal resolution's (PSNR, largest difference), and that the
//      box's pixels with no particle on them stay exact
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static const int EW = 854, EH = 528;  // the widened EFB (sms_gx: s_efbW x EFB_H)

struct Img {
    int w, h;
    std::vector<uint8_t> c;   // RGBA
    std::vector<float> z;
    Img(int w_, int h_) : w(w_), h(h_), c(size_t(w_) * h_ * 4), z(size_t(w_) * h_) {}
    uint8_t* at(int x, int y) { return &c[(size_t(y) * w + x) * 4]; }
};

enum Mode { BLEND = 0, ADD = 1, SUB = 2 };  // psDispMain's blend modes 0-2 (3, DSTCLR, reads the frame: never in a layer)
struct Particle {
    float x0, y0, x1, y1, z;   // EFB units
    uint8_t r, g, b, a;        // primitive colour
    Mode mode;
};

static uint32_t s_rng = 12345;
static uint32_t rnd() { s_rng = s_rng * 1664525u + 1013904223u; return s_rng >> 8; }
static float frand() { return float(rnd() & 0xFFFF) / 65535.0f; }

static uint8_t s_tex[64 * 64];  // I8: intensity = alpha, a soft blob with some noise (flames, smoke)
static void makeTex() {
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            const float dx = (x + 0.5f - 32) / 32, dy = (y + 0.5f - 32) / 32, d = sqrtf(dx * dx + dy * dy);
            float v = d >= 1 ? 0 : (1 - d) * (1 - d) * (0.8f + 0.2f * frand());
            s_tex[y * 64 + x] = uint8_t(lrintf(v * 255));
        }
}
// GL_LINEAR, clamp to edge, unorm8 out (the shader's texi: round(clamp(c) * 255))
static int sampleTex(float u, float v) {
    const float fx = u * 64 - 0.5f, fy = v * 64 - 0.5f;
    const int x0 = int(floorf(fx)), y0 = int(floorf(fy));
    const float ax = fx - x0, ay = fy - y0;
    auto t = [](int x, int y) {
        x = x < 0 ? 0 : x > 63 ? 63 : x;
        y = y < 0 ? 0 : y > 63 ? 63 : y;
        return s_tex[y * 64 + x] / 255.0f;
    };
    const float s = (t(x0, y0) * (1 - ax) + t(x0 + 1, y0) * ax) * (1 - ay) + (t(x0, y0 + 1) * (1 - ax) + t(x0 + 1, y0 + 1) * ax) * ay;
    return int(lrintf(fminf(fmaxf(s, 0), 1) * 255));
}
static int lerp1(int a, int b, int c) { int c2 = c + (c >> 7); return a + (((b - a) * c2 + 128) >> 8); }  // gx_shader.cpp's
static uint8_t un8(float v) { return uint8_t(lrintf(fminf(fmaxf(v, 0), 1) * 255)); }  // a unorm8 attachment's store

// the background: a smooth gradient, a far floor (depth 0.9) and a foreground box (depth 0.3) at EFB x 300-500, y 200-400
static void makeFrame(Img& f, float s) {
    for (int y = 0; y < f.h; y++)
        for (int x = 0; x < f.w; x++) {
            const float ex = (x + 0.5f) / s, ey = (y + 0.5f) / s;
            const bool box = ex >= 300 && ex < 500 && ey >= 200 && ey < 400;
            uint8_t* p = f.at(x, y);
            p[0] = box ? 200 : uint8_t(40 + ex * 150 / EW);
            p[1] = box ? 60 : uint8_t(60 + ey * 120 / EH);
            p[2] = box ? 30 : uint8_t(90);
            p[3] = 255;
            f.z[size_t(y) * f.w + x] = box ? 0.3f : 0.9f;
        }
}

// one particle into `dst` at its resolution (`s` pixels an EFB unit): what it shades, the alpha test, the depth test
template <class Blend> static void raster(Img& dst, const Particle& p, float s, Blend blend) {
    const int x0 = int(ceilf(p.x0 * s - 0.5f)), x1 = int(ceilf(p.x1 * s - 0.5f));
    const int y0 = int(ceilf(p.y0 * s - 0.5f)), y1 = int(ceilf(p.y1 * s - 0.5f));
    for (int y = y0 < 0 ? 0 : y0; y < y1 && y < dst.h; y++)
        for (int x = x0 < 0 ? 0 : x0; x < x1 && x < dst.w; x++) {
            if (!(p.z <= dst.z[size_t(y) * dst.w + x])) continue;   // LEQUAL, no update
            const float u = ((x + 0.5f) / s - p.x0) / (p.x1 - p.x0), v = ((y + 0.5f) / s - p.y0) / (p.y1 - p.y0);
            const int ta = sampleTex(u, v);
            const int a = lerp1(0, ta, p.a);
            if (!(a > 0)) continue;                                  // alpha test GX_GREATER 0
            blend(dst.at(x, y), p, a);
        }
}

// old: into the frame, GX's blending through GL's (applyGlState): src*a + dst*(1-a), src*a + dst, dst - src
static void drawOld(Img& f, const std::vector<Particle>& ps, float s) {
    for (const Particle& p : ps)
        raster(f, p, s, [](uint8_t* d, const Particle& p, int a) {
            const float sa = a / 255.0f, src[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
            for (int k = 0; k < 3; k++) {
                const float dv = d[k] / 255.0f;
                d[k] = un8(p.mode == BLEND ? src[k] * sa + dv * (1 - sa) : p.mode == ADD ? src[k] * sa + dv : dv - src[k]);
            }
        });
}

// new: stage 3's layer (gx_render.cpp fx3Begin/drawBatch/fx3End); a layer per run of one kind (LIN: modes 0, 1; SUB: 2)
static void drawNew(Img& f, const std::vector<Particle>& ps, float s, int lw, int lh) {
    size_t i = 0;
    while (i < ps.size()) {
        const bool sub = ps[i].mode == SUB;
        Img L(lw, lh);
        for (int y = 0; y < lh; y++)   // colour 0, alpha 1; the frame's depth point-sampled at the layer's pixel centres
            for (int x = 0; x < lw; x++) {
                uint8_t* q = L.at(x, y);
                q[0] = q[1] = q[2] = 0;
                q[3] = 255;
                int fx = int((x + 0.5f) * f.w / lw), fy = int((y + 0.5f) * f.h / lh);
                L.z[size_t(y) * lw + x] = f.z[size_t(fy) * f.w + fx];
            }
        const float ls = s * float(lw) / float(f.w);   // the layer's pixels an EFB unit
        for (; i < ps.size() && (ps[i].mode == SUB) == sub; i++)
            raster(L, ps[i], ls, [](uint8_t* d, const Particle& p, int a) {
                const float sa = a / 255.0f, src[3] = {p.r / 255.0f, p.g / 255.0f, p.b / 255.0f};
                const float df = p.mode == BLEND ? 1 - sa : 1;   // the draw's destination factor (SUB: ONE)
                const float sf = p.mode == SUB ? 1 : sa;
                for (int k = 0; k < 3; k++) d[k] = un8(src[k] * sf + d[k] / 255.0f * df);
                d[3] = un8(d[3] / 255.0f * (p.mode == SUB ? 1 : df));
            });
        // composite: GL_LINEAR, clamp to edge, at each frame pixel's centre; frame*T + C, or frame - C
        for (int y = 0; y < f.h; y++)
            for (int x = 0; x < f.w; x++) {
                const float fx = (x + 0.5f) * lw / f.w - 0.5f, fy = (y + 0.5f) * lh / f.h - 0.5f;
                const int x0 = int(floorf(fx)), y0 = int(floorf(fy));
                const float ax = fx - x0, ay = fy - y0;
                float c[4];
                for (int k = 0; k < 4; k++) {
                    auto t = [&](int xx, int yy) {
                        xx = xx < 0 ? 0 : xx >= lw ? lw - 1 : xx;
                        yy = yy < 0 ? 0 : yy >= lh ? lh - 1 : yy;
                        return L.at(xx, yy)[k] / 255.0f;
                    };
                    c[k] = (t(x0, y0) * (1 - ax) + t(x0 + 1, y0) * ax) * (1 - ay) + (t(x0, y0 + 1) * (1 - ax) + t(x0 + 1, y0 + 1) * ax) * ay;
                }
                uint8_t* d = f.at(x, y);
                for (int k = 0; k < 3; k++) d[k] = un8(sub ? d[k] / 255.0f - c[k] : d[k] / 255.0f * c[3] + c[k]);
            }
    }
}

struct Diff { int maxd; double mean, psnr; long px; };
static Diff compare(const Img& a, const Img& b, const std::vector<uint8_t>* mask = nullptr) {
    Diff r{0, 0, 0, 0};
    double se = 0, sum = 0;
    for (size_t i = 0; i < a.c.size(); i++) {
        if ((i & 3) == 3) continue;
        if (mask && !(*mask)[i / 4]) continue;
        const int d = abs(int(a.c[i]) - int(b.c[i]));
        r.maxd = d > r.maxd ? d : r.maxd;
        sum += d;
        se += double(d) * d;
        r.px++;
    }
    r.mean = r.px ? sum / r.px : 0;
    r.psnr = se == 0 ? 99 : 10 * log10(255.0 * 255.0 * r.px / se);
    return r;
}

static std::vector<Particle> flames(int n) {   // a Flamethrower's spread: big blobs, additive and blended, a few subtracting
    std::vector<Particle> ps;
    for (int i = 0; i < n; i++) {
        Particle p;
        const float cx = 150 + frand() * 550, cy = 120 + frand() * 300, r = 60 + frand() * 140;
        p.x0 = cx - r; p.x1 = cx + r; p.y0 = cy - r; p.y1 = cy + r;
        p.z = frand() < 0.5f ? 0.2f : 0.5f;   // in front of the box or behind it (the depth test's edge)
        p.r = uint8_t(200 + rnd() % 56); p.g = uint8_t(60 + rnd() % 120); p.b = uint8_t(rnd() % 40);
        p.a = uint8_t(80 + rnd() % 176);
        p.mode = i < n * 2 / 3 ? ADD : BLEND;
        ps.push_back(p);
    }
    for (int i = 0; i < n / 8; i++) {   // smoke subtracting light, after them (its own layer)
        Particle p = ps[size_t(i)];
        p.mode = SUB; p.r = p.g = p.b = 40; p.a = 120;
        ps.push_back(p);
    }
    return ps;
}

static int s_fail = 0;
static void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) s_fail = 1;
}

int main() {
    makeTex();
    const float S = 1.5f;
    const int W = int(EW * S), H = int(EH * S);
    // 1. no particles
    {
        Img a(W, H), b(W, H);
        makeFrame(a, S);
        makeFrame(b, S);
        drawOld(a, {}, S);
        drawNew(b, {}, S, EW, EH);
        check(a.c == b.c, "no particle draw: new == old, every byte");
    }
    const std::vector<Particle> ps = flames(32);
    // 2. the layer at the frame's own size: the algebra. One kind of draw: 8-bit rounding only. Additive draws that
    //    saturate the frame, then blended ones over them: the frame clamps between draws, the layer only at the end
    //    (patch 133's "saturation between draws of the two kinds"): reported, not exact.
    {
        auto only = [&](Mode m) { std::vector<Particle> o; for (const Particle& p : ps) if (p.mode == m) o.push_back(p); return o; };
        const struct { const char* name; std::vector<Particle> d; int maxd; double mean; } cases[] = {
            {"additive only", only(ADD), 4, 0.5}, {"blended only", only(BLEND), 4, 0.5}, {"subtracting only", only(SUB), 4, 0.5},
            {"additive, blended and subtracting mixed", ps, 64, 1.5}};
        for (const auto& c : cases) {
            Img a(EW, EH), b(EW, EH);
            makeFrame(a, 1);
            makeFrame(b, 1);
            drawOld(a, c.d, 1);
            drawNew(b, c.d, 1, EW, EH);
            const Diff d = compare(a, b);
            char what[200];
            snprintf(what, sizeof what, "scale 1, %s (%zu draws): largest difference %d (<= %d), mean %.3f (< %.1f), PSNR %.1f dB",
                     c.name, c.d.size(), d.maxd, c.maxd, d.mean, c.mean, d.psnr);
            check(d.maxd <= c.maxd && d.mean < c.mean, what);
        }
    }
    // 3. scale 1.5: 1x particles against the internal resolution's
    {
        Img a(W, H), b(W, H), base(W, H);
        makeFrame(a, S);
        makeFrame(b, S);
        makeFrame(base, S);
        drawOld(a, ps, S);
        drawNew(b, ps, S, EW, EH);
        const Diff all = compare(a, b);
        std::vector<uint8_t> untouched(size_t(W) * H), touched(size_t(W) * H);
        for (size_t i = 0; i < untouched.size(); i++) {
            const bool same = !memcmp(&a.c[i * 4], &base.c[i * 4], 3);
            untouched[i] = same;
            touched[i] = !same;
        }
        const Diff out = compare(a, b, &untouched), in = compare(a, b, &touched);
        printf("      scale 1.5, %zu draws: whole frame largest %d, mean %.3f, PSNR %.1f dB; under the particles "
               "(%ld px) largest %d, mean %.3f, PSNR %.1f dB; elsewhere largest %d\n",
               ps.size(), all.maxd, all.mean, all.psnr, in.px / 3, in.maxd, in.mean, in.psnr, out.maxd);
        check(in.psnr >= 30, "scale 1.5: the particles at 1x within PSNR 30 dB of the internal resolution's");
        // (elsewhere: pixels the old way left alone; the new way's bilinear spreads a layer's edge half a 1x pixel)
        check(out.mean < 0.5, "scale 1.5: the rest of the frame unchanged but for the layer's edges (mean < 0.5)");
        long fragsOld = 0, fragsNew = 0;
        for (const Particle& p : ps) {
            fragsOld += long((p.x1 - p.x0) * S) * long((p.y1 - p.y0) * S);
            fragsNew += long(p.x1 - p.x0) * long(p.y1 - p.y0);
        }
        printf("      fragments the draws shade: %ld at 1.5x, %ld at 1x (%.2fx fewer)\n", fragsOld, fragsNew,
               double(fragsOld) / double(fragsNew));
    }
    printf(s_fail ? "nativefx: FAIL\n" : "nativefx: all passed\n");
    return s_fail;
}
