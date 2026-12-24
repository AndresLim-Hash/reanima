#include <set>
// Offline checks of the analysis and the reconstruction engine on synthetic samples.
// Run: build\ReanimaTests_artefacts\Release\ReanimaTests.exe

#include "Params.h"
#include "SampleAnalysis.h"
#include "SynthEngine.h"
#include "FxRack.h"
#include "Mechanism.h"
#include "Filters.h"
#include "StepFx.h"
#include "ChordGen.h"
#include "StepSeq.h"
#include <juce_dsp/juce_dsp.h>
#include <cstdio>

namespace
{
constexpr double sr = 48000.0;
int failures = 0;

void check (bool ok, const char* what, const juce::String& detail)
{
    std::printf ("[%s] %s  %s\n", ok ? "PASS" : "FAIL", what, detail.toRawUTF8());
    if (! ok)
        ++failures;
}

juce::AudioBuffer<float> makePluck (float hz, double seconds)
{
    juce::AudioBuffer<float> b (2, (int) (seconds * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr;
        const double env = t < 0.003 ? t / 0.003 : 0.25 * std::exp (-(t - 0.003) * 1.2) + 0.75 * std::exp (-(t - 0.003) / 0.08);
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
            v += std::sin (2.0 * juce::MathConstants<double>::pi * hz * h * t) / h;
        b.setSample (0, i, (float) (0.4 * env * v));
        b.setSample (1, i, (float) (0.4 * env * v));
    }
    return b;
}

// A soft, sustained, slightly breathy tone: what a bow or a breath suits.
juce::AudioBuffer<float> makePad (float hz, double seconds)
{
    juce::Random rng (11);
    juce::AudioBuffer<float> b (2, (int) (seconds * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr;
        double v = 0.0;
        for (int k = 1; k <= 8; ++k)
            v += std::sin (2.0 * juce::MathConstants<double>::pi * hz * k * t) / (k * k);
        const double env = std::min (1.0, t / 0.15) * std::min (1.0, (seconds - t) / 0.05);
        const float s = (float) (0.4 * env * (v + 0.02 * (rng.nextDouble() * 2.0 - 1.0)));
        b.setSample (0, i, s);
        b.setSample (1, i, s);
    }
    return b;
}

juce::AudioBuffer<float> makeDrum (double seconds)
{
    juce::Random rng (7);
    juce::AudioBuffer<float> b (2, (int) (seconds * sr));
    double phase = 0.0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr;
        const double hz = 55.0 + 120.0 * std::exp (-t / 0.03);
        phase += hz / sr;
        const double body = std::sin (2.0 * juce::MathConstants<double>::pi * phase) * std::exp (-t / 0.25);
        const double click = (rng.nextDouble() * 2.0 - 1.0) * std::exp (-t / 0.008);
        const float v = (float) (0.6 * body + 0.4 * click);
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    return b;
}

void clampToRange (ParamSnapshot& p, int index, float v)
{
    const auto& d = P::defs()[(size_t) index];
    p[(size_t) index] = juce::jlimit (d.min, d.max, v);
}

ParamSnapshot defaultsFor (const SampleData& s)
{
    ParamSnapshot p {};
    for (int i = 0; i < P::Count; ++i)
        p[(size_t) i] = P::defs()[(size_t) i].def;
    p[P::Volume] = 0.0f;           // the engine at unity: the -6 dB default is room for chords
    p[P::MonoBass] = 0.0f;         // the engine's own output (Graves mono shifts the lows' phase on purpose)

    clampToRange (p, P::AmpA, s.detected.attack * 1000.0f);
    clampToRange (p, P::AmpCurve, s.detected.curve);
    clampToRange (p, P::AmpD, s.detected.decay * 1000.0f);
    clampToRange (p, P::AmpS, s.detected.sustain);
    clampToRange (p, P::AmpFade, s.detected.fadeDbPerSec);
    clampToRange (p, P::AmpR, s.detected.release * 1000.0f);
    clampToRange (p, P::TransientMs, s.transientMs);
    p[P::StartPos] = s.length > 0 ? (float) (s.onset / s.length) : 0.0f;
    return p;
}

// Plays one note held for `held` seconds and returns the left channel.
std::vector<float> play (std::shared_ptr<const SampleData> s, const ParamSnapshot& p, int note, double held, double total,
                         bool original = false)
{
    SynthEngine e;
    e.prepare (sr);
    e.listenOriginal.store (original);
    e.prepareFx (p);
    e.setSample (s);

    std::vector<float> out;
    juce::AudioBuffer<float> buf (2, 512);
    const int heldSamples = (int) (held * sr);

    for (int pos = 0; pos < (int) (total * sr); pos += 512)
    {
        juce::MidiBuffer midi;
        if (pos == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        if (pos <= heldSamples && heldSamples < pos + 512)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), heldSamples - pos);
        e.process (buf, midi, p, 120.0);
        out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512);
    }
    return out;
}

double rms (const std::vector<float>& x, double from, double to)
{
    const int a = (int) (from * sr), b = std::min ((int) x.size(), (int) (to * sr));
    double s = 0.0;
    for (int i = a; i < b; ++i)
        s += (double) x[(size_t) i] * x[(size_t) i];
    return std::sqrt (s / std::max (1, b - a));
}

double snrAgainstOriginal (const std::vector<float>& y, const SampleData& s, double seconds)
{
    const int n = std::min ((int) (seconds * sr), (int) y.size());
    const float* x = s.audio.getReadPointer (0);
    double sig = 0.0, err = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const int src = (int) s.onset + i;
        const float ref = src < s.length ? x[src] : 0.0f;
        sig += (double) ref * ref;
        err += (double) (ref - y[(size_t) i]) * (ref - y[(size_t) i]);
    }
    return 10.0 * std::log10 (sig / std::max (1.0e-20, err));
}

// Frequency of the strongest bin over 16384 samples from `at`.
float peakHz (const std::vector<float>& y, double at)
{
    constexpr int order = 14, n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> w ((size_t) 2 * n, 0.0f);
    for (int i = 0; i < n; ++i)
        w[(size_t) i] = y[(size_t) ((int) (at * sr) + i)] * (0.5f - 0.5f * std::cos (6.2831853f * (float) i / n));
    fft.performFrequencyOnlyForwardTransform (w.data(), true);
    int best = 1;
    for (int k = 2; k < n / 2; ++k)
        if (w[(size_t) k] > w[(size_t) best])
            best = k;
    return (float) (best * sr / n);
}

// The usual peak over several moments: engine F's random phases make one partial or another the loudest now
// and then (the pluck's second harmonic is close to its first), so one moment alone is a draw.
float steadyPeakHz (const std::vector<float>& y, double from, double to)
{
    std::vector<float> peaks;
    for (double at = from; at <= to + 1.0e-9; at += 0.25)
        peaks.push_back (peakHz (y, at));
    std::sort (peaks.begin(), peaks.end());
    return peaks[peaks.size() / 2];
}

float detectHz (const std::vector<float>& y, double at)
{
    juce::AudioBuffer<float> b (1, (int) (0.5 * sr));
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, y[(size_t) ((int) (at * sr) + i)]);
    const auto d = SampleAnalysis::analyse (b, sr, "probe", false);
    return d->pitched ? 440.0f * std::pow (2.0f, (d->rootMidi - 69.0f) / 12.0f) : 0.0f;
}

// --- STEP FX (06-12-2026) ------------------------------------------------------
// The processor alone on a stereo signal, block by block; returns both channels interleaved per block.
struct StepFxRun
{
    std::vector<float> left, right;
    std::vector<int> shown;     // lane 0's step at each block's end
};

StepFxRun runStepFx (const StepFx::Pattern& pattern, int start, double seconds, bool playing, double bpm,
                     const std::vector<int>& noteAt = {}, int block = 512, float hz = 220.0f, bool on = true,
                     float padX = 1.0f, float padY = 1.0f)
{
    StepFx::Processor fxp;
    fxp.prepare (sr);
    StepFxRun out;
    const int total = (int) (seconds * sr);
    std::vector<float> l (total), r (total);
    juce::Random noise (7);
    for (int i = 0; i < total; ++i)
    {
        const float x = 0.3f * std::sin (6.2831853f * hz * (float) i / (float) sr) + 0.1f * (noise.nextFloat() * 2.0f - 1.0f);
        l[(size_t) i] = x;
        r[(size_t) i] = x;
    }
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        for (const int at : noteAt)
            if (at >= pos && at < pos + n)
                fxp.noteStarted (at - pos);
        StepFx::Clock clock;
        clock.playing = playing;
        clock.ppq = playing ? pos * bpm / 60.0 / sr : -1.0;
        clock.bpm = bpm;
        fxp.process (l.data() + pos, r.data() + pos, n, on, start, clock, pattern, padX, padY);
        out.shown.push_back (fxp.shownStep[0].load());
    }
    out.left = std::move (l);
    out.right = std::move (r);
    return out;
}

double rmsOf (const std::vector<float>& x, int from, int to)
{
    double s = 0.0;
    to = std::min (to, (int) x.size());
    for (int i = from; i < to; ++i)
        s += (double) x[(size_t) i] * x[(size_t) i];
    return std::sqrt (s / std::max (1, to - from));
}

std::vector<float> minus (const std::vector<float>& a, const std::vector<float>& b)
{
    std::vector<float> d (a.size());
    for (size_t i = 0; i < a.size(); ++i)
        d[i] = a[i] - b[i];
    return d;
}

float largestDifference (const std::vector<float>& a, const std::vector<float>& b)
{
    float m = 0.0f;
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
        m = std::max (m, std::abs (a[i] - b[i]));
    return m;
}

int differing (const std::vector<float>& a, const std::vector<float>& b)
{
    int count = 0;
    for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
        count += a[i] != b[i] ? 1 : 0;
    return count + (int) (a.size() > b.size() ? a.size() - b.size() : b.size() - a.size());
}

// 07-12-2026: every source of the matrix reaches every destination. Each destination is first tried on the six
// engines with a macro (the engines where it does something are where it belongs: Arco only where there is a bow);
// then every source is routed to it there, and the sound must change.
void matrixChecks (std::shared_ptr<const SampleData> pad)
{
    const auto render = [&] (int engine, int src, int dst, float amount)
    {
        auto p = defaultsFor (*pad);
        p[P::Engine] = (float) engine;
        p[P::M1Src] = (float) src;
        p[P::M1Dst] = (float) dst;
        p[P::M1Amt] = amount;
        p[P::Macro1] = p[P::Macro2] = p[P::Macro3] = p[P::Macro4] = 1.0f;
        p[P::E2A] = 200.0f; p[P::E2D] = 500.0f; p[P::E2S] = 0.5f;
        p[P::Lfo1Rate] = 3.0f; p[P::Lfo1Rate + P::lfoStride] = 4.0f; p[P::Lfo1Rate + 2 * P::lfoStride] = 5.0f;
        p[P::FltOn] = 1.0f; p[P::FltFreq] = 1500.0f; p[P::FltRes] = 0.3f;
        if (dst == P::DstMorph) p[P::FltType] = (float) P::Morph;
        if (dst == P::DstDrive) p[P::FltCircuit] = (float) P::OSR;              // Clean does not saturate (its knob neither)
        if (dst == P::DstBreath) p[P::SustainType] = (float) P::SustainHold;   // Respiración lives in the held part
        p[P::Unison] = 3.0f; p[P::UniDetune] = 20.0f;
        // 13-12-2026: the new ones from the middle of their range (at their end, +60 % has nowhere to go)
        if (dst == P::DstFltMix) p[P::FltMix] = 0.5f;
        if (dst == P::DstGrainBlend) { p[P::GrainBlend] = 0.4f; p[P::SustainType] = (float) P::SustainHold; p[P::GrainFade] = 50.0f; }
        if (dst == P::DstDroneWidth) p[P::DroneWidth] = 0.3f;
        if (dst >= P::DstFxMain && dst <= P::DstBus2Level)
        {
            for (const int slot : { 0, P::fxMainSlots, P::fxMainSlots + P::fxBusSlots })
            {
                p[(size_t) P::fxType (slot)] = (float) Fx::Delay;
                p[(size_t) P::fxOn (slot)] = 1.0f;
                p[(size_t) P::fxMix (slot)] = 1.0f;
            }
            p[P::FxMainLevel] = p[P::FxBus1Level] = p[P::FxBus2Level] = 0.4f;
            p[P::FxBus1Send] = p[P::FxBus2Send] = 0.3f;
        }
        if (dst == P::DstLfo3Rate)
        {
            p[P::M2Src] = (float) P::SrcLfo3;
            p[P::M2Dst] = (float) P::DstPitch;
            p[P::M2Amt] = 0.05f;
        }
        if (dst == P::DstLife)
            p[P::SustainType] = (float) P::SustainHold;     // Vida moves what is held (23-12-2026)
        if (dst == P::DstLfo1Rate || dst == P::DstLfo2Rate)
        {
            // an LFO's speed is heard through what that LFO moves
            p[P::M2Src] = (float) (dst == P::DstLfo1Rate ? P::SrcLfo1 : P::SrcLfo2);
            p[P::M2Dst] = (float) P::DstPitch;
            p[P::M2Amt] = 0.05f;
        }
        SynthEngine e;
        e.prepare (sr);
        if (dst == P::DstXyX || dst == P::DstXyY)
        {
            // a gate on lane 1 whose depth the pad's axis moves
            p[P::StepFxOn] = 1.0f;
            p[P::StepFxX] = p[P::StepFxY] = 0.5f;
            StepFx::Pattern sp;
            sp.lane[0].target = StepFx::Volume;
            for (int k = 0; k < StepFx::maxSteps; ++k)
                sp.lane[0].value[(size_t) k] = k % 2 == 0 ? 1.0f : 0.0f;
            sp.lane[1].target = sp.lane[2].target = StepFx::Off;
            sp.xy[dst == P::DstXyX ? 0 : 2] = StepFx::XyDepth1;
            e.stepFxPattern = sp;
        }
        e.prepareFx (p);
        e.setSample (pad);
        std::vector<float> side (512);
        std::vector<float> out;
        juce::AudioBuffer<float> buf (2, 512);
        for (int pos = 0; pos < (int) (1.5 * sr); pos += 512)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
            {
                midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0);
                midi.addEvent (juce::MidiMessage::channelPressureChange (1, 127), 0);
                midi.addEvent (juce::MidiMessage::noteOn (1, 76, 1.0f), 0);
            }
            for (int i = 0; i < 512; ++i)       // the sidechain: a tone pulsing four times a second
                side[(size_t) i] = 0.5f * (float) std::sin (0.05 * (pos + i)) * (std::fmod ((pos + i) / sr * 4.0, 1.0) < 0.5 ? 1.0f : 0.0f);
            e.setSidechain (side.data(), side.data(), 512);
            e.process (buf, midi, p, 120.0);
            out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512);
            out.insert (out.end(), buf.getReadPointer (1), buf.getReadPointer (1) + 512);
        }
        return out;
    };
    const auto changeDb = [] (const std::vector<float>& a, const std::vector<float>& b)
    {
        double d = 0.0, s = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            d += (double) (a[i] - b[i]) * (a[i] - b[i]);
            s += (double) b[i] * b[i];
        }
        return 10.0 * std::log10 (std::max (1.0e-20, d) / std::max (1.0e-20, s));
    };
    const char* engineNames = "ABCDEF";
    juce::String table, clickTable;
    int unreached = 0;
    for (int dst = 1; dst < P::NumDests; ++dst)
    {
        // ARP · SEQ's and MASTER's act outside the engine, in the processor (ReanimaAudit matriz)
        if (dst >= P::DstArpGate && dst <= P::DstMstCharacter)
            continue;
        std::vector<int> engines;
        juce::String where;
        for (int engine = 0; engine < 6; ++engine)
            if (changeDb (render (engine, P::SrcMacro1, dst, 0.6f), render (engine, P::SrcMacro1, dst, 0.0f)) > -50.0)
            {
                engines.push_back (engine);
                where << engineNames[engine];
            }
        table << juce::String::fromUTF8 (P::choicesOf (P::M1Dst)[dst].toRawUTF8()) << " " << (where.isEmpty() ? "-" : where) << " · ";
        check (! engines.empty(), ("matrix: " + P::choicesOf (P::M1Dst)[dst] + " moves the sound on some engine").toRawUTF8(), where);
        if (engines.empty())
            continue;
        juce::StringArray deaf;
        for (int src = 1; src < P::NumSources; ++src)
        {
            bool heard = false;
            for (const int engine : engines)
                for (const float amount : { 0.6f, -0.6f })      // a source below zero (Aleatorio) on a one-way destination
                    if (! heard)
                        heard = changeDb (render (engine, src, dst, amount), render (engine, src, dst, 0.0f)) > -60.0;
            if (! heard)
                deaf.add (P::choicesOf (P::M1Src)[src]);
        }
        unreached += deaf.size();
        check (deaf.isEmpty(), ("matrix: every source reaches " + P::choicesOf (P::M1Dst)[dst]).toRawUTF8(), deaf.joinIntoString (", "));
        // 13-12-2026: a 3 Hz LFO moving it at 50 % clicks no more than it does on the old destinations (smooth enough)
        {
            const auto clicks = [] (const std::vector<float>& v)
            {
                // the blocks are L then R, 512 each: the left channel's second difference against its surroundings
                std::vector<float> x;
                for (size_t b = 0; b + 1024 <= v.size(); b += 1024)
                    x.insert (x.end(), v.begin() + (long) b, v.begin() + (long) b + 512);
                const int n = (int) x.size(), w = 480;
                std::vector<double> cum ((size_t) n + 1, 0.0);
                std::vector<float> d2 ((size_t) n, 0.0f);
                for (int i = 2; i < n; ++i) d2[(size_t) i] = x[(size_t) i] - 2.0f * x[(size_t) i - 1] + x[(size_t) i - 2];
                for (int i = 0; i < n; ++i) cum[(size_t) i + 1] = cum[(size_t) i] + (double) d2[(size_t) i] * d2[(size_t) i];
                float peak = 0.0f;
                for (const float s : x) peak = std::max (peak, std::abs (s));
                int count = 0;
                for (int i = w; i < n - w; ++i)
                {
                    const double around = std::sqrt ((cum[(size_t) (i + w)] - cum[(size_t) (i - w)]) / (2.0 * w));
                    if (std::abs (d2[(size_t) i]) > std::max (0.001f, 0.004f * peak) && std::abs (d2[(size_t) i]) > 8.0 * around + 1.0e-6)
                        ++count;
                }
                return count;
            };
            const int engine = engines.front();
            const int moved = clicks (render (engine, P::SrcLfo1, dst, 0.5f)), still = clicks (render (engine, P::SrcLfo1, dst, 0.0f));
            clickTable << juce::String::fromUTF8 (P::choicesOf (P::M1Dst)[dst].toRawUTF8()) << " " << (moved - still) << " · ";
            if (dst >= P::DstFltMix)
                check (moved - still <= 2, ("matrix: " + P::choicesOf (P::M1Dst)[dst] + " moved by an LFO adds no clicks").toRawUTF8(),
                       juce::String (moved) + " vs " + juce::String (still) + " (" + engineNames[engine] + ")");
        }
    }
    std::printf ("(info) clicks an LFO adds on each destination: %s\n", clickTable.toRawUTF8());
    std::printf ("(info) matrix destinations and the engines they act on: %s\n", table.toRawUTF8());
    check (unreached == 0, "matrix: all sources x all destinations connect", juce::String (unreached) + " pairs not heard");
}

