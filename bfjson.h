// Tiny dependency-free JSON reader/writer for BF Editor (keeps key order, keeps number text as-is).
#pragma once
#include <string>
#include <vector>
#include <cstdlib>
#include <cstdio>

struct J {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false;
    std::string s;                 // Str: the text, Num: the raw number token
    std::vector<J> a;              // Arr
    std::vector<std::string> keys; // Obj
    std::vector<J> vals;           // Obj

    double num() const { return t == Num ? atof(s.c_str()) : 0.0; }
    int inum() const { return (int)num(); }
    void setInt(long long v) { t = Num; s = std::to_string(v); }
    J* find(const std::string& k) {
        for (size_t i = 0; i < keys.size(); i++) if (keys[i] == k) return &vals[i];
        return nullptr;
    }
    const J* find(const std::string& k) const {
        for (size_t i = 0; i < keys.size(); i++) if (keys[i] == k) return &vals[i];
        return nullptr;
    }
};

namespace bfjson {

struct P {
    const char* p; const char* e; std::string err; int depth = 0;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    bool fail(const char* m) { if (err.empty()) err = m; return false; }
    static void utf8(std::string& o, unsigned c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 0x3F)); }
        else { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
    }
    bool str(std::string& o) {
        if (p >= e || *p != '"') return fail("string expected");
        p++;
        while (p < e && *p != '"') {
            if (*p == '\\') {
                p++;
                if (p >= e) return fail("bad escape");
                switch (*p) {
                    case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break;
                    case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                    case 'u': {
                        if (e - p < 5) return fail("bad \\u");
                        unsigned c = (unsigned)strtoul(std::string(p + 1, 4).c_str(), nullptr, 16);
                        utf8(o, c); p += 4; break;
                    }
                    default: o += *p;
                }
                p++;
            } else o += *p++;
        }
        if (p >= e) return fail("unterminated string");
        p++;
        return true;
    }
    bool val(J& v) {
        if (++depth > 64) return fail("too deep");
        ws();
        if (p >= e) return fail("unexpected end");
        bool ok = true;
        if (*p == '{') {
            v.t = J::Obj; p++; ws();
            if (p < e && *p == '}') p++;
            else for (;;) {
                ws(); std::string k;
                if (!str(k)) { ok = false; break; }
                ws();
                if (p >= e || *p != ':') { ok = fail("':' expected"); break; }
                p++;
                J c;
                if (!val(c)) { ok = false; break; }
                v.keys.push_back(k); v.vals.push_back(std::move(c));
                ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == '}') { p++; break; }
                ok = fail("',' or '}' expected"); break;
            }
        } else if (*p == '[') {
            v.t = J::Arr; p++; ws();
            if (p < e && *p == ']') p++;
            else for (;;) {
                J c;
                if (!val(c)) { ok = false; break; }
                v.a.push_back(std::move(c));
                ws();
                if (p < e && *p == ',') { p++; continue; }
                if (p < e && *p == ']') { p++; break; }
                ok = fail("',' or ']' expected"); break;
            }
        } else if (*p == '"') {
            v.t = J::Str; ok = str(v.s);
        } else if (e - p >= 4 && std::string(p, 4) == "true") { v.t = J::Bool; v.b = true; p += 4; }
        else if (e - p >= 5 && std::string(p, 5) == "false") { v.t = J::Bool; v.b = false; p += 5; }
        else if (e - p >= 4 && std::string(p, 4) == "null") { v.t = J::Null; p += 4; }
        else {
            const char* q = p;
            while (q < e && (*q == '-' || *q == '+' || *q == '.' || *q == 'e' || *q == 'E' || (*q >= '0' && *q <= '9'))) q++;
            if (q == p) ok = fail("unexpected character");
            else { v.t = J::Num; v.s.assign(p, q); p = q; }
        }
        depth--;
        return ok;
    }
};

inline bool parse(const std::string& text, J& out, std::string& err) {
    P ps; ps.p = text.data(); ps.e = text.data() + text.size();
    // skip UTF-8 BOM
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) ps.p += 3;
    bool ok = ps.val(out);
    err = ps.err;
    return ok;
}

inline void esc(const std::string& s, std::string& o) {
    o += '"';
    for (unsigned char c : s) {
        if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n"; else if (c == '\r') o += "\\r"; else if (c == '\t') o += "\\t";
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    o += '"';
}

inline void dump(const J& v, std::string& o) {
    switch (v.t) {
        case J::Null: o += "null"; break;
        case J::Bool: o += v.b ? "true" : "false"; break;
        case J::Num: o += v.s.empty() ? "0" : v.s; break;
        case J::Str: esc(v.s, o); break;
        case J::Arr:
            o += '[';
            for (size_t i = 0; i < v.a.size(); i++) { if (i) o += ','; dump(v.a[i], o); }
            o += ']'; break;
        case J::Obj:
            o += '{';
            for (size_t i = 0; i < v.keys.size(); i++) { if (i) o += ','; esc(v.keys[i], o); o += ':'; dump(v.vals[i], o); }
            o += '}'; break;
    }
}

} // namespace bfjson
