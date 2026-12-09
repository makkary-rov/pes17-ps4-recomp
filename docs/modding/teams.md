<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Teams (team data)

State (2026-12-09): replacing `Team.bin` through Sidest works; a renamed team shows and plays a
match [V]. Adding new teams, squads and kit links are not explored yet.

## Where team data lives

| What | Path | Notes | Tag |
|---|---|---|---|
| Team rows | `common/etc/pesdb/Team.bin` | 1,400-byte rows, WESYS-wrapped; layout in [../db-layouts.md](../db-layouts.md) | [V] |
| Copies | `dt10_ps4.cpk`: 501 rows (701,400 bytes unwrapped); `dt04_ps4.cpk`: a **different** table with 493 rows (690,200 bytes), not the same teams in the same order | Replace each copy with a file made from that copy, never one table for both | [V] |
| Asian clubs | `common/etc/pesdb/Team4.bin` | same layout, 32 rows: the Asian Champions League clubs (Urawa, FC Tokyo, Gamba Osaka, Al Ain, Sepahan, ...); their kits use the `a` texture prefix | [V] |
| Competition membership | `CompetitionEntry.bin` (team id per entry) | [V] |

Team id is the u32 at +8. Kit folders in `dt34_g4.cpk` are numbered with the team id (see
[kits.md](kits.md)).

## Example: the KolkataWarriors test mod

`Sidest/teams/KolkataWarriors/` holds two files:

- `common/etc/pesdb/Team.bin`: the stock table with one row changed, team id 383 (DERBYSHIRE)
  renamed to "Kolkata Warriors" (44 bytes, name fields between +23 and +1250). Loaded and played
  in a match [V].
- `@dt04_ps4.cpk/common/etc/pesdb/Team.bin`: the `@<archive>` folder limits this file to the dt04
  copy, because that copy is a different table.

## Open

- Which copy the game reads for which menu (dt04 versus dt10).
- Adding a team (a new row and id) rather than renaming one: limits in
  [../limits-ledger.md](../limits-ledger.md).
- Player-to-team links (`PlayerAssignment.bin`, not decoded).
- Edit data (`Sidest/edit-data`) as the alternative route for names.
