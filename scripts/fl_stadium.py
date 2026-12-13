# SPDX-License-Identifier: GPL-2.0-or-later
"""Convert a PES 2021 / Football Life stadium pack into a Sidest stadium pack for this game.

Work in progress: see docs/modding/stadiums.md ("Converting from later games"). Reads a stadium
pack folder (the layout of Football Life's SiderAddons stadiums: Asset/model/bg/stNNN/...) and
writes a new pack folder. Football Life content stays with its authors: the output is for the
player's own use, never for this repository.
"""
import argparse
import collections
import hashlib
import io
import math
import re
import struct
import sys
import tempfile
import zlib
from functools import partial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fl_kits import Archive, _mip_entry, bc3_encode, ftex_info  # noqa: E402
from fl_scene import StockScenes, scene_older, separate_files, settings_for

TEXTURE_LIMIT = 1024


def faces(d):
    """Number of images in an FTEX: 6 for a cube map (type bit 2 at 0x1C), else 1. The mip table
    has faces x mips entries; the game indexes it as face * mips + level (FUN_02c21bb0, guest
    0x1c21bb0)."""
    n = d[16]
    first = min(_mip_entry(d, i)[0] for i in range(n))
    count = (first - 0x40) // 16
    if count % n:
        raise ValueError('mip table size is not a multiple of the mip count')
    f = count // n
    if f != (6 if d[0x1C] & 4 else 1):
        raise ValueError(f'{f} faces in the mip table, but the type at 0x1C is {d[0x1C]}')
    return f


def drop_top_mips(d, levels):
    """FTEX d without its `levels` largest mips: half the width and height per level, for every
    face. The stored (compressed) mip data is copied as it is."""
    fmt, w, h, n = ftex_info(d)
    if levels <= 0:
        return d
    if levels >= n:
        raise ValueError('cannot drop every mip')
    nf = faces(d)
    entries = [_mip_entry(d, i) for i in range(n * nf)]
    if any(e[4] for e in entries):
        raise ValueError('mip data in a separate .ftexs file (not supported)')
    keep = [f * n + lv for f in range(nf) for lv in range(levels, n)]
    m = n - levels
    head = bytearray(d[:0x40])
    struct.pack_into('<HH', head, 0x0A, max(1, w >> levels), max(1, h >> levels))
    head[0x10] = m
    out = bytearray(head) + bytes(16 * m * nf)
    for i in sorted(keep, key=lambda i: entries[i][0]):       # keep the file's data order
        o, usize, stored, _, ftexs, chunks = entries[i]
        face, lv = divmod(i, n)
        at = len(out)
        out += d[o:o + stored]
        struct.pack_into('<3IBBH', out, 0x40 + 16 * (face * m + lv - levels), at, usize, stored, lv - levels, ftexs, chunks)
    return bytes(out)


# ---- texture storage: this game's rules ------------------------------------------------------
# Each mip table entry points at a chunk table: (stored u16, size u16, offset u32) per chunk; the
# offset's top bit marks a chunk stored without zlib. This game always splits mips into 16 KiB
# chunks and the reader trusts the u16 size (FUN_02c21bb0 subtracts it from the mip size; the
# inflate in FUN_02c253d0, guest 0x1c253d0, has no fallback for raw data). Football Life writes
# 64 KiB chunks (size field 0) and raw chunks without the flag (stored == size), so every texture
# is rewritten.
CHUNK = 16384


def entry_data(d, i):
    """Uncompressed data of mip table entry i, read the Football Life way."""
    o, usize, stored, _, _, chunks = _mip_entry(d, i)
    out = bytearray()
    for c in range(chunks):
        cs, u, off = struct.unpack('<HHI', d[o + 8 * c:o + 8 * c + 8])
        u = u or 0x10000
        raw = d[o + (off & 0x7FFFFFFF):o + (off & 0x7FFFFFFF) + cs]
        if off & 0x80000000:
            out += raw
            continue
        try:
            out += zlib.decompress(raw)
        except zlib.error:
            if cs != u:
                raise
            out += raw
    if len(out) != usize:
        raise ValueError(f'mip entry {i}: {len(out)} bytes, the table says {usize}')
    return bytes(out)


def write_ftex(d, datas):
    """FTEX d with the mip table entries' data replaced by `datas` (one per entry), stored in
    16 KiB chunks the way this game writes them. Header and data order are kept."""
    count = len(datas)
    offsets = [_mip_entry(d, i)[0] for i in range(count)]
    out = bytearray(d[:0x40 + 16 * count])
    for i in sorted(range(count), key=lambda i: offsets[i]):
        data = datas[i]
        table, body = bytearray(), bytearray()
        parts = [data[p:p + CHUNK] for p in range(0, len(data), CHUNK)] or [b'']
        for raw in parts:
            z = zlib.compress(raw, 9)
            off = 8 * len(parts) + len(body)
            if len(z) >= len(raw):
                table += struct.pack('<HHI', len(raw), len(raw), off | 0x80000000)
                body += raw
            else:
                table += struct.pack('<HHI', len(z), len(raw), off)
                body += z
        _, _, _, lv, ftexs, _ = _mip_entry(d, i)
        struct.pack_into('<3IBBH', out, 0x40 + 16 * i, len(out), len(data), len(table) + len(body), lv, ftexs, len(parts))
        out += table + body
    return bytes(out)


# FTEX formats this game's stadiums use: 0 RGBA8, 2 DXT1, 4 DXT5. Football Life also has 11 (BC7),
# which this game cannot show: a BC7 pitch texture crashed the match load (guest 0x1a8ec40).
FTEX_DXT3, FTEX_DXT5, FTEX_BC5, FTEX_BC7 = 3, 4, 9, 11
# Later games' data in texture files: 12 a colour table of their lighting (33 x 33 x 33), 14 the
# movement of a waving flag. Nothing in this game reads either.
FTEX_DATA = (12, 14)
SIDE_LIMIT = 8192


def bc7_to_dxt5(data, w, h):
    from PIL import Image          # BC7 decoding needs Pillow
    img = Image.frombytes('RGBA', (w, h), data, 'bcn', 7)
    px = img.tobytes()
    return bc3_encode([tuple(px[i:i + 4]) for i in range(0, len(px), 4)], w, h)


def bc5_to_dxt5(data):
    """A two-channel normal map as the game's own are stored: x in alpha, y in green, the rest 132.
    The alpha block is the BC5 red block as it is."""
    from PIL import Image
    n = len(data) // 16
    px = Image.frombytes('RGB', (4, 4 * n), data, 'bcn', 5).tobytes()
    out = bytearray()
    for i in range(n):
        green = px[48 * i + 1:48 * i + 48:3]
        out += data[16 * i:16 * i + 8] + bc3_encode([(132, g, 132, 255) for g in green], 4, 4)[8:]
    return bytes(out)


def dxt3_to_dxt5(data, w, h):
    """The colour blocks as they are; only the alpha is stored another way."""
    from PIL import Image
    alpha = Image.frombytes('RGBA', (w, h), data, 'bcn', 2).getchannel('A')
    packed = bc3_encode([(0, 0, 0, a) for a in alpha.tobytes()], w, h)
    return b''.join(packed[i:i + 8] + data[i + 8:i + 16] for i in range(0, len(packed), 16))


def even_sides(d, datas):
    """A compressed picture whose sides are not powers of 2, scaled to the nearest ones, as one
    DXT1 or DXT5 mip. This game's own stadium textures always have such sides, and some exporters
    cut the mips of the others short (width x height bytes instead of whole blocks, the data
    running on), so the picture is read from all the data in a row."""
    from PIL import Image
    fmt, w, h, _ = ftex_info(d)
    code, block = {2: (1, 8), FTEX_DXT3: (2, 16), FTEX_DXT5: (3, 16), FTEX_BC5: (5, 16), FTEX_BC7: (7, 16)}[fmt]
    full = (w + 3) // 4 * 4, (h + 3) // 4 * 4
    need = full[0] * full[1] // 16 * block
    data = b''.join(datas)[:need].ljust(need, b'\0')
    if fmt == FTEX_BC5:
        x, y, _ = Image.frombytes('RGB', full, data, 'bcn', code).split()
        rest = Image.new('L', full, 132)
        img = Image.merge('RGBA', (rest, y, rest, x))
    else:
        img = Image.frombytes('RGBA', full, data, 'bcn', code)
    size = tuple(min(SIDE_LIMIT, max(4, 1 << round(math.log2(v)))) for v in (w, h))
    img = Image.merge('RGBA', [c.crop((0, 0, w, h)).resize(size, Image.Resampling.LANCZOS) for c in img.split()])
    dds = io.BytesIO()
    img.save(dds, 'DDS', pixel_format='DXT1' if fmt == 2 else 'DXT5')
    head = bytearray(d[:0x50])
    struct.pack_into('<3H', head, 8, 2 if fmt == 2 else FTEX_DXT5, *size)
    head[0x10] = 1
    return write_ftex(bytes(head), [dds.getvalue()[128:]])


def normalise(d):
    """Rewrite an FTEX in this game's storage: 16 KiB chunks, flagged raw chunks, BC7, BC5 and DXT3
    as DXT5, sides that are powers of 2 (see even_sides)."""
    fmt, w, h, n = ftex_info(d)
    count = n * faces(d)
    datas = [entry_data(d, i) for i in range(count)]
    if fmt in (2, FTEX_DXT3, FTEX_DXT5, FTEX_BC5, FTEX_BC7) and count == n and (w & (w - 1) or h & (h - 1)):
        return even_sides(d, datas)
    if fmt == FTEX_BC7:
        datas = [bc7_to_dxt5(datas[i], max(4, w >> (i % n)), max(4, h >> (i % n))) for i in range(count)]
        d = bytearray(d)
        struct.pack_into('<H', d, 8, FTEX_DXT5)
    elif fmt == FTEX_DXT3:
        datas = [dxt3_to_dxt5(datas[i], max(4, w >> (i % n)), max(4, h >> (i % n))) for i in range(count)]
        d = bytearray(d)
        struct.pack_into('<H', d, 8, FTEX_DXT5)
    elif fmt == FTEX_BC5:
        datas = [bc5_to_dxt5(x) for x in datas]
        d = bytearray(d)
        struct.pack_into('<H', d, 8, FTEX_DXT5)
    elif fmt not in (0, 2, 4):
        raise ValueError(f'texture format {fmt} is not one this game uses')
    return write_ftex(d, datas)


