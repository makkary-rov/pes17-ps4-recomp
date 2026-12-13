# SPDX-License-Identifier: GPL-2.0-or-later
"""Stadium converter: string hashes, packages, scene references and model fixes. Synthetic data only."""
import paths  # noqa: F401  (puts scripts/ on sys.path)
import hashlib
import importlib.util
import struct
import unittest
from unittest.mock import patch
import fl_stadium as s

SCENES = '/Assets/pes16/model/bg/st009/scenes/'
PKG = 'Asset/model/bg/st009/#Win/st009.fpk'


def fmdl(shader=('fox3DDF_Blin_LNM', 'fox3DDF_Blin_LNM'), meshes=2, levels=1, pad=0):
    """A model with one group and one face-info run per mesh, as community exporters write it."""
    names = ['', *shader]
    text, records = b'', b''
    for n in names:
        records += struct.pack('<HHI', 3, len(n), len(text))
        text += n.encode() + b'\0'
    vertices, indices = b'\x11' * 32, b'\x01\x00\x02\x00\x03\x00' * meshes + bytes(pad)
    blocks = {
        2: b''.join(struct.pack('<16H', 0, 0, i, 1, i, i, 0, 0, i * levels, *[0] * 7) for i in range(meshes)),
        3: b''.join(struct.pack('<4x4H4xIIQ16x', 0, i, 0, 4, 3 * i, 3, i * levels) for i in range(meshes)),
        8: struct.pack('<HH', 1, 2),
        12: records,
        14: struct.pack('<8I', 0, len(vertices), 0, 0, 1, len(indices), len(vertices), 0),
        16: struct.pack('<I3f', levels, 1, 1, 1),
        17: b''.join(struct.pack('<II', 0, 3) for _ in range(meshes * levels)),
        20: struct.pack('<5f2Ii', 0, 3, 1, .2, 5, 0, 0, 5) + bytes(96),
    }
    counts = {2: meshes, 3: meshes, 8: 1, 12: len(names), 14: 2, 16: 1, 17: meshes * levels, 20: 1}
    section1 = {2: vertices + indices, 3: text}
    start = 0x40 + 8 * len(blocks) + 12 * len(section1)
    start += -start % 16
    table, body = b'', b''
    for b, data in blocks.items():
        table += struct.pack('<HHI', b, counts[b], len(body))
        body += data + bytes(-len(data) % 16)
    tail = b''
    for b, data in section1.items():
        table += struct.pack('<3I', b, len(tail), len(data))
        tail += data
    head = b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0, 0)
    head += struct.pack('<6I', len(blocks), len(section1), start, len(body), start + len(body), len(tail))
    return (head.ljust(0x40, b'\0') + table).ljust(start, b'\0') + body + tail


def prop_model(box=(1, 1, -1, -1), textures=()):
    """A model with a bounding box (+x, +z, -x, -z) and (folder, file) textures."""
    names = [''] + sorted({t for pair in textures for t in pair})     # each text once, as in the game's
    text, records = b'', b''
    for n in names:
        records += struct.pack('<HHI', 3, len(n), len(text))
        text += n.encode() + b'\0'
    blocks = [(6, len(textures), b''.join(struct.pack('<HH', names.index(t), names.index(f)) for f, t in textures)),
              (12, len(names), records),
              (13, 1, struct.pack('<8f', box[0], 0, box[1], 1, box[2], 0, box[3], 1))]
    table, body, start = b'', b'', 0x40 + 8 * 3 + 12
    start += -start % 16
    for b, n, data in blocks:
        table += struct.pack('<HHI', b, n, len(body))
        body += data + bytes(-len(data) % 16)
    table += struct.pack('<3I', 3, 0, len(text))
    head = (b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0, 0)
            + struct.pack('<6I', 3, 1, start, len(body), start + len(body), len(text))).ljust(0x40, b'\0')
    return (head + table).ljust(start, b'\0') + body + text


def block(m, want):
    n0, _, start = struct.unpack_from('<3I', m, 0x20)
    for b, count, off in struct.iter_unpack('<HHI', m[0x40:0x40 + 8 * n0]):
        if b == want:
            return count, start + off


def section1(m, want):
    n0, n1, _, _, start, _ = struct.unpack_from('<6I', m, 0x20)
    for b, off, size in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1]):
        if b == want:
            return m[start + off:start + off + size]


def shader_names(m):
    count, at = block(m, 12)
    text = section1(m, 3)
    names = [text[o:o + n].decode() for _, n, o in struct.iter_unpack('<HHI', m[at:at + 8 * count])]
    return tuple(names[i] for i in struct.unpack_from('<HH', m, block(m, 8)[1]))


