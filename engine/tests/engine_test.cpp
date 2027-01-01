// Phony Plekx engine self-test. Plain C++, no Logic, no JUCE. Exits with an error if any check fails.
// "--match" prints the Out level that would level-match each preset.

#include <phonyplekx/Engine.h>
#include <phonyplekx/Presets.h>
#include <phonyplekx/Shape.h>

#include <chrono>
#include <cstdio>
#include <functional>
#include <limits>
#include <random>
#include <string>

using namespace pk;

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                          \
    do {                                                          \
        ++checks;                                                 \
        if (! (cond)) {                                           \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond); \
            std::printf (__VA_ARGS__);                            \
            std::printf ("\n");                                   \
            ++failures;                                           \
        }                                                         \
    } while (0)

using V = std::vector<float>;
struct Out { V l, r; };

// ------------------------------------------------------------------------------------------ helpers

// Only the network heard, nothing moving, nothing skewed.
static Params plain()
{
    Params p;
    p.mix = 1.0f; p.skewMode = SkewOff; p.skewSize = 0.0f; p.color = kColorNeutral; p.diffuse = 0.0f; p.couple = 0.0f;
    for (int t = 0; t < kNumTargets; ++t) { p.source[t] = MoveOff; p.move[t] = 0.0f; }
    return p;
}

static Out run (Engine& e, const V& l, const V& r, int block = 512, const std::function<void (long)>& before = {})
{
    Out o; o.l.assign (l.size(), 0.0f); o.r.assign (l.size(), 0.0f);
    for (std::size_t i = 0; i < l.size(); i += (std::size_t) block)
    {
        if (before) before ((long) i);
        const int n = (int) std::min<std::size_t> ((std::size_t) block, l.size() - i);
        e.process (l.data() + i, r.data() + i, o.l.data() + i, o.r.data() + i, n);
    }
    return o;
}
static Out once (const Params& p, double sr, const V& in, int block = 512)
{
    Engine e; e.setParams (p); e.prepare (sr);
    return run (e, in, in, block);
}
static V sine (double sr, double seconds, double hz, float amp)
{
    V v ((std::size_t) (sr * seconds));
    for (std::size_t i = 0; i < v.size(); ++i) v[i] = amp * (float) std::sin (2.0 * kPi * hz * (double) i / sr);
    return v;
}
static V noise (double sr, double seconds, float amp, unsigned seed)
{
    V v ((std::size_t) (sr * seconds));
    std::mt19937 g (seed); std::uniform_real_distribution<float> u (-amp, amp);
    for (auto& x : v) x = u (g);
    return v;
}
static double rms (const V& v, std::size_t a = 0, std::size_t b = (std::size_t) -1)
{
    b = std::min (b, v.size());
    double s = 0.0;
    for (std::size_t i = a; i < b; ++i) s += (double) v[i] * v[i];
    return b > a ? std::sqrt (s / (double) (b - a)) : 0.0;
}
static double dB (double x) { return 20.0 * std::log10 (std::max (1.0e-12, x)); }
static double amplitudeAt (const V& v, std::size_t a, std::size_t b, double hz, double sr)
{
    b = std::min (b, v.size());
    double re = 0.0, im = 0.0, ws = 0.0;
    for (std::size_t i = a; i < b; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) (i - a) / (double) (b - a - 1));
        re += w * v[i] * std::cos (2.0 * kPi * hz * (double) i / sr);
        im += w * v[i] * std::sin (2.0 * kPi * hz * (double) i / sr);
        ws += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / ws;
}
static double peakOf (const Out& o)
{
    double m = 0.0;
    for (std::size_t i = 0; i < o.l.size(); ++i)
    {
        if (! std::isfinite (o.l[i]) || ! std::isfinite (o.r[i])) return 1.0e9;
        m = std::max (m, (double) std::max (std::fabs (o.l[i]), std::fabs (o.r[i])));
    }
    return m;
}
// Energy above "hz" (a click on a low tone shows up here).
static double highest (const V& v, double sr, double hz, std::size_t from)
{
    double worst = 0.0, x1[4] = {}, y1[4] = {};
    const double c = std::exp (-2.0 * kPi * hz / sr);
    for (std::size_t i = 0; i < v.size(); ++i)
    {
        double x = v[i];
        for (int k = 0; k < 4; ++k) { const double y = c * (y1[k] + x - x1[k]); x1[k] = x; y1[k] = y; x = y; }
        if (i >= from) worst = std::max (worst, std::fabs (x));
    }
    return worst;
}

// Test material for level matching, each at -18 dB RMS: pink noise, a drum loop and a bass line (120 bpm).
static V material (int which, double sr, double seconds)
{
    const long n = (long) (seconds * sr);
    V v ((std::size_t) n);
    std::mt19937 g (1234u + (unsigned) which);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    double b[7] = {}, hx = 0.0, hy = 0.0, kick = 0.0, phase = 0.0;
    for (long i = 0; i < n; ++i)
    {
        const double t = (double) i / sr;
        double x = 0.0;
        if (which == 0)
        {
            const double w = u (g);
            b[0] = 0.99886 * b[0] + w * 0.0555179; b[1] = 0.99332 * b[1] + w * 0.0750759; b[2] = 0.96900 * b[2] + w * 0.1538520;
            b[3] = 0.86650 * b[3] + w * 0.3104856; b[4] = 0.55000 * b[4] + w * 0.5329522; b[5] = -0.7616 * b[5] - w * 0.0168980;
            const double p = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362;
            b[6] = w * 0.115926;
            hy = 0.9974 * (hy + p - hx); hx = p; x = hy;
        }
        else if (which == 1)
        {
            const double beat = std::fmod (t, 0.5), eighth = std::fmod (t, 0.25);
            const int no = (int) (t / 0.5) % 4;
            if (no == 0 || no == 2) { kick += (45.0 + 80.0 * std::exp (-beat / 0.03)) / sr; x += 0.9 * std::sin (2.0 * kPi * kick) * std::exp (-beat / 0.18); }
            else x += (0.45 * u (g) + 0.3 * std::sin (2.0 * kPi * 185.0 * beat)) * std::exp (-beat / 0.09);
            const double hat = u (g);
            hy = 0.95 * (hy + hat - hx); hx = hat;
            x += 0.25 * hy * std::exp (-eighth / 0.025);
        }
        else
        {
            static const int notes[8] = { 33, 33, 45, 40, 36, 36, 48, 43 };
            const double in = std::fmod (t, 0.25);
            phase += 440.0 * std::exp2 ((notes[(int) (t / 0.25) % 8] - 69) / 12.0) / sr; phase -= std::floor (phase);
            x = (2.0 * phase - 1.0) * std::exp (-in / 0.12) * std::min (1.0, in / 0.003);
        }
        v[(std::size_t) i] = (float) x;
    }
    const float k = (float) (std::pow (10.0, -18.0 / 20.0) / rms (v));
    for (auto& x : v) x *= k;
    return v;
}

