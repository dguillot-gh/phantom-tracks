# Spirit Tracks: the recompiled game (st_game, from the player's ROM) and the program (SpiritTracks).
# ST_CONFIG_CODE (the recompiler's config: bkie, bkip, or bkip1 for Europe Revision 1, whose overlays differ) is picked
# The engine's frontend files (engine/frontend/src), shared by the games; this folder's src/ is the game's own.
set(NTR_ENGINE_SRC ${NTR_ENGINE_DIR}/frontend/src)
# from scripts/game.json by the root project, after it checked the ROM.
if(ST_ROM)
  message(STATUS "Spirit Tracks config: ${ST_CONFIG_CODE}")
endif()
set(ST_CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/config/${ST_CONFIG_CODE})
# The version and commit the program shows (menu header, window title): "v0.1.0 (abc1234)", "-dirty" with local changes.
execute_process(COMMAND git rev-parse --short=7 HEAD WORKING_DIRECTORY ${NTR_REPO_DIR}
                OUTPUT_VARIABLE ST_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND git status --porcelain --untracked-files=no WORKING_DIRECTORY ${NTR_REPO_DIR}
                OUTPUT_VARIABLE ST_GIT_DIRTY OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT ST_GIT_COMMIT)
  set(ST_GIT_COMMIT "unknown")
elseif(ST_GIT_DIRTY)
  string(APPEND ST_GIT_COMMIT "-dirty")
endif()
# CI passes -DST_VERSION from the release tag (v0.2.1 -> 0.2.1), so the exe says what the Release says; local builds
# show the project's version.
set(ST_VERSION "${PROJECT_VERSION}" CACHE STRING "Version the program shows (CI: the release tag)")
set(ST_BUILD_LABEL "v${ST_VERSION} (${ST_GIT_COMMIT})")

# The game's identity for the engine's frontend files (engine/frontend/src/game_info.hpp.in -> generated/game_info.hpp),
# scripts/game.json: title, log tag, repository, and the app package (JNI names, module file names).
string(JSON NTR_GAME_TITLE GET "${ST_GAME_METADATA}" name)
string(JSON NTR_LOG_TAG GET "${ST_GAME_METADATA}" logTag)
string(JSON NTR_REPORT_REPO GET "${ST_GAME_METADATA}" github)
string(JSON ntr_package GET "${ST_GAME_METADATA}" package)
string(REGEX REPLACE "^.*[.]" "" NTR_GAME_SHORT "${ntr_package}")      # com.strecomp.st -> st
configure_file(${NTR_ENGINE_SRC}/game_info.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/game_info.hpp @ONLY)
include_directories(${CMAKE_CURRENT_BINARY_DIR}/generated)
if(EXISTS ${NTR_REPO_DIR}/.git)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${NTR_REPO_DIR}/.git)
endif()

