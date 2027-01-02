# The game's tests (this folder) and the engine's (engine/tests), built for this game.
add_executable(test_common test_common.cpp)
target_link_libraries(test_common PRIVATE ntr_common)
add_test(NAME common COMMAND test_common)

# Frame interpolation's stream matching and blending (no melonDS or game data needed).
add_executable(test_gx ${NTR_ENGINE_DIR}/tests/test_gx.cpp ${NTR_ENGINE_DIR}/runtime/src/gx_match.cpp)
target_include_directories(test_gx PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME gx COMMAND test_gx)

# What the DS sees of the host's buttons (taps, mashing) against a game that reads them every second frame.
add_executable(test_input ${NTR_ENGINE_DIR}/tests/test_input.cpp)
target_include_directories(test_input PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME input COMMAND test_input)

# The one-tap lid (runtime/src/lid_pulse.hpp): a pulse's length, repeated taps, the held lid alongside.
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

# Host fibers (runtime/src/fiber.cpp): locals, floats and call depth kept across switches; run on every CI host,
# macOS on Intel included (build-tools-macos.yml).
add_executable(test_fiber ${NTR_ENGINE_DIR}/tests/test_fiber.cpp ${NTR_ENGINE_DIR}/runtime/src/fiber.cpp)
target_include_directories(test_fiber PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME fiber COMMAND test_fiber)

# Mouse edge clamping (frontend/src/stylus.hpp) and player/stick touch arbitration (frontend/src/touch_turns.hpp).
add_executable(test_stylus ${NTR_ENGINE_DIR}/tests/test_stylus.cpp)
target_include_directories(test_stylus PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME stylus COMMAND test_stylus)

# A with the stick pushed (frontend/src/act_commit.hpp): when the tap comes, when the stick has Link back.
add_executable(test_act_commit ${NTR_ENGINE_DIR}/tests/test_act_commit.cpp)
target_include_directories(test_act_commit PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME act_commit COMMAND test_act_commit)

# The direction keys at the corner of a ledge (frontend/src/corner_hop.hpp): Link hops off it.
add_executable(test_corner_hop ${NTR_ENGINE_DIR}/tests/test_corner_hop.cpp)
target_include_directories(test_corner_hop PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME corner_hop COMMAND test_corner_hop)

add_executable(test_touch_turns ${NTR_ENGINE_DIR}/tests/test_touch_turns.cpp)
target_include_directories(test_touch_turns PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME touch_turns COMMAND test_touch_turns)

# The first sea chart, rubbed for a player without a stylus (frontend/src/ph_chart_rub.hpp).
add_executable(test_chart_rub test_chart_rub.cpp)
target_include_directories(test_chart_rub PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME chart_rub COMMAND test_chart_rub)

# Astrid's torch map, marked for a player without a stylus (frontend/src/ph_torch_map.hpp, map_tap_runner.hpp).
add_executable(test_torch_map test_torch_map.cpp)
target_include_directories(test_torch_map PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME torch_map COMMAND test_torch_map)

# The temple's crest door: the lid closed for the player when a sea chart is opened there (frontend/src/ph_crest.hpp).
add_executable(test_crest test_crest.cpp)
target_include_directories(test_crest PRIVATE ${NTR_GAME_DIR}/frontend/src)
add_test(NAME crest COMMAND test_crest)

# The DS clock setting in the game's own time (frontend/src/ph_clock.hpp).
add_executable(test_clock test_clock.cpp)
target_include_directories(test_clock PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME clock COMMAND test_clock)

