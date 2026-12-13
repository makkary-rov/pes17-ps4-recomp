# SPDX-License-Identifier: GPL-2.0-or-later
import paths  # noqa: F401  (puts scripts/ on sys.path)
import struct
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest.mock import patch
import fl_kits as k


# ---- fixtures ---------------------------------------------------------------------------------
def utf_table(name, columns, rows):
    """A minimal @UTF table: per-row columns of type u32 (4) or string (0xA)."""
    strings = bytearray(b'<NULL>\0')
    def s(text):
        o = len(strings)
        strings.extend(text.encode() + b'\0')
        return o
    name_off = s(name)
    schema = bytearray()
    for col, typ in columns:
        schema += bytes((0x50 | typ,)) + struct.pack('>I', s(col))
    rowdata = bytearray()
    for r in rows:
        for col, typ in columns:
            v = r[col]
            rowdata += struct.pack('>I', s(v) if typ == 0xA else v)
    rows_off = 24 + len(schema)
    str_off = rows_off + len(rowdata)
    rowlen = 4 * len(columns)
    body = struct.pack('>IIIIHHI', rows_off, str_off, str_off + len(strings), name_off, len(columns), rowlen, len(rows))
    body += schema + rowdata + strings
    return b'@UTF' + struct.pack('>I', len(body)) + body


def cpk(files, dirname=True):
    """A CPK holding files {path: bytes}; dirname=False puts the full path in FileName."""
    content = 0x800
    data, rows, off = bytearray(), [], 0
    for path, blob in files.items():
        d, f = path.rsplit('/', 1)
        row = {'FileOffset': off, 'FileSize': len(blob), 'ExtractSize': len(blob)}
        row.update({'DirName': d, 'FileName': f} if dirname else {'FileName': path})
        rows.append(row)
        data += blob
        off += len(blob)
    cols = ([('DirName', 0xA)] if dirname else []) + [('FileName', 0xA), ('FileOffset', 4), ('FileSize', 4), ('ExtractSize', 4)]
    toc = utf_table('CpkTocInfo', cols, rows)
    toc_off = content + len(data)
    header = utf_table('CpkHeader', [('TocOffset', 4), ('ContentOffset', 4)], [{'TocOffset': toc_off, 'ContentOffset': content}])
    out = bytearray(b'CPK ' + bytes(4) + struct.pack('<Q', len(header)) + header)
    out += bytes(content - len(out)) + data + b'TOC ' + bytes(4) + struct.pack('<Q', len(toc)) + toc
    return bytes(out)


def ftex(fmt, w, h, mips):
    """FTEX 2.03 with one zlib chunk per mip, mips stored smallest first (as the games do)."""
    n = len(mips)
    head = bytearray(b'FTEX' + struct.pack('<f', 2.03) + struct.pack('<3H', fmt, w, h) + bytes(2) + bytes((n,)))
    head += bytes(0x40 - len(head)) + bytes(16 * n)
    out = bytearray(head)
    for lv in reversed(range(n)):
        z = zlib.compress(mips[lv])
        o = len(out)
        out += struct.pack('<HHI', len(z), len(mips[lv]), 8) + z
        struct.pack_into('<3IBBH', out, 0x40 + 16 * lv, o, len(mips[lv]), 8 + len(z), lv, 0, 1)
    return bytes(out)


def solid(w, h, colour):
    return [colour] * (w * h)


def rect(img, w, x0, y0, x1, y1, colour):
    for y in range(y0, y1):
        for x in range(x0, x1):
            img[y * w + x] = colour


def definition(**fields):
    b = bytearray(120)
    for o, v in fields.get('bytes', {}).items():
        b[o] = v
    for part, name in fields.get('slots', {}).items():
        k.set_slot(b, part, name)
    return b


class FakeArchive:
    def __init__(self, name, files):
        self.path = Path(name)
        self.files = {p.lower(): (p, 0, len(d), len(d)) for p, d in files.items()}
        self.blobs = {p.lower(): d for p, d in files.items()}

    def read(self, key):
        return self.blobs[key.lower()]


