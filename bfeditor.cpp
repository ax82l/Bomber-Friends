// bfeditor.cpp - OWNER: O (orchestrator). Entry point of libbfeditor.so: startup, symbol resolution, touch hooks, search-path guard.
// UI/editor logic lives in bfed.h (owner: C). Shared plumbing lives in bfcore.h.
#include "bfcore.h"
#include "bfed.h"
#include "bfed_live.h"
#include <atomic>
#include <cmath>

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
            if (gx >= g_toggle.x - 10 && gx <= g_toggle.x + g_toggle.w + 10 && gy >= g_toggle.y - 10 && gy <= g_toggle.y + g_toggle.h + 10) {
                consume[i] = true; g_cap.push_back(ids[i]);
                ed::toggle();
            } else if (ed::open) {
                consume[i] = true; g_cap.push_back(ids[i]);
                ed::touch_begin(ids[i], gx, gy);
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
        if (ed::open && to_design(self, xs[i], ys[i], &gx, &gy)) ed::touch_move(ids[i], gx, gy);
    }
    forward_masked(g_origMove, self, num, ids, xs, ys, consume);
}
static void hook_end_common(TouchFn orig, void* self, int num, int* ids, float* xs, float* ys) {
    bool consume[16] = {false};
    for (int i = 0; i < num && i < 16; i++) if (is_cap(ids[i])) { consume[i] = true; ed::touch_end(ids[i]); rm_cap(ids[i]); }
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


// ---------- LIVE-ENGINE, stage 1: start a REAL campaign level with the game's own engine and freeze it ----------
// Safety design (report B-L1): while live mode is on, GameLayer::update is REPLACED by live_update, so the stock update never runs
// (no model stepping, no checkForEndConditions -> no progress writes). The level end dialogs are therefore unreachable.
struct LiveApi {
    void* (*createCampaign)(int);
    void* (*kaniInst)();
    void (*replaceScreen)(void*, void*, bool);
    void* (*gsInst)(bool);
    void* (*gsGetModel)(void*);
    void* (*gmGetLayer)(void*);
    void (*glPause)(void*);
    void (*glResume)(void*);
    void* (*gmSP)(void*);
    void* (*spMonsters)(void*);
    void (*spCreateMon)(void*, void*, void*, int, int);
    void (*spRemoveMon)(void*, void*);
    void* (*mcTile)(void*);
    int (*mcType)(void*);
    void (*mcNormalAnim)(void*);
    bool (*monByName)(std::string, int&);
    void (*tSetTag)(void*, int);
    int (*gmState)(void*);
    unsigned (*gmW)(void*);
    unsigned (*gmH)(void*);
    int (*gmTileType)(void*);
    float (*glZoom)(void*);
    void* (*gmTileOrNull)(void*, unsigned, unsigned);
    int (*tState)(void*);
    int (*tItem)(void*);
    int (*tMon)(void*);
    int (*tTag)(void*);
    void (*tSetState)(void*, int, bool, bool, int);
    void (*tSetStateInit)(void*, int);
    void (*tSetItem)(void*, int, bool);
    void (*glRecreateItem)(void*, unsigned, unsigned);
    void* (*glGetUI)(void*);
    void (*uiFadeOut)(void*, float, bool);
    void (*uiFadeIn)(void*, float);
    void (*nodeSetVisible)(void*, bool);
    std::string (*monName)(int);
    void* (*glMapRoot)(void*);
    void* (*nParent)(void*);
    float (*nPosX)(void*);
    float (*nPosY)(void*);
    float (*nScX)(void*);
    float (*nScY)(void*);
    void (*nSetPos)(void*, float, float);
    void (*nSetScale)(void*, float);
    struct V2 { float x, y; };
    // cocos2d::Vec2 has a user-provided copy constructor, so the game takes it BY INVISIBLE REFERENCE when passed by value: this type copies that ABI
    struct V2v { float x, y; V2v(float a, float b) : x(a), y(b) {} V2v(const V2v& o) : x(o.x), y(o.y) {} };
    V2 (*glTileToScreen)(void*, V2v);
    V2 (*glScreenToTile)(void*, V2v);
    V2 (*nToWorld)(void*, const V2&);
    std::string (*itemName)(int);
    void (*glSync)(void*, float);
    void (*glUpdateOrig)(void*, float);
    bool ready = false, hooked = false;
};
static LiveApi L;
static std::atomic<int> g_liveMode(0);   // 0 off (stock behaviour), 1 starting, 2 frozen
static void* g_liveH = nullptr;
static void* g_liveGm = nullptr;   // GameModel / GameLayer of the frozen scene (valid only while g_liveMode == 2)
static void* g_liveGl = nullptr;
static std::atomic<void*> g_liveSched(nullptr);   // set LAST (after g_perform): the guard thread waits for it
typedef void (*PerformFn)(void*, std::function<void()>);
static PerformFn g_perform = nullptr;

static void live_update(void* self, float dt) {
    int m = g_liveMode.load();
    if (m == 0) { if (L.glUpdateOrig) L.glUpdateOrig(self, dt); return; }
    if (m == 2 && L.glSync) L.glSync(self, 0.0f);   // sprites follow the model; nothing else runs
}

static bool live_resolve(void* h) {
    if (L.ready) return true;
    L.createCampaign = (void* (*)(int))sym(h, "_ZN7Factory24createGameScreenCampaignEi");
    L.kaniInst = (void* (*)())sym(h, "_ZN9KaniScene11getInstanceEv");
    L.replaceScreen = (void (*)(void*, void*, bool))sym(h, "_ZN9KaniScene24replaceTopmostKaniScreenEP14KaniScreenBaseb");
    L.gsInst = (void* (*)(bool))sym(h, "_ZN10GameScreen11getInstanceEb");
    L.gsGetModel = (void* (*)(void*))sym(h, "_ZN10GameScreen12getGameModelEv");
    L.gmGetLayer = (void* (*)(void*))sym(h, "_ZN9GameModel12getGameLayerEv");
    L.glPause = (void (*)(void*))sym(h, "_ZN9GameLayer9pauseGameEv");
    L.gmSP = (void* (*)(void*))sym(h, "_ZN9GameModel15getSPControllerEv");
    L.spMonsters = (void* (*)(void*))sym(h, "_ZNK20SingleplayController11getMonstersEv");
    L.spCreateMon = (void (*)(void*, void*, void*, int, int))sym(h, "_ZN20SingleplayController23createMonsterToTileImplEP9GameLayerP9ModelTile11MonsterTypei");
    L.spRemoveMon = (void (*)(void*, void*))sym(h, "_ZN20SingleplayController29removeMonsterFromListIfExistsEP11MonsterChar");
    L.mcTile = (void* (*)(void*))sym(h, "_ZN11MonsterChar7getTileEv");
    L.mcType = (int (*)(void*))sym(h, "_ZN11MonsterChar14getMonsterTypeEv");
    L.mcNormalAnim = (void (*)(void*))sym(h, "_ZN11MonsterChar18setNormalAnimationEv");
    L.monByName = (bool (*)(std::string, int&))sym(h, "_Z21tryToGetMonsterByNameNSt6__ndk112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEEER11MonsterType");
    L.tSetTag = (void (*)(void*, int))sym(h, "_ZN9ModelTile12setLinkedTagEi");
    L.glResume = (void (*)(void*))sym(h, "_ZN9GameLayer10resumeGameEv");
    L.gmState = (int (*)(void*))sym(h, "_ZN9GameModel12getGameStateEv");
    L.gmW = (unsigned (*)(void*))sym(h, "_ZN9GameModel11getMapWidthEv");
    L.gmH = (unsigned (*)(void*))sym(h, "_ZN9GameModel12getMapHeightEv");
    L.gmTileType = (int (*)(void*))sym(h, "_ZN9GameModel11getTileTypeEv");
    L.glZoom = (float (*)(void*))sym(h, "_ZN9GameLayer12getZoomLevelEv");
    L.glSync = (void (*)(void*, float))sym(h, "_ZN9GameLayer33updateTileSpritesAccordingToModelEf");
    L.gmTileOrNull = (void* (*)(void*, unsigned, unsigned))sym(h, "_ZN9GameModel27getTileForCoordinatesOrNULLEjj");
    L.tState = (int (*)(void*))sym(h, "_ZNK9ModelTile12getTileStateEv");
    L.tItem = (int (*)(void*))sym(h, "_ZNK9ModelTile11getTileItemEv");
    L.tMon = (int (*)(void*))sym(h, "_ZNK9ModelTile19getMonsterTypeIfAnyEv");
    L.tTag = (int (*)(void*))sym(h, "_ZNK9ModelTile12getLinkedTagEv");
    L.tSetState = (void (*)(void*, int, bool, bool, int))sym(h, "_ZN9ModelTile12setTileStateE9TileStatebbi");
    L.tSetStateInit = (void (*)(void*, int))sym(h, "_ZN9ModelTile16setTileStateInitE9TileState");
    L.tSetItem = (void (*)(void*, int, bool))sym(h, "_ZN9ModelTile11setTileItemE8TileItemb");
    L.glRecreateItem = (void (*)(void*, unsigned, unsigned))sym(h, "_ZN9GameLayer25recreateItemSpriteForTileEjj");
    L.glGetUI = (void* (*)(void*))sym(h, "_ZN9GameLayer9getGameUIEv");
    L.uiFadeOut = (void (*)(void*, float, bool))sym(h, "_ZN16GameUISingleplay9fadeUIOutEfb");
    L.uiFadeIn = (void (*)(void*, float))sym(h, "_ZN16GameUISingleplay8fadeUIInEf");
    L.nodeSetVisible = (void (*)(void*, bool))sym(h, "_ZN7cocos2d4Node10setVisibleEb");
    L.monName = (std::string (*)(int))sym(h, "_Z14getMonsterName11MonsterType");
    L.itemName = (std::string (*)(int))sym(h, "_Z23getDebugNameForTileItem8TileItem");
    L.glMapRoot = (void* (*)(void*))sym(h, "_ZN9GameLayer14getMapRootNodeEv");
    L.nParent = (void* (*)(void*))sym(h, "_ZN7cocos2d4Node9getParentEv");
    L.nPosX = (float (*)(void*))sym(h, "_ZNK7cocos2d4Node12getPositionXEv");
    L.nPosY = (float (*)(void*))sym(h, "_ZNK7cocos2d4Node12getPositionYEv");
    L.nScX = (float (*)(void*))sym(h, "_ZNK7cocos2d4Node9getScaleXEv");
    L.nScY = (float (*)(void*))sym(h, "_ZNK7cocos2d4Node9getScaleYEv");
    L.nSetPos = (void (*)(void*, float, float))sym(h, "_ZN7cocos2d4Node11setPositionEff");
    L.nSetScale = (void (*)(void*, float))sym(h, "_ZN7cocos2d4Node8setScaleEf");
    L.nToWorld = (LiveApi::V2 (*)(void*, const LiveApi::V2&))sym(h, "_ZNK7cocos2d4Node19convertToWorldSpaceERKNS_4Vec2E");
    L.glTileToScreen = (LiveApi::V2 (*)(void*, LiveApi::V2v))sym(h, "_ZN9GameLayer41convertTileCoordinatesToScreenCoordinatesEN7cocos2d4Vec2E");
    L.glScreenToTile = (LiveApi::V2 (*)(void*, LiveApi::V2v))sym(h, "_ZN9GameLayer46convertScreenCoordinatesToWholeTileCoordinatesEN7cocos2d4Vec2E");
    L.ready = L.glTileToScreen && L.glScreenToTile && L.glMapRoot && L.nParent && L.nPosX && L.nPosY && L.nScX && L.nScY && L.nSetPos && L.nSetScale && L.nToWorld && L.glGetUI && L.uiFadeOut && L.uiFadeIn && L.nodeSetVisible && L.monName && L.itemName && L.tSetState && L.tSetStateInit && L.tSetItem && L.glRecreateItem && L.gmTileOrNull && L.tState && L.tItem && L.tMon && L.tTag && L.createCampaign && L.kaniInst && L.replaceScreen && L.gsInst && L.gsGetModel && L.gmGetLayer && L.glPause && L.glResume && L.gmSP && L.spMonsters && L.spCreateMon && L.spRemoveMon && L.mcTile && L.mcType && L.mcNormalAnim && L.monByName && L.tSetTag && L.gmState && L.gmW && L.gmH && L.gmTileType && L.glZoom && L.glSync;
    return L.ready;
}

static void live_calibrate();
static void live_poll(int tries) {   // runs on the cocos thread, once per frame, until the new GameScreen has a model and a layer
    void* gs = L.gsInst(false);
    // GameScreen+620 is the GameLayer* (INFERRED by B): do not call getGameModel() before it is set
    void* glRaw = (gs && readable((char*)gs + 620)) ? *(void**)((char*)gs + 620) : nullptr;
    void* gm = glRaw ? L.gsGetModel(gs) : nullptr;
    void* gl = gm ? L.gmGetLayer(gm) : nullptr;
    if (!gl) {
        if (tries > 0) g_perform(g_liveSched, [tries]() { live_poll(tries - 1); });
        else { blog("[LIVE] timeout: no GameLayer after the screen was created (gs=%p raw=%p gm=%p)", gs, glRaw, gm); g_liveMode = 0; }
        return;
    }
    int before = L.gmState(gm);
    L.glPause(gl);
    int after = L.gmState(gm);
    g_liveMode = 2;
    g_liveGm = gm; g_liveGl = gl;
    live_calibrate();
    ed::live_ready();
    blog("[LIVE] FROZEN: gs=%p gm=%p gl=%p state %d -> %d, map %ux%u, tiletype %d, zoom %.3f", gs, gm, gl, before, after, L.gmW(gm), L.gmH(gm), L.gmTileType(gm), L.glZoom(gl));
}

// stage 2, READ ONLY: one line per row y (0 = first row of the model), cells "state:item:monster:tag" separated by spaces
static void live_dump() {
    if (g_liveMode.load() != 2 || !g_liveGm || !L.ready) { blog("[LIVE] dump: nothing frozen (start a level first)"); return; }
    unsigned w = L.gmW(g_liveGm), h = L.gmH(g_liveGm);
    if (w == 0 || h == 0 || w > 200 || h > 200) { blog("[LIVE] dump: odd map size %ux%u, abort", w, h); return; }
    std::string out = "# w=" + std::to_string(w) + " h=" + std::to_string(h) + " tiletype=" + std::to_string(L.gmTileType(g_liveGm)) + " (cells: state:item:monster:tag; '-' = no tile)\n";
    int nulls = 0;
    for (unsigned y = 0; y < h; y++) {
        for (unsigned x = 0; x < w; x++) {
            void* t = L.gmTileOrNull(g_liveGm, x, y);
            if (!t) { out += x ? " -" : "-"; nulls++; continue; }
            char b[64];
            snprintf(b, sizeof b, "%s%d:%d:%d:%d", x ? " " : "", L.tState(t), L.tItem(t), L.tMon(t), L.tTag(t));
            out += b;
        }
        out += "\n";
    }
    write_file(g_filesDir + "live_grid.txt", out);
    blog("[LIVE] dump written: %ux%u cells, %d without tile -> %slive_grid.txt", w, h, nulls, g_filesDir.c_str());
}

// stage 3: change ONE cell of the frozen scene; our frozen update syncs the sprites every frame, so the picture follows by itself
static void live_set(const live::Cmd& c) {
    if (g_liveMode.load() != 2 || !g_liveGm || !g_liveGl || !L.ready) { blog("[LIVE] set: nothing frozen (start a level first)"); return; }
    unsigned w = L.gmW(g_liveGm), h = L.gmH(g_liveGm);
    if ((unsigned)c.x >= w || (unsigned)c.y >= h) { blog("[LIVE] set: cell (%d,%d) is outside the %ux%u map", c.x, c.y, w, h); return; }
    void* t = L.gmTileOrNull(g_liveGm, (unsigned)c.x, (unsigned)c.y);
    if (!t) { blog("[LIVE] set: no tile at (%d,%d)", c.x, c.y); return; }
    int s0 = L.tState(t), i0 = L.tItem(t);
    if (c.item) { L.tSetItem(t, c.v, true); L.glRecreateItem(g_liveGl, (unsigned)c.x, (unsigned)c.y); }
    else if (c.init) L.tSetStateInit(t, c.v);
    else L.tSetState(t, c.v, true, false, -1);   // B-L2-c: (true,false,-1) writes tile+192 AND vars+0; Init is (true,true,-1) and skips vars+0
    blog("[LIVE] %s (%d,%d): state %d -> %d (wanted %d), item %d -> %d (wanted %s)", c.item ? "item" : c.init ? "seti" : "set", c.x, c.y, s0, L.tState(t), c.item ? s0 : c.v, i0, L.tItem(t), c.item ? std::to_string(c.v).c_str() : "-");
}

// visible demos: itemall ITEM (on every floor cell) / repl FROM TO (every cell of state FROM becomes TO)
static void live_all(const live::Cmd& c) {
    if (g_liveMode.load() != 2 || !g_liveGm || !g_liveGl || !L.ready) { blog("[LIVE] all: nothing frozen (start a level first)"); return; }
    unsigned w = L.gmW(g_liveGm), h = L.gmH(g_liveGm);
    if (w == 0 || h == 0 || w > 200 || h > 200) return;
    int n = 0;
    for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < w; x++) {
        void* t = L.gmTileOrNull(g_liveGm, x, y);
        if (!t) continue;
        if (c.itemAll && L.tState(t) == 1) { L.tSetItem(t, c.v, true); L.glRecreateItem(g_liveGl, x, y); n++; }
        else if (c.repl && L.tState(t) == c.x) { L.tSetState(t, c.v, true, false, -1); n++; }
    }
    if (c.itemAll) blog("[LIVE] itemall %d: %d floor cells changed", c.v, n);
    else blog("[LIVE] repl %d -> %d: %d cells changed", c.x, c.v, n);
}

