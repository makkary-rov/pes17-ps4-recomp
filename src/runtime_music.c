/* SPDX-License-Identifier: GPL-2.0-or-later */
/* See runtime_music.h. The cue sheet is a CRI @UTF table holding more tables (ACB) and an AFS2
 * wave bank (AWB); docs/modding/music.md describes what is added to them. */
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include "runtime_music.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <direct.h>
#define music_seek _fseeki64
#else
#include <dirent.h>
#define music_seek fseeko
#endif

#define VERSION 1                   /* of the converted files: raise it to convert everything again */
#define ADX_START 0x40

static pes_song songs[PES_MUSIC_MAX];
static int song_count;
static char music_dir[900], cache_dir[900];
static uint8_t unticked[PES_MUSIC_MAX][2];
static char unticked_names[PES_MUSIC_MAX * 2][32];   /* also of songs that are not there at the moment */
static uint8_t unticked_lists[PES_MUSIC_MAX * 2];
static int unticked_count;

const pes_song *pes_music_songs(int *count) { *count = song_count; return songs; }

/* ---- files (names are UTF-8; Windows needs them wide) ------------------------------------- */
#ifdef _WIN32
static int widen(const char *path, wchar_t *out, int cap) { return MultiByteToWideChar(CP_UTF8, 0, path, -1, out, cap) > 0; }
static FILE *music_open(const char *path, const char *mode) {
    wchar_t w[1100], m[8];
    if (!widen(path, w, 1100) || !widen(mode, m, 8)) return NULL;
    return _wfopen(w, m);
}
static int music_stat(const char *path, uint64_t *size, uint64_t *time) {
    wchar_t w[1100];
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!widen(path, w, 1100) || !GetFileAttributesExW(w, GetFileExInfoStandard, &a)) return -1;
    *size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    *time = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    return 0;
}
static void music_mkdir(const char *path) { wchar_t w[1100]; if (widen(path, w, 1100)) _wmkdir(w); }
static void music_remove(const char *path) { wchar_t w[1100]; if (widen(path, w, 1100)) _wremove(w); }
/* The rest of the loader names files in the ANSI code page; this file works in UTF-8. */
static int recode(const char *in, UINT from, UINT to, char *out, size_t cap) {
    wchar_t w[1100];
    return MultiByteToWideChar(from, 0, in, -1, w, 1100) && WideCharToMultiByte(to, 0, w, -1, out, (int)cap, NULL, NULL) ? 0 : -1;
}
#else
static FILE *music_open(const char *path, const char *mode) { return fopen(path, mode); }
static int music_stat(const char *path, uint64_t *size, uint64_t *time) {
    struct stat s;
    if (stat(path, &s)) return -1;
    *size = (uint64_t)s.st_size; *time = (uint64_t)s.st_mtime;
    return 0;
}
static void music_mkdir(const char *path) { mkdir(path, 0777); }
static void music_remove(const char *path) { remove(path); }
#endif

static uint8_t *read_file(const char *path, size_t *len) {
    uint64_t size, time;
    if (music_stat(path, &size, &time) || size > (1u << 30)) return NULL;
    FILE *f = music_open(path, "rb");
    if (!f) return NULL;
    uint8_t *b = malloc((size_t)size + 1);
    if (b && fread(b, 1, (size_t)size, f) != size) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[size] = 0; *len = (size_t)size; }
    return b;
}
static int write_file(const char *path, const void *data, size_t len) {
    FILE *f = music_open(path, "wb");
    if (!f) return -1;
    int bad = fwrite(data, 1, len, f) != len;
    bad |= fclose(f) != 0;
    return bad ? -1 : 0;
}

