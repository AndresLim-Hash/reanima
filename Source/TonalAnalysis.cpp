#include "TonalAnalysis.h"
#include "SampleAnalysis.h"
#include "KeyDetect.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Tonal
{
namespace
{
constexpr int lowMidi = 21, numMidi = 88;           // A0 .. C8
constexpr int harmonics = 8;
constexpr int harmonicOffset[harmonics] = { 0, 12, 19, 24, 28, 31, 34, 36 };      // round (12 log2 h)

// Temperley (1999), Krumhansl-Kessler (1982), Faraldo's EDMA (2016): major, minor.
constexpr float profiles[3][2][12] = {
    { { 5.0f, 2.0f, 3.5f, 2.0f, 4.5f, 4.0f, 2.0f, 4.5f, 2.0f, 3.5f, 1.5f, 4.0f },
      { 5.0f, 2.0f, 3.5f, 4.5f, 2.0f, 4.0f, 2.0f, 4.5f, 3.5f, 2.0f, 1.5f, 4.0f } },
    { { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f },
      { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f } },
    { { 1.00f, 0.29f, 0.50f, 0.40f, 0.60f, 0.56f, 0.32f, 0.80f, 0.31f, 0.45f, 0.42f, 0.39f },
      { 1.00f, 0.31f, 0.44f, 0.58f, 0.33f, 0.49f, 0.29f, 0.78f, 0.43f, 0.29f, 0.53f, 0.32f } } };

float correlation (const std::array<float, 12>& x, const float* profile, int root)
{
    float mx = 0.0f, mp = 0.0f;
    for (int i = 0; i < 12; ++i)
    {
        mx += x[(size_t) i];
        mp += profile[i];
    }
    mx /= 12.0f;
    mp /= 12.0f;
    float sxy = 0.0f, sxx = 0.0f, syy = 0.0f;
    for (int i = 0; i < 12; ++i)
    {
        const float a = x[(size_t) ((i + root) % 12)] - mx, b = profile[i] - mp;
        sxy += a * b;
        sxx += a * a;
        syy += b * b;
    }
    return sxx > 0.0f && syy > 0.0f ? sxy / std::sqrt (sxx * syy) : 0.0f;
}

float median (float* v, int count)
{
    std::nth_element (v, v + count / 2, v + count);
    return v[count / 2];
}

void normalise (float* v, int count)
{
    float s = 0.0f;
    for (int i = 0; i < count; ++i)
        s += v[i];
    if (s > 0.0f)
        for (int i = 0; i < count; ++i)
            v[i] /= s;
}
}

std::array<float, 24> keyFits (const std::array<float, 12>& pcs)
{
    std::array<float, 24> fit {};
    for (int r = 0; r < 12; ++r)
        for (int m = 0; m < 2; ++m)
        {
            float s = 0.0f;
            for (const auto& set : profiles)
                s += correlation (pcs, set[m], r);
            fit[(size_t) (m * 12 + r)] = s / 3.0f;
        }
    return fit;
}

Features analyse (const juce::AudioBuffer<float>& audio, int numSamples, double rate)
{
    Features f;
    // the first 20 s: enough for any loop (16 bars at 96 BPM), and a long file costs no more than that
    const int n = std::min ({ numSamples, audio.getNumSamples(), rate > 0.0 ? (int) (20.0 * rate) : 0 });
    if (n < 2048 || rate <= 0.0)
        return f;
    f.seconds = (float) (n / rate);
    std::vector<float> mono ((size_t) n);
    const int channels = audio.getNumChannels();
    for (int i = 0; i < n; ++i)
    {
        float v = 0.0f;
        for (int c = 0; c < channels; ++c)
            v += audio.getSample (c, i);
        mono[(size_t) i] = v / (float) std::max (1, channels);
    }
    float peak = 0.0f;
    for (const float v : mono)
        peak = std::max (peak, std::abs (v));
    if (peak <= 1.0e-6f)
        return f;
    int last = n - 1;
    while (last > 0 && std::abs (mono[(size_t) last]) < peak * 0.001f)
        --last;
    f.soundSeconds = (float) (last / rate);
    f.yinMidi = SampleAnalysis::quickNote (mono.data(), n, rate, f.yinSure);

    // 1. The spectrum, in frames of 8192 (16384 over 60 kHz), hop a quarter; up to 4.5 kHz.
    const int order = rate > 60000.0 ? 14 : 13, size = 1 << order, hop = size / 4;
    const int bins = std::min (size / 2 - 2, (int) (4500.0 * size / rate));
    const int frames = n >= size ? (n - size) / hop + 1 : 1;
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), buffer ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
    std::vector<float> spec ((size_t) frames * (size_t) bins), level ((size_t) frames);
    for (int fr = 0; fr < frames; ++fr)
    {
        const int start = fr * hop;
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        double power = 0.0;
        for (int i = 0; i < size && start + i < n; ++i)
        {
            const float v = mono[(size_t) (start + i)];
            power += (double) v * v;
            buffer[(size_t) i] = v * window[(size_t) i];
        }
        level[(size_t) fr] = (float) std::sqrt (power / size);
        fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
        std::copy (buffer.begin(), buffer.begin() + bins, spec.begin() + (std::ptrdiff_t) fr * bins);
    }
    const float loudest = *std::max_element (level.begin(), level.end());

    // 2. Harmonic and percussive parts: a median along time (9 frames) and along frequency (17 bins); the harmonic
    // part keeps the share H^2 / (H^2 + P^2) of each bin.
    std::vector<float> harmonic ((size_t) frames * (size_t) bins);
    {
        double all = 0.0, percussive = 0.0;
        float tmp[32];
        for (int fr = 0; fr < frames; ++fr)
        {
            const int t0 = std::max (0, fr - 4), t1 = std::min (frames - 1, fr + 4);
            const float* row = spec.data() + (std::ptrdiff_t) fr * bins;
            for (int k = 0; k < bins; ++k)
            {
                int c = 0;
                for (int t = t0; t <= t1; ++t)
                    tmp[c++] = spec[(size_t) t * (size_t) bins + (size_t) k];
                const float h = median (tmp, c);
                c = 0;
                for (int j = std::max (0, k - 8); j <= std::min (bins - 1, k + 8); ++j)
                    tmp[c++] = row[j];
                const float p = median (tmp, c);
                const float mask = h * h / (h * h + p * p + 1.0e-20f);
                const float x = row[k];
                harmonic[(size_t) fr * (size_t) bins + (size_t) k] = x * mask;
                all += (double) x * x;
                percussive += (double) x * x * (1.0f - mask) * (1.0f - mask);
            }
        }
        f.percussiveShare = all > 0.0 ? (float) (percussive / all) : 0.0f;
    }

    // 3. The harmonic part's peaks (27 Hz .. 4.5 kHz), then the tuning (their circular mean deviation from the notes).
    struct Peak { int frame; float midi, mag; };
    std::vector<Peak> peaks;
    peaks.reserve ((size_t) frames * 40);
    const int kLow = std::max (2, (int) std::ceil (27.0 * size / rate));
    for (int fr = 0; fr < frames; ++fr)
    {
        if (level[(size_t) fr] < loudest * 0.0056f)        // 45 dB under the loudest frame: silence
            continue;
        const float* row = harmonic.data() + (std::ptrdiff_t) fr * bins;
        float top = 0.0f;
        for (int k = kLow; k < bins - 1; ++k)
            top = std::max (top, row[k]);
        if (top <= 0.0f)
            continue;
        for (int k = kLow; k < bins - 1; ++k)
        {
            const float b = row[k];
            if (b > row[k - 1] && b >= row[k + 1] && b > 0.02f * top)
            {
                const float a = row[k - 1], c = row[k + 1];
                const float curve = a - 2.0f * b + c;
                const float shift = curve < -1.0e-12f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / curve) : 0.0f;
                const double hz = (k + shift) * rate / size;
                peaks.push_back ({ fr, (float) (69.0 + 12.0 * std::log2 (hz / 440.0)), b });
            }
        }
    }
    {
        double re = 0.0, im = 0.0;
        for (const auto& p : peaks)
        {
            const double a = juce::MathConstants<double>::twoPi * (p.midi - std::round (p.midi));
            re += p.mag * std::cos (a);
            im += p.mag * std::sin (a);
        }
        f.tuningCents = (re != 0.0 || im != 0.0) ? (float) (100.0 * std::atan2 (im, re) / juce::MathConstants<double>::twoPi) : 0.0f;
    }

    // 4. Each frame: its semitone spectrum, and the notes in it one by one by harmonic summation.
    std::vector<float> semis ((size_t) numMidi + 40);
    double total = 0.0, explained = 0.0;
    int sounding = 0, voiced = 0, chordy = 0;
    double polySum = 0.0;
    std::array<double, 12> pcs {}, bass {};
    std::array<double, numMidi> noteW {};
    std::array<std::array<double, 12>, 8> seg {};
    const float tune = f.tuningCents / 100.0f;
    size_t pi = 0;
    for (int fr = 0; fr < frames; ++fr)
    {
        std::fill (semis.begin(), semis.end(), 0.0f);
        bool any = false;
        while (pi < peaks.size() && peaks[pi].frame < fr)
            ++pi;
        for (; pi < peaks.size() && peaks[pi].frame == fr; ++pi)
        {
            const float m = peaks[pi].midi - tune;
            const int note = (int) std::round (m);
            if (std::abs (m - (float) note) > 0.4f || note < lowMidi || note >= lowMidi + numMidi + 40)
                continue;
            semis[(size_t) (note - lowMidi)] += peaks[pi].mag;
            any = true;
        }
        if (! any)
            continue;
        ++sounding;
        const double frameTotal = std::accumulate (semis.begin(), semis.end(), 0.0);
        total += frameTotal;
        float first = 0.0f;
        int count = 0, lowest = -1;
        double frameExplained = 0.0;
        struct Found { int note; float salience; };
        std::array<Found, 6> found {};
        for (int iteration = 0; iteration < 6; ++iteration)
        {
            float best = 0.0f;
            int bestNote = -1;
            for (int c = 24 - lowMidi; c <= 96 - lowMidi; ++c)
            {
                float s = 0.0f;
                float w = 1.0f;
                for (int h = 0; h < harmonics; ++h, w *= 0.84f)
                    s += w * semis[(size_t) (c + harmonicOffset[h])];
                // a note with nothing at its own pitch is most likely an octave of the real one
                if (semis[(size_t) c] < 0.15f * semis[(size_t) (c + 12)])
                    s *= 0.5f;
                if (s > best)
                {
                    best = s;
                    bestNote = c;
                }
            }
            if (bestNote < 0 || best <= 0.0f || (first > 0.0f && best < 0.2f * first))
                break;
            if (first <= 0.0f)
                first = best;
            frameExplained += semis[(size_t) bestNote];
            semis[(size_t) bestNote] = 0.0f;
            for (int h = 1; h < harmonics; ++h)
            {
                auto& v = semis[(size_t) (bestNote + harmonicOffset[h])];
                frameExplained += 0.6 * v;
                v *= 0.4f;
            }
            found[(size_t) count++] = { bestNote + lowMidi, best };
        }
        explained += frameExplained;
        int counted = 0;
        const int segment = std::min (7, fr * 8 / std::max (1, frames));
        for (int i = 0; i < count; ++i)
            if (found[(size_t) i].salience >= 0.25f * first)
            {
                ++counted;
                const int note = found[(size_t) i].note, pc = note % 12;
                pcs[(size_t) pc] += found[(size_t) i].salience;
                noteW[(size_t) (note - lowMidi)] += found[(size_t) i].salience;
                seg[(size_t) segment][(size_t) pc] += found[(size_t) i].salience;
                if (lowest < 0 || note < lowest)
                    lowest = note;
            }
        if (frameExplained >= 0.5 * frameTotal)
        {
            ++voiced;
            polySum += counted;
            chordy += counted >= 3 ? 1 : 0;
            if (lowest >= 0)
                bass[(size_t) (lowest % 12)] += first;
        }
    }

    f.pitchedShare = total > 0.0 ? (float) (explained / total) : 0.0f;
    f.voicedFrames = sounding > 0 ? (float) voiced / (float) sounding : 0.0f;
    f.meanPolyphony = voiced > 0 ? (float) (polySum / voiced) : 0.0f;
    f.chordFrames = voiced > 0 ? (float) chordy / (float) voiced : 0.0f;
    for (int i = 0; i < 12; ++i)
    {
        f.pcs[(size_t) i] = (float) pcs[(size_t) i];
        f.bass[(size_t) i] = (float) bass[(size_t) i];
    }
    for (int i = 0; i < numMidi; ++i)
        f.notes[(size_t) i] = (float) noteW[(size_t) i];
    normalise (f.pcs.data(), 12);
    normalise (f.bass.data(), 12);
    normalise (f.notes.data(), numMidi);
    f.topPcShare = *std::max_element (f.pcs.begin(), f.pcs.end());
    f.topNoteShare = *std::max_element (f.notes.begin(), f.notes.end());

    // how much the notes move from one part of the time to the next
    double changeSum = 0.0, changeWeight = 0.0;
    std::array<float, 12> previous {};
    bool havePrevious = false;
    for (int s = 0; s < 8; ++s)
    {
        std::array<float, 12> v {};
        double sum = 0.0;
        for (int i = 0; i < 12; ++i)
            sum += seg[(size_t) s][(size_t) i];
        if (sum <= 0.0)
            continue;
        for (int i = 0; i < 12; ++i)
            v[(size_t) i] = (float) (seg[(size_t) s][(size_t) i] / sum);
        f.segmentPcs[(size_t) f.segments++] = v;
        if (havePrevious)
        {
            float dot = 0.0f, a = 0.0f, b = 0.0f;
            for (int i = 0; i < 12; ++i)
            {
                dot += v[(size_t) i] * previous[(size_t) i];
                a += v[(size_t) i] * v[(size_t) i];
                b += previous[(size_t) i] * previous[(size_t) i];
            }
            changeSum += 1.0 - (a > 0.0f && b > 0.0f ? dot / std::sqrt (a * b) : 1.0f);
            changeWeight += 1.0;
        }
        previous = v;
        havePrevious = true;
    }
    f.change = changeWeight > 0.0 ? (float) (changeSum / changeWeight) : 0.0f;
    return f;
}

