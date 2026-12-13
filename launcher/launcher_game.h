/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The launcher's game logic (no Windows calls except file opening, tested on every platform): whether a
 * folder holds the PS4 game (eboot.bin), the three one-time preparation steps that turn the game folder
 * into the files the loader needs, and the command line Play passes to the game. Paths are UTF-8. */
#ifndef PES_LAUNCHER_LAUNCHER_GAME_H
#define PES_LAUNCHER_LAUNCHER_GAME_H

#include <stddef.h>

/* 1 if dir holds the PS4 game (dir/eboot.bin exists), else 0. */
int PesLauncherIsGameDir(const char *dir);

/* 1 if data_dir holds the prepared files the loader needs (boot-linked.bin, import-aliases.txt and
 * content.bin) AND they were prepared for this game folder by this version of the preparation (the stamp
 * file, written when all steps succeeded), else 0. A failed or older preparation is never taken for
 * current. */
#define PES_LAUNCHER_PREP_VERSION 1
int PesLauncherPrepared(const char *data_dir, const char *game_dir);

/* The stamp: removed when a preparation starts, written when it has succeeded. Return 1 on success. */
int PesLauncherClearStamp(const char *data_dir);
int PesLauncherWriteStamp(const char *data_dir, const char *game_dir);

/* The preparation steps, run once per game folder with Python 3 and no extra packages:
 * 0 prepare.py (the game's executable into boot.bin, analysis.json, import-aliases.txt),
 * 1 content_profile.py (content.bin), 2 link_modules.py (boot-linked.bin). */
#define PES_LAUNCHER_STEPS 3
const char *PesLauncherStepName(int step);

/* Writes the arguments of a step (everything after the Python program name): the script under
 * root/scripts, the game folder, and where the results go. The title config is root/src/title/
 * CUSA04957.json. Returns 1 on success, 0 for a bad step or a buffer that is too small. */
int PesLauncherStepArgs(int step, char *out, size_t cap, const char *root, const char *data_dir, const char *game_dir);

/* The game's arguments for Play: the boot image, --app0 <game_dir>, and the import aliases and the
 * content profile when present in data_dir. Paths are quoted (a trailing backslash is doubled so it
 * cannot escape the quote). Returns 1 on success, 0 if the boot image is missing or out is too small. */
int PesLauncherPlayArgs(char *out, size_t cap, const char *data_dir, const char *game_dir);

/* The arguments that convert new stadium packs before the game starts (scripts/sidest_stadiums.py):
 * the script, the Sidest folder, the game folder, and the later game's folder when later_game is not
 * empty. Returns 1 on success, 0 when out is too small. */
int PesLauncherConvertArgs(char *out, size_t cap, const char *root, const char *sidest_dir, const char *game_dir,
                           const char *later_game);

/* What the conversion has told so far, one line of its output at a time (without the line end). */
typedef struct {
    int at, total;      /* the stadium being converted, 1 to total; 0 before the first */
    char name[128];     /* its name */
    int failed;         /* how many could not be converted */
    char report[1500];  /* what to tell the player at the end; lines that do not fit are left out */
} PesConvertState;
void PesLauncherConvertLine(PesConvertState *state, const char *line);

#endif
