cmake_minimum_required(VERSION 3.22)
project(OnwardStudy VERSION 0.4.614 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_subdirectory("${JUCE_DIR}" juce EXCLUDE_FROM_ALL)
juce_add_plugin(Study PRODUCT_NAME "Onward" COMPANY_NAME "Chicken Chukka"
    BUILD_VERSION "${PROJECT_VERSION}" FORMATS AU
    BUNDLE_ID "local.chickenchukka.onward.dual.au" PLUGIN_CODE OwD2
    AU_EXPORT_PREFIX OnwardDualAU AU_MAIN_TYPE kAudioUnitType_MusicEffect
    PLUGIN_MANUFACTURER_CODE ChCk IS_SYNTH FALSE IS_MIDI_EFFECT FALSE
    NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(Study PRIVATE panel/Processor.cpp)
target_include_directories(Study PRIVATE include)
target_compile_definitions(Study PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_compile_options(Study PRIVATE -ffp-contract=off -fno-fast-math)
target_link_libraries(Study PRIVATE juce::juce_audio_utils)