# Stock textures without smaller mips are only these; community exports leave them out everywhere,
# and thin or distant surfaces then flicker and look jagged.
ONE_MIP = re.compile(r'nomip|filterlut|dummy')


def add_mips(d):
    """FTEX d (DXT1/DXT5, one mip) with the mips stock textures have: down to 4 on the longer side.
    Returned unchanged when it has mips already, is a cube map, or its sides are not powers of 2.
    Each channel is averaged on its own: alpha may hold normal or gloss data, not transparency."""
    fmt, w, h, n = ftex_info(d)
    count = max(w, h).bit_length() - 2
    if n != 1 or fmt not in (2, 4) or count < 2 or w & (w - 1) or h & (h - 1) or faces(d) != 1:
        return d
    from PIL import Image
    kind, code = ('DXT1', 1) if fmt == 2 else ('DXT5', 3)
    datas = [entry_data(d, 0)]
    img = Image.frombytes('RGBA', (w, h), datas[0], 'bcn', code)
    for lv in range(1, count):
        size = max(1, w >> lv), max(1, h >> lv)
        img = Image.merge('RGBA', [b.resize(size, Image.Resampling.BOX) for b in img.split()])
        full = img.resize((max(4, size[0]), max(4, size[1])), Image.Resampling.NEAREST)
        dds = io.BytesIO()
        full.save(dds, 'DDS', pixel_format=kind)
        datas.append(dds.getvalue()[128:])
    head = bytearray(d[:0x40])
    head[0x10] = count
    ftexs = _mip_entry(d, 0)[4]
    for lv in range(count):                                 # these offsets only order the data: smallest first
        head += struct.pack('<3IBBH', count - lv, 0, 0, lv, ftexs, 0)
    return write_ftex(bytes(head), datas)


def fit_texture(d, limit=TEXTURE_LIMIT):
    """Drop top mips until neither side is larger than `limit` (textures with one mip stay)."""
    fmt, w, h, n = ftex_info(d)
    levels = 0
    while max(w, h) >> levels > limit and levels < n - 1:
        levels += 1
    return drop_top_mips(d, levels)


# The game reads a stadium archive whole into a block of about 192 MiB (0xBF00000 read before it
# overflowed, stadiums.md); stay well under it (file alignment and tables add a little).
BUDGET = 180 * 1000 * 1000


def stadium_tag(pack):
    tags = sorted({p.parent.name.lower() for p in (pack / 'Asset/model/bg').glob('st[0-9][0-9][0-9]/#Win')})
    if len(tags) != 1:
        raise ValueError(f'expected one Asset/model/bg/stNNN/#Win folder, found {tags or "none"}')
    return tags[0]


def fit_budget(textures, budget, log=print):
    """textures: {key: ftex bytes}. Drop one mip at a time from the currently largest texture that
    still has more than one mip until the total fits `budget`. Returns the new dict."""
    out = dict(textures)
    total = sum(len(d) for d in out.values())
    while total > budget:
        cands = [k for k, d in out.items() if ftex_info(d)[3] > 1 and max(ftex_info(d)[1:3]) > 64]
        if not cands:
            raise ValueError(f'cannot fit the textures into {budget} bytes')
        k = max(cands, key=lambda k: len(out[k]))
        new = drop_top_mips(out[k], 1)
        total += len(new) - len(out[k])
        out[k] = new
    return out


# ---- parts this game needs that PES 2020+ packs do not have ---------------------------------
# This game loads four light setups per stadium (light_stNNN_df/dr/nf/nr: day/night, fine/rain)
# and six ad board sets in stNNN/ad/#Win. Football Life has light_stNNN_af/ar (pointing at
# common/lut colour tables this game lacks) and keeps the ad boards in Asset/model/bg/common/ad.
# The missing parts are taken from the game's own st001 with 'st001' replaced by the tag (same
# length, so no offsets move). The pitch is always taken from st001: a PES 2021 pitch (pitch_alp,
# pitch_detail, grass_slopetable) leaves the pitch object empty and the match load crashes in the
# pitch effects setup (FUN_02d5eb90, guest 0x1d5ecfb), as the PES 2021 -> 2019 recipe also says.
DONOR = 'st001'
WIN = '#Win'


_M = (1 << 64) - 1
_K0, _K1, _K2, _K3 = 0xc3a5c85c97cb3127, 0xb492b66fbe98f273, 0x9ae16a3b2f90404f, 0xc949d7c7509e6557


def _rot(v, s):
    return ((v >> s) | (v << (64 - s))) & _M if s else v


def _h16(u, v):
    m = 0x9ddfea08eb382d69
    a = ((u ^ v) * m) & _M
    a ^= a >> 47
    b = ((v ^ a) * m) & _M
    b ^= b >> 47
    return (b * m) & _M


def _city64(s):
    """CityHash64 as Fox hashes strings: version 1.0 up to 64 bytes, 1.1's loop above that
    (checked against the string tables of the game's own scenes)."""
    q = lambda i: struct.unpack_from('<Q', s, i)[0]
    sm = lambda v: v ^ (v >> 47)
    n = len(s)
    if n > 64:
        def weak(i, a, b):
            w, x, y, z = q(i), q(i + 8), q(i + 16), q(i + 24)
            a = (a + w) & _M
            b = _rot((b + a + z) & _M, 21)
            c = a
            a = (a + x + y) & _M
            return (a + z) & _M, (b + c + _rot(a, 44)) & _M
        x, y = q(n - 40), (q(n - 16) + q(n - 56)) & _M
        z = _h16((q(n - 48) + n) & _M, q(n - 24))
        v, w = weak(n - 64, n, z), weak(n - 32, (y + _K1) & _M, x)
        x = (x * _K1 + q(0)) & _M
        for i in range(0, (n - 1) & ~63, 64):
            x = (_rot((x + y + v[0] + q(i + 8)) & _M, 37) * _K1) & _M
            y = (_rot((y + v[1] + q(i + 48)) & _M, 42) * _K1) & _M
            x ^= w[1]
            y = (y + v[0] + q(i + 40)) & _M
            z = (_rot((z + w[0]) & _M, 33) * _K1) & _M
            v, w = weak(i, (v[1] * _K1) & _M, (x + w[0]) & _M), weak(i + 32, (z + w[1]) & _M, (y + q(i + 16)) & _M)
            z, x = x, z
        return _h16((_h16(v[0], w[0]) + sm(y) * _K1 + z) & _M, (_h16(v[1], w[1]) + x) & _M)
    if n > 32:
        z = q(24)
        a = (q(0) + (n + q(n - 16)) * _K0) & _M
        b, c = _rot((a + z) & _M, 52), _rot(a, 37)
        a = (a + q(8)) & _M
        c = (c + _rot(a, 7)) & _M
        a = (a + q(16)) & _M
        vf, vs = (a + z) & _M, (b + _rot(a, 31) + c) & _M
        a = (q(16) + q(n - 32)) & _M
        z = q(n - 8)
        b, c = _rot((a + z) & _M, 52), _rot(a, 37)
        a = (a + q(n - 24)) & _M
        c = (c + _rot(a, 7)) & _M
        a = (a + q(n - 16)) & _M
        wf, ws = (a + z) & _M, (b + _rot(a, 31) + c) & _M
        r = sm(((vf + ws) * _K2 + (wf + vs) * _K0) & _M)
        return (sm((r * _K0 + vs) & _M) * _K2) & _M
    if n > 16:
        a, b = (q(0) * _K1) & _M, q(8)
        c, d = (q(n - 8) * _K2) & _M, (q(n - 16) * _K0) & _M
        return _h16((_rot((a - b) & _M, 43) + _rot(c, 30) + d) & _M, (a + _rot(b ^ _K3, 20) - c + n) & _M)
    if n > 8:
        a, b = q(0), q(n - 8)
        return _h16(a, _rot((b + n) & _M, n)) ^ b
    if n >= 4:
        f = lambda i: struct.unpack_from('<I', s, i)[0]
        return _h16((n + (f(0) << 3)) & _M, f(n - 4))
    if n:
        y, z = s[0] + (s[n >> 1] << 8), n + (s[n - 1] << 2)
        return (sm(((y * _K2) ^ (z * _K3)) & _M) * _K2) & _M
    return _K2


def strcode(text):
    """Fox StrCode64: the 48-bit hash a fox2 scene stores for each of its strings."""
    seed1 = (text[0] << 16) + len(text) if text else 0
    return _h16((_city64(text + b'\0') - _K2) & _M, seed1) & 0xFFFFFFFFFFFF


def fox2_strings(fox):
    """(offset, hash, text) of each entry in a fox2 scene's string table."""
    o = struct.unpack_from('<I', fox, 12)[0]
    while o + 12 <= len(fox):
        h, n = struct.unpack_from('<QI', fox, o)
        if not h:
            break
        yield o, h, fox[o + 12:o + 12 + n]
        o += 12 + n


