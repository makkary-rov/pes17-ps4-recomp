/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "settings_model.h"
#include <string.h>

const PesResolution PesResolutions[PES_RESOLUTION_COUNT] = {
    {640, 480, "(640x480) 4:3"},   {800, 600, "(800x600) 4:3"},   {1024, 768, "(1024x768) 4:3"},
    {1280, 720, "(1280x720) 16:9"}, {1366, 768, "(1366x768) 16:9"}, {1600, 900, "(1600x900) 16:9"},
    {1920, 1080, "(1920x1080) 16:9"}, {2560, 1440, "(2560x1440) 16:9"}, {3840, 2160, "(3840x2160) 16:9 4K"},
    {2560, 1080, "(2560x1080) 21:9"}, {3440, 1440, "(3440x1440) 21:9"}, {3840, 1600, "(3840x1600) 21:9"},
    {5120, 2160, "(5120x2160) 21:9"},
};

static const char *const kUpscalerNames[PES_UPSCALER_COUNT] = {"off", "fsr3", "fsr4", "fsr411", "taa", "dlss"};

const int PesMotionBlurSteps[PES_MOTION_BLUR_COUNT] = {0, 25, 50, 75, 100};

PesDisplaySettings PesDisplayDefaults(void) {
    PesDisplaySettings s;
    s.display_mode = PES_MODE_WINDOWED;
    s.resolution = PesResolutionIndex(1920, 1080);
    s.quality = PES_QUALITY_HIGH;
    s.vsync = 1;
    s.fps_ingame = 60;
    s.fps_replay = 30;
    s.audio_buffer = 1;
    s.motion_blur = 100; /* FULL: the PS4 native setting */
    s.upscaler = PES_UPSCALER_OFF;
    s.preset = PES_PRESET_QUALITY;
    s.frame_gen = 0;
    return s;
}

static int InRange(int v, int lo, int hi) { return v >= lo && v <= hi; }

PesDisplaySettings PesDisplayClamp(PesDisplaySettings s) {
    const PesDisplaySettings d = PesDisplayDefaults();
    if (!InRange(s.display_mode, PES_MODE_WINDOWED, PES_MODE_FULLSCREEN)) s.display_mode = d.display_mode;
    if (!InRange(s.resolution, 0, PES_RESOLUTION_COUNT - 1)) s.resolution = d.resolution;
    if (!InRange(s.quality, PES_QUALITY_LOW, PES_QUALITY_HIGH)) s.quality = d.quality;
    s.vsync = s.vsync ? 1 : 0;
    if (s.fps_ingame != 60 && s.fps_ingame != 30) s.fps_ingame = d.fps_ingame;
    s.fps_replay = 30; /* cutscenes: the game's own 30 FPS only (faster ran them fast) */
    if (!InRange(s.audio_buffer, 1, 8)) s.audio_buffer = d.audio_buffer;
    if (s.motion_blur != 0 && s.motion_blur != 25 && s.motion_blur != 50 && s.motion_blur != 75 && s.motion_blur != 100) s.motion_blur = d.motion_blur;
    if (!InRange(s.upscaler, PES_UPSCALER_OFF, PES_UPSCALER_COUNT - 1)) s.upscaler = d.upscaler;
    if (!InRange(s.preset, PES_PRESET_NATIVE_AA, PES_PRESET_COUNT - 1)) s.preset = d.preset;
    s.frame_gen = s.frame_gen ? 1 : 0;
    return s;
}

int PesResolutionIndex(int width, int height) {
    for (int i = 0; i < PES_RESOLUTION_COUNT; ++i) {
        if (PesResolutions[i].width == width && PesResolutions[i].height == height) return i;
    }
    return -1;
}

const char *PesUpscalerName(int upscaler) {
    return kUpscalerNames[InRange(upscaler, 0, PES_UPSCALER_COUNT - 1) ? upscaler : PES_UPSCALER_OFF];
}

int PesUpscalerIndex(const char *name) {
    for (int i = 0; i < PES_UPSCALER_COUNT; ++i) {
        if (!strcmp(kUpscalerNames[i], name)) return i;
    }
    return -1;
}

const char *PesDisplayModeName(int mode) {
    switch (mode) {
    case PES_MODE_BORDERLESS: return "borderless";
    case PES_MODE_FULLSCREEN: return "fullscreen";
    default: return "windowed";
    }
}
