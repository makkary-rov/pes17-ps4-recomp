# SPDX-License-Identifier: GPL-2.0-or-later
"""A later game's stadium lights in this game's four light scenes. Synthetic data only."""
import paths  # noqa: F401  (puts scripts/ on sys.path)
import struct
import unittest
import fl_light as light
import fl_stadium as s

TURNED = (0.0, 1.0, 0.0, 0.0)       # half a turn about the vertical axis
LEVEL = (0.0, 0.0, 0.0, 1.0)


def quiet(*_):
    pass


def f32(v):
    return 8, 0, [struct.pack('<f12x', v)]


def u32(v):
    return 5, 0, [struct.pack('<I12x', v)]


def text(v):
    return 11, 0, [struct.pack('<2Q', s.strcode(v), 0)]


def ptr(*v, kind=21, box=0):
    return kind, box, [struct.pack(f'<{len(v)}Q', *v) + bytes(-8 * len(v) % 16)] if v else [], len(v)


def vec(*v):
    return 14, 0, [struct.pack('<4f', *v, *[0.0] * (4 - len(v)))]


def link(*rows):
    return 22, 1, [struct.pack('<4Q', 0, 0, s.strcode(n) if n else 0, a) for n, a in rows]


def scene(*ents):
    """A fox2 scene of (class, address, {property: value}) entities, all in its data list."""
    names = {b'dataList'}
    rows = [struct.pack('<2Q', s.strcode(p['name']), a) for _, a, p in ents if 'name' in p]
    ents = [(b'DataSet', 1, {'dataList': (13, 2, rows)}), *ents]
    out = bytearray(struct.pack('<5I', 0x786f62f2, 0, len(ents), 0, 0x20) + bytes(12))
    for cls, address, props in ents:
        names.add(cls)
        body = b''
        for name, v in props.items():
            names.add(name.encode())
            if name == 'name':
                names.add(v)
                v = text(v)
            kind, box, data, *n = v
            raw = b''.join(data)
            body += struct.pack('<QBBHHH', s.strcode(name.encode()), kind, box, n[0] if n else len(data), 32, 32 + len(raw)) + bytes(16) + raw
        head = bytearray(0x40)
        struct.pack_into('<HH4sHQ', head, 0, 0x40, 0x1c0, b'\0\0en', 0x74, address)
        struct.pack_into('<HQHHIII', head, 0x1a, 0, s.strcode(cls), len(props), 0, 0x40, 0x40 + len(body), 0x40 + len(body))
        out += head + body
    struct.pack_into('<I', out, 12, len(out))
    for n in sorted(names):
        out += struct.pack('<QI', s.strcode(n), len(n)) + n
    return bytes(out) + bytes(16)


def place(address, owner, at=(0, 0, 0), turn=LEVEL):
    return b'TransformEntity', address, {'owner': ptr(owner), 'transform_scale': vec(1, 1, 1),
                                         'transform_rotation_quat': (16, 0, [struct.pack('<4f', *turn)]), 'transform_translation': vec(*at)}


def lamp(name, address, at, lumen, parent=0, cls=b'SpotLight', on=1, turn=LEVEL):
    p = {'name': name, 'parent': ptr(parent), 'transform': ptr(address + 1, kind=13), 'shearTransform': ptr(0x999, kind=13),
         'pivotTransform': ptr(0, kind=13), 'children': (21, 3, []), 'enable': (10, 0, [bytes([on]) + bytes(15)]), 'lumen': f32(lumen)}
    if cls == b'SpotLight':
        p |= {'powerScale': f32(1), 'umbraAngle': f32(170), 'outerRange': f32(140), 'reachPoint': vec(0, -5, 0)}
    return [(cls, address, p), place(address + 1, address, at, turn)]


def cube(name, address, at, parent=0):
    return [(b'LightOccludeCube', address, {'name': name, 'parent': ptr(parent), 'transform': ptr(address + 1, kind=13)}), place(address + 1, address, at)]