// ------------------------------------------------------------------------------------------ 1. curves

static void testCurves()
{
    CHECK (std::fabs (sizeSeconds (0.0, 0.0) - 0.018) < 1e-9 && std::fabs (sizeSeconds (0.0, 1.0) - 0.300) < 1e-9, "Size at the room end: 18 to 300 ms");
    CHECK (std::fabs (sizeSeconds (1.0, 0.0) - 0.040) < 1e-9 && std::fabs (sizeSeconds (1.0, 1.0) - 2.0) < 1e-9, "Size at the echo end: 40 ms to 2 s");
    for (int i = 0; i < kNumNotes; ++i)
    {
        CHECK (noteIndex (noteKnob (i)) == i, "note %d", i);
        const double t = sizeSeconds (1.0, sizeUsed (noteKnob (i), true, 120.0));
        CHECK (std::fabs (t - kNoteBeats[i] * 0.5) < 1.0e-9, "%s at 120 bpm is %.4f s", kNoteNames[i], t);
    }
    CHECK (std::string (kNoteNames[noteIndexUsed (noteKnob (13), 60.0)]) == "1/2", "1 bar at 60 bpm (4 s) falls back to 1/2");
    CHECK (std::string (kNoteNames[noteIndexUsed (noteKnob (0), 300.0)]) == "1/16", "1/32 at 300 bpm (25 ms) moves up to 1/16 (%s)", kNoteNames[noteIndexUsed (noteKnob (0), 300.0)]);
    CHECK (pathsPlaying (0.0f) == 8 && pathsPlaying (1.0f) == 1, "Plexus: 8 paths at the room end, 1 at the echo end");
    int last = 8; bool falling = true;
    for (int i = 0; i <= 100; ++i) { const int n = pathsPlaying ((float) i / 100.0f); falling = falling && n <= last; last = n; }
    CHECK (falling, "Plexus up: never more paths");
    CHECK (dryGain (0.0f) == 1.0f && wetGain (0.0f) == 0.0f && dryGain (1.0f) == 0.0f && wetGain (1.0f) == 1.0f && dryGain (0.5f) == 1.0f && wetGain (0.5f) == 1.0f, "Mix");
    CHECK (std::fabs (gainDb (kLevelUnity, kLevelUnity)) < 1e-4f && std::fabs (gainDb (1.0f, kLevelUnity) - 12.0f) < 1e-3f && gainAt (0.0f, kOutUnity) == 0.0f, "Level and Out");
    // the manual's clock positions: 2:30 is 75 degrees past 12:00, 1:00 is 30 degrees, a knob turns 270
    CHECK (std::fabs (kLevelUnity - (135.0f + 75.0f) / 270.0f) < 0.005f && std::fabs (kColorNeutral - (135.0f + 30.0f) / 270.0f) < 0.005f, "Level's 0 dB at 2:30, Color's neutral at 1:00");
    CHECK (darker (kColorNeutral) == 0.0f && brighter (kColorNeutral) == 0.0f && darker (0.0f) == 1.0f && brighter (1.0f) == 1.0f, "Color");
    double before = 1.0e9; bool down = true;
    for (int i = 0; i <= 200; ++i) { const double r = decayRate ((float) i / 200.0f, 0.2, 0.5f); down = down && r <= before + 1e-12; before = r; }
    CHECK (down && decayRate (0.93f, 0.2, 0.5f) == 0.0 && decayRate (0.90f, 0.2, 0.5f) > 0.0 && decayRate (1.0f, 0.2, 0.5f) < 0.0, "Decay only gets longer, is endless at 0.92 to 0.95, grows above");
}

// ------------------------------------------------------------------------------------------ 2. the echo end, sample by sample

static std::vector<std::size_t> hitsIn (const V& v, float least, std::size_t gap)
{
    std::vector<std::size_t> at;
    for (std::size_t i = 1; i + 1 < v.size(); ++i)
        if (std::fabs (v[i]) > least && std::fabs (v[i]) >= std::fabs (v[i - 1]) && std::fabs (v[i]) > std::fabs (v[i + 1]))
        {
            if (! at.empty() && i - at.back() < gap) { if (std::fabs (v[i]) > std::fabs (v[at.back()])) at.back() = i; }
            else at.push_back (i);
        }
    return at;
}

static void testEchoTimes()
{
    double worst = 0.0;
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        for (int note : { 5, 7, 8 })                                    // 1/8, 1/8 D, 1/4
            for (double bpm : { 93.0, 140.0 })
            {
                auto p = plain(); p.plexus = 1.0f; p.sizeSync = true; p.size = noteKnob (note); p.decay = 0.5f; p.couple = 0.5f;
                Engine e; e.setParams (p); e.setTransport (bpm, false, -1.0e9); e.prepare (sr);
                V in ((std::size_t) (sr * 1.6), 0.0f); in[100] = 0.5f;
                const auto o = run (e, in, in, 512);
                const double T = kNoteBeats[note] * 60.0 / bpm * sr;
                for (int side = 0; side < 2; ++side)
                {
                    const auto h = hitsIn (side == 0 ? o.l : o.r, 0.03f, (std::size_t) (0.01 * sr));
                    const double want[4] = { kTapAt[side][0], kTapAt[side][1], 1.0, 1.0 + kTapAt[side][0] };
                    CHECK (h.size() >= 4, "%.0f Hz, %s: taps and repeats are there (%zu)", sr, kNoteNames[note], h.size());
                    for (std::size_t k = 0; k < 4 && k < h.size(); ++k) worst = std::max (worst, std::fabs ((double) h[k] - 100.0 - want[k] * T) / sr * 1000.0);
                }
            }
    CHECK (worst < 0.1, "synced echoes: every tap and repeat within 0.1 ms of its place (worst %.4f ms)", worst);
    std::printf ("echo times: worst %.4f ms off, 6 sample rates, 2 tempos, 3 notes\n", worst);
    for (float plexus : { 0.80f, 0.85f, 0.94f })
        for (int note : { 5, 7, 8 })
        {
            auto p = plain(); p.plexus = plexus; p.sizeSync = true; p.size = noteKnob (note);
            Engine e; e.setParams (p); e.setTransport (104.0, false, -1.0e9); e.prepare (48000.0);
            CHECK (std::fabs (e.settingsNow().longest (0) - kNoteBeats[note] * 60.0 / 104.0) < 1.0e-6, "Sync is exact from Plexus 80%% up (%.2f, %s)", plexus, kNoteNames[note]);
        }
    // Diffuse smears the repeats but leaves them in their place
    {
        auto p = plain(); p.plexus = 1.0f; p.size = 0.6f; p.decay = 0.6f; p.diffuse = 1.0f;
        V in (48000 * 3, 0.0f); in[0] = 0.5f;
        const auto o = once (p, 48000.0, in);
        const double T = sizeSeconds (1.0, 0.6) * 48000.0;
        double late = 0.0;
        for (int rep = 1; rep <= 3; ++rep)
        {
            double m = 0.0, e = 0.0;
            for (long i = (long) ((rep - 0.12) * T); i < (long) ((rep + 0.18) * T); ++i) { const double x = (double) o.l[(std::size_t) i] * o.l[(std::size_t) i]; e += x; m += x * (double) i; }
            late = std::max (late, std::fabs (m / e / T - rep));
        }
        CHECK (late < 0.07, "Diffuse at full: the repeats' middles stay at their places (%.3f of a repeat off)", late);
    }
}

