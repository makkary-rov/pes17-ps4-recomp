# SPDX-License-Identifier: GPL-2.0-or-later
"""Cut scene converter: bundles, tracks and the files a scene carries. Synthetic data only."""
import paths  # noqa: F401  (puts scripts/ on sys.path)
import struct
import unittest
import fl_scene as z

ANIM, EVENTS = 'cpk_dat/common/a/Walk_05.gani', 'cpk_dat/common/a/walk_05.seq'


class Stock:
    """What StockScenes offers, without an archive."""
    inside = {ANIM.lower(): b'ANIM', EVENTS: b'EVNT'}
    archive = type('Archive', (), {'files': {}})()
    find, events_like = z.StockScenes.find, z.StockScenes.events_like


def person(first):
    return first + bytes(range(1, 181)) * 2


def animation(pieces, frames=480):
    """A body animation whose joint n has the (kind, bits, data) pieces[n]."""
    at, rows, data, i = 20 + 4 * len(pieces), b'', b'', 0
    first = at + sum(8 + 8 * len(p) for p in pieces)
    table = []
    for n, joint in enumerate(pieces):
        table.append(at + len(rows))
        rows += struct.pack('<I4B', n + 1, len(joint), 1, 0, 0)
        for kind, bits, d in joint:
            rows += struct.pack('<IHBB', first + len(data) - (at + len(rows)), i, kind, bits)
            data, i = data + d, i + 1
    motion = struct.pack('<5I', len(pieces), 27, 1, frames, 10) + struct.pack(f'<{len(table)}I', *table) + rows + data
    motion += bytes(-len(motion) % 16)
    head = bytearray(0x90)
    struct.pack_into('<3I', head, 0, 0x0bfca2d2, 32, 0x90 + len(motion))
    struct.pack_into('<I', head, 0x70, len(motion))
    return bytes(head) + motion


class Bundles(unittest.TestCase):
    def test_round_trip(self):
        files = [('a.fdc', b'1234'), ('b.gani', b'12345678')]
        d = z.bundle_write(files)
        self.assertEqual(z.bundle_read(d), files)
        self.assertEqual(struct.unpack_from('<4I', d), (2, 28, 4, 40))

    def test_scene_types_are_strings(self):
        tracks = [(0, bytes(48)), (6, b'\1' * 284)]
        d = z.scene_write(tracks)
        self.assertEqual(z.scene_read(d), tracks)
        self.assertEqual(d[-4:], b'\0\6\0\0')


