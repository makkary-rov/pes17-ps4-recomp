# SPDX-License-Identifier: GPL-2.0-or-later
"""Convert licensed kits from an installed Football Life (PES 2021 PC) into a Sidest kit mod.

Reads Football Life's archives and this game's archives, writes into OUT a patched
UniformParameter.bin plus the kit and font textures, following docs/modding/kits.md
("Football Life (PES 2021) to this game"). Football Life content stays with its authors:
the output is for the player's own use, never for this repository.

Example: python3 -I scripts/fl_kits.py --fl "D:/Football Life 26" --game D:/pes17/CUSA04957
         --team 108 --out "Sidest/kits/FL kits"
A team is "ID" (same id in both games) or "FLID:ID". Several --team options build one mod; the
--collars adds all of Football Life's extra collars (117 to 138). The
bundle is shared, so all converted teams must be in the same mod folder (a second run adds to it).
"""
import argparse
import collections
import re
import struct
import sys
import zlib
from pathlib import Path

TEAM_DIR = 'common/character0/model/character/uniform/team'
TEX_DIR = 'Asset/model/character/uniform/texture/#windx11'
MODEL_DIR = 'Asset/model/character/uniform/nocloth/#Win'
BUNDLE = TEAM_DIR + '/UniformParameter.bin'
ADD_ARCHIVE = 'dt02_ps4.cpk'          # where a texture this game lacks is added (Sidest @archive)
SLOTS = {'kit': 0x28, 'back': 0x38, 'chest': 0x48, 'leg': 0x58, 'name': 0x68}
SHIRT_MODELS = {144, 160, 176}


# ---- CPK ----------------------------------------------------------------------------------
_SIZES = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 8, 7: 8, 8: 4, 0xA: 4, 0xB: 8}


def unscramble(b):
    """CPK @UTF tables in this game are XOR-scrambled; Football Life's are plain."""
    b = bytearray(b)
    m = 0x655F
    for i in range(len(b)):
        b[i] ^= m & 0xFF
        m = (m * 0x4115) & 0xFFFF
    return bytes(b)


def utf(b):
    """Rows of an @UTF table as dicts (per-row columns only)."""
    if b[:4] != b'@UTF':
        b = unscramble(b)
    if b[:4] != b'@UTF':
        raise ValueError('not an @UTF table')
    rows_off, str_off = struct.unpack('>II', b[8:16])
    ncols, rowlen, nrows = struct.unpack('>HHI', b[24:32])

    def string(o):
        p = 8 + str_off + o
        return b[p:b.index(0, p)].decode('latin1')
    pos, cols, ro = 32, [], 0
    for _ in range(ncols):
        flag = b[pos]
        name = string(struct.unpack('>I', b[pos + 1:pos + 5])[0])
        pos += 5
        storage, typ = flag & 0xF0, flag & 0x0F
        if storage == 0x30:
            pos += _SIZES[typ]
        elif storage == 0x50:
            cols.append((name, typ, ro))
            ro += _SIZES[typ]
    out = []
    for r in range(nrows):
        row = {}
        for name, typ, off in cols:
            p = 8 + rows_off + r * rowlen + off
            raw = b[p:p + _SIZES[typ]]
            row[name] = string(struct.unpack('>I', raw)[0]) if typ == 0xA else int.from_bytes(raw, 'big')
        out.append(row)
    return out


class Archive:
    def __init__(self, path):
        self.path = Path(path)
        with open(self.path, 'rb') as h:
            h.seek(8)
            header = utf(h.read(struct.unpack('<Q', h.read(8))[0]))[0]
            toc = header['TocOffset']
            content = header.get('ContentOffset', 0)
            h.seek(toc + 8)
            rows = utf(h.read(struct.unpack('<Q', h.read(8))[0]))
        base = content if content and content < toc else toc
        self.files = {}
        for r in rows:
            # Some archives have no DirName column: the full path is in FileName.
            path = (r['DirName'] + '/' + r['FileName']) if r.get('DirName') else r['FileName']
            self.files[path.lower()] = (path, base + r['FileOffset'], r['FileSize'], r.get('ExtractSize', r['FileSize']))

    def read(self, key):
        path, off, size, extract = self.files[key.lower()]
        if extract != size:
            raise ValueError(f'{path} in {self.path.name} is stored compressed (not supported)')
        with open(self.path, 'rb') as h:
            h.seek(off)
            return h.read(size)


