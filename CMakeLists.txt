cmake_minimum_required(VERSION 3.22)
project(MdottyProEQ VERSION 1.0.0)

# This expects a "JUCE" folder INSIDE this project folder
# (the GitHub Actions workflow checks JUCE out here automatically)
add_subdirectory(JUCE JUCE)

juce_add_plugin(MdottyProEQ
    COMPANY_NAME "prodbymdotty"
    PLUGIN_MANUFACTURER_CODE Mdek
    PLUGIN_CODE Mpeq
    FORMATS VST3 Standalone
    PRODUCT_NAME "MdottyProEQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
)

target_sources(MdottyProEQ PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_compile_definitions(MdottyProEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(MdottyProEQ PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