/* ---- MD5 (the cue sheet holds the wave bank's) -------------------------------------------- */
typedef struct { uint32_t h[4]; uint64_t n; uint8_t block[64]; } Md5;
static void md5_block(Md5 *m, const uint8_t *p) {
    static const uint8_t shift[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
    static const uint32_t k[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    uint32_t a = m->h[0], b = m->h[1], c = m->h[2], d = m->h[3], w[16];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] | (uint32_t)p[4 * i + 1] << 8 |
                                        (uint32_t)p[4 * i + 2] << 16 | (uint32_t)p[4 * i + 3] << 24;
    for (int i = 0; i < 64; i++) {
        uint32_t f; int g;
        if (i < 16) { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
        else { f = c ^ (b | ~d); g = (7 * i) & 15; }
        const int s = shift[(i / 16) * 4 + (i & 3)];
        const uint32_t x = a + f + k[i] + w[g];
        a = d; d = c; c = b;
        b += x << s | x >> (32 - s);
    }
    m->h[0] += a; m->h[1] += b; m->h[2] += c; m->h[3] += d;
}
static void md5_start(Md5 *m) { *m = (Md5){{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476}, 0, {0}}; }
static void md5_add(Md5 *m, const void *data, size_t len) {
    const uint8_t *p = data;
    size_t have = (size_t)(m->n & 63);
    m->n += len;
    if (have) {
        const size_t take = len < 64 - have ? len : 64 - have;
        memcpy(m->block + have, p, take);
        p += take; len -= take;
        if (have + take < 64) return;
        md5_block(m, m->block);
    }
    for (; len >= 64; p += 64, len -= 64) md5_block(m, p);
    memcpy(m->block, p, len);
}
static void md5_end(Md5 *m, uint8_t digest[16]) {
    const uint64_t bits = m->n * 8;
    static const uint8_t pad[64] = {0x80};
    md5_add(m, pad, 1 + ((119 - (size_t)(m->n & 63)) & 63));
    uint8_t size[8];
    for (int i = 0; i < 8; i++) size[i] = (uint8_t)(bits >> (8 * i));
    md5_add(m, size, 8);
    for (int i = 0; i < 16; i++) digest[i] = (uint8_t)(m->h[i / 4] >> (8 * (i & 3)));
}
void pes_md5(const void *data, size_t len, uint8_t digest[16]) {
    Md5 m;
    md5_start(&m); md5_add(&m, data, len); md5_end(&m, digest);
}

/* ---- tags --------------------------------------------------------------------------------- */
static size_t put_utf8(char out[64], size_t n, uint32_t c) {
    uint8_t b[4]; size_t k;
    if (c < 0x80) { b[0] = (uint8_t)c; k = 1; }
    else if (c < 0x800) { b[0] = (uint8_t)(0xC0 | c >> 6); b[1] = (uint8_t)(0x80 | (c & 63)); k = 2; }
    else if (c < 0x10000) { b[0] = (uint8_t)(0xE0 | c >> 12); b[1] = (uint8_t)(0x80 | (c >> 6 & 63)); b[2] = (uint8_t)(0x80 | (c & 63)); k = 3; }
    else { b[0] = (uint8_t)(0xF0 | c >> 18); b[1] = (uint8_t)(0x80 | (c >> 12 & 63)); b[2] = (uint8_t)(0x80 | (c >> 6 & 63)); b[3] = (uint8_t)(0x80 | (c & 63)); k = 4; }
    if (n + k > 63) return 64; /* full: nothing more is added */
    memcpy(out + n, b, k);
    return n + k;
}
/* A text of an ID3 frame: 0 Latin-1, 1 UTF-16 with mark, 2 UTF-16 big endian, 3 UTF-8. */
static void tag_text(char out[64], int encoding, const uint8_t *p, size_t len) {
    char t[64] = {0};
    size_t n = 0;
    if (encoding == 1 || encoding == 2) {
        int big = encoding == 2;
        if (len >= 2 && p[0] == 0xFF && p[1] == 0xFE) { big = 0; p += 2; len -= 2; }
        else if (len >= 2 && p[0] == 0xFE && p[1] == 0xFF) { big = 1; p += 2; len -= 2; }
        for (size_t i = 0; i + 1 < len && n < 64; i += 2) {
            uint32_t c = big ? (uint32_t)p[i] << 8 | p[i + 1] : (uint32_t)p[i + 1] << 8 | p[i];
            if (!c) break;
            if (c >= 0xD800 && c < 0xDC00 && i + 3 < len) {
                const uint32_t d = big ? (uint32_t)p[i + 2] << 8 | p[i + 3] : (uint32_t)p[i + 3] << 8 | p[i + 2];
                c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
                i += 2;
            }
            n = put_utf8(t, n, c);
        }
    } else if (encoding == 3) {
        for (size_t i = 0; i < len && p[i];) {
            size_t k = p[i] < 0x80 ? 1 : p[i] < 0xE0 ? 2 : p[i] < 0xF0 ? 3 : 4;
            if (i + k > len || n + k > 63) break;
            memcpy(t + n, p + i, k);
            n += k; i += k;
        }
    } else {
        for (size_t i = 0; i < len && p[i] && n < 64; i++) n = put_utf8(t, n, p[i]);
    }
    size_t end = strlen(t);
    while (end && (unsigned char)t[end - 1] <= ' ') t[--end] = 0;
    if (end) memcpy(out, t, 64);
}
void pes_music_tags(const uint8_t *head, size_t len, const uint8_t *tail128, const char *file_name,
                    char title[64], char artist[64]) {
    title[0] = artist[0] = 0;
    memset(title, 0, 64); memset(artist, 0, 64);
    if (len > 10 && !memcmp(head, "ID3", 3) && head[3] >= 2 && head[3] <= 4) {
        const int version = head[3];
        size_t end = 10 + ((size_t)(head[6] & 127) << 21 | (size_t)(head[7] & 127) << 14 |
                           (size_t)(head[8] & 127) << 7 | (head[9] & 127));
        if (end > len) end = len;
        size_t at = 10;
        if (version > 2 && (head[5] & 0x40) && at + 4 <= end) { /* extended header */
            size_t x = (size_t)head[at] << 24 | (size_t)head[at + 1] << 16 | (size_t)head[at + 2] << 8 | head[at + 3];
            at += version == 3 ? x + 4 : ((size_t)(head[at] & 127) << 21 | (size_t)(head[at + 1] & 127) << 14 |
                                          (size_t)(head[at + 2] & 127) << 7 | (head[at + 3] & 127));
        }
        const size_t frame = version == 2 ? 6 : 10, id = version == 2 ? 3 : 4;
        while (at + frame <= end && head[at]) {
            const uint8_t *h = head + at;
            const size_t size = version == 2 ? (size_t)h[3] << 16 | (size_t)h[4] << 8 | h[5]
                              : version == 3 ? (size_t)h[4] << 24 | (size_t)h[5] << 16 | (size_t)h[6] << 8 | h[7]
                              : (size_t)(h[4] & 127) << 21 | (size_t)(h[5] & 127) << 14 | (size_t)(h[6] & 127) << 7 | (h[7] & 127);
            if (!size || size > end - at - frame) break;
            if (!memcmp(h, version == 2 ? "TT2" : "TIT2", id)) tag_text(title, h[frame], h + frame + 1, size - 1);
            if (!memcmp(h, version == 2 ? "TP1" : "TPE1", id)) tag_text(artist, h[frame], h + frame + 1, size - 1);
            at += frame + size;
        }
    }
    if (tail128 && !memcmp(tail128, "TAG", 3)) {
        if (!title[0]) tag_text(title, 0, tail128 + 3, 30);
        if (!artist[0]) tag_text(artist, 0, tail128 + 33, 30);
    }
    if (title[0]) return;
    /* "Artist - Title.mp3", else the whole name is the title. */
    const char *dot = strrchr(file_name, '.'), *dash = strstr(file_name, " - ");
    const size_t stem = dot ? (size_t)(dot - file_name) : strlen(file_name);
    size_t from = 0;
    if (dash && (size_t)(dash - file_name) < stem) {
        if (!artist[0]) tag_text(artist, 3, (const uint8_t *)file_name, (size_t)(dash - file_name));
        from = (size_t)(dash - file_name) + 3;
    }
    tag_text(title, 3, (const uint8_t *)file_name + from, stem - from);
}

/* ---- loudness (ITU-R BS.1770, 48 kHz) ------------------------------------------------------ */
#define STEP (PES_MUSIC_RATE / 10)      /* 100 ms */
/* Mean square of the two weighted channels together, per 100 ms; NULL if too short. */
static double *powers(const int16_t *pcm, size_t frames, size_t *count) {
    const size_t n = frames / STEP;
    double *out = n ? calloc(n, sizeof(*out)) : NULL;
    if (!out) return NULL;
    for (int ch = 0; ch < 2; ch++) {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, z1 = 0, z2 = 0;
        for (size_t i = 0; i < n * STEP; i++) {
            const double x = pcm[2 * i + ch] / 32768.0;
            const double y = 1.53512485958697 * x - 2.69169618940638 * x1 + 1.19839281085285 * x2 +
                             1.69065929318241 * y1 - 0.73248077421585 * y2;
            const double z = y - 2 * y1 + y2 + 1.99004745483398 * z1 - 0.99007225036621 * z2;
            x2 = x1; x1 = x; y2 = y1; y1 = y; z2 = z1; z1 = z;
            out[i / STEP] += z * z / STEP;
        }
    }
    *count = n;
    return out;
}
double pes_music_loudness(const int16_t *pcm, size_t frames) {
    size_t n = 0;
    double *p = powers(pcm, frames, &n);
    if (!p || n < 4) { free(p); return -70; }
    double gate = pow(10, (-70 + 0.691) / 10), result = -70;
    for (int pass = 0; pass < 2; pass++) {
        double sum = 0; size_t used = 0;
        for (size_t i = 0; i + 4 <= n; i++) {
            const double block = (p[i] + p[i + 1] + p[i + 2] + p[i + 3]) / 4;
            if (block > gate) { sum += block; used++; }
        }
        if (!used) break;
        result = -0.691 + 10 * log10(sum / used);
        gate = sum / used / 10; /* 10 dB under the first mean */
    }
    free(p);
    return result;
}
/* Where the loudest 20 seconds begin, leaving at least 30 seconds to play. */
uint32_t pes_music_loudest_ms(const int16_t *pcm, size_t frames) {
    size_t n = 0;
    double *p = powers(pcm, frames, &n);
    uint32_t best = 0;
    if (p && n > 300) {
        double sum = 0, most = 0;
        for (size_t i = 0; i < 200; i++) sum += p[i];
        most = sum;
        for (size_t at = 1; at + 300 <= n; at++) {
            sum += p[at + 199] - p[at - 1];
            if (sum > most * 1.0001) { most = sum; best = (uint32_t)(at * 100); }
        }
    }
    free(p);
    return best;
}
/* To the licensed songs' loudness; what would clip is bent below full scale. */
static void match_volume(int16_t *pcm, size_t frames) {
    const double loudness = pes_music_loudness(pcm, frames);
    if (loudness <= -69) return; /* silence */
    double gain = pow(10, (PES_MUSIC_LUFS - loudness) / 20);
    if (gain > 10) gain = 10; /* +20 dB: more would mostly raise noise */
    for (size_t i = 0; i < frames * 2; i++) {
        double x = pcm[i] / 32768.0 * gain;
        const double a = fabs(x);
        if (a > 0.9) x = (x < 0 ? -1 : 1) * (0.9 + 0.09999 * tanh((a - 0.9) / 0.1));
        pcm[i] = (int16_t)lrint(x * 32767);
    }
}

/* ---- ADX ---------------------------------------------------------------------------------- */
static void be16at(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void be32at(uint8_t *p, uint32_t v) { be16at(p, v >> 16); be16at(p + 2, v); }
static uint8_t *adx_encode(const int16_t *pcm, uint32_t frames, size_t *out_len) {
    const double pi = 3.14159265358979323846;
    const double a = sqrt(2.0) - cos(2 * pi * 500 / PES_MUSIC_RATE), b = sqrt(2.0) - 1;
    const double c = (a - sqrt((a + b) * (a - b))) / b;
    const int c1 = (int)floor(c * 8192), c2 = (int)floor(-(c * c) * 4096);
    const size_t blocks = (frames + 31) / 32, len = ADX_START + blocks * 36 + 18;
    uint8_t *out = calloc(1, len);
    if (!out) return NULL;
    be16at(out, 0x8000); be16at(out + 2, ADX_START - 4);
    out[4] = 3; out[5] = 18; out[6] = 4; out[7] = 2;
    be32at(out + 8, PES_MUSIC_RATE); be32at(out + 12, frames);
    be16at(out + 16, 500); out[18] = 3;
    memcpy(out + ADX_START - 6, "(c)CRI", 6);
    int history[2][2] = {{0, 0}, {0, 0}};
    uint8_t *at = out + ADX_START;
    for (size_t block = 0; block < blocks; block++)
        for (int ch = 0; ch < 2; ch++) {
            int s[32], peak = 0, p1 = history[ch][0], p2 = history[ch][1];
            for (int i = 0; i < 32; i++) {
                const size_t n = block * 32 + (size_t)i;
                s[i] = n < frames ? pcm[n * 2 + ch] : 0;
                const int error = abs(s[i] - ((c1 * p1 + c2 * p2) >> 12));
                if (error > peak) peak = error;
                p2 = p1; p1 = s[i];
            }
            int scale = (peak + 6) / 7;
            if (scale < 1) scale = 1;
            if (scale > 0x1FFF) scale = 0x1FFF;
            be16at(at, (uint32_t)scale - 1);
            int h1 = history[ch][0], h2 = history[ch][1];
            for (int i = 0; i < 32; i++) {
                const int prediction = (c1 * h1 + c2 * h2) >> 12;
                int n = (int)lrint((double)(s[i] - prediction) / scale);
                n = n < -8 ? -8 : n > 7 ? 7 : n;
                int v = prediction + n * scale;
                v = v < -32768 ? -32768 : v > 32767 ? 32767 : v;
                h2 = h1; h1 = v;
                at[2 + i / 2] |= (uint8_t)((n & 15) << (i & 1 ? 0 : 4));
            }
            history[ch][0] = h1; history[ch][1] = h2;
            at += 18;
        }
    be16at(at, 0x8001); be16at(at + 2, 14);
    *out_len = len;
    return out;
}

/* ---- MP3 decoding ------------------------------------------------------------------------- */
#ifdef _WIN32
/* Media Foundation is looked up when an MP3 has to be converted, not linked: Windows N editions lack it until the
 * Media Feature Pack is installed, and the game must still start there. */
static struct {
    HRESULT (WINAPI *startup)(ULONG, DWORD);
    HRESULT (WINAPI *shutdown)(void);
    HRESULT (WINAPI *media_type)(IMFMediaType **);
    HRESULT (WINAPI *reader)(LPCWSTR, IMFAttributes *, IMFSourceReader **);
} mf;
#define MF_FIND(field, dll, name) \
    (mf.field = (__typeof__(mf.field))(void (*)(void))GetProcAddress(dll, name))
static int mf_load(void) {
    static int state;
    if (!state) {
        const HMODULE plat = LoadLibraryExA("mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const HMODULE rw = LoadLibraryExA("mfreadwrite.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        state = plat && rw && MF_FIND(startup, plat, "MFStartup") && MF_FIND(shutdown, plat, "MFShutdown") &&
                MF_FIND(media_type, plat, "MFCreateMediaType") && MF_FIND(reader, rw, "MFCreateSourceReaderFromURL") ? 1 : -1;
        if (state < 0) printf("Sidest: music: this Windows has no media components (install the Media Feature Pack)\n");
    }
    return state > 0;
}

static int decode_mf(const char *path, int16_t **pcm, size_t *frames) {
    wchar_t w[1100];
    if (!mf_load() || !widen(path, w, 1100)) return -1;
    const HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(mf.startup(MF_VERSION, MFSTARTUP_LITE))) { if (SUCCEEDED(com)) CoUninitialize(); return -1; }
    IMFSourceReader *reader = NULL;
    IMFMediaType *type = NULL;
    int16_t *out = NULL;
    size_t size = 0, cap = 0;
    int ok = 0;
    if (SUCCEEDED(mf.reader(w, NULL, &reader)) && SUCCEEDED(mf.media_type(&type))) {
        IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, PES_MUSIC_RATE);
        IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_NUM_CHANNELS, 2);
        IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFSourceReader_SetStreamSelection(reader, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        IMFSourceReader_SetStreamSelection(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
        ok = SUCCEEDED(IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, type));
    }
    while (ok) {
        DWORD flags = 0;
        IMFSample *sample = NULL;
        IMFMediaBuffer *buffer = NULL;
        if (FAILED(IMFSourceReader_ReadSample(reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &sample))) { ok = 0; break; }
        if (sample && SUCCEEDED(IMFSample_ConvertToContiguousBuffer(sample, &buffer))) {
            BYTE *data = NULL;
            DWORD bytes = 0;
            if (SUCCEEDED(IMFMediaBuffer_Lock(buffer, &data, NULL, &bytes))) {
                if (size + bytes > cap) {
                    cap = (size + bytes) * 2;
                    int16_t *grown = cap <= (size_t)PES_MUSIC_RATE * 4 * 3600 ? realloc(out, cap) : NULL; /* up to half an hour */
                    if (grown) out = grown; else ok = 0;
                }
                if (ok) { memcpy((uint8_t *)out + size, data, bytes); size += bytes; }
                IMFMediaBuffer_Unlock(buffer);
            }
        }
        if (buffer) IMFMediaBuffer_Release(buffer);
        if (sample) IMFSample_Release(sample);
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if (type) IMFMediaType_Release(type);
    if (reader) IMFSourceReader_Release(reader);
    mf.shutdown();
    if (SUCCEEDED(com)) CoUninitialize();
    if (!ok || size < 4) { free(out); return -1; }
    *pcm = out; *frames = size / 4;
    return 0;
}
pes_music_decoder pes_music_decode = decode_mf;
#else
static int decode_none(const char *path, int16_t **pcm, size_t *frames) { (void)path; (void)pcm; (void)frames; return -1; }
pes_music_decoder pes_music_decode = decode_none;
#endif

/* ---- the folder --------------------------------------------------------------------------- */
typedef struct { char *path, *name; } Found;
typedef struct { Found *items; size_t n; } Files;
static int ends_mp3(const char *name) {
    const size_t n = strlen(name);
    return n > 4 && name[n - 4] == '.' && (name[n - 3] | 32) == 'm' && (name[n - 2] | 32) == 'p' && name[n - 1] == '3';
}
static void found(Files *f, const char *path, const char *name) {
    Found *p = realloc(f->items, (f->n + 1) * sizeof(*p));
    if (!p) return;
    f->items = p;
    Found x = {malloc(strlen(path) + 1), malloc(strlen(name) + 1)};
    if (!x.path || !x.name) { free(x.path); free(x.name); return; }
    strcpy(x.path, path); strcpy(x.name, name);
    f->items[f->n++] = x;
}
static void list_mp3(Files *f, const char *dir, int depth) {
#ifdef _WIN32
    char pattern[1100];
    wchar_t w[1100];
    WIN32_FIND_DATAW d;
    if ((size_t)snprintf(pattern, sizeof(pattern), "%s/*", dir) >= sizeof(pattern) || !widen(pattern, w, 1100)) return;
    HANDLE h = FindFirstFileW(w, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char name[780], path[1100];
        if (d.cFileName[0] == L'.' || d.cFileName[0] == L'_') continue;
        if (!WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, name, sizeof(name), NULL, NULL)) continue;
        if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir, name) >= sizeof(path)) continue;
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth < 4) list_mp3(f, path, depth + 1); }
        else if (ends_mp3(name)) found(f, path, name);
    } while (FindNextFileW(h, &d));
    FindClose(h);
