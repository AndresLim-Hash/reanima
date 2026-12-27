#pragma once

#include "DspUtil.h"
#include "SampleAnalysis.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <vector>

// The analyses of the new engines B, C and D (23-12-2026, docs/motores_nuevos_plan_2026-12-23.md). Projects and presets saved
// before them keep the analyses they had (SampleData::modern false): nothing here is read by those.
namespace Modern
{
inline int orderOf (int size) noexcept
{
    int order = 0;
    while ((1 << order) < size)
        ++order;
    return order;
}

// The level of the sound around each moment, over at least two of its cycles (a bass read over 10 ms wavers at twice its
// note), one value every envHop samples: the loudest around, smoothed. What engines B and D hold their gain with.
inline std::vector<float> steadyLevel (const SampleData& d)
{
    const auto& env = d.env;
    const int n = (int) env.size();
    std::vector<float> top ((size_t) n), out ((size_t) n);
    if (n == 0)
        return out;
    const int reach = std::max (1, (int) std::ceil (std::max (0.005 * d.sampleRate, d.period) / std::max (1, d.envHop)));
    for (int i = 0; i < n; ++i)
    {
        float most = 0.0f;
        for (int j = std::max (0, i - reach); j <= std::min (n - 1, i + reach); ++j)
            most = std::max (most, env[(size_t) j]);
        top[(size_t) i] = most;
    }
    double sum = 0.0;
    for (int j = 0; j < std::min (n, reach); ++j)
        sum += top[(size_t) j];
    int count = std::min (n, reach);
    for (int i = 0; i < n; ++i)
    {
        if (i + reach < n)
        {
            sum += top[(size_t) (i + reach)];
            ++count;
        }
        if (i - reach - 1 >= 0)
        {
            sum -= top[(size_t) (i - reach - 1)];
            --count;
        }
        out[(size_t) i] = (float) (sum / std::max (1, count));
    }
    return out;
}

// How far from `start` (towards +1 or -1) the sound stays within `fall` dB, up to `most` samples.
inline int steadyStretch (const SampleData& d, int start, int direction, int least, int most, double fall)
{
    const auto level = [&d] (int at) { return 20.0 * std::log10 (std::max (1.0e-6f, d.steadyAt ((double) at))); };
    const int step = std::max (1, (int) (0.02 * d.sampleRate));
    const double here = level (start + direction * step);
    int reached = least;
    double low = here, high = here;
    for (int len = step; len <= most; len += step)
    {
        const double x = level (start + direction * len);
        low = std::min (low, x);
        high = std::max (high, x);
        if (high - low > fall && len > least)
            break;
        reached = std::max (reached, len);
    }
    return std::min (reached, most);
}

// The line the level follows (dB) between two places, and how loud the sound is over them as a whole (dB).
struct Line
{
    double atStart = 0.0, atEnd = 0.0, mean = 0.0, sure = 0.0;       // sure: how far it is a line (r2, 0..1)
};
inline Line levelLine (const SampleData& d, double from, double to)
{
    double st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0, syy = 0.0, power = 0.0;
    constexpr int points = 64;
    for (int i = 0; i < points; ++i)
    {
        const double t = i / (double) (points - 1), v = std::max (1.0e-5f, d.steadyAt (from + t * (to - from))), y = 20.0 * std::log10 (v);
        st += t; sy += y; stt += t * t; sty += t * y; syy += y * y; power += v * v;
    }
    const double slope = (points * sty - st * sy) / (points * stt - st * st), base = (sy - slope * st) / points;
    const double cy = points * syy - sy * sy, cty = points * sty - st * sy;
    const double sure = cy > 1.0e-9 ? std::clamp (cty * cty / ((points * stt - st * st) * cy), 0.0, 1.0) : 0.0;
    return { base, base + slope, 10.0 * std::log10 (power / points), sure };
}

// The loop engines B and D hold a note with. Against the one before it:
//  - its colour is evened out by the slow course of each part of the spectrum (a line fitted over some 0.4 s), not frame by
//    frame, and with windows of at least 8 cycles: what beats or trembles in the sound is left alone, and the correction
//    adds nothing of its own (a 55 Hz bass held had noise 19 dB under its harmonics);
//  - it closes where the sound best matches its own beginning, a whole number of cycles later (before, its length had
//    nothing to do with them and every turn joined two moments out of phase).
// `period` comes back as the exact one the loop repeats with (0 without a note).
inline juce::AudioBuffer<float> makeLoop (const SampleData& d, int start, int len, double& period)
{
    const double sr = d.sampleRate;
    int N = juce::nextPowerOfTwo ((int) std::max (2048.0 * sr / 48000.0, 8.0 * d.period));
    while (N > 1024 && (N > len / 2 || N > 16384))
        N /= 2;
    const int H = N / 4, bins = N / 2;
    juce::dsp::FFT fft (orderOf (N));
    std::vector<float> win ((size_t) N);
    for (int i = 0; i < N; ++i)
        win[(size_t) i] = 0.5f - 0.5f * std::cos (Dsp::twoPi * (float) i / (float) N);

    const int frames = len / H + N / H + 1;
    std::vector<float> buf ((size_t) N * 2), prefix ((size_t) bins + 2);
    std::vector<float> course ((size_t) frames * (size_t) (bins + 1));
    std::vector<char> whole ((size_t) frames, 0);           // frames that lie inside the sound
    const auto frameStart = [&] (int j) { return start - N / 2 + j * H; };
    const auto fill = [&] (int j, int ch)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N; ++i)
        {
            const int t = frameStart (j) + i;
            if (t < 0 || t >= d.length)
                continue;
            const float v = ch < 0 ? 0.5f * (d.audio.getSample (0, t) + d.audio.getSample (1, t)) : d.audio.getSample (ch, t);
            buf[(size_t) i] = v * win[(size_t) i];
        }
        fft.performRealOnlyForwardTransform (buf.data(), true);
    };
    const int soundEnd = std::min (d.length, (int) d.usableEnd + (int) (0.01 * sr));
    for (int j = 0; j < frames; ++j)
    {
        whole[(size_t) j] = frameStart (j) >= 0 && frameStart (j) + N <= soundEnd;
        fill (j, -1);
        prefix[0] = 0.0f;
        for (int k = 0; k <= bins; ++k)
            prefix[(size_t) k + 1] = prefix[(size_t) k] + std::sqrt (buf[(size_t) k * 2] * buf[(size_t) k * 2] + buf[(size_t) k * 2 + 1] * buf[(size_t) k * 2 + 1]);
        for (int k = 0; k <= bins; ++k)
        {
            const int r = std::max (2, (int) (k * 0.06f));
            const int a = std::max (0, k - r), b = std::min (bins, k + r);
            course[(size_t) j * (size_t) (bins + 1) + (size_t) k] = std::log (std::max ((prefix[(size_t) b + 1] - prefix[(size_t) a]) / (float) (b - a + 1), 1.0e-9f));
        }
    }
    if (std::count (whole.begin(), whole.end(), (char) 1) < 2)
        std::fill (whole.begin(), whole.end(), (char) 1);

    // each bin's course over time: a line through the frames around each one (weighted, only frames inside the sound)
    const int reach = std::max (2, (int) (0.4 * sr / H));
    std::vector<float> gain ((size_t) frames * (size_t) (bins + 1), 0.0f);
    const float limit = std::log (6.0f);
    for (int k = 0; k <= bins; ++k)
    {
        const auto at = [&] (int j) { return course[(size_t) j * (size_t) (bins + 1) + (size_t) k]; };
        double mean = 0.0;
        int count = 0;
        for (int j = 0; j < frames; ++j)
            if (whole[(size_t) j])
            {
                mean += at (j);
                ++count;
            }
        mean /= std::max (1, count);
        for (int j = 0; j < frames; ++j)
        {
            double w = 0, x = 0, y = 0, xx = 0, xy = 0;
            for (int i = std::max (0, j - reach); i <= std::min (frames - 1, j + reach); ++i)
            {
                if (! whole[(size_t) i])
                    continue;
                const double weight = 1.0 - std::abs (i - j) / (reach + 1.0), t = i - j;
                w += weight;
                x += weight * t;
                y += weight * at (i);
                xx += weight * t * t;
                xy += weight * t * at (i);
            }
            double here = mean;
            if (w > 0.0)
            {
                const double bottom = w * xx - x * x;
                here = bottom > 1.0e-9 ? (y * xx - x * xy) / bottom : y / w;
            }
            gain[(size_t) j * (size_t) (bins + 1) + (size_t) k] = (float) std::clamp (mean - here, (double) -limit, (double) limit);
        }
    }

    juce::AudioBuffer<float> region (2, len + N * 2);
    region.clear();
    for (int ch = 0; ch < 2; ++ch)
    {
        float* out = region.getWritePointer (ch);
        for (int j = 0; j < frames; ++j)
        {
            fill (j, ch);
            for (int k = 0; k <= bins; ++k)
            {
                const float g = std::exp (gain[(size_t) j * (size_t) (bins + 1) + (size_t) k]);
                buf[(size_t) k * 2] *= g;
                buf[(size_t) k * 2 + 1] *= g;
            }
            fft.performRealOnlyInverseTransform (buf.data());
            for (int i = 0; i < N; ++i)
                if (const int o = j * H + i; o < region.getNumSamples())
                    out[o] += buf[(size_t) i] * win[(size_t) i] / 1.5f;
        }
    }

    // Where it closes. The beginning of the region is looked for further on: the two are compared as they are and with their
    // highs brought up (the fundamental alone leaves the harmonics up to a few samples off).
    const int xf = std::clamp ((int) std::max (0.12 * sr, 6.0 * d.period), 8, std::max (8, len / 3));
    const int least = std::max (std::max (1, len / 2), std::min (len - xf, (int) (4.0 * d.period))), most = std::max (least, len - xf);
    int loopLen = most;
    {
        const int size = juce::nextPowerOfTwo (len + xf);
        juce::dsp::FFT big (orderOf (size));
        std::vector<float> a ((size_t) size * 2), b ((size_t) size * 2);
        std::vector<double> score ((size_t) (most - least + 1), 0.0);
        for (const bool highs : { false, true })
        {
            std::vector<float> x ((size_t) len);
            const float* l = region.getReadPointer (0, N / 2);
            const float* r = region.getReadPointer (1, N / 2);
            float before = 0.0f;
            for (int i = 0; i < len; ++i)
            {
                const float v = 0.5f * (l[i] + r[i]);
                x[(size_t) i] = highs ? v - 0.97f * before : v;
                before = v;
            }
            std::fill (a.begin(), a.end(), 0.0f);
            std::fill (b.begin(), b.end(), 0.0f);
            std::copy (x.begin(), x.end(), a.begin());
            std::copy (x.begin(), x.begin() + xf, b.begin());
            big.performRealOnlyForwardTransform (a.data());
            big.performRealOnlyForwardTransform (b.data());
            for (int k = 0; k <= size / 2; ++k)
            {
                const float ar = a[(size_t) k * 2], ai = a[(size_t) k * 2 + 1], br = b[(size_t) k * 2], bi = -b[(size_t) k * 2 + 1];
                a[(size_t) k * 2] = ar * br - ai * bi;
                a[(size_t) k * 2 + 1] = ar * bi + ai * br;
            }
            big.performRealOnlyInverseTransform (a.data());
            std::vector<double> sum ((size_t) len + 1, 0.0);
            for (int i = 0; i < len; ++i)
                sum[(size_t) i + 1] = sum[(size_t) i] + (double) x[(size_t) i] * x[(size_t) i];
            for (int lag = least; lag <= most; ++lag)
                score[(size_t) (lag - least)] += 0.5 * a[(size_t) lag] / std::sqrt (sum[(size_t) xf] * (sum[(size_t) (lag + xf)] - sum[(size_t) lag]) + 1.0e-20);
        }
        double best = -10.0;
        for (int lag = least; lag <= most; ++lag)
            if (const double s = score[(size_t) (lag - least)] + 0.03 * lag / most; s > best)      // alike, the longer
            {
                best = s;
                loopLen = lag;
            }
    }
    juce::AudioBuffer<float> loop (2, loopLen);
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* x = region.getReadPointer (ch, N / 2);
        float* out = loop.getWritePointer (ch);
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (int i = 0; i < xf; ++i)
        {
            xy += (double) x[i] * x[i + loopLen];
            xx += (double) x[i] * x[i];
            yy += (double) x[i + loopLen] * x[i + loopLen];
        }
        const double rho = std::clamp (xy / std::sqrt (xx * yy + 1.0e-20), -0.5, 1.0);
        for (int i = 0; i < loopLen; ++i)
        {
            if (i >= xf)
            {
                out[i] = x[i];
                continue;
            }
            const double u = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * i / xf), v = 1.0 - u;     // smooth at both ends
            out[i] = (float) ((x[i] * u + x[i + loopLen] * v) / std::sqrt (u * u + v * v + 2.0 * rho * u * v));
        }
    }
    period = d.pitched && d.period > 1.0 && loopLen >= d.period ? loopLen / std::max (1.0, std::round (loopLen / d.period)) : 0.0;
    return loop;
}

