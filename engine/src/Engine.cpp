#include "phonyplekx/Engine.h"

namespace pk
{
namespace
{
    // The random shapes: a value for every cycle, always the same one (from Disperson Delayed).
    inline float cycleValue (std::int64_t cycle, int lfo)
    {
        std::uint64_t h = (std::uint64_t) cycle * 0x9E3779B97F4A7C15ull + (std::uint64_t) (lfo + 1) * 0xD1B54A32D192ED03ull;
        h ^= h >> 32; h *= 0xD6E8FEB86659FD93ull; h ^= h >> 32; h *= 0xD6E8FEB86659FD93ull; h ^= h >> 32;
        return (float) ((double) (h >> 11) * (2.0 / 9007199254740992.0) - 1.0);
    }
}

float Engine::lfoValue (int shape, double phase, int lfo)
{
    const double whole = std::floor (phase);
    const float p = (float) (phase - whole);
    const auto cycle = (std::int64_t) whole;
    switch (shape)
    {
        case ShapeTriangle:     return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
        case ShapeSawUp:        return 2.0f * p - 1.0f;
        case ShapeSawDown:      return 1.0f - 2.0f * p;
        case ShapeSquare:       return p < 0.5f ? 1.0f : -1.0f;
        case ShapeRandomSteps:  return cycleValue (cycle, lfo);
        case ShapeRandomSmooth:
        {
            const float a = cycleValue (cycle, lfo), b = cycleValue (cycle + 1, lfo);
            return a + (b - a) * (0.5f - 0.5f * (float) std::cos (kPi * (double) p));
        }
        default:                return (float) std::sin (2.0 * kPi * (double) p);
    }
}

Engine::Engine()
{
    for (auto* a : { &shownMix, &shownFollow, &shownCouple, &shownDiffuse, &shownDecay, &shownLock }) a->store (0.0f);
    for (int s = 0; s < 2; ++s) for (auto* a : { &shownPlexus[s], &shownSize[s], &shownColor[s], &shownOut[s], &shownLfo[s] }) a->store (0.0f);
    shownOpen.store (true);
    shownStep.store (0);
}

void Engine::prepare (double sampleRate)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    network.prepare (sr);
    const double ticks = sr / network.controlTicks();
    slow = onePole (0.045, ticks);
    quick = onePole (0.012, ticks);
    knob = onePole (0.010, sr);
    gateStep = (float) (1.0 / (0.004 * sr));
    limiter.prepare (sr);
    reset();
}

void Engine::reset()
{
    network.reset();
    limiter.reset();
    beat = 0.0;
    lfoPhase[0] = lfoPhase[1] = 0.0;
    follow = followOut = 0.0f;
    wasPlaying = false;
    level = gainAt (params.level, kLevelUnity);
    out = gainAt (params.out, kOutUnity);
    gate = params.send && (! params.pattern || params.step[0]) ? 1.0f : 0.0f;
    for (int k = 0; k < 2; ++k) lfoOut[k] = lfoValue (params.lfoShape[k], 0.0, k);
    untilControl = 0;
    fresh = true;
    control (true);
    for (auto& a : shownOut) a.store (0.0f);
    publish();
}

void Engine::setTransport (double tempo, bool isPlaying, double ppq)
{
    bpm = (tempo > 1.0 && tempo < 2000.0) ? tempo : 120.0;
    playing = isPlaying;
    ppqNow = ppq;
    transportNew = true;
}

float Engine::sourceValue (int source) const
{
    switch (source)
    {
        case MoveLfo1:   return lfoOut[0];
        case MoveLfo2:   return lfoOut[1];
        case MoveFollow: return followOut;
        default:         return 0.0f;
    }
}

NetworkSettings Engine::settingsNow() const
{
    NetworkSettings w;
    for (int s = 0; s < 2; ++s)
    {
        w.plexus[s] = shownPlexus[s].load (std::memory_order_relaxed);
        w.size[s] = (double) shownSize[s].load (std::memory_order_relaxed);
        w.color[s] = shownColor[s].load (std::memory_order_relaxed);
    }
    w.couple = shownCouple.load (std::memory_order_relaxed);
    w.diffuse = shownDiffuse.load (std::memory_order_relaxed);
    w.decay = shownDecay.load (std::memory_order_relaxed);
    w.lock = shownLock.load (std::memory_order_relaxed);
    return w;
}

