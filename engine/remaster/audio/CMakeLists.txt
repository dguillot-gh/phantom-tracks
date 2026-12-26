# Enhanced audio (optional, off by default): the mixer and the two sound sources. No melonDS and no SDL in here.
add_library(pt_remaster_audio STATIC
  audio_remaster_config.cpp
  remaster_audio_mixer.cpp
  remaster_audio_engine.cpp
  spu_register_file.cpp
  samples/sample_library.cpp
  music/rom_songs.cpp
  music/music_pack.cpp
  music/music_player.cpp
  music/made_music.cpp
  music/song_maker.cpp
  music/song_notes.cpp
  music/wav_adpcm.cpp
  adapters/melon_spu_adapter.cpp
  adapters/native_arm7_spu_adapter.cpp)
target_include_directories(pt_remaster_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(pt_remaster_audio PUBLIC cxx_std_20)