// the game HUD (stats, goals, pause, zoom, joystick, bomb button): level 1 = fadeUIOut, 2 = setVisible(false) on the GameUI node, 3 = both, 0 = restore
static void live_hud(int mode) {
    if (!g_liveGl || !L.ready) { blog("[LIVE] hud: nothing frozen (start a level first)"); return; }
    void* ui = L.glGetUI(g_liveGl);
    if (!ui) { blog("[LIVE] hud: GameLayer has no GameUI"); return; }
    if (mode == 0) { L.uiFadeIn(ui, 0.0f); L.nodeSetVisible(ui, true); blog("[LIVE] hud %p: shown again", ui); return; }
    if (mode & 1) L.uiFadeOut(ui, 0.0f, false);
    if (mode & 2) L.nodeSetVisible(ui, false);
    blog("[LIVE] hud %p: mode %d (1 = fade out, 2 = setVisible false)", ui, mode);
}

// camera calibration: where is the map root node, and where do its local points land on the screen (design coordinates)?
static void live_cam(const live::Cmd& c) {
    if (g_liveMode.load() != 2 || !g_liveGl || !L.ready) { blog("[LIVE] cam: nothing frozen (start a level first)"); return; }
    void* root = L.glMapRoot(g_liveGl);
    if (!root) { blog("[LIVE] cam: GameLayer has no map root node"); return; }
    if (c.camSet) { L.nSetPos(root, c.fx, c.fy); L.nSetScale(root, c.fs); }
    LiveApi::V2 o = L.nToWorld(root, LiveApi::V2{0.f, 0.f}), px = L.nToWorld(root, LiveApi::V2{100.f, 0.f}), py = L.nToWorld(root, LiveApi::V2{0.f, 100.f});
    blog("[LIVE] cam%s: root=%p parent=%p pos=(%.2f,%.2f) scale=(%.4f,%.4f) | local(0,0)->(%.2f,%.2f) local(100,0)->(%.2f,%.2f) local(0,100)->(%.2f,%.2f)",
         c.camSet ? " SET" : "", root, L.nParent(root), L.nPosX(root), L.nPosY(root), L.nScX(root), L.nScY(root), o.x, o.y, px.x, px.y, py.x, py.y);
}

