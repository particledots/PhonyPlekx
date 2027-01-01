// Phony Plekx engine: the network, the heart of the plugin. Header only, plain C++17.
//
// Eight feedback paths a side. What comes out of all of them is mixed together and goes back into all of them:
//
//   in ─► soften / sharpen ─► early smear ─► Color ─┬─► path 0 ──┐
//                                                   ├─►  ...     ├─► tangle ─► left <-> right ─► limiter ─► back into the paths
//                                                   └─► path 7 ──┘        (each path: smear, Color, Decay)
//
//   Plexus   the tangle is a set of twelve rotations between pairs of paths, which neither add nor lose loudness. Turning Plexus
//            up straightens them path by path (7 first); a path that is on its own then fades out of the input and the output.
//            At the top only path 0 is left, a plain repeat, with two more taps on it: a multi-tap echo. Because every stage in
//            between is loss-free too, no Plexus setting can make the network run away, and nothing is ever cross-faded.
//   Size     the paths' lengths. They glide, so the sound in them bends in pitch like tape.
//   Couple   one more rotation, between each left path and its right partner: none = two separate networks, all the way = every
//            repeat changes sides. It also slides the right side's lengths away from the left's. A rotation turns some repeats
//            upside down on one side, which in a dense room nobody hears, but at the echo end they would cancel each other in
//            mono. So towards the echo end path 0 changes over to a plain exchange (each side gets a share of the other).
//   Decay    each path loses as much as its length asks for, so all die away together.
//   Endless  the loudness in the network is measured. Above a fixed level the Decay RATE is brought back to exactly endless. (A
//            gain would favour some lengths over others and slowly turn any sound into a whistle.)
//   Color    each pass loses a little more above (darker) or below (brighter) a corner, in step with the path's length.
//   Diffuse  an all-pass filter in every path (each pass smears more), three in front (early reflections), and a tilt.

#pragma once

#include "Params.h"
#include "Parts.h"

namespace pk
{
    // What the network is asked for: the two sides' own Plexus, Size and Color, and the shared rest (0..1 each).
    struct NetworkSettings
    {
        float plexus[2] = { 0.5f, 0.5f };
        double size[2] = { 0.5, 0.5 };
        float color[2] = { kColorNeutral, kColorNeutral };
        float couple = 0.5f, diffuse = 0.5f, decay = 0.5f;
        float lock = 0.0f;                                            // Size's Sync

        double longest (int side) const { return sizeSeconds ((double) plexus[side], std::clamp (size[side], 0.0, 1.0), (double) lock); }
    };

    class Network
    {
    public:
        // "ticks": how many samples apart the settings are looked at; 0 = about 3,000 times a second.
        void prepare (double sampleRate, int ticks = 0)
        {
            sr = sampleRate;
            every = ticks > 0 ? ticks : std::max (1, (int) std::lround (sr / 3000.0));
            for (int s = 0; s < 2; ++s)
            {
                for (auto& P : paths[s]) { P.line.prepare ((int) (2.05 * sr)); P.smear.prepare ((int) (0.020 * sr)); }
                for (auto& e : early[s]) e.line.prepare ((int) (0.020 * sr));
            }
            lowCut = onePoleHz (20.0, sr);
            presence = onePoleHz (3000.0, sr);
            rumble = onePoleHz (25.0, sr);
            listen = onePole (0.052, sr);
            restUp = onePole (0.170, sr / every);
            restDown = onePole (0.0065, sr / every);
            reset();
        }
        void reset()
        {
            for (int s = 0; s < 2; ++s)
            {
                for (auto& P : paths[s]) { P.line.clear(); P.smear.clear(); P.low = P.deep = 0.0f; }
                for (auto& e : early[s]) e.line.clear();
                inLow[s] = inTone[s] = inSoft[s] = inColor[s] = 0.0f;
            }
            loud = 0.0f;
            jump = true;
            rest = 1.0;
            for (int k = 0; k < kPaths; ++k) drift[k] = (double) k / kPaths;
        }

