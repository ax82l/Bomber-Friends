// bfed_view.h - OWNER: C. PURE view maths (no engine, no globals): coordinate conversion, fit, pinch-zoom, pan clamp, line rasterising.
// Convention: "local" = map units (1 cell = CELLU units, origin = bottom-left of the map, y up). "screen" = design coordinates (y up).
//             screen = (px,py) + local * s
#pragma once
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace edv {

static const float CELLU = 64.f;

struct Pt { float x, y; };
struct Vp { float x0, y0, x1, y1; };  // viewport rectangle in design coordinates
struct View { float px = 0, py = 0, s = 1; };

inline Pt to_local(const View& v, float x, float y) { return {(x - v.px) / v.s, (y - v.py) / v.s}; }
inline Pt to_screen(const View& v, float lx, float ly) { return {v.px + lx * v.s, v.py + ly * v.s}; }

// Which cell is under the screen point? Returns false when outside the map. `row` counts from the TOP (row 0 = top row, like the level files).
inline bool cell_at(const View& v, int gw, int gh, float x, float y, int& col, int& row) {
    if (gw < 1 || gh < 1 || v.s <= 0.f) return false;
    Pt l = to_local(v, x, y);
    if (!(l.x >= 0.f) || !(l.y >= 0.f) || l.x >= gw * CELLU || l.y >= gh * CELLU) return false;
    col = (int)(l.x / CELLU);
    int rb = (int)(l.y / CELLU);
    if (col >= gw) col = gw - 1;
    if (rb >= gh) rb = gh - 1;
    row = gh - 1 - rb;
    return true;
}

inline float fit_scale(const Vp& vp, int gw, int gh) {
    float sw = (vp.x1 - vp.x0) / (gw * CELLU), sh = (vp.y1 - vp.y0) / (gh * CELLU);
    float s = std::min(sw, sh);
    return s > 0.01f ? s : 0.01f;
}
inline void limits(float fit, float& zmin, float& zmax) {
    zmin = fit * 0.5f;
    zmax = std::max(4.f, fit);
}
inline View fit_view(const Vp& vp, int gw, int gh) {
    View v;
    float zmin, zmax, f = fit_scale(vp, gw, gh);
    limits(f, zmin, zmax);
    v.s = std::min(std::max(f, zmin), zmax);
    v.px = vp.x0 + ((vp.x1 - vp.x0) - gw * CELLU * v.s) / 2;
    v.py = vp.y0 + ((vp.y1 - vp.y0) - gh * CELLU * v.s) / 2;
    return v;
}

// Two-finger gesture step: the finger centre moved c0 -> c1 and their distance d0 -> d1. The map point that was under c0 ends up under c1.
inline View pinch(View v, Pt c0, float d0, Pt c1, float d1, float zmin, float zmax) {
    Pt m = to_local(v, c0.x, c0.y);
    float s2 = v.s;
    if (d0 > 1e-3f && d1 > 1e-3f) s2 = v.s * (d1 / d0);
    s2 = std::min(std::max(s2, zmin), zmax);
    v.s = s2;
    v.px = c1.x - m.x * s2;
    v.py = c1.y - m.y * s2;
    return v;
}

// Keep at least a margin of the map inside the viewport so it can never be lost off-screen.
inline void clamp_pan(View& v, const Vp& vp, int gw, int gh) {
    float mw = gw * CELLU * v.s, mh = gh * CELLU * v.s;
    float m = std::min(160.f, std::min(mw, mh) * 0.5f);
    v.px = std::min(v.px, vp.x1 - m);
    v.px = std::max(v.px, vp.x0 + m - mw);
    v.py = std::min(v.py, vp.y1 - m);
    v.py = std::max(v.py, vp.y0 + m - mh);
}

// Every cell on the straight line between two cells (both ends included), so fast drags do not leave gaps.
inline void line_cells(int c0, int r0, int c1, int r1, std::vector<std::pair<int, int>>& out) {
    out.clear();
    int dx = std::abs(c1 - c0), dy = -std::abs(r1 - r0);
    int sx = c0 < c1 ? 1 : -1, sy = r0 < r1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        out.push_back({c0, r0});
        if (c0 == c1 && r0 == r1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; c0 += sx; }
        if (e2 <= dx) { err += dx; r0 += sy; }
    }
}

}  // namespace edv
