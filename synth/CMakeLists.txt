# SPDX-License-Identifier: AGPL-3.0-only
# SURR, the toy synth. Works on its own and through add_subdirectory(synth) from the root of SK_DAW.
#
# What others use: the library surr_synth and the header include/surr/Surr.h. The library holds only our own
# code. Whatever links it must have JUCE compiled in already (daw_engine in SK_DAW, surr_juce in the tests).
cmake_minimum_required(VERSION 3.22)
project(Surr VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(NOT TARGET juce::juce_audio_utils)
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG f01dd340875e9858201327f703ea0ecea26a1623
        GIT_CONFIG core.autocrlf=false)
    FetchContent_MakeAvailable(juce)
endif()

option(SURR_BUILD_PLUGIN "Build SURR as a VST3" ON)
option(SURR_BUILD_TESTS "Build the tests of SURR" ON)
option(SURR_SANITIZE "Build SURR and its tests with the address and undefined behaviour sanitizers" OFF)

set(SURR_JUCE_DEFINITIONS JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_STRICT_REFCOUNTEDPOINTER=1)

file(GLOB surr_images CONFIGURE_DEPENDS assets/img/*.jpg assets/img/*.png)
juce_add_binary_data(surr_assets HEADER_NAME SurrAssets.h NAMESPACE SurrAssets
    SOURCES presets/factory.txt assets/fonts/CaveatBrush-Regular.ttf ${surr_images})

add_library(surr_synth STATIC
    src/engine/Effects.cpp
    src/engine/Params.cpp
    src/engine/Partials.cpp
    src/engine/Preset.cpp
    src/engine/Synth.cpp
    src/engine/Voice.cpp
    src/Processor.cpp
    src/ui/Display.cpp
    src/ui/Editor.cpp
    src/ui/Front.cpp
    src/ui/Images.cpp
    src/ui/Inside.cpp
    src/ui/PresetList.cpp
    src/ui/Widgets.cpp)
target_include_directories(surr_synth PUBLIC include PRIVATE src)
# Also linked into the plugin, which is a shared library.
set_target_properties(surr_synth surr_assets PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(surr_synth PRIVATE surr_assets)
# Only the headers and settings of the JUCE modules, not their source files.
target_include_directories(surr_synth PRIVATE $<TARGET_PROPERTY:juce::juce_audio_utils,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_definitions(surr_synth PRIVATE
    $<TARGET_PROPERTY:juce::juce_audio_utils,INTERFACE_COMPILE_DEFINITIONS>
    $<TARGET_PROPERTY:juce::juce_recommended_config_flags,INTERFACE_COMPILE_DEFINITIONS>
    ${SURR_JUCE_DEFINITIONS})
if(MSVC)
    target_compile_options(surr_synth PRIVATE /W4 /bigobj /utf-8)
elseif(PROJECT_IS_TOP_LEVEL)
    target_compile_options(surr_synth PRIVATE -Wall -Wextra -Wshadow)
endif()

if(SURR_BUILD_PLUGIN)
    juce_add_plugin(SurrPlugin
        PRODUCT_NAME "SURR"
        COMPANY_NAME "SK_DAW"
        BUNDLE_ID "no.skdaw.surr"
        DESCRIPTION "Et leketøy som ble en synth"
        PLUGIN_MANUFACTURER_CODE Skdw
        PLUGIN_CODE Surr
        FORMATS VST3
        VST3_CATEGORIES Instrument Synth
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(SurrPlugin PRIVATE src/Plugin.cpp)
    target_link_libraries(SurrPlugin PRIVATE surr_synth juce::juce_audio_utils juce::juce_recommended_config_flags)
    target_compile_definitions(SurrPlugin PUBLIC ${SURR_JUCE_DEFINITIONS})
endif()

if(SURR_BUILD_TESTS)
    add_executable(SurrLab tests/Lab.cpp src/engine/Effects.cpp src/engine/Params.cpp src/engine/Partials.cpp src/engine/Preset.cpp src/engine/Synth.cpp src/engine/Voice.cpp)

    # JUCE, compiled once for all the tests.
    add_library(surr_juce STATIC tests/Juce.cpp)
    target_link_libraries(surr_juce PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    target_compile_definitions(surr_juce
        PUBLIC ${SURR_JUCE_DEFINITIONS} JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_STANDALONE_APPLICATION=1
        INTERFACE $<TARGET_PROPERTY:surr_juce,COMPILE_DEFINITIONS>)
    target_include_directories(surr_juce INTERFACE $<TARGET_PROPERTY:surr_juce,INCLUDE_DIRECTORIES>)

    enable_testing()
    foreach(name SurrSoundTest SurrEditorTest)
        juce_add_console_app(${name} PRODUCT_NAME "${name}")
        target_sources(${name} PRIVATE tests/${name}.cpp)
        target_include_directories(${name} PRIVATE src)
        target_link_libraries(${name} PRIVATE surr_synth surr_juce)
        if(MSVC)
            target_compile_options(${name} PRIVATE /W4 /bigobj /utf-8)
        endif()
        add_test(NAME ${name} COMMAND ${name})
    endforeach()
    target_compile_definitions(SurrSoundTest PRIVATE SURR_PARAMETER_FILE="${CMAKE_CURRENT_SOURCE_DIR}/tests/parameters.txt")
    if(SURR_BUILD_PLUGIN)
        target_compile_definitions(SurrEditorTest PRIVATE
            SURR_VST3_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:SurrPlugin_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
        add_dependencies(SurrEditorTest SurrPlugin_VST3)
    endif()
endif()

if(SURR_SANITIZE)
    foreach(t surr_synth SurrSoundTest SurrEditorTest)
        target_compile_options(${t} PRIVATE -fsanitize=address,undefined -fno-sanitize=vptr -g1)
        target_link_options(${t} PUBLIC -fsanitize=address,undefined)
    endforeach()
endif()
