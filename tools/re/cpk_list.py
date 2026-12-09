# SPDX-License-Identifier: GPL-2.0-or-later
"""Read-only CPK table-of-contents lister. Usage: python -I cpk_list.py <game dir> <out dir>
Writes <out dir>/<archive>.tsv (dir, file, size, extract_size) and summary.txt. Never writes to the game dir."""
import struct, sys, os, glob

def decrypt(data):
    m, t, out = 0x655F, 0x4115, bytearray(len(data))
    for i, b in enumerate(data):
        out[i] = b ^ (m & 0xFF)
        m = (m * t) & 0xFFFF
    return bytes(out)

def utf_table(buf):
    if buf[:4] != b'@UTF':
        buf = decrypt(buf)
        if buf[:4] != b'@UTF':
            raise ValueError('not a UTF table')
    size, rows_off, str_off, data_off, name_off, ncols, rowlen, nrows = struct.unpack('>IIIIIHHI', buf[4:32])
    base = 8
    strings = buf[base + str_off: base + data_off]
    def s(o):
        e = strings.index(b'\0', o)
        return strings[o:e].decode('utf-8', 'replace')
    pos, cols = 32, []
    for _ in range(ncols):
        flags = buf[pos]; pos += 1
        name = s(struct.unpack('>I', buf[pos:pos+4])[0]); pos += 4
        stor, typ = flags & 0xF0, flags & 0x0F
        const = None
        if stor == 0x30:
            const, pos = read_val(buf, pos, typ, s, base, data_off)
        cols.append((name, stor, typ, const))
    rows = []
    for r in range(nrows):
        p = base + rows_off + r * rowlen
        row = {}
        for name, stor, typ, const in cols:
            if stor == 0x50:
                row[name], p = read_val(buf, p, typ, s, base, data_off)
            elif stor == 0x30:
                row[name] = const
            else:
                row[name] = None
        rows.append(row)
    return s(name_off), rows

def read_val(buf, p, typ, s, base, data_off):
    f = {0: '>B', 1: '>b', 2: '>H', 3: '>h', 4: '>I', 5: '>i', 6: '>Q', 7: '>q', 8: '>f'}
    if typ in f:
        n = struct.calcsize(f[typ]); return struct.unpack(f[typ], buf[p:p+n])[0], p + n
    if typ == 0xA:
        return s(struct.unpack('>I', buf[p:p+4])[0]), p + 4
    if typ == 0xB:
        o, n = struct.unpack('>II', buf[p:p+8]); return ('data', o, n), p + 8
    raise ValueError(f'type {typ}')

def table_at(f, off, limit=64 << 20):
    f.seek(off); head = f.read(16)
    f.seek(off + 16)
    tsize = struct.unpack('<Q', head[8:16])[0]
    return utf_table(f.read(min(tsize, limit)))

def main(game, out):
    os.makedirs(out, exist_ok=True)
    lines = []
    for path in sorted(glob.glob(os.path.join(game, '*.cpk'))):
        name = os.path.basename(path)
        try:
            with open(path, 'rb') as f:
                if f.read(4) != b'CPK ':
                    lines.append(f'{name}\tNOT A CPK'); continue
                _, hdr = table_at(f, 0)
                h = hdr[0]
                toc_off, files = h.get('TocOffset'), h.get('Files')
                entries = []
                if toc_off:
                    _, toc = table_at(f, toc_off)
                    entries = [(r.get('DirName') or '', r.get('FileName') or '', r.get('FileSize'), r.get('ExtractSize')) for r in toc]
                with open(os.path.join(out, name + '.tsv'), 'w', encoding='utf-8') as o:
                    for e in entries:
                        o.write('\t'.join(str(x) for x in e) + '\n')
                lines.append(f'{name}\tfiles(header)={files}\ttoc_entries={len(entries)}\ttoc={"yes" if toc_off else "no"}\titoc={"yes" if h.get("ItocOffset") else "no"}\tversion={h.get("Version")}.{h.get("Revision")}')
        except Exception as ex:
            lines.append(f'{name}\tERROR {ex!r}')
    open(os.path.join(out, 'summary.txt'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    print('\n'.join(lines))

def extract(path, pattern, outdir):
    """Copy entries whose 'dir/file' matches regex pattern into outdir (read-only on the archive)."""
    import re
    rx = re.compile(pattern)
    os.makedirs(outdir, exist_ok=True)
    n = 0
    with open(path, 'rb') as f:
        _, hdr = table_at(f, 0)
        h = hdr[0]
        toc_off = h['TocOffset']
        content = h.get('ContentOffset') or 0
        base = content if (content and content < toc_off) else toc_off
        _, toc = table_at(f, toc_off)
        for r in toc:
            full = (r.get('DirName') or '') + '/' + (r.get('FileName') or '')
            if not rx.search(full) or r['FileSize'] == 0:
                continue
            f.seek(base + r['FileOffset'])
            data = f.read(r['FileSize'])
            open(os.path.join(outdir, r['FileName']), 'wb').write(data)
            n += 1
    print(f'extracted {n} files to {outdir}')

if __name__ == '__main__':
    if sys.argv[1] == '--extract':
        extract(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        main(sys.argv[1], sys.argv[2])
