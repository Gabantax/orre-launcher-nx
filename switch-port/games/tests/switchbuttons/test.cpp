// Gate test for gx_switchbuttons.cpp (port patch 210): the table is sound and the painting does what it says.
#include "../../src/ext/sms_gx/src/gx_switchbuttons.cpp"
#include <stdio.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

// a spot's patch, decoded here on its own
static std::vector<uint8_t> patch(const SwBtnSpot& sp, bool* exact) {
    std::vector<uint8_t> out;
    const uint8_t* d = kSwBtnData + sp.off;
    const uint8_t* end = d + sp.len;
    for (; d + 5 <= end; d += 5)
        for (int n = d[0]; n > 0; n--) out.insert(out.end(), d + 1, d + 5);
    *exact = d == end && out.size() == size_t(sp.w) * sp.h * 4;
    return out;
}

int main(int argc, char** argv) {
    // SMS_GX_SWITCH_BUTTONS=0 starts with the games' own buttons; the Settings row turns them either way
    const bool off = argc > 1 && !strcmp(argv[1], "off");
    CHECK(gx::switchButtonsOriginal() == off, "the start value");
    colo_original_buttons_set(!off);
    CHECK(gx::switchButtonsOriginal() == !off && colo_original_buttons() == !off, "turned over while the game runs");
    colo_original_buttons_set(off);
    CHECK(gx::switchButtonsOriginal() == off, "and back");
    const int k = kSwBtnScale;
    int nspots = 0;
    std::vector<bool> used(sizeof kSwBtnSpots / sizeof kSwBtnSpots[0]);
    for (const SwBtnAtlas& a : kSwBtnAtlases) {
        // the game's picture stands in as one opaque colour: what is left of it and what is painted is then plain to see
        std::vector<uint8_t> in(size_t(a.w) * a.h * 4), out;
        for (size_t i = 0; i < in.size(); i += 4) in[i] = 10, in[i + 1] = 200, in[i + 2] = 30, in[i + 3] = 255;
        CHECK(gx::switchButtonsSize(a.w, a.h) , "size %ux%u known", a.w, a.h);
        // (painted whether they are shown or not: the Settings row changes that while the picture stays uploaded)
        CHECK(gx::switchButtonsPaint(a.hash, a.w, a.h, in.data(), out), "picture %016llx painted", (unsigned long long)a.hash);
        CHECK(!gx::switchButtonsPaint(a.hash + 1, a.w, a.h, in.data(), out), "another hash is left alone");
        CHECK(!gx::switchButtonsPaint(a.hash, a.w + 1, a.h, in.data(), out), "another size is left alone");
        gx::switchButtonsPaint(a.hash, a.w, a.h, in.data(), out);
        const int W = a.w * k, H = a.h * k;
        CHECK(out.size() == size_t(W) * H * 4, "output size");
        std::vector<uint8_t> owner(size_t(W) * H, 0);
        for (int s = a.first; s < a.first + a.count; s++, nspots++) {
            const SwBtnSpot& sp = kSwBtnSpots[s];
            used[size_t(s)] = true;
            CHECK(sp.x + sp.w <= W && sp.y + sp.h <= H, "spot %d inside its picture", s);
            bool exact;
            const std::vector<uint8_t> p = patch(sp, &exact);
            CHECK(exact, "spot %d: its data is exactly %d x %d pixels", s, sp.w, sp.h);
            if (!exact || sp.x + sp.w > W || sp.y + sp.h > H) continue;
            int opaque = 0;
            for (int y = 0; y < sp.h; y++)
                for (int x = 0; x < sp.w; x++) {
                    CHECK(!owner[size_t(sp.y + y) * W + sp.x + x], "spot %d overlaps another", s);
                    owner[size_t(sp.y + y) * W + sp.x + x] = 1;
                    const uint8_t* q = &p[(size_t(y) * sp.w + x) * 4];
                    const uint8_t* o = &out[(size_t(sp.y + y) * W + sp.x + x) * 4];
                    opaque += q[3] == 255;
                    if (!sp.over) {
                        if (memcmp(q, o, 4)) { CHECK(0, "spot %d: pixel %d,%d is the patch's", s, x, y); y = sp.h; break; }
                    } else if (q[3] == 255) {
                        if (memcmp(q, o, 4)) { CHECK(0, "spot %d: opaque pixel %d,%d is the patch's", s, x, y); y = sp.h; break; }
                    } else if (q[3] == 0) {
                        if (!(o[0] == 10 && o[1] == 200 && o[2] == 30 && o[3] == 255)) { CHECK(0, "spot %d: under a clear pixel the picture stays", s); y = sp.h; break; }
                    } else {
                        if (o[3] != 255) { CHECK(0, "spot %d: over an opaque picture stays opaque", s); y = sp.h; break; }
                    }
                }
            CHECK(opaque >= 400, "spot %d shows a button (%d opaque pixels of %d)", s, opaque, sp.w * sp.h);
        }
        size_t wrong = 0;
        for (size_t i = 0; i < owner.size(); i++)
            if (!owner[i] && !(out[i * 4] == 10 && out[i * 4 + 1] == 200 && out[i * 4 + 2] == 30 && out[i * 4 + 3] == 255)) wrong++;
        CHECK(!wrong, "picture %016llx: %zu pixels outside the buttons changed", (unsigned long long)a.hash, wrong);
    }
    {   // a see-through texel's colour must not darken its neighbour's edge
        const SwBtnAtlas& a = kSwBtnAtlases[0];
        std::vector<uint8_t> in(size_t(a.w) * a.h * 4, 0), out;
        {
            in[0] = 255, in[1] = 255, in[2] = 255, in[3] = 255;
            gx::switchButtonsPaint(a.hash, a.w, a.h, in.data(), out);
            const uint8_t* o = &out[(size_t(1) * a.w * k + 2) * 4];   // between the white texel and a clear one
            CHECK(o[3] > 0 && o[3] < 255 && o[0] == 255, "edge keeps its colour (got %d %d %d %d)", o[0], o[1], o[2], o[3]);
        }
    }
    for (size_t s = 0; s < used.size(); s++) CHECK(used[s], "spot %zu belongs to a picture", s);
    // the PC box (L and R beside the box's name) on the US disc and in the language packs, whose picture is another
    // (German: the GameCube's L and R stayed, 2026-12-27): the same buttons at the same places
    const SwBtnAtlas* us = nullptr;
    for (uint64_t box : {0x473dd8e84cb9d101ull, 0x0f80e9eceb14df2cull, 0x776a697c3cafbc8cull, 0xa19396107a9943ecull, 0xb0a95a460790dc6full}) {
        const SwBtnAtlas* found = nullptr;
        for (const SwBtnAtlas& a : kSwBtnAtlases) if (a.hash == box) found = &a;
        CHECK(found && found->w == 558 && found->h == 601 && found->count == 3, "the PC box's picture %016llx is known", (unsigned long long)box);
        if (!us) us = found;
        CHECK(found && us && found->first == us->first, "the PC box's picture %016llx has the US disc's buttons", (unsigned long long)box);
    }
    // which parts of a picture are drawn with the painted copy (port patch 233): the PC box's buttons, and not its grass
    // and water tiles, whose neighbours in the picture came through at their edges (blue lines in the grid, 2026-12-28)
    const int box = gx::switchButtonsPicture(0x473dd8e84cb9d101ull, 558, 601);
    CHECK(box > 0 && !gx::switchButtonsPicture(1, 558, 601) && !gx::switchButtonsPicture(0x473dd8e84cb9d101ull, 558, 600), "the PC box's picture has a number");
    if (box > 0) {
        auto shown = [&](float x, float y, float w, float h) { return gx::switchButtonsShown(box, x / 558, y / 601, (x + w) / 558, (y + h) / 601); };
        CHECK(!shown(226, 190, 64, 64) && !shown(226, 254, 64, 64) && !shown(226, 318, 64, 64), "the box's ground tiles show no button");
        CHECK(!shown(250, 132, 24, 28) && !shown(267, 160, 24, 28), "the box's arrows show no button");
        CHECK(!shown(-1, -1, 0, 0) && !shown(600, 700, 20, 20), "nothing outside the picture");
        CHECK(shown(0, 0, 558, 601), "the whole picture shows its buttons");
        const SwBtnAtlas& a = kSwBtnAtlases[box - 1];
        for (int s = a.first; s < a.first + a.count; s++) {
            const SwBtnSpot& p = kSwBtnSpots[s];
            const float x = p.x / 2.f, y = p.y / 2.f, w = p.w / 2.f, h = p.h / 2.f;
            CHECK(shown(x, y, w, h) && shown(x + 1, y + 1, w - 2, h - 2) && shown(x - 4, y - 4, w + 8, h + 8), "spot %d shows a button", s);
            CHECK(!shown(x - 7, y, 8, h), "a part that only touches spot %d does not", s);
        }
    }
    printf("%s: %zu pictures, %d buttons%s\n", fails ? "FAIL" : "PASS", sizeof kSwBtnAtlases / sizeof kSwBtnAtlases[0], nspots, off ? " (started with the GameCube's)" : "");
    return fails != 0;
}
