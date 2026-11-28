// BF Editor - step 3: the editor itself (first version).
//  * red square = open/close the editor
//  * number pad + OK = load a level by number; palette = pick a tile; tap/drag on the grid = place; eraser; Save; Restore
//  * saved levels go to <app files>/editor/ and the game is told to look there first
// Header-free: every engine function is resolved with dlsym from the game's own libMyGame.so.
#include "bfjson.h"
#include <dlfcn.h>
#include <link.h>
#include <unistd.h>
#include <pthread.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <functional>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <map>
#include <android/log.h>

struct Color4B { uint8_t r, g, b, a; };
struct Vec2 { float x, y; };
struct Size { float w, h; };
struct Rect { float x, y, w, h; };

static char g_pkg[160] = "com.hyperkani.bomberfriends";
static std::string g_filesDir;  // <app>/files/editor/

static struct timespec g_t0;
static long ms_since_start() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - g_t0.tv_sec) * 1000L + (t.tv_nsec - g_t0.tv_nsec) / 1000000L;
}
static void blog(const char* fmt, ...) {
    char body[640], msg[700];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    snprintf(msg, sizeof(msg), "[%6ldms] %s", ms_since_start(), body);
    __android_log_print(ANDROID_LOG_INFO, "BFEditor", "%s", msg);
    char path[400];
    snprintf(path, sizeof(path), "/data/data/%s/files", g_pkg);
    mkdir(path, 0771);
    snprintf(path, sizeof(path), "/data/data/%s/files/bfeditor.log", g_pkg);
    FILE* f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", msg); fclose(f); }
}

static bool readable(const void* p) {
    unsigned char v;
    return mincore((void*)((uintptr_t)p & ~(uintptr_t)0xFFF), 4096, &v) == 0;
}

static void* sym(void* h, const char* name) {
    void* p = dlsym(h, name);
    if (!p) blog("MISSING symbol %s", name);
    return p;
}

// ---------- small file helpers ----------
static bool file_exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
static void mkdir_p(const std::string& path) {
    for (size_t i = 1; i < path.size(); i++)
        if (path[i] == '/') mkdir(path.substr(0, i).c_str(), 0771);
    mkdir(path.c_str(), 0771);
}
static bool write_file(const std::string& path, const std::string& data) {
    size_t sl = path.find_last_of('/');
    if (sl != std::string::npos) mkdir_p(path.substr(0, sl));
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    return (bool)f;
}

// ---------- engine function pointers ----------
typedef void* (*LCCreate)(const Color4B&, float, float);
typedef void (*SetPos)(void*, const Vec2&);
typedef void (*SetNotif)(void*, void*);
typedef void (*AddChild)(void*, void*, int);
typedef void (*SetVisible)(void*, bool);
typedef void (*RemoveFromParent)(void*, bool);
typedef void (*SetScale)(void*, float);
typedef const Size& (*GetContentSize)(void*);
typedef const Size& (*GetWinSize)(void*);
typedef const Rect& (*GetVP)(void*);
typedef float (*GetScaleF)(void*);
typedef void* (*SpriteCreate)(const std::string&);
typedef void* (*SFCInst)();
typedef void* (*FrameByName)(void*, const std::string&);
typedef void* (*SpriteCreateFrame)(const std::string&);
typedef void* (*FUInst)();
typedef std::string (*FUGetString)(void*, const std::string&);
typedef bool (*FUIsExist)(void*, const std::string&);
typedef void (*FUAddPath)(void*, const std::string&, bool);
typedef void (*FUPurge)(void*);
typedef std::string (*FUWritable)(void*);