// ------------------------------------------------------------------------------------------ 3. Decay, and the top of it

static double fallTime (const V& h, double sr)                         // seconds to -60 dB, from the -5 .. -25 dB stretch of the energy left
{
    std::vector<double> left (h.size() + 1, 0.0);
    for (std::size_t i = h.size(); i-- > 0;) left[i] = left[i + 1] + (double) h[i] * h[i];
    std::size_t a = 0, b = 0;
    while (a < h.size() && left[a] > left[0] * std::pow (10.0, -0.5)) ++a;
    while (b < h.size() && left[b] > left[0] * std::pow (10.0, -2.5)) ++b;
    return 3.0 * (double) (b - a) / sr;
}
struct Tone { double rmsDb, strongest; };
static Tone toneOf (const V& v, std::size_t a, double sr)               // the loudest single frequency's share of a 1.4 s stretch
{
    const std::size_t n = 65536;
    std::vector<double> re (n), im (n, 0.0);
    double sum = 0.0;
    for (std::size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) i / (double) n); re[i] = w * v[a + i]; sum += (double) v[a + i] * v[a + i]; }
    for (std::size_t i = 1, j = 0; i < n; ++i) { std::size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (re[i], re[j]); }
    for (std::size_t len = 2; len <= n; len <<= 1)
        for (std::size_t i = 0; i < n; i += len)
            for (std::size_t k = 0; k < len / 2; ++k)
            {
                const double w = -2.0 * kPi * (double) k / (double) len, c = std::cos (w), s = std::sin (w);
                const std::size_t x = i + k, y = x + len / 2;
                const double tr = re[y] * c - im[y] * s, ti = re[y] * s + im[y] * c;
                re[y] = re[x] - tr; im[y] = im[x] - ti; re[x] += tr; im[x] += ti;
            }
    double all = 0.0, top = 0.0;
    for (std::size_t i = 1; i < n / 2; ++i) { const double e = re[i] * re[i] + im[i] * im[i]; all += e; top = std::max (top, e); }
    (void) sr;
    return { dB (std::sqrt (sum / (double) n)), top / std::max (1.0e-30, all) };
}

static void testDecay()
{
    const double sr = 48000.0;
    for (float plexus : { 0.0f, 0.5f, 1.0f })
    {
        double before = 0.0; bool longer = true;
        for (float d : { 0.2f, 0.35f, 0.5f, 0.65f, 0.75f })
        {
            auto p = plain(); p.plexus = plexus; p.decay = d; p.couple = 0.5f; p.diffuse = 0.4f; p.size = 0.5f;
            V in (48000 * 24, 0.0f); in[0] = 0.5f;
            const double t = fallTime (once (p, sr, in).l, sr), want = 1.0 / decayRate (d, sizeSeconds (plexus, 0.5), plexus);
            longer = longer && t > before; before = t;
            if (plexus == 0.0f && d > 0.3f) CHECK (std::fabs (t / want - 1.0) < 0.20, "room end, Decay %.2f: dies in %.2f s, the read-out says %.2f s", d, t, want);
        }
        CHECK (longer, "Plexus %.1f: more Decay always lasts longer", plexus);
    }
    // Silence in, silence out, at every setting; and below the top the tail always ends
    {
        auto p = plain(); p.decay = 1.0f;
        const V none (48000 * 4, 0.0f);
        const auto o = once (p, sr, none);
        CHECK (peakOf (o) == 0.0, "Decay at the top and nothing put in: silence");
        Params d; V burst (48000 * 25, 0.0f); const V b = noise (sr, 1.0, 0.5f, 6); std::copy (b.begin(), b.end(), burst.begin());
        const auto q = once (d, sr, burst);
        CHECK (dB (rms (q.l, 48000 * 24)) < -90.0, "first load: 23 s after the sound stops it is gone (%.0f dB)", dB (rms (q.l, 48000 * 24)));
        d.decay = 0.80f; d.source[ToDecay] = MoveOff;
        const auto s = once (d, sr, burst);
        CHECK (dB (rms (s.l, 48000 * 24)) < dB (rms (s.l, 48000 * 2, 48000 * 3)) - 12.0, "Decay at 0.80 still dies away");
    }
    // The top of Decay for a minute: it neither fades nor grows, and never turns into a whistle
    double worstShare = 0.0, worstDrift = 0.0;
    for (float plexus : { 0.05f, 0.3f, 0.5f, 1.0f })
        for (float d : { 0.935f, 1.0f })
            for (float colour : { kColorNeutral, 0.35f, 0.85f })
            {
                auto p = plain(); p.plexus = plexus; p.decay = d; p.couple = 0.6f; p.diffuse = 0.6f; p.color = colour; p.size = 0.55f;
                V in (48000 * 62, 0.0f); const V b = material (0, sr, 2.0); std::copy (b.begin(), b.end(), in.begin());
                const auto o = once (p, sr, in);
                const Tone early = toneOf (o.l, 48000 * 4, sr), end = toneOf (o.l, 48000 * 60, sr);
                CHECK (peakOf (o) < 0.98, "endless, Plexus %.2f: below full scale", plexus);
                CHECK (end.strongest < 0.20, "endless, Plexus %.2f, Decay %.2f, Color %.2f: after a minute the strongest tone holds %.0f%% of the sound", plexus, d, colour, 100.0 * end.strongest);
                worstShare = std::max (worstShare, end.strongest);
                if (d > 0.99f || colour == kColorNeutral)
                {
                    CHECK (std::fabs (end.rmsDb - early.rmsDb) < 6.0, "endless, Plexus %.2f, Decay %.2f, Color %.2f: a minute later as loud as at the start (%.1f dB)", plexus, d, colour, end.rmsDb - early.rmsDb);
                    worstDrift = std::max (worstDrift, std::fabs (end.rmsDb - early.rmsDb));
                }
            }
    std::printf ("endless: after a minute the strongest single tone holds at most %.0f%%, the level moved at most %.1f dB\n", 100.0 * worstShare, worstDrift);
    // Two minutes of full-scale noise with everything up
    double loudest = 0.0;
    for (float plexus : { 0.0f, 0.5f, 1.0f })
    {
        auto p = plain(); p.plexus = plexus; p.level = 1.0f; p.out = 1.0f; p.decay = 1.0f; p.mix = 0.5f; p.couple = 0.5f; p.diffuse = 0.5f;
        const auto o = once (p, sr, noise (sr, 120.0, 1.0f, 3));
        loudest = std::max (loudest, peakOf (o));
    }
    CHECK (loudest < 0.98, "two minutes of full-scale noise, Level, Out and Decay at the top: never above -0.2 dB (%.3f)", loudest);
    std::printf ("safety: loudest sample %.3f after 2 minutes of full-scale noise at +24 dB\n", loudest);
}

