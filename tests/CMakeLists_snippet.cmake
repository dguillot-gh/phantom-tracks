# Paste into your CMakeLists.txt (adjust target names to match engine/remaster and tests)

# --- Part A sources (engine/remaster) ---
# engine/remaster/color_grade.cpp
# engine/remaster/look_files.cpp
# engine/remaster/picture_style.cpp
# engine/remaster/gl_color_grade.cpp

# --- Part B sources (engine/remaster) ---
# engine/remaster/day_clock.cpp
# engine/remaster/day_cycle.cpp

# --- Unit Tests (CTest) ---
add_executable(test_color_grade
    tests/test_color_grade.cpp
    engine/remaster/color_grade.cpp
    engine/remaster/gl_color_grade.cpp
)
target_compile_definitions(test_color_grade PRIVATE PHANTOM_TRACKS_NO_GL_HEADERS=1)
target_include_directories(test_color_grade PRIVATE engine/remaster)
add_test(NAME ColorGradeTest COMMAND test_color_grade)

add_executable(test_look_files
    tests/test_look_files.cpp
    engine/remaster/color_grade.cpp
    engine/remaster/look_files.cpp
)
target_include_directories(test_look_files PRIVATE engine/remaster)
add_test(NAME LookFilesTest COMMAND test_look_files)

add_executable(test_picture_style
    tests/test_picture_style.cpp
    engine/remaster/color_grade.cpp
    engine/remaster/picture_style.cpp
)
target_include_directories(test_picture_style PRIVATE engine/remaster)
add_test(NAME PictureStyleTest COMMAND test_picture_style)

add_executable(test_day_cycle
    tests/test_day_cycle.cpp
    engine/remaster/color_grade.cpp
    engine/remaster/day_cycle.cpp
)
target_include_directories(test_day_cycle PRIVATE engine/remaster)
add_test(NAME DayCycleTest COMMAND test_day_cycle)

add_executable(test_day_clock_and_blenders
    tests/test_day_clock_and_blenders.cpp
    engine/remaster/color_grade.cpp
    engine/remaster/day_clock.cpp
    engine/remaster/day_cycle.cpp
)
target_include_directories(test_day_clock_and_blenders PRIVATE engine/remaster)
add_test(NAME DayClockAndBlendersTest COMMAND test_day_clock_and_blenders)
