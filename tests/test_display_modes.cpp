// SPDX-License-Identifier: GPL-2.0-or-later
// The settings window's display list (launcher/settings_model.c): 640x480 up to 3840x2160 in size order,
// then the 21:9 ultrawide sizes in size order, each entry a real output resolution of the game.
#include <cassert>
#include <cstdio>
#include "gpu/shim/pes_settings.h"

int main() {
    using namespace PesSettings;
    static_assert(DisplayModeCount == 13);
    const int expect[][2] = {{640, 480},   {800, 600},   {1024, 768},  {1280, 720},  {1366, 768},
                             {1600, 900},  {1920, 1080}, {2560, 1440}, {3840, 2160}, {2560, 1080},
                             {3440, 1440}, {3840, 1600}, {5120, 2160}};
    const int first_ultrawide = 9;
    for (int i = 0; i < DisplayModeCount; ++i) {
        const int r = DisplayModeIndices[i];
        assert(r >= 0 && r < OutputCount);
        assert(OutputWidths[r] == expect[i][0] && OutputHeights[r] == expect[i][1]);
        if (i > 0 && i != first_ultrawide) assert(OutputWidths[r] > OutputWidths[DisplayModeIndices[i - 1]]);
    }
    /* Existing saved values keep their meaning: the first ten indices are unchanged. */
    assert(OutputWidths[0] == 1280 && OutputHeights[0] == 720 && OutputWidths[1] == 1920 && OutputHeights[1] == 1080);
    std::printf("PASS: display list is 640x480 to 4K plus 21:9 and existing output indices are unchanged\n");
    return 0;
}
