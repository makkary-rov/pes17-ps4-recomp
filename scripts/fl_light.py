# SPDX-License-Identifier: GPL-2.0-or-later
"""A later game's stadium lights (PES 2021, Football Life) in this game's light scenes.

Later stadiums have two light scenes, `af` (dry) and `ar` (rain), with several times of day in each;
this game has four, `df`, `dr`, `nf` and `nr`. The lamps, light blockers and the sun are the same
entities in both games. The rest of this game's scene stays, as its light probes, sky and exposure
belong together. See docs/modding/stadiums-native.md.
"""
import math
import re
import struct

from fl_stadium import fox2_strings, fpk_read, fpk_write, strcode

SPOT, POINT, CUBE, LOCATOR = (strcode(x) for x in (b'SpotLight', b'PointLight', b'LightOccludeCube', b'Locator'))
LAMPS = {SPOT, POINT}
DATA_SET, SPAN, PROXY, ARRAY, SUN, CLOCK, SHADOW, LATER_SHADOW = (strcode(x) for x in (
    b'DataSet', b'TimeSpan', b'TimeOfDayObjectProxy', b'GlobalLightArray', b'TppAtmosphere', b'TimeController',
    b'GrPrecomputeShadowSettings', b'GrShadowSettings'))
POINTER, HANDLE, LINK = 13, 21, 22      # property kinds that name another entity
# Football Life's Camp Nou gets 852 on its pitch at night by the sum below, this game's own 7968.
LIGHT_SCALE = 9.4
LIGHT_FULL = 853            # one that gets more there is scaled less: the exposure here is this game's
# Below this a pack does not light its pitch with lamps (most do not: 0 to 174); this game's floodlights stay then.
PITCH_LIT = 300
MOST_LAMPS = 317            # as many as this game's fullest stadium has (st046, night)
# Where the sun stands. Its brightness stays this game's: the light probes are made for it.
SUN_PLACE = (b'northAngle', b'latitude', b'longitude', b'gmtTimeDifference', b'year', b'month', b'day', b'fixedFallingMoonDir',
             b'fixedFallingSunDir', b'fixedLightDirMoonRise', b'fixedLightDirMoonSet', b'fixedLightDirSunRise',
             b'fixedLightDirSunSet', b'fixedRisingMoonDir', b'fixedRisingSunDir')
SHADOW_VALUES = (b'shadowOpacity', b'shadowContrast', b'shadowBlurRadius', b'maskedShadowOpacity', b'maskedShadowContrast', b'maskedShadowBlurRadius')
SHARED = (b'transform', b'shearTransform', b'pivotTransform')


class Entity:
    def __init__(self, fox, o):
        fixed, dynamic, at = struct.unpack_from('<HHI', fox, o + 0x24)
        self.address, = struct.unpack_from('<Q', fox, o + 0x0a)
        self.cls, = struct.unpack_from('<Q', fox, o + 0x1c)
        self.head, self.fixed, self.props, p = bytearray(fox[o:o + at]), fixed, {}, o + at
        for _ in range(fixed + dynamic):
            name, size = struct.unpack_from('<Q', fox, p)[0], struct.unpack_from('<H', fox, p + 14)[0]
            self.props[name] = bytearray(fox[p:p + size])
            p += size
        self.end = p

    def copy(self, address):
        new = object.__new__(Entity)
        new.address, new.cls, new.head, new.fixed = address, self.cls, bytearray(self.head), self.fixed
        new.props = {k: bytearray(v) for k, v in self.props.items()}
        struct.pack_into('<Q', new.head, 0x0a, address)
        return new

    def slots(self):
        """(property, offset) of every reference to another entity."""
        for d in self.props.values():
            kind, box, count = struct.unpack_from('<2BH', d, 8)
            if kind in (POINTER, HANDLE, LINK):
                step, first = (32, 24) if kind == LINK else (16, 8) if box == 2 else (8, 0)
                for i in range(count):
                    yield d, 32 + step * i + first

    def data(self):
        body = [bytes(d) for d in self.props.values()]
        struct.pack_into('<2I', self.head, 0x2c, len(self.head) + sum(map(len, body[:self.fixed])), len(self.head) + sum(map(len, body)))
        return bytes(self.head) + b''.join(body)


