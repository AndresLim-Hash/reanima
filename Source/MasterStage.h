#pragma once

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>
#include "Params.h"
#include "Simd4.h"

// The MASTER output stage (24-11-2026, docs/master_valvula_limitador_2026-11-24.md):
//
//   FX of the master -> Volumen -> [meter] -> -4 dB of room -> VALVE -> OUTPUT -> TRUE PEAK LIMITER -> out
//
// The meter shows the level that enters the stage; its 0 dB leaves at -4 dBFS when nothing acts (as before).
//
// The valve: one soft stage after a triode, four times oversampled (twice at 88.2 kHz and above: the same
// 176-192 kHz inside) through linear-phase FIR half-bands, so what the curve makes above the audio band is
// filtered out instead of folding back. Its curve, g(s) = tanh(d s) / (d (1 + b tanh(d s))), has a gain of
// exactly 1 for small signals at every setting, rounds the peaks more as they grow (the 3rd harmonic) and the
// positive half more than the negative (b: the 2nd, the even harmonics of a triode). Only what the curve adds
// (the residual g(s) - s) is coloured: its DC taken out, and with WARM and BODY its highest part softened; the
// signal itself goes through untouched. AMOUNT is the drive d; CHARACTER moves b, the colour of the residual
// and, towards BODY, a low shelf before the curve (undone after it) so that the lows drive it more. The level
// is compensated: the fundamental of a tone at the meter's -6 dB comes out as loud at every setting.
// ON/BYPASS crossfades inside the oversampled domain over 30 ms. Off (14-12-2026), the oversampling leaves the path
// and its delay with it (before, the signal went through the same filters to keep the delay the same).
//
// OUTPUT: a gain after the valve and before the limiter. It never changes what the valve does.
//
// The limiter (TruePeakLimiter below): true peaks read at eight points between the samples, a 1.5 ms lookahead
// (the gain reaches what a peak needs before the peak arrives, as a smooth ramp: never a hard clip) and a
// release that is quicker after a single hit and slower while the reduction lasts (no pumping). Under the
// ceiling its gain is exactly 1: the signal comes out bit for bit, only delayed. Its delay is there only while it
// is on (14-12-2026; before, on or off), and is reported to the host with the valve's.
//
// Before (until 0.9.5) the stage was a fixed knee from -4 to -1 dBFS right after Volumen: each dB the meter
// went over 0 became distortion (THD -59 dB at +1 dB, -18 dB at +6 dB, a near hard clip above), and a guard
// at the host's rate let drum hits through at +0.7 dBTP. Kept here: the -4 dB of room, the oversampling and
// its clean path.
class TruePeakLimiter
{
public:
    // 8x detection, 64 taps per phase (32 samples of delay). Measured against a 64x reference on noise: it reads
    // the true peak within 0.08 dB up to 0.9 of Nyquist (20 kHz at 44.1), 0.16 dB up to 0.95 of it.
    static constexpr int phases = 8, taps = 64;
    static constexpr float margin = 0.9942601f;       // 0.05 dB under the ceiling: what the reading may miss
    // Modo directo (13-12-2026): 16 taps (8 samples of delay) and a 0.75 ms lookahead (about 1 ms in all), for playing live with the least
    // delay; it reads the true peak less exactly (the margin below covers it) and its ramp is shorter. Off: as approved.
    static inline int directTaps = 16;                       // inline: the tests sweep it
    // 0.75 ms: at 0.15 ms the bass's attacks got 6 dB more highs when limited (the user heard it, 13-12-2026); from
    // 0.75 ms they are within 0.5 dB of the approved limiter's (ReanimaAudit directobarrido)
    static inline float directLookaheadMs = 0.75f;        // inline: the tests sweep it
    static constexpr float directMargin = 0.9660509f;    // 0.3 dB under the ceiling (0.1 until 27-12-2026: with very high sounds the true peak passed it, FX-21)

    void prepare (double sampleRate, bool direct = false)
    {
        rate = sampleRate;
        tp = direct ? directTaps : taps;
        safety = direct ? directMargin : margin;
        look = std::max (direct ? 4 : 8, (int) std::lround ((direct ? directLookaheadMs : lookaheadMs) * 0.001 * sampleRate));
        holdSamples = (int) std::lround (holdMs * 0.001 * sampleRate);
        delay = tp / 2 + look;
        // The interpolator: a Kaiser-windowed sinc at the host's Nyquist, phases * taps + 1 points (its phase 0 is
        // the sample itself).
        const int length = phases * tp + 1, centre = phases * tp / 2;
        std::vector<double> h ((size_t) length);
        const double beta = 10.0, i0b = besselI0 (beta);
        for (int i = 0; i < length; ++i)
        {
            const double t = (double) (i - centre) / phases;
            const double sinc = t == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * t) / (juce::MathConstants<double>::pi * t);
            const double w = (double) (i - centre) / centre;
            h[(size_t) i] = sinc * besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - w * w))) / i0b;
        }
        // Phase k (1 .. phases - 1) reads the history's places 1 .. tp (0 the oldest, tp the newest); phase 8 - k is its
        // mirror image. So a pair of phases is worked out together from the sums and the differences of the places
        // mirrored (half the products), and the larger of the two sizes is |even| + |odd| (23-12-2026).
        const auto tap = [&] (int k, int place) { return h[(size_t) (k + phases * (tp - place))]; };
        double most = 1.0;
        for (int k = 1; k <= phases / 2; ++k)
        {
            double size = 0.0;
            for (int place = 1; place <= tp / 2; ++place)
            {
                const double c = tap (k, place), m = tap (k, tp + 1 - place);
                even[(size_t) (k - 1)][(size_t) place] = (float) (0.5 * (c + m));
                odd[(size_t) (k - 1)][(size_t) place] = (float) (0.5 * (c - m));
                size += std::abs (c) + std::abs (m);
            }
            most = std::max (most, size);
        }
        farthest = (float) (most * 1.0001);
        const int ring = 1;
        while (ringSize < delay + 4)
            ringSize <<= ring;
        for (auto& r : signal)
            r.assign ((size_t) ringSize, 0.0f);
        peaks.assign ((size_t) ringSize, 0.0f);
        holdValues.assign ((size_t) look + 1, 1.0f);
        boxValues.assign ((size_t) look + 1, 1.0f);
        reset();
    }

    void reset()
    {
        for (auto& line : lines)
            line.fill (0.0f);
        for (auto& r : signal)
            std::fill (r.begin(), r.end(), 0.0f);
        std::fill (peaks.begin(), peaks.end(), 0.0f);
        std::fill (holdValues.begin(), holdValues.end(), 1.0f);
        std::fill (boxValues.begin(), boxValues.end(), 1.0f);
        boxHead = 0;
        boxSum = (double) boxValues.size();
        boxUnder = 0;
        deque.clear();
        envelope = 1.0f;
        holdLeft = 0;
        sustained = 0.0f;
        lastPeak = 0.0f;
        write = 0;
        counter = 0;
    }

    int latency() const noexcept { return delay; }

    // threshold: the most the true peak may reach (linear); <= 0: off (the gain releases to 1, the delay stays).
    // Returns the smallest gain of the block; outPeak: the largest true peak that leaves (estimated).
    // meter false: nobody reads outPeak. The peaks between the samples are then worked out only where they could reach the
    // ceiling (the samples of a stretch bound them: never more than `farthest` times the largest); elsewhere the gain
    // is 1 whatever they are, and outPeak is the sample peak (23-12-2026).
    float process (float* l, float* r, int n, float threshold, float& outPeak, bool meter = true) noexcept
    {
        float smallest = 1.0f;
        for (int start = 0; start < n; start += maxRun)
            smallest = std::min (smallest, processRun (l + start, r + start, std::min (maxRun, n - start), threshold, outPeak, meter));
        return smallest;
    }

