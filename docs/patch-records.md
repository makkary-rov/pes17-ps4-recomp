<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Patch records

Each game-specific patch has one record. Records use new names only ("upstream title" for the game).
This file holds the template and the records (no title patch table is active).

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

## Patch engine and observer (src/runtime_patch.h)

`pes_patch_apply` applies an entry only if the SHA-256 of the original bytes at its offset matches the
record; otherwise the entry is refused, logged (`PES_TRACE=patch`) and changes nothing. The table is data
and starts empty: no patch is applied until its record above is approved and a test fails without it.
`pes_observer_sample` is the read-only state observer (`PES_TRACE=title`); it cannot write guest memory.
Trace subsystems: `PES_TRACE=loader,file,gpu,title,kernel,patch` (default off, read once at startup,
per-subsystem cap `PES_TRACE_CAP`, output `PES_TRACE_FILE`); `-DPES_NO_TRACE` compiles it out.

## Mapping rule (not a patch): PT_SCE_RELRO is writable

`scripts/prepare.py` `segment_flags()` maps PT_SCE_RELRO load segments read-write although their
header says read-only. No guest byte changes. Evidence: a JobGraph worker wrote into the segment at run
time and faulted while it was mapped read-only; the console therefore maps it writable. Test:
`tests/test_segment_flags.py`.
