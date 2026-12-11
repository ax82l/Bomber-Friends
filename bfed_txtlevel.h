// bfed_txtlevel.h - OWNER: C. PURE: the game's ".txt" levels (World 6 = mapfiles/221..300.txt, Quest 1 = mapfilesquest/1..30.txt).
// File = a flat JSON header (animals, walls, minkeyposition, monstertypes, lava, slime, ...) + a character grid, one line per row.
// A cell is one character, or "\N/" (a backslash, a number, a slash) = a cell with an explicit type number N (4..148 in the real files).
// We keep EVERYTHING that is not a cell byte-for-byte (header, separators, line endings), so an unmodified level writes back identical.
// Files are Latin-1 (bytes 0xC4 0xC5 0xE4 0xE5 occur): a cell code is 0..255 for a character and 1000+N for "\N/".
#pragma once
#include <string>
#include <vector>

namespace edx {

struct TxtLevel {
    std::string header;      // from the first '{' up to and including the closing '}'
    std::string headSep;     // whitespace between '}' and the first row (e.g. " \r\n")
    std::string tailSep;     // whitespace after the last row
    std::string eol = "\n";  // line ending between rows
    std::vector<std::vector<int>> rows;
    int w = 0, h = 0;
    bool padded = false;     // some rows were shorter than the widest one: padded with '.'
};
static const int FLOOR = 46;       // '.'
static const int PARAM = 1000;     // cell code of "\N/" is PARAM + N

// every character / "\\N/" value that occurs in the 110 real levels (the palette of a .txt level also lists these)
static const int PALETTE[] = {35, 37, 44, 45, 46, 49, 58, 64, 66, 68, 75, 76, 80, 81, 82, 83, 84, 85, 87, 97, 98, 99, 100, 107, 109, 111, 112, 113, 114, 115, 116, 118, 119, 120, 121, 122, 164, 189, 191, 196, 197, 229, 239, 1004, 1011, 1013, 1016, 1017, 1018, 1019, 1020, 1021, 1131, 1132, 1139, 1141, 1144, 1145, 1146, 1147, 1148};

inline bool is_ws(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

inline bool parse(const std::string& text, TxtLevel& out, std::string& why) {
    TxtLevel L;
    size_t open = text.find('{');
    if (open == std::string::npos || open > 8) { why = "no JSON header at the start"; return false; }
    int depth = 0; bool inStr = false; size_t close = std::string::npos;
    for (size_t i = open; i < text.size(); i++) {
        char c = text[i];
        if (inStr) { if (c == '\\') i++; else if (c == '"') inStr = false; continue; }
        if (c == '"') inStr = true;
        else if (c == '{') depth++;
        else if (c == '}' && --depth == 0) { close = i; break; }
    }
    if (close == std::string::npos) { why = "the JSON header is not closed"; return false; }
    L.header = text.substr(0, close + 1);
    size_t p = close + 1;
    size_t rowStart = p;
    while (rowStart < text.size() && is_ws(text[rowStart])) rowStart++;
    L.headSep = text.substr(p, rowStart - p);
    size_t end = text.size();
    while (end > rowStart && is_ws(text[end - 1])) end--;
    L.tailSep = text.substr(end);
    if (end <= rowStart) { why = "the map has no rows"; return false; }
    std::string body = text.substr(rowStart, end - rowStart);
    L.eol = body.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    size_t pos = 0;
    while (pos <= body.size()) {
        size_t nl = body.find('\n', pos);
        std::string line = body.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<int> row;
        for (size_t k = 0; k < line.size();) {
            unsigned char c = (unsigned char)line[k];
            if (c == '\\') {
                size_t j = line.find('/', k);
                if (j == std::string::npos || j == k + 1 || j - k > 5) { why = "a backslash cell is not closed by '/'"; return false; }
                int n = 0;
                for (size_t q = k + 1; q < j; q++) { if (line[q] < '0' || line[q] > '9') { why = "a backslash cell holds a non-number"; return false; } n = n * 10 + (line[q] - '0'); }
                row.push_back(PARAM + n); k = j + 1;
            } else { row.push_back(c); k++; }
        }
        L.rows.push_back(row);
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    for (auto& r : L.rows) if ((int)r.size() > L.w) L.w = (int)r.size();
    L.h = (int)L.rows.size();
    for (auto& r : L.rows) if ((int)r.size() < L.w) { r.resize((size_t)L.w, FLOOR); L.padded = true; }
    if (L.w < 3 || L.h < 3 || L.w > 200 || L.h > 60) { why = "the map size looks wrong (" + std::to_string(L.w) + "x" + std::to_string(L.h) + ")"; return false; }
    out = std::move(L);
    return true;
}

inline std::string write(const TxtLevel& L) {
    std::string s = L.header + L.headSep;
    for (size_t r = 0; r < L.rows.size(); r++) {
        for (int c : L.rows[r]) { if (c >= PARAM) s += "\\" + std::to_string(c - PARAM) + "/"; else s += (char)c; }
        if (r + 1 < L.rows.size()) s += L.eol;
    }
    return s + L.tailSep;
}

// ---- names for the editor (tile "base" names of the synthetic tiles are txt_c<code> / txt_p<N>) ----
inline std::string base_of(int code) { return code >= PARAM ? "txt_p" + std::to_string(code - PARAM) : "txt_c" + std::to_string(code); }
inline int code_of(const std::string& base) {
    if (base.compare(0, 5, "txt_p") == 0) return PARAM + std::atoi(base.c_str() + 5);
    if (base.compare(0, 5, "txt_c") == 0) return std::atoi(base.c_str() + 5);
    return -1;
}
// label shown on the marker (Latin-1 char -> UTF-8, "\N/" -> N)
inline std::string label_of(int code) {
    if (code >= PARAM) return std::to_string(code - PARAM);
    if (code >= 0x80) { std::string s; s += (char)(0xC0 | (code >> 6)); s += (char)(0x80 | (code & 0x3F)); return s; }
    return std::string(1, (char)code);
}
// the tiles whose picture we know (evidence: '#' is 100% of the outer ring, 'o' is the most frequent non-floor cell); everything else is a labelled marker
// the picture of these is 64x89 (a block with a top face); everything else is 64x64
inline bool tall(int code) { return code == '#' || code == 'o' || code == 'O' || code == 'e' || code == 'E' || code == '@'; }
inline const char* alias(int code) {
    switch (code) {
        case '#': return "stone";
        case 'o': case 'O': case 'e': case 'E': return "brickmaybe";
        // B-L2 legend (char -> TileState) + tilestate_names.txt (state -> name); only the pictures that exist (VERIFIED names, picture choice INFERRED)
        case '@': return "box_undestructible";  case 'B': return "tynnyri";          case 'D': return "doorclosed";   case 'd': return "dooropen";
        case 'L': return "laava";               case 'P': return "piikit_ylhaalla";  case 'p': return "piikit_alhaalla";
        case 'S': case 's': return "slime";     case 'T': return "luukku_auki";      case 't': return "luukku_kiinni"; case 'y': return "merchantchest";
        default: return "";
    }
}
}  // namespace edx