def scene(models):
    """A fox2 scene with one entity per model path."""
    ents, table = b'', b''
    for path in models:
        h = s.strcode(path.encode())
        prop = struct.pack('<QBBHHHQ', 1, s.FILE_PTR, 0, 1, 0x10, 0x18, h)
        ents += (b'\0' * 6 + b'ent').ljust(0x24, b'\0') + struct.pack('<HHI', 1, 0, 0x40) + bytes(0x14) + prop
        table += struct.pack('<QI', h, len(path)) + path.encode()
    return struct.pack('<5I', 0x786f62f2, 53, len(models), 0x20 + len(ents), 0x20) + bytes(12) + ents + table + bytes(12)


def package(files):
    return s.fpk_write(b'foxfpk\0win'.ljust(0x30, b'\0'), files)


def quiet(*_):
    pass


class Hashes(unittest.TestCase):
    def test_empty_string(self):
        self.assertEqual(s.strcode(b''), 0xb8a0bf169f98)

    def test_rename_updates_hashes_and_text(self):
        for path in (SCENES + 'a.fmdl', SCENES + 'a_name_that_is_longer_than_sixty_four_bytes.fmdl'):
            old = path.replace('st009', 'st001')
            new = s.rename(package([('/Assets/x/st001.fox2', scene([old]))]), 'st001', 'st009')
            (name, fox), = s.fpk_read(new)
            self.assertEqual(name, '/Assets/x/st009.fox2')
            self.assertIn(hashlib.md5(name.encode()).digest(), new)
            self.assertEqual([p for _, p in s.fox2_file_ptrs(fox)], [path])
            self.assertIn(struct.pack('<Q', s.strcode(path.encode())), fox)


class Packages(unittest.TestCase):
    def test_round_trip(self):
        files = [('/Assets/b', b'12345'), ('/Assets/a', b'x' * 32)]
        d = package(files)
        self.assertEqual(s.fpk_read(d), files)
        self.assertEqual(struct.unpack_from('<I', d, 0x0a)[0], len(d))
        self.assertEqual(s.fpk_write(d, s.fpk_read(d)), d)


class Models(unittest.TestCase):
    def test_shader_pair(self):
        new, unknown = s.fmdl_shaders(fmdl())
        self.assertEqual(shader_names(new), ('fox_3ddf_basic_nrmuv', 'fox3DDF_Blin_LNM'))
        self.assertEqual(section1(new, 2), section1(fmdl(), 2))
        self.assertFalse(unknown)

    def test_later_variant_becomes_the_closest(self):
        new, unknown = s.fmdl_shaders(fmdl(('fox_3ddf_ggx_subnorm', 'fox3DDF_GGX_SubNorm')))
        self.assertEqual((shader_names(new), unknown), (shader_names(fmdl(s.SHADERS['fox3DDF_GGX'])), set()))

    def test_game_pair_and_unknown_pair_stay(self):
        self.assertEqual(s.fmdl_shaders(fmdl(('fox_3ddf_ggx', 'fox3DDF_GGX_LNM'))), (None, set()))
        self.assertEqual(s.fmdl_shaders(fmdl(('New', 'New'))), (None, {'New'}))

    def test_detail_levels(self):
        new = s.fmdl_lod8(fmdl(meshes=3))
        self.assertEqual(struct.unpack_from('<I', new, block(new, 16)[1])[0], 8)
        self.assertEqual(block(new, 17)[0], 24)
        for i in range(3):
            self.assertEqual(struct.unpack_from('<Q', new, block(new, 3)[1] + 0x30 * i + 0x18)[0], 8 * i)
            self.assertEqual(struct.unpack_from('<H', new, block(new, 2)[1] + 0x20 * i + 16)[0], 8 * i)
        self.assertEqual(section1(new, 2), section1(fmdl(meshes=3), 2))
        self.assertIsNone(s.fmdl_lod8(new))

    def test_bone_groups(self):
        new = s.fmdl_no_bones(fmdl())
        self.assertEqual([struct.unpack_from('<H', new, block(new, 3)[1] + 0x30 * i + 6)[0] for i in (0, 1)], [0, 0])
        self.assertIsNone(s.fmdl_no_bones(new))

    def test_invisible_keeps_vertices(self):
        m, new = fmdl(), s.fmdl_invisible(fmdl())
        self.assertEqual(len(new), len(m))
        self.assertEqual(section1(new, 2)[:32], section1(m, 2)[:32])
        self.assertFalse(any(section1(new, 2)[32:]))


