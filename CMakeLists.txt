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

set(COOKEDEARS_CORE_SOURCES
    Source/ListeningLedger.cpp
    Source/SessionModel.cpp
    Source/SnapshotStore.cpp)

set(COOKEDEARS_APP_SOURCES
    ${COOKEDEARS_CORE_SOURCES}
    Source/SettingsStore.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Zanders/ZandersTheme.cpp
    Source/Zanders/ZandersLookAndFeel.cpp)

target_sources(CookedEars PRIVATE ${COOKEDEARS_APP_SOURCES})

set(COOKEDEARS_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_compile_definitions(CookedEars
    PUBLIC
        ${COOKEDEARS_DEFINITIONS}
        JucePlugin_AAXDisableAudioSuite=1)

target_link_libraries(CookedEars
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

option(COOKEDEARS_BUILD_TESTS "Build the Cooked Ears tests" ON)
option(COOKEDEARS_ENABLE_COVERAGE "Instrument the tests for gcov/llvm coverage" OFF)
option(COOKEDEARS_RT_SANITIZE "Build rt_check with clang RealtimeSanitizer (needs clang>=20)" OFF)
option(COOKEDEARS_BUILD_BENCH "Build the perf_bench micro-benchmark (fetches nanobench)" OFF)

function(cookedears_coverage target)
    if(COOKEDEARS_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE --coverage -O0 -g)
        target_link_options(${target} PRIVATE --coverage)
    endif()
endfunction()

if(COOKEDEARS_BUILD_TESTS)
    enable_testing()

    add_executable(CookedEarsCoreTests Tests/CoreTests.cpp ${COOKEDEARS_CORE_SOURCES})
    target_include_directories(CookedEarsCoreTests PRIVATE Source)
    target_compile_definitions(CookedEarsCoreTests PRIVATE
        JUCE_STANDALONE_APPLICATION=1
        ${COOKEDEARS_DEFINITIONS})
    target_link_libraries(CookedEarsCoreTests
        PRIVATE
            juce::juce_audio_formats
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    cookedears_coverage(CookedEarsCoreTests)
    add_test(NAME CookedEarsCore COMMAND CookedEarsCoreTests)

    juce_add_console_app(CookedEarsPluginTests PRODUCT_NAME "CookedEarsPluginTests")
    juce_generate_juce_header(CookedEarsPluginTests)
    target_sources(CookedEarsPluginTests PRIVATE Tests/PluginTests.cpp ${COOKEDEARS_APP_SOURCES})
    target_include_directories(CookedEarsPluginTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_definitions(CookedEarsPluginTests PRIVATE
        ${COOKEDEARS_DEFINITIONS}
        JUCE_MODAL_LOOPS_PERMITTED=1
        JucePlugin_Name="ZandersCookedEars")
    target_link_libraries(CookedEarsPluginTests PRIVATE
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    cookedears_coverage(CookedEarsPluginTests)

    set(COOKEDEARS_GUI_TEST_LAUNCHER "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_program(XVFB_RUN xvfb-run)
        if(XVFB_RUN)
            set(COOKEDEARS_GUI_TEST_LAUNCHER ${XVFB_RUN} -a)
        endif()
    endif()
    add_test(NAME CookedEarsPlugin COMMAND ${COOKEDEARS_GUI_TEST_LAUNCHER} $<TARGET_FILE:CookedEarsPluginTests>)
endif()

if(COOKEDEARS_RT_SANITIZE)
    juce_add_console_app(rt_check PRODUCT_NAME "rt_check")
    juce_generate_juce_header(rt_check)
    set_target_properties(rt_check PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(rt_check PRIVATE Tests/rt_check.cpp ${COOKEDEARS_APP_SOURCES})
    target_include_directories(rt_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_definitions(rt_check PRIVATE
        ${COOKEDEARS_DEFINITIONS}
        JucePlugin_Name="ZandersCookedEars"
        "COOKEDEARS_RT_NONBLOCKING=[[clang::nonblocking]]")
    target_compile_options(rt_check PRIVATE -fsanitize=realtime)
    target_link_options(rt_check PRIVATE -fsanitize=realtime)
    target_link_libraries(rt_check PRIVATE
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

if(COOKEDEARS_BUILD_BENCH)
    include(FetchContent)
    FetchContent_Declare(nanobench
        GIT_REPOSITORY https://github.com/martinus/nanobench.git
        GIT_TAG        v4.3.11
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(nanobench)

    juce_add_console_app(perf_bench PRODUCT_NAME "perf_bench")
    juce_generate_juce_header(perf_bench)
    set_target_properties(perf_bench PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(perf_bench PRIVATE Tests/perf_bench.cpp ${COOKEDEARS_APP_SOURCES})
    target_include_directories(perf_bench PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
        ${nanobench_SOURCE_DIR}/src/include)
    target_compile_definitions(perf_bench PRIVATE
        ${COOKEDEARS_DEFINITIONS}
        JucePlugin_Name="ZandersCookedEars")
    target_link_libraries(perf_bench PRIVATE
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
endif()
