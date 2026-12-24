#pragma once

#include "SampleAnalysis.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

// The sample taken apart in three (23-12-2026), for engines D and F: what holds a pitch (tone), what strikes (hit) and
// what is left, breath and hiss (air). The three add up to the sample, to rounding.
//
// Two rounds, after Fierro and Välimäki's decomposition into sines, transients and noise (arXiv 2210.14041): the tones are
// taken first, through a long window, from how steady each bin is in time against how flat the spectrum is around it; the
// strikes, from what is left, through a short one, the other way round. A bin between two kinds is shared between them.
// Here the partials engine C follows through the sound are tones too, wherever they go: a vibrato or a bass that slides
// is not steady in any bin.
namespace Parts
{
constexpr double longest = 30.0;        // seconds: three more copies of the sample are kept

// The median of the last values put in, kept in order.
class Sliding
{
public:
    explicit Sliding (int most) { sorted.reserve ((size_t) most + 1); }
    void clear() noexcept { sorted.clear(); }
    void put (float v) { sorted.insert (std::upper_bound (sorted.begin(), sorted.end(), v), v); }
    void take (float v)
    {
        const auto at = std::lower_bound (sorted.begin(), sorted.end(), v);
        if (at != sorted.end())
            sorted.erase (at);
    }
    float middle() const noexcept { return sorted.empty() ? 0.0f : sorted[sorted.size() / 2]; }

private:
    std::vector<float> sorted;
};

struct Spectra
{
    int size = 0, hop = 0, bins = 0, frames = 0;
    std::vector<float> power;                       // [frame * bins + k], magnitudes of both channels together
    const float* row (int f) const noexcept { return power.data() + (size_t) f * (size_t) bins; }
};

// Frame f is centred at f * hop.
template <class Mask, class Cancelled>
void through (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, int size, int hop, Mask&& makeMask, Cancelled&& cancelled)
{
    const int n = in.getNumSamples(), bins = size / 2 + 1, frames = n / hop + 2;
    juce::dsp::FFT fft (juce::roundToInt (std::log2 ((double) size)));
    std::vector<float> window ((size_t) size), buffer ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
    const auto load = [&] (int ch, int f)
    {
        const float* x = in.getReadPointer (ch);
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        const int start = f * hop - size / 2;
        for (int i = std::max (0, -start), end = std::min (size, n - start); i < end; ++i)
            buffer[(size_t) i] = x[start + i] * window[(size_t) i];
        fft.performRealOnlyForwardTransform (buffer.data(), true);
    };

    Spectra s;
    s.size = size;
    s.hop = hop;
    s.bins = bins;
    s.frames = frames;
    s.power.assign ((size_t) frames * (size_t) bins, 0.0f);
    for (int f = 0; f < frames; ++f)
    {
        if (cancelled())
            return;
        float* row = s.power.data() + (size_t) f * (size_t) bins;
        for (int ch = 0; ch < 2; ++ch)
        {
            load (ch, f);
            for (int k = 0; k < bins; ++k)
                row[k] += buffer[(size_t) k * 2] * buffer[(size_t) k * 2] + buffer[(size_t) k * 2 + 1] * buffer[(size_t) k * 2 + 1];
        }
        for (int k = 0; k < bins; ++k)
            row[k] = std::sqrt (row[k]);
    }

    std::vector<float> mask ((size_t) frames * (size_t) bins, 0.0f);
    makeMask (s, mask);
    if (cancelled())
        return;

    out.setSize (2, n);
    out.clear();
    const float scale = 1.0f / (1.5f * (float) size / (4.0f * (float) hop));       // Hann twice, summed at this hop
    for (int f = 0; f < frames; ++f)
    {
        if (cancelled())
            return;
        const float* m = mask.data() + (size_t) f * (size_t) bins;
        for (int ch = 0; ch < 2; ++ch)
        {
            load (ch, f);
            for (int k = 0; k < bins; ++k)
            {
                buffer[(size_t) k * 2] *= m[k];
                buffer[(size_t) k * 2 + 1] *= m[k];
            }
            fft.performRealOnlyInverseTransform (buffer.data());
            float* y = out.getWritePointer (ch);
            const int start = f * hop - size / 2;
            for (int i = std::max (0, -start), end = std::min (size, n - start); i < end; ++i)
                y[start + i] += buffer[(size_t) i] * window[(size_t) i] * scale;
        }
    }
}

// along: the median over time around each frame; across: over frequency around each bin.
inline void medians (const Spectra& s, int reachFrames, int reachBins, std::vector<float>& along, std::vector<float>& across)
{
    along.assign (s.power.size(), 0.0f);
    across.assign (s.power.size(), 0.0f);
    Sliding time (2 * reachFrames + 1), freq (2 * reachBins + 1);
    for (int k = 0; k < s.bins; ++k)
    {
        const auto at = [&] (int f) { return s.power[(size_t) f * (size_t) s.bins + (size_t) k]; };
        time.clear();
        for (int f = 0; f < std::min (s.frames, reachFrames); ++f)
            time.put (at (f));
        for (int f = 0; f < s.frames; ++f)
        {
            if (f + reachFrames < s.frames)
                time.put (at (f + reachFrames));
            if (f - reachFrames - 1 >= 0)
                time.take (at (f - reachFrames - 1));
            along[(size_t) f * (size_t) s.bins + (size_t) k] = time.middle();
        }
    }
    for (int f = 0; f < s.frames; ++f)
    {
        const float* row = s.row (f);
        freq.clear();
        for (int k = 0; k < std::min (s.bins, reachBins); ++k)
            freq.put (row[k]);
        for (int k = 0; k < s.bins; ++k)
        {
            if (k + reachBins < s.bins)
                freq.put (row[k + reachBins]);
            if (k - reachBins - 1 >= 0)
                freq.take (row[k - reachBins - 1]);
            across[(size_t) f * (size_t) s.bins + (size_t) k] = freq.middle();
        }
    }
}

// How much of a bin belongs to a kind, from how far it leans to it (0.5: neither).
inline float share (float lean, float from, float full) noexcept
{
    if (lean >= full)
        return 1.0f;
    if (lean <= from)
        return 0.0f;
    const float x = std::sin (juce::MathConstants<float>::halfPi * (lean - from) / (full - from));
    return x * x;
}

// What stands in narrow lines out of what is around it, over a third of a second each side: a partial too faint, or too
// blurred by its neighbours (a choir, a wide pad), to be told from the breath in one frame, where a peak of the noise
// is as tall. Over many the noise evens out and the line stays. Around it: the spectrum with every line narrower than
// `reach` bins taken off (its opening), which keeps the colour the breath has, resonances and all.
// floor: how loud that is around each bin (the breath through a mouth or a flute has resonances, narrower than what the
// medians look at, that passed for tones).
// Each frame counts the same, whatever it has within 250 Hz of each bin: by its power, a breath that swells was measured from
// a few loud frames, and in a few frames noise has lines.
inline void lines (const Spectra& s, double binHz, double sr, std::vector<float>& mask, std::vector<float>& floor)
{
    floor.assign (mask.size(), 0.0f);
    const int half = std::max (1, (int) std::lround (0.35 * sr / s.hop)), span = std::min (s.frames, 2 * half + 1);
    // how far the average of so many frames, that overlap, still wanders in plain noise
    const double wander = std::sqrt ((double) s.size / (2.9 * s.hop) / span);
    if (wander > 0.55)
        return;
    const float from = (float) (1.0 - (1.0 - 1.65 * wander) / (1.0 + 3.6 * wander)), full = 0.5f + 0.5f * from;
    const int bins = s.bins;
    std::vector<double> sum ((size_t) bins, 0.0);
    std::vector<float> mean ((size_t) bins), even ((size_t) bins), low ((size_t) bins);
    std::vector<int> reach ((size_t) bins);
    for (int k = 0; k < bins; ++k)
        reach[(size_t) k] = std::min (32, 6 + (int) (0.025 * k));       // (two notes of a chord that meet; half a semitone of vibrato)
    const double loudest = *std::max_element (s.power.begin(), s.power.end()), nothing = 1.0e-10 * loudest * loudest + 1.0e-24;
    const int near = std::max (3, (int) std::lround (250.0 / binHz));
    std::vector<double> run ((size_t) bins + 1, 0.0), level ((size_t) bins);
    // how loud a frame is around each bin
    const auto levels = [&] (int f)
    {
        const float* row = s.row (f);
        for (int k = 0; k < bins; ++k)
            run[(size_t) k + 1] = run[(size_t) k] + (double) row[k] * row[k];
        for (int k = 0; k < bins; ++k)
        {
            const int a = std::max (0, k - near), b = std::min (bins, k + near + 1);
            level[(size_t) k] = std::max (0.0, run[(size_t) b] - run[(size_t) a]) / (b - a) + nothing;
        }
    };
    const auto add = [&] (int f, double sign)
    {
        levels (f);
        const float* row = s.row (f);
        for (int k = 0; k < bins; ++k)
            sum[(size_t) k] += sign * row[k] * row[k] / level[(size_t) k];
    };
    int first = 0;
    for (int f = 0; f < span; ++f)
        add (f, 1.0);
    for (int f = 0; f < s.frames; ++f)
    {
        for (const int wanted = std::clamp (f - half, 0, s.frames - span); first < wanted; ++first)
        {
            add (first, -1.0);
            add (first + span, 1.0);
        }
        for (int k = 0; k < bins; ++k)
            mean[(size_t) k] = (float) std::max (0.0, sum[(size_t) k]);
        for (int k = 0; k < bins; ++k)
            even[(size_t) k] = (mean[(size_t) std::max (0, k - 1)] + mean[(size_t) k] + mean[(size_t) std::min (bins - 1, k + 1)]) / 3.0f;
        for (int k = 0; k < bins; ++k)
            low[(size_t) k] = *std::min_element (even.begin() + std::max (0, k - reach[(size_t) k]), even.begin() + std::min (bins, k + reach[(size_t) k] + 1));
        float* m = mask.data() + (size_t) f * (size_t) bins;
        float* a = floor.data() + (size_t) f * (size_t) bins;
        levels (f);
        for (int k = 1; k < bins; ++k)
        {
            if (mean[(size_t) k] <= 1.0e-20f)
                continue;
            const float around = *std::max_element (low.begin() + std::max (0, k - reach[(size_t) k]), low.begin() + std::min (bins, k + reach[(size_t) k] + 1));
            m[k] = share (1.0f - around / mean[(size_t) k], from, full);
            a[k] = std::sqrt (around / (float) span * (float) level[(size_t) k]);
        }
    }
}

// The loudest of |x| (both channels) within `reach` samples each side.
inline std::vector<float> peaksAround (const juce::AudioBuffer<float>& x, int reach)
{
    const int n = x.getNumSamples(), block = std::max (1, reach / 2), blocks = n / block + 1;
    std::vector<float> most ((size_t) blocks, 0.0f), out ((size_t) blocks, 0.0f);
    for (int b = 0; b < blocks; ++b)
        if (const int from = b * block, count = std::min (block, n - from); count > 0)
            most[(size_t) b] = std::max (x.getMagnitude (0, from, count), x.getMagnitude (1, from, count));
    for (int b = 0; b < blocks; ++b)
        for (int q = std::max (0, b - 2); q <= std::min (blocks - 1, b + 2); ++q)
            out[(size_t) b] = std::max (out[(size_t) b], most[(size_t) q]);
    return out;
}

// audio: two channels. partials: engine C's, before they are tuned or split (or none). Fills tone, hit and air.
template <class Cancelled>
bool separate (const juce::AudioBuffer<float>& audio, double sr, double period, const SampleData::PartialModel* partials,
               juce::AudioBuffer<float>& tone, juce::AudioBuffer<float>& hit, juce::AudioBuffer<float>& air, Cancelled&& cancelled)
{
    const int n = audio.getNumSamples();
    const double rate = sr / 48000.0;
    const int widest = juce::nextPowerOfTwo ((int) (8192.0 * rate * 0.999)), narrowest = widest / 2;
    const int size = period > 0.0 ? std::clamp (juce::nextPowerOfTwo ((int) (8.0 * period)), narrowest, widest) : widest;
    const int hop = size / 8;

    // 1. The tones
    through (audio, tone, size, hop, [&] (const Spectra& s, std::vector<float>& mask)
    {
        const double binHz = sr / size;
        std::vector<float> along, across, floor;
        medians (s, std::max (2, (int) std::lround (0.1 * sr / hop)), std::max (3, (int) std::lround (250.0 / binHz)), along, across);
        lines (s, binHz, sr, mask, floor);
        for (size_t i = 0; i < mask.size(); ++i)
            mask[i] = std::max (mask[i], share (along[i] / (along[i] + std::max (across[i], floor[i]) + 1.0e-12f), 0.72f, 0.84f));
        if (partials == nullptr || ! partials->tracked || partials->numPartials <= 0)
            return;
        const auto& pm = *partials;
        const int K = pm.numPartials;
        for (int f = 0; f < s.frames; ++f)
        {
            const double centre = std::min ((double) pm.lastFrame, (double) f * hop / pm.hop);
            const int at = (int) centre, reach = std::max (1, size / 4 / pm.hop);
            const int before = std::max (0, at - reach), after = std::min (pm.lastFrame, at + reach);
            for (int k = 0; k < K; ++k)
            {
                if (pm.loose[(size_t) k] != 0 || pm.amp[(size_t) at * K + k] <= 0.0f)
                    continue;
                const float hz = pm.freq[(size_t) at * K + k];
                const auto there = [&] (int q) { return pm.amp[(size_t) q * K + k] > 0.0f ? pm.freq[(size_t) q * K + k] : hz; };
                const double bin = hz / binHz, swing = 0.5 * std::abs (there (after) - there (before)) / binHz;
                const double half = 2.0 + std::min (12.0, swing);
                const int peak = (int) std::lround (bin);
                if (peak < 1 || peak >= s.bins - 1)
                    continue;
                // it stands out of what is around it (8 dB), or it is one more of the peaks of the noise
                float top = 0.0f;
                for (int q = std::max (0, peak - 1); q <= std::min (s.bins - 1, peak + 1); ++q)
                    top = std::max (top, s.row (f)[q]);
                const float over = top / (across[(size_t) f * (size_t) s.bins + (size_t) peak] + 1.0e-12f);
                const float sure = share (over / (over + 1.0f), 0.66f, 0.78f);
                if (sure <= 0.0f)
                    continue;
                for (int q = std::max (0, (int) std::ceil (bin - half - 1.0)); q <= std::min (s.bins - 1, (int) std::floor (bin + half + 1.0)); ++q)
                {
                    const float edge = (float) std::clamp (half + 1.0 - std::abs (q - bin), 0.0, 1.0);
                    auto& m = mask[(size_t) f * (size_t) s.bins + (size_t) q];
                    m = std::max (m, sure * edge);
                }
            }
        }
    }, cancelled);
    if (cancelled())
        return false;

    // What is left of the note itself: its upper harmonics where they come and go too fast for the long window (a filter that
    // opens for 50 ms, a vibrato, the pulses of a low bass, which one by one look like strikes). Asked a few harmonics at a
    // time, in a window of six cycles or more: whether what is there lies on the harmonics of the note or evenly between them.
    if (period > 0.0)
    {
        juce::AudioBuffer<float> rest (2, n), more;
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::subtract (rest.getWritePointer (ch), audio.getReadPointer (ch), tone.getReadPointer (ch), n);
        const int few = std::clamp (juce::nextPowerOfTwo ((int) (6.0 * period)), 1024, 16384), fewHop = few / 4;
        through (rest, more, few, fewHop, [&] (const Spectra& s, std::vector<float>& mask)
        {
            const double binHz = sr / few, own = sr / period;
            for (int f = 0; f < s.frames; ++f)
            {
                // the note at this moment, from its partials (its own pitch without them)
                double f0 = own;
                if (partials != nullptr && partials->tracked && partials->numPartials > 0)
                {
                    const auto& pm = *partials;
                    const int at = (int) std::min ((double) pm.lastFrame, (double) f * fewHop / pm.hop);
                    double sum = 0.0, weights = 0.0;
                    for (int k = 0; k < pm.numPartials; ++k)
                    {
                        const double a = pm.amp[(size_t) at * pm.numPartials + k], hz = pm.freq[(size_t) at * pm.numPartials + k], h = std::round (hz / own);
                        if (a <= 0.0 || pm.loose[(size_t) k] != 0 || h < 1.0 || h > 24.0 || std::abs (hz / (h * own) - 1.0) > 0.25 / h + 0.02)
                            continue;
                        sum += a * hz;              // (a partial h times higher tells the note h times better)
                        weights += a * h;
                    }
                    if (weights > 0.0)
                        f0 = sum / weights;
                }
                const double spacing = f0 / binHz;
                if (spacing < 3.0)
                    continue;
                const float* row = s.row (f);
                float* m = mask.data() + (size_t) f * (size_t) s.bins;
                constexpr int together = 6;
                const int most = (int) ((s.bins - 2) / spacing);
                for (int h = 1; h <= most; h += together)
                {
                    const int from = std::max (1, (int) std::ceil ((h - 0.5) * spacing)), to = std::min (s.bins - 1, (int) ((h + together - 0.5) * spacing));
                    double on = 0.0, all = 1.0e-20;
                    for (int k = from; k <= to; ++k)
                    {
                        const double x = k / spacing, off = std::abs (x - std::round (x)), e = (double) row[k] * row[k];
                        all += e;
                        if (off < 0.25)
                            on += e;
                    }
                    const float voiced = share ((float) (on / all), 0.72f, 0.86f);
                    if (voiced <= 0.0f)
                        continue;
                    for (int k = from; k <= to; ++k)
                    {
                        const double x = k / spacing;
                        m[k] = voiced * (float) std::clamp ((0.42 - std::abs (x - std::round (x))) / 0.12, 0.0, 1.0);
                    }
                }
            }
        }, cancelled);
        if (cancelled())
            return false;
        for (int ch = 0; ch < 2; ++ch)
            tone.addFrom (ch, 0, more, ch, 0, n);
    }

    // The long window rings before an attack (its tone begins half a window early): the tone is never louder than the
    // sound is there, within 3 ms. What it gives up goes back to what is left.
    {
        const int reach = std::max (8, (int) (0.003 * sr)), block = std::max (1, reach / 2);
        const auto whole = peaksAround (audio, reach), its = peaksAround (tone, reach);
        std::vector<float> gain (whole.size());
        for (size_t b = 0; b < gain.size(); ++b)
            gain[b] = its[b] > 1.0e-9f ? std::min (1.0f, 1.1f * whole[b] / its[b]) : 1.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* y = tone.getWritePointer (ch);
            for (int i = 0; i < n; ++i)
            {
                const float at = (float) i / (float) block - 0.5f;
                const int b = std::clamp ((int) std::floor (at), 0, (int) gain.size() - 1), next = std::min ((int) gain.size() - 1, b + 1);
                const float t = std::clamp (at - (float) b, 0.0f, 1.0f);
                y[i] *= gain[(size_t) b] + t * (gain[(size_t) next] - gain[(size_t) b]);
            }
        }
    }

