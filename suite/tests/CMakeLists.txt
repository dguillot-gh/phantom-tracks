add_executable(test_game_registry ${NTR_ENGINE_DIR}/tests/test_game_registry.cpp)
target_link_libraries(test_game_registry PRIVATE ntr_common)
add_test(NAME game_registry COMMAND test_game_registry)

# Vehicle controls (frontend/src/touch_seq.hpp, vehicle_input.hpp, touch_zones.hpp): touch sequences, the input blend,
# the touch zones (no SDL needed).
add_executable(test_touch_seq ${NTR_ENGINE_DIR}/tests/test_touch_seq.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp)
target_include_directories(test_touch_seq PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME touch_seq COMMAND test_touch_seq)

add_executable(test_save_flow ${NTR_ENGINE_DIR}/tests/test_save_flow.cpp)
target_include_directories(test_save_flow PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME save_flow COMMAND test_save_flow)

add_executable(test_quick_wheel ${NTR_ENGINE_DIR}/tests/test_quick_wheel.cpp ${NTR_ENGINE_DIR}/frontend/src/quick_wheel.cpp)
target_include_directories(test_quick_wheel PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME quick_wheel COMMAND test_quick_wheel)
# Fast travel, the tab both games share (frontend/src/fast_travel.hpp).
add_executable(test_fast_travel ${NTR_ENGINE_DIR}/tests/test_fast_travel.cpp ${NTR_ENGINE_DIR}/frontend/src/fast_travel.cpp)
target_include_directories(test_fast_travel PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME fast_travel COMMAND test_fast_travel)
add_executable(test_vehicle_input ${NTR_ENGINE_DIR}/tests/test_vehicle_input.cpp ${NTR_ENGINE_DIR}/frontend/src/vehicle_input.cpp)
target_include_directories(test_vehicle_input PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME vehicle_input COMMAND test_vehicle_input)
add_executable(test_touch_zones ${NTR_ENGINE_DIR}/tests/test_touch_zones.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_zones.cpp ${NTR_ENGINE_DIR}/frontend/src/vehicle_input.cpp)
target_include_directories(test_touch_zones PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME touch_zones COMMAND test_touch_zones)
add_executable(test_vehicle_binds ${NTR_ENGINE_DIR}/tests/test_vehicle_binds.cpp ${NTR_ENGINE_DIR}/frontend/src/vehicle_binds.cpp ${NTR_ENGINE_DIR}/frontend/src/button_map.cpp)
target_include_directories(test_vehicle_binds PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME vehicle_binds COMMAND test_vehicle_binds)
add_executable(test_cannon_aim ${NTR_ENGINE_DIR}/tests/test_cannon_aim.cpp ${NTR_ENGINE_DIR}/frontend/src/cannon_aim.cpp ${NTR_ENGINE_DIR}/frontend/src/vehicle_input.cpp ${NTR_ENGINE_DIR}/frontend/src/item_aim.cpp ${NTR_ENGINE_DIR}/frontend/src/stroke.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp)
target_include_directories(test_cannon_aim PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME cannon_aim COMMAND test_cannon_aim)
# Item-aware aiming (frontend/src/stroke.hpp, item_aim.hpp): the pen's timing rules and each profile (no SDL needed).
add_executable(test_stroke ${NTR_ENGINE_DIR}/tests/test_stroke.cpp ${NTR_ENGINE_DIR}/frontend/src/stroke.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp)
target_include_directories(test_stroke PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME stroke COMMAND test_stroke)
add_executable(test_item_aim ${NTR_ENGINE_DIR}/tests/test_item_aim.cpp ${NTR_ENGINE_DIR}/frontend/src/item_aim.cpp ${NTR_ENGINE_DIR}/frontend/src/stroke.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp)
target_include_directories(test_item_aim PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME item_aim COMMAND test_item_aim)
add_executable(test_item_targets ${NTR_ENGINE_DIR}/tests/test_item_targets.cpp ${NTR_ENGINE_DIR}/frontend/src/item_targets.cpp ${NTR_ENGINE_DIR}/frontend/src/target_hud.cpp ${NTR_ENGINE_DIR}/frontend/src/item_aim.cpp ${NTR_ENGINE_DIR}/frontend/src/stroke.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp)
target_include_directories(test_item_targets PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME item_targets COMMAND test_item_targets)
# The one-tap DS lid (runtime/src/lid_pulse.hpp): a pulse's length, repeated taps, the held lid alongside.
add_executable(test_lid_pulse ${NTR_ENGINE_DIR}/tests/test_lid_pulse.cpp)
target_include_directories(test_lid_pulse PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
find_package(Threads REQUIRED)
target_link_libraries(test_lid_pulse PRIVATE Threads::Threads)
add_test(NAME lid_pulse COMMAND test_lid_pulse)

# The ARM9 takes VBlank after the ARM7 counts it (runtime/src/vblank_count.hpp, issue #204: the game's tick).
add_executable(test_vblank_count ${NTR_ENGINE_DIR}/tests/test_vblank_count.cpp)
target_include_directories(test_vblank_count PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME vblank_count COMMAND test_vblank_count)

# Pure C++ scheduler (runtime/src/sched.{hpp,cpp}) matching the melonDS scheduler contract (a)-(h).
add_executable(test_sched ${NTR_ENGINE_DIR}/tests/test_sched.cpp ${NTR_ENGINE_DIR}/runtime/src/sched.cpp)
target_include_directories(test_sched PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME sched COMMAND test_sched)

add_executable(test_context_search ${NTR_ENGINE_DIR}/tests/test_context_search.cpp)
target_include_directories(test_context_search PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME context_search COMMAND test_context_search)

# Pure C++ SPI bus and devices (runtime/src/spi.{hpp,cpp}) matching melonDS SPIHost/PowerMan/FirmwareMem/TSC.
add_executable(test_spi ${NTR_ENGINE_DIR}/tests/test_spi.cpp ${NTR_ENGINE_DIR}/runtime/src/spi.cpp)
target_include_directories(test_spi PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME spi COMMAND test_spi)

# Whether the built game is this program's (frontend/src/game_id.hpp): Play builds it again when it is not.
add_executable(test_game_id ${NTR_ENGINE_DIR}/tests/test_game_id.cpp)
target_include_directories(test_game_id PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME game_id COMMAND test_game_id)

# The launcher's command line (frontend/src/launcher_cli.hpp, header only, GitHub issue #134).
add_executable(test_launcher_cli ${NTR_ENGINE_DIR}/tests/test_launcher_cli.cpp)
target_include_directories(test_launcher_cli PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME launcher_cli COMMAND test_launcher_cli)

# The launcher's launch options (frontend/src/launch_options.hpp, header only, GitHub issue #316).
add_executable(test_launch_options ${NTR_ENGINE_DIR}/tests/test_launch_options.cpp)
target_include_directories(test_launch_options PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME launch_options COMMAND test_launch_options)

# Portable mode (frontend/src/suite_paths.hpp, header only): which data folder the launcher uses, the copy into it.
add_executable(test_suite_paths ${NTR_ENGINE_DIR}/tests/test_suite_paths.cpp)
target_include_directories(test_suite_paths PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME suite_paths COMMAND test_suite_paths)

# The folder the clang build works in (frontend/src/build_folder.hpp, header only): one left behind by another version.
add_executable(test_build_folder ${NTR_ENGINE_DIR}/tests/test_build_folder.cpp)
target_include_directories(test_build_folder PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME build_folder COMMAND test_build_folder)

# The game build's object cache (frontend/src/obj_cache.hpp), with TinyCC compiling for real.
add_executable(test_obj_cache ${NTR_ENGINE_DIR}/tests/test_obj_cache.cpp ${NTR_ENGINE_DIR}/third_party/tinycc/libtcc.c)
set_source_files_properties(${NTR_ENGINE_DIR}/third_party/tinycc/libtcc.c TARGET_DIRECTORY test_obj_cache
                            PROPERTIES COMPILE_OPTIONS "-w" COMPILE_DEFINITIONS "ONE_SOURCE=1")
target_include_directories(test_obj_cache PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/third_party/tinycc)
if(WIN32)
  target_include_directories(test_obj_cache PRIVATE ${NTR_ENGINE_DIR}/third_party/tinycc/config/windows)
elseif(APPLE)
  target_include_directories(test_obj_cache PRIVATE ${NTR_ENGINE_DIR}/third_party/tinycc/config/macos)
else()
  target_include_directories(test_obj_cache PRIVATE ${NTR_ENGINE_DIR}/third_party/tinycc/config/linux)
endif()
target_compile_definitions(test_obj_cache PRIVATE "NTR_TEST_TCC_DIR=\"${NTR_ENGINE_DIR}/third_party/tinycc\"")
target_link_libraries(test_obj_cache PRIVATE ntr_common)
add_test(NAME obj_cache COMMAND test_obj_cache)

# The game build's TinyCC half (frontend/src/game_compile.cpp) through simulated app updates: builds, loads and calls
# a small module at each step. Not on Windows (its link needs TinyCC's lib folder from the app's assets).
if(NOT WIN32)
  add_executable(test_game_compile ${NTR_ENGINE_DIR}/tests/test_game_compile.cpp ${NTR_ENGINE_DIR}/frontend/src/game_compile.cpp
    ${NTR_ENGINE_DIR}/third_party/tinycc/libtcc.c)
  set_source_files_properties(${NTR_ENGINE_DIR}/third_party/tinycc/libtcc.c TARGET_DIRECTORY test_game_compile
    PROPERTIES COMPILE_OPTIONS "-w" COMPILE_DEFINITIONS "ONE_SOURCE=1")
  if(APPLE)
    set(NTR_TEST_TCC_CFG ${NTR_ENGINE_DIR}/third_party/tinycc/config/macos)
  else()
    set(NTR_TEST_TCC_CFG ${NTR_ENGINE_DIR}/third_party/tinycc/config/linux)
  endif()
  target_include_directories(test_game_compile PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/third_party/tinycc
    ${NTR_TEST_TCC_CFG})
  target_compile_definitions(test_game_compile PRIVATE "NTR_TEST_TCC_DIR=\"${NTR_ENGINE_DIR}/third_party/tinycc\"")
  target_link_libraries(test_game_compile PRIVATE ntr_common ${CMAKE_DL_LIBS})
  add_test(NAME game_compile COMMAND test_game_compile)
endif()

add_executable(test_suite_launcher
  ${NTR_ENGINE_DIR}/tests/test_suite_launcher.cpp
  ${NTR_ENGINE_DIR}/frontend/src/pc_updater.cpp
)
target_include_directories(test_suite_launcher PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
target_link_libraries(test_suite_launcher PRIVATE SDL3::SDL3-static)
if(WIN32)
  target_link_libraries(test_suite_launcher PRIVATE winhttp)
endif()
add_test(NAME suite_launcher COMMAND test_suite_launcher)

# The Single screen layout (frontend/src/single_screen.hpp, header only): scenes, where each screen goes, touch.
add_executable(test_single_screen ${NTR_ENGINE_DIR}/tests/test_single_screen.cpp)
target_include_directories(test_single_screen PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME single_screen COMMAND test_single_screen)
add_executable(test_hd_layout ${NTR_ENGINE_DIR}/tests/test_hd_layout.cpp)
target_include_directories(test_hd_layout PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME hd_layout COMMAND test_hd_layout)
# The Single layout's layer renders (frontend/src/single_layers.hpp, header only): the jobs asked for, finding them.
add_executable(test_single_layers ${NTR_ENGINE_DIR}/tests/test_single_layers.cpp)
target_include_directories(test_single_layers PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME single_layers COMMAND test_single_layers)
# The buffers those renders are read back through (runtime/src/read_ring.hpp, header only): never a wait for the GPU.
add_executable(test_read_ring ${NTR_ENGINE_DIR}/tests/test_read_ring.cpp)
target_include_directories(test_read_ring PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME read_ring COMMAND test_read_ring)
# The seam camera (runtime/include/ntr/seam_camera.h, frontend/src/single_screen.hpp, header only): the clip matrix's
# move to the one wide view, which 3D renders are made, touches on the one picture.
add_executable(test_seam_camera ${NTR_ENGINE_DIR}/tests/test_seam_camera.cpp)
target_include_directories(test_seam_camera PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME seam_camera COMMAND test_seam_camera)

# The 3D texture filters (third_party/texfilter): sizes, the RGB6A5 range, on / off transparency, the soft
# see-through fallback.
add_executable(test_texfilter ${NTR_ENGINE_DIR}/tests/test_texfilter.cpp)
target_link_libraries(test_texfilter PRIVATE ntr_texfilter)
add_test(NAME texfilter COMMAND test_texfilter)

# Link's multiplayer costumes: format-5 decoder, NSBTX reader, swap matcher, order before texfilter, settings.
add_executable(test_link_costume ${NTR_ENGINE_DIR}/tests/test_link_costume.cpp
                                 ${NTR_ENGINE_DIR}/frontend/src/link_costume.cpp
                                 ${NTR_ENGINE_DIR}/frontend/src/rom_art.cpp)
target_include_directories(test_link_costume PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
target_link_libraries(test_link_costume PRIVATE ntr_texfilter)
add_test(NAME link_costume COMMAND test_link_costume)

# The recompiler's hooks (engine/recompiler): hooks.txt's kinds, and the code an "after" hook makes (no game needed).
add_executable(test_recomp_hooks ${NTR_ENGINE_DIR}/tests/test_recomp_hooks.cpp)
target_link_libraries(test_recomp_hooks PRIVATE ntr_recomp)
add_test(NAME recomp_hooks COMMAND test_recomp_hooks)

add_executable(test_launcher_ux_pc ${NTR_ENGINE_DIR}/tests/test_launcher_ux_pc.cpp)
target_include_directories(test_launcher_ux_pc PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME launcher_ux_pc COMMAND test_launcher_ux_pc)
# The PC launcher's own-picture background (frontend/src/launcher_background.hpp, header only)
add_executable(test_launcher_background ${NTR_ENGINE_DIR}/tests/test_launcher_background.cpp)
target_include_directories(test_launcher_background PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
target_link_libraries(test_launcher_background PRIVATE SDL3::SDL3-static)
add_test(NAME launcher_background COMMAND test_launcher_background)
add_executable(test_continue_capture ${NTR_ENGINE_DIR}/tests/test_continue_capture.cpp)
target_include_directories(test_continue_capture PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME continue_capture COMMAND test_continue_capture)

add_executable(test_start_hold ${NTR_ENGINE_DIR}/tests/test_start_hold.cpp)
target_include_directories(test_start_hold PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME start_hold COMMAND test_start_hold)

add_executable(test_menu_chord ${NTR_ENGINE_DIR}/tests/test_menu_chord.cpp)
target_include_directories(test_menu_chord PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME menu_chord COMMAND test_menu_chord)

# A scene's "Skip" by Start, both games (frontend/src/scene_skip.hpp, header only).
add_executable(test_scene_skip ${NTR_ENGINE_DIR}/tests/test_scene_skip.cpp)
target_include_directories(test_scene_skip PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME scene_skip COMMAND test_scene_skip)

# Interpreter attribution census (engine/runtime/src/interp_census.{hpp,cpp}).
add_executable(test_interp_census ${NTR_ENGINE_DIR}/tests/test_interp_census.cpp ${NTR_ENGINE_DIR}/runtime/src/interp_census.cpp)
target_include_directories(test_interp_census PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME interp_census COMMAND test_interp_census)

add_executable(test_log_safety ${NTR_ENGINE_DIR}/tests/test_log_safety.cpp)
target_link_libraries(test_log_safety PRIVATE ntr_common)
add_test(NAME log_safety COMMAND test_log_safety)

add_executable(test_audio_gain ${NTR_ENGINE_DIR}/tests/test_audio_gain.cpp ${NTR_ENGINE_DIR}/runtime/src/sound_groups.cpp)
target_include_directories(test_audio_gain PRIVATE ${NTR_ENGINE_DIR}/runtime/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME audio_gain COMMAND test_audio_gain)
add_executable(test_settings_file ${NTR_ENGINE_DIR}/tests/test_settings_file.cpp)
target_include_directories(test_settings_file PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME settings_file COMMAND test_settings_file)

add_executable(test_screen_filter ${NTR_ENGINE_DIR}/tests/test_screen_filter.cpp ${NTR_ENGINE_DIR}/frontend/src/screen_filter.cpp)
target_include_directories(test_screen_filter PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME screen_filter COMMAND test_screen_filter)

add_executable(test_upscaler ${NTR_ENGINE_DIR}/tests/test_upscaler.cpp ${NTR_ENGINE_DIR}/frontend/src/upscaler.cpp)
target_include_directories(test_upscaler PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
target_compile_definitions(test_upscaler PRIVATE NTR_UPSCALER_NO_GL)
add_test(NAME upscaler COMMAND test_upscaler)

add_executable(test_realtime_light ${NTR_ENGINE_DIR}/tests/test_realtime_light.cpp ${NTR_ENGINE_DIR}/remaster/realtime_light.cpp)
target_include_directories(test_realtime_light PRIVATE ${NTR_ENGINE_DIR}/remaster)
add_test(NAME realtime_light COMMAND test_realtime_light)

add_executable(test_input_mode ${NTR_ENGINE_DIR}/tests/test_input_mode.cpp)
target_include_directories(test_input_mode PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME input_mode COMMAND test_input_mode)

add_executable(test_last_input ${NTR_ENGINE_DIR}/tests/test_last_input.cpp)
target_include_directories(test_last_input PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME last_input COMMAND test_last_input)
add_executable(test_vehicle_hints ${NTR_ENGINE_DIR}/tests/test_vehicle_hints.cpp)
target_include_directories(test_vehicle_hints PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME vehicle_hints COMMAND test_vehicle_hints)
add_executable(test_mouse_cursor ${NTR_ENGINE_DIR}/tests/test_mouse_cursor.cpp)
target_include_directories(test_mouse_cursor PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME mouse_cursor COMMAND test_mouse_cursor)

add_executable(test_boss_rush ${NTR_ENGINE_DIR}/tests/test_boss_rush.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_detectors.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_session.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_timer.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_hud.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_menu.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_entry.cpp)
target_include_directories(test_boss_rush PRIVATE ${NTR_ENGINE_DIR}/remaster/boss_rush)
add_test(NAME boss_rush COMMAND test_boss_rush)
set_tests_properties(boss_rush PROPERTIES WORKING_DIRECTORY "${NTR_REPO_DIR}")

add_executable(test_boss_rush_host ${NTR_ENGINE_DIR}/tests/test_boss_rush_host.cpp
               ${NTR_ENGINE_DIR}/frontend/src/boss_rush_host.cpp
               ${NTR_ENGINE_DIR}/frontend/src/save_sink.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_detectors.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_session.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_timer.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_hud.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_menu.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_entry.cpp)
target_include_directories(test_boss_rush_host PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/remaster/boss_rush)
add_test(NAME boss_rush_host COMMAND test_boss_rush_host)
set_tests_properties(boss_rush_host PROPERTIES WORKING_DIRECTORY "${NTR_REPO_DIR}")

# The launcher's Boss Rush page with no data folder beside the program, as released.
set(SUITE_PH_BOSSES_SRC ${CMAKE_CURRENT_BINARY_DIR}/ph_bosses_embedded.cpp)
add_custom_command(
  OUTPUT ${SUITE_PH_BOSSES_SRC}
  COMMAND ${CMAKE_COMMAND} -D INPUT=${NTR_REPO_DIR}/data/boss_rush/ph_bosses.json
          -D OUTPUT=${SUITE_PH_BOSSES_SRC} -P ${NTR_ENGINE_DIR}/cmake/EmbedBossManifest.cmake
  DEPENDS ${NTR_REPO_DIR}/data/boss_rush/ph_bosses.json ${NTR_ENGINE_DIR}/cmake/EmbedBossManifest.cmake
  VERBATIM)
add_executable(test_boss_rush_launcher ${NTR_ENGINE_DIR}/tests/test_boss_rush_launcher.cpp
               ${SUITE_PH_BOSSES_SRC}
               ${NTR_ENGINE_DIR}/frontend/src/boss_rush_launcher.cpp
               ${NTR_ENGINE_DIR}/frontend/src/boss_rush_host.cpp
               ${NTR_ENGINE_DIR}/frontend/src/save_sink.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_detectors.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_session.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_timer.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_hud.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_menu.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_rush_entry.cpp)
target_compile_definitions(test_boss_rush_launcher PRIVATE NTR_EMBEDDED_PH_BOSSES=1)
target_include_directories(test_boss_rush_launcher PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/remaster/boss_rush)
add_test(NAME boss_rush_launcher COMMAND test_boss_rush_launcher)
set_tests_properties(boss_rush_launcher PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

if(NTR_METAL)
  add_executable(test_metal_shaders
    ${NTR_ENGINE_DIR}/tests/test_metal_shaders.mm
    ${NTR_REPO_DIR}/backends/melonds/metal/MetalContext.mm)
  set_source_files_properties(
    ${NTR_ENGINE_DIR}/tests/test_metal_shaders.mm
    ${NTR_REPO_DIR}/backends/melonds/metal/MetalContext.mm
    PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_include_directories(test_metal_shaders PRIVATE
    ${NTR_REPO_DIR}/backends/melonds/metal
    ${NTR_ENGINE_DIR}/frontend/src
    ${NTR_ENGINE_DIR}/runtime/src)
  target_link_libraries(test_metal_shaders PRIVATE "-framework Metal" "-framework QuartzCore" "-framework Foundation")
  add_test(NAME metal_shaders COMMAND test_metal_shaders)
endif()