        // Called every controlTicks() samples (the engine smooths the settings); the next samples move there in a straight line.
        int controlTicks() const { return every; }
        // The slow drift that keeps the room end from sounding metallic, in cycles since the song's start.
        void setDrift (double seconds) { for (int k = 0; k < kPaths; ++k) { const double c = (double) k / kPaths + seconds * driftHz (k); drift[k] = c - std::floor (c); } }

        void control (const NetworkSettings& w)
        {
            // Nothing moving: the lengths settle on whole samples, so a path that only repeats loses nothing at all.
            double moved = std::fabs ((double) w.couple - was.couple) + std::fabs ((double) w.diffuse - was.diffuse) + std::fabs ((double) w.lock - was.lock);
            for (int s = 0; s < 2; ++s) moved += std::fabs ((double) w.plexus[s] - was.plexus[s]) + std::fabs (w.size[s] - was.size[s]);
            was = w;
            const double still = moved < 3.0e-6 ? 1.0 : 0.0;
            rest += (still > rest ? restUp : restDown) * (still - rest);
            if (rest > 0.9995 || jump) rest = 1.0;
            auto settle = [this] (double v) { return v + rest * (std::round (v) - v); };

            for (int k = 0; k < kPaths; ++k) { drift[k] += every * driftHz (k) / sr; if (drift[k] >= 1.0) drift[k] -= 1.0; }

            const float top = smooth (0.80f, 0.92f, w.decay);
            const float driftAmount = 1.0f - smooth (0.78f, 0.90f, w.decay);
            const float apart = unit (2.0f * w.couple);
            smearGain.to (0.68 * w.diffuse, every, jump);
            exchange.to (0.5 * kPi * w.couple, every, jump);
            share.to (w.couple, every, jump);
            plain.to (0.5 * (smooth (0.45f, 0.95f, w.plexus[0]) + smooth (0.45f, 0.95f, w.plexus[1])), every, jump);
            sharpen.to (0.5 * (1.0 - smooth (0.0f, 0.35f, w.diffuse)), every, jump);

            for (int s = 0; s < 2; ++s)
            {
                const float plexus = unit (w.plexus[s]);
                const double T = w.longest (s);

                // Decay, held at the network's own level
                double rate = decayRate (w.decay, T, plexus);
                {
                    const double full = 0.03 * (1.0 - 0.72 * smooth (0.5f, 1.0f, plexus)), q = (double) loud / full;
                    if (rate < 0.0) rate *= std::max (0.0, 1.0 - std::sqrt (q));
                    if (q > 1.0) rate += (double) smooth (0.78f, 0.92f, w.decay) * 0.25 * std::pow (0.25 / T, 0.62) * std::log (q);
                }

                // Color: dB lost a second above or below the corner, and a tilt on the way in so that one pass already shows it
                const double dark = darker (w.color[s]), bright = brighter (w.color[s]);
                const double pace = 90.0 * std::sqrt (0.25 / T) * (1.0 - 0.8 * top);
                const double loseHigh = pace * std::pow (dark, 1.15), loseLow = pace * std::pow (bright, 1.15);
                const double corner = bright > 0.0 ? 90.0 * std::pow (1500.0 / 90.0, bright) : 9000.0 * std::pow (600.0 / 9000.0, dark);
                split[s].to (onePoleHz (corner, sr), every, jump);
                inHigh[s].to (std::pow (10.0, -10.0 * dark / 20.0), every, jump);
                inLowGain[s].to (std::pow (10.0, -12.0 * bright / 20.0), every, jump);

                // A long decay piles up, so less is let in: the loudness stays about the same at every Decay
                const double back = std::pow (10.0, -3.0 * T * std::max (0.0, rate));
                static constexpr float kEven[7] = { -0.6f, 0.4f, 0.7f, 1.3f, 0.6f, -1.5f, -1.5f };                 // dB, by Plexus
                const float at = plexus * 5.0f;
                const int step = (int) at;
                outGain[s].to (std::pow (10.0, (kEven[step] + (at - (float) step) * (kEven[step + 1] - kEven[step])) / 20.0), every, jump);
                let[s].to (std::max (0.30, std::pow (1.0 - back * back, 0.30)), every, jump);

                float e[kPaths], sum = 0.0f;
                for (int k = 0; k < kPaths; ++k) sum += e[k] = entangled (k, plexus);
                for (int k = 0; k < kPaths; ++k)
                {
                    auto& P = paths[s][k];
                    const double seconds = T * pathRatio (s, k, plexus, w.couple);
                    const double smear = std::max (1.0, settle (kSmear[k] * sr * w.diffuse * std::min (1.0, seconds / 0.020)));
                    const double wander = driftAmount * std::min (0.00035, 0.007 * T) * (1.0 - smooth (0.2f, 0.8f, plexus))
                                          * std::sin (2.0 * kPi * (drift[k] + (s == 1 ? 0.25 * apart : 0.0)));
                    P.smearLength.to (smear, every, jump);
                    // the smear delays too, so the path is shortened by as much: the repeats stay where they belong
                    P.length.to (std::max (4.0, settle (seconds * sr) + wander * sr - smear), every, jump);
                    const double keep = std::pow (10.0, -3.0 * seconds * rate) * (1.0 - 0.15 * (1.0 - e[k]) * (1.0 - top));
                    P.keepLow.to (keep * std::pow (10.0, -seconds * loseLow / 20.0), every, jump);
                    P.keepHigh.to (keep * std::pow (10.0, -seconds * loseHigh / 20.0), every, jump);
                    P.cut = (float) (1.0 - std::pow (10.0, -seconds * 6.0 * smooth (0.94f, 0.98f, w.decay) / 20.0));
                    P.angle.to (e[k] * kPi / 4.0, every, jump);
                    P.in.to (std::sqrt (e[k] / sum) * ((k & 1) != 0 ? -1.0 : 1.0), every, jump);
                    P.out.to (std::sqrt (e[k]) * ((k == 0 || k == 3 || k == 5 || k == 6) ? 1.0 : -1.0), every, jump);
                }
                tapGain[s].to (smooth (0.45f, 0.95f, plexus), every, jump);
                for (int t = 0; t < kTaps; ++t) taps[s][t].to (std::max (4.0, tapRatio (s, t, w.couple) * T * sr), every, jump);
                for (int n = 0; n < 3; ++n) early[s][n].length.to (std::max (1.0, kEarly[n] * sr * w.diffuse * std::min (1.0, T / 0.06)), every, jump);
                soften[s] = onePoleHz (20000.0 * std::pow (5500.0 / 20000.0, (double) unit ((w.diffuse - 0.2f) / 0.8f)), sr);
            }
            jump = false;
        }