class Tracks(unittest.TestCase):
    def test_person_ids_take_four_bytes_each(self):
        new = z.track_older(4, person(struct.pack('<2H', 23, 1)))
        self.assertEqual(new, person(struct.pack('<2I', 23, 1)))

    def test_camera_flies_the_path_of_the_shot_it_names(self):
        def shot(number, other, path):
            return struct.pack('<2IHH', number, 7, other, 3) + path.ljust(132, b'\0') + bytes([number] * 140)
        flown, none = shot(10, 0xffff, b'cpk_dat/a.canm'), shot(110, 0xffff, b'')
        tracks = [(0, b'x' * 48), (6, flown), (6, shot(110, 10, b'')), (6, shot(120, 99, b'')), (6, none)]
        new = z.camera_paths(tracks)
        self.assertEqual(new[2], (6, shot(110, 10, b'')[:12] + flown[12:164] + bytes([110] * 120)))
        self.assertEqual([new[i] for i in (0, 1, 3, 4)], [tracks[i] for i in (0, 1, 3, 4)])

    def test_people_have_no_group_here(self):
        for later, here in ((b'\1\1\x0a\0', b'\1\1\0\0'), (b'\1\0\x0a\0', b'\1\1\0\0'), (b'\1\4\x0a\0', b'\1\4\0\0'), (b'\1\0\1\0', b'\1\0\1\0')):
            self.assertEqual(z.track_older(4, bytes(288) + later + bytes(72))[292:296], here)

    def test_both_fades(self):
        here = struct.pack('<9f12x', 1, 2, 3, 4, 5, 6, 7, 8, 9)
        self.assertEqual(z.track_older(0, struct.pack('<16f', 1, 0, 2, 3, 99, 4, 5, 6, 7, 8, 9, 0, 0, 0, 0, 0)), here)
        self.assertEqual(z.track_older(0, struct.pack('<15f', 1, 2, 3, 99, 4, 5, 6, 7, 8, 9, 0, 0, 0, 0, 0)), here)
        self.assertEqual(z.track_older(0, struct.pack('<14f', 1, 2, 3, 99, 4, 5, 6, 7, 8, 9, 0, 0, 0, 0)), here)

    def test_the_light_of_a_scene_keeps_its_name(self):
        """Two bytes of a number come first there, four here."""
        q = struct.pack('<H', 10) + b'cpk_dat/m/light.xml'.ljust(128, b'\0') + bytes(26)
        self.assertEqual(z.track_older(1, q)[:24], struct.pack('<I', 10) + b'cpk_dat/m/light.xml\0')

    def test_models_are_named_by_xml(self):
        q = bytes(32) + b'cpk_dat/m/m.fpk'.ljust(128, b'\0') + bytes(284)
        self.assertEqual(z.track_older(5, q)[36:52], b'cpk_dat/m/m.xml\0')

    def test_older_people_and_objects(self):
        """Signal Iduna Park's: only the two numbers in front are packed."""
        q = struct.pack('<2H', 90, 1) + bytes(range(100)) + bytes(336)
        self.assertEqual(z.track_older(5, q), struct.pack('<2I', 90, 1) + q[4:])

    def test_lens_values_are_grouped(self):
        q = bytes(252) + struct.pack('<8f', 1, 10, 2, 20, 3, 30, 4, 5)
        self.assertEqual(struct.unpack('<10f', z.track_older(6, q)[244:]), (1, 2, 3, 4, 5, 0, 0, 10, 20, 30))

    def test_a_cameras_second_switch_moves(self):
        q = bytes(168) + b'\3' + bytes(115)
        self.assertEqual(z.track_older(6, q)[160:172], bytes(6) + b'\3' + bytes(5))

    def test_unknown_track(self):
        for kind, size in ((4, 360), (9, 4)):
            with self.assertRaises(ValueError):
                z.track_older(kind, bytes(size))


class Animations(unittest.TestCase):
    turn, place = (0, 12, b'ROTATE'), (131, 16, b'PLACE.')

    def body(self, arm, leg):
        return [arm if n in (3, 5) else leg if n in (11, 13) else [self.turn] for n in range(15)]

    def test_arms_and_legs_get_this_games_pieces(self):
        # no rotation: 39 zero bits and an 8-bit time step per key, the last key without a step
        still = (128, 12, (240 << 39 | 240 << 86).to_bytes(18, 'little'))
        mid = (128, 12, b'MIDDLE')
        later = animation(self.body([self.place, mid, self.turn], [mid, self.place, mid, self.turn]))
        here = animation(self.body([self.place, still, mid, self.turn], [mid, mid, self.turn]))
        got = z.animation_older(later)
        self.assertEqual(got[0x90:].rstrip(b'\0'), here[0x90:].rstrip(b'\0'))
        self.assertEqual((struct.unpack_from('<I', got, 8)[0], struct.unpack_from('<I', got, 0x70)[0]), (len(got), len(got) - 0x90))
        self.assertEqual(z.animation_older(here), here)

    def test_time_steps(self):
        for frames, steps in ((0, []), (252, [252]), (261, [131, 130]), (513, [129, 128, 128, 128]), (642, [161, 160, 161, 160])):
            self.assertEqual(z.time_steps(frames), steps)

    def test_other_animations_stay(self):
        for d in (b'ANIM', animation([[self.turn]] * 3)):
            self.assertEqual(z.animation_older(d), d)


