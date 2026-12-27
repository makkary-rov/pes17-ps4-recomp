<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Patch records

Each game-specific patch has one record. Records use new names only ("upstream title" for the game).
This file holds the template and the records. P-005 to P-008 (stadiums) are active.

| Field | Content |
|---|---|
| ID | P-xxx, ledger row ID |
| Guest address / range | e.g. 0x22d8bb3, length |
| Function | FUN_xxxxxxxx and role as understood |
| Original-bytes hash | SHA-256 of the original bytes (patch applied only if it matches; otherwise refuse and log) |
| Change | new bytes / HLE behaviour |
| Why (evidence) | dump name (private) + our summary; log line; what the PS4 would have done |
| Root cause or workaround | if workaround: the root-cause task ID |
| Test | harness scenario and pass condition |
| Status | proposed / approved (QA) / removed |

## P-001: file-read error trap (workaround)

| Field | Content |
|---|---|
| ID | P-001 |
| Guest address / range | 0x156b087, 11 bytes |
| Function | FUN_0256ad80 (Ghidra 0x256ad80): CRI file-read completion handler |
| Original-bytes hash | eb3846bcba3e5f9b9c7e2d017bb9b445cb9e84fa567fe292543e0f3a064b6e11 (the original bytes are not recorded here: decision D6) |
| Change | 11 x `90` (NOP) |
| Why (evidence) | The handler logs a file-read error when the loader status is not the expected one, then performs a deliberate invalid write. A file trace showed that the read before the fault was an entry past the end of a truncated local game archive. |
| Root cause or workaround | Workaround. The root cause was a truncated local game archive (game data, not the runtime). |
| Test | The patch engine's tests (`tests/test_title_infra.c`) cover matching, applying and refusing other bytes with synthetic data; the row-specific test was removed with the row. |
| Status | removed 2026-11-18: an intact archive was restored. Thread dumps also showed the NOP only turned the crash into a hang. |

## P-004: room for more than 32 songs

| Field | Content |
|---|---|
| ID | P-004 |
| Guest address / range | 13 bytes (first instructions) at each of: wrapped 0x155adb0 (playlist loader), 0x13c5310 and 0x12c8ab0 (song queues), 0xcb16b0 (soundtrack screen), 0xcb26b0 (its save); replaced 0x155b040, 0x155b0d0, 0x155b170, 0x155b1f0, 0x155b2a0, 0x155b310, 0x155b3f0, 0x155b470, 0x155b550, 0x155b6a0, 0x155b790, 0x155b960 (the readers of the song table and the two lists) |
| Function | FUN_0255adb0 reads `common/sound/menu/playlist/Playlist.xml` into a table of 32 songs of 0xD4 bytes (guest 0x4A94C50) and two lists of 32 ids (0x4A966D0); `Num`/`NumContents` above 32 are ignored |
| Original-bytes hash | c91feb24620ab63f9abfdf8ae09c4e6e5d54a5d8621cfc88ea747cdc6ad5d618 (the 13-byte prologue shared by all but two); 612e494a4ab6666b2b09eb3bb081b6141f2b4eed016929ec4a0fbf9426f42756 (0x155b170); 3b1ed40f2ca2dcc291ede8f59da8f5e61cf01076f1f8d0c739715d82af6907be (0x155b2a0) |
| Change | After the loader, the table and lists are copied into native ones of 64 and the MP3s of `Sidest/music` appended (guest count at 0x4A94C40 = the total; the guest table is left as read). The twelve readers are native functions with the same results over the bigger table, the same guest lock and state; the data-pack test (0x155b170) never answers yes for an MP3. Before the queues and the screen read the match state's saved choice (+0x15399, 64 names of 32 bytes per list, counts at +0x16399, +0x14d10 = there is one), MP3s not in it and not unticked are added and vanished ones dropped; the screen's save records which MP3s were unticked. The game's cue lookup by name (0x1efb130) writes 0x48 bytes; the replacements give it that much. The wrapped functions run their 13 bytes (pushes and a move) from a trampoline and jump back. Applied only if Sidest/music has songs and all 17 hashes match. |
| Why (evidence) | Existing Ghidra project (read-only; out/ghidra/music-funcs*.txt, music-xrefs*.txt): the 32 is only this table's size. The saved choice holds 64 names per list, the music player's queue 128 (0x1559e30) and the soundtrack screen 128, so 64 per list needs no save change. |
| Root cause or workaround | Extension for mods (a fixed limit of the game). |
| Test | `test_list` and `test_patch` in `tests/test_music.c`: 64 songs through every replaced reader with a fake image, the saved choice and unticking, the jumps and trampolines, and another build refused. The test runs under AddressSanitizer and its lookup writes 0x48 bytes like the game's. |
| Status | proposed 2026-12-23. First run crashed (two dumps, guest 0x1553c60: rbx overwritten after 0x155b6a0, because the lookup had a 64-byte buffer); fixed the same day; the user confirmed 2026-12-24 that an added MP3 plays in the game. Highlight start and the ticking of new songs not reported yet |

