#include "PluginEditor.h"

using namespace PkStyle;
using namespace PkParams;
using Kind = PkSegments::Kind;

namespace
{
    const juce::Font& capsFont()  { static const juce::Font f = font (11.0f, false, 2.0f); return f; }
    const juce::Font& rowFont()   { static const juce::Font f = font (9.5f, true, 1.4f); return f; }
    const juce::Font& labelFont (float size)
    {
        static const juce::Font big = font (9.5f, false, 1.3f), small = font (8.5f, false, 0.8f);
        return size > 9.0f ? big : small;
    }

    // ---- layout (panel units, from the approved draft)
    constexpr float kFlow = 300.0f, kColX = 198.0f, kColStep = 104.0f;                  // the signal's line; the Network's six columns
    constexpr float kBoxX = 28.0f, kBoxY = 78.0f, kBoxW = 743.0f, kBoxH = 136.0f, kMid = 146.0f, kShapeX = 50.0f, kShapeW = 708.0f;
    constexpr float kSizeX = 812.0f, kSizeW = 158.0f, kSizeY[2] = { 86.0f, 136.0f };
    constexpr float kStepX = 414.0f, kStepStride = 35.0f, kStepY = 486.0f, kStepSize = 30.0f;
    constexpr float kLfoX[2] = { 36.0f, 226.0f }, kFollowX = 418.0f, kMoveTitleY = 583.0f, kMoveLampY = 579.6f, kMoveKnobY = 611.0f;
    constexpr float kTraceX = 543.0f, kTraceStride = 2.01f, kTraceBottom = 617.0f;
    constexpr float kLightsX = 957.0f, kLightsY = 354.0f;
    constexpr int kLights = 11;

    void line (juce::Graphics& g, std::initializer_list<juce::Point<float>> pts, float w = 0.9f, float alpha = 1.0f)
    {
        juce::Path p;
        bool first = true;
        for (auto q : pts) { if (first) p.startNewSubPath (q); else p.lineTo (q); first = false; }
        g.setColour (gold().withMultipliedAlpha (alpha));
        g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    }
    void node (juce::Graphics& g, float x, float y, float r = 2.4f)
    {
        g.setColour (panel());
        g.fillEllipse (x - r, y - r, 2.0f * r, 2.0f * r);
        g.setColour (gold());
        g.drawEllipse (x - r, y - r, 2.0f * r, 2.0f * r, 0.9f);
    }
    void box (juce::Graphics& g, float x, float y, float w, float h)
    {
        g.setColour (panel());
        g.fillRoundedRectangle (x, y, w, h, 5.0f);
        g.setColour (gold());
        g.drawRoundedRectangle (x, y, w, h, 5.0f, 0.8f);
    }
    // Level lights: 3 dB each, the top one lights at -3 dB.
    int lit (float level, int n)
    {
        const float db = 20.0f * std::log10 (std::max (1.0e-6f, level));
        return juce::jlimit (0, n, (int) std::floor (db / 3.0f) + n + 1);
    }
    void light (juce::Graphics& g, float x, float y, float w, float h, bool on)
    {
        g.setColour (on ? text().withAlpha (0.75f) : faint().withAlpha (0.5f));
        g.fillRoundedRectangle (x, y, w, h, 1.0f);
    }
    float lengthX (double seconds) { return kSizeX + kSizeW * (float) (std::log (juce::jlimit (0.006, 2.2, seconds) / 0.006) / std::log (2.2 / 0.006)); }

    // How far apart two settings are, as the echo shape sees them.
    double apart (const pk::NetworkSettings& a, const pk::NetworkSettings& b)
    {
        double d = std::fabs (a.couple - b.couple) + std::fabs (a.diffuse - b.diffuse) + std::fabs (a.decay - b.decay) + std::fabs (a.lock - b.lock);
        for (int s = 0; s < 2; ++s) d += std::fabs (a.plexus[s] - b.plexus[s]) + std::fabs (a.size[s] - b.size[s]) + std::fabs (a.color[s] - b.color[s]);
        return d;
    }
}

// ================================================================================================ the controls

