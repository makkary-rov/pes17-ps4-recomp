<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Limits ledger

What the game can hold today, where each limit lives, and how Sidest could lift it.
Version 1, built read-only from the player's own game files with `tools/re/cpk_list.py` and
`tools/re/db_inspect.py`. Nothing here was run in the game. No game data is stored in this repository.

Confidence tags: **[V]** checked directly in the data this session; **[I]** inferred from sizes and
patterns and not yet confirmed by a second source; **[?]** not investigated.

## 1. What the archives tell us (all [V])

- 49 archives were listed. Their tables of contents are obfuscated with a fixed XOR stream (no real encryption key, no `ITOC`)
  and parse with a small reader. Every entry is stored uncompressed at archive level (stored size equals
  extracted size in the archives checked). This closes the first spike in
  [sidest-design.md](sidest-design.md): an archive overlay does not need a decompressor.
- The database tables are in `dt10` under `common/etc/pesdb/`. Each table file is a small header
  (3 bytes, the text `WESYS`, then compressed and uncompressed sizes) followed by a zlib stream.
  A Sidest `databases` mod therefore has to supply the same wrapped form, or the loader has to wrap
  plain tables itself.
- Many table names come in numbered copies (`Team.bin`, `Team1.bin` ... `Team6.bin`). Only the base
  file and the `4` copy (and for stadiums the `3` copy) hold data; the rest are empty (size 0).
  What the copies are for is unknown. [?]

## 2. Data-defined limits

| Limit | Value | Where | Evidence | Tag | Lift with Sidest |
|---|---|---|---|---|---|
| Competitions | 61 records of 32 bytes | `pesdb/Competition.bin` (1,952 bytes after unpacking) | 61 name strings, one every 32 bytes | [V] | Replace the table (`databases`). Adding more than 61 may need code changes (section 4). |
| Competition entries (team in a competition) | 803 records of 12 bytes | `pesdb/CompetitionEntry.bin` (9,636 bytes) | every entry's team id (419 distinct) exists in `Team.bin` | [V] | Replace the table. The league and cup team lists live here. |
| Competition regulations (stages) | 153 records of 148 bytes | `pesdb/CompetitionRegulation.bin` (22,644 bytes) | strongest repeat period in the file; every stage name starts with a competition name; stage ids unique | [V] | Replace the table. Rule fields are not decoded yet. |
| Competition kinds | 8 records of 88 bytes | `pesdb/CompetitionKind.bin` (704 bytes) | eight kinds with ids 1 to 8 | [V] | Replace the table. |
| Teams | 501 records of 1,400 bytes | `pesdb/Team.bin` (701,400 bytes) | team id at +8 is unique and covers every id used by competition entries; 501 English names | [V] | Replace the table. Needs the matching kit, emblem and entry rows. |
| Players | 12,333 records of 192 bytes | `pesdb/Player.bin` (2,367,936 bytes) | all 12,333 records have a name at the same offset | [I] | Replace the table. Faces and boots are separate assets (section 3). |
| Stadiums (database rows) | 28 records of 272 bytes | `pesdb/Stadium.bin` (7,616 bytes); the `3` copy has 18 | 28 name strings, 272 apart | [V] | Replace the table. |
| Stadium list | 29 ids, highest id 50 | `common/etc/data_st_list.bin` (120 bytes: a count, then ids) | the first value is 29 and 29 ids follow | [V] | Replace the file. Id 48 is listed but has no database row, which explains 29 ids against 28 rows. |
| Stadium ordering | 2 tables | `pesdb/StadiumOrder.bin`, `StadiumOrderInConfederation.bin` | present | [?] | Replace; layout unknown. |
| Stadium edit parameters | 6,084 bytes, stored raw (not packed) | `common/etc/StadiumEditParam.bin` | present | [?] | Replace; layout unknown. |
| Team colours | 8,256 bytes, raw | `common/etc/TeamColor.bin` | present | [?] | Replace; layout unknown. |
| Countries and name strings | 296,560 bytes | `pesdb/Country.bin` | present | [?] | Replace; layout unknown. |

The 61 competitions are the game's complete list. That includes the continental club cups, the
national leagues and cups, the world and continental national-team tournaments, the supercups, the
friendly and practice modes and the placeholder "fake" leagues and cups the game uses for unlicensed
content. Adding a competition therefore means adding a row here and every asset and script row that
refers to it (section 4).