// CHD (07-12-2026): the chords of each key, the player's notes (never hung, never twice on), and its cost.
juce::String namesOf (const Chd::Notes& n)
{
    juce::String s;
    for (int i = 0; i < n.count; ++i)
        s << n.note[(size_t) i] << " ";
    return s.trim();
}

Chd::Notes chordOf (int key, const Chd::Settings& s, int keyRoot, int keyScale)
{
    Chd::Notes voices, none;
    int bass = -1;
    Chd::build (key, s, keyRoot, keyScale, none, voices, bass);
    if (bass >= 0)
        voices.add (bass);
    voices.sort();
    return voices;
}

bool pitchClassesAre (const Chd::Notes& n, std::initializer_list<int> pcs)
{
    std::array<bool, 12> want {}, got {};
    for (const int p : pcs)
        want[(size_t) p] = true;
    for (int i = 0; i < n.count; ++i)
        got[(size_t) (n.note[(size_t) i] % 12)] = true;
    return want == got;
}

// Plays events (sample, note, velocity; 0 = off) through a Player in blocks, and counts what goes wrong: a note on
// twice without its off between, an off for a note not on, and the notes still on at the end.
struct ChdRun
{
    int doubled = 0, strayOffs = 0, hung = 0, ons = 0;
    std::vector<std::pair<int, int>> firstOns;        // (sample, note) of the first block of note-ons
};

ChdRun runPlayer (const Chd::Settings& s, std::vector<std::array<int, 3>> events, int total, int keyRoot = 0, int keyScale = StepSeq::ScaleMajor,
                  const std::function<void (Chd::Settings&, int)>& change = {})
{
    Chd::Player p;
    p.prepare (sr);
    ChdRun r;
    std::array<int, 128> on {};
    juce::MidiBuffer in, out;
    auto set = s;
    for (int at = 0; at < total; at += 256)
    {
        in.clear();
        for (const auto& e : events)
            if (e[0] >= at && e[0] < at + 256)
                in.addEvent (e[2] > 0 ? juce::MidiMessage::noteOn (1, e[1], (juce::uint8) e[2]) : juce::MidiMessage::noteOff (1, e[1]), e[0] - at);
        if (change)
            change (set, at);
        p.process (in, out, 256, set, keyRoot, keyScale);
        for (const auto meta : out)
        {
            const auto m = meta.getMessage();
            const int n = m.getNoteNumber();
            if (m.isNoteOn())
            {
                ++r.ons;
                if (on[(size_t) n] > 0)
                    ++r.doubled;
                on[(size_t) n] = 1;
                r.firstOns.push_back ({ at + meta.samplePosition, n });
            }
            else if (m.isNoteOff())
            {
                if (on[(size_t) n] == 0)
                    ++r.strayOffs;
                on[(size_t) n] = 0;
            }
        }
    }
    for (const int o : on)
        r.hung += o;
    return r;
}