# ---- tests ------------------------------------------------------------------------------------
class CpkTests(unittest.TestCase):
    def test_archive_lists_and_reads_with_and_without_dirname(self):
        files = {'common/a/x.bin': b'abc', 'Asset/b/#win/y.ftex': b'0123456789'}
        for dirname in (True, False):
            with tempfile.TemporaryDirectory() as tmp:
                p = Path(tmp) / 'a.cpk'
                p.write_bytes(cpk(files, dirname))
                a = k.Archive(p)
                self.assertEqual(sorted(v[0] for v in a.files.values()), sorted(files))
                self.assertEqual(a.read('ASSET/B/#WIN/Y.FTEX'), b'0123456789')

    def test_scrambled_table_is_read(self):
        t = utf_table('T', [('FileName', 0xA)], [{'FileName': 'x.bin'}])
        self.assertEqual(k.utf(k.unscramble(t)), [{'FileName': 'x.bin'}])

    def test_compressed_entry_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / 'a.cpk'
            p.write_bytes(cpk({'d/x.bin': b'abcd'}))
            a = k.Archive(p)
            path, off, size, _ = a.files['d/x.bin']
            a.files['d/x.bin'] = (path, off, size, size + 10)
            with self.assertRaisesRegex(ValueError, 'compressed'):
                a.read('d/x.bin')

    def test_store_priority(self):
        a, b = FakeArchive('a', {'f/x': b'A'}), FakeArchive('b', {'f/x': b'B'})
        self.assertEqual(k.Store([a, b], later=True).read('f/x'), b'B')
        self.assertEqual(k.Store([a, b], later=False).read('f/x'), b'A')
        self.assertIsNone(k.Store([a], later=True).find('f/y'))


class FormatTests(unittest.TestCase):
    def test_wesys_round_trip_keeps_prefix(self):
        template = b'\x05\x10\xd1WESYS' + struct.pack('<II', 3, 3) + zlib.compress(b'old')
        packed = k.wesys_pack(template, b'new data')
        self.assertEqual(packed[:3], b'\x05\x10\xd1')
        self.assertEqual(k.wesys_unpack(packed), b'new data')
        self.assertEqual(struct.unpack('<II', packed[8:16]), (len(packed) - 16, 8))

    def test_bundle_entries(self):
        raw = bytearray(struct.pack('<II', 2, 8))
        raw += struct.pack('<3I', 32, 4, 40) + struct.pack('<3I', 36, 4, 46)
        raw += b'aaaabbbb' + b'x.bin\0' + b'y.bin\0'
        self.assertEqual(k.bundle_entries(bytes(raw)), {'x.bin': (32, 4), 'y.bin': (36, 4)})

    def test_ftex_rebuild_round_trip(self):
        mips = [bytes(range(256)) * 4, bytes(64)]
        d = ftex(4, 16, 16, mips)
        new = [bytes(reversed(mips[0])), b'\x01' * 64]
        r = k.ftex_rebuild(d, new)
        self.assertEqual([k.mip_bytes(r, i) for i in range(2)], new)
        self.assertEqual(r[:0x40], d[:0x40])
        with self.assertRaisesRegex(ValueError, 'template'):
            k.ftex_rebuild(d, [b'short', bytes(64)])

    def test_bc3_round_trip(self):
        img = solid(8, 4, (200, 0, 0, 255))
        rect(img, 8, 4, 0, 8, 4, (255, 255, 255, 0))
        out = k.bc_decode(k.bc3_encode(img, 8, 4), 8, 4, 4)
        for got, want in zip(out, img):
            self.assertLessEqual(max(abs(a - b) for a, b in zip(got, want)), 8)


class KitTextureTests(unittest.TestCase):
    def test_remask_marks_decals_and_keeps_colour(self):
        img = solid(128, 128, (160, 10, 50, 255))           # Football Life: all opaque
        rect(img, 128, 8, 8, 12, 12, (250, 250, 250, 255))  # a small white sponsor block
        mip0 = k.bc3_encode(img, 128, 128)
        d = ftex(4, 128, 128, [mip0])
        r = k.remask(d)
        out = k.bc_decode(k.mip_bytes(r, 0), 128, 128, 4)
        self.assertEqual(out[9 * 128 + 9][3], 255)
        self.assertEqual(out[0][3], 0)
        m = k.mip_bytes(r, 0)
        self.assertTrue(all(m[i + 8:i + 16] == mip0[i + 8:i + 16] for i in range(0, len(m), 16)))

    def test_remask_refuses_bc1(self):
        with self.assertRaisesRegex(ValueError, 'BC3'):
            k.remask(ftex(2, 4, 4, [bytes(8)]))