class Scenes(unittest.TestCase):
    def scene(self, *files):
        return z.bundle_write([('old.fdc', z.scene_write([(4, person(struct.pack('<2H', 1, 1)))])), *files])

    def test_stubs_are_filled_and_events_are_this_games(self):
        d, notes = z.scene_older(self.scene((ANIM, bytes(4)), (EVENTS, b'other numbers')), Stock(), name='new.fdc')
        files = z.bundle_read(d)
        self.assertEqual(files[1:], [(ANIM, b'ANIM'), (EVENTS, b'EVNT')])
        self.assertEqual((files[0][0], z.scene_read(files[0][1])[0][1]), ('new.fdc', person(struct.pack('<2I', 1, 1))))
        self.assertFalse(notes)

    def test_files_only_the_later_game_has(self):
        anim, events = ANIM.replace('05', '14'), EVENTS.replace('05', '14')
        d, notes = z.scene_older(self.scene((anim, bytes(4)), (events, b'x')), Stock(), {'common/a/Walk_14.gani': b'LATE'}.get)
        self.assertEqual(z.bundle_read(d)[1:], [(anim, b'LATE'), (events, b'EVNT')])
        self.assertEqual(list(notes), [anim, events])

    def test_animations_the_game_lacks_are_shipped_as_files_too(self):
        anim, events = ANIM.replace('05', '14'), EVENTS.replace('05', '14')
        d, _ = z.scene_older(self.scene((anim, bytes(4)), (events, b'x'), (ANIM, bytes(4))), Stock(), {'common/a/Walk_14.gani': b'LATE'}.get)
        self.assertEqual(z.separate_files(d, {ANIM[8:].lower()}), {anim[8:]: b'LATE'})

    def test_a_camera_scene_without_settings_gets_them(self):
        lens, settings = (6, bytes(284)), bytes(range(164))
        for tracks, want in (([(0, bytes(64)), lens], [0, 1, 6]), ([(0, bytes(64)), (1, bytes(156)), lens], [0, 1, 6]), ([(3, bytes(188))], [3])):
            d, _ = z.scene_older(z.bundle_write([('cam.fdc', z.scene_write(tracks))]), Stock(), settings=settings)
            got = z.scene_read(z.bundle_read(d)[0][1])
            self.assertEqual([k for k, _ in got], want)
            self.assertEqual((1, settings) in got, len(tracks) == 2)

    def test_tracks_of_the_later_games_group_are_left_out(self):
        track = lambda kind, n, size: (kind, struct.pack('<I', n) + bytes(size - 4))
        tracks = [track(0, 0, 64), track(0, 10, 64), track(0, 1, 64), track(6, 10, 284), track(7, 0, 324), track(7, 10, 324), track(7, 2, 324)]
        d, _ = z.scene_older(z.bundle_write([('cam.fdc', z.scene_write(tracks))]), Stock())
        self.assertEqual([(k, t[0]) for k, t in z.scene_read(z.bundle_read(d)[0][1])], [(0, 0), (0, 1), (6, 10), (7, 2)])

    def test_settings_name_the_tunnels_light(self):
        q = b'abcd' + b'cpk_dat/p/passage_st007/light_config.xml'.ljust(128, b'\0') + bytes(range(32))
        new = z.settings_for(z.bundle_write([('c.fdc', z.scene_write([(0, bytes(48)), (1, q)]))]), 'passage_st007', 'passage_st041x')
        self.assertEqual(new, b'abcd' + b'cpk_dat/p/passage_st041x/light_config.xml'.ljust(128, b'\0') + bytes(range(32)))

    def test_a_file_nobody_has_is_an_error(self):
        with self.assertRaises(ValueError):
            z.scene_older(self.scene(('cpk_dat/x.gani', bytes(4))), Stock())


if __name__ == '__main__':
    unittest.main()
