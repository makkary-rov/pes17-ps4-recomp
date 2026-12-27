# SPDX-License-Identifier: GPL-2.0-or-later
"""Cut scenes (.fdc) of later games (Football Life, PES 2021) as this game's.

A .fdc is a bundle: u32 count, count x (offset, size, name offset), the data, the names. Entry 0 is
the scene, the others are the files it uses, under their paths. Later games leave animations and
skeletons as 4-byte stubs and load them separately; this game waits for ever on a stub.

The scene: u32 count, count x (offset, size, offset of the track type), the tracks, the types. A type
is a C string of one character, or empty (type 0); it gives the layout of the track. Field mappings were derived from the 804 scenes that both
games have; see docs/modding/stadiums.md."""
import collections
import re
import struct

STUB = 4


def bundle_read(d):
    """The (name, data) files of a .fdc."""
    out = []
    for i in range(struct.unpack_from('<I', d)[0]):
        at, size, name = struct.unpack_from('<3I', d, 4 + 12 * i)
        out.append((d[name:d.index(b'\0', name)].decode(), d[at:at + size]))
    return out


def bundle_write(files):
    """A .fdc; the game's own come back byte for byte."""
    at = 4 + 12 * len(files)
    name_at = at + sum(len(d) for _, d in files)
    table, names = b'', b''
    for name, d in files:
        table += struct.pack('<3I', at, len(d), name_at + len(names))
        at += len(d)
        names += name.encode() + b'\0'
    return struct.pack('<I', len(files)) + table + b''.join(d for _, d in files) + names


def scene_read(m):
    """The tracks of a scene: [(type, data)]."""
    rows = [struct.unpack_from('<3I', m, 4 + 12 * i) for i in range(struct.unpack_from('<I', m)[0])]
    return [(m[kind], m[at:at + size]) for at, size, kind in rows]


def scene_write(tracks):
    at = 4 + 12 * len(tracks)
    kinds = at + sum(len(d) for _, d in tracks)
    table, names = b'', b''
    for kind, d in tracks:
        table += struct.pack('<3I', at, len(d), kinds + len(names))
        at += len(d)
        names += bytes([kind, 0]) if kind else b'\0'
    out = struct.pack('<I', len(tracks)) + table + b''.join(d for _, d in tracks) + names
    return out + bytes(-len(out) % 4)


def _split(q):
    """Two u16 of the later games are two u32 here."""
    return struct.pack('<2I', *struct.unpack_from('<2H', q))


def _fade(q):
    return q[0:4] + q[8:16] + q[20:44] + bytes(12)


# where the later games keep each of the 20 switches of _picture: (byte, bit)
PICTURE_BITS = ((130, 0), (131, 0), (131, 1), (131, 2), (131, 3), (132, 0), (135, 1), (136, 0), (136, 1), (136, 2),
                (136, 3), (139, 0), (139, 0), (140, 0), (135, 1), (142, 0), (142, 0), (138, 0), (143, 1), (143, 0))


def _picture(q):
    """Depth of field and filter switches: one byte each here, packed in bits in the later games."""
    return q[:2] + bytes(2) + q[2:130] + bytes(q[i] >> bit & 1 for i, bit in PICTURE_BITS) + q[144:156]


GROUP = 10      # people the later games fade in and out together; this game's versions of the same scenes have none


def _person(q):
    shown = q[288:292]
    if shown[2] == GROUP:
        shown = bytes([shown[0], shown[1] or 1, 0, shown[3]])
    return _split(q) + q[4:288] + shown + q[292:]


def _group_track(kind, data):
    """Whether a track only serves that group: its fade, and the two tracks of type 7 that go with it."""
    n, = struct.unpack_from('<I', data)
    return kind == 0 and n == GROUP or kind == 7 and n in (0, GROUP)


def _extra(q):
    """People and objects: models are named by their .xml here."""
    path = q[32:160].split(b'\0')[0]
    if path.endswith(b'.fpk'):
        q = q[:32] + (path[:-4] + b'.xml').ljust(128, b'\0') + q[160:]
    return _split(q) + q[4:424] + bytes([0, q[428], 0, 0]) + q[432:444]


def _older_extra(q):
    """PES 2018's: this game's layout already, but for the two u16 in front."""
    return _split(q) + q[4:]


