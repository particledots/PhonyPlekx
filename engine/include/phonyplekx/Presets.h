// Phony Plekx engine: the factory presets (Logic's preset menu and the panel's), from a small room through echo patterns to an
// endless wash. Header only, plain C++17.
//
// Level matching: each preset's Out is set so that it comes out as loud as the test material goes in, within 1 dB, averaged
// over pink noise, a drum loop and a bass line (each at -18 dB RMS). The engine test measures this on every build ("--match"
// prints the Out that would match). First Load keeps its Out at 0 dB.

#pragma once
#include "Params.h"

namespace pk
{
namespace presets
{
    struct Info
    {
        const char* name;          // Logic's preset menu, and the panel's list
        const char* shortName;     // the panel's menu pill
        const char* line;          // the panel's line about it
    };

    inline constexpr int kNumPresets = 14;
    inline constexpr Info kInfo[kNumPresets] = {
        { "First Load",      "FIRST LOAD",   "Between echo and room." },
        { "Small Room",      "SMALL ROOM",   "Short and close." },
        { "Bright Plate",    "BRIGHT PLATE", "Dense, and loses its lows." },
        { "Long Hall",       "LONG HALL",    "Big, soft and darkening." },
        { "Metal Tank",      "METAL TANK",   "Tiny room, long ring." },
        { "Neither Nor",     "NEITHER NOR",  "Too loose to be a room." },
        { "Scattered Steps", "SCATTERED",    "A few paths, hard edges." },
        { "On the Grid",     "ON THE GRID",  "Every tap on a 1/16." },
        { "Side to Side",    "SIDE TO SIDE", "Every repeat changes sides." },
        { "Dub Send",        "DUB SEND",     "The pattern picks the hits." },
        { "Loud Is Short",   "LOUD IS SHORT", "Blooms when you stop." },
        { "Room to Echo",    "ROOM TO ECHO", "There and back, 8 bars." },
        { "Two Places",      "TWO PLACES",   "Room left, echo right." },
        { "Endless Wash",    "ENDLESS WASH", "Never stops. Decay lets go." },
    };

    // Each preset's Out (dB), from level matching.
    inline constexpr float kOutDb[kNumPresets] = { 0.0f, -2.9f, -1.9f, -3.1f, -4.8f, -3.8f, -3.3f, -3.5f, -4.1f, -1.0f, -2.8f, -3.9f, -3.2f, -3.1f };

    inline Params presetParams (int index)
    {
        Params p;
        if (index > 0)
        {
            // a plain start: nothing moving, nothing skewed
            p.skewMode = SkewOff; p.skewSize = 0.0f;
            for (int t = 0; t < kNumTargets; ++t) { p.source[t] = MoveOff; p.move[t] = 0.0f; }
        }
        auto main = [&p] (float plexus, float size, float diffuse, float decay, float color, float couple, float mix)
        {
            p.plexus = plexus; p.size = size; p.diffuse = diffuse; p.decay = decay; p.color = color; p.couple = couple; p.mix = mix;
        };
        auto move = [&p] (int target, int source, float amount) { p.source[target] = source; p.move[target] = amount; };
        auto lfo = [&p] (int k, float hz, int shape) { p.lfoRate[k] = lfoKnobFor (hz); p.lfoSync[k] = false; p.lfoShape[k] = shape; };
        auto lfoNote = [&p] (int k, int division, int shape) { p.lfoRate[k] = divisionKnob (division); p.lfoSync[k] = true; p.lfoShape[k] = shape; };
        auto note = [&p] (int n) { p.sizeSync = true; p.size = noteKnob (n); };
        auto steps = [&p] (std::initializer_list<int> on) { for (auto& s : p.step) s = false; for (int s : on) p.step[s - 1] = true; };

        switch (index)
        {
            case 1: main (0.00f, 0.28f, 0.70f, 0.40f, 0.50f, 0.50f, 0.36f); break;                                 // Small Room
            case 2: main (0.02f, 0.45f, 0.85f, 0.60f, 0.72f, 0.55f, 0.40f); break;                                 // Bright Plate
            case 3: main (0.10f, 0.74f, 0.90f, 0.64f, 0.44f, 0.60f, 0.42f); break;                                 // Long Hall
            case 4: main (0.16f, 0.03f, 0.10f, 0.78f, 0.58f, 0.35f, 0.42f); break;                                 // Metal Tank
            case 5: main (0.44f, 0.62f, 0.25f, 0.60f, 0.57f, 0.60f, 0.48f);                                        // Neither Nor
                    p.skewMode = SkewOpposite; p.skewPlexus = 0.06f; p.skewSize = 0.04f;
                    lfo (0, 0.05f, ShapeSine); move (ToPlexus, MoveLfo1, 0.10f); break;
            case 6: main (0.74f, 0.58f, 0.04f, 0.50f, 0.56f, 0.75f, 0.46f); break;                                 // Scattered Steps
            case 7: main (1.00f, 0.50f, 0.06f, 0.50f, 0.52f, 0.55f, 0.42f); note (11); break;                      // On the Grid
            case 8: main (1.00f, 0.50f, 0.10f, 0.58f, 0.50f, 1.00f, 0.44f); note (8); break;                       // Side to Side
            case 9: main (0.94f, 0.50f, 0.30f, 0.72f, 0.34f, 0.70f, 0.52f); note (7);                              // Dub Send
                    p.pattern = true; p.stepLength = 3; steps ({ 5, 6, 13, 15 }); break;
            case 10: main (0.30f, 0.66f, 0.65f, 0.74f, 0.52f, 0.60f, 0.50f);                                       // Loud Is Short
                    move (ToDecay, MoveFollow, -0.55f); p.followGain = 0.55f; p.followSpeed = 0.58f; break;
            case 11: main (0.50f, 0.55f, 0.35f, 0.55f, 0.55f, 0.65f, 0.48f);                                       // Room to Echo
                    lfoNote (0, 0, ShapeTriangle); move (ToPlexus, MoveLfo1, 0.50f); break;
            case 12: main (0.50f, 0.58f, 0.40f, 0.56f, 0.54f, 0.25f, 0.48f);                                       // Two Places
                    p.skewMode = SkewOpposite; p.skewPlexus = -0.45f; p.skewSize = -0.08f; p.skewColor = 0.10f; break;
            case 13: main (0.28f, 0.66f, 0.85f, 1.00f, 0.56f, 0.60f, 0.55f);                                       // Endless Wash
                    p.skewMode = SkewOpposite; p.skewPlexus = 0.12f; p.skewSize = 0.10f; p.skewColor = 0.08f;
                    lfo (0, 0.04f, ShapeRandomSmooth); move (ToColor, MoveLfo1, 0.08f); break;
            default: break;
        }
        p.out = gainKnobFor (kOutDb[std::clamp (index, 0, kNumPresets - 1)], kOutUnity);
        return p;
    }
} // namespace presets
} // namespace pk
