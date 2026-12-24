// The modules one by one (extreme audit, 24-12-2026). Part of ReanimaEstres; only synthetic sounds.
//
//   zipper <engine> <first> <last>     every control moved while a note sounds: does it click?
//   zipperfx <first> <last>            the same for every effect, its On, its Mix and its knobs
//   neutro <engine>                    each module on, set to do nothing, against off
//   materiales <engine>                16 sounds at 4 levels: level, offset, mono, true peak, likeness to the sample
//   fabrica <first> <last>             the factory presets saved and opened in another Reanima
//
// One line a measurement, with | between the fields; what is a fault and what is not is decided reading them.

#include "Params.h"
#include "PluginProcessor.h"
#include "FactoryPresets.h"
#include "FxRack.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>

void check (bool ok, const juce::String& what, const juce::String& detail);

namespace
{
using Audio = juce::AudioBuffer<float>;
using Midi = juce::MidiMessage;
constexpr double pi = juce::MathConstants<double>::pi;

double dB (double x) { return 20.0 * std::log10 (x + 1.0e-10); }

struct Head : juce::AudioPlayHead
{
    juce::int64 samples = 0;
    double rate = 48000.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (120.0);
        p.setPpqPosition ((double) samples / rate * 2.0);
        p.setTimeSignature (TimeSignature { 4, 4 });
        p.setTimeInSamples (samples);
        p.setIsPlaying (true);
        return p;
    }
};

struct Bench
{
    Head head;
    ReanimaProcessor proc;
    double rate;
    int block;

    explicit Bench (double r = 48000.0, int b = 128) : rate (r), block (b)
    {
        head.rate = r;
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.setPlayHead (&head);
    }
    ~Bench() { proc.setPlayHead (nullptr); }
    juce::RangedAudioParameter* par (int id) { return proc.apvts.getParameter (P::defs()[(size_t) id].id); }
    void set (int id, float v) { auto* q = par (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    void norm (int id, float v) { par (id)->setValueNotifyingHost (v); }
    float get (int id) const { return proc.paramValue (id); }
    bool wait()
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        for (proc.serviceMessageThread(); proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < 900000u; proc.serviceMessageThread()) juce::Thread::sleep (2);
        if (proc.isLoading()) std::printf ("AVISO: la carga sigue tras 900 s\n");
        return ! proc.isLoading();
    }
    void hold()         // a note stays at its level while the key is down, and ends 50 ms after it
    {
        set (P::EnvLock, 1.0f); set (P::SustainType, (float) P::SustainHold);
        set (P::AmpA, 1.0f); set (P::AmpS, 1.0f); set (P::AmpR, 50.0f);
    }
    // `each`: called before each block with the place in the piece, 0 to 1
    Audio play (double seconds, const juce::MidiBuffer& first = {}, const std::function<void (double)>& each = {})
    {
        const int total = (int) (seconds * rate);
        Audio out (2, total), buf (std::max (2, proc.getTotalNumInputChannels()), block);
        out.clear();
        for (int done = 0; done < total;)
        {
            const int n = std::min (block, total - done);
            Audio view (buf.getArrayOfWritePointers(), buf.getNumChannels(), n);
            view.clear();
            juce::MidiBuffer m;
            if (done == 0) m = first;
            if (each) each ((double) done / total);
            proc.processBlock (view, m);
            for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, done, view, ch, 0, n);
            done += n;
            head.samples += n;
            if ((done / block) % 32 == 0) proc.serviceMessageThread();
        }
        return out;
    }
};

juce::MidiBuffer key (bool down, int note = 60, int velocity = 100)
{
    juce::MidiBuffer m;
    m.addEvent (down ? Midi::noteOn (1, note, (juce::uint8) velocity) : Midi::noteOff (1, note), 0);
    return m;
}

double level (const Audio& a)
{
    double e = 0.0;
    for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < a.getNumSamples(); ++i) e += (double) a.getSample (ch, i) * a.getSample (ch, i);
    return dB (std::sqrt (e / std::max (1, 2 * a.getNumSamples())));
}

// The loudest moment over 6 kHz (a tone of 130 Hz has nothing there: what is there is a click), in dBFS.
struct Edge
{
    juce::dsp::IIR::Filter<float> f[2][4];
    explicit Edge (double rate)
    {
        const float q[] = { 0.5098f, 0.6013f, 0.9000f, 2.5629f };
        for (auto& ch : f) for (int k = 0; k < 4; ++k) { ch[k].coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass (rate, 6000.0f, q[k]); ch[k].reset(); }
    }
    double peak (const Audio& a)
    {
        float most = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
            {
                float v = a.getSample (ch, i);
                for (auto& one : f[ch]) v = one.processSample (v);
                most = std::max (most, std::abs (v));
            }
        return dB (most);
    }
};

juce::File write (const juce::File& dir, const juce::String& name, const Audio& a, double rate)
{
    const auto file = dir.getChildFile (name + ".wav");
    file.deleteFile();
    juce::WavAudioFormat wav;
    if (auto out = file.createOutputStream())
        if (std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.get(), rate, (unsigned) a.getNumChannels(), 32, {}, 0)); w != nullptr)
        {
            out.release();
            w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
        }
    return file;
}

Audio tone (double rate, double seconds, double hz, float gain, bool rich = false)
{
    Audio a (2, (int) (seconds * rate));
    for (int i = 0; i < a.getNumSamples(); ++i)
    {
        double v = std::sin (2.0 * pi * hz * i / rate);
        if (rich) v = 0.6 * v + 0.25 * std::sin (2.0 * pi * hz * 3.0 * i / rate + 0.4) + 0.15 * std::sin (2.0 * pi * hz * 7.0 * i / rate + 1.1);
        a.setSample (0, i, gain * (float) v);
        a.setSample (1, i, gain * (float) (0.9 * v + 0.1 * std::sin (2.0 * pi * hz * 2.0 * i / rate)));
    }
    return a;
}

// Two ways of moving a control with a note down: at once, and in half a second, a value a block. What clicks more than the
// control left still at either end is written down.
void move (Bench& b, const juce::String& head, const std::function<void (float)>& put, float from, float to, bool wide)
{
    put (from);
    b.wait();
    Edge edge (b.rate);
    edge.peak (b.play (0.7, key (true)));
    const auto stillA = b.play (0.25);
    const double a = edge.peak (stillA), la = level (stillA);
    put (to);
    const double jump = edge.peak (b.play (0.15));
    edge.peak (b.play (0.35));
    const auto stillB = b.play (0.25);
    const double c = edge.peak (stillB), lb = level (stillB);
    const double ramp = edge.peak (b.play (0.5, {}, [&] (double at) { put (to + (from - to) * (float) at); }));
    put (from);
    edge.peak (b.play (0.2));
    b.play (0.25, key (false));
    const double still = std::max (a, c), over = std::max (jump, ramp) - still;
    std::printf ("ZIP|%s|%s|salto %.1f|rampa %.1f|quieto %.1f|nivel %.1f %.1f|%s\n", head.toRawUTF8(), wide ? "extremos" : "medio", jump, ramp, still, la, lb,
                 std::max (jump, ramp) > -60.0 && over > 12.0 ? "CHASCA" : la < -90.0 && lb < -90.0 ? "mudo" : "bien");
    std::fflush (stdout);
}
}

void zipper (int engine, int first, int last, const juce::File& dir)
{
    const auto file = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.5f), 48000.0);
    for (int rich = 0; rich < 2; ++rich)
    {
        Bench b;
        b.proc.loadSampleNow (file);
        b.wait();
        b.set (P::Engine, (float) engine);
        b.hold();
        if (rich > 0)                       // everything that a control may need to be heard
        {
            b.set (P::FltOn, 1.0f); b.set (P::FltFreq, 1500.0f); b.set (P::MstValveOn, 1.0f); b.set (P::MechOn, 1.0f); b.set (P::RelNoise, 0.3f);
        }
        b.wait();
        juce::MemoryBlock start;
        b.proc.getStateInformation (start);
        for (int i = first; i < std::min (last, (int) P::FxSlotBase); ++i)
        {
            const auto& d = P::defs()[(size_t) i];
            const float was = b.par (i)->getValue();
            const auto put = [&] (float v) { b.norm (i, v); };
            const auto name = juce::String (engine) + "|" + (rich > 0 ? "todo" : "solo") + "|" + juce::String (i) + " " + d.id;
            move (b, name, put, 0.0f, 1.0f, true);
            if (d.kind == P::Def::Float) move (b, name, put, 0.35f, 0.65f, false);
            put (was);
            b.proc.setStateInformation (start.getData(), (int) start.getSize());        // some controls move others
            b.wait();
            b.play (0.05);
        }
    }
    check (true, "zipper: acaba", juce::String (engine));
}

