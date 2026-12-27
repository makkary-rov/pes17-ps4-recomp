# SPDX-License-Identifier: GPL-2.0-or-later
"""scripts/sidest_stadiums.py: which packs are converted, when, under which id. All data is made up."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import fl_stadium
import sidest_stadiums as s


def scene(version, cls=fl_stadium.STADIUM_MODEL):
    return b'foxfpk..' + b'\0' * 6 + b'ent\0' + bytes(0x10) + struct.pack('<HQ', version, cls) + bytes(32)


class Run(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.sidest = Path(self.tmp.name) / 'Sidest'
        (self.sidest / 'stadiums').mkdir(parents=True)
        self.built, self.error, self.later = [], None, None
        ids = mock.patch.object(s, 'game_ids', lambda game: {1, 2, 9})
        ids.start()
        self.addCleanup(ids.stop)

    def pack(self, name, number, version=3, inside=''):
        d = self.sidest / 'stadiums' / name / inside / f'Asset/model/bg/st{number:03d}/#Win'
        d.mkdir(parents=True)
        (d / f'st{number:03d}.fpkd').write_bytes(scene(version))
        return d

    def build(self, root, out, log, game, stadium_id, later, lights=False):
        self.lights = lights
        self.built.append((root.name, stadium_id, later))
        (out / 'Asset').mkdir(parents=True)
        if self.error:
            raise self.error
        (out / 'Asset/id').write_text(str(stadium_id))

    def run_it(self):
        lines, self.built = [], []
        self.bad = s.run(self.sidest, 'game', emit=lines.append, build=self.build, find=lambda: self.later)
        return lines

    def id_of(self, name):
        return (self.sidest / '_converted' / name / 'Asset/id').read_text()

    def test_with_the_packs_own_lights(self):
        self.pack('Ground', 60)
        self.run_it()
        self.assertTrue(self.lights)

    def test_nothing_is_converted_unless_asked(self):
        self.pack('Ground', 60)
        (self.sidest / 'stadiums/Empty').mkdir()
        with mock.patch.object(s, 'run', wraps=s.run) as run, mock.patch('builtins.print') as told, \
                mock.patch.object(sys, 'stdout'):
            s.main([str(self.sidest), '--game', 'game'])
        self.assertFalse(run.call_args.kwargs['convert'])
        self.assertFalse((self.sidest / '_converted/Ground').exists())
        lines = []
        s.run(self.sidest, 'game', emit=lines.append, build=self.build, convert=False)
        self.assertEqual((lines, self.built), (['note Empty: no stadium in Asset/model/bg'], []))

    def test_an_original_archive_is_left_to_the_loader(self):
        d = self.sidest / 'stadiums/Camp/Asset/model/bg'
        d.mkdir(parents=True)
        (d / 'st002.cpk').write_bytes(b'CPK ')
        self.assertEqual((self.run_it(), self.built, self.bad), ([], [], 0))

    def test_converted_once(self):
        self.pack('Ground', 40)
        self.assertEqual([x for x in self.run_it() if not x.startswith('note')], ['start 1 1 Ground', 'done Ground'])
        self.assertEqual(self.id_of('Ground'), '40')
        self.assertFalse((self.sidest / '_converted/.new').exists())
        self.assertEqual(self.run_it(), [])
        self.assertEqual(self.built, [])

    def test_folder_for_a_stadium_of_the_later_game(self):
        (self.sidest / 'stadiums/Some Arena').mkdir()
        self.assertTrue(self.run_it()[0].startswith('note Some Arena: no stadium model'))
        self.later = Path(self.tmp.name)
        with mock.patch.object(fl_stadium, 'base_tag', lambda pack, later: 'st011' if pack.name == 'Some Arena' else None):
            self.assertEqual(self.run_it(), [])
        self.assertEqual(self.built, [])       # the loader takes it from the later game

    def test_packs_for_this_game_are_left_alone(self):
        self.pack('Own', 60, version=2)
        self.assertEqual(self.run_it(), [])
        self.assertFalse((self.sidest / '_converted/Own').exists())

    def test_a_taken_id_is_replaced_and_kept(self):
        """Most packs are st009; a stadium must keep its id when others come and go."""
        self.pack('Own', 3, version=2)
        self.pack('B', 9)
        self.run_it()
        self.assertEqual(self.id_of('B'), '4')
        self.pack('A', 9)
        self.run_it()
        self.assertEqual((self.built, self.id_of('A')), ([('A', 5, None)], '5'))
        (self.sidest / 'stadiums/B').rename(self.sidest / 'stadiums/_B')
        self.run_it()
        self.assertEqual(self.id_of('B'), '4')

    def test_a_replaced_pack_keeps_the_id_and_is_converted_again(self):
        d = self.pack('Ground', 21, version=2)
        self.run_it()
        (d / 'st021.fpkd').unlink()
        for p in (d, d.parent):
            p.rmdir()
        d = self.sidest / 'stadiums/Ground/Asset/model/bg/st009/#Win'
        d.mkdir(parents=True)
        (d / 'st009.fpkd').write_bytes(scene(3))
        self.run_it()
        self.assertEqual(self.id_of('Ground'), '21')
        (d / 'more').write_bytes(b'x')
        self.run_it()
        self.assertEqual(self.built, [('Ground', 21, None)])

    def test_a_new_converter_or_later_game_converts_again(self):
        self.pack('Ground', 60)
        self.run_it()
        self.later = Path('later')
        self.run_it()
        self.assertEqual(len(self.built), 1)
        with mock.patch.object(s, 'CONVERTER_VERSION', s.CONVERTER_VERSION + 1):
            self.run_it()
            self.assertEqual(len(self.built), 1)

    def test_a_pack_that_fails_is_told_and_not_tried_again(self):
        self.pack('Bad', 60)
        self.pack('Good', 61)
        self.error = ValueError('no grass')
        self.assertIn('failed Bad: no grass', self.run_it())
        self.assertEqual(len(self.built), 2)            # the next one is still tried
        self.assertFalse((self.sidest / '_converted/Bad').exists())
        self.assertIn('note Bad cannot be used: no grass', self.run_it())
        self.assertEqual((self.built, self.bad), ([], 2))

    def test_a_full_disk_is_tried_again(self):
        self.pack('Ground', 60)
        self.error = OSError('No space left on device')
        self.run_it()
        self.error = None
        self.assertIn('done Ground', self.run_it())

    def test_a_deleted_pack_goes(self):
        d = self.pack('Ground', 60)
        self.run_it()
        (d / 'st060.fpkd').unlink()
        while d != self.sidest / 'stadiums':
            d.rmdir()
            d = d.parent
        self.run_it()
        self.assertFalse((self.sidest / '_converted/Ground').exists())

    def test_a_folder_in_a_folder(self):
        self.pack('Ground', 60, inside='Ground v2')
        self.assertIn('done Ground', self.run_it())

    def test_switched_off_and_not_a_stadium(self):
        self.pack('_Off', 60)
        (self.sidest / 'stadiums/Photos').mkdir()
        self.assertEqual(self.run_it(), ['note Photos: no stadium model in Asset/model/bg/stNNN/#Win'])

    def test_too_many_for_the_menu(self):
        for i in range(s.MENU_ROOM + 1):
            self.pack(f'G{i}', 60 + i, version=2)
        self.assertTrue(self.run_it()[0].startswith(f'note {s.MENU_ROOM + 1} stadiums are switched on'))


class Ids(unittest.TestCase):
    def test_the_menu_shows_ids_up_to_63(self):
        self.assertEqual(s.pick_id(50, {1}), 50)
        self.assertEqual(s.pick_id(61, {1}), 2)
        self.assertEqual(s.pick_id(74, {1, 2}), 3)
        with self.assertRaises(ValueError):
            s.pick_id(74, set(range(1, 64)))


class LaterGame(unittest.TestCase):
    def test_football_life_first(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, exe in (('A', 'PES2021.exe'), ('B', 'FL_2026.exe'), ('C', 'PES2017.exe')):
                d = Path(tmp) / name
                (d / 'Data').mkdir(parents=True)
                (d / 'Data/dt30_x.cpk').touch()
                (d / exe).touch()
            self.assertEqual(s.find_later_game([Path(tmp)]), Path(tmp) / 'B')
            self.assertIsNone(s.find_later_game([Path(tmp) / 'A']))


if __name__ == '__main__':
    unittest.main()
