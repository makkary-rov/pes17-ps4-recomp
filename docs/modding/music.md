# Music (the in-game soundtrack)

Goal (user, 2026-12-22): MP3s put in `Sidest/music` are added to the game's soundtrack, on top of the 12 licensed
songs, in the menu and the replay highlight lists; title and artist from the MP3 tags, else the file name
(`Artist - Title.mp3`). Built 2026-12-23; an added MP3 plays in the game (user, 2026-12-24).

User decisions (2026-12-23): in highlights an MP3 starts at its loudest part; MP3s are volume-matched to the
licensed songs; a newly added MP3 is ticked in a saved soundtrack choice, and stays unticked once the user unticks it.

## Where the game keeps it (dt00 and dt40)
- `common/sound/menu/playlist/Playlist.xml`: the songs (`CueList`: cue name, id, title, artist, start offset for
  highlights, fade times) and the two default lists (`DefaultPlayList`: `Menu`, `Highlight`, song ids).
- `common/sound/menu/acb/bgm_p2p.acb` and `awb/bgm_p2p.awb`: cues `BGM0_LIC_MENU_01`..`12`, stereo 48 kHz HCA,
  streamed. `bgm.acb` holds anthems and menu pieces, not the playlist songs.
- No cue sheet of the game uses any codec but HCA (`EncodeType` 2), but the music player also plays **ADX**
  (`EncodeType` 0): confirmed by ear 2026-12-23 with all 12 waveforms replaced by a generated ADX tune
  (`NumSamples`, the AFS2 header copy and the AWB MD5 in `StreamAwbHash` updated). No HCA encoder is needed.

## Limits (guest addresses)
- The loader is 0x155ADB0; `CueList` 0x155BA50, `DefaultPlayList` 0x155BD80, `RegionTopBgm` 0x155BF90.
- Songs: a fixed table of **32** entries of 0xD4 bytes at 0x4A94C50 (`CueList Num` above 32: the whole list is
  ignored). The two lists follow it at 0x4A966D0, 0x88 bytes each, 32 ids each (`NumContents` above 32 ignored).
- Everything that reads them goes through accessors (0x155AFF0, B040, B0D0, B170, B1F0, B2A0, B310, B3F0, B470,
  B550, B790, B960), so both tables can be moved by replacing those and the loader.
- Past the tables there is more room: a match's chosen songs are 0x800 bytes per list of 32-byte cue names (**64**),
  at +0x15399 of the match state; the music player's queue holds 128 (0x1559E30); the soundtrack screen uses 128.
  So 64 songs per list (12 licensed + 52 added) without changing save data. [static analysis, not run]
- A saved soundtrack choice is a list of cue names; without help it would not hold new songs (see below).

## How it works (built 2026-12-23)
- `src/runtime_music.c`: each MP3 is decoded by Media Foundation (48 kHz stereo), matched to -10.5 LUFS (the twelve
  licensed songs measure -9.2 to -13.8, mean -10.75: measured with ffmpeg, which decodes this game's HCA), encoded as
  ADX and kept in `Sidest/_converted/@music/BGM0_MP3_<hash of the file name>.adx`. The highlight start is where the
  loudest 20 seconds begin, at least 30 seconds before the end.
- The cue name stays the same when songs are added, so a saved soundtrack choice still points at the same song.
- When an archive with `bgm_p2p` is opened, a copy of the ACB and AWB with one more cue per MP3 is built and served
  (dt40 and dt01 hold the same pair; a mod's pair is used as the base). Per song: one row in `WaveformTable`
  (`EncodeType` 0, `LoopFlag` 0, new `StreamAwbId`), `SynthTable`, `CommandTable` (`07D0 04 0002 <synth>`: note on),
  `TrackTable`, `SequenceTable`, `CueTable` (`Length` in ms), `CueNameTable` (kept sorted); the AFS2 header copy, the
  AWB's MD5 (`StreamAwbHash`) and the size of `StreamAwbTocWork` follow.
- `src/title/cusa04957_music.h` (patch P-004): the song table and lists grow to 64; `Playlist.xml` itself is not
  changed. Titles and artists are UTF-8, 63 bytes at most.

## Crash of the first run (2026-12-23)
Guest 0x1553c60 (a song title lookup, 0x1553c40 -> 0x155b6a0): the game's cue lookup by name (0x1efb130) fills
**0x48 bytes** and was given 64, overwriting the saved rbx. Any native call of it needs 0x48 bytes. The value it
leaves at +0x10 is the first field of the cue's info (the cue id), which the song table keeps as its "hash".

## To confirm in the game
Songs listed with their titles; a song plays to its end and the next one starts; highlights start at the loudest
part (ADX seek is assumed to work); a saved soundtrack choice gets new songs ticked, and unticking holds.
