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
        {"brickforced", 2, -1}, {"stone", 3, -1}, {"slimesource", 5, -1}, {"slime", 6, -1}, {"tynnyri", 7, -1},
        {"box_undestructible", 8, -1}, {"iceblock_crackling", 9, -1}, {"merchantchest", 10, -1}, {"laava", 13, -1}, {"piikit_alhaalla", 14, -1},
        {"piikit_ylhaalla", 15, -1}, {"doorclosed", 16, -1}, {"dooropen", 17, -1}, {"luukku_kiinni", 21, -1}, {"luukku_auki", 22, -1},
        {"water", 23, -1}, {"cursedstatue_sp", 42, -1}, {"floorrune", 43, -1}, {"magnet_up", 45, -1}, {"magnet_right", 46, -1},
        {"magnet_side", 46, -1}, {"magnet_down", 47, -1}, {"magnet_left", 48, -1}, {"luukku_auki_plate", 59, -1}, {"luukku_kiinni_plate", 60, -1},
        {"luukku_auki_new", 61, -1}, {"luukku_kiinni_new", 62, -1}, {"luukku_auki_purple", 63, -1}, {"luukku_kiinni_purple", 64, -1},
        {"piikit_alhaalla_purple", 65, -1}, {"piikit_ylhaalla_purple", 66, -1}, {"piikit_alhaalla_plate", 67, -1}, {"piikit_ylhaalla_plate", 68, -1},
        {"vipu1", 69, -1}, {"vipu2", 70, -1}, {"vipu3", 71, -1}, {"vipu4_break", 72, -1}, {"vipu5_break", 73, -1}, {"vipu6", 74, -1},
        {"vipu7", 75, -1}, {"vipu8", 76, -1}, {"vipu_vasen_purple", 77, -1}, {"vipu_oikea_break_purple", 78, -1}, {"pressureplate_spikes", 79, -1},
        {"pressureplate_purple", 80, -1}, {"pressureplate_trapdoor", 81, -1}, {"ice", 88, -1}, {"floorelevated", 89, -1}, {"ramp", 90, -1},
        {"ramp2", 90, -1}, {"ramp3", 90, -1}, {"ramp4", 90, -1}, {"beehive_small", 91, -1},
        {"monsterportal", 18, -1}, {"beam_pylonshort", 82, -1}, {"beamtile_short", 82, -1}, {"beam_pylonlong", 83, -1}, {"beam_pyloncont1", 84, -1},   // B-L2 table (V); untested live
        {"beam_powersource1", 85, -1}, {"tornikorkea", 86, -1}, {"tornimatala", 87, -1},
        {"stormright", 92, -1}, {"stormleft", 93, -1}, {"stormdown", 94, -1}, {"stormup", 95, -1},
        {"beamtile", 82, -1}, {"beam_powersource", 85, -1},   // editor names that are probably the same pieces (GUESS)
        {"brickmaybe", 2, -1}, {"key", 1, 101}, {"keybrick", 2, 101},   // editor pseudo-states resolved by the game: a maybe-brick (shown as brick), a key on the floor, a brick hiding a key
        {"minkeypos", 1, -1}, {"playerstart1", 1, -1}};                    // markers: the cell itself is plain floor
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