const std::vector<PhonyPlekxPanel::KnobInfo>& PhonyPlekxPanel::knobInfo()
{
    static const std::vector<KnobInfo> k = []
    {
        std::vector<KnobInfo> v;
        v.push_back ({ level, 68.0f, kFlow, 24.0f, "LEVEL", false, 330.0f, 9.5f, 343.0f, 84.0f, pk::kLevelUnity });
        const struct { const char* id; const char* name; int target; float mark; } cols[] = {
            { plexus, "PLEXUS", pk::ToPlexus, -1.0f }, { size, "SIZE", pk::ToSize, -1.0f }, { diffuse, "DIFFUSE", pk::ToDiffuse, -1.0f },
            { decay, "DECAY", pk::ToDecay, pk::kEndlessFrom }, { color, "COLOR", pk::ToColor, pk::kColorNeutral }, { couple, "COUPLE", pk::ToCouple, -1.0f } };
        int i = 0;
        for (const auto& c : cols)
        {
            const float x = kColX + kColStep * (float) i;
            v.push_back ({ c.id, x, kFlow - 8.0f, i < 2 ? 27.0f : 24.0f, c.name, false, 328.0f, 9.5f, 341.0f, 88.0f, c.mark });
            v.push_back ({ moveAmount[c.target], x - 32.0f, kFlow + 73.0f, 13.0f, "", true, 0.0f, 0.0f, 397.0f, 44.0f, -1.0f });
            ++i;
        }
        v.push_back ({ mix, 848.0f, kFlow, 24.0f, "MIX", false, 330.0f, 9.5f, 343.0f, 60.0f, -1.0f });
        v.push_back ({ moveAmount[pk::ToMix], 824.0f, kFlow + 73.0f, 13.0f, "", true, 0.0f, 0.0f, 397.0f, 44.0f, -1.0f });
        v.push_back ({ out, 918.0f, kFlow, 22.0f, "OUT", false, 330.0f, 9.5f, 343.0f, 60.0f, -1.0f });
        v.push_back ({ skewPlexus, 277.0f, 482.0f, 16.0f, "PLEXUS", true, 511.0f, 8.5f, 524.0f, 40.0f, -1.0f });
        v.push_back ({ skewSize,   320.0f, 482.0f, 16.0f, "SIZE",   true, 511.0f, 8.5f, 524.0f, 40.0f, -1.0f });
        v.push_back ({ skewColor,  363.0f, 482.0f, 16.0f, "COLOR",  true, 511.0f, 8.5f, 524.0f, 40.0f, -1.0f });
        for (int n = 0; n < 2; ++n) v.push_back ({ lfoRate[n], kLfoX[n] + 17.0f, kMoveKnobY, 16.0f, "RATE", false, 640.0f, 9.5f, 653.0f, 50.0f, -1.0f });
        v.push_back ({ followGain,  440.0f, kMoveKnobY, 16.0f, "GAIN",  false, 640.0f, 9.5f, 653.0f, 52.0f, -1.0f });
        v.push_back ({ followSpeed, 496.0f, kMoveKnobY, 16.0f, "SPEED", false, 640.0f, 9.5f, 653.0f, 52.0f, -1.0f });
        return v;
    }();
    return k;
}

juce::RangedAudioParameter& PhonyPlekxPanel::param (const char* id) const
{
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
    jassert (prm != nullptr);
    return *prm;
}

