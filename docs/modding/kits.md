<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Kits

State (2026-12-09): where kits live and their file formats are mapped from the stock archives and
the game code. No kit mod has been tried through Sidest yet. Tags as in the
[README](README.md): [V] verified, [I] inferred, [?] guess. Guest address = Ghidra address minus
0x1000000.

## Two kinds of kit

| Kind | Teams | Definition | Textures |
|---|---|---|---|
| **Licensed** ("real uniform") | 211 team folders (national teams, licensed clubs) | `<id>_DEF_<n>_realUni.bin`, 120 bytes, names its textures | finished `.ftex` per kit |
| **Generic** | 309 team folders (fake-name clubs like "MD WHITE"); no team has both kinds | `<id>_DEF_<n>.bin`, 96 bytes of packed design data | none: the game draws the kit at run time from shared templates and the colours in the definition |

The game asks for the `_realUni.bin` name first and falls back to the plain one if that file does
not exist (FUN_032dd330, which uses the existence check FUN_0256a5c0) [I]. So turning a generic team
into a licensed one should mean adding a `_realUni.bin` definition plus its textures.

## Where the files are

| What | Path | Archive | Count |
|---|---|---|---|
| Kit definitions | `common/character0/model/character/uniform/team/<id>/<id>_DEF_<n>[_realUni].bin` | `dt34_g4.cpk` (a few also in `dt02`) | 1,717 files in 520 team folders [V] |
| All definitions in one bundle | `common/character0/model/character/uniform/team/UniformParameter.bin` | `dt34`, `dt00` | 1,734 entries [V] |
| Kit colours | `.../uniform/team/UniColor.bin` | `dt34`, `dt00` | [V] |
| Referee kits | `.../uniform/team/referee/referee_{DEF,CL,ACL}_<n>.bin`, `RefereeColor.bin` | `dt34` | [V] |
| Kit textures | `Asset/model/character/uniform/texture/#windx11/*.ftex` | `dt34_g4.cpk` (4,814); 22 updated copies in `dt02_ps4.cpk` | [V] |
| Templates for generic kits, shared parts | `Asset/model/character/uniform/common/#windx11`, `.../edit/#windx11` (158), `.../edit/font/#windx11` (39 number/name fonts) | `dt32_g4.cpk`, `dt02` | [V] |
| Kit models | `Asset/model/character/uniform/nocloth/#Win/*.fmdl` (193), `.../cloth/#Win` (37) with textures in the matching `#windx11` | `dt02`, `dt35` | [V] |
| Badges, caps | `Asset/model/character/uniform/badge/#windx11` (36), `.../cap/#windx11`; `.../uniform/badge/BadgeData.bin` | `dt35`, `dt32`, `dt00` | [V] |

Team id is the folder number and the four digits in texture names; it is the id in `Team.bin` or,
for the 32 Asian Champions League clubs, `Team4.bin` (see [teams.md](teams.md)). Some of these
paths exist in two archives (`dt02` holds a handful of updated kits, `dt00` the shared tables): a
mod must replace the path everywhere it exists, which Sidest does.

## Definition file names

`<id>_<set>_<n>[_realUni].bin`:

- `<set>`: `DEF` normal kits; `CL` the Champions League versions (83 files, 25 clubs).
- `<n>`: `1st`, `2nd`, `3rd`, `4th`, `GK1st`, `GK2nd`.

The name is built by FUN_032d9ac0 (guest 0x22d9ac0) from three string tables at guest 0x393e140,
0x393e180 and 0x393e190 plus `.bin` or `_realUni.bin` [V].

## Licensed definition (`_realUni.bin`, 120 bytes)

Field layout from Sider's `kitinfo.cpp` (pes-modding/sider4 for PES 2018 and sider6 for PES 2020
read and write the same layout). Checked here: all 805 licensed definitions in this game's
`UniformParameter.bin` decode inside the ranges below, shirt model takes only 144/160/176 and long
sleeves only 62/187 [V]. The same 120-byte layout is used by Football Life (PES 2021) [V].

Bytes:

