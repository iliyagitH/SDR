cmake_minimum_required(VERSION 3.16)
project(PlutoSDR C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SoapySDR REQUIRED)

add_executable(pluto_sdr src/main.c)
target_link_libraries(pluto_sdr PRIVATE SoapySDR m)