class Scene:
    def __init__(self, fox):
        _, _, count, self.strings_at, o = struct.unpack_from('<5I', fox)
        self.head, self.tail, self.entities = fox[:o], fox[self.strings_at:], {}
        self.names = {h: t for _, h, t in fox2_strings(fox)}
        for _ in range(count):
            e = Entity(fox, o)
            self.entities[e.address] = e
            o = e.end

    def of(self, *classes):
        return [e for e in self.entities.values() if e.cls in classes]

    def text(self, e):
        d = e.props.get(strcode(b'name'))
        return self.names.get(struct.unpack_from('<Q', d, 32)[0]) if d else None

    def value(self, e, name, form, default=0):
        d = e.props.get(strcode(name))
        return struct.unpack_from(form, d, 32) if d and len(d) >= 32 + struct.calcsize(form) else (default,) * len(struct.unpack(form, bytes(struct.calcsize(form))))

    def number(self, e, name, default=0.0):
        return self.value(e, name, '<f', default)[0]

    def whole(self, e, name):
        return self.value(e, name, '<I')[0]

    def handle(self, e, name):
        return self.value(e, name, '<Q')[0]

    def handles(self, e, name):
        """The entities a list or link property names."""
        d = e.props.get(strcode(name))
        return [struct.unpack_from('<Q', p, at)[0] for p, at in e.slots() if p is d]

    def world(self, address, seen=()):
        """(place, turn, scale) of an entity through all the groups it hangs under."""
        e = self.entities[address]
        t = self.entities.get(self.handle(e, b'transform'))
        at, turn, size = (0.0,) * 3, (0.0, 0.0, 0.0, 1.0), (1.0,) * 3
        if t:
            at, turn = self.value(t, b'transform_translation', '<3f'), self.value(t, b'transform_rotation_quat', '<4f')
            size = self.value(t, b'transform_scale', '<3f')
        up = self.handle(e, b'parent')
        if up in self.entities and up not in seen:
            at2, turn2, size2 = self.world(up, (*seen, address))
            at = tuple(a + b for a, b in zip(rotate(turn2, [x * y for x, y in zip(at, size2)]), at2))
            turn, size = turned(turn2, turn), tuple(x * y for x, y in zip(size, size2))
        return at, turn, size

    def listed(self):
        """[(name hash, address)] of the data list."""
        d = self.of(DATA_SET)[0].props[strcode(b'dataList')]
        return [struct.unpack_from('<2Q', d, 32 + 16 * i) for i in range(struct.unpack_from('<H', d, 10)[0])]

    def data(self):
        body = b''.join(e.data() for e in self.entities.values())
        out = bytearray(self.head) + body
        struct.pack_into('<2I', out, 8, len(self.entities), len(out))
        have = {h for _, h, _ in fox2_strings(struct.pack('<4I', 0, 0, 0, 16) + self.tail)}
        more = b''.join(struct.pack('<QI', h, len(t)) + t for h, t in self.names.items() if h not in have)
        if not more:
            return bytes(out) + self.tail
        used = max((o - 16 + 12 + len(t) for o, _, t in fox2_strings(struct.pack('<4I', 0, 0, 0, 16) + self.tail)), default=0)
        out += self.tail[:used] + more + bytes(8)
        return bytes(out) + bytes(-len(out) % 16) + b'\0\0end' + bytes(11)


read = Scene