| Offset | Size | Field | Values |
|---|---|---|---|
| 0x00 | 1 | ShortSleevesModel | 1 (all 805 here) |
| 0x01 | 1 | ShirtModel | 144, 160, 176 here (151 "semi-long" exists in later games) |
| 0x02 | 1 | LongSleevesType | 62 normal with undershirt, 187 undershirt only |
| 0x03 | 1 | ShortsModel | 0 to 17 |
| 0x04 | 3 | ShirtColor1, R G B | Liverpool home: `cd 00 1c` |
| 0x07 | 3 | ShirtColor2 | |
| 0x0A | 3 | ShortsColor | |
| 0x0D | 3 | SocksColor | |
| 0x10 | 3 | UndershirtColor | |
| 0x13 | 1 | unknown | |
| 0x14 | 1 | Collar | the number in `collar_NNN.fmdl`, no limit in the code (1 to 116 and 901 to 916 are here) |
| 0x15 | 1 | WinterCollar | the same |
| 0x26, 0x27 | 2 | unknown | |
| 0x28 | 16 | KitFile, e.g. `u0103p1` | |
| 0x38 | 16 | BackNumbersFile | |
| 0x48 | 16 | ChestNumbersFile (empty: no chest number) | |
| 0x58 | 16 | LegNumbersFile (shorts) | |
| 0x68 | 16 | NameFontFile | |

Texture names are NUL-padded ASCII without `.ftex`, any name at all: Football Life points many
kits at shared league fonts such as `EPL_whi_back`. The `_srm` texture is not named; the game
adds `_srm` to KitFile.

Bit fields, little-endian 16-bit words (bits counted from 0):

| Word | Bits | Field | Range |
|---|---|---|---|
| 0x16 | 0-4 / 5-9 / 10-14 / 15 | ShortsNumberY / X / Size / Side (0 left, 1 right) | 0-31 |
| 0x18 | 0-4 / 5-9 / 10-13 | BackNumberY (0-29) / Size / Spacing (0-15) | |
| 0x18 + 0x1A | 0x18 bits 14-15 are the low 2 bits, 0x1A bits 0-2 the high 3 bits | ChestNumberY | 0-29 |
| 0x1A | 3-7 / 8-12 | ChestNumberX / Size | 0-31 |
| 0x1A | 13-14 / 15 | SleeveLimits (0 none, 1 only long, 2 only short) / TightKit | |
| 0x1C | 0-1 | CaptainArmband in Sider 4 (unknown in Sider 6) | 0-3 |
| 0x1C | 2 / 3-8 / 9-13 / 14-15 | BackNumberType / NameY (0-39) / NameSize / NameShape (0 straight to 3 extreme) | |
| 0x1E | 0 / 1-5 / 6-10 / 11-15 | Name (0 on, 1 off) / badge LeftShortX / LeftShortY / RightShortX | 0-31 |
| 0x20 | 0-4 / 5-9 / 10-14 | badge RightShortY / LeftLongX / LeftLongY | 0-31 |
| 0x20 + 0x22 | 0x20 bit 15 low bit, 0x22 bits 0-3 high bits | badge RightLongX | 0-31 |
| 0x22 | 4-8 / 9-15 | badge RightLongY / unknown | |
| 0x24 | 0-4 / 5-7 / 8-9 / 10-15 | unknown / ShirtPattern (0-6) / NameStretch (0-3) / unknown | |

The two "UniColor" colours (radar/menu colour) are not in this file; Sider writes them to separate
buffers, which fits `UniColor.bin`.

## Generic definition (`.bin`, 96 bytes)

Packed bit fields (colours, patterns, collar, number style). Not decoded; bytes 0x4C-0x4F were
`75 ed ba 12` in every sample [?]. Decoding this is what a "kit editor" for generic teams needs.

## `UniformParameter.bin`

WESYS-wrapped. Inside: u32 count (1,734), u32 8, then per entry u32 data offset, u32 size (96 or
120), u32 name offset; then the names (`109_DEF_1st.bin` ...) and the data. Every entry is
byte-identical to the loose file of the same name [V]. The game loads it at start if it exists
(FUN_032dea10, guest 0x22dea10, also loading `RefereeColor.bin` and `BadgeData.bin`) [V].