private:
    static constexpr int maxRun = 32;

    // The true peak around each sample half the interpolator back (tp / 2), both channels together, into runPeaks.
    void findPeaks (int n, bool between) noexcept
    {
        const int half = tp / 2;
        for (int i = 0; i < n; i += 4)
        {
            Simd4 peak = Simd4::zero();
            for (const auto& line : lines)
            {
                const float* x = line.data() + i;           // x[tp]: the sample that enters
                peak = Simd4::max (peak, Simd4::load (x + half).abs());
                if (! between)
                    continue;
                Simd4 e1 = Simd4::zero(), e2 = e1, e3 = e1, o1 = e1, o2 = e1, o3 = e1, middle = e1;
                for (int place = 1; place <= half; ++place)
                {
                    const Simd4 a = Simd4::load (x + place), b = Simd4::load (x + tp + 1 - place);
                    const Simd4 s = a + b, d = a - b;
                    e1 = e1 + Simd4::of (even[0][(size_t) place]) * s;
                    o1 = o1 + Simd4::of (odd[0][(size_t) place]) * d;
                    e2 = e2 + Simd4::of (even[1][(size_t) place]) * s;
                    o2 = o2 + Simd4::of (odd[1][(size_t) place]) * d;
                    e3 = e3 + Simd4::of (even[2][(size_t) place]) * s;
                    o3 = o3 + Simd4::of (odd[2][(size_t) place]) * d;
                    middle = middle + Simd4::of (even[3][(size_t) place]) * s;
                }
                peak = Simd4::max (peak, Simd4::max (Simd4::max (e1.abs() + o1.abs(), e2.abs() + o2.abs()),
                                                     Simd4::max (e3.abs() + o3.abs(), middle.abs())));
            }
            peak.store (runPeaks.data() + i);
        }
    }

    float processRun (float* l, float* r, int n, float threshold, float& outPeak, bool meter) noexcept
    {
        std::copy_n (l, n, lines[0].data() + tp);
        std::copy_n (r, n, lines[1].data() + tp);
        const float limit = threshold * safety;
        const float samplePeak = std::max (Simd4::peakOf (lines[0].data(), tp + n), Simd4::peakOf (lines[1].data(), tp + n));
        const bool mayReach = threshold > 0.0f && samplePeak * farthest > limit;
        findPeaks (n, meter || mayReach);
        for (auto& line : lines)
            std::copy (line.data() + n, line.data() + n + tp, line.data());

        const float sustainCoef = sustainFor (rate);
        const bool still = envelope >= 1.0f && boxUnder == 0 && (deque.empty() || deque.front().second >= 1.0f)
                           && (threshold <= 0.0f || std::max (lastPeak, Simd4::peakOf (runPeaks.data(), n)) <= limit);
        if (still)
        {
            // nothing over the ceiling here nor in the lookahead: every gain is exactly 1, the signal only passes
            if (sustained != 0.0f)
                for (int i = 0; i < n; ++i)
                    sustained += (0.0f - sustained) * sustainCoef;
            lastPeak = runPeaks[(size_t) (n - 1)];
            counter += n;
            deque.clear();
            deque.push_back ({ counter - 1, 1.0f });
            boxHead = (boxHead + n) % (int) boxValues.size();
            boxSum = (double) boxValues.size();
            for (int i = 0; i < n; ++i)
            {
                signal[0][(size_t) write] = l[i];
                signal[1][(size_t) write] = r[i];
                peaks[(size_t) write] = runPeaks[(size_t) i];
                const int from = (write - delay) & (ringSize - 1);
                l[i] = signal[0][(size_t) from];
                r[i] = signal[1][(size_t) from];
                outPeak = std::max (outPeak, peaks[(size_t) ((write - look) & (ringSize - 1))]);
                write = (write + 1) & (ringSize - 1);
            }
            return 1.0f;
        }

        float smallest = 1.0f;
        const float relFast = 1.0f - std::exp (-1.0f / (releaseFastMs * 0.001f * (float) rate));
        const float relSlow = 1.0f - std::exp (-1.0f / (0.5f * (float) rate));
        for (int i = 0; i < n; ++i)
        {
            const float peak = runPeaks[(size_t) i];
            // a sample's gain covers the stretch on either side of it
            const float around = std::max (peak, lastPeak);
            lastPeak = peak;

            // the gain this peak needs, a release that slows while the reduction lasts
            const float need = threshold > 0.0f && around > limit ? limit / around : 1.0f;
            if (need < envelope)
            {
                envelope = need;
                holdLeft = holdSamples;
            }
            else if (holdLeft > 0 && envelope < 1.0f)
            {
                // held where the last peak took it: the gain does not move inside one cycle of a low note
                --holdLeft;
                if (need <= envelope * 1.0233f)       // a peak again within 0.2 dB of it: held on
                    holdLeft = holdSamples;
            }
            else if (envelope < 1.0f)
            {
                sustained += ((envelope < 0.985f ? 1.0f : 0.0f) - sustained) * sustainCoef;
                envelope += (need - envelope) * (relFast + (relSlow - relFast) * sustained);
                if (envelope > 0.99999f)
                    envelope = 1.0f;
            }
            if (envelope >= 1.0f)
                sustained += (0.0f - sustained) * sustainCoef;

            // the smallest over the lookahead, then its mean over the same length: a ramp that is down when the
            // peak arrives
            const float held = holdMin (envelope);
            const float gain = boxMean (held);
            smallest = std::min (smallest, gain);

            // the signal, the lookahead (and the interpolator's half) later
            signal[0][(size_t) write] = l[i];
            signal[1][(size_t) write] = r[i];
            peaks[(size_t) write] = peak;
            const int from = (write - delay) & (ringSize - 1);
            const int peakFrom = (write - look) & (ringSize - 1);
            write = (write + 1) & (ringSize - 1);
            if (gain >= 1.0f)
            {
                l[i] = signal[0][(size_t) from];
                r[i] = signal[1][(size_t) from];
            }
            else
            {
                l[i] = signal[0][(size_t) from] * gain;
                r[i] = signal[1][(size_t) from] * gain;
            }
            outPeak = std::max (outPeak, peaks[(size_t) peakFrom] * gain);
        }
        return smallest;
    }

    static float sustainFor (double sampleRate) noexcept { return 1.0f - std::exp (-1.0f / (0.4f * (float) sampleRate)); }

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

    // The smallest of the last look + 1 values (a deque of increasing values, positions counted in `counter`).
    float holdMin (float v) noexcept
    {
        const long long now = counter++;
        while (! deque.empty() && deque.back().second >= v)
            deque.pop_back();
        deque.push_back ({ now, v });
        while (deque.front().first <= now - (long long) holdValues.size())
            deque.pop_front();
        return deque.front().second;
    }

    // The mean of the last look + 1 values; exactly 1 when they all are.
    float boxMean (float v) noexcept
    {
        const float old = boxValues[(size_t) boxHead];
        boxUnder += (v < 1.0f ? 1 : 0) - (old < 1.0f ? 1 : 0);
        boxValues[(size_t) boxHead] = v;
        boxHead = boxHead + 1 == (int) boxValues.size() ? 0 : boxHead + 1;
        if (boxUnder == 0)
        {
            boxSum = (double) boxValues.size();
            return 1.0f;
        }
        boxSum += (double) v - (double) old;
        return (float) std::min (1.0, boxSum / (double) boxValues.size());
    }

    // A fixed-size deque without allocation.
    struct Ring
    {
        static constexpr int size = 2048;        // the look-ahead at up to 1.3 MHz (1024 fell short from 680 kHz)
        std::array<std::pair<long long, float>, size> items {};
        int head = 0, count = 0;
        bool empty() const noexcept { return count == 0; }
        void clear() noexcept { head = count = 0; }
        std::pair<long long, float>& front() noexcept { return items[(size_t) head]; }
        std::pair<long long, float>& back() noexcept { return items[(size_t) ((head + count - 1) & (size - 1))]; }
        void push_back (std::pair<long long, float> v) noexcept { items[(size_t) ((head + count) & (size - 1))] = v; ++count; }
        void pop_back() noexcept { --count; }
        void pop_front() noexcept { head = (head + 1) & (size - 1); --count; }
    };

    double rate = 48000.0;
    int look = 72, delay = 88, ringSize = 1, tp = taps;
    float safety = margin;
    std::array<std::array<float, taps / 2 + 1>, phases / 2> even {}, odd {};      // phases 1 .. 4 (4 is its own mirror)
    float farthest = 1.0f;              // how far a point between samples may go over the largest sample around it
    std::array<std::array<float, taps + maxRun + 4>, 2> lines {};       // the last tp samples, then the run's
    std::array<float, maxRun + 4> runPeaks {};
    std::array<std::vector<float>, 2> signal;
    std::vector<float> peaks, holdValues, boxValues;
    int write = 0, boxHead = 0, boxUnder = 0;
    double boxSum = 0.0;
    Ring deque;
    long long counter = 0;
    float envelope = 1.0f, sustained = 0.0f, lastPeak = 0.0f;
    int holdSamples = 0, holdLeft = 0;