def rename(data, old, new):
    """Package bytes with `old` replaced by `new` (same length) in every path. A package entry
    holds the MD5 of its path (fpk/fpkd) and a fox2 scene the StrCode64 of each string, so the
    hashes of renamed strings are replaced too (only where the stored hash is the string's own)."""
    assert len(old) == len(new)
    o, n = old.encode(), new.encode()
    for path in set(re.findall(rb'/Assets/[A-Za-z0-9_./#-]+', data)):
        if o in path:
            data = data.replace(hashlib.md5(path).digest(), hashlib.md5(path.replace(o, n)).digest())
    base = data.find(b'\xf2box')
    if base >= 0:
        fox = bytearray(data[base:])
        table = [(at, h, s) for at, h, s in fox2_strings(bytes(fox)) if o in s and strcode(s) == h]
        swap = {h: strcode(s.replace(o, n)) for _, h, s in table}
        for i in range(0, struct.unpack_from('<I', fox, 12)[0] - 7, 8):     # entity data: aligned values
            v = struct.unpack_from('<Q', fox, i)[0]
            if v in swap:
                struct.pack_into('<Q', fox, i, swap[v])
        for at, h, _ in table:                                              # the string table's own entries
            struct.pack_into('<Q', fox, at, swap[h])
        data = data[:base] + bytes(fox)
    return data.replace(o, n)


def donor_archive(game, tmp, name=DONOR):
    """One of the game's stadium archives (st001, common), extracted from dt30_g4.cpk into `tmp`."""
    outer = Archive(Path(game) / 'dt30_g4.cpk')
    p = Path(tmp) / f'{name}.cpk'
    p.write_bytes(outer.read(f'asset/model/bg/{name}.cpk'))
    return Archive(p)


# How far the game's own pitch models reach: +x, +z, -x, -z in metres from the centre spot.
PITCHES = {
    'st001': (54.7, 41.5, 54.7, 36.2), 'st002': (58.4, 41.2, 58.4, 39.4), 'st006': (56.8, 49.1, 56.9, 36.0),
    'st013': (61.6, 41.2, 61.6, 38.6), 'st014': (85.3, 37.8, 76.7, 42.3), 'st015': (57.2, 37.9, 57.2, 37.9),
    'st016': (61.7, 39.8, 61.4, 39.6), 'st017': (55.4, 44.1, 55.4, 36.5), 'st018': (54.0, 40.0, 54.0, 35.2),
    'st019': (54.4, 41.4, 54.4, 37.5), 'st020': (54.0, 36.0, 54.0, 36.0), 'st023': (57.8, 39.0, 57.8, 39.0),
    'st024': (57.7, 45.3, 57.7, 39.2), 'st027': (77.5, 37.5, 77.5, 41.2), 'st028': (63.1, 46.0, 63.1, 42.9),
    'st029': (57.5, 42.9, 57.5, 37.5), 'st034': (57.5, 39.3, 57.5, 39.3), 'st035': (56.7, 44.5, 56.7, 38.1),
    'st036': (57.0, 40.9, 57.0, 40.9), 'st040': (60.5, 41.6, 60.7, 39.7), 'st042': (55.9, 40.8, 55.9, 36.4),
    'st043': (56.7, 41.7, 56.7, 37.2), 'st044': (56.5, 44.4, 56.5, 38.8), 'st045': (57.0, 38.1, 57.0, 38.1),
    'st046': (58.7, 41.2, 58.7, 37.0), 'st049': (52.8, 34.3, 52.8, 34.3), 'st050': (55.5, 36.0, 55.5, 36.0),
}


def fmdl_reach(m):
    """How far a model reaches: +x, +z, -x, -z in metres (block 13, its first box)."""
    at = fmdl_blocks(m)[13][1]
    x1, _, z1, _, x0, _, z0 = struct.unpack_from('<7f', m, at)
    return x1, z1, -x0, -z0


def pitch_donor(other, tag):
    """The game's stadium whose pitch fits the pack's best. A pitch that ends short of the pack's
    leaves bare ground before the boards, so a missing metre counts ten times a spare one."""
    key = next((k for k in other if k.lower() == f'asset/model/bg/{tag}/pitch/#win/pitch_{tag}.fpk'), None)
    models = [d for n, d in fpk_read(other[key]) if n.lower().endswith('.fmdl')] if key else []
    if not models:
        return DONOR
    want = [max(v) for v in zip(*map(fmdl_reach, models))]

    def misfit(have):
        return sum(10 * (w - h) if w > h else h - w for w, h in zip(want, have))
    return min(PITCHES, key=lambda st: misfit(PITCHES[st]))


def fmdl_blocks(m):
    """{block id: (entries, address)} of a model's first section."""
    n, _, start = struct.unpack_from('<3I', m, 0x20)
    return {b: (c, start + o) for b, c, o in struct.iter_unpack('<HHI', m[0x40:0x40 + 8 * n])}


def fmdl_textures(m):
    """[(folder, file name, address of the folder's record in block 12, address of its text)]."""
    n0, n1 = struct.unpack_from('<2I', m, 0x20)
    start1, blocks = struct.unpack_from('<I', m, 0x30)[0], fmdl_blocks(m)
    text = next((start1 + struct.unpack_from('<I', m, o + 4)[0] for o in range(0x40 + 8 * n0, 0x40 + 8 * n0 + 12 * n1, 12)
                 if struct.unpack_from('<I', m, o)[0] == 3), None)
    if 6 not in blocks or 12 not in blocks or text is None:
        return []

    def string(i):
        record = blocks[12][1] + 8 * i
        _, size, off = struct.unpack_from('<HHI', m, record)
        return m[text + off:text + off + size].decode('latin1'), record, text + off
    out = []
    for i in range(blocks[6][0]):
        name, folder = struct.unpack_from('<HH', m, blocks[6][1] + 4 * i)
        path, record, at = string(folder)
        out.append((path, string(name)[0], record, at))
    return out


# Folders outside the stadium that models take textures from: the shared one (this game keeps it in
# common.cpk, which Sidest cannot add to) and the cut scenes' (in files: common/demo/).
SHARED, DEMO = '/Assets/pes16/model/bg/common/', '/Assets/pes16/demo/'


def own_textures(other, textures, tag, stock, find, log=print):
    """Later games' staff, cameras, benches and ad boards take textures from shared folders; those
    this game's `stock` lacks are left without a picture and flicker. Copy the textures the models
    name in such a folder to the stadium (`find` reads the pack, then the later game) and point the
    models there. A folder with a name the stadium uses for another picture gets a folder of its own."""
    own_dir = f'/Assets/pes16/model/bg/{tag}/sourceimages/tga/'
    models, wanted = {}, {}
    for key in [k for k in other if k.lower().endswith('.fpk')]:
        for path, m in fpk_read(other[key]):
            for folder, name, record, at in fmdl_textures(m) if m[:4] == b'FMDL' else ():
                if folder.lower().startswith((SHARED.lower(), DEMO.lower())) and len(folder) >= len(own_dir):
                    models.setdefault(key, {}).setdefault(path, set()).add((folder, record, at))
                    wanted.setdefault(folder, {}).setdefault(name.rsplit('.', 1)[0].lower(), name.rsplit('.', 1)[0])
    have = {k.lower(): k for k in textures}
    target, copied, absent = {}, 0, set()
    for folder, names in sorted(wanted.items()):
        inner = ('common/' if folder.lower().startswith(DEMO.lower()) else 'asset/') + folder[len('/Assets/pes16/'):].lower() + '#windx11/'
        if all(f'{inner}{n}.ftex' in stock for n in names):
            continue
        found = {}
        for n, name in names.items():
            d = find(f'{inner}{n}.ftex') or (stock[f'{inner}{n}.ftex']() if f'{inner}{n}.ftex' in stock else None)
            if d is None:
                absent.add(name)
            elif ftex_info(d)[0] not in FTEX_DATA:
                d = normalise(d)
                found[name] = d if ONE_MIP.search(n) else add_mips(d)
        second = folder[:len(SHARED) - len('common/')] + tag + '/' + folder[len(SHARED):]
        if folder.lower().startswith(DEMO.lower()):
            second = f'/Assets/pes16/model/bg/{tag}/demo/sourceimages/tga/'
        for to in (own_dir, second) if len(second) <= len(folder) else (own_dir,):
            out = {f'Asset/{to[len("/Assets/pes16/"):]}#windx11/{name}.ftex': d for name, d in found.items()}
            if all(k.lower() not in have or textures[have[k.lower()]] == d for k, d in out.items()):
                break
        else:
            raise ValueError(f'the textures of {folder} clash with the stadium\'s own')
        target[folder] = to.encode()
        for k, d in out.items():
            if k.lower() not in have:
                textures[k], have[k.lower()] = d, k
                copied += 1
    for key, paths in models.items():
        files = []
        for path, m in fpk_read(other[key]):
            m = bytearray(m)
            for folder, record, at in paths.get(path, ()):
                if folder in target:
                    m[at:at + len(folder)] = target[folder].ljust(len(folder), b'\0')
                    struct.pack_into('<H', m, record + 2, len(target[folder]))
            files.append((path, bytes(m)))
        if files != fpk_read(other[key]):
            other[key] = fpk_write(other[key], files)
    if copied or absent:
        log(f'{tag}: {copied} shared textures copied to the stadium'
            + (f'; not found: {", ".join(sorted(absent))}' if absent else ''))


FILL = ('light', 'ad', '')        # taken from the donor when the pack has none ('' = the main folder's stNNN_df/dr/nf/nr)
REPLACE = ('pitch',)              # always taken from the donor
CONDITION = re.compile(r'_(df|dr|nf|nr|acl|cl|el|normal|olc|sc)\.fpkd?$')