    // 2. The strikes, from what is left
    juce::AudioBuffer<float> left (2, n);
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::subtract (left.getWritePointer (ch), audio.getReadPointer (ch), tone.getReadPointer (ch), n);
    const int small = juce::nextPowerOfTwo ((int) (512.0 * rate * 0.999)), smallHop = small / 4;
    through (left, hit, small, smallHop, [&] (const Spectra& s, std::vector<float>& mask)
    {
        std::vector<float> along, across;
        medians (s, std::max (2, (int) std::lround (0.1 * sr / smallHop)), std::max (2, (int) std::lround (250.0 * small / sr)), along, across);
        for (size_t i = 0; i < mask.size(); ++i)
            mask[i] = share (across[i] / (along[i] + across[i] + 1.0e-12f), 0.70f, 0.82f);
    }, cancelled);
    if (cancelled())
        return false;

    // 3. What is left
    air.setSize (2, n);
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::subtract (air.getWritePointer (ch), left.getReadPointer (ch), hit.getReadPointer (ch), n);
    return true;
}

// Where each strike begins, 3 ms before its rise (cuts: the first 0, the last past the end), and where it is loudest (rises).
inline void strikes (SampleData::Parts& p, const juce::AudioBuffer<float>& whole, double sr)
{
    const auto& hit = p.hit;
    const int n = hit.getNumSamples(), block = std::max (1, (int) (0.001 * sr)), blocks = n / block;
    std::vector<float> level ((size_t) std::max (0, blocks));
    float top = 0.0f;
    for (int b = 0; b < blocks; ++b)
        top = std::max (top, level[(size_t) b] = std::max (hit.getMagnitude (0, b * block, block), hit.getMagnitude (1, b * block, block)));
    // (over what is worth playing apart: 40 dB under the sample's own peak, and 34 under its loudest strike)
    const float peak = std::max (whole.getMagnitude (0, 0, n), whole.getMagnitude (1, 0, n)), least = std::max (0.02f * top, 0.01f * peak);
    // (a sound cut short ends in a click: no strike of its own)
    const int body = std::max (1, n - (int) (0.02 * sr));
    const float strongest = std::max (p.hit.getMagnitude (0, 0, body), p.hit.getMagnitude (1, 0, body));
    // (measured in 49 samples: with the strikes 22 dB or more under the peak, playing them at their own pitch changes 1 dB)
    p.struck = strongest > 0.08f * peak;
    auto& cuts = p.cuts;
    cuts = { 0.0 };
    int last = -1000;
    for (int b = 1; b < blocks; ++b)
    {
        float before = 0.0f;
        for (int q = std::max (0, b - 10); q < b; ++q)
            before = std::max (before, level[(size_t) q]);
        if (level[(size_t) b] > least && level[(size_t) b] > 2.0f * before && b - last >= 30)
        {
            last = b;
            if (const double at = (b - 3) * (double) block; at > cuts.back() + 0.02 * sr)
                cuts.push_back (at);
        }
    }
    cuts.push_back ((double) n + 1.0e9);
    p.rises.clear();
    for (size_t k = 0; k + 1 < cuts.size(); ++k)
    {
        // (within 30 ms of its beginning: a strike, not what follows it)
        const int from = (int) cuts[k] / block, to = std::min ({ blocks, from + 30, (int) std::min (cuts[k + 1] / block, 1.0e9) });
        int most = from;
        for (int b = from; b < to; ++b)
            if (level[(size_t) b] > level[(size_t) most])
                most = b;
        p.rises.push_back (std::max (cuts[k], (double) most * block));
    }
}

