<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Modding 2017RECOMP: knowledge base

How to mod this game, one file per area, written for the next person or agent who picks it up.
Player-facing instructions stay in `Sidest/README.md` and the category READMEs; this folder holds
what was found out: file formats, where things live in the archives, what loads, what crashes and
why, and how to convert content made for other PES versions.

| File | Area | State |
|---|---|---|
| [stadiums.md](stadiums.md) | Stadium packs, menu tables, conversion from PES 2018 to 2021 and PC | Loader works; no foreign pack loads yet |
| [kits.md](kits.md) | Kits: files, definitions, texture format | Football Life kits convert and work in matches; converter `scripts/fl_kits.py` |
| [teams.md](teams.md) | Team data (`Team.bin`) | A team mod loads in a match |
| [music.md](music.md) | In-game soundtrack: playlist, audio files, song limit | MP3s from `Sidest/music` play in the game |
| [stadiums-native.md](stadiums-native.md) | Loading PES 2021 stadiums without conversion: gaps, proofs, order of work | Own lights work in a match (Camp Nou, 2026-12-25); larger stadiums (P-005), original textures (P-006) and scenes (P-007); original archives are translated by the loader itself, with their aerial opening, walk-out, tunnel and collision; Camp Nou and Allianz Arena confirmed in matches (2026-12-27) |
| [cinematics.md](cinematics.md) | Cut scenes: parts, counts, conversion | Converts in memory; end scenes not tried in game |

## The game this is

The PlayStation 4 release of PES 2017 (CUSA04957), run natively on PC. Its content is the **PS4 Fox
engine format**: `.fpk`/`.fpkd` packs and `.ftex` textures (the `#windx11` texture folders are what
the PS4 build reads, not a PC leftover). It is **not** the PES 2017 PC release: that one is a DX9
build with a different layout (`common/bg/model/...`, `.model`, `.mtl`, `.dds`), and its mods do
not load here without conversion. When a download says "PES 2017", check which.

## How mods reach the game (Sidest)

- `Sidest/<category>/<ModName>/<path as inside the game archives>`; the loader is
  `src/runtime_sidest.c`, design notes in [../sidest-design.md](../sidest-design.md).
- A file replaces the same path in every archive that has it. A path no archive has is **skipped**
  (listed as "not applied" at exit) unless the file sits under `@<archive>.cpk/` as the first folder
  below the mod: then it is added to that archive. `@<archive>.cpk/` also limits a replacement to
  that archive (example: `teams/KolkataWarriors/@dt04_ps4.cpk/common/etc/pesdb/Team.bin`). Stadium
  pack files are the exception: they are placed automatically (stadiums.md).
- Categories only organise, with one exception: **`stadiums`** folders are read as stadium packs
  (see stadiums.md) and a folder there that is not a usable pack is ignored as a whole.
- The folder is scanned once at start: added mods need a restart. The log (`stadium-run.log` or
  the console) lists every replaced, added, generated and ignored file.
- Renaming a mod folder to start with `_` switches it off.

## Testing a mod in the game

From PowerShell in the repository folder (the paths are this machine's; the game folder is the
one holding `dt00_ps4.cpk`):

```powershell
$r = (Get-Location).Path; $g = "$r\out\game-data"; $env:PES_SIDEST_DIR = "$r\Sidest"
$env:PATH = "$r\dist\2017RECOMP-0.2.0-windows;" + $env:PATH; Set-Location "$r\out"
.\pes17recomp.exe "$g\boot-linked.bin" --app0 "D:\pes17\CUSA04957" --import-aliases "$g\import-aliases.txt" --content-profile "$g\content.bin" > mod-run.log 2> mod-run.err
```

`PES_SIDEST_DIR` points the loader at the mod folder. Stop a running game first (only one instance
works). Then read `mod-run.log`:

