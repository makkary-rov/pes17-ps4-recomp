/* SPDX-License-Identifier: GPL-2.0-or-later */
/* MP3s in Sidest/music (runtime_music.c) and the bigger song list (title/cusa04957_music.h, P-004):
 * synthetic data only, no decoder and no game files. */
#include <assert.h>
#include "../src/runtime_music.c"
#include "title/cusa04957_music.h"

#define DIR_NAME "out/music-test-sidest"

/* ---- a stand-in decoder: two seconds quiet, then as long as the file says ------------------- */
static int decoded;
static int fake_decode(const char *path, int16_t **pcm, size_t *frames) {
    decoded++;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fclose(f);
    if (strstr(path, "Broken")) return -1;
    const size_t n = PES_MUSIC_RATE / 4;
    int16_t *p = calloc(n, 4);
    for (size_t i = 0; i < n; i++) p[2 * i] = p[2 * i + 1] = (int16_t)(1000 * sin(i * 2 * 3.14159265 * 997 / PES_MUSIC_RATE));
    *pcm = p; *frames = n;
    return 0;
}
static void song_file(const char *name, const void *data, size_t len) {
    char path[300];
    snprintf(path, sizeof(path), DIR_NAME "/music/%s", name);
    assert(!write_file(path, data, len));
}
static void clear(void) { /* what an earlier run left */
    static const char *const sub[] = {DIR_NAME "/music", DIR_NAME "/_converted/@music"};
    music_remove(DIR_NAME "/music/.unticked.txt");
    Files f = {0};
    list_mp3(&f, sub[0], 0);
    for (size_t i = 0; i < f.n; i++) {
        char path[400];
        music_remove(f.items[i].path);
        snprintf(path, sizeof(path), "%s/BGM0_MP3_%08X.adx", sub[1], name_hash(f.items[i].name));
        music_remove(path);
        snprintf(path, sizeof(path), "%s/BGM0_MP3_%08X.txt", sub[1], name_hash(f.items[i].name));
        music_remove(path);
        free(f.items[i].path); free(f.items[i].name);
    }
    free(f.items);
    music_mkdir("out");
    music_mkdir(DIR_NAME);
    music_mkdir(DIR_NAME "/music");
}

static void test_md5(void) {
    uint8_t d[16];
    static const uint8_t abc[16] = {0x90, 0x01, 0x50, 0x98, 0x3c, 0xd2, 0x4f, 0xb0, 0xd6, 0x96, 0x3f, 0x7d, 0x28, 0xe1, 0x7f, 0x72};
    pes_md5("abc", 3, d);
    assert(!memcmp(d, abc, 16));
    char many[200];
    memset(many, 'a', sizeof(many));
    Md5 m;
    uint8_t parts[16];
    pes_md5(many, sizeof(many), d);
    md5_start(&m); md5_add(&m, many, 3); md5_add(&m, many + 3, 130); md5_add(&m, many + 133, 67); md5_end(&m, parts);
    assert(!memcmp(d, parts, 16));
}

static size_t frame(uint8_t *p, const char *id, int encoding, const void *text, size_t n) {
    memcpy(p, id, 4);
    p[4] = p[5] = 0; p[6] = 0; p[7] = (uint8_t)(n + 1); p[8] = p[9] = 0;
    p[10] = (uint8_t)encoding;
    memcpy(p + 11, text, n);
    return 11 + n;
}
static void test_tags(void) {
    uint8_t id3[200] = {'I', 'D', '3', 3, 0, 0, 0, 0, 0, 0};
    static const uint8_t utf16[] = {0xFF, 0xFE, 'H', 0, 'i', 0, 0xE9, 0};
    size_t n = 10;
    n += frame(id3 + n, "TIT2", 1, utf16, sizeof(utf16));
    n += frame(id3 + n, "TPE1", 0, "Bj\xF6rk", 5);
    id3[9] = (uint8_t)(n - 10);
    char title[64], artist[64];
    pes_music_tags(id3, n, NULL, "a.mp3", title, artist);
    assert(!strcmp(title, "Hi\xC3\xA9") && !strcmp(artist, "Bj\xC3\xB6rk"));

    uint8_t v1[128] = {'T', 'A', 'G'};
    memcpy(v1 + 3, "Old Title   ", 12);
    memcpy(v1 + 33, "Old Artist", 10);
    pes_music_tags((const uint8_t *)"xx", 2, v1, "a.mp3", title, artist);
    assert(!strcmp(title, "Old Title") && !strcmp(artist, "Old Artist"));

    pes_music_tags((const uint8_t *)"xx", 2, NULL, "Daft Punk - One More Time.mp3", title, artist);
    assert(!strcmp(title, "One More Time") && !strcmp(artist, "Daft Punk"));
    pes_music_tags((const uint8_t *)"xx", 2, NULL, "untitled.MP3", title, artist);
    assert(!strcmp(title, "untitled") && !artist[0]);
    char long_name[120];
    memset(long_name, 'x', 100);
    strcpy(long_name + 100, ".mp3");
    pes_music_tags((const uint8_t *)"xx", 2, NULL, long_name, title, artist);
    assert(strlen(title) == 63);
}