The game reads kit definitions from this bundle (the copy in `dt00_ps4.cpk`), not from the loose
`_DEF_` files: a Sidest run that replaced both logged reads of the bundle only [V]. A kit mod must
patch the bundle.

`UniColor.bin` (WESYS, 44,200 bytes inside) is not decoded.

## Textures

Names: `<prefix><team id, 4 digits><p|g><n>[_part].ftex`

- prefix `u` normal kit (180 teams), `c` Champions League kit (25 clubs), `a` the 32 Asian
  Champions League clubs from `Team4.bin`. The prefix is just part of the name the definition
  points at [V].
- `p` outfield player kit, `g` goalkeeper, `n` the kit number (1st, 2nd, 3rd).
- Six files per kit [V], e.g. Liverpool home `u0103p1`:

| File | Size (px) | Format | Content |
|---|---|---|---|
| `u0103p1.ftex` | 2048x2048, 10 mips | 4 (BC3/DXT5) [I] | the whole kit unwrapped (sleeves at the top sides, shirt body with crest and sponsor in the middle, shorts at the lower sides; exact panel map [?]). RGB is the full kit colour; alpha is a mask over seams, crest, sponsor and collar (0 on plain fabric) |
| `u0103p1_srm.ftex` | 2048x2048, 10 mips | 2 (BC1/DXT1) [I] | material map (fabric shine/roughness) [I] |
| `u0103p1_back.ftex` | 128x2048, 1 mip | 4 | digits 0 to 9 stacked, back number font |
| `u0103p1_chest.ftex` | 64x1024 | 4 | front number font |
| `u0103p1_leg.ftex` | 64x1024 | 4 | shorts number font |
| `u0103p1_name.ftex` | 512x128 | 4 | letters A to Z and `.`, the name font |

### FTEX layout (as seen in kit textures)

Header [V]: `FTEX`, f32 version 2.03, u16 pixel format at 0x08, u16 width 0x0A, u16 height 0x0C,
u16 depth 0x0E, u8 mip count 0x10, 16-byte hash at 0x30. From 0x40, one 16-byte entry per mip:
u32 offset, u32 uncompressed size, u32 stored size, u8 level, u8 external-file number (0 for all
kits, so everything is inside the `.ftex`, no `.ftexs`), u16 chunk count. A mip is stored as chunks:
at the mip offset, one 8-byte entry per chunk (u16 stored size, u16 size, u32 offset from the mip
start, high bit set when the chunk is stored raw), each chunk zlib-compressed. Decoding the chunks
and the BC3 blocks reproduces the images described above [V].

A converter for new kits therefore needs: BC3/BC1 encoding, a mip chain, zlib chunks, and this
header. Community FTEX tools for PES 2017 to 2019 write the same format [I, not tried].

## Checked against Football Life's Sider kit module

`SiderAddons/modules/common/kits.lua` in Football Life 26 is Sider's kit server for **PES 2021
PC**. It works through Sider's own kit API, so it shows the later game's behaviour, not this one's.
What it confirms or adds (checked 2026-12-09):

| Point | Kit module (PES 2021) | Here (PES 2017 PS4) |
|---|---|---|
| `_srm` texture | Comment: the game simply adds `_srm` to the kit file name; configs do not name it | Same pattern, no `_srm` slot in the definition: consistent |
| `_realUni.bin` | Comment: "Game still checks for existence of these files"; it serves a dummy 120-byte file (`01` then zeros) to switch a team to licensed kits | Same existence check found in code (FUN_032dd330); same 120-byte size: consistent |
| Texture parts | `KitFile`, `KitFile_srm`, `ChestNumbersFile`, `LegNumbersFile`, `BackNumbersFile`, `NameFontFile`, plus `NameFontFile_ex` (game adds `_ex`) | Same five named parts. No `_name_ex` textures exist in this game: `_ex` is a later addition |
| Kit colours | Two `UniColor` colours per kit (Color1, Color2) | Fits `UniColor.bin` (not decoded) |
| Licensed flag in `Team.bin` | Byte +0x54, value 4 = unlicensed, rows of 0x5FC bytes | **Different**: rows here are 1,400 bytes and +0x54 is inside the Japanese name; do not carry over |
| Referee textures | `Asset/model/character/uniform/texture/#windx11/referee_<n>[_srm].ftex` | Same path and names |

