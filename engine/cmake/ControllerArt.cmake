# The controller illustrations the PC launcher's mapping page draws (frontend/src/pc_launcher.cpp): Kenney's
# Input Prompts (CC0, frontend/res/fonts/KenneyInputPrompts-License.txt), the Switch Pro and Xbox Series pads,
# rendered at 1024 from the pack's vector files (its own PNGs stop at 128, far under the size the page shows
# them at) and kept as the pack has them, a white silhouette on a 64 by 64 canvas.
#   include(${NTR_ENGINE_DIR}/cmake/ControllerArt.cmake)
#   ntr_controller_art(MY_ART_SRC)   ->  add_executable(... ${MY_ART_SRC})
set(NTR_CONTROLLER_ART_ENGINE ${CMAKE_CURRENT_LIST_DIR}/..)
function(ntr_controller_art out_var)
  set(sources "")
  foreach(part "controller_switch_pro;kSwitchProData" "controller_xbox_series;kXboxSeriesData")
    list(GET part 0 stem)
    list(GET part 1 sym)
    set(png ${NTR_CONTROLLER_ART_ENGINE}/frontend/res/${stem}.png)
    set(data ${CMAKE_CURRENT_BINARY_DIR}/${stem}_data_${out_var}.cpp)
    add_custom_command(
      OUTPUT ${data}
      COMMAND ${CMAKE_COMMAND} -D INPUT=${png} -D OUTPUT=${data} -D NS=ntr_controller_art -D SYM=${sym}
              -P ${NTR_CONTROLLER_ART_ENGINE}/cmake/EmbedBinary.cmake
      DEPENDS ${png} ${NTR_CONTROLLER_ART_ENGINE}/cmake/EmbedBinary.cmake
      COMMENT "Embedding the controller illustration (${stem}.png)"
      VERBATIM)
    list(APPEND sources ${data})
  endforeach()
  set(${out_var} ${sources} PARENT_SCOPE)
endfunction()
