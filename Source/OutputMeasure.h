#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include "Simd4.h"

// What the SALIDA meter reads (17-12-2026): the plugin's final output, after MASTER (valve, Output, limiter) and the
// preview, the samples the host receives. Per channel, for each block:
//  - the true peak: the samples and three points between each two (4x oversampling, as ITU-R BS.1770-4 annex 2
//    asks), with a Kaiser-windowed sinc of 16 taps per phase (8 samples of delay; a meter needs no alignment), and
//    where the size turns down a parabola through the three points around it (4x alone misses up to 0.2 dB at a
//    quarter of the rate, more near Nyquist). Sines of 100 Hz to 0.8 of Nyquist read within 0.1 dB (ReanimaAudit
//    vumetro); never under the sample peak (the sample itself is one of the points);
//  - the sum of squares (the RMS bar);
//  - the sum of squares of the K-weighted signal (BS.1770's two filters, their coefficients worked out for the
//    host's rate as in its annex), which the meter turns into loudness in LUFS.
// Audio thread only, no allocation after prepare.
class OutputMeasure
{
public:
    static constexpr int phases = 4, taps = 16;

    void prepare (double sampleRate)
    {
        rate = sampleRate;
        // The interpolator: phases * taps + 1 points, its centre the sample itself.
        const int length = phases * taps + 1, centre = phases * taps / 2;
        const double beta = 8.0, i0b = besselI0 (beta);
        std::array<double, phases * taps + 1> h {};
        for (int i = 0; i < length; ++i)
        {
            const double t = (double) (i - centre) / phases;
            const double sinc = t == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * t) / (juce::MathConstants<double>::pi * t);
            const double w = (double) (i - centre) / centre;
            h[(size_t) i] = sinc * besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - w * w))) / i0b;
        }
        // phase k (1..3): the point k/4 of a sample after the window's centre, taps in the order of the window (tap j lies
        // (taps / 2 - 1 - j) + k / phases samples before the point). Phase 3 is phase 1 mirrored and phase 2 its own
        // mirror: the three come from the sums and differences of the taps mirrored (23-12-2026).
        const auto tap = [&] (int k, int j) { return h[(size_t) (centre + phases * (taps / 2 - 1 - j) + k)]; };
        for (int j = 0; j < taps / 2; ++j)
        {
            even1[(size_t) j] = (float) (0.5 * (tap (1, j) + tap (1, taps - 1 - j)));
            odd1[(size_t) j] = (float) (0.5 * (tap (1, j) - tap (1, taps - 1 - j)));
            even2[(size_t) j] = (float) (0.5 * (tap (2, j) + tap (2, taps - 1 - j)));
        }

        // K-weighting (BS.1770-4): a high shelf of about +4 dB above 1.5 kHz, then a high pass at 38 Hz.
        {
            const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
            const double k = std::tan (juce::MathConstants<double>::pi * f0 / rate);
            const double vh = std::pow (10.0, gain / 20.0), vb = std::pow (vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            shelf = { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                      2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
        }
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double k = std::tan (juce::MathConstants<double>::pi * f0 / rate);
            const double a0 = 1.0 + k / q + k * k;
            highPass = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
        }
        reset();
    }

    void reset() noexcept
    {
        for (auto& c : channels)
            c = {};
    }

    struct Result { float truePeak = 0.0f; double squares = 0.0, kSquares = 0.0; };

    Result process (int channel, const float* x, int n) noexcept
    {
        Result r;
        auto& c = channels[(size_t) (channel & 1)];
        for (int start = 0; start < n; start += maxRun)
            processRun (c, x + start, std::min (maxRun, n - start), r);
        for (auto* s : { &c.shelfState, &c.highPassState })      // silence: zero, never tiny numbers that crawl
            for (auto& v : *s)
                if (std::abs (v) < 1.0e-25)
                    v = 0.0;
        return r;
    }

    // Only the K-weighted squares (the analysis of a sample: no true peak).
    double kSquares (int channel, const float* x, int n) noexcept
    {
        auto& c = channels[(size_t) (channel & 1)];
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double y = biquad (highPass, c.highPassState, biquad (shelf, c.shelfState, (double) x[i]));
            sum += y * y;
        }
        return sum;
    }

    double sampleRate() const noexcept { return rate; }

    // Loudness of a mean square (summed over the channels, each with weight 1): LUFS
    static float lufs (double meanSquareSum) noexcept
    {
        return meanSquareSum > 1.0e-12 ? (float) (-0.691 + 10.0 * std::log10 (meanSquareSum)) : -120.0f;
    }

