# Loading PES 2021 / Football Life stadiums directly (2026-12-24)

Goal (user, 2026-12-24): these stadiums load without a conversion step, pitch included, everything but Enlighten.
Four read-only Sonnet agents researched it; the orchestrator compared Camp Nou and re-checked their main claims.
**[V]** = re-checked with separate code or read from the bytes; **[A]** = an agent's finding, not re-checked; **[I]** = inferred.
Seen in a match so far: the lights only. Built since: a later game's stadium archive is translated by the loader itself
(next section).

## The mod folder is all there is (user decision, 2026-12-27; checked offline, not yet seen in a match)

Players do not have Football Life. The loader no longer looks for it: a stadium's own folder is the only source, whether
its files lie loose, as packs come, or in `stNNN.cpk`. `PES_LATER_GAME`, folders that only hold a picture and the converted copies of
stadiums are gone from the loader; `sidest_stadiums.py --convert-stadiums` still converts, to compare.

- **Allianz Arena as a complete pack** (1,104 files, 418 MB, made from an installation) gives what the version confirmed in a match gave:
  367 loose files and 656 of the archive, all the same [V]. Its day opening is in the pack: `ent_001_aerial_st011_cam_df`,
  `ent_obj_stadiumbg_st011_df` and `light_config_df`. Without an `_env_df` of its own it gets this game's st002 light.
- **Names every stadium shares.** Real packs replace `passage_01` to `03`, `ent_*_st000_*` and st002's aerial opening, since Football Life's tools
  use a pack for its stadium only. Here they get the stadium's own names (`try_shared_tunnel`, `try_shared_around`, the end of
  `demo_all`). A tunnel's inner folders keep the length of their name (`passage_02` is `passage037`, `tunnel` is `tun037`). An aerial opening is
  taken only if the pack's `table_ent.bin` plays it for a stadium, or without a table if the scene of the people on the pitch shows it.
- **What a pack leaves to its game:** pictures of staff and cameras are this game's, the same name without the year or the closest
  (`closest_picture`); motions are the closest name and number (`demo_motion`); walk-out cameras and players this game's for that
  tunnel. The look of these is a guess until seen in a match.
- **13 packs of Football Life translate offline [V]**, at most 1.1 s each, 11 of them with their own tunnel. Faults this found: Anfield crashed the
  loader (a scene with nameless entries, `map_at`), Wanda has models without their last bytes (`fm_whole`).
- **`AddOn` is used** (2026-12-27, not seen in a match yet): see "The AddOn folder" below.

## Translated by the loader (`src/sidest_later.h`, built 2026-12-25, Camp Nou confirmed in a match)

**Use:** put the later game's own archive in a mod folder, unchanged: `Sidest/stadiums/<name>/Asset/model/bg/stNNN.cpk`.
Nothing is converted or written beside it. The game's own stNNN stays; the new one gets a free id, from a list that starts with 37, 33 and 10 (the
converter counts up from 1) and remembered in `Sidest/_maps/stadium-ids.txt`. An archive made for this game is still a plain replacement.

- **When:** on the game's first read of the archive, 0.8 s for Camp Nou (files already in the disk cache) [V]. Its size must be
  known before, so the game is told the original's size plus 80 MB (Camp Nou: 278.8 MB told, 201 MB used); more than that is refused.
- **Textures** are read from the original file as the game asks. Packages (86 MB for Camp Nou) stay in memory, for one stadium at a time.
- **What it does:** the converter's steps, ported to C: ids, scenes, models, shader names, crowd, own lights, shared pictures, settings.
  Compared with the converter's Camp Nou (`Camp Nou own textures`) file by file [V]: 563 of 571 shared files the same (pictures by content).
  The others: pitch and colour tables (new, below) and two staff packages, where the converter renames only the first scene and
  leaves an old checksum in the rest; the loader is right there.
- **Colour tables:** `lut_s_{day,cloudy,night}_game` (33 x 33 x 33, scene brightness to screen) become this game's 16 x 16 x 16 tables. The
  table's own grey line is taken as its tone curve and removed, so what stays is the colour change [I: that `lut_s` is the one
  for normal screens].
- **Pitch:** st015's grass in the stadium's shape, with the later game's pictures: lines A to R, wear G to G, field B to B; mowing at 0.4
  of the contrast around 113.6 and 131, green turned round. Wear outside the field is scaled by 0.65. The numbers come from six stadiums
  both games have, mostly from Camp Nou [I]. Lost: `pitch_detail`, the slope table, withering.
- **Shared pictures** come from the pack, else from this game (above).
- **When it fails** (damaged archive, too large): the reason is logged and this game's st001 is served under the id, since a
  match in a stadium without files crashes. 217 damaged runs with address and undefined-behaviour checks: no bad access.
- **Not ported yet:** community textures with one mip.
- **Odd-sized pictures** are taken as they are. Tools that count width x height instead of whole 4 x 4 blocks write a short size table; that is
  mended when read (`src/sidest_ftex.h`). 100 of 1,014 such pictures on disk needed it, all could be mended [V].

## Scenes, tunnel, surroundings and collision (`src/sidest_later_scenes.h`, built 2026-12-25, Camp Nou confirmed in a match)

Football Life keeps these outside the stadium's archive: scenes, tunnel and surroundings in `dt12_g4.cpk`, the shape of the stands
(`hit_stand.geom`) and the menu picture in `dt15_x64.cpk`. For a stadium used as its original archive the loader adds them to this
game's `dt12_ps4.cpk` and `dt15_ps4.cpk` under the new id. What a pack does not bring plays as this game's default.

