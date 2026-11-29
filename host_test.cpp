#include <cstdarg>
#include <cstdio>
#include <set>
#include <cassert>
#include <iostream>
extern "C" int __android_log_print(int, const char*, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); printf("  [log] "); vprintf(fmt, ap); printf("\n"); va_end(ap); return 0;
}
#include "bfeditor.cpp"

#include <cmath>
#include <map>
static std::set<void*> alive; static int created = 0, removed = 0, errors = 0;
static std::map<void*, std::vector<void*>> kids; static std::map<void*, void*> parentOf;
static std::map<void*, Vec2> posOf; static std::map<void*, float> scaleOf; static std::map<void*, bool> visOf;
static int spritePosCalls = 0, spriteScaleCalls = 0, nodePosOnSprite = 0, labelsMade = 0; static bool labelFail = false;
static std::set<void*> spriteSet;
// --- C2 fake textures: path -> native size. A sprite can only be created for a path that is in here (like the real FileUtils).
static std::map<std::string, Size> fakeTex; static std::map<void*, Size> sizeOf; static std::map<void*, std::string> spritePath;
static std::map<void*, Rect> spriteRect; static std::map<void*, int> zOf; static std::map<void*, std::pair<float, float>> scaleXY;
static int badCreate = 0, spritesMade = 0, rectCalls = 0;
static std::map<void*, std::string> labelText;
static const std::string BASE = "./test_data/assets/";
void* f_lc(const Color4B&, float, float) { void* p = malloc(16); alive.insert(p); created++; return p; }
void f_pos(void* n, const Vec2& p) { posOf[n] = p; if (spriteSet.count(n)) nodePosOnSprite++; }
void f_add(void* parent, void* child, int z) { kids[parent].push_back(child); parentOf[child] = parent; zOf[child] = z; }
static void kill_rec(void* n) {  // like the engine: removing a node releases its whole subtree
    for (void* c : kids[n]) kill_rec(c);
    kids.erase(n); parentOf.erase(n); posOf.erase(n); scaleOf.erase(n); visOf.erase(n); spriteSet.erase(n);
    sizeOf.erase(n); spritePath.erase(n); spriteRect.erase(n); zOf.erase(n); scaleXY.erase(n); labelText.erase(n);
    alive.erase(n); removed++; free(n);
}
void f_rm(void* n, bool) {
    if (!alive.count(n)) { errors++; printf("  !! removing unknown/dead node %p\n", n); return; }
    auto it = parentOf.find(n);
    if (it != parentOf.end()) { auto& v = kids[it->second]; v.erase(std::remove(v.begin(), v.end(), n), v.end()); }
    kill_rec(n);
}
void f_vis(void* n, bool v) { visOf[n] = v; }
static Size S = {64, 89}; static Size WS = {2608, 1220};
const Size& f_cs(void* n) { auto it = sizeOf.find(n); return it == sizeOf.end() ? S : it->second; }
const Size& f_win(void*) { return WS; }
void f_scale(void* n, float s) { scaleOf[n] = s; scaleXY[n] = {s, s}; }
void f_sp_pos(void* n, const Vec2& p) { spritePosCalls++; posOf[n] = p; }
void f_sp_scale(void* n, float s) { spriteScaleCalls++; scaleOf[n] = s; scaleXY[n] = {s, s}; }
void f_sp_scale2(void* n, float sx, float sy) { spriteScaleCalls++; scaleXY[n] = {sx, sy}; }
void* f_label(const std::string& txt, const std::string&, float, const Size&, int, int) { if (labelFail) return nullptr; labelsMade++; void* n = f_lc({}, 0, 0); labelText[n] = txt; return n; }
void f_sp_rect(void* n, const Rect& r) { rectCalls++; sizeOf[n] = Size{r.w, r.h}; spriteRect[n] = r; }   // like the engine: the content size becomes the rect size
void* f_fu() { return (void*)0x1; }
bool f_exist(void*, const std::string& p) { return file_exists(g_filesDir + p) || file_exists(BASE + p) || fakeTex.count(p); }
std::string f_get(void*, const std::string& p) {
    std::string path = file_exists(g_filesDir + p) ? g_filesDir + p : BASE + p;
    std::ifstream f(path, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str();
}
void f_purge(void*) {}
void* f_sfc() { return (void*)0x2; }
void* f_frame(void*, const std::string& n) { return (n == "stone.png") ? (void*)0x3 : nullptr; }
void* f_sc(const std::string& p) {
    auto it = fakeTex.find(p);
    if (it == fakeTex.end()) { badCreate++; printf("  !! Sprite::create for a MISSING file: %s\n", p.c_str()); return nullptr; }
    void* n = f_lc({}, 0, 0); spriteSet.insert(n); sizeOf[n] = it->second; spritePath[n] = p; spritesMade++; return n;
}
void* f_scr(const std::string& p, const Rect& r) {
    if (!fakeTex.count(p)) { badCreate++; printf("  !! Sprite::create(rect) for a MISSING file: %s\n", p.c_str()); return nullptr; }
    void* n = f_lc({}, 0, 0); spriteSet.insert(n); sizeOf[n] = Size{r.w, r.h}; spritePath[n] = p; spriteRect[n] = r; spritesMade++; return n;
}
#define CHECK(c) do { if (!(c)) { errors++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool near(float a, float b, float e = 0.01f) { return std::fabs(a - b) <= e; }

// screen centre of cell (c, r from top) under the CURRENT view
static void center(int c, int r, float* x, float* y) {
    edv::Pt p = edv::to_screen(ed::view, c * edv::CELLU + edv::CELLU / 2, (ed::GH - 1 - r) * edv::CELLU + edv::CELLU / 2);
    *x = p.x; *y = p.y;
}
static void tap(int id, float x, float y) { ed::touch_begin(id, x, y); ed::touch_end(id); }

static void test_pure() {
    using namespace edv;
    View v; v.px = 100; v.py = 50; v.s = 2.f;
    Pt l = to_local(v, 300, 250); CHECK(near(l.x, 100) && near(l.y, 100));
    Pt s = to_screen(v, l.x, l.y); CHECK(near(s.x, 300) && near(s.y, 250));
    // cell_at: 23x11 map; point just inside / outside every edge
    int c = -1, r = -1;
    View u; u.px = 0; u.py = 0; u.s = 1.f;
    CHECK(cell_at(u, 23, 11, 0.5f, 0.5f, c, r) && c == 0 && r == 10);          // bottom-left cell
    CHECK(cell_at(u, 23, 11, 23 * 64 - 0.5f, 11 * 64 - 0.5f, c, r) && c == 22 && r == 0);  // top-right cell
    CHECK(!cell_at(u, 23, 11, -0.5f, 10, c, r)); CHECK(!cell_at(u, 23, 11, 10, -0.5f, c, r));
    CHECK(!cell_at(u, 23, 11, 23 * 64.f, 10, c, r)); CHECK(!cell_at(u, 23, 11, 10, 11 * 64.f, c, r));
    CHECK(cell_at(u, 23, 11, 63.9f, 63.9f, c, r) && c == 0 && r == 10); CHECK(cell_at(u, 23, 11, 64.1f, 64.1f, c, r) && c == 1 && r == 9);
    // with zoom + pan: every cell centre maps back to itself
    View w; w.px = -321.5f; w.py = 77.25f; w.s = 0.37f;
    bool allOk = true;
    for (int cc = 0; cc < 47; cc++) for (int rr = 0; rr < 11; rr++) {
        Pt p = to_screen(w, cc * CELLU + CELLU / 2, (10 - rr) * CELLU + CELLU / 2);
        int c2, r2; if (!cell_at(w, 47, 11, p.x, p.y, c2, r2) || c2 != cc || r2 != rr) allOk = false;
    }
    CHECK(allOk);
    // fit: map centred and inside the viewport
    Vp vp = {400, 20, 2300, 1200};
    View f = fit_view(vp, 23, 11);
    float mw = 23 * CELLU * f.s, mh = 11 * CELLU * f.s;
    CHECK(f.px >= vp.x0 - 0.01f && f.px + mw <= vp.x1 + 0.01f && f.py >= vp.y0 - 0.01f && f.py + mh <= vp.y1 + 0.01f);
    CHECK(near(f.px - vp.x0, vp.x1 - (f.px + mw), 0.1f) || near(f.py - vp.y0, vp.y1 - (f.py + mh), 0.1f));
    // pinch: the point under the old centre stays under the new centre, scale follows the distance ratio, limits hold
    View p0; p0.px = 200; p0.py = 100; p0.s = 1.f;
    Pt c0 = {900, 600}, c1 = {950, 640};
    Pt m0 = to_local(p0, c0.x, c0.y);
    View p1 = pinch(p0, c0, 200, c1, 300, 0.3f, 4.f);
    CHECK(near(p1.s, 1.5f)); Pt m1 = to_local(p1, c1.x, c1.y); CHECK(near(m0.x, m1.x, 0.05f) && near(m0.y, m1.y, 0.05f));
    CHECK(near(pinch(p0, c0, 100, c0, 100000, 0.3f, 4.f).s, 4.f)); CHECK(near(pinch(p0, c0, 100000, c0, 1, 0.3f, 4.f).s, 0.3f));
    CHECK(near(pinch(p0, c0, 0.f, c1, 5.f, 0.3f, 4.f).s, 1.f));  // degenerate distance: pure pan
    // clamp_pan: cannot lose the map
    View lost; lost.px = 1e6f; lost.py = -1e6f; lost.s = 1.f; clamp_pan(lost, vp, 23, 11);
    CHECK(lost.px <= vp.x1 - 100 && lost.py + 11 * CELLU >= vp.y0 + 100);
    View ok = f; View ok2 = f; clamp_pan(ok2, vp, 23, 11); CHECK(near(ok.px, ok2.px) && near(ok.py, ok2.py));  // a fitted map is untouched
    // line_cells
    std::vector<std::pair<int, int>> ln;
    line_cells(2, 3, 2, 3, ln); CHECK(ln.size() == 1);
    line_cells(0, 0, 5, 0, ln); CHECK(ln.size() == 6 && ln.front().first == 0 && ln.back().first == 5);
    line_cells(0, 0, 4, 4, ln); CHECK(ln.size() == 5 && ln[2].first == 2 && ln[2].second == 2);
    line_cells(5, 5, 1, 2, ln); CHECK(ln.front() == std::make_pair(5, 5) && ln.back() == std::make_pair(1, 2) && ln.size() == 5);
    bool conn = true; for (size_t i = 1; i < ln.size(); i++) if (std::abs(ln[i].first - ln[i - 1].first) > 1 || std::abs(ln[i].second - ln[i - 1].second) > 1) conn = false;
    CHECK(conn);
    // undo stack
    edu::Stack st; edu::Stroke o;
    CHECK(!st.can_undo() && !st.undo(o));
    for (int i = 0; i < 250; i++) st.push({{1, i, 0, 1}});
    st.push({});  // empty strokes are ignored
    int n = 0; while (st.undo(o)) n++;
    CHECK(n >= 100 && n == 200);
    CHECK(st.can_redo()); n = 0; while (st.redo(o)) n++; CHECK(n == 200);
    st.undo(o); st.push({{1, 999, 0, 1}}); CHECK(!st.can_redo());  // a new stroke drops the redo list
}

// ======================= C2 tests =======================
static std::string slurpf(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
static void setup_fake_textures() {
    fakeTex.clear();
    edt::TexMap m; std::string e;
    edt::parse(slurpf("./sample_levels/texture_map_test.json"), m, e);
    for (auto& kv : m.e) {
        std::string p = edt::resolve_path(kv.second, m.themes.empty() ? nullptr : &m.themes[0]);
        if (p.empty()) continue;
        Size sz = {64, 64};
        if (kv.first.rfind("floor/", 0) == 0) sz = {128, 128};
        else if (kv.first == "bomber/stone" || kv.first == "bomber/brickmaybe") sz = {64, 89};
        else if (kv.first.rfind("monsters/", 0) == 0) sz = {40, 40};   // deliberately NOT the dev size: the editor must scale it
        fakeTex[p] = sz;
    }
    fakeTex["bg/bg_grasslands.jpg"] = {1920, 1080};
}
struct R4 { float x, y, w, h; };
static Vec2 abs_pos(void* n) {   // map-local position of a node (sum of the positions up to, excluding, the map container)
    Vec2 p = {0, 0};
    while (n && n != ed::mapNode) {
        auto it = posOf.find(n); if (it != posOf.end()) { p.x += it->second.x; p.y += it->second.y; }
        auto pp = parentOf.find(n); n = pp == parentOf.end() ? nullptr : pp->second;
    }
    return p;
}
static R4 drawn(void* n) {   // the rectangle a sprite really covers: content size * scale, centred on its position
    Size c = sizeOf.count(n) ? sizeOf[n] : Size{0, 0};
    std::pair<float, float> sc = scaleXY.count(n) ? scaleXY[n] : std::make_pair(1.f, 1.f);
    float w = c.w * sc.first, h = c.h * sc.second; Vec2 p = abs_pos(n);
    return {p.x - w / 2, p.y - h / 2, w, h};
}
static bool same(const R4& a, const edt::Box& b) { return near(a.x, b.x, 0.05f) && near(a.y, b.y, 0.05f) && near(a.w, b.w, 0.05f) && near(a.h, b.h, 0.05f); }
static int find_cell(int L, int g) { for (size_t i = 0; i < ed::data[L].size(); i++) if (ed::data[L][i] == g) return (int)i; return -1; }
static int gid_named(const char* base) { for (auto& d : ed::defs) if (d.base == base) return d.gid; return -1; }
static void load_now() { ed::dirty = false; ed::act(ed::ACT_LOAD); }   // old tests: no "unsaved changes" question
static void reload_level() { ed::fileCache.clear(); ed::modeI = 0; ed::number = 1; load_now(); }
static void restore_apk_map() { int rc = system("cp sample_levels/texture_map_test.json test_data/assets/texture_map.json"); (void)rc; }

static void test_c2() {
    // ---------- pure: parser, {N}, geometry (R1), markers ----------
    std::string e; edt::TexMap m;
    CHECK(edt::parse(slurpf("./sample_levels/texture_map_test.json"), m, e));   // B's real map (spec v1)
    CHECK(m.loaded && m.e.size() >= 100 && m.themes.size() == 1 && m.themes[0].bg == "bg/bg_grasslands.jpg");
    CHECK(m.e.count("bomber/stone") && m.e.count("floor/floorbig") && m.e.count("monsters/amppari") && m.e.count("powerups/bombamount"));
    CHECK(edt::resolve_path(m.e["bomber/stone"], &m.themes[0]) == "newtiles/stonebatch/1_stonebatch.png");
    CHECK(edt::resolve_path(m.e["bomber/stone"], nullptr).empty());   // {N} with no theme -> unresolved
    CHECK(edt::resolve_path(m.e["bomber/doorclosed"], nullptr) == "tiles/sp/doorclosed.png");   // no {N} -> needs no theme
    const char* j11 = R"({"version":1,"spec":"1.1","future":[1,2,{"x":1}],"tilesets":{"bomber":{
      "stone":{"path":"a/{N}_s.png","theme_key":"sb","src_rect":[10,20,64,89],"draw_size":[64,89],"weird":{"x":1},"align":"center","scale":"none"},
      "bad1":{"nopath":1},"bad2":{"path":""},"bad3":{"path":5},
      "badvals":{"path":"p.png","src_rect":[1,2,0,5],"repeat":[0,2],"draw_size":[-1,4]},
      "rep":{"path":"r.png","repeat":[2,3]},"notobj":5},
      "floor":{"floorbig":{"path":"f/{N}_floor.png","theme_key":"floor","repeat":[2,2],"draw_size":[256,256]}},"junk":7},
      "themes":{"1":{"label":"One","N":{"sb":1,"floor":3},"bg":"bg/one.jpg","extra":1},"2":{"label":"Two","N":{"sb":2,"floor":4},"bg":"bg/two.jpg"},"3":"notobj"},
      "unresolved":["x"],"unresolved_policy":{"purpose":{"playerstart1":"spawn"}}})";
    edt::TexMap m2;
    CHECK(edt::parse(j11, m2, e));
    CHECK(m2.e.count("bomber/stone") && m2.e["bomber/stone"].hasSrc && m2.e["bomber/stone"].src[2] == 64 && m2.e["bomber/stone"].hasDraw);
    CHECK(!m2.e.count("bomber/bad1") && !m2.e.count("bomber/bad2") && !m2.e.count("bomber/bad3") && !m2.e.count("bomber/notobj"));
    CHECK(m2.e.count("bomber/badvals") && !m2.e["bomber/badvals"].hasSrc && !m2.e["bomber/badvals"].hasDraw && m2.e["bomber/badvals"].rep[0] == 1 && m2.e["bomber/badvals"].rep[1] == 1);
    CHECK(m2.e["bomber/rep"].rep[0] == 2 && m2.e["bomber/rep"].rep[1] == 3);
    CHECK(m2.e["floor/floorbig"].rep[0] == 2 && m2.e["floor/floorbig"].hasDraw && m2.e["floor/floorbig"].draw[0] == 256);
    CHECK(m2.themes.size() == 2 && m2.themes[1].N["sb"] == 2 && m2.themes[0].label == "One");
    CHECK(edt::resolve_path(m2.e["bomber/stone"], &m2.themes[1]) == "a/2_s.png");
    CHECK(edt::resolve_path(m2.e["floor/floorbig"], &m2.themes[0]) == "f/3_floor.png");
    edt::Entry noKey; noKey.path = "x/{N}.png"; noKey.themeKey = "nothere";
    CHECK(edt::resolve_path(noKey, &m2.themes[0]).empty());
    edt::TexMap bad;
    CHECK(!edt::parse("not json", bad, e)); CHECK(!edt::parse("[]", bad, e)); CHECK(!edt::parse("{}", bad, e)); CHECK(!edt::parse("", bad, e)); CHECK(!bad.loaded);
    // R1 geometry: bottom-left corner on the bottom-left corner of the cell, extends up/right (11 rows)
    edt::Box b = edt::tile_box(3, 2, 11, 64, 89);
    CHECK(near(b.x, 192) && near(b.y, 512) && near(b.w, 64) && near(b.h, 89) && near(b.y + b.h, 601));   // overhangs the cell above by 25
    b = edt::tile_box(0, 10, 11, 128, 128); CHECK(near(b.x, 0) && near(b.y, 0) && near(b.x + b.w, 128));
    b = edt::tile_box(4, 0, 11, 256, 256); CHECK(near(b.y, 640) && near(b.y + b.h, 896));
    CHECK(edt::row_z(0) < edt::row_z(1) && edt::row_z(9) < edt::row_z(10) && edt::row_z(0) >= 1);   // lower rows in front
    edt::Cover cv = edt::cover(2608, 1220, 1920, 1080);
    CHECK(near(cv.s, 2608.f / 1920) && near(cv.x, 0, 0.01f) && cv.y < 0);                              // wide picture: fills the width, crops top/bottom
    cv = edt::cover(2608, 1220, 1000, 2000); CHECK(near(cv.s, 2.608f) && cv.x < 1e-3f + 0 && near(cv.y, (1220 - 2000 * 2.608f) / 2, 0.01f));
    CHECK(edt::cover(100, 100, 0, 0).s == 1.f);
    // markers / badges
    CHECK(edt::marker_label("playerstart1") == "PS" && edt::marker_label("minkeypos") == "KP" && edt::marker_label("k") == "KY");
    CHECK(edt::marker_label("tuliotus") == "TU" && edt::marker_label("bounty_1") == "BO" && edt::marker_label("x9") == "X9" && edt::marker_label("7") == "7?");
    CHECK(edt::tag_number("tag12") == 12 && edt::tag_number("tag1") == 1 && edt::tag_number("tag") == -1 && edt::tag_number("tagx") == -1 && edt::tag_number("stone") == -1);
    std::set<int> cols; for (int n = 1; n <= 30; n++) { edt::Rgb c = edt::tag_color(n); cols.insert(c.r << 16 | c.g << 8 | c.b); }
    CHECK(cols.size() == 30);   // 30 distinct plates
    edt::Rgb ps = edt::marker_color("bomber", "playerstart1"), kp = edt::marker_color("bomber", "minkeypos");
    CHECK(ps.g > 150 && ps.r < 100 && kp.r > 200 && kp.g > 150 && kp.b < 50);

    // ---------- engine: APK map (B1), R1 geometry for EVERY drawn cell ----------
    unlink((g_filesDir + "texture_map.json").c_str());
    reload_level();
    CHECK(ed::tex.loaded && ed::loaded && ed::GW == 23);
    badCreate = 0;
    int nSpr = 0, nMark = 0; bool geomOk = true, zOk = true;
    for (int L = 0; L < 5; L++) for (int idx = 0; idx < ed::GW * ed::GH; idx++) {
        int g = ed::data[L][idx]; if (!g) continue;
        void* n = ed::cellNodes[L][idx]; if (!n) { geomOk = false; continue; }
        int c = idx % ed::GW, r = idx / ed::GW;
        const ed::Def* d = ed::def_for(g);
        if (zOf[n] != edt::row_z(r)) zOk = false;
        if (spritePath.count(n)) {
            nSpr++;
            if (!d || d->dw <= 0 || !same(drawn(n), edt::tile_box(c, r, ed::GH, d->dw, d->dh))) { geomOk = false; printf("  geometry mismatch layer %d cell %d,%d %s\n", L, c, r, d ? d->base.c_str() : "?"); }
        } else nMark++;
    }
    printf("level 1: %d sprites, %d markers/badges, alive nodes=%zu, spritesMade=%d\n", nSpr, nMark, alive.size(), spritesMade);
    CHECK(geomOk && zOk && nSpr > 200 && badCreate == 0);
    {   // the named sizes of the task: stone 64x89, floor 128x128, floorbig 256x256 on its own grid; monsters scaled from 40x40 to their dev size
        int g = gid_named("stone"), i = find_cell(1, g); CHECK(g > 0 && i >= 0);
        R4 d = drawn(ed::cellNodes[1][i]); CHECK(near(d.w, 64) && near(d.h, 89));
        g = gid_named("floor"); i = find_cell(0, g); CHECK(g > 0 && i >= 0);
        if (i >= 0) { d = drawn(ed::cellNodes[0][i]); CHECK(near(d.w, 128) && near(d.h, 128)); }
        g = gid_named("floorbig"); i = find_cell(0, g); CHECK(g > 0 && i >= 0);
        if (i >= 0) { d = drawn(ed::cellNodes[0][i]); CHECK(near(d.w, 256) && near(d.h, 256) && near(d.x, (i % ed::GW) * 64.f)); }   // texture file is 128: scaled x2
        bool monOk = true, anyMon = false;
        for (int q = 0; q < ed::GW * ed::GH; q++) if (ed::data[2][q] && spritePath.count(ed::cellNodes[2][q])) { anyMon = true; const ed::Def* df = ed::def_for(ed::data[2][q]); R4 r4 = drawn(ed::cellNodes[2][q]); if (!near(r4.w, df->dw) || !near(r4.h, df->dh)) monOk = false; }
        CHECK(!anyMon || monOk);
    }
    {   // z-order: for two stones in the same column, the lower one (bigger row) has the bigger z
        int g = gid_named("stone"); int up = -1, low = -1;
        for (int c = 0; c < ed::GW && low < 0; c++) for (int r = 0; r + 1 < ed::GH; r++) if (ed::data[1][r * ed::GW + c] == g && ed::data[1][(r + 1) * ed::GW + c] == g) { up = r * ed::GW + c; low = (r + 1) * ed::GW + c; break; }
        CHECK(up >= 0 && zOf[ed::cellNodes[1][low]] > zOf[ed::cellNodes[1][up]]);
    }
    {   // palette uses the same code: icons fitted into the square
        int before = spritesMade; ed::page = 0; ed::build_palette();
        CHECK(spritesMade > before && !ed::palNodes.empty());
        for (int pg = 0; pg < 15; pg++) { ed::page = pg; ed::build_palette(); }   // every page builds (markers, badges, sprites) without errors
        ed::page = 0; ed::build_palette();
    }

    // ---------- fallbacks: a missing file never creates a sprite; no map / broken map ----------
    {
        std::string sp = edt::resolve_path(ed::tex.e["bomber/stone"], ed::cur_theme());
        Size keep = fakeTex[sp]; fakeTex.erase(sp);
        reload_level();
        int i = find_cell(1, gid_named("stone"));
        CHECK(i >= 0 && ed::cellNodes[1][i] && !spritePath.count(ed::cellNodes[1][i]));   // coloured marker instead
        CHECK(badCreate == 0);
        fakeTex[sp] = keep; reload_level();
        CHECK(spritePath.count(ed::cellNodes[1][find_cell(1, gid_named("stone"))]));
    }
    {   // everything missing: markers everywhere, labels are capped
        auto saved = fakeTex; fakeTex.clear(); ed::fileCache.clear();
        int l0 = labelsMade, s0 = spritesMade;
        ed::number = 1; load_now();
        printf("all textures missing: new labels=%d new sprites=%d\n", labelsMade - l0, spritesMade - s0);
        CHECK(spritesMade == s0 && badCreate == 0);
        CHECK(labelsMade - l0 >= 1 && labelsMade - l0 <= 60 + 12 + 2 + 6);   // 60 map markers + 12 palette + the info/message bars
        bool all = true; for (int L = 0; L < 5; L++) for (int q = 0; q < ed::GW * ed::GH; q++) if (ed::data[L][q] && !ed::cellNodes[L][q]) all = false;
        CHECK(all && !ed::bgNode && ed::mapBg);
        fakeTex = saved;
    }
    {   // broken override file -> coloured squares (see note); no map anywhere -> plain coloured squares, no labels
        // NOTE: O's search-path guard makes FileUtils prefer files/editor/<same name>, so a broken override also shadows the APK copy:
        // the editor then shows coloured squares (and logs why) until the broken file is fixed or deleted.
        write_file(g_filesDir + "texture_map.json", "{ this is not json");
        reload_level(); CHECK(!ed::tex.loaded && !spritePath.count(ed::cellNodes[1][find_cell(1, gid_named("stone"))]));
        unlink((g_filesDir + "texture_map.json").c_str()); unlink("test_data/assets/texture_map.json");
        int l0 = labelsMade, s0 = spritesMade; reload_level();
        CHECK(!ed::tex.loaded && spritesMade == s0 && labelsMade - l0 <= 6 && !ed::bgNode);   // only the info/message bars, no marker labels
        bool all = true; for (int L = 0; L < 5; L++) for (int q = 0; q < ed::GW * ed::GH; q++) if (ed::data[L][q] && !ed::cellNodes[L][q]) all = false;
        CHECK(all);
        ed::act(ed::ACT_THEME);   // no themes: nothing happens, no crash
        restore_apk_map();
    }

    // ---------- v1.1 keys, files/editor priority, themes ----------
    const char* custom = R"({"version":1,"spec":"1.1","tilesets":{
      "bomber":{"stone":{"path":"custom/{N}_stone.png","theme_key":"sb","src_rect":[10,20,64,89]}},
      "floor":{"floorbig":{"path":"f/{N}_floor.png","theme_key":"floor","repeat":[2,2],"draw_size":[256,256]},
               "floor":{"path":"f/{N}_floor.png","theme_key":"floor"}}},
      "themes":{"1":{"label":"Grass test","N":{"sb":1,"floor":3},"bg":"bg/one.jpg"},
                "2":{"label":"Snow test","N":{"sb":2,"floor":4},"bg":"bg/two.jpg"},
                "7":{"label":"No numbers","N":{},"bg":"bg/none.jpg"}}})";
    fakeTex["custom/1_stone.png"] = {256, 256}; fakeTex["custom/2_stone.png"] = {256, 256};
    fakeTex["f/3_floor.png"] = {128, 128}; fakeTex["f/4_floor.png"] = {128, 128};
    fakeTex["bg/one.jpg"] = {1000, 1000}; fakeTex["bg/two.jpg"] = {3000, 1000};
    write_file(g_filesDir + "texture_map.json", custom);
    ed::curThemeId.clear();
    reload_level();
    CHECK(ed::tex.loaded && ed::tex.themes.size() == 3 && ed::tex.e.size() == 3);   // files/editor wins over the APK map
    {
        int i = find_cell(1, gid_named("stone")); void* n = ed::cellNodes[1][i];
        CHECK(spritePath[n] == "custom/1_stone.png");
        CHECK(spriteRect[n].x == 10 && spriteRect[n].y == 20 && spriteRect[n].w == 64 && spriteRect[n].h == 89);   // src_rect handed to Sprite::create(file, Rect)
        CHECK(same(drawn(n), edt::tile_box(i % ed::GW, i / ed::GW, ed::GH, 64, 89)));
        int f = find_cell(0, gid_named("floorbig")); void* ct = ed::cellNodes[0][f];
        CHECK(f >= 0 && !spritePath.count(ct) && kids[ct].size() == 4);                      // repeat [2,2] -> 4 sprites in one container
        edt::Box fb = edt::tile_box(f % ed::GW, f / ed::GW, ed::GH, 256, 256);
        int hit = 0;
        for (int jj = 0; jj < 2; jj++) for (int ii = 0; ii < 2; ii++) for (void* k : kids[ct])
            if (same(drawn(k), edt::Box{fb.x + ii * 128.f, fb.y + jj * 128.f, 128.f, 128.f})) hit++;
        CHECK(hit == 4);
        CHECK(spritePath.count(ed::bgNode) && spritePath[ed::bgNode] == "bg/one.jpg" && !ed::mapBg);
        R4 bgr = drawn(ed::bgNode);   // background covers the whole screen, centred
        CHECK(bgr.x <= 0.01f && bgr.y <= 0.01f && bgr.x + bgr.w >= WS.w - 0.01f && bgr.y + bgr.h >= WS.h - 0.01f);
        CHECK(near(bgr.x + bgr.w / 2, WS.w / 2) && near(bgr.y + bgr.h / 2, WS.h / 2));
    }
    {   // theme selector: 1 -> 2 -> 7 -> 1; the view (zoom/pan) is kept; {N} expansion changes; unresolved N -> markers; no leaks
        ed::view.s = 0.9f; ed::view.px = 431.f; ed::view.py = 60.f; ed::apply_view();
        size_t alive1 = alive.size(); int i = find_cell(1, gid_named("stone"));
        ed::act(ed::ACT_THEME);
        CHECK(ed::curThemeId == "2" && spritePath[ed::cellNodes[1][i]] == "custom/2_stone.png" && spritePath[ed::bgNode] == "bg/two.jpg");
        CHECK(near(ed::view.s, 0.9f) && near(ed::view.px, 431.f) && near(posOf[ed::mapNode].x, 431.f));
        R4 bgr = drawn(ed::bgNode); CHECK(bgr.w >= WS.w - 0.01f && bgr.h >= WS.h - 0.01f && near(bgr.y + bgr.h / 2, WS.h / 2));   // 3000x1000: fills the width, taller than needed
        int f = find_cell(0, gid_named("floorbig")); R4 first = drawn(kids[ed::cellNodes[0][f]][0]); CHECK(near(first.w, 128));
        ed::act(ed::ACT_THEME);
        CHECK(ed::curThemeId == "7" && !spritePath.count(ed::cellNodes[1][i]) && ed::cellNodes[1][i] && !ed::bgNode && ed::mapBg);   // N missing & bg file missing
        ed::act(ed::ACT_THEME);
        CHECK(ed::curThemeId == "1" && spritePath[ed::cellNodes[1][i]] == "custom/1_stone.png" && alive.size() == alive1);
        for (int k = 0; k < 9; k++) ed::act(ed::ACT_THEME);
        CHECK(alive.size() == alive1 && badCreate == 0);
        ed::fit_view();
    }
    {   // tags: number badge (no sprite): plate + 7-segment digits of the number
        int tg = gid_named("tag12"); CHECK(tg > 0);
        ed::tool = tg; float x, y; center(5, 5, &x, &y); tap(0, x, y);
        void* n = ed::cellNodes[4][5 * ed::GW + 5];
        CHECK(ed::data[4][5 * ed::GW + 5] == tg && n && !spritePath.count(n) && kids[n].size() == 1 + 2 + 5);   // plate + '1' (2 segments) + '2' (5 segments)
        ed::tool = gid_named("tag3"); center(6, 5, &x, &y); tap(0, x, y);
        CHECK(kids[ed::cellNodes[4][5 * ed::GW + 6]].size() == 1 + 5);   // '3' = 5 segments
        ed::act(ed::ACT_UNDO); ed::act(ed::ACT_UNDO);
    }
    {   // markers for unresolved tiles carry a 2-letter label (playerstart1 -> PS) when text works
        int ps = gid_named("playerstart1"); CHECK(ps > 0);
        int i = find_cell(1, ps); if (i >= 0) { void* n = ed::cellNodes[1][i]; CHECK(n && !spritePath.count(n) && !kids[n].empty()); }
    }
    {   // the wide 47x11 level: node count stays sane even with 2x2 / 4x4 floors
        ed::number = 21; ed::modeI = 2; load_now();
        printf("quest4/21 with textures: alive=%zu sprites=%d\n", alive.size(), spritesMade);
        CHECK(ed::GW == 47 && alive.size() < 9000 && ed::view.s < 1.f);
    }
    unlink((g_filesDir + "texture_map.json").c_str());
    reload_level();
    CHECK(badCreate == 0);
}

