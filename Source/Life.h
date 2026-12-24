#pragma once

#include "SampleAnalysis.h"
#include "DspUtil.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

// Vida, engine A (23-12-2026): the beds hold a note as a steady picture of the sample. The movement the sample itself has
// (how its level comes and goes in four bands, how its pitch wavers) is measured here, over the part of it that is held,
// and engine A gives it to the bed while it sounds; and the movement the bed itself has, to take it out.
namespace Life
{
constexpr int bands = SampleData::Life::bands;

// The four bands: one-pole low-passes taken from one another, so that the four add up to the input exactly.
struct Split
{
    std::array<float, bands - 1> low {};
    static std::array<float, bands - 1> coefficients (double rate, double ratio) noexcept
    {
        constexpr double hz[bands - 1] { 300.0, 1200.0, 4000.0 };
        std::array<float, bands - 1> c {};
        for (int b = 0; b < bands - 1; ++b)
            c[(size_t) b] = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * std::min (hz[b] * ratio, 0.4 * rate) / rate));
        return c;
    }
    void process (float x, const std::array<float, bands - 1>& c, float* out) noexcept
    {
        float below = 0.0f;
        for (int b = 0; b < bands - 1; ++b)
        {
            low[(size_t) b] += (x - low[(size_t) b]) * c[(size_t) b];
            out[b] = low[(size_t) b] - below;
            below = low[(size_t) b];
        }
        out[bands - 1] = x - below;
    }
};