def group(name, address, parent=0, at=(0, 0, 0), turn=LEVEL, children=()):
    return [(b'Locator', address, {'name': name, 'parent': ptr(parent), 'transform': ptr(address + 1, kind=13), 'children': ptr(*children, box=3)}), place(address + 1, address, at, turn)]


def span(name, address, hour, *targets):
    return [(b'TimeSpan', address, {'name': name, 'settings': link((name + b'_s', address + 1))}),
            (b'TimeOfDaySettings', address + 1, {'name': name + b'_s', 'parent': ptr(address), 'dateTimeHour': u32(hour), 'dateTimeMinute': u32(0)}),
            (b'TimeOfDayObjectProxy', address + 2, {'name': name + b'_p', 'parent': ptr(address), 'targetObjects': link(*targets)})]


def sun(north, address=0x700):
    return b'TppAtmosphere', address, {'name': b'Atmosphere', 'northAngle': f32(north), 'sunLux': f32(north * 10)}


def game():
    """This game's night: a floodlight, a lamp in a stand of st001, a blocker, a light probe."""
    return scene(sun(53), (b'TimeController', 0x710, {'name': b'Time', 'hour': u32(21), 'minute': u32(30)}),
                 (b'GrPrecomputeShadowSettings', 0x720, {'name': b'Shadow', 'shadowBlurRadius': f32(2)}),
                 (b'GlobalLightArray', 0x730, {'name': b'Array', 'spotLights': ptr(0x100, kind=13, box=1)}),
                 *lamp(b'Flood', 0x100, (0, 40, 0), 5e6), *lamp(b'Stand', 0x110, (90, 5, 0), 1000, cls=b'PointLight'),
                 *group(b'Rooms', 0x140, children=(0x110, 0x130)),
                 *cube(b'Cube', 0x120, (90, 0, 0)), (b'TppLightProbe', 0x130, {'name': b'Probe'}))


def later(flood=1e7, more=()):
    """A later game's `af`: the lamps hang under groups and each time of day names the groups that are on."""
    return scene(sun(69), (b'GrShadowSettings', 0x720, {'name': b'Shadow', 'shadowBlurRadius': f32(2.5)}),
                 (b'GlobalLightArray', 0x730, {'name': b'Array', 'spotLights': ptr(0x20, kind=13, box=1)}),
                 *group(b'Pitch', 0x10), *group(b'Stands', 0x12, at=(0, 0, 10), turn=TURNED, children=(0x30, 0x40, 0x60)), *group(b'Off', 0x14),
                 *lamp(b'Flood', 0x20, (0, 40, 0), flood, parent=0x10), *lamp(b'Room', 0x30, (30, 5, 2), 100, parent=0x12, cls=b'PointLight'),
                 *lamp(b'Broken', 0x40, (0, 5, 0), 100, parent=0x12, on=0), *lamp(b'Other', 0x50, (0, 5, 0), 100, parent=0x14),
                 *cube(b'Cube', 0x60, (30, 0, 0), parent=0x12), *more,
                 *span(b'TimeSpan1300', 0x200, 13), *span(b'TimeSpan1500_day', 0x210, 15, (b'Pitch', 0x10)),
                 *span(b'TimeSpan1800_night_s', 0x220, 18, (b'Pitch', 0x10)),
                 *span(b'TimeSpan1900_night_w', 0x230, 19, (b'Pitch', 0x10), (b'Stands', 0x12)))


class Scene:
    def __init__(self, fox):
        self.all = light.read(fox)
        self.names = {self.all.text(e): e for e in self.all.entities.values() if self.all.text(e)}

    def value(self, name, prop):
        return round(self.all.number(self.names[name], prop), 3)

    def spot(self, name):
        return tuple(round(v, 3) for v in self.all.world(self.names[name].address)[0])