PhonyPlekxPanel::PhonyPlekxPanel (PhonyPlekxAudioProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);
    shown = proc.readParams();
    now = pk::Engine::settingsAtRest (shown, proc.getTempo());
    blocksSeen = proc.getEngine().blocksPlayed();

    backdrop.setBounds (0, 0, panelW, panelH);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    {
        juce::StringArray zooms;
        for (float z : PhonyPlekxAudioProcessor::kZooms) zooms.add (juce::String (juce::roundToInt (z * 100.0f)) + "%");
        menus.push_back (std::make_unique<PkMenu> ("ZOOM", zooms));
        zoomMenu = menus.back().get();
        for (int i = 0; i < zooms.size(); ++i) zoomMenu->addItem ("Zoom " + zooms[i], i + 1);
        zoomMenu->setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
        zoomMenu->setBounds (888, 15, 98, 20);
        zoomMenu->setComponentID ("zoom");
        zoomMenu->onChange = [this]
        {
            const int z = zoomMenu->getSelectedId() - 1;
            if (z >= 0 && onZoomChosen) onZoomChosen (z);
        };
        addAndMakeVisible (*zoomMenu);
    }

    for (const auto& k : knobInfo())
    {
        knobs.push_back (std::make_unique<PkKnob> (proc.getValueTreeState(), k.id));
        auto& s = *knobs.back();
        const int d = juce::roundToInt (k.r * 2.0f);
        s.setBounds (juce::roundToInt (k.x - k.r), juce::roundToInt (k.y - k.r), d, d);
        s.setComponentID (k.id);
        addAndMakeVisible (s);
    }

    // The sources under each control that can be moved
    const juce::StringArray sources { "OFF", "LFO 1", "LFO 2", "FOLLOW" };
    const int order[] = { pk::ToPlexus, pk::ToSize, pk::ToDiffuse, pk::ToDecay, pk::ToColor, pk::ToCouple };
    for (int i = 0; i < 6; ++i) menuFor (moveSource[order[i]], "", sources, { (int) (kColX + kColStep * (float) i) - 15, 360, 64, 17 }, true);
    menuFor (moveSource[pk::ToMix], "", sources, { 841, 360, 64, 17 }, true);

    segs (send, { "SEND" }, { 42, 364, 62, 18 }, Kind::Option);
    segs (sizeSync, { "SYNC" }, { 325, 251, 56, 14 }, Kind::Option);

    // Skew
    segs (skewMode, { "OFF", "OPPOSITE", "TOGETHER" }, { 28, 452, 222, 19 }, Kind::Pill);
    clear.setBounds (28, 484, 67, 19);
    clear.setComponentID ("clear");
    clear.onPress = [this]
    {
        for (const char* id : { skewPlexus, skewSize, skewColor })
        {
            auto& prm = param (id);
            prm.beginChangeGesture();
            prm.setValueNotifyingHost (prm.convertTo0to1 (0.0f));
            prm.endChangeGesture();
        }
    };
    addAndMakeVisible (clear);

    // The Send pattern
    segs (sendPattern, { "ON" }, { 416, 455, 44, 18 }, Kind::Option);
    {
        juce::StringArray lengths;
        for (const char* n : pk::kStepNames) lengths.add (n);
        menuFor (sendLength, "", lengths, { 472, 455, 62, 18 }, true);
    }
    for (int i = 0; i < pk::kSteps; ++i)
    {
        steps.push_back (std::make_unique<PkStep> (param (step[i]), i + 1));
        auto& s = *steps.back();
        s.setBounds ((int) (kStepX + kStepStride * (float) i), (int) kStepY, (int) kStepSize, (int) kStepSize);
        s.setComponentID (step[i]);
        addAndMakeVisible (s);
    }

    // Movement
    const juce::StringArray shapes { "SINE", "TRIANGLE", "SAW UP", "SAW DN", "SQUARE", "RND STEP", "RND SMTH" };
    for (int i = 0; i < 2; ++i)
    {
        menuFor (lfoShape[i], "", shapes, { (int) kLfoX[i] + 52, 592, 84, 17 }, true);
        segs (lfoSync[i], { "SYNC" }, { (int) kLfoX[i] + 52, 616, 58, 18 }, Kind::Option);
    }

    // Presets: Logic's preset menu has the same list
    {
        juce::StringArray shortNames;
        for (const auto& info : pk::presets::kInfo) shortNames.add (info.shortName);
        menus.push_back (std::make_unique<PkMenu> ("", shortNames));
        presetMenu = menus.back().get();
        for (int i = 0; i < pk::presets::kNumPresets; ++i) presetMenu->addItem (pk::presets::kInfo[i].name, i + 1);
        presetMenu->setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
        presetMenu->setBounds (829, 585, 118, 20);
        presetMenu->setComponentID ("preset");
        presetMenu->onChange = [this]
        {
            const int i = presetMenu->getSelectedId() - 1;
            if (i < 0) return;
            proc.setCurrentProgram (i);
            proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));
        };
        addAndMakeVisible (*presetMenu);
    }

    timerCallback();
    startTimerHz (30);
}

PhonyPlekxPanel::~PhonyPlekxPanel()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void PhonyPlekxPanel::segs (const char* id, juce::StringArray labels, juce::Rectangle<int> r, Kind kind)
{
    segments.push_back (std::make_unique<PkSegments> (param (id), std::move (labels), kind, 9.5f));
    auto& s = *segments.back();
    s.setBounds (r);
    s.setComponentID (id);
    addAndMakeVisible (s);
}