- **When:** as the game starts, since an archive lists every file's size: 0.2 s for Camp Nou, 46 MB stay in memory (peak 171) [V].
  Pictures (494) are read from the original file as they are asked for.
- **Camp Nou:** 32 scenes and the tunnel's 4, 26 animations this game lacks, `passage_st002`, `st002_bg`. All 36 scenes and 26
  animations are byte for byte what `fl_scene.py` makes [V]; the packages too, but for the converter's stale checksums (above).
- **Which scene plays:** this game's own rows for the same stadium number are copied for the new id (77 for the walk-out, 136 goals, 11
  results, 1 half time, 6 mode), and a scene of the later game takes the place of the same-named one. A stadium this game
  does not have (st005, st055) gets the default rows it has a scene for, and st002's aerial rows when it has surroundings. Football Life's
  rows are not used as they are: they test conditions this game does not have (types 30, 31 and 67).
- **Other names there:** `ent_007_passage0N_*` is `ent_007_stNNN_*` with `ent_obj_passage_stNNN`; `goal_ins_stNNN_home_A/B3/B4` is `goal_stNNN_home_g4`
  (also `away`, `tv`); `end_audience_st000_away` is `end_audience_stNNN_ha_away`.
- **Light:** aerial scenes keep this game's `st002_bg` light (Camp Nou's `df`, `dr` and `nr` light models are the same files in both games).
  The tunnel has Football Life's light; what its cameras show comes from this game's st007.
- **Surroundings** of Camp Nou are the same 62 models in both games; 56 of Football Life's pictures are twice as large, 8 are smaller.
- **Not carried, no such moment here:** substitutions from the away stand, testimonial, the result in the tunnel, the
  opening in snow. Champions League and Europa League arches stay this game's; the tunnel has no banner for them.
- **Left out one by one, with a log line:** scenes with people or banners this game lacks (`mob_supporter_*`, `doh_press*`,
  `banner_euro_hostcity_*`), and tunnels with a scene missing (st014, st063).
- **Checks [V]:** all stadium numbers of Football Life translated without a crash, at most 0.3 s each; 150 damaged scenes with address and
  undefined-behaviour checks: 56 translated, 94 refused, no bad access.

### Which id: up to 50 (2026-12-25)

As st061 the stadium itself was right in a match, but the opening was not the aerial one and the tunnel was the default one [V: user].
Its rows stood beside those of st021 and st039, whose aerials play, in the same form, and all files were served [V]. The
difference left was the id: every stadium whose own scenes were seen has 47 or less, and the program's list
of `demoarea_stNNN` files (guest 0x3939170) ends at st050 [V]. As st037 both play [V: user, 2026-12-25], so ids
above 50 do not get their own scenes; the code that compares a row's stadium was not found, and one stock `ent` row is for st051. Ids up to 50 without any stock file or row: 3, 9, 10, 21, 33,
37, 41, 47. With only a few files and no rows: 5, 8, 25, 26, 32. The loader and the converter take those first.

`Sidest/stadium-scenes.log` lists the stadium archives and scene files of mods that the game opened since it started. A scene that is
missing there while its stadium is listed was not chosen.

### The end of a scene, and polished metal in a tunnel (2026-12-25)

- **The opening stopped in a scene until it was skipped [V: user].** `ent_011_st002_cmn_cam_ha` has no track of type 0 in Football Life
  (63 of its 76 `ent_011` camera scenes have none); all 57 here do, with the end (360) in it [V]. Here only `ent_014` and `ent_020`
  lack one. The loader adds this game's tracks of type 0 and 1 from its own scene of that name, else from another of the same
  part (`scene_end`). With it the opening runs on to kickoff [V: user, 2026-12-25].
- **Camp Nou's handrail was bright red in the tunnel [V: user].** Its pictures (grey), its reflection probe (`RP_HandRail`, warm grey), the
  reflection picture (black) and the lamps (white and blue) are not red, and `material_params.fmtt` has the same preset 2 in both games
  [V]. It is `fox3DDF_GGX` with metal preset 2; this game's GGX surfaces never have a metal preset (1 to 4), its metals are `Blin` with
  preset 4 [V]. In tunnels the loader gives such a surface preset 26, the usual one with GGX (`fm_metal`); its metalness picture
  still makes it metal, and the handrail looks right in a match [V: user, 2026-12-25]. Why the shader turns red is not known [?]. Football Life's stadiums have 135 such surfaces; since the Allianz Arena they are treated too.
- `.rpd`: 32-byte rows {name hash, size, 5, -12.0, offset}, then six sizes of a cube as R11G11B10 floats, in version 1 [V]. Football Life has
  both versions: Camp Nou's tunnel is version 1, st007, st011, st014 and st022 version 3, which this game refuses: tunnels with it work, without reflections (below).

### Allianz Arena (2026-12-25, confirmed in a match 2026-12-27)

This was built as a folder that only adds to a stadium of an installed Football Life; that way is gone (top of this file).

Football Life's `SiderAddons/content/stadiums/common/<name>` holds little more than a menu picture; the stadium is in the game's own
archives. Dropped in unchanged, such a folder is now used without conversion (`later_extra`): its number comes from Football Life's
`map_*.txt` lists (`127, 011, Allianz Arena, common\Allianz Arena`), else from the picture's name, and `asset/model/bg/stNNN.cpk` is read
from inside `Data/dt30*` or `dt19*`, by its place in there. Without Football Life or PES 2021 it is "not used". The launcher no longer
converts these folders. A folder with a stadium model in any other form never goes this way.