public:
    // Tests and A/B (06-12-2026): the lookahead, a hold before the release, the quick release.
    static inline float lookaheadMs = 1.5f, holdMs = 0.0f, releaseFastMs = 60.0f;
};

class MasterStage
{
public:
    struct Settings
    {
        bool valveOn = false;
        float amount = 0.35f;           // 0..1
        float character = 0.5f;         // 0 TRANSPARENT, 0.5 WARM, 1 BODY
        bool intense = false;           // the circuit: Suave (the valve of 24-11) or Intenso (29-11-2026)
        bool dense = false;             // or Denso (06-12-2026)
        int colour = 1;                 // Denso's parallel path: 0 Graves, 1 Plano, 2 Agudos
        float outputDb = 0.0f;
        bool limiterOn = true;
        float ceilingDb = -1.0f;        // dBTP
    };

    // Read by the editor (the audio thread only writes; the editor takes and resets).
    struct Telemetry
    {
        std::atomic<float> inPeak { 0.0f };         // what enters the stage, meter scale
        std::atomic<float> outPeak { 0.0f };        // the true peak that leaves (estimated by the limiter)
        std::atomic<float> reduction { 1.0f };      // the smallest gain of the limiter
        std::atomic<float> residual { 0.0f };       // mean square of what the valve adds, meter scale
        std::atomic<float> level { 0.0f };          // mean square of what enters, meter scale
        std::atomic<int> samples { 0 };
    };

