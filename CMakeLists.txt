cmake_minimum_required(VERSION 3.22)

project(M35VocalEngine VERSION 1.0.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(M35_BUILD_PLUGIN "Build the JUCE VST3 plugin" ON)
option(M35_BUILD_TESTS "Build core tests" ON)
option(M35_DISABLE_ALSA "Disable ALSA for headless Linux build validation" OFF)

if(M35_DISABLE_ALSA AND UNIX AND NOT APPLE)
    add_compile_definitions(JUCE_ALSA=0)
endif()

add_library(m35_core STATIC
    src/Core/Json.cpp
    src/Core/Preset.cpp
    src/Core/PresetLibrary.cpp
    src/Core/AudioEngine.cpp
)
target_include_directories(m35_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(m35_core PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(m35_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(m35_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(M35_BUILD_PLUGIN)
    include(FetchContent)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(JUCE)

    juce_add_plugin(M35VocalEngine
        PRODUCT_NAME "M35 Vocal Engine"
        COMPANY_NAME "M35"
        BUNDLE_ID "com.m35.vocalengine"
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        FORMATS VST3
        VST3_CATEGORIES Instrument Synth
        PLUGIN_MANUFACTURER_CODE M35E
        PLUGIN_CODE M35V
    )
    juce_generate_juce_header(M35VocalEngine)

    target_sources(M35VocalEngine PRIVATE
        src/Plugin/M35VocalEngineProcessor.cpp
        src/Plugin/M35VocalEngineEditor.cpp
    )
    target_include_directories(M35VocalEngine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(M35VocalEngine PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
    )
    target_link_libraries(M35VocalEngine PRIVATE
        m35_core
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
    )
endif()

if(M35_BUILD_TESTS)
    enable_testing()
    add_executable(m35_core_tests tests/CoreTests.cpp)
    target_link_libraries(m35_core_tests PRIVATE m35_core)
    target_compile_features(m35_core_tests PRIVATE cxx_std_20)
    target_compile_definitions(m35_core_tests PRIVATE M35_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME m35_core_tests COMMAND m35_core_tests)
endif()

if(M35_BUILD_PLUGIN AND TARGET M35VocalEngine_VST3)
    install(TARGETS M35VocalEngine_VST3
        RUNTIME DESTINATION "M35 Vocal Engine"
        LIBRARY DESTINATION "M35 Vocal Engine"
    )
endif()
install(DIRECTORY Presets Samples docs DESTINATION "M35 Vocal Engine")
install(FILES README.md THIRD_PARTY.md DESTINATION "M35 Vocal Engine")