#else
    DIR *h = opendir(dir);
    if (!h) return;
    for (struct dirent *d; (d = readdir(h));) {
        char path[1100];
        struct stat s;
        if (d->d_name[0] == '.' || d->d_name[0] == '_') continue;
        if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir, d->d_name) >= sizeof(path) || stat(path, &s)) continue;
        if (S_ISDIR(s.st_mode)) { if (depth < 4) list_mp3(f, path, depth + 1); }
        else if (ends_mp3(d->d_name)) found(f, path, d->d_name);
    }
    closedir(h);
#endif
}
static int lower_ascii(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int by_name(const void *a, const void *b) {
    const char *p = ((const Found *)a)->name, *q = ((const Found *)b)->name;
    while (*p && lower_ascii((unsigned char)*p) == lower_ascii((unsigned char)*q)) { p++; q++; }
    const int d = lower_ascii((unsigned char)*p) - lower_ascii((unsigned char)*q);
    return d ? d : strcmp(((const Found *)a)->path, ((const Found *)b)->path);
}
static uint32_t name_hash(const char *s) { /* FNV-1a, letter case ignored */
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint32_t)lower_ascii((unsigned char)*s)) * 16777619u;
    return h;
}

/* The converted file and what was read from the MP3, so that it is done once. */
static int convert(const Found *file, pes_song *song) {
    uint64_t size, time, adx_size, adx_time;
    if (music_stat(file->path, &size, &time)) return -1;
    char note[1024], stamp[96];
    if ((size_t)snprintf(song->adx, sizeof(song->adx), "%s/%s.adx", cache_dir, song->cue) >= sizeof(song->adx) ||
        (size_t)snprintf(note, sizeof(note), "%s/%s.txt", cache_dir, song->cue) >= sizeof(note)) return -1;
    snprintf(stamp, sizeof(stamp), "%d %llu %llu\n", VERSION, (unsigned long long)size, (unsigned long long)time);
    size_t len = 0;
    char *old = (char *)read_file(note, &len);
    if (old && !strncmp(old, stamp, strlen(stamp)) && !music_stat(song->adx, &adx_size, &adx_time)) {
        char *p = old + strlen(stamp);
        unsigned samples = 0, offset = 0;
        char *title = strchr(p, '\n'), *artist = title ? strchr(title + 1, '\n') : NULL, *end = artist ? strchr(artist + 1, '\n') : NULL;
        if (end && sscanf(p, "%u %u", &samples, &offset) == 2) {
            *artist = *end = 0;
            snprintf(song->title, sizeof(song->title), "%.63s", title + 1);
            snprintf(song->artist, sizeof(song->artist), "%.63s", artist + 1);
            song->samples = samples; song->offset_ms = offset;
            free(old);
            return 0;
        }
    }
    free(old);

    printf("Sidest: music: converting %s\n", file->name);
    fflush(stdout);
    size_t mp3_len = 0;
    uint8_t *mp3 = read_file(file->path, &mp3_len);
    if (!mp3) return -1;
    pes_music_tags(mp3, mp3_len, mp3_len >= 128 ? mp3 + mp3_len - 128 : NULL, file->name, song->title, song->artist);
    free(mp3);
    int16_t *pcm = NULL;
    size_t frames = 0;
    if (pes_music_decode(file->path, &pcm, &frames) || !frames || frames > 0x7FFFFFF) { free(pcm); return -1; }
    match_volume(pcm, frames);
    song->samples = (uint32_t)frames;
    song->offset_ms = pes_music_loudest_ms(pcm, frames);
    size_t adx_len = 0;
    uint8_t *adx = adx_encode(pcm, song->samples, &adx_len);
    free(pcm);
    int bad = !adx || write_file(song->adx, adx, adx_len);
    free(adx);
    char text[320];
    snprintf(text, sizeof(text), "%s%u %u\n%s\n%s\n", stamp, song->samples, song->offset_ms, song->title, song->artist);
    return bad || write_file(note, text, strlen(text)) ? -1 : 0;
}