    static float room() noexcept { return 0.6309573f; }      // -4 dB: the meter's 0 dB leaves at -4 dBFS
    static float knee() noexcept { return room(); }

    // Tests: 1 = 2x, 2 = 4x, 3 = 8x (0: four times, twice at 88.2 kHz and above).
    static inline int oversamplingOrder = 0;
    // Tests: which parts of Modo directo are used (1: its oversampling, 2: its limiter).
    static inline int directParts = 3;
    static inline bool maxQuality = false;

    // direct: Modo directo (13-12-2026), the stage with the least delay for playing live: minimum-phase (IIR)
    // oversampling instead of linear-phase, and the limiter's short lookahead. Off, as approved.
    void prepare (double sampleRate, int maxBlock, bool direct = false)
    {
        using OS = juce::dsp::Oversampling<float>;
        rate = sampleRate;
        order = oversamplingOrder > 0 ? oversamplingOrder : (sampleRate < 60000.0 ? 2 : 1);
        const bool iir = direct && (directParts & 1) != 0;
        oversampling = std::make_unique<OS> (2, (size_t) order, iir ? OS::filterHalfBandPolyphaseIIR : OS::filterHalfBandFIREquiripple,
                                             iir ? true : maxQuality, true);
        oversampling->initProcessing ((size_t) chunk);
        oversampling->reset();
        osRate = sampleRate * (double) (1 << order);
        colourFade = std::max (1, (int) (0.03 * osRate));
        limiter.prepare (sampleRate, direct && (directParts & 2) != 0);
        (void) maxBlock;
        reset();
    }

    void reset() noexcept
    {
        if (oversampling != nullptr)
            oversampling->reset();
        limiter.reset();
        for (auto& c : valve)
            c = {};
        primed = false;
    }

    // Which delaying parts are in the path (14-12-2026, the user: «con el limitador apagado no debería haber ningún
    // tipo de latencia»). Before, the oversampling and the limiter's lookahead were always there, so the delay was the
    // same on or off. Now the oversampling is there only with the valve on and the lookahead only with the limiter on:
    // both off, nothing is delayed. Changing them changes the delay, so it is changed only between two fades (the
    // processor's runMaster), never while sound goes through.
    struct Layout
    {
        bool oversample = true, limit = true;
        bool operator== (const Layout& o) const noexcept { return oversample == o.oversample && limit == o.limit; }
    };
    static Layout layoutFor (const Settings& s) noexcept { return { s.valveOn, s.limiterOn }; }
    void setLayout (Layout l) noexcept { layout = l; }
    const Settings& settings() const noexcept { return target; }
    Layout getLayout() const noexcept { return layout; }

    int latencyFor (Layout l) const noexcept
    {
        return (l.oversample && oversampling != nullptr ? (int) std::lround (oversampling->getLatencyInSamples()) : 0)
             + (l.limit ? limiter.latency() : 0);
    }
    int latency() const noexcept { return latencyFor (layout); }

    void setSettings (const Settings& s) noexcept { target = s; }
    Telemetry& telemetry() noexcept { return meters; }

