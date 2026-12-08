// SPDX-License-Identifier: GPL-2.0-or-later
// Settings model of the settings window (launcher/settings_model.c): defaults, the fixed display list,
// clamping, and the saved mode names. Matches the keys in gpu/shim/pes_settings.cpp.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "settings_model.h"

int main(void) {
    /* The display list: 640x480 up to 3840x2160 strictly increasing, then the 21:9 sizes strictly
     * increasing (2560x1080 to 5120x2160). */
    assert(PES_RESOLUTION_COUNT == 13);
    assert(PesResolutions[0].width == 640 && PesResolutions[0].height == 480);
    const int uw = PesResolutionIndex(2560, 1080);
    assert(uw == 9);
    assert(PesResolutions[uw - 1].width == 3840 && PesResolutions[uw - 1].height == 2160);
    assert(PesResolutions[PES_RESOLUTION_COUNT - 1].width == 5120 && PesResolutions[PES_RESOLUTION_COUNT - 1].height == 2160);
    for (int i = 1; i < PES_RESOLUTION_COUNT; ++i) {
        if (i != uw) assert(PesResolutions[i].width > PesResolutions[i - 1].width);
    }
    for (int i = uw; i < PES_RESOLUTION_COUNT; ++i) {
        /* 21:9 (2560x1080 is the marketed 64:27): width/height between 2.3 and 2.4. */
        assert(PesResolutions[i].width * 10 >= PesResolutions[i].height * 23);
        assert(PesResolutions[i].width * 10 <= PesResolutions[i].height * 24);
    }
    assert(PesResolutionIndex(2560, 1440) >= 0 && PesResolutionIndex(3840, 2160) >= 0);
    assert(PesResolutionIndex(3440, 1440) >= 0 && PesResolutionIndex(3840, 1600) >= 0);

    /* Defaults: windowed, 1920x1080, high quality, vsync on (PS4 default), 60 in game, 30 replays. */
    PesDisplaySettings d = PesDisplayDefaults();
    assert(d.display_mode == PES_MODE_WINDOWED);
    assert(PesResolutions[d.resolution].width == 1920);
    assert(d.quality == PES_QUALITY_HIGH && d.vsync == 1 && d.fps_ingame == 60 && d.fps_replay == 30);
    assert(d.audio_buffer == 1);
    /* PS4 native blur; upscaler off with the Quality preset ready; frame generation off (opt-in). */
    assert(d.motion_blur == 100 && d.upscaler == PES_UPSCALER_OFF && d.preset == PES_PRESET_QUALITY && d.frame_gen == 0);

    /* Clamping: bad values fall back to the default for that field; good values stay. */
    PesDisplaySettings bad = {9, 99, 7, 5, 45, 12, 0, 40, 7, 9, 3};
    PesDisplaySettings c = PesDisplayClamp(bad);
    assert(c.display_mode == PES_MODE_WINDOWED);
    assert(c.resolution == d.resolution);
    assert(c.quality == PES_QUALITY_HIGH);
    assert(c.vsync == 1);
    assert(c.fps_ingame == 60 && c.fps_replay == 30);
    PesDisplaySettings fast = PesDisplayDefaults();
    fast.fps_ingame = 120; /* not offered: falls back to 60 */
    fast.fps_replay = 120;
    fast = PesDisplayClamp(fast);
    assert(fast.fps_ingame == 60 && fast.fps_replay == 30); /* 30 or 60 only */
    assert(c.audio_buffer == 1);
    assert(c.motion_blur == 100 && c.upscaler == PES_UPSCALER_OFF && c.preset == PES_PRESET_QUALITY && c.frame_gen == 1);
    PesDisplaySettings good = {PES_MODE_FULLSCREEN, 12, PES_QUALITY_LOW, 0, 30, 30, 8, 75, PES_UPSCALER_DLSS,
                               PES_PRESET_NATIVE_AA, 1}; /* cutscenes: 30 only */
    PesDisplaySettings kept = PesDisplayClamp(good);
    assert(memcmp(&kept, &good, sizeof(good)) == 0);

    assert(PesMotionBlurSteps[4] == 100);
    /* Lookups. */
    assert(PesResolutionIndex(800, 600) == 1);
    assert(PesResolutionIndex(3840, 1080) == -1); /* 32:9: in-game menu only */
    for (int i = 0; i < PES_UPSCALER_COUNT; ++i) assert(PesUpscalerIndex(PesUpscalerName(i)) == i);
    assert(strcmp(PesUpscalerName(PES_UPSCALER_FSR3), "fsr3") == 0 && strcmp(PesUpscalerName(99), "off") == 0);
    assert(PesUpscalerIndex("xess") == -1);
    assert(strcmp(PesDisplayModeName(PES_MODE_WINDOWED), "windowed") == 0);
    assert(strcmp(PesDisplayModeName(PES_MODE_BORDERLESS), "borderless") == 0);
    assert(strcmp(PesDisplayModeName(PES_MODE_FULLSCREEN), "fullscreen") == 0);

    printf("PASS: settings model: display list with 1440p, 4K and 21:9, defaults, upscaler names, clamping, mode names\n");
    return 0;
}
