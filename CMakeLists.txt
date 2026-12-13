cmake_minimum_required(VERSION 3.22)

# Runtime de C++ enlazado de forma estatica: el .exe no necesita instalar
# los "Visual C++ Redistributable" en el ordenador donde se use.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(VST3LiveHost VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE se descarga automaticamente al configurar el proyecto.
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.14
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(VST3LiveHost
    PRODUCT_NAME "VST3LiveHost"
    COMPANY_NAME "VST3LiveHost")

target_sources(VST3LiveHost PRIVATE
    Source/Main.cpp
    Source/MainComponent.cpp
    Source/MainComponent.h
    Source/AudioEngine.cpp
    Source/AudioEngine.h)

target_compile_definitions(VST3LiveHost PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1)

target_link_libraries(VST3LiveHost
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(MSVC)
    # Los textos del codigo fuente estan en UTF-8 (acentos y enyes).
    target_compile_options(VST3LiveHost PRIVATE /utf-8)
endif()

# ---------------------------------------------------------------------------
# ASIO (opcional). Si copias el SDK de ASIO de Steinberg dentro de
# third_party/asiosdk/ (ver README), se activa automaticamente.
# Sin el SDK, el programa compila igualmente y usa WASAPI / DirectSound.
# ---------------------------------------------------------------------------
file(GLOB_RECURSE ASIO_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/asiosdk/iasiodrv.h")

if(ASIO_HEADERS)
    list(GET ASIO_HEADERS 0 ASIO_FIRST_HEADER)
    get_filename_component(ASIO_COMMON_DIR "${ASIO_FIRST_HEADER}" DIRECTORY)
    message(STATUS "ASIO SDK encontrado en: ${ASIO_COMMON_DIR}  -> soporte ASIO activado")
    target_compile_definitions(VST3LiveHost PRIVATE JUCE_ASIO=1)
    target_include_directories(VST3LiveHost PRIVATE "${ASIO_COMMON_DIR}")
else()
    message(STATUS "ASIO SDK no encontrado en third_party/asiosdk -> se compila sin ASIO")
endif()
