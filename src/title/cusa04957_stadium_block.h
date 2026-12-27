/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Patch P-005 (docs/patch-records.md) for CUSA04957: room for larger stadiums.
 *
 * The game reads a whole stadium archive (stNNN.cpk) into one block of 190 MiB that it keeps for this. The
 * size is a constant in three instructions: two allocations and the limit of the read. It follows the largest
 * stadium archive the mods bring. Without such a mod nothing changes. */
#ifndef PES_TITLE_CUSA04957_STADIUM_BLOCK_H
#define PES_TITLE_CUSA04957_STADIUM_BLOCK_H

#include <stdint.h>
#include <string.h>

#include "../runtime_patch.h"

#define PES_STADIUM_MIB 0x100000u
#define PES_STADIUM_BLOCK (190 * PES_STADIUM_MIB)     /* the game's own size */
#define PES_STADIUM_BLOCK_MAX (512 * PES_STADIUM_MIB)

/* The block size for mods whose largest stadium archive has `largest` bytes. */
static inline uint32_t pes_stadium_block_size(int64_t largest) {
    if (largest <= (int64_t)PES_STADIUM_BLOCK) return PES_STADIUM_BLOCK;
    if (largest >= (int64_t)PES_STADIUM_BLOCK_MAX) return PES_STADIUM_BLOCK_MAX;
    return ((uint32_t)largest + PES_STADIUM_MIB - 1) / PES_STADIUM_MIB * PES_STADIUM_MIB;
}

/* Sets the block size in the mapped image. Returns the size in effect (the game's own if refused). */
static inline uint32_t pes_stadium_block_apply(uint8_t *image, size_t image_size, int64_t largest) {
    static const char esi[] = "33af65d7a571c196d0eb01137bc8030a4593f329cb5ae9b6743233c378dd6141";
    const uint32_t size = pes_stadium_block_size(largest), own = PES_STADIUM_BLOCK;
    if (size == own) return own;
    uint8_t allocate[5] = {0xBE}, read[5] = {0xB9}; /* mov esi, size; mov ecx, size */
    memcpy(allocate + 1, &size, 4);
    memcpy(read + 1, &size, 4);
    const pes_patch patch[] = {
        {"P-005", 0x157393e, 5, esi, allocate},
        {"P-005", 0x1573fa0, 5, esi, allocate},
        {"P-005", 0x1573acd, 5, "b483430368723ed60b5b741c5d4ebee0b2b6f2b6a56ef4abefe47f82cb0fadaf", read},
    };
    for (size_t i = 0; i < 3; i++) {
        if (!pes_patch_apply(image, image_size, &patch[i], 1, NULL)) continue;
        while (i--) memcpy(image + patch[i].offset + 1, &own, 4); /* all or none: a larger read needs the larger block */
        return own;
    }
    return size;
}

#endif
