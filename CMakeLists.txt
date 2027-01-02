cmake_minimum_required(VERSION 3.22)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(CMAKE_HOST_APPLE AND (NOT DEFINED CMAKE_SYSTEM_NAME OR CMAKE_SYSTEM_NAME STREQUAL "Darwin"))
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target")
endif()
project(MegaDelay VERSION 2.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/utf-8 /EHsc)
endif()

option(MEGADELAY_BUILD_CLAP "Build CLAP plugin via clap-juce-extensions" ON)

if(DEFINED JUCE_DIR)
    add_subdirectory("${JUCE_DIR}" JUCE EXCLUDE_FROM_ALL)
elseif(NOT "$ENV{HOME}" STREQUAL "" AND EXISTS "$ENV{HOME}/JUCE/CMakeLists.txt")
    add_subdirectory("$ENV{HOME}/JUCE" JUCE EXCLUDE_FROM_ALL)
elseif(NOT "$ENV{USERPROFILE}" STREQUAL "" AND EXISTS "$ENV{USERPROFILE}/JUCE/CMakeLists.txt")
    add_subdirectory("$ENV{USERPROFILE}/JUCE" JUCE EXCLUDE_FROM_ALL)
else()
    add_subdirectory("$ENV{HOME}/JUCE" JUCE EXCLUDE_FROM_ALL)
endif()