// LIVE camera maths. FOUND ON DEVICE: the game's convertTileCoordinates* functions do NOT follow our changes of the map root node, so we do the maths ourselves.
// Calibration (first frozen frame, camera untouched): game conversion + node probes -> where tile (0,0)'s centre sits in the map root's LOCAL space and the local tile spacing.
struct LiveCal { bool ok = false; float x0 = 0, y0 = 0, dx = 100, dy = -100; };
static LiveCal g_cal;
static float g_cam0x = 0, g_cam0y = 0, g_cam0s = 1;   // the game's own camera (node position and scale) at the first frozen frame
static bool live_xf(void* root, LiveApi::V2& o, float& k) {   // node local -> world: origin and uniform scale (world units per local unit)
    o = L.nToWorld(root, LiveApi::V2{0.f, 0.f});
    LiveApi::V2 p = L.nToWorld(root, LiveApi::V2{100.f, 0.f});
    k = (p.x - o.x) / 100.f;
    return std::fabs(k) > 1e-4f;
}
static LiveApi::V2 live_tile_world(int c, int r) {   // world position of a tile centre with the CURRENT node transform
    LiveApi::V2 o{0, 0}; float k = 1;
    void* root = L.glMapRoot(g_liveGl);
    if (!root || !live_xf(root, o, k)) return LiveApi::V2{0, 0};
    return LiveApi::V2{o.x + k * (g_cal.x0 + c * g_cal.dx), o.y + k * (g_cal.y0 + r * g_cal.dy)};
}
static bool live_world_tile(float x, float y, int& c, int& r) {
    LiveApi::V2 o{0, 0}; float k = 1;
    void* root = g_liveGl ? L.glMapRoot(g_liveGl) : nullptr;
    if (!root || !live_xf(root, o, k) || !g_cal.ok) return false;
    c = (int)std::floor(((x - o.x) / k - g_cal.x0) / g_cal.dx + 0.5f);
    r = (int)std::floor(((y - o.y) / k - g_cal.y0) / g_cal.dy + 0.5f);
    return true;
}
static void live_calibrate() {
    g_cal = LiveCal();
    void* root = L.glMapRoot(g_liveGl);
    if (root) { g_cam0x = L.nPosX(root); g_cam0y = L.nPosY(root); g_cam0s = L.nScX(root); }
    LiveApi::V2 o{0, 0}; float k = 1;
    float gw = (float)L.gmW(g_liveGm), gh = (float)L.gmH(g_liveGm);
    if (!root || !live_xf(root, o, k)) { blog("[LIVE] cal: no map root transform"); return; }
    LiveApi::V2 a = L.glTileToScreen(g_liveGl, LiveApi::V2v(0, 0)), bx = L.glTileToScreen(g_liveGl, LiveApi::V2v(1, 0)), by = L.glTileToScreen(g_liveGl, LiveApi::V2v(0, 1));
    float dx = (bx.x - a.x) / k, dy = (by.y - a.y) / k;
    bool sane = std::fabs(std::fabs(dx) - 100.f) < 4.f && std::fabs(std::fabs(dy) - 100.f) < 4.f && std::fabs(bx.y - a.y) < 1.f && std::fabs(by.x - a.x) < 1.f;
    if (sane) { g_cal.x0 = (a.x - o.x) / k; g_cal.y0 = (a.y - o.y) / k; g_cal.dx = dx; g_cal.dy = dy; }
    else { g_cal.dx = 100.f; g_cal.dy = -100.f; g_cal.x0 = 1427.f - 50.f * gw + 50.f; g_cal.y0 = 100.f * gh - 50.f; }   // FALLBACK from the level-1 screenshot (15x11): grid x 677..2177, y 0..1100 in local units
    g_cal.ok = true;
    blog("[LIVE] cal %s: game conv tile(0,0)=(%.1f,%.1f) (1,0)=(%.1f,%.1f) (0,1)=(%.1f,%.1f) k=%.4f -> local centre of tile (0,0) = (%.1f,%.1f) spacing (%.2f,%.2f)",
         sane ? "from the game" : "FALLBACK", a.x, a.y, bx.x, bx.y, by.x, by.y, k, g_cal.x0, g_cal.y0, g_cal.dx, g_cal.dy);
}
static void live_probe(const live::Cmd& c) {
    if (g_liveMode.load() != 2 || !g_liveGl || !L.ready || !g_cal.ok) { blog("[LIVE] probe: nothing frozen (start a level first)"); return; }
    if (c.tilePos) { LiveApi::V2 r = live_tile_world((int)c.fx, (int)c.fy); blog("[LIVE] tilepos (%d,%d) -> world (%.1f,%.1f)", (int)c.fx, (int)c.fy, r.x, r.y); }
    else { int tc = -1, tr = -1; bool ok = live_world_tile(c.fx, c.fy, tc, tr); blog("[LIVE] touch world (%.1f,%.1f) -> tile (%d,%d) %s", c.fx, c.fy, tc, tr, ok ? "" : "FAILED"); }
}
static void live_fit(const live::Cmd& c) {
    if (g_liveMode.load() != 2 || !g_liveGl || !g_liveGm || !L.ready || !g_cal.ok) { blog("[LIVE] camfit: nothing frozen (start a level first)"); return; }
    void* root = L.glMapRoot(g_liveGl);
    float gw = (float)L.gmW(g_liveGm), gh = (float)L.gmH(g_liveGm);
    if (!root || gw < 1 || gh < 1 || gw > 200 || gh > 200) { blog("[LIVE] camfit: no map root or odd map size"); return; }
    float target = std::min((c.fr - c.fl) / gw, (c.ft - c.fb) / gh), cx = (c.fl + c.fr) / 2, cy = (c.fb + c.ft) / 2;
    LiveApi::V2 o{0, 0}; float k = 1;
    if (!live_xf(root, o, k)) { blog("[LIVE] camfit: no transform"); return; }
    float sc = L.nScX(root), pk = k / sc;                           // pk = the parent's scale (0.9 on the device)
    float want = target / (std::fabs(g_cal.dx) * pk);                // node scale that makes one tile `target` world units wide
    L.nSetScale(root, want);
    float lcx = g_cal.x0 + (gw - 1) / 2.f * g_cal.dx, lcy = g_cal.y0 + (gh - 1) / 2.f * g_cal.dy;   // local centre of the grid
    for (int it = 0; it < 3; it++) {
        if (!live_xf(root, o, k)) return;
        float wx = o.x + k * lcx, wy = o.y + k * lcy;                // where the grid centre is now
        L.nSetPos(root, L.nPosX(root) + (cx - wx) / pk, L.nPosY(root) + (cy - wy) / pk);
    }
    LiveApi::V2 a = live_tile_world(0, 0), b = live_tile_world((int)gw - 1, (int)gh - 1);
    blog("[LIVE] camfit done: tile (0,0)->(%.1f,%.1f) tile (%d,%d)->(%.1f,%.1f) node scale %.4f pos (%.1f,%.1f) target tile %.2f, rect (%.0f,%.0f)-(%.0f,%.0f)",
         a.x, a.y, (int)gw - 1, (int)gh - 1, b.x, b.y, L.nScX(root), L.nPosX(root), L.nPosY(root), target, c.fl, c.fb, c.fr, c.ft);
}

