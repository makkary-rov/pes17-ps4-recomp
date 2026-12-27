# SPDX-License-Identifier: GPL-2.0-or-later
"""Stadium converter: string hashes, packages, scene references and model fixes. Synthetic data only."""
import paths  # noqa: F401  (puts scripts/ on sys.path)
import collections
import hashlib
import importlib.util
import math
import struct
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest.mock import patch
import fl_stadium as s
from test_fl_thin import model as thin_model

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
    """A model with one mesh, a bounding box (+x, +z, -x, -z) and (folder, file) textures."""
    names = [''] + sorted({t for pair in textures for t in pair})     # each text once, as in the game's
    text, records = b'', b''
    for n in names:
        records += struct.pack('<HHI', 3, len(n), len(text))
        text += n.encode() + b'\0'
    blocks = [(3, 1, bytes(48)), (6, len(textures), b''.join(struct.pack('<HH', names.index(t), names.index(f)) for f, t in textures)),
              (12, len(names), records),
              (13, 1, struct.pack('<8f', box[0], 0, box[1], 1, box[2], 0, box[3], 1))]
    table, body, start = b'', b'', 0x40 + 8 * 4 + 12
    start += -start % 16
    for b, n, data in blocks:
        table += struct.pack('<HHI', b, n, len(body))
        body += data + bytes(-len(data) % 16)
    table += struct.pack('<3I', 3, 0, len(text))
    head = (b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0, 0)
            + struct.pack('<6I', 4, 1, start, len(body), start + len(body), len(text))).ljust(0x40, b'\0')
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

    def test_model_left_out_of_scenes(self):
        """The cover over a tunnel's stairs: this game's own have kind 14 for play and 15 for scenes."""
        for group, kind in ((6, 14), (5, 2), (0, 2)):
            old = self.wrap(entity(b'StadiumModel', 3, [(b'kind', 2), (b'demoGroup', group), (b'customBits', 0)]))
            self.assertEqual(s.fox2_older(old), self.wrap(entity(b'StadiumModel', 2, [(b'kind', kind)])))

    def test_newer_model_array(self):
        fox = self.wrap(entity(b'StadiumModelArray', 1, [(b'kind', 2), (b'demoGroup', 0), (b'customBits', 0)]))
        want = bytearray(self.wrap(entity(b'StadiumModelArray', 0, [(b'kind', 2)])))
        struct.pack_into('<H', want, 0x22, 0x1a0)       # the instance size
        self.assertEqual(s.fox2_older(fox), bytes(want))
        self.assertIsNone(s.fox2_older(bytes(want)))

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


