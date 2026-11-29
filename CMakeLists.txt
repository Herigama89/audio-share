cmake_minimum_required(VERSION 3.22)
project(MultiMasterComp VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

# JUCE: use a local checkout if JUCE_DIR is given, otherwise download it.
if(DEFINED JUCE_DIR)
  add_subdirectory(${JUCE_DIR} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(MultiMasterComp
  COMPANY_NAME "Audio Tech"
  BUNDLE_ID "com.audiotech.multimastercomp"
  PLUGIN_MANUFACTURER_CODE Atch
  PLUGIN_CODE Mmcp
  FORMATS AU VST3 Standalone
  PRODUCT_NAME "Multi Master Comp"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD TRUE
  AU_MAIN_TYPE kAudioUnitType_Effect
  VST3_CATEGORIES Fx Dynamics)

juce_generate_juce_header(MultiMasterComp)

file(GLOB MMC_RESOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/*.png ${CMAKE_CURRENT_SOURCE_DIR}/Resources/*.ttf)
juce_add_binary_data(MMCBinaryData SOURCES ${MMC_RESOURCES})

target_sources(MultiMasterComp PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp)

target_compile_definitions(MultiMasterComp PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MultiMasterComp
  PRIVATE MMCBinaryData juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# DSP tests (no JUCE): compare the SSL engine with the measured UADx bounces.
add_executable(mmc_test_ssl tests/test_ssl.cpp)
add_executable(mmc_test_xover tests/test_xover.cpp)
add_executable(mmc_test_meters tests/test_meters.cpp)