| Log line | Means |
|---|---|
| `Sidest: replace <path> in <archive>: <old> -> <new> bytes` | the file is in place in that archive (applied when the game opens it) |
| `Sidest: add <path> to <archive>` | a new file was added (only from `@<archive>` folders) |
| `Sidest: the game is reading replacement <path>` | the game actually read it; no such line means the game never asked for that file |
| `Sidest: not applied (...): <path>` | at exit: no archive had the path, so nothing happened |
| `Sidest: stadiums/<name> is not used ...` | a folder in `stadiums` is not a stadium pack |

"Replace" without "reading" is common: the game may read another copy of the same file (kit
definitions come only from the bundle in `dt00`, for example). A crash with no record in the log
is possible (it happened with a foreign collar model): note what was on screen and what the last
"reading" lines were. Do not relaunch in a loop to reproduce intermittent crashes.

## Tools

- `scripts/fl_kits.py`: Football Life kits to a Sidest kit mod (kits.md). It is also the reusable
  code for the formats: `Archive`/`Store` (list and read CPK archives, this game's and Football
  Life's), `wesys_unpack`/`wesys_pack`, `bundle_entries`, `mip_bytes`/`ftex_rebuild` (FTEX), and
  `bc_decode`/`bc3_encode` (BC1/BC3). Import it rather than writing another reader:
  `sys.path.insert(0, 'scripts'); import fl_kits`.
- Run Python with `-I`, and keep extracted game or mod files outside the repository (they must
  never be committed; `Sidest/**` is git-ignored).
- A texture preview needs only `bc_decode` plus a PNG writer (zlib and `struct`; no libraries).

## Archives and tables (shared facts)

- Archives are CRI CPK files in the game folder (`dt00_ps4.cpk` ... `dt70`). Their `@UTF` tables are
  only XOR-scrambled (`m=0x655F; b ^= m & 0xFF; m = m*0x4115 & 0xFFFF`), so any reader can list and
  extract them. Some archives hold further `.cpk` archives (stadiums).
- Database tables (`common/etc/pesdb/*.bin`) are WESYS-wrapped: 3 header bytes, `WESYS`, u32
  compressed size, u32 size, zlib data. Field layouts: [../db-layouts.md](../db-layouts.md).
  Several archives carry a copy of the same table; the game reads specific copies (each area file
  says which), so a mod must replace the path everywhere it exists (Sidest does that).
- Size and count limits: [../limits-ledger.md](../limits-ledger.md).

## Content from other PES versions (summary)

| Source | Format | Here |
|---|---|---|
| PES 2017 PS4, PES 2018 | Fox, same generation | Expected to load as is (no stadium tested yet) |
| PES 2019 | Fox, one or two engine revisions newer | Loads into memory, then crashes (stadiums.md) |
| PES 2020, 2021, eFootball, Football Life | Fox, newer; PC archives are ordinary readable CPKs | Stadiums too large; kits share this game's formats (kits.md) |
| PES 2014 to 2017 **PC** | DX9 layout, `.model`/`.mtl` | Not readable; needs a model converter |

Football Life 26 (a PES 2021 PC mod collection) keeps some mods loose under `SiderAddons/` (Sider
loads loose files into the running game), the rest in its archives. Those archives are ordinary
CPKs: the tables are plain `@UTF` (not even XOR-scrambled), and some list the full path in
`FileName` with no `DirName` column. Earlier notes calling them encrypted were wrong.

## Adding to this folder

- One file per area (`balls.md`, `faces.md`, ...), linked in the table above.
- Tag claims like db-layouts.md: **[V]** verified in game or in data, **[I]** inferred from code or
  community sources, **[?]** guess. Give guest addresses (Ghidra address minus 0x1000000) for crash
  sites and code, and the evidence file (`out/ghidra/...`) where there is one.
- Record failures as carefully as successes: what was tried, the log line or crash address, and
  what it ruled out. Conversion recipes from community sources are summarised in your own words
  with the source named.
- No game files, no third-party mod files, no download links to copyrighted content.