class LaterStadium(unittest.TestCase):
    """Football Life's stadiums/common: folders that only add to a stadium the game has itself."""
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.later, self.pack = Path(tmp.name) / 'later', Path(tmp.name) / 'Some Arena'
        self.lists = self.later / 'SiderAddons/content/stadiums'
        self.lists.mkdir(parents=True)
        self.thumbs = self.pack / 'common/render/thumbnail/stadium'
        self.thumbs.mkdir(parents=True)

    def test_number_from_the_lists(self):
        (self.lists / 'map_teams.txt').write_text('# 127, 033, x, common\\Some Arena\n127,\t011,\tSome Arena, common\\Some Arena\t# B\n')
        self.assertEqual(s.base_tag(self.pack, self.later), 'st011')

    def test_number_from_the_thumbnail(self):
        self.assertIsNone(s.base_tag(self.pack, self.later))
        (self.thumbs / 'st012.dds').write_bytes(b'')
        self.assertEqual(s.base_tag(self.pack, self.later), 'st012')
        (self.thumbs / 'st013.dds').write_bytes(b'')
        self.assertIsNone(s.base_tag(self.pack, self.later))

    def test_build_starts_from_the_games_own_stadium(self):
        (self.thumbs / 'st012.dds').write_bytes(b'')
        asked = []

        class Later:
            def __init__(self, folder):
                pass

            def stadium(self, tag):
                asked.append(tag)
                raise ValueError('enough')
        with patch.object(s, 'LaterGame', Later), self.assertRaisesRegex(ValueError, 'enough'):
            s.build(self.pack, self.pack.parent / 'out', log=quiet, later=self.later)
        self.assertEqual(asked, ['st012'])

    def test_own_textures_stay_byte_for_byte(self):
        def texture(fmt, w):
            head = bytearray(0x50)
            struct.pack_into('<4H', head, 8, fmt, w, 16, 1)
            head[0x10] = 1
            return s.write_ftex(bytes(head), [bytes(w * 16)])
        win = self.pack / 'Asset/model/bg/st012/#Win'
        images = self.pack / 'Asset/model/bg/st012/sourceimages/#windx11'
        win.mkdir(parents=True)
        images.mkdir(parents=True)
        (win / 'st012.xml').write_bytes(b'')
        files = {'one.ftex': texture(11, 16), 'odd.ftex': texture(11, 24)}
        for name, d in files.items():
            (images / name).write_bytes(d)
        (win / 'st012.fpkd').write_bytes(b'one odd')
        done = {}
        for as_is in (False, True):
            out = self.pack.parent / f'out{as_is}'
            with patch.multiple(s, drop_enlighten=quiet, name_main_scene=quiet, older_scenes=quiet, older_skeletons=quiet,
                                fit_crowd=quiet, fit_models=quiet, fill_missing_models=quiet):
                s.build(self.pack, out, log=quiet, as_is=as_is)
            done[as_is] = {f.name: f.read_bytes() for f in out.rglob('*.ftex')}
        self.assertEqual(done[True]['one.ftex'], files['one.ftex'])
        self.assertEqual(done[True]['odd.ftex'], files['odd.ftex'])
        self.assertEqual([s.ftex_info(done[False][n])[0] for n in files], [4, 4])

    def test_files_of_the_games_own_stadium(self):
        class Fake:
            def __init__(self, path):
                path = Path(path)
                self.files = {'asset/model/bg/st011/#win/st011.fpk': 0} if path.name == 'st011.cpk' else {
                    'asset/model/bg/st011.cpk': 0, 'asset/model/bg/common/ad/#win/ad_st011_cl.fpk': 0,
                    'asset/model/bg/common/ad/#win/ad_st012_cl.fpk': 0, 'common/bg/model/bg/tv/st011/tv_condition.xml': 0}

            def read(self, key):
                return key.encode()
        (self.later / 'Data').mkdir()
        (self.later / 'Data/dt30_g4.cpk').write_bytes(b'')
        with patch.object(s, 'Archive', Fake):
            later = s.LaterGame(self.later)
            self.assertEqual(sorted(later.stadium('st011')), [
                'Asset/model/bg/common/ad/#Win/ad_st011_cl.fpk', 'Asset/model/bg/st011/#Win/st011.fpk', 'common/bg/model/bg/tv/st011/tv_condition.xml'])
            with self.assertRaises(ValueError):
                later.stadium('st099')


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

    def test_a_row_the_game_has_for_the_stadium_goes(self):
        """Stadium 4 has tunnel rows in this game; the first row that fits plays, so they hid the pack's."""
        own, cup = self.row(0, [b'old', b'old'], 0x200, 0x104), self.row(0, [b'old', b'old'], 0x20c, 0x104)
        got = s.stadium_scenes([own, cup, *self.rows], 4, {b'cam': b'cam4'})
        mine = [r for r in got if 0x104 in r[2] and r[0] == 0]
        self.assertNotIn(own, got)
        self.assertIn(self.row(0, [b'cam4', b'pl'], 0x200, 0x104), mine)
        self.assertIn(cup, got)                                     # nothing of the pack's takes its place
        self.assertEqual([r for r in got if 0x107 in r[2]], [self.rows[1]])

    def test_tunnel_gets_the_stadium_name(self):
        old, new = s.PASSAGE_DIR + 'passage_02/#Win/passage_02.fpk', s.PASSAGE_DIR + 'passage_st041/'
        inner = '/Assets/pes16/demo/fixdemoobj/passage/passage_st014/'
        files = {old: package([(inner + 'x.rnt', b'1'), (inner + 'a.fmdl', fmdl())])}
        archive = type('Stock', (), {'files': {}})()
        got = s.own_tunnel(files, s.PASSAGE_DIR + 'passage_02/', 'st041', archive, quiet)
        self.assertEqual(sorted(got), [new + '#Win/passage_st041.fpk', new + 'passage_st041.xml'])
        self.assertEqual([n for n, _ in s.fpk_read(got[new + '#Win/passage_st041.fpk'])], [inner.replace('014', '041') + 'a.fmdl'])

    def test_tunnel_put_together_from_several_folders(self):
        """The Bernabeu's: the model under one name, its pictures under two others, its lights under a
        game tunnel's name of another length."""
        root, new = '/Assets/pes16/demo/fixdemoobj/passage/', s.PASSAGE_DIR + 'passage_st021/'
        old = s.PASSAGE_DIR + 'passage_02/#Win/'
        pictures = [(root + 'passage_jj002/sourceimages/tga/', 'a_bsm.tga'), (root + 'zz/sourceimages/tga/', 'b_bsm.tga'),
                    (root + 'common/sourceimages/', 'c_bsm.tga')]
        lights = [root + 'passage_01/light_config.lpsh', root + 'passage_01/light_config.fox2', 'PointLight']
        files = {old + 'passage_02.fpk': package([(root + 'passage_st002/scenes/t.fmdl', prop_model(textures=pictures))]),
                 old + 'passage_02.fpkd': package([(root + 'passage_st002/t.fox2', scene([root + 'passage_st002/scenes/t.fmdl']))]),
                 old + 'light_config.fpk': package([(lights[0], b'lpsh')]),
                 old + 'light_config.fpkd': package([(lights[1], scene(lights))])}
        archive = type('Stock', (), {'files': {}})()
        got = s.own_tunnel(files, s.PASSAGE_DIR + 'passage_02/', 'st021', archive, quiet)
        (name, model), = s.fpk_read(got[new + '#Win/passage_st021.fpk'])
        self.assertEqual(name, root + 'passage_st021/scenes/t.fmdl')
        self.assertEqual(sorted((f, n) for f, n, *_ in s.fmdl_textures(model)),
                         [(root + 'common/sourceimages/', 'c_bsm.tga'), (root + 'passage_st021/sourceimages/tga/', 'a_bsm.tga'),
                          (root + 'passage_st021/sourceimages/tga/', 'b_bsm.tga')])
        want = [t.replace('passage_01', 'passage_st021') for t in lights]
        (name, fox), = s.fpk_read(got[new + '#Win/light_config.fpkd'])
        self.assertEqual((name, fox), (want[1], scene(want)))
        self.assertEqual(s.fpk_read(got[new + '#Win/light_config.fpk']), [(want[0], b'lpsh')])

    def test_tunnel_scenes(self):
        def fdc(text):
            return s.bundle_write([('x', text)])
        places = fdc(b'cpk_dat/common/demo/fixdemoobj/passage/passage_st004/passage_st004.fpk')
        scenes = {'ent_007_passage01_cmn_cam.fdc': fdc(b'1'), 'ent_007_passage02_cmn_pl.fdc': fdc(b'2'),
                  'ent_007_passage02_cmn_judge.fdc': places, 'ent_001_view_st000_cam1.fdc': fdc(b'3')}
        mine = {k: scenes[k] for k in ('ent_007_passage01_cmn_cam.fdc', 'ent_007_passage02_cmn_pl.fdc')}
        self.assertEqual(s.tunnel_scenes(scenes), {**mine, 'ent_007_passage02_cmn_cam.fdc': fdc(b'1')})
        game = {s.SCENE_DIR + 'ent_007_passage02_cmn_cam.fdc': fdc(b'game')}
        self.assertEqual(s.tunnel_scenes(scenes, game.get), {**mine, 'ent_007_passage02_cmn_cam.fdc': fdc(b'game')})

    def test_tunnel_in_an_add_on_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            keep = [s.PASSAGE_DIR + 'passage_02/#Win/passage_02.fpk', s.PASSAGE_DIR + 'passage_jj002/a.ftex',
                    s.SCENE_DIR + 'ent_007_passage02_mob.fdc']
            for rel in ['Tunnel/Global/' + k for k in keep + [s.SCENE_DIR + 'old/ent_007_passage02_mob.fdc', 'Asset/seat.bin']] \
                    + ['Aerial/021/' + s.SCENE_DIR + 'ent_007_passage01_mob.fdc', 'Seats/Global/Asset/seat.bin']:
                p = Path(tmp) / 'AddOn' / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(b'x')
            self.assertEqual(sorted(s.addon_tunnel(tmp)), sorted(keep))
            turf = Path(tmp) / 'AddOn/Turf/Global/Asset/model/bg/common/pitch/turf.ftex'
            turf.parent.mkdir(parents=True)
            turf.write_bytes(b'green')
            self.assertEqual(s.addon_shared(tmp), {'Asset/model/bg/common/pitch/turf.ftex': b'green'})


