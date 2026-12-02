cmake_minimum_required(VERSION 3.22)

project(CookedEars VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(DEFINED JUCE_PATH)
    message(STATUS "CookedEars: using vendored JUCE at ${JUCE_PATH}")
    add_subdirectory(${JUCE_PATH} juce_build)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(COOKEDEARS_FORMATS VST3 AU Standalone)
if(APPLE OR WIN32)
    list(APPEND COOKEDEARS_FORMATS AAX)
endif()

juce_add_plugin(CookedEars
    COMPANY_NAME                "ZandersAudio"
    BUNDLE_ID                   com.zandersaudio.cookedears
    PLUGIN_MANUFACTURER_CODE    Zand
    PLUGIN_CODE                 Zcke
    FORMATS                     ${COOKEDEARS_FORMATS}
    PRODUCT_NAME                "ZandersCookedEars"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Analyzer
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AAX_IDENTIFIER              com.zandersaudio.cookedears
    AAX_CATEGORY                AAX_ePlugInCategory_None
    DISABLE_AAX_MULTI_MONO      TRUE)

juce_generate_juce_header(CookedEars)

target_sources(CookedEars PRIVATE Source/PluginProcessor.cpp)

target_compile_definitions(CookedEars
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JucePlugin_AAXDisableAudioSuite=1)

target_link_libraries(CookedEars
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
