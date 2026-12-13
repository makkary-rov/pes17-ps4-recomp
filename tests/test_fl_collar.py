"""Football Life's extra collars on this game's layout (scripts/fl_collar.py), with made-up models."""
import math
import struct
import tempfile
import unittest
from pathlib import Path

import paths  # noqa: F401  (puts scripts/ on sys.path)
import fl_collar as c
import fl_kits as k
from test_fl_kits import FakeArchive

NECK, OUTER = (.5, .5), (.4, .94)       # places on the kit texture: inside of the neck, outer collar
MODEL, MASK = k.MODEL_DIR + '/collar_%03d.fmdl', c.MASK_DIR + '/collar_%03d_alp.ftex'


def collar(number, meshes, bones, later=False, creases=.07, at=0.0):
    """meshes: [(shader, [(u, v) of each triangle])], one bone per mesh vertex."""
    tail = ['uni_collar', 'pes_3ddf_collar', 'uni_shirts', 'pes_3ddf_shirt_nb', 'Param', '/pictures/', 'a.tga',
            'pes3DDF_Collar_LNM', 'pes3DDF_Shirt_NB_LNM', 'pes3DDF_Collar_NC', 'pes3DDF_Shirt_NB_NC', 'pes3DDF_Other']
    names = ['', *bones, f'MESH_collar_{number}', *tail]
    m = object.__new__(c.Model)
    m.head = b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0x177FFF, 15)
    meshes = [*meshes[:-1], (meshes[-1][0], [*meshes[-1][1], *ring(4, .1, 1.3, (0, 1.35, 0))])]        # the shirt's opening
    n, name = len(meshes), names.index
    rows = {b: b'' for b in (3, 4, 8, 9, 10, 11, 17)}
    parts = [b'', b'', b'']
    elements = [(0, 1, 0), (2, 6, 0), (14, 6, 8)] + ([(3, 8, 16)] if later else [])
    end = 20 if later else 16
    elements += [(1, 8, end), (7, 9, end + 4), (8, 7, end + 8), (9, 7, end + 12)]
    for i, (shader, places) in enumerate(meshes):
        count = 3 * len(places)
        rows[3] += struct.pack('<I5H2xIIQ16x', 32 * later, i, 0, i, count, 0, len(parts[2]) // 2, count, 0)
        rows[4] += struct.pack('<2H2H2BHI', name('uni_collar'), 0, i, 0, 0, 1, 0, 0)
        rows[8] += struct.pack('<2H', name('pes_3ddf_collar'), name(shader))
        rows[9] += struct.pack('<2B3H', 4 if later else 3, len(elements), 2, len(rows[10]) // 8, len(rows[11]) // 4)
        inside = (1, 2, 1, 4) if later else (1, 2, 4)
        for j, many in enumerate(inside):
            rows[10] += struct.pack('<4BI', j > 0, many, end + 16 if j else 12, j, len(parts[j > 0]))
        rows[11] += b''.join(struct.pack('<4B', u, t, o, 0) for u, t, o in elements)
        rows[17] += struct.pack('<2I', 0, count) * 8
        place = other = b''
        for t, (u, v, *points) in enumerate(places):
            for corner in range(3):
                place += struct.pack('<3f', *(points[corner] if points else (at + .01 * corner, 1.5 + .01 * t, v)))
                other += struct.pack('<8e', 1, 0, 0, 1, 0, 1, 0, 1) + (b'\x40\x40\x40\xff' if later else b'')
                other += struct.pack('<8B4e', 255, 0, 0, 0, len(bones) - 1, 0, 0, 0, u, v, u, creases)
        for j, data in enumerate((place, other, struct.pack(f'<{count}H', *range(count)))):
            parts[j] += data + bytes(-len(data) % 16)
    count = len(bones)
    m.blocks = {
        0: (count, b''.join(struct.pack('<HhHH40x', name(b), -1, i, 1) for i, b in enumerate(bones))),
        1: (1, struct.pack('<2Hi', name(f'MESH_collar_{number}'), 0, -1)), 2: (1, struct.pack('<4xHH24x', 0, n)),
        3: (n, rows[3]), 4: (n, rows[4]), 5: (1, struct.pack('<2H', 4, count) + struct.pack('<32H', *range(count), *[0] * (32 - count))),
        6: (1, struct.pack('<2H', name('a.tga'), name('/pictures/'))), 7: (1, struct.pack('<2H', name('Param'), 0)), 8: (n, rows[8]),
        9: (n, rows[9]), 10: (len(rows[10]) // 8, rows[10]), 11: (len(rows[11]) // 4, rows[11]), 12: (0, b''),
        13: (count, bytes(range(32)) * count),
        14: (3, b''.join(struct.pack('<4I', j == 2, len(b), sum(map(len, parts[:j])), 0) for j, b in enumerate(parts))),
        16: (1, bytes(16)), 17: (8 * n, rows[17]), 18: (1, bytes(8)), 20: (1, bytes([number]) * 128)}
    m.data = {0: bytes(16), 1: b''.join(struct.pack('<16f', *[i] * 16) for i in range(count)), 2: b''.join(parts), 3: b''}
    m.names = names
    return m.pack()


def stock(number=116, creases=.07, at=0.0):
    return collar(number, [('pes3DDF_Collar_LNM', [OUTER]), ('pes3DDF_Shirt_NB_LNM', [NECK])], ['sk_chest', 'sk_neck'], creases=creases, at=at)


def later(number=129, meshes=(('pes3DDF_Collar_NC', [OUTER, NECK, OUTER]),), at=0.0):
    return collar(number, meshes, ['sk_belly', 'sk_chest', 'sk_neck'], later=True, at=at)


def ring(count, radius, height=1.5, middle=(0, 1.55, 0)):
    """A cone open at the bottom, its edge a circle of `count` points."""
    p = [(radius * math.cos(2 * math.pi * i / count), height, radius * math.sin(2 * math.pi * i / count)) for i in range(count)]
    return [(*NECK, p[i], p[(i + 1) % count], middle) for i in range(count)]


def mask(alpha, chunks=1):
    """8x8 DXT5 whose blocks hold the two alpha values."""
    data = (bytes(alpha) + bytes(14)) * 4
    return (struct.pack('<4sf4H', b'FTEX', 2.04, 4, 8, 8, 1) + bytes([1, 2, 0x11, 1])).ljust(0x40, b'\0') + \
        struct.pack('<3I2BH', 0x50, 64, 72, 0, 0, 1) + struct.pack('<2HI', 64, 0, 8 | 0x80000000) + data


class Collar(unittest.TestCase):
    def test_this_games_layout(self):
        m = c.Model(c.collar_model(later(), stock()))
        self.assertEqual([s for s, _, _ in m.meshes()], ['pes3DDF_Collar_LNM', 'pes3DDF_Shirt_NB_LNM'])
        self.assertEqual([len(t) for _, _, t in m.meshes()], [2, 1 + 4])       # the neck's inside is the shirt's
        self.assertEqual({r[2] for r in m.rows(10, '<4BI')}, {12, 32})          # without the vertex colour
        self.assertEqual([r[0] for r in m.rows(3, '<I44x')], [0, 0])
        self.assertFalse([n for n in m.names if n.endswith('_NC')][2:])

    def test_shape_and_bones_stay(self):
        source, m = c.Model(later()), c.Model(c.collar_model(later(), stock()))
        self.assertEqual([m.names[r[0]] for r in m.rows(0, '<H46x')], ['sk_belly', 'sk_chest', 'sk_neck'])
        self.assertEqual([m.names[r[0]] for r in m.rows(1, '<H6x')], ['MESH_collar_129'])
        self.assertEqual((m.data[1], m.blocks[13], m.blocks[20]), (source.data[1], source.blocks[13], source.blocks[20]))

        def points(model):
            return sorted((f[c.POSITION][i], f[c.BONES][i], f[c.UV][i]) for _, f, t in model.meshes() for x in t for i in x)
        self.assertEqual(points(m), points(source))

    def test_creases(self):
        for smooth, want in ((True, .07), (False, .195)):
            (_, outer, _), (_, inner, _) = c.Model(c.collar_model(later(), stock(), smooth)).meshes()
            u, v = struct.unpack('<2e', outer[c.CREASES][0])
            self.assertAlmostEqual(u, .25, 2)
            self.assertAlmostEqual(v, want, 2)
            self.assertAlmostEqual(struct.unpack('<2e', inner[c.CREASES][0])[1], .29, 2)

    def test_collar_made_of_shirt_parts_only(self):
        """The polo collars 117, 121 and 134: this game still gets its two parts."""
        meshes = (('pes3DDF_Collar_NC', [NECK]), ('pes3DDF_Shirt_NB_NC', [OUTER, OUTER]))
        m = c.Model(c.collar_model(later(117, meshes), stock()))
        (_, found, triangles), (_, _, shirt) = m.meshes()
        self.assertEqual((len(found[c.POSITION]), triangles, len(shirt)), (1, [(0, 0, 0)], 3 + 4))

    def test_ends_where_the_shirt_begins(self):
        """Black slits beside the neck: the later game's shirt has another opening, 5 mm away."""
        old = collar(116, [('pes3DDF_Collar_LNM', [OUTER]), ('pes3DDF_Shirt_NB_LNM', ring(24, .1))], ['sk_chest', 'sk_neck'])
        new = later(meshes=(('pes3DDF_Collar_NC', [OUTER, *ring(26, .105, 1.503)]),))
        m, stock_model = c.Model(c.collar_model(new, old)), c.Model(old)
        edge, = [e for e in c.open_edges(m.meshes()) if len(e) > 4]
        wanted, = [e for e in c.open_edges(stock_model.meshes()) if len(e) > 4]
        self.assertEqual({frozenset(x) for x in zip(edge, edge[1:] + edge[:1])}, {frozenset(x) for x in zip(wanted, wanted[1:] + wanted[:1])})
        _, found, _ = m.meshes()[1]
        bones = {found[c.BONES][i][0] for i, p in enumerate(found[c.POSITION]) if c._place(p) in wanted}
        self.assertEqual([m.names[m.rows(0, '<H46x')[b][0]] for b in bones], ['sk_neck'])       # 1 there, 2 here
        self.assertIn((0, 7750, 0), {c._place(p) for p in found[c.POSITION]})                 # far from the edge: stays

    def test_edges_are_matched_in_order(self):
        wanted = [(0, 0, 0), (10, 0, 0), (10, 10, 0), (0, 10, 0)]
        edge = [(1, 9, 0), (9, 9, 0), (9, 5, 0), (9, 1, 0), (1, 1, 0)]          # the other way round, one more
        to = c.match_edges(edge, wanted)
        self.assertEqual([to[p] for p in (edge[0], edge[1], edge[3], edge[4])], [3, 2, 1, 0])
        with self.assertRaisesRegex(ValueError, 'fewer points'):
            c.match_edges(edge[:3], wanted)

    def test_unknown_parts_are_refused(self):
        with self.assertRaisesRegex(ValueError, 'Other is not known'):
            c.collar_model(later(meshes=(('pes3DDF_Other', [OUTER]),)), stock())
        with self.assertRaisesRegex(ValueError, 'template'):
            c.collar_model(later(), later())

    def test_mask_is_as_strong_as_this_games(self):
        d = c.collar_mask(mask((72, 10)))
        self.assertEqual(k.mip_bytes(d, 0)[:2], bytes((184, 26)))
        self.assertEqual(struct.unpack_from('<2H', d, 0x50)[1], 64)             # sizes are written out

    def test_only_the_missing_collars_are_made(self):
        fl = k.Store([FakeArchive('dt35', {MODEL % 116: later(116), MODEL % 129: later(129, at=.5), MODEL % 130: later(130), MASK % 129: mask((72, 10))})], later=True)
        game = k.Store([FakeArchive('dt02', {MODEL % 1: stock(1, .07, .5), MODEL % 116: stock(116, .19), MASK % 116: mask((189, 9))})], later=False)
        files = c.extra_collars(fl, game, {129, 130}, lambda s: None)
        self.assertEqual(sorted(files), sorted([MODEL % 129, MODEL % 130, MASK % 129, MASK % 130]))
        bands = [struct.unpack('<2e', c.Model(files[MODEL % n]).meshes()[0][1][c.CREASES][0])[1] for n in (129, 130)]
        self.assertAlmostEqual(bands[0], .07, 2)                                # like the closest one, 1
        self.assertAlmostEqual(bands[1], .195, 2)                               # like 116
        self.assertEqual(k.mip_bytes(files[MASK % 130], 0)[:2], bytes(2))       # none there: nothing is hidden

    def test_every_collar_without_a_team(self):
        fl = k.Store([FakeArchive('dt35', {MODEL % 129: later()})], later=True)
        bundle = k.wesys_pack(b'WESYS' + bytes(8), struct.pack('<II', 0, 8))
        game = k.Store([FakeArchive('dt02', {MODEL % 116: stock(), MASK % 116: mask((189, 9)), k.BUNDLE: bundle})], later=False)
        with tempfile.TemporaryDirectory() as tmp:
            files = k.convert(fl, game, [], tmp, lambda s: None, all_collars=True)
            self.assertEqual(sorted(p.relative_to(tmp).as_posix() for p in files), sorted([f'@{k.ADD_ARCHIVE}/{MODEL % 129}', f'@{k.ADD_ARCHIVE}/{MASK % 129}']))


if __name__ == '__main__':
    unittest.main()
