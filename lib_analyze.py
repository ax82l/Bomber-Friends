#!/usr/bin/env python3
"""lib_analyze.py <libMyGame.so> <lib_queries.txt> <out_dir> [--objdump arm-linux-gnueabihf-objdump] [--selftest-dis FILE]
Text analysis of an ARM32 .so using binutils only (readelf, objdump, c++filt). Outputs (each < 5 MB):
  diagnostics.txt strings_xrefs.txt callgraph.txt function_sizes.txt disasm/<name>.txt
Best effort: string references are resolved for the usual PIC patterns (ldr rX,[pc,#n] + add rX,pc ; movw/movt + add rX,pc ;
absolute literal). Calls are taken from bl/blx/b.w targets (objdump names PLT stubs as <sym@plt>)."""
import sys, os, re, struct, subprocess, collections, bisect

CAP = 4_500_000
HDR = re.compile(r"^([0-9a-f]+) <(.+)>:$")
INS = re.compile(r"^\s*([0-9a-f]+):\t(.*)$")
CALL = re.compile(r"^(bl|blx|b\.w|b|bx)\s+([0-9a-f]+) <([^>+]+)(?:\+0x([0-9a-f]+))?>")
LDRPC = re.compile(r"^ldr(?:\.w)?\s+(r\d+|ip|sl|fp|lr),\s*\[pc,\s*#-?\d+\].*?\(\s*([0-9a-f]+)\s*<")
ADDPC = re.compile(r"^add(?:\.w)?\s+(r\d+|ip|sl|fp),\s*pc(?:,\s*(r\d+|ip))?\s*(?:[;@].*)?$")
MOVW = re.compile(r"^movw\s+(r\d+|ip),\s*#(\d+)")
MOVT = re.compile(r"^movt\s+(r\d+|ip),\s*#(\d+)")
WORD = re.compile(r"^\.word\s+(0x[0-9a-f]+)")


def sh(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, errors="replace", **kw).stdout


def read_symbols(so):
    """FUNC symbols from .dynsym/.symtab via readelf -sW -> {addr(even): (mangled, size, thumb)}"""
    funcs = {}
    for line in sh(["readelf", "-sW", "--dyn-syms", so]).splitlines() + sh(["readelf", "-sW", so]).splitlines():
        p = line.split()
        if len(p) >= 8 and p[3] == "FUNC" and p[1] != "00000000":
            try:
                a = int(p[1], 16); size = int(p[2], 0)
            except ValueError:
                continue
            name = p[7].split("@")[0]
            if size > 0 and (a & ~1) not in funcs:
                funcs[a & ~1] = (name, size, bool(a & 1))
    return funcs


def demangle(names):
    names = list(names)
    out = sh(["c++filt"], input="\n".join(names) + "\n").splitlines() if names else []
    return dict(zip(names, out)) if len(out) == len(names) else {n: n for n in names}


def load_segments(so):
    """PT_LOAD segments of an ELF32 little-endian file -> [(vaddr, bytes)]"""
    d = open(so, "rb").read()
    assert d[:4] == b"\x7fELF" and d[4] == 1 and d[5] == 1, "not ELF32 LE"
    phoff, = struct.unpack_from("<I", d, 28); phentsize, phnum = struct.unpack_from("<HH", d, 42)
    segs = []
    for i in range(phnum):
        t, off, va, pa, fsz, msz, fl, al = struct.unpack_from("<8I", d, phoff + i * phentsize)
        if t == 1 and fsz: segs.append((va, d[off:off + fsz]))
    return segs



def make_reader(segs):
    """readw(vaddr) -> 32-bit little-endian word taken from the ELF FILE BYTES (PT_LOAD vaddr -> offset), or None"""
    ss = sorted(segs, key=lambda x: x[0]); starts = [x[0] for x in ss]

    def readw(va):
        i = bisect.bisect_right(starts, va) - 1
        if i < 0: return None
        base, b = ss[i]; off = va - base
        if 0 <= off and off + 4 <= len(b): return struct.unpack_from("<I", b, off)[0]
        return None
    return readw