Allianz Arena (st011 there, st033 here), built outside the game [V]: 656 files, 200 MB, no `st011` left in names or packages; 28 scenes,
all scenes its rows name exist; camera scenes end at 300 to 600 as this game's st011. Three things st002 did not show:

- **Rows:** this game has its own rows for 11, without an aerial opening. The aerial rows of st002 are now copied for such a stadium too,
  only where the later game has its surroundings (Allianz: night) and only if no camera of st002 is left in the row: `ent_016_wait` has
  one only for st002, which would fly Camp Nou's path. The default plays there.
- **Referees in the tunnel** are `ent_007_stNNN_cmn_referee` in Football Life and `_judge` here; both names are taken.
- **Probes:** its tunnel has a version 3 `.rpd` with eight probes; those of Stamford Bridge, Tottenham and Paris have one and work.

Left out: two scenes with flag bearers whose skeletons this game lacks.

**First match (user, 2026-12-25, at night):** it loads; tunnel black but for its lamps, night too bright, some surfaces red, the outside
in the aerial without colour on the roof, aerial camera "a bit far off". Causes and fixes (built, not seen in a match yet):

- **Black tunnel [V]:** its exposure (-8.0 to -7.2) is in `TimeOfDaySettings`, which this game lacks. The converter made this game's two
  `PesExposureSettings` from it, the loader only dropped the class, so the stadium's darker one stayed on. `scene_older` makes them now, with
  the converter's values. Camp Nou's tunnel has `PesExposureSettings` itself.
- **Night too bright [V, own estimate]:** Allianz's lamps give 2,557 on the pitch there, Camp Nou's 852; times 9.4 that was 24,032 against
  this game's 8,000. A pack above 853 is now scaled to the same 8,018 (`lamp_scale`, `LIGHT_FULL`). Camp Nou's files stay the same, byte for byte.
- **Red surfaces [V]:** `fm_metal` now also covers stadium and surroundings (iron001, 002, 005, `pr_box02`), and the presets 48 (empty
  in both games) and 256 (behind the last row; the roof frame). Football Life also fills rows 65 to 70, 200 to 204 and 250 of
  `material_params.fmtt` that are empty here (1, 0, 0, 0, 0, 0, 0, 0); Allianz's roof cover uses 66. The loader adds those rows
  (`presets_filled`), never one this game has; none of this game's 17,600 stadium materials uses an empty row, save one with 48.
- **Colourless roof [I]:** the aerial was lit by Camp Nou's lamps at Camp Nou's exposure (-9.4 to -8.2). The roof's own glow is about a
  seventh of the walls', and Football Life shows it at -7.5 to -7.0. `try_lights` takes the later game's aerial light (`st011_bg/light_config_nf_main01`)
  with its exposure, unscaled: the aerial light of Camp Nou is the same in both games [V]. The 317 brightest of its 610 lamps. A
  stadium whose aerial light this game has itself (Camp Nou) keeps it.
- **Aerial camera:** the first camera of all six openings is the later game's, byte for byte [V]. Football Life flies 420 to 1,180 m
  from the pitch here, 190 to 520 m at Camp Nou. The second cameras lost their path, see the fifth match.
- **The light's path in a scene [V]:** a picture track (type 1) starts with a 2-byte number there, 4 bytes here; both translators took it for
  part of the path, so a light named in a scene was never found. Fixed in both.