def _camera(q):
    w = [q[i:i + 4] for i in range(140, 284, 4)]
    tail = w[0:6] + [bytes([q[165], 0, q[168], 0]), bytes(4), b'\0\0' + w[9][:2], w[9][2:] + w[10][:2]] + w[11:27]
    # two sets of lens values, interleaved in the later games
    tail += [w[28], w[30], w[32], w[34], w[35], bytes(8), w[29], w[31], w[33]]
    return q[:8] + struct.pack('<I', struct.unpack_from('<H', q, 10)[0]) + q[12:140] + b''.join(tail)


def camera_paths(tracks):
    """[(type, bytes)] with the path of the shot a camera without one names in the later games; here nothing can be named."""
    shots = {struct.unpack_from('<I', d)[0]: d for kind, d in tracks if kind == 6 and len(d) == 284 and d[12]}
    out = []
    for kind, d in tracks:
        other = shots.get(struct.unpack_from('<H', d, 8)[0]) if kind == 6 and len(d) == 284 and not d[12] else None
        out.append((kind, d[:12] + other[12:164] + d[164:] if other else d))
    return out


def _same(q):
    return q


# type -> (size in the later games, size here, conversion)
OLDER_FADES = (56, 60)      # PES 2018 to 2020: no second word; the shorter one also lacks the last
OLDER_EXTRA = 440           # PES 2018
TRACKS = {
    0: (64, 48, _fade), 1: (156, 164, _picture), 2: (92, 96, lambda q: _split(q) + q[4:]), 3: (188, 188, _same),
    4: (364, 368, _person), 5: (444, 444, _extra), 6: (284, 284, _camera), 7: (324, 324, _same),
}


def track_older(kind, data):
    """One track in this game's layout. ValueError for a type or size that is not known."""
    if kind == 0 and len(data) in OLDER_FADES:
        data = (data[:4] + bytes(4) + data[4:]).ljust(64, b'\0')
    if kind == 5 and len(data) == OLDER_EXTRA:
        return _older_extra(data)
    size, here, convert = TRACKS.get(kind, (0, 0, None))
    if len(data) != size:
        raise ValueError(f'track type {kind:#x} with {len(data)} bytes')
    out = convert(data)
    assert len(out) == here
    return out


MOTION = 0x90       # where the motion of an animation (.gani) starts
JOINTS, PIECES = 15, 27         # of a person's body
ARMS, LEGS = (3, 5), (11, 13)   # joints made of other pieces in the later games


