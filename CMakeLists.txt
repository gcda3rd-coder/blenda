# SPDX-License-Identifier: AGPL-3.0-or-later
cmake_minimum_required(VERSION 3.22)
project(Blenda VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BLENDA_BUILD_TESTS "Build unit tests" ON)
option(BLENDA_BUILD_TOOLS "Build developer tools (offline renderer)" ON)

if(MSVC)
    set(BLENDA_WARNINGS /W4 /permissive-)
else()
    set(BLENDA_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion -Wdouble-promotion)
endif()

add_library(blenda_core STATIC
    Core/src/Params.cpp
    Core/src/Effects.cpp
    Core/src/Voice.cpp
    Core/src/Layer.cpp
    Core/src/Synth.cpp
    Core/src/Engines.cpp
    Core/src/SampleBank.cpp
    Core/src/Preset.cpp)
target_include_directories(blenda_core PUBLIC Core/include)
target_compile_options(blenda_core PRIVATE ${BLENDA_WARNINGS})

if(BLENDA_BUILD_TESTS)
    add_executable(blenda_tests Tests/TestMain.cpp Tests/test_dsp.cpp Tests/test_synth.cpp Tests/test_engines.cpp Tests/test_library.cpp)
    target_include_directories(blenda_tests PRIVATE Tests)
    target_link_libraries(blenda_tests PRIVATE blenda_core)
    target_compile_options(blenda_tests PRIVATE ${BLENDA_WARNINGS} $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-double-promotion>)
    enable_testing()
    add_test(NAME blenda_tests COMMAND blenda_tests)
endif()

if(BLENDA_BUILD_TOOLS)
    add_executable(blenda_render Tools/render.cpp)
    target_link_libraries(blenda_render PRIVATE blenda_core)
    target_compile_options(blenda_render PRIVATE ${BLENDA_WARNINGS})
endif()

option(BLENDA_BUILD_DESKTOP "Build the VST3/AU/Standalone plugin (JUCE)" OFF)
if(BLENDA_BUILD_DESKTOP)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set_target_properties(blenda_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
    add_subdirectory(Desktop)
endif()
