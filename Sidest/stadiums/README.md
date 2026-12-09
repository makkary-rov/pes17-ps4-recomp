<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Sidest\stadiums

Stadiums: each folder here is one stadium pack, added to the game as a new stadium.

Layout: copy a downloaded stadium folder in as it comes, `Sidest\stadiums\<Stadium Name>\`. It
must contain `Asset\model\bg\stNNN\#Win\` (the stadium model). The folder name becomes the stadium's
name in the picker. Restart the game after adding one.

Which packs work: stadiums made for this game's format, the PlayStation 4 PES 2017 or PES 2018
(Fox engine: `.fpk` and `.ftex` files). Not working yet:

- packs for PES 2019 to 2021 and Football Life: newer engine, often too large;
- packs for PES 2017 **PC**: a different, older format (`.model` files), not read at all.

A folder that is not a usable pack is listed in the log as "not used" and changes nothing.
Details and conversion notes: [docs/modding/stadiums.md](../../docs/modding/stadiums.md).
Switch a pack off by starting its folder name with `_`.

Put your packs in folders here. Only this README is part of the repository and the release zip.
