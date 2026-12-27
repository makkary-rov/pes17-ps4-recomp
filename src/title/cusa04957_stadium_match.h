/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Patch P-008 (docs/patch-records.md) for CUSA04957: the match being set up, and a stadium that is read again when it
 * needs other add-ons.
 *
 * FUN_02573a10 (guest 0x1573a10) loads a stadium's archive, but not when it is the one already loaded. With a mod
 * whose files depend on the match (Sidest's "AddOn" folders) the second of two matches in one stadium would show
 * the first one's. When the mod's choice has changed, the loaded archive is closed first, as the game does it for
 * a change of stadium, and then the game's own function reads it anew. */
#ifndef PES_TITLE_CUSA04957_STADIUM_MATCH_H
#define PES_TITLE_CUSA04957_STADIUM_MATCH_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../runtime_patch.h"
#include "../runtime_sidest.h"
#include "cusa04957_guest.h"

#define PES_STADIUM_NONE 0x7fffffff
#define PES_STADIUM_TRAMPOLINE 32

static const uint8_t *pes_match_image;

/* The match being set up: the block at +0x52740 of the object that the pointer at +0x58 of the game state (global at guest
 * 0x4a9ac80) holds. A stage of 0x35 is a final. The time, weather and season at
 * +0x68, +0x6c and +0x70 are those of the match itself, after the game has settled a choice of "random"
 * (FUN_025a5900); the season is 0 in summer, the weather 0 when fine. Safe to call from any thread. */
static inline int pes_match_setup(SidestMatch *match) {
    uint64_t state = 0, data = 0;
    uint16_t id = 0;
    uint32_t stage = 0, chosen[4] = {0}; /* stadium, time, weather, season */
    if (!pes_match_image || !pes_peek(pes_match_image + 0x4a9ac80u, &state, sizeof(state)) || !state ||
        !pes_peek((const uint8_t *)(uintptr_t)state + 0x58, &data, sizeof(data)) || !data)
        return 0;
    const uint8_t *setup = (const uint8_t *)(uintptr_t)data + 0x52740;
    if (!pes_peek(setup + 2, &id, sizeof(id)) || !pes_peek(setup + 8, &stage, sizeof(stage)) ||
        !pes_peek(setup + 0x64, chosen, sizeof(chosen)))
        return 0;
    *match = (SidestMatch){id, stage == 0x35, chosen[1] == 1, chosen[2] == 1, chosen[3] == 1};
    return 1;
}

typedef ABI void (*pes_stadium_load_fn)(uint8_t *self, uint32_t id);
static struct {
    pes_stadium_load_fn load;                               /* guest 0x1573a10 */
    ABI void *(*archives)(void);                            /* guest 0x1571d30 */
    ABI void (*name)(pes_string *out, uint32_t id);         /* guest 0x1573b40: the path of a stadium's archive */
    ABI void (*close)(void *archives, const pes_string *path); /* guest 0x1572030 */
    ABI void (*release)(const uint32_t *kind, void *text);  /* guest 0x02b79e0 */
} pes_stadium_game;

static ABI void pes_stadium_load(uint8_t *self, uint32_t id) {
    uint32_t loaded = 0;
    memcpy(&loaded, self + 8, sizeof(loaded));
    if (id == loaded && id != PES_STADIUM_NONE && id < 256 && sidest_stadium_changed((int)id)) {
        void *archives = pes_stadium_game.archives();
        if (archives) {
            const uint32_t none = PES_STADIUM_NONE, kind = 2;
            pes_string path;
            memset(&path, 0, sizeof(path));
            pes_stadium_game.name(&path, id);
            pes_stadium_game.close(archives, &path);
            if (path.room >= 16) pes_stadium_game.release(&kind, (void *)(uintptr_t)path.text.at);
            memcpy(self + 8, &none, sizeof(none));
            printf("Sidest: the stadium is read again: this match needs other add-ons\n");
        }
    }
    pes_stadium_game.load(self, id);
}

/* `trampoline` is executable memory of PES_STADIUM_TRAMPOLINE bytes. Returns 1 when applied; otherwise nothing is changed. */
static inline int pes_stadium_match_apply(uint8_t *image, size_t image_size, uint8_t *trampoline) {
    static const char prologue[] = "c91feb24620ab63f9abfdf8ae09c4e6e5d54a5d8621cfc88ea747cdc6ad5d618";
    static const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0}; /* jmp [rip] */
    uint8_t own[13], entry[13] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0, 0xCC};
    const uint32_t at = 0x1573a10;
    if (image_size < 0x4a9ac88u) return 0;
    const uint64_t to = (uint64_t)(uintptr_t)pes_stadium_load, back = (uint64_t)(uintptr_t)(image + at + 13);
    memcpy(own, image + at, sizeof(own));
    memcpy(entry + 2, &to, sizeof(to));
    const pes_patch patch = {"P-008", at, sizeof(entry), prologue, entry};
    if (pes_patch_apply(image, image_size, &patch, 1, NULL)) return 0;
    memcpy(trampoline, own, 13); /* pushes and a move: run there, then on in the game */
    memcpy(trampoline + 13, jump, 6);
    memcpy(trampoline + 19, &back, 8);
    pes_match_image = image;
    memcpy(&pes_stadium_game.load, &trampoline, sizeof(trampoline));
    const uint8_t *const from[] = {image + 0x1571d30, image + 0x1573b40, image + 0x1572030, image + 0x02b79e0};
    memcpy(&pes_stadium_game.archives, &from[0], sizeof(from[0]));
    memcpy(&pes_stadium_game.name, &from[1], sizeof(from[1]));
    memcpy(&pes_stadium_game.close, &from[2], sizeof(from[2]));
    memcpy(&pes_stadium_game.release, &from[3], sizeof(from[3]));
    return 1;
}

#endif