// Level of the four bands (dB) and pitch (cents against `hz`; empty without a note), frame by frame, with what moves
// slower than some 1.2 s taken out: the sample's own fall is not movement.
inline void follow (const float* l, const float* r, int length, bool wraps, double rate, double hz, int hop, std::vector<float>& db, std::vector<float>& cents, float* agree = nullptr)
{
    const int frames = length / hop;
    db.clear();
    cents.clear();
    if (frames < 4)
        return;
    // the power of each band over each hop, then over a window of at least two and a half cycles
    std::vector<double> power ((size_t) frames * bands, 0.0);
    {
        Split split;
        const auto c = Split::coefficients (rate, 1.0);
        float x[bands];
        for (int i = 0; i < frames * hop; ++i)
        {
            split.process (0.5f * (l[i] + r[i]), c, x);
            for (int b = 0; b < bands; ++b)
                power[(size_t) (i / hop) * bands + (size_t) b] += (double) x[b] * x[b];
        }
    }
    const int reach = std::max (1, (int) std::ceil ((hz > 0.0 ? std::max (0.015, 1.25 / hz) : 0.015) * rate / hop));
    const auto at = [&] (int f) { return wraps ? ((f % frames) + frames) % frames : std::clamp (f, 0, frames - 1); };
    const int slow = std::max (2, (int) (0.6 * rate / hop));
    // a moving mean, twice (a triangle): what is taken out
    const auto detrend = [&] (std::vector<double>& v)
    {
        auto mean = v;
        for (int pass = 0; pass < 2; ++pass)
        {
            const auto in = mean;
            for (int f = 0; f < frames; ++f)
            {
                // near the ends of the sample the window shrinks evenly on both sides (a fall keeps its slope)
                const int w = wraps ? std::min (slow, frames / 2) : std::min ({ slow, f, frames - 1 - f });
                double sum = 0.0;
                for (int j = -w; j <= w; ++j)
                    sum += in[(size_t) at (f + j)];
                mean[(size_t) f] = sum / (2 * w + 1);
            }
        }
        for (int f = 0; f < frames; ++f)
            v[(size_t) f] -= mean[(size_t) f];
    };
    db.assign ((size_t) frames * bands, 0.0f);
    std::vector<double> v ((size_t) frames);
    for (int b = 0; b < bands; ++b)
    {
        double top = 1.0e-14;
        for (int f = 0; f < frames; ++f)
        {
            double sum = 0.0, weight = 0.0;
            for (int j = -reach; j <= reach; ++j)
            {
                const double w = 1.0 - std::abs (j) / (reach + 1.0);
                sum += w * power[(size_t) at (f + j) * bands + (size_t) b];
                weight += w;
            }
            v[(size_t) f] = sum / weight / hop;
            top = std::max (top, v[(size_t) f]);
        }
        for (auto& x : v)
            x = 10.0 * std::log10 (std::max (x, top * 1.0e-5));     // 50 dB under its loudest: nothing there moves
        detrend (v);
        for (int f = 0; f < frames; ++f)
            db[(size_t) f * bands + (size_t) b] = (float) std::clamp (v[(size_t) f], -9.0, 9.0);
    }
    if (hz <= 0.0)
        return;
    // The pitch: the two strongest of the first four harmonics brought down to 0 Hz and followed. It is the note that
    // moves only if both move alike: in a chord, or several voices apart, each partial beats its own way (15 cents of
    // it in a synth chord) and there is no one pitch to follow.
    struct Path { double size = 0.0; std::vector<double> cents; };
    std::vector<Path> paths;
    std::vector<std::complex<double>> z ((size_t) frames), smooth ((size_t) frames);
    for (int h = 1; h <= 4 && h * hz < 0.4 * rate; ++h)
    {
        const std::complex<double> turn = std::polar (1.0, -juce::MathConstants<double>::twoPi * h * hz / rate);
        std::complex<double> w (1.0, 0.0);
        for (int f = 0; f < frames; ++f)
        {
            std::complex<double> sum;
            for (int i = f * hop; i < (f + 1) * hop; ++i)
            {
                sum += w * (double) (l[i] + r[i]);
                w *= turn;
            }
            w /= std::abs (w);
            z[(size_t) f] = sum;
        }
        Path path;
        for (int f = 0; f < frames; ++f)
        {
            std::complex<double> sum;
            for (int j = -reach; j <= reach; ++j)
                sum += z[(size_t) at (f + j)] * (1.0 - std::abs (j) / (reach + 1.0));
            smooth[(size_t) f] = sum;
            path.size += std::abs (sum) / frames;
        }
        path.cents.resize ((size_t) frames);
        double held = 0.0;
        for (int f = 0; f < frames; ++f)
        {
            const auto a = smooth[(size_t) at (f - 1)], b = smooth[(size_t) at (f + 1)];
            const int apart = wraps ? 2 : at (f + 1) - at (f - 1);
            if (std::abs (a) > 0.05 * path.size && std::abs (b) > 0.05 * path.size)
            {
                const double off = std::arg (b * std::conj (a)) / juce::MathConstants<double>::twoPi * rate / (hop * std::max (1, apart));
                held = std::clamp (1200.0 * std::log2 (std::max (0.5, 1.0 + off / (h * hz))), -100.0, 100.0);
            }
            path.cents[(size_t) f] = held;
        }
        detrend (path.cents);
        paths.push_back (std::move (path));
    }
    if (paths.empty())
        return;
    std::sort (paths.begin(), paths.end(), [] (const Path& a, const Path& b) { return a.size > b.size; });
    if (paths.size() > 1 && paths[1].size > 0.01 * paths[0].size)
    {
        double both = 0.0, first = 1.0e-9, second = 1.0e-9;
        for (int f = 0; f < frames; ++f)
        {
            const double a = paths[0].cents[(size_t) f], b = paths[1].cents[(size_t) f];
            both += a * b;
            first += a * a;
            second += b * b;
        }
        if (agree != nullptr)
            *agree = (float) (both / std::sqrt (first * second));
        if (both < 0.5 * std::sqrt (first * second))
            return;
    }
    cents.resize ((size_t) frames);
    for (int f = 0; f < frames; ++f)
        cents[(size_t) f] = (float) std::clamp (paths[0].cents[(size_t) f], -60.0, 60.0);
}

