# ntr runtime: services for recompiled ARM9 code on top of the melonDS core.
add_library(ntr_runtime STATIC
  src/runtime.cpp
  src/arm7core.cpp
  src/interp_census.cpp
  src/swi.cpp
  src/nitro.cpp
  src/fiber.cpp
  src/gl_between.cpp
  src/gl_cinema.cpp
  src/gl_lighting.cpp
  ../remaster/color_grade.cpp
  ../remaster/look_files.cpp
  ../remaster/picture_style.cpp
  ../remaster/gl_color_grade.cpp
  ../remaster/day_clock.cpp
  ../remaster/day_cycle.cpp
  ../remaster/realtime_light.cpp
  ../remaster/studio_shader_validator.cpp
  ../remaster/studio_look_packs.cpp
  ../remaster/gl_studio_shader.cpp
  src/gx_match.cpp
  src/gx_ahead.cpp
  src/gx_stream.cpp
  src/layer_jobs.cpp
  src/melon_platform.cpp
  src/savestate.cpp
  src/sched.cpp
  src/sched_owner.cpp
  src/sched_shadow.cpp
  src/sound_groups.cpp
  src/spi.cpp
  src/spi_shadow.cpp)
target_include_directories(ntr_runtime PUBLIC include PRIVATE src ../remaster)
target_link_libraries(ntr_runtime PUBLIC melonds_core ntr_common)
