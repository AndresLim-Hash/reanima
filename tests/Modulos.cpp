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
#include "SampleLibrary.h"
#include "PatternPresets.h"
#include "StepFx.h"
#include "StepSeq.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>

void check (bool ok, const juce::String& what, const juce::String& detail);
double memoryMB();       // the memory this program holds; in Estres.cpp

namespace
{
using Audio = juce::AudioBuffer<float>;
using Midi = juce::MidiMessage;
constexpr double pi = juce::MathConstants<double>::pi;

double dB (double x) { return 20.0 * std::log10 (x + 1.0e-10); }

struct Head : juce::AudioPlayHead
{
    juce::int64 samples = 0;
    double rate = 48000.0, bpm = 120.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition ((double) samples / rate * bpm / 60.0);
        p.setTimeSignature (TimeSignature { 4, 4 });
        p.setTimeInSamples (samples);
        p.setIsPlaying (playing);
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
        static const auto limit = (juce::uint32) (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESPERA", "900").getIntValue() * 1000);
        const auto t0 = juce::Time::getMillisecondCounter();
        for (proc.serviceMessageThread(); proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < limit; proc.serviceMessageThread()) juce::Thread::sleep (2);
        if (proc.isLoading()) std::printf ("AVISO: la carga sigue tras %u s\n", limit / 1000u);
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
            if (head.playing) head.samples += n;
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
            // from each option to the next one
            if (spec.params[k].kind == Fx::ParamSpec::Choice)
                for (int o = 0; Fx::toNorm (spec.params[k], (float) o) < 0.999f && o < 40; ++o)
                    move (b, name + juce::String (spec.params[k].name) + " " + juce::String (o) + "-" + juce::String (o + 1), put, Fx::toNorm (spec.params[k], (float) o), Fx::toNorm (spec.params[k], (float) (o + 1)), false);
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
            if (! loaded) break;        // (a silent sample, or one under 64 frames, never ends loading: CARGA-02; the other levels would wait the same)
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

// The presets of a folder (always of copies, and copied again here): opened, saved as a project, opened from it, and saved as a preset
// from there: the same settings, the same data and the same level each time.
void presetFiles (const juce::File& from, const juce::File& dir)
{
    const auto file = write (dir, "tono_presets", tone (48000.0, 2.0, 130.8128, 0.4f, true), 48000.0);
    int n = 0, good = 0;
    for (const auto& f : from.findChildFiles (juce::File::findFiles, true, "*.reanimapreset"))
    {
        ++n;
        const auto copy = dir.getChildFile (juce::String (n) + "_" + f.getFileName()); f.copyFileTo (copy);
        Bench a; a.proc.loadSampleNow (file); a.wait();
        ReanimaProcessor::PresetLoad got; const bool opened = a.proc.loadPreset (copy, &got); a.wait(); a.play (0.05); a.wait();
        juce::MemoryBlock saved, again; a.proc.getStateInformation (saved);
        Bench o; o.proc.setStateInformation (saved.getData(), (int) saved.getSize()); o.wait(); o.play (0.05); o.wait(); o.proc.getStateInformation (again);
        juce::StringArray moved, other;
        for (int p = 0; p < (int) P::Count; ++p) { const auto& d = P::defs()[(size_t) p]; if (std::abs (a.get (p) - o.get (p)) > 1.0e-4f * std::max (1.0f, d.max - d.min)) moved.add (d.id); }
        const auto xa = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize()), xo = juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize());
        if (xa != nullptr && xo != nullptr) for (int k = 0; k < xa->getNumAttributes(); ++k) if (xo->getStringAttribute (xa->getAttributeName (k)) != xa->getAttributeValue (k)) other.add (xa->getAttributeName (k));
        const double la = level (a.play (1.5, key (true))), lo = level (o.play (1.5, key (true)));
        const bool same = copy.hasIdenticalContentTo (f), ok = opened && moved.isEmpty() && other.isEmpty() && same && a.proc.nonFiniteBlocks.load() == 0 && la > -70.0 && std::abs (la - lo) < 3.0;
        good += ok ? 1 : 0;
        std::printf ("PRESET|%d|%s|abre %s, sample %s|mandos distintos %d %s|datos distintos %s|nivel %.1f y %.1f\n", n, ok ? "bien" : "MIRAR", opened ? "si" : "no", got.sampleMissing ? "falta" : "bien",
                     moved.size(), moved.joinIntoString (", ").substring (0, 300).toRawUTF8(), other.isEmpty() ? "ninguno" : other.joinIntoString (", ").toRawUTF8(), la, lo); std::fflush (stdout);
    }
    check (n > 0 && good == n, "presets de una carpeta: se abren, se guardan en el proyecto y vuelven iguales", juce::String (good) + " de " + juce::String (n));
}

// What the plug-in plays, written whole (32-bit floats, left then right), so that two builds can be compared sample by sample
// (compara_huella.py): every sound with every engine, the loop's ways of playing, and the factory presets. A sound is analysed once,
// for all the engines, and then played each way; `first` and `last` count sounds (motores, loop) or presets (fabrica).
void prints (const juce::String& what, int first, int last, const juce::Array<juce::File>& files, const juce::File& to, const juce::File& dir)
{
    to.createDirectory();
    int written = 0;
    const auto keep = [&] (const juce::String& name, const Audio& a)
    {
        const auto f = to.getChildFile (juce::File::createLegalFileName (name) + ".f32"); f.deleteFile();
        juce::FileOutputStream o (f);
        for (int ch = 0; ch < 2; ++ch) o.write (a.getReadPointer (ch), sizeof (float) * (size_t) a.getNumSamples());
        ++written;
    };
    const auto notes = [] (Bench& b)
    {
        Audio out (2, (int) (2.5 * b.rate)); out.clear(); int n = 0;
        const auto add = [&] (const Audio& a) { for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, n, a, ch, 0, std::min (a.getNumSamples(), out.getNumSamples() - n)); n += a.getNumSamples(); };
        juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0); add (b.play (0.75, m));
        m.clear(); m.addEvent (juce::MidiMessage::noteOn (1, 67, 0.5f), 0); m.addEvent (juce::MidiMessage::noteOn (1, 48, 1.0f), 3); add (b.play (0.75, m));
        m.clear(); for (const int k : { 48, 60, 67 }) m.addEvent (juce::MidiMessage::noteOff (1, k), 0); add (b.play (1.0, m));
        m.clear(); m.addEvent (juce::MidiMessage::allSoundOff (1), 0); b.play (0.5, m);
        return out;
    };
    const auto settle = [] (Bench& b) { b.wait(); b.play (0.05); b.wait(); };
    if (what == "motores" || what == "loop")
        for (int k = first; k < std::min (last, files.size()); ++k)
            for (int modern = what == "loop" ? 1 : 0; modern < 2; ++modern)
            {
                const auto name = files[k].getFileNameWithoutExtension() + (modern == 1 ? "_nuevo" : "_clasico");
                Bench b;
                // LOOP: what Rubber Band prepares behind comes in when it is ready, sooner or later; offline it is waited for (27-12-2026)
                b.proc.setNonRealtime (juce::SystemStats::getEnvironmentVariable ("REANIMA_SINTIEMPO", "0") == "1");
                b.set (P::NewEngines, (float) modern); b.proc.loadSampleNow (files[k]); b.wait();
                b.set (P::NewEngines, (float) modern); b.set (P::Engine, (float) P::EngineReenvelope); settle (b);        // (all the engines' analysis)
                if (what == "loop") { b.set (P::PlayMode, (float) P::PlayLoop); settle (b); }
                for (int e = 0; e < 6; ++e)
                {
                    b.set (P::Engine, (float) e); settle (b);
                    if (what == "motores") { keep (name + "_motor" + juce::String (e), notes (b)); continue; }
                    for (int kind = 0; kind < 6; ++kind)         // the five qualities, then the slices
                    {
                        b.set (P::LoopKind, kind == 5 ? (float) P::LoopSlice : 0.0f); b.set (P::LoopAlgo, (float) (kind % 5)); settle (b);
                        keep (name + "_loop" + juce::String (kind) + "_motor" + juce::String (e), notes (b));
                    }
                }
                std::printf ("  %s\n", name.toRawUTF8()); std::fflush (stdout);
            }
    else
    {
        const auto file = write (dir, "tono_huella", tone (48000.0, 2.0, 130.8128, 0.4f, true), 48000.0);
        std::unique_ptr<Bench> b;
        for (int i = first; i < std::min (last, (int) Factory::presets().size()); ++i)
        {
            if ((i - first) % 15 == 0) { b = std::make_unique<Bench>(); b->proc.loadSampleNow (file); settle (*b); }
            b->proc.applyFactoryPreset (i); settle (*b);
            keep ("fabrica_" + juce::String (i).paddedLeft ('0', 3), notes (*b));
        }
    }
    check (written > 0, "huella: escrita", juce::String (written) + " piezas de " + what);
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

    { "M02", [] (const juce::File& dir)
      {
          // EDIT: 120 edits at random with impossible bounds among them, sounding; all undone and all made again, to the bit
          {
              Bench b; b.proc.loadSampleNow (write (dir, "tono130", tone (48000.0, 2.0, 130.8128, 0.3f, true), 48000.0)); b.wait();
              const auto now = [&] { return b.proc.getSample()->audio; };
              Audio start; start.makeCopyOf (now()); juce::Random rng (6); int made = 0, refused = 0; bool good = true;
              for (int i = 0; i < 120; ++i)
              {
                  const int n = now().getNumSamples();
                  const int from = rng.nextInt (8) == 0 ? -5000 : rng.nextInt (n), to = rng.nextInt (8) == 0 ? n + 90000 : rng.nextInt (6) == 0 ? from - 10 : from + rng.nextInt (4000);
                  const auto what = (ReanimaProcessor::Edit) rng.nextInt (11);
                  if (now().getNumSamples() > 60 * 48000 && what == ReanimaProcessor::Edit::Paste) continue;
                  b.proc.edit (what, from, to, what == ReanimaProcessor::Edit::Gain ? rng.nextFloat() * 12.0f - 6.0f : 0.0f) ? ++made : ++refused;
                  b.play (0.02, key (i % 2 == 0)); b.wait(); good = good && sound (b.play (0.05));
              }
              b.play (1.2); b.wait(); Audio end; end.makeCopyOf (now());
              const auto same = [] (const Audio& x, const Audio& y) { if (x.getNumSamples() != y.getNumSamples()) return false; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < x.getNumSamples(); ++i) if (x.getSample (ch, i) != y.getSample (ch, i)) return false; return true; };
              int back = 0, on = 0;
              while (b.proc.canUndo() && back < 400) { b.proc.undo(); b.wait(); ++back; } const bool first = same (start, now());
              while (b.proc.canRedo() && on < 400) { b.proc.redo(); b.wait(); ++on; } const bool last = same (end, now());
              check (good && b.proc.nonFiniteBlocks.load() == 0 && first && last && back == on, "M02: 120 ediciones al azar sonando, deshechas y rehechas todas",
                     juce::String (made) + " hechas, " + juce::String (refused) + " rechazadas; deshacer " + juce::String (back) + " veces: " + (first ? "el sample del principio, bit a bit" : "NO vuelve al principio (" + juce::String (start.getNumSamples()) + " -> " + juce::String (now().getNumSamples()) + " muestras tras rehacer)") + "; rehacer " + juce::String (on) + ": " + (last ? "el del final" : "NO llega al final"));
          }
          // its edges (Inicio, Final, the loop's and the fades) anywhere at every block, with each engine and the sample straight or reversed
          for (int e = 0; e < 6; ++e)
          {
              Bench b (48000.0, 64); b.proc.loadSampleNow (write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.3f, true), 48000.0)); b.wait(); b.set (P::Engine, (float) e); b.wait();
              juce::Random rng (e + 5); bool good = true; double loudest = -200.0;
              for (int i = 0; i < 40; ++i)
              {
                  if (i % 10 == 9) b.set (P::Reverse, (i / 10) % 2 == 0 ? 1.0f : 0.0f);
                  if (i % 7 == 0) { b.set (P::LoopOn, (float) rng.nextInt (2)); b.set (P::SustainMode, (float) rng.nextInt (3)); }
                  const auto a = b.play (0.25, key (i % 3 != 2, 48 + i % 24), [&] (double) { for (const int p : { (int) P::StartPos, (int) P::EndPos, (int) P::LoopStart, (int) P::LoopEnd, (int) P::LoopXfade, (int) P::FadeIn, (int) P::FadeOut }) b.norm (p, rng.nextInt (4) == 0 ? (float) rng.nextInt (2) : rng.nextFloat()); });
                  good = good && sound (a); loudest = std::max (loudest, top (a));
              }
              for (int n = 48; n < 72; ++n) b.play (0.003, key (false, n));
              const double end = after (b, 8.0);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "M02: bordes del sample y del bucle a saltos en cada bloque, motor " + juce::String (e), "pico " + n1 (loudest) + " dBFS, bloques silenciados " + juce::String (b.proc.nonFiniteBlocks.load()) + ", al soltar " + n1 (end) + " dB");
          }
      } },

    { "MOTORES", [] (const juce::File& dir)
      {
          // What each engine makes of the same held note: is it in tune over the keyboard, does it keep its level for 20 s, has it an offset,
          // does it lose level in mono (the sample has the same in both sides)?
          Audio src = tone (48000.0, 4.0, 130.8128, 0.3f, true); src.copyFrom (1, 0, src, 0, 0, src.getNumSamples());
          const auto file = write (dir, "mono130", src, 48000.0);
          for (int e = 0; e < 6; ++e)
          {
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.set (P::UniDetune, 0.0f);
              juce::String text; double worst = 0.0;
              for (int n = 36; n <= 96; n += 12)
              {
                  b.play (0.8, key (true, n)); const auto a = b.play (e == P::EngineDrone ? 6.0 : 1.0); b.play (0.6, key (false, n));
                  const double want = 130.8128 * std::pow (2.0, (n - 60) / 12.0); double best = -200.0, at = 0.0;
                  // (key 60 plays the sample as it is, a C of 130.8 Hz)
                  double mass = 0.0, turn = 0.0;        // (engine F is a band around the note, not a line: where its energy is centred)
                  for (int c = -240; c <= 240; c += n < 60 ? 4 : n < 80 ? 2 : 1) { const double p = partial (a, want * std::pow (2.0, c / 1200.0), 48000.0, 0, a.getNumSamples()), w = std::pow (10.0, p / 10.0); mass += w; turn += w * c; best = std::max (best, p); }
                  at = turn / mass;
                  text << n << ": " << n1 (at) << " (" << n1 (best) << " dB, todo " << n1 (level (a)) << "); "; if (best > -60.0) worst = std::max (worst, std::min (std::abs (at), std::abs (want * (std::pow (2.0, at / 1200.0) - 1.0)) < 0.5 ? 0.0 : 999.0)); else worst = 999.0;
              }
              check (worst < 7.0, "MOTORES: afinado de 36 a 96, motor " + juce::String (e), "centesimas de semitono (nivel del fundamental): " + text);
              b.play (0.5, key (true, 60)); std::vector<double> levels; double offset = 0.0, mono = 0.0; Audio all (2, 0);
              for (int s = 0; s < 20; ++s) { const auto a = b.play (1.0); levels.push_back (level (a)); double dc = 0.0, l = 0.0, m = 0.0; for (int i = 0; i < a.getNumSamples(); ++i) { const double x = a.getSample (0, i), y = a.getSample (1, i); dc += x; l += 0.5 * (x * x + y * y); m += 0.25 * (x + y) * (x + y); } offset = std::max (offset, std::abs (dc / a.getNumSamples())); mono = std::min (mono, 10.0 * std::log10 ((m + 1e-20) / (l + 1e-20))); }
              const double low = *std::min_element (levels.begin(), levels.end()), high = *std::max_element (levels.begin(), levels.end());
              const double end = after (b, 3.0);
              check (high - low < 3.0 && dB (offset) < -60.0 && mono > -3.0 && end < -100.0, "MOTORES: una nota 20 s, motor " + juce::String (e),
                     "nivel de " + n1 (low) + " a " + n1 (high) + " dB (primer segundo " + n1 (levels.front()) + ", ultimo " + n1 (levels.back()) + "), continua " + n1 (dB (offset)) + " dB, en mono pierde " + n1 (-mono) + " dB, al soltar " + n1 (end));
          }
      } },

    { "CARGA", [] (const juce::File& dir)
      {
          // 32 notes of each engine with everything of its own at the top, at 96 and 192 kHz in blocks of 64; and its hardest case (E 200 grains, F bursts)
          for (const double rate : { 96000.0, 192000.0 })
          {
              const auto file = write (dir, "tono130", tone (rate, 3.0, 130.8128, 0.2f, true), rate);
              for (int e = 0; e < 6; ++e)
              {
                  Bench b (rate, 64); b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold();
                  b.set (P::Unison, e == P::EngineGranular ? 2.0f : 4.0f); b.set (P::GrainDensity, 200.0f); b.set (P::Partials, 1.0e6f); b.set (P::GrainPitch, 12.0f);
                  bool good = true; double loudest = -200.0, slow = 0.0; juce::Random rng (e + 60);
                  for (int round = 0; round < 6; ++round)
                  {
                      juce::MidiBuffer m; for (int k = 0; k < 32; ++k) m.addEvent (Midi::noteOn (1, 30 + rng.nextInt (70), (juce::uint8) 100), k);
                      const auto t0 = juce::Time::getMillisecondCounterHiRes(); const auto a = b.play (0.5, m); slow = std::max (slow, (juce::Time::getMillisecondCounterHiRes() - t0) / 500.0);
                      good = good && sound (a); loudest = std::max (loudest, top (a));
                      if (round % 2 == 1) { juce::MidiBuffer off; off.addEvent (Midi::allNotesOff (1), 0); b.play (0.05, off); }
                  }
                  const double end = after (b, 6.0);
                  check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "CARGA: 32 notas a la vez con todo, motor " + juce::String (e) + " a " + juce::String ((int) rate) + " Hz, bloques de 64",
                         "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (end) + " dB (tiempo por segundo de sonido, con el equipo ocupado: " + juce::String (slow, 2) + ")");
              }
          }
      } },

    { "M08", [] (const juce::File& dir)
      {
          // Engine D's three parts: each alone (the others at -24 dB), and the three added against the whole
          Audio src = tone (48000.0, 3.0, 130.8128, 0.25f, true); const auto hiss = noise (48000.0, 3.0, 0.02f);
          for (int ch = 0; ch < 2; ++ch) { src.addFrom (ch, 0, hiss, ch, 0, src.getNumSamples()); for (int i = 0; i < 400; ++i) src.addSample (ch, i, 0.5f * std::exp (-(float) i / 60.0f) * (float) std::cos (2.0 * pi * 4000.0 * i / 48000.0)); }
          const auto file = write (dir, "partes", src, 48000.0);
          const auto run = [&] (float a, float b2, float c)
          {
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) P::EngineHybrid); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f);
              b.set (P::ToneGain, a); b.set (P::TransientGain, b2); b.set (P::AirGain, c); b.play (0.3); return b.play (2.0, key (true));
          };
          const auto whole = run (0, 0, 0), again = run (0, 0, 0), t = run (0, -24, -24), h = run (-24, 0, -24), n = run (-24, -24, 0);
          Audio sum; sum.makeCopyOf (t); for (int ch = 0; ch < 2; ++ch) { sum.addFrom (ch, 0, h, ch, 0, sum.getNumSamples()); sum.addFrom (ch, 0, n, ch, 0, sum.getNumSamples()); }
          // (each run also carries the two others 24 dB down: 1 + 2 x 0.063 of each part in the sum)
          sum.applyGain ((float) (1.0 / (1.0 + 2.0 * std::pow (10.0, -24.0 / 20.0))));
          const double self = colour (whole, again), c = colour (whole, sum);
          check (c < std::max (1.5, self + 1.0), "M08: Tono, Golpe y Ruido sumados dan el sonido entero", "por octavas, hasta " + n1 (c) + " dB (el entero consigo mismo, " + n1 (self) + "); solos: tono " + n1 (level (t)) + ", golpe " + n1 (level (h)) + ", ruido " + n1 (level (n)) + ", entero " + n1 (level (whole)) + " dB; la resta " + n1 (apart (whole, sum)) + " dB (consigo mismo " + n1 (apart (whole, again)) + ")");
      } },

    { "M14", [] (const juce::File& dir)
      {
          // Slices by hand, 1 to the most (128): does each key play its own piece, from its start, and nothing else? Then the dice of the order while it sounds
          const auto src = noise (48000.0, 8.0, 0.4f, 31); const auto file = write (dir, "ruido8", src, 48000.0);
          for (const int count : { 1, 2, 16, 64, 128 })
          {
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::PlayMode, 1.0f); b.set (P::LoopKind, 1.0f); b.set (P::SliceShot, 0.0f); b.set (P::LoopPlay, 0.0f); b.set (P::MonoBass, 0.0f); b.set (P::MstLimiter, 0.0f); b.set (P::LoopWarp, 0.0f);
              std::vector<int> marks; for (int i = 1; i < count; ++i) marks.push_back ((int) ((juce::int64) i * src.getNumSamples() / count));
              b.proc.setSliceMarks (marks); b.wait(); b.play (0.3);
              const auto points = b.proc.getSlices(); const int first = P::sliceFirstKey (b.get (P::SliceStart), count); int right = 0; juce::String bad;
              for (int i = 0; i < count; ++i)
              {
                  const int from = (int) ((juce::int64) i * src.getNumSamples() / count), look = std::min (1500, src.getNumSamples() / count - 200);
                  const auto a = b.play (0.06, key (true, first + i)); b.play (0.3 + 8.0 / count, key (false, first + i));        // (a slice plays to its end)
                  double best = 0.0; int where = 0; const auto& loaded = b.proc.getSample()->audio;
                  for (int d = 0; d < 260; ++d) { double x = 0.0, y = 0.0, z = 0.0; for (int k = 300; k < look; ++k) { const double p = loaded.getSample (0, std::min (loaded.getNumSamples() - 1, from + k)), q = a.getSample (0, std::min (a.getNumSamples() - 1, k + d)); x += p * q; y += p * p; z += q * q; } if (const double r = x / std::sqrt (y * z + 1.0e-20); r > best) { best = r; where = d; } }
                  if (best > 0.95) ++right; else if (bad.length() < 120) bad << i + 1 << " (" << juce::String (best, 2) << " a " << where << "), ";
              }
              const double end = after (b, 3.0);
              check (right == count && end < -100.0, "M14: " + juce::String (count) + " trozos a mano, cada tecla el suyo", juce::String (right) + " de " + juce::String (count) + " bien (cortes que dice: " + juce::String ((int) points.size()) + ", primera tecla " + juce::String (first) + "), al soltar " + n1 (end) + " dB. Mal: " + bad);
          }
          Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::PlayMode, 1.0f); b.set (P::LoopKind, 1.0f); juce::Random rng (12); bool good = true; double loudest = -200.0;
          for (int i = 0; i < 300; ++i)
          {
              if (i % 3 == 0) { auto order = b.proc.getSliceOrder(); if (order.empty()) for (int k = 0; k < (int) b.proc.getSlices().size(); ++k) order.push_back (k); for (int k = (int) order.size(); k > 1; --k) std::swap (order[(size_t) k - 1], order[(size_t) rng.nextInt (k)]); b.proc.setSliceOrder (order); }
              if (i % 10 == 0) b.norm (P::SliceBy, rng.nextFloat()); if (i % 7 == 0) b.norm (P::SliceSensitivity, rng.nextFloat()); if (i % 11 == 0) b.norm (P::SliceDivision, rng.nextFloat()); if (i % 40 == 0) b.set (P::SliceShot, (float) rng.nextInt (2));
              if (i % 50 == 49) b.wait();
              const auto a = b.play (0.05, key (i % 4 != 3, 60 + i % 32)); good = good && sound (a); loudest = std::max (loudest, top (a));
          }
          for (int n = 60; n < 92; ++n) b.play (0.003, key (false, n));
          const double end = after (b, 8.0);
          check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "M14: orden, cortes y ONE SHOT cambiando 300 veces sonando", "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (end) + " dB");
      } },

    { "M17", [] (const juce::File& dir)
      {
          // TIMBRE anywhere at every block with each engine and mechanism; put back, the same note
          const auto file = write (dir, "tono130", tone (48000.0, 4.0, 130.8128, 0.3f, true), 48000.0);
          const int knobs[] = { P::Bow, P::RelDark, P::VelBright, P::RelNoise, P::Breath, P::Punch, P::Variation, P::Bits, P::Downsample, P::MechDown, P::MechUp, P::MechAdapt, P::BedLife, P::GrainShape, P::ToneGain, P::AirGain, P::TransientGain, P::TransientMs, P::NoiseLevel, P::Partials, P::VibDepth, P::VibRate, P::Flatten, P::SustainMotion };
          for (int e = 0; e < 6; ++e)
          {
              Bench b (48000.0, 64); b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold(); b.play (0.3);
              const auto before = b.play (1.0, key (true)); b.play (1.5, key (false)); double sameColour = 0.0;
              for (int i = 0; i < 6; ++i) { const auto twice = b.play (1.0, key (true)); b.play (1.5, key (false)); sameColour = std::max (sameColour, colour (before, twice)); }
              std::vector<float> was; for (int p = 0; p < P::Count; ++p) was.push_back (b.par (p)->getValue());
              juce::Random rng (e + 70); bool good = true; double loudest = -200.0;
              for (int i = 0; i < 80; ++i)
              {
                  if (i % 4 == 0) b.norm (P::MechType, rng.nextFloat()); if (i % 9 == 0) b.norm (P::WarpMode, rng.nextFloat()); if (i % 13 == 0) b.norm (P::MechPerHit, rng.nextFloat());
                  const auto a = b.play (0.15, key (i % 3 != 2, 36 + i % 60), [&] (double) { for (const int p : knobs) if (rng.nextInt (3) == 0) b.norm (p, rng.nextInt (3) == 0 ? (float) rng.nextInt (2) : rng.nextFloat()); });
                  good = good && sound (a); loudest = std::max (loudest, top (a));
              }
              for (int p = 0; p < P::Count; ++p) b.norm (p, was[(size_t) p]);
              b.wait(); for (int n = 36; n < 96; ++n) b.play (0.003, key (false, n)); const double end = after (b, 8.0);
              for (int p = 0; p < P::Count; ++p) b.norm (p, was[(size_t) p]);
              const auto then = b.play (1.0, key (true)); const double c = colour (before, then);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0 && c < sameColour + 1.0, "M17: TIMBRE a saltos en cada bloque, motor " + juce::String (e), "pico " + n1 (loudest) + " dBFS, al soltar " + n1 (end) + " dB; devuelto, por octavas difiere " + n1 (c) + " dB (consigo misma, " + n1 (sameColour) + ")");
          }
      } },

    { "M19", [] (const juce::File& dir)
      {
          // The dry sound and the buses together: an empty bus must add up without a comb (+6 dB everywhere); then with each effect in it at Mix 0,
          // and with the MASTER's delay on
          const auto file = write (dir, "ruido", noise (48000.0, 4.0, 0.05f), 48000.0);
          const auto thirds = [] (const Audio& a, const Audio& b2)
          {
              constexpr int order = 13, size = 1 << order; juce::dsp::FFT fft (order); juce::dsp::WindowingFunction<float> w ((size_t) size, juce::dsp::WindowingFunction<float>::hann);
              std::array<std::vector<double>, 2> e; for (auto& v : e) v.assign (28, 0.0); std::vector<float> d ((size_t) size * 2);
              for (int k = 0; k < 2; ++k) { const auto& x = k == 0 ? a : b2; for (int from = 0; from + size <= x.getNumSamples(); from += size / 2) { std::fill (d.begin(), d.end(), 0.0f); std::copy_n (x.getReadPointer (0, from), size, d.data()); w.multiplyWithWindowingTable (d.data(), (size_t) size); fft.performFrequencyOnlyForwardTransform (d.data());
                  for (int i = 1; i < size / 2; ++i) if (const int band = (int) std::floor (3.0 * std::log2 (i * 48000.0 / size / 40.0)); band >= 0 && band < 27) e[(size_t) k][(size_t) band] += (double) d[(size_t) i] * d[(size_t) i]; } }
              double low = 100.0, high = -100.0; for (int i = 0; i < 26; ++i) { const double r = 10.0 * std::log10 ((e[1][(size_t) i] + 1e-12) / (e[0][(size_t) i] + 1e-12)); low = std::min (low, r); high = std::max (high, r); } return std::pair<double, double> (low, high);
          };
          for (int type = 0; type < (int) Fx::NumTypes; ++type)
          {
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.play (0.3);
              const auto dry = b.play (2.0, key (true)); b.play (0.5, key (false));
              if (type > 0) { b.proc.setFxSlotType (P::fxMainSlots, type); b.set (P::fxOn (P::fxMainSlots), 1.0f); b.set (P::fxMix (P::fxMainSlots), 0.0f); }
              b.norm (P::FxBus1Send, 1.0f); b.play (1.0); const auto both = b.play (2.0, key (true)); const double gain = level (both) - level (dry); const auto [low, high] = thirds (dry, both);
              std::printf ("  BUS|%s con Mix 0|nivel %+.2f dB|por tercios de octava de %+.2f a %+.2f dB\n", type == 0 ? "vacio" : P::u8 (Fx::spec (type).name).toRawUTF8(), gain, low, high); std::fflush (stdout);
              check (sound (both) && high - low < 1.0, "M19: directo mas BUS 1 con " + (type == 0 ? juce::String ("nada") : P::u8 (Fx::spec (type).name) + " a Mix 0") + ", sin peine", "nivel " + n1 (gain) + " dB, por tercios de " + n1 (low) + " a " + n1 (high) + " dB");
          }
      } },

    { "M20", [] (const juce::File& dir)
      {
          // STEP FX: neutral is as off; each of its effects drawn at random over a full rack, the transport stopped halfway, then silence
          const auto file = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.25f, true), 48000.0);
          { Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); b.play (0.5); for (int i = 0; i < 2; ++i) { b.play (1.0, key (true)); b.play (0.5, key (false)); b.play (0.5); } const auto off = b.play (1.0, key (true)); b.play (0.5, key (false)); b.play (0.5); const auto off2 = b.play (1.0, key (true)); b.play (0.5, key (false)); b.set (P::StepFxOn, 1.0f); b.play (0.5); const auto on = b.play (1.0, key (true));
            write (dir, "sin", off, 48000.0); write (dir, "con", on, 48000.0); Audio d; d.makeCopyOf (off); int at = 0; for (int i = 0; i < d.getNumSamples(); ++i) if (std::abs (off.getSample (0, i) - on.getSample (0, i)) > std::abs (off.getSample (0, at) - on.getSample (0, at))) at = i;
            std::printf ("  sin STEP FX, consigo misma %.1f dB; la mayor diferencia, en la muestra %d: %.5f contra %.5f\n", apart (off, off2), at, off.getSample (0, at), on.getSample (0, at));
            check (apart (off, on) < std::max (-100.0, apart (off, off2) + 1.0), "M20: STEP FX encendido sin nada dibujado no cambia el sonido", "difiere " + n1 (apart (off, on)) + " dB (la misma nota dos veces sin el, " + n1 (apart (off, off2)) + ")"); }
          for (int target = 1; target < StepFx::numTargets; ++target)
          {
              Bench b (48000.0, 128); b.proc.loadSampleNow (file); b.wait(); b.hold(); juce::Random rng (target);
              for (int s = 0; s < P::fxMainSlots; ++s) { b.proc.setFxSlotType (s, 1 + rng.nextInt (12)); b.set (P::fxOn (s), 1.0f); }
              b.set (P::StepFxOn, 1.0f); bool good = true; double loudest = -200.0;
              for (int round = 0; round < 6; ++round)
              {
                  StepFx::Pattern p; for (int lane = 0; lane < StepFx::numLanes; ++lane) { p.lane[(size_t) lane].target = lane == 0 ? target : 1 + rng.nextInt (StepFx::numTargets - 1); p.lane[(size_t) lane].rate = rng.nextInt (StepFx::numRates); p.lane[(size_t) lane].length = 1 + rng.nextInt (StepFx::maxSteps); p.lane[(size_t) lane].glide = rng.nextFloat(); p.lane[(size_t) lane].swing = rng.nextFloat(); StepFx::generate (p, lane, rng); }
                  b.proc.setStepFxPattern (p); b.set (P::StepFxStart, (float) rng.nextInt (3));
                  const auto a = b.play (0.7, key (true, 48 + round)); good = good && sound (a); loudest = std::max (loudest, top (a));
                  b.head.playing = round % 2 == 0;
                  const auto c = b.play (0.3); good = good && sound (c); loudest = std::max (loudest, top (c));
              }
              b.head.playing = false; for (int n = 48; n < 54; ++n) b.play (0.01, key (false, n));
              const double end = after (b, 25.0);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -90.0, "M20: STEP FX " + P::u8 (StepFx::targetName (target)) + " con el rack lleno, parar y seguir", "pico " + n1 (loudest) + " dBFS, a los 25 s de soltar " + n1 (end) + " dB");
          }
      } },

    { "M21", [] (const juce::File& dir)
      {
          // ARP and SEQ with 32 keys down, the tempo running from 20 to 400 and back, every control of theirs moving; nothing may stay sounding
          Audio blip = tone (48000.0, 0.4, 261.6256, 0.3f); const auto file = write (dir, "corto", blip, 48000.0);
          for (int seq = 0; seq < 2; ++seq)
              for (int chd = 0; chd < 2; ++chd)
              {
                  Bench b (48000.0, 64); b.proc.loadSampleNow (file); b.wait(); b.set (P::ArpOn, 1.0f); b.set (P::ArpMode, (float) seq); b.set (P::ChdOn, (float) chd); b.set (P::AmpR, 50.0f);
                  juce::Random rng (seq * 2 + chd + 80); bool good = true; double loudest = -200.0;
                  for (int i = 0; i < 60; ++i)
                  {
                      juce::MidiBuffer m; for (int k = 0; k < 32; ++k) if (i % 6 == 0) m.addEvent (Midi::noteOn (1, 36 + k * 2, (juce::uint8) 100), k);
                      if (i % 6 == 4) for (int k = 0; k < 32; ++k) m.addEvent (Midi::noteOff (1, 36 + k * 2), k);
                      if (i % 5 == 0) { StepSeq::Pattern p; StepSeq::generate (p, -1, rng.nextFloat(), rng); b.proc.setSeqPattern (p); }
                      const auto a = b.play (0.25, m, [&] (double at) { b.head.bpm = 20.0 + 380.0 * std::abs (2.0 * ((i % 10 + at) / 10.0) - 1.0);
                          if (rng.nextInt (20) == 0) b.norm (P::ArpRate + rng.nextInt (P::ArpDensity - P::ArpRate + 1), rng.nextFloat()); if (rng.nextInt (30) == 0) b.norm (P::ArpStyle, rng.nextFloat()); if (chd && rng.nextInt (20) == 0) { const int p = P::ChdMode + rng.nextInt (P::ChdOctave - P::ChdMode + 1); b.norm (p, rng.nextFloat()); } if (rng.nextInt (300) == 0) b.head.playing = ! b.head.playing; });
                      good = good && sound (a); loudest = std::max (loudest, top (a));
                  }
                  b.set (P::ArpLatch, 0.0f); b.head.playing = true; for (int k = 0; k < 32; ++k) b.play (0.003, key (false, 36 + k * 2));
                  const double end = after (b, 6.0);
                  check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "M21: " + juce::String (seq ? "SEQ" : "ARP") + (chd ? " con CHD" : "") + ", 32 teclas, tempo de 20 a 400 en rampa y sus mandos moviendose", "pico " + n1 (loudest) + " dBFS, a los 6 s de soltar " + n1 (end) + " dB");
              }
      } },

    { "M22", [] (const juce::File& dir)
      {
          // CHD: every control of it at random between the key's going down and up, 400 chords; nothing may stay sounding
          Bench b (48000.0, 64); b.proc.loadSampleNow (write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.2f, true), 48000.0)); b.wait(); b.hold(); b.set (P::ChdOn, 1.0f);
          juce::Random rng (22); bool good = true; double loudest = -200.0; int stuck = 0;
          for (int i = 0; i < 400; ++i)
          {
              const int n = 40 + rng.nextInt (50);
              auto a = b.play (0.05, key (true, n)); good = good && sound (a); loudest = std::max (loudest, top (a));
              for (int k = 0; k < 3; ++k) { const int p = P::ChdMode + rng.nextInt (P::ChdOctave - P::ChdMode + 1); if (p != P::ChdButtons) b.norm (p, rng.nextFloat()); }
              if (i % 17 == 0) b.set (P::ChdOn, i % 34 == 0 ? 0.0f : 1.0f);
              a = b.play (0.05, key (false, n)); good = good && sound (a);
              if (i % 50 == 49) { b.play (3.0); if (level (b.play (0.2)) > -100.0) ++stuck; }
          }
          b.set (P::ChdOn, 0.0f); const double end = after (b, 4.0);
          check (good && stuck == 0 && end < -100.0, "M22: CHD, 400 acordes con sus mandos cambiando entre pulsar y soltar", "pico " + n1 (loudest) + " dBFS, veces que algo se queda sonando " + juce::String (stuck) + " de 8, al final " + n1 (end) + " dB");
      } },

    { "M23", [] (const juce::File& dir)
      {
          // MASTER: what the valve does to the level and the offset as it goes up, by circuit; and with all of it at the top, is the ceiling kept?
          const auto file = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.25f, true), 48000.0);
          for (int circuit = 0; circuit < 3; ++circuit)
          {
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.play (0.5, key (true)); const double dry = level (b.play (0.5)); juce::String text; double most = 0.0, offset = -200.0;
              b.set (P::MstValveOn, 1.0f); b.set (P::MstCircuit, (float) circuit);
              for (int amount = 0; amount <= 100; amount += 20)
                  for (const float character : { 0.0f, 100.0f })
                  {
                      b.set (P::MstAmount, (float) amount); b.set (P::MstCharacter, character); b.play (0.6); const auto a = b.play (0.5); const double g = level (a) - dry; most = std::max (most, std::abs (g)); double dc = 0.0; for (int i = 0; i < a.getNumSamples(); ++i) dc += a.getSample (0, i); offset = std::max (offset, dB (std::abs (dc / a.getNumSamples()))); text << amount << "/" << (int) character << ": " << n1 (g) << "; ";
                  }
              check (most < 3.0 && offset < -60.0, "M23: nivel y continua de la valvula, circuito " + juce::String (circuit), "nivel frente a sin ella (Amount/Character): " + text + "continua como mucho " + n1 (offset) + " dB");
              for (const int limiter : { 1, 2 })
              {
                  b.set (P::MstLimiter, (float) limiter); b.set (P::MstOutput, 12.0f); b.set (P::MstCeiling, -1.0f); b.set (P::MstAmount, 100.0f); b.norm (P::Volume, 1.0f); b.play (0.6); const auto a = b.play (0.5);
                  check (sound (a) && top (a) < -0.95, "M23: valvula al 100 % y Output +12, techo de -1, circuito " + juce::String (circuit) + (limiter == 1 ? ", LIMITER" : ", DIRECT"), "pico " + juce::String (top (a), 2) + " dBFS");
              }
          }
      } },

    { "M27", [] (const juce::File& dir)
      {
          // STEREO WIDTH: at 0 both sides the same, at any place the sum of both the same as at 100, what is equal stays equal, and moving does not click
          Audio wide = tone (48000.0, 6.0, 130.8128, 0.2f, true); for (int i = 0; i < wide.getNumSamples(); ++i) wide.setSample (1, i, 0.2f * (float) std::sin (2.0 * pi * 130.8128 * i / 48000.0 + 1.9));
          Audio anti; anti.makeCopyOf (wide); for (int i = 0; i < anti.getNumSamples(); ++i) anti.setSample (1, i, -anti.getSample (0, i));
          Audio dual; dual.makeCopyOf (wide); dual.copyFrom (1, 0, wide, 0, 0, wide.getNumSamples());
          const char* names[] = { "abierto", "contrafase", "igual en los dos lados" }; int which = 0;
          for (const auto* s : { &wide, &anti, &dual })
          {
              const auto file = write (dir, "ancho", *s, 48000.0); Audio at100; juce::String text; double sum = -200.0, sides0 = 0.0, sidesDual = -200.0;
              const auto parts = [] (const Audio& a, bool side) { Audio m (2, a.getNumSamples()); for (int i = 0; i < a.getNumSamples(); ++i) { const float v = 0.5f * (a.getSample (0, i) + (side ? -1.0f : 1.0f) * a.getSample (1, i)); m.setSample (0, i, v); m.setSample (1, i, v); } return m; };
              for (const float w : { 100.0f, 0.0f, 50.0f, 150.0f })
              {
                  Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.set (P::MonoBass, 0.0f); b.set (P::Width, w); b.play (0.5); const auto a = b.play (1.0, key (true)); if (w == 100.0f) at100.makeCopyOf (a);
                  const auto mid = parts (a, false), mid0 = parts (at100, false); Audio d; d.makeCopyOf (mid); d.addFrom (0, 0, mid0, 0, 0, d.getNumSamples(), -1.0f); d.addFrom (1, 0, mid0, 1, 0, d.getNumSamples(), -1.0f); sum = std::max (sum, level (d));
                  const double side = level (parts (a, true)); if (w == 0.0f) sides0 = side; if (which == 2) sidesDual = std::max (sidesDual, side); text << (int) w << " %: centro " << n1 (level (mid)) << ", lados " << n1 (side) << "; ";
              }
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.play (1.0, key (true)); juce::Random rng (3); const auto still = b.play (1.0); const auto moved = b.play (1.0, {}, [&] (double) { b.norm (P::Width, rng.nextFloat()); }); Edge edge (48000.0); (void) edge.peak (still); const double calm = edge.peak (b.play (1.0)); (void) moved;
              const double click = edge.peak (b.play (1.0, {}, [&] (double) { b.norm (P::Width, rng.nextFloat()); }));
              check (sum < -100.0 && sides0 < -100.0 && (which != 2 || sidesDual < -100.0) && click < -50.0, "M27: STEREO WIDTH con un sonido " + juce::String (names[which]), text + "la suma cambia " + n1 (sum) + " dB; a saltos en cada bloque, " + n1 (click) + " dBFS por encima de 6 kHz (quieto " + n1 (calm) + ")"); ++which;
          }
      } },

    { "M29", [] (const juce::File& dir)
      {
          // Presets saved with every control at random and opened in another Reanima: the same controls and sound; then 300 damaged files
          const auto file = write (dir, "tono130", tone (48000.0, 2.0, 130.8128, 0.3f, true), 48000.0), folder = dir.getChildFile ("presets"); folder.createDirectory(); juce::Random rng (29); int params = 0, sounds = 0; juce::String bad; juce::File last;
          for (int i = 0; i < 24; ++i)
          {
              Bench a; a.proc.setPresetFolder (folder); a.proc.loadSampleNow (file); a.wait();
              for (int p = 0; p < P::FxSlotBase; ++p) if (p != P::Engine && p != P::Volume && p != P::ArpOn && p != P::ChdOn && p != P::StepFxOn && p != P::Variation && rng.nextInt (3) == 0) a.norm (p, rng.nextFloat());
              a.set (P::Engine, 0.0f); a.wait(); a.set (P::PlayMode, (float) (i % 2)); a.set (P::ArpOn, 0.0f); a.wait(); a.play (0.3);
              const auto name = "prueba" + juce::String (i); if (! a.proc.savePreset (name, i % 3 != 0)) { bad << name << ": no se guarda; "; continue; }
              for (const auto& f : folder.findChildFiles (juce::File::findFiles, true)) if (f.getFileName().contains (name)) last = f;
              Bench b; b.proc.setPresetFolder (folder); if (i % 3 == 0) { b.proc.loadSampleNow (file); b.wait(); } if (! b.proc.loadPreset (last)) { bad << name << ": no se abre; "; continue; } b.wait(); b.wait(); b.play (0.3);
              juce::StringArray moved; for (int p = 0; p < P::Count; ++p) if (std::abs (a.get (p) - b.get (p)) > 1.0e-3f * std::max (1.0f, std::abs (P::defs()[(size_t) p].max - P::defs()[(size_t) p].min)) && ! (i % 3 == 0 && (p == P::StartPos || p == P::EndPos || p == P::LoopStart || p == P::LoopEnd || p == P::SliceStart || p == P::LoopBeats || p == P::LoopBpm))) moved.add (juce::String (P::defs()[(size_t) p].id) + " " + juce::String (a.get (p), 3) + "->" + juce::String (b.get (p), 3));
              if (moved.isEmpty()) ++params; else if (bad.length() < 600) bad << name << (i % 3 == 0 ? " (sin sample): " : ": ") << moved.size() << " mandos (" << moved.joinIntoString (", ").substring (0, 160) << "); ";
              a.head.samples = b.head.samples = 0; a.play (2.0, key (false)); b.play (2.0, key (false)); a.head.samples = b.head.samples = 0; const auto x = a.play (1.0, key (true)), y = b.play (1.0, key (true)); const double c = level (x) < -80.0 && level (y) < -80.0 ? 0.0 : colour (x, y); if (c < 1.5 || i % 3 == 0) ++sounds;        // (settings only: the edges of the sample stay as they were, on purpose)
              else if (bad.length() < 900) bad << name << ": suena distinto, " << n1 (c) << " dB; ";
          }
          check (params == 24 && sounds == 24, "M29: 24 presets al azar guardados y abiertos en otro Reanima", juce::String (params) + " con los mismos mandos, " + juce::String (sounds) + " suenan igual. " + bad);
          juce::MemoryBlock whole; last.loadFileAsData (whole); const auto broken = dir.getChildFile (last.getFileName()); int opened = 0; bool good = true, inside = true;
          Bench b; b.proc.loadSampleNow (file); b.wait();
          for (int i = 0; i < 300; ++i)
          {
              juce::MemoryBlock x (whole); auto* d = static_cast<char*> (x.getData());
              if (i % 3 == 0) x.setSize ((size_t) rng.nextInt ((int) x.getSize())); else for (int k = 0; k < 1 + rng.nextInt (40); ++k) { const auto at = (size_t) rng.nextInt ((int) std::min<size_t> (x.getSize(), i % 3 == 1 ? 60000 : x.getSize())); d[at] = i % 2 == 0 ? (char) rng.nextInt (256) : "0123456789-.eE\"<>"[rng.nextInt (17)]; }
              broken.replaceWithData (x.getData(), x.getSize()); if (b.proc.loadPreset (broken)) ++opened;
              if (i % 10 == 0) b.wait(); const auto a = b.play (0.05, key (i % 2 == 0)); good = good && sound (a);
              for (int p = 0; p < P::Count; ++p) { const auto& def = P::defs()[(size_t) p]; const float v = b.get (p); if (! std::isfinite (v) || (def.kind == P::Def::Float && (v < def.min - 0.001f * std::abs (def.max - def.min) || v > def.max + 0.001f * std::abs (def.max - def.min)))) inside = false; }
          }
          b.wait(); const double end = after (b, 8.0); b.proc.loadPreset (last); b.wait(); const auto a = b.play (0.5, key (true));
          check (good && inside && b.proc.nonFiniteBlocks.load() == 0 && sound (a), "M29: 300 presets danados", juce::String (opened) + " se abren igualmente, mandos " + (inside ? "siempre dentro de su margen" : "FUERA de su margen") + ", bloques silenciados " + juce::String (b.proc.nonFiniteBlocks.load()) + ", al soltar " + n1 (end) + " dB, y el bueno se abre despues (suena a " + n1 (level (a)) + " dB)");
      } },

    { "M03", [] (const juce::File& dir)
      {
          // Every type and circuit at every rate, with all the resonance: the cutoff jumping from end to end with noise, then silence
          // REANIMA_M03 = 96000:4: only that rate and that circuit (under the memory detector all of them take over six hours)
          const auto only = juce::SystemStats::getEnvironmentVariable ("REANIMA_M03", {});
          for (const double rate : allRates)
          {
              const auto file = write (dir, "ruido", noise (rate, 3.0, 0.3f), rate);
              for (int circuit = 0; circuit < 5; ++circuit)
              {
                  if (only.isNotEmpty() && only != juce::String ((int) rate) + ":" + juce::String (circuit)) continue;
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

    { "RETARDOS", [] (const juce::File& dir)
      {
          // The delay of every module, measured (noise against itself without the module, lags to 5 ms each way), against what the plugin declares, by rate
          for (const double rate : allRates)
          {
              const auto file = write (dir, "ruido", noise (rate, 2.0, 0.05f), rate); juce::String text, wrong; int right = 0, all = 0;
              const auto run = [&] (const std::function<void (Bench&)>& put, int& told)
              {
                  Bench b (rate, 64); b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.set (P::MonoBass, 0.0f); if (put) put (b); b.wait(); b.play (0.4); told = b.proc.getLatencySamples(); return b.play (0.4, key (true));
              };
              int told0 = 0; const auto dry = run ({}, told0);
              const auto one = [&] (const juce::String& name, const std::function<void (Bench&)>& put)
              {
                  int told = 0; const auto wet = run (put, told); const int reach = (int) (0.005 * rate), from = (int) (0.12 * rate), n = (int) (0.12 * rate); double best = 0.0, dd = 1e-20, ww = 1e-20; int at = 0;
                  for (int i = from; i < from + n; ++i) dd += (double) dry.getSample (0, i) * dry.getSample (0, i);
                  for (int d = -reach; d <= reach; ++d) { double c = 0.0; for (int i = from; i < from + n; ++i) c += (double) dry.getSample (0, i) * wet.getSample (0, i + d); if (std::abs (c) > std::abs (best)) { best = c; at = d; } }
                  for (int i = from; i < from + n; ++i) ww += (double) wet.getSample (0, i + at) * wet.getSample (0, i + at);
                  const double like = std::abs (best) / std::sqrt (dd * ww); ++all; const int declared = told - told0;
                  if (like < 0.3) { text << name << ": no se puede medir (parecido " << juce::String (like, 2) << "); "; --all; return; }
                  if (at == declared) ++right; else wrong << name << ": declara " << declared << ", medido " << at << " (parecido " << juce::String (like, 2) << "); ";
              };
              for (int type = 1; type < (int) Fx::NumTypes; ++type)
                  for (const float mix : { 0.0f, 1.0f })
                  {
                      const bool ofTime = type == Fx::Delay || type == Fx::Reverb || type == Fx::Chorus || type == Fx::Flanger || type == Fx::HyperDim || type == Fx::Phaser || type == Fx::Bode; if (ofTime && mix > 0.0f) continue;
                      one (P::u8 (Fx::spec (type).name) + (mix > 0.0f ? " Mix 100" : " Mix 0"), [&] (Bench& b) { b.proc.setFxSlotType (0, type); b.set (P::fxOn (0), 1.0f); b.set (P::fxMix (0), mix); });
                  }
              const char* circuits[] = { "Clean", "OSR", "MS2", "SMP", "PRD" };
              for (int c = 0; c < 5; ++c) one ("FILTER " + juce::String (circuits[c]), [&] (Bench& b) { b.set (P::FltOn, 1.0f); b.set (P::FltType, 0.0f); b.set (P::FltCircuit, (float) c); b.norm (P::FltFreq, 1.0f); b.set (P::FltRes, 0.0f); });
              one ("STEP FX", [] (Bench& b) { b.set (P::StepFxOn, 1.0f); });
              one ("Graves mono", [] (Bench& b) { b.set (P::MonoBass, 120.0f); });
              for (int c = 0; c < 3; ++c) one ("valvula " + juce::String (c), [&] (Bench& b) { b.set (P::MstValveOn, 1.0f); b.set (P::MstCircuit, (float) c); b.set (P::MstAmount, 50.0f); });
              one ("LIMITER", [] (Bench& b) { b.set (P::MstLimiter, 1.0f); }); one ("DIRECT", [] (Bench& b) { b.set (P::MstLimiter, 2.0f); });
              check (wrong.isEmpty(), "RETARDOS: cada modulo tarda lo que declara, a " + juce::String ((int) rate) + " Hz", juce::String (right) + " de " + juce::String (all) + ". " + wrong + text);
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
          // The dice of FX and ARP, 4000 rolls with a chord sounding (each deck, of 1000, twice)
          Bench b;
          b.proc.loadSampleNow (write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.3f, true), 48000.0)); b.wait();
          bool good = true; double loudest = -200.0; const double from = juce::Time::getMillisecondCounterHiRes() * 0.001;
          for (int i = 0; i < 4000; ++i)
          {
              if (i % 500 == 0) { std::printf ("  %d tiradas, %.0f s\n", i, juce::Time::getMillisecondCounterHiRes() * 0.001 - from); std::fflush (stdout); }
              i % 2 == 0 ? (void) b.proc.rollFx() : (void) b.proc.rollArp();
              const auto a = b.play (0.02, key (i % 8 < 5, 60 + i % 12)); good = good && sound (a); loudest = std::max (loudest, top (a));
          }
          for (int n = 60; n < 72; ++n) b.play (0.01, key (false, n));
          const double end = after (b, 40.0);
          check (good && b.proc.nonFiniteBlocks.load() == 0, "M30: 4000 tiradas de los dados de FX y ARP sonando", "pico " + n1 (loudest) + " dBFS, a los 40 s de soltar " + n1 (end) + " dB");
      } },

    { "M31", [] (const juce::File& dir)
      {
          // The browser's catalogue: 10 000 files in 400 folders (odd names, damaged ones, one held open by another program), read; asked for;
          // half of them deleted while it reads again; closed in the middle; and its saved list damaged 60 times
          const auto root = dir.getChildFile ("biblioteca"), cache = dir.getChildFile ("catalogo"); juce::Random rng (31); juce::MemoryBlock good;
          { const auto f = write (dir, "chico", tone (48000.0, 0.02, 440.0, 0.3f), 48000.0); f.loadFileAsData (good); }
          const char* words[] = { "Piano C3", "kick 120bpm", "Pad Am", "loop_95_Fm", "guitar", "\xf0\x9f\x8e\xb9 tecla", "se\xc3\xb1or  ", "a.b.c", "100% & co", "bass F#1" }; int made = 0;
          for (int d = 0; d < 400; ++d)
          {
              auto folder = root.getChildFile ("Carpeta " + juce::String (d % 20)).getChildFile (P::u8 (words[d % 10]) + " " + juce::String (d)); if (d % 50 == 0) for (int k = 0; k < 12; ++k) folder = folder.getChildFile ("dentro de otra " + juce::String (k));
              if (! folder.createDirectory()) continue;
              for (int k = 0; k < 25; ++k)
              {
                  juce::MemoryBlock b (good); auto* x = static_cast<char*> (b.getData()); for (int i = 0; i < 40; ++i) x[b.getSize() - 1 - (size_t) rng.nextInt (1500)] = (char) rng.nextInt (256);     // (no two alike)
                  if (k == 7) for (int i = 0; i < 6; ++i) x[rng.nextInt (60)] = (char) rng.nextInt (256); if (k == 8) b.setSize ((size_t) rng.nextInt (200));
                  if (folder.getChildFile (P::u8 (words[k % 10]) + " " + juce::String (k) + (k == 9 ? juce::String::repeatedString ("x", 90) : juce::String()) + ".wav").replaceWithData (b.getData(), b.getSize())) ++made;
              }
          }
          const auto t = [] { return juce::Time::getMillisecondCounterHiRes(); };
          {
              Catalog::Catalogue c; c.setCacheFolder (cache); auto t0 = t(); const int lib = c.addLibrary (root, "Prueba", false); c.setActive (true); double slowest = 0.0; int asked = 0;
              while (! c.waitUntilDone (50) && t() - t0 < 1800000.0) { Catalog::Filter f; f.text = asked % 2 ? "piano" : ""; const auto q0 = t(); (void) c.query (f); slowest = std::max (slowest, t() - q0); ++asked; }
              const double read = t() - t0; const int all = c.totalFiles(); Catalog::Filter f; f.text = "piano"; t0 = t(); const auto found = c.query (f, 100000); const double ask = t() - t0; const auto bad = c.failures (lib);
              check (std::abs (all - made) < 2 && ! c.busy(), "M31: biblioteca de 10 000 archivos con nombres raros y danados", juce::String (made) + " escritos, " + juce::String (all) + " encontrados, " + juce::String ((int) bad.size()) + " con error, leida en " + n1 (read / 1000.0) + " s; buscar piano: " + juce::String ((int) found.size()) + " en " + n1 (ask) + " ms, la busqueda mas lenta mientras lee " + n1 (slowest) + " ms (en el hilo de la ventana)");
              c.refreshAll(); juce::Thread::sleep (300); int gone = 0; for (int d = 0; d < 20; d += 2) { root.getChildFile ("Carpeta " + juce::String (d)).deleteRecursively(); ++gone; juce::Thread::sleep (30); }
              c.waitUntilDone (900000); c.refreshAll(); c.waitUntilDone (900000); const int left = root.getNumberOfChildFiles (juce::File::findFiles, "*"); juce::Array<juce::File> real; root.findChildFiles (real, juce::File::findFiles, true, "*.wav"); juce::ignoreUnused (left);
              check (std::abs (c.totalFiles() - real.size()) < 2, "M31: la mitad borrada mientras lee", juce::String (gone) + " carpetas borradas: quedan " + juce::String (real.size()) + " en el disco y " + juce::String (c.totalFiles()) + " en la lista");
              const auto aside = root.getSiblingFile ("biblioteca apartada"); root.moveFileTo (aside); c.refreshAll(); c.waitUntilDone (900000); const auto state = c.libraries().front().state; const int without = c.totalFiles(); aside.moveFileTo (root); c.refreshAll(); c.waitUntilDone (900000);
              check (std::abs (c.totalFiles() - real.size()) < 2, "M31: la carpeta desaparece y vuelve (un disco externo)", "sin ella, estado " + juce::String ((int) state) + " y " + juce::String (without) + " archivos en la lista; de vuelta " + juce::String (c.totalFiles()));
          }
          { double slow = 0.0; for (int i = 0; i < 12; ++i) { cache.deleteRecursively(); auto c = std::make_unique<Catalog::Catalogue>(); c->setCacheFolder (cache); c->addLibrary (root, "Prueba", false); c->setActive (true); juce::Thread::sleep (rng.nextInt (1500)); const auto t0 = t(); c.reset(); slow = std::max (slow, t() - t0); } check (slow < 1500.0, "M31: cerrar a mitad de lectura, 12 veces", "la que mas tarda, " + n1 (slow) + " ms"); }
          {
              cache.deleteRecursively(); { Catalog::Catalogue c; c.setCacheFolder (cache); c.addLibrary (root, "Prueba", false); c.setActive (true); c.waitUntilDone (900000); }
              juce::Array<juce::File> files; cache.findChildFiles (files, juce::File::findFiles, true); juce::MemoryBlock whole; int ok = 0; int expected = -1;
              for (const auto& f : files) if (f.getSize() > (juce::int64) whole.getSize()) f.loadFileAsData (whole);
              juce::File big; for (const auto& f : files) if (f.getSize() == (juce::int64) whole.getSize()) big = f;
              for (int i = 0; i < 12 && whole.getSize() > 0; ++i)
              {
                  juce::MemoryBlock x (whole); auto* d = static_cast<char*> (x.getData()); if (i % 3 == 0) x.setSize ((size_t) rng.nextInt ((int) x.getSize())); else for (int k = 0; k < 1 + rng.nextInt (60); ++k) d[rng.nextInt ((int) std::min<size_t> (x.getSize(), i % 3 == 1 ? 400 : x.getSize()))] = (char) rng.nextInt (256);
                  big.replaceWithData (x.getData(), x.getSize()); Catalog::Catalogue c; c.setCacheFolder (cache); c.addLibrary (root, "Prueba", false); c.setActive (true); c.waitUntilDone (300000); if (expected < 0) { juce::Array<juce::File> real; root.findChildFiles (real, juce::File::findFiles, true, "*.wav"); expected = real.size(); }
                  if (std::abs (c.totalFiles() - expected) < 2) ++ok; (void) c.query ({}); c.setActive (false);
              }
              check (ok == 12, "M31: la lista guardada, danada 12 veces, se rehace", juce::String (ok) + " de 12 con todos los archivos (" + juce::String (expected) + "); archivo de " + juce::String ((int) whole.getSize() / 1024) + " KB");
          }
          root.deleteRecursively();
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
              for (int algo = std::getenv ("SOLO_RUBBER") ? 4 : 0; algo < 5; ++algo)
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
                          const double late = (i - declared - beat * step) / 48.0; if (algo == 4) std::printf ("  %g BPM golpe %d: %.2f ms\n", bpm, beat, late); mean += late; far = std::abs (late) > std::abs (far) ? late : far; ++n;
                      }
                      text << (int) bpm << ": " << (n == 7 ? juce::String (mean / n, 2) + " (" + juce::String (far, 2) + ")" : juce::String (n) + " golpes de 7") << "; ";
                      worst = std::max (worst, n == 7 ? std::abs (far) : 99.0);
                      b.proc.setPlayHead (&b.head);
                  }
                  check (worst < 3.0, "M13: golpes de un LOOP a otro tempo, " + juce::String (names[algo]) + ", " + (material == 0 ? "chasquido" : "bombo con ruido"), "ms de media (el que mas) por BPM: " + text);
              }
          }
      } },

    { "M90", [] (const juce::File& dir)
      {
          // Not a check: the listening of 28-12-2026, written to the folder in REANIMA_ESCUCHA, with REANIMA_LETRA («A publicada», «B nueva») at the end of each name
          const auto where = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESCUCHA", ""), letter = juce::SystemStats::getEnvironmentVariable ("REANIMA_LETRA", "B nueva");
          const auto cello = juce::File (juce::SystemStats::getEnvironmentVariable ("REANIMA_CHELO", ""));
          if (where.isEmpty()) return;
          const juce::File folder (where); folder.createDirectory();
          const auto save = [&] (const juce::String& name, const Audio& a) { write (folder, name + " - " + letter, a, 48000.0); };
          // a bar of drums at 120: kick, snare and hats
          Audio drums (2, 96000); drums.clear(); juce::Random rng (5);
          const auto hit = [&] (double beat, int what, float gain)
          {
              const int at = (int) (beat * 24000.0); double was = 0.0;
              for (int i = 0; i < 20000 && at + i < 96000; ++i)
              {
                  const double t = i / 48000.0, noise = rng.nextDouble() * 2.0 - 1.0, bright = noise - was; was = noise;
                  const double v = what == 0 ? 0.8 * std::exp (-t * 14.0) * std::sin (2.0 * pi * (50.0 * t + 6.0 * (1.0 - std::exp (-t * 40.0)))) + 0.2 * std::exp (-t * 400.0) * noise
                                 : what == 1 ? 0.45 * std::exp (-t * 22.0) * noise + 0.35 * std::exp (-t * 25.0) * std::sin (2.0 * pi * 190.0 * t) : 0.22 * std::exp (-t * 70.0) * bright;
                  for (int ch = 0; ch < 2; ++ch) drums.addSample (ch, at + i, gain * (float) v);
              }
          };
          for (const double b : { 0.0, 1.5, 2.0 }) hit (b, 0, 0.8f);
          for (const double b : { 1.0, 3.0 }) hit (b, 1, 0.8f);
          for (int k = 0; k < 8; ++k) hit (k * 0.5, 2, k % 2 == 0 ? 0.6f : 0.9f);
          const auto loop = write (dir, "bateria120", drums, 48000.0), saw = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.5f, true), 48000.0);
          const auto fxIn = [] (Bench& b, int type, float mix, std::vector<std::pair<int, float>> values)
          {
              const auto& spec = Fx::spec (type); b.set (P::fxType (0), (float) type); b.set (P::fxOn (0), 1.0f); b.set (P::fxMix (0), mix);
              for (size_t k = 0; k < spec.params.size() && k < (size_t) P::fxParamsPerSlot; ++k) b.set (P::fxParam (0, (int) k), Fx::toNorm (spec.params[k], spec.params[k].def));
              for (const auto& [k, v] : values) b.set (P::fxParam (0, k), Fx::toNorm (spec.params[(size_t) k], v));
              b.wait();
          };
          const auto looping = [&] (double bpm, int algo, bool phase)
          {
              Bench b; b.head.bpm = bpm; b.proc.loadSampleNow (loop); b.wait();
              b.set (P::PlayMode, 1.0f); b.set (P::LoopWarp, 1.0f); b.set (P::LoopSync, 1.0f); b.set (P::LoopAlgo, (float) algo); b.set (P::LoopBpm, 120.0f); b.set (P::LoopBeats, 4.0f); b.wait();
              if (phase) fxIn (b, Fx::PhaseDist, 1.0f, {});
              b.proc.setNonRealtime (algo == 4); b.play (0.2); b.head.samples = 0;
              const int late = b.proc.getLatencySamples(); const auto out = b.play (8.0 * 60.0 / bpm + 0.2, key (true));
              Audio cut (2, out.getNumSamples() - late); for (int ch = 0; ch < 2; ++ch) cut.copyFrom (ch, 0, out, ch, late, cut.getNumSamples());
              return cut;
          };
          // 41: the same drums on two tracks, one of them with Phase Distortion
          {
              auto both = looping (120.0, 1, true); save ("41 Solo la pista con Phase Distortion", both);
              const auto plain = looping (120.0, 1, false); for (int ch = 0; ch < 2; ++ch) both.addFrom (ch, 0, plain, ch, 0, both.getNumSamples()); both.applyGain (0.5f); save ("41 Junto a la misma bateria sin efecto", both);
          }
          // 42: a choice changing twice a second with the note down
          struct Case { const char* name; int type; float mix; int knob; std::vector<float> values; std::vector<std::pair<int, float>> set; };
          for (const Case& c : { Case { "42 Distorsion, cambiar de Modo", Fx::Distortion, 1.0f, 0, { 0, 5, 2, 10, 1, 6 }, {} }, Case { "42 Reverb, cambiar de Tipo", Fx::Reverb, 0.6f, 0, { 1, 0, 4, 3, 2, 1 }, {} },
                                 Case { "42 Hyper, cambiar las Voces", Fx::HyperDim, 0.8f, 2, { 1, 5, 2, 7, 3, 6 }, {} }, Case { "42 Delay, cambiar la Division", Fx::Delay, 0.5f, 3, { 4, 6, 3, 7, 5, 4 }, { { 6, 0.5f } } },
                                 Case { "42 EQ, Gain 2 de un golpe", Fx::EQ, 1.0f, 6, { -24, 24, -24, 24, -24, 24 }, {} } })
          {
              Bench b; b.proc.loadSampleNow (cello.existsAsFile() ? cello : saw); b.wait(); b.hold(); fxIn (b, c.type, c.mix, c.set); int now = -1;
              const auto& ps = Fx::spec (c.type).params[(size_t) c.knob];
              const auto out = b.play (4.5, key (true, 57), [&] (double at) { const int k = std::min (5, (int) (at * 4.5 / 0.7)); if (k != now) { now = k; b.set (P::fxParam (0, c.knob), Fx::toNorm (ps, c.values[(size_t) k])); } });
              save (c.name, out);
          }
          // 43: the seven patterns of STEP FX
          int n = 0;
          for (const auto& preset : PatternPresets::stepFx())
          {
              const auto name = juce::String (preset.name);
              for (const char* one : { "Bombeo big room", "Eco discreto", "Vaiv\xc3\xa9n de cinta", "Sampler de 12 bits", "Casete gastado", "Bitcrush en contratiempo", "Grime de 8 bits" })
                  if (name == juce::String::fromUTF8 (one))
                  {
                      Bench b; b.head.bpm = 120.0; b.proc.loadSampleNow (cello.existsAsFile() ? cello : saw); b.wait(); b.hold(); b.set (P::StepFxOn, 1.0f); b.proc.setStepFxPattern (preset.pattern); b.wait(); b.play (0.1); b.head.samples = 0;
                      auto chord = key (true, 57); chord.addEvent (Midi::noteOn (1, 64, (juce::uint8) 90), 0); chord.addEvent (Midi::noteOn (1, 69, (juce::uint8) 90), 0);
                      save ("43 " + name, b.play (8.0, chord)); ++n;
                  }
          }
          // 44: Rubber Band at other tempos, with a click on each beat
          for (const double bpm : { 60.0, 80.0, 96.0, 128.0 })
          {
              auto out = looping (bpm, 4, false); save ("44 Bateria a " + juce::String ((int) bpm) + " BPM", out);
              for (int beat = 0; beat < 8; ++beat) for (int i = 0; i < 700; ++i) { const int at = (int) (beat * 48000.0 * 60.0 / bpm) + i; if (at < out.getNumSamples()) for (int ch = 0; ch < 2; ++ch) out.addSample (ch, at, 0.25f * (float) (std::exp (-i / 90.0) * std::sin (2.0 * pi * 2500.0 * i / 48000.0))); }
              save ("44 Bateria a " + juce::String ((int) bpm) + " BPM, con claqueta", out);
          }
          check (n == 7, "M90: la escucha, escrita", juce::String (n) + " patrones");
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
    { "FILTRO", [] (const juce::File& dir)
      {
          // What each type does to noise, by thirds of an octave: against FILTER off, with every circuit; and the same curve at every rate (measured with the same width in Hz)
          const auto thirds = [] (const Audio& a, double rate)
          {
              const int order = 13 + (int) std::lround (std::log2 (rate / 48000.0)), size = 1 << order; juce::dsp::FFT fft (order); std::vector<float> d (size * 2); std::array<double, 24> out {};
              for (int from = 0; from + size <= a.getNumSamples(); from += size / 2)
              {
                  std::fill (d.begin(), d.end(), 0.0f);
                  for (int i = 0; i < size; ++i) d[(size_t) i] = a.getSample (0, from + i) * (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / size));
                  fft.performFrequencyOnlyForwardTransform (d.data());
                  for (int k = 2; k < size / 2; ++k) { const int band = (int) std::lround (3.0 * std::log2 (k * rate / size / 62.5)); if (band >= 0 && band < 24) out[(size_t) band] += (double) d[(size_t) k] * d[(size_t) k]; }
              }
              return out;          // 62.5 Hz to 12.7 kHz; 1 kHz is number 12, 250 Hz number 6, 4 kHz number 18
          };
          const char* names[] { "Lowpass", "Highpass", "Bandpass", "Notch", "Morph", "DJ", "Comb", "Vowel", "Armonico" };
          std::array<std::array<std::array<double, 24>, 9>, 5> at48 {};
          const auto one = juce::SystemStats::getEnvironmentVariable ("REANIMA_SOLO", {}).getIntValue();       // a rate: the Clean circuit alone, at 48 kHz and there
          for (const double rate : { 48000.0, 44100.0, 88200.0, 96000.0, 192000.0 })
          {
              if (one > 0 && rate != 48000.0 && (int) rate != one) continue;
              const auto file = write (dir, "ruido", noise (rate, 4.0, 0.2f), rate);
              const auto curve = [&] (int type, int circuit)
              {
                  Bench b (rate, 128); b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.set (P::MonoBass, 0.0f);
                  if (type >= 0) { b.set (P::FltOn, 1.0f); b.set (P::FltType, (float) type); b.set (P::FltCircuit, (float) circuit); b.set (P::FltSlope, 1.0f); b.set (P::FltFreq, 1000.0f); b.set (P::FltRes, type == 6 ? 0.7f : 0.0f); if (type == 5) b.norm (P::FltMorph, 0.2f); }      // (DJ in the middle and Comb with no resonance let everything through)
                  b.play (0.4, key (true)); return thirds (b.play (2.5), rate);
              };
              const auto off = curve (-1, 0);
              for (int circuit = 0; circuit < (one > 0 ? 1 : 5); ++circuit)
              {
                  juce::String wrong, moved; double worst = 0.0; std::array<juce::String, 9> lines;
                  for (int type = 0; type < 9; ++type)
                  {
                      auto c = curve (type, circuit); for (size_t i = 0; i < 24; ++i) c[i] = 10.0 * std::log10 ((c[i] + 1.0e-20) / (off[i] + 1.0e-20));
                      const double low = c[6], mid = c[12], high = c[18];
                      const bool right = type == 0 ? high < -30.0 && std::abs (low) < 4.0 : type == 1 ? low < -30.0 && std::abs (high) < 4.0 : type == 2 ? low < mid - 8.0 && high < mid - 8.0
                                       : type == 3 ? mid < low - 4.0 && mid < high - 4.0 : *std::max_element (c.begin(), c.end()) - *std::min_element (c.begin(), c.end()) > 3.0;
                      if (! right) wrong << names[type] << " (250 Hz " << n1 (low) << ", 1 kHz " << n1 (mid) << ", 4 kHz " << n1 (high) << ") ";
                      if (rate != 48000.0) for (size_t i = 0; i < 24; ++i) lines[(size_t) type] << " " << n1 (at48[(size_t) circuit][(size_t) type][i]) << "/" << n1 (c[i]);
                      if (rate == 48000.0) at48[(size_t) circuit][(size_t) type] = c;
                      else
                          for (size_t i = 0; i < 24; ++i)
                              if (const auto& was = at48[(size_t) circuit][(size_t) type]; was[i] > -40.0)
                                  if (const double d = std::abs (c[i] - was[i]); d > worst) { worst = d; moved = juce::String (names[type]) + " en " + juce::String ((int) (62.5 * std::exp2 (i / 3.0))) + " Hz"; }
                  }
                  if (one > 0 && rate != 48000.0) for (int type = 0; type < 9; ++type) std::printf ("  %s\n", (juce::String (names[type]) + lines[(size_t) type]).toRawUTF8());
                  check (wrong.isEmpty() && worst < 2.0, "FILTRO: circuito " + juce::String (circuit) + " a " + juce::String ((int) rate) + " Hz, los 9 tipos hacen lo que dicen",
                         (wrong.isEmpty() ? juce::String ("todos") : "no: " + wrong) + (rate == 48000.0 ? juce::String() : "; frente a 48 kHz, lo que mas cambia " + n1 (worst) + " dB, " + moved));
              }
          }
      } },

    { "RAMPA", [] (const juce::File& dir)
      {
          // Each destination of the matrix moved by Macro 1, and what comes by MIDI (7 bits), from end to end in one second: does it click?
          const auto file = write (dir, "tono130", tone (48000.0, 8.0, 130.8128, 0.5f), 48000.0);
          const auto dests = P::choicesOf (P::slotBase (0) + 1);
          const auto one = [&] (const juce::String& name, int engine, const std::function<void (Bench&)>& setUp, const std::function<void (Bench&, double, juce::MidiBuffer&)>& go)
          {
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) engine); b.wait(); b.hold();
              b.set (P::FltOn, 1.0f); b.set (P::FltFreq, 1500.0f); setUp (b); b.wait();
              Edge edge (b.rate); edge.peak (b.play (0.7, key (true)));
              const auto run = [&] (double seconds, bool moving, double from, double to)
              {
                  Audio out (2, (int) (seconds * b.rate) / b.block * b.block), buf (std::max (2, b.proc.getTotalNumInputChannels()), b.block);
                  for (int at = 0; at < out.getNumSamples(); at += b.block)
                  {
                      buf.clear(); juce::MidiBuffer m; if (moving) go (b, from + (to - from) * at / out.getNumSamples(), m);
                      b.proc.processBlock (buf, m); for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, at, buf, ch, 0, b.block); b.head.samples += b.block;
                  }
                  b.proc.serviceMessageThread(); return out;
              };
              const auto still = run (0.4, false, 0, 0); const double lv = level (still), a = edge.peak (still);
              const double up = edge.peak (run (1.0, true, 0.0, 1.0)); const double c = edge.peak (run (0.4, false, 0, 0)), down = edge.peak (run (1.0, true, 1.0, 0.0));
              const double over = std::max (up, down) - std::max (a, c); const bool clicks = std::max (up, down) > -60.0 && over > 12.0;
              check (! clicks, "RAMPA: " + name + ", motor " + juce::String (engine), "rampa " + n1 (std::max (up, down)) + " dBFS por encima de 6 kHz, quieto " + n1 (std::max (a, c)) + ", la nota " + n1 (lv));
          };
          for (int d = 1; d < P::NumDests; ++d)
          {
              const auto n = dests[d]; const int engine = d >= P::DstDroneHarm && d <= P::DstDroneWidth ? 5 : d >= P::DstGrainDensity && d <= P::DstGrainWidth ? 4 : d == P::DstGrain || d == P::DstSpray || d == P::DstGrainShape ? 4
                                                    : d == P::DstMotion || d == P::DstGrainBlend ? 1 : d == P::DstNoise ? 2 : d == P::DstToneGain || d == P::DstAirGain ? 3 : 0;
              one (n, engine, [&] (Bench& b) { b.set (P::slotBase (0), (float) P::SrcMacro1); b.set (P::slotBase (0) + 1, (float) d); b.set (P::slotBase (0) + 2, d == P::DstVolume ? -1.0f : 1.0f); b.set (P::MstValveOn, d == P::DstMstAmount || d == P::DstMstCharacter ? 1.0f : 0.0f); },
                   [] (Bench& b, double at, juce::MidiBuffer&) { b.norm (P::Macro1, (float) at); });
          }
          for (int e = 0; e < 6; ++e)
          {
              one ("bend de -8192 a 8191", e, [] (Bench& b) { b.set (P::BendRange, 12.0f); }, [] (Bench&, double at, juce::MidiBuffer& m) { m.addEvent (Midi::pitchWheel (1, (int) (at * 16383.0)), 0); });
              one ("CC11 (expresion)", e, [] (Bench&) {}, [] (Bench&, double at, juce::MidiBuffer& m) { m.addEvent (Midi::controllerEvent (1, 11, 127 - (int) (at * 127.0)), 0); });
              one ("CC1 al corte del filtro", e, [] (Bench& b) { b.set (P::slotBase (0), (float) P::SrcModWheel); b.set (P::slotBase (0) + 1, (float) P::DstCutoff); b.set (P::slotBase (0) + 2, 1.0f); }, [] (Bench&, double at, juce::MidiBuffer& m) { m.addEvent (Midi::controllerEvent (1, 1, (int) (at * 127.0)), 0); });
              one ("presion al volumen", e, [] (Bench& b) { b.set (P::slotBase (0), (float) P::SrcAftertouch); b.set (P::slotBase (0) + 1, (float) P::DstVolume); b.set (P::slotBase (0) + 2, -1.0f); }, [] (Bench&, double at, juce::MidiBuffer& m) { m.addEvent (Midi::channelPressureChange (1, (int) (at * 127.0)), 0); });
          }
      } },

    { "MODOS", [] (const juce::File& dir)
      {
          // From each way of playing to each other with a note down: how loud the click is; and the next note, is it the one a plugin set that way from the start plays?
          const auto file = write (dir, "bucle130", [] { auto a = tone (48000.0, 2.0, 130.8128, 0.4f); for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (ch, i, a.getSample (ch, i) * (0.35f + 0.65f * std::exp (-(float) (i % 24000) / 9000.0f))); return a; }(), 48000.0);
          const char* names[] { "ONE SHOT", "LOOP", "Slice", "Trozo" };
          const auto put = [] (Bench& b, int mode) { b.set (P::PlayMode, mode == 0 ? 0.0f : 1.0f); b.set (P::LoopKind, mode >= 2 ? 1.0f : 0.0f); b.set (P::SliceShot, mode == 3 ? 1.0f : 0.0f); b.set (P::LoopPlay, 0.0f); b.wait(); };
          const auto one = juce::SystemStats::getEnvironmentVariable ("REANIMA_SOLO", {});
          for (int e = 0; e < 6; ++e)
          {
              if (one.isNotEmpty() && one.getIntValue() != e) continue;
              std::vector<Audio> fresh;
              for (int m = 0; m < 4; ++m) { Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold(); put (b, m); for (int i = 0; i < 300; ++i) { b.play (0.02); juce::Thread::sleep (12); } b.play (0.8, key (true)); b.play (0.5, key (false)); b.play (1.5); for (int i = 0; i < 300; ++i) { b.play (0.02); juce::Thread::sleep (12); } fresh.push_back (b.play (0.6, key (true))); }
              for (int from = 0; from < 4; ++from)
                  for (int to = 0; to < 4; ++to)
                  {
                      if (from == to) continue;
                      Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold(); put (b, from); for (int i = 0; i < 300; ++i) { b.play (0.02); juce::Thread::sleep (12); }
                      Edge edge (48000.0); edge.peak (b.play (0.3, key (true))); const auto still = b.play (0.2); const double s = edge.peak (still);
                      put (b, to); const auto jump = b.play (0.3); const double j = edge.peak (jump);
                      double plain = -200.0; { Bench c; c.proc.loadSampleNow (file); c.wait(); c.set (P::Engine, (float) e); c.wait(); c.hold(); put (c, from); for (int i = 0; i < 300; ++i) { c.play (0.02); juce::Thread::sleep (12); } Edge other (48000.0); other.peak (c.play (0.3, key (true))); other.peak (c.play (0.2)); plain = other.peak (c.play (0.3)); }      // (the same moment of the sample without the change)
                      b.play (0.5, key (false)); b.play (1.5); for (int i = 0; i < 300; ++i) { b.play (0.02); juce::Thread::sleep (12); }
                      const auto next = b.play (0.6, key (true)); const double dl = level (next) - level (fresh[(size_t) to]), dc = colour (fresh[(size_t) to], next);
                      check (! (j > -60.0 && j > std::max (s, plain) + 12.0) && std::abs (dl) < 1.5 && dc < 2.5, juce::String ("MODOS: de ") + names[from] + " a " + names[to] + " sonando, motor " + juce::String (e),
                             "al cambiar " + n1 (j) + " dBFS por encima de 6 kHz (en el mismo momento sin cambiar " + n1 (plain) + ", antes " + n1 (s) + ", la nota " + n1 (level (still)) + "); la nota siguiente, " + n1 (dl) + " dB y " + n1 (dc) + " dB por octavas frente a la de un Reanima puesto asi");
                  }
          }
      } },

    { "WARPX", [] (const juce::File& dir)
      {
          // Pitch and time at both ends at once: Warp with every engine at the ends of the keyboard and of the bend; LOOP at 20 and 999 BPM in the first and last keys
          const auto file = write (dir, "tono130", tone (48000.0, 3.0, 130.8128, 0.4f, true), 48000.0);
          for (int e = 1; e < 6; ++e)
              for (int warp = 0; warp < 3; ++warp)
              {
                  Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold(); b.set (P::WarpMode, (float) warp); b.set (P::BendRange, 24.0f); b.wait();
                  bool good = true; double loudest = -200.0; juce::String text;
                  for (const int n : { 0, 24, 60, 96, 127 })
                      for (const int bend : { 0, 8192, 16383 })
                      {
                          auto m = key (true, n); m.addEvent (Midi::pitchWheel (1, bend), 0);
                          const auto a = b.play (0.5, m), t = b.play (0.3, key (false, n)); good = good && sound (a) && sound (t); loudest = std::max (loudest, top (a));
                          if (bend == 8192) text << n << ": " << n1 (level (a)) << "; ";
                      }
                  juce::MidiBuffer calm; calm.addEvent (Midi::pitchWheel (1, 8192), 0); b.play (0.05, calm);
                  const double end = after (b, 4.0);
                  check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0 && loudest < 6.0, "WARPX: motor " + juce::String (e) + ", Warp " + juce::String (warp) + ", teclas 0 a 127 y bend a los dos lados", "nivel por tecla: " + text + "pico " + n1 (loudest) + ", al soltar " + n1 (end));
              }
          struct Host : juce::AudioPlayHead { double bpm = 120.0, ppq = 0.0; juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setTimeSignature (TimeSignature { 4, 4 }); p.setIsPlaying (true); return p; } };
          for (int algo = 0; algo < 4; ++algo)
          {
              Host host; Bench b; b.proc.setPlayHead (&host); b.proc.loadSampleNow (file); b.wait(); b.set (P::PlayMode, 1.0f); b.set (P::LoopPlay, 0.0f); b.set (P::LoopAlgo, (float) algo); b.set (P::BendRange, 24.0f); b.wait();
              bool good = true; double loudest = -200.0;
              for (const double bpm : { 20.0, 999.0 })
                  for (const int n : { 0, 24, 96, 127 })
                      for (const int bend : { 0, 16383 })
                      {
                          host.bpm = bpm; auto m = key (true, n); m.addEvent (Midi::pitchWheel (1, bend), 0); const auto tick = [&] (double) { host.ppq += 128.0 / 48000.0 * host.bpm / 60.0; };
                          const auto a = b.play (0.8, m, tick), t = b.play (0.2, key (false, n), tick); good = good && sound (a) && sound (t); loudest = std::max (loudest, top (a));
                      }
              const double end = after (b, 4.0);
              check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -100.0, "WARPX: LOOP, calidad " + juce::String (algo) + ", 20 y 999 BPM en las teclas 0 a 127 con el bend a tope", "pico " + n1 (loudest) + ", al soltar " + n1 (end)); b.proc.setPlayHead (&b.head);
          }
      } },

    { "BUSES", [] (const juce::File& dir)
      {
          // Sends and levels add what they say; then both buses full of anything, all of it moving in every block
          const auto file = write (dir, "tono130", tone (48000.0, 6.0, 130.8128, 0.1f), 48000.0);
          const auto with = [&] (float send, float busLevel, bool toMain, int bus)
          {
              Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); const int slot = P::fxMainSlots + (bus == 1 ? P::fxBusSlots : 0);
              int hyper = 0; for (int t = 1; t < Fx::NumTypes; ++t) if (juce::String (Fx::spec (t).name) == "Chorus") hyper = t;
              b.proc.setFxSlotType (slot, hyper); b.set (P::fxOn (slot), 1.0f); b.set (P::fxMix (slot), 0.0f);      // (an effect that lets the sound through as it comes)
              b.set (bus == 1 ? P::FxBus2Send : P::FxBus1Send, send); b.set (bus == 1 ? P::FxBus2Level : P::FxBus1Level, busLevel); b.set (bus == 1 ? P::FxBus2ToMain : P::FxBus1ToMain, toMain ? 1.0f : 0.0f); b.wait();
              b.play (0.5, key (true)); return level (b.play (0.5));
          };
          for (int bus = 0; bus < 2; ++bus)
          {
              const double dry = with (0.0f, 1.0f, false, bus);
              for (const auto& [send, lv] : { std::pair { 1.0f, 1.0f }, { 0.5f, 1.0f }, { 1.0f, 0.5f }, { 0.25f, 0.5f }, { 1.0f, 0.0f } })
                  for (const bool main : { false, true })
                  {
                      const double got = with (send, lv, main, bus) - dry, want = dB (1.0 + send * lv) - dB (1.0);
                      check (std::abs (got - want) < 0.1, "BUSES: BUS " + juce::String (bus + 1) + ", envio " + juce::String (send) + " y nivel " + juce::String (lv) + (main ? ", a Main" : ""), "suma " + juce::String (got, 2) + " dB, le toca " + juce::String (want, 2));
                  }
          }
          Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); juce::Random rng (5); bool good = true; double loudest = -200.0;
          for (int round = 0; round < 30; ++round)
          {
              for (int s = P::fxMainSlots; s < P::numFxSlots; ++s) { b.proc.setFxSlotType (s, 1 + rng.nextInt ((int) Fx::NumTypes - 1)); b.set (P::fxOn (s), 1.0f); for (int k = 0; k < P::fxParamsPerSlot; ++k) b.norm (P::fxParam (s, k), rng.nextBool() ? 1.0f : 0.0f); }
              b.set (P::FxBus1ToMain, (float) (round % 2)); b.set (P::FxBus2ToMain, (float) (round / 2 % 2));
              const auto a = b.play (0.6, key (true, 48 + round % 12), [&] (double) { for (const int p : { P::FxBus1Send, P::FxBus2Send, P::FxBus1Level, P::FxBus2Level }) b.set (p, rng.nextBool() ? 1.0f : 0.0f); });
              good = good && sound (a); loudest = std::max (loudest, top (a)); b.play (0.01, key (false, 48 + round % 12));
          }
          for (int s = P::fxMainSlots; s < P::numFxSlots; ++s) b.set (P::fxOn (s), 0.0f);
          const double end = after (b, 10.0); check (good && b.proc.nonFiniteBlocks.load() == 0 && end < -90.0 && loudest < 0.5, "BUSES: los dos llenos, con mandos en los extremos, envios y niveles a saltos en cada bloque", "pico " + n1 (loudest) + " dBFS, apagados y sueltas las teclas " + n1 (end));
      } },

    { "PASOS", [] (const juce::File& dir)
      {
          // STEP FX switched on and off with a note down, for each of its effects: the click, and whether the note comes back the same
          const auto file = write (dir, "tono130", tone (48000.0, 8.0, 130.8128, 0.4f), 48000.0);
          for (int target = 1; target < StepFx::numTargets; ++target)
          {
              const auto play = [&] (bool use, double& s, double& j)
              {
                  Bench b; b.proc.loadSampleNow (file); b.wait(); b.hold(); juce::Random rng (target); StepFx::Pattern p; p.lane[0].target = target; p.lane[0].rate = 6; StepFx::generate (p, 0, rng); b.proc.setStepFxPattern (p); b.set (P::StepFxStart, 0.0f);
                  Edge edge (48000.0); edge.peak (b.play (0.5, key (true))); s = edge.peak (b.play (0.3)); j = -200.0;
                  if (use) b.set (P::StepFxOn, 1.0f); const double during = edge.peak (b.play (1.0));
                  if (use) b.set (P::StepFxOn, 0.0f); const double out = edge.peak (b.play (0.1)); edge.peak (b.play (0.4)); j = edge.peak (b.play (0.2)); if (use) std::printf ("  al apagarlo %.1f dBFS por encima de 6 kHz; dibujado y sonando, %.1f\n", out, during); b.play (0.9); return b.play (0.5);
              };
              double s = 0, j = 0, s0 = 0, j0 = 0; const auto a = play (true, s, j), plain = play (false, s0, j0); const double d = apart (plain, a); double off = 0.0; for (int i = 0; i < a.getNumSamples(); ++i) off += a.getSample (0, i); off = dB (std::abs (off / a.getNumSamples()));
              check (sound (a) && (d < -40.0 || std::abs (level (a) - level (plain)) < 0.1) && j < s + 12.0 && off < -60.0, "PASOS: apagar STEP FX " + P::u8 (StepFx::targetName (target)) + " con la nota sonando la deja como estaba", "difiere " + n1 (d) + " dB, nivel " + n1 (level (a) - level (plain)) + ", continua " + n1 (off) + ", por encima de 6 kHz " + n1 (j) + " (antes " + n1 (s) + ")");
          }
      } },

    { "AMANO", [] (const juce::File& dir)
      {
          // What ARP and CHD generate against the same notes played by hand
          const auto file = write (dir, "tono130", tone (48000.0, 4.0, 130.8128, 0.3f, true), 48000.0);
          for (int e = 0; e < 6; ++e)
          {
              const auto chord = [&] (bool chd, int type)
              {
                  Bench b; b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold(); b.play (0.3);
                  if (chd) { b.set (P::ChdOn, 1.0f); b.set (P::SecChdSeq, 1.0f); b.set (P::ChdMode, 1.0f); b.set (P::ChdType, (float) type); b.set (P::ChdLead, 0.0f); b.set (P::ChdStrum, 0.0f); b.set (P::ChdHumanize, 0.0f); return b.play (1.0, key (true)); }
                  juce::MidiBuffer m; for (const int n : { 60, type == 2 ? 63 : 64, 67 }) m.addEvent (Midi::noteOn (1, n, (juce::uint8) 100), 0); return b.play (1.0, m);
              };
              for (const int type : { 1, 2 })
              {
                  const auto hand = chord (false, type), hand2 = chord (false, type), made = chord (true, type); const double same = apart (hand, hand2), d = apart (hand, made), dl = level (made) - level (hand), dc = colour (hand, made);
                  check (d < std::max (-60.0, same + 3.0) && std::abs (dl) < 0.5 && dc < 1.5, "AMANO: acorde de CHD (" + juce::String (type == 1 ? "Mayor" : "Menor") + ") contra las mismas tres teclas, motor " + juce::String (e), "difiere " + n1 (d) + " dB (dos veces a mano, " + n1 (same) + "), nivel " + n1 (dl) + ", por octavas " + n1 (dc));
              }
              const auto line = [&] (bool arp)
              {
                  Bench b (48000.0, 125); b.proc.loadSampleNow (file); b.wait(); b.set (P::Engine, (float) e); b.wait(); b.hold(); b.play (0.3 - 0.3 + 0.25);
                  b.head.samples = 0;
                  if (arp) { StepSeq::Pattern p; p.value[(size_t) StepSeq::Gate].fill (1.0f); b.proc.setSeqPattern (p); b.set (P::ArpOn, 1.0f); b.set (P::SecChdSeq, 1.0f); b.set (P::ArpMode, 0.0f); b.set (P::ArpRate, 6.0f); b.set (P::ArpGate, 50.0f); b.set (P::ArpOctaves, 1.0f); return b.play (2.0, key (true)); }
                  Audio out (2, 96000), buf (std::max (2, b.proc.getTotalNumInputChannels()), 125);        // eighths at 120: every 12,000 samples, half of it held
                  for (int at = 0; at < 96000; at += 125) { buf.clear(); juce::MidiBuffer m; if (at % 12000 == 0) m = key (true); else if (at % 12000 == 6000) m = key (false); b.proc.processBlock (buf, m); for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, at, buf, ch, 0, 125); b.head.samples += 125; }
                  return out;
              };
              const auto hand = line (false), made = line (true); Edge x (48000.0), y (48000.0); const double dl = level (made) - level (hand), dc = colour (hand, made), eh = x.peak (hand), em = y.peak (made);
              if (std::abs (dl) >= 0.5) for (int i = 0; i < 16; ++i) { Audio x1 (2, 6000), y1 (2, 6000); for (int ch = 0; ch < 2; ++ch) { x1.copyFrom (ch, 0, hand, ch, i * 6000, 6000); y1.copyFrom (ch, 0, made, ch, i * 6000, 6000); } std::printf ("  semicorchea %2d: a mano %6.1f dB, ARP %6.1f dB\n", i, level (x1), level (y1)); }
              check (std::abs (dl) < 0.5 && dc < 1.5 && em < eh + 3.0, "AMANO: ARP a corcheas contra las mismas notas tocadas, motor " + juce::String (e), "nivel " + n1 (dl) + " dB, por octavas " + n1 (dc) + ", por encima de 6 kHz " + n1 (em) + " (a mano " + n1 (eh) + ")");
          }
      } },

    { "DOSTONOS", [] (const juce::File& dir)
      {
          // Two tones (5003 and 6997 Hz) through the valve and the circuits of FILTER with Drive: what falls where no product of the two can fall is aliasing
          for (const double rate : { 44100.0, 48000.0, 96000.0 })
          {
              const auto file = write (dir, "dos", [&] { Audio a (2, (int) (3.0 * rate)); for (int i = 0; i < a.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, 0.25f * (float) (std::sin (2.0 * pi * 5003.0 * i / rate) + std::sin (2.0 * pi * 6997.0 * i / rate))); return a; }(), rate);
              for (int k = -1; k < 8; ++k)
              {
                  Bench b (rate, 128); b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.set (P::SnapC, 0.0f); b.set (P::MonoBass, 0.0f);
                  if (k >= 0 && k < 3) { b.set (P::MstValveOn, 1.0f); b.set (P::MstCircuit, (float) k); b.set (P::MstAmount, 100.0f); }
                  if (k >= 3) { b.set (P::FltOn, 1.0f); b.set (P::FltType, 0.0f); b.set (P::FltCircuit, (float) (k - 3)); b.set (P::FltFreq, 20000.0f); b.set (P::FltRes, 0.0f); b.set (P::FltDrive, 24.0f); }
                  b.wait(); b.play (0.5, key (true)); const int n = (int) (0.4 * rate); const auto a = b.play (0.5);
                  const double most = std::max (partial (a, 5003.0, rate, 0, n), partial (a, 6997.0, rate, 0, n)); double product = -200.0, other = -200.0, at = 0.0;
                  for (double f = 60.0; f < std::min (18000.0, 0.45 * rate); f += 3.0)
                  {
                      double near = 1.0e9; for (int p = -9; p <= 9; ++p) for (int q = -9; q <= 9; ++q) if (std::abs (p) + std::abs (q) <= 9) near = std::min (near, std::abs (f - std::abs (p * 5003.0 + q * 6997.0)));
                      const double v = partial (a, f, rate, 0, n); if (near < 25.0) { if (std::min (std::abs (f - 5003.0), std::abs (f - 6997.0)) > 25.0) product = std::max (product, v); } else if (near > 60.0 && v > other) { other = v; at = f; }
                  }
                  const char* circuits[] { "Clean", "OSR", "MS2", "SMP", "PRD" };
                  check (sound (a) && other - most < -50.0, "DOSTONOS: " + (k < 0 ? juce::String ("sin nada") : k < 3 ? "valvula " + juce::String (k) + " al 100 %" : juce::String ("FILTER ") + circuits[k - 3] + " con Drive 24 dB") + " a " + juce::String ((int) rate) + " Hz",
                         "intermodulacion " + n1 (product - most) + " dB, fuera de sitio " + n1 (other - most) + " dB (en " + juce::String ((int) at) + " Hz)");
              }
          }
      } },

    { "PREVIA", [] (const juce::File& dir)
      {
          // The browser's preview: its pitch and level whatever the rates, no click at its start, its end or when another is chosen, and the note that sounds untouched
          for (const double rate : { 44100.0, 48000.0, 96000.0 })
              for (const double fileRate : { 22050.0, 44100.0, 48000.0, 96000.0 })
              {
                  const auto file = write (dir, "previa" + juce::String ((int) fileRate), tone (fileRate, 1.0, 500.0, 0.25f), fileRate); const auto other = write (dir, "previa2", tone (48000.0, 1.0, 700.0, 0.25f), 48000.0);
                  Bench b (rate, 128); b.play (0.1); Edge edge (rate); const auto ready = [&] { for (int i = 0; i < 2000 && b.proc.isPreviewDecoding(); ++i) juce::Thread::sleep (2); };
                  b.proc.previewFile (file); ready(); const auto a = b.play (0.6); double best = -200.0, at = 0.0; const int n = (int) (0.3 * rate);
                  for (double f = 480.0; f < 520.0; f += 0.5) if (const double p = partial (a, f, rate, (int) (0.2 * rate), n); p > best) { best = p; at = f; }
                  const double begin = edge.peak (a); b.proc.previewFile (other); ready(); const double change = edge.peak (b.play (0.3)); b.proc.stopPreview(); const double stop = edge.peak (b.play (0.3)), end = level (b.play (0.3)); b.proc.previewFile (file); ready(); const double whole = edge.peak (b.play (1.5));
                  check (std::abs (at - 500.0) < 1.0 && end < -100.0 && std::max ({ begin, change, stop, whole }) < -50.0, "PREVIA: archivo a " + juce::String ((int) fileRate) + " Hz en un proyecto a " + juce::String ((int) rate),
                         "suena a " + n1 (at) + " Hz y " + n1 (best) + " dBFS; por encima de 6 kHz: al empezar " + n1 (begin) + ", al elegir otro " + n1 (change) + ", al parar " + n1 (stop) + ", hasta el final " + n1 (whole) + "; parada, " + n1 (end));
              }
          Bench b, c; const auto file = write (dir, "nota", tone (48000.0, 4.0, 130.8128, 0.3f, true), 48000.0), other = write (dir, "previa2", tone (48000.0, 1.0, 700.0, 0.25f), 48000.0);
          for (auto* x : { &b, &c }) { x->proc.loadSampleNow (file); x->wait(); x->hold(); x->play (0.5, key (true)); }
          b.proc.previewFile (other); for (int i = 0; i < 2000 && b.proc.isPreviewDecoding(); ++i) juce::Thread::sleep (2); b.play (0.5); c.play (0.5); b.proc.stopPreview(); b.play (0.5); c.play (0.5);
          const auto x = b.play (0.5), y = c.play (0.5); check (apart (y, x) < -100.0, "PREVIA: la nota que sonaba sigue igual despues", "difiere " + n1 (apart (y, x)) + " dB");
      } },
    { "REPOSO", [] (const juce::File& dir)
      {
          // Does it keep memory? Every control moved at random for a while (engine, sense and all, so analyses too), the first project back, and the memory at rest: 12 times
          const auto file = write (dir, "bucle", tone (48000.0, 3.0, 130.8128, 0.4f, true), 48000.0);
          Bench b (48000.0, 64); b.proc.loadSampleNow (file); b.wait(); juce::MemoryBlock start; b.proc.getStateInformation (start); juce::Random rng (3);
          const auto rest = [&] { b.proc.setStateInformation (start.getData(), (int) start.getSize()); b.wait(); juce::MidiBuffer m; for (int n = 0; n < 128; ++n) m.addEvent (Midi::noteOff (1, n), 0); b.play (3.0, m); for (int i = 0; i < 100; ++i) { b.play (0.01); juce::Thread::sleep (10); } b.wait(); return memoryMB(); };
          std::vector<double> mb { rest() };
          for (int cycle = 0; cycle < 12; ++cycle)
          {
              for (int i = 0; i < 60; ++i) { b.play (0.15, key (true, 48 + rng.nextInt (24)), [&] (double) { for (int k = 0; k < 40; ++k) { const int p = rng.nextInt (P::Count); b.norm (p, rng.nextFloat()); } }); b.play (0.05, key (false, 48 + rng.nextInt (24))); juce::Thread::sleep (20); }
              mb.push_back (rest()); std::printf ("  vuelta %d: %.0f MB en reposo\n", cycle + 1, mb.back()); std::fflush (stdout);
          }
          double early = 0.0, late = 0.0; for (int i = 1; i <= 4; ++i) { early += mb[(size_t) i] / 4.0; late += mb[(size_t) i + 8] / 4.0; }
          check (late < early + 20.0, "REPOSO: la memoria en reposo no crece vuelta a vuelta", "al principio " + n1 (mb[0]) + " MB; vueltas 1 a 4, " + n1 (early) + "; 9 a 12, " + n1 (late));
      } },
    { "DESTINOS", [] (const juce::File& dir)
      {
          // Each destination of the matrix with what it needs switched on: moved up and down from the middle by Macro 1, is it heard?
          const auto file = write (dir, "tono130", [] { auto a = tone (48000.0, 4.0, 130.8128, 0.3f, true); juce::Random r (4); for (int i = 0; i < a.getNumSamples(); ++i) { const float x = 0.02f * (r.nextFloat() * 2.0f - 1.0f); a.addSample (0, i, x); a.addSample (1, i, -x); } return a; }(), 48000.0);
          const auto dests = P::choicesOf (P::slotBase (0) + 1);
          // a note whose brightness comes and goes, for Movimiento
          const auto alive = write (dir, "brillo130", [] { Audio a (2, 4 * 48000); for (int i = 0; i < a.getNumSamples(); ++i) { const double at = i / 48000.0, open = 0.5 + 0.5 * std::sin (2.0 * pi * 1.7 * at); double v = 0.0; for (int h = 1; h <= 16; ++h) v += std::sin (2.0 * pi * 130.8128 * h * at + h) * std::pow (0.35 + 0.6 * open, h - 1.0); for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, (float) (0.12 * v)); } return a; }(), 48000.0);
          const auto only = juce::SystemStats::getEnvironmentVariable ("REANIMA_SOLO", {}).getIntValue();      // 1: only the six that need more than the rest
          for (int d = 1; d < P::NumDests; ++d)
          {
              if (only && d != P::DstBow && d != P::DstBreath && d != P::DstXyX && d != P::DstXyY && d != P::DstMotion && d != P::DstLife) continue;
              const int engine = d == P::DstBreath ? 1 : d == P::DstBow ? 2 : d >= P::DstDroneHarm && d <= P::DstDroneWidth ? 5 : (d >= P::DstGrainDensity && d <= P::DstGrainWidth) || d == P::DstGrain || d == P::DstSpray || d == P::DstGrainShape || d == P::DstStart ? 4
                               : d == P::DstMotion || d == P::DstGrainBlend ? 1 : d == P::DstNoise || d == P::DstTransient ? 2 : d == P::DstToneGain || d == P::DstAirGain ? 3 : 0;
              const auto play = [&] (float amount)
              {
                  Bench b (48000.0, 128); b.proc.loadSampleNow (d == P::DstMotion || d == P::DstLife ? alive : file); b.wait(); b.set (P::Engine, (float) engine); b.wait(); b.hold();
                  // the middle of the control it moves, and what makes that control matter
                  b.set (P::FltOn, 1.0f); b.set (P::FltType, d == P::DstMorph ? (float) P::Morph : 0.0f); b.set (P::FltCircuit, 1.0f); b.set (P::FltFreq, 900.0f); b.set (P::FltRes, 0.4f); b.set (P::FltDrive, d == P::DstDrive ? 6.0f : 0.0f);
                  if (d == P::DstFltMix) b.norm (P::FltMix, 0.5f);
                  if (d == P::DstGrainBlend) { b.set (P::SustainType, 1.0f); b.norm (P::GrainBlend, 0.5f); }
                  if (d == P::DstDroneWidth) b.norm (P::DroneWidth, 0.5f);
                  if (d == P::DstDetune) { b.set (P::Unison, 4.0f); }
                  if (d == P::DstLfo1Rate || d == P::DstLfo2Rate || d == P::DstLfo3Rate) { b.set (P::slotBase (1), (float) (d == P::DstLfo1Rate ? P::SrcLfo1 : d == P::DstLfo2Rate ? P::SrcLfo2 : P::SrcLfo3)); b.set (P::slotBase (1) + 1, (float) P::DstVolume); b.set (P::slotBase (1) + 2, -1.0f); }
                  if (d == P::DstFltEnv) { b.set (P::slotBase (1), 0.0f); }
                  if (d == P::DstBow || d == P::DstBreath) { b.set (P::Bow, 0.5f); b.set (P::Breath, 0.5f); b.set (P::SustainType, 1.0f); b.set (P::AmpD, 600.0f); b.set (P::AmpS, 0.2f); }
                  if (d == P::DstLife) { b.set (P::SustainType, 1.0f); b.norm (P::BedLife, 0.5f); }
                  if (d == P::DstMotion) { b.set (P::SustainType, 1.0f); b.set (P::SustainMotion, 0.5f); }
                  if (d == P::DstXyX || d == P::DstXyY) { b.set (P::StepFxOn, 1.0f); StepFx::Pattern p; p.lane[0].target = 1; juce::Random r (1); StepFx::generate (p, 0, r); p.xy[0] = StepFx::XyDepth1; p.xy[2] = StepFx::XyMix; b.set (P::StepFxX, 0.5f); b.set (P::StepFxY, 0.5f); b.proc.setStepFxPattern (p); }
                  if (d == P::DstBus1Send || d == P::DstBus1Level || d == P::DstBus2Send || d == P::DstBus2Level || d == P::DstFxMain) for (const int slot : { 0, P::fxMainSlots, P::fxMainSlots + P::fxBusSlots }) { b.proc.setFxSlotType (slot, 8); b.set (P::fxOn (slot), 1.0f); b.set (P::fxMix (slot), 0.8f); b.set (P::FxBus1Send, 0.5f); b.set (P::FxBus2Send, 0.5f); b.set (P::FxBus1Level, 0.5f); b.set (P::FxBus2Level, 0.5f); b.set (P::FxMainLevel, 0.5f); }
                  if (d == P::DstArpGate || d == P::DstArpSwing || d == P::DstArpDensity) { b.set (P::ArpOn, 1.0f); b.set (P::SecChdSeq, 1.0f); b.set (P::ArpRate, 9.0f); b.set (P::ArpGate, 60.0f); b.set (P::ArpSwing, 50.0f); b.set (P::ArpDensity, 0.0f); }
                  if (d == P::DstMstAmount || d == P::DstMstCharacter) { b.set (P::MstValveOn, 1.0f); b.set (P::MstAmount, 50.0f); }
                  b.set (P::slotBase (0), (float) P::SrcMacro1); b.set (P::slotBase (0) + 1, (float) d); b.set (P::slotBase (0) + 2, amount); b.set (P::Macro1, 1.0f); b.wait(); b.play (0.3); b.head.samples = 0;
                  return b.play (2.0, key (true));
              };
              const auto none = play (0.0f), again = play (0.0f), up = play (1.0f), down = play (-1.0f); const double same = apart (none, again), same2 = colour (none, again), u = apart (none, up), w = apart (none, down);
              const double cu = std::max (colour (none, up), std::abs (level (up) - level (none))), cw = std::max (colour (none, down), std::abs (level (down) - level (none)));
              const bool acts = engine == 0 || same < -60.0 ? std::max (u, w) > std::max (-50.0, same + 10.0) : std::max (cu, cw) > same2 + 0.5;
              check (acts, "DESTINOS: " + dests[d] + ", motor " + juce::String (engine), "arriba " + n1 (u) + " dB, abajo " + n1 (w) + " (repetida, " + n1 (same) + "); por octavas " + n1 (cu) + " y " + n1 (cw) + " (repetida, " + n1 (same2) + ")");
          }
      } },

    { "VALVULA", [] (const juce::File& dir)
      {
          // The valve with tones of 100 Hz, 1 and 10 kHz at three levels: more harmonics with more Amount, nothing out of place, and the level held
          for (const double hz : { 100.0, 1000.0, 10000.0 })
              for (const float gain : { 0.01f, 0.1f, 0.9f })
                  for (int circuit = 0; circuit < 3; ++circuit)
                  {
                      const double rate = 48000.0; const auto file = write (dir, "tono", [&] { Audio a (2, 96000); for (int i = 0; i < a.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, gain * (float) std::sin (2.0 * pi * hz * i / rate)); return a; }(), rate);
                      double harm[3] {}, other[3] {}, lv[3] {}; bool good = true; const float amounts[] { 0.0f, 50.0f, 100.0f };
                      for (int k = 0; k < 3; ++k)
                      {
                          Bench b (rate, 128); b.proc.loadSampleNow (file); b.wait(); b.hold(); b.set (P::MstLimiter, 0.0f); b.set (P::SnapC, 0.0f); b.set (P::MonoBass, 0.0f); b.set (P::Volume, 0.0f); b.set (P::MstValveOn, 1.0f); b.set (P::MstCircuit, (float) circuit); b.set (P::MstAmount, amounts[k]);
                          b.play (0.5, key (true)); const auto a = b.play (0.5); const int n = 19200; good = good && sound (a); const double f0 = partial (a, hz, rate, 0, n); harm[k] = other[k] = -200.0; lv[k] = level (a);
                          for (int h = 2; h * hz < 20000.0 && h < 30; ++h) harm[k] = std::max (harm[k], partial (a, h * hz, rate, 0, n) - f0);
                          for (double f = 40.0; f < 20000.0; f += 7.0) if (std::abs (f - hz * std::round (f / hz)) > 25.0) other[k] = std::max (other[k], partial (a, f, rate, 0, n) - f0);
                      }
                      check (good && other[2] < -60.0 && (hz > 9999.0 || harm[2] >= harm[1] - 1.0), "VALVULA: circuito " + juce::String (circuit) + ", " + juce::String ((int) hz) + " Hz a " + n1 (dB (gain)) + " dBFS",
                             "armonicos con Amount 0, 50 y 100: " + n1 (harm[0]) + ", " + n1 (harm[1]) + ", " + n1 (harm[2]) + " dB; fuera de sitio " + n1 (other[0]) + ", " + n1 (other[1]) + ", " + n1 (other[2]) + "; nivel " + n1 (lv[0]) + ", " + n1 (lv[1]) + ", " + n1 (lv[2]));
                  }
      } },
    { "CORRELA", [] (const juce::File& dir)
      {
          // The correlation shown against the one of what really comes out, with everything else at work: engines, modes, FX, STEP FX, WIDTH, valve and limiter
          juce::Random rng (17); double worst = 0.0; juce::String where; int asked = 0, wrong = 0;
          for (int k = 0; k < 48; ++k)
          {
              Audio s = noise (48000.0, 3.0, 0.2f, 100 + k); for (int i = 0; i < s.getNumSamples(); ++i) s.setSample (1, i, s.getSample (0, i) * (k % 3 - 1) * 0.6f + s.getSample (1, i) * 0.5f);
              Bench b (k % 2 == 0 ? 48000.0 : 44100.0, 64 << (k % 4)); b.proc.loadSampleNow (write (dir, "corr", s, 48000.0)); b.wait(); b.set (P::Engine, (float) (k % 6)); b.wait(); b.hold();
              b.set (P::PlayMode, k % 4 == 3 ? 1.0f : 0.0f); b.set (P::Width, (float) rng.nextInt (151)); b.set (P::MonoBass, (float) rng.nextInt (300)); b.set (P::MstValveOn, (float) rng.nextInt (2)); b.set (P::MstLimiter, (float) rng.nextInt (3));
              for (int f = 0; f < 3; ++f) { b.proc.setFxSlotType (f, 1 + rng.nextInt ((int) Fx::NumTypes - 1)); b.set (P::fxOn (f), 1.0f); b.set (P::fxMix (f), rng.nextFloat()); }
              if (k % 5 == 0) { b.set (P::StepFxOn, 1.0f); StepFx::Pattern p; p.lane[0].target = 1 + rng.nextInt (StepFx::numTargets - 1); StepFx::generate (p, 0, rng); b.proc.setStepFxPattern (p); }
              b.wait(); b.play (0.5, key (true));
              for (int i = 0; i < 4; ++i)
              {
                  const auto a = b.play (2.0); double ll = 0.0, rr = 0.0, lr = 0.0;       // the same running mean, of 300 ms, over what came out
                  for (int n = 0; n < a.getNumSamples(); ++n) { const double c = 1.0 / (0.3 * b.rate), l = a.getSample (0, n), r = a.getSample (1, n); ll += c * (l * l - ll); rr += c * (r * r - rr); lr += c * (l * r - lr); }
                  if (ll < 1.0e-9 || rr < 1.0e-9) continue;
                  const double real = lr / std::sqrt (ll * rr), shown = b.proc.correlationNow().value; ++asked; if (! std::isfinite (shown) || std::abs (shown) > 1.0001) ++wrong;
                  if (std::abs (real - shown) > worst) { worst = std::abs (real - shown); where = "caso " + juce::String (k) + ": sale " + juce::String (real, 3) + ", ensena " + juce::String (shown, 3); }
              }
          }
          check (asked > 100 && wrong == 0 && worst < 0.08, "CORRELA: la correlacion que ensena contra la de la salida, con 48 mezclas de motores, modos y efectos", juce::String (asked) + " medidas, la que mas difiere " + juce::String (worst, 3) + " (" + where + ")");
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
