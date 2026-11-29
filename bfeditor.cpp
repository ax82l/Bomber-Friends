// bfeditor.cpp - OWNER: O (orchestrator). Entry point of libbfeditor.so: startup, symbol resolution, touch hooks, search-path guard.
// UI/editor logic lives in bfed.h (owner: C). Shared plumbing lives in bfcore.h.
#include "bfcore.h"
#include "bfed.h"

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