// names straight from the game: MonsterType 0..105 and the TileItem numbers that have a debug name
static void live_names() {
    if (!live_resolve(g_liveH)) { blog("[LIVE] names: missing symbols"); return; }
    std::string out = "# MonsterType ; getMonsterName(i)\n";
    for (int i = 0; i <= 105; i++) out += std::to_string(i) + " ; " + L.monName(i) + "\n";
    out += "# TileItem ; getDebugNameForTileItem(i)  (itemid_N means: no name)\n";
    for (int i = 0; i <= 300; i++) { std::string n = L.itemName(i); if (n.rfind("itemid_", 0) != 0) out += std::to_string(i) + " ; " + n + "\n"; }
    write_file(g_filesDir + "live_names.txt", out);
    blog("[LIVE] names written -> %slive_names.txt (%zu bytes)", g_filesDir.c_str(), out.size());
}

static void live_run(const live::Cmd& c, int tries = 900) {   // runs on the cocos thread
    bool needsFrozen = c.set || c.item || c.dump || c.itemAll || c.repl || c.hud || c.camGet || c.camSet || c.camFit || c.tilePos || c.touch;
    if (needsFrozen && g_liveMode.load() == 1 && tries > 0) {   // the level is still starting: try again next frame
        g_perform(g_liveSched, [c, tries]() { live_run(c, tries - 1); });
        return;
    }
    if (c.camFit) { live_fit(c); return; }
    if (c.tilePos || c.touch) { live_probe(c); return; }
    if (c.camGet || c.camSet) { live_cam(c); return; }
    if (c.names) { live_names(); return; }
    if (c.hud) { live_hud(c.v); return; }
    if (c.itemAll || c.repl) { live_all(c); return; }
    if (c.set || c.item) { live_set(c); return; }
    if (c.dump) { live_dump(); return; }
    if (c.off) { g_liveMode = 0; blog("[LIVE] off: stock GameLayer::update is back (the model stays paused)"); return; }
    if (!live_resolve(g_liveH)) { blog("[LIVE] missing symbols, nothing started"); return; }
    if (!L.hooked) {
        TouchFn orig = nullptr;
        if (!hook_slot(g_liveH, "_ZN9GameLayer6updateEf", (void*)live_update, &orig) || !orig) { blog("[LIVE] could not replace GameLayer::update: REFUSING to start a level (progress safety)"); return; }
        L.glUpdateOrig = (void (*)(void*, float))(void*)orig;
        L.hooked = true;
    }
    g_liveMode = 1;
    blog("[LIVE] starting campaign level %d (replace flag %d)", c.level, (int)c.flag);
    void* scr = L.createCampaign(c.level);
    void* kani = L.kaniInst();
    blog("[LIVE] screen=%p kaniScene=%p", scr, kani);
    if (!scr || !kani) { g_liveMode = 0; blog("[LIVE] null screen or scene, abort"); return; }
    L.replaceScreen(kani, scr, c.flag);
    blog("[LIVE] replaceTopmostKaniScreen returned");
    g_perform(g_liveSched, []() { live_poll(600); });
}

