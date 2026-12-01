cmake_minimum_required(VERSION 3.22)

project(YouTubeZapierdalacz VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

set(JUCE_HOST "github.com")
set(JUCE_PATH "juce-framework/JUCE.git")
FetchContent_Declare(
    juce
    GIT_REPOSITORY "https://${JUCE_HOST}/${JUCE_PATH}"
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE
)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_THREADS OFF CACHE BOOL "" FORCE)
set(ENABLE_OPENMP OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(ENABLE_SSE2 ON CACHE BOOL "" FORCE)
    set(ENABLE_AVX ON CACHE BOOL "" FORCE)
endif()

FetchContent_Declare(
    fftw3
    URL "https://fftw.org"
)

FetchContent_Declare(
    libkeyfinder
    GIT_REPOSITORY "https://github.com"
    GIT_TAG v2.2.8
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(juce fftw3)

set(FFTW3_LIBRARIES fftw3 CACHE STRING "" FORCE)
set(FFTW3_INCLUDE_DIRS "${fftw3_SOURCE_DIR}/api" CACHE PATH "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(libkeyfinder)

juce_add_plugin(YouTubeZapierdalacz
    COMPANY_NAME "FFsociety"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE FFsc
    PLUGIN_CODE Ytzp
    FORMATS VST3
    PRODUCT_NAME "YouTube Zapierdalacz"
)

target_sources(YouTubeZapierdalacz
    PRIVATE
        PluginProcessor.cpp
        PluginProcessor.h
        PluginEditor.cpp
        PluginEditor.h
)

target_include_directories(YouTubeZapierdalacz
    PRIVATE
        "${libkeyfinder_SOURCE_DIR}/src"
        "${fftw3_SOURCE_DIR}/api"
)

target_compile_definitions(YouTubeZapierdalacz
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(YouTubeZapierdalacz
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        keyfinder
        fftw3
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
