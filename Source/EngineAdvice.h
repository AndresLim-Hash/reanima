#pragma once

#include "Params.h"
#include "SampleAnalysis.h"
#include "SynthEngine.h"

#include <cmath>
#include <functional>
#include <map>
#include <memory>

// Which engine suits a sample (23-12-2026, «Motor recomendado»). Not a rule about kinds of sound: the sample is played with
// the six engines, a note held at its own pitch and a fifth up, and each is set against the sample itself (read at that
// speed). Measured on 88 samples of ten kinds, engine A comes closest in most; the others where the numbers say so (C holds
// a clear low note cleaner; B and D what swells slowly; E and F what has no steady note). About a second, off the audio thread.
namespace EngineAdvice
{
struct Result
{
    int engine = -1;                        // P::EngineId; -1: not known
    juce::String why;                       // for the tooltip
    std::array<float, 6> off {};            // how far each engine is from the sample (less is closer; 0 all: not measured)
};

using Audio = juce::AudioBuffer<float>;

namespace detail
{
constexpr double pi2 = 6.283185307179586;

inline double levelDb (const std::vector<float>& x, int from, int to)
{
    double sum = 0.0;
    for (int i = from; i < to; ++i)
        sum += (double) x[(size_t) i] * x[(size_t) i];
    return 10.0 * std::log10 (sum / std::max (1, to - from) + 1.0e-14);
}

inline const std::vector<float>& window (int n)
{
    thread_local std::map<int, std::vector<float>> made;
    auto& w = made[n];
    if (w.empty())
        for (int i = 0; i < n; ++i)
            w.push_back ((float) (0.5 - 0.5 * std::cos (pi2 * i / (n - 1))));
    return w;
}

// The colour: the share of the power in each of 24 bands, 50 Hz to 12 kHz.
inline std::array<double, 24> colour (const std::vector<float>& x, double sr)
{
    constexpr int order = 12, n = 1 << order;
    juce::dsp::FFT fft (order);
    const auto& w = window (n);
    std::vector<float> z ((size_t) n * 2);
    std::vector<double> power ((size_t) n / 2 + 1, 0.0);
    const int size = (int) x.size();
    for (int at = 0; at == 0 || at + n <= size; at += n / 2)
    {
        std::fill (z.begin(), z.end(), 0.0f);
        for (int i = 0; i < n && at + i < size; ++i)
            z[(size_t) i] = x[(size_t) (at + i)] * w[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (z.data(), true);
        for (size_t k = 0; k < power.size(); ++k)
            power[k] += (double) z[k] * z[k];
    }
    std::array<double, 24> bands {};
    const double top = std::min (12000.0, 0.45 * sr), hz = sr / n;
    double all = 1.0e-20;
    for (int b = 0; b < 24; ++b)
    {
        const double lo = 50.0 * std::pow (top / 50.0, b / 24.0), hi = std::max (lo + hz, 50.0 * std::pow (top / 50.0, (b + 1) / 24.0));
        for (int k = (int) std::ceil (lo / hz); k * hz < hi && k < (int) power.size(); ++k)
            bands[(size_t) b] += power[(size_t) k];
        all += bands[(size_t) b];
    }
    for (auto& b : bands)
        b /= all;
    return bands;
}

// dB between two colours, each band by its weight in the first.
inline double apart (const std::array<double, 24>& a, const std::array<double, 24>& b)
{
    double sum = 0.0, weights = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        const double w = std::max (a[i], 1.0e-4), d = 10.0 * std::log10 (std::max (a[i], 1.0e-5) / std::max (b[i], 1.0e-5));
        sum += w * d * d;
        weights += w;
    }
    return std::sqrt (sum / weights);
}

// How much the wave repeats itself (dB; a clean note 30 and more, noise under 0).
inline double clarity (const std::vector<float>& x, double sr)
{
    constexpr int order = 14, n = 1 << order, half = n / 2;
    juce::dsp::FFT fft (order);
    const auto& w = window (half);
    const auto correlate = [&] (std::vector<float>& z)
    {
        fft.performRealOnlyForwardTransform (z.data());
        for (int k = 0; k <= half; ++k)
        {
            z[(size_t) k * 2] = z[(size_t) k * 2] * z[(size_t) k * 2] + z[(size_t) k * 2 + 1] * z[(size_t) k * 2 + 1];
            z[(size_t) k * 2 + 1] = 0.0f;
        }
        for (int k = half + 1; k < n; ++k)
            z[(size_t) k * 2] = z[(size_t) k * 2 + 1] = 0.0f;
        fft.performRealOnlyInverseTransform (z.data());
    };
    std::vector<float> own ((size_t) n * 2, 0.0f), z ((size_t) n * 2);
    std::copy (w.begin(), w.end(), own.begin());
    correlate (own);
    double sum = 0.0;
    int count = 0;
    for (int at = 0; at == 0 || at + half <= (int) x.size(); at += half / 2)
    {
        std::fill (z.begin(), z.end(), 0.0f);
        for (int i = 0; i < half && at + i < (int) x.size(); ++i)
            z[(size_t) i] = x[(size_t) (at + i)] * w[(size_t) i];
        correlate (z);
        double best = 1.0e-3;
        if (z[0] > 1.0e-12f)
            for (int lag = (int) (sr / 900.0); lag < (int) (sr / 30.0) && lag < half * 9 / 10; ++lag)       // (nearer its end the window has nothing left to divide by)
                best = std::max (best, (double) z[(size_t) lag] / own[(size_t) lag] * own[0] / z[0]);
        sum += 10.0 * std::log10 (best / std::max (1.0 - best, 1.0e-4));
        ++count;
    }
    return sum / count;
}

// How much its level moves (dB) around its own slow curve, 30 ms at a time.
inline double sway (const std::vector<float>& x, double sr)
{
    const int block = (int) (0.03 * sr), n = (int) x.size() / block;
    if (n < 5)
        return 0.0;
    std::vector<double> level;
    for (int i = 0; i < n; ++i)
        level.push_back (levelDb (x, i * block, (i + 1) * block));
    // a parabola through them (least squares, on t from -1 to 1: its three terms made orthogonal)
    double mean = 0.0, slope = 0.0, bend = 0.0, tt = 0.0, qq = 0.0, t2 = 0.0;
    const auto t = [n] (int i) { return 2.0 * i / (n - 1) - 1.0; };
    for (int i = 0; i < n; ++i)
        t2 += t (i) * t (i) / n;
    for (int i = 0; i < n; ++i)
    {
        const double q = t (i) * t (i) - t2, v = level[(size_t) i];
        mean += v / n;
        slope += v * t (i);
        bend += v * q;
        tt += t (i) * t (i);
        qq += q * q;
    }
    slope /= tt;
    bend /= std::max (1.0e-12, qq);
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double d = level[(size_t) i] - mean - slope * t (i) - bend * (t (i) * t (i) - t2);
        sum += d * d / n;
    }
    return std::sqrt (sum);
}
} // namespace detail