static void* live_watch(void*) {   // polls the command file twice a second; the work itself runs on the cocos thread
    std::string path = g_filesDir + "live_start.txt";
    remove(path.c_str());   // a command left over from an earlier session must never run at game start (the game is not initialised yet)
    sleep(5);
    remove(path.c_str());
    for (;;) {
        usleep(500000);
        if (!file_exists(path)) continue;
        std::string txt;
        if (FILE* f = fopen(path.c_str(), "r")) { char b[64] = {0}; size_t n = fread(b, 1, sizeof(b) - 1, f); fclose(f); txt.assign(b, n); }
        remove(path.c_str());
        live::Cmd c = live::parse_cmd(txt);
        blog("[LIVE] command file: '%s' -> %s", txt.substr(0, 20).c_str(), c.ok ? (c.off ? "off" : c.dump ? "dump" : (c.set || c.item) ? "set cell" : (c.itemAll || c.repl) ? "fill" : c.hud ? "hud" : c.names ? "names" : (c.camGet || c.camSet || c.camFit || c.tilePos || c.touch) ? "camera" : "start") : "unusable (use: <level 1-380> [0|1]  or  off)");
        if (!c.ok || !g_perform || !g_liveSched) continue;
        g_perform(g_liveSched, [c]() { live_run(c); });
    }
    return nullptr;
}

