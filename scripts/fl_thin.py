# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes the surroundings of a later game's stadium small enough for this game.

Football Life's Anfield has 3 million triangles around it (200 MB); this game's largest package of
surroundings is 22 MB. What looks smallest from the stadium goes first: whole pieces (a house, a car), never
part of one. Leaves are single cards; with distance fewer stay, each larger, so that a tree keeps its crown."""
import os
import re
import struct
from array import array
from concurrent.futures import ProcessPoolExecutor

NEAR = 60.0                     # metres; nothing counts as closer to the camera than this
CARD = 4                        # leaves are loose pieces of at most this many triangles
GROW = 2.2                      # a leaf grows at most this much
LEAVES = re.compile(r'Translucent|tree|leaf|leaves', re.I)
STEPS = 400                     # sizes are sorted into this many classes, GROWTH apart
GROWTH, LEAST = 1.03, 1e-5


def _tables(m):
    n0, n1, start0, _, start1, _ = struct.unpack_from('<6I', m, 0x20)
    blocks = {b: (c, start0 + o) for b, c, o in struct.iter_unpack('<HHI', m[0x40:0x40 + 8 * n0])}
    rows = {k: (start1 + o, n) for k, o, n in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1])}
    return blocks, rows


def fmdl_meshes(m):
    """The (positions, other vertex data, its stride, indices, whether they are leaves) of each mesh, or None
    for a model laid out in another way than the exporters' (two vertex buffers, one detail level)."""
    b, rows = _tables(m)
    if not {3, 4, 6, 7, 8, 9, 10, 12, 14, 16, 17} <= set(b) or not {2, 3} <= set(rows):
        return None
    buffers = [struct.unpack_from('<4I', m, b[14][1] + 16 * i) for i in range(b[14][0])]
    if [x[0] for x in buffers] != [0, 0, 1] or b[17][0] != b[3][0] or b[9][0] != b[3][0]:
        return None
    base, out = rows[2][0], []

    def name(i):
        size, off = struct.unpack_from('<HI', m, b[12][1] + 8 * i + 2)
        return m[rows[3][0] + off:rows[3][0] + off + size].decode('latin1')
    for i in range(b[3][0]):
        e = b[3][1] + 48 * i
        material, = struct.unpack_from('<H', m, e + 4)
        layout, count = struct.unpack_from('<2H', m, e + 8)
        first, used, face = struct.unpack_from('<2IQ', m, e + 16)
        n, _, _, at = struct.unpack_from('<2B2H', m, b[9][1] + 8 * i)
        streams = [struct.unpack_from('<4BI', m, b[10][1] + 8 * (at + k)) for k in range(n)]
        if layout != i or face != i or struct.unpack_from('<2I', m, b[17][1] + 8 * i) != (0, used) \
                or [x[0] for x in streams] != [0] + [1] * (n - 1) or n < 2 or streams[0][2] != 12 or len({x[2::2] for x in streams[1:]}) != 1:
            return None
        stride = streams[1][2]
        place, other = base + streams[0][4], base + buffers[1][2] + streams[1][4]
        shader, textures, _, link = struct.unpack_from('<H2BH', m, b[4][1] + 16 * material + 4)
        words = [name(struct.unpack_from('<H', m, b[8][1] + 4 * shader + 2)[0])]
        if textures:
            picture, = struct.unpack_from('<H', m, b[7][1] + 4 * link + 2)
            words.append(name(struct.unpack_from('<2H', m, b[6][1] + 4 * picture)[1]) if picture < b[6][0] else '')
        start = base + buffers[2][2] + 2 * first
        out.append((m[place:place + 12 * count], m[other:other + stride * count], stride, m[start:start + 2 * used],
                    any(LEAVES.search(w) for w in words)))
    return out


