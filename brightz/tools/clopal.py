#!/usr/bin/env python3
"""Put a palette into a garment, a toy or a playscene -- or take one back out.

A `.clo`, a `.toy` and a `.env` are all resource DLLs exactly like a
`.babypic`, so Brightz finds any of their own colours the same way: by asking
for BMP/PALETTE. This adds that resource in place, using the Windows
resource-update API -- the same thing ResHacker does, without the clicking.

    clopal.py set     "..\\Resource\\Clothes\\Daily Jean Pants.clo" denim\\palette.bmp
    clopal.py set     "..\\Resource\\Toyz\\Beach Ball.toy"           ball\\palette.bmp
    clopal.py set     "..\\Resource\\Area\\Nursery.env"              room\\palette.bmp
    clopal.py show    "..\\Resource\\Toyz\\Beach Ball.toy"
    clopal.py indices "..\\Resource\\Area\\Nursery.env"
    clopal.py extract "..\\Resource\\Toyz\\Beach Ball.toy" out.bmp
    clopal.py remove  "..\\Resource\\Toyz\\Beach Ball.toy"

`set` writes a .bak beside the file the first time it touches it. The palette
must be a 256-colour 8bpp BMP; only the 1024-byte colour table at offset 0x36 is
ever read, so the image itself can be anything -- `tools/palview.py` and
`tools/palmod.py` work on these exactly as they do on a baby's.

Leave indices 0-9 and 246-255 alone: those are the twenty Windows system
colours and the game's UI depends on them.

`fit` is for GARMENTS ONLY. It rewrites a garment's textures, and a toy's and a
playscene's art is not textures -- see the message it prints if you try.
"""
import ctypes
import os
import shutil
import struct
import sys
from ctypes import wintypes

k32 = ctypes.WinDLL('kernel32', use_last_error=True)

LOAD_LIBRARY_AS_DATAFILE = 0x00000002
RT_BITMAP_NAME = 'BMP'          # the engine's own convention, not RT_BITMAP(2)
RES_NAME = 'PALETTE'
LANG_NEUTRAL = 0
LANG_BABYZ = 1033       # 0x0409, what every resource in a stock .clo uses

k32.BeginUpdateResourceW.restype = wintypes.HANDLE
k32.BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
k32.UpdateResourceW.restype = wintypes.BOOL
k32.UpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.LPCWSTR,
                                wintypes.LPCWSTR, wintypes.WORD,
                                wintypes.LPVOID, wintypes.DWORD]
k32.EndUpdateResourceW.restype = wintypes.BOOL
k32.EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]
k32.LoadLibraryExW.restype = wintypes.HMODULE
k32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
k32.FindResourceW.restype = wintypes.HANDLE
k32.FindResourceW.argtypes = [wintypes.HMODULE, wintypes.LPCWSTR, wintypes.LPCWSTR]
k32.SizeofResource.restype = wintypes.DWORD
k32.SizeofResource.argtypes = [wintypes.HMODULE, wintypes.HANDLE]
k32.LoadResource.restype = wintypes.HANDLE
k32.LoadResource.argtypes = [wintypes.HMODULE, wintypes.HANDLE]
k32.LockResource.restype = wintypes.LPVOID
k32.LockResource.argtypes = [wintypes.HANDLE]
k32.FreeLibrary.argtypes = [wintypes.HMODULE]


def die(msg):
    sys.stderr.write(msg + '\n')
    sys.exit(1)


def check_palette(data, path):
    """The same four checks Brightz makes at load time, made here instead."""
    if len(data) < 0x36 + 0x400:
        die('%s: %d bytes, need at least %d' % (path, len(data), 0x36 + 0x400))
    if data[:2] != b'BM':
        die('%s: not a BMP (magic %02X %02X)' % (path, data[0], data[1]))
    bpp = struct.unpack_from('<H', data, 0x1C)[0]
    if bpp != 8:
        die('%s: %d bpp, need 8 (a 256-colour BMP)' % (path, bpp))
    return data[0x36:0x36 + 0x400]