def later_table(scenes):
    """A later game's table_ent.bin of {scene: [(files, conditions)]}; a condition is type << 8 | value."""
    rows = [r for rs in scenes.values() for r in rs]
    text = list(scenes) + [f for files, _ in rows for f in files + [b''] * (10 - len(files))]
    b, at = [1, len(scenes)], 0
    for rs in scenes.values():
        b += [at, len(rs)]
        at += len(rs)
    for _, conditions in rows:
        b += [(x & 255) << 8 | x >> 8 for x in conditions] + [0] * (10 - len(conditions))
    ends = [sum(map(len, text[:i + 1])) for i in range(len(text))]
    head = [0, len(text), 1, 0, len(b), 0, 0, 0, 60, 0, 0, 60 + 4 * len(ends), 0, 60 + 4 * len(ends) + 2 * len(b), 0]
    return struct.pack('<15I', *head) + struct.pack(f'<{len(ends)}I', *ends) + struct.pack(f'<{len(b)}H', *b) + b''.join(text)


def led_model(level, parameter='SelfColorIntensity'):
    """A model with one material: one texture slot, then one parameter."""
    names = ['', 'ad_led', 'Base_Tex_SRGB', parameter]
    text, records = b'', b''
    for n in names:
        records += struct.pack('<HHI', 3, len(n), len(text))
        text += n.encode() + b'\0'
    blocks = [(4, 1, struct.pack('<HHHBBHHI', 1, 0, 0, 1, 1, 0, 1, 0)), (7, 2, struct.pack('<4H', 2, 0, 3, 1)), (12, 4, records)]
    values, table, body = struct.pack('<8f', level, 0, 0, 0, level, 0, 0, 0), b'', b''
    for b, n, data in blocks:
        table += struct.pack('<HHI', b, n, len(body))
        body += data + bytes(-len(data) % 16)
    table += struct.pack('<6I', 0, 0, len(values), 3, len(values), len(text))
    start = 0x40 + len(table)
    head = b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0, 0)
    head += struct.pack('<6I', 3, 2, start, len(body), start + len(body), len(values + text))
    return head.ljust(0x40, b'\0') + table + body + values + text


class LedBoards(unittest.TestCase):
    def test_brightness_comes_down_to_this_games(self):
        bright = led_model(85000.0)
        at = bright.index(struct.pack('<f', 85000.0)) + 16          # the second value is the parameter's
        self.assertEqual(s.fmdl_leds(bright), bright[:at] + struct.pack('<f', 10000.0) + bright[at + 4:])

    def test_others_stay(self):
        self.assertIsNone(s.fmdl_leds(led_model(5000.0)))
        self.assertIsNone(s.fmdl_leds(led_model(85000.0, 'ScaleUParam')))
        self.assertIsNone(s.fmdl_leds(fmdl()))

    def test_only_advertising_boards(self):
        files = {f'Asset/model/bg/st009/{p}': package([('/Assets/a.fmdl', led_model(50000.0))])
                 for p in ('ad/#Win/ad_st009_cl.fpk', 'tv/#Win/tv_st009.fpk')}
        was = dict(files)
        s.fit_models(files, 'st009', quiet)
        self.assertEqual([k for k in files if files[k] != was[k]], ['Asset/model/bg/st009/ad/#Win/ad_st009_cl.fpk'])


def glow_model(materials):
    """A model with a material per (variant, surface picture, glowing picture, brightness)."""
    names, links, mats, pairs, values = [''], [], [], [], []
    tex = sorted({t for _, a, b, _ in materials for t in (a, b)})

    def index(n):
        if n not in names:
            names.append(n)
        return names.index(n)
    for i, (variant, base, glow, level) in enumerate(materials):
        pairs.append((index('fox_3ddf_ggx'), index(variant)))
        mats.append(struct.pack('<HHHBBHHI', index(f'm{i}'), 0, i, 2, 2, len(links), len(links) + 2, 0))
        links += [(index('Base_Tex_SRGB'), tex.index(base)), (index('EmissiveMap_Tex_LIN'), tex.index(glow)),
                  (index('MatParamIndex_0'), len(values)), (index('EmissiveIntensity'), len(values) + 1)]
        values += [(47, 0, 0, 0), (level, 0, 0, 0)]
    pictures = [(index(t), index('/Assets/t/')) for t in tex]
    u16 = lambda rows: b''.join(struct.pack('<HH', *r) for r in rows)
    text, records = b'', b''
    for n in names:
        records += struct.pack('<HHI', 3, len(n), len(text))
        text += n.encode() + b'\0'
    blocks = [(4, len(mats), b''.join(mats)), (6, len(pictures), u16(pictures)), (7, len(links), u16(links)),
              (8, len(pairs), u16(pairs)), (12, len(names), records)]
    table, body, tail = b'', b'', b''
    for b, n, data in blocks:
        table += struct.pack('<HHI', b, n, len(body))
        body += data + bytes(-len(data) % 16)
    for b, data in ((0, b''.join(struct.pack('<4f', *v) for v in values)), (2, b'\x11' * 32), (3, text)):
        table += struct.pack('<3I', b, len(tail), len(data))
        tail += data
    start = 0x40 + len(table)
    start += -start % 16
    head = b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0, 0)
    head += struct.pack('<6I', len(blocks), 3, start, len(body), start + len(body), len(tail))
    return (head.ljust(0x40, b'\0') + table).ljust(start, b'\0') + body + tail


def looks(m):
    """[(variant, {slot: picture}, {parameter: value})] of a model's materials."""
    b = s.fmdl_blocks(m)
    n0, n1, _, _, start1, _ = struct.unpack_from('<6I', m, 0x20)
    rows = {k: start1 + o for k, o, _ in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1])}
    two = lambda block, i: struct.unpack_from('<HH', m, b[block][1] + 4 * i)

    def name(i):
        _, size, off = struct.unpack_from('<HHI', m, b[12][1] + 8 * i)
        return m[rows[3] + off:rows[3] + off + size].decode()
    out = []
    for i in range(b[4][0]):
        shader, nt, np, ft, fp = struct.unpack_from('<HBBHH', m, b[4][1] + 16 * i + 4)
        out.append((name(two(8, shader)[1]), {name(a): name(two(6, v)[0]) for a, v in (two(7, k) for k in range(ft, ft + nt))},
                    {name(a): struct.unpack_from('<4f', m, rows[0] + 16 * v) for a, v in (two(7, k) for k in range(fp, fp + np))}))
    return out