## P-005: room for larger stadiums

| Field | Content |
|---|---|
| ID | P-005 |
| Guest address / range | 0x157393e, 0x1573acd, 0x1573fa0, 5 bytes each |
| Function | FUN_02573900 and FUN_02573f80 allocate the block that a stadium archive (`stNNN.cpk`) is read into; FUN_02573a10 reads it, with the size as limit |
| Original-bytes hash | 33af65d7a571c196d0eb01137bc8030a4593f329cb5ae9b6743233c378dd6141 (the two allocations); b483430368723ed60b5b741c5d4ebee0b2b6f2b6a56ef4abefe47f82cb0fadaf (the read) |
| Change | The size, 190 MiB, becomes that of the largest stadium archive Sidest serves, rounded up to 1 MiB, at most 512 MiB. All three or none. The loader's memory pool (5056 MiB) grows by the same amount. Without a larger stadium nothing changes. |
| Why (evidence) | 16 of Football Life's own stadiums and 7 of 13 packs are larger, up to 379.5 MiB. The game takes the block at the start, as an allocation of its own (199.1 MiB with a 198.9 MiB stadium installed); at the menu the pool was used up to 4007 MiB (`PES_TRACE=kernel`, 2026-12-25). |
| Root cause or workaround | Root cause (a fixed limit of the game). |
| Test | `test_stadium_block` in `tests/test_title_infra.c`, the largest-stadium check in `tests/test_sidest.c`, the pool size in `tests/test_runtime.c`; the game reaches its menu with the larger block. |
| Status | active 2026-12-27: matches in the unconverted Camp Nou and Allianz Arena confirmed by the user |

## P-006: textures of PES 2021 as they are

| Field | Content |
|---|---|
| ID | P-006 |
| Guest address / range | 33 places, listed with their hashes in `src/title/cusa04957_textures.h`: the unpacking job 0x1a8ec40 (792 bytes), the header check 0x1c21ad0 (26), two reads of a chunk's size 0x1a4671b (5) and 0x1a46c0a (6), the mip loop 0x1c21f46 (88), three tables by file format (0x2972698, 0x2972734, 0x29727c4), sixteen tables and eight constants by internal code (0x29758a0 to 0x2975a80; 0x1ab0dfa to 0x1ab588e), one table by block size (0x2975a08) |
| Function | FUN_02a8ec40 unpacks texture chunks on the job threads; FUN_02c21ad0 checks for `FTEX` at every open; FUN_02a46180 queues the chunks; FUN_02c21bb0 unpacks a mip at once; FUN_02a442d0, FUN_02a45c80 and FUN_02a4a420 turn the file's format into an internal code; FUN_02ab09c0, 19a0, 2a00, 3570, 43b0, 49c0, 5290 and 5650 turn that into the graphics chip's |
| Original-bytes hash | in the header file, one per place; all are checked before any is changed |
| Change | (1) Internal code 0x4003 becomes BC7 (0xfac029, sRGB 0xfac929); the header check turns format 11 into 5, which has that code. (2) Code 0x4005, empty in every table, becomes BC5 with x in alpha and y in green (0x869027); format 9 gets it. (3) A chunk size of 0 means 64 KiB. (4) The job and the mip loop are native functions with a 64 KiB buffer; a chunk that is not zlib data and as long as its content is copied. The machine code pieces sit in the place of the old job. Applied only when Sidest has files. |
| Why (evidence) | Football Life's Camp Nou has 1,625 chunks of 64 KiB (size field 0) and 110 above 16 KiB, this game's none; the loops subtract the size until nothing is left, so 0 never ends, and the job unpacks into a 16 KiB buffer (an earlier crash at 0x1a8ec40). BC7 has no internal code. Formats 5 to 10 occur in none of this game's textures sampled (stadiums, players, menus). |
| Root cause or workaround | Extension for mods. |
| Test | `tests/test_textures.c`: chunks of all three kinds, the job with and without rows, damaged data, and the machine code itself run in a made-up image (header check, sizes, formats 9 and 11, all eight places), another build refused. All 33 hashes match the real program (dry start). |
| Status | active 2026-12-27: matches in the unconverted Camp Nou and Allianz Arena confirmed by the user |

## P-007: room for larger scenes around a stadium

