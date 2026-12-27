cmake_minimum_required(VERSION 3.22)
project(GHum VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static runtime: the plugin loads in hosts without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(GHUM_JUCE_PATH "$ENV{USERPROFILE}/JUCE" CACHE PATH "Path to a JUCE 9 checkout")
if(NOT EXISTS "${GHUM_JUCE_PATH}/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found at ${GHUM_JUCE_PATH}. Pass -DGHUM_JUCE_PATH=<JUCE folder>.")
endif()
add_subdirectory("${GHUM_JUCE_PATH}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)

set(GHUM_SOURCES
  source/Params.cpp
  source/Hum.cpp
  source/AiCli.cpp
  source/HumSession.cpp
  source/PluginProcessor.cpp
  source/PluginEditor.cpp)

set(GHUM_DEFINITIONS
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0)

juce_add_plugin(GHum
  PRODUCT_NAME "G-Hum"
  COMPANY_NAME "G-Hum"
  BUNDLE_ID com.ghum.synth
  PLUGIN_MANUFACTURER_CODE Ghum
  PLUGIN_CODE Gh01
  FORMATS VST3 Standalone
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  VST3_CATEGORIES Instrument Synth
  COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(GHum PRIVATE ${GHUM_SOURCES})
target_compile_definitions(GHum PUBLIC ${GHUM_DEFINITIONS})
target_link_libraries(GHum
  PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

juce_add_console_app(GHumTests PRODUCT_NAME "GHumTests")
target_sources(GHumTests PRIVATE ${GHUM_SOURCES} tests/Tests.cpp)
target_include_directories(GHumTests PRIVATE source)
target_compile_definitions(GHumTests PRIVATE ${GHUM_DEFINITIONS} JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(GHumTests PRIVATE
  juce::juce_audio_utils juce::juce_dsp
  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
