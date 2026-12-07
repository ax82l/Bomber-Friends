// bfed_live.h - OWNER: C. PURE part of the LIVE-ENGINE editor, stage 1 (start a REAL level with the game's engine and freeze it).
// The engine part lives in bfeditor.cpp (it needs dlsym + the vtable patcher). Stage 1 is driven by a command file so that no UI is touched:
//   <files>/editor/live_start.txt   content "<level> [<replaceFlag 0|1>]"  -> start that campaign level, frozen   (e.g. "1 0")
//   <files>/editor/live_start.txt   content "off"                         -> give the stock GameLayer::update back
//   <files>/editor/live_start.txt   content "dump"                        -> (stage 2, READ ONLY) write the live grid to <files>/editor/live_grid.txt
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>

namespace live {
struct Cmd { bool ok = false; bool off = false; bool dump = false; int level = 1; bool flag = false; };

inline Cmd parse_cmd(const std::string& t) {
    Cmd c;
    size_t a = t.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return c;
    if (t.compare(a, 3, "off") == 0) { c.ok = c.off = true; return c; }
    if (t.compare(a, 4, "dump") == 0) { c.ok = c.dump = true; return c; }
    int lv = 0, fl = 0;
    int n = sscanf(t.c_str() + a, "%d %d", &lv, &fl);
    if (n < 1 || lv < 1 || lv > 380) return c;
    if (n == 2 && fl != 0 && fl != 1) return c;
    c.ok = true; c.level = lv; c.flag = (n == 2 && fl == 1);
    return c;
}
}  // namespace live