class Night(unittest.TestCase):
    def setUp(self):
        self.got = Scene(light.light_scene(game(), later(), 'nf'))

    def test_the_packs_lamps_that_are_on_replace_this_games(self):
        lamps = {n for n, e in self.got.names.items() if e.cls in light.LAMPS}
        self.assertEqual(lamps, {b'Flood', b'Room'})
        self.assertEqual(self.got.value(b'Flood', b'lumen'), round(1e7 * light.LIGHT_SCALE, 3))
        self.assertEqual(self.got.value(b'Room', b'lumen'), round(100 * light.LIGHT_SCALE, 3))

    def test_a_brighter_pitch_is_scaled_to_this_games(self):
        """The Allianz Arena's gets three times Camp Nou's light there; players and grass were too bright here."""
        lit = lambda fox: sum(light.on_pitch(light.read(fox), e) for e in light.read(fox).of(light.SPOT) if light.read(fox).text(e) == b'Flood')
        dim, bright = lit(later()), 1e9
        got = Scene(light.light_scene(game(), later(flood=bright), 'nf'))
        self.assertGreater(dim * 100, light.LIGHT_FULL)
        self.assertAlmostEqual(got.value(b'Flood', b'lumen') / (bright * light.LIGHT_SCALE * light.LIGHT_FULL / (dim * 100)), 1, 4)

    def test_a_lamp_under_a_turned_group_keeps_its_place(self):
        self.assertEqual(self.got.spot(b'Room'), (-30, 5, 8))
        self.assertEqual(self.got.spot(b'Cube'), (-30, 0, 10))
        for name in (b'Room', b'Cube'):
            self.assertEqual(self.got.all.handle(self.got.names[name], b'parent'), 0)

    def test_no_link_to_an_entry_that_is_not_there(self):
        self.assertEqual(light.dangling(self.got.all), [])

    def test_the_floodlight_list_names_the_new_ones(self):
        self.assertEqual(self.got.all.handles(self.got.names[b'Array'], b'spotLights'), [self.got.names[b'Flood'].address])

    def test_a_group_forgets_the_lamps_that_went(self):
        self.assertEqual(self.got.all.handles(self.got.names[b'Rooms'], b'children'), [0x130])

    def test_the_file_ends_as_the_games_own_do(self):
        fox = light.light_scene(game(), later(), 'nf')
        self.assertEqual(len(fox) % 16, 0)
        self.assertEqual(fox[-16:], b'\0\0end' + bytes(11))

    def test_this_games_own_entries_and_night_stay(self):
        self.assertIn(b'Probe', self.got.names)
        self.assertEqual(self.got.value(b'Atmosphere', b'northAngle'), 53)

    def test_every_name_is_in_the_string_table(self):
        fox = light.light_scene(game(), later(), 'nf')
        have = {h for _, h, _ in s.fox2_strings(fox)}
        for h, _ in light.read(fox).listed():
            self.assertIn(h, have)


