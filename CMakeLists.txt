cmake_minimum_required(VERSION 3.22)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(AVBLiveRack VERSION 0.2.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.14
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(AVBLiveRack PRODUCT_NAME "AVBLiveRack" COMPANY_NAME "AVBLiveRack")

target_sources(AVBLiveRack PRIVATE
    Source/Main.cpp Source/Common.h
    Source/AudioEngine.cpp Source/AudioEngine.h
    Source/PluginLibrary.cpp Source/PluginLibrary.h
    Source/ChannelStrip.cpp Source/ChannelStrip.h
    Source/RoutingMatrix.cpp Source/RoutingMatrix.h
    Source/SetupPanel.cpp Source/SetupPanel.h
    Source/PluginWindow.h Source/MainComponent.cpp Source/MainComponent.h)

target_compile_definitions(AVBLiveRack PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1)

target_link_libraries(AVBLiveRack
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

if(MSVC)
    target_compile_options(AVBLiveRack PRIVATE /utf-8)
endif()

# Detecta el SDK ASIO tanto en ASIOSDK/ como en third_party/asiosdk/.
set(ASIO_COMMON_DIR "")
set(ASIO_HOST_DIR "")
foreach(candidate
    "${CMAKE_CURRENT_SOURCE_DIR}/ASIOSDK/common"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/asiosdk/common"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/asiosdk")
    if(EXISTS "${candidate}/iasiodrv.h")
        set(ASIO_COMMON_DIR "${candidate}")
        get_filename_component(ASIO_SDK_ROOT "${candidate}" DIRECTORY)
        if(EXISTS "${ASIO_SDK_ROOT}/host/asiodrivers.h")
            set(ASIO_HOST_DIR "${ASIO_SDK_ROOT}/host")
        endif()
        break()
    endif()
endforeach()

if(ASIO_COMMON_DIR)
    message(STATUS "ASIO SDK encontrado: ${ASIO_COMMON_DIR}")
    target_compile_definitions(AVBLiveRack PRIVATE JUCE_ASIO=1)
    target_include_directories(AVBLiveRack PRIVATE "${ASIO_COMMON_DIR}")
    if(ASIO_HOST_DIR)
        target_include_directories(AVBLiveRack PRIVATE "${ASIO_HOST_DIR}")
    endif()
else()
    message(STATUS "ASIO SDK no encontrado: se compila sin ASIO")
endif()
