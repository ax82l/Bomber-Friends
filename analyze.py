#!/usr/bin/env python3
"""analyze.py v2.1 (B, deputy)  -  usage: python3 analyze.py <assets_dir>   (writes ./report/)
Changes vs v1 (v1 failed on 174 level files with TypeError 'string indices must be integers'):
 * every access is defensive; each stage (tilesets / layers / properties / objects) is isolated, so an
   old-dialect level still contributes whatever can be read and the exact failing stage+line is reported;
 * per-level format fingerprint + status (ok | old | partial | failed) -> formats.csv, per-folder table;
 * ALL objects of ALL levels -> objects_report.csv (type, name, gid, tile name, x,y,w,h, properties);
 * levels with rare object types (tribecaster, amppariBoss, spiderBoss, '?', anything unknown) are copied to
   report/rare_object_levels/ ; the smallest sample of every (folder, format) and of every failure signature is
   copied to report/format_samples/ ;
 * non-JSON files are grouped by magic bytes instead of 1000 lines;
 * v2.1: level_index.json (every level file: global/local number, family, dialect, size, objectives, object types, layers; basic-txt
   levels get rows/cols/charset; list of global numbers 1-380 without any file).
Backward compatible: summary.txt sections, levels_report.csv columns (new ones appended at the end), top_levels/.
"""
import traceback, sys, os, json, csv, math, shutil, collections, base64, zlib, gzip, struct

ASSETS = sys.argv[1] if len(sys.argv) > 1 else "apk_out/assets"
OUT = "report"
os.makedirs(OUT, exist_ok=True)
KNOWN_OBJ = {"1", "2", "3", "4", "5", "6", "7", "rollingsnowball", "tribeguardian", "tribesoldier"}
RARE_OBJ = {"tribecaster", "amppariboss", "spiderboss", "?"}
SKIP_EXT = (".png", ".jpg", ".jpeg", ".ogg", ".mp3", ".wav", ".webp", ".ttf", ".otf", ".js", ".html", ".css", ".atlas", ".skel", ".fnt", ".plist")


def tile_name(t):
    img = t.get("image", "") if isinstance(t, dict) else ""
    return os.path.splitext(os.path.basename(str(img)))[0]


def as_dict(x):
    return x if isinstance(x, dict) else {}


def as_list(x):
    if isinstance(x, list):
        return x
    if isinstance(x, dict):
        return list(x.values())
    return []


def form_of(x):
    if isinstance(x, dict):
        return "dict"
    if isinstance(x, list):
        if not x:
            return "list-empty"
        k = {type(i).__name__ for i in x}
        return "list-of-" + "+".join(sorted(k))
    return "none" if x is None else type(x).__name__


def plist(x):
    """properties in any dialect -> [(name, value)]"""
    out = []
    if isinstance(x, dict):
        out = list(x.items())
    elif isinstance(x, list):
        for i, p in enumerate(x):
            if isinstance(p, dict) and "name" in p:
                out.append((str(p["name"]), p.get("value")))
            elif isinstance(p, dict):
                out.extend(p.items())
            else:
                out.append(("#%d" % i, p))
    return out


def decode_data(L):
    d = L.get("data")
    if isinstance(d, list):
        return d, "list"
    if isinstance(d, str):
        enc = L.get("encoding")
        try:
            if enc == "base64":
                raw = base64.b64decode(d)
                comp = L.get("compression")
                if comp == "zlib":
                    raw = zlib.decompress(raw)
                elif comp == "gzip":
                    raw = gzip.decompress(raw)
                n = len(raw) // 4
                return [x & 0x1FFFFFFF for x in struct.unpack("<%dI" % n, raw[: n * 4])], "base64" + ("-" + comp if comp else "")
            if enc == "csv" or "," in d:
                return [int(v) for v in d.replace("\n", "").split(",") if v.strip()], "csv"
        except Exception:
            return [], "undecodable-" + str(enc)
    return [], "none" if d is None else "other-" + type(d).__name__


def entropy(b):
    if not b:
        return 0.0
    c = collections.Counter(b)
    n = len(b)
    return -sum(v / n * math.log2(v / n) for v in c.values())


def last_frame():
    tb = traceback.extract_tb(sys.exc_info()[2])
    f = tb[-1] if tb else None
    return "%s:%s `%s`" % (os.path.basename(f.filename), f.lineno, (f.line or "").strip()[:80]) if f else "?"