def pieces(mesh):
    """[(size over distance, whether it is a leaf, its triangles)]; triangles touching in a point are one piece."""
    place, _, _, index, leaves = mesh
    index, places, parent = array('H', index), {}, []
    ids = [places.setdefault(place[i:i + 12], len(places)) for i in range(0, len(place), 12)]
    parent = list(range(len(places)))

    def root(i):
        while parent[i] != i:
            parent[i] = i = parent[parent[i]]
        return i
    for k in range(0, len(index) - 2, 3):
        a, b, c = root(ids[index[k]]), root(ids[index[k + 1]]), root(ids[index[k + 2]])
        parent[b] = a
        parent[root(c)] = a
    groups = {}
    for k in range(0, len(index) - 2, 3):
        groups.setdefault(root(ids[index[k]]), []).append(k)
    point, out = array('f', place), []
    for triangles in groups.values():
        at = {3 * index[k + j] for k in triangles for j in range(3)}
        xs, ys, zs = [point[v] for v in at], [point[v + 1] for v in at], [point[v + 2] for v in at]
        x0, x1, y0, y1, z0, z1 = min(xs), max(xs), min(ys), max(ys), min(zs), max(zs)
        size = ((x1 - x0) ** 2 + (y1 - y0) ** 2 + (z1 - z0) ** 2) ** .5
        near = (min(x0 * x0, x1 * x1) * (x0 * x1 > 0) + min(z0 * z0, z1 * z1) * (z0 * z1 > 0)) ** .5
        out.append((size / max(NEAR, near), leaves and len(triangles) <= CARD, triangles))
    return out


def weigh(mesh):
    """The mesh's bytes by size class, [of leaves, of other pieces]."""
    import math
    out, index = [[0] * STEPS, [0] * STEPS], array('H', mesh[3])
    for size, leaf, triangles in pieces(mesh):
        step = min(STEPS - 1, max(0, int(math.log(max(size, LEAST) / LEAST) / math.log(GROWTH))))
        out[not leaf][step] += 6 * len(triangles) + (12 + mesh[2]) * len({index[k + j] for k in triangles for j in range(3)})
    return out


def smallest(weights, room):
    """The size over distance from which on pieces stay whole, so that the meshes fit `room` bytes."""
    total = [[sum(w[kind][i] for w in weights) for i in range(STEPS)] for kind in (0, 1)]
    for step in range(STEPS):
        limit = GROWTH ** step
        if sum(total[0][i] * min(1, GROWTH ** i / limit) + total[1][i] * (i >= step) for i in range(STEPS)) <= room:
            return LEAST * limit
    return LEAST * GROWTH ** STEPS


def thin(mesh, limit):
    """The mesh (positions, other data, indices) without the pieces below `limit`."""
    place, other, stride, index, _ = mesh
    index, point, new, order, scale = array('H', index), array('f', place), {}, array('H'), {}
    for i, (size, leaf, triangles) in enumerate(pieces(mesh)):
        share = min(1, size / limit)
        if share < 1 and (not leaf or (i * 0.6180339887) % 1 >= share):
            continue
        at = sorted({index[k + j] for k in triangles for j in range(3)})
        if share < 1:                           # the leaves that stay cover for those that go
            grow = min(GROW, share ** -.5)
            for axis in range(3):
                values = [point[3 * v + axis] for v in at]
                middle = (min(values) + max(values)) / 2
                for v in at:
                    scale[3 * v + axis] = middle + grow * (point[3 * v + axis] - middle)
        for v in at:
            new.setdefault(v, len(new))
        for k in triangles:
            order.extend(new[index[k + j]] for j in range(3))
    for i, value in scale.items():
        point[i] = value
    if not new:                                 # a mesh must have something: one triangle without a surface
        new, order = {0: 0}, array('H', [0, 0, 0])
    place = point.tobytes()
    return (b''.join(place[12 * v:12 * v + 12] for v in new), b''.join(other[stride * v:stride * (v + 1)] for v in new), order.tobytes())