    void process (float* l, float* r, int n) noexcept
    {
        if (oversampling == nullptr)
            return;
        if (! primed)
        {
            current = target;
            mix = target.valveOn ? 1.0f : 0.0f;
            intenseMix = target.intense ? 1.0f : 0.0f;
            denseMix = target.dense ? 1.0f : 0.0f;
            outGain = juce::Decibels::decibelsToGain (target.outputDb);
            updateValve (true);
            primed = true;
        }
        float inPeak = 0.0f, outPeak = 0.0f, smallest = 1.0f;
        double residualSum = 0.0, levelSum = 0.0;
        const float g = room();
        // the editor empties the telemetry thirty times a second: some 20 s without that, nobody reads the true peak
        const bool watched = meters.samples.load (std::memory_order_relaxed) < (1 << 20);
        for (int start = 0; start < n; start += chunk)
        {
            const int count = std::min (chunk, n - start);
            // the settings move a little every chunk (about 20 ms to settle), the switch over 30 ms
            const float k = 1.0f - std::exp (-(float) count / (0.02f * (float) rate));
            current.amount += (target.amount - current.amount) * k;
            current.character += (target.character - current.character) * k;
            updateValve (false);
            colourD = target.colour;
            for (int i = start; i < start + count; ++i)
            {
                inPeak = std::max (inPeak, std::max (std::abs (l[i]), std::abs (r[i])));
                l[i] *= g;
                r[i] *= g;
            }
            const float mixTarget = target.valveOn && layout.oversample ? 1.0f : 0.0f;
            if (! layout.oversample)
            {
                // no valve in the path: no filters, no delay
                for (auto& c : valve)
                    c = {};
                mix = 0.0f;
                denseMix = target.dense ? 1.0f : 0.0f;
            }
            else if (mix > 0.0f || mixTarget > 0.0f)
            {
                float* channels[] = { l + start, r + start };
                juce::dsp::AudioBlock<float> io (channels, 2, (size_t) count);
                auto up = oversampling->processSamplesUp (io);
                const int m = (int) up.getNumSamples();
                const float step = 1.0f / (0.03f * (float) osRate);
                float mixEnd = mix;
                const float intenseTarget = target.intense ? 1.0f : 0.0f;
                float intenseEnd = intenseMix;
                const float denseTarget = target.dense ? 1.0f : 0.0f;
                float denseEnd = denseMix;
                if (denseMix > 0.0f || denseTarget > 0.0f)
                {
                    // Denso, or the 30 ms between it and the circuit it comes from or goes to (Suave or Intenso)
                    for (size_t ch = 0; ch < 2; ++ch)
                    {
                        float* x = up.getChannelPointer (ch);
                        auto& v = valve[ch];
                        float mx = mix, im = intenseMix, dm = denseMix;
                        for (int i = 0; i < m; ++i)
                        {
                            mx = mixTarget > mx ? std::min (mixTarget, mx + step) : std::max (mixTarget, mx - step);
                            im = intenseTarget > im ? std::min (intenseTarget, im + step) : std::max (intenseTarget, im - step);
                            dm = denseTarget > dm ? std::min (denseTarget, dm + step) : std::max (denseTarget, dm - step);
                            const float dry = x[i];
                            const float s = dry * (1.0f / g);
                            double other = 0.0;
                            if (dm < 1.0f)
                            {
                                // the circuit it fades with, as its own loop computes it
                                const double e = v.pre.process (s, preShelf);
                                const float t = std::tanh (drive * (float) e);
                                const float shaped = t / (drive * (1.0f + bias * t));
                                const double res = (double) shaped - e;
                                const double hp = res - v.dcIn + dcCoef * v.dcOut;
                                v.dcIn = res;
                                v.dcOut = hp;
                                v.lp += (hp - v.lp) * lpCoef;
                                const double resI = intenseResidual (v, (float) e);
                                const double blended = (1.0 - im) * v.lp + im * resI;
                                const double shapedOut = e + blended;
                                other = v.post.process (shapedOut, postShelf) * ((1.0f - im) * makeup + im * v.levelGain);
                            }
                            const double y = denseSample (v, s);
                            residualSum += (y - s) * (y - s) * dm;
                            levelSum += (double) s * s;
                            const double out = dm * y + (1.0 - dm) * other;
                            x[i] = dry + mx * ((float) out * g - dry);
                        }
                        if (ch == 1)
                        {
                            mixEnd = mx;
                            intenseEnd = im;
                            denseEnd = dm;
                        }
                    }
                    mix = mixEnd;
                    intenseMix = intenseEnd;
                    denseMix = denseEnd;
                    oversampling->processSamplesDown (io);
                    goto output;
                }
                for (size_t ch = 0; ch < 2; ++ch)
                {
                    float* x = up.getChannelPointer (ch);
                    auto& v = valve[ch];
                    float mx = mix;
                    if (intenseMix > 0.0f || intenseTarget > 0.0f)
                    {
                        // Intenso, or the 30 ms between the two circuits
                        float im = intenseMix;
                        for (int i = 0; i < m; ++i)
                        {
                            mx = mixTarget > mx ? std::min (mixTarget, mx + step) : std::max (mixTarget, mx - step);
                            im = intenseTarget > im ? std::min (intenseTarget, im + step) : std::max (intenseTarget, im - step);
                            const float dry = x[i];
                            const float s = dry * (1.0f / g);
                            const double e = v.pre.process (s, preShelf);
                            // Suave, as below
                            const float t = std::tanh (drive * (float) e);
                            const float shaped = t / (drive * (1.0f + bias * t));
                            double res = (double) shaped - e;
                            const double hp = res - v.dcIn + dcCoef * v.dcOut;
                            v.dcIn = res;
                            v.dcOut = hp;
                            v.lp += (hp - v.lp) * lpCoef;
                            // Intenso: its own path from the same input
                            const double resI = intenseResidual (v, (float) e);
                            const double blended = (1.0 - im) * v.lp + im * resI;
                            // Intenso's level follows what comes in (its power over some 300 ms, within 6 dB): the curve
                            // alone matched a tone at -6 dB but left quieter sounds up to 2 dB louder than Suave
                            const double shapedOut = e + blended;
                            v.powIn += ((double) e * e - v.powIn) * levelCoef;
                            v.powOut += (shapedOut * shapedOut - v.powOut) * levelCoef;
                            const float levelTarget = juce::jlimit (0.5f, 2.0f, (float) std::sqrt ((v.powIn + 1.0e-12) / (v.powOut + 1.0e-12)));
                            v.levelGain = (float) (v.levelGain + (levelTarget - v.levelGain) * levelCoef);
                            const double y = v.post.process (shapedOut, postShelf) * ((1.0f - im) * makeup + im * v.levelGain);
                            residualSum += blended * blended;
                            levelSum += (double) s * s;
                            x[i] = dry + mx * ((float) y * g - dry);
                        }
                        mixEnd = mx;
                        intenseEnd = im;
                        continue;
                    }
                    for (int i = 0; i < m; ++i)
                    {
                        mx = mixTarget > mx ? std::min (mixTarget, mx + step) : std::max (mixTarget, mx - step);
                        const float dry = x[i];
                        const float s = dry * (1.0f / g);
                        // low shelf in (BODY), the curve, its residual coloured, the shelf undone
                        const double e = v.pre.process (s, preShelf);
                        const float t = std::tanh (drive * (float) e);
                        const float shaped = t / (drive * (1.0f + bias * t));
                        double res = (double) shaped - e;
                        // DC out of the residual (the even harmonics' offset), then its highs softened
                        const double hp = res - v.dcIn + dcCoef * v.dcOut;
                        v.dcIn = res;
                        v.dcOut = hp;
                        v.lp += (hp - v.lp) * lpCoef;
                        res = v.lp;
                        const double y = v.post.process (e + res, postShelf) * makeup;
                        residualSum += res * res;
                        levelSum += (double) s * s;
                        x[i] = dry + mx * ((float) y * g - dry);
                    }
                    mixEnd = mx;
                }
                mix = mixEnd;
                intenseMix = intenseEnd;
                oversampling->processSamplesDown (io);
            }
            else
            {
                // off: the same filters, nothing in between (the delay and the clean sound of before)
                float* channels[] = { l + start, r + start };
                juce::dsp::AudioBlock<float> io (channels, 2, (size_t) count);
                oversampling->processSamplesUp (io);
                oversampling->processSamplesDown (io);
                for (auto& c : valve)
                    c = {};
                denseMix = target.dense ? 1.0f : 0.0f;
            }
          output:
            // OUTPUT: a ramp over the chunk
            const float gainTo = juce::Decibels::decibelsToGain (target.outputDb);
            if (gainTo != outGain || outGain != 1.0f)
            {
                const float step = (gainTo - outGain) / (float) count;
                for (int i = start; i < start + count; ++i)
                {
                    outGain += step;
                    l[i] *= outGain;
                    r[i] *= outGain;
                }
                outGain = gainTo;
            }
            if (layout.limit)
            {
                const float threshold = target.limiterOn ? juce::Decibels::decibelsToGain (juce::jlimit (-12.0f, -0.1f, target.ceilingDb)) : 0.0f;
                smallest = std::min (smallest, limiter.process (l + start, r + start, count, threshold, outPeak, watched));
            }
            else
            {
                // no limiter in the path: no lookahead; the meter reads the sample peak
                for (int i = start; i < start + count; ++i)
                    outPeak = std::max (outPeak, std::max (std::abs (l[i]), std::abs (r[i])));
            }
        }
        if (inPeak > meters.inPeak.load (std::memory_order_relaxed))
            meters.inPeak.store (inPeak, std::memory_order_relaxed);
        if (outPeak > meters.outPeak.load (std::memory_order_relaxed))
            meters.outPeak.store (outPeak, std::memory_order_relaxed);
        if (smallest < meters.reduction.load (std::memory_order_relaxed))
            meters.reduction.store (smallest, std::memory_order_relaxed);
        if (meters.samples.load (std::memory_order_relaxed) < (1 << 22))
        {
            const float scale = 1.0f / (float) (1 << order);
            meters.residual.store (meters.residual.load (std::memory_order_relaxed) + (float) residualSum * scale * 0.5f, std::memory_order_relaxed);
            meters.level.store (meters.level.load (std::memory_order_relaxed) + (float) levelSum * scale * 0.5f, std::memory_order_relaxed);
            meters.samples.fetch_add (n, std::memory_order_relaxed);
        }
    }

