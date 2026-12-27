#!/usr/bin/env python3
import argparse, collections, json, os, re, statistics, struct, sys

try:
    import pefile
except ImportError:
    sys.exit("gen_walkpack: needs pefile (run it with C:\\Program Files\\Python312\\python.exe)")

HERE = os.path.dirname(os.path.abspath(__file__))
MZ = os.path.dirname(HERE)
GAME = os.path.dirname(MZ)

NAME = "memoryz_walk"
FRAME_BYTES, FRAME_HDR, BALLS, BALL_BYTES = 1216, 16, 120, 10
BHD_HDR = 0xD70
BHD_START, BHD_COUNT, BHD_NCHUNK, BHD_ENDS = 0x08, 0x0C, 0x1B6, 0x1B8
BHD_PTRS = 0x5A0
BDT_HDR = 47
BDT_VERSION = 14
BDT_COPY = b"PFM_[V1.0] (c) 1999 PF.Magic Inc. Babyz.\0"
SCP_MAGIC = b"PFM_[V2.001] (c) 1997 PF. Magic, Inc. Lets not talk about me.\0"
TOK_START, TOK_RANGE, TOK_CUE, TOK_END = 0x40000000, 0x40000036, 0x40000009, 0x40000066
TOK_FUD_ENABLE, TOK_FUD_DISABLE, TOK_FUD_RATE = 0x4000000F, 0x4000000B, 0x4000003C
FUDGER_HEADING = 0
TURN_RATE = 600
TURN_RATE_MIN, TURN_RATE_MAX = 100, 2000
FUD_ACCEL_DIV, FUD_ACCEL_FLOOR = 3.0, 1.0
STAND_NEUTRAL = 47
FIRST_ID = 100000
STOCK_MAIN_COUNT = 698
SOURCES = (0x1EE, 0x1EF)
CHUNK_MAX = 16
MAX_CHUNKS = 499

FPS = 19.3
UNITS_PER_PX = 9.1

SIZE_TABLE = 0x26
BALL0, BALL_FMT = 14, "<hhhbbbB"
HOLD_BALLS = (119, 118)
CARRY_SOURCE = 0x180
TOK_OP_0F = 0x4000000F

def u16(b, o): return struct.unpack_from("<H", b, o)[0]
def u32(b, o): return struct.unpack_from("<I", b, o)[0]

class Rez:
    def __init__(self, path):
        pe = pefile.PE(path, fast_load=True)
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_RESOURCE"]])
        self.pe, self.idx = pe, {}
        for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
            if not t.name: continue
            for n in t.directory.entries:
                if not n.name: continue
                e = n.directory.entries[0].data.struct
                self.idx[(t.name.decode(), n.name.decode())] = (e.OffsetToData, e.Size)

    def get(self, typ, name):
        o, s = self.idx[(typ, name)]
        return self.pe.get_data(o, s)

class StockFrames:
    def __init__(self, rez):
        self.rez = rez
        self.bhd = rez.get("BHD", "BABY")
        h = self.bhd
        if (struct.unpack_from("<4H", h, 0) != (BHD_HDR, 14, 14, BALLS)):
            sys.exit("gen_walkpack: stock BHD/BABY header words are not (0xD70, 14, 14, 120)")
        self.count = u32(h, BHD_COUNT)
        n = u16(h, BHD_NCHUNK)
        self.ends = struct.unpack_from("<%dh" % n, h, BHD_ENDS)
        self.table = struct.unpack_from("<%dI" % self.count, h, BHD_HDR)
        self.chunk_of, c = [], 0
        for f in range(self.count):
            while f >= self.ends[c]: c += 1
            self.chunk_of.append(c)
        self.chunks = {}

    def frame(self, f):
        c = self.chunk_of[f]
        if c not in self.chunks:
            self.chunks[c] = self.rez.get("BDT", "BABY%d" % c)
        d = self.chunks[c]
        o = self.table[f]
        fr = d[o:o + FRAME_BYTES]
        if len(fr) != FRAME_BYTES: sys.exit("gen_walkpack: stock frame %d is short" % f)
        return fr

def balls_of(fr):
    return [list(struct.unpack_from("<hhh", fr, FRAME_HDR + BALL_BYTES * i)) for i in range(BALLS)]

def true_balls(fr):
    return [list(struct.unpack_from(BALL_FMT, fr, BALL0 + BALL_BYTES * i)) for i in range(BALLS)]