// the editor's view of the live scene (all of this runs on the cocos thread, like the editor itself)
static void live_wire() {
    ed::LH.active = []() { return g_liveMode.load() == 2 && g_liveGm && g_liveGl && L.ready; };
    ed::LH.start = [](int level) { live::Cmd c; c.ok = true; c.level = level; c.flag = true; live_run(c); };
    ed::LH.cell = [](int cx, int cy, int state, int item) {
        if (g_liveMode.load() != 2 || !g_liveGm || !g_liveGl || !L.ready) return;
        void* t = L.gmTileOrNull(g_liveGm, (unsigned)cx, (unsigned)cy);
        if (!t) return;
        if (state >= 0 && L.tState(t) != state) L.tSetState(t, state, true, false, -1);
        if (item >= 0 && L.tItem(t) != item) { L.tSetItem(t, item, true); L.glRecreateItem(g_liveGl, (unsigned)cx, (unsigned)cy); }
    };
    ed::LH.touch = [](float x, float y, int& cx, int& cy) {
        if (g_liveMode.load() != 2 || !g_liveGl || !L.ready) return false;
        return live_world_tile(x, y, cx, cy);
    };
    ed::LH.fit = [](float l, float b, float r, float t) { live::Cmd c; c.ok = c.camFit = true; c.fl = l; c.fb = b; c.fr = r; c.ft = t; live_fit(c); };
    ed::LH.hud = [](bool hide) { live_hud(hide ? 3 : 0); };
    ed::LH.tag = [](int cx, int cy, int tag) {
        if (g_liveMode.load() != 2 || !g_liveGm || !L.ready) return;
        if (void* t = L.gmTileOrNull(g_liveGm, (unsigned)cx, (unsigned)cy)) L.tSetTag(t, tag);
    };
    ed::LH.pan = [](float dx, float dy) {
        void* root = (g_liveMode.load() == 2 && g_liveGl && L.ready) ? L.glMapRoot(g_liveGl) : nullptr;
        LiveApi::V2 o{0, 0}; float k = 1;
        if (!root || !live_xf(root, o, k)) return;
        float pk = k / L.nScX(root);
        L.nSetPos(root, L.nPosX(root) + dx / pk, L.nPosY(root) + dy / pk);
    };
    ed::LH.zoom = [](float cx, float cy, float f) {
        void* root = (g_liveMode.load() == 2 && g_liveGl && L.ready) ? L.glMapRoot(g_liveGl) : nullptr;
        LiveApi::V2 o{0, 0}; float k = 1;
        if (!root || !g_cal.ok || !live_xf(root, o, k) || f < 0.2f || f > 5.f) return;
        float tile = std::fabs(g_cal.dx) * k * f;                                   // tile size in world units after the zoom
        if (tile < 15.f || tile > 500.f) return;
        float lx = (cx - o.x) / k, ly = (cy - o.y) / k, pk = k / L.nScX(root);       // the local point under the fingers
        L.nSetScale(root, L.nScX(root) * f);
        live_xf(root, o, k);
        L.nSetPos(root, L.nPosX(root) + (cx - (o.x + k * lx)) / pk, L.nPosY(root) + (cy - (o.y + k * ly)) / pk);
    };
    ed::LH.monster = [](int cx, int cy, const char* name) {
        if (g_liveMode.load() != 2 || !g_liveGm || !g_liveGl || !L.ready) return;
        void* tile = L.gmTileOrNull(g_liveGm, (unsigned)cx, (unsigned)cy);
        void* sp = L.gmSP(g_liveGm);
        if (!tile || !sp) return;
        int want = -1;
        if (name && *name) { if (!L.monByName(std::string(name), want) || want < 0) { blog("[LIVE] monster '%s' is not a game monster name: nothing spawned", name); return; } }
        auto here = [&](std::vector<void*>& out) {   // monsters standing on this tile (the list is a libc++ std::list: end node at +0, first = end.next, value at node+8)
            out.clear();
            void* lp = L.spMonsters(sp);
            if (!lp || !readable(lp)) return;
            void* n = *(void**)((char*)lp + 4);
            for (int i = 0; n && n != lp && i < 600 && readable(n); i++, n = *(void**)((char*)n + 4)) {
                void* mc = *(void**)((char*)n + 8);
                if (mc && readable(mc) && L.mcTile(mc) == tile) out.push_back(mc);
            }
        };
        std::vector<void*> v; here(v);
        bool kept = false;
        for (void* mc : v) {
            if (want >= 0 && !kept && L.mcType(mc) == want) { kept = true; continue; }
            L.spRemoveMon(sp, mc);               // out of the game's list ...
            L.nodeSetVisible(mc, false);         // ... and invisible (the node is never freed: nothing else can dangle)
            blog("[LIVE] monster removed at (%d,%d)", cx, cy);
        }
        if (want >= 0 && !kept) {
            L.spCreateMon(sp, g_liveGl, tile, want, -1);
            here(v);
            for (void* mc : v) if (L.mcType(mc) == want) L.mcNormalAnim(mc);
            blog("[LIVE] monster '%s' (type %d) added at (%d,%d): %zu on that tile now", name, want, cx, cy, v.size());
        }
    };
    ed::LH.play = [](bool playing) -> bool {
        if (!L.ready || !g_liveGl || !g_liveGm || !g_liveMode.load()) { if (g_liveMode.load() == 0 && !g_liveGl) return false; }
        void* gs = L.gsInst(false);
        void* glRaw = (gs && readable((char*)gs + 620)) ? *(void**)((char*)gs + 620) : nullptr;
        if (!g_liveGl || glRaw != g_liveGl) { g_liveMode = 0; g_liveGl = nullptr; g_liveGm = nullptr; blog("[LIVE] the scene changed (gl %p now %p): live view lost", g_liveGl, glRaw); return false; }
        void* root = L.glMapRoot(g_liveGl);
        if (playing) {
            if (root) { L.nSetScale(root, g_cam0s); L.nSetPos(root, g_cam0x, g_cam0y); }   // the game's own camera again
            g_liveMode = 0;                                                                 // the stock GameLayer::update runs again
            L.glResume(g_liveGl);
            live_hud(0);
            blog("[LIVE] PLAY: scene resumed (state %d)", L.gmState(g_liveGm));
        } else {
            g_liveMode = 2;
            L.glPause(g_liveGl);
            live_hud(3);
            blog("[LIVE] EDIT: scene frozen again (state %d)", L.gmState(g_liveGm));
        }
        return true;
    };
}