def fill_from_game(other, textures, tag, donor, replace=REPLACE, log=print, borrowed=(), source=DONOR, fill=FILL):
    """Add the donor's light, ad and main-folder condition files (renamed to `tag`) where the pack
    has none for that part, replace the parts in `replace` with the donor's, and add the donor
    textures they name that the pack lacks (a replaced part's always), also for the pack's own
    `borrowed` packages (see own_paths). `other`/`textures`: {rel path: bytes}; `donor` is the archive
    of the game's stadium `source`."""
    added, forced = [], set()
    for part in fill + tuple(p for p in replace if p not in fill):
        sub = f'{part}/' if part else ''
        mine = [k for k in other if k.lower().startswith(f'asset/model/bg/{tag}/{sub}#win/')]
        if part in replace:
            for k in mine:
                del other[k]
        elif part != 'ad' and any(CONDITION.search(k.lower()) for k in mine):
            continue
        have = {k.rsplit('/', 1)[1].lower() for k in mine if k in other}
        for key in sorted(donor.files):
            if (key.startswith(f'asset/model/bg/{source}/{sub}#win/') and key.endswith(('.fpk', '.fpkd'))
                    and 'test.' not in key and (part or CONDITION.search(key))):
                name = donor.files[key][0].rsplit('/', 1)[1].replace(source, tag)   # the archive's own case
                if name.lower() in have:
                    continue
                other[f'Asset/model/bg/{tag}/{sub}{WIN}/{name}'] = rename(donor.read(key), source, tag)
                added.append(name)
                if part in replace:
                    forced.add(name)
    tex_dir = f'Asset/model/bg/{tag}/sourceimages/tga/#windx11/'
    tex_have = {k.rsplit('/', 1)[1].lower() for k in textures}
    own = {k.rsplit('/', 1)[1]: k for k in other}
    for name in added + [n for n in borrowed if n in own and n not in added]:
        data = other[own[name]]
        # FMDL keeps texture names bare (the folder is a separate string), fpkd/fox2 as full paths
        for m in sorted(set(re.findall(rb'[A-Za-z0-9_]{4,}', data))):
            want = m.decode().lower() + '.ftex'
            src = f'asset/model/bg/{source}/sourceimages/tga/#windx11/' + want.replace(tag, source)
            if (name in forced or want not in tex_have) and src in donor.files:
                for k in [k for k in textures if k.rsplit('/', 1)[1].lower() == want]:
                    del textures[k]
                textures[tex_dir + donor.files[src][0].rsplit('/', 1)[1].replace(source, tag)] = normalise(donor.read(src))
                tex_have.add(want)
                added.append(want)
    log(f"{tag}: from the game's {source}: {", ".join(added) or 'nothing needed'}")
    return added


FILE_PTR = 20


def fox2_file_ptrs(fox):
    """(value offset, path or None) of every single FilePtr property in a fox2 scene."""
    _, _, count, str_off, o = struct.unpack_from('<5I', fox)
    strings, s = {}, str_off
    while s + 12 <= len(fox):
        h, n = struct.unpack_from('<QI', fox, s)
        if not h:
            break
        strings[h] = fox[s + 12:s + 12 + n].decode('latin-1')
        s += 12 + n
    for _ in range(count):
        if fox[o + 6:o + 9] != b'ent':
            raise ValueError(f'fox2 entity expected at {o:#x}')
        static, dynamic, props = struct.unpack_from('<HHI', fox, o + 0x24)
        p = o + props
        for _ in range(static + dynamic):
            _, kind, container, _, value, size = struct.unpack_from('<QBBHHH', fox, p)
            if kind == FILE_PTR and container == 0:
                yield p + value, strings.get(struct.unpack_from('<Q', fox, p + value)[0])
            p += size
        o = p


def fpk_read(d):
    """The (name, data) files of a package."""
    rows = [struct.unpack_from('<4Q', d, 0x30 + 0x30 * i) for i in range(struct.unpack_from('<I', d, 0x24)[0])]
    return [(d[at:at + n].decode(), d[off:off + size]) for off, size, at, n in rows]


def fpk_write(head, files):
    """A package with `files`, laid out as the game's own (a stock package comes back byte for
    byte); `head` is any package of the same kind."""
    out = bytearray(head[:0x30]) + bytes(0x30 * len(files))
    name_at = []
    for name, _ in files:
        name_at.append(len(out))
        out += name.encode() + b'\0'
    out += bytes(-len(out) % 16)
    for i, (name, data) in enumerate(files):
        e, raw = 0x30 + 0x30 * i, name.encode()
        struct.pack_into('<4Q', out, e, len(out), len(data), name_at[i], len(raw))
        out[e + 0x20:e + 0x30] = hashlib.md5(raw).digest()
        out += data + bytes(-len(data) % 16)
    struct.pack_into('<I', out, 0x24, len(files))
    struct.pack_into('<I', out, 0x0a, len(out))
    return bytes(out)


def fmdl_invisible(m):
    """The model with every index 0: it loads like the original and draws no triangle."""
    s0cnt, s1cnt, s0start, _, s1start, _ = struct.unpack_from('<6I', m, 0x20)
    table = {b: (c, s0start + o) for b, c, o in struct.iter_unpack('<HHI', m[0x40:0x40 + 8 * s0cnt])}
    data = {b: s1start + o for b, o, _ in struct.iter_unpack('<3I', m[0x40 + 8 * s0cnt:0x40 + 8 * s0cnt + 12 * s1cnt])}
    out = bytearray(m)
    for i in range(table[14][0]):
        kind, size, off, _ = struct.unpack_from('<4I', m, table[14][1] + 16 * i)
        if kind == 1:
            out[data[2] + off:data[2] + off + size] = bytes(size)
    return bytes(out)


def fill_missing_models(other, tag, log=print):
    """Add an invisible model for each one a scene names but its package lacks. PES 2019 community
    packs share one st009 scene naming 12 models (back1 ... right2) and ship center1-3 only. A
    missing model crashes this game (guest 0x1d1d408), even for an entity the scene's list leaves
    out; the game's own scenes always have all their models."""
    for key in [k for k in other if k.lower().startswith(f'asset/model/bg/{tag}/') and k.lower().endswith('.fpkd')]:
        base, pkg = other[key].find(b'\xf2box'), other.get(key[:-1])
        if base < 0 or pkg is None:
            continue
        files = fpk_read(pkg)
        files = [(name, d) for name, d in files if d or not name.lower().endswith('.fmdl')]      # an empty model is none
        names = {name for name, _ in files}
        gone = sorted({path for _, path in fox2_file_ptrs(other[key][base:])
                       if path and path.lower().endswith('.fmdl')} - names)
        if not gone:
            continue
        models = [d for name, d in files if name.lower().endswith('.fmdl')]
        if not models:
            raise ValueError(f'{key} names {len(gone)} models and its package has none')
        blank = fmdl_invisible(min(models, key=len))
        other[key[:-1]] = fpk_write(pkg, files + [(path, blank) for path in gone])
        log(f'{tag}: {key.rsplit("/", 1)[1]} names models its package lacks, added invisible ones: '
            f'{", ".join(g.rsplit("/", 1)[1] for g in gone)}')


# Scene classes newer than this game's: class -> (version here, properties it does not know).
# PES 2019's StadiumModel is version 3; with it in the main scene no stand is drawn.
STADIUM_MODEL = strcode(b'StadiumModel')
# Class -> (this game's class, its version, its instance size, the properties it does not have).
# EnlightenStadiumModel is a StadiumModel with settings for the bounce light this game has no code for.
OLDER_CLASSES = {
    STADIUM_MODEL: (STADIUM_MODEL, 2, 0x190, {strcode(b'demoGroup'), strcode(b'customBits')}),
    strcode(b'EnlightenStadiumModel'): (STADIUM_MODEL, 2, 0x190, {strcode(x) for x in (
        b'demoGroup', b'customBits', b'guid', b'enlightenQuality', b'enlightenModelType', b'outputPixelSize',
        b'clusterSize', b'simpMaxDistance', b'simpMaxInitialNormalDeviation', b'simpMaxGeneralNormalDeviation',
        b'simpExpansionFactor', b'simpSignificantAreaRatio')}),
}
# Classes this game does not have: bounce light data and the later games' time of day and shadow settings.
ENLIGHTEN = {strcode(x) for x in (b'EnlightenProbeSet', b'EnlightenSystemContainer', b'TimeOfDay',
                                  b'TimeOfDaySettings', b'GrShadowSettings')}
ENLIGHTEN_FILES = re.compile(r'\.(sse|caw|pat|puv|rnt|vis)$', re.I)
# The later games' tunnels keep the exposure in TimeOfDaySettings, under these names behind `game` and
# `demo`; here it is an entity per group (0 match, 1 cut scenes), in the same units.
TIME_OF_DAY, EXPOSURE = strcode(b'TimeOfDaySettings'), b'PesExposureSettings'
EXPOSURE_VALUES = (b'exposureCompensation', b'minExposure', b'maxExposure', b'keyValue', b'maxLuminanceValue', b'initialExposureValue')
TRANSFORM, DATA_LIST = strcode(b'transform'), strcode(b'dataList')


def exposure_entities(settings, address):
    """The two exposure entities for the properties {name hash: bytes} of a TimeOfDaySettings entity, at
    `address` and behind it: ([(address, name)], their bytes, the strings they use)."""
    value = lambda name: settings[strcode(name)][32:48]
    rows, out, names = [], b'', {EXPOSURE, b'name', b'dataSet', b'groupId', *EXPOSURE_VALUES}
    for group, prefix in enumerate((b'game', b'demo')):
        if group and not any(value(b'overrideDemoExposure')):
            prefix = b'game'
        values = [value(prefix + n[:1].upper() + n[1:]) for n in EXPOSURE_VALUES]
        values[1:3] = sorted(values[1:3], key=lambda v: struct.unpack_from('<f', v))     # some packs swap them
        name = EXPOSURE + (b'_Demo' if group else b'_Game')
        props = [(b'name', 11, struct.pack('<2Q', strcode(name), 0)), (b'dataSet', 21, value(b'dataSet')),
                 (b'groupId', 4, struct.pack('<2Q', group, 0))] + [(n, 8, v) for n, v in zip(EXPOSURE_VALUES, values)]
        body = b''.join(struct.pack('<QBBHHH16x', strcode(n), kind, 0, 1, 32, 48) + v for n, kind, v in props)
        end = 0x40 + len(body)
        out += struct.pack('<3H4sQ8xHQ2H3I12x', 0x40, 0x90, 0, b'ent\0', address, 0, strcode(EXPOSURE), len(props), 0, 0x40, end, end) + body
        rows.append((address, name))
        names.add(name)
        address += 0x70
    return rows, out, names