def resource_lang(clo):
    """The language a .clo's resources live under.

    It matters: UpdateResource matches on language, so deleting or replacing
    BMP/PALETTE under LANG_NEUTRAL when the file holds it under 1033 does not
    replace it -- it quietly adds a second one, or fails outright. Every
    resource in a stock .clo is 1033, so prefer what the file already uses and
    fall back to that.
    """
    try:
        import pefile
    except ImportError:
        return LANG_BABYZ
    pe = None
    try:
        pe = pefile.PE(clo, fast_load=True)
        pe.parse_data_directories(
            directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_RESOURCE']])
        langs, palette_lang = [], None
        for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
            tn = t.name.decode() if t.name else str(t.struct.Id)
            for n in t.directory.entries:
                nn = n.name.decode() if n.name else str(n.struct.Id)
                for l in n.directory.entries:
                    langs.append(l.struct.Id)
                    if tn == RT_BITMAP_NAME and nn == RES_NAME:
                        palette_lang = l.struct.Id
        if palette_lang is not None:
            return palette_lang
        if langs:
            return max(set(langs), key=langs.count)
    except Exception:
        pass
    finally:
        # pefile memory-maps the file and holds it open; EndUpdateResource
        # fails with ERROR_OPEN_FAILED while anything else has it mapped.
        if pe is not None:
            pe.close()
    return LANG_BABYZ


def read_resource(clo):
    mod = k32.LoadLibraryExW(os.path.abspath(clo), None, LOAD_LIBRARY_AS_DATAFILE)
    if not mod:
        die('%s: LoadLibraryEx failed (err %d)' % (clo, ctypes.get_last_error()))
    try:
        res = k32.FindResourceW(mod, RES_NAME, RT_BITMAP_NAME)
        if not res:
            return None
        size = k32.SizeofResource(mod, res)
        ptr = k32.LockResource(k32.LoadResource(mod, res))
        return ctypes.string_at(ptr, size)
    finally:
        k32.FreeLibrary(mod)


def update(clo, blob):
    """blob=None removes the resource."""
    lang = resource_lang(clo)
    h = k32.BeginUpdateResourceW(os.path.abspath(clo), False)
    if not h:
        die('%s: BeginUpdateResource failed (err %d) -- is the game running, '
            'or the file read-only?' % (clo, ctypes.get_last_error()))
    if blob is None:
        ok = k32.UpdateResourceW(h, RT_BITMAP_NAME, RES_NAME, lang, None, 0)
    else:
        buf = ctypes.create_string_buffer(blob, len(blob))
        ok = k32.UpdateResourceW(h, RT_BITMAP_NAME, RES_NAME, lang,
                                 ctypes.cast(buf, wintypes.LPVOID), len(blob))
    if not ok:
        k32.EndUpdateResourceW(h, True)
        die('%s: UpdateResource failed (err %d)' % (clo, ctypes.get_last_error()))
    if not k32.EndUpdateResourceW(h, False):
        die('%s: EndUpdateResource failed (err %d)' % (clo, ctypes.get_last_error()))


def bmp_parts(data, path):
    """(width, height, rowbytes, table, pixels) for an 8bpp uncompressed BMP."""
    if data[:2] != b'BM':
        die('%s: not a BMP' % path)
    off = struct.unpack_from('<I', data, 10)[0]
    biSize, w, h, planes, bpp, comp = struct.unpack_from('<IiiHHI', data, 14)
    if bpp != 8:
        die('%s: %d bpp, need 8' % (path, bpp))
    if comp != 0:
        die('%s: compressed (BI_RLE%d); only uncompressed is supported'
            % (path, 8 if comp == 1 else 4))
    table = bytearray(1024)
    have = data[14 + biSize:off]
    table[:len(have)] = have[:1024]
    rb = ((w * 8 + 31) // 32) * 4
    rows = [bytearray(data[off + r * rb: off + r * rb + rb]) for r in range(abs(h))]
    return w, h, rb, table, rows


def bmp_build(w, h, rb, table, rows):
    px = b''.join(bytes(r) for r in rows)
    hdr = struct.pack('<IiiHHIIiiII', 40, w, h, 1, 8, 0, len(px), 0, 0, 256, 256)
    return b'BM' + struct.pack('<IHHI', 14 + 40 + 1024 + len(px), 0, 0,
                               14 + 40 + 1024) + hdr + bytes(table) + px


def refuse_fit_for_props(path):
    """`fit` rewrites BMP textures. A .toy and a .env are not made of those.

    A toy's art, and most of a playscene's, is FLH/FLM -- the Filmstrip pair --
    and this tool cannot rewrite a flic. Fitting only the BMP resources would
    re-index a playscene's BACKGROUND onto new palette entries while leaving
    every prop in the same .env on its old ones, and the palette written to
    match the background would then recolour those props to whatever happened
    to land on their indices. Half a fit is worse than none.

    It is also unnecessary for anything drawn in the Babyz palette, which is
    what a Babyz toy and a Babyz playscene are: the loader's identity branch
    passes those through untouched, so the entries to recolour are the ones the
    art already uses. `clopal.py indices` and the [toy] lines in BrightzLog.txt
    both say which those are.
    """
    ext = os.path.splitext(path)[1].lower()
    if ext in ('.toy', '.env'):
        die('%s: `fit` is for garments.\n'
            '  A %s is drawn from FLH/FLM filmstrips, which this tool cannot '
            'rewrite, and\n'
            '  fitting only its BMP resources would leave the rest of its art '
            'behind.\n'
            '  Babyz-authored art needs no fitting at all -- start from the '
            "game's own\n"
            '  palette and recolour the entries the art already uses:\n'
            '      python rez.py path ..\\Babyz.exe "\\Art\\palette.bmp" '
            'palette.bmp\n'
            '      python clopal.py indices "%s"\n'
            '      python clopal.py set "%s" palette.bmp'
            % (path, ext, path, path))


def cmd_indices(path):
    """Which palette entries this file's own art is drawn in.

    That is the question an author has to answer before recolouring anything:
    a toy's or a playscene's palette is a copy of the game's with some entries
    moved, and these are the entries worth moving. Everything left at its stock
    colour is an entry this object does not touch, and leaving those alone is
    what keeps it from recolouring things that are not it.

    Only BMP resources can be counted here -- for a .env that is the room
    background, which is most of what a room is. Flic art (FLH/FLM) is reported
    as unread; BrightzLog.txt's [toy] lines cover that, by watching what the
    object actually draws.
    """
    import pefile
    pe = pefile.PE(path, fast_load=True)
    pe.parse_data_directories(
        directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_RESOURCE']])
    bmps, flics = [], 0
    for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        tn = t.name.decode() if t.name else str(t.struct.Id)
        for n in t.directory.entries:
            nn = n.name.decode() if n.name else str(n.struct.Id)
            if tn == RT_BITMAP_NAME and nn != RES_NAME:
                bmps.append(nn)
            elif tn in ('FLH', 'FLM'):
                flics += 1
    pe.close()

    counts = [0] * 256
    read = 0
    mod = k32.LoadLibraryExW(os.path.abspath(path), None, LOAD_LIBRARY_AS_DATAFILE)
    if not mod:
        die('%s: LoadLibraryEx failed (err %d)' % (path, ctypes.get_last_error()))
    try:
        for nn in bmps:
            res = k32.FindResourceW(mod, nn, RT_BITMAP_NAME)
            if not res:
                continue
            size = k32.SizeofResource(mod, res)
            data = ctypes.string_at(k32.LockResource(k32.LoadResource(mod, res)),
                                    size)
            try:
                w, h, rb, table, rows = bmp_parts(data, nn)
            except SystemExit:
                continue
            for r in rows:
                for x in range(w):
                    counts[r[x]] += 1
            read += 1
    finally:
        k32.FreeLibrary(mod)

    used = [i for i in range(256) if counts[i]]
    print('%s: %d BMP resource(s) read, %d flic resource(s) NOT read'
          % (path, read, flics))
    if flics:
        print('  flic art is not counted here -- play the game and read the '
              '[toy] lines in')
        print('  BrightzLog.txt for what those actually draw.')
    if not used:
        print('  no 8bpp BMP art found to count')
        return
    print('  %d distinct palette entries used, %d of them in the 236 the game '
          'leaves free' % (len(used), sum(1 for i in used if 10 <= i < 246)))
    reserved = [i for i in used if i < 10 or i >= 246]
    if reserved:
        print('  NOTE: %d of them are Windows system colours (%s%s) -- '
              'recolour those and'
              % (len(reserved), ', '.join(str(i) for i in reserved[:8]),
                 ' ...' if len(reserved) > 8 else ''))
        print('        the game\'s own UI changes with them. Leave 0-9 and '
              '246-255 alone.')
    print('  most used:')
    for i in sorted(used, key=lambda k: -counts[k])[:16]:
        print('    index %3d  %8d px' % (i, counts[i]))
    if len(used) <= 48:
        print('  all:', ', '.join(str(i) for i in used))
    else:
        print('  (%d entries is most of the palette. A palette that moves that '
              'many will' % len(used))
        print('   shift anything else drawn in those colours too -- see the '
              'README on what')
        print('   that costs and where it shows.)')


def clz_colour_indices(clo):
    """Palette indices a garment's CLZ names outright, which `fit` must not move.

    A texture gets re-indexed by `fit`, and the palette is rewritten to match, so
    its colours survive. A CLZ's colours are not textures. Each ball line gives a
    base colour and an outline colour as palette INDICES:

        ; ball  color  outCol  fuzz  outType  sizeDiff  pgroup  texture
        66      51     51     0     -1       1         0       0

    Nothing re-indexes those. Hand index 51 to a texture colour and every ball of
    the garment silently changes colour -- which is precisely what happened to
    Orange Shorts.clo: its floral texture came through perfectly, 0 of 4096
    pixels changed, while the colour its ballz are drawn in went from the
    authored #7F3D20 to #C2A97F, because 51 sat in the pool and was the 42nd
    colour handed out.

    Paint ball lines carry the same two columns further along:

        ;ball  diam% direction  color  outCol  fuzz  outType  pgroup  texture

    Returns the set of indices to pin: kept out of the pool AND carried through
    the fit with the colours the author gave them.
    """
    import pefile
    out = set()
    mod = k32.LoadLibraryExW(os.path.abspath(clo), None, LOAD_LIBRARY_AS_DATAFILE)
    if not mod:
        return out
    try:
        pe = pefile.PE(clo, fast_load=True)
        pe.parse_data_directories(
            directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_RESOURCE']])
        names = []
        for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
            tn = t.name.decode() if t.name else str(t.struct.Id)
            if tn != 'CLZ':
                continue
            for n in t.directory.entries:
                names.append(n.name.decode() if n.name else str(n.struct.Id))
        pe.close()
        for nn in names:
            res = k32.FindResourceW(mod, nn, 'CLZ')
            if not res:
                continue
            size = k32.SizeofResource(mod, res)
            ptr = k32.LockResource(k32.LoadResource(mod, res))
            text = ctypes.string_at(ptr, size).decode('latin-1')
            # ballinfo runs to "end ; ballinfo", paint ballz after it.
            sect = 0
            for line in text.splitlines():
                bare = line.strip()
                low = bare.lower()
                if low.startswith('end') and 'ballinfo' in low:
                    sect = 1
                    continue
                if low.startswith('end') and 'paintball' in low:
                    sect = 2
                    continue
                if not bare or bare.startswith(';'):
                    continue
                f = bare.split()
                cols = (1, 2) if sect == 0 else (3, 4)
                if len(f) <= max(cols):
                    continue
                try:
                    if int(f[0]) < 0:
                        continue
                    for c in cols:
                        v = int(f[c])
                        if 0 <= v < 256:
                            out.add(v)
                except ValueError:
                    continue        # a textures line, or prose
    finally:
        k32.FreeLibrary(mod)
    return out


def cmd_fit(clo, stock_path):
    """Re-index a garment's textures so the loader leaves them ALONE.

    Filmstrip::InternalLoadPicture conforms every 8-bit picture to the game
    palette as it loads it, EXCEPT where the picture's own table already agrees
    with the game palette at that index -- then the index passes through
    untouched. A texture imported from Petz agrees nowhere, so every texel is
    re-indexed by nearest colour, and distinct shades that happen to land on one
    game entry are merged: three Petz pinks become one.

    So give the loader nothing to do. Rewrite each texture to carry the GAME
    palette as its table, with its texels moved onto distinct unused game
    indices, and put the garment's real colours in the .clo palette at those
    same indices. Every shade then survives the load, and Brightz recolours each
    one separately. Nothing is merged because nothing is converted.
    """
    import pefile
    stock = open(stock_path, 'rb').read()[0x36:0x36 + 0x400]

    pe = pefile.PE(clo, fast_load=True)
    pe.parse_data_directories(
        directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_RESOURCE']])
    names = []
    for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        tn = t.name.decode() if t.name else str(t.struct.Id)
        if tn != RT_BITMAP_NAME:
            continue
        for n in t.directory.entries:
            nn = n.name.decode() if n.name else str(n.struct.Id)
            if nn != RES_NAME:
                names.append(nn)
    pe.close()
    if not names:
        die('%s: no BMP textures to fit' % clo)

    mod = k32.LoadLibraryExW(os.path.abspath(clo), None, LOAD_LIBRARY_AS_DATAFILE)
    if not mod:
        die('%s: LoadLibraryEx failed (err %d)' % (clo, ctypes.get_last_error()))
    tex = {}
    try:
        for nn in names:
            res = k32.FindResourceW(mod, nn, RT_BITMAP_NAME)
            if not res:
                continue
            size = k32.SizeofResource(mod, res)
            ptr = k32.LockResource(k32.LoadResource(mod, res))
            tex[nn] = ctypes.string_at(ptr, size)
    finally:
        k32.FreeLibrary(mod)

    # Every distinct colour actually used, across all of this garment's textures,
    # weighted so the commonest get the lowest indices (purely for legibility).
    use = {}
    parsed = {}
    for nn, data in tex.items():
        w, h, rb, table, rows = bmp_parts(data, nn)
        parsed[nn] = (w, h, rb, rows)
        for r in rows:
            for x in range(w):
                c = r[x]
                use[bytes(table[c * 4:c * 4 + 3])] = use.get(bytes(table[c * 4:c * 4 + 3]), 0) + 1

    # 10..229 are the game's own colour ramps; 0-9 and 246-255 are the Windows
    # system colours the UI needs, 0 and 255 can never take the identity branch,
    # and 253 is the engine's transparency key.
    pinned = clz_colour_indices(clo)
    pool = [i for i in range(10, 230) if i != 0xFD and i not in pinned]
    if pinned:
        print('  pinned %d index(es) the CLZ draws its ballz in: %s'
              % (len(pinned), ', '.join(str(i) for i in sorted(pinned))))
        print('  -- these keep the colours you authored and take no texture')
    order = sorted(use, key=lambda c: -use[c])
    if len(order) > len(pool):
        die('%s: %d distinct colours, only %d game indices available'
            % (clo, len(order), len(pool)))
    assign = {c: pool[i] for i, c in enumerate(order)}

    palette = bytearray(stock)
    for c, gi in assign.items():
        palette[gi * 4:gi * 4 + 3] = c
    # A pinned index has to keep the colour the AUTHOR gave it, which lives in
    # the palette already in the .clo -- not the stock colour this starts from.
    # Without this the ballz would go stock rather than merely wrong, which is
    # no better.
    prevBlob = read_resource(clo)
    prev = check_palette(prevBlob, clo) if prevBlob else None
    if prev is not None:
        for gi in sorted(pinned):
            palette[gi * 4:gi * 4 + 3] = prev[gi * 4:gi * 4 + 3]
            print('  index %3d kept at #%02X%02X%02X (the CLZ draws ballz in it)'
                  % (gi, prev[gi * 4 + 2], prev[gi * 4 + 1], prev[gi * 4]))

    bak = clo + '.prefit.bak'
    if not os.path.exists(bak):
        shutil.copy2(clo, bak)
        print('backed up   %s' % bak)

    for nn, data in tex.items():
        w, h, rb, table, rows = bmp_parts(data, nn)
        for r in rows:
            for x in range(w):
                r[x] = assign[bytes(table[r[x] * 4:r[x] * 4 + 3])]
        blob = bmp_build(w, h, rb, bytearray(stock), rows)
        update_named(clo, nn, blob)
        print('re-indexed  BMP/%s  %dx%d' % (nn, w, abs(h)))

    bmp = bmp_build(1, 1, 4, palette, [bytearray(4)])
    update(clo, bmp)
    print('wrote       BMP/PALETTE carrying %d distinct garment colours' % len(assign))
    print('            at game indices %s%s'
          % (sorted(assign.values())[:8],
             ' ...' if len(assign) > 8 else ''))


def update_named(clo, name, blob):
    lang = resource_lang(clo)
    h = k32.BeginUpdateResourceW(os.path.abspath(clo), False)
    if not h:
        die('%s: BeginUpdateResource failed (err %d)' % (clo, ctypes.get_last_error()))
    buf = ctypes.create_string_buffer(blob, len(blob))
    ok = k32.UpdateResourceW(h, RT_BITMAP_NAME, name, lang,
                             ctypes.cast(buf, wintypes.LPVOID), len(blob))
    if not ok:
        k32.EndUpdateResourceW(h, True)
        die('%s: UpdateResource(%s) failed (err %d)' % (clo, name, ctypes.get_last_error()))
    if not k32.EndUpdateResourceW(h, False):
        die('%s: EndUpdateResource failed (err %d)' % (clo, ctypes.get_last_error()))


def cmd_set(clo, bmp):
    data = open(bmp, 'rb').read()
    check_palette(data, bmp)
    bak = clo + '.bak'
    if not os.path.exists(bak):
        shutil.copy2(clo, bak)
        print('backed up  %s' % bak)
    update(clo, data)
    print('wrote      BMP/PALETTE, %d bytes, language %d, into %s'
          % (len(data), resource_lang(clo), clo))


def cmd_show(clo):
    blob = read_resource(clo)
    if blob is None:
        what = {'.clo': 'the garment', '.toy': 'the toy',
                '.env': 'the room'}.get(os.path.splitext(clo)[1].lower(), 'it')
        print('%s: no BMP/PALETTE -- %s renders in the stock game palette'
              % (clo, what))
        return
    table = check_palette(blob, clo)
    print('%s: BMP/PALETTE, %d bytes' % (clo, len(blob)))
    changed = [i for i in range(256)
               if table[i * 4:i * 4 + 3] != b'\x00\x00\x00']
    print('  %d of 256 entries are non-black' % len(changed))
    for i in (10, 11, 12, 50, 51, 52):
        b, g, r = table[i * 4], table[i * 4 + 1], table[i * 4 + 2]
        print('  index %3d  #%02X%02X%02X' % (i, r, g, b))


def cmd_extract(clo, out):
    blob = read_resource(clo)
    if blob is None:
        die('%s: no BMP/PALETTE to extract' % clo)
    open(out, 'wb').write(blob)
    print('wrote %s (%d bytes)' % (out, len(blob)))


def cmd_remove(clo):
    if read_resource(clo) is None:
        print('%s: no BMP/PALETTE, nothing to remove' % clo)
        return
    update(clo, None)
    print('removed BMP/PALETTE from %s' % clo)


def main():
    if len(sys.argv) < 3:
        sys.stderr.write(__doc__)
        sys.exit(2)
    cmd, clo = sys.argv[1], sys.argv[2]
    if not os.path.exists(clo):
        die('%s: no such file' % clo)
    if cmd == 'set':
        if len(sys.argv) < 4:
            die('set needs a palette .bmp')
        cmd_set(clo, sys.argv[3])
    elif cmd == 'show':
        cmd_show(clo)
    elif cmd == 'extract':
        if len(sys.argv) < 4:
            die('extract needs an output path')
        cmd_extract(clo, sys.argv[3])
    elif cmd == 'remove':
        cmd_remove(clo)
    elif cmd == 'indices':
        cmd_indices(clo)
    elif cmd == 'fit':
        refuse_fit_for_props(clo)
        if len(sys.argv) < 4:
            die('fit needs the stock game palette .bmp')
        cmd_fit(clo, sys.argv[3])
    else:
        die('unknown command %r' % cmd)


if __name__ == '__main__':
    main()