if(MEGADELAY_BUILD_CLAP)
    if(DEFINED CLAP_JUCE_EXT_DIR AND EXISTS "${CLAP_JUCE_EXT_DIR}/CMakeLists.txt")
        add_subdirectory("${CLAP_JUCE_EXT_DIR}" clap-juce-extensions EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(
            clap_juce_extensions
            GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
            GIT_TAG 6da5b6dc5b3c342c99409410c2251c3f95a0b761
            GIT_SUBMODULES_RECURSE TRUE
        )
        set(CLAP_JUCE_EXTENSIONS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(clap_juce_extensions)
    endif()
endif()

set(MEGADELAY_FORMATS VST3 Standalone)
set(MEGADELAY_PLUGINHOST_AU FALSE)
if(APPLE)
    list(APPEND MEGADELAY_FORMATS AU)
    set(MEGADELAY_PLUGINHOST_AU TRUE)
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
    DESCRIPTION "MegaDelay MD-1 - Multi-tap delay with per-tap VST3/AU/CLAP hosting"
    COMPANY_NAME "CWMFX"
    COMPANY_COPYRIGHT "Copyright (c) 2025-2026 Christopher Moriarty (CWMFX)"
    COMPANY_WEBSITE "https://megadelay.com"
    COMPANY_EMAIL "support@megadelay.com"
    BUNDLE_ID "com.cwmoriarty.MegaDelay"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Delay
    AU_MAIN_TYPE kAudioUnitType_Effect
    PLUGINHOST_AU ${MEGADELAY_PLUGINHOST_AU}
    VST3_AUTO_MANIFEST TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "MegaDelay uses audio input to process live audio."
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE
    FORMATS ${MEGADELAY_FORMATS}
)

if(MEGADELAY_BUILD_CLAP)
    clap_juce_extensions_plugin(
        TARGET MegaDelay
        CLAP_ID "com.cwmoriarty.MegaDelay"
        CLAP_FEATURES audio-effect delay multi-effects stereo
        CLAP_MANUAL_URL "https://megadelay.com"
        CLAP_SUPPORT_URL "https://github.com/cwmoriarty/megadelay/issues"
        CLAP_USE_JUCE_PARAMETER_RANGES OFF
        CLAP_SUPPORTS_CUSTOM_FACTORY 1
    )
endif()

target_sources(MegaDelay PRIVATE
    src/PluginHostSlot.cpp
    src/ClapHostFormat.cpp
    src/ClapPresetDiscovery.cpp
    src/OutOfProcessScanner.cpp
    src/DelayEngine.cpp
    src/DelayEngineRoutingAndTaps.cpp
    src/DelayEngineSafety.cpp
    src/ZoneCLabDsp.cpp
    src/PedalRigs.cpp
    src/PluginProcessor.cpp
    src/PluginProcessorAudio.cpp
    src/PluginProcessorAutomation.cpp
    src/PluginProcessorParams.cpp
    src/PluginProcessorPresets.cpp
    src/MultitapTimeline.cpp
    src/RoutingDiagram.cpp
    src/EditorLookAndFeel.cpp
    src/EditorTapStrip.cpp
    src/EditorToneModView.cpp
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
    MEGADELAY_VERSION_STRING="${PROJECT_VERSION}"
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
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
if(NOT MSVC)
    # Safe IEEE-754 optimizations: keeps NaN/Inf checks (std::isfinite) intact while enabling hardware sqrt/fma/vectorization
    target_compile_options(MegaDelay PRIVATE $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-fno-math-errno -fno-trapping-math>)
    if(NOT APPLE)
        target_compile_options(MegaDelay PRIVATE $<$<CONFIG:Release>:-ffunction-sections -fdata-sections>)
    endif()
endif()

juce_add_console_app(MegaDelayScanner PRODUCT_NAME "MegaDelayScanner")
target_sources(MegaDelayScanner PRIVATE src/PluginScannerWorker.cpp)
if(MEGADELAY_BUILD_CLAP)
    target_sources(MegaDelayScanner PRIVATE src/ClapHostFormat.cpp)
    target_link_libraries(MegaDelayScanner PRIVATE clap_juce_extensions)
endif()
target_include_directories(MegaDelayScanner PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(MegaDelayScanner PRIVATE
    MEGADELAY_VERSION_STRING="${PROJECT_VERSION}"
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=$<BOOL:${MEGADELAY_PLUGINHOST_AU}>
    JUCE_PLUGINHOST_VST=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)
target_link_libraries(MegaDelayScanner PRIVATE
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
if(APPLE)
    target_link_libraries(MegaDelayScanner PRIVATE "-framework CoreAudioKit")
    target_link_options(MegaDelayScanner PRIVATE $<$<CONFIG:Release>:-Wl,-dead_strip>)
elseif(NOT MSVC)
    target_compile_options(MegaDelayScanner PRIVATE $<$<CONFIG:Release>:-ffunction-sections -fdata-sections>)
    target_link_options(MegaDelayScanner PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections>)
endif()

function(megadelay_stage_scanner target_name dest_dir_expr)
    if(TARGET ${target_name})
        add_dependencies(${target_name} MegaDelayScanner)
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${dest_dir_expr}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:MegaDelayScanner>" "${dest_dir_expr}/$<TARGET_FILE_NAME:MegaDelayScanner>"
            COMMENT "Staging MegaDelayScanner for ${target_name}"
            VERBATIM
        )
    endif()
endfunction()

megadelay_stage_scanner(MegaDelay_VST3 "$<TARGET_FILE_DIR:MegaDelay_VST3>/../Helpers")
if(APPLE)
    megadelay_stage_scanner(MegaDelay_AU "$<TARGET_FILE_DIR:MegaDelay_AU>/../Helpers")
    megadelay_stage_scanner(MegaDelay_Standalone "$<TARGET_FILE_DIR:MegaDelay_Standalone>/../Helpers")
    if(MEGADELAY_BUILD_CLAP)
        megadelay_stage_scanner(MegaDelay_CLAP "$<TARGET_FILE_DIR:MegaDelay_CLAP>/../Helpers")
    endif()
else()
    megadelay_stage_scanner(MegaDelay_Standalone "$<TARGET_FILE_DIR:MegaDelay_Standalone>")
    if(MEGADELAY_BUILD_CLAP)
        megadelay_stage_scanner(MegaDelay_CLAP "$<TARGET_FILE_DIR:MegaDelay_CLAP>")
    endif()
endif()

juce_add_console_app(MegaDelayTests PRODUCT_NAME "MegaDelayTests")
target_sources(MegaDelayTests PRIVATE
    src/tests/TestsMain.cpp
    src/tests/TestsPart1.cpp
    src/tests/TestsPart2.cpp
    src/tests/TestsPart3.cpp
)
target_include_directories(MegaDelayTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(MegaDelayTests PRIVATE
    MEGADELAY_VERSION_STRING="${PROJECT_VERSION}"
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=$<BOOL:${MEGADELAY_PLUGINHOST_AU}>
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
    target_compile_options(MegaDelayTests PRIVATE /wd4005)
    target_link_options(MegaDelayTests PRIVATE /STACK:8388608)
else()
    target_compile_options(MegaDelayTests PRIVATE -Wno-macro-redefined)
endif()
megadelay_stage_scanner(MegaDelayTests "$<TARGET_FILE_DIR:MegaDelayTests>")
