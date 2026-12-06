#include "StepFx.h"
#include <cmath>

namespace StepFx
{
namespace
{
constexpr float pi = 3.14159265358979f;
constexpr int chunk = 64;
constexpr double delaySeconds = 2.0, pitchWindow = 0.05;
}

const char* targetName (int target) noexcept
{
    static const char* names[] = { "—", "Paso bajo", "Paso alto", "Volumen", "Panorama", "Distorsión", "Delay", "Reverb", "Tono" };
    return names[juce::jlimit (0, numTargets - 1, target)];
}

float neutralValue (int target) noexcept
{
    switch (target)
    {
        case LowPass: case Volume: return 1.0f;
        case Pan: case Pitch:      return 0.5f;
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
int semitonesOf (float e) noexcept { return juce::roundToInt ((juce::jlimit (0.0f, 1.0f, e) * 2.0f - 1.0f) * 12.0f); }
}

juce::String valueText (int target, float value, float depth)
{
    const float e = effective (target, value, depth);
    switch (target)
    {
        case LowPass: case HighPass:
        {
            const float hz = cutoffOf (e);
            return hz >= 1000.0f ? juce::String (hz / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
        }
        case Volume:     return e <= 0.001f ? juce::String ("-inf dB") : juce::String (juce::Decibels::gainToDecibels (e), 1) + " dB";
        case Pan:        { const int p = juce::roundToInt ((e * 2.0f - 1.0f) * 100.0f); return p == 0 ? juce::String ("C") : (p < 0 ? "L" + juce::String (-p) : "R" + juce::String (p)); }
        case Pitch:      { const int s = semitonesOf (e); return (s > 0 ? "+" : "") + juce::String (s) + " st"; }
        case Drive: case DelaySend: case ReverbSend: return juce::String (juce::roundToInt (e * 100.0f)) + " %";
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

bool Pattern::operator== (const Pattern& o) const noexcept
{
    for (int k = 0; k < numLanes; ++k)
    {
        const auto& a = lane[(size_t) k];
        const auto& b = o.lane[(size_t) k];
        if (a.target != b.target || a.length != b.length || a.rate != b.rate || a.depth != b.depth || a.glide != b.glide || a.value != b.value)
            return false;
    }
    return true;
}

// "target,length,rate,depth,glide:v0 v1 ... v63|...": three lanes, the values with 3 decimals.
juce::String Pattern::toString() const
{
    juce::StringArray parts;
    for (const auto& l : lane)
    {
        juce::String s;
        s << l.target << "," << l.length << "," << l.rate << "," << juce::String (l.depth, 3) << "," << juce::String (l.glide, 3) << ":";
        for (int i = 0; i < maxSteps; ++i)
            s << (i > 0 ? " " : "") << juce::String (l.value[(size_t) i], 3);
        parts.add (s);
    }
    return parts.joinIntoString ("|");
}

Pattern Pattern::fromString (const juce::String& text)
{
    Pattern p;
    const auto parts = juce::StringArray::fromTokens (text, "|", "");
    if (parts.size() != numLanes)
        return p;
    Pattern out;
    for (int k = 0; k < numLanes; ++k)
    {
        const auto head = juce::StringArray::fromTokens (parts[k].upToFirstOccurrenceOf (":", false, false), ",", "");
        const auto values = juce::StringArray::fromTokens (parts[k].fromFirstOccurrenceOf (":", false, false), " ", "");
        if (head.size() != 5 || values.size() != maxSteps)
            return p;
        auto& l = out.lane[(size_t) k];
        l.target = juce::jlimit (0, numTargets - 1, head[0].getIntValue());
        l.length = juce::jlimit (1, maxSteps, head[1].getIntValue());
        l.rate = juce::jlimit (0, numRates - 1, head[2].getIntValue());
        l.depth = juce::jlimit (0.0f, 1.0f, head[3].getFloatValue());
        l.glide = juce::jlimit (0.0f, 1.0f, head[4].getFloatValue());
        for (int i = 0; i < maxSteps; ++i)
            l.value[(size_t) i] = juce::jlimit (0.0f, 1.0f, values[i].getFloatValue());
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
            case HighPass:   v = 0.6f * v * v; break;
            case Pitch:      { const int st[] = { 0, 0, 0, 7, 12, -12, 5, -5 }; v = 0.5f + st[rng.nextInt (8)] / 24.0f; } break;
            case DelaySend: case ReverbSend: case Drive: v = rng.nextFloat() < 0.4f ? v : 0.0f; break;
            default: break;
        }
        l.value[(size_t) i] = v;
    }
}

//==============================================================================
void SharedPattern::write (const Pattern& p) noexcept
{
    version.fetch_add (1, std::memory_order_acq_rel);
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

void Processor::Svf::process (float& l, float& r, bool high) noexcept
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
        *io[c] = high ? x - k * v1 - v2 : v2;
    }
}

void Processor::prepare (double sampleRate)
{
    rate = sampleRate;
    for (auto& s : lanes)
    {
        for (auto& d : s.delay)
            d.assign ((size_t) (delaySeconds * sampleRate) + 4, 0.0f);
        for (auto& d : s.pitch)
            d.assign ((size_t) (pitchWindow * sampleRate * 2.0) + 8, 0.0f);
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

void Processor::reset() noexcept
{
    for (auto& s : lanes)
    {
        s.smooth = -1.0f;
        s.svf.reset();
        s.lastCut = -1.0f;
        for (auto& d : s.delay)
            std::fill (d.begin(), d.end(), 0.0f);
        for (auto& d : s.pitch)
            std::fill (d.begin(), d.end(), 0.0f);
        s.delayWrite = s.pitchWrite = 0;
        s.delayLp[0] = s.delayLp[1] = 0.0f;
        s.reverb.reset();
        s.pitchPhase = 0.0;
        s.pitchSemis = 0.0f;
        s.shown = -1;
    }
    for (auto& s : shownStep)
        s.store (-1, std::memory_order_relaxed);
    freeBeat = noteBeat = 0.0;
    wasOn = false;
    restartCount = 0;
}

void Processor::noteStarted (int at) noexcept
{
    if (restartCount < (int) restarts.size())
        restarts[(size_t) restartCount++] = at;
}

void Processor::process (float* L, float* R, int n, bool on, int start, const Clock& clock, const Pattern& pattern) noexcept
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
    // switched on or off: the effects crossfade with the dry signal (on and settled, the output as it always was)
    const bool fading = ! on || mix < 1.0f;
    const float fadeStep = (float) (1.0 / (fadeSeconds * rate)) * (on ? 1.0f : -1.0f);
    const double bpm = clock.bpm > 1.0 ? clock.bpm : 120.0;
    currentBpm = bpm;
    const double beatsPerSample = bpm / 60.0 / rate;
    const bool transport = start == Transport && clock.playing && clock.ppq >= 0.0;

    for (int from = 0; from < n; from += chunk)
    {
        const int m = std::min (chunk, n - from);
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
            if (lane.target == Off)
            {
                if (s.shown != -1)
                    shownStep[(size_t) k].store (s.shown = -1, std::memory_order_relaxed);
                continue;
            }
            const double stepBeats = rateBeats (lane.rate);
            const float glideCoef = lane.glide <= 0.0f ? 1.0f - std::exp (-1.0f / (0.002f * (float) rate))
                                                        : 1.0f - std::exp (-1.0f / std::max (0.002f, (float) (lane.glide * stepBeats * 60.0 / bpm)) / (float) rate);
            int shown = -1;
            double nb = noteBeat;
            int r = 0;
            for (int i = 0; i < m; ++i)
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
                else
                    beat = freeBeat + i * beatsPerSample;
                const int step = (int) (std::fmod (std::floor (beat / stepBeats), (double) lane.length) + (beat < 0.0 ? lane.length : 0));
                const float target = lane.value[(size_t) juce::jlimit (0, maxSteps - 1, step)];
                if (s.smooth < 0.0f)
                    s.smooth = target;
                s.smooth += (target - s.smooth) * glideCoef;
                chunkValues[(size_t) i] = effective (lane.target, s.smooth, lane.depth);
                shown = step;
            }
            if (shown != s.shown)
                shownStep[(size_t) k].store (s.shown = shown, std::memory_order_relaxed);
            processLane (k, lane, L + from, R + from, m, chunkValues.data());
        }
        if (fading)
            for (int i = 0; i < m; ++i)
            {
                mix = juce::jlimit (0.0f, 1.0f, mix + fadeStep);
                L[from + i] = dryL[(size_t) i] + (L[from + i] - dryL[(size_t) i]) * mix;
                R[from + i] = dryR[(size_t) i] + (R[from + i] - dryR[(size_t) i]) * mix;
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
    restartCount = 0;
}

void Processor::processLane (int index, const Lane& lane, float* L, float* R, int n, const float* v) noexcept
{
    auto& s = lanes[(size_t) index];
    switch (lane.target)
    {
        case LowPass:
        case HighPass:
        {
            const bool high = lane.target == HighPass;
            for (int i = 0; i < n; ++i)
            {
                if ((i & 15) == 0)
                {
                    const float cut = cutoffOf (v[i]);
                    if (cut != s.lastCut)
                    {
                        s.svf.set (cut, 0.8f, (float) rate);
                        s.lastCut = cut;
                    }
                }
                // the last tenth of the travel fades to the dry signal, so that neutral (Paso bajo fully open, Paso alto
                // fully closed) is the signal itself, bit for bit; the filter keeps running underneath, without a jump
                const float dry = juce::jlimit (0.0f, 1.0f, high ? (0.1f - v[i]) * 10.0f : (v[i] - 0.9f) * 10.0f);
                const float xl = L[i], xr = R[i];
                s.svf.process (L[i], R[i], high);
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
                if (a <= 0.0f)
                    continue;
                const float k = 1.0f + 15.0f * a, comp = 1.0f / std::sqrt (k);
                L[i] += a * (std::tanh (k * L[i]) * comp - L[i]);
                R[i] += a * (std::tanh (k * R[i]) * comp - R[i]);
            }
            break;
        case DelaySend:
        {
            // a dotted eighth at the song's tempo (at most 2 s), ping-pong
            const int size = (int) s.delay[0].size();
            const int d = juce::jlimit (1, size - 1, (int) (0.75 * 60.0 / currentBpm * rate));
            const float lpCoef = 1.0f - std::exp (-2.0f * pi * 5000.0f / (float) rate);
            for (int i = 0; i < n; ++i)
            {
                const int readAt = (s.delayWrite - d + size) % size;
                float wl = s.delay[0][(size_t) readAt], wr = s.delay[1][(size_t) readAt];
                s.delayLp[0] += (wl - s.delayLp[0]) * lpCoef;
                s.delayLp[1] += (wr - s.delayLp[1]) * lpCoef;
                wl = s.delayLp[0];
                wr = s.delayLp[1];
                // ping-pong: each side feeds the other
                s.delay[0][(size_t) s.delayWrite] = L[i] * v[i] + 0.45f * wr;
                s.delay[1][(size_t) s.delayWrite] = R[i] * v[i] + 0.45f * wl;
                s.delayWrite = (s.delayWrite + 1) % size;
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
        default:
            break;
    }
}
}
