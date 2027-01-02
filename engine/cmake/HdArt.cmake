# Our own drawings of a game's 2D sprites (frontend/src/hd_art.cpp), from frontend/res/hd_art_<game>.png and .txt, which
# tools/hd_art/build.py makes.
#   include(${NTR_ENGINE_DIR}/cmake/HdArt.cmake)
#   ntr_hd_art(MY_SRC ph)   ->  add_executable(... ${MY_SRC})
set(NTR_HD_ART_ENGINE ${CMAKE_CURRENT_LIST_DIR}/..)
function(ntr_hd_art out_var game)
  set(sources ${NTR_HD_ART_ENGINE}/frontend/src/hd_art.cpp)
  foreach(part "png;kSheet" "txt;kPieces")
    list(GET part 0 ext)
    list(GET part 1 sym)
    set(in ${NTR_HD_ART_ENGINE}/frontend/res/hd_art_${game}.${ext})
    set(data ${CMAKE_CURRENT_BINARY_DIR}/hd_art_${game}_${ext}.cpp)
    add_custom_command(
      OUTPUT ${data}
      COMMAND ${CMAKE_COMMAND} -D INPUT=${in} -D OUTPUT=${data} -D NS=ntr_hd_art -D SYM=${sym}
              -P ${NTR_HD_ART_ENGINE}/cmake/EmbedBinary.cmake
      DEPENDS ${in} ${NTR_HD_ART_ENGINE}/cmake/EmbedBinary.cmake
      COMMENT "Embedding the HD drawings (hd_art_${game}.${ext})"
      VERBATIM)
    list(APPEND sources ${data})
  endforeach()
  set(${out_var} ${sources} PARENT_SCOPE)
endfunction()
