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
`hit/stadium/st009/` [V]. **The menu shows ids up to 63 only**: its
table keeps an id in 6 bits (guest 0x15bdbb0 writes, 0x15bd950 reads), so 120 becomes 56 and is dropped [V, code; st062 and
st063 were played, st120 did not appear, user 2026-12-25]. It has room for 40 stadiums, 28 of them its own; a 41st would be
written over the first (guest 0x1595b70) [V, code], so Sidest leaves it out. The stock list has 29 ids up to 50, id 48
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
The largest stock stadium, st024, is 189 MB (180.4 MiB); st002 is 148 MB with 384 files.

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

## Conversion at game start

Play in the launcher runs `scripts/sidest_stadiums.py` first (tests: `tests/test_sidest_stadiums.py`):

1. A pack is for a later game when its main scene has `StadiumModel` entries above version 2, or
   `EnlightenStadiumModel` ones. Right for all 13 Football Life packs, the PES 2019 London and Wembley
   ones, all converted packs and stock st001 [V].
2. Those are converted with `fl_stadium.py` into `Sidest/_converted/<Name>`, written beside it first and
   renamed when complete. `state.json` there holds what each was made from (names, sizes and dates of its
   files, `CONVERTER_VERSION`, whether a later game was found) and it is made again when one changes.
   **Raise `CONVERTER_VERSION` when the converter's output changes.** A pack that failed is not tried again
   until it changes, except after a full disk or too little memory.
3. Ids: the pack's own when the game and the other packs leave it free, else the lowest free one. Every
   name keeps its id for good, also when switched off. st009 is never given out.
4. The loader (`choose_pack`) uses the converted copy in place of the pack. A pack for a later game
   without one is not used, so starting `pes17recomp.exe` directly cannot crash on it.

Anfield and Molineux together took 213 s at first and 46 s now, with the same bytes: textures are
converted on up to 8 processor cores. Pillow's own DXT5 writer is faster still but worse (mean over 24
pictures: colour 37.2 against 38.7 dB, alpha, which holds half of every normal map, 79.8 against 93.2 dB).
With nothing to convert the step takes about 1.3 s.

**Empty models.** Football Life's Anfield hides four parts of its stands with a 448-byte model that has no
mesh and no mesh group (blocks 1 and 3). This game reads the group of every entry in block 2 without a check
(FUN_02a065e0): access violation at guest 0x1a07e07 while the stadium loads [V, log of 2026-12-13 and
disassembly]. They now count as missing and become invisible models. No other Football Life pack in the
folder and no stock stadium looked at has one.

**Anfield: tunnel, aerial opening, ground layers (2026-12-13, from files [V]; confirmed in a match [V: user]).**

- *Tunnel.* The game plays the first row of `table_ent.bin` that fits. This game's table has tunnel rows for
  stadium 4 (and for 1, 2, 6, 7, 11-20, 22-24, 27-31, 34-36, 38, 40, 42-46, 49-51), and the pack's rows stood behind
  them. A pack's row now replaces the stadium's own row of the same scene and conditions (`stadium_scenes`).
- *Aerial without a table.* Anfield has no `table_ent.bin`. Scenes every opening loads
  (`ent_001_view_st000_mob.fdc`, `ent_020_order01_st000_mob.fdc`) name its surroundings, `st007_bg`, in place of
  people; the camera is in `ent_001_view_st000_cam1.fdc` and `ent_020_st000_cam.fdc`. `own_aerial` recognises this
  and gives the stadium copies of Camp Nou's (st002) rows of `ENT_001_CMN`, `ENT_020_ORDER01` and `ORDER02`.
  The light is st002's. `st004_bg` in the pack is nearly empty.
- *Size.* `st007_bg_main001.fpk` is 204 MB (3 million triangles, half of them leaves); this game's largest
  surroundings are 21.6 MB. `fl_thin.py` brings a package down to 24 MB of meshes: whole loose pieces go, smallest
  for their distance first; leaves get fewer and larger. Whether the game could load more is not known.
- *Picture names.* Surroundings get the folder `stNNN_bg`; a picture in the stadium's own folder that has the old
  number in its name (`st007_bg_buld212_bsm`) keeps it, 47 in Anfield.
- *Letters and streaks on the pitch.* `center1_rain.fmdl` (a wet layer over the pitch) uses `pes3DDC_Puddle_GGX`,
  which this game lacks; it then showed another picture (the tunnel's sign). Now `pes3DDC_Puddle_LNM`, as in this
  game's own rain layers. `*_snow.fmdl` is made invisible: no stock stadium has such a layer.

**Gaps closed after converting all 19 Football Life packs with a stadium (2026-12-13, from files [V]; of these
changes none has been seen in a match).**

- *PES 2018 scene tracks.* Type 5 with 440 bytes is this game's 444-byte track with two u16 in front; type 0 with 60
  bytes is the 64-byte one without its second word. Signal Iduna Park gets its own tunnel by that. Type 0 with 40
  bytes (with cameras of 276 and settings of 172 bytes) is still refused: two opening cameras, of San Siro and
  Giuseppe Meazza.
- *Materials.* `pes3DFW_Glass3` (no reflection picture) becomes `fox3DFW_Glass_CommonRef_LNM`; `..._LayerMul`,
  `..._LayerBl_MaskUV`, `..._LayerBl_SubNorm_MaskUV`, `pes3DDC_Adjust_100_GGX`, `Blin_Translucent_SubTrm` and
  `Glass2_ShadowLayer_ShadowUV` become this game's plainer ones. No material in the 19 packs is unknown now.
- *Stand-ins for missing models* were copies of the package's smallest model with all its vertices: 24 x 3 MB in
  Etihad's and Wanda's surroundings. `fmdl_stub` keeps one vertex per mesh.
- *Mesh groups.* Etihad's ground and Stamford Bridge's bench name a group behind the end of the list (19 of 1), which
  this game reads unchecked (see "Empty models"). `fmdl_groups` uses the first one.
- *Stadiums of the later game itself.* Most folders in Football Life's `stadiums/common` hold only extras (Allianz
  Arena: one thumbnail); the stadium is `asset/model/bg/stNNN.cpk` in `dt30_g4.cpk` or `dt19_x64.cpk`. When such a
  folder lies in `Sidest/stadiums`, `base_tag` finds its number in the `map_*.txt` lists (Allianz Arena 11, Wembley 5,
  Emirates 52, Johan Cruijff Arena 70), else from the thumbnail, and `LaterGame.stadium` supplies it.
  Their tunnels and aerial openings are rows for that number in Football Life's own `table_ent.bin`
  (`ent_007_st011_*`, `ent_001_aerial_st011_*`): not carried over yet.

## Tested packs

| Pack | Made for | Result | Cause |
|---|---|---|---|
| Anfield (st004, 481 MB) | PES 2021 / Football Life | In the picker; crashes on load | Too large: the game loads a stadium archive whole into a block of 190 MiB (0xBE00000, see [stadiums-native.md](stadiums-native.md)) [V]. Converted with `scripts/fl_stadium.py`: loads whole, then the crash at guest 0x27d2b3d (below) |
| London Stadium (st009, 66 MB) | PES 2019 | In the picker; whole archive read; crashes before the first frame | See below |
| Stadio Giuseppe Sinigaglia (st250) | PES 2017 **PC** (DX9) | Not detected | Old PC layout `common/bg/model/bg/...`, `.model`/`.mtl`/`.dds`; not a Fox pack [V] |

London Stadium, in order:

1. Own crowd file `audi/#Win/audiarea_st009.fpk`: integer divide by zero in the crowd generator
   FUN_02d44140 (guest 0x1d45dd5, JobExecutor thread). It picks a crowd model with
   `random % count` and one group's count is 0 [V]. With st001's crowd file this passes.
2. Then: access violation at guest 0x27d2b3d (FUN_037d2b20) on a JobGraph worker. This is the
   event 0x572 builder, not a render buffer overflow (an earlier reading here): the faulting
   instruction is `mov rcx, [rbx+8]` with rbx the listener object's first field, which is empty
   [V, disassembly 2026-12-09]. See "The event 0x572 crash" below.