// ------------------------------------------------------------------------------------------ 4. Color, Couple, Skew, Send

static void testColour()
{
    const double sr = 48000.0;
    auto tilt = [&] (float colour, int from, int to)                     // highs against lows, over a stretch of the tail, in dB
    {
        auto p = plain(); p.plexus = 0.1f; p.decay = 0.6f; p.color = colour; p.couple = 0.5f; p.diffuse = 0.4f;
        V in ((std::size_t) (48000 * 4), 0.0f); const V b = noise (sr, 0.05, 0.5f, 6); std::copy (b.begin(), b.end(), in.begin());
        const auto o = once (p, sr, in);
        double lo = 0.0, hi = 0.0, l1 = 0.0, h1 = 0.0;
        for (std::size_t i = 0; i < o.l.size(); ++i)
        {
            l1 += 0.045 * (o.l[i] - l1); h1 += 0.48 * (o.l[i] - h1);
            if ((int) i >= from && (int) i < to) { lo += l1 * l1; const double h = o.l[i] - h1; hi += h * h; }
        }
        return 10.0 * std::log10 (hi / lo);
    };
    const double d0 = tilt (0.2f, 2400, 9600), d1 = tilt (0.2f, 38400, 48000), b0 = tilt (0.9f, 2400, 9600), b1 = tilt (0.9f, 38400, 48000), n0 = tilt (kColorNeutral, 2400, 9600), n1 = tilt (kColorNeutral, 38400, 48000);
    CHECK (d0 < n0 - 2.0 && d1 < d0 - 10.0, "Color left of 1:00 is darker, and gets darker over time (%.1f, then %.1f dB)", d0 - n0, d1 - n1);
    CHECK (b0 > n0 + 2.0 && b1 > b0 + 6.0, "Color right of 1:00 is brighter, and gets brighter over time (+%.1f, then +%.1f dB)", b0 - n0, b1 - n1);
    CHECK (std::fabs (n1 - n0) < 4.0, "Color at 1:00 keeps the tone over time (%.1f dB)", n1 - n0);
}

static void testSides()
{
    const double sr = 48000.0;
    const V n = noise (sr, 4.0, 0.3f, 12), none (n.size(), 0.0f);
    Params p; p.skewMode = SkewOff; p.couple = 0.0f; p.mix = 1.0f;
    { Engine e; e.setParams (p); e.prepare (sr); const auto o = run (e, n, none); CHECK (rms (o.l) > 0.02 && rms (o.r) == 0.0, "Couple at 0: the left input never reaches the right output"); }
    { Engine e; e.setParams (p); e.prepare (sr); const auto o = run (e, none, n); CHECK (rms (o.r) > 0.02 && rms (o.l) == 0.0, ".. nor the right the left"); }
    { const auto o = once (p, sr, n); double d = 0.0; for (std::size_t i = 0; i < n.size(); ++i) d = std::max (d, (double) std::fabs (o.l[i] - o.r[i])); CHECK (d == 0.0, "Couple at 0: two identical networks (dual mono)"); }
    for (float c : { 0.5f, 1.0f })
    {
        p.couple = c;
        Engine e; e.setParams (p); e.prepare (sr);
        const auto o = run (e, n, none);
        CHECK (std::fabs (dB (rms (o.l) / rms (o.r))) < 10.0, "Couple at %.1f: the left input fills both sides (%.1f dB apart)", c, dB (rms (o.l) / rms (o.r)));
    }
    // Couple at full, echo end: the repeats bounce
    {
        auto q = plain(); q.plexus = 1.0f; q.couple = 1.0f; q.size = 0.5f; q.decay = 0.7f;
        Engine e; e.setParams (q); e.prepare (sr);
        V in (48000 * 2, 0.0f); in[0] = 0.5f;
        const auto o = run (e, in, V (in.size(), 0.0f));
        const double T = sizeSeconds (1.0, 0.5) * sr;
        auto at = [&] (const V& v, double k) { double m = 0.0; for (int i = -4; i <= 4; ++i) m = std::max (m, (double) std::fabs (v[(std::size_t) ((long) std::lround (k * T) + i)])); return m; };
        CHECK (at (o.l, 1.0) > 0.1 && at (o.r, 1.0) < 1e-4 && at (o.r, 2.0) > 0.05 && at (o.l, 2.0) < 1e-4 && at (o.l, 3.0) > 0.02, "Couple at full: a sound on the left repeats left, right, left");
    }
    // A centred sound at the echo end: every repeat is still there in mono, at every Couple
    for (float c : { 0.0f, 0.25f, 0.5f, 0.6f, 0.8f, 1.0f })
    {
        auto q = plain(); q.plexus = 1.0f; q.couple = c; q.size = 0.5f; q.decay = 0.7f;
        V in (48000 * 3, 0.0f); in[0] = 0.5f;
        const auto o = once (q, sr, in);
        const double T = sizeSeconds (1.0, 0.5) * sr;
        double least = 9.0;
        for (int k = 1; k <= 6; ++k)
        {
            double mono = 0.0, side = 0.0;
            for (int i = -4; i <= 4; ++i) { const auto n2 = (std::size_t) ((long) std::lround (k * T) + i); mono = std::max (mono, 0.5 * std::fabs ((double) o.l[n2] + o.r[n2])); side = std::max (side, (double) std::max (std::fabs (o.l[n2]), std::fabs (o.r[n2]))); }
            least = std::min (least, mono / side);
        }
        CHECK (least > 0.99, "Couple at %.2f, echo end: no repeat is lost in mono (the weakest keeps %.0f%%)", c, 100.0 * least);
    }
    // Skew: opposite and together, for what is set and for what moves
    auto sizes = [&] (int mode, float skew, float move)
    {
        auto q = plain(); q.size = 0.5f; q.skewMode = mode; q.skewSize = skew; q.source[ToSize] = MoveLfo1; q.move[ToSize] = move;
        q.lfoShape[0] = ShapeSquare; q.lfoSync[0] = false; q.lfoRate[0] = lfoKnobFor (0.05f);           // +1 for ten seconds
        Engine e; e.setParams (q); e.prepare (sr); run (e, V (24000, 0.0f), V (24000, 0.0f));
        const auto w = e.settingsNow(); return std::pair<double, double> (w.size[0], w.size[1]);
    };
    auto near = [] (std::pair<double, double> a, double l, double r) { return std::fabs (a.first - l) < 0.002 && std::fabs (a.second - r) < 0.002; };
    CHECK (near (sizes (SkewOff, 0.1f, 0.05f), 0.55, 0.55), "Skew off: both sides the same, moving together");
    CHECK (near (sizes (SkewOpposite, 0.1f, 0.05f), 0.65, 0.35), "Skew opposite: spread, and moving apart");
    CHECK (near (sizes (SkewTogether, 0.1f, 0.05f), 0.65, 0.45), "Skew together: the spread stays, both move the same way");
}