- **Second and third match (user, 2026-12-25):** pitch light and red surfaces fixed. The aerial's sky black, the tunnel's models all pure
  black with only the glowing pictures right, the top of the roof white. A clock from `TimeOfDaySettings` and brighter tunnel lamps
  did not help and are out again. Built after the third match:
  - **Tunnel [V: differences, I: cause]:** none of this game's tunnels has `TppSky`, `TppAtmosphere` or `TimeController`; Allianz's has a sky
    switched on with an almost empty `.atsh`. The class name `TimeSpan` is nowhere in this game, and its `GlobalLightArray` names no lamp.
    `light_older` takes these out. Stamford Bridge's tunnel works with a sky that is switched off. Which of them blackens is not known [?].
  - **Sky [V: differences, I: cause]:** all five skies here have bit 31 of `localFlags` and a `skyColorSunScale` of 2.5 to 100; Allianz's has
    neither (0x0c3f, 0.07). `sky_here` takes the values, `.atsh`, `.pcsp` and clock of this game's st002 light of the same kind, its sun
    fitted to the later exposure. Fog is not taken over.
  - **`.rpd` version 3 [V]:** this game refuses every version but 1 (guest 0x1b491e0, 0x1b4a360), so such captures were never used, also in
    the converted tunnels that work. Same rows, BC6H instead of R11G11B10, a face with all its sizes together. `probes_older`
    (`src/sidest_probes.h`) rewrites them, at most 256 wide as here (Allianz's largest has 512). A set must name no missing probe.
- **Fourth match (user, 2026-12-25):** the sky is right. The tunnel's models are lit, but the picture is two flat shades of grey; the roof
  top is still white. Built after it, not seen yet:
  - **Colour table [V: missing, I: cause]:** the tunnel's `textureLUT` is in the folder of another tunnel, `passage_st011n`, which was not
    brought along. `light_pictures` brings every picture a light names that is neither here nor in the pack.
  - **Glass [V: differences, I: cause]:** the roof is `pes3DFW_Glass3`, which reflects the scene's captures. It becomes
    `fox3DFW_Glass_CommonRef_LNM`, which reflects one picture named by a `GrReflectionSetting`; the captures do nothing for it. All five
    aerials here have that setting; Football Life's st007, st011 and st022 have none. `glass_picture` makes the picture of the scene's own
    capture (the roof's, else the first in use) and adds the setting.
  - **Its picture [V]:** a cube of DXT1, sides in the order of a capture. Compared with the captures of the same scene,
    `st002_h_nf.ftex` has a quarter of their light, their probes a strength of 0.5: picture = capture x strength / 2 [I: that glass needs
    the same].
  - **Red roof:** the later game has no red picture for this part in either version: `main001_ems` (shell) is red, `main002_ems` (roof,
    national matches only) white. Its capture is a dark evening.
- **Fifth match (user, 2026-12-25):** the tunnel is right. The way onto the pitch is shut by its cover, the shell is dull, half the roof
  a flat light grey, no sunset, the camera far away. Built after it, not seen in a match yet:
  - **Shut entrance [V]:** `demoGroup` 6 of a stadium model means "not in scenes" there (`C3_probe_NOTDEMO`, the cover over the stairs). This
    game has `kind` 14 (play only) and 15 (scenes only) for it, on the tunnel covers of st024, st035, st044 and others. Such a model
    gets kind 14 (`scene_older`, `fox2_older`): 7 in Allianz's files, none in Camp Nou's.
  - **Dull shell [V, from the later shaders]:** `fox3DFW_ConstantSRGB` decodes the picture before it shows it, the later glow does not: a
    value of 99 gave 0.12 instead of 0.39. Glowing materials are now `fox3DFW_Constant` with `Mask_Tex_LIN`. Camp Nou has none.
  - **Grey roof [I, from the later shaders]:** `CommonRef` multiplies its reflection by the lamps. What lies around a stadium now gets
    `pes3DFW_GlassColor[_NrmUV]_LNM`, as in this game's own aerials (`fm_glass`): a cube of the roof's capture for the material, times 4096
    and the exposure, and a white copy of its picture with the same transparency. The stadium itself and the tunnel keep `CommonRef`.
  - **Second cameras [V]:** cameras 110, 210 ... 510 (from 14 s on) have no path but name shot 10 (u16 at byte 8), which this game cannot;
    they had none here. They get that shot's path (`camera_paths`, also in `fl_scene.py`).
  - **Far view [V]:** the game picks one of the six openings. The fourth look's picture fits `cam0001` (shot 100) or `cam0003` (shot 300), the
    two farthest; the user's pictures of Football Life are `cam0000` and `cam0002`. All six are Football Life's own.
  - **Sunset [V: numbers, I: result]:** its aerial sets 16:25 on 20 December in Munich in `TimeOfDaySettings`. `sky_here` took this game's July
    evening. It now keeps the later day, place, clock, clouds and sun strength, and this game's switches, `.atsh` and `.pcsp`. The strengths have
    one scale: Football Life still ships this game's st002 and st024 skies with the same numbers. All of the later sky had been
    black in the third match; if this one is too, the switches are not the cause.
- **Around the stadium (user, 2026-12-25):** all six openings stay. No trees, cars or lamps in the aerial, ground blurred. Not seen in a match yet:
  - **Missing copies [V]:** later games keep the places of a model's copies as matrices in `StadiumModelArray.transforms` (type 18, world
    matrices, rows, place last), a word this program does not have. Here each copy is a `Locator` with a `TransformEntity`, named in `locators`
    and in the DataSet's `dataList`. `scene_copies` writes them; the array's own place counts as one more copy in both games. Allianz has
    3,342 in 57 models; all come out within 0.000001. Loader only, not in the converter.
  - **Limit [V: format]:** a list holds 4,093 things here; the rest is left out with a line in the log. This game's own scenes have up to 2,395 copies in a
    package and 533 in a model. The things of a package are
    built in a block of 6 MB with it; the Allianz's 6,799 did not fit and crashed the game (2026-12-27). The block now follows the largest
    scene (P-007), up to 24 MB. Speed in a match is not measured.
  - **Traffic does not move [V]:** the only moving thing in the later aerial is `cm011_bg_uvsc001`, one strip over all roads
    (`fox3DDF_GGX_Emissive_UVScroll`, `UV0_Speed_U` 0.02, 1.8 % of the picture visible). No material here slides a picture except the wet pitch's.
    It stands still, lamps dark. Moving it needs native code each frame; not tried.
  - **Ground [V: data, not the look]:** same material, mapping and 4096 pictures as Football Life, all sizes, streaming off in `gr_init_ps4.lua`. It has
    2.4 pixels a metre up to 840 m and 0.5 beyond there too. No loss found in the loader; judge again with the copies on it.
  - Header field 0x12 of a texture (0x111 there, 0x11 here) is how it repeats at its edges, not a size.
- **Opening by day (user, 2026-12-25: "there should be aerial for day matches too"; right). Not seen in a match yet:**
  - Football Life's scene archive has the Allianz only at night (`_nf`). Its day set is in what its fans bring, for Bayern's home games:
    `SiderAddons/content/fans-server/Choreo/Germany/Bayern Munich/{League,UEFA_1,UEFA_2}` [V]: `st011_bg/light_config_df`, and an opening
    under st002's names (`ent_001_aerial_st002_cam_df`, `_env_df`, `ent_obj_stadiumbg_st002_df`) that shows st011's surroundings with six cameras.
  - `try_day` finds such a folder by the light its scene names and adds it as the stadium's own day files; the row for day and dry (conditions
    0x1200, 0x1300) then comes from st002's as at night. A folder with another package of surroundings, or whose scene shows
    another stadium's, is not taken. Only where the archive has no day opening: Camp Nou is unchanged byte for byte.
  - The light is in this game's form (clock 15:27, Munich, exposure -14); `sky_here` keeps its clock, place and sun strength.
  - Not there, so not added: rain by day, the opening `ENT_020` and the end of the match by day. Not used: the fans' night opening.
  - Open: the end of a night match (`result_001`) shows the surroundings under st002's lamps; `try_lights` reads only `ent`.