void Engine::publish()
{
    for (int s = 0; s < 2; ++s)
    {
        shownLfo[s].store (lfoOut[s], std::memory_order_relaxed);
        shownPlexus[s].store (settings.plexus[s], std::memory_order_relaxed);
        shownSize[s].store ((float) settings.size[s], std::memory_order_relaxed);
        shownColor[s].store (settings.color[s], std::memory_order_relaxed);
    }
    shownCouple.store (settings.couple, std::memory_order_relaxed);
    shownDiffuse.store (settings.diffuse, std::memory_order_relaxed);
    shownDecay.store (settings.decay, std::memory_order_relaxed);
    shownLock.store (settings.lock, std::memory_order_relaxed);
    shownMix.store (mix.now(), std::memory_order_relaxed);
    shownFollow.store (followOut, std::memory_order_relaxed);
}

NetworkSettings Engine::settingsAtRest (const Params& S, double bpm)
{
    NetworkSettings w;
    for (int s = 0; s < 2; ++s)
    {
        const float apart = S.skewMode == SkewOff ? 0.0f : (s == 0 ? 1.0f : -1.0f);
        w.plexus[s] = unit (S.plexus + apart * S.skewPlexus);
        w.size[s] = std::clamp (sizeUsed (S.size, S.sizeSync, bpm) + (double) (apart * S.skewSize), 0.0, 1.0);
        w.color[s] = unit (S.color + apart * S.skewColor);
    }
    w.couple = unit (S.couple); w.diffuse = unit (S.diffuse); w.decay = unit (S.decay); w.lock = S.sizeSync ? 1.0f : 0.0f;
    return w;
}

// About 3,000 times a second: where every control is heading, Skew and movement included.
void Engine::control (bool jump)
{
    const Params& S = params;
    auto moveOf = [&] (int target) { return std::clamp (S.move[target], -1.0f, 1.0f) * sourceValue (S.source[target]); };

    const float sizeBase = (float) sizeUsed (S.size, S.sizeSync, bpm);
    const bool skewed = S.skewMode != SkewOff;
    for (int s = 0; s < 2; ++s)
    {
        // Left gets the skew added, right gets it taken off. Opposite: the movement too. Together: both sides move the same way.
        const float side = s == 0 ? 1.0f : -1.0f, apart = skewed ? side : 0.0f, way = S.skewMode == SkewOpposite ? side : 1.0f;
        struct { Moved& m; float base, skew; int target; } const three[] = { { plexus[s], S.plexus, S.skewPlexus, ToPlexus },
                                                                             { size[s], sizeBase, S.skewSize, ToSize },
                                                                             { color[s], S.color, S.skewColor, ToColor } };
        for (const auto& c : three)
        {
            const float at = unit (c.base + apart * std::clamp (c.skew, -0.5f, 0.5f)), mv = way * moveOf (c.target);
            if (jump) c.m.jump (at, mv); else c.m.to (at, mv, slow, quick);
        }
        settings.plexus[s] = plexus[s].now();
        settings.size[s] = std::clamp ((double) size[s].knobB + size[s].moveB, 0.0, 1.0);
        settings.color[s] = color[s].now();
    }
    struct { Moved& m; float base; int target; } const four[] = { { diffuse, S.diffuse, ToDiffuse }, { decay, S.decay, ToDecay }, { couple, S.couple, ToCouple }, { mix, S.mix, ToMix } };
    for (const auto& c : four) { if (jump) c.m.jump (unit (c.base), moveOf (c.target)); else c.m.to (unit (c.base), moveOf (c.target), slow, quick); }
    settings.diffuse = diffuse.now();
    settings.decay = decay.now();
    settings.couple = couple.now();
    lock += (jump ? 1.0f : slow) * ((S.sizeSync ? 1.0f : 0.0f) - lock);
    if (std::fabs (lock - (S.sizeSync ? 1.0f : 0.0f)) < 1.0e-5f) lock = S.sizeSync ? 1.0f : 0.0f;
    settings.lock = lock;
    network.control (settings);
}