// ---------- runs on the game's own (GL) thread ----------
static void on_cocos_thread(void* h, void* dir) {
    ensure_files_dir();
    blog("on_cocos_thread: running");
    resolve_api(h);
    g_dir = dir;
    if (!A.lcCreate || !A.setPos || !A.setNotif || !A.addChild || !A.setVisible || !A.removeFromParent || !A.getWin) { blog("missing core symbols, abort"); return; }

    const Size& ws = A.getWin(dir);
    blog("design win size: %.1f x %.1f", ws.w, ws.h);

    Color4B clear = {0, 0, 0, 0}, red = {255, 0, 0, 200};
    void* root = A.lcCreate(clear, 1.f, 1.f);
    if (!root) { blog("create failed"); return; }
    live_wire();
    ed::build_ui(root, ws.w, ws.h);  // also decides where the red button goes (g_toggle)
    void* button = A.lcCreate(red, g_toggle.w, g_toggle.h);
    if (!button) { blog("create failed"); return; }
    Vec2 pb = {g_toggle.x, g_toggle.y};
    A.setPos(button, pb);
    A.addChild(root, button, 10);
    blog("red button at (%.0f,%.0f)", g_toggle.x, g_toggle.y);
    A.setNotif(dir, root);
    run_tests();
    g_ready = true;
    blog("EDITOR READY (tap the red square)");
}

