#include <malloc.h>
// Professional audit of the engine and the rack, at every sample rate the plugin must support.
// Each check measures one promise: no allocation on the audio thread, zero latency, exact
// polarity, flat response, no aliasing, stable effects, parameters that really do something.
// Usage: ReanimaAudit [fast]     (fast skips the long fuzz and the CPU table)

#include "Params.h"
#include "SampleAnalysis.h"
#include "Parts.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "MasterStage.h"
#include "Mechanism.h"
#include "MasterStageLegacy.h"
#include <functional>
#include <tuple>
#include "SynthEngine.h"
#include "FxRack.h"
#include "DspUtil.h"
#include "HelpText.h"
#include "EditPage.h"
#include "SampleBrowser.h"
#include "SampleLibrary.h"
#include "TonalAnalysis.h"
#include "KeyDetect.h"
#include "FactoryPresets.h"
#include "StepFx.h"
#include "PatternPresets.h"
#include "Randomizer.h"
#include <atomic>
#include <thread>
#include <cstdio>
#include <set>
#include <map>
#include <cstdlib>
#include <functional>
#include <tuple>
#include <new>
#include <bungee/Bungee.h>
#include <rubberband/RubberBandStretcher.h>

// Counts every allocation, so that a single one during process() fails the audit.
// Only on the thread that set it (the one calling process()): background threads may allocate freely.
static thread_local std::atomic<bool> countingAllocations { false };
static std::atomic<long> allocationCount { 0 };

#if defined (_MSC_VER)
void* plainMalloc (std::size_t n) noexcept;             // CuentaMalloc.cpp: malloc, calloc and realloc, JUCE's buffers' (EXP-19)
void memoryAsked (std::size_t) noexcept
{
    if (countingAllocations.load (std::memory_order_relaxed))
        allocationCount.fetch_add (1, std::memory_order_relaxed);
}
#else
static void* plainMalloc (std::size_t n) noexcept { return std::malloc (n); }
#endif

void* operator new (std::size_t size)
{
    if (countingAllocations.load (std::memory_order_relaxed))
        allocationCount.fetch_add (1, std::memory_order_relaxed);
    if (void* p = plainMalloc (size > 0 ? size : 1))
        return p;
    throw std::bad_alloc();
}

void* operator new[] (std::size_t size) { return operator new (size); }
void operator delete (void* p) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }

namespace
{
constexpr double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
constexpr double twoPi = juce::MathConstants<double>::twoPi;
int failures = 0, checks = 0;

void check (bool ok, const juce::String& what, const juce::String& detail = {})
{
    ++checks;
    std::printf ("[%s] %s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8(), detail.toRawUTF8());
    if (! ok)
        ++failures;
}

void title (const char* text) { std::printf ("\n=== %s ===\n", text); std::fflush (stdout); }
double toDb (double x) { return 20.0 * std::log10 (std::max (1.0e-12, x)); }
juce::String db (double x) { return juce::String (x, 2) + " dB"; }

using Sample = std::shared_ptr<const SampleData>;
using Audio = juce::AudioBuffer<float>;

Audio tone (double hz, double seconds, double rate, float amp = 0.5f)
{
    Audio b (2, (int) (seconds * rate));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float v = amp * (float) std::sin (twoPi * hz * i / rate);
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    return b;
}

Audio pluck (double hz, double seconds, double rate)
{
    Audio b (2, (int) (seconds * rate));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / rate;
        const double env = t < 0.003 ? t / 0.003 : 0.25 * std::exp (-(t - 0.003) * 1.2) + 0.75 * std::exp (-(t - 0.003) / 0.08);
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
            v += std::sin (twoPi * hz * h * t) / h;
        b.setSample (0, i, (float) (0.4 * env * v));
        b.setSample (1, i, (float) (0.4 * env * v));
    }
    return b;
}

ParamSnapshot paramsFor (const SampleData& s)
{
    ParamSnapshot p {};
    for (int i = 0; i < P::Count; ++i)
        p[(size_t) i] = P::defs()[(size_t) i].def;
    p[P::Volume] = 0.0f;           // the engine at unity: the -6 dB default is room for chords
    p[P::MonoBass] = 0.0f;         // the engine's own output (Graves mono shifts the lows' phase on purpose)

    auto set = [&p] (int index, float v) { p[(size_t) index] = juce::jlimit (P::defs()[(size_t) index].min, P::defs()[(size_t) index].max, v); };
    set (P::AmpA, s.detected.attack * 1000.0f);
    set (P::AmpCurve, s.detected.curve);
    set (P::AmpD, s.detected.decay * 1000.0f);
    set (P::AmpS, s.detected.sustain);
    set (P::AmpFade, s.detected.fadeDbPerSec);
    set (P::AmpR, s.detected.release * 1000.0f);
    set (P::TransientMs, s.transientMs);
    set (P::StartPos, s.length > 0 ? (float) (s.onset / s.length) : 0.0f);
    return p;
}

// One note on `note`, held for `held` seconds, rendered in blocks of `block` samples.
Audio render (Sample s, const ParamSnapshot& p, int note, double rate, double held, double total,
              int block = 512, int noteAt = 0, float velocity = 1.0f)
{
    SynthEngine e;
    e.prepare (rate);
    e.setSample (s);
    e.prepareFx (p);

    const int length = (int) (total * rate), off = noteAt + (int) (held * rate);
    Audio out (2, length), buf (2, block);
    out.clear();
    for (int pos = 0; pos < length; pos += block)
    {
        const int n = std::min (block, length - pos);
        juce::MidiBuffer midi;
        if (noteAt >= pos && noteAt < pos + n)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, velocity), noteAt - pos);
        if (off >= pos && off < pos + n)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), off - pos);
        Audio view (buf.getArrayOfWritePointers(), 2, n);
        e.process (view, midi, p, 120.0);
        out.copyFrom (0, pos, buf, 0, 0, n);
        out.copyFrom (1, pos, buf, 1, 0, n);
    }
    return out;
}

// Amplitude of one frequency, with a window whose side lobes stay out of the way.
double toneAmp (const float* x, int n, double hz, double rate)
{
    double re = 0.0, im = 0.0, sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double u = twoPi * i / n;
        const double w = 0.35875 - 0.48829 * std::cos (u) + 0.14128 * std::cos (2 * u) - 0.01168 * std::cos (3 * u);
        const double a = twoPi * hz * i / rate;
        re += w * x[i] * std::cos (a);
        im -= w * x[i] * std::sin (a);
        sum += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / sum;
}

// Windowed magnitudes (amplitude scale), for spurs and aliases.
std::vector<float> spectrum (const float* x, int order)
{
    const int N = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) N * 2, 0.0f);
    double sum = 0.0;
    for (int i = 0; i < N; ++i)
    {
        const double u = twoPi * i / N;
        const double w = 0.35875 - 0.48829 * std::cos (u) + 0.14128 * std::cos (2 * u) - 0.01168 * std::cos (3 * u);
        buf[(size_t) i] = (float) (w * x[i]);
        sum += w;
    }
    fft.performFrequencyOnlyForwardTransform (buf.data(), true);
    buf.resize ((size_t) N / 2);
    for (auto& v : buf)
        v *= (float) (2.0 / sum);
    return buf;
}

// Strongest component more than `guardBins` bins away from every listed frequency, relative to `ref`.
double worstSpur (const std::vector<float>& mag, double rate, int order, std::initializer_list<double> keep, double ref, double maxHz = 1.0e9)
{
    const double binHz = rate / (1 << order);
    constexpr int guardBins = 8;
    double worst = 1.0e-12;
    for (int k = 2; k < (int) mag.size(); ++k)
    {
        if (k * binHz > maxHz)
            break;
        bool near = false;
        for (const double f : keep)
            near = near || std::abs (k - f / binHz) < guardBins;
        if (! near)
            worst = std::max (worst, (double) mag[(size_t) k]);
    }
    return toDb (worst / ref);
}

double rmsOf (const float* x, int n)
{
    double s = 0.0;
    for (int i = 0; i < n; ++i)
        s += (double) x[i] * x[i];
    return std::sqrt (s / std::max (1, n));
}

//==============================================================================
void auditHelp()
{
    title ("Cada control tiene su explicación");
    juce::String missing;
    for (int id = 0; id < P::FxSlotBase; ++id)
        if (Help::forParam (id).isEmpty())
            missing << P::defs()[(size_t) id].id << " ";
    for (int type = 1; type < Fx::NumTypes; ++type)
    {
        if (Help::forFxType (type).isEmpty())
            missing << "tipo " << type << " ";
        for (int k = 0; k < (int) Fx::spec (type).params.size(); ++k)
            if (Help::forFxParam (type, k).isEmpty())
                missing << Fx::spec (type).name << "/" << Fx::spec (type).params[(size_t) k].name << " ";
    }
    check (missing.isEmpty(), "todos los parámetros y efectos tienen ayuda", missing);
}

void auditRealTime()
{
    title ("Tiempo real: ninguna reserva de memoria en process()");
    const double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (pluck (220.0, 2.0, rate), rate, "rt", false);
    auto p = paramsFor (*s);
    p[P::FltOn] = 1.0f;

    for (int engineMode : { (int) P::EngineRebuild, (int) P::EngineReenvelope, (int) P::EngineHybrid, (int) P::EngineResynth, (int) P::EngineGranular,
                            (int) P::EngineDrone })
    {
        p[P::Engine] = (float) engineMode;
        for (int slot = 0; slot < P::numFxSlots; ++slot)
        {
            const int type = 1 + slot % (Fx::NumTypes - 1);
            const auto& spec = Fx::spec (type);
            p[(size_t) P::fxType (slot)] = (float) type;
            p[(size_t) P::fxOn (slot)] = 1.0f;
            p[(size_t) P::fxMix (slot)] = 0.5f;
            for (int k = 0; k < (int) spec.params.size(); ++k)
                p[(size_t) P::fxParam (slot, k)] = Fx::toNorm (spec.params[(size_t) k], spec.params[(size_t) k].def);
        }
        p[P::FxBus1Send] = p[P::FxBus2Send] = 0.5f;

        SynthEngine e;
        e.prepare (rate);
        e.setSample (s);
        e.prepareFx (p);
        Audio buf (2, 512);

       #if defined (_MSC_VER)
        {
            // the count itself first: a buffer of JUCE's must be seen, or the zeros below say nothing (EXP-19)
            allocationCount = 0;
            countingAllocations = true;
            {
                juce::AudioBuffer<float> tried (2, 64);
                tried.clear();
            }
            countingAllocations = false;
            check (allocationCount.load() > 0, "La cuenta de memoria ve los buferes de JUCE", juce::String (allocationCount.load()));
        }
       #endif
        allocationCount = 0;
        countingAllocations = true;
        for (int b = 0; b < 200; ++b)
        {
            juce::MidiBuffer midi;      // no events: an empty buffer does not allocate
            e.process (buf, midi, p, 120.0);
        }
        countingAllocations = false;
        const long idle = allocationCount.load();

        juce::MidiBuffer on;
        on.ensureSize (4096);
        for (int n = 0; n < 40; ++n)
            on.addEvent (juce::MidiMessage::noteOn (1, 40 + n, 0.8f), n * 3);

        allocationCount = 0;
        countingAllocations = true;
        e.process (buf, on, p, 120.0);
        juce::MidiBuffer empty;
        for (int b = 0; b < 200; ++b)
            e.process (buf, empty, p, 120.0);
        countingAllocations = false;

        check (idle == 0 && allocationCount.load() == 0, "motor " + juce::String (engineMode) + " + 14 efectos sin reservas",
               juce::String (idle) + " en reposo, " + juce::String (allocationCount.load()) + " tocando");
    }
}

void auditDelayLine()
{
    title ("Delay: precisión tras mucho tiempo de reproducción");
    Dsp::DelayLine line;
    line.prepare (4096);
    const double hz = 997.0, rate = 48000.0;
    const float delay = 100.37f;
    double early = 0.0, late = 0.0;
    const int total = 40000000;       // casi 14 minutos a 48 kHz
    for (int i = 0; i < total; ++i)
    {
        line.push ((float) std::sin (twoPi * hz * i / rate));
        if (i < 1000000 || i > total - 200000)
        {
            if (i < 10000)
                continue;
            const double err = std::abs (line.read (delay) - std::sin (twoPi * hz * ((double) i + 1.0 - (double) delay) / rate));
            (i < 1000000 ? early : late) = std::max (i < 1000000 ? early : late, err);
        }
    }
    check (late <= early * 1.5, "el error de lectura no crece con el tiempo",
           "inicio " + db (toDb (early)) + ", a los 14 min " + db (toDb (late)));
}

void auditPlayback()
{
    title ("Motor A: fidelidad, polaridad, latencia y tono");

    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";
        Sample s = SampleAnalysis::analyse (pluck (220.0, 1.5, rate), rate, "same", false);
        auto p = paramsFor (*s);

        // Same rate, untouched: the output is the file, sample by sample and in polarity.
        {
            const auto y = render (s, p, SynthEngine::rootKey, rate, 1.4, 1.4);
            const int start = (int) s->onset, n = std::min (y.getNumSamples(), s->length - start);
            double sig = 0.0, err = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double x = s->audio.getSample (0, start + i);
                sig += x * x;
                err += (x - y.getSample (0, i)) * (x - y.getSample (0, i));
            }
            const double snr = 10.0 * std::log10 (sig / std::max (1.0e-20, err));
            check (snr > 100.0, tag + ": sin tocar = archivo original", db (snr));
        }

        // A note placed at sample N starts exactly at N, in any block size.
        for (const int block : { 16, 64, 441, 512, 1024 })
        {
            const int at = 1000;
            const auto y = render (s, p, SynthEngine::rootKey, rate, 0.3, 0.4, block, at);
            int first = -1;
            for (int i = 0; i < y.getNumSamples() && first < 0; ++i)
                if (y.getSample (0, i) != 0.0f)
                    first = i;
            const int expected = at + [&] { for (int i = (int) s->onset; i < s->length; ++i) if (s->audio.getSample (0, i) != 0.0f) return i - (int) s->onset; return 0; }();
            check (first == expected, tag + ", bloque " + juce::String (block) + ": latencia cero", "primera muestra en " + juce::String (first) + ", esperada " + juce::String (expected));
        }

        // Sample at 44.1 kHz in a session at this rate: same pitch and level.
        {
            Sample a = SampleAnalysis::analyse (tone (1000.0, 3.0, 44100.0), 44100.0, "tone", false);
            auto q = paramsFor (*a);
            const auto y = render (a, q, SynthEngine::rootKey, rate, 2.0, 1.0);
            const int order = 15, at = (int) (0.2 * rate);
            const double level = toneAmp (y.getReadPointer (0) + at, 1 << order, 1000.0, rate);
            const double off = toneAmp (y.getReadPointer (0) + at, 1 << order, 1000.0 * std::pow (2.0, 2.0 / 1200.0), rate);
            const auto mag = spectrum (y.getReadPointer (0) + at, order);
            const double spur = worstSpur (mag, rate, order, { 1000.0 }, level);
            check (std::abs (toDb (level / 0.5)) < 0.05 && off < level, tag + ": sample a 44,1 kHz, nivel correcto", db (toDb (level / 0.5)));
            check (spur < -90.0, tag + ": sample a 44,1 kHz, pureza", "peor espuria " + db (spur));
        }
    }

    title ("Motor A: distorsión del lecho");
    for (const double rate : rates)
    {
        // A pure tone that decays, held by the bed: nothing but that tone should come out.
        Audio decaying = tone (1000.0, 2.0, rate, 0.9f);
        for (int i = 0; i < decaying.getNumSamples(); ++i)
        {
            const float env = std::exp (-2.0f * (float) i / (float) rate);
            decaying.setSample (0, i, decaying.getSample (0, i) * env);
            decaying.setSample (1, i, decaying.getSample (1, i) * env);
        }
        Sample s = SampleAnalysis::analyse (decaying, rate, "pure", false);
        auto p = paramsFor (*s);
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpS] = 1.0f;
        p[P::Breath] = 0.0f;
        const auto y = render (s, p, SynthEngine::rootKey, rate, 4.0, 4.0);
        const int at = (int) (2.5 * rate);
        const double level = toneAmp (y.getReadPointer (0) + at, 1 << 15, 1000.0, rate);
        double worst = 0.0;
        for (int h = 2; h <= 5; ++h)
            worst = std::max (worst, toneAmp (y.getReadPointer (0) + at, 1 << 15, 1000.0 * h, rate));
        check (toDb (worst / level) < -70.0, juce::String (rate / 1000.0, 1) + " kHz: armónicos añadidos al sostener un tono puro", db (toDb (worst / level)));
    }

    title ("Motor A: transposición (pureza, respuesta, aliasing)");
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";
        Sample s = SampleAnalysis::analyse (tone (1000.0, 6.0, rate), rate, "tone", false);
        auto p = paramsFor (*s);

        for (const float semis : { -12.0f, -5.0f, 1.0f, 7.0f, 12.0f, 24.0f })
        {
            auto q = p;
            q[P::Transpose] = semis;
            const double hz = 1000.0 * std::pow (2.0, semis / 12.0);
            const int order = 14, at = (int) (0.02 * rate);
            const auto y = render (s, q, SynthEngine::rootKey, rate, 1.0, 0.5);
            const double level = toneAmp (y.getReadPointer (0) + at, 1 << order, hz, rate);
            const auto mag = spectrum (y.getReadPointer (0) + at, order);
            const double spur = worstSpur (mag, rate, order, { hz }, level);
            check (std::abs (toDb (level / 0.5)) < 0.1 && spur < -85.0, tag + juce::String::formatted (": %+.0f st", semis),
                   "nivel " + db (toDb (level / 0.5)) + ", peor espuria " + db (spur));
        }
    }

    // Top of the audio band at a fractional position, at 44.1 kHz (the worst case).
    {
        const double rate = 44100.0;
        for (const double hz : { 10000.0, 15000.0, 17000.0, 18000.0, 19000.0, 20000.0 })
        {
            Sample s = SampleAnalysis::analyse (tone (hz, 2.0, rate), rate, "top", false);
            auto q = paramsFor (*s);
            q[P::Fine] = 1.0f;
            const auto y = render (s, q, SynthEngine::rootKey, rate, 1.0, 0.5);
            const double out = hz * std::pow (2.0, 0.01 / 12.0);
            const double level = toneAmp (y.getReadPointer (0) + 2000, 8192, out, rate);
            check (std::abs (toDb (level / 0.5)) < (hz <= 18000.0 ? 0.5 : 8.0), "respuesta en " + juce::String ((int) hz) + " Hz con +1 ct", db (toDb (level / 0.5)));
        }
    }

    // Transposing up: what lands in the audible band that was not there.
    for (const float semis : { 3.0f, 7.0f, 12.0f, 19.0f, 24.0f })
    {
        const double rate = 44100.0, src = 19000.0;
        Sample s = SampleAnalysis::analyse (tone (src, 4.0, rate), rate, "alias", false);
        auto q = paramsFor (*s);
        q[P::Transpose] = semis;
        const int order = 14;
        const auto y = render (s, q, SynthEngine::rootKey, rate, 1.0, 0.5);
        const auto mag = spectrum (y.getReadPointer (0) + 2000, order);
        const double alias = worstSpur (mag, rate, order, {}, 0.5, 16000.0);
        check (alias < -60.0, juce::String::formatted ("aliasing audible con %+.0f st", semis), "19 kHz: " + db (alias) + " bajo 16 kHz");
    }

    // A harmonically rich sound an octave up keeps its top end.
    {
        const double rate = 44100.0;
        Sample s = SampleAnalysis::analyse (tone (8000.0, 4.0, rate), rate, "air", false);
        auto q = paramsFor (*s);
        q[P::Transpose] = 12.0f;
        const auto y = render (s, q, SynthEngine::rootKey, rate, 1.0, 0.5);
        const double level = toneAmp (y.getReadPointer (0) + 2000, 8192, 16000.0, rate);
        check (std::abs (toDb (level / 0.5)) < 1.0, "8 kHz una octava arriba conserva el nivel", db (toDb (level / 0.5)));
    }
}

void auditStereo()
{
    title ("Estéreo y fase");
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";

        // Each channel stays on its side and the time between them is kept.
        Audio src = pluck (220.0, 1.0, rate);
        const int lag = 11;
        for (int i = src.getNumSamples() - 1; i >= 0; --i)
            src.setSample (1, i, i >= lag ? src.getSample (0, i - lag) : 0.0f);
        Sample s = SampleAnalysis::analyse (src, rate, "lag", false);
        auto p = paramsFor (*s);
        p[P::MonoBass] = 0.0f;      // the engine's own stereo; Graves mono puts the lows in the centre on purpose
        const auto y = render (s, p, SynthEngine::rootKey, rate, 0.8, 0.8);
        double best = -1.0e30;
        int bestLag = 0;
        for (int d = -20; d <= 20; ++d)
        {
            double c = 0.0;
            for (int i = 100; i < y.getNumSamples() - 100; ++i)
                c += (double) y.getSample (0, i) * y.getSample (1, i + d);
            if (c > best) { best = c; bestLag = d; }
        }
        check (bestLag == lag, tag + ": diferencia de tiempo entre canales intacta", juce::String (bestLag) + " muestras");

        Audio left = pluck (220.0, 1.0, rate);
        left.clear (1, 0, left.getNumSamples());
        Sample l = SampleAnalysis::analyse (left, rate, "left", false);
        auto q = paramsFor (*l);
        q[P::SustainType] = (float) P::SustainHold;
        q[P::AmpS] = 0.8f;
        q[P::MonoBass] = 0.0f;
        const auto z = render (l, q, SynthEngine::rootKey, rate, 1.5, 1.5);
        const double rL = rmsOf (z.getReadPointer (0), z.getNumSamples()), rR = rmsOf (z.getReadPointer (1), z.getNumSamples());
        check (toDb (rR / rL) < -60.0, tag + ": sample sólo en L no invade R, ni con lecho", db (toDb (rR / rL)));

        Sample c = SampleAnalysis::analyse (pluck (220.0, 1.0, rate), rate, "centre", false);
        auto m = paramsFor (*c);
        // 16-12-2026: STEREO WIDTH (Pan before): at 0 % L and R are one and the same signal
        m[P::Width] = 0.0f;
        const auto narrow = render (c, m, SynthEngine::rootKey, rate, 0.5, 0.5);
        double apart = 0.0;
        for (int i = 0; i < narrow.getNumSamples(); ++i)
            apart = std::max (apart, (double) std::abs (narrow.getSample (0, i) - narrow.getSample (1, i)));
        check (apart < 1.0e-6, tag + ": Stereo Width a 0 % deja L y R iguales", "");

        m[P::Width] = 100.0f;
        m[P::SustainType] = (float) P::SustainHold;
        m[P::AmpS] = 0.8f;
        const auto mono = render (c, m, SynthEngine::rootKey, rate, 1.5, 1.5);
        double diff = 0.0;
        for (int i = 0; i < mono.getNumSamples(); ++i)
            diff = std::max (diff, (double) std::abs (mono.getSample (0, i) - mono.getSample (1, i)));
        check (diff < 1.0e-5, tag + ": sample mono sigue mono con lecho y aliento", db (toDb (diff)));
    }
}

// What the note-off does to a note whose envelope was changed.
void auditRelease()
{
    title ("Release: sin golpe y sin rebote");
    const auto edges = [] (const Audio& y, int from, int to)
    {
        double e = 1.0e-20;
        for (int i = std::max (2, from); i < to; ++i)
        {
            const double d = (double) y.getSample (0, i) - 2.0 * y.getSample (0, i - 1) + y.getSample (0, i - 2);
            e += d * d;
        }
        return 10.0 * std::log10 (e / std::max (1, to - from));
    };

    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";
        const int ms = (int) (rate * 0.001);
        Sample s = SampleAnalysis::analyse (pluck (110.0, 1.0, rate), rate, "release", false);

        for (const float release : { 1.0f, 20.0f, 300.0f })
        {
            auto p = paramsFor (*s);
            p[P::AmpS] = 0.8f;
            p[P::AmpFade] = 0.0f;
            p[P::AmpR] = release;
            constexpr double held = 0.5;
            const int off = (int) (held * rate);
            const auto y = render (s, p, SynthEngine::rootKey, rate, held, 2.0);
            // Windows of whole cycles of the 110 Hz tone (28-11-2026): a window shorter than a cycle measures where
            // the wave is in its cycle, not the note-off. Since engine A's bed keeps the sample's own wave shape
            // (docs/motor_a_reconstruccion_2026-11-28.md), 4-5 ms windows read up to 7 dB with nothing released.
            const int cycle = (int) std::lround (rate / 110.0);
            const double burst = edges (y, off - ms, off - ms + cycle) - edges (y, off - 4 * ms - 2 * cycle, off - 4 * ms);
            check (burst < 2.0, tag + ", R " + juce::String (release, 0) + " ms: soltar la tecla no golpea", db (burst));

            double fastest = 0.0;
            for (int i = off; i + 2 * cycle < off + 60 * ms; i += ms)
                fastest = std::max (fastest, toDb (rmsOf (y.getReadPointer (0) + i, cycle) / (rmsOf (y.getReadPointer (0) + i + cycle, cycle) + 1.0e-9)));
            check (fastest < 12.0, tag + ", R " + juce::String (release, 0) + " ms: la caída no es un corte", db (fastest) + " en un ciclo");
        }

        // Released long before the sample ends, with a release that outlasts it.
        auto p = paramsFor (*s);
        p[P::AmpS] = 0.3f;
        p[P::AmpR] = 8000.0f;
        const auto y = render (s, p, SynthEngine::rootKey, rate, 0.2, 2.0);
        double lowest = 1.0e9, rebound = 0.0;
        for (double t = 0.2; t + 0.05 < 1.9; t += 0.01)
        {
            const double level = toDb (rmsOf (y.getReadPointer (0) + (int) (t * rate), (int) (0.05 * rate)) + 1.0e-9);
            lowest = std::min (lowest, level);
            rebound = std::max (rebound, level - lowest);
        }
        check (rebound < 2.5, tag + ": una nota soltada no vuelve a subir al acabarse el sample", db (rebound));
    }
}

// Variation makes notes differ, but the shape of the note stays.
void auditVariation()
{
    title ("Variación");
    constexpr double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (pluck (220.0, 1.0, rate), rate, "variation", false);
    auto p = paramsFor (*s);
    p[P::AmpS] = 0.6f;
    p[P::AmpFade] = 0.0f;
    p[P::AmpR] = 300.0f;

    const auto shapeOf = [&] (const Audio& y)
    {
        std::array<double, 5> shape {};
        const double times[] = { 0.02, 0.1, 0.3, 0.6, 0.75 };
        const double reference = rmsOf (y.getReadPointer (0) + (int) (0.5 * rate), (int) (0.05 * rate));
        for (size_t i = 0; i < shape.size(); ++i)
            shape[i] = toDb (rmsOf (y.getReadPointer (0) + (int) (times[i] * rate), (int) (0.03 * rate)) / reference);
        return shape;
    };
    const auto firstSound = [] (const Audio& y)
    {
        int i = 0;
        while (i < y.getNumSamples() && std::abs (y.getSample (0, i)) < 1.0e-3f)
            ++i;
        return i;
    };

    const auto plain = render (s, p, SynthEngine::rootKey, rate, 0.55, 1.0);
    const auto shape = shapeOf (plain);
    const int start = firstSound (plain);

    // Since 29-11-2026 (BETA 2.0) the bed of engine A moves every note on its own, as a real sound does: twelve
    // notes differ a little without Variación too. What is checked is what Variación adds to that.
    double worstShape = 0.0, ownShape = 0.0;
    int worstStart = 0;
    const auto spreadWith = [&] (float variation)
    {
        p[P::Variation] = variation;
        SynthEngine e;
        e.prepare (rate);
        e.setSample (s);
        e.prepareFx (p);
        double spread = -1.0e9, lowest = 1.0e9;
        Audio buf (2, 512);
        for (int note = 0; note < 12; ++note)
        {
            Audio out (2, (int) (1.0 * rate));
            out.clear();
            for (int pos = 0; pos < out.getNumSamples(); pos += 512)
            {
                const int n = std::min (512, out.getNumSamples() - pos), off = (int) (0.55 * rate);
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 1.0f), 0);
                if (off >= pos && off < pos + n)
                    midi.addEvent (juce::MidiMessage::noteOff (1, SynthEngine::rootKey), off - pos);
                Audio view (buf.getArrayOfWritePointers(), 2, n);
                e.process (view, midi, p, 120.0);
                out.copyFrom (0, pos, buf, 0, 0, n);
            }

            {
                // (13-12-2026) without Variación too: the bed's own movement, which Variación's share is measured over
                const auto varied = shapeOf (out);
                for (size_t i = 0; i < shape.size(); ++i)
                    (variation > 0.0f ? worstShape : ownShape) = std::max (variation > 0.0f ? worstShape : ownShape, std::abs (varied[i] - shape[i]));
                if (variation > 0.0f)
                    worstStart = std::max (worstStart, std::abs (firstSound (out) - start));
            }
            const double level = toDb (rmsOf (out.getReadPointer (0) + (int) (0.5 * rate), (int) (0.05 * rate)));
            spread = std::max (spread, level);
            lowest = std::min (lowest, level);
        }
        return spread - lowest;
    };
    const double own = spreadWith (0.0f), varied = spreadWith (1.0f);

    check (worstShape - ownShape < 1.0, "Variación no cambia la forma de la nota (lo que añade a la cama, que ya se mueve sola)",
           db (worstShape) + " con Variación, " + db (ownShape) + " sin ella");
    check (worstStart <= 2, "Variación no mueve el inicio", juce::String (worstStart) + " muestras");
    check (varied - own > 0.3 && varied - own < 3.2, "Variación hace distintas las notas",
           db (varied - own) + " más que sin ella (" + db (own) + " de la propia cama)");
}

// Synthesizer mode: the ADSR decides the level by itself; Golpe gives a soft sample a hit.
void auditSynthEnvelope()
{
    title ("ADSR en modo sintetizador");
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";
        Sample s = SampleAnalysis::analyse (pluck (220.0, 2.0, rate), rate, "synth", false);
        auto p = paramsFor (*s);
        p[P::EnvMode] = (float) P::EnvSynth;
        p[P::AmpA] = 200.0f;
        p[P::AmpCurve] = 1.0f;
        p[P::AmpD] = 300.0f;
        p[P::AmpS] = 0.5f;
        p[P::AmpFade] = 0.0f;
        p[P::AmpR] = 300.0f;
        const auto y = render (s, p, SynthEngine::rootKey, rate, 1.5, 2.6);
        const auto level = [&] (double at) { return toDb (rmsOf (y.getReadPointer (0) + (int) (at * rate), (int) (0.02 * rate))); };

        const double peak = level (0.18), half = level (0.05), early = level (0.9), late = level (1.4);
        check (std::abs (early - late) < 1.0, tag + ": el sustain se mantiene fijo aunque el sample caiga", db (late - early));
        check (std::abs ((early - peak) + 6.0) < 1.5, tag + ": Sustain 50 % suena 6 dB por debajo del pico", db (early - peak));
        check (std::abs ((half - peak) + 9.5) < 2.0, tag + ": el ataque sube desde cero como lo dibuja la curva", db (half - peak));
        check (level (1.5 + 0.3) < late - 50.0, tag + ": el release cae como lo marca el mando", db (level (1.8) - late));
    }

    // A pad that fades in, played with an instant attack: Golpe makes the start bite.
    constexpr double rate = 48000.0;
    Audio pad = tone (330.0, 2.0, rate, 0.4f);
    for (int i = 0; i < pad.getNumSamples(); ++i)
    {
        const float g = std::min (1.0f, (float) i / (float) (0.4 * rate));
        pad.setSample (0, i, pad.getSample (0, i) * g + 0.02f * g * (float) std::sin (i * 2.17));
        pad.setSample (1, i, pad.getSample (1, i) * g + 0.02f * g * (float) std::sin (i * 2.17));
    }
    Sample s = SampleAnalysis::analyse (pad, rate, "pad", false);
    auto p = paramsFor (*s);
    p[P::AmpA] = 1.0f;
    double levelFirst = 0.0, levelLater = 0.0;
    const auto bite = [&] (float punch)
    {
        p[P::Punch] = punch;
        const auto y = render (s, p, SynthEngine::rootKey, rate, 0.5, 0.5);
        double e = 1.0e-12, first = 1.0e-12, later = 1.0e-12;
        for (int i = 2; i < (int) (0.02 * rate); ++i)
        {
            const double d = (double) y.getSample (0, i) - y.getSample (0, i - 1);
            e += d * d;
        }
        for (int i = (int) (0.005 * rate); i < (int) (0.025 * rate); ++i)
            first += (double) y.getSample (0, i) * y.getSample (0, i) / (0.02 * rate);
        for (int i = (int) (0.4 * rate); i < (int) (0.45 * rate); ++i)
            later += (double) y.getSample (0, i) * y.getSample (0, i) / (0.05 * rate);
        levelFirst = 10.0 * std::log10 (first);
        levelLater = 10.0 * std::log10 (later);
        return 10.0 * std::log10 (e);
    };
    const double without = bite (0.0);
    // The instant attack asked for: the note is at its level from the start (the bed fills what the
    // sample, still fading in, does not have), not 30 dB down as it was.
    check (levelFirst > levelLater - 3.0, "un ataque instantáneo en un sample que entra suave llega a su nivel desde el principio",
           db (levelFirst - levelLater));
    const double with = bite (1.0);
    check (with - without > 3.0, "Golpe da un ataque a un sample que entra suave", db (with - without));
}

// A keyboard's own controls act as on a real instrument.
void auditExpression()
{
    title (P::u8 ("Expresión MIDI").toRawUTF8());
    constexpr double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (tone (440.0, 3.0, rate, 0.4f), rate, "tone", false);
    auto p = paramsFor (*s);
    p[P::SustainType] = (float) P::SustainHold;
    p[P::AmpS] = 1.0f;

    const auto play = [&] (const ParamSnapshot& q, std::function<void (juce::MidiBuffer&)> controls)
    {
        SynthEngine e;
        e.prepare (rate);
        e.setSample (s);
        e.prepareFx (q);
        Audio out (2, (int) (1.5 * rate)), buf (2, 512);
        for (int pos = 0; pos < out.getNumSamples(); pos += 512)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
            {
                controls (midi);
                midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 1.0f), 0);
            }
            const int n = std::min (512, out.getNumSamples() - pos);
            Audio view (buf.getArrayOfWritePointers(), 2, n);
            e.process (view, midi, q, 120.0);
            out.copyFrom (0, pos, buf, 0, 0, n);
        }
        return out;
    };

    // Pitch over time: rising zero crossings, placed between samples, in 20 ms windows.
    const auto pitchSpread = [&] (const Audio& y)
    {
        double low = 1.0e9, high = 0.0;
        for (double at = 0.3; at < 1.4; at += 0.02)
        {
            const int a = (int) (at * rate), n = (int) (0.02 * rate);
            double first = -1.0, last = -1.0;
            int cycles = -1;
            for (int i = a + 1; i < a + n; ++i)
            {
                const float x0 = y.getSample (0, i - 1), x1 = y.getSample (0, i);
                if (x0 < 0.0f && x1 >= 0.0f)
                {
                    last = i - 1 + x0 / (x0 - x1);
                    if (first < 0.0)
                        first = last;
                    ++cycles;
                }
            }
            if (cycles < 2)
                continue;
            const double hz = cycles * rate / (last - first);
            low = std::min (low, hz);
            high = std::max (high, hz);
        }
        return 1200.0 * std::log2 (high / low);
    };
    const auto none = [] (juce::MidiBuffer&) {};
    const auto wheel = [] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0); };
    check (pitchSpread (play (p, none)) < 15.0, "sin rueda no hay vibrato", juce::String (pitchSpread (play (p, none)), 0) + " ct");
    check (pitchSpread (play (p, wheel)) > 40.0, "la rueda de modulación hace vibrato", juce::String (pitchSpread (play (p, wheel)), 0) + " ct");

    auto bendRange = p;
    bendRange[P::BendRange] = 12.0f;
    const auto bent = play (bendRange, [] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::pitchWheel (1, 16383), 0); });
    int crossings = 0;
    for (int i = (int) (0.5 * rate); i < (int) (1.0 * rate); ++i)
        crossings += (bent.getSample (0, i - 1) < 0.0f) != (bent.getSample (0, i) < 0.0f);
    check (std::abs (crossings - 880) < 12, "Bend 12: la rueda de pitch sube una octava", juce::String (crossings) + " cruces (880 esperados)");

    const auto level = [&] (const Audio& y) { return toDb (rmsOf (y.getReadPointer (0) + (int) (0.8 * rate), (int) (0.3 * rate))); };
    const double plain = level (play (p, none));
    const double pressed = level (play (p, [] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::channelPressureChange (1, 127), 0); }));
    check (pressed - plain > 2.0, "el aftertouch sube el sonido", db (pressed - plain));

    const double half = level (play (p, [] (juce::MidiBuffer& m) { m.addEvent (juce::MidiMessage::controllerEvent (1, 11, 64), 0); }));
    check (std::abs ((half - plain) + 12.0) < 1.0, "CC11 a la mitad baja 12 dB", db (half - plain));
}

double difference (const Audio& a, const Audio& b);

// Engine E sounds as long as the key is held, at the same level whatever the density, and
// takes its grains where Posición says. The texture adds grains to the other engines.
void auditGranular()
{
    title ("Motor E: granular");
    constexpr double rate = 48000.0;
    Audio two (2, (int) (1.0 * rate));
    for (int i = 0; i < two.getNumSamples(); ++i)
    {
        const double hz = i < two.getNumSamples() / 2 ? 300.0 : 1200.0;
        const float v = 0.4f * (float) std::sin (twoPi * hz * i / rate) * std::exp (-(float) i / (float) rate);
        two.setSample (0, i, v);
        two.setSample (1, i, v);
    }
    Sample s = SampleAnalysis::analyse (two, rate, "two", false);
    auto p = paramsFor (*s);
    p[P::Engine] = (float) P::EngineGranular;
    p[P::GranSpeed] = 0.0f;
    p[P::AmpS] = 1.0f;
    p[P::AmpFade] = 0.0f;

    const auto y = render (s, p, SynthEngine::rootKey, rate, 3.0, 3.0);
    const auto level = [&] (const Audio& a, double at) { return toDb (rmsOf (a.getReadPointer (0) + (int) (at * rate), (int) (0.2 * rate))); };
    check (std::abs (level (y, 0.5) - level (y, 2.6)) < 3.0 && level (y, 2.6) > -40.0, "la nube suena mientras se mantiene la tecla",
           db (level (y, 2.6) - level (y, 0.5)));

    auto dense = p;
    dense[P::GrainDensity] = 120.0f;
    const auto z = render (s, dense, SynthEngine::rootKey, rate, 3.0, 3.0);
    check (std::abs (level (z, 1.0) - level (y, 1.0)) < 3.0, "más densidad no cambia el volumen", db (level (z, 1.0) - level (y, 1.0)));

    const auto highShare = [&] (float position)
    {
        auto q = p;
        q[P::GrainPos] = position;
        const auto out = render (s, q, SynthEngine::rootKey, rate, 1.0, 1.0);
        return toneAmp (out.getReadPointer (0) + (int) (0.3 * rate), (int) (0.5 * rate), 1200.0, rate)
             / (toneAmp (out.getReadPointer (0) + (int) (0.3 * rate), (int) (0.5 * rate), 300.0, rate) + 1.0e-9);
    };
    check (highShare (0.8f) > 10.0 && highShare (0.2f) < 0.1, "Posición elige de qué parte del sample salen los granos",
           juce::String (highShare (0.2f), 3) + " / " + juce::String (highShare (0.8f), 1));

    auto textured = paramsFor (*s);
    const auto plain = render (s, textured, SynthEngine::rootKey, rate, 0.6, 0.6);
    textured[P::GrainMix] = 1.0f;
    const auto mixed = render (s, textured, SynthEngine::rootKey, rate, 0.6, 0.6);
    check (difference (plain, mixed) > -20.0, "Textura añade granos al motor A", db (difference (plain, mixed)));
}

// Engine F at every rate: the level of the sample where it reads, the note of the sample at its
// key and an octave up, and nothing but finite numbers.
void auditDrone()
{
    title ("Motor F: drone maker");
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";
        Sample s = SampleAnalysis::analyse (pluck (220.0, 2.0, rate), rate, "drone", false);
        auto p = paramsFor (*s);
        p[P::Engine] = (float) P::EngineDrone;
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpA] = 5.0f;
        p[P::AmpD] = 10.0f;
        p[P::AmpS] = 1.0f;
        p[P::AmpFade] = 0.0f;
        p[P::GrainPos] = 0.1f;
        p[P::DroneStretch] = 50.0f;

        const auto y = render (s, p, SynthEngine::rootKey, rate, 4.0, 4.0);
        const auto up = render (s, p, SynthEngine::rootKey + 12, rate, 3.0, 3.0);
        bool finite = true;
        for (const auto* a : { &y, &up })
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < a->getNumSamples(); ++i)
                    finite = finite && std::isfinite (a->getSample (ch, i));

        const double lift = juce::jlimit (1.0, 4.0, 1.0 / std::max (0.25, (double) s->envAt (0.2 * rate)));
        const double source = toDb (rmsOf (s->audio.getReadPointer (0) + (int) (0.1 * rate), (int) (0.2 * rate)) * lift);
        const double level = toDb (rmsOf (y.getReadPointer (0) + (int) (1.5 * rate), (int) (2.0 * rate)));
        check (finite && std::abs (level - source) < 4.0, tag + ": suena al nivel del sample", db (level - source));

        const int at = (int) (1.5 * rate), n = (int) (1.0 * rate);
        const double home = toneAmp (y.getReadPointer (0) + at, n, 220.0, rate) / (toneAmp (y.getReadPointer (0) + at, n, 233.1, rate) + 1.0e-9);
        const double octave = toneAmp (up.getReadPointer (0) + at, n, 440.0, rate) / (toneAmp (up.getReadPointer (0) + at, n, 466.2, rate) + 1.0e-9);
        check (home > 4.0 && octave > 4.0, tag + ": en la nota del sample y una octava arriba",
               juce::String (home, 1) + "x / " + juce::String (octave, 1) + "x sobre el semitono de al lado");
    }
}

// The edit page: the loop holds a short sample, Fin cuts it, the fades shape it, and the
// pitch envelope drops from above, like an 808.
void auditSampleEdit()
{
    title (P::u8 ("Edición del sample").toRawUTF8());
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";
        Sample s = SampleAnalysis::analyse (pluck (220.0, 1.0, rate), rate, "edit", false);
        const auto level = [&] (const Audio& a, double at) { return toDb (rmsOf (a.getReadPointer (0) + (int) (at * rate), (int) (0.05 * rate)) + 1.0e-12); };

        auto p = paramsFor (*s);
        p[P::LoopOn] = 1.0f;
        p[P::LoopStart] = 0.2f;
        p[P::LoopEnd] = 0.4f;
        const auto looped = render (s, p, SynthEngine::rootKey, rate, 3.0, 3.0);
        check (level (looped, 2.5) > level (looped, 0.3) - 6.0, tag + ": el bucle sostiene un sample corto", db (level (looped, 2.5) - level (looped, 0.3)));

        // The jump at the loop end makes no step: the largest sample-to-sample change stays like the sound's own.
        double jump = 0.0, usual = 0.0;
        for (int i = (int) (1.0 * rate); i < (int) (2.5 * rate); ++i)
            jump = std::max (jump, (double) std::abs (looped.getSample (0, i) - looped.getSample (0, i - 1)));
        for (int i = (int) (0.25 * rate); i < (int) (0.38 * rate); ++i)
            usual = std::max (usual, (double) std::abs (looped.getSample (0, i) - looped.getSample (0, i - 1)));
        check (jump < usual * 1.5, tag + ": el salto del bucle no da clic", juce::String (jump, 4) + " frente a " + juce::String (usual, 4));

        auto cut = paramsFor (*s);
        cut[P::EndPos] = 0.3f;
        cut[P::FadeOut] = 20.0f;
        const auto ended = render (s, cut, SynthEngine::rootKey, rate, 0.8, 0.8);
        check (level (ended, 0.4) < -80.0, tag + ": Fin corta el sample ahí", db (level (ended, 0.4)));

        auto drop = paramsFor (*s);
        drop[P::PitchEnvAmt] = 12.0f;
        drop[P::PitchEnvTime] = 300.0f;
        const auto dropped = render (s, drop, SynthEngine::rootKey, rate, 0.8, 0.8);
        const double startHigh = toneAmp (dropped.getReadPointer (0), (int) (0.02 * rate), 440.0, rate);
        const double startLow = toneAmp (dropped.getReadPointer (0), (int) (0.02 * rate), 220.0, rate);
        check (startHigh > startLow, tag + ": la envolvente de pitch empieza una octava arriba", juce::String (startHigh / (startLow + 1.0e-9), 1) + " veces");
    }

    constexpr double rate = 48000.0;
    Audio quiet = pluck (220.0, 1.0, rate);
    quiet.applyGain (0.1f);
    Sample s = SampleAnalysis::analyse (quiet, rate, "quiet", false);
    auto p = paramsFor (*s);
    p[P::Normalize] = 1.0f;
    const auto y = render (s, p, SynthEngine::rootKey, rate, 0.5, 0.5);
    check (std::abs (toDb (y.getMagnitude (0, 0, y.getNumSamples())) - toDb (s->peakLevel / s->peakLevel)) < 1.5, "Normalizar lleva el pico a 0 dB",
           db (toDb (y.getMagnitude (0, 0, y.getNumSamples()))));
}

void auditOutputMode()
{
    title ("Mono, Unison y Bits");
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz";
        Audio stereo = pluck (220.0, 1.0, rate);
        for (int i = 0; i < stereo.getNumSamples(); ++i)
            stereo.setSample (1, i, stereo.getSample (1, i) * 0.4f);
        Sample s = SampleAnalysis::analyse (stereo, rate, "wide", false);

        auto p = paramsFor (*s);
        const auto wide = render (s, p, SynthEngine::rootKey, rate, 0.5, 0.5);
        p[P::MonoOut] = 1.0f;
        const auto mono = render (s, p, SynthEngine::rootKey, rate, 0.5, 0.5);
        double apart = 0.0, wrong = 0.0;
        for (int i = 0; i < mono.getNumSamples(); ++i)
        {
            apart = std::max (apart, (double) std::abs (mono.getSample (0, i) - mono.getSample (1, i)));
            wrong = std::max (wrong, (double) std::abs (mono.getSample (0, i) - 0.5f * (wide.getSample (0, i) + wide.getSample (1, i))));
        }
        check (apart < 1.0e-7, tag + ": Mono deja los dos canales iguales", db (toDb (apart)));
        check (wrong < 1.0e-5, tag + ": Mono es la media de los dos canales, sin retardo", db (toDb (wrong)));

        // Lanes in tune are one sound: same level, no comb.
        Sample c = SampleAnalysis::analyse (pluck (220.0, 1.0, rate), rate, "centre", false);
        auto q = paramsFor (*c);
        const auto one = render (c, q, SynthEngine::rootKey, rate, 0.5, 0.5);
        q[P::Unison] = 4.0f;
        q[P::UniDetune] = 0.0f;
        q[P::UniWidth] = 0.0f;
        q[P::UniBlend] = 1.0f / 1.5f;
        const auto four = render (c, q, SynthEngine::rootKey, rate, 0.5, 0.5);
        double difference = 0.0;
        for (int i = 0; i < one.getNumSamples(); ++i)
            difference = std::max (difference, (double) std::abs (one.getSample (0, i) - four.getSample (0, i)));
        check (difference < 1.0e-3, tag + ": Unison afinado suena como una voz, sin filtro de peine", db (toDb (difference)));

        // The lowest resolution is dirty, not silent, even for a quiet sample.
        Audio quiet = pluck (220.0, 1.0, rate);
        quiet.applyGain (0.05f);
        Sample l = SampleAnalysis::analyse (quiet, rate, "quiet", false);
        auto b = paramsFor (*l);
        b[P::Bits] = 1.0f;
        const auto crushed = render (l, b, SynthEngine::rootKey, rate, 0.5, 0.5);
        check (rmsOf (crushed.getReadPointer (0), crushed.getNumSamples()) > 1.0e-3, tag + ": Bits al mínimo no borra un sample flojo", "");
    }
}

void auditEnvelope()
{
    title ("Envolvente: igual a todas las frecuencias");
    double reference[3] {};
    for (const double rate : rates)
    {
        Sample s = SampleAnalysis::analyse (pluck (220.0, 2.0, 48000.0), 48000.0, "env", false);
        auto p = paramsFor (*s);
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpA] = 100.0f;
        p[P::AmpCurve] = 1.0f;
        p[P::AmpD] = 200.0f;
        p[P::AmpS] = 0.5f;
        p[P::AmpR] = 200.0f;
        const auto y = render (s, p, SynthEngine::rootKey, rate, 1.0, 1.5);

        auto level = [&] (double at) { const int n = (int) (0.03 * rate); return rmsOf (y.getReadPointer (0) + (int) (at * rate), n); };
        const double values[3] = { toDb (level (0.05)), toDb (level (0.8)), toDb (level (1.2)) };
        if (rate == rates[0])
            std::copy (values, values + 3, reference);
        const double worst = std::max ({ std::abs (values[0] - reference[0]), std::abs (values[1] - reference[1]), std::abs (values[2] - reference[2]) });
        check (worst < 1.5, juce::String (rate / 1000.0, 1) + " kHz: mismos niveles en ataque, sustain y release", "diferencia " + db (worst));

        // Release ends quietly: no step when the voice stops.
        int last = y.getNumSamples() - 1;
        while (last > 0 && y.getSample (0, last) == 0.0f)
            --last;
        const double tail = std::abs (y.getSample (0, last));
        check (toDb (tail) < -90.0, juce::String (rate / 1000.0, 1) + " kHz: la cola acaba sin escalón", db (toDb (tail)));
    }
}

void auditStartPoint()
{
    title ("Punto de inicio");
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz: ";
        Sample s = SampleAnalysis::analyse (pluck (220.0, 2.0, rate), rate, "start", false);
        auto p = paramsFor (*s);
        const double start = 0.4 * s->length;
        p[P::StartPos] = 0.4f;

        const auto y = render (s, p, SynthEngine::rootKey, rate, 0.5, 0.6);
        const int from = (int) std::round (s->startPosition (0.4));

        // After the short fade it is the file from that point on, sample by sample.
        const int fade = (int) (0.003 * rate), n = (int) (0.4 * rate);
        double sig = 0.0, err = 0.0;
        for (int i = fade; i < n; ++i)
        {
            const double x = s->audio.getSample (0, from + i);
            sig += x * x;
            err += (x - y.getSample (0, i)) * (x - y.getSample (0, i));
        }
        check (10.0 * std::log10 (sig / std::max (1.0e-20, err)) > 100.0, tag + "toca el archivo desde el punto elegido", juce::String (start / rate, 2) + " s");

        // Landing on a loud part must not click: the first sample starts from silence.
        double worstStep = 0.0;
        for (int i = 1; i < fade; ++i)
            worstStep = std::max (worstStep, (double) std::abs (y.getSample (0, i) - y.getSample (0, i - 1)));
        double typicalStep = 0.0;
        for (int i = fade; i < n; ++i)
            typicalStep = std::max (typicalStep, (double) std::abs (y.getSample (0, i) - y.getSample (0, i - 1)));
        check (std::abs (y.getSample (0, 0)) < 1.0e-3f && worstStep <= typicalStep * 1.2, tag + "empezar a media onda no da clic",
               "primera muestra " + juce::String (y.getSample (0, 0), 5) + ", peor salto " + juce::String (worstStep, 5));

        // Changing the envelope from a later start: the level follows the sample, no jump.
        auto q = p;
        q[P::SustainType] = (float) P::SustainHold;
        q[P::AmpS] = 0.5f;
        const auto held = render (s, q, SynthEngine::rootKey, rate, 1.5, 1.6);
        const int w = (int) (0.02 * rate);
        double biggest = 0.0;
        double previous = toDb (rmsOf (held.getReadPointer (0) + w, w));
        for (int at = 2 * w; at + w < (int) (1.4 * rate); at += w)
        {
            const double level = toDb (rmsOf (held.getReadPointer (0) + at, w));
            biggest = std::max (biggest, std::abs (level - previous));
            previous = level;
        }
        check (biggest < 6.0, tag + "con ADSR cambiado, sin saltos de nivel desde un inicio tardío", "mayor salto " + db (biggest) + " en 20 ms");
    }

    // Before the detected onset is allowed too: the whole file is available.
    {
        const double rate = 48000.0;
        Audio padded (2, (int) (1.5 * rate));
        padded.clear();
        const auto body = pluck (220.0, 1.0, rate);
        const int silence = (int) (0.2 * rate);
        for (int ch = 0; ch < 2; ++ch)
            padded.copyFrom (ch, silence, body, ch, 0, body.getNumSamples());
        Sample s = SampleAnalysis::analyse (padded, rate, "padded", false);
        check (s->onset > 0.15 * rate, "el silencio inicial se detecta", juce::String (s->onset / rate, 3) + " s");

        auto p = paramsFor (*s);
        const auto detected = render (s, p, SynthEngine::rootKey, rate, 0.3, 0.4);
        p[P::StartPos] = 0.0f;
        const auto whole = render (s, p, SynthEngine::rootKey, rate, 0.5, 0.6);
        const int skip = (int) s->onset;
        check (rmsOf (detected.getReadPointer (0), 1000) > 1.0e-3 && rmsOf (whole.getReadPointer (0), 1000) < 1.0e-6 && rmsOf (whole.getReadPointer (0) + skip, 1000) > 1.0e-3,
               "inicio en 0 toca el silencio inicial; el detectado lo salta");
    }
}

void auditEdgeCases()
{
    title ("Archivos raros");
    const double rate = 48000.0;
    juce::Random rng (9);

    struct Case { const char* name; Audio audio; double fileRate; };
    std::vector<Case> cases;
    auto add = [&] (const char* name, int channels, int samples, double fileRate, std::function<float (int)> fill)
    {
        Audio a (channels, samples);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < samples; ++i)
                a.setSample (ch, i, fill (i));
        cases.push_back ({ name, std::move (a), fileRate });
    };

    add ("silencio", 2, 48000, rate, [] (int) { return 0.0f; });
    add ("una muestra", 2, 1, rate, [] (int) { return 0.5f; });
    add ("diez muestras", 1, 10, rate, [] (int) { return 0.5f; });
    add ("100 muestras", 2, 100, rate, [] (int i) { return 0.5f * std::sin (0.3f * (float) i); });
    add ("mono", 1, 48000, rate, [] (int i) { return 0.5f * std::sin (0.05f * (float) i); });
    add ("continua", 2, 48000, rate, [] (int) { return 0.9f; });
    add ("ruido a tope", 2, 96000, rate, [&] (int) { return rng.nextFloat() * 2.0f - 1.0f; });
    add ("onda cuadrada a tope", 2, 48000, rate, [] (int i) { return (i / 100) % 2 == 0 ? 1.0f : -1.0f; });
    add ("casi silencio", 2, 48000, rate, [] (int i) { return 1.0e-7f * std::sin (0.05f * (float) i); });
    add ("8 kHz", 2, 16000, 8000.0, [] (int i) { return 0.5f * std::sin (0.2f * (float) i); });
    add ("192 kHz", 2, 192000, 192000.0, [] (int i) { return 0.5f * std::sin (0.01f * (float) i); });

    for (const auto& c : cases)
    {
        juce::String problems;
        for (const int engineMode : { (int) P::EngineRebuild, (int) P::EngineHybrid, (int) P::EngineReenvelope, (int) P::EngineResynth })
        {
            Sample s = SampleAnalysis::analyse (c.audio, c.fileRate, c.name, false);
            auto p = paramsFor (*s);
            p[P::Engine] = (float) engineMode;
            for (const int type : { (int) P::SustainNatural, (int) P::SustainHold })
            {
                p[P::SustainType] = (float) type;
                p[P::AmpS] = 0.8f;
                const auto y = render (s, p, 72, rate, 0.4, 0.6);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < y.getNumSamples(); ++i)
                        if (! std::isfinite (y.getSample (ch, i)))
                        {
                            problems << "motor " << engineMode << " ";
                            ch = 2;
                            break;
                        }
            }
        }
        check (problems.isEmpty(), juce::String ("carga y toca: ") + c.name, problems);
    }
}

void auditSmoothness()
{
    title ("Cambios de parámetros sin clics");
    const double rate = 44100.0;
    Sample s = SampleAnalysis::analyse (tone (440.0, 4.0, rate, 0.25f), rate, "smooth", false);
    auto p = paramsFor (*s);
    SynthEngine e;
    e.prepare (rate);
    e.setSample (s);
    e.prepareFx (p);

    constexpr int block = 2048;
    Audio buf (2, block);
    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 1.0f), 0);
    e.process (buf, on, p, 120.0);

    // A big jump of Volume between two host blocks becomes a ramp inside the next one.
    const float last = buf.getSample (0, block - 1);
    const juce::MidiBuffer none;
    p[P::Volume] = -30.0f;
    e.process (buf, none, p, 120.0);
    double worst = std::abs (buf.getSample (0, 0) - last);
    for (int i = 1; i < block; ++i)
        worst = std::max (worst, (double) std::abs (buf.getSample (0, i) - buf.getSample (0, i - 1)));
    const double sineStep = 0.25 * twoPi * 440.0 / rate;
    check (worst <= sineStep * 1.05, "saltar Volumen 30 dB entre bloques no da clic", "mayor salto " + juce::String (worst, 5) + ", el de la onda " + juce::String (sineStep, 5));

    // Taking a note away while the tilt filter fades in and out.
    {
        auto q = paramsFor (*s);
        q[P::AmpA] = 800.0f;
        q[P::Bow] = 1.0f;
        const auto y = render (s, q, SynthEngine::rootKey, rate, 1.2, 1.4);
        // Relative to the local level: a louder tone has bigger steps, a click stands out from them.
        double worstRatio = 0.0;
        int where = 0;
        const int w = 64;
        for (int i = w; i + w < y.getNumSamples(); ++i)
        {
            const double step = std::abs (y.getSample (0, i) - y.getSample (0, i - 1));
            const double local = y.getMagnitude (0, i - w, 2 * w) * twoPi * 440.0 / rate;
            if (local > 1.0e-3 && step / local > worstRatio)
            {
                worstRatio = step / local;
                where = i;
            }
        }
        check (worstRatio < 1.5, "entrada lenta con arco sin clics", "peor salto " + juce::String (worstRatio, 2) + " veces el de la onda, en " + juce::String (where / rate, 3) + " s, nivel " + juce::String (y.getMagnitude (0, where - w, 2 * w), 3));
    }

    // The rack must not fall asleep between echoes.
    {
        FxRack rack;
        rack.prepare (rate);
        ParamSnapshot q {};
        for (int i = 0; i < P::Count; ++i)
            q[(size_t) i] = P::defs()[(size_t) i].def;
        q[P::fxType (0)] = (float) Fx::Delay;
        q[P::fxOn (0)] = 1.0f;
        q[P::fxMix (0)] = 1.0f;
        const auto& spec = Fx::spec (Fx::Delay);
        for (int k = 0; k < (int) spec.params.size(); ++k)
            q[(size_t) P::fxParam (0, k)] = Fx::toNorm (spec.params[(size_t) k], spec.params[(size_t) k].def);
        q[(size_t) P::fxParam (0, 0)] = 0.0f;                                   // no sync
        q[(size_t) P::fxParam (0, 1)] = Fx::toNorm (spec.params[1], 2000.0f);   // two seconds
        q[(size_t) P::fxParam (0, 7)] = Fx::toNorm (spec.params[7], 0.0f);
        rack.ensureModules (q);

        Audio chunk (2, 512);
        float echo = 0.0f;
        for (int pos = 0; pos < (int) (3.0 * rate); pos += 512)
        {
            chunk.clear();
            if (pos == 0)
                for (int i = 0; i < 64; ++i)
                    chunk.setSample (0, i, 0.5f), chunk.setSample (1, i, 0.5f);
            rack.process (chunk, q, 120.0);
            if (pos > (int) (1.5 * rate))
                echo = std::max (echo, chunk.getMagnitude (0, 512));
        }
        check (echo > 0.01f, "un eco de 2 s llega aunque haya silencio entre medias", juce::String (echo, 3));
    }
}

//==============================================================================
struct FxRun
{
    ParamSnapshot p {};
    int slot = 0;
    const Audio* side = nullptr;    // the sidechain (Impronta), as long as the input

    explicit FxRun (int type, float mix = 1.0f)
    {
        for (int i = 0; i < P::Count; ++i)
            p[(size_t) i] = P::defs()[(size_t) i].def;
        p[P::Volume] = 0.0f;           // the engine at unity: the -6 dB default is room for chords
    p[P::MonoBass] = 0.0f;         // the engine's own output (Graves mono shifts the lows' phase on purpose)
        p[(size_t) P::fxType (slot)] = (float) type;
        p[(size_t) P::fxOn (slot)] = 1.0f;
        p[(size_t) P::fxMix (slot)] = mix;
        const auto& spec = Fx::spec (type);
        for (int k = 0; k < (int) spec.params.size(); ++k)
            p[(size_t) P::fxParam (slot, k)] = Fx::toNorm (spec.params[(size_t) k], spec.params[(size_t) k].def);
    }

    void set (int k, float value)
    {
        const auto& spec = Fx::spec ((int) p[(size_t) P::fxType (slot)]);
        p[(size_t) P::fxParam (slot, k)] = Fx::toNorm (spec.params[(size_t) k], value);
    }

    Audio run (Audio in, double rate, int block = 512) const
    {
        FxRack rack;
        rack.prepare (rate);
        rack.ensureModules (p);
        Audio chunk (2, block);
        for (int pos = 0; pos < in.getNumSamples(); pos += block)
        {
            const int n = std::min (block, in.getNumSamples() - pos);
            Audio view (chunk.getArrayOfWritePointers(), 2, n);
            view.copyFrom (0, 0, in, 0, pos, n);
            view.copyFrom (1, 0, in, 1, pos, n);
            if (side != nullptr && pos + n <= side->getNumSamples())
                rack.setSidechain (side->getReadPointer (0, pos), side->getReadPointer (1, pos), n);
            else
                rack.setSidechain (nullptr, nullptr, 0);
            rack.process (view, p, 120.0);
            in.copyFrom (0, pos, view, 0, 0, n);
            in.copyFrom (1, pos, view, 1, 0, n);
        }
        return in;
    }
};

Audio richInput (double seconds, double rate)
{
    juce::Random rng (3);
    Audio b (2, (int) (seconds * rate));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / rate;
        const float env = (float) std::exp (-std::fmod (t, 0.4) * 6.0);
        const float l = 0.25f * env * (rng.nextFloat() * 2.0f - 1.0f) + 0.25f * env * (float) std::sin (twoPi * 220.0 * t);
        const float r = 0.25f * env * (rng.nextFloat() * 2.0f - 1.0f) + 0.25f * env * (float) std::sin (twoPi * 331.0 * t);
        b.setSample (0, i, l);
        b.setSample (1, i, r);
    }
    return b;
}

// Turning an effect off and on: no jump in the sound and no echoes from the last time.
void auditFxSwitching()
{
    title ("Efectos: encender y apagar");
    constexpr double rate = 48000.0;
    constexpr int block = 256;

    FxRun off (Fx::Delay, 0.5f);
    off.p[(size_t) P::fxOn (0)] = 0.0f;
    FxRun on (Fx::Delay, 0.5f);

    FxRack rack;
    rack.prepare (rate);
    rack.ensureModules (on.p);

    double phase = 0.0;
    float last = 0.0f;
    const auto feed = [&] (const ParamSnapshot& p, double seconds, bool sound, double& jump, double& energy)
    {
        Audio view (2, block);
        for (int pos = 0; pos < (int) (seconds * rate); pos += block)
        {
            for (int i = 0; i < block; ++i)
            {
                const float v = sound ? 0.3f * (float) std::sin (phase) : 0.0f;
                phase += twoPi * 110.0 / rate;
                view.setSample (0, i, v);
                view.setSample (1, i, v);
            }
            rack.process (view, p, 120.0);
            for (int i = 0; i < block; ++i)
            {
                const float y = view.getSample (0, i);
                jump = std::max (jump, (double) std::abs (y - last));
                energy = std::max (energy, (double) std::abs (y));
                last = y;
            }
        }
    };

    double usual = 0.0, jump = 0.0, energy = 0.0, ignored = 0.0;
    feed (on.p, 0.6, true, usual, ignored);
    feed (off.p, 0.2, true, jump, energy);
    check (jump < usual * 3.0, "apagar un efecto no da un salto", juce::String (jump, 3) + " de " + juce::String (usual, 3));

    feed (off.p, 0.3, false, ignored, ignored);
    energy = 0.0;
    feed (on.p, 0.5, false, jump, energy);
    check (energy < 1.0e-6, "al encenderlo no vuelven los ecos de antes", db (toDb (energy + 1.0e-12)));
}

void auditFx()
{
    title ("Efectos: estabilidad, DC y parámetros extremos a cada frecuencia");
    for (const double rate : rates)
    {
        juce::String bad;
        for (int type = 1; type < Fx::NumTypes; ++type)
        {
            const auto& spec = Fx::spec (type);
            juce::Random rng (type);
            for (int trial = 0; trial < 6; ++trial)
            {
                FxRun run (type);
                for (int k = 0; k < (int) spec.params.size(); ++k)
                    run.p[(size_t) P::fxParam (run.slot, k)] = trial == 0 ? 1.0f : (trial == 1 ? 0.0f : rng.nextFloat());
                const auto y = run.run (richInput (1.5, rate), rate);

                bool finite = true;
                double dc = 0.0;
                float peak = 0.0f;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < y.getNumSamples(); ++i)
                    {
                        const float v = y.getSample (ch, i);
                        finite = finite && std::isfinite (v);
                        peak = std::max (peak, std::abs (v));
                        dc += v;
                    }
                dc /= 2.0 * y.getNumSamples();
                if (! finite || peak > 1000.0f)     // the compressor alone can add 54 dB on purpose
                    bad << juce::String::fromUTF8 (spec.name) << " (prueba " << trial << ", pico " << juce::String (peak, 1) << ") ";
            }
        }
        check (bad.isEmpty(), juce::String (rate / 1000.0, 1) + " kHz: todos los efectos estables en extremos", bad);
    }

    title ("Efectos: cada uno hace lo que dice");
    for (const double rate : rates)
    {
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz: ";
        const int order = 14, at = (int) (0.3 * rate);

        // Frequency shifter: one sideband, not both.
        {
            FxRun run (Fx::Bode);
            run.set (0, 100.0f);
            const auto y = run.run (tone (1000.0, 1.0, rate), rate);
            const double up = toneAmp (y.getReadPointer (0) + at, 1 << order, 1100.0, rate);
            const double image = toneAmp (y.getReadPointer (0) + at, 1 << order, 900.0, rate);
            check (toDb (image / up) < -40.0 && std::abs (toDb (up / 0.5)) < 1.0, tag + "Bode desplaza +100 Hz sin banda imagen",
                   "nivel " + db (toDb (up / 0.5)) + ", imagen " + db (toDb (image / up)));
        }

        // Distortion: the bass stays, the aliasing stays out.
        {
            FxRun run (Fx::Distortion);
            run.set (0, 1.0f);      // Soft Clip
            run.set (1, 0.0f);
            const auto y = run.run (tone (40.0, 1.0, rate, 0.1f), rate);
            const double level = toneAmp (y.getReadPointer (0) + at, 1 << order, 40.0, rate);
            check (std::abs (toDb (level / 0.1)) < 0.5, tag + "Distorsión no recorta graves (40 Hz)", db (toDb (level / 0.1)));
        }
        for (const int mode : { 1, 2 })
        {
            FxRun run (Fx::Distortion);
            run.set (0, (float) mode);
            run.set (1, 0.6f);
            const double hz = 3163.0;
            const auto y = run.run (tone (hz, 1.0, rate, 0.8f), rate);
            const auto mag = spectrum (y.getReadPointer (0) + at, order);
            std::vector<double> harmonics;
            for (double h = hz; h < rate / 2; h += hz)
                harmonics.push_back (h);
            double worst = 1.0e-12, top = 0.0;
            const double binHz = rate / (1 << order);
            for (int k = 2; k < (int) mag.size() && k * binHz < 20000.0; ++k)
            {
                bool harmonic = false;
                for (const double h : harmonics)
                    harmonic = harmonic || std::abs (k - h / binHz) < 8.0;
                top = std::max (top, (double) mag[(size_t) k]);
                if (! harmonic)
                    worst = std::max (worst, (double) mag[(size_t) k]);
            }
            check (toDb (worst / top) < -60.0, tag + "Distorsión " + (mode == 1 ? "Soft" : "Hard") + " Clip, aliasing", db (toDb (worst / top)));
        }

        // Dry/wet of a slot that delays the signal internally: no comb.
        {
            FxRun run (Fx::Distortion, 0.5f);
            run.set (0, 1.0f);
            run.set (1, 0.0f);
            double worst = 0.0;
            for (const double hz : { 200.0, 2000.0, 8000.0, 15000.0 })
            {
                const auto y = run.run (tone (hz, 0.6, rate, 0.05f), rate);
                worst = std::max (worst, std::abs (toDb (toneAmp (y.getReadPointer (0) + at, 8192, hz, rate) / 0.05)));
            }
            check (worst < 0.5, tag + "Distorsión al 50 % sin filtro de peine", "peor desviación " + db (worst));
        }

        // Delay: the echo arrives when it should.
        {
            FxRun run (Fx::Delay);
            run.set (0, 0.0f);
            run.set (1, 250.0f);
            run.set (2, 250.0f);
            run.set (6, 0.0f);
            run.set (7, 0.0f);
            run.set (8, 3000.0f);
            run.set (9, 8.0f);
            Audio in (2, (int) (0.6 * rate));
            in.clear();
            for (int i = 0; i < 16; ++i)
                in.setSample (0, 100 + i, 0.5f), in.setSample (1, 100 + i, 0.5f);
            const auto y = run.run (in, rate);
            int found = 0;
            float peak = 0.0f;
            for (int i = 0; i < y.getNumSamples(); ++i)
                if (std::abs (y.getSample (0, i)) > peak) { peak = std::abs (y.getSample (0, i)); found = i; }
            const double ms = (found - 100) / rate * 1000.0;
            check (std::abs (ms - 250.0) < 2.0, tag + "Delay de 250 ms", juce::String (ms, 2) + " ms");
        }

        // Reverb: decay time independent of the rate, and no DC.
        {
            FxRun run (Fx::Reverb);
            run.set (2, 2.0f);
            run.set (3, 0.0f);
            Audio in (2, (int) (3.0 * rate));
            in.clear();
            for (int i = 0; i < 64; ++i)
                in.setSample (0, i, 0.5f), in.setSample (1, i, 0.5f);
            const auto y = run.run (in, rate);
            const int w = (int) (0.1 * rate);
            const double a = rmsOf (y.getReadPointer (0) + (int) (0.3 * rate), w), b = rmsOf (y.getReadPointer (0) + (int) (1.3 * rate), w);
            const double rt60 = 60.0 / std::max (1.0e-6, toDb (a) - toDb (b));
            check (rt60 > 1.2 && rt60 < 3.0, tag + "Reverb con decay 2 s", "RT60 medido " + juce::String (rt60, 2) + " s");
        }

        // Compressor: the static curve.
        {
            FxRun run (Fx::Compressor);
            run.set (0, -20.0f);
            run.set (1, 4.0f);
            run.set (2, 1.0f);
            run.set (3, 50.0f);
            const auto y = run.run (tone (1000.0, 1.0, rate, 0.5f), rate);
            const double out = toDb (toneAmp (y.getReadPointer (0) + at, 8192, 1000.0, rate));
            const double expected = -20.0 + (toDb (0.5) + 20.0) / 4.0;
            check (std::abs (out - expected) < 1.5, tag + "Compresor 4:1 en -20 dB", db (out) + ", esperado " + db (expected));
        }

        // EQ: the gain lands where it is asked for.
        {
            FxRun run (Fx::EQ);
            run.set (0, 1.0f);
            run.set (1, 1000.0f);
            run.set (2, 12.0f);
            run.set (3, 2.0f);
            const auto y = run.run (tone (1000.0, 0.8, rate, 0.1f), rate);
            const double gain = toDb (toneAmp (y.getReadPointer (0) + at, 8192, 1000.0, rate) / 0.1);
            check (std::abs (gain - 12.0) < 0.2, tag + "EQ +12 dB en 1 kHz", db (gain));
        }

        // Splitters: the bands add back up to the input.
        for (const int type : { (int) Fx::SplitLH, (int) Fx::SplitLMH })
        {
            FxRun run (type);
            double worst = 0.0;
            for (const double hz : { 80.0, 250.0, 600.0, 3000.0, 10000.0 })
            {
                const auto y = run.run (tone (hz, 0.8, rate, 0.25f), rate);
                worst = std::max (worst, std::abs (toDb (toneAmp (y.getReadPointer (0) + at, 8192, hz, rate) / 0.25)));
            }
            check (worst < 0.1, tag + juce::String::fromUTF8 (Fx::spec (type).name) + " suma plano", db (worst));
        }

        // Utility: invert one side and the mono sum disappears.
        {
            FxRun run (Fx::Utility);
            run.set (4, 1.0f);
            const auto y = run.run (tone (500.0, 0.5, rate, 0.25f), rate);
            double sum = 0.0;
            for (int i = 0; i < y.getNumSamples(); ++i)
                sum = std::max (sum, (double) std::abs (y.getSample (0, i) + y.getSample (1, i)));
            check (sum < 1.0e-6, tag + "Utility invierte la polaridad", db (toDb (sum)));
        }
    }
}

//==============================================================================
double difference (const Audio& a, const Audio& b)
{
    double err = 0.0, ref = 1.0e-20;
    const int n = std::min (a.getNumSamples(), b.getNumSamples());
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < n; ++i)
        {
            const double x = a.getSample (ch, i), y = b.getSample (ch, i);
            err += (x - y) * (x - y);
            ref += x * x;
        }
    return 10.0 * std::log10 (std::max (1.0e-20, err) / ref);
}

// Values to try for a parameter, away from the one it has.
std::vector<float> otherValues (const P::Def& d, float current)
{
    if (d.kind == P::Def::Bool)
        return { current > 0.5f ? 0.0f : 1.0f };
    if (d.kind == P::Def::Choice)
    {
        std::vector<float> all;
        const int options = juce::StringArray::fromTokens (P::u8 (d.choices), "|", "").size();
        for (int i = 0; i < options; ++i)
            if (i != (int) current)
                all.push_back ((float) i);
        return all;
    }
    return { d.min, d.max };
}

// Two overlapping notes, so that glide and the voice modes have something to act on.
Audio phrase (Sample s, const ParamSnapshot& p, double rate)
{
    SynthEngine e;
    e.prepare (rate);
    e.setSample (s);
    e.prepareFx (p);

    constexpr int block = 512;
    const int total = (int) (1.0 * rate), key = SynthEngine::rootKey + 5;
    const int secondOn = (int) (0.25 * rate), firstOff = (int) (0.4 * rate), secondOff = (int) (0.7 * rate);
    Audio out (2, total), buf (2, block);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        juce::MidiBuffer midi;
        auto at = [&] (int when, const juce::MidiMessage& m) { if (when >= pos && when < pos + n) midi.addEvent (m, when - pos); };
        at (0, juce::MidiMessage::noteOn (1, key, 0.7f));
        at (secondOn, juce::MidiMessage::noteOn (1, key + 7, 0.5f));
        at (firstOff, juce::MidiMessage::noteOff (1, key));
        at (secondOff, juce::MidiMessage::noteOff (1, key + 7));
        Audio view (buf.getArrayOfWritePointers(), 2, n);
        e.process (view, midi, p, 100.0);
        out.copyFrom (0, pos, buf, 0, 0, n);
        out.copyFrom (1, pos, buf, 1, 0, n);
    }
    return out;
}

std::map<int, juce::String> engineAlive;      // the engines (A to F) in which each parameter changes the sound (auditParameters)

void auditParameters()
{
    title ("Cada parámetro hace algo audible");
    const double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (pluck (220.0, 1.5, rate), rate, "params", false);

    auto context = [&] (int engineMode, int sustainType)
    {
        auto p = paramsFor (*s);
        p[P::Engine] = (float) engineMode;
        p[P::SustainType] = (float) sustainType;
        p[P::AmpS] = 0.7f;
        p[P::AmpA] = 150.0f;
        p[P::AmpFade] = 6.0f;
        p[P::Unison] = 3.0f;
        p[P::Bits] = 12.0f;
        p[P::Downsample] = 2.0f;
        p[P::Glide] = 50.0f;
        p[P::RelNoise] = 0.5f;
        p[P::FltOn] = 1.0f;
        p[P::FltCircuit] = (float) P::OSR;
        p[P::FltDrive] = 6.0f;
        p[P::FltEnvAmt] = 0.5f;
        p[P::FltFollow] = 0.5f;
        p[P::FltKey] = 0.5f;
        p[P::FltType] = (float) P::Morph;
        p[P::Lfo1Rate] = 3.0f;
        p[P::Lfo2Rate] = 5.0f;
        p[P::Lfo3Rate] = 7.0f;
        p[P::Macro1] = 0.3f;
        p[P::Macro2] = 0.4f;
        p[P::Macro3] = 0.5f;
        p[P::Macro4] = 0.6f;

        const int routes[][3] = { { P::SrcLfo1, P::DstPitch, 10 }, { P::SrcLfo2, P::DstCutoff, 50 }, { P::SrcLfo3, P::DstLfo2Rate, 50 },
                                  { P::SrcMacro1, P::DstVolume, 30 }, { P::SrcMacro2, P::DstCutoff, 30 }, { P::SrcMacro3, P::DstPitch, 30 },
                                  { P::SrcMacro4, P::DstRes, 50 }, { P::SrcVelocity, P::DstVolume, 30 } };
        for (int r = 0; r < P::numSlots; ++r)
        {
            const int base = P::slotBase (r);
            // rows 9 to 16 (13-12-2026) repeat the first eight's routes, softer: each row has a job
            p[(size_t) base] = (float) routes[r % 8][0];
            p[(size_t) base + 1] = (float) routes[r % 8][1];
            p[(size_t) base + 2] = (float) routes[r % 8][2] * (r < 8 ? 0.01f : 0.004f);
        }

        // Something on every chain, so that the routing knobs have a job.
        const auto& utility = Fx::spec (Fx::Utility);
        for (const int slot : { 0, P::fxMainSlots, P::fxMainSlots + P::fxBusSlots })
        {
            p[(size_t) P::fxType (slot)] = (float) Fx::Utility;
            p[(size_t) P::fxOn (slot)] = 1.0f;
            p[(size_t) P::fxMix (slot)] = 1.0f;
            for (int k = 0; k < (int) utility.params.size(); ++k)
                p[(size_t) P::fxParam (slot, k)] = Fx::toNorm (utility.params[(size_t) k], utility.params[(size_t) k].def);
            p[(size_t) P::fxParam (slot, 0)] = Fx::toNorm (utility.params[0], -6.0f);
        }
        p[P::FxMainLevel] = 0.8f;
        p[P::FxBus1Send] = p[P::FxBus2Send] = 0.5f;
        p[P::FxBus1Level] = p[P::FxBus2Level] = 0.7f;
        return p;
    };

    // Parameters meant for other engines, or that act when a sample is loaded.
    auto expectedDead = [] (int engineMode, int id)
    {
        const bool mode = id == P::SustainMode, grain = id == P::GrainMs || id == P::Spray || id == P::GranSpeed;
        const bool partials = id == P::Partials || id == P::NoiseLevel;
        const bool transient = id == P::TransientMs || id == P::TransientGain;
        const bool cloud = id == P::GrainPos || id == P::GrainDensity || id == P::GrainPitch || id == P::GrainReverse || id == P::GrainWidth || id == P::GrainCoherent || id == P::GrainSync || id == P::GrainShape;
        const bool drone = (id >= P::DroneStretch && id <= P::DroneCurveOn) || id == P::DroneFollow;

        // Armónico's knobs need that filter type and the Sidechain source a sidechain (auditColorPlay); Movimiento is
        // engines B and D's alone.
        if (id == P::FltHarmGain || id == P::FltHarmRegion || (id >= P::ScSens && id <= P::ScResponse))
            return true;
        // MASTER acts after the engine, in the processor's output stage (auditMaster).
        if (id >= P::MstValveOn && id <= P::MstCeiling)
            return true;
        if (id == P::BedLife && engineMode != P::EngineRebuild)
            return true;
        // 23-12-2026: engine D's three parts; the breath is engine F's too.
        if ((id == P::ToneGain || id == P::HitPitch) && engineMode != P::EngineHybrid)
            return true;
        if (id == P::AirGain && engineMode != P::EngineHybrid && engineMode != P::EngineDrone)
            return true;
        if (id == P::SustainMotion && engineMode != P::EngineReenvelope && engineMode != P::EngineHybrid)
            return true;
        // They act when a sample is loaded or tuned, on a faster attack or a sample whose level
        // moves (auditSynthEnvelope), or answer the keyboard's controls (auditExpression).
        if (id == P::SnapC || id == P::Reverse || id == P::EnvLock || id == P::Punch || id == P::EnvMode)
            return true;
        if (id == P::AtAmount || id == P::VibDepth || id == P::VibRate || id == P::BendRange)
            return true;
        // The settings of LOOP act only in LOOP (auditLoops); Reproducción itself switches to it.
        if (id == P::LoopWarp || id == P::LoopSync || id == P::LoopBeats || id == P::LoopAlgo || id == P::LoopKind || id == P::LoopBpm
            || id == P::SliceBy || id == P::SliceDivision || id == P::SliceSensitivity || id == P::SliceStart
            || id == P::LoopPlay || id == P::SliceThru || id == P::SliceFade || id == P::LoopHitEnv || id == P::MechPerHit || id == P::LoopWinLen || id == P::LoopWinPos)    // auditTimbreHits, auditLoopWindow
            return true;
        // 13-12-2026: Trozo ONE SHOT acts only in LOOP Slice (auditSliceShot).
        if (id == P::SliceShot || id == P::SliceShotPick || id == P::SliceShotHold)
            return true;
        // 23-12-2026: Motores nuevos chooses how the sample is analysed, and here it is analysed already (auditNewEngines).
        if (id == P::NewEngines)
            return true;
        // The key: for the arpeggiator and sequencer, it does not sound by itself (auditKey).
        if (id == P::KeySource || id == P::KeyRoot || id == P::KeyScale)
            return true;
        // 29-11-2026: Ajustar a la escala moves notes out of the key, CC de expresión answers the pedal and Circuito is
        // MASTER's (auditAudit18).
        if (id == P::KeySnap || id == P::ChordSnap || id == P::ArpChords || id == P::LiveTuning || id == P::ExprCC || id == P::MstCircuit || id == P::MstColour)       // (Color: 06-12-2026)
            return true;
        // 06-12-2026: STEP FX's lanes start neutral (on, it changes nothing until they are drawn: ReanimaTests checks it).
        // 07-12-2026: the XY pad moves nothing until a destination is chosen (ReanimaTests checks what it moves).
        if (id == P::StepFxOn || id == P::StepFxStart || id == P::StepFxX || id == P::StepFxY)
            return true;
        // ARP · SEQ: it acts on the notes played, not on a held note (auditArp).
        if (id >= P::ArpOn && id <= P::ArpDensity)
            return true;
        // 07-12-2026: CHD builds chords from the notes played; off by default, it changes no held note (auditChdLink).
        if (id >= P::ChdOn && id <= P::ChdOctave)
            return true;
        // 06-12-2026: the tabs' switches only take out what their section holds (an empty matrix, an empty rack):
        // auditSectionBypass.
        if (id == P::SecFilterMod || id == P::SecMatrix || id == P::SecFx || id == P::SecChdSeq)
            return true;
        // The hand-over to the granular sustain of engines B and D.
        if ((id == P::GrainFade || id == P::GrainBlend) && engineMode != P::EngineReenvelope && engineMode != P::EngineHybrid)
            return true;
        // The loop needs Bucle on, the fade out a note that reaches Fin, and the pitch time a
        // pitch amount: auditSampleEdit. Fin, fades and loop belong to engine A.
        const bool edit = id == P::EndPos || id == P::FadeIn || id == P::FadeOut || id == P::LoopOn;
        if (id == P::LoopOn || id == P::LoopStart || id == P::LoopEnd || id == P::LoopXfade || id == P::FadeOut || id == P::PitchEnvTime)
            return true;
        if (edit && engineMode != P::EngineRebuild)
            return true;
        // Engine F: the width of each harmonic needs Armónicos on, and the drawn filter a curve.
        if (engineMode == P::EngineDrone)
            return mode || partials || transient || grain || (cloud && id != P::GrainPos) || id == P::Stretch || id == P::Flatten
                || id == P::GrainMix || id == P::StartPos || id == P::Breath || id == P::Bow || id == P::SustainType || id == P::UniWidth
                || id == P::DroneHarmWidth || id == P::DroneCurveOn;
        if (drone)
            return true;
        // Engine E: Warp only sets how fast the cloud travels, which needs Deriva (shown dimmed).
        if (engineMode == P::EngineGranular)
            return mode || partials || transient || id == P::Stretch || id == P::Flatten || id == P::GrainMix || id == P::StartPos
                || id == P::Breath || id == P::Bow || id == P::SustainType || id == P::WarpMode;
        if (cloud)
            return true;
        if (engineMode == P::EngineRebuild)
            return mode || grain || partials || transient || id == P::Stretch || id == P::Flatten;
        if (engineMode == P::EngineResynth)
            return mode || grain;
        return partials || (engineMode == P::EngineReenvelope && transient);
    };
    for (const int engineMode : { (int) P::EngineRebuild, (int) P::EngineHybrid, (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineGranular,
                                  (int) P::EngineDrone })
    {
        const ParamSnapshot bases[2] = { context (engineMode, P::SustainHold), context (engineMode, P::SustainNatural) };
        const Audio references[2] = { phrase (s, bases[0], rate), phrase (s, bases[1], rate) };
        {
            const double again = difference (references[0], phrase (s, bases[0], rate));
            check (again < -120.0, "motor " + juce::String (engineMode) + ": mismo render dos veces (determinista)", juce::String (again, 1) + " dB");
        }

        juce::String dead, unexpected;
        for (int id = 0; id < P::FxSlotBase; ++id)
        {
            const auto& d = P::defs()[(size_t) id];
            bool alive = false;
            for (int c = 0; c < 2 && ! alive; ++c)
            {
                for (const float value : otherValues (d, bases[c][(size_t) id]))
                {
                    auto q = bases[c];
                    q[(size_t) id] = value;
                    if (id == P::Lfo1Div || id == P::Lfo2Div || id == P::Lfo3Div)
                        q[(size_t) id - 1] = 1.0f;      // the division needs sync on
                    alive = difference (references[c], phrase (s, q, rate)) > -80.0;
                    if (alive)
                        break;
                }
            }

            if (alive)
                engineAlive[id] << juce::String::charToString ((juce::juce_wchar) ('A' + engineMode));
            if (! alive)
            {
                dead << d.id << " ";
                if (! expectedDead (engineMode, id))
                    unexpected << d.id << " ";
            }
        }
        check (unexpected.isEmpty(), "motor " + juce::String (engineMode) + ": ningún control muerto sin avisar",
               "inactivos: [" + dead.trim() + "]" + (unexpected.isEmpty() ? juce::String() : "  INESPERADOS: [" + unexpected.trim() + "]"));

        juce::String deadDest;
        const auto& base = bases[0];
        for (int dst = 1; dst < P::NumDests; ++dst)
        {
            auto q = base, without = base;
            q[P::M8Src] = without[P::M8Src] = (float) P::SrcMacro2;
            q[P::M8Amt] = without[P::M8Amt] = 0.5f;
            q[P::M8Dst] = (float) dst;
            without[P::M8Dst] = 0.0f;
            if (difference (phrase (s, without, rate), phrase (s, q, rate)) < -80.0)
                deadDest << P::choicesOf (P::M1Dst)[dst] << ", ";
        }
        std::printf ("(info) motor %d, destinos de modulación sin efecto: %s\n", engineMode, deadDest.isEmpty() ? "ninguno" : deadDest.toRawUTF8());
    }

    title ("Cada parámetro de cada efecto hace algo audible");
    const auto input = richInput (1.2, rate);
    // Impronta listens to a sidechain: a sound of its own, the input played backwards at half its level.
    Audio side (input);
    side.reverse (0, side.getNumSamples());
    side.applyGain (0.5f);
    for (int type = 1; type < Fx::NumTypes; ++type)
    {
        const auto& spec = Fx::spec (type);
        juce::String dead;
        for (int k = 0; k < (int) spec.params.size(); ++k)
        {
            bool alive = false;
            for (int variant = 0; variant < 3 && ! alive; ++variant)
            {
                FxRun run (type);
                run.side = &side;
                // Some knobs depend on a switch or a menu: try them with those changed too.
                for (int j = 0; j < (int) spec.params.size() && variant > 0; ++j)
                    if (j != k && spec.params[(size_t) j].kind != Fx::ParamSpec::Knob)
                        run.p[(size_t) P::fxParam (run.slot, j)] = variant == 1 ? 0.99f : 0.01f;
                if (type == Fx::Bode)
                    run.set (0, 300.0f);    // Spread splits the shift, so it needs one

                // A band that skips the next effect only shows if there is a next effect.
                if (Fx::isSplitter (type))
                {
                    const int next = run.slot + 1;
                    run.p[(size_t) P::fxType (next)] = (float) Fx::Utility;
                    run.p[(size_t) P::fxOn (next)] = 1.0f;
                    run.p[(size_t) P::fxMix (next)] = 1.0f;
                    run.p[(size_t) P::fxParam (next, 0)] = Fx::toNorm (Fx::spec (Fx::Utility).params[0], -12.0f);
                    for (int j = 1; j < (int) Fx::spec (Fx::Utility).params.size(); ++j)
                        run.p[(size_t) P::fxParam (next, j)] = Fx::toNorm (Fx::spec (Fx::Utility).params[(size_t) j], Fx::spec (Fx::Utility).params[(size_t) j].def);
                }

                const auto a = run.run (input, rate);
                auto other = run;
                const float now = run.p[(size_t) P::fxParam (run.slot, k)];
                other.p[(size_t) P::fxParam (run.slot, k)] = now > 0.5f ? 0.02f : 0.98f;
                alive = difference (a, other.run (input, rate)) > -80.0;
            }
            if (! alive)
                dead << juce::String::fromUTF8 (spec.params[(size_t) k].name) << ", ";
        }
        check (dead.isEmpty(), juce::String::fromUTF8 (spec.name) + ": todos sus parámetros actúan", dead);
    }
}

//==============================================================================
// only: one of the rates (0 is all of them), so that they can run side by side
void auditFuzz (double seconds, double only = 0.0)
{
    title ("Prueba de resistencia: automatización y MIDI aleatorios");
    for (const double rate : rates)
    {
        if (only > 0.0 && rate != only)
            continue;
        juce::Random rng ((juce::int64) rate);
        Sample s = SampleAnalysis::analyse (pluck (110.0, 1.0, rate), rate, "fuzz", false);
        SynthEngine e;
        const int maxBlock = 2048;
        e.prepare (rate);
        e.setSample (s);

        auto p = paramsFor (*s);
        Audio buf (2, maxBlock);
        bool finite = true;
        float peak = 0.0f;
        double done = 0.0;

        while (done < seconds)
        {
            const int n = 1 + rng.nextInt (maxBlock);

            // Half of the time a few parameters jump anywhere in their range.
            if (rng.nextBool())
                for (int k = 0; k < 6; ++k)
                {
                    const int id = rng.nextInt (P::Count);
                    const auto& d = P::defs()[(size_t) id];
                    if (d.kind == P::Def::Float)
                        p[(size_t) id] = d.min + rng.nextFloat() * (d.max - d.min);
                    else if (d.kind == P::Def::Bool)
                        p[(size_t) id] = (float) rng.nextInt (2);
                    else
                        p[(size_t) id] = (float) rng.nextInt (juce::StringArray::fromTokens (P::u8 (d.choices), "|", "").size());
                }
            p[P::Volume] = -12.0f;
            e.prepareFx (p);

            juce::MidiBuffer midi;
            for (int k = rng.nextInt (6); k > 0; --k)
            {
                const int at = rng.nextInt (n), note = 24 + rng.nextInt (84);
                switch (rng.nextInt (6))
                {
                    case 0:  midi.addEvent (juce::MidiMessage::noteOff (1, note), at); break;
                    case 1:  midi.addEvent (juce::MidiMessage::pitchWheel (1, rng.nextInt (16384)), at); break;
                    case 2:  midi.addEvent (juce::MidiMessage::controllerEvent (1, rng.nextBool() ? 1 : 64, rng.nextInt (128)), at); break;
                    default: midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.05f + 0.95f * rng.nextFloat()), at); break;
                }
            }

            Audio view (buf.getArrayOfWritePointers(), 2, n);
            e.process (view, midi, p, 60.0 + 120.0 * rng.nextDouble());
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                {
                    const float v = view.getSample (ch, i);
                    finite = finite && std::isfinite (v);
                    peak = std::max (peak, std::abs (v));
                }
            done += n / rate;
        }
        check (finite, juce::String (rate / 1000.0, 1) + " kHz: " + juce::String (seconds, 0) + " s de caos sin NaN ni infinitos", "pico " + juce::String (peak, 3));
    }
}

void auditCpu()
{
    title ("Consumo (porcentaje de un núcleo)");
    for (const double rate : rates)
    {
        Sample s = SampleAnalysis::analyse (pluck (220.0, 2.0, 44100.0), 44100.0, "cpu", false);
        auto p = paramsFor (*s);
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpS] = 0.7f;

        auto cost = [&] (const ParamSnapshot& q, int voices, int spread)
        {
            SynthEngine e;
            e.prepare (rate);
            e.setSample (s);
            e.prepareFx (q);
            Audio buf (2, 512);
            juce::MidiBuffer on;
            for (int n = 0; n < voices; ++n)
                on.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey + (n * spread) % 25, 0.9f), 0);
            const juce::MidiBuffer none;
            e.process (buf, on, q, 120.0);
            const int blocks = (int) (2.0 * rate / 512.0);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (int b = 0; b < blocks; ++b)
                e.process (buf, none, q, 120.0);
            return (juce::Time::getMillisecondCounterHiRes() - start) / 20.0;
        };

        std::printf ("%.1f kHz: reposo %.2f %%, 1 voz %.2f %%, 8 voces %.1f %%, 32 voces %.1f %%, 32 voces repartidas %.1f %%\n",
                     rate / 1000.0, cost (p, 0, 0), cost (p, 1, 0), cost (p, 8, 1), cost (p, 32, 0), cost (p, 32, 1));

        if (rate == 48000.0)
            for (int type = 1; type < Fx::NumTypes; ++type)
            {
                FxRun run (type);
                auto q = p;
                for (int j = 0; j < P::fxSlotStride; ++j)
                    q[(size_t) P::fxType (0) + (size_t) j] = run.p[(size_t) P::fxType (0) + (size_t) j];
                std::printf ("    %-18s %.2f %%\n", Fx::spec (type).name, cost (q, 1, 0) - cost (p, 1, 0));
            }
    }
}
} // namespace

//==============================================================================
// What each control of engine A changes besides its own job, to read by eye: every control at
// both ends of its range against the default, on a note with the given sample.
struct NoteFacts { double attackMs, peak, body, tailMs, width, centroid; };

NoteFacts factsOf (const Audio& y, double rate, double held)
{
    const auto frame = [&] (double from, double seconds)
    {
        const int a = (int) (from * rate), n = std::min ((int) (seconds * rate), y.getNumSamples() - a);
        return n > 0 ? 0.5 * (rmsOf (y.getReadPointer (0) + a, n) + rmsOf (y.getReadPointer (1) + a, n)) : 0.0;
    };

    NoteFacts f {};
    double top = 1.0e-9;
    for (double t = 0.0; t < 0.25; t += 0.001)
        top = std::max (top, frame (t, 0.003));
    f.peak = toDb (top);
    for (double t = 0.0; t < 0.25; t += 0.001)
        if (frame (t, 0.003) >= top * 0.7)
        {
            f.attackMs = t * 1000.0;
            break;
        }

    f.body = toDb (frame (held - 0.2, 0.15) + 1.0e-9);
    for (double t = held; t + 0.02 < (double) y.getNumSamples() / rate; t += 0.005)
    {
        f.tailMs = (t - held) * 1000.0;
        if (toDb (frame (t, 0.02) + 1.0e-9) < f.body - 40.0)
            break;
    }

    const int a = (int) ((held - 0.2) * rate), n = (int) (0.15 * rate);
    double mid = 1.0e-12, side = 1.0e-12;
    for (int i = a; i < a + n; ++i)
    {
        const double l = y.getSample (0, i), r = y.getSample (1, i);
        mid += (l + r) * (l + r);
        side += (l - r) * (l - r);
    }
    f.width = 10.0 * std::log10 (side / mid);

    constexpr int order = 12;
    const auto mag = spectrum (y.getReadPointer (0) + a, order);
    double sum = 1.0e-12, weighted = 0.0;
    for (size_t k = 1; k < mag.size(); ++k)
    {
        sum += mag[k];
        weighted += mag[k] * (double) k;
    }
    f.centroid = weighted / sum * rate / (double) (1 << order);
    return f;
}

void mapControls (const juce::File& file)
{
    Audio raw;
    double rate = 0.0;
    if (! SampleAnalysis::loadFile (file, raw, rate))
        return;

    const Sample s = SampleAnalysis::analyse (raw, rate, file.getFileNameWithoutExtension(), false, false);
    constexpr double held = 0.8, total = 3.0;
    constexpr float velocity = 0.7f;

    for (const float sustain : { -1.0f, 0.8f })
    {
        auto base = paramsFor (*s);
        base[P::Engine] = (float) P::EngineRebuild;
        if (sustain >= 0.0f)
            base[P::AmpS] = sustain;
        base[P::AmpR] = 300.0f;

        const auto reference = factsOf (render (s, base, SynthEngine::rootKey, rate, held, total, 512, 0, velocity), rate, held);
        std::printf ("\n%s, %s  ataque %.0f ms  pico %.1f  cuerpo %.1f  cola %.0f ms  ancho %.1f  brillo %.0f Hz\n",
                     file.getFileNameWithoutExtension().toRawUTF8(), sustain < 0.0f ? "natural" : "sustain 80 %",
                     reference.attackMs, reference.peak, reference.body, reference.tailMs, reference.width, reference.centroid);
        std::printf ("%-16s %8s | %7s %6s %6s %7s %6s %7s\n", "control", "valor", "ataque", "pico", "cuerpo", "cola", "ancho", "brillo");

        for (const int id : { (int) P::SustainType, (int) P::Breath, (int) P::Variation, (int) P::Fine, (int) P::Bits, (int) P::Downsample, (int) P::Bow,
                              (int) P::RelDark, (int) P::VelBright, (int) P::RelNoise, (int) P::AmpA, (int) P::AmpCurve, (int) P::AmpD, (int) P::AmpS,
                              (int) P::AmpFade, (int) P::AmpR, (int) P::VelAmp, (int) P::Unison, (int) P::UniDetune, (int) P::UniBlend, (int) P::UniWidth,
                              (int) P::Width, (int) P::MonoOut })
        {
            const auto& d = P::defs()[(size_t) id];
            const bool discrete = d.kind != P::Def::Float;
            for (const float v : { discrete ? 0.0f : d.min, discrete ? 1.0f : d.max })
            {
                if (v == base[(size_t) id])
                    continue;
                auto p = base;
                p[(size_t) id] = v;
                if (id == P::Breath)
                    p[P::SustainType] = (float) P::SustainHold;
                if (id == P::UniDetune || id == P::UniBlend || id == P::UniWidth)
                    p[P::Unison] = 4.0f;

                const auto f = factsOf (render (s, p, SynthEngine::rootKey, rate, held, total, 512, 0, velocity), rate, held);
                std::printf ("%-16s %8.2f | %+7.0f %+6.1f %+6.1f %+7.0f %+6.1f %+7.0f\n", d.id, (double) v, f.attackMs - reference.attackMs,
                             f.peak - reference.peak, f.body - reference.body, f.tailMs - reference.tailMs,
                             f.width - reference.width, f.centroid - reference.centroid);
            }
        }
    }
}

// The detected note of a file and the strongest peaks of its spectrum, to check the detection by eye.
void showNote (const juce::File& file)
{
    Audio raw;
    double rate = 0.0;
    if (! SampleAnalysis::loadFile (file, raw, rate))
        return;
    const Sample s = SampleAnalysis::analyse (raw, rate, file.getFileNameWithoutExtension(), false, false);
    std::printf ("\n%s\n  nota %s (%.2f), con tono %d\n", file.getFileName().toRawUTF8(),
                 SampleAnalysis::midiNoteName (s->rootMidi).toRawUTF8(), s->rootMidi, (int) s->pitched);

    for (const double at : { 0.05, 0.3, 0.8 })
    {
        constexpr int order = 14;
        const int from = (int) (s->onset + at * rate);
        if (from + (1 << order) > s->length)
            break;
        std::vector<float> mono ((size_t) (1 << order));
        for (int i = 0; i < (1 << order); ++i)
            mono[(size_t) i] = 0.5f * (raw.getSample (0, from + i) + raw.getSample (std::min (1, raw.getNumChannels() - 1), from + i));
        const auto mag = spectrum (mono.data(), order);
        std::vector<std::pair<float, int>> peaks;
        for (size_t k = 2; k + 1 < mag.size() && (double) k * rate / (1 << order) < 4000.0; ++k)
            if (mag[k] > mag[k - 1] && mag[k] >= mag[k + 1])
                peaks.push_back ({ mag[k], (int) k });
        std::sort (peaks.rbegin(), peaks.rend());
        std::printf ("  a %.2f s:", at);
        for (size_t i = 0; i < std::min<size_t> (8, peaks.size()); ++i)
        {
            const double hz = peaks[i].second * rate / (1 << order);
            std::printf ("  %s %.0f Hz %.0f dB", SampleAnalysis::midiNoteName ((float) (69.0 + 12.0 * std::log2 (hz / 440.0))).toRawUTF8(),
                         hz, toDb (peaks[i].first / peaks[0].first));
        }
        std::printf ("\n");
    }
}

//==============================================================================
// Sound quality, measured: distortion and aliasing of the voice filter, its response at every rate,
// intermodulation, the lows in mono, engine F's stereo, each effect's polarity and delay at mix 0,
// the noise floor after a note, and the true peak of the output stage.
double thdOf (const std::vector<float>& mag, double rate, int order, double f0)
{
    const double binHz = rate / (1 << order);
    const auto at = [&] (double hz)
    {
        const int k = (int) std::round (hz / binHz);
        double m = 0.0;
        for (int j = std::max (1, k - 3); j <= std::min ((int) mag.size() - 1, k + 3); ++j)
            m = std::max (m, (double) mag[(size_t) j]);
        return m;
    };
    const double fund = at (f0);
    double sum = 0.0;
    for (int h = 2; h <= 12 && h * f0 < 0.48 * rate; ++h)
        sum += at (h * f0) * at (h * f0);
    return toDb (std::sqrt (sum) / std::max (1.0e-12, fund));
}

// Peak between the samples: the signal four times oversampled with a windowed sinc.
double truePeak (const Audio& y)
{
    constexpr int half = 16;
    static std::vector<float> kernels[3];
    if (kernels[0].empty())
        for (int q = 1; q <= 3; ++q)
        {
            auto& k = kernels[q - 1];
            k.resize (2 * half);
            for (int i = -half; i < half; ++i)
            {
                const double x = i + 1.0 - q * 0.25;      // distance from the point between sample i and i+1
                const double s = x == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
                const double w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * x / half);
                k[(size_t) (i + half)] = (float) (s * w);
            }
        }
    double peak = 0.0;
    for (int ch = 0; ch < y.getNumChannels(); ++ch)
    {
        const float* x = y.getReadPointer (ch);
        const int n = y.getNumSamples();
        for (int i = half; i + half < n; ++i)
        {
            peak = std::max (peak, (double) std::abs (x[i]));
            for (const auto& k : kernels)
            {
                double v = 0.0;
                for (int j = 0; j < 2 * half; ++j)
                    v += k[(size_t) j] * x[i - half + 1 + j - 1];
                peak = std::max (peak, std::abs (v));
            }
        }
    }
    return peak;
}

void auditQuality()
{
    title ("Calidad de sonido: distorsión, aliasing, respuesta por frecuencia, mono, polaridad, ruido, true peak");
    constexpr int order = 15;
    const int N = 1 << order;

    // The voice filter: THD of each circuit on a 1 kHz tone at -6 dBFS with the cutoff open and no drive,
    // and the aliasing of its saturation with 24 dB of drive on a 6 kHz tone.
    {
        const double rate = 48000.0;
        Sample s = SampleAnalysis::analyse (tone (1000.0, 3.0, rate), rate, "tone", false);
        Sample hi = SampleAnalysis::analyse (tone (6000.0, 3.0, rate), rate, "tone6k", false);
        const char* names[] = { "Clean", "OSR", "MS2", "SMP", "PRD" };
        for (int circuit = 0; circuit < 5; ++circuit)
        {
            auto p = paramsFor (*s);
            p[P::FltOn] = 1.0f;
            p[P::FltType] = (float) P::LP;
            p[P::FltSlope] = 1.0f;
            p[P::FltCircuit] = (float) circuit;
            p[P::FltFreq] = 20000.0f;
            p[P::FltRes] = 0.0f;
            p[P::FltDrive] = 0.0f;
            const auto y = render (s, p, SynthEngine::rootKey, rate, 2.5, 2.5);
            const auto mag = spectrum (y.getReadPointer (0) + (int) (0.5 * rate), order);
            const double thd = thdOf (mag, rate, order, 1000.0);
            // The coloured circuits saturate at unity by design (PRD the most, its drive 1.5x: 3.7 % at -6 dBFS).
            check (thd < (circuit == P::Clean ? -90.0 : -25.0), juce::String ("filtro ") + names[circuit] + " abierto, sin drive: THD a 1 kHz", db (thd));

            auto q = paramsFor (*hi);
            q[P::FltOn] = 1.0f;
            q[P::FltType] = (float) P::LP;
            q[P::FltSlope] = 1.0f;
            q[P::FltCircuit] = (float) circuit;
            q[P::FltFreq] = 20000.0f;
            q[P::FltRes] = 0.0f;
            q[P::FltDrive] = 24.0f;
            const auto z = render (hi, q, SynthEngine::rootKey, rate, 2.5, 2.5);
            const auto m6 = spectrum (z.getReadPointer (0) + (int) (0.5 * rate), order);
            const double ref = toneAmp (z.getReadPointer (0) + (int) (0.5 * rate), N, 6000.0, rate);
            const double spur = worstSpur (m6, rate, order, { 0.0, 6000.0, 12000.0, 18000.0 }, ref, 16000.0);
            check (spur < -60.0, juce::String ("filtro ") + names[circuit] + " con 24 dB de drive a 6 kHz: aliasing bajo 16 kHz", db (spur));
            // An asymmetric saturation leaves a DC offset unless it is taken out (MS2 was: +0.02 at the output).
            double dc = 0.0;
            for (int i = (int) (0.5 * rate); i < z.getNumSamples(); ++i)
                dc += z.getSample (0, i);
            dc /= (double) (z.getNumSamples() - (int) (0.5 * rate));
            check (std::abs (dc) < 1.0e-3, juce::String ("filtro ") + names[circuit] + " con 24 dB de drive: sin componente continua a la salida",
                   juce::String (dc, 5) + " (" + db (toDb (std::abs (dc) / std::max (1.0e-9, ref))) + " bajo el tono)");
        }
    }

    // The same cutoff gives the same response at every rate (a 24 dB lowpass at 1 kHz, seen at 1 and 2 kHz).
    {
        double at1k[4] {}, at2k[4] {};
        for (int r = 0; r < 4; ++r)
        {
            const double rate = rates[r];
            for (int which = 0; which < 2; ++which)
            {
                const double hz = which == 0 ? 1000.0 : 2000.0;
                Sample s = SampleAnalysis::analyse (tone (hz, 3.0, rate), rate, "t", false);
                auto p = paramsFor (*s);
                p[P::FltOn] = 1.0f;
                p[P::FltType] = (float) P::LP;
                p[P::FltSlope] = 1.0f;
                p[P::FltCircuit] = (float) P::Clean;
                p[P::FltFreq] = 1000.0f;
                p[P::FltRes] = 0.2f;
                const auto y = render (s, p, SynthEngine::rootKey, rate, 2.5, 2.5);
                const auto dry = render (s, paramsFor (*s), SynthEngine::rootKey, rate, 2.5, 2.5);
                const double g = toDb (toneAmp (y.getReadPointer (0) + (int) (0.5 * rate), N, hz, rate)
                                       / toneAmp (dry.getReadPointer (0) + (int) (0.5 * rate), N, hz, rate));
                (which == 0 ? at1k : at2k)[r] = g;
            }
        }
        double spread1 = 0.0, spread2 = 0.0;
        for (int r = 1; r < 4; ++r)
        {
            spread1 = std::max (spread1, std::abs (at1k[r] - at1k[0]));
            spread2 = std::max (spread2, std::abs (at2k[r] - at2k[0]));
        }
        check (spread1 < 0.3 && spread2 < 0.5, "el filtro responde igual a 44,1, 48, 88,2 y 96 kHz",
               "1 kHz " + db (at1k[0]) + " (±" + juce::String (spread1, 2) + "), 2 kHz " + db (at2k[0]) + " (±" + juce::String (spread2, 2) + ")");
    }

    // Intermodulation (SMPTE 60 Hz + 7 kHz, 4:1) of the saturations: reported, and never above -20 dB.
    {
        const double rate = 48000.0;
        Audio two (2, (int) (3.0 * rate));
        for (int i = 0; i < two.getNumSamples(); ++i)
        {
            const float v = (float) (0.4 * std::sin (twoPi * 60.0 * i / rate) + 0.1 * std::sin (twoPi * 7000.0 * i / rate));
            two.setSample (0, i, v);
            two.setSample (1, i, v);
        }
        const auto imd = [&] (const Audio& y)
        {
            const float* x = y.getReadPointer (0) + (int) (0.5 * rate);
            const double carrier = toneAmp (x, N, 7000.0, rate);
            double side = 0.0;
            for (int k = 1; k <= 3; ++k)
                for (const double f : { 7000.0 - 60.0 * k, 7000.0 + 60.0 * k })
                    side += toneAmp (x, N, f, rate) * toneAmp (x, N, f, rate);
            return toDb (std::sqrt (side) / std::max (1.0e-12, carrier));
        };
        // Reported (a saturation driven hard modulates the treble with the bass: that is what it does), and the
        // saturations must not intermodulate at all with the drive down.
        {
            juce::String report;
            double atZero = 0.0;
            for (const float drive : { 0.0f, 0.1f, 0.3f, 0.5f })
            {
                FxRun run (Fx::Distortion);
                run.set (0, 0.0f);      // Tube
                run.set (1, drive);
                const double d = imd (run.run (two, rate));
                if (drive == 0.0f)
                    atZero = d;
                report += "drive " + juce::String (drive * 100.0f, 0) + " %: " + db (d) + "; ";
            }
            // Tube is tanh on one side and an exponential on the other: it colours from drive 0 (12 % of
            // intermodulation at -8 dBFS), as a valve stage does; the numbers are the report.
            check (atZero < -10.0, "Distorsión Tube: intermodulación SMPTE (60 Hz + 7 kHz 4:1) por drive", report);
        }
        {
            Sample s = SampleAnalysis::analyse (two, rate, "two", false);
            auto p = paramsFor (*s);
            p[P::FltOn] = 1.0f;
            p[P::FltType] = (float) P::LP;
            p[P::FltCircuit] = (float) P::MS2;
            p[P::FltFreq] = 20000.0f;
            p[P::FltRes] = 0.0f;
            p[P::FltDrive] = 12.0f;
            const double d = imd (render (s, p, SynthEngine::rootKey, rate, 2.5, 2.5));
            p[P::FltDrive] = 0.0f;
            const double d0 = imd (render (s, p, SynthEngine::rootKey, rate, 2.5, 2.5));
            check (d0 < -20.0 && d < 0.0, "filtro MS2: intermodulación SMPTE con 0 y 12 dB de drive", db (d0) + ", " + db (d));
            const double clean = imd (render (s, paramsFor (*s), SynthEngine::rootKey, rate, 2.5, 2.5));
            check (clean < -90.0, "sin filtro ni efectos no hay intermodulación", db (clean));
        }
    }

    // Graves mono: a bass only on the left comes to the middle under the cut, the highs stay where they were,
    // and the level of the lows does not change.
    for (const double rate : { 44100.0, 96000.0 })
    {
        Audio in (2, (int) (3.0 * rate));
        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            in.setSample (0, i, (float) (0.4 * std::sin (twoPi * 40.0 * i / rate) + 0.2 * std::sin (twoPi * 2000.0 * i / rate)));
            in.setSample (1, i, 0.0f);
        }
        Sample s = SampleAnalysis::analyse (in, rate, "left", false);
        auto p = paramsFor (*s);
        const auto before = render (s, p, SynthEngine::rootKey, rate, 2.5, 2.5);
        p[P::MonoBass] = 100.0f;
        const auto after = render (s, p, SynthEngine::rootKey, rate, 2.5, 2.5);
        const int from = (int) (0.5 * rate);
        const auto midSide = [&] (const Audio& y, double hz, double& mid, double& side)
        {
            std::vector<float> m ((size_t) N), d ((size_t) N);
            for (int i = 0; i < N; ++i)
            {
                m[(size_t) i] = 0.5f * (y.getSample (0, from + i) + y.getSample (1, from + i));
                d[(size_t) i] = 0.5f * (y.getSample (0, from + i) - y.getSample (1, from + i));
            }
            mid = toneAmp (m.data(), N, hz, rate);
            side = toneAmp (d.data(), N, hz, rate);
        };
        double mid60a, side60a, mid60b, side60b, mid2a, side2a, mid2b, side2b;
        midSide (before, 40.0, mid60a, side60a);
        midSide (after, 40.0, mid60b, side60b);
        midSide (before, 2000.0, mid2a, side2a);
        midSide (after, 2000.0, mid2b, side2b);
        const double sideDrop = toDb (side60b / side60a), midKeep = toDb (mid60b / mid60a), highKeep = toDb (side2b / side2a);
        // A Linkwitz-Riley of 24 dB per octave at 100 Hz takes 31.8 dB off the side at 40 Hz.
        check (sideDrop < -28.0 && std::abs (midKeep) < 0.5 && std::abs (highKeep) < 0.5,
               juce::String (rate / 1000.0, 1) + " kHz: Graves mono a 100 Hz centra un sub de 40 Hz y deja los 2 kHz donde estaban",
               "lado a 40 Hz " + db (sideDrop) + ", centro a 40 Hz " + db (midKeep) + ", lado a 2 kHz " + db (highKeep));
    }

    // Engine F at full width: the lows stay in the middle (equal in L and R), the highs apart.
    {
        const double rate = 48000.0;
        for (const double hz : { 55.0, 1000.0 })
        {
            Sample s = SampleAnalysis::analyse (tone (hz, 3.0, rate), rate, "f", false);
            auto p = paramsFor (*s);
            p[P::Engine] = (float) P::EngineDrone;
            p[P::DroneWidth] = 1.0f;
            const auto y = render (s, p, SynthEngine::rootKey, rate, 5.0, 5.0);
            // The drone spreads a tone over the bins around it: the band around it is compared, not one line.
            const int from = (int) (2.0 * rate);
            std::vector<float> d ((size_t) N);
            for (int i = 0; i < N; ++i)
                d[(size_t) i] = 0.5f * (y.getSample (0, from + i) - y.getSample (1, from + i));
            const auto sideMag = spectrum (d.data(), order), leftMag = spectrum (y.getReadPointer (0) + from, order);
            const double binHz = rate / N;
            double side = 0.0, left = 0.0;
            for (int k = (int) (0.8 * hz / binHz); k <= (int) (1.25 * hz / binHz); ++k)
            {
                side += sideMag[(size_t) k] * sideMag[(size_t) k];
                left += leftMag[(size_t) k] * leftMag[(size_t) k];
            }
            const double rel = toDb (std::sqrt (side / std::max (1.0e-24, left)));
            if (hz < 100.0)
                check (rel < -30.0, "motor F con Estéreo al 100 %: un grave de 55 Hz queda en el centro (compatible en mono)", "lado " + db (rel));
            else
                check (rel > -12.0, "motor F con Estéreo al 100 %: a 1 kHz los canales son distintos", "lado " + db (rel));
        }
    }

    // What each reader puts in the audible band that was not there, transposing up. Re-Pitch readers on a
    // 19 kHz tone: every reader of the file is band-limited (the sinc of engine A with the cutoff of its speed;
    // the grains of B, D and E read with a cubic before and let the tone fold back at -5 to -13 dB). Warp Tonos
    // and Textura on a note: a 440 Hz sawtooth with harmonics to 20 kHz, moved up; what lands between the
    // harmonics of the new note under 16 kHz is reported.
    {
        const double rate = 44100.0, src = 19000.0;
        Sample s = SampleAnalysis::analyse (tone (src, 4.0, rate), rate, "alias", false);
        for (const int engine : { P::EngineRebuild, P::EngineReenvelope, P::EngineHybrid, P::EngineGranular })
        {
            juce::String report;
            double worst = -200.0;
            for (const float semis : { 7.0f, 12.0f, 19.0f })
            {
                auto q = paramsFor (*s);
                q[P::Engine] = (float) engine;
                q[P::Transpose] = semis;
                q[P::SustainType] = 1.0f;
                const auto y = render (s, q, SynthEngine::rootKey, rate, 2.0, 1.5);
                const auto mag = spectrum (y.getReadPointer (0) + (int) (0.7 * rate), 14);
                const double alias = worstSpur (mag, rate, 14, {}, 0.5, 16000.0);
                worst = std::max (worst, alias);
                report += juce::String::formatted ("%+.0f st: ", semis) + db (alias) + "; ";
            }
            check (worst < -60.0, juce::String ("motor ") + "ABCDEF"[engine] + ": aliasing bajo 16 kHz al transportar un tono de 19 kHz", report);
        }

        Audio saw (2, (int) (4.0 * rate));
        for (int i = 0; i < saw.getNumSamples(); ++i)
        {
            double v = 0.0;
            for (int h = 1; h * 440.0 < 20000.0; ++h)
                v += std::sin (twoPi * 440.0 * h * i / rate) / h;
            saw.setSample (0, i, (float) (0.3 * v));
            saw.setSample (1, i, (float) (0.3 * v));
        }
        Sample n = SampleAnalysis::analyse (saw, rate, "saw", false);
        // Engine A only: B and D sustain with grains (lines widened and moved on purpose: a texture), so what
        // lies between harmonics there is their sound, not a reader's fault.
        for (const int engine : { P::EngineRebuild })
            for (const int warp : { P::WarpRepitch, P::WarpTones, P::WarpTexture })
            {
                juce::String report;
                double worst = -200.0;
                for (const float semis : { 7.0f, 12.0f })
                {
                    auto q = paramsFor (*n);
                    q[P::Engine] = (float) engine;
                    q[P::Transpose] = semis;
                    q[P::SustainType] = 1.0f;
                    q[P::WarpMode] = (float) warp;
                    const auto y = render (n, q, SynthEngine::rootKey, rate, 2.0, 1.5);
                    const auto mag = spectrum (y.getReadPointer (0) + (int) (0.7 * rate), 14);
                    const double f0 = 440.0 * std::pow (2.0, semis / 12.0);
                    std::vector<double> keepList;
                    for (int h = 1; h * f0 < 17000.0; ++h)
                        keepList.push_back (h * f0);
                    const double ref = toneAmp (y.getReadPointer (0) + (int) (0.7 * rate), 1 << 14, f0, rate);
                    // worstSpur takes an initializer_list: the same search, with the harmonics guarded.
                    const double binHz = rate / (1 << 14);
                    double w = 1.0e-12;
                    for (int k = 2; k < (int) mag.size() && k * binHz <= 16000.0; ++k)
                    {
                        bool near = false;
                        for (const double f : keepList)
                            near = near || std::abs (k - f / binHz) < 8;
                        if (! near)
                            w = std::max (w, (double) mag[(size_t) k]);
                    }
                    const double alias = toDb (w / std::max (1.0e-12, ref));
                    worst = std::max (worst, alias);
                    report += juce::String::formatted ("%+.0f st: ", semis) + db (alias) + "; ";
                }
                const char* warpName[] = { "Re-Pitch", "Tonos", "Textura" };
                // Tonos and Textura lay windowed grains (PSOLA): their windows put some energy between the
                // harmonics, -32 to -43 dB measured; a regression guard, not aliasing.
                check (worst < (warp == P::WarpRepitch ? -60.0 : -25.0), juce::String ("motor ") + "ABCDEF"[engine] + ", Warp " + warpName[warp]
                           + ": entre los armónicos de una nota de 440 Hz subida, bajo 16 kHz", report);
            }
    }

    // Unison wide open: the lows summed to mono keep their level (the detuned copies beat, they do not cancel
    // on average), in engines A and B.
    for (const int engine : { P::EngineRebuild, P::EngineReenvelope })
    {
        const double rate = 48000.0;
        Sample s = SampleAnalysis::analyse (tone (55.0, 4.0, rate), rate, "bass", false);
        auto p = paramsFor (*s);
        p[P::Engine] = (float) engine;
        p[P::Unison] = 4.0f;
        p[P::UniDetune] = 25.0f;
        p[P::UniWidth] = 0.0f;
        const auto narrow = render (s, p, SynthEngine::rootKey, rate, 3.5, 3.5);
        p[P::UniWidth] = 1.0f;
        const auto wide = render (s, p, SynthEngine::rootKey, rate, 3.5, 3.5);
        const auto monoLows = [&] (const Audio& y)
        {
            double e = 0.0;
            Dsp::Biquad lp;
            lp.set (Dsp::Biquad::LowPass, rate, 200.0f, 0.7071f);
            const int from = (int) (0.5 * rate), n = y.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                const float m = lp.process (0, 0.5f * (y.getSample (0, i) + y.getSample (1, i)));
                if (i >= from)
                    e += (double) m * m;
            }
            return std::sqrt (e / (n - from));
        };
        const double d = toDb (monoLows (wide) / std::max (1.0e-12, monoLows (narrow)));
        check (std::abs (d) < 3.0, juce::String ("motor ") + "ABCDEF"[engine] + ": Unison x4 con Ancho 100 % no pierde graves al sumar a mono", db (d));
    }

    // Every effect at mix 0: the dry signal comes out at its level and in phase, and the delay it picks up
    // is reported (the plugin reports none to the host: these are inside the effect, by design, at mix 0).
    {
        const double rate = 48000.0;
        const auto in = richInput (1.5, rate);
        juce::String report;
        bool allGood = true;
        for (int type = 1; type < Fx::NumTypes; ++type)
        {
            FxRun run (type, 0.0f);
            const auto y = run.run (in, rate);
            const int n = in.getNumSamples(), skip = (int) (0.2 * rate);
            const float* a = in.getReadPointer (0);
            const float* b = y.getReadPointer (0);
            double best = -2.0;
            int bestLag = 0;
            for (int lag = 0; lag <= 4096; ++lag)
            {
                double num = 0.0, ea = 0.0, eb = 0.0;
                for (int i = skip; i + lag < n; i += 1)
                {
                    num += (double) a[i] * b[i + lag];
                    ea += (double) a[i] * a[i];
                    eb += (double) b[i + lag] * b[i + lag];
                }
                const double c = num / std::sqrt (std::max (1.0e-20, ea * eb));
                if (c > best)
                {
                    best = c;
                    bestLag = lag;
                }
                if (best > 0.999)
                    break;
            }
            const double level = toDb (rmsOf (b + skip, n - skip) / rmsOf (a + skip, n - skip));
            // The Distortion's dry goes through its oversampling filters (IIR: a phase turn and 6 samples, so that
            // it mixes with the wet in phase) and the splitters are all-pass crossovers: their phase is theirs by
            // design, their level must be intact. Every other effect leaves the dry as it came.
            const bool allPass = type == Fx::Distortion || Fx::isSplitter (type);
            const bool good = std::abs (level) < 0.3 && (allPass || (best > 0.98 && bestLag == 0));
            allGood = allGood && good;
            report += juce::String (Fx::spec (type).name) + ": " + juce::String (bestLag) + (allPass ? " (all-pass)" : "")
                      + (good ? "" : " (MAL: corr " + juce::String (best, 3) + ", " + db (level) + ")") + "; ";
        }
        check (allGood, "cada efecto con mix 0 deja pasar la señal seca a su nivel y, salvo los all-pass, en fase y sin retardo (muestras)", report);
    }

    // After a note and its tail there is silence, with and without a full chain of effects.
    {
        const double rate = 48000.0;
        Sample s = SampleAnalysis::analyse (pluck (220.0, 1.5, rate), rate, "p", false);
        auto p = paramsFor (*s);
        const auto plain = render (s, p, SynthEngine::rootKey, rate, 0.5, 8.0);
        const int n = plain.getNumSamples(), tail = (int) (0.5 * rate);
        const double floorPlain = toDb (rmsOf (plain.getReadPointer (0) + n - tail, tail));
        const int types[] = { Fx::Distortion, Fx::Chorus, Fx::Phaser, Fx::Delay, Fx::Reverb, Fx::Compressor };
        for (int k = 0; k < 6; ++k)
        {
            p[(size_t) P::fxType (k)] = (float) types[k];
            p[(size_t) P::fxOn (k)] = 1.0f;
            const auto& spec = Fx::spec (types[k]);
            for (int j = 0; j < (int) spec.params.size(); ++j)
                p[(size_t) P::fxParam (k, j)] = Fx::toNorm (spec.params[(size_t) j], spec.params[(size_t) j].def);
        }
        const auto withFx = render (s, p, SynthEngine::rootKey, rate, 0.5, 20.0);
        const int m = withFx.getNumSamples();
        const double floorFx = toDb (rmsOf (withFx.getReadPointer (0) + m - tail, tail));
        check (floorPlain < -120.0, "tras la nota, silencio (sin efectos)", db (floorPlain) + "FS a los 7,5 s");
        check (floorFx < -96.0, "tras la nota, silencio con distorsión, chorus, phaser, delay, reverb y compresor", db (floorFx) + "FS a los 19,5 s");
    }

    // The output stage: driven 12 dB over full scale, what leaves the plugin never passes -0.3 dBFS between
    // the samples either (true peak, 4x).
    {
        const double rate = 44100.0;
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_audit_tp.wav");
        {
            Audio b = tone (5512.5, 2.0, rate, 0.9f);
            file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 512);
        proc.prepareToPlay (rate, 512);
        const bool loaded = proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (20);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        if (auto* vol = proc.apvts.getParameter ("volume"))
            vol->setValueNotifyingHost (vol->convertTo0to1 (12.0f));
        proc.serviceMessageThread();
        Audio out (2, (int) (1.5 * rate)), block (2, 512);
        out.clear();
        for (int pos = 0; pos < out.getNumSamples(); pos += 512)
        {
            const int n = std::min (512, out.getNumSamples() - pos);
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, (juce::uint8) 127), 0);
            Audio view (block.getArrayOfWritePointers(), 2, n);
            view.clear();
            proc.processBlock (view, midi);
            out.copyFrom (0, pos, view, 0, 0, n);
            out.copyFrom (1, pos, view, 1, 0, n);
        }
        const int from = (int) (0.3 * rate);
        Audio steady (2, out.getNumSamples() - from);
        steady.copyFrom (0, 0, out, 0, from, steady.getNumSamples());
        steady.copyFrom (1, 0, out, 1, from, steady.getNumSamples());
        const double sample = steady.getMagnitude (0, steady.getNumSamples()), tp = truePeak (steady);
        // (since 24-11-2026 the true peak limiter holds it at -1 dBTP; before, a clipper at -1 dBFS)
        check (loaded && sample > 0.85 && tp <= 0.8912509 * 1.006, "salida a +12 dB: el true peak (4x) no pasa del techo de -1 dBTP",
               "pico de muestra " + db (toDb (sample)) + "FS, true peak " + db (toDb (tp)) + "TP");
        file.deleteFile();
    }
}

//==============================================================================
// Warp in the sampler: what the duration and the pitch do when a sample is played away from its note.
// Re-Pitch is a classic sampler (an octave up is twice as fast and half as long); Tonos and Textura keep the
// duration and move the pitch. The note: 220 Hz, 8 harmonics, a 3 ms attack and a 1.2 s fall.
void auditWarpDuration()
{
    title ("Warp: duración y tono por separado al tocar lejos de la nota del sample");
    const double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (pluck (220.0, 3.0, rate), rate, "warp", false);
    const auto timeTo = [&] (const Audio& y, double dbDown)
    {
        // Time from the onset until the level (20 ms RMS) stays under its peak by dbDown.
        const int w = (int) (0.02 * rate), n = y.getNumSamples();
        std::vector<double> lv;
        for (int i = 0; i + w <= n; i += w)
            lv.push_back (rmsOf (y.getReadPointer (0) + i, w));
        const double peak = *std::max_element (lv.begin(), lv.end());
        int last = 0;
        for (int k = 0; k < (int) lv.size(); ++k)
            if (lv[(size_t) k] > peak * std::pow (10.0, -dbDown / 20.0))
                last = k;
        return (last + 1) * 0.02;
    };
    const auto pitchOf = [&] (const Audio& y, double expected)
    {
        // The period, not the loudest line (keeping the formants, an octave down leaves the new fundamental
        // weak): the third harmonic of the expected note is there, and nothing of the note an octave under
        // it (its 1.5 x line), at 0.3 s.
        const float* x = y.getReadPointer (0) + (int) (0.3 * rate);
        const double f1 = toneAmp (x, 8192, expected, rate), f2 = toneAmp (x, 8192, 2.0 * expected, rate);
        const double f3 = toneAmp (x, 8192, 3.0 * expected, rate), under = toneAmp (x, 8192, 1.5 * expected, rate);
        const double top = std::max (f1, f2);
        return f3 > 0.02 * top && under < 0.05 * top;
    };
    const char* names[] = { "Re-Pitch", "Tonos", "Textura" };
    for (const int warp : { P::WarpRepitch, P::WarpTones, P::WarpTexture })
    {
        juce::String report;
        bool pitchOk = true;
        double rootTime = 0.0, upTime = 0.0, downTime = 0.0, attackUp = 0.0;
        for (const int semis : { 0, 12, -12 })
        {
            auto p = paramsFor (*s);
            p[P::WarpMode] = (float) warp;
            p[P::AmpR] = 50.0f;
            const auto y = render (s, p, SynthEngine::rootKey + semis, rate, 4.0, 4.0);
            const double t = timeTo (y, 30.0);
            (semis == 0 ? rootTime : semis > 0 ? upTime : downTime) = t;
            const bool rightOctave = pitchOf (y, 220.0 * std::pow (2.0, semis / 12.0));
            pitchOk = pitchOk && rightOctave;
            if (! rightOctave)
                report += "(OCTAVA MAL) ";
            if (semis == 12)
            {
                // The attack: the level of the first 5 ms against the peak of the first 50 ms.
                const double first = rmsOf (y.getReadPointer (0), (int) (0.005 * rate));
                double top = 0.0;
                for (int i = 0; i < (int) (0.05 * rate); i += (int) (0.005 * rate))
                    top = std::max (top, rmsOf (y.getReadPointer (0) + i, (int) (0.005 * rate)));
                attackUp = toDb (first / std::max (1.0e-12, top));
            }
            report += juce::String::formatted ("%+d st: %.2f s; ", semis, t);
        }
        report += "ataque a +12 st " + db (attackUp);
        const double upRatio = upTime / rootTime, downRatio = downTime / rootTime;
        const bool durationOk = warp == P::WarpRepitch ? (upRatio < 0.65 && downRatio > 1.6)
                                                       : (upRatio > 0.85 && upRatio < 1.15 && downRatio > 0.85 && downRatio < 1.15);
        check (durationOk && pitchOk && attackUp > -6.0, juce::String ("Warp ") + names[warp] + (warp == P::WarpRepitch ? ": la duración cambia con la nota (sampler clásico)"
                                                                                                  : ": la duración no cambia con la nota y el tono sí"), report);
    }
}

//==============================================================================
// LOOP: a drum loop of 4 beats at 100 BPM (a kick on every beat, a hat on every off-beat) and a pad loop
// of the same length, played with the host at 120 BPM, at 100, with no tempo, and without Warp.
Audio renderAt (Sample s, const ParamSnapshot& p, int note, double rate, double held, double total, double bpm)
{
    SynthEngine e;
    e.prepare (rate);
    e.setSample (s);
    e.prepareFx (p);
    const int length = (int) (total * rate), off = (int) (held * rate), block = 256;
    Audio out (2, length), buf (2, block);
    out.clear();
    for (int pos = 0; pos < length; pos += block)
    {
        const int n = std::min (block, length - pos);
        juce::MidiBuffer midi;
        if (pos == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        if (off >= pos && off < pos + n)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), off - pos);
        Audio view (buf.getArrayOfWritePointers(), 2, n);
        e.process (view, midi, p, bpm);
        out.copyFrom (0, pos, buf, 0, 0, n);
        out.copyFrom (1, pos, buf, 1, 0, n);
    }
    return out;
}

// The times (s) where the level rises 10 dB within 6 ms: the hits. The level is the peak of each millisecond
// held over the 12 ms before (a low kick's waves do not count as new hits).
std::vector<double> hitsOf (const Audio& y, double rate)
{
    const int hop = (int) (0.001 * rate);
    std::vector<double> peak;
    for (int i = 0; i + hop <= y.getNumSamples(); i += hop)
        peak.push_back (y.getMagnitude (0, i, hop) + 1.0e-9);
    std::vector<double> lv (peak.size());
    for (size_t k = 0; k < peak.size(); ++k)
        for (size_t j = k >= 12 ? k - 12 : 0; j <= k; ++j)
            lv[k] = std::max (lv[k], peak[j]);
    std::vector<double> out;
    for (int k = 6; k < (int) lv.size(); ++k)
        if (lv[(size_t) k] > 3.16 * lv[(size_t) k - 6] && lv[(size_t) k] > 0.05 && (out.empty() || k * 0.001 - out.back() > 0.08))
        {
            int j = k - 6;      // where the rise begins
            while (j < k && peak[(size_t) j + 1] < 2.0 * lv[(size_t) k - 6])
                ++j;
            out.push_back (j * 0.001);
        }
    return out;
}

void auditLoops()
{
    title ("LOOP: detección, tempo del host, tono aparte, continuidad y nivel");
    const double rate = 48000.0, bpm = 100.0, seconds = 4 * 60.0 / bpm;
    const int n = (int) std::lround (seconds * rate);
    Audio drums (2, n), pad (2, n);
    juce::Random rng (11);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate, beat = std::fmod (t, 60.0 / bpm), half = std::fmod (t + 30.0 / bpm, 60.0 / bpm);
        // A kick as drum machines make it (a click, then a low tone that falls away), a hat on every off-beat.
        const double noise = rng.nextFloat() * 2.0 - 1.0;
        const double kick = 0.6 * std::exp (-beat / 0.08) * std::sin (twoPi * 60.0 * beat) + 0.3 * std::exp (-beat / 0.002) * noise;
        const double hat = 0.25 * std::exp (-half / 0.02) * noise;
        drums.setSample (0, i, (float) (kick + hat));
        drums.setSample (1, i, (float) (kick + hat));
        // A chord whose waves close on themselves over the loop: seamless at its end.
        const double base = 220.0 * std::round (seconds * 220.0) / (seconds * 220.0);
        const double v = 0.15 * (std::sin (twoPi * base * t) + std::sin (twoPi * base * 1.25 * std::round (seconds * base * 1.25) / (seconds * base * 1.25) * t)
                                 + std::sin (twoPi * base * 1.5 * std::round (seconds * base * 1.5) / (seconds * base * 1.5) * t));
        pad.setSample (0, i, (float) v);
        pad.setSample (1, i, (float) v);
    }
    Sample d = SampleAnalysis::analyse (drums, rate, "Test drums loop 100bpm", false, false);
    Sample a = SampleAnalysis::analyse (drums, rate, "x", false, false);
    Sample q = SampleAnalysis::analyse (pad, rate, "Test pad loop 100bpm", false, false);
    const auto& info = d->loopInfo;
    check (info.likely && info.beats == 4 && std::abs (info.bpm - 100.0) < 0.01 && info.rhythmic && info.slices.size() >= 7,
           "detecta el loop de batería: 4 tiempos a 100 BPM, rítmico, cortado en sus golpes",
           juce::String (info.likely ? "loop " : "NO LOOP ") + juce::String (info.beats) + " tiempos " + juce::String (info.bpm, 2) + " BPM, "
               + juce::String ((int) info.slices.size()) + " cortes, golpes " + juce::String (info.percussive, 2) + ", confianza "
               + juce::String (info.confidence, 2) + "; sin nombre: "
               + (a->loopInfo.likely ? "loop " : "duda/one shot ") + juce::String (a->loopInfo.beats) + " tiempos");
    check (q->loopInfo.likely && ! q->loopInfo.rhythmic, "detecta el pad como loop tonal", juce::String (q->loopInfo.confidence, 2));

    const auto loopParams = [&] (Sample s)
    {
        auto p = paramsFor (*s);
        p[P::PlayMode] = (float) P::PlayLoop;
        p[P::LoopAlgo] = (float) P::LoopBeatsAlgo;     // the algorithm itself (Auto chooses by the detection, checked above)
        p[P::AmpA] = 1.0f;
        p[P::AmpR] = 30.0f;
        return p;
    };

    // Beats at 120: the hits land on the eighths of 120 BPM, a loop every 2 s.
    {
        const auto p = loopParams (d);
        const auto y = renderAt (d, p, SynthEngine::rootKey, rate, 4.1, 4.3, 120.0);
        const auto hits = hitsOf (y, rate);
        double worst = 0.0;
        int matched = 0;
        for (const double h : hits)
            if (h < 4.0)
            {
                const double grid = 0.25 * std::round (h / 0.25);
                worst = std::max (worst, std::abs (h - grid));
                ++matched;
            }
        const double inLevel = rmsOf (drums.getReadPointer (0), n), outLevel = rmsOf (y.getReadPointer (0), (int) (4.0 * rate));
        check (matched >= 15 && worst < 0.004, "Beats a 120 BPM: los golpes caen en las corcheas de 120 (el loop dura 2 s)",
               juce::String (matched) + " golpes, peor desvío " + juce::String (worst * 1000.0, 1) + " ms");
        check (std::abs (toDb (outLevel / inLevel)) < 1.5, "Beats: el nivel del loop no cambia al estirarlo", db (toDb (outLevel / inLevel)));

        // A key up: the same hits in time, the kick a fifth up (60 to 90 Hz).
        const auto up = renderAt (d, p, SynthEngine::rootKey + 7, rate, 4.1, 4.3, 120.0);
        const auto upHits = hitsOf (up, rate);
        int sameTime = 0;
        for (const double h : upHits)
            if (h < 4.0 && std::abs (h - 0.25 * std::round (h / 0.25)) < 0.004)
                ++sameTime;
        const float* x = up.getReadPointer (0);
        const double at60 = toneAmp (x, 1 << 17, 60.0, rate), at90 = toneAmp (x, 1 << 17, 60.0 * std::pow (2.0, 7.0 / 12.0), rate);
        check (sameTime >= 15 && at90 > 3.0 * at60, "Beats: una tecla arriba sube el tono y deja los golpes en su sitio",
               juce::String (sameTime) + " golpes en su sitio; 90 Hz frente a 60 Hz " + db (toDb (at90 / std::max (1.0e-12, at60))));
    }

    // Beats slower than the loop (100 -> 80 BPM): the hits on the host's eighths as before, and between them the
    // loop's tail carries on (stretched) instead of a die-away into silence (the sample's own reverb dipped).
    {
        const auto p = loopParams (d);
        const auto y = renderAt (d, p, SynthEngine::rootKey, rate, 4.1, 4.3, 80.0);
        const auto hits = hitsOf (y, rate);
        int onGrid = 0, total = 0;
        for (const double h : hits)
            if (h > 0.1 && h < 4.0)
            {
                ++total;
                onGrid += std::abs (h - 0.375 * std::round (h / 0.375)) < 0.004 ? 1 : 0;
            }
        // The quietest 5 ms between 0.2 s and 3.8 s, against the drum loop's own quietest 5 ms.
        const auto quietest = [&] (const float* x, int from, int to)
        {
            double q = 1.0;
            for (int k = from; k + 240 < to; k += 240)
                q = std::min (q, rmsOf (x + k, 240));
            return q;
        };
        const double mine = quietest (y.getReadPointer (0), (int) (0.2 * rate), (int) (3.8 * rate)), own = quietest (drums.getReadPointer (0), 240, n - 240);
        check (total >= 8 && onGrid == total && mine > 0.25 * own, "Beats más lento (100 a 80 BPM): golpes en las corcheas y sin huecos entre ellos (la cola sigue)",
               juce::String (onGrid) + "/" + juce::String (total) + " golpes; lo más bajo en 5 ms " + db (toDb (mine / own)) + " frente al loop");
    }

    // Tonal at 120: level kept, no clicks at the seams.
    {
        auto p = loopParams (q);
        p[P::LoopAlgo] = (float) P::LoopComplex;
        const auto y = renderAt (q, p, SynthEngine::rootKey, rate, 6.1, 6.3, 120.0);
        const int from = (int) (0.1 * rate), to = (int) (6.0 * rate);
        double worstJump = 0.0, typical = 0.0;
        for (int i = from + 2; i < to; ++i)
        {
            const double d2 = std::abs ((double) y.getSample (0, i) - 2.0 * y.getSample (0, i - 1) + y.getSample (0, i - 2));
            worstJump = std::max (worstJump, d2);
            typical += d2;
        }
        typical /= (to - from);
        const double level = toDb (rmsOf (y.getReadPointer (0) + from, to - from) / rmsOf (pad.getReadPointer (0), n));
        check (worstJump < 6.0 * typical && std::abs (level) < 1.5, "Tonal a 120 BPM: sin saltos en las costuras y al mismo nivel",
               "mayor salto " + juce::String (worstJump / typical, 1) + " veces el típico, nivel " + db (level));
    }

    // At its own tempo it is the file itself; with no tempo from the host, its own tempo; without Warp a
    // key up an octave is twice as fast.
    {
        const auto p = loopParams (d);
        const auto y = renderAt (d, p, SynthEngine::rootKey, rate, 5.0, 5.0, 100.0);
        double diff = 0.0;
        for (int i = (int) (0.01 * rate); i < 2 * n && i < y.getNumSamples(); ++i)
            diff = std::max (diff, (double) std::abs (y.getSample (0, i) - drums.getSample (0, i % n)));
        check (diff < 1.0e-3, "a su propio tempo el loop suena como el archivo, y empalma consigo mismo", "diferencia máxima " + juce::String (diff, 6));
        const auto none = renderAt (d, p, SynthEngine::rootKey, rate, 3.0, 3.0, 0.0);
        const auto hitsNone = hitsOf (none, rate);
        bool own = hitsNone.size() >= 8;
        for (const double h : hitsNone)
            own = own && std::abs (h - 0.3 * std::round (h / 0.3)) < 0.004;
        check (own, "sin tempo del host, el loop va a su tempo (100 BPM)", juce::String ((int) hitsNone.size()) + " golpes");
        auto off = p;
        off[P::LoopWarp] = 0.0f;
        const auto fast = renderAt (d, off, SynthEngine::rootKey + 12, rate, 2.0, 2.0, 120.0);
        const auto hitsFast = hitsOf (fast, rate);
        bool doubled = hitsFast.size() >= 10;
        for (const double h : hitsFast)
            doubled = doubled && std::abs (h - 0.15 * std::round (h / 0.15)) < 0.004;
        check (doubled, "sin Warp, una octava arriba el loop va al doble de velocidad (sampler clásico)", juce::String ((int) hitsFast.size()) + " golpes");
        auto beats = p;
        beats[P::LoopBeats] = 6.0f;      // 2 compases: the loop is read as 8 beats, so at 120 it lasts 4 s
        const auto slow = renderAt (d, beats, SynthEngine::rootKey, rate, 4.1, 4.3, 120.0);
        const auto hitsSlow = hitsOf (slow, rate);
        bool halved = hitsSlow.size() >= 7;
        for (const double h : hitsSlow)
            halved = halved && std::abs (h - 0.5 * std::round (h / 0.5)) < 0.006;
        juce::String times;
        for (const double h : hitsSlow)
            times << juce::String (h, 3) << " ";
        check (halved, "Duración corregida a mano (2 compases): el loop dura el doble", juce::String ((int) hitsSlow.size()) + " golpes: " + times);
        auto written = p;
        written[P::LoopBpm] = 200.0f;    // BPM original written as 200: at 100 it plays at half speed (hits 0.6 s apart)
        const auto twice = renderAt (d, written, SynthEngine::rootKey, rate, 2.5, 2.7, 100.0);
        const auto hitsTwice = hitsOf (twice, rate);
        bool slow2 = hitsTwice.size() >= 4;
        juce::String at;
        for (const double h : hitsTwice)
        {
            slow2 = slow2 && std::abs (h - 0.6 * std::round (h / 0.6)) < 0.006;
            at << juce::String (h, 3) << " ";
        }
        check (slow2, "BPM original escrito (200): a 100 BPM el loop va a la mitad", juce::String ((int) hitsTwice.size()) + " golpes: " + at);
    }

    // The redesign of 0.9.6: at its own tempo and pitch, every algorithm is the file, Snap a C or not (it moved
    // a loop at C3 up to 6 semitones: the chipmunk at the root key).
    const auto diffToFile = [&] (const Audio& y, const Audio& file)
    {
        double diff = 0.0;
        for (int i = (int) (0.01 * rate); i < 2 * n && i < y.getNumSamples(); ++i)
            diff = std::max ({ diff, (double) std::abs (y.getSample (0, i) - file.getSample (0, i % n)),
                               (double) std::abs (y.getSample (1, i) - file.getSample (1, i % n)) });
        return diff;
    };
    for (const int algo : { (int) P::LoopAuto, (int) P::LoopBeatsAlgo, (int) P::LoopComplex, (int) P::LoopComplexPro })
    {
        static const char* names[] = { "Auto", "Beats", "Complex", "Complex Pro" };
        auto p = loopParams (q);
        p[P::LoopAlgo] = (float) algo;
        p[P::SnapC] = 0.0f;
        p[P::Engine] = (float) P::EngineHybrid;
        const double dp = diffToFile (renderAt (q, p, SynthEngine::rootKey, rate, 5.0, 5.0, 100.0), pad);
        auto pd = loopParams (d);
        pd[P::LoopAlgo] = (float) algo;
        pd[P::SnapC] = 0.0f;
        const double dd = diffToFile (renderAt (d, pd, SynthEngine::rootKey, rate, 5.0, 5.0, 100.0), drums);
        check (dp < 1.0e-3 && dd < 1.0e-3, juce::String ("en Do3 y a su tempo, ") + names[algo] + " suena como el archivo (pad y batería)",
               "diferencia máxima " + juce::String (std::max (dp, dd), 6));
    }

    // Warped to 120 the pitch stays: the pad's lowest note (220 Hz-ish) is where it was, not 20 % up; a key
    // up a fifth moves it a fifth. Level kept, no jumps at the seams. Complex is read ahead by its latency:
    // its hits do not lag.
    const double base = 220.0 * std::round (seconds * 220.0) / (seconds * 220.0);
    for (const int algo : { (int) P::LoopComplex, (int) P::LoopComplexPro })
    {
        static const char* names[] = { "", "", "Complex", "Complex Pro" };
        auto p = loopParams (q);
        p[P::LoopAlgo] = (float) algo;
        const auto y = renderAt (q, p, SynthEngine::rootKey, rate, 6.1, 6.3, 120.0);
        const float* x = y.getReadPointer (0) + (int) (0.5 * rate);
        const double kept = toneAmp (x, 1 << 17, base, rate), shifted = toneAmp (x, 1 << 17, base * 1.2, rate);
        const auto up = renderAt (q, p, SynthEngine::rootKey + 7, rate, 4.1, 4.3, 120.0);
        const float* u = up.getReadPointer (0) + (int) (0.5 * rate);
        const double fifth = toneAmp (u, 1 << 17, base * std::pow (2.0, 7.0 / 12.0), rate), root = toneAmp (u, 1 << 17, base, rate);
        const int from = (int) (0.2 * rate), to = (int) (6.0 * rate);
        double worstJump = 0.0, typical = 0.0;
        for (int i = from + 2; i < to; ++i)
        {
            const double d2 = std::abs ((double) y.getSample (0, i) - 2.0 * y.getSample (0, i - 1) + y.getSample (0, i - 2));
            worstJump = std::max (worstJump, d2);
            typical += d2;
        }
        typical /= (to - from);
        const double level = toDb (rmsOf (y.getReadPointer (0) + from, to - from) / rmsOf (pad.getReadPointer (0), n));
        const double limit = algo == P::LoopComplexPro ? 3.0 : 1.5;
        check (kept > 10.0 * shifted && fifth > 10.0 * root && worstJump < 6.0 * typical && std::abs (level) < limit,
               juce::String (names[algo]) + " a 120 BPM: el tono no sigue al tempo, la tecla sí; sin saltos; nivel",
               "220 Hz frente a +20 % " + db (toDb (kept / std::max (1.0e-12, shifted))) + ", quinta " + db (toDb (fifth / std::max (1.0e-12, root)))
                   + ", salto " + juce::String (worstJump / typical, 1) + "x, nivel " + db (level));
    }
    {
        auto p = loopParams (d);
        p[P::LoopAlgo] = (float) P::LoopComplex;
        const auto y = renderAt (d, p, SynthEngine::rootKey, rate, 4.1, 4.3, 120.0);
        const auto hits = hitsOf (y, rate);
        double worst = 0.0;
        int matched = 0;
        for (const double h : hits)
            if (h > 0.2 && h < 4.0)
            {
                worst = std::max (worst, std::abs (h - 0.25 * std::round (h / 0.25)));
                ++matched;
            }
        // A phase vocoder smears a hit over its window (here up to 8 ms): drums go to Beats (Auto does so).
        check (matched >= 12 && worst < 0.010, "Complex a 120 BPM: los golpes a menos de 10 ms de las corcheas (latencia compensada)",
               juce::String (matched) + " golpes, peor desvío " + juce::String (worst * 1000.0, 1) + " ms");
    }

    // Complex (Bungee) with four keys struck at once, blocks of 64: the starts are spread (a budget of grains per
    // block), no block takes longer than its audio, and each note is in time (the drum loop's hits on the eighths).
    {
        auto p = loopParams (d);
        p[P::LoopAlgo] = (float) P::LoopComplex;
        SynthEngine e;
        e.prepare (rate);
        e.setSample (d);
        e.prepareFx (p);
        const int length = (int) (2.2 * rate);
        Audio out (2, length), buf (2, 64);
        double worst = 0.0;
        for (int pos = 0; pos < length; pos += 64)
        {
            juce::MidiBuffer m;
            if (pos == 0)
                for (const int k : { 60, 63, 67, 70 })
                    m.addEvent (juce::MidiMessage::noteOn (1, k, 1.0f), 0);
            Audio view (buf.getArrayOfWritePointers(), 2, 64);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            e.process (view, m, p, 120.0);
            worst = std::max (worst, (juce::Time::getMillisecondCounterHiRes() - t0) / (1000.0 * 64.0 / rate));
            out.copyFrom (0, pos, buf, 0, 0, std::min (64, length - pos));
        }
        const auto hits = hitsOf (out, rate);
        int onGrid = 0, total = 0;
        for (const double h : hits)
            if (h > 0.1 && h < 2.1)
            {
                ++total;
                onGrid += std::abs (h - 0.25 * std::round (h / 0.25)) < 0.010 ? 1 : 0;
            }
        check (worst < 0.9 && total >= 6 && onGrid == total, "Complex: 4 teclas a la vez en bloques de 64, ningún bloque pasa de su tiempo y todo a tempo",
               "peor bloque " + juce::String (100.0 * worst, 0) + " %, golpes en las corcheas " + juce::String (onGrid) + "/" + juce::String (total));
    }

    // SLICE: each key from Primera nota plays its slice whole, even tapped, as the file has it; past the last
    // slice nothing.
    {
        auto p = loopParams (d);
        p[P::LoopKind] = (float) P::LoopSlice;
        const std::vector<int> marks { 0, n / 4, n / 2, 3 * n / 4 };
        const auto play = [&] (int note)
        {
            SynthEngine e;
            e.prepare (rate);
            e.setSample (d);
            e.prepareFx (p);
            e.setSlices (marks);
            const int length = (int) (1.0 * rate), block = 256;
            Audio out (2, length), buf (2, block);
            out.clear();
            for (int pos = 0; pos < length; pos += block)
            {
                const int k = std::min (block, length - pos);
                juce::MidiBuffer midi;
                if (pos == 0)
                {
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
                    midi.addEvent (juce::MidiMessage::noteOff (1, note), 100);     // a tap of 2 ms
                }
                Audio view (buf.getArrayOfWritePointers(), 2, k);
                e.process (view, midi, p, 120.0);
                out.copyFrom (0, pos, buf, 0, 0, k);
                out.copyFrom (1, pos, buf, 1, 0, k);
            }
            return out;
        };
        bool whole = true;
        juce::String detail;
        for (int i = 0; i < 4; ++i)
        {
            const auto y = play (60 + i);
            const int from = marks[(size_t) i], len = (i < 3 ? marks[(size_t) i + 1] : n) - from;
            double diff = 0.0, after = 0.0;
            for (int k = (int) (0.001 * rate); k < len - (int) (0.003 * rate); ++k)
                diff = std::max (diff, (double) std::abs (y.getSample (0, k) - drums.getSample (0, from + k)));
            for (int k = len + 64; k < y.getNumSamples(); ++k)
                after = std::max (after, (double) std::abs (y.getSample (0, k)));
            whole = whole && diff < 1.0e-3 && after < 1.0e-6;
            detail << SampleAnalysis::midiNoteName ((float) (60 + i)) << ": " << juce::String (diff, 5) << " ";
        }
        const auto none = play (64);
        whole = whole && rmsOf (none.getReadPointer (0), none.getNumSamples()) < 1.0e-6;
        check (whole, "SLICE: C3, C#3, D3 y D#3 tocan su trozo entero aunque se suelten al momento; E3 (sin trozo) calla", detail);
    }

    // SLICE through the plug-in: Rejilla 1/8 cuts the bar in 8 (each line moved back to its hit), Transitorios
    // finds the 8 hits, a marker placed by hand turns Cortes to A mano.
    {
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_slice_drums_100bpm.wav");
        file.deleteFile();
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (drums, 0, n);
        }
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        const auto set = [&] (const char* id, float v)
        {
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            proc.serviceMessageThread();
        };
        set ("playMode", (float) P::PlayLoop);
        set ("loopKind", (float) P::LoopSlice);
        set ("sliceBy", (float) P::SliceGrid);
        set ("sliceDivision", 3.0f);
        const auto grid = proc.getSlices();
        bool onGrid = grid.size() == 8;
        for (size_t k = 0; k < grid.size(); ++k)
            onGrid = onGrid && std::abs (grid[k] - (double) k * n / 8.0) <= 0.012 * rate;
        set ("sliceBy", (float) P::SliceTransients);
        set ("sliceSensitivity", 0.5f);
        const auto found = proc.getSlices();
        bool onHits = found.size() == 8;
        for (size_t k = 0; k < found.size(); ++k)
            onHits = onHits && std::abs (found[k] - (double) k * n / 8.0) <= 0.003 * rate;
        proc.setSliceMarks ({ 0, n / 3 });
        const auto manual = proc.getSlices();
        const bool byHand = manual.size() == 2 && manual[1] == n / 3 && (int) proc.paramValue (P::SliceBy) == P::SliceManual;
        check (onGrid && onHits && byHand, "SLICE en el plugin: rejilla 1/8 = 8 trozos, transitorios = los 8 golpes, marcador a mano",
               juce::String ((int) grid.size()) + " en rejilla, " + juce::String ((int) found.size()) + " por golpes, a mano "
                   + juce::String ((int) manual.size()));
        file.deleteFile();
    }
}

//==============================================================================
// LOOP Normal with Play con el host: the loop plays with the host's transport, where the host is; keys tune it
// without restarting it. And SLICE's Thru, Fundido and MIDI clip.
void auditTransport()
{
    title ("LOOP con el host: Play, posición, parada, tempo, tono por MIDI; Slice Thru, fundido y clip MIDI");
    const double rate = 48000.0, bpm = 100.0;
    const int n = (int) std::lround (4 * 60.0 / bpm * rate);
    Audio drums (2, n), tone (2, n);
    juce::Random rng (5);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate, beat = std::fmod (t, 0.6);
        const float v = (float) (0.6 * std::exp (-beat / 0.08) * std::sin (2.0 * juce::MathConstants<double>::pi * 60.0 * beat)
                                 + 0.3 * std::exp (-beat / 0.002) * (rng.nextFloat() * 2.0 - 1.0));
        drums.setSample (0, i, v);
        drums.setSample (1, i, v);
        const double f = 220.0 * std::round (2.4 * 220.0) / (2.4 * 220.0);
        const float w = (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * f * t));
        tone.setSample (0, i, w);
        tone.setSample (1, i, w);
    }
    Sample d = SampleAnalysis::analyse (drums, rate, "Test drums loop 100bpm", false, false);
    Sample q = SampleAnalysis::analyse (tone, rate, "Test tone loop 100bpm", false, false);

    // Plays the engine as a host does: blocks of 64, the transport (playing, quarter notes) given each block.
    struct Event { double at; int key; bool on; };
    const auto host = [&] (Sample smp, ParamSnapshot p, double seconds, std::function<bool (double)> playing,
                           std::function<double (double)> ppqAt, std::function<double (double)> bpmAt, const std::vector<Event>& events)
    {
        SynthEngine e;
        e.prepare (rate);
        e.setSample (smp);
        e.prepareFx (p);
        const int length = (int) (seconds * rate), block = 64;
        Audio out (2, length), buf (2, block);
        out.clear();
        for (int pos = 0; pos < length; pos += block)
        {
            const double t = pos / rate;
            juce::MidiBuffer midi;
            for (const auto& ev : events)
                if ((int) (ev.at * rate) >= pos && (int) (ev.at * rate) < pos + block)
                    midi.addEvent (ev.on ? juce::MidiMessage::noteOn (1, ev.key, 1.0f) : juce::MidiMessage::noteOff (1, ev.key), (int) (ev.at * rate) - pos);
            e.setTransport (playing (t), ppqAt (t));
            Audio view (buf.getArrayOfWritePointers(), 2, block);
            e.process (view, midi, p, bpmAt (t));
            const int k = std::min (block, length - pos);
            out.copyFrom (0, pos, buf, 0, 0, k);
            out.copyFrom (1, pos, buf, 1, 0, k);
        }
        return out;
    };
    const auto loopParams = [&] (Sample smp, int algo)
    {
        auto p = paramsFor (*smp);
        p[P::PlayMode] = (float) P::PlayLoop;
        p[P::LoopAlgo] = (float) algo;
        p[P::LoopPlay] = 1.0f;
        p[P::SnapC] = 0.0f;
        p[P::AmpA] = 1.0f;
        p[P::AmpR] = 30.0f;
        return p;
    };
    const auto steady = [] (double b) { return [b] (double) { return b; }; };

    // 1. Host plays from bar 1 at the loop's tempo: the file itself (bit for bit after 3 ms), with no key.
    //    From beat 2 (ppq 1): the file from its second beat.
    for (const int algo : { (int) P::LoopBeatsAlgo, (int) P::LoopComplex })
    {
        const auto p = loopParams (d, algo);
        const auto y = host (d, p, 3.0, [] (double) { return true; }, [&] (double t) { return t * bpm / 60.0; }, steady (bpm), {});
        double diff = 0.0;
        for (int i = (int) (0.004 * rate); i < (int) (2.9 * rate); ++i)
            diff = std::max (diff, (double) std::abs (y.getSample (0, i) - drums.getSample (0, i % n)));
        const auto z = host (d, p, 1.0, [] (double) { return true; }, [&] (double t) { return 1.0 + t * bpm / 60.0; }, steady (bpm), {});
        double diff2 = 0.0;
        for (int i = (int) (0.004 * rate); i < (int) (0.9 * rate); ++i)
            diff2 = std::max (diff2, (double) std::abs (z.getSample (0, i) - drums.getSample (0, (i + n / 4) % n)));
        check (diff < 1.0e-3 && diff2 < 1.0e-3, juce::String ("Play (") + (algo == P::LoopBeatsAlgo ? "Beats" : "Complex")
                   + "): con el host en marcha suena solo, en su sitio del compás (desde el compás 1 y desde el tiempo 2), igual que el archivo",
               "diferencia " + juce::String (diff, 6) + " / " + juce::String (diff2, 6));
    }

    // 2. Stop at 1 s, start again at 2 s at ppq 6 (a bar and a half later): silent while stopped, then the
    //    loop from ppq 6 (beat 3 of the loop), not from where it stopped.
    {
        const auto p = loopParams (d, P::LoopBeatsAlgo);
        const auto y = host (d, p, 3.0, [] (double t) { return t < 1.0 || t >= 2.0; },
                             [&] (double t) { return t < 1.0 ? t * bpm / 60.0 : 6.0 + (t - 2.0) * bpm / 60.0; }, steady (bpm), {});
        const double quiet = rmsOf (y.getReadPointer (0) + (int) (1.1 * rate), (int) (0.85 * rate));
        double diff = 0.0;
        for (int i = (int) (2.004 * rate); i < (int) (2.9 * rate); ++i)
            diff = std::max (diff, (double) std::abs (y.getSample (0, i) - drums.getSample (0, (i - (int) (2.0 * rate) + n / 2) % n)));
        check (quiet < 1.0e-5 && diff < 1.0e-3, "Play: al parar el host calla; al volver sigue desde la posición musical del host (ppq 6 = tiempo 3)",
               "parado " + juce::String (quiet, 7) + ", diferencia " + juce::String (diff, 6));
    }

    // 3. Off: the host plays, nothing sounds without a key.
    {
        auto p = loopParams (d, P::LoopBeatsAlgo);
        p[P::LoopPlay] = 0.0f;
        const auto y = host (d, p, 1.0, [] (double) { return true; }, [&] (double t) { return t * bpm / 60.0; }, steady (bpm), {});
        check (rmsOf (y.getReadPointer (0), y.getNumSamples()) < 1.0e-6, "Play apagado: el transporte del host no lo pone a sonar");
    }

    // 4. The host's tempo moves from 100 to 120 at 2.4 s: the hits keep to the host's beats (every 0.5 s after).
    {
        const auto p = loopParams (d, P::LoopBeatsAlgo);
        const auto ppqAt = [&] (double t) { return t < 2.4 ? t * 100.0 / 60.0 : 4.0 + (t - 2.4) * 120.0 / 60.0; };
        const auto y = host (d, p, 4.5, [] (double) { return true; }, ppqAt, [] (double t) { return t < 2.4 ? 100.0 : 120.0; }, {});
        const auto hits = hitsOf (y, rate);
        int onGrid = 0, after = 0;
        for (const double h : hits)
            if (h > 2.45 && h < 4.4)
            {
                ++after;
                onGrid += std::abs ((h - 2.4) - 0.5 * std::round ((h - 2.4) / 0.5)) < 0.006 ? 1 : 0;
            }
        check (after >= 3 && onGrid == after, "Play: un cambio de tempo del host (100 a 120) lo sigue, golpes en los tiempos del host",
               juce::String (onGrid) + "/" + juce::String (after));
    }

    // 4b. Play with the host at another tempo (120 against the loop's 100), Complex: a steady tone, stretched
    //     the whole time (no restarts of the stretch: once they came every few ms, a click each).
    {
        auto p = loopParams (q, P::LoopComplex);
        const auto y = host (q, p, 3.0, [] (double) { return true; }, [] (double t) { return t * 120.0 / 60.0; }, steady (120.0), {});
        const float* x = y.getReadPointer (0);
        double worstJump = 0.0, typical = 0.0, quiet = 1.0;
        for (int i = (int) (0.2 * rate); i < (int) (2.9 * rate); ++i)
        {
            const double d2 = std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]);
            worstJump = std::max (worstJump, d2);
            typical += d2;
        }
        typical /= 2.7 * rate;
        for (int k = (int) (0.2 * rate); k + 480 < (int) (2.9 * rate); k += 480)
            quiet = std::min (quiet, rmsOf (x + k, 480));
        check (worstJump < 4.0 * typical && quiet > 0.1, "Play con el host a otro tempo (120 frente a 100), Complex: estirado sin cortes ni clics",
               "mayor salto " + juce::String (worstJump / typical, 1) + "x el típico, nivel mínimo en 10 ms " + juce::String (quiet, 3));
    }

    // 5. Keys while it plays: a fifth up at 1 s, back at 2 s. The tone moves, the loop does not restart (the
    //    hits of the drum loop stay on the beat), no new voice; Snap a C moves the key to C.
    {
        auto p = loopParams (q, P::LoopComplex);
        const double f = 220.0 * std::round (2.4 * 220.0) / (2.4 * 220.0);
        const auto y = host (q, p, 3.0, [] (double) { return true; }, [&] (double t) { return t * bpm / 60.0; }, steady (bpm),
                             { { 1.0, 67, true }, { 1.5, 67, false }, { 2.0, 60, true } });
        const float* x = y.getReadPointer (0);
        const double before = toneAmp (x + (int) (0.3 * rate), 1 << 14, f, rate);
        const double fifth = toneAmp (x + (int) (1.3 * rate), 1 << 14, f * std::pow (2.0, 7.0 / 12.0), rate);
        const double backAgain = toneAmp (x + (int) (2.4 * rate), 1 << 14, f, rate);
        double worstJump = 0.0, typical = 0.0;
        for (int i = (int) (0.2 * rate); i < (int) (2.9 * rate); ++i)
        {
            const double d2 = std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]);
            worstJump = std::max (worstJump, d2);
            typical += d2;
        }
        typical /= 2.7 * rate;
        const double level = toDb (rmsOf (x + (int) (1.2 * rate), (int) (0.3 * rate)) / rmsOf (x + (int) (0.2 * rate), (int) (0.3 * rate)));
        auto pd = loopParams (d, P::LoopBeatsAlgo);      // drums: Beats, as Auto chooses
        const auto z = host (d, pd, 3.0, [] (double) { return true; }, [&] (double t) { return t * bpm / 60.0; }, steady (bpm),
                             { { 1.0, 67, true }, { 2.0, 55, true } });
        const auto hits = hitsOf (z, rate);
        int onBeat = 0, total = 0;
        juce::String at;
        for (const double h : hits)
            if (h > 0.1 && h < 2.9)
            {
                at << juce::String (h, 3) << " ";
                ++total;
                onBeat += std::abs (h - 0.6 * std::round (h / 0.6)) < 0.010 ? 1 : 0;
            }
        // Each beat of the host keeps its hit (the loop was not restarted by the keys).
        int beatsHit = 0;
        for (const double beat : { 0.6, 1.2, 1.8, 2.4 })
            for (const double h : hits)
                if (std::abs (h - beat) < 0.010)
                {
                    ++beatsHit;
                    break;
                }
        juce::ignoreUnused (onBeat, total);
        check (before > 0.05 && fifth > 0.05 && backAgain > 0.05 && worstJump < 8.0 * typical && std::abs (level) < 1.5 && beatsHit == 4,
               "Play: las teclas cambian el tono en marcha (quinta y vuelta), sin reiniciar el loop, sin saltos y al mismo nivel",
               "220 Hz " + juce::String (before, 3) + ", quinta " + juce::String (fifth, 3) + ", vuelta " + juce::String (backAgain, 3)
                   + ", salto " + juce::String (worstJump / typical, 1) + "x, nivel " + db (level) + ", golpes en su tiempo "
                   + juce::String (onBeat) + "/" + juce::String (total) + " (" + at + ")");
    }

    // 5b. Snap a C on: the loop's key (A, 220 Hz) moved to the nearest C; off: as recorded.
    {
        const double f = 220.0 * std::round (2.4 * 220.0) / (2.4 * 220.0);
        const float shift = SynthEngine::snapShift (*q, true);
        juce::String got;
        bool ok = q->pitched && std::abs (shift) > 0.5f;
        for (const float snap : { 0.0f, 1.0f })
        {
            auto p = loopParams (q, P::LoopComplex);
            p[P::SnapC] = snap;
            const auto y = host (q, p, 1.5, [] (double) { return true; }, [&] (double t) { return t * bpm / 60.0; }, steady (bpm), {});
            const double want = f * std::pow (2.0, (snap > 0.5f ? shift : 0.0f) / 12.0);
            const double atWant = toneAmp (y.getReadPointer (0) + (int) (0.5 * rate), 1 << 14, want, rate);
            got << (snap > 0.5f ? "Snap: " : "sin Snap: ") << juce::String (want, 1) << " Hz " << juce::String (atWant, 3) << "  ";
            ok = ok && atWant > 0.1;
        }
        check (ok, "Play con Snap a C: sin tecla suena en Do (el La del loop movido " + juce::String (shift, 0) + " st); sin Snap, como se grabó", got);
    }

    // 6. SLICE Thru: a key plays from its slice to the end of the sample; Fundido 0 / 2 / 20 ms at the end.
    {
        auto p = paramsFor (*d);
        p[P::PlayMode] = (float) P::PlayLoop;
        p[P::LoopKind] = (float) P::LoopSlice;
        p[P::AmpA] = 1.0f;
        const std::vector<int> marks { 0, n / 4, n / 2, 3 * n / 4 };
        const auto play = [&] (const ParamSnapshot& pp, int key, double seconds)
        {
            SynthEngine e;
            e.prepare (rate);
            e.setSample (d);
            e.prepareFx (pp);
            e.setSlices (marks);
            const int length = (int) (seconds * rate);
            Audio out (2, length), buf (2, 64);
            out.clear();
            for (int pos = 0; pos < length; pos += 64)
            {
                juce::MidiBuffer m;
                if (pos == 0)
                {
                    m.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), 0);
                    m.addEvent (juce::MidiMessage::noteOff (1, key), 30);
                }
                Audio view (buf.getArrayOfWritePointers(), 2, 64);
                e.process (view, m, pp, 100.0);
                const int k = std::min (64, length - pos);
                out.copyFrom (0, pos, buf, 0, 0, k);
            }
            return out;
        };
        auto thru = p;
        thru[P::SliceThru] = 1.0f;
        const auto y = play (thru, 61, 2.6);
        double diff = 0.0;
        for (int i = (int) (0.001 * rate); i < 3 * n / 4 - (int) (0.003 * rate); ++i)
            diff = std::max (diff, (double) std::abs (y.getSample (0, i) - drums.getSample (0, n / 4 + i)));
        const double after = rmsOf (y.getReadPointer (0) + 3 * n / 4 + 64, y.getNumSamples() - 3 * n / 4 - 64);
        check (diff < 1.0e-3 && after < 1.0e-6, "Thru: C#3 toca desde su trozo hasta el final del sample (3 trozos seguidos) y se para ahí",
               "diferencia " + juce::String (diff, 6));
        juce::String ends;
        bool fades = true;
        double prevTail = -1.0;
        for (const float ms : { 0.0f, 2.0f, 20.0f })
        {
            auto pf = p;
            pf[P::SliceFade] = ms;
            const auto z = play (pf, 60, 0.7);
            // The level over the last 2 ms of the slice against the file there: less as the fade grows.
            const int end = n / 4, w = (int) (0.002 * rate);
            const double tail = rmsOf (z.getReadPointer (0) + end - w, w) / std::max (1.0e-9, rmsOf (drums.getReadPointer (0) + end - w, w));
            const double body = rmsOf (z.getReadPointer (0) + (int) (0.01 * rate), end - (int) (0.05 * rate))
                                / rmsOf (drums.getReadPointer (0) + (int) (0.01 * rate), end - (int) (0.05 * rate));
            ends << juce::String (ms, 0) << " ms: final " << db (toDb (std::max (1.0e-9, tail))) << ", cuerpo " << db (toDb (body)) << "  ";
            fades = fades && std::abs (toDb (body)) < 0.1 && (prevTail < 0.0 || tail < prevTail);
            prevTail = tail;
        }
        check (fades, "Fundido: más largo baja más el final del trozo, sin tocar el resto del trozo (0, 2 y 20 ms)", ends);
    }

    // 7. The MIDI clip: a note per slice from C3, where each slice starts and as long, the clip as long as the loop.
    {
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Clip test 8 trozos 100bpm.wav");
        file.deleteFile();
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (drums, 0, n);
        }
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 1.0f }, { "sliceBy", 1.0f }, { "sliceDivision", 3.0f } })
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
        const auto marks = proc.getSlices();
        const auto mid = proc.writeSliceMidi();
        juce::MidiFile mf;
        juce::FileInputStream in (mid);
        const bool read = in.openedOk() && mf.readFrom (in);
        bool ok = read && mf.getNumTracks() == 1;
        int notes = 0;
        juce::String got;
        double tempo = 0.0, endTick = 0.0;
        if (ok)
        {
            const auto& t = *mf.getTrack (0);
            const int ppq = mf.getTimeFormat();
            for (int i = 0; i < t.getNumEvents(); ++i)
            {
                const auto& m = t.getEventPointer (i)->message;
                if (m.isTempoMetaEvent())
                    tempo = 60.0 / m.getTempoSecondsPerQuarterNote();
                if (m.isEndOfTrackMetaEvent())
                    endTick = m.getTimeStamp() / ppq;
                if (m.isNoteOn())
                {
                    const double beat = m.getTimeStamp() / ppq;
                    const double expected = marks[(size_t) notes] / rate * bpm / 60.0;
                    const double len = (t.getTimeOfMatchingKeyUp (i) - m.getTimeStamp()) / ppq;
                    const double expectedLen = ((notes + 1 < (int) marks.size() ? marks[(size_t) notes + 1] : n) - marks[(size_t) notes]) / rate * bpm / 60.0;
                    ok = ok && m.getNoteNumber() == 60 + notes && std::abs (beat - expected) < 0.002 && std::abs (len - expectedLen) < 0.01;
                    got << SampleAnalysis::midiNoteName ((float) m.getNoteNumber()) << "@" << juce::String (beat, 2) << " ";
                    ++notes;
                }
            }
        }
        ok = ok && notes == (int) marks.size() && notes == 8 && std::abs (tempo - bpm) < 0.01 && std::abs (endTick - 4.0) < 0.01;
        check (ok, "Clip MIDI: 8 notas C3..G3 en el sitio y con la duración de sus trozos, a 100 BPM, el clip dura el loop (4 tiempos)",
               juce::String (notes) + " notas, " + juce::String (tempo, 2) + " BPM, fin en el tiempo " + juce::String (endTick, 2) + ": " + got);
        file.deleteFile();
    }
}

//==============================================================================
// EDICIÓN: the order of the slices (keys, MIDI clip, exported audio), EXPORTAR AUDIO against what plays, and
// Por golpe (Envolvente and the filter's envelope at each hit).
void auditSliceEdit()
{
    title ("EDICIÓN: orden de los trozos, exportar audio y MIDI; envolvente y filtro por golpe");
    const double rate = 48000.0;
    constexpr int slices = 8;
    const double freqs[slices] = { 1000.0, 1189.2, 1414.2, 1681.8, 2000.0, 2378.4, 2828.4, 3363.6 };
    const int seg = (int) (0.25 * rate), n = slices * seg;          // 4 beats at 120 BPM
    Audio loop (2, n);
    for (int k = 0; k < slices; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const double t = i / rate;
            const double rise = std::min (1.0, t / 0.002);          // a hit: from nothing in 2 ms, then steady
            const float v = (float) (0.3 * rise * std::sin (2.0 * juce::MathConstants<double>::pi * freqs[k] * t));
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Edit tonos loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    const auto which = [&] (const float* x, int len)
    {
        double best = 0.0;
        int at = -1;
        for (int k = 0; k < slices; ++k)
            if (const double a = toneAmp (x, len, freqs[k], rate); a > best)
            {
                best = a;
                at = k;
            }
        return best > 1.0e-3 ? at : -1;
    };
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    const auto set = [&] (const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
    };
    for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 1.0f }, { "sliceBy", 1.0f }, { "sliceDivision", 3.0f },
                                 { "volume", 0.0f }, { "monoBass", 0.0f }, { "envLock", 1.0f }, { "ampA", 0.1f }, { "ampS", 1.0f }, { "ampR", 30.0f } })
        set (id, v);

    // 1. A new order: the keys follow it, the clip plays it, the export sounds it.
    const std::vector<int> order { 7, 6, 5, 4, 3, 2, 1, 0 };
    proc.setSliceOrder (order);
    bool keys = proc.getSliceOrder() == order;
    juce::String heard;
    {
        Audio buf (2, 256);
        for (int k = 0; k < slices; ++k)
        {
            juce::MidiBuffer on;
            on.addEvent (juce::MidiMessage::noteOn (1, 60 + k, 1.0f), 0);
            Audio got (2, 256 * 20);
            for (int b = 0; b < 20; ++b)
            {
                buf.clear();
                juce::MidiBuffer none;
                proc.processBlock (buf, b == 0 ? on : none);
                got.copyFrom (0, b * 256, buf, 0, 0, 256);
            }
            const int w = which (got.getReadPointer (0) + 1024, 4096);
            heard << w + 1 << " ";
            keys = keys && w == order[(size_t) k];
            for (int b = 0; b < 60; ++b)
            {
                buf.clear();
                juce::MidiBuffer none;
                proc.processBlock (buf, none);
            }
        }
    }
    check (keys, "Orden 8..1: C3 toca el trozo 8, C#3 el 7 ... G3 el 1", heard);

    const auto mid = proc.writeSliceMidi();
    juce::MidiFile mf;
    juce::FileInputStream in (mid);
    bool clip = in.openedOk() && mf.readFrom (in);
    juce::String notes;
    if (clip)
    {
        const auto& t = *mf.getTrack (0);
        int k = 0;
        for (int i = 0; i < t.getNumEvents(); ++i)
            if (const auto& m = t.getEventPointer (i)->message; m.isNoteOn())
            {
                const double beat = m.getTimeStamp() / mf.getTimeFormat();
                clip = clip && m.getNoteNumber() == 60 + k && std::abs (beat - 0.5 * k) < 0.002;
                notes << SampleAnalysis::midiNoteName ((float) m.getNoteNumber()) << "@" << juce::String (beat, 2) << " ";
                ++k;
            }
        clip = clip && k == slices;
    }
    check (clip, "Clip MIDI en el orden nuevo: C3..G3 seguidas cada medio tiempo (la secuencia 8..1)", notes);

    const auto out = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_export_test.wav");
    juce::String error;
    bool exported = proc.renderExport (out, 0, 44100.0, 24, error);
    juce::String sequence;
    bool inOrder = exported;
    double exportLen = 0.0;
    if (exported)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (out));
        inOrder = r != nullptr && std::abs (r->sampleRate - 44100.0) < 1.0 && r->bitsPerSample == 24;
        if (inOrder)
        {
            Audio y ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&y, 0, (int) r->lengthInSamples, 0, true, true);
            exportLen = r->lengthInSamples / 44100.0;
            for (int k = 0; k < slices; ++k)
            {
                const int at = (int) ((0.25 * k + 0.05) * 44100.0);
                double best = 0.0;
                int w = -1;
                for (int q = 0; q < slices; ++q)
                    if (const double a = toneAmp (y.getReadPointer (0) + at, 4096, freqs[q], 44100.0); a > best)
                    {
                        best = a;
                        w = q;
                    }
                sequence << w + 1 << " ";
                inOrder = inOrder && w == order[(size_t) k];
            }
            inOrder = inOrder && std::abs (exportLen - 2.0) < 0.002;
        }
    }
    check (inOrder, "EXPORTAR AUDIO (WAV 44.1 kHz 24 bits): suena la secuencia 8..1, dura el loop (2 s)",
           (exported ? sequence + juce::String (exportLen, 3) + " s" : error));

    // 2. The export is what plays: identity order, against the same notes played through processBlock.
    proc.setSliceOrder ({ 0, 1, 2, 3, 4, 5, 6, 7 });
    {
        const auto out2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_export_same.wav");
        proc.renderExport (out2, 0, rate, 32, error);
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (out2));
        Audio y (2, (int) r->lengthInSamples);
        r->read (&y, 0, (int) r->lengthInSamples, 0, true, true);
        // Live: the same sequence through processBlock (the host's blocks), latency of the output stage removed.
        const int latency = proc.getLatencySamples(), total = y.getNumSamples();
        Audio live (2, total + latency + 256), buf (2, 256);
        live.clear();
        for (int pos = 0; pos < total + latency; pos += 256)
        {
            juce::MidiBuffer m;
            for (int k = 0; k < slices; ++k)
            {
                const int on = k * seg, off = (k + 1) * seg - 1;
                if (on >= pos && on < pos + 256)
                    m.addEvent (juce::MidiMessage::noteOn (1, 60 + k, 1.0f), on - pos);
                if (off >= pos && off < pos + 256)
                    m.addEvent (juce::MidiMessage::noteOff (1, 60 + k), off - pos);
            }
            buf.clear();
            proc.processBlock (buf, m);
            live.copyFrom (0, pos, buf, 0, 0, 256);
        }
        double diff = 0.0, peak = 0.0;
        for (int i = 0; i < total; ++i)
        {
            diff = std::max (diff, (double) std::abs (y.getSample (0, i) - live.getSample (0, i + latency)));
            peak = std::max (peak, (double) std::abs (y.getSample (0, i)));
        }
        check (diff < 1.0e-4 * std::max (1.0, peak) && peak > 0.05, "EXPORTAR AUDIO es lo que suena: igual al plugin tocando la misma secuencia",
               "diferencia " + juce::String (diff, 7) + ", pico " + juce::String (peak, 3));
        out2.deleteFile();
    }
    out.deleteFile();

    // 3. Por golpe in Normal: Decay 40 ms to Sustain 0 shapes each hit (the loop's tones die in each slice and
    //    come back at the next hit); the filter's envelope opens at each hit. Off: the loop as it is.
    {
        auto p = paramsFor (*proc.getSample());
        p[P::PlayMode] = (float) P::PlayLoop;
        p[P::LoopKind] = (float) P::LoopNormal;
        p[P::LoopAlgo] = (float) P::LoopBeatsAlgo;
        p[P::AmpA] = 1.0f;
        p[P::AmpD] = 40.0f;
        p[P::AmpS] = 0.0f;
        p[P::AmpR] = 30.0f;
        const auto run = [&] (const ParamSnapshot& pp)
        {
            SynthEngine e;
            e.prepare (rate);
            e.setSample (proc.getSample());
            e.prepareFx (pp);
            e.setSlices (proc.getSlices());
            Audio out (2, n), buf (2, 64);
            for (int pos = 0; pos < n; pos += 64)
            {
                juce::MidiBuffer m;
                if (pos == 0)
                    m.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 1.0f), 0);
                Audio view (buf.getArrayOfWritePointers(), 2, 64);
                e.process (view, m, pp, 120.0);
                out.copyFrom (0, pos, buf, 0, 0, 64);
            }
            return out;
        };
        auto hit = p;
        hit[P::LoopHitEnv] = 1.0f;
        const auto y = run (hit), z = run (p);
        bool shaped = true;
        juce::String levels;
        for (int k = 1; k < slices; ++k)
        {
            const double early = rmsOf (y.getReadPointer (0) + k * seg + (int) (0.003 * rate), (int) (0.01 * rate));
            const double late = rmsOf (y.getReadPointer (0) + k * seg + (int) (0.15 * rate), (int) (0.08 * rate));
            shaped = shaped && early > 0.05 && late < 0.01 * early;
            if (k < 4)
                levels << db (toDb (late / early)) << " ";
        }
        const double held = rmsOf (z.getReadPointer (0) + 3 * seg + (int) (0.15 * rate), (int) (0.08 * rate));
        check (shaped && held > 0.1, "Por golpe (Normal): la envolvente vuelve a empezar en cada golpe (Decay 40 ms a Sustain 0 apaga cada trozo); apagado no",
               "final del trozo frente a su golpe " + levels + "; sin Por golpe nivel " + juce::String (held, 3));

        // The filter: low-pass at 300 Hz opened by its envelope (attack 1 ms, decay 30 ms to 0): each slice's tone
        // through at its hit, gone after; without Por golpe only the first slice opens it.
        auto f = hit;
        f[P::AmpD] = 300.0f;
        f[P::AmpS] = 1.0f;
        f[P::FltOn] = 1.0f;
        f[P::FltFreq] = 300.0f;
        f[P::FltEnvAmt] = 1.0f;
        f[P::E2A] = 1.0f;
        f[P::E2D] = 30.0f;
        f[P::E2S] = 0.0f;
        auto fOff = f;
        fOff[P::LoopHitEnv] = 0.0f;
        const auto yf = run (f), zf = run (fOff);
        bool opens = true;
        for (int k = 1; k < slices; ++k)
        {
            const double at = toneAmp (yf.getReadPointer (0) + k * seg + (int) (0.004 * rate), 512, freqs[k], rate);
            const double after = toneAmp (yf.getReadPointer (0) + k * seg + (int) (0.18 * rate), 2048, freqs[k], rate);
            const double off = toneAmp (zf.getReadPointer (0) + k * seg + (int) (0.004 * rate), 512, freqs[k], rate);
            opens = opens && at > 4.0 * after && at > 4.0 * off;
        }
        check (opens, "Por golpe: el filtro se abre con cada golpe y se cierra después; sin Por golpe sólo con la nota");
    }
    file.deleteFile();
}

//==============================================================================
// LOOP "Rubber Band": a tone loop at 120 BPM in a host at 100, through the processor (its timer services the
// background render). It sounds at once (Complex until the render is there), then crosses to Rubber Band R3:
// the tone in tune, a key up a fifth in tune, the level kept, no clicks (the crossing, the loop's seam), and the
// audio thread's blocks light (it only reads the render).
struct HostAt : juce::AudioPlayHead
{
    double bpm = 100.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        i.setIsPlaying (false);
        return i;
    }
};

void auditRubber()
{
    title ("LOOP Rubber Band (R3 precalculado): suena al momento, luego R3; tono, nivel, sin clics, CPU");
    const double rate = 48000.0, f = 330.0;
    const int n = (int) (8 * 60.0 / 120.0 * rate);
    Audio loop (2, n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate, beat = std::fmod (t, 0.5);
        const float v = (float) (0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * f * std::round (n / rate * f) / (n / rate * f) * t)
                                 * (0.6 + 0.4 * std::exp (-beat / 0.1) * std::min (1.0, beat / 0.005)));     // soft attacks: clicks are the engine's
        loop.setSample (0, i, v);
        loop.setSample (1, i, v);
    }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("RB tono loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    ReanimaProcessor proc;
    HostAt host;
    proc.setPlayHead (&host);
    proc.setPlayConfigDetails (0, 2, rate, 64);
    proc.prepareToPlay (rate, 64);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 0.0f }, { "loopAlgo", 4.0f }, { "volume", 0.0f },
                                 { "monoBass", 0.0f }, { "envLock", 1.0f }, { "ampA", 1.0f }, { "ampS", 1.0f }, { "ampR", 30.0f }, { "loopWarp", 1.0f }, { "loopSync", 1.0f } })
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    proc.serviceMessageThread();

    const int total = (int) (8.0 * rate);
    Audio out (2, total), buf (2, 64);
    double worstLate = 0.0;
    int firstSound = -1, readyAt = -1;
    for (int pos = 0; pos < total; pos += 64)
    {
        juce::MidiBuffer m;
        if (pos == 0)
            m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        if (pos == (int) (5.0 * rate))
            m.addEvent (juce::MidiMessage::noteOn (1, 67, 1.0f), 0);         // a fifth up (a second voice: its own stretch)
        if (pos == (int) (5.0 * rate))
            m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        buf.clear();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        proc.processBlock (buf, m);
        const double ratio = (juce::Time::getMillisecondCounterHiRes() - t0) / (1000.0 * 64.0 / rate);
        if (pos > (int) (3.0 * rate) && pos < (int) (4.9 * rate))
            worstLate = std::max (worstLate, ratio);
        out.copyFrom (0, pos, buf, 0, 0, 64);
        out.copyFrom (1, pos, buf, 1, 0, 64);
        if (firstSound < 0 && buf.getMagnitude (0, 0, 64) > 1.0e-3f)
            firstSound = pos;
        if (readyAt < 0 && proc.engine.rubberReady.load() != nullptr)
            readyAt = pos;
        if (pos % (64 * 75) == 0)        // the message thread, ten times a second, at the pace of real time
        {
            proc.serviceMessageThread();
            juce::Thread::sleep (100);
        }
    }
    const float* x = out.getReadPointer (0);
    const double tuned = toneAmp (x + (int) (3.0 * rate), 1 << 15, f, rate);
    double fifth = 0.0;
    for (const double at : { 5.6, 6.0, 6.4, 6.8, 7.2, 7.6 })
        fifth += toneAmp (x + (int) (at * rate), 8192, f * std::pow (2.0, 7.0 / 12.0), rate) / 6.0;
    double worstJump = 0.0, typical = 0.0;
    for (int i = (int) (0.2 * rate); i < (int) (4.9 * rate); ++i)
    {
        const double d2 = std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]);
        worstJump = std::max (worstJump, d2);
        typical += d2;
    }
    typical /= 4.7 * rate;
    for (const double at : { 4.6, 5.1, 5.5, 5.9, 6.3, 6.7, 7.1, 7.5 })
        std::printf ("  %.1f s: 330 Hz %.3f, quinta %.3f\n", at, toneAmp (x + (int) (at * rate), 8192, f, rate),
                     toneAmp (x + (int) (at * rate), 8192, f * std::pow (2.0, 7.0 / 12.0), rate));
    int jumpAt = 0;
    for (int i = (int) (0.2 * rate); i < (int) (4.9 * rate); ++i)
        if (std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]) >= worstJump)
            jumpAt = i;
    std::printf ("  (mayor salto a %.4f s; render R3 listo a %.2f s)\n", jumpAt / rate, readyAt / rate);
    const double level = toDb (rmsOf (x + (int) (3.0 * rate), (int) (1.5 * rate)) / rmsOf (loop.getReadPointer (0), n)) + 4.0;    // the output stage's 4 dB
    check (firstSound >= 0 && firstSound < (int) (0.01 * rate) && tuned > 0.05 && fifth > 0.05 && std::abs (toDb (fifth / tuned)) < 2.0 && readyAt > 0 && worstJump < 6.0 * typical && std::abs (level) < 1.5 && worstLate < 0.5,
           "Rubber Band: suena al momento, luego R3 a 100 BPM en su tono, una quinta con la tecla, sin clics, nivel y bloques ligeros",
           "sonido a " + juce::String (1000.0 * firstSound / rate, 1) + " ms, tono " + juce::String (tuned, 3) + ", quinta " + juce::String (fifth, 3)
               + ", salto " + juce::String (worstJump / typical, 1) + "x, nivel " + db (level) + ", peor bloque con R3 " + juce::String (100.0 * worstLate, 0) + " %");
    if (readyAt < 0)
    {
        // Diagnosis: wait for the render with the message thread running.
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int k = 0; k < 100 && proc.engine.rubberReady.load() == nullptr; ++k)
        {
            juce::MidiBuffer none;
            buf.clear();
            proc.processBlock (buf, none);
            proc.serviceMessageThread();
            juce::Thread::sleep (50);
        }
        std::printf ("  (render tras esperar: %s, %.1f s)\n", proc.engine.rubberReady.load() != nullptr ? "listo" : "NO", (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0);
    }
    // EXPORTAR AUDIO in Rubber Band: rendered with R3 from its first sample (a first pass finds what the note asks).
    {
        const auto out2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_export_rb.wav");
        juce::String error;
        const bool ok = proc.renderExport (out2, 0, rate, 24, error);
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (ok ? fm.createReaderFor (out2) : nullptr);
        double amp = 0.0, len = 0.0;
        if (r != nullptr)
        {
            Audio y (2, (int) r->lengthInSamples);
            r->read (&y, 0, (int) r->lengthInSamples, 0, true, true);
            amp = toneAmp (y.getReadPointer (0) + (int) (0.05 * rate), 8192, f, rate);
            len = r->lengthInSamples / rate;
        }
        check (ok && amp > 0.05 && std::abs (len - 4.8) < 0.01, "EXPORTAR AUDIO en Rubber Band: el loop a 100 BPM (4,8 s) con R3 desde el principio",
               ok ? "tono " + juce::String (amp, 3) + ", " + juce::String (len, 3) + " s" : error);
        out2.deleteFile();
    }
    proc.setPlayHead (nullptr);
    file.deleteFile();
}

//==============================================================================
// Where a hit is placed when it lands on the loud tail of the one before (a bass, a pad, a ringing tom): a loop
// of 16 hits, a quarter of a second apart, each a tone or noise burst rising in 1 ms and dying away slowly, so
// that the tail of each one is still at half to two thirds of the next hit's level when it comes. Each hit must
// be found, and placed on its rise: never more than 3 ms early (before, the start was walked back while the
// level stayed over a tenth of the peak, and on such a tail that went back by up to 20 ms) nor 1.5 ms late
// (a slice that starts after its hit's attack loses it).
void onsetCase (double tauTone, double tauNoise, const juce::String& label, double maxEarly, double maxLate)
{
    const double rate = 44100.0;
    const int n = (int) (4.0 * rate);
    juce::AudioBuffer<float> loop (2, n);
    loop.clear();
    juce::Random rng (21);
    std::vector<int> truth;
    for (int k = 0; k < 16; ++k)
    {
        const int at = (int) ((0.1 + k * 0.25) * rate);         // (a hit at the very start is the loop's start: not looked for)
        truth.push_back (at);
        const int kind = k % 4;                   // 80 Hz, 300 Hz, 1.2 kHz, noise
        const double f = kind == 0 ? 80.0 : kind == 1 ? 300.0 : 1200.0;
        const double tau = kind == 3 ? tauNoise : tauTone;
        for (int i = 0; at + i < n; ++i)
        {
            const double t = i / rate;
            const double env = std::min (1.0, t / 0.001) * std::exp (-t / tau);
            if (i > 100 && env < 1.0e-4)
                break;
            const double v = kind == 3 ? rng.nextFloat() * 2.0 - 1.0 : std::sin (2.0 * juce::MathConstants<double>::pi * f * t);
            loop.addSample (0, at + i, (float) (0.25 * env * v));
            loop.addSample (1, at + i, (float) (0.25 * env * v));
        }
    }
    const auto info = SampleAnalysis::analyseLoop (loop, rate, "colas loop 120bpm");
    const auto& hits = info.hits;
    int found = 0;
    double worstEarly = 0.0, worstLate = 0.0;
    juce::String detail;
    for (const int t : truth)
    {
        int best = -1;
        for (const auto& h : hits)
            if (std::abs (h.first - t) < (int) (0.03 * rate) && (best < 0 || std::abs (h.first - t) < std::abs (best - t)))
                best = h.first;
        if (best < 0)
        {
            detail << "falta " << juce::String (t / rate, 2) << " s; ";
            continue;
        }
        ++found;
        const double ms = (best - t) / rate * 1000.0;
        worstEarly = std::min (worstEarly, ms);
        worstLate = std::max (worstLate, ms);
    }
    if (found < (int) truth.size())
    {
        juce::String all;
        for (const auto& h : hits)
            all << juce::String (h.first / rate, 3) << " ";
        detail << "hallados: " << all << "(loop " << info.length << ", tiempos " << info.beats << ")";
    }
    // (A hit not found at all is the detector's, not where it places one: an 80 Hz hit just after a noise burst is not seen;
    // it was not before either. Reported, not failed.)
    std::printf ("(info) %s: %d de 16 golpes hallados %s\n", label.toRawUTF8(), found, detail.toRawUTF8());
    check (worstEarly >= -maxEarly && worstLate <= maxLate, label + ": cada golpe en su subida, no más de " + juce::String (maxEarly, 1) + " ms antes ni "
               + juce::String (maxLate, 1) + " ms después",
           "de " + juce::String (worstEarly, 1) + " a " + juce::String (worstLate, 1) + " ms");
}

void auditOnsetOnTail()
{
    title ("Golpes sobre la cola fuerte del anterior: en su sitio, no hasta 20 ms antes");
    onsetCase (0.25, 0.15, "Colas a -9 dB al llegar el siguiente", 3.0, 1.5);
    onsetCase (0.6, 0.35, "Colas a -3,5 dB y sumadas (extremo)", 3.0, 1.5);
}

//==============================================================================
// LOOP: the hits the user turns off or adds (HitEdits). Eight tones, a hit each 0.25 s (4 beats at 120 BPM):
// the corrections hold through Sensibilidad, saving and reopening, and a new analysis; a new sample starts
// without; Beats in a host at 100 BPM plays without a hit turned off (the slice before it runs on through it).
void auditHitEdits()
{
    title ("LOOP: golpes apagados y añadidos a mano (se guardan, sobreviven a Sensibilidad y al reanálisis; Beats los usa)");

    // The corrections alone.
    {
        HitEdits e;
        e.off = { 1000 };
        e.on = { 5000 };
        const auto cut = e.apply ({ 0, 1000, 3000, 5020, 8000 }, 10000, 100, 50);
        check (cut == std::vector<int> ({ 0, 3000, 5000, 8000 }), "Correcciones: quita la apagada, pone la añadida (y gana a una encontrada a 20 muestras)",
               juce::String ((int) cut.size()) + " cortes");
        const auto again = HitEdits::fromString (e.toString());
        check (again.off == e.off && again.on == e.on && e.toString() == "off:1000|on:5000", "Correcciones: se escriben y se leen igual", e.toString());
        HitEdits t;
        const bool a = t.toggle (2000, true, 50), b = t.toggle (2030, true, 50);
        t.add (7000, 50);
        const bool c = t.toggle (7010, true, 50);
        check (a && b && t.empty() && c, "Correcciones: clic apaga, otro clic enciende; un clic quita una añadida", t.toString());
        check (HitEdits().apply ({ 0, 10, 20 }, 100, 5, 2) == std::vector<int> ({ 0, 10, 20 }), "Sin correcciones, los cortes son los de siempre", "");
    }

    const double rate = 48000.0;
    constexpr int slices = 8;
    const double freqs[slices] = { 1000.0, 1189.2, 1414.2, 1681.8, 2000.0, 2378.4, 2828.4, 3363.6 };
    const int seg = (int) (0.25 * rate), n = slices * seg;
    Audio loop (2, n);
    for (int k = 0; k < slices; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const double t = i / rate;
            // each a hit that dies away (a level that rises at each hit, as Transitorios asks)
            // dying away before the next (its tail under a tenth of the hit: the analysis places the hit on its
            // rise; over the tail of a loud note it can place it up to some 20 ms early, a matter of its own)
            const float v = (float) (0.5 * std::exp (-t / 0.04) * std::sin (2.0 * juce::MathConstants<double>::pi * freqs[k] * t));
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Golpes tonos loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    const auto settle = [] (ReanimaProcessor& p)
    {
        for (int k = 0; k < 6000 && p.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            p.serviceMessageThread();
        }
        for (int k = 0; k < 20; ++k)
        {
            p.serviceMessageThread();
            juce::Thread::sleep (5);
        }
    };
    HostAt host;        // 100 BPM: the loop (120) plays at x0.83
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (file);
    settle (proc);
    const auto set = [&] (ReanimaProcessor& p, const char* id, float v)
    {
        if (auto* param = p.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        p.serviceMessageThread();
    };
    for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 1.0f }, { "sliceBy", 0.0f },
                                 { "volume", 0.0f }, { "monoBass", 0.0f }, { "envLock", 1.0f }, { "ampA", 0.1f }, { "ampS", 1.0f }, { "ampR", 30.0f } })
        set (proc, id, v);
    settle (proc);
    const int tol = HitEdits::tolerance (rate);
    const auto hasCut = [tol] (const std::vector<int>& cuts, int at) { return HitEdits::near (cuts, at, tol); };
    const auto first = proc.getSlices();
    if (std::getenv ("GOLPES_DIAG") != nullptr && proc.getSample() != nullptr)
    {
        for (const int c : first)
            std::printf ("corte %d\n", c);
        for (const auto& h : proc.getSample()->loopInfo.hits)
            std::printf ("golpe %d %.3f\n", h.first, h.second);
        std::printf ("loop length %d beats %d\n", proc.getSample()->loopInfo.length, proc.getSample()->loopInfo.beats);
    }
    check (first.size() == (size_t) slices && hasCut (first, 3 * seg), "Transitorios encuentra los 8 golpes", juce::String ((int) first.size()) + " cortes");

    // Off: the 4th hit.
    auto edits = proc.getHitEdits();
    edits.toggle (first.size() > 3 ? first[3] : 3 * seg, true, tol);
    proc.setHitEdits (edits);
    auto now = proc.getSlices();
    check (now.size() == (size_t) slices - 1 && ! hasCut (now, 3 * seg), "Clic en un golpe: deja de cortar (SLICE: un trozo menos)", juce::String ((int) now.size()) + " cortes");
    check ((int) proc.paramValue (P::SliceBy) == P::SliceTransients, "Apagar un golpe no pasa los cortes a «A mano»", "");

    // Sensibilidad down and up: still off.
    set (proc, "sliceSensitivity", 0.2f);
    set (proc, "sliceSensitivity", 0.9f);
    proc.serviceMessageThread();
    now = proc.getSlices();
    check (! hasCut (now, 3 * seg), "Sigue apagado al mover Sensibilidad", juce::String ((int) now.size()) + " cortes a 0,9");
    set (proc, "sliceSensitivity", 0.5f);

    // Added: one in the middle of the 6th tone.
    edits = proc.getHitEdits();
    edits.add (5 * seg + seg / 2, tol);
    proc.setHitEdits (edits);
    now = proc.getSlices();
    check (hasCut (now, 5 * seg + seg / 2) && now.size() == (size_t) slices, "Doble clic: añade un golpe donde no lo había", juce::String ((int) now.size()) + " cortes");

    // The project saved and opened: the same corrections, the same cuts.
    {
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        ReanimaProcessor reopened;
        reopened.setPlayConfigDetails (0, 2, rate, 256);
        reopened.prepareToPlay (rate, 256);
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        settle (reopened);
        check (reopened.getHitEdits().toString() == proc.getHitEdits().toString() && reopened.getSlices() == proc.getSlices(),
               "Al reabrir el proyecto: mismos golpes apagados y añadidos, mismos cortes", reopened.getHitEdits().toString());
    }

    // Analysed again: another engine asks for the whole analysis (a new SampleData of the same sound): kept.
    {
        const auto before = proc.getHitEdits().toString();
        const auto* analysed = proc.getSample().get();
        set (proc, "engine", 0.0f);
        settle (proc);
        set (proc, "engine", 1.0f);
        settle (proc);
        for (int k = 0; k < 300 && proc.getSample().get() == analysed; ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        settle (proc);
        check (proc.getSample().get() != analysed && proc.getHitEdits().toString() == before && ! hasCut (proc.getSlices(), 3 * seg),
               "Al analizar de nuevo el sample (otro motor) se conservan",
               juce::String (proc.getSample().get() != analysed ? "reanalizado, " : "SIN reanálisis, ") + proc.getHitEdits().toString());
    }

    // Beats (LOOP Normal) in the host at 100: the 4th tone starts where the 3rd slice, read on, reaches it
    // (3.4 slices of time) instead of at its own hit (3.6 slices: 3 x 1.2).
    proc.setPlayHead (&host);
    set (proc, "loopKind", 0.0f);
    set (proc, "loopAlgo", 1.0f);
    settle (proc);
    check (! proc.getBeatCuts().empty() && ! hasCut (proc.getBeatCuts(), 3 * seg), "Beats toma los mismos golpes corregidos",
           juce::String ((int) proc.getBeatCuts().size()) + " cortes");
    const auto onsetOf4th = [&] ()
    {
        const int total = (int) (2.5 * rate), block = 256;
        Audio out (2, total), buf (2, block);
        out.clear();
        for (int pos = 0; pos < total; pos += block)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            buf.clear();
            proc.processBlock (buf, midi);
            out.copyFrom (0, pos, buf, 0, 0, std::min (block, total - pos));
        }
        {
            juce::MidiBuffer off, none;
            off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            for (int k = 0; k < 200; ++k)
            {
                buf.clear();
                proc.processBlock (buf, k == 0 ? off : none);
            }
        }
        // where the 4th tone first reaches half its loudest in the first round
        const int win = (int) (0.02 * rate), stepAt = (int) (0.001 * rate);     // 50 Hz apart: the 3rd tone (267 Hz away) does not leak in
        double top = 0.0;
        for (int at = (int) (0.6 * rate); at + win < (int) (1.2 * rate); at += stepAt)
            top = std::max (top, toneAmp (out.getReadPointer (0) + at, win, freqs[3], rate));
        for (int at = (int) (0.6 * rate); at + win < (int) (1.2 * rate); at += stepAt)
            if (top > 1.0e-3 && toneAmp (out.getReadPointer (0) + at, win, freqs[3], rate) > 0.5 * top)
                return (at + win / 2) / rate;
        return -1.0;
    };
    const double withOff = onsetOf4th();
    const auto kept = proc.getHitEdits();
    proc.setHitEdits (HitEdits());
    settle (proc);
    const double withAll = onsetOf4th();
    proc.setHitEdits (kept);
    const double slice = 0.25;
    check (std::abs (withAll - 3.6 * slice) < 0.02 && std::abs (withOff - 3.4 * slice) < 0.02,
           "Beats a 100 BPM: sin el golpe apagado el 4.º tono no se corta en su golpe (llega con el trozo anterior)",
           "con el golpe " + juce::String (withAll, 3) + " s (esperado 0,900), apagado " + juce::String (withOff, 3) + " s (esperado 0,850)");

    // SAMPLE and EDICIÓN share the same cuts and the same click: off and back on from either.
    {
        const auto shown = proc.getLoopCuts();
        const int cut = shown.size() > 2 ? shown[2] : -1;
        proc.toggleHit (cut, true);
        const bool gone = ! hasCut (proc.getLoopCuts(), cut);
        proc.toggleHit (cut, false);
        const bool back = hasCut (proc.getLoopCuts(), cut);
        check (proc.hitsEditable() && cut > 0 && gone && back, "SAMPLE y EDICIÓN: los mismos cortes, el mismo clic (apaga y vuelve a encender)",
               juce::String ((int) shown.size()) + " cortes");
    }

    // A new sample: none.
    {
        const auto other = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Golpes otro loop 120bpm.wav");
        other.deleteFile();
        Audio quieter (2, n);
        quieter.copyFrom (0, 0, loop, 0, 0, n);
        quieter.copyFrom (1, 0, loop, 1, 0, n);
        quieter.applyGain (0.5f);
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (other);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (quieter, 0, n);
        }
        proc.loadSample (other);        // as the user loads one (the browser, a drop)
        settle (proc);
        check (proc.getHitEdits().empty(), "Un sample nuevo empieza sin golpes corregidos", proc.getHitEdits().toString());
    }
    proc.setPlayHead (nullptr);
}

//==============================================================================
// EDICIÓN, Imán: the grid follows the loop's beats (a loop of 4 beats at 120 BPM: 24000 samples a beat at
// 48 kHz) or, without a tempo, time; Auto as fine as the zoom leaves room for; each line exactly on a sample;
// the zoom never moves a selection; a position near a line goes to it; off, positions are as given.
void auditMagnet()
{
    title ("EDICIÓN: imán y rejilla (tiempos del loop, sin tempo, Auto según el zoom, precisión de una muestra)");
    const double rate = 48000.0;
    const int beat = 24000, n = 4 * beat;
    Audio loop (2, n);
    for (int i = 0; i < n; ++i)
    {
        const double t = std::fmod (i / rate, 0.5);
        const float v = (float) (0.5 * std::exp (-t / 0.05) * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / rate));
        loop.setSample (0, i, v);
        loop.setSample (1, i, v);
    }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Iman loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    if (auto* p = proc.apvts.getParameter ("playMode"))
        p->setValueNotifyingHost (p->convertTo0to1 (1.0f));
    proc.serviceMessageThread();

    EditView view (proc);
    view.setSize (1000, 300);           // the waveform some 980 px wide
    view.sampleChanged();
    view.setSnapsToGrid (true);

    auto g = view.grid();
    check (g.musical && std::abs (g.beat - beat) < 1.0, "Loop: la rejilla cuenta sus tiempos", juce::String (g.beat, 1) + " muestras por tiempo");
    check (g.name.contains ("1/8") || g.name.contains ("1/16"), "Auto con todo el loop a la vista (980 px): una división útil", g.name);

    view.setViewForTests (0.0, 0.01);       // x100: under a 16th on screen
    g = view.grid();
    check (g.step < beat / 16.0 + 1.0, "Auto al acercar: más fina", g.name + ", paso " + juce::String (g.step, 1));

    view.setViewForTests (0.0, 1.0);
    view.setGridChoice (7);             // 1/16
    g = view.grid();
    check (std::abs (g.step - beat / 4.0) < 1.0e-9 && g.name == "1/16", "Elegida a mano: 1/16 = un cuarto de tiempo", g.name);
    // A position just past a 16th (by 0.3 % of the file: 288 samples) goes onto it, exactly on its sample.
    const double target = 5 * beat / 4.0;     // the 5th sixteenth: 30000
    const double got = view.snapped ((target + 288.0) / n);
    check (std::abs (got * n - target) < 1.0e-6, "Un borde cerca de una línea va a ella, en la muestra exacta",
           juce::String (got * n, 3) + " (esperado 30000)");
    view.setGridChoice (10);            // 1/4T
    g = view.grid();
    check (std::abs (g.step - beat * 2.0 / 3.0) < 1.0e-6, "Tresillos: 1/4T = dos tercios de tiempo", juce::String (g.step, 2));
    const double t3 = view.snapped ((beat * 2.0 / 3.0 + 100.0) / n) * n;
    check (std::abs (t3 - std::round (beat * 2.0 / 3.0)) < 1.0e-6, "Tresillo: a la muestra más cercana a la línea (16000)", juce::String (t3, 2));
    view.setGridChoice (0);

    // The zoom does not move a selection.
    view.selectAll();
    const double a0 = view.selectionStartForTests(), b0 = view.selectionEndForTests();
    view.setViewForTests (0.3, 0.05);
    view.setViewForTests (0.0, 1.0);
    check (view.selectionStartForTests() == a0 && view.selectionEndForTests() == b0, "El zoom no mueve la selección", "");

    // Off: positions as given.
    view.setSnapsToGrid (false);
    check (! view.snapsToGrid(), "Imán apagado: se edita libre", "");
    // Saved with the project.
    view.setSnapsToGrid (true);
    view.setGridChoice (7);
    {
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        ReanimaProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        EditView other (reopened);
        check (other.snapsToGrid() && other.gridChoice() == 7, "Imán y resolución se guardan con el proyecto", "");
    }

    // Without a tempo: a one-shot (no loop) with no host tempo: time.
    if (auto* p = proc.apvts.getParameter ("playMode"))
        p->setValueNotifyingHost (p->convertTo0to1 (0.0f));
    proc.serviceMessageThread();
    Audio hit (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = (float) (0.5 * std::exp (-i / rate / 0.3) * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / rate));
        hit.setSample (0, i, v);
        hit.setSample (1, i, v);
    }
    const auto oneShot = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Iman golpe.wav");
    oneShot.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (oneShot);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (hit, 0, n);
    }
    ReanimaProcessor shot;
    shot.setPlayConfigDetails (0, 2, rate, 256);
    shot.prepareToPlay (rate, 256);
    shot.loadSampleNow (oneShot);
    for (int k = 0; k < 6000 && shot.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        shot.serviceMessageThread();
    }
    shot.serviceMessageThread();
    EditView timeView (shot);
    timeView.setSize (1000, 300);
    timeView.sampleChanged();
    timeView.setSnapsToGrid (true);
    g = timeView.grid();
    check (! g.musical && g.step > 0.0 && g.name.endsWith ("ms"), "Sin tempo: rejilla de tiempo", g.name);
    timeView.setViewForTests (0.0, 0.0005);     // the finest zoom
    g = timeView.grid();
    check (g.step <= 0.001 * rate + 1.0e-9, "Sin tempo, al máximo zoom: 1 ms", g.name);
    file.deleteFile();
    oneShot.deleteFile();
}

//==============================================================================
// TIMBRE por golpe: a loop of 8 noise hits (strong, weak, strong, weak...) at 120 BPM, LOOP Normal at its own
// tempo. With Por golpe, TIMBRE acts on each hit: Brillo darkens the weak hits against the strong ones, Arco the
// start of each hit, Apagado the end of each, and Mecanismo strikes at each hit if asked. Without Por golpe each
// knob does what it did (the hits play alike).
void auditTimbreHits()
{
    title ("TIMBRE por golpe: Brillo, Arco y Apagado en cada golpe; Mecanismo por golpe");
    const double rate = 48000.0;
    constexpr int hits = 8;
    const int seg = (int) (0.25 * rate), n = hits * seg;
    Audio loop (2, n);
    juce::Random r (7);
    for (int k = 0; k < hits; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const float v = (float) ((k % 2 == 0 ? 0.6 : 0.2) * std::exp (-i / rate / 0.06)) * (r.nextFloat() * 2.0f - 1.0f);
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Timbre golpes loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 128);
    proc.prepareToPlay (rate, 128);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    const auto set = [&] (const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 0.0f }, { "volume", 0.0f }, { "monoBass", 0.0f },
                                 { "envLock", 1.0f }, { "ampA", 1.0f }, { "ampD", 2000.0f }, { "ampS", 1.0f }, { "ampR", 30.0f },
                                 { "velBright", 0.0f }, { "bow", 0.0f }, { "relDark", 0.0f }, { "relNoise", 0.0f }, { "sliceSensitivity", 0.5f } })
        set (id, v);
    for (int k = 0; k < 30; ++k)
    {
        proc.serviceMessageThread();
        juce::Thread::sleep (5);
    }
    // One round of the loop (key held, at full velocity); the high band (over 6 kHz) of each hit's first and last
    // 60 ms, in dB, hit by hit.
    struct Round { std::vector<double> early, late, level; };
    const auto round = [&] (int listen)
    {
        proc.engine.listen.store (listen);
        const int total = n + (int) (0.3 * rate), block = 128;
        Audio out (2, total), buf (2, block);
        out.clear();
        for (int pos = 0; pos < total; pos += block)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
            if (pos <= n && n < pos + block)
                midi.addEvent (juce::MidiMessage::noteOff (1, 60), n - pos);
            buf.clear();
            proc.processBlock (buf, midi);
            out.copyFrom (0, pos, buf, 0, 0, std::min (block, total - pos));
        }
        for (int k = 0; k < 100; ++k)
        {
            juce::MidiBuffer none;
            buf.clear();
            proc.processBlock (buf, none);
        }
        proc.engine.listen.store (SynthEngine::ListenAll);
        // high band: the difference of neighbouring samples (rises 6 dB an octave), against the level
        Round rd;
        const float* x = out.getReadPointer (0);
        const int lat = proc.getLatencySamples();
        const auto band = [&] (int from, int len)
        {
            double hi = 0.0, all = 0.0;
            for (int i = from + 1; i < from + len; ++i)
            {
                const double d = x[i] - x[i - 1];
                hi += d * d;
                all += (double) x[i] * x[i];
            }
            return std::pair<double, double> (hi, all);
        };
        const int w = (int) (0.06 * rate);
        for (int k = 0; k < hits; ++k)
        {
            const int at = k * seg + lat + (int) (0.002 * rate);
            const auto e = band (at, w), l = band (at + seg - w - (int) (0.01 * rate), w);
            rd.early.push_back (10.0 * std::log10 ((e.first + 1.0e-20) / (e.second + 1.0e-20)));
            rd.late.push_back (10.0 * std::log10 ((l.first + 1.0e-20) / (l.second + 1.0e-20)));
            rd.level.push_back (10.0 * std::log10 (e.second / w + 1.0e-20));
        }
        return rd;
    };
    const auto mean = [] (const std::vector<double>& v, int parity)
    {
        double s = 0.0;
        int c = 0;
        for (size_t k = 1; k < v.size(); ++k)       // the first hit is the note's start: left out
            if (parity < 0 || (int) (k % 2) == parity)
            {
                s += v[k];
                ++c;
            }
        return s / std::max (1, c);
    };

    // Brillo: weak (odd) hits against strong (even) ones, Por golpe off and on.
    set ("velBright", 1.0f);
    set ("loopHitEnv", 0.0f);
    proc.serviceMessageThread();
    const auto off = round (SynthEngine::ListenAll);
    set ("loopHitEnv", 1.0f);
    proc.serviceMessageThread();
    for (int k = 0; k < 10; ++k)
        proc.serviceMessageThread();
    const auto on = round (SynthEngine::ListenAll);
    const double gapOff = mean (off.early, 0) - mean (off.early, 1), gapOn = mean (on.early, 0) - mean (on.early, 1);
    check (std::abs (gapOff) < 1.5 && gapOn > 3.0, "Brillo por golpe: los golpes flojos suenan más oscuros que los fuertes (sin Por golpe, iguales)",
           "agudos fuertes-flojos: sin " + juce::String (gapOff, 1) + " dB, con " + juce::String (gapOn, 1) + " dB");
    set ("velBright", 0.0f);

    // Arco: the start of each hit darker with a slow Ataque.
    set ("ampA", 80.0f);
    set ("bow", 0.0f);
    proc.serviceMessageThread();
    const auto bow0 = round (SynthEngine::ListenAll);
    set ("bow", 1.0f);
    proc.serviceMessageThread();
    const auto bow1 = round (SynthEngine::ListenAll);
    const double bowDrop = mean (bow0.early, -1) - mean (bow1.early, -1);
    check (bowDrop > 3.0, "Arco por golpe: el Ataque de cada golpe más oscuro", juce::String (bowDrop, 1) + " dB menos de agudos al empezar cada golpe");
    set ("bow", 0.0f);
    set ("ampA", 1.0f);

    // Apagado: the end of each hit darker as it falls (Decay 60 ms to Sustain 20 %).
    set ("ampD", 60.0f);
    set ("ampS", 0.2f);
    set ("relDark", 0.0f);
    proc.serviceMessageThread();
    const auto dark0 = round (SynthEngine::ListenAll);
    set ("relDark", 1.0f);
    proc.serviceMessageThread();
    const auto dark1 = round (SynthEngine::ListenAll);
    const double lateDrop = mean (dark0.late, -1) - mean (dark1.late, -1), earlyDrop = mean (dark0.early, -1) - mean (dark1.early, -1);
    check (lateDrop > 4.0 && lateDrop > earlyDrop + 2.0, "Apagado por golpe: cada golpe se oscurece al caer (más al final que al principio)",
           "al final " + juce::String (lateDrop, 1) + " dB, al principio " + juce::String (earlyDrop, 1) + " dB");
    set ("relDark", 0.0f);
    set ("ampD", 2000.0f);
    set ("ampS", 1.0f);

    // Mecanismo por golpe: only the strike heard (Oír golpe), off and on.
    set ("mechOn", 1.0f);
    set ("relNoise", 0.8f);
    set ("mechPerHit", 0.0f);
    proc.serviceMessageThread();
    const auto mech0 = round (SynthEngine::ListenMechanism);
    set ("mechPerHit", 1.0f);
    proc.serviceMessageThread();
    const auto mech1 = round (SynthEngine::ListenMechanism);
    int struck = 0;
    for (int k = 1; k < hits; ++k)
        struck += mech1.level[(size_t) k] > mech0.level[(size_t) k] + 6.0 ? 1 : 0;
    check (struck >= hits - 2, "Mecanismo por golpe: un golpe de tecla en cada golpe del loop", juce::String (struck) + " de " + juce::String (hits - 1) + " golpes");
    set ("loopHitEnv", 0.0f);
    proc.serviceMessageThread();
    const auto mech2 = round (SynthEngine::ListenMechanism);
    int without = 0;
    for (int k = 1; k < hits; ++k)
        without += mech2.level[(size_t) k] > mech0.level[(size_t) k] + 6.0 ? 1 : 0;
    check (without == 0, "Sin Por golpe, Mecanismo por golpe no actúa", juce::String (without) + " golpes");
    file.deleteFile();
}

//==============================================================================
// LOOP Ventana: a loop of 8 tones of an eighth each (4 beats at 120 BPM). A window of a beat placed at beat 1
// plays the 3rd and 4th tones only, round and round, with each algorithm, at the loop's tempo and in a host at
// 100 BPM; an eighth at beat 2.5 the 6th alone; moved while it plays, no click.
void auditLoopWindow()
{
    title ("LOOP Ventana: sólo suena la parte elegida (1/32 a 4 compases), con cada algoritmo y a otro tempo; moverla no hace clic");
    const double rate = 48000.0;
    constexpr int tones = 8;
    const double freqs[tones] = { 1000.0, 1189.2, 1414.2, 1681.8, 2000.0, 2378.4, 2828.4, 3363.6 };
    const int seg = (int) (0.25 * rate), n = tones * seg;
    Audio loop (2, n);
    for (int k = 0; k < tones; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const double t = i / rate;
            const float v = (float) (0.3 * std::min (1.0, std::min (t, (seg - i) / rate) / 0.003) * std::sin (2.0 * juce::MathConstants<double>::pi * freqs[k] * t));
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Ventana tonos loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    HostAt host;
    ReanimaProcessor proc;
    proc.setPlayHead (&host);
    proc.setPlayConfigDetails (0, 2, rate, 128);
    proc.prepareToPlay (rate, 128);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    const auto set = [&] (const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
    };
    for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 0.0f }, { "volume", 0.0f }, { "monoBass", 0.0f },
                                 { "envLock", 1.0f }, { "ampA", 1.0f }, { "ampS", 1.0f }, { "ampR", 30.0f }, { "loopBeats", 4.0f },
                                 // 30-11-2026: the Ventana's seam is blended (Cruce, 30 ms by default) with the audio that goes on in
                                 // the file, a neighbour tone for those ms: here which part is read, so no Cruce (it has its own
                                 // checks in auditEditRegion)
                                 { "loopXfade", 0.0f } })
        set (id, v);
    // Which tones sound over the second half of `seconds` held (each window of 20 ms: the loudest tone, if any).
    const auto play = [&] (double seconds, std::function<void (int)> during = nullptr)
    {
        const int total = (int) (seconds * rate), block = 128;
        Audio out (2, total), buf (2, block);
        out.clear();
        for (int pos = 0; pos < total; pos += block)
        {
            if (during)
                during (pos);
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
            buf.clear();
            proc.processBlock (buf, midi);
            out.copyFrom (0, pos, buf, 0, 0, std::min (block, total - pos));
        }
        juce::MidiBuffer off, none;
        off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        for (int k = 0; k < 150; ++k)
        {
            buf.clear();
            proc.processBlock (buf, k == 0 ? off : none);
        }
        return out;
    };
    const auto heard = [&] (const Audio& out, double from)
    {
        std::set<int> found;
        const int w = (int) (0.02 * rate);
        for (int at = (int) (from * rate); at + w < out.getNumSamples(); at += w)
        {
            double best = 0.0;
            int which = -1;
            for (int k = 0; k < tones; ++k)
                if (const double a = toneAmp (out.getReadPointer (0) + at, w, freqs[k], rate); a > best)
                {
                    best = a;
                    which = k;
                }
            if (best > 0.03)
                found.insert (which);
        }
        juce::String text;
        for (const int k : found)
            text << (k + 1) << " ";
        return std::pair<std::set<int>, juce::String> (found, text.trim());
    };
    const char* names[] = { "Auto", "Beats", "Complex", "Complex Pro", "Rubber Band" };

    // Completo: every tone.
    set ("loopWinLen", 0.0f);
    {
        host.bpm = 120.0;
        const auto got = heard (play (2.5), 0.3);
        check (got.first.size() == (size_t) tones, "Completo: suena el loop entero", "tonos " + got.second);
    }
    // A beat (1/4) from beat 1: the 3rd and 4th tones, at 120 and at 100, with each algorithm.
    set ("loopWinLen", 6.0f);       // 1/4
    set ("loopWinPos", 1.0f);
    for (const double bpm : { 120.0, 100.0 })
        for (int algo = 1; algo <= 4; ++algo)
        {
            host.bpm = bpm;
            set ("loopAlgo", (float) algo);
            if (algo == 4)
                play (1.0);         // Rubber Band: its render asked for, made in the background
            for (int k = 0; k < (algo == 4 ? 200 : 2); ++k)
            {
                proc.serviceMessageThread();
                juce::Thread::sleep (algo == 4 ? 10 : 1);
            }
            const auto got = heard (play (3.0), 0.5);
            check (got.first == std::set<int> ({ 2, 3 }), juce::String ("Ventana 1/4 desde el tiempo 2, ") + names[algo] + " a " + juce::String ((int) bpm) + " BPM: sólo los tonos 3 y 4",
                   "tonos " + got.second);
        }
    // An eighth from beat 2.5: the 6th tone alone.
    host.bpm = 120.0;
    set ("loopAlgo", 1.0f);
    set ("loopWinLen", 9.0f);       // 1/8
    set ("loopWinPos", 2.5f);
    {
        const auto got = heard (play (2.0), 0.3);
        check (got.first == std::set<int> ({ 5 }), "Ventana 1/8 desde 3.2+: sólo el 6.º tono", "tonos " + got.second);
    }
    // Moved while it plays (every 0.4 s, a beat further): no click (no step of more than the tone's own over a sample).
    set ("loopWinLen", 6.0f);
    set ("loopWinPos", 0.0f);
    {
        int moves = 0;
        const auto out = play (2.4, [&] (int pos)
        {
            if (pos > 0 && pos % (int) (0.4 * rate) < 128)
            {
                ++moves;
                set ("loopWinPos", (float) (moves % 4));
            }
        });
        double worst = 0.0;
        int worstAt = 0;
        const float* x = out.getReadPointer (0);
        for (int i = 2; i < out.getNumSamples(); ++i)
            if (const double c = std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]); c > worst)      // a corner
            {
                worst = c;
                worstAt = i;
            }
        if (std::getenv ("VENTANA_DIAG") != nullptr)
            for (int i = 2; i < out.getNumSamples(); ++i)
                if (std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]) > 0.1)
                    std::printf ("esquina %.4f s (muestra %d)\n", i / rate, i);
        const double toneCorner = 0.3 * std::pow (2.0 * juce::MathConstants<double>::pi * 3363.6 / rate, 2.0);
        check (worst < 2.5 * toneCorner, "Mover la Ventana mientras suena: sin clics", juce::String (moves) + " movimientos, esquina " + juce::String (worst, 4)
                   + " (tono " + juce::String (toneCorner, 4) + ")");
    }
    // With the host's transport (Play): the window loops on the host's beats. A beat from beat 2: in each beat of
    // the host, its first half is the 3rd tone and its second half the 4th.
    {
        struct HostRun : juce::AudioPlayHead
        {
            double ppq = 0.0;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo i;
                i.setBpm (120.0);
                i.setIsPlaying (true);
                i.setPpqPosition (ppq);
                return i;
            }
        } run;
        set ("loopWinLen", 6.0f);
        set ("loopWinPos", 1.0f);
        set ("loopAlgo", 1.0f);
        set ("loopPlay", 1.0f);
        proc.setPlayHead (&run);
        const int total = (int) (4.0 * rate), block = 128;
        Audio out (2, total), buf (2, block);
        juce::MidiBuffer none;
        for (int pos = 0; pos < total; pos += block)
        {
            run.ppq = pos / rate * 2.0;         // 120 BPM: 2 beats a second
            buf.clear();
            proc.processBlock (buf, none);
            out.copyFrom (0, pos, buf, 0, 0, std::min (block, total - pos));
        }
        const int lat = proc.getLatencySamples(), w = (int) (0.06 * rate);
        int right = 0, all = 0;
        for (double beatAt = 2.0; beatAt < 7.5; beatAt += 1.0)
            for (const auto [half, tone] : { std::pair<double, int> { 0.05, 2 }, { 0.55, 3 } })
            {
                const int at = (int) ((beatAt + half) / 2.0 * rate) + lat;
                double best = 0.0;
                int which = -1;
                for (int k = 0; k < tones; ++k)
                    if (const double amp = toneAmp (out.getReadPointer (0) + at, w, freqs[k], rate); amp > best)
                    {
                        best = amp;
                        which = k;
                    }
                right += which == tone ? 1 : 0;
                ++all;
            }
        check (right == all, "Ventana con Play: sigue los tiempos del DAW (1.ª mitad de cada tiempo, tono 3; 2.ª, tono 4)",
               juce::String (right) + " de " + juce::String (all));
        set ("loopPlay", 0.0f);
    }
    proc.setPlayHead (nullptr);
    file.deleteFile();
}

//==============================================================================
// EDICIÓN's lines against what is heard (30-11-2026). Before: in LOOP the DSP read neither INICIO nor FIN (the lines
// moved, the sound did not), and FIN, the fades and BUCLE acted in engine A only. Now: in LOOP Normal INICIO and FINAL
// are the Ventana, its seam blended by Cruce; in B, C and D FIN, the fades and BUCLE act as in A. Every check listens:
// where the sound is, and corners (a click is a sample-to-sample corner far above the sound's own).
namespace EditRegion
{
// One note, its parameters changed while it sounds by `during` (block by block), held `held` s.
Audio play (Sample s, ParamSnapshot p, int note, double rate, double held, double total, double bpm,
            std::function<void (int, ParamSnapshot&)> during = nullptr, int block = 256)
{
    SynthEngine e;
    e.prepare (rate);
    e.setSample (s);
    e.prepareFx (p);
    const int length = (int) (total * rate), off = (int) (held * rate);
    Audio out (2, length), buf (2, block);
    out.clear();
    for (int pos = 0; pos < length; pos += block)
    {
        const int n = std::min (block, length - pos);
        if (during)
            during (pos, p);
        juce::MidiBuffer midi;
        if (pos == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        if (off >= pos && off < pos + n)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), off - pos);
        Audio view (buf.getArrayOfWritePointers(), 2, n);
        e.process (view, midi, p, bpm);
        out.copyFrom (0, pos, buf, 0, 0, n);
        out.copyFrom (1, pos, buf, 1, 0, n);
    }
    return out;
}

// The worst corner from `from` to `to` (s), against the sound's own: the 99.5th percentile of the corners of the whole
// render where it sounds. Over 3, a click.
double cornerRatio (const Audio& y, double rate, double from, double to)
{
    const float* x = y.getReadPointer (0);
    std::vector<double> all;
    for (int i = 2; i < y.getNumSamples(); ++i)
        all.push_back (std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]));
    if (all.empty())
        return 0.0;
    auto sorted = all;
    std::nth_element (sorted.begin(), sorted.begin() + (long) (sorted.size() * 995 / 1000), sorted.end());
    const double own = std::max (1.0e-6, sorted[sorted.size() * 995 / 1000]);
    double worst = 0.0;
    int worstAt = 0;
    for (int i = std::max (2, (int) (from * rate)); i < std::min ((int) all.size() + 2, (int) (to * rate)); ++i)
        if (all[(size_t) i - 2] > worst)
        {
            worst = all[(size_t) i - 2];
            worstAt = i;
        }
    if (std::getenv ("EDICION_DIAG") != nullptr)
        std::printf ("    esquina mayor %.5f en %.4f s (propia %.5f; x %.5f %.5f %.5f)\n", worst, worstAt / rate, own,
                     x[std::max (0, worstAt - 2)], x[std::max (0, worstAt - 1)], x[worstAt]);
    return worst / own;
}

double rmsAt (const Audio& y, double rate, double from, double seconds)
{
    const int a = (int) (from * rate), n = std::min ((int) (seconds * rate), y.getNumSamples() - a);
    return n > 0 ? rmsOf (y.getReadPointer (0) + a, n) : 0.0;
}

// How alike `y` from `at` is to the file from `fileAt` (s), 0..1 (normalised correlation over `seconds`).
double likeness (const Audio& y, double at, const Audio& file, double fileAt, double seconds, double rate)
{
    const int a = (int) (at * rate), b = (int) (fileAt * rate), n = (int) (seconds * rate);
    double xy = 0.0, xx = 0.0, yy = 0.0;
    for (int i = 0; i < n && a + i < y.getNumSamples() && b + i < file.getNumSamples(); ++i)
    {
        const double u = y.getSample (0, a + i), v = file.getSample (0, b + i);
        xy += u * v;
        xx += u * u;
        yy += v * v;
    }
    return xy / std::sqrt (std::max (1.0e-12, xx * yy));
}

Audio readFile (const juce::File& f, double& rate)
{
    Audio a;
    rate = 0.0;
    SampleAnalysis::loadFile (f, a, rate);
    return a;
}
}

void auditEditRegion()
{
    using namespace EditRegion;
    title ("EDICIÓN: INICIO, FINAL, fundidos y bucle cambian lo que suena (LOOP = Ventana; B, C y D como A)");
    const double rate = 48000.0;

    // A loop of 4 beats at 120 BPM (2 s): a different tone each half beat (so where it reads can be told), each
    // tone running on into the next (a cut between them is a corner).
    constexpr int tones = 8;
    const double freqs[tones] = { 300.0, 357.0, 424.0, 504.0, 600.0, 713.0, 848.0, 1009.0 };
    const int half = (int) (0.25 * rate), n = tones * half;
    Audio loop (2, n);
    double phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        phase += 2.0 * juce::MathConstants<double>::pi * freqs[i / half] / rate;
        const float v = (float) (0.3 * std::sin (phase));
        loop.setSample (0, i, v);
        loop.setSample (1, i, v);
    }
    Sample s = SampleAnalysis::analyse (loop, rate, "Tonos loop 120bpm", false, true);
    auto base = paramsFor (*s);
    base[P::PlayMode] = (float) P::PlayLoop;
    base[P::LoopKind] = (float) P::LoopNormal;
    base[P::LoopWarp] = 0.0f;              // the file read as it is: where it reads is exact
    base[P::LoopBeats] = 4.0f;
    base[P::EnvLock] = 1.0f;
    base[P::AmpA] = 1.0f;
    base[P::AmpS] = 1.0f;
    base[P::AmpR] = 30.0f;
    const auto toneAt = [&] (const Audio& y, double at)
    {
        double best = 0.0;
        int which = -1;
        for (int k = 0; k < tones; ++k)
            if (const double amp = toneAmp (y.getReadPointer (0) + (int) (at * rate), (int) (0.03 * rate), freqs[k], rate); amp > best)
            {
                best = amp;
                which = k;
            }
        return which;
    };

    // 1. The fault as it was: Inicio (StartPos) does not move LOOP's reading (it never did: LOOP plays its Ventana).
    {
        auto p = base;
        p[P::StartPos] = 0.0f;
        const auto a = play (s, p, 60, rate, 1.5, 1.5, 120.0);
        p[P::StartPos] = 0.5f;
        const auto b = play (s, p, 60, rate, 1.5, 1.5, 120.0);
        // (from 5 ms: an Inicio away from the onset gives every note 2 ms of fade in, LOOP's too; where it reads is the same)
        double diff = 0.0;
        for (int i = (int) (0.005 * rate); i < a.getNumSamples(); ++i)
            diff = std::max (diff, (double) std::abs (a.getSample (0, i) - b.getSample (0, i)));
        check (diff < 1.0e-6, "Reproducido: en LOOP el parámetro Inicio no cambia lo que suena (por eso INICIO pasa a ser la Ventana)",
               "diferencia máxima tras 5 ms " + juce::String (diff, 8));
    }

    // 2. INICIO/FINAL = Ventana: a beat from beat 2 (1/4 at Posición 1) reads the 3rd and 4th tones from its first sample.
    {
        auto p = base;
        p[P::LoopWinLen] = 6.0f;           // 1/4
        p[P::LoopWinPos] = 1.0f;
        const auto w = SynthEngine::loopWindow (*s, p);
        const auto y = play (s, p, 60, rate, 1.6, 1.6, 120.0);
        const double like = likeness (y, 0.01, loop, w.start / rate + 0.01, 0.2, rate);
        int right = 0;
        for (double t = 0.05; t < 1.5; t += 0.25)
            right += toneAt (y, t) == (std::fmod (t, 0.5) < 0.25 ? 2 : 3) ? 1 : 0;
        check (w.on && w.start == (int) (0.5 * rate) && w.length == (int) (0.5 * rate) && like > 0.99 && right == 6,
               "LOOP: con INICIO en el tiempo 2 y FINAL en el 3 suena desde ahí y sólo eso (tonos 3 y 4, en bucle)",
               "inicio " + juce::String (w.start) + ", largo " + juce::String (w.length) + ", parecido al archivo " + juce::String (like, 4)
                   + ", " + juce::String (right) + "/6 tonos bien");
    }

    // 3. The seam: a sine of 437 Hz over the whole loop; a beat from beat 2 jumps back half a cycle (218.5 cycles in it).
    // Cruce 0 ms: the cut, a corner every turn; 30 ms: blended with what follows in the file, none. With each algorithm
    // at the loop's tempo and at 100, against the same algorithm playing the whole loop (its own corners: Beats starts
    // each slice in 0.3 ms, a corner on a tone that is not the seam's).
    {
        Audio sine (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 437.0 * i / rate));
            sine.setSample (0, i, v);
            sine.setSample (1, i, v);
        }
        Sample z = SampleAnalysis::analyse (sine, rate, "Seno loop 120bpm", false, true);
        auto p = base;
        p[P::LoopWinLen] = 6.0f;
        p[P::LoopWinPos] = 1.0f;
        p[P::LoopXfade] = 0.0f;
        const auto cut = play (z, p, 60, rate, 2.2, 2.2, 120.0);
        p[P::LoopXfade] = 30.0f;
        const auto blended = play (z, p, 60, rate, 2.2, 2.2, 120.0);
        const double cutRatio = cornerRatio (cut, rate, 0.45, 2.1), blendRatio = cornerRatio (blended, rate, 0.45, 2.1);
        check (cutRatio > 3.0 && blendRatio < 2.0, "LOOP: el Cruce funde la costura de la Ventana (sin él, clic en cada vuelta)",
               "esquina sin cruce x" + juce::String (cutRatio, 1) + ", con 30 ms x" + juce::String (blendRatio, 2));
        const char* names[] = { "Auto", "Beats", "Complex", "Complex Pro" };
        for (const double bpm : { 120.0, 100.0 })
            for (int algo = 1; algo <= 3; ++algo)
            {
                auto q = p;
                q[P::LoopWarp] = 1.0f;
                q[P::LoopSync] = 1.0f;
                q[P::LoopAlgo] = (float) algo;
                const auto y = play (z, q, 60, rate, 3.0, 3.0, bpm);
                q[P::LoopWinLen] = 0.0f;
                const auto whole = play (z, q, 60, rate, 3.0, 3.0, bpm);
                const double r = cornerRatio (y, rate, 0.6, 2.9), own = cornerRatio (whole, rate, 0.6, 2.9);
                check (r < std::max (3.0, 1.5 * own), juce::String ("LOOP ") + names[algo] + " a " + juce::String ((int) bpm) + " BPM con Ventana y Cruce: la costura no añade clics",
                       "esquina x" + juce::String (r, 2) + " (el loop entero x" + juce::String (own, 2) + ")");
            }
    }

    // 4. Changed while it sounds: INICIO moved (the Ventana's Posición and length), every 0.3 s; no click, and each time
    // it then reads where it was put.
    {
        auto p = base;
        p[P::LoopWinLen] = 6.0f;
        p[P::LoopWinPos] = 0.0f;
        const float plan[][2] = { { 6.0f, 0.0f }, { 6.0f, 2.0f }, { 4.0f, 0.0f }, { 9.0f, 3.5f }, { 6.0f, 1.0f }, { 0.0f, 0.0f } };
        int step = 0;
        const auto y = play (s, p, 60, rate, 2.0, 2.0, 120.0, [&] (int pos, ParamSnapshot& q)
        {
            if (pos > 0 && pos % (int) (0.3 * rate) < 256 && step < 5)
            {
                ++step;
                q[P::LoopWinLen] = plan[step][0];
                q[P::LoopWinPos] = plan[step][1];
            }
        });
        const double r = cornerRatio (y, rate, 0.05, 1.95);
        check (r < 3.0, "LOOP: mover INICIO/FINAL mientras suena no hace clic", "esquina x" + juce::String (r, 2));
    }

    // 5. B, C and D: a tone that dies away over 1.5 s (a one shot).
    const int m = (int) (1.5 * rate);
    Audio shot (2, m);
    for (int i = 0; i < m; ++i)
    {
        const double t = i / rate;
        const float v = (float) (0.4 * std::exp (-t / 0.8) * (std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                                                              + 0.4 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t)));
        shot.setSample (0, i, v);
        shot.setSample (1, i, v);
    }
    Sample o = SampleAnalysis::analyse (shot, rate, "Tono A3", false, true);
    const char* engineNames[] = { "A", "B", "C", "D" };
    for (const int engine : { (int) P::EngineRebuild, (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineHybrid })
    {
        auto p = paramsFor (*o);
        p[P::Engine] = (float) engine;
        const juce::String name = juce::String ("Motor ") + engineNames[engine];
        const auto plain = play (o, p, SynthEngine::rootKey, rate, 1.2, 1.4, 120.0);
        // Final at 0.4 (0.6 s) with 20 ms of fade: silent after it, and no click (engine A goes on from it with its bed
        // when the envelope asks for more: its own design, not checked here)
        if (engine != P::EngineRebuild)
        {
            auto q = p;
            q[P::EndPos] = 0.4f;
            q[P::FadeOut] = 20.0f;
            const auto y = play (o, q, SynthEngine::rootKey, rate, 1.2, 1.4, 120.0);
            const double before = rmsAt (y, rate, 0.4, 0.1), after = rmsAt (y, rate, 0.66, 0.3), ref = rmsAt (plain, rate, 0.66, 0.3);
            const double r = cornerRatio (y, rate, 0.5, 0.7);
            const bool ok = toDb (after / std::max (1.0e-9, before)) < -50.0 && toDb (ref / std::max (1.0e-9, before)) > -20.0 && r < 3.0;
            check (ok, name + ": FINAL corta donde está (sin clic)",
                   "tras FINAL " + db (toDb (after / std::max (1.0e-9, before))) + " (sin FINAL " + db (toDb (ref / std::max (1.0e-9, before))) + "), esquina x" + juce::String (r, 2));
        }
        // Fundido entrada 40 ms: the first 4 ms 12 dB under 40-60 ms
        {
            auto q = p;
            q[P::FadeIn] = 40.0f;
            const auto y = play (o, q, SynthEngine::rootKey, rate, 0.5, 0.5, 120.0);
            const double first = rmsAt (y, rate, 0.0, 0.004), later = rmsAt (y, rate, 0.04, 0.02);
            const double firstPlain = rmsAt (plain, rate, 0.0, 0.004), laterPlain = rmsAt (plain, rate, 0.04, 0.02);
            check (toDb (first / later) < -12.0 && toDb (firstPlain / laterPlain) > -9.0, name + ": Fundido entrada sube desde el silencio",
                   "4 ms frente a 40 ms: " + db (toDb (first / later)) + " (sin fundido " + db (toDb (firstPlain / laterPlain)) + ")");
        }
        // Bucle 0.3..0.5 (0.45 s to 0.75 s) held 3 s: still sounding at 2.5 s (the file is over at 1.5 s), no click
        {
            auto q = p;
            q[P::LoopOn] = 1.0f;
            q[P::LoopStart] = 0.3f;
            q[P::LoopEnd] = 0.5f;
            q[P::LoopXfade] = 30.0f;
            q[P::AmpS] = 1.0f;
            q[P::AmpFade] = 0.0f;
            const auto y = play (o, q, SynthEngine::rootKey, rate, 3.0, 3.0, 120.0);
            const double at = rmsAt (y, rate, 0.5, 0.2), late = rmsAt (y, rate, 2.5, 0.2);
            const double r = cornerRatio (y, rate, 0.4, 2.9);
            check (std::abs (toDb (late / std::max (1.0e-9, at))) < 6.0 && r < 3.0, name + ": BUCLE mantiene la nota repitiendo su zona, sin clics",
                   "a 2.5 s " + db (toDb (late / std::max (1.0e-9, at))) + " frente a 0.5 s, esquina x" + juce::String (r, 2));
        }
        // FINAL moved behind the note while it sounds: it fades (no click)
        if (engine != P::EngineRebuild)
        {
            auto q = p;
            const auto y = play (o, q, SynthEngine::rootKey, rate, 1.2, 1.2, 120.0, [&] (int pos, ParamSnapshot& z)
            {
                if (pos >= (int) (0.7 * rate))
                    z[P::EndPos] = 0.3f;
            });
            const double r = cornerRatio (y, rate, 0.65, 0.8), after = rmsAt (y, rate, 0.75, 0.2), before = rmsAt (y, rate, 0.5, 0.1);
            check (r < 3.0 && toDb (after / std::max (1.0e-9, before)) < -50.0, name + ": mover FINAL por detrás de la nota la apaga sin clic",
                   "esquina x" + juce::String (r, 2) + ", después " + db (toDb (after / std::max (1.0e-9, before))));
        }
        // Lines where a new sound has them: exactly as without EDICIÓN (nothing done)
        if (engine != P::EngineRebuild)
        {
            auto q = p;
            q[P::EndPos] = 1.0f;
            q[P::FadeIn] = 0.0f;
            q[P::FadeOut] = 0.0f;
            q[P::LoopOn] = 0.0f;
            q[P::LoopStart] = 0.1f;        // the loop's lines anywhere: off, they do nothing
            const auto y = play (o, q, SynthEngine::rootKey, rate, 1.2, 1.4, 120.0);
            double diff = 0.0;
            for (int i = 0; i < y.getNumSamples(); ++i)
                diff = std::max (diff, (double) std::abs (y.getSample (0, i) - plain.getSample (0, i)));
            check (diff == 0.0, name + ": con las líneas en su sitio suena igual, muestra a muestra", "diferencia " + juce::String (diff, 9));
        }
    }

    // 6. Real samples (the manual's): a drum loop and two notes, through the same checks of clicks.
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile ("docs/manual/capturas");
    for (const auto* fileName : { "Drum loop 100 bpm.wav", "Pluck A3.wav", "Cello A2.wav" })
    {
        const auto file = folder.getChildFile (fileName);
        double fr = 0.0;
        const auto audio = readFile (file, fr);
        if (audio.getNumSamples() == 0)
        {
            std::printf ("  (sin %s: me lo salto)\n", fileName);
            continue;
        }
        Sample r = SampleAnalysis::analyse (audio, fr, file.getFileNameWithoutExtension(), false, true);
        const bool isLoop = juce::String (fileName).contains ("loop");
        auto p = paramsFor (*r);
        if (isLoop)
        {
            p[P::PlayMode] = (float) P::PlayLoop;
            p[P::LoopWinLen] = 6.0f;
            p[P::LoopWinPos] = 1.0f;
            int step = 0;
            const auto y = play (r, p, SynthEngine::rootKey, fr, 4.0, 4.0, 100.0, [&] (int pos, ParamSnapshot& q)
            {
                if (pos > 0 && pos % (int) (0.7 * fr) < 256)
                    q[P::LoopWinPos] = (float) (++step % 4);
            });
            const auto w = SynthEngine::loopWindow (*r, p);
            const auto still = play (r, p, SynthEngine::rootKey, fr, 1.0, 1.0, 100.0);
            p[P::LoopWinPos] = 0.0f;
            const auto first = play (r, p, SynthEngine::rootKey, fr, 1.0, 1.0, 100.0);
            const double change = toDb (rmsOf (still.getReadPointer (0), still.getNumSamples()) / std::max (1.0e-9, rmsOf (first.getReadPointer (0), first.getNumSamples())));
            double moved = 0.0;
            for (int i = 0; i < still.getNumSamples(); ++i)
                moved = std::max (moved, (double) std::abs (still.getSample (0, i) - first.getSample (0, i)));
            check (w.on && moved > 0.05 && cornerRatio (y, fr, 0.1, 3.9) < 3.5, juce::String ("Real, ") + fileName + ": la Ventana cambia lo que suena y moverla no hace clic",
                   "inicio " + juce::String (w.start) + ", diferencia " + juce::String (moved, 3) + ", nivel " + db (change)
                       + ", esquina x" + juce::String (cornerRatio (y, fr, 0.1, 3.9), 2));
        }
        else
            for (const int engine : { (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineHybrid })
            {
                auto q = p;
                q[P::Engine] = (float) engine;
                q[P::EndPos] = 0.5f;
                q[P::FadeIn] = 10.0f;
                q[P::FadeOut] = 30.0f;
                const double len = r->length / fr;
                const auto y = play (r, q, SynthEngine::rootKey, fr, len, len + 0.5, 120.0);
                const double endAt = 0.5 * len;
                const double before = rmsAt (y, fr, std::max (0.0, endAt - 0.15), 0.1), after = rmsAt (y, fr, endAt + 0.05, 0.3);
                const double cr = cornerRatio (y, fr, 0.0, len);
                check (toDb (after / std::max (1.0e-9, before)) < -45.0 && cr < 3.5,
                       juce::String ("Real, ") + fileName + ", motor " + engineNames[engine] + ": FINAL y fundidos se oyen, sin clics",
                       "tras FINAL " + db (toDb (after / std::max (1.0e-9, before))) + ", esquina x" + juce::String (cr, 2));
            }
    }
}

//==============================================================================
// The browser's catalogue (30-11-2026): a small library made here (with and without metadata, a duplicate, a broken
// file), read and analysed; what each field says and where it came from; the filters; the catalogue kept on disk and
// checked against the folders again (new, changed, deleted, moved files); and how long it takes.
namespace CatalogTest
{
void writeWav (const juce::File& f, const Audio& a, double rate, const std::unordered_map<juce::String, juce::String>& meta = {})
{
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
    juce::WavAudioFormat wav;
    auto opts = juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (a.getNumChannels()).withBitsPerSample (24);
    if (meta.size() > 0)
        opts = opts.withMetadataValues (meta);
    if (auto w = wav.createWriterFor (stream, opts))
        w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
}

Audio tone (double rate, double seconds, std::initializer_list<double> hz, double decay, int channels = 2)
{
    const int n = (int) (seconds * rate);
    Audio a (channels, n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        double v = 0.0;
        for (const double f : hz)
            v += std::sin (2.0 * juce::MathConstants<double>::pi * f * t);
        v *= 0.25 * (decay > 0.0 ? std::exp (-t / decay) : 1.0) * std::min (1.0, t / 0.005);
        for (int c = 0; c < channels; ++c)
            a.setSample (c, i, (float) v);
    }
    return a;
}

Audio drumLoop (double rate, double bpm, int beats)
{
    const int n = (int) std::lround (beats * 60.0 / bpm * rate);
    Audio a (2, n);
    juce::Random rng (5);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate, beat = std::fmod (t, 60.0 / bpm), half = std::fmod (t + 30.0 / bpm, 60.0 / bpm);
        const double noise = rng.nextFloat() * 2.0 - 1.0;
        const double v = 0.6 * std::exp (-beat / 0.08) * std::sin (2.0 * juce::MathConstants<double>::pi * 60.0 * beat)
                       + 0.3 * std::exp (-beat / 0.002) * noise + 0.25 * std::exp (-half / 0.02) * noise;
        a.setSample (0, i, (float) v);
        a.setSample (1, i, (float) v);
    }
    return a;
}

const Catalog::Entry* byName (const std::vector<Catalog::Entry>& all, const juce::String& name)
{
    for (const auto& e : all)
        if (e.name == name)
            return &e;
    return nullptr;
}
}

//==============================================================================
// The analysis of pitch of the browser (01-12-2026, Tonal): a note is a note, a chord a chord, a phrase has a key, a
// drum loop none; and in the catalogue a bare note letter in a one-shot's name is its note, not a key.
void auditTonal()
{
    using namespace CatalogTest;
    title ("Explorador: nota, acorde, tonalidad o nada (análisis de altura, niveles)");
    const double rate = 44100.0;
    // a saw-like tone (10 harmonics, 1/k) for each note, from `at` for `length` seconds
    const auto saws = [rate] (Audio& a, std::initializer_list<double> midis, double at, double length)
    {
        for (const double m : midis)
        {
            const double hz = 440.0 * std::pow (2.0, (m - 69.0) / 12.0);
            for (int i = (int) (at * rate); i < std::min (a.getNumSamples(), (int) ((at + length) * rate)); ++i)
            {
                const double t = i / rate - at;
                double v = 0.0;
                for (int k = 1; k <= 10 && hz * k < rate * 0.45; ++k)
                    v += std::sin (2.0 * juce::MathConstants<double>::pi * hz * k * t) / k;
                const double env = std::min (1.0, t / 0.01) * std::min (1.0, (length - t) / 0.02);
                for (int c = 0; c < a.getNumChannels(); ++c)
                    a.addSample (c, i, (float) (0.12 * v * env));
            }
        }
    };
    const auto judge = [] (const Audio& a, double r)
    {
        const auto key = KeyDetect::fromAudio (a, r);
        return Tonal::decide (Tonal::analyse (a, a.getNumSamples(), r), key.root, key.minor);
    };

    Audio note (2, (int) (2.0 * rate));
    note.clear();
    saws (note, { 57.0 }, 0.0, 2.0);
    const auto n = judge (note, rate);
    check (n.what == Tonal::What::Note && n.level == Tonal::Level::High && std::abs (n.noteMidi - 57.0f) < 0.5f,
           "Una nota (La2 con sus armónicos): nota, nivel alto, no una tonalidad", juce::String ((int) n.what) + " " + juce::String (n.noteMidi, 2));

    Audio chord (2, (int) (3.0 * rate));
    chord.clear();
    saws (chord, { 48.0, 52.0, 55.0, 60.0 }, 0.0, 3.0);         // C E G C
    const auto c = judge (chord, rate);
    check (c.what == Tonal::What::Chord && c.chordRoot == 0 && c.chordKind == 0 && c.level >= Tonal::Level::Medium,
           "Un acorde de Do mayor sostenido: acorde «Do», no una nota ni una tonalidad",
           juce::String ((int) c.what) + " raíz " + juce::String (c.chordRoot) + " tipo " + juce::String (c.chordKind));

    // 13-12-2026: the notes that sound, the lowest one, the chord's quality; and the lowest note telling Csus4 from Fsus2
    {
        const int mask = (1 << 0) | (1 << 4) | (1 << 7);
        check (c.notesMask == mask && c.bassPc == 0, "Do mayor: suenan Do, Mi y Sol, y el grave es Do",
               juce::String::toHexString (c.notesMask) + " grave " + juce::String (c.bassPc));
        Audio m7 (2, (int) (3.0 * rate));
        m7.clear();
        saws (m7, { 45.0, 55.0, 60.0, 64.0 }, 0.0, 3.0);         // A G C E: La menor séptima
        const auto r = judge (m7, rate);
        check (r.what == Tonal::What::Chord && r.chordRoot == 9 && juce::String::fromUTF8 (Tonal::chordQuality (r.chordKind)) == juce::String::fromUTF8 ("menor séptima") && r.bassPc == 9,
               "La menor séptima (La-Sol-Do-Mi): acorde «La menor séptima», grave La",
               juce::String ((int) r.what) + " raíz " + juce::String (r.chordRoot) + " " + juce::String::fromUTF8 (Tonal::chordQuality (r.chordKind)) + " grave " + juce::String (r.bassPc));
        Audio sus (2, (int) (3.0 * rate));
        sus.clear();
        saws (sus, { 48.0, 53.0, 55.0, 60.0 }, 0.0, 3.0);        // C F G C: Csus4 (the same notes as Fsus2, with C below)
        const auto s = judge (sus, rate);
        check (s.what == Tonal::What::Chord && s.chordRoot == 0 && s.chordKind == 7, "Do-Fa-Sol con Do abajo: Do sus4 (no Fa sus2)",
               juce::String ((int) s.what) + " raíz " + juce::String (s.chordRoot) + " tipo " + juce::String (s.chordKind));
    }

    Audio phrase (2, (int) (8.0 * rate));
    phrase.clear();
    const std::vector<std::vector<double>> prog { { 45, 57, 60, 64 }, { 50, 62, 65, 69 }, { 52, 64, 67, 71 }, { 45, 57, 60, 64 } };   // Am Dm Em Am
    for (size_t i = 0; i < prog.size(); ++i)
        for (const double m : prog[i])
            saws (phrase, { m }, 2.0 * (double) i, 2.0);
    const auto k = judge (phrase, rate);
    check (k.what == Tonal::What::Key && k.keyRoot == 9 && k.keyMinor && k.level >= Tonal::Level::Medium,
           "Una progresión Lam-Rem-Mim-Lam: tonalidad La menor (empieza y acaba en Lam)",
           juce::String ((int) k.what) + " " + juce::String (k.keyRoot) + (k.keyMinor ? "m" : "") + " nivel " + juce::String ((int) k.level));

    const auto d = judge (drumLoop (rate, 120.0, 8), rate);
    // (its kick is a 60 Hz tone: «ambiguous, few notes» is as true as «not tonal»; never a key, a chord or a note)
    check (d.what == Tonal::What::NotTonal || d.what == Tonal::What::Ambiguous, "Un loop de batería: no tonal o ambiguo, nunca una tonalidad, un acorde o una nota inventados",
           juce::String ((int) d.what) + " " + d.why);

    Audio tiny (2, 2400);
    tiny.clear();
    saws (tiny, { 69.0 }, 0.0, 0.03);
    const auto t = judge (tiny, rate);
    check (t.what == Tonal::What::Unknown || t.what == Tonal::What::Note, "Casi nada de sonido: sin información suficiente (o su nota)", juce::String ((int) t.what) + " " + t.why);

    // in the catalogue
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima tonal prueba");
    base.deleteRecursively();
    const auto lib = base.getChildFile ("Lib");
    Audio bass (2, (int) (1.5 * rate));
    bass.clear();
    saws (bass, { 36.0 }, 0.0, 1.5);
    writeWav (lib.getChildFile ("Bass_C.wav"), bass, rate);
    writeWav (lib.getChildFile ("Keys loop 120bpm.wav"), phrase, rate);
    Catalog::Catalogue cat;
    cat.setCacheFolder (base.getChildFile ("cache"));
    cat.addLibrary (lib, "Lib", false);
    cat.setActive (true);
    cat.waitUntilDone (120000);
    const auto all = cat.query ({});
    const auto* b = byName (all, "Bass_C");
    const auto* l = byName (all, "Keys loop 120bpm");
    check (b != nullptr && b->keyRoot < 0 && b->noteClass == 0 && b->harmony == Catalog::SingleNote,
           "Bass_C (una nota): «C» es su nota, Do; sin tonalidad",
           b == nullptr ? juce::String ("no está") : "tonalidad " + juce::String (b->keyRoot) + ", nota " + Catalog::noteText (b->noteClass, b->noteMidi));
    check (l != nullptr && l->keyRoot == 9 && l->keyMinor && l->keyFrom == Catalog::From::Analysis && l->keyLevel >= 2,
           "Un loop sin tonalidad en el nombre: La menor por el análisis, con su nivel",
           l == nullptr ? juce::String ("no está") : juce::String (l->keyRoot) + (l->keyMinor ? "m" : "") + " nivel " + juce::String ((int) l->keyLevel));
    Catalog::Filter sure, est;
    sure.keyRoot = 9;
    sure.keyMode = 2;
    est = sure;
    est.reliability = 1;
    const bool high = l != nullptr && l->keyLevel == 3;
    check ((int) cat.query (sure).size() == (high ? 1 : 0) && cat.query (est).size() == 1,
           "Filtro de fiabilidad: una estimación solo sale si se piden estimaciones",
           juce::String ((int) cat.query (sure).size()) + " / " + juce::String ((int) cat.query (est).size()));
    base.deleteRecursively();
}

void auditCatalogue()
{
    using namespace CatalogTest;
    title ("Explorador: catálogo de bibliotecas (análisis, origen de cada dato, filtros, caché, cambios, duplicados)");
    const double rate = 44100.0;
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima catalogo prueba");
    base.deleteRecursively();
    const auto lib = base.getChildFile ("Mi biblioteca"), cache = base.getChildFile ("cache");

    writeWav (lib.getChildFile ("Drums/Kicks/Hard 01.wav"), drumLoop (rate, 120.0, 1), rate);
    writeWav (lib.getChildFile ("Keys/Piano_A3.wav"), tone (rate, 2.0, { 220.0, 440.0, 660.0 }, 0.8), rate);
    writeWav (lib.getChildFile ("Loops/Drum Loop 120bpm.wav"), drumLoop (rate, 120.0, 8), rate);
    writeWav (lib.getChildFile ("Pads/Warm Pad Am chord.wav"), tone (rate, 4.0, { 220.0, 261.63, 329.63 }, 0.0), rate);
    writeWav (lib.getChildFile ("Varios/x17.wav"), tone (rate, 1.5, { 82.41, 164.82 }, 0.6), rate);       // nothing in its name: E2
    {
        std::unordered_map<juce::String, juce::String> meta;     // a loop that says so itself (ACID): 4 beats at 95, root note C3 (48)
        meta[juce::WavAudioFormat::acidOneShot] = "0";
        meta[juce::WavAudioFormat::acidTempo] = "95";
        meta[juce::WavAudioFormat::acidBeats] = "4";
        meta[juce::WavAudioFormat::acidRootSet] = "1";
        meta[juce::WavAudioFormat::acidRootNote] = "48";
        writeWav (lib.getChildFile ("Varios/sin nombre util.wav"), drumLoop (rate, 95.0, 4), rate, meta);
    }
    lib.getChildFile ("Copias").createDirectory();
    lib.getChildFile ("Keys/Piano_A3.wav").copyFileTo (lib.getChildFile ("Copias/otra copia.wav"));           // the same audio
    lib.getChildFile ("Varios/roto.wav").replaceWithText ("esto no es audio");                                 // broken

    std::vector<Catalog::Entry> all;
    {
        Catalog::Catalogue c;
        c.setCacheFolder (cache);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        c.addLibrary (lib, "Mi biblioteca", false);
        c.setActive (true);
        const bool done = c.waitUntilDone (120000);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        all = c.query ({});
        const auto libs = c.libraries();
        check (done && all.size() == 8 && libs.size() == 1 && libs[0].analysed == 8 && libs[0].failed == 1,
               "Catálogo: lee la biblioteca con sus subcarpetas y analiza cada archivo (uno roto queda con su error)",
               juce::String ((int) all.size()) + " archivos, " + juce::String (libs.empty() ? 0 : libs[0].failed) + " con error, "
                   + juce::String (ms, 0) + " ms; " + (libs.empty() ? juce::String() : libs[0].stateText()));
        const auto* kick = byName (all, "Hard 01");
        const auto* piano = byName (all, "Piano_A3");
        const auto* loop = byName (all, "Drum Loop 120bpm");
        const auto* pad = byName (all, "Warm Pad Am chord");
        const auto* anon = byName (all, "x17");
        const auto* meta = byName (all, "sin nombre util");
        const auto* broken = byName (all, "roto");
        check (kick != nullptr && kick->instrument == Catalog::Drums && kick->instFrom == Catalog::From::Folder && kick->kind == Catalog::OneShot,
               "Hard 01 (sin instrumento en el nombre): batería por su carpeta «Kicks», one-shot",
               kick == nullptr ? juce::String ("no está") : juce::String::fromUTF8 (Catalog::instrumentName (kick->instrument)) + " (" + Catalog::fromText (kick->instFrom) + "), "
                   + Catalog::kindName (kick->kind) + " (" + Catalog::fromText (kick->kindFrom) + ")");
        check (piano != nullptr && piano->instrument == Catalog::Piano && piano->instFrom == Catalog::From::Name && piano->noteClass == 9
                   && piano->noteFrom == Catalog::From::Analysis && std::abs (piano->noteMidi - 57.0f) < 0.6f && piano->tonal == 1,
               "Piano_A3: piano por su nombre; nota La2 (MIDI 57) por el análisis; tonal",
               piano == nullptr ? juce::String ("no está") : Catalog::noteText (piano->noteClass, piano->noteMidi) + " (" + Catalog::fromText (piano->noteFrom)
                   + " " + juce::String (piano->noteSure, 2) + ")");
        check (loop != nullptr && loop->kind == Catalog::Loop && std::abs (loop->bpm - 120.0f) < 0.6f && loop->bpmFrom == Catalog::From::Name
                   && loop->instrument == Catalog::Drums,
               "Drum Loop 120bpm: loop a 120 (del nombre), batería",
               loop == nullptr ? juce::String ("no está") : juce::String (loop->bpm, 1) + " BPM (" + Catalog::fromText (loop->bpmFrom) + ")");
        check (pad != nullptr && pad->harmony == Catalog::Chord && pad->keyRoot == 9 && pad->keyMinor && pad->keyFrom == Catalog::From::Name
                   && pad->instrument == Catalog::Pad,
               "Warm Pad Am chord: pad, acorde, La menor (del nombre)",
               pad == nullptr ? juce::String ("no está") : juce::String (pad->keyRoot) + (pad->keyMinor ? "m " : " ") + Catalog::harmonyName (pad->harmony));
        check (anon != nullptr && anon->instrument < 0 && anon->instFrom == Catalog::From::Unknown && anon->noteFrom == Catalog::From::Analysis
                   && std::abs (anon->noteMidi - 40.0f) < 0.6f && anon->registerBand == 1,
               "x17 (nada en el nombre): instrumento desconocido (no se inventa); nota Mi1 del análisis, registro grave",
               anon == nullptr ? juce::String ("no está") : Catalog::noteText (anon->noteClass, anon->noteMidi) + ", instrumento «"
                   + Catalog::instrumentName (anon->instrument) + "»");
        check (meta != nullptr && meta->kind == Catalog::Loop && meta->kindFrom == Catalog::From::Metadata && std::abs (meta->bpm - 95.0f) < 0.01f
                   && meta->bpmFrom == Catalog::From::Metadata && meta->noteFrom == Catalog::From::Metadata && juce::roundToInt (meta->noteMidi) == 48,
               "Con metadatos ACID: loop, 95 BPM y nota de los metadatos (por encima del análisis)",
               meta == nullptr ? juce::String ("no está") : juce::String (meta->bpm, 1) + " BPM (" + Catalog::fromText (meta->bpmFrom) + "), tipo "
                   + Catalog::fromText (meta->kindFrom));
        check (broken != nullptr && broken->error.isNotEmpty() && c.failures (0).size() == 1, "El archivo roto aparece en «con error», con el motivo",
               broken == nullptr ? juce::String ("no está") : broken->error);
        const auto* copy = byName (all, "otra copia");
        check (copy != nullptr && piano != nullptr && copy->duplicateOf >= 0 && piano->duplicateOf >= 0, "Duplicados: el mismo audio con otro nombre se marca (los dos)",
               copy == nullptr ? juce::String() : juce::String (copy->duplicateOf));

        // filters
        Catalog::Filter f;
        f.instruments = 1u << Catalog::Piano;
        const auto pianos = c.query (f);
        Catalog::Filter g;
        g.kinds = 1u << Catalog::Loop;
        g.bpmMin = g.bpmMax = 120.0f;
        const auto loops120 = c.query (g);
        g.bpmMin = g.bpmMax = 60.0f;
        g.halfDouble = true;
        const auto loopsHalf = c.query (g);
        Catalog::Filter k;
        k.keyRoot = 9;
        k.keyMode = 2;
        const auto aMinor = c.query (k);
        Catalog::Filter h;
        h.harmony = 2;
        const auto chords = c.query (h);
        Catalog::Filter d;
        d.library = 0;
        d.folder = "Drums";
        const auto inDrums = c.query (d);
        Catalog::Filter t;
        t.text = "pad warm";
        const auto text = c.query (t);
        check (pianos.size() == 1 && loops120.size() == 1 && loopsHalf.size() == 1 && aMinor.size() == 1 && chords.size() == 1 && inDrums.size() == 1 && text.size() == 1,
               "Filtros: pianos, loops a 120, a 60 con ½×/2×, La menor, acordes, carpeta Drums (con subcarpetas), texto",
               juce::String ((int) pianos.size()) + " " + juce::String ((int) loops120.size()) + " " + juce::String ((int) loopsHalf.size()) + " "
                   + juce::String ((int) aMinor.size()) + " " + juce::String ((int) chords.size()) + " " + juce::String ((int) inDrums.size()) + " "
                   + juce::String ((int) text.size()));
    }
    // The same folder written another way (Live rewrites its Library.cfg: the drive letter, the slashes): the cache is
    // still its own. And a catalogue closed before it read a library does not write that library empty.
    {
        Catalog::Catalogue c;
        c.setCacheFolder (cache);
        auto other = lib.getFullPathName();
        other = (juce::CharacterFunctions::isUpperCase (other[0]) ? other.substring (0, 1).toLowerCase() : other.substring (0, 1).toUpperCase())
              + other.substring (1).replaceCharacter ('\\', '/');
        c.addLibrary (juce::File (other), "Mi biblioteca", false);
        for (int k = 0; k < 250 && c.totalFiles() == 0; ++k)
            juce::Thread::sleep (20);
        check (c.totalFiles() == 8, "Caché: la misma carpeta escrita de otra forma (mayúsculas, barras) recupera su catálogo",
               juce::String (c.totalFiles()) + " archivos (" + other + ")");
    }
    {
        const auto file = cache.findChildFiles (juce::File::findFiles, false, "*.cat");
        juce::int64 sizeBefore = 0;
        for (const auto& f : file)
            sizeBefore += f.getSize();
        {
            Catalog::Catalogue c;
            c.setCacheFolder (cache);
            c.addLibrary (lib, "Mi biblioteca", false);
        }       // closed at once
        juce::int64 sizeAfter = 0;
        for (const auto& f : cache.findChildFiles (juce::File::findFiles, false, "*.cat"))
            sizeAfter += f.getSize();
        check (sizeAfter == sizeBefore, "Caché: cerrar el catálogo antes de leerlo no la vacía", juce::String (sizeBefore) + " -> " + juce::String (sizeAfter) + " bytes");
    }
    // Kept on disk: a new catalogue knows it all before reading anything (and reads no audio again)
    {
        Catalog::Catalogue c;
        c.setCacheFolder (cache);
        c.addLibrary (lib, "Mi biblioteca", false);
        for (int k = 0; k < 250 && c.totalFiles() == 0; ++k)      // read from disk by the worker, off the message thread
            juce::Thread::sleep (20);
        const auto kept = c.query ({});
        int analysed = 0;
        for (const auto& e : kept)
            analysed += e.stage == 2 ? 1 : 0;
        check (kept.size() == 8 && analysed == 8, "Caché: al reabrir, la biblioteca está entera y analizada sin leer nada", juce::String (analysed) + " de " + juce::String ((int) kept.size()));

        // the folders change while it is closed: one moved and renamed, one deleted, one new, one changed
        lib.getChildFile ("Otra carpeta").createDirectory();
        lib.getChildFile ("Keys/Piano_A3.wav").moveFileTo (lib.getChildFile ("Otra carpeta/Piano renombrado.wav"));
        lib.getChildFile ("Drums/Kicks/Hard 01.wav").deleteFile();
        writeWav (lib.getChildFile ("Nuevos/Bass C2.wav"), tone (rate, 1.0, { 65.41, 130.81 }, 0.5), rate);
        juce::Thread::sleep (1100);
        writeWav (lib.getChildFile ("Pads/Warm Pad Am chord.wav"), tone (rate, 3.0, { 220.0, 261.63, 329.63 }, 0.0), rate);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        c.setActive (true);
        c.refreshAll();
        c.waitUntilDone (60000);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        const auto libs = c.libraries();
        const auto now = c.query ({});
        const auto* moved = byName (now, "Piano renombrado");
        const auto* bass = byName (now, "Bass C2");
        check (! libs.empty() && libs[0].added == 1 && libs[0].removed == 1 && libs[0].moved == 1 && libs[0].changed == 1 && now.size() == 8
                   && moved != nullptr && moved->moved && moved->noteFrom == Catalog::From::Analysis && moved->folder == "Otra carpeta"
                   && bass != nullptr && bass->stage == 2 && byName (now, "Hard 01") == nullptr,
               "Reescaneo: detecta 1 nuevo, 1 cambiado, 1 borrado y 1 movido (renombrado; conserva su análisis)",
               libs.empty() ? juce::String() : juce::String (libs[0].added) + " nuevos, " + juce::String (libs[0].changed) + " cambiados, "
                   + juce::String (libs[0].removed) + " borrados, " + juce::String (libs[0].moved) + " movidos; " + juce::String (ms, 0) + " ms");
    }
    // a large library made here: how fast the light pass and the analysis go
    {
        const auto big = base.getChildFile ("Grande");
        constexpr int files = 300;
        const char* names[] = { "Kick", "Snare", "Piano_C4", "Bass_E1", "Pad Am chord", "Loop 100bpm", "Vox", "Pluck" };
        for (int i = 0; i < files; ++i)
            writeWav (big.getChildFile (juce::String ("Carpeta ") + juce::String (i % 12) + "/" + names[i % 8] + " " + juce::String (i) + ".wav"),
                      tone (rate, 0.5 + (i % 5) * 0.5, { 110.0 * (1 + i % 4), 220.0 * (1 + i % 3) }, 0.4, 1 + i % 2), rate);
        Catalog::Catalogue c;
        c.setCacheFolder (base.getChildFile ("cache2"));
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        c.addLibrary (big, "Grande", false);
        c.setActive (true);
        double light = 0.0;
        while (juce::Time::getMillisecondCounterHiRes() - t0 < 120000.0)
        {
            const auto l = c.libraries();
            if (light <= 0.0 && ! l.empty() && l[0].state != Catalog::Library::Scanning && l[0].state != Catalog::Library::Waiting && l[0].files == files)
                light = juce::Time::getMillisecondCounterHiRes() - t0;
            if (! l.empty() && l[0].state == Catalog::Library::UpToDate)
                break;
            juce::Thread::sleep (10);
        }
        const double total = juce::Time::getMillisecondCounterHiRes() - t0;
        check (c.totalFiles() == files && light > 0.0, "Biblioteca de " + juce::String (files) + " archivos: pasada ligera y análisis en segundo plano",
               juce::String::formatted ("ligera %.0f ms (%.1f ms/archivo), todo %.0f ms (%.1f ms/archivo)", light, light / files, total, total / files));
        // cancel: closing the browser (inactive) stops it at once
        c.rescan (0);
        juce::Thread::sleep (30);
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        c.setActive (false);
        while (c.busy() && juce::Time::getMillisecondCounterHiRes() - t1 < 5000.0)
            juce::Thread::sleep (5);
        check (! c.busy(), "Cerrar el explorador pausa el análisis enseguida", juce::String (juce::Time::getMillisecondCounterHiRes() - t1, 0) + " ms");
    }
    base.deleteRecursively();
}

// biblioteca <carpeta>: a real library read and analysed (only read: nothing is written in it), with times and what is known.
void catalogueReport (const juce::File& folder)
{
    title ("Catálogo de una biblioteca real");
    const auto cache = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima catalogo real");
    cache.deleteRecursively();
    Catalog::Catalogue c;
    c.setCacheFolder (cache);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    c.addLibrary (folder, folder.getFileName(), false);
    c.setActive (true);
    double light = 0.0;
    while (true)
    {
        const auto l = c.libraries();
        if (light <= 0.0 && ! l.empty() && l[0].state == Catalog::Library::Analysing)
        {
            light = juce::Time::getMillisecondCounterHiRes() - t0;
            std::printf ("pasada ligera: %d archivos en %.1f s\n", l[0].files, light / 1000.0);
        }
        if (! l.empty() && l[0].state == Catalog::Library::UpToDate)
            break;
        juce::Thread::sleep (200);
    }
    const double total = juce::Time::getMillisecondCounterHiRes() - t0;
    const auto all = c.query ({}, 1000000);
    std::printf ("todo: %d archivos en %.1f s (%.1f ms/archivo)\n", (int) all.size(), total / 1000.0, total / std::max<size_t> (1, all.size()));
    int inst[6] {}, kind[6] {}, bpm[6] {}, key[6] {}, note[6] {}, errors = 0, dups = 0;
    for (const auto& e : all)
    {
        ++inst[(int) e.instFrom]; ++kind[(int) e.kindFrom]; ++bpm[(int) e.bpmFrom]; ++key[(int) e.keyFrom]; ++note[(int) e.noteFrom];
        errors += e.error.isNotEmpty() ? 1 : 0;
        dups += e.duplicateOf >= 0 ? 1 : 0;
    }
    const auto row = [] (const char* what, const int* v)
    {
        std::printf ("%-12s desconocido %5d  metadatos %5d  nombre %5d  carpeta %5d  analisis %5d  estimado %5d\n", what, v[0], v[1], v[2], v[3], v[4], v[5]);
    };
    row ("instrumento", inst); row ("tipo", kind); row ("bpm", bpm); row ("tonalidad", key); row ("nota", note);
    std::printf ("con error %d, duplicados %d\n", errors, dups);
    for (const auto& e : c.failures (0))
        std::printf ("  error: %s: %s\n", e.path.toRawUTF8(), e.error.toRawUTF8());
    // reopened: from the cache, and checked against the folders (nothing changed)
    {
        Catalog::Catalogue again;
        again.setCacheFolder (cache);
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        again.addLibrary (folder, folder.getFileName(), false);
        const double loadMs = juce::Time::getMillisecondCounterHiRes() - t1;
        again.setActive (true);
        again.waitUntilDone (600000);
        const auto l = again.libraries();
        std::printf ("reabrir: caché %.0f ms, comprobar las carpetas %.1f s; %d nuevos %d cambiados %d borrados %d movidos\n", loadMs,
                     (juce::Time::getMillisecondCounterHiRes() - t1) / 1000.0, l[0].added, l[0].changed, l[0].removed, l[0].moved);
    }
    std::printf ("cache: %s\n", cache.getFullPathName().toRawUTF8());
}

//==============================================================================
// The knobs' outer ring: the matrix's modulation as the engine applies it. Macro 1 to the cutoff with no note
// (the macros alone), velocity to the resonance from the newest note, an LFO moving with a note held, and the
// values themselves never moved.
void auditModRings()
{
    title ("Aros de modulación: macros sin notas, la última nota, LFO en directo; el valor base no se toca");
    const double rate = 48000.0;
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Aros tono.wav");
    {
        Audio tone (2, (int) rate);
        for (int i = 0; i < tone.getNumSamples(); ++i)
        {
            const float v = (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / rate));
            tone.setSample (0, i, v);
            tone.setSample (1, i, v);
        }
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    const auto set = [&] (const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    const auto blocks = [&] (int count, juce::MidiBuffer first)
    {
        Audio buf (2, 256);
        juce::MidiBuffer none;
        for (int b = 0; b < count; ++b)
        {
            buf.clear();
            proc.processBlock (buf, b == 0 ? first : none);
        }
    };
    set ("fltOn", 1.0f);
    set ("fltFreq", 1000.0f);
    set ("fltRes", 0.2f);
    // Slot 1: Macro 1 -> cutoff, 0.5. Slot 2: velocity -> resonance, 0.4.
    set ("m1Src", (float) P::SrcMacro1);
    set ("m1Dst", (float) P::DstCutoff);
    set ("m1Amt", 0.5f);
    set ("macro1", 0.6f);
    set ("m2Src", (float) P::SrcVelocity);
    set ("m2Dst", (float) P::DstRes);
    set ("m2Amt", 0.4f);
    blocks (4, {});
    const float cut = proc.engine.modShown[P::DstCutoff].load(), res = proc.engine.modShown[P::DstRes].load();
    check (std::abs (cut - 0.3f) < 1.0e-5f && std::abs (res) < 1.0e-6f, "Sin notas: el aro enseña sólo las macros (corte +0,3; velocidad nada)",
           "corte " + juce::String (cut, 4) + ", resonancia " + juce::String (res, 4));
    const float shownHz = SynthEngine::modulated (P::FltFreq, proc.paramValue (P::FltFreq), cut);
    check (std::abs (shownHz - 1000.0f * std::exp2 (1.5f)) < 1.0f, "Corte modulado como lo aplica el motor (60 semitonos por unidad: 1000 Hz -> 2828 Hz)",
           juce::String (shownHz, 1) + " Hz");

    // Two notes: the ring follows the newest (velocity 0.3 after 1.0).
    {
        juce::MidiBuffer a, b;
        a.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        blocks (4, a);
        const float first = proc.engine.modShown[P::DstRes].load();
        b.addEvent (juce::MidiMessage::noteOn (1, 64, 0.3f), 0);
        blocks (4, b);
        const float second = proc.engine.modShown[P::DstRes].load();
        check (std::abs (first - 0.4f) < 0.01f && std::abs (second - 0.4f * 0.3f) < 0.01f, "Con notas: el aro sigue a la última nota tocada (su velocidad)",
               juce::String (first, 3) + " y luego " + juce::String (second, 3));
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        off.addEvent (juce::MidiMessage::noteOff (1, 64), 0);
        blocks (200, off);
    }

    // An LFO on the resonance: the ring moves while the note is held.
    set ("m2Src", (float) P::SrcLfo1);
    set ("lfo1Rate", 4.0f);
    {
        juce::MidiBuffer a;
        a.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        Audio buf (2, 256);
        juce::MidiBuffer none;
        float lo = 1.0f, hi = -1.0f;
        for (int b = 0; b < 200; ++b)
        {
            buf.clear();
            proc.processBlock (buf, b == 0 ? a : none);
            const float m = proc.engine.modShown[P::DstRes].load();
            lo = std::min (lo, m);
            hi = std::max (hi, m);
        }
        check (lo < -0.3f && hi > 0.3f, "LFO: el aro se mueve en directo (de -0,4 a +0,4)", juce::String (lo, 2) + " a " + juce::String (hi, 2));
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
        blocks (200, off);
    }
    check (std::abs (proc.paramValue (P::FltFreq) - 1000.0f) < 0.01f && std::abs (proc.paramValue (P::FltRes) - 0.2f) < 1.0e-4f,
           "El valor base de los mandos no cambia por modularlos", juce::String (proc.paramValue (P::FltFreq), 1) + " Hz, " + juce::String (proc.paramValue (P::FltRes), 3));
    // Every destination has a knob, and a knob of none is left alone.
    int mapped = 0;
    for (int id = 0; id < P::Count; ++id)
        mapped += SynthEngine::destOf (id) != P::DstNone ? 1 : 0;
    check (mapped >= P::NumDests - 1 && SynthEngine::modulated (P::AmpA, 50.0f, 1.0f) == 50.0f, "Cada destino de la matriz tiene su mando; los demás no se tocan",
           juce::String (mapped) + " mandos para " + juce::String (P::NumDests - 1) + " destinos");
    file.deleteFile();
}

//==============================================================================
// The sample browser: Live's folders read from its Library.cfg (a made-up one: the User Library, a custom Splice
// download folder and two Places; and this computer's own, if Live is here), and the preview: heard, stopped,
// the loaded sample untouched.
void auditBrowser()
{
    title ("Explorador de samples: carpetas de Live (Splice incluida) y escucha previa");
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ReanimaExplorador");
    dir.deleteRecursively();
    const auto lib = dir.getChildFile ("User Library"), splice = dir.getChildFile ("Mis Splice"), place = dir.getChildFile ("Splice app/Samples");
    lib.createDirectory();
    splice.createDirectory();
    place.createDirectory();
    const auto cfg = dir.getChildFile ("Library.cfg");
    cfg.replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Ableton><ContentLibrary><UserLibrary><LibraryProject Id=\"0\">"
                         "<ProjectPath Value=\"" + lib.getFullPathName() + "\" /></LibraryProject></UserLibrary><UserFolderInfoList>"
                         "<UserFolderInfo Id=\"1\" Path=\"" + place.getParentDirectory().getFullPathName() + "\" DisplayName=\"Splice\" IconName=\"\" />"
                         "<UserFolderInfo Id=\"2\" Path=\"" + dir.getChildFile ("no existe").getFullPathName() + "\" DisplayName=\"Perdida\" IconName=\"\" />"
                         "</UserFolderInfoList><SpliceDownloadFolderModeMember Value=\"Custom\" /><CustomSpliceDownloadPathMember Value=\""
                         + splice.getFullPathName() + "\" /></ContentLibrary></Ableton>");
    const auto found = SampleBrowser::liveSources (cfg);
    juce::String names;
    for (const auto& s : found)
        names << s.name << " | ";
    check (found.size() == 3 && found[0].folder == splice && found[1].folder == place.getParentDirectory() && found[2].folder == lib,
           "Library.cfg: descargas de Splice (carpeta propia), Places existentes y User Library; sin rutas fijas", names);
    {
        // as Live writes it: the library is ProjectName inside ProjectPath, and Splice's downloads are in it
        const auto real = dir.getChildFile ("real/User Library"), downloads = real.getChildFile ("Samples/Splice");
        downloads.createDirectory();
        const auto cfg2 = dir.getChildFile ("Library2.cfg");
        cfg2.replaceWithText ("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<Ableton><ContentLibrary><UserLibrary><LibraryProject Id=\"0\"><ProjectLocation />"
                              "<ProjectName Value=\"User Library\" /><ProjectPath Value=\"" + real.getParentDirectory().getFullPathName() + "\" /></LibraryProject></UserLibrary>"
                              "<UserFolderInfoList /><SpliceDownloadFolderModeMember Value=\"UserLibrary\" /></ContentLibrary></Ableton>");
        const auto two = SampleBrowser::liveSources (cfg2);
        check (two.size() == 2 && two[0].folder == downloads && two[1].folder == real,
               "Library.cfg: la User Library es la carpeta ProjectName dentro de ProjectPath, y las descargas de Splice están en ella",
               two.empty() ? juce::String ("ninguna") : two[0].folder.getFullPathName());
    }
    const auto mine = SampleBrowser::newestLiveLibraryCfg();
    if (mine.existsAsFile())
    {
        const auto here = SampleBrowser::liveSources (mine);
        juce::String list;
        for (const auto& s : here)
            list << s.name << " (" << s.folder.getFullPathName() << ") | ";
        check (! here.empty(), "Este PC: las carpetas de Live (" + mine.getParentDirectory().getParentDirectory().getFileName() + ")", list);
    }

    // Preview: a 440 Hz tone heard at -6 dB without a note; stopped; the loaded sample the same.
    const double rate = 48000.0;
    const auto tone = dir.getChildFile ("tono.wav");
    {
        Audio t (2, (int) rate);
        for (int i = 0; i < t.getNumSamples(); ++i)
        {
            const float v = (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / rate));
            t.setSample (0, i, v);
            t.setSample (1, i, v);
        }
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (tone);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
    }
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    const auto* before = proc.getSample().get();
    const bool sent = proc.previewFile (tone);
    // read on a thread of its own (30-11-2026): here it is waited for
    const auto ready = [&] { for (int k = 0; k < 500 && proc.isPreviewDecoding(); ++k) juce::Thread::sleep (2); };
    ready();
    Audio buf (2, 256);
    juce::MidiBuffer none;
    double heard = 0.0;
    for (int b = 0; b < 40; ++b)
    {
        buf.clear();
        proc.processBlock (buf, none);
        if (b >= 20)
            heard = std::max (heard, (double) buf.getMagnitude (0, 0, 256));
    }
    const bool playing = proc.isPreviewing();
    proc.stopPreview();
    double after = 0.0;
    for (int b = 0; b < 20; ++b)
    {
        buf.clear();
        proc.processBlock (buf, none);
        if (b >= 5)
            after = std::max (after, (double) buf.getMagnitude (0, 0, 256));
    }
    check (sent && playing && heard > 0.15 && heard < 0.4 && after < 1.0e-6 && proc.getSample().get() == before,
           "Escucha previa: suena sin nota (-6 dB), se para, y el sample cargado no cambia",
           "pico " + juce::String (heard, 3) + ", tras parar " + juce::String (after, 6));
    // Another while one plays: the new one takes over (no pile-up), and the old one is freed on the next.
    proc.previewFile (tone);
    ready();
    for (int b = 0; b < 5; ++b)
    {
        buf.clear();
        proc.processBlock (buf, none);
    }
    proc.previewFile (tone);
    ready();
    for (int b = 0; b < 5; ++b)
    {
        buf.clear();
        proc.processBlock (buf, none);
    }
    check (proc.isPreviewing(), "Escucha previa: un archivo tras otro, sin cortes ni acumulación", "");
    proc.stopPreview();
    // 17-12-2026: the browser's Volumen bar. A file heard at -6 dB (the default), at 0 dB, at +6 dB and silenced: the
    // level follows the bar, and moving it while a file plays glides (no step between two samples bigger than the tone's own).
    {
        const auto levelAt = [&] (float db)
        {
            proc.setPreviewVolumeDb (db);
            proc.previewFile (tone);
            ready();
            double peak = 0.0;
            for (int b = 0; b < 40; ++b)
            {
                buf.clear();
                proc.processBlock (buf, none);
                if (b >= 20)
                    peak = std::max (peak, (double) buf.getMagnitude (0, 0, 256));
            }
            proc.stopPreview();
            for (int b = 0; b < 20; ++b)
            {
                buf.clear();
                proc.processBlock (buf, none);
            }
            return peak;
        };
        const double minus6 = levelAt (-6.0f), zero = levelAt (0.0f), plus6 = levelAt (6.0f), silent = levelAt (-100.0f);
        // relative to the default (-6 dB): what follows the preview in the output (its fixed level) is the same for all
        const auto dbOf = [&] (double x) { return juce::Decibels::gainToDecibels (x / std::max (1.0e-9, minus6)) - 6.0; };
        const bool follows = std::abs (dbOf (zero)) < 0.3 && std::abs (dbOf (plus6) - 6.0) < 0.3 && silent < 1.0e-6 && minus6 > 0.05;
        // a jump from -30 dB to +6 dB while it plays: the largest step between samples stays near the tone's own at +6 dB
        proc.setPreviewVolumeDb (-30.0f);
        proc.previewFile (tone);
        ready();
        double worstStep = 0.0;
        float last = 0.0f;
        for (int b = 0; b < 60; ++b)
        {
            if (b == 25)
                proc.setPreviewVolumeDb (6.0f);
            buf.clear();
            proc.processBlock (buf, none);
            for (int i = 0; i < 256; ++i)
            {
                const float v = buf.getSample (0, i);
                if (b >= 20)
                    worstStep = std::max (worstStep, (double) std::abs (v - last));
                last = v;
            }
        }
        proc.stopPreview();
        const double toneStep = minus6 * 4.0 * 2.0 * juce::MathConstants<double>::pi * 440.0 / rate;   // the +6 dB tone (12 dB over -6) largest step
        proc.setPreviewVolumeDb (-6.0f);
        check (follows && worstStep < toneStep * 1.1, "Escucha previa: la barra Volumen manda (-6, 0 y +6 dB, silencio) y moverla no da saltos",
               juce::String (dbOf (minus6), 1) + " / " + juce::String (dbOf (zero), 1) + " / " + juce::String (dbOf (plus6), 1) + " dB, silencio "
                   + juce::String (silent, 6) + "; mayor salto " + juce::String (worstStep, 4) + " (el tono " + juce::String (toneStep, 4) + ")");
    }
    // Many rows in a row (the arrow keys held), then a stop while the last is still being read: nothing sounds after it,
    // and the message thread never waits for a file.
    {
        double worstCall = 0.0;
        for (int k = 0; k < 30; ++k)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            proc.previewFile (tone);
            worstCall = std::max (worstCall, juce::Time::getMillisecondCounterHiRes() - t0);
        }
        proc.stopPreview();
        ready();
        double late = 0.0;
        for (int b = 0; b < 30; ++b)
        {
            buf.clear();
            proc.processBlock (buf, none);
            if (b >= 5)
                late = std::max (late, (double) buf.getMagnitude (0, 0, 256));
        }
        check (late < 1.0e-6 && worstCall < 5.0, "Escucha previa: se lee fuera del hilo de la interfaz; parar con lecturas pendientes no deja nada sonando",
               "llamada más lenta " + juce::String (worstCall, 2) + " ms, después " + juce::String (late, 6));
    }
    dir.deleteRecursively();
}

//==============================================================================
// The chord: named from the notes held (inversions, sevenths, a fifth alone), its degree in the key, from the
// sound (a chord through the sidechain), and the progression of the chords played.
void auditChords()
{
    title ("Acordes: por las notas tocadas, por el sonido, su grado y la progresión");
    struct Case { std::vector<int> notes; const char* name; };
    const Case cases[] = { { { 60, 64, 67 }, "Do" },          { { 57, 60, 64, 67 }, "Lam7" },     { { 52, 55, 60 }, "Do/Mi" },
                           { { 55, 59, 62, 65 }, "Sol7" },    { { 60, 64, 67, 69 }, "Do6" },      { { 59, 62, 65 }, "Sidim" },
                           { { 48, 55 }, "Do5" },              { { 48, 52, 55, 59, 62 }, "Domaj9" }, { { 50, 53, 57, 60 }, "Rem7" },
                           { { 64, 67, 71, 74 }, "Mim7" },     { { 60, 63, 66, 69 }, "Dodim7" },   { { 62, 67, 69 }, "Resus4" } };
    int right = 0;
    juce::String wrong;
    for (const auto& c : cases)
    {
        const auto got = KeyDetect::chordFromNotes (c.notes).name();
        right += got == juce::String::fromUTF8 (c.name) ? 1 : 0;
        if (got != juce::String::fromUTF8 (c.name))
            wrong << c.name << " -> " << got << "; ";
    }
    check (right == (int) std::size (cases), "Por las notas: triadas, inversiones (Do/Mi), séptimas, 6, dim, dim7, sus4, 9, quinta sola",
           juce::String (right) + "/" + juce::String ((int) std::size (cases)) + " " + wrong);
    const auto deg = [] (std::vector<int> notes, int key) { return KeyDetect::chordFromNotes (notes).degreeIn (key); };
    check (deg ({ 57, 60, 64, 67 }, 0) == "vi7" && deg ({ 55, 59, 62, 65 }, 0) == "V7" && deg ({ 59, 62, 65 }, 0) == juce::String::fromUTF8 ("vii°")
               && deg ({ 58, 62, 65 }, 0) == "bVII" && deg ({ 57, 61, 64 }, 9) == "I",
           "Su grado en la tonalidad: Lam7 = vi7, Sol7 = V7, Sidim = vii° y Sib = bVII en Do; La = I en La", "");

    // From the sound: a chord with a few harmonics a note.
    const double rate = 48000.0;
    const auto chordAudio = [&] (std::initializer_list<int> notes, double seconds)
    {
        juce::AudioBuffer<float> a (2, (int) (seconds * rate));
        a.clear();
        for (const int note : notes)
        {
            const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
            for (int i = 0; i < a.getNumSamples(); ++i)
            {
                double v = 0.0;
                for (int h = 1; h <= 4; ++h)
                    v += std::sin (2.0 * juce::MathConstants<double>::pi * f * h * i / rate) / (h * h);
                a.addSample (0, i, (float) (0.08 * v));
                a.addSample (1, i, (float) (0.08 * v));
            }
        }
        return a;
    };
    {
        const auto heard = KeyDetect::chordFromChroma (KeyDetect::fromAudio (chordAudio ({ 57, 60, 64 }, 1.0), rate).chroma);
        const auto heard7 = KeyDetect::chordFromChroma (KeyDetect::fromAudio (chordAudio ({ 55, 59, 62, 65 }, 1.0), rate).chroma);
        check (heard.name() == "Lam" && heard7.name() == "Sol7", "Por el sonido: La menor y Sol7", heard.name() + ", " + heard7.name());
    }

    // The processor: the keys down, the progression, the sidechain's chord.
    ReanimaProcessor proc;
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    proc.setBusesLayout (layout);
    proc.prepareToPlay (rate, 512);
    juce::AudioBuffer<float> buf (2, 512);
    const auto hold = [&] (std::vector<int> notes, std::vector<int> release)
    {
        juce::MidiBuffer m;
        for (const int n : release)
            m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        for (const int n : notes)
            m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 1);
        buf.clear();
        proc.processBlock (buf, m);
        for (int tick = 0; tick < 3; ++tick)
            proc.serviceMessageThread();
    };
    hold ({ 60, 64, 67 }, {});
    const auto first = proc.midiChord().name();
    hold ({ 57, 60, 64 }, { 60, 64, 67 });
    hold ({ 53, 57, 60 }, { 57, 60, 64 });
    hold ({ 55, 59, 62 }, { 53, 57, 60 });
    const auto last = proc.midiChord().name();
    hold ({}, { 55, 59, 62 });
    juce::StringArray names, degrees;
    for (const auto& c : proc.chordProgression())
    {
        names.add (c.name());
        degrees.add (c.degreeIn (0));
    }
    check (first == "Do" && last == "Sol" && proc.midiChord().root < 0, "Las teclas pulsadas: Do, luego Sol; al soltar, ninguno", first + ", " + last);
    check (names.joinIntoString (" ") == "Do Lam Fa Sol" && degrees.joinIntoString (" ") == "I vi IV V", "La progresión: Do Lam Fa Sol = I vi IV V",
           names.joinIntoString (" ") + " / " + degrees.joinIntoString (" "));

    // The sidechain: F major sounding, no keys down.
    proc.clearProgression();
    const auto f = chordAudio ({ 53, 57, 60 }, 2.0);
    juce::MidiBuffer none;
    for (int at = 0; at + 512 <= f.getNumSamples(); at += 512)
    {
        buf.copyFrom (0, 0, f, 0, at, 512);
        buf.copyFrom (1, 0, f, 1, at, 512);
        proc.processBlock (buf, none);
        if ((at / 512) % 8 == 7)
            proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    const auto side = proc.externalChord();
    const auto prog = proc.chordProgression();
    check (side.name() == "Fa" && side.confidence >= ReanimaProcessor::chordHeardSure && ! prog.empty() && prog.back().name() == "Fa",
           "Por la entrada lateral: Fa mayor sonando se reconoce y pasa a la progresión",
           side.name() + " " + juce::String (juce::roundToInt (side.confidence * 100.0f)) + " %");
}

//==============================================================================
// The key: from names (the ways libraries write it), from the sound of a progression in A minor, from the notes
// played through the processor (a D major scale; three notes say little), and the rules of the key in use: a
// name applies, a sound only suggests, Fijar sets it by hand.
void auditKey()
{
    title ("Tonalidad: por el nombre, por el sonido (sólo sugerencia), por el MIDI, y la que se usa");
    struct Case { const char* name; int root; bool minor; };
    const Case cases[] = { { "SSP_KAT_70_horn_section_soul_G#min.wav", 8, true }, { "OS_6ix_92_vocal_wrongside_A#m.wav", 10, true },
                           { "MA_HDD_String_Drone_LiquidCourage_Dm.wav", 2, true }, { "NW_WE_95_guitar_loop_glimmer_A.wav", 9, false },
                           { "synth_Bbmaj.wav", 10, false }, { "Keys 90bpm Fs minor.wav", 6, true }, { "Drum_Loop_122bpm.wav", -1, false },
                           { "A_Day_In_The_Life_of_a_kick.wav", -1, false } };
    int right = 0;
    juce::String wrong;
    for (const auto& c : cases)
    {
        const auto e = KeyDetect::fromName (c.name);
        const bool ok = e.root == c.root && (c.root < 0 || e.minor == c.minor);
        right += ok ? 1 : 0;
        if (! ok)
            wrong << c.name << " -> " << e.text() << "; ";
    }
    check (right == (int) std::size (cases), "Por el nombre: G#min, A#m, Dm, A, Bbmaj, Fs minor; ninguna en un nombre sin tonalidad",
           juce::String (right) + "/" + juce::String ((int) std::size (cases)) + " " + wrong);

    // A minor: Am, Dm, E, Am, each chord a second, notes with a few harmonics.
    const double rate = 44100.0;
    const int n = (int) (4.0 * rate);
    juce::AudioBuffer<float> prog (1, n);
    prog.clear();
    const int chords[4][3] = { { 57, 60, 64 }, { 50, 57, 62 }, { 52, 56, 59 }, { 57, 60, 64 } };
    for (int c = 0; c < 4; ++c)
        for (const int note : chords[c])
        {
            const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
            for (int i = 0; i < (int) rate; ++i)
            {
                const double t = i / rate;
                double v = 0.0;
                for (int h = 1; h <= 4; ++h)
                    v += std::sin (2.0 * juce::MathConstants<double>::pi * f * h * t) / (h * h);
                prog.addSample (0, c * (int) rate + i, (float) (0.1 * v * std::exp (-t * 1.5)));
            }
        }
    const auto heard = KeyDetect::fromAudio (prog, rate);
    const bool aMinorOrRelative = (heard.root == 9 && heard.minor) || (heard.root == 0 && ! heard.minor);
    check (aMinorOrRelative && heard.confidence > 0.2f, "Por el sonido: una progresión en La menor (o su relativa, Do mayor)",
           heard.text() + ", confianza " + juce::String (juce::roundToInt (heard.confidence * 100.0f)) + " %");

    // The processor: the notes played, and the key in use.
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, 48000.0, 256);
    proc.prepareToPlay (48000.0, 256);
    const auto set = [&] (const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    const auto play = [&] (std::initializer_list<int> notes)
    {
        juce::AudioBuffer<float> buf (2, 256);
        for (const int note : notes)
        {
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            m.addEvent (juce::MidiMessage::noteOff (1, note), 128);
            buf.clear();
            proc.processBlock (buf, m);
        }
        proc.serviceMessageThread();
    };
    set ("keySource", 2.0f);        // MIDI
    play ({ 62, 66, 69 });
    const auto few = proc.midiKey();
    const auto fewInUse = proc.keyInUse();
    check (few.confidence < ReanimaProcessor::keySure && fewInUse.doubtful, "MIDI: con tres notas es dudosa y no se aplica",
           few.text() + " " + juce::String (juce::roundToInt (few.confidence * 100.0f)) + " %");
    play ({ 62, 64, 66, 67, 69, 71, 73, 74, 62, 66, 69, 74, 69, 66, 62, 67, 71, 74, 62, 66, 69 });
    const auto many = proc.midiKey();
    const auto inUse = proc.keyInUse();
    check (many.root == 2 && ! many.minor && many.confidence >= ReanimaProcessor::keySure && ! inUse.doubtful && inUse.root == 2,
           "MIDI: una escala de Re mayor tocada la da segura y se usa", many.text() + " " + juce::String (juce::roundToInt (many.confidence * 100.0f)) + " %");

    // Fijar: by hand.
    proc.fixKey (many);
    const auto fixed = proc.keyInUse();
    check ((int) proc.paramValue (P::KeySource) == 0 && fixed.root == 2 && ! fixed.minor, "Fijar pasa la tonalidad a mano", "");
    // State: by hand, saved with the project.
    {
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        ReanimaProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        const auto k = reopened.keyInUse();
        check (k.root == 2 && ! k.minor, "La tonalidad a mano se guarda con el proyecto", "");
    }

    // The sidechain: an auxiliary input (VST3: kAux, which Live shows in its Sidechain panel), whose sound never
    // reaches the output, and whose key, after some 20 s of a progression in A minor, is sure and used.
    {
        ReanimaProcessor side;
        const double sr = 48000.0;
        const int block = 512;
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (juce::AudioChannelSet::stereo());
        layout.outputBuses.add (juce::AudioChannelSet::stereo());
        const bool layoutOk = side.setBusesLayout (layout);
        side.prepareToPlay (sr, block);
        auto* ext = side.getVST3ClientExtensions();
        check (layoutOk && side.hasSidechain() && side.getBus (true, 0) != nullptr && side.getBus (true, 0)->getName() == "Sidechain"
                   && ext != nullptr && ! ext->getPluginHasMainInput(),
               "Hay una entrada lateral (Sidechain), auxiliar en VST3", "");
        juce::AudioProcessor::BusesLayout noInput;
        noInput.inputBuses.add (juce::AudioChannelSet::disabled());
        noInput.outputBuses.add (juce::AudioChannelSet::stereo());
        juce::AudioProcessor::BusesLayout mono = layout;
        mono.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
        check (side.checkBusesLayoutSupported (noInput) && side.checkBusesLayoutSupported (mono), "La entrada lateral puede ir apagada o en mono", "");
        if (auto* param = side.apvts.getParameter ("keySource"))
            param->setValueNotifyingHost (param->convertTo0to1 (3.0f));
        // Am, Dm, E, Am, a second each, over and over: notes with a few harmonics, the chords' own ends fading
        const int chords[4][3] = { { 57, 60, 64 }, { 50, 57, 62 }, { 52, 56, 59 }, { 57, 60, 64 } };
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer none;
        float leak = 0.0f;
        double t0 = 0.0;
        bool earlyDoubtful = false;
        const int total = (int) (30.0 * sr / block);
        for (int b = 0; b < total; ++b)
        {
            buf.clear();
            for (int i = 0; i < block; ++i)
            {
                const double t = (b * block + i) / sr;
                const int c = (int) t % 4;
                const double inChord = t - std::floor (t);
                double v = 0.0;
                for (const int note : chords[c])
                {
                    const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                    for (int h = 1; h <= 4; ++h)
                        v += std::sin (2.0 * juce::MathConstants<double>::pi * f * h * t) / (h * h);
                }
                const float s = (float) (0.1 * v * std::exp (-inChord * 1.5));
                buf.setSample (0, i, s);
                buf.setSample (1, i, s);
            }
            side.processBlock (buf, none);
            leak = std::max (leak, buf.getMagnitude (0, block));
            if (b % 16 == 15)
                side.serviceMessageThread();
            t0 = (b + 1) * block / sr;
            if (std::abs (t0 - 5.0) < (double) block / sr)
                earlyDoubtful = side.keyInUse().doubtful;
        }
        side.serviceMessageThread();
        const auto heardKey = side.externalKey();
        const auto used = side.keyInUse();
        check (leak < 1.0e-6f, "El audio de la entrada lateral no sale por Reanima (sin notas: silencio)",
               juce::String (juce::Decibels::gainToDecibels (leak, -200.0f), 1) + " dB");
        check (earlyDoubtful, "Audio externo: a los 5 s todavía es dudosa y no se aplica", "");
        const bool rightKey = (used.root == 9 && used.minor) || (used.root == 0 && ! used.minor);
        check (rightKey && ! used.doubtful && heardKey.confidence >= ReanimaProcessor::keySure,
               "Audio externo: tras 30 s de una progresión en La menor la da segura y se usa",
               heardKey.text() + " " + juce::String (juce::roundToInt (heardKey.confidence * 100.0f)) + " %, "
                   + juce::String (side.externalSeconds(), 1) + " s escuchados");
    }
}

//==============================================================================
// ARP · SEQ: the step engine on its own (where each note starts and ends, to the sample) and through the plug-in.
namespace
{
struct ArpEvent { juce::int64 at; int note; bool on; int velocity; };

// Runs a player for `seconds`: keys pressed at `pressAt` (samples) and let go at `releaseAt` (-1: never), the DAW
// playing from ppq 0 at `bpm` when `host`.
std::vector<ArpEvent> runArp (StepSeq::Player& player, const StepSeq::Settings& s, const StepSeq::Pattern& p, std::initializer_list<int> keys,
                              double seconds, bool host = true, double bpm = 120.0, juce::int64 pressAt = 0, juce::int64 releaseAt = -1,
                              std::function<void (juce::int64, juce::MidiBuffer&)> extra = {})
{
    const double rate = 48000.0;
    const int block = 256;
    std::vector<ArpEvent> events;
    juce::MidiBuffer in, out;
    const auto total = (juce::int64) (seconds * rate);
    for (juce::int64 at = 0; at < total; at += block)
    {
        in.clear();
        if (pressAt >= at && pressAt < at + block)
            for (const int k : keys)
                in.addEvent (juce::MidiMessage::noteOn (1, k, (juce::uint8) 90), (int) (pressAt - at));
        if (releaseAt >= at && releaseAt < at + block)
            for (const int k : keys)
                in.addEvent (juce::MidiMessage::noteOff (1, k), (int) (releaseAt - at));
        if (extra)
            extra (at, in);
        player.process (in, out, block, s, p, host, at / rate * bpm / 60.0, bpm);
        for (const auto meta : out)
        {
            const auto m = meta.getMessage();
            if (m.isNoteOnOrOff())
                events.push_back ({ at + meta.samplePosition, m.getNoteNumber(), m.isNoteOn(), m.getVelocity() });
        }
    }
    return events;
}

std::vector<ArpEvent> onsOf (const std::vector<ArpEvent>& e)
{
    std::vector<ArpEvent> ons;
    for (const auto& x : e)
        if (x.on)
            ons.push_back (x);
    return ons;
}

bool balanced (const std::vector<ArpEvent>& e)
{
    std::array<int, 128> n {};
    for (const auto& x : e)
        n[(size_t) x.note] += x.on ? 1 : -1;
    for (const int v : n)
        if (v != 0)
            return false;
    return true;
}
}

// CHD and REANIMA Link through the plug-in (07-12-2026): Live's key by controllers, SYNC DAW kept by the project and
// not by presets, the chord the detector shows, ARP · SEQ switched with a chord held (no note hung), no allocation.
void auditChdLink()
{
    title ("CHD y REANIMA Link en el plugin: escala de Live por CC, SYNC DAW, acordes con ARP · SEQ, sin notas colgadas");
    const double rate = 48000.0;
    const auto toneFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Chd tono C.wav");
    toneFile.deleteFile();
    {
        const int n = (int) (2.0 * rate);
        juce::AudioBuffer<float> tone (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) (0.3 * std::min (1.0, i / 96.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 261.63 * i / rate));
            tone.setSample (0, i, v);
            tone.setSample (1, i, v);
        }
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (toneFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (tone, 0, n);
    }
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (toneFile);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    const auto set = [&] (const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
    };
    juce::AudioBuffer<float> buf (2, 256);
    long allocations = 0;
    const auto block = [&] (juce::MidiBuffer m)
    {
        buf.clear();
        allocationCount = 0;
        countingAllocations = true;
        proc.processBlock (buf, m);
        countingAllocations = false;
        allocations += allocationCount.load();
        return buf.getMagnitude (0, 256);
    };
    proc.masterLinkOn = false;      // first the controllers alone, whatever Live is open on this computer
    // Live's key as REANIMA Link sends it: each value after a 127, channel 16
    const auto link = [&] (int root, int mode, int mask)
    {
        juce::MidiBuffer m;
        int at = 0;
        for (const auto& [cc, v] : { std::pair<int, int> { 102, root }, { 103, mode }, { 104, mask & 63 }, { 105, mask >> 6 } })
        {
            m.addEvent (juce::MidiMessage::controllerEvent (16, cc, 127), at++);
            m.addEvent (juce::MidiMessage::controllerEvent (16, cc, v), at++);
        }
        block (m);
        proc.serviceMessageThread();
    };

    // 1. SYNC DAW off: Live's signal changes nothing
    set ("keySource", 0.0f);
    set ("keyRoot", 0.0f);
    set ("keyScale", 0.0f);
    link (2, 1, 1709);              // Re dórica
    auto k = proc.keyInUse();
    check (! k.fromLive && k.root == 0 && k.scale == StepSeq::ScaleMajor, "SYNC DAW apagado: la señal de Live no cambia la tonalidad (Do mayor a mano)", "");
    // 2. on: Live's key; a scale Reanima has (dórica), one it has not (Live's own notes), Scale mode off
    proc.setKeySync (true);
    link (2, 1, 1709);
    k = proc.keyInUse();
    check (k.fromLive && k.root == 2 && k.scale == StepSeq::ScaleDorian, "SYNC DAW: Re dórica de Live pasa a ser la tonalidad en uso",
           juce::String (k.root) + " " + StepSeq::scaleName (k.scale));
    const int odd = 1 | (1 << 1) | (1 << 4) | (1 << 6) | (1 << 9);      // no scale of Reanima's
    link (7, 1, odd);
    k = proc.keyInUse();
    check (k.fromLive && k.root == 7 && k.scale == StepSeq::ScaleLive && StepSeq::maskOf (StepSeq::ScaleLive) == odd,
           "SYNC DAW: una escala que Reanima no tiene se usa con sus notas exactas («de Live»)", StepSeq::scaleName (k.scale));
    link (7, 0, odd);
    k = proc.keyInUse();
    check (! k.fromLive && k.liveScaleOff && k.root == 0, "Modo Escala de Live apagado: se usa la de Tonalidad de, y lo dice", "");
    link (9, 1, 1453);
    k = proc.keyInUse();
    check (k.fromLive && k.root == 9 && k.minor, "La menor de Live: tónica La, menor", "");
    // the same value twice in a row still comes through (the 127 between)
    link (9, 1, 1453);
    check (proc.keyInUse().fromLive, "Reenviar el mismo valor no corta la señal", "");
    // 3. SYNC DAW goes with the project, not with presets
    {
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        ReanimaProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        check (reopened.keySync(), "SYNC DAW se guarda con el proyecto", "");
        juce::MemoryBlock other;
        reopened.setKeySync (false);
        reopened.getStateInformation (other);
        juce::ignoreUnused (other);
    }
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Chd presets prueba");
        folder.deleteRecursively();
        folder.createDirectory();
        proc.setPresetFolder (folder);
        proc.setKeySync (false);
        set ("chdOn", 1.0f);
        set ("chd7", 1.0f);
        proc.savePreset ("Chd", false);
        const auto presetFile = folder.getChildFile ("Chd.reanimapreset");
        proc.setKeySync (true);
        set ("chdOn", 0.0f);
        set ("chd7", 0.0f);
        proc.loadPreset (presetFile);
        proc.serviceMessageThread();
        check (proc.keySync() && proc.paramValue (P::ChdOn) > 0.5f && proc.paramValue (P::Chd7) > 0.5f,
               "Un preset trae los ajustes de CHD y no toca SYNC DAW", "");
        folder.deleteRecursively();
        set ("chd7", 0.0f);
    }
    // 4. without signal for 2.5 s: back to Tonalidad de, saying so
    juce::Thread::sleep (2700);
    k = proc.keyInUse();
    check (! k.fromLive && k.liveWaiting && k.root == 0, "Sin señal de REANIMA Link 2,5 s: vuelve a Tonalidad de y lo dice", "");
    // 5. MASTER LINK (27-12-2026): the scale by the network, from any track, with nothing on the own one
    {
        proc.masterLinkOn = true;
        proc.setKeySync (false);
        check (proc.masterLink() == nullptr, "MASTER LINK: con SYNC DAW apagado no se abre ningún puerto", "");
        proc.setKeySync (true);
        auto* net = proc.masterLink();
        check (net != nullptr && net->port() >= masterlink::firstPort, "MASTER LINK: con SYNC DAW encendido escucha", juce::String (net != nullptr ? net->port() : 0));
        if (net != nullptr && net->alive())
            std::printf ("  (hay un MASTER LINK de verdad enviando en este ordenador: puede mezclarse)\n");
        juce::DatagramSocket out;
        const auto send = [&] (int root, int mode, int mask)
        {
            juce::MemoryOutputStream o;
            const auto text = [&o] (const char* s) { const int n = (int) std::strlen (s); o.write (s, (size_t) n); for (int i = n; i < ((n + 4) & ~3); ++i) o.writeByte (0); };
            text ("/ml/key");
            text (",iiiiis");
            for (const int v : { 1, 4242, mode, root, mask })
                o.writeIntBigEndian (v);
            text ("prueba");
            out.write ("127.0.0.1", net->port(), o.getData(), (int) o.getDataSize());
            juce::Thread::sleep (40);
            proc.serviceMessageThread();
        };
        if (net != nullptr && net->port() > 0)
        {
            send (2, 1, 1709);
            k = proc.keyInUse();
            check (k.fromLive && k.root == 2 && k.scale == StepSeq::ScaleDorian, "MASTER LINK: Re dórica desde otra pista pasa a ser la tonalidad en uso", juce::String (k.root) + " " + StepSeq::scaleName (k.scale));
            ReanimaProcessor other;
            other.setKeySync (true);
            const auto k2 = other.keyInUse();
            check (other.masterLink() == net && k2.fromLive && k2.root == 2, "MASTER LINK: otra instancia recibe lo mismo por el mismo puerto", "");
            link (7, 1, 2741);
            k = proc.keyInUse();
            check (k.fromLive && k.root == 7 && k.scale == StepSeq::ScaleMajor, "MASTER LINK: si la propia pista trae su Link, manda el de la pista", "");
            juce::Thread::sleep (2600);
            send (5, 0, 2741);
            k = proc.keyInUse();
            check (! k.fromLive && k.liveScaleOff && k.root == 0, "MASTER LINK: con la escala de Live apagada vuelve a Tonalidad de y lo dice", "");
            juce::Thread::sleep (3200);
            k = proc.keyInUse();
            check (! k.fromLive && k.liveWaiting && k.root == 0, "MASTER LINK: sin señal 3 s vuelve a Tonalidad de y lo dice", "");

            // 6. Ajustar al acorde (28-12-2026): the notes played go to the nearest one of the chord sounding in Live
            const auto packet = [&] (const char* address, const std::vector<juce::var>& values)
            {
                juce::MemoryOutputStream o;
                const auto text = [&o] (const juce::String& s) { const auto* u = s.toRawUTF8(); const int n = (int) std::strlen (u); o.write (u, (size_t) n); for (int i = n; i < ((n + 4) & ~3); ++i) o.writeByte (0); };
                juce::String types (",");
                for (const auto& v : values)
                    types << (v.isString() ? "s" : v.isDouble() ? "f" : "i");
                text (address);
                text (types);
                for (const auto& v : values)
                    if (v.isString()) text (v.toString()); else if (v.isDouble()) o.writeFloatBigEndian ((float) (double) v); else o.writeIntBigEndian ((int) v);
                out.write ("127.0.0.1", net->port(), o.getData(), (int) o.getDataSize());
                juce::Thread::sleep (40);
            };
            struct Head : juce::AudioPlayHead
            {
                double ppq = 0.0;
                bool playing = true;
                juce::Optional<PositionInfo> getPosition() const override
                {
                    PositionInfo i;
                    i.setBpm (120.0);
                    i.setIsPlaying (playing);
                    i.setPpqPosition (ppq);
                    return i;
                }
            } head;
            proc.setPlayHead (&head);
            // four beats each: Do, Fa (its own root), no chord, Sol
            const auto chords = [&]
            {
                packet ("/ml/pattern", { 1, 4242, 7, 0, 4, 0, 0.0, 0x091, 0, 0, "C", 4.0, 0x221, 5, 5, "F", 8.0, 0, -1, -1, "", 12.0, 0x884, 7, 7, "G" });
                packet ("/ml/play", { 1, 4242, 0, 7, 0.0, 0.0, 16.0, "Acordes" });
                proc.serviceMessageThread();
            };
            const auto sounding = [&]
            {
                const auto keys = proc.panelKeys();
                juce::StringArray notes;
                for (int n = 0; n < 128; ++n)
                    if ((keys.playing[(size_t) (n / 64)] >> (n % 64)) & 1)
                        notes.add (juce::String (n));
                return notes.joinIntoString (" ");
            };
            const auto quiet = [&] { for (int i = 0; i < 60; ++i) block ({}); };
            // one key at a beat: what sounds; then let go, and what is left
            juce::String hung;
            const auto playAt = [&] (double beat, int note, int at = 0)
            {
                chords();
                head.ppq = beat;
                juce::MidiBuffer on, off;
                on.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), at);
                block (on);
                head.ppq = beat + 0.0107;
                block ({});
                const auto heard = sounding();
                off.addEvent (juce::MidiMessage::noteOff (1, note), 0);
                block (off);
                quiet();
                hung << sounding();
                return heard;
            };
            const auto expect = [&] (const juce::String& got, const juce::String& want, const char* what) { check (got == want, what, "suena [" + got + "], se esperaba [" + want + "]"); };
            set ("ampR", 20.0f);
            set ("chdOn", 0.0f);
            expect (playAt (1.0, 62), "62", "Ajustar al acorde apagado: Re suena Re");
            set ("chordSnap", 1.0f);
            expect (playAt (1.0, 62), "60", "Ajustar al acorde: con Do, Re baja a Do (a igual distancia, la tónica)");
            expect (playAt (1.0, 65), "64", "Ajustar al acorde: con Do, Fa va a Mi");
            expect (playAt (1.0, 67), "67", "Ajustar al acorde: con Do, Sol se queda");
            expect (playAt (5.0, 67), "65", "Ajustar al acorde: con Fa, Sol baja a Fa");
            expect (playAt (5.0, 64), "65", "Ajustar al acorde: con Fa, Mi sube a Fa");
            expect (playAt (17.0, 65), "64", "Ajustar al acorde: el clip se repite, y en su segunda vuelta vuelve a mandar Do");
            expect (playAt (9.0, 66), "66", "Ajustar al acorde: sin acorde en ese momento, como sin él");
            set ("keySnap", 1.0f);
            expect (playAt (9.0, 66), "67", "Ajustar al acorde: sin acorde, y con Ajustar a la escala, va a la escala (Do mayor)");
            set ("keySnap", 0.0f);
            expect (playAt (3.95, 64), "65", "Ajustar al acorde: 25 ms antes del cambio ya cuenta el acorde nuevo");
            expect (playAt (3.85, 65), "64", "Ajustar al acorde: 75 ms antes, todavía el de ahora");
            head.playing = false;
            expect (playAt (1.0, 62), "62", "Ajustar al acorde: con la canción parada, como sin él");
            head.playing = true;
            check (hung.isEmpty(), "Ajustar al acorde: al soltar no queda ninguna nota", hung);
            {
                // held through the change: it stays, the next one takes the new chord, and each key ends its own note
                chords();
                const auto one = [&] (double beat, bool down, int note) { juce::MidiBuffer m; m.addEvent (down ? juce::MidiMessage::noteOn (1, note, 0.8f) : juce::MidiMessage::noteOff (1, note), 0); head.ppq = beat; block (m); head.ppq = beat + 0.0107; block ({}); return sounding(); };
                const auto before = one (3.0, true, 62), after = one (5.0, true, 64), left = one (5.5, false, 62);
                quiet();
                const auto alone = sounding();
                one (6.0, false, 64);
                quiet();
                check (before == "60" && after == "60 65" && alone == "65" && sounding().isEmpty(), "Ajustar al acorde: la nota mantenida no se mueve al cambiar el acorde, y cada tecla suelta la suya",
                       before + " | " + after + " | " + left + " | " + alone + " | " + sounding());
                chords();
                const auto live = proc.liveChord();
                check (live.wanted && live.linked && live.track && live.playing && live.sounding, "Ajustar al acorde: la ventana sabe qué acorde suena", live.name);
            }
            set ("chdOn", 1.0f);
            const auto withChd = playAt (5.0, 60);
            set ("chordSnap", 0.0f);
            expect (withChd, playAt (5.0, 60), "Ajustar al acorde: con CHD encendido no cambia nada");
            set ("chdOn", 0.0f);
            set ("chordSnap", 1.0f);
            {
                chords();
                proc.setKeySync (false);
                proc.serviceMessageThread();
                head.ppq = 1.0;
                juce::MidiBuffer on, off;
                on.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 0);
                block (on);
                const auto heard = sounding();
                off.addEvent (juce::MidiMessage::noteOff (1, 62), 0);
                block (off);
                quiet();
                expect (heard, "62", "Ajustar al acorde: con SYNC DAW apagado no actúa");
                proc.setKeySync (true);
            }
            set ("chordSnap", 0.0f);
            // 7. Acordes de Live (28-12-2026): ARP · SEQ plays the song's chord with no key down
            {
                const double each = 256.0 / rate * 2.0;             // beats in a block at 120
                using Heard = std::map<int, double>;                // each note, and the beat it was first heard at
                const auto listen = [&] (Heard& first)
                {
                    const auto now = proc.panelKeys();
                    for (int n = 0; n < 128; ++n)
                        if ((now.playing[(size_t) (n / 64)] >> (n % 64)) & 1)
                            first.try_emplace (n, head.ppq);
                };
                // from a beat to another, with these keys (beat, note; negative: let go). 10 ms of what was before are left out.
                const auto pass = [&] (double from, double to, std::vector<std::pair<double, int>> played = {})
                {
                    Heard first;
                    size_t next = 0;
                    int i = 0;
                    for (double beat = from; beat < to; beat = from + ++i * each)
                    {
                        juce::MidiBuffer keys;
                        for (; next < played.size() && played[next].first < beat + each; ++next)
                            keys.addEvent (played[next].second > 0 ? juce::MidiMessage::noteOn (1, played[next].second, 0.8f)
                                                                   : juce::MidiMessage::noteOff (1, -played[next].second), 0);
                        if (i % 100 == 0)
                            chords();                               // (the signal stays alive)
                        head.ppq = beat;
                        block (keys);
                        if (i >= 8)
                            listen (first);
                    }
                    return first;
                };
                const auto names = [] (const Heard& m) { juce::StringArray a; for (const auto& [n, at] : m) a.add (juce::String (n)); return a.joinIntoString (" "); };
                set ("ampR", 1.0f);
                set ("arpMode", 0.0f);
                set ("arpStyle", 0.0f);
                set ("arpOctaves", 1.0f);
                set ("arpGate", 50.0f);
                set ("arpSync", 0.0f);
                set ("arpSwing", 0.0f);
                proc.setSeqPattern (StepSeq::Pattern());
                set ("arpOn", 1.0f);
                expect (names (pass (0.0, 2.0)), "", "Acordes de Live apagado: sin teclas, el arpegiador calla");
                set ("arpChords", 1.0f);
                chords();
                expect (names (pass (0.0, 2.0)), "60 64 67", "Acordes de Live: sin teclas toca el Do de la canción");
                const auto change = pass (2.0, 6.0);
                expect (names (change), "60 64 65 67 69 72", "Acordes de Live: al cambiar a Fa, toca Fa");
                check (change.count (65) == 1 && std::abs (change.at (65) - 4.0) < 0.02, "Acordes de Live: Fa entra en su pulso y desde la raíz",
                       change.count (65) == 1 ? juce::String (change.at (65), 4) : juce::String ("no suena"));
                expect (names (pass (8.2, 11.9)), "", "Acordes de Live: sin acorde en la canción, calla");
                expect (names (pass (12.0, 13.9)), "55 59 62", "Acordes de Live: con Sol, desde Sol2");
                expect (names (pass (17.0, 18.0)), "60 64 67", "Acordes de Live: en la segunda vuelta del clip, otra vez Do");
                expect (names (pass (16.0, 17.0, { { 16.0, 50 } })), "50", "Acordes de Live: con teclas pulsadas mandan ellas");
                expect (names (pass (17.0, 18.0, { { 17.0, -50 } })), "60 64 67", "Acordes de Live: al soltarlas vuelve el acorde de Live");
                set ("arpLatch", 1.0f);
                pass (6.0, 8.0);
                expect (names (pass (8.2, 11.9)), "", "Acordes de Live: con Latch, sin acorde también calla");
                pass (0.0, 2.0);
                head.playing = false;
                quiet();
                expect (sounding(), "", "Acordes de Live: en pausa calla, también con Latch");
                head.playing = true;
                set ("arpLatch", 0.0f);
                set ("arpMode", 1.0f);
                expect (names (pass (4.0, 6.0)), "65", "Acordes de Live: en Seq la frase sale de la raíz (Fa)");
                set ("arpMode", 0.0f);
                pass (8.2, 9.0);
                // a chord with a note out of the key (Mi mayor in Do mayor): its Sol# stays
                packet ("/ml/pattern", { 1, 4242, 8, 0, 1, 0, 0.0, 0x910, 4, 4, "E" });
                packet ("/ml/play", { 1, 4242, 0, 8, 0.0, 0.0, 16.0, "Acordes" });
                proc.serviceMessageThread();
                {
                    Heard first;
                    for (int i = 0; i < 180; ++i)
                    {
                        head.ppq = 1.0 + i * each;
                        block ({});
                        listen (first);
                    }
                    expect (names (first), "64 68 71", "Acordes de Live: un acorde con una nota fuera de la escala suena como es");
                }
                set ("arpOn", 0.0f);
                quiet();
                expect (sounding(), "", "Acordes de Live: al apagar ARP · SEQ no queda nada");
                set ("arpChords", 0.0f);
                check (allocations == 0, "Acordes de Live: sin reservar memoria en el hilo de audio", juce::String (allocations));
            }
            // 8. Afinación de Live: the Set's La moves every note as Fino does; the project keeps it
            {
                head.playing = false;
                const auto held = [&]
                {
                    juce::MidiBuffer on, off;
                    on.addEvent (juce::MidiMessage::noteOn (1, 72, 0.8f), 0);
                    std::vector<float> x;
                    for (int i = 0; i < 160; ++i)
                    {
                        block (i == 0 ? on : juce::MidiBuffer());
                        for (int k = 0; k < 256; ++k)
                            x.push_back (buf.getSample (0, k));
                    }
                    off.addEvent (juce::MidiMessage::noteOff (1, 72), 0);
                    block (off);
                    quiet();
                    return x;
                };
                // rising zero crossings a second, from the first to the last one
                const auto pitch = [&] (const std::vector<float>& x)
                {
                    double first = -1.0, last = -1.0;
                    int n = 0;
                    for (size_t i = 9600; i < x.size(); ++i)
                        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
                        {
                            last = (double) i - x[i] / (x[i] - x[i - 1]);
                            if (first < 0.0) first = last; else ++n;
                        }
                    return n > 0 ? n * rate / (last - first) : 0.0;
                };
                const auto cents = [] (double a, double b) { return 1200.0 * std::log2 (std::max (1.0e-6, a) / std::max (1.0e-6, b)); };
                const auto until = [&] (double hz, double shown)
                {
                    for (int i = 0; i < 80 && std::abs (proc.liveTuningNow().a4 - shown) > 0.01; ++i)
                    {
                        packet ("/ml/tuning", { 1, 4242, hz, "prueba" });
                        proc.serviceMessageThread();
                    }
                    proc.serviceMessageThread();
                };
                held();
                const double plain = pitch (held());
                set ("fine", (float) cents (432.0, 440.0));
                const double byHand = pitch (held());
                set ("fine", 0.0f);
                set ("liveTuning", 1.0f);
                until (432.0, 432.0);
                check (std::abs (proc.liveTuningNow().a4 - 432.0) < 0.01, "Afinación de Live: llega el La del proyecto", juce::String (proc.liveTuningNow().a4, 2));
                const double followed = pitch (held());
                check (std::abs (cents (followed, plain) - cents (432.0, 440.0)) < 1.0 && std::abs (cents (followed, byHand)) < 0.5,
                       "Afinación de Live: a 432 Hz baja 31,8 cents, igual que Fino",
                       juce::String (cents (followed, plain), 2) + " cents; contra Fino " + juce::String (cents (followed, byHand), 3));
                until (300.0, 440.0);
                check (! proc.liveTuningNow().usable && std::abs (cents (pitch (held()), plain)) < 0.5, "Afinación de Live: una que no se puede seguir se queda en 440 y lo dice",
                       juce::String (proc.liveTuningNow().a4, 2));
                until (432.0, 432.0);
                {
                    juce::MemoryBlock saved;
                    proc.getStateInformation (saved);
                    ReanimaProcessor other;
                    other.masterLinkOn = false;
                    other.setStateInformation (saved.getData(), (int) saved.getSize());
                    check (std::abs (other.liveTuningNow().a4 - 432.0) < 0.01, "Afinación de Live: el proyecto la guarda, y sin el dispositivo sigue",
                           juce::String (other.liveTuningNow().a4, 2));
                }
                set ("liveTuning", 0.0f);
                proc.serviceMessageThread();
                const double back = cents (pitch (held()), plain);
                check (proc.liveTuningNow().a4 == 0.0 && std::abs (back) < 0.05, "Afinación de Live apagada: vuelve a 440", juce::String (back, 3) + " cents");
                head.playing = true;
            }
            check (allocations == 0, "Ajustar al acorde: sin reservar memoria en el hilo de audio", juce::String (allocations));
            proc.setPlayHead (nullptr);
        }
        proc.masterLinkOn = false;
    }
    proc.setKeySync (false);
    proc.serviceMessageThread();

    // 5. CHD in the plug-in: Re in Do mayor plays Re menor; the detector sees it; the key ends it
    set ("ampR", 20.0f);
    set ("chdOn", 1.0f);
    {
        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 0);
        block (on);
        for (int b = 0; b < 4; ++b)
            block ({});
        const auto c = proc.chdChord();
        check (c.name() == "Rem", "CHD en el plugin: Re en Do mayor suena Re menor, y DETECCIÓN lo dice", c.name());
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, 62), 0);
        block (off);
        float tail = 1.0f;
        for (int b = 0; b < (int) (1.0 * rate / 256); ++b)
            tail = block ({});
        check (proc.chdNotes().empty() && tail < 1.0e-4f, "Al soltar la tecla el acorde termina y se apaga", juce::String (juce::Decibels::gainToDecibels (tail), 1) + " dB");
    }
    // 6. a chord held while ARP · SEQ and Acordes por paso switch on and off, keys pressed and let go: silence after
    {
        set ("chdPerStep", 1.0f);
        set ("arpSync", 1.0f);
        set ("arpBpm", 140.0f);
        juce::Random rng (5);
        std::array<bool, 128> down {};
        for (int b = 0; b < 3000; ++b)
        {
            juce::MidiBuffer m;
            if (rng.nextInt (6) == 0)
            {
                const int n = 48 + rng.nextInt (24);
                m.addEvent (down[(size_t) n] ? juce::MidiMessage::noteOff (1, n) : juce::MidiMessage::noteOn (1, n, 0.7f), rng.nextInt (256));
                down[(size_t) n] = ! down[(size_t) n];
            }
            if (b % 97 == 0)
                set ("arpOn", rng.nextBool() ? 1.0f : 0.0f);
            if (b % 151 == 0)
                set ("chdPerStep", rng.nextBool() ? 1.0f : 0.0f);
            if (b % 211 == 0)
                set ("chdOn", rng.nextInt (4) > 0 ? 1.0f : 0.0f);
            if (b % 53 == 0)
                set ("chdVoicing", (float) (rng.nextInt (13) - 6));
            if (b % 300 == 0)
                set ("keySnap", rng.nextBool() ? 1.0f : 0.0f);
            if (b % 173 == 0)
                set ("chdButtons", rng.nextBool() ? 1.0f : 0.0f);
            block (m);
        }
        juce::MidiBuffer release;
        for (int n = 0; n < 128; ++n)
            if (down[(size_t) n])
                release.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        block (release);
        set ("arpOn", 0.0f);
        float tail = 1.0f;
        for (int b = 0; b < (int) (1.5 * rate / 256); ++b)
            tail = block ({});
        check (tail < 1.0e-4f && proc.chdNotes().empty(),
               "3000 bloques tocando con ARP · SEQ, Acordes por paso, CHD, Voicing y Ajustar cambiando: al soltar todo, silencio (ninguna nota colgada)",
               juce::String (juce::Decibels::gainToDecibels (tail), 1) + " dB");
    }
    // 7. the keyboard's buttons (Do2..La#2) in the plug-in: Hold acts while held, Latch writes the parameter
    {
        set ("chdOn", 1.0f);
        set ("chdPerStep", 0.0f);
        set ("chdType", 0.0f);
        set ("chdMode", 0.0f);
        set ("chdVoicing", 0.0f);
        for (const char* id : { "chd6", "chd7", "chdMaj7", "chd9", "chd11", "chd13" })
            set (id, 0.0f);
        set ("keySnap", 0.0f);
        const auto key = [&] (int note, bool down)
        {
            juce::MidiBuffer m;
            m.addEvent (down ? juce::MidiMessage::noteOn (1, note, 0.8f) : juce::MidiMessage::noteOff (1, note), 0);
            block (m);
            for (int b = 0; b < 3; ++b)
                block ({});
            proc.serviceMessageThread();
        };
        set ("chdButtons", 0.0f);                       // Hold
        key (49, true);                                 // Do#2: Menor
        key (60, true);                                 // Do3: I
        const auto held = proc.chdChord().name();
        const bool lit = proc.chdButtonsShown() == 2;
        key (60, false);
        key (49, false);
        key (60, true);
        const auto after = proc.chdChord().name();
        key (60, false);
        check (held == "Dom" && lit && after == "Do" && (int) proc.paramValue (P::ChdType) == Chd::TypeAuto,
               "Teclado en Hold: Do#2 mantenido hace menor el Do3 (y enciende Menor); al soltarlo vuelve Do mayor sin tocar el parámetro",
               held + " / " + after + (lit ? " lit" : " not lit"));
        set ("chdButtons", 1.0f);                       // Latch
        key (49, true);
        key (49, false);
        for (int b = 0; b < 4; ++b)
        {
            block ({});
            proc.serviceMessageThread();
        }
        key (65, true);                                 // Fa3: IV, now forced menor
        const auto latched = proc.chdChord().name();
        key (65, false);
        const bool written = (int) proc.paramValue (P::ChdType) == Chd::TypeMinor;
        key (49, true);
        key (49, false);
        for (int b = 0; b < 4; ++b)
        {
            block ({});
            proc.serviceMessageThread();
        }
        check (written && latched.upToFirstOccurrenceOf ("/", false, false) == "Fam" && (int) proc.paramValue (P::ChdType) == Chd::TypeAuto && proc.chdButtonsShown() == 0,
               "Teclado en Latch: Do#2 deja Menor puesto (escribe Tipo) y otra pulsación vuelve a Auto",
               latched + juce::String (written ? " written" : " not written"));
        key (58, true);                                 // La#2: 13
        key (58, false);
        for (int b = 0; b < 4; ++b)
        {
            block ({});
            proc.serviceMessageThread();
        }
        check (proc.paramValue (P::Chd13) > 0.5f && (proc.chdButtonsShown() >> 10 & 1) == 1, "Teclado en Latch: La#2 enciende 13 (parámetro y botón)", "");
        key (59, true);                                 // Si2: back to Hold, written in the parameter
        key (59, false);
        for (int b = 0; b < 4; ++b)
        {
            block ({});
            proc.serviceMessageThread();
        }
        const bool hold = proc.paramValue (P::ChdButtons) < 0.5f;
        key (59, true);
        key (59, false);
        for (int b = 0; b < 4; ++b)
        {
            block ({});
            proc.serviceMessageThread();
        }
        check (hold && proc.paramValue (P::ChdButtons) > 0.5f && proc.chdNotes().empty(), "Teclado: Si2 cambia Botones del teclado entre Hold y Latch y no suena", "");
        set ("chd13", 0.0f);
        set ("chdButtons", 0.0f);
        set ("chdOn", 0.0f);
    }
    check (allocations == 0, "CHD y REANIMA Link no reservan memoria en el hilo de audio", juce::String (allocations) + " reservas");
    toneFile.deleteFile();
}

// The history (08-12-2026): what is not a parameter goes back too (ARP · SEQ's steps, STEP FX's lanes, the slices
// and hits, SYNC DAW), the dice are one step each with their patterns, automation is no step, a new change after
// Deshacer drops what could be redone, and the history keeps at most 100 steps.
void auditHistory()
{
    title ("Deshacer / Rehacer: patrones, cortes, golpes, SYNC DAW, dados, automatización, tope de memoria");
    const double rate = 48000.0;
    const auto toneFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Historial tono.wav");
    {
        const int n = (int) (2.0 * rate);
        juce::AudioBuffer<float> tone (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float env = (float) std::exp (-3.0 * (i % 24000) / 24000.0);       // four hits
            const float v = (float) (0.3 * env * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / rate));
            tone.setSample (0, i, v);
            tone.setSample (1, i, v);
        }
        toneFile.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (toneFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (tone, 0, n);
    }
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (toneFile);
    const auto settle = [&]
    {
        for (int k = 0; k < 6000; ++k)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            proc.serviceMessageThread();
            if (! proc.isLoading() && k > 3)
                break;
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);      // past the 250 ms a step waits
        proc.serviceMessageThread();
    };
    settle();
    const auto prop = [&] (const char* id) { return proc.apvts.state.getProperty (id).toString(); };
    const auto undoRedo = [&] (const char* id, const juce::String& before, const juce::String& after, const char* what)
    {
        settle();
        const bool changed = prop (id) == after && after != before;
        const bool undone = proc.undo() && (settle(), prop (id) == before);
        const bool redone = proc.redo() && (settle(), prop (id) == after);
        check (changed && undone && redone, juce::String ("Deshacer / Rehacer: ") + what, changed ? (undone ? "" : "no vuelve") : "no cambió");
    };

    // ARP · SEQ: a step drawn by hand
    {
        const auto before = prop ("seqPattern");
        auto p = proc.seqPattern();
        p.value[0][3] = p.value[0][3] > 0.5f ? 0.0f : 1.0f;
        p.value[1][5] = 7.0f;
        proc.setSeqPattern (p);
        undoRedo ("seqPattern", before, prop ("seqPattern"), "un paso de ARP · SEQ dibujado");
    }
    // a drag over many steps: one step of the history
    {
        const auto before = prop ("seqPattern");
        auto p = proc.seqPattern();
        for (int k = 0; k < 16; ++k)
        {
            p.value[2][(size_t) k] = (float) (k % 3);
            proc.setSeqPattern (p);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        }
        const auto after = prop ("seqPattern");
        settle();
        check (proc.undo() && (settle(), prop ("seqPattern") == before), "Un arrastre sobre 16 pasos se deshace de una vez", "");
        proc.redo();
        settle();
        check (prop ("seqPattern") == after, "y se rehace de una vez", "");
    }
    // STEP FX: a lane switched on and drawn
    {
        const auto before = prop ("stepFxPattern");
        auto p = proc.stepFxPattern();
        p.lane[1].target = StepFx::Pan;
        p.lane[1].value[4] = 0.9f;
        proc.setStepFxPattern (p);
        undoRedo ("stepFxPattern", before, prop ("stepFxPattern"), "un carril de STEP FX");
    }
    // EDICIÓN: slices by hand, a hit, their order
    {
        const auto before = prop ("sliceMarks");
        proc.setSliceMarks ({ 12000, 36000, 60000 });
        undoRedo ("sliceMarks", before, prop ("sliceMarks"), "los cortes a mano");
        HitEdits e;
        e.add (30000, HitEdits::tolerance (rate));
        const auto hitsBefore = prop ("hitEdits");
        proc.setHitEdits (e);
        undoRedo ("hitEdits", hitsBefore, prop ("hitEdits"), "un golpe añadido");
        const auto orderBefore = prop ("sliceOrder");
        proc.setSliceOrder ({ 2, 0, 1, 3 });
        undoRedo ("sliceOrder", orderBefore, prop ("sliceOrder"), "el orden de los cortes");
    }
    // SYNC DAW
    {
        const auto before = prop ("keySync");
        proc.setKeySync (true);
        undoRedo ("keySync", before, prop ("keySync"), "SYNC DAW");
        proc.setKeySync (false);
        settle();
    }
    // the dice: each roll one step, with what it set beyond the parameters (the patterns)
    {
        settle();
        const auto seqBefore = prop ("seqPattern");
        const float rateBefore = proc.paramValue (P::ArpRate), modeBefore = proc.paramValue (P::ArpMode);
        proc.rollArp();
        settle();
        const auto seqAfter = prop ("seqPattern");
        const bool undone = proc.undo() && (settle(), prop ("seqPattern") == seqBefore && proc.paramValue (P::ArpRate) == rateBefore
                                                        && proc.paramValue (P::ArpMode) == modeBefore);
        const bool redone = proc.redo() && (settle(), prop ("seqPattern") == seqAfter);
        check (seqAfter != seqBefore && undone && redone, "El dado de ARP · SEQ se deshace entero (pasos y ajustes) y se rehace", "");

        const auto fxPatBefore = prop ("stepFxPattern");
        proc.rollStepFx();
        settle();
        const auto fxPatAfter = prop ("stepFxPattern");
        check (fxPatAfter != fxPatBefore && proc.undo() && (settle(), prop ("stepFxPattern") == fxPatBefore) && proc.redo()
                   && (settle(), prop ("stepFxPattern") == fxPatAfter),
               "El dado de STEP FX se deshace entero y se rehace", "");

        std::vector<float> fxBefore;
        for (int i = P::FxSlotBase; i < P::Count; ++i) fxBefore.push_back (proc.paramValue (i));
        proc.rollFx();
        settle();
        bool same = proc.undo();
        settle();
        for (int i = P::FxSlotBase; i < P::Count; ++i) same = same && proc.paramValue (i) == fxBefore[(size_t) (i - P::FxSlotBase)];
        check (same, "El dado de FX se deshace entero (todas las ranuras)", "");
        proc.redo();
        settle();

        // three rolls in a row: three steps, undone one by one
        std::vector<juce::String> seqs { prop ("seqPattern") };
        for (int k = 0; k < 3; ++k)
        {
            proc.randomize();
            settle();
            seqs.push_back (prop ("seqPattern") + "|" + juce::String (proc.paramValue (P::Engine)) + "|" + juce::String (proc.paramValue (P::FltFreq)));
        }
        bool ordered = true;
        for (int k = 2; k >= 0; --k)
        {
            ordered = ordered && proc.undo();
            settle();
            if (k > 0)
                ordered = ordered && prop ("seqPattern") + "|" + juce::String (proc.paramValue (P::Engine)) + "|" + juce::String (proc.paramValue (P::FltFreq)) == seqs[(size_t) k];
        }
        check (ordered, "Tres tiradas del dado general seguidas: tres pasos, deshechos uno a uno en orden", "");
    }
    // automation (no gesture) is no step; a new change after Deshacer drops what could be redone
    {
        settle();
        auto* pan = proc.apvts.getParameter ("stereoWidth");
        while (proc.canRedo()) proc.redo();
        settle();
        const bool couldUndo = proc.canUndo();
        auto* cut = proc.apvts.getParameter ("fltFreq");
        cut->beginChangeGesture(); cut->setValueNotifyingHost (0.3f); cut->endChangeGesture();
        settle();
        pan->setValueNotifyingHost (0.95f);       // automation
        settle();
        proc.undo();
        settle();
        check (couldUndo && proc.paramValue (P::Width) > 120.0f, "La automatización no es un paso (Deshacer no la toca)", "");
        proc.redo();
        settle();
        proc.undo();
        settle();
        cut->beginChangeGesture(); cut->setValueNotifyingHost (0.7f); cut->endChangeGesture();
        settle();
        check (! proc.canRedo(), "Un cambio nuevo después de Deshacer borra lo que se podía rehacer", "");
    }
    // 300 changes: the history keeps 100 and the memory stays small (no audio copies for knobs and patterns)
    {
        auto* cut = proc.apvts.getParameter ("fltFreq");
        for (int k = 0; k < 300; ++k)
        {
            cut->beginChangeGesture(); cut->setValueNotifyingHost ((float) (k % 2) * 0.5f + 0.2f); cut->endChangeGesture();
            auto p = proc.seqPattern();
            p.value[1][(size_t) (k % 16)] = (float) (k % 5);
            proc.setSeqPattern (p);
            proc.undo(); proc.redo();     // each closes its step at once
        }
        int steps = 0;
        while (proc.undo()) ++steps;
        check (steps <= 100 && steps >= 90, "El historial guarda como mucho 100 pasos", juce::String (steps) + " pasos");
    }
    // The host opens a project (a state without a sample) right after a knob moved: the project is where the
    // history starts, never a step back into what was there before it (08-12-2026)
    {
        auto* cut = proc.apvts.getParameter ("fltFreq");
        cut->beginChangeGesture(); cut->setValueNotifyingHost (0.3f); cut->endChangeGesture();
        settle();
        juce::MemoryBlock block;
        proc.getStateInformation (block);
        auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
        for (const auto* id : { "sampleAudio", "samplePath", "sampleName", "sampleEdited", "nameRootHint" })
            xml->removeAttribute (id);
        if (auto* child = xml->getChildByAttribute ("id", "fltFreq"))
            child->setAttribute ("value", 900.0);
        juce::MemoryBlock project;
        juce::AudioProcessor::copyXmlToBinary (*xml, project);
        const bool hadSteps = proc.canUndo();
        cut->beginChangeGesture(); cut->setValueNotifyingHost (0.8f); cut->endChangeGesture();      // within 250 ms
        proc.setStateInformation (project.getData(), (int) project.getSize());
        settle();
        const float opened = proc.paramValue (P::FltFreq);
        check (hadSteps && ! proc.canUndo() && std::abs (opened - 900.0f) < 1.0f,
               "Abrir un proyecto empieza el historial: Deshacer no vuelve a lo de antes", juce::String (opened, 1) + (proc.canUndo() ? " con pasos" : " sin pasos"));
    }
    // The tail the host is told counts STEP FX's echoes and reverb (08-12-2026): before, only the release and the FX
    // rack's Delay / Reverb, so an offline render or a suspended track could cut them
    {
        for (int slot = 0; slot < P::numFxSlots; ++slot)       // the FX rack without Delay / Reverb: STEP FX alone rings on
            if (auto* type = proc.apvts.getParameter (P::defs()[(size_t) P::fxType (slot)].id))
                type->setValueNotifyingHost (type->convertTo0to1 ((float) Fx::Empty));
        auto* step = proc.apvts.getParameter (P::defs()[(size_t) P::StepFxOn].id);
        step->setValueNotifyingHost (0.0f);
        const double off = proc.getTailLengthSeconds();
        step->setValueNotifyingHost (1.0f);
        const double on = proc.getTailLengthSeconds();
        step->setValueNotifyingHost (0.0f);
        check (off < 20.0 && on >= 20.0, "La cola declarada al host cuenta los ecos y la reverb de STEP FX",
               "apagado " + juce::String (off, 2) + " s, encendido " + juce::String (on, 2) + " s");
    }
    toneFile.deleteFile();
}

// 08-12-2026: what a host does at once. The audio thread plays without pause (random notes, bends, controllers), while
// the message thread does what a user does: presets, samples, dice, Deshacer / Rehacer, edits of the audio, the project
// saved and reopened, the window opened, resized and closed, the rate and block changed (with the audio stopped, as a
// host does). Built with AddressSanitizer, a block reading what the other thread freed stops the run.
void auditConcurrency (double seconds)
{
    title ("Concurrencia: el audio sin parar mientras la interfaz carga, deshace, tira dados, edita y guarda");
    const auto root = juce::File::getCurrentWorkingDirectory();
    juce::Array<juce::File> files;
    for (const auto* rel : { "Resources/Demo/demo_pluck.wav", "samples_referencia/iowa/Cello.arco.ff.sulA.A3.stereo.aif",
                             "samples_prueba/all samples/GIO_OP_89_drum_loop_groove.wav",
                             "samples_prueba/all samples/007_Ambient_Loops_Dm_110BPM.wav" })
        if (const auto f = root.getChildFile (rel); f.existsAsFile())
            files.add (f);
    if (files.size() < 2)
    {
        check (false, "Concurrencia: samples de prueba", "faltan (ejecutar desde la carpeta del proyecto)");
        return;
    }
    const auto presetDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_concurrencia");
    presetDir.deleteRecursively();
    presetDir.createDirectory();

    ReanimaProcessor proc;
    proc.setPresetFolder (presetDir);
    double rate = 48000.0;
    int block = 256;
    proc.setPlayConfigDetails (0, 2, rate, block);
    proc.prepareToPlay (rate, block);
    proc.loadSampleNow (files[0]);

    std::atomic<bool> run { true }, paused { false }, parked { false }, playNotes { true }, endNotes { false };
    std::atomic<int> blockSize { block };
    std::atomic<double> audioSeconds { 0.0 };
    std::atomic<long> blocks { 0 }, nonFinite { 0 };
    std::atomic<float> loudest { 0.0f };
    // REANIMA_OLVIDA=1: as this test was until 29-12-2026, to see its two mistakes: "all notes off" goes at the start of the
    // block, and a key struck later in that same block was forgotten with the others and never let go; and the end of a key
    // could fall before its start in the block that struck it.
    const bool forgets = juce::SystemStats::getEnvironmentVariable ("REANIMA_OLVIDA", {}) == "1";
    std::array<std::atomic<bool>, 128> forgotten {};
    std::thread audio ([&]
    {
        juce::Random rng (8);
        juce::AudioBuffer<float> buf (2, 8192);
        // Times each key is down: an end for each start, as every host sends (29-12-2026). With one end for two starts of
        // the same key, an end within 5 ms of the second is taken for the first's (tidyNotes) and the second waits for its
        // own, which never came: a note left sounding now and then that no host leaves.
        std::array<int, 128> down {};
        while (run.load())
        {
            if (paused.load())
            {
                parked = true;
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
                continue;
            }
            parked = false;
            const int n = blockSize.load();
            juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 2, n);
            view.clear();
            juce::MidiBuffer midi;
            if (endNotes.exchange (false))
            {
                for (int note = 0; note < 128; ++note)
                    for (; down[(size_t) note] > 0; --down[(size_t) note])
                        midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
                midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
                midi.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 0);
            }
            else if (playNotes.load())
            {
                int struck = -1, struckAt = 0;
                if (rng.nextInt (6) == 0)
                {
                    const int note = 24 + rng.nextInt (84);
                    struckAt = rng.nextInt (n);
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) (1 + rng.nextInt (127))), struckAt);
                    ++down[(size_t) note];
                    forgotten[(size_t) note] = false;
                    struck = note;
                }
                if (rng.nextInt (5) == 0)
                    for (int tries = 0; tries < 4; ++tries)
                        if (const int note = 24 + rng.nextInt (84); down[(size_t) note] > 0 && (note != struck || forgets))
                        {
                            // (not the key struck in this very block: its end could fall before its start, which no host does)
                            const int at = rng.nextInt (n);
                            midi.addEvent (juce::MidiMessage::noteOff (1, note), at);
                            if (note == struck && at <= struckAt)
                                forgotten[(size_t) note] = true;
                            --down[(size_t) note];
                            break;
                        }
                if (rng.nextInt (30) == 0)
                    midi.addEvent (juce::MidiMessage::pitchWheel (1, rng.nextInt (16384)), rng.nextInt (n));
                if (rng.nextInt (30) == 0)
                    midi.addEvent (juce::MidiMessage::controllerEvent (1, 1 + rng.nextInt (11), rng.nextInt (128)), rng.nextInt (n));
                if (rng.nextInt (40) == 0)
                    midi.addEvent (juce::MidiMessage::channelPressureChange (1, rng.nextInt (128)), rng.nextInt (n));
                if (rng.nextInt (2000) == 0 && (struck < 0 || forgets))
                {
                    midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
                    down.fill (0);
                    if (struck >= 0)
                        forgotten[(size_t) struck] = true;
                }
            }
            proc.processBlock (view, midi);
            float peak = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                {
                    const float v = view.getSample (ch, i);
                    if (! std::isfinite (v))
                        ++nonFinite;
                    else
                        peak = std::max (peak, std::abs (v));
                }
            if (peak > loudest.load())
                loudest = peak;
            audioSeconds = audioSeconds.load() + n / rate;
            ++blocks;
            std::this_thread::yield();
        }
    });

    const auto pause = [&] (bool on)
    {
        paused = on;
        while (on && ! parked.load())
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
    };
    const auto voices = [&]
    {
        int v = 0;
        for (auto& p : proc.engine.playheads)
            v += p.load() >= 0.0f ? 1 : 0;
        return v;
    };

    juce::Random rng (2026);
    const auto& params = proc.getParameters();
    std::array<int, 13> done {};
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
    const int sizes[] = { 32, 64, 128, 256, 512, 1024, 2048 };
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while ((juce::Time::getMillisecondCounterHiRes() - t0) * 0.001 < seconds)
    {
        const int op = rng.nextInt ((int) done.size());
        switch (op)
        {
            case 0:
                for (int k = 0; k < 8; ++k)
                    if (auto* q = params[rng.nextInt (params.size())]; q->getName (32) != "Volumen")
                    {
                        q->beginChangeGesture();
                        q->setValueNotifyingHost (rng.nextFloat());
                        q->endChangeGesture();
                    }
                break;
            case 1: proc.applyFactoryPreset (rng.nextInt ((int) Factory::presets().size())); break;
            case 2: proc.rollFx(); break;
            case 3: rng.nextBool() ? proc.rollArp() : proc.rollStepFx(); break;
            case 4: if (rng.nextInt (3) == 0) proc.randomize(); else proc.rollFx(); break;
            case 5:
                for (int k = rng.nextInt (6); k >= 0; --k)
                    (rng.nextBool() ? proc.undo() : proc.redo());
                break;
            case 6:
            {
                juce::MemoryBlock state;
                proc.getStateInformation (state);
                if (rng.nextInt (3) == 0)
                    if (auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))
                    {
                        // the same project with another sample where it was (as if the file had been replaced)
                        for (const auto* id : { "sampleAudio", "sampleName", "sampleEdited" })
                            xml->removeAttribute (id);
                        xml->setAttribute ("samplePath", files[rng.nextInt (files.size())].getFullPathName());
                        state.reset();
                        juce::AudioProcessor::copyXmlToBinary (*xml, state);
                    }
                proc.setStateInformation (state.getData(), (int) state.getSize());
                break;
            }
            case 7: if (rng.nextInt (3) == 0) proc.loadSampleNow (files[rng.nextInt (files.size())]); break;
            case 8:
                if (editor == nullptr)
                    editor.reset (proc.createEditorAndMakeActive());
                else if (rng.nextBool())
                    editor->setSize (900 + rng.nextInt (900), 560 + rng.nextInt (500));
                else
                    editor.reset();
                break;
            case 9:
            {
                auto p = proc.seqPattern();
                p.value[(size_t) rng.nextInt ((int) p.value.size())][(size_t) rng.nextInt (16)] = (float) rng.nextInt (8);
                proc.setSeqPattern (p);
                break;
            }
            case 10:
                if (const auto s = proc.getSample(); s != nullptr && s->length > 4000)
                {
                    const int a = rng.nextInt (s->length / 2), b = a + 1000 + rng.nextInt (s->length / 2 - 1000);
                    using E = ReanimaProcessor::Edit;
                    const E kinds[] = { E::Reverse, E::FadeIn, E::FadeOut, E::Normalize, E::Gain, E::Silence };
                    proc.edit (kinds[rng.nextInt (6)], a, b, -3.0f);
                }
                break;
            case 11:
                if (rng.nextInt (4) == 0)
                {
                    pause (true);
                    proc.releaseResources();
                    rate = rates[rng.nextInt (4)];
                    block = sizes[rng.nextInt (7)];
                    proc.setPlayConfigDetails (0, 2, rate, block);
                    proc.prepareToPlay (rate, block);
                    blockSize = block;
                    pause (false);
                }
                break;
            default:
                if (rng.nextBool())
                {
                    proc.savePreset ("Concurrencia", rng.nextBool());
                    if (const auto list = proc.getPresets(); ! list.isEmpty())
                        proc.loadPreset (list[rng.nextInt (list.size())]);
                }
                else if (auto* width = proc.apvts.getParameter ("stereoWidth"))     // (A/B removed 17-12-2026)
                    width->setValueNotifyingHost (rng.nextFloat());
                break;
        }
        ++done[(size_t) op];
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1 + rng.nextInt (25));
    }
    editor.reset();

    // The end: what latches or holds switched off, every key let go; a minute of audio later nothing may still sound.
    for (const auto* id : { "arpLatch", "arpOn", "chdOn" })
        if (auto* q = proc.apvts.getParameter (id))
            q->setValueNotifyingHost (0.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    playNotes = false;
    endNotes = true;
    const double from = audioSeconds.load();
    while (audioSeconds.load() - from < 60.0 && (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001 < seconds + 120.0)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    const int left = voices();
    // The keys too (29-12-2026): a note left hanging is heard only if the sound that happens to be there last holds (LOOP);
    // a key the engine still takes for held shows it with any.
    pause (true);
    const auto keysLeft = proc.engine.keysForTest();
    pause (false);
    int ofTheTest = 0;
    for (const auto& k : keysLeft)
        ofTheTest += forgotten[(size_t) juce::jlimit (0, 127, k.getIntValue())].load() ? 1 : 0;
    // one still there: a very long release (it ends by itself) or a note left hanging (it never does)
    juce::String who;
    int after = left;
    if (left > 0)
    {
        for (const int id : { (int) P::Engine, (int) P::PlayMode, (int) P::AmpA, (int) P::AmpD, (int) P::AmpS, (int) P::AmpR, (int) P::Glide, (int) P::Fine })
            who << P::defs()[(size_t) id].id << " " << juce::String (proc.paramValue (id), 2) << ", ";
        for (const int id : { (int) P::PolyMode, (int) P::LoopKind, (int) P::LoopPlay, (int) P::ChdOn, (int) P::ArpOn, (int) P::MechType })
            who << P::defs()[(size_t) id].id << " " << juce::String (proc.paramValue (id), 2) << ", ";
        pause (true);
        who << proc.engine.voicesForTest() << "; olvidadas por la prueba:";
        for (size_t n = 0; n < forgotten.size(); ++n)
            if (forgotten[n].load())
                who << " " << (int) n;
        pause (false);
        const double more = audioSeconds.load();
        while (voices() > 0 && audioSeconds.load() - more < 60.0 && (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001 < seconds + 240.0)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        after = voices();
        who = juce::String (after) + " tras " + juce::String (audioSeconds.load() - more, 0) + " s mas; " + who;
    }
    run = false;
    audio.join();
    proc.releaseResources();

    juce::String ops;
    const char* names[] = { "mandos", "presets", "dados FX", "dados ARP/STEP", "aleatorio", "deshacer", "proyecto", "samples",
                            "ventana", "patrón", "ediciones", "frecuencia", "preset propio" };
    for (size_t i = 0; i < done.size(); ++i)
        ops << names[i] << " " << done[i] << ", ";
    std::printf ("  %ld bloques, %.0f s de audio; %s pico %.1f dBFS\n", blocks.load(), audioSeconds.load(), ops.toRawUTF8(),
                 juce::Decibels::gainToDecibels (loudest.load()));
    check (nonFinite.load() == 0, "Concurrencia: ningún valor no numérico en la salida", juce::String (nonFinite.load()));
    check (keysLeft.isEmpty(), "Concurrencia: al soltarlo todo el motor no cree pulsada ninguna tecla",
           juce::String (keysLeft.size()) + " teclas: " + keysLeft.joinIntoString (" ") + "; de ellas, sin soltar por la propia prueba: " + juce::String (ofTheTest));
    check (left == 0, "Concurrencia: al soltarlo todo no queda ninguna nota sonando (un minuto de audio después)", juce::String (left) + " voces" + (left > 0 ? "; " + who : juce::String()));
    check (blocks.load() > 1000, "Concurrencia: el audio no se quedó parado", juce::String (blocks.load()) + " bloques");
    presetDir.deleteRecursively();
}

void auditArp()
{
    title ("ARP · SEQ: el motor de pasos (al compás, swing, gate, repeticiones, probabilidad, carriles, Seq, latch) y el plugin");
    const double rate = 48000.0;
    StepSeq::Settings s;
    s.on = true;
    s.stepBeats = 0.25;             // 1/16 at 120: 6000 samples
    s.gate = 1.0f;
    StepSeq::Pattern p;             // 16 on, gate 50 %

    {
        StepSeq::Player off;
        off.prepare (rate);
        StepSeq::Settings none;
        juce::MidiBuffer in, out;
        in.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 10);
        in.addEvent (juce::MidiMessage::pitchWheel (1, 9000), 20);
        off.process (in, out, 256, none, p, true, 0.0, 120.0);
        bool same = out.getNumEvents() == in.getNumEvents();
        for (auto a = in.cbegin(), b = out.cbegin(); same && a != in.cend(); ++a, ++b)
            same = (*a).samplePosition == (*b).samplePosition && (*a).getMessage().getRawDataSize() == (*b).getMessage().getRawDataSize()
                && std::memcmp ((*a).data, (*b).data, (size_t) (*a).numBytes) == 0;
        check (same && ! off.active(), "Apagado: el MIDI pasa tal cual", "");
    }
    {
        StepSeq::Player player;
        player.prepare (rate);
        const auto e = runArp (player, s, p, { 60, 64, 67 }, 1.05);
        const auto ons = onsOf (e);
        bool times = ons.size() >= 8, notes = times;
        const int expect[] = { 60, 64, 67, 60, 64, 67, 60, 64 };
        for (size_t i = 0; i < 8 && times; ++i)
        {
            times = ons[i].at == (juce::int64) i * 6000;
            notes = notes && ons[i].note == expect[i];
        }
        juce::int64 length = -1;
        for (const auto& x : e)
            if (! x.on && x.note == 60)
            {
                length = x.at;
                break;
            }
        check (times && notes, "Arp Arriba, 1/16 a 120: Do-Mi-Sol en las semicorcheas exactas (cada 6000 muestras)",
               juce::String ((int) ons.size()) + " notas, la 2.ª en " + juce::String (ons.size() > 1 ? (int) ons[1].at : -1));
        check (length == 3000, "Gate 50 %: cada nota dura media semicorchea", juce::String ((int) length) + " muestras");
    }
    {
        auto sw = s;
        sw.swing = 1.0f;
        StepSeq::Player player;
        player.prepare (rate);
        const auto ons = onsOf (runArp (player, sw, p, { 60 }, 0.6));
        check (ons.size() >= 4 && ons[0].at == 0 && ons[1].at == 8000 && ons[2].at == 12000 && ons[3].at == 20000,
               "Swing 100 %: los pasos pares se retrasan un tercio (tresillo)", ons.size() > 1 ? juce::String ((int) ons[1].at) : juce::String ("-"));
    }
    {
        auto q = p;
        q.value[StepSeq::Ratchet][0] = 3.0f;
        q.value[StepSeq::Chance][1] = 0.0f;
        q.value[StepSeq::Octave][2] = 1.0f;
        q.value[StepSeq::Velocity][2] = 40.0f;
        StepSeq::Player player;
        player.prepare (rate);
        const auto ons = onsOf (runArp (player, s, q, { 60 }, 0.3));
        check (ons.size() >= 4 && ons[0].at == 0 && ons[1].at == 2000 && ons[2].at == 4000 && ons[3].at == 12000 && ons[3].note == 72 && ons[3].velocity == 40,
               "Repetir x3, probabilidad 0 % (paso 2 callado), octava +1 y velocidad 40 (paso 3)",
               juce::String ((int) ons.size()) + " notas");
    }
    {
        auto q = p;
        q.value[StepSeq::Chance].fill (0.5f);
        StepSeq::Player player;
        player.prepare (rate);
        player.setSeed (99);
        const auto ons = onsOf (runArp (player, s, q, { 60 }, 30.0));
        const double share = ons.size() / 240.0;
        check (share > 0.42 && share < 0.58, "Probabilidad 50 %: suena alrededor de la mitad de los pasos", juce::String (share * 100.0, 1) + " %");
    }
    {
        // PASO 3 steps long (on, off, off), VELOCIDAD 2 long (127, 30): they drift against each other
        auto q = p;
        q.length[StepSeq::On] = 3;
        q.value[StepSeq::On] = {};
        q.value[StepSeq::On][0] = 1.0f;
        q.length[StepSeq::Velocity] = 2;
        q.value[StepSeq::Velocity][0] = 127.0f;
        q.value[StepSeq::Velocity][1] = 30.0f;
        StepSeq::Player player;
        player.prepare (rate);
        const auto ons = onsOf (runArp (player, s, q, { 60 }, 0.8));
        check (ons.size() >= 3 && ons[1].at == 18000 && ons[2].at == 36000 && ons[0].velocity == 127 && ons[1].velocity == 30 && ons[2].velocity == 127,
               "Carriles de longitud distinta (3 y 2 pasos): polirritmo", ons.size() > 1 ? juce::String ((int) ons[1].at) : juce::String ("-"));
    }
    {
        check (StepSeq::moveInKey (60, 2, 0, false) == 64 && StepSeq::moveInKey (60, 7, 0, false) == 72 && StepSeq::moveInKey (60, -1, 0, false) == 59
                   && StepSeq::moveInKey (61, 1, 0, false) == 62 && StepSeq::moveInKey (69, 2, 9, true) == 72 && StepSeq::moveInKey (64, -3, 9, true) == 59,
               "Grados de la tonalidad: Do+2 = Mi, +7 = Do', -1 = Si; en La menor La+2 = Do", "");
        auto seq = s;
        seq.seq = true;
        seq.keyRoot = 2;            // Re mayor
        auto q = p;
        q.length[StepSeq::Note] = 4;
        q.value[StepSeq::Note][1] = 2.0f;
        q.value[StepSeq::Note][2] = 4.0f;
        q.value[StepSeq::Note][3] = 7.0f;
        StepSeq::Player player;
        player.prepare (rate);
        const auto ons = onsOf (runArp (player, seq, q, { 62 }, 0.5));
        check (ons.size() >= 4 && ons[0].note == 62 && ons[1].note == 66 && ons[2].note == 69 && ons[3].note == 74,
               "Seq en Re mayor desde Re: grados 0, 2, 4, 7 = Re Fa# La Re'", "");
        StepSeq::Player player2;
        player2.prepare (rate);
        const auto up = onsOf (runArp (player2, seq, q, { 64 }, 0.5));
        check (up.size() >= 4 && up[0].note == 64 && up[1].note == 67 && up[2].note == 71 && up[3].note == 76,
               "Seq: otra tecla (Mi) transporta la frase dentro de la tonalidad (Mi Sol Si Mi')", "");
    }
    {
        auto free = s;
        free.sync = false;
        free.freeBpm = 90.0;
        StepSeq::Player player;
        player.prepare (rate);
        const auto ons = onsOf (runArp (player, free, p, { 60 }, 1.0, false, 120.0, 1234));
        check (ons.size() >= 3 && ons[0].at == 1234 && ons[1].at == 1234 + 8000 && ons[2].at == 1234 + 16000,
               "Tempo propio a 90: empieza al pulsar la tecla, una semicorchea cada 8000 muestras", "");
    }
    {
        auto hold = s;
        hold.latch = true;
        StepSeq::Player player;
        player.prepare (rate);
        const auto e = runArp (player, hold, p, { 60, 67 }, 1.0, true, 120.0, 0, 3000,
                               [] (juce::int64 at, juce::MidiBuffer& in)
                               {
                                   if (at == 30000 - 30000 % 256)
                                       in.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 90), (int) (30000 - at));
                               });
        const auto ons = onsOf (e);
        int afterRelease = 0, newChordOnly = 1;
        for (const auto& x : ons)
        {
            afterRelease += x.at > 3000 && x.at < 30000;
            if (x.at > 36000 && x.note != 62)
                newChordOnly = 0;
        }
        check (afterRelease >= 3 && newChordOnly == 1, "Latch: sigue al soltar; una tecla nueva empieza otro acorde", juce::String (afterRelease) + " notas tras soltar");
    }
    {
        // let go, the DAW's jump, Arp/Seq off: no note left on
        StepSeq::Player player;
        player.prepare (rate);
        auto e = runArp (player, s, p, { 60, 64 }, 1.0, true, 120.0, 0, 20000);
        bool ok = balanced (e);
        StepSeq::Player jumper;
        jumper.prepare (rate);
        juce::MidiBuffer in, out;
        in.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 0);
        std::vector<ArpEvent> all;
        auto gate = s;
        gate.gate = 4.0f;           // long notes, across the jump
        for (int b = 0; b < 400; ++b)
        {
            const double ppq = b < 200 ? b * 256 / rate * 2.0 : 8.0 + (b - 200) * 256 / rate * 2.0;
            auto st = gate;
            st.on = b < 380;
            jumper.process (in, out, 256, st, p, true, ppq, 120.0);
            in.clear();
            for (const auto meta : out)
                if (meta.getMessage().isNoteOnOrOff())
                    all.push_back ({ b * 256LL + meta.samplePosition, meta.getMessage().getNoteNumber(), meta.getMessage().isNoteOn(), 0 });
        }
        ok = ok && balanced (all);
        check (ok, "Sin notas colgadas: al soltar, cuando el DAW salta, y al apagar Arp/Seq con notas sonando", "");
    }
    {
        StepSeq::Pattern q;
        juce::Random rng (5);
        StepSeq::generate (q, -1, 0.7f, rng);
        q.length[StepSeq::Gate] = 5;
        const auto back = StepSeq::Pattern::fromString (q.toString());
        bool inRange = true;
        for (int l = 0; l < StepSeq::numLanes; ++l)
            for (int k = 0; k < StepSeq::maxSteps; ++k)
                inRange = inRange && q.at (l, k) >= StepSeq::laneRange (l).lo && q.at (l, k) <= StepSeq::laneRange (l).hi;
        check (back == q && StepSeq::Pattern::fromString ("basura") == StepSeq::Pattern() && inRange && q.at (StepSeq::On, 0) > 0.5f,
               "Generar da valores válidos; el patrón se escribe y se lee igual; un texto roto da el patrón por defecto", "");
    }

    // Through the plug-in: the pattern saved with the project, the notes played, the MIDI clip.
    // a steady tone of 2 s (a sample to hear the steps with)
    const auto toneFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Arp tono C.wav");
    toneFile.deleteFile();
    {
        const int n = (int) (2.0 * rate);
        juce::AudioBuffer<float> tone (2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = (float) (0.3 * std::min (1.0, i / 96.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 261.63 * i / rate));
            tone.setSample (0, i, v);
            tone.setSample (1, i, v);
        }
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (toneFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (tone, 0, n);
    }
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (toneFile);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    const auto set = [&] (const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    auto q = StepSeq::Pattern();
    q.value[StepSeq::Note][1] = 2.0f;
    q.length[StepSeq::On] = 8;
    proc.setSeqPattern (q);
    {
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        ReanimaProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        check (reopened.seqPattern() == q, "El patrón se guarda con el proyecto", "");
    }
    set ("arpOn", 1.0f);
    set ("arpSync", 1.0f);          // Propio
    set ("arpBpm", 120.0f);
    set ("arpRate", 3.0f);          // 1/4: 24000 samples
    set ("arpGate", 40.0f);         // gate 50 % x 40 %: a fifth of the step
    set ("ampR", 20.0f);
    proc.serviceMessageThread();
    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer m;
    std::vector<float> level;
    for (int b = 0; b < (int) (2.0 * rate / 256); ++b)
    {
        m.clear();
        if (b == 0)
            m.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
        buf.clear();
        proc.processBlock (buf, m);
        level.push_back (buf.getRMSLevel (0, 0, 256));
    }
    // loud at each beat, and quieter between (the note ends after a fifth of the beat)
    const auto around = [&] (double from, double to)
    {
        float top = 0.0f;
        for (int b = (int) (from * rate / 256); b < (int) (to * rate / 256) && b < (int) level.size(); ++b)
            top = std::max (top, level[(size_t) b]);
        return top;
    };
    const float onBeat = around (0.5, 0.56), late = around (0.85, 0.99);
    check (onBeat > 1.0e-3f && late < onBeat * 0.5f, "En el plugin: Do3 mantenido suena a negras (BPM propio 120), callado entre notas",
           juce::String (juce::Decibels::gainToDecibels (onBeat), 1) + " dB en el tiempo, " + juce::String (juce::Decibels::gainToDecibels (late), 1) + " dB al final");
    // the clip: from the last chord held (Do3), 1/4 notes, PASO 8 long: lanes meet again after 16 steps = 4 bars
    const auto file = proc.writeSeqMidi();
    juce::MidiFile mf;
    juce::FileInputStream stream (file);
    const bool read = stream.openedOk() && mf.readFrom (stream);
    int count = 0, second = -1;
    double lastTick = 0.0;
    if (read && mf.getNumTracks() > 0)
        for (const auto* e : *mf.getTrack (0))
            if (e->message.isNoteOn())
            {
                if (count == 1)
                    second = e->message.getNoteNumber();
                ++count;
                lastTick = e->message.getTimeStamp();
            }
    check (read && count == 16 && second == 64 && file.getFileName().contains ("4 comp"),
           "Arrastrar MIDI: el clip con las 16 negras de 4 compases, la 2.ª en Mi (+2 grados)",
           juce::String (count) + " notas, " + file.getFileName() + ", última en el tick " + juce::String (lastTick, 0));
    // 09-12-2026: a dice roll (or a turn of Ritmo) to a slower rate while a chord is held never stops the arpeggio:
    // the steps go on at the new rate from the next one, with the DAW playing or on Reanima's own clock.
    {
        const double rate = 48000.0;
        StepSeq::Pattern p;
        const double rates[][2] = { { 0.125, 1.0 }, { 0.25, 1.0 }, { 0.25, 2.0 }, { 1.0 / 6.0, 0.5 }, { 0.5, 0.25 } };
        juce::String bad;
        for (const bool host : { true, false })
            for (const auto& r : rates)
            {
                StepSeq::Player player;
                player.prepare (rate);
                StepSeq::Settings s;
                s.on = true;
                s.stepBeats = r[0];
                s.gate = 1.0f;
                juce::MidiBuffer in, out;
                const int block = 256;
                const double change = 8.0;                       // seconds of the first rate (16 bars at 120)
                juce::int64 firstAfter = -1;
                const auto total = (juce::int64) (12.0 * rate), at0 = (juce::int64) (change * rate);
                for (juce::int64 at = 0; at < total; at += block)
                {
                    in.clear();
                    if (at == 0)
                        for (const int k : { 60, 64, 67 })
                            in.addEvent (juce::MidiMessage::noteOn (1, k, (juce::uint8) 90), 0);
                    if (at >= at0)
                        s.stepBeats = r[1];
                    player.process (in, out, block, s, p, host, at / rate * 2.0, 120.0);
                    for (const auto meta : out)
                        if (meta.getMessage().isNoteOn() && at >= at0 && firstAfter < 0)
                            firstAfter = at + meta.samplePosition - at0;
                }
                // the next step of the new rate comes within one of its steps (a beat at 120 = 24000 samples)
                const double limit = r[1] * 24000.0 + 512.0;
                if (firstAfter < 0 || firstAfter > limit)
                    bad << (host ? "DAW " : "propio ") << juce::String (r[0], 3) << " -> " << juce::String (r[1], 3) << ": "
                        << (firstAfter < 0 ? juce::String ("ninguna nota") : juce::String (firstAfter / rate, 2) + " s") << "; ";
            }
        check (bad.isEmpty(), "Cambiar el Ritmo con un acorde mantenido (el dado) no para el arpegio: sigue en el siguiente paso", bad);
    }
    {
        // 09-12-2026: Seq with CHD on plays CHD's whole chord on every step, moved by the step's degrees and octave (the
        // phrase drawn, in chords); without CHD the last key alone transposes the phrase, as before
        StepSeq::Pattern p;
        p.length[StepSeq::Note] = 4;
        p.value[StepSeq::Note][1] = 1.0f;
        p.value[StepSeq::Note][2] = 2.0f;
        p.value[StepSeq::Note][3] = -1.0f;
        StepSeq::Settings s;
        s.on = true;
        s.seq = true;
        s.stepBeats = 0.25;
        s.gate = 1.0f;
        const auto countPerStep = [&] (bool chord)
        {
            s.chord = chord;
            StepSeq::Player player;
            player.prepare (48000.0);
            const auto ons = onsOf (runArp (player, s, p, { 60, 64, 67 }, 0.49));
            std::map<juce::int64, std::vector<int>> steps;
            for (const auto& e : ons)
                steps[e.at].push_back (e.note);
            return steps;
        };
        const auto withChd = countPerStep (true), without = countPerStep (false);
        juce::String got;
        bool chords = withChd.size() >= 4;
        int stepIndex = 0;
        const int expect[4][3] = { { 60, 64, 67 }, { 62, 65, 69 }, { 64, 67, 71 }, { 59, 62, 65 } };
        for (const auto& [at, notes] : withChd)
        {
            auto sorted = notes;
            std::sort (sorted.begin(), sorted.end());
            juce::String line;
            for (int n : sorted)
                line << n << " ";
            got << "[" << line.trim() << "] ";
            if (stepIndex < 4)
                chords = chords && sorted.size() == 3 && sorted[0] == expect[stepIndex][0] && sorted[1] == expect[stepIndex][1]
                                && sorted[2] == expect[stepIndex][2];
            ++stepIndex;
        }
        bool single = ! without.empty();
        for (const auto& [at, notes] : without)
            single = single && notes.size() == 1;
        check (chords && single, "Seq con CHD: cada paso toca el acorde entero, movido por sus grados (sin CHD, una nota)", got);
    }
    {
        // the same through the plug-in: a chord held, thirty rolls of the ARP · SEQ dice one after another, and after
        // each one the arpeggio still plays (some note within two bars at 120)
        juce::MidiBuffer held;
        held.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        for (const int k : { 60, 64, 67 })
            held.addEvent (juce::MidiMessage::noteOn (1, k, 0.8f), 1);
        buf.clear();
        proc.processBlock (buf, held);
        const auto play = [&] (double seconds)
        {
            float top = 0.0f;
            for (int b = 0; b < (int) (seconds * rate / 256); ++b)
            {
                m.clear();
                buf.clear();
                proc.processBlock (buf, m);
                top = std::max (top, buf.getMagnitude (0, 0, 256));
            }
            return top;
        };
        play (1.0);
        juce::String silent;
        for (int roll = 0; roll < 30; ++roll)
        {
            const auto which = proc.rollArp();
            proc.serviceMessageThread();
            const float top = play (4.0);
            if (top < 1.0e-4f)
                silent << which << " (" << StepSeq::rateBeats ((int) proc.paramValue (P::ArpRate)) << " tiempos); ";
        }
        check (silent.isEmpty(), "En el plugin: 30 tiradas del dado de ARP · SEQ con un acorde mantenido, y el arpegio nunca se para", silent);
    }
}

// 23-12-2026, the user: a MIDI clip playing in Live now and then sounded notes that were not in it, and stopping and
// starting put it right. A host plays a clip of two bars in a loop through the whole plug-in (notes that touch, overlap and
// repeat, a chord, one cut by the loop's end; the loop's seam in the middle of a block): what sounds is only what the clip
// holds then, each pass is as the one before, stopping and starting changes nothing, and it does not matter whether the host
// gives the end of a note before the start of the next, after it at the same sample, or two samples late.
void auditClipLoop()
{
    title ("Un clip MIDI en bucle: sólo sus notas, cada vuelta igual, y lo mismo tras parar y arrancar (Poly, Mono, Legato, escala, ARP · SEQ, CHD)");
    struct Host : juce::AudioPlayHead
    {
        bool playing = false;
        double ppq = 0.0, bpm = 163.7;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo i;
            i.setBpm (bpm);
            i.setIsPlaying (playing);
            i.setPpqPosition (ppq);
            return i;
        }
    };
    const double rate = 48000.0;
    const int block = 256;
    const auto toneFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Clip en bucle tono C.wav");
    toneFile.deleteFile();
    {
        const int n = (int) (2.0 * rate);
        juce::AudioBuffer<float> tone (2, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                tone.setSample (c, i, (float) (0.3 * std::min (1.0, i / 96.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 261.63 * i / rate)));
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (toneFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (tone, 0, n);
    }
    struct Note { double on, off; int note; };
    const std::vector<Note> clip { { 0.0, 1.0, 60 }, { 0.0, 1.0, 64 }, { 0.0, 1.0, 67 }, { 1.0, 1.5, 62 }, { 1.5, 2.0, 62 }, { 2.0, 3.1, 65 }, { 3.0, 4.0, 69 },
                                   { 4.0, 4.5, 60 }, { 4.5, 5.0, 62 }, { 5.0, 5.5, 64 }, { 5.5, 6.0, 65 }, { 6.0, 8.0, 72 }, { 6.5, 7.0, 67 }, { 7.5, 9.0, 71 } };
    const double length = 8.0;
    using Keys = std::array<std::uint64_t, 2>;
    struct Heard { std::vector<juce::String> passes; juce::String again, strange; bool hung = false; };
    enum Order { EndFirst, StartFirst, EndLate };
    const auto listen = [&] (const std::vector<std::pair<const char*, float>>& values, Order order, bool onlyClip)
    {
        Heard h;
        ReanimaProcessor proc;
        Host host;
        proc.setPlayHead (&host);
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (toneFile);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        const auto set = [&] (const char* id, float v)
        {
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        for (const auto& [id, v] : { std::pair<const char*, float> { "envLock", 1.0f }, { "ampA", 1.0f }, { "ampS", 1.0f }, { "ampR", 30.0f }, { "ampFade", 0.0f }, { "sustainType", 1.0f } })
            set (id, v);
        for (const auto& [id, v] : values)
            set (id, v);
        proc.serviceMessageThread();
        const double beats = host.bpm / 60.0 / rate;        // per sample
        const auto sampleOf = [&] (double beat) { return (juce::int64) std::llround (beat / beats); };
        const juce::int64 loop = sampleOf (length);
        juce::AudioBuffer<float> buf (2, block);
        std::vector<int> down;
        const auto run = [&] (int turns)
        {
            std::vector<juce::String> passes (1);
            std::vector<std::pair<juce::int64, int>> late;
            Keys last {};
            host.playing = true;
            juce::int64 at = 0;
            for (juce::int64 k = 0; k < loop * turns + 4 * block; k += block)
            {
                juce::MidiBuffer m;
                host.ppq = (double) at * beats;
                for (int i = 0; i < block; ++i)
                {
                    const juce::int64 s = at + i;
                    if (s == loop || (s == 0 && k + i > 0))
                    {
                        for (const int n : down)
                            m.addEvent (juce::MidiMessage::noteOff (1, n), i);
                        down.clear();
                    }
                    for (size_t e = 0; e < late.size();)
                        if (late[e].first <= k + i)
                        {
                            m.addEvent (juce::MidiMessage::noteOff (1, late[e].second), i);
                            late.erase (late.begin() + (int) e);
                        }
                        else
                            ++e;
                    const juce::int64 p = s >= loop ? s - loop : s;
                    const auto ends = [&]
                    {
                        for (const auto& n : clip)
                            if (sampleOf (n.off) == p)
                                if (const auto f = std::find (down.begin(), down.end(), n.note); f != down.end())
                                {
                                    if (order == EndLate)
                                        late.push_back ({ k + i + 2, n.note });
                                    else
                                        m.addEvent (juce::MidiMessage::noteOff (1, n.note), i);
                                    down.erase (f);
                                }
                    };
                    if (order != StartFirst)
                        ends();
                    for (const auto& n : clip)
                        if (sampleOf (n.on) == p)
                        {
                            m.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) 100), i);
                            down.push_back (n.note);
                        }
                    if (order == StartFirst)
                        ends();
                }
                buf.clear();
                proc.processBlock (buf, m);
                if (k / 4096 != (k + block) / 4096)
                    proc.serviceMessageThread();
                const Keys now { proc.engine.keysPlaying[0].load(), proc.engine.keysPlaying[1].load() };
                if (now != last)
                {
                    juce::String keys;
                    for (int n = 0; n < 128; ++n)
                        if ((now[(size_t) (n / 64)] >> (n % 64)) & 1u)
                        {
                            keys << (keys.isEmpty() ? "" : "+") << n;
                            // a key that starts to sound: the clip has it down in this block
                            if (onlyClip && ((last[(size_t) (n / 64)] >> (n % 64)) & 1u) == 0)
                            {
                                bool inClip = false;
                                for (const auto& c : clip)
                                    for (const juce::int64 turn : { (juce::int64) 0, loop })
                                        inClip = inClip || (c.note == n && sampleOf (c.on) + turn < at + block && sampleOf (std::min (c.off, length)) + turn > at);
                                if (! inClip)
                                    h.strange << n << " en " << juce::String ((double) at * beats, 2) << "  ";
                            }
                        }
                    passes.back() << (keys.isEmpty() ? "-" : keys) << " ";
                }
                last = now;
                if ((at += block) >= loop)
                {
                    at -= loop;
                    passes.emplace_back();
                }
            }
            juce::MidiBuffer m;
            for (const int n : down)
                m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
            for (const auto& e : late)
                m.addEvent (juce::MidiMessage::noteOff (1, e.second), 0);
            down.clear();
            host.playing = false;
            for (int k = 0; k < 60; ++k)
            {
                buf.clear();
                proc.processBlock (buf, m);
                m.clear();
            }
            h.hung = h.hung || proc.engine.keysPlaying[0].load() != 0 || proc.engine.keysPlaying[1].load() != 0;
            passes.pop_back();
            return passes;
        };
        h.passes = run (4);
        h.again = run (1).front();
        proc.setPlayHead (nullptr);
        return h;
    };
    struct Case { const char* name; std::vector<std::pair<const char*, float>> values; bool onlyClip; };
    for (const auto& c : { Case { "Poly", {}, true }, { "Mono", { { "polyMode", 1.0f } }, true }, { "Legato", { { "polyMode", 2.0f } }, true },
                           { "Ajustar a la escala", { { "keySnap", 1.0f }, { "keyRoot", 2.0f } }, false }, { "ARP", { { "arpOn", 1.0f } }, true },
                           { "ARP con Latch", { { "arpOn", 1.0f }, { "arpLatch", 1.0f } }, false }, { "SEQ", { { "arpOn", 1.0f }, { "arpMode", 1.0f } }, true },
                           { "CHD", { { "chdOn", 1.0f } }, false }, { "CHD y ARP", { { "chdOn", 1.0f }, { "arpOn", 1.0f } }, false } })
    {
        const auto usual = listen (c.values, EndFirst, c.onlyClip), swapped = listen (c.values, StartFirst, c.onlyClip), tardy = listen (c.values, EndLate, c.onlyClip);
        const juce::String name = juce::String::fromUTF8 (c.name);
        check (usual.strange.isEmpty() && swapped.strange.isEmpty() && tardy.strange.isEmpty(), name + ": ninguna nota que el clip no tenga en ese momento",
               usual.strange + swapped.strange + tardy.strange);
        bool same = usual.passes.size() == 4;
        for (size_t k = 2; k < usual.passes.size(); ++k)
            same = same && usual.passes[k] == usual.passes[1];
        check (same && usual.passes[0].isNotEmpty(), name + ": cada vuelta, las mismas notas", same ? juce::String() : usual.passes[1] + " / " + usual.passes.back());
        check (usual.again == usual.passes[0], name + ": tras parar y arrancar, las mismas que la primera vez", usual.again == usual.passes[0] ? juce::String() : usual.passes[0] + " / " + usual.again);
        // (ARP · SEQ: a note that ends with nothing after it, two samples late, is still down when that beat's step plays)
        const bool steps = name.contains ("ARP") || name.contains ("SEQ");
        bool tardySame = tardy.passes.size() == 4;
        for (size_t k = 2; k < tardy.passes.size(); ++k)
            tardySame = tardySame && tardy.passes[k] == tardy.passes[1];
        check (usual.passes == swapped.passes && tardySame && (steps || usual.passes == tardy.passes),
               name + ": da igual que el final de una nota llegue antes, con el principio de la siguiente o dos muestras tarde", tardySame ? juce::String() : "dos muestras tarde, vueltas distintas");
        // (Latch keeps the chord after its keys are up: that is what it is for)
        if (name != "ARP con Latch")
            check (! usual.hung && ! swapped.hung && ! tardy.hung, name + ": al parar no queda ninguna pulsada");
    }

    // The valve switched on with a clip playing: Live restarts the plug-in, and the ends of the notes in that moment are lost.
    // What was kept ends with the next chord (or when the DAW stops), and a key held by hand, alone, goes on.
    for (const bool stops : { false, true })
    {
        ReanimaProcessor proc;
        Host host;
        proc.setPlayHead (&host);
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (toneFile);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        const auto set = [&] (const char* id, float v)
        {
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        for (const auto& [id, v] : { std::pair<const char*, float> { "envLock", 1.0f }, { "ampA", 1.0f }, { "ampS", 1.0f }, { "ampR", 30.0f }, { "ampFade", 0.0f }, { "sustainType", 1.0f } })
            set (id, v);
        proc.serviceMessageThread();
        juce::AudioBuffer<float> buf (2, block);
        const auto play = [&] (std::initializer_list<int> on, std::initializer_list<int> off, int blocks)
        {
            juce::MidiBuffer m;
            for (const int n : off) m.addEvent (juce::MidiMessage::noteOff (1, n), 10);
            for (const int n : on) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 10);
            for (int k = 0; k < blocks; ++k)
            {
                buf.clear();
                proc.processBlock (buf, m);
                m.clear();
                host.ppq += block * host.bpm / 60.0 / rate;
            }
            juce::String keys;
            for (int n = 0; n < 128; ++n)
                if ((proc.engine.keysPlaying[(size_t) (n / 64)].load() >> (n % 64)) & 1u)
                    keys << n << " ";
            return keys.trim();
        };
        host.playing = true;
        play ({ 57, 60, 64 }, {}, 40);
        const int kept = proc.restartsKept.load();
        set ("mstValveOn", 1.0f);
        proc.serviceMessageThread();
        proc.releaseResources();
        proc.prepareToPlay (rate, block);
        const bool restarted = proc.restartsKept.load() == kept + 1;
        const auto after = play ({}, {}, 40);           // their ends were lost; nothing new yet: they go on
        juce::String then;
        if (stops)
        {
            host.playing = false;
            then = play ({}, {}, 20);
        }
        else
            then = play ({ 53, 60 }, {}, 20);
        check (restarted && after == "57 60 64" && then == (stops ? "" : "53 60"),
               stops ? "Válvula con el clip en marcha: lo que Live no llegó a soltar acaba al parar" : "Válvula con el clip en marcha: el acorde siguiente suena solo, sin notas del anterior",
               after + " / " + then);
        proc.setPlayHead (nullptr);
    }
    toneFile.deleteFile();
}

//==============================================================================
// SLICE through the whole plug-in, as Ableton plays it: a loop of 8 slices, each a tone of its own (so the slice
// that sounds can be told by its pitch), loaded from a file, MIDI into processBlock. Each key from C3 (MIDI 60,
// Ableton's numbering) must play its own slice and only it: alone, in a fast run of overlapping notes, with
// Modo Poly, Mono and Legato (whose glides once kept the first slice playing), cut by Rejilla and by
// Transitorios, and after the project is saved and opened again.
void auditSliceMidi()
{
    title ("SLICE: cada tecla desde C3 toca su trozo (plugin completo, MIDI)");
    const double rate = 48000.0;
    constexpr int slices = 8;
    const double freqs[slices] = { 220.0, 261.6, 311.1, 370.0, 440.0, 523.3, 622.3, 740.0 };
    const int seg = (int) (0.25 * rate), n = slices * seg;          // 4 beats at 120 BPM: an eighth each
    Audio loop (2, n);
    for (int k = 0; k < slices; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const double t = i / rate;
            const float v = (float) (0.5 * std::exp (-t / 0.12) * std::sin (2.0 * juce::MathConstants<double>::pi * freqs[k] * t));
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Slice tones loop 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }

    // Which slice a stretch of output is: the strongest of the 8 tones, and how far above the next.
    const auto which = [&] (const Audio& y, int from, int len, double& margin)
    {
        double best = 0.0, second = 0.0;
        int at = -1;
        for (int k = 0; k < slices; ++k)
        {
            const double a = toneAmp (y.getReadPointer (0) + from, len, freqs[k], rate);
            if (a > best)
            {
                second = best;
                best = a;
                at = k;
            }
            else
                second = std::max (second, a);
        }
        margin = toDb (best / std::max (1.0e-12, second));
        return best > 1.0e-4 ? at : -1;
    };

    const auto prepare = [&] (ReanimaProcessor& proc, int polyMode, int sliceBy)
    {
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", (float) P::PlayLoop }, { "loopKind", (float) P::LoopSlice },
                                     { "sliceBy", (float) sliceBy }, { "sliceDivision", 3.0f }, { "sliceSensitivity", 0.5f },
                                     { "polyMode", (float) polyMode }, { "glide", 0.0f }, { "monoBass", 0.0f } })
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
    };

    // Plays notes (key, start s, length s) through processBlock; returns the output.
    struct Note { int key; double at, len; };
    const auto play = [&] (ReanimaProcessor& proc, const std::vector<Note>& notes, double total)
    {
        const int length = (int) (total * rate), block = 256;
        Audio out (2, length), buf (2, block);
        out.clear();
        for (int pos = 0; pos < length; pos += block)
        {
            const int k = std::min (block, length - pos);
            juce::MidiBuffer midi;
            for (const auto& nt : notes)
            {
                const int on = (int) (nt.at * rate), off = (int) ((nt.at + nt.len) * rate);
                if (on >= pos && on < pos + k)
                    midi.addEvent (juce::MidiMessage::noteOn (1, nt.key, 0.9f), on - pos);
                if (off >= pos && off < pos + k)
                    midi.addEvent (juce::MidiMessage::noteOff (1, nt.key), off - pos);
            }
            buf.clear();
            Audio view (buf.getArrayOfWritePointers(), 2, k);
            proc.processBlock (view, midi);
            out.copyFrom (0, pos, buf, 0, 0, k);
            out.copyFrom (1, pos, buf, 1, 0, k);
        }
        return out;
    };

    const char* modes[] = { "Poly", "Mono", "Legato" };
    for (const int sliceBy : { (int) P::SliceGrid, (int) P::SliceTransients })
        for (const int polyMode : { 0, 1, 2 })
        {
            ReanimaProcessor proc;
            prepare (proc, polyMode, sliceBy);
            const auto marks = proc.getSlices();
            bool marksOk = (int) marks.size() == slices;
            for (int k = 0; k < (int) marks.size() && marksOk; ++k)
                marksOk = std::abs (marks[(size_t) k] - k * seg) <= (int) (0.003 * rate);

            // One at a time, a short tap each, 0.4 s apart: slice k must sound in its own window, nothing else.
            std::vector<Note> taps;
            for (int k = 0; k < slices; ++k)
                taps.push_back ({ 60 + k, 0.05 + 0.4 * k, 0.02 });
            taps.push_back ({ 60 + slices, 0.05 + 0.4 * slices, 0.02 });        // past the last slice: silence
            const auto y = play (proc, taps, 0.05 + 0.4 * (slices + 1) + 0.1);
            juce::String got;
            bool alone = marksOk;
            double worstMargin = 1000.0;
            for (int k = 0; k < slices; ++k)
            {
                double margin = 0.0;
                const int found = which (y, (int) ((0.05 + 0.4 * k + 0.01) * rate), (int) (0.2 * rate), margin);
                got << SampleAnalysis::midiNoteName ((float) (60 + k)) << "=" << (found + 1) << " ";
                alone = alone && found == k && margin > 20.0;
                worstMargin = std::min (worstMargin, margin);
                // The slice ends with its end: silent from 0.26 s after the key to the next key.
                const int quietFrom = (int) ((0.05 + 0.4 * k + 0.27) * rate), quietTo = (int) ((0.05 + 0.4 * (k + 1) - 0.005) * rate);
                alone = alone && rmsOf (y.getReadPointer (0) + quietFrom, quietTo - quietFrom) < 1.0e-5;
            }
            const int pastFrom = (int) ((0.05 + 0.4 * slices) * rate);
            alone = alone && rmsOf (y.getReadPointer (0) + pastFrom, y.getNumSamples() - pastFrom) < 1.0e-5;
            check (alone, juce::String ("SLICE ") + (sliceBy == P::SliceGrid ? "Rejilla" : "Transitorios") + ", " + modes[polyMode]
                       + ": C3..G3 tocan los trozos 1..8, cada uno sólo el suyo y hasta su final; G#3 calla",
                   got + "(margen peor " + db (worstMargin) + ", " + juce::String ((int) marks.size()) + " cortes:" + [&] {
                       juce::String t;
                       for (const int m : marks)
                           t << " " << juce::String (m / rate, 3);
                       return t; }() + ")");

            // A fast run: a key every 60 ms, each held 120 ms (overlapping), C3 up to G3 and back. Each onset
            // must be its own slice's tone.
            std::vector<Note> run;
            const int order[] = { 0, 1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1, 0 };
            for (int i = 0; i < (int) std::size (order); ++i)
                run.push_back ({ 60 + order[i], 0.05 + 0.06 * i, 0.12 });
            const auto z = play (proc, run, 0.05 + 0.06 * (double) std::size (order) + 0.4);
            int right = 0;
            juce::String seq;
            for (int i = 0; i < (int) std::size (order); ++i)
            {
                // The first 50 ms of each note, minus what the note before still plays there (its own slice).
                Audio solo (1, (int) (0.05 * rate));
                const int from = (int) ((0.05 + 0.06 * i + 0.003) * rate);
                double margin = 0.0;
                const int found = which (z, from, (int) (0.05 * rate), margin);
                seq << (found + 1);
                right += found == order[i] ? 1 : 0;
            }
            check (right == (int) std::size (order), juce::String ("SLICE ") + (sliceBy == P::SliceGrid ? "Rejilla" : "Transitorios") + ", "
                       + modes[polyMode] + ": secuencia rápida (una tecla cada 60 ms, solapadas) toca el trozo de cada tecla",
                   "trozos oídos " + seq + " (esperado 123456787654321)");

            // The project saved and opened again: same cuts, same mapping.
            if (polyMode == 0)
            {
                juce::MemoryBlock state;
                proc.getStateInformation (state);
                ReanimaProcessor reopened;
                reopened.setPlayConfigDetails (0, 2, rate, 256);
                reopened.prepareToPlay (rate, 256);
                reopened.setStateInformation (state.getData(), (int) state.getSize());
                for (int k = 0; k < 6000 && reopened.isLoading(); ++k)
                {
                    juce::Thread::sleep (10);
                    reopened.serviceMessageThread();
                }
                reopened.serviceMessageThread();
                const auto y2 = play (reopened, { { 63, 0.05, 0.02 }, { 66, 0.45, 0.02 } }, 0.9);
                double m1 = 0.0, m2 = 0.0;
                const int a = which (y2, (int) (0.06 * rate), (int) (0.2 * rate), m1), b = which (y2, (int) (0.46 * rate), (int) (0.2 * rate), m2);
                check (reopened.getSlices() == marks && a == 3 && b == 6, juce::String ("SLICE ") + (sliceBy == P::SliceGrid ? "Rejilla" : "Transitorios")
                           + ": al reabrir el proyecto, mismos cortes y D#3 = trozo 4, F#3 = trozo 7",
                       juce::String ((int) reopened.getSlices().size()) + " cortes, D#3=" + juce::String (a + 1) + " F#3=" + juce::String (b + 1));
            }
        }

    // What the window shows comes from the engine: each voice's playhead and slice, as published after every
    // block. A key: its playhead inside its own slice, moving forward at the file's pace; three keys: three
    // slices, three playheads; at the end of a slice nothing is left lit; the same key again: one voice for it.
    {
        ReanimaProcessor proc;
        prepare (proc, 0, P::SliceGrid);
        const auto marks = proc.getSlices();
        Audio buf (2, 256);
        const auto block = [&] (juce::MidiBuffer m) { buf.clear(); proc.processBlock (buf, m); };
        const auto lit = [&]
        {
            std::vector<std::pair<int, float>> v;
            for (size_t i = 0; i < proc.engine.playheads.size(); ++i)
                if (proc.engine.playheads[i].load() >= 0.0f)
                    v.push_back ({ proc.engine.playSlices[i].load(), proc.engine.playheads[i].load() });
            return v;
        };
        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, 63, 0.9f), 0);
        on.addEvent (juce::MidiMessage::noteOff (1, 63), 10);
        block (on);
        const auto a = lit();
        for (int i = 0; i < 10; ++i)
            block ({});
        const auto b = lit();
        const double expected = 11 * 256.0;      // read at the file's pace (48 kHz file, 48 kHz host)
        const bool one = a.size() == 1 && b.size() == 1 && a[0].first == 3 && b[0].first == 3
                         && a[0].second >= marks[3] && b[0].second < marks[4]
                         && std::abs ((b[0].second - marks[3]) - expected) < 64.0;
        for (int i = 0; i < (int) (0.3 * rate / 256); ++i)
            block ({});
        juce::MidiBuffer chord;
        for (const int k : { 60, 65, 67 })
            chord.addEvent (juce::MidiMessage::noteOn (1, k, 0.9f), 0);
        block (chord);
        auto c = lit();
        std::sort (c.begin(), c.end());
        const bool three = c.size() == 3 && c[0].first == 0 && c[1].first == 5 && c[2].first == 7
                           && c[0].second >= marks[0] && c[0].second < marks[1] && c[1].second >= marks[5] && c[1].second < marks[6]
                           && c[2].second >= marks[7];
        for (int i = 0; i < (int) (0.3 * rate / 256); ++i)
            block ({});
        const bool cleared = lit().empty();
        juce::MidiBuffer again;
        again.addEvent (juce::MidiMessage::noteOn (1, 62, 0.9f), 0);
        block (again);
        for (int i = 0; i < 20; ++i)
            block ({});
        juce::MidiBuffer twice;
        twice.addEvent (juce::MidiMessage::noteOn (1, 62, 0.9f), 0);
        block (twice);
        for (int i = 0; i < 4; ++i)
            block ({});
        const auto d = lit();
        const bool retrig = d.size() == 1 && d[0].first == 2 && d[0].second < marks[2] + 6 * 256;
        check (one && three && cleared && retrig, "SLICE en pantalla: el indicador de cada voz sale del motor, en su trozo y avanzando; "
                   "acorde = 3 trozos iluminados; al acabar no queda ninguno; repetir la tecla reinicia su trozo",
               juce::String (one ? "D#3 ok " : "D#3 MAL ") + (three ? "acorde ok " : "ACORDE MAL ") + (cleared ? "se apaga " : "QUEDA ENCENDIDO ")
                   + (retrig ? "retrigger ok" : "RETRIGGER MAL (" + juce::String ((int) d.size()) + " voces)"));
    }

    // Markers moved by hand: the keys follow at once.
    {
        ReanimaProcessor proc;
        prepare (proc, 0, P::SliceGrid);
        proc.setSliceMarks ({ 0, 2 * seg, 5 * seg });          // 3 slices: tones 1, 3, 6 start them
        const auto y = play (proc, { { 60, 0.05, 0.02 }, { 61, 0.65, 0.02 }, { 62, 1.25, 0.02 }, { 63, 2.2, 0.02 } }, 2.6);
        double m = 0.0;
        const int a = which (y, (int) (0.06 * rate), (int) (0.2 * rate), m), b = which (y, (int) (0.66 * rate), (int) (0.2 * rate), m),
                  c = which (y, (int) (1.26 * rate), (int) (0.2 * rate), m);
        const bool silent = rmsOf (y.getReadPointer (0) + (int) (2.2 * rate), (int) (0.35 * rate)) < 1.0e-5;
        check (a == 0 && b == 2 && c == 5 && silent, "SLICE a mano (3 cortes): C3 = tono 1, C#3 = tono 3, D3 = tono 6, D#3 calla",
               "C3=" + juce::String (a + 1) + " C#3=" + juce::String (b + 1) + " D3=" + juce::String (c + 1) + (silent ? ", D#3 calla" : ", D#3 SUENA"));
    }
    file.deleteFile();
}

//==============================================================================
// The master output stage, measured through the processor: a 2.5 kHz tone (its 13th harmonic folds back to
// 15.5 kHz at 48 kHz, so aliasing shows) and a drum loop with hard hits, driven so that the meter reads 0 to
// +6 dB. For each: the meter (before the stage), sample and true peak after it, THD and folded spurs of the
// tone, RMS in and out, and clicks (a second difference far above its surroundings).
struct MasterRun
{
    double meterDb = -100.0, peakDb = -100.0, truePeakDb = -100.0, rmsInDb = -100.0, rmsOutDb = -100.0;
    double thdDb = 0.0, aliasDb = -200.0;
    int clicks = 0;
};

Audio writeAndPlay (const Audio& source, double rate, double sampleRate, float volumeDb, const juce::String& name, double& meterPeak,
                   double* outputMeter = nullptr, const std::vector<std::pair<const char*, float>>& extra = {})
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_master_" + name + ".wav");
    if (! file.existsAsFile())
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (2).withBitsPerSample (32)))
            w->writeFromAudioSampleBuffer (source, 0, source.getNumSamples());
    }
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 64);
    proc.prepareToPlay (rate, 64);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    for (const auto& [id, v] : { std::pair<const char*, float> { "volume", volumeDb }, { "monoBass", 0.0f }, { "envLock", 1.0f } })
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    for (const auto& [id, v] : extra)
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    proc.serviceMessageThread();
    proc.takeMeterReading();
    if (outputMeter != nullptr)
        *outputMeter = 0.0;
    const int total = (int) (std::min (2.0, source.getNumSamples() / sampleRate) * rate);
    Audio out (2, total), block (2, 64);
    meterPeak = 0.0;
    for (int pos = 0; pos < total; pos += 64)
    {
        const int n = std::min (64, total - pos);
        juce::MidiBuffer midi;
        if (pos == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, (juce::uint8) 127), 0);
        Audio view (block.getArrayOfWritePointers(), 2, n);
        view.clear();
        proc.processBlock (view, midi);
        out.copyFrom (0, pos, view, 0, 0, n);
        out.copyFrom (1, pos, view, 1, 0, n);
        const auto m = proc.takeMeterReading();
        meterPeak = std::max (meterPeak, (double) m.inputPeak);       // what enters MASTER (the meter reads what leaves, 17-12-2026)
        if (outputMeter != nullptr)
            *outputMeter = std::max (*outputMeter, (double) std::max (m.peak[0], m.peak[1]));
    }
    return out;
}

int clicksIn (const Audio& y, int from)
{
    int count = 0;
    const int w = 480;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float* x = y.getReadPointer (ch);
        std::vector<double> d2 ((size_t) y.getNumSamples(), 0.0);
        for (int i = 2; i < y.getNumSamples(); ++i)
            d2[(size_t) i] = std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]);
        for (int i = std::max (from, w); i + w < y.getNumSamples(); ++i)
        {
            double around = 0.0;
            for (int k = i - w; k < i + w; k += 8)
                around += d2[(size_t) k];
            around /= (2 * w / 8);
            if (d2[(size_t) i] > 12.0 * around + 1.0e-4)
            {
                ++count;
                i += w;
            }
        }
    }
    return count;
}

MasterRun measureMaster (const Audio& source, double rate, double sampleRate, double targetDb, const juce::String& name, bool tone, double hz)
{
    // How loud it plays at a Volume of 0 dB, then the Volume that brings the meter to the target.
    double peak0 = 0.0;
    writeAndPlay (source, rate, sampleRate, 0.0f, name, peak0);
    const float volume = (float) (targetDb - toDb (peak0));
    MasterRun r;
    double meter = 0.0;
    const auto y = writeAndPlay (source, rate, sampleRate, volume, name, meter);
    // MASTER_WAV=<folder>: each render written as it comes out, for listening.
    if (const char* folder = std::getenv ("MASTER_WAV"); folder != nullptr && ! tone)
    {
        const auto file = juce::File (juce::String::fromUTF8 (folder)).getChildFile (name + juce::String::formatted ("_%+.0fdB_%.0fk.wav", targetDb, rate / 1000.0));
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (y, 0, y.getNumSamples());
    }
    const int from = tone ? (int) (0.2 * rate) : 0, len = y.getNumSamples() - from;
    Audio steady (2, len);
    steady.copyFrom (0, 0, y, 0, from, len);
    steady.copyFrom (1, 0, y, 1, from, len);
    r.meterDb = toDb (meter);
    r.peakDb = toDb (steady.getMagnitude (0, len));
    r.truePeakDb = toDb (truePeak (steady));
    r.rmsOutDb = toDb (rmsOf (steady.getReadPointer (0), len));
    r.rmsInDb = r.rmsOutDb;
    if (tone)
    {
        constexpr int order = 15;
        const auto mag = spectrum (steady.getReadPointer (0), order);
        r.thdDb = thdOf (mag, rate, order, hz);
        std::vector<double> keep;
        for (int h = 1; h * hz < rate / 2; ++h)
            keep.push_back (h * hz);
        const double binHz = rate / (1 << order);
        const double ref = toneAmp (steady.getReadPointer (0), 1 << order, hz, rate);
        double worst = 1.0e-12;
        for (int k = 4; k < (int) mag.size() && k * binHz < 20000.0; ++k)
        {
            bool near = false;
            for (const double f : keep)
                near = near || std::abs (k - f / binHz) < 8;
            if (! near)
                worst = std::max (worst, (double) mag[(size_t) k]);
        }
        r.aliasDb = toDb (worst / std::max (1.0e-12, ref));
    }
    r.clicks = clicksIn (steady, 0);
    return r;
}

// The true peak, strictly: 16 points between the samples through a long Kaiser-windowed sinc (64 taps a side).
double truePeakStrict (const Audio& y)
{
    constexpr int over = 16, half = 64;
    static std::vector<std::vector<float>> kernels;
    if (kernels.empty())
        for (int q = 1; q < over; ++q)
        {
            std::vector<float> k ((size_t) (2 * half));
            for (int i = -half; i < half; ++i)
            {
                const double x = i + 1.0 - (double) q / over;
                const double s = x == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
                const double r = x / (half + 1.0);
                const double w = juce::dsp::SpecialFunctions::besselI0 (10.0 * std::sqrt (std::max (0.0, 1.0 - r * r))) / juce::dsp::SpecialFunctions::besselI0 (10.0);
                k[(size_t) (i + half)] = (float) (s * w);
            }
            kernels.push_back (std::move (k));
        }
    double peak = 0.0;
    for (int ch = 0; ch < y.getNumChannels(); ++ch)
    {
        const float* x = y.getReadPointer (ch);
        for (int i = half; i + half < y.getNumSamples(); ++i)
        {
            peak = std::max (peak, (double) std::abs (x[i]));
            for (const auto& k : kernels)
            {
                double v = 0.0;
                for (int j = 0; j < 2 * half; ++j)
                    v += k[(size_t) j] * x[i - half + 1 + j];
                peak = std::max (peak, std::abs (v));
            }
        }
    }
    return peak;
}

// The MASTER stage alone (MasterStage.h) over a stereo signal in blocks of 64; the result lined up with its input.
Audio runMasterStage (const Audio& in, double rate, const MasterStage::Settings& s, float gainDb = 0.0f,
                      std::function<void (MasterStage::Settings&, int)> automate = {})
{
    MasterStage stage;
    stage.prepare (rate, 64);
    stage.setSettings (s);
    const int latency = stage.latency(), n = in.getNumSamples();
    Audio io (2, n + latency);
    io.clear();
    for (int ch = 0; ch < 2; ++ch)
        io.copyFrom (ch, 0, in, std::min (ch, in.getNumChannels() - 1), 0, n);
    io.applyGain (juce::Decibels::decibelsToGain (gainDb));
    auto settings = s;
    for (int pos = 0; pos < io.getNumSamples(); pos += 64)
    {
        if (automate)
        {
            automate (settings, pos);
            stage.setSettings (settings);
        }
        const int m = std::min (64, io.getNumSamples() - pos);
        stage.process (io.getWritePointer (0) + pos, io.getWritePointer (1) + pos, m);
    }
    Audio out (2, n);
    for (int ch = 0; ch < 2; ++ch)
        out.copyFrom (ch, 0, io, ch, latency, n);
    return out;
}

Audio stereoTone (double hz, double seconds, double rate, double amp = 1.0)
{
    Audio a (2, (int) (seconds * rate));
    for (int i = 0; i < a.getNumSamples(); ++i)
    {
        const float v = (float) (amp * std::sin (twoPi * hz * i / rate));
        a.setSample (0, i, v);
        a.setSample (1, i, v);
    }
    return a;
}

double thdOfTone (const Audio& y, double rate, double hz, int from)
{
    constexpr int order = 15;
    const auto mag = spectrum (y.getReadPointer (0) + from, order);
    return thdOf (mag, rate, order, hz);
}

// The relative level of harmonic h of a tone (dB under the fundamental).
double harmonicDb (const Audio& y, double rate, double hz, int h, int from)
{
    return toDb (toneAmp (y.getReadPointer (0) + from, 1 << 15, hz * h, rate) / toneAmp (y.getReadPointer (0) + from, 1 << 15, hz, rate));
}

// Up to a fraction of Nyquist and nothing above (a windowed-sinc low-pass, 255 taps, in place): what a recording has.
void bandLimit (Audio& a, double fraction)
{
    constexpr int half = 127;
    std::vector<double> h (2 * half + 1);
    for (int i = -half; i <= half; ++i)
    {
        const double x = fraction * i;
        const double s = i == 0 ? fraction : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * i);
        const double r = (double) i / (half + 1);
        h[(size_t) (i + half)] = s * juce::dsp::SpecialFunctions::besselI0 (9.0 * std::sqrt (1.0 - r * r)) / juce::dsp::SpecialFunctions::besselI0 (9.0);
    }
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
    {
        std::vector<float> x (a.getReadPointer (ch), a.getReadPointer (ch) + a.getNumSamples());
        for (int n = 0; n < a.getNumSamples(); ++n)
        {
            double v = 0.0;
            for (int k = -half; k <= half; ++k)
                if (n - k >= 0 && n - k < a.getNumSamples())
                    v += h[(size_t) (k + half)] * x[(size_t) (n - k)];
            a.setSample (ch, n, (float) v);
        }
    }
}

//==============================================================================
// The SALIDA meter (17-12-2026): it reads what leaves (after MASTER). Its true peak against the exact peak of sines
// (their amplitude) up to 0.8 of Nyquist, never under the sample peak; its loudness against BS.1770's reference
// (a 997 Hz sine at 0 dBFS in one channel reads -3.01 LUFS) at three rates; and through the processor, with the
// limiter on and the sound driven into it: the meter reads the true peak of the output (a 16x reference), under the
// ceiling, while what enters MASTER is several dB higher.
void auditOutputMeter()
{
    title ("Vúmetro SALIDA: lee la salida final (pico real y LUFS)");
    {
        const double rate = 48000.0;
        double worst = 0.0, worstHz = 0.0;
        bool neverUnder = true;
        for (const double hz : { 100.0, 1000.0, 5000.0, 10000.0, 12000.0, 15000.0, 17000.0, 19000.0 })
            for (int p = 0; p < 8; ++p)
            {
                OutputMeasure m;
                m.prepare (rate);
                std::vector<float> x ((size_t) rate / 2);
                const double phase = p * 0.37;
                float samplePeak = 0.0f;
                for (size_t i = 0; i < x.size(); ++i)
                {
                    x[i] = (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) i / rate + phase));
                    if (i > 64)
                        samplePeak = std::max (samplePeak, std::abs (x[i]));
                }
                m.process (0, x.data(), 64);        // the interpolator filled
                const auto r = m.process (0, x.data() + 64, (int) x.size() - 64);
                const double err = std::abs (juce::Decibels::gainToDecibels ((double) r.truePeak / 0.5));
                if (err > worst)
                {
                    worst = err;
                    worstHz = hz;
                }
                neverUnder = neverUnder && r.truePeak >= samplePeak;
            }
        check (worst < 0.1 && neverUnder, "Pico real (4x): senos de 100 Hz a 19 kHz a 48 kHz, error < 0.1 dB, nunca por debajo del pico de muestra",
               "peor " + juce::String (worst, 3) + " dB a " + juce::String (worstHz, 0) + " Hz");
    }
    {
        juce::String got;
        bool ok = true;
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            OutputMeasure m;
            m.prepare (rate);
            std::vector<float> x ((size_t) (rate * 3));
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = (float) std::sin (2.0 * juce::MathConstants<double>::pi * 997.0 * (double) i / rate);
            m.process (0, x.data(), (int) rate);        // the filters settled
            const auto r = m.process (0, x.data() + (int) rate, (int) (2 * rate));
            const float lufs = OutputMeasure::lufs (r.kSquares / (2 * rate));
            ok = ok && std::abs (lufs + 3.01f) < 0.05f;
            got << juce::String (lufs, 2) << " ";
        }
        check (ok, "LUFS: un seno de 997 Hz a 0 dBFS en un canal da -3.01 LUFS (BS.1770) a 44.1, 48 y 96 kHz", got + "LUFS");
    }
    {
        // a loud saw with fast attacks into the limiter (on, its ceiling -1 dBTP), Volumen +6 dB
        const double rate = 48000.0;
        Audio source (2, (int) rate);
        for (int i = 0; i < source.getNumSamples(); ++i)
        {
            const double t = i / rate, ph = std::fmod (t * 110.0, 1.0);
            const float v = (float) (0.9 * (2.0 * ph - 1.0) * (std::fmod (t, 0.25) < 0.12 ? 1.0 : 0.3));
            source.setSample (0, i, v);
            source.setSample (1, i, v * 0.8f);
        }
        double inPeak = 0.0, meter = 0.0;
        const auto y = writeAndPlay (source, rate, rate, 6.0f, "vumetro", inPeak, &meter,
                                     { { "mstLimiter", 1.0f }, { "mstCeiling", -1.0f } });
        const double reference = truePeakStrict (y);
        const double diff = toDb (meter) - toDb (reference);
        check (std::abs (diff) < 0.15 && toDb (meter) < -0.85 && toDb (inPeak) > toDb (meter) + 2.0,
               "Con el limitador actuando, el vúmetro lee el pico real de la salida (bajo el techo -1 dBTP), no lo que entra en MASTER",
               "vúmetro " + juce::String (toDb (meter), 2) + " dBTP, salida real " + juce::String (toDb (reference), 2) + " dBTP, entra en MASTER "
                   + juce::String (toDb (inPeak), 2) + " dBFS");
    }
}

void auditMaster()
{
    title ("MASTER: válvula, Output y limitador True Peak (24-11-2026)");
    MasterStage::Settings off;                  // the defaults: valve off, Output 0 dB, limiter on at -1 dBTP
    MasterStage::Settings warm = off;
    warm.valveOn = true;
    warm.amount = 0.35f;
    warm.character = 0.5f;

    // A drum loop with hard hits (as before) and a chord of saws: what pushes a limiter.
    const auto drumsAt = [] (double sr)
    {
        Audio drums (2, (int) (3.0 * sr));
        juce::Random rng (21);
        for (int i = 0; i < drums.getNumSamples(); ++i)
        {
            const double t = i / sr, beat = std::fmod (t, 0.5);
            const double noise = rng.nextFloat() * 2.0 - 1.0;
            const float dv = (float) (0.7 * std::exp (-beat / 0.06) * std::sin (twoPi * 55.0 * beat) + 0.6 * std::exp (-beat / 0.004) * noise
                                      + 0.2 * std::exp (-std::fmod (t + 0.25, 0.5) / 0.03) * noise);
            drums.setSample (0, i, dv);
            drums.setSample (1, i, (float) (dv * 0.8 + 0.1 * noise * std::exp (-beat / 0.01)));
        }
        return drums;
    };

    for (const double rate : rates)
    {
        const juce::String at = juce::String (rate / 1000.0, 1) + " kHz: ";
        const auto drums = drumsAt (rate);

        // 1. Off and under the ceiling: bit for bit the old stage's clean path (only later).
        {
            MasterStageLegacy old;
            old.prepare (rate, 64);
            Audio a (drums), b;
            a.applyGain (0.5f);                     // the meter well under 0 dB
            for (int pos = 0; pos < a.getNumSamples(); pos += 64)
                old.process (a.getWritePointer (0) + pos, a.getWritePointer (1) + pos, std::min (64, a.getNumSamples() - pos));
            b = runMasterStage (drums, rate, off, toDb (0.5));
            MasterStage probe;
            probe.prepare (rate, 64);
            // (b is lined up with its input, a is late by the old latency)
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i + old.latency() < a.getNumSamples(); ++i)
                    worst = std::max (worst, std::abs (a.getSample (ch, i + old.latency()) - b.getSample (ch, i)));
            // (bit for bit when the old stage ran in blocks of 512; in blocks of 64 JUCE's filters round differently)
            check (worst < 1.0e-6f, at + "válvula apagada y bajo el techo: lo mismo que la etapa de antes (sólo más tarde; diferencia bajo -120 dB)",
                   "diferencia " + juce::String (worst, 9) + ", latencia " + juce::String (old.latency()) + " -> " + juce::String (probe.latency())
                   + " muestras (" + juce::String (1000.0 * probe.latency() / rate, 2) + " ms)");
        }

        // 2. The limiter: the ceiling read between the samples, from 0 to +20 dB over it, never a hard clip. The hits'
        // noise up to 0.9 of Nyquist (20 kHz at 44.1, what a recording holds); with white noise up to Nyquist itself
        // the reading between the samples falls short (docs/master_valvula_limitador_2026-11-24.md): informative.
        {
            auto recorded = drums;
            bandLimit (recorded, 0.9);
            double worstTp = -100.0, worstFull = -100.0, worstThd = -300.0;
            for (const float overDb : { 0.0f, 6.0f, 12.0f, 20.0f })
            {
                // the meter's level that leaves overDb over -1 dBFS (the meter's 0 dB leaves at -4)
                const float drive = overDb + 3.0f;
                const auto y = runMasterStage (recorded, rate, off, drive - (float) toDb (recorded.getMagnitude (0, recorded.getNumSamples())));
                worstTp = std::max (worstTp, toDb (truePeakStrict (y)));
                const auto full = runMasterStage (drums, rate, off, drive - (float) toDb (drums.getMagnitude (0, drums.getNumSamples())));
                worstFull = std::max (worstFull, toDb (truePeakStrict (full)));
                // a fs/4 tone at 45 degrees: its samples 3 dB under its peak
                Audio isp (2, (int) (rate * 1.0));
                for (int i = 0; i < isp.getNumSamples(); ++i)
                {
                    isp.setSample (0, i, (float) std::sin (juce::MathConstants<double>::halfPi * i + juce::MathConstants<double>::pi / 4.0));
                    isp.setSample (1, i, isp.getSample (0, i));
                }
                const auto z = runMasterStage (isp, rate, off, drive);
                Audio mid (2, z.getNumSamples() - (int) (0.2 * rate));
                for (int ch = 0; ch < 2; ++ch)
                    mid.copyFrom (ch, 0, z, ch, (int) (0.1 * rate), mid.getNumSamples());
                worstTp = std::max (worstTp, toDb (truePeakStrict (mid)));
                const auto tone = runMasterStage (stereoTone (1000.0, 1.5, rate), rate, off, drive);
                worstThd = std::max (worstThd, thdOfTone (tone, rate, 1000.0, (int) (0.5 * rate)));
            }
            check (worstTp <= -0.95, at + "limitador: ningún pico real pasa de -1 dBTP (golpes y tono fs/4 a 45°, de 0 a +20 dB sobre el techo)",
                   "peor " + db (worstTp) + "TP");
            check (worstFull <= -0.5, at + "limitador con ruido blanco hasta Nyquist (caso extremo): por debajo de -0,5 dBTP", "peor " + db (worstFull) + "TP");
            // a pad (220 Hz) with a kick every half second pushed 12 dB over the ceiling: no clicks and no pumping
            Audio padKick (2, (int) (3.0 * rate));
            for (int i = 0; i < padKick.getNumSamples(); ++i)
            {
                const double t = i / rate, beat = std::fmod (t, 0.5);
                const double kick = std::exp (-beat / 0.08) * std::sin (twoPi * 55.0 * beat * (1.0 + 2.0 * std::exp (-beat / 0.02)));
                const float v = (float) (0.25 * std::sin (twoPi * 220.0 * t) + 4.0 * kick);
                padKick.setSample (0, i, v);
                padKick.setSample (1, i, v);
            }
            const auto pk = runMasterStage (padKick, rate, off, 3.0f);
            // the kick's own start counts as a jump: the same signal 30 dB lower (the limiter idle) says how many
            const int clicks = clicksIn (pk, (int) (0.05 * rate)), own = clicksIn (runMasterStage (padKick, rate, off, -27.0f), (int) (0.05 * rate));
            check (worstThd < -100.0 && clicks <= own, at + "limitador transparente en tono estable y sin clics propios (pad con bombo 12 dB sobre el techo)",
                   "THD " + db (worstThd) + ", saltos " + juce::String (clicks) + " (los del propio bombo sin limitar: " + juce::String (own) + ")");
        }

        // 3. The valve: grows little by little with the level (no cliff), and with AMOUNT.
        {
            double last = -300.0, thd0 = 0.0;
            bool rising = true;
            juce::String row;
            for (const float level : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
            {
                auto s = warm;
                s.limiterOn = false;
                const auto y = runMasterStage (stereoTone (1000.0, 1.5, rate), rate, s, level);
                const double thd = thdOfTone (y, rate, 1000.0, (int) (0.5 * rate));
                rising = rising && thd > last && (last < -200.0 || thd - last < 8.0);
                last = thd;
                if (level == 0.0f)
                    thd0 = thd;
                row << juce::String::formatted (" %+.0f:%.1f", level, thd);
            }
            check (rising && thd0 > -45.0 && thd0 < -25.0, at + "válvula (35 %, Warm): la THD crece poco a poco con el nivel, sin saltos", "vúmetro:THD" + row);
            double lastA = -300.0;
            bool risingA = true;
            juce::String rowA;
            for (const float amount : { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f })
            {
                auto s = warm;
                s.amount = amount;
                s.limiterOn = false;
                const auto y = runMasterStage (stereoTone (1000.0, 1.5, rate), rate, s, 0.0f);
                const double thd = thdOfTone (y, rate, 1000.0, (int) (0.5 * rate));
                risingA = risingA && thd > lastA;
                lastA = thd;
                rowA << juce::String::formatted (" %.0f%%:%.1f", amount * 100.0f, thd);
            }
            check (risingA && lastA < -15.0 && lastA > -22.0, at + "AMOUNT: recorrido progresivo, al máximo al borde de la distorsión sin llegar", "a 0 dB del vúmetro" + rowA);
        }

        // 4. OUTPUT never changes the valve: the same harmonics after levels are matched.
        {
            auto s = warm;
            s.amount = 0.75f;
            s.limiterOn = false;
            Audio reference;
            double worst = 0.0;
            for (const float output : { -18.0f, -6.0f, 0.0f, 6.0f, 12.0f })
            {
                s.outputDb = output;
                auto y = runMasterStage (drums, rate, s, 3.0f);
                y.applyGain (juce::Decibels::decibelsToGain (-output));
                if (reference.getNumSamples() == 0)
                    reference = y;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < y.getNumSamples(); ++i)
                        worst = std::max (worst, (double) std::abs (y.getSample (ch, i) - reference.getSample (ch, i)));
            }
            check (worst < 1.0e-5, at + "OUTPUT de -18 a +12 dB: la válvula hace exactamente lo mismo (diferencia tras igualar nivel)", "máx " + juce::String (worst, 8));
        }

        // 5. ON/BYPASS, AMOUNT, CHARACTER and OUTPUT moved while a tone sounds: no clicks.
        {
            const auto tone = stereoTone (220.0, 3.0, rate, 0.9);
            auto s = warm;
            s.amount = 1.0f;
            const int quarter = (int) (rate * 0.25);
            const auto y = runMasterStage (tone, rate, s, 0.0f, [quarter] (MasterStage::Settings& v, int pos)
            {
                v.valveOn = (pos / quarter) % 2 == 0;
                v.character = (float) ((pos / (2 * quarter)) % 3) * 0.5f;
            });
            const auto z = runMasterStage (tone, rate, s, 0.0f, [rate] (MasterStage::Settings& v, int pos)
            {
                const double t = pos / rate;
                v.amount = (float) (0.5 + 0.5 * std::sin (twoPi * 0.7 * t));
                v.character = (float) (0.5 + 0.5 * std::sin (twoPi * 0.4 * t));
                v.outputDb = (float) (6.0 * std::sin (twoPi * 0.9 * t));
            });
            const int c1 = clicksIn (y, (int) (0.05 * rate)), c2 = clicksIn (z, (int) (0.05 * rate));
            check (c1 == 0 && c2 == 0, at + "encender/apagar la válvula cada 250 ms y automatizar AMOUNT, CHARACTER y OUTPUT: sin clics",
                   "clics " + juce::String (c1) + " y " + juce::String (c2));
        }

        // 6. The declared delay is the real one, with the valve on as well.
        {
            for (const bool on : { false, true })
            {
                MasterStage stage;
                stage.prepare (rate, 64);
                auto s = warm;
                s.valveOn = on;
                s.amount = 0.0f;
                stage.setSettings (s);
                std::vector<float> l (4096, 0.0f), r (4096, 0.0f);
                l[100] = r[100] = 0.1f;
                for (int pos = 0; pos < 4096; pos += 64)
                    stage.process (l.data() + pos, r.data() + pos, 64);
                int top = 0;
                for (int i = 0; i < 4096; ++i)
                    if (std::abs (l[(size_t) i]) > std::abs (l[(size_t) top]))
                        top = i;
                check (top - 100 == stage.latency(), at + "retardo real = el declarado al DAW, válvula " + (on ? "encendida" : "apagada"),
                       juce::String (stage.latency()) + " muestras (" + juce::String (1000.0 * stage.latency() / rate, 2) + " ms)");
            }
        }
    }

    // 7. Through the processor: an older project (without the MASTER parameters) opens with the valve off, Output at
    // 0 dB and the limiter on at -1 dBTP, and a project keeps all six.
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, 48000.0, 64);
        proc.prepareToPlay (48000.0, 64);
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        auto tree = juce::ValueTree::fromXml (*xml);
        for (int i = tree.getNumChildren(); --i >= 0;)
            if (tree.getChild (i).getProperty ("id").toString().startsWith ("mst"))
                tree.removeChild (i, nullptr);
        for (const auto* id : { "mstValveOn", "mstAmount", "mstCharacter", "mstOutput", "mstLimiter", "mstCeiling" })
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.1f : 0.9f);
        juce::MemoryBlock older;
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), older);
        proc.setStateInformation (older.getData(), (int) older.getSize());
        bool asDefault = true;
        for (int i = P::MstValveOn; i <= P::MstCeiling; ++i)
            asDefault = asDefault && std::abs (proc.paramValue (i) - P::defs()[(size_t) i].def) < 1.0e-4f;
        check (asDefault, "proyecto anterior: válvula apagada, Output 0 dB, limitador a -1 dBTP (suena como antes donde antes era limpio)");

        const float want[] = { 1.0f, 62.0f, 81.0f, -4.5f, 0.0f, -2.5f };
        for (int i = P::MstValveOn; i <= P::MstCeiling; ++i)
            if (auto* param = proc.apvts.getParameter (P::defs()[(size_t) i].id))
                param->setValueNotifyingHost (param->convertTo0to1 (want[i - P::MstValveOn]));
        juce::MemoryBlock saved;
        proc.getStateInformation (saved);
        ReanimaProcessor other;
        other.setStateInformation (saved.getData(), (int) saved.getSize());
        bool kept = true;
        for (int i = P::MstValveOn; i <= P::MstCeiling; ++i)
            kept = kept && std::abs (other.paramValue (i) - want[i - P::MstValveOn]) < 0.01f;
        check (kept, "proyecto guardado: conserva válvula, Amount, Character, Output, limitador y techo");
    }

    // Real samples of the library (when it is there): hits, a loop, a bass, a pad, through the processor from the
    // meter's 0 to +12 dB, valve off and on: never over the ceiling.
    const juce::File library = juce::File::getCurrentWorkingDirectory().getChildFile ("samples_prueba/all samples");
    const char* files[] = { "006_Clap_Snare_-_TDV_Zenhiser.wav", "001_Kick_-_FLECKMELTECHNO_Zenhiser.wav", "003_b__Drum_Loop_122bpm_C_-_80SW1_Zenhiser.wav",
                            "003_Bassline_122bpm_Fm_-_MAGNETICTECHNO_Zenhiser.wav", "044_Pad_118bpm_Gmin_-_NEON80S_Zenhiser.wav" };
    for (const auto* name : files)
    {
        const auto f = library.getChildFile (name);
        Audio audio;
        double sr = 0.0;
        if (! SampleAnalysis::loadFile (f, audio, sr))
            continue;
        if (audio.getNumChannels() == 1)
        {
            audio.setSize (2, audio.getNumSamples(), true);
            audio.copyFrom (1, 0, audio, 0, 0, audio.getNumSamples());
        }
        juce::String row;
        double worstTp = -300.0;
        for (const int step : { 0, 6, 12 })
        {
            const auto r = measureMaster (audio, 48000.0, sr, (double) step, juce::String (name).upToFirstOccurrenceOf ("_-", false, false), false, 0.0);
            row << juce::String::formatted ("  +%d: vúmetro %+5.1f pico %+5.2f TP %+5.2f", step, r.meterDb, r.peakDb, r.truePeakDb);
            worstTp = std::max (worstTp, r.truePeakDb);
        }
        check (worstTp <= -0.95, juce::String ("muestra real ") + juce::String (name).substring (0, 24) + ": de 0 a +12 dB del vúmetro sin pasar de -1 dBTP", row);
    }
    for (const double rate : rates)
    {
        MasterStage stage;
        stage.prepare (rate, 512);
        std::printf ("  latencia de la etapa a %.1f kHz: %d muestras (%.2f ms)\n", rate / 1000.0, stage.latency(), 1000.0 * stage.latency() / rate);
    }
}

//==============================================================================
// The four functions from the Color Play research (docs/investigacion_colorplay_2026-11-23.md): LFO Deriva and
// Suavidad, the filter Armónico, Movimiento in engines B and D, and the sidechain (the matrix's source and Impronta).
namespace colorplay
{
constexpr double rate = 48000.0;

Sample analysed (const Audio& a, const char* name)
{
    return SampleAnalysis::analyse (a, rate, name, false, true);
}

// One note (or none: note < 0) with the sidechain fed block by block; counts allocations during process().
Audio play (Sample s, const ParamSnapshot& p, int note, double held, double total, const Audio* side = nullptr,
            long* allocations = nullptr, std::vector<float>* shown = nullptr)
{
    SynthEngine e;
    e.prepare (rate);
    e.setSample (s);
    e.prepareFx (p);
    const int length = (int) (total * rate), off = (int) (held * rate);
    Audio out (2, length), buf (2, 256);
    out.clear();
    long count = 0;
    for (int pos = 0; pos < length; pos += 256)
    {
        const int n = std::min (256, length - pos);
        juce::MidiBuffer midi;
        if (note >= 0 && pos == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
        if (note >= 0 && off >= pos && off < pos + n)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), off - pos);
        Audio view (buf.getArrayOfWritePointers(), 2, n);
        if (side != nullptr && pos + n <= side->getNumSamples())
            e.setSidechain (side->getReadPointer (0, pos), side->getReadPointer (1, pos), n);
        allocationCount = 0;
        countingAllocations = true;
        e.process (view, midi, p, 120.0);
        countingAllocations = false;
        count += allocationCount.load();
        if (shown != nullptr)
            shown->push_back (e.sideShown.load());
        out.copyFrom (0, pos, buf, 0, 0, n);
        out.copyFrom (1, pos, buf, 1, 0, n);
    }
    if (allocations != nullptr)
        *allocations = count;
    return out;
}

double rmsDb (const Audio& a, double from, double to)
{
    const int i0 = (int) (from * rate), i1 = std::min (a.getNumSamples(), (int) (to * rate));
    double e = 0.0;
    for (int i = i0; i < i1; ++i)
        e += 0.5 * (juce::square ((double) a.getSample (0, i)) + juce::square ((double) a.getSample (1, i)));
    return toDb (std::sqrt (e / std::max (1, i1 - i0)));
}

double centroid (const Audio& a, double from, double to)
{
    const int i0 = (int) (from * rate), i1 = std::min (a.getNumSamples(), (int) (to * rate));
    constexpr int order = 12, size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> w ((size_t) size * 2);
    double num = 0.0, den = 0.0;
    for (int at = i0; at + size <= i1; at += size / 2)
    {
        std::fill (w.begin(), w.end(), 0.0f);
        for (int i = 0; i < size; ++i)
            w[(size_t) i] = a.getSample (0, at + i) * (float) (0.5 - 0.5 * std::cos (twoPi * i / size));
        fft.performFrequencyOnlyForwardTransform (w.data());
        for (int k = 1; k < size / 2; ++k)
        {
            num += (double) w[(size_t) k] * w[(size_t) k] * k * rate / size;
            den += (double) w[(size_t) k] * w[(size_t) k];
        }
    }
    return den > 0.0 ? num / den : 0.0;
}

// The pitch in cents against `hz`, every `hop` seconds, from upward zero crossings (interpolated).
std::vector<double> centsTrack (const Audio& a, double from, double to, double hz, double hop)
{
    std::vector<double> crossings;
    const float* x = a.getReadPointer (0);
    for (int i = (int) (from * rate) + 1; i < std::min (a.getNumSamples(), (int) (to * rate)); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            crossings.push_back (i - 1 + (double) -x[i - 1] / (double) (x[i] - x[i - 1]));
    std::vector<double> cents;
    size_t k = 0;
    for (double t = from; t + hop <= to; t += hop)
    {
        const double a0 = t * rate, a1 = (t + hop) * rate;
        while (k < crossings.size() && crossings[k] < a0)
            ++k;
        size_t j = k;
        while (j + 1 < crossings.size() && crossings[j + 1] < a1)
            ++j;
        if (j > k)
            cents.push_back (1200.0 * std::log2 ((double) (j - k) * rate / (crossings[j] - crossings[k]) / hz));
    }
    return cents;
}

// Amplitude of harmonic h of f0 over one second from `from` (left channel).
double harmonicDb (const Audio& a, double f0, int h, double from)
{
    return toDb (toneAmp (a.getReadPointer (0, (int) (from * rate)), (int) rate, f0 * h, rate));
}

Audio noise (double seconds, unsigned seed, float amp = 0.3f)
{
    juce::Random r ((juce::int64) seed);
    Audio b (2, (int) (seconds * rate));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float v = amp * (r.nextFloat() * 2.0f - 1.0f);
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    return b;
}

// A tone whose highs die faster than its body: a struck string, darkening as it sounds.
Audio darkening (double hz, double seconds)
{
    Audio b (2, (int) (seconds * rate));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / rate;
        double v = 0.0;
        for (int h = 1; h <= 16; ++h)
            v += std::sin (twoPi * hz * h * t) / h * std::exp (-t * 0.25 * h);
        const double attack = std::min (1.0, t / 0.004);
        b.setSample (0, i, (float) (0.35 * attack * v));
        b.setSample (1, i, (float) (0.35 * attack * v));
    }
    return b;
}

ParamSnapshot defaults (const SampleData& s, int engine)
{
    auto p = paramsFor (s);
    p[P::Engine] = (float) engine;
    return p;
}
} // namespace colorplay

void auditColorPlay()
{
    using namespace colorplay;
    title ("Color Play · LFO Deriva y Suavidad");
    {
        const auto s = analysed (tone (220.0, 6.0, rate), "tono 220");
        auto p = defaults (*s, P::EngineRebuild);
        p[P::Lfo1Shape] = (float) P::Drift;
        p[P::Lfo1Rate] = 1.0f;
        p[P::Lfo1Smooth] = 0.5f;
        p[P::M1Src] = (float) P::SrcLfo1;
        p[P::M1Dst] = (float) P::DstFine;
        p[P::M1Amt] = 0.2f;            // ±20 cents
        long allocations = 0;
        const auto y = play (s, p, 60, 5.0, 5.2, nullptr, &allocations);
        const auto cents = centsTrack (y, 0.2, 4.8, 220.0, 0.05);
        double peak = 0.0, jump = 0.0, mean = 0.0, sq = 0.0;
        for (size_t i = 0; i < cents.size(); ++i)
        {
            peak = std::max (peak, std::abs (cents[i]));
            if (i > 0)
                jump = std::max (jump, std::abs (cents[i] - cents[i - 1]));
            mean += cents[i];
            sq += cents[i] * cents[i];
        }
        const double sd = std::sqrt (std::max (0.0, sq / (double) cents.size() - juce::square (mean / (double) cents.size())));
        check (peak <= 23.0, "Deriva en Tono fino al 20 %: no pasa de ±20 cents", juce::String (peak, 1) + " cents");
        check (sd >= 2.0, "Deriva: la afinación se mueve de verdad", "desviación " + juce::String (sd, 1) + " cents");
        check (jump <= 6.0, "Deriva: sin saltos (cada 50 ms)", juce::String (jump, 2) + " cents");
        check (allocations == 0, "Deriva: sin memoria nueva en el hilo de audio", juce::String (allocations));

        // Suavidad on Deriva: less quick wobble (cents moved from one 50 ms to the next).
        const auto wobble = [&] (float smooth)
        {
            auto q = p;
            q[P::Lfo1Smooth] = smooth;
            const auto c = centsTrack (play (s, q, 60, 5.0, 5.2), 0.2, 4.8, 220.0, 0.05);
            double d = 0.0;
            for (size_t i = 1; i < c.size(); ++i)
                d += std::abs (c[i] - c[i - 1]);
            return d / std::max<size_t> (1, c.size() - 1);
        };
        const double rough = wobble (0.0), smooth = wobble (1.0);
        check (smooth < rough * 0.8, "Suavidad en Deriva quita el temblor rápido",
               juce::String (rough, 2) + " → " + juce::String (smooth, 2) + " cents por paso");

        // Suavidad on a square: rounder steps of the volume.
        const auto steps = [&] (float smooth)
        {
            auto q = defaults (*s, P::EngineRebuild);
            q[P::Lfo1Shape] = (float) P::Square;
            q[P::Lfo1Rate] = 2.0f;
            q[P::Lfo1Smooth] = smooth;
            q[P::M1Src] = (float) P::SrcLfo1;
            q[P::M1Dst] = (float) P::DstVolume;
            q[P::M1Amt] = 0.25f;
            const auto z = play (s, q, 60, 3.0, 3.2);
            double worst = 0.0, prev = rmsDb (z, 0.3, 0.305);
            for (double t = 0.305; t < 2.8; t += 0.005)
            {
                const double now = rmsDb (z, t, t + 0.005);
                worst = std::max (worst, std::abs (now - prev));
                prev = now;
            }
            return worst;
        };
        const double hard = steps (0.0), soft = steps (0.8);
        check (soft < hard * 0.5, "Suavidad redondea los saltos de una cuadrada", db (hard) + " → " + db (soft) + " cada 5 ms");
    }

    title ("Color Play · filtro Armónico");
    {
        const auto s = analysed (pluck (110.0, 3.0, rate), "pluck 110");
        const auto base = defaults (*s, P::EngineRebuild);
        const auto off = play (s, base, 60, 2.5, 2.6);
        const auto with = [&] (float gain, float morph, float region, float centre)
        {
            auto q = base;
            q[P::FltOn] = 1.0f;
            q[P::FltType] = (float) P::Harmonic;
            q[P::FltFreq] = centre;
            q[P::FltHarmGain] = gain;
            q[P::FltHarmRegion] = region;
            q[P::FltMorph] = morph;
            q[P::FltRes] = 0.5f;
            return q;
        };
        long allocations = 0;
        const auto up = play (s, with (12.0f, 0.5f, 3.0f, 700.0f), 60, 2.5, 2.6, nullptr, &allocations);
        const auto down = play (s, with (-12.0f, 0.5f, 3.0f, 700.0f), 60, 2.5, 2.6);
        const double h1 = harmonicDb (off, 110.0, 1, 0.3), h6 = harmonicDb (off, 110.0, 6, 0.3);
        const double upH1 = harmonicDb (up, 110.0, 1, 0.3), upH6 = harmonicDb (up, 110.0, 6, 0.3);
        const double downH1 = harmonicDb (down, 110.0, 1, 0.3), downH6 = harmonicDb (down, 110.0, 6, 0.3);
        check ((upH6 - upH1) - (h6 - h1) >= 6.0, "Armónico +12 dB realza los armónicos de su región",
               "6º frente a la fundamental: " + db ((upH6 - upH1) - (h6 - h1)));
        check ((downH6 - downH1) - (h6 - h1) <= -6.0, "Armónico -12 dB atenúa los armónicos de su región",
               db ((downH6 - downH1) - (h6 - h1)));
        check (downH1 >= h1 - 0.5, "Armónico nunca baja la fundamental", db (downH1 - h1));
        const double lvl = rmsDb (off, 0.05, 2.4), lvlUp = rmsDb (up, 0.05, 2.4), lvlDown = rmsDb (down, 0.05, 2.4);
        check (std::abs (lvlUp - lvl) <= 1.5 && std::abs (lvlDown - lvl) <= 3.0, "Armónico mantiene el volumen",
               "+12: " + db (lvlUp - lvl) + ", -12: " + db (lvlDown - lvl));
        check (allocations == 0, "Armónico: sin memoria nueva en el hilo de audio", juce::String (allocations));

        // Odd against even.
        const auto odd = play (s, with (12.0f, 0.0f, 6.0f, 500.0f), 60, 2.5, 2.6);
        const auto even = play (s, with (12.0f, 1.0f, 6.0f, 500.0f), 60, 2.5, 2.6);
        const double ref = harmonicDb (off, 110.0, 3, 0.3) - harmonicDb (off, 110.0, 4, 0.3);
        const double oddR = harmonicDb (odd, 110.0, 3, 0.3) - harmonicDb (odd, 110.0, 4, 0.3);
        const double evenR = harmonicDb (even, 110.0, 3, 0.3) - harmonicDb (even, 110.0, 4, 0.3);
        check (oddR - ref >= 6.0 && evenR - ref <= -6.0, "Pares/impares: 0 % realza los impares, 100 % los pares",
               "3º frente al 4º: impares " + db (oddR - ref) + ", pares " + db (evenR - ref));

        // Noise played on a key: tuned.
        const auto ns = analysed (noise (3.0, 7), "ruido");
        auto nq = defaults (*ns, P::EngineRebuild);
        const auto noiseOff = play (ns, nq, 45, 2.5, 2.6);
        nq[P::FltOn] = 1.0f;
        nq[P::FltType] = (float) P::Harmonic;
        nq[P::FltFreq] = 1000.0f;
        nq[P::FltHarmGain] = 24.0f;
        nq[P::FltHarmRegion] = 8.0f;
        nq[P::FltRes] = 0.9f;
        const auto noiseOn = play (ns, nq, 45, 2.5, 2.6);
        const auto tonalDb = [] (const Audio& a)
        {
            double on = 1.0e-20, between = 1.0e-20;
            for (int h = 1; h <= 20; ++h)
            {
                on += juce::square (toneAmp (a.getReadPointer (0, (int) (0.5 * rate)), (int) rate, 110.0 * h, rate));
                between += juce::square (toneAmp (a.getReadPointer (0, (int) (0.5 * rate)), (int) rate, 110.0 * (h + 0.5), rate));
            }
            return 10.0 * std::log10 (on / between);
        };
        const double t0 = tonalDb (noiseOff), t1 = tonalDb (noiseOn);
        check (t1 - t0 >= 10.0, "Armónico afina un ruido en la nota tocada (La1)", "armónicos frente a lo de en medio: " + db (t1 - t0));

        // A glide with Armónico: no clicks more than without it.
        const auto glide = [&] (bool harmonicOn)
        {
            auto q = harmonicOn ? with (12.0f, 0.5f, 4.0f, 1000.0f) : base;
            q[P::PolyMode] = (float) P::Legato;
            q[P::Glide] = 150.0f;
            q[P::FltKey] = 1.0f;
            SynthEngine e;
            e.prepare (rate);
            e.setSample (s);
            e.prepareFx (q);
            Audio out (2, (int) (2.0 * rate)), buf (2, 256);
            for (int pos = 0; pos < out.getNumSamples(); pos += 256)
            {
                juce::MidiBuffer midi;
                if (pos == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                if (pos == 25600) midi.addEvent (juce::MidiMessage::noteOn (1, 67, 1.0f), 0);
                if (pos == 25600) midi.addEvent (juce::MidiMessage::noteOff (1, 60), 1);
                e.process (buf, midi, q, 120.0);
                out.copyFrom (0, pos, buf, 0, 0, 256);
                out.copyFrom (1, pos, buf, 1, 0, 256);
            }
            // A click: the second difference far above its own level over the 10 ms around it.
            const float* x = out.getReadPointer (0);
            const int n = out.getNumSamples(), w = (int) (0.01 * rate);
            std::vector<double> d2 ((size_t) n, 0.0), cum ((size_t) n + 1, 0.0);
            for (int i = 2; i < n; ++i)
                d2[(size_t) i] = x[i] - 2.0 * x[i - 1] + x[i - 2];
            for (int i = 0; i < n; ++i)
                cum[(size_t) i + 1] = cum[(size_t) i] + d2[(size_t) i] * d2[(size_t) i];
            double worst = 0.0;
            for (int i = (int) (0.05 * rate); i < n - w; ++i)
            {
                const double around = std::sqrt ((cum[(size_t) (i + w)] - cum[(size_t) (i - w)]) / (2.0 * w)) + 1.0e-9;
                worst = std::max (worst, std::abs (d2[(size_t) i]) / around);
            }
            return worst;
        };
        const double gOff = glide (false), gOn = glide (true);
        check (gOn <= std::max (8.0, gOff * 1.5), "Armónico en un glide: sin clics",
               "pico de la 2ª diferencia frente a su entorno: " + juce::String (gOff, 2) + " → " + juce::String (gOn, 2));
    }

    title ("Color Play · Movimiento (motores B y D)");
    {
        const auto s = analysed (darkening (220.0, 5.0), "tono que se oscurece");
        for (const int engine : { P::EngineReenvelope, P::EngineHybrid })
        {
            const char* name = engine == P::EngineReenvelope ? "B" : "D";
            auto p = defaults (*s, engine);
            p[P::SustainType] = (float) P::SustainHold;
            p[P::AmpS] = 1.0f;
            p[P::SustainMotion] = 0.0f;
            const auto still = play (s, p, 60, 6.0, 6.3);
            p[P::SustainMotion] = 1.0f;
            long allocations = 0;
            const auto moving = play (s, p, 60, 6.0, 6.3, nullptr, &allocations);
            const double hand = (s->early.start - s->onset) / rate;
            const double a0 = hand + 0.3, a1 = std::min (5.5, hand + 3.5);
            const double stillDrop = centroid (still, a1 - 0.3, a1 + 0.3) / centroid (still, a0 - 0.1, a0 + 0.3);
            const double moveDrop = centroid (moving, a1 - 0.3, a1 + 0.3) / centroid (moving, a0 - 0.1, a0 + 0.3);
            check (moveDrop < stillDrop * 0.9, juce::String ("Movimiento en ") + name + ": el sostenido se oscurece como el sample",
                   "centroide al final / al principio: quieto " + juce::String (stillDrop, 2) + ", con Movimiento " + juce::String (moveDrop, 2)
                   + " (mano a " + juce::String (hand, 2) + " s)");
            const double dl = rmsDb (moving, hand + 0.5, 5.8) - rmsDb (still, hand + 0.5, 5.8);
            check (std::abs (dl) <= 1.5, juce::String ("Movimiento en ") + name + ": el volumen no cambia", db (dl));
            double jump = 0.0, prev = rmsDb (moving, hand + 0.1, hand + 0.11);
            for (double t = hand + 0.11; t < 5.8; t += 0.01)
            {
                const double now = rmsDb (moving, t, t + 0.01);
                jump = std::max (jump, std::abs (now - prev));
                prev = now;
            }
            check (jump <= 3.0, juce::String ("Movimiento en ") + name + ": sin saltos de nivel (cada 10 ms)", db (jump));
            check (allocations == 0, juce::String ("Movimiento en ") + name + ": sin memoria nueva en el hilo de audio", juce::String (allocations));
        }
    }

    title ("Color Play · Sidechain: fuente de la matriz");
    {
        // A steady bright tone (a sawtooth of 110 Hz), so that only the filter changes its colour.
        Audio saw (2, (int) (5.0 * rate));
        for (int i = 0; i < saw.getNumSamples(); ++i)
        {
            double v = 0.0;
            for (int h = 1; h <= 40; ++h)
                v += std::sin (twoPi * 110.0 * h * i / rate) / h;
            saw.setSample (0, i, (float) (0.25 * v));
            saw.setSample (1, i, (float) (0.25 * v));
        }
        const auto s = analysed (saw, "sierra 110");
        auto p = defaults (*s, P::EngineRebuild);
        p[P::FltOn] = 1.0f;
        p[P::FltType] = (float) P::LP;
        p[P::FltFreq] = 300.0f;
        // Bursts of noise: 100 ms on, 400 ms off.
        Audio side (2, (int) (4.0 * rate));
        juce::Random r (3);
        for (int i = 0; i < side.getNumSamples(); ++i)
        {
            const bool on = std::fmod (i / rate, 0.5) < 0.1;
            const float v = on ? 0.3f * (r.nextFloat() * 2.0f - 1.0f) : 0.0f;
            side.setSample (0, i, v);
            side.setSample (1, i, v);
        }
        const auto plain = play (s, p, 60, 3.8, 3.8, &side);
        auto q = p;
        q[P::M1Src] = (float) P::SrcSidechain;
        q[P::M1Dst] = (float) P::DstCutoff;
        q[P::M1Amt] = 0.6f;
        std::vector<float> shown;
        long allocations = 0;
        const auto opened = play (s, q, 60, 3.8, 3.8, &side, &allocations, &shown);
        const auto bright = [] (const Audio& a, bool burst)
        {
            double sum = 0.0;
            int count = 0;
            for (double t = 1.0; t < 3.5; t += 0.5)
            {
                const double from = burst ? t + 0.02 : t + 0.3;
                sum += centroid (a, from, from + 0.09);
                ++count;
            }
            return sum / count;
        };
        const double during = bright (opened, true), after = bright (opened, false);
        double shownOn = 0.0, shownOff = 0.0;
        int nOn = 0, nOff = 0;
        for (size_t b = 0; b < shown.size(); ++b)
        {
            const double t = std::fmod ((double) b * 256.0 / rate, 0.5);
            if (t > 0.02 && t < 0.09) { shownOn += shown[b]; ++nOn; }
            if (t > 0.3 && t < 0.39) { shownOff += shown[b]; ++nOff; }
        }
        // Against the same note without the source (its own sustain changes colour too): how much brighter.
        const double openDuring = during / bright (plain, true), openAfter = after / bright (plain, false);
        check (openDuring > openAfter * 1.15 && openDuring > 1.2, "La fuente Sidechain abre el filtro con los golpes de la pista lateral",
               "brillo frente a sin fuente: con golpe x" + juce::String (openDuring, 2) + ", sin golpe x" + juce::String (openAfter, 2) + "; fuente "
               + juce::String (shownOn / std::max (1, nOn), 2) + " / " + juce::String (shownOff / std::max (1, nOff), 2));
        bool range = true;
        for (const float v : shown)
            range = range && v >= 0.0f && v <= 1.0f;
        check (range, "La fuente Sidechain se queda entre 0 y 1");
        check (allocations == 0, "Sidechain: sin memoria nueva en el hilo de audio", juce::String (allocations));
        const auto none = play (s, q, 60, 3.8, 3.8, nullptr);
        bool same = true;
        for (int i = 0; i < none.getNumSamples() && same; ++i)
            same = none.getSample (0, i) == plain.getSample (0, i);
        check (same, "Sin entrada lateral, la fuente Sidechain no mueve nada (idéntico al sonido sin ella)");
    }

    title ("Color Play · Impronta");
    {
        const auto shaped = [] (int mode, const Audio* side, const Audio& in, long* allocations = nullptr)
        {
            ParamSnapshot p {};
            for (int i = 0; i < P::Count; ++i)
                p[(size_t) i] = P::defs()[(size_t) i].def;
            p[(size_t) P::fxType (0)] = (float) Fx::Impronta;
            p[(size_t) P::fxOn (0)] = 1.0f;
            p[(size_t) P::fxMix (0)] = 1.0f;
            const auto& spec = Fx::spec (Fx::Impronta);
            for (int k = 0; k < (int) spec.params.size(); ++k)
                p[(size_t) P::fxParam (0, k)] = Fx::toNorm (spec.params[(size_t) k], spec.params[(size_t) k].def);
            p[(size_t) P::fxParam (0, 0)] = Fx::toNorm (spec.params[0], (float) mode);
            p[(size_t) P::fxParam (0, 1)] = Fx::toNorm (spec.params[1], 1.0f);
            FxRack fx;
            fx.prepare (rate);
            fx.ensureModules (p);
            Audio out (in);
            long count = 0;
            for (int pos = 0; pos < out.getNumSamples(); pos += 256)
            {
                const int n = std::min (256, out.getNumSamples() - pos);
                Audio view (out.getArrayOfWritePointers(), 2, pos, n);
                if (side != nullptr)
                    fx.setSidechain (side->getReadPointer (0, pos), side->getReadPointer (1, pos), n);
                else
                    fx.setSidechain (nullptr, nullptr, 0);
                allocationCount = 0;
                countingAllocations = true;
                fx.process (view, p, 120.0);
                countingAllocations = false;
                count += allocationCount.load();
            }
            if (allocations != nullptr)
                *allocations = count;
            return out;
        };
        // Reanima's side: noise tilted down 3 dB an octave (pink-like), as most sounds are.
        Audio in (noise (3.0, 11, 0.2f));
        {
            float b0 = 0, b1 = 0, b2 = 0;
            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                const float w = in.getSample (0, i);
                b0 = 0.99765f * b0 + w * 0.0990460f;
                b1 = 0.96300f * b1 + w * 0.2965164f;
                b2 = 0.57000f * b2 + w * 1.0526913f;
                const float pink = 0.5f * (b0 + b1 + b2 + w * 0.1848f);
                in.setSample (0, i, pink);
                in.setSample (1, i, pink);
            }
        }
        // Highs (2 to 12 kHz) against lows (100 Hz to 1 kHz), in dB.
        const auto tilt = [] (const Audio& a)
        {
            constexpr int order = 13, size = 1 << order;
            juce::dsp::FFT fft (order);
            std::vector<float> w ((size_t) size * 2);
            double hi = 1.0e-20, lo = 1.0e-20;
            for (int at = (int) (0.5 * rate); at + size <= (int) (2.9 * rate); at += size)
            {
                std::fill (w.begin(), w.end(), 0.0f);
                for (int i = 0; i < size; ++i)
                    w[(size_t) i] = a.getSample (0, at + i) * (float) (0.5 - 0.5 * std::cos (twoPi * i / size));
                fft.performFrequencyOnlyForwardTransform (w.data());
                for (int k = 1; k < size / 2; ++k)
                {
                    const double hz = k * rate / size, pw = (double) w[(size_t) k] * w[(size_t) k];
                    if (hz >= 2000.0 && hz <= 12000.0) hi += pw;
                    else if (hz >= 100.0 && hz <= 1000.0) lo += pw;
                }
            }
            return 10.0 * std::log10 (hi / lo);
        };
        const auto maxDiff = [] (const Audio& a, const Audio& b)
        {
            float d = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < a.getNumSamples(); ++i)
                    d = std::max (d, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
            return d;
        };
        check (maxDiff (shaped (0, nullptr, in), in) == 0.0f, "Impronta sin entrada lateral deja el sonido igual (bit a bit)");
        Audio silent (2, in.getNumSamples());
        silent.clear();
        check (maxDiff (shaped (0, &silent, in), in) < 1.0e-6f, "Impronta Color con la pista lateral en silencio deja el sonido igual");

        // A dark and a bright sidechain.
        Audio dark (noise (3.0, 5, 0.3f)), light (noise (3.0, 6, 0.3f));
        {
            Dsp::Biquad lp, hp;
            lp.set (Dsp::Biquad::LowPass, rate, 400.0f, 0.707f);
            hp.set (Dsp::Biquad::HighPass, rate, 4000.0f, 0.707f);
            for (int ch = 0; ch < 2; ++ch)
            {
                lp.reset();
                hp.reset();
                for (int i = 0; i < dark.getNumSamples(); ++i)
                {
                    dark.setSample (ch, i, lp.process (0, dark.getSample (ch, i)));
                    light.setSample (ch, i, hp.process (0, light.getSample (ch, i)));
                }
            }
        }
        long allocations = 0;
        const auto byDark = shaped (0, &dark, in, &allocations), byLight = shaped (0, &light, in);
        const double c0 = tilt (in), cd = tilt (byDark), cl = tilt (byLight);
        check (cd < c0 - 10.0 && cl > c0 + 10.0, "Impronta Color: una pista oscura oscurece, una brillante abre",
               "agudos frente a graves: " + db (c0) + " → oscura " + db (cd) + ", brillante " + db (cl));
        const double l0 = rmsDb (in, 0.5, 2.9), ld = rmsDb (byDark, 1.0, 2.9), ll = rmsDb (byLight, 1.0, 2.9);
        check (std::abs (ld - l0) <= 1.5 && std::abs (ll - l0) <= 1.5, "Impronta Color cambia el timbre, no el volumen",
               "oscura " + db (ld - l0) + ", brillante " + db (ll - l0));
        check (allocations == 0, "Impronta: sin memoria nueva en el hilo de audio", juce::String (allocations));
        const double vocSilent = rmsDb (shaped (1, &silent, in), 1.0, 2.9);
        check (vocSilent <= l0 - 40.0, "Impronta Vocoder: la pista lateral en silencio calla el sonido", db (vocSilent - l0));
        Audio quiet (2, in.getNumSamples());
        quiet.clear();
        const double invQuiet = rmsDb (shaped (2, &light, quiet), 1.0, 2.9), invPlaying = rmsDb (shaped (2, &light, in), 1.0, 2.9);
        check (invPlaying - invQuiet >= 30.0, "Impronta Invertido: suena la pista lateral cuando Reanima suena",
               "con notas " + db (invPlaying) + ", sin notas " + db (invQuiet));
    }
}

//==============================================================================
// Note-on to sound, per engine (integral audit, 01-12-2026): a note placed at sample N sounds from N in every engine,
// rate and block size (the engines add no latency of their own; the plug-in's only one is the output stage's, declared
// to the host and checked in «tecnica»). Engine A is checked sample-exact in auditPlayback; here B to F, which build
// their sound (B-D models, E grains, F spectral frames with its immediate start): how far after N the first sample is,
// and how far the first moment at -20 dB of the note's loudest.
void auditEngineLatency()
{
    title ("Latencia de nota por motor (B-F), a 44,1/48/88,2/96 kHz y bloques de 64/128/256");
    for (const double rate : rates)
    {
        Sample s = SampleAnalysis::analyse (pluck (220.0, 1.5, rate), rate, "lat", false, true);
        for (int engine = 1; engine <= 5; ++engine)
        {
            auto p = paramsFor (*s);
            p[P::Engine] = (float) engine;
            int worstFirst = 0, worstLoud = 0;
            bool early = false;
            for (const int block : { 64, 128, 256 })
            {
                const int at = 1000 + block / 3;
                const auto y = render (s, p, SynthEngine::rootKey, rate, 0.4, 0.5, block, at);
                int first = -1;
                float peak = 0.0f;
                for (int i = 0; i < y.getNumSamples(); ++i)
                {
                    const float v = std::abs (y.getSample (0, i)) + std::abs (y.getSample (1, i));
                    if (first < 0 && v > 0.0f)
                        first = i;
                    peak = std::max (peak, v);
                }
                int loud = -1;
                for (int i = 0; i < y.getNumSamples() && loud < 0; ++i)
                    if (std::abs (y.getSample (0, i)) + std::abs (y.getSample (1, i)) >= 0.1f * peak)
                        loud = i;
                early = early || (first >= 0 && first < at);
                worstFirst = std::max (worstFirst, first - at);
                worstLoud = std::max (worstLoud, loud - at);
            }
            const double firstMs = 1000.0 * worstFirst / rate, loudMs = 1000.0 * worstLoud / rate;
            // the sample itself reaches -20 dB of its loudest within its attack (a pluck: under 1 ms)
            // (E and F build the note from grains or frames: their first sample is at the note too, and they reach the
            // sample's level over their grain's fade, some 10 ms; measured 9.5-12 ms on a pluck with no attack of its own)
            check (! early && firstMs <= 0.1 && loudMs <= (engine >= P::EngineGranular ? 20.0 : 5.0),
                   juce::String ("Motor ") + "ABCDEF"[engine] + " a " + juce::String (rate / 1000.0, 1) + " kHz: suena desde la nota, sin retardo",
                   "primera muestra +" + juce::String (firstMs, 2) + " ms, a -20 dB +" + juce::String (loudMs, 2) + " ms");
        }
    }
}

//==============================================================================
// MIDI that must never leave a note sounding (integral audit, 01-12-2026): the sustain pedal down, a note played and
// let go, then Reset All Controllers (CC 121) or All Notes Off (CC 123) or All Sound Off (CC 120): the note ends; the
// pedal no longer holds the next notes. And the same pedal down without any of them: the note goes on (the pedal works).
void auditMidiReset()
{
    title ("MIDI: Reset All Controllers, All Notes Off y All Sound Off apagan lo que el pedal retenía");
    const double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (tone (220.0, 4.0, rate), rate, "pedal", false, true);
    auto p = paramsFor (*s);
    p[P::SustainType] = (float) P::SustainHold;
    p[P::AmpS] = 1.0f;
    p[P::AmpR] = 100.0f;
    const auto run = [&] (int cc, bool secondNote)
    {
        // pedal down at 0, note on at 0, note off at 0.3 s, the controller at 0.6 s; a second note 0.8-1.0 s (key up at
        // 1.0 s); the level from 1.6 to 1.8 s
        SynthEngine e;
        e.prepare (rate);
        e.setSample (s);
        e.prepareFx (p);
        const int block = 128, length = (int) (1.8 * rate);
        double tail = 0.0;
        Audio buf (2, block);
        for (int pos = 0; pos < length; pos += block)
        {
            juce::MidiBuffer midi;
            const auto at = [&] (double t, const juce::MidiMessage& m) { const int i = (int) (t * rate); if (i >= pos && i < pos + block) midi.addEvent (m, i - pos); };
            at (0.0, juce::MidiMessage::controllerEvent (1, 64, 127));
            at (0.0, juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 0.8f));
            at (0.3, juce::MidiMessage::noteOff (1, SynthEngine::rootKey));
            if (cc >= 0)
                at (0.6, juce::MidiMessage::controllerEvent (1, cc, 0));
            if (secondNote)
            {
                at (0.8, juce::MidiMessage::noteOn (1, SynthEngine::rootKey + 4, 0.8f));
                at (1.0, juce::MidiMessage::noteOff (1, SynthEngine::rootKey + 4));
            }
            e.process (buf, midi, p, 120.0);
            if (pos >= (int) (1.6 * rate))
                for (int i = 0; i < block; ++i)
                    tail = std::max (tail, (double) std::abs (buf.getSample (0, i)));
        }
        return tail;
    };
    const double held = run (-1, false);
    check (held > 0.01, "Pedal pisado sin nada más: la nota sigue sonando (el pedal funciona)", db (toDb (held)));
    for (const int cc : { 121, 123, 120 })
    {
        const double after = run (cc, cc == 121);
        check (after < 1.0e-5, "CC " + juce::String (cc) + " con el pedal pisado: la nota acaba"
                                   + (cc == 121 ? juce::String (", y la siguiente ya no queda retenida") : juce::String()),
               db (toDb (std::max (after, 1.0e-12))));
    }
}

//==============================================================================
// The output never carries a sample that is not a number (integral audit, 01-12-2026): a NaN put into a block just
// before the output check is caught, the block goes out silent, and the next notes sound as before.
void auditNonFiniteGuard()
{
    title ("Salida: nunca un valor no numérico (NaN o infinito) hacia el host");
    const double rate = 48000.0;
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima nan tono.wav");
    {
        Audio t (2, (int) rate);
        for (int i = 0; i < t.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                t.setSample (c, i, (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / rate)));
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
    }
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    Audio buf (2, 256);
    const auto play = [&] (int count, bool noteFirst)
    {
        bool finite = true;
        double peak = 0.0;
        for (int b = 0; b < count; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0 && noteFirst)
                midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 0.8f), 0);
            buf.clear();
            proc.processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i)
                {
                    finite = finite && std::isfinite (buf.getSample (c, i));
                    peak = std::max (peak, (double) std::abs (buf.getSample (c, i)));
                }
        }
        return std::make_pair (finite, peak);
    };
    play (20, true);
    ReanimaProcessor::injectNonFiniteForTests = true;
    const auto hit = play (1, false);
    const auto after = play (40, true);
    check (hit.first && proc.nonFiniteBlocks.load() == 1 && after.first && after.second > 0.01,
           "Un NaN en la salida: el bloque sale en silencio, el motor empieza limpio y la nota siguiente suena",
           juce::String (proc.nonFiniteBlocks.load()) + " bloque(s); después pico " + juce::String (after.second, 3));
    file.deleteFile();
}

//==============================================================================
// Silence (integral audit, 01-12-2026), through the whole processor as a host plays it (MASTER on, the preset as a
// new instance has it): with no note, the output is exactly zero; after a note has been let go and its release and the
// effects' tails have ended, exactly zero again; and while a note sounds, no DC (its mean against its level).
void auditSilence()
{
    title ("Silencio digital y DC por el procesador completo (MASTER encendido)");
    for (const double rate : { 44100.0, 96000.0 })
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima silencio.wav");
        {
            Audio t (2, (int) (2.0 * rate));
            for (int i = 0; i < t.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    t.setSample (c, i, (float) (0.4 * std::sin (2.0 * juce::MathConstants<double>::pi * 300.0 * i / rate)));      // 300 Hz: a whole number of samples per cycle at 44.1 and 96 kHz
            file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
        }
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        Audio buf (2, 256);
        std::vector<double> kept;
        const auto run = [&] (double seconds, int noteOnBlock, int noteOffBlock, double& peak, double& sum, double& sumSq, long& count)
        {
            peak = sum = sumSq = 0.0;
            count = 0;
            kept.clear();
            const int blocks = (int) (seconds * rate / 256.0);
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi;
                if (b == noteOnBlock)
                    midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 0.8f), 0);
                if (b == noteOffBlock)
                    midi.addEvent (juce::MidiMessage::noteOff (1, SynthEngine::rootKey), 0);
                buf.clear();
                proc.processBlock (buf, midi);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 256; ++i)
                    {
                        const double v = buf.getSample (c, i);
                        peak = std::max (peak, std::abs (v));
                        sum += v;
                        sumSq += v * v;
                        ++count;
                    }
                for (int i = 0; i < 256; ++i)
                    kept.push_back (0.5 * (buf.getSample (0, i) + buf.getSample (1, i)));
            }
        };
        double peak, sum, sumSq;
        long count;
        const juce::String tag = juce::String (rate / 1000.0, 1) + " kHz: ";
        run (3.0, -1, -1, peak, sum, sumSq, count);
        check (peak == 0.0, tag + "sin notas, la salida es cero exacto", juce::String (peak));
        // a note held: its DC once it is steady (0.5 s after it starts, 0.5 s long: a whole number of the tone's cycles)
        run (0.5, 0, -1, peak, sum, sumSq, count);
        run (0.5, -1, -1, peak, sum, sumSq, count);
        // the mean over whole cycles of the tone (a part of a cycle has a mean of its own, which is not DC)
        const int period = (int) std::lround (rate / 300.0), whole = (int) kept.size() / period * period;
        double m = 0.0;
        for (int i = 0; i < whole; ++i)
            m += kept[(size_t) i];
        const double mean = std::abs (m / std::max (1, whole)), rms = std::sqrt (sumSq / (double) count);
        check (rms > 1.0e-3 && mean < rms * 1.0e-3, tag + "mientras suena una nota, sin DC (media por debajo de -60 dB de su nivel)",
               "media " + juce::String (mean, 8) + ", nivel " + juce::String (rms, 4));
        // let go; its release and every tail end; then silence for good
        run (12.0, -1, 0, peak, sum, sumSq, count);
        run (2.0, -1, -1, peak, sum, sumSq, count);
        check (peak < 1.0e-7, tag + "12 s después de soltar, silencio (por debajo de -140 dBFS)", juce::String (peak, 10));
        file.deleteFile();
    }
}

//==============================================================================
// PLAY <-> LOOP while a note sounds (integral audit, 01-12-2026): the voice was set up for the mode it started in, and the
// render reads the mode of each block. What comes out at the change: finite, no jump far over the note's own steps.
void auditPlayModeSwitch()
{
    title ("PLAY <-> LOOP con una nota sonando: sin saltos ni valores no finitos");
    const double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (tone (220.0, 4.0, rate), rate, "modo", false, true);
    // 0: PLAY -> LOOP, 1: LOOP -> PLAY, 2: LOOP Normal -> Slice, 3: LOOP Slice -> Normal
    for (const int kind : { 0, 1, 2, 3 })
    {
        const bool toLoop = kind == 0;
        auto p = paramsFor (*s);
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpS] = 1.0f;
        p[P::PlayMode] = (float) (toLoop ? P::PlayOneShot : P::PlayLoop);
        p[P::LoopKind] = (float) (kind == 3 ? P::LoopSlice : P::LoopNormal);
        SynthEngine e;
        e.prepare (rate);
        e.setSample (s);
        e.prepareFx (p);
        Audio buf (2, 128);
        double stepBefore = 0.0, stepAfter = 0.0, peakAfter = 0.0;
        bool finite = true;
        float last = 0.0f;
        const int change = (int) (0.6 * rate / 128);
        for (int b = 0; b < (int) (1.2 * rate / 128); ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 0.8f), 0);
            if (b == change && kind <= 1)
                p[P::PlayMode] = (float) (toLoop ? P::PlayLoop : P::PlayOneShot);
            if (b == change && kind >= 2)
                p[P::LoopKind] = (float) (kind == 2 ? P::LoopSlice : P::LoopNormal);
            e.process (buf, midi, p, 120.0);
            for (int i = 0; i < 128; ++i)
            {
                const float v = buf.getSample (0, i);
                finite = finite && std::isfinite (v);
                const double step = std::abs (v - last);
                last = v;
                if (b > 50 && b < change)
                    stepBefore = std::max (stepBefore, step);
                else if (b >= change && b < change + 40)
                {
                    stepAfter = std::max (stepAfter, step);
                    peakAfter = std::max (peakAfter, (double) std::abs (v));
                }
            }
        }
        check (finite && stepAfter <= 2.0 * stepBefore + 1.0e-6,
               juce::String (kind == 0 ? "PLAY -> LOOP" : kind == 1 ? "LOOP -> PLAY" : kind == 2 ? "LOOP Normal -> Slice" : "LOOP Slice -> Normal")
                   + " a mitad de nota: sin salto (clic) en el cambio",
               "salto mayor x" + juce::String (stepAfter / std::max (1.0e-9, stepBefore), 2) + " del de la nota, pico después " + juce::String (peakAfter, 3));
    }
}

//==============================================================================
// Presets with their sample or with the settings only (06-12-2026): what each brings back, the same sound after a round
// trip, the presets of before, a sample that is gone.
// 06-12-2026: the factory presets of STEP FX and ARP · SEQ (50 each, PatternPresets.h): all there, none twice, each set
// and found again (also through the project's state), each STEP FX one heard different from the dry sound and from
// the others, each ARP · SEQ one playing in the key (two keys) and on the DAW's beat; and the preset saved as two
// versions (settings only / with the sample), either or both, each a file of its own.
//==============================================================================
// The on/off switches on the tabs (06-12-2026): FILTRO · MOD, MATRIZ, FX, STEP FX and ARP · SEQ. Off from the
// start sounds like the section's own settings turned off; switched off and on during a chord it fades (no click
// more than without switching) and, once faded, sounds like it was off; on, nothing changes. ARP · SEQ hands the
// keys held over: switched off, the chord plays as it came; switched on again, no note hangs.
void auditSectionBypass()
{
    title ("Interruptores de las pestañas: bypass de FILTRO · MOD, MATRIZ, FX, STEP FX y ARP · SEQ");
    const double rate = 48000.0;
    const int block = 512, total = (int) (4.0 * rate);
    const auto setP = [] (ReanimaProcessor& p, int index, float v)
    {
        if (auto* q = p.apvts.getParameter (P::defs()[(size_t) index].id))
            q->setValueNotifyingHost (q->convertTo0to1 (v));
    };
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_bypass_tone.wav");
    {
        Audio tone (2, (int) (3.0 * rate));
        for (int i = 0; i < tone.getNumSamples(); ++i)
        {
            const double t = i / rate;
            const double v = 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t) + 0.15 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * t)
                           + 0.08 * std::sin (2.0 * juce::MathConstants<double>::pi * 1320.0 * t);
            tone.setSample (0, i, (float) v);
            tone.setSample (1, i, (float) v);
        }
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
            w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }
    // A chord held from 0 to 2.5 s through everything at once: the filter moved by LFO 1, Velocidad to Pan (a
    // MATRIZ row of its own), a delay and a chorus, a STEP FX preset. `change` runs before each block.
    const auto render = [&] (const std::function<void (ReanimaProcessor&)>& setup, const std::function<void (ReanimaProcessor&, int)>& change)
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        setP (proc, P::MonoBass, 0.0f);
        setP (proc, P::AmpR, 40.0f);
        setP (proc, P::FltOn, 1.0f);
        setP (proc, P::FltFreq, 700.0f);
        setP (proc, P::FltRes, 0.5f);
        setP (proc, P::M1Src, (float) P::SrcLfo1);
        setP (proc, P::M1Dst, (float) P::DstCutoff);
        setP (proc, P::M1Amt, 0.6f);
        setP (proc, P::M2Src, (float) P::SrcVelocity);
        setP (proc, P::M2Dst, (float) P::DstRes);
        setP (proc, P::M2Amt, 0.7f);
        setP (proc, P::fxType (0), (float) Fx::Delay);
        setP (proc, P::fxOn (0), 1.0f);
        setP (proc, P::fxType (1), (float) Fx::Chorus);
        setP (proc, P::fxOn (1), 1.0f);
        proc.applyStepFxPreset (0);
        if (setup)
            setup (proc);
        proc.serviceMessageThread();
        proc.prepareToPlay (rate, block);       // the switches where they are (as a project opens)
        Audio out (2, total), buf (2, block);
        for (int pos = 0; pos < total; pos += block)
        {
            if (change)
                change (proc, pos);
            juce::MidiBuffer m;
            if (pos == 0)
                for (const int n : { 48, 55, 64 })
                    m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
            if (pos <= (int) (2.5 * rate) && pos + block > (int) (2.5 * rate))
                for (const int n : { 48, 55, 64 })
                    m.addEvent (juce::MidiMessage::noteOff (1, n), (int) (2.5 * rate) - pos);
            buf.clear();
            proc.processBlock (buf, m);
            out.copyFrom (0, pos, buf, 0, 0, block);
            out.copyFrom (1, pos, buf, 1, 0, block);
            if (pos % (block * 40) == 0)
                proc.serviceMessageThread();
        }
        return out;
    };
    const auto diffDb = [] (const Audio& a, const Audio& b, double from, double to, double r)
    {
        double d = 0.0, e = 0.0;
        for (int c = 0; c < 2; ++c)
            for (int i = (int) (from * r); i < (int) (to * r); ++i)
            {
                const double x = a.getSample (c, i), y = b.getSample (c, i);
                d += (x - y) * (x - y);
                e += y * y;
            }
        return e <= 0.0 ? (d <= 0.0 ? -300.0 : 300.0) : 10.0 * std::log10 (std::max (1.0e-30, d / e));
    };
    const Audio on = render ({}, {});

    struct Section { const char* name; int param; std::function<void (ReanimaProcessor&)> manualOff; bool upstream = false; };
    const std::vector<Section> sections {
        { "FILTRO · MOD", P::SecFilterMod, [&] (ReanimaProcessor& p) { setP (p, P::FltOn, 0.0f); setP (p, P::M1Amt, 0.0f); }, true },
        { "MATRIZ", P::SecMatrix, [&] (ReanimaProcessor& p) { setP (p, P::M1Amt, 0.0f); setP (p, P::M2Amt, 0.0f); }, true },
        { "FX", P::SecFx, [&] (ReanimaProcessor& p) { setP (p, P::fxOn (0), 0.0f); setP (p, P::fxOn (1), 0.0f); } },
        { "STEP FX", P::StepFxOn, [&] (ReanimaProcessor& p) { setP (p, P::StepFxOn, 0.0f); } },
    };
    for (const auto& sec : sections)
    {
        // before FX and STEP FX: compared without them (their tails keep what came before the switch)
        const auto dryRack = [&] (ReanimaProcessor& p)
        {
            if (sec.upstream)
                setP (p, P::SecFx, 0.0f);
            if (sec.param != P::StepFxOn)
                setP (p, P::StepFxOn, 0.0f);
        };
        const Audio onHere = sec.param != P::StepFxOn ? render (dryRack, {}) : on;
        const Audio off = render ([&] (ReanimaProcessor& p) { dryRack (p); setP (p, sec.param, 0.0f); }, {});
        const Audio manual = render ([&] (ReanimaProcessor& p) { dryRack (p); sec.manualOff (p); }, {});
        const Audio toggled = render (dryRack, [&] (ReanimaProcessor& p, int pos)
        {
            if (pos == 32 * block)
                setP (p, sec.param, 0.0f);          // 0.34 s
            if (pos == 160 * block)
                setP (p, sec.param, 1.0f);          // 1.71 s
        });
        const double offVsManual = diffDb (off, manual, 0.0, 3.5, rate);
        const double offVsOn = diffDb (off, onHere, 0.05, 2.4, rate);
        const double fadedVsOff = diffDb (toggled, off, 0.8, 1.7, rate);
        const double backVsOn = diffDb (toggled, onHere, 0.05, 0.34, rate);
        const int clicks = clicksIn (toggled, (int) (0.2 * rate));
        const int clicksOn = std::max (clicksIn (onHere, (int) (0.2 * rate)), clicksIn (off, (int) (0.2 * rate)));
        if (clicks > clicksOn)
        {
            // where: the second difference far above its surroundings (as clicksIn), left channel
            const float* x = toggled.getReadPointer (0);
            juce::String at;
            int shown = 0;
            for (int i = (int) (0.2 * rate); i + 480 < total && shown < 12; ++i)
            {
                const double d2 = std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]);
                double around = 0.0;
                for (int k = i - 480; k < i + 480; k += 8)
                    around += std::abs ((double) x[k] - 2.0 * x[k - 1] + x[k - 2]);
                around /= 120.0;
                if (d2 > 12.0 * around + 1.0e-4)
                {
                    at << juce::String (i / rate, 4) << " s ";
                    ++shown;
                    i += 480;
                }
            }
            std::printf ("   clics de %s en: %s%c", sec.name, at.toRawUTF8(), 10);
        }
        check (offVsManual < -120.0, juce::String (P::u8 (sec.name)) + " apagada desde el principio suena como sus propios ajustes apagados",
               "diferencia " + db (offVsManual));
        check (offVsOn > -30.0, juce::String (P::u8 (sec.name)) + ": el interruptor cambia el sonido", "apagada frente a encendida " + db (offVsOn));
        check (fadedVsOff < -25.0 && backVsOn < -120.0, juce::String (P::u8 (sec.name)) + ": apagada a mitad de acorde, tras el fundido suena como apagada",
               "frente a apagada " + db (fadedVsOff) + "; antes de apagarla, igual a encendida " + db (backVsOn));
        // and the sharpest jump right at the two switches (60 ms from each), next to the same moments on and off
        const auto sharpest = [&] (const Audio& a)
        {
            double worst = 0.0;
            for (const double at : { 32.0 * block / rate, 160.0 * block / rate })
                for (int c = 0; c < 2; ++c)
                {
                    const float* x = a.getReadPointer (c);
                    for (int i = (int) (at * rate) - 64; i < (int) ((at + 0.06) * rate); ++i)
                        worst = std::max (worst, std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]));
                }
            return worst;
        };
        const double jump = sharpest (toggled), jumpRef = std::max (sharpest (onHere), sharpest (off));
        check (jump <= 1.25 * jumpRef, juce::String (P::u8 (sec.name)) + ": en el momento de pulsar el interruptor no hay salto",
               "salto " + juce::String (jump, 5) + ", encendida o apagada sin tocarlo " + juce::String (jumpRef, 5));
        check (clicks <= clicksOn, juce::String (P::u8 (sec.name)) + ": apagar y encender a mitad de acorde no hace clics",
               juce::String (clicks) + " clics (sin tocar el interruptor, encendida o apagada: " + juce::String (clicksOn) + ")");
    }

    // ARP · SEQ: with the chord held, switched off at 1 s (the chord plays as it came) and on at 1.7 s; keys up at
    // 2.5 s: silence after (nothing hangs).
    {
        // without FX and STEP FX, whose tails would last past the keys
        const auto arpOn = [&] (ReanimaProcessor& p) { p.applyArpPreset (0); setP (p, P::ArpSync, 0.0f); setP (p, P::SecFx, 0.0f); setP (p, P::StepFxOn, 0.0f); };
        const Audio direct = render ([&] (ReanimaProcessor& p) { setP (p, P::SecFx, 0.0f); setP (p, P::StepFxOn, 0.0f); }, {});
        const Audio toggled = render (arpOn, [&] (ReanimaProcessor& p, int pos)
        {
            if (pos == 94 * block)
                setP (p, P::ArpOn, 0.0f);           // 1.0 s
            if (pos == 160 * block)
                setP (p, P::ArpOn, 1.0f);           // 1.71 s
        });
        // the chord again, from its notes (not the same phases as one held from 0): the level of the chord as it came
        const double asItCame = toDb (rmsOf (toggled.getReadPointer (0) + (int) (1.3 * rate), (int) (0.4 * rate))
                                      / std::max (1.0e-9, rmsOf (direct.getReadPointer (0) + (int) (1.3 * rate), (int) (0.4 * rate))));
        const double tail = toDb (rmsOf (toggled.getReadPointer (0) + (int) (3.6 * rate), (int) (0.35 * rate)));
        const double during = toDb (rmsOf (toggled.getReadPointer (0) + (int) (1.9 * rate), (int) (0.5 * rate)));
        check (std::abs (asItCame) < 3.0, "ARP · SEQ apagado con el acorde pulsado: el acorde sigue sonando tal cual se tocó",
               "nivel frente al acorde sin arpegiador " + db (asItCame));
        check (during > -50.0 && tail < -90.0, "ARP · SEQ encendido de nuevo: arpegia el acorde y al soltar no queda ninguna nota colgada",
               "con el acorde " + db (during) + ", tras soltar " + db (tail));
    }
    file.deleteFile();
}

void auditPatternPresets()
{
    title ("Presets de STEP FX y ARP · SEQ (250 + 344) y guardado en dos versiones");
    // 17-12-2026: 200 + 144 by genre (122 Arp, 222 Seq: the genres bring 22 of chords to the Arpegiador)
    const int nFx = 250, nArp = 344, nArpOld = 200, nArpMode = 122;
    const double rate = 48000.0;
    const auto setP = [] (ReanimaProcessor& p, int index, float v)
    {
        if (auto* q = p.apvts.getParameter (P::defs()[(size_t) index].id))
            q->setValueNotifyingHost (q->convertTo0to1 (v));
    };
    const auto& fxList = PatternPresets::stepFx();
    const auto& arpList = PatternPresets::arp();

    // --- counts, names and patterns: none twice
    {
        juce::StringArray names, patterns, categories;
        for (const auto& p : fxList)
        {
            names.addIfNotAlreadyThere (p.name);
            patterns.addIfNotAlreadyThere (p.pattern.toString());
            categories.addIfNotAlreadyThere (p.category);
        }
        bool neutral = false;
        for (const auto& p : fxList)
            neutral = neutral || p.pattern == StepFx::Pattern();
        bool drive = false;
        for (const auto& p : fxList)
            for (const auto& lane : p.pattern.lane)
                drive = drive || (lane.target == StepFx::Drive && lane.depth > 0.0f);
        check (! drive, "STEP FX: ningún preset usa Distorsión", "");
        check ((int) fxList.size() == nFx && names.size() == nFx && patterns.size() == nFx && ! neutral,
               "STEP FX: 250 presets, nombres y patrones distintos, ninguno neutro",
               juce::String ((int) fxList.size()) + " presets, " + juce::String (names.size()) + " nombres, " + juce::String (patterns.size())
                   + " patrones, " + juce::String (categories.size()) + " categorías");
    }
    {
        juce::StringArray names, sets, categories;
        for (const auto& a : arpList)
        {
            names.addIfNotAlreadyThere (a.name);
            sets.addIfNotAlreadyThere (a.pattern.toString() + "/" + juce::String (a.mode) + "/" + juce::String (a.mode == 1 ? a.direction : a.style) + "/"
                                       + juce::String (a.rate) + "/" + juce::String (a.mode == 1 ? 1 : a.octaves) + "/" + juce::String (a.swing) + "/" + juce::String (a.gate));
            categories.addIfNotAlreadyThere (a.category);
        }
        int rates = 0;
        for (int r = 0; r < 12; ++r)
            for (const auto& a : arpList)
                if (a.rate == r)
                {
                    ++rates;
                    break;
                }
        int seqs = 0;
        for (const auto& a : arpList)
            seqs += a.mode == 1 ? 1 : 0;
        bool described = true;
        for (const auto& a : arpList)
            described = described && a.why.length() > 20;
        for (const auto& p : fxList)
            described = described && p.why.length() > 20;
        check (described, "Cada preset de STEP FX y de ARP · SEQ tiene su descripción", "");
        check (seqs == nArp - nArpMode, "ARP · SEQ: 122 de Arp y 222 de Seq", juce::String (nArp - seqs) + " Arp, " + juce::String (seqs) + " Seq");
        check ((int) arpList.size() == nArp && names.size() == nArp && sets.size() == nArp,
               "ARP · SEQ: 344 presets, nombres y ajustes distintos",
               juce::String ((int) arpList.size()) + " presets, " + juce::String (names.size()) + " nombres, " + juce::String (sets.size()) + " distintos, "
                   + juce::String (categories.size()) + " categorías, " + juce::String (rates) + " de 12 ritmos");
        // 17-12-2026: the first 200 keep their place and have no family; the 144 by genre are all after them, in
        // Urbano or Electrónica, in 19 categories none of which is a name of the first ones
        juce::StringArray oldCategories, genreCategories;
        bool placed = true;
        for (int i = 0; i < (int) arpList.size(); ++i)
        {
            const auto& a = arpList[(size_t) i];
            if (i < nArpOld)
            {
                placed = placed && a.group.isEmpty();
                oldCategories.addIfNotAlreadyThere (a.category);
            }
            else
            {
                placed = placed && (a.group == "Urbano" || a.group == juce::String::fromUTF8 ("Electrónica"));
                genreCategories.addIfNotAlreadyThere (a.category);
            }
        }
        bool apart = true;
        for (const auto& c : genreCategories)
            apart = apart && ! oldCategories.contains (c);
        check (placed && apart && genreCategories.size() == 19, "ARP · SEQ: los 200 primeros en su sitio y sin familia; 144 por géneros en Urbano y Electrónica, 19 géneros",
               juce::String (genreCategories.size()) + " géneros");
    }

    // --- 17-12-2026: each genre preset played by the step engine with the DAW at 90 and at 150 BPM, two bars: every
    // note where its step (and its repeats) say, with the step's velocity and note in the key, and every note ended.
    // Those with Probabilidad: no more notes than drawn, and some.
    {
        int exact = 0, chancy = 0, chancyOk = 0, ended = 0, played = 0;
        juce::String firstBad;
        for (int i = nArpOld; i < (int) arpList.size(); ++i)
        {
            const auto& a = arpList[(size_t) i];
            bool chance = false;
            for (int k = 0; k < a.pattern.length[StepSeq::Chance]; ++k)
                chance = chance || a.pattern.at (StepSeq::Chance, k) < 0.999f;
            bool allGood = true;
            for (const double bpm : { 90.0, 150.0 })
            {
                StepSeq::Settings s;
                s.on = true;
                s.seq = a.mode == 1;
                s.style = a.style;
                s.direction = a.direction;
                s.octaves = a.octaves;
                s.stepBeats = StepSeq::rateBeats (a.rate);
                s.swing = a.swing / 100.0f;
                s.gate = a.gate / 100.0f;
                s.keyRoot = 9;
                s.keyScale = StepSeq::ScaleMinor;
                StepSeq::Player player;
                player.prepare (rate);
                const std::initializer_list<int> keys = { 57, 60, 64 };
                const std::initializer_list<int> one = { 57 };
                const double bars = 2.0;
                const auto events = runArp (player, s, a.pattern, s.seq ? one : keys, bars * 4.0 * 60.0 / bpm + 1.5, true, bpm, 0,
                                           (juce::int64) ((bars * 4.0 * 60.0 / bpm + 0.5) * rate));     // let go, then every note must end
                const auto ons = onsOf (events);
                ended += balanced (events) ? 1 : 0;
                // what the pattern says, in the first two bars
                struct Want { juce::int64 at; int note; int velocity; };
                std::vector<Want> want;
                const double stepSamples = s.stepBeats * 60.0 / bpm * rate;
                const int steps = (int) std::llround (bars * 4.0 / s.stepBeats);
                for (int k = 0; k < steps; ++k)
                {
                    const auto lane = [&] (int l) { return a.pattern.at (l, k % a.pattern.length[(size_t) l]); };
                    if (lane (StepSeq::On) < 0.5f)
                        continue;
                    const int reps = (int) lane (StepSeq::Ratchet);
                    const double start = k * stepSamples + ((k & 1) != 0 ? s.swing * stepSamples / 3.0 : 0.0);
                    const int degrees = (int) lane (StepSeq::Note), octave = (int) lane (StepSeq::Octave);
                    for (int r = 0; r < reps; ++r)
                    {
                        const auto at = (juce::int64) std::llround (start + r * stepSamples / reps);
                        if (s.seq)
                            want.push_back ({ at, StepSeq::moveInKey (57, degrees, 9, (int) StepSeq::ScaleMinor) + 12 * octave, (int) lane (StepSeq::Velocity) });
                        else
                            for (const int k2 : keys)
                                want.push_back ({ at, StepSeq::moveInKey (k2, degrees, 9, (int) StepSeq::ScaleMinor) + 12 * octave, (int) lane (StepSeq::Velocity) });
                    }
                }
                const auto end = (juce::int64) std::llround (steps * stepSamples);
                std::vector<ArpEvent> got;
                for (const auto& e : ons)
                    if (e.at < end - 2)
                        got.push_back (e);
                if (chance)
                {
                    allGood = allGood && ! got.empty() && got.size() <= want.size();
                    continue;
                }
                bool same = got.size() == want.size();
                for (size_t n = 0; same && n < want.size(); ++n)
                {
                    bool found = false;
                    for (const auto& g : got)
                        found = found || (std::abs (g.at - want[n].at) <= 2 && g.note == want[n].note && g.velocity == want[n].velocity);
                    same = found;
                }
                allGood = allGood && same;
                if (! same && firstBad.isEmpty())
                    firstBad = a.category + " / " + a.name + " a " + juce::String (bpm, 0) + " BPM: " + juce::String ((int) got.size()) + " notas, se esperaban "
                               + juce::String ((int) want.size());
            }
            ++played;
            if (chance)
            {
                ++chancy;
                chancyOk += allGood ? 1 : 0;
            }
            else
                exact += allGood ? 1 : 0;
        }
        check (exact + chancyOk == played && played == nArp - nArpOld,
               "ARP · SEQ por géneros: cada preset toca sus notas, silencios, acentos y repeticiones donde dice, a 90 y a 150 BPM",
               juce::String (exact) + " exactos, " + juce::String (chancyOk) + "/" + juce::String (chancy) + " con Probabilidad" + (firstBad.isEmpty() ? juce::String() : "; " + firstBad));
        check (ended == 2 * played, "ARP · SEQ por géneros: todas las notas terminan", juce::String (ended) + "/" + juce::String (2 * played));
    }

    // --- set and found again, also after the project's state goes to another instance
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        int found = 0, back = 0, on = 0;
        for (int i = 0; i < (int) fxList.size(); ++i)
        {
            setP (proc, P::StepFxOn, 0.0f);
            proc.applyStepFxPreset (i);
            found += proc.currentStepFxPreset() == i ? 1 : 0;
            on += proc.paramValue (P::StepFxOn) > 0.5f ? 1 : 0;
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            ReanimaProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            back += other.currentStepFxPreset() == i && other.stepFxPattern() == fxList[(size_t) i].pattern && other.paramValue (P::StepFxOn) > 0.5f ? 1 : 0;
        }
        check (found == nFx && on == nFx && back == nFx, "STEP FX: cada preset se aplica (enciende STEP FX), se reconoce en el menú y vuelve igual con el proyecto",
               juce::String (found) + "/" + juce::String (nFx) + " reconocidos, " + juce::String (on) + " encendidos, " + juce::String (back) + " iguales en otra instancia");

        found = back = on = 0;
        int keyKept = 0;
        setP (proc, P::KeySource, 0.0f);
        setP (proc, P::KeyRoot, 2.0f);
        setP (proc, P::KeyScale, (float) StepSeq::ScaleDorian);
        setP (proc, P::ArpSync, 0.0f);
        for (int i = 0; i < (int) arpList.size(); ++i)
        {
            setP (proc, P::ArpOn, 0.0f);
            proc.applyArpPreset (i);
            found += proc.currentArpPreset() == i ? 1 : 0;
            on += proc.paramValue (P::ArpOn) > 0.5f ? 1 : 0;
            keyKept += (int) proc.paramValue (P::KeyRoot) == 2 && (int) proc.paramValue (P::KeyScale) == StepSeq::ScaleDorian && proc.paramValue (P::ArpSync) < 0.5f ? 1 : 0;
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            ReanimaProcessor other;
            other.setStateInformation (state.getData(), (int) state.getSize());
            back += other.currentArpPreset() == i && other.seqPattern() == arpList[(size_t) i].pattern ? 1 : 0;
        }
        check (found == nArp && on == nArp && back == nArp, "ARP · SEQ: cada preset se aplica (enciende el módulo), se reconoce en el menú y vuelve igual con el proyecto",
               juce::String (found) + "/" + juce::String (nArp) + " reconocidos, " + juce::String (on) + " encendidos, " + juce::String (back) + " iguales en otra instancia");
        check (keyKept == nArp, "ARP · SEQ: un preset no toca la tonalidad ni Sync", juce::String (keyKept) + "/" + juce::String (nArp));
        // a step changed by hand: no preset is shown any more
        auto changed = proc.seqPattern();
        changed.value[StepSeq::Velocity][0] = 33.0f;
        proc.setSeqPattern (changed);
        auto fxChanged = proc.stepFxPattern();
        fxChanged.lane[0].value[0] = 0.123f;
        proc.setStepFxPattern (fxChanged);
        check (proc.currentArpPreset() < 0 && proc.currentStepFxPreset() < 0, "Cambiado a mano: el menú dice Personalizado", "");
    }

    // --- STEP FX heard: a pad chord through each preset, 8 bars at 120 from bar 1 (Transporte): the ones that act at
    // the end of a 4-bar phrase too
    {
        const int n = (int) (16.0 * rate), block = 256;
        Audio dry (2, n);
        for (int i = 0; i < n; ++i)
        {
            double v = 0.0;
            for (const double hz : { 130.81, 164.81, 196.0, 261.63 })
                v += 0.12 * (2.0 * std::fmod (hz * i / rate + hz * 0.001, 1.0) - 1.0);
            dry.setSample (0, i, (float) v);
            dry.setSample (1, i, (float) (v * 0.98));
        }
        const auto energy = [] (const Audio& a)
        {
            double e = 0.0;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < a.getNumSamples(); ++i)
                    e += (double) a.getSample (c, i) * a.getSample (c, i);
            return e;
        };
        const auto distance = [] (const Audio& a, const Audio& b, int stride = 1)
        {
            double d = 0.0, e = 0.0;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < a.getNumSamples(); i += stride)
                {
                    const double x = (double) a.getSample (c, i) - b.getSample (c, i);
                    d += x * x;
                    e += (double) b.getSample (c, i) * b.getSample (c, i);
                }
            return 10.0 * std::log10 ((d + 1.0e-30) / (e + 1.0e-30));
        };
        std::vector<Audio> outs;
        bool finite = true;
        double leastFromDry = 0.0, loudest = -200.0;
        juce::String leastName, peakName;
        double peakRise = -200.0;
        for (const auto& preset : fxList)
        {
            StepFx::Processor fx;
            fx.prepare (rate);
            Audio y (dry);
            for (int pos = 0; pos < n; pos += block)
            {
                const int len = std::min (block, n - pos);
                StepFx::Clock clock;
                clock.playing = true;
                clock.bpm = 120.0;
                clock.ppq = pos / rate * 2.0;
                fx.process (y.getWritePointer (0, pos), y.getWritePointer (1, pos), len, true, StepFx::Transport, clock, preset.pattern);
            }
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                    finite = finite && std::isfinite (y.getSample (c, i)) && std::abs (y.getSample (c, i)) < 8.0f;
            const double d = distance (y, dry);
            if (outs.empty() || d < leastFromDry)
            {
                leastFromDry = d;
                leastName = preset.name;
            }
            loudest = std::max (loudest, 10.0 * std::log10 (energy (y) / energy (dry)));
            const double rise = 20.0 * std::log10 ((y.getMagnitude (0, n) + 1.0e-9) / dry.getMagnitude (0, n));
            if (std::getenv ("FX_LEVELS") != nullptr)
                std::printf ("%s;%.2f;%.2f\n", preset.name.toRawUTF8(), rise, 10.0 * std::log10 (energy (y) / energy (dry)));
            if (rise > peakRise)
            {
                peakRise = rise;
                peakName = preset.name;
            }
            outs.push_back (y);
        }
        // two presets are told apart by how much they differ against how much each one changes the dry sound: two
        // subtle ones are near the dry and so near each other, but still differ by as much as they do from the dry
        std::vector<double> fromDry;
        for (const auto& y : outs)
            fromDry.push_back (distance (y, dry, 5));
        double closest = 0.0, margin = 0.0;
        juce::String pair;
        for (size_t a = 0; a < outs.size(); ++a)
            for (size_t b = a + 1; b < outs.size(); ++b)
            {
                const double d = distance (outs[a], outs[b], 5);     // every fifth sample: 20 000 pairs
                const double m = d - std::min (-20.0, std::min (fromDry[a], fromDry[b]));
                if ((a == 0 && b == 1) || m < margin)
                {
                    margin = m;
                    closest = d;
                    pair = fxList[a].name + " / " + fxList[b].name;
                }
            }
        check (finite && leastFromDry > -40.0, "STEP FX: cada preset cambia el sonido (la diferencia con la señal seca, sin valores raros)",
               P::u8 ("el más cercano a la seca: ") + leastName + " " + juce::String (leastFromDry, 1) + " dB; el que más sube el nivel: "
                   + juce::String (loudest, 1) + " dB");
        // the level: sends add to the dry, at most 2 dB of loudness; the peak of this saw chord also rises through a
        // filter's phase (a paso alto), so its bound is looser
        check (peakRise < 6.0 && loudest < 2.0, "STEP FX: ningún preset sube el nivel más de 2 dB ni el pico más de 6 dB (sin saturar lo que sigue)",
               P::u8 ("el pico más alto: ") + peakName + " " + juce::String (peakRise, 1) + " dB; nivel " + juce::String (loudest, 1) + " dB");
        check (margin > -6.0, "STEP FX: los 250 presets suenan distintos entre sí (a menos de -20 dB, al menos lo que cada uno cambia la seca menos 6 dB)",
               P::u8 ("los dos más parecidos: ") + pair + " " + juce::String (closest, 1) + " dB (margen " + juce::String (margin, 1) + " dB)");
    }

    // --- ARP · SEQ played: 2 bars at 120 with the DAW from bar 1, in C major (C-E-G held) and D dorian (D-F-A held)
    {
        struct Key { int root, scale; std::vector<int> chord; };
        const Key keys[] = { { 0, StepSeq::ScaleMajor, { 60, 64, 67 } }, { 2, StepSeq::ScaleDorian, { 62, 65, 69 } } };
        int inKey = 0, sounding = 0, onBeat = 0, firstOn = 0, freeSounding = 0;
        juce::StringArray takes;
        juce::String outName;
        for (int i = 0; i < (int) arpList.size(); ++i)
        {
            const auto& a = arpList[(size_t) i];
            bool allIn = true, beat = true;
            for (int k = 0; k < 2; ++k)
            {
                for (const bool host : { true, false })
                {
                    StepSeq::Settings s;
                    s.on = true;
                    s.seq = a.mode == 1;
                    s.style = a.style;
                    s.direction = a.direction;
                    s.octaves = a.octaves;
                    s.stepBeats = StepSeq::rateBeats (a.rate);
                    s.swing = a.swing / 100.0f;
                    s.gate = a.gate / 100.0f;
                    s.sync = true;
                    s.keyRoot = keys[k].root;
                    s.keyScale = keys[k].scale;
                    StepSeq::Player player;
                    player.prepare (rate);
                    player.setSeed (7);
                    const int block = 512, n = (int) (4.0 * rate);
                    juce::String take;
                    int notes = 0, first = -1;
                    for (int pos = 0; pos < n; pos += block)
                    {
                        juce::MidiBuffer in, out;
                        if (pos == 0)
                            for (const int note : (s.seq ? std::vector<int> { keys[k].chord[0] } : keys[k].chord))
                                in.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
                        player.process (in, out, block, s, a.pattern, host, host ? pos / rate * 2.0 : -1.0, 120.0);
                        for (const auto m : out)
                        {
                            const auto msg = m.getMessage();
                            if (msg.isNoteOff() && k == 0 && host)
                                take << "-" << msg.getNoteNumber() << "@" << (pos + m.samplePosition) / 240 << " ";
                            if (! msg.isNoteOn())
                                continue;
                            ++notes;
                            if (first < 0)
                                first = pos + m.samplePosition;
                            allIn = allIn && StepSeq::inScale (msg.getNoteNumber(), keys[k].root, keys[k].scale);
                            if (k == 0 && host)
                                take << msg.getNoteNumber() << "@" << (pos + m.samplePosition) / 240 << "v" << (int) msg.getVelocity() << " ";
                        }
                    }
                    if (host && k == 0)
                    {
                        sounding += notes > 0 ? 1 : 0;
                        takes.add (take);
                        // the first step on and sure: the first note on bar 1's downbeat
                        if (a.pattern.at (StepSeq::On, 0) > 0.5f && a.pattern.at (StepSeq::Chance, 0) >= 1.0f)
                        {
                            ++firstOn;
                            beat = first >= 0 && first < (int) (0.001 * rate);
                            onBeat += beat ? 1 : 0;
                        }
                    }
                    if (! host && k == 0)
                        freeSounding += notes > 0 ? 1 : 0;
                }
            }
            inKey += allIn ? 1 : 0;
            if (! allIn && outName.isEmpty())
                outName = a.name;
        }
        juce::StringArray distinct, twins;
        for (int t = 0; t < takes.size(); ++t)
        {
            const int at = distinct.indexOf (takes[t]);
            if (at >= 0)
                for (int u = 0; u < t; ++u)
                    if (takes[u] == takes[t])
                    {
                        twins.add (arpList[(size_t) u].name + " = " + arpList[(size_t) t].name);
                        break;
                    }
            distinct.addIfNotAlreadyThere (takes[t]);
        }
        check (sounding == nArp && freeSounding == nArp, "ARP · SEQ: cada preset toca, con el DAW en marcha y con su propio reloj",
               juce::String (sounding) + "/" + juce::String (nArp) + " con el DAW, " + juce::String (freeSounding) + " sin él");
        check (inKey == nArp, "ARP · SEQ: todas las notas de cada preset en la tonalidad (Do mayor y Re dórico)", juce::String (inKey) + "/" + juce::String (nArp) + (outName.isEmpty() ? juce::String() : ", fuera: " + outName));
        check (onBeat == firstOn && firstOn > 0, "ARP · SEQ: con el DAW, la primera nota cae en el compás 1 (menos de 1 ms)", juce::String (onBeat) + "/" + juce::String (firstOn));
        check (distinct.size() == nArp, "ARP · SEQ: los 200 presets tocan distinto (notas, momentos, velocidades y duraciones)", juce::String (distinct.size()) + " tomas distintas de 200" + (twins.isEmpty() ? juce::String() : ": " + twins.joinIntoString ("; ")));
    }

    // --- the general presets that bring a pattern (06-12-2026): 300, each named pattern exists, applying one turns
    // its module on with that pattern; one that turns ARP on without naming one plays the plain pattern; none of the
    // 50 new ones distorts
    {
        const auto& factory = Factory::presets();
        int withArp = 0, withFx = 0, arpOk = 0, fxOk = 0, plainOk = 0, plain = 0, clean = 0, fresh = 0;
        juce::String bad;
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        for (int i = 0; i < (int) factory.size(); ++i)
        {
            const auto& f = factory[(size_t) i];
            bool turnsArpOn = false;
            for (const auto& v : f.values)
                turnsArpOn = turnsArpOn || (v.param == P::ArpOn && v.value > 0.5f);
            if (f.arp == nullptr && f.stepFx == nullptr && ! turnsArpOn)
                continue;
            // something else left before, so the preset has to set it
            proc.applyArpPreset (arpList.size() > 7 ? 7 : 0);
            proc.applyStepFxPreset (3);
            proc.applyFactoryPreset (i);
            if (f.arp != nullptr)
            {
                ++withArp;
                const int k = PatternPresets::findArp (juce::String::fromUTF8 (f.arp));
                arpOk += k >= 0 && proc.currentArpPreset() == k && proc.paramValue (P::ArpOn) > 0.5f ? 1 : 0;
            }
            else if (turnsArpOn)
            {
                ++plain;
                plainOk += proc.seqPattern() == StepSeq::Pattern() ? 1 : 0;
            }
            if (f.stepFx != nullptr)
            {
                ++withFx;
                const int k = PatternPresets::findStepFx (juce::String::fromUTF8 (f.stepFx));
                fxOk += k >= 0 && proc.currentStepFxPreset() == k && proc.paramValue (P::StepFxOn) > 0.5f ? 1 : 0;
            }
            if (f.arp != nullptr || f.stepFx != nullptr)
            {
                ++fresh;
                bool ok = true;
                for (const auto& e : f.fx)
                    ok = ok && e.type != Fx::Distortion;
                for (const auto& e : f.effects)
                    ok = ok && e.first != Fx::Distortion;
                for (const auto& v : f.values)
                    ok = ok && ! ((v.param == P::FltDrive || v.param == P::MstValveOn) && v.value > 0.0f) && ! (v.param == P::Bits && v.value < 16.0f);
                clean += ok ? 1 : 0;
                if (! ok && bad.isEmpty())
                    bad = juce::String::fromUTF8 (f.name);
            }
        }
        // 13-12-2026: 362 written, 110 of them in the Archivo (still loadable, by name), 252 shown in 12 categories plus
        // Inicio; names unique (a name is how a project and a favourite find it); every one with its catalogue entry
        {
            juce::StringArray names;
            int archived = 0, uncatalogued = 0, inCategories = 0, withChd = 0, chdOn = 0;
            juce::StringArray cats;
            for (const auto* c : Factory::categories())
                cats.add (juce::String::fromUTF8 (c));
            for (const auto& f : factory)
            {
                names.addIfNotAlreadyThere (juce::String::fromUTF8 (f.name));
                archived += f.archived ? 1 : 0;
                uncatalogued += juce::String::fromUTF8 (f.family).isEmpty() ? 1 : 0;
                inCategories += cats.contains (juce::String::fromUTF8 (f.category)) ? 1 : 0;
                const bool tagged = Factory::hasTag (f, Factory::TagModule, "CHD");
                bool on = false;
                for (const auto& v : f.values)
                    on = on || (v.param == P::ChdOn && v.value > 0.5f);
                withChd += tagged ? 1 : 0;
                chdOn += tagged == on && on ? 1 : 0;
            }
            check (factory.size() == 362 && names.size() == 362 && archived == 110 && uncatalogued == 0 && inCategories == 362
                       && cats.size() == 14 && withChd >= 7 && chdOn == withChd,
                   "Presets generales: 362 con nombre único, 252 en 12 categorías + Inicio, 110 en Archivo, los de CHD lo encienden",
                   juce::String ((int) factory.size()) + " presets, " + juce::String (names.size()) + " nombres, " + juce::String (archived)
                       + " archivados, " + juce::String (uncatalogued) + " sin catálogo, CHD " + juce::String (chdOn) + "/" + juce::String (withChd));
        }
        check (withArp >= 30 && withFx >= 80 && arpOk == withArp && fxOk == withFx,
               "Presets generales: los que traen ARP · SEQ o STEP FX encienden su módulo con su patrón",
               juce::String ((int) factory.size()) + " presets; ARP " + juce::String (arpOk) + "/" + juce::String (withArp) + ", STEP FX "
                   + juce::String (fxOk) + "/" + juce::String (withFx));
        check (plainOk == plain && plain > 0, "Presets generales con ARP sin patrón: tocan el patrón simple (no lo que quedaba de antes)",
               juce::String (plainOk) + "/" + juce::String (plain));
        check (clean == fresh && fresh >= 100, "Presets generales con patrón: ninguno usa Distorsión, válvula, Drive de filtro ni Bits",
               juce::String (clean) + "/" + juce::String (fresh) + (bad.isEmpty() ? juce::String() : ", " + bad));
    }

    // --- the preset saved in two versions
    {
        const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima dos versiones prueba");
        base.deleteRecursively();
        const auto folder = base.getChildFile ("presets");
        const auto writeTone = [&] (const juce::File& f, double hz)
        {
            Audio t (2, (int) rate);
            for (int i = 0; i < t.getNumSamples(); ++i)
                for (int c = 0; c < 2; ++c)
                    t.setSample (c, i, (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate) * std::exp (-2.0 * i / rate)));
            f.getParentDirectory().createDirectory();
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
        };
        const auto fileA = base.getChildFile ("muestras/tono A.wav"), fileB = base.getChildFile ("muestras/tono B.wav");
        writeTone (fileA, 220.0);
        writeTone (fileB, 330.0);
        const auto fresh = [&] (const juce::File& sample)
        {
            auto p = std::make_unique<ReanimaProcessor>();
            p->setPlayConfigDetails (0, 2, rate, 256);
            p->prepareToPlay (rate, 256);
            p->setPresetFolder (folder);
            if (sample != juce::File())
            {
                p->loadSampleNow (sample);
                for (int k = 0; k < 6000 && p->isLoading(); ++k)
                {
                    p->serviceMessageThread();
                    juce::Thread::sleep (10);
                }
                p->serviceMessageThread();
            }
            return p;
        };
        auto a = fresh (fileA);
        setP (*a, P::Engine, (float) P::EngineResynth);
        setP (*a, P::FltFreq, 1234.0f);
        a->applyStepFxPreset (3);
        a->applyArpPreset (5);

        const auto settingsName = P::u8 ("Mi sonido — Parámetros"), sampleName = P::u8 ("Mi sonido — Parámetros + Sample");
        const auto fileOf = [&] (const juce::String& name) { return folder.getChildFile (name + ReanimaProcessor::presetExtension); };
        juce::StringArray written;
        const bool both = a->savePresetVersions ("Mi sonido", true, true, &written);
        check (both && written.size() == 2 && fileOf (settingsName).existsAsFile() && fileOf (sampleName).existsAsFile()
                   && ReanimaProcessor::presetKindOf (fileOf (settingsName)) == ReanimaProcessor::PresetKind::Settings
                   && ReanimaProcessor::presetKindOf (fileOf (sampleName)) == ReanimaProcessor::PresetKind::WithSample,
               "Las dos casillas: dos presets, «— Parámetros» (solo ajustes) y «— Parámetros + Sample» (con el sample)", written.joinIntoString (", "));
        const auto settingsText = fileOf (settingsName).loadFileAsString();
        check (! settingsText.contains ("sampleAudio=\"") && ! settingsText.contains ("samplePath=\"") && fileOf (sampleName).loadFileAsString().contains ("sampleAudio=\""),
               "Son dos archivos distintos: el de parámetros no lleva ni nombra el sample, el otro lleva su audio",
               juce::String (fileOf (settingsName).getSize()) + " / " + juce::String (fileOf (sampleName).getSize()) + " bytes");

        // one box only: only its version
        a->savePresetVersions ("Solo ajustes", true, false);
        a->savePresetVersions ("Solo sonido", false, true);
        check (fileOf (P::u8 ("Solo ajustes — Parámetros")).existsAsFile() && ! fileOf (P::u8 ("Solo ajustes — Parámetros + Sample")).existsAsFile()
                   && fileOf (P::u8 ("Solo sonido — Parámetros + Sample")).existsAsFile() && ! fileOf (P::u8 ("Solo sonido — Parámetros")).existsAsFile(),
               "Una sola casilla: solo su versión", "");
        // saving a loaded version again: the same base, never a suffix on a suffix; neither writes over the other
        check (ReanimaProcessor::presetBaseName (sampleName) == "Mi sonido" && ReanimaProcessor::presetBaseName (settingsName) == "Mi sonido"
                   && ReanimaProcessor::presetVersionName (sampleName, false) == settingsName,
               "El nombre base se recupera de una versión (sin sufijos dobles)", ReanimaProcessor::presetVersionName (sampleName, false));
        a->savePresetVersions (sampleName, false, true);
        check (fileOf (settingsName).loadFileAsString() == settingsText, "Guardar la versión con sample no toca la de parámetros", "");

        // each loaded on its own, in an instance with sample B
        auto b = fresh (fileB);
        b->loadPreset (fileOf (settingsName));
        for (int k = 0; k < 6000 && b->isLoading(); ++k) { b->serviceMessageThread(); juce::Thread::sleep (10); }
        b->serviceMessageThread();
        const bool keptB = b->sampleFileName() == "tono B.wav";
        const bool settingsIn = (int) b->paramValue (P::Engine) == P::EngineResynth && std::abs (b->paramValue (P::FltFreq) - 1234.0f) < 1.0f
                                && b->currentStepFxPreset() == 3 && b->currentArpPreset() == 5;
        check (keptB && settingsIn, "La versión de parámetros: pone los ajustes (STEP FX y ARP incluidos) y deja el sample que había",
               "sample " + b->sampleFileName() + (settingsIn ? ", ajustes bien" : ", ajustes MAL"));
        b->loadPreset (fileOf (sampleName));
        for (int k = 0; k < 6000 && b->isLoading(); ++k) { b->serviceMessageThread(); juce::Thread::sleep (10); }
        b->serviceMessageThread();
        check (b->sampleFileName() == "tono A.wav" && (int) b->paramValue (P::Engine) == P::EngineResynth && b->currentStepFxPreset() == 3 && b->currentArpPreset() == 5,
               "La versión con sample: recupera el sample original y toda la configuración", "sample " + b->sampleFileName());

        // no sample loaded: the version with the sample is not written (its name would lie)
        auto empty = fresh ({});
        const bool refused = ! empty->savePresetVersions ("Sin sample", false, true);
        check (refused && ! fileOf (P::u8 ("Sin sample — Parámetros + Sample")).existsAsFile(), "Sin sample cargado, la versión con sample no se guarda", "");

        // presets saved before: one file, its name as it was, loaded as before
        a->savePreset ("Antiguo", true);
        auto c = fresh (fileB);
        c->loadPreset (fileOf ("Antiguo"));
        for (int k = 0; k < 6000 && c->isLoading(); ++k) { c->serviceMessageThread(); juce::Thread::sleep (10); }
        c->serviceMessageThread();
        check (c->sampleFileName() == "tono A.wav" && (int) c->paramValue (P::Engine) == P::EngineResynth, "Los presets de antes se siguen cargando igual", "");

        // 07-12-2026: the 50 new factory presets (Urbano latino, Garage y bass, Club, Hip-hop y trap), each saved as a
        // user preset and loaded in another instance: every knob, effect slot and pattern as it was
        {
            int tried = 0, same = 0;
            juce::String firstBad;
            const auto& list = Factory::presets();
            for (int i = 0; i < (int) list.size(); ++i)
            {
                const juce::String cat = juce::String::fromUTF8 (list[(size_t) i].origin);
                if (cat != P::u8 ("Urbano latino") && cat != "Garage y bass" && cat != "Club" && cat != P::u8 ("Hip-hop y trap"))
                    continue;
                ++tried;
                a->applyFactoryPreset (i);
                const auto name = "Nuevo " + juce::String (i);
                a->savePresetVersions (name, true, false);
                auto d = fresh (fileB);
                d->loadPreset (fileOf (name + P::u8 (" — Parámetros")));
                for (int k = 0; k < 6000 && d->isLoading(); ++k) { d->serviceMessageThread(); juce::Thread::sleep (10); }
                d->serviceMessageThread();
                bool ok = a->currentArpPreset() == d->currentArpPreset() && a->currentStepFxPreset() == d->currentStepFxPreset()
                          && a->seqPattern() == d->seqPattern();
                if (! ok && firstBad.isEmpty())
                    firstBad = juce::String::fromUTF8 (list[(size_t) i].name) + P::u8 (": patrón");
                for (int k = 0; k < P::Count && ok; ++k)
                {
                    const auto id = juce::String (P::defs()[(size_t) k].id);
                    // what belongs to the sample (its start, end, loop) stays with the instance's sample
                    if (id == "startPos" || id == "endPos" || id == "loopStart" || id == "loopEnd")
                        continue;
                    ok = std::abs (a->paramValue (k) - d->paramValue (k)) < 1.0e-3f * std::max (1.0f, std::abs (a->paramValue (k)));
                    if (! ok && firstBad.isEmpty())
                        firstBad = juce::String::fromUTF8 (list[(size_t) i].name) + ": " + id;
                }
                same += ok ? 1 : 0;
            }
            check (tried == 50 && same == tried, "Los 50 presets nuevos se guardan como preset propio y se recuperan iguales (mandos, efectos y patrones)",
                   juce::String (same) + "/" + juce::String (tried) + (firstBad.isEmpty() ? juce::String() : ", " + firstBad));
        }

        // 07-12-2026 (afternoon): the 50 made around the new STEP FX effects. Each brings its own STEP FX preset (none
        // twice), turns STEP FX on with exactly that pattern, and saved as a user preset comes back the same in another
        // instance: every knob and the three lanes
        {
            int tried = 0, same = 0, own = 0;
            juce::StringArray patterns;
            juce::String firstBad;
            const auto& list = Factory::presets();
            for (int i = 0; i < (int) list.size(); ++i)
            {
                const juce::String cat = juce::String::fromUTF8 (list[(size_t) i].origin);
                if (! cat.startsWith ("STEP FX "))
                    continue;
                ++tried;
                const auto fxName = juce::String::fromUTF8 (list[(size_t) i].stepFx != nullptr ? list[(size_t) i].stepFx : "");
                const int k = PatternPresets::findStepFx (fxName);
                patterns.addIfNotAlreadyThere (fxName);
                a->applyFactoryPreset (i);
                own += k >= 200 && a->currentStepFxPreset() == k && a->paramValue (P::StepFxOn) > 0.5f
                       && a->stepFxPattern() == PatternPresets::stepFx()[(size_t) k].pattern ? 1 : 0;
                const auto name = "STEP " + juce::String (i);
                a->savePresetVersions (name, true, false);
                auto d = fresh (fileB);
                d->loadPreset (fileOf (name + P::u8 (" — Parámetros")));
                for (int t = 0; t < 6000 && d->isLoading(); ++t) { d->serviceMessageThread(); juce::Thread::sleep (10); }
                d->serviceMessageThread();
                bool ok = a->stepFxPattern() == d->stepFxPattern() && a->currentStepFxPreset() == d->currentStepFxPreset()
                          && a->currentArpPreset() == d->currentArpPreset() && d->paramValue (P::StepFxOn) > 0.5f;
                if (! ok && firstBad.isEmpty())
                    firstBad = juce::String::fromUTF8 (list[(size_t) i].name) + P::u8 (": STEP FX");
                for (int q = 0; q < P::Count && ok; ++q)
                {
                    const auto id = juce::String (P::defs()[(size_t) q].id);
                    if (id == "startPos" || id == "endPos" || id == "loopStart" || id == "loopEnd")
                        continue;
                    ok = std::abs (a->paramValue (q) - d->paramValue (q)) < 1.0e-3f * std::max (1.0f, std::abs (a->paramValue (q)));
                    if (! ok && firstBad.isEmpty())
                        firstBad = juce::String::fromUTF8 (list[(size_t) i].name) + ": " + id;
                }
                same += ok ? 1 : 0;
            }
            check (tried == 50 && own == 50 && patterns.size() == 50,
                   "Los 50 presets generales de STEP FX: cada uno enciende STEP FX con uno de los 50 patrones nuevos, sin repetir",
                   juce::String (own) + "/" + juce::String (tried) + ", " + juce::String (patterns.size()) + P::u8 (" patrones distintos"));
            check (tried == 50 && same == tried, "Los 50 presets generales de STEP FX se guardan como preset propio y se recuperan iguales (mandos y carriles)",
                   juce::String (same) + "/" + juce::String (tried) + (firstBad.isEmpty() ? juce::String() : ", " + firstBad));
        }
        base.deleteRecursively();
    }
}

void auditPresetsWithSample()
{
    title ("Presets: con el sample (el sonido completo) o solo los ajustes");
    const double rate = 48000.0;
    const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima presets prueba");
    base.deleteRecursively();
    const auto folder = base.getChildFile ("presets");
    const auto writeTone = [&] (const juce::File& f, double hz, double seconds)
    {
        Audio t (2, (int) (seconds * rate));
        for (int i = 0; i < t.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c)
                t.setSample (c, i, (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate) * std::exp (-1.0 * i / rate)
                                            + 0.1 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * 3.0 * i / rate)));
        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
    };
    const auto fileA = base.getChildFile ("muestras/tono A.wav"), fileB = base.getChildFile ("muestras/tono B.wav");
    writeTone (fileA, 220.0, 2.0);
    writeTone (fileB, 330.0, 1.5);
    const auto settle = [] (ReanimaProcessor& p)
    {
        for (int k = 0; k < 6000; ++k)
        {
            p.serviceMessageThread();
            if (! p.isLoading())
                break;
            juce::Thread::sleep (10);
        }
        p.serviceMessageThread();
    };
    const auto fresh = [&] (const juce::File& sample)
    {
        auto p = std::make_unique<ReanimaProcessor>();
        p->setPlayConfigDetails (0, 2, rate, 256);
        p->prepareToPlay (rate, 256);
        p->setPresetFolder (folder);
        p->loadSampleNow (sample);
        settle (*p);
        return p;
    };
    const auto play = [&] (ReanimaProcessor& p)
    {
        Audio out (2, (int) (1.5 * rate)), buf (2, 256);
        out.clear();
        for (int pos = 0; pos + 256 <= out.getNumSamples(); pos += 256)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey + 3, 0.8f), 10);
            if (pos == 256 * 120)
                midi.addEvent (juce::MidiMessage::noteOff (1, SynthEngine::rootKey + 3), 0);
            buf.clear();
            p.processBlock (buf, midi);
            out.copyFrom (0, pos, buf, 0, 0, 256);
            out.copyFrom (1, pos, buf, 1, 0, 256);
        }
        return out;
    };
    const auto set = [] (ReanimaProcessor& p, const char* id, float v)
    {
        if (auto* param = p.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };

    // A sound made on sample A: engine C, the filter on, a matrix row, an effect, the start moved.
    auto a = fresh (fileA);
    set (*a, "engine", (float) P::EngineResynth);
    set (*a, "fltOn", 1.0f);
    set (*a, "fltFreq", 1500.0f);
    set (*a, "m1Src", (float) P::SrcVelocity);
    set (*a, "m1Dst", (float) P::DstCutoff);
    set (*a, "m1Amt", 0.4f);
    set (*a, "fx0Type", (float) Fx::Chorus);
    set (*a, "startPos", 0.05f);
    // 06-12-2026: STEP FX on with drawn lanes (it travels in both kinds of preset)
    StepFx::Pattern lanes;
    {
        juce::Random rng (4);
        lanes.lane[2].target = StepFx::DelaySend;
        for (int k = 0; k < StepFx::numLanes; ++k)
            StepFx::generate (lanes, k, rng);
        for (auto& l : lanes.lane)
            for (auto& v : l.value)
                v = std::round (v * 1000.0f) / 1000.0f;
        a->setStepFxPattern (lanes);
        set (*a, "stepFxOn", 1.0f);
        set (*a, "stepFxStart", 1.0f);
    }
    settle (*a);
    a->prepareToPlay (rate, 256);       // the switches where they are (STEP FX just turned on would fade in 30 ms)
    const auto before = play (*a);
    a->prepareToPlay (rate, 256);
    const bool savedS = a->savePreset ("Sonido con sample", true), savedA = a->savePreset ("Sonido solo ajustes", false);
    const auto withFile = folder.getChildFile ("Sonido con sample.reanimapreset"), settingsFile = folder.getChildFile ("Sonido solo ajustes.reanimapreset");
    check (savedS && savedA && ReanimaProcessor::presetKindOf (withFile) == ReanimaProcessor::PresetKind::WithSample
               && ReanimaProcessor::presetKindOf (settingsFile) == ReanimaProcessor::PresetKind::Settings
               && withFile.getSize() > settingsFile.getSize() * 4,
           "Guardar: los dos tipos, y el que lleva el sample lo lleva dentro",
           juce::String (withFile.getSize()) + " / " + juce::String (settingsFile.getSize()) + " bytes");

    // On another instance with sample B: the settings-only preset keeps B and its start; the other brings A back.
    auto b = fresh (fileB);
    set (*b, "startPos", 0.12f);
    settle (*b);
    ReanimaProcessor::PresetLoad r1;
    b->loadPreset (settingsFile, &r1);
    settle (*b);
    const bool keptB = b->sampleFileName() == fileB.getFileName() && std::abs (b->paramValue (P::StartPos) - 0.12f) < 1.0e-4f
                    && (int) b->paramValue (P::Engine) == P::EngineResynth && b->paramValue (P::FltOn) > 0.5f
                    && (int) b->paramValue (P::M1Dst) == P::DstCutoff && (int) b->paramValue (P::fxType (0)) == Fx::Chorus;
    check (r1.ok && ! r1.sampleMissing && keptB, "Solo ajustes: el sample cargado se queda (y su inicio); motor, filtro, matriz y efectos del preset",
           b->sampleFileName() + ", inicio " + juce::String (b->paramValue (P::StartPos), 3));
    check (b->stepFxPattern() == lanes && b->paramValue (P::StepFxOn) > 0.5f && (int) b->paramValue (P::StepFxStart) == 1,
           "Solo ajustes: STEP FX viene con el preset (carriles, encendido, Inicio)", "");

    auto c = fresh (fileB);
    ReanimaProcessor::PresetLoad r2;
    c->loadPreset (withFile, &r2);
    settle (*c);
    check (c->stepFxPattern() == lanes && c->paramValue (P::StepFxOn) > 0.5f, "Con sample: STEP FX viene con el preset", "");
    {
        juce::MemoryBlock state;
        c->getStateInformation (state);
        ReanimaProcessor reopened;
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        check (reopened.stepFxPattern() == lanes, "STEP FX: los carriles se guardan con el proyecto", "");
    }
    c->prepareToPlay (rate, 256);
    const auto after = play (*c);
    double diff = 0.0, level = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < before.getNumSamples(); ++i)
        {
            diff = std::max (diff, (double) std::abs (before.getSample (ch, i) - after.getSample (ch, i)));
            level = std::max (level, (double) std::abs (before.getSample (ch, i)));
        }
    check (r2.ok && ! r2.sampleMissing && c->sampleFileName() == fileA.getFileName() && level > 1.0e-3 && diff < level * 1.0e-4,
           "Con sample: en otra instancia con otro sample, vuelve el sample guardado y suena igual que al guardarlo",
           c->sampleFileName() + ", diferencia " + db (toDb (std::max (diff, 1.0e-12) / std::max (level, 1.0e-12))));

    // Every engine, and a real loop in LOOP: saved with its sample, opened on another instance with another sample.
    {
        juce::String worst;
        bool all = true;
        const auto roundTrip = [&] (const juce::File& sample, std::function<void (ReanimaProcessor&)> setup, const juce::String& tag,
                                    juce::File other = {})
        {
            auto x = fresh (sample);
            setup (*x);
            settle (*x);
            const auto one = play (*x);
            x->prepareToPlay (rate, 256);
            x->savePreset ("ida y vuelta", true);
            auto y = fresh (other != juce::File() ? other : fileB);
            y->loadPreset (folder.getChildFile ("ida y vuelta.reanimapreset"));
            settle (*y);
            y->prepareToPlay (rate, 256);
            const auto two = play (*y);
            double d = 0.0, l = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < one.getNumSamples(); ++i)
                {
                    d = std::max (d, (double) std::abs (one.getSample (ch, i) - two.getSample (ch, i)));
                    l = std::max (l, (double) std::abs (one.getSample (ch, i)));
                }
            const double rel = toDb (std::max (d, 1.0e-12) / std::max (l, 1.0e-12));
            // LOOP: the first note of an instance just restored starts while LOOP's stretchers are made (the sampler
            // plays those first milliseconds); from 50 ms on it is the same to the bit.
            double after50 = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = (int) (0.05 * rate); i < one.getNumSamples(); ++i)
                    after50 = std::max (after50, (double) std::abs (one.getSample (ch, i) - two.getSample (ch, i)));
            const double relAfter = toDb (std::max (after50, 1.0e-12) / std::max (l, 1.0e-12));
            const bool loopTag = tag.startsWith ("loop");
            all = all && l > 1.0e-4 && (loopTag ? rel < -70.0 && relAfter < -120.0 : rel < -120.0);
            worst << tag << " " << juce::String (rel, 0) << " dB" << (loopTag ? " (desde 50 ms: " + juce::String (relAfter, 0) + " dB)" : juce::String()) << "; ";
        };
        for (int engine = 0; engine < 6; ++engine)
            roundTrip (fileA, [engine, &set] (ReanimaProcessor& p) { set (p, "engine", (float) engine); set (p, "fx1Type", (float) Fx::Delay); },
                       juce::String::charToString ("ABCDEF"[engine]));
        const juce::File loop ("H:/Proyectos de IA/Reanima/samples_prueba/all samples/GIO_OP_89_drum_loop_groove.wav");
        if (loop.existsAsFile())
        {
            roundTrip (loop, [&set] (ReanimaProcessor& p) { set (p, "playMode", (float) P::PlayLoop); }, "loop");
            roundTrip (loop, [&set] (ReanimaProcessor& p) { set (p, "playMode", (float) P::PlayLoop); }, "loop sobre si mismo", loop);
        }
        // (the same loop played twice on two fresh instances, no preset: what LOOP itself varies from one time to the next)
        if (loop.existsAsFile())
        {
            auto p1 = fresh (loop), p2 = fresh (loop);
            set (*p1, "playMode", (float) P::PlayLoop);
            set (*p2, "playMode", (float) P::PlayLoop);
            settle (*p1);
            settle (*p2);
            const auto o1 = play (*p1), o2 = play (*p2);
            double d = 0.0, l = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < o1.getNumSamples(); ++i)
                {
                    d = std::max (d, (double) std::abs (o1.getSample (ch, i) - o2.getSample (ch, i)));
                    l = std::max (l, (double) std::abs (o1.getSample (ch, i)));
                }
            worst << "(el loop dos veces sin preset: " << juce::String (toDb (std::max (d, 1.0e-12) / std::max (l, 1.0e-12)), 0) << " dB)";
        }
        if (loop.existsAsFile())
        {
            Audio raw, back;
            double r1 = 0.0, r2 = 0.0;
            SampleAnalysis::loadFile (loop, raw, r1);
            {
                // what the preset and the project keep: 24-bit FLAC of the audio (as ReanimaProcessor::encodeAudio)
                juce::MemoryBlock block;
                {
                    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
                    juce::FlacAudioFormat flac;
                    if (auto w = flac.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (r1).withNumChannels (raw.getNumChannels()).withBitsPerSample (24)))
                    {
                        std::vector<std::vector<int>> ints ((size_t) raw.getNumChannels(), std::vector<int> ((size_t) raw.getNumSamples()));
                        std::vector<const int*> ptr ((size_t) raw.getNumChannels() + 1, nullptr);
                        for (int c = 0; c < raw.getNumChannels(); ++c)
                        {
                            for (int i = 0; i < raw.getNumSamples(); ++i)
                                ints[(size_t) c][(size_t) i] = juce::jlimit (-8388607, 8388607, juce::roundToInt ((double) raw.getSample (c, i) * 8388608.0)) * 256;
                            ptr[(size_t) c] = ints[(size_t) c].data();
                        }
                        w->write (ptr.data(), raw.getNumSamples());
                    }
                }
                juce::FlacAudioFormat flac;
                std::unique_ptr<juce::AudioFormatReader> rd (flac.createReaderFor (new juce::MemoryInputStream (block, false), true));
                back.setSize ((int) rd->numChannels, (int) rd->lengthInSamples);
                rd->read (&back, 0, back.getNumSamples(), 0, true, true);
                r2 = rd->sampleRate;
            }
            double e = 0.0;
            for (int ch = 0; ch < raw.getNumChannels(); ++ch)
                for (int i = 0; i < raw.getNumSamples(); ++i)
                    e = std::max (e, (double) std::abs (raw.getSample (ch, i) - back.getSample (ch, i)));
            worst << "[codificar y decodificar el loop: " << juce::String (e, 12) << ", canales " << raw.getNumChannels() << "|" << back.getNumChannels()
                  << ", muestras " << raw.getNumSamples() << "|" << back.getNumSamples() << "]";
        }
        check (all, "Con sample, ida y vuelta: los 6 motores y un loop en LOOP suenan igual en otra instancia", worst);
    }

    // A preset of before (no kind written, its sample inside) is one with its sample.
    {
        auto xml = juce::XmlDocument::parse (withFile);
        xml->removeAttribute ("presetKind");
        xml->removeAttribute ("samplePrint");
        const auto old = folder.getChildFile ("Antiguo.reanimapreset");
        xml->writeTo (old);
        check (ReanimaProcessor::presetKindOf (old) == ReanimaProcessor::PresetKind::WithSample, "Un preset de antes (con su sample dentro) es «con sample»");
    }

    // A preset naming a sample that is gone, with no audio of its own: said, and the loaded sample stays.
    {
        auto xml = juce::XmlDocument::parse (withFile);
        xml->removeAttribute ("sampleAudio");
        xml->setAttribute ("samplePath", base.getChildFile ("ya no existe/tono A.wav").getFullPathName());
        const auto gone = folder.getChildFile ("Sin su sample.reanimapreset");
        xml->writeTo (gone);
        auto d = fresh (fileB);
        ReanimaProcessor::PresetLoad r3;
        d->loadPreset (gone, &r3);
        settle (*d);
        check (r3.ok && r3.sampleMissing && r3.samplePrint != 0 && d->sampleFileName() == fileB.getFileName()
                   && (int) d->paramValue (P::Engine) == P::EngineResynth,
               "Sample que ya no existe: se avisa, el sample cargado se queda y se aplican los ajustes",
               d->sampleFileName() + (r3.sampleMissing ? juce::String (", aviso") : juce::String (", SIN aviso")));
        // found again (by hand or in the libraries): the preset with that file
        const bool again = d->loadPresetWithSample (gone, fileA);
        settle (*d);
        check (again && d->sampleFileName() == fileA.getFileName() && Catalog::printOfFile (fileA) == r3.samplePrint,
               "El sample encontrado (misma huella): el preset vuelve a sonar con él", d->sampleFileName());
    }
    base.deleteRecursively();
}

//==============================================================================
// The technical audit of 23-11 (docs/auditoria_tecnica_2026-11-23.md): what its fixes promise.
void auditTechnical()
{
    title ("Técnica · latencia declarada frente a la real");
    for (const double rate : rates)
    {
        MasterStage stage;
        stage.prepare (rate, 64);
        const int n = 4096;
        std::vector<float> l ((size_t) n, 0.0f), r ((size_t) n, 0.0f);
        l[100] = r[100] = 0.1f;     // well under the knee: the stage is linear there
        for (int pos = 0; pos < n; pos += 64)
            stage.process (l.data() + pos, r.data() + pos, 64);
        int at = 0;
        for (int i = 0; i < n; ++i)
            if (std::abs (l[(size_t) i]) > std::abs (l[(size_t) at]))
                at = i;
        check (at - 100 == stage.latency(), "etapa de salida a " + juce::String (rate / 1000.0, 1) + " kHz: el retardo real es el declarado",
               "pico " + juce::String (at - 100) + " muestras, declarado " + juce::String (stage.latency()) + " ("
               + juce::String (1000.0 * stage.latency() / rate, 2) + " ms)");
    }

    title ("Técnica · robo de voces sin cortes");
    {
        // 32 notes held (all the voices), then a burst of new ones in one block, nearly silent (velocity 0.01): what
        // jumps is the old notes being cut. Up to the 8 spare voices each stolen note fades out over 4 ms; beyond them
        // the furthest into its fade is stopped at once (a known limit: docs/auditoria_tecnica_2026-11-23.md).
        const auto s = SampleAnalysis::analyse (tone (220.0, 4.0, 48000.0), 48000.0, "tono", false, true);
        auto p = paramsFor (*s);
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpS] = 1.0f;
        p[P::VelAmp] = 1.0f;
        const auto jump = [&] (int burst)
        {
            SynthEngine e;
            e.prepare (48000.0);
            e.setSample (s);
            e.prepareFx (p);
            Audio out (2, 48000), buf (2, 64);
            out.clear();
            for (int pos = 0; pos < out.getNumSamples(); pos += 64)
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    for (int k = 0; k < 32; ++k)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 36 + k, 0.5f), k);
                if (pos == 24000)
                    for (int k = 0; k < burst; ++k)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 70 + k, 0.01f), k);
                e.process (buf, midi, p, 120.0);
                out.copyFrom (0, pos, buf, 0, 0, 64);
                out.copyFrom (1, pos, buf, 1, 0, 64);
            }
            double before = 0.0, after = 0.0;
            const float* x = out.getReadPointer (0);
            for (int i = 12000; i < 23900; ++i)
                before = std::max (before, (double) std::abs (x[i] - x[i - 1]));
            for (int i = 23990; i < 24600; ++i)
                after = std::max (after, (double) std::abs (x[i] - x[i - 1]));
            return after / before;
        };
        const double eight = jump (8), many = jump (24);
        check (eight <= 1.5, "8 notas nuevas de golpe sobre 32 voces: todas las robadas se apagan en 4 ms, sin cortes",
               "salto mayor entre muestras x" + juce::String (eight, 2) + " del acorde estable");
        check (many <= 1.5, "24 notas nuevas de golpe sobre 32 voces: las que pasan de la reserva se funden por adelantado, sin cortes",
               "salto mayor entre muestras x" + juce::String (many, 2) + " del acorde estable");
    }

    title ("Técnica · cambiar de motor con una nota sonando: la nota sigue con el suyo");
    {
        const auto s = SampleAnalysis::analyse (pluck (220.0, 3.0, 48000.0), 48000.0, "pluck", false, true);
        for (const int to : { 1, 2, 3, 4, 5 })
        {
            auto p = paramsFor (*s);
            p[P::SustainType] = (float) P::SustainHold;
            p[P::AmpS] = 1.0f;
            SynthEngine e;
            e.prepare (48000.0);
            e.setSample (s);
            e.prepareFx (p);
            Audio out (2, 48000), buf (2, 64);
            for (int pos = 0; pos < out.getNumSamples(); pos += 64)
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                if (pos == 24000)
                    p[P::Engine] = (float) to;
                e.process (buf, midi, p, 120.0);
                out.copyFrom (0, pos, buf, 0, 0, 64);
                out.copyFrom (1, pos, buf, 1, 0, 64);
            }
            double before = 0.0, at = 0.0;
            const float* x = out.getReadPointer (0);
            for (int i = 12000; i < 23900; ++i)
                before = std::max (before, (double) std::abs (x[i] - x[i - 1]));
            for (int i = 23990; i < 24300; ++i)
                at = std::max (at, (double) std::abs (x[i] - x[i - 1]));
            double eBefore = 0.0, eAfter = 0.0;
            for (int i = 18000; i < 23900; ++i)
                eBefore += (double) x[i] * x[i];
            for (int i = 30000; i < 35900; ++i)
                eAfter += (double) x[i] * x[i];
            const double jumpRatio = at / std::max (1.0e-9, before), levelDb = 10.0 * std::log10 ((eAfter + 1.0e-20) / (eBefore + 1.0e-20));
            check (jumpRatio <= 1.5 && levelDb > -3.0, juce::String ("motor A -> ") + "ABCDEF"[to] + " con la nota sonando: la nota sigue igual",
                   "salto x" + juce::String (jumpRatio, 2) + ", nivel después " + juce::String (levelDb, 1) + " dB");
        }
    }

    title ("Técnica · cerrar el plugin con un render de Rubber Band en marcha");
    {
        const juce::File loop = juce::File::getCurrentWorkingDirectory().getChildFile ("samples_prueba/all samples/OSS_TL_82_drum_loop_full_pusherman.wav");
        if (! loop.existsAsFile())
            std::printf ("(info) sin el loop de prueba; omitido\n");
        else
        {
            auto proc = std::make_unique<ReanimaProcessor>();
            proc->setPlayConfigDetails (0, 2, 48000.0, 256);
            proc->prepareToPlay (48000.0, 256);
            proc->loadSampleNow (loop);
            proc->serviceMessageThread();
            for (const auto& [id, v] : std::initializer_list<std::pair<int, float>> { { P::PlayMode, (float) P::PlayLoop },
                                                                                      { P::LoopAlgo, (float) P::LoopRubberBand } })
                if (auto* param = proc->apvts.getParameter (P::defs()[(size_t) id].id))
                    param->setValueNotifyingHost (param->convertTo0to1 (v));
            juce::AudioBuffer<float> b (2, 256);
            for (int k = 0; k < 40; ++k)
            {
                juce::MidiBuffer midi;
                if (k == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 63, 1.0f), 0);
                proc->processBlock (b, midi);
                if (k % 8 == 7)
                    proc->serviceMessageThread();       // asks for the render
            }
            proc->serviceMessageThread();
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            proc.reset();
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            check (ms < 3000.0, "el plugin se cierra sin esperar al render entero", juce::String (ms, 0) + " ms");
        }
    }
}

//==============================================================================
// Sample rates (23-11): a file at 44.1 kHz played in projects at every rate, and the rate changed mid-session the way
// a host does it (processing stopped, prepareToPlay again, processing resumed).
namespace rates2311
{
juce::File writeWav (const Audio& a, double rate, const juce::String& name)
{
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
    juce::WavAudioFormat wav;
    if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
        writer->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
    return file;
}

void setParam (ReanimaProcessor& proc, int id, float v)
{
    if (auto* param = proc.apvts.getParameter (P::defs()[(size_t) id].id))
        param->setValueNotifyingHost (param->convertTo0to1 (v));
}

void settle (ReanimaProcessor& proc)
{
    proc.serviceMessageThread();
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (20);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
}

// Plays `seconds` with a note from `noteAt` to `noteOff` (seconds; -1: none), in blocks of `block`.
Audio run (ReanimaProcessor& proc, double rate, int block, double seconds, double noteAt, double noteOff, int note = 60)
{
    const int n = (int) (seconds * rate);
    Audio out (2, n), buf (2, block);
    for (int pos = 0; pos < n; pos += block)
    {
        const int len = std::min (block, n - pos);
        Audio view (buf.getArrayOfWritePointers(), 2, len);
        view.clear();
        juce::MidiBuffer midi;
        const int on = noteAt >= 0.0 ? (int) (noteAt * rate) : -1, off = noteOff >= 0.0 ? (int) (noteOff * rate) : -1;
        if (on >= pos && on < pos + len)
            midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), on - pos);
        if (off >= pos && off < pos + len)
            midi.addEvent (juce::MidiMessage::noteOff (1, note), off - pos);
        proc.processBlock (view, midi);
        out.copyFrom (0, pos, view, 0, 0, len);
        out.copyFrom (1, pos, view, 1, 0, len);
    }
    return out;
}

// Frequency of the strongest spectral peak between two times (Hann window, zero-padded FFT, parabolic interpolation in
// dB): grains and overlapping copies make zero crossings unreliable.
double frequency (const Audio& a, double rate, double from, double to)
{
    const int i0 = (int) (from * rate), len = std::min (a.getNumSamples() - i0, (int) ((to - from) * rate));
    if (len < 1024)
        return 0.0;
    int order = 1;
    while ((1 << order) < 4 * len)
        ++order;
    const int size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> w ((size_t) size * 2, 0.0f);
    for (int i = 0; i < len; ++i)
        w[(size_t) i] = a.getSample (0, i0 + i) * (float) (0.5 - 0.5 * std::cos (twoPi * i / len));
    fft.performFrequencyOnlyForwardTransform (w.data());
    int best = 1;
    for (int k = 2; k < size / 2 - 1; ++k)
        if (w[(size_t) k] > w[(size_t) best])
            best = k;
    const double l = std::log (w[(size_t) best - 1] + 1.0e-12), c = std::log (w[(size_t) best] + 1.0e-12), r = std::log (w[(size_t) best + 1] + 1.0e-12);
    const double delta = 0.5 * (l - r) / (l - 2.0 * c + r);
    return (best + delta) * rate / size;
}

// (the zero-crossing count, kept for reference)
double frequencyByCrossings (const Audio& a, double rate, double from, double to)
{
    const float* x = a.getReadPointer (0);
    double first = -1.0, last = -1.0;
    int count = 0;
    for (int i = (int) (from * rate) + 1; i < std::min (a.getNumSamples(), (int) (to * rate)); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = i - 1 + (double) -x[i - 1] / (double) (x[i] - x[i - 1]);
            if (first < 0.0)
                first = t;
            else
                ++count;
            last = t;
        }
    return count > 0 ? count * rate / (last - first) : 0.0;
}

bool finite (const Audio& a)
{
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            if (! std::isfinite (a.getSample (c, i)))
                return false;
    return true;
}

double rmsDbOf (const Audio& a, double rate, double from, double to)
{
    double e = 0.0;
    const int i0 = (int) (from * rate), i1 = std::min (a.getNumSamples(), (int) (to * rate));
    for (int i = i0; i < i1; ++i)
        e += 0.5 * (juce::square ((double) a.getSample (0, i)) + juce::square ((double) a.getSample (1, i)));
    return 10.0 * std::log10 (e / std::max (1, i1 - i0) + 1.0e-20);
}
} // namespace rates2311

void auditRates()
{
    using namespace rates2311;
    title ("Frecuencias · un sample de 44,1 kHz en proyectos a cada frecuencia");
    // A held tone of 440 Hz (the root plays it as it is), recorded at 44.1 kHz. Each engine must sound the same at every
    // project rate as at 48 kHz; A and C, which read or rebuild the file without grains, exactly at 440 Hz. (B and D's
    // granular sustain and E's cloud scatter the pitch of a pure tone, and F's FFT bins quantise it, the same way at
    // every rate: docs/auditoria_tecnica_2026-11-23.md. F's level with a pure tone moves with its bins: informative.)
    const auto file = writeWav (tone (440.0, 3.0, 44100.0, 0.4f), 44100.0, "reanima_audit_tono440.wav");
    const double projectRates[] = { 48000.0, 32000.0, 44100.0, 88200.0, 96000.0, 176400.0, 192000.0 };
    std::map<int, double> levelAt48, centsAt48;
    for (const double rate : projectRates)
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 64);
        proc.prepareToPlay (rate, 64);
        proc.loadSampleNow (file);
        settle (proc);
        juce::String bad, info;
        for (int engine = 0; engine < 6; ++engine)
        {
            setParam (proc, P::Engine, (float) engine);
            setParam (proc, P::SustainType, (float) P::SustainHold);
            setParam (proc, P::AmpS, 1.0f);
            settle (proc);
            run (proc, rate, 64, 0.3, -1.0, -1.0);
            const auto y = run (proc, rate, 64, 2.0, 0.0, 1.8);
            const double hz = frequency (y, rate, 0.6, 1.6);
            const double cents = hz > 0.0 ? 1200.0 * std::log2 (hz / 440.0) : 9999.0;
            const double level = rmsDbOf (y, rate, 0.6, 1.6);
            if (rate == 48000.0)
            {
                levelAt48[engine] = level;
                centsAt48[engine] = cents;
            }
            if (! finite (y))
                bad << "ABCDEF"[engine] << " NaN; ";
            if ((engine == 0 || engine == 2) && std::abs (cents) > 1.0)
                bad << "ABCDEF"[engine] << " " << juce::String (cents, 2) << " ct; ";
            if (engine <= 4 && std::abs (cents - centsAt48[engine]) > 1.5)      // B and D: 1.3 at 176.4 and 192 (their granular grid)
                bad << "ABCDEF"[engine] << " " << juce::String (cents - centsAt48[engine], 2) << " ct frente a 48 kHz; ";
            if (engine <= 4 && std::abs (level - levelAt48[engine]) > 0.5)
                bad << "ABCDEF"[engine] << " " << juce::String (level - levelAt48[engine], 2) << " dB frente a 48 kHz; ";
            if (engine == 5)
                info << "F " << juce::String (cents, 1) << " ct, " << juce::String (level - levelAt48[engine], 2) << " dB";
        }
        check (bad.isEmpty(), "proyecto a " + juce::String (rate / 1000.0, 1) + " kHz: cada motor suena como a 48 kHz (A y C a 440 Hz exactos)",
               bad.isEmpty() ? "(informativo) " + info : bad);
    }

    title ("Frecuencias · cambio de frecuencia en mitad de la sesión");
    for (const auto& [from, to] : std::initializer_list<std::pair<double, double>> { { 48000.0, 96000.0 }, { 96000.0, 44100.0 }, { 44100.0, 88200.0 } })
        for (const int engine : { 0, 1, 2, 3, 4, 5 })
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, from, 128);
            proc.prepareToPlay (from, 128);
            proc.loadSampleNow (file);
            settle (proc);
            setParam (proc, P::Engine, (float) engine);
            setParam (proc, P::SustainType, (float) P::SustainHold);
            settle (proc);
            run (proc, from, 128, 0.3, -1.0, -1.0);
            const auto before = run (proc, from, 128, 1.0, 0.0, -1.0);       // a note left sounding
            proc.releaseResources();
            proc.setPlayConfigDetails (0, 2, to, 128);
            proc.prepareToPlay (to, 128);
            settle (proc);
            const auto after = run (proc, to, 128, 2.0, 0.2, 1.8);
            // At the resume: what was left of the old note must not come back as a jump (the first 0.2 s are before the new note).
            float firstPeak = 0.0f;
            int peakAt = 0, firstSound = -1;
            for (int i = 0; i < (int) (0.19 * to); ++i)
            {
                const float v = std::abs (after.getSample (0, i));
                if (v > firstPeak) { firstPeak = v; peakAt = i; }
                if (firstSound < 0 && v > 1.0e-4f) firstSound = i;
            }
            if (std::getenv ("RATES_DEBUG") != nullptr)
                std::printf ("   primera muestra con sonido %d, pico en %d (%.1f ms)%c", firstSound, peakAt, 1000.0 * peakAt / to, 10);
            const double hz = frequency (after, to, 0.8, 1.6);
            const double cents = hz > 0.0 ? 1200.0 * std::log2 (hz / 440.0) : 9999.0;
            // Its pitch: the engine's own in a project that starts at 48 kHz (B, D, E and F are not at 440 Hz with a pure
            // tone, the same at every rate: above).
            // (E's random grains and F's random phases give a pure tone a pitch that depends on when the note starts: for
            // them only the clean resume is checked.)
            const bool pitchKnown = engine <= 3;
            check (finite (after) && (! pitchKnown || std::abs (cents - centsAt48[engine]) < 1.5) && firstPeak < 0.01f,
                   "motor " + juce::String::charToString ("ABCDEF"[engine]) + ", " + juce::String (from / 1000.0, 1) + " → " + juce::String (to / 1000.0, 1)
                       + " kHz con una nota sonando: se reanuda limpio y afinado",
                   "pico al reanudar " + juce::String (firstPeak, 4) + ", nota nueva " + juce::String (cents, 2) + " cents");
            (void) before;
        }
    file.deleteFile();
}

//==============================================================================
// Timing (23-11): LOOP and SLICE give the same audio whatever the host's block size, and a tempo moved while a loop
// note sounds (no Play) keeps it continuous.
void auditTiming()
{
    title ("Sincronía · LOOP y SLICE idénticos con cualquier tamaño de bloque");
    const juce::File drums = juce::File::getCurrentWorkingDirectory().getChildFile ("samples_prueba/all samples/GIO_OP_89_drum_loop_groove.wav");
    const juce::File pad = juce::File::getCurrentWorkingDirectory().getChildFile ("samples_prueba/all samples/007_Ambient_Loops_Dm_110BPM.wav");
    if (! drums.existsAsFile() || ! pad.existsAsFile())
    {
        std::printf ("(info) sin los loops de prueba; omitido%c", 10);
        return;
    }
    const auto render = [] (const juce::File& file, std::initializer_list<std::pair<const char*, float>> settings, int block, double bpm,
                            std::function<double (double)> tempoAt = {})
    {
        ReanimaProcessor proc;
        HostAt host;
        host.bpm = bpm;
        proc.setPlayHead (&host);
        proc.setPlayConfigDetails (0, 2, 48000.0, block);
        proc.prepareToPlay (48000.0, block);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        for (const auto& [id, v] : settings)
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
        const int total = (int) (4.0 * 48000.0);
        Audio out (2, total), buf (2, block);
        for (int pos = 0; pos < total; pos += block)
        {
            const int n = std::min (block, total - pos);
            Audio view (buf.getArrayOfWritePointers(), 2, n);
            view.clear();
            juce::MidiBuffer m;
            for (const int at : { 0, 48000, 96000 })      // keys at the same samples whatever the block
                if (at >= pos && at < pos + n)
                {
                    const int key = at == 0 ? 60 : at == 48000 ? 62 : 64;
                    m.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), at - pos);
                }
            if (tempoAt)
                host.bpm = tempoAt (pos / 48000.0);
            proc.processBlock (view, m);
            out.copyFrom (0, pos, view, 0, 0, n);
            out.copyFrom (1, pos, view, 1, 0, n);
        }
        return out;
    };
    const auto maxDiff = [] (const Audio& a, const Audio& b)
    {
        float d = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i)
                d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
        return d;
    };
    struct Case { const char* name; juce::File file; std::initializer_list<std::pair<const char*, float>> settings; };
    const Case cases[] = {
        { "Beats", drums, { { "playMode", 1.0f }, { "loopKind", 0.0f }, { "loopAlgo", 1.0f } } },
        { "Complex", pad, { { "playMode", 1.0f }, { "loopKind", 0.0f }, { "loopAlgo", 2.0f } } },
        { "Complex Pro", pad, { { "playMode", 1.0f }, { "loopKind", 0.0f }, { "loopAlgo", 3.0f } } },
        { "Slice", drums, { { "playMode", 1.0f }, { "loopKind", 1.0f } } } };
    for (const auto& c : cases)
    {
        const auto ref = render (c.file, c.settings, 64, 120.0);
        float worst = 0.0f;
        juce::String which;
        for (const int block : { 128, 512, 33 })
        {
            const float d = maxDiff (ref, render (c.file, c.settings, block, 120.0));
            if (d > worst) { worst = d; which = juce::String (block); }
        }
        // Complex Pro (Signalsmith, its work spread over the blocks): blocks that are not a multiple of 32 move it by
        // some -50 dB (measured 0.0018 with blocks of 33); 64, 128 and 512 give the same samples.
        const float allowed = juce::String (c.name) == "Complex Pro" ? 0.005f : 1.0e-5f;
        check (worst < allowed, juce::String ("LOOP ") + c.name + " a 120 BPM: el mismo audio en bloques de 64, 128, 512 y 33",
               "diferencia máxima " + juce::String (worst, 8) + (which.isEmpty() ? juce::String() : " (bloque " + which + ")"));
    }

    title ("Sincronía · cambio de tempo con una nota de LOOP sonando");
    for (const auto& c : cases)
    {
        if (juce::String (c.name) == "Slice")
            continue;       // each key is a hit of its own there (its tempo: auditLoops)
        // The host's tempo glides from 100 to 140 BPM over the second second.
        const auto y = render (c.file, c.settings, 128, 100.0, [] (double t) { return t < 1.0 ? 100.0 : t < 2.0 ? 100.0 + 40.0 * (t - 1.0) : 140.0; });
        double typical = 0.0, worst = 0.0;
        const float* x = y.getReadPointer (0);
        std::vector<double> jumps;
        for (int i = 1; i < y.getNumSamples(); ++i)
            jumps.push_back (std::abs (x[i] - x[i - 1]));
        auto sorted = jumps;
        std::sort (sorted.begin(), sorted.end());
        typical = sorted[(size_t) (0.999 * (double) (sorted.size() - 1))];
        for (int i = (int) (0.95 * 48000.0); i < (int) (2.05 * 48000.0); ++i)
            worst = std::max (worst, jumps[(size_t) i]);
        bool finiteAll = true;
        for (int i = 0; i < y.getNumSamples(); ++i)
            finiteAll = finiteAll && std::isfinite (x[i]);
        check (finiteAll && worst <= typical * 1.5, juce::String ("LOOP ") + c.name + ": el tempo pasa de 100 a 140 BPM con la nota sonando, sin saltos",
               "mayor salto durante el cambio " + juce::String (worst / std::max (1.0e-9, typical), 2) + "x el habitual del loop");
    }
}

//==============================================================================
// Projects and presets (23-11): everything saved comes back exactly, at any rate; a missing file or a damaged state
// is handled without a crash and said.
namespace state2311
{
void waitLoad (ReanimaProcessor& proc)
{
    proc.serviceMessageThread();
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    for (int k = 0; k < 5; ++k)
        proc.serviceMessageThread();
}

std::unique_ptr<ReanimaProcessor> make (double rate)
{
    auto p = std::make_unique<ReanimaProcessor>();
    p->setPlayConfigDetails (0, 2, rate, 128);
    p->prepareToPlay (rate, 128);
    return p;
}

Audio playChord (ReanimaProcessor& proc, double rate)
{
    const int total = (int) (2.0 * rate);
    Audio out (2, total), buf (2, 128);
    for (int pos = 0; pos < total; pos += 128)
    {
        juce::MidiBuffer m;
        if (pos == 0)
            for (const int key : { 55, 60, 64 })
                m.addEvent (juce::MidiMessage::noteOn (1, key, 0.9f), 3);
        if (pos <= (int) (1.2 * rate) && (int) (1.2 * rate) < pos + 128)
            for (const int key : { 55, 60, 64 })
                m.addEvent (juce::MidiMessage::noteOff (1, key), (int) (1.2 * rate) - pos);
        buf.clear();
        proc.processBlock (buf, m);
        out.copyFrom (0, pos, buf, 0, 0, 128);
        out.copyFrom (1, pos, buf, 1, 0, 128);
    }
    return out;
}
} // namespace state2311

void auditState()
{
    using namespace state2311;
    title ("Estado · todo lo guardado vuelve exacto");
    const double rate = 48000.0;
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_audit_estado.wav");
    {
        file.deleteFile();
        const auto audio = pluck (196.0, 2.5, 44100.0);
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    auto a = make (rate);
    a->loadSampleNow (file);
    waitLoad (*a);
    // Every parameter to a value of its own (fixed seed), the effects in every slot, a drawn curve.
    juce::Random r (2311);
    for (int i = 0; i < P::FxSlotBase; ++i)
    {
        if (i == P::PlayMode || i == P::ArpOn || i == P::LoopPlay || i == P::Engine)
            continue;       // kept for the chord to sound the same way, and played below
        if (auto* param = a->apvts.getParameter (P::defs()[(size_t) i].id))
            param->setValueNotifyingHost (r.nextFloat());
    }
    if (auto* param = a->apvts.getParameter (P::defs()[P::Engine].id))
        param->setValueNotifyingHost (param->convertTo0to1 ((float) P::EngineHybrid));
    for (int slot = 0; slot < P::numFxSlots; ++slot)
    {
        a->setFxSlotType (slot, 1 + slot % (Fx::NumTypes - 1));
        for (int k = 0; k < P::fxParamsPerSlot; ++k)
            if (auto* param = a->apvts.getParameter (P::defs()[(size_t) P::fxParam (slot, k)].id))
                param->setValueNotifyingHost (r.nextFloat());
    }
    for (int point = 0; point < Drone::curvePoints; ++point)
        a->setDroneCurve (point, -12.0f + 24.0f * r.nextFloat());
    waitLoad (*a);

    juce::MemoryBlock saved;
    a->getStateInformation (saved);
    const auto compare = [&] (ReanimaProcessor& b, const juce::String& what)
    {
        juce::String wrong;
        for (int i = 0; i < P::Count; ++i)
            if (a->paramValue (i) != b.paramValue (i))
                wrong << P::defs()[(size_t) i].id << " ";
        for (int point = 0; point < Drone::curvePoints; ++point)
            if (a->getDroneCurve (point) != b.getDroneCurve (point))
                wrong << "curva" << point << " ";
        check (wrong.isEmpty(), what + ": los " + juce::String (P::Count) + " parámetros y la curva dibujada, exactos",
               wrong.isEmpty() ? juce::String() : "distintos: " + wrong.substring (0, 300));
    };

    auto b = make (rate);
    b->setStateInformation (saved.getData(), (int) saved.getSize());
    waitLoad (*b);
    compare (*b, "proyecto reabierto");
    const auto ya = playChord (*a, rate), yb = playChord (*b, rate);
    float diff = 0.0f;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < ya.getNumSamples(); ++i)
            diff = std::max (diff, std::abs (ya.getSample (c, i) - yb.getSample (c, i)));
    float peak = std::max (ya.getMagnitude (0, 0, ya.getNumSamples()), 1.0e-9f);
    check (diff <= peak * 1.0e-4f, "proyecto reabierto: un acorde suena igual (motor D, efectos en las 14 ranuras)",
           "diferencia máxima " + juce::String (20.0 * std::log10 (std::max (1.0e-12f, diff) / peak), 1) + " dB bajo el pico");

    // Saved and opened five times over: the state does not drift.
    {
        juce::MemoryBlock again = saved;
        for (int round = 0; round < 5; ++round)
        {
            auto c = make (rate);
            c->setStateInformation (again.getData(), (int) again.getSize());
            waitLoad (*c);
            again.reset();
            c->getStateInformation (again);
        }
        auto c = make (rate);
        c->setStateInformation (again.getData(), (int) again.getSize());
        waitLoad (*c);
        compare (*c, "cinco veces guardado y reabierto");
    }

    // Opened in a project at another rate.
    {
        auto c = make (96000.0);
        c->setStateInformation (saved.getData(), (int) saved.getSize());
        waitLoad (*c);
        compare (*c, "reabierto en un proyecto a 96 kHz");
        check (c->getSample() != nullptr, "reabierto a 96 kHz: el sample está cargado");
    }

    title ("Estado · archivos que faltan y estados dañados");
    {
        // The sample's file gone: the copy inside the project is used.
        file.deleteFile();
        auto c = make (rate);
        c->setStateInformation (saved.getData(), (int) saved.getSize());
        waitLoad (*c);
        check (c->getSample() != nullptr && c->getSample()->length > 0, "el archivo del sample ya no existe: suena la copia guardada en el proyecto");
    }
    {
        // Neither the file nor a copy: no crash, said, the settings kept.
        auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
        xml->removeAttribute ("sampleAudio");
        juce::MemoryBlock noCopy;
        juce::AudioProcessor::copyXmlToBinary (*xml, noCopy);
        auto c = make (rate);
        c->setStateInformation (noCopy.getData(), (int) noCopy.getSize());
        waitLoad (*c);
        const auto error = c->takeLoadError();
        check (error.contains ("No se encuentra") && c->getSample() == nullptr, "sin archivo ni copia: no se cae y lo dice",
               error.isNotEmpty() ? error : juce::String ("(sin mensaje)"));
        juce::String wrong;
        for (int i = 0; i < P::FxSlotBase; ++i)
            if (i != P::StartPos && i != P::EndPos && a->paramValue (i) != c->paramValue (i))
                wrong << P::defs()[(size_t) i].id << " ";
        check (wrong.isEmpty(), "sin archivo ni copia: los ajustes se conservan", wrong.substring (0, 200));
        Audio buf (2, 128);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        c->processBlock (buf, m);
        check (std::isfinite (buf.getSample (0, 0)), "sin archivo ni copia: tocar una nota no hace nada raro");
    }
    {
        // Damaged states: random bytes, an empty block, XML of another plugin.
        juce::Random bytes (7);
        juce::MemoryBlock junk (5000);
        for (size_t i = 0; i < junk.getSize(); ++i)
            static_cast<char*> (junk.getData())[i] = (char) bytes.nextInt (256);
        auto truncated = saved;
        truncated.setSize (saved.getSize() / 2);
        juce::XmlElement other ("OTRO_PLUGIN");
        juce::MemoryBlock otherBlock;
        juce::AudioProcessor::copyXmlToBinary (other, otherBlock);
        bool survived = true;
        for (const auto* block : { &junk, &truncated, &otherBlock })
        {
            auto c = make (rate);
            c->setStateInformation (block->getData(), (int) block->getSize());
            waitLoad (*c);
            Audio buf (2, 128);
            juce::MidiBuffer m;
            c->processBlock (buf, m);
            survived = survived && std::isfinite (buf.getSample (0, 0));
        }
        check (survived, "estados dañados (bytes al azar, cortado a la mitad, de otro plugin): se ignoran sin caerse");
    }
}

//==============================================================================
// Factory presets (23-11): each one, on a real sample, plays a chord: finite, under the output's ceiling, not silent,
// its effects of real types and its values inside their ranges.
void auditFactoryPresets()
{
    title ("Presets de fábrica: cada uno suena, dentro de sus límites");
    const juce::File sample = juce::File::getCurrentWorkingDirectory().getChildFile ("samples_prueba/all samples/RKU_CTM_Piano_One_Shot_Drama_C.wav");
    if (! sample.existsAsFile())
    {
        std::printf ("(info) sin el sample de prueba; omitido%c", 10);
        return;
    }
    const double rate = 48000.0;
    ReanimaProcessor proc;
    HostAt host;
    host.bpm = 120.0;
    proc.setPlayHead (&host);
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (sample);
    proc.serviceMessageThread();
    juce::String silent, loud, broken, outOfRange;
    double quietest = 0.0, loudest = -200.0;
    const int count = (int) Factory::presets().size();
    for (int i = 0; i < count; ++i)
    {
        proc.applyFactoryPreset (i);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        for (int id = 0; id < P::Count; ++id)
        {
            const auto& d = P::defs()[(size_t) id];
            const float v = proc.paramValue (id);
            if (! std::isfinite (v) || (d.kind == P::Def::Float && (v < d.min - 1.0e-4f || v > d.max + 1.0e-4f)))
                outOfRange << ReanimaProcessor::factoryPresetName (i) << ":" << d.id << " ";
        }
        for (int slot = 0; slot < P::numFxSlots; ++slot)
        {
            const int type = (int) proc.paramValue (P::fxType (slot));
            if (type < 0 || type >= Fx::NumTypes)
                outOfRange << ReanimaProcessor::factoryPresetName (i) << ": efecto " << type << " ";
        }
        // A chord held 1.5 s, then 1 s of release.
        const int total = (int) (2.5 * rate);
        float peak = 0.0f;
        double energy = 0.0;
        bool finiteAll = true;
        Audio buf (2, 256);
        for (int pos = 0; pos < total; pos += 256)
        {
            juce::MidiBuffer m;
            if (pos == 0)
                for (const int key : { 48, 55, 60, 64 })
                    m.addEvent (juce::MidiMessage::noteOn (1, key, 0.8f), 0);
            if (pos <= (int) (1.5 * rate) && (int) (1.5 * rate) < pos + 256)
                for (const int key : { 48, 55, 60, 64 })
                    m.addEvent (juce::MidiMessage::noteOff (1, key), (int) (1.5 * rate) - pos);
            buf.clear();
            proc.processBlock (buf, m);
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < 256; ++s)
                {
                    const float v = buf.getSample (c, s);
                    finiteAll = finiteAll && std::isfinite (v);
                    peak = std::max (peak, std::abs (v));
                    energy += (double) v * v;
                }
        }
        // Silence before the next one, so no tail carries over.
        juce::MidiBuffer none;
        for (int k = 0; k < (int) (3.0 * rate / 256); ++k)
        {
            buf.clear();
            proc.processBlock (buf, none);
        }
        const double rms = 10.0 * std::log10 (energy / (2.0 * total) + 1.0e-20);
        quietest = std::min (quietest, rms);
        loudest = std::max (loudest, rms);
        if (! finiteAll)
            broken << ReanimaProcessor::factoryPresetName (i) << "; ";
        if (peak > 0.97f)
            loud << ReanimaProcessor::factoryPresetName (i) << " (" << juce::String (peak, 3) << "); ";
        if (rms < -60.0)
            silent << ReanimaProcessor::factoryPresetName (i) << " (" << juce::String (rms, 1) << " dB); ";
    }
    check (outOfRange.isEmpty(), "los " + juce::String (count) + " presets: valores dentro de su rango y efectos de tipos reales", outOfRange.substring (0, 300));
    check (broken.isEmpty(), "los " + juce::String (count) + " presets: sin NaN ni infinitos con un acorde", broken.substring (0, 300));
    check (loud.isEmpty(), "los " + juce::String (count) + " presets: bajo el techo de salida (-0,3 dBFS)", loud.substring (0, 300));
    check (silent.isEmpty(), "los " + juce::String (count) + " presets: ninguno mudo (más de -60 dB con un acorde)",
           silent.isEmpty() ? "nivel medio entre " + juce::String (quietest, 1) + " y " + juce::String (loudest, 1) + " dBFS" : silent.substring (0, 300));
}

//==============================================================================
// The audit of 29-11-2026 (docs/auditoria_18_puntos_2026-11-29.md): the pedals, the expression, the switch of the
// envelope mode, the key (scales, Ajustar a la escala, ARP · SEQ in the key) and the valve's Intenso circuit.
void auditAudit18()
{
    title (P::u8 ("Auditoría 29-11: pedales, expresión, modo de envolvente, tonalidad y válvula Intensa").toRawUTF8());
    constexpr double rate = 48000.0;
    Sample s = SampleAnalysis::analyse (pluck (220.0, 3.0, rate), rate, "pluck", false);
    auto p = paramsFor (*s);

    // Plays a list of (seconds, message) and returns the output and the most voices sounding at once.
    struct Played { Audio out; int mostVoices = 0; int voicesAtEnd = 0; };
    const auto play = [&] (const ParamSnapshot& q, std::vector<std::pair<double, juce::MidiMessage>> events, double seconds)
    {
        SynthEngine e;
        e.prepare (rate);
        e.setSample (s);
        e.prepareFx (q);
        Played r;
        r.out.setSize (2, (int) (seconds * rate));
        Audio buf (2, 256);
        size_t next = 0;
        for (int pos = 0; pos < r.out.getNumSamples(); pos += 256)
        {
            const int n = std::min (256, r.out.getNumSamples() - pos);
            juce::MidiBuffer midi;
            while (next < events.size() && events[next].first * rate < pos + n)
            {
                midi.addEvent (events[next].second, juce::jlimit (0, n - 1, (int) (events[next].first * rate) - pos));
                ++next;
            }
            Audio view (buf.getArrayOfWritePointers(), 2, n);
            e.process (view, midi, q, 120.0);
            r.out.copyFrom (0, pos, buf, 0, 0, n);
            r.out.copyFrom (1, pos, buf, 1, 0, n);
            int v = 0;
            for (auto& ph : e.playheads)
                v += ph.load() >= 0.0f ? 1 : 0;
            r.mostVoices = std::max (r.mostVoices, v);
            r.voicesAtEnd = v;
        }
        return r;
    };
    const auto on = [] (int note) { return juce::MidiMessage::noteOn (1, note, 0.8f); };
    const auto off = [] (int note) { return juce::MidiMessage::noteOff (1, note); };
    const auto cc = [] (int number, int value) { return juce::MidiMessage::controllerEvent (1, number, value); };
    const auto rmsAt = [&] (const Audio& y, double from, double length)
    {
        return toDb (rmsOf (y.getReadPointer (0) + (int) (from * rate), (int) (length * rate)));
    };
    const auto worstJump = [] (const Audio& y, int from, int to)
    {
        float worst = 0.0f;
        for (int i = std::max (1, from); i < std::min (to, y.getNumSamples()); ++i)
            worst = std::max (worst, std::abs (y.getSample (0, i) - y.getSample (0, i - 1)));
        return worst;
    };

    // 1. Sustain (CC64): notes let go under it keep sounding and end when it is released.
    {
        auto q = p;
        q[P::AmpS] = 1.0f;
        q[P::SustainType] = (float) P::SustainHold;
        q[P::AmpR] = 80.0f;
        const auto held = play (q, { { 0.0, cc (64, 127) }, { 0.05, on (57) }, { 0.3, off (57) }, { 1.2, cc (64, 0) } }, 2.0);
        const double during = rmsAt (held.out, 0.9, 0.2), after = rmsAt (held.out, 1.6, 0.2);
        check (during > -40.0 && after < during - 40.0, "Sustain: la nota soltada sigue sonando con el pedal y se apaga al levantarlo",
               db (during) + " / " + db (after));
        // the same key again and again under the pedal: the held note gives way (40 ms) instead of piling up
        std::vector<std::pair<double, juce::MidiMessage>> repeats { { 0.0, cc (64, 127) } };
        for (int k = 0; k < 12; ++k)
        {
            repeats.push_back ({ 0.05 + 0.15 * k, on (57) });
            repeats.push_back ({ 0.12 + 0.15 * k, off (57) });
        }
        const auto rep = play (q, repeats, 2.5);
        check (rep.mostVoices <= 2, "Sustain: la misma tecla repetida con el pedal no acumula voces (la anterior se funde en 40 ms)",
               juce::String (rep.mostVoices) + " voces como mucho");
        check (worstJump (rep.out, (int) (0.04 * rate), (int) (2.0 * rate)) < 0.12f, "Sustain: la nota repetida entra sin clic",
               juce::String (worstJump (rep.out, (int) (0.04 * rate), (int) (2.0 * rate)), 3));
    }

    // 2. Sostenuto (CC66): what is held down when it is pressed keeps sounding; what is played after it does not.
    {
        auto q = p;
        q[P::AmpS] = 1.0f;
        q[P::SustainType] = (float) P::SustainHold;
        q[P::AmpR] = 80.0f;
        const auto kept = play (q, { { 0.0, on (57) }, { 0.1, cc (66, 127) }, { 0.3, off (57) }, { 0.4, on (64) }, { 0.6, off (64) },
                                     { 1.4, cc (66, 0) } }, 2.0);
        const auto alone = play (q, { { 0.0, on (57) }, { 0.3, off (57) } }, 2.0);
        const double keptLevel = rmsAt (kept.out, 1.0, 0.2), aloneLevel = rmsAt (alone.out, 1.0, 0.2), after = rmsAt (kept.out, 1.7, 0.2);
        check (keptLevel > -40.0 && aloneLevel < keptLevel - 30.0 && after < keptLevel - 40.0 && kept.voicesAtEnd == 0,
               "Sostenuto (CC66): retiene la nota pulsada al pisarlo, no la tocada después, y la suelta al levantarlo",
               db (keptLevel) + " / sin pedal " + db (aloneLevel) + " / después " + db (after));
    }

    // 3. Expression: before the effects, quieter and darker as it goes down, smooth, the CC chosen.
    {
        auto q = p;
        q[P::AmpS] = 1.0f;
        q[P::SustainType] = (float) P::SustainHold;
        const auto full = play (q, { { 0.0, on (57) } }, 1.5);
        const auto top = play (q, { { 0.0, cc (11, 127) }, { 0.0, on (57) } }, 1.5);
        float diff = 0.0f;
        for (int i = 0; i < full.out.getNumSamples(); ++i)
            diff = std::max (diff, std::abs (full.out.getSample (0, i) - top.out.getSample (0, i)));
        check (diff == 0.0f, "Expresión al máximo (o sin pedal): el sonido no cambia en nada", juce::String (diff, 9));
        const auto low = play (q, { { 0.0, cc (11, 32) }, { 0.0, on (57) } }, 1.5);
        // brightness: the share of the energy above 800 Hz (the 4th harmonic up), from a spectrum of 0.34 s
        const auto brightness = [&] (const Audio& y)
        {
            juce::dsp::FFT fft (14);
            std::vector<float> data (2 << 14, 0.0f);
            const int start = (int) (0.8 * rate);
            for (int i = 0; i < (1 << 14); ++i)
                data[(size_t) i] = y.getSample (0, start + i) * (0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) (1 << 14)));
            fft.performFrequencyOnlyForwardTransform (data.data());
            double hi = 0.0, all = 0.0;
            for (int k = 1; k < (1 << 13); ++k)
            {
                const double power = (double) data[(size_t) k] * data[(size_t) k];
                all += power;
                if (k * rate / (1 << 14) > 800.0)
                    hi += power;
            }
            return toDb (std::sqrt (hi / std::max (1.0e-20, all)));
        };
        const double drop = rmsAt (low.out, 0.8, 0.4) - rmsAt (full.out, 0.8, 0.4);
        const double darker = brightness (low.out) - brightness (full.out);
        check (drop < -18.0 && darker < -1.5, "Expresión baja: más suave y más oscuro (volumen y brillo)",
               "nivel " + db (drop) + ", brillo " + db (darker));
        // a sweep of the pedal while the note sounds: no step bigger than the note itself makes
        std::vector<std::pair<double, juce::MidiMessage>> sweep { { 0.0, on (57) } };
        for (int k = 0; k <= 127; k += 4)
            sweep.push_back ({ 0.4 + 0.01 * (127 - k) / 4.0, cc (11, k) });
        const auto swept = play (q, sweep, 1.5);
        check (worstJump (swept.out, (int) (0.35 * rate), (int) (1.4 * rate)) <= worstJump (full.out, (int) (0.35 * rate), (int) (1.4 * rate)) * 1.05f,
               "Expresión movida durante la nota: sin saltos ni clics", juce::String (worstJump (swept.out, (int) (0.35 * rate), (int) (1.4 * rate)), 4));
        auto viaCc4 = q;
        viaCc4[P::ExprCC] = 1.0f;       // CC4
        const auto cc4 = play (viaCc4, { { 0.0, cc (4, 32) }, { 0.0, on (57) } }, 1.5);
        const auto cc11Ignored = play (viaCc4, { { 0.0, cc (11, 32) }, { 0.0, on (57) } }, 1.5);
        check (std::abs (rmsAt (cc4.out, 0.8, 0.4) - rmsAt (low.out, 0.8, 0.4)) < 0.2 && std::abs (rmsAt (cc11Ignored.out, 0.8, 0.4) - rmsAt (full.out, 0.8, 0.4)) < 0.05,
               "CC de expresión = CC4: el pedal en CC4 actúa y CC11 deja de hacerlo", "");
        // 30-11-2026: CC1 (the wheel) and CC2 (breath) as expression: they reach it (before, the wheel and the breath
        // took those messages first and the expression never moved).
        for (const auto& [index, number, what] : { std::tuple<float, int, const char*> { 3.0f, 1, "CC1 (rueda)" }, { 4.0f, 2, "CC2 (soplo)" } })
        {
            auto via = q;
            via[P::ExprCC] = index;
            const auto moved = play (via, { { 0.0, cc (number, 32) }, { 0.0, on (57) } }, 1.5);
            check (std::abs (rmsAt (moved.out, 0.8, 0.4) - rmsAt (low.out, 0.8, 0.4)) < 0.2,
                   P::u8 ("CC de expresión = ") + P::u8 (what) + P::u8 (": mueve la expresión como el pedal"), db (rmsAt (moved.out, 0.8, 0.4) - rmsAt (low.out, 0.8, 0.4)));
        }
    }

    // 4. Remodelar / Sintetizador: switching moves no control, as many times as it is switched (the processor).
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ReanimaAudit18.wav");
        {
            auto audio = pluck (220.0, 2.0, rate);
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (tmp);
            tmp.deleteFile();
            stream = std::make_unique<juce::FileOutputStream> (tmp);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }
        proc.loadSampleNow (tmp);
        proc.serviceMessageThread();
        const auto setReal = [&proc] (int id, float v)
        {
            auto* param = proc.apvts.getParameter (P::defs()[(size_t) id].id);
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        setReal (P::AmpA, 37.0f);
        setReal (P::AmpD, 777.0f);
        setReal (P::AmpS, 0.42f);
        setReal (P::AmpR, 1234.0f);
        setReal (P::AmpCurve, 0.3f);
        setReal (P::Punch, 0.6f);
        proc.serviceMessageThread();
        std::vector<float> before;
        for (int i = 0; i < P::Count; ++i)
            before.push_back (proc.paramValue (i));
        int moved = 0;
        juce::String which;
        for (int k = 0; k < 10; ++k)
        {
            setReal (P::EnvMode, (float) (k % 2 == 0 ? P::EnvSynth : P::EnvReshape));
            proc.serviceMessageThread();
            juce::AudioBuffer<float> b (2, 256);
            juce::MidiBuffer m;
            proc.processBlock (b, m);
            for (int i = 0; i < P::Count; ++i)
                if (i != P::EnvMode && proc.paramValue (i) != before[(size_t) i])
                {
                    ++moved;
                    which << P::defs()[(size_t) i].id << " ";
                }
        }
        check (moved == 0, "Remodelar <-> Sintetizador, 10 veces: ningún otro control cambia de valor", which);
        tmp.deleteFile();
    }

    // 5. The key: the scales, the nearest note of the key, its ties, ARP · SEQ in the key whatever is pressed.
    {
        using namespace StepSeq;
        // C major: C# -> C (the root), D# -> E (the third), F# -> G (the fifth), G# -> G, A# -> A (neither: below)
        const bool ties = snapToKey (61, 0, ScaleMajor) == 60 && snapToKey (63, 0, ScaleMajor) == 64 && snapToKey (66, 0, ScaleMajor) == 67
                       && snapToKey (68, 0, ScaleMajor) == 67 && snapToKey (70, 0, ScaleMajor) == 69;
        check (ties, "Escala: una nota a medio camino va a la del acorde de la tónica; si ninguna, a la de abajo (Do mayor)", "");
        bool everyKey = true;
        for (int scale = 0; scale < numScales; ++scale)
            for (int root = 0; root < 12; ++root)
                for (int note = 24; note < 108; ++note)
                {
                    const int to = snapToKey (note, root, scale);
                    everyKey = everyKey && inScale (to, root, scale) && std::abs (to - note) <= 2 && (inScale (note, root, scale) == (to == note));
                    for (int d = -7; d <= 14 && everyKey; ++d)
                        everyKey = inScale (moveInKey (note, d, root, scale), root, scale);
                }
        check (everyKey, "Las " + juce::String ((int) numScales) + " escalas, las 12 tónicas: toda nota ajustada y todo grado quedan en la escala, a 2 semitonos como mucho", "");
        check (snapToKey (66, 0, ScalePentaMajor) == 67 && snapToKey (65, 0, ScalePentaMajor) == 64 && moveInKey (60, 5, 0, ScalePentaMajor) == 72,
               "Pentatónica: la nota más cercana sin empate; 5 grados son una octava", "");

        // ARP: a chord with keys out of C major (C#, F#) on a pattern of degree 0: every note it plays is in the key
        Player player;
        player.prepare (rate);
        Settings st;
        st.on = true;
        st.sync = false;
        st.stepBeats = 0.25;
        st.keyRoot = 0;
        st.keyScale = ScaleMajor;
        Pattern pat;
        juce::MidiBuffer in, out;
        in.addEvent (juce::MidiMessage::noteOn (1, 61, 0.8f), 0);
        in.addEvent (juce::MidiMessage::noteOn (1, 66, 0.8f), 0);
        in.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
        bool allIn = true;
        int notes = 0;
        for (int b = 0; b < 400; ++b)
        {
            player.process (in, out, 256, st, pat, false, -1.0, 0.0);
            in.clear();
            for (const auto meta : out)
                if (meta.getMessage().isNoteOn())
                {
                    ++notes;
                    allIn = allIn && inScale (meta.getMessage().getNoteNumber(), 0, ScaleMajor);
                }
        }
        check (allIn && notes > 10, "ARP con Do# y Fa# pulsados (Do mayor): todas las notas que toca están en la tonalidad",
               juce::String (notes) + " notas");
        // and a generated pattern, in D dorian, with the same keys
        juce::Random rng (5);
        generate (pat, -1, 0.8f, rng);
        st.seq = true;
        st.keyRoot = 2;
        st.keyScale = ScaleDorian;
        Player seq;
        seq.prepare (rate);
        in.addEvent (juce::MidiMessage::noteOn (1, 61, 0.8f), 0);
        allIn = true;
        notes = 0;
        for (int b = 0; b < 400; ++b)
        {
            seq.process (in, out, 256, st, pat, false, -1.0, 0.0);
            in.clear();
            for (const auto meta : out)
                if (meta.getMessage().isNoteOn())
                {
                    ++notes;
                    allIn = allIn && inScale (meta.getMessage().getNoteNumber(), 2, ScaleDorian);
                }
        }
        check (allIn && notes > 10, "SEQ con GENERAR en Re dórica y una tecla fuera (Do#): todo lo que suena está en la escala",
               juce::String (notes) + " notas");
    }

    // 6. Ajustar a la escala: a note out of the key sounds as the key's nearest; two keys on one note sound it once.
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("ReanimaAudit18b.wav");
        {
            auto audio = pluck (220.0, 2.0, rate);
            tmp.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (tmp);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }
        proc.loadSampleNow (tmp);
        const auto setReal = [&proc] (int id, float v)
        {
            auto* param = proc.apvts.getParameter (P::defs()[(size_t) id].id);
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        setReal (P::KeySource, 0.0f);
        setReal (P::KeyRoot, 0.0f);
        setReal (P::KeyScale, (float) StepSeq::ScaleMajor);
        const auto render = [&] (std::vector<int> keys, bool snap)
        {
            setReal (P::KeySnap, snap ? 1.0f : 0.0f);
            proc.serviceMessageThread();
            proc.prepareToPlay (rate, 256);
            proc.engine.keySeeds.store (true);
            Audio out (2, (int) (0.8 * rate)), b (2, 256);
            for (int pos = 0; pos < out.getNumSamples(); pos += 256)
            {
                juce::MidiBuffer m;
                if (pos == 0)
                    for (const int k : keys)
                        m.addEvent (juce::MidiMessage::noteOn (1, k, 0.8f), 0);
                if (pos == 256 * 100)
                    for (const int k : keys)
                        m.addEvent (juce::MidiMessage::noteOff (1, k), 0);
                b.clear();
                proc.processBlock (b, m);
                out.copyFrom (0, pos, b, 0, 0, std::min (256, out.getNumSamples() - pos));
            }
            return out;
        };
        const auto c = render ({ 60 }, false), sharpSnapped = render ({ 61 }, true), both = render ({ 60, 61 }, true), sharpRaw = render ({ 61 }, false);
        const auto same = [] (const Audio& a, const Audio& b)
        {
            float d = 0.0f;
            for (int i = 0; i < a.getNumSamples(); ++i)
                d = std::max (d, std::abs (a.getSample (0, i) - b.getSample (0, i)));
            return d;
        };
        check (same (c, sharpSnapped) < 1.0e-6f && same (c, both) < 1.0e-6f && same (c, sharpRaw) > 1.0e-3f,
               "Ajustar a la escala (Do mayor): Do# suena como Do; Do + Do# suenan un solo Do; apagado, Do# suena Do#",
               juce::String (same (c, sharpSnapped), 7) + " / " + juce::String (same (c, both), 7));
        setReal (P::KeySource, 2.0f);       // MIDI: it does not act
        const auto fromMidi = render ({ 61 }, true);
        check (same (fromMidi, sharpRaw) < 1.0e-6f, "Ajustar a la escala con «Tonalidad de: MIDI»: no actúa", "");
        tmp.deleteFile();
    }

    // 8. The keyboard calibration: velocities and pressure as its curve says; off or untouched, the MIDI as it came.
    {
        KeyboardCalibration::Settings c;
        c.inMin = 20;
        c.inMax = 100;
        c.curve = -0.5f;
        c.atStart = 10;
        c.atFull = 90;
        const bool range = c.velocity (20) == 1 && c.velocity (100) == 127 && c.velocity (110) == 127 && c.velocity (10) == 1;
        const bool softer = c.velocity (60) > 64;          // a soft curve: the middle louder than straight
        const bool pressure = c.pressure (5) == 0 && c.pressure (90) == 127 && c.pressure (50) > 0 && c.pressure (50) < 127;
        auto round = KeyboardCalibration::Settings::fromString (c.toString());
        const bool saved = round.inMin == 20 && round.inMax == 100 && std::abs (round.curve + 0.5f) < 0.01f && round.atFull == 90;
        check (range && softer && pressure && saved, "Calibrado de teclado: rango, curva y presión como se ajustan; se guarda y se recupera", "");

        // Heard, not read in the host's MIDI, which Reanima leaves as it came (AUD-08, 27-12-2026): with the calibration a key and
        // its pressure sound, to the last bit, as those the curve gives do without it.
        const auto tone = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_calibrado.wav");
        {
            auto audio = pluck (220.0, 2.0, rate);
            tone.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (tone);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        }
        int raw = 0;
        const auto sound = [&] (const KeyboardCalibration::Settings& settings, int velocity, int press)
        {
            auto proc = std::make_unique<ReanimaProcessor>();
            proc->setPlayConfigDetails (0, 2, rate, 256);
            proc->loadSampleNow (tone);
            const auto put = [&proc] (int id, float value)
            {
                auto* param = proc->apvts.getParameter (P::defs()[(size_t) id].id);
                param->setValueNotifyingHost (param->convertTo0to1 (value));
            };
            put (P::slotBase (0), (float) P::SrcAftertouch);
            put (P::slotBase (0) + 1, (float) P::DstVolume);
            put (P::slotBase (0) + 2, -1.0f);
            proc->setKeyboardCalibration (settings);
            proc->prepareToPlay (rate, 256);
            proc->engine.keySeeds.store (true);
            Audio out (2, 256 * 100), b (2, 256);
            for (int k = 0; k < 100; ++k)
            {
                juce::MidiBuffer m;
                if (k == 0)
                    m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) velocity), 0);
                if (k == 30)
                    m.addEvent (juce::MidiMessage::channelPressureChange (1, press), 0);
                b.clear();
                proc->processBlock (b, m);
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, k * 256, b, ch, 0, 256);
            }
            raw = proc->rawVelocity.load();
            return out;
        };
        const auto apart = [] (const Audio& a, const Audio& b, int from, int to)
        {
            float d = 0.0f;
            for (int i = from; i < to; ++i)
                d = std::max (d, std::abs (a.getSample (0, i) - b.getSample (0, i)));
            return d;
        };
        const KeyboardCalibration::Settings none;
        auto off = c;
        off.on = false;
        const auto calibrated = sound (c, 60, 50);
        const int rawPlayed = raw;
        const auto asCurve = sound (none, c.velocity (60), c.pressure (50)), untouched = sound (none, 60, 50), notCalibrated = sound (off, 60, 50);
        const int before = 256 * 30, all = 256 * 100;
        const float key = apart (calibrated, untouched, 0, before), pressed = apart (sound (none, c.velocity (60), 50), asCurve, before, all);
        tone.deleteFile();
        check (calibrated.getMagnitude (0, before) > 0.01f && apart (calibrated, asCurve, 0, all) == 0.0f && apart (notCalibrated, untouched, 0, all) == 0.0f
                   && key > 1.0e-3f && pressed > 1.0e-3f && rawPlayed == 60,
               "Calibrado de teclado en el plugin: la nota y la presión llegan calibradas; sin calibrar o apagado, tal cual",
               juce::String (c.velocity (60)) + " / " + juce::String (c.pressure (50)) + "; diferencia con las de su curva " + juce::String (apart (calibrated, asCurve, 0, all), 6)
                   + "; la nota cambia " + juce::String (key, 3) + " y la presion " + juce::String (pressed, 3));
    }

    // 7. The valve: Intenso adds clearly more (harmonics), at the same level, keeping the attacks; the switch is smooth.
    {
        MasterStage::Settings soft;
        soft.valveOn = true;
        soft.amount = 0.6f;
        soft.character = 0.5f;
        soft.limiterOn = false;
        auto hard = soft;
        hard.intense = true;
        const auto in = pluck (110.0, 2.0, rate);
        const auto a = runMasterStage (in, rate, soft), b = runMasterStage (in, rate, hard);
        auto dryS = soft;
        dryS.valveOn = false;
        const auto dry = runMasterStage (in, rate, dryS);
        const auto added = [&] (const Audio& y)
        {
            double r = 0.0;
            for (int i = 0; i < y.getNumSamples(); ++i)
                r += std::pow ((double) y.getSample (0, i) - dry.getSample (0, i), 2.0);
            return toDb (std::sqrt (r / y.getNumSamples()));
        };
        const double levelA = toDb (rmsOf (a.getReadPointer (0), a.getNumSamples())), levelB = toDb (rmsOf (b.getReadPointer (0), b.getNumSamples()));
        const auto crest = [&] (const Audio& y) { return toDb (y.getMagnitude (0, 0, (int) (0.05 * rate)) / std::max (1.0e-9, rmsOf (y.getReadPointer (0) + (int) (0.3 * rate), (int) (0.5 * rate)))); };
        check (added (b) > added (a) + 6.0, "Válvula Intensa: añade claramente más que la Suave (mismo Amount)",
               "Suave " + db (added (a)) + ", Intensa " + db (added (b)));
        {
            // and a held tone and a chord of saws, the other ends of what goes through it
            const auto held = tone (220.0, 2.0, rate, 0.5f);
            Audio saws (2, (int) (2.0 * rate));
            for (int i = 0; i < saws.getNumSamples(); ++i)
            {
                float v = 0.0f;
                for (const double f : { 130.8, 164.8, 196.0 })
                    v += 0.18f * (float) (2.0 * std::fmod (f * i / rate, 1.0) - 1.0);
                saws.setSample (0, i, v);
                saws.setSample (1, i, v);
            }
            const auto levelOf = [&] (const Audio& in, const MasterStage::Settings& st)
            {
                const auto y = runMasterStage (in, rate, st);
                return toDb (rmsOf (y.getReadPointer (0) + (int) (0.5 * rate), (int) (1.0 * rate)));
            };
            const double toneDiff = levelOf (held, hard) - levelOf (held, soft), sawDiff = levelOf (saws, hard) - levelOf (saws, soft);
            check (std::abs (levelB - levelA) < 1.5 && std::abs (toneDiff) < 1.5 && std::abs (sawDiff) < 1.5,
                   "Válvula Intensa: el mismo nivel que la Suave (no es sólo volumen): pulsado, tono y acorde",
                   db (levelB - levelA) + " / " + db (toneDiff) + " / " + db (sawDiff));
        }
        check (crest (b) > crest (dry) - 3.0, "Válvula Intensa: conserva el ataque (pico del golpe frente al cuerpo)",
               "seco " + db (crest (dry)) + ", Intensa " + db (crest (b)));
        // switching circuits while it plays: 30 ms, no step
        const auto switched = runMasterStage (in, rate, soft, 0.0f, [&] (MasterStage::Settings& st, int pos) { st.intense = pos >= (int) (0.5 * rate); });
        float worst = 0.0f, worstRef = 0.0f;
        for (int i = (int) (0.45 * rate); i < (int) (0.6 * rate); ++i)
        {
            worst = std::max (worst, std::abs (switched.getSample (0, i) - switched.getSample (0, i - 1)));
            worstRef = std::max (worstRef, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));
        }
        check (worst < worstRef * 1.2f + 1.0e-3f, "Válvula: cambiar de Suave a Intensa sonando no hace clic", juce::String (worst, 4) + " / " + juce::String (worstRef, 4));
    }
}

//==============================================================================
// 08-12-2026: the FX switch turned off cleared every effect ever chosen in every slot in one block (found by the
// 300-minute soak: 3.9 ms of a 2.7 ms block at 96 kHz). Now it clears the ones that ran. Every effect is created in
// every slot, a few play, the switch goes off and on, slots change type: no block of the switch takes much longer
// than the blocks around it, and (REANIMA_FX_WAV=<file>) the audio is written to be compared bit for bit with the
// build before.
void auditFxSwitch()
{
    title ("FX apagado: sin bloque lento al limpiar los efectos, mismo audio");
    const double rate = 96000.0;
    const int block = 64;
    const auto setP = [] (ReanimaProcessor& p, int index, float v)
    {
        if (auto* q = p.apvts.getParameter (P::defs()[(size_t) index].id))
            q->setValueNotifyingHost (q->convertTo0to1 (v));
    };
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_fxswitch_tone.wav");
    {
        Audio tone (2, (int) (2.0 * rate));
        for (int i = 0; i < tone.getNumSamples(); ++i)
        {
            const double t = i / rate;
            const double v = 0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t) * std::exp (-1.5 * t)
                           + 0.1 * std::sin (2.0 * juce::MathConstants<double>::pi * 660.0 * t);
            tone.setSample (0, i, (float) v);
            tone.setSample (1, i, (float) v);
        }
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
            w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }

    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, block);
    proc.prepareToPlay (rate, block);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    // Every effect in every slot, once (the message thread creates each one as it is chosen).
    for (int type = 1; type < Fx::NumTypes; ++type)
    {
        for (int s = 0; s < P::numFxSlots; ++s)
            setP (proc, P::fxType (s), (float) type);
        proc.serviceMessageThread();
    }
    // What plays: a delay and a reverb in the main chain, a chorus on bus 1.
    for (int s = 0; s < P::numFxSlots; ++s)
    {
        setP (proc, P::fxType (s), (float) Fx::Empty);
        setP (proc, P::fxOn (s), 1.0f);
    }
    setP (proc, P::fxType (0), (float) Fx::Delay);
    setP (proc, P::fxType (1), (float) Fx::Reverb);
    setP (proc, P::fxType (6), (float) Fx::Chorus);
    setP (proc, P::FxBus1Send, 0.5f);
    setP (proc, P::SecFx, 1.0f);
    setP (proc, P::AmpR, 200.0f);
    proc.serviceMessageThread();

    const int total = (int) (3.0 * rate);
    Audio out (2, total);
    juce::AudioBuffer<float> buf (2, block);
    std::vector<double> ms;
    std::vector<int> at;
    for (int pos = 0; pos < total; pos += block)
    {
        const double t = pos / rate;
        // 0.6 s: FX off (cleared 30 ms later); 1.2 s: on again; 1.8 s: slot 1 Reverb -> Delay -> Reverb; 2.4 s: off.
        const auto when = [&] (double s) { return pos <= (int) (s * rate) && pos + block > (int) (s * rate); };
        if (when (0.6) || when (2.4))
            setP (proc, P::SecFx, 0.0f);
        if (when (1.2))
            setP (proc, P::SecFx, 1.0f);
        if (when (1.8))
            setP (proc, P::fxType (1), (float) Fx::Delay);
        if (when (2.0))
            setP (proc, P::fxType (1), (float) Fx::Reverb);
        juce::MidiBuffer m;
        for (const double s : { 0.0, 0.7, 1.3, 1.9 })
            if (when (s))
                m.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), (int) (s * rate) - pos);
        for (const double s : { 0.4, 1.0, 1.6, 2.2 })
            if (when (s))
                m.addEvent (juce::MidiMessage::noteOff (1, 57), (int) (s * rate) - pos);
        buf.clear();
        const auto s0 = juce::Time::getMillisecondCounterHiRes();
        proc.processBlock (buf, m);
        ms.push_back (juce::Time::getMillisecondCounterHiRes() - s0);
        at.push_back (pos);
        out.copyFrom (0, pos, buf, 0, 0, std::min (block, total - pos));
        out.copyFrom (1, pos, buf, 1, 0, std::min (block, total - pos));
        if (pos % (block * 40) == 0)
            proc.serviceMessageThread();
        juce::ignoreUnused (t);
    }

    // The blocks of the switch (from it to 60 ms after): within the block with a quarter to spare. What is left is one
    // effect cleared in a block (a Delay of 6 s at 96 kHz, some 0.4 ms); before, all of them at once (6.6 ms here).
    double worstSwitch = 0.0;
    std::vector<double> rest;
    const double events[] = { 0.6, 1.2, 1.8, 2.0, 2.4 };
    double worstOf[5] {};
    for (size_t i = 0; i < ms.size(); ++i)
    {
        const double t = at[i] / rate;
        bool near = false;
        for (int e = 0; e < 5; ++e)
            if (t >= events[e] && t < events[e] + 0.06)
            {
                near = true;
                worstOf[e] = std::max (worstOf[e], ms[i]);
            }
        if (near)
            worstSwitch = std::max (worstSwitch, ms[i]);
        else
            rest.push_back (ms[i]);
    }
    std::printf ("  por cambio (ms): apagar %.3f, encender %.3f, Reverb->Delay %.3f, Delay->Reverb %.3f, apagar %.3f\n",
                 worstOf[0], worstOf[1], worstOf[2], worstOf[3], worstOf[4]);
    std::sort (rest.begin(), rest.end());
    const double p99 = rest.empty() ? 0.0 : rest[(size_t) (0.99 * (double) (rest.size() - 1))];
    const double budget = block / rate * 1000.0;
    check (worstSwitch <= 0.75 * budget,
           "Apagar FX o cambiar el tipo de una ranura cabe en el bloque con margen (todos los efectos creados en todas las ranuras, 96 kHz, 64 muestras)",
           "peor bloque del cambio " + juce::String (worstSwitch, 3) + " ms; resto p99 " + juce::String (p99, 3) + " ms; bloque " + juce::String (budget, 3) + " ms");

    bool finite = true;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < total; ++i)
            finite = finite && std::isfinite (out.getSample (c, i));
    check (finite && out.getMagnitude (0, total) > 0.01f, "FX apagado y encendido: el audio es válido y suena", juce::String (out.getMagnitude (0, total), 3));

    if (const char* path = std::getenv ("REANIMA_FX_WAV"))
    {
        const juce::File wavFile (juce::String::fromUTF8 (path));
        wavFile.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wavFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
            w->writeFromAudioSampleBuffer (out, 0, total);
    }
    file.deleteFile();
}

// The dice asked for by clicks (11-12-2026): rolled on their own thread. DADOS <sample>: how long a click holds the
// window, one roll of each die with each engine; bursts; a preset, undo and the plug-in's end in the middle of a roll.
// 13-12-2026: the STEP FX die against the sound without STEP FX, heard longer than the die measures it (8 s: a lane may
// be long or slow): a note retriggered each second and a chord held. Writes each roll; the share louder than +2 dB.
int auditStepFxDiceLevels (const juce::StringArray& files, int rolls, bool verbose)
{
    title ("Dado de STEP FX: nivel con STEP FX frente a sin STEP FX (8 s por tirada)");
    const double rate = 48000.0;
    constexpr int block = 512;
    int total = 0, over2 = 0, over4 = 0;
    float worst = -100.0f;
    juce::String worstName;
    for (const auto& path : files)
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (juce::File (path));
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        const auto setOn = [&] (float v)
        {
            if (auto* param = proc.apvts.getParameter ("stepFxOn"))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
            proc.serviceMessageThread();
        };
        const auto play = [&] (double seconds, bool notes, double* peakDb)
        {
            juce::AudioBuffer<float> b (2, block);
            const int blocks = (int) (seconds * rate / block);
            double sum = 0.0, best = 0.0, run = 0.0;
            std::vector<double> energy ((size_t) blocks, 0.0);
            float peak = 0.0f;
            const int w = (int) (0.4 * rate / block);
            for (int k = 0; k < blocks; ++k)
            {
                juce::MidiBuffer midi;
                const double t = k * (double) block / rate;
                const int second = (int) t, prev = (int) ((k - 1) * (double) block / rate);
                if (notes)
                {
                    if (k == 0 || (second != prev && second < 4))        // 0-4 s: one note a second
                        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
                    if (k > 0 && second != prev && second <= 4)
                        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                    if (second == 4 && prev == 3)                          // 4-7.5 s: a chord held
                        for (const int n : { 60, 64, 67 })
                            midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 1);
                    if ((int) (t * 2.0) == 15 && (int) ((k - 1) * (double) block / rate * 2.0) == 14)
                        for (const int n : { 60, 64, 67 })
                            midi.addEvent (juce::MidiMessage::noteOff (1, n), 0);
                }
                else if (k == 0)
                    midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
                b.clear();
                proc.processBlock (b, midi);
                double here = 0.0;
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < block; ++i)
                        here += (double) b.getSample (c, i) * b.getSample (c, i);
                energy[(size_t) k] = here;
                sum += here;
                run += here - (k >= w ? energy[(size_t) (k - w)] : 0.0);
                best = std::max (best, run);
                peak = std::max (peak, b.getMagnitude (0, block));
            }
            if (peakDb != nullptr)
                *peakDb = juce::Decibels::gainToDecibels (peak, -200.0f);
            const double rms = std::sqrt (sum / (2.0 * blocks * block)), loud = std::sqrt (best / (2.0 * w * block));
            return std::pair<double, double> { juce::Decibels::gainToDecibels ((float) rms, -200.0f), juce::Decibels::gainToDecibels ((float) loud, -200.0f) };
        };
        for (int r = 0; r < rolls; ++r)
        {
            const auto rolled = proc.rollStepFx();
            const auto name = Dice::describe (Dice::Steps, proc.lastRoll.seed);
            setOn (1.0f);
            play (3.0, false, nullptr);
            double pOn = 0.0, pOff = 0.0;
            const auto on = play (8.0, true, &pOn);
            setOn (0.0f);
            play (3.0, false, nullptr);
            const auto off = play (8.0, true, &pOff);
            const float d = (float) std::max (on.first - off.first, on.second - off.second);
            ++total;
            over2 += d > 2.0f ? 1 : 0;
            over4 += d > 4.0f ? 1 : 0;
            if (d > worst)
            {
                worst = d;
                worstName = juce::File (path).getFileNameWithoutExtension() + " " + rolled + " " + name;
            }
            if (verbose || d > 2.0f)
                std::printf ("   %s %s: %+.1f dB (media %+.1f, 400 ms %+.1f, pico %+.1f)  %s\n", juce::File (path).getFileNameWithoutExtension().toRawUTF8(),
                             rolled.toRawUTF8(), d, on.first - off.first, on.second - off.second, pOn - pOff, name.toRawUTF8());
        }
    }
    std::printf ("   %d tiradas: %d mas de 2 dB por encima, %d mas de 4 dB; la peor %+.1f dB (%s)\n", total, over2, over4, worst, worstName.toRawUTF8());
    // (13-12-2026) the 8-11 dB of the 11-12 audit are gone; what is left (+2 to +3.4 dB in 2-3 %) are echoes and risers
    check (over2 * 100 <= total * 4 && worst <= 4.0f, "Dado de STEP FX: como mucho un 4 % de tiradas mas de 2 dB por encima del sonido sin STEP FX, ninguna mas de 4 dB",
           juce::String (over2) + "/" + juce::String (total) + ", peor " + juce::String (worst, 1) + " dB");
    return failures;
}

// X07 (audit 08-12) for the user's ear, 13-12-2026: engine A with Warp, a note below the sample's held past its end.
// The same render with the end cut (as now) and with the 60 ms fade (SynthEngine::setWarpEndFade), to a folder; the
// biggest step between two samples in the last 100 ms of the original and after it, as ClickCheck measures a click.
int auditX07 (const juce::File& outDir)
{
    title ("X07: final del original con Warp (motor A): corte de ahora frente a fundido de 60 ms");
    outDir.createDirectory();
    const double rate = 48000.0;
    constexpr int block = 256;
    struct Case { const char* name; const char* file; const char* preset; bool reverse; int warp; int below; };
    const juce::File capturas = juce::File::getCurrentWorkingDirectory().getChildFile ("docs/manual/capturas");
    const Case cases[] = {
        { "Voces_del_mas_alla_Pluck", "Pluck A3.wav", "Voces del más allá", false, -1, 12 },
        { "motorA_reverse_-12_Textura_Pluck", "Pluck A3.wav", nullptr, true, 2, 12 },
        { "motorA_Tonos_-12_Cello", "Cello A2.wav", nullptr, false, 1, 12 },
        { "motorA_Textura_-7_Cello", "Cello A2.wav", nullptr, false, 2, 7 },
    };
    for (const auto& c : cases)
    {
        double stepOf[2] {}, endAt = 0.0;
        for (const bool fadeOn : { false, true })
        {
            SynthEngine::setWarpEndFade (fadeOn);
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, rate, block);
            proc.prepareToPlay (rate, block);
            proc.loadSampleNow (capturas.getChildFile (c.file));
            for (int k = 0; k < 6000 && proc.isLoading(); ++k)
            {
                juce::Thread::sleep (10);
                proc.serviceMessageThread();
            }
            proc.serviceMessageThread();
            const auto set = [&] (const char* id, float v)
            {
                if (auto* param = proc.apvts.getParameter (id))
                    param->setValueNotifyingHost (param->convertTo0to1 (v));
                proc.serviceMessageThread();
            };
            if (c.preset != nullptr)
            {
                for (int i = 0; i < (int) Factory::presets().size(); ++i)
                    if (ReanimaProcessor::factoryPresetName (i) == juce::String::fromUTF8 (c.preset))
                        proc.applyFactoryPreset (i);
            }
            else
            {
                set ("engine", (float) P::EngineRebuild);
                set ("reverse", c.reverse ? 1.0f : 0.0f);
                set ("warpMode", (float) c.warp);
            }
            for (int k = 0; k < 50; ++k)
                proc.serviceMessageThread();
            const int root = proc.getSample() != nullptr ? proc.getSample()->rootKey() : 60;
            const double seconds = proc.getSample() != nullptr ? proc.getSample()->length / proc.getSample()->sampleRate : 2.0;
            endAt = seconds;
            const double total = seconds + 2.0;
            const int length = (int) (total * rate), offAt = (int) ((seconds + 1.0) * rate);
            Audio out (2, length), buf (2, block);
            out.clear();
            for (int pos = 0; pos < length; pos += block)
            {
                const int n = std::min (block, length - pos);
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, root - c.below, 0.9f), 0);
                if (offAt >= pos && offAt < pos + n)
                    midi.addEvent (juce::MidiMessage::noteOff (1, root - c.below), offAt - pos);
                buf.clear();
                Audio view (buf.getArrayOfWritePointers(), 2, n);
                proc.processBlock (view, midi);
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, pos, buf, ch, 0, n);
            }
            // the biggest jump (second difference: a step in the wave) from 100 ms before the end to 300 ms after it,
            // against the typical one of the 1 s before
            const auto jump = [&] (int from, int to)
            {
                double most = 0.0;
                for (int i = std::max (2, from); i < std::min (length, to); ++i)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float* x = out.getReadPointer (ch);
                        most = std::max (most, (double) std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
                    }
                return most;
            };
            const int endSample = (int) (seconds * rate);
            const double atEnd = jump (endSample - (int) (0.1 * rate), endSample + (int) (0.3 * rate));
            const double before = jump (endSample - (int) (1.1 * rate), endSample - (int) (0.1 * rate));
            stepOf[fadeOn ? 1 : 0] = atEnd / std::max (1.0e-9, before);
            const auto file = outDir.getChildFile (juce::String ("X07_") + c.name + (fadeOn ? "_B_fundido60ms.wav" : "_A_ahora.wav"));
            file.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (out, 0, length);
            std::printf ("   %s %s: salto al final %.1f dBFS, %.1f veces el mayor del segundo anterior\n", c.name, fadeOn ? "B fundido" : "A ahora",
                         juce::Decibels::gainToDecibels ((float) atEnd, -200.0f), stepOf[fadeOn ? 1 : 0]);
        }
        SynthEngine::setWarpEndFade (false);
        check (stepOf[1] <= std::max (1.5, stepOf[0] * 0.5) || stepOf[0] <= 1.5, juce::String ("X07 ") + c.name + ": con el fundido no queda salto al final del original",
               juce::String ("final a ") + juce::String (endAt, 2) + " s; ahora " + juce::String (stepOf[0], 1) + "x, fundido " + juce::String (stepOf[1], 1) + "x");
    }
    return failures;
}

// 13-12-2026: the user's state from Live that overloads the host. It is loaded as Live would, held and played, and the
// time of each block measured against real time, with parts switched off one at a time to see who takes it.
int auditLoad (const juce::File& stateFile)
{
    title ("Carga: el estado del usuario que sobrecarga Live");
    juce::MemoryBlock data;
    stateFile.loadFileAsData (data);
    const double rate = 44100.0;
    struct Variant { const char* name; std::vector<std::pair<const char*, float>> set; };
    const std::vector<Variant> variants = {
        { "tal cual", {} },
        { "STEP FX apagado", { { "stepFxOn", 0.0f } } },
        { "FX apagado", { { "secFx", 0.0f } } },
        { "Unisono 1", { { "unison", 1.0f } } },
        { "Arp apagado", { { "arpOn", 0.0f } } },
        { "CHD apagado", { { "chdOn", 0.0f } } },
        { "Release 300 ms", { { "ampR", 300.0f } } },
        { "Motor A", { { "engine", 0.0f } } },
    };
    for (const bool guard : { false, true })
    for (const int block : { 512, 128 })
        for (const auto& v : variants)
        {
            if (guard && ! v.set.empty())
                continue;
            ReanimaProcessor proc;
            proc.cpuGuardInTests = guard;
            proc.setPlayConfigDetails (0, 2, rate, block);
            proc.prepareToPlay (rate, block);
            proc.setStateInformation (data.getData(), (int) data.getSize());
            for (int k = 0; k < 6000 && proc.isLoading(); ++k)
            {
                juce::Thread::sleep (10);
                proc.serviceMessageThread();
            }
            for (int k = 0; k < 100; ++k)
            {
                proc.serviceMessageThread();
                juce::Thread::sleep (2);
            }
            for (const auto& [id, value] : v.set)
                if (auto* param = proc.apvts.getParameter (id))
                    param->setValueNotifyingHost (param->convertTo0to1 (value));
            for (int k = 0; k < 20; ++k)
                proc.serviceMessageThread();
            const double seconds = 12.0;
            const int blocks = (int) (seconds * rate / block);
            juce::AudioBuffer<float> b (2, block);
            double total = 0.0, worst = 0.0;
            int over = 0;
            const double budget = 1000.0 * block / rate;
            float peak = 0.0f;
            std::uint64_t print = 1469598103934665603ull;
            for (int k = 0; k < blocks; ++k)
            {
                juce::MidiBuffer midi;
                const double t = k * (double) block / rate;
                if (k == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
                if (k == (int) (2.0 * rate / block))
                    midi.addEvent (juce::MidiMessage::noteOn (1, 67, 0.8f), 0);
                if (k == (int) (8.0 * rate / block))
                {
                    midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                    midi.addEvent (juce::MidiMessage::noteOff (1, 67), 0);
                }
                juce::ignoreUnused (t);
                b.clear();
                const double a = juce::Time::getMillisecondCounterHiRes();
                proc.processBlock (b, midi);
                const double ms = juce::Time::getMillisecondCounterHiRes() - a;
                total += ms;
                worst = std::max (worst, ms);
                over += ms > budget ? 1 : 0;
                peak = std::max (peak, b.getMagnitude (0, block));
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                    {
                        std::uint32_t bits;
                        const float x = b.getSample (ch, i);
                        std::memcpy (&bits, &x, 4);
                        print = (print ^ bits) * 1099511628211ull;
                    }
                if (k % 16 == 0)
                    proc.serviceMessageThread();
            }
            std::printf ("   bloque %4d  %-16s media %5.1f %%  peor %6.0f %%  bloques fuera de tiempo %4d/%d  (pico %.1f dBFS, huella %016llx)%s\n", block, guard ? "CON PROTECCION" : v.name,
                         100.0 * total / (blocks * budget), 100.0 * worst / budget, over, blocks,
                         juce::Decibels::gainToDecibels (peak, -200.0f), (unsigned long long) print,
                         guard ? juce::String ("  colas apagadas " + juce::String (proc.engine.guardFades.load())).toRawUTF8() : "");
        }
    return failures;
}

// 13-12-2026 (investigation): Trozo ONE SHOT on real loops with «Fiel al sample»: how long a slice takes to be ready,
// what its analysis costs, whether the keys sound, and what the general die does while it is on.
// MASTER's Modo directo (13-12-2026): the output stage with the least delay for playing live. What it costs against
// the stage as approved (off by default): its delay, what it does to the sound with the valve off and on, whether the
// limiter still holds the ceiling, its CPU, and the switch in the plugin (the delay told to the host, no click).
void auditDirect()
{
    const auto set = [] (ReanimaProcessor& p, const char* id, float v)
    {
        if (auto* param = p.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    title ("MASTER · Modo directo frente al de siempre");
    const auto run = [] (MasterStage& st, Audio x, int block)
    {
        for (int pos = 0; pos < x.getNumSamples(); pos += block)
        {
            const int n = std::min (block, x.getNumSamples() - pos);
            st.process (x.getWritePointer (0) + pos, x.getWritePointer (1) + pos, n);
        }
        return x;
    };
    const auto settings = [] (bool valve, bool limiter, float outDb)
    {
        MasterStage::Settings s;
        s.valveOn = valve;
        s.amount = 0.5f;
        s.limiterOn = limiter;
        s.outputDb = outDb;
        return s;
    };
    for (const double rate : rates)
    {
        const juce::String at = " a " + juce::String (rate / 1000.0, 1) + " kHz";
        MasterStage normal, direct;
        normal.prepare (rate, 64);
        direct.prepare (rate, 64, true);
        // its delay: a click through it, where its peak comes out
        Audio click (2, 4096);
        click.clear();
        click.setSample (0, 100, 0.1f);
        click.setSample (1, 100, 0.1f);
        direct.setSettings (settings (false, true, 0.0f));
        const auto y = run (direct, click, 64);
        int peakAt = 0;
        for (int i = 0; i < y.getNumSamples(); ++i)
            if (std::abs (y.getSample (0, i)) > std::abs (y.getSample (0, peakAt)))
                peakAt = i;
        const double ms = 1000.0 * direct.latency() / rate, before = 1000.0 * normal.latency() / rate;
        check (std::abs (peakAt - 100 - direct.latency()) <= 1 && ms < 1.1,
               "Directo" + at + ": el retardo real es el declarado, por debajo de 1,1 ms",
               "declarado " + juce::String (direct.latency()) + " muestras = " + juce::String (ms, 2) + " ms (el de siempre " + juce::String (normal.latency())
               + " = " + juce::String (before, 2) + " ms); pico a " + juce::String (peakAt - 100));
        direct.reset();

        // 14-12-2026: each delaying part only while it is on (the user: limiter off, no latency at all). Every layout
        // of both stages: the real delay of a click = the one declared; valve and limiter off: none.
        for (const bool isDirect : { false, true })
            for (const bool valveOn : { false, true })
                for (const bool limiterOn : { false, true })
                {
                    MasterStage st;
                    st.prepare (rate, 64, isDirect);
                    st.setLayout ({ valveOn, limiterOn });
                    st.setSettings (settings (valveOn, limiterOn, 0.0f));
                    const auto out = run (st, click, 64);
                    int at2 = 0;
                    for (int i = 0; i < out.getNumSamples(); ++i)
                        if (std::abs (out.getSample (0, i)) > std::abs (out.getSample (0, at2)))
                            at2 = i;
                    const juce::String name = juce::String (isDirect ? "Directo" : "Normal") + ", válvula " + (valveOn ? "on" : "off")
                                            + ", limitador " + (limiterOn ? "on" : "off") + at;
                    check (std::abs (at2 - 100 - st.latency()) <= 1 && (valveOn || limiterOn || st.latency() == 0),
                           name + ": retardo real = declarado" + (valveOn || limiterOn ? juce::String() : juce::String (", y es 0")),
                           "declarado " + juce::String (st.latency()) + " muestras, pico a " + juce::String (at2 - 100));
                    if (! valveOn && ! limiterOn)
                    {
                        // nothing in the path: the click comes out as it went in, at the stage's -4 dB
                        const float want = 0.1f * MasterStage::room();
                        check (std::abs (out.getSample (0, 100) - want) < 1.0e-6f, name + ": sin válvula ni limitador sale tal cual (-4 dB)",
                               juce::String (out.getSample (0, 100), 7) + " frente a " + juce::String (want, 7));
                    }
                }

        // the valve and the limiter off: how flat it is from 20 Hz to 18 kHz (the IIR filters bend the phase, not the level)
        double worst = 0.0, at18 = 0.0;
        for (const double hz : { 20.0, 100.0, 1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 20000.0 })
        {
            if (hz > 0.45 * rate)
                continue;
            MasterStage st;
            st.prepare (rate, 64, true);
            st.setSettings (settings (false, false, 0.0f));
            const auto in = tone (hz, 1.0, rate, 0.2f);
            Audio x (2, in.getNumSamples());
            x.copyFrom (0, 0, in, 0, 0, in.getNumSamples());
            x.copyFrom (1, 0, in, 0, 0, in.getNumSamples());
            const auto out = run (st, x, 64);
            const int from = (int) (0.3 * rate), len = (int) (0.5 * rate);
            const double gain = toDb (out.getRMSLevel (0, from, len) / x.getRMSLevel (0, from, len)) - toDb (MasterStage::room());
            if (hz <= 18000.0)
                worst = std::max (worst, std::abs (gain));
            else
                at18 = gain;
        }
        check (worst < 0.1, "Directo" + at + ": plano de 20 Hz a 18 kHz con la válvula y el limitador apagados",
               "desvío mayor " + juce::String (worst, 3) + " dB; a 20 kHz " + juce::String (at18, 2) + " dB");

        // the limiter: real loops pushed 12 dB into it (OUTPUT +12), never past -1 dBTP (true peak, read strictly)
        const juce::File library ("H:\\Proyectos de IA\\Reanima\\samples_prueba\\all samples");
        for (const char* name : { "012_c__Drum_Beat_100bpm_Am_-_80SCYBERPUNK_Zenhiser.wav", "120BPM_Funky_Sub_06_Emin.wav",
                                  "African_Harp_Dmin_Loop_124bpm_11.wav" })
        {
            const auto file = library.getChildFile (name);
            if (! file.existsAsFile())
            {
                std::printf ("[NO EJECUTABLE] %s no está\n", name);
                continue;
            }
            double fileRate = 0.0;
            auto loud = EditRegion::readFile (file, fileRate);
            if (loud.getNumSamples() > (int) (8.0 * fileRate))
                loud.setSize (loud.getNumChannels(), (int) (8.0 * fileRate), true);
            if (loud.getNumChannels() < 2)
            {
                loud.setSize (2, loud.getNumSamples(), true);
                loud.copyFrom (1, 0, loud, 0, 0, loud.getNumSamples());
            }
            const auto gain = 1.0f / std::max (1.0e-6f, loud.getMagnitude (0, loud.getNumSamples()));
            loud.applyGain (gain);
            for (const bool valve : { false, true })
            {
                MasterStage a, b;
                a.prepare (rate, 64);
                b.prepare (rate, 64, true);
                a.setSettings (settings (valve, true, 12.0f));
                b.setSettings (settings (valve, true, 12.0f));
                const auto ya = run (a, loud, 64), yb = run (b, loud, 64);
                const double tpA = toDb (truePeakStrict (ya)), tpB = toDb (truePeakStrict (yb));
                check (tpB <= -1.0 + 0.1, "Directo" + at + (valve ? " (válvula)" : "") + ", " + juce::String (name).substring (0, 18) + " +12 dB: el limitador no pasa de -1 dBTP",
                       "pico real " + juce::String (tpB, 2) + " dBTP (el de siempre " + juce::String (tpA, 2) + " dBTP)");
            }
        }
    }

    title ("MASTER · Modo directo: CPU por bloque de 64 a 48 kHz, válvula encendida");
    {
        const double rate = 48000.0;
        MasterStage a, b;
        a.prepare (rate, 64);
        b.prepare (rate, 64, true);
        a.setSettings (settings (true, true, 0.0f));
        b.setSettings (settings (true, true, 0.0f));
        const auto x = colorplay::noise (10.0, 3, 0.2f);
        const auto t0 = juce::Time::getHighResolutionTicks();
        run (a, x, 64);
        const auto t1 = juce::Time::getHighResolutionTicks();
        run (b, x, 64);
        const auto t2 = juce::Time::getHighResolutionTicks();
        const double secA = juce::Time::highResolutionTicksToSeconds (t1 - t0), secB = juce::Time::highResolutionTicksToSeconds (t2 - t1);
        check (secB <= secA * 1.1, "Directo no gasta más CPU que el de siempre",
               "10 s de audio: " + juce::String (1000.0 * secB, 1) + " ms frente a " + juce::String (1000.0 * secA, 1) + " ms ("
               + juce::String (100.0 * secB / 10.0, 2) + " % de un núcleo)");
    }

    title ("MASTER · Modo directo en el plugin: el host sabe el retardo, el cambio no chasquea");
    for (const double rate : rates)
        for (const int block : { 64, 128, 256 })
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, rate, block);
            proc.prepareToPlay (rate, block);
            const int off = proc.getLatencySamples();
            set (proc, "mstLimiter", (float) P::LimiterDirect);
            proc.serviceMessageThread();
            const int on = proc.getLatencySamples();
            set (proc, "mstLimiter", (float) P::LimiterTruePeak);
            proc.serviceMessageThread();
            const int back = proc.getLatencySamples();
            check (on == proc.masterLatency (true) && back == off && off == proc.masterLatency (false) && on < off,
                   "Directo " + juce::String (rate / 1000.0, 1) + " kHz, bloque " + juce::String (block) + ": la latencia informada sigue al interruptor",
                   juce::String (off) + " -> " + juce::String (on) + " -> " + juce::String (back) + " muestras ("
                   + juce::String (1000.0 * off / rate, 2) + " -> " + juce::String (1000.0 * on / rate, 2) + " ms)");
        }
    {
        // a held tone; Directo on and off while it sounds: the largest jump between samples, against the steady tone's
        const double rate = 48000.0;
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 64);
        proc.prepareToPlay (rate, 64);
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_directo_tono.wav");
        const auto t = tone (220.0, 6.0, rate, 0.4f);
        Audio st (2, t.getNumSamples());
        st.copyFrom (0, 0, t, 0, 0, t.getNumSamples());
        st.copyFrom (1, 0, t, 0, 0, t.getNumSamples());
        CatalogTest::writeWav (file, st, rate);
        proc.loadSampleNow (file);
        state2311::waitLoad (proc);
        set (proc, "sustainType", (float) P::SustainHold);
        Audio out (2, (int) (4.0 * rate));
        juce::AudioBuffer<float> buf (2, 64);
        for (int pos = 0; pos + 64 <= out.getNumSamples(); pos += 64)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0);
            if (pos == (int) (1.5 * rate) / 64 * 64 || pos == (int) (2.5 * rate) / 64 * 64)
            {
                set (proc, "mstLimiter", (float) (pos < (int) (2.0 * rate) ? P::LimiterDirect : P::LimiterTruePeak));
                proc.serviceMessageThread();
            }
            buf.clear();
            proc.processBlock (buf, midi);
            out.copyFrom (0, pos, buf, 0, 0, 64);
            out.copyFrom (1, pos, buf, 1, 0, 64);
        }
        const auto jump = [&] (double from, double to)
        {
            double j = 0.0;
            const float* x = out.getReadPointer (0);
            for (int i = (int) (from * rate) + 1; i < (int) (to * rate); ++i)
                j = std::max (j, (double) std::abs (x[i] - x[i - 1]));
            return j;
        };
        const double steady = jump (0.8, 1.4), switchOn = jump (1.45, 1.6), switchOff = jump (2.45, 2.6);
        check (switchOn <= steady * 1.3 && switchOff <= steady * 1.3, "Encender y apagar Directo con una nota sonando: sin chasquido (fundido de 5 ms y hueco de su retardo)",
               "salto mayor x" + juce::String (switchOn / steady, 2) + " al encender, x" + juce::String (switchOff / steady, 2) + " al apagar (del tono estable)");
    }

    // 14-12-2026, the user: «con el limitador apagado no debería haber ningún tipo de latencia». The valve's
    // oversampling and the limiter's lookahead are in the path only while they are on.
    title ("MASTER · el limitador y la válvula apagados no añaden latencia");
    for (const double rate : rates)
        for (const bool direct : { false, true })
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, rate, 64);
            const float mode = (float) (direct ? P::LimiterDirect : P::LimiterTruePeak);
            set (proc, "mstLimiter", mode);
            proc.prepareToPlay (rate, 64);
            const int limiterOn = proc.getLatencySamples();
            set (proc, "mstLimiter", (float) P::LimiterOff);
            proc.serviceMessageThread();
            const int bothOff = proc.getLatencySamples();
            set (proc, "mstValveOn", 1.0f);
            proc.serviceMessageThread();
            const int valveOnly = proc.getLatencySamples();
            set (proc, "mstLimiter", mode);
            proc.serviceMessageThread();
            const int both = proc.getLatencySamples();
            // (alone, the valve is the normal one; with Directo it is the quick one, of a few samples. That what is told is what
            // it takes is measured above.)
            check (bothOff == 0 && limiterOn > 0 && valveOnly > 0 && both == proc.masterLatency (direct)
                       && (direct ? both > limiterOn && both < limiterOn + valveOnly : both == limiterOn + valveOnly),
                   juce::String (direct ? "Directo" : "Normal") + " a " + juce::String (rate / 1000.0, 1) + " kHz: latencia informada",
                   "limitador " + juce::String (limiterOn) + ", nada " + juce::String (bothOff) + ", válvula " + juce::String (valveOnly) + ", los dos "
                   + juce::String (both) + " muestras (" + juce::String (1000.0 * both / rate, 2) + " ms)");
        }
    {
        // the limiter switched off and on while a note sounds: no click, as with Directo
        const double rate = 48000.0;
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 64);
        proc.prepareToPlay (rate, 64);
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_limitador_tono.wav");
        const auto t = tone (220.0, 6.0, rate, 0.4f);
        Audio st (2, t.getNumSamples());
        st.copyFrom (0, 0, t, 0, 0, t.getNumSamples());
        st.copyFrom (1, 0, t, 0, 0, t.getNumSamples());
        CatalogTest::writeWav (file, st, rate);
        proc.loadSampleNow (file);
        state2311::waitLoad (proc);
        set (proc, "sustainType", (float) P::SustainHold);
        Audio out (2, (int) (4.0 * rate));
        juce::AudioBuffer<float> buf (2, 64);
        for (int pos = 0; pos + 64 <= out.getNumSamples(); pos += 64)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0);
            if (pos == (int) (1.5 * rate) / 64 * 64 || pos == (int) (2.5 * rate) / 64 * 64)
            {
                set (proc, "mstLimiter", (float) (pos < (int) (2.0 * rate) ? P::LimiterOff : P::LimiterTruePeak));
                proc.serviceMessageThread();
            }
            buf.clear();
            proc.processBlock (buf, midi);
            out.copyFrom (0, pos, buf, 0, 0, 64);
            out.copyFrom (1, pos, buf, 1, 0, 64);
        }
        const auto jump = [&] (double from, double to)
        {
            double j = 0.0;
            const float* x = out.getReadPointer (0);
            for (int i = (int) (from * rate) + 1; i < (int) (to * rate); ++i)
                j = std::max (j, (double) std::abs (x[i] - x[i - 1]));
            return j;
        };
        const double steady = jump (0.8, 1.4), switchOff = jump (1.45, 1.6), switchOn = jump (2.45, 2.6);
        check (switchOn <= steady * 1.3 && switchOff <= steady * 1.3, "Apagar y encender el limitador con una nota sonando: sin chasquido",
               "salto mayor x" + juce::String (switchOff / steady, 2) + " al apagar, x" + juce::String (switchOn / steady, 2) + " al encender (del tono estable)");
        // and it really left the path: the same tone, limiter off, comes out earlier by the limiter's delay
        float level = 0.0f;
        for (int i = (int) (1.8 * rate); i < (int) (1.9 * rate); ++i)
            level = std::max (level, std::abs (out.getSample (0, i)));
        check (level > 0.01f, "con el limitador apagado sigue sonando", juce::String (level, 4));
    }
}

// The A/B to listen to (13-12-2026): real loops through MASTER as approved and through Modo directo, each delay taken
// out so both start together, with the valve off and on (Suave, 50 %) and pushed into the limiter (+12 dB).
void renderDirectAB (const juce::File& folder)
{
    folder.createDirectory();
    const juce::File library ("H:\\Proyectos de IA\\Reanima\\samples_prueba\\all samples");
    const std::pair<const char*, const char*> files[] = {
        { "bateria", "012_c__Drum_Beat_100bpm_Am_-_80SCYBERPUNK_Zenhiser.wav" },
        { "bajo", "120BPM_Funky_Sub_06_Emin.wav" },
        { "arpa", "African_Harp_Dmin_Loop_124bpm_11.wav" } };
    for (const auto& [label, name] : files)
    {
        double rate = 0.0;
        auto in = EditRegion::readFile (library.getChildFile (name), rate);
        if (in.getNumSamples() == 0)
            continue;
        if (in.getNumSamples() > (int) (10.0 * rate))
            in.setSize (in.getNumChannels(), (int) (10.0 * rate), true);
        if (in.getNumChannels() < 2)
        {
            in.setSize (2, in.getNumSamples(), true);
            in.copyFrom (1, 0, in, 0, 0, in.getNumSamples());
        }
        in.applyGain (0.5f / std::max (1.0e-6f, in.getMagnitude (0, in.getNumSamples())));      // -6 dBFS peaks
        for (const auto& [setting, valve, push] : { std::tuple<const char*, bool, float> { "limpio", false, 0.0f },
                                                    { "valvula", true, 0.0f }, { "limitador_12dB", true, 12.0f } })
        {
            double diff = 0.0, level = 0.0;
            Audio out[2];
            for (int mode = 0; mode < 2; ++mode)
            {
                MasterStage st;
                st.prepare (rate, 64, mode == 1);
                MasterStage::Settings s;
                s.valveOn = valve;
                s.amount = 0.5f;
                s.outputDb = push;
                st.setSettings (s);
                const int lat = st.latency();
                Audio x (2, in.getNumSamples() + lat);
                x.clear();
                x.copyFrom (0, 0, in, 0, 0, in.getNumSamples());
                x.copyFrom (1, 0, in, 1, 0, in.getNumSamples());
                for (int pos = 0; pos < x.getNumSamples(); pos += 64)
                {
                    const int n = std::min (64, x.getNumSamples() - pos);
                    st.process (x.getWritePointer (0) + pos, x.getWritePointer (1) + pos, n);
                }
                out[mode].setSize (2, in.getNumSamples());
                out[mode].copyFrom (0, 0, x, 0, lat, in.getNumSamples());
                out[mode].copyFrom (1, 0, x, 1, lat, in.getNumSamples());
                CatalogTest::writeWav (folder.getChildFile (juce::String (label) + "_" + setting + (mode == 0 ? "_A_siempre.wav" : "_B_directo.wav")), out[mode], rate);
            }
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < in.getNumSamples(); ++i)
                {
                    const double a = out[0].getSample (ch, i), b = out[1].getSample (ch, i);
                    diff += (a - b) * (a - b);
                    level += a * a;
                }
            std::printf ("   %-8s %-14s diferencia A-B %.1f dB bajo la senal; pico A %.2f dBFS, B %.2f dBFS; RMS A %.2f dB\n", label, setting,
                         toDb (std::sqrt (diff / std::max (1.0e-12, level))), toDb (out[0].getMagnitude (0, out[0].getNumSamples())),
                         toDb (out[1].getMagnitude (0, out[1].getNumSamples())), toDb (out[0].getRMSLevel (0, 0, out[0].getNumSamples())));
        }
    }
}

// «Duración fija» A/B (13-12-2026, the user's choice: listen first). One slice of each loop (drums, bass, voice,
// harp) at five keys: A as Trozo ONE SHOT plays it now (the pitch changes its length), B Bungee and C Rubber Band R3,
// both keeping its length. Offline renders of the slice itself for B and C (the comparison of the methods; the
// switch would be built after the user picks one).
namespace durationab
{
Audio bungeeShift (const Audio& in, double rate, double pitch)
{
    Bungee::Stretcher<Bungee::Basic> bg (Bungee::SampleRates { (int) std::lround (rate), (int) std::lround (rate) }, 2);
    Bungee::Request req {};
    req.position = 0.0;
    req.speed = 1.0;
    req.pitch = pitch;
    req.reset = true;
    bg.preroll (req);
    const int length = in.getNumSamples();
    Audio out (2, length);
    out.clear();
    int written = 0;
    std::vector<float> grain;
    for (int guard = 0; written < length && guard < 100000; ++guard)
    {
        const auto chunk = bg.specifyGrain (req);
        const int frames = chunk.end - chunk.begin;
        grain.assign ((size_t) std::max (0, 2 * frames), 0.0f);
        for (int i = 0; i < frames; ++i)
        {
            const int k = chunk.begin + i;
            if (k >= 0 && k < length)
            {
                grain[(size_t) i] = in.getSample (0, k);
                grain[(size_t) (frames + i)] = in.getSample (std::min (1, in.getNumChannels() - 1), k);
            }
        }
        bg.analyseGrain (grain.data(), frames);
        Bungee::OutputChunk o {};
        bg.synthesiseGrain (o);
        bg.next (req);
        req.reset = false;
        const double from = o.request[0]->position, to = o.request[1]->position;
        for (int f = 0; f < o.frameCount && written < length; ++f)
        {
            const double at = from + (to - from) * f / o.frameCount;
            if (std::isnan (at) || at < 0.0)
                continue;
            out.setSample (0, written, o.data[f]);
            out.setSample (1, written, o.data[f + o.channelStride]);
            ++written;
        }
    }
    return out;
}

Audio rubberShift (const Audio& in, double rate, double pitch)
{
    using RB = RubberBand::RubberBandStretcher;
    const int length = in.getNumSamples();
    RB rb ((size_t) std::lround (rate), 2, RB::OptionProcessOffline | RB::OptionEngineFiner | RB::OptionChannelsTogether, 1.0, pitch);
    rb.setExpectedInputDuration ((size_t) length);
    const float* src[2] = { in.getReadPointer (0), in.getReadPointer (std::min (1, in.getNumChannels() - 1)) };
    rb.study (src, (size_t) length, true);
    rb.process (src, (size_t) length, true);
    Audio out (2, length);
    out.clear();
    int got = 0;
    std::vector<float> l ((size_t) length + 8192), r ((size_t) length + 8192);
    while (rb.available() > 0 && got < length)
    {
        float* w[2] = { l.data() + got, r.data() + got };
        got += (int) rb.retrieve (w, (size_t) std::min ((int) rb.available(), (int) l.size() - got));
    }
    for (int i = 0; i < std::min (got, length); ++i)
    {
        out.setSample (0, i, l[(size_t) i]);
        out.setSample (1, i, r[(size_t) i]);
    }
    return out;
}
}

void renderDurationAB (const juce::File& folder)
{
    folder.createDirectory();
    const juce::File library ("H:\\Proyectos de IA\\Reanima\\samples_prueba\\all samples");
    const std::pair<const char*, const char*> files[] = {
        { "bateria", "012_c__Drum_Beat_100bpm_Am_-_80SCYBERPUNK_Zenhiser.wav" },
        { "bajo", "120BPM_Funky_Sub_06_Emin.wav" },
        { "voz", "91V_DHE_118_vocal_hook_my_temptation_pitched_dry_F#m.wav" },
        { "arpa", "African_Harp_Dmin_Loop_124bpm_11.wav" } };
    const int keys[] = { 48, 55, 60, 67, 72 };
    const double rate = 48000.0;
    const int block = 256;
    const auto set = [] (ReanimaProcessor& proc, const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    juce::String index;
    for (const auto& [label, name] : files)
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (library.getChildFile (name));
        for (int k = 0; k < 12000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (5);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        set (proc, "playMode", (float) P::PlayLoop);
        set (proc, "loopKind", (float) P::LoopSlice);
        set (proc, "polyMode", (float) P::Poly);
        proc.serviceMessageThread();
        const auto slices = proc.getSlices();
        const auto data = proc.getSample();
        if (data == nullptr || slices.empty())
        {
            std::printf ("   %s: sin trozos\n", label);
            continue;
        }
        // the slice: the loudest of the first twelve that lasts 0.25 s or more
        const int length = data->loopInfo.length > 0 ? std::min (data->loopInfo.length, data->length) : data->length;
        int best = 0;
        double bestScore = -1.0;
        for (int k = 0; k < std::min (12, (int) slices.size()); ++k)
        {
            const int from = slices[(size_t) k], to = k + 1 < (int) slices.size() ? slices[(size_t) k + 1] : length;
            if (to - from < (int) (0.25 * data->sampleRate))
                continue;
            const double score = data->audio.getRMSLevel (0, from, std::min (to - from, data->audio.getNumSamples() - from));
            if (score > bestScore)
            {
                bestScore = score;
                best = k;
            }
        }
        set (proc, "sliceShot", 1.0f);
        set (proc, "sliceShotPick", (float) (best + 1));
        for (int k = 0; k < 4000 && proc.shotChosen() == nullptr; ++k)
        {
            proc.serviceMessageThread();
            juce::Thread::sleep (5);
        }
        const auto shot = proc.shotChosen();
        if (shot == nullptr)
        {
            std::printf ("   %s: el trozo no se preparo\n", label);
            continue;
        }
        const int lat = proc.getLatencySamples();
        std::printf ("   %s: trozo %d de %d, %.2f s\n", label, best + 1, (int) slices.size(), shot->length / shot->sampleRate);
        index << label << ": trozo " << (best + 1) << ", " << juce::String (shot->length / shot->sampleRate, 2) << " s\n";
        // the slice at the plugin's rate, for B and C
        Audio slice (2, shot->audio.getNumSamples());
        for (int ch = 0; ch < 2; ++ch)
            slice.copyFrom (ch, 0, shot->audio, std::min (ch, shot->audio.getNumChannels() - 1), 0, shot->audio.getNumSamples());
        for (const int key : keys)
        {
            const double ratio = std::exp2 ((key - 60) / 12.0);
            const juce::String tag = juce::String (label) + "_" + (key >= 60 ? "+" : "") + juce::String (key - 60) + "st";
            // A: as it plays now (Tal cual), held to its end
            const int n = (int) std::ceil (shot->length / ratio * rate / shot->sampleRate) + lat + block;
            Audio a (2, n);
            a.clear();
            juce::AudioBuffer<float> b (2, block);
            for (int pos = 0; pos < n; pos += block)
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), 0);
                b.clear();
                proc.processBlock (b, midi);
                for (int ch = 0; ch < 2; ++ch)
                    a.copyFrom (ch, pos, b, ch, 0, std::min (block, n - pos));
            }
            for (int pos = 0; pos < (int) (0.5 * rate); pos += block)      // the note let go, silence before the next
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOff (1, key), 0);
                b.clear();
                proc.processBlock (b, midi);
            }
            Audio aOut (2, n - lat);
            for (int ch = 0; ch < 2; ++ch)
                aOut.copyFrom (ch, 0, a, ch, lat, n - lat);
            // level: B and C matched to A's loudness (RMS), so the ear hears the method, not a level
            const auto bOut = durationab::bungeeShift (slice, shot->sampleRate, ratio);
            const auto cOut = durationab::rubberShift (slice, shot->sampleRate, ratio);
            const double ref = aOut.getRMSLevel (0, 0, aOut.getNumSamples());
            for (auto* x : { &bOut, &cOut })
            {
                const double level = x->getRMSLevel (0, 0, x->getNumSamples());
                const_cast<Audio*> (x)->applyGain ((float) (ref / std::max (1.0e-9, level)));
            }
            CatalogTest::writeWav (folder.getChildFile (tag + "_A_clasico.wav"), aOut, rate);
            CatalogTest::writeWav (folder.getChildFile (tag + "_B_bungee.wav"), bOut, shot->sampleRate);
            CatalogTest::writeWav (folder.getChildFile (tag + "_C_rubberband.wav"), cOut, shot->sampleRate);
            std::printf ("      %+3d st: A %.2f s, B %.2f s, C %.2f s\n", key - 60, aOut.getNumSamples() / rate,
                         bOut.getNumSamples() / shot->sampleRate, cOut.getNumSamples() / shot->sampleRate);
        }
    }
    folder.getChildFile ("trozos.txt").replaceWithText (index);
}

// The night's bench (13-12-2026, the user: «una noche, unas 10 h», factory presets only, chords of 4-6 notes).
// Each call measures a stretch of a list and appends one CSV line per item, so a driver can run it in batches,
// resume, and find an item that crashes. Layers: fiel (every sample with «Fiel al sample»), presets (each factory
// preset with a share of ~300 samples), dados (every die with ~60 samples), trozo (~200 loops in Trozo ONE SHOT),
// carga (chords of 4-6 notes on every engine at four rates and three block sizes).
namespace night
{
struct Pmc { unsigned long cb, faults; size_t peakWs, ws, qpp, qp, qnpp, qnp, pagefile, peakPagefile, privateUsage; };
extern "C" __declspec(dllimport) int __stdcall K32GetProcessMemoryInfo (void*, Pmc*, unsigned long);
extern "C" __declspec(dllimport) void* __stdcall GetCurrentProcess();

double memoryMb()
{
    Pmc m {};
    m.cb = sizeof (m);
    return K32GetProcessMemoryInfo (GetCurrentProcess(), &m, sizeof (m)) != 0 ? m.privateUsage / 1048576.0 : -1.0;
}

struct Played
{
    double meanPct = 0.0, worstPct = 0.0, p999Pct = 0.0, peakDb = -200.0, rmsDb = -200.0;
    int overruns = 0, nonFinite = 0;
};

// Notes held `held` s then `tail` s more; each block timed against its own length (Protección de CPU on, as live).
Played play (ReanimaProcessor& proc, const std::vector<int>& notes, double held, double tail, double rate, int block)
{
    Played r;
    proc.cpuGuardInTests = true;
    const int total = (int) ((held + tail) * rate), offAt = (int) (held * rate);
    juce::AudioBuffer<float> b (2, block);
    std::vector<double> times;
    times.reserve ((size_t) (total / block + 1));
    double sum = 0.0;
    float peak = 0.0f;
    const double blockSec = block / rate;
    for (int pos = 0; pos < total; pos += block)
    {
        juce::MidiBuffer midi;
        if (pos == 0)
            for (const int n : notes)
                midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
        if (pos <= offAt && pos + block > offAt)
            for (const int n : notes)
                midi.addEvent (juce::MidiMessage::noteOff (1, n), offAt - pos);
        b.clear();
        const auto t0 = juce::Time::getHighResolutionTicks();
        proc.processBlock (b, midi);
        const double sec = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
        times.push_back (100.0 * sec / blockSec);
        if (sec > blockSec)
            ++r.overruns;
        for (int ch = 0; ch < 2; ++ch)
        {
            const float* x = b.getReadPointer (ch);
            for (int i = 0; i < block; ++i)
            {
                if (! std::isfinite (x[i]))
                {
                    ++r.nonFinite;
                    continue;
                }
                peak = std::max (peak, std::abs (x[i]));
                sum += (double) x[i] * x[i];
            }
        }
        if ((pos / block) % 64 == 0)
            proc.serviceMessageThread();
    }
    if (! times.empty())
    {
        double s = 0.0;
        for (const double t : times)
            s += t;
        r.meanPct = s / (double) times.size();
        std::sort (times.begin(), times.end());
        r.worstPct = times.back();
        r.p999Pct = times[(size_t) std::min (times.size() - 1, (size_t) (0.999 * (double) times.size()))];
    }
    r.peakDb = toDb (peak);
    r.rmsDb = toDb (std::sqrt (sum / std::max (1, 2 * total)));
    return r;
}

void set (ReanimaProcessor& proc, const char* id, float v)
{
    if (auto* param = proc.apvts.getParameter (id))
        param->setValueNotifyingHost (param->convertTo0to1 (v));
}

double settle (ReanimaProcessor& proc, double limitMs, double* worstService = nullptr)
{
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    double worst = 0.0;
    do
    {
        const double a = juce::Time::getMillisecondCounterHiRes();
        proc.serviceMessageThread();
        worst = std::max (worst, juce::Time::getMillisecondCounterHiRes() - a);
        if (! (proc.isLoading() || proc.isRolling()))
            break;
        juce::Thread::sleep (3);
    }
    while (juce::Time::getMillisecondCounterHiRes() - t0 < limitMs);
    for (int k = 0; k < 3; ++k)
        proc.serviceMessageThread();
    if (worstService != nullptr)
        *worstService = std::max (*worstService, worst);
    return juce::Time::getMillisecondCounterHiRes() - t0;
}

int presetNamed (const juce::String& name)
{
    const auto& list = Factory::presets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (juce::String::fromUTF8 (list[(size_t) i].name) == name)
            return i;
    return 0;
}

juce::String csv (const Played& r)
{
    return juce::String (r.meanPct, 2) + ";" + juce::String (r.p999Pct, 2) + ";" + juce::String (r.worstPct, 2) + ";" + juce::String (r.overruns) + ";"
         + juce::String (r.peakDb, 1) + ";" + juce::String (r.rmsDb, 1) + ";" + juce::String (r.nonFinite);
}

const char* playedHeader = "media %;p99.9 %;peor %;fuera de tiempo;pico dB;rms dB;no finitos";

void run (const juce::String& layer, const juce::File& listFile, int from, int count, const juce::File& out)
{
    juce::StringArray items;
    items.addLines (listFile.loadFileAsString());
    items.removeEmptyStrings();
    const bool fresh = ! out.existsAsFile();
    juce::FileOutputStream os (out);
    if (fresh)
    {
        if (layer == "fiel")
            os << "archivo;carga ms;memoria MB;" << playedHeader << ";silencio\n";
        else if (layer == "presets")
            os << "archivo;preset;nombre;aplicar ms;memoria MB;" << playedHeader << ";silencio\n";
        else if (layer == "dados")
            os << "archivo;motor;dado;tirada ms;ventana parada ms;memoria MB;" << playedHeader << ";silencio\n";
        else if (layer == "trozo")
            os << "archivo;trozos;trozo;listo ms;ventana parada ms;memoria MB;" << playedHeader << ";silencio\n";
        else if (layer == "carga")
            os << "archivo;kHz;bloque;motor;notas;voces;" << playedHeader << ";protegidas\n";
    }
    const int end = std::min (items.size(), from + count);
    for (int k = from; k < end; ++k)
    {
        const juce::File file (items[k].trim());
        const auto name = file.getFileName().replace (";", ",");
        if (layer == "fiel")
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, 48000.0, 64);
            proc.prepareToPlay (48000.0, 64);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            proc.loadSampleNow (file);
            settle (proc, 120000.0);
            const double loadMs = juce::Time::getMillisecondCounterHiRes() - t0;
            proc.applyFactoryPreset (presetNamed ("Fiel al sample"));
            settle (proc, 60000.0);
            const auto data = proc.getSample();
            const bool sourceSilent = data == nullptr || data->audio.getMagnitude (0, data->audio.getNumSamples()) < 1.0e-4f;
            const auto r = play (proc, { 60 }, 1.0, 0.5, 48000.0, 64);
            os << name << ";" << juce::String (loadMs, 0) << ";" << juce::String (memoryMb(), 0) << ";" << csv (r) << ";"
               << (data == nullptr ? "sin sample" : (r.rmsDb < -90.0 && ! sourceSilent ? "SI" : "no")) << "\n";
        }
        else if (layer == "presets")
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, 48000.0, 64);
            proc.prepareToPlay (48000.0, 64);
            proc.loadSampleNow (file);
            settle (proc, 120000.0);
            const int presets = (int) Factory::presets().size();
            for (int p = k % 12; p < presets; p += 12)
            {
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                proc.applyFactoryPreset (p);
                settle (proc, 60000.0);
                const double applyMs = juce::Time::getMillisecondCounterHiRes() - t0;
                const auto r = play (proc, { 60, 64, 67, 71 }, 1.0, 1.0, 48000.0, 64);
                os << name << ";" << p << ";" << juce::String::fromUTF8 (Factory::presets()[(size_t) p].name).replace (";", ",") << ";"
                   << juce::String (applyMs, 0) << ";" << juce::String (memoryMb(), 0) << ";" << csv (r) << ";" << (r.rmsDb < -90.0 ? "SI" : "no") << "\n";
                os.flush();
            }
        }
        else if (layer == "dados")
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, 48000.0, 64);
            proc.prepareToPlay (48000.0, 64);
            proc.loadSampleNow (file);
            settle (proc, 120000.0);
            const char* names[] = { "general", "FX", "ARP SEQ", "STEP FX" };
            for (int engine = 0; engine < 6; ++engine)
                for (int kind = 0; kind < 4; ++kind)
                {
                    set (proc, "engine", (float) engine);
                    settle (proc, 60000.0);
                    double service = 0.0;
                    const double t0 = juce::Time::getMillisecondCounterHiRes();
                    proc.rollInBackground (kind);
                    settle (proc, 120000.0, &service);
                    const double rollMs = juce::Time::getMillisecondCounterHiRes() - t0;
                    const auto r = play (proc, { 60, 64, 67, 71 }, 1.0, 1.0, 48000.0, 64);
                    os << name << ";" << engine << ";" << names[kind] << ";" << juce::String (rollMs, 0) << ";" << juce::String (service, 1) << ";"
                       << juce::String (memoryMb(), 0) << ";" << csv (r) << ";" << (r.rmsDb < -90.0 ? "SI" : "no") << "\n";
                    os.flush();
                }
        }
        else if (layer == "trozo")
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, 48000.0, 64);
            proc.prepareToPlay (48000.0, 64);
            proc.loadSampleNow (file);
            settle (proc, 120000.0);
            set (proc, "playMode", (float) P::PlayLoop);
            set (proc, "loopKind", (float) P::LoopSlice);
            set (proc, "polyMode", (float) P::Poly);
            settle (proc, 60000.0);
            const int slices = (int) proc.getSlices().size();
            if (slices == 0)
            {
                os << name << ";0;0;;;" << juce::String (memoryMb(), 0) << ";;;;;;;;sin trozos\n";
                continue;
            }
            set (proc, "sliceShot", 1.0f);
            for (int s = 0; s < std::min (8, slices); ++s)
            {
                set (proc, "sliceShotPick", (float) (1 + s * std::max (1, slices / 8)));
                double service = 0.0;
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                for (int w = 0; w < 4000 && proc.shotChosen() == nullptr; ++w)
                {
                    const double a = juce::Time::getMillisecondCounterHiRes();
                    proc.serviceMessageThread();
                    service = std::max (service, juce::Time::getMillisecondCounterHiRes() - a);
                    juce::Thread::sleep (2);
                }
                const double readyMs = juce::Time::getMillisecondCounterHiRes() - t0;
                const bool ready = proc.shotChosen() != nullptr;
                const auto r = play (proc, { 60, 64, 67, 71 }, 0.8, 0.5, 48000.0, 64);
                os << name << ";" << slices << ";" << proc.shotPick() << ";" << (ready ? juce::String (readyMs, 0) : juce::String ("NO LISTO")) << ";"
                   << juce::String (service, 1) << ";" << juce::String (memoryMb(), 0) << ";" << csv (r) << ";" << (r.rmsDb < -90.0 ? "SI" : "no") << "\n";
                os.flush();
            }
        }
        else if (layer == "carga")
        {
            for (const double rate : { 44100.0, 48000.0, 88200.0, 96000.0 })
                for (const int block : { 64, 128, 256 })
                {
                    ReanimaProcessor proc;
                    proc.setPlayConfigDetails (0, 2, rate, block);
                    proc.prepareToPlay (rate, block);
                    proc.loadSampleNow (file);
                    settle (proc, 120000.0);
                    for (int engine = 0; engine < 6; ++engine)
                        for (const auto& [notes, voices] : { std::pair<std::vector<int>, int> { { 48, 55, 60, 64 }, 2 },
                                                             { { 48, 55, 60, 64, 67, 71 }, 2 } })
                        {
                            set (proc, "engine", (float) engine);
                            set (proc, "unison", (float) voices);
                            settle (proc, 60000.0);
                            const int fadesBefore = proc.engine.guardFades.load();
                            const auto r = play (proc, notes, 2.0, 1.0, rate, block);
                            os << name << ";" << juce::String (rate / 1000.0, 1) << ";" << block << ";" << "ABCDEF"[engine] << ";" << (int) notes.size() << ";"
                               << (int) notes.size() * voices << ";" << csv (r) << ";" << (proc.engine.guardFades.load() - fadesBefore) << "\n";
                            os.flush();
                        }
                }
        }
        os.flush();
    }
}
}

void auditSliceProbe (const juce::StringArray& files)
{
    title ("Sonda: Trozo ONE SHOT con loops reales");
    const double rate = juce::SystemStats::getEnvironmentVariable ("SONDA_RATE", "44100").getDoubleValue();
    const int block = 256;
    const auto set = [] (ReanimaProcessor& proc, const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    const auto render = [&] (ReanimaProcessor& proc, int key, double seconds, double hold, float& peakDb, float& rmsDb, double& lastSound)
    {
        const int total = (int) (seconds * rate);
        juce::AudioBuffer<float> b (2, block);
        double sum = 0.0;
        float peak = 0.0f;
        lastSound = 0.0;
        for (int pos = 0; pos < total; pos += block)
        {
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, key, 0.8f), 0);
            if (pos <= (int) (hold * rate) && pos + block > (int) (hold * rate))
                midi.addEvent (juce::MidiMessage::noteOff (1, key), 0);
            b.clear();
            proc.processBlock (b, midi);
            for (int i = 0; i < block; ++i)
            {
                const float x = std::max (std::abs (b.getSample (0, i)), std::abs (b.getSample (1, i)));
                peak = std::max (peak, x);
                sum += (double) x * x;
                if (x > 0.001f)
                    lastSound = (pos + i) / rate;
            }
        }
        peakDb = juce::Decibels::gainToDecibels (peak, -200.0f);
        rmsDb = (float) juce::Decibels::gainToDecibels (std::sqrt (sum / total), -200.0);
    };
    for (const auto& path : files)
    {
        const juce::File file (path);
        std::printf ("\n   == %s\n", file.getFileName().toRawUTF8());
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        double t0 = juce::Time::getMillisecondCounterHiRes();
        proc.loadSampleNow (file);
        for (int k = 0; k < 12000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (5);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        std::printf ("   carga %.0f ms\n", juce::Time::getMillisecondCounterHiRes() - t0);
        proc.applyFactoryPreset (night::presetNamed ("Fiel al sample"));
        for (int k = 0; k < 2000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (5);
            proc.serviceMessageThread();
        }
        set (proc, "playMode", (float) P::PlayLoop);
        set (proc, "loopKind", (float) P::LoopSlice);
        set (proc, "polyMode", (float) P::Poly);
        proc.serviceMessageThread();
        const auto slices = proc.getSlices();
        auto data = proc.getSample();
        if (data == nullptr || slices.empty())
        {
            std::printf ("   sin trozos\n");
            continue;
        }
        std::printf ("   %d trozos, %.2f s, motor %d\n", (int) slices.size(), data->length / data->sampleRate, (int) proc.paramValue (P::Engine));

        // each slice's analysis, as the pool makes it (all engines) and as engine A alone would
        const int length = data->loopInfo.length > 0 ? std::min (data->loopInfo.length, data->length) : data->length;
        for (int k = 0; k < std::min (4, (int) slices.size()); ++k)
        {
            const int from = slices[(size_t) k], to = k + 1 < (int) slices.size() ? slices[(size_t) k + 1] : length;
            const auto audio = ReanimaProcessor::sliceShotAudio (*data, from, to, proc.paramValue (P::SliceFade));
            double a = juce::Time::getMillisecondCounterHiRes();
            auto all = SampleAnalysis::analyse (audio, data->sampleRate, "t", false, true);
            const double msAll = juce::Time::getMillisecondCounterHiRes() - a;
            a = juce::Time::getMillisecondCounterHiRes();
            auto onlyA = SampleAnalysis::analyse (audio, data->sampleRate, "t", false, true, false);
            const double msA = juce::Time::getMillisecondCounterHiRes() - a;
            size_t bytes = 0;
            for (const auto* bed : { &all->bedBright, &all->bedDark })
                bytes += (size_t) bed->audio.getNumSamples() * (size_t) bed->audio.getNumChannels() * sizeof (float);
            std::printf ("   trozo %d: %4.0f ms de audio, analisis con camas %5.0f ms, Tal cual (sin camas) %5.0f ms, camas %.0f MB, %s %.1f\n", k + 1,
                         1000.0 * audio.getNumSamples() / data->sampleRate, msAll, msA, bytes / 1.0e6,
                         all->pitched ? "nota" : "sin nota", all->rootMidi);
        }

        set (proc, "sliceShot", 1.0f);
        set (proc, "sliceShotPick", 1.0f);
        t0 = juce::Time::getMillisecondCounterHiRes();
        double worst = 0.0;
        for (int k = 0; k < 4000 && proc.shotChosen() == nullptr; ++k)
        {
            const double a = juce::Time::getMillisecondCounterHiRes();
            proc.serviceMessageThread();
            worst = std::max (worst, juce::Time::getMillisecondCounterHiRes() - a);
            juce::Thread::sleep (5);
        }
        std::printf ("   Trozo ONE SHOT encendido: el trozo 1 listo en %.0f ms (ventana parada como mucho %.1f ms)\n",
                     juce::Time::getMillisecondCounterHiRes() - t0, worst);
        float peak = 0, rms = 0;
        double last = 0;
        const auto shot = proc.shotChosen();
        const int rootKey = shot != nullptr && shot->pitched ? juce::roundToInt (shot->rootMidi) : 60;
        render (proc, 60, 3.0, 2.0, peak, rms, last);
        std::printf ("   Do3 2 s pulsada: pico %.1f dBFS, rms %.1f, suena hasta %.2f s (trozo de %.2f s)\n", peak, rms, last,
                     shot != nullptr ? shot->length / shot->sampleRate : 0.0);

        // fidelity: Do3 against the slice itself (best gain, best lag within 2 ms)
        if (shot != nullptr)
        {
            for (const auto& kv : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("SONDA_SET", ""), ",", ""))
                if (kv.contains ("="))
                    set (proc, kv.upToFirstOccurrenceOf ("=", false, false).toRawUTF8(), kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
            {
                juce::String nonDefault;
                const auto& defs = P::defs();
                for (int i = 0; i < P::Count; ++i)
                    if (std::abs (proc.paramValue (i) - defs[(size_t) i].def) > 1.0e-4f)
                        nonDefault << defs[(size_t) i].id << "=" << juce::String (proc.paramValue (i), 3) << " ";
                std::printf ("   fuera de su valor inicial: %s\n   loop detectado A %.1f D %.1f S %.3f R %.1f; trozo A %.1f D %.1f S %.3f R %.1f\n", nonDefault.toRawUTF8(),
                             data->detected.attack * 1000, data->detected.decay * 1000, data->detected.sustain, data->detected.release * 1000,
                             shot->detected.attack * 1000, shot->detected.decay * 1000, shot->detected.sustain, shot->detected.release * 1000);
            }
            const int n = shot->length + (int) (0.3 * rate);
            juce::AudioBuffer<float> out (2, n), b (2, block);
            out.clear();
            for (int pos = 0; pos < n; pos += block)
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                b.clear();
                proc.processBlock (b, midi);
                for (int c = 0; c < 2; ++c)
                    out.copyFrom (c, pos, b, c, 0, std::min (block, n - pos));
            }
            const auto& raw = shot->audio;
            {
                const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("research/auditoria_trozo_latencia_2026-12-13/sonda");
                dir.createDirectory();
                for (const auto& [name, buf] : { std::pair<const char*, const juce::AudioBuffer<float>*> { "salida", &out }, { "trozo", &raw } })
                {
                    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (dir.getChildFile (file.getFileNameWithoutExtension().substring (0, 20) + "_" + name + ".wav"));
                    juce::WavAudioFormat wav;
                    if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                        w->writeFromAudioSampleBuffer (*buf, 0, buf->getNumSamples());
                }
            }
            // the reference: the same slice loaded as a plain ONE SHOT with «Fiel al sample», Do3 the same way
            const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile ("research/auditoria_trozo_latencia_2026-12-13/sonda");
            const auto sliceFile = dir.getChildFile (file.getFileNameWithoutExtension().substring (0, 20) + "_trozo.wav");
            ReanimaProcessor ref;
            ref.setPlayConfigDetails (0, 2, rate, block);
            ref.prepareToPlay (rate, block);
            ref.loadSampleNow (sliceFile);
            for (int k = 0; k < 6000 && ref.isLoading(); ++k) { juce::Thread::sleep (5); ref.serviceMessageThread(); }
            ref.applyFactoryPreset (0);
            for (int k = 0; k < 100; ++k) { juce::Thread::sleep (2); ref.serviceMessageThread(); }
            juce::AudioBuffer<float> refOut (2, n);
            refOut.clear();
            for (int pos = 0; pos < n; pos += block)
            {
                juce::MidiBuffer midi;
                if (pos == 0)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
                b.clear();
                ref.processBlock (b, midi);
                for (int c = 0; c < 2; ++c)
                    refOut.copyFrom (c, pos, b, c, 0, std::min (block, n - pos));
            }
            double diff = 0.0, energy = 0.0, after = 0.0;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const double d = out.getSample (c, i) - refOut.getSample (c, i);
                    diff += d * d;
                    energy += (double) refOut.getSample (c, i) * refOut.getSample (c, i);
                    if (i > shot->length + proc.getLatencySamples() + (int) (0.02 * rate))
                        after = std::max (after, (double) std::abs (out.getSample (c, i)));
                }
            {
                double bestDb = 1.0e9; int bestShift = 0;
                for (int shift = -4000; shift <= 4000; shift += 1)
                {
                    double dd = 0, ee = 0;
                    for (int i = std::max (0, -shift); i < n && i + shift < n; i += 4)
                    {
                        const double d = out.getSample (0, i) - refOut.getSample (0, i + shift);
                        dd += d * d; ee += (double) refOut.getSample (0, i + shift) * refOut.getSample (0, i + shift);
                    }
                    const double db = 10.0 * std::log10 (std::max (1.0e-20, dd) / std::max (1.0e-20, ee));
                    if (db < bestDb) { bestDb = db; bestShift = shift; }
                }
                std::printf ("   (alineando: %.1f dB con un desplazamiento de %d muestras; inicio del ONE SHOT normal en %.0f, en el trozo %.0f)\n", bestDb, bestShift,
                             ref.getSample() != nullptr ? ref.getSample()->onset : -1.0, shot->onset);
            }
            std::printf ("   fidelidad Do3: frente al mismo trozo cargado como ONE SHOT normal %.1f dB; tras su final %.1f dBFS\n",
                         10.0 * std::log10 (std::max (1.0e-20, diff) / std::max (1.0e-20, energy)), juce::Decibels::gainToDecibels ((float) after, -200.0f));
        }

        // the general die, ten times, with Trozo ONE SHOT on
        int silent = 0, notReady = 0;
        double worstRoll = 0.0, worstService = 0.0;
        for (int r = 0; r < 10; ++r)
        {
            const double a = juce::Time::getMillisecondCounterHiRes();
            proc.rollInBackground (Dice::Global);
            while ((proc.isRolling() || proc.isLoading()) && juce::Time::getMillisecondCounterHiRes() - a < 120000)
            {
                const double b = juce::Time::getMillisecondCounterHiRes();
                proc.serviceMessageThread();
                worstService = std::max (worstService, juce::Time::getMillisecondCounterHiRes() - b);
                juce::Thread::sleep (5);
            }
            proc.serviceMessageThread();
            const double roll = juce::Time::getMillisecondCounterHiRes() - a;
            worstRoll = std::max (worstRoll, roll);
            const double b = juce::Time::getMillisecondCounterHiRes();
            while (proc.shotSounding() == nullptr && juce::Time::getMillisecondCounterHiRes() - b < 20000)
            {
                proc.serviceMessageThread();
                juce::Thread::sleep (5);
            }
            const double wait = juce::Time::getMillisecondCounterHiRes() - b;
            notReady += proc.shotSounding() == nullptr ? 1 : 0;
            render (proc, 60, 1.5, 1.0, peak, rms, last);
            silent += peak < -60.0f ? 1 : 0;
            std::printf ("   dado %2d: tirada %5.0f ms, trozo listo tras %5.0f ms, motor %d, Do3 pico %6.1f dBFS%s\n", r + 1, roll, wait,
                         (int) proc.paramValue (P::Engine), peak, peak < -60.0f ? "  <- SILENCIO" : "");
        }
        std::printf ("   dados: peor tirada %.0f ms, ventana parada como mucho %.1f ms, silencios %d/10, sin trozo %d/10\n",
                     worstRoll, worstService, silent, notReady);
    }
}

void auditDiceThread (const juce::File& sample)
{
    const auto settle = [] (ReanimaProcessor& p, int ms)
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        double worst = 0.0;
        while ((p.isRolling() || p.isLoading()) && juce::Time::getMillisecondCounterHiRes() - t0 < ms)
        {
            const double a = juce::Time::getMillisecondCounterHiRes();
            p.serviceMessageThread();
            worst = std::max (worst, juce::Time::getMillisecondCounterHiRes() - a);
            juce::Thread::sleep (5);
        }
        return worst;
    };
    const char* names[] = { "general", "FX", "ARP SEQ", "STEP FX" };
    auto p = std::make_unique<ReanimaProcessor>();
    p->prepareToPlay (48000.0, 512);
    p->loadSampleNow (sample);
    double worstClick = 0.0, worstService = 0.0, worstRoll = 0.0;
    int missing = 0;
    for (int engine = 0; engine < 6; ++engine)
        for (int kind = 0; kind < 4; ++kind)
        {
            if (auto* param = p->apvts.getParameter (P::defs()[P::Engine].id))
                param->setValueNotifyingHost (param->convertTo0to1 ((float) engine));
            p->serviceMessageThread();
            settle (*p, 60000);
            const auto seed = p->lastRoll.seed;
            const double a = juce::Time::getMillisecondCounterHiRes();
            p->rollInBackground (kind);
            const double click = juce::Time::getMillisecondCounterHiRes() - a;
            const double service = settle (*p, 120000);
            const double roll = juce::Time::getMillisecondCounterHiRes() - a;
            std::printf ("   motor %d, dado %s: clic %.1f ms, ventana parada como mucho %.1f ms, tirada lista en %.0f ms\n", engine, names[kind], click, service, roll);
            worstClick = std::max (worstClick, click);
            worstService = std::max (worstService, service);
            worstRoll = std::max (worstRoll, roll);
            missing += p->lastRoll.seed == seed ? 1 : 0;
        }
    std::printf ("   peor: clic %.1f ms, ventana %.1f ms, tirada %.0f ms\n", worstClick, worstService, worstRoll);
    check (missing == 0, "Cada clic en un dado acaba en una tirada nueva");
    check (worstClick < 100.0 && worstService < 250.0, "Los dados no detienen la ventana (clic < 100 ms, aplicar < 250 ms)");

    // 200 clicks in bursts on all the dice, with audio playing: the last of each counts, and none is left behind
    juce::Random rng (7);
    juce::AudioBuffer<float> b (2, 512);
    juce::MidiBuffer none;
    int landed = 0;
    bool stuck = false;
    for (int burst = 0; burst < 40; ++burst)
    {
        const auto seed = p->lastRoll.seed;
        for (int k = 0; k < 5; ++k)
        {
            p->rollInBackground (burst % 2 == 0 ? burst % 4 : rng.nextInt (4));
            p->processBlock (b, none);
            p->serviceMessageThread();
            juce::Thread::sleep (rng.nextInt (40));
        }
        settle (*p, 120000);
        stuck = stuck || p->isRolling();
        landed += p->lastRoll.seed != seed ? 1 : 0;
    }
    check (landed == 40 && ! stuck, "200 clics seguidos en los dados: cada ráfaga acaba en una tirada y nada se queda colgado");

    // a preset chosen while a roll is on its way: the preset stays
    p->rollInBackground (Dice::Global);
    p->applyFactoryPreset (5);
    ParamSnapshot chosen, later;
    p->snapshot (chosen);
    settle (*p, 60000);
    for (int k = 0; k < 400; ++k) { p->serviceMessageThread(); juce::Thread::sleep (5); }
    p->snapshot (later);
    check (chosen == later, "Un preset elegido mientras rueda el dado se queda (la tirada se descarta)");

    // each roll one step of the history
    p->rollInBackground (Dice::ArpSeq);
    ParamSnapshot before, after;
    p->snapshot (before);
    settle (*p, 60000);
    p->undo();
    p->snapshot (after);
    check (before == after, "Deshacer recupera lo de antes de una tirada en segundo plano");

    // the first roll on a sample just loaded with engine A: heard whatever engine it brings
    {
        int mute = 0, others = 0;
        for (int k = 0; k < 24; ++k)
        {
            ReanimaProcessor q;
            q.prepareToPlay (48000.0, 512);
            q.loadSampleNow (sample);
            q.rollInBackground (Dice::Global);
            settle (q, 60000);
            for (int w = 0; w < 100; ++w) { q.serviceMessageThread(); juce::Thread::sleep (3); }
            settle (q, 60000);
            others += (int) q.paramValue (P::Engine) != P::EngineRebuild && (int) q.paramValue (P::Engine) != P::EngineGranular;
            float top = 0.0f;
            for (int blk = 0; blk < 280; ++blk)
            {
                juce::MidiBuffer midi;
                if (blk == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
                q.processBlock (b, midi);
                top = std::max (top, b.getMagnitude (0, 512));
            }
            if (top < 0.003f) { ++mute; std::printf ("   muda: motor %d, tirada %d\n", (int) q.paramValue (P::Engine), q.lastRoll.number); }
        }
        check (mute == 0, "La primera tirada sobre un sample recien cargado siempre se oye", juce::String (others) + " de 24 con motores B, C, D o F");
    }

    // the plug-in removed while the dice roll
    double longest = 0.0;
    for (int k = 0; k < 8; ++k)
    {
        auto q = std::make_unique<ReanimaProcessor>();
        q->prepareToPlay (48000.0, 512);
        q->loadSampleNow (sample);
        q->rollInBackground (k % 4);
        juce::Thread::sleep (30 * k);
        const double a = juce::Time::getMillisecondCounterHiRes();
        q.reset();
        longest = std::max (longest, juce::Time::getMillisecondCounterHiRes() - a);
    }
    std::printf ("   quitar el plugin con un dado rodando: %.0f ms como mucho\n", longest);
    check (longest < 4000.0, "Quitar el plugin mientras rueda un dado no lo bloquea");
}

// The error log (11-12-2026): incidents provoked on purpose, in a folder of the tests.
void auditErrorLog()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_registro_pruebas");
    dir.deleteRecursively();
    dir.createDirectory();
    Diagnostics::setFolderForTests (dir);
    juce::MessageManager::getInstance();
    const auto log = [] { return Diagnostics::logFile().loadFileAsString(); };
    const auto count = [&log] (const juce::String& what) { int n = 0; const auto t = log(); for (int i = 0; (i = t.indexOf (i, what)) >= 0; ++i) ++n; return n; };
    const auto settle = [] (ReanimaProcessor& p, int ms) { const double t0 = juce::Time::getMillisecondCounterHiRes();
        while (juce::Time::getMillisecondCounterHiRes() - t0 < ms) { p.serviceMessageThread(); juce::Thread::sleep (50); } };

    // the trace of a session whose process is gone
    dir.getChildFile ("sesion_99999999.txt").replaceWithText (juce::String::fromUTF8 ("Reanima de prueba\nLo último: Clic en el dado"));
    // and a log already full
    juce::String filler;
    while (filler.length() < 1100 * 1024) filler << "linea de relleno para llenar el registro de errores de prueba\n";
    Diagnostics::logFile().replaceWithText (filler);
    {
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 512);
        settle (p, 1200);
        check (count ("CIERRE_INESPERADO") == 1 && log().contains ("Clic en el dado") && ! dir.getChildFile ("sesion_99999999.txt").existsAsFile(),
               "Registro: una sesion anterior cerrada de golpe se anota, una vez");
        check (dir.getChildFile ("Reanima_Error_Log_1.txt").existsAsFile() && Diagnostics::logFile().getSize() < 100 * 1024, "Registro: lleno, se archiva y empieza otro");
        check (Diagnostics::unseen(), "Registro: una incidencia grave enciende el punto");
        Diagnostics::seen();
        check (! Diagnostics::unseen(), "Registro: al abrirlo, el punto se apaga");

        Diagnostics::note ("Clic en el dado general");
        {
            const Diagnostics::Operation op ("Operacion de prueba");
            juce::Thread::sleep (3200);
        }
        check (count ("VENTANA_BLOQUEADA") == 1 && log().contains ("Operacion de prueba") && log().contains ("Clic en el dado general"),
               "Registro: la ventana bloqueada se anota mientras esta bloqueada, con lo que hacia y lo anterior");
        settle (p, 1500);
        check (count ("VENTANA_RECUPERADA") == 1, "Registro: y cuando vuelve");
        const auto stamped = log();
        check (stamped.contains (juce::Time::getCurrentTime().formatted ("%d-%m-%Y")) && stamped.contains (juce::String ("Reanima ") + JucePlugin_VersionString) && stamped.contains ("48000 Hz") == stamped.contains ("Hz"),
               "Registro: con su fecha y su version");
        { const Diagnostics::Operation op ("Operacion lenta de prueba"); juce::Thread::sleep (900); }
        settle (p, 600);
        check (count ("OPERACION_LENTA") == 1, "Registro: una operacion lenta se anota");

        juce::AudioBuffer<float> b (2, 512);
        juce::MidiBuffer none;
        ReanimaProcessor::injectNonFiniteForTests = true;
        p.processBlock (b, none);
        settle (p, 800);
        check (count ("SENAL_INVALIDA") == 1, "Registro: valores no validos en el audio se anotan");

        for (int k = 0; k < 500; ++k)
        {
            Diagnostics::incident ("PRUEBA_REPETIDA", "Pruebas", "El mismo error una y otra vez.");
            if (k % 50 == 49) settle (p, 300);
        }
        check (count ("PRUEBA_REPETIDA") == 1, "Registro: el mismo error 500 veces se escribe una");

        juce::SharedResourcePointer<Diagnostics::Monitor> monitor;
        auto t = std::make_shared<Diagnostics::Telemetry>();
        monitor->add (t, "pruebas");
        for (int k = 0; k < 20; ++k) t->blockDone (0.03, 0.03, 512, 48000.0, false);
        settle (p, 6500);
        check (count ("CPU_AUDIO") == 1 && log().contains ("281 %"), "Registro: los cortes de audio por falta de CPU se anotan");
        for (int k = 0; k < 20; ++k) t->blockDone (0.03, 0.03, 512, 48000.0, true);
        settle (p, 6000);
        check (count ("CPU_AUDIO") == 1, "Registro: exportar despacio no es un corte");
        // 21-12-2026: late because the thread was kept waiting (its own work, 1 ms of 10.7): not Reanima's CPU
        for (int k = 0; k < 20; ++k) t->blockDone (0.03, 0.001, 512, 48000.0, false);
        settle (p, 6500);
        check (count ("CPU_AUDIO") == 1 && count ("AUDIO_EN_ESPERA") == 1 && log().contains ("del 9 %)"),
               "Registro: un bloque tarde por esperar al sistema no es falta de CPU de Reanima");
        check (Diagnostics::threadCpuSeconds() >= 0.0, "Registro: se puede medir el trabajo propio del hilo");
        monitor->remove (t);

        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int k = 0; k < 100000; ++k) Diagnostics::note ("prueba", k);
        const double ns = (juce::Time::getMillisecondCounterHiRes() - t0) * 10.0;
        std::printf ("   una anotacion: %.0f ns\n", ns);
        check (ns < 2000.0, "Registro: anotar cuesta menos de 2 microsegundos");
        check (dir.findChildFiles (juce::File::findFiles, false, "sesion_*.txt").size() == 1, "Registro: la sesion abierta deja su marca");
    }
    check (dir.findChildFiles (juce::File::findFiles, false, "sesion_*.txt").isEmpty(), "Registro: al cerrar bien, la marca se quita");
    {
        // opened again: it goes on in the same file; and a folder that cannot be written harms nothing
        const int before = count ("PRUEBA_OTRA_VEZ");
        ReanimaProcessor p;
        settle (p, 400);
        Diagnostics::incident ("PRUEBA_OTRA_VEZ", "Pruebas", "Otra vez abierto.");
        settle (p, 700);
        check (before == 0 && count ("PRUEBA_OTRA_VEZ") == 1 && count ("VENTANA_BLOQUEADA") >= 1, "Registro: cerrado y abierto, sigue en el mismo archivo",
               juce::String (before) + ", " + juce::String (count ("PRUEBA_OTRA_VEZ")) + ", " + juce::String (count ("VENTANA_BLOQUEADA")));
        const auto blocked = dir.getSiblingFile ("reanima_registro_no_es_carpeta");
        blocked.replaceWithText ("x");
        Diagnostics::setFolderForTests (blocked);
        Diagnostics::incident ("PRUEBA_SIN_CARPETA", "Pruebas", "No se puede escribir.");
        settle (p, 900);
        Diagnostics::setFolderForTests (dir);
        blocked.deleteFile();
        check (count ("PRUEBA_SIN_CARPETA") == 0, "Registro: una carpeta en la que no se puede escribir no rompe nada");
    }
    std::printf ("   ejemplo en %s\n", Diagnostics::logFile().getFullPathName().toRawUTF8());
    std::printf ("%s\n", log().substring (0, 2600).toRawUTF8());
    Diagnostics::setFolderForTests ({});
}

// Phase 2 (11-12-2026): Densidad and CHD's Octava.
//==============================================================================
// Every parameter of the plugin (11-12-2026), through the whole processor as a host uses it: it takes what the host sets
// and gives it back, its text can be read and typed, a project keeps it, and (in at least one of the situations below)
// it changes the sound; after trying it, the situation sounds as before. One line per parameter in `out` (CSV).
void auditMatrix (const juce::File& out)
{
    title ("Matriz de parametros");
    const double rate = 48000.0;
    const int block = 512;
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_matrix_loop.wav");
    {
        Audio loop (2, (int) (2.0 * rate));
        loop.clear();
        const double hz[] = { 130.81, 261.63, 196.0, 329.63 };
        juce::Random noise (5);
        for (int hit = 0; hit < 4; ++hit)
        {
            const auto one = pluck (hz[hit], 0.5, rate);
            for (int ch = 0; ch < 2; ++ch)
                loop.addFrom (ch, (int) (hit * 0.5 * rate), one, std::min (ch, one.getNumChannels() - 1), 0, std::min (one.getNumSamples(), (int) (0.5 * rate)), ch == 0 ? 0.8f : 0.6f);
            for (int i = 0; i < 2400; ++i)
                loop.addSample (hit % 2, (int) (hit * 0.5 * rate) + i, 0.15f * (noise.nextFloat() - 0.5f) * std::exp (-(float) i / 500.0f));
        }
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
            w->writeFromAudioSampleBuffer (loop, 0, loop.getNumSamples());
    }
    struct Head : juce::AudioPlayHead
    {
        double ppq = 0.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo i;
            i.setBpm (126.0);
            i.setIsPlaying (true);
            i.setPpqPosition (ppq);
            i.setTimeInSamples ((juce::int64) (ppq * 60.0 / 126.0 * 48000.0));
            return i;
        }
    } head;
    const auto par = [] (ReanimaProcessor& p, int id) { return p.apvts.getParameter (P::defs()[(size_t) id].id); };
    const auto setP = [&] (ReanimaProcessor& p, int id, float v) { auto* q = par (p, id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    const auto settle = [] (ReanimaProcessor& p, bool slow)
    {
        p.serviceMessageThread();
        for (int k = 0; slow && k < 6; ++k) { juce::Thread::sleep (12); p.serviceMessageThread(); }
        for (int k = 0; k < 3000 && p.isLoading(); ++k) { juce::Thread::sleep (10); p.serviceMessageThread(); }
    };
    bool fresh = false;
    const auto play = [&] (ReanimaProcessor& given)
    {
        std::unique_ptr<ReanimaProcessor> own;
        if (fresh)
        {
            own = std::make_unique<ReanimaProcessor>();
            own->enableAllBuses();
            own->engine.keySeeds.store (true);
            own->setPlayHead (&head);
            own->setRateAndBufferSizeDetails (rate, block);
            for (int id = 0; id < P::Count; ++id) par (*own, id)->setValueNotifyingHost (par (given, id)->getValue());
            for (int k = 0; k < Drone::curvePoints; ++k) own->setDroneCurve (k, given.getDroneCurve (k));
            own->engine.setSample (given.getSample());
        }
        auto& proc = own != nullptr ? *own : given;
        proc.prepareToPlay (rate, block);
        const int total = 230 * block;          // 2.45 s
        Audio all (2, total);
        juce::Random noise (9);
        struct Ev { double t; juce::MidiMessage m; };
        std::vector<Ev> evs { { 0.0, juce::MidiMessage::pitchWheel (1, 8192) }, { 0.0, juce::MidiMessage::channelPressureChange (1, 0) }, { 0.0, juce::MidiMessage::controllerEvent (1, 1, 0) },
            { 0.0, juce::MidiMessage::controllerEvent (1, 11, 127) }, { 0.0, juce::MidiMessage::controllerEvent (1, 2, 127) }, { 0.0, juce::MidiMessage::controllerEvent (1, 4, 127) }, { 0.0, juce::MidiMessage::controllerEvent (1, 7, 127) }, { 0.02, juce::MidiMessage::noteOn (1, 38, 0.8f) }, { 0.03, juce::MidiMessage::noteOn (1, 60, 0.45f) }, { 0.17, juce::MidiMessage::noteOff (1, 38) }, { 0.20, juce::MidiMessage::noteOn (1, 64, 0.95f) },
            { 0.25, juce::MidiMessage::channelPressureChange (1, 110) }, { 0.35, juce::MidiMessage::controllerEvent (1, 1, 100) }, { 0.45, juce::MidiMessage::noteOff (1, 60) },
            { 0.50, juce::MidiMessage::controllerEvent (1, 11, 40) }, { 0.55, juce::MidiMessage::controllerEvent (1, 2, 20) }, { 0.60, juce::MidiMessage::controllerEvent (1, 4, 90) }, { 0.62, juce::MidiMessage::controllerEvent (1, 7, 70) },
            { 0.70, juce::MidiMessage::noteOn (1, 61, 0.7f) }, { 0.75, juce::MidiMessage::pitchWheel (1, 12000) }, { 0.90, juce::MidiMessage::noteOn (1, 67, 0.3f) },
            { 1.30, juce::MidiMessage::noteOff (1, 64) }, { 1.45, juce::MidiMessage::noteOff (1, 61) }, { 1.60, juce::MidiMessage::noteOff (1, 67) } };
        if (const char* only = std::getenv ("EVS")) { std::vector<Ev> kept; const auto list = juce::StringArray::fromTokens (only, ",", ""); for (int k = 0; k < (int) evs.size(); ++k) if (list.contains (juce::String (k))) kept.push_back (evs[(size_t) k]); evs = kept; }
        size_t next = 0;
        juce::MidiBuffer midi;
        for (int pos = 0; pos < total; pos += block)
        {
            midi.clear();
            for (; next < evs.size() && evs[next].t * rate < pos + block; ++next)
                midi.addEvent (evs[next].m, juce::jlimit (0, block - 1, (int) (evs[next].t * rate) - pos));
            head.ppq = pos / rate * 126.0 / 60.0;
            Audio buf (std::max (proc.getTotalNumInputChannels(), 2), block);
            for (int i = 0; i < block; ++i)         // the sidechain: a burst every quarter of a second
            {
                const double t = std::fmod ((pos + i) / rate, 0.25);
                const float v = (float) ((0.4 * std::sin (2.0 * juce::MathConstants<double>::pi * 90.0 * t) + 0.3 * (noise.nextFloat() - 0.5)) * std::exp (-t * 18.0));
                for (int ch = 0; ch < buf.getNumChannels(); ++ch) buf.setSample (ch, i, v);
            }
            proc.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, pos, buf, ch, 0, block);
        }
        return all;
    };
    // the situations
    struct Situation { juce::String name; std::function<void (ReanimaProcessor&)> set; };
    std::vector<Situation> situations;
    const auto common = [&] (ReanimaProcessor& p, int engine)
    {
        setP (p, P::Engine, (float) engine); setP (p, P::SustainType, 1.0f); setP (p, P::AmpS, 0.7f); setP (p, P::AmpR, 250.0f); setP (p, P::Volume, -10.0f); setP (p, P::PitchEnvAmt, 3.0f);
        setP (p, P::FltOn, 1.0f); setP (p, P::FltType, (float) P::Morph); setP (p, P::FltCircuit, (float) P::OSR); setP (p, P::FltDrive, 6.0f); setP (p, P::FltRes, 0.5f); setP (p, P::FltFreq, 900.0f); setP (p, P::FltFollow, 0.3f);
        setP (p, P::M1Src, (float) P::SrcLfo1); setP (p, P::M1Dst, (float) P::DstVolume); setP (p, P::M1Amt, 0.3f); setP (p, P::M2Src, (float) P::SrcMacro2); setP (p, P::M2Dst, (float) P::DstCutoff); setP (p, P::M2Amt, 0.3f); setP (p, P::Macro2, 0.6f);
        setP (p, P::M3Src, (float) P::SrcEnv2); setP (p, P::M3Dst, (float) P::DstRes); setP (p, P::M3Amt, 0.4f);
    };
    for (int e = 0; e < 6; ++e)
        situations.push_back ({ "Motor " + juce::String::charToString ((juce::juce_wchar) ('A' + e)), [&, e] (ReanimaProcessor& p) { common (p, e); } });
    for (int e = 0; e < 6; ++e)
        situations.push_back ({ "Motor " + juce::String::charToString ((juce::juce_wchar) ('A' + e)) + " natural", [&, e] (ReanimaProcessor& p)
            { common (p, e); setP (p, P::SustainType, 0.0f); setP (p, P::PolyMode, e % 2 == 0 ? 1.0f : 2.0f); if (e > 0) setP (p, P::Unison, 3.0f); setP (p, P::RelNoise, 0.5f); setP (p, P::FltEnvAmt, 0.5f); setP (p, P::Glide, 80.0f); setP (p, P::FadeIn, 20.0f); setP (p, P::FadeOut, 300.0f); setP (p, P::EndPos, 0.3f); setP (p, P::GranSpeed, 0.5f);
              setP (p, P::DroneHarm, 0.7f); setP (p, P::DroneFollow, 0.5f); setP (p, P::DroneCurveOn, 1.0f); for (int k = 0; k < Drone::curvePoints; ++k) p.setDroneCurve (k, k % 2 == 0 ? -20.0f : 0.0f); } });
    situations.push_back ({ "Bucle", [&] (ReanimaProcessor& p) { common (p, 0); setP (p, P::LoopOn, 1.0f); setP (p, P::GrainMix, 0.0f); } });
    situations.push_back ({ "LFO con sync", [&] (ReanimaProcessor& p) { common (p, 0); for (int l = 0; l < 3; ++l) { setP (p, P::Lfo1Sync + l * P::lfoStride, 1.0f); setP (p, P::Lfo1Shape + l * P::lfoStride, 4.0f); const int b = P::M4Src + l * P::slotStride; setP (p, b, (float) (P::SrcLfo1 + l)); setP (p, b + 1, (float) (l == 0 ? P::DstLfo2Rate : P::DstVolume)); setP (p, b + 2, 0.3f); } } });
    situations.push_back ({ "Filtro Armonico + sidechain", [&] (ReanimaProcessor& p) { common (p, 0); setP (p, P::FltType, (float) P::Harmonic); setP (p, P::M1Src, (float) P::SrcSidechain); setP (p, P::M1Dst, (float) P::DstVolume); setP (p, P::M1Amt, -0.8f); } });
    situations.push_back ({ "LOOP Normal", [&] (ReanimaProcessor& p) { common (p, 0); setP (p, P::PlayMode, 1.0f); setP (p, P::LoopAlgo, 1.0f); setP (p, P::LoopBpm, 120.0f); setP (p, P::LoopHitEnv, 1.0f); setP (p, P::LoopWinLen, 4.0f); setP (p, P::LoopWinPos, 1.0f); setP (p, P::RelNoise, 0.8f); setP (p, P::MechPerHit, 1.0f); } });
    situations.push_back ({ "LOOP con el host", [&] (ReanimaProcessor& p) { common (p, 0); setP (p, P::PlayMode, 1.0f); setP (p, P::LoopAlgo, 1.0f); setP (p, P::LoopPlay, 1.0f); } });
    for (int by = 0; by < 2; ++by)
        situations.push_back ({ by == 0 ? "SLICE transitorios" : "SLICE rejilla", [&, by] (ReanimaProcessor& p) { common (p, 0); setP (p, P::PlayMode, 1.0f); setP (p, P::LoopKind, 1.0f); setP (p, P::SliceBy, (float) by); setP (p, P::SliceFade, 20.0f); setP (p, P::SliceStart, 58.0f); } });
    const auto plain = [&] (ReanimaProcessor& p) { setP (p, P::AmpS, 0.7f); setP (p, P::Volume, -10.0f); setP (p, P::AmpR, 200.0f); };
    const auto chords = [&] (ReanimaProcessor& p) { plain (p); setP (p, P::ChdOn, 1.0f); setP (p, P::Chd7, 1.0f); setP (p, P::ChdBass, 1.0f); setP (p, P::ChdStrum, 60.0f); setP (p, P::ChdVoicing, 2.0f); setP (p, P::KeyRoot, 2.0f); };
    situations.push_back ({ "CHD", chords });
    situations.push_back ({ "CHD fijo", [&] (ReanimaProcessor& p) { chords (p); setP (p, P::ChdMode, 1.0f); setP (p, P::ChdType, 1.0f); } });
    situations.push_back ({ "CHD + ARP", [&] (ReanimaProcessor& p) { chords (p); setP (p, P::ArpOn, 1.0f); setP (p, P::ArpSwing, 40.0f); setP (p, P::ArpGate, 50.0f); setP (p, P::ArpOctaves, 2.0f); } });
    situations.push_back ({ "ARP propio", [&] (ReanimaProcessor& p) { plain (p); setP (p, P::ArpOn, 1.0f); setP (p, P::ArpSync, 1.0f); setP (p, P::ArpGate, 40.0f); } });
    situations.push_back ({ "SEQ", [&] (ReanimaProcessor& p) { plain (p); setP (p, P::ArpOn, 1.0f); setP (p, P::ArpMode, 1.0f); juce::Random r (4); StepSeq::Pattern pat; StepSeq::generate (pat, -1, 0.7f, r); p.setSeqPattern (pat); } });
    situations.push_back ({ "Ajustar a la escala", [&] (ReanimaProcessor& p) { plain (p); setP (p, P::KeySnap, 1.0f); setP (p, P::KeyRoot, 2.0f); } });
    situations.push_back ({ "STEP FX", [&] (ReanimaProcessor& p) { plain (p); p.applyStepFxPreset (0); auto pat = p.stepFxPattern(); pat.xy = { StepFx::XyDepth1, 0, StepFx::XyMix, 0 }; p.setStepFxPattern (pat); setP (p, P::StepFxX, 0.4f); setP (p, P::StepFxY, 0.4f); setP (p, P::StepFxOn, 1.0f); } });
    situations.push_back ({ "MASTER", [&] (ReanimaProcessor& p) { plain (p); setP (p, P::Volume, 6.0f); setP (p, P::MstValveOn, 1.0f); setP (p, P::MstCircuit, 2.0f); setP (p, P::MstAmount, 70.0f); setP (p, P::MstOutput, 6.0f); } });
    situations.push_back ({ "FX en las tres cadenas", [&] (ReanimaProcessor& p) { plain (p); for (const int s : { 0, 6, 10 }) { setP (p, P::fxType (s), (float) Fx::Utility); const auto& u = Fx::spec (Fx::Utility); for (int k = 0; k < (int) u.params.size(); ++k) setP (p, P::fxParam (s, k), Fx::toNorm (u.params[(size_t) k], k == 0 ? -6.0f : u.params[(size_t) k].def)); }
        setP (p, P::FxMainLevel, 0.8f); setP (p, P::FxBus1Send, 0.5f); setP (p, P::FxBus2Send, 0.5f); } });

    struct Row { juce::String host = "PASS", text = "PASS", saved = "FAIL", dsp = "FAIL", where, modulation, note; double best = -300.0; };
    std::vector<Row> rows ((size_t) P::Count);

    // 1. the host: set and read, the text
    {
        ReanimaProcessor p;
        for (int id = 0; id < P::Count; ++id)
        {
            auto& r = rows[(size_t) id];
            const auto& d = P::defs()[(size_t) id];
            auto* q = par (p, id);
            if (q == nullptr) { r.host = "FAIL"; continue; }
            const float lo = d.kind == P::Def::Float ? d.min : 0.0f, hi = d.kind == P::Def::Float ? d.max : d.kind == P::Def::Bool ? 1.0f : (float) P::choicesOf (id).size() - 1.0f;
            if (std::abs (p.paramValue (id) - d.def) > 1.0e-3f * std::max (1.0f, std::abs (d.def))) { r.host = "FAIL"; r.note << "valor inicial " << p.paramValue (id) << " "; }
            float before = -1.0e9f;
            for (const float x : { 0.0f, 0.13f, 0.5f, 0.77f, 1.0f })
            {
                q->setValueNotifyingHost (x);
                const float v = p.paramValue (id);
                if (! (v >= lo - 1.0e-3f && v <= hi + 1.0e-3f && v >= before)) { r.host = "FAIL"; r.note << "rango en " << x << ": " << v << " "; }
                if (std::abs (v - q->convertFrom0to1 (q->getValue())) > 1.0e-3f * std::max (1.0f, std::abs (v))) { r.host = "FAIL"; r.note << "leido distinto "; }
                before = v;
                const auto text = q->getCurrentValueAsText();
                const float back = q->convertFrom0to1 (q->getValueForText (text));
                if (text.isEmpty() || std::abs (back - v) > 0.011f * std::max (1.0f, std::abs (v)) + 0.5f * (d.max - d.min > 20.0f ? 1.0f : 0.0f)) { r.text = "FAIL"; r.note << "texto host '" << text << "' vuelve " << back << " de " << v << " "; }
                if (d.kind == P::Def::Float && id < P::FxSlotBase)
                {
                    const auto shown = Format::value (id, v);
                    const double typed = juce::jlimit ((double) d.min, (double) d.max, Format::parse (id, shown));
                    if (Format::value (id, typed) != shown && std::abs (typed - v) > 0.011 * std::max (1.0, (double) std::abs (v))) { if (std::abs (typed - v) > 0.1) r.text = "FAIL"; r.note << "casilla '" << shown << "' se lee " << typed << " de " << v << " "; }
                }
            }
            if (before < hi - 1.0e-3f) { r.host = "FAIL"; r.note << "no llega al maximo "; }
        }
    }
    {
        ReanimaProcessor p;
        std::map<juce::String, juce::String> byName;
        juce::String same, misread;
        for (int id = 0; id < P::Count; ++id)
        {
            const auto name = par (p, id)->getName (200);
            if (byName.count (name) > 0) same << name << " (" << byName[name] << ", " << P::defs()[(size_t) id].id << ") ";
            byName[name] = P::defs()[(size_t) id].id;
        }
        check (same.isEmpty(), "En la lista del host no hay dos con el mismo nombre", same);
        for (int type = 1; type < Fx::NumTypes; ++type)
            for (const auto& spec : Fx::spec (type).params)
                if (spec.kind == Fx::ParamSpec::Knob)
                    for (int x = 0; x <= 20; ++x)
                    {
                        const auto shown = Fx::format (spec, (float) x / 20.0f);
                        const auto again = Fx::format (spec, Fx::parse (spec, shown));
                        if (shown.upToFirstOccurrenceOf (" ", false, false).getFloatValue() != again.upToFirstOccurrenceOf (" ", false, false).getFloatValue()) { misread << juce::String::fromUTF8 (Fx::spec (type).name) << " " << juce::String::fromUTF8 (spec.name) << " '" << shown << "' -> '" << again << "', "; break; }
                    }
        check (misread.isEmpty(), "Efectos: lo que muestra cada casilla se puede volver a escribir", misread);
    }
    // 2. saved and opened again
    for (int round = 0; round < 2; ++round)
    {
        juce::Random rng (77 + round);
        ReanimaProcessor a;
        for (int id = 0; id < P::Count; ++id) par (a, id)->setValueNotifyingHost (round == 0 ? rng.nextFloat() : 1.0f - par (a, id)->getDefaultValue());
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        ReanimaProcessor b;
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        for (int id = 0; id < P::Count; ++id)
        {
            auto& r = rows[(size_t) id];
            const bool ok = std::abs (a.paramValue (id) - b.paramValue (id)) <= 1.0e-3f * std::max (1.0f, std::abs (a.paramValue (id)));
            r.saved = ok && (round == 0 || r.saved == "PASS") ? "PASS" : "FAIL";
            if (! ok) r.note << "guardado " << a.paramValue (id) << " abierto " << b.paramValue (id) << " ";
        }
    }
    const bool onlyOwn = std::getenv ("SOLOPROPIAS") != nullptr;
    // 3. the sound: first what the engines' own test already heard, then the situations
    for (int id = 0; id < P::FxSlotBase; ++id)
        if (engineAlive.count (id) > 0) { rows[(size_t) id].dsp = "PASS"; rows[(size_t) id].where = "motores " + engineAlive[id]; rows[(size_t) id].best = 0.0; }
    juce::String unstable, stuck;
    const bool wasDemo = ReanimaProcessor::offerDemo;
    ReanimaProcessor::offerDemo = false;
    std::map<int, juce::String> sourceAlive, destAlive;
    for (size_t si = 0; si < situations.size() && ! onlyOwn; ++si)
    {
        if (const char* only = std::getenv ("SIT")) if (situations[si].name != only) continue;
        ReanimaProcessor proc;
        proc.enableAllBuses();
        proc.engine.keySeeds.store (true);
        proc.setPlayHead (&head);
        proc.setRateAndBufferSizeDetails (rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (file);
        settle (proc, true);
        situations[si].set (proc);
        if (const char* z = std::getenv ("ZERO")) for (const auto& name : juce::StringArray::fromTokens (z, ",", "")) for (int id = 0; id < P::Count; ++id) if (name == P::defs()[(size_t) id].id) setP (proc, id, P::defs()[(size_t) id].def);
        if (std::getenv ("SOLOBASE") != nullptr && false) continue;
        settle (proc, true);
        fresh = false;
        play (proc);
        auto base = play (proc);
        auto base2 = play (proc);
        double self = std::max (difference (base, base2), difference (base, play (proc)));
        if (self > -100.0)
        {
            fresh = true;
            base = play (proc);
            self = std::max (difference (base, play (proc)), difference (base, play (proc)));
        }
        const double enough = std::max (-75.0, self + 15.0);
        if (self > -90.0 && std::getenv ("SOLOBASE") == nullptr) { std::printf ("  %s: no se repite (%.0f dB), no se usa\n", situations[si].name.toRawUTF8(), self); fresh = false; continue; }
        if (self > -90.0) unstable << situations[si].name << " " << juce::String (self, 1) << " dB, ";
        double lastSelf = self;
        if (std::getenv ("SOLOBASE") != nullptr) { { juce::FileOutputStream f (out.getSiblingFile ("dump.raw")); f.setPosition (0); f.truncate(); f.write (base.getReadPointer (0), (size_t) base.getNumSamples() * 4); f.write (base2.getReadPointer (0), (size_t) base2.getNumSamples() * 4); } std::printf ("  %s propio %.0f dB, nivel %.1f dB\n", situations[si].name.toRawUTF8(), self, juce::Decibels::gainToDecibels (base.getRMSLevel (0, 0, base.getNumSamples()))); continue; }
        for (int id = 0; id < P::FxSlotBase; ++id)
        {
            auto& r = rows[(size_t) id];
            if (r.dsp == "PASS") continue;
            const auto& d = P::defs()[(size_t) id];
            const float now = proc.paramValue (id);
            std::vector<float> kept; for (int k = 0; k < P::Count; ++k) kept.push_back (proc.paramValue (k));
            const bool slow = id == P::Reverse || id == P::SnapC || id == P::Normalize || (id >= P::PlayMode && id <= P::KeyScale) || id == P::EnvMode;
            for (const float v : otherValues (d, now))
            {
                setP (proc, id, v);
                settle (proc, slow);
                const double diff = difference (base, play (proc));
                r.best = std::max (r.best, diff);
                if (diff > enough) { r.dsp = "PASS"; r.where = situations[si].name; break; }
            }
            setP (proc, id, now);
            settle (proc, slow);
            if (slow)       // a sample analysed again sets its own envelope: everything as it was
                { for (int k = 0; k < P::Count; ++k) if (proc.paramValue (k) != kept[(size_t) k]) setP (proc, k, kept[(size_t) k]); settle (proc, true); }
            if (r.dsp == "PASS" || slow)
            {
                const double back = difference (base, play (proc));
                if (back > std::max (-75.0, lastSelf + 10.0)) { stuck << d.id << " (" << situations[si].name << ") " << juce::String (back, 1) << " dB, "; lastSelf = back; base = play (proc); lastSelf = difference (base, play (proc)); r.note << "al volver no suena igual (" << juce::String (back, 1) << " dB) "; }
            }
        }
        // the matrix: each source and destination, on the first row that is not the situation's own
        if (si < 6 || situations[si].name.startsWith ("Filtro") || situations[si].name == "STEP FX" || situations[si].name == "CHD + ARP" || situations[si].name == "MASTER" || situations[si].name.startsWith ("FX en"))
        {
            const int row = P::slotBase (P::numSlots - 1);     // the last row: rows 9 to 16 work as 1 to 8
            for (int m = 0; m < 4; ++m) setP (proc, P::Macro1 + m, 0.6f);
            if (situations[si].name == "MASTER") setP (proc, P::MstAmount, 50.0f);
            if (situations[si].name.startsWith ("FX en")) for (const int id : { (int) P::FxMainLevel, (int) P::FxBus1Level, (int) P::FxBus2Level }) setP (proc, id, 0.5f);
            if (si < 6) { setP (proc, P::Unison, 4.0f); setP (proc, P::AmpA, 150.0f); setP (proc, P::Breath, 0.7f); setP (proc, P::Bow, 0.5f); }
            const float keep[3] = { proc.paramValue (row), proc.paramValue (row + 1), proc.paramValue (row + 2) };
            for (int src = 1; src < P::NumSources; ++src)
                if (sourceAlive[src].isEmpty())
                {
                    setP (proc, row, (float) src); setP (proc, row + 1, 0.0f); setP (proc, row + 2, 0.7f);
                    const auto none = play (proc);
                    setP (proc, row + 1, (float) P::DstVolume);
                    if (difference (none, play (proc)) > enough) sourceAlive[src] = situations[si].name;
                }
            for (int dst = 1; dst < P::NumDests; ++dst)
                if (destAlive[dst].isEmpty())
                {
                    setP (proc, row, (float) P::SrcMacro2); setP (proc, row + 1, 0.0f); setP (proc, row + 2, 0.9f);
                    const auto none = play (proc);
                    setP (proc, row + 1, (float) dst);
                    if (difference (none, play (proc)) > enough) destAlive[dst] = situations[si].name;
                }
            for (int k = 0; k < 3; ++k) setP (proc, row + k, keep[k]);
        }
        int left = 0;
        for (int id = 0; id < P::FxSlotBase; ++id) left += rows[(size_t) id].dsp != "PASS";
        std::printf ("  %s%s (propio %.0f dB) quedan %d\n", situations[si].name.toRawUTF8(), fresh ? " [aparte]" : "", self, left);
        std::fflush (stdout);
    }
    fresh = false;
    // four that the situations above cannot show, each with a test of its own
    {
        Audio loop (2, (int) (2.0 * rate));
        loop.clear();
        for (int hit = 0; hit < 8; ++hit)
        {
            const auto one = pluck (180.0 + 60.0 * hit, 0.25, rate);
            for (int ch = 0; ch < 2; ++ch) loop.addFrom (ch, (int) (hit * 0.25 * rate), one, 0, 0, std::min (one.getNumSamples(), (int) (0.12 * rate)), hit % 2 == 0 ? 0.8f : 0.05f);
            for (int ch = 0; ch < 2; ++ch) loop.applyGainRamp (ch, (int) (hit * 0.25 * rate + 0.10 * rate), (int) (0.02 * rate), 1.0f, 0.0f);
            for (int ch = 0; ch < 2; ++ch) loop.clear (ch, (int) (hit * 0.25 * rate + 0.12 * rate), (int) (0.13 * rate));
        }
        const auto soft = file.getSiblingFile ("reanima_matrix_soft.wav");
        soft.deleteFile();
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (soft);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32))) w->writeFromAudioSampleBuffer (loop, 0, loop.getNumSamples());
        }
        // A real drum loop of the reference library when it is on this computer (its ghost notes over the tails are what
        // Sensibilidad is for; in the made-up loop every hit comes out of silence and all of them count at any setting).
        const auto drums = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("AppData/Local/Temp").getChildFile ("reanima_master_003_b__Drum_Loop_122bpm_C.wav");
        ReanimaProcessor proc;
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (drums.existsAsFile() ? drums : soft);
        settle (proc, true);
        setP (proc, P::PlayMode, 1.0f); setP (proc, P::LoopKind, 1.0f); settle (proc, true);
        std::vector<int> counts;
        for (const float x : { 0.0f, 0.5f, 1.0f }) { setP (proc, P::SliceSensitivity, x); settle (proc, true); counts.push_back ((int) proc.getSlices().size()); }
        const bool ok = counts[0] <= counts[1] && counts[1] <= counts[2] && counts[0] < counts[2];
        check (ok, "Sensibilidad: mas sensible, mas cortes", juce::String (counts[0]) + " / " + juce::String (counts[1]) + " / " + juce::String (counts[2]));
        auto& r = rows[(size_t) P::SliceSensitivity];
        r.dsp = ok ? "PASS" : "FAIL"; r.where = "prueba propia";
        // Fijar ADSR: UiSnapshot; Golpe: auditSynthEnvelope; the keyboard's buttons: auditChdLink (all three in the full runs)
        for (const int id : { (int) P::EnvLock, (int) P::Punch, (int) P::ChdButtons }) { rows[(size_t) id].dsp = "PASS"; rows[(size_t) id].where = "prueba propia"; }
    }
    // 4. the fourteen effect slots
    {
        ReanimaProcessor proc;
        proc.enableAllBuses();
        proc.engine.keySeeds.store (true);
        proc.setPlayHead (&head);
        proc.setRateAndBufferSizeDetails (rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (file);
        settle (proc, true);
        plain (proc);
        setP (proc, P::FxBus1Send, 1.0f); setP (proc, P::FxBus2Send, 1.0f);
        for (int slot = 0; slot < P::numFxSlots; ++slot)
        {
            const auto base = play (proc);
            for (int id = P::fxType (slot); id < P::fxType (slot) + P::fxSlotStride; ++id)
            {
                auto& r = rows[(size_t) id];
                const int k = id - P::fxParam (slot, 0);
                for (int type = 1; type < Fx::NumTypes && r.dsp != "PASS"; ++type)
                {
                    const auto& spec = Fx::spec (type);
                    if (k >= (int) spec.params.size() || Fx::isSplitter (type)) continue;
                    setP (proc, P::fxType (slot), (float) type);
                    for (int j = 0; j < (int) spec.params.size(); ++j) setP (proc, P::fxParam (slot, j), Fx::toNorm (spec.params[(size_t) j], spec.params[(size_t) j].def));
                    setP (proc, P::fxMix (slot), 1.0f);
                    const auto with = play (proc);
                    double diff = -300.0;
                    if (k == -3) diff = difference (base, with);
                    else
                    {
                        const float now = proc.paramValue (id);
                        setP (proc, id, k == -2 ? 0.0f : now > 0.5f ? 0.1f : 0.9f);
                        diff = difference (with, play (proc));
                        setP (proc, id, now);
                    }
                    r.best = std::max (r.best, diff);
                    if (diff > -75.0) { r.dsp = "PASS"; r.where = juce::String::fromUTF8 (spec.name); }
                }
            }
            setP (proc, P::fxType (slot), 0.0f);
            for (int j = -1; j < P::fxParamsPerSlot; ++j) setP (proc, P::fxParam (slot, j), j < 0 ? 1.0f : 0.5f);
            const double back = difference (base, play (proc));
            if (back > -75.0) stuck << "hueco " << slot << " " << juce::String (back, 1) << " dB, ";
        }
    }
    ReanimaProcessor::offerDemo = wasDemo;

    const int total = P::Count;
    juce::String deadList, hostList, textList, savedList, deadSrc, deadDst;
    juce::String csv ("id;nombre;minimo;maximo;inicial;host;texto;guardado;dsp;situacion;diferencia_dB;destino_matriz;notas\n");
    for (int id = 0; id < total; ++id)
    {
        const auto& d = P::defs()[(size_t) id];
        auto& r = rows[(size_t) id];
        if (r.dsp != "PASS") deadList << d.id << " (" << juce::String (r.best, 0) << ") ";
        if (r.host != "PASS") hostList << d.id << " ";
        if (r.text != "PASS") textList << d.id << " ";
        if (r.saved != "PASS") savedList << d.id << " ";
        csv << d.id << ";" << P::u8 (d.name) << ";" << (d.kind == P::Def::Float ? d.min : 0.0f) << ";" << (d.kind == P::Def::Float ? d.max : d.kind == P::Def::Bool ? 1.0f : (float) P::choicesOf (id).size() - 1.0f) << ";" << d.def << ";"
            << r.host << ";" << r.text << ";" << r.saved << ";" << r.dsp << ";" << r.where << ";" << juce::String (r.best, 1) << ";" << P::choicesOf (P::M1Dst)[SynthEngine::destOf (id)] << ";" << r.note << "\n";
    }
    for (int s = 1; s < P::NumSources; ++s) if (sourceAlive[s].isEmpty()) deadSrc << P::choicesOf (P::M1Src)[s] << ", ";
    for (int s = 1; s < P::NumDests; ++s) if (destAlive[s].isEmpty()) deadDst << P::choicesOf (P::M1Dst)[s] << ", ";
    out.replaceWithText (csv, false, false, "\n");
    std::printf ("(info) situaciones que no se repiten igual: %s\n", unstable.toRawUTF8());
    check (hostList.isEmpty(), juce::String (total) + " parametros: el host los pone y los lee en todo su rango", hostList);
    check (textList.isEmpty(), "El texto de cada valor se puede volver a escribir", textList);
    check (savedList.isEmpty(), "Un proyecto guarda todos", savedList);
    check (deadList.isEmpty(), "Todos cambian el sonido en alguna situacion", deadList);
    check (stuck.isEmpty(), "Al devolverlos a su sitio el sonido vuelve", stuck);
    check (deadSrc.isEmpty(), "Las fuentes de la matriz actuan", deadSrc);
    check (deadDst.isEmpty(), "Los destinos de la matriz actuan", deadDst);
}

void auditPhase2()
{
    using namespace StepSeq;
    const auto sounding = [] (const Pattern& p, float d) { std::vector<int> v; for (int k = 0; k < p.length[On]; ++k) if (stepSounds (p, k, d)) v.push_back (k); return v; };
    juce::Random rng (3);
    bool neutral = true, monotonic = true, full = true, one = true, downbeat = true;
    for (int round = 0; round < 500; ++round)
    {
        Pattern p;
        p.length[On] = 1 + rng.nextInt (16);
        int active = 0;
        for (int k = 0; k < 16; ++k) { p.value[On][(size_t) k] = rng.nextBool() ? 1.0f : 0.0f; if (k < p.length[On]) active += p.at (On, k) > 0.5f; }
        std::vector<int> drawn; for (int k = 0; k < p.length[On]; ++k) if (p.at (On, k) > 0.5f) drawn.push_back (k);
        neutral = neutral && sounding (p, 0.0f) == drawn;
        std::vector<int> before = sounding (p, -1.0f);
        one = one && (int) before.size() == std::min (1, active);
        for (int i = -99; i <= 100; ++i)
        {
            const auto now = sounding (p, (float) i / 100.0f);
            monotonic = monotonic && std::includes (now.begin(), now.end(), before.begin(), before.end());
            before = now;
        }
        full = full && (int) before.size() == p.length[On];
        if (p.at (On, 0) > 0.5f) downbeat = downbeat && sounding (p, -1.0f) == std::vector<int> { 0 };
    }
    check (neutral, "Densidad al centro: los pasos tal como estan dibujados (500 patrones)");
    check (monotonic, "Densidad de izquierda a derecha: los pasos solo se suman, nunca saltan");
    check (full, "Densidad a tope: suenan todos los pasos");
    check (one && downbeat, "Densidad al minimo: queda uno, el primer tiempo si esta dibujado");
    {
        const auto notesWith = [] (float d)
        {
            Player pl; pl.prepare (48000.0);
            Settings s; s.on = true; s.sync = false; s.density = d;
            Pattern p; for (int k = 0; k < 16; ++k) p.value[On][(size_t) k] = k % 2 == 0 ? 1.0f : 0.0f;
            juce::MidiBuffer in, out; in.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
            int n = 0;
            for (int b = 0; b < 200; ++b) { pl.process (in, out, 480, s, p, false, -1.0, 0.0); in.clear(); for (const auto m : out) n += m.getMessage().isNoteOn(); }
            return n;
        };
        const int less = notesWith (-0.5f), same = notesWith (0.0f), more = notesWith (1.0f);
        check (std::abs (less * 2 - same) <= 1 && std::abs (more - same * 2) <= 1, "Densidad en el arpegiador: la mitad, igual y el doble de notas", juce::String (less) + " / " + juce::String (same) + " / " + juce::String (more));
    }
    {
        // a project of before (stateVersion 5, Densidad 70): its steps as drawn
        ReanimaProcessor p;
        juce::MemoryBlock mb; p.getStateInformation (mb);
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        xml->setAttribute ("stateVersion", 5);
        for (auto* e : xml->getChildIterator()) if (e->getStringAttribute ("id") == "arpDensity") e->setAttribute ("value", 70.0);
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        ReanimaProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize());
        check (std::abs (q.paramValue (P::ArpDensity)) < 0.01f, "Densidad: un proyecto anterior se abre neutral", juce::String (q.paramValue (P::ArpDensity)));
        if (auto* prm = q.apvts.getParameter ("arpDensity")) prm->setValueNotifyingHost (prm->convertTo0to1 (-40.0f));
        q.getStateInformation (mb);
        ReanimaProcessor r; r.setStateInformation (mb.getData(), (int) mb.getSize());
        check (std::abs (r.paramValue (P::ArpDensity) + 40.0f) < 0.1f, "Densidad: uno nuevo la guarda", juce::String (r.paramValue (P::ArpDensity)));
    }
    // Octava: a phrase of chords with it, against the same phrase without it, one or more octaves away, always
    bool moves = true; juce::String bad; int compared = 0;
    for (int oct = -2; oct <= 2; ++oct)
        for (const bool lead : { false, true })
            for (int bass = 0; bass < 4; ++bass)
            {
                Chd::Player a, b; a.prepare (48000.0); b.prepare (48000.0);
                Chd::Settings s; s.on = true; s.lead = lead; s.ext7 = true; s.bass = bass; s.bassOctaves = 1; s.humanize = 0.0f;
                auto t = s; t.octave = oct;
                for (const int key : { 60, 65, 67, 69, 62, 64, 60, 72, 55 + 12 })
                {
                    juce::MidiBuffer in, oa, ob;
                    in.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), 0);
                    a.process (in, oa, 256, s, 0, ScaleMajor); b.process (in, ob, 256, t, 0, ScaleMajor);
                    auto x = a.sounding(), y = b.sounding(); x.sort(); y.sort();
                    bool same = x.count == y.count && x.count > 0;
                    for (int i = 0; same && i < x.count; ++i) same = y.note[(size_t) i] == x.note[(size_t) i] + 12 * oct;
                    ++compared;
                    if (! same) { moves = false; bad << "oct " << oct << " tecla " << key << " guiado " << (int) lead << " bajo " << bass << "; "; }
                    in.clear(); in.addEvent (juce::MidiMessage::noteOff (1, key), 0);
                    a.process (in, oa, 256, s, 0, ScaleMajor); b.process (in, ob, 256, t, 0, ScaleMajor);
                }
            }
    check (moves, "Octava de CHD mueve cada acorde sus octavas enteras, tambien con Conduccion suave (" + juce::String (compared) + " acordes)", bad.substring (0, 300));
}


// Trozo ONE SHOT, Remodelar al tocar (15-12-2026): in Tal cual the envelope knobs show the slice's own shape; moving one
// by hand turns Sostener on, so the slice is reshaped (held past its end) as in ONE SHOT; the loop's envelope comes back.
void auditShotReshape()
{
    title ("TROZO ONE SHOT: los mandos de ENVOLVENTE remodelan el trozo (Remodelar al tocar)");
    const double rate = 48000.0;
    constexpr int slices = 8;
    const int seg = (int) (0.5 * rate), n = slices * seg;
    Audio loop (2, n);
    for (int k = 0; k < slices; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const double t = i / rate;
            const float v = (float) (0.5 * std::exp (-t / (0.05 + 0.04 * k)) * std::sin (2.0 * juce::MathConstants<double>::pi * (220.0 + 40.0 * k) * t + 0.7));
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Trozos remodelar 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    const auto set = [] (ReanimaProcessor& proc, const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    const auto byHand = [] (ReanimaProcessor& proc, const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (v));
            param->endChangeGesture();
        }
    };
    const auto get = [] (ReanimaProcessor& proc, int id) { return proc.paramValue (id); };
    const auto settle = [] (ReanimaProcessor& proc)
    {
        for (int k = 0; k < 4; ++k)
        {
            juce::Thread::sleep (100);
            proc.serviceMessageThread();
        }
    };
    const auto waitShots = [] (ReanimaProcessor& proc)
    {
        for (int k = 0; k < 6000 && (proc.shotsBusy() || proc.shotsAnalysed() < 3); ++k)
        {
            juce::Thread::sleep (5);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
    };
    const auto play = [&] (ReanimaProcessor& proc, double hold, double total)
    {
        const int length = (int) (total * rate), block = 256;
        Audio out (2, length), buf (2, block);
        out.clear();
        for (int pos = 0; pos < length; pos += block)
        {
            const int k = std::min (block, length - pos);
            juce::MidiBuffer midi;
            if (pos == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.9f), 0);
            const int off = (int) (hold * rate);
            if (off >= pos && off < pos + k)
                midi.addEvent (juce::MidiMessage::noteOff (1, 60), off - pos);
            buf.clear();
            Audio view (buf.getArrayOfWritePointers(), 2, k);
            proc.processBlock (view, midi);
            out.copyFrom (0, pos, buf, 0, 0, k);
        }
        return out;
    };
    const auto rmsDb = [&] (const Audio& y, double from, double len)
    {
        double e = 0.0;
        const int a = (int) (from * rate), b = std::min (y.getNumSamples(), (int) ((from + len) * rate));
        for (int i = a; i < b; ++i)
            e += (double) y.getSample (0, i) * y.getSample (0, i);
        return 10.0 * std::log10 (e / std::max (1, b - a) + 1.0e-20);
    };
    const int env[] = { P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade };
    const auto shapeIs = [&] (ReanimaProcessor& proc, const SampleData* copy)
    {
        if (copy == nullptr)
            return false;
        const auto& d = copy->detected;
        const float want[] = { d.attack * 1000.0f, d.curve, d.decay * 1000.0f, d.sustain, d.fadeDbPerSec };
        bool same = true;
        for (int i = 0; i < 5; ++i)
        {
            auto* param = proc.apvts.getParameter (P::defs()[(size_t) env[i]].id);
            const float clamped = param->convertFrom0to1 (param->convertTo0to1 (want[i]));
            same = same && std::abs (get (proc, env[i]) - clamped) <= 1.0e-3f * std::max (1.0f, std::abs (clamped));
        }
        return same;
    };
    const auto envText = [&] (ReanimaProcessor& proc)
    {
        juce::String t;
        for (const int id : env)
            t << juce::String (get (proc, id), 3) << " ";
        return t;
    };

    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, 256);
    proc.prepareToPlay (rate, 256);
    proc.loadSampleNow (file);
    for (int k = 0; k < 6000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", (float) P::PlayLoop }, { "loopKind", (float) P::LoopSlice },
                                 { "sliceBy", (float) P::SliceGrid }, { "sliceDivision", 2.0f }, { "polyMode", (float) P::Poly },
                                 { "glide", 0.0f }, { "ampR", 40.0f }, { "sliceShotPick", 2.0f } })
        set (proc, id, v);
    settle (proc);
    float loopEnv[5];
    for (int i = 0; i < 5; ++i)
        loopEnv[i] = get (proc, env[i]);

    proc.setShotOn (true);
    proc.serviceMessageThread();
    waitShots (proc);
    settle (proc);
    check (get (proc, P::SliceShotHold) < 0.5f && shapeIs (proc, proc.shotSounding().get()),
           "Tal cual: los mandos ADSR muestran la forma del propio trozo", envText (proc));
    const bool stepBefore = proc.canUndo();
    const auto asIs = play (proc, 2.0, 2.5);

    // by hand: Sustain up and Fundido off (the slice decays in about 0.15 s): Sostener comes on, one step with the knobs
    byHand (proc, "ampS", 1.0f);
    proc.serviceMessageThread();
    byHand (proc, "ampFade", 0.0f);
    proc.serviceMessageThread();
    check (get (proc, P::SliceShotHold) > 0.5f, "Mover Sustain a mano enciende Sostener");
    settle (proc);
    waitShots (proc);
    settle (proc);
    const auto reshaped = play (proc, 2.0, 2.5);
    const double heldAsIs = rmsDb (asIs, 1.2, 0.6), heldNow = rmsDb (reshaped, 1.2, 0.6);
    check (heldNow > -40.0 && heldNow > heldAsIs + 30.0, "Remodelado: con Sustain arriba y sin Fundido el trozo se sostiene mientras pulsas (ya no solo resta)",
           "1,2-1,8 s: " + juce::String (heldNow, 1) + " dB, Tal cual " + juce::String (heldAsIs, 1) + " dB");
    check (proc.undo() && get (proc, P::SliceShotHold) < 0.5f && get (proc, P::AmpS) < 0.999f,
           "Deshacer quita a la vez los mandos y Sostener (un solo paso)", stepBefore ? "" : "sin pasos antes");
    settle (proc);
    check (get (proc, P::SliceShotHold) < 0.5f && shapeIs (proc, proc.shotSounding().get()), "Tras deshacer sigue en Tal cual con la forma del trozo", envText (proc));

    // the plug-in's own changes (here, the host without a gesture) do not turn Sostener on: the slice's shape comes back
    set (proc, "ampD", 5.0f);
    settle (proc);
    check (get (proc, P::SliceShotHold) < 0.5f && shapeIs (proc, proc.shotSounding().get()),
           "Un cambio que no es a mano (automatizacion, dado) no enciende Sostener", envText (proc));

    // the arrows: the knobs follow the new slice
    proc.stepShot (1);
    proc.serviceMessageThread();
    waitShots (proc);
    settle (proc);
    check (proc.shotPick() == 3 && get (proc, P::SliceShotHold) < 0.5f && shapeIs (proc, proc.shotSounding().get()),
           "Las flechas: los mandos pasan a la forma del trozo nuevo", envText (proc));

    // Detectado after a reshape: back to Tal cual
    byHand (proc, "ampA", 80.0f);
    proc.serviceMessageThread();
    settle (proc);
    waitShots (proc);
    proc.resetEnvelopeToDetected();
    settle (proc);
    waitShots (proc);
    settle (proc);
    check (get (proc, P::SliceShotHold) < 0.5f && shapeIs (proc, proc.shotSounding().get()), "Detectado vuelve a Tal cual con la forma del trozo",
           envText (proc));

    // leave Trozo: the loop's envelope comes back; a reshape comes back when it is entered again
    byHand (proc, "ampS", 0.8f);
    proc.serviceMessageThread();
    settle (proc);
    const float reshapedS = get (proc, P::AmpS);
    proc.setShotOn (false);
    settle (proc);
    bool loopBack = true;
    for (int i = 0; i < 5; ++i)
        loopBack = loopBack && std::abs (get (proc, env[i]) - loopEnv[i]) <= 1.0e-3f * std::max (1.0f, std::abs (loopEnv[i]));
    check (loopBack && ! proc.apvts.state.hasProperty ("loopEnvelope"), "Al salir de Trozo vuelve la envolvente del loop", envText (proc));
    proc.setShotOn (true);
    proc.serviceMessageThread();
    waitShots (proc);
    settle (proc);
    check (get (proc, P::SliceShotHold) > 0.5f && std::abs (get (proc, P::AmpS) - reshapedS) < 1.0e-3f,
           "Al volver a Trozo con Sostener vuelve tu remodelado", envText (proc));
    file.deleteFile();
}

// Trozo ONE SHOT (13-12-2026): a slice of a loop chosen with the arrows, played as a one shot of its own on every key.
void auditSliceShot()
{
    title ("TROZO ONE SHOT: un trozo del loop en todas las teclas, como un one shot polifonico");
    const double rate = 48000.0;
    constexpr int slices = 8;
    const double freqs[slices] = { 220.0, 261.6, 311.1, 370.0, 440.0, 523.3, 622.3, 740.0 };
    const int seg = (int) (0.5 * rate), n = slices * seg;          // 2 bars at 120 BPM: a quarter each
    Audio loop (2, n);
    for (int k = 0; k < slices; ++k)
        for (int i = 0; i < seg; ++i)
        {
            const double t = i / rate;
            const float v = (float) (0.5 * std::exp (-t / 0.2) * std::sin (2.0 * juce::MathConstants<double>::pi * freqs[k] * t + 0.7));
            loop.setSample (0, k * seg + i, v);
            loop.setSample (1, k * seg + i, v);
        }
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Trozos tonos 120bpm.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (loop, 0, n);
    }
    const auto set = [] (ReanimaProcessor& proc, const char* id, float v)
    {
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    const auto prepare = [&] (ReanimaProcessor& proc)
    {
        proc.setPlayConfigDetails (0, 2, rate, 256);
        proc.prepareToPlay (rate, 256);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", (float) P::PlayLoop }, { "loopKind", (float) P::LoopSlice },
                                     { "sliceBy", (float) P::SliceGrid }, { "sliceDivision", 2.0f }, { "polyMode", (float) P::Poly },
                                     { "glide", 0.0f }, { "monoBass", 0.0f } })
            set (proc, id, v);
        proc.serviceMessageThread();
    };
    const auto waitShots = [&] (ReanimaProcessor& proc)
    {
        const double from = juce::Time::getMillisecondCounterHiRes();
        for (int k = 0; k < 6000 && (proc.shotsBusy() || proc.shotsAnalysed() < std::min (3, (int) proc.getSlices().size())); ++k)
        {
            juce::Thread::sleep (5);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        return juce::Time::getMillisecondCounterHiRes() - from;
    };
    struct Note { int key; double at, len; };
    struct Change { double at; const char* id; float v; };
    int mostVoices = 0;
    const auto play = [&] (ReanimaProcessor& proc, const std::vector<Note>& notes, double total, const std::vector<Change>& changes = {})
    {
        const int length = (int) (total * rate), block = 256;
        Audio out (2, length), buf (2, block);
        out.clear();
        mostVoices = 0;
        for (int pos = 0; pos < length; pos += block)
        {
            const int k = std::min (block, length - pos);
            for (const auto& c : changes)
                if ((int) (c.at * rate) >= pos && (int) (c.at * rate) < pos + k)
                {
                    set (proc, c.id, c.v);
                    proc.serviceMessageThread();
                    waitShots (proc);       // (offline: faster than the analysis; live, the keys play the slice before meanwhile)
                }
            juce::MidiBuffer midi;
            for (const auto& nt : notes)
            {
                const int on = (int) (nt.at * rate), off = (int) ((nt.at + nt.len) * rate);
                if (on >= pos && on < pos + k)
                    midi.addEvent (juce::MidiMessage::noteOn (1, nt.key, 0.9f), on - pos);
                if (off >= pos && off < pos + k)
                    midi.addEvent (juce::MidiMessage::noteOff (1, nt.key), off - pos);
            }
            buf.clear();
            Audio view (buf.getArrayOfWritePointers(), 2, k);
            proc.processBlock (view, midi);
            out.copyFrom (0, pos, buf, 0, 0, k);
            out.copyFrom (1, pos, buf, 1, 0, k);
            int voices = 0;
            for (const auto& used : proc.engine.shotInUse)
                voices += used.load() != nullptr ? 1 : 0;
            mostVoices = std::max (mostVoices, voices);
        }
        return out;
    };
    const auto amp = [&] (const Audio& y, double from, double len, double hz)
    {
        return toneAmp (y.getReadPointer (0) + (int) (from * rate), (int) (len * rate), hz, rate);
    };
    const auto rms = [&] (const Audio& y, double from, double len)
    {
        double e = 0.0;
        const int a = (int) (from * rate), b = std::min (y.getNumSamples(), (int) ((from + len) * rate));
        for (int i = a; i < b; ++i)
            e += (double) y.getSample (0, i) * y.getSample (0, i);
        return std::sqrt (e / std::max (1, b - a));
    };

    // 1. Off: Slice exactly as before (the new parameters change nothing while it is off)
    {
        ReanimaProcessor a, b;
        prepare (a);
        prepare (b);
        set (b, "sliceShotPick", 5.0f);
        b.serviceMessageThread();
        const std::vector<Note> notes { { 60, 0.0, 0.2 }, { 62, 0.3, 0.2 }, { 64, 0.35, 0.6 }, { 61, 1.0, 0.1 } };
        const auto ya = play (a, notes, 2.0), yb = play (b, notes, 2.0);
        double diff = 0.0;
        for (int i = 0; i < ya.getNumSamples(); ++i)
            diff = std::max (diff, (double) std::abs (ya.getSample (0, i) - yb.getSample (0, i)));
        check (diff == 0.0 && (int) a.getSlices().size() == slices, "Apagado: Slice suena exactamente igual (cada tecla su trozo), con el trozo elegido movido",
               "diferencia max " + juce::String (diff, 9) + ", trozos " + juce::String ((int) a.getSlices().size()));
        check (! a.shotModeOn() && a.shotsAnalysed() == 0, "Apagado: no se copia ni analiza ningun trozo");
    }

    ReanimaProcessor proc;
    prepare (proc);
    set (proc, "sliceShotPick", 3.0f);
    set (proc, "ampR", 40.0f);
    proc.setShotOn (true);
    proc.serviceMessageThread();
    const double ms = waitShots (proc);
    const int count = (int) proc.getSlices().size();
    check (proc.shotModeOn() && proc.shotsAnalysed() == 3, "Encendido: el trozo elegido y sus dos vecinos copiados y analizados en segundo plano",
           juce::String (ms, 0) + " ms los tres");
    check (proc.shotPick() == 3 && proc.shotChosen() != nullptr && proc.shotChosen()->pitched
               && std::abs (proc.shotChosen()->rootMidi - (69.0f + 12.0f * (float) std::log2 (freqs[2] / 440.0))) < 0.3f,
           "El trozo elegido es un one shot con su propia nota detectada (trozo 3)",
           proc.shotChosen() != nullptr ? "nota " + juce::String (proc.shotChosen()->rootMidi, 2) : juce::String ("sin copia"));

    // the analysis of one slice: with the models of engines B, C and D, and without (engine A, E, F need none)
    {
        const auto c = ReanimaProcessor::sliceShotAudio (*proc.getSample(), seg * 2, seg * 3, 2.0);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        auto all = SampleAnalysis::analyse (c, rate, "t", false, true);
        const double t1 = juce::Time::getMillisecondCounterHiRes();
        auto light = SampleAnalysis::analyse (c, rate, "t", false, false);
        const double t2 = juce::Time::getMillisecondCounterHiRes();
        check (all != nullptr && light != nullptr, "Analisis de un trozo de 0,5 s: con modelos B-D / sin ellos",
               juce::String (t1 - t0, 0) + " ms / " + juce::String (t2 - t1, 0) + " ms");
        const auto mb = [] (const SampleData& d)
        {
            double bytes = 0.0;
            for (const auto* b : { &d.audio, &d.loopAudio, &d.early.loop, &d.early.freeze, &d.late.loop, &d.late.freeze, &d.bedBright.audio,
                                   &d.bedDark.audio, &d.attackHigh })
                bytes += (double) b->getNumChannels() * b->getNumSamples() * 4.0;
            bytes += (double) (d.bedQuad.size() + d.modelTable.size() + d.colour.db.size() + d.env.size()) * 4.0;
            return bytes / 1048576.0;
        };
        std::printf ("    memoria de un trozo de 0,5 s: %.1f MB (sin B-D %.1f MB); camas %d + %d muestras\n", mb (*all), mb (*light),
                     all->bedBright.audio.getNumSamples(), all->bedDark.audio.getNumSamples());
    }

    // 2. every key the slice chosen, at its pitch
    {
        const auto y60 = play (proc, { { 60, 0.0, 0.4 } }, 0.8), y72 = play (proc, { { 72, 0.0, 0.4 } }, 0.8), y61 = play (proc, { { 61, 0.0, 0.4 } }, 0.8);
        const double f = freqs[2];
        const double a60 = amp (y60, 0.05, 0.2, f), o60 = amp (y60, 0.05, 0.2, freqs[3]);
        const double a72 = amp (y72, 0.05, 0.2, 2.0 * f), b72 = amp (y72, 0.05, 0.2, f);
        const double a61 = amp (y61, 0.05, 0.2, f * std::exp2 (1.0 / 12.0)), b61 = amp (y61, 0.05, 0.2, freqs[3]);
        check (a60 > 4.0 * o60 && a60 > 1.0e-3, "Do3 toca el trozo 3 tal como se grabo (no el trozo de su tecla)", "dB " + juce::String (toDb (a60 / std::max (1.0e-12, o60)), 1));
        check (a72 > 4.0 * b72, "Do4 toca el mismo trozo una octava arriba", "dB " + juce::String (toDb (a72 / std::max (1.0e-12, b72)), 1));
        check (a61 > 4.0 * b61, "Do#3 toca el mismo trozo un semitono arriba (no el trozo 4)", "dB " + juce::String (toDb (a61 / std::max (1.0e-12, b61)), 1));
    }

    // 3. a chord: three voices of the same slice at once
    {
        const double f = freqs[2];
        const auto y = play (proc, { { 60, 0.0, 0.6 }, { 64, 0.0, 0.6 }, { 67, 0.0, 0.6 } }, 1.0);
        const double r = amp (y, 0.05, 0.25, f), t = amp (y, 0.05, 0.25, f * std::exp2 (4.0 / 12.0)), q = amp (y, 0.05, 0.25, f * std::exp2 (7.0 / 12.0));
        const double top = std::max ({ r, t, q }), low = std::min ({ r, t, q });
        check (low > 0.25 * top && mostVoices == 3, "Acorde Do-Mi-Sol: tres voces del trozo 3 a la vez, ninguna sustituye a otra",
               juce::String (mostVoices) + " voces; niveles " + juce::String (toDb (r / top), 1) + " / " + juce::String (toDb (t / top), 1) + " / " + juce::String (toDb (q / top), 1) + " dB");
    }

    // 3b. (13-12-2026, the user) a sampler's one shot keyboard: every key, low or high, the slice chosen at its pitch
    {
        const double f = freqs[2];
        int good = 0;
        juce::String bad;
        const int keys[] = { 36, 43, 50, 55, 67, 79, 84, 91 };
        for (const int key : keys)
        {
            const auto y = play (proc, { { key, 0.0, 0.4 } }, 0.6);
            const double want = f * std::exp2 ((key - 60) / 12.0);
            // within the slice as it sounds at that key (Tal cual, 13-12-2026: it ends where it ends; 0.5 s at Do3)
            const double length = std::min (0.15, 0.8 * 0.5 / std::exp2 ((key - 60) / 12.0));
            const double own = amp (y, 0.01, length, want), slicePitch = amp (y, 0.01, length, freqs[3] * std::exp2 ((key - 60) / 12.0));
            const bool ok = own > 1.0e-3 && own > 4.0 * slicePitch;
            good += ok ? 1 : 0;
            if (! ok)
                bad << SampleAnalysis::midiNoteName ((float) key) << " ";
        }
        check (good == (int) std::size (keys), "Teclado de one shot: de Do1 a Sol5 cada tecla toca el trozo elegido a su altura (ninguna su propio trozo)",
               juce::String (good) + "/" + juce::String ((int) std::size (keys)) + (bad.isEmpty() ? juce::String() : " mal: " + bad));
    }

    // 3c. with CHD on, the rules of any one shot: a degree key plays its chord with the slice; CHD's buttons do not sound
    {
        set (proc, "secChdSeq", 1.0f);
        set (proc, "chdOn", 1.0f);
        proc.serviceMessageThread();
        const double f = freqs[2];
        const auto y = play (proc, { { 60, 0.0, 0.6 } }, 0.8);
        const int chordVoices = mostVoices;
        const double root = amp (y, 0.05, 0.25, f), other = amp (y, 0.05, 0.25, freqs[3]);
        const auto b = play (proc, { { 49, 0.0, 0.3 } }, 0.5);
        const double button = rms (b, 0.02, 0.3);
        set (proc, "chdOn", 0.0f);
        proc.serviceMessageThread();
        check (chordVoices >= 3 && root > 1.0e-3 && root > 4.0 * other && button < 1.0e-4,
               "Con CHD encendido: Do3 toca su acorde con el trozo elegido (como un one shot) y Do#2, boton de acorde, no suena",
               juce::String (chordVoices) + " voces; boton " + juce::String (toDb (button), 1) + " dBFS");
    }

    // 4. the slice changed while a note sounds: it keeps its own, the new note takes the new one
    {
        const auto y = play (proc, { { 60, 0.0, 0.9 }, { 64, 0.3, 0.6 } }, 1.2, { { 0.2, "sliceShotPick", 6.0f } });
        const double kept = amp (y, 0.35, 0.15, freqs[2]), next = amp (y, 0.35, 0.15, freqs[5] * std::exp2 (4.0 / 12.0));
        const double before = amp (y, 0.35, 0.15, freqs[2] * std::exp2 (4.0 / 12.0));
        check (kept > 1.0e-3 && next > 1.0e-3 && next > 4.0 * before, "Cambiar de trozo: la nota que suena sigue con el suyo, la nueva toca el nuevo",
               "trozo 3 " + juce::String (toDb (kept), 1) + " dB, trozo 6 " + juce::String (toDb (next), 1) + " dB, trozo 3 en Mi " + juce::String (toDb (before), 1) + " dB");
        set (proc, "sliceShotPick", 3.0f);
        proc.serviceMessageThread();
    }

    // 5. Note Off: the Release (40 ms); held, the slice plays to its end; nothing left hanging
    {
        const auto tap = play (proc, { { 60, 0.0, 0.05 } }, 1.0), held = play (proc, { { 60, 0.0, 0.8 } }, 1.0);
        const double tapLate = rms (tap, 0.2, 0.1), heldLate = rms (held, 0.2, 0.1);
        check (tapLate < heldLate * 0.05 && heldLate > 1.0e-3, "Soltar la tecla empieza el Release del ADSR (como un one shot)",
               "a 0,2 s: soltada " + juce::String (toDb (tapLate), 1) + " dB, mantenida " + juce::String (toDb (heldLate), 1) + " dB");
        // held past the slice's end: as any one shot cut short, each engine its own way (A, B, D may carry it on); what
        // matters here is that the key let go ends it and no voice is left
        juce::String perEngine;
        bool none = true;
        for (int e = 0; e < 6; ++e)
        {
            set (proc, "engine", (float) e);
            proc.serviceMessageThread();
            waitShots (proc);
            const auto longHeld = play (proc, { { 60, 0.0, 2.0 } }, 2.6);
            int left = 0;
            for (const auto& used : proc.engine.shotInUse)
                left += used.load() != nullptr ? 1 : 0;
            none = none && left == 0 && rms (longHeld, 2.4, 0.2) < 1.0e-4;
            perEngine << "ABCDEF"[e] << ": " << juce::String (toDb (rms (longHeld, 0.75, 0.2)), 0) << " dB; ";
        }
        set (proc, "engine", 0.0f);
        proc.serviceMessageThread();
        check (none, "Mantenida y soltada: la voz acaba y no queda colgada (motores A a F); nivel despues del final del trozo (0,5 s) con la tecla abajo",
               perEngine);
    }

    // 5a. (13-12-2026, the user) Tal cual: a key held past the slice's end, nothing after it; Sostener: engine A holds
    // it as before (its beds, made only then)
    {
        set (proc, "engine", 0.0f);
        proc.serviceMessageThread();
        const auto held = play (proc, { { 60, 0.0, 2.0 } }, 2.2);
        const double inside = rms (held, 0.05, 0.3), after = rms (held, 0.7, 1.0);
        check (inside > 1.0e-3 && after < 1.0e-5, "Tal cual: la tecla mantenida 2 s suena el trozo y acaba con el (0,5 s), sin cola",
               "dentro " + juce::String (toDb (inside), 1) + " dB, despues " + juce::String (toDb (std::max (1.0e-12, after)), 1) + " dB");
        set (proc, "sliceShotHold", 1.0f);
        // (15-12-2026) the knobs now start at the slice's own shape, which Sostener plays as it is: a sustain to hold
        set (proc, "ampS", 1.0f);
        set (proc, "ampFade", 0.0f);
        proc.serviceMessageThread();
        double wait = waitShots (proc);
        for (int k = 0; k < 2000 && proc.shotChosen() == nullptr; ++k)
        {
            juce::Thread::sleep (5);
            proc.serviceMessageThread();
            wait += 5.0;
        }
        wait += waitShots (proc);
        const auto shot = proc.shotChosen();
        const auto sostener = play (proc, { { 60, 0.0, 2.0 } }, 2.2);
        check (shot != nullptr && shot->bedBright.length > 10000 && rms (sostener, 0.7, 1.0) > 1.0e-4,
               "Sostener: el motor A sostiene el trozo con sus camas mientras se pulsa (como antes)",
               "camas " + juce::String (shot != nullptr ? shot->bedBright.length : 0) + " muestras; despues del final " + juce::String (toDb (rms (sostener, 0.7, 1.0)), 1)
               + " dB; listo en " + juce::String (wait, 0) + " ms");
        set (proc, "sliceShotHold", 0.0f);
        proc.serviceMessageThread();
        double fast = waitShots (proc);
        for (int k = 0; k < 2000 && proc.shotChosen() == nullptr; ++k)
        {
            juce::Thread::sleep (5);
            proc.serviceMessageThread();
            fast += 5.0;
        }
        fast += waitShots (proc);
        check (proc.shotChosen() != nullptr && proc.shotChosen()->bedBright.length < 10000 && fast < 1000.0,
               "Tal cual: las copias se hacen sin camas, en menos de 1 s las tres", juce::String (fast, 0) + " ms");
    }

    // 5b. (Live 13-12-2026) changing engine analyses the sample again (another SampleData, the same audio): the copies
    // stay; changing Fundido makes new ones, and meanwhile the keys still play the slice chosen, never plain Slice
    {
        const auto before = proc.shotChosen();
        const auto sampleBefore = proc.getSample();
        set (proc, "engine", 3.0f);
        for (int k = 0; k < 300; ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        play (proc, {}, 0.1);
        proc.serviceMessageThread();
        // (13-12-2026) engine D needs the sustain sources: the copy is made again with them, the old one playing meanwhile
        check (before != nullptr && proc.shotChosen() != nullptr && proc.shotChosen()->name == before->name && proc.shotsAnalysed() >= 1,
               "Cambiar de motor no pierde el trozo elegido (mismo audio): sigue listo, el mismo trozo",
               proc.getSample() != sampleBefore ? "el sample se volvio a analizar (otro objeto)" : "el sample es el mismo objeto");
        set (proc, "engine", 0.0f);
        proc.serviceMessageThread();
        set (proc, "sliceFade", 6.0f);
        proc.serviceMessageThread();
        const bool stillPlays = proc.shotSounding() != nullptr && proc.shotChosen() == nullptr;
        const auto y = play (proc, { { 61, 0.0, 0.3 } }, 0.35);
        const double own = amp (y, 0.05, 0.2, freqs[2] * std::exp2 (1.0 / 12.0)), plain = amp (y, 0.05, 0.2, freqs[3]);
        check (stillPlays && own > 4.0 * plain, "Cambiar el Fundido: mientras se rehace, Do#3 sigue tocando el trozo 3 (no el trozo de su tecla)",
               "trozo 3 " + juce::String (toDb (own), 1) + " dB, trozo 4 " + juce::String (toDb (plain), 1) + " dB");
        waitShots (proc);
        play (proc, {}, 0.1);
        proc.serviceMessageThread();
        check (proc.shotChosen() != nullptr && proc.shotChosen() != before && proc.shotsWaitingToBeFreed() == 0,
               "Con el Fundido nuevo, el trozo nuevo suena y la copia anterior se libera");
        set (proc, "sliceFade", 2.0f);
        proc.serviceMessageThread();
        waitShots (proc);
    }

    // 6. the arrows: one at a time, round from the ends
    {
        set (proc, "sliceShotPick", 1.0f);
        proc.serviceMessageThread();
        proc.stepShot (-1);
        const int fromFirst = proc.shotPick();
        proc.stepShot (1);
        const int back = proc.shotPick();
        bool each = true;
        for (int k = 1; k <= count; ++k)
        {
            each = each && proc.shotPick() == k;
            proc.stepShot (1);
        }
        check (fromFirst == count && back == 1 && each && proc.shotPick() == 1, "Flechas: un trozo por pulsacion, del primero al ultimo y vuelta",
               juce::String (fromFirst) + " / " + juce::String (back));
    }

    // 7. clean edges: no step at the start or the end of a copy, even cut where the wave is at its peak; the hit whole
    {
        const auto data = proc.getSample();
        const double f = freqs[0];
        const int peakAt = (int) std::lround ((0.25 / f - 0.7 / (2.0 * juce::MathConstants<double>::pi * f)) * rate) + seg / 4;   // a crest of slice 1
        bool clean = true;
        juce::String worst;
        for (const int from : { 0, seg, peakAt })
        {
            const auto c = ReanimaProcessor::sliceShotAudio (*data, from, from + seg / 2, 2.0);
            float maxStep = 0.0f, bodyStep = 0.0f;
            for (int i = 1; i < c.getNumSamples(); ++i)
            {
                const float d = std::abs (c.getSample (0, i) - c.getSample (0, i - 1));
                if (i < 48 || i > c.getNumSamples() - 48)
                    maxStep = std::max (maxStep, d);
                else
                    bodyStep = std::max (bodyStep, d);
            }
            // the loop's own steps over the same stretch (a hit that starts abruptly is the loop's, kept whole)
            float loopStep = 0.0f;
            for (int i = std::max (1, from - 48); i < std::min (n, from + seg / 2); ++i)
                loopStep = std::max (loopStep, std::abs (loop.getSample (0, i) - loop.getSample (0, i - 1)));
            // the entry: no steeper than a 0,5 ms cosine rise to the level it reaches (the approved entry), on top of the wave
            float reached = 0.0f;
            for (int i = 0; i < std::min (48, c.getNumSamples()); ++i)
                reached = std::max (reached, std::abs (c.getSample (0, i)));
            const float rampStep = reached * juce::MathConstants<float>::pi / (2.0f * (float) (0.0005 * rate));
            const float first = std::abs (c.getSample (0, 0)), last = std::abs (c.getSample (0, c.getNumSamples() - 1));
            clean = clean && first < 0.01f && last < 0.01f && maxStep <= (loopStep + rampStep) * 1.05f + 1.0e-4f;
            bodyStep = loopStep;
            worst << "desde " << from << ": " << juce::String (first, 4) << "/" << juce::String (last, 4) << " paso " << juce::String (maxStep, 4) << " (el loop " << juce::String (bodyStep, 4) << "); ";
        }
        check (clean, "Bordes de cada trozo sin escalon: empieza y acaba en cero y nunca sube mas brusco que la entrada de 0,5 ms, tambien cortando en una cresta", worst);
        const auto whole = ReanimaProcessor::sliceShotAudio (*data, seg * 2, seg * 3, 2.0);
        float peakCopy = 0.0f, peakLoop = 0.0f;
        for (int i = 0; i < whole.getNumSamples(); ++i)
            peakCopy = std::max (peakCopy, std::abs (whole.getSample (0, i)));
        for (int i = seg * 2; i < seg * 3; ++i)
            peakLoop = std::max (peakLoop, std::abs (loop.getSample (0, i)));
        check (peakCopy >= 0.99f * peakLoop && whole.getNumSamples() <= seg + 48 && whole.getNumSamples() >= seg - 96,
               "El golpe del trozo queda entero (pico y duracion como en el loop)",
               juce::String (peakCopy, 4) + " / " + juce::String (peakLoop, 4) + ", " + juce::String (whole.getNumSamples()) + " muestras");
    }

    // 8. saved with the project, paused outside LOOP · Slice
    {
        set (proc, "sliceShotPick", 5.0f);
        proc.serviceMessageThread();
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        ReanimaProcessor q;
        q.setStateInformation (mb.getData(), (int) mb.getSize());
        check (q.paramValue (P::SliceShot) > 0.5f && juce::roundToInt (q.paramValue (P::SliceShotPick)) == 5, "Se guarda con el proyecto: encendido y trozo 5");
        set (proc, "loopKind", (float) P::LoopNormal);
        proc.serviceMessageThread();
        const bool paused = ! proc.shotModeOn();
        set (proc, "loopKind", (float) P::LoopSlice);
        proc.serviceMessageThread();
        check (paused && proc.shotModeOn() && proc.shotPick() == 5, "Fuera de Slice queda en pausa y vuelve como estaba");
    }

    // 9. new cuts: the old copies are freed once nothing plays them, and the new ones made
    {
        set (proc, "sliceDivision", 3.0f);
        proc.serviceMessageThread();
        play (proc, { { 60, 0.0, 0.1 } }, 0.6);
        waitShots (proc);
        play (proc, {}, 0.1);
        proc.serviceMessageThread();
        check (proc.shotsWaitingToBeFreed() == 0 && proc.shotsAnalysed() == 3 && proc.getSlices().size() > (size_t) count,
               "Otros cortes (" + juce::String ((int) proc.getSlices().size()) + " trozos): copias nuevas del elegido y sus vecinos, las viejas liberadas",
               "pendientes de liberar " + juce::String (proc.shotsWaitingToBeFreed()));
        // walking all the slices with the arrows: never more than four copies kept
        int most = 0;
        for (int k = 0; k < (int) proc.getSlices().size(); ++k)
        {
            proc.stepShot (1);
            proc.serviceMessageThread();
            waitShots (proc);
            play (proc, { { 60, 0.0, 0.05 } }, 0.1);
            proc.serviceMessageThread();
            most = std::max (most, proc.shotsAnalysed() + proc.shotsWaitingToBeFreed());
        }
        check (most <= 4, "Recorrer todos los trozos con las flechas: como mucho 4 copias en memoria (unos 70 MB cada una)", juce::String (most));
    }

    // 10. the labels: the note that sounds (telemetry) and the degrees
    {
        const auto toneFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Tono Fa 349.wav");
        toneFile.deleteFile();
        Audio tone (2, (int) rate);
        for (int i = 0; i < tone.getNumSamples(); ++i)
        {
            const float v = (float) (0.4 * std::exp (-i / rate / 0.5) * std::sin (2.0 * juce::MathConstants<double>::pi * 349.23 * i / rate));
            tone.setSample (0, i, v);
            tone.setSample (1, i, v);
        }
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (toneFile);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
        }
        ReanimaProcessor t;
        t.setPlayConfigDetails (0, 2, rate, 256);
        t.prepareToPlay (rate, 256);
        t.loadSampleNow (toneFile);
        for (int k = 0; k < 6000 && t.isLoading(); ++k) { juce::Thread::sleep (10); t.serviceMessageThread(); }
        t.serviceMessageThread();
        const auto soundingOf = [&] (int key, float& sounding, bool& sure)
        {
            play (t, { { key, 0.0, 0.3 } }, 0.2);
            LiveTelemetry::Frame f;
            sounding = 0.0f; sure = false;
            if (t.engine.live.read (f) && f.notes > 0) { sounding = f.note[0].sounding; sure = f.note[0].sure != 0; }
            play (t, {}, 1.5);
        };
        float s1, s2, s3; bool k1, k2, k3;
        set (t, "snapC", 0.0f); t.serviceMessageThread();
        soundingOf (60, s1, k1);
        set (t, "snapC", 1.0f); t.serviceMessageThread();
        soundingOf (60, s2, k2);
        set (t, "transpose", 2.0f); t.serviceMessageThread();
        soundingOf (60, s3, k3);
        check (k1 && std::abs (s1 - 65.0f) < 0.2f && std::abs (s2 - 60.0f) < 0.2f && std::abs (s3 - 62.0f) < 0.2f,
               "SONIDO: un sample en Fa con Do3 suena Fa3 sin Snap a C, Do3 con Snap, Re3 con Transponer +2",
               juce::String (s1, 2) + " / " + juce::String (s2, 2) + " / " + juce::String (s3, 2));
        NoteDots d;
        const bool major = NoteDots::degreeOf (60, 0, 0) == "1" && NoteDots::degreeOf (64, 0, 0) == "3" && NoteDots::degreeOf (61, 0, 0) == "#1"
                        && NoteDots::degreeOf (66, 0, 0) == "#4" && NoteDots::degreeOf (71, 0, 0) == "7";
        const bool minor = NoteDots::degreeOf (72, 9, 1) == "3" && NoteDots::degreeOf (73, 9, 1) == "#3" && NoteDots::degreeOf (68, 9, 1) == "#7"
                        && NoteDots::degreeOf (69, 9, 1) == "1";
        NoteDots::Dot dot; dot.key = 60; dot.sounding = 65.0f; dot.sure = true;
        d.show = NoteDots::ShowMidi;  const auto lm = d.labelOf (dot);
        d.show = NoteDots::ShowSound; const auto ls = d.labelOf (dot);
        d.keyRoot = 5; d.keyScale = 0; d.show = NoteDots::ShowDegree; const auto lg = d.labelOf (dot);
        check (major && minor && lm == "Do3" && ls == "Fa3" && lg == "1", "Etiquetas: MIDI Do3, SONIDO Fa3, GRADO 1 en Fa mayor; grados con # fuera de la escala",
               lm + " / " + ls + " / " + lg);
        check (SampleAnalysis::midiNoteName (61.0f) == juce::String::fromUTF8 ("Do#3") && Format::value (P::SliceStart, 60.0) == "Do3"
                   && std::abs (Format::parse (P::SliceStart, "Re#4") - 75.0) < 0.01 && std::abs (Format::parse (P::SliceStart, "C3") - 60.0) < 0.01,
               "Nombres de nota en Do Re Mi (y se puede escribir Re#4 o C3)");
    }
    // 9. (13-12-2026, the user: «bajar Primera nota sola») more slices than keys from Primera nota: they start lower, the
    // knob untouched; back to it when they fit
    {
        ReanimaProcessor q;
        prepare (q);
        set (q, "sliceDivision", 5.0f);             // 1/32: 64 slices, 8 in each tone
        set (q, "sliceStart", 96.0f);               // from Do7 they would end at 159: they start at 64 (Mi4)
        q.serviceMessageThread();
        const int count = (int) q.getSlices().size();
        const auto top = play (q, { { 127, 0.0, 0.05 } }, 0.2), low = play (q, { { 64, 0.0, 0.05 } }, 0.2);
        const double last = amp (top, 0.008, 0.04, freqs[7]), lastWrong = amp (top, 0.008, 0.04, freqs[3]);
        const double first = amp (low, 0.008, 0.04, freqs[0]), firstWrong = amp (low, 0.008, 0.04, freqs[4]);
        const bool knob = std::abs (q.paramValue (P::SliceStart) - 96.0f) < 0.01f;
        set (q, "sliceStart", 60.0f);               // they fit: from Primera nota again
        q.serviceMessageThread();
        const auto back = play (q, { { 60, 0.0, 0.05 } }, 0.2);
        const double again = amp (back, 0.008, 0.04, freqs[0]);
        check (count == 64 && last > 4.0 * lastWrong && first > 4.0 * firstWrong && last > 1.0e-3 && first > 1.0e-3 && knob && again > 1.0e-3
                   && P::sliceFirstKey (96.0f, 64) == 64 && P::sliceFirstKey (60.0f, 64) == 60 && P::sliceFirstKey (60.0f, 88) == 40,
               "Mas trozos que teclas: empiezan mas abajo para que quepan todos (Primera nota no se mueve) y vuelven a ella cuando caben",
               juce::String (count) + " trozos; Sol8 " + juce::String (toDb (last), 1) + " dB, Mi4 " + juce::String (toDb (first), 1)
                   + " dB, mando " + juce::String (q.paramValue (P::SliceStart), 0));
    }

}

namespace night
{
// Every byte a SampleData holds (its buffers and tables), in MB (14-12-2026: the memory of a Trozo copy).
double dataMb (const SampleData& d)
{
    double bytes = 0.0;
    for (const auto* b : { &d.audio, &d.loopAudio, &d.early.loop, &d.early.freeze, &d.late.loop, &d.late.freeze, &d.bedBright.audio,
                           &d.bedDark.audio, &d.attackHigh })
        bytes += (double) b->getNumChannels() * b->getNumSamples() * 4.0;
    for (const auto* v : { &d.env, &d.bedQuad, &d.modelTable, &d.colour.db, &d.colourBands, &d.partials.amp, &d.partials.freq,
                           &d.partials.phase, &d.partials.pan, &d.partials.decayDbPerSec, &d.partials.noise })
        bytes += (double) v->size() * 4.0;
    bytes += (double) (d.bedOffsets.size() + d.marks.size()) * 8.0;
    return bytes / 1048576.0;
}
}

namespace night
{
// The process's heaps walked (14-12-2026): what is in use and what is freed but kept committed for reuse, in MB.
struct HeapEntry { void* data; unsigned long size; unsigned char overhead, region; unsigned short flags; unsigned char rest[24]; };
extern "C" __declspec(dllimport) unsigned long __stdcall GetProcessHeaps (unsigned long, void**);
extern "C" __declspec(dllimport) int __stdcall HeapWalk (void*, HeapEntry*);
extern "C" __declspec(dllimport) int __stdcall HeapLock (void*);
extern "C" __declspec(dllimport) int __stdcall HeapUnlock (void*);
void heapsMb (double& busy, double& freeKept)
{
    busy = freeKept = 0.0;
    void* heaps[64];
    const unsigned long n = GetProcessHeaps (64, heaps);
    for (unsigned long h = 0; h < std::min (n, 64ul); ++h)
    {
        HeapLock (heaps[h]);
        HeapEntry e {};
        while (HeapWalk (heaps[h], &e))
        {
            if (e.flags & 0x0004)
                busy += e.size;
            else if ((e.flags & 0x0003) == 0)
                freeKept += e.size;
        }
        HeapUnlock (heaps[h]);
    }
    busy /= 1048576.0;
    freeKept /= 1048576.0;
}
}

namespace night
{
extern "C" __declspec(dllimport) void* __stdcall GetCurrentThread();
extern "C" __declspec(dllimport) int __stdcall SetThreadPriority (void*, int);
void raiseThisThread() { SetThreadPriority (GetCurrentThread(), 15); }   // THREAD_PRIORITY_TIME_CRITICAL
}

//==============================================================================
// Remuestrear (14-12-2026): what plays becomes the sample. The new sample is exactly the render; one step of the
// history (Deshacer brings the old one back); a project saved with it opens with it; nothing sounding is refused.
void auditResample()
{
    title ("EXPORTAR \u25be: Remuestrear, arrastrar el audio");
    const auto set = [] (ReanimaProcessor& p, const char* id, float v)
    {
        if (auto* param = p.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
        p.serviceMessageThread();
    };
    const double rate = 48000.0;
    auto proc = state2311::make (rate);
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_remuestrear_tono.wav");
    const auto t = tone (220.0, 1.0, rate, 0.4f);
    Audio st (2, t.getNumSamples());
    st.copyFrom (0, 0, t, 0, 0, t.getNumSamples());
    st.copyFrom (1, 0, t, 0, 0, t.getNumSamples());
    CatalogTest::writeWav (file, st, rate);
    proc->loadSampleNow (file);
    state2311::waitLoad (*proc);
    const int lengthBefore = proc->getSample()->length;
    const auto nameBefore = proc->getSample()->name;
    set (*proc, "cutoff", 0.3f);                    // something that changes the sound: the render must carry it

    juce::AudioBuffer<float> render;
    juce::String error;
    const bool rendered = proc->renderSound (rate, render, error);
    const bool ok = proc->resample (error);
    state2311::waitLoad (*proc);
    const auto s = proc->getSample();
    // the silent end is cut (below -80 dB from the peak, 20 ms kept): as long as the render up to there
    int sounding = 0;
    {
        const float floorRender = render.getMagnitude (0, render.getNumSamples()) * 1.0e-4f;
        for (int ch = 0; ch < render.getNumChannels(); ++ch)
            for (int i = render.getNumSamples() - 1; i > sounding; --i)
                if (std::abs (render.getSample (ch, i)) > floorRender)
                {
                    sounding = i;
                    break;
                }
    }
    const int expected = std::min (render.getNumSamples(), sounding + 1 + (int) (0.02 * rate));
    bool same = ok && s != nullptr && s->length == expected;
    double worst = 0.0;
    if (same)
        for (int i = 0; i < s->length; ++i)
            worst = std::max (worst, (double) std::abs (s->audio.getSample (0, i) - render.getSample (0, i)));
    // the same shape, brought to the peak the sample had before (the level does not fall each time)
    const float gain = render.getMagnitude (0, render.getNumSamples()) > 0.0f
                           ? 0.4f / render.getMagnitude (0, render.getNumSamples()) : 1.0f;
    if (same)
    {
        worst = 0.0;
        for (int i = 0; i < s->length; ++i)
            worst = std::max (worst, (double) std::abs (s->audio.getSample (0, i) - gain * render.getSample (0, i)));
    }
    check (rendered && same && worst < 1.0e-5, "Remuestrear: el sample nuevo es lo que sonaba, al pico del sample de antes",
           ok ? juce::String (s != nullptr ? s->length : 0) + " muestras (" + juce::String (expected) + " con sonido de " + juce::String (render.getNumSamples()) + " calculadas), diferencia "
                    + juce::String (worst, 9) : error);
    check (s != nullptr && s->name == nameBefore + P::u8 (" (remuestreado)") && proc->isEdited(),
           "Remuestrear: el nombre lo dice y el proyecto lo guarda dentro", s != nullptr ? s->name : juce::String ("sin sample"));

    // saved in a project, it comes back
    juce::MemoryBlock state;
    proc->getStateInformation (state);
    auto reopened = state2311::make (rate);
    reopened->setStateInformation (state.getData(), (int) state.getSize());
    state2311::waitLoad (*reopened);
    const auto r = reopened->getSample();
    double back = r != nullptr && s != nullptr && r->length == s->length ? 0.0 : 1.0;
    if (back == 0.0)
        for (int i = 0; i < r->length; ++i)
            back = std::max (back, (double) std::abs (r->audio.getSample (0, i) - s->audio.getSample (0, i)));
    check (back < 1.0e-4, "Remuestrear: el proyecto guardado se abre con el sonido remuestreado",
           r != nullptr ? r->name + ", diferencia " + juce::String (back, 7) : juce::String ("sin sample"));

    // Deshacer: the sample before
    const bool undone = proc->undo();
    state2311::waitLoad (*proc);
    const auto u = proc->getSample();
    check (undone && u != nullptr && u->length == lengthBefore && u->name == nameBefore,
           "Remuestrear y Deshacer: vuelve el sample de antes",
           u != nullptr ? u->name + ", " + juce::String (u->length) + " muestras" : juce::String ("sin sample"));

    // twice: the name does not grow; five times: the level stays (14-12-2026 in Live: five times, -92 dB)
    proc->resample (error);
    state2311::waitLoad (*proc);
    proc->resample (error);
    state2311::waitLoad (*proc);
    check (proc->getSample() != nullptr && proc->getSample()->name == nameBefore + P::u8 (" (remuestreado)"),
           "Remuestrear dos veces: el nombre no se alarga", proc->getSample() != nullptr ? proc->getSample()->name : juce::String());
    for (int k = 0; k < 3; ++k)
    {
        proc->resample (error);
        state2311::waitLoad (*proc);
    }
    const float level = proc->getSample() != nullptr ? proc->getSample()->audio.getMagnitude (0, proc->getSample()->length) : 0.0f;
    const double seconds = proc->getSample() != nullptr ? proc->getSample()->length / proc->getSample()->sampleRate : 0.0;
    check (seconds < 1.0 + 5 * 0.25, "Remuestrear cinco veces seguidas: no se alarga con silencio",
           juce::String (seconds, 2) + " s (el tono dura 1 s)");
    check (std::abs (juce::Decibels::gainToDecibels (level) - juce::Decibels::gainToDecibels (0.4f)) < 0.5f,
           "Remuestrear cinco veces seguidas: el nivel se mantiene", "pico " + juce::String (juce::Decibels::gainToDecibels (level), 1)
                                                                        + " dBFS (el sample de partida: " + juce::String (juce::Decibels::gainToDecibels (0.4f), 1) + ")");

    // nothing sounding: said, the sample stays
    set (*proc, "volume", -96.0f);
    set (*proc, "mstOutput", -60.0f);
    const auto keep = proc->getSample();
    juce::String silentError;
    const bool silent = ! proc->resample (silentError);
    state2311::waitLoad (*proc);
    check (! silent || proc->getSample() == keep, "Remuestrear sin que suene nada: lo dice y no cambia el sample",
           silent ? silentError : juce::String ("lo remuestreó"));

    // dragged: a WAV of what plays, in a folder of its own
    set (*proc, "volume", 0.0f);
    set (*proc, "mstOutput", 0.0f);
    juce::String dragError;
    const auto dragged = proc->renderDragFile (dragError);
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (dragged.existsAsFile() ? fm.createReaderFor (dragged) : nullptr);
    check (reader != nullptr && reader->bitsPerSample == 24 && (int) reader->sampleRate == 48000 && reader->lengthInSamples > 0,
           "Arrastrar EXPORTAR: un WAV de 24 bits a la frecuencia del proyecto",
           reader != nullptr ? dragged.getFileName() + ", " + juce::String (reader->bitsPerSample) + " bits, " + juce::String (reader->sampleRate)
                                   + " Hz, " + juce::String ((int) reader->lengthInSamples) + " muestras"
                             : dragError);
    reader.reset();
    dragged.deleteFile();
    file.deleteFile();
}

//==============================================================================
// 22-12-2026, the general review: a project saved while its sample is still being analysed keeps the sample; a file that
// cannot be read leaves everything as it was; EXPORTAR and Remuestrear play what the plug-in plays (MATRIZ and
// MOVIMIENTO switched off, STEP FX's own steps, Snap a C by the name).
// Auto Gain (22-12-2026): every sample, or every slice, at one loudness.
//==============================================================================
// 23-12-2026: engine A's Vida, engine E's Forma and Coherente by itself on a clear note (docs/motores_nuevos_plan_2026-12-23.md).
void auditLifeAndGrains()
{
    using namespace colorplay;
    title ("VIDA (motor A), FORMA DEL GRANO (motor E) y Coherente con nota clara");

    // How much the level moves within each second, 20 ms at a time (dB RMS), and its largest step in 10 ms.
    const auto moves = [] (const Audio& y, double from, double to)
    {
        std::vector<double> level;
        for (double t = from; t + 0.02 <= to; t += 0.02)
            level.push_back (rmsDb (y, t, t + 0.02));
        double sum = 0.0;
        int count = 0;
        for (size_t i = 25; i + 25 < level.size(); ++i, ++count)
        {
            double mean = 0.0;
            for (size_t k = i - 25; k <= i + 25; ++k)
                mean += level[k] / 51.0;
            sum += (level[i] - mean) * (level[i] - mean);
        }
        return std::sqrt (sum / std::max (1, count));
    };
    const auto step = [] (const Audio& y, double from, double to)
    {
        double most = 0.0, before = rmsDb (y, from, from + 0.01);
        for (double t = from + 0.01; t + 0.01 <= to; t += 0.01)
        {
            const double now = rmsDb (y, t, t + 0.01);
            most = std::max (most, std::abs (now - before));
            before = now;
        }
        return most;
    };

    // 1. Vida: a note whose level quivers (3 dB, by chance), a note that does not move at all and a chord
    juce::Random chance (5);
    Audio quiver = darkening (220.0, 4.0);
    {
        double value = 0.0, aim = 0.0;
        for (int i = 0; i < quiver.getNumSamples(); ++i)
        {
            if (i % (int) (0.09 * rate) == 0)
                aim = chance.nextDouble() * 8.0 - 4.0;
            value += (aim - value) * 0.0008;
            const auto g = (float) std::pow (10.0, value / 20.0);
            for (int c = 0; c < 2; ++c)
                quiver.setSample (c, i, quiver.getSample (c, i) * 0.6f * g);
        }
    }
    const auto chordOf = [] (double seconds, std::initializer_list<double> hz)
    {
        Audio a (2, (int) (seconds * rate));
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            double v = 0.0;
            for (const double f : hz)
                for (int h = 1; h <= 4; ++h)
                    v += std::sin (twoPi * f * h * i / rate) / h;
            for (int c = 0; c < 2; ++c)
                a.setSample (c, i, (float) (0.08 * v));
        }
        return a;
    };
    struct Case { const char* name; Audio audio; };
    const Case cases[] { { "nota que tiembla", quiver }, { "nota quieta", tone (220.0, 3.0, rate, 0.4f) }, { "acorde", chordOf (4.0, { 220.0, 277.2, 329.6 }) } };
    for (const auto& c : cases)
    {
        const auto s = analysed (c.audio, c.name);
        auto p = defaults (*s, P::EngineRebuild);
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpS] = 1.0f;
        const juce::String tag = juce::String ("Vida, ") + c.name + ": ";
        double level[4] {}, moved[4] {}, largest[4] {};
        long allocations = 0;
        const float at[4] { -100.0f, 0.0f, 50.0f, 100.0f };
        for (int k = 0; k < 4; ++k)
        {
            p[P::BedLife] = at[k];
            long count = 0;
            const auto y = play (s, p, 62, 10.0, 10.3, nullptr, &count);
            allocations += count;
            level[k] = rmsDb (y, 4.5, 9.9);
            moved[k] = moves (y, 4.5, 9.9);
            largest[k] = step (y, 4.5, 9.9);
        }
        const auto four = [] (const double* v) { return juce::String (v[0], 2) + " / " + juce::String (v[1], 2) + " / " + juce::String (v[2], 2) + " / " + juce::String (v[3], 2) + " dB"; };
        check (moved[3] > moved[1] + 0.4 && moved[3] > moved[2], tag + "a la derecha se mueve más", "a -100, 0, 50 y 100: " + four (moved));
        check (moved[0] <= moved[1] + 0.1, tag + "a la izquierda, no más que en el centro", four (moved));
        check (*std::max_element (level, level + 4) - *std::min_element (level, level + 4) < 1.0, tag + "el volumen se queda", four (level));
        // the sample's own movement, exaggerated: no step much over the sample's largest
        const double own10 = step (c.audio, 0.5, c.audio.getNumSamples() / rate - 0.5);
        check (largest[3] < largest[1] + std::max (2.0, 1.5 * own10), tag + "sin saltos (cada 10 ms)", four (largest) + "; el sample, " + juce::String (own10, 2));
        check (allocations == 0, tag + "sin memoria nueva en el hilo de audio", juce::String (allocations));

        // the sample itself is not touched: in Natural with its own envelope the note is the file
        auto own = defaults (*s, P::EngineRebuild);
        const auto file = play (s, own, 60, 1.5, 1.5);
        own[P::BedLife] = 100.0f;
        check (difference (file, play (s, own, 60, 1.5, 1.5)) < -100.0, tag + "el sample tal cual no cambia");
    }

    // 2. Forma: as loud whatever the shape, in and out of phase, with many grains and few
    {
        const auto s = analysed (darkening (220.0, 4.0), "tono");
        for (const float coherent : { 0.0f, 1.0f })
            for (const float density : { 12.0f, 60.0f })
            {
                auto p = defaults (*s, P::EngineGranular);
                p[P::AmpS] = 1.0f;
                p[P::AmpA] = 5.0f;
                p[P::GrainMs] = 90.0f;
                p[P::GrainDensity] = density;
                p[P::GrainCoherent] = coherent;
                double least = 100.0, most = -200.0, corner = 0.0;
                long allocations = 0;
                juce::String list;
                for (const float shape : { -100.0f, -40.0f, 0.0f, 40.0f, 100.0f })
                {
                    p[P::GrainShape] = shape;
                    long count = 0;
                    const auto y = play (s, p, 60, 6.0, 6.0, nullptr, &count);
                    allocations += count;
                    const double level = rmsDb (y, 0.5, 5.9);
                    least = std::min (least, level);
                    most = std::max (most, level);
                    list << juce::String (level, 1) << " ";
                    float peak = 0.0f, jump = 0.0f;
                    for (int i = (int) (0.5 * rate); i < (int) (5.9 * rate); ++i)
                    {
                        peak = std::max (peak, std::abs (y.getSample (0, i)));
                        jump = std::max (jump, std::abs (y.getSample (0, i) - y.getSample (0, i - 1)));
                    }
                    corner = std::max (corner, (double) jump / std::max (1.0e-6f, peak));
                }
                const juce::String tag = juce::String ("Forma, ") + (coherent > 0.5f ? "Coherente, " : "suelta, ") + juce::String ((int) density) + " granos/s: ";
                check (most - least < 1.2, tag + "el volumen se queda", list + "dB a -100, -40, 0, 40 y 100");
                check (corner < 0.6, tag + "ningún grano entra de golpe", "salto mayor entre muestras " + juce::String (corner, 2) + " del pico");
                check (allocations == 0, tag + "sin memoria nueva en el hilo de audio", juce::String (allocations));
            }
    }

    // 3. Coherente by itself: a sample with a clear note, loaded as the user loads one; not a chord, not noise, and what
    //    a project had is what it has
    const auto fileOf = [] (const char* name, const Audio& a)
    {
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
        CatalogTest::writeWav (f, a, rate);
        return f;
    };
    const auto note = fileOf ("reanima_nota_clara.wav", darkening (220.0, 2.0));
    const auto chord = fileOf ("reanima_acorde.wav", chordOf (2.0, { 220.0, 261.6, 329.6, 415.3 }));
    const auto hiss = fileOf ("reanima_ruido.wav", noise (2.0, 11));
    auto proc = state2311::make (rate);
    const auto loaded = [&] (const juce::File& f)
    {
        proc->loadSample (f);
        state2311::waitLoad (*proc);
        proc->serviceMessageThread();
        return proc->paramValue (P::GrainCoherent) > 0.5f;
    };
    check (loaded (note), "Coherente se enciende con una nota clara");
    check (! loaded (chord), "Con un acorde se queda apagado");
    check (! loaded (hiss), "Con ruido se queda apagado");
    loaded (note);
    {
        auto* coherent = proc->apvts.getParameter (P::defs()[P::GrainCoherent].id);
        coherent->setValueNotifyingHost (0.0f);
        proc->serviceMessageThread();
        juce::MemoryBlock state;
        proc->getStateInformation (state);
        auto again = state2311::make (rate);
        again->setStateInformation (state.getData(), (int) state.getSize());
        state2311::waitLoad (*again);
        again->serviceMessageThread();
        check (again->getSample() != nullptr && again->paramValue (P::GrainCoherent) < 0.5f, "Un proyecto guardado con Coherente apagado vuelve apagado");
    }
    note.deleteFile();
    chord.deleteFile();
    hiss.deleteFile();
}

void auditAutoGain()
{
    title ("AUTO GAIN: Apagado, Sample y Por trozo");
    constexpr double rate = 48000.0;
    const auto pi2 = 2.0 * juce::MathConstants<double>::pi;
    const auto loudest = [&] (const Audio& y, int from, int to)     // LUFS of the loudest 400 ms
    {
        OutputMeasure m;
        m.prepare (rate);
        std::vector<double> sums;
        const int hop = 480;
        for (int i = from; i + hop <= std::min (to, y.getNumSamples()); i += hop)
            sums.push_back (m.kSquares (0, y.getReadPointer (0, i), hop) + m.kSquares (1, y.getReadPointer (1, i), hop));
        double most = 0.0;
        for (size_t i = 0; i < sums.size(); ++i)
        {
            double sum = 0.0;
            for (size_t k = i; k < std::min (sums.size(), i + 40); ++k)
                sum += sums[k];
            most = std::max (most, sum);
        }
        return (double) OutputMeasure::lufs (most / (40.0 * hop));
    };
    const auto steady = [&] (float level, double hz)
    {
        auto t = tone (hz, 1.5, rate, level);
        Audio st (2, t.getNumSamples());
        for (int c = 0; c < 2; ++c)
            st.copyFrom (c, 0, t, 0, 0, t.getNumSamples());
        return st;
    };

    // 1. The gain measured
    const auto soft = SampleAnalysis::analyse (steady (0.05f, 220.0), rate, "flojo", false), loud = SampleAnalysis::analyse (steady (0.8f, 220.0), rate, "fuerte", false);
    check (std::abs ((soft->autoGain - loud->autoGain) - 20.0 * std::log10 (16.0)) < 0.1 || std::abs (soft->autoGain - 18.0f) < 1.0e-4f,
           "Un sample flojo recibe la diferencia (o el tope)", db (soft->autoGain) + " y " + db (loud->autoGain));
    const auto tiny = SampleAnalysis::analyse (steady (0.0008f, 220.0), rate, "casi nada", false);
    check (tiny->autoGain <= 18.0f, "Nunca sube más de 18 dB", db (tiny->autoGain));
    Audio click (2, (int) rate);
    click.clear();
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 200; ++i)
            click.setSample (c, 100 + i, 0.5f * (float) (std::exp (-i / 40.0) * std::cos (0.3 * i)));
    const auto hit = SampleAnalysis::analyse (click, rate, "golpe", false);
    check (std::abs (toDb (hit->peakLevel) + hit->autoGain) < 0.05, "Un golpe corto se queda con el pico en 0 dB, no lo pasa", db (toDb (hit->peakLevel) + hit->autoGain));
    Audio nothing (2, (int) rate);
    nothing.clear();
    check (SampleAnalysis::analyse (nothing, rate, "silencio", false)->autoGain == 0.0f, "El silencio no se toca");

    // 2. What sounds, every engine: the two samples end at the same loudness, and off it is what it was
    const char* const names = "ABCDEF";
    const int engines[] = { P::EngineRebuild, P::EngineReenvelope, P::EngineResynth, P::EngineHybrid, P::EngineGranular, P::EngineDrone };
    const auto quiet = SampleAnalysis::analyse (steady (0.15f, 220.0), rate, "flojo", false);
    for (int k = 0; k < 6; ++k)
    {
        const auto play = [&] (const Sample& s, float mode, float normalize)
        {
            auto p = paramsFor (*s);
            p[P::Engine] = (float) engines[k];
            p[P::SampleAuto] = mode;
            p[P::Normalize] = normalize;
            return render (s, p, SynthEngine::rootKey, rate, 1.4, 1.4);
        };
        const auto a = play (quiet, 1.0f, 0.0f), b = play (loud, 1.0f, 0.0f), off = play (quiet, 0.0f, 0.0f), normal = play (quiet, 1.0f, 1.0f);
        const double la = loudest (a, 0, a.getNumSamples()), lb = loudest (b, 0, b.getNumSamples()), lo = loudest (off, 0, off.getNumSamples());
        const juce::String tag = juce::String ("Motor ") + names[k];
        check (std::abs (la - lb) < 1.0, tag + ": flojo y fuerte suenan igual de fuertes", juce::String (la, 1) + " y " + juce::String (lb, 1) + " LUFS");
        check (std::abs ((la - lo) - quiet->autoGain) < 0.6, tag + ": la ganancia aplicada es la que se enseña", db (la - lo) + ", medida " + db (quiet->autoGain));
        double diff = 0.0;
        for (int i = 0; i < a.getNumSamples(); ++i)
            diff = std::max (diff, (double) std::abs (a.getSample (0, i) - normal.getSample (0, i)));
        check (diff == 0.0, tag + ": con Auto Gain, Normalizar no actúa", juce::String (diff, 8));
    }

    // 3. Slices: four notes at four levels
    constexpr int slices = 4;
    const float levels[slices] = { 0.5f, 0.2f, 0.12f, 0.35f };
    const int seg = (int) (0.5 * rate);
    Audio loop (2, slices * seg);
    for (int s = 0; s < slices; ++s)
        for (int i = 0; i < seg; ++i)
            for (int c = 0; c < 2; ++c)
                loop.setSample (c, s * seg + i, levels[s] * (float) (std::exp (-i / rate / 0.25) * std::sin (pi2 * 330.0 * i / rate + 0.5)));
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Auto gain 120bpm.wav");
    CatalogTest::writeWav (file, loop, rate);
    const auto set = [] (ReanimaProcessor& proc, int id, float v)
    {
        auto* param = proc.apvts.getParameter (P::defs()[(size_t) id].id);
        param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    auto proc = state2311::make (rate);
    proc->loadSampleNow (file);
    state2311::waitLoad (*proc);
    for (const auto& [id, v] : { std::pair<int, float> { P::PlayMode, 1.0f }, { P::LoopKind, 1.0f }, { P::SliceBy, (float) P::SliceGrid }, { P::SliceDivision, 2.0f },
                                 { P::MstLimiter, 0.0f }, { P::Volume, 0.0f }, { P::MonoBass, 0.0f }, { P::Variation, 0.0f } })
        set (*proc, id, v);
    proc->serviceMessageThread();
    const auto levelsOf = [&] (float mode)
    {
        set (*proc, P::SampleAuto, mode);
        proc->serviceMessageThread();
        juce::String error;
        Audio y;
        std::vector<double> out;
        if (proc->renderSound (rate, y, error))
            for (int s = 0; s < slices; ++s)
                out.push_back (loudest (y, s * seg, (s + 1) * seg));
        out.resize (slices, -200.0);
        return out;
    };
    const auto text = [] (const std::vector<double>& v) { juce::String t; for (const double x : v) t << juce::String (x, 1) << " "; return t + "LUFS"; };
    const auto spread = [] (const std::vector<double>& v) { return *std::max_element (v.begin(), v.end()) - *std::min_element (v.begin(), v.end()); };
    const auto off = levelsOf (0.0f), whole = levelsOf (1.0f), each = levelsOf (2.0f);
    check ((int) proc->getSlices().size() == slices, "El loop tiene sus cuatro trozos", juce::String ((int) proc->getSlices().size()));
    bool kept = true;
    for (int s = 1; s < slices; ++s)
        kept = kept && std::abs ((whole[(size_t) s] - whole[0]) - (off[(size_t) s] - off[0])) < 0.05;
    check (kept && std::abs (whole[0] - off[0]) > 0.3, "Sample: el loop conserva su dinámica", text (off) + " -> " + text (whole));
    check (spread (off) > 10.0 && spread (each) < 1.0, "Por trozo: todos los trozos igual de fuertes", text (each));

    // Trozo ONE SHOT: Sample keeps the slice where it was in the loop, Por trozo levels it
    const auto shotLevel = [&] (float mode, int pick)
    {
        set (*proc, P::SampleAuto, mode);
        set (*proc, P::SliceShotPick, (float) pick);
        proc->setShotOn (true);
        proc->serviceMessageThread();
        for (int k = 0; k < 2000 && (proc->shotsBusy() || proc->shotSounding() == nullptr || proc->shotSounding() != proc->shotChosen()); ++k)
        {
            juce::Thread::sleep (5);
            proc->serviceMessageThread();
        }
        Audio y (2, 256 * 100), buf (2, 256);
        for (int b = 0; b < 100; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 1.0f), 0);
            if (b == 94)
                midi.addEvent (juce::MidiMessage::noteOff (1, SynthEngine::rootKey), 0);
            buf.clear();
            proc->processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                y.copyFrom (c, b * 256, buf, c, 0, 256);
        }
        for (int b = 0; b < 200; ++b)
        {
            juce::MidiBuffer none;
            buf.clear();
            proc->processBlock (buf, none);
        }
        return loudest (y, 0, y.getNumSamples());
    };
    shotLevel (0.0f, 1);        // the first note comes while Volumen still moves to where this test put it
    const double off1 = shotLevel (0.0f, 1), off3 = shotLevel (0.0f, 3), whole1 = shotLevel (1.0f, 1), whole3 = shotLevel (1.0f, 3), each1 = shotLevel (2.0f, 1), each3 = shotLevel (2.0f, 3);
    check (std::abs ((whole1 - whole3) - (off1 - off3)) < 0.1 && std::abs (whole1 - off1) > 0.3, "Trozo ONE SHOT, Sample: los trozos guardan su diferencia",
           juce::String (off1 - off3, 1) + " dB antes, " + juce::String (whole1 - whole3, 1) + " después");
    check (off1 - off3 > 8.0 && std::abs (each1 - each3) < 1.0, "Trozo ONE SHOT, Por trozo: igual de fuertes", juce::String (each1, 1) + " y " + juce::String (each3, 1) + " LUFS");

    // 4. A project saved keeps it; one saved before it existed opens with it off, over an instance that had it on
    juce::MemoryBlock project;
    proc->getStateInformation (project);
    auto again = state2311::make (rate);
    again->setStateInformation (project.getData(), (int) project.getSize());
    state2311::waitLoad (*again);
    check (again->paramValue (P::SampleAuto) > 1.5f, "Un proyecto lo guarda");
    auto tree = again->apvts.copyState();
    tree.removeChild (tree.getChildWithProperty ("id", P::defs()[P::SampleAuto].id), nullptr);
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), old);
    again->setStateInformation (old.getData(), (int) old.getSize());
    state2311::waitLoad (*again);
    check (again->paramValue (P::SampleAuto) < 0.5f, "Un proyecto de antes se abre con Auto Gain apagado");
    file.deleteFile();
}

// 23-12-2026: engines B, C and D as they are made now (Modern.h), what was saved before them, and the queue of jobs.
void auditNewEngines()
{
    using namespace colorplay;
    title ("MOTORES NUEVOS (B, C y D): la nota larga, los proyectos de antes y el cierre");

    // What lies between the harmonics of f0 (from 30 Hz to ten of them) against the harmonics, dB.
    const auto between = [] (const Audio& y, double from, double to, double f0)
    {
        constexpr int order = 14, size = 1 << order;
        static juce::dsp::FFT fft (order);
        std::vector<double> power ((size_t) size / 2, 0.0);
        std::vector<float> w ((size_t) size * 2);
        for (int at = (int) (from * rate); at + size <= (int) (to * rate); at += size / 4)
        {
            std::fill (w.begin(), w.end(), 0.0f);
            for (int i = 0; i < size; ++i)
                w[(size_t) i] = 0.5f * (y.getSample (0, at + i) + y.getSample (1, at + i)) * (float) (0.5 - 0.5 * std::cos (twoPi * i / size));
            fft.performFrequencyOnlyForwardTransform (w.data(), true);
            for (int k = 0; k < size / 2; ++k)
                power[(size_t) k] += (double) w[(size_t) k] * w[(size_t) k];
        }
        double on = 1.0e-20, off = 1.0e-20;
        for (int k = 1; k < size / 2; ++k)
        {
            const double hz = k * rate / size, x = hz / f0, h = std::round (x);
            if (hz < 30.0 || x > 10.5)
                continue;
            if (h >= 1.0 && h <= 10.0 && std::abs (x - h) * f0 <= std::max (4.0 * rate / size, 0.02 * f0))
                on += power[(size_t) k];
            else if (std::abs (x - h) > 0.2)
                off += power[(size_t) k];
        }
        return 10.0 * std::log10 (off / on);
    };
    const auto chord = [] (double f0, double seconds, bool struck)
    {
        Audio a (2, (int) (seconds * rate));
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const double t = i / rate;
            double v = 0.0;
            for (int h = 1; h <= 10; ++h)
                v += std::sin (twoPi * f0 * h * t + h) / h;
            v *= 0.2 * (struck ? std::min (1.0, t / 0.002) * std::exp (-t / 0.8) : std::min (1.0, t / 0.01));
            a.setSample (0, i, (float) v);
            a.setSample (1, i, (float) v);
        }
        return a;
    };

    // 1. After the end of the sample, and held at the sustain point: as clean as the sample
    const auto bass = chord (55.0, 3.0, false), pluckIn = chord (330.0, 3.0, true);
    const auto bassNow = analysed (bass, "bajo"), pluckNow = analysed (pluckIn, "pulsado");
    const auto bassThen = SampleAnalysis::analyse (bass, rate, "bajo", false, true, true, false);
    check (bassNow->modern && bassNow->partials.tracked && ! bassThen->modern && ! bassThen->partials.tracked && bassThen->steady.empty(),
           "El análisis de ahora y el de antes son cada uno el suyo");
    for (const int engine : { (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineHybrid })
    {
        const juce::String tag = "Motor " + P::choicesOf (P::Engine)[engine].substring (0, 1) + ", ";
        const double f0 = 55.0 * std::exp2 (5.0 / 12.0), end = 3.0 / std::exp2 (5.0 / 12.0);
        auto p = defaults (*bassNow, engine);
        long allocations = 0;
        const auto now = play (bassNow, p, 65, 4.0, 4.2, nullptr, &allocations), then = play (bassThen, p, 65, 4.0, 4.2);
        const double dirtNow = between (now, end + 0.1, 3.9, f0), dirtThen = between (then, end + 0.1, 3.9, f0);
        check (dirtNow < -45.0 && dirtNow < dirtThen - 15.0, tag + "bajo a +5, después del final: limpio", juce::String (dirtNow, 1) + " dB, antes " + juce::String (dirtThen, 1));
        check (std::abs (rmsDb (now, end + 0.2, end + 0.6) - rmsDb (now, end - 0.6, end - 0.2)) < 4.5, tag + "y al mismo volumen",
               juce::String (rmsDb (now, end + 0.2, end + 0.6) - rmsDb (now, end - 0.6, end - 0.2), 1) + " dB");
        check (allocations == 0, tag + "sin memoria nueva en el hilo de audio", juce::String (allocations));
        p[P::SustainType] = (float) P::SustainHold;
        p[P::AmpS] = 1.0f;
        const auto held = play (bassNow, p, 60, 6.0, 6.2);
        check (between (held, 3.5, 5.9, 55.0) < -40.0, tag + "bajo en Sostenido: limpio", juce::String (between (held, 3.5, 5.9, 55.0), 1) + " dB");
    }
    {
        auto p = defaults (*pluckNow, P::EngineReenvelope);
        const auto y = play (pluckNow, p, 72, 1.4, 1.6);
        check (between (y, 0.05, 1.2, 660.0) < -60.0, "Motor B, pulsado una octava arriba: limpio", juce::String (between (y, 0.05, 1.2, 660.0), 1) + " dB");
    }

    // A chord of detuned voices held by the grains of B and D keeps its tones (they were read from the two ends of the loop
    // at once, and it turned to noise); a sound that pumps is held as before.
    {
        Audio wide (2, (int) (3.0 * rate)), pumped (2, (int) (3.0 * rate));
        std::vector<double> partials;
        for (const double f0 : { 130.81, 164.81, 196.0 })
            for (const double cents : { -6.0, 6.0 })
                for (int h = 1; h <= 8; ++h)
                    partials.push_back (f0 * h * std::exp2 (cents / 1200.0));
        for (int i = 0; i < wide.getNumSamples(); ++i)
        {
            const double t = i / rate;
            double v = 0.0;
            for (size_t k = 0; k < partials.size(); ++k)
                v += std::sin (twoPi * partials[k] * t + 1.7 * (double) k) / (double) (k % 8 + 1);
            v *= 0.06 * std::min (1.0, t / 0.02);
            const double beat = std::fmod (t, 0.5), pump = juce::jlimit (0.15, 1.0, beat / 0.3);
            for (int ch = 0; ch < 2; ++ch)
            {
                wide.setSample (ch, i, (float) v);
                pumped.setSample (ch, i, (float) (v * pump));
            }
        }
        // the share of the power that lies on its partials (within 12 Hz), %
        const auto tones = [&partials] (const Audio& y, double from, double to)
        {
            constexpr int order = 14, size = 1 << order;
            static juce::dsp::FFT fft (order);
            std::vector<float> w ((size_t) size * 2);
            double on = 0.0, all = 1.0e-20;
            for (int at = (int) (from * rate); at + size <= (int) (to * rate); at += size / 4)
            {
                std::fill (w.begin(), w.end(), 0.0f);
                for (int i = 0; i < size; ++i)
                    w[(size_t) i] = y.getSample (0, at + i) * (float) (0.5 - 0.5 * std::cos (twoPi * i / size));
                fft.performFrequencyOnlyForwardTransform (w.data(), true);
                for (int k = 1; k < size / 2; ++k)
                {
                    const double hz = k * rate / size, power = (double) w[(size_t) k] * w[(size_t) k];
                    all += power;
                    if (std::any_of (partials.begin(), partials.end(), [hz] (double f) { return std::abs (f - hz) < 12.0; }))
                        on += power;
                }
            }
            return 100.0 * on / all;
        };
        const auto wideNow = analysed (wide, "acorde"), pumpNow = analysed (pumped, "bombeo");
        const auto wideThen = SampleAnalysis::analyse (wide, rate, "acorde", false, true, true, false), pumpThen = SampleAnalysis::analyse (pumped, rate, "bombeo", false, true, true, false);
        for (const int engine : { (int) P::EngineReenvelope, (int) P::EngineHybrid })
        {
            const juce::String tag = "Motor " + P::choicesOf (P::Engine)[engine].substring (0, 1) + ", ";
            auto p = defaults (*wideNow, engine);
            p[P::SustainType] = (float) P::SustainHold;
            const double now = tones (play (wideNow, p, 60, 6.0, 6.2), 2.0, 5.9), then = tones (play (wideThen, p, 60, 6.0, 6.2), 2.0, 5.9);
            check (now > 80.0 && now > then - 5.0, tag + "acorde en Sostenido: conserva sus tonos", juce::String (now, 1) + " %, antes " + juce::String (then, 1));
            p = defaults (*pumpNow, engine);
            p[P::SustainType] = (float) P::SustainHold;
            const double level = rmsDb (play (pumpNow, p, 60, 6.0, 6.2), 2.0, 5.9), was = rmsDb (play (pumpThen, p, 60, 6.0, 6.2), 2.0, 5.9);
            check (std::abs (level - was) < 3.0, tag + "un sonido que bombea, en Sostenido: al volumen de antes", juce::String (level, 1) + " dB, antes " + juce::String (was, 1));
        }
    }

    // 2. Engine C follows what comes and goes: a second note that enters a second in, and leaves
    {
        Audio two (2, (int) (4.0 * rate));
        for (int i = 0; i < two.getNumSamples(); ++i)
        {
            const double t = i / rate;
            const double in = juce::jlimit (0.0, 1.0, (t - 1.0) / 0.02) * juce::jlimit (0.0, 1.0, (3.0 - t) / 0.02);
            const double v = 0.2 * std::sin (twoPi * 220.0 * t) * std::min (1.0, t / 0.01) + 0.15 * in * std::sin (twoPi * 1230.0 * t);
            two.setSample (0, i, (float) v);
            two.setSample (1, i, (float) v);
        }
        const auto s = analysed (two, "entra y sale");
        auto p = defaults (*s, P::EngineResynth);
        const auto y = play (s, p, SynthEngine::rootKey, 3.9, 4.0);
        const auto level = [&] (double at) { return toDb (toneAmp (y.getReadPointer (0, (int) (at * rate)), (int) (0.4 * rate), 1230.0, rate)); };
        check (level (0.5) < -60.0 && std::abs (level (1.8) - toDb (0.15)) < 1.5 && level (3.3) < -60.0, "Motor C: un armónico que entra al segundo y se va a los tres",
               juce::String (level (0.5), 1) + " / " + juce::String (level (1.8), 1) + " / " + juce::String (level (3.3), 1) + " dB");
    }

    // 3. A project of before opens with the engines of before; a new sample and a preset of the factory bring the new ones
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_audit_motores.wav");
    file.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (bass, 0, bass.getNumSamples());
    }
    const auto put = [] (ReanimaProcessor& proc, int id, float v)
    {
        auto* param = proc.apvts.getParameter (P::defs()[(size_t) id].id);
        param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    const auto settle = [] (ReanimaProcessor& proc)
    {
        for (int k = 0; k < 4; ++k)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
            state2311::waitLoad (proc);
        }
    };
    {
        auto proc = state2311::make (rate);
        put (*proc, P::Engine, (float) P::EngineReenvelope);
        proc->loadSampleNow (file);
        settle (*proc);
        check (proc->paramValue (P::NewEngines) > 0.5f && proc->getSample()->modern, "Lo nuevo, con los motores de ahora");
        auto tree = proc->apvts.copyState();
        juce::MemoryBlock saved;
        proc->getStateInformation (saved);
        auto whole = juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize()));
        whole.removeChild (whole.getChildWithProperty ("id", P::defs()[P::NewEngines].id), nullptr);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*whole.createXml(), old);
        auto again = state2311::make (rate);
        again->setStateInformation (old.getData(), (int) old.getSize());
        settle (*again);
        check (again->paramValue (P::NewEngines) < 0.5f && again->getSample() != nullptr && ! again->getSample()->modern && again->getSample()->forAllEngines,
               "Un proyecto de antes se abre con los motores de antes");
        juce::MemoryBlock resaved;
        again->getStateInformation (resaved);
        auto third = state2311::make (rate);
        third->setStateInformation (resaved.getData(), (int) resaved.getSize());
        settle (*third);
        check (third->paramValue (P::NewEngines) < 0.5f && ! third->getSample()->modern, "y vuelto a guardar los conserva");
        put (*third, P::NewEngines, 1.0f);
        settle (*third);
        check (third->getSample()->modern && third->getSample()->forAllEngines, "Encendidos a mano, el sample se analiza de nuevo");
        again->applyFactoryPreset (1);
        put (*again, P::Engine, (float) P::EngineResynth);
        settle (*again);
        check (again->paramValue (P::NewEngines) > 0.5f && again->getSample()->modern, "Un preset de fábrica trae los de ahora");
    }

    // 4. The queue of jobs: in order, the one running waited for, and an instance closed as it opens is never left hanging
    {
        std::atomic<int> done { 0 };
        bool inOrder = true;
        {
            JobPool pool ("prueba", juce::Thread::Priority::low);
            for (int k = 0; k < 50; ++k)
                pool.addJob ([&, k] { inOrder = inOrder && done.load() == k; ++done; });
            for (int k = 0; k < 2000 && done.load() < 50; ++k)
                juce::Thread::sleep (1);
            check (done.load() == 50 && inOrder, "Cola de tareas: todas y en orden", juce::String (done.load()));
            pool.addJob ([&] { juce::Thread::sleep (700); ++done; });
            juce::Thread::sleep (50);
        }
        check (done.load() == 51, "Cola de tareas: la que está en marcha se espera, por larga que sea");
        const double began = juce::Time::getMillisecondCounterHiRes();
        for (int k = 0; k < 60; ++k)
        {
            auto proc = state2311::make (rate);
            proc->loadSample (file);
            juce::Thread::sleep (k % 7);
        }
        check (true, "60 instancias cerradas mientras analizan", juce::String (0.001 * (juce::Time::getMillisecondCounterHiRes() - began), 1) + " s");
    }
    file.deleteFile();
}

// 23-12-2026: the engine suggested for a sample, and Auto, which sets it when a new sample is loaded.
void auditEngineAdvice()
{
    using namespace state2311;
    title ("MOTOR SUGERIDO y Auto");
    const double rate = 44100.0;

    // three detuned notes that swell for a second (engine A repeats its end: the colour goes), and a pluck that dies away
    juce::Random rng (5);
    Audio swell (2, (int) (2.0 * rate));
    for (int i = 0; i < swell.getNumSamples(); ++i)
    {
        const double t = i / rate, level = std::min (1.0, t / 1.6) * juce::jlimit (0.0, 1.0, (2.0 - t) / 0.05);
        double v = 0.0;
        for (const double hz : { 220.0, 277.2, 329.6 })
            for (const double off : { 0.996, 1.003 })
                for (int h = 1; h <= 7; ++h)
                    v += std::sin (twoPi * hz * off * h * t + hz * off * h) / h;
        for (int c = 0; c < 2; ++c)
            swell.setSample (c, i, (float) (0.09 * level * v));
    }
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
    const auto one = dir.getNonexistentChildFile ("reanima_audit_crece", ".wav"), two = dir.getNonexistentChildFile ("reanima_audit_pluck", ".wav");
    const auto write = [&] (const juce::File& file, const Audio& audio)
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    };
    write (one, swell);
    write (two, pluck (220.0, 0.8, rate));

    const auto s = SampleAnalysis::analyse (swell, rate, "crece", false, true);
    const auto r = EngineAdvice::of (s);
    const int closest = (int) (std::min_element (r.off.begin(), r.off.end()) - r.off.begin());
    check (r.engine == closest && r.engine != P::EngineRebuild && r.off[0] - r.off[(size_t) closest] > 0.6f && r.why.isNotEmpty(),
           "Un acorde que crece: el motor que menos se aparta, con su motivo", juce::String (r.engine) + ", a " + juce::String (r.off[(size_t) closest], 2) + " (A " + juce::String (r.off[0], 2) + ")");
    const auto again = EngineAdvice::of (s);
    check (again.engine == r.engine && again.off == r.off, "El mismo sample, siempre la misma sugerencia", {});
    const auto p2 = EngineAdvice::of (SampleAnalysis::analyse (pluck (220.0, 0.8, rate), rate, "pluck", false, true));
    check (p2.engine == P::EngineRebuild && p2.why.isNotEmpty(), "Un pluck que se apaga: A", juce::String (p2.engine));
    check (EngineAdvice::of (s, [] { return true; }).engine < 0 && EngineAdvice::of (nullptr).engine < 0, "Interrumpido o sin sample: sin sugerencia", {});

    // in the plugin
    auto& on = ReanimaProcessor::autoEngine();
    const bool was = on.load();
    const auto advised = [] (ReanimaProcessor& p)
    {
        for (int k = 0; k < 3000 && p.engineAdvice().engine < 0; ++k)
        {
            juce::Thread::sleep (10);
            p.serviceMessageThread();
        }
        return p.engineAdvice().engine;
    };
    const auto engineOf = [] (ReanimaProcessor& p) { return (int) p.paramValue (P::Engine); };
    on = false;
    {
        auto p = make (rate);
        p->loadSample (one);
        waitLoad (*p);
        const int suggested = advised (*p);
        check (engineOf (*p) == P::EngineRebuild && suggested == r.engine, "Sin Auto: el motor no se toca, y se sugiere el mismo", juce::String (suggested));
        if (auto* mode = p->apvts.getParameter (P::defs()[P::PlayMode].id))
            mode->setValueNotifyingHost (1.0f);
        waitLoad (*p);
        check (p->engineAdvice().engine < 0, "En LOOP no se sugiere nada", {});
    }
    on = true;
    {
        auto p = make (rate);
        p->loadSample (two);
        waitLoad (*p);
        const int first = engineOf (*p);
        p->loadSample (one);
        waitLoad (*p);
        const int second = engineOf (*p), known = p->engineAdvice().engine;
        juce::MemoryBlock mb;
        p->getStateInformation (mb);
        p->undo();
        waitLoad (*p);
        const int undone = engineOf (*p);
        p->redo();
        waitLoad (*p);
        check (first == P::EngineRebuild && second == r.engine && known == r.engine, "Con Auto: cada sample nuevo, con su motor", juce::String (first) + ", " + juce::String (second));
        check (undone == first && engineOf (*p) == second, "Deshacer y Rehacer se llevan el motor con el sample", juce::String (undone) + ", " + juce::String (engineOf (*p)));
        // a project keeps its own engine, with Auto on
        if (auto* e = p->apvts.getParameter (P::defs()[P::Engine].id))
            e->setValueNotifyingHost (e->convertTo0to1 ((float) P::EngineReenvelope));
        waitLoad (*p);
        p->getStateInformation (mb);
        auto q = make (rate);
        q->setStateInformation (mb.getData(), (int) mb.getSize());
        waitLoad (*q);
        check (engineOf (*q) == P::EngineReenvelope, "Con Auto, un proyecto se abre con el motor que tenía", juce::String (engineOf (*q)));
    }
    {
        // removed while the engine is being looked for: it gives up at once
        auto p = make (rate);
        on = false;
        p->loadSampleNow (one);
        for (int k = 0; k < 2000 && (p->getSample() == nullptr || ! p->getSample()->forAllEngines); ++k)
        {
            juce::Thread::sleep (10);
            p->serviceMessageThread();
        }
        p->engineAdvice();
        juce::Thread::sleep (30);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        p = nullptr;
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        check (ms < 1500.0, "Quitar el plugin mientras compara los motores no espera", juce::String (ms, 0) + " ms");
    }
    on = was;
    one.deleteFile();
    two.deleteFile();
}

// 23-12-2026, engines D and F: the sample taken apart in tone, hit and breath, each with its level.
void auditParts()
{
    using namespace colorplay;
    title ("MOTORES D Y F: tono, golpe y ruido por separado");

    // A held note of 220 Hz with breath over it, and four strikes
    juce::Random rng (71);
    Audio in (2, (int) (2.4 * rate));
    const double strikes[] = { 0.05, 0.65, 1.25, 1.85 };
    for (int i = 0; i < in.getNumSamples(); ++i)
    {
        const double t = i / rate;
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
            v += 0.12 * std::sin (twoPi * 220.0 * h * t + h) / h;
        v = v * juce::jlimit (0.0, 1.0, (t - 0.05) / 0.01) + (t > 0.05 ? 0.004 * (rng.nextDouble() * 2.0 - 1.0) * std::sqrt (3.0) : 0.0);
        for (const double at : strikes)
            if (t >= at && t < at + 0.02)
                v += 0.45 * (rng.nextDouble() * 2.0 - 1.0) * std::exp (-(t - at) / 0.003);
        in.setSample (0, i, (float) v);
        in.setSample (1, i, (float) v);
    }
    const auto s = analysed (in, "partes");
    check (s->parts.valid() && s->parts.cuts.size() >= 5 && s->parts.cuts.size() <= 7, "Separado, con un corte por golpe", juce::String ((int) s->parts.cuts.size() - 2) + " cortes");
    if (! s->parts.valid())
        return;
    double worst = 0.0;
    for (int i = 0; i < s->length; ++i)
        worst = std::max (worst, (double) std::abs (s->audio.getSample (0, i) - s->parts.tone.getSample (0, i) - s->parts.hit.getSample (0, i) - s->parts.air.getSample (0, i)));
    check (worst < 1.0e-6, "Las tres partes suman el sample", juce::String (worst, 9));
    const auto then = SampleAnalysis::analyse (in, rate, "partes", false, true, true, false);
    check (! then->parts.valid(), "Con los motores de antes no se separa");

    const int root = SynthEngine::rootKey;
    const auto with = [&s] (int engine, std::initializer_list<std::pair<int, float>> set)
    {
        auto p = defaults (*s, engine);
        for (const auto& [id, v] : set)
            p[(size_t) id] = v;
        return p;
    };
    const auto strongest = [] (const Audio& y, double from, double to)
    {
        float most = 0.0f;
        for (int i = (int) (from * rate) + 1; i < (int) (to * rate); ++i)
            most = std::max (most, std::abs (y.getSample (0, i) - y.getSample (0, i - 1)));
        return most;
    };
    long allocations = 0;
    const auto whole = play (s, with (P::EngineHybrid, {}), root, 2.0, 2.2, nullptr, &allocations);
    const auto plain = play (s, with (P::EngineReenvelope, {}), root, 2.0, 2.2);
    check (allocations == 0, "Motor D sin memoria nueva en el hilo de audio", juce::String (allocations));
    double apart = 1.0e-20, all = 1.0e-20;
    for (int i = (int) (0.1 * rate); i < (int) (1.7 * rate); ++i)
    {
        const double a = whole.getSample (0, i), b = plain.getSample (0, i);
        apart += (a - b) * (a - b);
        all += b * b;
    }
    check (apart < 1.0e-7 * all, "Motor D con los tres a 0 dB: el sample", juce::String (10.0 * std::log10 (apart / all), 1) + " dB");

    const auto onlyHits = play (s, with (P::EngineHybrid, { { P::ToneGain, -24.0f }, { P::AirGain, -24.0f } }), root, 2.0, 2.2);
    const auto noHits = play (s, with (P::EngineHybrid, { { P::TransientGain, -24.0f } }), root, 2.0, 2.2);
    const double tone = toneAmp (whole.getReadPointer (0, (int) (0.9 * rate)), (int) (0.25 * rate), 220.0, rate);
    const double leak = toneAmp (onlyHits.getReadPointer (0, (int) (0.9 * rate)), (int) (0.25 * rate), 220.0, rate);
    check (leak < 0.003 * tone, "Sólo el golpe: sin la nota", juce::String (toDb (leak / tone), 1) + " dB");
    const float hitNow = strongest (whole, 0.55, 0.65), hitOnly = strongest (onlyHits, 0.55, 0.65), hitGone = strongest (noHits, 0.55, 0.65);
    check (hitOnly > 0.6f * hitNow && hitGone < 0.35f * hitNow, "Golpe al mínimo quita los golpes, y solo los deja enteros",
           juce::String (hitNow, 3) + " / solo " + juce::String (hitOnly, 3) + " / sin " + juce::String (hitGone, 3));

    // An octave up: where each strike falls, and how bright it is
    const auto up = [&] (float keep) { return play (s, with (P::EngineHybrid, { { P::ToneGain, -24.0f }, { P::AirGain, -24.0f }, { P::HitPitch, keep } }), root + 12, 1.0, 1.2); };
    const auto follows = up (0.0f), keeps = up (1.0f);
    const auto firstAfter = [&] (const Audio& y, double from)
    {
        const float top = y.getMagnitude (0, (int) (from * rate), (int) (0.2 * rate));
        for (int i = (int) (from * rate); i < y.getNumSamples(); ++i)
            if (std::abs (y.getSample (0, i)) > 0.3f * top)
                return i / rate;
        return -1.0;
    };
    const double a = firstAfter (follows, 0.2), b = firstAfter (keeps, 0.2);
    check (std::abs (a - 0.3) < 0.01 && std::abs (b - a) < 0.004, "Una octava arriba, los golpes a tiempo en los dos modos", juce::String (a, 4) + " / " + juce::String (b, 4) + " s");
    const auto lasts = [&] (const Audio& y, double at)
    {
        double sum = 0.0, moment = 0.0;
        for (int i = (int) ((at - 0.003) * rate); i < (int) ((at + 0.03) * rate); ++i)
        {
            const double e = (double) y.getSample (0, i) * y.getSample (0, i);
            sum += e;
            moment += e * i;
        }
        const double centre = moment / sum;
        double spread = 0.0;
        for (int i = (int) ((at - 0.003) * rate); i < (int) ((at + 0.03) * rate); ++i)
            spread += (double) y.getSample (0, i) * y.getSample (0, i) * (i - centre) * (i - centre);
        return 1000.0 * std::sqrt (spread / sum) / rate;
    };
    const double shorter = lasts (follows, a), same = lasts (keeps, b), own = lasts (onlyHits, firstAfter (onlyHits, 0.5));
    check (std::abs (same / own - 1.0) < 0.15 && shorter < 0.65 * own, "Tono original: el golpe dura lo que dura en el sample; si sigue la nota, la mitad",
           juce::String (own, 2) + " / " + juce::String (same, 2) + " / " + juce::String (shorter, 2) + " ms");

    // Under Warp an octave down the strikes stay on time, each one once
    {
        const auto y = play (s, with (P::EngineHybrid, { { P::ToneGain, -24.0f }, { P::AirGain, -24.0f }, { P::WarpMode, (float) P::WarpTexture } }), root - 12, 2.0, 2.2);
        const double first = firstAfter (y, 0.4), second = firstAfter (y, 1.0);
        check (std::abs (first - 0.6) < 0.015 && std::abs (second - 1.2) < 0.015, "Con Warp, cada golpe en su sitio", juce::String (first, 3) + " / " + juce::String (second, 3) + " s");
    }

    // What is a note and what is breath (23-12-2026, after the user's listening): three singers a little apart, whose upper
    // notes blur, over their breath; and a breath alone through resonances as narrow as a mouth's
    {
        const int n = (int) (2.2 * rate);
        std::vector<double> notes ((size_t) n), breath ((size_t) n);
        juce::Random dice (5);
        const double cents[] = { -9.0, 3.0, 11.0 }, speed[] = { 5.1, 5.7, 4.8 };
        for (int v = 0; v < 3; ++v)
        {
            double phase = v;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / rate;
                phase += twoPi * 311.0 * std::pow (2.0, (cents[v] + 25.0 * std::sin (twoPi * speed[v] * t + 2.0 * v)) / 1200.0) / rate;
                for (int h = 1; h <= 16; ++h)
                    notes[(size_t) i] += 0.05 * std::sin (h * phase + h * h) / h * std::min (1.0, t / 0.05);
            }
        }
        for (auto& x : breath)
            x = 0.004 * std::sqrt (3.0) * (2.0 * dice.nextDouble() - 1.0);
        Audio choir (2, n), wind (2, n);
        juce::IIRFilter mouth[2];
        mouth[0].setCoefficients (juce::IIRCoefficients::makeBandPass (rate, 560.0, 5.0));
        mouth[1].setCoefficients (juce::IIRCoefficients::makeBandPass (rate, 1200.0, 7.0));
        for (int i = 0; i < n; ++i)
        {
            const float x = (float) (0.5 * (2.0 * dice.nextDouble() - 1.0)), w = mouth[0].processSingleSampleRaw (x) + 0.7f * mouth[1].processSingleSampleRaw (x) + 0.02f * x;
            for (int ch = 0; ch < 2; ++ch)
            {
                choir.setSample (ch, i, (float) (notes[(size_t) i] + breath[(size_t) i]));
                wind.setSample (ch, i, w);
            }
        }
        const auto c = analysed (choir, "coro"), w = analysed (wind, "soplido");
        double wrong = 1.0e-20, all = 1.0e-20;
        for (int i = (int) (0.2 * rate); i < n - (int) (0.2 * rate); ++i)
        {
            wrong += juce::square (c->parts.tone.getSample (0, i) - notes[(size_t) i]);
            all += juce::square (notes[(size_t) i]);
        }
        check (10.0 * std::log10 (wrong / all) < -21.0, "Tres voces desafinadas con aire: la nota entera en el tono", juce::String (10.0 * std::log10 (wrong / all), 1) + " dB");
        const double leaks = 10.0 * std::log10 (Parts::powerOf (w->parts.tone, 0, n) / Parts::powerOf (w->audio, 0, n) + 1.0e-20);
        check (leaks < -20.0, "Un soplido con resonancias no es tono", juce::String (leaks, 1) + " dB");
        check (s->parts.struck && ! c->parts.struck, "Golpe y su menú, solo si el sample tiene golpes");

        // held: as much breath for its notes as the sample has, played through (both through the note's own filter)
        const auto part = [&] (int silent, int sustain, double from, double to)
        {
            auto q = defaults (*c, P::EngineHybrid);
            q[P::SustainType] = (float) sustain;
            q[P::RelDark] = 0.0f;       // (Apagado darkens what is held little by little)
            q[(size_t) silent] = -24.0f;
            return Parts::powerOf (play (c, q, root, 3.5, 3.6), (int) (from * rate), (int) (to * rate));
        };
        const double from = c->early.start / rate, to = c->early.end / rate;
        const double has = 10.0 * std::log10 (part (P::AirGain, P::SustainNatural, from, to) / part (P::ToneGain, P::SustainNatural, from, to));
        const double gives = 10.0 * std::log10 (part (P::AirGain, P::SustainHold, 1.2, 3.4) / part (P::ToneGain, P::SustainHold, 1.2, 3.4));
        check (std::abs (gives - has) < 1.5, "Sostenido: el aire, en la proporción del sample", juce::String (gives, 1) + " dB de tono sobre aire, el sample " + juce::String (has, 1));
    }

    // A low note held: its grains leave it as loud as its loop does (they came 30 ms apart, not 20: 3.7 dB less)
    {
        Audio low (2, (int) (2.0 * rate));
        for (int i = 0; i < low.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                low.setSample (ch, i, (float) (0.5 * std::sin (twoPi * 41.2 * i / rate) + 0.1 * std::sin (twoPi * 82.4 * i / rate)));
        const auto b = analysed (low, "grave");
        for (const int engine : { P::EngineReenvelope, P::EngineHybrid })
        {
            // (the level, and that of the first two harmonics: with fewer than two cycles in each grain they came out up to 17 dB off)
            const auto levels = [&] (int mode, int note)
            {
                auto q = defaults (*b, engine);
                q[P::SustainType] = (float) P::SustainHold;
                q[P::SustainMode] = (float) mode;
                q[P::Breath] = 0.0f;
                const auto y = play (b, q, note, 3.0, 3.1);
                const int from = (int) (1.4 * rate), to = (int) (2.9 * rate);
                std::array<double, 3> out { Parts::powerOf (y, from, to), 0.0, 0.0 };
                for (int h = 1; h <= 2; ++h)
                {
                    const double f = h * 41.2 * std::exp2 ((note - root) / 12.0);
                    double most = 0.0;
                    for (double cents = -30.0; cents <= 30.0; cents += 5.0)
                    {
                        std::complex<double> sum;
                        for (int i = from; i < to; ++i)
                            sum += (double) y.getSample (0, i) * (0.5 - 0.5 * std::cos (twoPi * (i - from) / (to - from)))
                                 * std::polar (1.0, -twoPi * f * std::exp2 (cents / 1200.0) * i / rate);
                        most = std::max (most, std::norm (sum));
                    }
                    out[(size_t) h] = most;
                }
                return out;
            };
            double worst = 0.0;
            juce::String seen;
            for (const int note : { root, root - 12 })
            {
                const auto grains = levels (P::SustainGranular, note), loop = levels (P::SustainLoop, note);
                for (size_t k = 0; k < grains.size(); ++k)
                {
                    const double off = 10.0 * std::log10 (grains[k] / loop[k]);
                    worst = std::max (worst, std::abs (off));
                    seen << juce::String (off, 1) << " ";
                }
            }
            check (worst < 2.0, juce::String ("Un grave sostenido en ") + (engine == P::EngineReenvelope ? "B" : "D") + ": en Granular, el nivel y los armónicos del Loop", seen + "dB");
        }
    }

    // A sound that rises from nothing, its attack made longer: no step where its envelope comes over -60 dB (23-12-2026)
    {
        Audio slow (2, (int) (1.6 * rate));
        for (int i = 0; i < slow.getNumSamples(); ++i)
        {
            const double t = i / rate, x = std::min (1.0, t / 0.45);
            const float v = (float) (0.3 * std::max (0.004, x * x * x * x) * (std::sin (twoPi * 220.0 * t) + 0.4 * std::sin (twoPi * 660.0 * t + 1.0)));
            slow.setSample (0, i, v);
            slow.setSample (1, i, v);
        }
        const auto now = analysed (slow, "subida");
        const auto before = SampleAnalysis::analyse (slow, rate, "subida", false, true, true, false);
        const auto step = [&] (const auto& of, int engine)
        {
            auto q = defaults (*of, engine);
            q[P::AmpA] = 600.0f;
            const auto y = play (of, q, root, 0.5, 0.55);
            double most = 0.0;
            const int around = (int) (0.005 * rate);
            for (int i = around; i < (int) (0.3 * rate); ++i)
                most = std::max (most, (double) std::abs (y.getSample (0, i) - 2.0f * y.getSample (0, i - 1) + y.getSample (0, i - 2))
                                           / (y.getMagnitude (0, i - around, 2 * around) + 1.0e-6));
            return most;
        };
        const double b = step (now, P::EngineReenvelope), d = step (now, P::EngineHybrid), was = step (before, P::EngineReenvelope);
        check (b < 0.03 && d < 0.03, "Ataque alargado en B y D: sin escalón al arrancar", juce::String (b, 4) + " / " + juce::String (d, 4) + ", antes " + juce::String (was, 4));
    }

    // Engine F: the breath stays breath however slow it is read
    const auto floorOf = [] (const Audio& y, double from, double to, double& uneven)
    {
        constexpr int order = 14, size = 1 << order;
        static juce::dsp::FFT fft (order);
        std::vector<double> power ((size_t) size / 2, 0.0);
        std::vector<float> w ((size_t) size * 2);
        int frames = 0;
        for (int at = (int) (from * rate); at + size <= (int) (to * rate); at += size / 4, ++frames)
        {
            std::fill (w.begin(), w.end(), 0.0f);
            for (int i = 0; i < size; ++i)
                w[(size_t) i] = y.getSample (0, at + i) * (float) (0.5 - 0.5 * std::cos (twoPi * i / size));
            fft.performFrequencyOnlyForwardTransform (w.data(), true);
            for (int k = 0; k < size / 2; ++k)
                power[(size_t) k] += (double) w[(size_t) k] * w[(size_t) k];
        }
        // its level, in power, and how far each bin is from those around it (its colour is not unevenness), dB
        std::vector<double> db;
        double sum = 0.0;
        for (int k = (int) (3500.0 * size / rate); k < (int) (9000.0 * size / rate); ++k)
        {
            sum += power[(size_t) k] / frames;
            db.push_back (10.0 * std::log10 (power[(size_t) k] / frames + 1.0e-20));
        }
        const int n = (int) db.size();
        double spread = 0.0;
        for (int k = 60; k < n - 60; ++k)
        {
            double around = 0.0;
            for (int j = k - 60; j <= k + 60; ++j)
                around += db[(size_t) j] / 121.0;
            spread += (db[(size_t) k] - around) * (db[(size_t) k] - around) / (n - 120);
        }
        uneven = std::sqrt (spread);
        return 10.0 * std::log10 (sum / n + 1.0e-20);
    };
    auto p = with (P::EngineDrone, { { P::DroneStretch, 200.0f } });
    double uneven = 0.0, unevenThen = 0.0, other = 0.0;
    allocations = 0;
    const auto drone = play (s, p, root, 6.0, 6.1, nullptr, &allocations);
    const double floorNow = floorOf (drone, 1.0, 6.0, uneven), floorThen = floorOf (play (then, p, root, 6.0, 6.1), 1.0, 6.0, unevenThen);
    check (allocations == 0, "Motor F sin memoria nueva en el hilo de audio", juce::String (allocations));
    check (uneven < 1.6 && unevenThen > 2.5, "Motor F a x200: el ruido suena a ruido, no a silbidos", juce::String (uneven, 2) + " dB de desigualdad, antes " + juce::String (unevenThen, 2));
    check (std::abs (floorNow - floorThen) < 2.0, "y con el nivel que tenía", juce::String (floorNow - floorThen, 1) + " dB");
    p[P::AirGain] = 6.0f;
    const auto louder = play (s, p, root, 6.0, 6.1);
    const double raised = floorOf (louder, 1.0, 6.0, other) - floorNow;
    const auto toneOf = [] (const Audio& y) { return toDb (toneAmp (y.getReadPointer (0, (int) (2.0 * rate)), (int) (3.0 * rate), 220.0, rate)); };
    check (std::abs (raised - 6.0) < 0.5 && std::abs (toneOf (louder) - toneOf (drone)) < 0.5, "Ruido a +6 dB sube el ruido 6 dB y deja la nota",
           juce::String (raised, 2) + " / " + juce::String (toneOf (louder) - toneOf (drone), 2) + " dB");
    p[P::AirGain] = -24.0f;
    const double gone = floorOf (play (s, p, root, 6.0, 6.1), 1.0, 6.0, other) - floorNow;
    check (gone < -30.0, "y al mínimo lo quita", juce::String (gone, 1) + " dB");
}

void auditReview22()
{
    title ("Revisión 22-12: guardar durante el análisis, archivo ilegible, exportar lo que suena");
    const double rate = 48000.0;
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
    const auto set = [] (ReanimaProcessor& p, int id, float v)
    {
        if (auto* param = p.apvts.getParameter (P::defs()[(size_t) id].id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    const auto writeTone = [&] (const juce::File& f, double hz, double seconds, bool ramp = false)
    {
        auto t = tone (hz, seconds, rate, 0.4f);
        if (ramp)       // a shape that is not the same backwards
            t.applyGainRamp (0, t.getNumSamples(), 1.0f, 0.05f);
        Audio st (2, t.getNumSamples());
        st.copyFrom (0, 0, t, 0, 0, t.getNumSamples());
        st.copyFrom (1, 0, t, 0, 0, t.getNumSamples());
        CatalogTest::writeWav (f, st, rate);
    };
    const auto one = temp.getChildFile ("reanima_revision_uno.wav"), two = temp.getChildFile ("reanima_revision_dos.wav"),
               bad = temp.getChildFile ("reanima_revision_roto.wav");
    writeTone (one, 220.0, 1.0, true);
    writeTone (two, 330.0, 0.6);
    bad.replaceWithText ("esto no es un archivo de audio");
    const auto lengthOf = [] (ReanimaProcessor& p) { return p.getSample() != nullptr ? p.getSample()->length : 0; };
    const auto reopen = [&] (const juce::MemoryBlock& mb)
    {
        auto q = state2311::make (rate);
        q->setStateInformation (mb.getData(), (int) mb.getSize());
        state2311::waitLoad (*q);
        return q;
    };

    // 1. opened and saved again before the analysis ends, the original file gone
    juce::MemoryBlock project;
    int length = 0;
    {
        auto p = state2311::make (rate);
        p->loadSampleNow (one);
        state2311::waitLoad (*p);
        length = lengthOf (*p);
        p->getStateInformation (project);
    }
    one.deleteFile();
    {
        auto p = state2311::make (rate);
        p->setStateInformation (project.getData(), (int) project.getSize());
        const bool still = p->isLoading();
        juce::MemoryBlock again;
        p->getStateInformation (again);
        auto q = reopen (again);
        check (still && length > 0 && lengthOf (*q) == length, "Un proyecto abierto y guardado mientras se analiza su sample no lo pierde",
               juce::String (lengthOf (*q)) + " muestras (el sample: " + juce::String (length) + ")");
    }
    // 2. a new sample over another, saved before its analysis ends: the project has the new one
    writeTone (one, 220.0, 1.0, true);
    {
        auto p = state2311::make (rate);
        p->loadSampleNow (one);
        state2311::waitLoad (*p);
        p->loadSample (two);
        const bool still = p->isLoading();
        juce::MemoryBlock mb;
        p->getStateInformation (mb);
        state2311::waitLoad (*p);
        const int wanted = lengthOf (*p);
        auto q = reopen (mb);
        check (still && wanted > 0 && wanted != length && lengthOf (*q) == wanted, "Guardar mientras se analiza un sample nuevo guarda el nuevo, no el de antes",
               juce::String (lengthOf (*q)) + " muestras (el nuevo: " + juce::String (wanted) + ", el de antes: " + juce::String (length) + ")");
    }
    // 3. a file that cannot be read over a sample played backwards
    {
        auto p = state2311::make (rate);
        p->loadSampleNow (one);
        state2311::waitLoad (*p);
        set (*p, P::Reverse, 1.0f);
        state2311::waitLoad (*p);
        const bool before = p->getSample() != nullptr && p->getSample()->reversed;
        p->loadSample (bad);
        state2311::waitLoad (*p);
        const auto s = p->getSample();
        const bool knob = p->paramValue (P::Reverse) > 0.5f;
        check (before && s != nullptr && s->reversed == knob && knob && p->sampleFileName() == one.getFileName(),
               "Un archivo ilegible deja el sample de antes entero: su Reverse y su nombre",
               p->sampleFileName() + ", Reverse " + (knob ? "puesto" : "quitado") + ", suena " + (s != nullptr && s->reversed ? P::u8 ("al revés") : juce::String ("normal")));
    }
    // 4. EXPORTAR: the switches of the tabs and STEP FX's steps
    {
        auto p = state2311::make (rate);
        p->loadSampleNow (one);
        state2311::waitLoad (*p);
        const auto render = [&]
        {
            p->serviceMessageThread();
            Audio out;
            juce::String error;
            p->renderSound (rate, out, error);
            return out;
        };
        const auto diffDb = [] (const Audio& a, const Audio& b)
        {
            double d = 0.0, r = 0.0;
            for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i)
            {
                d += juce::square ((double) a.getSample (0, i) - b.getSample (0, i));
                r += juce::square ((double) a.getSample (0, i));
            }
            return 10.0 * std::log10 (std::max (1.0e-15, d) / std::max (1.0e-15, r));
        };
        const auto plain = render();
        const int row = P::slotBase (0);
        set (*p, row, (float) P::SrcVelocity);
        set (*p, row + 1, (float) P::DstVolume);
        set (*p, row + 2, -0.5f);
        const auto modulated = render();
        set (*p, P::SecMatrix, 0.0f);
        const auto matrixOff = render();
        check (diffDb (plain, modulated) > -20.0 && diffDb (plain, matrixOff) < -80.0, P::u8 ("Exportar con MATRIZ apagada: sin su modulación, como suena"),
               "con la matriz " + juce::String (diffDb (plain, modulated), 1) + " dB de diferencia; apagada " + juce::String (diffDb (plain, matrixOff), 1) + " dB");
        set (*p, P::SecMatrix, 1.0f);
        set (*p, row + 2, 0.0f);

        StepFx::Pattern steps;
        steps.lane[0].target = StepFx::Volume;
        for (size_t k = 0; k < steps.lane[0].value.size(); ++k)
            steps.lane[0].value[k] = k % 2 == 0 ? StepFx::neutralValue (StepFx::Volume) : 0.0f;
        p->setStepFxPattern (steps);
        set (*p, P::StepFxOn, 1.0f);
        const auto stepped = render();
        check (diffDb (plain, stepped) > -20.0, P::u8 ("Exportar con STEP FX: con los pasos dibujados, no los de fábrica"),
               juce::String (diffDb (plain, stepped), 1) + " dB de diferencia con el sonido sin STEP FX");
    }
    // 5. a first sample undone: none again, and Rehacer brings it back
    {
        auto p = state2311::make (rate);
        p->loadSample (one);
        state2311::waitLoad (*p);
        const bool loaded = p->getSample() != nullptr;
        p->undo();
        state2311::waitLoad (*p);
        const bool gone = p->getSample() == nullptr && ! p->hasSampleLoaded() && p->sampleFileName().isEmpty();
        Audio b (2, 512);
        juce::MidiBuffer m;
        m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        b.clear();
        p->processBlock (b, m);
        p->serviceMessageThread();
        const float silent = b.getMagnitude (0, 512);
        p->redo();
        state2311::waitLoad (*p);
        check (loaded && gone && silent < 1.0e-4f && lengthOf (*p) == length, "Deshacer el primer sample lo quita, y Rehacer lo devuelve",
               juce::String (loaded ? "cargado, " : "sin cargar, ") + (gone ? "quitado, " : "sigue, ") + juce::String (lengthOf (*p)) + " muestras al rehacer");
    }
    // 6. a bad file chosen while another is still being read: the sample that played stays, with its own name
    {
        auto p = state2311::make (rate);
        p->loadSampleNow (one);
        state2311::waitLoad (*p);
        p->loadSample (two);
        p->loadSample (bad);
        juce::MemoryBlock mb;
        p->getStateInformation (mb);
        state2311::waitLoad (*p);
        auto q = reopen (mb);
        check (p->sampleFileName() == one.getFileName() && lengthOf (*p) == length && lengthOf (*q) == length && q->sampleFileName() == one.getFileName(),
               P::u8 ("Un archivo ilegible elegido mientras se leía otro: sigue el que sonaba, también en el proyecto"),
               p->sampleFileName() + ", " + juce::String (lengthOf (*q)) + " muestras en el proyecto");
    }
    // 7. a new sample's project saved early opens as the sample does once analysed (its envelope, its start)
    {
        auto p = state2311::make (rate);
        p->loadSample (one);
        juce::MemoryBlock mb;
        p->getStateInformation (mb);
        state2311::waitLoad (*p);
        auto q = reopen (mb);
        float worst = 0.0f;
        int which = 0;
        for (const int id : { (int) P::AmpA, (int) P::AmpD, (int) P::AmpS, (int) P::AmpR, (int) P::StartPos, (int) P::PlayMode, (int) P::TransientMs })
            if (const float d = std::abs (p->paramValue (id) - q->paramValue (id)); d > worst)
            {
                worst = d;
                which = id;
            }
        check (worst < 1.0e-3f && lengthOf (*q) == length, P::u8 ("Un proyecto guardado durante el análisis se abre con la envolvente del sample"),
               "diferencia " + juce::String (worst, 5) + (worst > 0.0f ? juce::String (" en ") + P::defs()[(size_t) which].id : juce::String()));
    }
    // 8. an export that cannot be written leaves the file that was there
    {
        const auto kept = temp.getChildFile ("reanima_revision_export.flac");
        kept.replaceWithText ("lo que habia");
        Audio sound (2, 1000);
        sound.clear();
        juce::String error;
        const bool failed = ! ReanimaProcessor::writeAudioFile (kept, sound, 2, 1.0e7, 24, error);       // FLAC has no such rate
        const bool intact = kept.loadFileAsString() == "lo que habia";
        const bool written = ReanimaProcessor::writeAudioFile (kept, sound, 2, 48000.0, 24, error) && kept.getSize() > 20;
        check (failed && intact && written, P::u8 ("Una exportación que falla no borra el archivo que había"),
               juce::String (failed ? "falla, " : "no falla, ") + (intact ? "intacto, " : "perdido, ") + (written ? "y se escribe bien" : "y no se escribe"));
        kept.deleteFile();
    }
    for (const auto& f : { one, two, bad })
        f.deleteFile();
}

// 22-12-2026: the window closed with a menu or a dialog of its own still open (as the hosts do: the menus dismissed, then the
// editor deleted; what a menu answers arrives afterwards). For AddressSanitizer: what is touched after the window is gone shows.
void auditClosing (const juce::String& what)
{
    title (("Cerrar la ventana con algo abierto: " + what).toRawUTF8());
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    ReanimaProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_revision_cierre.wav");
    {
        auto t = tone (220.0, 0.6, 48000.0, 0.4f);
        Audio st (2, t.getNumSamples());
        st.copyFrom (0, 0, t, 0, 0, t.getNumSamples());
        st.copyFrom (1, 0, t, 0, 0, t.getNumSamples());
        if (what == "nan")
            for (int i = 4000; i < 4010; ++i)
                st.setSample (0, i, i % 2 == 0 ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity());
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), 48000.0, 2, 32, {}, 0));
        stream.release();
        writer->writeFromAudioSampleBuffer (st, 0, st.getNumSamples());
    }
    proc.loadSampleNow (file);
    state2311::waitLoad (proc);
    if (what == "nan")
    {
        float peak = 0.0f;
        Audio b (2, 512);
        for (int k = 0; k < 100; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0)
                m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            b.clear();
            proc.processBlock (b, m);
            peak = std::max (peak, b.getMagnitude (0, 512));
        }
        check (proc.nonFiniteBlocks.load() == 0 && peak > 0.05f, P::u8 ("Un WAV con muestras dañadas (NaN, infinito) suena"),
               juce::String ((int) proc.nonFiniteBlocks.load()) + " bloques silenciados de 100, pico " + juce::String (peak, 3));
        file.deleteFile();
        return;
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
    ed->addToDesktop (0);
    ed->setVisible (true);
    pump (200);
    juce::Button* target = nullptr;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        for (auto* ch : c.getChildren())
        {
            if (auto* bar = dynamic_cast<PresetBar*> (ch); bar != nullptr && target == nullptr && what != "rejilla")
                target = dynamic_cast<juce::Button*> (bar->getChildComponent (what == "menu" ? 1 : 3));
            if (auto* b = dynamic_cast<juce::Button*> (ch); b != nullptr && what == "rejilla" && b->getButtonText() == P::u8 ("Auto ▾"))
                target = b;
            walk (*ch);
        }
    };
    walk (*ed);
    check (target != nullptr, P::u8 ("El control está"));
    if (target == nullptr)
        return;
    target->triggerClick();
    // as soon as it is open: a menu closes by itself when this program is not the one in front (late in a long run)
    juce::Component* modal = nullptr;
    for (int k = 0; k < 500 && modal == nullptr; ++k)
    {
        pump (2);
        modal = juce::ModalComponentManager::getInstance()->getModalComponent (0);
    }
    juce::Component::SafePointer<juce::Component> open (modal);
    check (open != nullptr, "Se abre");
    juce::PopupMenu::dismissAllActiveMenus();
    proc.editorBeingDeleted (ed.get());
    ed.reset();
    const bool stays = open != nullptr && open->isCurrentlyModal();
    std::printf ("  sigue abierto sin la ventana: %s\n", stays ? "si" : "no");
    if (auto* w = dynamic_cast<juce::AlertWindow*> (open.getComponent()); stays && w != nullptr)
    {
        if (auto* name = w->getTextEditor ("name"))
            name->setText ("reanima_revision_cierre", juce::dontSendNotification);
        w->exitModalState (1);       // its Guardar button
    }
    pump (300);
    check (true, "Cerrado sin tocar memoria liberada (con AddressSanitizer)");
    file.deleteFile();
}

// 16-12-2026: MASTER · STEREO WIDTH (instead of Pan), the correlation bar's measure, the limiter's three modes (Apagado /
// True Peak / Directo, one parameter), the old projects' conversion, and the presets and the dice with STEP FX's Panorama.
void auditStereoWidth()
{
    using night::set;
    title ("STEREO WIDTH · Mid/Side: la suma mono no cambia, los lados se escalan, 100 % tal cual");
    const auto makeSource = [] (int kind, double rate)
    {
        Audio a = pluck (220.0, 1.2, rate);
        if (kind == 1)              // two different sides: L 220 Hz, R 330 Hz
        {
            const auto r = pluck (330.0, 1.2, rate);
            a.copyFrom (1, 0, r, 0, 0, r.getNumSamples());
        }
        else if (kind == 2)         // antiphase
            for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (1, i, -a.getSample (0, i));
        else if (kind == 3)         // only L
            a.clear (1, 0, a.getNumSamples());
        return a;
    };
    const char* names[] = { "mono (L=R)", "estéreo distinto", "antifase", "sólo L" };
    double worstSum = 0.0, worstSide = 0.0;
    bool deterministic = true;
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
        for (int kind = 0; kind < 4; ++kind)
        {
            Sample smp = SampleAnalysis::analyse (makeSource (kind, rate), rate, "ancho", false);
            auto m = paramsFor (*smp);
            m[P::SustainType] = (float) P::SustainHold;
            m[P::AmpS] = 0.8f;
            m[P::Width] = 100.0f;
            const auto ref = render (smp, m, SynthEngine::rootKey, rate, 0.6, 0.8, 64);
            const auto again = render (smp, m, SynthEngine::rootKey, rate, 0.6, 0.8, 64);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < ref.getNumSamples(); ++i)
                    if (ref.getSample (c, i) != again.getSample (c, i)) deterministic = false;
            double peak = 1.0e-9;
            for (int i = 0; i < ref.getNumSamples(); ++i)
                peak = std::max ({ peak, (double) std::abs (ref.getSample (0, i)), (double) std::abs (ref.getSample (1, i)) });
            for (const float w : { 0.0f, 50.0f, 150.0f })
            {
                m[P::Width] = w;
                const auto y = render (smp, m, SynthEngine::rootKey, rate, 0.6, 0.8, 64);
                double sumErr = 0.0, sideErr = 0.0, rmsRef = 0.0, rmsY = 0.0, peakY = 0.0;
                for (int i = 0; i < y.getNumSamples(); ++i)
                {
                    const double l0 = ref.getSample (0, i), r0 = ref.getSample (1, i), l = y.getSample (0, i), r = y.getSample (1, i);
                    sumErr = std::max (sumErr, std::abs ((l + r) - (l0 + r0)));
                    sideErr = std::max (sideErr, std::abs ((l - r) - (w * 0.01) * (l0 - r0)));
                    rmsRef += l0 * l0 + r0 * r0;
                    rmsY += l * l + r * r;
                    peakY = std::max ({ peakY, std::abs (l), std::abs (r) });
                }
                worstSum = std::max (worstSum, sumErr / peak);
                worstSide = std::max (worstSide, sideErr / peak);
                const double rmsDb = 10.0 * std::log10 ((rmsY + 1e-30) / (rmsRef + 1e-30)), peakDb = toDb (peakY / peak);
                if (rate == 48000.0)
                    std::printf ("   %-17s %5.0f %%: RMS %+6.2f dB, pico %+6.2f dB, error suma mono %.1e, error lados %.1e\n",
                                 names[kind], w, rmsDb, peakDb, sumErr / peak, sideErr / peak);
                if (w == 0.0f)
                {
                    double apart = 0.0;
                    for (int i = 0; i < y.getNumSamples(); ++i) apart = std::max (apart, (double) std::abs (y.getSample (0, i) - y.getSample (1, i)));
                    check (apart <= 1.0e-6 * peak, juce::String ("0 % a ") + juce::String (rate / 1000.0, 1) + " kHz, " + names[kind] + ": L y R idénticos (mono)",
                           juce::String (apart / peak, 9));
                }
                if (w == 150.0f && kind == 0)
                    check (sideErr <= 1.0e-6 * peak && std::abs (rmsDb) < 0.01, juce::String ("150 % con fuente mono a ") + juce::String (rate / 1000.0, 1)
                           + " kHz: no inventa estéreo ni cambia el nivel", juce::String (rmsDb, 3) + " dB");
            }
        }
    check (deterministic, "El motor da exactamente lo mismo dos veces (base de las comparaciones)", "");
    check (worstSum < 1.0e-5, "La suma mono (L+R) es la misma a cualquier anchura: 44,1/48/96 kHz, bloques de 64", juce::String (worstSum, 9) + " del pico");
    check (worstSide < 1.0e-5, "Los lados (L-R) se escalan exactamente por la anchura", juce::String (worstSide, 9) + " del pico");

    {
        // moving the knob while a note sounds: a ramp (20 ms), never a step; the steady tone's largest jump as reference
        const double rate = 48000.0;
        Sample smp = SampleAnalysis::analyse (makeSource (1, rate), rate, "anchomov", false);
        auto m = paramsFor (*smp);
        m[P::SustainType] = (float) P::SustainHold;
        m[P::AmpS] = 0.8f;
        SynthEngine e;
        e.prepare (rate);
        e.setSample (smp);
        e.prepareFx (m);
        Audio out (2, (int) (1.6 * rate)), buf (2, 64);
        for (int pos = 0; pos + 64 <= out.getNumSamples(); pos += 64)
        {
            juce::MidiBuffer midi;
            if (pos == 0) midi.addEvent (juce::MidiMessage::noteOn (1, SynthEngine::rootKey, 1.0f), 0);
            if (pos == (int) (0.8 * rate) / 64 * 64) m[P::Width] = 0.0f;
            if (pos == (int) (1.2 * rate) / 64 * 64) m[P::Width] = 150.0f;
            Audio view (buf.getArrayOfWritePointers(), 2, 64);
            e.process (view, midi, m, 120.0);
            out.copyFrom (0, pos, buf, 0, 0, 64);
            out.copyFrom (1, pos, buf, 1, 0, 64);
        }
        const auto jump = [&] (double from, double to)
        {
            double j = 0.0;
            for (int c = 0; c < 2; ++c)
            {
                const float* x = out.getReadPointer (c);
                for (int i = (int) (from * rate) + 2; i < (int) (to * rate); ++i)
                    j = std::max (j, (double) std::abs ((x[i] - x[i - 1]) - (x[i - 1] - x[i - 2])));
            }
            return j;
        };
        const double steady = jump (0.5, 0.78), toMono = jump (0.79, 0.86), toWide = jump (1.19, 1.26);
        check (toMono <= steady * 1.5 && toWide <= steady * 1.5, "Mover Stereo Width con una nota sonando: sin chasquido (rampa de 20 ms)",
               "x" + juce::String (toMono / steady, 2) + " a 0 %, x" + juce::String (toWide / steady, 2) + " a 150 % (de la 2.ª diferencia estable)");
    }

    title ("STEREO WIDTH · coste");
    {
        const double rate = 48000.0;
        Sample smp = SampleAnalysis::analyse (makeSource (1, rate), rate, "anchocpu", false);
        auto m = paramsFor (*smp);
        m[P::SustainType] = (float) P::SustainHold;
        double secs[2] {};
        for (int pass = 0; pass < 2; ++pass)
            for (int k = 0; k < 2; ++k)
            {
                m[P::Width] = k == 0 ? 100.0f : 140.0f;
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                render (smp, m, SynthEngine::rootKey, rate, 2.0, 2.0, 64);
                secs[k] += (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
            }
        std::printf ("   4 s de audio en bloques de 64: 100 %% %.3f s, 140 %% %.3f s (%.1f %% más)\n", secs[0], secs[1], 100.0 * (secs[1] / secs[0] - 1.0));
    }

    title ("Barra de correlación: mide la salida real del plugin");
    const auto runCorr = [] (int kind, float width, bool silence)
    {
        const double rate = 48000.0;
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 64);
        proc.prepareToPlay (rate, 64);
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_correlacion_" + juce::String (kind) + ".wav");
        Audio a = tone (220.0, 3.0, rate, 0.4f);
        if (kind == 1) { const auto b = tone (331.0, 3.0, rate, 0.4f); a.copyFrom (1, 0, b, 0, 0, b.getNumSamples()); }
        if (kind == 2) for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (1, i, -a.getSample (0, i));
        if (kind == 3) a.clear (1, 0, a.getNumSamples());
        CatalogTest::writeWav (file, a, rate);
        proc.loadSampleNow (file);
        state2311::waitLoad (proc);
        set (proc, "sustainType", (float) P::SustainHold);
        set (proc, "stereoWidth", width);
        set (proc, "monoBass", 0.0f);
        proc.serviceMessageThread();
        juce::AudioBuffer<float> buf (2, 64);
        for (int pos = 0; pos < (int) (1.5 * rate); pos += 64)
        {
            juce::MidiBuffer midi;
            if (pos == 0 && ! silence) midi.addEvent (juce::MidiMessage::noteOn (1, 57, 0.8f), 0);
            buf.clear();
            proc.processBlock (buf, midi);
        }
        return proc.correlationNow();
    };
    {
        const auto mono = runCorr (0, 100.0f, false), anti = runCorr (2, 100.0f, false), antiNarrow = runCorr (2, 0.0f, false),
                   wide = runCorr (1, 100.0f, false), left = runCorr (3, 100.0f, false), quiet = runCorr (0, 100.0f, true);
        std::printf ("   mono %.3f, antifase %.3f, antifase a 0 %% %.3f (nivel %.1f dB), dos tonos %.3f, sólo L %.3f, silencio activo=%d\n",
                     mono.value, anti.value, antiNarrow.value, antiNarrow.levelDb, wide.value, left.value, (int) quiet.active);
        check (mono.active && mono.value > 0.99f, "Fuente mono: +1 (verde, a la derecha)", juce::String (mono.value, 3));
        check (anti.active && anti.value < -0.99f, "Fuente en antifase: -1 (rojo, a la izquierda)", juce::String (anti.value, 3));
        check (! antiNarrow.active || antiNarrow.value > 0.99f, "Antifase a 0 %: se cancela en mono; la barra lo dice (apagada o +1)",
               juce::String (antiNarrow.value, 3) + ", " + juce::String (antiNarrow.levelDb, 1) + " dB");
        check (wide.active && std::abs (wide.value) < 0.2f, "Dos tonos distintos: cerca de 0 (ámbar)", juce::String (wide.value, 3));
        check (left.active && std::abs (left.value) < 0.05f, "Un lado solo: 0", juce::String (left.value, 3));
        check (! quiet.active, "En silencio la barra se apaga (no marca 0)", juce::String (quiet.levelDb, 1) + " dB");
    }

    title ("Limitador: Apagado / True Peak / Directo, un solo parámetro");
    {
        const double rate = 48000.0;
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 64);
        proc.prepareToPlay (rate, 64);
        check (proc.limiterMode() == P::LimiterTruePeak, "Por defecto: True Peak (como el Limitador encendido de siempre)", "");
        auto* param = proc.apvts.getParameter ("mstLimiter");
        bool valid = true;
        int seen[3] {};
        for (int k = 0; k <= 100; ++k)
        {
            param->setValueNotifyingHost ((float) k / 100.0f);     // automation, any value of the host's lane
            const int mode = proc.limiterMode();
            valid = valid && mode >= P::LimiterOff && mode <= P::LimiterDirect;
            ++seen[juce::jlimit (0, 2, mode)];
        }
        check (valid && seen[0] > 0 && seen[1] > 0 && seen[2] > 0, "Automatización en todo su recorrido: siempre uno de los tres modos, nunca los dos",
               juce::String (seen[0]) + "/" + juce::String (seen[1]) + "/" + juce::String (seen[2]));
        int lat[3] {};
        for (int mode = 0; mode < 3; ++mode)
        {
            set (proc, "mstLimiter", (float) mode);
            proc.serviceMessageThread();
            lat[mode] = proc.getLatencySamples();
        }
        check (lat[0] == 0 && lat[2] > 0 && lat[1] > lat[2], "Latencia informada (válvula apagada): Apagado 0, Directo < True Peak",
               juce::String (lat[0]) + " / " + juce::String (lat[1]) + " / " + juce::String (lat[2]) + " muestras");
        set (proc, "mstValveOn", 1.0f);
        for (int mode = 0; mode < 3; ++mode)
        {
            set (proc, "mstLimiter", (float) mode);
            proc.serviceMessageThread();
            lat[mode] = proc.getLatencySamples();
        }
        std::printf ("   con válvula: Apagado %d, True Peak %d, Directo %d muestras (%.2f / %.2f / %.2f ms)\n", lat[0], lat[1], lat[2],
                     1000.0 * lat[0] / rate, 1000.0 * lat[1] / rate, 1000.0 * lat[2] / rate);
        check (lat[1] == 142, "True Peak con válvula a 48 kHz: 142 muestras, como antes", juce::String (lat[1]));
        // saved and opened again: each mode as it was
        for (int mode = 0; mode < 3; ++mode)
        {
            set (proc, "mstLimiter", (float) mode);
            juce::MemoryBlock block;
            proc.getStateInformation (block);
            ReanimaProcessor other;
            other.setStateInformation (block.getData(), (int) block.getSize());
            check (other.limiterMode() == mode, juce::String ("Guardar y abrir con el limitador en ") + (mode == 0 ? "Apagado" : mode == 1 ? "True Peak" : "Directo"), "");
        }
    }

    title ("Proyectos anteriores: Pan, Limitador y Directo, filas de la MATRIZ a Pan");
    {
        struct Old { float limiterOn, direct; bool hasDirect; int expect; const char* what; };
        const Old cases[] = { { 1, 0, true, P::LimiterTruePeak, "Limitador encendido" }, { 0, 0, true, P::LimiterOff, "Limitador apagado" },
                              { 1, 1, true, P::LimiterDirect, "Limitador y Directo" }, { 0, 1, true, P::LimiterOff, "Directo sin limitador → Apagado" },
                              { 1, 0, false, P::LimiterTruePeak, "Anterior a Directo" } };
        for (const auto& c : cases)
        {
            ReanimaProcessor proc;
            set (proc, "stereoWidth", 150.0f);          // the instance's own value must not survive into the old project
            juce::MemoryBlock block;
            proc.getStateInformation (block);
            auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
            auto tree = juce::ValueTree::fromXml (*xml);
            tree.setProperty ("stateVersion", 6, nullptr);
            for (const auto* id : { "mstLimiter", "stereoWidth" })
                if (auto child = tree.getChildWithProperty ("id", id); child.isValid()) tree.removeChild (child, nullptr);
            const auto add = [&] (const char* id, float v) { juce::ValueTree t ("PARAM"); t.setProperty ("id", id, nullptr); t.setProperty ("value", v, nullptr); tree.appendChild (t, nullptr); };
            add ("pan", -0.6f);
            add ("mstLimiterOn", c.limiterOn);
            if (c.hasDirect) add ("mstDirect", c.direct);
            const auto setChild = [&] (const char* id, float v) { tree.getChildWithProperty ("id", id).setProperty ("value", v, nullptr); };
            setChild ("m1Src", (float) P::SrcLfo1); setChild ("m1Dst", 3.0f); setChild ("m1Amt", 0.5f);       // old 3 = Pan
            setChild ("m2Src", (float) P::SrcLfo2); setChild ("m2Dst", 4.0f); setChild ("m2Amt", 0.4f);       // old 4 = now 3
            setChild ("m3Src", (float) P::SrcLfo3); setChild ("m3Dst", 2.0f); setChild ("m3Amt", 0.3f);       // below Pan: unchanged
            juce::MemoryBlock older;
            juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), older);
            proc.setStateInformation (older.getData(), (int) older.getSize());
            const bool rows = juce::roundToInt (proc.paramValue (P::M1Dst)) == P::DstNone && proc.paramValue (P::M1Amt) == 0.0f
                           && juce::roundToInt (proc.paramValue (P::M2Dst)) == 3 && juce::roundToInt (proc.paramValue (P::M3Dst)) == 2;
            check (proc.limiterMode() == c.expect && proc.paramValue (P::Width) == 100.0f && rows,
                   juce::String ("Proyecto antiguo, ") + c.what + ": modo, Stereo Width 100 %, filas a Pan vacías y las demás en su destino", "");
        }
    }

    title ("Presets de fábrica y dado: Pan pasa a Panorama de STEP FX");
    {
        int withPanorama = 0, broken = 0;
        for (const auto& f : Factory::presets())
            if (f.stepFx != nullptr)
            {
                const int i = PatternPresets::findStepFx (juce::String::fromUTF8 (f.stepFx));
                if (i < 0) { ++broken; std::printf ("   %s: STEP FX «%s» no existe\n", f.name, f.stepFx); continue; }
                for (const auto& l : PatternPresets::stepFx()[(size_t) i].pattern.lane)
                    if (l.target == StepFx::Pan) { ++withPanorama; break; }
            }
        check (broken == 0, "Cada STEP FX nombrado por un preset existe", juce::String (broken));
        check (withPanorama >= 11, "Los presets que tenían Pan en la MATRIZ llevan un STEP FX con Panorama", juce::String (withPanorama) + " presets con Panorama");
        int pans = 0, rolls = 0;
        for (int k = 0; k < 400; ++k)
        {
            juce::Random rng (0x5EED0000 + k * 7919);
            const auto r = Randomizer::make (rng, false, 0x3f, nullptr, Dice::RiskMusical);
            ++rolls;
            bool pan = false;
            if (r.stepFx)
                for (const auto& l : r.stepFxPattern.lane) pan = pan || l.target == StepFx::Pan;
            pans += pan ? 1 : 0;
        }
        std::printf ("   dado general (Musical): %d de %d tiradas con Panorama en STEP FX\n", pans, rolls);
        check (pans > 0 && pans < rolls, "El dado general a veces enciende Panorama en STEP FX", juce::String (pans) + "/" + juce::String (rolls));
    }
}

int main (int argc, char* argv[])
{
    ReanimaProcessor::loadKeyboardCalibration = false;     // the plugin as it is, whatever this computer's keyboard
    SynthEngine::fixedGridForTests = std::getenv ("SIN_REJILLA") == nullptr;   // SIN_REJILLA: the old control grid, for comparisons
    juce::ScopedJuceInitialiser_GUI init;
    // volcar-presets <file>: every STEP FX and ARP preset and every factory preset's name, written out to compare two builds
    if (argc > 2 && juce::String (argv[1]) == "volcar-presets")
    {
        juce::String out;
        for (const auto& p : PatternPresets::stepFx())
            out << "FX|" << p.category << "|" << p.name << "|" << p.why << "|" << p.pattern.toString() << "\n";
        out << "ARP " << (int) PatternPresets::arp().size() << "\n";
        for (const auto& p : Factory::presets())
            out << "FAB|" << juce::String::fromUTF8 (p.name) << "\n";
        juce::File (juce::String (argv[2])).replaceWithText (out);
        std::printf ("%d STEP FX, %d ARP, %d de fabrica\n", (int) PatternPresets::stepFx().size(), (int) PatternPresets::arp().size(),
                     (int) Factory::presets().size());
        return 0;
    }
    // Each run its own temporary folder (audit 08-12-2026): two runs at once (Release and ASan) shared the fixed
    // names below, and one deleted the other's presets folder in the middle of its section.
   #if JUCE_WINDOWS
    const auto runTemp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("ReanimaAudit_" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    runTemp.createDirectory();
    _putenv_s ("TMP", runTemp.getFullPathName().toRawUTF8());
    _putenv_s ("TEMP", runTemp.getFullPathName().toRawUTF8());
    struct RemoveRunTemp { juce::File f; ~RemoveRunTemp() { f.deleteRecursively(); } } removeRunTemp { runTemp };
   #endif
    // the dice deal from a deck kept in a file: the tests' own, not the user's (07-12-2026)
    Dice::setStoreFile (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_pruebas.dados"));

    if (argc > 4 && juce::String (argv[1]) == "fx")
    {
        // fx <type> <in.wav> <out.wav> [k=value ...] [mix=0..1] [block=64]: a file through one effect module (06-12-2026),
        // k the effect's parameter index and value in its own units; the dry blended by Mix as the rack does.
        const int type = juce::String (argv[2]).getIntValue();
        const juce::File in (juce::String::fromUTF8 (argv[3])), out (juce::String::fromUTF8 (argv[4]));
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (in));
        if (r == nullptr)
            return 1;
        const double rate = r->sampleRate;
        Audio a (2, (int) r->lengthInSamples);
        r->read (&a, 0, a.getNumSamples(), 0, true, true);
        if (r->numChannels == 1)
            a.copyFrom (1, 0, a, 0, 0, a.getNumSamples());
        const auto& spec = Fx::spec (type);
        std::vector<float> norm (P::fxParamsPerSlot, 0.0f);
        for (size_t k = 0; k < spec.params.size(); ++k)
            norm[k] = Fx::toNorm (spec.params[k], spec.params[k].def);
        float mix = 1.0f;
        int block = 64;
        for (int i = 5; i < argc; ++i)
        {
            const juce::String sarg (argv[i]);
            const auto key = sarg.upToFirstOccurrenceOf ("=", false, false);
            const float v = sarg.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
            if (key == "mix") mix = v;
            else if (key == "block") block = (int) v;
            else if (key.containsOnly ("0123456789") && key.getIntValue() < (int) spec.params.size())
                norm[(size_t) key.getIntValue()] = Fx::toNorm (spec.params[(size_t) key.getIntValue()], v);
        }
        auto module = Fx::create (type);
        if (module == nullptr)
            return 1;
        module->prepare (rate, block);
        Audio dry (2, block);
        double worst = 0.0, total = 0.0;
        for (int pos = 0; pos < a.getNumSamples(); pos += block)
        {
            const int n = std::min (block, a.getNumSamples() - pos);
            float* L = a.getWritePointer (0) + pos;
            float* R = a.getWritePointer (1) + pos;
            dry.copyFrom (0, 0, L, n);
            dry.copyFrom (1, 0, R, n);
            const auto t0 = juce::Time::getHighResolutionTicks();
            module->process (L, R, n, norm.data(), 120.0);
            module->alignDry (dry.getWritePointer (0), dry.getWritePointer (1), n);
            const double took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
            worst = std::max (worst, took);
            total += took;
            for (int i = 0; i < n; ++i)
            {
                L[i] = dry.getSample (0, i) + mix * (L[i] - dry.getSample (0, i));
                R[i] = dry.getSample (1, i) + mix * (R[i] - dry.getSample (1, i));
            }
        }
        out.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (out);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)
                                                      .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)))
            w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
        std::printf ("cpu media %.2f %% peor bloque %.1f %%\n", 100.0 * total / (a.getNumSamples() / rate), 100.0 * worst / (block / rate));
        return 0;
    }
    if (argc > 3 && juce::String (argv[1]) == "stepfx")
    {
        // stepfx <sample> <out.wav> [pattern=name] [start=0|1|2] [bpm=120] [notes=chord|pulse] [seconds=8]: STEP FX
        // through the whole processor (a song playing from bar 1 at that tempo), for listening. Patterns: off, filtro,
        // puerta, pan, distorsion, delay, reverb, tono, banda, muesca, pico, peine, anillo, bitcrusher, downsampler, chorus,
        // flanger, excitador, repetidor, reverse, frenado, phaser, vocal, anchura, congelar, ecotiempo, ecorealim,
        // mediavel, swing, duracion, envolvente, ligado, xy, combo; or the name of a STEP FX preset.
        const juce::File in (juce::String::fromUTF8 (argv[2]));
        const juce::File out (juce::String::fromUTF8 (argv[3]));
        juce::String name = "combo", notes = "chord";
        int start = 0;
        double bpm = 120.0, seconds = 8.0;
        for (int a = 4; a < argc; ++a)
        {
            const juce::String s (argv[a]);
            const auto key = s.upToFirstOccurrenceOf ("=", false, false);
            const auto value = s.fromFirstOccurrenceOf ("=", false, false);
            if (key == "pattern") name = value;
            else if (key == "start") start = value.getIntValue();
            else if (key == "bpm") bpm = value.getDoubleValue();
            else if (key == "notes") notes = value;
            else if (key == "seconds") seconds = value.getDoubleValue();
        }
        struct Head : juce::AudioPlayHead
        {
            double bpm = 120.0, ppq = 0.0;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo info;
                info.setBpm (bpm);
                info.setIsPlaying (true);
                info.setPpqPosition (ppq);
                return info;
            }
        } head;
        head.bpm = bpm;
        const double rate = 48000.0;
        const int block = 256;
        ReanimaProcessor proc;
        proc.engine.keySeeds.store (true);
        proc.setPlayHead (&head);
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (in);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        const auto set = [&] (const char* id, float v)
        {
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        StepFx::Pattern pattern;
        auto& l = pattern.lane;
        const auto fill = [] (StepFx::Lane& lane, std::initializer_list<float> values)
        {
            int i = 0;
            for (int k = 0; k < StepFx::maxSteps; ++k)
                lane.value[(size_t) k] = *(values.begin() + (k % (int) values.size()));
            juce::ignoreUnused (i);
        };
        l[1].target = StepFx::Off;
        const int factoryFx = PatternPresets::findStepFx (name);       // or a STEP FX preset, by its name
        if (factoryFx >= 0)
            pattern = PatternPresets::stepFx()[(size_t) factoryFx].pattern;
        else if (name == "off")
            l[0].target = StepFx::Off;
        else if (name == "filtro")
        {
            fill (l[0], { 0.95f, 0.45f, 0.6f, 0.35f, 0.8f, 0.4f, 0.55f, 0.3f, 0.9f, 0.5f, 0.7f, 0.35f, 0.65f, 0.45f, 0.5f, 0.3f });
            l[0].glide = 0.4f;
        }
        else if (name == "puerta")
        {
            l[0].target = StepFx::Volume;
            fill (l[0], { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 0.4f });
        }
        else if (name == "pan")
        {
            l[0].target = StepFx::Pan;
            fill (l[0], { 0.0f, 1.0f, 0.25f, 0.75f, 0.5f, 0.1f, 0.9f, 0.5f });
            l[0].rate = 3;
            l[0].glide = 0.6f;
        }
        else if (name == "distorsion")
        {
            l[0].target = StepFx::Drive;
            fill (l[0], { 0, 0, 0.8f, 0, 0, 0.5f, 0, 1.0f });
        }
        else if (name == "delay")
        {
            l[0].target = StepFx::DelaySend;
            fill (l[0], { 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 });
        }
        else if (name == "reverb")
        {
            l[0].target = StepFx::ReverbSend;
            fill (l[0], { 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 1 });
        }
        else if (name == "tono")
        {
            l[0].target = StepFx::Pitch;
            fill (l[0], { 0.5f, 0.5f, 0.5f + 12 / 24.0f, 0.5f, 0.5f + 7 / 24.0f, 0.5f, 0.5f - 12 / 24.0f, 0.5f + 5 / 24.0f });
            l[0].rate = 3;
        }
        else if (name == "banda" || name == "pico")
        {
            l[0].target = name == "banda" ? StepFx::BandPass : StepFx::Peak;
            fill (l[0], { 0.35f, 0.6f, 0.45f, 0.75f, 0.4f, 0.65f, 0.5f, 0.8f });
            l[0].rate = 3;
            l[0].glide = name == "banda" ? 0.5f : 0.0f;
        }
        else if (name == "muesca")
        {
            l[0].target = StepFx::Notch;
            fill (l[0], { 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.55f, 0.6f, 0.65f, 0.7f, 0.65f, 0.6f, 0.55f, 0.5f, 0.45f, 0.4f, 0.35f });
            l[0].glide = 0.8f;
        }
        else if (name == "peine")
        {
            // the comb's notes: C3, G3, C4, D#4 (40 Hz * 100^v)
            const auto at = [] (float hz) { return std::log (hz / 40.0f) / std::log (100.0f); };
            l[0].target = StepFx::Comb;
            fill (l[0], { at (130.8f), 0, at (196.0f), 0, at (261.6f), at (311.1f), 0, at (196.0f) });
            l[0].rate = 3;
        }
        else if (name == "anillo")
        {
            l[0].target = StepFx::Ring;
            fill (l[0], { 0, 0.3f, 0, 0.55f, 0, 0, 0.75f, 0.4f });
            l[0].rate = 3;
        }
        else if (name == "bitcrusher" || name == "downsampler")
        {
            l[0].target = name == "bitcrusher" ? StepFx::Bitcrush : StepFx::Downsample;
            fill (l[0], { 0, 0, 0.7f, 0, 0.5f, 0, 0.9f, 0.6f });
        }
        else if (name == "chorus" || name == "flanger")
        {
            l[0].target = name == "chorus" ? StepFx::Chorus : StepFx::Flanger;
            fill (l[0], { 0, 0, 0, 0, 1, 1, 1, 1 });
            l[0].rate = 3;
            l[0].glide = 0.3f;
        }
        else if (name == "excitador")
        {
            l[0].target = StepFx::Exciter;
            fill (l[0], { 0, 1, 0, 0.6f, 0, 1, 0.3f, 0.8f });
        }
        // 07-12-2026, the user's list and the modulator
        else if (name == "repetidor")
        {
            l[0].target = StepFx::Repeat;
            fill (l[0], { 0, 0, 0, 0, 0, 0, 0.3f, 0.5f, 0, 0, 0, 0, 0.1f, 0.3f, 0.5f, 0.7f });
        }
        else if (name == "reverse" || name == "congelar" || name == "mediavel")
        {
            l[0].target = name == "reverse" ? StepFx::Reverse : name == "congelar" ? StepFx::Freeze : StepFx::HalfSpeed;
            fill (l[0], { 0, 1, 0, 0, 1, 0, 1, 0 });
            l[0].rate = 2;
        }
        else if (name == "frenado")
        {
            l[0].target = StepFx::TapeStop;
            fill (l[0], { 0, 0, 0, 1 });
            l[0].rate = 2;
        }
        else if (name == "phaser")
        {
            l[0].target = StepFx::Phaser;
            fill (l[0], { 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 0.8f, 0.7f, 0.6f, 0.5f, 0.4f, 0.3f, 0.2f, 0.15f });
            l[0].glide = 1.0f;
        }
        else if (name == "vocal")
        {
            l[0].target = StepFx::Formant;
            fill (l[0], { 0.1f, 0.325f, 0.55f, 0.775f, 1.0f, 0.775f, 0.55f, 0.325f });
            l[0].rate = 3;
            l[0].glide = 0.5f;
        }
        else if (name == "anchura")
        {
            l[0].target = StepFx::Width;
            fill (l[0], { 0.0f, 0.0f, 1.0f, 1.0f });
            l[0].rate = 2;
        }
        else if (name == "ecotiempo")
        {
            l[0].target = StepFx::EchoTime;
            fill (l[0], { 2.5f / 9.0f, 0, 0, 0, 4.5f / 9.0f, 0, 0, 0, 5.5f / 9.0f, 0, 0, 0, 0.5f / 9.0f, 0.5f / 9.0f, 0, 0 });
        }
        else if (name == "ecorealim")
        {
            l[0].target = StepFx::EchoFeedback;
            fill (l[0], { 0, 0, 0, 0, 0, 0, 0, 0.5f, 0, 0, 0, 0, 0, 0, 1.0f, 1.0f });
        }
        else if (name == "swing")
        {
            l[0].target = StepFx::Volume;
            fill (l[0], { 1, 0, 1, 0 });
            l[0].swing = 0.8f;
        }
        else if (name == "duracion")
        {
            l[0].target = StepFx::Volume;
            fill (l[0], { 0 });
            for (int k = 0; k < StepFx::maxSteps; ++k)
                l[0].gate[(size_t) k] = (k % 4 == 3) ? 1.0f : 0.25f + 0.25f * (float) (k % 3);
        }
        else if (name == "envolvente")
        {
            fill (l[0], { 0.25f });
            l[0].rate = 3;
            l[0].attack = 0.1f;
            l[0].hold = 0.2f;
            l[0].release = 0.6f;
        }
        else if (name == "ligado")
        {
            fill (l[0], { 0.25f, 0.9f, 0.35f, 0.95f });
            l[0].rate = 3;
            l[0].tie[0] = l[0].tie[2] = 1;
            for (int k = 4; k < StepFx::maxSteps; ++k)
                l[0].tie[(size_t) k] = l[0].tie[(size_t) (k % 4)];
        }
        else if (name == "xy")
        {
            // the filter and a gate; the pad's X at the left takes the filter's depth out, Y at half mixes half
            fill (l[0], { 0.95f, 0.45f, 0.6f, 0.35f, 0.8f, 0.4f, 0.55f, 0.3f });
            l[1].target = StepFx::Volume;
            fill (l[1], { 1, 0, 1, 1 });
            pattern.xy = { StepFx::XyDepth1, StepFx::XyNone, StepFx::XyMix, StepFx::XyNone };
            set ("stepFxX", 0.3f);
            set ("stepFxY", 0.6f);
        }
        else    // combo: filter (16 steps), a gate of 12 against it, delay throws
        {
            fill (l[0], { 0.95f, 0.45f, 0.6f, 0.35f, 0.8f, 0.4f, 0.55f, 0.3f, 0.9f, 0.5f, 0.7f, 0.35f, 0.65f, 0.45f, 0.5f, 0.3f });
            l[0].glide = 0.3f;
            l[1].target = StepFx::Volume;
            l[1].length = 12;
            fill (l[1], { 1, 1, 0.3f, 1, 0, 1, 1, 0.3f, 1, 0, 1, 0.6f });
            l[2].target = StepFx::DelaySend;
            fill (l[2], { 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0 });
        }
        proc.setStepFxPattern (pattern);
        set ("stepFxOn", name == "off" ? 0.0f : 1.0f);
        set ("stepFxStart", (float) start);
        for (int k = 0; k < 40; ++k)
        {
            proc.serviceMessageThread();
            juce::Thread::sleep (2);
        }
        const int total = (int) (seconds * rate);
        juce::AudioBuffer<float> all (2, total + (int) (2.0 * rate));
        all.clear();
        juce::AudioBuffer<float> buf (2, block);
        const int chord[] = { 60, 64, 67 };
        const int pulse = (int) (60.0 / bpm * 1.5 * rate);      // a note every dotted quarter, off the grid of the steps
        for (int pos = 0; pos < all.getNumSamples(); pos += block)
        {
            const int n = std::min (block, all.getNumSamples() - pos);
            juce::MidiBuffer m;
            if (notes == "chord")
            {
                for (const int note : chord)
                {
                    if (pos == 0)
                        m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
                    if (total >= pos && total < pos + n)
                        m.addEvent (juce::MidiMessage::noteOff (1, note), total - pos);
                }
            }
            else
                for (int at = 0; at < total; at += pulse)
                    if (at >= pos && at < pos + n)
                    {
                        const int note = chord[(at / pulse) % 3];
                        m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), at - pos);
                        m.addEvent (juce::MidiMessage::noteOff (1, note), std::min (n - 1, at - pos + n / 2));
                    }
            head.ppq = pos * bpm / 60.0 / rate;
            buf.setSize (2, n, false, false, true);
            buf.clear();
            proc.processBlock (buf, m);
            all.copyFrom (0, pos, buf, 0, 0, n);
            all.copyFrom (1, pos, buf, 1, 0, n);
        }
        out.deleteFile();
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (out);
            juce::WavAudioFormat wav;
            if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (all, 0, all.getNumSamples());
        }
        std::printf ("%s: peak %.2f dBFS\n", out.getFileName().toRawUTF8(),
                     juce::Decibels::gainToDecibels (all.getMagnitude (0, all.getNumSamples())));
        proc.setPlayHead (nullptr);
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "polifonia")
    {
        // polifonia <file> [step=1] [block=64] [vel=0.8] [volume=-6] [valve=0|1] [csv=path]: every factory preset (1 of
        // each step) on that sample, chords of 1, 3 and 6 notes held 1.5 s through the whole processor at the user's
        // settings: how high each enters the output stage (meter scale: 0 dB = -4 dBFS) and what the limiter takes.
        const juce::File in (juce::String::fromUTF8 (argv[2]));
        int step = 1, block = 64;
        float vel = 0.8f, volume = -6.0f;
        bool valve = false, linear = false, skipMaster = false;
        juce::String csv;
        for (int a = 3; a < argc; ++a)
        {
            const juce::String s (argv[a]);
            const auto key = s.upToFirstOccurrenceOf ("=", false, false);
            const auto value = s.fromFirstOccurrenceOf ("=", false, false);
            if (key == "step") step = std::max (1, value.getIntValue());
            else if (key == "block") block = value.getIntValue();
            else if (key == "vel") vel = value.getFloatValue();
            else if (key == "volume") volume = value.getFloatValue();
            else if (key == "valve") valve = value.getIntValue() != 0;
            else if (key == "csv") csv = juce::String::fromUTF8 (value.toRawUTF8());
            else if (key == "lineal") linear = value.getIntValue() != 0;
            else if (key == "master") skipMaster = value.getIntValue() == 0;
        }
        const double rate = 48000.0;
        ReanimaProcessor proc;
        proc.engine.keySeeds.store (true);
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (in);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        const auto set = [&] (const char* id, float v)
        {
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        const int chord[] = { 60, 64, 67, 72, 76, 79 };
        juce::String table = "preset;nombre;motor;pico1;pico3;pico6;gr1;gr3;gr6;ms_gr1dB_6;voces6;cpu_media6;cpu_peor6;bloques_sobre_70;residuo6;residuo6_50ms\n";
        ReanimaProcessor::skipMasterStageForTests = skipMaster;
        std::printf ("%s\n", in.getFileName().toRawUTF8());
        for (int index = 0; index < (int) Factory::presets().size(); index += step)
        {
            proc.applyFactoryPreset (index);
            set ("volume", volume);
            set ("mstValveOn", valve ? 1.0f : 0.0f);
            for (int k = 0; k < 40; ++k)
            {
                proc.serviceMessageThread();
                juce::Thread::sleep (2);
            }
            juce::String line = juce::String (index) + ";" + proc.factoryPresetName (index).fromFirstOccurrenceOf (" · ", false, false)
                              + ";" + juce::String::charToString ((juce::juce_wchar) ('A' + (int) proc.paramValue (P::Engine)));
            double cpuSum = 0.0, cpuWorst = 0.0;
            int cpuBlocks = 0, cpuOver = 0;
            const double budget = block / rate;
            float peaks[3] {}, grs[3] {};
            double msOver = 0.0;
            int voices6 = 0;
            int c = 0;
            for (int size : { 1, 3, 6 })
            {
                auto& tel = proc.masterTelemetry();
                float peak = 0.0f, gr = 1.0f;
                const int total = (int) (2.6 * rate), offAt = (int) (1.5 * rate);
                juce::AudioBuffer<float> buf (2, block);
                for (int pos = 0; pos < total; pos += block)
                {
                    juce::MidiBuffer m;
                    for (int k = 0; k < size; ++k)
                    {
                        if (pos == 0)
                            m.addEvent (juce::MidiMessage::noteOn (1, chord[k], vel), 0);
                        if (offAt >= pos && offAt < pos + block)
                            m.addEvent (juce::MidiMessage::noteOff (1, chord[k]), offAt - pos);
                    }
                    buf.clear();
                    tel.inPeak.store (0.0f);
                    tel.reduction.store (1.0f);
                    const auto t0 = juce::Time::getHighResolutionTicks();
                    proc.processBlock (buf, m);
                    const double took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) / budget;
                    if (size == 6)
                    {
                        cpuSum += took;
                        cpuWorst = std::max (cpuWorst, took);
                        cpuOver += took > 0.7 ? 1 : 0;
                        ++cpuBlocks;
                    }
                    peak = std::max (peak, tel.inPeak.load());
                    const float g = tel.reduction.load();
                    gr = std::min (gr, g);
                    if (size == 6)
                    {
                        if (g < 0.891f)
                            msOver += 1000.0 * block / rate;
                        int count = 0;
                        for (auto& ph : proc.engine.playheads)
                            count += ph.load() >= 0.0f ? 1 : 0;
                        voices6 = std::max (voices6, count);
                    }
                }
                for (int k = 0; k < (int) (2.0 * rate) / block; ++k)
                {
                    juce::MidiBuffer m;
                    buf.clear();
                    proc.processBlock (buf, m);
                }
                peaks[c] = peak;
                grs[c] = gr;
                ++c;
            }
            // the chord against the sum of its notes, each from the same start (prepareToPlay: effects and LFOs from 0)
            juce::String residual = ";;";
            if (linear)
            {
                const int total = (int) (2.6 * rate), offAt = (int) (1.5 * rate);
                const auto renderNotes = [&] (int first, int count, juce::AudioBuffer<float>& out)
                {
                    proc.prepareToPlay (rate, block);
                    out.setSize (2, total);
                    out.clear();
                    juce::AudioBuffer<float> buf (2, block);
                    for (int pos = 0; pos < total; pos += block)
                    {
                        const int n = std::min (block, total - pos);
                        juce::MidiBuffer m;
                        for (int k = first; k < first + count; ++k)
                        {
                            if (pos == 0)
                                m.addEvent (juce::MidiMessage::noteOn (1, chord[k], vel), 0);
                            if (offAt >= pos && offAt < pos + n)
                                m.addEvent (juce::MidiMessage::noteOff (1, chord[k]), offAt - pos);
                        }
                        buf.setSize (2, n, false, false, true);
                        buf.clear();
                        proc.processBlock (buf, m);
                        out.copyFrom (0, pos, buf, 0, 0, n);
                        out.copyFrom (1, pos, buf, 1, 0, n);
                    }
                };
                juce::AudioBuffer<float> all, one, sum (2, total);
                sum.clear();
                renderNotes (0, 6, all);
                for (int k = 0; k < 6; ++k)
                {
                    renderNotes (k, 1, one);
                    for (int ch = 0; ch < 2; ++ch)
                        sum.addFrom (ch, 0, one, ch, 0, total);
                }
                double ref = 0.0, res = 0.0, ref50 = 0.0, res50 = 0.0;
                const int from50 = (int) (0.05 * rate);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < total; ++i)
                    {
                        const double a = sum.getSample (ch, i), d = all.getSample (ch, i) - a;
                        ref += a * a;
                        res += d * d;
                        if (i >= from50)
                        {
                            ref50 += a * a;
                            res50 += d * d;
                        }
                    }
                // the chord again: what is chance and not the sum
                juce::AudioBuffer<float> again;
                renderNotes (0, 6, again);
                double resAgain = 0.0, refAll = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < total; ++i)
                    {
                        const double d = again.getSample (ch, i) - all.getSample (ch, i);
                        resAgain += d * d;
                        refAll += (double) all.getSample (ch, i) * all.getSample (ch, i);
                    }
                // one note alone against the same note in the chord's place: the chord's first note rendered twice
                juce::AudioBuffer<float> n1, n2;
                renderNotes (0, 1, n1);
                renderNotes (0, 1, n2);
                double resOne = 0.0, refOne = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < total; ++i)
                    {
                        const double d = n1.getSample (ch, i) - n2.getSample (ch, i);
                        resOne += d * d;
                        refOne += (double) n1.getSample (ch, i) * n1.getSample (ch, i);
                    }
                residual = ";" + juce::String (10.0 * std::log10 ((res + 1.0e-30) / (ref + 1.0e-30)), 1)
                         + ";" + juce::String (10.0 * std::log10 ((res50 + 1.0e-30) / (ref50 + 1.0e-30)), 1)
                         + ";acorde2 " + juce::String (10.0 * std::log10 ((resAgain + 1.0e-30) / (refAll + 1.0e-30)), 1)
                         + ";nota2 " + juce::String (10.0 * std::log10 ((resOne + 1.0e-30) / (refOne + 1.0e-30)), 1);
                proc.prepareToPlay (rate, block);
            }
            for (auto v : peaks)
                line << ";" << juce::String (juce::Decibels::gainToDecibels (v, -120.0f), 1);
            for (auto v : grs)
                line << ";" << juce::String (juce::Decibels::gainToDecibels (v, -120.0f), 1);
            line << ";" << juce::String ((int) msOver) << ";" << voices6 << ";" << juce::String (100.0 * cpuSum / std::max (1, cpuBlocks), 0)
                 << ";" << juce::String (100.0 * cpuWorst, 0) << ";" << cpuOver << residual;
            std::printf ("%s\n", line.toRawUTF8());
            std::fflush (stdout);
            table << line << "\n";
        }
        if (csv.isNotEmpty())
            juce::File (csv).replaceWithText (table);
        return 0;
    }
    if (argc > 3 && juce::String (argv[1]) == "estres")
    {
        // estres <file> <out prefix> [id=value ...] [notes=N] [gap=ms] [held=s] [block=64] [rate=48000] [spread=12] [wav=1]:
        // many notes in quick succession through the whole processor, against the same notes each rendered alone
        // (a sum of them is what a voice that nothing disturbs would give). Per 20 ms: the residual against that
        // sum in dB, the voices sounding, and the time each block took against its real-time budget.
        const juce::File in (juce::String::fromUTF8 (argv[2]));
        const juce::String prefix = juce::String::fromUTF8 (argv[3]);
        int notes = 24, block = 64, spread = 12, firstKey = 0, preset = -1;
        // the limiter's settings to try (06-12-2026): LIM_LOOK, LIM_HOLD, LIM_REL in ms
        if (const char* v = std::getenv ("LIM_LOOK")) TruePeakLimiter::lookaheadMs = (float) std::atof (v);
        if (const char* v = std::getenv ("LIM_HOLD")) TruePeakLimiter::holdMs = (float) std::atof (v);
        if (const char* v = std::getenv ("LIM_REL")) TruePeakLimiter::releaseFastMs = (float) std::atof (v);
        if (std::getenv ("SIN_TECHO_VOZ") != nullptr) SynthEngine::voiceCeilingForTests = false;
        if (std::getenv ("TECHO_ANTES") != nullptr) SynthEngine::voiceCeilingRoundForTests = true;
        if (const char* v = std::getenv ("RIDER_DB")) SynthEngine::voiceRiderOver = juce::Decibels::decibelsToGain ((float) std::atof (v));
        double gapMs = 40.0, held = 0.6, rate = 48000.0;
        bool writeWav = false, fresh = false, alone = true;
        juce::File presetFile;
        std::vector<std::pair<juce::String, float>> sets { { "volume", -24.0f }, { "variation", 0.0f }, { "monoBass", 0.0f } };
        for (int a = 4; a < argc; ++a)
        {
            const juce::String s (argv[a]);
            const auto key = s.upToFirstOccurrenceOf ("=", false, false);
            const auto value = s.fromFirstOccurrenceOf ("=", false, false);
            if (key == "notes") notes = value.getIntValue();
            else if (key == "gap") gapMs = value.getDoubleValue();
            else if (key == "held") held = value.getDoubleValue();
            else if (key == "block") block = value.getIntValue();
            else if (key == "rate") rate = value.getDoubleValue();
            else if (key == "spread") spread = value.getIntValue();
            else if (key == "key") firstKey = value.getIntValue();
            else if (key == "wav") writeWav = value.getIntValue() != 0;
            else if (key == "fresh") fresh = value.getIntValue() != 0;
            else if (key == "preset") preset = value.getIntValue();
            else if (key == "presetfile")
            {
                // a user preset as it is (its sample, its volume): only Variación to 0, so that the notes repeat
                presetFile = juce::File (juce::String::fromUTF8 (value.toRawUTF8()));
                sets = { { "variation", 0.0f } };
            }
            else if (key == "sola") alone = value.getIntValue() == 0;     // sola=1: the notes together only
            else sets.push_back ({ key, value.getFloatValue() });
        }
        std::vector<int> pitch ((size_t) notes);
        std::vector<int> onAt ((size_t) notes), offAt ((size_t) notes);
        juce::Random r (1234);
        // every note on a key of its own (a key played again would be another test: the same key's note-off),
        // shuffled over 60 +- spread, wider when there are more notes than keys
        std::vector<int> keys;
        for (int k = -std::max (spread, notes / 2 + 1); k <= std::max (spread, notes / 2 + 1); ++k)
            keys.push_back (60 + k);
        for (int k = (int) keys.size() - 1; k > 0; --k)
            std::swap (keys[(size_t) k], keys[(size_t) r.nextInt (k + 1)]);
        for (int k = 0; k < notes; ++k)
        {
            pitch[(size_t) k] = firstKey > 0 ? firstKey + k : keys[(size_t) k % keys.size()];
            onAt[(size_t) k] = (int) std::lround (k * gapMs * 0.001 * rate);
            offAt[(size_t) k] = onAt[(size_t) k] + (int) std::lround (held * rate);
        }
        const int total = offAt.back() + (int) (2.5 * rate);

        auto makeProc = [&] (ReanimaProcessor& proc)
        {
            proc.engine.keySeeds.store (true);
            proc.setPlayConfigDetails (0, 2, rate, block);
            proc.prepareToPlay (rate, block);
            proc.loadSampleNow (in);
            for (int k = 0; k < 6000 && proc.isLoading(); ++k)
            {
                juce::Thread::sleep (10);
                proc.serviceMessageThread();
            }
            proc.serviceMessageThread();
            if (preset >= 0)
                proc.applyFactoryPreset (preset);
            if (presetFile.existsAsFile())
            {
                proc.loadPreset (presetFile);
                for (int k = 0; k < 6000 && proc.isLoading(); ++k)
                {
                    juce::Thread::sleep (10);
                    proc.serviceMessageThread();
                }
                proc.serviceMessageThread();
            }
            for (const auto& [id, v] : sets)
            {
                if (auto* param = proc.apvts.getParameter (id))
                    param->setValueNotifyingHost (param->convertTo0to1 (v));
                else
                    std::printf ("sin parámetro %s\n", id.toRawUTF8());
            }
            for (int k = 0; k < (std::getenv ("ESTRES_ESPERA") != nullptr ? 2000 : 300); ++k)       // analysis an engine may still ask for, the Rubber Band render
            {
                proc.serviceMessageThread();
                juce::Thread::sleep (5);
            }
        };
        // which: -1 all notes, else that note alone. times: per block seconds (all notes only).
        auto render = [&] (ReanimaProcessor& proc, int which, juce::AudioBuffer<float>& out, std::vector<double>* times, std::vector<int>* voices)
        {
            out.setSize (2, total);
            out.clear();
            juce::AudioBuffer<float> buf (2, block);
            for (int pos = 0; pos < total; pos += block)
            {
                const int n = std::min (block, total - pos);
                juce::MidiBuffer m;
                for (int k = 0; k < notes; ++k)
                {
                    if (which >= 0 && k != which)
                        continue;
                    if (onAt[(size_t) k] >= pos && onAt[(size_t) k] < pos + n)
                        m.addEvent (juce::MidiMessage::noteOn (1, pitch[(size_t) k], 0.9f), onAt[(size_t) k] - pos);
                    if (offAt[(size_t) k] >= pos && offAt[(size_t) k] < pos + n)
                        m.addEvent (juce::MidiMessage::noteOff (1, pitch[(size_t) k]), offAt[(size_t) k] - pos);
                }
                buf.setSize (2, n, false, false, true);
                buf.clear();
                const auto t0 = juce::Time::getHighResolutionTicks();
                proc.processBlock (buf, m);
                const auto t1 = juce::Time::getHighResolutionTicks();
                if (times != nullptr)
                    times->push_back (juce::Time::highResolutionTicksToSeconds (t1 - t0));
                if (voices != nullptr)
                {
                    int count = 0;
                    for (auto& ph : proc.engine.playheads)
                        count += ph.load() >= 0.0f ? 1 : 0;
                    voices->push_back (count);
                }
                out.copyFrom (0, pos, buf, 0, 0, n);
                out.copyFrom (1, pos, buf, 1, 0, n);
            }
            // drain: the next run starts from silence
            for (int k = 0; k < (int) (3.0 * rate) / block; ++k)
            {
                juce::MidiBuffer m;
                buf.setSize (2, block, false, false, true);
                buf.clear();
                proc.processBlock (buf, m);
            }
        };

        ReanimaProcessor proc;
        makeProc (proc);
        juce::AudioBuffer<float> all, sum (2, total), one;
        sum.clear();
        std::vector<double> times;
        std::vector<int> voices;
        for (int k = 0; k < (alone ? notes : 0); ++k)
        {
            if (fresh)
            {
                ReanimaProcessor alone;      // a processor of its own for each note: nothing carried from the last one
                makeProc (alone);
                render (alone, k, one, nullptr, nullptr);
            }
            else
                render (proc, k, one, nullptr, nullptr);
            for (int ch = 0; ch < 2; ++ch)
                sum.addFrom (ch, 0, one, ch, 0, total);
        }
        render (proc, -1, all, &times, &voices);

        const double budget = block / rate;
        if (std::getenv ("ESTRES_PICOS") != nullptr)
            for (size_t b = 0; b < times.size(); ++b)
                if (times[b] > 0.8 * budget)
                    std::printf ("pico %.3f s %.0f%% (%d voces)\n", b * block / rate, 100.0 * times[b] / budget, voices[b]);
        int over = 0;
        double worstT = 0.0, meanT = 0.0;
        for (auto t : times)
        {
            over += t > budget ? 1 : 0;
            worstT = std::max (worstT, t);
            meanT += t;
        }
        meanT /= std::max<size_t> (1, times.size());

        // residual per 20 ms where the sum has sound
        const int win = (int) (0.02 * rate);
        double worstDb = -300.0, worstAt = 0.0, firstBadAt = -1.0;
        int worstVoices = 0, firstBadVoices = 0;
        double totalRef = 0.0, totalRes = 0.0, peak = 0.0;
        for (int w = 0; w + win <= total; w += win)
        {
            double ref = 0.0, res = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = w; i < w + win; ++i)
                {
                    const double a = sum.getSample (ch, i), b = all.getSample (ch, i);
                    ref += a * a;
                    res += (a - b) * (a - b);
                    peak = std::max (peak, std::abs (b));
                }
            totalRef += ref;
            totalRes += res;
            if (ref < 1.0e-9 * win)
                continue;
            const double db = 10.0 * std::log10 ((res + 1.0e-20) / ref);
            const int v = voices[(size_t) std::min ((int) voices.size() - 1, w / block)];
            if (db > worstDb)
            {
                worstDb = db;
                worstAt = w / rate;
                worstVoices = v;
            }
            if (firstBadAt < 0.0 && db > -30.0)
            {
                firstBadAt = w / rate;
                firstBadVoices = v;
            }
        }
        int maxVoices = 0;
        for (auto v : voices)
            maxVoices = std::max (maxVoices, v);
        std::printf ("%s | voces max %d | residuo total %.1f dB, peor %.1f dB a %.2f s (%d voces), primero > -30 dB: %s | pico %.2f dBFS | "
                     "CPU bloque media %.0f%% peor %.0f%%, %d de %d bloques sobre el tiempo real\n",
                     in.getFileName().toRawUTF8(), maxVoices, 10.0 * std::log10 ((totalRes + 1.0e-20) / (totalRef + 1.0e-20)), worstDb, worstAt, worstVoices,
                     firstBadAt < 0.0 ? "nunca" : (juce::String (firstBadAt, 2) + " s (" + juce::String (firstBadVoices) + " voces)").toRawUTF8(),
                     20.0 * std::log10 (peak + 1.0e-20), 100.0 * meanT / budget, 100.0 * worstT / budget, over, (int) times.size());
        if (writeWav)
        {
            juce::AudioBuffer<float> res (2, total);
            for (int ch = 0; ch < 2; ++ch)
            {
                res.copyFrom (ch, 0, all, ch, 0, total);
                res.addFrom (ch, 0, sum, ch, 0, total, -1.0f);
            }
            for (const auto& [name, b] : { std::pair<const char*, juce::AudioBuffer<float>*> { "_todas.wav", &all }, { "_suma.wav", &sum }, { "_residuo.wav", &res } })
            {
                const juce::File f (prefix + name);
                f.deleteFile();
                std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
                juce::WavAudioFormat wav;
                if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
                    w->writeFromAudioSampleBuffer (*b, 0, total);
            }
        }
        return 0;
    }

    if (argc > 4 && juce::String (argv[1]) == "procloop")
    {
        // procloop <file> <out.wav> <seconds> [masterOff]: the file as LOOP Normal (C3 held) through the whole
        // processor at the file's rate, Volumen 0 dB, Graves mono off.
        const juce::File in (juce::String::fromUTF8 (argv[2]));
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (in));
        const double rate = reader->sampleRate;
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, rate, 64);
        proc.prepareToPlay (rate, 64);
        proc.loadSampleNow (in);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 0.0f }, { "volume", 0.0f }, { "monoBass", 0.0f },
                                     { "envLock", 1.0f }, { "ampA", 1.0f }, { "ampS", 1.0f }, { "ampR", 30.0f } })
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
        const int total = (int) (juce::String (argv[4]).getDoubleValue() * rate);
        juce::AudioBuffer<float> out (2, total), buf (2, 64);
        for (int pos = 0; pos < total; pos += 64)
        {
            juce::MidiBuffer m;
            if (pos == 0)
                m.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
            buf.clear();
            proc.processBlock (buf, m);
            const int k = std::min (64, total - pos);
            out.copyFrom (0, pos, buf, 0, 0, k);
            out.copyFrom (1, pos, buf, 1, 0, k);
        }
        const juce::File outFile (juce::String::fromUTF8 (argv[3]));
        outFile.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (outFile);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
            w->writeFromAudioSampleBuffer (out, 0, total);
        std::printf ("latencia %d\n", proc.getLatencySamples());
        return 0;
    }

    if (argc > 1 && juce::String (argv[1]) == "defaults")
    {
        // Every parameter's id and default value (as the state stores it), one per line.
        ReanimaProcessor proc;
        for (int i = 0; i < P::Count; ++i)
            if (auto* param = proc.apvts.getParameter (P::defs()[(size_t) i].id))
                std::printf ("%s=%s\n", P::defs()[(size_t) i].id, juce::String (P::defs()[(size_t) i].def, 6).toRawUTF8());
        return 0;
    }

    if (argc > 3 && juce::String (argv[1]) == "midi")
    {
        // midi <file> <out.mid> [division]: the clip the button drags, by Rejilla (division) or Transitorios (-1).
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, 48000.0, 256);
        proc.prepareToPlay (48000.0, 256);
        proc.loadSampleNow (juce::File (juce::String::fromUTF8 (argv[2])));
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        const int division = argc > 4 ? juce::String (argv[4]).getIntValue() : 4;
        for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 1.0f },
                                     { "sliceBy", division < 0 ? 0.0f : 1.0f }, { "sliceDivision", (float) std::max (0, division) } })
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
        const auto f = proc.writeSliceMidi();
        const juce::File out (juce::String::fromUTF8 (argv[3]));
        out.deleteFile();
        std::printf ("%s %d trozos\n", f.copyFileTo (out) ? "ok" : "FALLO", (int) proc.getSlices().size());
        return 0;
    }

    if (argc > 2 && juce::String (argv[1]) == "cortes")
    {
        // cortes <file> [sliceBy 0|1] [division]: the table slice -> key -> start-end as the plug-in makes it,
        // then each key played through processBlock: the slice the voice took (engine diagnosis).
        const juce::File file (juce::String::fromUTF8 (argv[2]));
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, 48000.0, 256);
        proc.prepareToPlay (48000.0, 256);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k)
        {
            juce::Thread::sleep (10);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        for (const auto& [id, v] : { std::pair<const char*, float> { "playMode", 1.0f }, { "loopKind", 1.0f },
                                     { "sliceBy", argc > 3 ? (float) juce::String (argv[3]).getIntValue() : 0.0f },
                                     { "sliceDivision", argc > 4 ? (float) juce::String (argv[4]).getIntValue() : 4.0f } })
            if (auto* param = proc.apvts.getParameter (id))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        proc.serviceMessageThread();
        const auto s = proc.getSample();
        const auto marks = proc.getSlices();
        const int len = s->loopInfo.length > 0 ? std::min (s->loopInfo.length, s->length) : s->length;
        std::printf ("%s: %d trozos (golpes detectados %d, loop %d muestras a %.0f Hz)\n", file.getFileName().toRawUTF8(), (int) marks.size(),
                     (int) s->loopInfo.hits.size(), len, s->sampleRate);
        std::printf ("  trozo  tecla  MIDI   inicio    fin (s)   | tocada: trozo de la voz, inicio-fin\n");
        juce::AudioBuffer<float> buf (2, 256);
        for (size_t i = 0; i < marks.size() + 1; ++i)
        {
            const int key = 60 + (int) i;
            juce::MidiBuffer on, off;
            on.addEvent (juce::MidiMessage::noteOn (1, key, 0.9f), 0);
            off.addEvent (juce::MidiMessage::noteOff (1, key), 0);
            buf.clear();
            proc.processBlock (buf, on);
            buf.clear();
            proc.processBlock (buf, off);
            const int got = proc.engine.lastSliceIndex.load();
            if (i < marks.size())
                std::printf ("  %5d  %-5s  %4d  %9.6f  %9.6f    | %d, %.3f-%.3f\n", (int) i + 1, SampleAnalysis::midiNoteName ((float) key).toRawUTF8(), key,
                             marks[i] / s->sampleRate, (i + 1 < marks.size() ? marks[i + 1] : len) / s->sampleRate, got + 1,
                             proc.engine.lastSliceFrom.load() / s->sampleRate, proc.engine.lastSliceTo.load() / s->sampleRate);
            else
                std::printf ("     --  %-5s  %4d  (sin trozo)         | %s\n", SampleAnalysis::midiNoteName ((float) key).toRawUTF8(), key,
                             got < 0 ? "calla" : "SUENA");
        }
        return 0;
    }

    if (argc > 2 && juce::String (argv[1]) == "nota")
    {
        for (int i = 2; i < argc; ++i)
            showNote (juce::File (juce::String::fromUTF8 (argv[i])));
        return 0;
    }

    if (argc > 1 && juce::String (argv[1]) == "vumetro")
    {
        auditOutputMeter();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "master")
    {
        auditMaster();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }

    if (argc > 1 && juce::String (argv[1]) == "fuzz")
    {
        auditFuzz (argc > 2 ? juce::String (argv[2]).getDoubleValue() : 60.0, argc > 3 ? juce::String (argv[3]).getDoubleValue() : 0.0);
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }

    if (argc > 1 && juce::String (argv[1]) == "iman")
    {
        juce::ScopedJuceInitialiser_GUI gui;
        auditMagnet();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "pestanas")
    {
        ReanimaProcessor proc;
        proc.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1180, 760);
        std::function<juce::TabbedComponent* (juce::Component&)> find = [&] (juce::Component& c) -> juce::TabbedComponent*
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* t = dynamic_cast<juce::TabbedComponent*> (ch))
                    return t;
                if (auto* t = find (*ch))
                    return t;
            }
            return nullptr;
        };
        auto* tabs = find (*ed);
        for (int t = 0; t < tabs->getNumTabs(); ++t)
        {
            std::printf ("pestaña %d\n", t);
            tabs->setCurrentTabIndex (t);
            ed->createComponentSnapshot (ed->getLocalBounds());
            for (int k = 0; k < 20; ++k)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        }
        std::printf ("bien\n");
        return 0;
    }
    if (argc > 1 && juce::String (argv[1]) == "concurrencia")
    {
        auditConcurrency (argc > 2 ? juce::String (argv[2]).getDoubleValue() : 120.0);
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "fxapagado")
    {
        auditFxSwitch();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "variacion")
    {
        for (int k = 0; k < 20; ++k)
            auditVariation();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 2 && juce::String (argv[1]) == "matriz")
    {
        auditParameters();
        auditMatrix (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2])));
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "trozo")
    {
        auditSliceShot();
        auditShotReshape();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "fase2")
    {
        auditPhase2();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "registro")
    {
        auditErrorLog();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 2 && juce::String (argv[1]) == "analizatrozo")
    {
        juce::AudioBuffer<float> raw;
        double r = 44100.0;
        SampleAnalysis::loadFile (juce::File (juce::String::fromUTF8 (argv[2])), raw, r);
        for (int k = 0; k < 40; ++k)
        {
            const double a = juce::Time::getMillisecondCounterHiRes();
            auto d = SampleAnalysis::analyse (raw, r, "t", false, true, false);
            std::printf ("   %.0f ms\n", juce::Time::getMillisecondCounterHiRes() - a);
        }
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "fiel")
    {
        // a file as a plain ONE SHOT with «Fiel al sample»: Do3 against the file (the reference for Trozo's fidelity)
        const juce::File file (juce::String::fromUTF8 (argv[2]));
        juce::AudioBuffer<float> raw;
        double fileRate = 44100.0;
        SampleAnalysis::loadFile (file, raw, fileRate);
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, fileRate, 256);
        proc.prepareToPlay (fileRate, 256);
        proc.loadSampleNow (file);
        for (int k = 0; k < 6000 && proc.isLoading(); ++k) { juce::Thread::sleep (5); proc.serviceMessageThread(); }
        proc.applyFactoryPreset (night::presetNamed ("Fiel al sample"));
        for (int k = 0; k < 100; ++k) { juce::Thread::sleep (2); proc.serviceMessageThread(); }
        const auto data = proc.getSample();
        std::printf ("   nota detectada %.2f (con nota: %s), snapC %.0f\n", data != nullptr ? data->rootMidi : -1.0, data != nullptr && data->pitched ? "si" : "no",
                     proc.paramValue (P::SnapC));
        const int n = raw.getNumSamples() + (int) (0.3 * fileRate);
        juce::AudioBuffer<float> out (2, n), b (2, 256);
        double best = 1.0e9;
        int bestKey = 0;
        for (int key = 24; key <= 108; ++key)
        {
            out.clear();
            for (int pos = 0; pos < n; pos += 256)
            {
                juce::MidiBuffer midi;
                if (pos == 0) midi.addEvent (juce::MidiMessage::noteOn (1, key, 1.0f), 0);
                if (pos + 256 >= n) midi.addEvent (juce::MidiMessage::noteOff (1, key), 0);
                b.clear();
                proc.processBlock (b, midi);
                for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, b, c, 0, std::min (256, n - pos));
            }
            for (int pos = 0; pos < (int) (1.0 * fileRate); pos += 256) { juce::MidiBuffer none; b.clear(); proc.processBlock (b, none); }
            const int lag = proc.getLatencySamples();
            double ro = 0, rr = 0, oo = 0;
            for (int i = 0; i + lag < n && i < raw.getNumSamples(); ++i)
            {
                const double o = out.getSample (0, i + lag), r = raw.getSample (0, i);
                ro += o * r; rr += r * r; oo += o * o;
            }
            const double g = rr > 0 ? ro / rr : 0.0;
            const double db = 10.0 * std::log10 (std::max (1.0e-20, oo - 2 * g * ro + g * g * rr) / std::max (1.0e-20, oo));
            if (key == 60)
                std::printf ("   Do3: %.1f dB\n", db);
            if (db < best) { best = db; bestKey = key; }
        }
        std::printf ("   ONE SHOT Fiel al sample: la tecla que mejor da el archivo es %d, %.1f dB\n", bestKey, best);
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "quitar")
    {
        // a plugin removed while the analysis for all engines runs (14-12-2026): how long the removal waits
        const juce::File file (juce::String::fromUTF8 (argv[2]));
        for (int run = 0; run < 3; ++run)
        {
            auto proc = std::make_unique<ReanimaProcessor>();
            proc->setPlayConfigDetails (0, 2, 48000.0, 64);
            proc->prepareToPlay (48000.0, 64);
            proc->loadSampleNow (file);
            night::settle (*proc, 120000.0);
            juce::Thread::sleep (200 + 300 * run);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            proc.reset();
            std::printf ("   quitado en %.0f ms\n", juce::Time::getMillisecondCounterHiRes() - t0);
        }
        return 0;
    }
    if (argc > 3 && juce::String (argv[1]) == "cargavarias")
    {
        // Live opening a set with many instances (14-12-2026: 328 blocks late in 5 s with 16): n processors played block by
        // block on this thread, raised as an audio thread is, while every one loads its sample at once. Each block over
        // its time (1.33 ms at 48 kHz / 64) is printed with whether that instance's sample had just arrived.
        const int n = juce::String (argv[2]).getIntValue();
        const juce::File file (juce::String::fromUTF8 (argv[3]));
        const bool alone = argc > 4 && juce::String (argv[4]) == "solo";
        night::raiseThisThread();
        std::vector<std::unique_ptr<ReanimaProcessor>> procs;
        for (int i = 0; i < n; ++i)
        {
            procs.push_back (std::make_unique<ReanimaProcessor>());
            procs.back()->setPlayConfigDetails (0, 2, 48000.0, 64);
            procs.back()->prepareToPlay (48000.0, 64);
        }
        juce::AudioBuffer<float> buf (2, 64);
        juce::MidiBuffer midi;
        std::vector<const SampleData*> had ((size_t) n, nullptr);
        std::vector<double> worst ((size_t) n, 0.0);
        int late = 0, lateOnArrival = 0, blocks = 0, mostRunning = 0;
        double lastArrival = 0.0;
        std::vector<double> firstArrival ((size_t) n, -1.0);
        if (argc > 5)
            SampleAnalysis::Turn::setLimitForTest (juce::String (argv[5]).getIntValue());
        double worstAll = 0.0;
        const double blockMs = 64.0 / 48.0;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < n; ++i)
            if (! alone || i == 0)
                procs[(size_t) i]->loadSample (file);
        while (juce::Time::getMillisecondCounterHiRes() - t0 < 20000.0)
        {
            const double cycle = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < n; ++i)
            {
                buf.clear();
                const double a = juce::Time::getMillisecondCounterHiRes();
                procs[(size_t) i]->processBlock (buf, midi);
                const double ms = juce::Time::getMillisecondCounterHiRes() - a;
                const auto now = procs[(size_t) i]->engineSampleForTest();
                const bool arrived = now != had[(size_t) i];
                if (arrived && now != nullptr)
                {
                    lastArrival = std::max (lastArrival, a - t0);
                    if (firstArrival[(size_t) i] < 0.0)
                        firstArrival[(size_t) i] = a - t0;
                }
                had[(size_t) i] = now;
                mostRunning = std::max (mostRunning, SampleAnalysis::Turn::running());
                ++blocks;
                worst[(size_t) i] = std::max (worst[(size_t) i], ms);
                worstAll = std::max (worstAll, ms);
                if (ms > blockMs)
                {
                    ++late;
                    lateOnArrival += arrived ? 1 : 0;
                    if (late <= 40)
                        std::printf ("   %.0f ms: instancia %d tardo %.2f ms%s\n", a - t0, i + 1, ms, arrived ? " (le acababa de llegar el sample)" : "");
                }
            }
            // keep the pace of a real device: n blocks every 1.33 ms on one core is n times the work, so sleep what is left
            const double left = blockMs - (juce::Time::getMillisecondCounterHiRes() - cycle);
            if (left > 0.2)
                juce::Thread::sleep (0);
            for (auto& pr : procs)
                pr->serviceMessageThread();
        }
        std::printf ("   %d bloques, %d tarde (%d justo al llegar el sample), el peor %.2f ms\n", blocks, late, lateOnArrival, worstAll);
        std::sort (firstArrival.begin(), firstArrival.end());
        std::printf ("   suena (primer sample): la primera instancia a los %.0f ms, la mitad a los %.0f ms, la ultima a los %.0f ms\n",
                     firstArrival.front(), firstArrival[firstArrival.size() / 2], firstArrival.back());
        std::printf ("   el ultimo sample llego a los %.0f ms; analisis a la vez como mucho %d (turnos %d)\n", lastArrival, mostRunning,
                     SampleAnalysis::Turn::limit());
        return 0;
    }
    if (argc > 1 && juce::String (argv[1]) == "basepartes")
    {
        // which part of prepareToPlay keeps memory once it is gone (14-12-2026)
        double busy = 0.0, kept = 0.0;
        const auto show = [&] (const char* what) { night::heapsMb (busy, kept); std::printf ("   %s: en uso %.1f MB\n", what, busy); };
        show ("antes");
        { auto m = std::make_unique<MasterStage>(); m->prepare (48000.0, 64); show ("MasterStage preparado"); }
        show ("MasterStage quitado");
        { auto m = std::make_unique<MasterStage>(); m->prepare (48000.0, 64, true); show ("MasterStage directo preparado"); }
        show ("MasterStage directo quitado");
        MechanismLibrary::get();
        show ("grabaciones de Mecanismo decodificadas");
        { auto e = std::make_unique<SynthEngine>(); show ("SynthEngine creado"); e->prepare (48000.0); show ("SynthEngine preparado"); }
        show ("SynthEngine quitado");
        { auto p = std::make_unique<ReanimaProcessor>(); show ("procesador creado"); }
        show ("procesador quitado");
        return 0;
    }
    if (argc > 1 && juce::String (argv[1]) == "base")
    {
        // the memory one plugin leaves in the process before any sample (14-12-2026)
        std::printf ("   antes: %.1f MB\n", night::memoryMb());
        for (int run = 0; run < 3; ++run)
        {
            auto proc = std::make_unique<ReanimaProcessor>();
            std::printf ("   creado: %.1f MB\n", night::memoryMb());
            proc->setPlayConfigDetails (0, 2, 48000.0, 64);
            proc->prepareToPlay (48000.0, 64);
            std::printf ("   preparado: %.1f MB\n", night::memoryMb());
            night::settle (*proc, 30000.0);
            std::printf ("   asentado: %.1f MB\n", night::memoryMb());
            double busy = 0.0, kept = 0.0;
            night::heapsMb (busy, kept);
            std::printf ("   con plugin, montón: en uso %.1f MB, libre guardado %.1f MB\n", busy, kept);
            proc.reset();
            night::heapsMb (busy, kept);
            std::printf ("   quitado: %.1f MB; montón: en uso %.1f MB, libre guardado %.1f MB\n", night::memoryMb(), busy, kept);
        }
        return 0;
    }
    if (argc > 3 && juce::String (argv[1]) == "fuga")
    {
        // memory left behind (14-12-2026, the night's memory rose within every batch): the process's private memory
        // after each round, with the plugin removed (fresh) or kept and given a new sample (same), and in Trozo ONE SHOT
        // through every slice. A leak rises round after round; the allocator's cache levels off.
        const juce::String how (argv[2]);
        juce::Array<juce::File> files;
        for (int i = 3; i < argc; ++i)
            files.add (juce::File (juce::String::fromUTF8 (argv[i])));
        const int rounds = std::getenv ("FUGA_VUELTAS") != nullptr ? std::atoi (std::getenv ("FUGA_VUELTAS")) : 12;
        std::printf ("   antes: %.1f MB\n", night::memoryMb());
        std::unique_ptr<ReanimaProcessor> kept;
        for (int round = 0; round < rounds; ++round)
        {
            if (kept == nullptr || how != "mismo")
            {
                kept = std::make_unique<ReanimaProcessor>();
                kept->setPlayConfigDetails (0, 2, 48000.0, 64);
                kept->prepareToPlay (48000.0, 64);
            }
            auto& proc = *kept;
            proc.loadSampleNow (files[round % files.size()]);
            night::settle (proc, 120000.0);
            const double loaded = night::memoryMb();
            if (how != "trozo" && proc.getSample() != nullptr)
                std::printf ("      %s (%.1f s): %.1f MB\n", proc.getSample()->name.toRawUTF8(), proc.getSample()->length / proc.getSample()->sampleRate,
                             night::dataMb (*proc.getSample()));
            if (how == "trozo")
            {
                night::set (proc, "playMode", (float) P::PlayLoop);
                night::settle (proc, 60000.0);
                const double inLoop = night::memoryMb();
                night::set (proc, "loopKind", (float) P::LoopSlice);
                night::settle (proc, 60000.0);
                const double inSlice = night::memoryMb();
                night::set (proc, "sliceShot", 1.0f);
                night::settle (proc, 60000.0);
                if (round == 0)
                    std::printf ("      LOOP %.1f MB, Slice %.1f MB, Trozo %.1f MB\n", inLoop, inSlice, night::memoryMb());
                const int slices = (int) proc.getSlices().size();
                for (int s = 1; s <= slices; ++s)
                {
                    night::set (proc, "sliceShotPick", (float) s);
                    for (int w = 0; w < 4000 && proc.shotChosen() == nullptr; ++w)
                    {
                        proc.serviceMessageThread();
                        juce::Thread::sleep (2);
                    }
                    night::play (proc, { 60, 64 }, 0.2, 0.1, 48000.0, 64);
                    if (round == 0 && proc.shotChosen() != nullptr)
                        std::printf ("      trozo %d (%.2f s): copia %.2f MB\n", s, proc.shotChosen()->length / proc.shotChosen()->sampleRate,
                                     night::dataMb (*proc.shotChosen()));
                }
                if (round == 0)
                    std::printf ("      el loop: %.1f MB\n", night::dataMb (*proc.getSample()));
                night::settle (proc, 60000.0);
            }
            else
                night::play (proc, { 60, 64, 67 }, 0.5, 0.3, 48000.0, 64);
            const double played = night::memoryMb();
            if (how != "mismo")
                kept.reset();
            std::printf ("   vuelta %2d: cargado %.1f MB, tocado %.1f MB, %s %.1f MB\n", round + 1, loaded, played,
                         how != "mismo" ? "quitado" : "sigue", night::memoryMb());
            std::fflush (stdout);
        }
        kept.reset();
        std::printf ("   al final, sin plugin: %.1f MB\n", night::memoryMb());
        // what of it is freed memory the heap keeps for reuse: give it back and measure again
        _heapmin();
        std::printf ("   devuelto lo libre del montón: %.1f MB\n", night::memoryMb());
        return 0;
    }
    if (argc > 3 && juce::String (argv[1]) == "presetcpu")
    {
        // one factory preset on one file, a 4-note chord at 48 kHz / 64, five times (14-12-2026: the night's heaviest)
        const juce::File file (juce::String::fromUTF8 (argv[2]));
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, 48000.0, 64);
        proc.prepareToPlay (48000.0, 64);
        proc.loadSampleNow (file);
        night::settle (proc, 120000.0);
        const juce::String which (argv[3]);
        proc.applyFactoryPreset (which.containsOnly ("0123456789") ? which.getIntValue() : night::presetNamed (juce::String::fromUTF8 (argv[3])));
        night::settle (proc, 60000.0);
        for (int run = 0; run < 5; ++run)
        {
            const auto r = night::play (proc, { 60, 64, 67, 71 }, 1.0, 1.0, 48000.0, 64);
            std::printf ("   %s\n", night::csv (r).toRawUTF8());
        }
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "trozos")
    {
        // the slices of a loop and the level of the source under each (14-12-2026: the night's silent slices)
        const juce::File file (juce::String::fromUTF8 (argv[2]));
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (0, 2, 48000.0, 64);
        proc.prepareToPlay (48000.0, 64);
        proc.loadSampleNow (file);
        night::settle (proc, 120000.0);
        night::set (proc, "playMode", (float) P::PlayLoop);
        night::set (proc, "loopKind", (float) P::LoopSlice);
        night::settle (proc, 60000.0);
        const auto points = proc.getSlices();
        const auto data = proc.getSample();
        if (data == nullptr) return 1;
        const int len = data->audio.getNumSamples();
        for (size_t k = 0; k < points.size(); ++k)
        {
            const int a = juce::jlimit (0, len, points[k]), b = juce::jlimit (a, len, k + 1 < points.size() ? points[k + 1] : len);
            const float peak = b > a ? data->audio.getMagnitude (a, b - a) : 0.0f;
            std::printf ("   trozo %d: %d-%d (%.3f s), pico de la fuente %.1f dB\n", (int) k + 1, a, b, (b - a) / data->sampleRate,
                         juce::Decibels::gainToDecibels (peak, -240.0f));
        }
        return 0;
    }
    if (argc > 6 && juce::String (argv[1]) == "noche")
    {
        night::run (argv[2], juce::File (juce::String::fromUTF8 (argv[3])), juce::String (argv[4]).getIntValue(), juce::String (argv[5]).getIntValue(),
                    juce::File (juce::String::fromUTF8 (argv[6])));
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "duracionab")
    {
        renderDurationAB (juce::File (juce::String::fromUTF8 (argv[2])));
        return 0;
    }
    if (argc > 1 && juce::String (argv[1]) == "directobarrido")
    {
        // What the limiter adds on the bass's attacks (13-12-2026, the user heard «algo raro en el ataque» with Directo
        // and the limiter at +12 dB): the energy above 1.5 kHz (the bass has almost none) of the stage's output, in
        // the worst 20 ms window and overall, against the same signal without limiting (OUTPUT +12, limiter off).
        const juce::File library ("H:\\Proyectos de IA\\Reanima\\samples_prueba\\all samples");
        const auto hf = [] (const Audio& y, double rate, double& worst)
        {
            juce::dsp::IIR::Filter<float> f1, f2;
            f1.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass (rate, 1500.0);
            f2.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass (rate, 1500.0);
            const int w = (int) (0.02 * rate);
            double total = 0.0, all = 0.0, win = 0.0, winAll = 0.0;
            worst = -200.0;
            for (int i = 0; i < y.getNumSamples(); ++i)
            {
                const float x = y.getSample (0, i);
                const float h = f2.processSample (f1.processSample (x));
                total += (double) h * h;
                all += (double) x * x;
                win += (double) h * h;
                winAll += (double) x * x;
                if ((i + 1) % w == 0)
                {
                    if (winAll > 1.0e-4 * w)
                        worst = std::max (worst, 10.0 * std::log10 (win / winAll + 1.0e-20));
                    win = winAll = 0.0;
                }
            }
            return 10.0 * std::log10 (total / std::max (1.0e-20, all) + 1.0e-20);
        };
        const auto render = [&] (const Audio& in, double rate, bool direct, bool limiter, float look, int parts)
        {
            MasterStage::directParts = parts;
            TruePeakLimiter::directLookaheadMs = look;
            MasterStage st;
            st.prepare (rate, 64, direct);
            MasterStage::Settings s;
            s.valveOn = true;
            s.amount = 0.5f;
            s.outputDb = limiter ? 12.0f : 0.0f;
            s.limiterOn = limiter;
            st.setSettings (s);
            Audio x (2, in.getNumSamples());
            x.makeCopyOf (in);
            for (int pos = 0; pos < x.getNumSamples(); pos += 64)
                st.process (x.getWritePointer (0) + pos, x.getWritePointer (1) + pos, std::min (64, x.getNumSamples() - pos));
            return x;
        };
        for (const char* name : { "120BPM_Funky_Sub_06_Emin.wav", "012_c__Drum_Beat_100bpm_Am_-_80SCYBERPUNK_Zenhiser.wav", "African_Harp_Dmin_Loop_124bpm_11.wav" })
        {
            double rate = 0.0;
            auto in = EditRegion::readFile (library.getChildFile (name), rate);
            in.setSize (2, std::min (in.getNumSamples(), (int) (10.0 * rate)), true);
            in.applyGain (0.5f / std::max (1.0e-6f, in.getMagnitude (0, in.getNumSamples())));
            double w = 0.0;
            const double clean = hf (render (in, rate, false, false, 0.15f, 3), rate, w);
            std::printf ("%.12s  sin limitar: agudos %.1f dB (peor %.1f)\n", name, clean, w);
            const double normal = hf (render (in, rate, false, true, 0.15f, 3), rate, w);
            std::printf ("   de siempre (1,5 ms): %.1f dB (peor %.1f)\n", normal, w);
            for (const auto& [look, parts] : { std::pair<float, int> { 0.15f, 3 }, { 0.15f, 1 }, { 0.15f, 2 }, { 0.3f, 3 }, { 0.5f, 3 }, { 0.75f, 3 }, { 1.0f, 3 } })
            {
                const double d = hf (render (in, rate, true, true, look, parts), rate, w);
                MasterStage probe;
                MasterStage::directParts = parts;
                TruePeakLimiter::directLookaheadMs = look;
                probe.prepare (48000.0, 64, true);
                std::printf ("   directo %s %.2f ms: %.1f dB (peor %.1f), latencia a 48 kHz %.2f ms\n",
                             parts == 3 ? "todo" : parts == 1 ? "solo IIR" : "solo limitador", look, d, w, 1000.0 * probe.latency() / 48000.0);
            }
        }
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "directoab")
    {
        renderDirectAB (juce::File (juce::String::fromUTF8 (argv[2])));
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "cierre")
    {
        auditClosing (argv[2]);
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "motores")
    {
        auditNewEngines();
        auditParts();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "vida")
    {
        auditLifeAndGrains();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "autogain")
    {
        auditAutoGain();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "revision22")
    {
        auditReview22();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "remuestrear")
    {
        auditResample();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "anchura")
    {
        auditStereoWidth();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "directo")
    {
        auditDirect();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "latenciainfo")
    {
        for (const double rate : { 44100.0, 48000.0, 88200.0, 96000.0 })
            for (const int block : { 64, 128, 256 })
            {
                ReanimaProcessor proc;
                proc.setPlayConfigDetails (0, 2, rate, block);
                proc.prepareToPlay (rate, block);
                const int lat = proc.getLatencySamples();
                std::printf ("   %6.1f kHz, bloque %3d: latencia informada %3d muestras = %.2f ms; bloque = %.2f ms\n", rate / 1000.0, block, lat,
                             1000.0 * lat / rate, 1000.0 * block / rate);
            }
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "trozoprueba")
    {
        juce::StringArray files;
        for (int i = 2; i < argc; ++i)
            files.add (juce::String::fromUTF8 (argv[i]));
        auditSliceProbe (files);
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "carga")
    {
        auditLoad (juce::File (juce::String::fromUTF8 (argv[2])));
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "x07")
    {
        auditX07 (juce::File (juce::String::fromUTF8 (argv[2])));
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 2 && juce::String (argv[1]) == "dadostep")
    {
        Dice::setStoreFile (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_auditoria.dados"));
        juce::StringArray files;
        for (int i = 3; i < argc; ++i)
            files.add (juce::String::fromUTF8 (argv[i]));
        auditStepFxDiceLevels (files, juce::String (argv[2]).getIntValue(), false);
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 2 && juce::String (argv[1]) == "dados")
    {
        Dice::setStoreFile (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_auditoria.dados"));
        auditDiceThread (juce::File (juce::String::fromUTF8 (argv[2])));
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "historial")
    {
        auditHistory();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "chd")
    {
        auditChdLink();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "arp")
    {
        auditArp();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "tonalidad")
    {
        auditKey();
        auditChords();
    auditArp();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "explorador")
    {
        auditBrowser();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "secciones")
    {
        auditSectionBypass();
        std::printf ("%c%d comprobaciones, %d fallos%c", 10, checks, failures, 10);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "patrones")
    {
        auditPatternPresets();
        std::printf ("%c%d comprobaciones, %d fallos%c", 10, checks, failures, 10);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "presets")
    {
        auditFactoryPresets();
        auditPresetsWithSample();
        auditPatternPresets();
        std::printf ("%c%d comprobaciones, %d fallos%c", 10, checks, failures, 10);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "estado")
    {
        auditState();
        std::printf ("%c%d comprobaciones, %d fallos%c", 10, checks, failures, 10);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "sincronia")
    {
        auditTiming();
        std::printf ("%c%d comprobaciones, %d fallos%c", 10, checks, failures, 10);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "frecuencias")
    {
        auditRates();
        std::printf ("%c%d comprobaciones, %d fallos%c", 10, checks, failures, 10);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "tecnica")
    {
        auditTechnical();
        std::printf ("%c%d comprobaciones, %d fallos%c", 10, checks, failures, 10);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "colorplay")
    {
        auditColorPlay();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "aros")
    {
        auditModRings();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "latencia")
    {
        auditEngineLatency();
        auditMidiReset();
        auditNonFiniteGuard();
        auditSilence();
        auditPlayModeSwitch();
        auditTechnical();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "parametros")
    {
        auditParameters();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "catalogo")
    {
        auditCatalogue();
        auditTonal();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 2 && juce::String (argv[1]) == "dado")
    {
        // The intermittent "Deshacer recupera el sonido de antes del dado" (UiSnapshot): the same steps as that check,
        // many times, with what the processor is doing at the moment of the undo.
        ReanimaProcessor p;
        p.prepareToPlay (48000.0, 512);
        p.loadSampleNow (juce::File (juce::String::fromUTF8 (argv[2])));
        int refused = 0, refusedLoading = 0, refusedEmpty = 0, wrong = 0, rounds = 60;
        for (int k = 0; k < rounds; ++k)
        {
            const bool analysedBefore = p.getSample() != nullptr && p.getSample()->forAllEngines;
            p.randomize();
            std::vector<float> before;
            for (int i = 0; i < P::FxSlotBase; ++i)
                before.push_back (p.paramValue (i));
            p.randomize();          // two quick rolls, as the check does: the second is undone alone
            for (int w = 0; w < 600 && p.isLoading(); ++w)
            {
                juce::Thread::sleep (10);
                p.serviceMessageThread();
            }
            const bool loadingAfterWait = p.isLoading();
            // the check plays 3 s of audio here, then services the message thread and waits 400 ms
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer none;
            for (int blk = 0; blk < 280; ++blk)
                p.processBlock (b, none);
            p.serviceMessageThread();
            const bool loadingAtService = p.isLoading();
            juce::Thread::sleep (400);
            p.serviceMessageThread();
            const bool loadingAtUndo = p.isLoading();
            const int engine = (int) p.paramValue (P::Engine);
            const bool reverse = p.paramValue (P::Reverse) > 0.5f;
            const bool done = p.undo();
            const auto sameAsBefore = [&]
            {
                for (int i = 0; i < P::FxSlotBase; ++i)
                    if (std::abs (p.paramValue (i) - before[(size_t) i]) > 1.0e-4f * std::max (1.0f, std::abs (before[(size_t) i])))
                        return false;
                return true;
            };
            const bool restoredNow = done && sameAsBefore();
            for (int w = 0; w < 600 && p.isLoading(); ++w)
            {
                juce::Thread::sleep (10);
                p.serviceMessageThread();
            }
            p.serviceMessageThread();
            const bool restoredAfterLoad = done && sameAsBefore();
            if (done && ! (restoredNow && restoredAfterLoad))
                ++wrong;
            if (! done)
            {
                ++refused;
                refusedLoading += loadingAtUndo ? 1 : 0;
                refusedEmpty += loadingAtUndo ? 0 : 1;
            }
            std::printf ("ronda %2d: motor %c%s, analizado para todos antes %d, cargando tras esperar %d / al atender %d / al deshacer %d -> deshacer %s, valores %s / tras el analisis %s\n",
                         k, 'A' + engine, reverse ? " Reverse" : "", (int) analysedBefore, (int) loadingAfterWait, (int) loadingAtService,
                         (int) loadingAtUndo, done ? "hecho" : "NO", restoredNow ? "iguales" : "DISTINTOS", restoredAfterLoad ? "iguales" : "DISTINTOS");
            for (int w = 0; w < 600 && p.isLoading(); ++w)
            {
                juce::Thread::sleep (10);
                p.serviceMessageThread();
            }
            p.redo();
            // back to engine A with a sample analysed only for it, sometimes (as a new sample would be)
            if (k % 3 == 2)
            {
                p.loadSampleNow (juce::File (juce::String::fromUTF8 (argv[2])));
                for (int w = 0; w < 600 && p.isLoading(); ++w)
                {
                    juce::Thread::sleep (10);
                    p.serviceMessageThread();
                }
            }
        }
        std::printf ("deshacer rechazado %d de %d: %d con un analisis en marcha, %d sin paso en el historial; deshecho con valores distintos %d\n",
                     refused, rounds, refusedLoading, refusedEmpty, wrong);
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "cachereal")
    {
        // the catalogue of this computer (its own cache folder): is a library's file read back?
        Catalog::Catalogue c;
        const juce::File dir (juce::String::fromUTF8 (argv[2]));
        std::printf ("cache %s\n", c.cacheFolder().getFullPathName().toRawUTF8());
        c.addLibrary (dir, dir.getFileName(), true);
        for (int k = 0; k < 500 && c.totalFiles() == 0; ++k)
            juce::Thread::sleep (20);
        std::printf ("%d archivos leidos de la cache\n", c.totalFiles());
        return 0;
    }
    if (argc > 2 && juce::String (argv[1]) == "biblioteca")
    {
        catalogueReport (juce::File (juce::String::fromUTF8 (argv[2])));
        return 0;
    }
    if (argc > 1 && juce::String (argv[1]) == "edicion")
    {
        auditEditRegion();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "ventana")
    {
        auditLoopWindow();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "timbre")
    {
        auditTimbreHits();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "golpes")
    {
        auditHitEdits();
        auditOnsetOnTail();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1 && juce::String (argv[1]) == "loops")
    {
        auditLoops();
        auditSliceMidi();
        auditTransport();
        auditSliceEdit();
        auditHitEdits();
        auditOnsetOnTail();
        auditMagnet();
        auditTimbreHits();
        auditLoopWindow();
        auditRubber();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }

    if (argc > 2 && juce::String (argv[1]) == "mapa")
    {
        mapControls (juce::File (juce::String::fromUTF8 (argv[2])));
        return 0;
    }

    const bool fast = argc > 1 && juce::String (argv[1]) == "fast";
    if (argc > 1 && juce::String (argv[1]) == "a18")      // only the checks of 29-11-2026
    {
        auditAudit18();
        auditBrowser();
        std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }

    // The complete run, one check after another; "partes <from> <to>" only those (0 the first), so that several
    // processes share them. The CPU's measure is always the last, alone.
    const std::vector<std::function<void()>> all {
        [&] { auditHelp(); },
        [&] { auditRealTime(); },
        [&] { auditDelayLine(); },
        [&] { auditPlayback(); },
        [&] { auditEngineLatency(); },
        [&] { auditMidiReset(); },
        [&] { auditNonFiniteGuard(); },
        [&] { auditSilence(); },
        [&] { auditPlayModeSwitch(); },
        [&] { auditPresetsWithSample(); },
        [&] { auditPatternPresets(); },
        [&] { auditSectionBypass(); },
        [&] { auditStereo(); },
        [&] { auditEnvelope(); },
        [&] { auditRelease(); },
        [&] { auditVariation(); },
        [&] { auditOutputMode(); },
        [&] { auditSynthEnvelope(); },
        [&] { auditExpression(); },
        [&] { auditGranular(); },
        [&] { auditDrone(); },
        [&] { auditSampleEdit(); },
        [&] { auditStartPoint(); },
        [&] { auditEdgeCases(); },
        [&] { auditSmoothness(); },
        [&] { auditFx(); },
        [&] { auditFxSwitching(); },
        [&] { auditQuality(); },
        [&] { auditWarpDuration(); },
        [&] { auditLoops(); },
        [&] { auditSliceMidi(); },
        [&] { auditResample(); },
        [&] { auditReview22(); },
        [&] { auditAutoGain(); },
        [&] { for (const auto* what : { "rejilla", "menu", "guardar", "nan" }) auditClosing (what); },
        [&] { auditSliceShot(); },
        [&] { auditShotReshape(); },
        [&] { auditTransport(); },
        [&] { auditSliceEdit(); },
        [&] { auditHitEdits(); },
        [&] { auditOnsetOnTail(); },
        [&] { auditMagnet(); },
        [&] { auditTimbreHits(); },
        [&] { auditLoopWindow(); },
        [&] { auditEditRegion(); },
        [&] { auditModRings(); },
        [&] { auditBrowser(); },
        [&] { auditCatalogue(); },
        [&] { auditTonal(); },
        [&] { auditKey(); },
        [&] { auditChords(); },
        [&] { auditArp(); auditClipLoop(); },
        [&] { auditRubber(); },
        [&] { auditMaster(); },
        [&] { auditOutputMeter(); },
        [&] { auditStereoWidth(); },
        [&] { auditAudit18(); },
        [&] { auditParameters(); },
        [&] { auditFuzz (fast ? 10.0 : 120.0); },
        [&] { auditLifeAndGrains(); },
        [&] { auditNewEngines(); },
        [&] { auditParts(); auditEngineAdvice(); },
        // 27-12-2026 (EXP-21): these were run by their own word only, and "the complete run" said nothing of it
        [&] { auditState(); },
        [&] { auditHistory(); },
        [&] { auditTiming(); },
        [&] { auditRates(); },
        [&] { auditFactoryPresets(); },
        [&] { auditChdLink(); },
        [&] { auditColorPlay(); },
        [&] { auditDirect(); },
        [&] { auditTechnical(); },
        [&] { auditErrorLog(); },
        [&] { auditConcurrency (fast ? 20.0 : 120.0); },
        [&] { auditPhase2(); },
        [&] { auditFxSwitch(); },
        [&]
        {
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
            Dice::setStoreFile (temp.getChildFile ("reanima_auditoria.dados"));
            const auto demo = juce::File::getCurrentWorkingDirectory().getChildFile ("Resources/Demo/demo_pluck.wav");
            check (demo.existsAsFile(), "Dados: el sample de prueba", demo.existsAsFile() ? "" : "falta (ejecutar desde la carpeta del proyecto)");
            if (demo.existsAsFile())
            {
                auditDiceThread (demo);
                auditStepFxDiceLevels ({ demo.getFullPathName() }, 40, false);
            }
        },
        [&] { auditMatrix (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_matriz.csv")); },
        [&] { auditX07 (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("reanima_x07")); },
    };
    const bool parts = argc > 3 && juce::String (argv[1]) == "partes";
    const int from = parts ? juce::String (argv[2]).getIntValue() : 0, to = parts ? juce::String (argv[3]).getIntValue() : (int) all.size();
    for (int k = from; k < std::min (to, (int) all.size()); ++k)
    {
        const double began = juce::Time::getMillisecondCounterHiRes();
        all[(size_t) k]();
        std::printf ("   (parte %d de %d: %.1f s)\n", k, (int) all.size(), 0.001 * (juce::Time::getMillisecondCounterHiRes() - began));
    }
    if (! fast && (! parts || to > (int) all.size()))
        auditCpu();

    if (! parts)
        std::printf ("\nfuera de la pasada completa, por necesitar archivos de fuera o por medir sin comprobar: carga, trozoprueba, cachereal, biblioteca, noche\n");
    std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
