// The second table of combinations of the extreme audit (24-12-2026): what the first one (Combina.cpp) has no column for. Each row crosses
// the edits of the sample, the matrix, the envelope, TIMBRE, the kind of MIDI, the transport, automation, the project saved and opened,
// undo, the dice, presets and the browser's preview, all in one piece of six seconds with the plugin sounding.
//
//   ReanimaEstres combina2 <table.csv> <first row> <rows>
//
// Only synthetic sounds. A failure: a value that is no number, a block silenced, a peak over LIMITER's ceiling, a load without end, a sound
// that stays once everything is let go, or a project that does not come back with the same controls.

#include "Params.h"
#include "PluginProcessor.h"
#include "Dice.h"
#include "FactoryPresets.h"
#include <cmath>
#include <cstdio>

void check (bool ok, const juce::String& what, const juce::String& detail);

namespace
{
using Audio = juce::AudioBuffer<float>;
using Midi = juce::MidiMessage;
double dB (double x) { return 20.0 * std::log10 (x + 1.0e-10); }

struct Host : juce::AudioPlayHead
{
    double ppq = 0.0, bpm = 124.0; juce::int64 samples = 0; bool playing = true, looping = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0); p.setTimeSignature (TimeSignature { 4, 4 });
        p.setTimeInSamples (samples); p.setIsPlaying (playing); p.setIsLooping (looping); if (looping) p.setLoopPoints (LoopPoints { 0.0, 4.0 });
        return p;
    }
};
}