static void worker() {
    ensure_files_dir();
    blog("=== BFEditor v3.1 === worker started, pid %d", (int)getpid());
    void* h = nullptr;
    for (int i = 0; i < 120 && !h; i++) {
        h = dlopen("libMyGame.so", RTLD_NOW | RTLD_NOLOAD);
        if (!h) sleep(1);
    }
    if (!h) { blog("libMyGame.so never appeared"); return; }
    // the red button used to wait a fixed 15 s; now: wait 5 s, then ask every 0.5 s until the Director has a Scheduler and a valid window size (max 20 s in total)
    typedef void* (*GetInst)();
    GetInst getInst = (GetInst)sym(h, "_ZN7cocos2d8Director11getInstanceEv");
    if (!getInst) return;
    sleep(2);   // was 5 s (a leftover of an old test): the scheduler check below is the real "game is ready" test
    void* dir = nullptr;
    uintptr_t vt = (uintptr_t)sym(h, "_ZTVN7cocos2d9SchedulerE");
    void* sched = nullptr;
    for (int tries = 0; tries < 80 && !sched; tries++) {
        if (tries) usleep(250000);
        dir = getInst();
        if (!dir) continue;
        for (int off = 4; off < 1024 && !sched; off += 4) {
            void* cand = *(void**)((char*)dir + off);
            if (!cand || ((uintptr_t)cand & 3) || (uintptr_t)cand < 0x10000) continue;
            if (!readable(cand)) continue;
            if (*(uintptr_t*)cand == vt + 8) sched = cand;
        }
        blog("Director instance: %p scheduler: %p (try %d)", dir, sched, tries);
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
    g_liveH = h; g_perform = perform; g_liveSched = sched;
    pthread_t lw;
    pthread_create(&lw, nullptr, live_watch, nullptr);
    pthread_detach(lw);
}

static void* thread_main(void*) { worker(); return nullptr; }


// ---------- early "look in our folder first" guard ----------
typedef const std::vector<std::string>& (*FUGetSP)(void*);
static void* guard_main(void*) {
    ensure_files_dir();
    void* h = nullptr;
    for (int i = 0; i < 1200 && !h; i++) { h = dlopen("libMyGame.so", RTLD_NOW | RTLD_NOLOAD); if (!h) usleep(100000); }
    if (!h) { blog("[GUARD] libMyGame.so never appeared"); return nullptr; }
    void** pFU = (void**)dlsym(h, "_ZN7cocos2d9FileUtils17s_sharedFileUtilsE");
    FUAddPath addP = (FUAddPath)dlsym(h, "_ZN7cocos2d9FileUtils13addSearchPathE" STR "b");
    FUGetSP getSP = (FUGetSP)dlsym(h, "_ZNK7cocos2d9FileUtils14getSearchPathsEv");
    FUPurge purge = (FUPurge)dlsym(h, "_ZN7cocos2d9FileUtils18purgeCachedEntriesEv");
    blog("[GUARD] symbols: sharedFileUtils=%p addSearchPath=%p getSearchPaths=%p purge=%p", (void*)pFU, (void*)addP, (void*)getSP, (void*)purge);
    if (!pFU || !addP || !getSP) return nullptr;
    // IMPORTANT (crash found on device, SoundDecoder thread, libstagefright): this thread used to call addSearchPath/purgeCachedEntries itself while the
    // game's own threads were using FileUtils (a data race that corrupts the heap). Now this thread only WAITS; every change of the FileUtils runs
    // on the game's cocos thread through the scheduler (the same thing the game itself does), and only once that scheduler is known.
    static int adds = 0;
    for (long i = 0;; i++) {
        usleep(1000000);
        PerformFn pf = g_perform;
        void* sched = g_liveSched.load();
        if (!sched || !pf) continue;   // before the scheduler exists we touch nothing
        pf(sched, [pFU, addP, getSP, purge]() {
            void* fu = *pFU;
            if (!fu || !readable(fu)) return;
            const std::vector<std::string>& v = getSP(fu);
            if (v.empty() || v.front() != g_filesDir) {
                if (adds < 30) {
                    bool again = !v.empty();
                    addP(fu, g_filesDir, true);
                    if (purge) purge(fu);
                    adds++;
                    blog("[GUARD] search path %s on the cocos thread (#%d, %zu paths now)", again ? "RE-ADDED" : "added", adds, getSP(fu).size());
                }
            }
        });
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
