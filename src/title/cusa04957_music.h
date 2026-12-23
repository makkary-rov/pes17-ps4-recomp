/* SPDX-License-Identifier: GPL-2.0-or-later */
/* P-004 (docs/patch-records.md): room for more songs, for the MP3s of Sidest/music.
 *
 * The game keeps its playlist in a fixed table of 32 songs and two lists of 32 ids (guest
 * 0x4A94C50 and 0x4A966D0). The rest of it takes 64 songs a list. So the table is copied into one of
 * 64 after the game has read Playlist.xml, the MP3s are appended, and the functions that read the
 * table are replaced by the ones here. The match's saved choice of songs gets new MP3s ticked until
 * the player unticks them.
 * Evidence (existing Ghidra project, read-only; guest = Ghidra address - 0x1000000):
 * out/ghidra/music-funcs*.txt and music-xrefs*.txt. */
#ifndef PES_CUSA04957_MUSIC_H
#define PES_CUSA04957_MUSIC_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../runtime_music.h"
#include "../runtime_patch.h"

#ifndef ABI
#define ABI __attribute__((sysv_abi))
#endif

#define PES_MUSIC_LOCK 0x4A94C00u    /* the object; its first word is the method table */
#define PES_MUSIC_STATE 0x4A94C3Cu   /* 2 = the playlist is read */
#define PES_MUSIC_COUNT 0x4A94C40u
#define PES_MUSIC_TABLE 0x4A94C50u   /* 32 entries of 0xD4 bytes */
#define PES_MUSIC_LISTS 0x4A966D0u   /* menu, highlights: count, 32 ids, offset flag at +0x44 */
#define PES_MUSIC_SLOTS 64
/* The game's cue lookup by name (guest 0x1efb130) fills this much, up to the dword at +0x44; the
 * number at +0x10 is what the song table keeps as `hash`. A smaller buffer loses the caller's
 * registers. */
#define PES_MUSIC_CUE_INFO 0x48
#define PES_MUSIC_TRAMPOLINES (5 * 32)

typedef struct {
    uint32_t hash, pack, offset;     /* of the cue name; the data pack it came with; highlight start */
    int16_t id;
    uint16_t fade_start, fade_time, fade_wait;
    char cue[64], title[64], artist[64];
} pes_music_entry;                   /* the layout of the game's own table */

