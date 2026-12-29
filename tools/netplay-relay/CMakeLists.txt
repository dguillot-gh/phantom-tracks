cmake_minimum_required(VERSION 3.20)
project(netplay_relay LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(NETPLAY_TRANSPORT_DIR "${REPO_ROOT}/engine/remaster/netplay/transport")

add_executable(netplay-relay
    main.cpp
    relay_server.cpp
    "${NETPLAY_TRANSPORT_DIR}/netplay_protocol.cpp"
    "${NETPLAY_TRANSPORT_DIR}/udp_transport.cpp"
)
target_include_directories(netplay-relay PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${REPO_ROOT}/engine/remaster/netplay")

if(WIN32)
    target_link_libraries(netplay-relay PRIVATE ws2_32 bcrypt)
endif()
