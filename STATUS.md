<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Status

| Milestone | State |
|---|---|
| M0 evidence baseline | done |
| M1 skeleton: import, licence audit, build repair, renames, inventory, publish guard, docs | done |
| M2 loader parity | closed |
| M3 runtime parity | closed |
| M4 title and menu drawn | closed |
| M5 live match | closed |
| M6 kickoff | provisional pass: no post-kickoff fault in any run, two full matches played; the formal 3-of-3 run criterion is still open |
| M6.5a launcher and settings app | done, with three checks still needing the owner: starting a match from the launcher alone (the preparation chain itself is verified), a keyboard or pad rebind taking effect in a match, and the settings window's look on a high-DPI screen |
| M6.5b audio level | closed |
| M6.5c FSR 4 and DLSS, graphics sliders | upscalers done in 0.2: FSR 3.1, FSR 4 v07 (INT8), TAA, DLSS (player supplies the DLL), FSR 3.1 frame generation (opt-in) |
| M7 publish | done: 0.1.0 and 0.2.0 (2026-12-09) published as Windows zips from the `release` branch (`scripts/make_release.py`) |

## Open after 0.2

1. Frame generation artefacts: patches of crowd seem to float on the FSR 3.1 Quality preset only (not Balanced). Suspected: depth or motion input that does not match at the 1280x720 render size. Needs a run on Quality with frame generation on.
2. Crash dumps on graphics driver crashes are written but stay 0 bytes, so those crashes cannot be diagnosed from a report.
3. Performance item 7 (spinlock): a small gain; gameplay already holds 60 FPS.
4. Integrated GPU: run again after the driver update.
5. FSR 4 profiling edits in the `gpu/third_party/fsr-vulkan` submodule are uncommitted: keep or discard.
6. Frame generation pauses itself on GPUs that throttle under heat (the late-frame guard working, not a bug).

Shelved by owner choice: the 4096x2048 texture uploaded every frame (1.4 to 2.2 ms of GPU time), and shader compile hitches (normal behaviour).

Not included in any release by licence: NVIDIA's `nvngx_dlss.dll` (players add the latest 310.x) and the FSR 4.1.1 files. DLSS Frame Generation is not integrated (RTX 40/50, Streamline and Reflex).

## Deferred

- H-21: a comparison of the shadPS4-derived renderer against upstream b4e7ae7 needs a network fetch; not done, deferred by the owner (D2). No document for it exists yet.
- S-1 networked clone test: deferred with H-21 (D2).
- D3: the checked-in game-derived table `gpu/shim/pes_gnm_table.inc` was deleted in T5 (U-4). The generated table lives in the git-ignored `src/title/generated/`.
- C7b (GNM hook binding census) is N/A on the Windows build: `gpu/CMakeLists.txt` excludes `pes_gnm_hooks.cpp` (and the other Linux-only diagnostics) under WIN32.
- The in-game settings overlay `gpu/shim/pes_overlay.cpp` is wired into several parts of the runtime and is kept.

Done since: the memory callback race in `gpu/shim/pesgpu.cpp` was fixed at M4.
