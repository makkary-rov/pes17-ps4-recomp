/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Settings model for the settings window (M6.5a): the values the Display tab edits, their allowed
 * sets and their clamping. Plain C with no Windows calls, so it is tested on every platform.
 * Keys and meanings match gpu/shim/pes_settings.cpp (display_mode, vsync, fps_ingame, fps_replay,
 * quality, audio_buffer, output_res, upscaler, preset, frame_gen). */
#ifndef PES_LAUNCHER_SETTINGS_MODEL_H
#define PES_LAUNCHER_SETTINGS_MODEL_H

enum PesDisplayMode { PES_MODE_WINDOWED = 0, PES_MODE_BORDERLESS = 1, PES_MODE_FULLSCREEN = 2 };
enum PesQuality { PES_QUALITY_LOW = 0, PES_QUALITY_MEDIUM = 1, PES_QUALITY_HIGH = 2 };

typedef struct {
    int display_mode;    /* enum PesDisplayMode */
    int resolution;      /* index into PesResolutions */
    int quality;         /* enum PesQuality: saved only, no effect yet */
    int vsync;           /* 0 or 1; on by default (PS4 default) */
    int fps_ingame;      /* gameplay and menus: 30 or 60 */
    int fps_replay;      /* cutscenes: 30 or 60 (key fps_replay) */
    int audio_buffer;    /* 1..8: saved only, no effect yet */
    int motion_blur;     /* percent: 0 (OFF), 25, 50, 75 or 100 (FULL) */
    int upscaler;        /* enum PesUpscaler (the game's numbers) */
    int preset;          /* enum PesPreset (the game's numbers) */
    int frame_gen;       /* frame generation on (1) or off (0); needs an upscaler */
} PesDisplaySettings;

/* The game's upscalers (pes_settings.h Upscaler), in its order; saved by name (PesUpscalerName). */
enum PesUpscaler { PES_UPSCALER_OFF = 0, PES_UPSCALER_FSR3 = 1, PES_UPSCALER_FSR4 = 2, PES_UPSCALER_FSR411 = 3,
                   PES_UPSCALER_TAA = 4, PES_UPSCALER_DLSS = 5, PES_UPSCALER_COUNT = 6 };
/* The game's presets (pes_settings.h Preset), in its order; saved as the number. */
enum PesPreset { PES_PRESET_NATIVE_AA = 0, PES_PRESET_QUALITY = 1, PES_PRESET_BALANCED = 2, PES_PRESET_PERFORMANCE = 3,
                 PES_PRESET_ULTRA_PERFORMANCE = 4, PES_PRESET_COUNT = 5 };
#define PES_MOTION_BLUR_COUNT 5
extern const int PesMotionBlurSteps[PES_MOTION_BLUR_COUNT];

/* The display list: 640x480 up to 3840x2160 (16:9 and 4:3, in size order), then the 21:9 ultrawide
 * sizes in size order. Every entry is an output size the game renders (pes_settings.h OutputWidths). */
typedef struct { int width, height; const char *label; } PesResolution;
#define PES_RESOLUTION_COUNT 13
extern const PesResolution PesResolutions[PES_RESOLUTION_COUNT];

/* The default values for a new settings file. */
PesDisplaySettings PesDisplayDefaults(void);

/* Clamps every field to its allowed set; invalid values fall back to the default for that field. */
PesDisplaySettings PesDisplayClamp(PesDisplaySettings s);

/* Index of the resolution with this size, or -1. */
int PesResolutionIndex(int width, int height);

/* The upscaler's name as saved in pes17recomp.ini ("off", "fsr3", "fsr4", "fsr411", "taa", "dlss"),
 * and its index from a name (-1 if unknown). */
const char *PesUpscalerName(int upscaler);
int PesUpscalerIndex(const char *name);

/* Text for a display mode, as saved in pes17recomp.ini: "windowed", "borderless" or "fullscreen". */
const char *PesDisplayModeName(int mode);

#endif
