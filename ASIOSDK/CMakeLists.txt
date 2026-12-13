cmake_minimum_required(VERSION 3.15)

project(ASIOSDK LANGUAGES CXX)

option(ASIOSDK_MSVC_CRT_STATIC "Link with /MT instead of the default /MD" OFF)
option(ASIOSDK_BUILD_EXAMPLES  "Build example driver and host" ON)

if(ASIOSDK_MSVC_CRT_STATIC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_subdirectory(common)

if(ASIOSDK_BUILD_EXAMPLES)
    add_subdirectory(driver/asiosample)
    add_subdirectory(host)
endif()
