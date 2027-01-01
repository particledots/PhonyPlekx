# The Phony Plekx plugin wrapper: what Logic sees (AU, and VST3), the controls and the panel.
# The sound itself lives in ../engine.
#
# The identifiers below were chosen once, for the first build (0.1.0), and must never change (Logic finds saved projects'
# plugins by them). Plugin code Phpx is used by no other particledots plugin (checked against every repo, 2026-12-31).
# PRODUCT_NAME is the file name (PhonyPlekx.component / .vst3); PLUGIN_NAME is the name Logic shows.

juce_add_plugin(PhonyPlekx
    COMPANY_NAME                "particledots"
    BUNDLE_ID                   com.particledots.phonyplekx
    PLUGIN_MANUFACTURER_CODE    Pdot
    PLUGIN_CODE                 Phpx
    FORMATS                     AU VST3
    PRODUCT_NAME                "PhonyPlekx"
    PLUGIN_NAME                 "Phony Plekx"
    DESCRIPTION                 "A stereo space between a reverb and a multi-tap echo (inspired by the Make Noise soundhack Plexiphon, not affiliated)"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Reverb
    AU_MAIN_TYPE                kAudioUnitType_Effect
)

target_sources(PhonyPlekx PRIVATE
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/Controls.h
    Source/Controls.cpp
    Source/Style.h
)

target_compile_definitions(PhonyPlekx PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(PhonyPlekx
    PRIVATE
        phonyplekx_engine
        PhonyPlekxFonts
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