    // The curve and what CHARACTER does with it, for a setting (also used by the measurements).
    struct Curve
    {
        float drive, bias, lowShelfDb, residualHz, makeup;
    };

    static Curve curveFor (float amount, float character) noexcept
    {
        const float a = juce::jlimit (0.0f, 1.0f, amount), c = juce::jlimit (0.0f, 1.0f, character);
        // TRANSPARENT -> WARM -> BODY
        const float w = std::min (1.0f, c * 2.0f), b = std::max (0.0f, c * 2.0f - 1.0f);
        Curve k;
        const float driveScale = 0.85f + 0.15f * w;
        k.drive = std::max (1.0e-5f, maxDrive * std::pow (a, 1.5f) * driveScale);
        k.bias = 0.10f + 0.20f * w - 0.04f * b;
        k.lowShelfDb = 2.5f * b;
        k.residualHz = 18000.0f * std::pow (7000.0f / 18000.0f, w) * std::pow (5000.0f / 7000.0f, b);
        // the fundamental of a tone at the meter's -6 dB through the curve: its gain undone
        constexpr int points = 64;
        constexpr float amp = 0.5011872f;
        double fundamental = 0.0;
        for (int i = 0; i < points; ++i)
        {
            const double s = std::sin ((i + 0.5) * juce::MathConstants<double>::twoPi / points);
            const float t = std::tanh (k.drive * amp * (float) s);
            fundamental += (double) (t / (k.drive * (1.0f + k.bias * t))) * s;
        }
        fundamental *= 2.0 / points / amp;
        k.makeup = (float) (1.0 / std::max (0.1, fundamental));
        return k;
    }

    static inline float maxDrive = 1.0f;       // AMOUNT 100 %: at the edge of distortion (0.6 until 24-11-2026, too polite)

    // INTENSO (29-11-2026): the same AMOUNT and CHARACTER, a denser circuit. Two stages, as a preamp into a power valve:
    // a triode driven harder and more lopsided (more even harmonics: weight), then a soft clip of the pentode kind (odd
    // harmonics: presence, density). The supply sags with what lasts (a follower of 30 ms up, 150 ms down): the drive
    // falls on the body, pressed together. A hit is told by a fast follower (0.5 ms up) running ahead of the slow one:
    // for as long as it does, the drive steps back (to a third at most), so the attack goes through clean and keeps its
    // edge (measured: a pluck kept its crest within 1 dB of the dry one; with the drive alone it lost 4.3 dB). The residual
    // is softened higher up than Suave's (its highs are its presence). Its level follows what comes in over some 300 ms, so
    // that Suave and Intenso compare at the same loudness (within 0.3 dB on a pluck, a tone and a chord).
    struct CurveI
    {
        float drive, bias, sag, residualHz, makeup;
    };

    static CurveI curveForIntense (float amount, float character) noexcept
    {
        const float a = juce::jlimit (0.0f, 1.0f, amount), c = juce::jlimit (0.0f, 1.0f, character);
        const float w = std::min (1.0f, c * 2.0f), b = std::max (0.0f, c * 2.0f - 1.0f);
        CurveI k;
        k.drive = std::max (1.0e-5f, maxDriveIntense * std::pow (a, 1.2f) * (0.8f + 0.2f * w));
        k.bias = 0.30f + 0.25f * w - 0.05f * b;
        k.sag = 0.9f * a;
        k.residualHz = 16000.0f * std::pow (10000.0f / 16000.0f, w) * std::pow (7000.0f / 10000.0f, b);
        // its level, not only its fundamental: Intenso adds enough harmonics for them to count (measured: matched on the
        // fundamental alone it came out 1 to 2.4 dB louder than Suave). The offset of its lopsided curve does not count.
        constexpr int points = 256;
        constexpr float amp = 0.5011872f;
        double sum = 0.0, squares = 0.0;
        for (int i = 0; i < points; ++i)
        {
            const double s = std::sin ((i + 0.5) * juce::MathConstants<double>::twoPi / points);
            const double y = intenseCurve ((float) (amp * s), k.drive / (1.0f + k.sag * amp * 0.6366f), k.bias);
            sum += y;
            squares += y * y;
        }
        const double mean = sum / points, rms = std::sqrt (std::max (1.0e-12, squares / points - mean * mean));
        k.makeup = (float) ((amp / std::sqrt (2.0)) / std::max (0.01, rms));
        return k;
    }

