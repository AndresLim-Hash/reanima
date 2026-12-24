// The table of combinations of the extreme audit (24-12-2026): each row of the table (docs/.../combinaciones_*.csv) sets the
// whole plugin one way, plays the same short piece and measures what comes out. One line a case, with | between the fields.
//
//   ReanimaEstres combina <table.csv> <first row> <rows>
//
// Only synthetic sounds. What must always hold is a failure (a value that is no number, a block silenced, sound over the limiter's
// ceiling, a note that never ends, a project that does not come back the same); the rest is only written down.

#include "Params.h"
#include "PluginProcessor.h"
#include "FxRack.h"
#include <cmath>
#include <cstdio>

void check (bool ok, const juce::String& what, const juce::String& detail);
void combinations (const juce::File& table, int first, int rows, const juce::File& folder);

namespace
{
using Audio = juce::AudioBuffer<float>;
constexpr double twoPi = juce::MathConstants<double>::twoPi;

struct Clock : juce::AudioPlayHead
{
    double ppq = 0.0;
    juce::int64 samples = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (120.0);
        p.setPpqPosition (ppq);
        p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        p.setTimeSignature (TimeSignature { 4, 4 });
        p.setTimeInSamples (samples);
        p.setIsPlaying (true);
        return p;
    }
};

Audio material (const juce::String& what, double rate)
{
    juce::Random rng (77);
    const int n = (int) (1.2 * rate);
    Audio a (2, n);
    a.clear();
    double pink[2][3] = {};
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        double l = 0.0, r = 0.0;
        if (what == "impulso") l = r = i == n / 3 ? 1.0 : 0.0;
        else if (what == "seno") l = r = 0.5 * std::sin (twoPi * 220.0 * t);
        else if (what == "barrido") l = r = 0.5 * std::sin (twoPi * 30.0 * 1.2 / std::log (500.0) * (std::pow (500.0, t / 1.2) - 1.0));     // 30 Hz to 15 kHz
        else if (what == "ruido blanco") { l = 0.4 * (rng.nextDouble() * 2.0 - 1.0); r = 0.4 * (rng.nextDouble() * 2.0 - 1.0); }
        else if (what == "ruido rosa")
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const double w = rng.nextDouble() * 2.0 - 1.0;
                auto& p = pink[ch];
                p[0] = 0.99765 * p[0] + w * 0.0990460;
                p[1] = 0.96300 * p[1] + w * 0.2965164;
                p[2] = 0.57000 * p[2] + w * 1.0526913;
                (ch == 0 ? l : r) = 0.12 * (p[0] + p[1] + p[2] + w * 0.1848);
            }
        }
        else if (what == "multitono") { for (const double f : { 110.0, 331.0, 997.0, 2503.0, 6007.0, 12007.0 }) l += 0.12 * std::sin (twoPi * f * t + f); r = l; }
        else if (what == "contrafase") { l = 0.5 * std::sin (twoPi * 220.0 * t); r = -l; }
        else if (what == "graves intensos") l = r = 0.9 * std::tanh (2.0 * std::sin (twoPi * 45.0 * t));
        else if (what == "ruido tras un hueco") { if (t > 0.4) { l = 0.4 * (rng.nextDouble() * 2.0 - 1.0); r = l; } }
        else if (what == "ruido con un hueco") { if (t < 0.2 || t > 0.8) { l = 0.4 * (rng.nextDouble() * 2.0 - 1.0); r = l; } }
        else if (what == "golpe tras un hueco") { if (t > 0.4) { l = 0.8 * std::exp (-(t - 0.4) * 25.0) * std::sin (twoPi * 180.0 * (t - 0.4)); r = l; } }
        else if (what == "musical")
        {
            const double beat = std::fmod (t, 0.3);
            const double f = 196.0 * std::exp2 (std::floor (t / 0.3) * 3.0 / 12.0);
            for (int h = 1; h <= 10; ++h) l += 0.35 / h * std::sin (twoPi * f * h * t) * std::exp (-beat * (3.0 + h));
            r = l * 0.8;
            l += 0.15 * std::exp (-beat * 60.0) * (rng.nextDouble() * 2.0 - 1.0);
        }
        a.setSample (0, i, (float) l);
        a.setSample (1, i, (float) r);
    }
    return a;
}

double db (double x) { return 20.0 * std::log10 (x + 1.0e-10); }