// The power per sample of `audio` in one stretch (both channels).
inline double powerOf (const juce::AudioBuffer<float>& audio, int from, int to) noexcept
{
    double sum = 0.0;
    from = std::max (0, from);
    to = std::min (audio.getNumSamples(), to);
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        for (int i = from; i < to; ++i)
            sum += (double) audio.getSample (ch, i) * audio.getSample (ch, i);
    return sum / std::max (1, (to - from) * std::max (1, audio.getNumChannels()));
}

// What most of some levels come to: their mean without those that stand over the rest (more than 2 dB over the middle one).
inline double usual (std::vector<double> v)
{
    if (v.empty())
        return 0.0;
    auto sorted = v;
    std::nth_element (sorted.begin(), sorted.begin() + (std::ptrdiff_t) (sorted.size() / 2), sorted.end());
    const double most = 1.6 * sorted[sorted.size() / 2];
    double sum = 0.0;
    int count = 0;
    for (const double x : v)
        if (x <= most)
        {
            sum += x;
            ++count;
        }
    return count > 0 ? sum / count : 0.0;
}

// How loud the breath is against the whole of the sound, over a stretch: as it is most of the time. By its mean power, the
// puff a note starts with was held for as long as the note (7 dB too much breath in a brass and in a pluck).
inline double shareOfBreath (const juce::AudioBuffer<float>& air, const juce::AudioBuffer<float>& whole, int from, int to, double sr)
{
    const int block = std::max (64, (int) (0.03 * sr));
    std::vector<double> shares;
    for (int at = from; at + block <= to; at += block)
        if (const double all = powerOf (whole, at, at + block); all > 1.0e-14)
            shares.push_back (std::min (1.0, powerOf (air, at, at + block) / all));
    if (shares.size() >= 4)
        return usual (std::move (shares));
    const double all = powerOf (whole, from, to);
    return all > 0.0 ? std::min (1.0, powerOf (air, from, to) / all) : 0.0;
}