namespace
{
struct ChordShape { const char* suffix; int count; int iv[5]; };
constexpr ChordShape chordShapes[] = {
    { "", 3, { 0, 4, 7 } }, { "m", 3, { 0, 3, 7 } }, { "5", 2, { 0, 7 } }, { "7", 4, { 0, 4, 7, 10 } }, { "maj7", 4, { 0, 4, 7, 11 } },
    { "m7", 4, { 0, 3, 7, 10 } }, { "sus2", 3, { 0, 2, 7 } }, { "sus4", 3, { 0, 5, 7 } }, { "dim", 3, { 0, 3, 6 } },
    { "m9", 5, { 0, 3, 7, 10, 2 } }, { "add9", 4, { 0, 4, 7, 2 } } };
constexpr int majorScale[7] = { 0, 2, 4, 5, 7, 9, 11 };

float triad (const std::array<float, 12>& v, int root, bool minor)
{
    return v[(size_t) root] + v[(size_t) ((root + (minor ? 3 : 4)) % 12)] + v[(size_t) ((root + 7) % 12)];
}
}

juce::String chordName (int root, int kind, const char* const* noteNames)
{
    if (root < 0 || kind < 0 || kind >= (int) std::size (chordShapes))
        return {};
    return juce::String::fromUTF8 (noteNames[root]) + chordShapes[kind].suffix;
}

