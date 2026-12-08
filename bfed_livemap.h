// bfed_livemap.h - OWNER: C. PURE: which game TileState / TileItem a tile NAME of our editor means in the LIVE scene (B-L2 tables + C's device checks).
// Only names whose live behaviour is understood are listed; everything else is "unsupported": it is still saved in the level file, the live scene just keeps what it has.
#pragma once
#include <cctype>
#include <string>

namespace livemap {
struct Cell { bool stateOk = true; int state = 1; int item = 0; bool itemOk = true; std::string unsupported; };

inline std::string low(const std::string& s) { std::string o = s; for (auto& ch : o) ch = (char)tolower((unsigned char)ch); return o; }

// state of a tile name of the BLOCK layer; item >= 0 when the name also carries an item (key / keybrick). VERIFIED values: 1 floor, 2 brick, 3 stone, 23 water
inline bool block_state(const std::string& name, int& state, int& item) {
    struct E { const char* n; int s; int i; };
    static const E T[] = {
        {"brickforced", 2, -1}, {"brickmaybe", 2, -1}, {"stone", 3, -1}, {"slimesource", 5, -1}, {"slime", 6, -1}, {"tynnyri", 7, -1},
        {"box_undestructible", 8, -1}, {"iceblock_crackling", 9, -1}, {"merchantchest", 10, -1}, {"laava", 13, -1}, {"water", 23, -1},
        {"cursedstatue_sp", 42, -1}, {"floorrune", 43, -1}, {"ice", 88, -1}, {"floorelevated", 89, -1}, {"ramp", 90, -1}, {"beehive_small", 91, -1},
        {"key", 1, 101}, {"keybrick", 2, 101},                                  // editor pseudo-states resolved by the game: a key on the floor / a brick hiding a key
        {"minkeypos", 1, -1}, {"playerstart1", 1, -1}};                          // markers: the cell itself is plain floor
    std::string n = low(name);
    for (const E& e : T) if (n == e.n) { state = e.s; item = e.i; return true; }
    return false;
}

inline bool item_number(const std::string& name, int& item) {
    struct E { const char* n; int v; };
    static const E T[] = {
        {"bombamount", 1}, {"bombpower", 2}, {"speedup", 3}, {"special_item_stun", 9}, {"special_item_smoke", 10}, {"special_item_throw", 11},
        {"special_item_flyingtnt", 13}, {"powerup_health", 102}, {"powerup_attackpower", 103}, {"powerup_bombpiercing", 104}, {"powerup_gold", 105},
        {"powerup_kickbomb", 106}};
    std::string n = low(name);
    for (const E& e : T) if (n == e.n) { item = e.v; return true; }
    return false;
}

// one cell from the base names of its layers (empty = nothing there)
inline Cell resolve(const std::string& tileBase, const std::string& itemBase) {
    Cell c;
    int st = 1, it = -1;
    if (!tileBase.empty()) {
        if (block_state(tileBase, st, it)) { c.state = st; if (it >= 0) c.item = it; else c.item = 0; }
        else { c.stateOk = false; c.unsupported = tileBase; }
    }
    if (!itemBase.empty()) {
        int v = 0;
        if (item_number(itemBase, v)) c.item = v;
        else { c.itemOk = false; if (c.unsupported.empty()) c.unsupported = itemBase; }
    }
    return c;
}
}  // namespace livemap