// The peak between the samples, sixteen times finer, looked for only where the samples come near the loudest.
double realPeak (const Audio& y)
{
    constexpr int over = 16, half = 48;
    double peak = 0.0, loudest = 0.0;
    for (int ch = 0; ch < y.getNumChannels(); ++ch) loudest = std::max (loudest, (double) y.getMagnitude (ch, 0, y.getNumSamples()));
    peak = loudest;
    for (int ch = 0; ch < y.getNumChannels(); ++ch)
    {
        const float* x = y.getReadPointer (ch);
        for (int i = half; i + half < y.getNumSamples(); ++i)
        {
            if (std::max (std::abs (x[i]), std::abs (x[i + 1])) < 0.8 * loudest) continue;
            for (int q = 1; q < over; ++q)
            {
                double v = 0.0;
                for (int j = -half + 1; j <= half; ++j)
                {
                    const double d = j - (double) q / over;
                    v += x[i + j] * std::sin (juce::MathConstants<double>::pi * d) / (juce::MathConstants<double>::pi * d) * (0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * d / (half + 1)));
                }
                peak = std::max (peak, std::abs (v));
            }
        }
    }
    return peak;
}

struct Row
{
    juce::StringArray names, values;
    juce::String of (const char* name) const { return values[names.indexOf (name)]; }
    bool is (const char* name, const char* value) const { return of (name) == value; }
};
}

