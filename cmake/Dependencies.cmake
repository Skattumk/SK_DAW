# Pinned to exact commits, with our own patches. GitHub Actions keeps a copy for as long as this file and the patches are the same.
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
    COMMAND ${CMAKE_COMMAND}
        -DPATCH=${CMAKE_SOURCE_DIR}/patches/tracktion-keep-user-value.patch
        -P ${CMAKE_SOURCE_DIR}/cmake/ApplyPatch.cmake
    SOURCE_SUBDIR modules)
FetchContent_MakeAvailable(juce tracktion)
