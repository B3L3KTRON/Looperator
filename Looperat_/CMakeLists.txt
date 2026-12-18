cmake_minimum_required(VERSION 3.22)

# Universal binary (Apple Silicon + Intel) by default on macOS
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")

project(Looperat VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Dependencies: JUCE 8 + Ableton Link.
# Either point to local checkouts (-DLOOPERAT_JUCE_DIR=... -DLOOPERAT_LINK_DIR=...)
# or let CMake download them automatically.
# ---------------------------------------------------------------------------
include(FetchContent)
set(LOOPERAT_JUCE_DIR "" CACHE PATH "Local JUCE checkout (optional)")
set(LOOPERAT_LINK_DIR "" CACHE PATH "Local Ableton Link checkout (optional)")

if(LOOPERAT_JUCE_DIR)
    add_subdirectory(${LOOPERAT_JUCE_DIR} ${CMAKE_BINARY_DIR}/juce EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

if(LOOPERAT_LINK_DIR)
    set(_link_dir ${LOOPERAT_LINK_DIR})
else()
    # SOURCE_SUBDIR points nowhere on purpose: we only need the headers,
    # not Link's own examples/tests.
    FetchContent_Declare(abletonlink
        GIT_REPOSITORY https://github.com/Ableton/link.git
        GIT_TAG Link-4.1.1
        GIT_SHALLOW TRUE
        GIT_SUBMODULES_RECURSE TRUE
        SOURCE_SUBDIR do-not-add)
    FetchContent_MakeAvailable(abletonlink)
    set(_link_dir ${abletonlink_SOURCE_DIR})
endif()
include(${_link_dir}/AbletonLinkConfig.cmake)

# ---------------------------------------------------------------------------
# Engine sources (no GUI) – compiled into the app and the test runner
# ---------------------------------------------------------------------------
set(LOOPERAT_ENGINE_SOURCES
    Source/Engine/Params.cpp
    Source/Engine/LoopData.cpp
    Source/Engine/LoopChannel.cpp
    Source/Engine/Effects.cpp
    Source/Engine/DrumSeq.cpp
    Source/Engine/Clock.cpp
    Source/Engine/Engine.cpp
    Source/Control/MidiMap.cpp
    Source/Control/OscControl.cpp
    Source/Control/Apc40.cpp
    Source/Control/SceneStore.cpp)

function(looperat_configure target)
    target_include_directories(${target} PRIVATE Source)
    target_compile_definitions(${target} PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="Looperat"
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
    target_link_libraries(${target} PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_osc
        juce::juce_gui_extra
        Ableton::Link
        juce::juce_recommended_config_flags)
endfunction()

# ---------------------------------------------------------------------------
# The app
# ---------------------------------------------------------------------------
juce_add_gui_app(Looperat
    PRODUCT_NAME "Looperat"
    COMPANY_NAME "Looperat"
    BUNDLE_ID "de.looperat.app"
    VERSION ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Looperat nimmt Audio-Eingänge live in Loop-Kanäle auf."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input
    PLIST_TO_MERGE "<plist><dict><key>NSLocalNetworkUsageDescription</key><string>Looperat nutzt das lokale Netzwerk für Ableton Link und OSC-Steuerung (TouchOSC, Lemur).</string><key>NSBonjourServices</key><array><string>_osc._udp</string></array></dict></plist>")

target_sources(Looperat PRIVATE
    ${LOOPERAT_ENGINE_SOURCES}
    Source/Main.cpp
    Source/UI/LookAndFeel.cpp
    Source/UI/Widgets.cpp
    Source/UI/Classic.cpp
    Source/UI/ChannelStrip.cpp
    Source/UI/MainComponent.cpp
    Source/UI/SettingsPanel.cpp
    Source/UI/ControllerWizard.cpp
    Source/UI/CompressorPanel.cpp
    Source/UI/LimiterPanel.cpp)

looperat_configure(Looperat)
target_link_libraries(Looperat PRIVATE juce::juce_recommended_lto_flags)

# ---------------------------------------------------------------------------
# Headless tests (offline rendering of the engine)
# ---------------------------------------------------------------------------
option(LOOPERAT_BUILD_TESTS "Build headless engine tests" ON)
if(LOOPERAT_BUILD_TESTS)
    juce_add_console_app(LooperatTests PRODUCT_NAME "LooperatTests")
    target_sources(LooperatTests PRIVATE ${LOOPERAT_ENGINE_SOURCES} Tests/EngineTests.cpp)
    looperat_configure(LooperatTests)
    target_compile_definitions(LooperatTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
endif()