def entity(cls, version, props):
    """One fox2 entity; props are (name, value) with 8-byte values."""
    body = b''.join(struct.pack('<QBBHHHQ', s.strcode(n), 5, 0, 1, 0x10, 0x18, v) for n, v in props)
    end = 0x40 + len(body)
    return (b'\0' * 6 + b'ent').ljust(0x1a, b'\0') + struct.pack('<HQHH3I', version, s.strcode(cls), len(props), 0,
                                                                 0x40, end, end) + bytes(12) + body


class SceneVersions(unittest.TestCase):
    def wrap(self, *ents):
        body = b''.join(ents)
        return struct.pack('<5I', 0x786f62f2, 53, len(ents), 0x20 + len(body), 0x20) + bytes(12) + body + b'strings'

    def test_newer_stadium_model(self):
        keep, extra = [(b'kind', 2), (b'direction', 4)], [(b'demoGroup', 0), (b'customBits', 0)]
        other = entity(b'DataSet', 3, [(b'demoGroup', 7)])
        self.assertEqual(s.fox2_older(self.wrap(other, entity(b'StadiumModel', 3, keep + extra), other)),
                         self.wrap(other, entity(b'StadiumModel', 2, keep), other))

    def test_this_games_scene_untouched(self):
        self.assertIsNone(s.fox2_older(self.wrap(entity(b'StadiumModel', 2, [(b'kind', 1)]))))


class Enlighten(unittest.TestCase):
    """Bounce light this game has no code for: its entities and files go, its models stay."""

    def scene(self, ents, names=(b'StadiumModel',)):
        out = bytearray(struct.pack('<5I', 0x786f62f2, 0, len(ents), 0, 0x20) + bytes(12))
        for cls, version, address, props in ents:
            body = b''
            for name, rows in props:
                data = b''.join(rows)
                body += struct.pack('<QBBHHH', s.strcode(name), 13, 2, len(rows), 32, 32 + len(data)) + bytes(16) + data
            head = bytearray(0x40)
            struct.pack_into('<HH4sHQ', head, 0, 0x40, 0x1c0, b'\0\0en', 0x74, address)
            struct.pack_into('<HQHHIII', head, 0x1a, version, s.strcode(cls), len(props), 0, 0x40, 0x40 + len(body), 0x40 + len(body))
            out += head + body
        struct.pack_into('<I', out, 12, len(out))
        for n in names:
            out += struct.pack('<QI', s.strcode(n), len(n)) + n
        return bytes(out) + bytes(16)

    def read(self, fox):
        _, _, count, strings, o = struct.unpack_from('<5I', fox)
        got = []
        for _ in range(count):
            n, end = struct.unpack_from('<H', fox, o + 0x24)[0], struct.unpack_from('<I', fox, o + 0x30)[0]
            got.append((struct.unpack_from('<Q', fox, o + 0x1c)[0], struct.unpack_from('<H', fox, o + 0x1a)[0],
                        struct.unpack_from('<Q', fox, o + 10)[0], n, fox[o + 0x40:o + end]))
            o += end
        self.assertEqual(o, strings)
        return got

    def test_entities_go_with_their_transform_and_list_entry(self):
        row = lambda name, at: struct.pack('<2Q', s.strcode(name), at)
        fox = self.scene([(b'DataSet', 0, 1, [(b'dataList', [row(b'model', 2), row(b'light', 3)])]),
                          (b'StadiumModel', 2, 2, []),
                          (b'EnlightenProbeSet', 0, 3, [(b'transform', [struct.pack('<2Q', 4, 0)])]),
                          (b'TransformEntity', 0, 4, [])])
        want = self.scene([(b'DataSet', 0, 1, [(b'dataList', [row(b'model', 2)])]), (b'StadiumModel', 2, 2, [])])
        self.assertEqual(self.read(s.fox2_older(fox)), self.read(want))

    def test_its_model_becomes_a_plain_one(self):
        one = [struct.pack('<2Q', 7, 0)]
        fox = self.scene([(b'EnlightenStadiumModel', 1, 2, [(b'kind', one), (b'guid', one)])], names=(b'kind',))
        got = s.fox2_older(fox)
        self.assertEqual([e[:4] for e in self.read(got)], [(s.strcode(b'StadiumModel'), 2, 2, 1)])
        self.assertIn(b'StadiumModel', [text for _, _, text in s.fox2_strings(got)])

    def light(self, *more, demo=1):
        row = lambda name, at: struct.pack('<2Q', s.strcode(name), at)
        flag, value = [struct.pack('<I12x', demo)], lambda v: [struct.pack('<f12x', v)]
        props = [(b'dataSet', [struct.pack('<2Q', 1, 0)]), (b'overrideDemoExposure', flag)]
        for group, low in ((b'game', -6.0), (b'demo', -8.0)):
            props += [(group + n, value(v)) for n, v in ((b'ExposureCompensation', 0.5), (b'MinExposure', low), (b'MaxExposure', -7.0),
                                                         (b'KeyValue', 0.18), (b'MaxLuminanceValue', 32.0), (b'InitialExposureValue', -7.5))]
        return self.scene([(b'DataSet', 0, 1, [(b'dataList', [row(b'ToD', 2)])]), (b'TimeOfDaySettings', 3, 2, props), *more])

    def exposures(self, fox):
        """{group: values} of the exposure entries, checked to be listed and named."""
        got, names = self.read(fox), [text for _, _, text in s.fox2_strings(fox)]
        out = {}
        for cls, version, address, count, body in got[1:]:
            if cls == s.strcode(b'PesExposureSettings'):
                self.assertIn(struct.pack('<Q', address), got[0][4])
                self.assertEqual((version, count, len(body)), (0, 9, 9 * 48))
                out[struct.unpack_from('<I', body, 2 * 48 + 32)[0]] = [round(struct.unpack_from('<f', body, 48 * i + 32)[0], 2) for i in range(3, 9)]
        self.assertEqual(sum(n.startswith(b'PesExposureSettings_') for n in names), len(out))
        return out

    def test_exposure_moves_to_this_games_entry(self):
        game, demo = [0.5, -7.0, -6.0, 0.18, 32.0, -7.5], [0.5, -8.0, -7.0, 0.18, 32.0, -7.5]
        self.assertEqual(self.exposures(s.fox2_older(self.light())), {0: game, 1: demo})     # the lower end first
        self.assertEqual(self.exposures(s.fox2_older(self.light(demo=0))), {0: game, 1: game})

    def test_a_scene_with_its_own_exposure_keeps_it(self):
        self.assertEqual(len(self.read(s.fox2_older(self.light((b'PesExposureSettings', 0, 9, []))))), 2)

    def test_files_go(self):
        other = {'bg/a.fpk': package([('/a/x.rc.sse', b'1'), ('/a/m.fmdl', b'2')])}
        s.drop_enlighten(other, 'st009', quiet)
        self.assertEqual(s.fpk_read(other['bg/a.fpk']), [('/a/m.fmdl', b'2')])