// Fills in d.life, once its beds are made.
inline void measure (SampleData& d)
{
    auto& life = d.life;
    life = {};
    life.hop = std::max (32, (int) std::lround (0.01 * d.sampleRate));
    const double hz = d.pitched && d.period > 1.0 ? d.sampleRate / d.period : 0.0;
    const int from = std::clamp ((int) d.bedStart, 0, std::max (0, d.length - 1));
    // the held part: to where the sample is 40 dB under its loudest, a little before its end
    const int to = std::min (d.length, (int) (d.usableEnd - 0.03 * d.sampleRate));
    if (to - from > (int) (0.35 * d.sampleRate))
        follow (d.audio.getReadPointer (0) + from, d.audio.getReadPointer (1) + from, std::min (to - from, (int) (20.0 * d.sampleRate)), false,
                d.sampleRate, hz, life.hop, life.db, life.cents, &life.agree);
    life.frames = (int) life.db.size() / bands;
    const auto spread = [] (const std::vector<float>& v)
    {
        double sum = 0.0;
        for (const float x : v)
            sum += (double) x * x;
        return v.empty() ? 0.0f : (float) std::sqrt (sum / (double) v.size());
    };
    // A few moments far out of the rest (a knock, a note that changes, the way in and out of the sound) are not how it
    // moves: they are held to three times its usual swing, or they alone would set the level of all the rest.
    for (int b = 0; b < bands && life.frames > 0; ++b)
    {
        std::vector<float> sizes ((size_t) life.frames);
        for (int f = 0; f < life.frames; ++f)
            sizes[(size_t) f] = std::abs (life.db[(size_t) (f * bands + b)]);
        std::nth_element (sizes.begin(), sizes.begin() + life.frames / 2, sizes.end());
        const float most = std::max (0.5f, 3.0f * 1.48f * sizes[(size_t) (life.frames / 2)]);
        for (int f = 0; f < life.frames; ++f)
        {
            auto& x = life.db[(size_t) (f * bands + b)];
            x = std::clamp (x, -most, most);
        }
    }
    life.swing = spread (life.db);
    life.sway = spread (life.cents);
    for (int b = 0; b < bands; ++b)
    {
        double sum = 0.0;
        for (int f = 0; f < life.frames; ++f)
            sum += (double) life.db[(size_t) (f * bands + b)] * life.db[(size_t) (f * bands + b)];
        const float own = life.frames > 0 ? (float) std::sqrt (sum / life.frames) : 0.0f;
        const float wanted = std::clamp (2.0f * own, 2.2f, 3.5f);                   // dB RMS at 100 %
        life.scale[(size_t) b] = std::min (wanted / std::max (own, 0.01f), 4.0f);
        life.madeUp[(size_t) b] = std::max (0.0f, wanted - own * life.scale[(size_t) b]);
        for (int q = 0; q < 5; ++q)
        {
            double power = 0.0;
            for (int f = 0; f < life.frames; ++f)
                power += std::pow (10.0, 0.1 * 0.25 * q * life.scale[(size_t) b] * life.db[(size_t) (f * bands + b)]);
            life.even[(size_t) q][(size_t) b] = life.frames > 0 ? (float) (-10.0 * std::log10 (power / life.frames)) : 0.0f;
        }
    }
    {
        const float wanted = std::clamp (2.0f * life.sway, 5.0f, 20.0f);            // cents RMS at 100 %
        life.centsScale = life.cents.empty() ? 0.0f : std::min (wanted / std::max (life.sway, 0.01f), 3.0f);
        life.centsMadeUp = std::max (0.0f, wanted - life.sway * life.centsScale);
    }

    // The bed: measured, evened out with the same bands and measured again, twice: the bands overlap, and what is taken
    // out of one shows in the next.
    if (d.bedBright.length > 0)
    {
        const int length = d.bedBright.length;
        const float* in[2] { d.bedBright.audio.getReadPointer (0) + SampleData::Bed::pad, d.bedBright.audio.getReadPointer (1) + SampleData::Bed::pad };
        follow (in[0], in[1], length, true, d.sampleRate, hz, life.hop, life.bedDb, life.bedCents);
        const int frames = life.bedFrames = (int) life.bedDb.size() / bands;
        const auto c = Split::coefficients (d.sampleRate, 1.0);
        std::vector<float> evened ((size_t) length), left, unused;
        for (int pass = 0; pass < 2 && frames > 4; ++pass)
        {
            Split split;
            float x[bands], gain[bands] {}, step[bands] {};
            for (int i = 0; i < length; ++i)
            {
                if (i % life.hop == 0)
                    for (int b = 0; b < bands; ++b)
                    {
                        const int f = (i / life.hop) % frames;
                        gain[b] = std::pow (10.0f, -0.05f * life.bedDb[(size_t) (f * bands + b)]);
                        step[b] = (std::pow (10.0f, -0.05f * life.bedDb[(size_t) (((f + 1) % frames) * bands + b)]) - gain[b]) / (float) life.hop;
                    }
                split.process (0.5f * (in[0][i] + in[1][i]), c, x);
                float y = 0.0f;
                for (int b = 0; b < bands; ++b)
                    y += x[b] * (gain[b] += step[b]);
                evened[(size_t) i] = y;
            }
            follow (evened.data(), evened.data(), length, true, d.sampleRate, 0.0, life.hop, left, unused);
            for (size_t f = 0; f < left.size() && f < life.bedDb.size(); ++f)
                life.bedDb[f] = std::clamp (life.bedDb[f] + left[f], -9.0f, 9.0f);
        }
    }
}
}
