cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
# Windows: build the Microsoft runtime in, so nobody has to install it separately.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(FourVoice VERSION 0.8.0)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(FourVoice
  PRODUCT_NAME "Four Voice v08"
  BUNDLE_ID com.fourvoice.v08
  PLUGIN_MANUFACTURER_CODE Fvce
  PLUGIN_CODE Fv08
  FORMATS VST3 AU Standalone
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE)
target_sources(FourVoice PRIVATE Source/Plugin.cpp)
target_compile_definitions(FourVoice PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(FourVoice PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

# Optional checks:  cmake -B build -DFOURVOICE_TESTS=ON  then build and run FourVoiceTests.
option(FOURVOICE_TESTS "Build the tests" OFF)
if(FOURVOICE_TESTS)
  juce_add_console_app(FourVoiceTests PRODUCT_NAME "FourVoiceTests")
  target_sources(FourVoiceTests PRIVATE Tests/PluginTest.cpp)
  target_compile_definitions(FourVoiceTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(FourVoiceTests PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
  add_executable(EngineTest Tests/EngineTest.cpp)
endif()