class Placement(unittest.TestCase):
    def test_banner_scenes_move_into_the_stadium(self):
        common, own = 'Asset/model/bg/common/ad/#Win/', 'Asset/model/bg/st009/ad/#Win/'
        files = {common + 'ad_st009_cl.fpk': b'1', common + 'ad_st009_eu.fpk': b'2', common + 'ad_st004_cl.fpk': b'3'}
        s.place_banners(files, 'st009', quiet)
        self.assertEqual(files, {own + 'ad_st009_cl.fpk': b'1'})

    def test_change_id(self):
        files = {'a/st009/st009.fpkd': package([('/Assets/st009/x', b'')]), 'a/st009/x.xml': b'st009', 'a/st009_x.ftex': b'st009'}
        self.assertEqual(s.change_id(files, 'st009', 'st041'),
                         {'a/st041/st041.fpkd': package([('/Assets/st041/x', b'')]), 'a/st041/x.xml': b'st041', 'a/st041_x.ftex': b'st009'})


class WalkOut(unittest.TestCase):
    """table_ent.bin: which scene files a stadium's walk-out uses."""

    def row(self, scene, files, *conditions):
        return [scene, files + [b''] * (8 - len(files)), conditions + (0,) * (5 - len(conditions)), (7, 3), 0]

    def setUp(self):
        self.names = [b'ENT_007', b'ENT_009']
        self.rows = [self.row(0, [b'cam', b'pl'], 0x200, 0x100), self.row(0, [b'cam7', b'pl7'], 0x200, 0x107),
                     self.row(0, [b'cup', b'pl'], 0x208, 0x100), self.row(1, [b'other'], 0x200, 0x100)]
        self.rest = ([b'ENT_CLUB'], (1, 0, 4, 4), (9, 1), (0x3f000000,), b'\1' * 21, 0)

    def test_round_trip(self):
        table = s.scene_table(self.names, self.rows, self.rest)
        self.assertEqual(s.scene_rows(table), (self.names, self.rows, self.rest))

    def test_rows_for_one_stadium_only(self):
        got = s.stadium_scenes(self.rows, 41, {b'cam': b'cam41'})
        self.assertEqual([r for r in got if 0x129 not in r[2]], self.rows)
        self.assertEqual(got[2], self.row(0, [b'cam41', b'pl'], 0x200, 0x129))
        self.assertEqual(got[4], self.row(0, [b'cup', b'pl'], 0x208, 0x129))      # the scene's other default rows
        self.assertEqual(len(got), 6)

    def test_tunnel_gets_the_stadium_name(self):
        old, new = s.PASSAGE_DIR + 'passage_02/#Win/passage_02.fpk', s.PASSAGE_DIR + 'passage_st041/'
        inner = '/Assets/pes16/demo/fixdemoobj/passage/passage_st014/'
        files = {old: package([(inner + 'x.rnt', b'1'), (inner + 'a.fmdl', fmdl())])}
        archive = type('Stock', (), {'files': {}})()
        got = s.own_tunnel(files, s.PASSAGE_DIR + 'passage_02/', 'st041', archive, quiet)
        self.assertEqual(sorted(got), [new + '#Win/passage_st041.fpk', new + 'passage_st041.xml'])
        self.assertEqual([n for n, _ in s.fpk_read(got[new + '#Win/passage_st041.fpk'])], [inner.replace('014', '041') + 'a.fmdl'])


