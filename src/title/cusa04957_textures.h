/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Patch P-006 (docs/patch-records.md) for CUSA04957: textures of PES 2021 and Football Life as they are.
 *
 * Their .ftex files differ from this game's in two ways:
 *  - Format 11 (BC7) and 9 (BC5, two channels). This game has no BC7; its own formats 5, 9 and 10 occur in none
 *    of its files. The game's internal code for 5 and 10, 0x4003, becomes BC7, and format 11 is read as 5. The
 *    internal code 0x4005, which has a place in every table but no meaning, becomes BC5 with the channels where
 *    this game's normal maps have them (x in alpha, y in green), and format 9 uses it.
 *  - Chunks of 64 KB, whose u16 size field is then 0, and stored chunks without the mark for it. This game cuts
 *    at 16 KB: a size of 0 makes its loops run for ever, and it unpacks into 16 KB buffers. The size is read
 *    right, and the unpacking is done here.
 *
 * The small pieces of machine code this needs take the place of the game's unpacking function, which is no
 * longer used. */
#ifndef PES_TITLE_CUSA04957_TEXTURES_H
#define PES_TITLE_CUSA04957_TEXTURES_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "../runtime_patch.h"

#ifndef ABI
#define ABI __attribute__((sysv_abi))
#endif

#define PES_TEXTURE_CHUNK 0x10000u
#define PES_TEXTURE_CODE 0x1a8ec40u        /* the game's unpacking function */
#define PES_TEXTURE_CODE_SIZE 792u
#define PES_GNM_BC5_NORMAL 0x869027u       /* BC5 unorm; channels 1, y, 1, x */
#define PES_GNM_BC7 0xfac029u
#define PES_GNM_BC7_SRGB 0xfac929u

/* ---- unpacking ------------------------------------------------------------------------------ */
/* Unpacks one chunk of `stored` bytes to `size` bytes in out. A chunk that is not zlib data and is as long as
 * its content is stored as it is. Bytes a damaged chunk does not give are 0. */
static inline void pes_texture_inflate(uint8_t *out, uint32_t size, const uint8_t *src, uint32_t stored) {
    uLongf n = size;
    const int result = uncompress(out, &n, src, stored);
    if (result == Z_OK && n == size) return;
    if (stored == size) { memcpy(out, src, size); return; }
    if (n > size || result == Z_MEM_ERROR) n = 0;
    memset(out + n, 0, size - n);
}

/* A whole mip: `table` holds a row per chunk (u16 stored, u16 size, u32 offset from the table; the offset's
 * top bit marks a chunk stored as it is). */
static ABI void pes_texture_mip(uint8_t *out, const uint8_t *table, uint32_t size) {
    for (const uint8_t *row = table; size; row += 8) {
        uint16_t packed[2];
        uint32_t offset;
        memcpy(packed, row, 4);
        memcpy(&offset, row + 4, 4);
        uint32_t part = packed[1] ? packed[1] : PES_TEXTURE_CHUNK;
        if (part > size) part = size;
        const uint8_t *src = table + (offset & 0x7fffffff);
        if (offset >> 31) memcpy(out, src, part);
        else pes_texture_inflate(out, part, src, packed[0]);
        out += part;
        size -= part;
    }
}

/* One chunk of the game's work list. */
typedef struct {
    uint8_t *to;
    const uint8_t *from;
    uint32_t size;
    uint16_t stored;              /* 0: not packed */
    uint16_t to_row, from_row;    /* bytes from one row to the next; to_row 0: no rows */
    uint16_t unused[3];
    int32_t *left;                /* chunks of this texture still to do */
    uint8_t rest[0x18];
} pes_texture_item;
_Static_assert(sizeof(pes_texture_item) == 0x40, "the game's list has 64 bytes per chunk");

typedef struct {
    void *unused;
    uint32_t *next;               /* shared by the threads that work on the list */
    uint32_t count, unused2;
    pes_texture_item *items;
} pes_texture_list;