def make_namer(funcs, plt=None):
    """call target address -> NAMED function only if it is a symbol start or lies inside a symbol's size; else local_<hex>.
    (objdump labels 'nearest symbol + offset', which names unsymbolised helpers wrongly.)"""
    starts = sorted(funcs)

    def name_of(t):
        i = bisect.bisect_right(starts, t & ~1) - 1
        if i >= 0:
            a = starts[i]
            if (t & ~1) < a + funcs[a][1]: return funcs[a][0]
        if plt:
            n = plt(t)
            if n: return n
        return "local_%x" % t
    return name_of



def make_bytes_reader(segs):
    ss = sorted(segs, key=lambda x: x[0]); starts = [x[0] for x in ss]

    def rb(va, n):
        i = bisect.bisect_right(starts, va) - 1
        if i < 0: return None
        base, b = ss[i]; off = va - base
        if 0 <= off < len(b): return b[off:off + n]
        return None
    return rb


def read_plt_map(so, rb=None):
    """{GOT slot address: symbol name} from DT_JMPREL (R_ARM_JUMP_SLOT) via PT_DYNAMIC, reading the file bytes directly."""
    d = open(so, "rb").read()
    rb = rb or make_bytes_reader(load_segments(so))
    phoff, = struct.unpack_from("<I", d, 28); phentsize, phnum = struct.unpack_from("<HH", d, 42)
    dyn = None
    for i in range(phnum):
        t, off, va, pa, fsz, msz, fl, al = struct.unpack_from("<8I", d, phoff + i * phentsize)
        if t == 2: dyn = (off, fsz)
    if not dyn: return {}
    tags = {}
    for j in range(0, dyn[1] // 8):
        tag, val = struct.unpack_from("<II", d, dyn[0] + j * 8)
        if tag == 0: break
        tags.setdefault(tag, val)
    need = (5, 6, 23, 2)
    if not all(k in tags for k in need): return {}
    strtab, symtab, jmprel, pltrelsz = tags[5], tags[6], tags[23], tags[2]
    esz = 12 if tags.get(20) == 7 else 8
    out = {}
    raw = rb(jmprel, pltrelsz) or b""
    for k in range(len(raw) // esz):
        r_off, r_info = struct.unpack_from("<II", raw, k * esz)
        if (r_info & 0xFF) != 22: continue                       # R_ARM_JUMP_SLOT
        sym = r_info >> 8
        e = rb(symtab + 16 * sym, 16)
        if not e or len(e) < 16: continue
        name_off, = struct.unpack_from("<I", e, 0)
        nb = rb(strtab + name_off, 300) or b""
        out[r_off] = nb.split(b"\x00")[0].decode("ascii", "replace")
    return out


def _rot_imm(w):
    imm8 = w & 0xFF; r = 2 * ((w >> 8) & 0xF)
    return ((imm8 >> r) | (imm8 << (32 - r))) & 0xFFFFFFFF if r else imm8


def make_plt_resolver(readw, plt_map, stats=None):
    """address of an ARM PLT stub (add ip,pc,#a; add ip,ip,#b; ldr pc,[ip,#c]!) -> symbol name, via GOT slot = A+8+a+b+c"""
    cache = {}

    def resolve(t):
        if t in cache: return cache[t]
        name = None
        w0, w1, w2 = readw(t), readw(t + 4), readw(t + 8)
        if None not in (w0, w1, w2) and (w0 & 0xFFFFF000) == 0xE28FC000 and (w1 & 0xFFFFF000) == 0xE28CC000 and (w2 & 0xFFFFF000) == 0xE5BCF000:
            got = (t + 8 + _rot_imm(w0) + _rot_imm(w1) + (w2 & 0xFFF)) & 0xFFFFFFFF
            name = plt_map.get(got)
            if stats is not None: stats["plt_stubs_decoded"] += 1; stats["plt_stubs_named" if name else "plt_stubs_got_not_in_relocs"] += 1
        elif stats is not None and readw(t) is not None:
            stats["plt_decode_failed"] += 1
            if stats["plt_decode_failed"] <= 3: stats["plt_decode_failed_example_0x%x_words_%s" % (t, "_".join("%08x" % (x or 0) for x in (w0, w1, w2)))] += 1
        cache[t] = name
        return name
    return resolve


def cstring(rb, va, limit=80):
    """printable C string at va (or None). Escapes backslash, quote, newline, tab; cuts at `limit` characters."""
    b = rb(va, 400)
    if not b: return None
    i = b.find(b"\x00")
    if i < 1: return None                                           # empty string / no terminator within 400 bytes
    t = b[:i]
    if any((c < 0x20 and c not in (9, 10, 13)) or c > 0x7e for c in t): return None
    txt = t.decode("ascii")
    for a, r in (("\\", "\\\\"), ('"', '\\"'), ("\n", "\\n"), ("\t", "\\t"), ("\r", "\\r")): txt = txt.replace(a, r)
    return txt if len(txt) <= limit else txt[:limit] + "..."


ADR = re.compile(r"^adr(?:\.w)?\s+(r\d+|ip|sl|fp),\s*([0-9a-f]+)\b")
CMPCH = re.compile(r"^(?:cmp|cmp\.w|cmn)\s+(?:r\d+|ip),\s*#(\d+)\b")
SUBCH = re.compile(r"^subs?(?:\.w)?\s+(?:r\d+|ip),\s*(?:(?:r\d+|ip),\s*)?#(\d+)\b")


def annotate(lines, thumb, readw, rb):
    """objdump function text -> (annotated lines, [(insn_addr, target, text)] in order of first use).
    Strings: add rX,pc after ldr rX,[pc,#n] / movw+movt / adr. Characters: cmp/subs rX,#imm with a printable imm."""
    regs = {}; out = []; found = []; seen = set()
    for line in lines:
        m = INS.match(line)
        note = None
        if m:
            addr = int(m.group(1), 16); txt = m.group(2).strip()
            l = LDRPC.match(txt)
            if l:
                w = readw(int(l.group(2), 16))
                if w is not None: regs[l.group(1)] = w
                else: regs.pop(l.group(1), None)
            else:
                mw = MOVW.match(txt); mt = MOVT.match(txt); a2 = ADDPC.match(txt); ad = ADR.match(txt)
                tgt = None
                if mw: regs[mw.group(1)] = int(mw.group(2))
                elif mt: regs[mt.group(1)] = (regs.get(mt.group(1), 0) & 0xFFFF) | (int(mt.group(2)) << 16)
                elif a2:
                    base = regs.get(a2.group(2) if a2.group(2) else a2.group(1))
                    if base is not None:
                        tgt = (base + addr + (4 if thumb else 8)) & 0xFFFFFFFF; regs[a2.group(1)] = tgt
                elif ad:
                    tgt = int(ad.group(2), 16)
                if tgt is not None:
                    s_ = cstring(rb, tgt)
                    if s_ is not None:
                        note = '"%s"' % s_
                        if tgt not in seen: seen.add(tgt); found.append((addr, tgt, s_))
                else:
                    c = CMPCH.match(txt) or SUBCH.match(txt)
                    if c and 0x20 <= int(c.group(1)) <= 0x7e:
                        ch = chr(int(c.group(1)))
                        note = "'%s'" % ("\\'" if ch == "'" else ("\\\\" if ch == "\\" else ch))
        out.append(line + ("   ; " + note if note else ""))
    return out, found


def find_strings(segs, queries):
    """queries: [(text, contains)] -> {text: [addr,...]}; matches 'text\\0' at any offset (also merged suffixes)"""
    res = {}
    for text, contains in queries:
        pat = text.encode("utf-8", "replace")
        hits = []
        for va, b in segs:
            start = 0
            needle = pat if contains else pat + b"\x00"
            while True:
                i = b.find(needle, start)
                if i < 0: break
                if contains:                                    # report the start of the containing string
                    s = b.rfind(b"\x00", 0, i) + 1
                    hits.append(va + s)
                else:
                    if i == 0 or b[i - 1] == 0 or True:         # exact start or merged suffix
                        hits.append(va + i)
                start = i + 1
        res[text] = sorted(set(hits))
    return res


def parse_dis(lines, funcs, wanted, readw=None, plt=None):
    """Streaming parse of objdump -d text. Returns callers, callees, strxrefs, stats"""
    callees = collections.defaultdict(set); callers = collections.defaultdict(set)
    strx = collections.defaultdict(set)
    st = collections.Counter()
    cur = None; thumb = True; ev = []
    name_of = make_namer(funcs, plt)
    readw = readw or (lambda va: None)

    def flush():
        if cur is None: return
        regs = {}
        for e in ev:
            if e[0] == "ldr":
                _, addr, rd, L = e
                w = readw(L)                                   # the literal word comes from the ELF bytes, never from objdump text
                if w is not None: regs[rd] = w; st["ldr_literal_resolved"] += 1
                else: regs.pop(rd, None); st["ldr_literal_unresolved"] += 1
                if rd in regs and regs[rd] in wanted: strx[regs[rd]].add(cur); st["abs_xref"] += 1
            elif e[0] == "movw": regs[e[2]] = e[3]
            elif e[0] == "movt": regs[e[2]] = (regs.get(e[2], 0) & 0xFFFF) | (e[3] << 16)
            elif e[0] == "addpc":
                _, addr, rd, rm = e
                base = regs.get(rm if rm else rd)
                if base is None: continue
                t = (base + addr + (4 if thumb else 8)) & 0xFFFFFFFF
                regs[rd] = t; st["pcrel_targets"] += 1
                if readw(t) is not None: st["pcrel_targets_inside_image"] += 1
                if t in wanted: strx[t].add(cur); st["pcrel_xref"] += 1
    for line in lines:
        line = line.rstrip("\n")
        m = HDR.match(line)
        if m:
            flush(); ev = []
            a = int(m.group(1), 16); cur = m.group(2)
            thumb = funcs.get(a & ~1, (None, 0, True))[2]
            st["functions_seen"] += 1
            continue
        m = INS.match(line)
        if not m or cur is None: continue
        addr = int(m.group(1), 16); txt = m.group(2).strip()
        c = CALL.match(txt)
        if c:
            callee = c.group(3)
            if callee.endswith("@plt"): callee = callee[:-4]; st["calls_plt_label"] += 1
            else:
                callee = name_of(int(c.group(2), 16))
                st["calls_local_unnamed" if callee.startswith("local_") else "calls_named"] += 1
            if callee != cur:
                callees[cur].add(callee); callers[callee].add(cur)
            continue
        l = LDRPC.match(txt)
        if l: ev.append(("ldr", addr, l.group(1), int(l.group(2), 16))); continue
        a2 = ADDPC.match(txt)
        if a2: ev.append(("addpc", addr, a2.group(1), a2.group(2))); continue
        mw = MOVW.match(txt)
        if mw: ev.append(("movw", addr, mw.group(1), int(mw.group(2)))); continue
        mt = MOVT.match(txt)
        if mt: ev.append(("movt", addr, mt.group(1), int(mt.group(2)))); continue
    flush()
    return callers, callees, strx, st


def read_queries(path):
    sec = None; q = collections.defaultdict(list)
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.rstrip("\n")
        if not line.strip() or line.lstrip().startswith("#"): continue
        if line.startswith("[") and line.rstrip().endswith("]"): sec = line.strip()[1:-1]; continue
        if sec: q[sec].append(line)
    return q


def cap(text):
    return text if len(text) <= CAP else text[:CAP] + "\n... TRUNCATED (output cap %d bytes)\n" % CAP


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    so, qpath, out = a[0], a[1], a[2]
    objdump = "arm-linux-gnueabihf-objdump"
    if "--objdump" in sys.argv: objdump = sys.argv[sys.argv.index("--objdump") + 1]
    os.makedirs(os.path.join(out, "disasm"), exist_ok=True)
    os.makedirs(os.path.join(out, "disasm_raw"), exist_ok=True)
    diag = []
    Q = read_queries(qpath)
    funcs = read_symbols(so)
    dem = demangle([v[0] for v in funcs.values()])
    byname = {}
    for addr, (mn, size, th) in funcs.items(): byname.setdefault(dem.get(mn, mn), []).append(addr)
    diag.append("FUNC symbols with size: %d (thumb: %d)" % (len(funcs), sum(1 for v in funcs.values() if v[2])))
    segs = load_segments(so)
    rb = make_bytes_reader(segs); readw = make_reader(segs)
    plt_map = read_plt_map(so, rb)
    plt_stats = collections.Counter()
    plt = make_plt_resolver(readw, plt_map, plt_stats)
    diag.append("PLT: %d JUMP_SLOT relocations read from DT_JMPREL" % len(plt_map))
    qs = [((l[1:] if l.startswith("~") else l), l.startswith("~")) for l in Q.get("strings", [])]
    saddr = find_strings(segs, qs)
    wanted = {x for v in saddr.values() for x in v}
    diag.append("string queries: %d, found: %d" % (len(qs), sum(1 for v in saddr.values() if v)))
    # whole-library disassembly -> streaming parse
    dis_path = os.path.join(out, "_lib.dis")
    with open(dis_path, "w") as f:
        subprocess.run([objdump, "-d", "-w", "--no-show-raw-insn", so], stdout=f, stderr=subprocess.DEVNULL)
    diag.append("disassembly: %d bytes" % os.path.getsize(dis_path))
    with open(dis_path, errors="replace") as f:
        callers, callees, strx, st = parse_dis(f, funcs, wanted, readw, plt)
    st.update(plt_stats)
    os.remove(dis_path)                                   # keep the artifact small
    diag.append("string queries with at least one resolved function reference: %d of %d" % (sum(1 for v in saddr.values() if any(strx.get(h) for h in v)), len(saddr)))
    diag.append("parser stats: " + ", ".join("%s=%d" % kv for kv in sorted(st.items())))
    mn2dem = lambda n: dem.get(n, n)
    # (a) strings
    o = []
    addr2func = lambda x: x
    for text, contains in qs:
        hs = saddr[text]
        o.append("### %s%s   addresses (%d): %s%s" % ("~" if contains else "", text, len(hs), ", ".join("0x%x" % h for h in hs[:12]) or "NOT FOUND", " ..." if len(hs) > 12 else ""))
        fs = sorted({mn2dem(fn) for h in hs for fn in strx.get(h, ())})
        o += ["    " + x for x in fs[:60]] or ["    (no function reference resolved - see diagnostics.txt: unresolved patterns are possible)"]
        if len(fs) > 60: o.append("    ... %d more functions" % (len(fs) - 60))
    open(os.path.join(out, "strings_xrefs.txt"), "w").write(cap("\n".join(o) + "\n"))
    # (b) callgraph
    def match(q):
        if q.startswith("addr:"):
            ad = int(q[5:], 16) & ~1
            return [(mn2dem(funcs[ad][0]), ad)] if ad in funcs else []
        return [(n, ad[0]) for n, ad in sorted(byname.items()) if q in n]
    o = ["# Callers/callees are DIRECT calls only (bl/blx/b.w with an address). Virtual / indirect calls (blx rN, vtable) are invisible,",
         "# so an empty callers list is normal. 'local_<addr>' = a branch target that is not inside any named function (outlined helper,",
         "# e.g. a string compare/ctor); objdump would label it with the nearest symbol + offset, which is wrong and is NOT used.",
         "# A leading '*' in lib_queries.txt [functions] lists up to 80 matches instead of 6."]
    for q in Q.get("functions", []):
        full = q.startswith("*"); q = q[1:] if full else q
        ms = match(q)
        o.append("### %s   (%d match%s)" % (q, len(ms), "" if len(ms) == 1 else "es"))
        for n, ad in ms[:80 if full else 6]:
            mn = funcs[ad][0]
            cl = sorted(mn2dem(x) for x in callers.get(mn, ())); ce = sorted(mn2dem(x) for x in callees.get(mn, ()))
            o.append("  - %s @0x%x size=%d" % (n, ad, funcs[ad][1]))
            o.append("    callers (%d): %s" % (len(cl), "; ".join(cl[:60]) if cl else "none found (direct calls only)"))
            o.append("    callees (%d): %s" % (len(ce), "; ".join(ce[:80]) if ce else "none"))
    open(os.path.join(out, "callgraph.txt"), "w").write(cap("\n".join(o) + "\n"))
    # (c) disasm of requested functions (annotated: strings loaded by add rX,pc / adr, and printable chars in cmp/subs)
    def dis_range(ad):
        return sh([objdump, "-d", "-w", "--no-show-raw-insn", "--start-address=0x%x" % ad, "--stop-address=0x%x" % (ad + funcs[ad][1]), so])
    for q in Q.get("disasm", []):
        for n, ad in match(q)[:3]:
            lines, _ = annotate(dis_range(ad).splitlines(), funcs[ad][2], readw, rb)
            fn = re.sub(r"[^A-Za-z0-9_.-]+", "_", n)[:90] + "_%x.txt" % ad
            open(os.path.join(out, "disasm", fn), "w").write(cap("# %s  @0x%x  size=%d  thumb=%s   (annotations after ';' = string loaded by add rX,pc / adr, or ASCII char in cmp/subs)\n%s\n" % (n, ad, funcs[ad][1], funcs[ad][2], "\n".join(lines))))
        if not match(q): diag.append("disasm: no function matches '%s'" % q)
    # (c1b) [disasm_raw]: same as [disasm] but WITH the raw instruction bytes (to recover constants hidden in literal pools that objdump mis-decodes)
    for q in Q.get("disasm_raw", []):
        for n, ad in match(q)[:3]:
            txt = sh([objdump, "-d", "-w", "--start-address=0x%x" % ad, "--stop-address=0x%x" % (ad + funcs[ad][1]), so])
            fn = re.sub(r"[^A-Za-z0-9_.-]+", "_", n)[:90] + "_%x.txt" % ad
            open(os.path.join(out, "disasm_raw", fn), "w").write(cap("# RAW %s @0x%x size=%d\n%s\n" % (n, ad, funcs[ad][1], txt)))
        if not match(q): diag.append("disasm_raw: no function matches '%s'" % q)
    # (c2) [strings_in]: every string literal referenced by a function, in order of first use
    o = ["# [strings_in]: string literals loaded by each function (add rX,pc / adr targets that are printable C strings), sorted by first use.",
         "# columns: instruction address, string address, text. Strings reached by other patterns (absolute pointers, tables) are not listed."]
    for q in Q.get("strings_in", []):
        ms = match(q)
        o.append("### %s   (%d match%s)" % (q, len(ms), "" if len(ms) == 1 else "es"))
        for n, ad in ms[:3]:
            _, found = annotate(dis_range(ad).splitlines(), funcs[ad][2], readw, rb)
            o.append("  - %s @0x%x size=%d   (%d strings)" % (n, ad, funcs[ad][1], len(found)))
            o += ["    0x%x  0x%x  \"%s\"" % f for f in found]
        if not ms: diag.append("strings_in: no function matches '%s'" % q)
    open(os.path.join(out, "strings_in.txt"), "w").write(cap("\n".join(o) + "\n"))
    # (d) sizes
    o = ["# size thumb address demangled-name"]
    for line in Q.get("sizes", []):
        k = line.split()
        if len(k) == 2 and k[1].isdigit():
            n = int(k[1])
            sel = sorted(funcs.items(), key=lambda kv: -kv[1][1])[:n] if k[0] == "top" else sorted([kv for kv in funcs.items() if kv[1][1] <= n], key=lambda kv: kv[1][1])
            o.append("## %s %d (%d rows)" % (k[0], n, len(sel)))
            o += ["%d %s 0x%x %s" % (v[1], "T" if v[2] else "A", a2, mn2dem(v[0])[:160]) for a2, v in sel]
    open(os.path.join(out, "function_sizes.txt"), "w").write(cap("\n".join(o) + "\n"))
    open(os.path.join(out, "diagnostics.txt"), "w").write("\n".join(diag) + "\n")
    print("\n".join(diag))


if __name__ == "__main__":
    main()
