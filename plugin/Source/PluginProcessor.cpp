#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace PkParams;

namespace
{
    // The order of the fast-access table (the same as the control list).
    enum Slot
    {
        sLevel = 0, sMix, sCouple, sPlexus, sSize, sDiffuse, sDecay, sColor, sOut, sSizeSync,
        sSkewMode, sSkewPlexus, sSkewSize, sSkewColor, sSend, sPattern, sLength,
        sStep1, sLfo1Rate = sStep1 + pk::kSteps, sLfo1Shape, sLfo1Sync, sLfo2Rate, sLfo2Shape, sLfo2Sync,
        sFollowGain, sFollowSpeed, sMove, kSlots = sMove + 2 * pk::kNumTargets
    };
    static_assert (kSlots == kNumControls, "every control has a slot");
}

PhonyPlekxAudioProcessor::PhonyPlekxAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createLayout (readout))
{
    int i = 0;
    for (auto* base : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (base))
            if (i < kNumControls) { prm[i] = rp; p[i++] = apvts.getRawParameterValue (rp->paramID); }
    jassert (i == kNumControls);
    readout->plexus = p[sPlexus];
    readout->size = p[sSize];
    readout->sizeSync = p[sSizeSync];
    readout->lfoSync[0] = p[sLfo1Sync];
    readout->lfoSync[1] = p[sLfo2Sync];
    // So the panel shows the right numbers even before Logic starts the audio (Logic prepares it again anyway).
    engine.setParams (readParams());
    engine.prepare (48000.0);
}

pk::Params PhonyPlekxAudioProcessor::readParams() const
{
    auto v = [this] (int s) { return p[s]->load (std::memory_order_relaxed); };
    auto n = [this] (int s) { return juce::roundToInt (p[s]->load (std::memory_order_relaxed)); };
    auto b = [this] (int s) { return p[s]->load (std::memory_order_relaxed) > 0.5f; };
    pk::Params P;
    P.level = v (sLevel); P.mix = v (sMix); P.couple = v (sCouple); P.plexus = v (sPlexus); P.size = v (sSize);
    P.diffuse = v (sDiffuse); P.decay = v (sDecay); P.color = v (sColor); P.out = v (sOut); P.sizeSync = b (sSizeSync);
    P.skewMode = n (sSkewMode); P.skewPlexus = v (sSkewPlexus); P.skewSize = v (sSkewSize); P.skewColor = v (sSkewColor);
    P.send = b (sSend); P.pattern = b (sPattern); P.stepLength = n (sLength);
    for (int i = 0; i < pk::kSteps; ++i) P.step[i] = b (sStep1 + i);
    for (int k = 0; k < 2; ++k)
    {
        const int o = k * (sLfo2Rate - sLfo1Rate);
        P.lfoRate[k] = v (o + sLfo1Rate); P.lfoShape[k] = n (o + sLfo1Shape); P.lfoSync[k] = b (o + sLfo1Sync);
    }
    P.followGain = v (sFollowGain); P.followSpeed = v (sFollowSpeed);
    for (int t = 0; t < pk::kNumTargets; ++t) { P.source[t] = n (sMove + 2 * t); P.move[t] = v (sMove + 2 * t + 1); }
    return P;
}

void PhonyPlekxAudioProcessor::writeParams (const pk::Params& P)
{
    auto set = [this] (int s, float real)
    {
        auto* r = prm[s];
        const float v = r->convertTo0to1 (real);
        if (std::fabs (r->getValue() - v) > 1.0e-7f) r->setValueNotifyingHost (v);
    };
    auto setOn = [&set] (int s, bool on) { set (s, on ? 1.0f : 0.0f); };
    set (sLevel, P.level); set (sMix, P.mix); set (sCouple, P.couple); set (sPlexus, P.plexus); set (sSize, P.size);
    set (sDiffuse, P.diffuse); set (sDecay, P.decay); set (sColor, P.color); set (sOut, P.out); setOn (sSizeSync, P.sizeSync);
    set (sSkewMode, (float) P.skewMode); set (sSkewPlexus, P.skewPlexus); set (sSkewSize, P.skewSize); set (sSkewColor, P.skewColor);
    setOn (sSend, P.send); setOn (sPattern, P.pattern); set (sLength, (float) P.stepLength);
    for (int i = 0; i < pk::kSteps; ++i) setOn (sStep1 + i, P.step[i]);
    for (int k = 0; k < 2; ++k)
    {
        const int o = k * (sLfo2Rate - sLfo1Rate);
        set (o + sLfo1Rate, P.lfoRate[k]); set (o + sLfo1Shape, (float) P.lfoShape[k]); setOn (o + sLfo1Sync, P.lfoSync[k]);
    }
    set (sFollowGain, P.followGain); set (sFollowSpeed, P.followSpeed);
    for (int t = 0; t < pk::kNumTargets; ++t) { set (sMove + 2 * t, (float) P.source[t]); set (sMove + 2 * t + 1, P.move[t]); }
}