def fmdl_stub(m):
    """The model drawing nothing, without its vertices: every mesh is one vertex and a triangle on it. None
    for a model with other buffers than two of vertices and one of indices."""
    b, rows = _tables(m)
    if not {3, 10, 14, 17} <= set(b) or 2 not in rows:
        return None
    buffers = [struct.unpack_from('<4I', m, b[14][1] + 16 * i) for i in range(b[14][0])]
    if [x[0] for x in buffers] != [0, 0, 1] or not b[3][0]:
        return None
    out = bytearray(m[:struct.unpack_from('<I', m, 0x30)[0]])
    parts = []
    for i, (_, size, off, _) in enumerate(buffers):
        widest = max([m[b[10][1] + 8 * k + 2] for k in range(b[10][0]) if m[b[10][1] + 8 * k] == i] + [16])
        data = m[rows[2][0] + off:rows[2][0] + off + min(size, widest)] if i < 2 else bytes(16)
        parts.append(data + bytes(-len(data) % 16))
    for k in range(b[10][0]):
        struct.pack_into('<I', out, b[10][1] + 8 * k + 4, 0)
    for i in range(b[3][0]):
        struct.pack_into('<H', out, b[3][1] + 48 * i + 10, 1)
        struct.pack_into('<2I', out, b[3][1] + 48 * i + 16, 0, 3)
    for i in range(b[17][0]):
        struct.pack_into('<2I', out, b[17][1] + 8 * i, 0, 3)
    return _with_buffers(m, out, parts)


def fmdl_rebuild(m, meshes):
    """The model with the (positions, other data, indices) of each mesh replaced."""
    b, _ = _tables(m)
    out, parts = bytearray(m[:struct.unpack_from('<I', m, 0x30)[0]]), [bytearray(), bytearray(), bytearray()]
    for i, (place, other, index) in enumerate(meshes):
        e = b[3][1] + 48 * i
        n, _, _, at = struct.unpack_from('<2B2H', m, b[9][1] + 8 * i)
        for k in range(n):
            struct.pack_into('<I', out, b[10][1] + 8 * (at + k) + 4, len(parts[k > 0]))
        struct.pack_into('<H', out, e + 10, len(place) // 12)
        struct.pack_into('<2I', out, e + 16, len(parts[2]) // 2, len(index) // 2)
        struct.pack_into('<2I', out, b[17][1] + 8 * i, 0, len(index) // 2)
        for part, data in zip(parts, (place, other, index)):
            part += data + bytes(-len(data) % 16)
    return _with_buffers(m, out, parts)


def _with_buffers(m, out, parts):
    """`out`, the model up to its buffers, followed by the buffers `parts` and what `m` has behind them."""
    b, _ = _tables(m)
    n0, n1, _, _, start1, _ = struct.unpack_from('<6I', m, 0x20)
    off = 0
    for i, part in enumerate(parts):
        struct.pack_into('<3I', out, b[14][1] + 16 * i + 4, len(part), off, struct.unpack_from('<I', m, b[14][1] + 16 * i + 12)[0])
        off += len(part)
    body, tail = b''.join(parts), bytearray()
    for i in range(n1):
        e = 0x40 + 8 * n0 + 12 * i
        kind, o, n = struct.unpack_from('<3I', m, e)
        part = body if kind == 2 else m[start1 + o:start1 + o + n]
        tail += bytes(-len(tail) % 16)
        struct.pack_into('<3I', out, e, kind, len(tail), len(part))
        tail += part
    struct.pack_into('<I', out, 0x34, len(tail))
    return bytes(out + tail)


def _thin(work):
    return thin(*work)


def thin_models(models, room):
    """The models brought down to about `room` bytes of meshes together, each None where nothing changes."""
    read = [fmdl_meshes(m) if m[:4] == b'FMDL' else None for m in models]
    work = [mesh for meshes in read for mesh in meshes or ()]
    if sum(len(p) + len(o) + len(i) for p, o, _, i, _ in work) <= room:
        return [None] * len(models)
    workers = max(1, min(8, (os.cpu_count() or 2) - 1))
    with ProcessPoolExecutor(workers) as pool:
        chunk = max(1, len(work) // (4 * workers))
        limit = smallest(list(pool.map(weigh, work, chunksize=chunk)), room)
        done = iter(list(pool.map(_thin, [(mesh, limit) for mesh in work], chunksize=chunk)))
    return [meshes and fmdl_rebuild(m, [next(done) for _ in meshes]) for m, meshes in zip(models, read)]