        // One sample. What comes back is only the network's sound.
        void process (float inL, float inR, float& outL, float& outR)
        {
            float x[2] = { inL, inR }, v[2][kPaths], out[2];
            const float g = smearGain.next(), sharp = sharpen.next();
            for (int s = 0; s < 2; ++s)
            {
                // ---- the way in
                float y = x[s];
                inLow[s] += lowCut * (y - inLow[s]);       y -= inLow[s];
                inTone[s] += presence * (y - inTone[s]);   y += sharp * (y - inTone[s]);
                for (auto& e : early[s]) y = allpass (e.line, e.length.next(), g, y);
                inSoft[s] += soften[s] * (y - inSoft[s]);  y = inSoft[s];
                const float corner = split[s].next();
                inColor[s] += corner * (y - inColor[s]);
                x[s] = (inColor[s] * inLowGain[s].next() + (y - inColor[s]) * inHigh[s].next()) * let[s].next();

                // ---- the paths
                float sum = 0.0f;
                for (int k = 0; k < kPaths; ++k)
                {
                    auto& P = paths[s][k];
                    const float z = allpass (P.smear, P.smearLength.next(), g, P.line.read (P.length.next()));
                    P.low += corner * (z - P.low);
                    sum += P.out.next() * z;
                    float w = P.low * P.keepLow.next() + (z - P.low) * P.keepHigh.next();
                    if (P.cut > 0.0f) { P.deep += rumble * (w - P.deep); w -= P.cut * P.deep; }
                    v[s][k] = w;
                }
                const float tg = tapGain[s].next();
                for (int t = 0; t < kTaps; ++t)
                {
                    const double at = taps[s][t].next();
                    if (tg > 0.0f) sum += tg * kTapLevel[t] * paths[s][0].line.read (at);
                }
                out[s] = sum * outGain[s].next();

                // ---- the tangle
                float c[kPaths], n[kPaths];
                for (int k = 0; k < kPaths; ++k)
                {
                    const float a = paths[s][k].angle.next(), a2 = a * a;
                    c[k] = 1.0f - a2 * (0.5f - a2 * (1.0f / 24.0f - a2 * (1.0f / 720.0f)));
                    n[k] = a * (1.0f - a2 * (1.0f / 6.0f - a2 * (1.0f / 120.0f)));
                }
                for (int apart = 1; apart < kPaths; apart *= 2)
                    for (int i = 0; i < kPaths; ++i)
                        if ((i & apart) == 0)
                        {
                            const int j = i + apart;                                             // the path that leaves first decides
                            const float a = v[s][i], b = v[s][j];
                            v[s][i] = c[j] * a + n[j] * b;
                            v[s][j] = c[j] * b - n[j] * a;
                        }
            }

            // ---- left <-> right, the loudness, and back into the paths
            const float a = exchange.next(), c = std::cos (a), n = std::sin (a), give = share.next(), even = plain.next();
            float energy = 0.0f;
            for (int k = 0; k < kPaths; ++k)
            {
                float l = c * v[0][k] + n * v[1][k], r = c * v[1][k] - n * v[0][k];
                if (k == 0)
                {
                    l += even * (v[0][0] + give * (v[1][0] - v[0][0]) - l);
                    r += even * (v[1][0] + give * (v[0][0] - v[1][0]) - r);
                }
                energy += l * l + r * r;
                paths[0][k].line.write (softLimit (l + paths[0][k].in.next() * x[0]));
                paths[1][k].line.write (softLimit (r + paths[1][k].in.next() * x[1]));
            }
            loud += listen * (energy - loud);
            outL = out[0];
            outR = out[1];
        }

