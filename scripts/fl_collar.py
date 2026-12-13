# SPDX-License-Identifier: GPL-2.0-or-later
"""Football Life's (PES 2021) collar models on this game's own collar layout.

This game looks for collar_NNN.fmdl by number without a limit, but a collar of the later game names shaders it
does not have (`_NC`, with a vertex colour and a pattern picture) and crashes it. The shape, the bones and the
places on the kit texture are the same in both games; the materials and the second texture coordinates (a shared
picture of creases) are this game's. docs/modding/kits.md, "Collars".
"""
import struct

from fl_kits import ftex_info, mip_bytes
from fl_stadium import write_ftex

TEMPLATE = 116                  # a collar of this game: the outer part, then the inside of the neck
MASK_DIR = 'Asset/model/character/uniform/nocloth/#windx11'
REACH = .04                     # metres from the shirt within which a collar is bent to meet it
MASK_SCALE = 2.55               # this game's masks reach 182 to 189, the later game's 72
POSITION, WEIGHTS, NORMAL, BONES, UV, CREASES, TANGENT = 0, 1, 2, 7, 8, 9, 14


class Model:
    """The tables of an FMDL: `blocks` {id: (entries, bytes)}, `data` {id: bytes}, `names`."""
    SIZES = {0: 48, 1: 8, 2: 32, 3: 48, 4: 16, 5: 68, 6: 4, 7: 4, 8: 4, 9: 8, 10: 8, 11: 4, 12: 8, 13: 32, 14: 16,
             16: 16, 17: 8, 18: 8, 20: 128}

    def __init__(self, m):
        if m[:4] != b'FMDL':
            raise ValueError('not a model')
        n0, n1, start0, _, start1, _ = struct.unpack_from('<6I', m, 0x20)
        self.head, self.blocks, self.data = m[:0x40], {}, {}
        for block, count, at in struct.iter_unpack('<HHI', m[0x40:0x40 + 8 * n0]):
            if block not in self.SIZES:
                raise ValueError(f'model block {block} is not known')
            self.blocks[block] = count, m[start0 + at:start0 + at + count * self.SIZES[block]]
        for block, at, size in struct.iter_unpack('<3I', m[0x40 + 8 * n0:0x40 + 8 * n0 + 12 * n1]):
            self.data[block] = m[start1 + at:start1 + at + size]
        self.names = [self.data[3][at:at + size].decode('latin1') for size, at in self.rows(12, '<2xHI')]

    def rows(self, block, fmt):
        return list(struct.iter_unpack(fmt, self.blocks[block][1]))

    def pack(self):
        text, records = b'', b''
        for name in self.names:
            records += struct.pack('<2HI', 3, len(name), len(text))
            text += name.encode('latin1') + b'\0'
        self.blocks[12], self.data[3] = (len(self.names), records), text
        start0 = 0x40 + 8 * len(self.blocks) + 12 * len(self.data)
        start0 += -start0 % 16
        table, body, tail = b'', b'', b''
        for block, (count, data) in self.blocks.items():
            if block in (13, 14):
                body += bytes(-len(body) % 16)
            table += struct.pack('<2HI', block, count, len(body))
            body += data
        body += bytes(-len(body) % 16)
        for block, data in self.data.items():
            tail += bytes(-len(tail) % 16)
            table += struct.pack('<3I', block, len(tail), len(data))
            tail += data
        head = self.head[:0x20] + struct.pack('<6I', len(self.blocks), len(self.data), start0, len(body), start0 + len(body), len(tail))
        return (head.ljust(0x40, b'\0') + table).ljust(start0, b'\0') + body + tail

    def meshes(self):
        """[(shader, {element: [bytes of each vertex]}, [triangles])]"""
        buffers, out = self.rows(14, '<4I'), []
        streams, elements = self.rows(10, '<4BI'), self.rows(11, '<4B')
        sizes = {POSITION: 12, WEIGHTS: 4, NORMAL: 8, BONES: 4, UV: 4, CREASES: 4, TANGENT: 8}
        for _, material, _, layout, count, _, first, used in self.rows(3, '<I5H2xII24x'):
            shader = self.names[self.rows(8, '<2H')[self.rows(4, '<4x3H6x')[material][0]][1]]
            n, _, _, stream, element = self.rows(9, '<2B3H')[layout]
            found = {}
            for buffer, inside, stride, _, at in streams[stream:stream + n]:
                for usage, _, offset, _ in elements[element:element + inside]:
                    if usage in sizes:
                        base = buffers[buffer][2] + at + offset
                        found[usage] = [self.data[2][base + stride * k:base + stride * k + sizes[usage]] for k in range(count)]
                element += inside
            index = struct.unpack_from(f'<{used}H', self.data[2], buffers[2][2] + 2 * first)
            out.append((shader, found, [index[k:k + 3] for k in range(0, used - 2, 3)]))
        return out


