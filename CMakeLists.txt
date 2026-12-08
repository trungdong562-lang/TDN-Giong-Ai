cmake_minimum_required(VERSION 3.22)
project(GiongAI VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(DEFINED JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} juce)
else()
  include(FetchContent)
  FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(GiongAI
  PRODUCT_NAME "TDN Giong Ai"
  COMPANY_NAME "TDN"
  PLUGIN_MANUFACTURER_CODE Tdns
  PLUGIN_CODE Gnai
  FORMATS VST3
  VST3_CATEGORIES Fx "Pitch Shift"
  COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(GiongAI PRIVATE Source/Plugin.cpp)
target_compile_definitions(GiongAI PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XRENDER=0 JUCE_USE_XSHM=0)
target_link_libraries(GiongAI
  PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
