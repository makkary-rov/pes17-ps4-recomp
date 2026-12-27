// SPDX-License-Identifier: GPL-2.0-or-later
/* Sidest: files under the Sidest folder take priority over files inside the game's .cpk archives.
 * See docs/sidest-design.md (option A, virtual archive overlay).
 *
 * The game opens an archive and reads its table of contents and file data by byte offset. A
 * SidestView presents one archive as a slightly different file: the table of contents is patched in
 * place (same size) so that each overridden entry points at replacement bytes, and the replacement
 * bytes are served from a virtual range appended after the real end of the archive. */
#ifndef PES_RUNTIME_SIDEST_H
#define PES_RUNTIME_SIDEST_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

typedef struct SidestView SidestView;

/* Scan <dir> (the Sidest folder). Returns the number of override files found, 0 when the folder is
 * missing or empty, -1 on out-of-memory. Call once before the game starts; a later call replaces the
 * previous scan. */
int sidest_configure(const char *dir);
/* The game's folder (the one with dt30_g4.cpk), for stadiums of later games that are translated while they load
 * (sidest_later.h). Call before sidest_configure. */
void sidest_game_folder(const char *game);
/* Kill switch. env_value is getenv("PES_SIDEST") (NULL if unset): "0" turns Sidest off, "1" on, and
 * overrides the ini file. Otherwise the ini file (may be NULL) decides through a line "sidest=0" or
 * "sidest=1". Default: on. */
int sidest_enabled(const char *env_value, const char *ini_path);
/* Number of override files from the last scan. */
size_t sidest_override_count(void);
/* Size of the largest stadium archive (stNNN.cpk) of the last scan, 0 if none. */
int64_t sidest_largest_stadium(void);
/* What the largest scene package (.fpkd under fixdemoobj/) of the last scan needs in the game, 0 if none. */
int64_t sidest_largest_scene(void);
/* A view of the archive at host_path (already open read-only as host_fd), or NULL when the file is
 * not a .cpk archive, none of the overrides targets it, or its table cannot be patched. */
SidestView *sidest_view_open(const char *host_path, int host_fd);
/* Size of the archive as the game sees it: the real size when no view applies. Opens the file itself. */
int64_t sidest_archive_size(const char *host_path, int64_t real_size);
int64_t sidest_view_size(const SidestView *view);
/* Positional read in the view; returns bytes read or -errno. A read past the end returns 0. */
int64_t sidest_view_pread(const SidestView *view, int host_fd, void *buffer, uint64_t size, int64_t offset);
void sidest_view_free(SidestView *view);
/* The match being set up. competition: the id Competition.bin gives it, or that of one of its stages, -1 when not known. */
typedef struct { int competition, final, night, rain, winter; } SidestMatch;
/* Fills in the match and returns 1, or 0 when there is none; NULL (the default) means never known. It decides which files of a
 * stadium's "AddOn" folder are used, each time the game starts to read that stadium's archive. */
extern int (*sidest_match)(SidestMatch *match);
/* 1 when the game's stadium `id` was read for a match with other add-ons than the one being set up needs. */
int sidest_stadium_changed(int id);
/* 1 if a stadium of the last scan has an "AddOn" folder in use. */
int sidest_stadium_addons(void);
/* Builds the game's music cue sheet with songs added (pes_music_cue_sheet in runtime_music.h); NULL (the default)
 * leaves it as it is. Called when an archive that holds the sheet is opened. */
extern int (*sidest_cue_sheet)(const uint8_t *acb,size_t acb_len,FILE *awb,int64_t awb_off,int64_t awb_len,
                               char *acb_path,char *awb_path,size_t cap);
/* One summary line plus the first unmatched override paths, for runtime_file_report. */
void sidest_report(void);
#endif