// A steady noise with the colour and the width a stretch of the breath has, 2.7 s long (at 48 kHz), that closes on itself.
inline void texture (const juce::AudioBuffer<float>& air, int from, int to, juce::AudioBuffer<float>& out)
{
    // As fine a picture as a few frames allow: what is breath in a pad or a choir still gathers around its notes.
    const int small = std::clamp (juce::nextPowerOfTwo (std::max (1, (to - from) / 6)) / 2, 2048, 8192), smallOrder = juce::roundToInt (std::log2 ((double) small));
    const int bins = small / 2 + 1;
    constexpr int order = 17, size = 1 << order;
    from = std::clamp (from, 0, std::max (0, air.getNumSamples() - small));
    to = std::max (from + 1, std::min (to - small, air.getNumSamples() - small) + 1);
    juce::dsp::FFT fft (smallOrder), wide (order);
    std::vector<float> x ((size_t) small * 2), y ((size_t) small * 2);
    std::vector<double> ll ((size_t) bins), rr ((size_t) bins), lr ((size_t) bins);
    const auto load = [&] (int ch, int at, std::vector<float>& z)
    {
        std::fill (z.begin(), z.end(), 0.0f);
        const float* a = air.getReadPointer (ch);
        for (int i = 0; i < small && at + i < air.getNumSamples(); ++i)
            z[(size_t) i] = a[at + i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) small));
        fft.performRealOnlyForwardTransform (z.data(), true);
    };
    // (its colour, too, is the one it has most of the time, each frequency by itself: a puff can be in a few of them)
    std::vector<std::array<float, 3>> seen;
    int frames = 0;
    for (int at = from; at < to; at += small / 4, ++frames)
    {
        load (0, at, x);
        load (1, at, y);
        for (int k = 0; k < bins; ++k)
        {
            const float a = x[(size_t) k * 2], b = x[(size_t) k * 2 + 1], c = y[(size_t) k * 2], d = y[(size_t) k * 2 + 1];
            seen.push_back ({ a * a + b * b, c * c + d * d, a * c + b * d });
        }
    }
    std::vector<float> powers ((size_t) frames);
    for (int k = 0; k < bins; ++k)
    {
        const auto at = [&] (int f) -> const std::array<float, 3>& { return seen[(size_t) f * (size_t) bins + (size_t) k]; };
        for (int f = 0; f < frames; ++f)
            powers[(size_t) f] = at (f)[0] + at (f)[1];
        std::nth_element (powers.begin(), powers.begin() + frames / 2, powers.end());
        const float most = frames >= 6 ? 3.0f * powers[(size_t) (frames / 2)] : std::numeric_limits<float>::max();
        int count = 0;
        for (int f = 0; f < frames; ++f)
            if (const auto& v = at (f); v[0] + v[1] <= most)
            {
                ll[(size_t) k] += v[0];
                rr[(size_t) k] += v[1];
                lr[(size_t) k] += v[2];
                ++count;
            }
        for (auto* v : { &ll, &rr, &lr })
            (*v)[(size_t) k] /= std::max (1, count);
    }
    // (A few frames of noise are a rough picture of its colour: over a tenth of each frequency. With many, as it is: the breath
    // of a choir gathers around its notes, and spread evenly between them it is a hiss.)
    const int reach = (to - from) / (small / 4) >= 16 ? bins : 20;
    const auto smooth = [&] (std::vector<double>& v)
    {
        std::vector<double> sum ((size_t) bins + 1, 0.0);
        for (int k = 0; k < bins; ++k)
            sum[(size_t) k + 1] = sum[(size_t) k] + v[(size_t) k];
        for (int k = 0; k < bins; ++k)
        {
            const int r = std::max (1, k / reach), a = std::max (0, k - r), b = std::min (bins, k + r + 1);
            v[(size_t) k] = (sum[(size_t) b] - sum[(size_t) a]) / (b - a);
        }
    };
    smooth (ll);
    smooth (rr);
    smooth (lr);

    juce::Random rng (0x5eed);
    const auto normal = [&rng]
    {
        const double r = std::sqrt (-std::log (1.0 - rng.nextDouble())), a = juce::MathConstants<double>::twoPi * rng.nextDouble();
        return std::pair { r * std::cos (a), r * std::sin (a) };
    };
    std::vector<float> left ((size_t) size * 2, 0.0f), right ((size_t) size * 2, 0.0f);
    for (int k = 1; k < size / 2; ++k)
    {
        const double at = (double) k * small / size;
        const int i = std::min (bins - 2, (int) at);
        const double t = at - i;
        const auto read = [&] (const std::vector<double>& v) { return v[(size_t) i] + t * (v[(size_t) i + 1] - v[(size_t) i]); };
        const double l = std::sqrt (read (ll)), r = std::sqrt (read (rr));
        const double alike = l > 0.0 && r > 0.0 ? std::clamp (read (lr) / (l * r), 0.0, 1.0) : 1.0;
        const auto a = normal(), b = normal();
        const double other = std::sqrt (1.0 - alike * alike);
        left[(size_t) k * 2] = (float) (l * a.first);
        left[(size_t) k * 2 + 1] = (float) (l * a.second);
        right[(size_t) k * 2] = (float) (r * (alike * a.first + other * b.first));
        right[(size_t) k * 2 + 1] = (float) (r * (alike * a.second + other * b.second));
    }
    wide.performRealOnlyInverseTransform (left.data());
    wide.performRealOnlyInverseTransform (right.data());
    out.setSize (2, size);
    out.copyFrom (0, 0, left.data(), size);
    out.copyFrom (1, 0, right.data(), size);
    const double made = powerOf (out, 0, size);
    if (made > 0.0)
        out.applyGain ((float) std::sqrt (powerOf (air, from, to + small) / made));
}

