cmake_minimum_required(VERSION 3.22)

if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()
# The macOS SDK's C++ library supports macOS 11 and later. This also raises an older value
# left in an existing build folder.
if(APPLE AND (NOT CMAKE_OSX_DEPLOYMENT_TARGET OR CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 11.0))
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

project(Quickchop VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Link the C++ runtime statically, so the Windows build needs no Visual C++ redistributable.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# JUCE: use a local checkout if you point JUCE_DIR at one, otherwise download 8.0.17.
#   cmake -B build -DJUCE_DIR=/path/to/JUCE
set(JUCE_DIR "" CACHE PATH "Path to an existing JUCE checkout (optional)")
if(JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory(${JUCE_DIR} JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.17-security
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

option(COPY_PLUGIN_AFTER_BUILD "Copy the plugin to the plug-in folder after building" ON)

set(QUICKCHOP_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND QUICKCHOP_FORMATS AU)
endif()

juce_add_plugin(Quickchop
    COMPANY_NAME "Blind Producers"
    BUNDLE_ID com.blindproducers.quickchop
    PLUGIN_MANUFACTURER_CODE Alss
    PLUGIN_CODE Qchp
    FORMATS ${QUICKCHOP_FORMATS}
    PRODUCT_NAME "Quickchop"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD ${COPY_PLUGIN_AFTER_BUILD})

target_sources(Quickchop PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/Mangle.cpp
    Source/Mangle.h
    Source/SampleData.h
    Source/SeededRandom.h
    Source/Groove.cpp
    Source/Groove.h
    Source/StepEditor.cpp
    Source/StepEditor.h
    Source/GlobalEffects.cpp
    Source/GlobalEffects.h
    Source/Stretch.cpp
    Source/Stretch.h
    Source/Export.cpp
    Source/FileClipboard.h)

# Putting a file on the clipboard takes Objective-C on macOS.
if(APPLE)
    set(QUICKCHOP_CLIPBOARD_SOURCE Source/FileClipboard.mm)
else()
    set(QUICKCHOP_CLIPBOARD_SOURCE Source/FileClipboard.cpp)
endif()
target_sources(Quickchop PRIVATE ${QUICKCHOP_CLIPBOARD_SOURCE})

# Signalsmith Stretch and Signalsmith Linear (MIT, header only), copied into ThirdParty.
target_include_directories(Quickchop SYSTEM PRIVATE ThirdParty)

target_compile_definitions(Quickchop PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_ACCESSIBILITY=1)

target_link_libraries(Quickchop
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Headless test (optional): cmake -DQUICKCHOP_BUILD_TESTS=ON
option(QUICKCHOP_BUILD_TESTS "Build the headless render test" OFF)
if(QUICKCHOP_BUILD_TESTS)
    juce_add_console_app(QuickchopTest PRODUCT_NAME "QuickchopTest")
    target_sources(QuickchopTest PRIVATE
        Tests/RenderTest.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/Mangle.cpp
        Source/Groove.cpp
        Source/StepEditor.cpp
        Source/GlobalEffects.cpp
        Source/Stretch.cpp
        Source/Export.cpp
        ${QUICKCHOP_CLIPBOARD_SOURCE})
    target_include_directories(QuickchopTest PRIVATE Source)
    target_include_directories(QuickchopTest SYSTEM PRIVATE ThirdParty)
    target_compile_definitions(QuickchopTest PRIVATE
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
    target_link_libraries(QuickchopTest PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
    enable_testing()
    add_test(NAME QuickchopTest COMMAND QuickchopTest)
endif()