def fox2_older(fox):
    """The scene with the entities of OLDER_CLASSES brought to this game's class and version and the
    ENLIGHTEN ones (with their transforms) taken out, or None when it has none of them.
    The exposure in TimeOfDaySettings moves to this game's own entities for it."""
    _, _, count, str_off, o = struct.unpack_from('<5I', fox)
    start, entities, gone, exposure = o, [], set(), None
    for _ in range(count):
        static, dynamic, at = struct.unpack_from('<HHI', fox, o + 0x24)
        p, props = o + at, []
        for i in range(static + dynamic):
            size, = struct.unpack_from('<H', fox, p + 14)
            props.append((i < static, struct.unpack_from('<Q', fox, p)[0], fox[p:p + size]))
            p += size
        address, = struct.unpack_from('<Q', fox, o + 0x0a)
        cls, = struct.unpack_from('<Q', fox, o + 0x1c)
        if cls == TIME_OF_DAY:
            exposure = {name: d for _, name, d in props}
        if cls in ENLIGHTEN:
            gone |= {address} | {struct.unpack_from('<Q', d, 32)[0] for _, name, d in props if name == TRANSFORM}
        entities.append((address, cls, fox[o:o + at], props))
        o = p
    gone.discard(0)
    new_rows, new_entities, new_names = [], b'', set()
    if exposure and strcode(b'demoKeyValue') in exposure and not any(e[1] == strcode(EXPOSURE) for e in entities):
        free = (max(e[0] for e in entities) + 0xff) & ~0xf
        new_rows, new_entities, new_names = exposure_entities(exposure, free)
    out, left, changed, added = bytearray(fox[:start]), 0, bool(gone), False
    for address, cls, head, props in entities:
        if address in gone:
            continue
        head, left = bytearray(head), left + 1
        new, version, instance, drop = OLDER_CLASSES.get(cls, (cls, None, 0, ()))
        if new != cls or (version is not None and struct.unpack_from('<H', head, 0x1a)[0] > version):
            if new != cls:
                struct.pack_into('<H', head, 2, instance)
            struct.pack_into('<HQ', head, 0x1a, version, new)
            props = [p for p in props if p[1] not in drop]
            changed, added = True, added or new != cls
        if gone:
            props = [(fixed, name, _without(d, gone, new_rows) if name == DATA_LIST else d) for fixed, name, d in props]
        parts = [b''.join(d for fixed, _, d in props if fixed == want) for want in (True, False)]
        struct.pack_into('<2H', head, 0x24, sum(p[0] for p in props), sum(not p[0] for p in props))
        struct.pack_into('<2I', head, 0x2c, len(head) + len(parts[0]), len(head) + len(parts[0]) + len(parts[1]))
        out += head + parts[0] + parts[1]
    if not changed:
        return None
    out += new_entities
    struct.pack_into('<2I', out, 8, left + len(new_rows), len(out))
    tail = fox[str_off:]
    missing = sorted(new_names | ({b'StadiumModel'} if added else set()))
    if missing:
        known = {h for _, h, _ in fox2_strings(fox)}
        end = max([at + 12 + len(text) for at, _, text in fox2_strings(fox)], default=str_off) - str_off
        tail = tail[:end] + b''.join(struct.pack('<QI', strcode(n), len(n)) + n for n in missing if strcode(n) not in known) + tail[end:]
    return bytes(out) + tail


def _without(prop, gone, more=()):
    """A name -> entity map property without the entries that point at the entities in `gone`, and with
    one for each (address, name) in `more`."""
    count, = struct.unpack_from('<H', prop, 10)
    rows = [prop[32 + 16 * i:48 + 16 * i] for i in range(count)]
    rows = [r for r in rows if struct.unpack_from('<Q', r, 8)[0] not in gone]
    rows += [struct.pack('<2Q', strcode(name), at) for at, name in more]
    out = bytearray(prop[:32]) + b''.join(rows)
    struct.pack_into('<H', out, 10, len(rows))
    struct.pack_into('<H', out, 14, len(out))
    return bytes(out)


def drop_enlighten(other, tag, log=print):
    """Leave out the precomputed bounce light files (about 53 MB in a usual pack)."""
    size = 0
    for key in [k for k in other if k.lower().endswith('.fpk')]:
        files = fpk_read(other[key])
        keep = [f for f in files if not ENLIGHTEN_FILES.search(f[0])]
        if len(keep) != len(files):
            size += sum(len(d) for _, d in files) - sum(len(d) for _, d in keep)
            other[key] = fpk_write(other[key], keep)
    if size:
        log(f'{tag}: Enlighten data left out ({size / 1e6:.1f} MB)')


def older_scenes(other, tag, log=print):
    """Apply fox2_older to every scene package."""
    for key in [k for k in other if k.lower().endswith('.fpkd')]:
        files = [(name, d[:4] == b'\xf2box' and fox2_older(d) or d) for name, d in fpk_read(other[key])]
        if files != fpk_read(other[key]):
            other[key] = fpk_write(other[key], files)
            log(f'{tag}: {key.rsplit("/", 1)[1]}: newer scene entries brought to this game\'s version')


def ask_older(d):
    """A version 2 skeleton (.ask) as the version 1 this game reads; None when it is not version 2.
    Version 2: 16-byte header, 28-byte bones, then the rotations (16-aligned), then the names.
    Version 1: 8-byte header, 44-byte bones with the rotation inside, then the names. Name offsets
    count from their own field. The PES 2019 staff skeletons become the game's own files exactly."""
    version, n = struct.unpack_from('<2I', d)
    if version != 2:
        return None
    turns = (16 + 28 * n + 15) & ~15
    names = turns + 16 * n
    out = bytearray(struct.pack('<2I', 1, n))
    for i in range(n):
        at = 16 + 28 * i
        first, name, *rest = struct.unpack_from('<7I', d, at)
        name += at + 4 - names                                  # within the name table
        out += struct.pack('<7I', first, 8 + 44 * n + name - (12 + 44 * i), *rest)
        out += d[turns + 16 * i:turns + 16 * i + 16]
    return bytes(out) + d[names:]


def older_skeletons(other, tag, log=print):
    """Apply ask_older to every package: the game ends in an access violation on version 2."""
    for key in [k for k in other if k.lower().endswith('.fpk')]:
        files = fpk_read(other[key])
        new = [(n, n.lower().endswith('.ask') and ask_older(d) or d) for n, d in files]
        if new != files:
            other[key] = fpk_write(other[key], new)
            log(f'{tag}: {key.rsplit("/", 1)[1]}: skeletons brought to this game\'s version')


# Sides that may hold away fans in a normal match, by the crowd layout's first header value
# (FUN_02d4f7a0 and FUN_02d4f5e0). Sides: 0 +z, 1 -z, 2 -x, 3 +x.
AWAY_SIDES = ((3,), (2,), (1,), (0,), (1, 3), (0, 3), (1, 2), (0, 2))


def crowd_ends(d):
    """Crowd layout (audiarea.bin) that only asks for fans its sides have models for.
    Header: 2 u32, then 12 section offsets; a section is side u8, tier u8, area count u16, area
    offsets; an area is 6 floats (bounds), block count u32, blocks of 0x60: index u32, 3 floats,
    corners. Floats 2 and 3 are the home share in a normal and in a split-crowd match: at most 0.4
    picks away fans, at least 0.6 home fans. A side outside AWAY_SIDES has no away models in a
    normal match. In a split-crowd match the away end (side 2 when the second header value is set,
    else 3) has no home models and the other end no away models. Asking for a missing kind divides
    by zero (guest 0x1d45dd5). Every stock layout keeps to this; community ones do not."""
    out = bytearray(d)
    first, second = struct.unpack_from('<2I', d)
    blocks = []                                             # side, offset of float 2
    for sec in struct.unpack_from('<12I', d, 8):
        if sec:
            side, _, n = struct.unpack_from('<2BH', d, sec)
            for area in struct.unpack_from(f'<{n}I', d, sec + 4):
                blocks += [(side, area + 28 + 0x60 * i + 8) for i in range(struct.unpack_from('<I', d, area + 24)[0])]

    def share(at):
        return struct.unpack_from('<f', d, at)[0]

    def home(at):
        if share(at) < 0.499:
            struct.pack_into('<f', out, at, max(0.6, min(0.9, 1 - share(at))))

    away = [side for side, at in blocks if share(at) < 0.499]
    first = min(range(len(AWAY_SIDES)), key=lambda a: (sum(side not in AWAY_SIDES[a] for side in away), a != first, len(AWAY_SIDES[a])))
    struct.pack_into('<I', out, 0, first)
    end = 2 if second else 3
    for side, at in blocks:
        if side not in AWAY_SIDES[first]:
            home(at)
        if side == end and share(at + 4) > 0.401:
            struct.pack_into('<f', out, at + 4, min(0.4, max(0.1, 1 - share(at + 4))))
        elif side == 5 - end:
            home(at + 4)
    return bytes(out)


def fit_crowd(other, tag, log=print):
    """Apply crowd_ends to the crowd package."""
    for key in [k for k in other if re.search(r'/audiarea_[^/]*\.fpk$', k.lower())]:
        files = fpk_read(other[key])
        new = [(n, crowd_ends(d) if n.lower().endswith('audiarea.bin') else d) for n, d in files]
        if new != files:
            other[key] = fpk_write(other[key], new)
            log(f'{tag}: {key.rsplit("/", 1)[1]}: home and away shares fitted to the crowd models each side has')