class Glow(unittest.TestCase):
    """Screens, lit windows and lamps of the later games: this game has no material that glows on top."""
    def lit(self, picture, level):
        return ('fox3DFW_Constant', {'Mask_Tex_LIN': picture}, {'SelfColor': (1, 1, 1, 1), 'SelfColorIntensity': (level, 0, 0, 0)})

    def test_boards_and_windows_light_up(self):
        m = glow_model([(s.GLOW_SCROLL, 'ring', 'ring', 700), (s.GLOW, 'wall', 'window', 300), ('fox3DDF_GGX', 'stone', 'stone', 9)])
        new = s.fmdl_glow(m)
        self.assertEqual(looks(new), [self.lit('ring', 700), self.lit('window', 300), looks(m)[2]])
        self.assertIn(b'\x11' * 32, new)
        self.assertIsNone(s.fmdl_glow(new))

    def test_pitch_seen_from_the_air_shows_its_grass(self):
        m = glow_model([('pes3DDF_Pitch2020', 'masks', 'grass', 1), ('fox3DDF_GGX', 'stone', 'glow', 1)])
        self.assertIsNone(s.fmdl_far_pitch(m))
        m = m.replace(b'EmissiveMap_Tex_LIN', b'Base_Tex_2_SRGB\0\0\0\0')
        at = m.index(struct.pack('<HHI', 3, 19, m.index(b'Base_Tex_2_SRGB') - struct.unpack_from('<I', m, 0x30)[0] - 2 * 2 * 16 - 32))
        m = m[:at + 2] + struct.pack('<H', 15) + m[at + 4:]
        new = s.fmdl_far_pitch(m)
        self.assertEqual([x[1]['Base_Tex_SRGB'] for x in looks(new)], ['grass', 'stone'])
        self.assertEqual(looks(s.fmdl_shaders(new)[0])[0][0], 'fox3DDF_Blin')

    def test_moving_lamps_become_a_surface(self):
        m = glow_model([(s.GLOW_SCROLL, 'cars', 'lamps', 5000)])
        self.assertIsNone(s.fmdl_glow(m))
        self.assertEqual(looks(s.fmdl_shaders(m)[0])[0][0], 'fox3DDF_GGX_LNM')

    def test_models_without_materials_stay(self):
        for m in (fmdl(), led_model(1.0), prop_model()):
            self.assertIsNone(s.fmdl_glow(m))

    def test_glass_and_layers_of_the_latest_games(self):
        for variant, pair in (('pes3DFW_Glass3', ('fox_3dfw_glass_commonref', 'fox3DFW_Glass_CommonRef_LNM')),
                              ('pes3DFW_Glass3_NrmUV', ('fox_3dfw_glass_commonref', 'fox3DFW_Glass_CommonRef_LNM')),
                              ('pes3DFW_Glass2_ShadowLayer_ShadowUV', ('pes_3dfw_glass', 'pes3DFW_Glass_LNM')),
                              ('fox3DDF_GGX_LayerMul', ('fox_3ddf_layer', 'fox3DDF_Blin_LayerMul_LNM')),
                              ('fox3DDF_GGX_LayerBl_MaskUV', ('fox_3ddf_layer_maskuv', 'fox3DDF_Blin_LayerBl_MaskUV_LNM')),
                              ('fox3DDF_GGX_LayerBl_SubNorm_MaskUV', ('fox_3ddf_layer_subnorm_maskuv', 'fox3DDF_Blin_LayerBl_SubNorm_MaskUV_LNM')),
                              ('fox3DDF_Blin_Translucent_SubTrm', ('fox_3ddf_translucent', 'fox3DDF_Blin_Translucent_LNM')),
                              ('pes3DDC_Adjust_100_GGX', ('pes_3ddc_adjust', 'pes3DDC_Adjust_100_LNM'))):
            new, unknown = s.fmdl_shaders(fmdl(('family', variant)))
            self.assertEqual((shader_names(new), unknown), (pair, set()))

    def test_layers_on_the_ground(self):
        """Rain and snow lie in models of their own. The rain's material has another name here; snow would lie
        in every match."""
        home = 'Asset/model/bg/st009/#Win/st009.fpk'
        rain, snow = fmdl(('pes_3ddc_puddle_ggx', 'pes3DDC_Puddle_GGX')), fmdl(('fox_3ddc_ggx_alphamask', 'fox3DDC_GGX_AlphaMask'))
        files, log = {home: package([('/a/center1_rain.fmdl', rain), ('/a/center1_snow.fmdl', snow)])}, []
        s.fit_models(files, 'st009', log.append)
        got = dict(s.fpk_read(files[home]))
        self.assertEqual(shader_names(got['/a/center1_rain.fmdl']), ('pes_3ddc_puddle', 'pes3DDC_Puddle_LNM'))
        indices = lambda m: section1(m, 2)[32:44]
        self.assertTrue(any(indices(got['/a/center1_rain.fmdl'])))
        self.assertFalse(any(indices(got['/a/center1_snow.fmdl'])))
        self.assertFalse([x for x in log if 'no known' in x])

    def test_every_package_and_unknown_shaders_are_named(self):
        key, log = 'Asset/model/bg/st009/ad/#Win/ad_st009_cl.fpk', []
        files = {key: package([('/Assets/a.fmdl', glow_model([(s.GLOW_SCROLL, 'a', 'a', 700), ('fox3DDF_New', 'a', 'a', 1)]))])}
        s.fit_models(files, 'st009', log.append)
        self.assertEqual(looks(s.fpk_read(files[key])[0][1])[0], self.lit('a', 700))
        self.assertTrue(any('fox3DDF_New' in x for x in log))