class Skeletons(unittest.TestCase):
    NAMES = b'root\0hip\0'
    BONES = [(0, 0xffffffff, (0.0, 1.0, 0.0), (0.0, 0.0, 0.0, 1.0)), (5, 0, (0.5, 0.0, 2.0), (1.0, 0.0, 0.0, 0.0))]

    def old(self):
        out = struct.pack('<2I', 1, 2)
        for i, (name, parent, pos, turn) in enumerate(self.BONES):
            out += struct.pack('<3I3fI4f', 0, 96 + name - (12 + 44 * i), parent, *pos, 0, *turn)
        return out + self.NAMES

    def new(self):
        out = struct.pack('<4I', 2, 2, 0, 0)
        for i, (name, parent, pos, _) in enumerate(self.BONES):     # bones end at 72, rotations at 80
            out += struct.pack('<3I3fI', 0, 112 + name - (20 + 28 * i), parent, *pos, 0)
        return out + bytes(8) + b''.join(struct.pack('<4f', *b[3]) for b in self.BONES) + self.NAMES

    def test_version_2_becomes_version_1(self):
        self.assertEqual(s.ask_older(self.new()), self.old())
        self.assertIsNone(s.ask_older(self.old()))

    def test_packages_are_converted(self):
        other = {'bg/staff.fpk': package([('/Assets/a.ask', self.new())])}
        s.older_skeletons(other, 'st009', quiet)
        self.assertEqual(s.fpk_read(other['bg/staff.fpk']), [('/Assets/a.ask', self.old())])


class Crowd(unittest.TestCase):
    def layout(self, first, second, normal, split):
        """One area with one block on each side, with the given home shares."""
        out = struct.pack('<2I', first, second) + bytes(48)
        offsets = []
        for side in range(4):
            offsets += [len(out), 0, 0]
            out += struct.pack('<2BHI', side, 0, 1, len(out) + 8) + bytes(24)
            out += struct.pack('<2I3f', 1, 0, 0.5, normal[side], split[side]) + bytes(80)
        return out[:8] + struct.pack('<12I', *offsets) + out[56:]

    def check(self, got, first, normal, split):
        self.assertEqual(struct.unpack_from('<I', got)[0], first)
        for side in range(4):
            pair = struct.unpack_from('<2f', got, 56 + side * 132 + 8 + 28 + 8)
            for value, want in zip(pair, (normal[side], split[side])):
                self.assertAlmostEqual(value, want, places=5)

    def test_split_crowd_ends(self):
        n = [0.85] * 4
        self.check(s.crowd_ends(self.layout(1, 1, n, n)), 1, n, [0.85, 0.85, 0.15, 0.85])
        self.check(s.crowd_ends(self.layout(0, 0, n, [0.8, 0.8, 0.2, 0.8])), 0, n, [0.8, 0.8, 0.8, 0.2])

    def test_header_names_the_sides_with_away_fans(self):
        n, split = [0.85, 0.1, 0.1, 0.85], [0.5, 0.5, 0.2, 0.8]
        self.check(s.crowd_ends(self.layout(1, 1, n, split)), 6, n, split)

    def test_away_block_no_header_covers_becomes_home(self):
        split = [0.5, 0.5, 0.2, 0.8]
        got = s.crowd_ends(self.layout(1, 1, [0.85, 0.85, 0.1, 0.2], split))
        self.check(got, 1, [0.85, 0.85, 0.1, 0.8], split)

    def test_stock_like_layout_is_unchanged(self):
        d = self.layout(4, 1, [0.9, 0.2, 0.5, 0.1], [0.2, 0.8, 0.4, 0.5])
        self.assertEqual(s.crowd_ends(d), d)


