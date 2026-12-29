cmake_minimum_required(VERSION 3.22)
# macOS: binario universal (Apple Silicon + Intel) y macOS 10.15 como minimo (hay que fijarlo antes de project())
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Version minima de macOS")
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Arquitecturas de macOS")
endif()
project(HardKick VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8 /bigobj)
endif()

# JUCE: usa ./JUCE (o -DJUCE_PATH=...) y si no existe lo descarga.
set(JUCE_PATH "" CACHE PATH "Ruta local a JUCE")
if(JUCE_PATH AND EXISTS "${JUCE_PATH}/CMakeLists.txt")
  add_subdirectory(${JUCE_PATH} JUCE)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
  add_subdirectory(JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW ON)
  FetchContent_MakeAvailable(JUCE)
endif()

set(HK_CORE_SOURCES
  Source/DSP/Engine.cpp
  Source/FX/FxChain.cpp
  Source/PluginProcessor.cpp)

# Formatos: VST3 + Standalone en todas partes; en macOS ademas Audio Unit (Logic, GarageBand, Ableton...)
set(HK_FORMATS VST3 Standalone)
if(APPLE)
  set(HK_FORMATS VST3 AU Standalone)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Source/UI/PluginEditor.cpp")
  set(HK_UI_SOURCES
    Source/UI/PluginEditor.cpp)

  juce_add_plugin(HardKick
    COMPANY_NAME "llisomusic"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/installer/assets/logo.png"
    PLUGIN_MANUFACTURER_CODE Hkdv
    PLUGIN_CODE Hk01
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS ${HK_FORMATS}
    PRODUCT_NAME "GetAKick")

  target_sources(HardKick PRIVATE ${HK_CORE_SOURCES} ${HK_UI_SOURCES})
  target_include_directories(HardKick PRIVATE Source)
  target_compile_definitions(HardKick PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(HardKick
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
endif()

# Test offline (sin GUI): renderiza un kick y comprueba el audio
juce_add_console_app(HardKickTest PRODUCT_NAME "HardKickTest")
target_sources(HardKickTest PRIVATE Tests/OfflineTest.cpp ${HK_CORE_SOURCES})
target_include_directories(HardKickTest PRIVATE Source)
target_compile_definitions(HardKickTest PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HK_NO_EDITOR=1)
target_link_libraries(HardKickTest PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