class Store:
    """Several archives; with later=True the last archive holding a path wins (season updates)."""
    def __init__(self, archives, later):
        self.archives = archives
        self.later = later

    def find(self, key):
        hits = [a for a in self.archives if key.lower() in a.files]
        return (hits[-1] if self.later else hits[0]) if hits else None

    def read(self, key):
        a = self.find(key)
        if a is None:
            raise KeyError(key)
        return a.read(key)

    def paths(self, prefix):
        prefix = prefix.lower()
        return {k for a in self.archives for k in a.files if k.startswith(prefix)}


# ---- WESYS and the bundle ---------------------------------------------------------------------
def wesys_unpack(b):
    i = b.find(b'WESYS')
    return zlib.decompress(b[i + 13:])


def wesys_pack(template, raw):
    i = template.find(b'WESYS')
    c = zlib.compress(raw, 9)
    return template[:i] + b'WESYS' + struct.pack('<II', len(c), len(raw)) + c


def bundle_entries(raw):
    """name -> (offset, size) of each entry in UniformParameter.bin (unpacked)."""
    out = {}
    for j in range(struct.unpack('<I', raw[:4])[0]):
        off, size, name = struct.unpack('<3I', raw[8 + 12 * j:20 + 12 * j])
        out[raw[name:raw.index(0, name)].decode()] = (off, size)
    return out


# ---- FTEX and BC ------------------------------------------------------------------------------
def _mip_entry(d, level):
    return struct.unpack('<3IBBH', d[0x40 + 16 * level:0x50 + 16 * level])


def ftex_info(d):
    fmt, w, h = struct.unpack('<3H', d[8:14])
    return fmt, w, h, d[16]


def mip_bytes(d, level):
    o, _, _, _, _, chunks = _mip_entry(d, level)
    out = bytearray()
    for c in range(chunks):
        csz, _, off = struct.unpack('<HHI', d[o + 8 * c:o + 8 * c + 8])
        raw = d[o + (off & 0x7FFFFFFF):o + (off & 0x7FFFFFFF) + csz]
        out += raw if off & 0x80000000 else zlib.decompress(raw)
    return bytes(out)


def ftex_rebuild(d, mips):
    """FTEX d with new uncompressed mip data; keeps header, mip order and chunk split."""
    n = d[16]
    offsets = [_mip_entry(d, i)[0] for i in range(n)]
    out = bytearray(d[:min(offsets)])
    for lv in sorted(range(n), key=lambda i: offsets[i]):
        o0, _, _, _, _, chunks = _mip_entry(d, lv)
        sizes = [struct.unpack('<HHI', d[o0 + 8 * c:o0 + 8 * c + 8])[1] for c in range(chunks)]
        data = mips[lv]
        if sum(sizes) != len(data):
            raise ValueError('mip size does not match the template')
        o, table, body, p = len(out), bytearray(), bytearray(), 0
        for u in sizes:
            raw = data[p:p + u]
            p += u
            z = zlib.compress(raw, 9)
            off = 8 * len(sizes) + len(body)
            if len(z) >= u:
                table += struct.pack('<HHI', u, u, off | 0x80000000)
                body += raw
            else:
                table += struct.pack('<HHI', len(z), u, off)
                body += z
        out += table + body
        struct.pack_into('<3I', out, 0x40 + 16 * lv, o, len(data), len(table) + len(body))
    return bytes(out)


