# libntrmusic.so: the Android launcher's music and its pictures from the ROM (LauncherArt.cmake). The shared
# platform-free code (title_music.cpp, launcher_art.cpp) plus tiny JNI shims, so the launcher can make a track from the
# player's own ROM without loading a game library. Included by the suite build and by a
# standalone game's engine.cmake; the guard keeps a double include harmless.
if(ANDROID AND NOT TARGET ntrmusic)
  get_filename_component(_ntr_music_engine "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
  include(${CMAKE_CURRENT_LIST_DIR}/LauncherArt.cmake)
  ntr_launcher_art(_ntr_art_src)
  add_library(ntrmusic SHARED
    ${_ntr_music_engine}/frontend/src/title_music.cpp
    ${_ntr_music_engine}/frontend/src/android_launcher_music.cpp
    ${_ntr_music_engine}/frontend/src/android_launcher_art.cpp
    ${_ntr_art_src})
  target_include_directories(ntrmusic PRIVATE ${_ntr_music_engine}/frontend/src ${_ntr_music_engine}/runtime/include)
  target_compile_features(ntrmusic PRIVATE cxx_std_20)
  target_compile_options(ntrmusic PRIVATE -O2)
  target_link_libraries(ntrmusic PRIVATE log)
endif()