void chdChecks()
{
    using namespace StepSeq;
    Chd::Settings key;
    key.on = true;

    // Tonalidad: the degree's chord in the key
    {
        juce::String bad;
        const int degrees[7][3] = { { 0, 4, 7 }, { 2, 5, 9 }, { 4, 7, 11 }, { 5, 9, 0 }, { 7, 11, 2 }, { 9, 0, 4 }, { 11, 2, 5 } };
        const int keys[7] = { 60, 62, 64, 65, 67, 69, 71 };
        for (int d = 0; d < 7; ++d)
        {
            const auto c = chordOf (keys[d], key, 0, ScaleMajor);
            if (! pitchClassesAre (c, { degrees[d][0], degrees[d][1], degrees[d][2] }) || c.count != 3)
                bad << keys[d] << ": " << namesOf (c) << "  ";
        }
        check (bad.isEmpty(), "CHD Tonalidad: each white key in Do mayor plays its degree's triad (Re = Re menor, Si = Si disminuido)", bad);
    }
    // in La menor: Mi is Mi menor (natural minor), Sol is Sol mayor
    check (pitchClassesAre (chordOf (64, key, 9, ScaleMinor), { 4, 7, 11 }) && pitchClassesAre (chordOf (67, key, 9, ScaleMinor), { 7, 11, 2 }),
           "CHD Tonalidad in La menor: Mi = Mi menor, Sol = Sol mayor", namesOf (chordOf (64, key, 9, ScaleMinor)));
    // all twelve keys of every scale: three notes or more, root included, in 0..127, sorted, no duplicates
    {
        int bad = 0;
        juce::String first;
        for (int scale = 0; scale < numScales; ++scale)
            for (int root = 0; root < 12; ++root)
                for (const int note : { 0, 36, 61, 96, 127 })
                {
                    const auto c = chordOf (note, key, root, scale);
                    bool ok = c.count >= 2 && c.count <= Chd::maxNotes;
                    bool hasRoot = false;
                    for (int i = 0; i < c.count; ++i)
                    {
                        ok = ok && c.note[(size_t) i] >= 0 && c.note[(size_t) i] <= 127 && (i == 0 || c.note[(size_t) i] > c.note[(size_t) i - 1]);
                        hasRoot = hasRoot || c.note[(size_t) i] % 12 == note % 12;
                    }
                    if (! ok || ! hasRoot)
                    {
                        if (bad++ == 0)
                            first << scaleName (scale) << " " << root << " key " << note << ": " << namesOf (c);
                    }
                }
        check (bad == 0, "CHD: every key of every scale and tonic, low to high, gives a chord with its root, in range, no note twice",
               juce::String (bad) + " bad " + first);
    }
    // a key out of the scale: borrowed (Lab in Do mayor = Lab mayor, from Do menor; Sib = Sib mayor)
    check (pitchClassesAre (chordOf (68, key, 0, ScaleMajor), { 8, 0, 3 }) && pitchClassesAre (chordOf (70, key, 0, ScaleMajor), { 10, 2, 5 }),
           "CHD: an out-of-scale key plays a borrowed chord (Lab and Sib in Do mayor come from Do menor)",
           namesOf (chordOf (68, key, 0, ScaleMajor)) + " / " + namesOf (chordOf (70, key, 0, ScaleMajor)));
    // a forced type, and Fijo
    {
        auto forced = key;
        forced.type = Chd::TypeMajor;
        auto fixed = key;
        fixed.mode = Chd::ModeFixed;
        fixed.type = Chd::TypeSus4;
        check (pitchClassesAre (chordOf (62, forced, 0, ScaleMajor), { 2, 6, 9 }) && pitchClassesAre (chordOf (63, fixed, 0, ScaleMajor), { 3, 8, 10 }),
               "CHD: Tipo Mayor forces Re mayor in Do mayor; Fijo Sus4 on Mib = Mib-Lab-Sib", "");
    }
    // extensions in the key: Sol7 in Do mayor (Fa, not Fa#); Cmaj7; Dm9 (Mi)
    {
        auto s7 = key;
        s7.ext7 = true;
        auto m7 = key;
        m7.extMaj7 = true;
        auto n9 = key;
        n9.ext9 = true;
        const auto g7 = chordOf (67, s7, 0, ScaleMajor), cmaj7 = chordOf (60, m7, 0, ScaleMajor), dm9 = chordOf (62, n9, 0, ScaleMajor);
        check (pitchClassesAre (g7, { 7, 11, 2, 5 }) && pitchClassesAre (cmaj7, { 0, 4, 7, 11 }) && pitchClassesAre (dm9, { 2, 5, 9, 4 }),
               "CHD extensions in the key: Sol7 (Fa), Domaj7 (Si), Rem9 (Mi)", namesOf (g7) + " / " + namesOf (cmaj7) + " / " + namesOf (dm9));
        auto all = key;
        all.ext6 = all.ext7 = all.ext9 = all.ext11 = all.ext13 = true;
        const auto big = chordOf (60, all, 0, ScaleMajor);
        check (big.count >= 6 && big.count <= Chd::maxNotes, "CHD: all extensions at once stay within the notes it can hold", namesOf (big));
    }
    // Voicing: the same notes (pitch classes), the lowest note moving up step by step
    {
        bool same = true, rising = true;
        int lastLow = -1;
        for (int v = -6; v <= 6; ++v)
        {
            auto s = key;
            s.voicing = v;
            const auto c = chordOf (60, s, 0, ScaleMajor);
            same = same && pitchClassesAre (c, { 0, 4, 7 });
            rising = rising && c.note[0] > lastLow;
            lastLow = c.note[0];
        }
        check (same && rising, "CHD Voicing: -6..+6 keeps Do-Mi-Sol and climbs the register inversion by inversion", "");
    }
    // Conducción suave: Do then Fa moves less with it than without it
    {
        const auto moved = [] (bool lead)
        {
            Chd::Settings s;
            s.on = true;
            s.lead = lead;
            Chd::Notes none, c1, c2;
            int b = -1;
            Chd::build (60, s, 0, ScaleMajor, none, c1, b);
            Chd::build (65, s, 0, ScaleMajor, c1, c2, b);
            int d = 0;
            for (int i = 0; i < std::min (c1.count, c2.count); ++i)
                d += std::abs (c2.note[(size_t) i] - c1.note[(size_t) i]);
            return d;
        };
        check (moved (true) < moved (false), "CHD Conducción suave: Do to Fa moves the voices less", juce::String (moved (true)) + " vs " + juce::String (moved (false)));
    }
    // Bajo: root, fifth, one or two octaves under the chord
    {
        auto s = key;
        s.bass = Chd::BassRoot;
        Chd::Notes none, v;
        int b = -1;
        Chd::build (62, s, 0, ScaleMajor, none, v, b);
        const bool rootOk = b >= 0 && b % 12 == 2 && b < v.note[0];
        s.bass = Chd::BassFifth;
        s.bassOctaves = 2;
        int b2 = -1;
        Chd::build (62, s, 0, ScaleMajor, none, v, b2);
        check (rootOk && b2 % 12 == 9 && b2 <= v.note[0] - 12, "CHD Bajo: Fundamental Re under Rem; Quinta (La) two octaves under", juce::String (b) + " " + juce::String (b2));
    }

    // The player
    {
        // one key: three notes on, all off after it
        auto r = runPlayer (key, { { { 100, 60, 100 } }, { { 20000, 60, 0 } } }, 30000);
        check (r.ons == 3 && r.hung == 0 && r.doubled == 0 && r.strayOffs == 0, "CHD player: one key = 3 notes, all end with it", juce::String (r.ons) + " on");
        // the last pressed rules, letting it go brings back the one held; common notes go on (Do then La menor: Do, Mi stay)
        r = runPlayer (key, { { { 0, 60, 100 } }, { { 5000, 69, 100 } }, { { 10000, 69, 0 } }, { { 15000, 60, 0 } } }, 20000);
        check (r.hung == 0 && r.doubled == 0 && r.strayOffs == 0 && r.ons == 3 + 1 + 1,
               "CHD player: the last key rules, release brings back the one held; shared notes are not struck again", juce::String (r.ons) + " note-ons");
        // a storm: 400 random presses and releases with every setting moving: never hung, never twice on
        juce::Random rng (11);
        std::vector<std::array<int, 3>> ev;
        std::array<bool, 128> held {};
        for (int i = 0; i < 400; ++i)
        {
            const int n = 36 + rng.nextInt (48);
            ev.push_back ({ i * 600, n, held[(size_t) n] ? 0 : 1 + rng.nextInt (127) });
            held[(size_t) n] = ! held[(size_t) n];
        }
        for (int n = 0; n < 128; ++n)
            if (held[(size_t) n])
                ev.push_back ({ 400 * 600, n, 0 });
        auto storm = key;
        storm.strumMs = 60.0f;
        storm.humanize = 1.0f;
        storm.bass = Chd::BassInversion;
        r = runPlayer (storm, ev, 400 * 600 + 48000, 2, ScaleDorian, [&rng] (Chd::Settings& s, int at)
        {
            if (at % 4096 == 0)
            {
                s.voicing = rng.nextInt (25) - 12;
                s.ext7 = rng.nextBool();
                s.ext9 = rng.nextBool();
                s.type = rng.nextInt (6);
                s.mode = rng.nextInt (2);
                s.bass = rng.nextInt (4);
                s.bassOctaves = 1 + rng.nextInt (2);
                s.lead = rng.nextBool();
                s.on = rng.nextInt (10) > 0;
            }
        });
        check (r.hung == 0 && r.doubled == 0 && r.strayOffs == 0, "CHD player: 400 presses with every control moving (and on/off): no note hung, none twice",
               juce::String (r.hung) + " hung, " + juce::String (r.doubled) + " twice, " + juce::String (r.strayOffs) + " stray offs, " + juce::String (r.ons) + " on");
        // Rasgueo: 40 ms between notes, upwards
        auto strum = key;
        strum.strumMs = 40.0f;
        r = runPlayer (strum, { { { 0, 60, 100 } }, { { 30000, 60, 0 } } }, 40000);
        const bool spaced = r.firstOns.size() == 3 && std::abs (r.firstOns[1].first - r.firstOns[0].first - 1920) <= 1
                            && r.firstOns[0].second < r.firstOns[1].second && r.firstOns[1].second < r.firstOns[2].second;
        check (spaced && r.hung == 0, "CHD Rasgueo 40 ms: the notes 1920 samples apart, low to high, all ending", "");
        // released before the strum ends: the notes not yet started never start, nothing hangs
        strum.strumMs = 200.0f;
        r = runPlayer (strum, { { { 0, 60, 100 } }, { { 3000, 60, 0 } } }, 40000);
        check (r.ons == 1 && r.hung == 0 && r.strayOffs == 0, "CHD Rasgueo: a key let go mid-strum ends it (no late notes)", juce::String (r.ons) + " on");
        // off: what comes in goes out
        Chd::Settings off;
        r = runPlayer (off, { { { 0, 60, 100 } }, { { 3000, 60, 0 } } }, 6000);
        check (r.ons == 1 && r.hung == 0, "CHD off: the keys as they came", "");
    }
    // the cost: a chord with everything, 10 keys held, strum and humanize, per 256-sample block
    {
        Chd::Player p;
        p.prepare (sr);
        auto s = key;
        s.ext7 = s.ext9 = s.ext11 = true;
        s.bass = Chd::BassRoot;
        s.strumMs = 30.0f;
        s.humanize = 0.5f;
        juce::MidiBuffer in, out;
        in.ensureSize (4096);
        out.ensureSize (4096);
        const auto t0 = juce::Time::getHighResolutionTicks();
        constexpr int blocks = 20000;
        for (int b = 0; b < blocks; ++b)
        {
            in.clear();
            in.addEvent (juce::MidiMessage::noteOn (1, 48 + (b % 10), (juce::uint8) 100), 0);
            if (b > 10)
                in.addEvent (juce::MidiMessage::noteOff (1, 48 + ((b - 10) % 10)), 128);
            s.voicing = (b / 50) % 7 - 3;
            p.process (in, out, 256, s, 0, StepSeq::ScaleMajor);
        }
        const double seconds = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
        const double percent = 100.0 * seconds / (blocks * 256.0 / sr);
        check (percent < 0.5, "CHD costs under 0.5 % of one core (a new chord every block, all controls on)", juce::String (percent, 3) + " %");
    }

    // the keyboard (07-12-2026): from Do3 the white keys are the degrees, Do2..La#2 the eleven buttons
    {
        juce::String bad;
        const int keys[] = { 60, 62, 64, 65, 67, 69, 71, 72, 84 };
        const int doMajor[] = { 60, 62, 64, 65, 67, 69, 71, 72, 84 };
        const int reMajor[] = { 62, 64, 66, 67, 69, 71, 73, 74, 86 };
        const int pentaMinor[] = { 60, 63, 65, 67, 70, 72, 75, 72, 84 };    // Do pentatónica menor: do mib fa sol sib, then do mib
        for (size_t i = 0; i < std::size (keys); ++i)
        {
            if (Chd::degreeNote (keys[i], 0, ScaleMajor) != doMajor[i])
                bad << "Do " << keys[i] << " -> " << Chd::degreeNote (keys[i], 0, ScaleMajor) << "  ";
            if (Chd::degreeNote (keys[i], 2, ScaleMajor) != reMajor[i])
                bad << "Re " << keys[i] << " -> " << Chd::degreeNote (keys[i], 2, ScaleMajor) << "  ";
            if (Chd::degreeNote (keys[i], 0, ScalePentaMinor) != pentaMinor[i])
                bad << "penta " << keys[i] << " -> " << Chd::degreeNote (keys[i], 0, ScalePentaMinor) << "  ";
        }
        for (const int silent : { 0, 47, 59, 61, 63, 66, 68, 70, 73 })
            if (Chd::degreeNote (silent, 0, ScaleMajor) >= 0)
                bad << "silent " << silent << " sounds  ";
        check (bad.isEmpty(), "CHD teclado: from Do3 the white keys are the key's degrees (Do3 = I, Do4 = I an octave up), the black keys are silent", bad);
    }
    {
        // feeds the keyboard one event and returns what came out
        Chd::Keyboard kb;
        juce::MidiBuffer in, out;
        const auto send = [&] (int note, bool down, const Chd::Settings& s, bool latch)
        {
            in.clear();
            in.addEvent (down ? juce::MidiMessage::noteOn (1, note, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, note), 0);
            kb.process (in, out, s, latch, 0, ScaleMajor);
            return out.getNumEvents();
        };
        auto s = key;
        juce::String bad;
        // Hold: the button acts while held, the last type wins, letting go returns what was
        if (send (48, true, s, false) != 0) bad << "button sounded  ";
        if (kb.effective (s).type != Chd::TypeMajor || kb.shown.load() != 1) bad << "Mayor not held  ";
        send (49, true, s, false);
        if (kb.effective (s).type != Chd::TypeMinor || kb.shown.load() != 2) bad << "Menor did not win  ";
        send (49, false, s, false);
        if (kb.effective (s).type != Chd::TypeMajor) bad << "back to Mayor failed  ";
        send (55, true, s, false);                                  // Sol2: maj7
        if (! kb.effective (s).extMaj7 || (kb.shown.load() >> (Chd::numTypeButtons + 2) & 1) == 0) bad << "maj7 not held  ";
        send (55, false, s, false);
        send (48, false, s, false);
        if (kb.effective (s).type != Chd::TypeAuto || kb.effective (s).extMaj7 || kb.shown.load() != 0) bad << "not released  ";
        // the degree keys sound their note, the others nothing
        if (send (62, true, s, false) != 1 || out.getFirstEventTime() != 0 || (*out.begin()).getMessage().getNoteNumber() != 62) bad << "Re3 not Re  ";
        if (send (62, false, s, false) != 1) bad << "Re3 off lost  ";
        if (send (61, true, s, false) != 0 || send (61, false, s, false) != 0 || send (40, true, s, false) != 0 || send (40, false, s, false) != 0)
            bad << "a silent key sounded  ";
        check (bad.isEmpty(), "CHD teclado Hold: Do2..La#2 act while held (last type wins), light their buttons, and do not sound", bad);

        // Latch: each press switches; it waits for the parameters (written by the message thread), then follows them
        bad = {};
        kb.reset();
        send (50, true, s, true);                                   // Re2: Sus2
        send (50, false, s, true);
        if (kb.requestType.load() != Chd::TypeSus2 || kb.requestSeq.load() == 0) bad << "no request  ";
        if (kb.effective (s).type != Chd::TypeSus2 || kb.shown.load() != 1 << 2) bad << "not lit while pending  ";
        s.type = Chd::TypeSus2;                                     // as the message thread writes it
        kb.ackSeq.store (kb.requestSeq.load());
        send (60, false, s, true);
        if (kb.requestType.load() != -1 || kb.effective (s).type != Chd::TypeSus2) bad << "ack not taken  ";
        send (50, true, s, true);                                   // again: back to Auto
        send (50, false, s, true);
        if (kb.requestType.load() != Chd::TypeAuto || kb.effective (s).type != Chd::TypeAuto) bad << "second press did not return to Auto  ";
        s.type = Chd::TypeAuto;
        kb.ackSeq.store (kb.requestSeq.load());
        send (58, true, s, true);                                   // La#2: 13 on
        send (58, false, s, true);
        if (! kb.effective (s).ext13 || (kb.requestExtMask.load() & (1 << 5)) == 0 || (kb.requestExtOn.load() & (1 << 5)) == 0) bad << "13 not asked  ";
        check (bad.isEmpty(), "CHD teclado Latch: a press switches the button and stays (asked of the parameters), again returns to Auto", bad);

        // Si2: switches Hold <-> Latch at once (silent), asking the parameter
        bad = {};
        kb.reset();
        s = key;
        if (send (59, true, s, false) != 0 || send (59, false, s, false) != 0) bad << "Si2 sounded  ";
        if (kb.requestLatch.load() != 1 || ! kb.latchNow (false)) bad << "not switched to Latch  ";
        send (51, true, s, false);                                  // Re#2: Sus4, latched although the parameter still says Hold
        send (51, false, s, false);
        if (kb.effective (s).type != Chd::TypeSus4) bad << "Sus4 did not stay  ";
        kb.ackSeq.store (kb.requestSeq.load());                     // the message thread wrote Latch and Sus4
        s.type = Chd::TypeSus4;
        send (60, false, s, true);
        if (kb.requestLatch.load() != -1 || ! kb.latchNow (true)) bad << "ack not taken  ";
        send (59, true, s, true);
        send (59, false, s, true);
        if (kb.requestLatch.load() != 0 || kb.latchNow (true)) bad << "not back to Hold  ";
        check (bad.isEmpty(), "CHD teclado Si2: switches Hold and Latch at once, silent, and asks the parameter", bad);

        // a storm of keys, with CHD switched on and off: nothing hangs, no off without its on
        kb.reset();
        juce::Random rng (77);
        std::array<int, 128> on {}, down {};
        int stray = 0, doubled = 0, hung = 0;
        auto set = key;
        for (int i = 0; i < 20000; ++i)
        {
            if (i % 997 == 0)
                set.on = ! set.on;
            const int n = 36 + rng.nextInt (60);
            const bool d = down[(size_t) n] == 0 ? rng.nextFloat() < 0.7f : rng.nextFloat() < 0.1f;
            if (d) down[(size_t) n] = 1; else down[(size_t) n] = 0;
            send (n, d, set, rng.nextBool());
            for (const auto meta : out)
            {
                const auto m = meta.getMessage();
                const int x = m.getNoteNumber();
                if (m.isNoteOn()) { doubled += on[(size_t) x] > 0; on[(size_t) x] = 1; }
                else if (m.isNoteOff()) { stray += on[(size_t) x] == 0; on[(size_t) x] = 0; }
            }
        }
        for (int n = 0; n < 128; ++n)
            if (down[(size_t) n] != 0)
            {
                send (n, false, set, false);
                for (const auto meta : out)
                    if (meta.getMessage().isNoteOff()) { stray += on[(size_t) meta.getMessage().getNoteNumber()] == 0; on[(size_t) meta.getMessage().getNoteNumber()] = 0; }
            }
        for (const int o : on)
            hung += o;
        check (hung == 0 && stray == 0, "CHD teclado: a storm of keys with CHD switched on and off leaves nothing hung and no stray note-off",
               juce::String (hung) + " hung, " + juce::String (stray) + " stray, " + juce::String (doubled) + " twice (allowed: two keys, one note)");
    }
    // 23-12-2026: the same keys and buttons give the same notes at the same samples whatever the buffer. Before, a button
    // pressed or let go changed the chord held at the start of its block: up to a whole buffer early.
    {
        struct Ev { juce::int64 at; int note; bool on; };
        std::vector<Ev> played;
        juce::Random r { 24 };
        std::array<bool, 128> down {};
        juce::int64 when = 100;
        for (int k = 0; k < 1500; ++k)
        {
            const int n = r.nextFloat() < 0.4f ? 48 + r.nextInt (11) : 60 + r.nextInt (17);
            when += r.nextInt (10) == 0 ? 0 : 1 + r.nextInt (1500);
            played.push_back ({ when, n, ! down[(size_t) n] });
            down[(size_t) n] = ! down[(size_t) n];
        }
        juce::String bad;
        for (const bool latch : { false, true })
            for (const float strum : { 0.0f, 35.0f })
            {
                const auto runIn = [&] (int block)
                {
                    Chd::Keyboard kb;
                    Chd::Player pl;
                    pl.prepare (sr);
                    auto s = key;
                    s.strumMs = strum;
                    std::vector<std::tuple<juce::int64, int, int>> heard;
                    juce::MidiBuffer in, mid, out;
                    size_t next = 0;
                    for (juce::int64 at = 0; at < when + 48000; at += block)
                    {
                        in.clear();
                        for (; next < played.size() && played[next].at < at + block; ++next)
                            in.addEvent (played[next].on ? juce::MidiMessage::noteOn (1, played[next].note, (juce::uint8) 100)
                                                         : juce::MidiMessage::noteOff (1, played[next].note), (int) (played[next].at - at));
                        kb.process (in, mid, s, latch, 0, StepSeq::ScaleMajor);
                        pl.process (mid, out, block, kb.atStart(), 0, StepSeq::ScaleMajor, &kb.changesNow());
                        for (const auto meta : out)
                            if (const auto m = meta.getMessage(); m.isNoteOnOrOff())
                                heard.push_back ({ at + meta.samplePosition, m.isNoteOn() ? 1 : 0, m.getNoteNumber() });
                    }
                    std::sort (heard.begin(), heard.end());
                    return heard;
                };
                const auto small = runIn (32);
                for (const int block : { 64, 256, 512, 37 })
                    if (runIn (block) != small)
                        bad << (latch ? "latch " : "hold ") << strum << " ms at " << block << "  ";
                if (small.size() < 500) bad << "too few notes  ";
            }
        check (bad.isEmpty(), "CHD teclado: the same notes at the same samples with buffers of 32, 37, 64, 256 and 512 (Hold, Latch, Rasgueo)", bad);
    }
    // the keyboard into the player, as in the plug-in: what sounds after each event
    {
        struct Chain
        {
            Chd::Keyboard kb;
            Chd::Player pl;
            juce::MidiBuffer in, mid, out;
            std::array<int, 128> on {};
            int stray = 0, doubled = 0;
            Chain() { pl.prepare (sr); }
            void event (const juce::MidiMessage& m, const Chd::Settings& s, bool latch)
            {
                in.clear();
                in.addEvent (m, 0);
                kb.process (in, mid, s, latch, 0, StepSeq::ScaleMajor);
                pl.process (mid, out, 64, kb.atStart(), 0, StepSeq::ScaleMajor, &kb.changesNow());
                count();
            }
            void idle (const Chd::Settings& s, bool latch, int blocks = 4)
            {
                for (int b = 0; b < blocks; ++b)
                {
                    in.clear();
                    kb.process (in, mid, s, latch, 0, StepSeq::ScaleMajor);
                    pl.process (mid, out, 64, kb.atStart(), 0, StepSeq::ScaleMajor, &kb.changesNow());
                    count();
                }
            }
            void count()
            {
                for (const auto meta : out)
                {
                    const auto m = meta.getMessage();
                    const int x = m.getNoteNumber();
                    if (m.isNoteOn()) { doubled += on[(size_t) x] > 0; on[(size_t) x] = 1; }
                    else if (m.isNoteOff()) { stray += on[(size_t) x] == 0; on[(size_t) x] = 0; }
                }
            }
            std::vector<int> sounding() const
            {
                std::vector<int> v;
                for (int n = 0; n < 128; ++n)
                    if (on[(size_t) n]) v.push_back (n);
                return v;
            }
            static juce::MidiMessage down (int n) { return juce::MidiMessage::noteOn (1, n, (juce::uint8) 100); }
            static juce::MidiMessage up (int n) { return juce::MidiMessage::noteOff (1, n); }
        };
        const auto text = [] (const std::vector<int>& v) { juce::String t; for (int n : v) t << n << " "; return t; };
        const auto pcsOf = [] (const std::vector<int>& v) { std::set<int> p; for (int n : v) p.insert (n % 12); return p; };
        auto s = key;
        juce::String bad;
        // Hold: Do#2 (Menor) with Do3 sounds Do menor; letting go of Do#2 ends it (it does not go back to Do mayor)
        {
            Chain c;
            c.event (Chain::down (49), s, false);
            c.event (Chain::down (60), s, false);
            if (pcsOf (c.sounding()) != std::set<int> { 0, 3, 7 }) bad << "not Do menor: " << text (c.sounding()) << " ";
            c.event (Chain::up (49), s, false);
            c.idle (s, false);
            if (! c.sounding().empty()) bad << "still sounding after letting go of Menor: " << text (c.sounding()) << " ";
            if (c.kb.effective (s).type != Chd::TypeAuto) bad << "type changed ";
            c.event (Chain::up (60), s, false);
            c.idle (s, false);
            if (c.stray + c.doubled != 0 || ! c.sounding().empty()) bad << "stray/doubled after Do3 off ";
            // the same key again plays its own chord (Auto: Do mayor)
            c.event (Chain::down (60), s, false);
            if (pcsOf (c.sounding()) != std::set<int> { 0, 4, 7 }) bad << "Do3 again not Do mayor: " << text (c.sounding()) << " ";
            c.event (Chain::up (60), s, false);
            // the key first, then the button: as before
            c.event (Chain::down (49), s, false);
            c.event (Chain::down (64), s, false);
            c.event (Chain::up (64), s, false);
            c.event (Chain::up (49), s, false);
            c.idle (s, false);
            if (c.stray + c.doubled != 0 || ! c.sounding().empty()) bad << "key-first order left notes ";
            // two types held: letting go of the last ends the chord too (it does not fall to the other)
            c.event (Chain::down (49), s, false);
            c.event (Chain::down (51), s, false);
            c.event (Chain::down (60), s, false);
            if (pcsOf (c.sounding()) != std::set<int> { 0, 5, 7 }) bad << "not Do sus4: " << text (c.sounding()) << " ";
            c.event (Chain::up (51), s, false);
            c.idle (s, false);
            if (! c.sounding().empty()) bad << "sus4 released, still sounding ";
            c.event (Chain::up (60), s, false);
            c.event (Chain::up (49), s, false);
            c.idle (s, false);
            if (c.stray + c.doubled != 0 || ! c.sounding().empty()) bad << "two types left notes ";
        }
        check (bad.isEmpty(), "CHD Hold: letting go of a button ends the chord it shaped (no fall back to Mayor), the type stays, nothing hangs", bad);

        // Octava: the chord moves by octaves, with its bass, and stays in MIDI
        bad = {};
        {
            for (const int oct : { -3, -1, 0, 1, 3 })
            {
                Chain c;
                auto o = key;
                o.octave = oct;
                o.bass = Chd::BassRoot;
                c.event (Chain::down (60), o, false);
                const auto v = c.sounding();
                if (v.empty() || pcsOf (v) != std::set<int> { 0, 4, 7 } || v.front() < 0 || v.back() > 127) bad << oct << ": " << text (v) << " ";
                Chain base;
                base.event (Chain::down (60), key, false);
                if (! v.empty() && ! base.sounding().empty() && v.back() - base.sounding().back() != 12 * oct) bad << oct << " moved " << (v.back() - base.sounding().back()) << " ";
                c.event (Chain::up (60), o, false);
                c.idle (o, false);
                if (! c.sounding().empty() || c.stray != 0) bad << oct << " left notes ";
            }
            // at the top: Do9 (key 120 is Do of the 6th octave from Do3) three octaves up stays under 128
            Chain c;
            auto o = key;
            o.octave = 3;
            o.ext13 = true;
            c.event (Chain::down (120), o, false);
            for (int n : c.sounding()) if (n > 127) bad << "over 127 ";
            if (c.sounding().empty()) bad << "top key silent ";
            c.event (Chain::up (120), o, false);
            c.idle (o, false);
            if (! c.sounding().empty()) bad << "top left notes ";
            // moved while held: the chord follows at once, and still ends clean
            Chain m;
            auto mo = key;
            m.event (Chain::down (62), mo, false);
            const int low = m.sounding().front();
            mo.octave = -1;
            m.idle (mo, false);
            if (m.sounding().empty() || m.sounding().front() != low - 12) bad << "held chord did not move ";
            m.event (Chain::up (62), mo, false);
            m.idle (mo, false);
            if (! m.sounding().empty() || m.stray != 0) bad << "moved chord left notes ";
        }
        check (bad.isEmpty(), "CHD Octava: -3..+3 moves the chord and its bass by octaves (same degree), never past MIDI, follows a held chord", bad);

        // a storm through both: Hold and Latch, octaves, sustain pedal, buttons and keys in any order
        {
            Chain c;
            juce::Random rng (99);
            std::array<int, 128> down {};
            auto set = key;
            bool latch = false;
            for (int i = 0; i < 30000; ++i)
            {
                if (i % 701 == 0) set.octave = rng.nextInt (7) - 3;
                if (i % 1301 == 0) latch = ! latch;
                if (i % 401 == 0) c.event (juce::MidiMessage::controllerEvent (1, 64, rng.nextBool() ? 127 : 0), set, latch);
                const int n = 46 + rng.nextInt (40);
                const bool d = down[(size_t) n] == 0 ? rng.nextFloat() < 0.6f : rng.nextFloat() < 0.15f;
                down[(size_t) n] = d ? 1 : 0;
                c.event (d ? Chain::down (n) : Chain::up (n), set, latch);
                if (rng.nextInt (8) == 0) c.idle (set, latch, 1);
            }
            for (int n = 0; n < 128; ++n)
                if (down[(size_t) n]) c.event (Chain::up (n), set, latch);
            c.idle (set, latch, 2000);
            check (c.sounding().empty() && c.stray == 0, "CHD keyboard + player storm (Hold/Latch, octaves, sustain): nothing hung, no stray note-off",
                   juce::String ((int) c.sounding().size()) + " hung, " + juce::String (c.stray) + " stray, " + juce::String (c.doubled) + " twice");
        }
    }
}

