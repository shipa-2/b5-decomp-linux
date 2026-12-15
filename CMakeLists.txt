cmake_minimum_required(VERSION 3.19)
project(Burnout5)

add_subdirectory(vendor)
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(cmake/LinuxPc.cmake)
else()
    add_subdirectory(src)
endif()
