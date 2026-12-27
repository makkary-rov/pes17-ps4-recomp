# Cut scenes and animations

Status 2026-12-20: files compared and converted in memory. **No match-end scene has been tried in the game.**
Walk-out scenes are converted and seen in matches (stadiums.md); the format notes are there.

## What a scene is

- `common/demo/fixdemo/<moment>/cut_data/<name>.fdc` (`dt12`): a bundle. Entry 0 is the scene (a list of
  typed tracks: fade, settings, cameras, people, extras); the other entries are the files it uses:
  `.canm` cameras, `.gani` body animations, `.seq` events, `.ask` skeletons.
- `<moment>/table_<moment>.bin` chooses which scene plays. Layouts differ: `table_end.bin` is 139,156 bytes
  here and 392,749 in Football Life. This
  game's ten tables all have the layout of `ent`'s (read and written back unchanged, 2026-12-25) [V]; a row has 8 files and
  5 conditions here, 10 and 10 there.
- Later games leave many `.gani` and `.ask` as 4-byte stubs; this game needs the whole file inside the scene
  and as a file of its own.
- Models a scene shows (trophy, props, stadium parts) are not in the bundle. Not checked for end scenes.

## Counts

| Moment | Scenes here | Football Life | Shared names | Identical | New in FL |
|---|---|---|---|---|---|
| `end` | 403 | 526 | 214 | 58 | 312 |
| `timeup` | 66 | 201 | 0 | 0 | 201 |
| `result` | 64 | 113 | 15 | 0 | 98 |

## Dry conversion

`fl_scene.scene_older` with `dt12_ps4.cpk` as stock and Football Life's `Data/*.cpk` for the rest, nothing
written: all 526 `end`, 201 `timeup` and 113 `result` scenes convert. 459, 175 and 111 need no Football Life
file; the others need its animations (208, 72, 3 files). Converting without error does not show that a scene
plays correctly: the walk-outs that converted still froze or bent players until fixed in the game.

## Ways to get one into a match

1. Replace a scene of the same name (156 `end` scenes share a name and differ). No table change.
2. Add new scenes with rows: the loader does this for the scenes of a later game's stadium (`later_rows`, stadiums-native.md),
   among them its goal, result and end-of-match crowd scenes. Not seen in a match yet.