def fmdl_lod8(m):
    """Give a model with one detail level the layout every stadium model of this game has: 8
    levels per mesh (here 8 copies of the whole mesh), block 16 counting 8, block 20 ending in
    0, 0, 0, -1. Models exported for PES 2019 (st009 center1-3) have one level and are not drawn.
    Returns the new model, or None when it already has more than one level."""
    s0cnt, s1cnt, s0start, s0size, s1start, s1size = struct.unpack_from('<6I', m, 0x20)
    table = {}
    for i in range(s0cnt):
        bid, cnt, off = struct.unpack_from('<HHI', m, 0x40 + 8 * i)
        table[bid] = (i, cnt, s0start + off)
    if not all(b in table for b in (2, 3, 16, 17, 20)) or struct.unpack_from('<I', m, table[16][2])[0] != 1:
        return None
    _, meshes, mesh_at = table[3]
    row, faces, face_at = table[17]
    new17 = bytearray()
    for i in range(meshes):
        first, = struct.unpack_from('<Q', m, mesh_at + 0x30 * i + 0x18)
        new17 += m[face_at + 8 * first:face_at + 8 * first + 8] * 8
    out = bytearray(m[:s0start + s0size])
    out += bytes(-len(out) % 16)
    at = len(out)
    out += new17
    out += bytes(-len(out) % 16)
    struct.pack_into('<HI', out, 0x40 + 8 * row + 2, meshes * 8, at - s0start)
    for i in range(meshes):
        struct.pack_into('<Q', out, mesh_at + 0x30 * i + 0x18, 8 * i)
    for i in range(table[2][1]):                      # each group's first face info: levels x first mesh
        g = table[2][2] + 0x20 * i
        struct.pack_into('<H', out, g + 16, 8 * struct.unpack_from('<H', out, g + 8)[0])
    struct.pack_into('<I', out, table[16][2], 8)
    struct.pack_into('<4i', out, table[20][2] + 16, 0, 0, 0, -1)
    new_s1 = len(out)
    out += m[s1start:s1start + s1size]
    struct.pack_into('<3I', out, 0x2c, new_s1 - s0start, new_s1, s1size)
    return bytes(out)


# Material names: this game's models name a shader family, then a variant. Community exports repeat
# the variant in both places. Pairs as the game's own stadium models have them, for the same
# textures, parameters and vertex layout.
SHADERS = {
    'fox3DDF_Blin': ('fox_3ddf_basic_nrmuv', 'fox3DDF_Blin'),
    'fox3DDF_Blin_LNM': ('fox_3ddf_basic_nrmuv', 'fox3DDF_Blin_LNM'),
    'fox3DDF_GGX': ('fox_3ddf_ggx_nrmuv', 'fox3DDF_GGX_LNM'),
    'fox3DDF_GGX_LNM': ('fox_3ddf_ggx_nrmuv', 'fox3DDF_GGX_LNM'),
    'fox3DDF_GGX_NC': ('fox_3ddf_ggx_nrmuv', 'fox3DDF_GGX_NC_LNM'),
    'fox3DDF_Blin_4MT': ('fox_3ddf_basic_multimt', 'fox3DDF_Blin_4MT_LNM'),
    'fox3DDF_Blin_Translucent': ('fox_3ddf_translucent', 'fox3DDF_Blin_Translucent_LNM'),
    'fox3DFW_Constant': ('fox_3dfw_constant', 'fox3DFW_Constant'),
    'fox3DFW_ConstantSRGB': ('fox_3dfw_constant_srgb', 'fox3DFW_ConstantSRGB'),
    'pes3DFW_GlassColor': ('pes_3dfw_glass', 'pes3DFW_GlassColor_LNM'),
    'pes3DFW_GlassColor_LNM': ('pes_3dfw_glass', 'pes3DFW_GlassColor_LNM'),
    'pes3DDC_Adjust': ('pes_3ddc_adjust', 'pes3DDC_Adjust_LNM'),
    'pes3DDC_Adjust_100': ('pes_3ddc_adjust', 'pes3DDC_Adjust_100_LNM'),
    'pes3DDC_Adjust_110': ('pes_3ddc_adjust', 'pes3DDC_Adjust_110_LNM'),
    'fox3DDF_Blin_NC_LNM': ('fox_3ddf_basic_nrmuv', 'fox3DDF_Blin_NC_LNM'),
    'fox3DDF_Blin_LayerBl_SubNorm_MaskUV': ('fox_3ddf_layer_subnorm_maskuv', 'fox3DDF_Blin_LayerBl_SubNorm_MaskUV_LNM'),
    'pes3DFW_Constant_SRGB_Bill': ('pes_3dfw_const_srgb_bill', 'pes3DFW_Constant_SRGB_Bill'),
    'pes3DFW_Glass': ('pes_3dfw_glass', 'pes3DFW_Glass_LNM'),
    'pes3DFW_Glass_NrmUV': ('pes_3dfw_glass_nrmuv', 'pes3DFW_Glass_NrmUV_LNM'),
    'fox3DDC_Blin': ('fox_3ddc_basic', 'fox3DDC_Blin_LNM'),
}


# Variants only later games have -> this game's closest one. Each loses one effect (the fine second
# normal map, the glow, the GGX highlight of a decal, a flag's waving, the glass's mask), not the material.
LATER_VARIANTS = {
    'fox3DDF_GGX_SubNorm': 'fox3DDF_GGX',
    'fox3DDF_GGX_Emissive': 'fox3DDF_GGX',
    'fox3DDF_GGX_NrmUV_LR': 'fox3DDF_GGX',
    'pes3DDC_Adjust_GGX': 'pes3DDC_Adjust',
    'pes3DDC_Adjust_110_GGX': 'pes3DDC_Adjust_110',
    'fox3DDF_GGX_SubNorm_LR': 'fox3DDF_GGX',
    'fox3DDF_GGX_TexAnim_NC': 'fox3DDF_GGX_NC',
    'fox3DDC_GGX': 'fox3DDC_Blin',
    'pes3DFW_Glass2': 'pes3DFW_Glass',
    'pes3DFW_Glass2_NrmUV': 'pes3DFW_Glass_NrmUV',
}


