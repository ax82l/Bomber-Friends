// bfed_live.h - OWNER: C. PURE part of the LIVE-ENGINE editor, stage 1 (start a REAL level with the game's engine and freeze it).
// The engine part lives in bfeditor.cpp (it needs dlsym + the vtable patcher). Stage 1 is driven by a command file so that no UI is touched:
//   <files>/editor/live_start.txt   content "<level> [<replaceFlag 0|1>]"  -> start that campaign level, frozen   (e.g. "1 0")
//   <files>/editor/live_start.txt   content "off"                         -> give the stock GameLayer::update back
//   <files>/editor/live_start.txt   content "set X Y STATE" / "seti X Y STATE" / "item X Y ITEM" -> (stage 3) change ONE cell of the frozen scene (x = column, y = row from the top)
//   <files>/editor/live_start.txt   content "itemall ITEM" (ITEM on every floor cell) / "repl FROM TO" (all cells of state FROM become TO) -> visible demos
//   <files>/editor/live_start.txt   content "hud N" (0 show, 1 fade out, 2 setVisible(false), 3 both) / "names" (write live_names.txt: monster + item names from the game)
//   <files>/editor/live_start.txt   content "camget" (log the map root node: position, scale, where local points land on screen) / "cam X Y S" (move + scale it)
//   <files>/editor/live_start.txt   content "tilepos X Y" / "touch SX SY" (the game's OWN conversions tile<->screen) / "camfit L B R T" (fit the grid into a rectangle)
//   <files>/editor/live_start.txt   content "dump"                        -> (stage 2, READ ONLY) write the live grid to <files>/editor/live_grid.txt
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>

namespace live {
struct Cmd { bool ok = false; bool off = false; bool dump = false; bool set = false, item = false, init = false, itemAll = false, repl = false, hud = false, names = false, camGet = false, camSet = false, camFit = false, tilePos = false, touch = false;
    float fl = 0, fb = 0, fr = 0, ft = 0;
    float fx = 0, fy = 0, fs = 1; int level = 1; bool flag = false; int x = 0, y = 0, v = 0; };

inline Cmd parse_cmd(const std::string& t) {
    Cmd c;
    size_t a = t.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return c;
    if (t.compare(a, 3, "off") == 0) { c.ok = c.off = true; return c; }
    if (t.compare(a, 7, "camfit ") == 0) {   // camfit L B R T : fit the whole grid into that rectangle (screen/design coordinates, y up)
        float l = 0, b = 0, r = 0, tp = 0;
        if (sscanf(t.c_str() + a + 7, "%f %f %f %f", &l, &b, &r, &tp) != 4 || r - l < 50.f || tp - b < 50.f || l < -5000.f || b < -5000.f || r > 20000.f || tp > 20000.f) return c;
        c.ok = c.camFit = true; c.fl = l; c.fb = b; c.fr = r; c.ft = tp;
        return c;
    }
    if (t.compare(a, 8, "tilepos ") == 0) {   // tilepos X Y : where does the game put tile (X,Y) on the screen?
        float x = 0, y = 0;
        if (sscanf(t.c_str() + a + 8, "%f %f", &x, &y) != 2 || x < -1000.f || x > 1000.f || y < -1000.f || y > 1000.f) return c;
        c.ok = c.tilePos = true; c.fx = x; c.fy = y;
        return c;
    }
    if (t.compare(a, 6, "touch ") == 0) {   // touch SX SY : which tile does the game see under that screen point?
        float x = 0, y = 0;
        if (sscanf(t.c_str() + a + 6, "%f %f", &x, &y) != 2 || x < -5000.f || x > 20000.f || y < -5000.f || y > 20000.f) return c;
        c.ok = c.touch = true; c.fx = x; c.fy = y;
        return c;
    }
    if (t.compare(a, 6, "camget") == 0) { c.ok = c.camGet = true; return c; }
    if (t.compare(a, 4, "cam ") == 0) {   // cam X Y S : put the map root node at (X,Y) with scale S (screen/design coordinates of the parent)
        float x = 0, y = 0, sc = 0;
        if (sscanf(t.c_str() + a + 4, "%f %f %f", &x, &y, &sc) != 3 || sc <= 0.01f || sc > 20.f || x < -20000.f || x > 20000.f || y < -20000.f || y > 20000.f) return c;
        c.ok = c.camSet = true; c.fx = x; c.fy = y; c.fs = sc;
        return c;
    }
    if (t.compare(a, 5, "names") == 0) { c.ok = c.names = true; return c; }
    if (t.compare(a, 4, "hud ") == 0) {   // hud N : 0 = show the game HUD again, 1 = fade it out, 2 = setVisible(false), 3 = both
        int v = -1;
        if (sscanf(t.c_str() + a + 4, "%d", &v) != 1 || v < 0 || v > 3) return c;
        c.ok = c.hud = true; c.v = v;
        return c;
    }
    if (t.compare(a, 4, "dump") == 0) { c.ok = c.dump = true; return c; }
    if (t.compare(a, 4, "set ") == 0 || t.compare(a, 5, "seti ") == 0 || t.compare(a, 5, "item ") == 0) {   // set X Y STATE | seti X Y STATE (Init variant) | item X Y ITEM
        bool isItem = t[a] == 'i' && t[a + 1] == 't', isInit = t[a + 3] == 'i';
        int x = -1, y = -1, v = -1;
        size_t k = t.find(' ', a);
        if (sscanf(t.c_str() + k, "%d %d %d", &x, &y, &v) != 3 || x < 0 || y < 0 || x > 200 || y > 200 || v < 0 || v > 1000) return c;
        c.ok = true; c.set = !isItem; c.item = isItem; c.init = isInit && !isItem; c.x = x; c.y = y; c.v = v;
        return c;
    }
    if (t.compare(a, 8, "itemall ") == 0) {   // itemall ITEM : put ITEM on every floor cell (state 1)
        int v = -1;
        if (sscanf(t.c_str() + a + 8, "%d", &v) != 1 || v < 0 || v > 1000) return c;
        c.ok = c.itemAll = true; c.v = v;
        return c;
    }
    if (t.compare(a, 5, "repl ") == 0) {   // repl FROM TO : every cell of state FROM becomes state TO
        int f = -1, v = -1;
        if (sscanf(t.c_str() + a + 5, "%d %d", &f, &v) != 2 || f < 0 || f > 1000 || v < 0 || v > 1000) return c;
        c.ok = c.repl = true; c.x = f; c.v = v;
        return c;
    }
    int lv = 0, fl = 0;
    int n = sscanf(t.c_str() + a, "%d %d", &lv, &fl);
    if (n < 1 || lv < 1 || lv > 380) return c;
    if (n == 2 && fl != 0 && fl != 1) return c;
    c.ok = true; c.level = lv; c.flag = (n == 2 && fl == 1);
    return c;
}
}  // namespace live
