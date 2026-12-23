<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Sidest\music

Put MP3 files here (folders are fine) and they join the game's soundtrack, on top of the licensed
songs: in the menus and in replay highlights. No mod folder and no settings are needed.

- The title and artist come from the MP3's tags, else from the file name (`Artist - Title.mp3`).
- Up to 52 songs. With more, the last by file name are left out.
- Each MP3 is volume-matched to the licensed songs. In highlights it starts at its loudest part.
- The first start after adding songs takes longer while they are converted. The converted copies are
  in `Sidest\_converted\@music`; deleting that folder only converts them again.
- New songs are ticked in the soundtrack screen. One you untick stays unticked (`.unticked.txt` here).
- Windows only: the MP3s are decoded by Windows itself (N editions need the Media Feature Pack).

Only this README is part of the repository and the release zip. MP3s are yours to add.