import re as _re2
LEVEL_THEME_HINT = {"world1": "1", "world2": "5", "world3": "3", "world4": "4", "world5": "11", "quest1": "7", "quest2": "9", "quest3": "4", "quest4": "10|2", "quest5": "2|10", "quest6": "3"}


def level_kind(p):
    """path -> (family, global_number or None, local_number or None); same rules as B's level_index builder"""
    m = _re2.match(r"mapfilesworld1/test1/(\d+)\.json$", p)
    if m: return "world1", int(m.group(1)), int(m.group(1))
    m = _re2.match(r"mapfilesworld2/(?:test1/)?(\d+)\.json$", p)
    if m: return "world2", int(m.group(1)), int(m.group(1))
    m = _re2.match(r"mapfilesworld([3457])/(\d+)\.json$", p)
    if m: return "world" + m.group(1), int(m.group(2)), int(m.group(2))
    m = _re2.match(r"mapfiles/(\d+)\.txt$", p)
    if m: return "world6?", int(m.group(1)), int(m.group(1))
    m = _re2.match(r"mapfilesquest(\d?)/(\d+)\.(?:json|txt)$", p)
    if m: return "quest" + (m.group(1) or "1"), None, int(m.group(2))
    m = _re2.match(r"dungeonrun/dungeon(\d)/(easy|medium|hard|boss)/(\d+)\.json$", p)
    if m: return "dungeon%s_%s" % (m.group(1), m.group(2)), None, int(m.group(3))
    m = _re2.match(r"mapfilesbonuslevels/(\d+)\.json$", p)
    if m: return "bonus", int(m.group(1)), int(m.group(1))
    if p.startswith("mapfilesbonuslevels/"): return "bonus_test", None, None
    if p.startswith("mapfilesmultiplayer/"): return "multiplayer(ONLINE - never touch)", None, None
    if _re2.match(r"\d+\.json$", p): return "root-json(unknown purpose)", int(p[:-5]), int(p[:-5])
    return None


lvl_info = {}      # rel -> dict for level_index.json
txt_levels = {}    # rel -> dict (basic ASCII format)


def txt_info(rel, raw):
    try:
        t = raw.decode("utf-8", "replace")
    except Exception:
        return None
    lines = t.replace("\r", "").split("\n")
    while lines and not lines[-1].strip():
        lines.pop()
    chars = collections.Counter(c for ln in lines for c in ln)
    return {"bytes": len(raw), "rows": len(lines), "max_cols": max((len(l) for l in lines), default=0),
            "chars": "".join(sorted(c for c in chars if c.strip()))[:40], "first_line": lines[0][:80] if lines else ""}


rows, obj_rows, fmt_rows = [], [], []
defined = {}
used = collections.Counter()
objective_types = collections.Counter()
prop_names = collections.Counter()
tile_prop_names = collections.Counter()
object_types = collections.Counter()
layer_names = collections.Counter()
errors = []                       # (rel, stage, repr, frame)
non_json = []
copies = []
rare_levels = collections.defaultdict(set)
old_tilesets = collections.Counter()
fp_count = collections.Counter()
fp_sample = {}                    # (folder, fp) -> (size, path, rel)
err_sample = {}                   # (stage, err, frame) -> (size, path, rel)
folder_stats = collections.defaultdict(collections.Counter)

