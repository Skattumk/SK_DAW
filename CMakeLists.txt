cmake_minimum_required(VERSION 3.22)
project(DawPrototype VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

if(MSVC)
    # Static runtime: the .exe runs without the Visual C++ redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Dependencies are pinned to exact commits so every build uses the same code.
# Tracktion's own JUCE submodule uses an SSH URL, so both are fetched over HTTPS here.
# To use local copies: -DFETCHCONTENT_SOURCE_DIR_JUCE=... -DFETCHCONTENT_SOURCE_DIR_TRACKTION=...
#
# patches/ holds our own small fixes to them. Each patch must stay valid for the pinned commit.
# Local copies are used as they are, without the patches.
include(FetchContent)
FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG f01dd340875e9858201327f703ea0ecea26a1623
    GIT_CONFIG core.autocrlf=false
    PATCH_COMMAND ${CMAKE_COMMAND}
        -DPATCH=${CMAKE_SOURCE_DIR}/patches/juce-wait-for-frame.patch
        -P ${CMAKE_SOURCE_DIR}/cmake/ApplyPatch.cmake
    COMMAND ${CMAKE_COMMAND}
        -DPATCH=${CMAKE_SOURCE_DIR}/patches/juce-owned-windows-stay.patch
        -P ${CMAKE_SOURCE_DIR}/cmake/ApplyPatch.cmake)
FetchContent_Declare(tracktion
    GIT_REPOSITORY https://github.com/Tracktion/tracktion_engine.git
    GIT_TAG f222a3b23ccf4d3ffd4abe1c5eea9ae5e75b76d2
    GIT_SUBMODULES ""
    GIT_CONFIG core.autocrlf=false
    PATCH_COMMAND ${CMAKE_COMMAND}
        -DPATCH=${CMAKE_SOURCE_DIR}/patches/tracktion-sample-accurate-automation.patch
        -P ${CMAKE_SOURCE_DIR}/cmake/ApplyPatch.cmake
    SOURCE_SUBDIR modules)
FetchContent_MakeAvailable(juce tracktion)

# The song itself, changes to it and the file format. Without JUCE and the engine, so it is quick to test.
add_library(daw_song STATIC src/song/SongEdits.cpp src/song/SongFile.cpp)
target_include_directories(daw_song PUBLIC src)
add_executable(SongTest tests/SongTest.cpp)
target_link_libraries(SongTest PRIVATE daw_song)

# JUCE modules are compiled as part of whatever links them. Collecting them in one
# static library means the app and the tests share a single, slow engine build.
add_library(daw_engine STATIC src/song/SongCompiler.cpp)
target_link_libraries(daw_engine PUBLIC daw_song)
target_include_directories(daw_engine PUBLIC src)
target_link_libraries(daw_engine
    PRIVATE
        tracktion::tracktion_core
        tracktion::tracktion_engine
        tracktion::tracktion_graph
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags)
target_compile_definitions(daw_engine
    PUBLIC
        JUCE_PLUGINHOST_VST3=1
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0
        TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
        JUCE_STANDALONE_APPLICATION=1
    INTERFACE
        $<TARGET_PROPERTY:daw_engine,COMPILE_DEFINITIONS>)
target_include_directories(daw_engine
    INTERFACE $<TARGET_PROPERTY:daw_engine,INCLUDE_DIRECTORIES>)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(daw_engine PRIVATE atomic)
endif()

# The window layout model needs neither JUCE nor a screen.
add_library(daw_dock STATIC src/dock/DockLayout.cpp)
target_include_directories(daw_dock PUBLIC src)
add_executable(DockTest tests/DockTest.cpp)
target_link_libraries(DockTest PRIVATE daw_dock)

juce_add_console_app(PatternTest PRODUCT_NAME "PatternTest")
target_sources(PatternTest PRIVATE tests/PatternTest.cpp)
target_link_libraries(PatternTest PRIVATE daw_engine)