// ======================= C3-a tests =======================
static double fakeNow = 0;
static double fake_clock() { return fakeNow; }
static bool has(const std::string& h, const char* n) { return h.find(n) != std::string::npos; }
static std::string ltext(void* n) { auto it = labelText.find(n); return it == labelText.end() ? std::string() : it->second; }
static void paint_at_cell(int gid, int c, int r) { float x, y; ed::tool = gid; center(c, r, &x, &y); tap(0, x, y); }

static void test_c3a() {
    // ---------- pure: spec 1.2 keys ----------
    const char* js = R"({"tilesets":{"bomber":{
        "stone":{"path":"s/{N}.png","theme_key":"a","frame_w":64,"frame":2,"native":true,"src_rect":[0,0,64,89]},
        "br":{"path":"b.png","frame_w":64,"frame":1},
        "badfw":{"path":"c.png","frame_w":-5,"frame":3,"native":true},
        "badfr":{"path":"d.png","frame_w":32,"frame":99,"native":"yes"},"plain":{"path":"e.png"}}},"themes":{}})";
    edt::TexMap m; std::string e;
    CHECK(edt::parse(js, m, e));
    CHECK(m.e["bomber/stone"].frameW == 64 && m.e["bomber/stone"].frame == 2 && m.e["bomber/stone"].native && m.e["bomber/stone"].hasSrc);
    CHECK(m.e["bomber/br"].frameW == 64 && m.e["bomber/br"].frame == 1 && !m.e["bomber/br"].native);
    CHECK(m.e["bomber/badfw"].frameW == 0 && m.e["bomber/badfw"].frame == 0 && !m.e["bomber/badfw"].native);   // bad frame_w: all three ignored
    CHECK(m.e["bomber/badfr"].frameW == 32 && m.e["bomber/badfr"].frame == 0 && !m.e["bomber/badfr"].native);   // out-of-range frame / non-bool native ignored
    CHECK(m.e["bomber/plain"].frameW == 0);
    edt::Fr f = edt::frame_rect(64, 2, 89); CHECK(near(f.x, 128) && near(f.y, 0) && near(f.w, 64) && near(f.h, 89));
    CHECK(edt::frame_ok(192, 64, 2) && !edt::frame_ok(192, 64, 3) && !edt::frame_ok(0, 64, 0) && !edt::frame_ok(192, 0, 0) && !edt::frame_ok(192, 64, -1));

    // ---------- engine: strips of different heights ----------
    unlink((g_filesDir + "texture_map.json").c_str());
    const char* strip = R"({"version":1,"spec":"1.2","tilesets":{"bomber":{
      "stone":{"path":"st/{N}_stone.png","theme_key":"sb","frame_w":64,"frame":0,"native":true,"src_rect":[0,0,64,89]},
      "brickmaybe":{"path":"st/{N}_tent.png","theme_key":"tb","frame_w":64,"frame":1,"native":true},
      "brickforced":{"path":"st/{N}_tent.png","theme_key":"tb","frame_w":64,"frame":2},
      "doorclosed":{"path":"st/{N}_stone.png","theme_key":"sb","frame_w":64,"frame":5}}},
      "themes":{"1":{"label":"T1","N":{"sb":1,"tb":1}},"2":{"label":"T2","N":{"sb":2,"tb":2}}}})";
    fakeTex["st/1_stone.png"] = {192, 100}; fakeTex["st/2_stone.png"] = {192, 116}; fakeTex["st/1_tent.png"] = {192, 88}; fakeTex["st/2_tent.png"] = {192, 95};
    write_file(g_filesDir + "texture_map.json", strip);
    ed::curThemeId.clear(); reload_level();
    CHECK(ed::tex.loaded && ed::tex.e["bomber/stone"].frameW == 64);
    int stone = gid_named("stone"), bm = gid_named("brickmaybe"), bf = gid_named("brickforced"), dc = gid_named("doorclosed");
    CHECK(stone > 0 && bm > 0 && bf > 0 && dc > 0);
    paint_at_cell(stone, 1, 1); paint_at_cell(bm, 3, 1); paint_at_cell(bf, 5, 1); paint_at_cell(dc, 7, 1);
    auto cellNode = [&](int c, int r) { return ed::cellNodes[1][r * ed::GW + c]; };
    int sp0 = rectCalls;
    void* n = cellNode(1, 1);
    CHECK(spritePath[n] == "st/1_stone.png" && spriteRect[n].x == 0 && spriteRect[n].w == 64 && near(spriteRect[n].h, 100));   // frame_w wins over src_rect (h 89 vs file height 100)
    CHECK(same(drawn(n), edt::tile_box(1, 1, ed::GH, 64, 100)));                                                            // native: its own pixel size
    n = cellNode(3, 1);
    CHECK(spritePath[n] == "st/1_tent.png" && near(spriteRect[n].x, 64) && near(spriteRect[n].h, 88) && same(drawn(n), edt::tile_box(3, 1, ed::GH, 64, 88)));
    n = cellNode(5, 1);   // not native: frame 2 scaled to the dev size
    const ed::Def* dbf = ed::def_for(bf);
    CHECK(near(spriteRect[n].x, 128) && same(drawn(n), edt::tile_box(5, 1, ed::GH, dbf->dw, dbf->dh)));
    n = cellNode(7, 1);   // frame 5 does not exist in a 192 px strip -> coloured marker, no crash, no stray sprite
    CHECK(n && !spritePath.count(n) && badCreate == 0);
    (void)sp0;
    {   // the strip height changes per theme: 100 -> 116
        ed::view.s = 0.8f; ed::view.px = 450; ed::view.py = 70; ed::apply_view();
        ed::act(ed::ACT_THEME);
        n = cellNode(1, 1);
        CHECK(ed::curThemeId == "2" && spritePath[n] == "st/2_stone.png" && same(drawn(n), edt::tile_box(1, 1, ed::GH, 64, 116)));
        CHECK(same(drawn(cellNode(3, 1)), edt::tile_box(3, 1, ed::GH, 64, 95)));
        ed::act(ed::ACT_THEME);
    }
    {   // without Sprite::setTextureRect nothing is drawn wrong: markers
        SpriteSetRect keep = A.spSetTextureRect; A.spSetTextureRect = nullptr;
        ed::act(ed::ACT_THEME); ed::act(ed::ACT_THEME);   // forces a rebuild of the cells
        CHECK(cellNode(1, 1) && !spritePath.count(cellNode(1, 1)));
        A.spSetTextureRect = keep; ed::act(ed::ACT_THEME); ed::act(ed::ACT_THEME);
        CHECK(spritePath.count(cellNode(1, 1)));
    }
    unlink((g_filesDir + "texture_map.json").c_str());

    // ---------- message line, info bar, dirty flag ----------
    ed::clockFn = fake_clock; fakeNow = 1000;
    unlink("./test_data/out/mapfilesworld1/test1/1.json"); unlink("./test_data/out/backup/mapfilesworld1/test1/1.json");
    reload_level();
    CHECK(!ed::dirty && !ed::hasCopy);
    CHECK(has(ed::infoStr, "#1") && has(ed::infoStr, "mapfilesworld1/test1/1.json") && has(ed::infoStr, "23x11") && has(ed::infoStr, "[original]"));
    CHECK(ed::infoText && has(ltext(ed::infoText), "23x11") && has(ltext(ed::infoText), "[original]"));      // really shown
    CHECK(ed::msgStr.rfind("Loaded mapfilesworld1/test1/1.json", 0) == 0 && ed::msgText && has(ltext(ed::msgText), "Loaded") && has(ed::msgStr, "texture_map.json: 119 tiles"));
    paint_at_cell(gid_named("stone"), 2, 2);
    paint_at_cell(gid_named("brickmaybe"), 4, 2);
    CHECK(ed::dirty && has(ed::infoStr, "MODIFIED") && has(ltext(ed::infoText), "MODIFIED"));
    ed::act(ed::ACT_UNDO); ed::act(ed::ACT_UNDO); CHECK(ed::dirty);                                          // undo/redo also count as modified
    ed::act(ed::ACT_UNDO); CHECK(ed::msgStr == "Nothing to undo");
    ed::act(ed::ACT_REDO); ed::act(ed::ACT_REDO); ed::act(ed::ACT_REDO); CHECK(ed::msgStr == "Nothing to redo");

    // ---------- confirmations ----------
    ed::number = 1;
    ed::act(ed::ACT_LOAD);                                                                                   // dirty: only asks
    CHECK(ed::msgStr == "Unsaved changes - tap LOAD again to discard" && ed::dirty && ed::data[1][2 * 23 + 2] == stone);
    fakeNow += 1; ed::act(ed::ACT_LOAD);                                                                     // 2nd tap within 3 s: loads, edits discarded
    CHECK(!ed::dirty && ed::msgStr.rfind("Loaded", 0) == 0 && ed::data[1][2 * 23 + 2] != stone);
    paint_at_cell(gid_named("stone"), 2, 2); CHECK(ed::dirty);
    ed::act(ed::ACT_LOAD); fakeNow += 3.5; ed::act(ed::ACT_LOAD);                                            // too late: asks again
    CHECK(ed::dirty && ed::msgStr == "Unsaved changes - tap LOAD again to discard");
    ed::act(ed::ACT_FIT); fakeNow += 0.5; ed::act(ed::ACT_LOAD);                                             // another button in between cancels the question
    CHECK(ed::dirty && has(ed::msgStr, "tap LOAD again"));
    // SAVE: no saved copy yet -> no question
    CHECK(!file_exists("./test_data/out/mapfilesworld1/test1/1.json"));
    ed::act(ed::ACT_SAVE);
    CHECK(file_exists("./test_data/out/mapfilesworld1/test1/1.json") && !ed::dirty && ed::hasCopy && ed::msgStr == "Saved mapfilesworld1/test1/1.json");
    CHECK(has(ed::infoStr, "[saved copy]") && !has(ed::infoStr, "MODIFIED"));
    // SAVE over an existing copy: asks first, file untouched until the 2nd tap
    std::string before = slurpf("./test_data/out/mapfilesworld1/test1/1.json");
    paint_at_cell(gid_named("brickmaybe"), 6, 2);
    ed::act(ed::ACT_SAVE);
    CHECK(ed::msgStr == "Tap SAVE again to overwrite" && slurpf("./test_data/out/mapfilesworld1/test1/1.json") == before && ed::dirty);
    fakeNow += 3.5; ed::act(ed::ACT_SAVE); CHECK(ed::msgStr == "Tap SAVE again to overwrite" && slurpf("./test_data/out/mapfilesworld1/test1/1.json") == before);   // expired
    fakeNow += 1; ed::act(ed::ACT_SAVE);
    CHECK(ed::msgStr == "Saved mapfilesworld1/test1/1.json" && slurpf("./test_data/out/mapfilesworld1/test1/1.json") != before && !ed::dirty);
    // RESTORE: asks, then deletes our copy and reloads the original
    ed::act(ed::ACT_RESTORE);
    CHECK(has(ed::msgStr, "Tap RESTORE again") && file_exists("./test_data/out/mapfilesworld1/test1/1.json"));
    fakeNow += 1; ed::act(ed::ACT_RESTORE);
    CHECK(!file_exists("./test_data/out/mapfilesworld1/test1/1.json") && ed::msgStr == "Restored the original mapfilesworld1/test1/1.json" && !ed::dirty && !ed::hasCopy && has(ed::infoStr, "[original]"));
    ed::act(ed::ACT_RESTORE); CHECK(has(ed::msgStr, "Nothing to restore"));                                  // nothing left to restore: no question

    // ---------- failures say why ----------
    ed::number = 999; ed::act(ed::ACT_LOAD);
    CHECK(has(ed::msgStr, "Level 999 not found") && ed::loaded && ed::GW == 23);
    write_file(g_filesDir + "mapfilesworld1/test1/2.json", "{ not a level");
    ed::number = 2; ed::fileCache.clear(); ed::act(ed::ACT_LOAD);
    CHECK(ed::msgStr.rfind("Cannot open mapfilesworld1/test1/2.json:", 0) == 0 && ed::curNumber == 1);        // the level on screen stays
    unlink((g_filesDir + "mapfilesworld1/test1/2.json").c_str());
    ed::number = 1; ed::act(ed::ACT_LOAD);
    paint_at_cell(gid_named("stone"), 2, 2);
    {   // writing impossible: the folder lives under a regular FILE
        write_file("./test_data/blocker", "i am a file");
        std::string keep = g_filesDir; g_filesDir = "./test_data/blocker/sub/";
        ed::act(ed::ACT_SAVE);
        g_filesDir = keep;
        CHECK(ed::msgStr.rfind("SAVE FAILED: cannot write mapfilesworld1/test1/1.json", 0) == 0 && has(ed::msgStr, "(Not a directory)") && has(ed::msgStr, "[IO]") && ed::dirty);
        printf("save failure message: %s\n", ed::msgStr.c_str());
    }
    // no text available: everything still works, only the strips are missing
    {
        size_t a0 = alive.size();
        for (int i = 0; i < 30; i++) ed::set_msg("message " + std::to_string(i), i % 4);
        CHECK(alive.size() == a0 && ed::msgStr == "message 29");                                              // no node leak per message
        ed::textOk = false; ed::set_msg("no text now"); ed::update_info();
        CHECK(ed::msgStr == "no text now" && !ed::msgText && !ed::infoText && !ed::msgPlate && !ed::infoPlate);
        ed::textOk = true; ed::update_info(); CHECK(ed::infoText != nullptr);
    }
    ed::dirty = false; ed::clockFn = nullptr;
    reload_level();
}

