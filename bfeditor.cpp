// BF Editor - step 1: prove that our library loads inside the game
// and can talk to the game's cocos2d-x engine (header-free, via dlsym).
#include <dlfcn.h>
#include <unistd.h>
#include <pthread.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <functional>
#include <android/log.h>

struct Color4B { uint8_t r, g, b, a; };
struct Vec2 { float x, y; };
struct Size { float w, h; };

static char g_pkg[160] = "com.hyperkani.bomberfriends";

static void blog(const char* fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, "BFEditor", "%s", msg);
    char path[400];
    for (int i = 0; i < 2; i++) {
        if (i == 0) snprintf(path, sizeof(path), "/sdcard/Android/data/%s/files/bfeditor.log", g_pkg);
        else snprintf(path, sizeof(path), "/data/data/%s/files/bfeditor.log", g_pkg);
        FILE* f = fopen(path, "a");
        if (f) { fprintf(f, "%s\n", msg); fclose(f); }
    }
}

static bool readable(const void* p) {
    unsigned char v;
    return mincore((void*)((uintptr_t)p & ~(uintptr_t)0xFFF), 4096, &v) == 0;
}

static void* sym(void* h, const char* name) {
    void* p = dlsym(h, name);
    blog("sym %s -> %p", name, p);
    return p;
}

// runs on the game's own (GL) thread
static void on_cocos_thread(void* h, void* dir) {
    blog("on_cocos_thread: running");
    typedef void* (*LCCreate)(const Color4B&, float, float);
    typedef void (*SetPos)(void*, const Vec2&);
    typedef void (*SetNotif)(void*, void*);
    typedef Size (*GetWinSize)(void*);

    LCCreate lcCreate = (LCCreate)sym(h, "_ZN7cocos2d10LayerColor6createERKNS_7Color4BEff");
    SetPos setPos = (SetPos)sym(h, "_ZN7cocos2d4Node11setPositionERKNS_4Vec2E");
    SetNotif setNotif = (SetNotif)sym(h, "_ZN7cocos2d8Director19setNotificationNodeEPNS_4NodeE");
    GetWinSize getWin = (GetWinSize)sym(h, "_ZNK7cocos2d8Director10getWinSizeEv");
    if (!lcCreate || !setPos || !setNotif) { blog("missing symbols"); return; }

    Color4B red = {255, 0, 0, 200};
    void* layer = lcCreate(red, 90.f, 90.f);
    blog("layer created: %p", layer);
    if (!layer) return;
    Vec2 p = {10.f, 10.f};
    setPos(layer, p);
    setNotif(dir, layer);
    blog("OVERLAY INSTALLED (red square, bottom-left)");

    if (getWin) {
        Size s = getWin(dir);
        blog("win size: %.1f x %.1f", s.w, s.h);
    }
}

static void worker() {
    blog("worker started, pid %d", (int)getpid());
    void* h = nullptr;
    for (int i = 0; i < 120 && !h; i++) {
        h = dlopen("libMyGame.so", RTLD_NOW | RTLD_NOLOAD);
        if (!h) sleep(1);
    }
    if (!h) { blog("libMyGame.so never appeared"); return; }
    blog("libMyGame handle %p", h);
    sleep(15);  // give the game time to create its Director

    typedef void* (*GetInst)();
    GetInst getInst = (GetInst)sym(h, "_ZN7cocos2d8Director11getInstanceEv");
    if (!getInst) return;
    void* dir = getInst();
    blog("Director instance: %p", dir);
    if (!dir) return;

    // find the Scheduler inside the Director: a member pointer whose first word is the Scheduler vtable (+8)
    uintptr_t vt = (uintptr_t)sym(h, "_ZTVN7cocos2d9SchedulerE");
    void* sched = nullptr;
    for (int off = 4; off < 1024 && !sched; off += 4) {
        void* cand = *(void**)((char*)dir + off);
        if (!cand || ((uintptr_t)cand & 3) || (uintptr_t)cand < 0x10000) continue;
        if (!readable(cand)) continue;
        if (*(uintptr_t*)cand == vt + 8) { sched = cand; blog("Scheduler found at Director+%d = %p", off, sched); }
    }
    if (!sched) {
        blog("Scheduler NOT found. Director memory dump:");
        for (int off = 0; off < 256; off += 16) {
            uint32_t* w = (uint32_t*)((char*)dir + off);
            blog("+%03d: %08x %08x %08x %08x", off, w[0], w[1], w[2], w[3]);
        }
        return;
    }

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