class Aerial(unittest.TestCase):
    """The aerial opening of packs that bring one: rows for st002 in their table, cameras, surroundings."""
    CAM, LIGHT, AROUND = (b'ent_001_aerial_st002_cam_df.fdc', b'ent_001_aerial_st002_env_df.fdc', b'ent_obj_stadiumbg_st002_df.fdc')
    BG = 'common/demo/fixdemoobj/st004_bg/'
    INNER = '/Assets/pes16/demo/fixdemoobj/st007_bg/'        # as in real packs: not the folder it is in

    class Stock:
        files = {s.AROUND_DIR + 'st002_bg/#win/st002_h_star001.fpk': b''}

        def find(self, name):
            return None

    def fdc(self, name, tracks):
        return s.bundle_write([(f'cpk_dat/{s.SCENE_DIR}{name.decode()}', s.scene_write(tracks))])

    def thing(self, path):
        return 5, bytes(32) + path.encode().ljust(128, b'\0') + bytes(284)

    def pack(self, stadium=9):
        bg, light = f'cpk_dat/{self.BG}', bytes(156)
        return {
            s.TABLE: later_table({b'ENT_001_CMN': [([self.CAM, self.LIGHT, self.AROUND], [0x1200, 0x100 | stadium])]}),
            s.SCENE_DIR + self.CAM.decode(): self.fdc(self.CAM, [(1, light), (6, bytes(284))]),
            s.SCENE_DIR + self.AROUND.decode(): self.fdc(self.AROUND, [
                self.thing(bg + 'st004_bg_all.fpk'), self.thing(bg + 'st002_h_star001.fpk'), self.thing(bg + 'gone.fpk'), self.thing('')]),
            self.BG + '#Win/st004_bg_all.fpk': package([(self.INNER + 'a.fmdl', fmdl())]),
            self.BG + '#Win/st004_bg_all.fpkd': package([(self.INNER + 'a.fox2', scene([self.INNER + 'a.fmdl', self.INNER + 'b.fmdl']))]),
            self.BG + '#Win/gone.fpk': bytes(48), self.BG + '#Win/gone.fpkd': bytes(48)}

    def test_rows_of_a_later_table(self):
        rows = {b'A': [([b'x', b'y'], [0x1200, 0x100])], b'B': [([b'z'], [0x109]), ([b'w'], [0x1201, 0x115])]}
        self.assertEqual(s.later_rows(later_table(rows)), [(b'A', [b'x', b'y'], [0x1200, 0x100]), (b'B', [b'z'], [0x109]),
                                                           (b'B', [b'w'], [0x1201, 0x115])])

    def test_the_packs_own_set(self):
        out, swap = s.own_aerial(self.pack(), 'st009', self.Stock, self.Stock(), quiet)
        self.assertEqual(swap, {f: f.replace(b'st002', b'st009') for f in (self.CAM, self.AROUND)})
        inner = self.INNER.replace('st007', 'st009')
        self.assertEqual([n for n, _ in s.fpk_read(out[s.AROUND_DIR + 'st009_bg/#Win/st009_bg_all.fpk'])], [inner + 'a.fmdl', inner + 'b.fmdl'])

        def tracks(name):
            return s.scene_read(s.bundle_read(out[s.SCENE_DIR + name.replace(b'st002', b'st009').decode()])[0][1])
        # an empty package and one that is nowhere are not waited for; the game's own is used where the pack has none
        self.assertEqual([t[s.ITEM_PATH:].split(b'\0')[0].decode().rsplit('fixdemoobj/')[-1] for _, t in tracks(self.AROUND)],
                         ['st009_bg/st009_bg_all.xml', 'st002_bg/st002_h_star001.xml'])
        self.assertEqual([k for k, _ in tracks(self.CAM)], [6])

    def test_shared_pictures_come_along(self):
        """Folders this game may lack pictures of: copied when the pack or the later game has them all."""
        pack, grass = self.pack(), '/Assets/pes16/model/bg/common/pitch/'
        pack[self.BG + '#Win/st004_bg_all.fpk'] = package([(self.INNER + 'a.fmdl', prop_model(textures=[
            (grass, 'turf.tga'), ('/Assets/pes16/model/bg/common/other/', 'gone.tga')]))])
        pack[self.BG + '#Win/st004_bg_all.fpkd'] = package([(self.INNER + 'a.fox2', scene([self.INNER + 'a.fmdl']))])
        pack['Asset/model/bg/common/pitch/#windx11/turf.ftex'] = b'picture'
        with patch.object(s, 'normalise', lambda d: d), patch.object(s, 'add_mips', lambda d: d), \
                patch.object(s, 'ftex_info', lambda d: (4,)):
            out, _ = s.own_aerial(pack, 'st009', self.Stock, self.Stock(), quiet)
        home = 'demo/fixdemoobj/st009_bg/sourceimages/common/pitch/'
        self.assertEqual(out[f'common/{home}#windx11/turf.ftex'], b'picture')
        model = s.fpk_read(out[s.AROUND_DIR + 'st009_bg/#Win/st009_bg_all.fpk'])[0][1]
        self.assertEqual(sorted(t[0] for t in s.fmdl_textures(model)), ['/Assets/pes16/' + home, '/Assets/pes16/model/bg/common/other/'])

    def test_none_without_a_row_that_plays_it(self):
        pack = self.pack(stadium=2)                     # the later game's own row for another stadium
        self.assertEqual(s.own_aerial(pack, 'st009', self.Stock, self.Stock(), quiet), ({}, {}))
        del pack[s.TABLE]                               # Stamford Bridge: no table at all
        self.assertEqual(s.own_aerial(pack, 'st009', self.Stock, self.Stock(), quiet), ({}, {}))

    def crowd_pack(self):
        """Anfield: no table; the scene for the people of every opening names the surroundings."""
        pack = self.pack()
        del pack[s.TABLE], pack[s.SCENE_DIR + self.CAM.decode()], pack[s.SCENE_DIR + self.AROUND.decode()]
        for crowd, camera, _ in s.AROUND_IN_CROWD:
            pack[s.SCENE_DIR + crowd] = self.fdc(crowd.encode(), [self.thing(f'cpk_dat/{self.BG}st004_bg_all.fpk')])
            pack[s.SCENE_DIR + camera] = self.fdc(camera.encode(), [(1, bytes(156)), (6, bytes(284))])
        return pack

    def test_surroundings_named_by_the_crowd_scene(self):
        out, swap = s.own_aerial(self.crowd_pack(), 'st009', self.Stock, self.Stock(), quiet)
        self.assertEqual(swap, {
            **{b'ent_obj_stadiumbg_st002_%s.fdc' % w: b'ent_obj_stadiumbg_st009.fdc' for w in (b'df', b'dr', b'nf')},
            **{b'ent_001_aerial_st002_cam_%s.fdc' % w: b'ent_001_aerial_st009_cam_nf.fdc' for w in (b'df', b'nf')},
            **{b'ent_020_st002_cam_aerial_%s.fdc' % w: b'ent_020_st009_cam_aerial_nf.fdc' for w in (b'df', b'nf')}})
        kinds = lambda name: [k for k, _ in s.scene_read(s.bundle_read(out[s.SCENE_DIR + name])[0][1])]
        self.assertEqual(kinds('ent_obj_stadiumbg_st009.fdc'), [5])
        self.assertEqual(kinds('ent_001_aerial_st009_cam_nf.fdc'), [6])         # its light goes
        self.assertIn(s.AROUND_DIR + 'st009_bg/#Win/st009_bg_all.fpk', out)

    def test_only_pictures_of_the_folder_get_its_new_name(self):
        """A picture in the stadium's own folder may carry the surroundings' number in its name."""
        pack, stadium = self.pack(), '/Assets/pes16/model/bg/st009/sourceimages/tga/'
        here = self.INNER + 'sourceimages/tga/'
        pack[self.BG + '#Win/st004_bg_all.fpk'] = package([(self.INNER + 'a.fmdl', prop_model(textures=[
            (stadium, 'st007_bg_house.tga'), (here, 'st007_bg_tree.tga')]))])
        pack[self.BG + '#Win/st004_bg_all.fpkd'] = package([(self.INNER + 'a.fox2', scene([self.INNER + 'a.fmdl']))])
        pack['common' + here[len('/Assets/pes16'):] + '#windx11/st007_bg_tree.ftex'] = b'picture'    # not in the package's folder
        with patch.object(s, 'normalise', lambda d: d), patch.object(s, 'add_mips', lambda d: d):
            out, _ = s.own_aerial(pack, 'st009', self.Stock, self.Stock(), quiet)
        model = s.fpk_read(out[s.AROUND_DIR + 'st009_bg/#Win/st009_bg_all.fpk'])[0][1]
        new = here.replace('st007', 'st009')
        self.assertEqual({t[:2] for t in s.fmdl_textures(model)}, {(stadium, 'st007_bg_house.tga'), (new, 'st009_bg_tree.tga')})
        self.assertEqual(out['common' + new[len('/Assets/pes16'):] + '#windx11/st009_bg_tree.ftex'], b'picture')

    def test_second_aerial_shot(self):
        row = WalkOut.row
        stock = row(self, 0, [b'ent_020_st002_cam_aerial_nf.fdc', self.AROUND], 0x1200, 0x102)
        swap = {self.AROUND: b'around'}
        self.assertEqual(s.aerial_scenes([stock], 9, swap), [stock])            # the pack has no such camera
        swap[b'ent_020_st002_cam_aerial_nf.fdc'] = b'again'
        self.assertEqual(s.aerial_scenes([stock], 9, swap), [stock, row(self, 0, [b'again', b'around'], 0x1200, 0x109)])

    def test_rows_for_the_stadium(self):
        row = WalkOut.row
        view, own = row(self, 0, [b'view'], 0x1200, 0x100), row(self, 0, [b'mine'], 0x1200, 0x109)
        stock = row(self, 0, [self.CAM, self.LIGHT, self.AROUND], 0x1200, 0x102)
        other, wait = row(self, 0, [self.CAM, self.LIGHT], 0x1201, 0x102), row(self, 1, [b'wait', self.AROUND], 0x1200, 0x102)
        got = s.aerial_scenes([view, own, stock, other, wait], 9, {self.CAM: b'cam', self.AROUND: b'around'})
        self.assertEqual(got, [view, stock, row(self, 0, [b'cam', self.LIGHT, b'around'], 0x1200, 0x109), other, wait])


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

    def test_marked_shares_lose_their_mark(self):
        # Football Life adds 2 or 4 to the share of some seats; as a share that ran past a list (guest 0x1e3c516).
        got = s.crowd_ends(self.layout(4, 0, [2.9, 0.2, 4.957, 0.1], [2.05, 0.5, 5.0, 0.2]))
        self.check(got, 4, [0.9, 0.2, 0.957, 0.1], [0.05, 0.5, 1.0, 0.2])

    def test_marked_flag_seats(self):
        # The waving flags have their own file in the same layout; the crash at guest 0x1e3c516 read this one.
        marked = self.layout(4, 0, [0.9, 0.2, 4.957, 0.1], [0.5, 0.5, 2.9, 0.2])
        other_kind = struct.pack('<4I', 0x30, 0x34, 0x38, 0x3c) + bytes(64)       # as in this game's st050
        key = 'bg/standsflag/#Win/flagarea_st062.fpk'
        other = {key: package([('/Assets/flagarea.bin', marked), ('/Assets/b/flagarea.bin', other_kind)])}
        s.fit_crowd(other, 'st062', quiet)
        got = [d for _, d in s.fpk_read(other[key])]
        self.check(got[0], 4, [0.9, 0.2, 0.957, 0.1], [0.5, 0.5, 0.9, 0.2])
        self.assertEqual(got[1], other_kind)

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

    def test_which_ones_the_game_takes_as_they_are(self):
        """--own-textures, with patch P-006: odd sides are mended by Sidest; not the colour tables of format 12."""
        self.assertTrue(all(s.plays_as_is(self.ftex(f, 8, 4, [bytes(32)])) for f in (0, 2, 3, 4, 9, 11)))
        self.assertTrue(s.plays_as_is(self.ftex(11, 12, 4, [bytes(48)])))
        self.assertFalse(s.plays_as_is(self.ftex(12, 8, 4, [bytes(32)])))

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


