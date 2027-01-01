// Every control of Phony Plekx, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists were fixed in the first build (0.1.0) and must never change.
// Saved projects and automation refer to them. If something must be added one day, add it at the END with ParameterID
// version 2.
//
// Not controls: Skew's Clear button (it sets the three skews to 0), Zoom (saved with the project), the Preset menu (Logic's
// own preset list).

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <phonyplekx/Params.h>
#include <atomic>
#include <memory>

namespace PkParams
{
    inline constexpr const char* level       = "level";
    inline constexpr const char* mix         = "mix";
    inline constexpr const char* couple      = "couple";
    inline constexpr const char* plexus      = "plexus";
    inline constexpr const char* size        = "size";
    inline constexpr const char* diffuse     = "diffuse";
    inline constexpr const char* decay       = "decay";
    inline constexpr const char* color       = "color";
    inline constexpr const char* out         = "out";
    inline constexpr const char* sizeSync    = "sizeSync";
    inline constexpr const char* skewMode    = "skewMode";        // Off / Opposite / Together
    inline constexpr const char* skewPlexus  = "skewPlexus";
    inline constexpr const char* skewSize    = "skewSize";
    inline constexpr const char* skewColor   = "skewColor";
    inline constexpr const char* send        = "send";
    inline constexpr const char* sendPattern = "sendPattern";
    inline constexpr const char* sendLength  = "sendLength";      // one step's length
    inline constexpr const char* step[pk::kSteps] = { "step1", "step2", "step3", "step4", "step5", "step6", "step7", "step8",
                                                      "step9", "step10", "step11", "step12", "step13", "step14", "step15", "step16" };
    inline constexpr const char* lfoRate[2]  = { "lfo1Rate", "lfo2Rate" };
    inline constexpr const char* lfoShape[2] = { "lfo1Shape", "lfo2Shape" };
    inline constexpr const char* lfoSync[2]  = { "lfo1Sync", "lfo2Sync" };
    inline constexpr const char* followGain  = "followGain";
    inline constexpr const char* followSpeed = "followSpeed";
    // The seven controls that can be moved, in the order of pk::Target: what moves them, and how far.
    inline constexpr const char* moveSource[pk::kNumTargets] = { "plexusSource", "sizeSource", "diffuseSource", "decaySource", "colorSource", "coupleSource", "mixSource" };
    inline constexpr const char* moveAmount[pk::kNumTargets] = { "plexusMove", "sizeMove", "diffuseMove", "decayMove", "colorMove", "coupleMove", "mixMove" };

    inline constexpr int kNumControls = 55;

    // What the read-outs need to know besides the value itself.
    struct ReadoutContext
    {
        std::atomic<float>* plexus = nullptr;
        std::atomic<float>* size = nullptr;
        std::atomic<float>* sizeSync = nullptr;
        std::atomic<float>* lfoSync[2] = {};
        std::atomic<double> bpm { 120.0 };
    };

    // The texts Logic shows (and the panel), for the knobs.
    juce::String levelText (float v, float unity);
    juce::String percentText (float v);
    juce::String signedText (float v);
    juce::String plexusText (float v);
    juce::String sizeText (float v, float plexusKnob, bool sync, double bpm);
    juce::String decayText (float v, float plexusKnob, double sizeUsed, bool sync);
    juce::String colorText (float v);
    juce::String msText (float ms);
    juce::String rateText (float v, bool sync);
    juce::String followGainText (float v);

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout (std::shared_ptr<ReadoutContext>);
}
