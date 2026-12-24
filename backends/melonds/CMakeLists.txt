# melonDS backend adapters for the Phantom Tracks remaster stack (Phase 0).
# All melonDS headers and symbols are strictly isolated here.
add_library(ntr_backend_melonds STATIC
  melonds_tex_source.cpp
  melonds_scene_capture.cpp
  melonds_2d_cull.cpp
)

target_include_directories(ntr_backend_melonds
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${NTR_ENGINE_DIR}/runtime/src
)

target_link_libraries(ntr_backend_melonds
  PUBLIC ntr_remaster
  PRIVATE ntr_runtime melonds_core
)

if(MSVC)
  target_compile_options(ntr_backend_melonds PRIVATE /W4 /permissive- /utf-8 /wd4100 /wd4201)
else()
  target_compile_options(ntr_backend_melonds PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