for root, _, files in os.walk(ASSETS):
    for f in sorted(files):
        p = os.path.join(root, f)
        rel = os.path.relpath(p, ASSETS).replace(os.sep, "/")
        if f.lower().endswith(SKIP_EXT):
            continue
        try:
            raw = open(p, "rb").read()
        except Exception:
            continue
        try:
            d = json.loads(raw.decode("utf-8-sig"))
        except Exception:
            if rel.lower().endswith(".txt") and level_kind(rel):
                ti = txt_info(rel, raw)
                if ti: txt_levels[rel] = ti
            non_json.append((rel, len(raw), raw[:16].hex(), round(entropy(raw[:65536]), 2)))
            continue
        if not (isinstance(d, dict) and ("layers" in d or "tilesets" in d)):
            non_json.append((rel, len(raw), "json-but-not-tiled", 0))
            continue

        folder = "/".join(rel.split("/")[:-1]) or "."
        errs_here = []
        fp = {}
        gid = {}
        per_layer = {}
        names = collections.Counter()
        props = {}
        objs = []
        # ---- stage 1: tilesets
        try:
            ts_list = as_list(d.get("tilesets"))
            fp["tilesets"] = form_of(d.get("tilesets"))
            tforms, tpforms, imgkinds = set(), set(), set()
            for ts in ts_list:
                if not isinstance(ts, dict):
                    tforms.add("tileset-is-" + type(ts).__name__)
                    continue
                tiles = ts.get("tiles")
                tforms.add(form_of(tiles))
                items = []
                if isinstance(tiles, dict):
                    for k, t in tiles.items():
                        try:
                            items.append((int(k), t if isinstance(t, dict) else {}))
                        except Exception:
                            pass
                elif isinstance(tiles, list):
                    for i, t in enumerate(tiles):
                        if isinstance(t, dict):
                            try:
                                items.append((int(t.get("id", i)), t))
                            except Exception:
                                items.append((i, t))
                tprops = as_dict(ts.get("tileproperties"))
                firstgid = ts.get("firstgid", 1) if isinstance(ts.get("firstgid", 1), int) else 1
                nm_ts = str(ts.get("name", "?"))
                per_tile_img = any(isinstance(t, dict) and t.get("image") for _, t in items)
                imgkinds.add("per-tile" if per_tile_img else ("sheet" if ts.get("image") else "none"))
                if not per_tile_img:
                    old_tilesets[(nm_ts, str(ts.get("image", ""))[:60], ts.get("tilecount"), ts.get("columns"))] += 1
                for tid, t in items:
                    nm = tile_name(t) if t.get("image") else "%s_%d" % (nm_ts, tid)
                    g = firstgid + tid
                    gid[g] = (nm_ts, nm)
                    defined[nm] = nm_ts
                    tp = t.get("properties")
                    tpforms.add(form_of(tp))
                    for pn, _v in plist(tp):
                        tile_prop_names[pn] += 1
                    for pn, _v in plist(tprops.get(str(tid))):
                        tile_prop_names[pn] += 1
                if not items and isinstance(ts.get("tilecount"), int):
                    for i in range(ts["tilecount"]):
                        nm = "%s_%d" % (nm_ts, i)
                        gid[firstgid + i] = (nm_ts, nm)
                        defined[nm] = nm_ts
            fp["tiles"] = "+".join(sorted(tforms)) or "none"
            fp["tileprops"] = "+".join(sorted(tpforms)) or "none"
            fp["tileimg"] = "+".join(sorted(imgkinds)) or "none"
        except Exception as e:
            errs_here.append(("tilesets", repr(e), last_frame()))

        # ---- stage 2: layers
        dforms = set()
        lform = form_of(d.get("layers"))
        fp["layers"] = lform
        lprops_forms = set()
        try:
            for L in as_list(d.get("layers")):
                if not isinstance(L, dict):
                    continue
                lname = str(L.get("name", "?"))
                layer_names[lname] += 1
                lprops_forms.add(form_of(L.get("properties")))
                for pk, pv in plist(L.get("properties")):
                    props[pk] = pv
                    prop_names[pk] += 1
                if L.get("type") == "tilelayer" or "data" in L:
                    data, df = decode_data(L)
                    dforms.add(df)
                    c = collections.Counter(x for x in data if isinstance(x, int) and x)
                    per_layer[lname] = sum(c.values())
                    for g, n in c.items():
                        nm = gid.get(g & 0x1FFFFFFF, ("?", "gid%d" % g))[1]
                        names[nm] += n
                        used[nm] += n
                if L.get("type") == "objectgroup" or "objects" in L:
                    for o in as_list(L.get("objects")):
                        if isinstance(o, dict):
                            objs.append((lname, o))
            if as_list(d.get("layers")) and not any(isinstance(L, dict) for L in as_list(d.get("layers"))):
                errs_here.append(("layers", "no layer is a dict (%s)" % lform, "-"))
        except Exception as e:
            errs_here.append(("layers", repr(e), last_frame()))
        fp["data"] = "+".join(sorted(dforms)) or "none"
        # ---- stage 3: level properties (top-level too: old dialect)
        try:
            top = d.get("properties")
            lprops_forms.add("top:" + form_of(top))
            for pk, pv in plist(top):
                props.setdefault(pk, pv)
                prop_names[pk] += 1
            fp["props"] = "+".join(sorted(lprops_forms))
            for k, v in props.items():
                if str(k).startswith("objective") and isinstance(v, str) and v:
                    objective_types[v.split(",")[0].strip()] += 1
        except Exception as e:
            errs_here.append(("props", repr(e), last_frame()))
        # ---- stage 4: objects
        otypes = collections.Counter()
        try:
            for lname, o in objs:
                t = str(o.get("type") or o.get("class") or o.get("name") or "?")
                if t == "":
                    t = "?"
                otypes[t] += 1
                object_types[t] += 1
                g = o.get("gid")
                tn = gid.get(g & 0x1FFFFFFF, ("", ""))[1] if isinstance(g, int) else ""
                extra = {k: v for k, v in o.items() if k not in ("type", "class", "name", "gid", "x", "y", "width", "height", "id", "properties", "rotation", "visible")}
                obj_rows.append({"file": rel, "layer": lname, "id": o.get("id"), "type": t, "name": o.get("name", ""),
                                 "gid": g, "tile": tn, "x": o.get("x"), "y": o.get("y"), "w": o.get("width"), "h": o.get("height"),
                                 "properties": ";".join("%s=%s" % kv for kv in plist(o.get("properties"))),
                                 "extra_keys": json.dumps(extra, ensure_ascii=False)[:200] if extra else ""})
                if t.lower() in RARE_OBJ or t not in KNOWN_OBJ:
                    rare_levels[rel].add(t)
        except Exception as e:
            errs_here.append(("objects", repr(e), last_frame()))

        # ---- row
        try:
            levers = sum(n for k, n in names.items() if k.startswith("vipu"))
            gates = sum(n for k, n in names.items() if k.startswith("luukku"))
            plates = sum(n for k, n in names.items() if "pressureplate" in k)
            spikes = sum(n for k, n in names.items() if k.startswith("piikit"))
            tags = per_layer.get("tags", 0)
            mons = {k: n for k, n in names.items() if defined.get(k) == "monsters"}
            bosses = [k for k in mons if "boss" in k]
            pows = {k: n for k, n in names.items() if defined.get(k) == "powerups"}
            objectives = [str(props.get("objective%d" % i, "")) for i in (1, 2, 3) if props.get("objective%d" % i)]
            score = levers * 3 + gates + plates + tags + len(mons) * 2 + len(bosses) * 5 + len(objs) + len(objectives)
            fpstr = " | ".join("%s=%s" % kv for kv in sorted(fp.items()))
            ptoks = set(fp.get("props", "").replace("top:", "").split("+"))
            tptoks = set(fp.get("tileprops", "none").split("+"))
            modern = (fp.get("layers") == "list-of-dict" and set(fp.get("tiles", "none").split("+")) <= {"list-of-dict", "none"}
                      and set(fp.get("data", "none").split("+")) <= {"list", "none"}
                      and "dict" not in ptoks and not (tptoks & {"dict", "list-of-str"})
                      and set(fp.get("tileimg", "none").split("+")) <= {"per-tile", "none"})
            if errs_here:
                status = "partial"
            elif modern:
                status = "ok"
            else:
                status = "old"
            rows.append({
                "file": rel, "w": d.get("width"), "h": d.get("height"), "score": score,
                "levers": levers, "gates": gates, "plates": plates, "spikes": spikes, "tag_tiles": tags,
                "monsters_in_layer": ";".join("%s:%d" % kv for kv in mons.items()),
                "bosses": ";".join(bosses),
                "monstertypes_prop": props.get("monstertypes", ""),
                "powerups": ";".join("%s:%d" % kv for kv in pows.items()),
                "objectives": " | ".join(objectives),
                "objects": len(objs),
                "other_props": ";".join("%s=%s" % (k, v) for k, v in props.items()
                                        if not str(k).startswith("objective") and k != "monstertypes"),
                "status": status, "format": fpstr, "object_types": ";".join("%s:%d" % kv for kv in otypes.items()),
            })
            copies.append((score, p, rel))
            fp_count[fpstr] += 1
            folder_stats[folder][status] += 1
            key = (folder, fpstr)
            if key not in fp_sample or len(raw) < fp_sample[key][0]:
                fp_sample[key] = (len(raw), p, rel)
        except Exception as e:
            errs_here.append(("row", repr(e), last_frame()))
            folder_stats[folder]["failed"] += 1
            fpstr = "?"
            status = "failed"
        for st, er, fr in errs_here:
            errors.append((rel, st, er, fr))
            k = (st, er[:80], fr)
            if k not in err_sample or len(raw) < err_sample[k][0]:
                err_sample[k] = (len(raw), p, rel)
        fmt_rows.append({"file": rel, "folder": folder, "bytes": len(raw), "status": status, "format": fpstr,
                         "top_keys": ",".join(sorted(d.keys()))[:120], "tiledversion": d.get("tiledversion") or d.get("version") or "",
                         "errors": " || ".join("%s: %s @ %s" % e for e in errs_here)})
        lvl_info[rel] = {"w": d.get("width"), "h": d.get("height"), "status": status, "format": fpstr,
                         "objectives": [str(props.get("objective%d" % i)) for i in (1, 2, 3) if props.get("objective%d" % i)],
                         "object_types": dict(otypes), "layers": sorted({str(L.get("name")) for L in as_list(d.get("layers")) if isinstance(L, dict)}),
                         "bytes": len(raw), "errors": [e[0] + ":" + e[1][:60] for e in errs_here]}