typedef ABI int (*pes_music_hash_fn)(const char *name, uint8_t *out);
typedef ABI void *(*pes_music_region_fn)(void);
typedef ABI int (*pes_music_setting_fn)(void *settings, int which);
typedef ABI uint8_t *(*pes_music_match_fn)(void);
typedef ABI uint64_t (*pes_music_passed_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

static struct {
    uint8_t *image;
    pes_music_entry song[PES_MUSIC_SLOTS];
    struct { uint32_t count; int16_t id[PES_MUSIC_SLOTS]; uint32_t offsets; } list[2];
    pes_music_hash_fn hash;
    pes_music_region_fn settings;
    pes_music_setting_fn setting;
    pes_music_match_fn match;
    pes_music_passed_fn load, queue, menu_queue, screen, save;
} pes_music_game;

static inline uint32_t pes_music_word(uint32_t guest) {
    uint32_t v;
    memcpy(&v, pes_music_game.image + guest, 4);
    return v;
}
static inline void pes_music_lock(int lock) {
    uint8_t *object = pes_music_game.image + PES_MUSIC_LOCK;
    void **methods = *(void ***)object;
    if (lock) ((ABI void (*)(void *, int))methods[1])(object, 0);
    else ((ABI void (*)(void *))methods[3])(object);
}
static inline int pes_music_ready(void) { return pes_music_word(PES_MUSIC_STATE) == 2; }
static inline uint32_t pes_music_total(void) {
    const uint32_t n = pes_music_word(PES_MUSIC_COUNT);
    return n <= PES_MUSIC_SLOTS ? n : 0;
}
static inline int pes_music_own(const char *cue) { return !strncmp(cue, "BGM0_MP3_", 9); }
static inline int pes_music_find_id(int id) {
    for (uint32_t i = 0; i < pes_music_total(); i++)
        if (pes_music_game.song[i].id == id) return (int)i;
    return -1;
}
/* Entry of a cue name; -1 if none, -2 if the name cannot be hashed (the game's result for that). */
static inline int pes_music_find_cue(const char *name) {
    uint8_t out[PES_MUSIC_CUE_INFO] = {0};
    if (pes_music_game.hash(name, out)) return -2;
    uint32_t hash;
    memcpy(&hash, out + 16, 4);
    for (uint32_t i = 0; i < pes_music_total(); i++)
        if (pes_music_game.song[i].hash == hash) return (int)i;
    return -1;
}

/* The game's table, just read, plus the MP3s. */
static inline void pes_music_fill(void) {
    uint32_t count = pes_music_word(PES_MUSIC_COUNT);
    if (count > 32) count = 0;
    memset(pes_music_game.song, 0, sizeof(pes_music_game.song));
    memcpy(pes_music_game.song, pes_music_game.image + PES_MUSIC_TABLE, count * sizeof(pes_music_entry));
    for (int l = 0; l < 2; l++) {
        const uint8_t *from = pes_music_game.image + PES_MUSIC_LISTS + l * 0x88;
        uint32_t n, offsets;
        memcpy(&n, from, 4);
        memcpy(&offsets, from + 0x44, 4);
        if (n > 32) n = 0;
        memset(&pes_music_game.list[l], 0, sizeof(pes_music_game.list[l]));
        memcpy(pes_music_game.list[l].id, from + 4, n * 2);
        pes_music_game.list[l].count = n;
        pes_music_game.list[l].offsets = offsets;
    }
    int songs = 0;
    const pes_song *mp3 = pes_music_songs(&songs);
    const uint32_t before = count;
    for (int k = 0; k < songs && count < PES_MUSIC_SLOTS; k++) {
        uint8_t out[PES_MUSIC_CUE_INFO] = {0};
        if (pes_music_game.hash(mp3[k].cue, out)) continue;
        pes_music_entry *e = &pes_music_game.song[count++];
        memcpy(&e->hash, out + 16, 4);
        e->offset = mp3[k].offset_ms;
        e->id = (int16_t)(17100 + k);
        e->fade_start = e->fade_time = 500;
        memcpy(e->cue, mp3[k].cue, sizeof(mp3[k].cue));
        memcpy(e->title, mp3[k].title, sizeof(e->title));
        memcpy(e->artist, mp3[k].artist, sizeof(e->artist));
        for (int l = 0; l < 2; l++)
            if (pes_music_game.list[l].count < PES_MUSIC_SLOTS)
                pes_music_game.list[l].id[pes_music_game.list[l].count++] = e->id;
    }
    memcpy(pes_music_game.image + PES_MUSIC_COUNT, &count, 4);
    printf("Sidest: music: %u of %d song(s) are in the game's list, %u in all\n", count - before, songs, count);
}

/* ---- the game's readers of the table, for 64 entries -------------------------------------- */
static ABI int pes_music_valid_count(int *out) { /* 0x155b040 */
    if (!out) return -1;
    pes_music_lock(1);
    const int ready = pes_music_ready();
    const int n = ready ? (int)pes_music_total() : 0;
    pes_music_lock(0);
    *out = n;
    return ready ? 0 : -1;
}
static ABI int pes_music_cue(uint32_t index, const char **out) { /* 0x155b0d0 */
    if (!out) return -1;
    pes_music_lock(1);
    const int ok = index < PES_MUSIC_SLOTS && pes_music_ready();
    *out = ok ? pes_music_game.song[index].cue : NULL;
    pes_music_lock(0);
    return ok ? 0 : -1;
}
/* 0x155b170: does this song join a saved choice because its data pack is new? Never an MP3: those
 * are handled by pes_music_tick. */
static ABI int pes_music_joins(uint32_t index) {
    const int pack = pes_music_game.setting(pes_music_game.settings(), 2);
    pes_music_lock(1);
    const int yes = pes_music_ready() && index < pes_music_total() &&
                    !pes_music_own(pes_music_game.song[index].cue) && (int)pes_music_game.song[index].pack == pack;
    pes_music_lock(0);
    return yes;
}
static ABI int pes_music_index(int16_t id, uint32_t *out) { /* 0x155b1f0 */
    int found = -1;
    if (id >= 0) {
        pes_music_lock(1);
        if (pes_music_ready()) found = pes_music_find_id(id);
        pes_music_lock(0);
    }
    *out = found < 0 ? 9999 : (uint32_t)found;
    return found < 0 ? -1 : 0;
}
static ABI int pes_music_index_unlocked(int16_t id, uint32_t *out) { /* 0x155b2a0 */
    if (!out) return -1;
    const int found = id >= 0 ? pes_music_find_id(id) : -1;
    *out = found < 0 ? 9999 : (uint32_t)found;
    return found < 0 ? -1 : 0;
}
static ABI int pes_music_cue_of(int16_t id, const char **out) { /* 0x155b310 */
    if (!out) return -1;
    const char *cue = NULL;
    int result = -1;
    if (id >= 0) {
        pes_music_lock(1);
        if (pes_music_ready()) {
            const int i = pes_music_find_id(id);
            if (i >= 0) { cue = pes_music_game.song[i].cue; result = 0; }
        }
        pes_music_lock(0);
    }
    *out = cue;
    return result;
}
static ABI int pes_music_list_count(uint32_t list, uint32_t *out) { /* 0x155b3f0 */
    if (!out) return -1;
    pes_music_lock(1);
    const int ok = list < 2 && pes_music_ready();
    const uint32_t n = ok ? pes_music_game.list[list].count : 0;
    pes_music_lock(0);
    *out = n;
    return ok ? 0 : -1;
}
static ABI int pes_music_list_item(uint32_t list, uint32_t at, uint32_t *out) { /* 0x155b470 */
    if (!out) return -1;
    *out = 9999;
    int result = -1;
    pes_music_lock(1);
    if (list < 2 && at < PES_MUSIC_SLOTS && pes_music_ready()) {
        const int16_t id = at < pes_music_game.list[list].count ? pes_music_game.list[list].id[at] : -1;
        const int i = id >= 0 ? pes_music_find_id(id) : -1;
        if (i >= 0) { *out = (uint32_t)i; result = 0; }
    }
    pes_music_lock(0);
    return result;
}
static ABI int pes_music_list_offsets(uint32_t list, uint32_t *out) { /* 0x155b550 */
    if (!out) return -1;
    pes_music_lock(1);
    const int ok = list < 2 && pes_music_ready();
    const uint32_t v = ok ? pes_music_game.list[list].offsets : 0;
    pes_music_lock(0);
    *out = v;
    return ok ? 0 : -1;
}
static ABI int pes_music_names(const char *name, const char **title, const char **artist) { /* 0x155b6a0 */
    uint8_t out[PES_MUSIC_CUE_INFO] = {0};
    const int bad = pes_music_game.hash(name, out);
    if (bad) return bad;
    pes_music_lock(1);
    const int i = pes_music_ready() ? pes_music_find_cue(name) : -1;
    if (i >= 0) {
        if (title) *title = pes_music_game.song[i].title;
        if (artist) *artist = pes_music_game.song[i].artist;
    }
    pes_music_lock(0);
    return 0;
}
typedef struct {
    const char *cue, *title, *artist;
    uint32_t pack, offset;
    uint16_t fade_start, fade_time, fade_wait;
} pes_music_info;
static ABI int pes_music_info_of(const char *name, pes_music_info *out) { /* 0x155b790 */
    if (!out) return -1;
    pes_music_info info = {0};
    uint8_t hashed[PES_MUSIC_CUE_INFO] = {0};
    int result = pes_music_game.hash(name, hashed);
    if (!result) {
        pes_music_lock(1);
        const int i = pes_music_ready() ? pes_music_find_cue(name) : -1;
        result = -1;
        if (i >= 0) {
            const pes_music_entry *e = &pes_music_game.song[i];
            info = (pes_music_info){e->cue, e->title, e->artist, e->pack, e->offset, e->fade_start, e->fade_time, e->fade_wait};
            result = 0;
        }
        pes_music_lock(0);
    }
    memcpy(out, &info, 0x26); /* the caller's structure ends at the last fade */
    return result;
}
static ABI uint64_t pes_music_id_of(const char *name, int16_t *out) { /* 0x155b960 */
    int16_t id = -1;
    pes_music_lock(1);
    const int i = pes_music_ready() ? pes_music_find_cue(name) : -1;
    if (i >= 0) id = pes_music_game.song[i].id;
    pes_music_lock(0);
    if (out) *out = id;
    return i >= 0;
}

/* ---- the saved choice of songs ------------------------------------------------------------- */
/* The match state keeps it as cue names of 32 bytes, 64 per list, with a count per list; +0x14d10
 * says there is one. MP3s that are gone leave it, new ones join it. */
static inline void pes_music_tick(void) {
    uint8_t *state = pes_music_game.match();
    if (!state) return;
    uint8_t *s;
    memcpy(&s, state + 0x58, sizeof(s));
    if (!s || !s[0x14d10]) return;
    int songs = 0;
    const pes_song *mp3 = pes_music_songs(&songs);
    for (int l = 0; l < 2; l++) {
        char *names = (char *)s + 0x15399 + l * 0x800;
        uint8_t *count = s + 0x16399 + l;
        int n = *count <= PES_MUSIC_SLOTS ? *count : PES_MUSIC_SLOTS, kept = 0;
        for (int i = 0; i < n; i++) {
            const char *name = names + i * 32;
            int here = !pes_music_own(name);
            for (int k = 0; k < songs && !here; k++) here = !strncmp(name, mp3[k].cue, 32);
            if (here) {
                if (kept != i) memcpy(names + kept * 32, name, 32);
                kept++;
            }
        }
        for (int k = 0; k < songs && kept < PES_MUSIC_SLOTS; k++) {
            int there = pes_music_unticked(mp3[k].cue, l);
            for (int i = 0; i < kept && !there; i++) there = !strncmp(names + i * 32, mp3[k].cue, 32);
            if (!there) memcpy(names + 32 * kept++, mp3[k].cue, sizeof(mp3[k].cue));
        }
        *count = (uint8_t)kept;
    }
}
/* The soundtrack screen saving what is ticked: 16-byte items, the list at +4, the cue name at +8. */
static inline void pes_music_saved(const uint8_t *choice) {
    const uint8_t *begin, *end;
    memcpy(&begin, choice + 8, sizeof(begin));
    memcpy(&end, choice + 16, sizeof(end));
    const char *names[256];
    uint8_t lists[256];
    size_t n = 0;
    for (; begin && begin + 16 <= end && n < 256; begin += 16) {
        const char *name;
        memcpy(&name, begin + 8, sizeof(name));
        if (name) { names[n] = name; lists[n++] = begin[4]; }
    }
    pes_music_set_ticks(names, lists, n);
}

static ABI uint64_t pes_music_load(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) { /* 0x155adb0 */
    const uint64_t result = pes_music_game.load(a, b, c, d, e, f);
    if (!(uint32_t)result) pes_music_fill();
    return result;
}
static ABI uint64_t pes_music_queue(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) { /* 0x13c5310 */
    pes_music_tick();
    return pes_music_game.queue(a, b, c, d, e, f);
}
static ABI uint64_t pes_music_menu_queue(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) { /* 0x12c8ab0 */
    pes_music_tick();
    return pes_music_game.menu_queue(a, b, c, d, e, f);
}
static ABI uint64_t pes_music_screen(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) { /* 0xcb16b0 */
    pes_music_tick();
    return pes_music_game.screen(a, b, c, d, e, f);
}
static ABI uint64_t pes_music_save(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) { /* 0xcb26b0 */
    if (b) pes_music_saved((const uint8_t *)(uintptr_t)b);
    return pes_music_game.save(a, b, c, d, e, f);
}

/* mov rax, target; jmp rax */
static inline void pes_music_jump(uint8_t jump[13], const void *target) {
    const uint64_t at = (uint64_t)(uintptr_t)target;
    jump[0] = 0x48; jump[1] = 0xB8;
    memcpy(jump + 2, &at, sizeof(at));
    jump[10] = 0xFF; jump[11] = 0xE0; jump[12] = 0xCC;
}

/* Returns 1 if every entry applied; otherwise nothing is changed. `trampolines` is executable memory
 * of PES_MUSIC_TRAMPOLINES bytes. */
static inline int pes_music_apply(uint8_t *image, size_t image_size, uint8_t *trampolines) {
    static const char prologue[] = "c91feb24620ab63f9abfdf8ae09c4e6e5d54a5d8621cfc88ea747cdc6ad5d618";
    static const struct { uint32_t offset; const char *original; void *replacement; int wrapped; } part[] = {
        {0x155adb0, prologue, (void *)pes_music_load, 1},
        {0x13c5310, prologue, (void *)pes_music_queue, 1},
        {0x12c8ab0, prologue, (void *)pes_music_menu_queue, 1},
        {0x0cb16b0, prologue, (void *)pes_music_screen, 1},
        {0x0cb26b0, prologue, (void *)pes_music_save, 1},
        {0x155b040, prologue, (void *)pes_music_valid_count, 0},
        {0x155b0d0, prologue, (void *)pes_music_cue, 0},
        {0x155b170, "612e494a4ab6666b2b09eb3bb081b6141f2b4eed016929ec4a0fbf9426f42756", (void *)pes_music_joins, 0},
        {0x155b1f0, prologue, (void *)pes_music_index, 0},
        {0x155b2a0, "3b1ed40f2ca2dcc291ede8f59da8f5e61cf01076f1f8d0c739715d82af6907be", (void *)pes_music_index_unlocked, 0},
        {0x155b310, prologue, (void *)pes_music_cue_of, 0},
        {0x155b3f0, prologue, (void *)pes_music_list_count, 0},
        {0x155b470, prologue, (void *)pes_music_list_item, 0},
        {0x155b550, prologue, (void *)pes_music_list_offsets, 0},
        {0x155b6a0, prologue, (void *)pes_music_names, 0},
        {0x155b790, prologue, (void *)pes_music_info_of, 0},
        {0x155b960, prologue, (void *)pes_music_id_of, 0},
    };
    const size_t parts = sizeof(part) / sizeof(*part);
    for (size_t i = 0; i < parts; i++) {
        uint8_t digest[32];
        char hex[65];
        if ((size_t)part[i].offset + 13 > image_size) return 0;
        pes_sha256(image + part[i].offset, 13, digest);
        for (int k = 0; k < 32; k++) snprintf(hex + 2 * k, 3, "%02x", digest[k]);
        if (strcmp(hex, part[i].original)) return 0;
    }
    pes_music_game.image = image;
    pes_music_game.hash = (pes_music_hash_fn)(uintptr_t)(image + 0x1efb130);
    pes_music_game.settings = (pes_music_region_fn)(uintptr_t)(image + 0x15865a0);
    pes_music_game.setting = (pes_music_setting_fn)(uintptr_t)(image + 0x15865b0);
    pes_music_game.match = (pes_music_match_fn)(uintptr_t)(image + 0x15a2af0);
    pes_music_passed_fn *const originals[] = {&pes_music_game.load, &pes_music_game.queue, &pes_music_game.menu_queue,
                                              &pes_music_game.screen, &pes_music_game.save};
    size_t wrapped = 0;
    for (size_t i = 0; i < parts; i++) {
        if (part[i].wrapped) { /* the first 13 bytes are pushes and a move: run here, then jump back */
            uint8_t *t = trampolines + 32 * wrapped;
            const uint64_t back = (uint64_t)(uintptr_t)(image + part[i].offset + 13);
            static const uint8_t jump[6] = {0xFF, 0x25, 0, 0, 0, 0}; /* jmp [rip] */
            memcpy(t, image + part[i].offset, 13);
            memcpy(t + 13, jump, 6);
            memcpy(t + 19, &back, 8);
            *originals[wrapped++] = (pes_music_passed_fn)(uintptr_t)t;
        }
        uint8_t jump[13];
        pes_music_jump(jump, part[i].replacement);
        const pes_patch patch = {"P-004", part[i].offset, sizeof(jump), part[i].original, jump};
        if (pes_patch_apply(image, image_size, &patch, 1, NULL)) return 0;
    }
    return 1;
}

#endif
