// The Phony Plekx panel. Laid out at 1000 x 676 units like the approved draft 1 (2026-12-31, the gold "sections" look of
// Anamnesis 0.3.1) and scaled to the window by the Zoom menu (75% to 200%, proportions locked, saved with the project).
//
// Drawing is split in two so the panel stays light to draw (as in Anamnesis 0.3.1):
//   - the fixed artwork (frames, titles, labels, knob arcs, flow lines, boxes) is a child component drawn once into a stored
//     picture. It is drawn again only when the window opens, the zoom changes, or something in it is dimmed or lit;
//   - 30 times a second only the live areas are redrawn: the two sizes, the Send state and the pattern's place, the movement
//     lamps, the follower's trace and the level lights. The echo shape is worked out and drawn again only when something that
//     shapes it has changed, at most six times a second; a knob's value when it changes. Closed, nothing is drawn.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"
#include <phonyplekx/Shape.h>

class PhonyPlekxPanel : public juce::Component, private juce::Timer
{
public:
    explicit PhonyPlekxPanel (PhonyPlekxAudioProcessor&);
    ~PhonyPlekxPanel() override;

    void paintOverChildren (juce::Graphics&) override;

    std::function<void (int)> onZoomChosen;
    PkMenu& getZoomMenu() { return *zoomMenu; }
    // For the check program: the fixed artwork layer, the areas redrawn 30 times a second (panel units), the menus, the
    // knobs and their value texts' room.
    juce::Component& getBackdrop() { return backdrop; }
    static const std::vector<juce::Rectangle<int>>& liveAreas();
    // .. and the places redrawn only when what they show changes.
    static juce::Rectangle<int> shapeArea() { return { 28, 78, 743, 136 }; }
    static juce::Rectangle<int> presetLineArea() { return { 808, 616, 160, 15 }; }
    std::vector<PkMenu*> getMenus();
    struct KnobInfo { const char* id; float x, y, r; const char* label; bool bipolar; float labelY, labelSize, valueY, room, mark; };
    static const std::vector<KnobInfo>& knobInfo();
    static juce::Rectangle<int> valueArea (const KnobInfo&);
    void refresh() { shapeAge = 1000; timerCallback(); }
    const pk::EchoShape& getShape() const { return shape; }
    pk::NetworkSettings getShownSettings() const { return now; }

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (PhonyPlekxPanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g); }
        PhonyPlekxPanel& owner;
    };

    void timerCallback() override;
    void segs (const char* id, juce::StringArray labels, juce::Rectangle<int> r, PkSegments::Kind kind);
    PkMenu& menuFor (const char* id, const juce::String& prefix, juce::StringArray shortNames, juce::Rectangle<int> r, bool compact = false);
    void paintBackdrop (juce::Graphics&);
    void paintShape (juce::Graphics&);
    void paintSizes (juce::Graphics&);
    void setLive (const char* id, bool live);
    bool isLive (const char* id) const;
    juce::RangedAudioParameter& param (const char* id) const;
    juce::String valueText (const KnobInfo&) const;

    PhonyPlekxAudioProcessor& proc;
    PkLookAndFeel lnf;
    Backdrop backdrop { *this };
    std::vector<std::unique_ptr<PkKnob>> knobs;
    std::vector<std::unique_ptr<PkSegments>> segments;
    std::vector<std::unique_ptr<PkMenu>> menus;
    std::vector<std::unique_ptr<PkStep>> steps;
    PkButton clear { "CLEAR" };
    PkMenu* zoomMenu = nullptr;
    PkMenu* presetMenu = nullptr;

    // the live state shown (updated 30 times a second)
    pk::Params shown;
    pk::NetworkSettings now, drawnFor;               // what the network does now, and what the echo shape was worked out for
    pk::EchoShape shape;
    int shapeAge = 1000, idle = 0;
    unsigned blocksSeen = 0;
    bool open = true;
    bool used[pk::kNumMoveSources] = {};
    unsigned artworkState = ~0u;
    static constexpr int kTrace = 108;
    float trace[kTrace] = {};                        // the follower's last 3.6 seconds, newest last
    struct Value { juce::String text; bool live = true; };
    std::vector<Value> values;                       // the knobs' values as drawn
    int presetShown = -1;
};

class PhonyPlekxAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit PhonyPlekxAudioProcessorEditor (PhonyPlekxAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    PhonyPlekxPanel& getPanel() { return panel; }
    void applyZoom (int zoomIndex);

private:
    PhonyPlekxAudioProcessor& proc;
    PhonyPlekxPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PhonyPlekxAudioProcessorEditor)
};