// The colour of what is not a note along the sample (SampleData::Parts::airSum).
inline void airColour (SampleData::Parts& p, double sr)
{
    using P = SampleData::Parts;
    const int size = juce::nextPowerOfTwo ((int) (2048.0 * sr / 48000.0 * 0.999)), bins = size / 2 + 1, n = p.air.getNumSamples();
    p.airHop = size / 4;
    p.airFrames = n / p.airHop + 1;
    p.airSum.assign (((size_t) p.airFrames + 1) * P::airBands * 2, 0.0);
    juce::dsp::FFT fft (juce::roundToInt (std::log2 ((double) size)));
    std::vector<float> window ((size_t) size), x ((size_t) size * 2);
    double energy = 0.0;
    for (int i = 0; i < size; ++i)
    {
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        energy += (double) window[(size_t) i] * window[(size_t) i];
    }
    // The bins of each band (its half octave tenths either side; at least the nearest one, in the lows)
    std::array<std::pair<int, int>, P::airBands> span;
    for (int b = 0; b < P::airBands; ++b)
    {
        const double centre = P::airLowest * std::exp2 ((double) b / P::airPerOctave) * size / sr, half = std::exp2 (0.5 / P::airPerOctave);
        const int from = std::clamp ((int) std::ceil (centre / half), 1, bins - 1);
        span[(size_t) b] = { from, std::clamp ((int) std::ceil (centre * half), from + 1, bins) };
    }
    for (int f = 0; f < p.airFrames; ++f)
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* a = p.air.getReadPointer (ch);
            const float* h = p.hit.getReadPointer (ch);
            std::fill (x.begin(), x.end(), 0.0f);
            const int start = f * p.airHop - size / 2;
            for (int i = std::max (0, -start), end = std::min (size, n - start); i < end; ++i)
                x[(size_t) i] = (a[start + i] + h[start + i]) * window[(size_t) i];
            fft.performRealOnlyForwardTransform (x.data(), true);
            for (int b = 0; b < P::airBands; ++b)
            {
                double sum = 0.0;
                for (int k = span[(size_t) b].first; k < span[(size_t) b].second; ++k)
                    sum += (double) x[(size_t) k * 2] * x[(size_t) k * 2] + (double) x[(size_t) k * 2 + 1] * x[(size_t) k * 2 + 1];
                const bool above = P::airLowest * std::exp2 ((double) b / P::airPerOctave) > 0.5 * sr;
                const size_t at = ((size_t) f * P::airBands + (size_t) b) * 2 + (size_t) ch;
                p.airSum[at + P::airBands * 2] = p.airSum[at] + (above ? 0.0 : sum / (span[(size_t) b].second - span[(size_t) b].first) / energy);
            }
        }
}
}