- **Seventh match (user, 2026-12-27):** the day match runs and the tunnel is right. Aerial too close, one tunnel angle, entrance still shut in the walk-out:
  - **Day cameras [V: data; not judged in a match]:** all shots of the fans' `_cam_df` have the same path, 115 m from the centre circle, to show what the
    stands hold up. `try_day` now takes the later game's own `_cam_nf` where there is one. Football Life flies the same way by day and by
    night: st002's four paths are equal byte for byte. Two pictures of the new opening were almost black; fade or light, not known.
  - **Tunnel [V]:** `ent_007_st011_cmn_cam` has five shots (0, 100 ... 400), this game's st007 four. One plays in a match; two different ones were seen.
  - **Entrance:** a first try (switch 12 of the picture track) did not open it alone; see the ninth match.
- **Eighth match (user, 2026-12-27):** by day all is black around the stadium, the entrance is still shut, the tunnel perhaps a bit dim. Fixed in the
  files, not seen in a match yet:
  - **Black day [V: data]:** the fans' `light_config_df` has no `DirectionalLight`, only the atmosphere's 150,000 lux and exposure -14. None of the 32
    lights of this game's scenes read is like that; its one day opening has a sun of 80 lux and -9.4 to -8.2, and Football Life's st002 is the same byte for
    byte. `try_day` now names that light (`st002_bg/light_config_df`, in this game's own archive) and leaves the fans' out.
  - **Shut entrance:** the blue panel on the stairs is a board, `ad_normal_game` (kind 14) and `ad_normal_demo` (15) in `ad_st011_normal`. The game shows
    and hides by kind and direction per package (0x1d3ad30, slot 0x58 of the package's class, commands 0x79 and 0x8d; the models' bits are set in
    0x1d33cd0) [V]. Who sends it was not found. None of the 156 models in this game's board packages has kind 14 or 15; all its switching models are in the
    stadium's own package, st049's in the centre as here [V]. That boards are never switched is inferred [I]. `lids_home` moves such boards to
    the stadium's own package, as a scene of their own (`<id>_lids.fox2`; staff packages have several scenes too).
    Cost: the panel then shows in every competition; in Football Life only with the league's boards.
  - **Tunnel [V]:** its 37 lamps and its exposure (-8.0 to -7.2) are Football Life's own values. Football Life's bounce light (Enlighten) is not here, which may
    make it a little darker [I].
- **Ninth match (user, 2026-12-27):** the day aerial is lit; the shell looks the same as at night, a slight red with a see-through top; the
  entrance is still shut; by day the pitch is far too dark. All three fixed in the loader, not seen in the game yet; Camp Nou's files are the same
  to the byte.
  - **Shell at night [E]:** our glow used `fox3DFW_Constant` on meshes flagged as solid (0x20, 0x0). All but one of the some 300 meshes here with that
    material have flag 0x10, the pass for see-through things (mostly 0x410), so ours never glowed. `fm_see_through` sets 0x410.
  - **Shell by day [E]:** Football Life has one shell for day and night, a dark surface (mean 33 of 255) with a red glow of 5000 that the day's exposure
    drowns, and **no white one for a day**. The other model, `main02`, glows white and is for national matches at night. White is the user's wish and how the
    real stadium looks: `day_white` lifts the shell's own picture to white with its pattern, `fm_day` gives the roof's panes the same surface and takes
    other lamps down to 1/24. The day has its own packages, `st033_dy_main01` and `st033_dy_all`, which only `ent_obj_stadiumbg_st033_df.fdc` shows. A shell is
    recognised as a surface that glows with a picture of its own in a model that also has glass.
  - **Entrance [I]:** both halves were needed: the covers in the stadium's own package (`lids_home`) and switch 12 of the picture track, which all seven
    stadiums here with models for play only have on in their common walk-out. It is set only for a stadium with such models (`has_lids`).
  - **Dark pitch by day [E, the effect I]:** the sun of 20 December, 14:00, stands at about 14 degrees, so the stands shade the whole pitch. Our light took over that sun
    but kept st001's exposure, made for 64 degrees, which opens no further than -11. Football Life goes to -7 there, as do this game's st002 and
    st049. Below 20 degrees the later game's limit is taken now, no further than -7 (`open_up`). A time of day without exposure of its own uses
    the scene's common settings, those no time span names.
- **Tenth match (user, 2026-12-27):** white day and red night confirmed in kind; day still too dark, the red too bright and pink, the cover still shut.
  - **Cover:** both earlier tries (boards in the stadium's package, switch 12) did nothing and are out. The game shows by kind through the package's
    slot 0x58 (first mask kind, second direction; commands 0x79, 0x8d, 0x90, 0xa0 in 0x1d0de10), group by group (0x1950ff0 hides, 0x1951210 shows), and only
    when a model's state changes; each starts as hidden in the game's own list [V]. Our covers have the same groups as st049's. Who sends the command
    for kinds 14 and 15 was still not found. The user's walk-out picture has both the raised panel and the flat one, so the open one always showed. The later game marks the closed ones hidden
    from the start (flag bit 0 clear, all this game's models read have 7). `covers_open`: where such a cover exists, everything hidden from the start loses its surface (also the
    sheet of rain over the hole), and what shows only in scenes always shows. Cost: the stairs are open during play too. Camp Nou has none.
  - **Pink:** the surroundings are shown at -7.5 to -7, so a glow of 5000 is 39 times white; Football Life's tone curve keeps that red, here it clips to pink. `GLOW_MOST` 160
    puts the picture's full colour just past white (1.25). It holds for every glow `fm_glow` makes: the shell, its logos and one street lamp here.
  - **Day:** with a low sun, least, first and compensating exposure are 0.66 higher, the step Football Life gives Camp Nou's day (about 1.6 times brighter; up to 2.5
    if the game applies both [I]). `SHADE_STEP` is the one number to change.
  - **Confirmed by the user the same day:** the walk-out is open, the night is red, the day is light enough. The drag-and-drop test of Allianz Arena is passed.
- **Rain at night** kept this game's lamps: the pack uses four addresses twice, and one lamp was taken for an exposure. Such lamps are skipped now, as the converter does.

## Camp Nou (st002) in both games [V]

| | This game | Football Life 26 |
|---|---|---|
| Archive | 147,983,792 bytes, 384 files | 194,898,832 bytes (185.9 MiB, fits the block), 366 files; 319 paths shared, 67 files identical |
| Building | 14 models, 214,288 triangles | 34 models (base, `_detail`, `_probe`), 215,605 triangles; same sections, close to the same bounds |
| Main package | 12.5 MB, all models | 48.3 MB: models 12.5 MB, the rest Enlighten (`sse` 32.5 MB, `rnt`, `puv`, `pat`, `vis`, `caw`) |
| Lights | `df/dr/nf/nr` | `af` (9 times of day) and `ar` (2) |
| Light probes | about 100 `TppLightProbe` a scene, with a file | none (Enlighten does it) |
| Textures | 318, FTEX 2.03 | 314 (221 are 2.04); of 273 shared names 83 larger, 68 smaller, 64 changed, 58 identical |
| Materials | `..._LNM` names, `Glass_CommonRef` | `GGX`, `Glass3` |
| Pitch | `pes3DDF_Turf5_LNM` | `pes3DDF_Pitch2020` |
| Ad boards | in the archive | shared files outside it |

## Lights

- `SpotLight` v16, `PointLight` v12, `LightOccludeCube` v0 and `ReflectionProbe` v1 have the same version and the same
  properties in both; `TppAtmosphere` v18, `TppSky` v6 and `PesPluginSettings` v1 the same version [V]. So a pack's own lights
  can be carried (below); without `--own-lights` the converter puts st001's in instead.
- Only there: `TimeOfDay`, `TimeSpan`, `TimeOfDaySettings`, `TimeOfDayObjectProxy`, `ColorGrading`, `GrShadowSettings`. The
  executable here does not contain those names [V]. Exposure, fog and shadow values have a counterpart (`PesExposureSettings`,
  `PesGlobalFog`, `GrPrecomputeShadowSettings`).
- Tuning differs [V]: exposure `keyValue` is 1.0 in the match light of this game's stadiums (the common value sets of all
  24 or so were listed), 0.18 in Football Life's Camp Nou; night exposure -9.5 to -8 against -7.3 to -7; median night floodlight
  1.2 million lumen against 40,000; shadow range 120 m against 240 m.