struct API {
    LCCreate lcCreate = nullptr; SetPos setPos = nullptr; SetNotif setNotif = nullptr; AddChild addChild = nullptr;
    SetVisible setVisible = nullptr; RemoveFromParent removeFromParent = nullptr; SetScale setScale = nullptr;
    GetContentSize getContentSize = nullptr; GetWinSize getWin = nullptr; GetVP getVP = nullptr;
    GetScaleF getScaleX = nullptr, getScaleY = nullptr;
    SpriteCreate spriteCreate = nullptr; SFCInst sfcInst = nullptr; FrameByName frameByName = nullptr; SpriteCreateFrame spriteCreateFrame = nullptr;
    FUInst fuInst = nullptr; FUGetString fuGetString = nullptr; FUIsExist fuIsExist = nullptr; FUAddPath fuAddPath = nullptr;
    FUPurge fuPurge = nullptr; FUWritable fuWritable = nullptr;
};
static API A;
static void* g_dir = nullptr;
static bool g_ready = false;

// ======================================================================
//                              THE EDITOR
// ======================================================================
namespace ed {

enum { ACT_CLEAR = 10, ACT_LOAD, ACT_MODE, ACT_SAVE, ACT_RESTORE, ACT_ERASER, ACT_PGUP, ACT_PGDN, ACT_PAL = 100 };
struct Btn { float x, y, w, h; int id; };
struct Def { int gid; std::string set, sub, base; };

static const char* LN[5] = {"ground", "tiles", "monsters", "extras_and_items", "tags"};
static const char* SEG[10] = {"abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "acdefg", "abc", "abcdefg", "abcdfg"};
static const int MODES[5] = {0, 2, 4, 5, 6};  // 0 = world levels, others = quest folders

static bool open = false;
static void* root = nullptr;
static void* layer = nullptr;
static void* gridNode = nullptr;
static void* statusNode = nullptr;
static float W = 0, H = 0, P = 0, gap = 0, lx = 20, Lw = 0, rx = 0;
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
static float cell = 0, gx0 = 0, gy0 = 0;

// UI state
static int number = 1, modeI = 0, page = 0, tool = -1;
static bool painting = false;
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
static void* make_tile(const Def* d, float size, float cx, float cy, int z) {
    if (d) {
        void* sp = try_sprite(*d);
        if (sp) {
            float cw = size, ch = size;
            if (A.getContentSize) { const Size& cs = A.getContentSize(sp); cw = cs.w; ch = cs.h; }
            float m = std::max(cw, ch);
            if (m > 1.f && A.setScale) A.setScale(sp, size / m);
            Vec2 p = {cx, cy};
            A.setPos(sp, p);
            A.addChild(layer, sp, z);
            return sp;
        }
    }
    return rect(layer, cx - size / 2, cy - size / 2, size, size, d ? color_for(d->set + d->base) : C_PANEL, z);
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

// ---- grid ----
static void layout_grid() {
    float x0 = lx + Lw + P * 0.4f, x1 = rx - P * 0.4f, y0 = 20, y1 = H - 20;
    cell = std::min((x1 - x0) / GW, (y1 - y0) / GH);
    cell = std::min(cell, P * 1.6f);
    gx0 = x0 + ((x1 - x0) - cell * GW) / 2;
    gy0 = y0 + ((y1 - y0) - cell * GH) / 2;
}
static void refresh_cell(int L, int idx) {
    kill(cellNodes[L][idx]);
    int g = data[L][idx];
    if (!g) return;
    int c = idx % GW, r = idx / GW;
    float cx = gx0 + c * cell + cell / 2, cy = gy0 + (GH - 1 - r) * cell + cell / 2;
    cellNodes[L][idx] = make_tile(def_for(g), cell * 0.95f, cx, cy, 3 + L);
}
static void clear_cells() {
    for (int L = 0; L < 5; L++) { kill_all(cellNodes[L]); }
}
static void rebuild_grid() {
    clear_cells();
    kill(gridNode);
    gridNode = rect(layer, gx0, gy0, cell * GW, cell * GH, {44, 48, 60, 255}, 2);
    for (int L = 0; L < 5; L++) {
        cellNodes[L].assign((size_t)GW * GH, nullptr);
        for (int i = 0; i < GW * GH; i++) if (data[L][i]) refresh_cell(L, i);
    }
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
        void* t = make_tile(&defs[di], P * 0.86f, x + P / 2, y + P / 2, 11);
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
    clear_cells();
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
    layout_grid();
    rebuild_grid();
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
static void act(int id) {
    if (id >= ACT_PAL) {
        size_t di = (size_t)(id - ACT_PAL);
        if (di < defs.size()) { tool = defs[di].gid; build_palette(); }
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
        default:
            if (id >= 0 && id <= 9) { if (number < 10000) number = number * 10 + id; refresh_display(); }
    }
}
static void paint_at(float x, float y) {
    if (tool < 0 || !loaded) return;
    int c = (int)((x - gx0) / cell), rb = (int)((y - gy0) / cell);
    if (x < gx0 || y < gy0 || c < 0 || c >= GW || rb < 0 || rb >= GH) return;
    int r = GH - 1 - rb, idx = r * GW + c;
    if (tool == 0) {
        for (int L = 1; L < 5; L++) if (data[L][idx]) { data[L][idx] = 0; refresh_cell(L, idx); }
        return;
    }
    const Def* d = def_for(tool);
    if (!d) return;
    int L = layer_for_set(d->set);
    if (layerIdx[L] < 0) return;
    if (data[L][idx] != tool) { data[L][idx] = tool; refresh_cell(L, idx); }
}
static bool in_grid(float x, float y) { return loaded && x >= gx0 && x <= gx0 + cell * GW && y >= gy0 && y <= gy0 + cell * GH; }
static void touch_begin(float x, float y) {
    for (auto& b : btns) if (hit(b, x, y)) { act(b.id); return; }
    for (auto& b : palBtns) if (hit(b, x, y)) { act(b.id); return; }
    if (in_grid(x, y)) { painting = true; paint_at(x, y); }
}
static void touch_move(float x, float y) { if (painting) paint_at(x, y); }
static void touch_end() { painting = false; }

static void toggle() {
    open = !open;
    if (A.setVisible && layer) A.setVisible(layer, open);
    blog("[ED] editor %s", open ? "opened" : "closed");
}

static void build_ui(void* rootNode, float w, float h) {
    root = rootNode; W = w; H = h;
    P = H * 0.085f; gap = P * 0.12f; Lw = 3 * P + 2 * gap; rx = W - (2 * P + gap) - 20;
    layer = rect(root, 0, 0, W, H, C_BG, 5);
    A.setVisible(layer, false);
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
    // right-bottom tools: eraser, save / restore, (status)
    add_btn(rx, 20, P, P, {235, 235, 235, 255}, ACT_ERASER, -1);
    { void* bar = rect(layer, rx + P * 0.15f, 20 + P * 0.42f, P * 0.7f, P * 0.16f, {220, 30, 30, 255}, 11); (void)bar; }
    add_btn(rx + P + gap, 20, P, P, {40, 190, 70, 255}, ACT_SAVE, -1);
    add_btn(rx, 20 + P + gap, P, P, {255, 150, 0, 255}, ACT_RESTORE, -1);
    // page buttons
    float py = 20 + 2 * (P + gap) + gap;
    add_btn(rx, py, P * 0.9f, P * 0.9f, {0, 190, 230, 255}, ACT_PGUP, -1);
    add_btn(rx + P + gap, py, P * 0.9f, P * 0.9f, {0, 120, 160, 255}, ACT_PGDN, -1);
    set_status({70, 70, 70, 255});
    refresh_display();
}

}  // namespace ed

// ---------- startup self-tests (log only) ----------
static void run_tests() {
    void* fu = A.fuInst ? A.fuInst() : nullptr;
    if (fu && A.fuWritable) { std::string w = A.fuWritable(fu); blog("[T1] writable path: %s", w.c_str()); }
    if (fu && A.fuGetString && A.fuIsExist) {
        const char* t = "mapfilesworld1/test1/1.json";
        bool ex = A.fuIsExist(fu, t);
        std::string s = ex ? A.fuGetString(fu, t) : std::string();
        blog("[T2] %s exists=%d len=%zu head=%.50s", t, (int)ex, s.size(), s.c_str());
    }
    const char* names[3][2] = {{"", "stone"}, {"", "brickforced"}, {"monsters/", "amppari"}};
    void* sfc = A.sfcInst ? A.sfcInst() : nullptr;
    for (auto& n : names) {
        std::string sub = n[0], base = n[1];
        void* f1 = (sfc && A.frameByName) ? A.frameByName(sfc, base + ".png") : nullptr;
        void* f2 = (sfc && A.frameByName) ? A.frameByName(sfc, base) : nullptr;
        int fe = (fu && A.fuIsExist) ? (int)A.fuIsExist(fu, "images/" + sub + base + ".png") : -1;
        blog("[T3] %s%s: frame(.png)=%p frame=%p file=%d", sub.c_str(), base.c_str(), f1, f2, fe);
    }
}

// ---------- touch hooks ----------
typedef void (*TouchFn)(void* self, int num, int* ids, float* xs, float* ys);
static TouchFn g_origBegin, g_origMove, g_origEnd, g_origCancel;
static std::vector<int> g_cap;
static bool g_loggedMapping = false;
static const float BTN_X = 10.f, BTN_Y = 10.f, BTN_W = 90.f, BTN_H = 90.f;

static bool is_cap(int id) { return std::find(g_cap.begin(), g_cap.end(), id) != g_cap.end(); }
static void rm_cap(int id) { g_cap.erase(std::remove(g_cap.begin(), g_cap.end(), id), g_cap.end()); }

static bool to_design(void* view, float px, float py, float* gx, float* gy) {
    if (!A.getVP || !A.getScaleX || !A.getScaleY || !A.getWin || !g_dir) return false;
    const Rect& vp = A.getVP(view);
    float sx = A.getScaleX(view), sy = A.getScaleY(view);
    const Size& ws = A.getWin(g_dir);
    if (sx <= 0.f || sy <= 0.f) return false;
    if (!g_loggedMapping) {
        g_loggedMapping = true;
        blog("mapping: viewport (%.1f,%.1f %.1fx%.1f) scale %.3f,%.3f winSize %.1fx%.1f", vp.x, vp.y, vp.w, vp.h, sx, sy, ws.w, ws.h);
    }
    *gx = (px - vp.x) / sx;
    *gy = ws.h - (py - vp.y) / sy;
    return true;
}
static void forward_masked(TouchFn orig, void* self, int num, int* ids, float* xs, float* ys, const bool* consume) {
    int ids2[16]; float xs2[16], ys2[16]; int n = 0;
    for (int i = 0; i < num && i < 16; i++) {
        if (consume[i]) continue;
        ids2[n] = ids[i]; xs2[n] = xs[i]; ys2[n] = ys[i]; n++;
    }
    if (n > 0 && orig) orig(self, n, ids2, xs2, ys2);
}
static void hook_begin(void* self, int num, int* ids, float* xs, float* ys) {
    bool consume[16] = {false};
    if (g_ready) {
        for (int i = 0; i < num && i < 16; i++) {
            float gx, gy;
            if (!to_design(self, xs[i], ys[i], &gx, &gy)) continue;
            if (gx >= BTN_X - 10 && gx <= BTN_X + BTN_W + 10 && gy >= BTN_Y - 10 && gy <= BTN_Y + BTN_H + 10) {
                consume[i] = true; g_cap.push_back(ids[i]);
                ed::toggle();
            } else if (ed::open) {
                consume[i] = true; g_cap.push_back(ids[i]);
                ed::touch_begin(gx, gy);
            }
        }
    }
    forward_masked(g_origBegin, self, num, ids, xs, ys, consume);
}
static void hook_move(void* self, int num, int* ids, float* xs, float* ys) {
    bool consume[16] = {false};
    for (int i = 0; i < num && i < 16; i++) if (is_cap(ids[i])) {
        consume[i] = true;
        float gx, gy;
        if (ed::open && to_design(self, xs[i], ys[i], &gx, &gy)) ed::touch_move(gx, gy);
    }
    forward_masked(g_origMove, self, num, ids, xs, ys, consume);
}
static void hook_end_common(TouchFn orig, void* self, int num, int* ids, float* xs, float* ys) {
    bool consume[16] = {false};
    for (int i = 0; i < num && i < 16; i++) if (is_cap(ids[i])) { consume[i] = true; rm_cap(ids[i]); ed::touch_end(); }
    forward_masked(orig, self, num, ids, xs, ys, consume);
}
static void hook_end(void* self, int num, int* ids, float* xs, float* ys) { hook_end_common(g_origEnd, self, num, ids, xs, ys); }
static void hook_cancel(void* self, int num, int* ids, float* xs, float* ys) { hook_end_common(g_origCancel, self, num, ids, xs, ys); }

struct PatchCtx { uintptr_t target, repl; int count; };
static int patch_cb(struct dl_phdr_info* info, size_t, void* data) {
    PatchCtx* c = (PatchCtx*)data;
    if (!info->dlpi_name || !strstr(info->dlpi_name, "libMyGame.so")) return 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD || (ph.p_flags & PF_X) || !(ph.p_flags & PF_R)) continue;
        uintptr_t start = info->dlpi_addr + ph.p_vaddr;
        uintptr_t end = start + ph.p_memsz;
        for (uintptr_t a = (start + 3) & ~(uintptr_t)3; a + 4 <= end; a += 4) {
            if (!readable((void*)a)) { a = ((a | 0xFFF) + 1) - 4; continue; }
            if (*(uintptr_t*)a == c->target) {
                uintptr_t page = a & ~(uintptr_t)0xFFF;
                mprotect((void*)page, 4096, PROT_READ | PROT_WRITE);
                *(uintptr_t*)a = c->repl;
                if (!(ph.p_flags & PF_W)) mprotect((void*)page, 4096, PROT_READ);
                c->count++;
            }
        }
    }
    return 1;
}
static bool hook_slot(void* h, const char* name, void* repl, TouchFn* orig) {
    void* target = sym(h, name);
    if (!target) return false;
    *orig = (TouchFn)target;
    PatchCtx c = {(uintptr_t)target, (uintptr_t)repl, 0};
    dl_iterate_phdr(patch_cb, &c);
    blog("hook %s: %d slot(s) patched", name, c.count);
    return c.count > 0;
}

// ---------- runs on the game's own (GL) thread ----------
#define STR "RKNSt6__ndk112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEE"
static void on_cocos_thread(void* h, void* dir) {
    blog("on_cocos_thread: running");
    A.lcCreate = (LCCreate)sym(h, "_ZN7cocos2d10LayerColor6createERKNS_7Color4BEff");
    A.setPos = (SetPos)sym(h, "_ZN7cocos2d4Node11setPositionERKNS_4Vec2E");
    A.setNotif = (SetNotif)sym(h, "_ZN7cocos2d8Director19setNotificationNodeEPNS_4NodeE");
    A.addChild = (AddChild)sym(h, "_ZN7cocos2d4Node8addChildEPS0_i");
    A.setVisible = (SetVisible)sym(h, "_ZN7cocos2d4Node10setVisibleEb");
    A.removeFromParent = (RemoveFromParent)sym(h, "_ZN7cocos2d4Node26removeFromParentAndCleanupEb");
    A.setScale = (SetScale)sym(h, "_ZN7cocos2d4Node8setScaleEf");
    A.getContentSize = (GetContentSize)sym(h, "_ZNK7cocos2d4Node14getContentSizeEv");
    A.getWin = (GetWinSize)sym(h, "_ZNK7cocos2d8Director10getWinSizeEv");
    A.getVP = (GetVP)sym(h, "_ZNK7cocos2d6GLView15getViewPortRectEv");
    A.getScaleX = (GetScaleF)sym(h, "_ZNK7cocos2d6GLView9getScaleXEv");
    A.getScaleY = (GetScaleF)sym(h, "_ZNK7cocos2d6GLView9getScaleYEv");
    A.spriteCreate = (SpriteCreate)dlsym(h, "_ZN7cocos2d6Sprite6createE" STR);
    A.sfcInst = (SFCInst)dlsym(h, "_ZN7cocos2d16SpriteFrameCache11getInstanceEv");
    A.frameByName = (FrameByName)dlsym(h, "_ZN7cocos2d16SpriteFrameCache20getSpriteFrameByNameE" STR);
    A.spriteCreateFrame = (SpriteCreateFrame)dlsym(h, "_ZN7cocos2d6Sprite25createWithSpriteFrameNameE" STR);
    A.fuInst = (FUInst)sym(h, "_ZN7cocos2d9FileUtils11getInstanceEv");
    A.fuGetString = (FUGetString)sym(h, "_ZN7cocos2d9FileUtils17getStringFromFileE" STR);
    A.fuIsExist = (FUIsExist)sym(h, "_ZNK7cocos2d9FileUtils11isFileExistE" STR);
    A.fuAddPath = (FUAddPath)sym(h, "_ZN7cocos2d9FileUtils13addSearchPathE" "RKNSt6__ndk112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEEb");
    A.fuPurge = (FUPurge)sym(h, "_ZN7cocos2d9FileUtils18purgeCachedEntriesEv");
    A.fuWritable = (FUWritable)dlsym(h, "_ZNK7cocos2d16FileUtilsAndroid15getWritablePathEv");
    g_dir = dir;
    if (!A.lcCreate || !A.setPos || !A.setNotif || !A.addChild || !A.setVisible || !A.removeFromParent || !A.getWin) { blog("missing core symbols, abort"); return; }

    const Size& ws = A.getWin(dir);
    blog("design win size: %.1f x %.1f", ws.w, ws.h);

    Color4B clear = {0, 0, 0, 0}, red = {255, 0, 0, 200};
    void* root = A.lcCreate(clear, 1.f, 1.f);
    void* button = A.lcCreate(red, BTN_W, BTN_H);
    if (!root || !button) { blog("create failed"); return; }
    Vec2 pb = {BTN_X, BTN_Y};
    A.setPos(button, pb);
    A.addChild(root, button, 10);
    ed::build_ui(root, ws.w, ws.h);
    A.setNotif(dir, root);
    run_tests();
    g_ready = true;
    blog("EDITOR READY (tap the red square)");
}

static void worker() {
    blog("=== BFEditor v3.1 === worker started, pid %d", (int)getpid());
    void* h = nullptr;
    for (int i = 0; i < 120 && !h; i++) {
        h = dlopen("libMyGame.so", RTLD_NOW | RTLD_NOLOAD);
        if (!h) sleep(1);
    }
    if (!h) { blog("libMyGame.so never appeared"); return; }
    sleep(15);  // give the game time to create its Director

    typedef void* (*GetInst)();
    GetInst getInst = (GetInst)sym(h, "_ZN7cocos2d8Director11getInstanceEv");
    if (!getInst) return;
    void* dir = getInst();
    blog("Director instance: %p", dir);
    if (!dir) return;

    uintptr_t vt = (uintptr_t)sym(h, "_ZTVN7cocos2d9SchedulerE");
    void* sched = nullptr;
    for (int off = 4; off < 1024 && !sched; off += 4) {
        void* cand = *(void**)((char*)dir + off);
        if (!cand || ((uintptr_t)cand & 3) || (uintptr_t)cand < 0x10000) continue;
        if (!readable(cand)) continue;
        if (*(uintptr_t*)cand == vt + 8) sched = cand;
    }
    if (!sched) { blog("Scheduler NOT found"); return; }

    hook_slot(h, "_ZN7cocos2d6GLView18handleTouchesBeginEiPiPfS2_", (void*)hook_begin, &g_origBegin);
    hook_slot(h, "_ZN7cocos2d6GLView17handleTouchesMoveEiPiPfS2_", (void*)hook_move, &g_origMove);
    hook_slot(h, "_ZN7cocos2d6GLView16handleTouchesEndEiPiPfS2_", (void*)hook_end, &g_origEnd);
    hook_slot(h, "_ZN7cocos2d6GLView19handleTouchesCancelEiPiPfS2_", (void*)hook_cancel, &g_origCancel);

    typedef void (*Perform)(void*, std::function<void()>);
    Perform perform = (Perform)sym(h, "_ZN7cocos2d9Scheduler28performFunctionInCocosThreadENSt6__ndk18functionIFvvEEE");
    if (!perform) return;
    perform(sched, [h, dir]() { on_cocos_thread(h, dir); });
    blog("scheduled function on cocos thread");
}

static void* thread_main(void*) { worker(); return nullptr; }


// ---------- early "look in our folder first" guard ----------
typedef const std::vector<std::string>& (*FUGetSP)(void*);
static void* guard_main(void*) {
    void* h = nullptr;
    for (int i = 0; i < 1200 && !h; i++) { h = dlopen("libMyGame.so", RTLD_NOW | RTLD_NOLOAD); if (!h) usleep(100000); }
    if (!h) { blog("[GUARD] libMyGame.so never appeared"); return nullptr; }
    void** pFU = (void**)dlsym(h, "_ZN7cocos2d9FileUtils17s_sharedFileUtilsE");
    FUAddPath addP = (FUAddPath)dlsym(h, "_ZN7cocos2d9FileUtils13addSearchPathE" STR "b");
    FUGetSP getSP = (FUGetSP)dlsym(h, "_ZNK7cocos2d9FileUtils14getSearchPathsEv");
    FUPurge purge = (FUPurge)dlsym(h, "_ZN7cocos2d9FileUtils18purgeCachedEntriesEv");
    blog("[GUARD] symbols: sharedFileUtils=%p addSearchPath=%p getSearchPaths=%p purge=%p", (void*)pFU, (void*)addP, (void*)getSP, (void*)purge);
    if (!pFU || !addP || !getSP) return nullptr;
    int adds = 0;
    bool seen = false;
    for (long i = 0;; i++) {
        usleep(i < 1200 ? 50000 : 1000000);  // every 50 ms for the first minute, then every second
        void* fu = *pFU;
        if (!fu || !readable(fu)) continue;
        if (!seen) { seen = true; blog("[GUARD] game's FileUtils exists"); usleep(150000); }
        const std::vector<std::string>& v = getSP(fu);
        if (v.empty() || v.front() != g_filesDir) {
            if (adds < 30) {
                bool again = !v.empty();
                addP(fu, g_filesDir, true);
                if (purge) purge(fu);
                adds++;
                blog("[GUARD] search path %s (#%d, %zu paths now)", again ? "RE-ADDED" : "added", adds, getSP(fu).size());
            }
        }
    }
    return nullptr;
}

__attribute__((constructor)) static void bf_init() {
    FILE* f = fopen("/proc/self/cmdline", "r");
    if (f) {
        char buf[160] = {0};
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        buf[n] = 0;
        char* c = strchr(buf, ':');
        if (c) *c = 0;
        if (strncmp(buf, "com.", 4) == 0) { strncpy(g_pkg, buf, sizeof(g_pkg) - 1); g_pkg[sizeof(g_pkg) - 1] = 0; }
    }
    clock_gettime(CLOCK_MONOTONIC, &g_t0);
    g_filesDir = std::string("/data/data/") + g_pkg + "/files/editor/";
    mkdir_p(g_filesDir);
    blog("libbfeditor.so loaded (pkg %s, v3.1)", g_pkg);
    pthread_t t, g;
    pthread_create(&g, nullptr, guard_main, nullptr);
    pthread_detach(g);
    pthread_create(&t, nullptr, thread_main, nullptr);
    pthread_detach(t);
}