// Engine C's partials followed through the whole sound (they were the 128 loudest peaks of one moment, 30 ms after the
// loudest, looked for around where they had last been): each is born when it appears and dies when it goes, is
// continued by where it was heading, and what does not last as a tone is left to the noise. The tracks are laid in up
// to 128 places, the ones that weigh most in the sound first (Parciales plays the first of them).
// The windows of the last frames do not hang over the end of the file (its last moments read low and out of tune, and
// a note held past the end was made of them): the last whole one stands for them, at the level the sound has there.
struct Peak { float bin, db, phase, pan; bool tone; };

struct Track
{
    int first = 0, last = 0, missing = 0;
    char loose = 0;                     // (SampleData::PartialModel::loose)
    float slope = 0.0f;
    double energy = 0.0, hz = 0.0, side = 0.0;
    std::vector<Peak> points;           // one a frame from `first` on
};

// share: how much of the sound's power its tones hold (0..1). windowScale: the analysis window, in times the shortest.
template <class Cancelled>
bool trackPartials (SampleData& d, const std::vector<float>& mono, int windowScale, double& share, Cancelled&& cancelled)
{
    share = 0.0;
    auto& pm = d.partials;
    pm = {};
    const double sr = d.sampleRate;
    const int n = std::min (d.length, (int) (sr * 20.0));
    if (n < 2048)
        return false;
    pm.hop = sr > 60000.0 ? 512 : 256;
    const int hop = pm.hop;
    const double rateScale = sr / 48000.0;
    int N = juce::nextPowerOfTwo ((int) std::max (2048.0 * rateScale, d.pitched ? 6.0 * d.period : 0.0));
    const int widest = juce::nextPowerOfTwo ((int) (8192.0 * rateScale)), shortest = std::min (N, widest);
    N = std::min (N * windowScale, widest);
    if (windowScale > 1 && (N > n / 3 || N < shortest * windowScale))        // (no longer than one already tried)
        return false;
    const int fftSize = N * 2, bins = fftSize / 2;
    juce::dsp::FFT fft (orderOf (fftSize));
    const float binHz = (float) (sr / fftSize);
    std::vector<float> w ((size_t) N);
    double wsum = 0.0, wPower = 0.0;
    for (int i = 0; i < N; ++i)
    {
        const double x = juce::MathConstants<double>::twoPi * i / (N - 1);
        w[(size_t) i] = (float) (0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2 * x) - 0.01168 * std::cos (3 * x));
        wsum += w[(size_t) i];
        wPower += (double) w[(size_t) i] * w[(size_t) i];
    }
    const float ampScale = (float) (2.0 / wsum);
    pm.numFrames = n / hop + 1;
    const int frames = pm.numFrames;
    const int kmin = (int) std::ceil (25.0f / binHz) + 1, kmax = std::min (bins - 6, (int) (std::min (18000.0, 0.45 * sr) / binHz));
    const int lastCentre = n >= N ? n - N / 2 : n - 1;         // the last centre whose window lies inside

    // 1. The peaks of each frame.
    std::vector<std::vector<Peak>> peaks ((size_t) frames);
    std::vector<double> power ((size_t) frames, 0.0);
    {
        std::vector<float> left ((size_t) fftSize * 2), right ((size_t) fftSize * 2), db ((size_t) bins + 1), re ((size_t) bins + 1), im ((size_t) bins + 1);
        const float* L = d.audio.getReadPointer (0);
        const float* R = d.audio.getReadPointer (1);
        for (int f = 0; f < frames; ++f)
        {
            if ((f & 31) == 0 && cancelled())
            {
                pm = {};
                return false;
            }
            const int centre = std::min (f * hop, lastCentre);
            if (f > 0 && centre == std::min ((f - 1) * hop, lastCentre))
            {
                peaks[(size_t) f] = peaks[(size_t) f - 1];      // (put where they belong below)
                power[(size_t) f] = power[(size_t) f - 1];
                continue;
            }
            std::fill (left.begin(), left.end(), 0.0f);
            std::fill (right.begin(), right.end(), 0.0f);
            for (int i = 0; i < N; ++i)
            {
                const int t = centre - N / 2 + i;
                if (t < 0 || t >= n)
                    continue;
                const size_t pos = (size_t) ((i - N / 2 + fftSize) % fftSize);
                left[pos] = L[t] * w[(size_t) i];
                right[pos] = R[t] * w[(size_t) i];
                power[(size_t) f] += (double) (mono[(size_t) t] * w[(size_t) i]) * (mono[(size_t) t] * w[(size_t) i]);
            }
            power[(size_t) f] /= wPower;
            fft.performRealOnlyForwardTransform (left.data(), true);
            fft.performRealOnlyForwardTransform (right.data(), true);
            float top = -200.0f;
            for (int k = 0; k <= bins; ++k)
            {
                re[(size_t) k] = 0.5f * (left[(size_t) k * 2] + right[(size_t) k * 2]);
                im[(size_t) k] = 0.5f * (left[(size_t) k * 2 + 1] + right[(size_t) k * 2 + 1]);
                db[(size_t) k] = 20.0f * std::log10 (std::max (std::sqrt (re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k]) * ampScale, 1.0e-9f));
                if (k >= kmin && k <= kmax)
                    top = std::max (top, db[(size_t) k]);
            }
            const float floor = std::max (top - 72.0f, -112.0f);
            auto& out = peaks[(size_t) f];
            for (int k = std::max (kmin, 6); k <= kmax; ++k)
            {
                const float a = db[(size_t) k - 1], b = db[(size_t) k], c = db[(size_t) k + 1];
                if (b <= floor || b <= a || b < c)
                    continue;
                const float bottom = a - 2.0f * b + c;
                const float p = std::abs (bottom) > 1.0e-9f ? std::clamp (0.5f * (a - c) / bottom, -0.5f, 0.5f) : 0.0f;
                const float ml = std::hypot (left[(size_t) k * 2], left[(size_t) k * 2 + 1]), mr = std::hypot (right[(size_t) k * 2], right[(size_t) k * 2 + 1]);
                // a tone draws the window's own shape: 14 dB down two bins off (four, padded); the hump of a noise is wider
                const bool tone = std::max (db[(size_t) k - 4], db[(size_t) k + 4]) < b - 6.0f;
                out.push_back ({ (float) k + p, b - 0.25f * (a - c) * p,
                                 std::atan2 (im[(size_t) k], re[(size_t) k]) / juce::MathConstants<float>::twoPi, (mr - ml) / (mr + ml + 1.0e-12f), tone });
            }
            if (out.size() > 200)
            {
                std::nth_element (out.begin(), out.begin() + 200, out.end(), [] (const Peak& a, const Peak& b) { return a.db > b.db; });
                out.resize (200);
            }
            std::sort (out.begin(), out.end(), [] (const Peak& a, const Peak& b) { return a.db > b.db; });
        }
    }
    float loudest = -200.0f;
    for (const auto& frame : peaks)
        for (const auto& p : frame)
            loudest = std::max (loudest, p.db);
    if (loudest < -110.0f)
        return false;

    // 2. From frame to frame: the loudest tracks choose first, by where each was heading and how loud it was.
    const int memory = std::max (3, N / hop / 3);
    const float quiet = std::max (loudest - 76.0f, -112.0f);
    std::vector<Track> tracks;
    std::vector<int> active;
    for (int f = 0; f < frames; ++f)
    {
        const auto& now = peaks[(size_t) f];
        std::vector<char> taken (now.size(), 0);
        std::sort (active.begin(), active.end(), [&tracks] (int a, int b) { return tracks[(size_t) a].points.back().db > tracks[(size_t) b].points.back().db; });
        std::vector<int> still;
        for (const int id : active)
        {
            auto& t = tracks[(size_t) id];
            const auto was = t.points.back();                  // a copy (27-12-2026): the points added below move the list, and it was read after
            const float expected = was.bin + t.slope * (float) (t.missing + 1);
            const float room = std::max (3.0f, 0.012f * was.bin) * (1.0f + 0.25f * (float) t.missing);
            int best = -1;
            float cost = 1.6f;
            for (size_t i = 0; i < now.size(); ++i)
            {
                if (taken[i])
                    continue;
                const float off = std::abs (now[i].bin - expected);
                if (off > room)
                    continue;
                if (const float c = off / room + std::abs (now[i].db - was.db) / 24.0f; c < cost)
                {
                    cost = c;
                    best = (int) i;
                }
            }
            if (best < 0)
            {
                if (++t.missing <= memory)
                    still.push_back (id);
                continue;
            }
            taken[(size_t) best] = 1;
            const auto& p = now[(size_t) best];
            const int apart = t.missing + 1;
            for (int g = 1; g < apart; ++g)                    // the frames it was lost in, straight across
            {
                const float x = (float) g / (float) apart;
                t.points.push_back ({ was.bin + x * (p.bin - was.bin), was.db + x * (p.db - was.db), p.phase, p.pan, false });
            }
            const float move = (p.bin - t.points[t.points.size() - (size_t) apart].bin) / (float) apart;
            t.slope += 0.3f * (std::clamp (move, -room, room) - t.slope);
            t.points.push_back (p);
            t.last = f;
            t.missing = 0;
            still.push_back (id);
        }
        active = std::move (still);
        for (size_t i = 0; i < now.size(); ++i)
            if (! taken[i] && now[i].db > quiet)
            {
                bool close = false;                             // (the skirt of a louder one is not another)
                for (size_t j = 0; j < now.size() && ! close; ++j)
                    close = j != i && now[j].db > now[i].db && std::abs (now[j].bin - now[i].bin) < 5.0f;
                if (close)
                    continue;
                Track t;
                t.first = t.last = f;
                t.points.push_back (now[i]);
                active.push_back ((int) tracks.size());
                tracks.push_back (std::move (t));
            }
    }

    // 3. Tones are what lasts as one: the hump of a noise stays for as long as its window sees it. The rest is `loose`.
    const int span = std::max (1, N / hop), startFrames = (int) ((d.peak + 0.05 * sr) / hop);
    std::vector<Track> kept, loose;
    for (auto& t : tracks)
    {
        const int length = (int) t.points.size();
        int tones = 0;
        double energy = 0.0, hz = 0.0, side = 0.0, swing = 0.0;
        for (int i = 0; i < length; ++i)
        {
            const auto& p = t.points[(size_t) i];
            const double a = std::pow (10.0, 0.1 * p.db);
            tones += p.tone ? 1 : 0;
            energy += a;
            hz += a * p.bin * binHz;
            side += a * p.pan;
            if (i > 0)
                swing += std::abs (p.bin - t.points[(size_t) i - 1].bin);
        }
        const bool early = t.first <= startFrames;
        if (length < 3)
            continue;
        t.energy = energy;
        t.hz = hz / energy;
        t.side = side / energy;
        // what wanders without a course is noise that happened to last (steps of over half a bin a frame, as a rule)
        const bool wanders = swing / length > 0.35 * hop / 256.0 * 2048.0 * rateScale / N * 2.0 && tones < (9 * length) / 10;
        const bool lasts = length >= (early ? std::max (3, span / 2) : 2 * span) && tones >= (3 * length) / 5;
        // (in between, the voices of a chorus beating inside one window: neither one tone nor a noise)
        t.loose = lasts && ! wanders ? 0 : length >= 2 * span && tones >= (2 * length) / 5 ? 2 : 1;
        (t.loose == 0 ? kept : loose).push_back (std::move (t));
    }
    tracks.clear();
    if (kept.empty() && loose.empty())
        return false;
    const auto louder = [] (const Track& a, const Track& b) { return a.energy > b.energy; };
    std::sort (kept.begin(), kept.end(), louder);
    std::sort (loose.begin(), loose.end(), louder);
    for (auto& t : loose)
        kept.push_back (std::move (t));

    // 4. Places: a track goes on where another of its pitch ended, or takes a place of its own.
    constexpr int maxPlaces = 128;
    struct Place { std::vector<int> tracks; double hz = 0.0, energy = 0.0; char loose = 0; };
    std::vector<Place> places;
    const auto isFree = [&] (const Place& p, const Track& t)
    {
        for (const int id : p.tracks)
            if (t.first <= kept[(size_t) id].last + 2 && kept[(size_t) id].first <= t.last + 2)
                return false;
        return true;
    };
    for (int id = 0; id < (int) kept.size(); ++id)
    {
        const auto& t = kept[(size_t) id];
        int best = -1;
        double nearest = 1.0;                                   // an octave
        for (int k = 0; k < (int) places.size(); ++k)
        {
            const double off = std::abs (std::log2 (t.hz / places[(size_t) k].hz));
            if (off < nearest && places[(size_t) k].loose == t.loose && isFree (places[(size_t) k], t))
            {
                nearest = off;
                best = k;
            }
        }
        if ((best < 0 || nearest > 0.05) && (int) places.size() < maxPlaces)
        {
            places.push_back ({});
            best = (int) places.size() - 1;
            places[(size_t) best].hz = t.hz;
            places[(size_t) best].loose = t.loose;
        }
        if (best < 0)
            continue;                                           // no room: the noise keeps it
        places[(size_t) best].tracks.push_back (id);
        places[(size_t) best].energy += t.energy;
    }
    // The first ones weigh most (3 dB an octave in favour of the low ones: with few Parciales, the note is there).
    std::stable_sort (places.begin(), places.end(), [] (const Place& a, const Place& b) { return a.energy / a.hz > b.energy / b.hz; });

    // 5. The model.
    const int K = (int) places.size();
    pm.numPartials = K;
    pm.amp.assign ((size_t) frames * K, 0.0f);
    pm.freq.assign ((size_t) frames * K, 0.0f);
    pm.phase.assign ((size_t) frames * K, 0.0f);
    pm.pan.assign ((size_t) K, 0.0f);
    pm.loose.assign ((size_t) K, 0);
    pm.wholeFrame = lastCentre / hop;
    const float whole = d.steadyAt ((double) lastCentre);
    const auto atEnd = [&] (int f) { return whole > 1.0e-6f ? std::min (1.25f, d.steadyAt ((double) f * hop) / whole) : 1.0f; };
    for (int k = 0; k < K; ++k)
    {
        auto& place = places[(size_t) k];
        pm.loose[(size_t) k] = place.loose;
        std::sort (place.tracks.begin(), place.tracks.end(), [&kept] (int a, int b) { return kept[(size_t) a].first < kept[(size_t) b].first; });
        double side = 0.0, energy = 0.0;
        for (size_t q = 0; q < place.tracks.size(); ++q)
        {
            const auto& t = kept[(size_t) place.tracks[q]];
            side += t.side * t.energy;
            energy += t.energy;
            // in silence, at the pitch of the one to come (the oscillator is there when it sounds)
            const int from = q == 0 ? 0 : (int) kept[(size_t) place.tracks[q - 1]].last + 2;
            for (int f = from; f < t.first; ++f)
                pm.freq[(size_t) f * K + k] = t.points.front().bin * binHz;
            for (int i = 0; i < (int) t.points.size(); ++i)
            {
                const int f = t.first + i;
                const auto& p = t.points[(size_t) i];
                const size_t at = (size_t) f * K + k;
                const float hz = p.bin * binHz;
                const int past = f * hop - lastCentre;
                pm.amp[at] = std::pow (10.0f, p.db / 20.0f) * (past > 0 ? atEnd (f) : 1.0f);
                pm.freq[at] = hz;
                pm.phase[at] = p.phase + (past > 0 ? (float) std::fmod ((double) hz * past / sr, 1.0) : 0.0f);
            }
            for (int f = t.last + 1; f < frames; ++f)
                pm.freq[(size_t) f * K + k] = t.points.back().bin * binHz;
        }
        pm.pan[(size_t) k] = energy > 0.0 ? (float) (side / energy) : 0.0f;
    }

    // The partials of a frame hold no more power than the sound has there.
    double most = 0.0, tones = 0.0, all = 0.0;
    std::vector<double> held ((size_t) frames, 0.0);
    for (int f = 0; f < frames; ++f)
    {
        double sum = 0.0;
        for (int k = 0; k < K; ++k)
            sum += 0.5 * (double) pm.amp[(size_t) f * K + k] * pm.amp[(size_t) f * K + k];
        const float g = f * hop > lastCentre ? atEnd (f) : 1.0f;
        const double limit = power[(size_t) f] * g * g;
        if (sum > limit && sum > 0.0)
        {
            const float scale = (float) std::sqrt (limit / sum);
            for (int k = 0; k < K; ++k)
                pm.amp[(size_t) f * K + k] *= scale;
            sum = limit;
        }
        held[(size_t) f] = sum;
        most = std::max (most, sum);
        all += limit;
        for (int k = 0; k < K; ++k)
            if (pm.loose[(size_t) k] == 0)
                tones += 0.5 * (double) pm.amp[(size_t) f * K + k] * pm.amp[(size_t) f * K + k];
    }
    const int top = (int) (std::max_element (held.begin(), held.end()) - held.begin());
    pm.lastFrame = frames - 1;
    while (pm.lastFrame > top && held[(size_t) pm.lastFrame] < most * 1.0e-6)
        --pm.lastFrame;
    // A file cut while it still sounds has a short fade at the cut, the editor's and not the sound's: what goes on past the
    // end goes on from before it (from its foot, a pad came back 10 dB under itself).
    if (d.endFallDbPerSec <= 0.0f)
    {
        const auto dbAt = [&] (double pos) { return 20.0 * std::log10 (std::max (1.0e-6f, d.steadyAt (pos))); };
        const double end = std::min ((double) pm.lastFrame * hop, d.usableEnd), before = end - 0.06 * sr, far = before - 0.1 * sr;
        if (far > (double) top * hop || (before > d.onset && far > d.onset))
        {
            const double level = dbAt (before), fall = std::max (0.0, (dbAt (far) - level) / 0.1);
            const auto under = [&] (int f) { return dbAt ((double) f * hop) < level - fall * ((double) f * hop - before) / sr - 2.0; };
            int f = pm.lastFrame;
            while (f > top && f * hop > before && under (f))
                --f;
            pm.lastFrame = f;
        }
    }
    pm.holdFrame = pm.lastFrame;
    // The order again, now that it is known where the note holds on: the first ones weigh in the whole sound and in what is
    // held, half and half. By the whole alone, a chord with 12 Parciales held on with two (the others had died away): 8 dB less.
    {
        const int near = std::max (0, pm.holdFrame - 4);
        std::vector<double> late ((size_t) K, 0.0), score ((size_t) K, 0.0);
        double sum = 1.0e-20, lateSum = 1.0e-20;
        for (int k = 0; k < K; ++k)
        {
            for (int f = near; f <= pm.holdFrame; ++f)
                late[(size_t) k] += (double) pm.amp[(size_t) f * K + k] * pm.amp[(size_t) f * K + k];
            lateSum += late[(size_t) k];
            sum += places[(size_t) k].energy;
        }
        std::vector<int> by ((size_t) K);
        for (int k = 0; k < K; ++k)
        {
            by[(size_t) k] = k;
            score[(size_t) k] = (places[(size_t) k].energy / sum + late[(size_t) k] / lateSum) / places[(size_t) k].hz;
        }
        std::stable_sort (by.begin(), by.end(), [&score] (int a, int b) { return score[(size_t) a] > score[(size_t) b]; });
        const auto arrange = [&by, K] (auto& values)
        {
            auto was = values;
            for (size_t at = 0; at + (size_t) K <= was.size(); at += (size_t) K)
                for (int k = 0; k < K; ++k)
                    values[at + (size_t) k] = was[at + (size_t) by[(size_t) k]];
        };
        arrange (pm.amp);
        arrange (pm.freq);
        arrange (pm.phase);
        arrange (pm.pan);
        arrange (pm.loose);
    }
    {
        float strong = 0.0f, low = 1.0e9f;
        for (int k = 0; k < K; ++k)
            strong = std::max (strong, pm.amp[(size_t) top * K + k]);
        for (int k = 0; k < K; ++k)
            if (pm.amp[(size_t) top * K + k] > 0.0316f * strong)
                low = std::min (low, pm.freq[(size_t) top * K + k]);
        pm.refFreq = std::clamp (low, 20.0f, 8000.0f);
    }
    share = all > 0.0 ? tones / all : 0.0;
    // How each goes on past the end: as it was falling over the last part of its sound, as far as it was falling along a
    // line (r2): one that beats goes as the whole does.
    // (A stretch shorter than `enough` tells little: the last syllable of a voice is not how the voice dies away.)
    constexpr double enough = 0.3;
    float whole2 = std::max (3.0f, d.detected.fadeDbPerSec);
    {
        double st = 0, sy = 0, stt = 0, sty = 0, syy = 0;
        int count = 0;
        for (int f = std::max (top, pm.lastFrame / 2); f <= std::min (pm.lastFrame, lastCentre / hop); ++f, ++count)
        {
            const double t = (double) f * hop / sr, y = 20.0 * std::log10 (std::max (1.0e-6f, d.steadyAt ((double) f * hop)));
            st += t; sy += y; stt += t * t; sty += t * y; syy += y * y;
        }
        if (count >= 8)
        {
            const double ct = std::max (1.0e-12, count * stt - st * st), cy = std::max (1.0e-12, count * syy - sy * sy), cty = count * sty - st * sy;
            const double sure = std::clamp (cty * cty / (ct * cy), 0.0, 1.0) * std::min (1.0, count * hop / (enough * sr));
            whole2 = (float) (sure * std::clamp (-cty / ct, 0.3, 400.0) + (1.0 - sure) * whole2);
        }
    }
    pm.decayDbPerSec.assign ((size_t) K, whole2);
    for (int k = 0; k < K; ++k)
    {
        float peak = 0.0f;
        for (int f = 0; f <= pm.lastFrame; ++f)
            peak = std::max (peak, pm.amp[(size_t) f * K + k]);
        int from = pm.lastFrame;
        while (from > 0 && pm.amp[(size_t) (from - 1) * K + k] > peak * 1.0e-4f)
            --from;
        from = std::max (from, std::max (top, pm.lastFrame / 2));
        double st = 0, sy = 0, stt = 0, sty = 0, syy = 0;
        int count = 0;
        for (int f = from; f <= std::min (pm.lastFrame, lastCentre / hop); ++f)
        {
            const float a = pm.amp[(size_t) f * K + k];
            if (a <= 0.0f)
                continue;
            const double t = (double) f * hop / sr, y = 20.0 * std::log10 (a);
            st += t; sy += y; stt += t * t; sty += t * y; syy += y * y;
            ++count;
        }
        if (count >= 8)
        {
            const double ct = std::max (1.0e-12, count * stt - st * st), cy = std::max (1.0e-12, count * syy - sy * sy), cty = count * sty - st * sy;
            const double fit = std::clamp (-cty / ct, 0.3, 400.0), sure = std::clamp (cty * cty / (ct * cy), 0.0, 1.0) * std::min (1.0, count * hop / (enough * sr));
            pm.decayDbPerSec[(size_t) k] = (float) (sure * fit + (1.0 - sure) * whole2);
        }
    }
    return true;
}

