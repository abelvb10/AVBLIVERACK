cmake_minimum_required(VERSION 3.15)

# ASIO SDK sample driver, Windows\Linux only
project(asiosample LANGUAGES CXX)

add_library(asiosample SHARED
    asiosample.def
    asiosmpl.cpp
    asiosmpl.h
)

target_link_libraries(asiosample 
    PRIVATE 
        asiocommon
)

target_include_directories(asiosample 
    PRIVATE
        ../..
)

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_sources (asiosample
        PRIVATE
            wintimer.cpp
    )

    target_compile_definitions(asiosample 
        PRIVATE
            WIN32
            _WINDOWS
            _CRT_SECURE_NO_DEPRECATE
            $<$<CONFIG:Debug>:_DEBUG>
            $<$<NOT:$<CONFIG:Debug>>:NDEBUG>
    )

    if(MSVC)
        target_compile_options(asiosample 
            PRIVATE
                /W4
        )

        target_link_libraries(asiosample 
            PRIVATE 
                winmm 
                ole32 
                oleaut32 
                advapi32 
                uuid
        )
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources (asiosample
        PRIVATE
            linuxtimer.cpp
    )

    target_link_options(asiosample 
        PRIVATE
            "LINKER:--no-undefined"
    )
endif()
