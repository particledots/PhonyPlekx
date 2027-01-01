// PhonyPlekxCheck: runs the plugin layer without a host.
//
//   1. The list of controls is exactly the one fixed in 0.1.0 (same ids, order, ranges, defaults, menu lists), so saved
//      projects and automation keep working. Anything added later must be at the end, version 2.
//   2. Saved projects: this version's state comes back exactly (with the zoom and the preset); a project saved by every
//      earlier version (from the golden lists) loads with every control as saved; missing controls get their defaults.
//   3. First load: clearly audible, in stereo.
//   4. Hosting like Logic: mono, mono-to-stereo and stereo, every sample rate, odd block sizes, bypass, preparing again, no
//      latency, a synced Size, LFO and Send pattern following Logic's tempo and bar, the same bounce twice.
//   5. The panel: every zoom size; the title fits between its ornaments (measured, and in the drawn pixels, at five sizes);
//      every text it draws fits and touches no other, in many states; every knob value over its whole range and every menu
//      entry fits its place; no two controls overlap; a control that does nothing is dimmed; Clear, the steps; the echo shape,
//      the sizes and the Send state shown are the engine's; the fixed artwork is a stored picture; the live update is much
//      lighter than drawing the whole panel.
//   6. The presets: Logic's list, each sets the controls as the engine's table says.
//   7. Heavy random automation of every control stays finite and below full scale. CPU of the whole layer.
//   8. Read-outs: no number anywhere (Logic's text for every control, the knobs' pop-ups, everything drawn on the panel)
//      has more than 2 decimals or more than 4 digits.
//
// The build workflow runs it on every push and fails if any check fails. "--snapshot <folder>" writes pictures of the
// panel; "--write-golden" writes the 0.1.0 control list (once, for the first build).

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <vector>

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static constexpr double kPi = 3.14159265358979323846;
using Proc = PhonyPlekxAudioProcessor;

static std::vector<juce::RangedAudioParameter*> allParams (Proc& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base))
            v.push_back (p);
    return v;
}
static float realValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }
static void setReal (juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (v)); }
static juce::RangedAudioParameter* param (Proc& proc, const char* id)
{
    return dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
}

// Runs the processor like Logic does: mono or stereo in and out, blocks of any size, a play head.
struct PlayHead : public juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        p.setIsPlaying (playing);
        return p;
    }
};

using In = std::function<void (long, float&, float&)>;
struct Runner
{
    Proc proc;
    double rate;
    int inCh, outCh;
    PlayHead head;
    std::vector<float> outL, outR;

    Runner (double sr, int inChannels = 2, int outChannels = 2, int block = 512) : rate (sr), inCh (inChannels), outCh (outChannels)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (inCh == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        layout.outputBuses.add (outCh == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        CHECK (proc.setBusesLayout (layout), "the layout %d in -> %d out is accepted", inCh, outCh);
        proc.setPlayHead (&head);
        proc.setRateAndBufferSizeDetails (sr, block);
        proc.prepareToPlay (sr, block);
    }
    ~Runner() { proc.setPlayHead (nullptr); }

    void run (double seconds, const In& in, int block = 512, bool bypassed = false, const std::function<void (long)>& before = {})
    {
        const long total = (long) (seconds * rate);
        juce::AudioBuffer<float> buf (std::max (inCh, outCh), block);
        for (long done = 0; done < total;)
        {
            const int n = (int) std::min<long> (block, total - done);
            if (before) before (done);
            buf.setSize (std::max (inCh, outCh), n, false, false, true);
            buf.clear();
            const long start = (long) outL.size();
            for (int i = 0; i < n; ++i)
            {
                float l = 0.0f, r = 0.0f;
                if (in) in (start + i, l, r);
                buf.setSample (0, i, inCh == 1 ? 0.5f * (l + r) : l);
                if (inCh == 2) buf.setSample (1, i, r);
            }
            juce::MidiBuffer midi;
            if (bypassed) proc.processBlockBypassed (buf, midi); else proc.processBlock (buf, midi);
            for (int i = 0; i < n; ++i) { outL.push_back (buf.getSample (0, i)); outR.push_back (buf.getSample (outCh == 1 ? 0 : 1, i)); }
            head.ppq += (double) n / rate * head.bpm / 60.0;
            done += n;
        }
    }
    double loudest() const
    {
        double mx = 0.0;
        for (size_t i = 0; i < outL.size(); ++i)
        {
            if (! std::isfinite (outL[i]) || ! std::isfinite (outR[i])) return 1.0e9;
            mx = std::max (mx, (double) std::max (std::fabs (outL[i]), std::fabs (outR[i])));
        }
        return mx;
    }
};

static In tone (double sr, double hz, float amp) { return [=] (long i, float& l, float& r) { l = r = amp * (float) std::sin (2.0 * kPi * hz * (double) i / sr); }; }
static In noiseIn (unsigned seed, float amp)
{
    auto g = std::make_shared<std::mt19937> (seed);
    return [=] (long, float& l, float& r) { std::uniform_real_distribution<float> u (-amp, amp); l = u (*g); r = u (*g); };
}
// Short noise hits, two a second (something to watch on the panel, and to hear echoes of).
static In hits (double sr, float amp)
{
    auto g = std::make_shared<std::mt19937> (11u);
    return [=] (long i, float& l, float& r)
    {
        const double t = std::fmod ((double) i / sr, 0.5);
        std::uniform_real_distribution<float> u (-amp, amp);
        l = r = u (*g) * (float) std::exp (-t / 0.05);
    };
}
static double rmsOf (const std::vector<float>& v, size_t a, size_t b)
{
    b = std::min (b, v.size());
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i];
    return b > a ? std::sqrt (s / (double) (b - a)) : 0.0;
}

// ------------------------------------------------------------------------------------------------ 1. the control list

// A value written the same on every computer (4 decimals; the last float digit and "-0" differ between compilers).
static juce::String tidy (float v)
{
    double r = std::round ((double) v * 10000.0) / 10000.0;
    if (std::fabs (r) < 1.0e-9) r = 0.0;
    return juce::String (r, 4);
}

