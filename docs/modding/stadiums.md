<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Stadiums

State (2026-12-09): the Sidest loader adds a new stadium from a dropped-in pack: it appears in the
stadium picker with its name and thumbnail, and its archive is served to the game. No pack from
another game version has rendered a match yet. Loader: `src/runtime_sidest.c`; tests:
`tests/test_sidest_stadium.c`.

## Where a stadium lives

| What | Path | Archive | Tag |
|---|---|---|---|
| The stadium (models, textures, light, crowd, ...) | `Asset/model/bg/stNNN.cpk`, a CPK inside the archive | `dt30_g4.cpk` (also listed in `dt03_ps4.cpk`) | [V] |
| Stadium rows (name, code) | `common/etc/pesdb/Stadium.bin`, `Stadium3.bin` | read from `dt04`, `dt10` | [V] |
| Stadium list (ids that exist) | `common/etc/data_st_list.bin` | read from `dt00`, `dt10` | [V] |
| Menu order | `common/etc/pesdb/StadiumOrder.bin`, `StadiumOrder3.bin`, `StadiumOrderInConfederation.bin` | `dt04`, `dt10` | [V] |
| Picker thumbnail | `common/render/thumbnail/stadium/stNNN.dds` | `dt15_ps4.cpk` | [V] |
| Collision (stands) | `common/render/model/bg/hit/stadium/stNNN/hit_stand.geom` | `dt15_ps4.cpk` | [V] |
| Entrance cutscenes | `common/demo/fixdemo/ent/cut_data/*.fdc` (some named `..._stNNN_...`) | `dt12_ps4.cpk` | [V] |

Stadium id N uses `stNNN` (three digits): picking id 9 makes the game read `st009.cpk` and
`hit/stadium/st009/` [V]. Ids run 1 to 255 in the loader; the stock list has 29 ids up to 50, id 48
listed without a row. Free ids are any not in `data_st_list.bin`. Note that **st009** is used by most
community packs for later games (see conversion), and this game ships stock files for st009 (its
collision file, for one) although st009 is not in the list, so a pack on st009 mixes with them.

### Inside `stNNN.cpk`

Paths are `Asset/model/bg/stNNN/<part>/...`. Stock st001 for reference [V]:

| Part | Files |
|---|---|
| `#Win` | `stNNN.fpk/.fpkd` (main model, about 8 MB), `stNNN_df/_dr/_nf/_nr.fpk/.fpkd` (about 3.6 KB each) |
| `light/#Win` | `light_stNNN_df/_dr/_nf/_nr.fpk/.fpkd` (about 1.1 MB each) |
| `pitch/#Win` | `pitch_stNNN.fpk/.fpkd` |
| `audi/#Win` | `audiarea_stNNN.fpk/.fpkd` (crowd layout, about 36 KB) |
| `sourceimages/tga/#windx11` | `.ftex` textures (versions 2.03 and 2.04 seen, full mip chains stored) |
| others | `cheer`, `effect`, `staff`, `standsFlag`, `tv`, `ad`, `big_flag`, `scarecrow` |

`df`/`dr`/`nf`/`nr` are the four conditions: day or night, fine or rain [I, community naming].
The largest stock stadium, st002, is 148 MB with 384 files.

## Table formats

- `Stadium.bin`: 272-byte rows; id u16 at +4, Japanese name +8, English name +0x81, upper-case code
  +250. Full layout in [../db-layouts.md](../db-layouts.md). [V]
- `data_st_list.bin`: u32 count, then u32 ids. Not WESYS-wrapped. [V]
- `StadiumOrder.bin` (`StadiumOrder3.bin` in menu mode 2): 8-byte slots, u32 `(id << 16) | slot`,
  u32 `(mode << 7) | position`; 0 means unused. Four mode blocks of 31 entries. The picker keeps
  entries whose mode (bits 7-8 of the second word, read as `(u64 >> 39) & 3`) matches the current
  menu. **A stadium without an entry for the mode never shows**, even if it is in Stadium.bin and
  the list. [V]
- `StadiumOrderInConfederation.bin`: u32 `(slot << 16) | id`, u32 `(slot << 8) | flags`. [V]

How the picker is built [V, Ghidra; guest = Ghidra address minus 0x1000000]: FUN_025cc2a0 keeps the
Stadium.bin rows whose id is in the list; FUN_025cba20 copies them into edit-data slots and builds
the menu order from table 0x72 (0x73 in mode 2), looking up the slot by id; the order lands at
+0xeb2d18. Table registry: 0x70 Stadium, 0x71 Stadium3, 0x72 StadiumOrder, 0x73 StadiumOrder3,
0x74 StadiumOrderInConfederation.