void combinationsOfRest (const juce::File& table, int first, int rows, const juce::File& folder)
{
    juce::StringArray lines, names; table.readLines (lines); names.addTokens (lines[0], ",", "");
    for (int at = first; at < first + rows && at < lines.size(); ++at)
    {
        if (lines[at].trim().isEmpty()) continue;
        juce::StringArray values; values.addTokens (lines[at], ",", "");
        const auto of = [&] (const char* n) { return values[names.indexOf (n)]; };
        const auto is = [&] (const char* n, const char* v) { return of (n) == v; };
        const auto id = of ("caso");
        std::printf ("EMPIEZA|%s\n", id.toRawUTF8()); std::fflush (stdout);
        juce::Random rng (id.hashCode64());
        const double rate = of ("frecuencia").getDoubleValue(); const int block = of ("buffer").getIntValue();
        const auto sound = [&] (const juce::String& name, double hz)
        {
            Audio a (2, (int) (1.6 * rate));
            for (int i = 0; i < a.getNumSamples(); ++i)
            {
                const double t = i / rate, beat = std::fmod (t, 0.4); double v = 0.0;
                for (int h = 1; h <= 8; ++h) v += 0.35 / h * std::sin (juce::MathConstants<double>::twoPi * hz * h * t) * std::exp (-beat * (1.5 + 0.5 * h));
                a.setSample (0, i, (float) (v + 0.1 * std::exp (-beat * 60.0) * (rng.nextDouble() * 2.0 - 1.0))); a.setSample (1, i, (float) (v * 0.8));
            }
            const auto file = folder.getChildFile (name + "_" + id + ".wav"); auto out = file.createOutputStream(); juce::WavAudioFormat format;
            if (std::unique_ptr<juce::AudioFormatWriter> w (format.createWriterFor (out.get(), rate, 2, 24, {}, 0)); w != nullptr) { out.release(); w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples()); }
            return file;
        };
        const auto wav = sound ("uno", 196.0), wav2 = sound ("dos", 293.7);

        Host host; auto proc = std::make_unique<ReanimaProcessor>(); auto& p = *proc;
        p.setPlayHead (&host); p.setPlayConfigDetails (p.getTotalNumInputChannels(), 2, rate, block); p.prepareToPlay (rate, block);
        const auto par = [&] (int k) { return p.apvts.getParameter (P::defs()[(size_t) k].id); };
        const auto set = [&] (int k, float v) { par (k)->setValueNotifyingHost (par (k)->convertTo0to1 (v)); };
        const auto wait = [&] (juce::uint32 ms) { const auto t0 = juce::Time::getMillisecondCounter(); for (p.serviceMessageThread(); p.isLoading() && juce::Time::getMillisecondCounter() - t0 < ms; p.serviceMessageThread()) juce::Thread::sleep (2); return ! p.isLoading(); };
        p.loadSampleNow (wav); bool loaded = wait (240000);
        const int engine = juce::String ("ABCDEF").indexOf (of ("motor")); set (P::Engine, (float) engine);
        const bool loop = is ("modo", "LOOP"), slice = is ("modo", "Slice");
        set (P::PlayMode, loop || slice ? 1.0f : 0.0f); set (P::LoopKind, slice ? 1.0f : 0.0f); set (P::SliceStart, 48.0f);
        if (is ("edicion", "recortado")) { set (P::StartPos, 0.2f); set (P::EndPos, 0.7f); }
        if (is ("edicion", "fundidos")) { set (P::FadeIn, 0.5f * P::defs()[(size_t) P::FadeIn].max); set (P::FadeOut, 0.5f * P::defs()[(size_t) P::FadeOut].max); }
        if (is ("edicion", "al reves")) set (P::Reverse, 1.0f);
        for (int row = 0; row < (is ("matriz", "vacia") ? 0 : is ("matriz", "4 filas") ? 4 : 16); ++row)
        {
            const int b = P::slotBase (row); set (b, (float) (1 + rng.nextInt (P::NumSources - 1))); set (b + 1, (float) (1 + rng.nextInt (P::NumDests - 1))); set (b + 2, rng.nextFloat() * 2.0f - 1.0f);
        }
        if (! is ("envolvente", "detectada"))
        {
            set (P::EnvLock, 1.0f); set (P::EnvMode, is ("envolvente", "Sintetizador") ? 1.0f : 0.0f);
            for (const int k : { P::AmpA, P::AmpD, P::AmpS, P::AmpR }) par (k)->setValueNotifyingHost (is ("envolvente", "al minimo") ? 0.0f : is ("envolvente", "larga") ? 0.7f : 0.4f);
        }
        if (! is ("timbre", "de serie"))
            for (int k = 0; k < P::FxSlotBase; ++k)
            {
                const juce::String n (P::defs()[(size_t) k].id);
                if (n.startsWith ("mech") || n.startsWith ("bow") || n.startsWith ("breath") || n.startsWith ("rel") || n == "transientGain") par (k)->setValueNotifyingHost (is ("timbre", "al maximo") ? 1.0f : rng.nextFloat());
            }
        const bool ready = wait (240000); loaded = loaded && ready;

        // the piece: six seconds with what the row says going on, and then everything let go
        const double body = 6.0; const juce::int64 end = (juce::int64) (body * rate), longest = end + (juce::int64) ((std::getenv ("REANIMA_SEGUNDOS") != nullptr ? std::atof (std::getenv ("REANIMA_SEGUNDOS")) : 14.0) * rate);
        Audio all (2, (int) longest), buf (4, block); all.clear(); juce::int64 done = 0, bad = 0, quiet = 0; bool half = false, third = false, later = false; int stuck = 0; const int before = p.nonFiniteBlocks.load();
        double nextNote = 0.05, nextOff = 0.0; int voice = 0; std::vector<std::pair<int, int>> down; juce::StringArray said; const auto t0 = juce::Time::getMillisecondCounterHiRes();
        std::vector<int> moved; if (is ("automatizacion", "8 mandos")) for (int i = 0; i < 8; ++i) moved.push_back (rng.nextInt (P::Count)); else if (is ("automatizacion", "todos")) for (int i = 0; i < P::Count; ++i) moved.push_back (i);
        const auto kept = [] (int k) { return k == P::LoopPlay || k == P::MstCeiling || k == P::MstLimiter || k == P::ArpLatch || k == P::MstOutput || k == P::NewEngines; };       // (what would take the measure away, not what is measured)
        const auto fixed = juce::StringArray::fromTokens (std::getenv ("REANIMA_FIJOS") != nullptr ? std::getenv ("REANIMA_FIJOS") : "", ",", "");
        while (done + block <= longest && ! (done > end && quiet > (juce::int64) (0.5 * rate)))
        {
            const double t = done / rate; juce::MidiBuffer m; const bool on = done < end;
            if (on && t >= nextNote)
            {
                const int ch = is ("midi", "MPE") ? 2 + voice % 8 : 1, n = 48 + (voice * 5) % 24; ++voice; nextNote += 0.17; down.push_back ({ ch, n });
                if (is ("midi", "MPE")) { m.addEvent (Midi::pitchWheel (ch, 4000 + rng.nextInt (8000)), 0); m.addEvent (Midi::controllerEvent (ch, 74, rng.nextInt (128)), 0); m.addEvent (Midi::channelPressureChange (ch, rng.nextInt (128)), 0); }
                m.addEvent (Midi::noteOn (ch, n, (juce::uint8) (40 + rng.nextInt (88))), 0);
                if (down.size() > 4) { m.addEvent (Midi::noteOff (down.front().first, down.front().second), block / 2); down.erase (down.begin()); }
            }
            if (on && is ("midi", "CC en cada muestra")) for (int i = 0; i < block; ++i) m.addEvent (Midi::controllerEvent (1, std::array<int, 4> { 1, 11, 7, 74 }[(size_t) (i % 4)], rng.nextInt (128)), i);
            if (on && is ("midi", "pedal") && (done / block) % 200 == 0) { m.addEvent (Midi::controllerEvent (1, 64, (done / block) % 400 == 0 ? 127 : 0), 0); m.addEvent (Midi::controllerEvent (1, 66, (done / block) % 600 == 0 ? 127 : 0), 0); }
            if (on && is ("midi", "bend")) m.addEvent (Midi::pitchWheel (1, (int) (8192 + 8000 * std::sin (t * 9.0))), 0);
            // REANIMA_FIJOS: ids left as they are while all the others move exactly as before (to find which one matters)
            if (on) for (const int k : moved) if (! kept (k)) { const float v = rng.nextFloat(); if (! fixed.contains (P::defs()[(size_t) k].id)) par (k)->setValueNotifyingHost (v); }
            if (on && ! third && t > body / 3)
            {
                third = true;
                if (is ("dado", "FX")) p.rollFx(); else if (is ("dado", "ARP")) p.rollArp(); else if (is ("dado", "general")) p.rollInBackground (Dice::Global);
                if (is ("navegador", "preescucha")) p.previewFile (wav2); else if (is ("navegador", "carga otro")) p.loadSample (wav2);
            }
            if (on && ! half && t > body / 2)
            {
                half = true;
                if (is ("estado", "guardar y abrir")) { juce::MemoryBlock s; p.getStateInformation (s); p.setStateInformation (s.getData(), (int) s.getSize()); }
                else if (is ("estado", "deshacer y rehacer")) { for (int i = 0; i < 4; ++i) p.undo(); for (int i = 0; i < 3; ++i) p.redo(); }
            }
            if (on && ! later && t > body * 0.7)
            {
                later = true;
                if (is ("preset", "de fabrica")) p.applyFactoryPreset (rng.nextInt ((int) Factory::presets().size()));
                if (is ("navegador", "preescucha")) p.stopPreview();
            }
            if (! on && done - end < block)
            {
                // everything let go, and what keeps a sound on purpose switched off
                for (int ch = 1; ch <= 16; ++ch) { for (const int cc : { 64, 66 }) m.addEvent (Midi::controllerEvent (ch, cc, 0), 0); m.addEvent (Midi::pitchWheel (ch, 8192), 0); m.addEvent (Midi::allNotesOff (ch), 0); }
                for (const auto& [ch, n] : down) m.addEvent (Midi::noteOff (ch, n), 0);
                p.stopPreview(); set (P::LoopPlay, 0.0f); set (P::ArpLatch, 0.0f); host.playing = false;
                if (std::getenv ("REANIMA_COLA") != nullptr) for (int k = 0; k < P::Count; ++k) if (std::abs (p.paramValue (k) - P::defs()[(size_t) k].def) > 1.0e-4f) std::printf ("AL SOLTAR|%s|%.4f\n", P::defs()[(size_t) k].id, p.paramValue (k));
            }
            Audio view (buf.getArrayOfWritePointers(), std::max (2, p.getTotalNumInputChannels()), block); view.clear(); p.processBlock (view, m);
            float loud = 0.0f; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < block; ++i) { const float v = view.getSample (ch, i); if (! std::isfinite (v)) { ++bad; continue; } all.setSample (ch, (int) done + i, v); loud = std::max (loud, std::abs (v)); }
            quiet = loud < 1.0e-4f ? quiet + block : 0; done += block; host.samples = done;
            if (std::getenv ("REANIMA_COLA") != nullptr && ! on && (done / block) % (int) (rate / block) == 0)
            { int n = 0; for (const auto& h : p.engine.playheads) n += h.load() >= 0.0f ? 1 : 0; std::printf ("TRAS|%.0f s|%.1f dB|%d voces|cargando %d|dado %d|ampS %.2f ampR %.0f ampA %.1f modo %.0f motor %.0f arp %.0f loopPlay %.0f|tono %.0f bpm %.0f slice %.0f shot %.0f warp %.0f congelar %.0f estirar %.0f|cabeza %.4f\n", (done - end) / rate, dB (loud), n, (int) p.isLoading(), (int) p.isRolling(), p.paramValue (P::AmpS), p.paramValue (P::AmpR), p.paramValue (P::AmpA), p.paramValue (P::PlayMode), p.paramValue (P::Engine), p.paramValue (P::ArpOn), p.paramValue (P::LoopPlay), p.paramValue (P::Transpose), p.paramValue (P::LoopBpm), p.paramValue (P::LoopKind), p.paramValue (P::SliceShot), p.paramValue (P::LoopWarp), p.paramValue (P::DroneFreeze), p.paramValue (P::DroneStretch), [&p] { float x = -1.0f; for (const auto& h : p.engine.playheads) x = std::max (x, h.load()); return x; }()); }
            if (! is ("transporte", "parado") && host.playing) host.ppq += block / rate * host.bpm / 60.0;
            if (is ("transporte", "bucle") && host.ppq >= 4.0) host.ppq -= 4.0;
            if (is ("transporte", "saltos") && on && rng.nextInt (std::max (1, (int) (0.4 * rate / block))) == 0) { host.ppq = rng.nextFloat() * 64.0; host.bpm = 60.0 + rng.nextInt (120); host.playing = rng.nextInt (4) != 0; }
            if (is ("transporte", "parado")) host.playing = false;
            if (is ("transporte", "bucle")) host.looping = true;
            if ((done / block) % 16 == 0) p.serviceMessageThread();
            if (juce::Time::getMillisecondCounterHiRes() - t0 > 240000.0) { ++stuck; break; }
        }
        bool settled = wait (240000); const auto r0 = juce::Time::getMillisecondCounter(); while (p.isRolling() && juce::Time::getMillisecondCounter() - r0 < 120000u) { p.serviceMessageThread(); juce::Thread::sleep (2); }
        settled = wait (240000) && settled;      // (a dice that ends by turning the sample round asks for one more analysis)
        const double peak = dB (std::max (all.getMagnitude (0, 0, (int) done), all.getMagnitude (1, 0, (int) done))); const int endN = (int) std::min ((juce::int64) (0.5 * rate), done);
        const double last = dB (std::max (all.getMagnitude (0, (int) done - endN, endN), all.getMagnitude (1, (int) done - endN, endN))); double e = 0.0; for (int i = 0; i < (int) std::min (end, done); ++i) e += all.getSample (0, i) * (double) all.getSample (0, i);
        const double rms = dB (std::sqrt (e / (double) std::max ((juce::int64) 1, std::min (end, done))));

        const bool trace = std::getenv ("REANIMA_COLA") != nullptr;
        if (trace)                      // second by second, from the moment everything is let go
        {
            for (int at = 0; end + (juce::int64) ((at + 1) * rate) <= done; ++at) { const int from = (int) (end + (juce::int64) (at * rate)); std::printf ("COLA|%d s|%.1f dB\n", at, dB (std::max (all.getMagnitude (0, from, (int) rate), all.getMagnitude (1, from, (int) rate)))); }
            for (int k = 0; k < P::Count; ++k) if (std::abs (p.paramValue (k) - P::defs()[(size_t) k].def) > 1.0e-4f) std::printf ("MANDO|%s|%.4f\n", P::defs()[(size_t) k].id, p.paramValue (k));
        }
        juce::String tail;              // what still sounds: does it die away, or stay?
        if (last > -60.0 && stuck == 0)
            for (int turn = 1; turn < 4; ++turn)
            {
                const int blocks = (int) (20.0 * rate / block); float loud = 0.0f; double beats = 0.0;
                for (int b = 0; b < blocks; ++b) { Audio view (buf.getArrayOfWritePointers(), std::max (2, p.getTotalNumInputChannels()), block); view.clear(); juce::MidiBuffer none; if (trace && std::atoi (std::getenv ("REANIMA_COLA")) == 2 && b % 32 == 0) p.serviceMessageThread(); p.processBlock (view, none); if (trace && b % (int) (rate / block) == 0) { int n = 0; for (const auto& h : p.engine.playheads) n += h.load() >= 0.0f ? 1 : 0; std::printf ("COLA|%d s|%.1f dB|%d voces\n", 14 + 20 * (turn - 1) + (int) (b * block / rate), dB (view.getMagnitude (0, block)), n); } if (b > blocks - (int) (rate / block)) loud = std::max (loud, view.getMagnitude (0, block)); if (b % 16 == 0) p.serviceMessageThread(); }
                int voices = 0; for (const auto& h : p.engine.playheads) voices += h.load() >= 0.0f ? 1 : 0;
                juce::ignoreUnused (beats); tail << ", " << 14 + 20 * turn << " s: " << juce::String (dB (loud), 1) << " dB, " << voices << " voces";
            }

        juce::MemoryBlock saved; const bool busy = p.isLoading() || p.isRolling(); p.getStateInformation (saved); juce::StringArray differ;
        {
            auto o = std::make_unique<ReanimaProcessor>(); o->setPlayConfigDetails (o->getTotalNumInputChannels(), 2, rate, block); o->prepareToPlay (rate, block); o->setStateInformation (saved.getData(), (int) saved.getSize());
            const auto w0 = juce::Time::getMillisecondCounter(); for (o->serviceMessageThread(); o->isLoading() && juce::Time::getMillisecondCounter() - w0 < 240000u; o->serviceMessageThread()) juce::Thread::sleep (2);
            for (int k = 0; k < P::Count; ++k) { const auto& d = P::defs()[(size_t) k]; if (std::abs (o->paramValue (k) - p.paramValue (k)) > 1.0e-3f * std::max (1.0f, d.max - d.min)) differ.add (juce::String (d.id) + " " + juce::String (p.paramValue (k), 3) + ">" + juce::String (o->paramValue (k), 3)); }
        }
        juce::StringArray why, look; const bool drawn = ! is ("dado", "nada") || ! is ("preset", "nada") || is ("automatizacion", "todos") || is ("automatizacion", "8 mandos") || ! is ("matriz", "vacia");
        if (! loaded || ! settled) why.add ("la carga no acaba"); if (bad > 0) why.add (juce::String (bad) + " valores que no son numeros"); if (p.nonFiniteBlocks.load() != before) why.add (juce::String (p.nonFiniteBlocks.load() - before) + " bloques silenciados");
        if (stuck > 0) look.add ("no da tiempo a tocarlo entero en 240 s"); if (peak > p.paramValue (P::MstCeiling) + 0.3 && p.paramValue (P::MstLimiter) > 0.5f && ! is ("preset", "de fabrica") && ! is ("dado", "general")) why.add ("pasa del techo: " + juce::String (peak, 2));
        if (last > -60.0 && stuck == 0) (drawn ? look : why).add ("sigue sonando 14 s despues: " + juce::String (last, 1) + " dB" + tail); if (rms < -90.0) (drawn ? look : why).add ("no suena"); if (! differ.isEmpty() && busy) look.add ("guardado mientras analizaba"); if (! differ.isEmpty()) why.add ("al abrir el proyecto cambian " + juce::String (differ.size()) + ": " + differ.joinIntoString (", ", 0, 4));
        std::printf ("CASO|%s|%s|pico %.2f|rms %.2f|final %.1f|%s|%s\n", id.toRawUTF8(), why.isEmpty() ? "PASS" : "FAIL", peak, rms, last, why.joinIntoString ("; ").toRawUTF8(), look.joinIntoString ("; ").toRawUTF8()); std::fflush (stdout);
        p.setPlayHead (nullptr); proc.reset(); wav.deleteFile(); wav2.deleteFile();
    }
    check (true, "combina2: acaba", {});
}
