#include "Parameters.h"

namespace PkParams
{
namespace
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
    using TextFn = std::function<juce::String (float)>;

    void addFloat (Layout& l, const char* id, const juce::String& name, float lo, float hi, float def, TextFn text)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (lo, hi, 0.0f), def,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
    }
    void addChoice (Layout& l, const char* id, const juce::String& name, const juce::StringArray& items, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    }
    void addBool (Layout& l, const char* id, const juce::String& name, bool def)
    {
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    }
    float valueOf (const std::atomic<float>* a, float otherwise) { return a != nullptr ? a->load (std::memory_order_relaxed) : otherwise; }
    bool isOn (const std::atomic<float>* a) { return valueOf (a, 0.0f) > 0.5f; }
}

juce::String levelText (float v, float unity)
{
    const float db = pk::gainDb (v, unity);
    if (db <= -99.5f) return "-inf dB";
    if (std::fabs (db) < 0.05f) return "0.0 dB";
    // (juce::String takes "0 decimals" to mean "as many as there are", so whole numbers go through roundToInt)
    return (db > 0.0f ? "+" : "") + (std::fabs (db) < 9.95f ? juce::String (db, 1) : juce::String (juce::roundToInt (db))) + " dB";
}
juce::String percentText (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
juce::String signedText (float v)
{
    const int p = juce::roundToInt (v * 100.0f);
    return (p > 0 ? "+" : "") + juce::String (p) + "%";
}
juce::String plexusText (float v) { return percentText (v) + " echo"; }
juce::String sizeText (float v, float plexusKnob, bool sync, double bpm)
{
    if (sync) return pk::kNoteNames[pk::noteIndexUsed (v, bpm)];
    char buf[32];
    pk::formatSeconds (pk::sizeSeconds ((double) plexusKnob, (double) v), buf, (int) sizeof (buf));
    return buf;
}
juce::String decayText (float v, float plexusKnob, double sizeUsed, bool sync)
{
    if (v >= pk::kBeyondFrom) return "beyond";
    if (v >= pk::kEndlessFrom) return "endless";
    const double s = 1.0 / std::max (1.0e-6, pk::decayRate (v, pk::sizeSeconds ((double) plexusKnob, sizeUsed, sync ? 1.0 : 0.0), plexusKnob));
    if (s >= 99.5) return "99+ s";
    if (s >= 9.95) return juce::String (juce::roundToInt (s)) + " s";
    if (s >= 0.9995) return juce::String (s, 1) + " s";
    return juce::String (juce::roundToInt (s * 1000.0)) + " ms";
}
juce::String colorText (float v)
{
    const int d = juce::roundToInt (pk::darker (v) * 100.0f), b = juce::roundToInt (pk::brighter (v) * 100.0f);
    return d > 0 ? juce::String (d) + "% darker" : (b > 0 ? juce::String (b) + "% brighter" : juce::String ("neutral"));
}
juce::String msText (float ms)
{
    if (ms >= 999.5f) return juce::String (ms / 1000.0f, 2) + " s";
    return (ms < 9.95f ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms";
}
juce::String rateText (float v, bool sync)
{
    if (sync) return pk::kDivisionNames[pk::divisionIndex (v)];
    const float hz = pk::lfoHz (v);
    return juce::String (hz, hz < 0.995f ? 2 : 1) + " Hz";
}
juce::String followGainText (float v)
{
    const int db = juce::roundToInt (pk::followGainDb (v));
    return (db > 0 ? "+" : "") + juce::String (db) + " dB";
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout (std::shared_ptr<ReadoutContext> ctx)
{
    Layout l;
    const pk::Params d;
    const juce::StringArray sources { "Off", "LFO 1", "LFO 2", "Follower" };
    const juce::StringArray shapes { "Sine", "Triangle", "Saw up", "Saw down", "Square", "Random steps", "Random smooth" };

    addFloat (l, level, "Level", 0.0f, 1.0f, d.level, [] (float v) { return levelText (v, pk::kLevelUnity); });
    addFloat (l, mix, "Mix", 0.0f, 1.0f, d.mix, percentText);
    addFloat (l, couple, "Couple", 0.0f, 1.0f, d.couple, percentText);
    addFloat (l, plexus, "Plexus", 0.0f, 1.0f, d.plexus, plexusText);
    addFloat (l, size, "Size", 0.0f, 1.0f, d.size, [ctx] (float v) { return sizeText (v, valueOf (ctx->plexus, 0.5f), isOn (ctx->sizeSync), ctx->bpm.load()); });
    addFloat (l, diffuse, "Diffuse", 0.0f, 1.0f, d.diffuse, percentText);
    addFloat (l, decay, "Decay", 0.0f, 1.0f, d.decay, [ctx] (float v)
    {
        return decayText (v, valueOf (ctx->plexus, 0.5f), pk::sizeUsed (valueOf (ctx->size, 0.5f), isOn (ctx->sizeSync), ctx->bpm.load()), isOn (ctx->sizeSync));
    });
    addFloat (l, color, "Color", 0.0f, 1.0f, d.color, colorText);
    addFloat (l, out, "Out", 0.0f, 1.0f, d.out, [] (float v) { return levelText (v, pk::kOutUnity); });
    addBool (l, sizeSync, "Size Sync", d.sizeSync);
    addChoice (l, skewMode, "Skew", { "Off", "Opposite", "Together" }, d.skewMode);
    addFloat (l, skewPlexus, "Skew Plexus", -0.5f, 0.5f, d.skewPlexus, signedText);
    addFloat (l, skewSize, "Skew Size", -0.5f, 0.5f, d.skewSize, signedText);
    addFloat (l, skewColor, "Skew Color", -0.5f, 0.5f, d.skewColor, signedText);
    addBool (l, send, "Send", d.send);
    addBool (l, sendPattern, "Send Pattern", d.pattern);
    {
        juce::StringArray lengths;
        for (const char* n : pk::kStepNames) lengths.add (n);
        addChoice (l, sendLength, "Send Step Length", lengths, d.stepLength);
    }
    for (int i = 0; i < pk::kSteps; ++i) addBool (l, step[i], "Send Step " + juce::String (i + 1), d.step[i]);
    for (int k = 0; k < 2; ++k)
    {
        const juce::String n = "LFO " + juce::String (k + 1) + " ";
        addFloat (l, lfoRate[k], n + "Rate", 0.0f, 1.0f, d.lfoRate[k], [ctx, k] (float v) { return rateText (v, isOn (ctx->lfoSync[k])); });
        addChoice (l, lfoShape[k], n + "Shape", shapes, d.lfoShape[k]);
        addBool (l, lfoSync[k], n + "Sync", d.lfoSync[k]);
    }
    addFloat (l, followGain, "Follower Gain", 0.0f, 1.0f, d.followGain, followGainText);
    addFloat (l, followSpeed, "Follower Speed", 0.0f, 1.0f, d.followSpeed, [] (float v) { return msText (pk::followMs (v)); });
    const char* const names[pk::kNumTargets] = { "Plexus", "Size", "Diffuse", "Decay", "Color", "Couple", "Mix" };
    for (int t = 0; t < pk::kNumTargets; ++t)
    {
        addChoice (l, moveSource[t], juce::String (names[t]) + " Move Source", sources, d.source[t]);
        addFloat (l, moveAmount[t], juce::String (names[t]) + " Move", -1.0f, 1.0f, d.move[t], signedText);
    }
    return l;
}
}