def turned(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def rotate(q, v):
    return turned(turned(q, (*v, 0.0)), (-q[0], -q[1], -q[2], q[3]))[:3]


def dangling(scene):
    """[(class, address)] of the references to entities the scene does not have."""
    return [(e.cls, a) for e in scene.entities.values() for d, at in e.slots()
            if (a := struct.unpack_from('<Q', d, at)[0]) and a not in scene.entities]


def on_pitch(scene, e):
    """About how much light a spotlight gives nine points of the pitch, on average."""
    if e.cls != SPOT:
        return 0.0
    at, turn, _ = scene.world(e.address)
    aim = rotate(turn, scene.value(e, b'reachPoint', '<3f'))
    size = math.hypot(*aim)
    edge = math.cos(math.radians(scene.number(e, b'umbraAngle') / 2))
    if not size or edge > 0.99999:
        return 0.0
    strength = scene.number(e, b'lumen') * scene.number(e, b'powerScale', 1.0) / (2 * math.pi * (1 - edge))
    total = 0.0
    for x in (-40, 0, 40):
        for z in (-25, 0, 25):
            to = (x - at[0], -at[1], z - at[2])
            far = math.hypot(*to)
            if 1 < far <= 1.3 * scene.number(e, b'outerRange') and sum(a * b for a, b in zip(to, aim)) / far / size >= edge:
                total += strength / far ** 2 * abs(to[1]) / far
    return total / 9


def time_span(scene, part):
    """The `day` or `night` time of a later scene: the one named so (winter's night, when there are two), else by its hour."""
    def hour(e):
        s = [scene.entities[a] for a in scene.handles(e, b'settings') if a in scene.entities]
        return scene.whole(s[0], b'dateTimeHour') + scene.whole(s[0], b'dateTimeMinute') / 60 if s else 0
    spans = scene.of(SPAN)
    named = [e for e in spans if part.encode() in (scene.text(e) or b'').lower()]
    if part == 'day':
        return min(named or spans, key=lambda e: abs(hour(e) - 15), default=None)
    return max(named or spans, key=hour, default=None)


def lamps_on(scene, span):
    """The lamps switched on at a time of day: those under the groups its proxies name."""
    under = {}
    for e in scene.entities.values():
        under.setdefault(scene.handle(e, b'parent'), []).append(e.address)
    todo = [a for p in under.get(span.address, []) if scene.entities[p].cls == PROXY for a in scene.handles(scene.entities[p], b'targetObjects')]
    seen = set()
    while todo:
        a = todo.pop()
        if a and a in scene.entities and a not in seen:
            seen.add(a)
            todo += under.get(a, [])
    return [e for e in scene.of(*LAMPS) if e.address in seen and any(scene.value(e, b'enable', '<B', 1))]


def carry(mine, pack, wanted):
    """Add the pack's entities `wanted` to `mine`, each at its own place without the groups above it, with the
    points they name. Returns {address in the pack: new entity}."""
    todo, new, taken = list(wanted), {}, {a for a in mine.entities}
    free = (max(taken) + 0xfff) & ~0xf
    names = {h for h, _ in mine.listed()}
    rows = []

    def add(e):
        nonlocal free
        new[e.address] = c = e.copy(free)
        mine.entities[free] = c
        free += 0x10
        return c
    while todo:
        e = todo.pop(0)
        if e.address in new:
            continue
        c = add(e)
        at, turn, size = pack.world(e.address)
        for part in SHARED:
            t = pack.entities.get(pack.handle(e, part))
            if t and t.address not in new:
                t = add(t)
                if part == b'transform':
                    for name, v in ((b'transform_translation', at), (b'transform_rotation_quat', turn), (b'transform_scale', size)):
                        struct.pack_into(f'<{len(v)}f', t.props[strcode(name)], 32, *v)
        if strcode(b'parent') in c.props:
            struct.pack_into('<Q', c.props[strcode(b'parent')], 32, 0)
        children = c.props.get(strcode(b'children'))
        if children:
            struct.pack_into('<H', children, 10, 0)
            struct.pack_into('<H', children, 14, 32)
            del children[32:]
        for name in (b'lightArea', b'innerArea', b'lookAtPoint'):
            todo += [pack.entities[a] for a in pack.handles(e, name) if a in pack.entities]
        text = pack.text(e) or b'Later'
        while strcode(text) in names:
            text += b'_later'
        if strcode(b'name') in c.props:
            struct.pack_into('<Q', c.props[strcode(b'name')], 32, strcode(text))
        names.add(strcode(text))
        mine.names[strcode(text)] = text
        rows.append((strcode(text), c.address))
    home = mine.of(DATA_SET)[0]
    for c in new.values():
        for d, at in c.slots():
            was, = struct.unpack_from('<Q', d, at)
            to = new.get(was)
            if d is c.props.get(strcode(b'dataSet')):
                struct.pack_into('<Q', d, at, home.address)
                continue
            struct.pack_into('<Q', d, at, to.address if to else 0)
            if d[8] == LINK and to:
                struct.pack_into('<Q', d, at - 8, struct.unpack_from('<Q', to.props[strcode(b'name')], 32)[0])
        for h in [struct.unpack_from('<Q', d, i)[0] for d in c.props.values() for i in range(32, len(d) - 7, 8)] + [c.cls, *c.props]:
            if h in pack.names:
                mine.names.setdefault(h, pack.names[h])
    set_list(home.props, b'dataList', [struct.pack('<2Q', *r) for r in mine.listed() + rows])
    return new


def set_list(props, name, rows):
    set_rows(props[strcode(name)], rows)


def set_rows(d, rows):
    data = b''.join(rows)
    d[32:] = data + bytes(-len(data) % 16)
    struct.pack_into('<H', d, 10, len(rows))
    struct.pack_into('<H', d, 14, len(d))


def leave_out(scene, gone):
    """Take entities, and the transforms only they have, out of the scene."""
    out = {e.address for e in gone}
    out |= {scene.handle(e, part) for e in gone for part in SHARED}
    out.discard(0)
    home = scene.of(DATA_SET)[0]
    set_list(home.props, b'dataList', [struct.pack('<2Q', h, a) for h, a in scene.listed() if a not in out])
    scene.entities = {a: e for a, e in scene.entities.items() if a not in out}
    for e in scene.entities.values():
        for name, d in e.props.items():
            kind, box, count = struct.unpack_from('<2BH', d, 8)
            if kind in (POINTER, HANDLE) and box in (1, 3):
                rows = struct.unpack_from(f'<{count}Q', d, 32)
                if out.intersection(rows):
                    set_rows(d, [struct.pack('<Q', a) for a in rows if a not in out])
        for d, at in e.slots():
            if struct.unpack_from('<Q', d, at)[0] in out:
                struct.pack_into('<Q', d, at, 0)


def take_values(mine, pack, theirs, ours, names):
    for a, b in zip(pack.of(theirs)[:1], mine.of(ours)[:1]):
        for h in map(strcode, names):
            if h in a.props and h in b.props and len(a.props[h]) == len(b.props[h]):
                b.props[h][32:] = a.props[h][32:]


def light_scene(fox, later, part, log=None):
    """This game's scene `fox` for `part` (df, dr, nf, nr) with the lights of the later game's scene `later`,
    or None when that one has no times of day."""
    mine, pack = Scene(fox), Scene(later)
    span = time_span(pack, 'day' if part[0] == 'd' else 'night')
    if not span:
        return None
    note = f'{part}: {(pack.text(span) or b"?").decode("latin1")}'
    if part[0] == 'd':
        take_values(mine, pack, SUN, SUN, SUN_PLACE)
        take_values(mine, pack, LATER_SHADOW, SHADOW, SHADOW_VALUES)
        settings = [pack.entities[a] for a in pack.handles(span, b'settings') if a in pack.entities]
        for clock in mine.of(CLOCK) if settings else ():
            for name, source in ((b'hour', b'dateTimeHour'), (b'minute', b'dateTimeMinute')):
                struct.pack_into('<I', clock.props[strcode(name)], 32, pack.whole(settings[0], source))
        note += ', sun'
    lamps = lamps_on(pack, span) if part != 'df' else []
    if lamps:
        lit = {e.address: on_pitch(pack, e) for e in lamps}
        own = sum(lit.values()) >= PITCH_LIT
        listed = {a for e in mine.of(ARRAY) for a in mine.handles(e, b'spotLights')}
        here = {e.address: on_pitch(mine, e) for e in mine.of(SPOT)}
        keep = set() if own else {a for a in here if a in listed or here[a] > 0.005 * sum(here.values())}
        leave_out(mine, [e for e in mine.of(SPOT, POINT, CUBE) if e.address not in keep])
        flood = {a for e in pack.of(ARRAY) for a in pack.handles(e, b'spotLights')} if own else set()
        room = max(0, MOST_LAMPS - len(keep))
        lamps.sort(key=lambda e: (e.address not in flood, -lit[e.address], -pack.number(e, b'lumen')))
        new = carry(mine, pack, lamps[:room] + pack.of(CUBE))
        scale = LIGHT_SCALE * min(1, LIGHT_FULL / max(sum(lit.values()), 1))
        for e in lamps[:room]:
            struct.pack_into('<f', new[e.address].props[strcode(b'lumen')], 32, pack.number(e, b'lumen') * scale)
        if own:
            for e in mine.of(ARRAY):
                set_list(e.props, b'spotLights', [struct.pack('<Q', new[a].address) for a in sorted(flood) if a in new])
        note += f', {len(lamps[:room])} of {len(lamps)} lamps, floodlights {"its own" if own else "of this game"}'
    if log:
        log(note)
    return mine.data()


def own_lights(other, files, tag, log=print):
    """Bring the pack's `light_stNNN_af/ar` scenes into the four light scenes already in `other`. Lights that
    cannot be read leave this game's in their place: the stadium works with those too."""
    found = {m[1]: d for k, d in files.items() if (m := re.search(rf'/light_{tag}_(a[fr])\.fpkd$', k.lower()))}
    for key in sorted(other):
        m = re.search(rf'/light_{tag}_([dn][fr])\.fpkd$', key.lower())
        later = m and (found.get('a' + m[1][1]) or found.get('af') or found.get('ar'))
        if not later:
            continue
        try:
            scene = next(d for _, d in fpk_read(later) if d[:4] == b'\xf2box')
            other[key] = fpk_write(other[key], [
                (name, (light_scene(d, scene, m[1], lambda t: log(f'{tag}: light {t}')) or d) if d[:4] == b'\xf2box' else d)
                for name, d in fpk_read(other[key])])
        except (ArithmeticError, LookupError, StopIteration, ValueError, struct.error) as e:
            log(f"{tag}: light {m[1]}: the pack's cannot be read ({type(e).__name__}: {e}), this game's is kept")