def ball_sizes(bhd):
    return list(struct.unpack_from("<%dh" % BALLS, bhd, SIZE_TABLE))

def bbox_words(balls, sizes):
    vis = [i for i in range(BALLS) if sizes[i] > 0]
    mn = [min(balls[i][a] - sizes[i] // 2 for i in vis) for a in range(3)]
    mx = [max(balls[i][a] + sizes[i] // 2 for i in vis) for a in range(3)]
    return mn + mx

def carry_frames(stock_scp, sid=CARRY_SOURCE):
    hdr, recs, data, _ = stock_scp
    rec = recs[sid]
    if rec[0] != sid: sys.exit("gen_walkpack: SCP/BABY record %#x has id %#x" % (sid, rec[0]))
    off = rec[7]; n = data[off]; t = data[off:off + n]
    if len(t) != n or t[1] != TOK_START or t[-1] != TOK_END: sys.exit("gen_walkpack: script %#x is not [len][start]..[end]" % sid)
    frames, i = [], 2
    while i < n - 1:
        if t[i] == TOK_RANGE: frames += range_frames(t[i + 1], t[i + 2]); i += 3
        elif t[i] == TOK_CUE: i += 2
        elif t[i] == TOK_OP_0F and i + 1 < n - 1 and t[i + 1] == 0: i += 2
        else: sys.exit("gen_walkpack: script %#x has token %#x at word %d" % (sid, t[i], i))
    return frames

def derive_hold(stock, stock_scp):
    walk = []
    for sid in SOURCES:
        _, groups, _ = source_cycle(stock_scp, sid)
        walk += [f for gr in groups for f in gr]
    W = [true_balls(stock.frame(f)) for f in walk]
    fixed = [i for i in range(BALLS) if len({tuple(w[i]) for w in W}) == 1]
    for h in HOLD_BALLS:
        if h not in fixed: sys.exit("gen_walkpack: hold ball %d is not parked in the walk cycles (it moves), so the pack frames would not be on its parked spot" % h)
    frames = carry_frames(stock_scp)
    C = [true_balls(stock.frame(f)) for f in frames]
    fits = []
    for a in range(BALLS):
        if a in fixed: continue
        off, n = collections.Counter(tuple(c[119][k] - c[a][k] for k in range(3)) for c in C).most_common(1)[0]
        fits.append((n, a, off))
    fits.sort(reverse=True)
    n, anchor, off = fits[0]
    if n < 0.9 * len(C): sys.exit("gen_walkpack: no ball keeps one offset to ball 119 in 90%% of the stock carry frames (best: ball %d, %d of %d)" % (anchor, n, len(C)))
    if fits[1][0] == n: sys.exit("gen_walkpack: balls %d and %d fit the carry crawl's ball 119 equally (%d of %d frames)" % (anchor, fits[1][1], n, len(C)))
    rel, nrel = collections.Counter(tuple(c[118][k] - c[119][k] for k in range(3)) for c in C).most_common(1)[0]
    if nrel < 0.9 * len(C): sys.exit("gen_walkpack: ball 118 does not keep one offset to ball 119 in the stock carry crawl (%d of %d)" % (nrel, len(C)))
    rot = {h: {tuple(c[h][3:6]) for c in C} for h in HOLD_BALLS}
    pads = {c[h][6] for c in C for h in HOLD_BALLS}
    if any(len(v) != 1 for v in rot.values()) or pads != {0}:
        sys.exit("gen_walkpack: the carry crawl's hold balls do not have one constant rotation / zero pad: %s pads %s" % (rot, pads))
    return {"source_script": CARRY_SOURCE, "source_frames": frames, "anchor_ball": anchor, "offset": list(off), "exact_frames": n,
            "of_frames": len(C), "ball118_minus_119": list(rel), "ball118_exact_frames": nrel,
            "rotation": list(next(iter(rot[119]))), "rotation_118": list(next(iter(rot[118]))), "parked_balls": fixed}

def apply_hold(fr, hold, sizes):
    balls = true_balls(fr)
    a = balls[hold["anchor_ball"]]
    p119 = [a[k] + hold["offset"][k] for k in range(3)]
    p118 = [p119[k] + hold["ball118_minus_119"][k] for k in range(3)]
    for ball, p, rot in ((119, p119, hold["rotation"]), (118, p118, hold["rotation_118"])):
        if not all(-32768 <= v <= 32767 for v in p): sys.exit("gen_walkpack: hold ball %d would leave the int16 range (%s)" % (ball, p))
        balls[ball] = list(p) + list(rot) + [0]
        struct.pack_into(BALL_FMT, fr, BALL0 + BALL_BYTES * ball, *balls[ball])
    struct.pack_into("<6h", fr, 0, *bbox_words(balls, sizes))

def parse_scp(b):
    if not b.startswith(SCP_MAGIC): raise ValueError("bad SCP magic")
    p = len(SCP_MAGIC)
    hdr = struct.unpack_from("<4i", b, p); p += 16
    count = struct.unpack_from("<i", b, p)[0]; p += 4
    recs = [list(struct.unpack_from("<8i", b, p + 32 * i)) for i in range(count)]; p += 32 * count
    dsz = struct.unpack_from("<i", b, p)[0]; p += 4
    data = list(struct.unpack_from("<%dI" % dsz, b, p)); p += 4 * dsz
    tail = b[p:]
    return hdr, recs, data, tail

def script_items(data, off, fudger=False):
    n = data[off]; t = data[off:off + n]
    if len(t) != n or t[1] != TOK_START or t[-1] != TOK_END:
        raise ValueError("script at %d is not [len][start]..[end]" % off)
    items, i = [], 2
    while i < n - 1:
        if t[i] == TOK_RANGE and i + 2 < n - 1: items.append(("range", t[i + 1], t[i + 2])); i += 3
        elif t[i] == TOK_CUE and i + 1 < n - 1: items.append(("cue", t[i + 1])); i += 2
        elif fudger and t[i] in (TOK_FUD_ENABLE, TOK_FUD_DISABLE) and i + 1 < n - 1: items.append(("fud", t[i], t[i + 1])); i += 2
        elif fudger and t[i] == TOK_FUD_RATE and i + 2 < n - 1: items.append(("fud", t[i], t[i + 1], t[i + 2])); i += 3
        else: raise ValueError("script at %d has token %#x at word %d" % (off, t[i], i))
    return items

def range_frames(a, b):
    return list(range(a, b + 1)) if b >= a else list(range(a, b - 1, -1))

def source_cycle(stock_scp, sid):
    hdr, recs, data, _ = stock_scp
    rec = recs[sid]
    if rec[0] != sid: sys.exit("gen_walkpack: SCP/BABY record %#x has id %#x" % (sid, rec[0]))
    if rec[2] != STAND_NEUTRAL or rec[3] != STAND_NEUTRAL:
        sys.exit("gen_walkpack: script %#x is not neutral 47 to 47 (%d to %d)" % (sid, rec[2], rec[3]))
    groups, cues = [], []
    for kind, a, *rest in script_items(data, rec[7]):
        if kind == "range": groups.append(range_frames(a, rest[0])); cues.append(None)
        else: cues[-1] = a
    return rec, groups, cues

def body_and_travel(stock, frames):
    a, b = balls_of(stock.frame(frames[0])), balls_of(stock.frame(frames[-1]))
    body = [i for i in range(BALLS) if a[i][1] != b[i][1]]
    dys = [b[i][1] - a[i][1] for i in body]
    t = statistics.median(dys)
    if max(dys) - min(dys) > 4: sys.exit("gen_walkpack: the cycle's body balls do not share one y shift (%d..%d)" % (min(dys), max(dys)))
    if any(a[i][0] != b[i][0] for i in body): sys.exit("gen_walkpack: a body ball also moves in x over the cycle")
    return body, t, (-1 if t < 0 else 1)

def pick_indexes(n, stride):
    idx = list(range(0, n, stride))
    if idx[-1] != n - 1: idx.append(n - 1)
    return idx

def turn_words(core, rate):
    body = [TOK_START, TOK_FUD_ENABLE, FUDGER_HEADING, TOK_FUD_RATE, FUDGER_HEADING, rate] + core + [TOK_FUD_DISABLE, FUDGER_HEADING, TOK_END]
    return [len(body) + 1] + body

def build(stock, stock_scp, speed, stride, start, fps, upp, hold=None, turn_rate=TURN_RATE):
    if not TURN_RATE_MIN <= turn_rate <= TURN_RATE_MAX:
        sys.exit("gen_walkpack: --turn-rate %d is outside %d..%d" % (turn_rate, TURN_RATE_MIN, TURN_RATE_MAX))
    scripts, frame_blobs, info_scripts, cores = [], [], [], []
    body_sets, nextframe = None, start
    sizes = ball_sizes(stock.bhd)
    for k, sid in enumerate(SOURCES):
        rec, groups, cues = source_cycle(stock_scp, sid)
        flat = [f for g in groups for f in g]
        body, t_stock, sign = body_and_travel(stock, flat)
        if body_sets is None: body_sets = (body, sign)
        elif body_sets != (body, sign): sys.exit("gen_walkpack: the two walk cycles move different balls")
        idx = pick_indexes(len(flat), stride)
        n = len(idx)
        want = speed * upp / fps * n if speed > 0 else 0.0
        ramp = max(0.0, (want - abs(t_stock)) / (n - 1)) if n > 1 else 0.0
        if speed > 0 and want < abs(t_stock):
            print("note: %#x with stride %d already drifts %.1f units (%.1f px/s), more than --speed %.1f; no ramp added"
                  % (sid, stride, abs(t_stock), abs(t_stock) / n * fps / upp, speed))
        words, first = [], nextframe
        bounds, c = [], 0
        for g in groups: c += len(g); bounds.append(c)
        per_group = [[] for _ in groups]
        for newk, si in enumerate(idx):
            fr = bytearray(stock.frame(flat[si]))
            delta = int(round(sign * ramp * newk))
            for bi in body:
                o = FRAME_HDR + BALL_BYTES * bi + 2
                y = struct.unpack_from("<h", fr, o)[0] + delta
                if not -32768 <= y <= 32767: sys.exit("gen_walkpack: ramp overflows a ball's int16 y")
                struct.pack_into("<h", fr, o, y)
            if hold: apply_hold(fr, hold, sizes)
            frame_blobs.append(bytes(fr))
            gi = next(i for i, e in enumerate(bounds) if si < e)
            per_group[gi].append(nextframe + newk)
        body_words = [TOK_START]
        for g, cue in zip(per_group, cues):
            if g: body_words += [TOK_RANGE, g[0], g[-1]]
            if cue is not None: body_words += [TOK_CUE, cue]
        cores.append(body_words[1:])
        body_words.append(TOK_END)
        words = [len(body_words) + 1] + body_words
        scripts.append((rec, words))
        info_scripts.append({"id": FIRST_ID + k, "kind": "walk", "source_script": sid, "first_frame": first, "frames": n,
                             "source_frame_indexes": idx, "source_frames": [flat[i] for i in idx],
                             "stock_travel_units": t_stock, "ramp_units_per_frame": ramp, "direction": sign})
        nextframe += n
    nwalk = len(scripts)
    for k in range(nwalk):
        rec, _ = scripts[k]
        scripts.append((rec, turn_words(cores[k], turn_rate)))
        twin = dict(info_scripts[k])
        twin.update({"id": FIRST_ID + nwalk + k, "kind": "turn", "twin_of": FIRST_ID + k, "turn_rate": turn_rate})
        info_scripts.append(twin)
    return scripts, frame_blobs, body_sets[0], info_scripts

def write_pack(out, stock, stock_scp, scripts, frame_blobs, start):
    n = len(frame_blobs)
    sizes = []
    left = n
    while left: sizes.append(min(CHUNK_MAX, left)); left -= sizes[-1]
    if len(sizes) > MAX_CHUNKS: sys.exit("gen_walkpack: too many chunks")
    h = bytearray(stock.bhd[:BHD_HDR])
    h[BHD_ENDS:BHD_ENDS + 2 * len(stock.ends)] = b"\0" * (2 * len(stock.ends))
    struct.pack_into("<I", h, BHD_START, start)
    struct.pack_into("<I", h, BHD_COUNT, n)
    struct.pack_into("<H", h, BHD_NCHUNK, len(sizes))
    c = 0
    for i, s in enumerate(sizes):
        c += s; struct.pack_into("<h", h, BHD_ENDS + 2 * i, c)
    table, files, f0 = [], [], 0
    for ci, s in enumerate(sizes):
        body = b"".join(frame_blobs[f0:f0 + s])
        for j in range(s): table.append(BDT_HDR + FRAME_BYTES * j)
        blob = struct.pack("<IH", BDT_HDR + len(body), BDT_VERSION) + BDT_COPY + body
        assert len(blob) == BDT_HDR + len(body) and BDT_HDR == 4 + 2 + len(BDT_COPY)
        files.append(("%s%d.bdt" % (NAME, ci), blob)); f0 += s
    files.append((NAME + ".bhd", bytes(h) + struct.pack("<%dI" % n, *table)))
    recs, data, off = [], [], 0
    for k, (rec, words) in enumerate(scripts):
        recs.append([FIRST_ID + k, rec[1], rec[2], rec[3], rec[4], rec[5], rec[6], off])
        data += words; off += len(words)
    scp = SCP_MAGIC + struct.pack("<4i", *stock_scp[0]) + struct.pack("<i", len(recs))
    for r in recs: scp += struct.pack("<8i", *r)
    scp += struct.pack("<i", len(data)) + struct.pack("<%dI" % len(data), *data) + SCP_MAGIC
    files.append((NAME + ".scp", scp))
    os.makedirs(out, exist_ok=True)
    for nm in os.listdir(out):
        if nm.startswith(NAME) and nm.endswith((".bdt", ".bhd", ".scp", "_info.json")): os.remove(os.path.join(out, nm))
    for nm, blob in files:
        with open(os.path.join(out, nm), "wb") as f: f.write(blob)
    return [nm for nm, _ in files]

def turn_model(rate, d):
    vm = rate / 100.0
    a = max(vm / FUD_ACCEL_DIV, FUD_ACCEL_FLOOR)
    if d >= vm * vm / a: return d / vm + vm / a
    return 2.0 * (d / a) ** 0.5

def check_turn_script(sid, sc, items, data, recs, info, fail):
    twin = next((t for t in info["scripts"] if t["id"] == sc.get("twin_of")), None)
    if twin is None or twin.get("kind", "walk") != "walk": fail("turn script %d names no walk twin (%s)" % (sid, sc.get("twin_of"))); return
    trec = next((r for r in recs if r[0] == twin["id"]), None)
    if trec is None: fail("turn script %d: its twin %d is not in the SCP" % (sid, twin["id"])); return
    try: want = script_items(data, trec[7])
    except ValueError as e: fail("turn script %d: its twin: %s" % (sid, e)); return
    rate = sc.get("turn_rate")
    head = [("fud", TOK_FUD_ENABLE, FUDGER_HEADING), ("fud", TOK_FUD_RATE, FUDGER_HEADING, rate)]
    tail = [("fud", TOK_FUD_DISABLE, FUDGER_HEADING)]
    if not isinstance(rate, int) or not TURN_RATE_MIN <= rate <= TURN_RATE_MAX: fail("turn script %d: rate %r is outside %d..%d" % (sid, rate, TURN_RATE_MIN, TURN_RATE_MAX))
    if items != head + want + tail: fail("turn script %d is not [0F 0, 3C 0 %s] + the ranges and cues of script %d + [0B 0]: %s" % (sid, rate, twin["id"], items[:4]))
    for key in ("first_frame", "frames", "source_frames"):
        if sc[key] != twin[key]: fail("turn script %d: %s differs from its twin's" % (sid, key))
    if (recs[[r[0] for r in recs].index(sid)][2:4] != trec[2:4]): fail("turn script %d: neutral positions differ from its twin's" % sid)

def check(out, stock, stock_scp):
    bad, preds = [], {}
    def fail(msg): bad.append(msg)
    try:
        info = json.load(open(os.path.join(out, NAME + "_info.json")))
        bhd = open(os.path.join(out, NAME + ".bhd"), "rb").read()
        scp = open(os.path.join(out, NAME + ".scp"), "rb").read()
    except OSError as e:
        return ["cannot read the pack: %s" % e], preds
    if struct.unpack_from("<4H", bhd, 0) != (BHD_HDR, 14, 14, BALLS): fail("BHD header words are not (0xD70, 14, 14, 120)")
    start, count, nch = u32(bhd, BHD_START), u32(bhd, BHD_COUNT), u16(bhd, BHD_NCHUNK)
    if nch >= 500: fail("BHD has %d groups (the engine refuses 500 or more)" % nch)
    ends = struct.unpack_from("<%dh" % nch, bhd, BHD_ENDS)
    if list(ends) != sorted(ends) or (ends and ends[-1] != count): fail("BHD chunk ends are not cumulative to the frame count")
    if len(bhd) != BHD_HDR + 4 * count: fail("BHD is %d bytes, expected %d" % (len(bhd), BHD_HDR + 4 * count))
    if any(bhd[BHD_PTRS:BHD_PTRS + 4 * nch]): fail("BHD runtime chunk pointers are not zero")
    if bhd[BHD_HDR - 8 - 0:BHD_HDR] != stock.bhd[BHD_HDR - 8:BHD_HDR]: fail("BHD tail differs from the stock header")
    keep = bytearray(bhd[:BHD_HDR]); sk = bytearray(stock.bhd[:BHD_HDR])
    for o, n in ((BHD_START, 8), (BHD_NCHUNK, 2), (BHD_ENDS, 2 * len(stock.ends))): keep[o:o + n] = sk[o:o + n]
    if keep != sk: fail("BHD header differs from the stock BABY header outside start/count/chunk tables")
    if start < stock.count: fail("start frame %d collides with the stock frames 0..%d" % (start, stock.count - 1))
    table = struct.unpack_from("<%dI" % count, bhd, BHD_HDR)
    frames, f0 = [], 0
    for ci in range(nch):
        p = os.path.join(out, "%s%d.bdt" % (NAME, ci))
        try: b = open(p, "rb").read()
        except OSError: fail("missing chunk file %s" % os.path.basename(p)); continue
        k = ends[ci] - (ends[ci - 1] if ci else 0)
        if u32(b, 0) != len(b): fail("%s: size field %d but %d bytes" % (os.path.basename(p), u32(b, 0), len(b)))
        if struct.unpack_from("<h", b, 4)[0] != BDT_VERSION: fail("%s: version is not 14" % os.path.basename(p))
        if b[6:6 + 41] != BDT_COPY: fail("%s: bad copyright string" % os.path.basename(p))
        if len(b) != BDT_HDR + FRAME_BYTES * k: fail("%s: %d bytes for %d frames" % (os.path.basename(p), len(b), k))
        for j in range(k):
            f = f0 + j
            if table[f] != BDT_HDR + FRAME_BYTES * j: fail("frame offset table entry %d is %d" % (f, table[f]))
            frames.append(b[table[f]:table[f] + FRAME_BYTES])
        f0 += k
    if len(frames) != count: fail("chunks hold %d frames, header says %d" % (len(frames), count))
    try: hdr, recs, data, tail = parse_scp(scp)
    except (ValueError, struct.error) as e: return bad + ["SCP: %s" % e], preds
    if tuple(hdr) != tuple(stock_scp[0]): fail("SCP header %s is not the stock %s" % (hdr, stock_scp[0]))
    if hdr[3] != 0: fail("SCP header[3] (new neutral positions) must be 0")
    if tail != SCP_MAGIC: fail("SCP does not end with the magic string")
    if len(recs) != len(info["scripts"]): fail("SCP has %d records, info lists %d" % (len(recs), len(info["scripts"])))
    kinds = [sc.get("kind", "walk") for sc in info["scripts"]]
    nw = kinds.count("walk")
    if nw < 1 or kinds != ["walk"] * nw + ["turn"] * nw: fail("the pack holds %s; it must be N walk scripts followed by their N turn twins" % (kinds,))
    if [sc["id"] for sc in info["scripts"]] != list(range(FIRST_ID, FIRST_ID + len(kinds))): fail("script ids are not %d, %d, ..." % (FIRST_ID, FIRST_ID + 1))
    for sc in info["scripts"]:
        if sc.get("kind") == "turn" and sc.get("twin_of") != sc["id"] - nw: fail("turn script %d is twin of %s, not of walk script %d" % (sc["id"], sc.get("twin_of"), sc["id"] - nw))
    body = info["body_balls"]
    sizes = ball_sizes(stock.bhd)
    hold_info = info.get("hold")
    hold = derive_hold(stock, stock_scp) if hold_info else None
    if hold_info and json.loads(json.dumps(hold)) != hold_info: fail("the hold rule in the info file is not the one the stock data gives")
    for sc, rec in zip(info["scripts"], recs):
        sid = sc["id"]
        if rec[0] != sid or sid < STOCK_MAIN_COUNT: fail("record id %d (expected %d, appended ids must be >= %d)" % (rec[0], sid, STOCK_MAIN_COUNT))
        if rec[2] != STAND_NEUTRAL or rec[3] != STAND_NEUTRAL: fail("script %d is not neutral 47 to 47" % sid)
        turn = sc.get("kind", "walk") == "turn"
        try: items = script_items(data, rec[7], fudger=turn)
        except ValueError as e: fail("script %d: %s" % (sid, e)); continue
        if turn: check_turn_script(sid, sc, items, data, recs, info, fail)
        got = [f for it in items if it[0] == "range" for f in range_frames(it[1], it[2])]
        want = list(range(sc["first_frame"], sc["first_frame"] + sc["frames"]))
        if got != want: fail("script %d plays frames %s.., expected %s.." % (sid, got[:3], want[:3]))
        ncue = sum(1 for it in items if it[0] == "cue")
        sgn, ramp = sc["direction"], sc["ramp_units_per_frame"]
        for newk, (f, srcf) in enumerate(zip(want, sc["source_frames"])):
            if not start <= f < start + count: fail("frame %d is outside the pack" % f); continue
            new, old = frames[f - start], bytearray(stock.frame(srcf))
            d = int(round(sgn * ramp * newk))
            for bi in body:
                o = FRAME_HDR + BALL_BYTES * bi + 2
                struct.pack_into("<h", old, o, struct.unpack_from("<h", old, o)[0] + d)
            parked = [bytes(old[BALL0 + BALL_BYTES * h:BALL0 + BALL_BYTES * (h + 1)]) for h in HOLD_BALLS]
            if hold: apply_hold(old, hold, sizes)
            if bytes(old) != new: fail("script %d frame %d is not stock frame %d plus ramp %d%s" % (sid, f, srcf, d, " plus the hold balls" if hold else ""))
            nb = lambda i, k: struct.unpack_from("<h", new, BALL0 + BALL_BYTES * i + 2 * k)[0]
            if hold_info:
                a = hold_info["anchor_ball"]
                if [nb(119, k) - nb(a, k) for k in range(3)] != hold_info["offset"]: fail("script %d frame %d: ball 119 is not at ball %d + %s" % (sid, f, a, hold_info["offset"]))
                if [nb(118, k) - nb(119, k) for k in range(3)] != hold_info["ball118_minus_119"]: fail("script %d frame %d: ball 118 is not at ball 119 + %s" % (sid, f, hold_info["ball118_minus_119"]))
                if list(struct.unpack_from("<3b", new, BALL0 + BALL_BYTES * 119 + 6)) != hold_info["rotation"]: fail("script %d frame %d: ball 119 rotation bytes" % (sid, f))
                if list(struct.unpack_from("<3b", new, BALL0 + BALL_BYTES * 118 + 6)) != hold_info["rotation_118"]: fail("script %d frame %d: ball 118 rotation bytes" % (sid, f))
                if list(struct.unpack_from("<6h", new, 0)) != bbox_words(true_balls(new), sizes): fail("script %d frame %d: header words 0..5 are not the box of its balls" % (sid, f))
            else:
                if [bytes(new[BALL0 + BALL_BYTES * h:BALL0 + BALL_BYTES * (h + 1)]) for h in HOLD_BALLS] != parked: fail("script %d frame %d: a hold ball moved in a pack built without the hold rule" % (sid, f))
        a, z = balls_of(frames[want[0] - start]), balls_of(frames[want[-1] - start])
        t = statistics.median(z[i][1] - a[i][1] for i in body)
        n = len(want)
        preds[sc["id"]] = {"units_per_tick": abs(t) / n, "px_per_s": abs(t) / n * FPS / UNITS_PER_PX,
                            "steps_per_s": ncue * FPS / n, "px_per_step": abs(t) / UNITS_PER_PX / max(1, ncue), "ticks": n, "cues": ncue}
    return bad, preds

def main():
    ap = argparse.ArgumentParser(description="build or check Memoryz's walk pack (see the module docstring)")
    ap.add_argument("--game", default=GAME, help="game folder holding Resource\\BabyzRez.dll")
    ap.add_argument("--out", default=os.path.join(MZ, "build", "walkpack"))
    ap.add_argument("--speed", type=float, default=12.0, help="target travel in px/s (0 = stride only, no ramp)")
    ap.add_argument("--stride", type=int, default=2, choices=(1, 2, 3, 4), help="play every k-th source frame")
    ap.add_argument("--start", type=int, default=10000, help="first frame number of the pack (the stock set is 0..7443)")
    ap.add_argument("--fps", type=float, default=FPS)
    ap.add_argument("--units-per-px", type=float, default=UNITS_PER_PX)
    ap.add_argument("--no-hold", action="store_true", help="leave the hold balls (119, 118) parked as in the stock walks, so a carried toy hangs off her body")
    ap.add_argument("--turn-rate", type=int, default=TURN_RATE, help="top speed of a turn, in 1/100 units a tick (256 units to the circle); %d..%d" % (TURN_RATE_MIN, TURN_RATE_MAX))
    ap.add_argument("--check", action="store_true", help="check the pack already in --out; write nothing")
    a = ap.parse_args()

    rez = Rez(os.path.join(a.game, "Resource", "BabyzRez.dll"))
    stock = StockFrames(rez)
    stock_scp = parse_scp(rez.get("SCP", "BABY"))
    for child in ("CU", "CR", "SH"):
        ids = {r[0] for r in parse_scp(rez.get("SCP", child))[1]}
        if ids & set(SOURCES): sys.exit("gen_walkpack: SCP/%s overrides a source walk script" % child)

    if not a.check:
        hold = None if a.no_hold else derive_hold(stock, stock_scp)
        scripts, blobs, body, info_scripts = build(stock, stock_scp, a.speed, a.stride, a.start, a.fps, a.units_per_px, hold, a.turn_rate)
        names = write_pack(a.out, stock, stock_scp, scripts, blobs, a.start)
        if hold:
            print("hold balls: 119 = ball %d + %s, 118 = 119 + %s, rotation %s / %s (the stock carry crawl %#x: %d of %d frames exact)"
                  % (hold["anchor_ball"], tuple(hold["offset"]), tuple(hold["ball118_minus_119"]), tuple(hold["rotation"]),
                     tuple(hold["rotation_118"]), hold["source_script"], hold["exact_frames"], hold["of_frames"]))
        info = {"name": NAME, "start_frame": a.start, "frames": len(blobs), "stride": a.stride, "target_speed_px_s": a.speed,
                "fps": a.fps, "units_per_px": a.units_per_px, "body_balls": body, "scripts": info_scripts, "hold": hold,
                "load": "ScriptSprite::LoadDownloadedScripts(<dir>\\%s.scp, true, NULL); appended script ids are %d.."
                        % (NAME, FIRST_ID)}
        with open(os.path.join(a.out, NAME + "_info.json"), "w") as f: json.dump(info, f, indent=1)
        print("wrote %s: %s" % (a.out, ", ".join(names + [NAME + "_info.json"])))

    bad, preds = check(a.out, stock, stock_scp)
    info = json.load(open(os.path.join(a.out, NAME + "_info.json")))
    print("pack: frames %d..%d, stride %d, target %.1f px/s, body balls %d, hold balls %s"
          % (info["start_frame"], info["start_frame"] + info["frames"] - 1, info["stride"], info["target_speed_px_s"], len(info["body_balls"]),
             "on a hand (ball %d)" % info["hold"]["anchor_ball"] if info.get("hold") else "parked (stock)"))
    for sc in info["scripts"]:
        p = preds.get(sc["id"])
        stock_px = abs(sc["stock_travel_units"]) / 28 * a.fps / a.units_per_px
        if sc.get("kind") == "turn":
            r = sc["turn_rate"]; ticks = sc["frames"]
            print("  script %d (turn, twin of %d): the same %d frames with fudger 0 on, top speed %.1f units a tick (%.0f degrees a second); model: "
                  "30 units %.1f ticks, 64 units %.1f, 128 units %.1f (the script is %d ticks, the stock spin enables its fudger for 6)"
                  % (sc["id"], sc["twin_of"], ticks, r / 100.0, r / 100.0 * 360.0 / 256.0 * a.fps, turn_model(r, 30), turn_model(r, 64), turn_model(r, 128), ticks))
        elif p:
            print("  script %d (from %#x): %d ticks, ramp %.2f units/frame -> predicted %.1f px/s (stock cycle %.1f px/s), "
                  "%.1f steps/s, %.1f px/step"
                  % (sc["id"], sc["source_script"], p["ticks"], sc["ramp_units_per_frame"], p["px_per_s"], stock_px, p["steps_per_s"], p["px_per_step"]))
    if bad:
        print("FAILED (%d):" % len(bad))
        for b in bad: print("  - " + b)
        return 1
    print("ALL CHECKS PASSED (BHD/BDT/SCP load-time validation replayed; every frame = stock source + ramp; each turn script = its walk twin + the fudger bracket)")
    return 0

if __name__ == "__main__":
    sys.exit(main())