static void read_ticks(void);
int pes_music_scan(const char *sidest_dir) {
    song_count = 0;
    memset(songs, 0, sizeof(songs));
    if (!sidest_dir) return 0;
#ifdef _WIN32
    char wide_dir[900];
    if (recode(sidest_dir, CP_ACP, CP_UTF8, wide_dir, sizeof(wide_dir))) return 0;
    sidest_dir = wide_dir;
#endif
    if ((size_t)snprintf(music_dir, sizeof(music_dir), "%s/music", sidest_dir) >= sizeof(music_dir)) return 0;
    Files f = {0};
    list_mp3(&f, music_dir, 0);
    if (f.n) {
        snprintf(cache_dir, sizeof(cache_dir), "%s/_converted", sidest_dir);
        music_mkdir(cache_dir);
        snprintf(cache_dir, sizeof(cache_dir), "%s/_converted/@music", sidest_dir);
        music_mkdir(cache_dir);
        qsort(f.items, f.n, sizeof(*f.items), by_name);
    }
    size_t left = 0;
    for (size_t i = 0; i < f.n; i++) {
        pes_song s = {0};
        snprintf(s.cue, sizeof(s.cue), "BGM0_MP3_%08X", name_hash(f.items[i].name));
        int again = 0;
        for (int k = 0; k < song_count; k++) again |= !strcmp(songs[k].cue, s.cue);
        if (again) printf("Sidest: music: %s is there twice; used once\n", f.items[i].name);
        else if (song_count == PES_MUSIC_MAX) left++;
        else if (convert(&f.items[i], &s)) printf("Sidest: music: %s could not be converted; not used\n", f.items[i].name);
        else songs[song_count++] = s;
    }
    if (left) printf("Sidest: music: the game takes %d songs; %zu more (last by name) are not used\n", PES_MUSIC_MAX, left);
    if (song_count) printf("Sidest: music: %d song(s) added to the soundtrack\n", song_count);
    for (size_t i = 0; i < f.n; i++) { free(f.items[i].path); free(f.items[i].name); }
    free(f.items);
    read_ticks();
    return song_count;
}

