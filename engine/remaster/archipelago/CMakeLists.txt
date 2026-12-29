# Portable static library for the built-in Archipelago Multiworld client.
# Builds cleanly on Windows, Linux, and Android arm64-v8a with zero melonDS headers.
cmake_minimum_required(VERSION 3.20)

add_library(ntr_archipelago STATIC
  ap_json.cpp
  ap_async_dns.cpp
  ap_item_queue_safe.cpp
  ap_save_binding.cpp
  ap_ws_transport.cpp
  ap_ws_transport_safe.cpp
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
      set(NTR_MBEDTLS_DIR "" CACHE PATH
          "Optional path to a local mbedTLS source checkout for offline builds")
      set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
      set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
      set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
      set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
      set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
      if(NTR_MBEDTLS_DIR AND EXISTS "${NTR_MBEDTLS_DIR}/CMakeLists.txt")
        message(STATUS "Using local mbedTLS source from NTR_MBEDTLS_DIR: ${NTR_MBEDTLS_DIR}")
        set(FETCHCONTENT_SOURCE_DIR_MBEDTLS "${NTR_MBEDTLS_DIR}" CACHE PATH "" FORCE)
      elseif(EXISTS "${CMAKE_SOURCE_DIR}/third_party/mbedtls/CMakeLists.txt")
        message(STATUS "Using vendored local mbedTLS source from third_party/mbedtls")
        set(FETCHCONTENT_SOURCE_DIR_MBEDTLS "${CMAKE_SOURCE_DIR}/third_party/mbedtls" CACHE PATH "" FORCE)
      endif()
      include(FetchContent)
      FetchContent_Declare(
        mbedtls
        GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
        GIT_TAG        0c7704b4f231fc62ad261e18d32677165a8d14d5  # pinned commit for v3.6.2
        GIT_SHALLOW    FALSE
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