// The thresholds come from research/tonalidad_2026-12-01 (scripts/decidir.py, the same rules): measured against 1805
// reference notes (Iowa, VSCO 2, Karoryfer), 168 chords and 24 progressions made of real piano notes, and the 3451
// files of the library whose name says their key.
namespace
{
Result decideCore (const Features& f, int heardKey, bool heardMinor);
}

const char* chordQuality (int kind)
{
    static const char* q[] = { "mayor", "menor", "quinta (sin tercera)", "séptima de dominante", "mayor séptima", "menor séptima",
                               "suspendido 2.ª", "suspendido 4.ª", "disminuido", "menor novena", "mayor con novena" };
    return kind >= 0 && kind < (int) std::size (q) ? q[kind] : "";
}

Result decide (const Features& f, int heardKey, bool heardMinor)
{
    auto r = decideCore (f, heardKey, heardMinor);
    if (r.what == What::Note || r.what == What::Chord || r.what == What::Key || r.what == What::Ambiguous)
    {
        float bassSum = 0.0f;
        for (int i = 0; i < 12; ++i)
        {
            if (f.pcs[(size_t) i] >= 0.08f)
                r.notesMask |= 1 << i;
            bassSum += f.bass[(size_t) i];
            if (f.bass[(size_t) i] > 0.0f && (r.bassPc < 0 || f.bass[(size_t) i] > f.bass[(size_t) r.bassPc]))
                r.bassPc = i;
        }
        if (bassSum <= 0.0f)
            r.bassPc = -1;
    }
    return r;
}