void zipperFx (int first, int last, const juce::File& dir)
{
    const auto file = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.5f), 48000.0);
    for (int type = std::max (1, first); type < std::min (last, (int) Fx::NumTypes); ++type)
    {
        const auto& spec = Fx::spec (type);
        const auto fresh = [&] (Bench& b)
        {
            b.proc.loadSampleNow (file); b.wait();
            b.hold();
            b.set (P::fxType (0), (float) type); b.set (P::fxOn (0), 1.0f); b.set (P::fxMix (0), 0.5f);
            for (size_t k = 0; k < spec.params.size() && k < (size_t) P::fxParamsPerSlot; ++k) b.set (P::fxParam (0, (int) k), Fx::toNorm (spec.params[k], spec.params[k].def));
            b.wait();
        };
        const juce::String name = "FX|" + juce::String (spec.name) + "|";
        { Bench b; fresh (b); move (b, name + "On", [&] (float v) { b.set (P::fxOn (0), v > 0.5f ? 1.0f : 0.0f); }, 0.0f, 1.0f, true); }
        { Bench b; fresh (b); move (b, name + "Mix", [&] (float v) { b.set (P::fxMix (0), v); }, 0.0f, 1.0f, true); }
        { Bench b; fresh (b); move (b, name + "otro tipo", [&] (float v) { b.set (P::fxType (0), v > 0.5f ? (float) (type % ((int) Fx::NumTypes - 1) + 1) : (float) type); }, 0.0f, 1.0f, true); }
        for (size_t k = 0; k < spec.params.size() && k < (size_t) P::fxParamsPerSlot; ++k)
        {
            Bench b;
            fresh (b);
            const auto put = [&] (float v) { b.norm (P::fxParam (0, (int) k), v); };
            move (b, name + juce::String (spec.params[k].name), put, 0.0f, 1.0f, true);
            move (b, name + juce::String (spec.params[k].name), put, 0.35f, 0.65f, false);
        }
    }
    check (true, "zipperfx: acaba", {});
}

// What is left of the note without the module when the note with it is taken away, once put in time (the module may declare a delay).
void neutral (int engine, const juce::File& dir)
{
    const auto file = write (dir, "tono_rico", tone (48000.0, 6.0, 130.8128, 0.25f, true), 48000.0);
    const auto render = [&] (const std::function<void (Bench&)>& on, int& late)
    {
        Bench b;
        b.proc.loadSampleNow (file); b.wait();
        b.set (P::Engine, (float) engine);
        b.hold();
        b.set (P::MstLimiter, 0.0f);
        if (on) on (b);
        b.wait();
        b.play (0.3);
        late = b.proc.getLatencySamples();
        return b.play (2.0, key (true));
    };
    int late0 = 0, late1 = 0;
    const auto dry = render ({}, late0), again = render ({}, late1);
    const auto left = [&] (const Audio& wet, int late)
    {
        const int shift = late, from = 24000, to = 90000;        // `late`: samples behind the note without it
        double e = 0.0, s = 0.0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = from; i < to; ++i)
            {
                const double x = dry.getSample (ch, i), y = wet.getSample (ch, juce::jlimit (0, wet.getNumSamples() - 1, i + shift));
                e += (y - x) * (y - x); s += x * x;
            }
        return 10.0 * std::log10 ((e + 1.0e-20) / (s + 1.0e-20));
    };
    std::printf ("NEUTRO|%d|la misma nota otra vez|%.1f dB|retardo %d\n", engine, left (again, late1 - late0), late1);
    const auto one = [&] (const juce::String& what, const std::function<void (Bench&)>& on)
    {
        int late = 0;
        const auto wet = render (on, late);
        const double told = left (wet, late - late0);
        // not a null as declared: is it only late? (the tone repeats every 366.9 samples: it cannot tell more than that)
        double best = told;
        int at = late - late0;
        if (told > -80.0)
            for (int d = -32; d < 335; ++d)
                if (const double r = left (wet, d); r < best - 0.5) { best = r; at = d; }
        std::printf ("NEUTRO|%d|%s|%.1f dB|retardo declarado %d|medido %d: %.1f dB|nivel %.2f dB|%s\n", engine, what.toRawUTF8(), told, late - late0, at, best, level (wet) - level (dry),
                     told < -80.0 ? "nulo" : best < -60.0 ? "RETARDO SIN DECLARAR" : "cambia el sonido");
        std::fflush (stdout);
    };
    for (int type = 1; type < Fx::NumTypes; ++type)
        one ("FX " + juce::String (Fx::spec (type).name) + " Mix 0", [type] (Bench& b) { b.set (P::fxType (0), (float) type); b.set (P::fxOn (0), 1.0f); b.set (P::fxMix (0), 0.0f); });
    for (int type = 1; type < Fx::NumTypes; ++type)
        one ("FX " + juce::String (Fx::spec (type).name) + " apagado", [type] (Bench& b) { b.set (P::fxType (0), (float) type); b.set (P::fxOn (0), 0.0f); b.set (P::fxMix (0), 1.0f); });
    for (int c = 0; c < 5; ++c)
        one ("FILTER Lowpass abierto, circuito " + juce::String (c), [c] (Bench& b) { b.set (P::FltOn, 1.0f); b.set (P::FltType, 0.0f); b.set (P::FltCircuit, (float) c); b.norm (P::FltFreq, 1.0f); });
    for (int c = 0; c < 3; ++c)
        one ("MASTER valvula Amount 0, circuito " + juce::String (c), [c] (Bench& b) { b.set (P::MstValveOn, 1.0f); b.set (P::MstCircuit, (float) c); b.set (P::MstAmount, 0.0f); });
    one ("LIMITER sin llegar al techo", [] (Bench& b) { b.set (P::MstLimiter, 1.0f); });
    one ("DIRECT sin llegar al techo", [] (Bench& b) { b.set (P::MstLimiter, 2.0f); });
    one ("STEP FX encendido, vacio", [] (Bench& b) { b.proc.setStepFxPattern (StepFx::Pattern()); b.set (P::StepFxOn, 1.0f); });
    one ("BUS 1 con envio, sin efectos", [] (Bench& b) { b.set (P::FxBus1Send, 0.6f); });
    one ("BUS 2 con envio, sin efectos", [] (Bench& b) { b.set (P::FxBus2Send, 0.6f); });
    one ("Graves mono 0", [] (Bench& b) { b.set (P::MonoBass, 0.0f); });
    one ("Mecanismo encendido a 0", [] (Bench& b) { b.set (P::MechOn, 1.0f); b.set (P::RelNoise, 0.0f); });
    check (true, "neutro: acaba", juce::String (engine));
}