static inline void pes_texture_copy(const pes_texture_item *item, const uint8_t *from) {
    if (!item->to_row || !item->from_row) { memcpy(item->to, from, item->size); return; }
    uint8_t *to = item->to;
    for (uint32_t left = item->size; left;) {
        const uint32_t n = left < item->from_row ? left : item->from_row;
        memcpy(to, from, n);
        to += item->to_row; from += item->from_row; left -= n;
    }
}

/* In place of the game's job (guest 0x1a8ec40), which takes chunks from the list until it is empty. */
static ABI void pes_texture_job(uint8_t *job) {
    pes_texture_list *list;
    memcpy(&list, job + 0x88, sizeof(list));
    if (!list->count) return;
    uint8_t *space = NULL;
    for (uint32_t i; (i = __atomic_fetch_add(list->next, 1, __ATOMIC_SEQ_CST)) < list->count;) {
        const pes_texture_item *item = &list->items[i];
        const uint8_t *from = item->from;
        if (item->stored) {
            if (!space && !(space = malloc(PES_TEXTURE_CHUNK))) {
                fprintf(stderr, "Sidest: no memory to unpack a texture\n");
                abort();
            }
            pes_texture_inflate(space, item->size, from, item->stored);
            from = space;
        }
        pes_texture_copy(item, from);
        __atomic_fetch_sub(item->left, 1, __ATOMIC_SEQ_CST);
    }
    free(space);
}

/* ---- machine code ---------------------------------------------------------------------------- */
typedef struct {
    uint8_t code[PES_TEXTURE_CODE_SIZE];
    uint32_t used;
    uint32_t check, size_a, size_b;        /* guest addresses of the pieces */
    uint32_t format[3];
    uint32_t bc5[8], bc7_srgb[8];
} pes_texture_code;

/* Where the game picks the code for a file format: table, the first bytes of the branch for 0x4003, whose code
 * is at the given places, and where that branch goes on. */
static const struct { uint32_t table, next; uint8_t length, code[2], bytes[45]; } pes_texture_formats[3] = {
    {0x2972698, 0x1a445c6, 27, {9, 0}, {0x41, 0x83, 0xC2, 3, 0x41, 0x83, 0xC0, 3, 0xBA, 5, 0x40, 0, 0,
        0x41, 0x81, 0xE2, 0xFC, 0xFF, 1, 0, 0x41, 0x81, 0xE0, 0xFC, 0xFF, 1, 0}},
    {0x2972734, 0x1a45d7e, 27, {9, 0}, {0x41, 0x83, 0xC4, 3, 0x41, 0x83, 0xC6, 3, 0xBA, 5, 0x40, 0, 0,
        0x41, 0x81, 0xE4, 0xFC, 0xFF, 1, 0, 0x41, 0x81, 0xE6, 0xFC, 0xFF, 1, 0}},
    {0x29727c4, 0x1a4a6ad, 45, {9, 41}, {0x41, 0x83, 0xC7, 3, 0x41, 0x83, 0xC2, 3, 0xBB, 5, 0x40, 0, 0,
        0x41, 0x81, 0xE7, 0xFC, 0xFF, 0, 0, 0x41, 0x81, 0xE2, 0xFC, 0xFF, 0, 0,
        0x66, 0x45, 0x89, 0x7E, 0x68, 0x66, 0x45, 0x89, 0x56, 0x6A, 0x41, 0xC7, 0x46, 0x5C, 5, 0x40, 0, 0}},
};
/* The eight places that turn the code into the graphics chip's format: the tables for linear and sRGB, the
 * constant of 0x4003, the instruction that takes a constant, and where it goes on. */
