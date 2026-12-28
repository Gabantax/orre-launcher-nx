// Switch buttons in the games' menu pictures (port patch 210).
//
// Colosseum and XD paint a GameCube controller's buttons into their menu pictures (the blue bar's A and B, the
// PC's L and R, XD's sheet of buttons...). On the Switch those are the buttons of another controller: L is ZL, R is
// ZR, Z is R, START is +, the C-stick is the right stick, and A B X Y look different. This paints a Switch
// controller's buttons over them when such a picture is uploaded: the picture enlarged kSwBtnScale times (the
// buttons are about 25 texels wide in the game's own, too few for a sharp letter), then each button's patch.
//
// The patches and their places come from gx_switchbuttons_data.inc, made by switch-port/tools/switchbuttons/make.py:
// our own drawings, in the two looks the games use. A picture is known by the hash texture packs name it by.
// SMS_GX_SWITCH_BUTTONS=0, or the Settings row "GameCube buttons" (colo_original_buttons_set, at any time): the games'
// own buttons. The painted copy is made either way, so a change shows in the next frame. It is drawn only where a
// picture shows a button (switchButtonsShown, port patch 233). Which button stands for which is the default bindings.txt.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <vector>

struct SwBtnAtlas {
    uint64_t hash;
    uint16_t w, h, first, count;
};
struct SwBtnSpot {
    uint16_t x, y, w, h;
    uint32_t off, len;
    uint8_t over;  // painted on top of what is there; else its rectangle is cleared first
};
#include "gx_switchbuttons_data.inc"