static void test_loudness(void) {
    const size_t n = PES_MUSIC_RATE * 90;
    int16_t *p = malloc(n * 4);
    for (size_t i = 0; i < n; i++) p[2 * i] = p[2 * i + 1] = (int16_t)(3277 * sin(i * 2 * 3.14159265358979 * 997 / PES_MUSIC_RATE));
    assert(fabs(pes_music_loudness(p, n) - -20) < 0.2); /* a -20 dBFS tone in both channels */
    match_volume(p, n);
    assert(fabs(pes_music_loudness(p, n) - PES_MUSIC_LUFS) < 0.2);
    for (size_t i = 0; i < n * 2; i++) if (i < (size_t)PES_MUSIC_RATE * 2 * 40 || i >= (size_t)PES_MUSIC_RATE * 2 * 60) p[i] /= 8;
    const uint32_t at = pes_music_loudest_ms(p, n);
    assert(at >= 39500 && at <= 40500);
    assert(pes_music_loudest_ms(p, PES_MUSIC_RATE * 20) == 0); /* short: from the start */
    free(p);
}

static void test_scan(void) {
    clear();
    pes_music_decode = fake_decode;
    assert(pes_music_scan(DIR_NAME) == 0);
    song_file("B - Second.mp3", "x", 1);
    song_file("a - First.mp3", "x", 1);
    song_file("Broken.mp3", "x", 1);
    song_file("notes.txt", "x", 1);
    decoded = 0;
    assert(pes_music_scan(DIR_NAME) == 2 && decoded == 3);
    int n;
    const pes_song *s = pes_music_songs(&n);
    assert(n == 2 && !strcmp(s[0].title, "First") && !strcmp(s[0].artist, "a") && !strcmp(s[1].title, "Second"));
    assert(!strncmp(s[0].cue, "BGM0_MP3_", 9) && strlen(s[0].cue) == 17 && s[0].samples == PES_MUSIC_RATE / 4);
    size_t len;
    uint8_t *adx = read_file(s[0].adx, &len);
    assert(adx && len == ADX_START + (PES_MUSIC_RATE / 4 + 31) / 32 * 36 + 18 && adx[0] == 0x80 && adx[7] == 2);
    assert(!memcmp(adx + ADX_START - 6, "(c)CRI", 6));
    free(adx);
    char cue[32];
    strcpy(cue, s[1].cue);
    decoded = 0;
    song_file("0 - Before.mp3", "x", 1);
    assert(pes_music_scan(DIR_NAME) == 3 && decoded == 2); /* the two converted ones are kept */
    assert(!strcmp(pes_music_songs(&n)[2].cue, cue));        /* and keep their names */
}