void PhonyPlekxAudioProcessor::setCurrentProgram (int index)
{
    index = juce::jlimit (0, pk::presets::kNumPresets - 1, index);
    writeParams (pk::presets::presetParams (index));
    currentPreset = index;
}

void PhonyPlekxAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.setParams (readParams());
    engine.prepare (sampleRate);
    const size_t n = (size_t) juce::jmax (samplesPerBlock, 8192);
    for (auto* v : { &inL, &inR, &outL, &outR }) v->assign (n, 0.0f);
}

void PhonyPlekxAudioProcessor::reset()
{
    engine.setParams (readParams());
    engine.reset();
}

bool PhonyPlekxAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return (in == mono && out == mono) || (in == mono && out == stereo) || (in == stereo && out == stereo);
}

void PhonyPlekxAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    engine.setParams (readParams());
    {
        // Logic's tempo and song position (120 bpm, free-running, if Logic does not say)
        double bpm = 120.0, ppq = -1.0e9;
        bool playing = false;
        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
            {
                bpm = pos->getBpm().orFallback (120.0);
                playing = pos->getIsPlaying();
                if (const auto q = pos->getPpqPosition()) ppq = *q;
            }
        engine.setTransport (bpm, playing, ppq);
        readout->bpm = (bpm > 1.0 && bpm < 2000.0) ? bpm : 120.0;
    }

    const int numIn = getMainBusNumInputChannels(), numOut = getMainBusNumOutputChannels();
    if (numIn == 0 || numOut == 0 || buffer.getNumChannels() < juce::jmax (numIn, numOut)) return;

    // The input and the output share memory, so the input is copied out first (in pieces, whatever block size comes).
    for (int done = 0; done < buffer.getNumSamples();)
    {
        const int n = juce::jmin ((int) inL.size(), buffer.getNumSamples() - done);
        if (n <= 0) return;
        juce::FloatVectorOperations::copy (inL.data(), buffer.getReadPointer (0, done), n);
        if (numIn > 1) juce::FloatVectorOperations::copy (inR.data(), buffer.getReadPointer (1, done), n);
        engine.process (inL.data(), numIn > 1 ? inR.data() : nullptr, outL.data(), outR.data(), n);
        if (numOut == 1)
        {
            auto* o = buffer.getWritePointer (0, done);
            for (int i = 0; i < n; ++i) o[i] = 0.5f * (outL[(size_t) i] + outR[(size_t) i]);
        }
        else
        {
            juce::FloatVectorOperations::copy (buffer.getWritePointer (0, done), outL.data(), n);
            juce::FloatVectorOperations::copy (buffer.getWritePointer (1, done), outR.data(), n);
        }
        done += n;
    }
}

juce::AudioProcessorEditor* PhonyPlekxAudioProcessor::createEditor()
{
    return new PhonyPlekxAudioProcessorEditor (*this);
}

void PhonyPlekxAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("zoom", zoom.load(), nullptr);
    state.setProperty ("preset", currentPreset.load(), nullptr);   // the Preset menu's entry (0 = First Load)
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        copyXmlToBinary (*xml, destData);
    }
}

void PhonyPlekxAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            const auto tree = juce::ValueTree::fromXml (*xml);
            apvts.replaceState (tree);
            if (tree.hasProperty ("zoom")) setZoom ((int) tree["zoom"]);
            currentPreset = tree.hasProperty ("preset") ? juce::jlimit (0, pk::presets::kNumPresets - 1, (int) tree["preset"]) : 0;
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PhonyPlekxAudioProcessor();
}
