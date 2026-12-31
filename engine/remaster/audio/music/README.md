# Music

The setting "Music" has three choices: Original (the default), Enhanced, and My files. No music comes with the program, and
none may be added to this repository or to a release: what is made or put here stays on the player's device.

## Enhanced

`song_maker` makes richer versions of the game's songs on the player's own device, out of the player's own ROM: the game's
own notes and samples with more players on each part, strings under the held notes, a harp's shine on the plucked ones, and
a hall around it all. `MadeMusic` does this in the background while the game runs, at the lowest priority, on a quarter of
the processor's cores; the song that plays now comes first. A song that is not made yet, or cannot be, is the game's own.

- The files are in `made-music/<game code>` in the game's data folder: IMA ADPCM, 3 MB a minute. They can be deleted; they
  are made again. `kSongMakerVersion` goes up when the songs would come out differently.
- `song_notes` reads a song as the console's driver plays it. The loop is the first moment that is exactly like an earlier
  one, so it comes round exactly. The file is longer than the song: it loops where no note from before the loop is left.
- Not made: songs that tie notes together (three in Spirit Tracks) and short jingles.
- While a made song plays, the game's place in its notes tells where to start, so a song the game starts in the middle, a
  state made with the original music, or a song that was just finished go on at the right place.

## My files

WAV files from the player's `my-music` folder instead of the game's songs.

- PC: `my-music` in the game's data folder, or `--music-dir <folder>`. Android: `Android/data/<app>/files/my-music/ph` and `/st`.
- A file is named after its song's number in the game's sound archive: `101.wav`, `101 Sailing.wav`. A song without a file
  stays the game's own. To see the numbers, start the game with the environment variable `NTR_MUSIC_TRACE=1` and read the log.
- WAV, 8 to 32 bits, 32-bit float or IMA ADPCM, any rate; the first two channels.
- Loop: the file's own `smpl` loop, or a line in `music.txt` beside it (`101 loop=96000-4896000 volume=70`, in samples;
  `loop=no`; `volume=80` alone is for every song). Without either the whole file repeats.
- A song can have up to four files, each for some of its tracks: `23+0.4.5.9.10 melody.wav` goes with tracks 0, 4, 5, 9
  and 10, `23.wav` with all the others. They start together and need the same length and loop. This is for music a game
  thins out: when Spirit Tracks' train slows, song 23 loses just those tracks. Phantom Hourglass does the same
  with song 101 when the ship lies still. With a single file the whole file plays on.
  The log of `NTR_MUSIC_TRACE=1` shows each track's volume (`track:tenths of a decibel`).

## How it works

`runtime/src/sound_driver.hpp` reads what the game's sound driver plays (it never writes). `rom_songs` knows each song of
the player's ROM by a hash of its notes, `MusicSwap` starts that song's file and has the sound chip leave the original's
channels out, and `MusicPlayer` mixes the file in with the game's own volume, fades and pauses. A save state keeps the place
in the file.

## Limits

- If a game changes a song's tempo, the file does not follow.
- With My files, a state made without them starts the file from its beginning.
- The echo the games add to their own music is not added to a file.
