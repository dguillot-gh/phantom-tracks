add_executable(test_game_registry ${NTR_ENGINE_DIR}/tests/test_game_registry.cpp)
target_link_libraries(test_game_registry PRIVATE ntr_common)
add_test(NAME game_registry COMMAND test_game_registry)

# The ARM9 takes VBlank after the ARM7 counts it (runtime/src/vblank_count.hpp, issue #204: the game's tick).
add_executable(test_vblank_count ${NTR_ENGINE_DIR}/tests/test_vblank_count.cpp)
target_include_directories(test_vblank_count PRIVATE ${NTR_ENGINE_DIR}/runtime/src)
add_test(NAME vblank_count COMMAND test_vblank_count)
