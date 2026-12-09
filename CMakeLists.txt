cmake_minimum_required(VERSION 3.22)
project(MegaDelay VERSION 1.7.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/utf-8 /EHsc)
endif()

if(DEFINED JUCE_DIR)
    add_subdirectory("${JUCE_DIR}" JUCE EXCLUDE_FROM_ALL)
else()
    add_subdirectory("$ENV{HOME}/JUCE" JUCE EXCLUDE_FROM_ALL)
endif()

set(MEGADELAY_STAMP_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/MegaDelayBuildStamp.h")
add_custom_target(MegaDelayBuildStamp ALL
    COMMAND "${CMAKE_COMMAND}" "-DSTAMP_HEADER=${MEGADELAY_STAMP_HEADER}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateBuildStamp.cmake"
    BYPRODUCTS "${MEGADELAY_STAMP_HEADER}"
    COMMENT "Updating build timestamp"
    VERBATIM
)

juce_add_plugin(MegaDelay
    PLUGIN_NAME "MegaDelay MD-1"
    PRODUCT_NAME "MegaDelay MD-1"
    PLUGIN_MANUFACTURER_CODE Cwma
    PLUGIN_CODE Mdly
    DESCRIPTION "MegaDelay MD-1 - Multi-tap delay with per-tap VST3/AU hosting"
    COMPANY_NAME "CWMFX"
    COMPANY_WEBSITE "https://megadelay.com"
    BUNDLE_ID "com.cwmoriarty.MegaDelay"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Delay
    AU_MAIN_TYPE kAudioUnitType_Effect
    PLUGINHOST_AU TRUE
    VST3_AUTO_MANIFEST TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "MegaDelay uses audio input to process live audio."
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    FORMATS VST3 AU Standalone
)

target_sources(MegaDelay PRIVATE
    src/PluginHostSlot.cpp
    src/DelayEngine.cpp
    src/DelayEngineRoutingAndTaps.cpp
    src/DelayEngineSafety.cpp
    src/ZoneCLabDsp.cpp
    src/PedalRigs.cpp
    src/PluginProcessor.cpp
    src/PluginProcessorParams.cpp
    src/PluginProcessorPresets.cpp
    src/MultitapTimeline.cpp
    src/RoutingDiagram.cpp
    src/EditorLookAndFeel.cpp
    src/EditorTapStrip.cpp
    src/EditorCallouts.cpp
    src/EditorMidiMapCallout.cpp
    src/EditorPresetBrowser.cpp
    src/EditorFaceplate.cpp
    src/EditorPluginManager.cpp
    src/PluginEditor.cpp
)

target_include_directories(MegaDelay PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)
add_dependencies(MegaDelay MegaDelayBuildStamp)

target_compile_definitions(MegaDelay PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(MegaDelay PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

juce_add_console_app(MegaDelayTests PRODUCT_NAME "MegaDelayTests")
target_sources(MegaDelayTests PRIVATE src/Tests.cpp)
target_include_directories(MegaDelayTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(MegaDelayTests PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)
target_link_libraries(MegaDelayTests PRIVATE
    MegaDelay
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
)
if(MSVC)
    target_link_options(MegaDelayTests PRIVATE /STACK:8388608)
endif()