# ------------------------------------------------------------------ outputs
rows.sort(key=lambda r: -r["score"])
if rows:
    with open(os.path.join(OUT, "levels_report.csv"), "w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)
if obj_rows:
    with open(os.path.join(OUT, "objects_report.csv"), "w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(obj_rows[0].keys()))
        w.writeheader()
        w.writerows(obj_rows)
if fmt_rows:
    with open(os.path.join(OUT, "formats.csv"), "w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(fmt_rows[0].keys()))
        w.writeheader()
        w.writerows(fmt_rows)


def flat(rel):
    return rel.replace("/", "_")


os.makedirs(os.path.join(OUT, "top_levels"), exist_ok=True)
for score, p, rel in sorted(copies, reverse=True)[:15]:
    shutil.copy(p, os.path.join(OUT, "top_levels", flat(rel)))
os.makedirs(os.path.join(OUT, "rare_object_levels"), exist_ok=True)
for rel in sorted(rare_levels):
    shutil.copy(os.path.join(ASSETS, rel), os.path.join(OUT, "rare_object_levels", flat(rel)))
os.makedirs(os.path.join(OUT, "format_samples"), exist_ok=True)
copied = set()
budget = [3000000]          # keep the artifact small (slow route to GitHub)


def take(sz, p, rel):
    if rel in copied or sz > 400000 or sz > budget[0]:
        return
    shutil.copy(p, os.path.join(OUT, "format_samples", flat(rel)))
    copied.add(rel)
    budget[0] -= sz


for (folder, fpstr), (sz, p, rel) in sorted(fp_sample.items(), key=lambda kv: kv[1][0]):
    if len(copied) < 30:
        take(sz, p, rel)
for k, (sz, p, rel) in sorted(err_sample.items(), key=lambda kv: kv[1][0]):
    if len(copied) < 40:
        take(sz, p, rel)


# ---- level_index.json (B5-b item 2, built from the real files)
index = []
for rel in sorted(set(lvl_info) | set(txt_levels)):
    k = level_kind(rel)
    if not k:
        continue
    fam, num, loc = k
    e = {"number": num, "local_number": loc, "family": fam, "path": rel, "ext": rel.rsplit(".", 1)[-1]}
    if rel in lvl_info:
        i = lvl_info[rel]
        dial = {"ok": "new-tiled", "old": "old-tiled (other dialect, readable)", "partial": "partial (some stage failed)", "failed": "failed"}[i["status"]]
        e.update(dialect=dial, w=i["w"], h=i["h"], bytes=i["bytes"], objectives=i["objectives"], object_types=i["object_types"], layers=i["layers"], format=i["format"])
        if i["errors"]: e["errors"] = i["errors"]
    else:
        e.update(dialect="basic-txt (readFileBasicTxt)", **txt_levels[rel])
    th = LEVEL_THEME_HINT.get(fam)
    if th: e["theme_hint"] = th
    index.append(e)
have = {e["number"] for e in index if e["number"] and e["family"].startswith("world")}
miss, start = [], None
for n in range(1, 381):
    if n not in have:
        start = n if start is None else start
    elif start is not None:
        miss.append([start, n - 1]); start = None
if start is not None: miss.append([start, 380])
json.dump({"version": 2, "source": "analyze.py v2 on the real APK assets", "missing_global_numbers_1_380": miss, "levels": index},
          open(os.path.join(OUT, "level_index.json"), "w"), indent=0, ensure_ascii=False)

import re as _re
_gen = _re.compile(r"^(.+)_(\d+)$")
_sheet_names = {t[0] for t in old_tilesets}
unused_all = sorted(k for k in defined if used[k] == 0)
unused = [k for k in unused_all if not (_gen.match(k) and defined[k] in _sheet_names)]
unused_generated = len(unused_all) - len(unused)
S = []
st_tot = collections.Counter(r["status"] for r in rows)
S.append("TILED LEVEL FILES FOUND: %d   (status: %s)" % (len(rows) + sum(1 for r in fmt_rows if r["status"] == "failed"), ", ".join("%s=%d" % kv for kv in sorted(st_tot.items()))))
S.append("LEVEL INDEX: %d entries (%d basic-txt levels); global numbers 1-380 without any file: %s" % (len(index), len(txt_levels), miss))
S.append("")
S.append("LAYER NAMES: " + ", ".join("%s(%d)" % kv for kv in layer_names.most_common()))
S.append("LEVEL PROPERTY NAMES: " + ", ".join("%s(%d)" % kv for kv in prop_names.most_common()))
S.append("TILE PROPERTY NAMES: " + ", ".join("%s(%d)" % kv for kv in tile_prop_names.most_common()))
S.append("OBJECTIVE TYPES: " + ", ".join("%s(%d)" % kv for kv in objective_types.most_common()))
S.append("OBJECT TYPES (objectgroup): " + ", ".join("%s(%d)" % kv for kv in object_types.most_common()))
S.append("")
S.append("PER FOLDER (ok = modern dialect, old = other dialect parsed, partial = some stage failed, failed):")
for fo in sorted(folder_stats):
    S.append("  %-34s %s" % (fo, ", ".join("%s=%d" % kv for kv in sorted(folder_stats[fo].items()))))
S.append("")
S.append("FORMAT FINGERPRINTS (count, fingerprint):")
for fpstr, n in fp_count.most_common(25):
    S.append("  %4d  %s" % (n, fpstr))
S.append("")
S.append("OLD-STYLE TILESETS WITHOUT PER-TILE IMAGES (name, image, tilecount, columns: count) [tile names there are generated as <tileset>_<id>]: %d" % len(old_tilesets))
for k, n in old_tilesets.most_common(20):
    S.append("  %s: %d" % (k, n))
S.append("")
S.append("RARE / UNKNOWN OBJECT TYPES -> levels copied to rare_object_levels/ (%d):" % len(rare_levels))
for rel in sorted(rare_levels):
    S.append("  %s  %s" % (rel, ",".join(sorted(rare_levels[rel]))))
S.append("")
S.append("DEFINED BUT NEVER PLACED IN ANY LEVEL (%d; plus %d generated sheet-tile names not listed):" % (len(unused), unused_generated))
S.append(", ".join("%s[%s]" % (k, defined[k]) for k in unused))
S.append("")
S.append("MOST USED TILES: " + ", ".join("%s:%d" % kv for kv in used.most_common(40)))
S.append("")
S.append("TOP 15 MOST COMPLEX LEVELS (file score levers gates tags bosses obj):")
for r in rows[:15]:
    S.append("%s  score=%s levers=%s gates=%s tags=%s bosses=%s obj=%s" % (
        r["file"], r["score"], r["levers"], r["gates"], r["tag_tiles"], r["bosses"] or "-", r["objectives"] or "-"))
S.append("")
grp = collections.defaultdict(list)
for rel, st, er, fr in errors:
    grp[(st, er[:100], fr)].append(rel)
S.append("STAGE ERRORS (%d files affected; grouped by stage / error / code line):" % len({e[0] for e in errors}))
for (st, er, fr), rels in sorted(grp.items(), key=lambda kv: -len(kv[1])):
    S.append("  [%s] %s  @ %s  x%d  e.g. %s" % (st, er, fr, len(rels), ", ".join(rels[:4])))
S.append("")
mg = collections.defaultdict(list)
for n, sz, hx, en in non_json:
    mg[hx[:8] if hx != "json-but-not-tiled" else hx].append((n, sz, en))
S.append("NON-JSON / UNKNOWN DATA FILES: %d, grouped by first 4 bytes (hex) : count, size range, mean entropy, example" % len(non_json))
for hx, v in sorted(mg.items(), key=lambda kv: -len(kv[1])):
    sizes = [x[1] for x in v]
    S.append("  %-18s n=%d size=%d..%d entropy=%.2f e.g. %s" % (hx, len(v), min(sizes), max(sizes), sum(x[2] for x in v) / len(v), v[0][0]))
text = "\n".join(S)
open(os.path.join(OUT, "summary.txt"), "w", encoding="utf-8").write(text)
print(text[:7000])
