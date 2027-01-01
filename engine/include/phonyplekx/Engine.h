// Phony Plekx engine: a stereo space that moves without a break between a reverb and a multi-tap echo. Plain C++17, no
// plugin code. Inspired by the Make Noise soundhack Plexiphon (not a copy, not affiliated).
//
//   track ─► Level ─┬─► Send (button, pattern) ─► the network (Network.h) ─┐
//                   │                                                      ├─► Mix ─► Out ─► safety limiter ─► out
//                   └──────────────────────── dry ─────────────────────────┘                                   │
//   movement: two LFOs and a follower of the output ◄───────────────────────────────────────────────────────────┘
//
// From the manual: Level comes before the dry sound too, Send only opens the way into the network, Skew spreads Plexus, Size
// and Color between the sides, and the follower reads the output.
//
// Random shapes are always the same ones, and every free-running movement starts from the song's position when Logic starts to
// play, so the same bounce gives the same sound. No latency.

#pragma once

#include "Network.h"

#include <atomic>

namespace pk
{
    class Engine
    {
    public:
        Engine();
        void prepare (double sampleRate);
        void reset();

        // Audio thread only.
        void setParams (const Params& p) { params = p; }
        void setTransport (double bpm, bool playing, double ppq);         // ppq < -1e6: not known
        // inR may be nullptr (a mono track). Never writes to the inputs.
        void process (const float* inL, const float* inR, float* outL, float* outR, int numSamples);

        std::size_t memoryBytes() const { return network.memoryBytes(); }

        // For the panel (any thread).
        NetworkSettings settingsNow() const;                              // what the network is doing, movement and Skew included
        static NetworkSettings settingsAtRest (const Params&, double bpm);   // .. and what the knobs and Skew alone ask for
        unsigned blocksPlayed() const   { return shownBlocks.load (std::memory_order_relaxed); }        // stands still while no audio runs
        float mixNow() const            { return shownMix.load (std::memory_order_relaxed); }
        float outPeak (int s) const     { return shownOut[s].load (std::memory_order_relaxed); }
        float lfoNow (int k) const      { return shownLfo[k].load (std::memory_order_relaxed); }        // -1 .. 1
        float followNow() const         { return shownFollow.load (std::memory_order_relaxed); }        // 0 .. 1
        bool sendOpen() const           { return shownOpen.load (std::memory_order_relaxed); }
        int stepNow() const             { return shownStep.load (std::memory_order_relaxed); }          // 0 .. 15

        static float lfoValue (int shape, double phase, int lfo);          // -1 .. 1; phase counts whole cycles

    private:
        // A knob, and apart from it its movement (which may be quicker), both smoothed.
        struct Moved
        {
            float knobA = 0.0f, knobB = 0.0f, moveA = 0.0f, moveB = 0.0f;
            void to (float knob, float move, float slow, float quick)
            {
                knobA += slow * (knob - knobA);   knobB += slow * (knobA - knobB);
                moveA += quick * (move - moveA);  moveB += quick * (moveA - moveB);
            }
            void jump (float knob, float move) { knobA = knobB = knob; moveA = moveB = move; }
            float now() const { return unit (knobB + moveB); }
        };

        void control (bool jump);
        void publish();
        float sourceValue (int source) const;

        Params params;
        double sr = 48000.0;
        Network network;
        NetworkSettings settings;
        int untilControl = 0;

        Moved plexus[2], size[2], color[2], diffuse, decay, couple, mix;
        float level = 1.0f, out = 1.0f, gate = 1.0f, lock = 0.0f;
        float slow = 0.01f, quick = 0.02f, knob = 0.01f, gateStep = 0.01f;

        double bpm = 120.0, beat = 0.0, ppqNow = -1.0e9;
        bool playing = false, wasPlaying = false, transportNew = false, fresh = true;
        double lfoPhase[2] = {};                                          // whole cycles since the song's start
        float lfoOut[2] = {}, follow = 0.0f, followOut = 0.0f;

        SafetyLimiter limiter;

        std::atomic<float> shownPlexus[2], shownSize[2], shownColor[2], shownCouple, shownDiffuse, shownDecay, shownLock, shownMix, shownOut[2], shownLfo[2], shownFollow;
        std::atomic<bool> shownOpen;
        std::atomic<int> shownStep;
        std::atomic<unsigned> shownBlocks { 0 };
    };
} // namespace pk
