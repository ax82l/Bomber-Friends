import sys, os, json, csv, math, shutil, collections, base64, zlib, gzip, struct

ASSETS = sys.argv[1] if len(sys.argv) > 1 else "apk_out/assets"
OUT = "report"
os.makedirs(OUT, exist_ok=True)


def tile_name(t):
    img = t.get("image", "")
    return os.path.splitext(os.path.basename(img))[0]


def decode_data(L):
    d = L.get("data")
    if isinstance(d, list):
        return d
    if isinstance(d, str) and L.get("encoding") == "base64":
        raw = base64.b64decode(d)
        if L.get("compression") == "zlib":
            raw = zlib.decompress(raw)
        elif L.get("compression") == "gzip":
            raw = gzip.decompress(raw)
        n = len(raw) // 4
        return [x & 0x1FFFFFFF for x in struct.unpack("<%dI" % n, raw[: n * 4])]
    return []


def entropy(b):
    if not b:
        return 0.0
    c = collections.Counter(b)
    n = len(b)
    return -sum(v / n * math.log2(v / n) for v in c.values())


rows = []
defined = {}          # gid-name -> category (from tilesets)
used = collections.Counter()
objective_types = collections.Counter()
prop_names = collections.Counter()
tile_prop_names = collections.Counter()
object_types = collections.Counter()
layer_names = collections.Counter()
non_json = []
errors = []
copies = []

for root, _, files in os.walk(ASSETS):
    for f in sorted(files):
        p = os.path.join(root, f)
        rel = os.path.relpath(p, ASSETS)
        if f.lower().endswith((".png", ".jpg", ".jpeg", ".ogg", ".mp3", ".wav", ".webp", ".ttf", ".otf", ".js", ".html", ".css")):
            continue
        try:
            raw = open(p, "rb").read()
        except Exception:
            continue
        try:
            d = json.loads(raw.decode("utf-8"))
        except Exception:
            non_json.append((rel, len(raw), raw[:16].hex(), round(entropy(raw[:65536]), 2)))
            continue
        if not (isinstance(d, dict) and "layers" in d and "tilesets" in d):
            non_json.append((rel, len(raw), "json-but-not-tiled", 0))
            continue

        try:
            gid = {}
            for ts in d["tilesets"]:
                if not isinstance(ts, dict):
                    continue
                tiles = ts.get("tiles", [])
                items = []
                if isinstance(tiles, dict):
                    for k, t in tiles.items():
                        items.append((int(k), t if isinstance(t, dict) else {}))
                elif isinstance(tiles, list):
                    for t in tiles:
                        if isinstance(t, dict):
                            items.append((int(t.get("id", 0)), t))
                tprops = ts.get("tileproperties", {}) or {}
                for tid, t in items:
                    nm = tile_name(t) if t.get("image") else "%s_%d" % (ts.get("name", "ts"), tid)
                    g = ts.get("firstgid", 1) + tid
                    gid[g] = (ts.get("name", "?"), nm)
                    defined[nm] = ts.get("name", "?")
                    for tp in t.get("properties", []) if isinstance(t.get("properties"), list) else []:
                        tile_prop_names[tp["name"]] += 1
                    for pn in (tprops.get(str(tid), {}) or {}):
                        tile_prop_names[pn] += 1
                if not items and ts.get("tilecount"):
                    for i in range(ts["tilecount"]):
                        nm = "%s_%d" % (ts.get("name", "ts"), i)
                        gid[ts.get("firstgid", 1) + i] = (ts.get("name", "?"), nm)
                        defined[nm] = ts.get("name", "?")

            per_layer = {}
            names = collections.Counter()
            props = {}
            objs = []
            for L in d["layers"]:
                layer_names[L.get("name", "?")] += 1
                for pr in L.get("properties", []) or []:
                    props[pr["name"]] = pr["value"]
                    prop_names[pr["name"]] += 1
                if L.get("type") == "tilelayer":
                    c = collections.Counter(x for x in decode_data(L) if x)
                    per_layer[L["name"]] = sum(c.values())
                    for g, n in c.items():
                        nm = gid.get(g, ("?", "gid%d" % g))[1]
                        names[nm] += n
                        used[nm] += n
                elif L.get("type") == "objectgroup":
                    for o in L.get("objects", []):
                        objs.append(o)
                        object_types[(o.get("type") or o.get("class") or o.get("name") or "?")] += 1

            for k, v in props.items():
                if k.startswith("objective") and isinstance(v, str) and v:
                    objective_types[v.split(",")[0]] += 1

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
                                        if not k.startswith("objective") and k != "monstertypes"),
            })
            copies.append((score, p, rel))
        except Exception as e:
            errors.append((rel, repr(e)))

rows.sort(key=lambda r: -r["score"])
if rows:
    with open(os.path.join(OUT, "levels_report.csv"), "w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)

# most complex levels, copied for upload
os.makedirs(os.path.join(OUT, "top_levels"), exist_ok=True)
for score, p, rel in sorted(copies, reverse=True)[:15]:
    shutil.copy(p, os.path.join(OUT, "top_levels", rel.replace(os.sep, "_")))

unused = sorted(k for k in defined if used[k] == 0)
S = []
S.append("TILED LEVEL FILES FOUND: %d" % len(rows))
S.append("")
S.append("LAYER NAMES: " + ", ".join("%s(%d)" % kv for kv in layer_names.most_common()))
S.append("LEVEL PROPERTY NAMES: " + ", ".join("%s(%d)" % kv for kv in prop_names.most_common()))
S.append("TILE PROPERTY NAMES: " + ", ".join("%s(%d)" % kv for kv in tile_prop_names.most_common()))
S.append("OBJECTIVE TYPES: " + ", ".join("%s(%d)" % kv for kv in objective_types.most_common()))
S.append("OBJECT TYPES (objectgroup): " + ", ".join("%s(%d)" % kv for kv in object_types.most_common()))
S.append("")
S.append("DEFINED BUT NEVER PLACED IN ANY LEVEL (%d):" % len(unused))
S.append(", ".join("%s[%s]" % (k, defined[k]) for k in unused))
S.append("")
S.append("MOST USED TILES: " + ", ".join("%s:%d" % kv for kv in used.most_common(40)))
S.append("")
S.append("TOP 15 MOST COMPLEX LEVELS (file score levers gates tags bosses):")
for r in rows[:15]:
    S.append("%s  score=%s levers=%s gates=%s tags=%s bosses=%s obj=%s" % (
        r["file"], r["score"], r["levers"], r["gates"], r["tag_tiles"], r["bosses"] or "-", r["objectives"] or "-"))
S.append("")
S.append("FILES THAT FAILED TO PARSE (%d):" % len(errors))
for e in errors[:30]:
    S.append("%s  %s" % e)
S.append("")
S.append("NON-JSON / UNKNOWN DATA FILES (name, size, first 16 bytes, entropy): %d" % len(non_json))
for n in non_json[:60]:
    S.append("%s  %d  %s  %s" % n)

text = "\n".join(S)
open(os.path.join(OUT, "summary.txt"), "w", encoding="utf-8").write(text)
print(text[:6000])