3. Still crashing at 2 with st001's light, pitch, pitch textures, crowd, collision and every side
   part (cheer, effect, staff, standsFlag, tv, ad, big_flag, scarecrow). Left: the main model
   `st009.fpk` with st001's four condition files beside it (not yet run). If that crashes too, the
   2019 main model itself does not fit this game.
4. 2026-12-09, after the TV/draw-parameter fix: converted with `fl_stadium.py --from-game audi`
   (own model, light, effect, TV; st001's pitch, ads, crowd and condition files), the 0x27d2b3d
   crash is gone and the scene loads. New crash: access violation at guest 0x1d1d408 in
   FUN_02d1d020 (JobExecutor): it walks the scene's model entities and reads a loaded model that
   is null [V, disassembly]. Cause: the scene `st009.fpkd` names 12 models (`scenes/back1` ...
   `right2.fmdl`) but `st009.fpk` holds only `center1-3.fmdl` (3 entries, 8 MB) [V]. The pack is
   incomplete, probably made to sit over PES 2019's own st009. This game cannot supply the rest:
   it has no `st009.cpk` at all (`dt30_g4.cpk` holds 34 stadium archives, none for st009; only
   st009's collision file is stock) [V]. This test says nothing yet about whether a 2019 model
   renders here.
5. 2026-12-10, PES 2019 Wembley (st009): its `st009.fpkd` is byte-identical to London's (one
   community template; the whole stadium is in `center1-3`). `fl_stadium.py` now unsets
   `modelFile` references to models the package lacks (value `0xb8a0bf169f98`, the hash of the
   empty string, as in stock `light/#win/test.fpkd`). Still crashed at 0x1d1d408: the entity
   there is an **`AudienceAreaDataBody`** (class getter FUN_02ca2ec0 names it), i.e. the crowd
   area's `audiarea.bin` came back null. Cause: renaming st001's files changed the path text but
   not the fox2 string hashes (below), so the renamed reference no longer matched [V].

6. 2026-12-10, with the hashes fixed: Wembley loads into a match with correct lighting, crowd,
   pitch, ads and staff, but **no stands** (crowd floating); converted Anfield showed the same.
   The models are not the problem: Wembley's `center1-3.fmdl` have the same FMDL 2.03 header,
   block layout (section 0 bits 1-4,6-14,16-18,20; section 1 bits 0,2,3) and shaders
   (`fox3DDF_Blin_LNM`) as st001's [V]. Their largest piece is 10.3 MB (stock largest: 9.1 MB in
   st014). Difference found: PES 2018+ packs name the main scene `stNNN_modelset.fox2` inside
   `#Win/stNNN.fpkd`; stock names it `stNNN.fox2`. `fl_stadium.py` now renames that entry (name,
   length, MD5). Result: no change, and the `modelset` string in the executable belongs to the
   staff XML (`staffset`/`modelset`/`modellist`, FUN_02db2f70), not to stadium scenes. The
   rename is harmless and stays. All 107 textures the centre models name are present.
7. A/B: st001's main model (`st001.fpk/.fpkd`, renamed with hashes, plus its 65 textures) in
   place of Wembley's: stadium geometry draws (roof, tunnel, stand outlines), so loading works
   and Wembley's own FMDL files are what this game does not draw. But the whole scene washes
   out to white/grey, as converted Anfield did. Render settings are not it (Wembley's
   `draw_parameter_df.xml` differs from st001's only in `bill_model_intensity`). Next test: all
   of stock st001 renamed to st009 (`Test st001 as st009` pack) as a baseline for the rename
   pipeline. Result: the same grey/white washed-out scene, with the whole st001 stadium visible
   (also after writing every file with the stock names' real case, e.g. `st009df_FILTERLUT.ftex`;
   my archive reader had lowercased them). Ruled out: render settings, the Stadium.bin row (copied
   from row 0, st001's), StrCode/MD5/PathCode64 hashes of st001 paths or names inside the
   packages' inner files (none found; only the FMDL texture folder string, which the rename
   handles), `modelShadow/light_factor.ftex` (generic 128x64, not per stadium). The game asks for
   `/Assets/pes16/model/bg/stNNN/effect/effect_stNNN_df.xml`, which no stock archive has (the
   effect package holds `effect_config.xml`). Next: stock st001 served unchanged by Sidest as
   st001 (`Test st001 unchanged`), to separate the renaming from Sidest's archive. Result: **also
   washed out**, while the same stadium from the game's own archive looks normal. So the cause
   was Sidest's generated archive, not the renaming or the content.

**Cause: table order.** The game's CPK tables (stNNN.cpk and dt00/dt03/dt15/dt30) are sorted by
the whole path `dir/file` compared **upper-cased**, so `_` (0x5F) sorts after letters [V: stock
st001.cpk and those four archives match `sorted(paths, key=str.upper)` exactly]. CRI finds
entries by binary search in that order. Sidest sorted its generated stadium archive by directory,
then file, byte by byte; `stNNNdf_FILTERLUT.ftex` and `stNNN_xxx.ftex` then swapped places and
some files were silently not found (colour grading and others), which washed every stadium out.
Its inserts into the game's archives used the same wrong rule. Both fixed (`cmp_synth`,
`cmp_add_row`), with failing-first checks in `tests/test_sidest_stadium.c` (`toc_sorted`).
This likely also explains Anfield's white scene. With the fix, unchanged st001 served by Sidest
looks normal [V, user 2026-12-10].

**Wembley stands still missing: detail levels.** After the fix Wembley loads with crowd, pitch,
ads and staff but no stands. Its stand models (center1-3) use the same vertex, mesh and material
formats as stock. They differ in the level-of-detail data: block 16 counts **1** level (one face
info per mesh), and block 20 ends in `5.0, 0, 0, 5`. All 4035 stock stadium-area models that
are not sky domes count **8** levels and end block 20 in `0, 0, 0, -1`. Only the 107 stock sky
domes have the one-level layout. In the Wembley pack, the models that draw (ads, staff, pitch,
backdrop) all have the 8-level layout; the ones that do not (center1-3, sky dome, TV screens)
have one level. `fl_stadium.py` now rewrites one-level models in the main package
`#Win/stNNN.fpk` (`fmdl_lod8`): 8 copies of each mesh's face info, block 16 count 8, block 20
ending in `0, 0, 0, -1`. Result: **still no stands** [V, user 2026-12-12]. That run was not a
fair test: the group records (block 2) also hold each group's first face info at +16, which
stock keeps at 8 x first mesh [V, 65 stock multi-group models], and it was left unscaled.

**Shader names.** Every field of center1-3 was then compared with the 396 main models of the stock
stadiums. A material (block 8) names a shader family, then a variant: stock is
`fox_3ddf_basic_nrmuv` + `fox3DDF_Blin_LNM` (4724 meshes with the same textures, parameters and
vertex layout). The community models of Wembley, London and Anfield repeat the variant in both
places (`fox3DDF_Blin_LNM` twice), which no stock model does. `fl_stadium.py` (`fmdl_shaders`,
table `SHADERS`) now writes the stock pair; names without a known pair are reported, not guessed
(Anfield has several `fox3DDF_GGX*`). Also set like stock: mesh bone group 0 in models without
bone groups, and the group records above. Whether the names are what stops the drawing is not
proven yet. Result of the run with all three: **still no stands** [V, user 2026-12-12]; sky shows
between the crowd blocks, so the stands are not drawn rather than drawn white.

**Correction to step 7.** The A/B that drew geometry replaced `st009.fpk` *and* `st009.fpkd`, so it
cleared neither Wembley's models nor its scene. Wembley's scene has 12 models, 9 of them unset by
`drop_missing_models`; the game may wait for, or give up on, unset ones. Next test, `Wembley San
Siro mix`: st001's scene and 15 models with only center1-3 replaced by Wembley's converted ones.
Only San Siro's sides visible = Wembley's models are at fault; both visible = the unset entries
were; nothing visible = Wembley's models stop the whole scene. Result: **Wembley's roof and stands
drawn, with correct lighting** [V, user screenshots 2026-12-12].

