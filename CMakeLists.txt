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
include(FetchContent)
FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG f01dd340875e9858201327f703ea0ecea26a1623)
FetchContent_Declare(tracktion
    GIT_REPOSITORY https://github.com/Tracktion/tracktion_engine.git
    GIT_TAG f222a3b23ccf4d3ffd4abe1c5eea9ae5e75b76d2
    GIT_SUBMODULES ""
    SOURCE_SUBDIR modules)
FetchContent_MakeAvailable(juce tracktion)

# JUCE modules are compiled as part of whatever links them. Collecting them in one
# static library means the app and the tests share a single, slow engine build.
add_library(daw_engine STATIC src/song/SongCompiler.cpp)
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

juce_add_console_app(PatternTest PRODUCT_NAME "PatternTest")
target_sources(PatternTest PRIVATE tests/PatternTest.cpp)
target_link_libraries(PatternTest PRIVATE daw_engine)


juce_add_gui_app(DawPrototype PRODUCT_NAME "DawPrototype")
target_sources(DawPrototype PRIVATE
    src/app/Main.cpp
    src/app/PatternPage.cpp
    src/app/TimelinePage.cpp)
target_link_libraries(DawPrototype PRIVATE daw_engine)

if(MSVC)
    target_compile_options(daw_engine PRIVATE /bigobj /MP /utf-8)
    foreach(t PatternTest DawPrototype)
        target_compile_options(${t} PRIVATE /W4 /bigobj /utf-8)
    endforeach()
endif()

enable_testing()
add_test(NAME PatternTest COMMAND PatternTest)