@unittest.skipUnless(importlib.util.find_spec('PIL'), 'needs Pillow')
class Mips(unittest.TestCase):
    def ftex(self, fmt, w, h, data):
        head = bytearray(0x50)
        struct.pack_into('<4H', head, 8, fmt, w, h, 1)
        head[0x10] = 1
        struct.pack_into('<3IBBH', head, 0x40, 0x50, 0, 0, 0, 0, 0)
        return s.write_ftex(bytes(head), [data])

    def test_mips_down_to_four(self):
        block = struct.pack('<8B2HI', 255, 255, 0, 0, 0, 0, 0, 0, 0xF800, 0, 0)     # opaque red
        d = s.add_mips(self.ftex(4, 32, 16, block * 32))
        self.assertEqual(s.ftex_info(d), (4, 32, 16, 4))
        self.assertEqual([len(s.entry_data(d, i)) for i in range(4)], [512, 128, 32, 16])
        self.assertEqual(s.entry_data(d, 0), block * 32)
        self.assertEqual(s.entry_data(d, 3)[8:10], block[8:10])
        self.assertIs(s.add_mips(d), d)


@unittest.skipUnless(importlib.util.find_spec('PIL'), 'needs Pillow')
class TwoChannelNormals(unittest.TestCase):
    def test_x_in_alpha_y_in_green(self):
        from PIL import Image
        flat = lambda v: bytes((v, v)) + bytes(6)
        got = Image.frombytes('RGBA', (4, 4), s.bc5_to_dxt5(flat(200) + flat(90)), 'bcn', 3).getpixel((1, 1))
        for value, want in zip(got, (132, 90, 132, 200)):
            self.assertAlmostEqual(value, want, delta=5)


@unittest.skipUnless(importlib.util.find_spec('PIL'), 'needs Pillow')
class OddTextures(unittest.TestCase):
    def ftex(self, fmt, w, h, datas):
        head = bytearray(0x40 + 16 * len(datas))
        struct.pack_into('<4H', head, 8, fmt, w, h, 1)
        head[0x10] = len(datas)
        for i in range(len(datas)):
            struct.pack_into('<3IBBH', head, 0x40 + 16 * i, len(head) + i, 0, 0, i, 0, 0)
        return s.write_ftex(bytes(head), datas)

    def test_dxt3_keeps_its_colours(self):
        from PIL import Image
        colour = struct.pack('<2HI', 0xF800, 0x001F, 0x1B1B1B1B)
        d = s.normalise(self.ftex(3, 4, 4, [b'\x88' * 8 + colour]))
        data = s.entry_data(d, 0)
        self.assertEqual((s.ftex_info(d), data[8:]), ((4, 4, 4, 1), colour))
        self.assertAlmostEqual(Image.frombytes('RGBA', (4, 4), data, 'bcn', 3).getpixel((2, 2))[3], 136, delta=2)

    def test_sides_become_powers_of_two(self):
        """Etihad's bannercity (529 x 264) has w x h bytes per mip where whole blocks need more."""
        from PIL import Image
        block = struct.pack('<8B2HI', 255, 255, 0, 0, 0, 0, 0, 0, 0xF800, 0, 0)
        d = s.normalise(self.ftex(4, 30, 18, [(block * 40)[:30 * 18], (block * 40)[540:540 + 135]]))
        self.assertEqual(s.ftex_info(d), (4, 32, 16, 1))
        self.assertEqual(Image.frombytes('RGBA', (32, 16), s.entry_data(d, 0), 'bcn', 3).getpixel((30, 1)), (255, 0, 0, 255))


