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
  target_link_libraries(ntr_archipelago PUBLIC winhttp ws2_32)
elseif(ANDROID)
  find_package(Threads REQUIRED)
  target_link_libraries(ntr_archipelago PUBLIC Threads::Threads log)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(ntr_archipelago PUBLIC Threads::Threads)
endif()

# TLS backend for POSIX (Linux / Android arm64-v8a). Never falls back to plaintext ws://.
if(NOT WIN32)
  option(NTR_AP_ENABLE_OPENSSL "Enable OpenSSL TLS backend for wss:// on Linux/Android" ON)
  option(NTR_AP_ENABLE_MBEDTLS "Enable mbedTLS TLS backend for wss:// when OpenSSL is absent" ON)
  option(NTR_AP_FETCH_MBEDTLS "Fetch mbedTLS on Android if neither OpenSSL nor system mbedTLS is found" ON)

  set(_ntr_ap_tls_found OFF)
  if(NTR_AP_ENABLE_OPENSSL)
    find_package(OpenSSL QUIET)
    if(OpenSSL_FOUND)
      target_compile_definitions(ntr_archipelago PUBLIC NTR_AP_USE_OPENSSL=1)
      target_link_libraries(ntr_archipelago PUBLIC OpenSSL::SSL OpenSSL::Crypto)
      set(_ntr_ap_tls_found ON)
    endif()
  endif()

  if(NOT _ntr_ap_tls_found AND NTR_AP_ENABLE_MBEDTLS)
    find_package(MbedTLS QUIET)
    if(MbedTLS_FOUND)
      target_compile_definitions(ntr_archipelago PUBLIC NTR_AP_USE_MBEDTLS=1)
      target_link_libraries(ntr_archipelago PUBLIC MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto)
      set(_ntr_ap_tls_found ON)
    elseif(ANDROID AND NTR_AP_FETCH_MBEDTLS)
      include(FetchContent)
      set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
      set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
      set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
      set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
      FetchContent_Declare(
        mbedtls
        GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
        GIT_TAG v3.6.2
        GIT_SHALLOW TRUE
      )
      FetchContent_MakeAvailable(mbedtls)
      target_compile_definitions(ntr_archipelago PUBLIC NTR_AP_USE_MBEDTLS=1)
      target_link_libraries(ntr_archipelago PUBLIC mbedtls mbedx509 mbedcrypto)
      set(_ntr_ap_tls_found ON)
    endif()
  endif()

  if(NOT _ntr_ap_tls_found)
    message(WARNING "ntr_archipelago: no TLS backend (OpenSSL/mbedTLS) found; wss:// connections will be refused")
  endif()
endif()

# Data-driven APWorld mapping tables bundled beside the binary/APK assets.
set(NTR_AP_MAP_FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/data/tloz_ph_map.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/data/tloz_st_map.json"
)