static void testSend()
{
    const double sr = 48000.0;
    const V tone = sine (sr, 6.0, 330.0, 0.3f);
    {
        auto p = plain(); p.mix = 0.5f; p.send = false; p.out = kOutUnity; p.level = kLevelUnity;
        const auto o = once (p, sr, tone);
        double d = 0.0; for (std::size_t i = 0; i < tone.size(); ++i) d = std::max (d, (double) std::fabs (o.l[i] - tone[i]));
        CHECK (d < 1e-6, "Send closed from the start: only the dry sound, at full (off by %.7f)", d);
    }
    {
        // closed while it sounds: the tail goes on, the dry sound too
        auto p = plain(); p.decay = 0.7f; p.plexus = 0.1f;
        Engine e; e.setParams (p); e.prepare (sr);
        const auto o = run (e, tone, tone, 512, [&] (long i) { p.send = i < 96000; e.setParams (p); });
        CHECK (rms (o.l, 100000, 110000) > 0.3 * rms (o.l, 80000, 96000) && rms (o.l, 280000) < 0.1 * rms (o.l, 80000, 96000), "Send closed: the tail rings on and dies away");
    }
    // The pattern: which steps let the sound in, on Logic's beat, to the sample
    for (int length = 0; length < kNumStepLengths; ++length)
    {
        auto p = plain(); p.plexus = 1.0f; p.size = 0.0f; p.decay = 0.0f; p.pattern = true; p.stepLength = length;
        for (int s = 0; s < kSteps; ++s) p.step[s] = s == 3 || s == 9 || s == 10;
        const double bpm = 120.0, start = 7.5, per = kStepBeats[length] * 0.5;            // seconds
        Engine e; e.setParams (p); e.prepare (sr);
        const long total = (long) (sr * per * 20.0);
        const V one ((std::size_t) total, 0.25f);
        double beat = start; int wrong = 0, seen = 0;
        V l (64), r (64);
        for (long i = 0; i + 64 <= total; i += 64)
        {
            e.setTransport (bpm, true, beat);
            e.process (one.data() + i, one.data() + i, l.data(), r.data(), 64);
            beat += 64.0 * bpm / 60.0 / sr;
            const double place = (beat - bpm / 60.0 / sr) / kStepBeats[length];
            const int want = (int) ((long) std::floor (place + 1e-7) % kSteps);
            ++seen;
            if (e.stepNow() != want || e.sendOpen() != p.step[want]) ++wrong;
        }
        CHECK (wrong == 0 && seen > 50, "Send pattern in %s steps follows the song (%d of %d blocks wrong)", kStepNames[length], wrong, seen);
    }
}

// ------------------------------------------------------------------------------------------ 5. movement

static void testMovement()
{
    for (int shape = 0; shape < kNumShapes; ++shape)
    {
        double lo = 9.0, hi = -9.0;
        for (int i = 0; i < 4000; ++i) { const double v = Engine::lfoValue (shape, i / 40.0 + 0.0125, 0); lo = std::min (lo, v); hi = std::max (hi, v); }
        CHECK (lo >= -1.0 && hi <= 1.0 && lo < -0.9 && hi > 0.9, "LFO shape %d spans its range (%.2f .. %.2f)", shape, lo, hi);
    }
    const double sr = 48000.0;
    // Each control is moved by its own Move, by the amount set
    for (int t = 0; t < kNumTargets; ++t)
    {
        auto p = plain();
        p.plexus = p.size = p.diffuse = p.decay = p.color = p.couple = p.mix = 0.5f;
        p.source[t] = MoveLfo2; p.move[t] = 0.3f; p.lfoShape[1] = ShapeSquare; p.lfoSync[1] = false; p.lfoRate[1] = 0.0f;
        Engine e; e.setParams (p); e.prepare (sr); run (e, V (24000, 0.0f), V (24000, 0.0f));
        const auto w = e.settingsNow();
        const double now[kNumTargets] = { w.plexus[0], w.size[0], w.diffuse, w.decay, w.color[0], w.couple, e.mixNow() };
        int right = 0;
        for (int k = 0; k < kNumTargets; ++k) if (std::fabs (now[k] - (k == t ? 0.8 : 0.5)) < 0.002) ++right;
        CHECK (right == kNumTargets, "Move %d moves its own control only, by 30%% (%d right)", t, right);
    }
    // The follower reads the output: loud up, quiet down, and with the output turned down nothing
    {
        Params p; p.source[ToSize] = MoveFollow; p.mix = 0.0f;
        Engine e; e.setParams (p); e.prepare (sr);
        run (e, sine (sr, 1.0, 200.0, 0.5f), sine (sr, 1.0, 200.0, 0.5f));
        const float loudNow = e.followNow();
        run (e, V (96000, 0.0f), V (96000, 0.0f));
        CHECK (loudNow > 0.9f && e.followNow() < 0.05f, "the follower rises with the sound and falls with it (%.2f, %.2f)", loudNow, e.followNow());
        p.out = 0.0f; e.setParams (p);
        run (e, sine (sr, 1.0, 200.0, 0.5f), sine (sr, 1.0, 200.0, 0.5f));
        CHECK (e.followNow() < 0.05f, "it reads the output, as the module's CV Out does");
    }
}