## 3. Asset slots (counts from the archive tables, [V])

| Asset | Count | Where | Note |
|---|---|---|---|
| Stadium asset sets | 41 distinct `stNNN` ids, highest 50 | `dt03`, `dt12`, `dt15`, `dt30` | The asset number is the stadium id: all 28 database ids have an asset set. 13 asset sets (4, 5, 7, 8, 11, 12, 22, 25, 26, 31, 38, 39, 48) have no database row; id 48 is in the stadium list but has no row. A new stadium needs a free id plus the database row and list entry above. |
| Balls | 42 distinct ball ids, highest 950 | `dt02`, `dt15` | |
| Boots | 44 distinct ids | `dt02`, `dt33` | |
| Gloves | 11 distinct ids | `dt02`, `dt33` | |
| Kit definitions | 520 team folders, 1,639 `_DEF_` files (about 3 per team: 1st, 2nd, 3rd) | `dt34` | Folder numbers are team ids: 479 match a `Team.bin` id, 22 teams have no kit folder, 41 folders have no team row. A new team needs a kit folder under its own id. |
| Faces | 1,338 face folders | `dt36` | |
| Edit-hair models | 914 | `dt32` | |

## 4. Limits in game code

Found with the existing read-only Ghidra project (`scripts/ghidra/run.ps1`). Guest address = Ghidra
address minus 0x1000000. Every fix needs a patch record and a test that fails before the fix.

### 4.1 Found ([V], read from the game's code and data)

| Finding | Where | Consequence |
|---|---|---|
| The game has a **fixed registry of 139 tables** (index 0 to 138). The table getter refuses an index above 138. | getter at guest `0x11d8660`; names at guest `0x38acbf0`; record sizes at guest `0x28f2330` | A new kind of table cannot be added from outside. New rows in an existing table can. |
| The registry's record sizes match every layout decoded in [db-layouts.md](db-layouts.md): team 1,400, stadium 272, competition 32, entry 12, regulation 148, kind 88, player 192. It also gives sizes for tables not decoded yet (country 1,348, coach 108, ball 140, boots 304, glove 204). | registry above | The layouts are confirmed by a second source. A replacement table must keep the same record size. |
| Most table families have **7 slots**: the base file and variants 1 to 6 (`Team.bin`, `Team1.bin` to `Team6.bin`). Ball, boots, glove and stadium families have 2 (base and `3`). The generic loader opens a table by name from `cpk_dat/common/etc/pesdb/`. | name array above; loader at guest `0x11d8660` | Only the base and variant 4 hold data in the shipped game; the other variant files are empty (size 0). Whether an empty or absent variant file is skipped, and how a filled one merges into the base, is not known yet (section 4.2). |
| Tables are loaded in **per-mode sets** (133, 30 and 119 tables in three of the set loaders). | set loaders at guest `0x15c8960`, `0x15c8ba0`, `0x15c98f0` | A table missing from a mode's set is not loaded in that mode, so it cannot be added to a set without a code patch. |
| The generic table loader itself **has no row-count cap**: it opens the file, stores the record size and streams the file in. | guest `0x11d88a0`, `0x11d8a70` | A larger file is not rejected at load time. Limits, if any, sit in the code that reads the rows. |

### 4.4 Row readers and id packing (read from code)

| Finding | Where (guest) | Consequence |
|---|---|---|
| **The table container has no capacity.** It copies the whole loaded file into a heap block of exactly the file's size; row count = file size / record size; row *i* = base + *i* x record size. No cap, no fixed array. [V] | `0x11d8ae0` (parse), `0x11d8c40` (row), `0x11d8c50` (count) | More rows in a table file are held without any limit at this layer. |
| **Ids carry a variant number in their high bits.** A 32-bit id keeps its real id in the low 14 bits (mask `0x3fff`, so at most 16,383) and the variant 0 to 6 in bits 14 to 16. Wider ids (64-bit) keep the variant in bits 28 to 30 of the upper half. [V] | helpers at guest `0x15a0ff0` (32-bit) and `0x15a0ed0` (64-bit) | New team/stadium/competition ids must stay below 16,384. The current highest team id is 5,082, so there is room. A variant row is keyed by (variant, id), so the same id in a different variant is a different key rather than a replacement. [I, from one consumer] |
| The one consumer I read in full (`Ghidra 0x3255000`) walks every row of each variant table and inserts it into a hash map keyed that way. | guest `0x2255000` | Dynamic structure, no fixed array seen there. [V for that function only] |
| 29 functions call the registry accessor (list in `out/ghidra/xrefs-registry.txt` in the workspace). | callers of `0x11d85a0` | Each is a possible place for a fixed array; only one has been read. |

