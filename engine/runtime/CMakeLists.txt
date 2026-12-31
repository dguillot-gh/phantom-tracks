# ntr runtime: services for recompiled ARM9 code on top of the melonDS core.
add_library(ntr_runtime STATIC
  src/runtime.cpp
  src/arm7core.cpp
  src/interp_census.cpp
  src/swi.cpp
  src/nitro.cpp
  src/remaster_tap.cpp
  src/music_swap.cpp
  src/fiber.cpp
  ../remaster/realtime_light.cpp
  src/gx_match.cpp
  src/gx_ahead.cpp
  src/gx_stream.cpp
  src/melon_platform.cpp
  src/savestate.cpp
  src/sched.cpp
  src/sched_owner.cpp
  src/sched_shadow.cpp
  src/sound_groups.cpp
  src/spi.cpp
  src/spi_shadow.cpp)
if(NTR_METAL)
  set(NTR_RUNTIME_MTL_SRCS
    src/mtl_between.mm
    src/mtl_cinema.mm
    src/mtl_lighting.mm
    src/mtl_layer_jobs.mm)
  target_sources(ntr_runtime PRIVATE ${NTR_RUNTIME_MTL_SRCS})
  set_source_files_properties(${NTR_RUNTIME_MTL_SRCS} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(ntr_runtime PUBLIC "-framework Metal" "-framework QuartzCore")
else()
  target_sources(ntr_runtime PRIVATE
    src/gl_between.cpp
    src/gl_cinema.cpp
    src/gl_lighting.cpp
    src/layer_jobs.cpp)
endif()
target_include_directories(ntr_runtime PUBLIC include PRIVATE src ../remaster)
target_link_libraries(ntr_runtime PUBLIC melonds_core ntr_common pt_remaster_audio)
