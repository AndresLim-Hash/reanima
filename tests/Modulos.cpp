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
        proc.serviceMessageThread();
        while (proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < 900000u) { juce::Thread::sleep (2); proc.serviceMessageThread(); }
        proc.serviceMessageThread();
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
