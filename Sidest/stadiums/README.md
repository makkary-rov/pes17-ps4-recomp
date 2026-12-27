<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Sidest\stadiums

Stadiums: each folder here is one stadium pack, added to the game as a new stadium.

Layout: copy a downloaded stadium folder in as it comes, `Sidest\stadiums\<Stadium Name>\`. It
must contain `Asset\model\bg\stNNN\#Win\` (the stadium model). The folder name becomes the stadium's
name in the picker. Restart the game after adding one.

Which packs work:

- stadiums made for this game's format, the PlayStation 4 PES 2017 or PES 2018 (Fox engine: `.fpk` and
  `.ftex` files), as they are;
- stadiums for PES 2019 to 2021 and Football Life, as they are: the game translates them while it runs. Nothing
  is converted, and Football Life or PES 2021 does not have to be installed. The files can lie in folders
  or in the original archive, `Asset\model\bg\stNNN.cpk`;
- not packs for PES 2017 **PC**: a different, older format (`.model` files), not read at all.

Good to know:

- Everything comes from the pack. Many packs leave pictures of the people and cameras beside the pitch to
  the game they were made for; those get this game's own nearest ones.
- The pack's opening, tunnel and walk-out are used where it brings them, this game's otherwise.
- A pack's `AddOn` folder is used: turf, nets, goal posts, boards, screens and staff by competition, season, time and weather, as its
  `addon_config.ini` lists them. The grass colour, the shape of the nets and snow stay this game's.
- The game's menu has room for 12 more stadiums. Further ones are not listed.
- A folder without a stadium in it, such as those in Football Life's `stadiums\common` that only hold a
  picture, is not used.

A folder that is not a usable pack is listed in the log as "not used" and changes nothing.
Details and conversion notes: [docs/modding/stadiums.md](../../docs/modding/stadiums.md).
Switch a pack off by starting its folder name with `_`.

Put your packs in folders here. Only this README is part of the repository and the release zip.
