<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Sidest: design notes (0.3)

Goal: a `Sidest` folder in every release, next to `pes17recomp.exe`, whose files take priority over
the game's `.cpk` archives and over the player's edit data. Layout and rules: [Sidest/README.md](../Sidest/README.md).

Status: milestone 1 of the loader is written (`src/runtime_sidest.c`): option A, replacing files that
already exist in an archive. It is covered by unit tests on a synthetic archive
(`tests/test_sidest.c`, `tests/test_sidest_files.c`) and has been checked offline against the real `dt00_ps4.cpk` (the patched archive read back with an
independent CPK reader shows the replaced entry and 525 unchanged ones) but has **not yet been run in the
game**: step 3 of section 3 below is still to do. Not done: adding entries that are not in the
archive, edit data, the Sidest trace switch. The points marked "unverified" must be checked first.

How milestone 1 works: at start `sidest_configure` scans `Sidest\<category>\<ModName>\` (skipping
folders that start with `_` or `.`, and the `edit-data` and `plugins` categories), keyed by the path
below the mod folder, lower-cased, last mod name wins unless `load-order.txt` says otherwise. When the
game opens a `.cpk` read-only, `sidest_view_open` parses its header and table of contents; for each
entry that a Sidest file overrides it rewrites the entry's size and offset cells in place (the table
keeps its size) and serves the new bytes from a virtual range after the real end of the archive, each
aligned to 0x800. `open`, `read`, `pread`, `lseek`, `fstat` and `stat` in `runtime_file.c` use the
view, so the game sees one consistent, slightly larger archive. Tables are decrypted, patched and re-obfuscated (the fixed XOR stream). Limits: size
and offset stored per row, replacement bytes are served as stored (an entry that was compressed
becomes uncompressed), at most 64 archive sizes are cached.
The Sidest folder is next to the executable, or `PES_SIDEST_DIR`.

Safety: `PES_SIDEST=0` (environment) or `sidest=0` in `pes17recomp.ini` turns Sidest off; the environment
wins over the ini file and the game then reads only its own archives. The log names every replaced entry
when its archive is opened (`Sidest: replace <path> in <archive>: <old> -> <new> bytes, from <file>`),
prints the first time the game reads each replacement, and the summary at exit counts how many were applied
and read. With no matching Sidest file no view is built and the archive is read exactly as before.

## 1. How files reach the game today

- `src/runtime_file.c` maps guest paths onto host paths. `/app0` and `/hostapp` are the prepared
  game folder (read-only), `/temp0`, `/download0` and `/data` are under the user directory.
- `translate()` already has one overlay rule: a `/download0/` file that does not exist falls back to
  the same path under `/app0`. Priority by "look here first, then there" is an existing pattern.
- The game's own code reads its `.cpk` archives. The runtime therefore sees `open`, `pread` and
  `fstat` on archive files, with byte offsets, not the names of the files inside them.
- `PES_MODS_DIR` and `PES_MOD_TRACE` exist only as a diagnostic that prints opens under a folder.

Consequence: a plain "check a mod folder before opening the archive" lookup in `translate()` does
not work, because the game never asks for `kits\x.bin` by name at the file-system level.

## 2. Options for the priority rule

| | Idea | For | Against |
|---|---|---|---|
| A. Virtual archive overlay (recommended start) | Parse each archive's table of contents on the host. For overridden files, serve a patched table of contents and put the replacement bytes in a virtual range after the real end of the archive. Intercept `open`, `fstat`, `pread` and `read` for archive descriptors. | Needs no guest reverse engineering. Works for any file, including new ones that fit the table. | Needs the exact archive format. Compressed entries need care (overrides can be stored uncompressed). Large archives (over 2 GB offsets) need 64-bit-clean handling. |
| B. Hook the game's file lookup | Find the guest function that maps a name to an archive offset and redirect it (the approach of the Sider tool on the PC build of the earlier game). | Gives names, so it also gives clean event points (team setup, stadium, kit choice). | Reverse engineering in the read-only Ghidra project; each hook is a patch record with a test that fails before the fix. |
| C. Repack at prepare time | `prepare.py` writes patched archives into `game-data\`. | Simple. | Slow, tens of GB of disk, not live: mods change only after a re-prepare. |

Recommendation: build A for the first 0.3 loader, then add B hook by hook for the event points that
need game context (which team, which stadium). Keep C out.

## 3. First steps (spikes, all read-only on the game data)

1. Parse the table of contents of one archive on the host and list its entries. Confirm the format,
   whether the table is plain or obfuscated, and which entries are compressed. Done: all 49 archives
   parse, the tables are obfuscated with a fixed XOR stream that `cpk_list.py` undoes, and entries are stored uncompressed at archive level. The database
   tables inside them are wrapped (header plus zlib). See [limits-ledger.md](limits-ledger.md) and
   `tools/re/cpk_list.py`.
2. Log, with `PES_FILE_TRACE=1`, how the game reads the table of contents and one known file, to
   confirm the read pattern the overlay must reproduce. (unverified)
3. Prove the overlay on one replaced file: change one byte of a harmless asset through `Sidest`
   and read it back in game, with a test that fails before the change.

## 4. Edit data

The edit save is a file under the user save tree, `<user>\savedata\<user id>\<title id>\`. Two ways
to "edit the save file":

- Overlay at read time (recommended): `Sidest\edit-data\` content is merged over what the game reads,
  and the player's own save file is never rewritten. Removing the mod restores the original.
- Write into the save: `Sidest\edit-data\` is applied once and the save is changed. Permanent and
  risky; if offered at all it needs a backup first and an explicit action in the launcher.

The merge rules (replace the whole edit file or merge by team and player) depend on the edit file
format. (unverified)

## 5. Repository rules that shape the layout

- `scripts/audit_publish.py` rejects tracked or untracked files under any folder named `save`,
  `saves` or `savedata`. The edit-data override folder is therefore called `edit-data`.
- Only the README files of `Sidest` are tracked. `.gitignore` ignores every other file under it, so
  local mods are never committed or put into a release by accident.
- `scripts/make_release.py` copies only the tracked README files into the zip: the layout ships,
  mods do not.
- Game files and third-party mods are never part of the repository or the zip.

## 6. Open decisions

1. Edit data: overlay at read time (recommended) or write into the save?
2. Is `load-order.txt` wanted in 0.3, or is "last folder name wins" enough?
3. Do we replace `PES_MODS_DIR`/`PES_MOD_TRACE` with a `Sidest` trace switch?
4. Where does the loader look for `Sidest`: next to `pes17recomp.exe` only, or also via an ini key
   for a custom location?
5. Scripting and event hooks (`plugins\`): decide after the first archive overlay works.
