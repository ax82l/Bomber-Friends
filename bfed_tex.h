// bfed_tex.h - OWNER: C. PURE texture-map logic (no engine, no globals): texture_map.json parser, {N} resolving, R1 tile geometry, markers, badges.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "bfjson.h"
#include "bfed_view.h"

namespace edt {

struct Entry {
    std::string path, themeKey;
    bool hasSrc = false; float src[4] = {0, 0, 0, 0};    // src_rect [x,y,w,h] in texture-file pixels (origin top-left)
    bool hasDraw = false; float draw[2] = {0, 0};        // draw_size [w,h] (overrides the tile's dev size)
    int rep[2] = {1, 1};                                 // repeat [nx,ny]
    float frameW = 0; int frame = 0; bool native = false; // spec 1.2: the file is a horizontal STRIP of frames of width frameW; draw frame #frame. frame_w wins over src_rect.
                                                         // native = draw at the frame's own pixel size (frameW x file height), not scaled to the dev size.
};
struct Theme { std::string id, label, bg, confidence; std::map<std::string, int> N; };   // confidence: "high" / "medium" / "low" (B's own rating of how sure the theme guess is)
struct TexMap {
    bool loaded = false;
    std::map<std::string, Entry> e;  // key = "<tileset>/<tile name>"
    std::vector<Theme> themes;       // file order
};

inline bool num_at(const J& a, size_t i, float& out) {
    if (a.t != J::Arr || i >= a.a.size() || a.a[i].t != J::Num) return false;
    out = (float)a.a[i].num();
    return true;
}

// Tolerant: unknown keys are ignored, a broken entry is skipped (it falls back to a colored marker), only unusable JSON is an error.
inline bool parse(const std::string& text, TexMap& out, std::string& err) {
    TexMap m;
    J d;
    if (!bfjson::parse(text, d, err)) { err = "bad JSON: " + err; return false; }
    if (d.t != J::Obj) { err = "not an object"; return false; }
    J* ts = d.find("tilesets");
    if (!ts || ts->t != J::Obj) { err = "no 'tilesets' object"; return false; }
    for (size_t i = 0; i < ts->keys.size(); i++) {
        J& set = ts->vals[i];
        if (set.t != J::Obj) continue;
        for (size_t k = 0; k < set.keys.size(); k++) {
            J& t = set.vals[k];
            if (t.t != J::Obj) continue;
            J* p = t.find("path");
            if (!p || p->t != J::Str || p->s.empty()) continue;
            Entry e;
            e.path = p->s;
            if (J* tk = t.find("theme_key")) if (tk->t == J::Str) e.themeKey = tk->s;
            if (J* sr = t.find("src_rect")) {
                float v[4];
                if (num_at(*sr, 0, v[0]) && num_at(*sr, 1, v[1]) && num_at(*sr, 2, v[2]) && num_at(*sr, 3, v[3]) && v[2] > 0 && v[3] > 0 && v[0] >= 0 && v[1] >= 0) {
                    e.hasSrc = true; for (int q = 0; q < 4; q++) e.src[q] = v[q];
                }
            }
            if (J* dr = t.find("draw_size")) {
                float w, h;
                if (num_at(*dr, 0, w) && num_at(*dr, 1, h) && w > 0 && h > 0 && w <= 4096 && h <= 4096) { e.hasDraw = true; e.draw[0] = w; e.draw[1] = h; }
            }
            if (J* fw = t.find("frame_w")) if (fw->t == J::Num && fw->num() > 0 && fw->num() <= 4096) {
                e.frameW = (float)fw->num();
                if (J* fr = t.find("frame")) if (fr->t == J::Num && fr->num() >= 0 && fr->num() < 64) e.frame = (int)fr->num();
                if (J* nt = t.find("native")) if (nt->t == J::Bool) e.native = nt->b;
            }
            if (J* rp = t.find("repeat")) {
                float nx, ny;
                if (num_at(*rp, 0, nx) && num_at(*rp, 1, ny) && nx >= 1 && ny >= 1 && nx <= 8 && ny <= 8) { e.rep[0] = (int)nx; e.rep[1] = (int)ny; }
            }
            m.e[ts->keys[i] + "/" + set.keys[k]] = e;
        }
    }
    if (J* th = d.find("themes")) if (th->t == J::Obj) {
        for (size_t i = 0; i < th->keys.size(); i++) {
            J& t = th->vals[i];
            if (t.t != J::Obj) continue;
            Theme T;
            T.id = th->keys[i];
            if (J* l = t.find("label")) if (l->t == J::Str) T.label = l->s;
            if (J* b = t.find("bg")) if (b->t == J::Str) T.bg = b->s;
            if (J* cf = t.find("confidence")) if (cf->t == J::Str) T.confidence = cf->s;
            if (J* n = t.find("N")) if (n->t == J::Obj) for (size_t q = 0; q < n->keys.size(); q++) if (n->vals[q].t == J::Num) T.N[n->keys[q]] = n->vals[q].inum();
            m.themes.push_back(T);
        }
    }
    m.loaded = true;
    out = std::move(m);
    return true;
}

// frame of a strip: x = frame * frameW, y = 0, width = frameW, height = the file's height (all in texture-file pixels)
struct Fr { float x, y, w, h; };
inline Fr frame_rect(float frameW, int frame, float fileH) { return {frameW * (float)frame, 0.f, frameW, fileH}; }
inline bool frame_ok(float fileW, float frameW, int frame) { return frameW > 0 && frame >= 0 && fileW >= 1.f && (float)(frame + 1) * frameW <= fileW + 0.5f; }

// "{N}" -> the theme's number for the entry's theme_key. Returns "" when it cannot be resolved (the caller then draws a colored marker).
inline std::string resolve_path(const Entry& e, const Theme* th) {
    size_t pos = e.path.find("{N}");
    if (pos == std::string::npos) return e.path;
    if (!th) return "";
    auto it = th->N.find(e.themeKey);
    if (it == th->N.end()) return "";
    std::string p = e.path;
    while ((pos = p.find("{N}")) != std::string::npos) p.replace(pos, 3, std::to_string(it->second));
    return p;
}

// the info bar marks themes that are not rated high/medium (unknown = low)
inline bool theme_is_guess(const Theme& t) { return t.confidence != "high" && t.confidence != "medium"; }

// ---- rule R1: every tile is drawn at its dev size with its bottom-left corner on the bottom-left corner of its cell (extends up and right) ----
struct Box { float x, y, w, h; };   // map-local units, y up
inline Box tile_box(int col, int rowTop, int gh, float w, float h) { return {col * edv::CELLU, (gh - 1 - rowTop) * edv::CELLU, w, h}; }
// Rows lower on the screen (bigger row index) are in front, so the overhang (top face) of a stone covers the bottom of the stone behind it.
inline int row_z(int rowTop) { return 1 + rowTop; }

struct Cover { float s, x, y; };    // scale and bottom-left corner of a picture scaled to COVER the screen, centred
inline Cover cover(float W, float H, float cw, float ch) {
    if (cw < 1.f || ch < 1.f) return {1.f, 0.f, 0.f};
    float s = std::max(W / cw, H / ch);
    return {s, (W - cw * s) / 2, (H - ch * s) / 2};
}

// ---- markers / badges (tiles without a texture) ----
struct Rgb { uint8_t r, g, b; };
inline std::string marker_label(const std::string& base) {
    if (base == "playerstart1") return "PS";   // player spawn
    if (base == "minkeypos") return "KP";      // key position
    if (base == "k") return "KY";
    std::string s;
    for (char c : base) if (std::isalpha((unsigned char)c)) { s += (char)std::toupper((unsigned char)c); if (s.size() == 2) return s; }
    for (char c : base) if (std::isdigit((unsigned char)c)) { s += c; if (s.size() == 2) return s; }
    while (s.size() < 2) s += '?';
    return s;
}
inline Rgb hash_color(const std::string& s) {
    unsigned h = 2166136261u;
    for (char c : s) { h ^= (unsigned char)c; h *= 16777619u; }
    return {(uint8_t)(70 + (h & 0x7F)), (uint8_t)(70 + ((h >> 8) & 0x7F)), (uint8_t)(70 + ((h >> 16) & 0x7F))};
}
inline Rgb marker_color(const std::string& set, const std::string& base) {
    if (base.compare(0, 11, "playerstart") == 0) return {40, 200, 70};
    if (base == "minkeypos") return {255, 200, 0};
    if (base == "k") return {240, 160, 30};
    return hash_color(set + base);
}
inline int tag_number(const std::string& base) {   // "tag12" -> 12, anything else -> -1
    if (base.size() < 4 || base.compare(0, 3, "tag") != 0) return -1;
    int n = 0;
    for (size_t i = 3; i < base.size(); i++) { if (base[i] < '0' || base[i] > '9') return -1; n = n * 10 + (base[i] - '0'); if (n > 999) return -1; }
    return n;
}
inline Rgb tag_color(int n) {   // a distinct, fairly dark colour per tag number (HSV, s=0.6, v=0.65)
    float h = (float)((n * 47) % 360) / 60.f, s = 0.6f, v = 0.65f;
    int i = (int)h; float f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    float r = v, g = t, b = p;
    switch (i % 6) { case 1: r = q; g = v; b = p; break; case 2: r = p; g = v; b = t; break; case 3: r = p; g = q; b = v; break;
                     case 4: r = t; g = p; b = v; break; case 5: r = v; g = p; b = q; break; default: break; }
    return {(uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255)};
}

}  // namespace edt