// Every setting where a new sound has it, with the envelope detected, held (Sostenido).
inline ParamSnapshot heldNote (const SampleData& s, int engine)
{
    ParamSnapshot p {};
    for (int i = 0; i < P::Count; ++i)
        p[(size_t) i] = P::defs()[(size_t) i].def;
    const auto set = [&p] (int index, float v)
    {
        const auto& d = P::defs()[(size_t) index];
        p[(size_t) index] = juce::jlimit (d.min, d.max, v);
    };
    set (P::Volume, 0.0f);
    set (P::AmpA, s.detected.attack * 1000.0f);
    set (P::AmpCurve, s.detected.curve);
    set (P::AmpD, s.detected.decay * 1000.0f);
    set (P::AmpS, s.detected.sustain);
    set (P::AmpFade, s.detected.fadeDbPerSec);
    set (P::AmpR, s.detected.release * 1000.0f);
    set (P::TransientMs, s.transientMs);
    set (P::StartPos, s.length > 0 ? (float) (s.onset / s.length) : 0.0f);
    p[P::Engine] = (float) engine;                      // (menus and switches have no range to hold them to)
    p[P::SustainType] = (float) P::SustainHold;
    p[P::NewEngines] = s.modern ? 1.0f : 0.0f;
    p[P::GrainCoherent] = SynthEngine::clearNote (s) ? 1.0f : 0.0f;
    return p;
}

