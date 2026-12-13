# SPDX-License-Identifier: GPL-2.0-or-later
"""Build an uncompressed CPK archive from a folder (for Sidest mods that add a stadium).

Usage: python -I build_cpk.py <source root> <subfolder> <out.cpk>
Every file under <source root>/<subfolder> becomes an entry whose directory name keeps the path from
<source root> (for example Asset/model/bg/st004/#Win), so <source root> is the folder that holds Asset/.
The tables follow the layout of the game's own stadium archives (stNNN.cpk): obfuscated header and
table of contents, 2048-byte alignment, entries sorted by directory then file name, no compression.
Reads nothing but the source folder."""
import os
import struct
import sys

ALIGN = 0x800


def xor_stream(data):
    m, out = 0x655F, bytearray(len(data))
    for i, b in enumerate(data):
        out[i] = b ^ (m & 0xFF)
        m = (m * 0x4115) & 0xFFFF
    return bytes(out)


def align_up(v):
    return (v + ALIGN - 1) // ALIGN * ALIGN


SIZES = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 8, 7: 8, 8: 4, 0xA: 4, 0xB: 8}


class Pool:
    """The string pool of a table: offset 0 is "<NULL>"."""

    def __init__(self):
        self.data = bytearray()
        self.at = {}
        self.add("<NULL>")

    def add(self, text):
        if text not in self.at:
            self.at[text] = len(self.data)
            self.data += text.encode("utf-8") + b"\0"
        return self.at[text]


def utf_table(name, columns, rows):
    """columns: (name, storage, type, const); storage 0x10 absent, 0x30 constant, 0x50 per row.
    rows: dicts of column name to a number or, for string columns, a str. Returns the @UTF bytes."""
    pool = Pool()
    name_at = pool.add(name)
    col_defs = bytearray()
    row_layout = []
    for cname, storage, typ, const in columns:
        col_defs += bytes([storage | typ]) + struct.pack(">I", pool.add(cname))
        if storage == 0x30:
            col_defs += encode(typ, const, pool)
        elif storage == 0x50:
            row_layout.append((cname, typ))
    body = bytearray()
    for row in rows:
        for cname, typ in row_layout:
            body += encode(typ, row.get(cname, 0), pool)
    rows_off = 24 + len(col_defs)
    str_off = rows_off + len(body)
    data_off = str_off + len(pool.data)
    pad = (-(8 + data_off)) % 8
    pool.data += b"\0" * pad
    data_off += pad
    out = bytearray(b"@UTF")
    out += struct.pack(">IIIII", data_off, rows_off, str_off, data_off, name_at)
    out += struct.pack(">HHI", len(columns), sum(SIZES[t] for _, t in row_layout), len(rows))
    out += col_defs + body + pool.data
    return bytes(out)


def encode(typ, value, pool):
    if typ == 0xA:
        return struct.pack(">I", pool.add(value) if isinstance(value, str) else value)
    return int(value).to_bytes(SIZES[typ], "big")


HEADER_COLUMNS = [
    ("UpdateDateTime", 0x50, 6, None), ("FileSize", 0x10, 6, None), ("ContentOffset", 0x50, 6, None),
    ("ContentSize", 0x50, 6, None), ("TocOffset", 0x50, 6, None), ("TocSize", 0x50, 6, None),
    ("TocCrc", 0x10, 4, None), ("EtocOffset", 0x10, 6, None), ("EtocSize", 0x10, 6, None),
    ("ItocOffset", 0x10, 6, None), ("ItocSize", 0x10, 6, None), ("ItocCrc", 0x10, 4, None),
    ("GtocOffset", 0x10, 6, None), ("GtocSize", 0x10, 6, None), ("GtocCrc", 0x10, 4, None),
    ("EnabledPackedSize", 0x50, 6, None), ("EnabledDataSize", 0x50, 6, None), ("TotalDataSize", 0x10, 6, None),
    ("Tocs", 0x10, 4, None), ("Files", 0x50, 4, None), ("Groups", 0x50, 4, None), ("Attrs", 0x50, 4, None),
    ("TotalFiles", 0x10, 4, None), ("Directories", 0x10, 4, None), ("Updates", 0x10, 4, None),
    ("Version", 0x50, 2, None), ("Revision", 0x50, 2, None), ("Align", 0x50, 2, None), ("Sorted", 0x50, 2, None),
    ("EID", 0x10, 2, None), ("CpkMode", 0x50, 4, None), ("Tvers", 0x50, 0xA, None), ("Comment", 0x10, 0xA, None),
    ("Codec", 0x50, 4, None), ("DpkItoc", 0x50, 4, None),
]
TOC_COLUMNS = [
    ("DirName", 0x50, 0xA, None), ("FileName", 0x50, 0xA, None), ("FileSize", 0x50, 4, None),
    ("ExtractSize", 0x50, 4, None), ("FileOffset", 0x50, 6, None), ("ID", 0x50, 4, None),
    ("UserString", 0x30, 0xA, 0),
]


