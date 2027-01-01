// Phony Plekx engine: the picture of the echoes. One click is sent through a second copy of the very same network, with the
// settings as they are now, and the energy that comes out is measured: how much, and when, on each side. Nothing in it is made up.
// For the panel's own thread, never the audio thread. It runs at a low sample rate, which keeps the times and costs little.

#pragma once

#include "Network.h"

#include <memory>

namespace pk
{
    class EchoShape
    {
    public:
        static constexpr int kColumns = 354;
        static constexpr float kRangeDb = 54.0f;

        // How long a stretch to show: 2, 4 or 8 seconds, so that a few repeats fit.
        static double secondsFor (const NetworkSettings& w)
        {
            const double longest = std::max (w.longest (0), w.longest (1));
            return longest < 0.55 ? 2.0 : (longest < 1.1 ? 4.0 : 8.0);
        }

        void draw (const NetworkSettings& w, double seconds)
        {
            const NoTinyNumbers guard;
            const double rate = seconds < 3.0 ? 6000.0 : (seconds < 6.0 ? 4000.0 : 3000.0);
            if (net == nullptr || std::fabs (rate - rateNow) > 0.5) { net = std::make_unique<Network>(); net->prepare (rate, 16); rateNow = rate; }
            net->reset();
            span = seconds;
            const int ticks = net->controlTicks(), total = (int) (seconds * rate);
            float peak = 1.0e-18f;
            for (auto& side : level) for (auto& v : side) v = 0.0f;
            int until = 0;
            for (int i = 0; i < total; ++i)
            {
                if (--until <= 0) { until = ticks; net->control (w); }
                const float x = i == 0 ? 0.5f : 0.0f;
                float y[2];
                net->process (x, x, y[0], y[1]);
                const int c = std::min (kColumns - 1, (int) ((double) i * kColumns / total));
                for (int s = 0; s < 2; ++s) { level[s][c] += y[s] * y[s]; peak = std::max (peak, level[s][c]); }
            }
            for (auto& side : level) for (auto& v : side) v = std::max (0.0f, 1.0f + 10.0f * std::log10 (std::max (1.0e-9f, v / peak)) / kRangeDb);
        }

        float column (int side, int c) const { return level[side][c]; }          // 0 (54 dB below the loudest, or less) .. 1
        double seconds() const { return span; }

    private:
        std::unique_ptr<Network> net;
        double rateNow = 0.0, span = 2.0;
        float level[2][kColumns] = {};
    };
} // namespace pk
