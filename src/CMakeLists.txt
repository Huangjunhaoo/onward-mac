cmake_minimum_required(VERSION 3.22)
project(OnwardMac VERSION 0.2.53 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
add_subdirectory("${JUCE_DIR}" juce)
option(ONWARD_BUILD_AU "Build the dual-engine Audio Unit" OFF)
if(ONWARD_BUILD_AU)
    set(format_args FORMATS AU
        BUNDLE_ID "local.chickenchukka.onward.dual.au" PLUGIN_CODE OwD2
        AU_EXPORT_PREFIX OnwardDualAU AU_MAIN_TYPE kAudioUnitType_MusicEffect)
else()
    set(format_args FORMATS Standalone
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/OnwardIcon.png"
        ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/OnwardIcon.png"
        BUNDLE_ID "local.chickenchukka.onward.glitch.audition.blend50" PLUGIN_CODE OwG1
        MICROPHONE_PERMISSION_ENABLED TRUE MICROPHONE_PERMISSION_TEXT "Use the selected audio input to play Onward.")
endif()
juce_add_plugin(Onward PRODUCT_NAME "Onward" COMPANY_NAME "Chicken Chukka" BUILD_VERSION "0.2.53"
    ${format_args} PLUGIN_MANUFACTURER_CODE ChCk IS_SYNTH FALSE IS_MIDI_EFFECT FALSE
    NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(Onward PRIVATE Processor.cpp)
target_compile_definitions(Onward PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(Onward PRIVATE juce::juce_audio_utils)