def c565(v):
    return ((v >> 11 & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)


def _colour_palette(c0, c1, bc3):
    p0, p1 = c565(c0), c565(c1)
    if c0 > c1 or bc3:
        return [p0, p1, tuple((2 * x + y) // 3 for x, y in zip(p0, p1)), tuple((x + 2 * y) // 3 for x, y in zip(p0, p1))]
    return [p0, p1, tuple((x + y) // 2 for x, y in zip(p0, p1)), (0, 0, 0)]


def bc_decode(data, w, h, fmt):
    """BC1 (fmt 2) or BC3 (fmt 4) to a list of (r,g,b,a)."""
    px = [None] * (w * h)
    bs = 16 if fmt == 4 else 8
    i = 0
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            b = data[i:i + bs]
            i += bs
            if fmt == 4:
                a0, a1 = b[0], b[1]
                abits = int.from_bytes(b[2:8], 'little')
                if a0 > a1:
                    al = [a0, a1] + [((6 - k) * a0 + (k + 1) * a1) // 7 for k in range(6)]
                else:
                    al = [a0, a1] + [((4 - k) * a0 + (k + 1) * a1) // 5 for k in range(4)] + [0, 255]
                cb = b[8:16]
            else:
                cb = b
            c0, c1, bits = struct.unpack('<HHI', cb)
            pal = _colour_palette(c0, c1, fmt == 4)
            for k in range(16):
                r, g, bb = pal[bits >> (2 * k) & 3]
                a = al[abits >> (3 * k) & 7] if fmt == 4 else 255
                px[(by + k // 4) * w + bx + k % 4] = (r, g, bb, a)
    return px


def _rgb565(c):
    return ((c[0] * 31 + 127) // 255 << 11) | ((c[1] * 63 + 127) // 255 << 5) | ((c[2] * 31 + 127) // 255)


def alpha_block(vals):
    """BC3 alpha block (8 bytes) for 16 alpha values, using the full 0..255 range."""
    a0, a1 = max(vals), min(vals)
    if a0 == a1:
        return bytes((a0, a1)) + bytes(6)
    pal = [a0, a1] + [((6 - k) * a0 + (k + 1) * a1) // 7 for k in range(6)]
    bits, nearest = 0, {}
    for k, v in enumerate(vals):
        if v not in nearest:
            off = [abs(p - v) for p in pal]
            nearest[v] = off.index(min(off))
        bits |= nearest[v] << (3 * k)
    return bytes((a0, a1)) + bits.to_bytes(6, 'little')


def bc3_block(px):
    out = alpha_block([p[3] for p in px])
    visible = [p for p in px if p[3] > 16] or px
    lum = lambda p: 2 * p[0] + 5 * p[1] + p[2]
    c0, c1 = _rgb565(max(visible, key=lum)), _rgb565(min(visible, key=lum))
    if c0 < c1:
        c0, c1 = c1, c0
    bits = 0
    if c0 != c1:
        (r0, g0, b0), (r1, g1, b1), (r2, g2, b2), (r3, g3, b3) = _colour_palette(c0, c1, True)
        nearest = {}
        for k, p in enumerate(px):
            if p not in nearest:
                r, g, b, _ = p
                off = ((r0 - r) ** 2 + (g0 - g) ** 2 + (b0 - b) ** 2, (r1 - r) ** 2 + (g1 - g) ** 2 + (b1 - b) ** 2,
                       (r2 - r) ** 2 + (g2 - g) ** 2 + (b2 - b) ** 2, (r3 - r) ** 2 + (g3 - g) ** 2 + (b3 - b) ** 2)
                nearest[p] = off.index(min(off))
            bits |= nearest[p] << (2 * k)
    return out + struct.pack('<HHI', c0, c1, bits)


def bc3_encode(img, w, h):
    out = bytearray()
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            out += bc3_block([img[(by + k // 4) * w + bx + k % 4] for k in range(16)])
    return bytes(out)


# ---- kit texture: decal mask ------------------------------------------------------------------
def dominant_colours(px, step=12, share=0.004):
    c = collections.Counter((p[0] // step, p[1] // step, p[2] // step) for p in px)
    return [tuple(v * step + step // 2 for v in k) for k, n in c.items() if n > len(px) * share]


def decal_alpha(colour, dominant, lo=45, hi=90):
    """0 for the kit's own colours (fabric), 255 for anything far from them (badge, sponsor, logos)."""
    d = min(abs(colour[0] - p[0]) + abs(colour[1] - p[1]) + abs(colour[2] - p[2]) for p in dominant)
    return 255 if d >= hi else 0 if d <= lo else (d - lo) * 255 // (hi - lo)


def remask(d):
    """Write a decal mask into the alpha of every mip of a BC3 kit texture; colour is untouched.
    This game draws alpha as the decal mask; Football Life's kit alpha is all opaque."""
    fmt, w, h, n = ftex_info(d)
    if fmt != 4:
        raise ValueError('kit texture is not BC3')
    lv = min(2, n - 1)
    dominant = dominant_colours(bc_decode(mip_bytes(d, lv), max(4, w >> lv), max(4, h >> lv), 4))
    cache, mips = {}, []
    for level in range(n):
        data = bytearray(mip_bytes(d, level))
        for i in range(0, len(data), 16):
            c0, c1, bits = struct.unpack('<HHI', data[i + 8:i + 16])
            al = []
            for p in _colour_palette(c0, c1, True):
                if p not in cache:
                    cache[p] = decal_alpha(p, dominant)
                al.append(cache[p])
            data[i:i + 8] = alpha_block([al[bits >> (2 * k) & 3] for k in range(16)])
        mips.append(bytes(data))
    return ftex_rebuild(d, mips)


# ---- font sheets ------------------------------------------------------------------------------
def resample(src, sw, sh, box, dw, dh):
    """Area-average box=(x0,y0,x1,y1) of src into dw x dh; colour weighted by alpha."""
    x0, y0, x1, y1 = box
    out = []
    for j in range(dh):
        ya, yb = y0 + (y1 - y0) * j / dh, y0 + (y1 - y0) * (j + 1) / dh
        for i in range(dw):
            xa, xb = x0 + (x1 - x0) * i / dw, x0 + (x1 - x0) * (i + 1) / dw
            r = g = b = a = wt = 0.0
            for y in range(int(ya), max(int(ya) + 1, -int(-yb // 1))):
                fy = min(yb, y + 1) - max(ya, y)
                if fy <= 0 or not 0 <= y < sh:
                    continue
                for x in range(int(xa), max(int(xa) + 1, -int(-xb // 1))):
                    fx = min(xb, x + 1) - max(xa, x)
                    if fx <= 0 or not 0 <= x < sw:
                        continue
                    p = src[y * sw + x]
                    f = fx * fy
                    wa = f * p[3]
                    r += p[0] * wa
                    g += p[1] * wa
                    b += p[2] * wa
                    a += wa
                    wt += f
            out.append((int(r / a), int(g / a), int(b / a), int(a / wt)) if a > 0 else (0, 0, 0, 0))
    return out


def column_runs(img, w, y0, y1, want):
    """Glyphs as column ranges with any opaque pixel in rows y0..y1; the narrowest gaps are
    merged until there are `want` (letters with a gap inside, such as a stencil font)."""
    cols = [any(img[y * w + x][3] > 40 for y in range(y0, y1)) for x in range(w)]
    runs, start = [], None
    for x, v in enumerate(cols + [False]):
        if v and start is None:
            start = x
        if not v and start is not None:
            runs.append([start, x])
            start = None
    while len(runs) > want:
        k = min(range(len(runs) - 1), key=lambda i: runs[i + 1][0] - runs[i][1])
        runs[k][1] = runs[k + 1][1]
        del runs[k + 1]
    if len(runs) != want:
        raise ValueError(f'found {len(runs)} glyphs, expected {want}')
    return runs


def row_extent(img, w, x0, x1, y0, y1):
    ys = [y for y in range(y0, y1) if any(img[y * w + x][3] > 40 for x in range(x0, x1))]
    return (ys[0], ys[-1] + 1) if ys else None


def _paste(dst, dw, glyph, gw, gh, ox, oy, clip):
    cx0, cy0, cx1, cy1 = clip
    for j in range(gh):
        for i in range(gw):
            x, y = ox + i, oy + j
            if cx0 <= x < cx1 and cy0 <= y < cy1:
                dst[y * dw + x] = glyph[j * gw + i]


def digit_sheet(img, sw, sh, cw, ch, glyph_h, glyph_w):
    """Football Life numbers (0-9 in a row) to this game's layout (0-9 stacked, cw x ch cells)."""
    runs = column_runs(img, sw, 0, sh, 10)
    top, bot = row_extent(img, sw, 0, sw, 0, sh)
    s = min(glyph_h / (bot - top), glyph_w / max(b - a for a, b in runs))
    dw, dh = cw, round(ch * 10)
    dst = [(0, 0, 0, 0)] * (dw * dh)
    for k, (a, b) in enumerate(runs):
        gw, gh = max(1, round((b - a) * s)), max(1, round((bot - top) * s))
        glyph = resample(img, sw, sh, (a, top, b, bot), gw, gh)
        _paste(dst, dw, glyph, gw, gh, (cw - gw) // 2, int(k * ch + (ch - gh) / 2), (0, int(k * ch), dw, int((k + 1) * ch)))
    return dst, dw, dh


# The middle of each letter on a 512 px wide name sheet and how far it may reach to either side: the same on all
# sheets of both games (measured), and where the game cuts the letters. They are not evenly spaced.
LETTERS = (((22, 18), (62, 14), (100, 16), (140, 15), (177, 13), (209, 13), (244, 16), (282, 14), (310, 8), (336.5, 12.5), (371, 15),
            (406, 14), (446, 18), (488, 16)),                                                                          # A to N
           ((22, 18), (62, 14), (102, 17), (144, 16), (182, 14), (220, 15), (258, 14), (297, 16), (344, 20), (388, 16), (428, 16),
            (468, 14), (496.5, 6)))                                                                                    # O to Z and .


def name_sheet(img, sw, sh, dw=512, dh=128, body=50, top_pad=5):
    """Football Life letters (A-N / O-Z.) to this game's 512x128 sheet: each letter in its
    place, `body` px high starting `top_pad` px below the top of each 64 px row."""
    row_h = dh // 2
    dst = [(0, 0, 0, 0)] * (dw * dh)
    tops = [row_extent(img, sw, 0, sw, r * sh // 2, (r + 1) * sh // 2)[0] for r in range(2)]
    s = body / (row_extent(img, sw, 0, sw, 0, sh // 2)[1] - tops[0])
    for r, places in enumerate(LETTERS):
        runs = column_runs(img, sw, r * sh // 2, (r + 1) * sh // 2, len(places))
        for (a, b), (middle, reach) in zip(runs, places):
            bottom = row_extent(img, sw, a, b, r * sh // 2, (r + 1) * sh // 2)[1]           # lower for a Q
            gw = max(1, round(min(s * (b - a), 2 * reach * dw / 512)))
            gh = max(1, round(min(s * (bottom - tops[r]), row_h - top_pad - 1)))
            glyph = resample(img, sw, sh, (a, tops[r], b, bottom), gw, gh)
            _paste(dst, dw, glyph, gw, gh, round(middle * dw / 512 - gw / 2), r * row_h + top_pad, (0, r * row_h, dw, (r + 1) * row_h))
    return dst, dw, dh


# Football Life sheet shape (width:height; sizes vary, e.g. 2048x256 per club, 4096x512 for the
# shared league sheets) and this game's layout, per part.
FONT_LAYOUT = {
    'back': (8, lambda img, w, h: digit_sheet(img, w, h, 128, 204.8, 192, 116)),
    'leg': (8, lambda img, w, h: digit_sheet(img, w, h, 64, 102.4, 95, 58)),
    'chest': (8, lambda img, w, h: digit_sheet(img, w, h, 64, 102.4, 95, 58)),
    'name': (4, name_sheet),
}


def convert_font(fl_sheet, part, template):
    fmt, w, h, _ = ftex_info(fl_sheet)
    shape, layout = FONT_LAYOUT[part]
    if w != shape * h:
        raise ValueError(f'{part} sheet is {w}x{h}, expected a {shape}:1 Football Life sheet')
    img = bc_decode(mip_bytes(fl_sheet, 0), w, h, fmt)
    dst, dw, dh = layout(img, w, h)
    tf, tw, th, tn = ftex_info(template)
    if (tf, tw, th, tn) != (4, dw, dh, 1):
        raise ValueError(f'template for {part} is not a one-mip BC3 {dw}x{dh} sheet')
    return ftex_rebuild(template, [bc3_encode(dst, dw, dh)])


# ---- definitions ------------------------------------------------------------------------------
def slot(b, part):
    o = SLOTS[part]
    return b[o:o + 16].split(b'\0')[0].decode('latin1')


def set_slot(b, part, name):
    raw = name.encode('latin1')
    if len(raw) > 15:
        raise ValueError(f'texture name {name} is too long')
    o = SLOTS[part]
    b[o:o + 16] = raw.ljust(16, b'\0')


def merge_definition(fl, ps, collars, pants, log):
    """Football Life's definition with this game's number and name placement and with models this
    game lacks replaced by this game's own choice for the same kit. Texture slots are set later."""
    b = bytearray(fl)
    w = lambda x, o: struct.unpack('<H', x[o:o + 2])[0]
    for o in (0x16, 0x18, 0x1C):
        b[o:o + 2] = ps[o:o + 2]
    struct.pack_into('<H', b, 0x1A, (w(ps, 0x1A) & 0x1FFF) | (w(b, 0x1A) & 0xE000))
    struct.pack_into('<H', b, 0x24, (w(b, 0x24) & ~0x300 & 0xFFFF) | (w(ps, 0x24) & 0x300))
    checks = ((0x00, 'short sleeves model', {1}), (0x01, 'shirt model', SHIRT_MODELS),
              (0x03, 'shorts model', pants), (0x14, 'collar', collars), (0x15, 'winter collar', collars))
    for o, what, valid in checks:
        if b[o] not in valid:
            log(f'  {what} {b[o]} is not in this game: using {ps[o]}')
            b[o] = ps[o]
    return bytes(b)


# ---- conversion -------------------------------------------------------------------------------
CLOTH, SEAM = (139, 178, 93), (74, 49, 220)     # red there, red and green here (the same on every kit checked)


def _srm_colour(c):
    share = min(1, max(0, (CLOTH[0] - c565(c)[0]) / (CLOTH[0] - SEAM[0])))
    red, green = (round(a + share * (b - a)) for a, b in zip(CLOTH[1:], SEAM[1:]))
    return (red * 31 + 127) // 255 << 11 | (green * 63 + 127) // 255 << 5


def convert_srm(d):
    """Football Life's _srm (how cloth, seams and armband shine) in this game's values."""
    from fl_stadium import write_ftex                       # which imports this module
    fmt = ftex_info(d)[0]
    if fmt not in (2, 4):
        raise ValueError(f'a _srm of format {fmt}')
    size, at, mips, known = (8, 0, [], {}) if fmt == 2 else (16, 8, [], {})
    for level in range(ftex_info(d)[3]):
        data = bytearray(mip_bytes(d, level))
        for o in range(at, len(data), size):
            block = bytes(data[o:o + 8])
            if block not in known:
                a, b, index = struct.unpack('<2HI', block)
                new, other = _srm_colour(a), _srm_colour(b)
                if new == other:
                    index = 0
                elif (a > b) != (new > other):              # the order of the two says how the block is read
                    new, other = other, new
                    index ^= 0x55555555 if a > b else ~(index >> 1) & 0x55555555
                known[block] = struct.pack('<2HI', new, other, index)
            data[o:o + 8] = known[block]
        mips.append(bytes(data))
    return write_ftex(d, mips)


def team_spec(s):
    m = re.fullmatch(r'(\d+)(?::(\d+))?', s)
    if not m:
        raise argparse.ArgumentTypeError('team is ID or FLID:ID')
    return int(m.group(1)), int(m.group(2) or m.group(1))


def model_ids(store, name):
    return {int(m.group(1)) for k in store.paths(MODEL_DIR + '/')
            for m in [re.fullmatch(re.escape(MODEL_DIR.lower()) + '/' + name + r'_(\d+)\.fmdl', k)] if m}


def convert(fl, game, teams, out, log=print, all_collars=False):
    out = Path(out)
    bundle_path = out / BUNDLE
    bundle_src = bundle_path.read_bytes() if bundle_path.exists() else game.read(BUNDLE)
    raw = bytearray(wesys_unpack(bundle_src))
    entries = bundle_entries(raw)
    collars, pants = model_ids(game, 'collar'), model_ids(game, 'pants')
    added = model_ids(fl, 'collar') - collars
    used = set(added) if all_collars else set()
    fonts_done = {}
    written = []

    def write(rel, data, add):
        p = out / (('@' + ADD_ARCHIVE + '/') if add else '') / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
        written.append(p)

    for fl_id, ps_id in teams:
        names = sorted(k for k in fl.paths(f'{TEAM_DIR}/{fl_id}/')
                       if re.fullmatch(rf'{fl_id}_def_[a-z0-9]+_realuni\.bin', k.rsplit('/', 1)[1]))
        if not names:
            raise ValueError(f'Football Life has no licensed kit for team {fl_id}')
        for key in names:
            kind = re.search(r'_def_([a-z0-9]+)_realuni', key).group(1)
            fl_def = fl.read(key)
            entry = next((n for n in entries if n.lower() == f'{ps_id}_def_{kind}_realuni.bin'), None)
            if entry is None:
                log(f'team {ps_id}: no {kind} kit in this game\'s bundle, skipped (a generic team or an extra kit)')
                continue
            off, size = entries[entry]
            ps_def = bytes(raw[off:off + size])
            if len(fl_def) != 120 or size != 120:
                raise ValueError(f'{entry}: not a 120-byte licensed definition')
            log(f'{entry} (Football Life {fl_id} {kind})')
            b = bytearray(merge_definition(fl_def, ps_def, collars | added, pants, log))
            used |= {b[0x14], b[0x15]} & added
            kit = slot(ps_def, 'kit')
            set_slot(b, 'kit', kit)
            write(f'{TEX_DIR}/{kit}.ftex', remask(fl.read(f'{TEX_DIR}/{slot(fl_def, "kit")}.ftex')), False)
            srm = f'{TEX_DIR}/{slot(fl_def, "kit")}_srm.ftex'
            if fl.find(srm):
                write(f'{TEX_DIR}/{kit}_srm.ftex', convert_srm(fl.read(srm)), game.find(f'{TEX_DIR}/{kit}_srm.ftex') is None)
            else:
                log(f'  {kit}: no _srm there; this game keeps its own, with the seams of its shirt')
            for part in ('back', 'chest', 'leg', 'name'):
                src = slot(fl_def, part)
                if not src:
                    set_slot(b, part, '')
                    continue
                dst = f'{kit}_{part}'
                exists = game.find(f'{TEX_DIR}/{dst}.ftex') is not None
                if src.lower() not in fonts_done.get(part, {}):
                    try:
                        template = game.read(f'{TEX_DIR}/{dst}.ftex') if exists else game.read(_any_sheet(game, part))
                        sheet = convert_font(fl.read(f'{TEX_DIR}/{src}.ftex'), part, template)
                    except (KeyError, ValueError) as e:
                        log(f'  {part} sheet {src}: {e}; keeping this game\'s sheet')
                        set_slot(b, part, slot(ps_def, part))
                        continue
                    fonts_done.setdefault(part, {})[src.lower()] = sheet
                write(f'{TEX_DIR}/{dst}.ftex', fonts_done[part][src.lower()], not exists)
                set_slot(b, part, dst)
            raw[off:off + size] = b
    if used:
        from fl_collar import extra_collars
        for rel, data in extra_collars(fl, game, used, log).items():
            write(rel, data, True)
    if teams:
        write(BUNDLE, wesys_pack(bundle_src, bytes(raw)), False)
    return written


def _any_sheet(game, part):
    """A one-mip sheet of this game for `part`, used as the template for a sheet it lacks."""
    for k in sorted(game.paths(TEX_DIR + '/')):
        if k.endswith(f'_{part}.ftex'):
            d = game.read(k)
            if ftex_info(d)[3] == 1:
                return k
    raise KeyError(f'no {part} sheet in this game to use as a template')


def open_stores(fl_root, game_root):
    fl_root, game_root = Path(fl_root), Path(game_root)
    fl_files = sorted((fl_root / 'Data').glob('dt*.cpk')) + sorted((fl_root / 'download').glob('*.cpk'))
    game_files = [game_root / n for n in ('dt00_ps4.cpk', 'dt02_ps4.cpk', 'dt34_g4.cpk', 'dt35_ps4.cpk')]
    missing = [str(p) for p in game_files if not p.exists()]
    if not fl_files or missing:
        raise FileNotFoundError('missing: ' + (', '.join(missing) or f'{fl_root}/Data/dt*.cpk'))
    # Football Life: later archives (season updates in download/) win. This game: the update
    # archive dt02 is searched before the base archives.
    return Store([Archive(p) for p in fl_files], later=True), Store([Archive(p) for p in game_files], later=False)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--fl', required=True, help='Football Life folder (holds Data and download)')
    p.add_argument('--game', required=True, help='this game\'s folder (holds dt00_ps4.cpk)')
    p.add_argument('--team', action='append', default=[], type=team_spec, help='ID or FLID:ID')
    p.add_argument('--collars', action='store_true', help='add every collar this game lacks, not only those the teams wear')
    p.add_argument('--out', required=True, help='mod folder, e.g. Sidest/kits/"FL kits"')
    a = p.parse_args(argv)
    if not a.team and not a.collars:
        p.error('give --team or --collars')
    fl, game = open_stores(a.fl, a.game)
    files = convert(fl, game, a.team, a.out, all_collars=a.collars)
    print(f'{len(files)} file(s) written to {a.out}')


if __name__ == '__main__':
    sys.exit(main())