class OwnPaths(unittest.TestCase):
    LIGHT = 'Asset/model/bg/st009/light/#Win/light_st009_df.fpkd'
    LUT = '/Assets/pes16/model/bg/%s/sourceimages/tga/%sdf_FILTERLUT.ftex'

    def files(self, **extra):
        return {self.LIGHT: package([('/Assets/l.fox2', scene([self.LUT % ('st001', 'st001')]))]), **extra}

    def paths(self, files):
        return [p for _, p in s.fox2_file_ptrs(s.fpk_read(files[self.LIGHT])[0][1])]

    def test_donor_paths_move_to_this_stadium(self):
        files = self.files()
        s.own_paths(files, 'st009', quiet)
        self.assertEqual(self.paths(files), [self.LUT % ('st009', 'st009')])

    def test_textures_of_moved_packages_come_from_the_donor(self):
        class Donor:
            files = {'asset/model/bg/st001/sourceimages/tga/#windx11/st001df_filterlut.ftex':
                     ('Asset/model/bg/st001/sourceimages/tga/#windx11/st001df_FILTERLUT.ftex',)}

            def read(self, key):
                return b'lut'
        files, textures = self.files(), {}
        moved = s.own_paths(files, 'st009', quiet)
        with patch.object(s, 'normalise', lambda d: d):
            s.fill_from_game(files, textures, 'st009', Donor(), (), quiet, moved)
        self.assertEqual(textures, {'Asset/model/bg/st009/sourceimages/tga/#windx11/st009df_FILTERLUT.ftex': b'lut'})

    def test_pack_with_its_own_donor_textures_stays(self):
        files = self.files(**{'Asset/model/bg/st009/sourceimages/tga/#windx11/st001_x.ftex': b''})
        s.own_paths(files, 'st009', quiet)
        self.assertEqual(self.paths(files), [self.LUT % ('st001', 'st001')])


class Pitch(unittest.TestCase):
    """st001's pitch ended 2.5 m short of Stamford Bridge's at each goal: bare ground before the boards."""
    def donor(self, *box):
        return s.pitch_donor({'Asset/model/bg/st041/pitch/#Win/pitch_st041.fpk':
                              package([('/Assets/p.fmdl', prop_model(box))])}, 'st041')

    def test_the_pitch_that_fits(self):
        self.assertEqual(self.donor(57.2, 37.9, -57.2, -37.9), 'st015')
        self.assertEqual(self.donor(54.7, 41.5, -54.7, -36.2), 'st001')

    def test_too_small_is_worse_than_too_large(self):
        have = s.PITCHES[self.donor(60, 38, -60, -38)]
        self.assertTrue(all(h >= w for h, w in zip(have, (60, 38, 60, 38))))

    def test_pack_without_a_pitch(self):
        self.assertEqual(s.pitch_donor({}, 'st041'), 'st001')