// `s`: with the analysis for every engine. `giveUp`: asked between notes (the result then has no engine).
inline Result of (const std::shared_ptr<const SampleData>& s, const std::function<bool()>& giveUp = {})
{
    Result out;
    if (s == nullptr || s->length < 64 || ! s->forAllEngines)
        return out;
    const auto name = [] (int engine) { return P::choicesOf (P::Engine)[engine].upToFirstOccurrenceOf (" ", false, false); };

    // What dies away by itself is not a sound to hold: A plays the file and goes on from its end.
    if (s->excitation.sustain < 0.3f)
    {
        out.engine = P::EngineRebuild;
        out.why = P::u8 ("Este sonido se apaga solo. A lo toca tal cual y completa lo que falte si alargas la nota.");
        return out;
    }

    const double sr = s->sampleRate;
    std::vector<float> file ((size_t) s->length);
    for (int i = 0; i < s->length; ++i)
        file[(size_t) i] = 0.5f * (s->audio.getSample (0, i) + s->audio.getSample (s->audio.getNumChannels() - 1, i));

    // the part that sounds (25 dB under its loudest 10 ms), and the body of it
    const int block = std::max (1, (int) (0.01 * sr));
    double loudest = -200.0;
    for (int at = 0; at + block <= s->length; at += block)
        loudest = std::max (loudest, detail::levelDb (file, at, at + block));
    int first = -1, last = 0;
    for (int at = 0; at + block <= s->length; at += block)
        if (detail::levelDb (file, at, at + block) > loudest - 25.0)
        {
            if (first < 0)
                first = at;
            last = at + block;
        }
    if (first < 0 || last - first < (int) (0.08 * sr))
    {
        out.why = P::u8 ("El sample es demasiado corto para comparar los motores.");
        return out;
    }
    const int from = first + (int) (0.2 * (last - first)), to = std::min (first + (int) (0.85 * (last - first)), from + (int) (12.0 * sr));
    const std::vector<float> body (file.begin() + from, file.begin() + to);
    const std::vector<float> start (file.begin() + first, file.begin() + std::min (s->length, first + (int) (0.12 * sr)));
    const bool longEnough = body.size() > 9000;

    struct Terms { double colour = 0, clean = 0, moves = 0, start = 0; double all() const { return colour + clean + moves + start; } };
    std::array<Terms, 6> terms;
    constexpr int fifths[] = { 0, 7 };
    for (const int semitones : fifths)
    {
        const double ratio = std::exp2 (semitones / 12.0);
        std::vector<float> wanted ((size_t) (body.size() / ratio));
        for (size_t i = 0; i < wanted.size(); ++i)
        {
            const double at = i * ratio;
            const auto k = (size_t) at;
            const float t = (float) (at - (double) k);
            wanted[i] = body[k] + t * (body[std::min (k + 1, body.size() - 1)] - body[k]);
        }
        const auto wantedColour = detail::colour (wanted, sr);
        const double wantedClarity = longEnough ? detail::clarity (wanted, sr) : 0.0, wantedSway = longEnough ? detail::sway (wanted, sr) : 0.0;

        for (int engine = 0; engine < 6; ++engine)
        {
            if (giveUp != nullptr && giveUp())
                return out;
            auto e = std::make_unique<SynthEngine>();
            e->withoutWorker();
            const auto p = heldNote (*s, engine);
            e->prepare (sr);
            e->setSample (s);
            e->prepareFx (p);
            constexpr int size = 512;
            const int total = (int) (3.1 * sr);
            Audio buffer (2, size);
            std::vector<float> played;
            played.reserve ((size_t) total + size);
            for (int at = 0; at < total; at += size)
            {
                juce::MidiBuffer midi;
                if (at == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey + semitones, 1.0f), 0);
                e->process (buffer, midi, p, 120.0);
                for (int i = 0; i < size; ++i)
                    played.push_back (0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i)));
            }
            auto& t = terms[(size_t) engine];
            const std::vector<float> held (played.begin() + (int) (1.2 * sr), played.begin() + total);
            if (detail::levelDb (held, 0, (int) held.size()) < -75.0)
            {
                t.colour += 15.0;       // it went silent
                continue;
            }
            t.colour += 0.5 * detail::apart (wantedColour, detail::colour (held, sr));
            if (longEnough)
                t.clean += 0.5 * 0.25 * std::min (16.0, std::abs (wantedClarity - detail::clarity (held, sr)));
            t.moves += 0.5 * 0.6 * std::min (8.0, std::abs (wantedSway - detail::sway (held, sr)));
            if (semitones == 0)
            {
                const std::vector<float> began (played.begin(), played.begin() + std::min (played.size(), start.size()));
                double shape = 0.0, ours = -200.0, theirs = -200.0;
                const int step = (int) (0.02 * sr), steps = (int) began.size() / step;
                std::vector<double> a, b;
                for (int i = 0; i < steps; ++i)
                {
                    a.push_back (detail::levelDb (start, i * step, (i + 1) * step));
                    b.push_back (detail::levelDb (began, i * step, (i + 1) * step));
                    theirs = std::max (theirs, a.back());
                    ours = std::max (ours, b.back());
                }
                for (int i = 0; i < steps; ++i)
                    shape += std::min (20.0, std::abs ((a[(size_t) i] - theirs) - (b[(size_t) i] - ours))) / steps;
                t.start = 0.25 * std::min (20.0, detail::apart (detail::colour (start, sr), detail::colour (began, sr))) + 0.1 * shape;
            }
        }
    }

    int best = P::EngineRebuild;
    for (int engine = 0; engine < 6; ++engine)
    {
        out.off[(size_t) engine] = (float) terms[(size_t) engine].all();
        if (terms[(size_t) engine].all() < terms[(size_t) best].all())
            best = engine;
    }
    // (a difference one would not hear is no reason to leave A, the lightest and the one that plays the file itself)
    if (terms[P::EngineRebuild].all() - terms[(size_t) best].all() <= 0.6)
        best = P::EngineRebuild;
    out.engine = best;

    if (best == P::EngineRebuild)
        out.why = P::u8 ("Reanima ha mantenido una nota de este sample con los seis motores, y A es el que más se le parece (o empata).");
    else
    {
        const auto& a = terms[P::EngineRebuild];
        const auto& b = terms[(size_t) best];
        const double gains[] = { a.colour - b.colour, a.clean - b.clean, a.moves - b.moves, a.start - b.start };
        const char* words[] = { "conserva mejor su timbre", "suena tan limpio, o tan áspero, como el sample", "se mueve más como el sample", "su principio se parece más" };
        const auto most = (size_t) (std::max_element (std::begin (gains), std::end (gains)) - std::begin (gains));
        out.why = P::u8 ("Reanima ha mantenido una nota de este sample con los seis motores, y ") + name (best) + P::u8 (" es el que más se le parece: ")
                + P::u8 (words[most]) + ".";
    }
    return out;
}
} // namespace EngineAdvice
