<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Sidest\edit-data

Edit data: Edit data applied over the player's edit save.

Typical content: Edit data files (team, player, kit and emblem edits). Unlike the other folders these are applied over the player's edit save, not over the game archives. The save file itself is never rewritten unless a later release says so (see docs/sidest-design.md, section 4).

Layout: `Sidest\edit-data\<ModName>\<path as inside the game archives>`. See [../README.md](../README.md) for the rules (priority, disabling a mod with a leading `_`).

Put your mods in folders here. Only this README is part of the repository and the release zip.