        std::size_t memoryBytes() const
        {
            std::size_t b = 0;
            for (int s = 0; s < 2; ++s) { for (const auto& P : paths[s]) b += P.line.bytes() + P.smear.bytes(); for (const auto& e : early[s]) b += e.line.bytes(); }
            return b;
        }

    private:
        static constexpr double kSmear[kPaths] = { 0.0071, 0.0113, 0.0089, 0.0061, 0.0137, 0.0053, 0.0101, 0.0079 };
        static constexpr double kEarly[3] = { 0.0047, 0.0079, 0.0131 };
        static double driftHz (int k) { return 0.31 + 0.083 * k; }
        static float allpass (Line& line, double length, float g, float x)
        {
            const float d = line.readStraight (length), w = x + g * d;
            line.write (w);
            return d - g * w;
        }

        struct Path
        {
            Line line, smear;
            Length length, smearLength;
            Ramp keepLow, keepHigh, angle, in, out;
            float low = 0.0f, deep = 0.0f, cut = 0.0f;
        };
        struct Early { Line line; Length length; };

        double sr = 48000.0, drift[kPaths] = {}, rest = 1.0;
        int every = 16;
        bool jump = true;
        float lowCut = 0.0f, presence = 0.0f, rumble = 0.0f, listen = 0.0f, restUp = 0.0f, restDown = 0.0f, loud = 0.0f;
        Path paths[2][kPaths];
        Early early[2][3];
        Length taps[2][kTaps];
        Ramp smearGain, exchange, share, plain, sharpen, split[2], inHigh[2], inLowGain[2], let[2], tapGain[2], outGain[2];
        float soften[2] = { 1.0f, 1.0f }, inLow[2] = {}, inTone[2] = {}, inSoft[2] = {}, inColor[2] = {};
        NetworkSettings was;
    };
} // namespace pk