### 4.5 Consumers read (18 more callers, decompiled and scanned)

| Finding | Evidence | Consequence |
|---|---|---|
| Consumers walk the live table row by row (`count`, then `row(i)`), matching on id. No consumer copies a table into a fixed array of 501, 12,333 or 28 rows. [V for the patterns searched, not a line-by-line proof of all 18 bodies] | scan of all 18 for constants 501, 12333 and row-count-sized stack arrays: none found | Adding teams, players or stadium rows does not hit a hard-coded row count in the code read so far. Each lookup is a linear scan, so very large tables get slower, not wrong. |
| **Competition entries are classified by a code-defined type.** The low 7 bits of the entry's last u16 (`u16 @10`, "group" in db-layouts.md) select one of **19 fixed types** in a code table: 9, 66, 12, 68, 10, 69, 13, 11, 67, 14, 21, 22, 23, 39, 40, 41, 8, 50, 51. The high bits (`>> 7`) are a running index. Entries whose type is not in that table are not counted by this function. The AFC Champions League uses type 8. [V for the table, [I] for the meaning] | table at guest `0x29e3080` (19 pairs of slot number and type); consumer Ghidra `0x325af60`, which also stops filling a slot once the target object's capacity is reached | A new competition must reuse one of the 19 types, or the game will not treat its entries as members of a known stage. A new type needs a code patch. The "group number" in db-layouts.md is really (index << 7) \| type. |
| The fixed loops seen (106 and 108 iterations, 19 types, 7 variants) are over event-callback slots, entry types and variants, not over table rows. [V] | Ghidra `0x3255e50`, `0x325af60` | These are limits on kinds of things (variants, types), not on how many rows a table has. |
| Id range checks of `0xfffe < x < 0x10000` and a block of 160 ids starting at `0x100000` appear in several consumers. [V, meaning unknown] | Ghidra `0x3255e50`, `0x3256790`, `0x3257ea0`, `0x3258410` | Some id ranges are special-cased (for example generic or placeholder entries). Do not hand out ids at or above 65,534 or in `0x100000`-`0x10009f` without reading these. |

#### The 19 types, read from the team lists ([I]: names inferred from which teams hold each type; entry counts from `CompetitionEntry.bin` plus variant 4)

| Code slot | Type | Entries | Teams in it | Reads as |
|---|---|---|---|---|
| 0 | 9 | 20 | Arsenal and other English clubs | English first division |
| 1 | 66 | 24 | unlicensed English clubs | English second division |
| 2 | 12 | 20 | Angers, Bastia, Bordeaux | French first division |
| 3 | 68 | 20 | Ajaccio, Amiens, Auxerre | French second division |
| 4 | 10 | 20 | Atalanta, Bologna, Cagliari | Italian first division |
| 5 | 69 | 22 | Italian second-division clubs | Italian second division |
| 6 | 13 | 18 | ADO Den Haag, Ajax | Dutch first division |
| 7 | 11 | 20 | Atletico Madrid and others | Spanish first division |
| 8 | 67 | 22 | Spanish second-division clubs | Spanish second division |
| 9 | 14 | 18 | Benfica and others | Portuguese first division |
| 10 | 21 | 20 | America Mineiro, Atletico Mineiro | Brazilian first division |
| 11 | 22 | 30 | Aldosivi, Arsenal de Sarandi | Argentine first division |
| 12 | 23 | 16 | Audax Italiano, Colo Colo | Chilean first division |
| (13 unused) | | | | |
| 14 | 39 | 20 | PES United, Almchendolf | invented Europe league |
| 15 | 40 | 20 | Cunturipa, Puntihuerva | invented South America league |
| 16 | 41 | 20 | WE United, Kalaquisong City | invented Asia league |
| 17 | 8 | 32 | Melbourne Victory, Guangzhou | AFC Champions League (variant 4) |
| 18 | 50 | 0 | none | unused in the shipped data |
| 19 | 51 | 0 | none | unused in the shipped data |