The kit settings the module edits are exactly the fields of the licensed definition above.

Texture container, Football Life referee kit against this game's [V]:

| | Football Life (PES 2021) | Here |
|---|---|---|
| `referee_1.ftex` | FTEX 2.03, format 4, 2048x2048, 12 mips, all inside | FTEX 2.03, format 4, 2048x2048, 10 mips, all inside |
| `referee_1_srm.ftex` | format 4 (BC3) | format 2 (BC1) |

Same container and version; later textures carry the full mip chain to 1x1 and a BC3 `srm`. This game
loads 12-mip textures and a BC3 `srm` as they come [V] (see Converting).

Football Life's Sider kit database (`SiderAddons/content/kits`) is empty apart from its map files.
Its kits are in its archives, which are ordinary readable CPKs (not encrypted; some list the full
path in `FileName` with no `DirName` column) [V]:

| Where | Kit files |
|---|---|
| `Data/dt34_g4.cpk` | 12,954 kit textures, 3,349 definitions in team folders, `UniformParameter.bin` (3,362 entries, same layout as here), `UniColor.bin`, `RefereeColor.bin`, plus `UniNameFontPermissions.bin` (not in this game) |
| `download/data_s2526a/b/c.cpk` | season updates: about 3,350 definitions and 150-215 textures each |
| `Data/dt32_g4.cpk`, `dt35_g4.cpk` | the same shared template, font, model and cap folders as this game |

Same paths, same `u`/`a` prefixes, same parts; some files use capitalised parts (`_Back`, `_Leg`,
`_Name`). Definitions: 3,182 `DEF` and 142 `ACL` licensed, only 25 generic; there is no `CL` set.
Football Life's Liverpool home kit (`u0103p1`) has kit and `_srm` textures only and points its
numbers and name at the shared `EPL_whi_*` sheets [V].

## Converting kits from other games

### Football Life (PES 2021) to this game: done for FC Barcelona [V]

Tested in matches on 2026-12-09 (home, away, third and goalkeeper kits). Team ids match for most
clubs (Barcelona is 108 in both). The mod is `Sidest/kits/FC Barcelona (Football Life)/` (kept out
of git: it is Football Life content).

**Tool:** `scripts/fl_kits.py` does steps 1-6 for any licensed team (tests:
`tests/test_fl_kits.py`). Run from the repository folder:

```text
python3 -I scripts/fl_kits.py --fl "D:/Football Life 26" --game D:/pes17/CUSA04957 --team 108 --out "Sidest/kits/FL kits"
```

- `--team ID`, or `--team FLID:ID` when the ids differ; repeat it for more teams.
- All converted teams must share one mod folder, because the bundle is one file. A second run
  into the same folder adds to the bundle already there.
- It converts the `DEF` kits that this game also has for the team. A Football Life kit with no
  counterpart here (a fourth kit), a generic team here, and `CL` kits are left alone and reported.
- Collars this game lacks (117-138) are converted and added to the mod, see "Collars" below. `--collars` adds all
  22 of them, also without `--team`: a collar mod for other kits to use.
- Shirt model 151 and shorts 18-20 fall back to this game's model for the same kit, and the tool says so. None of
  Football Life's 3,328 licensed kits uses them.
- Sheets are recognised by shape (numbers 8:1, names 4:1), whatever their size. Shared Football
  Life sheets (such as `EPL_whi_back`) are converted once and written under each kit's own name;
  checked on Liverpool (103), whose Premier League sheets converted cleanly (not yet seen in game). A sheet this game lacks goes into `@dt02_ps4.cpk`.
- The `_srm` is converted (see "Raised detail").
- Run on the Barcelona kits, its bundle and its 12 sheets match the hand-made mod byte for byte.
  The kit textures have the same colour data, and an alpha that follows the mask more closely
  (each block uses its own alpha range).