def time_steps(frames):
    """The steps between the keys of a piece that does not move: one byte each, a power of two of them."""
    n = 1
    while frames > 255 * n:
        n *= 2
    ends = [-(-frames * i // n) for i in range(n + 1)]
    return [b - a for a, b in zip(ends, ends[1:])] if frames else []


def _still(frames):
    """A rotation piece without rotation: 39 bits per key, 8 bits of time step between two keys."""
    bits, at = 0, 39
    for step in time_steps(frames):
        bits |= step << at
        at += 47
    size = (at + 7) // 8
    return bits.to_bytes(size + size % 2, 'little')


def animation_older(d):
    """A person's body animation (.gani) with this game's pieces: here the arms have a second rotation,
    which the later games leave out, and the legs lack the position those have. Both games have the
    same 27 pieces, so the wrong ones bend people and can crash the game. Any other file comes back
    as it is."""
    if len(d) < MOTION + 20 or struct.unpack_from('<2I', d, MOTION) != (JOINTS, PIECES):
        return d
    table = struct.unpack_from(f'<{JOINTS}I', d, MOTION + 20)
    joints, starts = [], []
    for at in table:
        at += MOTION
        rows = [struct.unpack_from('<IHBB', d, at + 8 + 8 * i) for i in range(d[at + 4])]
        rows = [(at + 8 + 8 * i + r[0], r[2], r[3]) for i, r in enumerate(rows)]
        joints.append((d[at:at + 4], d[at + 5:at + 8], rows))
        starts += [r[0] for r in rows]
    if [len(joints[n][2]) for n in ARMS + LEGS] != [3, 3, 4, 4]:
        return d
    ends = dict(zip(sorted(starts), sorted(starts)[1:] + [MOTION + struct.unpack_from('<I', d, 0x70)[0]]))
    frames = struct.unpack_from('<I', d, MOTION + 12)[0]
    pieces = [[(kind, bits, d[at:ends[at]]) for at, kind, bits in rows] for _, _, rows in joints]
    for n in ARMS:
        pieces[n].insert(1, (0x80, 12, _still(frames)))
    for n in LEGS:
        del pieces[n][1]
    first = table[0] + sum(8 + 8 * len(p) for p in pieces)
    offsets, rows, data, i = [], b'', b'', 0
    for (joint, flags, _), own in zip(joints, pieces):
        offsets.append(table[0] + len(rows))
        rows += joint + bytes([len(own)]) + flags
        for kind, bits, piece in own:
            rows += struct.pack('<IHBB', first + len(data) - table[0] - len(rows), i, kind, bits)
            data, i = data + piece, i + 1
    motion = d[MOTION:MOTION + 20] + struct.pack(f'<{JOINTS}I', *offsets)
    motion += d[MOTION + len(motion):MOTION + table[0]] + rows + data
    motion += bytes(-len(motion) % 16)
    head = bytearray(d[:MOTION])
    struct.pack_into('<I', head, 8, MOTION + len(motion))
    struct.pack_into('<I', head, 0x70, len(motion))
    return bytes(head) + motion


class StockScenes:
    """This game's scene archive: the files its own scenes contain, and its loose ones."""
    def __init__(self, archive):
        self.archive, self.inside = archive, {}
        for key in archive.files:
            if key.endswith('.fdc') and '/fixdemo/' in key:
                for name, d in bundle_read(archive.read(key))[1:]:
                    self.inside.setdefault(name.lower(), d)

    def find(self, name):
        """The file a scene calls `name` (cpk_dat/...), or None."""
        low = name.lower()
        if low in self.inside:
            return self.inside[low]
        path = low.removeprefix('cpk_dat/')
        return self.archive.read(path) if path in self.archive.files else None

    def events_like(self, name):
        """The event file (.seq) whose name is closest to `name`: their event numbers differ between
        the games, so the later game's own cannot be used."""
        low = name.lower()
        shared = lambda n: next((i for i, (x, y) in enumerate(zip(low, n)) if x != y), min(len(low), len(n)))
        near = [(shared(n), n) for n in self.inside if n.endswith('.seq')]
        return self.inside[max(near)[1]] if near else None


def separate_files(d, have):
    """{path: data} of the animations and skeletons inside a .fdc that are not among the archive files
    `have` (lower case). The game reads these two kinds as files of their own as well (each one inside a
    stock scene also is one), and waits for ever for one it cannot find."""
    return {n.removeprefix('cpk_dat/'): data for n, data in bundle_read(d)[1:]
            if n.lower().endswith(('.gani', '.ask')) and n.lower().removeprefix('cpk_dat/') not in have}


def settings_for(d, theirs, own):
    """The settings track (type 1) of the .fdc `d`, with the tunnel `theirs` in its path made `own`."""
    q = next(t for kind, t in scene_read(bundle_read(d)[0][1]) if kind == 1)
    path = q[4:132].split(b'\0')[0].replace(theirs.encode(), own.encode())
    return q[:4] + path.ljust(128, b'\0') + q[132:]


def scene_older(d, stock, later=None, name=None, settings=None):
    """A later game's .fdc for this game. `later(path)` supplies files only that game has. `settings` is
    the settings track for a scene with cameras that has none: light, and which parts of the stadium are
    drawn. The later games leave it out of their tunnels; here the pitch then shows in them. Returns the
    new bytes and {file name: what was done} for files that are not this game's own. ValueError when
    a file cannot be found or a track is not known."""
    files = bundle_read(d)
    tracks = scene_read(files[0][1])
    tracks = [(k, track_older(k, t)) for k, t in camera_paths(tracks) if not _group_track(k, t)]
    kinds = [k for k, _ in tracks]
    if settings and 6 in kinds and 1 not in kinds:
        tracks.insert(1 if kinds[0] == 0 else 0, (1, settings))     # the game's own come second, behind the fade
    out, notes = [(name or files[0][0], scene_write(tracks))], collections.OrderedDict()
    for path, data in files[1:]:
        kind = path.rsplit('.', 1)[-1].lower()
        if kind == 'seq' or len(data) == STUB:
            new = stock.find(path)
            if new is None and kind == 'seq':
                new = stock.events_like(path)
                notes[path] = 'events of the closest animation'
            if new is None and later:
                new = later(re.sub('^cpk_dat/', '', path))
                notes[path] = 'from the later game'
            if new is None:
                raise ValueError(f'{path} not found')
            data = new
        if kind == 'gani':
            data = animation_older(data)
        out.append((path, data + bytes(-len(data) % 4)))
    return bundle_write(out), notes