PkMenu& PhonyPlekxPanel::menuFor (const char* id, const juce::String& prefix, juce::StringArray shortNames, juce::Rectangle<int> r, bool compact)
{
    menus.push_back (std::make_unique<PkMenu> (prefix, std::move (shortNames), compact));
    auto& m = *menus.back();
    m.bind (proc.getValueTreeState(), id);
    m.setBounds (r);
    addAndMakeVisible (m);
    return m;
}

std::vector<PkMenu*> PhonyPlekxPanel::getMenus()
{
    std::vector<PkMenu*> v;
    for (auto& m : menus) v.push_back (m.get());
    return v;
}

void PhonyPlekxPanel::setLive (const char* id, bool live)
{
    for (auto* c : getChildren())
        if (c->getComponentID() == id) { if (c->isEnabled() != live) { c->setEnabled (live); c->repaint(); } return; }     // drawn dimmed by itself
}

bool PhonyPlekxPanel::isLive (const char* id) const
{
    for (auto* c : getChildren())
        if (c->getComponentID() == id) return c->isEnabled();
    return true;
}

const std::vector<juce::Rectangle<int>>& PhonyPlekxPanel::liveAreas()
{
    static const std::vector<juce::Rectangle<int>> areas = []
    {
        std::vector<juce::Rectangle<int>> a;
        for (float y : kSizeY) a.push_back ({ 822, (int) y - 8, 150, 34 });                       // the two sizes and their paths' lengths
        a.push_back ({ 918, 202, 54, 13 });                                                       // how many paths
        a.push_back ({ 40, 382, 56, 12 });                                                        // Send open or closed
        a.push_back ({ (int) kStepX, 519, (int) (kStepStride * 15.0f + kStepSize), 4 });          // where the pattern is
        for (float x : kLfoX) a.push_back ({ (int) x + 38, 572, 15, 15 });
        a.push_back ({ 482, 572, 15, 15 });
        a.push_back ({ 541, 593, 220, 26 });                                                      // the follower's trace
        a.push_back ({ 955, 262, 18, 99 });                                                       // the output lights
        return a;
    }();
    return areas;
}

juce::Rectangle<int> PhonyPlekxPanel::valueArea (const KnobInfo& k)
{
    return juce::Rectangle<float> (k.x - 0.5f * k.room, k.valueY - 9.5f, k.room, 12.5f).getSmallestIntegerContainer();
}

void PhonyPlekxPanel::timerCallback()
{
    const auto& eng = proc.getEngine();
    shown = proc.readParams();

    // What the network is doing now. While Logic sends no audio (it is stopped, or the track is idle) that is what the knobs say.
    const unsigned blocks = eng.blocksPlayed();
    idle = blocks != blocksSeen ? 0 : std::min (idle + 1, 1000);
    blocksSeen = blocks;
    now = blocks != 0 && idle < 6 ? eng.settingsNow() : pk::Engine::settingsAtRest (shown, proc.getTempo());
    open = idle < 6 && blocks != 0 ? eng.sendOpen() : shown.send;

    // Controls that do nothing at the moment are dimmed.
    for (auto& u : used) u = false;
    for (int t = 0; t < pk::kNumTargets; ++t)
    {
        setLive (moveAmount[t], shown.source[t] != pk::MoveOff);
        used[shown.source[t]] = true;
    }
    for (int k = 0; k < 2; ++k)
        for (const char* id : { lfoRate[k], lfoShape[k], lfoSync[k] }) setLive (id, used[pk::MoveLfo1 + k]);
    for (const char* id : { followGain, followSpeed }) setLive (id, used[pk::MoveFollow]);
    for (const char* id : { skewPlexus, skewSize, skewColor, "clear" }) setLive (id, shown.skewMode != pk::SkewOff);
    setLive (sendPattern, shown.send);
    setLive (sendLength, shown.send && shown.pattern);
    for (const char* id : step) setLive (id, shown.send && shown.pattern);

    // The fixed artwork is drawn again only when what is dimmed in it changes.
    unsigned state = 0u, bit = 4u;
    for (const auto& k : knobs) { if (k->isEnabled()) state ^= bit * 2654435761u; bit = bit * 31u + 7u; }
    if (state != artworkState) { artworkState = state; backdrop.repaint(); }

    // the preset chosen (also from Logic's own preset menu)
    if (presetMenu != nullptr && presetMenu->getSelectedId() != proc.getCurrentProgram() + 1)
        presetMenu->setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);

    std::copy (trace + 1, trace + kTrace, trace);
    trace[kTrace - 1] = idle < 6 ? eng.followNow() : 0.0f;

    // The echo shape: worked out again when something that shapes it has changed
    if (++shapeAge >= 5 && (shapeAge > 999 || apart (now, drawnFor) > 0.002))
    {
        shape.draw (now, pk::EchoShape::secondsFor (now));
        drawnFor = now;
        shapeAge = 0;
        repaint (shapeArea());
    }
    shapeAge = std::min (shapeAge, 100);

    for (const auto& r : liveAreas()) repaint (r);
    // The values and the preset's line are drawn again only when they change.
    const auto& info = knobInfo();
    values.resize (info.size());
    for (size_t i = 0; i < info.size(); ++i)
    {
        const auto t = valueText (info[i]);
        const bool liveNow = knobs[i]->isEnabled();
        if (t != values[i].text || liveNow != values[i].live) { values[i] = { t, liveNow }; repaint (valueArea (info[i])); }
    }
    if (presetShown != proc.getCurrentProgram()) { presetShown = proc.getCurrentProgram(); repaint (presetLineArea()); }
}

