<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Database table layouts (decoded so far)

Field layouts of the tables in `common/etc/pesdb/` that matter for Sidest `databases`, `teams` and
`competitions` mods. Read-only work on the player's own game files; reproduce the checks with
`python -I tools/re/db_check.py <unpacked tables> <archive lists>` (see
[limits-ledger.md](limits-ledger.md)). No game data is stored in this repository.

Conventions: all numbers are little-endian. Offsets are bytes from the start of a record, after the
table has been unpacked (3-byte header, the text `WESYS`, compressed size, uncompressed size, zlib
stream; the sizes are 32-bit little-endian). Text fields are NUL-padded UTF-8 and have a fixed width.
Tags: **[V]** confirmed by a cross-check between tables, **[I]** inferred from patterns, **[?]** the
field exists but its meaning is unknown.

## Team.bin: 501 records of 1,400 bytes

| Offset | Size | Field | Tag |
|---|---|---|---|
| 0 | u32 | packed value (unknown meaning); distinct in every record | [?] |
| 4 | u32 | 0 for national teams, a small set of 33 values for clubs | [?] |
| 8 | u32 | **team id**, unique, 1 to 5,082. National teams use the low ids (1 to 12 are the first national sides), clubs are higher. Every team id used by `CompetitionEntry.bin` exists here. | [V] |
| 12 | u32 | flag with two values | [?] |
| 16 | u16 | **home stadium id** (Stadium.bin): Barcelona 2 Camp Nou, River 27, Boca 28, Flamengo 24; Sidest sets it from `_maps/stadiums.txt` | [V] data, [U] in a match |
| 18 | 6 bytes | numeric block (country, colour and kit data suspected) | [?] |
| 24 | 70 B text | name, Japanese script | [V] |
| 234 | 70 B text | name, English; non-empty in all 501 records | [V] |
| 654 | text | short name, English | [I] |
| 748 | text | three-letter code | [I] |
| 1178 | text | name, Cyrillic script | [I] |
| 1248 | text | second three-letter code (413 teams) | [?] |

The other name slots (offsets 94, 164, 304, 374, 444, 514, 584, 678, 758, 898, 1038, 1108, 1328) hold
the other languages' names; they are filled for 81 national teams only, clubs leave them empty.
Kit folders in the `dt34` archive are numbered with the team id: 479 of 520 kit folder numbers match
a team id, 22 teams have no kit folder, and 41 kit folders belong to ids that are not in this table.

`Team4.bin` has the same layout with 32 records (44,800 bytes).

## CompetitionEntry.bin: 803 records of 12 bytes

| Offset | Size | Field | Tag |
|---|---|---|---|
| 0 | u32 | team id (all 419 distinct values exist in `Team.bin`) | [V] |
| 4 | u16 | 0 (782 records) or 3 (21 records) | [?] |
| 6 | u16 | entry number, unique, 1 to 1,804 | [I] |
| 8 | u8 | always 0 | [?] |
| 9 | u8 | slot number, 1 to 44 | [I] |
| 10 | u16 | group number, 2 to 84 in the base table; group sizes are 14 to 44 teams (many are 16, 18 or 20). The code reads the low 7 bits as a type (19 types are special-cased, see limits-ledger.md 4.5) and the rest as an index: variant 4 uses 136, 264, ... = (n << 7) \| 8 | [I] |

How a group number maps to a competition is not settled: 30 of the 46 group numbers equal a stage id in
`CompetitionRegulation.bin`, which suggests the link but does not prove it.

## Competition.bin: 61 records of 32 bytes

| Offset | Size | Field | Tag |
|---|---|---|---|
| 0 | u8 | region: 1 world, 2 Europe, 3 Asia, 4 South America, 5 Africa, 6 North and Central America, 0 none. Fits every competition name checked. | [I] |
| 1 | u8 | flags (values 0x00, 0x80, 0x1b, 0x9b) | [?] |
| 2 | u8 | group number; most numbers appear twice (a pair, for example league and cup of one country) | [?] |
| 3 | u8 | flag (0 in 54 records, 1 in 7) | [?] |
| 4 | 28 B text | ASCII competition name | [V] |

## CompetitionRegulation.bin: 153 records of 148 bytes

One record per stage of a competition (for example a playoff, a group stage, a knockout).

| Offset | Size | Field | Tag |
|---|---|---|---|
| 0 | u16 | 0, or 79 to 82 | [?] |
| 2 | u16 | **stage id**, unique, 1 to 13,401 | [V] |
| 4 | 6 x u16 | numeric block (rules; meaning unknown) | [?] |
| 16 | 32 B text | ASCII stage name; every one starts with a name from `Competition.bin` | [V] |
| 48 | 100 B text | label: a three-digit prefix and an underscore, then a Japanese or English title | [I] |

Stages per competition range from 17 for the South American club cup, 16 for the European
champions league and 14 for the second European cup down to 1 or 2 for a simple league.

## CompetitionKind.bin: 8 records of 88 bytes

| Offset | Size | Field | Tag |
|---|---|---|---|
| 0 | u8 | kind id, 1 to 8 (playoff, group stage, knockout, league, two-season league, two qualification rounds, practice) | [V] |
| 1 | u8 | value (0x0a, 0x0b, 0x10, 0x18, 0x2b, 0x0a, 0x0a, 0x20) | [?] |
| 4 | text | Japanese label | [V] |
| 65 | text | English code | [V] |

## Stadium.bin: 28 records of 272 bytes

| Offset | Size | Field | Tag |
|---|---|---|---|
| 0 | u32 | hash-like value; one value occurs twice, so it is not an id | [?] |
| 4 | u16 | **stadium id**; the 28 ids are a subset of `data_st_list.bin` | [V] |
| 6 | u16 | class: 2 (16 rows), 4 (10 rows), 3 (2 rows) | [?] |
| 8 | 120 B text | name, Japanese script | [V] |
| 129 | text | name, English (the field starts at 128 with one empty byte) | [V] |
| 250 | 22 B text | upper-case code name | [V] |

`data_st_list.bin` is a count (29) followed by that many u32 stadium ids (1 to 50). Id 48 is in the list
but has no row in `Stadium.bin` (the earlier 29 versus 28 gap). `Stadium3.bin` has the same layout with 18
rows. Stadium id N uses the asset set `stNNN` (three digits) [V]. The menu order tables
(`StadiumOrder.bin` and relatives) are described in [modding/stadiums.md](modding/stadiums.md).

## Player.bin: 12,333 records of 192 bytes

| Offset | Size | Field | Tag |
|---|---|---|---|
| 0 | u32 | a value with only 311 distinct values, so not a player id | [?] |
| 52 | 46 B text | name, Japanese script | [I] |
| 98 | 46 B text | name, Latin script | [I] |
| 144 | 46 B text | shirt name | [I] |

All records have a name. The player id and the team link are not found yet.

## Not decoded

`Country.bin` (296,560 bytes), `StadiumOrder.bin`, `StadiumOrderInConfederation.bin`,
`StadiumEditParam.bin` (raw, 6,084 bytes), `TeamColor.bin` (raw, 8,256 bytes), `PlayerAssignment.bin`,
`Tactics*.bin`, `Derby.bin`, `Ball.bin`, `Boots.bin`, `Glove.bin`, `Coach.bin`.
