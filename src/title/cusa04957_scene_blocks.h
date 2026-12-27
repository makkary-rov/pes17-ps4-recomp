/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Patch P-007 (docs/patch-records.md) for CUSA04957: room for larger scenes around a stadium.
 *
 * The game reads a scene package (.fpkd) into one of 17 blocks of 6 MB ("MediumGameBlockGroup") and builds the things in it
 * in the same block. When it is full the game writes to address 0. This game's own largest, Camp Nou's surroundings with
 * 5,156 things, just fits; those of later games have more. The size is the last of four numbers guest 0x1cab320
 * loads. Without a larger scene nothing changes. */
#ifndef PES_TITLE_CUSA04957_SCENE_BLOCKS_H
#define PES_TITLE_CUSA04957_SCENE_BLOCKS_H

#include <stdint.h>
#include <string.h>

#include "../runtime_patch.h"

#define PES_SCENE_BLOCK 0x600000u           /* the game's own size */
#define PES_SCENE_BLOCK_MAX 0x1800000u
#define PES_SCENE_BLOCK_STEP 0x100000u
#define PES_SCENE_BLOCKS 17u                /* reserved at once */
#define PES_SCENE_THING 1024u               /* for one thing: at most 818 bytes in this game's largest, which fits in 6 MB */

/* What a package of `size` bytes with `things` things needs. */
static inline int64_t pes_scene_need(int64_t size, int64_t things) { return size + things * PES_SCENE_THING; }

/* The block size for mods whose largest scene needs `need` bytes. */
static inline uint32_t pes_scene_block_size(int64_t need) {
    if (need <= (int64_t)PES_SCENE_BLOCK) return PES_SCENE_BLOCK;
    if (need >= (int64_t)PES_SCENE_BLOCK_MAX) return PES_SCENE_BLOCK_MAX;
    return ((uint32_t)need + PES_SCENE_BLOCK_STEP - 1) / PES_SCENE_BLOCK_STEP * PES_SCENE_BLOCK_STEP;
}

/* Sets the block size in the mapped image. Returns the size in effect (the game's own if refused). */
static inline uint32_t pes_scene_blocks_apply(uint8_t *image, size_t image_size, int64_t need) {
    const uint32_t size = pes_scene_block_size(need), all[4] = {5, 0x1C00000, PES_SCENE_BLOCKS, size};
    if (size == PES_SCENE_BLOCK) return size;
    const pes_patch patch = {"P-007", 0x2990580, sizeof(all),
                             "0022a706a569eae5e87e914c5a947ed89d119e17f5c59796da19647476f9fc71", (const uint8_t *)all};
    return pes_patch_apply(image, image_size, &patch, 1, NULL) ? PES_SCENE_BLOCK : size;
}

#endif