FLAT = struct.pack('<8e', 0, 1, 0, 1, 1, 0, 0, 1)       # normal, tangent


def grass_place(x, z):
    return struct.pack('<2f', .5 + .00715 * x, .5 + .01267 * z)


def pitch_model(grass, shader='pes3DDF_Turf5_LNM', lines=((0, .01, 0), (1, .01, 0), (0, .01, 1))):
    """A pitch of two meshes as this game has them: grass (the triangles given), then lines."""
    names, text, records = ['', shader, 'fox3DDC_Blin_LNM'], b'', b''
    for n in names:
        records += struct.pack('<HHI', 3, len(n), len(text))
        text += n.encode() + b'\0'
    corners = [p for t in grass for p in t]
    fit = lambda b: b + bytes(-len(b) % 16)    # noqa: E731
    pos = fit(b''.join(struct.pack('<3f', *p) for p in corners))
    rest = fit(b''.join(FLAT + grass_place(x, z) for x, _, z in corners))
    index = fit(struct.pack(f'<{len(corners)}H', *range(len(corners))))
    streams = [(0, 1, 12, 0, 0), (1, 2, 24, 1, 0), (1, 1, 24, 3, 0), (0, 1, 12, 0, len(pos)), (1, 2, 20, 1, len(rest))]
    buffers = [pos + b''.join(struct.pack('<3f', *p) for p in lines) + bytes(12), rest + b'\x77' * 64, index + struct.pack('<3H', 0, 1, 2) + bytes(10)]
    rows, off = b'', 0
    for kind, data in zip((0, 0, 1), buffers):
        rows += struct.pack('<4I', kind, len(data), off, 0)
        off += len(data)
    blocks = {
        3: b''.join(struct.pack('<4x4H4xIIQ16x', i, i, 0, n, first, n, i * 2)
                    for i, (n, first) in enumerate(((len(corners), 0), (3, len(index) // 2)))),
        4: b''.join(struct.pack('<HHHBBHHI', 0, 0, i, 0, 0, 0, 0, 0) for i in range(2)), 8: struct.pack('<4H', 0, 1, 0, 2),
        9: struct.pack('<2BxxHH', 3, 4, 0, 0) + struct.pack('<2BxxHH', 2, 4, 3, 4),
        10: b''.join(struct.pack('<4BI', *x) for x in streams), 12: records, 13: struct.pack('<8f', 60, 0, 40, 1, -60, 0, -40, 1),
        14: rows, 16: struct.pack('<I3f', 2, 1, 1, 1),
        17: struct.pack('<8I', 0, len(corners), 0, len(corners), 0, 3, 0, 3)}
    counts = {3: 2, 4: 2, 8: 2, 9: 2, 10: 5, 12: 3, 13: 1, 14: 3, 16: 1, 17: 4}
    table, body = b'', b''
    for b, data in blocks.items():
        table += struct.pack('<HHI', b, counts[b], len(body))
        body += fit(data)
    tail = b''.join(buffers)
    table += struct.pack('<6I', 2, 0, len(tail), 3, len(tail), len(text))
    start = 0x40 + len(table) + -(0x40 + len(table)) % 16
    head = b'FMDL' + struct.pack('<fQQQ', 2.03, 0x40, 0, 0)
    head += struct.pack('<6I', len(blocks), 2, start, len(body), start + len(body), len(tail + text))
    return (head.ljust(0x40, b'\0') + table).ljust(start, b'\0') + body + tail + text


def square(x, z, y=0.):
    """Two triangles from -x, -z to x, z."""
    a, b, c, d = (-x, y, -z), (-x, y, z), (x, y, z), (x, y, -z)
    return [(a, b, c), (a, c, d)]


class PitchShape(unittest.TestCase):
    def test_grass_gets_the_shape_and_lines_stay(self):
        stock, want = pitch_model(square(58, 40)), square(50, 30, -.25) + [((50., 0., 0.), (50., 0., 10.), (56., 0., 0.))]
        new = s.fmdl_pitch(stock, want)
        self.assertEqual(s.fmdl_grass(new), (want, [0]))
        points = list(dict.fromkeys(p for t in want for p in t))
        b, data = s.fmdl_blocks(new), section1(new, 2)
        rows = list(struct.iter_unpack('<4I', new[b[14][1]:b[14][1] + 48]))
        self.assertEqual(data[rows[1][2]:rows[1][2] + 24 * len(points)], b''.join(FLAT + grass_place(x, z) for x, _, z in points))
        # the lines: same points, other vertex data and triangle, all at their new places
        p, v = (struct.unpack_from('<I', new, b[10][1] + 8 * i + 4)[0] for i in (3, 4))
        self.assertEqual(struct.unpack_from('<9f', data, p), struct.unpack('<9f', struct.pack('<9f', 0, .01, 0, 1, .01, 0, 0, .01, 1)))
        self.assertEqual(data[rows[1][2] + v:rows[1][2] + v + 64], b'\x77' * 64)
        first, count = struct.unpack_from('<2I', new, b[3][1] + 0x30 + 16)
        self.assertEqual(struct.unpack_from(f'<{count}H', data, rows[2][2] + 2 * first), (0, 1, 2))
        self.assertEqual(section1(new, 3), section1(stock, 3))
        self.assertEqual(list(struct.iter_unpack('<2I', new[b[17][1]:b[17][1] + 32])), [(0, 9), (0, 9), (0, 3), (0, 3)])
        self.assertEqual([round(v, 2) for v in s.fmdl_reach(new)], [56, 34.08, 52.95, 34.08])     # never less than the lines

    def test_triangles_turned_over_are_turned_back(self):
        stock = pitch_model(square(58, 40))
        self.assertEqual(s.fmdl_grass(s.fmdl_pitch(stock, [t[::-1] for t in square(50, 30)]))[0], square(50, 30))

    def test_another_layout_is_refused(self):
        self.assertIsNone(s.fmdl_pitch(pitch_model(square(58, 40), 'fox3DDF_Blin'), square(50, 30)))
        self.assertIsNone(s.fmdl_pitch(pitch_model(square(58, 40)), []))

    def test_split_keeps_surface_and_joins(self):
        got = s.split_triangles(square(57, 38), 5)
        self.assertLessEqual(max(math.dist(t[i], t[i - 1]) for t in got for i in range(3)), 5)
        self.assertAlmostEqual(sum(abs((b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])) / 2 for a, b, c in got), 4 * 57 * 38)
        sides = collections.Counter(frozenset((t[i], t[i - 1])) for t in got for i in range(3))
        alone = [p for p, n in sides.items() if n == 1]         # only the outer edge may have one triangle
        self.assertTrue(all(any(len({p[k] for p in pair}) == 1 and abs(next(iter(pair))[k]) == v for k, v in ((0, 57), (2, 38)))
                            for pair in alone))
        self.assertLessEqual(max(sides.values()), 2)

    def test_package(self):
        key = 'Asset/model/bg/st009/pitch/#Win/pitch_st009.fpk'
        pack = {key: package([('/Assets/p.fmdl', pitch_model(square(50, 30), 'pes3DDF_Pitch2020'))])}
        tris = s.pack_grass(pack, 'st009')
        self.assertEqual(tris, square(50, 30))
        game = {key: package([('/Assets/p.fmdl', pitch_model(square(58, 40)))])}
        s.shape_pitch(game, 'st009', tris, quiet)
        self.assertEqual(max(p[0] for t in s.pack_grass(game, 'st009') for p in t), 50)
        self.assertEqual(s.pack_grass({}, 'st009'), [])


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


class Cores(unittest.TestCase):
    def test_the_order_is_kept(self):
        """The largest textures are handed out first, to several processes."""
        datas = [bytes([i]) * (i % 5 + 1) * 600_000 for i in range(20)]
        with patch.object(s, 'ftex_info', lambda d: (4, 4, 4, 1)), patch.object(s, 'normalise', zlib.crc32):
            self.assertEqual(s.normalise_all(datas), [zlib.crc32(d) for d in datas])
            self.assertEqual(s.normalise_all(datas[:2]), [zlib.crc32(d) for d in datas[:2]])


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

    def test_a_model_without_meshes_counts_as_missing(self):
        """Anfield hides center2, center3, left3 and right3 with one: the game crashed at guest 0x1a07e07."""
        hidden = bytearray(fmdl())
        blocks = struct.unpack_from('<I', hidden, 0x20)[0]
        at = next(o for o in range(0x40, 0x40 + 8 * blocks, 8) if struct.unpack_from('<H', hidden, o)[0] == 3)
        struct.pack_into('<H', hidden, at + 2, 0)
        want = [SCENES + n + '.fmdl' for n in ('center1', 'center2')]
        other = {PKG: package([(want[0], fmdl()), (want[1], bytes(hidden))]), PKG + 'd': package([('/Assets/st009.fox2', scene(want))])}
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual(dict(s.fpk_read(other[PKG]))[want[1]], s.fmdl_invisible(fmdl()))
        # a package with nothing else borrows from the stadium's others
        side = 'Asset/model/bg/st009/tv/#Win/tv_st009.fpk'
        other = {PKG: package([(want[0], fmdl())]), PKG + 'd': package([('/Assets/st009.fox2', scene(want[:1]))]),
                 side: package([(want[1], bytes(hidden))]), side + 'd': package([('/Assets/tv.fox2', scene(want[1:]))])}
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual(s.fpk_read(other[side]), [(want[1], s.fmdl_invisible(fmdl()))])

    def test_stand_ins_are_small(self):
        """Etihad's 24 stand-ins were copies of a 3 MB model."""
        points = [(k, 0, 0) for k in range(900)]
        real = thin_model([(points, [(k, k + 1, k + 2) for k in range(0, 900, 3)])], ('fox_3ddf_ggx', 'fox3DDF_GGX'))
        want = [SCENES + n + '.fmdl' for n in ('center1', 'center2')]
        other = {PKG: package([(want[0], real)]), PKG + 'd': package([('/Assets/st009.fox2', scene(want))])}
        s.fill_missing_models(other, 'st009', quiet)
        files = dict(s.fpk_read(other[PKG]))
        self.assertEqual(files[want[0]], real)
        self.assertLess(len(files[want[1]]), 1200)

    def test_mesh_group_that_is_not_there(self):
        """Etihad's ground names group 19 of 1."""
        m = bytearray(fmdl())
        blocks = struct.unpack_from("<I", m, 0x20)[0]
        row = next(o for o in range(0x40, 0x40 + 8 * blocks, 8) if struct.unpack_from('<H', m, o)[0] == 16)
        struct.pack_into('<2H', m, row, 1, 1)           # the fixture has no list of groups: one entry
        at = block(m, 2)[1]
        struct.pack_into('<H', m, at + 4, 0)
        struct.pack_into('<H', m, at + 36, 19)
        new = s.fmdl_groups(bytes(m))
        self.assertEqual([struct.unpack_from('<H', new, at + 32 * i + 4)[0] for i in range(2)], [0, 0])
        self.assertIsNone(s.fmdl_groups(new))

    def test_side_scenes_too(self):
        side = 'Asset/model/bg/st009/scarecrow/#Win/scarecrow_st009.fpk'
        other = {side: package([(SCENES + 'a.fmdl', fmdl())]), side + 'd': scene([SCENES + 'a.fmdl', SCENES + 'b.fmdl'])}
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual([n for n, _ in s.fpk_read(other[side])], [SCENES + 'a.fmdl', SCENES + 'b.fmdl'])

    def test_invisible_models_are_placed_once(self):
        """Parc des Princes placed its 23 missing houses and trees 1438 times: 10,000 draws of nothing, 3-5 fps."""
        want = [SCENES + n + '.fmdl' for n in ('floor', 'house')]
        paths = [s.strcode(p.encode()) for p in want]
        text = b''.join(struct.pack('<QI', s.strcode(p.encode()), len(p)) + p.encode() for p in want) + bytes(12)

        def placed(counts):
            ents = b''
            for path, count in zip(paths, counts):
                props = struct.pack('<QBBHHH16xQ8x', 1, s.FILE_PTR, 0, 1, 0x20, 0x30, path)
                props += struct.pack('<QBBHHH16x', s.LOCATORS, 13, 1, count, 0x20, 0x20 + 16 * count) + bytes(range(16)) * count
                size = 0x40 + len(props)
                ents += struct.pack('<3H4sQ8xHQ2H3I12x', 0x40, 0x1a0, 0, b'ent\0', 1, 0, s.MODEL_ARRAY, 2, 0, 0x40, size, size) + props
            return struct.pack('<5I', 0x786f62f2, 53, 2, 0x20 + len(ents), 0x20) + bytes(12) + ents + text

        other = {PKG: package([(want[0], fmdl())]), PKG + 'd': package([('/Assets/a.fox2', placed((5, 7)))])}
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual(s.fpk_read(other[PKG + 'd']), [('/Assets/a.fox2', placed((5, 0)))])     # the real model keeps its places

    def test_complete_package_untouched(self):
        want = [SCENES + 'center1.fmdl']
        other = {PKG: package([(want[0], fmdl())]), PKG + 'd': package([('/Assets/st009.fox2', scene(want))])}
        before = dict(other)
        s.fill_missing_models(other, 'st009', quiet)
        self.assertEqual(other, before)


if __name__ == '__main__':
    unittest.main()