/* ---- unticked songs ----------------------------------------------------------------------- */
static void apply_ticks(void) {
    memset(unticked, 0, sizeof(unticked));
    for (int i = 0; i < unticked_count; i++)
        for (int k = 0; k < song_count; k++)
            if (!strcmp(unticked_names[i], songs[k].cue)) unticked[k][unticked_lists[i]] = 1;
}
static void remember(const char *cue, int list) {
    if (unticked_count >= PES_MUSIC_MAX * 2 || list < 0 || list > 1) return;
    snprintf(unticked_names[unticked_count], 32, "%.31s", cue);
    unticked_lists[unticked_count++] = (uint8_t)list;
}
static void read_ticks(void) {
    unticked_count = 0;
    char path[1024];
    snprintf(path, sizeof(path), "%s/.unticked.txt", music_dir);
    size_t len = 0;
    char *text = (char *)read_file(path, &len);
    for (char *p = text; p && *p;) {
        char cue[32];
        int list;
        if (sscanf(p, "%d %31s", &list, cue) == 2) remember(cue, list);
        p = strchr(p, '\n');
        if (p) p++;
    }
    free(text);
    apply_ticks();
}
int pes_music_unticked(const char *cue, int list) {
    for (int k = 0; k < song_count; k++)
        if (!strcmp(cue, songs[k].cue)) return unticked[k][list & 1];
    return 0;
}
/* The soundtrack screen was saved with these songs ticked (lists[i]: 0 menu, 1 highlights). */
void pes_music_set_ticks(const char *const *cues, const uint8_t *lists, size_t count) {
    if (!count || !song_count) return;
    char names[PES_MUSIC_MAX * 2][32];
    uint8_t which[PES_MUSIC_MAX * 2];
    const int old = unticked_count;
    memcpy(names, unticked_names, sizeof(names));
    memcpy(which, unticked_lists, sizeof(which));
    unticked_count = 0;
    for (int k = 0; k < song_count; k++)
        for (int list = 0; list < 2; list++) {
            size_t i = 0;
            while (i < count && (lists[i] != list || strcmp(cues[i], songs[k].cue))) i++;
            if (i == count) remember(songs[k].cue, list);
        }
    for (int i = 0; i < old; i++) { /* keep what was said about songs that are away */
        int here = 0;
        for (int k = 0; k < song_count; k++) here |= !strcmp(names[i], songs[k].cue);
        if (!here) remember(names[i], which[i]);
    }
    apply_ticks();
    char text[PES_MUSIC_MAX * 2 * 40], path[1024];
    size_t n = 0;
    text[0] = 0;
    for (int i = 0; i < unticked_count; i++)
        n += (size_t)snprintf(text + n, sizeof(text) - n, "%d %s\n", unticked_lists[i], unticked_names[i]);
    snprintf(path, sizeof(path), "%s/.unticked.txt", music_dir);
    write_file(path, text, n);
}