def fmdl_shaders(m):
    """Give materials that name their variant twice the game's (family, variant) pair. Returns the
    new model (None when nothing changed) and the names that have no known pair."""
    s0cnt, s1cnt, s0start, s0size, s1start, s1size = struct.unpack_from('<6I', m, 0x20)
    table = {}
    for i in range(s0cnt):
        bid, cnt, off = struct.unpack_from('<HHI', m, 0x40 + 8 * i)
        table[bid] = (i, cnt, s0start + off)
    text_row = next((o for o in range(0x40 + 8 * s0cnt, 0x40 + 8 * s0cnt + 12 * s1cnt, 12)
                     if struct.unpack_from('<I', m, o)[0] == 3), None)
    if 8 not in table or 12 not in table or text_row is None:
        return None, set()
    text_off, text_len = struct.unpack_from('<2I', m, text_row + 4)
    if text_off + text_len != s1size:      # the strings must be last, so that they can grow
        return None, set()
    row, count, names_at = table[12]
    records = bytearray(m[names_at:names_at + 8 * count])
    text = bytearray(m[s1start + text_off:s1start + s1size])

    def name(i):
        _, size, off = struct.unpack_from('<HHI', records, 8 * i)
        return text[off:off + size].decode('latin1')

    def index(s):
        for i in range(len(records) // 8):
            if name(i) == s:
                return i
        records.extend(struct.pack('<HHI', 3, len(s), len(text)))
        text.extend(s.encode() + b'\0')
        return len(records) // 8 - 1

    materials, unknown = [], set()
    for i in range(table[8][1]):
        a, b = struct.unpack_from('<HH', m, table[8][2] + 4 * i)
        if name(b) in LATER_VARIANTS:
            materials.append((i, *map(index, SHADERS[LATER_VARIANTS[name(b)]])))
        elif name(a) and name(a) == name(b):
            if name(a) in SHADERS:
                materials.append((i, *map(index, SHADERS[name(a)])))
            else:
                unknown.add(name(a))
    if not materials:
        return None, unknown
    out = bytearray(m[:s0start + s0size])
    for i, a, b in materials:
        struct.pack_into('<HH', out, table[8][2] + 4 * i, a, b)
    out += bytes(-len(out) % 16)
    struct.pack_into('<HI', out, 0x40 + 8 * row + 2, len(records) // 8, len(out) - s0start)
    out += records
    out += bytes(-len(out) % 16)
    new_s1 = len(out)
    out += m[s1start:s1start + text_off] + text
    struct.pack_into('<I', out, text_row + 8, len(text))
    struct.pack_into('<3I', out, 0x2c, new_s1 - s0start, new_s1, text_off + len(text))
    return bytes(out), unknown


def fmdl_no_bones(m):
    """A model without bone groups (block 5) has bone group 0 in every mesh, as the game's do."""
    s0cnt, _, s0start = struct.unpack_from('<3I', m, 0x20)
    table = {b: (c, s0start + o) for b, c, o in struct.iter_unpack('<HHI', m[0x40:0x40 + 8 * s0cnt])}
    if 5 in table or 3 not in table:
        return None
    out = bytearray(m)
    for i in range(table[3][0]):
        struct.pack_into('<H', out, table[3][1] + 0x30 * i + 6, 0)
    return bytes(out) if out != m else None


def fit_models(other, tag, log=print):
    """Bring the stadium's models to the layout this game's own have; rewrite changed packages."""
    for key in [k for k in other if k.lower().endswith('.fpk')]:
        main, changed, files = key.lower().endswith(f'/#win/{tag}.fpk'), [], []
        for path, data in fpk_read(other[key]):
            name, notes = path.rsplit('/', 1)[-1], []
            if name.lower().endswith('.fmdl') and data[:4] == b'FMDL':
                new, unknown = fmdl_shaders(data)
                if new:
                    data, notes = new, notes + ['shader names']
                if unknown:
                    log(f'{tag}: {name}: no known shader pair for {", ".join(sorted(unknown))}')
                for fix, label in ((fmdl_no_bones, 'bone groups'), (fmdl_lod8, 'detail levels')) if main else ():
                    new = fix(data)
                    if new:
                        data, notes = new, notes + [label]
            files.append((path, data))
            if notes:
                changed.append(f'{name} ({", ".join(notes)})')
        if changed:
            other[key] = fpk_write(other[key], files)
            log(f'{tag}: {key.rsplit("/", 1)[1]}: {"; ".join(changed)}')


def name_main_scene(other, tag, log=print):
    """PES 2018+ packs name the main scene `stNNN_modelset.fox2`; this game looks for
    `stNNN.fox2` in `#Win/stNNN.fpkd`, and without it builds no stadium model (no crash, just no
    stands). Rename that package entry (name, length and MD5; the name area keeps its size)."""
    key = next((k for k in other if k.lower() == f'asset/model/bg/{tag}/#win/{tag}.fpkd'), None)
    if not key:
        return
    data = bytearray(other[key])
    want = f'/Assets/pes16/model/bg/{tag}/{tag}.fox2'.encode()
    for i in range(struct.unpack_from('<I', data, 0x24)[0]):
        e = 0x30 + 0x30 * i
        _, _, at, n = struct.unpack_from('<QQQQ', data, e)
        name = bytes(data[at:at + n])
        if name.lower().endswith(f'/{tag}_modelset.fox2'.encode()):
            data[at:at + n] = want + bytes(n - len(want))
            struct.pack_into('<Q', data, e + 0x18, len(want))
            data[e + 0x20:e + 0x30] = hashlib.md5(want).digest()
            other[key] = bytes(data)
            log(f'{tag}: main scene {name.decode().rsplit("/", 1)[1]} renamed {tag}.fox2')


AD_SETS = ('acl', 'cl', 'el', 'normal', 'olc', 'sc')


def place_banners(files, tag, log=print):
    """Move the competition scenes (banners, covers, fixed boards) from Asset/model/bg/common/ad, where
    later games keep them, to stNNN/ad, so that they are converted like the stadium's other scenes.
    Sets this game has no slot for are left out."""
    placed = []
    for key in [k for k in files if k.lower().startswith('asset/model/bg/common/ad/#win/')]:
        data, name = files.pop(key), key.rsplit('/', 1)[1]
        m = re.fullmatch(rf'ad_{tag}_(\w+)\.fpkd?', name.lower())
        if m and m[1] in AD_SETS:
            files[f'Asset/model/bg/{tag}/ad/{WIN}/{name}'] = data
            placed.append(m[1])
    if placed:
        log(f'{tag}: banner scenes: {", ".join(sorted(set(placed)))}')


def change_id(files, old, new):
    """The pack's files with stadium id `old` (stNNN) changed to `new` in names, paths and scenes."""
    out = {}
    for key, d in files.items():
        if key.lower().endswith(('.fpk', '.fpkd')):
            d = rename(d, old, new)
        elif not key.lower().endswith(('.ftex', '.dds', '.png', '.awb')):
            d = d.replace(old.encode(), new.encode())
        out[key.replace(old, new)] = d
    return out


def own_paths(files, tag, log=print):
    """Point references to the donor stadium (st001) at this one. Packs built on st001 keep its
    paths for lighting, boards and TV, and st001's archive is not open in this stadium: without the
    colour table (st001df_FILTERLUT) the picture is washed out. fill_from_game then supplies the
    textures. Returns the names of the changed packages. Left alone when the pack has textures of its own under st001 names."""
    moved = []
    if tag == DONOR or any(DONOR in k.rsplit('/', 1)[1].lower() for k in files if k.lower().endswith('.ftex')):
        return moved
    for key in [k for k in files if k.lower().endswith(('.fpk', '.fpkd'))]:
        new = rename(files[key], DONOR, tag)
        if new != files[key]:
            files[key] = new
            moved.append(key.rsplit('/', 1)[1])
    if moved:
        log(f'{tag}: {DONOR} paths changed to {tag} in {len(moved)} packages')
    return moved


# ---- walk-out scenes and tunnel ---------------------------------------------------------------
SCENE_DIR = 'common/demo/fixdemo/ent/cut_data/'
TABLE = 'common/demo/fixdemo/ent/table_ent.bin'
PASSAGE_DIR = 'common/demo/fixdemoobj/passage/'
DEMO_ARCHIVE = 'dt12_ps4.cpk'
DEMO_DONOR = 'st007'            # a stock stadium with a tunnel of its own


def scene_rows(table):
    """(scene names, rows, rest) of table_ent.bin. A row: [scene index, 8 file names, 5 conditions,
    2 u32, 1 u32]. A condition is type << 8 | value; every row has one of type 1, the stadium (0: any
    stadium without a row). `rest` holds the table's second part, which names scenes, as it is."""
    total, strings, _, na, nb, nc, _, at_r, at_s, _, at_a, at_b, at_c, at_p = struct.unpack_from('<14I', table)
    ends = struct.unpack_from(f'<{strings}I', table, at_s)
    text = [table[at_p + a:at_p + b] for a, b in zip((0,) + ends, ends)]
    a = struct.unpack_from(f'<{na}I', table, at_a)
    b = struct.unpack_from(f'<{nb}H', table, at_b)
    last = struct.unpack_from(f'<{total}I', table, at_r)
    n = b[0]
    counts = b[2:2 + 2 * n:2]
    rows = []
    for scene, count in enumerate(counts):
        for _ in range(count):
            i = len(rows)
            rows.append([scene, text[n + 8 * i:n + 8 * i + 8], b[2 + 2 * n + 5 * i:2 + 2 * n + 5 * i + 5],
                         a[2 * i:2 * i + 2], last[i]])
    m = len(rows)
    return text[:n], rows, (text[n + 8 * m:], b[2 + 2 * n + 5 * m:], a[2 * m:], last[m:], table[at_c:at_c + nc], b[1])


def scene_table(names, rows, rest):
    """The inverse of scene_rows."""
    text2, b2, a2, last2, c, b1 = rest
    text = names + [f for row in rows for f in row[1]] + text2
    b, end = [len(names), b1], 0
    for scene in range(len(names)):
        count = sum(row[0] == scene for row in rows)
        end += count
        b += [count, end]
    b += [x for row in rows for x in row[2]] + list(b2)
    a = [x for row in rows for x in row[3]] + list(a2)
    last = [row[4] for row in rows] + list(last2)
    ends, size = [], 0
    for s in text:
        size += len(s)
        ends.append(size)
    parts = [struct.pack(f'<{len(ends)}I', *ends), struct.pack(f'<{len(last)}I', *last), struct.pack(f'<{len(a)}I', *a),
             struct.pack(f'<{len(b)}H', *b), c, b''.join(text)]
    at = [0x38]
    for part in parts:
        at.append(at[-1] + len(part))
    return struct.pack('<14I', len(last), len(ends), 0, len(a), len(b), len(c), size,
                       at[1], at[0], 0, at[2], at[3], at[4], at[5]) + b''.join(parts)


def stadium_scenes(rows, number, swap):
    """The rows with the default stadium's copied for stadium `number` in every scene `swap` changes
    ({file name: the stadium's own}), each copy behind the rows with the same other conditions."""
    used = {row[0] for row in rows if 0x100 in row[2] and any(f in swap for f in row[1])}
    others = lambda row: (row[0], [0x100 if x >> 8 == 1 else x for x in row[2]])
    out, waiting = [], None
    for i, row in enumerate(rows):
        out.append(row)
        if row[0] in used and 0x100 in row[2]:
            waiting = [row[0], [swap.get(f, f) for f in row[1]],
                       tuple(0x100 | number if x == 0x100 else x for x in row[2]), row[3], row[4]]
        if waiting and (i + 1 == len(rows) or others(rows[i + 1]) != others(row)):
            out.append(waiting)
            waiting = None
    return out


class LaterGame:
    """The game a pack was made for (Football Life, PES 2021): supplies the shared files packs rely on."""
    def __init__(self, folder):
        self.archives = [Archive(p) for p in sorted((Path(folder) / 'Data').glob('*.cpk'))
                         if p.name.startswith(('dt12', 'dt30'))]

    def find(self, path):
        """The file at `path`, or None."""
        return next((a.read(path.lower()) for a in self.archives if path.lower() in a.files), None)


def own_entrance(files, tag, game, log=print, later=None):
    """The pack's walk-out cameras and tunnel for this stadium only. Packs replace the scenes every
    stadium shares (ent_..._st000_..., ent_007_passage01 to 03) and the generic tunnels; here they get
    names of their own and rows in table_ent.bin. Returns {path below an @archive folder: bytes}."""
    scenes = {k.rsplit('/', 1)[1]: d for k, d in files.items() if k.lower().startswith(SCENE_DIR) and k.lower().endswith('.fdc')}
    archive = Archive(Path(game) / DEMO_ARCHIVE)
    stock, find = StockScenes(archive), later and later.find
    out, swap = {}, {}

    def convert(name, d, own, settings=None):
        new, notes = scene_older(d, stock, find, f'cpk_dat/{SCENE_DIR}{own}', settings)
        if notes:
            log(f'{tag}: {name}: {len(notes)} files this game lacks: '
                + ', '.join(f'{n} {what}' for what, n in collections.Counter(notes.values()).items()))
        out[SCENE_DIR + own] = new
        swap[name.encode()] = own.encode()

    for name in sorted(n for n in scenes if '_st000_' in n):
        try:
            convert(name, scenes[name], name.replace('st000', tag))
        except ValueError as e:
            log(f'{tag}: {name} left out: {e}')
    folder = next((f'{PASSAGE_DIR}passage_{n}/' for n in ('02', '01', '03')
                   if any(k.lower().startswith(f'{PASSAGE_DIR}passage_{n}/') for k in files)), None)
    tunnel = own_tunnel(files, folder, tag, archive, log, later) if folder else {}
    if tunnel:
        before = dict(out), dict(swap)
        donor = archive.read(f'{SCENE_DIR}ent_007_{DEMO_DONOR}_cmn_cam.fdc')
        settings = settings_for(donor, f'passage_{DEMO_DONOR}', f'passage_{tag}')
        try:        # all of the tunnel's scenes or none: a camera without its tunnel shows nothing
            for name in sorted(scenes):
                m = re.fullmatch(r'ent_007_passage0([123])(_\w+\.fdc)', name)
                if m:
                    convert(name, scenes[name], f'ent_007_{tag}p{m[1]}{m[2]}', settings)
            # what puts the tunnel in place: the stock file of a stadium with its own, pointed at this one
            own = f'ent_007_{tag}_obj.fdc'
            out[SCENE_DIR + own] = archive.read(f'{SCENE_DIR}ent_007_{DEMO_DONOR}_obj.fdc').replace(DEMO_DONOR.encode(), tag.encode())
            for key in archive.files:
                m = re.fullmatch(SCENE_DIR + r'(ent_007_passage0[123]_obj\w*\.fdc)', key)
                if m:
                    swap[m[1].encode()] = own.encode()
            out.update(tunnel)
        except ValueError as e:
            log(f'{tag}: tunnel left out: {name}: {e}')
            (out, swap), tunnel = before, {}
    if not swap:
        return {}
    names, rows, rest = scene_rows(archive.read(TABLE))
    new = stadium_scenes(rows, int(tag[2:]), swap)
    used = {f.decode() for row in new for f in row[1]}
    out = {k: d for k, d in out.items() if not k.startswith(SCENE_DIR) or k.rsplit('/', 1)[1] in used}
    for d in [d for k, d in out.items() if k.startswith(SCENE_DIR)]:
        out.update(separate_files(d, archive.files))
    out[TABLE] = scene_table(names, new, rest)
    log(f'{tag}: own walk-out: {sum(k.startswith(SCENE_DIR) for k in out)} scene files, {len(new) - len(rows)} rows in table_ent.bin'
        f'{", own tunnel" if tunnel else ""}')
    return out


def own_tunnel(files, folder, tag, archive, log=print, later=None):
    """The tunnel in `folder` as passage_stNNN, converted like the stadium's other packages."""
    parts = {k.rsplit('/', 1)[1]: d for k, d in files.items() if k.startswith(folder) and k.lower().endswith(('.fpk', '.fpkd'))}
    found = {m.decode() for d in parts.values() for m in re.findall(rb'/fixdemoobj/passage/(passage_\w+)/', d)}
    inner = next(iter(found), '')
    if len(found) != 1 or not re.fullmatch(r'passage_st\d{3}', inner):
        log(f'{tag}: tunnel left out: its scenes name {", ".join(sorted(found)) or "no tunnel"}')
        return {}
    want = f'passage_{tag}'
    root = f'{PASSAGE_DIR}{want}/'
    other, textures = {}, {}
    for name, d in parts.items():
        own = name if name.startswith('light_config') else want + name[name.rindex('.'):]
        other[f'{root}{WIN}/{own}'] = rename(d, inner, want)
    drop_enlighten(other, tag, log)
    older_scenes(other, tag, log)
    fit_models(other, tag, log)
    for k, d in files.items():
        if k.lower().startswith(f'{PASSAGE_DIR}{inner}/') and k.lower().endswith('.ftex'):
            textures[k[len(PASSAGE_DIR + inner) + 1:]] = add_mips(normalise(d))
    # textures the pack leaves to its game's own tunnel of the same name
    have = {k.rsplit('/', 1)[1].lower() for k in textures}
    named = {m.decode() for k, d in other.items() if k.endswith('.fpk') or k.endswith('.fpkd')
             for m in re.findall(rb'([A-Za-z0-9_\-]+)\.(?:tga|dds|psd|png|ftex)', d)}
    lost = []
    for name in sorted(n for n in named if f'{n}.ftex'.lower() not in have):
        sub = f'sourceimages/tga/#windx11/{name}.ftex'
        d = later and (later.find(f'{PASSAGE_DIR}{inner}/{sub}'))
        if d:
            new = normalise(d)
            textures[sub] = new if ONE_MIP.search(f'{name}.ftex'.lower()) else add_mips(new)
        else:
            lost.append(name)
    if lost:
        log(f'{tag}: tunnel textures not found: {", ".join(lost)}')
    # a colour table the pack leaves to its game: the one of this game's own tunnel
    have = {k.rsplit('/', 1)[1].lower() for k in textures}
    for lut in {m.decode() for d in other.values() for m in re.findall(rb'(\w+LUT)\.ftex', d)}:
        stock = sorted(k for k in archive.files if k.startswith(PASSAGE_DIR) and k.endswith('lut.ftex'))
        stock = [k for k in stock if '/passage_02/' in k] or stock
        if f'{lut}.ftex'.lower() not in have and stock:
            textures[f'sourceimages/tga/#windx11/{lut}.ftex'] = normalise(archive.read(stock[0]))
            log(f'{tag}: tunnel colour table {lut} from the game')
    other.update({root + k: d for k, d in textures.items()})
    other[f'{root}{want}.xml'] = (f'<?xml version="1.0" encoding="UTF-8"?>\n<config>\n\t<model path="./{want}.fpk"/>\n'
                                  '</config>\n').encode()
    return other


def build(pack, out, budget=BUDGET, log=print, game=None, replace=REPLACE, stadium_id=None, later=None):
    """Copy the stadium's own folder, the thumbnail, collision and ad files naming it; leave out
    textures no model or scene names; shrink textures until the stadium fits `budget`."""
    pack, out = Path(pack), Path(out)
    tag, later = stadium_tag(pack), later and LaterGame(later)
    first_tag = tag
    files = {f.relative_to(pack).as_posix(): f.read_bytes() for f in sorted(pack.rglob('*'))
             if f.is_file() and f.relative_to(pack).parts[0].lower() != 'addon'}
    if stadium_id and f'st{stadium_id:03d}' != tag:
        files = change_id(files, tag, f'st{stadium_id:03d}')
        log(f'{tag}: id changed to st{stadium_id:03d}')
        tag = f'st{stadium_id:03d}'
    place_banners(files, tag, log)
    borrowed = own_paths(files, tag, log) if game else []
    later_light = re.compile(r'/light_st\d+_a[fr]\.fpkd?$')
    names = b''.join(d.lower() for k, d in files.items() if k.lower().endswith(('.fpk', '.fpkd')) and not later_light.search(k))
    textures, other, dropped, mipped = {}, {}, 0, 0
    for rel, d in files.items():
        if not rel.startswith(f'Asset/model/bg/{tag}/') or later_light.search(rel):
            continue
        if rel.lower().endswith('.ftex'):
            if rel.rsplit('/', 1)[1][:-5].lower().encode() not in names:
                dropped += 1
                continue
            if ftex_info(d)[0] in FTEX_DATA:
                continue
            textures[rel] = normalise(d)
            if not ONE_MIP.search(rel.rsplit('/', 1)[1].lower()):
                new = add_mips(textures[rel])
                mipped += new is not textures[rel]
                textures[rel] = new
        else:
            other[rel] = d
    if game:
        with tempfile.TemporaryDirectory() as tmp:
            pitch = pitch_donor(other, tag)
            fill_from_game(other, textures, tag, donor_archive(game, tmp), tuple(p for p in replace if p != 'pitch'), log, borrowed)
            if 'pitch' in replace:
                fill_from_game(other, textures, tag, donor_archive(game, tmp, pitch), ('pitch',), log, source=pitch, fill=())
            if later:
                common = donor_archive(game, tmp, 'common')
                loose = {k.lower(): d for k, d in files.items() if k.lower().endswith('.ftex')}

                def find(path):
                    """In the pack, then in the later game, where a name may hold the stadium's first id."""
                    return loose.get(path) or later.find(path) or later.find(path.replace(tag, first_tag))
                own_textures(other, textures, tag, {k: partial(common.read, k) for k in common.files}, find, log)
    if mipped:
        log(f'{tag}: smaller mips made for {mipped} textures')
    drop_enlighten(other, tag, log)
    name_main_scene(other, tag, log)
    older_scenes(other, tag, log)
    older_skeletons(other, tag, log)
    fit_crowd(other, tag, log)
    fit_models(other, tag, log)
    fill_missing_models(other, tag, log)
    rest = sum(len(d) for d in other.values())
    log(f'{tag}: {len(other)} model and other files ({rest / 1e6:.1f} MB), {len(textures)} textures '
        f'({sum(map(len, textures.values())) / 1e6:.1f} MB), {dropped} textures no model names left out')
    textures = fit_budget(textures, budget - rest, log)
    log(f'{tag}: textures now {sum(map(len, textures.values())) / 1e6:.1f} MB; stadium {(rest + sum(map(len, textures.values()))) / 1e6:.1f} MB')
    # TV, brightness and board settings (tv_condition.xml, draw_parameter_*.xml): without them the TV
    # step fails and the match crashes (guest 0x27d2b3d)
    extra = ('common/render/thumbnail/stadium/', 'common/render/model/bg/hit/stadium/', 'common/bg/model/bg/')
    other.update({k: d for k, d in files.items() if tag in k.lower() and k.lower().startswith(extra)})
    if game:
        other.update({f'@{DEMO_ARCHIVE}/{k}': d for k, d in own_entrance(files, tag, game, log, later).items()})
    for rel, d in list(other.items()) + list(textures.items()):
        p = out / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(d)
    return tag


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('pack', type=Path, help='stadium pack folder (holds Asset/model/bg/stNNN)')
    p.add_argument('out', type=Path, help='new pack folder, e.g. Sidest/stadiums/<Name>')
    p.add_argument('--budget-mb', type=float, default=BUDGET / 1e6)
    p.add_argument('--from-game', action='append', default=[], metavar='PART',
                   help="also replace this part folder with st001's, e.g. audi (crowd); the pitch always comes from the game's stadium it fits best")
    p.add_argument('--game', type=Path, help="this game's folder (holds dt30_g4.cpk): fills light and ad parts from st001")
    p.add_argument('--id', type=int, help='stadium id to give it (1 to 255), when its own (often 9) is taken')
    p.add_argument('--later-game', type=Path, help='folder of the game the pack was made for (Football Life, PES 2021): '
                   'supplies the tunnel textures and animations the pack expects from it')
    a = p.parse_args(argv)
    build(a.pack, a.out, int(a.budget_mb * 1e6), game=a.game, replace=REPLACE + tuple(a.from_game), stadium_id=a.id, later=a.later_game)


if __name__ == '__main__':
    sys.exit(main())