class Choices(unittest.TestCase):
    def test_a_pack_that_does_not_light_its_pitch_keeps_this_games_floodlights(self):
        got = Scene(light.light_scene(game(), later(flood=10), 'nf'))
        lamps = {n: got.value(n, b'lumen') for n, e in got.names.items() if e.cls in light.LAMPS}
        self.assertEqual(lamps[b'Flood'], 5e6)
        self.assertNotIn(b'Stand', lamps)
        self.assertIn(b'Room', lamps)
        self.assertLessEqual(set(light.dangling(got.all)), set(light.dangling(light.read(game()))))      # the kept lamp's

    def test_same_name_twice_gets_another(self):
        more = lamp(b'Probe', 0x70, (1, 2, 3), 100, parent=0x12, cls=b'PointLight')
        got = Scene(light.light_scene(game(), later(more=more), 'nf'))
        self.assertEqual(got.names[b'Probe'].cls, s.strcode(b'TppLightProbe'))
        self.assertIn(b'Probe_later', got.names)

    def test_by_day_only_the_sun_and_the_shadow_change(self):
        got = Scene(light.light_scene(game(), later(), 'df'))
        self.assertEqual(got.value(b'Atmosphere', b'northAngle'), 69)
        self.assertEqual(got.value(b'Atmosphere', b'sunLux'), 530)         # this game's brightness
        self.assertEqual(got.all.whole(got.names[b'Time'], b'hour'), 15)
        self.assertEqual(got.value(b'Shadow', b'shadowBlurRadius'), 2.5)
        self.assertEqual(got.value(b'Flood', b'lumen'), 5e6)

    def test_time_of_day(self):
        self.assertEqual(light.read(later()).text(light.time_span(light.read(later()), 'night')), b'TimeSpan1900_night_w')
        self.assertEqual(light.read(later()).text(light.time_span(light.read(later()), 'day')), b'TimeSpan1500_day')

    def test_a_list_of_children_is_read_whole(self):
        scene = light.read(later())
        stands = next(e for e in scene.entities.values() if scene.text(e) == b'Stands')
        self.assertEqual(scene.handles(stands, b'children'), [0x30, 0x40, 0x60])

    def test_a_name_twice_in_the_string_table(self):
        fox, row = game(), struct.pack('<QI', s.strcode(b'Cube'), 4) + b'Cube'
        at = struct.unpack_from('<I', fox, 12)[0]
        got = light.light_scene(fox[:at] + row + fox[at:], later(), 'nf')
        self.assertEqual(light.read(got).data(), got)
        self.assertIn(b'Room', {text for _, _, text in s.fox2_strings(got)})

    def test_a_scene_without_times_changes_nothing(self):
        self.assertIsNone(light.light_scene(game(), game(), 'nf'))

    def test_too_many_lamps_lose_the_dimmest(self):
        more = [e for i in range(light.MOST_LAMPS + 5) for e in lamp(b'L%d' % i, 0x1000 + 2 * i, (60, 5, 0), 50 + i, parent=0x12, cls=b'PointLight')]
        got = Scene(light.light_scene(game(), later(more=more), 'nf'))
        lamps = {n for n, e in got.names.items() if e.cls in light.LAMPS}
        self.assertEqual(len(lamps), light.MOST_LAMPS)
        self.assertIn(b'Flood', lamps)
        self.assertNotIn(b'L0', lamps)


class Files(unittest.TestCase):
    def test_four_scenes_from_two(self):
        head = b'foxfpkd\0' + bytes(0x28)
        wrap = lambda fox: s.fpk_write(head, [('/Assets/x.fox2', fox)])
        path = 'Asset/model/bg/st009/light/#Win/light_st009_{}.fpkd'
        other = {path.format(x): wrap(game()) for x in ('df', 'dr', 'nf', 'nr')}
        pack = {path.format('af'): wrap(later())}
        light.own_lights(other, pack, 'st009', quiet)
        for x in ('nf', 'nr'):
            self.assertIn(b'Room', Scene(s.fpk_read(other[path.format(x)])[0][1]).names)
        self.assertNotIn(b'Room', Scene(s.fpk_read(other[path.format('df')])[0][1]).names)
        self.assertEqual(len(other), 4)

    def test_lights_that_cannot_be_read_leave_this_games(self):
        head = b'foxfpkd\0' + bytes(0x28)
        path = 'Asset/model/bg/st009/light/#Win/light_st009_{}.fpkd'
        mine = s.fpk_write(head, [('/Assets/x.fox2', game())])
        lines = []
        for broken in (s.fpk_write(head, [('/Assets/x.fox2', later()[:900])]), b'junk'):
            other = {path.format('nf'): mine}
            light.own_lights(other, {path.format('af'): broken}, 'st009', lines.append)
            self.assertEqual(other, {path.format('nf'): mine})
        self.assertEqual(len(lines), 2)


if __name__ == '__main__':
    unittest.main()
