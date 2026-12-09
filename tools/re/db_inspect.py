# SPDX-License-Identifier: GPL-2.0-or-later
"""Unpacks the database tables of a folder (header, then zlib) and prints sizes and candidate record sizes. Usage: python -I db_inspect.py <tables dir> <out dir>"""
import zlib, struct, sys, os, glob
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
for p in sorted(glob.glob(os.path.join(src, '*.bin'))):
    b = open(p, 'rb').read()
    name = os.path.basename(p)
    if b[3:8] == b'WESYS':
        comp, unc = struct.unpack('<II', b[8:16])
        try:
            d = zlib.decompress(b[16:])
        except Exception as e:
            print(f'{name}: zlib ERROR {e}'); continue
        ok = 'ok' if len(d) == unc else f'LEN MISMATCH {len(d)} vs {unc}'
        open(os.path.join(out, name), 'wb').write(d)
        # candidate record sizes: divisors that give a plausible count
        divs = [s for s in range(4, 4096) if len(d) % s == 0 and 1 <= len(d)//s <= 70000]
        print(f'{name}: unc={len(d)} {ok} first-16={d[:16].hex(" ")} divisors(<=64)={[s for s in divs if s<=64]} sample-large={[s for s in divs if s>64][:6]}')
    else:
        open(os.path.join(out, name), 'wb').write(b)
        print(f'{name}: raw {len(b)}')
