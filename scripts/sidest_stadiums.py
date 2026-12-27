# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the stadium packs in the Sidest folder, before the game starts.

The launcher runs this. Stadiums need nothing: the loader (src/runtime_sidest.c) uses packs made for a later
game (PES 2019 to 2021, Football Life) as they are. With --convert-stadiums each is also converted with
fl_stadium.py into Sidest/_converted/<Name>, to look at or compare: the loader does not use that copy. The
pack itself is never changed. A pack is converted once, and again only when its files, the converter or the
later game it can borrow from change.

    python sidest_stadiums.py <Sidest folder> --game <folder with eboot.bin> [--later-game <folder>]

Output, one line each: "start <n> <of> <name>", "done <name>", "failed <name>: <why>", "note <text>".
Details go to Sidest/_converted/convert.log.
"""
import argparse
import ctypes
import hashlib
import json
import os
import re
import shutil
import string
import struct
import sys
import time
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fl_stadium
from fl_kits import Archive

# Raise it when the converter's output changes: every pack is then converted again. Not raised for the
# packs' own lights and plain seat shares (2026-12-25): stadiums the player already has stay as they are.
CONVERTER_VERSION = 4
CONVERTED = '_converted'            # the loader skips folders with a leading _
NEW = '.new'                        # the pack being written; renamed when it is complete
MENU_ROOM = 12                      # the game keeps 40 stadiums, 28 of them its own
SHARED_IDS = {9}                    # not in the game's list, but it has files for it


def pack_root(folder):
    """The folder with Asset/model/bg: the pack's own or, when the download had a folder inside a
    folder, the only one below it that has it. None when there is none."""
    if (folder / 'Asset/model/bg').is_dir():
        return folder
    inner = [d for d in folder.iterdir() if d.is_dir() and (d / 'Asset/model/bg').is_dir()]
    return inner[0] if len(inner) == 1 else None


def is_later(root, tag):
    """Was the pack made for a later game? Its main scene then has entries of a newer version."""
    for scene in sorted((root / 'Asset/model/bg' / tag / '#Win').glob(f'{tag}*.fpkd')):
        d = scene.read_bytes()
        for cls in (fl_stadium.STADIUM_MODEL, fl_stadium.strcode(b'EnlightenStadiumModel')):
            for m in re.finditer(re.escape(struct.pack('<Q', cls)), d):
                o = m.start() - 0x1c
                if o >= 0 and d[o + 6:o + 9] == b'ent' and (
                        cls != fl_stadium.STADIUM_MODEL or struct.unpack_from('<H', d, o + 0x1a)[0] > 2):
                    return True
    return False


def is_original(folder):
    """The later game's own archive (Asset/model/bg/stNNN.cpk): the game's loader translates it while it is
    read (src/sidest_later.h), so there is nothing to convert."""
    return any(re.fullmatch(r'st\d{3}\.cpk', f.name.lower()) for f in (folder / 'Asset/model/bg').glob('*.cpk'))


def is_picture(name):
    """A PNG or JPG in the top of a mod folder is its card in the launcher."""
    return name.lower().endswith(('.png', '.jpg', '.jpeg'))


def fingerprint(root):
    """Changes when a file of the pack is added, removed or replaced."""
    h = hashlib.sha256()
    for f in sorted(root.rglob('*')):
        if f.is_file() and not (f.parent == root and is_picture(f.name)):
            s = f.stat()
            h.update(f'{f.relative_to(root).as_posix()}|{s.st_size}|{int(s.st_mtime)}\n'.encode('utf-8', 'surrogatepass'))
    return h.hexdigest()[:32]


def game_ids(game):
    """The stadium ids the game uses itself: those in its list and those it has an archive for."""
    ids = set(SHARED_IDS)
    for path in sorted(Path(game).glob('dt*.cpk')):
        archive = Archive(path)
        ids |= {int(m[1]) for k in archive.files if (m := re.fullmatch(r'asset/model/bg/st(\d{3})\.cpk', k))}
        if 'common/etc/data_st_list.bin' in archive.files:
            d = archive.read('common/etc/data_st_list.bin')
            count = min(struct.unpack_from('<I', d)[0], len(d) // 4 - 1)
            ids |= set(struct.unpack_from(f'<{count}I', d, 4))
    return ids


def pick_id(own, taken):
    """The pack's own id when it is free, else the lowest free one. The game's menu shows ids up to 63
    only, and st061 got the default opening and tunnel: its cut scene lists end at 50."""
    own = own if own <= 50 and own not in taken else next((i for i in range(1, 64) if i not in taken), None)
    if own is None:
        raise ValueError('no stadium id left: the game has 63')
    return own


def drives():
    if os.name != 'nt':
        return []
    return [Path(f'{c}:/') for c in string.ascii_uppercase if ctypes.windll.kernel32.GetDriveTypeW(f'{c}:\\') == 3]


def find_later_game(roots=None):
    """An installed Football Life or PES 2021, which packs take shared pictures and animations from."""
    found = []
    for root in drives() if roots is None else roots:
        for pattern in ('*', 'Games/*', 'Program Files/*', 'Program Files (x86)/*', 'SteamLibrary/steamapps/common/*',
                        'Program Files (x86)/Steam/steamapps/common/*'):
            try:
                for d in root.glob(pattern):
                    life = any(d.glob('FL_2*.exe'))
                    if (life or (d / 'PES2021.exe').is_file()) and any((d / 'Data').glob('dt30*.cpk')):
                        found.append((not life, str(d)))
            except OSError:
                continue
    return Path(min(found)[1]) if found else None


class State:
    """What was converted from what (state.json) and the id of every stadium ever seen, so that a
    stadium keeps its id in the player's saves."""
    def __init__(self, folder):
        self.path = folder / 'state.json'
        try:
            data = json.loads(self.path.read_text(encoding='utf-8'))
            self.packs, self.ids = dict(data['packs']), {k: int(v) for k, v in data['ids'].items()}
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            self.packs, self.ids = {}, {}

    def save(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        new = self.path.with_suffix('.tmp')
        new.write_text(json.dumps({'packs': self.packs, 'ids': self.ids}, indent=1, ensure_ascii=False), encoding='utf-8')
        os.replace(new, self.path)


def scan(sidest):
    """[(name, root, tag)] of the packs that are switched on, and the names of all folders."""
    packs, names = [], set()
    for folder in sorted((sidest / 'stadiums').glob('*'), key=lambda p: p.name.lower()):
        if not folder.is_dir() or folder.name.startswith('.'):
            continue
        names.add(folder.name.lstrip('_').lower())
        if folder.name.startswith('_'):
            continue
        root = pack_root(folder)
        try:
            packs.append((folder.name, root, root and fl_stadium.stadium_tag(root)))
        except ValueError:
            if not is_original(folder):
                packs.append((folder.name, None, None))
    return packs, names


def why(error):
    """The reason for the player; the traceback is in the log."""
    if isinstance(error, ImportError):
        return 'Pillow, the picture library the converter needs, is missing'
    if isinstance(error, MemoryError):
        return 'not enough memory'
    return str(error).replace('\n', ' ') or type(error).__name__


def room_note(count, emit):
    if count > MENU_ROOM:
        emit(f'note {count} stadiums are switched on, but the menu has room for {MENU_ROOM}: '
             'the others are not listed. Put _ before a folder name to switch one off')


def run(sidest, game, later=None, emit=print, build=fl_stadium.build, find=find_later_game, convert=True):
    """Convert what is new. Returns the number of packs that could not be converted."""
    sidest, out = Path(sidest), Path(sidest) / CONVERTED
    packs, names = scan(sidest)
    state = State(out)
    for name in [n for n in state.packs if n.lower() not in names]:     # the player deleted the pack
        shutil.rmtree(out / name, ignore_errors=True)
        del state.packs[name]
        state.save()
    shutil.rmtree(out / NEW, ignore_errors=True)
    todo, ready = [], []
    bare = [name for name, root, _ in packs if root is None]
    if not convert:
        for name in bare:
            emit(f'note {name}: no stadium in Asset/model/bg')
        room_note(len(packs) - len(bare), emit)
        return 0
    if bare:        # folders that only add to a stadium the later game has itself
        later = Path(later) if later else find()
    for name, root, tag in packs:
        base = root is None and later and fl_stadium.base_tag(sidest / 'stadiums' / name, later)
        if base:
            continue
        elif root is None:
            emit(f'note {name}: no stadium model in Asset/model/bg/stNNN/#Win')
        elif is_later(root, tag):
            todo.append((name, root, tag))
        else:
            ready.append((name, int(tag[2:])))
    before = dict(state.ids)
    for name, number in ready:
        state.ids[name.lower()] = number
    if state.ids != before:
        state.save()
    room_note(len(todo) + len(ready), emit)
    if not todo:
        return 0
    later = Path(later) if later else find()
    prints = {name: {'version': CONVERTER_VERSION, 'files': fingerprint(root), 'later': bool(later)} for name, root, _ in todo}

    def current(name):
        was = state.packs.get(name)
        return was and all(was.get(k) == v for k, v in prints[name].items()) and (was.get('failed') or (out / name).is_dir())
    failed = [(name, state.packs[name]['failed']) for name, _, _ in todo if current(name) and state.packs[name].get('failed')]
    for name, reason in failed:
        emit(f'note {name} cannot be used: {reason}')
    todo, bad = [t for t in todo if not current(t[0])], len(failed)
    if not todo:
        return bad
    out.mkdir(parents=True, exist_ok=True)
    stock = game_ids(game)
    with open(out / 'convert.log', 'a', encoding='utf-8') as log:
        def write(text):
            log.write(text + '\n')
            log.flush()
        write(f'--- {time.strftime("%Y-%m-%d %H:%M:%S")} converter {CONVERTER_VERSION}, later game: {later or "none found"}')
        if not later:
            emit('note Football Life or PES 2021 was not found: pictures and animations that packs take from it are left out')
        for at, (name, root, tag) in enumerate(todo, 1):
            emit(f'start {at} {len(todo)} {name}')
            write(f'=== {name}')
            started, record = time.time(), prints[name]
            number = state.ids.get(name.lower())
            if not number or number in {n for k, n in state.ids.items() if k != name.lower()}:
                number = pick_id(int(tag[2:]), stock | {n for k, n in state.ids.items() if k != name.lower()})
            try:
                build(root, out / NEW, log=write, game=game, stadium_id=number, later=later, lights=True)
                shutil.rmtree(out / name, ignore_errors=True)
                os.replace(out / NEW, out / name)
            except Exception as e:      # any pack may hold anything; the game starts without it
                write(traceback.format_exc())
                shutil.rmtree(out / NEW, ignore_errors=True)
                emit(f'failed {name}: {why(e)}')
                bad += 1
                if isinstance(e, (OSError, MemoryError, ImportError)):
                    continue            # not the pack's fault: try again next time
                shutil.rmtree(out / name, ignore_errors=True)
                record = {**record, 'failed': why(e)}
            else:
                state.ids[name.lower()] = number
                write(f'=== {name}: st{number:03d}, {time.time() - started:.0f} s')
                emit(f'done {name}')
            state.packs[name] = record
            state.save()
    return bad


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('sidest', type=Path)
    p.add_argument('--game', type=Path, required=True, help="this game's folder")
    p.add_argument('--later-game', type=Path, help='folder of Football Life or PES 2021 (default: looked for)')
    p.add_argument('--convert-stadiums', action='store_true', help='also write converted copies of stadium packs')
    a = p.parse_args(argv)
    sys.stdout.reconfigure(encoding='utf-8', errors='replace', line_buffering=True)
    if (a.sidest / 'stadiums').is_dir():
        run(a.sidest, a.game, a.later_game, convert=a.convert_stadiums)
    return 0


if __name__ == '__main__':
    sys.exit(main())