/* ---- the cue sheet ------------------------------------------------------------------------ */
typedef struct { const char *name; uint8_t flags; } Col;
/* A table of `rows` rows from columns; cells are filled in afterwards. */
static void make(Table *t, const char *name, const Col *cols, unsigned n, uint32_t rows) {
    memset(t, 0, sizeof(*t));
    t->name = (char *)name; t->version = 1; t->ncols = n; t->nrows = t->cap = rows;
    t->cell = calloc((size_t)rows * n, sizeof(Cell));
    for (unsigned i = 0; i < n; i++) {
        t->col[i].name = cols[i].name; t->col[i].flags = cols[i].flags;
        t->col[i].constant = (Cell){0, (const uint8_t *)"", 0};
        for (uint32_t r = 0; r < rows; r++) t->cell[(size_t)r * n + i] = t->col[i].constant;
    }
}
#define MAKE(t, name, rows, ...) do { static const Col c[] = {__VA_ARGS__}; make(t, name, c, sizeof(c) / sizeof(*c), rows); } while (0)
/* A sheet of one song in the layout of bgm_p2p.acb, and its wave bank. */
static uint8_t *make_sheet(size_t *len) {
    static Table t[SUBTABLES], top;
    static uint8_t on[10] = {0x07, 0xD0, 4, 0, 2}, ref[4] = {0, 1}, track[2], afs[30], hash[16], work[100];
    MAKE(&t[CUE], "Cue", 1, {"CueId", 0x54}, {"ReferenceIndex", 0x52}, {"Length", 0x54});
    at_cell(&t[CUE], 0, "CueId")->n = 107;
    MAKE(&t[NAME], "CueName", 1, {"CueName", 0x5A}, {"CueIndex", 0x52});
    *at_cell(&t[NAME], 0, "CueName") = (Cell){0, (const uint8_t *)"BGM0_LIC_MENU_01", 16};
    MAKE(&t[WAVE], "Waveform", 1, {"EncodeType", 0x30}, {"Streaming", 0x30}, {"NumChannels", 0x30}, {"LoopFlag", 0x30},
         {"SamplingRate", 0x32}, {"NumSamples", 0x54}, {"StreamAwbId", 0x52});
    t[WAVE].col[0].constant.n = 2;
    at_cell(&t[WAVE], 0, "EncodeType")->n = 2;
    MAKE(&t[SYNTH], "Synth", 1, {"ReferenceItems", 0x5B}, {"ControlWorkArea1", 0x52}, {"ControlWorkArea2", 0x52});
    *at_cell(&t[SYNTH], 0, "ReferenceItems") = (Cell){0, ref, 4};
    MAKE(&t[COMMAND], "Command", 1, {"Command", 0x5B});
    *at_cell(&t[COMMAND], 0, "Command") = (Cell){0, on, 10};
    MAKE(&t[TRACK], "Track", 1, {"EventIndex", 0x52});
    MAKE(&t[SEQUENCE], "Sequence", 1, {"TrackIndex", 0x5B}, {"ControlWorkArea1", 0x52}, {"ControlWorkArea2", 0x52});
    *at_cell(&t[SEQUENCE], 0, "TrackIndex") = (Cell){0, track, 2};
    MAKE(&t[HASH], "StreamAwb", 1, {"Name", 0x5A}, {"Hash", 0x5B});
    *at_cell(&t[HASH], 0, "Hash") = (Cell){0, hash, 16};
    MAKE(&t[AFS], "StreamAwb", 1, {"Header", 0x5B});
    *at_cell(&t[AFS], 0, "Header") = (Cell){0, afs, sizeof(afs)};
    static Col cols[SUBTABLES + 1];
    for (int i = 0; i < SUBTABLES; i++) cols[i] = (Col){subtable[i], 0x5B};
    cols[SUBTABLES] = (Col){"StreamAwbTocWork", 0x5B};
    make(&top, "Header", cols, SUBTABLES + 1, 1);
    static uint8_t *made[SUBTABLES];
    for (int i = 0; i < SUBTABLES; i++) {
        size_t n;
        made[i] = table_write(&t[i], 8, &n);
        assert(made[i]);
        *at_cell(&top, 0, subtable[i]) = (Cell){0, made[i], (uint32_t)n};
    }
    *at_cell(&top, 0, "StreamAwbTocWork") = (Cell){0, work, sizeof(work)};
    return table_write(&top, 32, len);
}
static uint8_t *sub(Table *top, Table *t, const char *name) {
    const Cell *c = at_cell(top, 0, name);
    assert(!table_read(t, c->p, c->len));
    return (uint8_t *)c->p;
}
static void test_sheet(void) {
    int songs_now;
    const pes_song *s = pes_music_songs(&songs_now);
    assert(songs_now == 3);
    /* the game's bank: one wave of 70 bytes, after 5 bytes of something else in the "archive" */
    uint8_t bank[128] = {'A', 'F', 'S', '2', 1, 4, 2, 0, 1, 0, 0, 0, 32, 0, 0, 0, 0, 0, 22, 0, 0, 0, 102, 0, 0, 0};
    for (int i = 32; i < 102; i++) bank[i] = (uint8_t)i;
    FILE *f = fopen(DIR_NAME "/bank", "wb");
    assert(f && fwrite("start", 1, 5, f) == 5 && fwrite(bank, 1, 102, f) == 102 && !fclose(f));
    size_t len;
    uint8_t *sheet_bytes = make_sheet(&len);
    assert(sheet_bytes);
    f = fopen(DIR_NAME "/bank", "rb");
    char acb[1100], awb[1100];
    assert(!pes_music_cue_sheet(sheet_bytes, len, f, 5, 102, acb, awb, sizeof(acb)));
    assert(!pes_music_cue_sheet(sheet_bytes, len, f, 5, 102, acb, awb, sizeof(acb))); /* kept */
    fclose(f);

    size_t acb_len, awb_len;
    uint8_t *a = read_file(acb, &acb_len), *w = read_file(awb, &awb_len);
    assert(a && w);
    Table top, t;
    assert(!table_read(&top, a, acb_len));
    sub(&top, &t, "CueNameTable");
    assert(t.nrows == 4);
    for (uint32_t r = 1; r < t.nrows; r++) /* sorted: the game searches by halves */
        assert(strcmp((const char *)at_cell(&t, r - 1, "CueName")->p, (const char *)at_cell(&t, r, "CueName")->p) < 0);
    table_free(&t);
    Table cue, seq, track, command, synth, wave;
    sub(&top, &cue, "CueTable"); sub(&top, &seq, "SequenceTable"); sub(&top, &track, "TrackTable");
    sub(&top, &command, "CommandTable"); sub(&top, &synth, "SynthTable"); sub(&top, &wave, "WaveformTable");
    assert(cue.nrows == 4 && at_cell(&cue, 3, "CueId")->n == 110);
    /* follow the last cue down to its wave */
    const uint32_t q = (uint32_t)at_cell(&cue, 3, "ReferenceIndex")->n;
    const Cell *ti = at_cell(&seq, q, "TrackIndex");
    const uint32_t tr = (uint32_t)ti->p[0] << 8 | ti->p[1];
    const Cell *on = at_cell(&command, (uint32_t)at_cell(&track, tr, "EventIndex")->n, "Command");
    assert(on->len == 10 && on->p[0] == 7 && on->p[1] == 0xD0);
    const Cell *item = at_cell(&synth, (uint32_t)(on->p[5] << 8 | on->p[6]), "ReferenceItems");
    const uint32_t wv = (uint32_t)item->p[2] << 8 | item->p[3];
    assert(at_cell(&wave, wv, "EncodeType")->n == 0 && at_cell(&wave, 0, "EncodeType")->n == 2);
    assert(at_cell(&wave, wv, "NumSamples")->n == s[2].samples && at_cell(&wave, wv, "StreamAwbId")->n == 3);

    /* the bank: the game's wave unchanged, then the ADX files; the sheet holds its header and MD5 */
    assert(!memcmp(w, "AFS2", 4) && w[8] == 4);
    const uint32_t first = (le(w + 24, 4) + 31) / 32 * 32;
    assert(!memcmp(w + first, bank + 32, 70));
    const uint32_t end = le(w + 24 + 12, 4), start = (end + 31) / 32 * 32;
    assert(w[start] == 0x80 && w[start + 1] == 0 && le(w + 24 + 16, 4) == awb_len);
    Table hash, afs;
    sub(&top, &hash, "StreamAwbHash"); sub(&top, &afs, "StreamAwbAfs2Header");
    uint8_t d[16];
    pes_md5(w, awb_len, d);
    assert(!memcmp(at_cell(&hash, 0, "Hash")->p, d, 16));
    const Cell *header = at_cell(&afs, 0, "Header");
    assert(header->len == 16 + 4 * 2 + 5 * 4 && !memcmp(header->p, w, header->len));
    assert(at_cell(&top, 0, "StreamAwbTocWork")->len == 100 + 3 * 64);
    table_free(&top); table_free(&cue); table_free(&seq); table_free(&track); table_free(&command);
    table_free(&synth); table_free(&wave); table_free(&hash); table_free(&afs);
    free(a); free(w); free(sheet_bytes);
}