void materials (int engine, const juce::Array<juce::File>& files, const juce::File& dir)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const auto& f : files)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        if (reader == nullptr) continue;
        Audio source (2, (int) reader->lengthInSamples);
        reader->read (&source, 0, source.getNumSamples(), 0, true, true);
        const double rate = reader->sampleRate;
        const float peak = std::max (source.getMagnitude (0, 0, source.getNumSamples()), source.getMagnitude (1, 0, source.getNumSamples()));
        double lead = 0.0;
        for (const double to : { -18.0, -60.0, -6.0, -0.1 })
        {
            Audio s;
            s.makeCopyOf (source);
            if (peak > 0.0f) s.applyGain ((float) (std::pow (10.0, to / 20.0) / peak));
            const auto file = write (dir, "nivel_" + f.getFileNameWithoutExtension(), s, rate);
            Bench b;
            b.proc.loadSampleNow (file);
            b.wait();
            b.set (P::Engine, (float) engine);
            const bool loaded = b.wait();
            const auto out = b.play (3.0, key (true));
            const auto tail = b.play (0.5, key (false));
            const int n = out.getNumSamples();
            double ll = 0.0, rr = 0.0, lr = 0.0, sumL = 0.0, sumR = 0.0;
            bool finite = true;
            for (int i = 0; i < n; ++i)
            {
                const double l = out.getSample (0, i), r = out.getSample (1, i);
                finite = finite && std::isfinite (l) && std::isfinite (r);
                ll += l * l; rr += r * r; lr += l * r; sumL += l; sumR += r;
            }
            const double loud = level (out), in = level (s);
            if (to == -18.0) lead = loud;
            std::printf ("MATERIAL|%d|%s|%.1f dBFS|sale %.1f dB|pico %.1f|proporcion %+.2f dB|continua %.1f|mono %.2f dB|correlacion %.3f|muestra %.1f dB|silenciados %d|%s%s\n", engine, f.getFileNameWithoutExtension().toRawUTF8(), to, loud,
                         dB (std::max (out.getMagnitude (0, 0, n), out.getMagnitude (1, 0, n))), (loud - lead) - (to + 18.0), dB (std::max (std::abs (sumL), std::abs (sumR)) / n),
                         10.0 * std::log10 (((ll + rr + 2.0 * lr) / 2.0 + 1.0e-18) / (ll + rr + 1.0e-18)), ll > 1.0e-12 && rr > 1.0e-12 ? lr / std::sqrt (ll * rr) : 0.0, in, b.proc.nonFiniteBlocks.load(),
                         finite ? "" : "NO FINITO ", loaded ? "" : "SIN CARGAR");
            std::fflush (stdout);
            juce::ignoreUnused (tail);
        }
    }
    check (true, "materiales: acaba", juce::String (engine));
}

void factory (int first, int last, const juce::File& dir)
{
    const auto file = write (dir, "tono_fabrica", tone (48000.0, 2.0, 130.8128, 0.4f, true), 48000.0);
    const auto& all = Factory::presets();
    for (int i = first; i < std::min (last, (int) all.size()); ++i)
    {
        const juce::String name = juce::String::fromUTF8 (all[(size_t) i].name);
        Bench a;
        a.proc.loadSampleNow (file); a.wait();
        a.proc.applyFactoryPreset (i); a.wait();
        a.play (0.05); a.wait();
        juce::MemoryBlock saved, again;
        a.proc.getStateInformation (saved);
        Bench o;
        o.proc.setStateInformation (saved.getData(), (int) saved.getSize()); o.wait();
        o.play (0.05); o.wait();
        o.proc.getStateInformation (again);
        juce::StringArray moved;
        for (int p = 0; p < (int) P::Count; ++p)
        {
            const auto& d = P::defs()[(size_t) p];
            if (std::abs (a.get (p) - o.get (p)) > 1.0e-4f * std::max (1.0f, d.max - d.min)) moved.add (juce::String (d.id) + " " + juce::String (a.get (p), 3) + "->" + juce::String (o.get (p), 3));
        }
        const auto xa = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize()), xo = juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize());
        juce::StringArray other;
        if (xa != nullptr && xo != nullptr)
            for (int k = 0; k < xa->getNumAttributes(); ++k)
                if (xo->getStringAttribute (xa->getAttributeName (k)) != xa->getAttributeValue (k)) other.add (xa->getAttributeName (k));
        const auto one = a.play (1.5, key (true)), two = o.play (1.5, key (true));
        const double la = level (one), lo = level (two);
        const bool ok = moved.isEmpty() && other.isEmpty() && a.proc.nonFiniteBlocks.load() == 0 && la > -70.0;
        std::printf ("FABRICA|%d|%s|%s|mandos distintos %d %s|datos distintos %s|nivel %.1f y %.1f\n", i, name.toRawUTF8(), ok ? "bien" : "MIRAR", moved.size(), moved.joinIntoString (", ").substring (0, 200).toRawUTF8(),
                     other.isEmpty() ? "ninguno" : other.joinIntoString (", ").toRawUTF8(), la, lo);
        std::fflush (stdout);
    }
    check (true, "fabrica: acaba", juce::String (first) + "-" + juce::String (last) + " de " + juce::String ((int) all.size()));
}

//==============================================================================
// What each module's row of the test table asks for beyond the common tests:   modulo <row> (M03, M04...), or `todos`.

namespace
{
Audio noise (double rate, double seconds, float gain, juce::int64 seed = 7)
{
    Audio a (2, (int) (seconds * rate));
    juce::Random rng (seed);
    for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (ch, i, gain * (2.0f * rng.nextFloat() - 1.0f));
    return a;
}

bool sound (const Audio& a) { for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < a.getNumSamples(); ++i) if (! std::isfinite (a.getSample (ch, i))) return false; return true; }
double top (const Audio& a) { return dB (std::max (a.getMagnitude (0, 0, a.getNumSamples()), a.getMagnitude (1, 0, a.getNumSamples()))); }
double apart (const Audio& a, const Audio& b)       // the difference of two, against the first
{
    Audio d; d.makeCopyOf (a);
    for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, b, ch, 0, std::min (a.getNumSamples(), b.getNumSamples()), -1.0f);
    return level (d) - level (a);
}
// For what has chance of its own (engines B to F: a note never comes twice the same): the largest difference in any octave from 60 Hz,
// of those within 40 dB of the loudest
double colour (const Audio& a, const Audio& b, double rate = 48000.0)
{
    constexpr int order = 12, size = 1 << order;
    const auto bands = [&] (const Audio& x)
    {
        juce::dsp::FFT fft (order); juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann);
        std::vector<double> out (9, 0.0); std::vector<float> d ((size_t) size * 2);
        for (int ch = 0; ch < 2; ++ch)
            for (int from = 0; from + size <= x.getNumSamples(); from += size / 2)
            {
                std::fill (d.begin(), d.end(), 0.0f); std::copy_n (x.getReadPointer (ch, from), size, d.data());
                window.multiplyWithWindowingTable (d.data(), (size_t) size); fft.performFrequencyOnlyForwardTransform (d.data());
                for (int k = 1; k < size / 2; ++k) { const int band = (int) std::floor (std::log2 (k * rate / size / 60.0)); if (band >= 0 && band < 9) out[(size_t) band] += (double) d[(size_t) k] * d[(size_t) k]; }
            }
        return out;
    };
    const auto x = bands (a), y = bands (b);
    const double most = *std::max_element (x.begin(), x.end());
    double worst = 0.0;
    for (size_t i = 0; i < x.size(); ++i) if (most > 0.0 && x[i] > most * 1.0e-4) worst = std::max (worst, std::abs (10.0 * std::log10 ((y[i] + 1.0e-12) / (x[i] + 1.0e-12))));
    return worst;
}
juce::String n1 (double v) { return juce::String (v, 1); }
const double allRates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };

// The size of one frequency in a sound (Hann window), against full scale
double partial (const Audio& a, double hz, double rate, int from, int n)
{
    double c = 0.0, s = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / n), x = a.getSample (0, from + i) * w, p = 2.0 * pi * hz * i / rate;
        c += x * std::cos (p); s += x * std::sin (p);
    }
    return dB (4.0 * std::sqrt (c * c + s * s) / n);
}

// After everything: the keys up, does it fall silent?
double after (Bench& b, double wait = 6.0)
{
    juce::MidiBuffer m;
    for (int ch = 1; ch <= 16; ++ch) { m.addEvent (Midi::controllerEvent (ch, 64, 0), 0); m.addEvent (Midi::allNotesOff (ch), 0); }
    b.play (wait, m);
    return level (b.play (0.5));
}