Other type values appear in the entries but are **not in the code table**: 2 (21 entries, looks like the UEFA Champions League field), 3, 4, 15 to 20 (the same teams as the leagues above, with 40 to 44 entries, probably the matching cup or second round), 24 to 36 (cups and national teams), 42 to 49, 56, 73 to 84 (two-team finals such as the World Cup). So these 19 are the **league slots the game builds** (league tables, fixtures, promotion), not every competition.

Consequences:

- Nine national first divisions have a slot (England, France, Italy, Netherlands, Spain, Portugal, Brazil, Argentina, Chile) and four have a second division (England, France, Italy, Spain). Germany has no slot; the one German club seen is in type 2 only.
- A new national league needs one of the three invented slots (39 to 41), or one of the two unused slots (50, 51) if those are wired to real behaviour, or a code patch to extend the 19-row table. Slot count in this table is a fixed code limit; the table is read-only data in the game's code image.
- Team counts per type in the data are 16, 18, 20, 22, 24 and 30. The code compares against a capacity taken from the target object (section 4.5), so a different count may work, but this has not been tested.

### 4.6 Stadium code (one reader found, menus not read)

The only table consumer that reads `Stadium.bin` (table 112) is Ghidra `0x3258d20` (guest `0x2258d20`), called through a virtual table. It does this:

1. Scans every row of `Stadium.bin` for the row whose id (`u16 @4`) equals the requested id. [V]
2. Checks the requested id against the **stadium list** loaded from `data_st_list.bin`. If the id is **not in that list, it falls back to stadium 29** (`0x1d`) instead. [V]
3. Copies the stadium's name (121 bytes) into the screen object: the English name at row offset `+0x81`, or the Japanese name at `+8` for one language setting. [V]

| Finding | Consequence |
|---|---|
| The stadium id is passed as a **single byte** (0 to 255). [V] | A new stadium id must be 255 or less for this reader. **The menu is stricter (2026-12-25): 6 bits, so 63 or less, and 40 stadiums in all** (guest 0x15bdbb0, 0x15bd950, 0x1595b70). The highest id used today is 50. |
| A stadium must be in **both** `Stadium.bin` and `data_st_list.bin`. Without the list entry the game substitutes stadium 29; without the row the name lookup finds nothing (this is the id 48 case: listed, no row). [V] | Adding a stadium means one row, one list id and one `stNNN` asset set (section 3). All three are file edits, none needs a code patch. |
| No fixed array of 28 or 29 stadiums appears in this reader. [V for this function] | The row count is not capped here. |

**The list builder** (Ghidra `0x25cc2a0`, guest `0x15cc2a0`) makes the stadium choice list the menus use:

- `data_st_list.bin` is read as a count followed by that many 32-bit ids (120 bytes today = 1 + 29). It is loaded into a growable vector, so its length has no cap. [V]
- The builder walks every row of `Stadium.bin` and **keeps a stadium only if its id is in that list** (if the list is empty, it keeps all). In one game mode it then adds rows of `Stadium3.bin` (table 113) that are not already there. The result goes into a growable vector and is sorted. [V]
- So `data_st_list.bin` is the **gate**: a stadium with a row but no list id never reaches the choice list, and a list id with no row (id 48) adds nothing. No fixed array of 28 or 29 appears in the builder. [V]

Still not read: the screens that display the list (`EditStadiumSelect`, `HomeStadiumSetting`, `matchMenuStadium`: a scrolling list may still have a slot count in the UI scripts), `StadiumOrder` and `StadiumOrderInConfederation` (no consumer found in the table callers), and the `stNNN` asset loading. The first test to run is cheap: add one stadium row and list id, and see whether the choice screen shows it.

### 4.3 What variant 4 holds ([V] data, merge behaviour [I])

Variant 4 is the only filled variant in the shipped game. Compared with the base tables:

- `Team4.bin`: 32 teams (Japanese, Korean and other AFC clubs), **none of their ids exist in the base**.
- `Competition4.bin`: 1 competition, `AFC_CHAMPIONS_LEAGUE`, not in the base. `CompetitionRegulation4.bin`: 10 stages (ids 15, 16, 3000 to 3007), none in the base. `CompetitionEntry4.bin`: 32 entries for exactly those 32 teams, entry numbers do not clash with the base, 8 groups.
- `CompetitionKind4.bin` and `Country4.bin` are identical to the base tables.
- `Player4.bin`: 948 players; only 8 are byte-identical to a base player, so it is mostly new rows.