def _uv(b):
    return struct.unpack('<2e', b)


def _creases(u, v, part, smooth):
    """Where a point of the kit texture lies on this game's picture of creases (measured on its 134 collars)."""
    if v < .75:                                             # the inside of the neck
        return 3.167 * u - 1.086, .817 * v - .119
    if part == 'shirt':                                     # plackets and buttons
        return (.48 + .23 * u, .0285 + .25 * v) if u < .67 else (.024 + .2 * max(0, u - .687), .323)
    return 2.5 * u - .75, 2.486 * v - 2.267 if smooth else 2.466 * v - 2.123


def _outer(model):
    return [struct.unpack('<3f', p) for _, found, _ in model.meshes() for p, t in zip(found[POSITION], found[UV]) if _uv(t)[1] > .9]


def nearest(model, stock):
    """The number of the collar of `stock` {number: Model} closest in shape to `model`."""
    def gap(points, there):
        return sum(min(sum((a - b) ** 2 for a, b in zip(p, q)) for q in there) ** .5 for p in points[::6]) / len(points[::6])
    here = _outer(model)

    def distance(other):
        there = _outer(other)
        return gap(here, there) + gap(there, here) if here and there else float('inf')
    return min(stock, key=lambda n: (distance(stock[n]), n))


def is_smooth(model):
    """Whether a collar of this game uses the upper of the two bands for outer collars."""
    at = [_uv(c)[1] for shader, found, _ in model.meshes() if 'Collar' in shader
          for t, c in zip(found[UV], found[CREASES]) if .93 < _uv(t)[1] < .945]
    return bool(at) and sum(at) / len(at) < .12


def _place(p):
    return tuple(round(5000 * c) for c in struct.unpack('<3f', p))      # points closer than 0.2 mm are one


def open_edges(meshes):
    """The closed lines along which the model ends, each a list of places in order."""
    sides, found = {}, []
    for _, vertices, triangles in meshes:
        for triangle in triangles:
            corners = [_place(vertices[POSITION][i]) for i in triangle]
            if len(set(corners)) == 3:
                for a, b in zip(corners, corners[1:] + corners[:1]):
                    sides[frozenset((a, b))] = sides.get(frozenset((a, b)), 0) + 1
    beside = {}
    for side, times in sides.items():
        if times == 1:
            a, b = side
            beside.setdefault(a, []).append(b)
            beside.setdefault(b, []).append(a)
    while beside:
        line = [min(beside)]
        while True:
            there = beside.pop(line[-1], [])
            on = [p for p in there if p in beside]
            if not on:
                break
            line.append(on[0])
        if len(line) > 2 and line[0] in there:
            found.append(line)
    return found