Steps:

1. **Read the files** from Football Life's archives: the four `108_DEF_*_realUni.bin` from the
   newest season update (`download/data_s2526c.cpk`), the textures from `Data/dt34_g4.cpk`.
2. **Definitions go in the bundle.** The game reads `UniformParameter.bin` (from `dt00_ps4.cpk`)
   and does not read the loose `_DEF_` files. Patch the team's entries in a copy of this game's
   bundle (same 120 bytes each) and ship that copy at
   `common/character0/model/character/uniform/team/UniformParameter.bin`. `dt00` and `dt34` hold
   identical copies, so one file covers both. A loose copy of each definition does no harm.
3. **Kit texture and `_srm`:** the 2048x2048 kit texture loads as it is, 12 mips included. But:
   - Football Life's alpha is fully opaque. This game uses alpha as the decal mask (badge,
     sponsor, maker logos, seams: the parts drawn glossy, without the fabric). Without a mask the
     whole kit looks matte. Fix: rewrite only the 8-byte BC3 alpha blocks with a mask made from
     the kit's own colours (pixels far from the kit's dominant colours are decals); colour blocks
     are untouched.
   - Football Life's `_srm` follows a different channel convention and is converted (see "Raised detail").
     This game's own for the same kit has the seams of the old shirt.
4. **Collar:** this game has collars 1-116 and 901-916. Football Life adds 117-138, worn by 210 of its kits. The
   plain copies crash the game; `scripts/fl_collar.py` converts them (see "Collars"). Barcelona's home kit has 129.
5. **Number and name sheets:** Football Life's layouts differ, so these are rebuilt:

   | Sheet | This game | Football Life |
   |---|---|---|
   | `_back` | 128x2048, digits 0-9 stacked, one per 204.8 rows, 1 mip | 2048x256, digits in a row (not on an even grid), 12 mips; shared league sheets (`EPL_whi_back`) are 4096x512 |
   | `_leg` | 64x1024, one digit per 102.4 rows | 2048x256 like `_back` |
   | `_name` | 512x128: A-N in the top row, O-Z and `.` below, each letter in its own place: **not evenly spaced** (`LETTERS` in `fl_kits.py`: middles 22, 62, 100, 140, 177, 209, 244, 282, 310, 336.5, 371, 406, 446, 488 and 22, 62, 102, 144, 182, 220, 258, 297, 344, 388, 428, 468, 496.5; the same on all sheets measured) | the same places at 4x (2048x512); shared league sheets 1024x256 |
   | `_chest` | 64x1024 like `_leg` | none (the chest slot is empty) |

   (Letters put in 14 even cells, as the converter first did, are cut in the wrong spots: JORDI ALBA was unreadable
   [V: user, 2026-12-13].)
   Find each glyph by its column extent, scale it to this game's glyph size (back digits about
   192 high, shorts digits 95, letters 50 in a 64 row), centre it in its cell, encode BC3 and
   write it into this game's own sheet for that slot (1 mip). The colours are in the sheets.
6. **Number and name placement:** Football Life's values are tuned to its own glyph sizes, and its
   name height (36-37) is outside what this game uses (0-34): the name did not show at all. Copy
   from this game's definition of the same kit: words 0x16, 0x18, 0x1C, bits 0-12 of 0x1A and
   NameStretch (0x24 bits 8-9). Keep Football Life's colours, models and badge positions.

What Sidest needs: replacing existing files works from any mod folder. **A file the game's archives
do not have** (such as a new collar) is only added from a folder named `@<archive>`, for example
`@dt02_ps4.cpk/Asset/...`; elsewhere it is skipped.

### Collars

**Why Football Life's crashed (2026-12-13, from the program and the files [V]).** The game builds the name
`collar_%03d.fmdl` from the number and loads it if it exists (guest 0x1cbb170, 0x1e07a40); there is no table or limit.
A copied model crashes by its contents: the materials name `pes3DDF_Collar_NC` and `pes3DDF_Shirt_NB_NC`, which this
game does not have (it has `_LNM`), with a pattern picture and a vertex colour.

