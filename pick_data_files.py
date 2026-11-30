#!/usr/bin/env python3
"""pick_data_files.py <assets_dir> <out_dir> [max_total_mb=25] [max_file_mb=2]
Collects every NON-MEDIA data file of the extracted APK assets/ into <out_dir>/data-files.zip and writes
data-files_manifest.txt (included) and data-files_skipped.txt (skipped + reason). Read-only on the input."""
import os, sys, zipfile, collections
src, out = sys.argv[1], sys.argv[2]
MAX_TOTAL = float(sys.argv[3]) * 1048576 if len(sys.argv) > 3 else 25 * 1048576
MAX_FILE = float(sys.argv[4]) * 1048576 if len(sys.argv) > 4 else 2 * 1048576
MEDIA = {".png", ".jpg", ".jpeg", ".webp", ".gif", ".ogg", ".mp3", ".wav", ".m4a", ".mp4", ".webm", ".ktx", ".pvr", ".ccz"}
AD_DIRS = ("audience_network/", "iads/", "ad-viewer/", "bm_networks/", "dexopt/")   # third-party ad SDK payloads, not game data
AD_EXT = {".dex", ".prof", ".profm"}
os.makedirs(out, exist_ok=True)
inc, skipped = [], []
for root, _, files in os.walk(src):
    for f in sorted(files):
        p = os.path.join(root, f)
        rel = os.path.relpath(p, src).replace(os.sep, "/")
        ext = os.path.splitext(f)[1].lower()
        size = os.path.getsize(p)
        if ext in MEDIA: skipped.append((rel, size, "media")); continue
        if rel.startswith(AD_DIRS) or ext in AD_EXT or rel.startswith(("ia_", "fyb_")): skipped.append((rel, size, "ad-sdk payload")); continue
        if ext == "" and len(f) == 16 and f.isalnum() and "/" not in rel: skipped.append((rel, size, "16-char extensionless blob (encrypted-looking, entropy ~7.9)")); continue
        if size > MAX_FILE: skipped.append((rel, size, "larger than %.1f MB" % (MAX_FILE / 1048576))); continue
        inc.append((rel, size))
zpath = os.path.join(out, "data-files.zip")


def write_zip():
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel, size in sorted(inc):
            z.write(os.path.join(src, rel), "assets/" + rel)
    return os.path.getsize(zpath)


zs = write_zip()
while zs > MAX_TOTAL and inc:          # the 25 MB target is for the ZIP: drop the biggest file, rewrite, repeat (reported)
    rel, size = max(inc, key=lambda x: x[1])
    inc.remove((rel, size)); skipped.append((rel, size, "dropped to keep the zip under %d MB" % (MAX_TOTAL / 1048576)))
    zs = write_zip()
total = sum(s for _, s in inc)
with open(os.path.join(out, "data-files_manifest.txt"), "w") as m:
    m.write("# size path   (%d files, %d bytes uncompressed)\n" % (len(inc), total))
    for rel, size in sorted(inc): m.write("%d %s\n" % (size, rel))
by = collections.defaultdict(list)
for rel, size, why in skipped: by[why].append((rel, size))
with open(os.path.join(out, "data-files_skipped.txt"), "w") as s:
    for why, lst in sorted(by.items()):
        s.write("## %s: %d files, %d bytes\n" % (why, len(lst), sum(x[1] for x in lst)))
        if why != "media":
            for rel, size in sorted(lst): s.write("%d %s\n" % (size, rel))
        else:
            ex = collections.Counter(os.path.splitext(r)[1].lower() for r, _ in lst)
            s.write("   by extension: %s\n" % ", ".join("%s=%d" % kv for kv in ex.most_common()))
print("included %d files (%d bytes), zip %d bytes; skipped %d files" % (len(inc), total, zs, len(skipped)))
