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
import os
import re
import struct
import sys
import tempfile
import zlib
from concurrent.futures import ProcessPoolExecutor
from functools import partial
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fl_kits import Archive, _mip_entry, bc3_encode, ftex_info  # noqa: E402
from fl_thin import fmdl_stub, thin_models  # noqa: E402
from fl_scene import StockScenes, bundle_read, bundle_write, scene_older, scene_read, scene_write, separate_files, settings_for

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
# which this game shows only with the loader's patch P-006 (see plays_as_is).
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


def plays_as_is(d):
    """The game takes this texture unchanged, with patch P-006 of the loader (BC5, BC7, 64 KiB chunks). Sidest
    mends the size table of textures whose sides are not powers of 2 (src/sidest_ftex.h)."""
    return ftex_info(d)[0] in (0, 2, FTEX_DXT3, FTEX_DXT5, FTEX_BC5, FTEX_BC7)


def normalise_all(datas):
    """normalise() of each texture, on several processor cores when that is worth starting them."""
    work = [len(d) * (20 if ftex_info(d)[0] in (FTEX_BC7, FTEX_BC5, FTEX_DXT3) else 1) for d in datas]
    workers = min(8, (os.cpu_count() or 2) - 1, len(datas))
    if workers < 2 or sum(work) < 20 << 20:
        return [normalise(d) for d in datas]
    order = sorted(range(len(datas)), key=lambda i: -work[i])       # the slowest first, so that no core ends on one
    with ProcessPoolExecutor(workers) as pool:
        done = dict(zip(order, pool.map(normalise, [datas[i] for i in order])))
    return [done[i] for i in range(len(datas))]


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
# length, so no offsets move). The pitch is always this game's (see PITCH_DONOR): a PES 2021 pitch (pitch_alp,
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
                found[name] = d
        for name, d in zip(list(found), normalise_all(list(found.values()))):
            found[name] = d if ONE_MIP.search(name.lower()) else add_mips(d)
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
# A pitch is drawn with a grass material later games no longer have, so material, pictures and lines
# come from this stadium (one grass mesh, only the field's own lines) and the grass gets the pack's shape.
PITCH_DONOR = 'st015'
# Every grass mesh of this game and of the packs looked at places its pictures by this rule, in metres.
PITCH_UV = (0.00715, 0.01267)
GRASS = re.compile(r'pes3DDF_(Pitch20|Turf)')
GRASS_STEP = 5.0                  # longest triangle side in metres; this game's grass is a fine grid


def fmdl_grass(m):
    """The triangles [(x, y, z) * 3] of a pitch model's grass meshes, and the numbers of those meshes."""
    b, meshes, out = fmdl_blocks(m), [], []
    n0, n1 = struct.unpack_from('<2I', m, 0x20)
    start1 = struct.unpack_from('<I', m, 0x30)[0]
    rows = {k: start1 + o for k, o, _ in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1])}
    buffers = [struct.unpack_from('<4I', m, b[14][1] + 16 * i) for i in range(b[14][0])]
    indices = rows[2] + next(off for kind, _, off, _ in buffers if kind == 1)
    for i in range(b[3][0]):
        e = b[3][1] + 0x30 * i
        shader, = struct.unpack_from('<H', m, b[4][1] + 16 * struct.unpack_from('<H', m, e + 4)[0] + 4)
        name, = struct.unpack_from('<H', m, b[8][1] + 4 * shader + 2)
        size, at = struct.unpack_from('<HI', m, b[12][1] + 8 * name + 2)
        if not GRASS.match(m[rows[3] + at:rows[3] + at + size].decode('latin1')):
            continue
        meshes.append(i)
        stream = b[10][1] + 8 * struct.unpack_from('<H', m, b[9][1] + 8 * i + 4)[0]
        buffer, _, stride, _, off = struct.unpack_from('<4BI', m, stream)
        at, (first, count) = rows[2] + buffers[buffer][2] + off, struct.unpack_from('<2I', m, e + 16)
        points = [struct.unpack_from('<3f', m, at + stride * k) for k in struct.unpack_from(f'<{count}H', m, indices + 2 * first)]
        out += [tuple(points[k:k + 3]) for k in range(0, count - 2, 3) if len(set(points[k:k + 3])) == 3]
    return out, meshes


def split_triangles(tris, longest):
    """The same surface in triangles with no side over `longest`. Whether a side is cut depends on that
    side alone, so neighbours stay joined."""
    out = []
    while tris:
        rest = []
        for t in tris:
            mid = [tuple((u + v) / 2 for u, v in zip(*sorted((t[i], t[(i + 1) % 3]))))
                   if math.dist(t[i], t[(i + 1) % 3]) > longest else None for i in range(3)]
            cuts = [i for i in range(3) if mid[i]]
            if not cuts:
                out.append(t)
            elif len(cuts) == 3:
                a, b, c = mid
                rest += [(t[0], a, c), (a, t[1], b), (c, b, t[2]), (a, b, c)]
            else:
                i = cuts[0] if len(cuts) == 1 or cuts[1] - cuts[0] == 1 else 2      # the (first) cut side
                p, r, s = t[i], t[(i + 1) % 3], t[(i + 2) % 3]
                a, b = mid[i], mid[(i + 1) % 3]
                rest += [(p, a, s), (a, r, s)] if not b else [(a, r, b), (p, a, b), (p, b, s)]
        tris = rest
    return out