    // The two stages, unity gain for a small signal.
    static float intenseCurve (float x, float d, float bias) noexcept
    {
        const float t1 = std::tanh (d * x);
        const float s1 = t1 / (1.0f + bias * t1);
        const float t2 = juce::jlimit (-1.0f, 1.0f, 1.2f * s1);
        const float s2 = t2 - t2 * t2 * t2 * (1.0f / 3.0f);
        return s2 / (1.2f * d);
    }

    static inline float maxDriveIntense = 3.2f;

    // DENSO (06-12-2026), after the HG-2's idea: stages in series and a saturated path in parallel.
    //   Series: a triode (lopsided: even harmonics, weight) into a pentode (a soft clip: odd harmonics, density), each of
    //   unity gain for a small signal; AMOUNT drives both, CHARACTER the triode's lopsidedness and how soft the residual is.
    //   Parallel: a copy of the input through the colour (Graves: under some 250 Hz; Plano: all of it; Agudos: over some
    //   3 kHz), driven far harder, so that it flattens: loud parts gain little from it, quiet ones a lot (density, the
    //   sustain brought up), and its band takes the colour of the saturation. Added under the series path, more with
    //   AMOUNT.
    //   Its level follows what comes in over some 300 ms (as Intenso's), so the three circuits compare at one loudness.
    struct CurveD
    {
        float drive1, drive2, bias, parallel, driveP, residualHz;
    };

    static CurveD curveForDense (float amount, float character) noexcept
    {
        const float a = juce::jlimit (0.0f, 1.0f, amount), c = juce::jlimit (0.0f, 1.0f, character);
        const float w = std::min (1.0f, c * 2.0f), b = std::max (0.0f, c * 2.0f - 1.0f);
        CurveD k;
        k.drive1 = std::max (1.0e-5f, 2.2f * std::pow (a, 1.3f) * (0.8f + 0.2f * w));
        k.drive2 = std::max (1.0e-5f, 1.6f * std::pow (a, 1.3f));
        k.bias = 0.25f + 0.25f * w - 0.05f * b;
        k.parallel = 0.6f * a;
        k.driveP = 2.0f + 8.0f * a;
        k.residualHz = 15000.0f * std::pow (9000.0f / 15000.0f, w) * std::pow (6500.0f / 9000.0f, b);
        return k;
    }

    static float denseSeries (float x, float d1, float d2, float bias) noexcept
    {
        const float t1 = std::tanh (d1 * x);
        const float s1 = t1 / (d1 * (1.0f + bias * t1));
        const float u = juce::jlimit (-1.0f, 1.0f, d2 * s1);
        return (u - u * u * u * (1.0f / 3.0f)) / d2;
    }