/* ---- CRI @UTF tables ---------------------------------------------------------------------- */
typedef struct { uint64_t n; const uint8_t *p; uint32_t len; } Cell; /* number; or a string or blob */
typedef struct {
    const uint8_t *b;
    char *name;
    unsigned version, ncols;
    uint32_t nrows, cap;
    struct { uint8_t flags; const char *name; Cell constant; } col[96];
    Cell *cell; /* nrows x ncols */
    int bad;
} Table;
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static size_t width(int type) {
    static const uint8_t w[16] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 4, 8};
    return w[type & 15];
}
static void table_free(Table *t) { free(t->cell); t->cell = NULL; }
/* One value at b+at; strings and blobs point into the table. */
static int read_cell(const uint8_t *b, size_t len, size_t at, int type, uint32_t str_off, uint32_t data_off, Cell *c) {
    *c = (Cell){0};
    if (at + width(type) > len) return -1;
    if (type == 0xA) {
        const uint64_t o = 8ull + str_off + rd32(b + at);
        if (o >= len || !memchr(b + o, 0, len - o)) return -1;
        c->p = b + o; c->len = (uint32_t)strlen((const char *)b + o);
    } else if (type == 0xB) {
        const uint64_t o = 8ull + data_off + rd32(b + at), n = rd32(b + at + 4);
        if (n && o + n > len) return -1;
        c->p = n ? b + o : b; c->len = (uint32_t)n;
    } else
        for (size_t i = 0; i < width(type); i++) c->n = c->n << 8 | b[at + i];
    return 0;
}
static int table_read(Table *t, const uint8_t *b, size_t len) {
    memset(t, 0, sizeof(*t));
    if (len < 32 || memcmp(b, "@UTF", 4)) return -1;
    t->b = b;
    t->version = rd16(b + 8);
    const uint32_t rows_off = rd16(b + 10), str_off = rd32(b + 12), data_off = rd32(b + 16), name_at = rd32(b + 20);
    t->ncols = rd16(b + 24);
    const uint32_t row_width = rd16(b + 26);
    t->nrows = t->cap = rd32(b + 28);
    if (t->ncols > 96 || t->nrows > 4096 || 8ull + str_off + name_at >= len ||
        8ull + rows_off + (uint64_t)row_width * t->nrows > len) return -1;
    t->name = (char *)b + 8 + str_off + name_at;
    size_t at = 32, per_row = 0;
    for (unsigned i = 0; i < t->ncols; i++) {
        if (at + 5 > len) return -1;
        t->col[i].flags = b[at];
        const uint64_t name = 8ull + str_off + rd32(b + at + 1);
        at += 5;
        if (name >= len) return -1;
        t->col[i].name = (const char *)b + name;
        if ((t->col[i].flags & 0xF0) == 0x30) {
            if (read_cell(b, len, at, t->col[i].flags & 15, str_off, data_off, &t->col[i].constant)) return -1;
            at += width(t->col[i].flags & 15);
        } else if ((t->col[i].flags & 0xF0) == 0x50) per_row += width(t->col[i].flags & 15);
    }
    if (per_row > row_width) return -1;
    t->cell = calloc((size_t)t->nrows * t->ncols + 1, sizeof(Cell));
    if (!t->cell) return -1;
    for (uint32_t r = 0; r < t->nrows; r++) {
        size_t p = 8 + (size_t)rows_off + (size_t)r * row_width;
        for (unsigned i = 0; i < t->ncols; i++) {
            Cell *c = &t->cell[(size_t)r * t->ncols + i];
            const int type = t->col[i].flags & 15, storage = t->col[i].flags & 0xF0;
            if (storage == 0x50) {
                if (read_cell(b, len, p, type, str_off, data_off, c)) { table_free(t); return -1; }
                p += width(type);
            } else if (storage == 0x30) *c = t->col[i].constant;
            else if (type == 0xA) c->p = (const uint8_t *)"";
            else if (type == 0xB) c->p = b;
        }
    }
    return 0;
}
static int column(const Table *t, const char *name) {
    for (unsigned i = 0; i < t->ncols; i++) if (!strcmp(t->col[i].name, name)) return (int)i;
    return -1;
}
static Cell *at_cell(Table *t, uint32_t row, const char *name) {
    static Cell none;
    const int c = column(t, name);
    if (c < 0 || row >= t->nrows) { t->bad = 1; none = (Cell){0}; return &none; }
    return &t->cell[(size_t)row * t->ncols + (unsigned)c];
}
/* A new last row, a copy of row `like`. */
static uint32_t add_row(Table *t, uint32_t like) {
    if (like >= t->nrows) { t->bad = 1; return 0; }
    if (t->nrows == t->cap) {
        Cell *c = realloc(t->cell, ((size_t)t->cap * 2 + 8) * t->ncols * sizeof(Cell));
        if (!c) { t->bad = 1; return like; }
        t->cell = c; t->cap = t->cap * 2 + 8;
    }
    memcpy(t->cell + (size_t)t->nrows * t->ncols, t->cell + (size_t)like * t->ncols, t->ncols * sizeof(Cell));
    return t->nrows++;
}
typedef struct { uint8_t *b; size_t n, cap; int bad; } Out;
static void put(Out *o, const void *p, size_t n) {
    if (o->bad) return;
    if (o->n + n > o->cap) {
        size_t cap = o->cap ? o->cap * 2 : 1024;
        while (cap < o->n + n) cap *= 2;
        uint8_t *b = realloc(o->b, cap);
        if (!b) { o->bad = 1; return; }
        o->b = b; o->cap = cap;
    }
    if (p) memcpy(o->b + o->n, p, n); else memset(o->b + o->n, 0, n);
    o->n += n;
}
static void put_number(Out *o, uint64_t v, size_t n) {
    uint8_t b[8];
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
    put(o, b, n);
}
static void pad_to(Out *o, size_t unit, size_t lead) { while (!o->bad && (lead + o->n) % unit) put(o, NULL, 1); }
static uint32_t pool_string(Out *pool, const uint8_t *s, size_t n) {
    for (size_t at = 0; at < pool->n;) {
        const size_t l = strlen((const char *)pool->b + at);
        if (l == n && !memcmp(pool->b + at, s, n)) return (uint32_t)at;
        at += l + 1;
    }
    const uint32_t at = (uint32_t)pool->n;
    put(pool, s, n); put(pool, NULL, 1);
    return at;
}
static void put_cell(Out *o, Out *pool, Out *data, int type, const Cell *c) {
    if (type == 0xA) put_number(o, pool_string(pool, c->p, c->len), 4);
    else if (type == 0xB) {
        if (c->len) pad_to(data, 32, 0);
        put_number(o, c->len ? data->n : 0, 4);
        put_number(o, c->len, 4);
        if (c->len) put(data, c->p, c->len);
    } else put_number(o, c->n, width(type));
}
static int same_cell(const Cell *a, const Cell *b, int type) {
    return type == 0xA || type == 0xB ? a->len == b->len && !memcmp(a->p, b->p, a->len) : a->n == b->n;
}
/* A constant column stays one while every row still has its value. `align` is that of the data. */
static uint8_t *table_write(Table *t, size_t align, size_t *out_len) {
    Out pool = {0}, defs = {0}, rows = {0}, data = {0}, out = {0};
    pool_string(&pool, (const uint8_t *)"<NULL>", 6);
    const uint32_t name_at = pool_string(&pool, (const uint8_t *)t->name, strlen(t->name));
    uint8_t per_row[96];
    size_t row_width = 0;
    for (unsigned i = 0; i < t->ncols; i++) {
        const int type = t->col[i].flags & 15;
        int storage = t->col[i].flags & 0xF0;
        const Cell zero = {0, (const uint8_t *)"", 0};
        for (uint32_t r = 0; r < t->nrows && storage != 0x50; r++)
            if (!same_cell(&t->cell[(size_t)r * t->ncols + i], storage == 0x30 ? &t->col[i].constant : &zero, type)) storage = 0x50;
        per_row[i] = storage == 0x50;
        if (per_row[i]) row_width += width(type);
        const uint8_t flags = (uint8_t)(storage | type);
        put(&defs, &flags, 1);
        put_number(&defs, pool_string(&pool, (const uint8_t *)t->col[i].name, strlen(t->col[i].name)), 4);
        if (storage == 0x30) put_cell(&defs, &pool, &data, type, &t->col[i].constant);
    }
    for (uint32_t r = 0; r < t->nrows; r++)
        for (unsigned i = 0; i < t->ncols; i++)
            if (per_row[i]) put_cell(&rows, &pool, &data, t->col[i].flags & 15, &t->cell[(size_t)r * t->ncols + i]);
    const size_t rows_off = 24 + defs.n, str_off = rows_off + rows.n;
    size_t data_off = str_off + pool.n;
    while ((8 + data_off) % align) { put(&pool, NULL, 1); data_off++; }
    pad_to(&data, 8, 0);
    put(&out, "@UTF", 4);
    put_number(&out, data_off + data.n, 4);
    put_number(&out, t->version, 2); put_number(&out, rows_off, 2);
    put_number(&out, str_off, 4); put_number(&out, data_off, 4); put_number(&out, name_at, 4);
    put_number(&out, t->ncols, 2); put_number(&out, row_width, 2); put_number(&out, t->nrows, 4);
    put(&out, defs.b, defs.n); put(&out, rows.b, rows.n); put(&out, pool.b, pool.n); put(&out, data.b, data.n);
    const int bad = t->bad || pool.bad || defs.bad || rows.bad || data.bad || out.bad || row_width > 0xFFFF || rows_off > 0xFFFF;
    free(pool.b); free(defs.b); free(rows.b); free(data.b);
    if (bad) { free(out.b); return NULL; }
    *out_len = out.n;
    return out.b;
}