## What Sidest does with a pack

A pack is `Sidest/stadiums/<Name>/` with `Asset/model/bg/stNNN/#Win` (the folder with the model).
The folder name becomes the stadium name.

1. Detects the id from that folder; a pack may carry other stadiums' folders, only the one with
   `#Win` counts.
2. Builds `stNNN.cpk` in memory from the model folder plus any file under `Asset/model/bg/` that
   names `stNNN`. Ad boards found in `common/ad/#Win` (where later games keep them) are also placed
   in `stNNN/ad/#Win`.
3. Adds that archive wherever the game keeps `Asset/model/bg/stNNN.cpk` entries.
4. Adds a Stadium.bin row (row 0 as template), the list id, and one StadiumOrder entry per mode
   after that mode's last position, plus a confederation entry.
5. Other files naming the stadium (thumbnail, collision) go where the game keeps other stadiums'
   ones. A pack without collision data borrows the first stock `hit_stand.geom`.
6. Ignores AddOn folders (a Sider feature) and shared files without `stNNN` in the path.
7. A folder in `stadiums` without a readable model is not used at all, so its loose files (for
   example generic cutscenes) cannot replace shared game files.

## Tested packs

| Pack | Made for | Result | Cause |
|---|---|---|---|
| Anfield (st004, 481 MB) | PES 2021 / Football Life | In the picker; crashes on load | Too large: the game loads a stadium archive whole into a block of about 192 MiB (0xBF00000 read before the overflow) [V] |
| London Stadium (st009, 66 MB) | PES 2019 | In the picker; whole archive read; crashes before the first frame | See below |
| Stadio Giuseppe Sinigaglia (st250) | PES 2017 **PC** (DX9) | Not detected | Old PC layout `common/bg/model/bg/...`, `.model`/`.mtl`/`.dds`; not a Fox pack [V] |

London Stadium, in order:

1. Own crowd file `audi/#Win/audiarea_st009.fpk`: integer divide by zero in the crowd generator
   FUN_02d44140 (guest 0x1d45dd5, JobExecutor thread). It picks a crowd model with
   `random % count` and one group's count is 0 [V]. With st001's crowd file this passes.
2. Then: access violation at guest 0x27d2b3d (FUN_037d2b20) on a JobGraph worker. The function
   allocates 24 bytes from the per-frame render command buffer and writes command 0x572; the
   allocation returned an invalid pointer, so the stadium produces more draw work than the buffer
   holds [I].
3. Still crashing at 2 with st001's light, pitch, pitch textures, crowd, collision and every side
   part (cheer, effect, staff, standsFlag, tv, ad, big_flag, scarecrow). Left: the main model
   `st009.fpk` with st001's four condition files beside it (not yet run). If that crashes too, the
   2019 main model itself does not fit this game.

Baseline: stock stadiums and a team mod load in matches with Sidest on [V].

## Converting from later games

Community recipe for PES 2020/2021 to PES 2019 (rcubed, "Converting PES 2021/PES 2020 Stadiums to
PES 2019", evo-web, 2025), the nearest documented step down. Said to work for most stadiums; some
need 3D work:

1. Move the stadium from st009 to a free id (they used 099) with an ID changer tool; st009 belongs
   to a real stadium in 2019 and triggers its commentary.
2. Delete the pack's pitch and light files and the `pitch` and `turf3d` folders under
   `Asset/model/bg/common`; use the target game's from a template stadium.
3. Delete the pitch files in `sourceimages/tga/#windx11`.
4. Copy in staff template files (national variants).
5. Packs with `Asset/model/bg/common/ad/#Win`: copy the ad files four times as
   `stNNN_df`, `_dr`, `_nf`, `_nr` (`.fpk` and `.fpkd`).

Problems reported after converting: black stadium from incompatible light files, red glass, white
pitch areas, floating crowd, frozen tunnel cutscene.

For this game: steps 2 to 4 did not stop the PES 2019 London Stadium crash (above). The size limit
alone rules out most PES 2020/2021 packs without cutting textures (dropping top mip levels) or
raising the game's budget, a choice not yet made.

## Open

- Does any PES 2017 PS4 or PES 2018 Fox pack load? (The cleanest test of the loader.)
- The London main-model test above.
- Where the 192 MiB block and the render command buffer sizes are set, if the budgets are raised.
- `StadiumEditParam.bin`, `Stadium3.bin` and `StadiumOrder3.bin` use (which menus).
