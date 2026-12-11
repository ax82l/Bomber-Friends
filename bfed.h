// bfed.h - OWNER: C (editor UI). The in-game level editor: view, tools, palette, load/save of level JSON.
// May use only what bfcore.h provides (struct API A, blog, helpers). Engine calls must go through A.* (add new pointers to bfcore.h's struct API
// and resolve them in on_cocos_thread() in bfeditor.cpp - ask O if unsure).
#pragma once
#include "bfcore.h"
#include "bfed_view.h"
#include "bfed_undo.h"
#include "bfed_tex.h"
#include "bfed_levels.h"
#include "bfed_txtlevel.h"
#include "bfed_extras.h"
#include "bfed_livemap.h"
#include <chrono>

// ======================================================================
//                              THE EDITOR
// ======================================================================
namespace ed {

enum { ACT_CLEAR = 10, ACT_LOAD, ACT_MODE, ACT_SAVE, ACT_RESTORE, ACT_ERASER, ACT_PGUP, ACT_PGDN,
       ACT_PANPAINT = 20, ACT_UNDO, ACT_REDO, ACT_FIT, ACT_ZOUT, ACT_ZIN, ACT_GRID, ACT_THEME, ACT_PICK, ACT_RECT, ACT_FILL, ACT_PALMODE, ACT_LAY = 40 /* 40..44 */, ACT_TAB = 50 /* 50..55 */, ACT_PAL = 100, ACT_EX = 20100 /* + index into `extras` */ };
struct Btn { float x, y, w, h; int id; };
struct Def { int gid; std::string set, sub, base; float dw = 0, dh = 0; };  // dw/dh = dev size (imagewidth/imageheight of the level's tileset)

static const char* LN[5] = {"ground", "tiles", "monsters", "extras_and_items", "tags"};
static const char* SEG[10] = {"abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "acdefg", "abc", "abcdefg", "abcdfg"};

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
enum { R_PAINT, R_PAN, R_GESTURE, R_IGNORE, R_RECT };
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
static int number = 1, famI = 0, page = 0, tool = -1;   // famI = level group (edl::FAM index)
static int tab = 0;               // palette tab: 0 blocks, 1 floor, 2 monsters, 3 items, 4 tags, 5 extra
static int tmode = 0;             // tool mode: 0 paint, 1 pick (eyedropper), 2 rectangle fill, 3 bucket fill
static float rxp = 0;             // left edge of the right panel (the tab column)
static const char* TAB_SET[6] = {"bomber", "floor", "monsters", "powerups", "tags", "extra"};   // tab 5 = EXTRA: elements that level files do not define (bfed_extras.h)
static const char* TAB_LBL[6] = {"BLOCK", "FLOOR", "MON", "ITEM", "TAG", "EXTRA"};
static std::vector<int> palList;  // indices into `defs` shown in the current tab
static bool palWorld = false;     // palette filter, kept only for old code: the palette is ALWAYS complete (every tile, same order in every world); the WORLD filter is gone
static std::vector<edxr::Extra> extras;   // EXTRA catalog (extras_catalog.json)
static edxr::Status exStatus;             // which extras the human marked OK (works) / BAD (does not work); the rest is NEW
static int exFilter = 0;                  // EXTRA tab view: 0 new (all kinds), 1 new blocks, 2 new monsters, 3 new items, 4 bad
static const char* EXF_LBL[5] = {"NEW", "BLK", "MON", "ITM", "BAD"};
static const int EX_BASE = 1000000;       // palList entries >= EX_BASE are indexes into `extras`; ACT_EX + i is their button id
static const int PSEUDO = 900000;         // tool == PSEUDO + i : extra i is selected but NOT yet added to the level (it is added when first painted)
// ---- LIVE view (the game's own scene shows the level; hooks are set by bfeditor.cpp, null in the host tests) ----
struct LiveHooks {
    bool (*active)() = nullptr;                                   // is a frozen game scene available?
    void (*start)(int level) = nullptr;                           // start campaign level `level` frozen (asynchronous: the scene calls live_ready() when it is frozen)
    void (*cell)(int c, int r, int state, int item) = nullptr;    // write one cell of the live model (state / item < 0 = leave as is)
    bool (*touch)(float x, float y, int& c, int& r) = nullptr;    // the game's own screen -> tile conversion
    void (*fit)(float l, float b, float r, float t) = nullptr;    // fit the whole grid into that screen rectangle
    void (*hud)(bool hide) = nullptr;                             // hide / show the game's HUD
    void (*pan)(float dx, float dy) = nullptr;                    // move the live camera by a screen delta
    void (*zoom)(float cx, float cy, float factor) = nullptr;     // zoom the live camera around a screen point
    void (*monster)(int c, int r, const char* name) = nullptr;    // make the live cell hold exactly this monster ("" = none)
    void (*tag)(int c, int r, int tag) = nullptr;                 // link tag of the live cell (-1 = none)
    bool (*play)(bool playing) = nullptr;                         // editor closed -> unfreeze and let the human PLAY the level; opened -> freeze again. false = the live scene is gone
};
static LiveHooks LH;
static bool liveOn = false;               // the live scene replaces our own drawing of the grid
static std::set<int> liveEdited;          // cells edited since the level was loaded (only these are pushed: the game resolves e.g. brickmaybe by itself)
static void* vpBg = nullptr;              // opaque backdrop of the viewport, hidden while the live scene shows through
static std::string liveWarned;            // names already reported as "no live preview"
static std::set<int> levelGids;   // every tile id present in the open level (always shown)
static bool brOpen = false;       // level-group browser
static int brPage = 0;
static std::vector<Btn> brBtns;
static std::vector<void*> brNodes;
static int rcC0 = -1, rcR0 = -1, rcC1 = -1, rcR1 = -1;   // rectangle tool: start and current cell
static void* rectNode = nullptr;  // rectangle preview (child of the map container)
static bool isTxt = false;        // the open level is a ".txt" character-grid level (World 6 / Quest 1); it is edited as the "tiles" layer and written back as text
static edx::TxtLevel txtLv;
static const Def* def_for(int gid);
static void build_palette();
static void update_info();
static void close_browser();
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
static void set_label(int id, const std::string& str) {   // longer words get a smaller font so they stay inside the button
    auto it = lblNodes.find(id);
    if (it != lblNodes.end()) kill(it->second);
    lblNodes.erase(id);
    for (auto& b : btns) if (b.id == id) { void* n = text(layer, str, b.x + b.w / 2, b.y + b.h * 0.58f, str.size() <= 4 ? 34.f : (str.size() == 5 ? 29.f : 26.f), 12); if (n) lblNodes[id] = n; return; }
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

// ---- texture map + tile visuals ----
// Pictures come ONLY from texture_map.json (B's map). Rule R1: every tile is drawn at its dev size, bottom-left corner on the cell's bottom-left corner.
// Anything without a (resolvable, existing) texture becomes a coloured marker with a 2-letter label.
static edt::TexMap tex;
static int themeI = 0;
static std::string curThemeId;
static std::map<std::string, char> fileCache;   // path -> exists? (asked once per path per session)
static void* bgNode = nullptr;
static std::string texInfo;   // one line about the texture map, shown in the message line
static int texKind = 2;       // 1 ok, 2 none, 3 broken
static int labelBudget = 0;                     // max marker labels per map build (each label is a texture)
static std::vector<void*> themeNodes;
static void* infoPlate = nullptr;
static void* infoText = nullptr;

static std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
static const edt::Theme* cur_theme() { return (themeI >= 0 && themeI < (int)tex.themes.size()) ? &tex.themes[(size_t)themeI] : nullptr; }
// priority: <files>/editor/texture_map.json (the human can swap it without rebuilding), then the APK's texture_map.json, else none.
// A source that is missing or unusable (bad JSON) is skipped and the next one is tried.
static void load_texture_map() {
    tex = edt::TexMap();
    texInfo = "texture_map.json: none found - tiles are coloured squares"; texKind = 2;
    std::vector<std::pair<std::string, std::string>> srcs;   // name, text
    std::string p = g_filesDir + "texture_map.json";
    if (file_exists(p)) srcs.push_back({"files/editor", slurp(p)});
    if (A.fuInst && A.fuIsExist && A.fuGetString) {
        void* fu = A.fuInst();
        if (fu && A.fuIsExist(fu, "texture_map.json")) srcs.push_back({"apk", A.fuGetString(fu, "texture_map.json")});
    }
    for (auto& sr : srcs) {
        std::string err;
        edt::TexMap m;
        if (sr.second.empty() || !edt::parse(sr.second, m, err)) {
            blog("[ED] texture_map.json (%s) unusable: %s", sr.first.c_str(), sr.second.empty() ? "empty" : err.c_str());
            texInfo = "texture_map.json (" + sr.first + ") " + (sr.second.empty() ? "is empty or unreadable" : "is broken") + " - see log"; texKind = 3;
            continue;
        }
        tex = std::move(m);
        themeI = 0;
        for (size_t i = 0; i < tex.themes.size(); i++) if (tex.themes[i].id == curThemeId) themeI = (int)i;
        if (!tex.themes.empty()) curThemeId = tex.themes[(size_t)themeI].id;
        blog("[ED] texture_map.json from %s: %zu tiles, %zu themes", sr.first.c_str(), tex.e.size(), tex.themes.size());
        texInfo = "texture_map.json: " + std::to_string(tex.e.size()) + " tiles, " + std::to_string(tex.themes.size()) + " themes (from " + (sr.first == "apk" ? "APK" : "files/editor") + ")"; texKind = 1;
        return;
    }
    blog("[ED] no usable texture_map.json -> coloured squares");
}
static void load_extras() {   // priority: <files>/editor/extras_catalog.json, then the APK's copy; the status file is only ours
    extras.clear();
    std::string txt, err, p = g_filesDir + "extras_catalog.json";
    if (file_exists(p)) txt = slurp(p);
    if (txt.empty() && A.fuInst && A.fuIsExist && A.fuGetString) {
        void* fu = A.fuInst();
        if (fu && A.fuIsExist(fu, "extras_catalog.json")) txt = A.fuGetString(fu, "extras_catalog.json");
    }
    if (txt.empty() || !edxr::parse_catalog(txt, extras, err)) { extras.clear(); blog("[ED] no usable extras_catalog.json (%s) -> EXTRA tab is empty", txt.empty() ? "none found" : err.c_str()); }
    else blog("[ED] extras_catalog.json: %zu extra elements", extras.size());
    exStatus = edxr::Status();
    exStatus.ok.insert("bomber/magnet_up"); exStatus.ok.insert("bomber/magnet_down");   // seen by the human in test B (default until the status file exists)
    std::string sp = g_filesDir + "extras_status.json";
    if (file_exists(sp)) { edxr::Status st; if (edxr::parse_status(slurp(sp), st, err)) exStatus = st; else blog("[ED] extras_status.json unusable: %s", err.c_str()); }
}
static bool file_ok(const std::string& p) {
    auto it = fileCache.find(p);
    if (it != fileCache.end()) return it->second != 0;
    bool ok = false;
    if (A.fuInst && A.fuIsExist) { void* fu = A.fuInst(); ok = fu && A.fuIsExist(fu, p); }
    fileCache[p] = ok ? 1 : 0;
    return ok;
}
struct Resolved { const edt::Entry* e = nullptr; std::string path; };
static bool resolve_tex(const Def& d, Resolved& r) {
    if (!tex.loaded) return false;
    std::string b = d.base;
    if (b.compare(0, 4, "txt_") == 0) { int cc = edx::code_of(b); const char* al = cc >= 0 ? edx::alias(cc) : ""; if (!*al) return false; b = al; }
    auto it = tex.e.find(d.set + "/" + b);
    if (it == tex.e.end()) return false;
    std::string p = edt::resolve_path(it->second, cur_theme());
    if (p.empty() || !file_ok(p)) return false;   // never create a sprite for a missing file
    r.e = &it->second; r.path = p;
    return true;
}
static void* new_sprite(const Resolved& r) {
    if (!A.spriteCreate) return nullptr;
    if (r.e->frameW > 0) {   // frame of a strip (spec 1.2): create from the whole file, then show only that frame
        if (!A.spSetTextureRect) return nullptr;
        void* sp = A.spriteCreate(r.path);
        if (!sp) return nullptr;
        float cw = 0, ch = 0;
        if (A.getContentSize) { const Size& cs = A.getContentSize(sp); cw = cs.w; ch = cs.h; }
        if (cw < 1.f || ch < 1.f || !edt::frame_ok(cw, r.e->frameW, r.e->frame)) {
            blog("[ED] frame %d of %s does not fit the %gx%g file -> marker", r.e->frame, r.path.c_str(), cw, ch);
            kill(sp);
            return nullptr;
        }
        edt::Fr f = edt::frame_rect(r.e->frameW, r.e->frame, ch);
        Rect rc = {f.x, f.y, f.w, f.h};
        A.spSetTextureRect(sp, rc);
        return sp;
    }
    if (r.e->hasSrc) {
        if (!A.spriteCreateRect) return nullptr;   // without the Rect variant a sub-rectangle cannot be drawn correctly
        Rect rc = {r.e->src[0], r.e->src[1], r.e->src[2], r.e->src[3]};
        return A.spriteCreateRect(r.path, rc);
    }
    return A.spriteCreate(r.path);
}
static void set_scale_xy(void* sp, float sx, float sy) {
    if (A.spSetScale2) A.spSetScale2(sp, sx, sy);
    else if (A.spSetScale) A.spSetScale(sp, std::min(sx, sy));   // UNVERIFIED fallback: uniform
    else if (A.setScale) A.setScale(sp, std::min(sx, sy));
}
// Sprite anchor is its centre, so "bottom-left corner at (x,y), size w x h" == centre at (x+w/2, y+h/2) with scale w/content, h/content
static void place_sprite(void* sp, void* parent, float x, float y, float w, float h, int z) {
    float cw = 0, ch = 0;
    if (A.getContentSize) { const Size& cs = A.getContentSize(sp); cw = cs.w; ch = cs.h; }
    if (cw >= 1.f && ch >= 1.f) set_scale_xy(sp, w / cw, h / ch);
    SetPos sposf = A.spSetPos ? A.spSetPos : A.setPos;
    Vec2 p = {x + w / 2, y + h / 2};
    sposf(sp, p);
    A.addChild(parent, sp, z);
}
static void* container(void* parent, float x, float y, int z) {
    Color4B clear = {0, 0, 0, 0};
    void* n = A.lcCreate(clear, 1.f, 1.f);
    if (!n) return nullptr;
    Vec2 p = {x, y};
    A.setPos(n, p);
    A.addChild(parent, n, z);
    return n;
}
// number badge for tag1..tag30 (7-segment digits on a coloured plate; needs no text)
static void* make_badge(void* parent, int n, float x, float y, float S, int z) {
    void* c = container(parent, x, y, z);
    if (!c) return nullptr;
    edt::Rgb pc = edt::tag_color(n);
    float in = S * 0.14f;
    rect(c, in, in, S - 2 * in, S - 2 * in, {pc.r, pc.g, pc.b, 255}, 0);
    std::string s = std::to_string(n);
    float h = S * 0.4f, step = h * 0.83f, total = h * 0.55f + (float)(s.size() - 1) * step;
    std::vector<void*> tmp;
    for (size_t i = 0; i < s.size(); i++) digit(tmp, c, s[i] - '0', (S - total) / 2 + (float)i * step, (S - h) / 2, h, C_WHITE, 1);
    return c;
}
// coloured marker (+ 2-letter label) for a tile without a texture
static void* make_marker(void* parent, const Def* d, float x, float y, float w, float h, int z, bool lbl) {
    void* c = container(parent, x, y, z);
    if (!c) return nullptr;
    Color4B col = C_PANEL;
    std::string lab;
    if (d) {
        edt::Rgb r = edt::marker_color(d->set, d->base); col = {r.r, r.g, r.b, 255}; lab = edt::marker_label(d->base);
        int tc = edx::code_of(d->base);
        if (tc >= 0) { lab = edx::label_of(tc); r = edt::hash_color(d->base); col = {r.r, r.g, r.b, 255}; }   // ".txt" tile: show its character / number
    }
    rect(c, 0, 0, w, h, col, 0);
    if (lbl && !lab.empty()) text(c, lab, w / 2, h / 2, std::min(26.f, h * 0.45f), 1);
    return c;
}
// a map cell (rule R1). Returns ONE node (a sprite, or a container for repeat / badge / marker); nullptr only if the engine failed.
static void* make_cell_tile(void* parent, const Def* d, int c, int r) {
    if (!parent) return nullptr;
    int z = edt::row_z(r);
    if (!d) { edt::Box b = edt::tile_box(c, r, GH, 58, 58); return make_marker(parent, nullptr, b.x + 3, b.y + 3, 58, 58, z, false); }
    int tn = edt::tag_number(d->base);
    if (d->set == "tags" && tn >= 0) { edt::Box b = edt::tile_box(c, r, GH, edv::CELLU, edv::CELLU); return make_badge(parent, tn, b.x, b.y, edv::CELLU, z); }
    float tw = d->dw > 0 ? d->dw : edv::CELLU, th = d->dh > 0 ? d->dh : edv::CELLU;
    Resolved rs;
    if (resolve_tex(*d, rs)) {
        if (rs.e->hasDraw) { tw = rs.e->draw[0]; th = rs.e->draw[1]; }
        int nx = rs.e->rep[0], ny = rs.e->rep[1];
        if (nx * ny == 1) {
            void* sp = new_sprite(rs);
            if (sp) {
                float w = tw, h = th;
                if (rs.e->frameW > 0 && rs.e->native && A.getContentSize) { const Size& cs = A.getContentSize(sp); w = cs.w; h = cs.h; }   // native: the frame's own pixel size
                edt::Box b = edt::tile_box(c, r, GH, w, h);
                place_sprite(sp, parent, b.x, b.y, w, h, z);
                return sp;
            }
        } else {
            edt::Box b = edt::tile_box(c, r, GH, tw, th);
            if (void* ct = container(parent, b.x, b.y, z)) {
                bool ok = true;
                for (int j2 = 0; j2 < ny && ok; j2++) for (int i2 = 0; i2 < nx && ok; i2++) {
                    void* sp = new_sprite(rs);
                    if (!sp) { ok = false; break; }
                    place_sprite(sp, ct, i2 * tw / nx, j2 * th / ny, tw / nx, th / ny, 0);
                }
                if (ok) return ct;
                kill(ct);
            }
        }
    }
    bool isFloor = d->set == "floor";   // floors keep their big footprint so the 2x2 / 4x4 structure stays visible
    float mw = isFloor ? tw : 58, mh = isFloor ? th : 58, off = isFloor ? 0.f : 3.f;
    edt::Box b = edt::tile_box(c, r, GH, mw, mh);
    bool lbl = (tex.loaded || isTxt) && textOk && labelBudget > 0;
    if (lbl) labelBudget--;
    return make_marker(parent, d, b.x + off, b.y + off, mw, mh, z, lbl);
}
// a palette icon: the picture fitted into a size x size square (centre cx,cy), keeping its proportions
static void* make_icon(void* parent, const Def* d, float size, float cx, float cy, int z) {
    if (!parent) return nullptr;
    if (d) {
        int tn = edt::tag_number(d->base);
        if (d->set == "tags" && tn >= 0) return make_badge(parent, tn, cx - size / 2, cy - size / 2, size, z);
        Resolved rs;
        if (resolve_tex(*d, rs)) {
            void* sp = new_sprite(rs);
            if (sp) {
                float cw = size, ch = size;
                if (A.getContentSize) { const Size& cs = A.getContentSize(sp); cw = cs.w; ch = cs.h; }
                float m = std::max(cw, ch), sc = m > 1.f ? size / m : 1.f;
                place_sprite(sp, parent, cx - cw * sc / 2, cy - ch * sc / 2, cw * sc, ch * sc, z);
                return sp;
            }
        }
    }
    return make_marker(parent, d, cx - size / 2, cy - size / 2, size, size, z, tex.loaded && textOk);
}
// background picture of the current theme, scaled to COVER the whole screen, under the map (and under the side panels)
static void apply_bg() {
    kill(bgNode);
    if (liveOn) return;   // the game's own scene is the background now
    const edt::Theme* t = cur_theme();
    if (!t || t->bg.empty() || !layer || !A.spriteCreate || !file_ok(t->bg)) return;
    void* sp = A.spriteCreate(t->bg);
    if (!sp) return;
    float cw = W, ch = H;
    if (A.getContentSize) { const Size& cs = A.getContentSize(sp); cw = cs.w; ch = cs.h; }
    edt::Cover cv = edt::cover(W, H, cw, ch);
    place_sprite(sp, layer, cv.x, cv.y, cw * cv.s, ch * cv.s, 1);
    bgNode = sp;
}
// ---- message line (bottom of the map area) + info bar (top) + dirty flag + 2-tap confirmation ----
static bool dirty = false, hasCopy = false;
static int curNumber = 0;
static std::string msgStr, infoStr;
static void* msgPlate = nullptr;
static void* msgText = nullptr;
static double (*clockFn)() = nullptr;   // tests replace the clock
static double now_s() { return clockFn ? clockFn() : std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void set_bar(void*& plate, void*& txt, float y, const std::string& s, Color4B bg) {
    kill(plate); kill(txt);
    if (!textOk || !layer || s.empty()) return;
    std::string t = s;
    if (t.size() > 118) { t.resize(115); t += "..."; }
    plate = rect(layer, vp.x0, y, vp.x1 - vp.x0, 38, bg, 13);
    txt = text(layer, t, (vp.x0 + vp.x1) / 2, y + 19, 26, 14);
    if (!txt) kill(plate);   // text turned out to be unavailable: no empty plate
}
// kind: 0 info, 1 ok, 2 warning / question, 3 error
static void set_msg(const std::string& s, int kind = 0) {
    msgStr = s;
    blog("[ED] msg(%d): %s", kind, s.c_str());
    static const Color4B bg[4] = {{0, 0, 0, 150}, {10, 90, 30, 215}, {130, 90, 0, 215}, {150, 20, 20, 225}};
    set_bar(msgPlate, msgText, 20, s, bg[kind < 0 || kind > 3 ? 0 : kind]);
}
static void update_info() {
    std::string s;
    if (loaded) {
        s = "#" + std::to_string(curNumber) + "   " + rel + "   " + std::to_string(GW) + "x" + std::to_string(GH) + "   ";
        s += dirty ? "* MODIFIED *" : (hasCopy ? "[saved copy]" : "[original]");
    } else s = "No level loaded";
    {
        static const char* TM[4] = {"", " [PICK]", " [RECT]", " [FILL]"};
        std::string tn = tool < 0 ? "none" : tool == 0 ? "eraser" : tool >= PSEUDO && (size_t)(tool - PSEUDO) < extras.size() ? extras[(size_t)(tool - PSEUDO)].name + " [EXTRA]" : (def_for(tool) ? def_for(tool)->base : std::string("?"));
        s += "   |   tool: " + tn + TM[tmode < 0 || tmode > 3 ? 0 : tmode];
    }
    if (const edt::Theme* t = cur_theme()) { s += "   |   theme " + t->id; if (!t->label.empty()) s += ": " + t->label; if (edt::theme_is_guess(*t)) s += " (guess)"; }
    infoStr = s;
    set_bar(infoPlate, infoText, H - 62, s, dirty ? Color4B{140, 80, 0, 215} : Color4B{0, 0, 0, 150});
}
static void mark_dirty() { if (!dirty) { dirty = true; update_info(); } }
// two taps within 3 s on the same button: the first only asks, the second goes through
static int confId = -1;
static double confT = 0;
static bool confirm(int id, const std::string& msg) {
    double t = now_s();
    if (confId == id && t - confT <= 3.0) { confId = -1; return true; }
    confId = id; confT = t;
    set_msg(msg, 2);
    return false;
}

static void update_theme_ui() {
    kill_all(themeNodes);
    const edt::Theme* t = cur_theme();
    for (auto& b : btns) if (b.id == ACT_THEME) {
        draw_number(themeNodes, layer, t ? atoi(t->id.c_str()) : 0, b.x + b.w * 0.2f, b.y + b.h * 0.1f, b.h * 0.36f, C_WHITE, 12);
        auto it = lblNodes.find(ACT_THEME);
        if (it != lblNodes.end()) kill(it->second);
        lblNodes.erase(ACT_THEME);
        if (void* l = text(layer, "THEME", b.x + b.w / 2, b.y + b.h * 0.72f, 26, 12)) lblNodes[ACT_THEME] = l;
        break;
    }
    update_info();
}

static const Def* def_for(int gid) {
    auto it = gidToDef.find(gid);
    return it == gidToDef.end() ? nullptr : &defs[it->second];
}
static int def_index_of(const std::string& set, const std::string& base) {
    for (size_t i = 0; i < defs.size(); i++) if (defs[i].set == set && defs[i].base == base) return (int)i;
    return -1;
}
static void save_ex_status() { write_file(g_filesDir + "extras_status.json", edxr::dump_status(exStatus)); }
// an EXTRA selected in the palette becomes a real tileset entry of the level only when it is first painted (so merely browsing never touches the level)
static void commit_tool() {
    if (tool < PSEUDO || !loaded) return;
    size_t ei = (size_t)(tool - PSEUDO);
    if (ei >= extras.size() || isTxt) { tool = -1; return; }
    const edxr::Extra& x = extras[ei];
    int di = def_index_of(x.set, x.name);
    if (di < 0) {
        int gid = edxr::add_to_level(level, x);
        if (!gid) { tool = -1; return; }
        Def d; d.gid = gid; d.set = x.set; d.base = x.name;
        d.dw = (float)(x.set == "powerups" ? 40 : x.w); d.dh = (float)(x.set == "powerups" ? 40 : x.h);
        defs.push_back(d);
        gidToDef[gid] = (int)defs.size() - 1;
        di = (int)defs.size() - 1;
        blog("[ED] extra added to the level: %s/%s gid %d", x.set.c_str(), x.name.c_str(), gid);
    }
    tool = defs[(size_t)di].gid;
    levelGids.insert(tool);
    build_palette(); update_info();
}
static int layer_for_set(const std::string& s) {
    if (s == "floor") return 0;
    if (s == "monsters") return 2;
    if (s == "powerups") return 3;
    if (s == "tags") return 4;
    return 1;
}

// ---- map container, view ----
static void compute_vp() { vp = {lx + Lw + P * 0.4f, 20, rxp - P * 0.4f, H - 20}; }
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
    if (liveOn) { if (LH.zoom) LH.zoom(c.x, c.y, factor); return; }
    view = edv::pinch(view, c, 1.f, c, factor, zmin, zmax);
    edv::clamp_pan(view, vp, GW, GH);
    apply_view();
}
static void refresh_cell(int L, int idx) {
    if (liveOn) return;   // the game draws the grid
    kill(cellNodes[L][idx]);
    int g = data[L][idx];
    if (!g || !layerNode[L]) return;
    int c = idx % GW, r = idx / GW;
    cellNodes[L][idx] = make_cell_tile(layerNode[L], def_for(g), c, r);
}
// drops the whole map container (the engine releases every child with it)
static void destroy_map() {
    kill(mapNode);
    mapBg = gridNode = nullptr;
    rectNode = nullptr; rcC0 = -1;   // children of the map container die with it
    for (int L = 0; L < 5; L++) { layerNode[L] = nullptr; cellNodes[L].clear(); }
}
static void build_map() {
    destroy_map();
    apply_bg();
    labelBudget = isTxt ? 600 : 60;
    Color4B clear = {0, 0, 0, 0};
    mapNode = A.lcCreate(clear, 1.f, 1.f);
    if (!mapNode) return;
    A.addChild(layer, mapNode, 2);
    if (!bgNode) mapBg = rect(mapNode, 0, 0, GW * edv::CELLU, GH * edv::CELLU, {44, 48, 60, 255}, 0);   // a theme background replaces the plain backdrop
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
static int tab_of_set(const std::string& set) { for (int i = 0; i < 5; i++) if (set == TAB_SET[i]) return i; return -1; }
static void update_tools_ui() {
    for (int k = 0; k < 6; k++) set_ind(ACT_TAB + k, tab == k ? C_ON : C_DIM);
    set_ind(ACT_PICK, tmode == 1 ? C_ON : C_DIM);
    set_ind(ACT_RECT, tmode == 2 ? C_ON : C_DIM);
    set_ind(ACT_FILL, tmode == 3 ? C_ON : C_DIM);
    if (tab == 5) { set_ind(ACT_PALMODE, exFilter < 4 ? C_ON : C_DIM); set_label(ACT_PALMODE, EXF_LBL[exFilter]); }
    else { set_ind(ACT_PALMODE, C_ON); set_label(ACT_PALMODE, "ALL"); }
}
static void build_palette() {
    kill_all(palNodes);
    palBtns.clear();
    palList.clear();
    if (tab == 5) {   // EXTRA: elements no level file defines; OK ones have moved to their normal tab
        for (size_t i = 0; i < extras.size(); i++) {
            int st = edxr::state_of(exStatus, extras[i]);
            bool keep = exFilter == 4 ? st == 2 : st == 0 && (exFilter == 0 || (exFilter == 1 && extras[i].set == "bomber") || (exFilter == 2 && extras[i].set == "monsters") || (exFilter == 3 && extras[i].set == "powerups"));
            if (keep) palList.push_back(EX_BASE + (int)i);
        }
    } else {
        for (size_t i = 0; i < defs.size(); i++) {
            if (defs[i].set != TAB_SET[tab]) continue;
            // tag numbers are free to use everywhere; other tiles are filtered by "used in this group of levels" (what the game uses per world)
            bool keep = !palWorld || defs[i].set == "tags" || levelGids.count(defs[i].gid) || edl::used(famI, (defs[i].set + "/" + defs[i].base).c_str());
            if (keep) palList.push_back((int)i);
        }
        for (size_t i = 0; i < extras.size(); i++)   // extras confirmed OK are official tiles now (shown with a green corner mark)
            if (edxr::state_of(exStatus, extras[i]) == 1 && extras[i].set == TAB_SET[tab] && def_index_of(extras[i].set, extras[i].name) < 0) palList.push_back(EX_BASE + (int)i);
    }
    {   // the same order in every world: by name, numbers inside names in numeric order (tag2 before tag10)
        auto key = [&](int e) {
            std::string n = e >= EX_BASE ? extras[(size_t)(e - EX_BASE)].name : defs[(size_t)e].base, o;
            for (size_t i = 0; i < n.size();) {
                if (isdigit((unsigned char)n[i])) { size_t j = i; while (j < n.size() && isdigit((unsigned char)n[j])) j++; o += std::string(j - i < 6 ? 6 - (j - i) : 0, '0') + n.substr(i, j - i); i = j; }
                else { o += (char)tolower((unsigned char)n[i]); i++; }
            }
            return o;
        };
        if (tab != 5) std::stable_sort(palList.begin(), palList.end(), [&](int a, int b) { return key(a) < key(b); });
    }
    const int perPage = 12;
    int pages = (int)((palList.size() + perPage - 1) / perPage);
    if (pages < 1) pages = 1;
    if (page >= pages) page = pages - 1;
    if (page < 0) page = 0;
    for (int k = 0; k < perPage; k++) {
        size_t li = (size_t)page * perPage + k;
        if (li >= palList.size()) break;
        float x = rx + (k % 2) * (P + gap), y = H - P * 1.3f - (k / 2) * (P + gap);
        if (palList[li] >= EX_BASE) {
            size_t ei = (size_t)(palList[li] - EX_BASE);
            const edxr::Extra& ex = extras[ei];
            int dix = def_index_of(ex.set, ex.name);
            if (tool == PSEUDO + (int)ei || (dix >= 0 && defs[(size_t)dix].gid == tool)) { void* sp = rect(layer, x - 4, y - 4, P + 8, P + 8, {255, 220, 0, 255}, 9); if (sp) palNodes.push_back(sp); }
            void* bgx = rect(layer, x, y, P, P, {58, 62, 76, 255}, 10);
            if (bgx) palNodes.push_back(bgx);
            Def tmp; tmp.set = ex.set; tmp.base = ex.name; tmp.dw = (float)ex.w; tmp.dh = (float)ex.h;
            void* tx = make_icon(layer, &tmp, P * 0.86f, x + P / 2, y + P / 2, 11);
            if (tx) palNodes.push_back(tx);
            int st = edxr::state_of(exStatus, ex);
            if ((tab != 5 && !ex.std) || st == 2) { void* mk = rect(layer, x + P - 16, y + P - 16, 14, 14, st == 2 ? Color4B{220, 50, 50, 255} : Color4B{60, 200, 90, 255}, 12); if (mk) palNodes.push_back(mk); }
            palBtns.push_back({x, y, P, P, ACT_EX + (int)ei});
            continue;
        }
        size_t di = (size_t)palList[li];
        if (defs[di].gid == tool) { void* sp = rect(layer, x - 4, y - 4, P + 8, P + 8, {255, 220, 0, 255}, 9); if (sp) palNodes.push_back(sp); }
        void* bg = rect(layer, x, y, P, P, {58, 62, 76, 255}, 10);
        if (bg) palNodes.push_back(bg);
        void* t = make_icon(layer, &defs[di], P * 0.86f, x + P / 2, y + P / 2, 11);
        if (t) palNodes.push_back(t);
        palBtns.push_back({x, y, P, P, ACT_PAL + (int)di});
    }
}

// ---- level loading / saving ----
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
            if (const J* iw = t.find("imagewidth")) df.dw = (float)iw->num();
            if (const J* ih = t.find("imageheight")) df.dh = (float)ih->num();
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
// A ".txt" level becomes an in-memory Tiled level (one "bomber" tileset, one tile per character / "\\N/" value) so palette, painting, undo,
// fill tools and the info bar work unchanged; the tiles layer holds the cells ('.' = empty). save_level() converts back to text.
static std::string txt_to_json(const edx::TxtLevel& L) {
    std::set<int> codes(edx::PALETTE, edx::PALETTE + sizeof(edx::PALETTE) / sizeof(int));
    for (auto& r : L.rows) for (int c : r) codes.insert(c);
    codes.erase(edx::FLOOR);
    std::map<int, int> gid; int id = 0;
    std::string tiles;
    for (int c : codes) {
        gid[c] = id + 1;
        bool tall = edx::alias(c)[0] != 0;   // stone / brick pictures are 64x89
        tiles += std::string(id ? "," : "") + "{\"id\":" + std::to_string(id) + ",\"image\":\"../images/" + edx::base_of(c) + ".png\",\"imagewidth\":64,\"imageheight\":" + (tall ? "89" : "64") + "}";
        id++;
    }
    int n = L.w * L.h;
    auto layer = [&](const char* name, const std::string& dataStr) {
        return std::string("{\"name\":\"") + name + "\",\"type\":\"tilelayer\",\"width\":" + std::to_string(L.w) + ",\"height\":" + std::to_string(L.h) + ",\"x\":0,\"y\":0,\"opacity\":1,\"visible\":true,\"data\":[" + dataStr + "]}";
    };
    std::string zeros, cells;
    for (int i = 0; i < n; i++) zeros += (i ? ",0" : "0");
    for (int r = 0; r < L.h; r++) for (int c = 0; c < L.w; c++) { int v = L.rows[(size_t)r][(size_t)c]; cells += std::string(r + c ? "," : "") + std::to_string(v == edx::FLOOR ? 0 : gid[v]); }
    return "{\"width\":" + std::to_string(L.w) + ",\"height\":" + std::to_string(L.h) + ",\"tilewidth\":64,\"tileheight\":64,\"layers\":[" +
           layer("ground", zeros) + "," + layer("tiles", cells) + "," + layer("fences", zeros) + "," + layer("monsters", zeros) + "," + layer("extras_and_items", zeros) + "," + layer("tags", zeros) +
           "],\"tilesets\":[{\"name\":\"bomber\",\"firstgid\":1,\"tilewidth\":64,\"tileheight\":64,\"tilecount\":" + std::to_string(id) + ",\"tiles\":[" + tiles + "]}]}";
}

static bool load_level() {
    if (brOpen) close_browser();
    load_extras();
    load_texture_map();   // re-read every time: the human can drop a new texture_map.json into the editor folder without rebuilding
    update_theme_ui();    // the theme number on the button follows the (possibly new) map
    if (!A.fuInst || !A.fuGetString || !A.fuIsExist) { blog("[ED] file API missing"); set_status({220, 40, 40, 255}); set_msg("LOAD FAILED: the game's file API is not available", 3); return false; }
    void* fu = A.fuInst();
    std::string found;
    const edl::Family& fam = edl::FAM[famI];
    if (const char* pth = edl::find(famI, number)) found = pth;
    if (found.empty()) {
        std::string m = "Level " + std::to_string(number) + " is not in " + fam.name + " (it has " + std::to_string(fam.count) + " levels: " + std::to_string(fam.first) + " to " + std::to_string(fam.last) + ")";
        blog("[ED] %s", m.c_str()); set_status({220, 40, 40, 255}); set_msg(m, 3); return false;
    }
    if (!A.fuIsExist(fu, found)) { blog("[ED] %s is not in the APK", found.c_str()); set_status({220, 40, 40, 255}); set_msg(found + " is not in the game files", 3); return false; }
    std::string text = A.fuGetString(fu, found);
    bool hasOverride = file_exists(g_filesDir + found);
    std::string why;
    bool newTxt = found.size() > 4 && found.compare(found.size() - 4, 4, ".txt") == 0;
    edx::TxtLevel newLv;
    std::string src = text;
    if (newTxt) {
        if (!edx::parse(text, newLv, why)) { blog("[ED] %s: %s", found.c_str(), why.c_str()); set_status({220, 40, 40, 255}); set_msg("Cannot open " + found + ": " + why, 3); return false; }
        isTxt = true;   // labelBudget / markers depend on it while the map is built
        src = txt_to_json(newLv);
    }
    if (!parse_level(src, why)) { isTxt = false; blog("[ED] %s: %s", found.c_str(), why.c_str()); set_status({220, 40, 40, 255}); set_msg("Cannot open " + found + ": " + why, 3); return false; }
    isTxt = newTxt; txtLv = newLv;
    rel = found;
    origText = hasOverride ? std::string() : text;
    loaded = true;
    curNumber = number; dirty = false; hasCopy = hasOverride; confId = -1;
    levelGids.clear();
    for (int L = 0; L < 5; L++) for (int g : data[L]) if (g) levelGids.insert(g);
    compute_vp();
    hist.clear(); stroke.clear(); fng.clear();
    liveOn = false; liveEdited.clear(); liveWarned.clear();
    build_map();
    if (A.setVisible && vpBg) A.setVisible(vpBg, true);
    update_hist_ui();
    tool = -1;
    page = 0;
    build_palette();
    set_status({60, 120, 255, 255});
    update_info();
    set_msg("Loaded " + rel + " (" + std::to_string(GW) + "x" + std::to_string(GH) + ", " + (hasOverride ? "our saved copy" : "original") + ")" + (isTxt ? (txtLv.padded ? " - text level, short rows were padded.  " : " - text level.  ") : ".  ") + texInfo, texKind == 3 ? 2 : 1);
    blog("[ED] loaded %s (%dx%d, %zu tile types, %s)", rel.c_str(), GW, GH, defs.size(), hasOverride ? "from our saved copy" : "original");
    {   // campaign worlds: the game's real scene shows the level (the level file number is the campaign level number)
        std::string sn = edl::FAM[famI].shortName;
        if (LH.start && (sn == "W1" || sn == "W2" || sn == "W3-5" || sn == "W6" || sn == "W7")) { set_msg("Starting the live view ...", 0); LH.start(number); }
    }
    return true;
}
static bool save_level() {
    if (!loaded) { set_status({220, 40, 40, 255}); set_msg("Nothing to save: no level is loaded", 3); return false; }
    std::string out;
    if (isTxt) {   // the tiles layer goes back to characters; the header and every separator are kept byte for byte
        edx::TxtLevel w = txtLv;
        w.w = GW; w.h = GH; w.rows.assign((size_t)GH, std::vector<int>((size_t)GW, edx::FLOOR));
        for (int r = 0; r < GH; r++) for (int c = 0; c < GW; c++) {
            int g = data[1][(size_t)(r * GW + c)];
            if (!g) continue;
            const Def* d = def_for(g);
            int cc = d ? edx::code_of(d->base) : -1;
            if (cc >= 0) w.rows[(size_t)r][(size_t)c] = cc;
        }
        out = edx::write(w);
    } else {
        J* jl = level.find("layers");
        for (int i = 0; i < 5; i++) {
            if (layerIdx[i] < 0) continue;
            J* dt = jl->a[layerIdx[i]].find("data");
            for (size_t q = 0; q < data[i].size(); q++) dt->a[q].setInt(data[i][q]);
        }
        bfjson::dump(level, out);
    }
    if (!origText.empty()) {
        std::string bp = g_filesDir + "backup/" + rel;
        if (!file_exists(bp)) { write_file(bp, origText); blog("[ED] backup written: %s", bp.c_str()); }
    }
    bool ok = write_file(g_filesDir + rel, out);
    if (A.fuInst && A.fuPurge) A.fuPurge(A.fuInst());
    blog("[ED] save %s -> %s (%zu bytes)", rel.c_str(), ok ? "OK" : "FAILED", out.size());
    set_status(ok ? Color4B{40, 200, 70, 255} : Color4B{220, 40, 40, 255});
    if (ok) {
        dirty = false; hasCopy = true;
        update_info();
        set_msg("Saved " + rel, 1);
    } else {
        // why? errno after write_file is not reliable (it logs and creates folders), so ask the file system directly: can this process write there?
        std::string full = g_filesDir + rel, dir = full.substr(0, full.find_last_of('/')), why = "write error";
        if (access(dir.c_str(), W_OK | X_OK) != 0) why = strerror(errno);
        else if (file_exists(full) && access(full.c_str(), W_OK) != 0) why = strerror(errno);
        set_msg("SAVE FAILED: cannot write " + rel + " (" + why + ") - see log [IO]", 3);
    }
    return ok;
}
static void restore_level() {
    if (!loaded) { set_status({220, 40, 40, 255}); set_msg("Nothing to restore: no level is loaded", 3); return; }
    std::string p = g_filesDir + rel;
    bool had = file_exists(p);
    if (!had && !dirty) { set_msg("Nothing to restore: " + rel + " is already the original", 0); return; }
    if (!confirm(ACT_RESTORE, had ? "Tap RESTORE again to delete our saved copy and reload the original" : "Tap RESTORE again to discard the edits")) return;
    if (had) remove(p.c_str());
    if (A.fuInst && A.fuPurge) A.fuPurge(A.fuInst());
    blog("[ED] restore %s (our copy %s)", rel.c_str(), had ? "deleted" : "did not exist");
    number = curNumber;
    if (load_level()) { set_status({255, 150, 0, 255}); set_msg("Restored the original " + rel, 1); }
}

// ---- touch handling ----
static bool hit(const Btn& b, float x, float y) { return x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h; }
static void refresh_display() {
    draw_number(dispNodes, layer, number, lx + P * 0.15f, H - P * 1.25f + P * 0.12f, P * 0.76f, C_WHITE, 12);
}
// the purple button shows the short name of the level group (digits = its index when text is unavailable)
static void update_family_btn() {
    kill_all(modeNodes);
    set_label(ACT_MODE, edl::FAM[famI].shortName);
    if (!lblNodes.count(ACT_MODE)) draw_number(modeNodes, layer, famI + 1, lx + P * 0.15f, H - P * 2.5f + P * 0.18f, P * 0.64f, C_WHITE, 12);
}
// level-group browser: a full-panel list of every group of levels with its number range (opened by the purple button)
static void build_browser() {
    kill_all(brNodes);
    brBtns.clear();
    float x0 = vp.x0, y0 = vp.y0, w = vp.x1 - vp.x0, h = vp.y1 - vp.y0;
    if (void* pl = rect(layer, x0, y0, w, h, {18, 20, 30, 252}, 15)) brNodes.push_back(pl);
    const int cols = 3, rows = 7, per = cols * rows;
    float bh = 100, g = 14, bw = (w - (cols + 1) * g) / cols;
    int pages = (edl::NFAM + per - 1) / per;
    if (brPage >= pages) brPage = pages - 1;
    if (brPage < 0) brPage = 0;
    if (void* t = text(layer, "Choose a level group   (page " + std::to_string(brPage + 1) + "/" + std::to_string(pages) + ")", x0 + w / 2, y0 + h - 36, 30, 17)) brNodes.push_back(t);
    float top = y0 + h - 70;
    for (int k = 0; k < per; k++) {
        int i = brPage * per + k;
        if (i >= edl::NFAM) break;
        const edl::Family& f = edl::FAM[i];
        float bx = x0 + g + (k % cols) * (bw + g), by = top - (k / cols + 1) * (bh + g) + g;
        Color4B col = i == famI ? Color4B{200, 160, 0, 255} : f.supported ? Color4B{58, 62, 76, 255} : Color4B{45, 45, 50, 255};
        if (void* r = rect(layer, bx, by, bw, bh, col, 16)) brNodes.push_back(r);
        std::string lab = std::string(f.name) + "   " + std::to_string(f.first) + "-" + std::to_string(f.last);
        void* t = text(layer, lab, bx + bw / 2, by + bh / 2, 28, 17);
        if (t) brNodes.push_back(t); else draw_number(brNodes, layer, i + 1, bx + 20, by + 14, bh - 28, C_WHITE, 17);
        brBtns.push_back({bx, by, bw, bh, i});
    }
    struct F { float x; const char* lbl; int id; Color4B col; };
    const F fb[3] = {{x0 + g, "<  PREV", -2, {0, 120, 160, 255}}, {x0 + g + 260, "NEXT  >", -3, {0, 120, 160, 255}}, {x0 + w - g - 240, "CLOSE", -1, {160, 50, 50, 255}}};
    for (auto& f : fb) {
        if (void* r = rect(layer, f.x, y0 + g, f.id == -1 ? 240.f : 246.f, 100, f.col, 16)) brNodes.push_back(r);
        if (void* t = text(layer, f.lbl, f.x + (f.id == -1 ? 120.f : 123.f), y0 + g + 50, 30, 17)) brNodes.push_back(t);
        brBtns.push_back({f.x, y0 + g, f.id == -1 ? 240.f : 246.f, 100, f.id});
    }
}
static void close_browser() { brOpen = false; kill_all(brNodes); brBtns.clear(); }
static void br_tap(int id) {
    const int per = 21;
    if (id == -1) { close_browser(); return; }
    if (id == -2) { brPage--; build_browser(); return; }
    if (id == -3) { brPage++; build_browser(); return; }
    if (id < 0 || id >= edl::NFAM) return;
    const edl::Family& f = edl::FAM[id];
    if (!f.supported) { set_msg(std::string(f.name) + ": the game keeps these levels as .txt files, the editor cannot open them yet", 2); return; }
    famI = id; number = f.first; brPage = id / per;
    refresh_display(); update_family_btn(); close_browser();
    set_msg(std::string(f.name) + ": " + std::to_string(f.count) + " levels (" + std::to_string(f.first) + " to " + std::to_string(f.last) + "). Number set to " + std::to_string(f.first) + " - press LOAD", 1);
}
// ---- editing (every change goes through here so undo/redo sees it) ----
static void live_push(int idx, int Lr) {   // an edited cell -> the live model (only edited cells: the game resolves e.g. brickmaybe by itself); Lr = edited layer, -1 = all
    liveEdited.insert(idx);
    if (!liveOn || !loaded) return;
    if ((Lr == 2 || Lr < 0) && LH.monster) { std::string mb; if (data[2][idx]) if (const Def* d = def_for(data[2][idx])) mb = d->base; LH.monster(idx % GW, idx / GW, mb.c_str()); }
    if ((Lr == 4 || Lr < 0) && LH.tag) { int tg = -1; if (data[4][idx]) if (const Def* d = def_for(data[4][idx])) { size_t k = d->base.find_first_of("0123456789"); if (k != std::string::npos) tg = atoi(d->base.c_str() + k); } LH.tag(idx % GW, idx / GW, tg); }
    if (!LH.cell || Lr == 0 || Lr == 2 || Lr == 4) return;
    std::string tb, ib;
    if (data[1][idx]) if (const Def* d = def_for(data[1][idx])) tb = d->base;
    if (data[3][idx]) if (const Def* d = def_for(data[3][idx])) ib = d->base;
    livemap::Cell lc = livemap::resolve(tb, ib);
    if (!lc.unsupported.empty() && liveWarned.find("|" + lc.unsupported + "|") == std::string::npos) {
        liveWarned += "|" + lc.unsupported + "|";
        set_msg(lc.unsupported + ": no live preview yet (it is saved in the level file)", 1);
    }
    LH.cell(idx % GW, idx / GW, lc.stateOk ? lc.state : -1, lc.itemOk ? lc.item : -1);
}
static void live_ready() {   // called when the frozen game scene exists
    if (!loaded || !LH.active || !LH.active()) return;
    liveOn = true;
    if (A.setVisible && mapNode) A.setVisible(mapNode, false);
    if (A.setVisible && vpBg) A.setVisible(vpBg, false);
    kill(bgNode);
    if (open) { if (LH.hud) LH.hud(true); if (LH.fit) LH.fit(vp.x0, vp.y0, vp.x1, vp.y1); }
    std::set<int> pending = liveEdited;
    for (int idx : pending) live_push(idx, -1);
    set_msg("Live view ready: the level is the game's real scene", 0);
    blog("[ED] live view on (%d edited cells replayed)", (int)pending.size());
}
static void set_cell(int L, int idx, int v) {
    data[L][idx] = v;
    refresh_cell(L, idx);
    live_push(idx, L);
}
static void rec_set(int L, int idx, int v) {
    if (data[L][idx] == v) return;
    stroke.push_back({L, idx, data[L][idx], v});
    set_cell(L, idx, v);
    mark_dirty();
}
static void end_stroke() {
    hist.push(std::move(stroke));
    stroke.clear();
    update_hist_ui();
}
static void do_undo() {
    end_stroke();
    edu::Stroke s;
    if (!hist.undo(s)) { set_msg("Nothing to undo"); return; }
    for (size_t i = s.size(); i-- > 0;) set_cell(s[i].layer, s[i].idx, s[i].before);
    update_hist_ui();
    mark_dirty();
}
static void do_redo() {
    end_stroke();
    edu::Stroke s;
    if (!hist.redo(s)) { set_msg("Nothing to redo"); return; }
    for (auto& c : s) set_cell(c.layer, c.idx, c.after);
    update_hist_ui();
    mark_dirty();
}
static void paint_cell(int c, int r) {
    if (tool < 0 || !loaded) return;
    commit_tool();
    if (tool < 0) return;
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
static bool cell_hit(float x, float y, int& c, int& r) {   // the cell under a screen point: the game's own conversion in live mode, ours otherwise
    if (liveOn && LH.touch) { if (!LH.touch(x, y, c, r)) return false; return c >= 0 && r >= 0 && c < GW && r < GH; }
    return edv::cell_at(view, GW, GH, x, y, c, r);
}
static void paint_point(float x, float y) {
    if (tool < 0 || !loaded) return;
    commit_tool();
    if (tool < 0) return;
    int c, r;
    if (!in_vp(x, y) || !cell_hit(x, y, c, r)) { lastC = -1; return; }
    if (lastC >= 0 && (lastC != c || lastR != r)) {
        std::vector<std::pair<int, int>> cells;
        edv::line_cells(lastC, lastR, c, r, cells);
        for (auto& q : cells) paint_cell(q.first, q.second);
    } else paint_cell(c, r);
    lastC = c; lastR = r;
}

// ---- tools: eyedropper, rectangle, bucket ----
static std::string def_name(int g) {
    if (g >= PSEUDO && (size_t)(g - PSEUDO) < extras.size()) return extras[(size_t)(g - PSEUDO)].name + " (EXTRA)";
    const Def* d = def_for(g); return d ? d->base + " (" + d->set + ")" : std::string("tile ") + std::to_string(g); }
static void show_tool_in_palette() {   // switch to the tab and page that contain the selected tile
    const Def* d = def_for(tool);
    if (d) { int t = tab_of_set(d->set); if (t >= 0) tab = t; }
    page = 0; build_palette();
    for (size_t li = 0; li < palList.size(); li++) if (palList[li] < EX_BASE && defs[(size_t)palList[li]].gid == tool) { page = (int)li / 12; break; }
    build_palette();
    update_tools_ui();
}
static void set_tool(int g) {
    tool = g;
    build_palette(); update_info();
}
static void set_tmode(int m) {
    tmode = tmode == m ? 0 : m;
    if (tmode) { panMode = false; update_mode_ui(); }
    update_tools_ui(); update_info();
    static const char* msgs[4] = {"Paint mode", "Eyedropper: tap a tile on the map to pick it", "Rectangle: drag over the map to fill an area with the selected tile", "Bucket: tap an area to fill all connected cells of the same tile"};
    set_msg(msgs[tmode], 0);
}
static bool cell_under(float x, float y, int& c, int& r) { return loaded && in_vp(x, y) && cell_hit(x, y, c, r); }
static void clamp_cell(float x, float y, int& c, int& r) {   // nearest cell, also when the finger is outside the map (rectangle drag)
    if (liveOn && LH.touch) { int lc = 0, lr = 0; if (LH.touch(x, y, lc, lr)) { c = std::min(std::max(lc, 0), GW - 1); r = std::min(std::max(lr, 0), GH - 1); return; } }
    edv::Pt l = edv::to_local(view, x, y);
    c = (int)std::floor(l.x / edv::CELLU); int rb = (int)std::floor(l.y / edv::CELLU);
    c = std::min(std::max(c, 0), GW - 1); rb = std::min(std::max(rb, 0), GH - 1);
    r = GH - 1 - rb;
}
static void do_pick(float x, float y) {
    int c, r;
    if (!cell_under(x, y, c, r)) { set_msg("Tap a cell inside the map", 0); return; }
    int idx = r * GW + c;
    for (int L = 4; L >= 0; L--) {
        if (!vis[L] || layerIdx[L] < 0) continue;
        int g = data[L][idx];
        if (!g) continue;
        tool = g; tmode = 0;
        show_tool_in_palette(); update_info();
        set_msg("Picked " + def_name(g) + " from the " + LN[L] + " layer", 1);
        return;
    }
    set_msg("Nothing to pick here: the cell is empty", 0);
}
static void do_bucket(float x, float y) {
    int c, r;
    if (!cell_under(x, y, c, r)) { set_msg("Tap a cell inside the map", 0); return; }
    if (tool < 0) { set_msg("Pick a tile first (palette) or the eraser", 2); return; }
    commit_tool();
    if (tool < 0) return;
    int idx0 = r * GW + c, L = -1, nv = 0;
    if (tool == 0) {
        for (int l = 4; l >= 1; l--) if (vis[l] && data[l][idx0]) { L = l; break; }
        if (L < 0) { set_msg("Nothing to erase here: the cell is empty", 0); return; }
    } else {
        const Def* d = def_for(tool);
        if (!d) return;
        L = layer_for_set(d->set); nv = tool;
        if (layerIdx[L] < 0) { set_msg(std::string("This level has no ") + LN[L] + " layer", 3); return; }
        if (!vis[L]) { set_msg(std::string("The ") + LN[L] + " layer is hidden: turn it on first", 2); return; }
    }
    int v0 = data[L][idx0];
    if (v0 == nv) { set_msg("The cell already has that: nothing to fill", 0); return; }
    stroke.clear();
    std::vector<int> st{idx0};
    std::vector<char> seen((size_t)GW * GH, 0);
    seen[(size_t)idx0] = 1;
    int n = 0;
    while (!st.empty()) {
        int i = st.back(); st.pop_back();
        rec_set(L, i, nv); n++;
        int ci = i % GW, ri = i / GW;
        int nb[4] = {ci > 0 ? i - 1 : -1, ci + 1 < GW ? i + 1 : -1, ri > 0 ? i - GW : -1, ri + 1 < GH ? i + GW : -1};
        for (int q : nb) if (q >= 0 && !seen[(size_t)q] && data[L][q] == v0) { seen[(size_t)q] = 1; st.push_back(q); }
    }
    end_stroke();
    set_msg(tool == 0 ? "Erased " + std::to_string(n) + " cells (one undo step)" : "Filled " + std::to_string(n) + " cells with " + def_name(tool) + " (one undo step)", 1);
}
static void rect_overlay() {
    kill(rectNode);
    if (rcC0 < 0 || !mapNode) return;
    int c0 = std::min(rcC0, rcC1), c1 = std::max(rcC0, rcC1), r0 = std::min(rcR0, rcR1), r1 = std::max(rcR0, rcR1);
    rectNode = rect(mapNode, c0 * edv::CELLU, (GH - 1 - r1) * edv::CELLU, (c1 - c0 + 1) * edv::CELLU, (r1 - r0 + 1) * edv::CELLU, {255, 220, 0, 90}, 9);
}
static void rect_begin(float x, float y) {
    int c, r;
    clamp_cell(x, y, c, r);
    rcC0 = rcC1 = c; rcR0 = rcR1 = r;
    rect_overlay();
}
static void rect_move(float x, float y) {
    int c, r;
    clamp_cell(x, y, c, r);
    if (c != rcC1 || r != rcR1) { rcC1 = c; rcR1 = r; rect_overlay(); }
}
static void rect_cancel() { kill(rectNode); rcC0 = -1; }
static void rect_commit() {
    if (rcC0 < 0) return;
    int c0 = std::min(rcC0, rcC1), c1 = std::max(rcC0, rcC1), r0 = std::min(rcR0, rcR1), r1 = std::max(rcR0, rcR1);
    kill(rectNode); rcC0 = -1;
    stroke.clear();
    for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) paint_cell(c, r);
    size_t n = stroke.size();
    end_stroke();
    std::string area = std::to_string(c1 - c0 + 1) + "x" + std::to_string(r1 - r0 + 1);
    if (n == 0) set_msg("Rectangle " + area + ": nothing changed (same tile already there, or the layer is hidden)", 2);
    else set_msg((tool == 0 ? "Erased in a " : "Filled a ") + area + " area: " + std::to_string(n) + " cells changed (one undo step)", 1);
}

static void use_extra(size_t ei) {   // a tap on an EXTRA (or on an OK extra in its normal tab)
    if (ei >= extras.size()) return;
    const edxr::Extra& x = extras[ei];
    if (!loaded) { set_msg("Load a level first, then pick an EXTRA", 2); return; }
    if (isTxt) { set_msg("EXTRA elements work only in .json levels (this one is a .txt level)", 2); return; }
    int di = def_index_of(x.set, x.name);
    int cur = di >= 0 ? defs[(size_t)di].gid : PSEUDO + (int)ei;
    if (tab == 5 && tool == cur) {   // tapped again while selected: new -> OK -> BAD -> new
        int n = edxr::cycle_state(exStatus, x);
        save_ex_status();
        build_palette(); update_tools_ui();
        set_msg(x.name + (n == 1 ? ": marked OK - it now lives in its normal tab (" + std::string(x.set == "bomber" ? "BLOCK" : x.set == "monsters" ? "MON" : "ITEM") + ")"
                         : n == 2 ? ": marked BAD (does not work) - see the BAD view" : ": back to NEW"), n == 2 ? 2 : 1);
        return;
    }
    set_tool(cur);
    set_msg("Selected EXTRA " + x.name + (tab == 5 ? " - paint it, test it in the game; tap it again here to mark OK / BAD" : ""), 0);
}
static void act(int id) {
    if (id != confId) confId = -1;   // a tap on anything else cancels a pending "tap again"
    if (id >= ACT_EX) { use_extra((size_t)(id - ACT_EX)); return; }
    if (id >= ACT_PAL) {
        size_t di = (size_t)(id - ACT_PAL);
        if (di < defs.size()) { set_tool(defs[di].gid); set_msg("Selected: " + def_name(tool), 0); }
        return;
    }
    if (id >= ACT_TAB && id < ACT_TAB + 6) {
        tab = id - ACT_TAB; page = 0;
        build_palette(); update_tools_ui();
        if (tab == 5) { set_msg("EXTRA (" + std::string(EXF_LBL[exFilter]) + "): " + std::to_string(palList.size()) + " elements. Tap one to select; tap it AGAIN to mark OK / BAD. The bottom-left button changes the view.", 0); return; }
        set_msg(palList.empty() ? std::string("This level has no ") + TAB_LBL[tab] + " tiles" : std::string(TAB_LBL[tab]) + ": " + std::to_string(palList.size()) + " tiles", 0);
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
        case ACT_MODE:
            if (brOpen) close_browser();
            else { brOpen = true; brPage = famI / 21; build_browser(); }
            break;
        case ACT_LOAD:
            if (loaded && dirty && !confirm(ACT_LOAD, "Unsaved changes - tap LOAD again to discard")) break;
            load_level();
            break;
        case ACT_SAVE:
            if (loaded && file_exists(g_filesDir + rel) && !confirm(ACT_SAVE, "Tap SAVE again to overwrite")) break;
            save_level();
            break;
        case ACT_RESTORE: restore_level(); break;
        case ACT_ERASER: set_tool(0); set_msg("Eraser: removes blocks / monsters / items / tags on the visible layers (never the floor)", 0); break;
        case ACT_PGUP: case ACT_PGDN: {
            page += id == ACT_PGDN ? 1 : -1;
            build_palette();
            int pages = std::max(1, ((int)palList.size() + 11) / 12);
            set_msg(std::string(TAB_LBL[tab]) + ": page " + std::to_string(page + 1) + " of " + std::to_string(pages), 0);
            break;
        }
        case ACT_PANPAINT:
            panMode = !panMode;
            if (panMode && tmode) { tmode = 0; update_tools_ui(); update_info(); }
            update_mode_ui();
            break;
        case ACT_PALMODE: {
            if (tab == 5) {
                static const char* EXN[5] = {"all new elements", "new blocks", "new monsters", "new items", "elements marked BAD"};
                exFilter = (exFilter + 1) % 5; page = 0;
                build_palette(); update_tools_ui();
                set_msg(std::string("EXTRA view: ") + EXN[exFilter] + " (" + std::to_string(palList.size()) + ")", 0);
                break;
            }
            set_msg("Palette: always the full list, same in every world", 0);
            break;
        }
        case ACT_PICK: set_tmode(1); break;
        case ACT_RECT: set_tmode(2); break;
        case ACT_FILL: set_tmode(3); break;
        case ACT_UNDO: if (loaded) do_undo(); break;
        case ACT_REDO: if (loaded) do_redo(); break;
        case ACT_FIT: if (loaded) { if (liveOn && LH.fit) LH.fit(vp.x0, vp.y0, vp.x1, vp.y1); else fit_view(); } break;
        case ACT_ZIN: if (loaded) zoom_center(1.25f); break;
        case ACT_ZOUT: if (loaded) zoom_center(0.8f); break;
        case ACT_THEME:
            if (!tex.themes.empty()) {
                themeI = (themeI + 1) % (int)tex.themes.size();
                curThemeId = tex.themes[(size_t)themeI].id;
                update_theme_ui();
                if (const edt::Theme* th = cur_theme()) set_msg("Theme " + th->id + (th->label.empty() ? std::string() : ": " + th->label));
                if (loaded) { edv::View keep = view; build_map(); view = keep; apply_view(); } else apply_bg();
                build_palette();
            }
            break;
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
    if (liveOn) {
        if (!start && gD > 1.f && d > 1.f) { if (LH.zoom) LH.zoom(c.x, c.y, d / gD); if (LH.pan) LH.pan(c.x - gC.x, c.y - gC.y); }
        gC = c; gD = d;
        return;
    }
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
    if (brOpen) { for (auto& b : brBtns) if (hit(b, x, y)) { br_tap(b.id); return; } return; }   // the browser eats every other touch
    if (!loaded || !in_vp(x, y) || find_fng(id)) return;
    if (fng.empty()) {
        if (panMode) fng.push_back({id, x, y, R_PAN});
        else if (tmode == 1) { fng.push_back({id, x, y, R_IGNORE}); do_pick(x, y); }
        else if (tmode == 3) { fng.push_back({id, x, y, R_IGNORE}); do_bucket(x, y); }
        else if (tmode == 2) {
            if (tool < 0) { fng.push_back({id, x, y, R_IGNORE}); set_msg("Pick a tile first (palette) or the eraser", 2); }
            else { fng.push_back({id, x, y, R_RECT}); rect_begin(x, y); }
        } else { fng.push_back({id, x, y, R_PAINT}); stroke.clear(); lastC = lastR = -1; paint_point(x, y); }
    } else if (fng.size() == 1) {
        if (fng[0].role == R_RECT) rect_cancel();   // a second finger cancels a rectangle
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
    if (f->role == R_PAN && liveOn) { if (LH.pan) LH.pan(x - ox, y - oy); }
    else if (f->role == R_PAN) {
        view.px += x - ox; view.py += y - oy;
        edv::clamp_pan(view, vp, GW, GH);
        apply_view();
    } else if (f->role == R_PAINT) paint_point(x, y);
    else if (f->role == R_RECT) rect_move(x, y);
    else if (f->role == R_GESTURE) gesture_update(false);
}
static void touch_end(int id) {
    Fng* f = find_fng(id);
    if (!f) return;
    int role = f->role;
    if (role == R_PAINT) { end_stroke(); lastC = lastR = -1; }
    if (role == R_RECT) rect_commit();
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
    if (liveOn && LH.play) {   // closing the editor = PLAY the edited level in the real scene; opening it = freeze again
        if (!LH.play(!open)) {
            liveOn = false; build_map(); apply_bg();
            if (A.setVisible && vpBg) A.setVisible(vpBg, true);
            set_msg("The live scene is gone (the game left the level). LOAD the level again.", 2);
        } else if (open && LH.fit) LH.fit(vp.x0, vp.y0, vp.x1, vp.y1);
    }
    blog("[ED] editor %s", open ? "opened" : "closed");
}

static void build_ui(void* rootNode, float w, float h) {
    root = rootNode; W = w; H = h;
    P = H * 0.085f; gap = P * 0.12f; Lw = 3 * P + 2 * gap; rx = W - (2 * P + gap) - 20; rxp = rx - (P + gap);
    textOk = !file_exists(g_filesDir + "no_text");
    if (textOk && A.labelCreate && file_exists(g_filesDir + "text_probe")) {
        // the previous run died before its first text finished rendering -> never try again automatically
        textOk = false;
        remove((g_filesDir + "text_probe").c_str());
        write_file(g_filesDir + "no_text", "auto-disabled: the previous run crashed while rendering text");
        blog("[ED] TEXT AUTO-DISABLED (previous run crashed on first text). Delete 'no_text' in the editor folder to try again.");
    }
    if (!textOk) blog("[ED] text disabled (no_text file present)");
    layer = rect(root, 0, 0, W, H, {0, 0, 0, 0}, 5);   // transparent container: the viewport must be able to show the live scene
    A.setVisible(layer, false);
    compute_vp();
    // opaque side panels: the (zoomed) map is hidden under them, so it only shows in the middle
    rect(layer, 0, 0, lx + Lw + P * 0.2f, H, {28, 31, 42, 255}, 4);
    rect(layer, rxp - P * 0.2f, 0, W - (rxp - P * 0.2f), H, {28, 31, 42, 255}, 4);
    // number display + mode button
    rect(layer, lx, H - P * 1.25f, Lw, P, C_PANEL, 6);
    add_btn(lx, H - P * 2.5f, P, P, {120, 60, 200, 255}, ACT_MODE, -1);
    add_btn(lx + (P + gap), H - P * 2.5f, P, P, {150, 90, 40, 255}, ACT_THEME, -1);   // theme selector (cycles through the themes of texture_map.json)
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
    {   // tab column (left of the palette) and the area tools
        for (int k = 0; k < 6; k++) { add_btn(rxp, H - P * 1.3f - k * (P + gap), P, P, k == 5 ? Color4B{150, 120, 40, 255} : Color4B{70, 76, 94, 255}, ACT_TAB + k, -1); set_label(ACT_TAB + k, TAB_LBL[k]); }
        add_btn(rxp, H - P * 1.3f - 6 * (P + gap), P, P, {0, 150, 130, 255}, ACT_PICK, -1); set_label(ACT_PICK, "PICK");
        add_btn(rxp, py, P, P, {150, 110, 0, 255}, ACT_RECT, -1); set_label(ACT_RECT, "RECT");
        add_btn(rxp, 20 + P + gap, P, P, {120, 70, 170, 255}, ACT_FILL, -1); set_label(ACT_FILL, "FILL");
        add_btn(rxp, 20, P, P, {60, 90, 130, 255}, ACT_PALMODE, -1);   // WORLD / ALL palette filter (label set by update_tools_ui)
        update_tools_ui();
    }
    set_status({70, 70, 70, 255});
    refresh_display();
    update_family_btn();
    load_texture_map();
    load_extras();
    update_theme_ui();
    set_msg(texInfo, texKind);
    {   // opaque backdrops of the two side panels (always) and of the viewport (hidden while the live scene shows through)
        compute_vp();
        void* lb = rect(layer, 0, 0, vp.x0, H, C_BG, 0);
        void* rb2 = rect(layer, vp.x1, 0, W - vp.x1, H, C_BG, 0);
        vpBg = rect(layer, vp.x0, 0, vp.x1 - vp.x0, H, C_BG, 0);
        (void)lb; (void)rb2;
    }
}

}  // namespace ed
