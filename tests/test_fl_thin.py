import struct
import unittest

from paths import ROOT  # noqa: F401
import fl_thin as t


def model(meshes, names):
    """A model as the exporters write it: [(points, triangles)], one material with `names` as shader pair."""
    texts = ['', *names]
    text, records = b'', b''
    for n in texts:
        records += struct.pack('<HHI', 3, len(n), len(text))
        text += n.encode() + b'\0'
    parts, rows = [b'', b'', b''], {3: b'', 9: b'', 10: b'', 17: b''}
    for i, (points, triangles) in enumerate(meshes):
        rows[3] += struct.pack('<4x4H4xIIQ16x', 0, 0, i, len(points), len(parts[2]) // 2, 3 * len(triangles), i)
        rows[9] += struct.pack('<2B3H', 2, 0, 0, 2 * i, 0)
        rows[10] += struct.pack('<4BI', 0, 1, 12, 0, len(parts[0])) + struct.pack('<4BI', 1, 1, 20, 1, len(parts[1]))
        rows[17] += struct.pack('<2I', 0, 3 * len(triangles))
        data = (b''.join(struct.pack('<3f', *p) for p in points), b''.join(bytes([k % 256]) * 20 for k in range(len(points))),
                b''.join(struct.pack('<3H', *x) for x in triangles))
        parts = [p + d + bytes(-len(d) % 16) for p, d in zip(parts, data)]
    n, offs = len(meshes), (0, len(parts[0]), len(parts[0]) + len(parts[1]))
    blocks = {3: (n, rows[3]), 4: (1, struct.pack('<HHHBBHHI', 0, 0, 0, 0, 0, 0, 0, 0)), 6: (0, b''), 7: (0, b''),
              8: (1, struct.pack('<HH', 1, 2)), 9: (n, rows[9]), 10: (2 * n, rows[10]), 12: (3, records),
              14: (3, b''.join(struct.pack('<4I', k == 2, len(p), o, 0) for k, (p, o) in enumerate(zip(parts, offs)))),
              16: (1, bytes(16)), 17: (n, rows[17])}
    section1, start = {2: b''.join(parts), 3: text}, 0x40 + 8 * len(blocks) + 24
    start += -start % 16
    table, body, tail = b'', b'', b''
    for b, (count, data) in blocks.items():
        table += struct.pack('<HHI', b, count, len(body))
        body += data + bytes(-len(data) % 16)
    for b, data in section1.items():
        table += struct.pack('<3I', b, len(tail), len(data))
        tail += data
    head = b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0, 0) + struct.pack('<6I', len(blocks), 2, start, len(body), start + len(body), len(tail))
    return (head.ljust(0x40, b'\0') + table).ljust(start, b'\0') + body + tail


def cards(places, size):
    """One triangle of `size` at each (x, z)."""
    points, triangles = [], []
    for x, z in places:
        triangles.append((len(points), len(points) + 1, len(points) + 2))
        points += [(x, 0, z), (x + size, 0, z), (x, size, z)]
    return points, triangles


def placed(m):
    return [[struct.unpack_from('<3f', place, 12 * i) for i in struct.unpack(f'<{len(index) // 2}H', index)]
            for place, _, _, index, _ in t.fmdl_meshes(m)]


WALL = ('fox_3ddf_ggx', 'fox3DDF_GGX')
TREE = ('fox_3ddf_translucent', 'fox3DDF_Blin_Translucent')


class Thin(unittest.TestCase):
    def test_small_enough_stays(self):
        self.assertEqual(t.thin_models([model([cards([(100, 0)], 5)], WALL), b'other'], 10000), [None, None])

    def test_far_small_pieces_go_first(self):
        """A large piece far away and a small one near by stay; a small one far away goes."""
        big, near, far = cards([(2000, 0)], 200), cards([(100, 0)], 10), cards([(3000, 9 * k) for k in range(40)], 5)
        new, other = t.thin_models([model([big, near, far], WALL), b'other'], 900)
        self.assertIsNone(other)
        meshes = placed(new)
        self.assertEqual((len(meshes[0]), len(meshes[1]), len(set(meshes[2]))), (3, 3, 1))      # no surface left of the last
        self.assertEqual(meshes[0], [(2000, 0, 0), (2200, 0, 0), (2000, 200, 0)])

    def test_the_rest_is_kept(self):
        m = model([cards([(100, 0)], 10), cards([(3000, 9 * k) for k in range(40)], 5), cards([(90, 5)], 8)], WALL)
        new = t.thin_models([m], 900)[0]
        old, got = t.fmdl_meshes(m), t.fmdl_meshes(new)
        self.assertEqual((got[0], got[2]), (old[0], old[2]))        # other data and indices are found at their new places
        self.assertLess(len(new), len(m) // 2)

    def test_fewer_leaves_are_larger(self):
        m = model([cards([(3000 + 9 * (k % 20), 9 * (k // 20)) for k in range(400)], 5)], TREE)
        leaves = placed(t.thin_models([m], 400 * 102 // 2)[0])[0]
        self.assertTrue(400 < len(leaves) < 800)                    # about half of 1200 corners, not none
        side = leaves[1][0] - leaves[0][0]
        self.assertTrue(6 < side < 5 * t.GROW)

    def test_stub_draws_nothing_and_is_small(self):
        """A stand-in for a missing model was as large as the model it was made from: 70 MB in Etihad's surroundings."""
        m = model([cards([(3000, 9 * k) for k in range(400)], 5)] * 2, WALL)
        stub = t.fmdl_stub(m)
        self.assertLess(len(stub), 1200)
        self.assertEqual([len(set(p)) for p in placed(stub)], [1, 1])
        self.assertEqual([len(x[3]) for x in t.fmdl_meshes(stub)], [6, 6])

    def test_another_layout_is_left_alone(self):
        m = bytearray(model([cards([(3000, 9 * k) for k in range(40)], 5)], WALL))
        self.assertEqual(t.fmdl_meshes(bytes(m[:0x40]).ljust(0x60, b'\0')), None)


if __name__ == '__main__':
    unittest.main()