static juce::StringArray dumpLayout (Proc& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " | default " << tidy (p->convertFrom0to1 (p->getDefaultValue()));
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

static juce::Array<juce::File> goldenFiles (const juce::File& dir)
{
    auto files = dir.findChildFiles (juce::File::findFiles, false, "layout-*.txt");
    files.sort();
    return files;
}

static void testControlList (Proc& proc, const juce::File& goldenDir, bool writeGolden)
{
    const auto now = dumpLayout (proc);
    const juce::File first = goldenDir.getChildFile ("layout-0.1.0.txt");
    if (writeGolden)
    {
        first.replaceWithText (now.joinIntoString ("\n") + "\n");
        std::printf ("wrote %s (%d controls)\n", first.getFullPathName().toRawUTF8(), now.size());
        return;
    }
    CHECK (first.existsAsFile(), "the 0.1.0 control list is stored");
    CHECK (now.size() == PkParams::kNumControls, "%d controls", now.size());
    for (const auto& f : goldenFiles (goldenDir))
    {
        juce::StringArray old;
        old.addLines (f.loadFileAsString());
        old.removeEmptyStrings();
        CHECK (now.size() >= old.size(), "%s: control count %d is smaller than the shipped %d", f.getFileName().toRawUTF8(), now.size(), old.size());
        int same = 0;
        for (int i = 0; i < old.size() && i < now.size(); ++i)
        {
            if (old[i] == now[i]) ++same;
            else std::printf ("control %d differs from %s:\n   shipped: %s\n   now:     %s\n", i, f.getFileName().toRawUTF8(), old[i].toRawUTF8(), now[i].toRawUTF8());
        }
        CHECK (same == old.size(), "%s: %d of %d controls identical (ids, order, version, range, default, menus)", f.getFileName().toRawUTF8(), same, old.size());
        for (int i = old.size(); i < now.size(); ++i)
            CHECK (! now[i].contains (" v1 "), "control added after %s must be version 2 or later: %s", f.getFileName().toRawUTF8(), now[i].toRawUTF8());
        std::printf ("control list: %d controls, first %d identical to %s\n", now.size(), same, f.getFileName().toRawUTF8());
    }
    // the identifiers are plain (no hyphens, accents or spaces)
    for (auto* p : allParams (proc))
        CHECK (p->paramID.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"), "plain id: %s", p->paramID.toRawUTF8());
}

// ------------------------------------------------------------------------------------------------ 2. saved projects

static void compareAll (Proc& a, Proc& b, const char* what)
{
    auto pa = allParams (a), pb = allParams (b);
    CHECK (pa.size() == pb.size(), "%s: control count", what);
    int different = 0;
    for (size_t i = 0; i < pa.size() && i < pb.size(); ++i)
        if (std::fabs (realValue (pa[i]) - realValue (pb[i])) > 1.0e-5f)
        {
            ++different;
            std::printf ("  %s: %s is %g, expected %g\n", what, pb[i]->paramID.toRawUTF8(), realValue (pb[i]), realValue (pa[i]));
        }
    CHECK (different == 0, "%s: %d controls changed", what, different);
}

static void testSavedProjects (const juce::File& goldenDir)
{
    {
        Proc a;
        std::mt19937 g (31);
        for (auto* p : allParams (a)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        a.setZoom (4);
        juce::MemoryBlock block;
        a.getStateInformation (block);
        Proc b;
        b.setStateInformation (block.getData(), (int) block.getSize());
        compareAll (a, b, "project saved by this version");
        CHECK (b.getZoom() == 4, "zoom saved with the project (%d)", b.getZoom());
        if (auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
            CHECK (xml->hasTagName ("Parameters") && xml->getNumChildElements() == PkParams::kNumControls, "state layout: %d entries", xml->getNumChildElements());
    }
    for (const auto& f : goldenFiles (goldenDir))
    {
        juce::StringArray old;
        old.addLines (f.loadFileAsString());
        old.removeEmptyStrings();
        const juce::String version = f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("layout-", false, false);
        Proc source;
        std::mt19937 g ((unsigned) version.hashCode());
        juce::XmlElement xml ("Parameters");
        xml.setAttribute ("pluginVersion", version);
        auto ps = allParams (source);
        for (int i = 0; i < old.size() && i < (int) ps.size(); ++i)
        {
            setReal (ps[(size_t) i], ps[(size_t) i]->convertFrom0to1 (std::uniform_real_distribution<float> (0.0f, 1.0f) (g)));
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", ps[(size_t) i]->paramID);
            e->setAttribute ("value", (double) realValue (ps[(size_t) i]));
        }
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (xml, block);
        Proc loaded;
        loaded.setStateInformation (block.getData(), (int) block.getSize());
        const juce::String what = "project saved by " + version;
        compareAll (source, loaded, what.toRawUTF8());
        CHECK (loaded.getZoom() == Proc::kDefaultZoom, "%s: default zoom", what.toRawUTF8());
    }
    {
        juce::XmlElement xml ("Parameters");
        auto* e = xml.createNewChildElement ("PARAM"); e->setAttribute ("id", "level"); e->setAttribute ("value", 0.25);
        auto* u = xml.createNewChildElement ("PARAM"); u->setAttribute ("id", "somethingElse"); u->setAttribute ("value", 3.0);
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (xml, block);
        Proc loaded;
        loaded.setStateInformation (block.getData(), (int) block.getSize());
        CHECK (std::fabs (realValue (param (loaded, "level")) - 0.25f) < 1e-6f, "the saved control comes back");
        CHECK (std::fabs (realValue (param (loaded, "plexus")) - pk::Params().plexus) < 1e-5f && realValue (param (loaded, "step4")) > 0.5f,
               "missing controls get their defaults");
        const char rubbish[] = "not a project";
        loaded.setStateInformation (rubbish, (int) sizeof (rubbish));
        CHECK (std::fabs (realValue (param (loaded, "level")) - 0.25f) < 1e-6f, "damaged data changes nothing");
    }
}

// ------------------------------------------------------------------------------------------------ 3. first load, 4. hosting

static void testHosting()
{
    using namespace PkParams;
    {
        Runner r (48000.0);
        auto src = hits (48000.0, 0.5f);
        r.run (3.0, [src] (long i, float& l, float& rr) { if (i < 96000) src (i, l, rr); });
        const double sound = rmsOf (r.outL, 0, 96000), after = rmsOf (r.outL, 98400, 122400);
        double diff = 0.0;
        for (size_t i = 0; i < 96000; ++i) diff += std::fabs (r.outL[i] - r.outR[i]);
        CHECK (after > 0.05 * sound && after > 0.003, "first load: echoes go on after the sound stops (%.4f against %.4f)", after, sound);
        CHECK (diff / 96000.0 > 1e-3, "first load: a stereo result from a mono sound");
        std::printf ("first load: echoes %.1f dB against the hits, half a second after they stop\n", 20.0 * std::log10 (after / sound));
    }
    struct L { int in, out; };
    for (const L l : { L { 1, 1 }, L { 1, 2 }, L { 2, 2 } })
        for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        {
            Runner r (sr, l.in, l.out);
            std::mt19937 g ((unsigned) sr + (unsigned) (l.in * 3 + l.out));
            std::uniform_int_distribution<int> u (1, 4096);
            const auto src = hits (sr, 0.7f);
            while ((double) r.outL.size() < 1.5 * sr) { const int n = u (g); r.run (((double) n + 0.1) / sr, src, n); }
            CHECK (r.loudest() < 1.0 && rmsOf (r.outL, 0, r.outL.size()) > 0.01, "%d in -> %d out at %.0f Hz, odd block sizes: alive, below full scale (%.2f)", l.in, l.out, sr, r.loudest());
        }
    {
        // a block bigger than Logic announced
        Runner r (48000.0, 2, 2, 64);
        r.run (0.5, tone (48000.0, 200.0, 0.4f), 20000);
        CHECK (r.loudest() < 1.0 && rmsOf (r.outL, 12000, 24000) > 0.05, "bigger blocks than announced are played in full");
        // Logic's bypass, starting over, and a new sample rate
        r.run (0.5, tone (48000.0, 200.0, 0.5f), 512, true);
        r.proc.reset();
        r.proc.prepareToPlay (96000.0, 256);
        r.rate = 96000.0;
        r.run (0.5, tone (96000.0, 200.0, 0.5f), 256);
        CHECK (r.loudest() < 1.0, "bypass, reset and a new sample rate");
    }
    {
        Runner r (48000.0);
        setReal (param (r.proc, mix), 0.0f);
        r.proc.prepareToPlay (48000.0, 512);
        r.run (0.1, [] (long i, float& l, float& rr) { l = rr = i == 1000 ? 0.6f : 0.0f; });
        CHECK (r.proc.getLatencySamples() == 0 && std::fabs (r.outL[1000] - 0.6f) < 1e-5f, "no latency: Logic is told %d samples, and the dry sound comes straight through", r.proc.getLatencySamples());
    }
    // A mono track keeps every echo (both sides added up)
    {
        Runner r (48000.0, 1, 1);
        r.proc.setCurrentProgram (8);                                  // Side to Side
        setReal (param (r.proc, mix), 1.0f);
        r.run (4.0, [] (long i, float& l, float& rr) { l = rr = i < 480 ? 0.5f * (float) std::sin (0.1 * (double) i) : 0.0f; });
        int there = 0;
        for (int k = 1; k <= 5; ++k) if (rmsOf (r.outL, (size_t) (24000 * k), (size_t) (24000 * k + 720)) > 0.02 * std::pow (0.75, k)) ++there;
        CHECK (there == 5, "mono: every repeat of Side to Side is heard (%d of 5)", there);
    }
    // A synced Size follows Logic's tempo, also when it changes
    {
        Runner r (48000.0);
        r.proc.setCurrentProgram (7);                                  // On the Grid: 1/2
        auto seconds = [&] { const auto w = r.proc.getEngine().settingsNow(); return w.longest (0); };
        r.head.bpm = 96.0;
        r.run (1.0, {});
        CHECK (std::fabs (seconds() - 2.0 * 60.0 / 96.0) < 0.001, "Size at 1/2, 96 bpm: %.1f ms", seconds() * 1000.0);
        CHECK (param (r.proc, size)->getText (param (r.proc, size)->getValue(), 50) == "1/2", "Logic reads a synced Size as its note");
        r.head.bpm = 150.0;
        r.run (2.0, {});
        CHECK (std::fabs (seconds() - 2.0 * 60.0 / 150.0) < 0.001, "and at 150 bpm %.1f ms", seconds() * 1000.0);
        r.proc.setCurrentProgram (0);
        CHECK (param (r.proc, size)->getText (param (r.proc, size)->getValue(), 50).endsWith (" ms"), "and a free one as its time (%s)", param (r.proc, size)->getText (param (r.proc, size)->getValue(), 50).toRawUTF8());
    }
    // A synced LFO starts its cycle on Logic's bar line, and the Send pattern steps with the song
    {
        Runner r (48000.0);
        r.head.bpm = 96.0; r.head.ppq = 3.25;
        setReal (param (r.proc, lfoSync[0]), 1.0f);
        setReal (param (r.proc, lfoShape[0]), (float) pk::ShapeSawUp);
        setReal (param (r.proc, lfoRate[0]), pk::divisionKnob (3));
        setReal (param (r.proc, sendPattern), 1.0f);
        int falls = 0, wrong = 0, blocks = 0; double worst = 0.0, last = -2.0;
        r.run (8.0, {}, 240, false, [&] (long)
        {
            const double v = r.proc.getEngine().lfoNow (0), at = r.head.ppq;
            if (v < last - 1.0) { ++falls; worst = std::max (worst, std::fabs (at / 4.0 - std::round (at / 4.0)) * 4.0); }
            last = v;
            if (blocks++ > 0)
            {
                const int want = (int) std::floor ((at - 96.0 / 60.0 / 48000.0) / 0.25 + 1e-7) % 16;
                if (r.proc.getEngine().stepNow() != want || r.proc.getEngine().sendOpen() != pk::Params().step[want]) ++wrong;
            }
        });
        CHECK (falls == 4 && worst < 0.02, "LFO 1 synced to 1 bar at 96 bpm, beats 3.25 to 16: %d cycles, each on its bar line (worst %.3f beats off)", falls, worst);
        CHECK (wrong == 0 && blocks > 1000, "the Send pattern is on the song's 1/16 in every block (%d of %d wrong)", wrong, blocks);
    }
    // The same bounce twice, as Logic does it: prepare, then play from the same place
    {
        std::vector<float> first;
        bool same = true;
        Runner r (44100.0);
        for (int i = 0; i < 2; ++i)
        {
            r.proc.prepareToPlay (44100.0, 512);
            r.head.bpm = 87.0; r.head.ppq = 16.0;
            r.outL.clear(); r.outR.clear();
            const auto src = hits (44100.0, 0.5f);
            r.run (4.0, src);
            if (i == 0) first = r.outL; else same = first == r.outL;
        }
        CHECK (same, "two bounces of the same thing are identical");
    }
}

// ------------------------------------------------------------------------------------------------ 5. the panel

static juce::Component* findById (juce::Component& c, const juce::String& id)
{
    if (c.getComponentID() == id) return &c;
    for (auto* child : c.getChildren())
        if (auto* f = findById (*child, id)) return f;
    return nullptr;
}

// Draws the whole panel once with the text recorder on and hands back every text on it.
static std::vector<PkStyle::DrawnText> drawnTexts (Proc& proc)
{
    std::vector<PkStyle::DrawnText> rec;
    PkStyle::textRecorder() = &rec;
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto* e = dynamic_cast<PhonyPlekxAudioProcessorEditor*> (ed.get());
        e->getPanel().refresh();
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
    }
    PkStyle::textRecorder() = nullptr;
    return rec;
}

// .. and checks every text fits the panel and touches no other.
static int checkTexts (Proc& proc, const char* state)
{
    const auto rec = drawnTexts (proc);
    int bad = 0;
    for (size_t i = 0; i < rec.size(); ++i)
    {
        const auto& a = rec[i];
        if (a.box.getX() < 2.0f || a.box.getRight() > PkStyle::panelW - 2.0f || a.box.getY() < 2.0f || a.box.getBottom() > PkStyle::panelH - 2.0f)
        {
            if (++bad < 6) std::printf ("  %s: text \"%s\" leaves the panel\n", state, a.text.toRawUTF8());
        }
        for (size_t j = i + 1; j < rec.size(); ++j)
            if (a.box.expanded (0.5f).intersects (rec[j].box) && ! (a.box == rec[j].box && a.text == rec[j].text))
                if (++bad < 12)
                    std::printf ("  %s: \"%s\" (%.1f,%.1f %.1fx%.1f) touches \"%s\" (%.1f,%.1f %.1fx%.1f)\n", state, a.text.toRawUTF8(),
                                 a.box.getX(), a.box.getY(), a.box.getWidth(), a.box.getHeight(), rec[j].text.toRawUTF8(),
                                 rec[j].box.getX(), rec[j].box.getY(), rec[j].box.getWidth(), rec[j].box.getHeight());
    }
    CHECK (bad == 0 && rec.size() > 60, "%s: all %zu texts drawn fit the panel and none touches another (%d problems)", state, rec.size(), bad);
    return (int) rec.size();
}

static void testPanel()
{
    using namespace PkStyle;
    using namespace PkParams;
    const float tw = titleWidth();
    CHECK (tw > 60.0f && tw <= titleRight - titleLeft, "title width %.1f fits the title area (%.0f)", tw, titleRight - titleLeft);
    std::printf ("title \"PHONY PLEKX\": %.1f of %.0f panel units\n", tw, titleRight - titleLeft);

    for (int z = 0; z < Proc::kNumZooms; ++z)
    {
        Proc proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        const float s = Proc::kZooms[z];
        CHECK (ed != nullptr && ed->getWidth() == juce::roundToInt (panelW * s) && ed->getHeight() == juce::roundToInt (panelH * s),
               "zoom %.0f%%: window %d x %d", s * 100.0f, ed->getWidth(), ed->getHeight());
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        int spill = 0, inside = 0, first = 1 << 20, last = 0;
        for (int y = (int) (10 * s); y < (int) (42 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) { ++inside; first = std::min (first, x); last = std::max (last, x); }
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        const float middle = 0.5f * (float) (first + last) / s;
        CHECK (inside > 60 && spill == 0, "zoom %.0f%%: title drawn between its ornaments (%d lit pixels inside, %d outside)", s * 100.0f, inside, spill);
        CHECK (std::fabs (middle - 500.0f) < 2.0f, "zoom %.0f%%: title centred (%.1f)", s * 100.0f, middle);
    }

    Proc proc;
    std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
    auto* ed = dynamic_cast<PhonyPlekxAudioProcessorEditor*> (edBase.get());
    CHECK (ed != nullptr, "the panel opens");
    if (ed == nullptr) return;
    auto& panel = ed->getPanel();
    auto live = [&panel] (const char* id) { auto* c = findById (panel, id); return c != nullptr && c->isEnabled(); };

    // Every control is on the panel, inside it, and no two overlap
    {
        int missing = 0;
        for (auto* p : allParams (proc)) if (findById (panel, p->paramID) == nullptr) { ++missing; std::printf ("  %s is not on the panel\n", p->paramID.toRawUTF8()); }
        CHECK (missing == 0, "all %d controls are on the panel", kNumControls);
        std::vector<juce::Component*> cs;
        for (auto* c : panel.getChildren()) if (c != &panel.getBackdrop()) cs.push_back (c);
        int overlaps = 0, outside = 0;
        for (size_t i = 0; i < cs.size(); ++i)
        {
            if (! juce::Rectangle<int> (0, 0, panelW, panelH).contains (cs[i]->getBounds())) ++outside;
            for (size_t j = i + 1; j < cs.size(); ++j)
                if (cs[i]->getBounds().intersects (cs[j]->getBounds()))
                    if (++overlaps < 9) std::printf ("  %s overlaps %s\n", cs[i]->getComponentID().toRawUTF8(), cs[j]->getComponentID().toRawUTF8());
        }
        CHECK (overlaps == 0 && (int) cs.size() == kNumControls + 3, "no two of the %zu controls overlap (%d overlaps)", cs.size(), overlaps);
        CHECK (outside == 0, "every control is inside the panel");
    }

    // Dimming
    {
        auto dimmedNow = [&] { int n = 0; for (auto* p : allParams (proc)) if (! live (p->paramID.toRawUTF8())) ++n; return n; };
        // first load: the Moves without a source (5), LFO 2 (3), the pattern's length and steps (17)
        CHECK (dimmedNow() == 25 && ! live (moveAmount[pk::ToSize]) && live (moveAmount[pk::ToPlexus]) && ! live (lfoRate[1]) && live (lfoRate[0]) && live (followGain) && ! live (step[0]) && live (sendPattern),
               "first load: what does nothing is dimmed (%d)", dimmedNow());
        setReal (param (proc, moveSource[pk::ToSize]), (float) pk::MoveLfo2);
        setReal (param (proc, sendPattern), 1.0f);
        panel.refresh();
        CHECK (live (moveAmount[pk::ToSize]) && live (lfoRate[1]) && live (step[15]) && live (sendLength) && dimmedNow() == 4, "a source chosen lights its Move and its LFO; the pattern switched on lights its steps (%d dimmed)", dimmedNow());
        setReal (param (proc, skewMode), 0.0f);
        setReal (param (proc, send), 0.0f);
        panel.refresh();
        CHECK (! live (skewSize) && ! live ("clear") && ! live (step[0]) && ! live (sendPattern) && live (send) && live (skewMode), "Skew off dims its knobs and Clear; Send closed dims the pattern");
        // Clear, a step, and Send's lamp
        setReal (param (proc, skewMode), 1.0f); setReal (param (proc, send), 1.0f);
        setReal (param (proc, skewPlexus), 0.3f); setReal (param (proc, skewSize), -0.2f); setReal (param (proc, skewColor), 0.1f);
        panel.refresh();
        if (auto* b = dynamic_cast<PkButton*> (findById (panel, "clear"))) b->press();
        CHECK (realValue (param (proc, skewPlexus)) == 0.0f && realValue (param (proc, skewSize)) == 0.0f && realValue (param (proc, skewColor)) == 0.0f && realValue (param (proc, skewMode)) == 1.0f, "Clear sets the three skews to 0");
        if (auto* s = dynamic_cast<PkStep*> (findById (panel, step[1]))) s->set (true);
        CHECK (realValue (param (proc, step[1])) > 0.5f, "a step pressed is on");
        if (auto* lamp = dynamic_cast<PkSegments*> (findById (panel, send))) lamp->press();
        CHECK (realValue (param (proc, send)) < 0.5f, "Send's lamp closes it");
        proc.setCurrentProgram (0);
        panel.refresh();
    }
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the panel's fixed artwork is stored as a picture");

    // Every knob's value text fits its room over the whole range, and neighbours cannot meet
    {
        int tooWide = 0;
        float widest = 0.0f;
        for (const auto& k : PhonyPlekxPanel::knobInfo())
        {
            juce::StringArray texts;
            for (float sync : { 0.0f, 1.0f })
            {
                setReal (param (proc, sizeSync), sync);
                for (int i = 0; i < 2; ++i) setReal (param (proc, lfoSync[i]), sync);
                for (float px : { 0.0f, 0.5f, 1.0f }) { setReal (param (proc, plexus), px); for (int i = 0; i <= 400; ++i) texts.add (param (proc, k.id)->getText ((float) i / 400.0f, 100)); }
            }
            for (const auto& t : texts)
            {
                const float tw2 = textWidth (t, 9.5f);
                widest = std::max (widest, tw2 / k.room);
                if (tw2 > k.room && ++tooWide < 5) std::printf ("  %s: \"%s\" is %.1f wide, room %.0f\n", k.id, t.toRawUTF8(), tw2, k.room);
            }
        }
        CHECK (tooWide == 0, "every knob's value fits its room over its whole range (%d too wide; fullest %.0f%%)", tooWide, widest * 100.0f);
        const auto& ks = PhonyPlekxPanel::knobInfo();
        int close = 0;
        for (size_t i = 0; i < ks.size(); ++i)
            for (size_t j = i + 1; j < ks.size(); ++j)
                if (std::fabs (ks[i].valueY - ks[j].valueY) < 2.0f && std::fabs (ks[i].x - ks[j].x) < 0.5f * (ks[i].room + ks[j].room)) { ++close; std::printf ("  rooms of %s and %s meet\n", ks[i].id, ks[j].id); }
        CHECK (close == 0, "the rooms for the values never overlap");
        proc.setCurrentProgram (0);
    }
    // Every menu entry fits its pill
    {
        int tooWide = 0, entries = 0;
        for (auto* m : panel.getMenus())
            for (int i = 0; i < m->numEntries(); ++i)
            {
                ++entries;
                const float tw2 = widthOf (m->shownTextFor (i), m->menuFont());
                if (tw2 > m->textRoom() && ++tooWide < 12)
                    std::printf ("  menu %s: \"%s\" is %.1f wide, room %.1f\n", m->getComponentID().toRawUTF8(), m->shownTextFor (i).toRawUTF8(), tw2, m->textRoom());
            }
        CHECK (tooWide == 0, "all %d menu entries fit their pills (%d too wide)", entries, tooWide);
    }

    // Every text drawn fits and touches no other: first load, every preset, both ends of every knob
    {
        Proc fresh;
        std::printf ("panel texts: %d drawn at first load, none touching\n", checkTexts (fresh, "first load"));
        for (int i = 1; i < fresh.getNumPrograms(); ++i) { fresh.setCurrentProgram (i); checkTexts (fresh, fresh.getProgramName (i).toRawUTF8()); }
    }
    for (float end : { 0.0f, 1.0f })
    {
        Runner r (48000.0);
        for (auto* p : allParams (r.proc)) p->setValueNotifyingHost (end);
        setReal (param (r.proc, send), 1.0f);
        r.run (2.0, noiseIn (2, 0.9f));
        checkTexts (r.proc, end > 0.5f ? "every control at its top" : "every control at its bottom");
    }

    // Zoom menu
    auto& zoom = panel.getZoomMenu();
    CHECK (zoom.getNumItems() == 5 && zoom.shownText() == "ZOOM 100%", "Zoom menu: %d entries, shows %s", zoom.getNumItems(), zoom.shownText().toRawUTF8());
    zoom.setSelectedId (4, juce::sendNotificationSync);
    CHECK (proc.getZoom() == 3 && ed->getWidth() == juce::roundToInt (panelW * 1.5f), "choosing Zoom 150%% resizes the window (%d)", ed->getWidth());
}

// What the panel shows is what the engine does: the sizes, the echo shape, the Send state; also while Logic is stopped.
static void testShownIsTrue()
{
    using namespace PkParams;
    Runner r (48000.0);
    std::unique_ptr<juce::AudioProcessorEditor> ed (r.proc.createEditor());
    auto& panel = dynamic_cast<PhonyPlekxAudioProcessorEditor&> (*ed).getPanel();
    auto differ = [] (const pk::NetworkSettings& a, const pk::NetworkSettings& b)
    {
        double d = std::fabs (a.couple - b.couple) + std::fabs (a.diffuse - b.diffuse) + std::fabs (a.decay - b.decay);
        for (int s = 0; s < 2; ++s) d += std::fabs (a.plexus[s] - b.plexus[s]) + std::fabs (a.size[s] - b.size[s]) + std::fabs (a.color[s] - b.color[s]);
        return d;
    };
    setReal (param (r.proc, plexus), 0.9f); setReal (param (r.proc, size), 0.8f);
    panel.refresh();
    CHECK (std::fabs (panel.getShownSettings().plexus[0] - 0.9f) < 1e-4 && std::fabs (panel.getShownSettings().size[0] - 0.85) < 1e-4 && std::fabs (panel.getShownSettings().size[1] - 0.75) < 1e-4,
           "before any audio the panel shows what the knobs and Skew ask for");
    setReal (param (r.proc, moveSource[pk::ToSize]), (float) pk::MoveLfo1); setReal (param (r.proc, moveAmount[pk::ToSize]), 0.3f);
    setReal (param (r.proc, lfoRate[0]), pk::lfoKnobFor (0.7f));
    double worst = 0.0, moved = 0.0;
    for (int i = 0; i < 40; ++i)
    {
        r.run (0.05, noiseIn (5, 0.3f));
        panel.refresh();
        worst = std::max (worst, differ (panel.getShownSettings(), r.proc.getEngine().settingsNow()));
        moved = std::max (moved, std::fabs (panel.getShownSettings().size[0] - 0.85));
    }
    CHECK (worst == 0.0 && moved > 0.1, "while it plays the panel follows the engine, movement included (%.4f off, moved %.2f)", worst, moved);
    pk::EchoShape mine;
    mine.draw (panel.getShownSettings(), pk::EchoShape::secondsFor (panel.getShownSettings()));
    double off = 0.0; for (int s = 0; s < 2; ++s) for (int c = 0; c < pk::EchoShape::kColumns; ++c) off = std::max (off, (double) std::fabs (mine.column (s, c) - panel.getShape().column (s, c)));
    CHECK (off == 0.0, "the echo shape drawn is the network's own (%.4f off)", off);
    for (int i = 0; i < 12; ++i) panel.refresh();
    CHECK (std::fabs (panel.getShownSettings().size[0] - 0.85) < 1e-4, "when Logic stops sending sound the panel goes back to the knobs");
}

// ------------------------------------------------------------------------------------------------ 8. read-outs

// A number that was never rounded, such as "Q 13.1951": more than 2 decimals, or more than 4 digits altogether.
// (The longest wanted ones have 4: "16.00 kHz".)
static bool longNumber (const juce::String& t)
{
    int digits = 0, decimals = 0;
    bool point = false;
    for (auto c = t.getCharPointer(); ! c.isEmpty();)
    {
        const juce::juce_wchar ch = c.getAndAdvance();
        if (juce::CharacterFunctions::isDigit (ch)) { ++digits; if (point) ++decimals; }
        else if (ch == '.' && digits > 0 && ! point) point = true;
        else { digits = 0; decimals = 0; point = false; }
        if (decimals > 2 || digits > 4) return true;
    }
    return false;
}

static void testReadouts()
{
    using namespace PkParams;
    for (const char* t : { "Q 13.1951", "0.12345 Hz", "12345 ms" }) CHECK (longNumber (t), "the check catches \"%s\"", t);
    for (const char* t : { "1.25 s", "269 ms", "-10.5 dB", "1/16 T", "100%", "1 bar" }) CHECK (! longNumber (t), "and lets \"%s\" pass", t);

    int bad = 0;
    long read = 0;
    juce::StringArray named;                                        // each faulty read-out is named once
    auto look = [&] (const juce::String& t, const juce::String& where)
    {
        ++read;
        if (! longNumber (t)) return;
        ++bad;
        if (! named.contains (where) && named.size() < 60)
        {
            named.add (where);
            std::printf ("  long number: %s shows \"%s\"\n", where.toRawUTF8(), t.toRawUTF8());
        }
    };
    Proc proc;
    auto setSync = [&] (float on)
    {
        setReal (param (proc, sizeSync), on);
        for (int i = 0; i < 2; ++i) setReal (param (proc, lfoSync[i]), on);
    };

    // What Logic is given (the control, its automation): every control over its whole range, Sync off and on
    for (float sync : { 0.0f, 1.0f })
    {
        setSync (sync);
        for (auto* p : allParams (proc))
            for (int i = 0; i <= 10000; ++i) look (p->getText ((float) i / 10000.0f, 128), "Logic, " + p->paramID);
    }
    // What a knob's pop-up shows while it is turned
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto& panel = dynamic_cast<PhonyPlekxAudioProcessorEditor&> (*ed).getPanel();
        int popups = 0;
        for (float sync : { 0.0f, 1.0f })
        {
            setSync (sync);
            for (const auto& k : PhonyPlekxPanel::knobInfo())
                if (auto* s = dynamic_cast<juce::Slider*> (findById (panel, k.id)))
                {
                    ++popups;
                    for (int i = 0; i <= 1000; ++i)
                        look (s->getTextFromValue (s->getMinimum() + (s->getMaximum() - s->getMinimum()) * (double) i / 1000.0), juce::String ("pop-up, ") + k.id);
                }
        }
        CHECK (popups == 2 * (int) PhonyPlekxPanel::knobInfo().size(), "every knob's pop-up was read (%d)", popups);
    }
    // Everything written on the panel: all controls stepped together over their ranges, then every preset
    for (float sync : { 0.0f, 1.0f })
        for (int i = 0; i <= 100; ++i)
        {
            for (auto* p : allParams (proc)) p->setValueNotifyingHost ((float) i / 100.0f);
            setSync (sync);
            for (const auto& t : drawnTexts (proc)) look (t.text, "the panel");
        }
    for (int i = 0; i < proc.getNumPrograms(); ++i)
    {
        proc.setCurrentProgram (i);
        for (const auto& t : drawnTexts (proc)) look (t.text, "panel, " + proc.getProgramName (i));
    }
    CHECK (bad == 0, "no read-out shows a long number (%d of %ld do)", bad, read);

    std::printf ("read-outs: %ld read (Logic, pop-ups, panel), %d with a long number\n", read, bad);
    auto says = [&] (const char* id, float v) { return param (proc, id)->getText (param (proc, id)->convertTo0to1 (v), 64); };
    CHECK (says (color, pk::kColorNeutral) == "neutral" && says (color, 0.0f) == "100% darker" && says (color, 1.0f) == "100% brighter", "Color's words");
    CHECK (says (decay, 0.93f) == "endless" && says (decay, 1.0f) == "beyond", "Decay's words");
    CHECK (says (level, pk::kLevelUnity) == "0.0 dB" && says (out, 1.0f) == "+12 dB" && says (out, 0.0f) == "-inf dB", "Level's and Out's");
    CHECK (says (plexus, 0.58f) == "58% echo", "Plexus's");
}

// ------------------------------------------------------------------------------------------------ 6. presets

static void testPresets()
{
    using namespace PkParams;
    Proc proc;
    CHECK (proc.getNumPrograms() == pk::presets::kNumPresets && proc.getProgramName (0) == "First Load" && proc.getProgramName (13) == "Endless Wash", "Logic's preset list: %d presets", proc.getNumPrograms());
    int exact = 0;
    for (int i = 0; i < proc.getNumPrograms(); ++i)
    {
        Proc want;
        want.writeParams (pk::presets::presetParams (i));
        for (auto* p : allParams (proc)) p->setValueNotifyingHost (0.77f);          // whatever was there before
        proc.setCurrentProgram (i);
        auto a = allParams (proc), b = allParams (want);
        bool same = true;
        for (size_t k = 0; k < a.size(); ++k) if (std::fabs (realValue (a[k]) - realValue (b[k])) > 1.0e-5f) { same = false; std::printf ("  preset %d: %s\n", i, a[k]->paramID.toRawUTF8()); }
        // and what the engine is given is the table's
        const auto got = proc.readParams(), table = pk::presets::presetParams (i);
        auto near = [] (float x, float y) { return std::fabs (x - y) < 1e-5f; };
        same = same && near (got.level, table.level) && near (got.mix, table.mix) && near (got.couple, table.couple) && near (got.plexus, table.plexus) && near (got.size, table.size)
            && near (got.diffuse, table.diffuse) && near (got.decay, table.decay) && near (got.color, table.color) && near (got.out, table.out) && got.sizeSync == table.sizeSync
            && got.skewMode == table.skewMode && near (got.skewPlexus, table.skewPlexus) && near (got.skewSize, table.skewSize) && near (got.skewColor, table.skewColor)
            && got.send == table.send && got.pattern == table.pattern && got.stepLength == table.stepLength && near (got.followGain, table.followGain) && near (got.followSpeed, table.followSpeed);
        for (int s = 0; s < pk::kSteps; ++s) same = same && got.step[s] == table.step[s];
        for (int k = 0; k < 2; ++k) same = same && near (got.lfoRate[k], table.lfoRate[k]) && got.lfoShape[k] == table.lfoShape[k] && got.lfoSync[k] == table.lfoSync[k];
        for (int k = 0; k < pk::kNumTargets; ++k) same = same && got.source[k] == table.source[k] && near (got.move[k], table.move[k]);
        if (same) ++exact;
        CHECK (proc.getCurrentProgram() == i, "preset %d is the current one", i);
    }
    CHECK (exact == proc.getNumPrograms(), "every preset sets every control as the table says (%d of %d)", exact, proc.getNumPrograms());
    proc.setCurrentProgram (7);
    juce::MemoryBlock block;
    proc.getStateInformation (block);
    Proc b;
    b.setStateInformation (block.getData(), (int) block.getSize());
    compareAll (proc, b, "project with a preset");
    CHECK (b.getCurrentProgram() == 7, "the preset chosen comes back with the project (%d)", b.getCurrentProgram());
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto& panel = dynamic_cast<PhonyPlekxAudioProcessorEditor&> (*ed).getPanel();
        auto* menu = dynamic_cast<PkMenu*> (findById (panel, "preset"));
        CHECK (menu != nullptr && menu->getNumItems() == pk::presets::kNumPresets && menu->shownText() == "ON THE GRID", "the panel's Preset menu shows the preset");
        proc.setCurrentProgram (9);
        panel.refresh();
        CHECK (menu->shownText() == "DUB SEND", "a preset chosen in Logic shows on the panel (%s)", menu->shownText().toRawUTF8());
        menu->setSelectedId (14, juce::sendNotificationSync);
        CHECK (proc.getCurrentProgram() == 13 && realValue (param (proc, decay)) > 0.999f, "choosing Endless Wash on the panel loads it");
    }
    Proc a, d;
    a.setCurrentProgram (0);
    compareAll (d, a, "preset First Load against the first load");
}

// ------------------------------------------------------------------------------------------------ drawing cost

static void testDrawingCost()
{
    Runner r (48000.0);
    r.run (2.0, noiseIn (4, 0.4f));
    for (int z : { 1, 4 })
    {
        r.proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> edBase (r.proc.createEditor());
        auto* ed = dynamic_cast<PhonyPlekxAudioProcessorEditor*> (edBase.get());
        if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
        const float s = Proc::kZooms[z];
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::RectangleList<int> live;
        for (const auto& a : PhonyPlekxPanel::liveAreas())
            live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            double best = 1.0e9;
            for (int i = 0; i < n; ++i)
            {
                const auto t0 = std::chrono::steady_clock::now();
                juce::Graphics g (img);
                if (liveOnly) g.reduceClipRegion (live);
                ed->paintEntireComponent (g, true);
                best = std::min (best, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
            }
            return best;
        };
        auto& backdrop = ed->getPanel().getBackdrop();
        backdrop.setBufferedToImage (false);
        const double whole = timeIt (false, 20);
        backdrop.setBufferedToImage (true);
        const double tick = timeIt (true, 60);
        std::printf ("drawing at zoom %.0f%%: live update %.2f ms, whole panel every time %.2f ms\n", s * 100.0f, tick, whole);
        CHECK (tick < 0.6 * whole, "zoom %.0f%%: the live update (%.2f ms) is much lighter than drawing the whole panel (%.2f ms)", s * 100.0f, tick, whole);
        CHECK (tick < 8.0, "zoom %.0f%%: the live update takes %.2f ms (limit 8 ms; 30 updates a second)", s * 100.0f, tick);
    }
}

// Everything the live update draws lies inside the areas that are redrawn (otherwise old marks would stay on the panel).
static void testLiveAreas()
{
    Runner r (48000.0);
    std::unique_ptr<juce::AudioProcessorEditor> edBase (r.proc.createEditor());
    auto& panel = dynamic_cast<PhonyPlekxAudioProcessorEditor&> (*edBase).getPanel();
    juce::RectangleList<int> live;
    for (const auto& a : PhonyPlekxPanel::liveAreas()) live.add (a);
    for (const auto& k : PhonyPlekxPanel::knobInfo()) live.add (PhonyPlekxPanel::valueArea (k));
    live.add (PhonyPlekxPanel::presetLineArea());
    live.add (PhonyPlekxPanel::shapeArea());
    int stray = 0;
    for (int round = 0; round < 3; ++round)
    {
        if (round == 1) r.run (3.0, noiseIn (4, 0.9f));
        if (round == 2) { r.proc.setCurrentProgram (12); setReal (param (r.proc, "sendPattern"), 1.0f); r.run (2.0, noiseIn (4, 0.9f)); }
        panel.refresh();
        juce::Image img (juce::Image::ARGB, PkStyle::panelW, PkStyle::panelH, true);
        { juce::Graphics g (img); panel.paintOverChildren (g); }
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
                if (img.getPixelAt (x, y).getAlpha() > 24 && ! live.containsPoint (x, y)) if (++stray < 6) std::printf ("  live drawing outside its areas at %d, %d\n", x, y);
    }
    CHECK (stray == 0, "everything drawn live lies inside the areas that are redrawn (%d stray pixels)", stray);
}

// ------------------------------------------------------------------------------------------------ 7. automation, CPU

static void testAutomation()
{
    for (double sr : { 44100.0, 96000.0, 192000.0 })
    {
        Runner r (sr);
        std::mt19937 g (77u + (unsigned) sr);
        auto ps = allParams (r.proc);
        r.run (20.0, noiseIn (3, 0.9f), 512, false, [&] (long)
        {
            for (auto* p : ps)
                if (std::uniform_int_distribution<int> (0, 7) (g) == 0)
                    p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        });
        CHECK (r.loudest() < 1.0, "heavy automation of every control for 20 s at %.0f Hz: below full scale (%.2f)", sr, r.loudest());
        std::printf ("heavy automation, every control, %.0f Hz: max output %.2f\n", sr, r.loudest());
    }
}

static void testCpu()
{
    Runner r (48000.0);
    r.proc.setCurrentProgram (13);
    const auto t0 = std::chrono::steady_clock::now();
    r.run (10.0, noiseIn (1, 0.5f));
    const double pct = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 10.0 * 100.0;
    std::printf ("plugin cpu, Endless Wash, 48 kHz stereo, 512 block: %.2f%% of one core (includes this test's own bookkeeping)\n", pct);
    CHECK (pct < 10.0, "plugin CPU %.2f%%", pct);
}

// ------------------------------------------------------------------------------------------------ pictures of the panel

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (Proc& proc, const char* name)
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        dynamic_cast<PhonyPlekxAudioProcessorEditor&> (*editor).getPanel().refresh();
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (dir.getChildFile (name));
        out.setPosition (0);
        out.truncate();
        png.writeImageToStream (image, out);
    };
    using namespace PkParams;
    { Proc p; shoot (p, "panel-first-load-100.png"); }
    {
        // the approved draft's settings, as it was drawn
        Runner r (48000.0);
        setReal (param (r.proc, moveAmount[pk::ToPlexus]), 0.12f); setReal (param (r.proc, lfoRate[0]), pk::lfoKnobFor (0.12f));
        setReal (param (r.proc, moveSource[pk::ToSize]), 2.0f); setReal (param (r.proc, moveAmount[pk::ToSize]), 0.05f);
        setReal (param (r.proc, moveAmount[pk::ToDecay]), -0.2f); setReal (param (r.proc, sendPattern), 1.0f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (r.proc.createEditor());
        auto& panel = dynamic_cast<PhonyPlekxAudioProcessorEditor&> (*ed).getPanel();
        const auto src = hits (48000.0, 0.8f);
        for (int i = 0; i < 120; ++i) { r.run (1.0 / 30.0, src); panel.refresh(); }
        juce::PNGImageFormat png;
        auto save = [&] (const char* name) { juce::FileOutputStream f (dir.getChildFile (name)); f.setPosition (0); f.truncate(); png.writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), f); };
        save ("panel-as-the-draft-playing.png");
        r.proc.setZoom (0); shoot (r.proc, "panel-zoom-75.png");
        r.proc.setZoom (4); shoot (r.proc, "panel-zoom-200.png");
    }
    for (int i : { 1, 7, 9, 12, 13 })
    {
        Runner r (48000.0);
        r.proc.setCurrentProgram (i);
        r.run (3.2, hits (48000.0, 0.7f));
        shoot (r.proc, ("panel-preset-" + juce::String (pk::presets::kInfo[i].name).toLowerCase().replaceCharacter (' ', '-') + "-100.png").toRawUTF8());
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    bool writeGolden = false;
    const juce::File goldenDir (PHONYPLEKX_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") writeGolden = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc)
        {
            writeSnapshots (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[i + 1])));
            return 0;
        }
    }
    {
        Proc proc;
        testControlList (proc, goldenDir, writeGolden);
        if (writeGolden) return 0;
    }
    testSavedProjects (goldenDir);
    testHosting();
    testPanel();
    testShownIsTrue();
    testLiveAreas();
    testPresets();
    testReadouts();
    testDrawingCost();
    testAutomation();
    testCpu();
    std::printf ("plugin checks: %d, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
