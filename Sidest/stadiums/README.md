<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Sidest\stadiums

Stadiums: each folder here is one stadium pack, added to the game as a new stadium.

Layout: copy a downloaded stadium folder in as it comes, `Sidest\stadiums\<Stadium Name>\`. It
must contain `Asset\model\bg\stNNN\#Win\` (the stadium model). The folder name becomes the stadium's
name in the picker. Restart the game after adding one.

Which packs work:

- stadiums made for this game's format, the PlayStation 4 PES 2017 or PES 2018 (Fox engine: `.fpk` and
  `.ftex` files), as they are;
- stadiums for PES 2019 to 2021 and Football Life: the launcher converts them when you press Play, then
  starts the game. Each is converted once, usually in under a minute. Your pack is not changed: the result
  is in `Sidest\_converted`, about 100 to 250 MB per stadium. It goes when you delete the pack;
- the original archive of a PES 2021 or Football Life stadium, `Asset\model\bg\stNNN.cpk`, as it is: the game
  translates it while it runs, nothing is converted;
- not packs for PES 2017 **PC**: a different, older format (`.model` files), not read at all.

Good to know:

- Many packs borrow pictures and animations from Football Life or PES 2021. When one of them is installed
  the launcher finds it, or set `later_game=<its folder>` in `pes17recomp.ini`. Without it, some staff and
  objects have no picture.
- The game's menu has room for 12 more stadiums. Further ones are not listed.
- Folders from Football Life's `stadiums\common` that only add to a stadium of that game (Allianz Arena,
  Emirates Stadium and others) work too while Football Life is installed: the stadium comes from there when
  the game reads it, without converting anything. Keep the folder's name.
- A stadium that cannot be converted is left out and the launcher says why. The details are in
  `Sidest\_converted\convert.log`.
- Start the game from the launcher after adding a pack. A pack that is not converted yet is not used.

A folder that is not a usable pack is listed in the log as "not used" and changes nothing.
Details and conversion notes: [docs/modding/stadiums.md](../../docs/modding/stadiums.md).
Switch a pack off by starting its folder name with `_`.

Put your packs in folders here. Only this README is part of the repository and the release zip.
