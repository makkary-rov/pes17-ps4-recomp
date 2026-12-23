/* SPDX-License-Identifier: GPL-2.0-or-later */
/* MP3s in Sidest/music become songs of the game's soundtrack (docs/modding/music.md).
 *
 * Each MP3 is decoded, volume-matched to the licensed songs and stored as ADX in
 * Sidest/_converted/@music (converted once). When the game opens its music cue sheet
 * (bgm_p2p.acb and .awb) a copy with one more cue per MP3 is built there and read instead.
 * The song table itself is extended by the title patch (title/cusa04957_music.h). */
#ifndef PES_RUNTIME_MUSIC_H
#define PES_RUNTIME_MUSIC_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define PES_MUSIC_MAX 52            /* 64 per list, minus the 12 licensed songs */
#define PES_MUSIC_RATE 48000
#define PES_MUSIC_LUFS (-10.5)      /* the licensed songs measure -9.2 to -13.8, -10.75 on average */

typedef struct {
    char cue[32];                   /* BGM0_MP3_<hash of the file name>: stays the same when songs are added */
    char title[64], artist[64];     /* UTF-8, from the MP3's tags, else its file name */
    uint32_t offset_ms;             /* where highlights start it: the loudest part */
    uint32_t samples;
    char adx[1024];                 /* the converted file */
} pes_song;

/* PCM of one file as interleaved stereo 16-bit at PES_MUSIC_RATE; 0 on success. free() the result. */
typedef int (*pes_music_decoder)(const char *path, int16_t **pcm, size_t *frames);
extern pes_music_decoder pes_music_decode;   /* Media Foundation on Windows; tests replace it */

/* Converts what Sidest/music holds (subfolders included). Returns the number of songs. */
int pes_music_scan(const char *sidest_dir);
const pes_song *pes_music_songs(int *count);

/* Builds the cue sheet with the songs added. The wave bank is `awb_len` bytes of `awb` from `awb_off`.
 * On success the two paths name the files to read instead. */
int pes_music_cue_sheet(const uint8_t *acb, size_t acb_len, FILE *awb, int64_t awb_off, int64_t awb_len,
                        char *acb_path, char *awb_path, size_t cap);

/* The songs the player unticked in the soundtrack screen, per list (0 menu, 1 highlights). */
int pes_music_unticked(const char *cue, int list);
void pes_music_set_ticks(const char *const *cues, const uint8_t *lists, size_t count);

/* Parts, used by the tests. */
void pes_music_tags(const uint8_t *head, size_t head_len, const uint8_t *tail128, const char *file_name,
                    char title[64], char artist[64]);
double pes_music_loudness(const int16_t *pcm, size_t frames);
uint32_t pes_music_loudest_ms(const int16_t *pcm, size_t frames);
void pes_md5(const void *data, size_t len, uint8_t digest[16]);

#endif