void combinations (const juce::File& table, int first, int rows, const juce::File& folder)
{
    juce::StringArray lines;
    table.readLines (lines);
    juce::StringArray names;
    names.addTokens (lines[0], ",", "");
    for (int at = first; at < first + rows && at < lines.size(); ++at)
    {
        if (lines[at].trim().isEmpty()) continue;
        Row c;
        c.names = names;
        c.values.addTokens (lines[at], ",", "");
        const auto id = c.of ("caso");
        std::printf ("EMPIEZA|%s\n", id.toRawUTF8());
        std::fflush (stdout);
        juce::Random rng ((juce::int64) (c.names.contains ("semilla") ? c.of ("semilla") : id).hashCode64());        // (a variant of a case keeps its seed)

        const double rate = c.of ("frecuencia").getDoubleValue();
        const int block = c.of ("buffer").getIntValue();
        const auto wav = folder.getChildFile ("combina_" + id + ".wav");
        {
            const auto a = material (c.of ("material"), rate);
            auto out = wav.createOutputStream();
            juce::WavAudioFormat format;
            if (std::unique_ptr<juce::AudioFormatWriter> w (format.createWriterFor (out.get(), rate, 2, 24, {}, 0)); w != nullptr)
            {
                out.release();
                w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
            }
        }

        Clock clock;
        ReanimaProcessor proc;
        proc.setPlayHead (&clock);
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, rate, block);
        proc.prepareToPlay (rate, block);
        const auto set = [&] (int p, float v) { auto* q = proc.apvts.getParameter (P::defs()[(size_t) p].id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        const auto pick = [&] (const char* factor, std::initializer_list<const char*> options)
        {
            int k = 0;
            for (const auto* o : options) { if (c.is (factor, o)) return k; ++k; }
            std::printf ("AVISO|%s|valor desconocido en %s: %s\n", id.toRawUTF8(), factor, c.of (factor).toRawUTF8());
            return 0;
        };

        // the knobs that are not columns of the table: as they come, all down, all up or at random
        std::vector<std::pair<int, float>> knobs;
        const auto how = c.of ("mandos");
        if (how != "de serie")
        {
            const std::vector<int> kept { P::Volume, P::MstOutput, P::MstCeiling, P::FxMainLevel, P::FxBus1Level, P::FxBus2Level, P::SampleGain, P::Unison, P::Width, P::LoopBpm,
                                          P::Engine, P::NewEngines, P::PlayMode, P::LoopKind, P::SliceShot, P::WarpMode, P::LoopAlgo, P::PolyMode, P::SustainMode, P::FltOn, P::FltType,
                                          P::FltCircuit, P::StepFxOn, P::ArpOn, P::ArpMode, P::ChdOn, P::MstValveOn, P::MstCircuit, P::MstLimiter, P::SampleAuto, P::SliceStart, P::FxBus1Send, P::FxBus2Send };
            for (int p = 0; p < P::FxSlotBase; ++p)
            {
                const auto& d = P::defs()[(size_t) p];
                const juce::String name (d.id);
                if (std::find (kept.begin(), kept.end(), p) != kept.end()) continue;
                if (how == "al azar")
                    knobs.push_back ({ p, d.kind == P::Def::Float ? d.min + rng.nextFloat() * (d.max - d.min) : (float) rng.nextInt (d.kind == P::Def::Bool ? 2 : juce::StringArray::fromTokens (d.choices, "|", "").size()) });
                else if (d.kind == P::Def::Float && ! name.containsIgnoreCase ("start") && ! name.containsIgnoreCase ("end"))
                    knobs.push_back ({ p, how == "al minimo" ? d.min : d.max });
            }
        }
        // CARGA-02, known: a silent sample never finishes loading with B, C, D and F; 20 s are enough to see it
        const bool knownHang = c.is ("material", "silencio") && ! c.is ("motor", "A") && ! c.is ("motor", "E");
        const int firstSlice = c.names.contains ("trozo_desde") ? c.of ("trozo_desde").getIntValue() : c.of ("generador").contains ("CHD") ? 60 : 36;         // (with CHD the keys up to Si2 are its buttons)
        const auto apply = [&]
        {
            for (const auto& [p, v] : knobs) set (p, v);
            // optional column «fija»: id=value;id=value, to change one knob of a case drawn by chance
            if (c.names.contains ("fija"))
                for (const auto& one : juce::StringArray::fromTokens (c.of ("fija"), ";", ""))
                    for (int p = 0; p < (int) P::Count; ++p)
                        if (one.upToFirstOccurrenceOf ("=", false, false).trim() == P::defs()[(size_t) p].id) set (p, one.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
            set (P::Engine, (float) pick ("motor", { "A", "B", "C", "D", "E", "F" }));
            set (P::NewEngines, c.is ("motores_nuevos", "si") ? 1.0f : 0.0f);
            const int mode = pick ("modo", { "ONE SHOT", "LOOP Normal", "LOOP Slice", "Trozo ONE SHOT" });
            set (P::PlayMode, mode == 0 ? 0.0f : 1.0f);
            set (P::LoopKind, mode >= 2 ? 1.0f : 0.0f);
            set (P::SliceShot, mode == 3 ? 1.0f : 0.0f);
            set (P::SliceStart, (float) firstSlice);
            set (P::FxBus1Send, c.is ("fx", "BUS 1") || c.is ("fx", "todas las ranuras") ? 0.6f : 0.0f);       // a bus is heard only with its send up
            set (P::FxBus2Send, c.is ("fx", "BUS 2") || c.is ("fx", "todas las ranuras") ? 0.6f : 0.0f);
            set (P::WarpMode, (float) pick ("warp", { "Re-Pitch", "Tonos", "Textura" }));
            set (P::LoopAlgo, (float) pick ("calidad_loop", { "Auto", "Beats", "Complex", "Complex Pro", "Rubber Band" }));
            set (P::PolyMode, (float) pick ("voces", { "Poly", "Mono", "Legato" }));
            set (P::Unison, c.of ("unisono").getFloatValue());
            set (P::SustainMode, (float) pick ("sustain", { "Loop", "Granular", "Freeze" }));
            const int filter = pick ("filtro", { "apagado", "Lowpass", "Highpass", "Bandpass", "Notch", "Morph", "DJ", "Comb", "Vowel", "Armonico" });
            set (P::FltOn, filter > 0 ? 1.0f : 0.0f);
            set (P::FltType, (float) std::max (0, filter - 1));
            set (P::FltCircuit, (float) pick ("circuito", { "Clean", "OSR", "MS2", "SMP", "PRD" }));
            set (P::StepFxOn, c.is ("step_fx", "apagado") ? 0.0f : 1.0f);
            const int generator = pick ("generador", { "nada", "ARP", "SEQ", "CHD", "CHD+ARP", "CHD+SEQ" });
            set (P::ChdOn, generator >= 3 ? 1.0f : 0.0f);
            set (P::ArpOn, generator == 1 || generator == 2 || generator >= 4 ? 1.0f : 0.0f);
            set (P::ArpMode, generator == 2 || generator == 5 ? 1.0f : 0.0f);
            const int valve = pick ("valvula", { "apagada", "Suave", "Intenso", "Denso" });
            set (P::MstValveOn, valve > 0 ? 1.0f : 0.0f);
            set (P::MstCircuit, (float) std::max (0, valve - 1));
            set (P::MstLimiter, (float) pick ("limitador", { "Apagado", "LIMITER", "DIRECT" }));
            set (P::Width, c.of ("width").getFloatValue());
            set (P::SampleAuto, (float) pick ("auto_gain", { "Apagado", "Sample", "Por trozo" }));
        };
        apply();
        juce::String effects;
        {
            const auto where = c.of ("fx");
            for (int s = 0; s < P::numFxSlots; ++s)
            {
                const int chain = s < P::fxMainSlots ? 0 : s < P::fxMainSlots + P::fxBusSlots ? 1 : 2;
                const bool on = where == "todas las ranuras" || (where == "Main" && chain == 0) || (where == "BUS 1" && chain == 1) || (where == "BUS 2" && chain == 2);
                const int type = on ? 1 + rng.nextInt (Fx::NumTypes - 1) : 0;
                set (P::fxType (s), (float) type);
                set (P::fxOn (s), on ? 1.0f : 0.0f);
                const auto& spec = Fx::spec (type);
                set (P::fxMix (s), spec.defaultMix);
                for (size_t k = 0; k < spec.params.size() && k < (size_t) P::fxParamsPerSlot; ++k)
                    set (P::fxParam (s, (int) k), how == "al minimo" ? 0.0f : how == "al maximo" ? 1.0f : how == "al azar" ? rng.nextFloat() : Fx::toNorm (spec.params[k], spec.params[k].def));
                if (type > 0) effects << spec.name << " ";
            }
        }
        // optional column «sin_fx»: slots (0,1,2...) or «todos», switched off after being drawn: the rest of the case stays the same
        if (c.names.contains ("sin_fx"))
            for (int s = 0; s < P::numFxSlots; ++s)
                if (c.of ("sin_fx") == "todos" || juce::StringArray::fromTokens (c.of ("sin_fx"), ",", "").contains (juce::String (s))) set (P::fxOn (s), 0.0f);
        if (! c.is ("step_fx", "apagado"))
        {
            StepFx::Pattern p;
            for (int l = 0; l < (c.is ("step_fx", "todos") ? StepFx::numLanes : 1); ++l)
            {
                p.lane[(size_t) l].target = 1 + rng.nextInt (StepFx::numTargets - 1);
                p.lane[(size_t) l].rate = rng.nextInt (StepFx::numRates);
                effects << "STEP:" << StepFx::targetName (p.lane[(size_t) l].target) << " ";
                StepFx::generate (p, l, rng);
            }
            proc.setStepFxPattern (p);
        }
        const bool detail = juce::SystemStats::getEnvironmentVariable ("REANIMA_COMBINA_DETALLE", {}).isNotEmpty();
        if (c.of ("generador").contains ("SEQ"))
        {
            StepSeq::Pattern p;
            StepSeq::generate (p, -1, 0.8f, rng);
            proc.setSeqPattern (p);
            if (detail) std::printf ("patron %s\n", p.toString().toRawUTF8());
        }
        const auto wait = [&]
        {
            const auto t0 = juce::Time::getMillisecondCounter();
            proc.serviceMessageThread();
            while (proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < (knownHang ? 20000u : 240000u)) { juce::Thread::sleep (2); proc.serviceMessageThread(); }
            proc.serviceMessageThread();
            return ! proc.isLoading();
        };
        const auto load0 = juce::Time::getMillisecondCounterHiRes();
        proc.loadSampleNow (wav);
        bool loaded = wait();
        proc.setSliceMarks ({ 0, (int) (0.3 * rate), (int) (0.6 * rate), (int) (0.9 * rate) });
        apply();                        // a sample just loaded may have moved some
        loaded = wait() && loaded;
        const double loadSeconds = (juce::Time::getMillisecondCounterHiRes() - load0) / 1000.0;

        // the piece: a chord, bent and with a knob moving, let go; eight short notes; then silence until it ends (12 s at most)
        const int notes = c.of ("notas_a_la_vez").getIntValue();
        const juce::int64 body = (juce::int64) (3.4 * rate), longest = (juce::int64) ((c.names.contains ("cola") ? 3.4 + c.of ("cola").getDoubleValue() : 15.4) * rate);
        const bool sliced = c.is ("modo", "LOOP Slice") || c.is ("modo", "Trozo ONE SHOT");
        // (CHD over slices: one white key, its chord on the first slice; with several down the last one's chord wins, whose notes may have no slice)
        const bool chordOnSlices = sliced && c.of ("generador").contains ("CHD");
        const int lone = chordOnSlices ? firstSlice : sliced ? firstSlice + 1 : 60, low = firstSlice;
        std::vector<std::pair<double, juce::MidiMessage>> script;
        for (int k = 0; k < (chordOnSlices ? 1 : notes); ++k)
        {
            script.push_back ({ 0.1, juce::MidiMessage::noteOn (1, notes == 1 || chordOnSlices ? lone : low + k, 0.8f) });
            script.push_back ({ 1.8, juce::MidiMessage::noteOff (1, notes == 1 || chordOnSlices ? lone : low + k) });
        }
        for (int k = 0; k <= 10; ++k)
        {
            script.push_back ({ 0.8 + 0.05 * k, juce::MidiMessage::pitchWheel (1, 8192 + (k == 10 ? 0 : 600 * k)) });
            script.push_back ({ 0.8 + 0.05 * k, juce::MidiMessage::controllerEvent (1, 1, k == 10 ? 0 : 12 * k) });
        }
        for (int k = 0; k < 8; ++k)
        {
            script.push_back ({ 2.2 + 0.125 * k, juce::MidiMessage::noteOn (1, chordOnSlices ? low : sliced ? low + k % 4 : 36 + 5 * k, 1.0f) });
            script.push_back ({ 2.27 + 0.125 * k, juce::MidiMessage::noteOff (1, chordOnSlices ? low : sliced ? low + k % 4 : 36 + 5 * k) });
        }
        std::stable_sort (script.begin(), script.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

        Audio all (2, (int) longest), buf (4, block);
        all.clear();
        size_t next = 0;
        juce::int64 done = 0, bad = 0, quiet = 0;
        const int silencedBefore = proc.nonFiniteBlocks.load();
        const auto play0 = juce::Time::getMillisecondCounterHiRes();
        double busy = 0.0, worst = 0.0;
        while (done + block <= longest && ! (done > body && quiet > (juce::int64) (0.5 * rate)))
        {
            juce::MidiBuffer midi;
            while (next < script.size() && script[next].first * rate < (double) (done + block))
            {
                midi.addEvent (script[next].second, juce::jlimit (0, block - 1, (int) (script[next].first * rate - (double) done)));
                ++next;
            }
            if (c.is ("mandos", "de serie") && done > (juce::int64) (0.4 * rate) && done < (juce::int64) (1.6 * rate) && (done / block) % 8 == 0)
                set (P::FltFreq, (float) (200.0 * std::pow (50.0, (done / rate - 0.4) / 1.2)));
            Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), block);
            view.clear();
            const auto b0 = juce::Time::getHighResolutionTicks();
            proc.processBlock (view, midi);
            const double took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - b0);
            busy += took;
            worst = std::max (worst, took);
            float loud = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                {
                    const float v = view.getSample (ch, i);
                    if (! std::isfinite (v)) { ++bad; continue; }
                    all.setSample (ch, (int) done + i, v);
                    loud = std::max (loud, std::abs (v));
                }
            quiet = loud < 1.0e-4f ? quiet + block : 0;
            if (detail)
            {
                static float most = 0.0f;
                most = std::max (most, loud);
                if (done / (juce::int64) (0.1 * rate) != (done + block) / (juce::int64) (0.1 * rate))
                {
                    std::printf ("  %5.2f s  nivel %7.2f dB  ultimo trozo %d (nota %d) de %d\n", (double) done / rate, db (most), proc.engine.lastSliceIndex.load(), proc.engine.lastSliceNote.load(), proc.engine.sliceCount());
                    most = 0.0f;
                }
            }
            done += block;
            clock.samples = done;
            clock.ppq = done / rate * 2.0;
            if ((done / block) % 64 == 0) proc.serviceMessageThread();
            if (juce::Time::getMillisecondCounterHiRes() - play0 > 240000.0) break;
        }
        const bool cut = juce::Time::getMillisecondCounterHiRes() - play0 > 240000.0;
        const int silenced = proc.nonFiniteBlocks.load() - silencedBefore;
        Audio heard (all.getArrayOfWritePointers(), 2, (int) done);
        const double played = (double) done / rate;

        double ll = 0.0, rr = 0.0, lr = 0.0, sumL = 0.0, sumR = 0.0;
        const int bodyN = (int) std::min (body, done);
        for (int i = 0; i < bodyN; ++i)
        {
            const double l = heard.getSample (0, i), r = heard.getSample (1, i);
            ll += l * l; rr += r * r; lr += l * r; sumL += l; sumR += r;
        }
        const double rms = std::sqrt ((ll + rr) / std::max (1, 2 * bodyN));
        const double mono = std::sqrt (std::max (0.0, (ll + rr + 2.0 * lr) / 4.0) / std::max (1, bodyN));
        const double dc = std::max (std::abs (sumL), std::abs (sumR)) / std::max (1, bodyN);
        const double correlation = ll > 1.0e-9 && rr > 1.0e-9 ? lr / std::sqrt (ll * rr) : 0.0;
        const double samplePeak = std::max (heard.getMagnitude (0, 0, (int) done), heard.getMagnitude (1, 0, (int) done));
        const double truePeak = realPeak (heard);
        const int endN = (int) std::min ((juce::int64) (0.5 * rate), done);
        const double end = std::max (heard.getMagnitude (0, (int) done - endN, endN), heard.getMagnitude (1, (int) done - endN, endN));

        // the project saved and opened in another Reanima: the same values and the same project again
        juce::MemoryBlock saved, again;
        proc.getStateInformation (saved);
        juce::StringArray differ;
        {
            ReanimaProcessor other;
            other.setPlayConfigDetails (other.getTotalNumInputChannels(), 2, rate, block);
            other.prepareToPlay (rate, block);
            other.setStateInformation (saved.getData(), (int) saved.getSize());
            const auto t0 = juce::Time::getMillisecondCounter();
            other.serviceMessageThread();
            while (other.isLoading() && juce::Time::getMillisecondCounter() - t0 < (knownHang ? 20000u : 240000u)) { juce::Thread::sleep (2); other.serviceMessageThread(); }
            other.serviceMessageThread();
            for (int p = 0; p < P::Count; ++p)
            {
                const auto& d = P::defs()[(size_t) p];
                if (std::abs (other.paramValue (p) - proc.paramValue (p)) > 1.0e-3f * std::max (1.0f, d.max - d.min))
                    differ.add (juce::String (d.id) + " " + juce::String (proc.paramValue (p), 3) + ">" + juce::String (other.paramValue (p), 3));
            }
        }

        juce::StringArray why, look;
        if (! loaded) why.add ("la carga no acaba");
        if (bad > 0) why.add (juce::String (bad) + " valores que no son numeros");
        if (silenced > 0) why.add (juce::String (silenced) + " bloques silenciados");
        if (cut) look.add ("no da tiempo a tocarlo entero en 240 s");
        const double ceiling = proc.paramValue (P::MstCeiling);
        if (c.is ("limitador", "LIMITER") && db (truePeak) > ceiling + 0.3) why.add ("pasa del techo: " + juce::String (db (truePeak), 2) + " dBTP, techo " + juce::String (ceiling, 1));
        if (c.is ("limitador", "DIRECT") && db (samplePeak) > ceiling + 0.3) why.add ("pasa del techo: pico " + juce::String (db (samplePeak), 2) + " dB, techo " + juce::String (ceiling, 1));
        if (db (samplePeak) > 24.0) look.add ("sale a " + juce::String (db (samplePeak), 1) + " dB");
        if (end > 1.0e-3 && ! cut) (c.is ("mandos", "de serie") ? why : look).add ("sigue sonando 12 s despues de soltar: " + juce::String (db (end), 1) + " dB");
        if (rms < 1.0e-5 && ! c.is ("material", "silencio")) (c.is ("mandos", "de serie") && ! c.is ("material", "contrafase") ? why : look).add ("no suena");
        if (rms > 1.0e-4 && c.is ("material", "silencio")) look.add ("suena con un sample en silencio: " + juce::String (db (rms), 1) + " dB");
        if (dc > 0.01) look.add ("continua " + juce::String (db (dc), 1) + " dB");
        if (! differ.isEmpty()) why.add ("al abrir el proyecto cambian " + juce::String (differ.size()) + ": " + differ.joinIntoString (", ", 0, 4));

        std::printf ("CASO|%s|%s|carga %.1f s|pico %.2f|pico real %.2f|rms %.2f|mono %.2f|correlacion %.2f|continua %.1f|cpu media %.1f %%|peor bloque %.0f %%|latencia %d|%s|%s|%s\n",
                     id.toRawUTF8(), why.isEmpty() ? "PASS" : "FAIL", loadSeconds, db (samplePeak), db (truePeak), db (rms), db (mono) - db (rms), correlation, db (dc),
                     100.0 * busy / std::max (0.001, played), 100.0 * worst * rate / block, proc.getLatencySamples(), why.joinIntoString ("; ").toRawUTF8(), look.joinIntoString ("; ").toRawUTF8(), effects.trim().toRawUTF8());
        std::fflush (stdout);
        wav.deleteFile();
    }
    check (true, "combina: acaba", {});
}