# A tiny VST3 effect with a known gain and latency, so hosting can be checked exactly.
juce_add_plugin(TestEffect
    PRODUCT_NAME "SK Test Effect"
    COMPANY_NAME "SK_DAW"
    PLUGIN_MANUFACTURER_CODE Skdw
    PLUGIN_CODE Skt1
    FORMATS VST3
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(TestEffect PRIVATE tests/TestEffect.cpp)
target_link_libraries(TestEffect PRIVATE juce::juce_audio_utils)
target_compile_definitions(TestEffect PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)

# And an instrument.
juce_add_plugin(TestSynth
    PRODUCT_NAME "SK Test Synth"
    COMPANY_NAME "SK_DAW"
    PLUGIN_MANUFACTURER_CODE Skdw
    PLUGIN_CODE Skt3
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(TestSynth PRIVATE tests/TestSynth.cpp)
target_link_libraries(TestSynth PRIVATE juce::juce_audio_utils)
target_compile_definitions(TestSynth PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)

# Another one that ends its process when it is opened. Loading it to describe it would stop the build.
juce_add_plugin(CrashEffect
    PRODUCT_NAME "SK Crash Effect"
    COMPANY_NAME "SK_DAW"
    PLUGIN_MANUFACTURER_CODE Skdw
    PLUGIN_CODE Skt2
    FORMATS VST3
    VST3_AUTO_MANIFEST FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(CrashEffect PRIVATE tests/CrashEffect.cpp)
target_link_libraries(CrashEffect PRIVATE juce::juce_audio_utils)
target_compile_definitions(CrashEffect PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)

juce_add_console_app(EngineTest PRODUCT_NAME "EngineTest")
target_sources(EngineTest PRIVATE tests/EngineTest.cpp)
target_link_libraries(EngineTest PRIVATE daw_engine)
target_compile_definitions(EngineTest PRIVATE
    TEST_EFFECT_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:TestEffect_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
add_dependencies(EngineTest TestEffect_VST3)

juce_add_gui_app(DawPrototype PRODUCT_NAME "DawPrototype")
target_sources(DawPrototype PRIVATE
    src/app/Main.cpp
    src/app/PatternPage.cpp
    src/app/TimelinePage.cpp)
target_link_libraries(DawPrototype PRIVATE daw_engine)

# The real app. The prototype above stays until this one has recording and plugins too.
juce_add_binary_data(daw_fonts SOURCES assets/fonts/Geist-Regular.ttf assets/fonts/Geist-SemiBold.ttf)

add_library(daw_ui STATIC
    src/ui/Actions.cpp
    src/ui/Dialogs.cpp
    src/ui/DockManager.cpp
    src/ui/Effects.cpp
    src/ui/Export.cpp
    src/ui/LiveInput.cpp
    src/ui/MainComponent.cpp
    src/ui/PluginLibrary.cpp
    src/ui/PluginWindows.cpp
    src/ui/Project.cpp
    src/ui/Recorder.cpp
    src/ui/AudioRecorder.cpp
    src/ui/Session.cpp
    src/ui/Sounds.cpp
    src/ui/Theme.cpp
    src/ui/TransportBar.cpp
    src/ui/panels/BrowserPanel.cpp
    src/ui/panels/ChannelPanel.cpp
    src/ui/panels/MixerPanel.cpp
    src/ui/panels/NotesPanel.cpp
    src/ui/panels/PlaylistPanel.cpp)
target_link_libraries(daw_ui PUBLIC daw_engine daw_dock PRIVATE daw_fonts)
target_compile_definitions(daw_ui PUBLIC SKDAW_VERSION="0.1.0")

juce_add_gui_app(SkDaw PRODUCT_NAME "SK_DAW" COMPANY_NAME "SK_DAW" VERSION 0.1.0)
target_sources(SkDaw PRIVATE src/ui/App.cpp)
target_link_libraries(SkDaw PRIVATE daw_ui)

juce_add_console_app(SessionTest PRODUCT_NAME "SessionTest")
target_sources(SessionTest PRIVATE tests/SessionTest.cpp)
target_link_libraries(SessionTest PRIVATE daw_ui)

juce_add_console_app(UiTest PRODUCT_NAME "UiTest")
target_sources(UiTest PRIVATE tests/UiTest.cpp)
target_link_libraries(UiTest PRIVATE daw_ui)

juce_add_console_app(ProjectTest PRODUCT_NAME "ProjectTest")
target_sources(ProjectTest PRIVATE tests/ProjectTest.cpp)
target_link_libraries(ProjectTest PRIVATE daw_ui)
target_compile_definitions(ProjectTest PRIVATE
    TEST_EFFECT_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:TestEffect_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    TEST_SYNTH_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:TestSynth_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
    CRASH_EFFECT_PATH="$<GENEX_EVAL:$<TARGET_PROPERTY:CrashEffect_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
add_dependencies(ProjectTest TestEffect_VST3 TestSynth_VST3 CrashEffect_VST3)

# Finds memory errors in our own code (gcc and clang). The engine is left out, because it needs too much memory to compile.
option(SKDAW_SANITIZE "Build the UI and its tests with the address and undefined behaviour sanitizers" OFF)
if(SKDAW_SANITIZE)
    foreach(t daw_song daw_dock daw_ui SkDaw SongTest SessionTest UiTest ProjectTest DockTest)
        target_compile_options(${t} PRIVATE -fsanitize=address,undefined -fno-sanitize=vptr -g1)
        target_link_options(${t} PUBLIC -fsanitize=address,undefined)
    endforeach()
endif()

if(MSVC)
    target_compile_options(daw_engine PRIVATE /bigobj /MP /utf-8)
    target_compile_options(daw_ui PRIVATE /W4 /bigobj /MP /utf-8)
    foreach(t daw_song daw_dock SongTest PatternTest EngineTest DawPrototype SkDaw DockTest SessionTest UiTest ProjectTest)
        target_compile_options(${t} PRIVATE /W4 /bigobj /utf-8)
    endforeach()
endif()

enable_testing()
add_test(NAME DockTest COMMAND DockTest)
add_test(NAME SongTest COMMAND SongTest)
add_test(NAME PatternTest COMMAND PatternTest)
add_test(NAME EngineTest COMMAND EngineTest)
add_test(NAME SessionTest COMMAND SessionTest)
add_test(NAME UiTest COMMAND UiTest)
add_test(NAME ProjectTest COMMAND ProjectTest)