namespace
{
Result decideCore (const Features& f, int heardKey, bool heardMinor)
{
    Result r;
    const auto& p = f.pcs;
    float sum = 0.0f;
    int npcs = 0, top = -1;
    for (int i = 0; i < 12; ++i)
    {
        sum += p[(size_t) i];
        npcs += p[(size_t) i] >= 0.04f ? 1 : 0;
        if (top < 0 || p[(size_t) i] > p[(size_t) top])
            top = i;
    }
    if (sum <= 0.0f)
        top = -1;
    if (f.soundSeconds < 0.08f || (sum <= 0.0f && f.yinSure <= 0.0f))
    {
        r.what = What::Unknown;
        r.why = f.soundSeconds < 0.08f ? "casi no suena" : "sin notas";
        return r;
    }
    const int yinPc = f.yinMidi > 0.0f ? ((int) std::lround (f.yinMidi) % 12 + 12) % 12 : -1;

    // Not tonal: no steady pitch, and mostly hits, or notes everywhere (noise).
    if (f.yinSure < 0.6f && (f.percussiveShare >= 0.5f || sum <= 0.0f || (f.meanPolyphony >= 4.8f && f.pitchedShare < 0.78f)))
    {
        r.what = What::NotTonal;
        r.why = f.percussiveShare >= 0.5f ? "golpes" : "ruido o sin altura clara";
        return r;
    }

    // One note: a steady period, the same pitch class leading the notes found, nearly all their weight in it and its
    // fifth (what its partials leave), and the notes not moving.
    {
        float rest = 1.0f;
        if (yinPc >= 0)
        {
            rest = 0.0f;
            for (int i = 0; i < 12; ++i)
                if (i != yinPc && i != (yinPc + 7) % 12)
                    rest = std::max (rest, p[(size_t) i]);
        }
        if (f.yinSure >= 0.7f && f.change <= 0.2f
            && (top < 0 || (yinPc == top && p[(size_t) yinPc] + p[(size_t) ((yinPc + 7) % 12)] >= 0.6f && rest <= 0.08f)))
        {
            r.what = What::Note;
            r.level = f.yinSure >= 0.85f ? Level::High : Level::Medium;
            r.noteMidi = f.yinMidi;
            r.score = f.yinSure;
            return r;
        }
    }

    // A chord: several notes at once that stay.
    if (f.chordFrames >= 0.45f && f.change <= 0.12f && npcs >= 3 && npcs <= 6 && f.meanPolyphony <= 4.5f)
    {
        float best = -1.0e9f, bestInside = 0.0f, bestLow = 0.0f;
        for (int root = 0; root < 12; ++root)
            for (int k = 0; k < (int) std::size (chordShapes); ++k)
            {
                const auto& c = chordShapes[k];
                float inside = 0.0f, low = 1.0f;
                for (int i = 0; i < c.count; ++i)
                {
                    const float v = p[(size_t) ((root + c.iv[i]) % 12)];
                    inside += v;
                    low = std::min (low, v);
                }
                // the lowest note decides between chords of the same notes (Csus4 or Fsus2, C6 or Am7): measured on the
                // known piano chords, the chord named right in 95 % of the ones found (90 % without), inversions included
                const float score = inside - 0.5f * (1.0f - inside) + 0.3f * low - 0.02f * (float) c.count + 0.1f * f.bass[(size_t) root];
                if (score > best)
                {
                    best = score;
                    r.chordRoot = root;
                    r.chordKind = k;
                    bestInside = inside;
                    bestLow = low;
                }
            }
        r.what = What::Chord;
        r.predominant = top >= 0 && p[(size_t) top] >= 0.4f ? top : -1;
        r.level = bestInside >= 0.85f && bestLow >= 0.08f ? Level::High : bestInside >= 0.7f ? Level::Medium : Level::Low;
        r.score = bestInside;
        return r;
    }

    // A key: material that goes through enough notes of one key signature.
    r.predominant = top >= 0 && p[(size_t) top] >= 0.4f ? top : -1;
    if (npcs >= 4)
    {
        std::array<float, 12> w {};
        int first = 0, second = -1;
        for (int s = 0; s < 12; ++s)
        {
            for (const int d : majorScale)
                w[(size_t) s] += p[(size_t) ((s + d) % 12)];
            if (w[(size_t) s] > w[(size_t) first])
                first = s;
        }
        for (int s = 0; s < 12; ++s)
            if (s != first && (second < 0 || w[(size_t) s] > w[(size_t) second]))
                second = s;
        const float inside = w[(size_t) first], margin = w[(size_t) first] - w[(size_t) second];
        if (inside >= 0.85f && margin >= 0.03f)
        {
            // major, or its relative minor (the same notes): the profiles, and the chord the material starts on
            const int maj = first, mnr = (first + 9) % 12;
            const auto fits = keyFits (p);
            const auto start = f.segments > 0 ? f.segmentPcs[0] : p;
            const float majorEvidence = (fits[(size_t) maj] - fits[(size_t) (12 + mnr)]) + (triad (start, maj, false) - triad (start, mnr, true));
            const bool minor = majorEvidence < 0.10f;
            const float modeSure = std::abs (majorEvidence - 0.10f);
            const bool strong = margin >= 0.06f && npcs >= 5;
            // the browser's earlier analysis (KeyDetect, the raw chroma) as a second opinion on the notes
            const bool agree = heardKey >= 0 && (heardMinor ? (heardKey + 3) % 12 : heardKey) == first;
            r.what = What::Key;
            r.keyRoot = minor ? mnr : maj;
            r.keyMinor = minor;
            r.keyRoot2 = minor ? maj : mnr;         // the relative: the same notes
            r.keyMinor2 = ! minor;
            r.keyFit = inside;
            r.keyMargin = margin;
            r.score = modeSure;
            r.level = strong && agree && modeSure >= 0.3f ? Level::High : strong || agree ? Level::Medium : Level::Low;
            return r;
        }
        r.what = What::Ambiguous;
        r.why = "encaja en varias tonalidades";
        r.keyRoot = top;
        return r;
    }
    r.what = What::Ambiguous;
    r.why = "pocas notas";
    r.keyRoot = top;
    return r;
}
}
}
