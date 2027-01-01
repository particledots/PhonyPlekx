// Phony Plekx engine: small building blocks. Header only, plain C++17.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#if defined(__SSE2__) || defined(_M_X64)
 #include <xmmintrin.h>
#endif

namespace pk
{
    inline constexpr double kPi = 3.14159265358979323846;

    inline float onePole (double seconds, double rate) { return (float) (1.0 - std::exp (-1.0 / (std::max (1.0e-6, seconds) * rate))); }
    inline float onePoleHz (double hz, double rate)    { return (float) (1.0 - std::exp (-2.0 * kPi * std::min (hz, 0.45 * rate) / rate)); }

    // While one of these lives, numbers too small to hear count as zero (a fading tail would otherwise cost a lot of CPU).
    class NoTinyNumbers
    {
    public:
       #if defined(__SSE2__) || defined(_M_X64)
        NoTinyNumbers() : before (_mm_getcsr()) { _mm_setcsr (before | 0x8040u); }
        ~NoTinyNumbers() { _mm_setcsr (before); }
    private:
        unsigned before;
       #elif defined(__aarch64__)
        NoTinyNumbers() { asm volatile ("mrs %0, fpcr" : "=r" (before)); const std::uint64_t v = before | (1ull << 24); asm volatile ("msr fpcr, %0" : : "r" (v)); }
        ~NoTinyNumbers() { asm volatile ("msr fpcr, %0" : : "r" (before)); }
    private:
        std::uint64_t before = 0;
       #else
        NoTinyNumbers() {}
       #endif
        NoTinyNumbers (const NoTinyNumbers&) = delete;
        NoTinyNumbers& operator= (const NoTinyNumbers&) = delete;
    };

    // The limiter in every feedback path. The form is Mimic-Phon's (through Anamnesis and Disperson Delayed), with a lower
    // knee: exactly linear below 0.6, bends smoothly towards 1.0 and never goes above it.
    inline float softLimit (float x)
    {
        constexpr float knee = 0.6f, room = 1.0f - knee;
        const float a = std::fabs (x);
        if (! (a > knee)) return x;
        const float y = knee + room * std::tanh ((a - knee) / room);
        return x < 0.0f ? -y : y;
    }

    // A delay memory. Reading 1 sample back gives the newest one.
    class Line
    {
    public:
        void prepare (int samples)
        {
            int n = 1;
            while (n < samples + 16) n <<= 1;
            data.assign ((std::size_t) n, 0.0f);
            mask = n - 1;
            at = 0;
        }
        void clear() { std::fill (data.begin(), data.end(), 0.0f); at = 0; }
        void write (float x) { data[(std::size_t) (at & (unsigned) mask)] = x; ++at; }

        // Between samples with a 6-point curve, so that a moving path stays bright; exactly the stored sample when it rests on
        // one. "back" is at least 3.
        float read (double back) const
        {
            const int i = (int) back;
            const float f = (float) (back - i);
            if (f < 1.0e-6f) return tap (i);
            const float a = tap (i - 2), b = tap (i - 1), c = tap (i), d = tap (i + 1), e = tap (i + 2), g = tap (i + 3);
            const float p2 = f + 2.0f, p1 = f + 1.0f, m1 = f - 1.0f, m2 = f - 2.0f, m3 = f - 3.0f;
            const float q1 = p2 * p1, q2 = m2 * m3, q3 = f * m1;
            return q3 * q2 * (p2 * b * (1.0f / 24.0f) - p1 * a * (1.0f / 120.0f))
                 + q1 * q2 * (f * d - m1 * c) * (1.0f / 12.0f)
                 + q1 * q3 * (m2 * g * (1.0f / 120.0f) - m3 * e * (1.0f / 24.0f));
        }
        // Between samples in a straight line (only for the smearing all-pass filters). "back" is at least 1.
        float readStraight (double back) const
        {
            const int i = (int) back;
            const float f = (float) (back - i), x = tap (i);
            return x + f * (tap (i + 1) - x);
        }
        std::size_t bytes() const { return data.size() * sizeof (float); }
    private:
        float tap (int back) const { return data[(std::size_t) ((at - (unsigned) back) & (unsigned) mask)]; }
        std::vector<float> data;
        int mask = 0;
        unsigned at = 0;
    };

    // A value that moves in a straight line from one control tick to the next.
    struct Ramp
    {
        float v = 0.0f, step = 0.0f;
        void to (double target, int ticks, bool jump) { if (jump) { v = (float) target; step = 0.0f; } else step = (float) ((target - (double) v) / ticks); }
        float next() { return v += step; }
    };
    // .. and one for path lengths. It never moves faster than 0.9 samples a sample while getting shorter and 0.6 while getting
    // longer, so the sound in the path bends in pitch, like tape, and never skips or plays backwards.
    struct Length
    {
        double v = 4.0, step = 0.0;
        void to (double target, int ticks, bool jump) { if (jump) { v = target; step = 0.0; } else step = std::clamp ((target - v) / ticks, -0.9, 0.6); }
        double next() { return v += step; }
    };

    // The last thing before the output, always on: exactly nothing below -3 dB, never above -0.2 dB. Both sides are turned down
    // together, at once when a peak comes and back up within a tenth of a second.
    class SafetyLimiter
    {
    public:
        void prepare (double rate) { fall = (float) std::exp (-1.0 / (0.060 * rate)); level = 0.0f; }
        void reset() { level = 0.0f; }
        void process (float& l, float& r)
        {
            constexpr float knee = 0.7079f, room = 0.9772f - knee;
            if (! std::isfinite (l)) l = 0.0f;
            if (! std::isfinite (r)) r = 0.0f;
            level = std::max (std::max (std::fabs (l), std::fabs (r)), level * fall);
            if (level <= knee) return;
            const float g = (knee + room * std::tanh ((level - knee) / room)) / level;
            l *= g; r *= g;
        }
    private:
        float fall = 0.999f, level = 0.0f;
    };
} // namespace pk