// ------------------------------------------------------------------------------------------ 6. no clicks, no jumps, same every time

static void testSmooth()
{
    const double sr = 48000.0;
    auto base = [] { auto p = plain(); p.plexus = 0.4f; p.size = 0.55f; p.couple = 0.5f; p.diffuse = 0.5f; p.decay = 0.55f; p.mix = 0.5f; p.level = gainKnobFor (-3.0f, kLevelUnity); return p; };
    const V in = sine (sr, 8.0, 110.0, 0.18f);
    struct Move { const char* name; double limit; std::function<void (Params&, double)> fn; };     // given 0 .. 1
    const std::vector<Move> moves = {
        { "Plexus",  0.0030, [] (Params& p, double x) { p.plexus = (float) x; } },
        { "Size",    0.0060, [] (Params& p, double x) { p.size = (float) x; } },
        { "Diffuse", 0.0015, [] (Params& p, double x) { p.diffuse = (float) x; } },
        { "Decay",   0.0015, [] (Params& p, double x) { p.decay = (float) x; } },
        { "Color",   0.0015, [] (Params& p, double x) { p.color = (float) x; } },
        { "Couple",  0.0015, [] (Params& p, double x) { p.couple = (float) x; } },
        { "Mix",     0.0015, [] (Params& p, double x) { p.mix = (float) x; } },
        { "Level",   0.0015, [] (Params& p, double x) { p.level = kLevelUnity * (float) x; } },
        { "Out",     0.0015, [] (Params& p, double x) { p.out = kOutUnity * (float) x; } },
        { "Send",    0.0015, [] (Params& p, double x) { p.send = x > 0.5; } },
        { "Skew",    0.0060, [] (Params& p, double x) { p.skewPlexus = 0.2f; p.skewSize = 0.1f; p.skewColor = 0.2f; p.skewMode = x > 0.5 ? SkewOpposite : SkewOff; } },
        { "Size Sync", 0.0060, [] (Params& p, double x) { p.sizeSync = x > 0.5; } },
    };
    double worst = 0.0;
    for (const auto& m : moves)
        for (int how = 0; how < 3; ++how)                                // a slow sweep, a quick one, and thrown from end to end
        {
            auto p = base(); m.fn (p, 0.0);
            Engine e; e.setParams (p); e.prepare (sr);
            const auto o = run (e, in, in, 64, [&] (long i)
            {
                const double t = (double) i / sr, period = how == 0 ? 6.0 : 1.0, ph = std::fmod (t / period, 1.0);
                m.fn (p, how == 2 ? (ph < 0.5 ? 0.0 : 1.0) : (ph < 0.5 ? 2.0 * ph : 2.0 - 2.0 * ph)); e.setParams (p);
            });
            const double c = std::max (highest (o.l, sr, 9000.0, 12000), highest (o.r, sr, 9000.0, 12000));
            worst = std::max (worst, c);
            CHECK (c < m.limit, "%s, %s: no clicks (%.5f, limit %.4f)", m.name, how == 0 ? "swept slowly" : (how == 1 ? "swept quickly" : "thrown from end to end"), c, m.limit);
        }
    std::printf ("no clicks: 12 controls swept and thrown, the worst trace is %.0f dB\n", dB (worst));
    // .. and when the movement does it, with every LFO shape
    for (int shape = 0; shape < kNumShapes; ++shape)
    {
        auto p = base(); p.source[ToPlexus] = p.source[ToSize] = MoveLfo1; p.move[ToPlexus] = 0.3f; p.move[ToSize] = 0.1f; p.lfoShape[0] = shape; p.lfoSync[0] = false; p.lfoRate[0] = lfoKnobFor (1.3f);
        const auto o = once (p, sr, in);
        const double c = highest (o.l, sr, 9000.0, 12000);
        CHECK (c < 0.004, "Plexus and Size moved by LFO shape %d: no clicks (%.5f)", shape, c);
    }
    // No jumps in loudness while Plexus and Size are swept
    {
        const V n = material (0, sr, 16.0);
        for (int which = 0; which < 3; ++which)
        {
            auto p = plain(); p.couple = 0.5f; p.diffuse = 0.5f; p.size = 0.5f; p.plexus = 0.3f;
            Engine e; e.setParams (p); e.prepare (sr);
            const auto o = run (e, n, n, 64, [&] (long i) { const float x = unit ((float) ((double) i / sr - 3.0) / 10.0f); if (which != 1) p.plexus = x; if (which != 0) p.size = x; e.setParams (p); });
            double last = 0.0, step = 0.0;
            for (std::size_t i = 96000; i + 19200 <= n.size(); i += 4800)
            {
                const double a = rms (o.l, i, i + 19200), b = rms (o.r, i, i + 19200), l = dB (std::sqrt (0.5 * (a * a + b * b)));
                if (i > 96000) step = std::max (step, std::fabs (l - last));
                last = l;
            }
            CHECK (step < 1.0, "%s swept: loudness moves at most %.2f dB in a tenth of a second", which == 0 ? "Plexus" : (which == 1 ? "Size" : "both"), step);
        }
    }
    // Mix at 0 is the dry sound, exactly
    {
        Params p; p.mix = 0.0f; const V n = noise (sr, 2.0, 0.6f, 9); const auto o = once (p, sr, n);
        double d = 0.0; for (std::size_t i = 0; i < n.size(); ++i) d = std::max (d, (double) std::fabs (o.l[i] - n[i]));
        CHECK (d < 1e-6, "Mix at 0: the dry sound exactly (off by %.8f)", d);
    }
    // The same sound whatever the block size, and every time it is bounced
    {
        Params p; p.lfoShape[0] = ShapeRandomSmooth; p.source[ToSize] = MoveLfo1; p.move[ToSize] = 0.05f; p.pattern = true;
        const V n = noise (sr, 6.0, 0.3f, 9);
        auto bounce = [&] (int block, Engine& e)
        {
            double beat = 32.0; e.reset();
            return run (e, n, n, block, [&] (long i) { e.setTransport (120.0, true, 32.0 + (double) i * 2.0 / sr); (void) beat; });
        };
        Engine e; e.setParams (p); e.prepare (sr);
        const auto a = bounce (512, e), b = bounce (512, e), c = bounce (37, e);
        double twice = 0.0, blocks = 0.0;
        for (std::size_t i = 0; i < n.size(); ++i) { twice = std::max (twice, (double) std::max (std::fabs (a.l[i] - b.l[i]), std::fabs (a.r[i] - b.r[i]))); blocks = std::max (blocks, (double) std::fabs (a.l[i] - c.l[i])); }
        CHECK (twice == 0.0, "two bounces are identical (%.9f)", twice);
        // .. also with a synced Size, the very first time Logic tells its tempo
        p.sizeSync = true;
        auto at93 = [&] (Engine& x) { x.reset(); return run (x, n, n, 512, [&] (long i) { x.setTransport (93.0, true, 16.0 + (double) i * 93.0 / 60.0 / sr); }); };
        Engine f; f.setParams (p); f.prepare (sr);
        const auto first = at93 (f), second = at93 (f);
        double d = 0.0; for (std::size_t i = 0; i < n.size(); ++i) d = std::max (d, (double) std::fabs (first.l[i] - second.l[i]));
        CHECK (d == 0.0, "the first bounce after loading is the same as the second (%.9f)", d);
        CHECK (blocks < 2.0e-4, "block sizes 512 and 37 sound the same (off by %.7f)", blocks);
    }
    // Everything automated at random, every rate
    for (double rate : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        std::mt19937 g ((unsigned) rate); std::uniform_real_distribution<float> u (0.0f, 1.0f);
        Params p; Engine e; e.setParams (p); e.prepare (rate);
        const auto o = run (e, noise (rate, 12.0, 0.9f, 4), noise (rate, 12.0, 0.9f, 5), 200, [&] (long)
        {
            auto pick = [&] (int n) { return std::min (n - 1, (int) (u (g) * (float) n)); };
            switch (pick (20))
            {
                case 0: p.level = u (g); break;     case 1: p.mix = u (g); break;      case 2: p.couple = u (g); break;   case 3: p.plexus = u (g); break;
                case 4: p.size = u (g); break;      case 5: p.diffuse = u (g); break;  case 6: p.decay = u (g); break;    case 7: p.color = u (g); break;
                case 8: p.out = u (g); break;       case 9: p.sizeSync = u (g) > 0.5f; break;    case 10: p.skewMode = pick (3); break;
                case 11: p.skewPlexus = u (g) - 0.5f; p.skewSize = u (g) - 0.5f; p.skewColor = u (g) - 0.5f; break;
                case 12: p.send = u (g) > 0.2f; p.pattern = u (g) > 0.5f; break;                  case 13: p.stepLength = pick (6); p.step[pick (16)] = u (g) > 0.5f; break;
                case 14: p.lfoRate[pick (2)] = u (g); break; case 15: p.lfoShape[pick (2)] = pick (kNumShapes); break; case 16: p.lfoSync[pick (2)] = u (g) > 0.5f; break;
                case 17: p.source[pick (kNumTargets)] = pick (4); break; case 18: p.move[pick (kNumTargets)] = 2.0f * u (g) - 1.0f; break;
                default: p.followGain = u (g); p.followSpeed = u (g); e.setTransport (40.0 + 200.0 * u (g), u (g) > 0.3f, 500.0 * u (g)); break;
            }
            e.setParams (p);
        });
        const double m = peakOf (o);
        CHECK (m < 0.98 && rms (o.l) > 0.001, "random automation of everything at %.0f Hz: alive and below full scale (%.3f)", rate, m);
    }
    // Bad numbers in the song position or the sound, an empty block, a mono track
    {
        Params p; Engine e; e.setParams (p); e.prepare (sr);
        V a (512, 0.1f), l (512), r (512);
        e.setTransport (0.0, true, -4.0); e.process (a.data(), nullptr, l.data(), r.data(), 512);
        CHECK (std::isfinite (l[511]) && std::isfinite (r[511]), "before the song's start");
        e.setTransport (120.0, true, -1.0e9); e.process (nullptr, nullptr, l.data(), r.data(), 512); e.process (a.data(), a.data(), l.data(), r.data(), 0);
        CHECK (std::isfinite (l[511]) && std::isfinite (r[511]), "odd input from the host is harmless");
        a[100] = std::numeric_limits<float>::quiet_NaN(); a[101] = std::numeric_limits<float>::infinity();
        e.process (a.data(), nullptr, l.data(), r.data(), 512);
        const V ok (48000, 0.1f);
        const auto o = run (e, ok, ok);
        CHECK (peakOf (o) < 0.98 && rms (o.l, 24000) > 0.01, "a broken sample in the input does not stop the sound");
    }
}