static const struct { uint32_t linear, srgb, constant, next; uint8_t length, bytes[4]; } pes_texture_targets[8] = {
    {0x29758f8, 0x29758dc, 0x1ab0dfa, 0x1ab0e1c, 1, {0xB9}},
    {0x29758bc, 0x29758a0, 0x1ab0f8f, 0x1ab0fb1, 1, {0xB9}},
    {0x2975934, 0x2975918, 0x1ab1c8a, 0x1ab1cdf, 4, {0xC7, 0x44, 0x24, 0x68}},
    {0x2975970, 0x2975954, 0x1ab2c10, 0x1ab2c47, 1, {0xBB}},
    {0x29759ac, 0x2975990, 0x1ab380d, 0x1ab3850, 4, {0xC7, 0x44, 0x24, 0x20}},
    {0x29759e8, 0x29759cc, 0x1ab47ea, 0x1ab4825, 2, {0x41, 0xBE}},
    {0x2975a44, 0x2975a28, 0x1ab5500, 0x1ab5542, 2, {0x41, 0xBE}},
    {0x2975a80, 0x2975a64, 0x1ab588e, 0x1ab58c2, 2, {0x41, 0xBD}},
};

static inline uint32_t pes_texture_emit(pes_texture_code *c, const void *bytes, uint32_t n) {
    const uint32_t at = PES_TEXTURE_CODE + c->used;
    if (c->used + n > sizeof(c->code)) abort(); /* the pieces have a fixed length: the test covers it */
    memcpy(c->code + c->used, bytes, n);
    c->used += n;
    return at;
}
/* jmp (0xE9) or call (0xE8) at guest address `at` to `target` */
static inline void pes_texture_branch(uint8_t out[5], uint8_t opcode, uint32_t at, uint32_t target) {
    const int32_t distance = (int32_t)(target - (at + 5));
    out[0] = opcode;
    memcpy(out + 1, &distance, 4);
}
static inline void pes_texture_emit_jump(pes_texture_code *c, uint32_t target) {
    uint8_t jump[5];
    pes_texture_branch(jump, 0xE9, PES_TEXTURE_CODE + c->used, target);
    pes_texture_emit(c, jump, 5);
}