- `exposure_entities` copies `keyValue` as it is: converted scenes of Paris, Stamford Bridge, Tottenham and Wembley hold
  0.18; Anfield's, Bernabeu's and Molineux's own hold 1.0 [V]. Whether 0.18 makes them look wrong is not known: Football Life uses both.
- Light probe file `.lpsh`: count at 0x7c, records of {name, data, 0} from 0x150, 72 bytes each = 36 half floats; the first
  coefficient's RGB is never negative (st002 df, nf) [V]. Basis, scale and the link from record to probe: unknown.
- Colour table: here 16x16x16 RGBA8 (df and dr change nothing, nf and nr by up to 57 of 255); there 33x33x33 half floats with a strong
  curve [V]. Plain shrinking is probably wrong: the input encoding differs [I].
- `.rpd` (reflection probes) is version 1 here, 3 there; `.pcsp` (sky) has another header [A].

### Carrying them over (`scripts/fl_light.py`, confirmed in a match 2026-12-25)

`fl_stadium.py --own-lights` puts a pack's lamps, light blockers and sun into the four scenes that come from st001. The
conversion on Play does it for every new or replaced pack since 2026-12-25 (user decision). `CONVERTER_VERSION` was not raised, so
stadiums converted before stay as they are. By hand it is still an option. Lights that cannot be read leave st001's.

- **Times [V]:** `af` has 7 to 9 `TimeSpan`s, named with their hour; those for day and night have `day` or `night` in the name (`_w`
  winter, `_s` summer). A `TimeOfDayObjectProxy` under a span names the groups (`Locator`) whose lamps are on. `df` and `dr` take
  the day span of `af` and `ar`, `nf` and `nr` the night span (the later one).
- **Groups [V]:** lamps hang under groups that may be moved or turned; each lamp gets its place without them. This game's rain scene of
  st002 has a group too, so a lamp that goes must also leave its group's `children`.
