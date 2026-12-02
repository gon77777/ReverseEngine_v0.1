cmake_minimum_required(VERSION 3.22)

project(ReverseEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE is fetched from GitHub at configure time (no vendored copy needed).
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.15
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(ReverseEngine
    COMPANY_NAME            "AMA51"
    BUNDLE_ID               "com.ama51.reverseengine"
    IS_SYNTH                FALSE
    NEEDS_MIDI_INPUT        FALSE
    NEEDS_MIDI_OUTPUT       FALSE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Ama5
    PLUGIN_CODE             Rven
    FORMATS                 AU VST3
    PRODUCT_NAME            "Reverse Engine"
    VST3_CATEGORIES         Fx
    AU_MAIN_TYPE            kAudioUnitType_Effect
)

juce_generate_juce_header(ReverseEngine)

target_sources(ReverseEngine PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_compile_definitions(ReverseEngine PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(ReverseEngine PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)
