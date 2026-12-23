# rcheevos (third_party/rcheevos, a submodule): RetroAchievements' own library, as the static library `rcheevos`.
# DS ROMs are hashed as they are, so its disc, zip and encrypted readers are left out.
if(NOT TARGET rcheevos)
  set(NTR_RCHEEVOS_DIR ${CMAKE_CURRENT_LIST_DIR}/../third_party/rcheevos)
  if(NOT EXISTS ${NTR_RCHEEVOS_DIR}/include/rc_client.h)
    message(FATAL_ERROR "rcheevos is missing: run `git submodule update --init --recursive`")
  endif()
  file(GLOB NTR_RCHEEVOS_SRC ${NTR_RCHEEVOS_DIR}/src/rapi/*.c ${NTR_RCHEEVOS_DIR}/src/rcheevos/*.c)
  set(NTR_RCHEEVOS_HASH ${NTR_RCHEEVOS_DIR}/src/rhash)
  add_library(rcheevos STATIC ${NTR_RCHEEVOS_SRC}
    ${NTR_RCHEEVOS_DIR}/src/rc_client.c ${NTR_RCHEEVOS_DIR}/src/rc_compat.c ${NTR_RCHEEVOS_DIR}/src/rc_util.c
    ${NTR_RCHEEVOS_DIR}/src/rc_version.c ${NTR_RCHEEVOS_HASH}/hash.c ${NTR_RCHEEVOS_HASH}/hash_rom.c ${NTR_RCHEEVOS_HASH}/md5.c)
  target_include_directories(rcheevos PUBLIC ${NTR_RCHEEVOS_DIR}/include PRIVATE ${NTR_RCHEEVOS_DIR}/src)
  target_compile_definitions(rcheevos PUBLIC RC_DISABLE_LUA RC_HASH_NO_DISC RC_HASH_NO_ZIP RC_HASH_NO_ENCRYPTED)
endif()

find_package(Threads REQUIRED)  # (its clock and locks, with MinGW)
target_link_libraries(rcheevos PUBLIC Threads::Threads)

# RetroAchievements in a game's program (frontend/src/retro_achievements.hpp). `version`: the program's, for the site.
function(ntr_retro target version)
  target_sources(${target} PRIVATE ${NTR_ENGINE_DIR}/frontend/src/retro_achievements.cpp ${NTR_ENGINE_DIR}/frontend/src/retro_http.cpp)
  target_compile_definitions(${target} PRIVATE "NTR_RETRO_VERSION=\"${version}\"")
  target_link_libraries(${target} PRIVATE rcheevos $<$<BOOL:${WIN32}>:winhttp>)
endfunction()
