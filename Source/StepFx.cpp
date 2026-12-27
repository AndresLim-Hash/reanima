#include "StepFx.h"
#include <algorithm>
#include <cmath>

namespace StepFx
{
namespace
{
constexpr float pi = 3.14159265358979f;
constexpr int chunk = 64;
constexpr double delaySeconds = 2.0, pitchWindow = 0.05, combSeconds = 0.05, modSeconds = 0.03, tapeSeconds = 4.5;
constexpr double freezeSeconds = 0.09;      // Congelar: the window looped
// Repetidor: the slice (1/8 to 1/128); Eco tiempo: the echo (1/32 to 1/2); in beats
constexpr double sliceBeats[] = { 0.5, 0.25, 0.125, 0.0625, 0.03125 };
const char* const sliceNames[] = { "1/8", "1/16", "1/32", "1/64", "1/128" };
constexpr double echoBeats[] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0 };
const char* const echoNames[] = { "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/4.", "1/2" };
int sliceIndex (float e) noexcept { return juce::jlimit (0, 4, (int) (e * 5.0f)); }
int echoIndex (float e) noexcept { return juce::jlimit (0, 8, (int) (e * 9.0f)); }
// Vocal: a, e, i, o, u (the first three formants, Hz)
constexpr float vowels[5][3] = { { 800, 1150, 2900 }, { 400, 1700, 2600 }, { 300, 2200, 3000 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
}

const char* targetName (int target) noexcept
{
    static const char* names[] = { "—", "Paso bajo", "Paso alto", "Volumen", "Panorama", "Distorsión", "Delay", "Reverb", "Tono",
                                   "Paso banda", "Muesca", "Pico", "Peine", "Anillo", "Bitcrusher", "Downsampler", "Chorus",
                                   "Flanger", "Excitador", "Repetidor", "Reverse", "Frenado", "Phaser", "Vocal", "Anchura",
                                   "Congelar", "Eco tiempo", "Eco realim.", "Media vel." };
    static_assert (sizeof (names) / sizeof (names[0]) == numTargets, "a name for each effect");
    return names[juce::jlimit (0, numTargets - 1, target)];
}

const std::vector<int>& menuOrder()
{
    static const std::vector<int> order {
        Off,
        -1, LowPass, HighPass, BandPass, Notch, Peak, Comb, Formant,
        -2, Volume, Pan, Width,
        -3, Drive, Exciter, Bitcrush, Downsample, Ring,
        -4, Chorus, Flanger, Phaser, Pitch,
        -5, Repeat, Reverse, TapeStop, Freeze, HalfSpeed,
        -6, DelaySend, EchoTime, EchoFeedback, ReverbSend };
    return order;
}

const char* groupName (int group) noexcept
{
    static const char* names[] = { "Filtros", "Nivel y espacio", "Color", "Modulación", "Tiempo", "Envíos" };
    return names[juce::jlimit (1, 6, group) - 1];
}

bool fromMiddle (int target) noexcept { return target == Pan || target == Pitch || target == Width; }

const char* xyDestName (int dest) noexcept
{
    static const char* names[] = { "—", "Profundidad 1", "Profundidad 2", "Profundidad 3", "Deslizar 1", "Deslizar 2", "Deslizar 3",
                                   "Swing 1", "Swing 2", "Swing 3", "Mezcla" };
    static_assert (sizeof (names) / sizeof (names[0]) == numXyDests, "a name for each destination");
    return names[juce::jlimit (0, numXyDests - 1, dest)];
}

float neutralValue (int target) noexcept
{
    switch (target)
    {
        case LowPass: case Volume: case BandPass: case Notch: case Peak: return 1.0f;
        case Pan: case Pitch: case Width: return 0.5f;
        default:                   return 0.0f;
    }
}

namespace
{
// A step's value moved from neutral by Profundidad: what each effect is given.
float effective (int target, float v, float depth) noexcept
{
    const float n = neutralValue (target);
    return n + (v - n) * depth;
}

float cutoffOf (float e) noexcept { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, e)); }
// Peine: 40 Hz to 4 kHz; Anillo: 30 Hz to 3 kHz; Downsampler: the rate divided by up to 60
float combHzOf (float e) noexcept { return 40.0f * std::pow (100.0f, juce::jlimit (0.0f, 1.0f, e)); }
float ringHzOf (float e) noexcept { return 30.0f * std::pow (100.0f, juce::jlimit (0.0f, 1.0f, e)); }
float bitsOf (float e) noexcept { return 16.0f - 14.0f * juce::jlimit (0.0f, 1.0f, e); }
float downOf (float e) noexcept { return std::pow (60.0f, juce::jlimit (0.0f, 1.0f, e)); }
float phaserHzOf (float e) noexcept { return 150.0f * std::pow (40.0f, juce::jlimit (0.0f, 1.0f, e)); }
float vowelOf (float e) noexcept { return juce::jlimit (0.0f, 1.0f, (e - 0.1f) / 0.9f) * 4.0f; }
// Anchura: 0 mono, the middle as it is, the top the sides 2.5 times
float widthOf (float e) noexcept { e = juce::jlimit (0.0f, 1.0f, e); return e <= 0.5f ? e * 2.0f : 1.0f + (e - 0.5f) * 3.0f; }
juce::String hzText (float hz) { return hz >= 1000.0f ? juce::String (hz / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz"; }
int semitonesOf (float e) noexcept { return juce::roundToInt ((juce::jlimit (0.0f, 1.0f, e) * 2.0f - 1.0f) * 12.0f); }
}

juce::String valueText (int target, float value, float depth)
{
    const float e = effective (target, value, depth);
    switch (target)
    {
        case LowPass: case HighPass: case BandPass: case Notch: case Peak:
            return hzText (cutoffOf (e));
        case Comb:       return e <= 0.0f ? juce::String ("0 %") : hzText (combHzOf (e));
        case Ring:       return e <= 0.0f ? juce::String ("0 %") : hzText (ringHzOf (e));
        case Bitcrush:   return e <= 0.0f ? juce::String ("0 %") : juce::String (bitsOf (e), 1) + " bits";
        case Downsample: return e <= 0.0f ? juce::String ("0 %") : hzText (44100.0f / downOf (e));
        case Volume:     return e <= 0.001f ? juce::String ("-inf dB") : juce::String (juce::Decibels::gainToDecibels (e), 1) + " dB";
        case Pan:        { const int p = juce::roundToInt ((e * 2.0f - 1.0f) * 100.0f); return p == 0 ? juce::String ("C") : (p < 0 ? "L" + juce::String (-p) : "R" + juce::String (p)); }
        case Pitch:      { const int s = semitonesOf (e); return (s > 0 ? "+" : "") + juce::String (s) + " st"; }
        case Drive: case DelaySend: case ReverbSend: case Chorus: case Flanger: case Exciter:
        case Reverse: case TapeStop: case Freeze: case HalfSpeed: case EchoFeedback:
            return juce::String (juce::roundToInt (e * 100.0f)) + " %";
        case Repeat:     return e <= 0.0f ? juce::String ("0 %") : juce::String (sliceNames[sliceIndex (e)]);
        case EchoTime:   return e <= 0.0f ? juce::String ("0 %") : juce::String (echoNames[echoIndex (e)]);
        case Phaser:     return e <= 0.0f ? juce::String ("0 %") : hzText (phaserHzOf (e));
        case Formant:    { if (e <= 0.0f) return "0 %"; const char* v[] = { "a", "e", "i", "o", "u" }; const float p = vowelOf (e);
                           const int i = juce::roundToInt (p); return juce::String (v[juce::jlimit (0, 4, i)]); }
        case Width:      { const float w = widthOf (e); return w <= 0.0f ? juce::String ("mono") : juce::String (juce::roundToInt (w * 100.0f)) + " %"; }
        default:         return {};
    }
}

const char* rateName (int rate) noexcept
{
    static const char* names[] = { "1/1", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    return names[juce::jlimit (0, numRates - 1, rate)];
}

double rateBeats (int rate) noexcept
{
    static const double beats[] = { 4.0, 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return beats[juce::jlimit (0, numRates - 1, rate)];
}

//==============================================================================
void Pattern::clear() noexcept
{
    const int targets[numLanes] = { LowPass, Volume, Off };
    for (int k = 0; k < numLanes; ++k)
    {
        lane[(size_t) k] = Lane();
        lane[(size_t) k].target = targets[k];
        neutralise (k);
    }
}

void Pattern::neutralise (int k) noexcept
{
    auto& l = lane[(size_t) juce::jlimit (0, numLanes - 1, k)];
    l.value.fill (neutralValue (l.target));
}

bool Lane::shaped() const noexcept
{
    if (swing != 0.0f || attack != 0.0f || hold != 1.0f || release != 0.0f)
        return true;
    for (int i = 0; i < maxSteps; ++i)
        if (gate[(size_t) i] != 1.0f || tie[(size_t) i] != 0)
            return true;
    return false;
}

bool Pattern::operator== (const Pattern& o) const noexcept
{
    for (int k = 0; k < numLanes; ++k)
    {
        const auto& a = lane[(size_t) k];
        const auto& b = o.lane[(size_t) k];
        if (a.target != b.target || a.length != b.length || a.rate != b.rate || a.depth != b.depth || a.glide != b.glide || a.value != b.value
            || a.swing != b.swing || a.attack != b.attack || a.hold != b.hold || a.release != b.release || a.gate != b.gate || a.tie != b.tie)
            return false;
    }
    return xy == o.xy;
}

// "target,length,rate,depth,glide:v0 v1 ... v63|...": three lanes, the values with 3 decimals. A lane whose modulator
// was touched (07-12-2026) adds ",swing,attack,hold,release" to its head and ";g0 ... g63;0101..." (Duración, Ligado)
// to its values; an XY pad with destinations adds "|xy:a,b,c,d". Untouched, the text is as it always was.
juce::String Pattern::toString() const
{
    juce::StringArray parts;
    for (const auto& l : lane)
    {
        juce::String s;
        const bool shaped = l.shaped();
        s << l.target << "," << l.length << "," << l.rate << "," << juce::String (l.depth, 3) << "," << juce::String (l.glide, 3);
        if (shaped)
            s << "," << juce::String (l.swing, 3) << "," << juce::String (l.attack, 3) << "," << juce::String (l.hold, 3) << "," << juce::String (l.release, 3);
        s << ":";
        for (int i = 0; i < maxSteps; ++i)
            s << (i > 0 ? " " : "") << juce::String (l.value[(size_t) i], 3);
        if (shaped)
        {
            s << ";";
            for (int i = 0; i < maxSteps; ++i)
                s << (i > 0 ? " " : "") << juce::String (l.gate[(size_t) i], 3);
            s << ";";
            for (int i = 0; i < maxSteps; ++i)
                s << (l.tie[(size_t) i] != 0 ? "1" : "0");
        }
        parts.add (s);
    }
    if (xy != std::array<int, 4> {})
        parts.add ("xy:" + juce::String (xy[0]) + "," + juce::String (xy[1]) + "," + juce::String (xy[2]) + "," + juce::String (xy[3]));
    return parts.joinIntoString ("|");
}

Pattern Pattern::fromString (const juce::String& text)
{
    Pattern p;
    const auto parts = juce::StringArray::fromTokens (text, "|", "");
    if (parts.size() != numLanes && ! (parts.size() == numLanes + 1 && parts[numLanes].startsWith ("xy:")))
        return p;
    Pattern out;
    for (int k = 0; k < numLanes; ++k)
    {
        const auto head = juce::StringArray::fromTokens (parts[k].upToFirstOccurrenceOf (":", false, false), ",", "");
        const auto sections = juce::StringArray::fromTokens (parts[k].fromFirstOccurrenceOf (":", false, false), ";", "");
        const auto values = juce::StringArray::fromTokens (sections[0], " ", "");
        if ((head.size() != 5 && head.size() != 9) || values.size() != maxSteps || (sections.size() != 1 && sections.size() != 3))
            return p;
        auto& l = out.lane[(size_t) k];
        l.target = juce::jlimit (0, numTargets - 1, head[0].getIntValue());
        l.length = juce::jlimit (1, maxSteps, head[1].getIntValue());
        l.rate = juce::jlimit (0, numRates - 1, head[2].getIntValue());
        l.depth = juce::jlimit (0.0f, 1.0f, head[3].getFloatValue());
        l.glide = juce::jlimit (0.0f, 1.0f, head[4].getFloatValue());
        if (head.size() == 9)
        {
            l.swing = juce::jlimit (0.0f, 1.0f, head[5].getFloatValue());
            l.attack = juce::jlimit (0.0f, 1.0f, head[6].getFloatValue());
            l.hold = juce::jlimit (0.0f, 1.0f, head[7].getFloatValue());
            l.release = juce::jlimit (0.0f, 1.0f, head[8].getFloatValue());
        }
        for (int i = 0; i < maxSteps; ++i)
            l.value[(size_t) i] = juce::jlimit (0.0f, 1.0f, values[i].getFloatValue());
        if (sections.size() == 3)
        {
            const auto gates = juce::StringArray::fromTokens (sections[1], " ", "");
            const auto ties = sections[2].trim();
            if (gates.size() != maxSteps || ties.length() != maxSteps)
                return p;
            for (int i = 0; i < maxSteps; ++i)
            {
                l.gate[(size_t) i] = juce::jlimit (0.05f, 1.0f, gates[i].getFloatValue());
                l.tie[(size_t) i] = ties[i] == '1' ? 1 : 0;
            }
        }
    }
    if (parts.size() == numLanes + 1)
    {
        const auto d = juce::StringArray::fromTokens (parts[numLanes].fromFirstOccurrenceOf ("xy:", false, false), ",", "");
        if (d.size() != 4)
            return p;
        for (int j = 0; j < 4; ++j)
            out.xy[(size_t) j] = juce::jlimit (0, numXyDests - 1, d[j].getIntValue());
    }
    return out;
}

void generate (Pattern& p, int k, juce::Random& rng)
{
    auto& l = p.lane[(size_t) juce::jlimit (0, numLanes - 1, k)];
    for (int i = 0; i < maxSteps; ++i)
    {
        float v = rng.nextFloat();
        switch (l.target)
        {
            case Volume:     v = rng.nextFloat() < 0.65f ? 1.0f : (rng.nextFloat() < 0.5f ? 0.0f : 0.4f); break;   // a gate
            case LowPass:    v = 0.35f + 0.65f * v; break;
            case BandPass: case Peak: v = 0.25f + 0.65f * v; break;
            case Notch:      v = 0.3f + 0.6f * v; break;
            case Comb:       { const float notes[] = { 0.0f, 0.0f, 0.30f, 0.38f, 0.45f, 0.53f, 0.60f }; v = notes[rng.nextInt (7)]; } break;
            case Ring:       v = rng.nextFloat() < 0.45f ? 0.25f + 0.6f * v : 0.0f; break;
            case Bitcrush: case Downsample: v = rng.nextFloat() < 0.4f ? 0.45f + 0.5f * v : 0.0f; break;
            case Chorus: case Flanger: case Exciter: v = rng.nextFloat() < 0.5f ? 0.4f + 0.6f * v : 0.0f; break;
            case HighPass:   v = 0.6f * v * v; break;
            case Pitch:      { const int st[] = { 0, 0, 0, 7, 12, -12, 5, -5 }; v = 0.5f + st[rng.nextInt (8)] / 24.0f; } break;
            case DelaySend: case ReverbSend: case Drive: v = rng.nextFloat() < 0.4f ? v : 0.0f; break;
            case Repeat:     v = rng.nextFloat() < 0.3f ? 0.15f + 0.8f * v : 0.0f; break;      // a stutter now and then
            case Reverse: case Freeze: case HalfSpeed: v = rng.nextFloat() < 0.25f ? 1.0f : 0.0f; break;
            case TapeStop:   v = rng.nextFloat() < 0.15f ? 1.0f : 0.0f; break;
            case Phaser:     v = 0.2f + 0.8f * v; break;
            case Formant:    v = 0.15f + 0.85f * v; break;
            case Width:      v = 0.2f + 0.8f * v; break;
            case EchoTime:   v = rng.nextFloat() < 0.35f ? ((float) rng.nextInt (9) + 0.5f) / 9.0f : 0.0f; break;
            case EchoFeedback: v = rng.nextFloat() < 0.3f ? 0.4f + 0.6f * v : 0.0f; break;
            default: break;
        }
        l.value[(size_t) i] = v;
    }
}

//==============================================================================
void invert (Pattern& p, int k) noexcept
{
    auto& l = p.lane[(size_t) juce::jlimit (0, numLanes - 1, k)];
    float lo = 1.0f, hi = 0.0f;
    for (int i = 0; i < l.length; ++i)
    {
        lo = std::min (lo, l.value[(size_t) i]);
        hi = std::max (hi, l.value[(size_t) i]);
    }
    for (int i = 0; i < l.length; ++i)
        l.value[(size_t) i] = juce::jlimit (0.0f, 1.0f, lo + hi - l.value[(size_t) i]);
}

void reverse (Pattern& p, int k) noexcept
{
    auto& l = p.lane[(size_t) juce::jlimit (0, numLanes - 1, k)];
    const int n = l.length;
    std::reverse (l.value.begin(), l.value.begin() + n);
    std::reverse (l.gate.begin(), l.gate.begin() + n);
    // a tie joins a step to the next: back to front, it joins the one before (the one at the end stays, round the loop)
    if (n > 1)
        std::reverse (l.tie.begin(), l.tie.begin() + n - 1);
}

void shift (Pattern& p, int k, int by) noexcept
{
    auto& l = p.lane[(size_t) juce::jlimit (0, numLanes - 1, k)];
    const int n = l.length;
    if (n < 2)
        return;
    const int r = ((by % n) + n) % n;
    std::rotate (l.value.begin(), l.value.begin() + (n - r) % n, l.value.begin() + n);
    std::rotate (l.gate.begin(), l.gate.begin() + (n - r) % n, l.gate.begin() + n);
    std::rotate (l.tie.begin(), l.tie.begin() + (n - r) % n, l.tie.begin() + n);
}

void duplicate (Pattern& p, int k) noexcept
{
    auto& l = p.lane[(size_t) juce::jlimit (0, numLanes - 1, k)];
    const int n = l.length;
    if (n * 2 > maxSteps)
        return;
    for (int i = 0; i < n; ++i)
    {
        l.value[(size_t) (n + i)] = l.value[(size_t) i];
        l.gate[(size_t) (n + i)] = l.gate[(size_t) i];
        l.tie[(size_t) (n + i)] = l.tie[(size_t) i];
    }
    l.length = n * 2;
}

//==============================================================================
void SharedPattern::write (const Pattern& p) noexcept
{
    version.fetch_add (1, std::memory_order_acq_rel);       // odd: being written
    std::atomic_thread_fence (std::memory_order_release);   // (as StepSeq's: FX-26)
    data = p;
    version.fetch_add (1, std::memory_order_release);
}

bool SharedPattern::read (Pattern& out) const noexcept
{
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        const unsigned before = version.load (std::memory_order_acquire);
        if (before & 1u)
            continue;
        Pattern copy = data;
        std::atomic_thread_fence (std::memory_order_acquire);
        if (version.load (std::memory_order_relaxed) == before)
        {
            out = copy;
            return true;
        }
    }
    return false;
}

//==============================================================================
void Processor::Svf::set (float hz, float q, float sr) noexcept
{
    g = std::tan (pi * juce::jlimit (10.0f, 0.45f * sr, hz) / sr);
    k = 1.0f / q;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void Processor::Svf::process (float& l, float& r, int mode) noexcept
{
    float* io[] = { &l, &r };
    for (int c = 0; c < 2; ++c)
    {
        const float x = *io[c];
        const float v3 = x - ic2[c];
        const float v1 = a1 * ic1[c] + a2 * v3;
        const float v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
        ic1[c] = 2.0f * v1 - ic1[c];
        ic2[c] = 2.0f * v2 - ic2[c];
        switch (mode)
        {
            case Low:   *io[c] = v2; break;
            case High:  *io[c] = x - k * v1 - v2; break;
            case Band:  *io[c] = k * v1; break;                 // 0 dB at the centre
            case Notch: *io[c] = x - k * v1; break;
            default:    *io[c] = x + 1.82f * k * v1; break;     // Pico: +9 dB at the centre
        }
    }
}

void Processor::Oversampled::prepare (double sampleRate)
{
    four = sampleRate < 60000.0;
    const auto outer = HalfBand::design (10, 0.0417), inner = HalfBand::design (6, 0.1);
    upOuter.setCoefs (outer);
    downOuter.setCoefs (outer);
    upInner.setCoefs (inner);
    downInner.setCoefs (inner);
    reset();
}

void Processor::Oversampled::reset() noexcept
{
    upOuter.reset();
    downOuter.reset();
    upInner.reset();
    downInner.reset();
    in = 0.0f;
}

// shape (l, r): one sample of both sides at the higher rate, in place.
template <class Shape>
void Processor::Oversampled::process (float& l, float& r, Shape&& shape) noexcept
{
    alignas (16) float u[4];            // left's two samples, then right's
    upOuter.process (l, r, u);
    if (! four)
    {
        shape (u[0], u[2]);
        shape (u[1], u[3]);
    }
    else
        for (int j = 0; j < 2; ++j)
        {
            alignas (16) float w[4];
            upInner.process (u[j], u[j + 2], w);
            shape (w[0], w[2]);
            shape (w[1], w[3]);
            downInner.process (w[0], w[1], w[2], w[3], u[j], u[j + 2]);
        }
    downOuter.process (u[0], u[1], u[2], u[3], l, r);
}

void Processor::prepare (double sampleRate)
{
    rate = sampleRate;
    for (auto& s : lanes)
    {
        s.over.prepare (sampleRate);
        for (auto& d : s.delay)
            d.assign ((size_t) (delaySeconds * sampleRate) + 4, 0.0f);
        for (auto& d : s.pitch)
            d.assign ((size_t) (pitchWindow * sampleRate * 2.0) + 8, 0.0f);
        for (auto& d : s.comb)
            d.assign ((size_t) (combSeconds * sampleRate) + 4, 0.0f);
        for (auto& d : s.mod)
            d.assign ((size_t) (modSeconds * sampleRate) + 4, 0.0f);
        for (auto& d : s.tape)
            d.assign ((size_t) (tapeSeconds * sampleRate) + 8, 0.0f);
        s.reverb.setSampleRate (sampleRate);
        juce::Reverb::Parameters rp;
        rp.roomSize = 0.82f;
        rp.damping = 0.45f;
        rp.wetLevel = 1.0f;
        rp.dryLevel = 0.0f;
        rp.width = 1.0f;
        s.reverb.setParameters (rp);
    }
    reset();
}

// A lane as new, on the audio thread: the long memories are not cleared (tens of megabytes at a high rate: the block in which
// STEP FX was switched off did not fit in its time, FX-03, 27-12-2026), but nothing written before this is read again.
void Processor::clearLane (LaneState& s) noexcept
{
    s.smooth = -1.0f;
    s.depthNow = -1.0f;
    s.svf.reset();
    s.lastCut = s.lastQ = -1.0f;
    for (auto* lines : { &s.comb, &s.mod, &s.pitch })
        for (auto& d : *lines)
            std::fill (d.begin(), d.end(), 0.0f);
    s.combWrite = s.modWrite = 0;
    s.ringPhase = s.modPhase = 0.0;
    s.holdPhase = 1.0;
    s.held[0] = s.held[1] = s.exLp[0] = s.exLp[1] = 0.0f;
    s.over.reset();
    s.lastStep = -1;
    s.lastBeat = -1.0e9;
    s.tiedIn = false;
    s.written = s.origin = 0;
    s.readPos = s.oldPos = s.segment = 0.0;
    s.speed = s.oldSpeed = 1.0;
    s.fadeLeft = s.slices = 0;
    s.wetNow = 0.0f;
    for (auto& c : s.apZ)
        std::fill (std::begin (c), std::end (c), 0.0f);
    s.apFb[0] = s.apFb[1] = 0.0f;
    for (auto& f : s.formant)
        f.reset();
    s.lastVowel = -1.0f;
    s.echoDelay = s.echoOld = -1.0;
    s.echoFade = 0;
    s.delayWrite = s.delayFilled = s.pitchWrite = 0;
    s.delayLp[0] = s.delayLp[1] = 0.0f;
    if (std::exchange (s.reverbRan, false))
        s.reverb.reset();
    s.pitchPhase = 0.0;
    s.pitchSemis = 0.0f;
}

void Processor::reset() noexcept
{
    for (auto& s : lanes)
    {
        clearLane (s);
        s.running = -1;
        s.in = 1.0f;
        s.shown = -1;
    }
    for (auto& s : shownStep)
        s.store (-1, std::memory_order_relaxed);
    freeBeat = noteBeat = 0.0;
    anchorBeat = anchorBps = 0.0;
    anchorSample = processed;
    xyMix = 1.0f;
    wasOn = false;
    restartCount = 0;
}

void Processor::noteStarted (int at) noexcept
{
    if (restartCount < (int) restarts.size())
        restarts[(size_t) restartCount++] = at;
}

namespace
{
// The envelope of a step (Ataque, Mantener, Caída, inside its Duración), at frac (0 to 1) of the step. A step tied from
// the one before does not rise again; one tied to the next does not fall.
float stepEnvelope (const Lane& l, int step, float frac, bool tiedIn) noexcept
{
    const float g = l.gate[(size_t) step];
    const bool tiedOut = l.tie[(size_t) step] != 0;
    const float a = tiedIn ? 0.0f : l.attack * g;
    if (frac < a)
        return frac / a;
    if (tiedOut)
        return 1.0f;
    if (frac >= g)
        return 0.0f;
    const float t = frac - a, h = l.hold * g;
    if (t < h)
        return 1.0f;
    const float r = l.release * g;
    return r > 0.0f ? std::max (0.0f, 1.0f - (t - h) / r) : 0.0f;
}
}

void Processor::process (float* L, float* R, int n, bool on, int start, const Clock& clock, const Pattern& pattern, float x, float y) noexcept
{
    if (! on && mix <= 0.0f)
    {
        if (wasOn)
        {
            reset();        // the next time it is turned on, from clean (its tails are cut: STEP FX was switched off)
            wasOn = false;
        }
        restartCount = 0;
        return;
    }
    wasOn = true;
    // the XY pad: each axis drives its two destinations (each lane's Profundidad, Deslizar, Swing, or the mix)
    std::array<float, numLanes> depthOf {}, glideOf {}, swingOf {};
    for (int k = 0; k < numLanes; ++k)
    {
        depthOf[(size_t) k] = pattern.lane[(size_t) k].depth;
        glideOf[(size_t) k] = pattern.lane[(size_t) k].glide;
        swingOf[(size_t) k] = pattern.lane[(size_t) k].swing;
    }
    float mixWanted = 1.0f;
    for (int j = 0; j < 4; ++j)
    {
        const int d = pattern.xy[(size_t) j];
        const float v = juce::jlimit (0.0f, 1.0f, j < 2 ? x : y);
        if (d >= XyDepth1 && d <= XyDepth3)      depthOf[(size_t) (d - XyDepth1)] = v;
        else if (d >= XyGlide1 && d <= XyGlide3) glideOf[(size_t) (d - XyGlide1)] = v;
        else if (d >= XySwing1 && d <= XySwing3) swingOf[(size_t) (d - XySwing1)] = v;
        else if (d == XyMix)                     mixWanted = std::min (mixWanted, v);
    }
    const float mixCoef = 1.0f - std::exp (-1.0f / (0.01f * (float) rate));
    // switched on or off, or the XY pad's mix below the top: the effects crossfade with the dry signal (on, settled
    // and at the top, the output as it always was)
    const bool fading = ! on || mix < 1.0f || mixWanted < 1.0f || xyMix < 1.0f;
    const float fadeStep = (float) (1.0 / (fadeSeconds * rate)) * (on ? 1.0f : -1.0f);
    const double bpm = clock.bpm > 1.0 ? clock.bpm : 120.0;
    currentBpm = bpm;
    const double beatsPerSample = bpm / 60.0 / rate;
    const bool transport = start == Transport && clock.playing && clock.ppq >= 0.0;
    if (exactClock && beatsPerSample != anchorBps)
    {
        // the tempo changed: the clock goes on from where it is, at the new rate
        anchorBeat += (double) (processed - anchorSample) * anchorBps;
        anchorSample = processed;
        anchorBps = beatsPerSample;
    }

    for (int from = 0, m = 0; from < n; from += m)
    {
        m = exactClock ? std::min (chunk - (int) ((processed + from) % chunk), n - from) : std::min (chunk, n - from);
        if (fading)
        {
            std::copy (L + from, L + from + m, dryL.begin());
            std::copy (R + from, R + from + m, dryR.begin());
        }
        // the beat at the chunk's start (and the restarts of Cada nota inside it, at their sample)
        for (int k = 0; k < numLanes; ++k)
        {
            const auto& lane = pattern.lane[(size_t) k];
            auto& s = lanes[(size_t) k];
            if (lane.target != s.running && (s.running <= Off || s.in <= 0.0f))
            {
                // (at once if nothing has gone through since the reset; if not, over some milliseconds)
                s.in = s.running < 0 ? 1.0f : 0.0f;
                s.running = lane.target;
                clearLane (s);
            }
            const bool leaving = lane.target != s.running;
            if (s.running == Off)
            {
                if (s.shown != -1)
                    shownStep[(size_t) k].store (s.shown = -1, std::memory_order_relaxed);
                continue;
            }
            const double stepBeats = rateBeats (lane.rate);
            const float glide = glideOf[(size_t) k], sw = 0.5f * swingOf[(size_t) k];
            // the depth glides across the chunk from where the last one left it (the XY pad moved by hand or by the
            // matrix: no steps at the blocks' edges); unchanged, as it always was
            const float depthTo = depthOf[(size_t) k];
            const float depthFrom = s.depthNow < 0.0f ? depthTo : s.depthNow;
            if (! leaving)
                s.depthNow = depthTo;
            const float glideCoef = glide <= 0.0f ? 1.0f - std::exp (-1.0f / (0.002f * (float) rate))
                                                   : 1.0f - std::exp (-1.0f / std::max (0.002f, (float) (glide * stepBeats * 60.0 / bpm)) / (float) rate);
            const double samplesPerStep = stepBeats / beatsPerSample;
            const float neutral = neutralValue (lane.target);
            int shown = -1;
            double nb = noteBeat;
            int r = 0;
            if (leaving)            // as it was: the steps are another effect's already
            {
                std::fill_n (chunkValues.begin(), m, effective (s.running, std::max (0.0f, s.smooth), std::max (0.0f, s.depthNow)));
                std::fill_n (chunkStarts.begin(), m, (unsigned char) 0);
                std::fill_n (chunkFrac.begin(), m, s.lastFrac);
                std::fill_n (chunkSteps.begin(), m, s.lastLength);
                shown = s.shown;
            }
            for (int i = 0; i < m && ! leaving; ++i)
            {
                const int at = from + i;
                double beat;
                if (transport)
                    beat = clock.ppq + at * beatsPerSample;
                else if (start == EachNote)
                {
                    while (r < restartCount && restarts[(size_t) r] <= at)
                    {
                        if (restarts[(size_t) r] == at)
                            nb = 0.0;
                        ++r;
                    }
                    beat = nb;
                    nb += beatsPerSample;
                }
                else if (exactClock)
                    beat = anchorBeat + (double) (processed + at - anchorSample) * beatsPerSample;
                else
                    beat = freeBeat + i * beatsPerSample;
                // which step (Swing: each second step starts later, up to three quarters of the pair's first half)
                const double t = beat / stepBeats;
                long long absolute;
                double frac, length = 1.0;
                if (sw <= 0.0f)
                {
                    absolute = (long long) std::floor (t);
                    frac = t - (double) absolute;
                }
                else
                {
                    const double pair = std::floor (t * 0.5), f = t - 2.0 * pair;
                    if (f < 1.0 + sw) { absolute = (long long) pair * 2;     length = 1.0 + sw; frac = f / length; }
                    else              { absolute = (long long) pair * 2 + 1; length = 1.0 - sw; frac = (f - 1.0 - sw) / length; }
                }
                const int len = lane.length;
                const int step = juce::jlimit (0, maxSteps - 1, (int) (((absolute % len) + len) % len));
                const bool started = absolute != s.lastStep || beat < s.lastBeat;
                if (started)
                    s.tiedIn = lane.tie[(size_t) ((step + len - 1) % len)] != 0 && absolute == s.lastStep + 1;
                s.lastStep = absolute;
                s.lastBeat = beat;
                chunkStarts[(size_t) i] = started && ! s.tiedIn ? 1 : 0;
                chunkFrac[(size_t) i] = (float) frac;
                chunkSteps[(size_t) i] = (float) (length * samplesPerStep);
                // the step's value, slid to the next one's if it is tied to it, through its envelope
                float target = lane.value[(size_t) step];
                if (lane.tie[(size_t) step] != 0)
                    target += (lane.value[(size_t) ((step + 1) % len)] - target) * (float) frac;
                // (frac stays under 1: a float can round 0.99999999 up to the next step's start)
                const float env = stepEnvelope (lane, step, (float) std::min (frac, 0.999999), s.tiedIn);
                if (env < 1.0f)
                    target = neutral + (target - neutral) * env;
                if (s.smooth < 0.0f)
                    s.smooth = target;
                s.smooth += (target - s.smooth) * glideCoef;
                const float depth = depthFrom == depthTo ? depthTo : depthFrom + (depthTo - depthFrom) * (float) (i + 1) / (float) m;
                chunkValues[(size_t) i] = effective (lane.target, s.smooth, depth);
                shown = step;
            }
            if (shown != s.shown)
                shownStep[(size_t) k].store (s.shown = shown, std::memory_order_relaxed);
            s.lastFrac = chunkFrac[(size_t) m - 1];
            s.lastLength = chunkSteps[(size_t) m - 1];
            const bool whole = ! leaving && s.in >= 1.0f;
            if (! whole)
            {
                std::copy (L + from, L + from + m, rawL.begin());
                std::copy (R + from, R + from + m, rawR.begin());
            }
            processLane (s, s.running, L + from, R + from, m, chunkValues.data());
            if (! whole)
            {
                const float step = (float) (1.0 / (inSeconds * rate)) * (leaving ? -1.0f : 1.0f);
                for (int i = 0; i < m; ++i)
                {
                    s.in = juce::jlimit (0.0f, 1.0f, s.in + step);
                    const float w = s.in * s.in * (3.0f - 2.0f * s.in);
                    L[from + i] = rawL[(size_t) i] + (L[from + i] - rawL[(size_t) i]) * w;
                    R[from + i] = rawR[(size_t) i] + (R[from + i] - rawR[(size_t) i]) * w;
                }
            }
        }
        if (fading)
            for (int i = 0; i < m; ++i)
            {
                mix = juce::jlimit (0.0f, 1.0f, mix + fadeStep);
                xyMix += (mixWanted - xyMix) * mixCoef;
                if (std::abs (mixWanted - xyMix) < 1.0e-5f)
                    xyMix = mixWanted;
                const float w = mix * xyMix;
                L[from + i] = dryL[(size_t) i] + (L[from + i] - dryL[(size_t) i]) * w;
                R[from + i] = dryR[(size_t) i] + (R[from + i] - dryR[(size_t) i]) * w;
            }
        // the clocks move on (each lane read them from the same start)
        if (start == EachNote)
        {
            int r = 0;
            double nb = noteBeat;
            for (int i = 0; i < m; ++i)
            {
                while (r < restartCount && restarts[(size_t) r] <= from + i)
                {
                    if (restarts[(size_t) r] == from + i)
                        nb = 0.0;
                    ++r;
                }
                nb += beatsPerSample;
            }
            noteBeat = nb;
        }
        freeBeat += m * beatsPerSample;
    }
    processed += n;
    restartCount = 0;
}

void Processor::processLane (LaneState& s, int target, float* L, float* R, int n, const float* v) noexcept
{
    // Distorsión and Excitador: at the higher rate while the step is over 0, and the sound itself, bit for bit, at 0 (from one
    // to the other in 5 ms).
    const float overStep = (float) (1.0 / (inSeconds * rate));
    const auto through = [&s, L, R, overStep] (int i, float amount, auto&& shape)
    {
        auto& o = s.over;
        if (amount <= 0.0f && o.in <= 0.0f)
            return;
        if (o.in <= 0.0f)
        {
            o.reset();
            s.exLp[0] = s.exLp[1] = 0.0f;
        }
        float l = L[i], r = R[i];
        o.process (l, r, shape);
        o.in = juce::jlimit (0.0f, 1.0f, o.in + (amount > 0.0f ? overStep : -overStep));
        const float w = o.in * o.in * (3.0f - 2.0f * o.in);
        L[i] = w >= 1.0f ? l : L[i] + (l - L[i]) * w;
        R[i] = w >= 1.0f ? r : R[i] + (r - R[i]) * w;
    };
    switch (target)
    {
        case LowPass:
        case HighPass:
        case BandPass:
        case Notch:
        case Peak:
        {
            const bool high = target == HighPass;
            const int mode = target == LowPass ? Svf::Low : target == HighPass ? Svf::High
                           : target == BandPass ? Svf::Band : target == Notch ? Svf::Notch : Svf::Peak;
            const float q = target == BandPass ? 2.0f : target == Notch ? 1.5f : target == Peak ? 4.0f : 0.8f;
            for (int i = 0; i < n; ++i)
            {
                if ((i & 15) == 0)
                {
                    const float cut = cutoffOf (v[i]);
                    if (cut != s.lastCut || q != s.lastQ)
                    {
                        s.svf.set (cut, q, (float) rate);
                        s.lastCut = cut;
                        s.lastQ = q;
                    }
                }
                // the last tenth of the travel fades to the dry signal, so that neutral (Paso bajo fully open, Paso alto
                // fully closed) is the signal itself, bit for bit; the filter keeps running underneath, without a jump
                const float dry = juce::jlimit (0.0f, 1.0f, high ? (0.1f - v[i]) * 10.0f : (v[i] - 0.9f) * 10.0f);
                const float xl = L[i], xr = R[i];
                s.svf.process (L[i], R[i], mode);
                if (dry >= 1.0f)
                {
                    L[i] = xl;
                    R[i] = xr;
                }
                else if (dry > 0.0f)
                {
                    L[i] += dry * (xl - L[i]);
                    R[i] += dry * (xr - R[i]);
                }
            }
            break;
        }
        case Volume:
            for (int i = 0; i < n; ++i)
            {
                L[i] *= v[i];
                R[i] *= v[i];
            }
            break;
        case Pan:
            for (int i = 0; i < n; ++i)
            {
                const float p = v[i] * 2.0f - 1.0f;      // a balance: the middle leaves both sides as they are
                L[i] *= std::min (1.0f, 1.0f - p);
                R[i] *= std::min (1.0f, 1.0f + p);
            }
            break;
        case Drive:
            for (int i = 0; i < n; ++i)
            {
                const float a = juce::jlimit (0.0f, 1.0f, v[i]);
                const float k = 1.0f + 15.0f * a, comp = 1.0f / std::sqrt (k);
                through (i, a, [=] (float& l, float& r)
                {
                    l += a * (std::tanh (k * l) * comp - l);
                    r += a * (std::tanh (k * r) * comp - r);
                });
            }
            break;
        case DelaySend:
        {
            // a dotted eighth at the song's tempo (at most 2 s), ping-pong
            const int size = (int) s.delay[0].size();
            const int wanted = juce::jlimit (1, size - 1, (int) (0.75 * 60.0 / currentBpm * rate));
            const int fadeN = std::max (8, (int) (0.01 * rate));
            const float lpCoef = 1.0f - std::exp (-2.0f * pi * 5000.0f / (float) rate);
            const auto tap = [&s, size] (int c, int d) { return d <= s.delayFilled ? s.delay[c][(size_t) ((s.delayWrite - d + size) % size)] : 0.0f; };
            for (int i = 0; i < n; ++i)
            {
                // (another tempo, another length: from one to the other in 10 ms, as Eco tiempo: FX-22, 27-12-2026)
                if (s.echoDelay < 0.0)
                    s.echoDelay = wanted;
                if (wanted != (int) s.echoDelay && s.echoFade == 0)
                {
                    s.echoOld = s.echoDelay;
                    s.echoDelay = wanted;
                    s.echoFade = fadeN;
                }
                float wl = tap (0, (int) s.echoDelay), wr = tap (1, (int) s.echoDelay);
                if (s.echoFade > 0)
                {
                    const float g = (float) s.echoFade-- / (float) fadeN;
                    wl += g * (tap (0, (int) s.echoOld) - wl);
                    wr += g * (tap (1, (int) s.echoOld) - wr);
                }
                s.delayLp[0] += (wl - s.delayLp[0]) * lpCoef;
                s.delayLp[1] += (wr - s.delayLp[1]) * lpCoef;
                wl = s.delayLp[0];
                wr = s.delayLp[1];
                // ping-pong: each side feeds the other
                s.delay[0][(size_t) s.delayWrite] = L[i] * v[i] + 0.45f * wr;
                s.delay[1][(size_t) s.delayWrite] = R[i] * v[i] + 0.45f * wl;
                s.delayWrite = (s.delayWrite + 1) % size;
                s.delayFilled = std::min (size, s.delayFilled + 1);
                L[i] += 0.7f * wl;
                R[i] += 0.7f * wr;
            }
            break;
        }
        case ReverbSend:
            for (int i = 0; i < n; ++i)
            {
                sendL[(size_t) i] = L[i] * v[i];
                sendR[(size_t) i] = R[i] * v[i];
            }
            s.reverbRan = true;
            s.reverb.processStereo (sendL.data(), sendR.data(), n);
            for (int i = 0; i < n; ++i)
            {
                L[i] += 0.5f * sendL[(size_t) i];
                R[i] += 0.5f * sendR[(size_t) i];
            }
            break;
        case Pitch:
        {
            // two taps sweeping a 50 ms window, crossfaded: the classic delay-line shifter (whole semitones)
            const int size = (int) s.pitch[0].size();
            const double window = pitchWindow * rate;
            for (int i = 0; i < n; ++i)
            {
                const int semis = semitonesOf (v[i]);
                s.pitch[0][(size_t) s.pitchWrite] = L[i];
                s.pitch[1][(size_t) s.pitchWrite] = R[i];
                if (semis != 0 || s.pitchSemis != 0.0f)
                {
                    // at 0 the taps keep running out of the way: the step back to 0 goes through a crossfade too
                    const double ratio = std::exp2 (semis / 12.0);
                    s.pitchPhase += (1.0 - ratio) / window;
                    s.pitchPhase -= std::floor (s.pitchPhase);
                    float out[2] = { 0.0f, 0.0f };
                    for (int tap = 0; tap < 2; ++tap)
                    {
                        double ph = s.pitchPhase + 0.5 * tap;
                        ph -= std::floor (ph);
                        const double delay = 1.0 + ph * window;
                        const double pos = s.pitchWrite - delay + size;
                        const int i0 = (int) pos % size, i1 = (i0 + 1) % size;
                        const float frac = (float) (pos - std::floor (pos));
                        const float w = std::sin ((float) ph * pi);
                        for (int c = 0; c < 2; ++c)
                            out[c] += w * w * (s.pitch[c][(size_t) i0] + frac * (s.pitch[c][(size_t) i1] - s.pitch[c][(size_t) i0]));
                    }
                    // the fade between shifted and straight, over 20 ms, so that 0 st is the signal itself
                    const float wanted = semis != 0 ? 1.0f : 0.0f;
                    s.pitchSemis += (wanted - s.pitchSemis) * (1.0f - std::exp (-1.0f / (0.02f * (float) rate)));
                    if (s.pitchSemis < 1.0e-4f && semis == 0)
                        s.pitchSemis = 0.0f;
                    L[i] += s.pitchSemis * (out[0] - L[i]);
                    R[i] += s.pitchSemis * (out[1] - R[i]);
                }
                s.pitchWrite = (s.pitchWrite + 1) % size;
            }
            break;
        }
        case Comb:
        {
            // a feedback comb tuned by the step (Peine): its peaks at the step's note, the level kept by (1 - feedback);
            // the first tenth of the travel fades in from the dry signal, so 0 is the signal itself
            const int size = (int) s.comb[0].size();
            constexpr float fb = 0.86f;
            for (int i = 0; i < n; ++i)
            {
                const float wet = juce::jlimit (0.0f, 1.0f, v[i] * 10.0f);
                const double d = juce::jlimit (2.0, (double) size - 2.0, rate / combHzOf (v[i]));
                const double pos = s.combWrite - d + size;
                const int i0 = (int) pos % size, i1 = (i0 + 1) % size;
                const float frac = (float) (pos - std::floor (pos));
                float* io[] = { L + i, R + i };
                for (int c = 0; c < 2; ++c)
                {
                    const float x = *io[c];
                    const float back = s.comb[c][(size_t) i0] + frac * (s.comb[c][(size_t) i1] - s.comb[c][(size_t) i0]);
                    const float y = x + fb * back;
                    s.comb[c][(size_t) s.combWrite] = y;
                    if (wet > 0.0f)
                        *io[c] = x + wet * ((1.0f - fb) * y - x);
                }
                s.combWrite = (s.combWrite + 1) % size;
            }
            break;
        }
        case Ring:
            // the sound times a sine (Anillo): the step sets the sine's pitch; the first tenth fades in from dry
            for (int i = 0; i < n; ++i)
            {
                const float wet = juce::jlimit (0.0f, 1.0f, v[i] * 10.0f);
                s.ringPhase += ringHzOf (v[i]) / rate;
                s.ringPhase -= std::floor (s.ringPhase);
                if (wet <= 0.0f)
                    continue;
                const float m = std::sin (2.0f * pi * (float) s.ringPhase);
                L[i] += wet * (L[i] * m - L[i]);
                R[i] += wet * (R[i] * m - R[i]);
            }
            break;
        case Bitcrush:
            // fewer bits (16 down to 2, continuous): 0 leaves the signal as it is
            for (int i = 0; i < n; ++i)
            {
                if (v[i] <= 0.0f)
                    continue;
                const float levels = std::exp2 (bitsOf (v[i]) - 1.0f);
                const float wet = juce::jlimit (0.0f, 1.0f, v[i] * 10.0f);
                L[i] += wet * (std::round (L[i] * levels) / levels - L[i]);
                R[i] += wet * (std::round (R[i] * levels) / levels - R[i]);
            }
            break;
        case Downsample:
            // a sample held for longer (the rate divided by up to 60): 0 leaves the signal as it is
            for (int i = 0; i < n; ++i)
            {
                // (from 44.1 kHz at any rate, as the text says: FX-22, 27-12-2026)
                s.holdPhase += std::min (1.0, 44100.0 / rate / downOf (v[i]));
                if (s.holdPhase >= 1.0 || v[i] <= 0.0f)
                {
                    s.holdPhase -= std::floor (s.holdPhase);
                    s.held[0] = L[i];
                    s.held[1] = R[i];
                }
                if (v[i] <= 0.0f)
                    continue;
                const float wet = juce::jlimit (0.0f, 1.0f, v[i] * 10.0f);
                L[i] += wet * (s.held[0] - L[i]);
                R[i] += wet * (s.held[1] - R[i]);
            }
            break;
        case Chorus:
        case Flanger:
        {
            // a short delay swept by a slow sine, the two sides a quarter turn apart. Chorus: 7-17 ms at 0.6 Hz, no
            // feedback. Flanger: 0.5-4.5 ms at 0.2 Hz, feedback 0.6. The step is how much of it is mixed in (at
            // most half and half); 0 leaves the signal as it is
            const bool flanger = target == Flanger;
            const int size = (int) s.mod[0].size();
            const double lfoHz = flanger ? 0.2 : 0.6, centre = (flanger ? 0.0025 : 0.012) * rate, sweep = (flanger ? 0.002 : 0.005) * rate;
            const float fb = flanger ? 0.6f : 0.0f;
            for (int i = 0; i < n; ++i)
            {
                s.modPhase += lfoHz / rate;
                s.modPhase -= std::floor (s.modPhase);
                const float a = juce::jlimit (0.0f, 1.0f, v[i]);
                float* io[] = { L + i, R + i };
                for (int c = 0; c < 2; ++c)
                {
                    const double d = juce::jlimit (1.0, (double) size - 2.0, centre + sweep * std::sin (2.0 * juce::MathConstants<double>::pi * (s.modPhase + 0.25 * c)));
                    const double pos = s.modWrite - d + size;
                    const int i0 = (int) pos % size, i1 = (i0 + 1) % size;
                    const float frac = (float) (pos - std::floor (pos));
                    const float w = s.mod[c][(size_t) i0] + frac * (s.mod[c][(size_t) i1] - s.mod[c][(size_t) i0]);
                    const float x = *io[c];
                    s.mod[c][(size_t) s.modWrite] = x + fb * a * w;
                    if (a > 0.0f)
                        *io[c] = x + 0.5f * a * (w - x);
                }
                s.modWrite = (s.modWrite + 1) % size;
            }
            break;
        }
        case Exciter:
        {
            // the highs above 2.5 kHz through a soft clipper, added back (Excitador): new harmonics up top; 0 leaves
            // the signal as it is
            const float c = 1.0f - std::exp (-2.0f * pi * 2500.0f / ((float) rate * (s.over.four ? 4.0f : 2.0f)));
            for (int i = 0; i < n; ++i)
            {
                const float a = juce::jlimit (0.0f, 1.0f, v[i]);
                through (i, a, [&s, a, c] (float& l, float& r)
                {
                    float* io[] = { &l, &r };
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float x = *io[ch];
                        s.exLp[ch] += (x - s.exLp[ch]) * c;
                        *io[ch] = x + 0.5f * a * std::tanh (3.0f * (x - s.exLp[ch]));
                    }
                });
            }
            break;
        }
        case Repeat:
        case Reverse:
        case TapeStop:
        case Freeze:
        case HalfSpeed:
        {
            // the last seconds are always written; each step that starts marks where its read begins. Repetidor: the
            // first slice of the step again and again; Reverse: the time before the step, back to front; Frenado: the
            // tape slowing to a stop by the step's end; Congelar: a short window held, looped with two crossfading
            // taps; Media vel.: the step at half speed (an octave down). The jumps go through 3 ms crossfades.
            const int size = (int) s.tape[0].size();
            const int fadeN = std::max (8, (int) (0.003 * rate));
            const double span = (double) size - 64.0;
            const double sliceSamples = currentBpm > 0.0 ? 60.0 / currentBpm * rate : rate;
            const double freezeN = freezeSeconds * rate;
            for (int i = 0; i < n; ++i)
            {
                const long long now = s.written;
                const int w = (int) (now % size);
                s.tape[0][(size_t) w] = L[i];
                s.tape[1][(size_t) w] = R[i];
                const float a = juce::jlimit (0.0f, 1.0f, v[i]);
                // Repetidor (08-12-2026): its repeats crossfade over 6 ms (a quarter of the slice at most) with a smooth
                // curve, and what is heard of it glides in 4 ms; while it is not heard it follows the live signal, so a
                // step that starts never brings back an old repeat (before: 3 ms straight crossfades from wherever the
                // last repeat was, and the step's end a jump from the repeat to the live signal: loud clicks)
                const bool repeat = target == Repeat;
                const double repSlice = repeat ? std::max (32.0, sliceBeats[sliceIndex (a)] * sliceSamples) : 0.0;
                const int repFade = repeat ? std::max (16, (int) std::min (0.006 * rate, repSlice * 0.25)) : fadeN;
                // What it reads is about to be written over: only then does it start again inside a step (FX-13, 27-12-2026: all of
                // them did after two seconds, in the middle of a long step)
                const auto fallsOut = [&]
                {
                    const double age = (double) (now - s.origin);
                    if (target == Reverse)
                        return age > span * 0.45;
                    const double lag = target == Repeat ? age : target == Freeze ? age + freezeN : target == HalfSpeed ? 0.5 * age : (double) now - s.readPos;
                    return lag > span - 2.0 * repFade;
                };
                if (repeat)
                {
                    const float heard = a > 0.0f ? 1.0f : 0.0f;
                    const float glide = 1.0f / (float) (0.004 * rate);
                    s.wetNow = heard > s.wetNow ? std::min (heard, s.wetNow + glide) : std::max (heard, s.wetNow - glide);
                }
                if (repeat && a <= 0.0f && s.wetNow <= 0.0f)
                {
                    // not heard: it follows the live signal, ready to start a repeat from here
                    s.origin = now;
                    s.readPos = (double) now - 1.0;
                    s.speed = 1.0;
                    s.slices = 0;
                    s.fadeLeft = 0;
                }
                else if (chunkStarts[(size_t) i] != 0 || fallsOut())
                {
                    // Repetidor: a jump while another crossfade is under way carries on from what is mostly heard
                    // (a repeat that loops at the very sample a step starts: two jumps, one sample apart)
                    const bool keepOld = repeat && s.fadeLeft > 0 && (float) s.fadeLeft > 0.5f * (float) s.fadeTotal;
                    if (! keepOld)
                        s.oldPos = s.readPos + s.speed;
                    s.oldSpeed = keepOld ? s.oldSpeed : s.speed;
                    s.fadeLeft = repeat ? repFade : fadeN;
                    s.fadeTotal = s.fadeLeft;
                    s.origin = now;
                    s.readPos = (double) now;
                    s.speed = 1.0;
                    s.slices = 0;
                }
                const double t = (double) (now - s.origin);
                float out[2];
                if (target == Freeze)
                {
                    out[0] = out[1] = 0.0f;
                    for (int tap = 0; tap < 2; ++tap)
                    {
                        double ph = t / freezeN + 0.5 * tap;
                        ph -= std::floor (ph);
                        const float g = std::sin ((float) ph * pi);
                        const double pos = (double) s.origin - freezeN + ph * freezeN;
                        for (int c = 0; c < 2; ++c)
                            out[c] += g * g * tapeAt (c, s, pos);
                    }
                    s.readPos = (double) now;
                    s.speed = 1.0;
                }
                else
                {
                    double pos = (double) now;
                    if (repeat && a <= 0.0f)
                    {
                        // the step ended: the repeat plays on from where it was while it fades out
                        pos = std::min ((double) now, s.readPos + 1.0);
                        s.speed = 1.0;
                    }
                    else if (repeat)
                    {
                        const double slice = repSlice;
                        const int k = (int) std::floor (t / slice);
                        if (k != s.slices)
                        {
                            if (! (s.fadeLeft > 0 && (float) s.fadeLeft > 0.5f * (float) s.fadeTotal))
                                s.oldPos = s.readPos + 1.0;
                            s.oldSpeed = 1.0;
                            s.fadeLeft = repFade;
                            s.fadeTotal = repFade;
                            s.slices = k;
                        }
                        pos = (double) s.origin + (t - k * slice);
                        s.speed = 1.0;
                    }
                    else if (target == Reverse)
                    {
                        const double most = std::min (span * 0.45, std::max (64.0, (double) chunkSteps[(size_t) i]));
                        const int k = (int) std::floor (t / most);
                        if (k != s.slices)
                        {
                            s.oldPos = s.readPos - 1.0;
                            s.oldSpeed = -1.0;
                            s.fadeLeft = fadeN;
                            s.slices = k;
                        }
                        pos = (double) s.origin - 1.0 - (t - k * most);
                        s.speed = -1.0;
                    }
                    else if (target == TapeStop)
                    {
                        s.speed = std::max (0.0, 1.0 - (double) a * chunkFrac[(size_t) i]);
                        pos = std::min ((double) now, s.readPos + (t > 0.0 ? s.speed : 0.0));
                    }
                    else
                    {
                        pos = (double) s.origin + 0.5 * t;
                        s.speed = 0.5;
                    }
                    s.readPos = pos;
                    for (int c = 0; c < 2; ++c)
                        out[c] = tapeAt (c, s, pos);
                }
                if (s.fadeLeft > 0)
                {
                    float g = (float) s.fadeLeft / (float) (repeat ? std::max (1, s.fadeTotal) : fadeN);
                    if (repeat)
                        g = 0.5f - 0.5f * std::cos (g * pi);        // smooth at both ends
                    s.oldPos = std::min ((double) now, s.oldPos);
                    for (int c = 0; c < 2; ++c)
                        out[c] += g * (tapeAt (c, s, s.oldPos) - out[c]);
                    s.oldPos += s.oldSpeed;
                    --s.fadeLeft;
                }
                const float wet = repeat ? s.wetNow : target == TapeStop ? juce::jlimit (0.0f, 1.0f, a * 10.0f) : a;
                if (wet > 0.0f)
                {
                    L[i] += wet * (out[0] - L[i]);
                    R[i] += wet * (out[1] - R[i]);
                }
                s.written = now + 1;
            }
            break;
        }
        case Phaser:
        {
            // four all-pass stages a side with feedback, their corner set by the step (150 Hz to 6 kHz, the right side
            // a little higher), half and half with the dry signal; the first tenth fades in from dry
            float coef[2] = { 0.0f, 0.0f };
            for (int i = 0; i < n; ++i)
            {
                if ((i & 15) == 0)
                    for (int c = 0; c < 2; ++c)
                    {
                        const float tn = std::tan (pi * juce::jlimit (20.0f, 0.45f * (float) rate, phaserHzOf (v[i]) * (c == 0 ? 1.0f : 1.25f)) / (float) rate);
                        coef[c] = (tn - 1.0f) / (tn + 1.0f);
                    }
                const float wet = juce::jlimit (0.0f, 1.0f, v[i] * 10.0f);
                float* io[] = { L + i, R + i };
                for (int c = 0; c < 2; ++c)
                {
                    const float x = *io[c];
                    float yv = x + 0.5f * s.apFb[c];
                    for (int st = 0; st < 4; ++st)
                    {
                        const float o = coef[c] * yv + s.apZ[c][st];
                        s.apZ[c][st] = yv - coef[c] * o;
                        yv = o;
                    }
                    s.apFb[c] = yv;
                    if (wet > 0.0f)
                        *io[c] = x + 0.5f * wet * (yv - x);
                }
            }
            break;
        }
        case Formant:
        {
            // three band-passes on the first formants of a vowel, the step going a, e, i, o, u; the first tenth fades in
            constexpr float gains[3] = { 1.0f, 0.55f, 0.3f };
            constexpr float makeUp = 2.4f;
            for (int i = 0; i < n; ++i)
            {
                if ((i & 15) == 0)
                {
                    const float pv = vowelOf (v[i]);
                    if (pv != s.lastVowel)
                    {
                        const int i0 = juce::jlimit (0, 3, (int) pv);
                        const float fr = pv - (float) i0;
                        for (int f = 0; f < 3; ++f)
                            s.formant[f].set (vowels[i0][f] + fr * (vowels[i0 + 1][f] - vowels[i0][f]), 6.0f + 2.0f * f, (float) rate);
                        s.lastVowel = pv;
                    }
                }
                const float wet = juce::jlimit (0.0f, 1.0f, v[i] * 10.0f);
                float yl = 0.0f, yr = 0.0f;
                for (int f = 0; f < 3; ++f)
                {
                    float bl = L[i], br = R[i];
                    s.formant[f].process (bl, br, Svf::Band);
                    yl += gains[f] * bl;
                    yr += gains[f] * br;
                }
                if (wet > 0.0f)
                {
                    L[i] += wet * (makeUp * yl - L[i]);
                    R[i] += wet * (makeUp * yr - R[i]);
                }
            }
            break;
        }
        case Width:
            // mid and side: the side scaled (0 mono, the middle as it is, the top 2.5 times)
            for (int i = 0; i < n; ++i)
            {
                if (v[i] == 0.5f)
                    continue;
                const float w = widthOf (v[i]);
                const float m = 0.5f * (L[i] + R[i]), sd = 0.5f * (L[i] - R[i]) * w;
                L[i] = m + sd;
                R[i] = m - sd;
            }
            break;
        case EchoTime:
        case EchoFeedback:
        {
            // Eco tiempo: an echo whose time is the step's (1/32 to 1/2 at the song's tempo, 0 sends nothing, the tail
            // rings on; a new time crossfades in 10 ms). Eco realim.: a dotted eighth whose feedback is the step's
            // (more: longer tails, up to 95 %), dark in the loop
            const bool timed = target == EchoTime;
            const int size = (int) s.delay[0].size();
            const double beatSamples = 60.0 / currentBpm * rate;
            const int fadeN = std::max (8, (int) (0.01 * rate));
            const float lpCoef = 1.0f - std::exp (-2.0f * pi * (timed ? 6000.0f : 3500.0f) / (float) rate);
            for (int i = 0; i < n; ++i)
            {
                const float a = juce::jlimit (0.0f, 1.0f, v[i]);
                double wanted = timed ? (a > 0.0f ? echoBeats[echoIndex (a)] * beatSamples : s.echoDelay) : 0.75 * beatSamples;
                if (wanted < 0.0)
                    wanted = 0.75 * beatSamples;
                wanted = juce::jlimit (1.0, (double) size - 2.0, wanted);
                if (s.echoDelay < 0.0)
                    s.echoDelay = wanted;
                if (wanted != s.echoDelay && s.echoFade == 0)
                {
                    s.echoOld = s.echoDelay;
                    s.echoDelay = wanted;
                    s.echoFade = fadeN;
                }
                const auto tap = [&] (int c, double d)
                {
                    const double pos = s.delayWrite - d + size;
                    const int i0 = (int) pos % size, i1 = (i0 + 1) % size;
                    const float fr = (float) (pos - std::floor (pos));
                    // (how long ago each was written: nothing from before the lane was cleared)
                    const int age = (s.delayWrite - i0 + size - 1) % size + 1;
                    const float x0 = age <= s.delayFilled ? s.delay[c][(size_t) i0] : 0.0f;
                    const float x1 = age - 1 <= s.delayFilled ? s.delay[c][(size_t) i1] : 0.0f;
                    return x0 + fr * (x1 - x0);
                };
                float wv[2];
                for (int c = 0; c < 2; ++c)
                {
                    wv[c] = tap (c, s.echoDelay);
                    if (s.echoFade > 0)
                        wv[c] += ((float) s.echoFade / (float) fadeN) * (tap (c, s.echoOld) - wv[c]);
                    s.delayLp[c] += (wv[c] - s.delayLp[c]) * lpCoef;
                }
                if (s.echoFade > 0)
                    --s.echoFade;
                const float send = timed ? juce::jlimit (0.0f, 1.0f, a * 20.0f) : juce::jlimit (0.0f, 1.0f, a * 10.0f);
                const float fb = timed ? 0.45f : (a > 0.0f ? 0.35f + 0.6f * a : 0.35f);
                s.delay[0][(size_t) s.delayWrite] = L[i] * send + fb * s.delayLp[0];
                s.delay[1][(size_t) s.delayWrite] = R[i] * send + fb * s.delayLp[1];
                s.delayWrite = (s.delayWrite + 1) % size;
                s.delayFilled = std::min (size, s.delayFilled + 1);
                L[i] += 0.6f * wv[0];
                R[i] += 0.6f * wv[1];
            }
            break;
        }
        default:
            break;
    }
}

float Processor::tapeAt (int c, const LaneState& s, double pos) const noexcept
{
    const int size = (int) s.tape[(size_t) c].size();
    const long long ip = (long long) std::floor (pos);
    const float fr = (float) (pos - (double) ip);
    const int i0 = (int) (((ip % size) + size) % size), i1 = (i0 + 1) % size;
    const auto& d = s.tape[(size_t) c];
    // (before 0 there is nothing: it was not written since the lane was cleared)
    const float x0 = ip >= 0 ? d[(size_t) i0] : 0.0f, x1 = ip >= -1 ? d[(size_t) i1] : 0.0f;
    return x0 + fr * (x1 - x0);
}
}
