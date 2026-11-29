// bfcore.h - OWNER: O (orchestrator). Shared plumbing: logging, file helpers, engine function-pointer table (struct API).
// Everything talks to the game's cocos2d-x 3.16 through function pointers resolved with dlsym (no engine headers).
#pragma once
#include "bfjson.h"
#include <dlfcn.h>
#include <link.h>
#include <unistd.h>
#include <pthread.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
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
// <app>/files/editor/ - MUST be constructed before any constructor function runs, otherwise the dynamic initializer of this
// std::string runs AFTER bf_init() and silently resets it to "" (this broke saving and the search-path guard in v3.1; found by C).
static std::string g_filesDir __attribute__((init_priority(101)));
static void ensure_files_dir() { if (g_filesDir.empty()) g_filesDir = std::string("/data/data/") + g_pkg + "/files/editor/"; }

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
    if (!f) { blog("[IO] cannot open for writing: %s (errno %d: %s)", path.c_str(), errno, strerror(errno)); return false; }
    f.write(data.data(), (std::streamsize)data.size());
    if (!f) { blog("[IO] write failed: %s (errno %d: %s)", path.c_str(), errno, strerror(errno)); return false; }
    return true;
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
typedef void* (*LabelCreate)(const std::string&, const std::string&, float, const Size&, int, int);  // Label::createWithSystemFont (UNVERIFIED on device)
typedef void* (*SpriteCreateRect)(const std::string&, const Rect&);  // Sprite::create(file, Rect) - Rect in texture-file pixels, origin top-left
typedef void (*SpriteSetRect)(void*, const Rect&);                    // Sprite::setTextureRect(Rect) - frame of a strip (sets the content size to the rect size)
typedef void (*SetScale2)(void*, float, float);                       // Sprite::setScale(sx, sy)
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
    // Sprite overrides of Node setters (use these for Sprites, Node:: ones for LayerColor) + system-font label
    SetPos spSetPos = nullptr; SetScale spSetScale = nullptr; SetVisible spSetVisible = nullptr; LabelCreate labelCreate = nullptr;
    SpriteCreateRect spriteCreateRect = nullptr; SetScale2 spSetScale2 = nullptr; SpriteSetRect spSetTextureRect = nullptr;
};
static API A;
static void* g_dir = nullptr;
static bool g_ready = false;

// mangled form of `const std::string&` (used inside symbol names below)
#define STR "RKNSt6__ndk112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEE"

// Resolve every engine function we use. To use a new engine function: add a typedef + a field in struct API above,
// then add one line here. The mangled name MUST exist in engine_symbols.txt (run check_symbols.py).
static void resolve_api(void* h) {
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
    A.spSetPos = (SetPos)dlsym(h, "_ZN7cocos2d6Sprite11setPositionERKNS_4Vec2E");
    A.spSetScale = (SetScale)dlsym(h, "_ZN7cocos2d6Sprite8setScaleEf");
    A.spSetVisible = (SetVisible)dlsym(h, "_ZN7cocos2d6Sprite10setVisibleEb");
    A.spriteCreateRect = (SpriteCreateRect)dlsym(h, "_ZN7cocos2d6Sprite6createE" STR "RKNS_4RectE");
    A.spSetTextureRect = (SpriteSetRect)dlsym(h, "_ZN7cocos2d6Sprite14setTextureRectERKNS_4RectE");
    A.spSetScale2 = (SetScale2)dlsym(h, "_ZN7cocos2d6Sprite8setScaleEff");
    A.labelCreate = (LabelCreate)dlsym(h, "_ZN7cocos2d5Label20createWithSystemFontE" STR "S9_fRKNS_4SizeENS_14TextHAlignmentENS_14TextVAlignmentE");
}

// Where the always-visible red open/close button sits (design coordinates, bottom-left origin).
// bfed.h's build_ui() sets it so it never overlaps the editor's own buttons; bfeditor.cpp creates the button and tests touches with it.
struct ToggleRect { float x, y, w, h; };
static ToggleRect g_toggle = {10.f, 10.f, 90.f, 90.f};
