# Portable static library for the built-in Archipelago Multiworld client.
# Builds cleanly on Windows, Linux, and Android arm64-v8a with zero melonDS headers.
cmake_minimum_required(VERSION 3.20)

add_library(ntr_archipelago STATIC
  ap_json.cpp
  ap_ws_transport.cpp
  ap_client.cpp
  ap_datapackage_cache.cpp
  ap_world_map.cpp
  ap_session.cpp
  ap_ui_state.cpp
)

target_include_directories(ntr_archipelago PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_features(ntr_archipelago PUBLIC cxx_std_20)

if(WIN32)
  target_link_libraries(ntr_archipelago PUBLIC winhttp)
elseif(ANDROID)
  find_package(Threads REQUIRED)
  target_link_libraries(ntr_archipelago PUBLIC Threads::Threads log)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(ntr_archipelago PUBLIC Threads::Threads)
endif()

# Optional TLS backend detection for POSIX (Linux / Android arm64-v8a).
if(NOT WIN32)
  option(NTR_AP_ENABLE_OPENSSL "Enable OpenSSL TLS backend for wss:// on Linux/Android" ON)
  if(NTR_AP_ENABLE_OPENSSL)
    find_package(OpenSSL QUIET)
    if(OpenSSL_FOUND)
      target_compile_definitions(ntr_archipelago PUBLIC NTR_AP_USE_OPENSSL=1)
      target_link_libraries(ntr_archipelago PUBLIC OpenSSL::SSL OpenSSL::Crypto)
    endif()
  endif()
endif()

# Data-driven APWorld mapping tables bundled beside the binary/APK assets.
set(NTR_AP_MAP_FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/data/tloz_ph_map.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/data/tloz_st_map.json"
)