static inline void pes_texture_code_build(pes_texture_code *c) {
    memset(c, 0, sizeof(*c));
    memset(c->code, 0xCC, sizeof(c->code));
    uint8_t job[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; /* mov rax, job; jmp rax */
    const uint64_t target = (uint64_t)(uintptr_t)pes_texture_job;
    memcpy(job + 2, &target, 8);
    pes_texture_emit(c, job, sizeof(job));
    /* al = the file starts with FTEX (either byte order); format 11 becomes 5 */
    static const uint8_t check[] = {0x48, 0x8B, 0x07, 0x8B, 0x08, 0x81, 0xF9, 'X', 'E', 'T', 'F', 0x74, 11,
        0x81, 0xF9, 'F', 'T', 'E', 'X', 0x74, 3, 0x31, 0xC0, 0xC3,
        0x66, 0x83, 0x78, 8, 11, 0x75, 6, 0x66, 0xC7, 0x40, 8, 5, 0, 0xB0, 1, 0xC3};
    c->check = pes_texture_emit(c, check, sizeof(check));
    /* r13d = the chunk size, 0 meaning 64 KB; the callers still need the flags */
    static const uint8_t whole[] = {0x45, 0x8D, 0x6D, 0xFF, 0x45, 0x0F, 0xB7, 0xED, 0x45, 0x8D, 0x6D, 1, 0xC3};
    static const uint8_t load_a[] = {0x45, 0x0F, 0xB7, 0x6E, 0xFE}, load_b[] = {0x45, 0x0F, 0xB7, 0x6C, 0x24, 0xFE};
    c->size_a = pes_texture_emit(c, load_a, sizeof(load_a));
    pes_texture_emit(c, whole, sizeof(whole));
    c->size_b = pes_texture_emit(c, load_b, sizeof(load_b));
    pes_texture_emit(c, whole, sizeof(whole));
    for (int i = 0; i < 3; i++) {
        c->format[i] = pes_texture_emit(c, pes_texture_formats[i].bytes, pes_texture_formats[i].length);
        pes_texture_emit_jump(c, pes_texture_formats[i].next);
    }
    for (int i = 0; i < 8; i++) for (int srgb = 0; srgb < 2; srgb++) {
        const uint32_t value = srgb ? PES_GNM_BC7_SRGB : PES_GNM_BC5_NORMAL;
        *(srgb ? &c->bc7_srgb[i] : &c->bc5[i]) = pes_texture_emit(c, pes_texture_targets[i].bytes, pes_texture_targets[i].length);
        pes_texture_emit(c, &value, 4);
        pes_texture_emit_jump(c, pes_texture_targets[i].next);
    }
}

#define PES_TEXTURE_PATCHES 33
typedef struct {
    pes_patch patch[PES_TEXTURE_PATCHES];
    uint8_t bytes[PES_TEXTURE_PATCHES][96];
    pes_texture_code code;
    unsigned count;
} pes_texture_patches;

static inline uint8_t *pes_texture_add(pes_texture_patches *p, const uint8_t *image, uint32_t at, uint32_t length, const char *sha) {
    uint8_t *bytes = p->bytes[p->count];
    memcpy(bytes, image + at, length);
    p->patch[p->count++] = (pes_patch){"P-006", at, length, sha, bytes};
    return bytes;
}
static inline void pes_texture_entry(uint8_t *table, uint32_t table_at, int entry, uint32_t target) {
    const int32_t distance = (int32_t)(target - table_at);
    memcpy(table + 4 * entry, &distance, 4);
}

/* All the changes, for an image of at least 0x2975aa0 bytes. */
static inline void pes_texture_patches_make(pes_texture_patches *p, const uint8_t *image) {
    static const char *const format[3] = {
        "29a4dd13082f86df8de52b22a0d316561c4e88981b83bfafc0b3223943d03c04",
        "8b34c6ae3660288471f19130193e05ed10582eb7e3a2689530081131b2e707f2",
        "4423243432ccaa7830c7ae4400e122873d0a0ef8f352aa735742ed71d30881c3"};
    static const char *const linear[8] = {
        "b1ce16e08a58e89b3efdec342453c27bdc08659a40ef6b8071b2704a677a4d31",
        "e6134b98b15a5f3a3f5059e9b3ebf8ba48bdb623e4b9ddb3038497985be70650",
        "b0434cd24409002c8ab3ab1ad68ebc0326809fca10b51dd3ddb1dd3f0229c9fe",
        "076954292df974ed44cbd9377db7fffc4163ab711cd4dc9eed593ddc11d7fd2d",
        "a69b61b215f72b1b33d965f21e4d0a92e8a7b21da7befcc74ce942e39d362e49",
        "cc4484034253efbccb8ade4828b5a0ed26daa29accf18f1c85c7c103d7073b4c",
        "067d761e59c354f6427b4355cc3799088a2c2ef83b99045cb668ec361cad1bc1",
        "8f604ebbf7c766d7dac0278512056f3984fec7ddb788da41633165b2d473e48e"};
    static const char *const srgb[8] = {
        "3733bb50b07dff5f5bbe4dd0de5386c0b8342580ff40d892c7fd0dbaa4567b97",
        "82bbc85a8da9ae67667ca7abf28978f99df84c412df345ea811310a58448192f",
        "3285927a1ab383df586b92cc999558d5fe53d0f8a5ed67bf8a67fecca6dc3aaa",
        "95408316e1e53da45a8da703e3cdfbf60dfc46d124f7585bbf952d0a7478354b",
        "374c7ad11d76f7a04d8debc2206c6f3f622cb4bf7a2a1428a40359db33745a22",
        "2bde01646e270785155df5655036e3740b8562af70807ba111d618bbce57a148",
        "59edf96c734f21c35cd056dc60b6faa29421e65ab249b45daa23faa5f4f9f1f3",
        "fc5843bf5e539575cabd12dc06ef109c10e6ccc82e4d67328b47a62f6835af96"};
    p->count = 0;
    pes_texture_code_build(&p->code);
    p->patch[p->count++] = (pes_patch){"P-006", PES_TEXTURE_CODE, PES_TEXTURE_CODE_SIZE,
        "f4dc33517ed6ca3c9112787fe903e9021fd8f75270052622d54020d3b690978d", p->code.code};
    pes_texture_branch(pes_texture_add(p, image, 0x1c21ad0, 26, "11847f596bbb3a2243167788a2d6a5b709b03dec29cb0c610e2eaa31604fc6ff"),
                       0xE9, 0x1c21ad0, p->code.check);
    pes_texture_branch(pes_texture_add(p, image, 0x1a4671b, 5, "fb78fe8cd1d64be793746da9b38e8fbac1c38cbe7bc25d4fd36bd99ba25b728f"),
                       0xE8, 0x1a4671b, p->code.size_a);
    uint8_t *b = pes_texture_add(p, image, 0x1a46c0a, 6, "cee7282fb3b7fac5b0cb103093b44b5dd7a7bada2912d3e1b5c4b90d2e525014");
    pes_texture_branch(b, 0xE8, 0x1a46c0a, p->code.size_b);
    b[5] = 0x90;
    /* the loop that unpacks a mip in place: pes_texture_mip(r12, r15, r14d), then on to its end */
    b = pes_texture_add(p, image, 0x1c21f46, 88, "84ce0fe551fb0f07a7cb3c3a3b4e756287c7e6ba90b291a637ca499f654bf8e3");
    static const uint8_t call[] = {0x4C, 0x89, 0xE7, 0x4C, 0x89, 0xFE, 0x44, 0x89, 0xF2, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0};
    const uint64_t mip = (uint64_t)(uintptr_t)pes_texture_mip;
    memset(b, 0xCC, 88);
    memcpy(b, call, sizeof(call));
    memcpy(b + 11, &mip, 8);
    pes_texture_branch(b + sizeof(call), 0xE9, 0x1c21f46 + sizeof(call), 0x1c2225e);
    for (int i = 0; i < 3; i++)
        pes_texture_entry(pes_texture_add(p, image, pes_texture_formats[i].table, 44, format[i]),
                          pes_texture_formats[i].table, 9, p->code.format[i]);
    for (int i = 0; i < 8; i++) {
        const uint32_t bc7 = PES_GNM_BC7, at[2] = {pes_texture_targets[i].linear, pes_texture_targets[i].srgb};
        pes_texture_entry(pes_texture_add(p, image, at[0], 32, linear[i]), at[0], 5, p->code.bc5[i]);
        b = pes_texture_add(p, image, at[1], 28, srgb[i]);
        pes_texture_entry(b, at[1], 3, p->code.bc7_srgb[i]);
        pes_texture_entry(b, at[1], 5, p->code.bc5[i]);
        memcpy(pes_texture_add(p, image, pes_texture_targets[i].constant, 4,
                               "858e4fa9df58a8fa5dd0d4ca95d45eb6166b455ccbbb3a73d887b1795a3bafdc"), &bc7, 4);
    }
    /* 0x4005 has the block size of 0x4001 to 0x4003 */
    pes_texture_entry(pes_texture_add(p, image, 0x2975a08, 32, "7766b131a143236a55490179c6c9ae09e7f34a348d8dac925377458a0da983ec"),
                      0x2975a08, 5, 0x1ab4b02);
}

/* Returns 1 if every entry applied; otherwise nothing is changed. */
static inline int pes_textures_apply(uint8_t *image, size_t image_size) {
    if (image_size < 0x2975aa0) return 0;
    pes_texture_patches *p = malloc(sizeof(*p));
    if (!p) return 0;
    pes_texture_patches_make(p, image);
    int good = 1;
    for (unsigned i = 0; i < p->count && good; i++) {
        uint8_t digest[32];
        char hex[65];
        pes_sha256(image + p->patch[i].offset, p->patch[i].length, digest);
        for (int k = 0; k < 32; k++) snprintf(hex + 2 * k, 3, "%02x", digest[k]);
        good = !strcmp(hex, p->patch[i].original_sha256);
    }
    good = good && !pes_patch_apply(image, image_size, p->patch, p->count, NULL);
    free(p);
    return good;
}

#endif