class SharedTextures(unittest.TestCase):
    SHARED = '/Assets/pes16/model/bg/common/staff/common/sourceimages/tga/'
    INNER = 'asset/model/bg/common/staff/common/sourceimages/tga/#windx11/'
    OWN = '/Assets/pes16/model/bg/st041/sourceimages/tga/'
    KEY, OUT = 'Asset/model/bg/st041/staff/#Win/staff_st041.fpk', 'Asset/model/bg/st041/sourceimages/tga/#windx11/'

    def run_it(self, textures, stock, later, have=None):
        model = prop_model(textures=[(self.SHARED, t) for t in textures])
        other, out = {self.KEY: package([('/Assets/a.fmdl', model)])}, dict(have or {})
        with patch.object(s, 'normalise', lambda d: d), patch.object(s, 'add_mips', lambda d: d), \
                patch.object(s, 'ftex_info', lambda d: (14 if d == b'\x0e' else 4, 4, 4, 1)):
            s.own_textures(other, out, 'st041', {self.INNER + k: lambda v=v: v for k, v in stock.items()},
                           {self.INNER + k: v for k, v in later.items()}.get, quiet)
        new = s.fpk_read(other[self.KEY])[0][1]
        return model, new, [t[:2] for t in s.fmdl_textures(new)], out

    def test_missing_ones_move_to_the_stadium(self):
        old, new, names, out = self.run_it(['Coat_bsm.tga', 'old_bsm.tga'], {'old_bsm.ftex': b'o'}, {'coat_bsm.ftex': b'c'})
        self.assertEqual(names, [(self.OWN, 'Coat_bsm.tga'), (self.OWN, 'old_bsm.tga')])
        self.assertEqual(out, {self.OUT + 'Coat_bsm.ftex': b'c', self.OUT + 'old_bsm.ftex': b'o'})
        self.assertEqual(len(new), len(old))

    def test_folder_this_game_has_stays(self):
        old, new, _, out = self.run_it(['old_bsm.tga'], {'old_bsm.ftex': b'o'}, {'old_bsm.ftex': b'c'})
        self.assertEqual((new, out), (old, {}))

    def test_same_name_for_another_picture_gets_its_own_folder(self):
        """Tottenham: Export48 is one picture in the stadium and another on the ad boards."""
        _, _, names, out = self.run_it(['coat.tga'], {}, {'coat.ftex': b'c'}, {self.OUT + 'Coat.ftex': b'x'})
        self.assertEqual(names, [('/Assets/pes16/model/bg/st041/staff/common/sourceimages/tga/', 'coat.tga')])
        self.assertEqual(out, {self.OUT + 'Coat.ftex': b'x',
                               'Asset/model/bg/st041/staff/common/sourceimages/tga/#windx11/coat.ftex': b'c'})

    def test_same_picture_is_used_once(self):
        _, _, names, out = self.run_it(['coat.tga'], {}, {'coat.ftex': b'c'}, {self.OUT + 'Coat.ftex': b'c'})
        self.assertEqual((names, out), ([(self.OWN, 'coat.tga')], {self.OUT + 'Coat.ftex': b'c'}))

    def test_cut_scene_folder(self):
        """Anfield's stands take textures from its tunnel's folder (common/demo/... in the pack)."""
        with patch.object(self, 'SHARED', s.DEMO + 'fixdemoobj/passage/passage_st004/sourceimages/tga/'), \
                patch.object(self, 'INNER', 'common/demo/fixdemoobj/passage/passage_st004/sourceimages/tga/#windx11/'):
            _, _, names, out = self.run_it(['wall.tga'], {}, {'wall.ftex': b'w'})
            _, _, clash, both = self.run_it(['wall.tga'], {}, {'wall.ftex': b'w'}, {self.OUT + 'wall.ftex': b'x'})
        self.assertEqual((names, out), ([(self.OWN, 'wall.tga')], {self.OUT + 'wall.ftex': b'w'}))
        self.assertEqual(clash, [('/Assets/pes16/model/bg/st041/demo/sourceimages/tga/', 'wall.tga')])
        self.assertEqual(sorted(both.values()), [b'w', b'x'])

    def test_movement_data_is_left_out(self):
        self.assertEqual(self.run_it(['va_pos.tga'], {}, {'va_pos.ftex': b'\x0e'})[3], {})


class MissingModels(unittest.TestCase):
    def test_every_scene_model_exists_and_the_scene_is_unchanged(self):
        want = [SCENES + n + '.fmdl' for n in ('back1', 'center1', 'center3', 'front1')]
        big, small = fmdl(pad=64), fmdl()
        fpkd = package([('/Assets/st009.fox2', scene(want))])
        other = {PKG: package([(want[1], big), (want[2], small)]), PKG + 'd': fpkd}
        s.fill_missing_models(other, 'st009', quiet)
        files = dict(s.fpk_read(other[PKG]))
        self.assertEqual(sorted(files), want)
        self.assertEqual((files[want[1]], files[want[2]]), (big, small))
        self.assertEqual(files[want[0]], s.fmdl_invisible(small))
        self.assertEqual(other[PKG + 'd'], fpkd)

    def test_empty_model_counts_as_missing(self):
        """Santiago Bernabeu holds front1_demo.fmdl with no bytes."""
        want = [SCENES + n + '.fmdl' for n in ('center1', 'front1_demo')]
        other = {PKG: package([(want[0], fmdl()), (want[1], b'')]), PKG + 'd': package([('/Assets/st009.fox2', scene(want))])}
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual(dict(s.fpk_read(other[PKG]))[want[1]], s.fmdl_invisible(fmdl()))

    def test_side_scenes_too(self):
        side = 'Asset/model/bg/st009/scarecrow/#Win/scarecrow_st009.fpk'
        other = {side: package([(SCENES + 'a.fmdl', fmdl())]), side + 'd': scene([SCENES + 'a.fmdl', SCENES + 'b.fmdl'])}
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual([n for n, _ in s.fpk_read(other[side])], [SCENES + 'a.fmdl', SCENES + 'b.fmdl'])

    def test_complete_package_untouched(self):
        want = [SCENES + 'center1.fmdl']
        other = {PKG: package([(want[0], fmdl())]), PKG + 'd': package([('/Assets/st009.fox2', scene(want))])}
        before = dict(other)
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual(other, before)


if __name__ == '__main__':
    unittest.main()