int main() {
    g_filesDir = "./test_data/out/";
    A.lcCreate = f_lc; A.setPos = f_pos; A.addChild = f_add; A.setVisible = f_vis; A.removeFromParent = f_rm; A.setScale = f_scale;
    A.getContentSize = f_cs; A.getWin = f_win; A.fuInst = f_fu; A.fuIsExist = f_exist; A.fuGetString = f_get; A.fuPurge = f_purge;
    A.spriteCreate = f_sc; A.spriteCreateRect = f_scr; A.spSetScale2 = f_sp_scale2; A.spSetTextureRect = f_sp_rect;
    A.spSetPos = f_sp_pos; A.spSetScale = f_sp_scale; A.labelCreate = f_label;
    setup_fake_textures();
    test_pure();
    void* root = f_lc({}, 1, 1);
    ed::build_ui(root, WS.w, WS.h);
    printf("UI built: %d nodes, %zu static buttons, labels=%d\n", created, ed::btns.size(), labelsMade);
    CHECK(ed::btns.size() == 31);   // 30 + THEME
    CHECK(labelsMade == 12 + 3);    // 11 labelled buttons + PAN/PAINT + THEME + info bar + message line
    for (auto& b : ed::btns) CHECK(b.w >= 90.f && b.h >= 90.f);   // touch targets >= 90 px
    {   // the always-visible red toggle must not overlap any editor button, and must be on screen (O)
        const auto& t = g_toggle;
        CHECK(t.x >= 0 && t.y >= 0 && t.x + t.w <= WS.w && t.y + t.h <= WS.h);
        for (auto& b : ed::btns) CHECK(t.x + t.w + 10 <= b.x || b.x + b.w + 10 <= t.x || t.y + t.h + 10 <= b.y || b.y + b.h + 10 <= t.y);
        printf("toggle button at (%.0f,%.0f)\n", t.x, t.y);
    }
    // no two buttons overlap, none outside the screen
    for (size_t i = 0; i < ed::btns.size(); i++) {
        auto& a = ed::btns[i];
        CHECK(a.x >= 0 && a.y >= 0 && a.x + a.w <= WS.w && a.y + a.h <= WS.h);
        for (size_t j = i + 1; j < ed::btns.size(); j++) { auto& b = ed::btns[j];
            bool ov = a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; if (ov) { printf("overlap %d/%d\n", a.id, b.id); CHECK(!ov); } }
    }

    // 1) load level 1 (world)
    ed::number = 1; load_now();
    for (auto& b : ed::palBtns) { const auto& t = g_toggle; CHECK(t.x + t.w + 10 <= b.x || b.x + b.w + 10 <= t.x || t.y + t.h + 10 <= b.y || b.y + b.h + 10 <= t.y); }
    CHECK(ed::loaded); CHECK(ed::GW == 23 && ed::GH == 11);
    printf("defs=%zu view s=%.3f at (%.1f,%.1f) alive=%zu\n", ed::defs.size(), ed::view.s, ed::view.px, ed::view.py, alive.size());
    CHECK(ed::defs.size() > 100);
    CHECK(ed::mapNode && near(posOf[ed::mapNode].x, ed::view.px) && near(scaleOf[ed::mapNode], ed::view.s));  // engine node follows the view
    CHECK(spritePosCalls > 0 && nodePosOnSprite == 0);   // sprites only ever get the Sprite:: setters
    ed::act(5); ed::act(3); CHECK(ed::number == 153);
    ed::act(ed::ACT_CLEAR); CHECK(ed::number == 0);
    ed::number = 1; ed::act(ed::ACT_MODE); CHECK(ed::MODES[ed::modeI] == 2); ed::modeI = 0;

    // 2) paint a stone, a monster, a powerup, a tag, then erase one (default view = fitted)
    auto gidOf = [&](const char* base) { for (auto& d : ed::defs) if (d.base == base) return d.gid; return -1; };
    int stone = gidOf("stone"), orc = gidOf("orc"), bomb = gidOf("bombamount"), tag3 = gidOf("tag3");
    CHECK(stone > 0 && orc > 0 && bomb > 0 && tag3 > 0);
    float x, y;
    ed::tool = stone; center(3, 2, &x, &y); ed::touch_begin(0, x, y); center(4, 2, &x, &y); ed::touch_move(0, x, y); ed::touch_end(0);
    CHECK(ed::data[1][2 * 23 + 3] == stone && ed::data[1][2 * 23 + 4] == stone);
    ed::tool = orc; center(7, 5, &x, &y); tap(0, x, y); CHECK(ed::data[2][5 * 23 + 7] == orc);
    ed::tool = bomb; center(8, 5, &x, &y); tap(0, x, y); CHECK(ed::data[3][5 * 23 + 8] == bomb);
    ed::tool = tag3; center(9, 5, &x, &y); tap(0, x, y); CHECK(ed::data[4][5 * 23 + 9] == tag3);
    ed::tool = 0; center(3, 2, &x, &y); tap(0, x, y);
    CHECK(ed::data[1][2 * 23 + 3] == 0 && ed::data[1][2 * 23 + 4] == stone);
    ed::tool = stone; tap(0, 5, 5);   // touch in the left panel: nothing
    for (int i = 0; i < 20; i++) ed::act(ed::ACT_PGDN);
    for (int i = 0; i < 20; i++) ed::act(ed::ACT_PGUP);
    ed::act(ed::ACT_PAL + 0); CHECK(ed::tool == ed::defs[0].gid);

    // 3) save -> backup + override; reload shows our copy; restore removes it
    ed::act(ed::ACT_SAVE);
    CHECK(file_exists("./test_data/out/mapfilesworld1/test1/1.json"));
    CHECK(file_exists("./test_data/out/backup/mapfilesworld1/test1/1.json"));
    ed::number = 1; load_now();
    CHECK(ed::data[2][5 * 23 + 7] == orc);
    ed::act(ed::ACT_RESTORE); ed::act(ed::ACT_RESTORE);   // asks first, the 2nd tap restores
    CHECK(!file_exists("./test_data/out/mapfilesworld1/test1/1.json"));
    CHECK(ed::data[2][5 * 23 + 7] == 0);

    // 4) EXACT painting under zoom + pan (a deliberately odd view), cell borders included
    ed::tool = stone;
    ed::view.s = 0.9f; ed::view.px = 431.3f; ed::view.py = 57.7f; ed::apply_view();
    bool exact = true;
    for (int c = 0; c < 23; c += 3) for (int r = 0; r < 11; r += 2) {
        std::vector<int> before = ed::data[1];
        center(c, r, &x, &y); tap(0, x, y);
        for (int i = 0; i < 23 * 11; i++) if (i != r * 23 + c && ed::data[1][i] != before[i]) exact = false;
        if (ed::data[1][r * 23 + c] != stone) exact = false;
        ed::do_undo();
        if (ed::data[1] != before) exact = false;
    }
    CHECK(exact);
    {   // 1 px inside the corners of a cell paints that cell, 1 px outside paints the neighbour/nothing
        std::vector<int> before = ed::data[1];
        edv::Pt p = edv::to_screen(ed::view, 5 * 64 + 1 / ed::view.s, 4 * 64 + 1 / ed::view.s);  // inside bottom-left corner of cell (5, row 6)
        tap(0, p.x, p.y); CHECK(ed::data[1][(10 - 4) * 23 + 5] == stone); ed::do_undo();
        p = edv::to_screen(ed::view, 5 * 64 - 1 / ed::view.s, 4 * 64 + 5);
        tap(0, p.x, p.y); CHECK(ed::data[1][(10 - 4) * 23 + 4] == stone && ed::data[1][(10 - 4) * 23 + 5] == before[(10 - 4) * 23 + 5]); ed::do_undo();
        CHECK(ed::data[1] == before);
    }
    // a touch over the left panel (even where the map would be underneath) never paints
    { std::vector<int> before = ed::data[1]; ed::view.px = 0; ed::apply_view(); tap(0, 100, 600); CHECK(ed::data[1] == before); }
    ed::fit_view();

    // 5) undo/redo: one drag stroke = one step, with a fast drag leaving no gaps
    ed::hist.clear(); ed::update_hist_ui();
    std::vector<int> base = ed::data[1];
    center(1, 8, &x, &y); ed::touch_begin(0, x, y); center(10, 8, &x, &y); ed::touch_move(0, x, y); ed::touch_end(0);   // 10 cells in ONE event jump
    int cnt = 0; for (int c = 1; c <= 10; c++) if (ed::data[1][8 * 23 + c] == stone) cnt++;
    CHECK(cnt == 10);
    CHECK(ed::hist.done.size() == 1);
    ed::act(ed::ACT_UNDO); CHECK(ed::data[1] == base); CHECK(ed::hist.can_redo() && !ed::hist.can_undo());
    ed::act(ed::ACT_REDO); CHECK(ed::data[1][8 * 23 + 5] == stone);
    ed::act(ed::ACT_UNDO); CHECK(ed::data[1] == base);
    int brick = gidOf("brickmaybe"); CHECK(brick > 0);
    for (int i = 0; i < 120; i++) { int cc = i % 23, rr = i / 23; ed::tool = ed::data[1][rr * 23 + cc] == stone ? brick : stone; center(cc, rr, &x, &y); tap(0, x, y); }  // 120 different cells, each really changes = 120 strokes
    CHECK(ed::hist.done.size() == 120);
    int undone = 0; while (ed::hist.can_undo()) { ed::act(ed::ACT_UNDO); undone++; }
    CHECK(undone == 120 && ed::data[1] == base);
    ed::tool = stone; center(2, 2, &x, &y); tap(0, x, y); ed::act(ed::ACT_UNDO); center(3, 2, &x, &y); tap(0, x, y); CHECK(!ed::hist.can_redo());
    ed::act(ed::ACT_UNDO); CHECK(ed::data[1] == base);
    // erase = also undoable and restores all layers at once
    ed::tool = orc; center(6, 6, &x, &y); tap(0, x, y); ed::tool = stone; tap(0, x, y);
    ed::tool = 0; tap(0, x, y); CHECK(ed::data[1][6 * 23 + 6] == 0 && ed::data[2][6 * 23 + 6] == 0);
    ed::act(ed::ACT_UNDO); CHECK(ed::data[1][6 * 23 + 6] == stone && ed::data[2][6 * 23 + 6] == orc);
    while (ed::hist.can_undo()) ed::act(ed::ACT_UNDO);
    CHECK(ed::data[1] == base);
    // the saved file is what is in `data` (undo is reflected)
    ed::tool = stone; center(1, 1, &x, &y); tap(0, x, y); ed::act(ed::ACT_UNDO);

    // 6) pan mode: one finger drags the map and never paints; two fingers pinch + pan in either mode
    ed::fit_view();
    ed::act(ed::ACT_PANPAINT); CHECK(ed::panMode);
    ed::tool = stone; base = ed::data[1];
    edv::View v0 = ed::view;
    ed::touch_begin(1, 1000, 500); ed::touch_move(1, 1050, 530); ed::touch_end(1);
    CHECK(near(ed::view.px - v0.px, 50, 0.5f) && near(ed::view.py - v0.py, 30, 0.5f) && near(ed::view.s, v0.s));
    CHECK(ed::data[1] == base);
    CHECK(near(posOf[ed::mapNode].x, ed::view.px) && near(posOf[ed::mapNode].y, ed::view.py));
    ed::fit_view(); v0 = ed::view;
    ed::act(ed::ACT_PANPAINT); CHECK(!ed::panMode);
    // pinch in paint mode: first finger down paints nothing special? (it starts a stroke on one cell), second finger turns it into a gesture
    ed::touch_begin(1, 1200, 600); ed::touch_begin(2, 1400, 600);
    edv::Pt anchor = edv::to_local(ed::view, 1300, 600);
    ed::touch_move(2, 1600, 600);   // distance 200 -> 400 and centre 1300 -> 1400
    CHECK(near(ed::view.s, v0.s * 2.f, 0.01f) || ed::view.s == ed::zmax);
    edv::Pt after = edv::to_local(ed::view, 1400, 600);
    CHECK(near(after.x, anchor.x, 1.f) || ed::view.s == ed::zmax);
    ed::touch_end(2);   // finger 1 remains: in paint mode it must NOT paint
    std::vector<int> d1 = ed::data[1]; size_t strokes = ed::hist.done.size();
    ed::touch_move(1, 1500, 640); ed::touch_move(1, 1700, 700); ed::touch_end(1);
    CHECK(ed::data[1] == d1 && ed::hist.done.size() == strokes);
    // the 1-finger touch that became a gesture can have painted one cell at its start; undoing leaves a consistent map
    while (ed::hist.can_undo()) ed::act(ed::ACT_UNDO);
    CHECK(ed::data[1] == base);
    // zoom limits
    ed::fit_view();
    for (int i = 0; i < 40; i++) ed::act(ed::ACT_ZIN);
    CHECK(near(ed::view.s, ed::zmax, 0.001f));
    for (int i = 0; i < 80; i++) ed::act(ed::ACT_ZOUT);
    CHECK(near(ed::view.s, ed::zmin, 0.001f));
    // a pinch cannot exceed them either
    ed::touch_begin(1, 1000, 600); ed::touch_begin(2, 1100, 600); ed::touch_move(2, 3000, 600); ed::touch_end(2); ed::touch_end(1);
    CHECK(ed::view.s <= ed::zmax + 0.001f && ed::view.s >= ed::zmin - 0.001f);
    ed::act(ed::ACT_FIT); CHECK(near(ed::view.s, edv::fit_view(ed::vp, 23, 11).s));
    // three fingers do not crash, extra finger ignored
    ed::touch_begin(1, 900, 600); ed::touch_begin(2, 1000, 600); ed::touch_begin(3, 1100, 600); ed::touch_move(3, 1200, 600); ed::touch_end(1); ed::touch_end(3); ed::touch_end(2);
    CHECK(ed::fng.empty());
    ed::act(ed::ACT_FIT);

    // 7) layer visibility + grid
    for (int L = 0; L < 5; L++) CHECK(ed::layerNode[L] && visOf.count(ed::layerNode[L]) && visOf[ed::layerNode[L]]);
    ed::act(ed::ACT_LAY + 1); CHECK(!ed::vis[1] && !visOf[ed::layerNode[1]] && visOf[ed::layerNode[2]]);
    base = ed::data[1]; ed::tool = stone; center(12, 3, &x, &y); tap(0, x, y); CHECK(ed::data[1] == base);   // hidden layer is not editable
    ed::act(ed::ACT_LAY + 1); CHECK(ed::vis[1] && visOf[ed::layerNode[1]]);
    tap(0, x, y); CHECK(ed::data[1][3 * 23 + 12] == stone); ed::act(ed::ACT_UNDO);
    ed::act(ed::ACT_GRID); CHECK(!ed::showGrid && !visOf[ed::gridNode]); ed::act(ed::ACT_GRID); CHECK(ed::showGrid && visOf[ed::gridNode]);
    // visibility survives loading another level
    ed::act(ed::ACT_LAY + 3); ed::number = 1; load_now(); CHECK(!visOf[ed::layerNode[3]]); ed::act(ed::ACT_LAY + 3);

    // 8) failure cases must not crash; reloading must not leak nodes
    size_t aliveBefore = alive.size();
    for (int i = 0; i < 5; i++) { ed::number = 1; load_now(); }
    CHECK(alive.size() == aliveBefore);
    ed::number = 999; load_now();               // not found
    CHECK(ed::loaded && ed::GW == 23);                      // previous level is still there
    ed::number = 21; ed::modeI = 2; load_now();  // quest4/21 (47x11)
    CHECK(ed::loaded && ed::GW == 47); printf("quest4/21: %dx%d defs=%zu view s=%.3f\n", ed::GW, ed::GH, ed::defs.size(), ed::view.s);
    CHECK(ed::view.s < 1.f && ed::view.px >= ed::vp.x0 - 0.01f && ed::view.px + 47 * 64 * ed::view.s <= ed::vp.x1 + 0.01f);
    center(46, 0, &x, &y); ed::tool = stone; tap(0, x, y); CHECK(ed::data[1][46] == stone);   // far corner of a wide map is reachable
    std::string why;
    CHECK(!ed::parse_level("{\"width\":2,\"height\":2,\"layers\":[{\"name\":\"tiles\",\"data\":\"AAAA\"}],\"tilesets\":[]}", why));
    printf("unsupported format message: %s\n", why.c_str());
    CHECK(!ed::parse_level("not json", why));
    ed::toggle(); ed::toggle();

    test_c2();
    test_c3a();

    // 9) text fallback: when labels fail the UI still builds and works
    ed::textOk = true; labelFail = true;
    ed::set_label(ed::ACT_FIT, "FIT"); CHECK(!ed::textOk);   // disabled after the first null
    ed::set_label(ed::ACT_FIT, "FIT");                       // must not crash
    ed::act(ed::ACT_PANPAINT); ed::act(ed::ACT_PANPAINT);
    labelFail = false;

    // 10) crash guard for the first text rendering (O)
    {
        std::string probe = g_filesDir + "text_probe", nt = g_filesDir + "no_text";
        remove(probe.c_str()); remove(nt.c_str());
        ed::textOk = true; ed::probeArmed = false; ed::probeDone = false; ed::open = false;
        ed::toggle();                                                  // first open
        CHECK(file_exists(probe) && ed::probeArmed);
        ed::touch_begin(0, 5.f, 5.f);                                  // a touch after the first frames
        CHECK(!file_exists(probe) && !ed::probeArmed && ed::probeDone);
        ed::toggle();                                                  // close
        ed::toggle(); CHECK(!file_exists(probe)); ed::toggle();        // re-opening never re-arms
        write_file(probe, "1");                                        // simulate: the game died with the marker present
        ed::textOk = true;
        ed::build_ui(f_lc({}, 1, 1), WS.w, WS.h);                      // next start
        CHECK(!ed::textOk && !file_exists(probe) && file_exists(nt));
        remove(nt.c_str());
    }
    printf("created=%d removed=%d alive=%zu errors=%d\n", created, removed, alive.size(), errors);
    printf(errors ? "TESTS FAILED\n" : "ALL TESTS PASSED\n");
    return errors ? 1 : 0;
}
