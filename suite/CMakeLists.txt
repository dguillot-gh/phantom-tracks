cmake_minimum_required(VERSION 3.28)
# Phantom Tracks Universal Suite: builds the shared recompiler/common/builder, the universal launcher
# (PhantomTracks on PC, libntrbuild + libph_main + libst_main on Android), and tests.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(PhantomTracksSuite VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 20)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
endif()
option(NTR_METAL "Use native Metal renderer instead of OpenGL (default ON on macOS)" ${APPLE})
if(NTR_METAL)
  add_compile_definitions(NTR_METAL=1)
endif()

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8 /wd4100 /wd4201)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

get_filename_component(NTR_REPO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(NTR_ENGINE_DIR "${NTR_REPO_DIR}/engine")
set(NTR_SUITE_BUILD ON CACHE BOOL "Build universal suite (registers both PH and ST)" FORCE)

option(FFCC_PACKAGE "Build for a release package" OFF)
if(FFCC_PACKAGE)
  if(MSVC)
    add_compile_options("/clang:-ffile-prefix-map=${NTR_REPO_DIR}=." "/clang:-ffile-prefix-map=${CMAKE_BINARY_DIR}=.build")
    add_link_options(/Brepro "/PDBALTPATH:%_PDB%")
  else()
    add_compile_options("-ffile-prefix-map=${NTR_REPO_DIR}=." "-ffile-prefix-map=${CMAKE_BINARY_DIR}=.build")
    if(NOT APPLE)
      add_link_options(-static-libstdc++ -static-libgcc)
    endif()
  endif()
endif()

option(FFCC_BUILD_TESTS "Build unit tests" ON)
option(NTR_BUILD_LAUNCHER "Build the universal PC launcher (PhantomTracks)" ON)

add_subdirectory(${NTR_ENGINE_DIR}/common common)
add_subdirectory(${NTR_ENGINE_DIR}/third_party/texfilter texfilter)  # (the 3D texture filters: PC and Android)
add_subdirectory(${NTR_ENGINE_DIR}/remaster/audio remaster_audio)  # (enhanced audio: PC and Android)
add_subdirectory(${NTR_ENGINE_DIR}/recompiler recompiler)
if(ANDROID)
  set(FFCC_BUILD_GAME ON CACHE BOOL "" FORCE)
  set(NTR_SDL_VERSION "release-3.4.22" CACHE STRING "" FORCE)
  add_subdirectory(${NTR_ENGINE_DIR}/third_party third_party)
  add_subdirectory(${NTR_ENGINE_DIR}/runtime runtime)
  include(${NTR_ENGINE_DIR}/cmake/LauncherMusic.cmake)  # libntrmusic.so: the launcher's own music

  set(NTR_ENGINE_SRC ${NTR_ENGINE_DIR}/frontend/src)
  set(TCC_DIR ${NTR_ENGINE_DIR}/third_party/tinycc)
  include(${NTR_ENGINE_DIR}/tools/tinycc_id.cmake)  # (NTR_TCC_ID: the object cache's name for TinyCC)
  ntr_tinycc_id(NTR_TCC_ID ${TCC_DIR})

  # 1. Shared on-device builder: libntrbuild.so (recompiler + TinyCC once for both PH and ST)
  set(NTR_GAME_TITLE "Phantom Tracks")
  set(NTR_GAME_SHORT "ntr")
  set(NTR_LOG_TAG "phantomtracks")
  set(NTR_REPORT_REPO "dguillot-gh/phantom-tracks")
  configure_file(${NTR_ENGINE_SRC}/game_info.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/suite_gen/game_info.hpp @ONLY)

  add_library(ntrbuild SHARED
    ${NTR_ENGINE_SRC}/android_build.cpp
    ${NTR_ENGINE_SRC}/game_builder.cpp ${NTR_ENGINE_SRC}/game_compile.cpp
    ${NTR_ENGINE_SRC}/save_pack.cpp
    ${TCC_DIR}/libtcc.c
  )
  set_source_files_properties(${TCC_DIR}/libtcc.c PROPERTIES COMPILE_OPTIONS "-w" COMPILE_DEFINITIONS "ONE_SOURCE=1")
  target_compile_definitions(ntrbuild PRIVATE NTR_SUITE_BUILD=1 "NTR_TCC_ID=\"${NTR_TCC_ID}\"")
  target_include_directories(ntrbuild PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/suite_gen ${NTR_ENGINE_SRC} ${TCC_DIR}/config/android ${TCC_DIR})
  target_compile_options(ntrbuild PRIVATE -O2)
  target_link_libraries(ntrbuild PRIVATE ntr_recomp ntr_common log)

  # 2. Lean per-game runtime host libraries (libph_main.so, libst_main.so)
  set(PH_DIR ${NTR_REPO_DIR}/games/ph)
  set(NTR_GAME_TITLE "Phantom Hourglass")
  set(NTR_GAME_SHORT "ph")
  set(NTR_LOG_TAG "phrecomp")
  set(NTR_REPORT_REPO "dguillot-gh/phantom-tracks")
  configure_file(${NTR_ENGINE_SRC}/game_info.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/ph_gen/game_info.hpp @ONLY)

  set(PH_HD_FONT_SRC ${CMAKE_CURRENT_BINARY_DIR}/ph_hd_font_data.cpp)
  add_custom_command(
    OUTPUT ${PH_HD_FONT_SRC}
    COMMAND ${CMAKE_COMMAND} -D INPUT=${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf
            -D OUTPUT=${PH_HD_FONT_SRC} -D NS=ph -P ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    DEPENDS ${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    VERBATIM)
  # The HD dialogue's font (RocknRoll One, SIL OFL 1.1): ph::kHdTextFontData, beside the menu's Inter Bold.
  set(PH_HD_FONT_SRC_TEXT ${CMAKE_CURRENT_BINARY_DIR}/ph_hd_text_font_data.cpp)
  add_custom_command(
    OUTPUT ${PH_HD_FONT_SRC_TEXT}
    COMMAND ${CMAKE_COMMAND} -D INPUT=${NTR_ENGINE_DIR}/frontend/res/fonts/RocknRollOne-Regular.ttf
            -D OUTPUT=${PH_HD_FONT_SRC_TEXT} -D NS=ph -D NAME=kHdTextFont -P ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    DEPENDS ${NTR_ENGINE_DIR}/frontend/res/fonts/RocknRollOne-Regular.ttf ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    VERBATIM)
  list(APPEND PH_HD_FONT_SRC ${PH_HD_FONT_SRC_TEXT})
  include(${NTR_ENGINE_DIR}/cmake/ButtonIcons.cmake)
  ntr_button_icons(PH_BUTTON_ICONS_SRC)
  include(${NTR_ENGINE_DIR}/cmake/HdArt.cmake)
  ntr_hd_art(PH_HD_ART_SRC ph)
  list(APPEND PH_BUTTON_ICONS_SRC ${PH_HD_ART_SRC})

  add_library(ph_main SHARED
    ${PH_DIR}/frontend/src/main.cpp ${PH_DIR}/frontend/src/ph_game.cpp ${PH_DIR}/frontend/src/ph_hooks.cpp
    ${PH_DIR}/frontend/src/ph_stick.cpp ${PH_DIR}/frontend/src/ph_temple.cpp ${PH_DIR}/frontend/src/ph_warp.cpp
    ${PH_DIR}/frontend/src/ph_dev.cpp ${NTR_ENGINE_SRC}/dev_menu.cpp ${NTR_ENGINE_SRC}/save_sink.cpp ${NTR_ENGINE_SRC}/dev_save.cpp ${NTR_ENGINE_SRC}/dev_states.cpp
    ${PH_DIR}/frontend/src/ph_text.cpp ${NTR_ENGINE_SRC}/bmg_text.cpp ${PH_DIR}/frontend/src/ph_dialogue.cpp ${PH_DIR}/frontend/src/ph_dialogue_rules.cpp ${PH_DIR}/frontend/src/achievements.cpp ${PH_DIR}/frontend/src/ph_actions.cpp ${PH_DIR}/frontend/src/ph_aim.cpp ${PH_DIR}/frontend/src/ph_targets.cpp ${PH_DIR}/frontend/src/ph_boat.cpp ${PH_DIR}/frontend/src/ph_sailing.cpp ${PH_DIR}/frontend/src/ph_sea_calls.cpp ${PH_DIR}/frontend/src/ph_sea_chart.cpp ${PH_DIR}/frontend/src/ph_minigames.cpp
    ${PH_DIR}/frontend/src/ph_pad_hooks.cpp
    ${PH_DIR}/frontend/src/ph_chu_drive.cpp ${NTR_ENGINE_DIR}/remaster/src/companion_control.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_detectors.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_session.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_timer.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_hud.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_menu.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_entry.cpp ${NTR_ENGINE_SRC}/boss_rush_host.cpp ${NTR_ENGINE_SRC}/boss_rush_ui.cpp ${NTR_ENGINE_DIR}/../backends/melonds/src/gongoron_ph.cpp ${PH_DIR}/frontend/src/ph_freecam.cpp
    ${PH_DIR}/frontend/src/ph_mapobj.cpp ${PH_DIR}/frontend/src/ph_prompt.cpp ${PH_DIR}/frontend/src/ph_lock.cpp
    ${PH_DIR}/frontend/src/ph_fast_travel.cpp ${PH_DIR}/frontend/src/ph_fast_travel_hooks.cpp ${NTR_ENGINE_SRC}/fast_travel.cpp ${PH_DIR}/frontend/src/ph_adventure.cpp ${PH_DIR}/frontend/src/ph_adventure_art.cpp
    ${PH_DIR}/frontend/src/ph_adventure_draw.cpp ${PH_DIR}/frontend/src/ph_boss_rush.cpp
    ${PH_HD_FONT_SRC} ${PH_BUTTON_ICONS_SRC}
    ${NTR_ENGINE_SRC}/game_module.cpp ${NTR_ENGINE_SRC}/read_ahead.cpp ${NTR_ENGINE_SRC}/png.cpp ${NTR_ENGINE_SRC}/android_bridge.cpp
    ${NTR_ENGINE_SRC}/pad_input.cpp ${NTR_ENGINE_SRC}/second_display.cpp ${NTR_ENGINE_SRC}/gl_present.cpp ${NTR_ENGINE_SRC}/screen_filter.cpp ${NTR_ENGINE_SRC}/upscaler.cpp ${NTR_ENGINE_SRC}/rom_sprites.cpp ${NTR_ENGINE_SRC}/ui_text.cpp
    ${NTR_ENGINE_SRC}/rom_art.cpp ${NTR_ENGINE_SRC}/link_costume.cpp
    ${NTR_ENGINE_SRC}/gles_compat.cpp ${NTR_ENGINE_SRC}/log_file.cpp ${NTR_ENGINE_SRC}/perf_log.cpp
    ${NTR_ENGINE_SRC}/cpu_info.cpp ${NTR_ENGINE_SRC}/button_map.cpp ${NTR_ENGINE_SRC}/touch_seq.cpp ${NTR_ENGINE_SRC}/quick_wheel.cpp ${NTR_ENGINE_SRC}/quick_wheel_draw.cpp ${NTR_ENGINE_SRC}/aim_hud.cpp ${NTR_ENGINE_SRC}/target_hud.cpp ${NTR_ENGINE_SRC}/item_targets.cpp ${NTR_ENGINE_SRC}/cannon_aim.cpp ${NTR_ENGINE_SRC}/stroke.cpp ${NTR_ENGINE_SRC}/item_aim.cpp ${NTR_ENGINE_SRC}/vehicle_input.cpp ${NTR_ENGINE_SRC}/touch_zones.cpp ${NTR_ENGINE_SRC}/vehicle_binds.cpp
  )
  target_include_directories(ph_main PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/ph_gen ${PH_DIR}/frontend/src ${NTR_ENGINE_SRC} ${NTR_ENGINE_DIR}/remaster/src ${NTR_ENGINE_DIR}/remaster/boss_rush ${NTR_ENGINE_DIR}/../backends/melonds/src ${NTR_ENGINE_DIR}/third_party/stb)
  target_compile_options(ph_main PRIVATE -O2)
  target_link_libraries(ph_main PRIVATE ntr_runtime ntr_common SDL3::SDL3-static android log EGL
                        "$<LINK_GROUP:RESCAN,ntr_runtime,melonds_core>")
  include(${NTR_ENGINE_DIR}/cmake/DevSave.cmake)
  ntr_dev_save(ph_main ph)  # (developer builds: PH_DEV_SAVE in the environment; never in a release package)

  set(ST_DIR ${NTR_REPO_DIR}/games/st)
  set(NTR_GAME_TITLE "Spirit Tracks")
  set(NTR_GAME_SHORT "st")
  set(NTR_LOG_TAG "strecomp")
  set(NTR_REPORT_REPO "dguillot-gh/phantom-tracks")
  configure_file(${NTR_ENGINE_SRC}/game_info.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/st_gen/game_info.hpp @ONLY)

  set(ST_HD_FONT_SRC ${CMAKE_CURRENT_BINARY_DIR}/st_hd_font_data.cpp)
  add_custom_command(
    OUTPUT ${ST_HD_FONT_SRC}
    COMMAND ${CMAKE_COMMAND} -D INPUT=${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf
            -D OUTPUT=${ST_HD_FONT_SRC} -D NS=st -P ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    DEPENDS ${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    VERBATIM)
  # The HD dialogue's font (RocknRoll One, SIL OFL 1.1): st::kHdTextFontData, beside the menu's Inter Bold.
  set(ST_HD_FONT_SRC_TEXT ${CMAKE_CURRENT_BINARY_DIR}/st_hd_text_font_data.cpp)
  add_custom_command(
    OUTPUT ${ST_HD_FONT_SRC_TEXT}
    COMMAND ${CMAKE_COMMAND} -D INPUT=${NTR_ENGINE_DIR}/frontend/res/fonts/RocknRollOne-Regular.ttf
            -D OUTPUT=${ST_HD_FONT_SRC_TEXT} -D NS=st -D NAME=kHdTextFont -P ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    DEPENDS ${NTR_ENGINE_DIR}/frontend/res/fonts/RocknRollOne-Regular.ttf ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
    VERBATIM)
  list(APPEND ST_HD_FONT_SRC ${ST_HD_FONT_SRC_TEXT})
  include(${NTR_ENGINE_DIR}/cmake/ButtonIcons.cmake)
  ntr_button_icons(ST_BUTTON_ICONS_SRC)
  include(${NTR_ENGINE_DIR}/cmake/HdArt.cmake)
  ntr_hd_art(ST_HD_ART_SRC st)
  list(APPEND ST_BUTTON_ICONS_SRC ${ST_HD_ART_SRC})

  add_library(st_main SHARED
    ${ST_DIR}/frontend/src/main.cpp ${ST_DIR}/frontend/src/st_game.cpp ${ST_DIR}/frontend/src/st_hooks.cpp ${ST_DIR}/frontend/src/st_outfit.cpp ${ST_DIR}/frontend/src/st_outfit_hook.cpp ${ST_DIR}/frontend/src/st_warp.cpp
    ${ST_DIR}/frontend/src/st_stick.cpp ${ST_DIR}/frontend/src/st_pad.cpp ${ST_DIR}/frontend/src/st_freecam.cpp ${ST_DIR}/frontend/src/st_prompt.cpp ${ST_DIR}/frontend/src/st_zelda.cpp ${NTR_ENGINE_DIR}/remaster/src/companion_control.cpp ${NTR_ENGINE_DIR}/remaster/src/phantom_control.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_detectors.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_session.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_timer.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_hud.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_menu.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_entry.cpp ${NTR_ENGINE_SRC}/boss_rush_host.cpp ${NTR_ENGINE_SRC}/boss_rush_ui.cpp ${ST_DIR}/frontend/src/st_boss_rush.cpp ${NTR_ENGINE_DIR}/../backends/melonds/src/phantom_zelda_st.cpp ${ST_DIR}/frontend/src/st_fast_travel.cpp ${ST_DIR}/frontend/src/st_fast_travel_hook.cpp ${ST_DIR}/frontend/src/st_tower.cpp ${NTR_ENGINE_SRC}/fast_travel.cpp ${ST_DIR}/frontend/src/st_showcase.cpp ${ST_DIR}/frontend/src/st_showcase_draw.cpp ${ST_DIR}/frontend/src/st_showcase_art.cpp ${ST_DIR}/frontend/src/st_text.cpp
    ${ST_DIR}/frontend/src/st_actions.cpp ${ST_DIR}/frontend/src/st_flute_buttons.cpp ${ST_DIR}/frontend/src/st_aim.cpp ${ST_DIR}/frontend/src/st_targets.cpp ${ST_DIR}/frontend/src/st_lock.cpp ${ST_DIR}/frontend/src/st_dev.cpp ${ST_DIR}/frontend/src/st_scenes.cpp ${NTR_ENGINE_SRC}/bmg_text.cpp ${ST_DIR}/frontend/src/st_dialogue.cpp ${ST_DIR}/frontend/src/st_dialogue_rules.cpp ${NTR_ENGINE_SRC}/dev_menu.cpp ${NTR_ENGINE_SRC}/save_sink.cpp ${NTR_ENGINE_SRC}/dev_save.cpp ${NTR_ENGINE_SRC}/dev_states.cpp
    ${ST_DIR}/frontend/src/st_train.cpp
    ${ST_DIR}/frontend/src/st_rail_route.cpp
    ${ST_HD_FONT_SRC} ${ST_BUTTON_ICONS_SRC}
    ${NTR_ENGINE_SRC}/game_module.cpp ${NTR_ENGINE_SRC}/read_ahead.cpp ${NTR_ENGINE_SRC}/png.cpp ${NTR_ENGINE_SRC}/android_bridge.cpp
    ${NTR_ENGINE_SRC}/pad_input.cpp ${NTR_ENGINE_SRC}/second_display.cpp ${NTR_ENGINE_SRC}/gl_present.cpp ${NTR_ENGINE_SRC}/screen_filter.cpp ${NTR_ENGINE_SRC}/upscaler.cpp ${NTR_ENGINE_SRC}/rom_sprites.cpp ${NTR_ENGINE_SRC}/ui_text.cpp
    ${NTR_ENGINE_SRC}/rom_art.cpp ${NTR_ENGINE_SRC}/link_costume.cpp
    ${NTR_ENGINE_SRC}/gles_compat.cpp ${NTR_ENGINE_SRC}/log_file.cpp ${NTR_ENGINE_SRC}/perf_log.cpp
    ${NTR_ENGINE_SRC}/cpu_info.cpp ${NTR_ENGINE_SRC}/button_map.cpp ${NTR_ENGINE_SRC}/touch_seq.cpp ${NTR_ENGINE_SRC}/quick_wheel.cpp ${NTR_ENGINE_SRC}/quick_wheel_draw.cpp ${NTR_ENGINE_SRC}/aim_hud.cpp ${NTR_ENGINE_SRC}/target_hud.cpp ${NTR_ENGINE_SRC}/item_targets.cpp ${NTR_ENGINE_SRC}/cannon_aim.cpp ${NTR_ENGINE_SRC}/stroke.cpp ${NTR_ENGINE_SRC}/item_aim.cpp ${NTR_ENGINE_SRC}/vehicle_input.cpp ${NTR_ENGINE_SRC}/touch_zones.cpp ${NTR_ENGINE_SRC}/vehicle_binds.cpp
  )
  target_include_directories(st_main PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/st_gen ${ST_DIR}/frontend/src ${NTR_ENGINE_SRC} ${NTR_ENGINE_DIR}/remaster/src ${NTR_ENGINE_DIR}/remaster/boss_rush ${NTR_ENGINE_DIR}/../backends/melonds/src ${NTR_ENGINE_DIR}/third_party/stb)
  target_compile_options(st_main PRIVATE -O2)
  target_link_libraries(st_main PRIVATE ntr_runtime ntr_common SDL3::SDL3-static android log EGL
                        "$<LINK_GROUP:RESCAN,ntr_runtime,melonds_core>")
  ntr_dev_save(st_main st)  # (developer builds: ST_DEV_SAVE in the environment)
endif()
if(NOT ANDROID)
  add_subdirectory(${NTR_ENGINE_DIR}/tools tools)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/frontend/CMakeLists.txt" AND NTR_BUILD_LAUNCHER AND NOT ANDROID)
  add_subdirectory(frontend frontend)
endif()

if(FFCC_BUILD_TESTS AND NOT ANDROID)
  enable_testing()
  add_subdirectory(tests tests)
endif()