    static Settings settingsFrom (const float* p, const std::array<float, P::NumDests>* modulation = nullptr) noexcept;     // defined where the parameters are known (modulation: the matrix's, 13-12-2026)

private:
    struct Shelf
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };

    struct Biquad
    {
        double z1 = 0, z2 = 0;
        double process (double x, const Shelf& c) noexcept
        {
            const double y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            return y;
        }
    };

    struct ValveState
    {
        Biquad pre, post;
        double dcIn = 0, dcOut = 0, lp = 0;
        double dcInI = 0, dcOutI = 0, lpI = 0;      // Intenso's residual
        float sagEnv = 0.0f, fastEnv = 0.0f, levelGain = 1.0f;
        double powIn = 0.0, powOut = 0.0;
        // Denso
        double dcInD = 0, dcOutD = 0, lpD = 0, low1 = 0, low2 = 0, high1 = 0, highIn = 0, pDcIn = 0, pDcOut = 0;
        double powInD = 0.0, powOutD = 0.0, pLp = 0.0;
        float levelGainD = 1.0f;
        int colour = -1, colourOld = 1, colourLeft = 0;     // the band of the parallel path, and the one it comes from (FX-20)
    };

    double denseSample (ValveState& v, float s) noexcept
    {
        // series: the residual of the two stages, its DC out and its top softened (the signal itself untouched)
        double res = (double) denseSeries (s, driveD1, driveD2, biasD) - s;
        const double hp = res - v.dcInD + dcCoef * v.dcOutD;
        v.dcInD = res;
        v.dcOutD = hp;
        v.lpD += (hp - v.lpD) * lpCoefD;
        const double series = s + v.lpD;
        // parallel: the colour, the hard drive, its DC out
        // (its two filters always run, and another colour comes in over 30 ms: chosen at once it was a step, FX-20, 27-12-2026)
        v.low1 += (s - v.low1) * lowCoef;
        v.low2 += (v.low1 - v.low2) * lowCoef;
        v.high1 = highCoef * (v.high1 + s - v.highIn);          // a one-pole high-pass
        v.highIn = s;
        const auto bandOf = [&v, s] (int c) { return c == 0 ? v.low2 : c == 2 ? v.high1 : (double) s; };
        if (v.colour < 0)
            v.colour = colourD;
        if (v.colour != colourD && v.colourLeft == 0)
        {
            v.colourOld = std::exchange (v.colour, colourD);
            v.colourLeft = colourFade;
        }
        double band = bandOf (v.colour);
        if (v.colourLeft > 0)
            band += (bandOf (v.colourOld) - band) * (double) v.colourLeft-- / colourFade;
        const double sat = std::tanh (driveP * band) / driveP;
        const double pHp = sat - v.pDcIn + dcCoef * v.pDcOut;
        v.pDcIn = sat;
        v.pDcOut = pHp;
        v.pLp += (pHp - v.pLp) * pLpCoef;      // its top softened: what it makes up there stays out of the band and of the fold-back
        const double out = series + parallelD * v.pLp;
        // the level as what comes in (within 6 dB)
        v.powInD += ((double) s * s - v.powInD) * levelCoef;
        v.powOutD += (out * out - v.powOutD) * levelCoef;
        const float levelTarget = juce::jlimit (0.5f, 2.0f, (float) std::sqrt ((v.powInD + 1.0e-12) / (v.powOutD + 1.0e-12)));
        v.levelGainD += (levelTarget - v.levelGainD) * (float) levelCoef;
        return out * v.levelGainD;
    }

    double intenseResidual (ValveState& v, float e) noexcept
    {
        const float level = std::abs (e);
        v.sagEnv += (level - v.sagEnv) * (level > v.sagEnv ? sagUp : sagDown);
        v.fastEnv += (level - v.fastEnv) * (level > v.fastEnv ? fastUp : fastDown);
        const float clean = juce::jlimit (0.33f, 1.0f, (v.sagEnv + 1.0e-4f) / (0.7f * v.fastEnv + 1.0e-4f));
        double res = (double) intenseCurve (e, driveI * clean / (1.0f + sagI * v.sagEnv), biasI) - e;
        const double hp = res - v.dcInI + dcCoef * v.dcOutI;
        v.dcInI = res;
        v.dcOutI = hp;
        v.lpI += (hp - v.lpI) * lpCoefI;
        return v.lpI;
    }

    static Shelf lowShelf (double fs, double hz, double gainDb)
    {
        // RBJ low shelf, S = 1
        Shelf s;
        if (std::abs (gainDb) < 1.0e-4)
            return s;
        const double A = std::pow (10.0, gainDb / 40.0), w = juce::MathConstants<double>::twoPi * hz / fs;
        const double cw = std::cos (w), sw = std::sin (w), alpha = sw / 2.0 * std::sqrt (2.0);
        const double sa = 2.0 * std::sqrt (A) * alpha;
        const double a0 = (A + 1) + (A - 1) * cw + sa;
        s.b0 = A * ((A + 1) - (A - 1) * cw + sa) / a0;
        s.b1 = 2 * A * ((A - 1) - (A + 1) * cw) / a0;
        s.b2 = A * ((A + 1) - (A - 1) * cw - sa) / a0;
        s.a1 = -2 * ((A - 1) + (A + 1) * cw) / a0;
        s.a2 = ((A + 1) + (A - 1) * cw - sa) / a0;
        return s;
    }

    static Shelf inverse (const Shelf& s)
    {
        // the zeros become the poles: exactly the shelf undone
        Shelf i;
        i.b0 = 1.0 / s.b0;
        i.b1 = s.a1 / s.b0;
        i.b2 = s.a2 / s.b0;
        i.a1 = s.b1 / s.b0;
        i.a2 = s.b2 / s.b0;
        return i;
    }

    void updateValve (bool force) noexcept
    {
        if (! force && std::abs (current.amount - shownAmount) < 1.0e-5f && std::abs (current.character - shownCharacter) < 1.0e-5f)
            return;
        shownAmount = current.amount;
        shownCharacter = current.character;
        const auto k = curveFor (current.amount, current.character);
        drive = k.drive;
        bias = k.bias;
        makeup = k.makeup;
        preShelf = lowShelf (osRate, 160.0, k.lowShelfDb);
        postShelf = inverse (preShelf);
        lpCoef = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * k.residualHz / osRate);
        dcCoef = std::exp (-juce::MathConstants<double>::twoPi * 5.0 / osRate);
        const auto ki = curveForIntense (current.amount, current.character);
        driveI = ki.drive;
        biasI = ki.bias;
        sagI = ki.sag;
        lpCoefI = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * ki.residualHz / osRate);
        sagUp = 1.0f - std::exp (-1.0f / (0.03f * (float) osRate));
        sagDown = 1.0f - std::exp (-1.0f / (0.15f * (float) osRate));
        fastUp = 1.0f - std::exp (-1.0f / (0.0005f * (float) osRate));
        levelCoef = 1.0 - std::exp (-1.0 / (0.3 * osRate));
        fastDown = 1.0f - std::exp (-1.0f / (0.02f * (float) osRate));
        const auto kd = curveForDense (current.amount, current.character);
        driveD1 = kd.drive1;
        driveD2 = kd.drive2;
        biasD = kd.bias;
        parallelD = kd.parallel;
        driveP = kd.driveP;
        lpCoefD = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * kd.residualHz / osRate);
        lowCoef = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * 250.0 / osRate);
        highCoef = std::exp (-juce::MathConstants<double>::twoPi * 3000.0 / osRate);
        pLpCoef = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * 12000.0 / osRate);
    }

    static constexpr int chunk = 32;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    Layout layout;
    TruePeakLimiter limiter;
    std::array<ValveState, 2> valve {};
    Settings target, current;
    Telemetry meters;
    double rate = 48000.0, osRate = 192000.0;
    int order = 2;
    bool primed = false;
    float mix = 0.0f, outGain = 1.0f, shownAmount = -1.0f, shownCharacter = -1.0f;
    float drive = 0.1f, bias = 0.0f, makeup = 1.0f;
    float denseMix = 0.0f, driveD1 = 0.1f, driveD2 = 0.1f, biasD = 0.25f, parallelD = 0.0f, driveP = 2.0f;
    int colourD = 1, colourFade = 1;
    double lpCoefD = 1.0, lowCoef = 0.01, highCoef = 0.9, pLpCoef = 0.3;
    float intenseMix = 0.0f, driveI = 0.1f, biasI = 0.3f, sagI = 0.0f, sagUp = 1.0f, sagDown = 1.0f, fastUp = 1.0f, fastDown = 1.0f;
    Shelf preShelf, postShelf;
    double lpCoef = 1.0, dcCoef = 0.9999, lpCoefI = 1.0, levelCoef = 1.0e-5;
};
