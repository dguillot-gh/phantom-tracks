cmake_minimum_required(VERSION 3.20)

add_library(ntr_netplay STATIC
    transport/netplay_protocol.cpp
    transport/udp_transport.cpp
    netplay_session.cpp
)
target_include_directories(ntr_netplay PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(ntr_netplay PUBLIC cxx_std_20)

if(WIN32)
    target_link_libraries(ntr_netplay PUBLIC ws2_32 bcrypt)
endif()
