# The launcher's pictures (frontend/src/launcher_art.hpp, launcher_plain.hpp): their sources, with waifu2x's weights
# inside the program (res/waifu2x).
#   ntr_launcher_art(<variable>)
function(ntr_launcher_art out)
  get_filename_component(engine "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  set(net ${engine}/frontend/res/waifu2x/upconv_7_scale2x.f16)
  set(cpp ${CMAKE_CURRENT_BINARY_DIR}/waifu2x_net.cpp)
  add_custom_command(
    OUTPUT ${cpp}
    COMMAND ${CMAKE_COMMAND} -D INPUT=${net} -D OUTPUT=${cpp} -D NS=waifu2x -D NAME=kNet -P ${engine}/cmake/EmbedFont.cmake
    DEPENDS ${net} ${engine}/cmake/EmbedFont.cmake
    VERBATIM)
  set(${out} ${engine}/frontend/src/launcher_art.cpp ${engine}/frontend/src/launcher_plain.cpp ${engine}/frontend/src/rom_art.cpp ${engine}/frontend/src/png.cpp ${cpp} PARENT_SCOPE)
endfunction()
