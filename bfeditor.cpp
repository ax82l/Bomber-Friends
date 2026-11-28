// BF Editor - step 2: a tappable button.
// Overlay: red square (button) + panel that toggles when the button is tapped.
// Touches are intercepted by patching the GLView touch handlers in the game's vtables.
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
#include <functional>
#include <android/log.h>

struct Color4B { uint8_t r, g, b, a; };
struct Vec2 { float x, y; };
struct Size { float w, h; };
struct Rect { float x, y, w, h; };

static char g_pkg[160] = "com.hyperkani.bomberfriends";

static void blog(const char* fmt, ...) {
    char msg[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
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

// ---------- engine function pointers ----------
typedef void* (*LCCreate)(const Color4B&, float, float);
typedef void (*SetPos)(void*, const Vec2&);
typedef void (*SetNotif)(void*, void*);
typedef void (*AddChild)(void*, void*, int);
typedef void (*SetVisible)(void*, bool);
typedef const Size& (*GetWinSize)(void*);
typedef const Rect& (*GetVP)(void*);
typedef float (*GetScale)(void*);

static SetVisible g_setVisible;
static GetWinSize g_getWin;
static GetVP g_getVP;
static GetScale g_getScaleX, g_getScaleY;
static void* g_dir;
static void* g_panel;
static bool g_panelVisible = false;
static bool g_ready = false;

// button / panel geometry in design (GL, origin bottom-left) coordinates
static const float BTN_X = 10.f, BTN_Y = 10.f, BTN_W = 90.f, BTN_H = 90.f;

// ---------- touch hooks ----------
typedef void (*TouchFn)(void* self, int num, int* ids, float* xs, float* ys);
static TouchFn g_origBegin, g_origMove, g_origEnd, g_origCancel;
static int g_captured = -1000;
static bool g_loggedMapping = false;

static bool to_design(void* view, float px, float py, float* gx, float* gy) {
    if (!g_getVP || !g_getScaleX || !g_getScaleY || !g_getWin || !g_dir) return false;
    const Rect& vp = g_getVP(view);
    float sx = g_getScaleX(view), sy = g_getScaleY(view);
    const Size& ws = g_getWin(g_dir);
    if (sx <= 0.f || sy <= 0.f) return false;
    if (!g_loggedMapping) {
        g_loggedMapping = true;
        blog("mapping: viewport (%.1f,%.1f %.1fx%.1f) scale %.3f,%.3f winSize %.1fx%.1f", vp.x, vp.y, vp.w, vp.h, sx, sy, ws.w, ws.h);
    }
    *gx = (px - vp.x) / sx;
    *gy = ws.h - (py - vp.y) / sy;
    return true;
}

static void filtered_call(TouchFn orig, void* self, int num, int* ids, float* xs, float* ys, int dropId, bool dropAllMatching) {
    int ids2[16]; float xs2[16], ys2[16]; int n = 0;
    for (int i = 0; i < num && n < 16; i++) {
        if (dropAllMatching && ids[i] == dropId) continue;
        ids2[n] = ids[i]; xs2[n] = xs[i]; ys2[n] = ys[i]; n++;
    }
    if (n > 0 && orig) orig(self, n, ids2, xs2, ys2);
}

static void hook_begin(void* self, int num, int* ids, float* xs, float* ys) {
    if (g_ready) {
        for (int i = 0; i < num; i++) {
            float gx, gy;
            if (!to_design(self, xs[i], ys[i], &gx, &gy)) continue;
            if (gx >= BTN_X - 10 && gx <= BTN_X + BTN_W + 10 && gy >= BTN_Y - 10 && gy <= BTN_Y + BTN_H + 10) {
                g_captured = ids[i];
                g_panelVisible = !g_panelVisible;
                if (g_setVisible && g_panel) g_setVisible(g_panel, g_panelVisible);
                blog("BUTTON TAPPED at design (%.1f, %.1f) -> panel %s", gx, gy, g_panelVisible ? "shown" : "hidden");
                filtered_call(g_origBegin, self, num, ids, xs, ys, g_captured, true);
                return;
            }
        }
    }
    if (g_origBegin) g_origBegin(self, num, ids, xs, ys);
}
static void hook_move(void* self, int num, int* ids, float* xs, float* ys) {
    if (g_captured != -1000) { filtered_call(g_origMove, self, num, ids, xs, ys, g_captured, true); return; }
    if (g_origMove) g_origMove(self, num, ids, xs, ys);
}
static void hook_end(void* self, int num, int* ids, float* xs, float* ys) {
    if (g_captured != -1000) {
        int c = g_captured;
        filtered_call(g_origEnd, self, num, ids, xs, ys, c, true);
        for (int i = 0; i < num; i++) if (ids[i] == c) g_captured = -1000;
        return;
    }
    if (g_origEnd) g_origEnd(self, num, ids, xs, ys);
}
static void hook_cancel(void* self, int num, int* ids, float* xs, float* ys) {
    if (g_captured != -1000) {
        int c = g_captured;
        filtered_call(g_origCancel, self, num, ids, xs, ys, c, true);
        for (int i = 0; i < num; i++) if (ids[i] == c) g_captured = -1000;
        return;
    }
    if (g_origCancel) g_origCancel(self, num, ids, xs, ys);
}

// replace every data word equal to `target` inside libMyGame's data segments (the vtable slots)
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
                blog("patched slot at %p", (void*)a);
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
    blog("on_cocos_thread: running");
    LCCreate lcCreate = (LCCreate)sym(h, "_ZN7cocos2d10LayerColor6createERKNS_7Color4BEff");
    SetPos setPos = (SetPos)sym(h, "_ZN7cocos2d4Node11setPositionERKNS_4Vec2E");
    SetNotif setNotif = (SetNotif)sym(h, "_ZN7cocos2d8Director19setNotificationNodeEPNS_4NodeE");
    AddChild addChild = (AddChild)sym(h, "_ZN7cocos2d4Node8addChildEPS0_i");
    g_setVisible = (SetVisible)sym(h, "_ZN7cocos2d4Node10setVisibleEb");
    g_getWin = (GetWinSize)sym(h, "_ZNK7cocos2d8Director10getWinSizeEv");
    g_getVP = (GetVP)sym(h, "_ZNK7cocos2d6GLView15getViewPortRectEv");
    g_getScaleX = (GetScale)sym(h, "_ZNK7cocos2d6GLView9getScaleXEv");
    g_getScaleY = (GetScale)sym(h, "_ZNK7cocos2d6GLView9getScaleYEv");
    g_dir = dir;
    if (!lcCreate || !setPos || !setNotif || !addChild || !g_setVisible || !g_getWin) { blog("missing symbols, abort"); return; }

    const Size& ws = g_getWin(dir);
    blog("design win size: %.1f x %.1f", ws.w, ws.h);

    Color4B clear = {0, 0, 0, 0}, red = {255, 0, 0, 200}, panelCol = {0, 190, 255, 170};
    void* root = lcCreate(clear, 1.f, 1.f);
    void* button = lcCreate(red, BTN_W, BTN_H);
    g_panel = lcCreate(panelCol, 380.f, 230.f);
    if (!root || !button || !g_panel) { blog("create failed"); return; }
    Vec2 pb = {BTN_X, BTN_Y}, pp = {BTN_X + BTN_W + 10.f, BTN_Y};
    setPos(button, pb);
    setPos(g_panel, pp);
    g_setVisible(g_panel, false);
    addChild(root, button, 0);
    addChild(root, g_panel, 1);
    setNotif(dir, root);
    g_ready = true;
    blog("OVERLAY INSTALLED (button + hidden panel)");
}

static void worker() {
    blog("=== BFEditor v2 === worker started, pid %d", (int)getpid());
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

    // touch hooks first (they stay inactive until g_ready)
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
    blog("libbfeditor.so loaded (pkg %s)", g_pkg);
    pthread_t t;
    pthread_create(&t, nullptr, thread_main, nullptr);
    pthread_detach(t);
}
