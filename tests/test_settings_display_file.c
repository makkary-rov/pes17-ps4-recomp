// SPDX-License-Identifier: GPL-2.0-or-later
// The Display tab's settings in the settings file (launcher/settings_display_ini.c): the values are written
// as the game reads them, read back as the window shows them, an output size the window cannot show
// (32:9) is kept, and other lines stay.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "settings_display_ini.h"
#include "settings_ini.h"
#include "settings_model.h"

static char *ReadFile(const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    assert(buf);
    assert(fread(buf, 1, (size_t)n, f) == (size_t)n);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

static void WriteFile(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    assert(f);
    fputs(text, f);
    fclose(f);
}

static int Same(PesDisplaySettings a, PesDisplaySettings b) {
    return a.display_mode == b.display_mode && a.resolution == b.resolution && a.quality == b.quality &&
           a.vsync == b.vsync && a.fps_ingame == b.fps_ingame && a.fps_replay == b.fps_replay &&
           a.audio_buffer == b.audio_buffer && a.motion_blur == b.motion_blur &&
           a.upscaler == b.upscaler && a.preset == b.preset && a.frame_gen == b.frame_gen;
}

int main(void) {
    const char *path = "test_settings_display_file.ini";
    remove(path);

    /* A new file: the defaults are written, and read back unchanged. */
    PesDisplaySettings s = PesDisplayDefaults();
    assert(PesIniSaveDisplay(path, s) == 1);
    PesDisplaySettings back = PesDisplayDefaults();
    back.display_mode = PES_MODE_FULLSCREEN;
    assert(PesIniLoadDisplay(path, &back) == 1);
    assert(Same(back, PesDisplayDefaults()));

    /* The lines the game reads: display mode, fullscreen (its old key), size, vsync, frame rates, quality,
     * motion blur, upscaler (off by default), preset (Quality = 1 in the game's numbers), frame_gen (off). */
    char *text = ReadFile(path);
    assert(strstr(text, "display_mode=windowed\n") != NULL);
    assert(strstr(text, "fullscreen=0\n") != NULL);
    assert(strstr(text, "output_res=1920x1080\n") != NULL);
    assert(strstr(text, "vsync=1\n") != NULL);
    assert(strstr(text, "fps_ingame=60\n") != NULL);
    assert(strstr(text, "fps_replay=30\n") != NULL);
    assert(strstr(text, "quality=high\n") != NULL);
    assert(strstr(text, "effect_motion_blur=1\n") != NULL);
    assert(strstr(text, "motion_blur=100\n") != NULL);
    assert(strstr(text, "upscaler=off\n") != NULL);
    assert(strstr(text, "preset=1\n") != NULL);
    assert(strstr(text, "frame_gen=0\n") != NULL);
    free(text);

    /* Every choice round-trips: borderless at 1280x720, vsync off, 30 fps in game, low quality, motion
     * blur 50%, FSR 3.1 in Performance mode with frame generation. */
    s.display_mode = PES_MODE_BORDERLESS;
    s.resolution = PesResolutionIndex(1280, 720);
    s.vsync = 0;
    s.fps_ingame = 30;
    s.fps_replay = 30;
    s.quality = PES_QUALITY_LOW;
    s.motion_blur = 50;
    s.upscaler = PES_UPSCALER_FSR3;
    s.preset = PES_PRESET_PERFORMANCE;
    s.frame_gen = 1;
    assert(PesIniSaveDisplay(path, s) == 1);
    text = ReadFile(path);
    assert(strstr(text, "display_mode=borderless\n") != NULL);
    assert(strstr(text, "fullscreen=1\n") != NULL);
    assert(strstr(text, "output_res=1280x720\n") != NULL);
    assert(strstr(text, "vsync=0\n") != NULL);
    assert(strstr(text, "fps_ingame=30\n") != NULL);
    assert(strstr(text, "quality=low\n") != NULL);
    assert(strstr(text, "effect_motion_blur=1\n") != NULL);   /* 50% is not off */
    assert(strstr(text, "motion_blur=50\n") != NULL);
    assert(strstr(text, "upscaler=fsr3\n") != NULL);
    assert(strstr(text, "preset=3\n") != NULL);                /* Performance = 3 in the game */
    assert(strstr(text, "frame_gen=1\n") != NULL);
    free(text);
    PesDisplaySettings got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1);
    assert(Same(got, s));

    /* Upscaler off: frame generation is saved off (it needs an upscaler); the preset is kept. */
    s.upscaler = PES_UPSCALER_OFF;
    assert(PesIniSaveDisplay(path, s) == 1);
    text = ReadFile(path);
    assert(strstr(text, "upscaler=off\n") != NULL);
    assert(strstr(text, "preset=3\n") != NULL);
    assert(strstr(text, "frame_gen=0\n") != NULL);
    free(text);
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1);
    assert(got.upscaler == PES_UPSCALER_OFF && got.preset == PES_PRESET_PERFORMANCE && got.frame_gen == 0);

    /* Every upscaler and preset of the in-game menu round-trips by its saved name and number. */
    for (int u = 0; u < PES_UPSCALER_COUNT; ++u) {
        for (int p = 0; p < PES_PRESET_COUNT; ++p) {
            s.upscaler = u;
            s.preset = p;
            assert(PesIniSaveDisplay(path, s) == 1);
            got = PesDisplayDefaults();
            assert(PesIniLoadDisplay(path, &got) == 1 && got.upscaler == u && got.preset == p);
        }
    }

    /* Written by the in-game menu: read as it is, and other lines stay. */
    WriteFile(path, "# menu\nupscaler=fsr4\npreset=4\nframe_gen=1\n");
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1);
    assert(got.upscaler == PES_UPSCALER_FSR4 && got.preset == PES_PRESET_ULTRA_PERFORMANCE && got.frame_gen == 1);
    assert(PesIniSaveDisplay(path, got) == 1);
    text = ReadFile(path);
    assert(strstr(text, "upscaler=fsr4\n") != NULL && strstr(text, "frame_gen=1\n") != NULL);
    assert(strstr(text, "# menu\n") == text);
    free(text);
    /* An unknown upscaler or preset keeps the default. */
    WriteFile(path, "upscaler=xess\npreset=9\n");
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1);
    assert(got.upscaler == PES_UPSCALER_OFF && got.preset == PES_PRESET_QUALITY);

    /* The new sizes are written as the game reads them (4K, 21:9) and read back. */
    got = PesDisplayDefaults();
    got.resolution = PesResolutionIndex(3840, 2160);
    assert(PesIniSaveDisplay(path, got) == 1);
    text = ReadFile(path);
    assert(strstr(text, "output_res=3840x2160\n") != NULL);
    free(text);
    got.resolution = PesResolutionIndex(3440, 1440);
    assert(PesIniSaveDisplay(path, got) == 1);
    text = ReadFile(path);
    assert(strstr(text, "output_res=3440x1440\n") != NULL);
    free(text);
    back = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &back) == 1 && back.resolution == PesResolutionIndex(3440, 1440));

    /* A size outside the list (32:9, set in the menu) stays while the window shows its fallback. */
    WriteFile(path, "output_res=5120x1440\n");
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1);
    assert(got.resolution == PesResolutionIndex(1920, 1080));
    assert(PesIniSaveDisplay(path, got) == 1);
    text = ReadFile(path);
    assert(strstr(text, "output_res=5120x1440\n") != NULL);
    free(text);
    /* A size the user picks replaces it. */
    got.resolution = PesResolutionIndex(1024, 768);
    assert(PesIniSaveDisplay(path, got) == 1);
    text = ReadFile(path);
    assert(strstr(text, "output_res=1024x768\n") != NULL && strstr(text, "5120x1440") == NULL);
    free(text);

    /* An older file with only fullscreen=1 means borderless, as the game reads it. */
    WriteFile(path, "fullscreen=1\n");
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1 && got.display_mode == PES_MODE_BORDERLESS);

    /* Motion blur without its strength key follows the game's on/off effect. */
    WriteFile(path, "effect_motion_blur=0\n");
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1 && got.motion_blur == 0);
    WriteFile(path, "effect_motion_blur=1\n");
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1 && got.motion_blur == 100);

    /* A repeated line is collapsed, and the bindings and other settings in the file stay. */
    WriteFile(path, "key.cross=X\nvsync=1\nvsync=0\nupscaler=fsr3\nquality=medium\n");
    got = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &got) == 1);
    assert(got.vsync == 0 && got.quality == PES_QUALITY_MEDIUM);
    assert(PesIniSaveDisplay(path, got) == 1);
    text = ReadFile(path);
    assert(strstr(text, "key.cross=X\n") != NULL);
    int vsync_lines = 0;
    for (const char *p = text; (p = strstr(p, "vsync=")) != NULL; p += 6) ++vsync_lines;
    assert(vsync_lines == 1);
    assert(strstr(text, "vsync=0\n") != NULL);
    free(text);

    /* 30 FPS gameplay round-trips; a 120 in the file is not kept (30 or 60 only); cutscenes always 30. */
    got = PesDisplayDefaults();
    got.fps_ingame = 30;
    got.fps_replay = 60;
    assert(PesIniSaveDisplay(path, got) == 1);
    text = ReadFile(path);
    assert(strstr(text, "fps_ingame=30\n") != NULL && strstr(text, "fps_replay=30\n") != NULL);
    free(text);
    PesDisplaySettings again = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &again) == 1 && again.fps_ingame == 30 && again.fps_replay == 30);
    WriteFile(path, "fps_replay=120\nfps_ingame=120\n");
    again = PesDisplayDefaults();
    assert(PesIniLoadDisplay(path, &again) == 1 && again.fps_replay == 30 && again.fps_ingame == 60); /* 120 not offered */

    remove(path);
    printf("PASS: display settings written as the game reads them, read back, upscaler, preset, frame "
           "generation, 4K and 21:9 sizes, a 32:9 size kept, other lines kept\n");
    return 0;
}