/* ---- the cue sheet ------------------------------------------------------------------------ */
enum { CUE, NAME, WAVE, SYNTH, COMMAND, TRACK, SEQUENCE, HASH, AFS, SUBTABLES };
static const char *const subtable[SUBTABLES] = {"CueTable", "CueNameTable", "WaveformTable", "SynthTable", "CommandTable",
                                                "TrackTable", "SequenceTable", "StreamAwbHash", "StreamAwbAfs2Header"};
static uint32_t le(const uint8_t *p, unsigned n) {
    uint32_t v = 0;
    while (n--) v = v << 8 | p[n];
    return v;
}
static void set_le(uint8_t *p, uint32_t v, unsigned n) { for (unsigned i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static int name_order(const void *a, const void *b) {
    const Cell *p = a, *q = b; /* the name is the first column */
    const int d = memcmp(p->p, q->p, p->len < q->len ? p->len : q->len);
    return d ? d : (int)p->len - (int)q->len;
}
/* Copies `n` bytes into the new wave bank, adding them to its MD5. */
static int copy(FILE *to, FILE *from, uint64_t n, Md5 *md5) {
    uint8_t block[65536];
    while (n) {
        const size_t want = n < sizeof(block) ? (size_t)n : sizeof(block);
        if (fread(block, 1, want, from) != want || fwrite(block, 1, want, to) != want) return -1;
        md5_add(md5, block, want);
        n -= want;
    }
    return 0;
}
static int zeros(FILE *to, uint64_t n, Md5 *md5) {
    static const uint8_t none[64];
    for (; n; n -= n < 64 ? n : 64) {
        const size_t want = n < 64 ? (size_t)n : 64;
        if (fwrite(none, 1, want, to) != want) return -1;
        md5_add(md5, none, want);
    }
    return 0;
}

static int build(const uint8_t *acb, size_t acb_len, FILE *awb, int64_t awb_off, int64_t awb_len,
                 const char *acb_path, const char *awb_path) {
    Table top, t[SUBTABLES];
    uint8_t *made[SUBTABLES] = {0}, *head = NULL, *new_head = NULL, *work = NULL, *result = NULL;
    FILE *to = NULL;
    int ok = 0;
    memset(t, 0, sizeof(t));
    if (table_read(&top, acb, acb_len) || top.nrows != 1) goto done;
    for (int i = 0; i < SUBTABLES; i++) {
        const Cell *c = at_cell(&top, 0, subtable[i]);
        if (table_read(&t[i], c->p, c->len)) goto done;
    }
    if (column(&t[NAME], "CueName") != 0) goto done; /* name_order relies on it */

    /* The wave bank: AFS2 with 32-bit offsets and 16-bit ids. */
    uint8_t first[16];
    if (music_seek(awb, awb_off, SEEK_SET) || fread(first, 1, 16, awb) != 16 || memcmp(first, "AFS2", 4) ||
        first[5] != 4 || le(first + 6, 2) != 2) goto done;
    const uint32_t old = le(first + 8, 4), align = le(first + 12, 2);
    if (!old || old > 1024 || !align) goto done;
    const size_t head_len = 16 + old * 2 + (old + 1) * 4;
    head = malloc(head_len);
    if (!head || music_seek(awb, awb_off, SEEK_SET) || fread(head, 1, head_len, awb) != head_len) goto done;

    const uint32_t count = old + (uint32_t)song_count;
    const size_t new_len = 16 + count * 2 + (count + 1) * 4;
    new_head = calloc(1, new_len);
    if (!new_head) goto done;
    memcpy(new_head, head, 16);
    set_le(new_head + 8, count, 4);
    uint32_t id = 0;
    for (uint32_t i = 0; i < old; i++) {
        const uint32_t v = le(head + 16 + 2 * i, 2);
        set_le(new_head + 16 + 2 * i, v, 2);
        if (v >= id) id = v + 1;
    }
    uint8_t *ids = new_head + 16, *offsets = new_head + 16 + count * 2;
    const uint8_t *old_offsets = head + 16 + old * 2;
    uint64_t end = new_len;
    set_le(offsets, (uint32_t)end, 4);
    for (uint32_t i = 0; i < count; i++) {
        uint64_t size, time;
        if (i < old) {
            const uint64_t from = (le(old_offsets + 4 * i, 4) + (uint64_t)align - 1) / align * align;
            const uint64_t to_end = le(old_offsets + 4 * (i + 1), 4);
            if (to_end < from || to_end > (uint64_t)awb_len) goto done;
            size = to_end - from;
        } else if (music_stat(songs[i - old].adx, &size, &time)) goto done;
        end = (end + align - 1) / align * align + size;
        if (end > 0x7FFFFFFF) goto done;
        set_le(offsets + 4 * (i + 1), (uint32_t)end, 4);
    }

    /* The tables: each song is one wave, synth, note-on command, track, sequence, cue and name. */
    uint32_t cue_id = 0;
    for (uint32_t r = 0; r < t[CUE].nrows; r++)
        if (at_cell(&t[CUE], r, "CueId")->n >= cue_id) cue_id = (uint32_t)at_cell(&t[CUE], r, "CueId")->n + 1;
    static uint8_t command[PES_MUSIC_MAX][10], item[PES_MUSIC_MAX][4], track[PES_MUSIC_MAX][2];
    for (int k = 0; k < song_count; k++) {
        const pes_song *s = &songs[k];
        set_le(ids + 2 * (old + (uint32_t)k), id + (uint32_t)k, 2);
        const uint32_t wave = add_row(&t[WAVE], 0);
        at_cell(&t[WAVE], wave, "EncodeType")->n = 0; /* ADX */
        at_cell(&t[WAVE], wave, "Streaming")->n = 1;
        at_cell(&t[WAVE], wave, "NumChannels")->n = 2;
        at_cell(&t[WAVE], wave, "LoopFlag")->n = 0;
        at_cell(&t[WAVE], wave, "SamplingRate")->n = PES_MUSIC_RATE;
        at_cell(&t[WAVE], wave, "NumSamples")->n = s->samples;
        at_cell(&t[WAVE], wave, "StreamAwbId")->n = id + (uint32_t)k;
        /* the last synth of the game's own sheet has no command of its own: copy the one before */
        const uint32_t synth = add_row(&t[SYNTH], t[SYNTH].nrows > 1 ? 1 : 0);
        const uint32_t note = add_row(&t[COMMAND], 2 < t[COMMAND].nrows ? 2 : 0);
        const uint8_t on[10] = {0x07, 0xD0, 0x04, 0x00, 0x02, (uint8_t)(synth >> 8), (uint8_t)synth, 0, 0, 0};
        memcpy(command[k], on, sizeof(on));
        *at_cell(&t[COMMAND], note, "Command") = (Cell){0, command[k], sizeof(on)};
        const uint8_t ref[4] = {0x00, 0x01, (uint8_t)(wave >> 8), (uint8_t)wave};
        memcpy(item[k], ref, sizeof(ref));
        *at_cell(&t[SYNTH], synth, "ReferenceItems") = (Cell){0, item[k], sizeof(ref)};
        at_cell(&t[SYNTH], synth, "ControlWorkArea1")->n = synth;
        at_cell(&t[SYNTH], synth, "ControlWorkArea2")->n = synth;
        const uint32_t tr = add_row(&t[TRACK], 0);
        at_cell(&t[TRACK], tr, "EventIndex")->n = note;
        const uint32_t seq = add_row(&t[SEQUENCE], 0);
        track[k][0] = (uint8_t)(tr >> 8); track[k][1] = (uint8_t)tr;
        *at_cell(&t[SEQUENCE], seq, "TrackIndex") = (Cell){0, track[k], 2};
        at_cell(&t[SEQUENCE], seq, "ControlWorkArea1")->n = seq;
        at_cell(&t[SEQUENCE], seq, "ControlWorkArea2")->n = seq;
        const uint32_t cue = add_row(&t[CUE], 0);
        at_cell(&t[CUE], cue, "CueId")->n = cue_id + (uint32_t)k;
        at_cell(&t[CUE], cue, "ReferenceIndex")->n = seq;
        at_cell(&t[CUE], cue, "Length")->n = (uint64_t)s->samples * 1000 / PES_MUSIC_RATE;
        const uint32_t name = add_row(&t[NAME], 0);
        *at_cell(&t[NAME], name, "CueName") = (Cell){0, (const uint8_t *)s->cue, (uint32_t)strlen(s->cue)};
        at_cell(&t[NAME], name, "CueIndex")->n = cue;
    }
    for (int i = 0; i < SUBTABLES; i++) if (t[i].bad) goto done;
    qsort(t[NAME].cell, t[NAME].nrows, t[NAME].ncols * sizeof(Cell), name_order); /* searched by halves */

    /* The new wave bank, then what the sheet says about it. */
    to = music_open(awb_path, "wb");
    if (!to) goto done;
    Md5 md5;
    md5_start(&md5);
    if (fwrite(new_head, 1, new_len, to) != new_len) goto done;
    md5_add(&md5, new_head, new_len);
    uint64_t at = new_len;
    for (uint32_t i = 0; i < count; i++) {
        const uint64_t start = (at + align - 1) / align * align;
        const uint64_t size = le(offsets + 4 * (i + 1), 4) - start;
        if (zeros(to, start - at, &md5)) goto done;
        if (i < old) {
            const uint64_t from = (le(old_offsets + 4 * i, 4) + (uint64_t)align - 1) / align * align;
            if (music_seek(awb, awb_off + (int64_t)from, SEEK_SET) || copy(to, awb, size, &md5)) goto done;
        } else {
            FILE *f = music_open(songs[i - old].adx, "rb");
            const int bad = !f || copy(to, f, size, &md5);
            if (f) fclose(f);
            if (bad) goto done;
        }
        at = start + size;
    }
    if (fclose(to)) { to = NULL; goto done; }
    to = NULL;
    uint8_t digest[16];
    md5_end(&md5, digest);
    if (t[HASH].nrows < 1 || t[AFS].nrows < 1) goto done;
    *at_cell(&t[HASH], 0, "Hash") = (Cell){0, digest, 16};
    *at_cell(&t[AFS], 0, "Header") = (Cell){0, new_head, (uint32_t)new_len};
    for (int i = 0; i < SUBTABLES; i++) {
        size_t n = 0;
        made[i] = table_write(&t[i], 8, &n);
        if (!made[i]) goto done;
        *at_cell(&top, 0, subtable[i]) = (Cell){0, made[i], (uint32_t)n};
    }
    /* The room the game sets aside for the bank's table of contents grows with it. */
    if (column(&top, "StreamAwbTocWork") >= 0) {
        Cell *c = at_cell(&top, 0, "StreamAwbTocWork");
        work = calloc(1, c->len + 64u * (size_t)song_count);
        if (!work) goto done;
        *c = (Cell){0, work, c->len + 64u * (uint32_t)song_count};
    }
    size_t result_len = 0;
    result = table_write(&top, 32, &result_len);
    ok = result && !top.bad && !write_file(acb_path, result, result_len);
done:
    if (to) fclose(to);
    for (int i = 0; i < SUBTABLES; i++) { table_free(&t[i]); free(made[i]); }
    table_free(&top);
    free(head); free(new_head); free(work); free(result);
    return ok ? 0 : -1;
}

static int sheet(const uint8_t *acb, size_t acb_len, FILE *awb, int64_t awb_off, int64_t awb_len,
                 char *acb_path, char *awb_path, size_t cap) {
    /* One built sheet per source (the game has more than one archive with it). */
    Md5 md5;
    uint8_t source[16], wanted[16];
    pes_md5(acb, acb_len, source);
    md5_start(&md5);
    const int version = VERSION;
    md5_add(&md5, &version, sizeof(version));
    md5_add(&md5, source, sizeof(source));
    md5_add(&md5, &awb_len, sizeof(awb_len));
    for (int k = 0; k < song_count; k++) {
        uint64_t size = 0, time = 0;
        if (music_stat(songs[k].adx, &size, &time)) return -1;
        md5_add(&md5, songs[k].cue, strlen(songs[k].cue) + 1);
        md5_add(&md5, &size, sizeof(size));
        md5_add(&md5, &time, sizeof(time));
    }
    md5_end(&md5, wanted);
    char dir[960], key[1024], hex[33], old_hex[33] = {0};
    for (int i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02x", wanted[i]);
    snprintf(dir, sizeof(dir), "%s/%02x%02x%02x%02x", cache_dir, source[0], source[1], source[2], source[3]);
    music_mkdir(dir);
    if ((size_t)snprintf(acb_path, cap, "%s/bgm_p2p.acb", dir) >= cap || (size_t)snprintf(awb_path, cap, "%s/bgm_p2p.awb", dir) >= cap) return -1;
    snprintf(key, sizeof(key), "%s/built.txt", dir);
    FILE *f = music_open(key, "rb");
    if (f) {
        if (fread(old_hex, 1, 32, f) != 32) old_hex[0] = 0;
        fclose(f);
    }
    uint64_t size, time;
    if (strcmp(old_hex, hex) || music_stat(acb_path, &size, &time) || music_stat(awb_path, &size, &time)) {
        music_remove(key);
        if (build(acb, acb_len, awb, awb_off, awb_len, acb_path, awb_path) || write_file(key, hex, 32)) return -1;
    }
#ifdef _WIN32
    char narrow[1100];
    if (recode(acb_path, CP_UTF8, CP_ACP, narrow, sizeof(narrow)) || (size_t)snprintf(acb_path, cap, "%s", narrow) >= cap ||
        recode(awb_path, CP_UTF8, CP_ACP, narrow, sizeof(narrow)) || (size_t)snprintf(awb_path, cap, "%s", narrow) >= cap) return -1;
#endif
    return 0;
}
int pes_music_cue_sheet(const uint8_t *acb, size_t acb_len, FILE *awb, int64_t awb_off, int64_t awb_len,
                        char *acb_path, char *awb_path, size_t cap) {
    static int busy; /* the game stats and opens archives from several threads */
    if (!song_count) return -1;
    while (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE)) {}
    const int result = sheet(acb, acb_len, awb, awb_off, awb_len, acb_path, awb_path, cap);
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    return result;
}
