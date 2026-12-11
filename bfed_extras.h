// bfed_extras.h - OWNER: C. PURE logic (no engine, no globals) for the EXTRA palette tab: elements that level files do not define.
// The game accepts a tile NAME that is not in the level's own tileset as long as the level lists it in a tileset (VERIFIED by the human with test B).
// So "using" an extra = adding one tileset entry for it to the level JSON; the name is the basename of the entry's image.
#pragma once
#include <algorithm>
#include <set>
#include <string>
#include <vector>
#include "bfjson.h"

namespace edxr {

struct Extra { std::string set, name, path, group; int w = 0, h = 0; bool std = false; };   // std: a standard tile of the level format, always offered (works like an OK extra)   // set: bomber / monsters / powerups
struct Status { std::set<std::string> ok, bad; };                         // keys are "set/name"; everything else is "new" (untested)

inline std::string key_of(const Extra& x) { return x.set + "/" + x.name; }

// extras_catalog.json: {"extras":[{"set","name","path","group","w","h"}, ...]}. A broken entry is skipped; only unusable JSON is an error.
inline bool parse_catalog(const std::string& text, std::vector<Extra>& out, std::string& err) {
    J d;
    if (!bfjson::parse(text, d, err)) { err = "bad JSON: " + err; return false; }
    J* a = d.find("extras");
    if (!a || a->t != J::Arr) { err = "no 'extras' array"; return false; }
    std::vector<Extra> v;
    std::set<std::string> seen;
    for (J& e : a->a) {
        J* st = e.find("set"); J* nm = e.find("name");
        if (!st || !nm || st->t != J::Str || nm->t != J::Str || nm->s.empty()) continue;
        if (st->s != "bomber" && st->s != "monsters" && st->s != "powerups") continue;
        if (nm->s.find('/') != std::string::npos || nm->s.find('"') != std::string::npos) continue;
        Extra x; x.set = st->s; x.name = nm->s;
        if (J* p = e.find("path")) if (p->t == J::Str) x.path = p->s;
        if (J* g = e.find("group")) if (g->t == J::Str) x.group = g->s;
        if (J* w = e.find("w")) x.w = w->inum();
        if (J* h = e.find("h")) x.h = h->inum();
        if (J* sd = e.find("std")) if (sd->t == J::Bool) x.std = sd->b;
        if (x.w < 1 || x.w > 1024) x.w = 64;
        if (x.h < 1 || x.h > 1024) x.h = 64;
        if (!seen.insert(key_of(x)).second) continue;
        v.push_back(x);
    }
    out = std::move(v);
    return true;
}

inline bool parse_status(const std::string& text, Status& out, std::string& err) {
    J d;
    if (!bfjson::parse(text, d, err)) { err = "bad JSON: " + err; return false; }
    Status s;
    for (int pass = 0; pass < 2; pass++) {
        J* a = d.find(pass == 0 ? "ok" : "bad");
        if (!a || a->t != J::Arr) continue;
        for (J& e : a->a) if (e.t == J::Str) (pass == 0 ? s.ok : s.bad).insert(e.s);
    }
    for (auto& k : s.ok) s.bad.erase(k);   // never both
    out = std::move(s);
    return true;
}

inline std::string dump_status(const Status& s) {
    std::string o = "{\"ok\":[";
    bool f = true;
    for (auto& k : s.ok) { if (!f) o += ','; f = false; o += '"' + k + '"'; }
    o += "],\"bad\":[";
    f = true;
    for (auto& k : s.bad) { if (!f) o += ','; f = false; o += '"' + k + '"'; }
    o += "]}";
    return o;
}

// 0 new, 1 ok (works: it becomes an official tile of its normal tab), 2 bad (does not work: to be checked)
inline int state_of(const Status& s, const Extra& x) { if (x.std) return 1; std::string k = key_of(x); return s.ok.count(k) ? 1 : s.bad.count(k) ? 2 : 0; }
inline int cycle_state(Status& s, const Extra& x) {   // new -> ok -> bad -> new
    std::string k = key_of(x);
    int n = (state_of(s, x) + 1) % 3;
    s.ok.erase(k); s.bad.erase(k);
    if (n == 1) s.ok.insert(k);
    if (n == 2) s.bad.insert(k);
    return n;
}

// ---- adding the extra to a level ----
inline J jnum(long long v) { J j; j.setInt(v); return j; }
inline J jstr(const std::string& s) { J j; j.t = J::Str; j.s = s; return j; }
inline void jput(J& o, const std::string& k, J v) { o.t = J::Obj; o.keys.push_back(k); o.vals.push_back(std::move(v)); }

// the first free gid, and whether the level uses the old dialect (tiles as an object keyed by id) or the new one (array)
inline int next_gid(const J& level, bool* oldDialect = nullptr) {
    int mx = 1;
    bool od = false;
    if (const J* ts = level.find("tilesets")) if (ts->t == J::Arr) for (const J& t : ts->a) {
        const J* fg = t.find("firstgid");
        if (!fg) continue;
        int first = fg->inum(), cnt = 0;
        if (const J* tc = t.find("tilecount")) cnt = tc->inum();
        if (const J* tl = t.find("tiles")) {
            if (tl->t == J::Obj) { od = true; for (const std::string& k : tl->keys) cnt = std::max(cnt, atoi(k.c_str()) + 1); }
            else if (tl->t == J::Arr) for (const J& e : tl->a) if (const J* id = e.find("id")) cnt = std::max(cnt, id->inum() + 1);
        }
        mx = std::max(mx, first + cnt);
    }
    if (oldDialect) *oldDialect = od;
    return mx;
}

// image text like test B (the game matches tiles by the image's file NAME): bomber ../images/<name>.png, others ../images/<set>/<name>.png
inline std::string image_of(const Extra& x) { return x.set == "bomber" ? "../images/" + x.name + ".png" : "../images/" + x.set + "/" + x.name + ".png"; }

// appends one tileset holding just this extra; returns its gid, or 0 when the level has no usable 'tilesets' array
inline int add_to_level(J& level, const Extra& x) {
    J* ts = level.find("tilesets");
    if (!ts || ts->t != J::Arr) return 0;
    bool od = false;
    int gid = next_gid(level, &od);
    int tw = x.set == "powerups" ? 40 : x.w, th = x.set == "powerups" ? 40 : x.h;
    J tile;
    jput(tile, "image", jstr(image_of(x)));
    jput(tile, "imageheight", jnum(th));
    jput(tile, "imagewidth", jnum(tw));
    J tiles;
    if (od) { tiles.t = J::Obj; tiles.keys.push_back("0"); tiles.vals.push_back(tile); }
    else { tiles.t = J::Arr; J e; jput(e, "id", jnum(0)); for (size_t i = 0; i < tile.keys.size(); i++) jput(e, tile.keys[i], tile.vals[i]); tiles.a.push_back(e); }
    J t;
    jput(t, "columns", jnum(0));
    jput(t, "firstgid", jnum(gid));
    if (x.set == "bomber") { J g; jput(g, "height", jnum(128)); jput(g, "orientation", jstr("orthogonal")); jput(g, "width", jnum(79)); jput(t, "grid", g); }
    jput(t, "margin", jnum(0));
    jput(t, "name", jstr(x.set));
    jput(t, "spacing", jnum(0));
    jput(t, "tilecount", jnum(1));
    jput(t, "tileheight", jnum(th));
    jput(t, "tilewidth", jnum(tw));
    jput(t, "tiles", tiles);
    ts->a.push_back(t);
    return gid;
}

}  // namespace edxr