class FontTests(unittest.TestCase):
    def test_column_runs_merges_narrowest_gaps(self):
        img = solid(20, 1, (0, 0, 0, 0))
        for a, b in ((0, 3), (4, 6), (12, 15)):            # glyph 1 has a 1 px gap inside
            rect(img, 20, a, 0, b, 1, (9, 9, 9, 255))
        self.assertEqual(k.column_runs(img, 20, 0, 1, 2), [[0, 6], [12, 15]])
        with self.assertRaisesRegex(ValueError, 'found 3 glyphs, expected 4'):
            k.column_runs(img, 20, 0, 1, 4)

    def test_digit_sheet_stacks_digits_into_cells(self):
        w, h = 200, 20
        img = solid(w, h, (0, 0, 0, 0))
        for d in range(10):
            rect(img, w, d * 20 + 2, 2, d * 20 + 12, 18, (d * 20, 200, 0, 255))
        out, dw, dh = k.digit_sheet(img, w, h, 16, 24.0, 16, 12)
        self.assertEqual((dw, dh), (16, 240))
        for d in range(10):
            centre = out[(d * 24 + 12) * dw + 8]
            self.assertEqual(centre[3], 255)
            self.assertEqual(centre[0], d * 20)
            self.assertEqual(out[(d * 24) * dw][3], 0)

    def test_name_sheet_puts_letters_in_their_places(self):
        """JORDI ALBA was unreadable: the letters stood in even cells, which the game does not have."""
        w, h = 280, 40
        img = solid(w, h, (0, 0, 0, 0))
        for r, n in ((0, 14), (1, 13)):
            for c in range(n):
                rect(img, w, c * 20 + 4, r * 20 + 4, c * 20 + 14, r * 20 + 14, (10 * c + 5, r, 0, 255))
        rect(img, w, 2 * 20 + 4, 20 + 14, 2 * 20 + 14, 20 + 19, (25, 1, 0, 255))       # the tail of the Q
        out, dw, dh = k.name_sheet(img, w, h)

        def columns(r, c):
            return [x for x in range(dw) if any(out[y * dw + x][3] and out[y * dw + x][0] // 10 == c for y in range(r * 64, r * 64 + 64))]
        for r, middles in ((0, {0: 22, 1: 62, 8: 310, 9: 336.5, 13: 488}), (1, {0: 22, 8: 344, 12: 496.5})):
            for c, middle in middles.items():
                found = columns(r, c)
                self.assertAlmostEqual((found[0] + found[-1] + 1) / 2, middle, delta=.6)
        self.assertEqual(len(columns(0, 8)), 16)                                            # an I has less room than an M
        self.assertEqual(out[(64 + 63) * dw + 102][3], 0)                                   # the whole Q is in its row
        self.assertEqual(out[(64 + 61) * dw + 102][0] // 10, 2)

    def test_convert_font_checks_sizes(self):
        sheet = ftex(4, 8, 4, [bytes(32)])
        with self.assertRaisesRegex(ValueError, 'back sheet is 8x4, expected a 8:1 Football Life sheet'):
            k.convert_font(sheet, 'back', sheet)


class DefinitionTests(unittest.TestCase):
    def test_merge_keeps_design_and_takes_placement_and_valid_models(self):
        fl = definition(bytes={0x00: 1, 0x01: 151, 0x03: 20, 0x04: 0x9C, 0x14: 129, 0x15: 129})
        struct.pack_into('<HHHHH', fl, 0x16, 0x1111, 0x2222, 0xE333, 0x4444, 0x0000)
        struct.pack_into('<H', fl, 0x24, 0x0200 | 0x00A0)
        ps = definition(bytes={0x00: 1, 0x01: 144, 0x03: 2, 0x04: 0x11, 0x14: 2, 0x15: 3})
        struct.pack_into('<HHHHH', ps, 0x16, 0xAAAA, 0xBBBB, 0x0CCC, 0xDDDD, 0x0000)
        log = []
        b = k.merge_definition(bytes(fl), bytes(ps), {1, 2, 3}, set(range(1, 18)), log.append)
        self.assertEqual(struct.unpack('<HHHH', b[0x16:0x1E]), (0xAAAA, 0xBBBB, 0xECCC, 0xDDDD))
        self.assertEqual(struct.unpack('<H', b[0x24:0x26])[0], 0x00A0)   # stretch from this game
        self.assertEqual((b[0x01], b[0x03], b[0x14], b[0x15]), (144, 2, 2, 3))
        self.assertEqual(b[0x04], 0x9C)                                     # colours stay
        self.assertEqual(len(log), 4)

    def test_slot_names(self):
        b = definition(slots={'kit': 'u0108p1', 'back': 'EPL_whi_back'})
        self.assertEqual((k.slot(b, 'kit'), k.slot(b, 'back'), k.slot(b, 'chest')), ('u0108p1', 'EPL_whi_back', ''))
        with self.assertRaisesRegex(ValueError, 'too long'):
            k.set_slot(b, 'kit', 'x' * 16)

    def test_team_spec(self):
        self.assertEqual(k.team_spec('108'), (108, 108))
        self.assertEqual(k.team_spec('700:383'), (700, 383))


class SeamMap(unittest.TestCase):
    """The old kit's seams showed on the new one, as this game's _srm was kept."""
    CLOTH, SEAM = 0x8F20, 0x4C40            # R 139 G 230 and R 74 G 137

    def colours(self, *block):
        new = k.mip_bytes(k.convert_srm(ftex(2, 4, 4, [struct.pack('<2HI', *block)])), 0)
        a, b, index = struct.unpack('<2HI', new)
        row = {0: k.c565(a), 1: k.c565(b)}
        return a > b, [row.get(index >> 2 * i & 3) for i in range(4)]

    def near(self, got, want):
        self.assertTrue(all(abs(x - y) <= 8 for x, y in zip(got, want)), (got, want))

    def test_cloth_and_seam(self):
        for block in ((self.CLOTH, self.SEAM, 0b0100), (self.SEAM, self.CLOTH, 0b0001)):
            four, (first, second, _, _) = self.colours(*block)
            self.assertEqual(four, block[0] > block[1])
            self.near(first, (178, 93, 0))
            self.near(second, (49, 220, 0))

    def test_one_colour(self):
        self.near(self.colours(self.SEAM, self.SEAM, 0)[1][0], (49, 220, 0))
        _, points = self.colours(0x0000, 0x0020, 0xFF)      # two that become one: no transparent point
        self.assertNotIn(None, points)

    def test_order_of_the_colours_is_kept(self):
        four, (first, second, _, _) = self.colours(0x8F20, 0x8F00, 0b0100)
        self.near(first, (178, 93, 0))
        self.near(second, (178, 93, 0))

    def test_unknown_format(self):
        with self.assertRaisesRegex(ValueError, 'format 0'):
            k.convert_srm(ftex(0, 4, 4, [bytes(64)]))


class ConvertTests(unittest.TestCase):
    def setUp(self):
        T, D = k.TEX_DIR, k.TEAM_DIR
        kit = k.bc3_encode(solid(8, 8, (160, 10, 50, 255)), 8, 8)
        sheet = k.bc3_encode(solid(8, 4, (0, 0, 0, 0)), 8, 4)
        img = solid(40, 4, (0, 0, 0, 0))
        for d in range(10):
            rect(img, 40, d * 4, 0, d * 4 + 3, 4, (240, 200, 0, 255))
        fl_def = definition(bytes={0x01: 144, 0x14: 129, 0x15: 129},
                            slots={'kit': 'u0108p1', 'back': 'EPL_whi_back', 'leg': 'u0108p1_Leg', 'name': ''})
        self.fl = k.Store([FakeArchive('dt34', {
            f'{D}/108/108_DEF_1st_realUni.bin': bytes(fl_def),
            f'{D}/108/108_DEF_4th_realUni.bin': bytes(fl_def),
            f'{T}/u0108p1.ftex': ftex(4, 8, 8, [kit]),
            f'{T}/u0108p1_srm.ftex': ftex(2, 4, 4, [struct.pack('<2HI', 0x8F20, 0x4C40, 0xE4)]),
            f'{T}/EPL_whi_back.ftex': ftex(4, 40, 4, [k.bc3_encode(img, 40, 4)]),
            f'{T}/u0108p1_Leg.ftex': ftex(4, 40, 4, [k.bc3_encode(img, 40, 4)]),
        })], later=True)
        ps_def = definition(bytes={0x01: 160, 0x14: 2, 0x15: 2},
                            slots={'kit': 'u0108p1', 'back': 'u0108p1_back', 'chest': 'u0108p1_chest', 'leg': 'u0108p1_leg', 'name': 'u0108p1_name'})
        raw = bytearray(struct.pack('<II', 1, 8) + struct.pack('<3I', 20, 120, 140)) + ps_def + b'108_DEF_1st_realUni.bin\0'
        self.bundle = b'\x05\x10\xd1' + k.wesys_pack(b'WESYS' + bytes(8), bytes(raw))
        self.game = k.Store([FakeArchive('dt00', {k.BUNDLE: self.bundle}), FakeArchive('dt02', {
            f'{T}/u0108p1.ftex': ftex(4, 8, 8, [kit]),
            f'{T}/u0108p1_back.ftex': ftex(4, 4, 40, [sheet * 5]),
            f'{T}/u0001p1_leg.ftex': ftex(4, 4, 40, [sheet * 5]),
            f'{k.MODEL_DIR}/collar_2.fmdl': b'', f'{k.MODEL_DIR}/pants_1.fmdl': b''})], later=False)
        self.layout = {'back': (10, lambda i, w, h: k.digit_sheet(i, w, h, 4, 4.0, 4, 3)),
                       'leg': (10, lambda i, w, h: k.digit_sheet(i, w, h, 4, 4.0, 4, 3))}

    def test_convert_writes_bundle_and_textures(self):
        log = []
        with tempfile.TemporaryDirectory() as tmp, patch.dict(k.FONT_LAYOUT, self.layout):
            out = Path(tmp)
            files = k.convert(self.fl, self.game, [(108, 108)], out, log.append)
            rel = sorted(str(p.relative_to(out)).replace('\\', '/') for p in files)
            T = k.TEX_DIR
            self.assertEqual(rel, sorted([k.BUNDLE, f'{T}/u0108p1.ftex', f'@{k.ADD_ARCHIVE}/{T}/u0108p1_srm.ftex', f'{T}/u0108p1_back.ftex',
                                          f'@{k.ADD_ARCHIVE}/{T}/u0108p1_leg.ftex']))
            raw = k.wesys_unpack((out / k.BUNDLE).read_bytes())
            self.assertEqual((out / k.BUNDLE).read_bytes()[:3], b'\x05\x10\xd1')
            b = raw[20:140]
            self.assertEqual([k.slot(b, p) for p in ('kit', 'back', 'chest', 'leg', 'name')],
                             ['u0108p1', 'u0108p1_back', '', 'u0108p1_leg', ''])
            self.assertEqual((b[0x01], b[0x14]), (144, 2))
            self.assertTrue(any('no 4th kit' in line for line in log))
            # A second run adds to the bundle already in the mod folder.
            k.convert(self.fl, self.game, [(108, 108)], out, log.append)
            self.assertEqual(k.wesys_unpack((out / k.BUNDLE).read_bytes()), raw)

    def test_collar_only_the_later_game_has(self):
        self.fl.archives.append(FakeArchive('dt35', {f'{k.MODEL_DIR}/collar_129.fmdl': b''}))
        made = []

        def collars(fl, game, numbers, log):
            made.append(set(numbers))
            return {'Asset/collar_129.fmdl': b'model'}
        with tempfile.TemporaryDirectory() as tmp, patch.dict(k.FONT_LAYOUT, self.layout), patch('fl_collar.extra_collars', collars):
            k.convert(self.fl, self.game, [(108, 108)], tmp, lambda s: None)
            b = k.wesys_unpack((Path(tmp) / k.BUNDLE).read_bytes())[20:140]
            self.assertEqual((b[0x14], b[0x15], made), (129, 129, [{129}]))
            self.assertEqual((Path(tmp) / f'@{k.ADD_ARCHIVE}/Asset/collar_129.fmdl').read_bytes(), b'model')

    def test_team_without_licensed_kit_is_an_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaisesRegex(ValueError, 'no licensed kit for team 5'):
                k.convert(self.fl, self.game, [(5, 5)], Path(tmp), lambda s: None)


if __name__ == '__main__':
    unittest.main()
