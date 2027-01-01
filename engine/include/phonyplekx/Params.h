// Phony Plekx engine: every setting the engine reads, and the curves that turn knob positions into sound settings.
// Plain C++17, no plugin code. The panel's and Logic's read-outs use the same functions, so the number shown is the
// number heard.
//
// The list matches the plugin's control list, which is fixed from the first build (0.1.0): 55 controls.
//
// From the manual: Level's 0 dB at about 2:30, Color's neutral point at 1:00, Plexus up = fewer and less tangled paths, Size a
// room size at one end of Plexus and a repeat rate at the other. Every number that is not in the manual (all times, ranges and
// curves) is this version's own.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pk
{
    inline constexpr int kPaths = 8;                                 // feedback paths on each side

    // ------------------------------------------------------------------------------------------ menus (order fixed forever)

    enum SkewMode { SkewOff = 0, SkewOpposite, SkewTogether };
    enum MoveSource { MoveOff = 0, MoveLfo1, MoveLfo2, MoveFollow, kNumMoveSources };
    enum LfoShape { ShapeSine = 0, ShapeTriangle, ShapeSawUp, ShapeSawDown, ShapeSquare, ShapeRandomSteps, ShapeRandomSmooth, kNumShapes };
    // The controls that can be moved, in the order of their Move controls.
    enum Target { ToPlexus = 0, ToSize, ToDiffuse, ToDecay, ToColor, ToCouple, ToMix, kNumTargets };

    // ------------------------------------------------------------------------------------------ small helpers

    inline float unit (float v) { return std::clamp (v, 0.0f, 1.0f); }
    inline float smooth (float a, float b, float x) { x = unit ((x - a) / (b - a)); return x * x * (3.0f - 2.0f * x); }

    // ------------------------------------------------------------------------------------------ the network's curves

    // The longest path: 18 to 300 ms with Plexus at the room end, 40 ms to 2 s at the echo end (there it is the repeat itself).
    inline constexpr double kRoomMin = 0.018, kRoomMax = 0.300, kEchoMin = 0.040, kEchoMax = 2.0;
    inline double roomSeconds (double s) { return kRoomMin * std::pow (kRoomMax / kRoomMin, s); }
    inline double echoSeconds (double s) { return kEchoMin * std::pow (kEchoMax / kEchoMin, s); }
    // "lock" is Size's Sync (0 off, 1 on): the repeat then is exactly the note from Plexus 80% up, not only at 100%.
    inline double sizeSeconds (double plexus, double size, double lock = 0.0)
    {
        const double echo = plexus + (1.0 - plexus) * lock * (double) smooth (0.5f, 0.8f, (float) plexus);
        return std::exp ((1.0 - echo) * std::log (roomSeconds (size)) + echo * std::log (echoSeconds (size)));
    }
    inline double sizeKnobForEcho (double seconds) { return std::log (std::clamp (seconds, kEchoMin, kEchoMax) / kEchoMin) / std::log (kEchoMax / kEchoMin); }

    // How tangled path k still is, 1 (fully) to 0 (on its own and silent). Path 0 always plays; the others leave one by one,
    // 7 first, as Plexus goes up.
    inline float entangled (int k, float plexus)
    {
        if (k == 0) return 1.0f;
        const float c = 0.93f - 0.77f * (float) (k - 1) / 6.0f;
        return 1.0f - smooth (c - 0.16f, c + 0.06f, plexus);
    }
    inline int pathsPlaying (float plexus)
    {
        int n = 0;
        for (int k = 0; k < kPaths; ++k) if (entangled (k, plexus) > 0.5f) ++n;
        return n;
    }

    // Each path's length as a part of the longest. Couple slides the right side's away from the left's (all the way at 12:00).
    inline constexpr double kRatio[2][kPaths] = { { 1.0, 0.887, 0.793, 0.701, 0.617, 0.543, 0.479, 0.419 },
                                                  { 0.957, 0.913, 0.761, 0.733, 0.587, 0.563, 0.457, 0.439 } };
    inline double pathRatio (int side, int k, float plexus, float couple)
    {
        double r = kRatio[0][k];
        if (side == 1) r += (double) unit (2.0f * couple) * (kRatio[1][k] - kRatio[0][k]);
        if (k == 0) r += (1.0 - r) * (double) smooth (0.3f, 0.8f, plexus);      // at the echo end both sides repeat at the same rate
        return r;
    }
    // The two extra taps on path 0 that make the echo end a multi-tap: where they are, as a part of the repeat.
    inline constexpr int kTaps = 2;
    inline constexpr double kTapAt[2][kTaps] = { { 0.5, 0.75 }, { 0.375, 0.625 } };
    inline constexpr float kTapLevel[kTaps] = { 0.62f, 0.78f };
    inline double tapRatio (int side, int t, float couple) { return kTapAt[0][t] + (side == 1 ? (double) unit (2.0f * couple) * (kTapAt[1][t] - kTapAt[0][t]) : 0.0); }

    // Decay: from the knob to how fast the sound dies, as 1 / (seconds to -60 dB). 0 = endless, below 0 = it grows (until the
    // level control holds it). Bigger rooms and longer repeats last longer at the same setting.
    inline constexpr float kEndlessFrom = 0.92f, kBeyondFrom = 0.95f;
    inline double decayRate (float v, double longest, float plexus)
    {
        v = unit (v);
        constexpr float bend = 0.86f;
        constexpr double slowest = 30.0;
        const double quickest = 0.22 * std::pow (2.6, (double) plexus), scale = std::pow (0.25 / longest, 0.62);
        if (v < bend)          return scale / (quickest * std::pow (slowest / quickest, (double) v / bend));
        if (v < kEndlessFrom)  return scale / slowest * (1.0 - (double) (v - bend) / (kEndlessFrom - bend));
        if (v < kBeyondFrom)   return 0.0;
        return -0.35 * scale * (double) (v - kBeyondFrom) / (1.0 - kBeyondFrom);
    }

    // Color: neutral at 1:00. How much darker (below) or brighter (above), 0 .. 1.
    inline constexpr float kColorNeutral = 0.611f, kColorRest = 0.005f;
    inline float darker (float c)   { return unit ((kColorNeutral - kColorRest - c) / (kColorNeutral - kColorRest)); }
    inline float brighter (float c) { return unit ((c - kColorNeutral - kColorRest) / (1.0f - kColorNeutral - kColorRest)); }

    // ------------------------------------------------------------------------------------------ the other curves

    // Level: 0 dB at 2:30 (the manual), +12 dB at full. Out: 0 dB at 0.72 (as in Disperson Delayed), +12 dB at full.
    inline constexpr float kLevelUnity = 0.78f, kOutUnity = 0.72f;
    inline float gainAt (float v, float unity)
    {
        v = unit (v);
        if (v <= unity) { const float r = v / unity; return r * r * r; }
        return std::pow (10.0f, 12.0f * (v - unity) / (1.0f - unity) / 20.0f);
    }
    inline float gainDb (float v, float unity) { const float g = gainAt (v, unity); return g <= 1.0e-6f ? -120.0f : 20.0f * std::log10 (g); }
    inline float gainKnobFor (float dB, float unity)
    {
        if (dB <= 0.0f) return unity * std::pow (10.0f, dB / 60.0f);
        return unity + (1.0f - unity) * std::min (dB, 12.0f) / 12.0f;
    }

    // Mix (0..1): both at full in the middle; only the dry sound at 0, only the network at 1.
    inline float dryGain (float m) { return std::min (1.0f, 2.0f * (1.0f - unit (m))); }
    inline float wetGain (float m) { return std::min (1.0f, 2.0f * unit (m)); }

    // Size's Sync: one of these note lengths (in beats, a bar is 4 beats). One that does not fit in 40 ms to 2 s falls back.
    inline constexpr int kNumNotes = 14;
    inline constexpr double kNoteBeats[kNumNotes] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0, 4.0 / 3.0, 1.5, 2.0, 3.0, 4.0 };
    inline constexpr const char* kNoteNames[kNumNotes] = { "1/32", "1/16 T", "1/16", "1/8 T", "1/16 D", "1/8", "1/4 T", "1/8 D", "1/4", "1/2 T", "1/4 D", "1/2", "1/2 D", "1 bar" };
    inline int noteIndex (float v) { return std::clamp ((int) (unit (v) * (float) kNumNotes), 0, kNumNotes - 1); }
    inline float noteKnob (int i) { return ((float) i + 0.5f) / (float) kNumNotes; }
    inline double beatSeconds (double bpm) { return 60.0 / std::clamp (bpm, 20.0, 999.0); }
    inline int noteIndexUsed (float v, double bpm)
    {
        int i = noteIndex (v);
        const double beat = beatSeconds (bpm);
        while (i > 0 && kNoteBeats[i] * beat > kEchoMax + 1.0e-9) --i;
        while (i < kNumNotes - 1 && kNoteBeats[i] * beat < kEchoMin - 1.0e-9) ++i;
        return i;
    }
    // The Size position really used: the knob's, or the one whose repeat (Plexus at full) is exactly the note.
    inline double sizeUsed (float v, bool sync, double bpm)
    {
        return sync ? sizeKnobForEcho (kNoteBeats[noteIndexUsed (v, bpm)] * beatSeconds (bpm)) : (double) unit (v);
    }

    // The Send pattern's step lengths (in beats).
    inline constexpr int kSteps = 16, kNumStepLengths = 6;
    inline constexpr double kStepBeats[kNumStepLengths] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    inline constexpr const char* kStepNames[kNumStepLengths] = { "1/4", "1/8", "1/8 T", "1/16", "1/16 T", "1/32" };

    inline float lfoHz (float v) { return 0.01f * std::pow (2000.0f, unit (v)); }                 // 0.01 .. 20 Hz
    inline float lfoKnobFor (float hz) { return std::log (std::clamp (hz, 0.01f, 20.0f) / 0.01f) / std::log (2000.0f); }
    inline constexpr int kNumDivisions = 16;                                                     // LFO Sync: one cycle, slowest first
    inline constexpr double kDivisionBeats[kNumDivisions] = { 32.0, 16.0, 8.0, 4.0, 2.0, 1.5, 4.0 / 3.0, 1.0, 0.75, 2.0 / 3.0,
                                                              0.5, 0.375, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    inline constexpr const char* kDivisionNames[kNumDivisions] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4 D", "1/2 T", "1/4",
                                                                   "1/8 D", "1/4 T", "1/8", "1/16 D", "1/8 T", "1/16", "1/16 T", "1/32" };
    inline int divisionIndex (float v) { return std::clamp ((int) (unit (v) * (float) kNumDivisions), 0, kNumDivisions - 1); }
    inline float divisionKnob (int i) { return ((float) i + 0.5f) / (float) kNumDivisions; }

    inline float followGainDb (float v) { return -12.0f + 36.0f * unit (v); }
    inline float followMs (float v) { return 5.0f * std::pow (400.0f, unit (v)); }                // 5 ms .. 2 s

    inline void formatSeconds (double s, char* buf, int size)
    {
        if (s >= 99.5) std::snprintf (buf, (size_t) size, "99+ s");
        else if (s >= 9.95) std::snprintf (buf, (size_t) size, "%.0f s", s);
        else if (s >= 0.9995) std::snprintf (buf, (size_t) size, "%.2f s", s);
        else std::snprintf (buf, (size_t) size, "%.0f ms", s * 1000.0);
    }

    // ------------------------------------------------------------------------------------------ settings

    struct Params
    {
        // The first-load sound: between an echo and a room, drifting a little, the left side a bit bigger than the right.
        float level = kLevelUnity, mix = 0.45f, couple = 0.60f, plexus = 0.58f, size = 0.60f, diffuse = 0.34f, decay = 0.52f, color = 0.54f;
        float out = kOutUnity;
        bool sizeSync = false;

        int skewMode = SkewOpposite;
        float skewPlexus = 0.0f, skewSize = 0.05f, skewColor = 0.0f;           // -0.5 .. +0.5 of the knob's travel, left up and right down

        bool send = true, pattern = false;
        int stepLength = 3;                                                   // 1/16
        bool step[kSteps] = { true, false, false, true, false, false, true, false, false, false, true, false, false, true, true, false };

        float lfoRate[2] = { 0.2357f, 0.28125f };                             // 0.06 Hz; 1/2 with Sync
        int lfoShape[2] = { ShapeSine, ShapeRandomSmooth };
        bool lfoSync[2] = { false, true };
        float followGain = 0.5f, followSpeed = 0.4824f;                       // +6 dB, 90 ms

        int source[kNumTargets] = { MoveLfo1, MoveOff, MoveOff, MoveFollow, MoveOff, MoveOff, MoveOff };
        float move[kNumTargets] = { 0.08f, 0.0f, 0.0f, -0.08f, 0.0f, 0.0f, 0.0f };    // -1 .. 1 of the knob's travel
    };
} // namespace pk