- **Most packs do not light their pitch with lamps [V, own estimate]:** summed over nine points of the pitch, the later games' versions of
  24 stadiums in both games give 0 to 174 at night, this game's 4,449 to 23,285. Camp Nou (852 against 7,968) is the exception. What lights the others is not
  known [?]. So this game's floodlights stay unless the pack's give 300 or more.
- **Brightness [I]:** lumen x 9.4, from Camp Nou alone (7,968 / 852), less for a pack above 853 (Allianz: x 3.1). Exposure, fog, sky and the sun's brightness stay st001's, because
  its light probes are made for them.
- **By day** `df` changes only the sun's place, the clock and the shadow values. At most 317 lamps are carried (st046 at night has that many).
- **Community packs reuse lights [V]:** Ramon Sanchez Pizjuan's give the same figures as Camp Nou's.
- **A list property** of container type 3 (`children`) has plain 8-byte rows; only type 2 (`dataList`) has name and address [V].
- **Test:** `Sidest/stadiums/Camp Nou own lights` (st062) and `Camp Nou old lights` (st063) differ in the four light scenes only [V]; the
  game's own Camp Nou is the third to compare with. **Result (user, 2026-12-25):** a whole match with its own lights works perfectly; with the
  old lights the night has no floodlights and looks dull. Other stadiums, and Camp Nou by day or in rain, are not confirmed.

## Pitch and materials

- `pitch_alp` there is `pitch_wide` here in other channels: lines A -> R, wear G -> G, field mask B -> B (correlation 0.99,
  0.92, 0.999) [V]. Mowing pattern: `pitch_grain_alp` there, `pitch_grain_nomip` here; the green channels run opposite
  (correlation -0.71), so it needs turning round or another offset, not a plain copy [V].
- A Turf5 material fed with repacked pictures keeps the pack's shape, lines, wear and mowing. Lost: detail noise, the slope table, withering [A].
- Missing techniques, 13 packs and 2 shared ones: 18 names, 388 of 7298 uses in the stadium folders [A] (stadiums.md: 363 of 4332,
  other selection). Texture lists of the 45 shared techniques in use agree; `WavingSurface` calls `WaveCurTime` `WaveTime` [A].
- Shaders are DXBC there, PS4 code here, so theirs cannot be used. Our renderer can already replace a shader by hash
  (`GetShaderPatch` in `vk_pipeline_cache.cpp`), switched off by `IsPatchShaders` in `gpu/shim/core/emulator_settings.h` [V]. A
  replacement can only use what the original binds [I].

## Scenes and cameras

- **Bug, `later_rows`:** it swaps the bytes of the conditions, but they are stored as here (type << 8 | value). In Football Life's table
  the stored value fits the file name in 4339 rows, the swapped one in 44; the same in all 7 pack tables looked at [V]. No pack
  loses a file by it today [A].
- **`_camera`, fixed 2026-12-25:** byte 168 (values 1 to 3) belongs at output offset 166 and was dropped. With it, 594 instead of 572 tracks equal the
  game's own [V]. What it does on screen is unknown.
- Football Life's own table names view, walk-out and ENT_020 cameras for many real stadiums; the converter does not
  read them [A], the loader takes them for original archives (above). Camera paths (`.canm`) pass through unchanged [A].
- `constant_stadium.bin` has a `demoarea_stNNN` record per stadium: 70 stadiums in Football Life [V], about 25 here through a fixed
  pointer table at guest 0x3939170 [A]. Probably cut scene areas [I].
- `tv_condition.xml` and `draw_parameter` files are in this game's `common.cpk`, for 34 stadiums [V].
- Football Life's `flagarea` names objects in the stands; this game has no such property [A].
- Where match camera placement is kept: not found.

## Memory and textures

- The stadium block is 0xBE00000 (190 MiB), set by three numbers: guest 0x157393e (allocation), 0x1573acd (size for the read), 0x1573fa0
  (second constructor, no caller found) [V]. The game takes it once, before the menu, straight from the console's memory pool [V].
- **Raised since 2026-12-25 (P-005):** the block follows the largest stadium Sidest serves, up to 512 MiB, and the pool grows with it.
- Over 190 MiB: 16 of Football Life's own stadiums, largest st014 with 234.6 MiB; none of this game's, largest st024 with 180.4 MiB [V].
  7 of 13 packs, largest Anfield with 379.5 MiB [A]. At the menu the
  pool is used up to 4,007 of 5,056 MiB [V]; in a match not measured (a failed request is now logged: `no room for`).
- **Textures as they are since 2026-12-25 (P-006, built, not seen in a match yet):** BC7 (11), BC5 (9) and 64 KiB chunks.
  Unpatched, formats 0 to 10 are accepted; 5 and 10 are BC5 as x, y, 0, 1; 9 takes the BC3 path; 11 and up are refused [V: tables
  0x2972698, 0x2972734, 0x29727c4]. The game's own stadium textures use only 0, 2 and 4 [V].
- Internal codes: 0x4000 BC1, 0x4001 BC2, 0x4002 BC3, 0x4003 BC5; 0x4004 and 0x4006 as 0 and 2 in the streaming path; 0x4005 is
  empty but counts as 16 bytes a block [V]. 0x1a48180 (textures with their data given at once) knows only 0x4000 to 0x4003 [V].
