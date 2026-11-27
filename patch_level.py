import sys, os, json

src, dst = sys.argv[1], sys.argv[2]
d = json.load(open(src, encoding="utf-8"))

# map image name -> gid (supports both Tiled formats)
name2gid = {}
for ts in d["tilesets"]:
    tiles = ts.get("tiles", [])
    items = tiles.items() if isinstance(tiles, dict) else [(t["id"], t) for t in tiles]
    for k, t in items:
        img = t.get("image")
        if img:
            nm = os.path.splitext(os.path.basename(img))[0]
            name2gid.setdefault(nm, ts["firstgid"] + int(k))

layers = {L["name"]: L for L in d["layers"]}
tiles = layers["tiles"]
if not isinstance(tiles.get("data"), list):
    sys.exit("This level stores its data encoded (base64). Pick another level for the test.")

W, H = d["width"], d["height"]
box = name2gid.get("brickmaybe")
removed = 0
if box:
    for i, g in enumerate(tiles["data"]):
        if g == box:
            tiles["data"][i] = 0
            removed += 1

placed = 0
bomb = name2gid.get("bombamount")
extras = layers.get("extras_and_items")
ground = layers.get("ground")
if bomb and extras and isinstance(extras.get("data"), list):
    for i in range(W * H):
        if placed >= 6:
            break
        if tiles["data"][i] == 0 and extras["data"][i] == 0 and (not ground or ground["data"][i] != 0):
            extras["data"][i] = bomb
            placed += 1

os.makedirs(os.path.dirname(dst), exist_ok=True)
json.dump(d, open(dst, "w", encoding="utf-8"))
print("size %dx%d | destructible boxes removed: %d | extra bomb powerups placed: %d" % (W, H, removed, placed))
