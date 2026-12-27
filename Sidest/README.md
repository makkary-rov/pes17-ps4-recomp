<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Sidest

`Sidest` is the mod folder of 2017RECOMP. Every release from 0.3 on has it in the main
directory, next to `pes17recomp.exe`.

Files in `Sidest` take priority over the game's own archives (the `.cpk` files) and over the
player's edit data. Nothing in the game is off limits: teams, kits, stadiums, databases and any
other file the game reads can be replaced or added.

> [!NOTE]
> Status: first loader milestone. A file in `Sidest` that **replaces a file that already exists in a
> game archive** is applied when the game opens that archive. A **new file** (a path the archives do
> not have) is added only from an `@<archive>` folder (rule 1). Not applied yet: `edit-data` (see its
> README). The log lists unapplied files at
> exit. Design: [docs/sidest-design.md](../docs/sidest-design.md). What is known about modding each
> area (formats, what loads, converting from other PES versions): [docs/modding](../docs/modding/README.md).

## How a mod is laid out

```text
Sidest\
  <category>\
    <ModName>\
      <path exactly as it is inside the game's archives>
```

Example (the path below `<ModName>` is only an example of the rule, not a real game path):

```text
Sidest\kits\MyKitPack\some\folder\file.ext   replaces some\folder\file.ext in the game archives
```

Rules:

1. **The path below the mod folder equals the path inside the game's archives.** That is the whole
   format. A file that exists in the game is replaced. A file that does not exist is skipped
   unless it sits in a folder named after the archive to add it to, for example
   `Sidest\kits\MyKitPack\@dt02_ps4.cpk\Asset\...` (a file there also replaces only in that archive).
2. **Categories only organise.** The loader treats every `<category>\<ModName>\` tree the same and
   merges them into one override set, so a file placed in the "wrong" category still works. The
   exception is `stadiums\`: each folder there is read as a stadium pack (see its README), and a
   folder that is not one is not used.
3. **`root\` is the catch-all.** Anything without a fitting category goes in `root\<ModName>\`.
4. **Priority:** a Sidest file beats the same path in the game archives. When two mods provide the
   same path, the mod folder that sorts last (case-insensitive, by `<ModName>`) wins. An optional
   `Sidest\load-order.txt`, one `<category>\<ModName>` per line, overrides that order.
5. **Switch a mod off** by renaming its folder to start with `_` or `.`. Such folders are ignored.
6. **Edit data** (`edit-data\`) is applied over the player's edit save instead of the game
   archives. See that folder's README.

## Stadiums of later games, as they are

A stadium made for Football Life or PES 2021 also works as its original archive, without conversion: put it unchanged at
`Sidest\stadiums\<name>\Asset\model\bg\stNNN.cpk`. It is added beside the game's own stadiums and is translated
while the match loads. With Football Life or PES 2021 installed it also gets its own opening, walk-out, tunnel, goal
cameras and stand shapes from there; without it the default ones are used.

## Categories

| Folder | For |
|---|---|
| `balls` | match balls, ball textures and models |
| `boots` | boots models and textures |
| `kits` | team kits and kit configuration |
| `badges` | team emblems and competition logos |
| `sleeve-badges` | sleeve patches and captain armbands |
| `stadiums` | stadium models, textures, lighting, thumbnails |
| `pitches` | pitch and grass textures, line markings |
| `goals-and-nets` | goalposts, nets, corner flags |
| `referees` | referee and official kits and models |
| `players` | faces, hair, bodies, accessories |
| `teams` | team definitions and complete team packs |
| `competitions` | league and cup structures, regulations, trophies |
| `databases` | raw database tables (players, teams, competitions, settings) |
| `edit-data` | edit data applied over the player's edit save |
| `scoreboards` | scoreboards, score overlays, in-match graphics |
| `ui` | menus, fonts, icons, loading screens, layouts |
| `text` | translations, names, stadium and team name strings |
| `audio` | sound effects, music, menu sounds |
| `commentary` | commentary audio packs |
| `crowd` | crowd chants, fan audio, banners, flags |
| `goal-songs` | goal songs and club anthems |
| `music` | MP3s added to the game's soundtrack (no mod folders needed) |
| `cinematics` | entrances, pre-match scenes, celebrations, ceremonies |
| `videos` | intro, menu and highlight videos |
| `animations` | player animations and motion data |
| `camera` | camera presets and parameters |
| `gameplay` | tuning data: physics, AI, difficulty, ball behaviour |
| `graphics` | textures, shaders, post-processing, lighting presets |
| `weather` | weather conditions and effects |
| `plugins` | reserved: scripts and plugins that hook game events (later) |
| `root` | catch-all for anything else |

## What is not here

This repository and the release zip ship only this layout and its README files. They contain no
game files and no third-party mods. Mods you download are yours to add, and their licences are
their authors' own.