namespace gx {

// set on the game's thread (its Settings screen), read on the GX thread
static std::atomic<bool>& original() {
    static std::atomic<bool> on([] {
        const char* e = getenv("SMS_GX_SWITCH_BUTTONS");
        return e && e[0] == '0';
    }());
    return on;
}

// the games' own GameCube buttons are shown: here, in the button prompts (gx_prompts.cpp) and in the port's screens
bool switchButtonsOriginal() { return original().load(std::memory_order_relaxed); }

// Whether a menu picture with buttons has this size: asked before the data is hashed for switchButtonsPaint.
bool switchButtonsSize(uint32_t w, uint32_t h) {
    for (const SwBtnAtlas& a : kSwBtnAtlases)
        if (a.w == w && a.h == h) return true;
    return false;
}

int switchButtonsScale() { return kSwBtnScale; }

// The picture (hash: XXH64 of its first level's data; rgba: w x h texels, top row first) enlarged kSwBtnScale
// times with the Switch buttons painted in, into out. False when it is none of the pictures with buttons.
bool switchButtonsPaint(uint64_t hash, uint32_t w, uint32_t h, const uint8_t* rgba, std::vector<uint8_t>& out) {
    const SwBtnAtlas* atlas = nullptr;
    for (const SwBtnAtlas& a : kSwBtnAtlases)
        if (a.hash == hash && a.w == w && a.h == h) atlas = &a;
    if (!atlas) return false;
    const int k = kSwBtnScale, W = int(w) * k, H = int(h) * k;
    out.resize(size_t(W) * H * 4);
    // enlarged smoothly; a texel's colour counts by its alpha, so a transparent texel's colour darkens no edge.
    // In whole numbers (a weight is a count of 1/(2k) steps): in floating point the PC box's two pictures took most
    // of a 213 ms frame as the box opened (console, 2026-12-26).
    const int D = 2 * k;
    for (int y = 0; y < H; y++) {
        const int ny = 2 * y + 1 - k;
        const int y0 = ny < 0 ? 0 : ny / D, y1 = y0 + 1 < int(h) ? y0 + 1 : int(h) - 1;
        const int wy1 = ny < 0 ? 0 : ny % D, wy0 = D - wy1;
        const uint8_t* r0 = rgba + size_t(y0) * w * 4;
        const uint8_t* r1 = rgba + size_t(y1) * w * 4;
        uint8_t* o = &out[size_t(y) * W * 4];
        for (int x = 0; x < W; x++, o += 4) {
            const int nx = 2 * x + 1 - k;
            const int x0 = nx < 0 ? 0 : nx / D, x1 = x0 + 1 < int(w) ? x0 + 1 : int(w) - 1;
            const int wx1 = nx < 0 ? 0 : nx % D, wx0 = D - wx1;
            const uint8_t* p[4] = {r0 + x0 * 4, r0 + x1 * 4, r1 + x0 * 4, r1 + x1 * 4};
            const unsigned wt[4] = {unsigned(wx0 * wy0), unsigned(wx1 * wy0), unsigned(wx0 * wy1), unsigned(wx1 * wy1)};
            const unsigned DD = unsigned(D * D);
            if (p[0][3] == p[1][3] && p[0][3] == p[2][3] && p[0][3] == p[3][3]) {  // most texels: one alpha
                if (!p[0][3]) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
                for (int i = 0; i < 3; i++)
                    o[i] = uint8_t((wt[0] * p[0][i] + wt[1] * p[1][i] + wt[2] * p[2][i] + wt[3] * p[3][i] + DD / 2) / DD);
                o[3] = p[0][3];
                continue;
            }
            unsigned c[3] = {0, 0, 0}, a = 0;
            for (int i = 0; i < 4; i++) {
                const unsigned wa = wt[i] * p[i][3];
                c[0] += wa * p[i][0];
                c[1] += wa * p[i][1];
                c[2] += wa * p[i][2];
                a += wa;
            }
            for (int i = 0; i < 3; i++) o[i] = a ? uint8_t((c[i] + a / 2) / a) : 0;
            o[3] = uint8_t((a + DD / 2) / DD);
        }
    }
    for (int s = atlas->first; s < atlas->first + atlas->count; s++) {
        const SwBtnSpot& sp = kSwBtnSpots[s];
        if (sp.x + sp.w > W || sp.y + sp.h > H) continue;
        // the patch: runs of equal pixels (a count, then R G B A), row by row
        const uint8_t* d = kSwBtnData + sp.off;
        const uint8_t* end = d + sp.len;
        int px = 0;
        const int total = int(sp.w) * sp.h;
        while (d + 5 <= end && px < total) {
            int n = d[0];
            const uint8_t* q = d + 1;
            d += 5;
            for (; n > 0 && px < total; n--, px++) {
                uint8_t* o = &out[(size_t(sp.y + px / sp.w) * W + sp.x + px % sp.w) * 4];
                const unsigned a = q[3];
                if (!sp.over || a == 255) {
                    memcpy(o, q, 4);
                } else if (a) {  // over what is there
                    const unsigned oa = o[3], na = a * 255 + oa * (255 - a);
                    for (int i = 0; i < 3; i++) o[i] = uint8_t((q[i] * a * 255 + o[i] * oa * (255 - a) + na / 2) / (na ? na : 1));
                    o[3] = uint8_t((na + 127) / 255);
                }
            }
        }
    }
    return true;
}

// Which picture with buttons this is (1 and up), 0: none.
int switchButtonsPicture(uint64_t hash, uint32_t w, uint32_t h) {
    int i = 0;
    for (const SwBtnAtlas& a : kSwBtnAtlases) {
        i++;
        if (a.hash == hash && a.w == w && a.h == h) return i;
    }
    return 0;
}

// Whether the part u0..u1, v0..v1 (0..1 over the picture) of picture `pic` shows one of its buttons: at least a
// quarter of the button lies in it, or a quarter of it is the button's.
bool switchButtonsShown(int pic, float u0, float v0, float u1, float v1) {
    const SwBtnAtlas& a = kSwBtnAtlases[pic - 1];
    const float W = float(a.w * kSwBtnScale), H = float(a.h * kSwBtnScale);
    const float x0 = u0 * W, x1 = u1 * W, y0 = v0 * H, y1 = v1 * H;
    for (int s = a.first; s < a.first + a.count; s++) {
        const SwBtnSpot& p = kSwBtnSpots[s];
        const float ox = std::min(x1, float(p.x + p.w)) - std::max(x0, float(p.x));
        const float oy = std::min(y1, float(p.y + p.h)) - std::max(y0, float(p.y));
        if (ox <= 0 || oy <= 0) continue;
        if (ox * oy * 4 >= float(p.w) * p.h || ox * oy * 4 >= (x1 - x0) * (y1 - y0)) return true;
    }
    return false;
}

}  // namespace gx

extern "C" int colo_original_buttons(void) { return gx::switchButtonsOriginal(); }
extern "C" void colo_original_buttons_set(int on) { gx::original().store(on != 0, std::memory_order_relaxed); }
