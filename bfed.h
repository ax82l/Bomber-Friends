// bfed.h - OWNER: C (editor UI). The in-game level editor: view, tools, palette, load/save of level JSON.
// May use only what bfcore.h provides (struct API A, blog, helpers). Engine calls must go through A.* (add new pointers to bfcore.h's struct API
// and resolve them in on_cocos_thread() in bfeditor.cpp - ask O if unsure).
#pragma once
#include "bfcore.h"
#include "bfed_view.h"
#include "bfed_undo.h"

// ======================================================================
//                              THE EDITOR
// ======================================================================
namespace ed {

enum { ACT_CLEAR = 10, ACT_LOAD, ACT_MODE, ACT_SAVE, ACT_RESTORE, ACT_ERASER, ACT_PGUP, ACT_PGDN,
       ACT_PANPAINT = 20, ACT_UNDO, ACT_REDO, ACT_FIT, ACT_ZOUT, ACT_ZIN, ACT_GRID, ACT_LAY = 40 /* 40..44 */, ACT_PAL = 100 };
struct Btn { float x, y, w, h; int id; };
struct Def { int gid; std::string set, sub, base; };

static const char* LN[5] = {"ground", "tiles", "monsters", "extras_and_items", "tags"};
static const char* SEG[10] = {"abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "acdefg", "abc", "abcdefg", "abcdfg"};
static const int MODES[5] = {0, 2, 4, 5, 6};  // 0 = world levels, others = quest folders

static bool open = false;
static void* root = nullptr;
static void* layer = nullptr;
static void* statusNode = nullptr;
static float W = 0, H = 0, P = 0, gap = 0, lx = 20, Lw = 0, rx = 0;

// map container: everything of the level lives under mapNode (moved/scaled as one). Children use LOCAL map units (edv::CELLU per cell).
static void* mapNode = nullptr;
static void* mapBg = nullptr;
static void* gridNode = nullptr;
static void* layerNode[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
static edv::View view;
static edv::Vp vp = {0, 0, 1, 1};
static float zmin = 0.1f, zmax = 4.f;
static bool vis[5] = {true, true, true, true, true};
static bool showGrid = true, panMode = false, textOk = true;
static bool probeArmed = false, probeDone = false;  // crash guard for the first system-font text rendering (added by O)
static edu::Stack hist;
static edu::Stroke stroke;
static std::map<int, void*> indNodes, lblNodes;

// touch state. role: how this finger is used right now
enum { R_PAINT, R_PAN, R_GESTURE, R_IGNORE };
struct Fng { int id; float x, y; int role; };
static std::vector<Fng> fng;
static int lastC = -1, lastR = -1;
static int gid[2] = {-1, -1};
static edv::Pt gC = {0, 0};
static float gD = 0;
static std::vector<Btn> btns, palBtns;
static std::vector<void*> dispNodes, modeNodes, palNodes;

// level state
static J level;
static bool loaded = false;
static int GW = 0, GH = 0;
static std::string rel, origText;
static int layerIdx[5] = {-1, -1, -1, -1, -1};
static std::vector<int> data[5];
static std::vector<void*> cellNodes[5];

// UI state
static int number = 1, modeI = 0, page = 0, tool = -1;
static std::vector<Def> defs;
static std::map<int, int> gidToDef;

static const Color4B C_BG = {18, 20, 28, 255}, C_PANEL = {40, 44, 56, 255}, C_WHITE = {255, 255, 255, 255};

static void* rect(void* parent, float x, float y, float w, float h, Color4B c, int z) {
    void* n = A.lcCreate(c, w, h);
    if (!n) return nullptr;
    Vec2 p = {x, y};
    A.setPos(n, p);
    A.addChild(parent, n, z);
    return n;
}
static void kill(void*& n) { if (n) { A.removeFromParent(n, true); n = nullptr; } }
static void kill_all(std::vector<void*>& v) { for (auto& n : v) kill(n); v.clear(); }

// Text: tries the engine's system-font label; returns nullptr (and the UI falls back to colors/digits) if unavailable.
// To switch text off on the phone without rebuilding: create an empty file <files>/editor/no_text
static void* text(void* parent, const std::string& str, float cx, float cy, float size, int z) {
    if (!textOk || !A.labelCreate || !parent) return nullptr;
    Size zero = {0, 0};
    void* n = A.labelCreate(str, "Arial", size, zero, 1, 1);  // 1 = CENTER, CENTER
    if (!n) { textOk = false; blog("[ED] Label::createWithSystemFont returned null -> text disabled"); return nullptr; }
    Vec2 p = {cx, cy};
    A.setPos(n, p);  // Label does not override setPosition
    A.addChild(parent, n, z);
    return n;
}

static void digit(std::vector<void*>& store, void* parent, int d, float x, float y, float h, Color4B col, int z) {
    float w = h * 0.55f, t = h * 0.14f;
    for (const char* q = SEG[d]; *q; q++) {
        float sx = x, sy = y, sw = w, sh = t;
        switch (*q) {
            case 'a': sy = y + h - t; break;
            case 'g': sy = y + h / 2 - t / 2; break;
            case 'd': break;
            case 'f': sw = t; sh = h / 2; sy = y + h / 2; break;
            case 'b': sw = t; sh = h / 2; sx = x + w - t; sy = y + h / 2; break;
            case 'e': sw = t; sh = h / 2; break;
            case 'c': sw = t; sh = h / 2; sx = x + w - t; break;
        }
        void* n = rect(parent, sx, sy, sw, sh, col, z);
        if (n) store.push_back(n);
    }
}
static void draw_number(std::vector<void*>& store, void* parent, int value, float x, float y, float h, Color4B col, int z) {
    kill_all(store);
    std::string s = std::to_string(value);
    float step = h * 0.55f + h * 0.28f;
    for (size_t i = 0; i < s.size(); i++) digit(store, parent, s[i] - '0', x + i * step, y, h, col, z);
}

static void set_status(Color4B c) {
    kill(statusNode);
    statusNode = rect(layer, rx + P + gap, 20 + P + gap, P, P, c, 12);
}

static void add_btn(float x, float y, float w, float h, Color4B col, int id, int digitVal) {
    rect(layer, x, y, w, h, col, 10);
    if (digitVal >= 0) {
        std::vector<void*> tmp;
        digit(tmp, layer, digitVal, x + w * 0.27f, y + h * 0.18f, h * 0.64f, C_WHITE, 11);
    }
    btns.push_back({x, y, w, h, id});
}

// small status strip (or full overlay) on a button; replaces the previous one
static void set_ind(int id, Color4B c, bool full = false) {
    auto it = indNodes.find(id);
    if (it != indNodes.end()) kill(it->second);
    for (auto& b : btns) if (b.id == id) {
        indNodes[id] = full ? rect(layer, b.x, b.y, b.w, b.h, c, 11) : rect(layer, b.x + b.w * 0.15f, b.y + 6, b.w * 0.7f, 10, c, 11);
        return;
    }
}
static void set_label(int id, const std::string& str) {
    auto it = lblNodes.find(id);
    if (it != lblNodes.end()) kill(it->second);
    lblNodes.erase(id);
    for (auto& b : btns) if (b.id == id) { void* n = text(layer, str, b.x + b.w / 2, b.y + b.h * 0.58f, 34, 12); if (n) lblNodes[id] = n; return; }
}
static const Color4B C_ON = {40, 200, 70, 255}, C_OFF = {200, 50, 50, 255}, C_DIM = {80, 84, 96, 255};
static void update_hist_ui() {
    set_ind(ACT_UNDO, hist.can_undo() ? C_ON : C_DIM);
    set_ind(ACT_REDO, hist.can_redo() ? C_ON : C_DIM);
}
static void update_mode_ui() {
    set_ind(ACT_PANPAINT, panMode ? Color4B{40, 110, 255, 255} : Color4B{255, 140, 0, 255}, true);
    set_label(ACT_PANPAINT, panMode ? "PAN" : "PAINT");
}

// ---- tile visuals (sprite from the game's own textures if possible, colored square otherwise) ----
static int texMode = -1;  // learned once: 0 = sprite frame, 1 = image file, 2 = none
static void* try_sprite(const Def& d) {
    if (A.sfcInst && A.frameByName && A.spriteCreateFrame) {
        void* sfc = A.sfcInst();
        if (sfc) {
            const std::string names[2] = {d.base + ".png", d.base};
            for (int i = 0; i < 2; i++)
                if (A.frameByName(sfc, names[i])) { if (texMode < 0) { texMode = 0; blog("[ED] tile textures come from sprite frames (%s)", names[i].c_str()); } return A.spriteCreateFrame(names[i]); }
        }
    }
    if (A.spriteCreate && A.fuInst && A.fuIsExist) {
        void* fu = A.fuInst();
        std::vector<std::string> cands;
        if (d.set == "monsters") cands.push_back("monsters/ikonit/" + d.base + ".png");
        cands.push_back("images/" + d.sub + d.base + ".png");
        cands.push_back(d.sub + d.base + ".png");
        cands.push_back(d.base + ".png");
        for (auto& p : cands)
            if (A.fuIsExist(fu, p)) {
                if (texMode < 0) { texMode = 1; }
                static int logged = 0;
                if (logged++ < 8) blog("[ED] texture found: %s", p.c_str());
                return A.spriteCreate(p);
            }
    }
    return nullptr;
}
static Color4B color_for(const std::string& s) {
    unsigned h = 2166136261u;
    for (char c : s) { h ^= (unsigned char)c; h *= 16777619u; }
    return {(uint8_t)(70 + (h & 0x7F)), (uint8_t)(70 + ((h >> 8) & 0x7F)), (uint8_t)(70 + ((h >> 16) & 0x7F)), 255};
}
static void* make_tile(void* parent, const Def* d, float size, float cx, float cy, int z) {
    if (!parent) return nullptr;
    if (d) {
        void* sp = try_sprite(*d);
        if (sp) {
            float cw = size, ch = size;
            if (A.getContentSize) { const Size& cs = A.getContentSize(sp); cw = cs.w; ch = cs.h; }
            float m = std::max(cw, ch);
            // a Sprite overrides these setters: call the Sprite:: versions (fallback: Node::)
            SetScale ss = A.spSetScale ? A.spSetScale : A.setScale;
            SetPos sposf = A.spSetPos ? A.spSetPos : A.setPos;
            if (m > 1.f && ss) ss(sp, size / m);
            Vec2 p = {cx, cy};
            sposf(sp, p);
            A.addChild(parent, sp, z);
            return sp;
        }
    }
    return rect(parent, cx - size / 2, cy - size / 2, size, size, d ? color_for(d->set + d->base) : C_PANEL, z);
}

static const Def* def_for(int gid) {
    auto it = gidToDef.find(gid);
    return it == gidToDef.end() ? nullptr : &defs[it->second];
}
static int layer_for_set(const std::string& s) {
    if (s == "floor") return 0;
    if (s == "monsters") return 2;
    if (s == "powerups") return 3;
    if (s == "tags") return 4;
    return 1;
}

// ---- map container, view ----
static void compute_vp() { vp = {lx + Lw + P * 0.4f, 20, rx - P * 0.4f, H - 20}; }
static bool in_vp(float x, float y) { return x >= vp.x0 && x <= vp.x1 && y >= vp.y0 && y <= vp.y1; }
static void apply_view() {
    if (!mapNode) return;
    Vec2 p = {view.px, view.py};
    A.setPos(mapNode, p);  // LayerColor: Node:: setters are right
    if (A.setScale) A.setScale(mapNode, view.s);
}
static void fit_view() {
    view = edv::fit_view(vp, GW, GH);
    apply_view();
}
static void zoom_center(float factor) {
    edv::Pt c = {(vp.x0 + vp.x1) / 2, (vp.y0 + vp.y1) / 2};
    view = edv::pinch(view, c, 1.f, c, factor, zmin, zmax);
    edv::clamp_pan(view, vp, GW, GH);
    apply_view();
}
static void refresh_cell(int L, int idx) {
    kill(cellNodes[L][idx]);
    int g = data[L][idx];
    if (!g || !layerNode[L]) return;
    int c = idx % GW, r = idx / GW;
    float cx = c * edv::CELLU + edv::CELLU / 2, cy = (GH - 1 - r) * edv::CELLU + edv::CELLU / 2;
    cellNodes[L][idx] = make_tile(layerNode[L], def_for(g), edv::CELLU * 0.95f, cx, cy, 1);
}
// drops the whole map container (the engine releases every child with it)
static void destroy_map() {
    kill(mapNode);
    mapBg = gridNode = nullptr;
    for (int L = 0; L < 5; L++) { layerNode[L] = nullptr; cellNodes[L].clear(); }
}
static void build_map() {
    destroy_map();
    Color4B clear = {0, 0, 0, 0};
    mapNode = A.lcCreate(clear, 1.f, 1.f);
    if (!mapNode) return;
    A.addChild(layer, mapNode, 2);
    mapBg = rect(mapNode, 0, 0, GW * edv::CELLU, GH * edv::CELLU, {44, 48, 60, 255}, 0);
    for (int L = 0; L < 5; L++) {
        layerNode[L] = A.lcCreate(clear, 1.f, 1.f);
        if (layerNode[L]) { A.addChild(mapNode, layerNode[L], 1 + L); A.setVisible(layerNode[L], vis[L]); }
        cellNodes[L].assign((size_t)GW * GH, nullptr);
    }
    gridNode = A.lcCreate(clear, 1.f, 1.f);
    if (gridNode) {
        A.addChild(mapNode, gridNode, 8);
        Color4B lc = {0, 0, 0, 110};
        for (int i = 0; i <= GW; i++) rect(gridNode, i * edv::CELLU - 1, 0, 2, GH * edv::CELLU, lc, 0);
        for (int j = 0; j <= GH; j++) rect(gridNode, 0, j * edv::CELLU - 1, GW * edv::CELLU, 2, lc, 0);
        A.setVisible(gridNode, showGrid);
    }
    for (int L = 0; L < 5; L++) for (int i = 0; i < GW * GH; i++) if (data[L][i]) refresh_cell(L, i);
    float f = edv::fit_scale(vp, GW, GH);
    edv::limits(f, zmin, zmax);
    fit_view();
}

// ---- palette ----
static void build_palette() {
    kill_all(palNodes);
    palBtns.clear();
    const int perPage = 12;
    int pages = (int)((defs.size() + perPage - 1) / perPage);
    if (pages < 1) pages = 1;
    if (page >= pages) page = pages - 1;
    if (page < 0) page = 0;
    for (int k = 0; k < perPage; k++) {
        size_t di = (size_t)page * perPage + k;
        if (di >= defs.size()) break;
        float x = rx + (k % 2) * (P + gap), y = H - P * 1.3f - (k / 2) * (P + gap);
        if (defs[di].gid == tool) { void* s = rect(layer, x - 4, y - 4, P + 8, P + 8, {255, 220, 0, 255}, 9); if (s) palNodes.push_back(s); }
        void* bg = rect(layer, x, y, P, P, {58, 62, 76, 255}, 10);
        if (bg) palNodes.push_back(bg);
        void* t = make_tile(layer, &defs[di], P * 0.86f, x + P / 2, y + P / 2, 11);
        if (t) palNodes.push_back(t);
        palBtns.push_back({x, y, P, P, ACT_PAL + (int)di});
    }
}

// ---- level loading / saving ----
static std::vector<std::string> candidates() {
    std::string s = std::to_string(number) + ".json";
    int mode = MODES[modeI];
    if (mode == 0)
        return {"mapfilesworld1/test1/" + s, "mapfilesworld2/test1/" + s, "mapfilesworld2/" + s, "mapfilesworld3/" + s,
                "mapfilesworld4/" + s, "mapfilesworld5/" + s, "mapfilesworld7/" + s, "mapfilesbonuslevels/" + s};
    return {"mapfilesquest" + std::to_string(mode) + "/" + s};
}
static void parse_image(const std::string& im, std::string& sub, std::string& base) {
    size_t p = im.find("images/");
    std::string rest = p == std::string::npos ? im.substr(im.find_last_of('/') == std::string::npos ? 0 : im.find_last_of('/') + 1) : im.substr(p + 7);
    size_t sl = rest.find_last_of('/');
    sub = sl == std::string::npos ? "" : rest.substr(0, sl + 1);
    base = sl == std::string::npos ? rest : rest.substr(sl + 1);
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos) base = base.substr(0, dot);
}
static bool parse_level(const std::string& text, std::string& why) {
    J d; std::string err;
    if (!bfjson::parse(text, d, err)) { why = "bad JSON: " + err; return false; }
    J* jw = d.find("width"); J* jh = d.find("height"); J* jl = d.find("layers"); J* jt = d.find("tilesets");
    if (!jw || !jh || !jl || jl->t != J::Arr || !jt || jt->t != J::Arr) { why = "not a Tiled map"; return false; }
    int w = jw->inum(), h = jh->inum();
    if (w < 1 || h < 1 || w > 80 || h > 80) { why = "odd map size"; return false; }
    int idx[5] = {-1, -1, -1, -1, -1};
    std::vector<int> dat[5];
    for (int i = 0; i < 5; i++) dat[i].assign((size_t)w * h, 0);
    for (size_t k = 0; k < jl->a.size(); k++) {
        J& L = jl->a[k];
        J* nm = L.find("name"); J* dt = L.find("data");
        if (!nm || !dt) continue;
        for (int i = 0; i < 5; i++) if (nm->s == LN[i]) {
            if (dt->t == J::Arr && dt->a.size() == (size_t)w * h) {
                idx[i] = (int)k;
                for (size_t q = 0; q < dt->a.size(); q++) dat[i][q] = dt->a[q].inum();
            } else { why = std::string("layer '") + LN[i] + "' uses an unsupported data format"; return false; }
        }
    }
    if (idx[1] < 0) { why = "no 'tiles' layer"; return false; }
    std::vector<Def> nd;
    for (J& ts : jt->a) {
        J* fg = ts.find("firstgid"); J* nm = ts.find("name"); J* tl = ts.find("tiles");
        if (!fg || !nm || !tl) continue;
        auto add = [&](int id, const J& t) {
            const J* im = t.find("image");
            if (!im || im->t != J::Str) return;
            Def df; df.gid = fg->inum() + id; df.set = nm->s;
            parse_image(im->s, df.sub, df.base);
            nd.push_back(df);
        };
        if (tl->t == J::Arr) { for (J& t : tl->a) { J* id = t.find("id"); if (id) add(id->inum(), t); } }
        else if (tl->t == J::Obj) { for (size_t i = 0; i < tl->keys.size(); i++) add(atoi(tl->keys[i].c_str()), tl->vals[i]); }
    }
    destroy_map();
    level = std::move(d); GW = w; GH = h;
    for (int i = 0; i < 5; i++) { layerIdx[i] = idx[i]; data[i] = std::move(dat[i]); }
    defs = std::move(nd);
    gidToDef.clear();
    for (size_t i = 0; i < defs.size(); i++) gidToDef[defs[i].gid] = (int)i;
    return true;
}
static bool load_level() {
    if (!A.fuInst || !A.fuGetString || !A.fuIsExist) { blog("[ED] file API missing"); set_status({220, 40, 40, 255}); return false; }
    void* fu = A.fuInst();
    std::string found;
    for (auto& c : candidates()) if (A.fuIsExist(fu, c)) { found = c; break; }
    if (found.empty()) { blog("[ED] level %d not found (mode %d)", number, MODES[modeI]); set_status({220, 40, 40, 255}); return false; }
    std::string text = A.fuGetString(fu, found);
    bool hasOverride = file_exists(g_filesDir + found);
    std::string why;
    if (!parse_level(text, why)) { blog("[ED] %s: %s", found.c_str(), why.c_str()); set_status({220, 40, 40, 255}); return false; }
    rel = found;
    origText = hasOverride ? std::string() : text;
    loaded = true;
    compute_vp();
    hist.clear(); stroke.clear(); fng.clear();
    build_map();
    update_hist_ui();
    tool = -1;
    page = 0;
    build_palette();
    set_status({60, 120, 255, 255});
    blog("[ED] loaded %s (%dx%d, %zu tile types, %s)", rel.c_str(), GW, GH, defs.size(), hasOverride ? "from our saved copy" : "original");
    return true;
}
static bool save_level() {
    if (!loaded) { set_status({220, 40, 40, 255}); return false; }
    J* jl = level.find("layers");
    for (int i = 0; i < 5; i++) {
        if (layerIdx[i] < 0) continue;
        J* dt = jl->a[layerIdx[i]].find("data");
        for (size_t q = 0; q < data[i].size(); q++) dt->a[q].setInt(data[i][q]);
    }
    std::string out;
    bfjson::dump(level, out);
    if (!origText.empty()) {
        std::string bp = g_filesDir + "backup/" + rel;
        if (!file_exists(bp)) { write_file(bp, origText); blog("[ED] backup written: %s", bp.c_str()); }
    }
    bool ok = write_file(g_filesDir + rel, out);
    if (A.fuInst && A.fuPurge) A.fuPurge(A.fuInst());
    blog("[ED] save %s -> %s (%zu bytes)", rel.c_str(), ok ? "OK" : "FAILED", out.size());
    set_status(ok ? Color4B{40, 200, 70, 255} : Color4B{220, 40, 40, 255});
    return ok;
}
static void restore_level() {
    if (!loaded) { set_status({220, 40, 40, 255}); return; }
    std::string p = g_filesDir + rel;
    bool had = file_exists(p);
    if (had) remove(p.c_str());
    if (A.fuInst && A.fuPurge) A.fuPurge(A.fuInst());
    blog("[ED] restore %s (our copy %s)", rel.c_str(), had ? "deleted" : "did not exist");
    load_level();
    set_status({255, 150, 0, 255});
}

// ---- touch handling ----
static bool hit(const Btn& b, float x, float y) { return x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h; }
static void refresh_display() {
    draw_number(dispNodes, layer, number, lx + P * 0.15f, H - P * 1.25f + P * 0.12f, P * 0.76f, C_WHITE, 12);
    draw_number(modeNodes, layer, MODES[modeI], lx + P * 0.27f, H - P * 2.5f + P * 0.18f, P * 0.64f, C_WHITE, 12);
}
// ---- editing (every change goes through here so undo/redo sees it) ----
static void set_cell(int L, int idx, int v) {
    data[L][idx] = v;
    refresh_cell(L, idx);
}
static void rec_set(int L, int idx, int v) {
    if (data[L][idx] == v) return;
    stroke.push_back({L, idx, data[L][idx], v});
    set_cell(L, idx, v);
}
static void end_stroke() {
    hist.push(std::move(stroke));
    stroke.clear();
    update_hist_ui();
}
static void do_undo() {
    end_stroke();
    edu::Stroke s;
    if (!hist.undo(s)) return;
    for (size_t i = s.size(); i-- > 0;) set_cell(s[i].layer, s[i].idx, s[i].before);
    update_hist_ui();
}
static void do_redo() {
    end_stroke();
    edu::Stroke s;
    if (!hist.redo(s)) return;
    for (auto& c : s) set_cell(c.layer, c.idx, c.after);
    update_hist_ui();
}
static void paint_cell(int c, int r) {
    if (tool < 0 || !loaded) return;
    int idx = r * GW + c;
    if (tool == 0) {  // eraser: tiles / monsters / items / tags (never the floor), only on visible layers
        for (int L = 1; L < 5; L++) if (vis[L] && data[L][idx]) rec_set(L, idx, 0);
        return;
    }
    const Def* d = def_for(tool);
    if (!d) return;
    int L = layer_for_set(d->set);
    if (layerIdx[L] < 0 || !vis[L]) return;  // hidden layers are not editable
    rec_set(L, idx, tool);
}
// paint at a screen point; interpolates from the previous point of the same stroke so quick drags leave no gaps
static void paint_point(float x, float y) {
    if (tool < 0 || !loaded) return;
    int c, r;
    if (!in_vp(x, y) || !edv::cell_at(view, GW, GH, x, y, c, r)) { lastC = -1; return; }
    if (lastC >= 0 && (lastC != c || lastR != r)) {
        std::vector<std::pair<int, int>> cells;
        edv::line_cells(lastC, lastR, c, r, cells);
        for (auto& q : cells) paint_cell(q.first, q.second);
    } else paint_cell(c, r);
    lastC = c; lastR = r;
}

static void act(int id) {
    if (id >= ACT_PAL) {
        size_t di = (size_t)(id - ACT_PAL);
        if (di < defs.size()) { tool = defs[di].gid; build_palette(); }
        return;
    }
    if (id >= ACT_LAY && id < ACT_LAY + 5) {
        int L = id - ACT_LAY;
        vis[L] = !vis[L];
        if (layerNode[L]) A.setVisible(layerNode[L], vis[L]);
        set_ind(id, vis[L] ? C_ON : C_OFF);
        return;
    }
    switch (id) {
        case ACT_CLEAR: number = 0; refresh_display(); break;
        case ACT_MODE: modeI = (modeI + 1) % 5; refresh_display(); break;
        case ACT_LOAD: load_level(); break;
        case ACT_SAVE: save_level(); break;
        case ACT_RESTORE: restore_level(); break;
        case ACT_ERASER: tool = 0; build_palette(); break;
        case ACT_PGUP: page--; build_palette(); break;
        case ACT_PGDN: page++; build_palette(); break;
        case ACT_PANPAINT: panMode = !panMode; update_mode_ui(); break;
        case ACT_UNDO: if (loaded) do_undo(); break;
        case ACT_REDO: if (loaded) do_redo(); break;
        case ACT_FIT: if (loaded) fit_view(); break;
        case ACT_ZIN: if (loaded) zoom_center(1.25f); break;
        case ACT_ZOUT: if (loaded) zoom_center(0.8f); break;
        case ACT_GRID:
            showGrid = !showGrid;
            if (gridNode) A.setVisible(gridNode, showGrid);
            set_ind(ACT_GRID, showGrid ? C_ON : C_OFF);
            break;
        default:
            if (id >= 0 && id <= 9) { if (number < 10000) number = number * 10 + id; refresh_display(); }
    }
}

// ---- touch: 1 finger = paint or pan (button), 2 fingers = pinch-zoom + pan at any time ----
static Fng* find_fng(int id) { for (auto& f : fng) if (f.id == id) return &f; return nullptr; }
static void gesture_update(bool start) {
    Fng* a = find_fng(gid[0]); Fng* b = find_fng(gid[1]);
    if (!a || !b) return;
    edv::Pt c = {(a->x + b->x) / 2, (a->y + b->y) / 2};
    float d = std::sqrt((a->x - b->x) * (a->x - b->x) + (a->y - b->y) * (a->y - b->y));
    if (!start) {
        view = edv::pinch(view, gC, gD, c, d, zmin, zmax);
        edv::clamp_pan(view, vp, GW, GH);
        apply_view();
    }
    gC = c; gD = d;
}
static void touch_begin(int id, float x, float y) {
    if (probeArmed) {
        remove((g_filesDir + "text_probe").c_str());
        probeArmed = false; probeDone = true;
        blog("[ED] text rendering survived the first frames");
    }
    for (auto& b : btns) if (hit(b, x, y)) { act(b.id); return; }
    for (auto& b : palBtns) if (hit(b, x, y)) { act(b.id); return; }
    if (!loaded || !in_vp(x, y) || find_fng(id)) return;
    if (fng.empty()) {
        fng.push_back({id, x, y, panMode ? R_PAN : R_PAINT});
        if (!panMode) { stroke.clear(); lastC = lastR = -1; paint_point(x, y); }
    } else if (fng.size() == 1) {
        end_stroke();  // a second finger finishes any paint stroke; from now on it is a gesture
        fng[0].role = R_GESTURE;
        fng.push_back({id, x, y, R_GESTURE});
        gid[0] = fng[0].id; gid[1] = id;
        gesture_update(true);
    } else fng.push_back({id, x, y, R_IGNORE});
}
static void touch_move(int id, float x, float y) {
    Fng* f = find_fng(id);
    if (!f) return;
    float ox = f->x, oy = f->y;
    f->x = x; f->y = y;
    if (f->role == R_PAN) {
        view.px += x - ox; view.py += y - oy;
        edv::clamp_pan(view, vp, GW, GH);
        apply_view();
    } else if (f->role == R_PAINT) paint_point(x, y);
    else if (f->role == R_GESTURE) gesture_update(false);
}
static void touch_end(int id) {
    Fng* f = find_fng(id);
    if (!f) return;
    int role = f->role;
    if (role == R_PAINT) { end_stroke(); lastC = lastR = -1; }
    fng.erase(fng.begin() + (f - fng.data()));
    if (role == R_GESTURE) {
        // the other gesture finger stays down: it pans in pan mode, otherwise it is ignored (it must not start painting)
        int other = id == gid[0] ? gid[1] : gid[0];
        if (Fng* o = find_fng(other)) o->role = panMode ? R_PAN : R_IGNORE;
        gid[0] = gid[1] = -1;
    }
}

static void toggle() {
    open = !open;
    if (open && textOk && A.labelCreate && !probeArmed && !probeDone) {
        // labels are only rendered once the editor is visible: leave a marker; it is removed at the first touch after opening
        write_file(g_filesDir + "text_probe", "1");
        probeArmed = true;
    }
    if (A.setVisible && layer) A.setVisible(layer, open);
    blog("[ED] editor %s", open ? "opened" : "closed");
}

static void build_ui(void* rootNode, float w, float h) {
    root = rootNode; W = w; H = h;
    P = H * 0.085f; gap = P * 0.12f; Lw = 3 * P + 2 * gap; rx = W - (2 * P + gap) - 20;
    textOk = !file_exists(g_filesDir + "no_text");
    if (textOk && A.labelCreate && file_exists(g_filesDir + "text_probe")) {
        // the previous run died before its first text finished rendering -> never try again automatically
        textOk = false;
        remove((g_filesDir + "text_probe").c_str());
        write_file(g_filesDir + "no_text", "auto-disabled: the previous run crashed while rendering text");
        blog("[ED] TEXT AUTO-DISABLED (previous run crashed on first text). Delete 'no_text' in the editor folder to try again.");
    }
    if (!textOk) blog("[ED] text disabled (no_text file present)");
    layer = rect(root, 0, 0, W, H, C_BG, 5);
    A.setVisible(layer, false);
    compute_vp();
    // opaque side panels: the (zoomed) map is hidden under them, so it only shows in the middle
    rect(layer, 0, 0, lx + Lw + P * 0.2f, H, {28, 31, 42, 255}, 4);
    rect(layer, rx - P * 0.2f, 0, W - (rx - P * 0.2f), H, {28, 31, 42, 255}, 4);
    // number display + mode button
    rect(layer, lx, H - P * 1.25f, Lw, P, C_PANEL, 6);
    add_btn(lx, H - P * 2.5f, P, P, {120, 60, 200, 255}, ACT_MODE, -1);
    // pad
    float top = H - P * 3.7f;
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) add_btn(lx + c * (P + gap), top - r * (P + gap), P, P, {70, 76, 94, 255}, r * 3 + c + 1, r * 3 + c + 1);
    float by = top - 3 * (P + gap);
    add_btn(lx, by, P, P, {160, 50, 50, 255}, ACT_CLEAR, -1);
    add_btn(lx + (P + gap), by, P, P, {70, 76, 94, 255}, 0, 0);
    add_btn(lx + 2 * (P + gap), by, P, P, {40, 110, 255, 255}, ACT_LOAD, -1);
    // view / history / layers: 4 rows x 3 columns under the number pad
    {
        struct T { int id; Color4B col; const char* lbl; };
        const T tb[12] = {
            {ACT_PANPAINT, {90, 90, 110, 255}, "PAINT"}, {ACT_UNDO, {70, 76, 94, 255}, "UNDO"}, {ACT_REDO, {70, 76, 94, 255}, "REDO"},
            {ACT_FIT, {0, 120, 160, 255}, "FIT"}, {ACT_ZOUT, {70, 76, 94, 255}, "ZOOM-"}, {ACT_ZIN, {70, 76, 94, 255}, "ZOOM+"},
            {ACT_LAY + 0, {70, 76, 94, 255}, "GND"}, {ACT_LAY + 1, {70, 76, 94, 255}, "TILE"}, {ACT_LAY + 2, {70, 76, 94, 255}, "MON"},
            {ACT_LAY + 3, {70, 76, 94, 255}, "ITEM"}, {ACT_LAY + 4, {70, 76, 94, 255}, "TAG"}, {ACT_GRID, {70, 76, 94, 255}, "GRID"}};
        for (int k = 0; k < 12; k++) add_btn(lx + (k % 3) * (P + gap), by - (1 + k / 3) * (P + gap), P, P, tb[k].col, tb[k].id, -1);
        for (int k = 0; k < 12; k++) if (tb[k].id != ACT_PANPAINT) set_label(tb[k].id, tb[k].lbl);
        for (int L = 0; L < 5; L++) set_ind(ACT_LAY + L, C_ON);
        set_ind(ACT_GRID, C_ON);
        update_mode_ui();
        update_hist_ui();
    }
    // right-bottom tools: eraser, save / restore, (status)
    add_btn(rx, 20, P, P, {235, 235, 235, 255}, ACT_ERASER, -1);
    { void* bar = rect(layer, rx + P * 0.15f, 20 + P * 0.42f, P * 0.7f, P * 0.16f, {220, 30, 30, 255}, 11); (void)bar; }
    add_btn(rx + P + gap, 20, P, P, {40, 190, 70, 255}, ACT_SAVE, -1);
    add_btn(rx, 20 + P + gap, P, P, {255, 150, 0, 255}, ACT_RESTORE, -1);
    // page buttons
    float py = 20 + 2 * (P + gap) + gap;
    add_btn(rx, py, P * 0.9f, P * 0.9f, {0, 190, 230, 255}, ACT_PGUP, -1);
    add_btn(rx + P + gap, py, P * 0.9f, P * 0.9f, {0, 120, 160, 255}, ACT_PGDN, -1);
    {   // the red open/close button lives in the free gap between the palette and the page buttons (also free of the game's HUD)
        float palBottom = H - P * 1.3f - 5 * (P + gap), pageTop = py + P * 0.9f;
        g_toggle = {rx, (palBottom + pageTop) / 2 - 45.f, 90.f, 90.f};
    }
    set_status({70, 70, 70, 255});
    refresh_display();
}

}  // namespace ed