So a variant is a self-contained add-on (a whole extra competition with its teams, players and rules), not a patch of base rows. That points to **append, keyed by new ids**. This is read from the data only; the code has not been read, so whether a clashing id replaces a base row is open (section 4.2).

### 4.2 Still open ([?])

| Question | Why it matters | How to find out |
|---|---|---|
| Do the row readers copy into fixed-size arrays (room for 501 teams, 12,333 players, 28 stadiums)? | Replacing a table with more rows could overrun or be cut off. | Follow the readers behind the table set loaders (`FUN_025ed5a0`, `FUN_025a2af0` and their callers). A scan for the constant 1,400 found 30 functions, too many to read blind; start from the readers instead. |
| Is every consumer of the tables dynamic? Sections 4.4 and 4.5: the container has no cap and no fixed row-count arrays were found in 19 of 29 callers (pattern scan, not a full read). The 10 callers that only load a table by index (`0x30` and the set loaders) were not scanned. | A mod adding rows is only safe if no consumer assumes the current counts. | Test: add rows to an empty variant slot and watch for crashes. Read the stadium and menu consumers specifically (menus are not among the table callers). |
| What do the 19 entry types mean, and can the table at `0x29e3080` be extended? | New competitions must use a known type (section 4.5). | Map each type to its competition shape from the data (types 8 to 69) and check the code that uses the slot number. |
| How many stadiums can the menus and the stadium choice show? | A stadium with an asset set and a database row may still not fit a fixed menu. | Follow the stadium choice screens (menu strings found: `EditStadiumSelect`, `HomeStadiumSetting`). |
| Is the number of teams per league fixed in code? | A league with a different team count may break the fixture or table screens. | Read the code that builds fixtures from `CompetitionEntry.bin`. |
| How are the continental competition rules built (groups, qualification, seeding)? | Part may be data in `CompetitionRegulation.bin`, part code. | Compare the regulation rows for the continental cups, then follow their use. |
| What are the edit-data limits (edit teams, players, emblems, kit slots)? | Edit data is the one thing Sidest cannot simply replace. | Parse one edit save once the edit save can be created (see the 2026-11-10 notes in the knowledge file). |
| Do team, stadium and player ids all use the 14-bit id field? | Answered in part: ids carry a 14-bit value plus a variant (section 4.4), so ids must stay below 16,384. Player ids and the 64-bit form are not checked. | Check one player consumer. |

## 5. What this means for 0.3

- **Lift now, by file replacement:** the team list of a competition, which teams exist, player data,
  stadium database rows and the stadium list, competition definitions. All of it goes in the
  `databases`, `teams`, `competitions` and `stadiums` folders once the archive overlay exists.
- **Possibly cheaper than replacing a table:** the empty variant slots (`Team1.bin` to `Team6.bin`
  and the same for other families). If they merge by id, a mod could add rows without touching the base
  table (section 4.2).
- **Lift after a code check:** the number of competitions, stadiums, teams or players above the
  current counts, and anything the menus display in a fixed-size list. A new kind of table is not
  possible without a code patch (139 fixed slots).
- **Not liftable from outside:** edit-data capacity, until the edit format is known.
- The first loader milestone does not depend on any code patch.

## 6. Next steps

1. Layouts of `Team.bin`, `Stadium.bin`, `Competition.bin`, `CompetitionEntry.bin`,
   `CompetitionRegulation.bin` and `CompetitionKind.bin` are decoded in [db-layouts.md](db-layouts.md)
   and checked by `tools/re/db_check.py`. Still open: the rule fields of the regulation, the link from
   an entry's group number to a competition, the stadium-to-asset link, the player id and team link,
   and the player count (the 12,333 rows are inferred, not cross-checked).
2. Section 4.1 is filled from Ghidra. Next: follow the row readers behind the table set loaders and
   settle how variants 1 to 6 merge (section 4.2). The Ghidra helper scripts used (`FindStrings.java`,
   `DumpTableRegistry.java`) live in the project workspace's `scripts/ghidra`, outside this repository.
3. Parse an edit save once creation works, and add its limits.
4. Add a check that unpacks every table the game ships and compares counts with this ledger.