// ------------------------------------------------------------------------------------------ 7. the picture of the echoes is true

static void testShape()
{
    double worst = 0.0;
    for (float plexus : { 0.0f, 0.3f, 0.6f, 1.0f })
        for (float size : { 0.3f, 0.6f, 0.9f })
        {
            NetworkSettings w; w.plexus[0] = w.plexus[1] = plexus; w.size[0] = size; w.size[1] = size - 0.06f; w.couple = 0.6f; w.diffuse = 0.3f; w.decay = 0.55f; w.color[0] = w.color[1] = 0.55f;
            EchoShape shape; const double seconds = EchoShape::secondsFor (w); shape.draw (w, seconds);
            Network net; net.prepare (48000.0);
            const int total = (int) (seconds * 48000.0), kBlocks = 24;
            std::vector<double> real (2 * kBlocks, 0.0), drawn (2 * kBlocks, 0.0);
            std::vector<float> column (2 * EchoShape::kColumns, 0.0f);
            for (int i = 0, until = 0; i < total; ++i)
            {
                if (--until <= 0) { until = net.controlTicks(); net.control (w); }
                const float x = i == 0 ? 0.5f : 0.0f; float y[2]; net.process (x, x, y[0], y[1]);
                const int c = std::min (EchoShape::kColumns - 1, (int) ((double) i * EchoShape::kColumns / total));
                for (int s = 0; s < 2; ++s) column[(std::size_t) (s * EchoShape::kColumns + c)] += y[s] * y[s];
            }
            // where sound is, and how it falls: the loudest column of each of 24 stretches, relative to the whole's loudest
            float top = 0.0f; for (float v : column) top = std::max (top, v);
            for (int s = 0; s < 2; ++s)
                for (int c = 0; c < EchoShape::kColumns; ++c)
                {
                    const auto b = (std::size_t) (s * kBlocks + c * kBlocks / EchoShape::kColumns);
                    real[b] = std::max (real[b], std::max (0.0, 1.0 + 0.5 * dB (column[(std::size_t) (s * EchoShape::kColumns + c)] / top) / EchoShape::kRangeDb));
                    drawn[b] = std::max (drawn[b], (double) shape.column (s, c));
                }
            double sum = 0.0; for (std::size_t b = 0; b < real.size(); ++b) sum += std::fabs (real[b] - drawn[b]);
            const double off = sum / (double) real.size() * EchoShape::kRangeDb;
            worst = std::max (worst, off);
            CHECK (off < 3.0, "the echo picture at Plexus %.1f, Size %.1f: %.1f dB off the sound on average", plexus, size, off);
        }
    std::printf ("echo picture: at most %.1f dB off the real sound on average\n", worst);
    const auto t0 = std::chrono::steady_clock::now();
    EchoShape shape; NetworkSettings w; for (int i = 0; i < 20; ++i) shape.draw (w, 2.0);
    std::printf ("echo picture: one takes %.1f ms to work out\n", std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / 20.0);
}