void Engine::process (const float* inL, const float* inR, float* outL, float* outR, int numSamples)
{
    const NoTinyNumbers guard;
    const Params& S = params;
    const double beatInc = bpm / 60.0 / sr;
    if (numSamples <= 0) return;
    if (fresh) network.reset();                                                     // (and everything jumps into place below)

    // ---- once per block: Logic's position
    double lfoInc[2];
    bool located = false;
    const bool known = playing && ppqNow > -1.0e6;
    if (transportNew && known)
    {
        located = ! wasPlaying || std::fabs (ppqNow - beat) > 0.01;
        beat = ppqNow;
        if (located) network.setDrift (ppqNow * 60.0 / bpm);
    }
    for (int k = 0; k < 2; ++k)
    {
        const double beats = kDivisionBeats[divisionIndex (S.lfoRate[k])], hz = S.lfoSync[k] ? bpm / 60.0 / beats : (double) lfoHz (S.lfoRate[k]);
        lfoInc[k] = hz / sr;
        if (transportNew && known)
        {
            if (S.lfoSync[k]) lfoPhase[k] = beat / beats;                          // follows the song
            else if (located) lfoPhase[k] = beat * 60.0 / bpm * hz;                // starts from the song's position, then runs freely
        }
    }
    if (transportNew) wasPlaying = playing;
    transportNew = false;

    const double fms = followMs (S.followSpeed) * 0.001;
    const float followUp = onePole (std::max (0.0005, 0.1 * fms), sr), followDown = onePole (fms, sr);
    const float followBoost = std::pow (10.0f, followGainDb (S.followGain) / 20.0f);
    const float tLevel = gainAt (S.level, kLevelUnity), tOut = gainAt (S.out, kOutUnity);
    const double stepBeats = kStepBeats[std::clamp (S.stepLength, 0, kNumStepLengths - 1)];
    const int ticks = network.controlTicks();
    float peak[2] = {};
    int stepNow = 0;
    bool open = true;
    if (fresh)
    {
        // The first sound after a reset: start where Logic's tempo and position say, without gliding there. So a bounce starts
        // the same way every time.
        fresh = false;
        for (int k = 0; k < 2; ++k) lfoOut[k] = lfoValue (S.lfoShape[k], lfoPhase[k], k);
        level = tLevel; out = tOut;
        const double place = std::floor (beat / stepBeats + 1.0e-9);
        gate = S.send && (! S.pattern || S.step[(int) (place - kSteps * std::floor (place / kSteps))]) ? 1.0f : 0.0f;
        control (true);
        untilControl = ticks;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        if (--untilControl <= 0)
        {
            untilControl = ticks;
            for (int k = 0; k < 2; ++k) lfoOut[k] = lfoValue (S.lfoShape[k], lfoPhase[k], k);
            followOut = follow > 0.0039810717f ? std::min (1.0f, (20.0f * std::log10 (follow) + 48.0f) / 48.0f) : 0.0f;
            control (false);
        }
        for (int k = 0; k < 2; ++k) lfoPhase[k] += lfoInc[k];

        level += knob * (tLevel - level);
        out += knob * (tOut - out);
        float l = inL != nullptr ? level * inL[i] : 0.0f, r = inR != nullptr ? level * inR[i] : l;
        if (! (std::fabs (l) < 1000.0f)) l = 0.0f;                                  // a broken sample would never leave the network
        if (! (std::fabs (r) < 1000.0f)) r = 0.0f;

        // ---- Send: the button, and the pattern (4 ms to open or close, so no click)
        const double place = std::floor (beat / stepBeats + 1.0e-9);
        stepNow = (int) (place - kSteps * std::floor (place / kSteps));
        open = S.send && (! S.pattern || S.step[stepNow]);
        gate = open ? std::min (1.0f, gate + gateStep) : std::max (0.0f, gate - gateStep);
        beat += beatInc;

        float wl, wr;
        network.process (gate * l, gate * r, wl, wr);

        const float m = mix.now(), dry = dryGain (m), wet = wetGain (m);
        float yl = out * (dry * l + wet * wl), yr = out * (dry * r + wet * wr);
        limiter.process (yl, yr);
        outL[i] = yl;
        outR[i] = yr;

        const float a = std::max (std::fabs (yl), std::fabs (yr)), f = a * followBoost;
        follow += (f > follow ? followUp : followDown) * (f - follow);
        peak[0] = std::max (peak[0], std::fabs (yl));
        peak[1] = std::max (peak[1], std::fabs (yr));
    }

    const float fall = (float) std::exp (-(double) numSamples / (0.15 * sr));
    for (int s = 0; s < 2; ++s) shownOut[s].store (std::max (peak[s], shownOut[s].load (std::memory_order_relaxed) * fall), std::memory_order_relaxed);
    publish();
    shownOpen.store (open, std::memory_order_relaxed);
    shownStep.store (stepNow, std::memory_order_relaxed);
    shownBlocks.fetch_add (1, std::memory_order_relaxed);
}
} // namespace pk
