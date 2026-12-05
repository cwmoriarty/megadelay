cmake_minimum_required(VERSION 3.22)
project(MegaDelay VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory($ENV{HOME}/JUCE JUCE EXCLUDE_FROM_ALL)

juce_add_plugin(MegaDelay
    PLUGIN_NAME "MegaDelay"
    PRODUCT_NAME "MegaDelay"
    PLUGIN_MANUFACTURER_CODE Cwma
    PLUGIN_CODE Mdly
    DESCRIPTION "MegaDelay - 10-tap delay with per-tap VST3/AU hosting"
    COMPANY_NAME "cwmoriarty"
    COMPANY_WEBSITE "https://github.com/cwmoriarty/megadelay"
    BUNDLE_ID "com.cwmoriarty.MegaDelay"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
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
    PluginHostSlot.cpp
    DelayEngine.cpp
    PluginProcessor.cpp
    PluginEditor.cpp
)

target_include_directories(MegaDelay PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

string(TIMESTAMP MEGADELAY_BUILD_TIME "%Y%m%d-%H:%M")

target_compile_definitions(MegaDelay PRIVATE
    MEGADELAY_BUILD_TIME="${MEGADELAY_BUILD_TIME}"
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