| Field | Content |
|---|---|
| ID | P-007 |
| Guest address / range | 0x2990580, 16 bytes |
| Function | FUN_02cab320 (Ghidra 0x2cab320) loads it: number and size of the blocks of `LargeGameBlockGroup` (5 of 28 MiB) and `MediumGameBlockGroup` (17 of 6 MiB) |
| Original-bytes hash | 0022a706a569eae5e87e914c5a947ed89d119e17f5c59796da19647476f9fc71 |
| Change | The fourth number, the size of a medium block, becomes what the largest scene package (`.fpkd` under `fixdemoobj/`) Sidest serves needs: its size plus 1 KiB for each thing in it, rounded up to 1 MiB, at most 24 MiB. The other three stay. The loader's memory pool grows by 17 times the difference. Without a larger scene nothing changes. |
| Why (evidence) | The game builds the things of a package in the same block. When it is full, the allocation gives 0, which guest 0xffd77 writes to: two identical crashes in day matches at the Allianz Arena (dumps of 2026-12-27), whose surroundings have 6,799 things in 2,722,544 bytes since the copies are written (block size in the dump: 0x600000). This game's largest, Camp Nou's with 5,156 things in 2,073,296 bytes, fits, so a thing takes at most 818 bytes. |
| Root cause or workaround | Root cause (a fixed limit of the game). |
| Test | `test_scene_blocks` in `tests/test_title_infra.c`, `test_scene_room` in `tests/test_sidest_later.c`; both fail with the size left as it was or the things not counted. In the game: 9,684,720 bytes needed, blocks of 10 MiB, and matches at the Allianz Arena run by night and by day. |
| Status | active 2026-12-27 (day match confirmed by the user) |

## P-008: a stadium is read again when its add-ons change

| Field | Content |
|---|---|
| ID | P-008 |
| Guest address / range | 0x1573a10, 13 bytes (pushes and a move) |
| Function | FUN_02573a10 loads a stadium's archive (`stNNN.cpk`) for a match, unless it is the one already loaded (id at +8 of its object) |
| Original-bytes hash | c91feb24620ab63f9abfdf8ae09c4e6e5d54a5d8621cfc88ea747cdc6ad5d618 |
| Change | A native function runs first. When the same stadium is asked for and Sidest would now choose other files of its `AddOn` folder (`sidest_stadium_changed`), it closes the loaded archive with the game's own functions, in the order the game uses for a change of stadium (path 0x1573b40, close 0x1572030, text freed 0x2b79e0), and sets the id to 0x7fffffff (none). Then the game's function goes on. In every other case nothing differs. Applied only when an installed stadium has add-ons. |
| Why (evidence) | Existing Ghidra project (read-only; out/ghidra/reload.txt): the comparison at 0x1573a3e skips the load. A pack's add-ons depend on competition, season, time and weather, so the second of two matches in one stadium would show the first one's. The match is read (no guest byte changes) from the setup block at +0x52740 of the object at +0x58 of the game state (global 0x4a9ac80): competition +2, stage +8, stadium, time, weather, season +0x64 to +0x70 (FUN_025a5900). |
| Root cause or workaround | Extension for mods: the game's own stadiums do not depend on the match. |
| Test | `test_stadium_match` in `tests/test_title_infra.c` runs the patched function: first load, same again, same with other add-ons (closed, then loaded), another stadium, another build refused, and the match read from a fake setup; without the patch the changed stadium is not loaded again. `test_addon_choice` in `tests/test_sidest_later.c`: the choice and when it counts as changed. |
| Status | proposed 2026-12-27, not seen in a match yet |

## Patch engine and observer (src/runtime_patch.h)

`pes_patch_apply` applies an entry only if the SHA-256 of the original bytes at its offset matches the
record; otherwise the entry is refused, logged (`PES_TRACE=patch`) and changes nothing. No patch is
applied until its record above exists and a test fails without it.
`pes_observer_sample` is the read-only state observer (`PES_TRACE=title`); it cannot write guest memory.
Trace subsystems: `PES_TRACE=loader,file,gpu,title,kernel,patch` (default off, read once at startup,
per-subsystem cap `PES_TRACE_CAP`, output `PES_TRACE_FILE`); `-DPES_NO_TRACE` compiles it out.

## Mapping rule (not a patch): PT_SCE_RELRO is writable

`scripts/prepare.py` `segment_flags()` maps PT_SCE_RELRO load segments read-write although their
header says read-only. No guest byte changes. Evidence: a JobGraph worker wrote into the segment at run
time and faulted while it was mapped read-only; the console therefore maps it writable. Test:
`tests/test_segment_flags.py`.