// The window that tells the most tones apart: a bright pluck is best seen through a short one, the voices of a chord
// or a wide pad through a longer one (through the short, they run into each other and pass for noise).
template <class Cancelled>
bool trackPartials (SampleData& d, const std::vector<float>& mono, Cancelled&& cancelled)
{
    SampleData::PartialModel best;
    double most = -1.0;
    for (const int scale : { 1, 2, 4 })
    {
        double share = 0.0;
        const bool found = trackPartials (d, mono, scale, share, cancelled);
        if (cancelled())
            break;
        if (found && share > most + (scale > 1 ? 0.1 : 0.0))
        {
            most = share;
            best = std::move (d.partials);
        }
    }
    d.partials = std::move (best);
    return d.partials.valid();
}

// PartialModel::rest: once the noise is measured.
inline void findRests (SampleData& d)
{
    auto& pm = d.partials;
    const int K = pm.numPartials, nb = SampleData::PartialModel::numBands, hop = pm.hop;
    const int reach = std::max (4, (int) (0.35 * d.sampleRate / hop));
    for (const bool end : { false, true })
    {
        auto& rest = pm.rest[end ? 1 : 0];
        rest.amp.assign ((size_t) K, 0.0f);
        rest.freq.assign ((size_t) K, 0.0f);
        rest.noise.fill (0.0f);
        const int centre = end ? pm.lastFrame : std::clamp ((int) std::round (d.sustainPos / hop), 0, pm.lastFrame);
        const int from = std::max (0, centre - (end ? reach : reach / 2)), to = std::min (pm.lastFrame, centre + reach / 2);
        // each frame at the level the sound has at the centre: it is the colour that is averaged, not a fall
        const auto levelOf = [&] (int f) { return std::max (1.0e-5f, d.steadyAt ((double) f * hop)); };
        // (the silences between syllables are not what the note rests on: a voice cut in pieces was held 20 dB under itself)
        float loudest = 0.0f;
        for (int f = from; f <= to; ++f)
            loudest = std::max (loudest, levelOf (f));
        const auto sounds = [&] (int f) { return levelOf (f) >= 0.2f * loudest; };
        int count = 0;
        // (the level of the centre, along the line the level follows there: stopped at the top of a tremolo, the note
        // went on 3 dB over the sound)
        double lt = 0.0, ly = 0.0, ltt = 0.0, lty = 0.0;
        for (int f = from; f <= to; ++f)
        {
            if (! sounds (f))
                continue;
            ++count;
            const double t = f - centre, y = std::log ((double) levelOf (f));
            lt += t; ly += y; ltt += t * t; lty += t * y;
        }
        const double spread = count * ltt - lt * lt, slope = spread > 0.0 ? (count * lty - lt * ly) / spread : 0.0;
        const float here = std::clamp ((float) std::exp ((ly - slope * lt) / count), std::min (loudest, 0.5f * levelOf (centre)), loudest);
        for (int k = 0; k < K; ++k)
        {
            if (pm.loose[(size_t) k] == 1)
                continue;
            double squares = 0.0, st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0, syy = 0.0, weights = 0.0;
            for (int f = from; f <= to; ++f)
            {
                if (! sounds (f))
                    continue;
                const double a = pm.amp[(size_t) f * K + k] * std::min (4.0f, here / levelOf (f)), hz = pm.freq[(size_t) f * K + k], t = f - centre, w = a * a;
                squares += w;
                if (w <= 0.0)
                    continue;
                weights += w; st += w * t; sy += w * hz; stt += w * t * t; sty += w * t * hz; syy += w * hz * hz;
            }
            rest.amp[(size_t) k] = (float) std::sqrt (squares / count);
            const float now = pm.freq[(size_t) centre * K + k];
            rest.freq[(size_t) k] = now;
            if (weights > 0.0)
            {
                // a glide goes on from where it got to, a vibrato from its middle
                const double ct = weights * stt - st * st, cy = weights * syy - sy * sy, cty = weights * sty - st * sy;
                const double line = ct > 1.0e-12 && cy > 1.0e-12 ? std::clamp (cty * cty / (ct * cy), 0.0, 1.0) : 0.0;
                rest.freq[(size_t) k] = (float) (line > 0.8 ? now : sy / weights);
            }
        }
        std::vector<float> course ((size_t) count);
        for (int b = 0; b < nb; ++b)
        {
            // (at the sustain point, the middle one: the frames next to an attack hold its noise, and a steady tone held
            // right after it hissed)
            int q = 0;
            for (int f = from; f <= to; ++f)
                if (sounds (f))
                    course[(size_t) q++] = pm.noiseHeld[(size_t) f * nb + b] * std::min (4.0f, here / levelOf (f));
            if (end)
            {
                double squares = 0.0;
                for (const float a : course)
                    squares += (double) a * a;
                rest.noise[(size_t) b] = (float) std::sqrt (squares / count);
                continue;
            }
            std::nth_element (course.begin(), course.begin() + count / 2, course.end());
            rest.noise[(size_t) b] = course[(size_t) (count / 2)];
        }
    }
}
}