// ------------------------------------------------------------------------------------------ 8. first load, presets

static void testFirstLoad()
{
    const double sr = 48000.0;
    V in = material (1, sr, 6.0); std::fill (in.begin() + 48000 * 4, in.end(), 0.0f);
    const auto o = once (Params(), sr, in);
    const double dry = rms (in, 48000, 48000 * 4), tail = rms (o.l, (std::size_t) (48000 * 4.1), (std::size_t) (48000 * 4.6));
    double side = 0.0; for (std::size_t i = 48000; i < 48000 * 4; ++i) side += std::fabs (o.l[i] - o.r[i]);
    CHECK (dB (tail / dry) > -16.0, "first load on drums: after they stop, the echoes are clearly there (%.1f dB against the drums)", dB (tail / dry));
    CHECK (side / (48000.0 * 3) > 0.01, "first load on a mono sound: a stereo result");
    double e = 0.0; for (std::size_t i = 48000; i < 48000 * 4; ++i) { const double d = o.l[i] - in[i]; e += d * d; }
    const double change = std::sqrt (e / (48000.0 * 3));
    CHECK (dB (change / dry) > -6.0, "first load: obviously different from the dry sound (%.1f dB)", dB (change / dry));
    std::printf ("first load: echoes %.1f dB against the drums half a second after they stop\n", dB (tail / dry));
}

static double presetLevel (const Params& p)
{
    double sum = 0.0;
    for (int m = 0; m < 3; ++m)
    {
        const V in = material (m, 48000.0, 20.0);
        const auto o = once (p, 48000.0, in);
        const double a = rms (o.l, 48000 * 4), b = rms (o.r, 48000 * 4);
        sum += dB (std::sqrt (0.5 * (a * a + b * b)) / rms (in, 48000 * 4));
    }
    return sum / 3.0;
}

static void testPresets (bool match)
{
    for (int i = 0; i < presets::kNumPresets; ++i)
    {
        auto p = presets::presetParams (i);
        if (match)
        {
            float o = 0.0f;
            for (int k = 0; k < 4; ++k) { p.out = gainKnobFor (o, kOutUnity); o -= (float) presetLevel (p); }
            std::printf ("%-20s %.1f\n", presets::kInfo[i].name, o);
            continue;
        }
        const double l = presetLevel (p);
        if (i > 0) CHECK (std::fabs (l) < 1.0, "%s: level matched (%.2f dB)", presets::kInfo[i].name, l);
        else       CHECK (l > -1.0 && l < 4.0, "First Load: %.2f dB", l);
        CHECK (peakOf (once (p, 48000.0, noise (48000.0, 6.0, 0.9f, 8))) < 0.98, "%s with loud noise", presets::kInfo[i].name);
    }
}

// ------------------------------------------------------------------------------------------ 9. CPU, memory

static void testCpu()
{
    auto measure = [&] (const Params& p, double sr)
    {
        Engine e; e.setParams (p); e.prepare (sr);
        const V in = noise (sr, 1.0, 0.5f, 2); V l (512), r (512);
        for (int s = 0; s < 2; ++s) for (std::size_t i = 0; i + 512 <= in.size(); i += 512) e.process (in.data() + i, in.data() + i, l.data(), r.data(), 512);
        double best = 1.0e9;
        for (int t = 0; t < 5; ++t)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (std::size_t i = 0; i + 512 <= in.size(); i += 512) e.process (in.data() + i, in.data() + i, l.data(), r.data(), 512);
            best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
        }
        return 100.0 * best;
    };
    Params heavy; heavy.plexus = 0.55f; heavy.decay = 1.0f; heavy.pattern = true; heavy.lfoShape[0] = heavy.lfoShape[1] = ShapeRandomSmooth; heavy.lfoSync[1] = false; heavy.lfoRate[0] = heavy.lfoRate[1] = 0.8f;
    for (int t = 0; t < kNumTargets; ++t) { heavy.source[t] = 1 + t % 3; heavy.move[t] = 0.5f; }
    const double worst = measure (heavy, 48000.0), usual = measure (Params(), 48000.0), high = measure (heavy, 192000.0);
    std::printf ("CPU: %% of one core at 48 kHz: first load %.2f, heaviest (everything moving, endless) %.2f (limit 8); heaviest at 192 kHz %.2f\n", usual, worst, high);
    CHECK (worst < 8.0, "CPU limit: the heaviest setting at 48 kHz under 8%% of one core (%.2f)", worst);
    // a tail that has died away costs no more than a loud one
    {
        Params p; Engine e; e.setParams (p); e.prepare (48000.0);
        const V none (48000 * 30, 0.0f), b = noise (48000.0, 1.0, 0.5f, 6); run (e, b, b); run (e, none, none);
        const V one (48000, 0.0f);
        const auto t0 = std::chrono::steady_clock::now(); run (e, one, one);
        const double quiet = 100.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        CHECK (quiet < 8.0, "a tail that has died away: %.2f%%", quiet);
    }
    Engine e; e.prepare (48000.0);
    std::printf ("memory: %.0f MB at 48 kHz\n", (double) e.memoryBytes() / 1048576.0);
    CHECK (e.memoryBytes() < 20u << 20, "memory");
}

int main (int argc, char** argv)
{
    if (argc > 1 && std::string (argv[1]) == "--match") { testPresets (true); return 0; }
    testCurves();
    testEchoTimes();
    testDecay();
    testColour();
    testSides();
    testSend();
    testMovement();
    testSmooth();
    testShape();
    testFirstLoad();
    testPresets (false);
    testCpu();
    std::printf ("engine tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