/* ---- the song list and the saved choice --------------------------------------------------- */
static int lock_depth;
static ABI void fake_lock(void *object, int how) { (void)object; (void)how; assert(!lock_depth); lock_depth++; }
static ABI void fake_unlock(void *object) { (void)object; assert(lock_depth == 1); lock_depth--; }
/* Like the game's cue lookup (guest 0x1f0c960): it fills 0x48 bytes, the number at +16. A smaller
 * buffer loses what lies behind it, which is how the game crashed on 2026-12-23. */
static ABI int fake_hash(const char *name, uint8_t *out) {
    const uint32_t h = name_hash(name);
    memset(out, 0xFF, 0x48);
    memcpy(out + 16, &h, 4);
    return 0;
}
static uint8_t *match_state[16];
static ABI uint8_t *fake_match(void) { return (uint8_t *)match_state; }
static ABI void *fake_settings(void) { return NULL; }
static ABI int fake_setting(void *s, int which) { (void)s; (void)which; return 7; }
static void put_word(uint8_t *image, uint32_t at, uint32_t v) { memcpy(image + at, &v, 4); }

static void test_list(void) {
    for (int i = 0; i < 60; i++) {
        char name[32];
        snprintf(name, sizeof(name), "s%02d.mp3", i);
        song_file(name, "x", 1);
    }
    assert(pes_music_scan(DIR_NAME) == PES_MUSIC_MAX);
    int songs_now;
    const pes_song *mp3 = pes_music_songs(&songs_now);

    uint8_t *image = calloc(1, 0x4B00000);
    assert(image);
    static void (*methods[4])(void);
    methods[1] = (void (*)(void))fake_lock;
    methods[3] = (void (*)(void))fake_unlock;
    void *table = methods;
    memcpy(image + PES_MUSIC_LOCK, &table, sizeof(table));
    pes_music_game.image = image;
    pes_music_game.hash = fake_hash;
    pes_music_game.match = fake_match;
    pes_music_game.settings = fake_settings;
    pes_music_game.setting = fake_setting;

    /* what the game read: 12 songs, two lists of them */
    pes_music_entry *game = (pes_music_entry *)(image + PES_MUSIC_TABLE);
    assert(sizeof(*game) == 0xD4);
    for (int i = 0; i < 12; i++) {
        game[i].id = (int16_t)(17000 + i);
        snprintf(game[i].cue, sizeof(game[i].cue), "BGM0_LIC_MENU_%02d", i + 1);
        game[i].hash = name_hash(game[i].cue);
        snprintf(game[i].title, sizeof(game[i].title), "licensed %d", i);
    }
    game[5].pack = 7;
    for (int l = 0; l < 2; l++) {
        uint8_t *list = image + PES_MUSIC_LISTS + l * 0x88;
        put_word(list, 0, 12);
        put_word(list, 0x44, (uint32_t)l);
        for (int i = 0; i < 12; i++) { const int16_t id = (int16_t)(17000 + i); memcpy(list + 4 + 2 * i, &id, 2); }
    }
    put_word(image, PES_MUSIC_COUNT, 12);
    put_word(image, PES_MUSIC_STATE, 2);
    pes_music_fill();

    int count;
    assert(!pes_music_valid_count(&count) && count == 64);
    const char *cue, *title, *artist;
    assert(!pes_music_cue(0, &cue) && !strcmp(cue, "BGM0_LIC_MENU_01"));
    assert(!pes_music_cue(63, &cue) && !strcmp(cue, mp3[51].cue));
    assert(pes_music_cue(64, &cue) == -1 && !cue);
    uint32_t n, index;
    assert(!pes_music_list_count(0, &n) && n == 64 && !pes_music_list_count(1, &n) && n == 64);
    assert(!pes_music_list_item(1, 40, &index) && index == 40);
    assert(pes_music_list_item(0, 64, &index) == -1 && index == 9999);
    assert(!pes_music_list_offsets(1, &n) && n == 1);
    assert(!pes_music_index((int16_t)(17100 + 30), &index) && index == 42);
    assert(!pes_music_index_unlocked(17003, &index) && index == 3);
    assert(!pes_music_cue_of(17100, &cue) && !strcmp(cue, mp3[0].cue));
    assert(pes_music_cue_of(1, &cue) == -1 && !cue);
    int16_t id;
    assert(pes_music_id_of(mp3[40].cue, &id) == 1 && id == 17140);
    assert(pes_music_id_of("nothing", &id) == 0 && id == -1);
    assert(!pes_music_names(mp3[2].cue, &title, &artist) && !strcmp(title, mp3[2].title));
    pes_music_info info;
    memset(&info, 0x55, sizeof(info));
    assert(!pes_music_info_of(mp3[1].cue, &info) && !strcmp(info.cue, mp3[1].cue) && info.fade_time == 500 &&
           info.offset == mp3[1].offset_ms);
    assert(pes_music_info_of("nothing", &info) == -1 && !info.cue);
    assert(pes_music_joins(5) && !pes_music_joins(4) && !pes_music_joins(20));
    put_word(image, PES_MUSIC_STATE, 0);
    assert(pes_music_list_count(0, &n) == -1 && !n && pes_music_cue(0, &cue) == -1 && !lock_depth);

    /* the saved choice: one licensed song in the menu, a song that is gone in the highlights */
    uint8_t *saved = calloc(1, 0x17000);
    memcpy((uint8_t *)match_state + 0x58, &saved, sizeof(saved));
    strcpy((char *)saved + 0x15399, "BGM0_LIC_MENU_03");
    saved[0x16399] = 1;
    strcpy((char *)saved + 0x15b99, "BGM0_MP3_00000000");
    saved[0x1639a] = 1;
    pes_music_tick();
    assert(saved[0x16399] == 1); /* no saved choice: nothing to add to */
    saved[0x14d10] = 1;
    pes_music_tick();
    assert(saved[0x16399] == 53 && !strcmp((char *)saved + 0x15399 + 32, mp3[0].cue));
    assert(saved[0x1639a] == 52 && !strcmp((char *)saved + 0x15b99, mp3[0].cue));
    pes_music_tick();
    assert(saved[0x16399] == 53); /* once */

    /* the screen saves everything but song 0 in the menu */
    struct { uint8_t pad[4]; uint8_t list; uint8_t pad2[3]; const char *cue; } items[200];
    size_t used = 0;
    for (int l = 0; l < 2; l++)
        for (int k = l == 0 ? 1 : 0; k < songs_now; k++) { items[used].list = (uint8_t)l; items[used++].cue = mp3[k].cue; }
    struct { void *first; const void *begin, *end; } vector = {NULL, items, items + used};
    pes_music_saved((const uint8_t *)&vector);
    assert(pes_music_unticked(mp3[0].cue, 0) && !pes_music_unticked(mp3[0].cue, 1) && !pes_music_unticked(mp3[1].cue, 0));
    saved[0x16399] = 0;
    saved[0x1639a] = 0;
    assert(pes_music_scan(DIR_NAME) == PES_MUSIC_MAX); /* the next start remembers */
    pes_music_tick();
    assert(saved[0x16399] == 51 && saved[0x1639a] == 52);
    free(saved);
    free(image);
}