void stepFxChecks (std::shared_ptr<const SampleData> pluck)
{
    // 1. Off, or on with the default (neutral) lanes: the engine's output is the same, bit for bit.
    {
        auto p = defaultsFor (*pluck);
        const auto render = [&] (bool on, int start)
        {
            SynthEngine e;
            e.prepare (sr);
            e.prepareFx (p);
            e.setSample (pluck);
            auto q = p;
            q[P::StepFxOn] = on ? 1.0f : 0.0f;
            q[P::StepFxStart] = (float) start;
            std::vector<float> out;
            juce::AudioBuffer<float> buf (2, 512);
            for (int pos = 0; pos < (int) (2.0 * sr); pos += 512)
            {
                juce::MidiBuffer midi;
                if (pos == 0 || pos == 24576)
                    midi.addEvent (juce::MidiMessage::noteOn (1, pos == 0 ? 57 : 64, 1.0f), 0);
                if (pos == 48640)
                    midi.addEvent (juce::MidiMessage::noteOff (1, 57), 0);
                e.setTransport (pos > 10000, pos * 2.0 / sr);
                e.process (buf, midi, q, 120.0);
                out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512);
                out.insert (out.end(), buf.getReadPointer (1), buf.getReadPointer (1) + 512);
            }
            return out;
        };
        const auto off = render (false, 0);
        bool same = true;
        for (int start = 0; start < 3; ++start)
            same = same && render (true, start) == off;
        check (same, "STEP FX on with its default lanes = off, bit for bit (the three Inicio)", "");
    }

    // 2. Each effect does what it says, and its neutral step is the signal itself.
    {
        StepFx::Pattern neutral;
        neutral.lane[0].target = StepFx::Off;
        neutral.lane[1].target = StepFx::Off;
        const auto dry = runStepFx (neutral, StepFx::Free, 1.0, false, 120.0);
        for (int t = 1; t < StepFx::numTargets; ++t)
        {
            StepFx::Pattern pn;
            pn.lane[1].target = StepFx::Off;
            pn.lane[0].target = t;
            pn.neutralise (0);
            pn.lane[2].target = t;          // two lanes of the same effect, both neutral
            pn.neutralise (2);
            const auto got = runStepFx (pn, StepFx::Free, 1.0, false, 120.0);
            check (got.left == dry.left && got.right == dry.right,
                   ("STEP FX neutral step = the signal itself: " + juce::String::fromUTF8 (StepFx::targetName (t))).toRawUTF8(), "");
        }
        const double dryRms = rmsOf (dry.left, 4800, 48000);
        const auto oneStep = [&] (int target, float v)
        {
            StepFx::Pattern pt;
            pt.lane[1].target = StepFx::Off;
            pt.lane[0].target = target;
            pt.lane[0].value.fill (v);
            return runStepFx (pt, StepFx::Free, 1.0, false, 120.0);
        };
        const auto lp = oneStep (StepFx::LowPass, 0.2f);        // 79 Hz
        check (rmsOf (lp.left, 4800, 48000) < 0.5 * dryRms, "STEP FX Paso bajo low takes the 220 Hz tone down",
               juce::String (juce::Decibels::gainToDecibels (rmsOf (lp.left, 4800, 48000) / dryRms), 1) + " dB");
        const auto hp = oneStep (StepFx::HighPass, 0.7f);       // 2.5 kHz
        check (rmsOf (hp.left, 4800, 48000) < 0.5 * dryRms, "STEP FX Paso alto high takes the tone down",
               juce::String (juce::Decibels::gainToDecibels (rmsOf (hp.left, 4800, 48000) / dryRms), 1) + " dB");
        const auto vol = oneStep (StepFx::Volume, 0.5f);
        check (std::abs (rmsOf (vol.left, 4800, 48000) / dryRms - 0.5) < 0.01, "STEP FX Volumen 0.5 = half", "");
        const auto pan = oneStep (StepFx::Pan, 0.0f);
        check (rmsOf (pan.right, 4800, 48000) < 1.0e-6 && std::abs (rmsOf (pan.left, 4800, 48000) / dryRms - 1.0) < 0.01,
               "STEP FX Panorama all left: right silent, left untouched", "");
        const auto drive = oneStep (StepFx::Drive, 1.0f);
        double diff = 0.0;
        for (int i = 4800; i < 48000; ++i)
            diff += std::abs (drive.left[(size_t) i] - dry.left[(size_t) i]);
        check (diff / 43200.0 > 0.02, "STEP FX Distorsión changes the wave", juce::String (diff / 43200.0, 4));
        const auto delay = oneStep (StepFx::DelaySend, 1.0f);
        // the echo: a dotted eighth at 120 = 375 ms; energy added after the first repeat
        check (rmsOf (minus (delay.left, dry.left), 20000, 48000) > 0.3 * dryRms && rmsOf (minus (delay.left, dry.left), 600, 17000) < 1.0e-6,
               "STEP FX Delay: its repeats come after 375 ms (a dotted eighth at 120)",
               juce::String (juce::Decibels::gainToDecibels (rmsOf (minus (delay.left, dry.left), 20000, 48000) / dryRms), 1) + " dB");
        const auto verb = oneStep (StepFx::ReverbSend, 1.0f);
        check (rmsOf (minus (verb.left, dry.left), 9600, 48000) > 0.2 * dryRms, "STEP FX Reverb adds its tail",
               juce::String (juce::Decibels::gainToDecibels (rmsOf (minus (verb.left, dry.left), 9600, 48000) / dryRms), 1) + " dB");
        // Tono +12: the 220 Hz tone comes out at 440
        StepFx::Pattern pp;
        pp.lane[1].target = StepFx::Off;
        pp.lane[0].target = StepFx::Pitch;
        pp.lane[0].value.fill (1.0f);
        // (200 Hz: the shifter's two taps, 25 ms apart, are in phase on it; on a pure tone some pitches are not)
        const auto up = runStepFx (pp, StepFx::Free, 1.0, false, 120.0, {}, 512, 200.0f);
        check (std::abs (peakHz (up.left, 0.3) - 400.0f) < 6.0f, "STEP FX Tono +12 st: 200 Hz comes out at 400",
               juce::String (peakHz (up.left, 0.3), 1) + " Hz");

        // 07-12-2026: the processors of Logic's Step FX that were missing
        const auto ratio = [&] (const StepFxRun& o) { return rmsOf (o.left, 4800, 48000) / dryRms; };
        const auto dB = [] (double r) { return juce::String (juce::Decibels::gainToDecibels (r), 1) + " dB"; };
        const float at220 = std::log (220.0f / 20.0f) / std::log (1000.0f);
        const auto bpOn = oneStep (StepFx::BandPass, at220), bpOff = oneStep (StepFx::BandPass, 0.7f);
        check (ratio (bpOn) > 0.8 && ratio (bpOff) < 0.3, "STEP FX Paso banda: keeps its band (220 Hz), takes the rest down",
               dB (ratio (bpOn)) + " / " + dB (ratio (bpOff)));
        const auto notch = oneStep (StepFx::Notch, at220);
        check (ratio (notch) < 0.3, "STEP FX Muesca at 220 Hz takes the tone out", dB (ratio (notch)));
        const auto peak = oneStep (StepFx::Peak, at220);
        check (ratio (peak) > 2.4 && ratio (peak) < 3.3, "STEP FX Pico at 220 Hz: about +9 dB", dB (ratio (peak)));
        const float comb220 = std::log (220.0f / 40.0f) / std::log (100.0f);
        const auto combIn = oneStep (StepFx::Comb, comb220), combOut = oneStep (StepFx::Comb, 0.30f);
        check (ratio (combIn) > 0.8 && ratio (combIn) < 1.25 && ratio (combOut) < 0.3,
               "STEP FX Peine: tuned to the tone keeps its level, out of tune takes it down", dB (ratio (combIn)) + " / " + dB (ratio (combOut)));
        const auto ring = oneStep (StepFx::Ring, 0.5f);         // a 300 Hz sine: 80 and 520 Hz
        check (std::abs (peakHz (ring.left, 0.3) - 220.0f) > 40.0f && ratio (ring) < 1.0, "STEP FX Anillo moves the tone away from 220 Hz",
               juce::String (peakHz (ring.left, 0.3), 1) + " Hz");
        for (const int t : { (int) StepFx::Bitcrush, (int) StepFx::Downsample, (int) StepFx::Chorus, (int) StepFx::Flanger, (int) StepFx::Exciter,
                             (int) StepFx::Phaser, (int) StepFx::Formant })
        {
            const auto got = oneStep (t, 1.0f);
            double d = 0.0;
            for (int i = 4800; i < 48000; ++i)
                d += std::abs (got.left[(size_t) i] - dry.left[(size_t) i]);
            check (d / 43200.0 > 0.005 && ratio (got) < 2.0,
                   ("STEP FX " + juce::String::fromUTF8 (StepFx::targetName (t)) + " changes the sound, without a jump in level").toRawUTF8(),
                   juce::String (d / 43200.0, 4) + ", " + dB (ratio (got)));
        }
    }

    // 2b. 07-12-2026, the user's list: Repetidor, Reverse, Frenado, Congelar, Media vel., Anchura and the two echoes.
    {
        StepFx::Pattern neutral;
        neutral.lane[0].target = StepFx::Off;
        neutral.lane[1].target = StepFx::Off;
        const auto dry = runStepFx (neutral, StepFx::Free, 1.0, false, 120.0);
        const double dryRms = rmsOf (dry.left, 4800, 48000);
        const auto quarter = [&] (int target, float v, int rate = 2)
        {
            StepFx::Pattern pt;
            pt.lane[1].target = StepFx::Off;
            pt.lane[0].target = target;
            pt.lane[0].rate = rate;             // 1/4: a step of 24000 samples at 120
            pt.lane[0].value.fill (v);
            return runStepFx (pt, StepFx::Free, 1.0, false, 120.0);
        };
        const auto segDiff = [] (const std::vector<float>& a, int from, const std::vector<float>& b, int bFrom, int n, int dir = 1)
        {
            double s = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double d = a[(size_t) (from + i)] - b[(size_t) (bFrom + dir * i)];
                s += d * d;
            }
            return std::sqrt (s / n);
        };
        // Repetidor at 1/16 (6000 samples): the first sixteenth of the step again and again
        const auto rep = quarter (StepFx::Repeat, 0.3f);
        check (segDiff (rep.left, 6400, rep.left, 400, 5200) < 0.02 * dryRms && segDiff (rep.left, 12400, dry.left, 12400, 5200) > 0.3 * dryRms,
               "STEP FX Repetidor 1/16: the step's first sixteenth over and over", juce::String (segDiff (rep.left, 6400, rep.left, 400, 5200) / dryRms, 4));
        // Reverse: the second step plays the first one back to front
        const auto rev = quarter (StepFx::Reverse, 1.0f);
        check (segDiff (rev.left, 24000 + 300, dry.left, 24000 - 1 - 300, 20000, -1) < 0.02 * dryRms,
               "STEP FX Reverse: a step is the one before it, back to front", juce::String (segDiff (rev.left, 24300, dry.left, 23699, 20000, -1) / dryRms, 4));
        // Frenado: by the end of the step the tape has nearly stopped (little movement from sample to sample)
        const auto tape = quarter (StepFx::TapeStop, 1.0f);
        double moveEnd = 0.0, moveDry = 0.0;
        for (int i = 45000; i < 47500; ++i)
        {
            moveEnd += std::abs (tape.left[(size_t) i] - tape.left[(size_t) i - 1]);
            moveDry += std::abs (dry.left[(size_t) i] - dry.left[(size_t) i - 1]);
        }
        check (moveEnd < 0.25 * moveDry && rmsOf (tape.left, 25000, 30000) > 0.5 * dryRms, "STEP FX Frenado: the tape slows to a stop by the step's end",
               juce::String (moveEnd / moveDry, 3));
        // Congelar: the window before the step, looped (90 ms) at its level
        const auto frz = quarter (StepFx::Freeze, 1.0f);
        const int loop = (int) (0.09 * sr);
        check (segDiff (frz.left, 30000, frz.left, 30000 + loop, 8000) < 0.02 * dryRms && rmsOf (frz.left, 26000, 46000) > 0.6 * dryRms
                   && rmsOf (frz.left, 26000, 46000) < 1.4 * dryRms,
               "STEP FX Congelar: holds a 90 ms window, at its level", juce::String (rmsOf (frz.left, 26000, 46000) / dryRms, 3));
        // Media vel.: a step of 1/1 (2 s): the 220 Hz tone comes out an octave down
        const auto half = quarter (StepFx::HalfSpeed, 1.0f, 0);
        check (std::abs (peakHz (half.left, 0.4) - 110.0f) < 4.0f, "STEP FX Media vel.: 220 Hz comes out at 110", juce::String (peakHz (half.left, 0.4), 1) + " Hz");
        // Anchura: a signal all side (left = -right) is silent at 0 (mono) and louder at the top
        {
            const auto sideRun = [] (float v)
            {
                StepFx::Processor fxp;
                fxp.prepare (sr);
                StepFx::Pattern pw;
                pw.lane[1].target = StepFx::Off;
                pw.lane[0].target = StepFx::Width;
                pw.lane[0].value.fill (v);
                std::vector<float> l (24000), r (24000);
                for (int i = 0; i < 24000; ++i)
                {
                    l[(size_t) i] = 0.3f * std::sin (6.2831853f * 220.0f * (float) i / (float) sr);
                    r[(size_t) i] = -l[(size_t) i];
                }
                for (int pos = 0; pos < 24000; pos += 512)
                    fxp.process (l.data() + pos, r.data() + pos, std::min (512, 24000 - pos), true, StepFx::Free, StepFx::Clock(), pw);
                return rmsOf (l, 2400, 24000);
            };
            const double mono = sideRun (0.0f), wide = sideRun (1.0f), same = sideRun (0.5f);
            check (mono < 1.0e-4 && wide > 2.3 * same, "STEP FX Anchura: 0 is mono, the top widens the sides 2.5 times", juce::String (wide / same, 2));
        }
        // Eco tiempo at 1/8 (250 ms = 12000 samples): nothing before, its echo after
        const auto echo = quarter (StepFx::EchoTime, 4.5f / 9.0f, 5);
        check (rmsOf (minus (echo.left, dry.left), 600, 11800) < 1.0e-6 && rmsOf (minus (echo.left, dry.left), 12400, 48000) > 0.3 * dryRms,
               "STEP FX Eco tiempo 1/8: the echo comes 250 ms later", "");
        // Eco realim.: more feedback, more repeats piling up while the step lasts (a step of 1/1 = 2 s)
        const auto tail = [&] (float v)
        {
            StepFx::Pattern pt;
            pt.lane[1].target = StepFx::Off;
            pt.lane[0].target = StepFx::EchoFeedback;
            pt.lane[0].rate = 0;
            pt.lane[0].value.fill (v);
            // (200 Hz: 75 whole cycles in the 375 ms echo, so the repeats add up instead of cancelling)
            const auto o = runStepFx (pt, StepFx::Free, 2.0, false, 120.0, {}, 512, 200.0f);
            const auto d = runStepFx (neutral, StepFx::Free, 2.0, false, 120.0, {}, 512, 200.0f);
            return rmsOf (minus (o.left, d.left), 60000, 72000);
        };
        const double longTail = tail (1.0f), shortTail = tail (0.2f);
        check (longTail > 1.5 * shortTail, "STEP FX Eco realim.: more feedback, longer tails", juce::String (longTail / std::max (1.0e-9, shortTail), 2));
        // each one keeps its level in reason (no jump of more than 6 dB)
        for (const int t : { (int) StepFx::Repeat, (int) StepFx::Reverse, (int) StepFx::TapeStop, (int) StepFx::Freeze, (int) StepFx::HalfSpeed,
                             (int) StepFx::EchoTime, (int) StepFx::EchoFeedback })
        {
            const double lvl = rmsOf (quarter (t, 1.0f, 5).left, 4800, 48000) / dryRms;
            check (lvl < 2.0 && lvl > 0.2, ("STEP FX " + juce::String::fromUTF8 (StepFx::targetName (t)) + ": its level in reason").toRawUTF8(),
                   juce::String (juce::Decibels::gainToDecibels (lvl), 1) + " dB");
        }
    }

    // 08-12-2026: the Repetidor without clicks. A clean tone (bass and middle, no noise) through steps that repeat and
    // steps that do not, every slice size, the steps' values changing: the output's sharpest bend (second difference)
    // against the dry tone's. A click is a bend many times the tone's own.
    {
        const auto sharpest = [] (const std::vector<float>& x, int from)
        {
            double m = 0.0;
            for (size_t i = (size_t) from + 2; i < x.size(); ++i)
                m = std::max (m, (double) std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
            return m;
        };
        double worst = 0.0;
        juce::String where;
        for (const double bpm : { 90.0, 128.0, 174.0 })
          for (const int block : { 64, 256, 1000 })
            for (const int pattern : { 0, 1, 2, 3 })
            {
                StepFx::Pattern pt;
                pt.lane[1].target = StepFx::Off;
                pt.lane[0].target = StepFx::Repeat;
                pt.lane[0].rate = 5;                 // 1/16 steps
                for (int k = 0; k < StepFx::maxSteps; ++k)
                    pt.lane[0].value[(size_t) k] = pattern == 0 ? (k % 2 == 0 ? 0.0f : 0.9f)            // on, off
                                                 : pattern == 1 ? (float) (k % 6) / 5.0f                 // every slice, and off
                                 : pattern == 2 ? (k % 4 == 3 ? 0.0f : 0.15f + 0.2f * (float) (k % 4))
                                                : (k % 3 == 0 ? 0.0f : 0.95f);
                StepFx::Processor fxp;
                fxp.prepare (sr);
                const int total = (int) (3.0 * sr);
                std::vector<float> l ((size_t) total), r ((size_t) total), dry ((size_t) total);
                for (int i = 0; i < total; ++i)
                {
                    const float t = (float) i / (float) sr;
                    dry[(size_t) i] = l[(size_t) i] = r[(size_t) i] = 0.4f * std::sin (6.2831853f * 55.0f * t) + 0.2f * std::sin (6.2831853f * 330.0f * t);
                }
                for (int pos = 0; pos < total; pos += block)
                {
                    const int n = std::min (block, total - pos);
                    StepFx::Clock clock;
                    clock.playing = pattern != 3;                   // 3: Libre, its own clock
                    clock.ppq = clock.playing ? pos * bpm / 60.0 / sr : -1.0;
                    clock.bpm = bpm;
                    fxp.process (l.data() + pos, r.data() + pos, n, true, pattern == 3 ? StepFx::Free : StepFx::Transport, clock, pt, 1.0f, 1.0f);
                }
                const double ratio = sharpest (l, 2000) / sharpest (dry, 2000);
                if (std::getenv ("REP_DIAG") != nullptr && ratio > 4.0)
                {
                    const double lim = 4.0 * sharpest (dry, 2000);
                    int shownN = 0;
                    for (size_t i = 2002; i < l.size() && shownN < 12; ++i)
                        if (std::abs (l[i] - 2.0f * l[i - 1] + l[i - 2]) > lim)
                        {
                            const double step = (double) i * bpm / 60.0 / sr * 4.0;
                            std::printf ("  bpm %.0f pat %d i %d step %.3f (value %.2f) jump %.4f\n", bpm, pattern, (int) i, step,
                                         pt.lane[0].value[(size_t) ((int) step % 16)], l[i] - l[i - 1]);
                            ++shownN;
                            i += 200;
                        }
                }
                if (ratio > worst)
                {
                    worst = ratio;
                    where = juce::String (bpm, 0) + " BPM, bloque " + juce::String (block) + juce::String (", patrón ") + juce::String (pattern);
                }
            }
        check (worst < 4.0, "STEP FX Repetidor: no clicks at its repeats, its starts and its ends (sharpest bend vs the tone's)",
               juce::String (worst, 1) + " x (" + where + ")");
    }

    // 2c. 07-12-2026, the modulator: Swing, Duración, the envelope (Ataque, Caída), Ligado, the operations and the XY pad.
    {
        StepFx::Pattern gate;
        gate.lane[1].target = StepFx::Off;
        gate.lane[0].target = StepFx::Volume;
        for (int i = 0; i < StepFx::maxSteps; ++i)
            gate.lane[0].value[(size_t) i] = (i % 2 == 0) ? 1.0f : 0.0f;
        // Swing at the top: the second sixteenth starts at 1.5 (9000 samples) and lasts half (to 12000)
        auto swung = gate;
        swung.lane[0].swing = 1.0f;
        const auto sw = runStepFx (swung, StepFx::Free, 1.0, false, 120.0);
        check (rmsOf (sw.left, 6300, 8600) > 0.1 && rmsOf (sw.left, 9800, 11800) < 1.0e-4 && rmsOf (sw.left, 12800, 14800) > 0.1,
               "STEP FX Swing: the second step starts three quarters of the way, 75 %", "");
        // Duración 0.5 on silent steps: the first half shut, the second open (neutral)
        StepFx::Pattern shut;
        shut.lane[1].target = StepFx::Off;
        shut.lane[0].target = StepFx::Volume;
        shut.lane[0].value.fill (0.0f);
        auto halfGate = shut;
        halfGate.lane[0].gate.fill (0.5f);
        const auto hg = runStepFx (halfGate, StepFx::Free, 1.0, false, 120.0);
        check (rmsOf (hg.left, 700, 2800) < 1.0e-4 && rmsOf (hg.left, 3700, 5800) > 0.1, "STEP FX Duración 0.5: the step acts on its first half", "");
        // Ataque all the step: the cut comes in gradually (the start louder than the end)
        auto att = shut;
        att.lane[0].attack = 1.0f;
        att.lane[0].rate = 2;
        const auto at = runStepFx (att, StepFx::Free, 1.0, false, 120.0);
        check (rmsOf (at.left, 1000, 5000) > 3.0 * rmsOf (at.left, 19000, 23000) && rmsOf (at.left, 19000, 23000) > 1.0e-3,
               "STEP FX Ataque: the effect comes in through the step", "");
        // Mantener half, Caída the rest: the cut goes away through the second half
        auto rel = shut;
        rel.lane[0].hold = 0.5f;
        rel.lane[0].release = 0.5f;
        rel.lane[0].rate = 2;
        const auto re = runStepFx (rel, StepFx::Free, 1.0, false, 120.0);
        check (rmsOf (re.left, 1000, 11000) < 1.0e-4 && rmsOf (re.left, 20000, 23500) > 3.0 * rmsOf (re.left, 12500, 15000),
               "STEP FX Mantener and Caída: the effect holds, then goes back to neutral", "");
        // Ligado: a silent step tied to an open one slides open through the step
        auto tied = gate;
        for (int i = 0; i < StepFx::maxSteps; ++i)
            tied.lane[0].value[(size_t) i] = (i % 2 == 0) ? 0.0f : 1.0f;
        tied.lane[0].tie[0] = 1;
        tied.lane[0].rate = 2;
        const auto ti = runStepFx (tied, StepFx::Free, 1.0, false, 120.0);
        check (rmsOf (ti.left, 16000, 23500) > 3.0 * rmsOf (ti.left, 500, 6000), "STEP FX Ligado: the step slides to the next one's value", "");
        // the operations
        StepFx::Pattern ops;
        ops.lane[0].length = 4;
        ops.lane[0].value[0] = 0.1f; ops.lane[0].value[1] = 0.2f; ops.lane[0].value[2] = 0.3f; ops.lane[0].value[3] = 0.9f;
        ops.lane[0].gate[1] = 0.5f;
        ops.lane[0].tie[0] = 1;
        auto r = ops;
        StepFx::reverse (r, 0);
        auto sh = ops;
        StepFx::shift (sh, 0, 1);
        auto du = ops;
        StepFx::duplicate (du, 0);
        auto inv = ops;
        StepFx::invert (inv, 0);
        check (r.lane[0].value[0] == 0.9f && r.lane[0].gate[2] == 0.5f && r.lane[0].tie[2] == 1 && r.lane[0].value[4] == ops.lane[0].value[4]
                   && sh.lane[0].value[0] == 0.9f && sh.lane[0].value[1] == 0.1f && sh.lane[0].tie[1] == 1
                   && du.lane[0].length == 8 && du.lane[0].value[5] == 0.2f && du.lane[0].gate[5] == 0.5f
                   && std::abs (inv.lane[0].value[0] - 0.9f) < 1.0e-6f && std::abs (inv.lane[0].value[3] - 0.1f) < 1.0e-6f,
               "STEP FX operations: reverse, shift, double and invert move values, Duración and Ligado together", "");
        // the XY pad: Mezcla at the bottom = dry; Profundidad 1 at the left = nothing
        StepFx::Pattern neutral;
        neutral.lane[0].target = StepFx::Off;
        neutral.lane[1].target = StepFx::Off;
        const auto dry = runStepFx (neutral, StepFx::Free, 1.0, false, 120.0);
        auto mixed = gate;
        mixed.xy = { StepFx::XyNone, StepFx::XyNone, StepFx::XyMix, StepFx::XyNone };
        const auto mx0 = runStepFx (mixed, StepFx::Free, 1.0, false, 120.0, {}, 512, 220.0f, true, 1.0f, 0.0f);
        const auto mx1 = runStepFx (mixed, StepFx::Free, 1.0, false, 120.0, {}, 512, 220.0f, true, 1.0f, 1.0f);
        check (largestDifference (mx0.left, dry.left) < 1.0e-3 && mx1.left == runStepFx (gate, StepFx::Free, 1.0, false, 120.0).left,
               "STEP FX XY Mezcla: at the bottom dry, at the top as drawn", juce::String (largestDifference (mx0.left, dry.left), 5));
        auto deep = gate;
        deep.xy = { StepFx::XyDepth1, StepFx::XyNone, StepFx::XyNone, StepFx::XyNone };
        check (runStepFx (deep, StepFx::Free, 1.0, false, 120.0, {}, 512, 220.0f, true, 0.0f, 1.0f).left == dry.left,
               "STEP FX XY Profundidad 1 at the left = nothing", "");
        // saved and read back with the modulator and the pad; untouched lanes keep the old text
        auto full = swung;
        full.lane[0].attack = 0.25f;
        full.lane[0].hold = 0.5f;
        full.lane[0].release = 0.125f;
        full.lane[0].gate[3] = 0.5f;
        full.lane[0].tie[5] = 1;
        full.xy = { StepFx::XyMix, StepFx::XySwing2, StepFx::XyDepth3, StepFx::XyGlide1 };
        check (StepFx::Pattern::fromString (full.toString()) == full && ! StepFx::Pattern().toString().contains (";")
                   && ! StepFx::Pattern().toString().contains ("xy"),
               "STEP FX the modulator and the XY pad saved and read back; untouched, the text as before", "");
    }

    // 3. Where the steps start. A gate (volume 1, 0, 1, 0...) at 1/16 = 125 ms at 120.
    {
        StepFx::Pattern gate;
        gate.lane[1].target = StepFx::Off;
        gate.lane[0].target = StepFx::Volume;
        for (int i = 0; i < StepFx::maxSteps; ++i)
            gate.lane[0].value[(size_t) i] = (i % 2 == 0) ? 1.0f : 0.0f;
        // Transporte: step 1 (silent) from 125 ms to 250 ms of the song; with a song start of 0 at sample 0
        const auto tr = runStepFx (gate, StepFx::Transport, 1.0, true, 120.0);
        const bool silentSecond = rmsOf (tr.left, 7200, 11600) < 1.0e-4 && rmsOf (tr.left, 600, 5600) > 0.1;
        check (silentSecond, "STEP FX Transporte: the second 1/16 of the bar is the gate's silence", "");
        // Cada nota: a note at 0.3 s restarts the steps: 0.3–0.425 s open, 0.425–0.55 s shut
        const int note = (int) (0.3 * sr);
        const auto en = runStepFx (gate, StepFx::EachNote, 1.0, false, 120.0, { note });
        check (rmsOf (en.left, note + 300, note + 5600) > 0.1 && rmsOf (en.left, note + 7200, note + 11600) < 1.0e-4,
               "STEP FX Cada nota: the steps start again at the note", "");
        // the restart lands on its sample whatever the block size
        const auto en64 = runStepFx (gate, StepFx::EachNote, 1.0, false, 120.0, { note }, 64);
        const auto en1000 = runStepFx (gate, StepFx::EachNote, 1.0, false, 120.0, { note }, 1000);
        check (differing (en64.left, en.left) == 0 && differing (en1000.left, en.left) == 0, "STEP FX Cada nota is the same at any block size", "");
        // Libre ignores the note and the song: its own clock from when it was turned on
        const auto fr = runStepFx (gate, StepFx::Free, 1.0, true, 120.0, { note });
        const auto tr2 = runStepFx (gate, StepFx::Transport, 1.0, false, 120.0);
        check (fr.left == tr2.left && largestDifference (fr.left, tr.left) < 1.0e-2, "STEP FX Libre = Transporte from 0 (a step edge may land a sample apart); Transporte stopped = Libre", juce::String (largestDifference (fr.left, tr.left), 5));
        // Longitud: 3 steps: step 3 (index 2, open) then back to step 0 (open), step 1 shut
        StepFx::Pattern three = gate;
        three.lane[0].length = 3;
        const auto th = runStepFx (three, StepFx::Free, 1.0, false, 120.0);
        check (rmsOf (th.left, 12600, 17600) > 0.1 && rmsOf (th.left, 18600, 23600) > 0.1 && rmsOf (th.left, 25200, 29600) < 1.0e-4,
               "STEP FX Longitud 3: the lane comes back after three steps", "");
        // Ritmo 1/8: the silence is the second eighth (250–500 ms)
        StepFx::Pattern eighth = gate;
        eighth.lane[0].rate = 3;
        const auto ei = runStepFx (eighth, StepFx::Free, 1.0, false, 120.0);
        check (rmsOf (ei.left, 13200, 23600) < 1.0e-4 && rmsOf (ei.left, 600, 11000) > 0.1, "STEP FX Ritmo 1/8 doubles the step", "");
        // Deslizar 0: a step's change is short (no click) but quick: 5 ms after the edge it is shut
        check (std::abs (tr.left[(size_t) 6000 + 720]) < 1.0e-3 && rmsOf (tr.left, 5990, 6010) > 0.0,
               "STEP FX the gate's edge is smoothed (2 ms) and done in 15 ms", "");
        // the playhead
        check (tr.shown.size() > 10 && tr.shown[(size_t) (11000 / 512)] == 1, "STEP FX shows the step playing",
               juce::String (tr.shown[(size_t) (11000 / 512)]));
        // Profundidad 0: nothing happens
        StepFx::Pattern none = gate;
        none.lane[0].depth = 0.0f;
        StepFx::Pattern neutral;
        neutral.lane[0].target = StepFx::Off;
        neutral.lane[1].target = StepFx::Off;
        check (runStepFx (none, StepFx::Free, 1.0, false, 120.0).left == runStepFx (neutral, StepFx::Free, 1.0, false, 120.0).left,
               "STEP FX Profundidad 0 = nothing", "");
    }

    // 4. Text round trip, and a bad text gives the default.
    {
        StepFx::Pattern a;
        juce::Random rng (3);
        a.lane[2].target = StepFx::Pitch;
        a.lane[2].length = 7;
        a.lane[2].rate = 6;
        a.lane[2].depth = 0.5f;
        a.lane[2].glide = 0.25f;
        for (int k = 0; k < 3; ++k)
            StepFx::generate (a, k, rng);
        for (auto& l : a.lane)
            for (auto& v : l.value)
                v = std::round (v * 1000.0f) / 1000.0f;
        check (StepFx::Pattern::fromString (a.toString()) == a, "STEP FX lanes saved and read back the same", "");
        check (StepFx::Pattern::fromString ("rubbish") == StepFx::Pattern(), "STEP FX a bad text gives the default lanes", "");
    }

    // 5. Its cost: three busy lanes (filter, delay, reverb) and the shifter.
    {
        StepFx::Pattern busy;
        juce::Random rng (5);
        busy.lane[0].target = StepFx::LowPass;
        busy.lane[1].target = StepFx::ReverbSend;
        busy.lane[2].target = StepFx::Pitch;
        for (int k = 0; k < 3; ++k)
            StepFx::generate (busy, k, rng);
        busy.lane[1].value.fill (0.6f);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        runStepFx (busy, StepFx::Free, 10.0, false, 120.0);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        StepFx::Pattern delayed = busy;
        delayed.lane[1].target = StepFx::DelaySend;
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        runStepFx (delayed, StepFx::Free, 10.0, false, 120.0);
        const double ms2 = juce::Time::getMillisecondCounterHiRes() - t1;
        // (the run also makes the test signal: an upper bound)
        check (std::max (ms, ms2) / 10000.0 * 100.0 < 5.0, "STEP FX three busy lanes cost little",
               juce::String (std::max (ms, ms2) / 100.0, 2) + " % of one core");
    }
}
} // namespace