- Format 12 (33x33x33 colour tables) is still refused by the game; the loader translates them (above).
- `fl_stadium.py --own-textures --budget-mb 500` leaves the rest as it is. The conversion on Play does not use it yet.
- The game reads the stadium archive whole, so translation at load happens in Sidest's inner archive (`build_synth`,
  `synth_read`) or in the game's texture loader. Sizes must be known before. BC7 to DXT5 is the slow step (14 to 94 s
  a pack in Python) [A].

## The AddOn folder (2026-12-27, built, not seen in a match)

What Football Life's `StadiumServer` does [V: `SiderAddons/modules/common/stadiums.lua`, `check_for_addon_override`], and Sidest now too:

- `AddOn/addon_config.ini` lists the add-ons in use, `number = folder`. No list, no add-ons. The lowest number wins at each step.
- The first of these that holds a file is taken, before the pack's own file. `<id>` is the stadium's id in the pack (its model's
  `stNNN`), `<when>` is `Summer_Day`, `Summer_Night`, `Winter_Day` or `Winter_Night`, `<sky>` is `Fine`, `Rainy` or `Snowy`:
  1 `<id>/<when>/<sky>`, 2 `<id>/<when>`, 3 `<id>/Any_Weather/<sky>`, 4 `<id>/Any_Weather`, 5 `Global`,
  6 `Comp/<competition>/Finals` (finals only), 7 `Comp/<competition>`.
- Not done: `Comp/<id>/Team/<team>` and `force_weather.ini` (no pack here has either), Football Life's own `Super-Global` folder.
- Competitions have the same numbers in both games: 2 to 4 Champions League, 5 and 6 Europa League, 7 Super Cup. Stages differ: this game counts
  competition * 200 + stage (table at guest 0x29ccec0) [V], Football Life competition + 1024 * n. Sidest uses the plain number, for
  which every pack has a folder. An exhibition match is 65535 there; that this game gives 0 or 0xffff for it is assumed [A].
- The match is read from the setup block (`pes_match_setup`): competition +2, stage +8 (0x35 is the final), and the settled stadium, time,
  weather and season at +0x64, +0x68, +0x6c, +0x70 (guest 0x15a5900; "random" is settled before) [V]. This game has no snow to choose.
- The choice is made each time the game starts to read the stadium's archive. It does not read a stadium again that is already
  loaded (guest 0x1573a10), so two matches in a row there would share the first one's files: P-008 closes it first when the choice changed.
- Scenes (opening, tunnel, cameras, `common/demo`) are listed once at the start. Day, night and rain come from the scene's name (`_df`, `_dr`, `_nf`,
  `_nr`), the season is ignored, and `Comp` is not looked at: the one pack with scenes there (San Siro) has its own ones again, but for one file [V].

Shared files (`common/...`), from an add-on or the pack itself: the game mounts `common.cpk` at the start and the stadium's archive later, and searches
the newest mount first [V: guest 0x1572ed0]. So a file in the stadium's archive under its shared path takes the place of the game's. Carried that way, only where
this game has the same path: `goal/sourceimages` (nets, posts), `goal/#win/goal_post`, `effect/texture`, `turf3d/.../grassfin`,
`tv/common/.../bg_basic`, `pitch/.../pitch_effects`, `cheer`, `edit/audi/.../au_seat_ed` (seat plans, any size). Pictures the stadium's models
name (staff bibs, boards, screens, lines) come in with the models, as before.

What packs have there and this game cannot use:

- Net shapes (`goalnet_*.fpk`): ten times larger cloth of the later game; the nets keep this game's shape with the pack's look.
- `turf3dtexlodu4.fmdl` (3D grass, 4.9 MB against 0.35), snow, `lut_*_demo`, `lut_h_*` and `lut_sepia_*`, `Fox/Asset`.
- **Grass colour** (`turf_bsm_alp_rgba32`): this game's is `pitch02_d/n_bsm_alp` (guest 0x1d38ce0) [V], but the values are not on one scale: here
  51, 64, 28; Football Life's standard 18, 56, 8; packs 48 to 61, 74 to 86, 15 to 36. Needs a look at a match before a rule is chosen.
- No pack has commentary in its `AddOn`.

All 14 packs tried translate for 7 kinds of match, largest archive Anfield (483 MB set aside, the limit is 512); Allianz Arena comes out byte for byte as before [V].

**Crash in the Pizjuan's tunnel (user's match 2026-12-27, fixed, confirmed by the user the same day):** guest 0x27a9349 (animation reader), an unaligned write. The
pack leaves out four walks it expects in Football Life. For the two `_eyes_target` ones (3 bones) the loader had taken the closest name, a
body's motion (15 bones), which wrote past the eyes' memory. A missing motion is now only replaced by one of the same kind
(`motion_kind`); for balls, cups and hands there is none.

## Order of work (proposed)

Test stadium: Football Life's Camp Nou. It fits the block as it is, and this game's own shows how it should look.

1. Lights: split `af/ar` into this game's four scenes, with exposure, fog and shadow values. Try exposure 1.0 and 0.18.
2. Scenes: Football Life's cameras per stadium: built in the loader for original archives, to be seen in a match.
3. Pitch: Turf5 with repacked pictures: built, to be seen in a match.
4. Block size: done (P-005), to be seen in a match.
5. Textures: chunks, BC5 and BC7 without conversion: done (P-006), to be seen in a match.
6. Shaders: glass, emissive, metal decals, then the Pitch2020 look. Colour grading: built, to be seen in a match.
7. The proven translations move from the converter into Sidest, at load: done for original archives, with
   walk-outs, tunnels and aerials; next packs that come as folders. Then the conversion step goes.