static void test_patch(void) {
    static const uint8_t prologue[13] = {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53};
    static const uint8_t joins[13] = {0x55, 0x48, 0x89, 0xE5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x53, 0x41, 0x89};
    static const uint8_t unlocked[13] = {0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0x48, 0x85, 0xF6, 0x74, 0x56, 0x41, 0xB8, 0x0F};
    static const uint32_t wrapped[] = {0x155adb0, 0x13c5310, 0x12c8ab0, 0x0cb16b0, 0x0cb26b0};
    static const uint32_t replaced[] = {0x155b040, 0x155b0d0, 0x155b1f0, 0x155b310, 0x155b3f0, 0x155b470, 0x155b550, 0x155b6a0,
                                        0x155b790, 0x155b960};
    const size_t size = 0x1600000;
    uint8_t *image = calloc(1, size), trampolines[PES_MUSIC_TRAMPOLINES] = {0};
    for (size_t i = 0; i < 5; i++) memcpy(image + wrapped[i], prologue, 13);
    for (size_t i = 0; i < 10; i++) memcpy(image + replaced[i], prologue, 13);
    memcpy(image + 0x155b170, joins, 13);
    memcpy(image + 0x155b2a0, unlocked, 13);
    image[0x155b960] ^= 1; /* another build of the game */
    assert(!pes_music_apply(image, size, trampolines) && image[0x155adb0] == 0x55);
    image[0x155b960] ^= 1;
    assert(pes_music_apply(image, size, trampolines));
    for (size_t i = 0; i < 5; i++) {
        const uint8_t *t = trampolines + 32 * i;
        uint64_t back;
        memcpy(&back, t + 19, 8);
        assert(!memcmp(t, prologue, 13) && t[13] == 0xFF && t[14] == 0x25 && back == (uint64_t)(uintptr_t)(image + wrapped[i] + 13));
        assert(image[wrapped[i]] == 0x48 && image[wrapped[i] + 1] == 0xB8);
    }
    uint64_t target;
    memcpy(&target, image + 0x155b470 + 2, 8);
    assert(target == (uint64_t)(uintptr_t)pes_music_list_item);
    free(image);
}

int main(void) {
    test_md5();
    test_tags();
    test_loudness();
    test_scan();
    test_sheet();
    test_list();
    test_patch();
    clear();
    puts("music tests passed");
    return 0;
}
