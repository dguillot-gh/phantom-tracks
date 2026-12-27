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
  target_include_directories(test_game_compile PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/third_party/tinycc
    ${NTR_ENGINE_DIR}/third_party/tinycc/config/linux)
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

# The recompiler's hooks (engine/recompiler): hooks.txt's kinds, and the code an "after" hook makes (no game needed).
add_executable(test_recomp_hooks ${NTR_ENGINE_DIR}/tests/test_recomp_hooks.cpp)
target_link_libraries(test_recomp_hooks PRIVATE ntr_recomp)
add_test(NAME recomp_hooks COMMAND test_recomp_hooks)

add_executable(test_launcher_ux_pc ${NTR_ENGINE_DIR}/tests/test_launcher_ux_pc.cpp)
target_include_directories(test_launcher_ux_pc PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME launcher_ux_pc COMMAND test_launcher_ux_pc)
add_executable(test_continue_capture ${NTR_ENGINE_DIR}/tests/test_continue_capture.cpp)
target_include_directories(test_continue_capture PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME continue_capture COMMAND test_continue_capture)

add_executable(test_start_hold ${NTR_ENGINE_DIR}/tests/test_start_hold.cpp)
target_include_directories(test_start_hold PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME start_hold COMMAND test_start_hold)

add_executable(test_menu_chord ${NTR_ENGINE_DIR}/tests/test_menu_chord.cpp)
target_include_directories(test_menu_chord PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME menu_chord COMMAND test_menu_chord)

# Interpreter attribution census (engine/runtime/src/interp_census.{hpp,cpp}).
add_executable(test_interp_census ${NTR_ENGINE_DIR}/tests/test_interp_census.cpp ${NTR_ENGINE_DIR}/runtime/src/interp_census.cpp)
target_include_directories(test_interp_census PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME interp_census COMMAND test_interp_census)

add_executable(test_log_safety ${NTR_ENGINE_DIR}/tests/test_log_safety.cpp)
target_link_libraries(test_log_safety PRIVATE ntr_common)
add_test(NAME log_safety COMMAND test_log_safety)

add_executable(test_audio_gain ${NTR_ENGINE_DIR}/tests/test_audio_gain.cpp)
target_include_directories(test_audio_gain PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME audio_gain COMMAND test_audio_gain)

add_executable(test_screen_filter ${NTR_ENGINE_DIR}/tests/test_screen_filter.cpp ${NTR_ENGINE_DIR}/frontend/src/screen_filter.cpp)
target_include_directories(test_screen_filter PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME screen_filter COMMAND test_screen_filter)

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

# Phase 0 remaster foundation (engine/remaster): null backends, CapturedScene reuse, RomBakePipeline versioning.
# Zero melonDS dependency.
add_executable(test_remaster_phase0 ${NTR_ENGINE_DIR}/tests/test_remaster_phase0.cpp)
target_link_libraries(test_remaster_phase0 PRIVATE ntr_remaster)
add_test(NAME remaster_phase0 COMMAND test_remaster_phase0)

# Phase 1 remaster stack: 3-stage Painted (Kuwahara) upscaler, multi-threaded bake, Camera Suite.
# Zero melonDS dependency.
add_executable(test_remaster_phase1 ${NTR_ENGINE_DIR}/tests/test_remaster_phase1.cpp)
target_include_directories(test_remaster_phase1 PRIVATE ${NTR_REPO_DIR}/games/ph/frontend/src ${NTR_REPO_DIR}/games/st/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
target_link_libraries(test_remaster_phase1 PRIVATE ntr_remaster)
add_test(NAME remaster_phase1 COMMAND test_remaster_phase1)

# Phase 2 remaster stack: GL 3.3 / GLES 3.2 shader audit, Shadows, Rim, Half-Res AO, 3D Post-FX.
add_executable(test_remaster_phase2 ${NTR_ENGINE_DIR}/tests/test_remaster_phase2.cpp)
target_link_libraries(test_remaster_phase2 PRIVATE ntr_remaster)
add_test(NAME remaster_phase2 COMMAND test_remaster_phase2)

# Phase 3 remaster stack: CPU mesh subdivision & billboard-to-3D replacement meshes.
add_executable(test_remaster_phase3 ${NTR_ENGINE_DIR}/tests/test_remaster_phase3.cpp)
target_link_libraries(test_remaster_phase3 PRIVATE ntr_remaster)
add_test(NAME remaster_phase3 COMMAND test_remaster_phase3)

# Phase 4 remaster stack: Single-Screen Remastered HUD, safe BG/OAM culling, Icon Baker, Flex Font.
add_executable(test_remaster_phase4 ${NTR_ENGINE_DIR}/tests/test_remaster_phase4.cpp
               ${NTR_REPO_DIR}/games/ph/ph_hud_adapter.cpp
               ${NTR_REPO_DIR}/games/st/st_hud_adapter.cpp)
target_include_directories(test_remaster_phase4 PRIVATE ${NTR_REPO_DIR}/games/ph ${NTR_REPO_DIR}/games/st)
target_link_libraries(test_remaster_phase4 PRIVATE ntr_remaster)
add_test(NAME remaster_phase4 COMMAND test_remaster_phase4)

# Phase 5 remaster stack: 60 FPS gx_match matrix interpolation, motion vectors, replay clips.
add_executable(test_remaster_phase5 ${NTR_ENGINE_DIR}/tests/test_remaster_phase5.cpp)
target_link_libraries(test_remaster_phase5 PRIVATE ntr_remaster)
add_test(NAME remaster_phase5 COMMAND test_remaster_phase5)

# The melonDS adapters' logic that needs no melonDS (backends/melonds): the scene capture, the HUD cull rule.
add_executable(test_remaster_backend ${NTR_ENGINE_DIR}/tests/test_remaster_backend.cpp
               ${NTR_REPO_DIR}/backends/melonds/melonds_scene_capture.cpp
               ${NTR_REPO_DIR}/backends/melonds/melonds_2d_cull.cpp ${NTR_ENGINE_DIR}/runtime/src/gx_match.cpp)
target_include_directories(test_remaster_backend PRIVATE ${NTR_REPO_DIR}/backends/melonds ${NTR_ENGINE_DIR}/runtime/src)
target_link_libraries(test_remaster_backend PRIVATE ntr_remaster)
add_test(NAME remaster_backend COMMAND test_remaster_backend)