def _far(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** .5


def match_edges(edge, wanted):
    """{point of `edge`: index in `wanted`}, in order around both, using every point of `wanted`."""
    if len(edge) < len(wanted):
        raise ValueError('the collar ends in fewer points than the shirt')
    best = None
    for line in (edge, edge[::-1]):
        start = min(range(len(line)), key=lambda i: _far(line[i], wanted[0]))
        for shift in range(-3, 4):
            turned = line[(start + shift) % len(line):] + line[:(start + shift) % len(line)]
            cost = {0: (_far(turned[0], wanted[0]), (0,))}
            for p in turned[1:]:
                step = {}
                for j, (c, path) in cost.items():
                    for to in (j, j + 1):
                        if to < len(wanted) and (to not in step or c + _far(p, wanted[to]) < step[to][0]):
                            step[to] = c + _far(p, wanted[to]), path + (to,)
                cost = step
            if len(wanted) - 1 in cost and (best is None or cost[len(wanted) - 1][0] < best[0]):
                best = *cost[len(wanted) - 1], turned
    return dict(zip(best[2], best[1]))


def fit_to_shirt(new, old):
    """The meshes of the later game's collar `new` ending where this game's shirt begins. All collars of a game
    end in the same line, its shirt's opening; the two games' lie about 5 mm apart. Points of the line become those of
    this game's collar `old`, and the cloth up to REACH from it follows."""
    theirs, ours = new.meshes(), old.meshes()
    wanted = max(open_edges(ours), key=len, default=[])
    edges = [e for e in open_edges(theirs) if len(e) >= len(wanted)]
    if not wanted or not edges:
        raise ValueError('a collar without the line where the shirt begins')
    edge = min(edges, key=lambda e: sum(min(_far(p, q) for q in wanted) for p in e) / len(e))
    if sum(min(_far(p, q) for q in wanted) for p in edge) / len(edge) > 5000 * .02:
        raise ValueError('the collar ends far from the shirt')
    to = match_edges(edge, wanted)
    names = [new.names[r[0]] for r in new.rows(0, '<H46x')]
    palette = [names[i] for i in struct.unpack('<32H', new.blocks[5][1][4:68])[:struct.unpack_from('<2H', new.blocks[5][1])[1]]]
    bones = [old.names[r[0]] for r in old.rows(0, '<H46x')]
    bones = [bones[i] for i in struct.unpack('<32H', old.blocks[5][1][4:68])[:struct.unpack_from('<2H', old.blocks[5][1])[1]]]
    there = {}                                              # place: the vertices this game has there
    for _, found, _ in ours:
        for i, p in enumerate(found[POSITION]):
            there.setdefault(_place(p), []).append({e: found[e][i] for e in (POSITION, NORMAL, TANGENT, WEIGHTS, BONES, UV)})
    shifts = [(p, [a - b for a, b in zip(struct.unpack('<3f', there[wanted[j]][0][POSITION]), (c / 5000 for c in p))]) for p, j in to.items()]
    slides = []                                             # the same on the kit texture
    for _, found, _ in theirs:
        for i, p in enumerate(found[POSITION]):
            if _place(p) in to:
                uv = _uv(found[UV][i])
                near = min((_uv(v[UV]) for v in there[wanted[to[_place(p)]]]), key=lambda w: _far(w, uv))
                slides.append((_place(p), uv, [a - b for a, b in zip(near, uv)]))

    def follow(p, moves):
        """The shift at `p` from those of the line, the closest counting most."""
        weights = [(1 / (1 + _far(p, q)) ** 3, m) for q, m in moves]
        total = sum(w for w, _ in weights)
        return [sum(w * m[k] for w, m in weights) / total for k in range(len(weights[0][1]))]
    for _, found, _ in theirs:
        for i, p in enumerate(found[POSITION]):
            here, uv = _place(p), _uv(found[UV][i])
            if here in to:
                same = min(there[wanted[to[here]]], key=lambda v: _far(_uv(v[UV]), uv))
                if any(w and bones[b] not in palette for w, b in zip(same[WEIGHTS], same[BONES])):
                    raise ValueError('the collar lacks a bone of the shirt')
                for e in (POSITION, NORMAL, TANGENT, WEIGHTS, UV):
                    found[e][i] = same[e]
                found[BONES][i] = bytes(palette.index(bones[b]) if w else 0 for w, b in zip(same[WEIGHTS], same[BONES]))
                continue
            share = 1 - min(_far(here, q) for q in to) / (5000 * REACH)
            if share > 0:
                share *= share * (3 - 2 * share)
                found[POSITION][i] = struct.pack('<3f', *(a + share * b for a, b in zip(struct.unpack('<3f', p), follow(here, shifts))))
                near = [(q, m) for q, w, m in slides if _far(w, uv) < .15]
                if near:
                    found[UV][i] = struct.pack('<2e', *(a + share * b for a, b in zip(uv, follow(here, near))))
    return theirs


def collar_model(source, template, smooth=True):
    """Football Life's collar `source` laid out like this game's `template` (both as file contents)."""
    new, old = Model(source), Model(template)
    if [s for s, _, _ in old.meshes()] != ['pes3DDF_Collar_LNM', 'pes3DDF_Shirt_NB_LNM']:
        raise ValueError('not this game\'s collar template')
    for shader, found, _ in new.meshes():
        if not {POSITION, WEIGHTS, NORMAL, BONES, UV, TANGENT} <= set(found) or not ('Collar' in shader or 'Shirt' in shader):
            raise ValueError(f'a collar with {shader} is not known')
    parts = {'collar': ({}, [], []), 'shirt': ({}, [], [])}
    for k, (shader, found, triangles) in enumerate(fit_to_shirt(new, old)):
        for triangle in triangles:
            inside = min(_uv(found[UV][i])[1] for i in triangle) < .75
            part = 'shirt' if inside or 'Shirt' in shader else 'collar'
            ids, vertices, index = parts[part]
            for i in triangle:
                if (k, i) not in ids:
                    ids[k, i] = len(vertices)
                    creases = struct.pack('<2e', *_creases(*_uv(found[UV][i]), part, smooth))
                    vertices.append((found[POSITION][i], b''.join(found[e][i] for e in (NORMAL, TANGENT, WEIGHTS, BONES, UV)) + creases))
                index.append(ids[k, i])
    if not any(p[2] for p in parts.values()):
        raise ValueError('a collar without triangles')
    some = next(p[1][0] for p in parts.values() if p[1])

    out = Model(template)
    out.names = list(dict.fromkeys([''] + [new.names[r[0]] for r in new.rows(0, '<H46x')] + [new.names[r[0]] for r in new.rows(1, '<H6x')]
                                   + old.names[old.names.index('uni_collar'):]))

    def rename(model, block, fields):
        size, rows = Model.SIZES[block], bytearray(model.blocks[block][1])
        for at in range(0, len(rows), size):
            for f in fields:
                struct.pack_into('<H', rows, at + f, out.names.index(model.names[struct.unpack_from('<H', rows, at + f)[0]]))
        out.blocks[block] = model.blocks[block][0], bytes(rows)
    for model, block, fields in ((new, 0, (0,)), (new, 1, (0,)), (old, 4, (0,)), (old, 6, (0, 2)), (old, 7, (0,)), (old, 8, (0, 2))):
        rename(model, block, fields)
    for block in (5, 13, 20):
        out.blocks[block] = new.blocks[block]
    out.data[1] = new.data[1]

    meshes, streams, levels, buffers = bytearray(old.blocks[3][1]), bytearray(old.blocks[10][1]), b'', [b'', b'', b'']
    for k, (_, vertices, index) in enumerate(parts.values()):
        vertices, index = vertices or [some], index or [0, 0, 0]        # a part must have something
        struct.pack_into('<H', meshes, 48 * k + 10, len(vertices))
        struct.pack_into('<2I', meshes, 48 * k + 16, len(buffers[2]) // 2, len(index))
        for j in range(3):
            struct.pack_into('<I', streams, 8 * (3 * k + j) + 4, len(buffers[j > 0]))
        levels += struct.pack('<2I', 0, len(index)) * 8
        for j, data in enumerate((b''.join(v[0] for v in vertices), b''.join(v[1] for v in vertices), struct.pack(f'<{len(index)}H', *index))):
            buffers[j] += data + bytes(-len(data) % 16)
    out.blocks[3], out.blocks[10], out.blocks[17] = (2, bytes(meshes)), (len(streams) // 8, bytes(streams)), (16, levels)
    out.blocks[14] = 3, b''.join(struct.pack('<4I', j == 2, len(b), sum(map(len, buffers[:j])), 0) for j, b in enumerate(buffers))
    out.data[2] = b''.join(buffers)
    return out.pack()


def extra_collars(fl, game, numbers, log=print):
    """{path: contents} of the models and masks for the collars `numbers`, which only the later game `fl` has."""
    import fl_kits                              # which imports this module
    stock = {n: game.read(f'{fl_kits.MODEL_DIR}/collar_{n:03d}.fmdl') for n in fl_kits.model_ids(game, 'collar') if n <= TEMPLATE}
    models, out = {n: Model(m) for n, m in stock.items()}, {}
    for n in sorted(numbers):
        source = fl.read(f'{fl_kits.MODEL_DIR}/collar_{n:03d}.fmdl')
        like = nearest(Model(source), models)
        out[f'{fl_kits.MODEL_DIR}/collar_{n:03d}.fmdl'] = collar_model(source, stock[TEMPLATE], is_smooth(models[like]))
        mask = f'{MASK_DIR}/collar_{n:03d}_alp.ftex'
        if fl.find(mask):
            out[mask] = collar_mask(fl.read(mask))
        else:                                   # five of the later game's have none: its shirt stays as it is
            out[mask] = collar_mask(game.read(f'{MASK_DIR}/collar_{TEMPLATE:03d}_alp.ftex'), 0)
        log(f'  collar {n} converted')
    return out


def collar_mask(d, scale=MASK_SCALE):
    """The later game's collar_NNN_alp (where the shirt gives way to the collar) as strong as this game's."""
    if ftex_info(d)[0] != 4:
        raise ValueError('the collar mask is not DXT5')
    mips = []
    for level in range(ftex_info(d)[3]):
        data = bytearray(mip_bytes(d, level))
        for at in range(0, len(data), 16):
            data[at:at + 2] = bytes(min(255, round(scale * a)) for a in data[at:at + 2])
        mips.append(bytes(data))
    return write_ftex(d, mips)          # in this game's 16 KiB pieces: the later game has some of 64 KiB