**First reading, refuted below: a scene must have all its models.** All readable stock scenes (st001 ...
st046) have 10-22 models, none unset and none missing from the package. `fl_stadium.py` no longer
unsets missing models; `fill_missing_models` adds an invisible one for each (a copy of the
package's smallest model with every index 0), so the scene keeps its shape. The centre models that
drew already had the shader, bone-group and detail-level changes above; which of those are needed
is not known. The package writer (`fpk_write`) reproduces the non-empty stock packages byte for
byte (1413 of 1584). Wembley alone, built this way: **still no stands** [V, user 2026-12-12].

**The scene's list.** A fox2 `DataSet` entity has a `dataList` (name hash -> entity address). The
community st009 scene holds 12 `StadiumModel` entities but lists **three** (C1, C2, C3); the other
nine are leftovers, so unsetting or filling them changes nothing for drawing. st001's scene lists
all 15. The community `StadiumModel` is also class version 3 (u16 at entity +0x1a; stock 2) with
`demoGroup` and `customBits`, names this game's executable does not contain. Three variants, one
launch: A (st009) stock st001 scene, the pack's centre models, invisible others; B (st003) its own
scene listing all 12; C (st005) its own scene as version 2 without the two properties, still
listing 3. Result [V, user screenshots 2026-12-12]: **A and C draw the stands, B does not.**

**Cause: scene entity version.** PES 2019's version 3 `StadiumModel` in the main scene is not drawn
here; the same scene with version 2 entries and without the two properties is, even with three
models listed. `fl_stadium.py` (`fox2_older`, table `OLDER_CLASSES`) rewrites them in every scene.
Across the Wembley and London packs it is the only class newer than the stock scenes'; Anfield also
has many classes that no readable stock scene has (TimeOfDay*, Enlighten*, ...).

**Crowd layout.** With `--from-game audi` Wembley's crowd stands on San Siro's layout, so blocks float.
Both packs ship their own `audiarea.bin` (London's had been swapped for st001's in the test copy); see
"Crowd layout" below for why they crashed and what the converter does about it.

**fox2 string hashes.** Every string in a fox2 scene's string table is stored with its StrCode64:
CityHash64WithSeeds(text + NUL, 0x9ae16a3b2f90404f, (text[0] << 16) + len) & 0xFFFFFFFFFFFF, where
the CityHash is version 1.0 up to 64 bytes and 1.1's loop above that. This matches all 3355
strings in st001's scenes [V]. Entity data refers to strings (names, FilePtr paths) by that hash,
so a renamed string needs its hash rewritten in the table and in the entity data;
`fl_stadium.rename` does this (and the MD5 of each package entry's path).

Baseline: stock stadiums and a team mod load in matches with Sidest on [V].

**2026-12-12, in game:** London (as st003, scene entries at version 2) loads and its structure and roof
draw, but washed out. Wembley (st009, own crowd layout) crashed while loading, guest 0x1e6470b.

**Wembley's crash: version 2 skeletons.** The dump shows FUN_02e64420 on the first of 17 entries; the
staff packages' `mob_high*_skel.ask` have 17 bones. PES 2019 writes `.ask` version 2; all 208 stock
ones in 27 stadiums are version 1 [V]. The lookup FUN_02e76550 returns null and the game reads through
it. Earlier Wembley builds did not crash because their staff scene entries were still version 3 and
were ignored; making them version 2 is what loads the skeletons. The converter now rewrites them:

| | version 1 (this game) | version 2 (PES 2019) |
|---|---|---|
| header | 8 bytes: version, bone count | 16 bytes: version, bone count, 0, 0 |
| bone | 44 bytes: 0, name offset, parent, position (3 floats), 0, rotation (4 floats) | 28 bytes: the same without the rotation |
| after the bones | names | rotations (16-aligned, 16 bytes each), then names |

Name offsets count from their own field. All eight of Wembley's convert to st001's files byte for byte.

**London's washout: colour tables under st001's name.** The pack is built on st001, and its light
scenes name `st001/sourceimages/tga/st001df_FILTERLUT.ftex` (also dr/nf/nr), which it does not ship.
st001's archive is not open in another stadium, so the table is missing. The converter now points st001
paths at the pack's own id (37 packages in London) and copies the textures they name from the game. It
leaves a pack alone when it ships textures under st001 names. Seen in game: London's colours are right,
and Wembley no longer crashes on the skeletons (next crash below).

### Crowd layout (`audiarea.bin`) and the 0x1d45dd5 divide by zero

Format [V, all 26 stock layouts read]: header `A u32, B u32`, then 12 section offsets. A section is
`side u8, tier u8, area count u16`, then area offsets. An area is 6 floats (bounds) and a block count
u32, then blocks of 0x60 bytes: index u32, 3 floats, 4 corners (xyz), 4 uv pairs. Float 2 is the home
share in a normal match, float 3 in a split-crowd match: 0.6 and up picks home fans, 0.4 and down away
fans, between them mixed. Sides: 0 and 1 are the long sides (+z, -z), 2 is -x, 3 is +x.

A and B choose a model group per side (FUN_02d4f7a0; FUN_02d4f5e0 swaps sides 1 and 2 on the way):

- Normal match: A names the sides that may hold away fans (group 1). 0: side 3; 1: 2; 2: 1; 3: 0;
  4: 1 and 3; 5: 0 and 3; 6: 1 and 2; 7: 0 and 2. Other sides are group 0, with no away models.
- Split-crowd match: the away end (side 2 when B is set, else 3) is group 2, with no home models; the
  other end is group 0; the long sides are group 1.

All 26 stock layouts keep to this without exception [V]: group 0 shares are 0.50 or more, group 2 shares
0.40 or less. Asking for a kind the group lacks divides by zero. The PES 2019 layouts break it twice:
they copy float 2 into float 3, so the away end asks for home fans (Wembley's dump: group 2, 0.86), and
A does not match where the away fans are (Wembley has A = 1 but away blocks on sides 1 and 2, needs 6;
London has one stray away block on side 3, its dump: group 0, 0.179). This is also what London's own
layout crashed on at step 1 above. The converter (`crowd_ends`) picks A to fit, and changes only shares
that still ask for a missing kind; all 26 stock layouts pass through unchanged.

**Marked shares and the crash at 0x1e3c516 (2026-12-24)** [V]. Football Life adds 2 or 4 to the home share (floats 2 and 3)
of some blocks: its Camp Nou has 4.957 where this game's has 0.957 for the same seats. No stock layout of this game has a share above 1.
What the marks mean there is not known [?]. The waving flags have their own file with the same layout,
`standsflag/#Win/flagarea_stNNN.fpk` (`flagarea.bin`; only st050's is laid out otherwise), and **that one crashes**: FUN_02e3bd10
(guest 0x1e3bd10) lists the places in a block, shuffles them and takes `(share - 0.6) / 0.4 * 0.85 + 0.15` of them, without a limit.
Two dumps have a rate of 9.26 (share 4.957) and 11 places, so it takes 103, reads past the list and uses what it finds as an index.
First only `audiarea.bin` was cleaned, and it crashed again with the same numbers.
Marked `flagarea.bin`: Football Life's st002 and st011 only. Marked `audiarea.bin`: those, st016, Parc des Princes, Bernabeu, Tottenham,
Aspmyra and Ramon Sanchez Pizjuan; converted Paris, Bernabeu and Tottenham play with it, so there it seems harmless.
`plain_shares` takes the marks off both.

### Textures without smaller mips

London's roof and seats looked jagged: 148 of the 155 textures it uses have one mip. Of 4448 stock
textures only 277 do, named `nomip`, `*FILTERLUT` or `tv_dummy` [V]. The converter now makes the missing
mips (needs Pillow). London's own textures are small as shipped (most 256x256 or less), so close-ups stay
soft; the converter shrinks nothing in this pack.

**Result, 2026-12-13, in game (user):** London and Wembley both load into a match with their own crowd
layouts. Accepted as complete for now.

**Open:** the ground around Wembley's pitch (the grass beyond the touchline, seen in the walk-out) is
blurry, as if a small texture were stretched over it. Cause not looked into.
Ruled out: Wembley's shared `turf_bsm_alp_rgba32.ftex`
(2048x2048, which Sidest skips). Only the pack's 2019 pitch model names it, and the converter replaces that
model with st001's, because it uses the material `pes_3ddf_pitch2019`. Both packs have st001's pitch model,
so look at Wembley's own stadium models first.

### Why these packs are plug and play under Sider but not here

Read from Football Life 26's stadium server (`modules/common/stadiums.lua` 1.60, 2026-12-13) [V]: it only
redirects file names. `make_key` puts the chosen pack's folder in front of a requested path and `get_filepath`
returns the file on disk; nothing is converted. Packs work there because they are built for that game's
formats. Conversion is needed here because this game is older (scene classes, skeletons, materials, BC7).

What it does that Sidest does not:

- Picks a pack per match by home team or competition (`map_teams.txt`, `map_competitions.txt`) and returns
  the pack's id from `set_stadium`. Many packs can therefore share st009.
- Serves a pack's shared files (`bg/common`: pitch, turf, colour tables, staff, goals) for that match only.
  Sidest skips shared files without `stNNN` in the path.
- AddOn variants by season, time of day, weather, competition and home team.
- Serves `common/demo` (walk-out scenes) and the commentary file `50_main.awb` with the stadium.

Shared files in our packs (2026-12-13) [V]: Wembley and London each have two, `turf_bsm_alp_rgba32.ftex` (only
the 2019 pitch model names it, so unused here) and `grassfin_bsm_alp.ftex` (256x256; the game's is 128x128).
Wembley also has the commentary file. Anfield has hundreds: staff textures, boards, corner flags, colour
tables, pitch and walk-out scenes. A shared file that a pack's own model names can be put in the stadium's
archive by renaming its path; one the game itself asks for (grass blades, goals) would need per-match
replacement inside `common.cpk`, which Sidest does not do.

## Feasibility: Football Life / PES 2021 stadiums without losing quality (2026-12-13)

Goal (user): drop a current Football Life / PES 2021 stadium into Sidest and have it converted, with
feature parity and minimal quality loss. Survey of the 15 stadium folders with a main model in Football Life
26 (two of them, Old Trafford and Jose Alvalade, are partial), against the 27 readable stock stadiums [V]:

| Area | Finding |
|---|---|
| Shaders | Stored in data files, `dt00_ps4.cpk` `shaders/ps4/*.fsop` (name, then two sized blobs, XOR 0x9C) with `.lua` technique lists. 3969 of 4332 material uses (92%) name a technique this game has, with its compiled shader |
| GGX | **Already in this game** (`fox3DDF_GGX`, `_NC`, `_NrmUV`); stock stadiums use `fox3DDF_GGX_LNM` 839 times. The family is `fox_3ddf_ggx_nrmuv` or `fox_3ddf_ggx`. The `_LNM` names resolve through `*nolnm_ps4.lua` to the plain shaders |
| Missing techniques | 18, 363 uses: `GGX_LayerSRGBBl` 111, GGX decals about 110, `Glass2`/`Glass3` 95, `Pitch2020` 14, emissive 16, animated 7, a few others. Adding one needs a PS4 (GCN) shader in the `.fsop`, or a substitute in our renderer |
| Geometry | FMDL 2.03 in both. Main models up to 669k vertices in a complete pack; stock goes to 529k |
| Textures | Mostly DXT1/DXT5. BC7 is heavy in four packs (Molineux 290, Sanchez Pizjuan 207, Paris 140, Etihad 108); a few BC5 (9) and format 12. The renderer already maps BC7; the game's own loader does not accept it |
| Colour tables | Same format in both: RGBA8 16x16x16 |
| Size | 6 of 13 complete packs are over the ~192 MiB block before conversion: Anfield 377, Aspmyra 231, Etihad 225, Dortmund 224, Bernabeu 208, Wanda 203. The rest are 128 to 178 |
| Scene classes | `StadiumModel` 3 (solved). Not in any stock scene: TimeOfDay group (13 packs), `ColorGrading`, `GrShadowSettings`, Enlighten (15 packs) |
| Enlighten | Real-time bounce light with precomputed data (`.sse` and others). The engine has no such code; only a baked approximation is realistic |

Not known: where the 192 MiB block is set and whether it can grow; whether the new texture formats can be
passed through the game's loader; frame time with 669k-vertex stadiums.

### Boards, banners, tunnels and walk-outs (2026-12-13, from files only; nothing run in game)

**Banners and fixed boards.** `stNNN/ad/#Win/ad_stNNN_<set>.fpk/.fpkd` is a 3D scene laid over the stadium,
one per competition set: `normal`, `cl`, `el`, `sc`, `acl`, `olc`. st001's `normal` is an empty scene; its
`cl` and `el` hold one small model [V]. The packs use the same six names (a few add `eu`, `cl_best`,
`tournament`, which have no slot here) and put banners, covers and static boards in them as normal models at
their own positions. Stamford Bridge and Tottenham use only shaders this game has; the one difference is
`StadiumModel` version 3, already converted.

**Animated ad boards.** `Asset/model/bg/common/bill/<pattern>` (models, faces, `BillModel` 2 with a
`TransformEntity` each, so placement is data) and `common/bg/model/bg/bill/<pattern>/*.xml`. The pattern is
chosen by `common/bg/model/bg/bill/config/config.xml` [V], in the order of its `<condition>` rows:
`stid`, `compeid`, `hometeamid`, `teamexclusion`, `language`, `region`, `title` -> `pattern` (-1 = any). 44
conditions in stock, for example stadium 24 with home team 1248 -> `team_framengo`. So boards for a stadium, team
or competition need a new pattern folder and a row, not a code change. Football Life has the same file. Not
tried: adding a row and a pattern.

**Tunnels.** This game already has them per stadium [V]: `common/demo/fixdemoobj/passage/passage_st007`,
`_st011` (and a national variant `n`), `_st022`, besides the generic `passage_01` to `_03`. The scene
`ent_007_stNNN_obj.fdc` names `passage_stNNN.xml`; `ent_007_stNNN_cmn_cam/_pl/_mob` are its cameras, players
and extras. `common/demo/fixdemo/ent/table_ent.bin` lists which scene plays when; a new stadium needs rows there.
Its layout is only partly read (header of counts and offsets into 4, 2 and 1 byte pools). Most Football Life
packs replace the generic `passage_01` to `_03` and their cameras, which would change every stadium here, so
the converter should rename them to the pack's own id.

**Cutscene files (`.fdc`).** 804 names exist in both games, 117 identical. Others differ in content, and
Football Life's name `.fpk` files where this game names `.xml`. Whether this game plays the newer ones is not
known. Player animation is mostly referenced by name in the newer files (18.7 KB against 552 KB for
`ent_007_passage01_cmn_pl`), so missing animations may have to come along.

**LED brightness (2026-12-13).** Ribbon boards and other LED boards in `ad_stNNN_*.fmdl` (shader
`pes3DFW_Constant_SRGB_Bill`) are lit by the model's `SelfColorIntensity`. The one stadium with the same board set in both
games, st029 (`normal`), has 10,000 here and 85,000 in Football Life [V]; this game's own LED boards use 5,000 or 10,000,
Football Life's 3,000 to 85,000. At 85,000 Tottenham's letters glow white here (seen by the user), so the converter lowers
boards above 10,000 to 10,000 (`fmdl_leds`). Big screens (`tv_*`) have 50,000 in both games and stay. Seen in a match
on Tottenham (2026-12-13): the user called it mostly ok.

**Distant surroundings** for the aerial shots: `fixdemoobj/stNNN_bg` with `ent_obj_stadiumbg_stNNN_*`. Stock
has st002 and st024; six packs ship one or more.

**Shared files per stadium.** Staff, goals, nets, turf and flags have no per-stadium path here. They need the
loader to swap them when the stadium is known, or the models renamed into the stadium's archive.

**Enlighten.** Football Life's executable contains it (`EnlightenSystem`, `EnlightenStadiumModel`); this game's
does not. It is licensed third-party code compiled into a Windows program and tied to that renderer, so it
cannot be moved over. User decision 2026-12-13: parity is wanted without Enlighten. This game's own equivalent
is baked: all 27 stock stadiums have `TppLightProbe` and `TppLightProbeSHCoefficients` (2 and 1 of 15 packs),
so bounce light can be computed at conversion and written as light probes.

### First Football Life conversion: Stamford Bridge (2026-12-13)

`fl_stadium.py "<pack>" "Sidest/stadiums/Stamford Bridge" --game <game> --id 41`. The pack goes from 128 to
71 MiB, mostly because its Enlighten data (53 MB) is left out. **The user played a match in it on 2026-12-13: stands, crowd,
banners, TV and match cameras fine;** no tunnel, and the entrance scene was off (next section). What the converter learned, from the files [V]:

- `EnlightenStadiumModel` has every property of this game's `StadiumModel` plus 12 (two from version 3, ten
  Enlighten settings), so it becomes a StadiumModel version 2. `EnlightenProbeSet` and `EnlightenSystemContainer`
  are taken out with their transforms and their rows in the DataSet's `dataList`; the `.sse .caw .pat .puv .rnt
  .vis` files go too. Most other Football Life packs carry 49 to 53 MiB of them: without it Aspmyra (179),
  Etihad (173), Bernabeu (155) and Wanda (151) fit the 192 MiB block; Anfield (328) and Dortmund (224) do not.
- FTEX format 9 (BC5 normal maps) becomes DXT5 as the game's own are stored: x in alpha, y in green, 132 elsewhere.
- GGX, 4MT, GlassColor, Constant, Adjust and Translucent materials named twice get this game's family names.
- `--id N` gives a pack its own stadium id; most packs are st009.
- `Asset/model/bg/common/ad` scenes for normal, cl, el, acl, olc and sc move to `stNNN/ad`; the game's st001 fills
  the missing ones. `AddOn` folders (optional turfs, goal colours) are ignored.

Not carried over: the pack's light (`af`/`ar` only; st001's four are used), its pitch model (st001's is used,
Pitch2020 does not exist here), its colour tables and other files under `common`.

### Walk-out scenes and tunnels: `table_ent.bin` (2026-12-13)

`common/demo/fixdemo/ent/table_ent.bin` (dt12, not compressed) says which scene files an entrance uses. The
layout is known: the stock file comes back byte for byte from `scene_rows` + `scene_table` in `fl_stadium.py` [V].

- Header, 14 u32: rows, strings, 0, u32 values, u16 values, bytes, string pool size, then the offsets of the rows'
  last u32, the string ends, 0, the u32s, the u16s, the bytes and the string pool.
- 74 scenes (`ENT_007_CMN`, `ENT_009_CMN`, ...) with 3035 rows. A row is 8 file names, 5 conditions (u16), 2 u32
  (masks, meaning unknown) and 1 u32. A second part (51 sequences, 468 entries) names scenes; it is kept as it is.
- A condition is `type << 8 | value`, in any column. **Type 1 is the stadium**; every row has exactly one, and
  0x100 (stadium 0) is the row of every stadium without one. Type 2 looks like the competition (0x208 and 0x209 name
  ucl files, 0x20b uel, 0x20c usc, 0x20e acl).
- So st041 had no rows and got the default walk-out, `ent_009_st000_cmn_cam.fdc`. Packs correct that camera by
  replacing the shared file, and their tunnel by replacing `passage_01` to `_03`.

With `--game` the converter now gives those files names of the stadium's own and adds rows for its id (Stamford
Bridge: 24); all stock rows stay. The tunnel becomes `passage_stNNN` with the pack's own lights; the
`ent_007_stNNN_obj.fdc` that places it is st007's with the id changed. Everything goes to `@dt12_ps4.cpk` in the pack.
`--later-game <folder>` takes what packs expect from Football Life itself: for Stamford Bridge 55 tunnel textures and
10 animations (`.gani`; a person's body needs converting, see below). SubNorm, NrmUV_LR and Adjust_GGX materials become the closest one here;
for the glowing (Emissive) ones see below.

**The match hung before the tunnel, three times (2026-12-13): a Sidest bug, fixed** [V]. Read from the stuck game:
the thread FileReadProcess sat in the retry loop of guest 0x156ad80 with state 1, error 3 (file not found) for
`ent_007_st041p2_cmn_cam.fdc`. That loop never gives up and blocks every later file (player faces too), while the
match intro goes on. Archive tables are sorted by the whole path in upper case (`_` after letters) and searched
by halving; `cmp_add` in `runtime_sidest.c` sorted the added files byte by byte among themselves, so some could not
be found. A simulated search loses 11 of 93 added files in the first pack (its only lost scene is the tunnel's obj,
where the game stopped) and 9 of 75 in the second (the camera, where it stopped), and none in the fixed order. Test:
`test_sidest_stadium.c` (ent_st004_obj and ent_st004p2_cam). How to see it again: `PES_THREAD_DUMP=1`, set the event
`Local\pes-dump-<pid>`, read the object in r12 of FileReadProcess (path at +0x20, state +8, error +0xb).

Later games' scenes also differ from this game's, so they are converted (`scripts/fl_scene.py`); not what caused
the hang:

- A `.fdc` is a bundle: u32 count, rows of (offset, size, name offset), data, names. Entry 0 is the scene, the rest
  are the files it uses. This game keeps every animation inside. Football Life leaves `.gani` and `.ask` as 4-byte
  stubs and loads them separately. The converter fills them from
  this game's scenes or loose files, else from the later game.
- The scene: u32 count, rows of (offset, size, offset of the type string), tracks, types. Sizes (later games -> here):
  fade 64 or 56 -> 48, picture (type 1) 156 -> 164, 2: 92 -> 96, 3: 188, person (4) 364 -> 368, extra (5) 444, camera
  (6) 284 with other fields, 7: 324. Mappings come from the 804 scenes both games have: types 2 and 4 come out
  identical for 395 of 403 and 1332 of 1703 tracks, and the rest look like edits. Type 1 is the least certain
  (125 of 219); sizes 40 and 60 (fade), 172, 440 and 276 occur in other packs and are refused.
- Every `.gani` and `.ask` inside a stock scene is also a file of its own in the archive (3583 of 3583 and 40 of 40);
  `.canm` and `.seq` never are. The game reads the separate file, and hangs when it is missing [V: second hang,
  `dml_ent_aisle_cmn_idle_walk_turn_right_inside_05.gani`, error 3]. So animations only the later game has (10 for
  Stamford Bridge) are written to the pack as files too.
- `.seq` event files have the same layout but other event numbers, so this game's own file of that name is used, or
  that of the animation with the closest name (4 of 25 for Stamford Bridge).
- Models named `.fpk` in type 5 tracks are named `.xml` here.
- All 3360 stock scenes come back byte for byte from the reader and writer [V].

**First time the tunnel played (2026-12-13): three faults and a crash** [V: user's screenshot]. Causes, from the files:

- *Players bent over backwards, and the crash:* a body animation (`.gani`, motion at 0x90: u32 joints 15, pieces 27,
  flags, frames, ..., 15 joint offsets; a joint: hash, u8 piece count, 3 flags, pieces of u32 offset **from the piece's
  own entry**, u16 index, u8 kind, u8 bits) has its 27 pieces divided differently. Joints 3 and 5 (arms) have 4 pieces
  here and 3 in Football Life, which leaves out a rotation that never moves; joints 11 and 13 (legs) have 3 here and 4
  there, with an extra position (nearly always one that never moves). Rotation keys are 39 bits and an 8-bit time step.
  `animation_older` converts them: of the 1,082 body animations both games have in the two layouts, 625 come out as this
  game's own bytes (but for end padding); the others have re-exported motion. Stock ones stay as they are (2,534 of
  2,534). The game crashed at guest 0x27a8d80, the routine that reads the next animation key [V]; that the wrong layout
  sent it there is the likely cause [I].
- *Pitch on the tunnel floor, olive ceiling:* each of this game's 15 `ent_007` camera scenes has a settings track
  (type 1, right after the fade) and all but `st015_tube` name their tunnel's `light_config.xml` in it, with nearly all
  of its 20 switches off (outdoor scenes have them on). Football Life's tunnel cameras have no such track. The converter
  now adds the one of `ent_007_st007_cmn_cam`, pointed at the stadium's own tunnel. In the next match the tunnel loaded
  and the walk-out was fine [V: user].
- *GPU resets at the match menu* ("Device lost during submit", driver event 153): come and go, cause unknown. They strike
  before any file of the match's stadium is read. Most came right after London's preview picture `st003.dds`, but one
  came with that picture in the game's own format too, so its format is not the cause [V].

**Second time (2026-12-13): very dark, first shot without players, a wait before it** [V: user].

- *Dark:* this game has an entity `PesExposureSettings` per group (0 match, 1 cut scenes) in each tunnel with its own
  light. Later tunnels keep the same values in `TimeOfDaySettings` (`game...` and `demo...`), which the converter dropped
  because this game lacks the class, so the stadium's exposure probably stayed on (-9 at night, -12 by day; tunnels -8
  to -6) [I]. `fox2_older` now moves the values over. Units are the same: Football Life's own tunnels 02 and 03 still
  have this game's entity with equal numbers [V]. Its film curve (`acesFilm...`) has no counterpart here.
- *No players in the first shot:* later scenes mark people with group 10 (byte 290 of a type 4 track) and add a fade
  (type 0) and tracks of type 7 for it. In the scenes both games have, this game has no such group in 112 of 113 people,
  and 11 of 17 scenes with other tracks match once these are left out; none got worse. The converter now leaves them
  out. That the group hid the players is [I].
- *The wait:* loading, one file at a time [V: timed run, seconds from launch]. Stadium 84 to 87; shared match files to
  102; the tunnel's scenes at 108, then about 85 MB from `dt36_g4`, `dt32_g4` and `dt33_ps4` to 119; the tunnel's
  animations, lights, model and textures from 120, done by about 136. No retry and no stall. Not compared with a stock
  tunnel yet. The tunnel's size is 20.5 MB, st007's 53 MB.

The tunnel then looked right in a match [V: user, 2026-12-13].

**Bare ground before the boards, and staff without textures** (2026-12-13; fixed in the converter, both right in a match [V: user]):

- *Pitch shape (2026-12-13, later; replaces the choice by size below).* A stock pitch that fits best still overlaps or ends
  short: st042 at the Bernabeu lay over 252 m2 of side turf at exactly the same height, and st002 at Tottenham reached 2 m
  further and brought its technical area's lines, 41 m out. Both flickered [V: user, measured]. The converter now takes st015's
  pitch (material, pictures, the field's lines) and lays its grass on the pack's own triangles (`shape_pitch`,
  `fmdl_pitch`). All stock pitches except st014 and all 13 packs place the main grass pictures by one rule, u = 0.5 + 0.00715 x,
  v = 0.5 + 0.01267 z, in metres [V]; a few stock ones stray at the edges. Triangles are cut to 5 m sides. Checked on all 13
  packs: same area, lines unchanged. At Tottenham the pack's turf now lies 17 to 26 mm under the grass; Stamford Bridge's 5 mm
  does not flicker in a match. Seen in matches on Bernabeu and Tottenham: the user confirmed the pitches [V]. The mowing pattern is st015's;
  `pitch_grain` of some packs is laid out like this game's `pitch_grain_nomip`, so it may be usable [I].
- *Pitch.* Later pitches use a shader this game lacks, so the pitch comes from this game. st001's was always used; it
  reaches 54.7 m behind the goals and 36.2 m to one touchline, Stamford Bridge's 57.2 and 37.9 [V]. `pitch_donor` now
  picks the stock pitch that fits best (table `PITCHES`); here st015, the same size. Its grass pattern is st015's.
- *Staff, cameras, benches.* Later games' models take 149 textures from `bg/common/staff/...`, which lie in Football Life's
  `dt30_g4.cpk`. This game keeps that folder in `common.cpk`, without these files, and Sidest cannot add to it. (Since 2026-12-27 a stadium's
  own archive can carry shared files, see `stadiums-native.md`.)
  `own_textures` copies them (30 MB) to the stadium's own folder and points the models there. Stadium now 104.8 MB.
- Four textures of one prop (`demo/prop/mob_prop_kumade`, a rake) are in neither place.

**Which packs convert** (2026-12-13, the whole converter on the 14 Football Life 26 packs and Old Trafford [V]). All do; only
Stamford Bridge and Tottenham have been played (Tottenham "near perfect" [V: user, 2026-12-13]). Size after converting (limit set: 180 MB), own tunnel:

| Pack | MB | Textures cut to fit | Own tunnel |
|---|---|---|---|
| Stamford Bridge, Tottenham, Parc des Princes | 105, 142, 138 | no | yes |
| Molineux, Sanchez Pizjuan, Etihad, Aspmyra | 127, 127, 172, 173 | no | no |
| Wanda, San Siro, Giuseppe Meazza, Bernabeu | 178, 179, 179, 178 | 112 to 96, 111 to 88, 117 to 87, 96 to 72 MB | no |
| Signal Iduna Park, Anfield | 180, 180 | 148 to 94, 265 to 128 MB | no (older scene layouts) |
| Estadio Jose Alvalade, Old Trafford | 31, 118 | no | no; 45 and 159 textures of the stands are in no file |

What stopped ten of them at first:

- *Formats 12 and 14* are data: colour tables (33 x 33 x 33) of the later games' lighting, and a waving flag's movement. Left out.
- *Odd sizes* (529 x 264, 14314 x 512). All 4,253 textures of this game's stadiums have sides that are powers of 2; some exporters
  also store width x height bytes per mip instead of whole blocks. `even_sides` scales them to the nearest power of 2.
- *Same name, other picture* in the stadium and a shared folder (Tottenham's `Export48`): the shared folder gets a place of its own.
- *Pack first:* shared textures are read from the pack's own `common` folders, then from the later game, there also under
  the stadium's first id. Anfield's stands take 127 from its tunnel's folder.
- *Materials*, by equal inputs: `fox3DDC_GGX` to `Blin`, `GGX_SubNorm_LR` to `GGX`, `GGX_TexAnim_NC` to `GGX_NC` (flags do not
  wave), `pes3DFW_Glass2` to `Glass` (its mask is lost). The look of these is not checked [?].
- DXT3 becomes DXT5 with the same colours; a model of 0 bytes (Bernabeu) counts as missing.

**Which scenes convert:** of the 2,776 scenes in Football Life 26's stadium packs 2,625 convert and 151 are refused, all for
three older track sizes: type 5 with 440 bytes (119), type 0 with 40 (18) and type 0 with 60 (14) [V]. (Later that day
the first and the last were added; only the 18 are refused now.) They are in
Anfield, Giuseppe Meazza, San Siro, Signal Iduna Park, Wanda Metropolitano and the `common` folder. Converting does not
prove a scene plays: only Stamford Bridge's have been seen.

**Several packs with their own walk-out (2026-12-13).** Each converted pack carries a whole `table_ent.bin`. Sidest now
takes only the rows for the pack's stadium id from it and puts them into the game's table (or the one of a mod of
another kind), each behind the rows of the same scene with the same other conditions (`merge_scenes` in
`runtime_sidest.c`, test `test_walk_out_tables`). On the real files: Stamford Bridge or Tottenham alone gives the pack's
own file byte for byte, both together keep their 24 and 26 rows and all 3,035 stock rows in order [V]. From a pack's
Football Life `table_ent.bin` (other layout: 10 file names and 10 conditions per row, 71 scenes, 5,500 rows) only the aerial
rows are used; see "Aerial opening" below.

**Aerial opening (2026-12-13).** `ENT_001_CMN` opens on an aerial shot where a stadium has a row with
`ent_001_aerial_stNNN_cam_*` (camera), `_env_*` (light) and `ent_obj_stadiumbg_stNNN_*` (surroundings); here only st002
(4 rows: day, day rain, night, night rain) and st024 (dry night) do. These rows have conditions 0x1001 and 0x200: which
matches that excludes is not known.

Only aerial openings that a pack really has are carried over (user's decision, 2026-12-13). An attempt to build one for
Stamford Bridge from Chelsea's unused cameras and st024's surroundings played in a match, but with no outside to the stands
and Rio's streets around them; it was removed. st002's surroundings do not fit other stadiums either: their ground is 11 m
above the pitch, with Camp Nou's roof in the same package.

**How Football Life plays an aerial opening (2026-12-13, from its files, scripts and archives) [V].** Only what
`table_ent.bin` names is played. All of its archives hold one such table (`dt12_g4.cpk`) and `SiderAddons` holds 252 more;
none names `ent_001_aerial_st009_*` or has that shot for stadium 9. So Chelsea's four aerial cameras are unused leftovers,
and Stamford Bridge opens with the general cameras (`ent_001_view_st000_cam1`, `_cam2`), as does Tottenham.

A pack with a working aerial brings the whole set itself: a `table_ent.bin` (stadium 2's aerial rows given the pack's id),
the cameras and light under st002's names, `ent_obj_stadiumbg_st002_*`, and its own surroundings package.

| Pack | Table | Aerial scene files | Surroundings |
|---|---|---|---|
| Etihad | yes | 8 | `st004_bg`, `st007_bg`, 100 MB |
| Giuseppe Meazza | yes | 12 | `st004_bg`, 17 MB |
| Parc des Princes | yes | 9 | `st039_bg`, 28 MB |
| San Siro | yes | 180 | `st004_bg`, 14 MB |
| Santiago Bernabeu | yes | 8 | `st002_bg`, `st007_bg`, 144 MB |
| Wanda Metropolitano | yes | 7 | `st056_bg`, 62 MB |
| Emirates | yes | 5 | `st004_bg`, 66 MB |
| Anfield | no | 8 | `st002_bg`, `st004_bg`, `st007_bg`, 294 MB |
| Wembley | no | 1 (add-on) | `st002_bg`, 278 MB |
| Stamford Bridge, Tottenham, Signal Iduna, Molineux, others | no | 0 | none (Signal Iduna: `st051_bg`, 66 MB) |

**What the converter does with such a set (`own_aerial`, 2026-12-13).** It looks in the pack's table for `ENT_001_CMN` rows
with `ent_001_aerial_st002_*` for the pack's stadium, converts the cameras and `ent_obj_stadiumbg_st002_*` under the
stadium's own name, and adds a copy of each of st002's four rows for the stadium. The surroundings move to `stNNN_bg`.

- Later games' `StadiumModelArray` is version 1 (two more properties); here it is version 0 with an instance size of 0x1a0.
- Their scenes name 23 to 49 models that the packages lack; every stock package is complete, so invisible ones are added.
- Surroundings that exist nowhere are taken out of the scene: the game waits for them for ever. The game's own is used
  where the pack has none.
- Not carried over: the set's light (st002's own is used), the walk-out aerials `ENT_016` and (for packs with a table) `ENT_020`, result scenes, AddOn
  folders.
- Trial on ten packs [V]: Etihad, Bernabeu, Meazza, Paris, San Siro and Wanda get four rows each; Stamford Bridge, Tottenham,
  Anfield and Signal Iduna get none. Bernabeu: every file and model its rows name exists, and a drawing shows the whole
  stadium in its streets. Bernabeu's plays in a match (user, 2026-12-13); the others have not been seen [?].
- Paris names the shader `pes3DDF_Pitch2020` in its surroundings, which has no counterpart here; handled, see
  "Parc des Princes" below.
- Etihad's table says stadium 3, its files 9.

The outside of the stadium is in the surroundings package (checked in Etihad's and the Emirates'), not in the match model.
Stamford Bridge's match model has one-sided stands and no outer walls, in the original as in the converted pack.

## Glowing screens, windows and lamps (`fmdl_glow`, 2026-12-13)

Later games light a surface with a second picture: `fox3DDF_GGX_Emissive` and `fox3DDF_GGX_Emissive_UVScroll`
(`EmissiveMap_Tex_LIN`, `EmissiveIntensity`, and `UV0_Speed_U/V` to scroll). No stock stadium or tunnel here has either [V].
Bernabeu uses the scrolling one for its ribbon boards and the ring under its roof: passed through as it was, the boards
showed in red and black and the ring did not glow. Nothing reported it, because the name is well formed.

This game's own screens, windows and lamps are unlit: `fox_3dfw_constant_srgb` / `fox3DFW_ConstantSRGB`, one picture
`Base_Tex_SRGB`, parameters `SelfColor` and `SelfColorIntensity` (stock: 500 to 15,000). The converter turns the glowing
materials into it with the glowing picture and the pack's own brightness. Bernabeu's boards have 700; this game's LED
boards have 10,000 behind a dot mask that lets through 8.5% on average, so about 850.

- Lost: the scrolling (the ring moves at 0.15 in Football Life and stands still here), and the daylight on the surface.
- A scrolling material whose glow is another picture than its surface (moving car lamps) becomes a plain GGX surface.
- Also lit now: Bernabeu's neighbouring houses at night and the tunnel lamps (`ps014_light100`, 3,200) of Stamford Bridge,
  Tottenham and Paris, once those packs are converted again.
- The converter now names every material variant that no stock stadium or tunnel uses.

Seen in a match (user, 2026-12-13): Bernabeu's ribbon boards are right in some scenes, red in others, and flash red in
some. So the missing material was not the whole cause, or the new one brings its own fault; the rest is unknown [?]. Put
aside by the user. The roof ring was not commented on.

## Tunnels in an add-on folder (2026-12-13)

Bernabeu keeps its tunnel in `AddOn/Tunnel/Global/common/demo/...`. Football Life lays `AddOn/<name>/Global` over the pack
in every match (`modules/common/stadiums.lua`; names listed in `addon_config.ini`), so it is part of the stadium. Of the
14 packs only Bernabeu does this; the converter takes such a tunnel (`addon_tunnel`) and nothing else from the add-ons.

- The tunnel is put together from several: model `passage_st002`, pictures in `passage_jj002` and `zz`, lights under
  `passage_01`. All become `passage_stNNN`; names of another length need the string tables rewritten (`rename_folder`).
- Its lights are this game's own `passage_01` ones, unchanged [V].
- Tunnel 02, the one a stadium without rows gets, has no camera in the add-on: Football Life plays its own there, and the
  converter takes that (`tunnel_scenes`). Its `cmn_judge` and `cmn_referee` files are no referees but place other tunnels
  (`passage_st002`, `passage_st004`); they are left out, and this game's own referees stand there.
- The player scene needs 22 animations from Football Life (`--later-game`).

The tunnel works in a match (user, 2026-12-13) [V].

## Parc des Princes (st039, converted and installed 2026-12-13)

Keeps its own id. 138 MB in the match archive; tunnel, aerial opening (four rows) and the normal ad boards are its own, the
other board sets st001's. Conversion took over 3 minutes the first time (140 BC7 textures). Seen by the user in a match: right, apart from the frame rate below.

- `pes3DDF_Pitch2020`, the pitch in the surroundings as seen from the air: its `Base_Tex_SRGB` holds masks (purple), the
  grass is `Base_Tex_2_SRGB`. The converter shows that with `fox3DDF_Blin` (`fmdl_far_pitch`); no lines or mowing pattern.
- That picture, `turf_bsm_alp_rgba32`, is plain pink in 12 of the 13 packs' shared folder; the real one comes from
  `AddOn/Turf/Global`, which the converter now reads for shared pictures (`addon_shared`).
- This game's `common.cpk` has no `turf_*` pictures. Shared folders a surroundings model names are now copied to
  `stNNN_bg/sourceimages/common/` when the pack or the later game has all the pictures named there.
- Staff shirts: `fox3DDF_GGX_LayerSRGBBl` becomes `fox3DDF_Blin_LayerSRGBBl_LNM`, which has the same texture slots.
  Tottenham's have it unconverted.

**For the release:** it already bundles embeddable Python 3.14 (`scripts/make_release.py`), but not Pillow, which the
converter needs for BC7, BC5 and DXT3 textures and for making smaller mips.

### 3-5 fps in the aerial opening

The scene names 23 models the pack lacks (houses, trees, cars). A missing model crashes the game, so the
converter adds an invisible copy of the smallest model there is, here a floor of 7 meshes. The scene places
the 23 at about 1430 spots, and an invisible model costs its draws all the same:

| Aerial scene | Draws (meshes x places, counted from the files) |
| --- | ---: |
| Paris before | 10,132 |
| Paris now | 199 |
| The game's busiest own (st002) | 5,325 |
| Bernabeu | 3,774 |

`fox2_place_once` now empties the `locators` list of those `StadiumModelArray` entities, which is how the
game's own scenes store a model placed once. Real models keep all their places. The user saw it run
smoothly in a match afterwards.

The tunnel ran at about 25 fps instead of 30. Its scene is light (24 draws, 3,559 triangles, the same as
Tottenham's), so the tunnel model is not the reason; cause unknown [?].

## Same stadium in both games: Neu Sonne Arena (st046)

Neu Sonne Arena is id 46 (`st046`, code `ORIGINAL_46`) in this game and in Football Life 26, so it
shows what PES 2021 changed in one stadium [V, 2026-12-09]. Football Life's copy is in
`Data/dt19_x64.cpk` (this game's in `dt30_g4.cpk`). Football Life's Stadium.bin rows are 392 bytes
(name at +189, id u16 at +4), not 272.

| | This game | Football Life |
|---|---|---|
| `st046.cpk` | 182.7 MB, 372 files | 210.9 MB, 364 files (over the ~192 MiB block) |
| Same path in both | 335 | of which 74 byte-identical (`tv`, `standsFlag`, most `effect`, crowd textures) |
| Main model `#Win/st046.fpk` | 10.9 MB, 17 models (`back1` ... `right3`, `center1`, `front1_demo/_game`) | 36 MB, 47 models: each section split into base, `_detail` and `_probe`, plus `cover`, `outside`, `cnter1_snow` |
| Scene `#Win/st046.fpkd` | 31 KB: `StadiumModel_*` and transform entities | 93 KB: also `EMdl_*`, `StadiumModelArray..._ForSnow` and **Enlighten** (`EnlightenProbeSet`, `EnlightenSystemContainer`, `EnlightenStadiumModel`, `EnlightenOutput/*` data) |
| Light `light/#Win` | `light_st046_df/dr/nf/nr` (8 files, 9.9 MB) | `light_st046_af/ar` only (4 files, 6.4 MB) |
| Ad boards | `st046/ad/#Win` (12 files) | none inside; moved to `Asset/model/bg/common/ad` in `dt30_g4.cpk` |
| Textures | 305, FTEX 2.03 | 313; of the 229 changed ones, 221 went from 2.03 to 2.04 |
| Other | | per-condition `draw_parameter_*.xml`, `tv_condition.xml` under `common/bg/model/bg/...st046` |

FMDL is version 2.03 in both, so the model format itself did not change; what changed is how the
stadium is put together.

**Enlighten is not in this game.** The word does not occur in its executable (`eboot.bin`), while
`StadiumModelArray` does. A PES 2020/2021 stadium scene that uses Enlighten (Football Life's
st046, and the Anfield pack, `st004.fpkd`) asks for entity classes this engine does not have [V].
The PES 2019 London pack's scene has no Enlighten (only `StadiumModel_*`, `TransformEntity`), so
its crash (above) has another cause.

What this means for conversion: a PES 2021 stadium needs at least its scene rewritten without the
Enlighten entities, the `_detail`/`_probe` models folded or dropped, and four `df/dr/nf/nr`
lights, besides fitting the size budget. For a stadium this game already has (like st046), the
realistic route is this game's own model with Football Life's textures (same names for 288 of
them), which only needs FTEX 2.04 to load (it is seen in stock stadiums) [?, not yet tried].

## Converting with `scripts/fl_stadium.py`

`python3 -I scripts/fl_stadium.py <pack> Sidest/stadiums/<Name> --game D:/pes17/CUSA04957` (work in
progress). It copies the stadium folder, leaves out textures no model or scene names, rewrites every
texture into this game's storage, fills the parts this game needs from st001, then drops top mip
levels from the largest textures until the archive fits 180 MB. Anfield: 481 MB pack, 179.8 MB out.

Texture rules learned on the way, each a crash or a corrupt texture before it was handled [V]:

| Rule | This game | Football Life (FTEX 2.04) |
|---|---|---|
| Mip table | faces x mips entries, read as `face * mips + level` (FUN_02c21bb0, guest 0x1c21bb0); cube maps (type bit 2 at 0x1C) have 6 faces | same; 12 cube maps in Anfield (`reflection_*`, `*_cbm*`). Rebuilding only the first face's entries crashed the loader copying from garbage offsets |
| Chunks | every mip in 16 KiB chunks; the u16 size field is trusted | 64 KiB chunks with size field 0 (84 Anfield textures) |
| Raw chunks | offset top bit set; the inflate (FUN_02c253d0, guest 0x1c253d0) has no raw fallback | small raw chunks without the bit (stored == size) |
| Formats | 0 RGBA8, 2 DXT1, 4 DXT5 in stadiums | also 11 (BC7): `pitch_grain_alp` crashed the match load in a row copy (guest 0x1a8ec40, 2048-byte rows). Converted to DXT5 (Pillow decodes BC7) |

Parts filled from the game's st001 (`st001` replaced by the tag, same length):

- Light: this game loads `light_stNNN_df/dr/nf/nr`; Football Life has `af/ar`, which name colour
  tables (`common/lut/*`) this game does not have.
- Ad boards: six sets (`acl, cl, el, normal, olc, sc`) in `stNNN/ad/#Win`; Football Life keeps
  them in `Asset/model/bg/common/ad`.
- The textures those files name (`stNNNxx_filterlut`, `reflection_xx`).

## The event 0x572 crash

Converted Anfield (with the fills above) and PES 2019 London both stop here [V].
Call chain from the crashing thread's stack (minidump, 2026-12-09): match flow FUN_033268d0
(guest 0x23268d0) -> FUN_032c4e70 -> FUN_032bf1e0 -> FUN_037d2b20. FUN_032bf1e0 checks that the
channel manager (`DAT_05b65470`) and its slot `+0x160` exist, then passes the slot object's `+8`
field without checking it; that field is empty.

The stadium's TV/condition setup (FUN_032d8580, case 6 -> FUN_032d75a0) loads, through the game's
file system (so files inside `.fpk` packages count): `model/bg/tv/<name>...`,
`model/bg/draw_parameter/<name>/draw_parameter<cond>`, `<dir>tv_condition.xml`, and
`/Assets/pes16/model/bg/<st>/.../<template>.json`; on failure it stores 0 (`node+0x190`). Old-tree
notes tie the empty listener to that failure. (Corrected 2026-12-24: the game's `common.cpk` does hold them, for 34 stadiums.) No stock stadium archive holds a `tv_condition.xml` or
`draw_parameter` file, so stock stadiums take another branch; which input sends a converted
stadium down the failing one is not known yet [?]. Ruled out: lights, ad boards, textures, size.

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

Next (user, 2026-12-13): the Allianz Arena and Signal Iduna Park the way Anfield was done. Signal Iduna Park converts
with its own tunnel and aerial opening and needs a match. The Allianz Arena's stadium converts; its tunnel and
aerial opening (rows for stadium 11 in Football Life's own table) are to be added.

Also open for Football Life packs:

- Tottenham: the flickering beside the goal and by the boards came from the replaced pitch, see "Pitch shape". A seated person by the boards is plain red and black;
  whether that is the right texture is not checked.
- Walk-out cameras (`_st000_`), tunnels and aerial openings are taken from a pack; its view, half-time and result scenes are
  not.
- Of the converted aerial openings Santiago Bernabeu's (st021) and Anfield's (st004) have been seen in the game.
- Loading up to the tunnel takes about 50 s, one file at a time; a stock tunnel has not been timed to compare.
- GPU resets at the match menu: cause unknown.
- Automatic conversion ("Conversion at game start"): the remaining packs tried in matches; more than 12 extra stadiums
  (the game keeps 40 stadiums, 28 of them its own).
- A pack's own stadium light (`af/ar`) and mowing pattern are not carried over; textures in format 12 are not handled.
- The size limit of about 192 MiB.
- Permanent id for London.

Older questions:

- Retexture test: this game's st046 with Football Life's st046 textures (same names) via Sidest.
- Does the scene loader skip unknown entity classes (Enlighten) or fail? Decides whether a PES
  2021 scene must be rewritten or only trimmed.

- Does any PES 2017 PS4 or PES 2018 Fox pack load? (The cleanest test of the loader.)
- The London main-model test above.
- Which load fails before the event 0x572 crash: needs the guest's file loads (FUN_02cee670) or
  its error prints (FUN_02c24cb0) logged, or a content bisect against st001.
- Where the 192 MiB block is set, if the budget is raised.
- `StadiumEditParam.bin`, `Stadium3.bin` and `StadiumOrder3.bin` use (which menus).