def fmdl_pitch(m, tris):
    """The game's pitch model `m` with its grass laid on `tris`; None for a model of another layout."""
    b = fmdl_blocks(m)
    n0, n1, start0, size0, start1, _ = struct.unpack_from('<6I', m, 0x20)
    rows = {k: (start1 + o, n) for k, o, n in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1])}
    buffers = [struct.unpack_from('<4I', m, b[14][1] + 16 * i) for i in range(b[14][0])]
    levels, = struct.unpack_from('<I', m, b[16][1])
    if not tris or fmdl_grass(m)[1] != [0] or [x[0] for x in buffers] != [0, 0, 1] or b[17][0] != levels * b[3][0]:
        return None
    count, = struct.unpack_from('<H', m, b[3][1] + 10)
    old, = struct.unpack_from('<I', m, b[3][1] + 0x30 + 16) if b[3][0] > 1 else (buffers[2][1] // 2,)
    fmt, streams = struct.unpack_from('<2BxxH', m, b[9][1]), []
    for i in range(fmt[0]):
        streams.append(struct.unpack_from('<4BI', m, b[10][1] + 8 * (fmt[2] + i)))
    stride = streams[1][2]
    if [(x[0], x[4]) for x in streams] != [(0, 0), (1, 0), (1, 0)] or streams[0][2] != 12 or stride not in (24, 32):
        return None

    def up(t):
        return (t[1][2] - t[0][2]) * (t[2][0] - t[0][0]) > (t[1][0] - t[0][0]) * (t[2][2] - t[0][2])
    side = up(fmdl_grass(m)[0][0])                      # a triangle turned the other way is not drawn
    tris = [t if up(t) == side else t[::-1] for t in tris]
    points = {}
    order = [points.setdefault(p, len(points)) for t in tris for p in t]
    if len(points) > 0xffff:
        return None
    data, (at, size) = m[rows[2][0]:rows[2][0] + rows[2][1]], rows[2]
    flat = data[buffers[1][2]:buffers[1][2] + 16]       # normal and tangent of this game's level grass
    place = [struct.pack('<2f', .5 + PITCH_UV[0] * x, .5 + PITCH_UV[1] * z) for x, _, z in points]
    new = [b''.join(struct.pack('<3f', *p) for p in points), b''.join(flat + uv * ((stride - 16) // 8) for uv in place),
           struct.pack(f'<{len(order)}H', *order)]
    cut = [12 * count, stride * count, 2 * old]
    parts, moved = [], []
    for (_, length, off, _), add, gone in zip(buffers, new, cut):
        gone += -gone % 16 if off != buffers[2][2] else 0
        add += bytes(-len(add) % 16)
        parts.append(add + data[off + gone:off + length])
        parts[-1] += bytes(-len(parts[-1]) % 16)
        moved.append(len(add) - gone)
    out = bytearray(m[:start1])
    off = 0
    for i, (part, (kind, _, _, last)) in enumerate(zip(parts, buffers)):
        struct.pack_into('<4I', out, b[14][1] + 16 * i, kind, len(part), off, last)
        off += len(part)
    first_stream = {struct.unpack_from('<H', m, b[9][1] + 8 * i + 4)[0] for i in range(1, b[3][0])}
    for i in range(min(first_stream, default=b[10][0]), b[10][0]):
        e = b[10][1] + 8 * i
        struct.pack_into('<I', out, e + 4, struct.unpack_from('<I', m, e + 4)[0] + moved[m[e]])
    struct.pack_into('<H', out, b[3][1] + 10, len(points))
    struct.pack_into('<2I', out, b[3][1] + 16, 0, len(order))
    for i in range(1, b[3][0]):
        e = b[3][1] + 0x30 * i + 16
        struct.pack_into('<I', out, e, struct.unpack_from('<I', m, e)[0] + moved[2] // 2)
    for i in range(levels):
        struct.pack_into('<2I', out, b[17][1] + 8 * i, 0, len(order))
    xs, zs = [p[0] for p in points], [p[2] for p in points]
    box = struct.unpack_from('<8f', m, b[13][1])
    struct.pack_into('<8f', out, b[13][1], max(xs + [52.95]), box[1], max(zs + [34.08]), box[3],
                     min(xs + [-52.95]), min([box[5]] + [p[1] for p in points]), min(zs + [-34.08]), box[7])
    body, tail = b''.join(parts), bytearray()
    for i in range(n1):
        e = 0x40 + 8 * n0 + 12 * i
        kind, o, n = struct.unpack_from('<3I', m, e)
        part = body if kind == 2 else m[start1 + o:start1 + o + n]
        tail += bytes(-len(tail) % 16)
        struct.pack_into('<3I', out, e, kind, len(tail), len(part))
        tail += part
    struct.pack_into('<I', out, 0x34, len(tail))
    return bytes(out + tail)


def pack_grass(other, tag):
    """The shape of the pack's own pitch, as triangles (empty when it has none that can be read)."""
    key = next((k for k in other if k.lower() == f'asset/model/bg/{tag}/pitch/#win/pitch_{tag}.fpk'), None)
    return [t for n, d in (fpk_read(other[key]) if key else ()) if n.lower().endswith('.fmdl') and d[:4] == b'FMDL'
            for t in fmdl_grass(d)[0]]


def shape_pitch(other, tag, tris, log=print):
    """Lay the game's grass in stNNN/pitch on the pack's shape, so that it neither ends short of the
    ground around it nor lies over it (which flickers)."""
    key = next(k for k in other if k.lower() == f'asset/model/bg/{tag}/pitch/#win/pitch_{tag}.fpk')
    files = fpk_read(other[key])
    new = [(n, fmdl_pitch(d, split_triangles(tris, GRASS_STEP)) if n.lower().endswith('.fmdl') else d) for n, d in files]
    if any(d is None for _, d in new):
        raise ValueError(f'{tag}: the pitch of {PITCH_DONOR} is laid out in an unknown way')
    other[key] = fpk_write(other[key], new)
    log(f'{tag}: pitch laid on the shape of the pack\'s own')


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


def fox2_place_once(fox, models):
    """The scene with each StadiumModelArray of one of `models` (path hashes) at its own place only, like
    the game's own arrays of one, or None when nothing changes. The entities of the other places stay."""
    _, _, count, str_off, o = struct.unpack_from('<5I', fox)
    out, changed = bytearray(fox[:o]), False
    for _ in range(count):
        static, dynamic, at = struct.unpack_from('<HHI', fox, o + 0x24)
        p, props = o + at, []
        for _ in range(static + dynamic):
            name, kind, _, _, off, size = struct.unpack_from('<QBBHHH', fox, p)
            props.append((name, kind, off, fox[p:p + size]))
            p += size
        entity = fox[o:p]
        if struct.unpack_from('<Q', fox, o + 0x1c)[0] == MODEL_ARRAY and any(
                kind == FILE_PTR and struct.unpack_from('<Q', d, off)[0] in models for _, kind, off, d in props):
            head, sizes = bytearray(fox[o:o + at]), [0, 0]
            for i, (name, kind, off, d) in enumerate(props):
                if name == LOCATORS and len(d) > 32:
                    d = bytearray(d[:32])
                    struct.pack_into('<H', d, 10, 0)
                    struct.pack_into('<H', d, 14, 32)
                    props[i], changed = (name, kind, off, d), True
                sizes[i >= static] += len(d)
            struct.pack_into('<2I', head, 0x2c, at + sizes[0], at + sum(sizes))
            entity = head + b''.join(d for *_, d in props)
        out += entity
        o = p
    if not changed:
        return None
    struct.pack_into('<I', out, 12, len(out))
    return bytes(out) + fox[str_off:]


def fmdl_empty(m):
    """No bytes, or a model without a mesh (448 bytes in Football Life, to hide a part of a stadium). This
    game looks up the mesh groups of every model and ends in an access violation at guest 0x1a07e07."""
    return not m or (m[:4] == b'FMDL' and not fmdl_blocks(m).get(3, (0,))[0])


def fill_missing_models(other, tag, log=print, root='asset/model/bg/{}/'):
    """Add an invisible model for each one a scene names but its package lacks. PES 2019 community
    packs share one st009 scene naming 12 models (back1 ... right2) and ship center1-3 only. A
    missing model crashes this game (guest 0x1d1d408), even for an entity the scene's list leaves
    out; the game's own scenes always have all their models. An invisible model still costs its draws, so
    it is placed once: Parc des Princes names 23 that stand at 1438 places (10,000 draws, 3-5 fps)."""
    for key in [k for k in other if k.lower().startswith(root.format(tag)) and k.lower().endswith('.fpkd')]:
        base, pkg = other[key].find(b'\xf2box'), other.get(key[:-1])
        if base < 0 or pkg is None:
            continue
        files = fpk_read(pkg)
        files = [(name, d) for name, d in files if not (name.lower().endswith('.fmdl') and fmdl_empty(d))]      # an empty model is none
        names = {name for name, _ in files}
        gone = sorted({path for _, path in fox2_file_ptrs(other[key][base:])
                       if path and path.lower().endswith('.fmdl')} - names)
        if not gone:
            continue
        models = [d for name, d in files if name.lower().endswith('.fmdl')] or [
            d for k in sorted(other) if k.lower().endswith('.fpk') for name, d in fpk_read(other[k])
            if name.lower().endswith('.fmdl') and not fmdl_empty(d)]
        if not models:
            raise ValueError(f'{key} names {len(gone)} models and the stadium has none')
        small = min(models, key=len)
        blank = fmdl_stub(small) or fmdl_invisible(small)
        other[key[:-1]] = fpk_write(pkg, files + [(path, blank) for path in gone])
        if other[key].startswith(b'foxfpk'):
            hashes, scenes = {strcode(path.encode()) for path in gone}, fpk_read(other[key])
            once = [(name, d.startswith(b'\xf2box') and fox2_place_once(d, hashes) or d) for name, d in scenes]
            if once != scenes:
                other[key] = fpk_write(other[key], once)
        log(f'{tag}: {key.rsplit("/", 1)[1]} names models its package lacks, added invisible ones: '
            f'{", ".join(g.rsplit("/", 1)[1] for g in gone)}')


# Scene classes newer than this game's: class -> (version here, properties it does not know).
# PES 2019's StadiumModel is version 3; with it in the main scene no stand is drawn.
STADIUM_MODEL = strcode(b'StadiumModel')
# Version 1 in later games: one model at many places, in the surroundings of the aerial shot.
MODEL_ARRAY = strcode(b'StadiumModelArray')
LOCATORS = strcode(b'locators')     # its other places
# Class -> (this game's class, its version, its instance size, the properties it does not have).
# EnlightenStadiumModel is a StadiumModel with settings for the bounce light this game has no code for.
OLDER_CLASSES = {
    STADIUM_MODEL: (STADIUM_MODEL, 2, 0x190, {strcode(b'demoGroup'), strcode(b'customBits')}),
    MODEL_ARRAY: (MODEL_ARRAY, 0, 0x1a0, {strcode(b'demoGroup'), strcode(b'customBits')}),
    strcode(b'EnlightenStadiumModel'): (STADIUM_MODEL, 2, 0x190, {strcode(x) for x in (
        b'demoGroup', b'customBits', b'guid', b'enlightenQuality', b'enlightenModelType', b'outputPixelSize',
        b'clusterSize', b'simpMaxDistance', b'simpMaxInitialNormalDeviation', b'simpMaxGeneralNormalDeviation',
        b'simpExpansionFactor', b'simpSignificantAreaRatio')}),
}
# A model later games leave out of scenes (demoGroup) has a kind for that here: 14 is shown in play only, 15 in
# scenes only, as this game's own tunnel covers have it.
DEMO_GROUP, KIND, NOT_IN_SCENES, PLAY_ONLY = strcode(b'demoGroup'), strcode(b'kind'), 6, 14
# Classes this game does not have: bounce light data and the later games' time of day and shadow settings.
ENLIGHTEN = {strcode(x) for x in (b'EnlightenProbeSet', b'EnlightenSystemContainer', b'TimeOfDay',
                                  b'TimeOfDaySettings', b'GrShadowSettings', b'AtmosphericFogParams')}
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
            if new != cls or cls == MODEL_ARRAY:
                struct.pack_into('<H', head, 2, instance)
            struct.pack_into('<HQ', head, 0x1a, version, new)
            value = lambda d: struct.unpack_from('<H', d, 12)[0]
            if any(n == DEMO_GROUP and struct.unpack_from('<I', d, value(d))[0] == NOT_IN_SCENES for _, n, d in props):
                props = [(fixed, n, d[:value(d)] + struct.pack('<I', PLAY_ONLY) + d[value(d) + 4:] if n == KIND else d)
                         for fixed, n, d in props]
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


def seat_blocks(d):
    """[(side, offset of float 2)] of the blocks in a seat layout (audiarea.bin, flagarea.bin)."""
    blocks = []
    for sec in struct.unpack_from('<12I', d, 8):
        if sec:
            side, _, n = struct.unpack_from('<2BH', d, sec)
            for area in struct.unpack_from(f'<{n}I', d, sec + 4):
                blocks += [(side, area + 28 + 0x60 * i + 8) for i in range(struct.unpack_from('<I', d, area + 24)[0])]
    return blocks


def plain_shares(d):
    """A seat layout without Football Life's marks: it adds 2 or 4 to the home share of some blocks.
    For the waving flags (flagarea.bin) that is a share of 290% or more here, and the game takes more
    seats from its list than there are (guest 0x1e3c516)."""
    if struct.unpack_from('<I', d)[0] >= len(AWAY_SIDES):       # st050's flags have another layout
        return d
    out = bytearray(d)
    for _, block in seat_blocks(d):
        for at in (block, block + 4):
            value = struct.unpack_from('<f', d, at)[0]
            if value >= 2:
                struct.pack_into('<f', out, at, value - (4 if value >= 4 else 2))
    return bytes(out)


def crowd_ends(d):
    """Crowd layout (audiarea.bin) that only asks for fans its sides have models for.
    Header: 2 u32, then 12 section offsets; a section is side u8, tier u8, area count u16, area
    offsets; an area is 6 floats (bounds), block count u32, blocks of 0x60: index u32, 3 floats,
    corners. Floats 2 and 3 are the home share in a normal and in a split-crowd match: at most 0.4
    picks away fans, at least 0.6 home fans. A side outside AWAY_SIDES has no away models in a
    normal match. In a split-crowd match the away end (side 2 when the second header value is set,
    else 3) has no home models and the other end no away models. Asking for a missing kind divides
    by zero (guest 0x1d45dd5). Every stock layout keeps to this; community ones do not."""
    d = plain_shares(d)
    out = bytearray(d)
    first, second = struct.unpack_from('<2I', d)
    blocks = seat_blocks(d)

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
    """Fit the seats of the crowd (crowd_ends) and of the waving flags (plain_shares) to this game."""
    for part, fit, what in (('audi', crowd_ends, 'home and away shares fitted to the crowd models each side has'),
                            ('flag', plain_shares, 'marks taken off the home shares')):
        for key in [k for k in other if re.search(rf'/{part}area_[^/]*\.fpk$', k.lower())]:
            files = fpk_read(other[key])
            new = [(n, fit(d) if n.lower().endswith(part + 'area.bin') else d) for n, d in files]
            if new != files:
                other[key] = fpk_write(other[key], new)
                log(f'{tag}: {key.rsplit("/", 1)[1]}: {what}')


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
    'fox3DDF_Blin_LayerSRGBBl': ('fox_3ddf_layer', 'fox3DDF_Blin_LayerSRGBBl_LNM'),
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
    'fox3DDF_Blin_NC': ('fox_3ddf_basic_nrmuv', 'fox3DDF_Blin_NC_LNM'),
    'fox3DDF_Blin_Translucent_NC': ('fox_3ddf_translucent', 'fox3DDF_Blin_Translucent_NC_LNM'),
    'pes3DDC_Puddle': ('pes_3ddc_puddle', 'pes3DDC_Puddle_LNM'),
    'fox3DDF_Blin_LayerMul': ('fox_3ddf_layer', 'fox3DDF_Blin_LayerMul_LNM'),
    'fox3DFW_Glass_CommonRef': ('fox_3dfw_glass_commonref', 'fox3DFW_Glass_CommonRef_LNM'),
    'fox3DDF_Blin_LayerBl_MaskUV': ('fox_3ddf_layer_maskuv', 'fox3DDF_Blin_LayerBl_MaskUV_LNM'),
}


# Variants only later games have -> this game's closest one. Each loses one effect (the fine second
# normal map, the glow, the GGX highlight of a decal, a flag's waving, the glass's mask), not the material.
LATER_VARIANTS = {
    'fox3DDF_GGX_LayerSRGBBl': 'fox3DDF_Blin_LayerSRGBBl',
    'pes3DDF_Pitch2020': 'fox3DDF_Blin',         # only the pitch in surroundings, see fmdl_far_pitch
    'fox3DDF_GGX_SubNorm': 'fox3DDF_GGX',
    'fox3DDF_GGX_Emissive': 'fox3DDF_GGX',
    'fox3DDF_GGX_Emissive_UVScroll': 'fox3DDF_GGX',
    'fox3DDF_GGX_NrmUV_LR': 'fox3DDF_GGX',
    'pes3DDC_Adjust_GGX': 'pes3DDC_Adjust',
    'pes3DDC_Adjust_110_GGX': 'pes3DDC_Adjust_110',
    'fox3DDF_GGX_SubNorm_LR': 'fox3DDF_GGX',
    'fox3DDF_GGX_TexAnim_NC': 'fox3DDF_GGX_NC',
    'fox3DDC_GGX': 'fox3DDC_Blin',
    'fox3DDC_GGX_AlphaMask': 'fox3DDC_Blin',     # lying snow, see SNOW
    'pes3DDC_Puddle_GGX': 'pes3DDC_Puddle',
    'pes3DFW_Glass2': 'pes3DFW_Glass',
    'pes3DFW_Glass2_NrmUV': 'pes3DFW_Glass_NrmUV',
    'pes3DFW_Glass2_ShadowLayer_ShadowUV': 'pes3DFW_Glass',
    'pes3DFW_Glass3_NrmUV': 'fox3DFW_Glass_CommonRef',
    'fox3DDF_Blin_Translucent_SubTrm': 'fox3DDF_Blin_Translucent',
    'fox3DDF_GGX_LayerBl_MaskUV': 'fox3DDF_Blin_LayerBl_MaskUV',
    'pes3DFW_Glass3': 'fox3DFW_Glass_CommonRef',    # mirrors the surroundings, not a picture of its own
    'fox3DDF_GGX_LayerMul': 'fox3DDF_Blin_LayerMul',
    'fox3DDF_GGX_LayerBl_SubNorm_MaskUV': 'fox3DDF_Blin_LayerBl_SubNorm_MaskUV',
    'pes3DDC_Adjust_100_GGX': 'pes3DDC_Adjust_100',
}

# The variants this game's own stadiums and tunnels use, with the suffix _LNM or without it.
OWN_VARIANTS = {v + lnm for lnm in ('', '_LNM') for v in '''
    fox3DDC_Blin fox3DDF_Blin fox3DDF_Blin_NC fox3DDF_Blin_2MT fox3DDF_Blin_3MT fox3DDF_Blin_4MT fox3DDF_Blin_NrmUV
    fox3DDF_EdgeTrans fox3DDF_GGX fox3DDF_GGX_NC fox3DDF_Blin_LayerMul fox3DDF_Blin_LayerSRGBBl fox3DDF_Blin_LayerBl_MaskUV
    fox3DDF_Blin_LayerBl_SubNorm_MaskUV fox3DDF_MicroRoughness fox3DDF_Blin_SubNorm fox3DDF_TempolaryAlbedoView
    fox3DDF_TempolaryView fox3DDF_Blin_Translucent fox3DDF_Blin_Translucent_NC fox3DFW_Constant fox3DFW_Constant_NDR
    fox3DFW_ConstantSRGB fox3DFW_Glass fox3DFW_GlassColor_CommonRef fox3DFW_Glass_CommonRef fox3DFW_Lambert
    pes3DDC_Adjust pes3DDC_Adjust_100 pes3DDC_Adjust_110 pes3DDC_Puddle pes3DDF_Blin_Reflect_NrmUV pes3DDF_Crowd_4MT
    pes3DDF_Turf4 pes3DDF_Turf5 pes3DDF_WavingSurface pes3DFW_Constant_SRGB_Bill pes3DFW_ConstantSRGB_UvMatrix
    pes3DFW_GlassColor pes3DFW_Glass pes3DFW_GlassColor_NrmUV pes3DFW_Glass_NrmUV tpp3DFW_Constant_Sky'''.split()}
# The later games' lit materials with a picture that glows on top. This game has none; its screens,
# windows and lamps are unlit materials that show one picture at a brightness.
GLOW, GLOW_SCROLL = 'fox3DDF_GGX_Emissive', 'fox3DDF_GGX_Emissive_UVScroll'
# That one shows the picture as it is; ConstantSRGB darkens it first (the Allianz Arena's shell was dull with it).
UNLIT = ('fox_3dfw_constant', 'fox3DFW_Constant')


def fmdl_glow(m):
    """The glowing materials as this game's unlit one, showing the glowing picture at the same
    brightness; None when there is none. A scrolling one whose glow is another picture than its
    surface (the lamps of moving cars) stays for fmdl_shaders, which makes it an ordinary surface."""
    n0, n1, start0, _, start1, size1 = struct.unpack_from('<6I', m, 0x20)
    blocks, at_row = fmdl_blocks(m), 0x40 + 8 * n0
    rows = {k: (o, n) for k, o, n in struct.iter_unpack('<3I', m[at_row:at_row + 12 * n1])}
    if not {4, 6, 7, 8, 12} <= set(blocks) or not {0, 3} <= set(rows) or sum(rows[3]) != size1:
        return None
    text = bytearray(m[start1 + rows[3][0]:start1 + size1])
    part = lambda b, size: bytearray(m[blocks[b][1]:blocks[b][1] + size * blocks[b][0]])
    materials, links, pairs, records = part(4, 16), part(7, 4), part(8, 4), part(12, 8)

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

    picture = lambda i: m[blocks[6][1] + 4 * i:blocks[6][1] + 4 * i + 4]
    white, done = rows[0][1] // 16, {}
    for i in range(blocks[4][0]):
        shader, textures, params, texture, param = struct.unpack_from('<HBBHH', materials, 16 * i + 4)
        variant = name(struct.unpack_from('<H', pairs, 4 * shader + 2)[0])
        if variant not in (GLOW, GLOW_SCROLL):
            continue
        link = lambda first, n: {name(a): v for a, v in struct.iter_unpack('<HH', links[4 * first:4 * (first + n)])}
        shown, values = link(texture, textures), link(param, params)
        glow, level = shown.get('EmissiveMap_Tex_LIN'), values.get('EmissiveIntensity')
        if glow is None or level is None or (variant == GLOW_SCROLL and picture(glow) != picture(shown.get('Base_Tex_SRGB', glow))):
            continue
        if UNLIT not in done:
            done[UNLIT] = len(pairs) // 4
            pairs += struct.pack('<HH', *map(index, UNLIT))
        struct.pack_into('<HBBHH', materials, 16 * i + 4, done[UNLIT], 1, 2, len(links) // 4, len(links) // 4 + 1)
        links += struct.pack('<6H', index('Mask_Tex_LIN'), glow, index('SelfColor'), white, index('SelfColorIntensity'), level)
    if not done:
        return None
    out = bytearray(m[:start1])
    out[blocks[4][1]:blocks[4][1] + len(materials)] = materials
    for i in range(n0):
        kind, = struct.unpack_from('<H', m, 0x40 + 8 * i)
        data, size = {7: (links, 4), 8: (pairs, 4), 12: (records, 8)}.get(kind, (None, 0))
        if data is not None:
            out += bytes(-len(out) % 16)
            struct.pack_into('<HI', out, 0x42 + 8 * i, len(data) // size, len(out) - start0)
            out += data
    out += bytes(-len(out) % 16)
    tail, new1 = bytearray(), len(out)
    for i, (kind, (off, size)) in enumerate(rows.items()):
        data = m[start1 + off:start1 + off + size]
        if kind == 0:
            data += struct.pack('<4f', 1, 1, 1, 1) + bytes(240)      # 256 bytes: the vertices keep their alignment
        elif kind == 3:
            data = text
        struct.pack_into('<3I', out, at_row + 12 * i, kind, len(tail), len(data))
        tail += data + (bytes(-len(data) % 16) if kind != 3 else b'')
    struct.pack_into('<3I', out, 0x2c, new1 - start0, new1, len(tail))
    return bytes(out + tail)


def fmdl_far_pitch(m):
    """A later game's pitch in the surroundings, seen from the air: its first picture holds masks, the
    grass is the second one. Show that; None when there is no such material."""
    blocks, out = fmdl_blocks(m), bytearray(m)
    n0, n1, _, _, start1, _ = struct.unpack_from('<6I', m, 0x20)
    text = next((start1 + o for b, o, _ in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1]) if b == 3), None)
    if text is None or not {4, 7, 8, 12} <= set(blocks):
        return None

    def name(i):
        size, off = struct.unpack_from('<HI', m, blocks[12][1] + 8 * i + 2)
        return m[text + off:text + off + size]
    for i in range(blocks[4][0]):
        shader, count, _, first = struct.unpack_from('<HBBH', m, blocks[4][1] + 16 * i + 4)
        if name(struct.unpack_from('<H', m, blocks[8][1] + 4 * shader + 2)[0]) == b'pes3DDF_Pitch2020':
            slots = {name(struct.unpack_from('<H', m, blocks[7][1] + 4 * k)[0]): blocks[7][1] + 4 * k + 2 for k in range(first, first + count)}
            if {b'Base_Tex_SRGB', b'Base_Tex_2_SRGB'} <= set(slots):
                out[slots[b'Base_Tex_SRGB']:slots[b'Base_Tex_SRGB'] + 2] = m[slots[b'Base_Tex_2_SRGB']:slots[b'Base_Tex_2_SRGB'] + 2]
    return bytes(out) if out != m else None


def fmdl_shaders(m):
    """Give materials that name their variant twice the game's (family, variant) pair. Returns the
    new model (None when nothing changed) and the names that have no known pair or that this game's
    own models never use."""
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
        elif name(a) and name(a).lower() == name(b).lower():
            if name(b) in SHADERS:
                materials.append((i, *map(index, SHADERS[name(b)])))
            else:
                unknown.add(name(b))
        elif name(b) and name(b) not in OWN_VARIANTS:
            unknown.add(name(b))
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


# LED advertising boards are lit by a brightness in the model. The one stadium whose boards both games
# have (st029) uses 10000 here and 85000 in later games, where their letters glow white on ours.
LED_LEVEL = 10000.0


def fmdl_leds(m):
    """Advertising boards no brighter than this game's own LED boards; None when nothing changed."""
    blocks, out = fmdl_blocks(m), bytearray(m)
    n0, n1, _, _, start1, _ = struct.unpack_from('<6I', m, 0x20)
    rows = {b: start1 + o for b, o, _ in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1])}
    if 0 not in rows or 3 not in rows or not {4, 7, 12} <= set(blocks):
        return None
    for i in range(blocks[4][0]):
        params, first = struct.unpack_from('<BxxH', m, blocks[4][1] + 16 * i + 7)
        for k in range(first, first + params):
            name, value = struct.unpack_from('<HH', m, blocks[7][1] + 4 * k)
            size, at = struct.unpack_from('<HI', m, blocks[12][1] + 8 * name + 2)
            if m[rows[3] + at:rows[3] + at + size] == b'SelfColorIntensity' \
                    and struct.unpack_from('<f', m, rows[0] + 16 * value)[0] > LED_LEVEL:
                struct.pack_into('<f', out, rows[0] + 16 * value, LED_LEVEL)
    return bytes(out) if out != m else None


# Snow lying on the ground in a later game's stadium, shown there in snow only. No stadium of this game has
# such a layer, so it would show it in every match.
SNOW = re.compile(r'_snow\.fmdl$', re.I)


def fmdl_groups(m):
    """The model with the mesh entries that name a group it does not have moved to its first one, or None.
    This game looks the group up without a check (guest 0x1a07e07): whatever lies behind the list is read."""
    blocks, out = fmdl_blocks(m), bytearray(m)
    groups, (count, at) = blocks.get(1, (0, 0))[0], blocks.get(2, (0, 0))
    for i in range(count if groups else 0):
        if struct.unpack_from('<H', m, at + 32 * i + 4)[0] >= groups:
            struct.pack_into('<H', out, at + 32 * i + 4, 0)
    return bytes(out) if out != m else None


def fit_models(other, tag, log=print, around=False):
    """Bring the stadium's models to the layout this game's own have; rewrite changed packages.
    `around`: the packages are surroundings, whose models are laid out like the stadium's."""
    for key in [k for k in other if k.lower().endswith('.fpk')]:
        main, changed, files = around or key.lower().endswith(f'/#win/{tag}.fpk'), [], []
        fixes = ((fmdl_no_bones, 'bone groups'), (fmdl_lod8, 'detail levels')) if main else ()
        if f'/ad/#win/ad_{tag}_' in key.lower():
            fixes = ((fmdl_leds, 'LED brightness'),)
        for path, data in fpk_read(other[key]):
            name, notes = path.rsplit('/', 1)[-1], []
            if name.lower().endswith('.fmdl') and data[:4] == b'FMDL':
                if SNOW.search(name) and not fmdl_empty(data):
                    data, notes = fmdl_invisible(data), ['snow hidden']
                for fix, label in ((fmdl_glow, 'self-lit materials'), (fmdl_far_pitch, 'distant pitch'), (fmdl_groups, 'mesh groups')):
                    new = fix(data)
                    if new:
                        data, notes = new, notes + [label]
                new, unknown = fmdl_shaders(data)
                if new:
                    data, notes = new, notes + ['shader names']
                if unknown:
                    log(f'{tag}: {name}: no known shader pair for {", ".join(sorted(unknown))}')
                for fix, label in fixes:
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
    ({file name: the stadium's own}), each copy behind the rows with the same other conditions. A row the
    game has for this number already goes: it plays the first that fits (its st004 has tunnel rows)."""
    used = {row[0] for row in rows if 0x100 in row[2] and any(f in swap for f in row[1])}
    others = lambda row: (row[0], [0x100 if x >> 8 == 1 else x for x in row[2]])
    out, waiting = [], None
    for i, row in enumerate(rows):
        out.append(row)
        if row[0] in used and 0x100 in row[2]:
            waiting = [row[0], [swap.get(f, f) for f in row[1]],
                       tuple(0x100 | number if x == 0x100 else x for x in row[2]), row[3], row[4]]
        if waiting and (i + 1 == len(rows) or others(rows[i + 1]) != others(row)):
            out = [r for r in out if 0x100 | number not in r[2] or others(r) != others(waiting)] + [waiting]
            waiting = None
    return out


def later_rows(table):
    """The (scene name, file names, conditions) rows of a later game's table_ent.bin: ten files and ten
    conditions each, the conditions here as this game writes them (type << 8 | value)."""
    _, strings, _, _, nb, _, _, _, at_s, _, _, at_b, _, at_p = struct.unpack_from('<14I', table)
    ends = struct.unpack_from(f'<{strings}I', table, at_s)
    text = [table[at_p + a:at_p + b] for a, b in zip((0,) + ends, ends)]
    b = struct.unpack_from(f'<{nb}H', table, at_b)
    n = b[1]
    total = (nb - 2 - 2 * n) // 10
    out = []
    for i in range(n):
        start, count = b[2 + 2 * i:4 + 2 * i]
        for k in range(start, min(start + count, total)):
            at = nb - 10 * (total - k)
            out.append((text[i], [f for f in text[n + 10 * k:n + 10 * k + 10] if f],
                        [(x & 255) << 8 | x >> 8 for x in b[at:at + 10] if x]))
    return out


def aerial_scenes(rows, number, swap):
    """The rows with stadium `number` opening on the aerial shot, and showing it again before kick-off when
    `swap` {file name: the stadium's own} has that camera: st002's rows for it whose surroundings `swap`
    has. They take the place of an opening it already had."""
    others = lambda row: (row[0], [0x100 if x >> 8 == 1 else x for x in row[2]])
    out = list(rows)
    for row in rows:
        if 0x102 in row[2] and any(AERIAL_CAMERA.fullmatch(f) or f in swap and AERIAL_AGAIN.fullmatch(f) for f in row[1]) and any(
                f in swap and f.startswith(b'ent_obj_stadiumbg_') for f in row[1]):
            new = [row[0], [swap.get(f, f) for f in row[1]],
                   tuple(0x100 | number if x == 0x102 else x for x in row[2]), row[3], row[4]]
            out.insert(next(i for i, r in enumerate(out) if r is row) + 1, new)
            out = [r for r in out if r is new or not (0x100 | number in r[2] and others(r) == others(new))]
    return out


AERIAL_CAMERA = re.compile(rb'ent_001_aerial_st002_cam_[dn][fr]\.fdc')
AERIAL_AGAIN = re.compile(rb'ent_020_st002_cam_aerial_[dn]f\.fdc')
# A pack without a table_ent.bin shows its surroundings in every opening by naming them in the scene for the
# people on the pitch: (that scene, its camera, this game's cameras for the same shot).
AROUND_IN_CROWD = (
    ('ent_001_view_st000_mob.fdc', 'ent_001_view_st000_cam1.fdc', 'ent_001_aerial_st002_cam_{}.fdc'),
    ('ent_020_order01_st000_mob.fdc', 'ent_020_st000_cam.fdc', 'ent_020_st002_cam_aerial_{}.fdc'),
)
AROUND_PACKAGE = re.compile(rb'/fixdemoobj/st\d{3}_bg/')
AROUND_LIMIT = 24_000_000       # bytes of meshes; the largest surroundings of this game are 21.6 MB
AROUND_DIR = 'common/demo/fixdemoobj/'
ITEM_PATH = 36          # of the package in a scene's track of type 5


def own_around(files, folder, name, tag, archive, log=print, later=None):
    """The surroundings package `folder`/`name` of a pack (st004_bg/st004_bg_all) as one of stNNN_bg:
    (its new name, {path: bytes}), or None when the pack has no such package or an empty one."""
    have = {k.lower(): d for k, d in files.items() if k.lower().startswith(AROUND_DIR)}
    parts = [have.get(f'{AROUND_DIR}{folder}/{WIN}/{name}{end}'.lower(), b'') for end in ('.fpk', '.fpkd')]
    if not all(d[:6] == b'foxfpk' for d in parts) or not any(n.lower().endswith('.fmdl') and d for n, d in fpk_read(parts[0])):
        return None
    # the folder a pack's files name is often another than the one they are in
    inner = {folder} | {m.decode() for d in parts for m in re.findall(rb'/fixdemoobj/(st\d{3}_bg)/', d)}
    root, other = f'{AROUND_DIR}{tag}_bg/', {}

    def own(text):
        return re.sub('|'.join(sorted(inner)), f'{tag}_bg', text)
    textures = {}
    loose = {k.rsplit('/', 1)[1]: d for k, d in have.items() if k.startswith(f'{AROUND_DIR}{folder}/') and k.endswith('.ftex')}
    of_stadium = {k.rsplit('/', 1)[1].lower() for k in files if k.startswith(f'Asset/model/bg/{tag}/') and k.lower().endswith('.ftex')}
    moved, lost, kept, renamed, shared = set(), set(), set(), set(), {}
    pack = {k.lower(): d for k, d in files.items() if k.startswith('Asset/model/bg/common/') and k.lower().endswith('.ftex')}
    for _, model in fpk_read(parts[0]):
        for path, file, *_ in (fmdl_textures(model) if model[:4] == b'FMDL' else ()):
            stem = file.rsplit('.', 1)[0]
            low = f'{stem}.ftex'.lower()
            there = re.fullmatch(r'/Assets/pes16/model/bg/(st\d{3})/.*', path)
            if there and low in of_stadium:         # in the stadium's own archive, under an older id
                moved.add(there[1])
                kept.add(file)
                continue
            if path.startswith(SHARED):             # this game's shared folder lacks some of the later games' pictures
                at = f'asset/{path[len("/Assets/pes16/"):]}#windx11/{stem}.ftex'.lower()
                shared.setdefault(path, {})[stem] = pack.get(at) or later and later.find(at)
            if f'/{AROUND_DIR[7:]}' not in path:
                kept.add(file)
                continue
            renamed.add(file)
            at = f'{path.replace("/Assets/pes16/", "common/")}#windx11/{stem}.ftex'
            d = have.get(at.lower()) or loose.get(low) or later and later.find(at) or at.lower() in archive.files and archive.read(at.lower())
            if not d:
                lost.add(stem)
                continue
            new = normalise(d)
            textures[own(at)] = new if ONE_MIP.search(low) else add_mips(new)
    shared = {path: found for path, found in shared.items() if all(found.values())}
    home = f'sourceimages/{SHARED.split("/")[-2]}'
    for path, found in shared.items():
        for stem, d in found.items():
            if ftex_info(d)[0] in FTEX_DATA:
                continue
            new = normalise(d)
            textures[f'{root}{home}/{path[len(SHARED):]}#windx11/{stem}.ftex'] = new if ONE_MIP.search(f'{stem}.ftex'.lower()) else add_mips(new)
    if shared:
        place = lambda path: f'/Assets/pes16/{root[len("common/"):]}{home}/{path[len(SHARED):]}' if path in shared else path
        parts[0] = fpk_write(parts[0], [(n, fmdl_folders(d, place) if d[:4] == b'FMDL' else d) for n, d in fpk_read(parts[0])])
    for end, d in zip(('.fpk', '.fpkd'), parts):
        for old in sorted(inner - {f'{tag}_bg'}):
            d = rename(d, old, f'{tag}_bg')
        for old in sorted(moved - {tag}):
            d = rename(d, f'/model/bg/{old}/', f'/model/bg/{tag}/')
        for file in sorted(kept - renamed):               # pictures outside the folder have not changed their names
            if own(file) != file:
                d = rename(d, own(file), file)
        other[f'{root}{WIN}/{own(name)}{end}'] = d
    drop_enlighten(other, tag, log)
    older_scenes(other, tag, log)
    key = f'{root}{WIN}/{own(name)}.fpk'
    models = fpk_read(other[key])
    new = thin_models([d for _, d in models], AROUND_LIMIT)
    if any(new):
        before = len(other[key])
        other[key] = fpk_write(other[key], [(n, d or old) for (n, old), d in zip(models, new)])
        log(f'{tag}: surroundings {own(name)}: what looks smallest from the stadium left out, {before / 1e6:.0f} to {len(other[key]) / 1e6:.0f} MB')
    fit_models(other, tag, log, around=True)
    fill_missing_models(other, tag, log, AROUND_DIR + '{}_bg/')
    if lost:
        log(f'{tag}: textures of the surroundings not found: {", ".join(sorted(lost))}')
    return own(name), {**other, **textures}


def surrounds(d):
    """Whether a scene file puts a package of surroundings in place."""
    return AROUND_PACKAGE.search(bundle_read(d)[0][1]) is not None


def own_aerial(files, tag, archive, stock, log=print, later=None):
    """The aerial opening a pack brings: cameras, what lies around the stadium, and a table_ent.bin
    that plays them. ({path: bytes}, {name of st002's scene file: own name}); both empty without one.
    The light stays st002's own."""
    have = {k.lower(): d for k, d in files.items()}
    out, swap, packages = {}, {}, {}
    table = have.get(TABLE)
    played = {f for _, names, conditions in later_rows(table) if any(x >> 8 == 1 and x & 255 not in (0, 2) for x in conditions)
              for f in names} if table else set()

    def package(path):
        """The path (.xml) to name for a package a scene names, or None when there is none."""
        folder, name = path.rsplit('.', 1)[0].split('/')[-2:]
        if (folder, name) not in packages:
            got = own_around(files, folder, name, tag, archive, log, later)
            if got:
                out.update(got[1])
            near = [f for f in (folder, 'st002_bg') if f'{AROUND_DIR}{f}/#win/{name}.fpk'.lower() in archive.files]
            packages[folder, name] = (got and (f'{tag}_bg', got[0])) or (near and (near[0], name)) or None
            if not packages[folder, name]:
                log(f'{tag}: aerial: {folder}/{name} left out: no such package')
        at = packages[folder, name]
        return at and f'cpk_dat/{AROUND_DIR}{at[0]}/{at[1]}.xml'

    def scene(name, older, keep, own=None):
        (_, first), *rest = bundle_read(older)
        tracks = [t for t in map(keep, scene_read(first)) if t]
        own = own or name.replace('st002', tag)
        out[SCENE_DIR + own] = bundle_write([(f'cpk_dat/{SCENE_DIR}{own}', scene_write(tracks)), *rest])
        swap[name.encode()] = own.encode()
        return tracks

    def around(track):
        kind, d = track
        path = d[ITEM_PATH:ITEM_PATH + 128].split(b'\0')[0].decode('latin1')
        new = kind == 5 and path and package(path)
        return new and (kind, d[:ITEM_PATH] + new.encode().ljust(128, b'\0') + d[ITEM_PATH + 128:])

    for weather in ('df', 'dr', 'nf'):
        name = f'ent_obj_stadiumbg_st002_{weather}.fdc'
        d = have.get(SCENE_DIR + name)
        if not d or name.encode() not in played:
            continue
        if not scene(name, scene_older(d, stock)[0], around):
            del out[SCENE_DIR + name.replace('st002', tag)], swap[name.encode()]
    if not table:
        light = lambda t: t if t[0] != 1 else None
        for crowd, camera, shot in AROUND_IN_CROWD:
            d, cam = have.get(SCENE_DIR + crowd), have.get(SCENE_DIR + camera)
            if not d or not cam or not surrounds(d):
                continue
            own_scene = f'ent_obj_stadiumbg_{tag}.fdc'
            if SCENE_DIR + own_scene not in out and not scene(crowd, scene_older(d, stock)[0], around, own_scene):
                return {}, {}
            swap.update({f'ent_obj_stadiumbg_st002_{w}.fdc'.encode(): own_scene.encode() for w in ('df', 'dr', 'nf')})
            own_camera = shot.format('nf').replace('st002', tag)
            scene(camera, scene_older(cam, stock, later and later.find)[0], light, own_camera)
            swap.update({shot.format(w).encode(): own_camera.encode() for w in ('df', 'nf')})
            for name in (crowd, camera):
                swap.pop(name.encode(), None)
        return (out, swap) if any(at and at[0] == f'{tag}_bg' for at in packages.values()) else ({}, {})
    if not any(at and at[0] == f'{tag}_bg' for at in packages.values()):
        return {}, {}
    for weather in ('df', 'nf'):
        name = f'ent_001_aerial_st002_cam_{weather}.fdc'
        d = have.get(SCENE_DIR + name) or later and later.find(SCENE_DIR + name)
        if d:
            # a camera file's own light goes: as in this game, the row names one
            scene(name, scene_older(d, stock, later and later.find)[0], lambda t: t if t[0] != 1 else None)
    return out, swap


def stock_case(path):
    """An archive's path in the spelling packs use."""
    return re.sub('^asset/', 'Asset/', path.lower()).replace('/#win/', f'/{WIN}/')


def base_tag(pack, later):
    """stNNN of the later game's own stadium that a folder without a model only adds to (Football Life's
    stadiums/common), or None: as its stadium lists have it, else by the folder's thumbnail."""
    pack = Path(pack)
    for table in sorted((Path(later) / 'SiderAddons/content/stadiums').glob('*map_*.txt')):
        for line in table.read_text(encoding='utf-8', errors='replace').splitlines():
            row = [x.strip() for x in line.split('#')[0].split(',')]
            if len(row) > 3 and row[1].isdigit() and row[3].replace('\\', '/').lower() == f'common/{pack.name}'.lower():
                return f'st{int(row[1]):03d}'
    tags = {m[1] for f in pack.glob('common/render/thumbnail/stadium/*') if (m := re.match(r'(st\d{3})\.', f.name.lower()))}
    return tags.pop() if len(tags) == 1 else None


class LaterGame:
    """The game a pack was made for (Football Life, PES 2021): supplies the shared files packs rely on."""
    def __init__(self, folder):
        self.folder = Path(folder)
        self.archives = [Archive(p) for p in sorted((self.folder / 'Data').glob('*.cpk'))
                         if p.name.startswith(('dt12', 'dt30'))]

    def stadium(self, tag):
        """{path: bytes} of the game's own stadium `tag`: its archive and the loose files that name it."""
        key, out = f'asset/model/bg/{tag}.cpk', {}
        own = re.compile(rf'(asset/model/bg/common/ad/#win/ad_{tag}_|common/bg/model/bg/|common/render/).*')
        ads = 'asset/model/bg/common/ad/sourceimages/'
        for a in self.archives + [Archive(p) for p in sorted((self.folder / 'Data').glob('dt19*.cpk'))]:
            for k in sorted(a.files):
                if tag in k and own.match(k) or k.startswith(ads):
                    out.setdefault(stock_case(k), a.read(k))
            if key in a.files and not any(k.startswith(f'Asset/model/bg/{tag}/') for k in out):
                with tempfile.TemporaryDirectory() as tmp:
                    p = Path(tmp) / f'{tag}.cpk'
                    p.write_bytes(a.read(key))
                    inner = Archive(p)
                    out.update({stock_case(k): inner.read(k) for k in inner.files})
        if f'Asset/model/bg/{tag}/{WIN}/{tag}.fpk' not in out:
            raise ValueError(f'the later game has no stadium {tag}')
        return out

    def find(self, path):
        """The file at `path`, or None."""
        return next((a.read(path.lower()) for a in self.archives if path.lower() in a.files), None)


def addon_shared(pack):
    """{path: bytes} of the shared pictures in a pack's add-ons for every match (AddOn/<name>/Global);
    they replace the pack's own, which may be a plain pink placeholder."""
    return {f.relative_to(root).as_posix(): f.read_bytes() for root in sorted(Path(pack).glob('[Aa]dd[Oo]n/*/Global'))
            for f in sorted((root / 'Asset/model/bg/common').rglob('*.ftex'))}


def addon_tunnel(pack):
    """{path: bytes} of a tunnel kept in an add-on folder (AddOn/<name>/Global, what the later game's
    stadium server lays over the pack in every match): its packages, textures and walk-out scenes."""
    out = {}
    for root in sorted(Path(pack).glob('[Aa]dd[Oo]n/*/Global')):
        here = {f.relative_to(root).as_posix(): f for f in sorted(root.rglob('*')) if f.is_file()}
        if any(k.startswith(f'{PASSAGE_DIR}passage_0') and k.lower().endswith('.fpk') for k in here):
            out.update({k: f.read_bytes() for k, f in here.items()
                        if k.startswith(PASSAGE_DIR) or re.fullmatch(SCENE_DIR + r'ent_007_passage0\d_\w+\.fdc', k)})
    return out


def tunnel_scenes(scenes, find=None):
    """The scenes of the pack's tunnels 01 to 03. Those that put a tunnel in place are left out: the
    stadium's own does that. A camera the pack leaves to its game comes from there (`find`), else from
    another of the pack's tunnels."""
    walk = {n: d for n, d in scenes.items() if re.fullmatch(r'ent_007_passage0[123]_\w+\.fdc', n)
            and b'/fixdemoobj/passage/' not in bundle_read(d)[0][1]}
    cameras = [walk[k] for k in sorted(walk) if k.endswith('_cmn_cam.fdc')]
    for name in sorted({f'{k[:17]}_cmn_cam.fdc' for k in walk} - set(walk)):
        d = (find and find(SCENE_DIR + name)) or next(iter(cameras), None)
        if d:
            walk[name] = d
    return walk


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

    aerial = {n for n, d in scenes.items() if surrounds(d)}       # shown by own_aerial or not at all
    aerial |= {camera for crowd, camera, _ in AROUND_IN_CROWD if crowd in aerial}
    for name in sorted(n for n in scenes if '_st000_' in n and n not in aerial):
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
        walk = tunnel_scenes(scenes, find)
        try:        # all of the tunnel's scenes or none: a camera without its tunnel shows nothing
            for name in sorted(walk):
                m = re.fullmatch(r'ent_007_passage0([123])(_\w+\.fdc)', name)
                if m:
                    convert(name, walk[name], f'ent_007_{tag}p{m[1]}{m[2]}', settings)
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
    try:
        shot, shot_swap = own_aerial(files, tag, archive, stock, log, later)
    except ValueError as e:
        log(f'{tag}: aerial opening left out: {e}')
        shot, shot_swap = {}, {}
    out.update(shot)
    if not swap and not shot_swap:
        return {}
    names, rows, rest = scene_rows(archive.read(TABLE))
    new = aerial_scenes(stadium_scenes(rows, int(tag[2:]), swap), int(tag[2:]), shot_swap)
    used = {f.decode() for row in new for f in row[1]}
    out = {k: d for k, d in out.items() if not k.startswith(SCENE_DIR) or k.rsplit('/', 1)[1] in used}
    for d in [d for k, d in out.items() if k.startswith(SCENE_DIR)]:
        out.update(separate_files(d, archive.files))
    out[TABLE] = scene_table(names, new, rest)
    log(f'{tag}: own walk-out: {sum(k.startswith(SCENE_DIR) for k in out)} scene files, {len(new) - len(rows)} rows in table_ent.bin'
        f'{", own tunnel" if tunnel else ""}{", aerial opening" if shot_swap else ""}')
    return out


def fmdl_folders(m, new):
    """The model with each of its texture folders called new(folder), of any length."""
    start1, size1 = struct.unpack_from('<2I', m, 0x30)
    data = bytearray(m[:start1 + size1])
    row = 0x40 + 8 * struct.unpack_from('<I', data, 0x20)[0] + 12 * (struct.unpack_from('<I', data, 0x24)[0] - 1)
    kind, off, size = struct.unpack_from('<3I', data, row)
    if kind != 3 or off + size != size1:            # the strings must be last, so that they can grow
        return m
    for record, folder in {r: f for f, _, r, _ in fmdl_textures(m) if new(f) != f}.items():
        text = new(folder).encode()
        struct.pack_into('<HI', data, record + 2, len(text), len(data) - start1 - off)
        data += text + b'\0'
    struct.pack_into('<I', data, row + 8, len(data) - start1 - off)
    struct.pack_into('<I', data, 0x34, len(data) - start1)
    return bytes(data)


def rename_folder(d, old, new):
    """A tunnel's package with the folder `old` called `new` in the names of its files, its scenes'
    strings and its models' texture folders. Unlike `rename`, the two may differ in length."""
    if len(old) == len(new):
        return rename(d, old, new)
    o, n, files = f'/passage/{old}/'.encode(), f'/passage/{new}/'.encode(), []
    for path, data in fpk_read(d):
        if data[:4] == b'\xf2box':
            at, table, swap = struct.unpack_from('<I', data, 12)[0], b'', {}
            for end, h, text in fox2_strings(data):
                renamed = text.replace(o, n)
                swap[h] = strcode(renamed) if strcode(text) == h else h
                table += struct.pack('<QI', swap[h], len(renamed)) + renamed
                rest = end + 12 + len(text)
            body = bytearray(data[:at])
            for i in range(0, at - 7, 8) if table else ():
                h, = struct.unpack_from('<Q', body, i)
                if swap.get(h, h) != h:
                    struct.pack_into('<Q', body, i, swap[h])
            data = bytes(body) + table + data[rest:] if table else data
        elif data[:4] == b'FMDL':
            data = fmdl_folders(data, lambda folder: folder.replace(o.decode(), n.decode()))
        files.append((path.replace(o.decode(), n.decode()), data))
    return fpk_write(d, files)


def own_tunnel(files, folder, tag, archive, log=print, later=None):
    """The tunnel in `folder` as passage_stNNN, converted like the stadium's other packages."""
    parts = {k.rsplit('/', 1)[1]: d for k, d in files.items() if k.startswith(folder) and k.lower().endswith(('.fpk', '.fpkd'))}
    # its own folders by name; a tunnel may be put together from several. `common` is the game's.
    found = sorted({m.decode() for d in parts.values() for m in re.findall(rb'/fixdemoobj/passage/(\w+)/', d)} - {'common'})
    if not any(n.lower().endswith('.fpk') and not n.startswith('light_config') for n in parts) or not found:
        log(f'{tag}: tunnel left out: no model')
        return {}
    want = f'passage_{tag}'
    root = f'{PASSAGE_DIR}{want}/'
    other, textures = {}, {}
    for name, d in parts.items():
        own = name if name.startswith('light_config') else want + name[name.rindex('.'):]
        for inner in found:
            d = rename_folder(d, inner, want)
        other[f'{root}{WIN}/{own}'] = d
    drop_enlighten(other, tag, log)
    older_scenes(other, tag, log)
    fit_models(other, tag, log)
    for k, d in files.items():
        inner, _, sub = k[len(PASSAGE_DIR):].partition('/')
        if k.lower().startswith(PASSAGE_DIR) and inner.lower() in found and sub.lower().endswith('.ftex'):
            textures[sub] = add_mips(normalise(d))
    # textures the pack leaves to its game's own tunnel of the same name
    have = {k.rsplit('/', 1)[1].lower() for k in textures}
    named = {m.decode() for k, d in other.items() if k.endswith('.fpk') or k.endswith('.fpkd')
             for m in re.findall(rb'([A-Za-z0-9_\-]+)\.(?:tga|dds|psd|png|ftex)', d)}
    lost = []
    for name in sorted(n for n in named if f'{n}.ftex'.lower() not in have):
        sub = f'sourceimages/tga/#windx11/{name}.ftex'
        d = later and next(filter(None, (later.find(f'{PASSAGE_DIR}{inner}/{sub}') for inner in found)), None)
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


def build(pack, out, budget=BUDGET, log=print, game=None, replace=REPLACE, stadium_id=None, later=None, lights=False, as_is=False):
    """Copy the stadium's own folder, the thumbnail, collision and ad files naming it; leave out
    textures no model or scene names; shrink textures until the stadium fits `budget`."""
    pack, out = Path(pack), Path(out)
    base = later and not any(pack.glob('Asset/model/bg/st*/#Win')) and base_tag(pack, later)
    tag, later = base or stadium_tag(pack), later and LaterGame(later)
    first_tag = tag
    files = later.stadium(tag) if base else {}
    if base:
        log(f'{tag}: stadium from the later game itself, with the files of {pack.name}')
    files |= {f.relative_to(pack).as_posix(): f.read_bytes() for f in sorted(pack.rglob('*'))
             if f.is_file() and f.relative_to(pack).parts[0].lower() != 'addon'}
    if stadium_id and f'st{stadium_id:03d}' != tag:
        files = change_id(files, tag, f'st{stadium_id:03d}')
        log(f'{tag}: id changed to st{stadium_id:03d}')
        tag = f'st{stadium_id:03d}'
    for k in [k for k in files if k.lower().startswith(f'asset/model/bg/{tag}/#win/pitch_')]:     # a second one, Wembley
        del files[k]
    place_banners(files, tag, log)
    borrowed = own_paths(files, tag, log) if game else []
    later_light = re.compile(r'/light_st\d+_a[fr]\.fpkd?$')
    names = b''.join(d.lower() for k, d in files.items() if k.lower().endswith(('.fpk', '.fpkd')) and not later_light.search(k))
    texts = b'\n'.join(sorted(set(re.findall(rb'[ -~]{4,}', names))))    # the readable parts: far less to search
    named = lambda n: n in (texts if re.fullmatch(rb'[ -~]{4,}', n) else names)
    textures, other, dropped, mipped = {}, {}, 0, 0
    for rel, d in files.items():
        if not rel.startswith(f'Asset/model/bg/{tag}/') or later_light.search(rel):
            continue
        if rel.lower().endswith('.ftex'):
            if not named(rel.rsplit('/', 1)[1][:-5].lower().encode()):
                dropped += 1
                continue
            if ftex_info(d)[0] in FTEX_DATA:
                continue
            textures[rel] = d
        else:
            other[rel] = d
    kept = {rel for rel, d in textures.items() if as_is and plays_as_is(d)}
    if as_is:
        log(f'{tag}: {len(kept)} textures left as they are, {len(textures) - len(kept)} rewritten')
    changed = [rel for rel in textures if rel not in kept]
    for rel, d in zip(changed, normalise_all([textures[rel] for rel in changed])):
        textures[rel] = d
        if not ONE_MIP.search(rel.rsplit('/', 1)[1].lower()):
            new = add_mips(d)
            mipped += new is not d
            textures[rel] = new
    if game:
        with tempfile.TemporaryDirectory() as tmp:
            grass = pack_grass(other, tag) if 'pitch' in replace else []
            pitch = PITCH_DONOR if grass else pitch_donor(other, tag)
            fill_from_game(other, textures, tag, donor_archive(game, tmp), tuple(p for p in replace if p != 'pitch'), log, borrowed)
            if 'pitch' in replace:
                fill_from_game(other, textures, tag, donor_archive(game, tmp, pitch), ('pitch',), log, source=pitch, fill=())
            if grass:
                shape_pitch(other, tag, grass, log)
            if lights:
                from fl_light import own_lights     # it needs this module
                own_lights(other, files, tag, log)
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
        other.update({f'@{DEMO_ARCHIVE}/{k}': d for k, d in own_entrance({**files, **addon_shared(pack), **addon_tunnel(pack)}, tag, game, log, later).items()})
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
                   help="also replace this part folder with st001's, e.g. audi (crowd); the pitch always has this game's grass, in the pack's shape")
    p.add_argument('--game', type=Path, help="this game's folder (holds dt30_g4.cpk): fills light and ad parts from st001")
    p.add_argument('--id', type=int, help='stadium id to give it (1 to 255), when its own (often 9) is taken')
    p.add_argument('--later-game', type=Path, help='folder of the game the pack was made for (Football Life, PES 2021): '
                   'supplies the tunnel textures and animations the pack expects from it')
    p.add_argument('--own-lights', action='store_true', help="use the pack's lamps and sun (seen in a match: Camp Nou)")
    p.add_argument('--own-textures', action='store_true', help='leave the textures as they are (needs a loader with P-006; '
                   'raise --budget-mb with it, or large ones lose their top mip)')
    a = p.parse_args(argv)
    build(a.pack, a.out, int(a.budget_mb * 1e6), game=a.game, replace=REPLACE + tuple(a.from_game), stadium_id=a.id, later=a.later_game, lights=a.own_lights, as_is=a.own_textures)


if __name__ == '__main__':
    sys.exit(main())