int main()
{
    SynthEngine::fixedGridForTests = std::getenv ("SIN_REJILLA") == nullptr;   // SIN_REJILLA: the old control grid, for comparisons
    juce::ScopedJuceInitialiser_GUI init;
    if (std::getenv ("SOLO_CHD") != nullptr)      // only CHD's checks (quick)
    {
        chdChecks();
        std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "SOME CHECKS FAILED", failures);
        return failures == 0 ? 0 : 1;
    }

    // --- Pluck (A3 = 220 Hz = MIDI 57) -------------------------------------
    const auto pluckAudio = makePluck (220.0f, 2.0);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    std::shared_ptr<const SampleData> pluck = SampleAnalysis::analyse (pluckAudio, sr, "pluck", false);
    if (std::getenv ("SOLO_STEPFX") != nullptr)   // only STEP FX's checks (quick)
    {
        stepFxChecks (pluck);
        std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "SOME CHECKS FAILED", failures);
        return failures == 0 ? 0 : 1;
    }
    const auto analysisMs = juce::Time::getMillisecondCounterHiRes() - t0;
    const auto& d = pluck->detected;

    std::printf ("Pluck: root %.2f  A %.1f ms  curve %.2f  D %.0f ms  S %.2f  fade %.1f dB/s  R %.0f ms\n"
                 "       onset %.0f  peak %.0f  knee %.0f  sustainPos %.0f  (analysis %.0f ms)\n",
                 pluck->rootMidi, d.attack * 1000, d.curve, d.decay * 1000, d.sustain, d.fadeDbPerSec, d.release * 1000,
                 pluck->onset, pluck->peak, pluck->knee, pluck->sustainPos, analysisMs);

    check (pluck->pitched && std::abs (pluck->rootMidi - 57.0f) < 0.1f, "pluck root note A3 (57)", juce::String (pluck->rootMidi, 2));
    check (pluck->nearestC() == 60, "nearest C of A3 is C3 (60)", juce::String (pluck->nearestC()));
    check (d.attack < 0.01f, "pluck attack detected under 10 ms", juce::String (d.attack * 1000.0f, 1) + " ms");

    for (const auto* src : { &pluck->early, &pluck->late })
    {
        auto bufRms = [] (const juce::AudioBuffer<float>& b)
        {
            double s = 0.0;
            for (int i = 0; i < b.getNumSamples(); ++i)
                s += (double) b.getSample (0, i) * b.getSample (0, i);
            return std::sqrt (s / std::max (1, b.getNumSamples()));
        };
        double raw = 0.0;
        for (int i = (int) src->start; i < (int) src->end; ++i)
            raw += (double) pluck->audio.getSample (0, i) * pluck->audio.getSample (0, i);
        raw = std::sqrt (raw / std::max (1.0, src->end - src->start));
        std::printf ("  source %.3f-%.3f s: raw %.4f loop %.4f freeze %.4f model %.3f env %.3f (peakRms %.4f)\n",
                     src->start / sr, src->end / sr, raw, bufRms (src->loop), bufRms (src->freeze), src->model, src->env, pluck->peakRms);
    }

    auto p = defaultsFor (*pluck);
    p[P::Engine] = (float) P::EngineReenvelope;
    for (const int mode : { P::SustainLoop, P::SustainGranular, P::SustainFreeze })
    {
        p[P::SustainMode] = (float) mode;
        const auto y = play (pluck, p, SynthEngine::rootKey, 2.0, 2.0);
        const double until = pluck->sustainPos / sr - pluck->onset / sr;
        const double snr = snrAgainstOriginal (y, *pluck, until);
        check (snr > 25.0, "untouched knobs = original (before sustain zone)",
               "mode " + juce::String (mode) + ": SNR " + juce::String (snr, 1) + " dB over " + juce::String (until, 2) + " s");
    }

    // Engine A: what it must guarantee.
    {
        auto q = p;
        q[P::Engine] = (float) P::EngineRebuild;

        const auto same = play (pluck, q, SynthEngine::rootKey, 2.0, 2.0);
        const double snr = snrAgainstOriginal (same, *pluck, pluck->sustainPos / sr - pluck->onset / sr);
        check (snr > 60.0, "engine A untouched = the sample itself", "SNR " + juce::String (snr, 1) + " dB");

        q[P::SustainType] = (float) P::SustainHold;
        q[P::AmpS] = 0.7f;
        q[P::AmpR] = 200.0f;
        const auto held = play (pluck, q, SynthEngine::rootKey, 4.0, 4.6);
        const double a = rms (held, 1.0, 1.5), b = rms (held, 3.4, 3.9);
        const double drift = 20.0 * std::log10 (b / a);
        check (std::abs (drift) < 2.0, "engine A holds the sustain level", juce::String (drift, 2) + " dB after 2.4 s");
        float loudest = 0.0f;
        for (const float v : held)
            loudest = std::max (loudest, std::abs (v));
        check (loudest <= 1.0f, "output never goes over full scale", juce::String (loudest, 3));
        check (rms (held, 4.4, 4.6) < 1.0e-3, "engine A release dies away", juce::String (rms (held, 4.4, 4.6), 6));

        // A sample that stops at full level must not leave a held note in silence.
        {
            juce::AudioBuffer<float> cut (2, (int) (0.5 * sr));
            for (int i = 0; i < cut.getNumSamples(); ++i)
            {
                const float v = 0.5f * std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) i / (float) sr);
                cut.setSample (0, i, v);
                cut.setSample (1, i, v);
            }
            const auto abrupt = SampleAnalysis::analyse (cut, sr, "cut", false);
            auto c = q;
            c[P::AmpA] = abrupt->detected.attack * 1000.0f;
            c[P::AmpS] = abrupt->detected.sustain;
            c[P::AmpD] = abrupt->detected.decay * 1000.0f;
            const auto keep = play (abrupt, c, SynthEngine::rootKey, 3.0, 3.2);
            const double before = rms (keep, 0.2, 0.35), after = rms (keep, 1.5, 2.8);
            check (after > 0.5 * before, "held note survives the end of an abruptly cut sample",
                   juce::String (20.0 * std::log10 (after / std::max (1.0e-9, before)), 1) + " dB");
        }

        // Channels detuned by 1 Hz: the bed must keep turning between in and out of phase,
        // not freeze at one moment of that cycle.
        {
            juce::AudioBuffer<float> wide (2, (int) (1.5 * sr));
            for (int i = 0; i < wide.getNumSamples(); ++i)
            {
                const float t = (float) i / (float) sr;
                const float env = std::exp (-1.0f * t);
                wide.setSample (0, i, 0.5f * env * std::sin (juce::MathConstants<float>::twoPi * 220.0f * t));
                wide.setSample (1, i, 0.5f * env * std::sin (juce::MathConstants<float>::twoPi * 221.0f * t));
            }
            const auto detuned = SampleAnalysis::analyse (wide, sr, "detuned", false);
            const auto& wideBed = detuned->bedBright;
            double mid = 0.0, side = 0.0;
            for (int i = 0; i < wideBed.length; ++i)
            {
                const double l = wideBed.audio.getSample (0, i), r = wideBed.audio.getSample (1, i);
                mid += (l + r) * (l + r);
                side += (l - r) * (l - r);
            }
            const double balance = 10.0 * std::log10 (side / std::max (1.0e-12, mid));
            check (std::abs (balance) < 3.0, "detuned channels stay balanced in the bed", juce::String (balance, 1) + " dB side/mid");
        }

        // The beds must keep the stereo image of the sample and loop without a seam.
        const auto& bed = pluck->bedBright;
        const int pad = SampleData::Bed::pad;
        double jump = 0.0, typical = 0.0;
        for (int i = pad + 1; i < pad + bed.length; ++i)
        {
            typical += std::abs (bed.audio.getSample (0, i) - bed.audio.getSample (0, i - 1));
            if (i == pad + 1)
                jump = std::abs (bed.audio.getSample (0, pad) - bed.audio.getSample (0, pad + bed.length - 1));
        }
        typical /= bed.length;
        check (jump < 8.0 * typical + 1.0e-6, "bed loops without a seam", "seam " + juce::String (jump, 5) + ", typical step " + juce::String (typical, 5));
    }

    // Hybrid engine, untouched knobs.
    {
        auto q = p;
        q[P::Engine] = (float) P::EngineHybrid;
        q[P::SustainMode] = (float) P::SustainLoop;
        const auto y = play (pluck, q, SynthEngine::rootKey, 2.0, 2.0);
        const double snr = snrAgainstOriginal (y, *pluck, pluck->sustainPos / sr - pluck->onset / sr);
        check (snr > 25.0, "hybrid engine untouched = original", "SNR " + juce::String (snr, 1) + " dB");
    }

    // Synth-style sustain: S = 100 %, no fade, held 3 s. Level must hold in every mode.
    for (const int mode : { P::SustainLoop, P::SustainGranular, P::SustainFreeze })
    {
        auto q = p;
        q[P::SustainMode] = (float) mode;
        q[P::AmpS] = 1.0f;
        q[P::AmpFade] = 0.0f;
        q[P::AmpD] = 50.0f;
        const auto y = play (pluck, q, SynthEngine::rootKey, 3.0, 3.2);
        const double early = rms (y, 0.3, 0.6), late = rms (y, 2.5, 2.9);
        const double ratioDb = 20.0 * std::log10 (late / early);
        check (std::abs (ratioDb) < 3.0, "sustain holds the level while the key is down",
               "mode " + juce::String (mode) + ": late/early " + juce::String (ratioDb, 2) + " dB");
    }

    // Long linear attack: the level follows the new envelope, with and without stretch.
    for (const bool stretch : { true, false })
    {
        auto q = p;
        q[P::AmpA] = 600.0f;
        q[P::AmpCurve] = 1.0f;
        q[P::Stretch] = stretch ? 1.0f : 0.0f;
        const auto y = play (pluck, q, SynthEngine::rootKey, 2.0, 2.0);
        const double early = rms (y, 0.05, 0.1), mid = rms (y, 0.25, 0.35), atPeak = rms (y, 0.5, 0.6);
        const double expectedEarly = 20.0 * std::log10 (0.075 / 0.55), expectedMid = 20.0 * std::log10 (0.3 / 0.55);
        const double gotEarly = 20.0 * std::log10 (early / atPeak), gotMid = 20.0 * std::log10 (mid / atPeak);
        check (std::abs (gotEarly - expectedEarly) < 4.0 && std::abs (gotMid - expectedMid) < 3.0,
               stretch ? "600 ms linear attack follows the envelope (stretch on)" : "600 ms linear attack follows the envelope (stretch off)",
               "75 ms: " + juce::String (gotEarly, 1) + " dB (expected " + juce::String (expectedEarly, 1) + "), 300 ms: "
                   + juce::String (gotMid, 1) + " dB (expected " + juce::String (expectedMid, 1) + ")");
    }

    // Release: fast cut after note-off.
    {
        auto q = p;
        q[P::AmpS] = 1.0f; q[P::AmpFade] = 0.0f; q[P::AmpR] = 50.0f;
        const auto y = play (pluck, q, SynthEngine::rootKey, 0.5, 1.0);
        check (rms (y, 0.7, 1.0) < 1.0e-4, "50 ms release goes silent", juce::String (rms (y, 0.7, 1.0), 6));
    }

    // Snap a C: off, Do3 plays the A sample as it is; on, Do3 plays it moved up to the nearest C.
    {
        const auto plain = play (pluck, p, SynthEngine::rootKey, 1.0, 1.0);
        check (std::abs (detectHz (plain, 0.1) - 220.0f) < 2.0f, "without snap Do3 plays the sample as it is",
               juce::String (detectHz (plain, 0.1), 1) + " Hz");

        auto q = p;
        q[P::SnapC] = 1.0f;
        const auto snapped = play (pluck, q, SynthEngine::rootKey, 1.0, 1.0);
        check (std::abs (detectHz (snapped, 0.1) - 261.63f) < 2.0f, "Snap a C: Do3 plays the A sample as C",
               juce::String (detectHz (snapped, 0.1), 1) + " Hz");

        const auto above = play (pluck, q, SynthEngine::rootKey + 2, 1.0, 1.0);
        check (std::abs (detectHz (above, 0.1) - 293.66f) < 2.5f, "Snap a C: the keyboard is in tune (Re3 plays D)",
               juce::String (detectHz (above, 0.1), 1) + " Hz");
    }

    // A sample already on C is left alone.
    {
        const auto cAudio = makePluck (261.63f, 1.0);
        const auto c = SampleAnalysis::analyse (cAudio, sr, "c", false);
        check (std::abs (SynthEngine::snapShift (*c, true)) < 0.05f, "sample already in C is not changed by snap", juce::String (c->rootMidi, 2));
    }

    // --- Drum hit ------------------------------------------------------------
    {
        const auto drumAudio = makeDrum (1.0);
        std::shared_ptr<const SampleData> drum = SampleAnalysis::analyse (drumAudio, sr, "drum", false);
        const auto& dd = drum->detected;
        std::printf ("Drum: pitched %d root %.2f  A %.1f ms  D %.0f ms  S %.2f  fade %.1f  R %.0f ms  transient %.1f ms\n",
                     (int) drum->pitched, drum->rootMidi, dd.attack * 1000, dd.decay * 1000, dd.sustain, dd.fadeDbPerSec,
                     dd.release * 1000, drum->transientMs);

        auto q = defaultsFor (*drum);
        q[P::Engine] = (float) P::EngineHybrid;
        const auto y = play (drum, q, SynthEngine::rootKey, 1.0, 1.0);
        const double snr = snrAgainstOriginal (y, *drum, drum->sustainPos / sr - drum->onset / sr);
        check (snr > 20.0, "drum, hybrid, untouched = original", "SNR " + juce::String (snr, 1) + " dB");

        q[P::AmpS] = 1.0f; q[P::AmpFade] = 0.0f;
        const auto held = play (drum, q, SynthEngine::rootKey, 2.0, 2.0);
        check (rms (held, 1.5, 1.9) > 0.01, "drum can be sustained", juce::String (rms (held, 1.5, 1.9), 4));

        // Engine A, a long decay to a low sustain, held: once the note falls it never climbs back
        // (the end of the sample, the two beds cancelling each other, a hole in a bed).
        for (const auto& [name, sample] : { std::pair<const char*, std::shared_ptr<const SampleData>> { "drum", drum }, { "pluck", pluck } })
        {
            auto a = defaultsFor (*sample);
            a[P::Engine] = (float) P::EngineRebuild;
            a[P::SustainType] = (float) P::SustainHold;
            a[P::AmpA] = 37.0f;
            a[P::AmpCurve] = 2.56f;
            a[P::AmpD] = 5280.0f;
            a[P::AmpS] = 0.14f;
            a[P::AmpFade] = 0.0f;
            const auto note = play (sample, a, SynthEngine::rootKey, 4.0, 4.0);
            const int w = (int) (0.02 * sr);
            std::vector<double> e;
            for (int i = 0; i + w <= (int) note.size(); i += w)
                e.push_back (20.0 * std::log10 (rms (note, (double) i / sr, (double) (i + w) / sr) + 1.0e-9));
            const int top = (int) (std::max_element (e.begin(), e.end()) - e.begin());
            double worst = 0.0, at = 0.0;
            for (int k = top + 3; k + 8 < (int) e.size() && k < 195; ++k)
            {
                const double low = *std::min_element (e.begin() + std::max (top, k - 15), e.begin() + k + 1);
                if (e[(size_t) k + 8] - low > worst)
                {
                    worst = e[(size_t) k + 8] - low;
                    at = k * 0.02;
                }
            }
            check (worst < 6.0, "engine A, long decay held: the note never climbs back", juce::String (name) + ": " + juce::String (worst, 1) + " dB at " + juce::String (at, 2) + " s");
        }
    }

    // --- Engine C (resynthesis) ----------------------------------------------
    {
        std::printf ("Engine C: %d partials, %d frames, ref %.1f Hz\n", pluck->partials.numPartials,
                     pluck->partials.numFrames, pluck->partials.refFreq);
        check (pluck->partials.valid(), "pluck has a partial model", juce::String (pluck->partials.numPartials) + " partials");

        auto q = p;
        q[P::Engine] = (float) P::EngineResynth;

        const auto y = play (pluck, q, SynthEngine::rootKey, 2.0, 2.0);
        const double early = rms (y, 0.05, 0.15), original = [&]
        {
            std::vector<float> x (pluck->audio.getReadPointer (0), pluck->audio.getReadPointer (0) + pluck->length);
            return rms (x, 0.05, 0.15);
        }();
        check (std::abs (20.0 * std::log10 (early / original)) < 2.0, "engine C level matches the original",
               juce::String (20.0 * std::log10 (early / original), 2) + " dB");
        check (std::abs (detectHz (y, 0.1) - 220.0f) < 2.0f, "engine C plays the right pitch", juce::String (detectHz (y, 0.1), 1) + " Hz");

        // Natural: held past the end of the 2 s sample, it keeps decaying instead of stopping.
        q[P::SustainType] = (float) P::SustainNatural;
        const auto nat = play (pluck, q, SynthEngine::rootKey, 3.5, 3.5);
        const double atEnd = rms (nat, 1.6, 1.9), beyond = rms (nat, 2.6, 2.9);
        check (beyond > 1.0e-4 && beyond < atEnd, "engine C natural extends the note past the sample end",
               juce::String (20.0 * std::log10 (std::max (1.0e-9, beyond) / atEnd), 1) + " dB after 1 s more");

        // Sostenido: level holds and breathes slightly.
        q[P::SustainType] = (float) P::SustainHold;
        q[P::AmpS] = 0.6f;
        const auto held = play (pluck, q, SynthEngine::rootKey, 4.0, 4.0);
        const double h1 = rms (held, 1.0, 1.5), h2 = rms (held, 3.0, 3.5);
        check (std::abs (20.0 * std::log10 (h2 / h1)) < 2.0, "engine C sostenido holds the level",
               juce::String (20.0 * std::log10 (h2 / h1), 2) + " dB");

        // Slow bowed attack: the start must be darker than the sustained tone.
        q[P::AmpA] = 500.0f;
        q[P::AmpCurve] = 1.0f;
        q[P::Bow] = 1.0f;
        const auto bowed = play (pluck, q, SynthEngine::rootKey, 2.0, 2.0);
        auto brightness = [&] (const std::vector<float>& x, double at)
        {
            double hf = 0.0, all = 0.0, prev = 0.0;
            for (int i = (int) (at * sr); i < (int) ((at + 0.08) * sr); ++i)
            {
                const double d = x[(size_t) i] - prev;
                prev = x[(size_t) i];
                hf += d * d;
                all += (double) x[(size_t) i] * x[(size_t) i];
            }
            return hf / std::max (1.0e-12, all);
        };
        check (brightness (bowed, 0.1) < brightness (bowed, 1.0) * 0.8, "bowed attack starts darker",
               juce::String (brightness (bowed, 0.1) / brightness (bowed, 1.0), 2) + " brightness ratio");
    }

    // --- FX rack: every module and splitter --------------------------------
    {
        ParamSnapshot q {};
        for (int i = 0; i < P::Count; ++i)
            q[(size_t) i] = P::defs()[(size_t) i].def;

        for (int type = 1; type < Fx::NumTypes; ++type)
        {
            const auto& spec = Fx::spec (type);
            q[P::fxType (0)] = (float) type;
            q[P::fxOn (0)] = 1.0f;
            q[P::fxMix (0)] = 1.0f;
            for (int k = 0; k < P::fxParamsPerSlot; ++k)
                q[(size_t) P::fxParam (0, k)] = k < (int) spec.params.size() ? Fx::toNorm (spec.params[(size_t) k], spec.params[(size_t) k].def) : 0.5f;

            FxRack rack;
            rack.prepare (sr);
            rack.ensureModules (q);
            juce::AudioBuffer<float> buf (2, 512);
            double inSq = 0.0, outSq = 0.0;
            bool finite = true;
            double phase = 0.0;
            for (int block = 0; block < 200; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float v = 0.3f * (float) std::sin (phase);
                    phase += 2.0 * juce::MathConstants<double>::pi * 330.0 / sr;
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                    if (block >= 100) inSq += (double) v * v;
                }
                rack.process (buf, q, 120.0);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i)
                    {
                        const float v = buf.getSample (ch, i);
                        finite = finite && std::isfinite (v);
                        if (block >= 100 && ch == 0) outSq += (double) v * v;
                    }
            }
            const double gainDb = 10.0 * std::log10 (std::max (1.0e-20, outSq) / inSq);
            const bool ok = finite && gainDb < 12.0 && (Fx::isSplitter (type) ? std::abs (gainDb) < 0.5 : gainDb > -40.0);
            check (ok, "FX module stable and sane", juce::String::fromUTF8 (spec.name) + ": " + juce::String (gainDb, 1) + " dB");
        }
    }

    // --- Engine F: the drone maker ------------------------------------------
    {
        auto q = defaultsFor (*pluck);
        q[P::Engine] = (float) P::EngineDrone;
        q[P::SustainType] = (float) P::SustainHold;
        q[P::AmpA] = 5.0f;
        q[P::AmpD] = 10.0f;
        q[P::AmpS] = 1.0f;
        q[P::AmpR] = 300.0f;
        q[P::DroneStretch] = 50.0f;
        q[P::GrainPos] = 0.1f;

        const auto y = play (pluck, q, 60, 6.0, 6.2);
        bool finite = true;
        for (const float v : y)
            finite = finite && std::isfinite (v);

        // The level of the sample where the drone reads it (0.2 s, the window around it).
        double src = 0.0;
        const int from = (int) (0.1 * sr), to = (int) (0.3 * sr);
        for (int i = from; i < to; ++i)
            src += (double) pluck->audio.getSample (0, i) * pluck->audio.getSample (0, i);
        src = std::sqrt (src / (to - from));
        // Where it reads, raised towards the level of the sample's loudest part (up to +12 dB).
        const double raise = juce::jlimit (1.0, 4.0, 1.0 / std::max (0.25, (double) pluck->envAt (0.2 * sr)));
        const double level = 20.0 * std::log10 (rms (y, 1.5, 2.5) / (src * raise));
        check (finite && std::abs (level) < 4.0, "engine F sounds at the level of the sample", juce::String (level, 1) + " dB");

        // Random phases make a drone shimmer by a dB or two from one second to the next.
        const double steady = 20.0 * std::log10 (rms (y, 1.0, 3.0) / rms (y, 3.5, 5.5));
        check (std::abs (steady) < 3.0, "engine F drones on while the key is held", juce::String (steady, 1) + " dB over 2.5 s");

        const float f60 = steadyPeakHz (y, 1.0, 4.0);
        const float f72 = steadyPeakHz (play (pluck, q, 72, 3.0, 3.2), 1.0, 2.5);
        check (std::abs (f60 - 220.0f) < 6.0f && std::abs (f72 - 440.0f) < 6.0f, "engine F follows the keyboard",
               juce::String (f60, 0) + " Hz and " + juce::String (f72, 0) + " Hz an octave up");

        auto sub = q;
        sub[P::DroneSub1] = 1.0f;
        sub[P::DroneHarm] = 1.0f;
        const auto ys = play (pluck, sub, 60, 3.0, 3.2);
        const float fs = steadyPeakHz (ys, 1.0, 2.5);
        check (std::abs (fs - 110.0f) < 6.0f || std::abs (fs - 220.0f) < 6.0f, "engine F octave below and harmonics", juce::String (fs, 0) + " Hz");

        // An octave copy must actually be there: energy around 110 Hz rises.
        auto band = [] (const std::vector<float>& x, double at, float lo, float hi)
        {
            constexpr int order = 14, n = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> w ((size_t) 2 * n, 0.0f);
            for (int i = 0; i < n; ++i)
                w[(size_t) i] = x[(size_t) ((int) (at * sr) + i)];
            fft.performFrequencyOnlyForwardTransform (w.data(), true);
            double e = 0.0;
            for (int k = (int) (lo * n / sr); k <= (int) (hi * n / sr); ++k)
                e += (double) w[(size_t) k] * w[(size_t) k];
            return e;
        };
        const double lift = 10.0 * std::log10 (band (ys, 2.0, 100.0f, 120.0f) / std::max (1.0e-20, band (y, 2.0, 100.0f, 120.0f)));
        check (lift > 10.0, "engine F -1 oct adds the octave below", juce::String (lift, 1) + " dB at 110 Hz");

        auto frozen = q;
        frozen[P::DroneFreeze] = 1.0f;
        const auto yf = play (pluck, frozen, 60, 6.0, 6.2);
        const double still = 20.0 * std::log10 (rms (yf, 1.0, 3.0) / rms (yf, 3.5, 5.5));
        check (std::abs (still) < 2.0, "engine F Congelar holds one moment", juce::String (still, 2) + " dB");

        // No long FFT may land in a single block: eight notes at the largest size.
        auto big = q;
        big[P::DroneSize] = 5.0f;
        SynthEngine e;
        e.prepare (sr);
        e.prepareFx (big);
        e.setSample (pluck);
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer chord;
        for (int n = 0; n < 8; ++n)
            chord.addEvent (juce::MidiMessage::noteOn (1, 48 + n * 3, 1.0f), 0);
        double worst = 0.0, total = 0.0;
        int worstAt = 0, overHalf = 0;
        const int blocks = (int) (4.0 * sr / 256.0);
        for (int b = 0; b < blocks; ++b)
        {
            const auto t0b = juce::Time::getMillisecondCounterHiRes();
            e.process (buf, b == 0 ? chord : juce::MidiBuffer(), big, 120.0);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0b;
            if (ms > worst) worstAt = b;
            worst = std::max (worst, ms);
            if (ms > 0.5 * 256.0 / sr * 1000.0) { ++overHalf; std::printf ("   bloque %d: %.2f ms\n", b, ms); }
            total += ms;
        }
        const double blockMs = 256.0 / sr * 1000.0;
        check (worst < 0.5 * blockMs, "engine F 8 notes at 1.4 s FFT: no block over half its time",
               juce::String (worst, 2) + " ms worst (block " + juce::String (worstAt) + ", " + juce::String (overHalf) + " over half) of " + juce::String (blockMs, 2) + " ms, average "
               + juce::String (100.0 * total / (blocks * blockMs), 1) + " % of one core");
    }

    // --- Mechanism ------------------------------------------------------------
    {
        // Every type (the "Real" ones came later: with 6 names here the loop read past the list, found by ASan).
        const char* names[Mechanism::NumTypes] = { "Piano", "Pick", "Bow", "Key", "Breath", "From the sample", "Real piano", "Real pick",
                                                   "Real bow", "Real breath", "Real guitar" };
        auto q = defaultsFor (*pluck);
        q[P::AmpR] = 40.0f;
        const auto dry = play (pluck, q, 60, 0.6, 1.2);
        for (int type = 0; type < Mechanism::NumTypes; ++type)
        {
            auto m = q;
            m[P::RelNoise] = 0.6f;
            m[P::MechType] = (float) type;
            const auto wet = play (pluck, m, 60, 0.6, 1.2);
            std::vector<float> diff (dry.size());
            for (size_t i = 0; i < diff.size(); ++i)
                diff[i] = wet[i] - dry[i];
            const double down = 20.0 * std::log10 (std::max (1.0e-9, rms (diff, 0.0, 0.05)) / rms (dry, 0.0, 0.05));
            const double up = 20.0 * std::log10 (std::max (1.0e-9, rms (diff, 0.6, 0.7)) / rms (dry, 0.0, 0.05));
            check (down > -30.0 && up > -45.0 && down < -3.0 && up < -3.0, "Mecanismo is heard at the key and at the release, under the note",
                   juce::String (names[type]) + ": " + juce::String (down, 1) + " dB / " + juce::String (up, 1) + " dB");
        }

        // Entrada and Salida set each strike apart; On/Off silences both without touching them.
        {
            const auto measure = [&] (float downDb, float upDb, bool on)
            {
                auto m = q;
                m[P::RelNoise] = 0.6f;
                m[P::MechType] = (float) Mechanism::Pick;
                m[P::MechDown] = downDb;
                m[P::MechUp] = upDb;
                m[P::MechOn] = on ? 1.0f : 0.0f;
                const auto wet = play (pluck, m, 60, 0.6, 1.2);
                std::vector<float> d (dry.size());
                for (size_t i = 0; i < d.size(); ++i)
                    d[i] = wet[i] - dry[i];
                return std::pair<double, double> { 20.0 * std::log10 (std::max (1.0e-9, rms (d, 0.0, 0.05)) / rms (dry, 0.0, 0.05)),
                                                   20.0 * std::log10 (std::max (1.0e-9, rms (d, 0.6, 0.7)) / rms (dry, 0.0, 0.05)) };
            };
            const auto both = measure (0.0f, 0.0f, true), noDown = measure (-60.0f, 0.0f, true), noUp = measure (0.0f, -60.0f, true),
                       louder = measure (6.0f, 0.0f, true), off = measure (0.0f, 0.0f, false);
            check (noDown.first < both.first - 40.0 && std::abs (noDown.second - both.second) < 1.0
                       && noUp.second < both.second - 40.0 && std::abs (noUp.first - both.first) < 1.0
                       && std::abs (louder.first - both.first - 6.0) < 1.0 && off.first < -150.0 && off.second < -150.0,
                   "Mecanismo: Entrada and Salida set each strike apart, On/Off silences both",
                   "down " + juce::String (both.first, 1) + " / " + juce::String (noDown.first, 1) + " / +6: " + juce::String (louder.first, 1)
                       + " dB; up " + juce::String (both.second, 1) + " / " + juce::String (noUp.second, 1) + " dB; off " + juce::String (off.first, 0));
        }

        // Which gestures suit which sound: a pluck takes a hammer, a pick or a key; a soft held
        // tone, a bow or a breath.
        {
            const auto padAudio = makePad (220.0f, 2.0);
            const auto pad = SampleAnalysis::analyse (padAudio, sr, "pad", false);
            const auto onPluck = Mechanism::fit (*pluck, pluck->detected.attack * 1000.0f, pluck->detected.sustain, false);
            const auto onPad = Mechanism::fit (*pad, pad->detected.attack * 1000.0f, 0.8f, true);
            const auto pc = [] (float v) { return juce::String (juce::roundToInt (100.0f * v)); };
            check ((onPluck.best == Mechanism::Piano || onPluck.best == Mechanism::Pick || onPluck.best == Mechanism::Key)
                       && onPluck.score[Mechanism::Breath] < 0.5f
                       && (onPad.best == Mechanism::Bow || onPad.best == Mechanism::Breath) && onPad.score[Mechanism::Pick] < 0.45f,
                   "Mecanismo recommends a strike for a pluck and a bow or a breath for a soft held tone",
                   "pluck: best " + juce::String (onPluck.best) + ", breath " + pc (onPluck.score[Mechanism::Breath])
                       + " %; pad: best " + juce::String (onPad.best) + ", pick " + pc (onPad.score[Mechanism::Pick]) + " %");

            // The breath goes on for as long as the note: heard in the middle of a held pad.
            auto b = defaultsFor (*pad);
            b[P::AmpR] = 40.0f;
            b[P::SustainType] = (float) P::SustainHold;
            const auto padDry = play (pad, b, 57, 1.2, 1.4);
            b[P::RelNoise] = 0.6f;
            b[P::MechType] = (float) Mechanism::Breath;
            const auto padWet = play (pad, b, 57, 1.2, 1.4);
            std::vector<float> air (padDry.size());
            for (size_t i = 0; i < air.size(); ++i)
                air[i] = padWet[i] - padDry[i];
            const double breath = 20.0 * std::log10 (std::max (1.0e-9, rms (air, 0.5, 1.0)) / rms (padDry, 0.5, 1.0));
            check (breath > -40.0 && breath < -10.0, "Soplo: the air is heard while the note is held", juce::String (breath, 1) + " dB under the note");
        }

        // The pick joins the pluck: its strike on the pluck's (one attack, not two), and
        // nothing an octave under the note (no bass of its own).
        {
            auto k = q;
            k[P::RelNoise] = 0.6f;
            k[P::MechType] = (float) Mechanism::Pick;
            const auto wet = play (pluck, k, 60, 0.6, 1.2);         // as long as dry
            std::vector<float> pick (dry.size());
            for (size_t i = 0; i < pick.size(); ++i)
                pick[i] = wet[i] - dry[i];
            const auto strike = [] (const std::vector<float>& x)
            {
                const int w = (int) (0.001 * sr);
                std::vector<double> e;
                for (int i = 0; i + w <= (int) (0.04 * sr); i += w / 4)
                {
                    double s = 0.0;
                    for (int j = i; j < i + w; ++j)
                        s += (double) x[(size_t) j] * x[(size_t) j];
                    e.push_back (s);
                }
                const double top = *std::max_element (e.begin(), e.end());
                size_t k = 0;
                while (k < e.size() && e[k] < 0.25 * top)
                    ++k;
                while (k + 1 < e.size() && e[k + 1] >= e[k])
                    ++k;
                return (double) k * 0.25;
            };
            const double apart = strike (pick) - strike (dry);
            const int n = 1 << 14;
            juce::dsp::FFT fft (14);
            std::vector<float> buf ((size_t) n * 2, 0.0f);
            for (int i = 0; i < (int) (0.15 * sr) && i < n; ++i)
                buf[(size_t) i] = pick[(size_t) i] * (0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) (0.15 * sr)));
            fft.performFrequencyOnlyForwardTransform (buf.data());
            double below = 0.0, all = 1.0e-30;
            for (int i = 1; i < n / 2; ++i)
            {
                const double f = i * sr / n, power = (double) buf[(size_t) i] * buf[(size_t) i];
                all += power;
                if (f < 110.0)                  // the pluck plays at 220 Hz: an octave under it
                    below += power;
            }
            const double bass = 10.0 * std::log10 (below / all + 1.0e-12);
            check (std::abs (apart) <= 1.5 && bass < -25.0, "Púa: one attack with the pluck's, and no bass of its own",
                   juce::String (apart, 2) + " ms from the pluck's strike, " + juce::String (bass, 1) + " dB an octave under the note");
        }

        // The sustain pedal of the piano: heard when it goes down and up, only with Piano.
        auto pedal = [&] (int type, float amount)
        {
            auto m = q;
            m[P::RelNoise] = amount;
            m[P::MechType] = (float) type;
            SynthEngine e;
            e.prepare (sr);
            e.prepareFx (m);
            e.setSample (pluck);
            juce::AudioBuffer<float> buf (2, 512);
            double energy = 0.0;
            for (int pos = 0; pos < (int) (1.5 * sr); pos += 512)
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
                if (pos == 512 * 70)
                    midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
                e.process (buf, midi, m, 120.0);
                for (int i = 0; i < 512; ++i)
                    energy += (double) buf.getSample (0, i) * buf.getSample (0, i);
            }
            return 10.0 * std::log10 (energy / (1.5 * sr) + 1.0e-20) - 20.0 * std::log10 (rms (dry, 0.0, 0.05));
        };
        const double pianoPedal = pedal (Mechanism::Piano, 0.6f), pickPedal = pedal (Mechanism::Pick, 0.6f), off = pedal (Mechanism::Piano, 0.0f);
        check (pianoPedal > -40.0 && pianoPedal < -6.0 && pickPedal < -120.0 && off < -120.0, "Mecanismo: the piano's sustain pedal is heard, only with Piano",
               juce::String (pianoPedal, 1) + " dB, with Púa " + juce::String (pickPedal, 1) + " dB, at 0 " + juce::String (off, 1) + " dB");
    }

    // --- ADSR mode Sintetizador ------------------------------------------------
    for (const int engineMode : { (int) P::EngineRebuild, (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineHybrid })
    {
        auto q = defaultsFor (*pluck);
        q[P::Engine] = (float) engineMode;
        q[P::EnvMode] = (float) P::EnvSynth;
        q[P::AmpA] = 5.0f;
        q[P::AmpD] = 300.0f;
        q[P::AmpS] = 0.6f;
        q[P::AmpFade] = 0.0f;
        const auto y = play (pluck, q, 60, 3.5, 3.6);
        const double held = 20.0 * std::log10 (rms (y, 1.0, 1.5) / rms (y, 2.8, 3.3));
        const double drop = 20.0 * std::log10 (rms (y, 0.0, 0.03) / rms (y, 1.0, 1.5));
        check (std::abs (held) < 2.0 && drop > 2.0, "Sintetizador: decay to a steady sustain",
               "engine " + juce::String (engineMode) + ": " + juce::String (drop, 1) + " dB decay, " + juce::String (held, 1) + " dB drift");
    }

    // --- Filter: the circuits that saturate do not fold their harmonics back into the band ----
    {
        double worst = -200.0;
        const int n = 1 << 15;
        juce::dsp::FFT fft (15);
        for (const int circuit : { (int) P::OSR, (int) P::MS2, (int) P::SMP, (int) P::PRD })
        {
            VoiceFilter f;
            f.prepare (sr);
            f.set (P::LP, 1, circuit, 18000.0f, 0.3f, 24.0f, 0.5f, 1.0f);
            const double hz = std::round (6211.1 * n / sr) * sr / n;
            std::vector<float> out ((size_t) n * 2, 0.0f);
            for (int i = 0; i < n + 4096; ++i)
            {
                float l = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / sr), r = l;
                f.process (l, r);
                if (i >= 4096)
                    out[(size_t) (i - 4096)] = l * (0.5f - 0.5f * std::cos (6.2831853f * (float) (i - 4096) / (float) n));
            }
            fft.performFrequencyOnlyForwardTransform (out.data());
            const int bin0 = (int) std::round (hz * n / sr);
            double tone = 0.0, folded = 0.0;
            for (int k = 2; k < n / 2; ++k)
            {
                const double power = (double) out[(size_t) k] * out[(size_t) k];
                const int h = (int) std::round ((double) k / bin0);
                const bool harmonic = h >= 1 && std::abs (k - h * bin0) <= 3;
                if (harmonic && h == 1)
                    tone += power;
                else if (! harmonic)
                    folded += power;           // the true harmonics of the tone are not counted
            }
            worst = std::max (worst, 10.0 * std::log10 (folded / std::max (1.0e-30, tone) + 1.0e-20));
        }
        check (worst < -35.0, "filter: 24 dB of drive on a 6.2 kHz tone folds almost nothing back", juce::String (worst, 1) + " dB in the worst circuit");
    }

    // --- Engines B, C, D: a dry hit held at 70 % stays near the sample's own peak --------------
    {
        const auto drumAudio = makeDrum (1.0);
        const auto drum = SampleAnalysis::analyse (drumAudio, sr, "drum", false);
        double worst = -200.0;
        for (const int engineMode : { (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineHybrid })
        {
            auto q = defaultsFor (*drum);
            q[P::Engine] = (float) engineMode;
            q[P::AmpS] = 0.7f;
            q[P::AmpD] = 300.0f;
            q[P::SustainType] = (float) P::SustainHold;
            const auto y = play (drum, q, 67, 2.0, 2.5);
            float peak = 0.0f;
            for (const float v : y)
                peak = std::max (peak, std::abs (v));
            worst = std::max (worst, 20.0 * std::log10 (peak / drum->peakLevel));
        }
        check (worst < 2.6, "engines B, C, D: a dry hit held at 70 % stays within 2.5 dB of the sample's peak", juce::String (worst, 1) + " dB over it at most");
    }

    // --- Room: as it comes, a chord of four notes stays under the sample's own peak ------------
    for (const auto& [name, sample] : { std::pair<const char*, std::shared_ptr<const SampleData>> { "pluck", pluck } })
    {
        auto q = defaultsFor (*sample);
        q[P::Volume] = P::defs()[P::Volume].def;
        SynthEngine e;
        e.prepare (sr);
        e.prepareFx (q);
        e.setSample (sample);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer chord;
        for (const int n : { 60, 64, 67, 72 })
            chord.addEvent (juce::MidiMessage::noteOn (1, n, 1.0f), 0);
        float peak = 0.0f;
        for (int b = 0; b < (int) (1.5 * sr / 512); ++b)
        {
            e.process (buf, b == 0 ? chord : juce::MidiBuffer(), q, 120.0);
            peak = std::max (peak, buf.getMagnitude (0, 512));
        }
        const double room = 20.0 * std::log10 (sample->peakLevel / std::max (1.0e-9f, peak));
        // Volume -6 dB (asked for, 2026-11-14): a full-velocity chord may pass the sample's peak by some dB; the
        // processor's soft saturation keeps the output under -0.6 dBFS.
        check (room > -9.0, "as it comes, a chord of four notes stays within 9 dB of the sample's own peak",
               juce::String (name) + ": " + juce::String (room, 1) + " dB to spare (Volume " + juce::String (P::defs()[P::Volume].def, 0) + " dB)");
    }

    // --- Warp: the pitch apart from the speed ------------------------------------
    {
        // Time for the note to fall 20 dB under its loudest 20 ms.
        const auto lengthOf = [] (const std::vector<float>& y)
        {
            const int w = (int) (0.02 * sr), n = (int) y.size() / w;
            std::vector<double> e ((size_t) n);
            for (int k = 0; k < n; ++k)
                e[(size_t) k] = rms (y, k * 0.02, (k + 1) * 0.02);
            const int top = (int) (std::max_element (e.begin(), e.end()) - e.begin());
            for (int k = top; k < n; ++k)
                if (e[(size_t) k] < e[(size_t) top] * 0.1)
                    return k * 0.02;
            return n * 0.02;
        };
        // Spectral centre of gravity of the body: where the formants sit, roughly.
        const auto centroid = [] (const std::vector<float>& y, double at)
        {
            constexpr int order = 14, n = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> w ((size_t) 2 * n, 0.0f);
            for (int i = 0; i < n; ++i)
                w[(size_t) i] = y[(size_t) ((int) (at * sr) + i)] * (0.5f - 0.5f * std::cos (6.2831853f * (float) i / n));
            fft.performFrequencyOnlyForwardTransform (w.data(), true);
            double sum = 0.0, weighted = 0.0;
            for (int k = 1; k < n / 2; ++k)
            {
                sum += w[(size_t) k];
                weighted += w[(size_t) k] * k * sr / n;
            }
            return weighted / std::max (1.0e-9, sum);
        };
        float samplePeak = 0.0f;
        for (int i = 0; i < pluck->length; ++i)
            samplePeak = std::max (samplePeak, std::abs (pluck->audio.getSample (0, i)));

        const char* engineNames[] { "A", "B", "C", "D" };
        for (int engineMode = P::EngineRebuild; engineMode <= P::EngineHybrid; ++engineMode)
        {
            auto q = p;
            q[P::Engine] = (float) engineMode;
            const int root = pluck->nearestC();   // the key where the sample sounds as recorded
            const auto own = play (pluck, q, root, 1.5, 2.0);
            const double ownLength = lengthOf (own), ownLevel = rms (own, 0.1, 0.6), ownCentre = centroid (own, 0.05);
            const float ownHz = detectHz (own, 0.15);
            q[P::WarpMode] = (float) P::WarpRepitch;
            const auto up = play (pluck, q, root + 12, 1.5, 2.0);
            const double repitchCentre = centroid (up, 0.05);

            for (int mode : { (int) P::WarpTones, (int) P::WarpTexture })
            {
                q[P::WarpMode] = (float) mode;
                const juce::String what = juce::String ("Warp ") + (mode == P::WarpTones ? "Tonos" : "Textura") + ", engine " + engineNames[engineMode];
                float worst = 0.0f;
                for (int semis : { -12, 12 })
                {
                    const auto y = play (pluck, q, root + semis, 1.5, 2.0);
                    const float hz = detectHz (y, 0.15);
                    const float off = 12.0f * std::log2 (std::max (1.0f, hz) / (ownHz * std::pow (2.0f, semis / 12.0f)));
                    const double lengthRatio = lengthOf (y) / ownLength;
                    const double levelDb = 20.0 * std::log10 (rms (y, 0.1, 0.6) / ownLevel);
                    for (float v : y)
                        worst = std::max (worst, std::abs (v));
                    check (std::abs (off) < 0.3f, (what + ", " + juce::String (semis) + " st: in tune").toRawUTF8(), juce::String (off, 2) + " st");
                    check (lengthRatio > 0.75 && lengthRatio < 1.3, (what + ", " + juce::String (semis) + " st: lasts as long as the note at its own pitch").toRawUTF8(),
                           "x" + juce::String (lengthRatio, 2));
                    check (std::abs (levelDb) < 3.0, (what + ", " + juce::String (semis) + " st: as loud as the note at its own pitch").toRawUTF8(),
                           juce::String (levelDb, 1) + " dB");
                    if (mode == P::WarpTones && semis == 12)
                    {
                        const double centre = centroid (y, 0.05);
                        check (std::abs (std::log2 (centre / ownCentre)) < 0.6 * std::abs (std::log2 (repitchCentre / ownCentre)),
                               (what + ", +12 st: the formants stay nearer than Re-Pitch's").toRawUTF8(),
                               juce::String (centre, 0) + " Hz (own pitch " + juce::String (ownCentre, 0) + ", Re-Pitch " + juce::String (repitchCentre, 0) + ")");
                    }
                }
                check (worst <= samplePeak * 1.34f, (what + ": stays under the ceiling").toRawUTF8(),
                       juce::String (worst / samplePeak, 2) + " x the sample's peak");
            }
        }
        // Re-Pitch is the old reading, sample for sample.
        auto q = p;
        q[P::WarpMode] = (float) P::WarpRepitch;
        check (play (pluck, q, 69, 1.0, 1.2) == play (pluck, p, 69, 1.0, 1.2), "Warp Re-Pitch plays as before", "");

        // Tonos is tried on loading: a note with harmonics keeps it, a chord plays it as Textura in
        // A, B and D (Tonos would melt its notes into one) and the menu says so; C keeps its own.
        check (pluck->tonesHold, "Tonos: a plucked note passes its test on loading", "share " + juce::String (pluck->tonesGrid, 2));
        juce::AudioBuffer<float> chordAudio (2, (int) (2.0 * sr));
        {
            const auto a = makePluck (220.0f, 2.0), c = makePluck (277.18f, 2.0), e = makePluck (329.63f, 2.0);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < chordAudio.getNumSamples(); ++i)
                    chordAudio.setSample (ch, i, 0.5f * (a.getSample (ch, i) + c.getSample (ch, i) + e.getSample (ch, i)));
        }
        {
            // CP9: the note of a file name (pitch class), and none where there is none.
            const std::pair<const char*, int> names[] = { { "Kick_F", 5 }, { "Piano_C4", 0 }, { "bass_F#2", 6 }, { "808_Bb", 10 },
                                                          { "Sub_Hit_G_-_SCIF", 7 }, { "pad_Am", 9 }, { "vox_Ebmin", 3 }, { "Gs_stab", 8 },
                                                          { "A_Day_In_The_Life_loop", -1 }, { "Clap_Snare_TDV", -1 }, { "kick_dull", -1 },
                                                          { "Drum_Beat_122bpm", -1 }, { "Csus_chord", -1 } };
            juce::String wrong;
            for (const auto& n : names)
                if (const int got = SampleAnalysis::noteClassFromName (n.first); got != n.second)
                    wrong << n.first << " -> " << got << " (" << n.second << ")  ";
            check (wrong.isEmpty(), "CP9: the note of a file name, and none where there is none", wrong);
        }
        {
            // CP9 Original: a note started under it sounds as the sample with an instance's defaults (engine A, its
            // detected envelope), whatever the engine, filter and effects set.
            auto s = SampleAnalysis::analyse (chordAudio, sr, "orig", false, true);
            auto heavy = defaultsFor (*s);
            heavy[P::Engine] = (float) P::EngineGranular;
            heavy[P::FltOn] = 1.0f;
            heavy[P::FltCircuit] = 2.0f;
            heavy[P::FltDrive] = 12.0f;
            heavy[(size_t) P::fxType (0)] = 8.0f;          // Reverb
            const auto asIs = play (s, heavy, 60, 1.0, 1.5, true), reference = play (s, defaultsFor (*s), 60, 1.0, 1.5);
            const auto changed = play (s, heavy, 60, 1.0, 1.5);
            double diff = 0.0, peak = 0.0, apart = 0.0;
            for (size_t i = 0; i < reference.size(); ++i)
            {
                diff = std::max (diff, (double) std::abs (asIs[i] - reference[i]));
                apart = std::max (apart, (double) std::abs (changed[i] - reference[i]));
                peak = std::max (peak, (double) std::abs (reference[i]));
            }
            check (diff <= 1.0e-4 * peak && apart > 0.1 * peak, "CP9: Original plays the sample as it is, whatever is set",
                   juce::String ("difference with A as is ") + juce::String (juce::Decibels::gainToDecibels (diff / peak + 1.0e-12), 1)
                       + " dB; the settings themselves " + juce::String (juce::Decibels::gainToDecibels (apart / peak + 1.0e-12), 1) + " dB away");
        }
        std::shared_ptr<const SampleData> chord = SampleAnalysis::analyse (chordAudio, sr, "chord", false);
        check (chord->pitched && ! chord->tonesHold, "Tonos: a chord fails its test on loading",
               juce::String ("pitched ") + (chord->pitched ? "yes" : "no") + ", share " + juce::String (chord->tonesGrid, 2));
        const int chordRoot = chord->nearestC();
        for (int engineMode : { (int) P::EngineRebuild, (int) P::EngineReenvelope, (int) P::EngineHybrid })
        {
            auto t = p;
            t[P::Engine] = (float) engineMode;
            t[P::WarpMode] = (float) P::WarpTones;
            const auto tones = play (chord, t, chordRoot + 12, 1.0, 1.4);
            t[P::WarpMode] = (float) P::WarpTexture;
            const auto texture = play (chord, t, chordRoot + 12, 1.0, 1.4);
            check (tones == texture && SynthEngine::tonesFallBack (*chord, engineMode),
                   (juce::String ("Tonos on a chord plays as Textura, engine ") + engineNames[engineMode]).toRawUTF8(), "");
        }
        check (! SynthEngine::tonesFallBack (*chord, P::EngineResynth) && ! SynthEngine::tonesFallBack (*pluck, P::EngineRebuild),
               "Tonos -> Textura is shown only where it happens", "");
    }

    // --- CPU -----------------------------------------------------------------
    auto cpuPercent = [&] (int voices, int unison, int engineMode, int mechanism = -1, int warp = 0)
    {
        auto q = p;
        q[P::WarpMode] = (float) warp;
        if (mechanism >= 0)
        {
            q[P::RelNoise] = 0.6f;
            q[P::MechType] = (float) mechanism;
        }
        q[P::Unison] = (float) unison;
        q[P::Engine] = (float) engineMode;
        q[P::FltOn] = 1.0f;
        q[P::FltCircuit] = (float) P::OSR;
        SynthEngine e;
        e.prepare (sr);
        e.setSample (pluck);
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer on;
        for (int n = 0; n < voices; ++n)
            on.addEvent (juce::MidiMessage::noteOn (1, 40 + n, 1.0f), 0);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const int blocks = (int) (2.0 * sr / 512.0);
        for (int b = 0; b < blocks; ++b)
            e.process (buf, b == 0 ? on : juce::MidiBuffer(), q, 120.0);
        return (juce::Time::getMillisecondCounterHiRes() - start) / 20.0;   // % of one core
    };

    // 64 lanes of grains, each read band-limited (the sinc of engine A since 2026-11-15: a 19 kHz tone moved an
    // octave folded back at -9 dB with the cubic before, -107 dB now) at some 20 % more than the cubic cost.
    const double heavy = cpuPercent (16, 4, P::EngineHybrid);
    check (heavy < 60.0, "16 voices x 4 unison (hybrid, granular) under 60 % of a core", juce::String (heavy, 1) + " % of one core");
    const double resynth = cpuPercent (16, 1, P::EngineResynth);
    check (resynth < 50.0, "16 voices engine C under half a core", juce::String (resynth, 1) + " % of one core");
    const double rebuildCpu = cpuPercent (32, 1, P::EngineRebuild);
    check (rebuildCpu < 50.0, "32 voices engine A under half a core", juce::String (rebuildCpu, 1) + " % of one core");
    // The difference of two timings: each the least of three runs (integral audit, 01-12-2026: one run each gave
    // 15.2 % once against the 15 % allowed, and 9-12 % the next time; the least is the cost without what else the
    // computer was doing).
    const auto least = [&] (int mechanism)
    {
        double best = 1.0e9;
        for (int k = 0; k < 3; ++k)
            best = std::min (best, mechanism < 0 ? cpuPercent (32, 1, P::EngineRebuild) : cpuPercent (32, 1, P::EngineRebuild, mechanism));
        return best;
    };
    const double plain = least (-1);
    const double breathCpu = least (Mechanism::Breath) - plain;
    const double bowCpu = least (Mechanism::Bow) - plain;
    check (std::max (breathCpu, bowCpu) < 15.0, "Mecanismo on 32 voices (breath or bow all along the note) costs little",
           "breath " + juce::String (breathCpu, 1) + " %, bow " + juce::String (bowCpu, 1) + " % of one core more");
    double warpWorst = 0.0;
    juce::String warpDetail;
    for (int engineMode : { (int) P::EngineRebuild, (int) P::EngineResynth, (int) P::EngineHybrid })
        for (int warp : { (int) P::WarpTones, (int) P::WarpTexture })
        {
            const double extra = cpuPercent (16, 1, engineMode, -1, warp) - cpuPercent (16, 1, engineMode);
            warpWorst = std::max (warpWorst, extra);
            warpDetail << "ACD"[engineMode == P::EngineRebuild ? 0 : (engineMode == P::EngineResynth ? 1 : 2)]
                       << (warp == P::WarpTones ? " Tonos " : " Textura ") << juce::String (extra, 1) << "  ";
        }
    check (warpWorst < 20.0, "Warp on 16 voices costs little more", warpDetail + "(% of one core more)");
    stepFxChecks (pluck);
    chdChecks();
    matrixChecks (SampleAnalysis::analyse (makePad (220.0f, 2.0), sr, "pad", false));
    std::printf ("(info) engine A 16 voices x 4 unison: %.0f %% of one core\n", cpuPercent (16, 4, P::EngineRebuild));
    std::printf ("(info) extreme case 32 voices x 8 unison: %.0f %% of one core\n", cpuPercent (32, 8, P::EngineHybrid));

    std::printf ("\n%s (%d failures)\n", failures == 0 ? "ALL PASSED" : "SOME CHECKS FAILED", failures);
    return failures == 0 ? 0 : 1;
}
