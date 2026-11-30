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
FetchContent_MakeAvailable(juce)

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

target_compile_definitions(YouTubeZapierdalacz
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_USE_MP3AUDIOFORMAT=1
)

target_link_libraries(YouTubeZapierdalacz
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
