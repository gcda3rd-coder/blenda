# SPDX-License-Identifier: AGPL-3.0-or-later
# Blenda desktop edition: VST3 (and AU on macOS, plus a standalone app). JUCE 9 under its AGPLv3 licence option.
#   cmake -S . -B build -DBLENDA_BUILD_DESKTOP=ON                          (downloads JUCE 9.0.7)
#   cmake -S . -B build -DBLENDA_BUILD_DESKTOP=ON -DBLENDA_JUCE_DIR=/path/to/JUCE

if(BLENDA_JUCE_DIR)
    add_subdirectory(${BLENDA_JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(BLENDA_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND BLENDA_FORMATS AU)
endif()

# factory presets and instrument art, compiled into the plugin
file(GLOB_RECURSE BLENDA_PRESET_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Presets/*.json)
file(GLOB BLENDA_ART_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/Assets/instruments/ui/*.png)
juce_add_binary_data(blenda_data NAMESPACE BlendaData SOURCES ${BLENDA_PRESET_FILES} ${BLENDA_ART_FILES})

juce_add_plugin(Blenda
    COMPANY_NAME "Blenda"
    PLUGIN_MANUFACTURER_CODE Blnd
    PLUGIN_CODE Bln1
    PRODUCT_NAME "Blenda"
    BUNDLE_ID "org.blenda.synth"
    VERSION 0.12.2
    FORMATS ${BLENDA_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)

set(BLENDA_DESKTOP_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/BlendaParameter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PresetLibrary.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginHost.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginEditor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/Controls.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/Panels.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/Pages.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/HostUi.cpp)

set(BLENDA_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0 JUCE_PLUGINHOST_VST3=1)   # hosts your VST3 instruments in layers
if(APPLE)
    list(APPEND BLENDA_DEFS JUCE_PLUGINHOST_AU=1)
endif()
target_sources(Blenda PRIVATE ${BLENDA_DESKTOP_SOURCES})
target_include_directories(Blenda PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_compile_definitions(Blenda PUBLIC ${BLENDA_DEFS})
target_link_libraries(Blenda PRIVATE blenda_core blenda_data
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_basics
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# plugin tests: processor and editor in a console app (the editor needs a display: xvfb-run on Linux CI)
juce_add_console_app(blenda_plugin_tests PRODUCT_NAME "blenda_plugin_tests")
target_sources(blenda_plugin_tests PRIVATE ${BLENDA_DESKTOP_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/Tests/PluginTests.cpp)
target_include_directories(blenda_plugin_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_compile_definitions(blenda_plugin_tests PRIVATE ${BLENDA_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(blenda_plugin_tests PRIVATE blenda_core blenda_data
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# host check: loads the built VST3 the way a DAW does
juce_add_console_app(blenda_host_check PRODUCT_NAME "blenda_host_check")
target_sources(blenda_host_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Tests/HostCheck.cpp)
target_compile_definitions(blenda_host_check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(blenda_host_check PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# a tiny VST3 instrument for testing Blenda's plugin hosting (not installed or shipped)
juce_add_plugin(BlendaTestTone
    COMPANY_NAME "Blenda Tests"
    PLUGIN_MANUFACTURER_CODE Blnt
    PLUGIN_CODE Btt1
    PRODUCT_NAME "Blenda Test Tone"
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument)
target_sources(BlendaTestTone PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Tests/TestTone/TestTone.cpp)
target_compile_definitions(BlendaTestTone PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(BlendaTestTone PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
add_dependencies(blenda_plugin_tests BlendaTestTone_VST3)
target_compile_definitions(blenda_plugin_tests PRIVATE
    BLENDA_TEST_TONE_VST3="${CMAKE_CURRENT_BINARY_DIR}/BlendaTestTone_artefacts/$<CONFIG>/VST3/Blenda Test Tone.vst3")