What is the same in both games: the skeleton's rest positions, the places on the kit texture (first texture
coordinates), and the mask's layout. `fl_collar.py` keeps the shape, bones and weights and takes the rest from
this game's collar 116:

- *Two parts.* This game's collars are `pes3DDF_Collar_LNM` (outer part, kit texture v above 0.9) and
  `pes3DDF_Shirt_NB_LNM` (the inside and plackets). Triangles are sorted into them by their place on the texture.
- *Second texture coordinates* are places on a shared picture of creases, measured on this game's 134 collars:
  inside `3.167u - 1.086, 0.817v - 0.119`; outer part `2.5u - 0.75` and one of two bands, `2.486v - 2.267` (30 of
  collars 1-116) or `2.466v - 2.123`. The band is that of the closest stock collar in shape.
- *The edge.* All collars of a game end in the same closed line, the neck opening of its shirts: 38 points here, 40 in
  Football Life, about 5 mm apart (up to 8). Unfitted, black slits show beside the neck [V: user, first try].
  `fit_to_shirt` moves the line onto this game's 38 points, with their bone weights, normals and texture places, and
  bends the cloth within 4 cm along with it.
- *Vertex colour* (baked shading in the later game) is dropped.
- *`collar_NNN_alp`* (DXT5, only alpha: where the shirt's creases give way to the collar [I]) reaches 72 in Football Life and
  182-189 here: the alpha is multiplied by 2.55. Its data comes in 64 KiB pieces whose size field is 0; it is
  rewritten in 16 KiB pieces. Collars 134-138 have no mask there and get an empty one.

New files go in `@dt02_ps4.cpk/Asset/model/character/uniform/nocloth/` (`#Win` and `#windx11`).

### Raised detail: folds, weave, seams (2026-12-13, from the program and the files [V])

No kit has a normal map of its own, in either game.

- *Folds:* `common/sourceimages/shirts_nrm` (1024x4096), one for all shirts.
- *Weave:* ShirtPattern (0x24 bits 5-7, 0 to 6) picks `uni_pattern_nrm%02d` and `uni_pattern_mtm%02d` (guest 0x1cbce60,
  0x1cbcfc0), 64x64 and repeated; shorts get `pants_pattern_mtm`, by a small table. The files look like three weaves here:
  0/1/2, 3/5 and 4/6. The number is not tied to a maker: 2,657 of Football Life's 3,328 licensed kits have 2. The field could
  hold a 7, with no file in this game; not tried. Football Life's are 512x512 `uni_pattern_normal%02d`.
- *Seams:* the `_srm` (blue 0, alpha 255) holds how the cloth, the seam lines and the armband shine. Here all 811 differ, each
  with the cut of its shirt. Football Life has five in all: 2,574 of 2,594 kits share one general cut. The values
  are the same on every kit checked: cloth R 139 G 230 there and R 178 G 93 here; seams and armband R 74 G 137 there and
  R 49 G 220 here. `convert_srm` moves the block colours between them. Before that the converter kept this game's
  file, and the new Barcelona shirt had the seams of the old one (its shoulder yoke) [V: user].

### Other versions

- **PES 2018 to 2020:** same definition layout and FTEX container; expect the same steps, the font
  layout to be checked per version.
- **PC DX9 era (`.dds` kits):** need encoding into this FTEX layout and a definition written from
  scratch with the field table above.

## Open

1. Converted collar 129 loads and shows on players (2026-12-13 [V: user]); the fitted edge and the other 21 have not been judged yet.
2. Generic definition layout (96 bytes) and `UniColor.bin`.
3. The unknown bytes of `_realUni.bin`: 0x13, 0x26, 0x27 and the unknown bits of words 0x1C,
   0x22 and 0x24. Football Life's 0x13 values differ from this game's for the same kits and
   loaded fine.
4. Giving a generic team a licensed kit (new `_realUni.bin` and textures).
5. Football Life `CL` and `ACL` kits, and kits without a counterpart here (new bundle entries).
