# Own music

The option "Own music" (off by default) plays WAV files from the player's `my-music` folder instead of the game's songs.
No music comes with the program, and none may be added to this repository.

- PC: `my-music` in the game's data folder, or `--music-dir <folder>`. Android: `Android/data/<app>/files/my-music/ph` and `/st`.
- A file is named after its song's number in the game's sound archive: `101.wav`, `101 Sailing.wav`. A song without a file
  stays the game's own. To see the numbers, start the game with the environment variable `NTR_MUSIC_TRACE=1` and read the log.
- WAV, 8 to 32 bits or 32-bit float, any rate; the first two channels.
- Loop: the file's own `smpl` loop, or a line in `music.txt` beside it (`101 loop=96000-4896000 volume=70`, in samples;
  `loop=no`; `volume=80` alone is for every song). Without either the whole file repeats.

## How it works

`runtime/src/sound_driver.hpp` reads what the game's sound driver plays (it never writes). `rom_songs` knows each song of
the player's ROM by a hash of its notes, `MusicSwap` starts that song's file and has the sound chip leave the original's
channels out, and `MusicPlayer` mixes the file in with the game's own volume, fades and pauses. A save state keeps the place
in the file.

## Limits

- A file is a whole song. If a game silences single instruments within a song, or changes its tempo, the file does not follow.
- A state made without own music, or loaded in the middle of a song, starts the file from its beginning.
- The echo the games add to their own music is not added to a file.