# The temple's sand and time, from the map screen's sprites (ph_sand_timer.hpp).
add_executable(test_sand_timer test_sand_timer.cpp)
target_include_directories(test_sand_timer PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
target_compile_definitions(test_sand_timer PRIVATE NTR_HD_ART_TXT="${NTR_ENGINE_DIR}/frontend/res/hd_art_ph.txt")
add_test(NAME sand_timer COMMAND test_sand_timer)

# Its hourglass with running sand (ph_sand_glass.hpp).
add_executable(test_sand_glass test_sand_glass.cpp)
target_include_directories(test_sand_glass PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME sand_glass COMMAND test_sand_glass)

# The time a chosen temple floor starts with (frontend/src/ph_temple_time.hpp).
add_executable(test_temple_time test_temple_time.cpp)
target_include_directories(test_temple_time PRIVATE ${NTR_GAME_DIR}/frontend/src)
add_test(NAME temple_time COMMAND test_temple_time)

# The minimap on the temple's floors (frontend/src/ph_temple_map.hpp).
add_executable(test_temple_map test_temple_map.cpp)
target_include_directories(test_temple_map PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME temple_map COMMAND test_temple_map)

# Its date sums, days after today (engine/runtime/include/ntr/clock_date.hpp).
add_executable(test_clock_date ${NTR_ENGINE_DIR}/tests/test_clock_date.cpp)
target_include_directories(test_clock_date PRIVATE ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME clock_date COMMAND test_clock_date)

# A purchase the shopkeeper turned down: A taps the button that goes on (frontend/src/ph_shop.hpp).
add_executable(test_shop test_shop.cpp)
target_include_directories(test_shop PRIVATE ${NTR_GAME_DIR}/frontend/src)
add_test(NAME shop COMMAND test_shop)

add_executable(test_pause test_pause.cpp)
target_include_directories(test_pause PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME pause COMMAND test_pause)

# Local offline achievements evaluator & persistence (RetroAchievements set #14323).
if(TARGET SDL3::Headers)
add_executable(test_achievements test_achievements.cpp ${NTR_GAME_DIR}/frontend/src/achievements.cpp)
target_include_directories(test_achievements PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
target_link_libraries(test_achievements PRIVATE SDL3::Headers)
add_test(NAME achievements COMMAND test_achievements)
endif()

# The pad editor's button map: defaults, presets, rebinding with swaps, the settings file (no SDL needed).
add_executable(test_button_map ${NTR_ENGINE_DIR}/tests/test_button_map.cpp ${NTR_ENGINE_DIR}/frontend/src/button_map.cpp)
target_include_directories(test_button_map PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME button_map COMMAND test_button_map)

# The PC minimap's place and mouse (frontend/src/minimap.hpp, header only): placement, clamp, settings text, drag/resize.
add_executable(test_minimap ${NTR_ENGINE_DIR}/tests/test_minimap.cpp)
target_include_directories(test_minimap PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME minimap COMMAND test_minimap)

# The maps' finer pixels (runtime/include/ntr/fine_pixels.hpp, header only): the rule keeps to the picture's own colours.
add_executable(test_fine_pixels ${NTR_ENGINE_DIR}/tests/test_fine_pixels.cpp)
target_include_directories(test_fine_pixels PRIVATE ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME fine_pixels COMMAND test_fine_pixels)
# The Single screen layout (frontend/src/single_screen.hpp, header only): scenes, where each screen goes, touch.
add_executable(test_single_screen ${NTR_ENGINE_DIR}/tests/test_single_screen.cpp)
target_include_directories(test_single_screen PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME single_screen COMMAND test_single_screen)
add_executable(test_hd_layout ${NTR_ENGINE_DIR}/tests/test_hd_layout.cpp)
target_include_directories(test_hd_layout PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME hd_layout COMMAND test_hd_layout)

# HD letters behind the game's sprites (frontend/src/hd_cover.hpp, header only): a list's rows past its edge.
add_executable(test_hd_cover ${NTR_ENGINE_DIR}/tests/test_hd_cover.cpp)
target_include_directories(test_hd_cover PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME hd_cover COMMAND test_hd_cover)

# The fast cores the game thread keeps to on a phone (frontend/src/fast_cores.hpp).
add_executable(test_fast_cores ${NTR_ENGINE_DIR}/tests/test_fast_cores.cpp)
target_include_directories(test_fast_cores PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME fast_cores COMMAND test_fast_cores)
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
add_executable(test_wide_bar ${NTR_ENGINE_DIR}/tests/test_wide_bar.cpp)
target_include_directories(test_wide_bar PRIVATE ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME wide_bar COMMAND test_wide_bar)
add_executable(test_seam_camera ${NTR_ENGINE_DIR}/tests/test_seam_camera.cpp)
target_include_directories(test_seam_camera PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME seam_camera COMMAND test_seam_camera)

# The game's text rewritten to name the player's controls (frontend/src/bmg_text.hpp): rules, page CRCs, BMG files.
add_executable(test_bmg_text ${NTR_ENGINE_DIR}/tests/test_bmg_text.cpp ${NTR_ENGINE_DIR}/frontend/src/bmg_text.cpp)
target_include_directories(test_bmg_text PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME bmg_text COMMAND test_bmg_text)

# The buttons and keys as icons (frontend/src/button_icons.hpp): each control's icon, the icon font, the label's text.
include(${NTR_ENGINE_DIR}/cmake/ButtonIcons.cmake)
ntr_button_icons(ICONS_TEST_SRC)
add_executable(test_button_icons ${NTR_ENGINE_DIR}/tests/test_button_icons.cpp
               ${NTR_ENGINE_DIR}/frontend/src/button_map.cpp ${ICONS_TEST_SRC})
target_include_directories(test_button_icons PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include
                           ${NTR_ENGINE_DIR}/third_party/stb)
add_test(NAME button_icons COMMAND test_button_icons)

# The action prompt's box (frontend/src/action_prompt.hpp): the game's speech bubble made as wide as the label.
add_executable(test_action_prompt ${NTR_ENGINE_DIR}/tests/test_action_prompt.cpp
               ${NTR_ENGINE_DIR}/frontend/src/button_map.cpp ${ICONS_TEST_SRC})
target_include_directories(test_action_prompt PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include
                           ${NTR_ENGINE_DIR}/third_party/stb)
add_test(NAME action_prompt COMMAND test_action_prompt)

add_executable(test_notice ${NTR_ENGINE_DIR}/tests/test_notice.cpp
               ${NTR_ENGINE_DIR}/frontend/src/button_map.cpp ${ICONS_TEST_SRC})
target_include_directories(test_notice PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include
                           ${NTR_ENGINE_DIR}/third_party/stb)
add_test(NAME notice COMMAND test_notice)

# Button actions: what the game still sees of the buttons, and the pointer on the game's screens (no game needed).
add_executable(test_actions test_actions.cpp ${NTR_GAME_DIR}/frontend/src/ph_actions.cpp)
target_include_directories(test_actions PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME actions COMMAND test_actions)
# The controller's pointer (frontend/src/pointer.hpp): on demand with the right stick, its speed (no game needed).
add_executable(test_pointer ${NTR_ENGINE_DIR}/tests/test_pointer.cpp)
target_include_directories(test_pointer PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME pointer COMMAND test_pointer)

# The dialogue choice selector (frontend/src/choice_select.hpp): the answers among the text boxes, Up / Down, A's tap.
add_executable(test_choice_select ${NTR_ENGINE_DIR}/tests/test_choice_select.cpp)
target_include_directories(test_choice_select PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME choice_select COMMAND test_choice_select)
# Start on a scene's "Skip" (frontend/src/scene_skip.hpp, header only).
add_executable(test_scene_skip ${NTR_ENGINE_DIR}/tests/test_scene_skip.cpp)
target_include_directories(test_scene_skip PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME scene_skip COMMAND test_scene_skip)
# Going through a door: the pointer stays away (frontend/src/scene_change.hpp, header only).
add_executable(test_scene_change ${NTR_ENGINE_DIR}/tests/test_scene_change.cpp)
target_include_directories(test_scene_change PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME scene_change COMMAND test_scene_change)
add_executable(test_shop_select ${NTR_ENGINE_DIR}/tests/test_shop_select.cpp)
target_include_directories(test_shop_select PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME shop_select COMMAND test_shop_select)

# The touch menus' selector (frontend/src/menu_select.hpp): OAM boxes, panels by their pieces, the input contract.
add_executable(test_autosave ${NTR_ENGINE_DIR}/tests/test_autosave.cpp)
target_include_directories(test_autosave PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME autosave COMMAND test_autosave)

add_executable(test_vsync ${NTR_ENGINE_DIR}/tests/test_vsync.cpp)
target_include_directories(test_vsync PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME vsync COMMAND test_vsync)
add_executable(test_panel_clock ${NTR_ENGINE_DIR}/tests/test_panel_clock.cpp)
target_include_directories(test_panel_clock PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME panel_clock COMMAND test_panel_clock)

add_executable(test_menu_select ${NTR_ENGINE_DIR}/tests/test_menu_select.cpp)
target_include_directories(test_menu_select PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME menu_select COMMAND test_menu_select)

# A click or a finger with the in-game menu open over the Adventure menu (frontend/src/overlay_tap.hpp): the menu's.
add_executable(test_overlay_tap ${NTR_ENGINE_DIR}/tests/test_overlay_tap.cpp)
target_include_directories(test_overlay_tap PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME overlay_tap COMMAND test_overlay_tap)

# Phantom Hourglass's menu bars (frontend/src/ph_menus.hpp) against the measured sprites of each bar and other screens.
add_executable(test_menus test_menus.cpp)
target_include_directories(test_menus PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME menus COMMAND test_menus)

# The developer menu both games share (frontend/src/dev_menu.cpp): its rows, the test state library, the debug
# overlay's layout at every window shape (no SDL needed).
add_executable(test_dev_menu ${NTR_ENGINE_DIR}/tests/test_dev_menu.cpp ${NTR_ENGINE_DIR}/frontend/src/dev_menu.cpp)
target_include_directories(test_dev_menu PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME dev_menu COMMAND test_dev_menu)

# The PC menu both games share (frontend/src/menu.hpp, menu_model.hpp): its rows against tests/menu_manifest.txt,
# every row of the menu before its tabs, the choices, and the keys, gamepad buttons and mouse (no window needed).
if(TARGET SDL3::Headers)
include(${NTR_ENGINE_DIR}/cmake/ButtonIcons.cmake)
ntr_button_icons(MENU_ICONS_SRC)
add_executable(test_menu ${NTR_ENGINE_DIR}/tests/test_menu.cpp ${NTR_ENGINE_DIR}/frontend/src/menu.cpp
               ${NTR_ENGINE_DIR}/frontend/src/menu_model.cpp ${NTR_ENGINE_DIR}/frontend/src/screen_filter.cpp ${NTR_ENGINE_DIR}/frontend/src/upscaler.cpp
               ${NTR_ENGINE_DIR}/frontend/src/ui_text.cpp
               ${NTR_ENGINE_DIR}/frontend/src/dev_menu.cpp ${NTR_ENGINE_DIR}/frontend/src/button_map.cpp ${MENU_ICONS_SRC})
target_include_directories(test_menu PRIVATE ${NTR_ENGINE_DIR}/frontend/src ${NTR_ENGINE_DIR}/runtime/include
                           ${NTR_ENGINE_DIR}/third_party/stb)
target_compile_definitions(test_menu PRIVATE NTR_UPSCALER_NO_GL "MENU_MANIFEST=\"${NTR_ENGINE_DIR}/tests/menu_manifest.txt\""
                           "MENU_TEST_FONT=\"${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf\"")
target_link_libraries(test_menu PRIVATE SDL3::Headers)
add_test(NAME menu COMMAND test_menu)
endif()

# Where the game's saves are written (frontend/src/save_sink.cpp): the player's file or the dev sandbox's; the
# sandbox never writes the player's file (no SDL needed).
add_executable(test_save_sink ${NTR_ENGINE_DIR}/tests/test_save_sink.cpp ${NTR_ENGINE_DIR}/frontend/src/save_sink.cpp)
target_include_directories(test_save_sink PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME save_sink COMMAND test_save_sink)

# The dev sandbox's save (frontend/src/dev_save.cpp): unpacking what tools/embed_dev_save.py packs (no SDL needed).
add_executable(test_dev_save ${NTR_ENGINE_DIR}/tests/test_dev_save.cpp ${NTR_ENGINE_DIR}/frontend/src/dev_save.cpp)
target_include_directories(test_dev_save PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME dev_save COMMAND test_dev_save)
# The dev sandbox's save pack (frontend/src/save_pack.cpp): inflate, the zip reader, the readme and the import.
add_executable(test_save_pack ${NTR_ENGINE_DIR}/tests/test_save_pack.cpp ${NTR_ENGINE_DIR}/frontend/src/save_pack.cpp ${NTR_ENGINE_DIR}/frontend/src/dev_save.cpp)
target_include_directories(test_save_pack PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME save_pack COMMAND test_save_pack)

# Developer save states (frontend/src/dev_states.cpp): file names, descriptions, the list, the quick saves kept.
add_executable(test_dev_states ${NTR_ENGINE_DIR}/tests/test_dev_states.cpp ${NTR_ENGINE_DIR}/frontend/src/dev_states.cpp)
target_include_directories(test_dev_states PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME dev_states COMMAND test_dev_states)

# The CPU model in bug reports and the log (frontend/src/cpu_info.cpp): /proc/cpuinfo parsing, name tidying.
add_executable(test_cpu_info ${NTR_ENGINE_DIR}/tests/test_cpu_info.cpp ${NTR_ENGINE_DIR}/frontend/src/cpu_info.cpp)
target_include_directories(test_cpu_info PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
if(WIN32)
  target_link_libraries(test_cpu_info PRIVATE advapi32)
endif()
add_test(NAME cpu_info COMMAND test_cpu_info)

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
# Faster text (frontend/src/text_speed.hpp).
add_executable(test_text_speed ${NTR_ENGINE_DIR}/tests/test_text_speed.cpp)
target_include_directories(test_text_speed PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME text_speed COMMAND test_text_speed)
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
add_executable(test_ph_targets ${NTR_GAME_DIR}/frontend/tests/test_ph_targets.cpp ${NTR_GAME_DIR}/frontend/src/ph_targets.cpp ${NTR_ENGINE_DIR}/frontend/src/item_targets.cpp)
target_include_directories(test_ph_targets PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME ph_targets COMMAND test_ph_targets)
# The ship's controls (frontend/src/ph_boat.cpp): the lever read back and flipped, the jump, the cannon, the view.
add_executable(test_boat test_boat.cpp ${NTR_GAME_DIR}/frontend/src/ph_boat.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp
                         ${NTR_ENGINE_DIR}/frontend/src/vehicle_input.cpp ${NTR_ENGINE_DIR}/frontend/src/cannon_aim.cpp
                         ${NTR_ENGINE_DIR}/frontend/src/item_aim.cpp ${NTR_ENGINE_DIR}/frontend/src/stroke.cpp)
target_include_directories(test_boat PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME boat COMMAND test_boat)

# Fishing with a stick or the keys (frontend/src/ph_minigames.hpp).
add_executable(test_minigames test_minigames.cpp ${NTR_GAME_DIR}/frontend/src/ph_minigames.cpp
               ${NTR_ENGINE_DIR}/frontend/src/stroke.cpp ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp
               ${NTR_ENGINE_DIR}/frontend/src/fast_travel.cpp)
target_include_directories(test_minigames PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME minigames COMMAND test_minigames)

# Free sailing (frontend/src/ph_sailing.hpp) and the sea chart's autopilot (ph_sea_chart.hpp).
add_executable(test_sailing test_sailing.cpp ${NTR_GAME_DIR}/frontend/src/ph_sailing.cpp
                            ${NTR_GAME_DIR}/frontend/src/ph_sea_chart.cpp)
target_include_directories(test_sailing PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME sailing COMMAND test_sailing)

# The adventure menu (frontend/src/ph_adventure.hpp, ph_adventure_art.hpp): its memory reads, the item put in hand, the
# tabs, cursor and taps, and the game's font and backgrounds (rom_art.hpp). PH_TEST_ROM: also the ROM's pieces.
add_executable(test_adventure test_adventure.cpp ${NTR_GAME_DIR}/frontend/src/ph_adventure.cpp
                              ${NTR_GAME_DIR}/frontend/src/ph_sea_chart.cpp
                              ${NTR_ENGINE_DIR}/frontend/src/fast_travel.cpp
                              ${NTR_GAME_DIR}/frontend/src/ph_adventure_art.cpp
                              ${NTR_ENGINE_DIR}/frontend/src/rom_art.cpp)
target_include_directories(test_adventure PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src
                                                  ${NTR_ENGINE_DIR}/runtime/include)
target_link_libraries(test_adventure PRIVATE ntr_texfilter)
add_test(NAME adventure COMMAND test_adventure)

# Fast travel by the Cyclone Slate (frontend/src/ph_fast_travel.hpp).
add_executable(test_ph_fast_travel test_ph_fast_travel.cpp ${NTR_GAME_DIR}/frontend/src/ph_fast_travel.cpp
                                   ${NTR_GAME_DIR}/frontend/src/ph_adventure.cpp ${NTR_ENGINE_DIR}/frontend/src/fast_travel.cpp
                                   ${NTR_ENGINE_DIR}/frontend/src/touch_seq.cpp)
target_include_directories(test_ph_fast_travel PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src
                                                       ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME ph_fast_travel COMMAND test_ph_fast_travel)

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

# Faster sailing, the hurt rumble and the map closed in a conversation (frontend/src/ph_assist.hpp): a made-up memory.
add_executable(test_assist test_assist.cpp)
target_include_directories(test_assist PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME assist COMMAND test_assist)
add_executable(test_chu_drive test_chu_drive.cpp)
target_include_directories(test_chu_drive PRIVATE ${NTR_GAME_DIR}/frontend/src)
add_test(NAME chu_drive COMMAND test_chu_drive)

# The free camera (frontend/src/ph_freecam.hpp): the camera found, the orbit round the look-at point, the easing.
add_executable(test_freecam test_freecam.cpp)
target_include_directories(test_freecam PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME freecam COMMAND test_freecam)

# The action prompt and map objects (frontend/src/ph_prompt.hpp, ph_mapobj.hpp): made-up map files and memory.
add_executable(test_prompt test_prompt.cpp ${NTR_GAME_DIR}/frontend/src/ph_prompt.cpp ${NTR_GAME_DIR}/frontend/src/ph_targets.cpp ${NTR_ENGINE_DIR}/frontend/src/item_targets.cpp ${NTR_GAME_DIR}/frontend/src/ph_mapobj.cpp)
target_include_directories(test_prompt PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME prompt COMMAND test_prompt)

# Lock-on (frontend/src/ph_lock.hpp): which enemy, and when it is let go, on a made-up memory.
add_executable(test_lock test_lock.cpp ${NTR_GAME_DIR}/frontend/src/ph_lock.cpp ${NTR_GAME_DIR}/frontend/src/ph_prompt.cpp ${NTR_GAME_DIR}/frontend/src/ph_targets.cpp ${NTR_ENGINE_DIR}/frontend/src/item_targets.cpp
               ${NTR_GAME_DIR}/frontend/src/ph_mapobj.cpp)
target_include_directories(test_lock PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME lock COMMAND test_lock)

# A's tap on what the prompt names (frontend/src/ph_pad_hooks.cpp, ph_pad_interact), on a made-up memory.
add_executable(test_pad_interact test_pad_interact.cpp ${NTR_GAME_DIR}/frontend/src/ph_pad_hooks.cpp ${NTR_GAME_DIR}/frontend/src/ph_chu_drive.cpp
               ${NTR_GAME_DIR}/frontend/src/ph_prompt.cpp ${NTR_GAME_DIR}/frontend/src/ph_targets.cpp ${NTR_ENGINE_DIR}/frontend/src/item_targets.cpp ${NTR_GAME_DIR}/frontend/src/ph_mapobj.cpp)
target_include_directories(test_pad_interact PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src
                           ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME pad_interact COMMAND test_pad_interact)

# The companion controls: the controller (engine/remaster) against a made-up game, and Gongoron's side of it
# (backends/melonds/src/gongoron_ph.cpp) on a made-up memory (no game needed).
add_executable(test_companion_control ${NTR_ENGINE_DIR}/tests/test_companion_control.cpp ${NTR_ENGINE_DIR}/remaster/src/companion_control.cpp)
target_include_directories(test_companion_control PRIVATE ${NTR_ENGINE_DIR}/remaster/src)
add_test(NAME companion_control COMMAND test_companion_control)
add_executable(test_gongoron test_gongoron.cpp ${NTR_ENGINE_DIR}/../backends/melonds/src/gongoron_ph.cpp
               ${NTR_ENGINE_DIR}/remaster/src/companion_control.cpp)
target_include_directories(test_gongoron PRIVATE ${NTR_ENGINE_DIR}/../backends/melonds/src ${NTR_ENGINE_DIR}/remaster/src)
add_test(NAME gongoron COMMAND test_gongoron)

# The RUB! prompt of a sword clash (frontend/src/ph_rub.hpp): the buttons' rub, through the game's own count.
add_executable(test_rub test_rub.cpp)
target_include_directories(test_rub PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME rub COMMAND test_rub)

# The Phantom Sphere's hourglass drawn by itself (frontend/src/ph_sphere.hpp), on a made-up game.
add_executable(test_sphere test_sphere.cpp)
target_include_directories(test_sphere PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME sphere COMMAND test_sphere)

# Layout::Auto (auto_settle.hpp, cameras.hpp, layout.hpp).
add_executable(test_auto_layout ${NTR_ENGINE_DIR}/tests/test_auto_layout.cpp)
target_include_directories(test_auto_layout PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME auto_layout COMMAND test_auto_layout)

# The recompiled ARM7's core around code that was not recompiled, and its hand-over to melonDS (runtime/src/arm7core.cpp).
# Only with melonDS and the runtime: the tooling checks (preset tools-check) build the tests without them.
if(TARGET ntr_runtime AND TARGET melonds_core)
  add_executable(test_arm7core ${NTR_ENGINE_DIR}/tests/test_arm7core.cpp)
  target_include_directories(test_arm7core PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
  target_link_libraries(test_arm7core PRIVATE ntr_runtime ntr_common)
  if(NOT MSVC)
    target_link_libraries(test_arm7core PRIVATE "$<LINK_GROUP:RESCAN,ntr_runtime,melonds_core>")
  endif()
  if(WIN32)
    target_link_libraries(test_arm7core PRIVATE opengl32 user32 advapi32 shell32 ws2_32 iphlpapi)
  endif()
  add_test(NAME arm7core COMMAND test_arm7core)
endif()

add_executable(test_log_safety ${NTR_ENGINE_DIR}/tests/test_log_safety.cpp)
target_link_libraries(test_log_safety PRIVATE ntr_common)
add_test(NAME log_safety COMMAND test_log_safety)

add_executable(test_audio_gain ${NTR_ENGINE_DIR}/tests/test_audio_gain.cpp ${NTR_ENGINE_DIR}/runtime/src/sound_groups.cpp)
target_include_directories(test_audio_gain PRIVATE ${NTR_ENGINE_DIR}/runtime/src ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME audio_gain COMMAND test_audio_gain)
add_executable(test_settings_file ${NTR_ENGINE_DIR}/tests/test_settings_file.cpp)
target_include_directories(test_settings_file PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
add_test(NAME settings_file COMMAND test_settings_file)

# Enhanced audio: the mixer on its own, and its channels against melonDS's sound chip, sample by sample.
add_executable(test_audio_remaster ${NTR_ENGINE_DIR}/tests/test_audio_remaster.cpp)
target_link_libraries(test_audio_remaster PRIVATE pt_remaster_audio)
add_test(NAME audio_remaster COMMAND test_audio_remaster)
# The player's own music: the songs of a made-up ROM, a pack of files for them, playing them, and the sound driver's memory.
add_executable(test_own_music ${NTR_ENGINE_DIR}/tests/test_own_music.cpp)
target_include_directories(test_own_music PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
target_link_libraries(test_own_music PRIVATE pt_remaster_audio)
add_test(NAME own_music COMMAND test_own_music)
add_executable(test_enhanced_music_contract ${NTR_ENGINE_DIR}/tests/test_enhanced_music_contract.cpp)
target_include_directories(test_enhanced_music_contract PRIVATE ${NTR_ENGINE_DIR}/runtime/src ${NTR_ENGINE_DIR}/remaster/audio)
target_link_libraries(test_enhanced_music_contract PRIVATE pt_remaster_audio)
add_test(NAME enhanced_music_contract COMMAND test_enhanced_music_contract)
if(TARGET ntr_runtime AND TARGET melonds_core)
  add_executable(test_audio_spu ${NTR_ENGINE_DIR}/tests/test_audio_spu.cpp)
  target_include_directories(test_audio_spu PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
  target_link_libraries(test_audio_spu PRIVATE ntr_runtime ntr_common)
  if(NOT MSVC)
    target_link_libraries(test_audio_spu PRIVATE "$<LINK_GROUP:RESCAN,ntr_runtime,melonds_core>")
  endif()
  if(WIN32)
    target_link_libraries(test_audio_spu PRIVATE opengl32 user32 advapi32 shell32 ws2_32 iphlpapi)
  endif()
  add_test(NAME audio_spu COMMAND test_audio_spu)
endif()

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
if(TARGET SDL3::Headers)
  add_executable(test_hitch_guard ${NTR_ENGINE_DIR}/tests/test_hitch_guard.cpp ${NTR_ENGINE_DIR}/frontend/src/read_ahead.cpp)
  target_include_directories(test_hitch_guard PRIVATE ${NTR_ENGINE_DIR}/frontend/src)
  target_link_libraries(test_hitch_guard PRIVATE SDL3::Headers)
  add_test(NAME hitch_guard COMMAND test_hitch_guard)
endif()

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

add_executable(test_ph_boss_rush test_ph_boss_rush.cpp
               ${NTR_GAME_DIR}/frontend/src/ph_boss_rush.cpp
               ${NTR_GAME_DIR}/frontend/src/ph_warp.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_manifest.cpp
               ${NTR_ENGINE_DIR}/remaster/boss_rush/boss_loadout_injector.cpp)
target_include_directories(test_ph_boss_rush PRIVATE ${NTR_GAME_DIR}/frontend/src ${NTR_ENGINE_DIR}/remaster/boss_rush ${NTR_ENGINE_DIR}/runtime/include)
add_test(NAME ph_boss_rush COMMAND test_ph_boss_rush)
set_tests_properties(ph_boss_rush PROPERTIES WORKING_DIRECTORY "${NTR_REPO_DIR}")