private:
    struct Coefficients { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };
    static double biquad (const Coefficients& f, std::array<double, 2>& z, double x) noexcept
    {
        const double y = f.b0 * x + z[0];
        z[0] = f.b1 * x - f.a1 * y + z[1];
        z[1] = f.b2 * x - f.a2 * y;
        return y;
    }
    static double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    static constexpr int maxRun = 32;
    struct Channel
    {
        std::array<float, taps - 1 + maxRun + 4> line {};      // the last taps - 1 samples, then the run's
        float before2 = 0.0f, before1 = 0.0f;       // the last two points (their size)
        std::array<double, 2> shelfState {}, highPassState {};
    };

    void processRun (Channel& c, const float* x, int n, Result& r) noexcept
    {
        std::copy_n (x, n, c.line.data() + taps - 1);
        // the three points between the samples, four samples at a time (their size)
        std::array<std::array<float, maxRun + 4>, phases> points;
        for (int i = 0; i < n; i += 4)
        {
            const float* w = c.line.data() + i;
            Simd4 e1 = Simd4::zero(), o1 = e1, e2 = e1;
            for (int j = 0; j < taps / 2; ++j)
            {
                const Simd4 a = Simd4::load (w + j), b = Simd4::load (w + taps - 1 - j), s = a + b;
                e1 = e1 + Simd4::of (even1[(size_t) j]) * s;
                o1 = o1 + Simd4::of (odd1[(size_t) j]) * (a - b);
                e2 = e2 + Simd4::of (even2[(size_t) j]) * s;
            }
            Simd4::load (w + taps / 2 - 1).abs().store (points[0].data() + i);
            (e1 + o1).abs().store (points[1].data() + i);
            e2.abs().store (points[2].data() + i);
            (e1 - o1).abs().store (points[3].data() + i);
        }
        for (int i = 0; i < n; ++i)
        {
            // the four points of this sample, in time order (the sample at the centre first); where the size of
            // the signal turns down, a parabola through the three points around the turn finds the top between them
            for (int k = 0; k < phases; ++k)
            {
                const float point = points[(size_t) k][(size_t) i];
                const float a = c.before2, b = c.before1;
                if (b >= a && b >= point && b > 0.0f)
                {
                    const float curve = a - 2.0f * b + point;
                    const float top = curve < 0.0f ? b - 0.125f * (a - point) * (a - point) / curve : b;
                    r.truePeak = std::max (r.truePeak, std::min (top, b * 1.06f));     // (never more than 0.5 dB over the point)
                }
                r.truePeak = std::max (r.truePeak, point);
                c.before2 = b;
                c.before1 = point;
            }
            const float v = x[i];
            r.squares += (double) v * v;
            const double y1 = biquad (shelf, c.shelfState, (double) v);
            const double y2 = biquad (highPass, c.highPassState, y1);
            r.kSquares += y2 * y2;
        }
        std::copy (c.line.data() + n, c.line.data() + n + taps - 1, c.line.data());
    }

    double rate = 48000.0;
    std::array<float, taps / 2> even1 {}, odd1 {}, even2 {};
    Coefficients shelf, highPass;
    std::array<Channel, 2> channels {};
};
