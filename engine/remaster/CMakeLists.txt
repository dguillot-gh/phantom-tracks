# Backend-agnostic remaster foundation (Phases 0-5).
# HARD RULE: No melonDS dependency or includes allowed in ntr_remaster.
add_library(ntr_remaster STATIC
  rom_asset_cache.cpp
  painted_upscaler.cpp
  camera_enhancements.cpp
  gl_remaster_common.cpp
  enhanced_shadows.cpp
  enhanced_ao.cpp
  enhanced_postfx.cpp
  mesh_subdivider.cpp
  billboard_replacer.cpp
  icon_baker.cpp
  remastered_hud_renderer.cpp
  flex_font.cpp
  gx_interp.cpp
  replay_recorder.cpp
)

target_include_directories(ntr_remaster PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

find_package(Threads REQUIRED)
target_link_libraries(ntr_remaster PUBLIC Threads::Threads)

if(MSVC)
  target_compile_options(ntr_remaster PRIVATE /W4 /permissive- /utf-8)
else()
  target_compile_options(ntr_remaster PRIVATE -Wall -Wextra -Werror=return-type)
endif()

if(ANDROID)
  target_compile_definitions(ntr_remaster PRIVATE __ANDROID__)
endif()
