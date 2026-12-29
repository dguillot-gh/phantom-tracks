# libntrmusic.so: the Android launcher's music, and nothing else. The shared platform-free
# renderer (title_music.cpp) plus a tiny JNI shim, so the launcher can make a track from the
# player's own ROM without loading a game library. Included by the suite build and by a
# standalone game's engine.cmake; the guard keeps a double include harmless.
if(ANDROID AND NOT TARGET ntrmusic)
  get_filename_component(_ntr_music_engine "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
  add_library(ntrmusic SHARED
    ${_ntr_music_engine}/frontend/src/title_music.cpp
    ${_ntr_music_engine}/frontend/src/android_launcher_music.cpp)
  target_include_directories(ntrmusic PRIVATE ${_ntr_music_engine}/frontend/src ${_ntr_music_engine}/remaster/audio)
  target_compile_features(ntrmusic PRIVATE cxx_std_20)
  target_compile_options(ntrmusic PRIVATE -O2)
  target_link_libraries(ntrmusic PRIVATE pt_remaster_audio log)
endif()