def collect(root, sub):
    entries = []
    base = os.path.join(root, *sub.split("/"))
    for dirpath, _dirs, files in os.walk(base):
        rel = os.path.relpath(dirpath, root).replace(os.sep, "/")
        for name in files:
            full = os.path.join(dirpath, name)
            entries.append((rel, name, full, os.path.getsize(full)))
    entries.sort(key=lambda e: (e[0], e[1]))
    return entries


def build(root, sub, out_path):
    entries = collect(root, sub)
    if not entries:
        raise SystemExit("no files under " + os.path.join(root, sub))
    if any(e[3] >= 1 << 32 for e in entries):
        raise SystemExit("a file is 4 GiB or larger")
    # The table size does not depend on the offsets, so build it once to measure it.
    def toc_bytes(offsets):
        rows = [{"DirName": d, "FileName": n, "FileSize": s, "ExtractSize": s, "FileOffset": offsets[i], "ID": i + 1}
                for i, (d, n, _p, s) in enumerate(entries)]
        return xor_stream(utf_table("CpkTocInfo", TOC_COLUMNS, rows))
    toc_len = len(toc_bytes([0] * len(entries)))
    content_off = align_up(ALIGN + 16 + toc_len)
    offsets, cursor = [], content_off
    for e in entries:
        offsets.append(cursor - ALIGN)  # relative to the table of contents, as the game's archives do
        cursor = align_up(cursor + e[3])
    toc = toc_bytes(offsets)
    data_bytes = sum(e[3] for e in entries)
    header = utf_table("CpkHeader", HEADER_COLUMNS, [{
        "UpdateDateTime": 0, "ContentOffset": content_off, "ContentSize": cursor - content_off,
        "TocOffset": ALIGN, "TocSize": 16 + len(toc), "EnabledPackedSize": 2 * data_bytes, "EnabledDataSize": 2 * data_bytes,
        "Files": len(entries), "Groups": 0, "Attrs": 0, "Version": 7, "Revision": 0, "Align": ALIGN, "Sorted": 1,
        "CpkMode": 1, "Tvers": "CPKMC2.21.10, DLL3.00.00", "Codec": 0, "DpkItoc": 0}])
    header = xor_stream(header)
    if 16 + len(header) > ALIGN:
        raise SystemExit("header too large")
    with open(out_path, "wb") as out:
        out.write(b"CPK \0\0\0\0" + struct.pack("<Q", len(header)) + header)
        out.write(b"\0" * (ALIGN - out.tell()))
        out.write(b"TOC \0\0\0\0" + struct.pack("<Q", len(toc)) + toc)
        out.write(b"\0" * (content_off - out.tell()))
        for (_d, _n, path, size), off in zip(entries, offsets):
            assert out.tell() == off + ALIGN
            with open(path, "rb") as src:
                copied = 0
                while True:
                    chunk = src.read(1 << 20)
                    if not chunk:
                        break
                    out.write(chunk)
                    copied += len(chunk)
            assert copied == size
            out.write(b"\0" * (align_up(out.tell()) - out.tell()))
    return len(entries), os.path.getsize(out_path)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    files, size = build(sys.argv[1], sys.argv[2], sys.argv[3])
    print("wrote %d entries, %d bytes to %s" % (files, size, sys.argv[3]))
