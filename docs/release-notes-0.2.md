# 2017RECOMP 0.2.0

Upscaling, frame generation, more output sizes and a faster, steadier renderer.

## New

- **Upscalers:** FSR 3.1, FSR 4 (INT8), TAA, and DLSS with your own DLL. Presets are Native AA, Quality, Balanced, Performance and Ultra Performance. Pick them in the settings window (Display tab) or in the in-game menu.
- **Frame generation (opt-in):** FSR 3.1 frame generation, about twice the shown frame rate when the GPU has room. It needs an upscaler. When real frames start running late (a busy or hot GPU), it pauses itself and tries again later, so the game never drops into slow motion.
- **Output resolutions:** 2560x1440 and 3840x2160 (4K), plus 21:9 ultrawide: 2560x1080, 3440x1440, 3840x1600 and 5120x2160. These are real render sizes, not window scaling.
- **Settings window:** a new Upscaling group with Upscaler, Preset and Frame generation.

## DLSS: bring your own DLL

NVIDIA's licence does not allow the DLSS DLL in a GPL release, so it is not in the zip.

1. Get the latest 310.x `nvngx_dlss.dll` (tested with 310.9.16; NVIDIA's DLSS repository on GitHub has it under `lib/Windows_x86_64/rel/`).
2. Put it next to `pes17recomp.exe`.
3. Choose DLSS in the settings window. In the in-game menu, model K (transformer) looks best.

DLSS needs an NVIDIA RTX GPU. On RTX 20 and 30 cards, model K costs more GPU time than FSR 3.1; Balanced or Performance is the better fit there. Without the DLL, the game uses FSR 3.1.

## FSR 4

The FSR 4 v07 model files are included in `fsr4_shaders\` (MIT licence, `fsr4_shaders\LICENSE-FSR4-v07.txt`). FSR 4 needs a GPU with INT8 dot-product support. It covers outputs up to 3840x2160; at 5120x2160, and on GPUs without that support, the game uses FSR 3.1.

FSR 4.1.1 is listed but its files are not included (AMD's licence). Without them, the game uses FSR 3.1.

## Fixes and performance

- The texture cache follows the driver's memory budget, so long sessions keep fewer textures and stutter less.
- It reuses images the game has not changed, instead of hashing them again.
- Swapchain and crash fixes.
- Upscaler fixes: jittered screen-space passes, reversed-Z depth and object motion; shadow flicker fixed.
- GPU selection (`gpu=` in `pes17recomp.ini`).

## Known limits

- Frame generation on the Quality preset can show small floating patches in crowds; Balanced does not.
- On laptops that throttle under heat, frame generation may pause soon after it starts. That is the guard working.
- Occasional start-up crashes and a graphics driver reset on some NVIDIA setups are still open.

## Licences

The zip as a whole is GPL-3.0-or-later (the bundled FFmpeg build); the project's own code is GPL-2.0-or-later. See `NOTICE-RELEASE.txt` in the zip.