using Test = std::function<void (const juce::File&)>;
const std::vector<std::pair<const char*, Test>>& moduleTests()
{
    static const std::vector<std::pair<const char*, Test>> all {

    { "M01", [] (const juce::File& dir)
      {
          // Lengths and rates of the sample at both ends
          for (const double rate : { 8000.0, 11025.0, 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 384000.0 })
              for (int e = 0; e < 6; e += e == 0 ? 2 : 3)
              {
                  Bench b;
                  b.proc.loadSampleNow (write (dir, "frec" + juce::String ((int) rate), tone (rate, 1.5, 130.8128, 0.4f, true), rate));
                  b.set (P::Engine, (float) e); const bool loaded = b.wait(); b.hold();
                  const auto a = b.play (1.0, key (true));
                  // the note must come out at its own pitch whatever the rate of the file
                  double best = -200.0, at = 0.0;
                  for (double f = 120.0; f < 142.0; f += 0.25) if (const double p = partial (a, f, 48000.0, 24000, 24000); p > best) { best = p; at = f; }
                  const double silent = after (b, 3.0);
                  check (loaded && sound (a) && level (a) > -60.0 && std::abs (at - 130.8) < 1.0 && silent < -100.0, "M01: sample a " + juce::String ((int) rate) + " Hz, motor " + juce::String (e),
                         "nivel " + n1 (level (a)) + " dB, nota a " + juce::String (at, 2) + " Hz, al soltar " + n1 (silent));
              }
          for (const double seconds : { 60.0, 300.0, 900.0 })
          {
              Bench b;
              const auto file = write (dir, "largo", tone (44100.0, seconds, 130.8128, 0.4f, true), 44100.0);
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              b.proc.loadSampleNow (file);
              const bool loaded = b.wait();
              const double took = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              const auto s = b.proc.getSample();
              const auto a = b.play (2.0, key (true));
              check (loaded && s != nullptr && level (a) > -60.0 && sound (a), "M01: sample de " + juce::String ((int) seconds) + " s", "carga " + n1 (took) + " s (el equipo ocupado), " + juce::String (s != nullptr ? s->length : 0) + " muestras, nivel " + n1 (level (a)));
              file.deleteFile();
          }
      } },

    { "M03", [] (const juce::File& dir)
      {
          // Every type and circuit at every rate, with all the resonance: the cutoff jumping from end to end with noise, then silence
          for (const double rate : allRates)
          {
              const auto file = write (dir, "ruido", noise (rate, 3.0, 0.3f), rate);
              for (int circuit = 0; circuit < 5; ++circuit)
              {
                  double loudest = -200.0, worstEnd = -200.0; bool good = true; int silenced = 0; juce::String where;
                  for (int type = 0; type < 9; ++type)
                      for (int slope = 0; slope < 2; ++slope)
                      {
                          Bench b (rate, 64);
                          b.proc.loadSampleNow (file); b.wait(); b.hold();
                          b.set (P::MstLimiter, 0.0f); b.set (P::FltOn, 1.0f); b.set (P::FltType, (float) type); b.set (P::FltCircuit, (float) circuit); b.norm (P::FltSlope, (float) slope); b.norm (P::FltRes, 1.0f);
                          b.play (0.05, key (true));
                          int k = 0;
                          const auto a = b.play (0.8, {}, [&] (double at) { b.norm (P::FltFreq, at < 0.5 ? (float) (at * 2.0) : (k++ % 2 == 0 ? 0.0f : 1.0f)); });
                          const double t = top (a), end = after (b, 1.5);
                          if (t > loudest) { loudest = t; where = "tipo " + juce::String (type); }
                          worstEnd = std::max (worstEnd, end); good = good && sound (a); silenced += (int) b.proc.nonFiniteBlocks.load();
                      }
                  check (good && silenced == 0 && worstEnd < -100.0, "M03: circuito " + juce::String (circuit) + " a " + juce::String ((int) rate) + " Hz, 9 tipos y 2 pendientes, resonancia al maximo, corte a saltos",
                         "pico " + n1 (loudest) + " dBFS (" + where + "), al soltar " + n1 (worstEnd) + " dB, bloques silenciados " + juce::String (silenced));
              }
          }
      } },

    { "M04", [] (const juce::File& dir)
      {
          // The 16 rows of the matrix with anything into anything at full, for every engine; taken out, the sound must come back
          const auto file = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.3f, true), 48000.0);
          juce::Random rng (11);
          for (int e = 0; e < 6; ++e)
          {
              Bench b;
              b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold();
              b.play (0.5);
              const auto before = b.play (1.0, key (true)); b.play (1.5, key (false));
              double same = -200.0, sameColour = 0.0, sameLevel = 0.0;      // (what chance alone does to the note, the worst of eight)
              for (int i = 0; i < 8; ++i)
              {
                  const auto twice = b.play (1.0, key (true)); b.play (1.5, key (false));
                  same = std::max (same, apart (before, twice)); sameColour = std::max (sameColour, colour (before, twice)); sameLevel = std::max (sameLevel, std::abs (level (twice) - level (before)));
              }
              bool good = true; double loudest = -200.0;
              std::vector<float> was; for (int p = 0; p < P::Count; ++p) was.push_back (b.par (p)->getValue());
              for (int round = 0; round < 40; ++round)
              {
                  for (int row = 0; row < 16; ++row) { const int base = P::slotBase (row); b.norm (base, rng.nextFloat()); b.norm (base + 1, rng.nextFloat()); b.norm (base + 2, rng.nextBool() ? 1.0f : 0.0f); }
                  juce::MidiBuffer m = key (true, 40 + rng.nextInt (50), 1 + rng.nextInt (127));
                  m.addEvent (Midi::controllerEvent (1, 1, rng.nextInt (128)), 1); m.addEvent (Midi::pitchWheel (1, rng.nextInt (16384)), 2); m.addEvent (Midi::channelPressureChange (1, rng.nextInt (128)), 3);
                  const auto a = b.play (0.25, m); good = good && sound (a); loudest = std::max (loudest, top (a));
              }
              for (int p = 0; p < P::Count; ++p) b.norm (p, was[(size_t) p]);
              juce::MidiBuffer calm; calm.addEvent (Midi::pitchWheel (1, 8192), 0); calm.addEvent (Midi::controllerEvent (1, 1, 0), 0); calm.addEvent (Midi::channelPressureChange (1, 0), 0); calm.addEvent (Midi::controllerEvent (1, 121, 0), 1); calm.addEvent (Midi::controllerEvent (1, 74, 64), 2);
              b.play (0.1, calm);
              const double end = after (b, 6.0);
              const auto then = b.play (1.0, key (true));
              const double now = apart (before, then), nowColour = colour (before, then), nowLevel = std::abs (level (then) - level (before));
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0 && now < std::max (-50.0, same + 3.0) && nowColour < sameColour + 1.0 && nowLevel < sameLevel + 0.5, "M04: 16 filas al azar a tope 40 veces, motor " + juce::String (e),
                     "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (end) + " dB, bloques silenciados " + juce::String (b.proc.nonFiniteBlocks.load()) + "; quitadas, la nota difiere " + n1 (now) + " dB (antes, consigo misma, hasta " + n1 (same) + "), por octavas " + n1 (nowColour) + " (hasta " + n1 (sameColour) + "), nivel " + n1 (nowLevel) + " (hasta " + n1 (sameLevel) + ")");
          }
      } },

    { "M11", [] (const juce::File& dir)
      {
          // ONE SHOT, LOOP, Slice and Trozo changed with a chord sounding, 60 times, with each engine
          const auto file = write (dir, "bucle", [] { auto a = noise (48000.0, 2.0, 0.5f); for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (ch, i, a.getSample (ch, i) * std::exp (-(float) (i % 12000) / 2500.0f)); return a; }(), 48000.0);
          for (int e = 0; e < 6; ++e)
          {
              Bench b;
              b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait();
              juce::Random rng (e + 1); bool good = true; double loudest = -200.0;
              for (int i = 0; i < 60; ++i)
              {
                  juce::MidiBuffer m; for (int k = 0; k < 3; ++k) m.addEvent (Midi::noteOn (1, 60 + rng.nextInt (24), (juce::uint8) 100), k);
                  b.play (0.1, m);
                  b.set (P::PlayMode, (float) rng.nextInt (2)); b.set (P::LoopKind, (float) rng.nextInt (2)); b.set (P::SliceShot, (float) rng.nextInt (2)); b.set (P::LoopPlay, 0.0f);
                  if (i % 5 == 0) b.wait();
                  const auto a = b.play (0.15); good = good && sound (a); loudest = std::max (loudest, top (a));
              }
              const double end = after (b, 8.0);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "M11: modo de reproduccion cambiado 60 veces sonando, motor " + juce::String (e), "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (end) + " dB");
          }
      } },

    { "M12", [] (const juce::File& dir)
      {
          // LOOP with the host from 20 to 999 beats a minute, a ramp of tempo, and jumps of the transport, with every algorithm
          struct Host : juce::AudioPlayHead
          {
              double bpm = 120.0, ppq = 0.0; bool playing = true;
              juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setTimeSignature (TimeSignature { 4, 4 }); p.setIsPlaying (playing); return p; }
          };
          const auto file = write (dir, "bucle120", [] { auto a = tone (48000.0, 4.0, 130.8128, 0.4f, true); for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (ch, i, a.getSample (ch, i) * std::exp (-(float) (i % 24000) / 6000.0f)); return a; }(), 48000.0);
          for (int warp = 0; warp < 5; ++warp)        // Auto, Beats, Complex, Complex Pro, Rubber Band
          {
              Host host; Bench b; b.proc.setPlayHead (&host);
              b.proc.loadSampleNow (file); b.wait(); b.set (P::PlayMode, 1.0f); b.set (P::LoopWarp, 1.0f); b.set (P::LoopSync, 1.0f); b.set (P::LoopPlay, 0.0f); b.set (P::LoopAlgo, (float) warp); b.wait(); b.proc.setNonRealtime (warp == 4);
              juce::String text; bool good = true; double loudest = -200.0;
              const auto run = [&] (double seconds, const juce::MidiBuffer& m, const std::function<void (double)>& each)
              {
                  const auto a = b.play (seconds, m, [&] (double at) { if (each) each (at); host.ppq += 128.0 / 48000.0 * host.bpm / 60.0; });
                  good = good && sound (a); loudest = std::max (loudest, top (a)); return a;
              };
              for (const double bpm : { 20.0, 60.0, 120.0, 240.0, 500.0, 999.0 })
              {
                  host.bpm = bpm; host.ppq = 0.0;
                  const auto a = run (2.0, key (true), {}); run (0.5, key (false), {});
                  text << (int) bpm << ": " << n1 (level (a)) << " dB; "; good = good && level (a) > -60.0;
              }
              run (4.0, key (true), [&] (double at) { host.bpm = 20.0 * std::pow (50.0, warp == 4 ? std::floor (at * 5.0) / 5.0 : at); });
              juce::Random rng (3);
              run (4.0, {}, [&] (double) { if (rng.nextInt (40) == 0) host.ppq = rng.nextFloat() * 64.0; if (rng.nextInt (80) == 0) host.playing = ! host.playing; });
              const double end = after (b, 3.0);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "M12: LOOP de 20 a 999 BPM, rampa y saltos, algoritmo " + juce::String (warp), text + "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (end));
              b.proc.setPlayHead (&b.head);
          }
      } },

    { "M15", [] (const juce::File& dir)
      {
          // 128 notes at the same sample, over and over, and 16 channels
          const auto file = write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.3f, true), 48000.0);
          for (int e = 0; e < 6; ++e)
              for (int mode = 0; mode < 3; ++mode)
              {
                  Bench b (48000.0, 64);
                  b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.set (P::PolyMode, (float) mode); b.wait(); b.hold();
                  bool good = true; double loudest = -200.0;
                  for (int i = 0; i < 12; ++i)
                  {
                      juce::MidiBuffer m; for (int n = 0; n < 128; ++n) m.addEvent (Midi::noteOn (1 + i % 16, n, (juce::uint8) (1 + (n * 7) % 127)), 0);
                      if (i % 3 == 2) for (int n = 0; n < 128; ++n) m.addEvent (Midi::noteOff (1 + i % 16, n), 0);
                      const auto a = b.play (0.1, m); good = good && sound (a); loudest = std::max (loudest, top (a));
                  }
                  const double end = after (b, 2.0);
                  check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "M15: 12 rafagas de 128 notas a la vez, motor " + juce::String (e) + ", modo " + juce::String (mode), "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (end) + " dB");
              }
      } },

    { "M16", [] (const juce::File& dir)
      {
          // Envelopes at nothing and at the most, and a key struck again at every sample
          const auto file = write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.3f, true), 48000.0);
          for (int e = 0; e < 6; ++e)
          {
              juce::String text; bool good = true; double loudest = -200.0, worst = -200.0; int silenced = 0;
              for (int k = 0; k < 4; ++k)
              {
                  Bench b (48000.0, 64);
                  b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait();
                  b.set (P::EnvLock, 1.0f); b.set (P::SustainType, (float) P::SustainHold);
                  for (const int p : { (int) P::AmpA, (int) P::AmpD, (int) P::AmpR, (int) P::E2A, (int) P::E2D, (int) P::E2R }) b.norm (p, k % 2 == 0 ? 0.0f : 1.0f);
                  b.norm (P::AmpCurve, k < 2 ? 0.0f : 1.0f); b.norm (P::AmpS, k % 2 == 0 ? 1.0f : 0.3f); b.norm (P::E2S, 1.0f);
                  juce::MidiBuffer m; for (int i = 0; i < 64; ++i) m.addEvent (i % 2 == 0 ? Midi::noteOn (1, 60, (juce::uint8) 100) : Midi::noteOff (1, 60), i);
                  for (int i = 0; i < 10; ++i) { const auto a = b.play (0.05, m); good = good && sound (a); loudest = std::max (loudest, top (a)); }
                  const auto a = b.play (0.5, key (true)); good = good && sound (a); loudest = std::max (loudest, top (a));
                  b.norm (P::AmpR, 0.0f);
                  worst = std::max (worst, after (b, k % 2 == 0 ? 1.0 : 30.0)); silenced += (int) b.proc.nonFiniteBlocks.load();
              }
              check (good && silenced == 0 && worst < -100.0, "M16: envolventes al minimo y al maximo, tecla repetida cada muestra, motor " + juce::String (e), "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (worst) + " dB");
          }
      } },

    { "M18", [] (const juce::File& dir)
      {
          // The 24 slots full of effects changing while a chord sounds; then all off: the dry note must come back
          const auto file = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.2f, true), 48000.0);
          for (const double rate : { 44100.0, 192000.0 })
          {
              Bench b (rate, 64);
              b.proc.loadSampleNow (file); b.wait(); b.hold();
              b.play (0.5);
              const auto before = b.play (0.6, key (true)); b.play (0.5, key (false)); after (b, 4.0);
              const auto twice = b.play (0.6, key (true)); b.play (0.5, key (false)); after (b, 4.0);     // (the control: the same note again, nothing touched)
              juce::Random rng (21); bool good = true; double loudest = -200.0;
              b.play (0.01, key (true));
              for (int round = 0; round < 60; ++round)
              {
                  for (int s = 0; s < P::numFxSlots; ++s)
                      if (round == 0 || rng.nextInt (4) == 0)
                      {
                          b.set (P::fxType (s), (float) (1 + rng.nextInt ((int) Fx::NumTypes - 1))); b.set (P::fxOn (s), 1.0f); b.set (P::fxMix (s), rng.nextFloat());
                          for (int k = 0; k < P::fxParamsPerSlot; ++k) b.norm (P::fxParam (s, k), rng.nextFloat());
                      }
                  b.set (P::FxBus1Send, rng.nextFloat()); b.set (P::FxBus2Send, rng.nextFloat());
                  const auto a = b.play (0.1); good = good && sound (a); loudest = std::max (loudest, top (a));
              }
              for (int s = 0; s < P::numFxSlots; ++s) { b.set (P::fxOn (s), 0.0f); b.set (P::fxType (s), 0.0f); }
              b.set (P::FxBus1Send, 0.0f); b.set (P::FxBus2Send, 0.0f);
              const double end = after (b, 4.0);
              const auto then = b.play (0.6, key (true));
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0 && apart (before, then) < std::max (-60.0, apart (before, twice) + 6.0), "M18: todos los huecos llenos y cambiando 60 veces, a " + juce::String ((int) rate) + " Hz",
                     "pico " + n1 (loudest) + " dBFS, bloques silenciados " + juce::String (b.proc.nonFiniteBlocks.load()) + ", al soltar " + n1 (end) + " dB; vaciados, la nota difiere " + n1 (apart (before, then)) + " dB (antes, consigo misma, " + n1 (apart (before, twice)) + ")");
          }
      } },

    { "M24", [] (const juce::File& dir)
      {
          // The valve with a tone of 5 kHz: its harmonics, and what is folded back (what is at no harmonic), by circuit and rate
          for (const double rate : allRates)
          {
              const double hz = 5003.0;
              const auto file = write (dir, "tono5k", [&] { Audio a (2, (int) (3.0 * rate)); for (int i = 0; i < a.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, 0.5f * (float) std::sin (2.0 * pi * hz * i / rate)); return a; }(), rate);
              for (int circuit = -1; circuit < 3; ++circuit)
              {
                  Bench b (rate, 128);
                  b.proc.loadSampleNow (file); b.wait(); b.hold();
                  b.set (P::MstLimiter, 0.0f); b.set (P::SnapC, 0.0f);
                  if (circuit >= 0) { b.set (P::MstValveOn, 1.0f); b.set (P::MstCircuit, (float) circuit); b.set (P::MstAmount, 100.0f); }
                  b.wait();
                  b.play (0.5, key (true));
                  const int n = (int) (0.5 * rate);
                  const auto a = b.play (0.6);
                  // where the tone really is, and then everything over 100 Hz that is not near a harmonic
                  double f0 = hz, best = -200.0;
                  for (double f = hz - 20.0; f < hz + 20.0; f += 0.5) if (const double p = partial (a, f, rate, 0, n); p > best) { best = p; f0 = f; }
                  double harm = -200.0, other = -200.0, otherAt = 0.0;
                  for (int h = 2; h * f0 < std::min (20000.0, 0.49 * rate); ++h) harm = std::max (harm, partial (a, h * f0, rate, 0, n));
                  for (double f = 100.0; f < std::min (20000.0, 0.49 * rate); f += 2.0) if (std::abs (f - f0 * std::round (f / f0)) > 60.0) if (const double p = partial (a, f, rate, 0, n); p > other) { other = p; otherAt = f; }
                  check (sound (a) && other - best < -60.0, "M24: " + juce::String (circuit < 0 ? "sin valvula" : "circuito " + juce::String (circuit) + " al 100 %") + ", 5 kHz a " + juce::String ((int) rate) + " Hz",
                         "armonicos " + n1 (harm - best) + " dB, lo que no es armonico " + n1 (other - best) + " dB (en " + juce::String ((int) otherAt) + " Hz)");
              }
          }
      } },

    { "M26", [] (const juce::File& dir)
      {
          // The delay each part of MASTER declares, against the one measured, at each rate
          for (const double rate : allRates)
          {
              const auto file = write (dir, "ruido", noise (rate, 2.0, 0.05f), rate);
              const auto run = [&] (int limiter, bool valve, int& told)
              {
                  Bench b (rate, 64);
                  b.proc.loadSampleNow (file); b.wait(); b.hold();
                  b.set (P::MstLimiter, (float) limiter); b.set (P::MstValveOn, valve ? 1.0f : 0.0f); b.set (P::MstAmount, 0.0f); b.wait();
                  b.play (0.4); told = b.proc.getLatencySamples();
                  return b.play (0.5, key (true));
              };
              int told0 = 0; const auto dry = run (0, false, told0);
              for (int k = 1; k < 6; ++k)
              {
                  int told = 0; const auto wet = run (k % 3, k >= 3, told);
                  double best = 0.0; int at = 0;
                  for (int d = 0; d < (int) (0.01 * rate); ++d)
                  {
                      double c = 0.0; for (int i = (int) (0.1 * rate); i < (int) (0.2 * rate); ++i) c += (double) dry.getSample (0, i) * wet.getSample (0, i + d);
                      if (std::abs (c) > best) { best = std::abs (c); at = d; }
                  }
                  const char* names[] = { "Apagado", "LIMITER", "DIRECT" };
                  check (std::abs (at - (told - told0)) <= 1, "M26: retardo de " + juce::String (names[k % 3]) + (k >= 3 ? " con valvula" : "") + " a " + juce::String ((int) rate) + " Hz",
                         "declara " + juce::String (told - told0) + " muestras, medido " + juce::String (at) + " (" + juce::String (at / rate * 1000.0, 3) + " ms)");
              }
          }
      } },

    { "M28", [] (const juce::File& dir)
      {
          // The meter of correlation against the one worked out here from the same output, with eight sounds
          juce::Random rng (9);
          for (int k = 0; k < 8; ++k)
          {
              Audio s (2, 48000 * 3);
              for (int i = 0; i < s.getNumSamples(); ++i)
              {
                  const double t = i / 48000.0, x = std::sin (2.0 * pi * 130.8128 * t), y = std::sin (2.0 * pi * 130.8128 * t + pi * k / 7.0);
                  s.setSample (0, i, 0.4f * (float) x); s.setSample (1, i, 0.4f * (float) (k == 7 ? rng.nextFloat() * 2.0f - 1.0f : y));
              }
              Bench b;
              b.proc.loadSampleNow (write (dir, "corr", s, 48000.0)); b.wait(); b.hold(); b.set (P::MonoBass, 0.0f);
              b.play (1.5, key (true));
              const auto a = b.play (0.3);
              double ll = 0.0, rr = 0.0, lr = 0.0; for (int i = 0; i < a.getNumSamples(); ++i) { const double l = a.getSample (0, i), r = a.getSample (1, i); ll += l * l; rr += r * r; lr += l * r; }
              const double real = lr / std::sqrt (ll * rr + 1.0e-20), shown = b.proc.correlationNow().value;
              check (std::abs (real - shown) < 0.05, "M28: correlacion con sonido " + juce::String (k), "calculada " + juce::String (real, 3) + ", la que ensena " + juce::String (shown, 3));
          }
      } },

    { "M30", [] (const juce::File& dir)
      {
          // The dice of FX and ARP, 2000 rolls with a chord sounding
          Bench b;
          b.proc.loadSampleNow (write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.3f, true), 48000.0)); b.wait();
          bool good = true; double loudest = -200.0;
          for (int i = 0; i < 2000; ++i)
          {
              i % 2 == 0 ? (void) b.proc.rollFx() : (void) b.proc.rollArp();
              const auto a = b.play (0.02, key (i % 8 < 5, 60 + i % 12)); good = good && sound (a); loudest = std::max (loudest, top (a));
          }
          for (int n = 60; n < 72; ++n) b.play (0.01, key (false, n));
          const double end = after (b, 40.0);
          check (good && b.proc.nonFiniteBlocks.load() == 0, "M30: 2000 tiradas de los dados de FX y ARP sonando", "pico " + n1 (loudest) + " dBFS, a los 40 s de soltar " + n1 (end) + " dB");
      } },

    { "M32", [] (const juce::File& dir)
      {
          // MIDI: 16 channels as MPE, a controller at every sample, long and odd messages
          const auto file = write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.3f, true), 48000.0);
          for (int e = 0; e < 6; ++e)
          {
              Bench b (48000.0, 64);
              b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold();
              juce::Random rng (e + 40); bool good = true; double loudest = -200.0;
              for (int i = 0; i < 200; ++i)
              {
                  juce::MidiBuffer m;
                  for (int s = 0; s < 64; ++s)
                  {
                      const int ch = 1 + rng.nextInt (16);
                      m.addEvent (Midi::controllerEvent (ch, rng.nextInt (120), rng.nextInt (128)), s);
                      m.addEvent (Midi::pitchWheel (ch, rng.nextInt (16384)), s);
                      m.addEvent (Midi::aftertouchChange (ch, rng.nextInt (128), rng.nextInt (128)), s);
                      if (rng.nextInt (16) == 0) m.addEvent (Midi::noteOn (ch, rng.nextInt (128), (juce::uint8) rng.nextInt (128)), s);
                      if (rng.nextInt (16) == 0) m.addEvent (Midi::noteOff (ch, rng.nextInt (128)), s);
                      if (rng.nextInt (64) == 0) { juce::uint8 x[600]; for (auto& v : x) v = (juce::uint8) rng.nextInt (128); m.addEvent (Midi::createSysExMessage (x, 1 + rng.nextInt (599)), s); }
                      if (rng.nextInt (64) == 0) m.addEvent (Midi::programChange (ch, rng.nextInt (128)), s);
                      if (rng.nextInt (64) == 0) { const juce::uint8 half[] = { 0x90, 60 }; m.addEvent (half, 1 + rng.nextInt (2), s); }        // (a message cut short)
                      if (rng.nextInt (64) == 0) { const juce::uint8 clock = (juce::uint8) (0xf8 + rng.nextInt (8)); m.addEvent (&clock, 1, s); }
                  }
                  const auto a = b.play (64.0 / 48000.0 * 8.0, m); good = good && sound (a); loudest = std::max (loudest, top (a));
              }
              const double end = after (b, 6.0);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "M32: 16 canales con mensajes en cada muestra, motor " + juce::String (e), "pico " + n1 (loudest) + " dBFS, al soltar todo " + n1 (end) + " dB");
          }
      } },

    { "M25", [] (const juce::File& dir)
      {
          // The ceiling of MASTER: nothing over it, at the samples and between them (eight points, a sinc of 64), by kind of sound and rate
          std::vector<std::array<double, 64>> sinc (8);
          for (int f = 0; f < 8; ++f)
              for (int k = 0; k < 64; ++k) { const double x = k - 31 - f / 8.0, w = std::abs (x) < 32.0 ? 0.5 + 0.5 * std::cos (pi * x / 32.0) : 0.0; sinc[(size_t) f][(size_t) k] = (std::abs (x) < 1.0e-9 ? 1.0 : std::sin (pi * x) / (pi * x)) * w; }
          const auto between = [&] (const Audio& a)
          {
              double most = 0.0;
              for (int ch = 0; ch < 2; ++ch)
                  for (int i = 32; i < a.getNumSamples() - 33; ++i)
                      if (const auto* x = a.getReadPointer (ch, i - 31); std::max (std::abs (x[31]), std::abs (x[32])) > 0.5 * most)
                          for (const auto& f : sinc) { double v = 0.0; for (int k = 0; k < 64; ++k) v += f[(size_t) k] * x[k]; most = std::max (most, std::abs (v)); }
              return dB (most);
          };
          const char* kinds[] = { "ruido", "40 Hz", "impulsos", "cuadrada 1 kHz", "11 kHz" };
          for (const double rate : allRates)
              for (int kind = 0; kind < 5; ++kind)
              {
                  Audio src (2, (int) (2.5 * rate)); juce::Random rng (3);
                  for (int i = 0; i < src.getNumSamples(); ++i)
                  {
                      const double t = i / rate;
                      const double v = kind == 0 ? rng.nextDouble() * 2.0 - 1.0 : kind == 1 ? std::sin (2.0 * pi * 40.0 * t) : kind == 2 ? (i % (int) (rate * 0.05) == 0 ? 1.0 : 0.0)
                                     : kind == 3 ? (std::sin (2.0 * pi * 1000.0 * t) > 0.0 ? 1.0 : -1.0) : std::sin (2.0 * pi * 11025.0 * t + 0.785);
                      for (int ch = 0; ch < 2; ++ch) src.setSample (ch, i, 0.99f * (float) v);
                  }
                  const auto file = write (dir, "techo", src, rate);
                  for (int mode = 1; mode < 3; ++mode)
                  {
                      Bench b (rate, 64);
                      b.proc.loadSampleNow (file); b.wait(); b.hold(); b.norm (P::Volume, 1.0f); b.set (P::MstLimiter, (float) mode);
                      juce::String text; double over = -200.0, overIn = -200.0; bool good = true;
                      for (const float ceiling : { -12.0f, -6.0f, -1.0f, -0.1f })
                      {
                          b.set (P::MstCeiling, ceiling);
                          juce::MidiBuffer m; for (const int n : { 60, 60, 60, 60 }) m.addEvent (Midi::noteOn (1, n, (juce::uint8) 127), 0);
                          const auto a = b.play (1.2, m); b.play (0.4, key (false)); good = good && sound (a);
                          over = std::max (over, top (a) - ceiling); overIn = std::max (overIn, between (a) - ceiling);
                          text << n1 (ceiling) << ": " << juce::String (top (a), 2) << " / " << juce::String (between (a), 2) << "; ";
                      }
                      check (good && over < 0.05 && overIn < 0.3, "M25: techo de " + juce::String (mode == 1 ? "LIMITER" : "DIRECT") + " con " + kinds[kind] + " a " + juce::String ((int) rate) + " Hz",
                             "se pasa " + juce::String (over, 2) + " dB en las muestras y " + juce::String (overIn, 2) + " entre ellas (techo: muestras / entre ellas) " + text);
                  }
              }
      } },

    { "M33", [] (const juce::File& dir)
      {
          // Where the notes of the arpeggiator and the turns of a synced LOOP fall, by the size of the host's block: a click as the sample
          // (at 120 a sixteenth is 6000 samples), and a bar the host repeats, with the delay the plugin declares taken off
          struct Host : juce::AudioPlayHead
          {
              double ppq = 0.0, bpm = 120.0;
              juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0); p.setTimeSignature (TimeSignature { 4, 4 }); p.setIsPlaying (true); return p; }
          };
          Audio click (2, 24000); click.clear();
          for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 480; ++i) click.setSample (ch, i, 0.8f * std::exp (-(float) i / 60.0f) * (float) std::cos (2.0 * pi * 3000.0 * i / 48000.0));
          const auto once = write (dir, "golpe", click, 48000.0);
          Audio four (2, 96000); four.clear();
          for (int beat = 0; beat < 4; ++beat) for (int ch = 0; ch < 2; ++ch) four.copyFrom (ch, beat * 24000, click, ch, 0, 24000);
          const auto loop = write (dir, "compas120", four, 48000.0);
          const auto onsets = [] (const Audio& a, int from)
          {
              std::vector<int> at; const float most = a.getMagnitude (0, from, a.getNumSamples() - from);
              for (int i = from; i < a.getNumSamples(); ++i) if (most > 1.0e-4f && std::abs (a.getSample (0, i)) > 0.3f * most && (at.empty() || i - at.back() > 3000)) at.push_back (i);
              return at;
          };
          for (int what = 0; what < 2; ++what)
              for (const double bpm : { 120.0, 133.7 })
              {
                  const int grid = what == 0 ? 4 : 1;                     // (clicks in a beat)
                  double firstLate = 0.0; bool have = false;
                  for (const int block : { 16, 32, 64, 128, 441, 512, 1024, 2048, 0 })        // (0: a different size each time, as FL and others do)
                  {
                      Host host; host.bpm = bpm; Bench b (48000.0, block == 0 ? 1024 : block);
                      b.proc.setPlayHead (&host);
                      b.proc.loadSampleNow (what == 0 ? once : loop); b.wait();
                      if (what == 0) { b.set (P::ArpOn, 1.0f); b.set (P::ArpRate, 9.0f); }
                      else { b.set (P::PlayMode, 1.0f); b.set (P::LoopWarp, 1.0f); b.set (P::LoopSync, 1.0f); b.set (P::LoopAlgo, 1.0f); b.set (P::LoopBpm, 120.0f); b.set (P::LoopBeats, 4.0f); }
                      b.wait(); b.play (0.2);
                      const int declared = b.proc.getLatencySamples(), total = (int) (8.0 * 48000.0);
                      Audio out (2, total + 2048), buf (std::max (2, b.proc.getTotalNumInputChannels()), 2048); out.clear();
                      juce::Random rng (5); std::vector<double> beats; beats.reserve ((size_t) total);
                      host.ppq = 0.0;
                      for (int done = 0; done < total;)
                      {
                          const int n = block == 0 ? 1 + rng.nextInt (1024) : block;
                          Audio view (buf.getArrayOfWritePointers(), buf.getNumChannels(), n); view.clear();
                          b.proc.processBlock (view, done == 0 ? *std::make_unique<juce::MidiBuffer> (key (true)) : *std::make_unique<juce::MidiBuffer>());
                          for (int ch = 0; ch < 2 && done + n <= out.getNumSamples(); ++ch) out.copyFrom (ch, done, view, ch, 0, n);
                          done += n; host.ppq = done / 48000.0 * bpm / 60.0;
                      }
                      const auto at = onsets (out, 48000);
                      double worst = 0.0, mean = 0.0; const double step = 48000.0 * 60.0 / bpm / grid;
                      for (const int i : at) { const double where = i - declared, late = where - std::round (where / step) * step; mean += late; worst = std::max (worst, std::abs (late)); }
                      mean /= std::max<size_t> (1, at.size());
                      double spread = 0.0; for (const int i : at) { const double where = i - declared; spread = std::max (spread, std::abs (where - std::round (where / step) * step - mean)); }
                      if (! have) { firstLate = mean; have = true; }
                      const int expected = (int) (7.0 * 48000.0 / step);
                      check (std::abs ((int) at.size() - expected) <= 1 && worst < 48.0 && std::abs (mean - firstLate) < 2.0,
                             "M33: " + juce::String (what == 0 ? "ARP a 1/16" : "LOOP con el host") + " a " + juce::String (bpm, 1) + " BPM, buffer " + (block == 0 ? juce::String ("cambiante") : juce::String (block)),
                             juce::String ((int) at.size()) + " golpes de " + juce::String (expected) + ", llegan de media " + juce::String (mean, 1) + " muestras tarde, varian " + juce::String (spread, 1) + ", el peor " + juce::String (worst / 48.0, 2) + " ms");
                      b.proc.setPlayHead (&b.head);
                  }
              }
      } },

    { "M13", [] (const juce::File& dir)
      {
          // Where the hits of a loop fall when it is stretched, by algorithm and tempo: a click on each beat of a bar at 120; the delay
          // declared is taken off. Late (+) or early (-) against the host's beat, in milliseconds.
          struct Host : juce::AudioPlayHead
          {
              double ppq = 0.0, bpm = 120.0;
              juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0); p.setTimeSignature (TimeSignature { 4, 4 }); p.setIsPlaying (true); return p; }
          };
          juce::Random rng (8);
          for (int material = 0; material < 2; ++material)        // a dry click; a drum with a body and noise under it
          {
              Audio four (2, 96000); four.clear();
              for (int beat = 0; beat < 4; ++beat)
                  for (int i = 0; i < 24000; ++i)
                  {
                      const double t = i / 48000.0;
                      const double v = material == 0 ? (i < 480 ? 0.8 * std::exp (-i / 60.0) * std::cos (2.0 * pi * 3000.0 * t) : 0.0)
                                                     : 0.7 * std::exp (-t * 18.0) * std::sin (2.0 * pi * 70.0 * t) + 0.5 * std::exp (-t * 200.0) * (rng.nextDouble() * 2.0 - 1.0) + 0.01 * (rng.nextDouble() * 2.0 - 1.0);
                      for (int ch = 0; ch < 2; ++ch) four.setSample (ch, beat * 24000 + i, (float) v);
                  }
              const auto file = write (dir, "compas120", four, 48000.0);
              const char* names[] = { "Auto", "Beats", "Complex", "Complex Pro", "Rubber Band" };
              for (int algo = 0; algo < 5; ++algo)
              {
                  juce::String text; double worst = 0.0;
                  for (const double bpm : { 60.0, 80.0, 100.0, 110.0, 120.0, 128.0, 140.0, 174.0, 240.0 })
                  {
                      Host host; host.bpm = bpm; Bench b (48000.0, 128);
                      b.proc.setPlayHead (&host); b.proc.loadSampleNow (file); b.wait();
                      b.set (P::PlayMode, 1.0f); b.set (P::LoopWarp, 1.0f); b.set (P::LoopSync, 1.0f); b.set (P::LoopAlgo, (float) algo); b.set (P::LoopBpm, 120.0f); b.set (P::LoopBeats, 4.0f);
                      b.proc.setNonRealtime (algo == 4); b.wait(); b.play (0.2);
                      const int declared = b.proc.getLatencySamples(); int done = 0; host.ppq = 0.0;
                      const auto out = b.play (9.0 * 60.0 / bpm, key (true), [&] (double) { host.ppq = done / 48000.0 * bpm / 60.0; done += 128; });
                      // each hit from the second beat on: where the first 1.5 ms over a third of its own peak begins
                      const double step = 48000.0 * 60.0 / bpm; double mean = 0.0, far = 0.0; int n = 0;
                      for (int beat = 1; beat < 8; ++beat)
                      {
                          const int from = (int) ((beat - 0.35) * step) + declared, to = std::min (out.getNumSamples(), (int) ((beat + 0.4) * step) + declared);
                          const float most = out.getMagnitude (0, from, to - from); if (most < 1.0e-4f) continue;
                          int i = from; while (i < to && std::abs (out.getSample (0, i)) < most / 3.0f) ++i;
                          const double late = (i - declared - beat * step) / 48.0; mean += late; far = std::abs (late) > std::abs (far) ? late : far; ++n;
                      }
                      text << (int) bpm << ": " << (n == 7 ? juce::String (mean / n, 2) + " (" + juce::String (far, 2) + ")" : juce::String (n) + " golpes de 7") << "; ";
                      worst = std::max (worst, n == 7 ? std::abs (far) : 99.0);
                      b.proc.setPlayHead (&b.head);
                  }
                  check (worst < 3.0, "M13: golpes de un LOOP a otro tempo, " + juce::String (names[algo]) + ", " + (material == 0 ? "chasquido" : "bombo con ruido"), "ms de media (el que mas) por BPM: " + text);
              }
          }
      } },

    { "M34", [] (const juce::File& dir)
      {
          // Every control of the plugin at once, a new value a block, with notes; then all of them back
          const auto file = write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.3f, true), 48000.0);
          for (const int block : { 32, 512 })
          {
              Bench b (48000.0, block);
              b.proc.loadSampleNow (file); b.wait(); b.hold(); b.play (0.3);
              const auto before = b.play (0.6, key (true)); b.play (0.4, key (false));
              std::vector<float> was; for (int p = 0; p < P::Count; ++p) was.push_back (b.par (p)->getValue());
              juce::Random rng (77); bool good = true; double loudest = -200.0;
              for (int i = 0; i < 24; ++i)
              {
                  const auto a = b.play (0.25, key (i % 2 == 0, 48 + i), [&] (double) { for (int p = 0; p < P::Count; ++p) b.norm (p, rng.nextFloat()); });
                  good = good && sound (a); loudest = std::max (loudest, top (a));
                  if (i % 6 == 0) b.wait();
              }
              for (int p = 0; p < P::Count; ++p) b.norm (p, was[(size_t) p]);
              b.wait();
              for (int p = 0; p < P::Count; ++p) b.norm (p, was[(size_t) p]);         // (a change of mode or an analysis sets the detected envelope, as it must)
              b.wait();
              for (int n = 48; n < 72; ++n) b.play (0.01, key (false, n));
              const double end = after (b, 8.0);
              const auto then = b.play (0.6, key (true));
              juce::StringArray moved; for (int p = 0; p < P::Count; ++p) if (std::abs (b.par (p)->getValue() - was[(size_t) p]) > 1.0e-4f) moved.add (P::defs()[(size_t) p].id);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0 && apart (before, then) < -50.0, "M34: los " + juce::String ((int) P::Count) + " mandos a la vez en cada bloque de " + juce::String (block),
                     "pico " + n1 (loudest) + " dBFS, bloques silenciados " + juce::String (b.proc.nonFiniteBlocks.load()) + ", al soltar " + n1 (end) + " dB; devueltos todos, la nota difiere " + n1 (apart (before, then)) + " dB" + (moved.isEmpty() ? "" : "; no vuelven: " + moved.joinIntoString (", ").substring (0, 200)));
          }
      } },
    };
    return all;
}
}

void modules (const juce::String& which, const juce::File& dir)
{
    for (const auto& [name, test] : moduleTests())
        if (which == "todos" || which == name)
        {
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            test (dir);
            std::printf ("%s: %.0f s\n", name, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0);
            std::fflush (stdout);
        }
}