# Embedded HD font (Inter Bold, SIL OFL 1.1) for optional vector text rendering.
set(ST_HD_FONT_SRC ${CMAKE_CURRENT_BINARY_DIR}/hd_font_data.cpp)
add_custom_command(
  OUTPUT ${ST_HD_FONT_SRC}
  COMMAND ${CMAKE_COMMAND}
          -D INPUT=${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf
          -D OUTPUT=${ST_HD_FONT_SRC} -D NS=st
          -P ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
  DEPENDS ${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
  COMMENT "Embedding HD font (Inter-Bold.ttf)"
  VERBATIM)
# The HD dialogue's font (RocknRoll One, SIL OFL 1.1): st::kHdTextFontData, beside the menu's Inter Bold.
set(ST_HD_FONT_SRC_TEXT ${CMAKE_CURRENT_BINARY_DIR}/hd_text_font_data.cpp)
add_custom_command(
  OUTPUT ${ST_HD_FONT_SRC_TEXT}
  COMMAND ${CMAKE_COMMAND} -D INPUT=${NTR_ENGINE_DIR}/frontend/res/fonts/RocknRollOne-Regular.ttf
          -D OUTPUT=${ST_HD_FONT_SRC_TEXT} -D NS=st -D NAME=kHdTextFont -P ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
  DEPENDS ${NTR_ENGINE_DIR}/frontend/res/fonts/RocknRollOne-Regular.ttf ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
  VERBATIM)
list(APPEND ST_HD_FONT_SRC ${ST_HD_FONT_SRC_TEXT})
# The button and key icons (Kenney Input Prompts, CC0).
include(${NTR_ENGINE_DIR}/cmake/ButtonIcons.cmake)
ntr_button_icons(ST_BUTTON_ICONS_SRC)
# Our own drawings of the hearts, item boxes, menu bars and title cards ("HD text and menus").
include(${NTR_ENGINE_DIR}/cmake/HdArt.cmake)
ntr_hd_art(ST_HD_ART_SRC st)
list(APPEND ST_BUTTON_ICONS_SRC ${ST_HD_ART_SRC})

# ---- Android: the game's C comes from a PC build (recomp_generated), compiled here for the phone ----
if(ANDROID)
  set(ST_GENERATED_DIR "" CACHE PATH "The recomp_generated folder of a PC build (scripts/build.py build --generate-only)")
  if(ST_SHELL)
    # The shell APK: no game inside. libstbuild = the recompiler + TinyCC (LGPL, kept in its own library), which build
    # files/game/libst_game.so on the phone from the player's ROM (android_build.cpp).
    set(TCC_DIR ${NTR_ENGINE_DIR}/third_party/tinycc)
    include(${NTR_ENGINE_DIR}/tools/tinycc_id.cmake)  # (NTR_TCC_ID: the object cache's name for TinyCC)
    ntr_tinycc_id(NTR_TCC_ID ${TCC_DIR})
    add_library(stbuild SHARED ${NTR_ENGINE_SRC}/android_build.cpp ${NTR_ENGINE_SRC}/game_builder.cpp ${NTR_ENGINE_SRC}/game_compile.cpp ${NTR_ENGINE_SRC}/save_pack.cpp src/st_game.cpp ${TCC_DIR}/libtcc.c)
    target_compile_definitions(stbuild PRIVATE "NTR_TCC_ID=\"${NTR_TCC_ID}\"")
    set_source_files_properties(${TCC_DIR}/libtcc.c PROPERTIES COMPILE_OPTIONS "-w" COMPILE_DEFINITIONS "ONE_SOURCE=1")
    target_include_directories(stbuild PRIVATE src ${NTR_ENGINE_SRC} ${TCC_DIR}/config/android ${TCC_DIR})
    target_compile_options(stbuild PRIVATE -O2)
    target_link_libraries(stbuild PRIVATE ntr_recomp ntr_common log)
  elseif(NOT EXISTS "${ST_GENERATED_DIR}/func_table.c")
    message(FATAL_ERROR "ST_GENERATED_DIR must be a PC build's recomp_generated folder (run scripts/build.py build --generate-only first)")
  endif()
  file(GLOB ST_GEN_SHARDS CONFIGURE_DEPENDS "${ST_GENERATED_DIR}/funcs_*.c")
  if(NOT ST_SHELL)
  add_library(st_game SHARED ${ST_GENERATED_DIR}/func_table.c ${ST_GEN_SHARDS})
  target_include_directories(st_game PRIVATE ${ST_GENERATED_DIR} ${NTR_ENGINE_DIR}/runtime/include)
  target_compile_definitions(st_game PRIVATE NTR_GAME_MODULE=1)
  set_target_properties(st_game PROPERTIES C_VISIBILITY_PRESET hidden)
  target_compile_options(st_game PRIVATE -w -ffreestanding -fno-stack-protector -O2)
  target_link_options(st_game PRIVATE -nostdlib)
  endif()

  # SDL's Android activity loads the program as libmain.so and calls its SDL_main.
  add_library(main SHARED src/main.cpp ${NTR_ENGINE_SRC}/game_module.cpp ${NTR_ENGINE_SRC}/read_ahead.cpp src/st_game.cpp src/st_hooks.cpp src/st_outfit.cpp src/st_outfit_hook.cpp src/st_warp.cpp src/st_stick.cpp src/st_pad.cpp src/st_freecam.cpp src/st_prompt.cpp src/st_lock.cpp src/st_zelda.cpp ${NTR_ENGINE_DIR}/remaster/src/companion_control.cpp ${NTR_ENGINE_DIR}/remaster/src/phantom_control.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_detectors.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_session.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_timer.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_hud.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_menu.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_entry.cpp ${NTR_ENGINE_SRC}/boss_rush_host.cpp ${NTR_ENGINE_SRC}/boss_rush_ui.cpp src/st_boss_rush.cpp ${NTR_ENGINE_DIR}/../backends/melonds/src/phantom_zelda_st.cpp src/st_fast_travel.cpp src/st_fast_travel_hook.cpp src/st_tower.cpp ${NTR_ENGINE_SRC}/fast_travel.cpp src/st_showcase.cpp src/st_showcase_draw.cpp src/st_showcase_art.cpp src/st_dev.cpp src/st_scenes.cpp ${NTR_ENGINE_SRC}/bmg_text.cpp src/st_dialogue.cpp src/st_dialogue_rules.cpp ${NTR_ENGINE_SRC}/dev_menu.cpp ${NTR_ENGINE_SRC}/save_sink.cpp ${NTR_ENGINE_SRC}/dev_save.cpp ${NTR_ENGINE_SRC}/dev_states.cpp src/st_text.cpp
              ${ST_HD_FONT_SRC} ${ST_BUTTON_ICONS_SRC} ${NTR_ENGINE_SRC}/png.cpp ${NTR_ENGINE_SRC}/android_bridge.cpp ${NTR_ENGINE_SRC}/pad_input.cpp ${NTR_ENGINE_SRC}/second_display.cpp ${NTR_ENGINE_SRC}/gl_present.cpp ${NTR_ENGINE_SRC}/screen_filter.cpp ${NTR_ENGINE_SRC}/upscaler.cpp ${NTR_ENGINE_SRC}/rom_sprites.cpp ${NTR_ENGINE_SRC}/ui_text.cpp ${NTR_ENGINE_SRC}/rom_art.cpp ${NTR_ENGINE_SRC}/link_costume.cpp ${NTR_ENGINE_SRC}/gles_compat.cpp ${NTR_ENGINE_SRC}/log_file.cpp ${NTR_ENGINE_SRC}/perf_log.cpp ${NTR_ENGINE_SRC}/cpu_info.cpp ${NTR_ENGINE_SRC}/button_map.cpp ${NTR_ENGINE_SRC}/touch_seq.cpp ${NTR_ENGINE_SRC}/quick_wheel.cpp ${NTR_ENGINE_SRC}/quick_wheel_draw.cpp ${NTR_ENGINE_SRC}/aim_hud.cpp ${NTR_ENGINE_SRC}/target_hud.cpp ${NTR_ENGINE_SRC}/item_targets.cpp ${NTR_ENGINE_SRC}/cannon_aim.cpp ${NTR_ENGINE_SRC}/stroke.cpp ${NTR_ENGINE_SRC}/item_aim.cpp ${NTR_ENGINE_SRC}/vehicle_input.cpp ${NTR_ENGINE_SRC}/touch_zones.cpp ${NTR_ENGINE_SRC}/vehicle_binds.cpp src/st_actions.cpp src/st_flute_buttons.cpp src/st_aim.cpp src/st_targets.cpp src/st_train.cpp src/st_rail_route.cpp)
  target_include_directories(main PRIVATE src ${NTR_ENGINE_SRC} ${NTR_ENGINE_DIR}/remaster/src ${NTR_ENGINE_DIR}/remaster/boss_rush ${NTR_ENGINE_DIR}/../backends/melonds/src ${NTR_ENGINE_DIR}/third_party/stb)
  ntr_dev_save(main)  # (developer builds: a save for the dev sandbox, cmake/DevSave.cmake)
  target_compile_options(main PRIVATE -O2)
  target_link_libraries(main PRIVATE ntr_runtime ntr_common SDL3::SDL3-static android log EGL
                        "$<LINK_GROUP:RESCAN,ntr_runtime,melonds_core>")
  if(NOT ST_SHELL)
    add_dependencies(main st_game)
  endif()
  return()
endif()

# ---- the recompiled game: built only with ST_ROM (it is generated from the player's own ROM, never committed) ----
if(ST_ROM)
  set(ST_GEN_DIR ${CMAKE_BINARY_DIR}/recomp_generated)
  # ntr-recomp writes func_table.c and 64 shards funcs_000.c .. funcs_063.c (plus funcs.h).
  set(ST_GEN_SOURCES ${ST_GEN_DIR}/func_table.c)
  foreach(i RANGE 63)
    if(i LESS 10)
      set(n "00${i}")
    else()
      set(n "0${i}")
    endif()
    list(APPEND ST_GEN_SOURCES ${ST_GEN_DIR}/funcs_${n}.c)
  endforeach()

  file(GLOB ST_ARM7_SEEDS CONFIGURE_DEPENDS ${ST_CONFIG}/arm7.txt)  # (optional: a release may have none yet)
  add_custom_command(
    OUTPUT ${ST_GEN_SOURCES} ${ST_GEN_DIR}/funcs.h
    COMMAND ntr-recomp --rom "${ST_ROM}" --config "${ST_CONFIG}" --out "${ST_GEN_DIR}"
            --report "${CMAKE_BINARY_DIR}/recomp_report.txt"
    DEPENDS ntr-recomp ${ST_CONFIG}/functions.txt ${ST_CONFIG}/hooks.txt ${ST_CONFIG}/regions.txt ${ST_ARM7_SEEDS} "${ST_ROM}"
    COMMENT "Recompiling the game's code from your ROM"
    VERBATIM)
  # Only the C (what the Android build needs): cmake --build --preset release --target st_generate
  add_custom_target(st_generate DEPENDS ${ST_GEN_SOURCES} ${ST_GEN_DIR}/funcs.h)

  # A freestanding shared library: the runtime's services reach it through a table when it is loaded (ntr/recomp.h).
  add_library(st_game MODULE ${ST_GEN_SOURCES})
  if(APPLE)
    set_target_properties(st_game PROPERTIES SUFFIX ".dylib")
  endif()
  target_include_directories(st_game PRIVATE ${ST_GEN_DIR} ${NTR_ENGINE_DIR}/runtime/include)
  target_compile_definitions(st_game PRIVATE NTR_GAME_MODULE=1)
  set_target_properties(st_game PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    C_VISIBILITY_PRESET hidden)
  set(ST_GAME_OPT "" CACHE STRING "Optimization flag for the recompiled game (default /O1 or -O1)")
  if(MSVC)
    if(NOT ST_GAME_OPT)
      set(ST_GAME_OPT /O1)
    endif()
    target_compile_options(st_game PRIVATE /w /GS- /Zl ${ST_GAME_OPT})
    target_link_options(st_game PRIVATE /NODEFAULTLIB /NOENTRY)
  else()
    if(NOT ST_GAME_OPT)
      set(ST_GAME_OPT -O1)
    endif()
    target_compile_options(st_game PRIVATE -w -ffreestanding -fno-stack-protector ${ST_GAME_OPT})
    if(NOT APPLE)
      target_link_options(st_game PRIVATE -nostdlib)
    endif()
  endif()
else()
  message(STATUS "ST_ROM not set: building the program only (it needs st_game next to it to play)")
endif()

# ---- the program ----
add_executable(SpiritTracks src/main.cpp ${NTR_ENGINE_SRC}/pad_input.cpp ${NTR_ENGINE_SRC}/game_module.cpp ${NTR_ENGINE_SRC}/read_ahead.cpp src/st_game.cpp src/st_hooks.cpp src/st_outfit.cpp src/st_outfit_hook.cpp src/st_warp.cpp src/st_stick.cpp src/st_pad.cpp src/st_freecam.cpp src/st_prompt.cpp src/st_lock.cpp src/st_zelda.cpp ${NTR_ENGINE_DIR}/remaster/src/companion_control.cpp ${NTR_ENGINE_DIR}/remaster/src/phantom_control.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_detectors.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_session.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_timer.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_hud.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_menu.cpp ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_entry.cpp ${NTR_ENGINE_SRC}/boss_rush_host.cpp ${NTR_ENGINE_SRC}/boss_rush_ui.cpp src/st_boss_rush.cpp ${NTR_ENGINE_DIR}/../backends/melonds/src/phantom_zelda_st.cpp src/st_fast_travel.cpp src/st_fast_travel_hook.cpp src/st_tower.cpp ${NTR_ENGINE_SRC}/fast_travel.cpp src/st_showcase.cpp src/st_showcase_draw.cpp src/st_showcase_art.cpp src/st_dev.cpp src/st_scenes.cpp ${NTR_ENGINE_SRC}/bmg_text.cpp src/st_dialogue.cpp src/st_dialogue_rules.cpp ${NTR_ENGINE_SRC}/dev_menu.cpp ${NTR_ENGINE_SRC}/save_sink.cpp ${NTR_ENGINE_SRC}/dev_save.cpp ${NTR_ENGINE_SRC}/dev_states.cpp src/st_text.cpp
               ${ST_HD_FONT_SRC} ${ST_BUTTON_ICONS_SRC} ${NTR_ENGINE_SRC}/png.cpp ${NTR_ENGINE_SRC}/screen_filter.cpp ${NTR_ENGINE_SRC}/upscaler.cpp ${NTR_ENGINE_SRC}/rom_sprites.cpp ${NTR_ENGINE_SRC}/ui_text.cpp ${NTR_ENGINE_SRC}/menu.cpp ${NTR_ENGINE_SRC}/menu_draw.cpp ${NTR_ENGINE_SRC}/menu_model.cpp ${NTR_ENGINE_SRC}/rom_art.cpp ${NTR_ENGINE_SRC}/link_costume.cpp ${NTR_ENGINE_SRC}/log_file.cpp ${NTR_ENGINE_SRC}/perf_log.cpp ${NTR_ENGINE_SRC}/button_map.cpp ${NTR_ENGINE_SRC}/touch_seq.cpp ${NTR_ENGINE_SRC}/quick_wheel.cpp ${NTR_ENGINE_SRC}/quick_wheel_draw.cpp ${NTR_ENGINE_SRC}/aim_hud.cpp ${NTR_ENGINE_SRC}/target_hud.cpp ${NTR_ENGINE_SRC}/item_targets.cpp ${NTR_ENGINE_SRC}/cannon_aim.cpp ${NTR_ENGINE_SRC}/stroke.cpp ${NTR_ENGINE_SRC}/item_aim.cpp ${NTR_ENGINE_SRC}/vehicle_input.cpp ${NTR_ENGINE_SRC}/touch_zones.cpp ${NTR_ENGINE_SRC}/vehicle_binds.cpp src/st_actions.cpp src/st_flute_buttons.cpp src/st_aim.cpp src/st_targets.cpp src/st_train.cpp src/st_rail_route.cpp ${NTR_ENGINE_SRC}/bug_report.cpp ${NTR_ENGINE_SRC}/cpu_info.cpp)
if(NTR_METAL)
  target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/mtl_present.mm ${NTR_ENGINE_SRC}/mtl_present_ui.mm)
  target_compile_definitions(SpiritTracks PRIVATE NTR_METAL=1 NTR_UPSCALER_NO_GL=1)
  set_source_files_properties(${NTR_ENGINE_SRC}/mtl_present.mm ${NTR_ENGINE_SRC}/mtl_present_ui.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(SpiritTracks PRIVATE "-framework Metal" "-framework QuartzCore")
else()
  target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/gl_present.cpp)
endif()
if(APPLE)
  target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/mac_platform.mm)
  set_source_files_properties(${NTR_ENGINE_SRC}/mac_platform.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(SpiritTracks PRIVATE "-framework Cocoa" "-framework Foundation" "-framework UniformTypeIdentifiers")
endif()
target_compile_definitions(SpiritTracks PRIVATE "ST_BUILD_LABEL=\"${ST_BUILD_LABEL}\"" "NTR_BUILD_LABEL=\"${ST_BUILD_LABEL}\"")
target_include_directories(SpiritTracks PRIVATE src ${NTR_ENGINE_SRC} ${NTR_ENGINE_DIR}/remaster/src ${NTR_ENGINE_DIR}/remaster/boss_rush ${NTR_ENGINE_DIR}/../backends/melonds/src ${NTR_ENGINE_DIR}/third_party/stb)
set_target_properties(SpiritTracks PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
set(ST_BOSSES_EMBEDDED_SRC ${CMAKE_CURRENT_BINARY_DIR}/st_bosses_embedded.cpp)
add_custom_command(
  OUTPUT ${ST_BOSSES_EMBEDDED_SRC}
  COMMAND ${CMAKE_COMMAND} -D INPUT=${NTR_REPO_DIR}/data/boss_rush/st_bosses.json
          -D OUTPUT=${ST_BOSSES_EMBEDDED_SRC} -D FN=embedded_st_bosses_json
          -P ${NTR_ENGINE_DIR}/cmake/EmbedBossManifest.cmake
  DEPENDS ${NTR_REPO_DIR}/data/boss_rush/st_bosses.json ${NTR_ENGINE_DIR}/cmake/EmbedBossManifest.cmake
  VERBATIM)
target_sources(SpiritTracks PRIVATE ${ST_BOSSES_EMBEDDED_SRC})
target_compile_definitions(SpiritTracks PRIVATE NTR_EMBEDDED_ST_BOSSES=1)
add_custom_command(TARGET SpiritTracks POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:SpiritTracks>/data/boss_rush"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${NTR_REPO_DIR}/data/boss_rush/st_bosses.json"
          "$<TARGET_FILE_DIR:SpiritTracks>/data/boss_rush/st_bosses.json"
  COMMENT "Copying Boss Rush manifest for Spirit Tracks")
ntr_dev_save(SpiritTracks)  # (developer builds: a save for the dev sandbox, cmake/DevSave.cmake)
if(ST_ROM)
  add_dependencies(SpiritTracks st_game)  # (built together, next to the program)
endif()
target_link_libraries(SpiritTracks PRIVATE ntr_runtime ntr_common SDL3::SDL3-static)

# ---- first-run setup: the program builds st_game from the player's ROM itself (game_builder.cpp: the recompiler +
# TinyCC, LGPL), into the data folder. Its headers and config are packed into the program. ----
option(NTR_RUNTIME_ONLY "Build lean runtime exe without embedded launcher/TinyCC/clang" OFF)
if((WIN32 OR UNIX) AND NOT NTR_RUNTIME_ONLY)  # (Windows, Linux and macOS; Android returned above)
  set(TCC_DIR ${NTR_ENGINE_DIR}/third_party/tinycc)
  include(${NTR_ENGINE_DIR}/tools/tinycc_id.cmake)  # (NTR_TCC_ID: the object cache's name for TinyCC)
  ntr_tinycc_id(NTR_TCC_ID ${TCC_DIR})
  include(${NTR_ENGINE_DIR}/cmake/ControllerArt.cmake)
  ntr_controller_art(ST_CONTROLLER_ART_SRC)
  target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/game_builder.cpp ${NTR_ENGINE_SRC}/game_compile.cpp ${NTR_ENGINE_SRC}/pc_launcher.cpp ${ST_CONTROLLER_ART_SRC} ${TCC_DIR}/libtcc.c)
  target_compile_definitions(SpiritTracks PRIVATE "NTR_TCC_ID=\"${NTR_TCC_ID}\"")
  if(WIN32)
    target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/win_pick.cpp)
    target_link_libraries(SpiritTracks PRIVATE comdlg32)
    target_include_directories(SpiritTracks PRIVATE ${TCC_DIR}/config/windows)
  elseif(APPLE)
    target_include_directories(SpiritTracks PRIVATE ${TCC_DIR}/config/macos)
  else()
    target_include_directories(SpiritTracks PRIVATE ${TCC_DIR}/config/linux)
  endif()
  set_source_files_properties(${TCC_DIR}/libtcc.c PROPERTIES COMPILE_OPTIONS "-w" COMPILE_DEFINITIONS "ONE_SOURCE=1")
  set_source_files_properties(${NTR_ENGINE_SRC}/game_builder.cpp ${NTR_ENGINE_SRC}/game_compile.cpp PROPERTIES INCLUDE_DIRECTORIES "${TCC_DIR}")
  target_link_libraries(SpiritTracks PRIVATE ntr_recomp)
  target_compile_definitions(SpiritTracks PRIVATE ST_PC_SETUP=1)
  # The compiler's support files are packed into the exe (unpacked to the data folder only while building).
  set(ST_TOOLCHAIN_CPP ${CMAKE_CURRENT_BINARY_DIR}/embedded_toolchain_data.cpp)
  file(GLOB_RECURSE ST_TOOLCHAIN_INPUTS CONFIGURE_DEPENDS ${TCC_DIR}/include/* ${TCC_DIR}/win32/lib/*
       ${NTR_ENGINE_DIR}/runtime/include/* ${CMAKE_CURRENT_SOURCE_DIR}/config/*)
  add_custom_command(OUTPUT ${ST_TOOLCHAIN_CPP}
    COMMAND ${CMAKE_COMMAND} -DOUT=${ST_TOOLCHAIN_CPP} -DTCC=${TCC_DIR} -DONDEVICE=${NTR_ENGINE_DIR}/tools/ondevice
            -DRT=${NTR_ENGINE_DIR}/runtime/include -DCFG=${CMAKE_CURRENT_SOURCE_DIR}/config -P ${NTR_ENGINE_DIR}/tools/embed_toolchain.cmake
    DEPENDS ${NTR_ENGINE_DIR}/tools/embed_toolchain.cmake ${ST_TOOLCHAIN_INPUTS}
            ${NTR_ENGINE_DIR}/tools/ondevice/stdint.h ${NTR_ENGINE_DIR}/tools/ondevice/string.h
            ${NTR_ENGINE_DIR}/tools/ondevice/dllstart.c
    VERBATIM)
  target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/embedded_toolchain.cpp ${ST_TOOLCHAIN_CPP})
  set_source_files_properties(${ST_TOOLCHAIN_CPP} PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src;${NTR_ENGINE_SRC}")
  # The optimised build (pc_optimizer.cpp): clang + lld packed into the exe too. ST_PC_CLANG_DIR: a folder with
  # clang.exe, ld.lld.exe, their DLLs, libmsvcrt.a, dllstart.c and chkstk_ms.S (CI: build.yml).
  set(ST_DATA_NAME "" CACHE STRING "PC data folder name under %APPDATA%\\ST-Recomp (empty: SpiritTracks; test builds: their own)")
  if(ST_DATA_NAME)
    target_compile_definitions(SpiritTracks PRIVATE "ST_DATA_NAME=\"${ST_DATA_NAME}\"")
  endif()
  set(ST_PC_CLANG_DIR "" CACHE PATH "Folder with the clang + lld to pack into the exe for the optimised game build")
  if(ST_PC_CLANG_DIR)
    enable_language(ASM)
    set(ST_CLANG_OUT ${CMAKE_CURRENT_BINARY_DIR}/clang_pack)
    file(MAKE_DIRECTORY ${ST_CLANG_OUT})
    file(GLOB ST_CLANG_INPUTS CONFIGURE_DEPENDS ${ST_PC_CLANG_DIR}/*)
    add_custom_command(OUTPUT ${ST_CLANG_OUT}/clang_pack_index.cpp ${ST_CLANG_OUT}/clang_pack.S ${ST_CLANG_OUT}/clang_pack.bin
      COMMAND ${CMAKE_COMMAND} -DDIR=${ST_PC_CLANG_DIR} -DOUT=${ST_CLANG_OUT} -P ${NTR_ENGINE_DIR}/tools/embed_clang.cmake
      DEPENDS ${NTR_ENGINE_DIR}/tools/embed_clang.cmake ${ST_CLANG_INPUTS}
      VERBATIM)
    set_source_files_properties(${ST_CLANG_OUT}/clang_pack.S PROPERTIES OBJECT_DEPENDS ${ST_CLANG_OUT}/clang_pack.bin)
    set_source_files_properties(${ST_CLANG_OUT}/clang_pack_index.cpp PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src;${NTR_ENGINE_SRC}")
    target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/pc_optimizer.cpp ${ST_CLANG_OUT}/clang_pack_index.cpp ${ST_CLANG_OUT}/clang_pack.S)
    target_compile_definitions(SpiritTracks PRIVATE ST_PC_CLANG=1)
  endif()
endif()
if(NTR_GLES_SHADERS)  # (the gles-test preset: the phone's renderer, its ES shaders and gles_compat, on the PC)
  target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_SRC}/gles_compat.cpp)
  target_compile_definitions(SpiritTracks PRIVATE NTR_GLES_TEST=1)
endif()
if(APPLE)
  # Apple's ld64 resolves circular dependencies between static libraries automatically.
  target_link_libraries(SpiritTracks PRIVATE ntr_runtime melonds_core)
elseif(NOT MSVC)
  # melonDS calls the Platform:: functions ntr_runtime defines and ntr_runtime calls melonDS: rescan them (GNU ld).
  target_link_libraries(SpiritTracks PRIVATE "$<LINK_GROUP:RESCAN,ntr_runtime,melonds_core>")
endif()
if(WIN32)
  enable_language(RC)
  target_sources(SpiritTracks PRIVATE ${NTR_ENGINE_DIR}/frontend/app.rc)
  set_source_files_properties(${NTR_ENGINE_DIR}/frontend/app.rc PROPERTIES
    OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(SpiritTracks PRIVATE opengl32 user32 advapi32 shell32 ws2_32 iphlpapi)
  # A windowed program (no console window behind it); its output still goes to a redirected stdout/stderr.
  if(MSVC)
    target_link_options(SpiritTracks PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
  else()
    target_link_options(SpiritTracks PRIVATE -mwindows)
  endif()
endif()

include(${NTR_ENGINE_DIR}/cmake/InstallGame.cmake)