// ------------------------------------------------------------------------------------------------ fixed artwork

void PhonyPlekxPanel::paintBackdrop (juce::Graphics& g)
{
    g.setColour (panel());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);

    // Header
    textIn (g, "PHONY PLEKX", titleFont(), 504.0f, titleBaseline, goldText(), juce::Justification::centred);
    g.setColour (gold());
    g.fillRect (284.0f, 24.6f, ornamentLeftEnd - 284.0f, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, 716.0f - ornamentRightStart, 0.8f);
    g.fillEllipse (282.2f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (714.2f, 23.2f, 3.6f, 3.6f);
    textAt (g, "PARTICLEDOTS", 22.0f, 29.0f, muted(), 11.0f, juce::Justification::centredLeft, false, 2.5f);

    // ---- the flow lines (true connections only): in, Level, Send and the network, Mix, Out; and the dry sound below
    line (g, { { 32.0f, kFlow }, { 44.0f, kFlow } });
    line (g, { { 92.0f, kFlow }, { 140.0f, kFlow } });
    line (g, { { 112.0f, kFlow }, { 112.0f, 417.0f }, { 790.0f, 417.0f }, { 790.0f, 312.0f }, { 828.0f, 312.0f } });
    line (g, { { 774.0f, 288.0f }, { 828.0f, 288.0f } });
    line (g, { { 872.0f, kFlow }, { 896.0f, kFlow } });
    line (g, { { 940.0f, kFlow }, { 951.0f, kFlow } });

    // ---- the sections' frames, each with its title set into the top line
    struct Frame { float x, y, w, h; const char* title; };
    const Frame frames[] = {
        { 14.5f, 60.5f, 770.0f, 166.0f, "ECHO SHAPE NOW" }, { 796.5f, 60.5f, 189.0f, 166.0f, "SIZE NOW" },
        { 14.5f, 243.5f, 112.0f, 162.0f, "INPUT" }, { 140.5f, 243.5f, 633.0f, 162.0f, "NETWORK" }, { 799.5f, 243.5f, 186.0f, 162.0f, "OUTPUT" },
        { 14.5f, 433.5f, 373.0f, 113.0f, "SKEW" }, { 399.5f, 433.5f, 586.0f, 113.0f, "SEND PATTERN" },
        { 14.5f, 561.5f, 764.0f, 100.0f, "MOVEMENT" }, { 790.5f, 561.5f, 195.0f, 100.0f, "PRESETS" } };
    for (const auto& f : frames)
    {
        g.setColour (gold());
        g.drawRoundedRectangle (f.x, f.y, f.w, f.h, 10.0f, 0.9f);
        g.setColour (panel());
        g.fillRect (f.x + 12.0f, f.y - 5.0f, widthOf (f.title, capsFont()) + 12.0f, 10.0f);
        textIn (g, f.title, capsFont(), f.x + 18.0f, f.y + 4.0f, goldText(), juce::Justification::centredLeft);
    }
    node (g, 112.0f, kFlow);
    node (g, 32.0f, kFlow, 3.4f);

    // ---- Knob arcs (7:30 round to 4:30) with a dot at each end (and the centre for the two-sided ones, and a control's
    //      special place: Level's 0 dB, Decay's endless, Color's neutral), and their labels
    for (const auto& k : knobInfo())
    {
        const float a = isLive (k.id) ? 1.0f : dimAlpha;
        juce::Path arc;
        arc.addCentredArc (k.x, k.y, k.r, k.r, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        g.setColour (gold().withMultipliedAlpha (a));
        g.strokePath (arc, juce::PathStrokeType (0.9f));
        const float d = k.r * 0.70710678f;
        g.fillEllipse (k.x - d - 1.5f, k.y + d - 1.5f, 3.0f, 3.0f);
        g.fillEllipse (k.x + d - 1.5f, k.y + d - 1.5f, 3.0f, 3.0f);
        if (k.bipolar) g.fillEllipse (k.x - 1.5f, k.y - k.r - 1.5f, 3.0f, 3.0f);
        if (k.mark >= 0.0f)
        {
            const float at = juce::degreesToRadians (-135.0f + 270.0f * k.mark);
            g.fillEllipse (k.x + k.r * std::sin (at) - 1.7f, k.y - k.r * std::cos (at) - 1.7f, 3.4f, 3.4f);
        }
        if (*k.label != 0) textIn (g, k.label, labelFont (k.labelSize), k.x + 0.5f, k.labelY, text().withMultipliedAlpha (a), juce::Justification::centred);
    }
    // the endless sign beside Decay's mark, drawn (the font has none)
    {
        const float x = kColX + kColStep * 3.0f + 33.0f, y = kFlow + 3.6f;
        juce::Path p;
        for (int i = 0; i <= 40; ++i)
        {
            const float t = juce::MathConstants<float>::twoPi * (float) i / 40.0f, q = 1.0f + std::sin (t) * std::sin (t);
            const juce::Point<float> pt (x + 4.6f * std::cos (t) / q, y + 5.4f * std::sin (t) * std::cos (t) / q);
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (goldText());
        g.strokePath (p, juce::PathStrokeType (1.0f));
    }

    // ---- what is moved: one word under each source menu
    const auto moveFont = font (8.5f, false, 1.1f);
    for (int i = 0; i < 6; ++i)
    {
        const int order[] = { pk::ToPlexus, pk::ToSize, pk::ToDiffuse, pk::ToDecay, pk::ToColor, pk::ToCouple };
        textIn (g, "MOVE", moveFont, kColX + kColStep * (float) i + 17.0f, 392.0f, text().withMultipliedAlpha (isLive (moveAmount[order[i]]) ? 1.0f : dimAlpha), juce::Justification::centred);
    }
    textIn (g, "MOVE", moveFont, 873.0f, 392.0f, text().withMultipliedAlpha (isLive (moveAmount[pk::ToMix]) ? 1.0f : dimAlpha), juce::Justification::centred);

    // ---- Echo shape, Size
    box (g, kBoxX, kBoxY, kBoxW, kBoxH);
    for (int s = 0; s < 2; ++s)
    {
        textAt (g, s == 0 ? "L" : "R", 812.0f, kSizeY[s] + 4.0f, muted(), 9.0f, juce::Justification::centredLeft);
        g.setColour (gold());
        g.fillRect (kSizeX, kSizeY[s] + 25.6f, kSizeW, 0.8f);
    }
    textAt (g, "10 ms", lengthX (0.010), 182.0f, muted(), 8.5f);
    textAt (g, "100 ms", lengthX (0.100), 182.0f, muted(), 8.5f);
    textAt (g, "1 s", lengthX (1.0), 182.0f, muted(), 8.5f);
    line (g, { { kSizeX, 192.0f }, { kSizeX + kSizeW, 192.0f } }, 0.6f, 0.7f);
    textIn (g, "FEEDBACK PATHS", labelFont (9.5f), kSizeX, 211.0f, text(), juce::Justification::centredLeft);

    // ---- Output
    box (g, 951.0f, 258.0f, 26.0f, 106.0f);
    textAt (g, "LIMITER", 976.0f, 380.0f, muted(), 8.5f, juce::Justification::centredRight, false, 0.5f);
    textAt (g, "ALWAYS ON", 976.0f, 392.0f, muted(), 8.5f, juce::Justification::centredRight, false, 0.5f);
    textAt (g, "DRY", 480.0f, 414.0f, muted(), 9.0f, juce::Justification::centred, false, 1.2f);

    // ---- Skew, Send, Movement, Presets
    textAt (g, "OPPOSITE: L AND R MOVE APART", 28.0f, 523.0f, muted(), 8.5f, juce::Justification::centredLeft, false, 0.3f);
    textAt (g, "TOGETHER: THEY MOVE AS ONE", 28.0f, 536.0f, muted(), 8.5f, juce::Justification::centredLeft, false, 0.3f);
    textAt (g, "EACH STEP", 544.0f, 467.5f, muted(), 8.5f, juce::Justification::centredLeft, false, 0.6f);
    textAt (g, "ONLY WHAT GOES INTO THE NETWORK: THE TAIL AND THE DRY SOUND CARRY ON", 971.0f, 538.0f, muted(), 8.5f, juce::Justification::centredRight, false, 0.3f);
    for (int i = 0; i < 2; ++i)
        textIn (g, "LFO " + juce::String (i + 1), rowFont(), kLfoX[i], kMoveTitleY, goldText(), juce::Justification::centredLeft);
    line (g, { { 400.0f, 577.0f }, { 400.0f, 653.0f } }, 0.6f, 0.7f);
    textIn (g, "FOLLOWER", rowFont(), kFollowX, kMoveTitleY, goldText(), juce::Justification::centredLeft);
    box (g, 540.0f, 592.0f, 222.0f, 28.0f);
    textAt (g, "FOLLOWS HOW LOUD THE OUTPUT IS", 651.0f, 640.0f, muted(), 8.5f, juce::Justification::centred, false, 0.3f);
    textAt (g, "LEVEL MATCHED", 888.0f, 646.0f, muted(), 8.5f, juce::Justification::centred, false, 0.8f);
}

// ------------------------------------------------------------------------------------------------ live drawing

juce::String PhonyPlekxPanel::valueText (const KnobInfo& k) const
{
    auto& p = param (k.id);
    return p.getText (p.getValue(), 64);                       // exactly what Logic shows
}

// One click through the network as it is set now: the energy that comes out, left upwards, right downwards, against time.
void PhonyPlekxPanel::paintShape (juce::Graphics& g)
{
    g.setColour (text().withAlpha (0.35f));
    g.fillRect (kShapeX, kMid - 0.25f, kShapeW, 0.5f);
    juce::RectangleList<float> bars;
    for (int c = 0; c < pk::EchoShape::kColumns; ++c)
    {
        const float x = kShapeX + 2.0f * (float) c + 0.2f, l = 50.0f * shape.column (0, c), r = 50.0f * shape.column (1, c);
        if (l > 0.4f) bars.addWithoutMerging ({ x, kMid - l, 1.3f, l });
        if (r > 0.4f) bars.addWithoutMerging ({ x, kMid, 1.3f, r });
    }
    g.setColour (text().withAlpha (0.62f));
    g.fillRectList (bars);
    const double span = shape.seconds();
    for (int k = 0; k <= 8; ++k)
    {
        const float x = kShapeX + kShapeW * (float) k / 8.0f;
        g.setColour (gold());
        g.fillRect (x - 0.4f, kBoxY + kBoxH - 7.0f, 0.8f, 4.0f);
        if (k == 2 || k == 4 || k == 6) textAt (g, juce::String (span * k / 8.0, 1) + " s", x + 4.0f, kBoxY + kBoxH - 5.0f, muted(), 8.5f, juce::Justification::centredLeft);
    }
    textAt (g, "L", 38.0f, kMid - 20.0f, muted(), 9.0f);
    textAt (g, "R", 38.0f, kMid + 27.0f, muted(), 9.0f);
    textAt (g, "ONE CLICK IN, WHAT COMES OUT", kBoxX + kBoxW - 8.0f, kBoxY + 13.0f, muted(), 8.5f, juce::Justification::centredRight, false, 0.6f);
}

// Each side's Size, and the length of each of its paths: tall while the path is tangled with the others, short once it has left.
void PhonyPlekxPanel::paintSizes (juce::Graphics& g)
{
    int playing[2];
    for (int s = 0; s < 2; ++s)
    {
        const double T = now.longest (s);
        char buf[32];
        pk::formatSeconds (T, buf, (int) sizeof (buf));
        textAt (g, buf, 970.0f, kSizeY[s] + 4.0f, text(), 15.0f, juce::Justification::centredRight, true);
        for (int k = 0; k < pk::kPaths; ++k)
        {
            const float e = pk::entangled (k, now.plexus[s]), h = 3.0f + 11.0f * e;
            g.setColour (text().withAlpha (0.25f + 0.7f * e));
            g.fillRect (lengthX (T * pk::pathRatio (s, k, now.plexus[s], now.couple)) - 0.8f, kSizeY[s] + 23.0f - h, 1.6f, h);
        }
        playing[s] = pk::pathsPlaying (now.plexus[s]);
    }
    const auto t = playing[0] == playing[1] ? juce::String (playing[0]) + " of 8" : "L " + juce::String (playing[0]) + "  R " + juce::String (playing[1]);
    textAt (g, t, 970.0f, 211.0f, muted(), 9.5f, juce::Justification::centredRight);
}

void PhonyPlekxPanel::paintOverChildren (juce::Graphics& g)
{
    const auto& eng = proc.getEngine();

    // (each part is skipped when it is not being redrawn)
    const auto& info = knobInfo();
    for (size_t i = 0; i < info.size() && i < values.size(); ++i)
        if (g.clipRegionIntersects (valueArea (info[i])))
            textAt (g, values[i].text, info[i].x, info[i].valueY, muted().withMultipliedAlpha (values[i].live ? 1.0f : dimAlpha), 9.5f);

    if (g.clipRegionIntersects (shapeArea())) paintShape (g);
    paintSizes (g);

    textAt (g, open ? "OPEN" : "CLOSED", 68.0f, 391.0f, muted(), 8.5f, juce::Justification::centred, false, 0.8f);
    if (shown.send && shown.pattern)
    {
        g.setColour (text());
        g.fillRoundedRectangle (kStepX + kStepStride * (float) juce::jlimit (0, pk::kSteps - 1, eng.stepNow()), 520.0f, kStepSize, 2.0f, 1.0f);
    }

    // Movement: an LFO's lamp lights in its upper half (so it blinks at its rate), the follower's while the output is loud
    for (int k = 0; k < 2; ++k) drawLamp (g, kLfoX[k] + 45.0f, kMoveLampY, used[pk::MoveLfo1 + k] && eng.lfoNow (k) > 0.0f, 2.6f);
    drawLamp (g, 489.0f, kMoveLampY, used[pk::MoveFollow] && trace[kTrace - 1] > 0.5f, 2.6f);
    {
        juce::RectangleList<float> bars;
        for (int i = 0; i < kTrace; ++i)
            if (const float h = 22.0f * trace[i]; h > 0.2f) bars.addWithoutMerging ({ kTraceX + kTraceStride * (float) i, kTraceBottom - h, 1.2f, h });
        g.setColour (text().withAlpha (used[pk::MoveFollow] ? 0.55f : 0.22f));
        g.fillRectList (bars);
    }

    for (int c = 0; c < 2; ++c)
    {
        const int on = lit (eng.outPeak (c), kLights);
        for (int k = 0; k < kLights; ++k) light (g, kLightsX + 8.0f * (float) c, kLightsY - 8.8f * (float) k, 6.0f, 5.5f, k < on);
    }

    if (g.clipRegionIntersects (presetLineArea()))
        textAt (g, pk::presets::kInfo[juce::jlimit (0, pk::presets::kNumPresets - 1, proc.getCurrentProgram())].line, 888.0f, 627.0f, text(), 9.5f);
}

// ================================================================================================ editor

PhonyPlekxAudioProcessorEditor::PhonyPlekxAudioProcessorEditor (PhonyPlekxAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void PhonyPlekxAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = PhonyPlekxAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void PhonyPlekxAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (window());
}

void PhonyPlekxAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) panelW;
    panel.setTransform (juce::AffineTransform::scale (s));
}
