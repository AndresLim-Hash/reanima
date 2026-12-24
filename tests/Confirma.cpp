// What the readers of the code found in the extreme audit (24-12-2026), provoked for real: one case each, named as the finding.
// A case says FAIL when the defect shows. Part of ReanimaEstres: ReanimaEstres confirma <case|todos> <folder for its sounds>.
// Every case has a control: the same without what provokes it, which must behave.

#include "Params.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "EditPage.h"
#include "NuevaUi.h"
#include "SampleBrowser.h"
#include "FactoryPresets.h"
#include "FxRack.h"
#include <cmath>
#include <cstdio>
#include <functional>

extern void check (bool ok, const juce::String& what, const juce::String& detail);

namespace
{
using Audio = juce::AudioBuffer<float>;
using Midi = juce::MidiMessage;

struct Event { double at; Midi m; };       // seconds from the start of the run

juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

// A host stopped at 140 beats per minute: without a tempo a LOOP is not stretched.
struct Tempo : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (140.0);
        p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        p.setPpqPosition (0.0);
        p.setTimeInSamples (0);
        p.setIsPlaying (false);
        return p;
    }
};

struct Rig
{
    Tempo tempo;
    ReanimaProcessor proc;
    double rate;
    int block;
    std::function<void (Audio&, juce::int64)> side;      // fills the sidechain input
    juce::int64 now = 0;

    explicit Rig (double r = 48000.0, int b = 128) : rate (r), block (b)
    {
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, rate, block);
        proc.prepareToPlay (rate, block);
    }
    void set (int id, float v)
    {
        auto* q = proc.apvts.getParameter (P::defs()[(size_t) id].id);
        q->setValueNotifyingHost (q->convertTo0to1 (v));
    }
    float get (int id) const { return proc.paramValue (id); }
    bool wait (int ms = 60000)
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        proc.serviceMessageThread();
        while (proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < (juce::uint32) ms)
        {
            juce::Thread::sleep (2);
            proc.serviceMessageThread();
        }
        proc.serviceMessageThread();
        return ! proc.isLoading();
    }
    // A note that stays at its level while the key is down, and ends 50 ms after it.
    void sustained()
    {
        set (P::EnvLock, 1.0f);
        set (P::SustainType, (float) P::SustainHold);
        set (P::AmpA, 1.0f); set (P::AmpS, 1.0f); set (P::AmpR, 50.0f);
    }
    Audio run (double seconds, std::vector<Event> events, juce::AudioBuffer<float>* = nullptr)
    {
        const auto total = (juce::int64) (seconds * rate);
        Audio out (2, (int) total);
        out.clear();
        Audio buf (4, block);
        for (juce::int64 done = 0; done < total;)
        {
            const int n = (int) std::min<juce::int64> (block, total - done);
            Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), n);
            view.clear();
            if (side)
                side (view, now);
            juce::MidiBuffer m;
            for (const auto& e : events)
            {
                const auto at = (juce::int64) std::llround (e.at * rate);
                if (at >= done && at < done + n)
                    m.addEvent (e.m, (int) (at - done));
            }
            proc.processBlock (view, m);
            for (int ch = 0; ch < 2; ++ch)
                out.copyFrom (ch, (int) done, view, ch, 0, n);
            if ((done / block) % 32 == 0)
                proc.serviceMessageThread();
            done += n;
            now += n;
        }
        return out;
    }
    int voices() const
    {
        int v = 0;
        for (const auto& p : proc.engine.playheads)
            v += p.load() >= 0.0f ? 1 : 0;
        return v;
    }
};

double db (const Audio& a, double fromSeconds, double toSeconds, double rate)
{
    const int from = juce::jlimit (0, a.getNumSamples(), (int) (fromSeconds * rate)), to = juce::jlimit (from, a.getNumSamples(), (int) (toSeconds * rate));
    double e = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = from; i < to; ++i)
            e += (double) a.getSample (ch, i) * a.getSample (ch, i);
    return 10.0 * std::log10 (e / std::max (1, 2 * (to - from)) + 1.0e-12);
}

Midi on (int ch, int n, int v = 100) { return Midi::noteOn (ch, n, (juce::uint8) v); }
Midi off (int ch, int n) { return Midi::noteOff (ch, n); }
Midi cc (int c, int v, int ch = 1) { return Midi::controllerEvent (ch, c, v); }

// The power between two frequencies (Hann windows of 8192, averaged), in dB.
double band (const Audio& a, double lo, double hi, double rate, double fromSeconds = 0.0, double toSeconds = 1.0e9)
{
    constexpr int order = 13, size = 1 << order;
    static juce::dsp::FFT fft (order);
    std::vector<float> x ((size_t) size * 2);
    double sum = 0.0;
    int windows = 0;
    const int from = (int) (fromSeconds * rate), to = (int) std::min<double> (a.getNumSamples(), toSeconds * rate);
    for (int at = from; at + size <= to; at += size / 2)
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < size; ++i)
                x[(size_t) i] = a.getSample (ch, at + i) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));
            fft.performFrequencyOnlyForwardTransform (x.data(), true);
            for (int k = (int) std::ceil (lo * size / rate); k <= (int) (hi * size / rate); ++k)
                sum += (double) x[(size_t) k] * x[(size_t) k];
            ++windows;
        }
    return 10.0 * std::log10 (sum / std::max (1, windows) / ((double) size * size) + 1.0e-20);
}

void fx (Rig& r, int slot, int type, const std::vector<std::pair<int, float>>& values, float mix)
{
    r.proc.setFxSlotType (slot, type);
    const auto& spec = Fx::spec (type);
    for (const auto& [k, v] : values)
        r.set (P::fxParam (slot, k), Fx::toNorm (spec.params[(size_t) k], v));
    r.set (P::fxMix (slot), mix);
    r.proc.serviceMessageThread();
}

// The window: messages for a while, a component found inside another, the mouse over it.
void messages (int ms)
{
    const auto t0 = juce::Time::getMillisecondCounter();
    while (juce::Time::getMillisecondCounter() - t0 < (juce::uint32) ms)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
}

juce::Component* find (juce::Component& in, const std::function<bool (juce::Component&)>& is)
{
    if (is (in))
        return &in;
    for (auto* c : in.getChildren())
        if (auto* f = find (*c, is))
            return f;
    return nullptr;
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> down)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &c, &c, now, down, now, 1, at != down };
}

juce::File folder;
juce::File sound (const char* name) { return folder.getChildFile (juce::String (name) + ".wav"); }

// Plays events that end with no key and no pedal down, and says what sounds 1.5 s later.
void hangs (const juce::String& id, const juce::String& what, const std::function<void (Rig&)>& setup, const std::vector<Event>& bad, const std::vector<Event>& control)
{
    double left[2];
    for (int k = 0; k < 2; ++k)
    {
        Rig r;
        r.proc.loadSampleNow (sound ("sine"));
        r.wait();
        r.sustained();
        setup (r);
        r.run (0.1, {});
        const auto a = r.run (4.0, k == 0 ? bad : control);
        left[k] = db (a, 3.5, 4.0, r.rate);
    }
    check (left[0] < -70.0, id + ": " + what, "queda sonando a " + juce::String (left[0], 1) + " dB; el control " + juce::String (left[1], 1) + " dB");
    if (left[1] >= -70.0)
        check (false, id + ": el control tambien se queda (la prueba no vale)", "");
}

using Case = std::pair<const char*, std::function<void()>>;
const std::vector<Case>& cases()
{
    static const std::vector<Case> list {
    { "AUD-01", []
      {
          hangs ("AUD-01", "la misma nota en dos canales MPE termina", [] (Rig&) {},
                 { { 0.02, on (2, 50) }, { 0.04, on (3, 55) }, { 0.06, off (2, 50) }, { 0.07, off (3, 55) },       // (MPE is on from here)
                   { 0.1, on (2, 60) }, { 0.2, on (3, 60) }, { 0.8, off (2, 60) }, { 1.0, off (3, 60) } },
                 { { 0.02, on (2, 50) }, { 0.04, on (3, 55) }, { 0.06, off (2, 50) }, { 0.07, off (3, 55) },
                   { 0.1, on (2, 60) }, { 0.2, on (3, 62) }, { 0.8, off (2, 60) }, { 1.0, off (3, 62) } });
      } },
    { "MOT2-04", []
      {
          for (const int mode : { (int) P::Mono, (int) P::Legato })
              hangs ("MOT2-04", juce::String ("MPE en ") + (mode == P::Mono ? "Mono" : "Legato") + ": volver a una tecla y soltarla", [mode] (Rig& r) { r.set (P::PolyMode, (float) mode); },
                     { { 0.1, on (2, 60) }, { 0.4, on (3, 64) }, { 0.7, off (3, 64) }, { 1.0, off (2, 60) } },
                     { { 0.1, on (1, 60) }, { 0.4, on (1, 64) }, { 0.7, off (1, 64) }, { 1.0, off (1, 60) } });
      } },
    { "MOT2-05", []
      {
          hangs ("MOT2-05", "sustain y sostenuto combinados: al soltar todo, silencio", [] (Rig&) {},
                 { { 0.1, cc (64, 127) }, { 0.2, on (1, 60) }, { 0.4, off (1, 60) }, { 0.6, cc (66, 127) }, { 0.8, cc (64, 0) }, { 1.0, cc (66, 0) } },
                 { { 0.1, cc (64, 127) }, { 0.2, on (1, 60) }, { 0.4, off (1, 60) }, { 0.8, cc (64, 0) } });
      } },
    { "MOT2-03", []
      {
          double held[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.set (P::PolyMode, (float) (k == 0 ? P::Legato : P::Poly));
              r.run (0.1, {});
              const auto a = r.run (3.0, { { 0.05, cc (64, 127) }, { 0.1, on (1, 60) }, { 0.4, off (1, 60) }, { 0.6, on (1, 62) }, { 1.0, cc (64, 0) } });
              held[k] = db (a, 2.0, 3.0, r.rate);
          }
          check (held[0] > -45.0, "MOT2-03: Legato con pedal: la tecla que sigue pulsada suena al levantar el pedal", juce::String (held[0], 1) + " dB; en Poly " + juce::String (held[1], 1) + " dB");
      } },
    { "SEQ-01", []
      {
          double left[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.set (P::KeySource, 0.0f);
              r.set (P::ChdOn, 1.0f);
              r.set (P::ArpSync, 1.0f);
              r.set (P::ChdPerStep, k == 0 ? 1.0f : 0.0f);
              r.run (0.1, {});
              r.run (1.0, { { 0.1, on (1, 60) }, { 0.4, on (1, 67) }, { 0.45, off (1, 60) } });
              r.set (P::ArpOn, 1.0f);
              r.run (1.0, { { 0.8, off (1, 67) } });
              const auto a = r.run (4.0, {});
              left[k] = db (a, 3.0, 4.0, r.rate);
          }
          check (left[0] < -70.0, "SEQ-01: Acordes por paso: encender ARP con un acorde sonando no deja notas colgadas", "queda a " + juce::String (left[0], 1) + " dB; sin Acordes por paso " + juce::String (left[1], 1) + " dB");
      } },
    { "SEQ-20", []
      {
          // Which notes the arpeggio plays after Do3 -> La3 legato with CHD and Latch: heard in the spectrum of the last second.
          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.sustained();
          r.set (P::ChdOn, 1.0f); r.set (P::ArpOn, 1.0f); r.set (P::ArpLatch, 1.0f); r.set (P::ArpSync, 1.0f);
          r.run (0.1, {});
          r.run (2.0, { { 0.1, on (1, 60) }, { 1.0, on (1, 69) }, { 1.05, off (1, 60) } });
          std::array<std::uint64_t, 2> seen {};
          for (int i = 0; i < 300; ++i)
          {
              r.run (0.01, {});
              const auto k = r.proc.panelKeys();
              seen[0] |= k.playing[0]; seen[1] |= k.playing[1];
          }
          juce::StringArray notes;
          int count = 0;
          for (int n = 0; n < 128; ++n)
              if ((seen[(size_t) (n / 64)] >> (n % 64)) & 1u) { notes.add (juce::String (n)); ++count; }
          check (count <= 3, "SEQ-20: CHD + ARP + Latch: al cambiar de acorde el arpegio toca solo el nuevo", "notas que tocan: " + notes.joinIntoString (" "));
      } },
    { "EST-01", []
      {
          const auto& presets = Factory::presets();
          int which = -1;
          for (int i = 0; i < (int) presets.size(); ++i)
              if (u8 (presets[(size_t) i].name) == u8 ("Al revés")) which = i;
          Rig r;
          r.proc.loadSampleNow (sound ("pluck"));
          r.wait();
          if (which < 0) { check (false, "EST-01: no encuentro el preset", ""); return; }
          r.proc.applyFactoryPreset (which);
          const float asked = r.get (P::AmpR);
          for (int i = 0; i < 20; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
          r.wait();
          check (std::abs (r.get (P::AmpR) - asked) < 1.0f, u8 ("EST-01: el preset «Al revés» conserva su Release"), "pide " + juce::String (asked, 0) + " ms y queda en " + juce::String (r.get (P::AmpR), 0) + " ms");
      } },
    { "EST-02", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("pluck"));
          r.wait();
          const auto settle = [&] { for (int i = 0; i < 80; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); } r.wait(); };
          const auto gesture = [&] (int id, float v) { auto* q = r.proc.apvts.getParameter (P::defs()[(size_t) id].id); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (v)); q->endChangeGesture(); settle(); };
          gesture (P::AmpR, 2000.0f);
          const float before = r.get (P::AmpR);
          gesture (P::Reverse, 1.0f);
          r.proc.undo();
          settle();
          check (std::abs (r.get (P::AmpR) - before) < 2.0f && r.get (P::Reverse) < 0.5f, "EST-02: Deshacer Reverse devuelve la envolvente", "antes " + juce::String (before, 0) + " ms, despues " + juce::String (r.get (P::AmpR), 0) + " ms");
          check (r.proc.canRedo(), "EST-02: despues se puede Rehacer", "");
      } },
    { "EST-03", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("pad"));
          r.wait();
          const int whole = r.proc.getSample()->length;
          r.proc.edit (ReanimaProcessor::Edit::Trim, whole / 4, whole / 2);
          r.proc.undo();                    // before its analysis ends
          for (int i = 0; i < 100; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
          r.wait();
          const int now = r.proc.getSample()->length;
          check (now == whole, "EST-03: Deshacer pulsado mientras se analiza un recorte lo deshace", "quedan " + juce::String (now) + " de " + juce::String (whole) + " muestras");
      } },
    { "EST-04", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("pluck"));
          r.wait();
          r.proc.loadSample (sound ("pad"));
          r.proc.applyFactoryPreset (5);
          const auto chosen = r.proc.getPresetName();
          for (int i = 0; i < 50; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
          r.wait();
          check (r.proc.getPresetName() == chosen, "EST-04: el preset elegido mientras se analiza un sample se queda", "elegido \"" + chosen + "\", queda \"" + r.proc.getPresetName() + "\"");
      } },
    { "EST-05", []
      {
          Rig r;
          r.proc.loadSample (sound ("pluck"));       // 44.1 kHz
          r.wait();
          const double rateA = r.proc.getSample()->sampleRate;
          r.proc.loadSample (sound ("noise"));       // 96 kHz
          r.wait();
          const double rateB = r.proc.getSample()->sampleRate;
          r.proc.undo();
          r.proc.loadSample (sound ("sine"));
          r.wait();
          for (int i = 0; i < 50; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
          r.proc.undo();
          for (int i = 0; i < 50; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
          r.wait();
          const auto s = r.proc.getSample();
          check (std::abs (s->sampleRate - rateA) < 1.0, "EST-05: Deshacer y cargar deprisa: el sample vuelve con su frecuencia", "era " + juce::String (rateA, 0) + " (el otro " + juce::String (rateB, 0) + "), vuelve \"" + s->name + "\" a " + juce::String (s->sampleRate, 0));
      } },
    { "EST-06", []
      {
          // A project whose sample is not inside nor on disk, opened over an instance that has another sample; then saved.
          Rig other;
          other.proc.loadSampleNow (sound ("saw"));
          other.wait();
          juce::MemoryBlock state;
          other.proc.getStateInformation (state);
          auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
          xml->removeAttribute ("sampleAudio");
          const auto lost = folder.getChildFile ("ya_no_esta.wav");
          xml->setAttribute ("samplePath", lost.getFullPathName());
          xml->setAttribute ("sampleName", "ya_no_esta");
          state.reset();
          juce::AudioProcessor::copyXmlToBinary (*xml, state);

          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.proc.setStateInformation (state.getData(), (int) state.getSize());
          r.wait();
          const auto a = r.run (0.5, { { 0.05, on (1, 60) } });
          juce::MemoryBlock saved;
          r.proc.getStateInformation (saved);
          auto after = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
          const auto path = after->getStringAttribute ("samplePath");
          const int inside = after->getStringAttribute ("sampleAudio").length();
          check (! (inside > 0 && path == lost.getFullPathName()), "EST-06: un proyecto sin su sample no se guarda con el de otro dentro",
                 "ruta guardada: " + juce::File (path).getFileName() + ", audio dentro: " + juce::String (inside) + " letras, suena a " + juce::String (db (a, 0.1, 0.5, 48000.0), 1) + " dB; aviso: " + r.proc.takeLoadError());
      } },
    { "MOT2-10", []
      {
          double level[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("pad"));
              r.wait();
              r.sustained();
              r.set (P::Engine, (float) P::EngineDrone);
              if (k == 1) { r.proc.serviceMessageThread(); r.run (0.3, {}); }
              // the first block after the change, with no timer in between (automation, or an offline bounce)
              Audio buf (4, 128);
              double e = 0.0;
              const int blocks = (int) (3.0 * 48000 / 128);
              for (int b = 0; b < blocks; ++b)
              {
                  Audio v (buf.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), 128);
                  v.clear();
                  juce::MidiBuffer m;
                  if (b == 0) m.addEvent (on (1, 60), 0);
                  r.proc.processBlock (v, m);
                  if (b > blocks / 2) for (int i = 0; i < 128; ++i) e += v.getSample (0, i) * v.getSample (0, i);
                  if (b % 40 == 20) r.proc.serviceMessageThread();
              }
              level[k] = 10.0 * std::log10 (e / (blocks / 2 * 128) + 1.0e-12);
          }
          check (level[0] > level[1] - 12.0, "MOT2-10: motor F: una nota en el mismo instante que el cambio de motor suena", juce::String (level[0], 1) + " dB; con el motor ya puesto " + juce::String (level[1], 1) + " dB");
      } },
    { "MOT2-08", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("pad"));
          r.wait();
          r.sustained();
          r.set (P::Engine, (float) P::EngineDrone);
          r.set (P::DroneSize, 0.0f);
          r.proc.serviceMessageThread();
          r.run (0.3, {});
          const auto a = r.run (2.0, { { 0.05, on (1, 60) } });
          r.set (P::DroneSize, 5.0f);
          const auto b = r.run (3.0, {});
          const double steady = db (a, 1.0, 2.0, 48000.0);
          double lowest = 0.0, at = 0.0;
          for (double t = 0.0; t < 2.0; t += 0.02)
              if (const double l = db (b, t, t + 0.04, 48000.0) - steady; l < lowest) { lowest = l; at = t; }
          check (lowest > -9.0, u8 ("MOT2-08: motor F: mover Tamaño con una nota sonando no deja un hueco"), "cae " + juce::String (lowest, 1) + " dB a los " + juce::String (at * 1000.0, 0) + " ms");
      } },
    { "MOT2-01", []
      {
          // LOOP Complex: the second note against the first, the same key, long after the first has ended.
          double diff[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("loop"));
              r.wait();
              r.proc.setPlayHead (&r.tempo);
              r.set (P::PlayMode, (float) P::PlayLoop);
              r.set (P::LoopAlgo, (float) (k == 0 ? P::LoopComplex : P::LoopBeatsAlgo));
              r.set (P::LoopSync, 1.0f);
              r.set (P::LoopBpm, 110.0f);
              r.set (P::AmpA, 1.0f); r.set (P::AmpR, 20.0f);
              r.proc.serviceMessageThread();
              r.run (0.5, {});
              const auto a = r.run (3.0, { { 0.0, on (1, 60) }, { 1.0, off (1, 60) } });
              const auto b = r.run (3.0, { { 0.0, on (1, 60) }, { 1.0, off (1, 60) } });
              Audio d (a);
              for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, b, ch, 0, b.getNumSamples(), -1.0f);
              diff[k] = db (d, 0.0, 0.5, 48000.0) - db (a, 0.0, 0.5, 48000.0);
          }
          check (diff[0] < -30.0, "MOT2-01: LOOP Complex: la segunda nota suena como la primera", "diferencia " + juce::String (diff[0], 1) + " dB (0 = nada que ver); con Beats " + juce::String (diff[1], 1) + " dB");
      } },
    { "MOT2-06", []
      {
          double level[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r (48000.0, k == 0 ? 2048 : 128);
              r.proc.loadSampleNow (sound ("loop"));
              r.wait();
              r.proc.setPlayHead (&r.tempo);
              r.set (P::PlayMode, (float) P::PlayLoop);
              r.set (P::LoopAlgo, (float) P::LoopComplex);
              r.set (P::LoopSync, 1.0f);
              r.set (P::LoopBpm, 110.0f);
              r.set (P::AmpA, 1.0f);
              r.proc.serviceMessageThread();
              r.run (0.6, {});
              const auto a = r.run (1.0, { { 0.0, on (1, 48) }, { 0.0, on (1, 52) }, { 0.0, on (1, 55) }, { 0.0, on (1, 60) } });
              level[k] = db (a, 0.0, 0.06, 48000.0);
          }
          check (std::abs (level[0] - level[1]) < 1.5, "MOT2-06: LOOP Complex: el ataque de un acorde no depende del buffer", "primeros 60 ms: " + juce::String (level[0], 1) + " dB con 2048 y " + juce::String (level[1], 1) + " dB con 128");
      } },
    { "MOT2-07", []
      {
          juce::AudioBuffer<float> out[3];
          for (int k = 0; k < 3; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("loop"));
              r.wait();
              r.proc.setPlayHead (&r.tempo);
              r.set (P::PlayMode, (float) P::PlayLoop);
              r.set (P::LoopSync, 1.0f);
              r.set (P::LoopBpm, 105.0f);
              r.set (P::LoopAlgo, (float) (k == 0 ? P::LoopRubberBand : k == 1 ? P::LoopComplex : P::LoopBeatsAlgo));
              r.proc.serviceMessageThread();
              r.run (0.3, {});
              juce::String error;
              r.proc.renderSound (48000.0, out[k], error);
          }
          const auto against = [&] (int j)
          {
              Audio d (out[0]);
              const int n = std::min (d.getNumSamples(), out[j].getNumSamples());
              for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, out[j], ch, 0, n, -1.0f);
              return db (d, 0.0, n / 48000.0, 48000.0) - db (out[0], 0.0, n / 48000.0, 48000.0);
          };
          check (out[0].getNumSamples() > 0 && against (1) > -40.0, "MOT2-07: Exportar con Rubber Band exporta Rubber Band", "diferencia con Complex " + juce::String (against (1), 1) + " dB, con Beats " + juce::String (against (2), 1) + " dB, " + juce::String (out[0].getNumSamples()) + " muestras");
      } },
    { "MOT2-12", []
      {
          double follows[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.set (P::M1Src, (float) P::SrcSidechain); r.set (P::M1Dst, (float) P::DstVolume); r.set (P::M1Amt, -100.0f);
              r.side = [k] (Audio& b, juce::int64 now)
              {
                  if (b.getNumChannels() < 2) return;
                  for (int i = 0; i < b.getNumSamples(); ++i)
                  {
                      const double t = (double) (now + i) / 48000.0;
                      float v = t > 2.0 ? 0.9f * (float) std::sin (t * 1400.0) : 0.0f;
                      if (k == 0 && now + i == 20000) v = std::numeric_limits<float>::quiet_NaN();
                      b.setSample (0, i, v); b.setSample (1, i, v);
                  }
              };
              const auto a = r.run (4.0, { { 0.1, on (1, 60) } });
              follows[k] = db (a, 3.0, 4.0, 48000.0) - db (a, 1.0, 1.9, 48000.0);
          }
          check (std::abs (follows[0] - follows[1]) < 1.0, u8 ("MOT2-12: una muestra dañada en el sidechain no lo deja sordo"), "el sidechain mueve el volumen " + juce::String (follows[0], 1) + " dB; sin la muestra " + juce::String (follows[1], 1) + " dB");
      } },
    { "MOT2-13", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("saw"));
          r.wait();
          r.sustained();
          r.set (P::Engine, (float) P::EngineResynth);
          r.wait();
          r.set (P::Lfo1Shape, (float) P::Square);
          r.set (P::Lfo1Sync, 0.0f);
          r.set (P::Lfo1Rate, 8.0f);
          r.set (P::Transpose, 48.0f);
          const int rows[] = { P::M1Src, P::M2Src, P::M3Src, P::M4Src, P::M5Src, P::M6Src, P::M7Src, P::M8Src, P::M9Src, P::M10Src, P::M11Src, P::M12Src, P::M13Src, P::M14Src, P::M15Src, P::M16Src };
          for (const int row : rows) { r.set (row, (float) P::SrcLfo1); r.set (row + 1, (float) P::DstPitch); r.set (row + 2, 100.0f); }
          std::printf ("  (si el programa muere aqui, MOT2-13 esta confirmado)\n");
          std::fflush (stdout);
          const auto a = r.run (6.0, { { 0.05, on (1, 60) }, { 0.1, on (1, 96) }, { 0.15, on (1, 108) } });
          check (r.proc.nonFiniteBlocks.load() == 0, "MOT2-13: motor C con 16 filas de la matriz a Tono no se sale de la tabla", "nivel " + juce::String (db (a, 1.0, 6.0, 48000.0), 1) + " dB, bloques silenciados " + juce::String ((int) r.proc.nonFiniteBlocks.load()));
      } },
    { "AUD-03", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.sustained();
          Audio b (4, 128);
          const int channels = std::max (2, r.proc.getTotalNumInputChannels());
          Audio v (b.getArrayOfWritePointers(), channels, 128);
          for (int ch = 0; ch < channels; ++ch) for (int i = 0; i < 128; ++i) v.setSample (ch, i, 0.5f);
          juce::MidiBuffer m;
          r.proc.processBlockBypassed (v, m);
          check (v.getMagnitude (0, 128) < 1.0e-4f, "AUD-03: en bypass la entrada de sidechain no sale por la salida", "sale a " + juce::String (v.getMagnitude (0, 128), 2));
          r.run (0.5, { { 0.1, on (1, 60) } });
          for (int i = 0; i < 200; ++i) { v.clear(); juce::MidiBuffer o; if (i == 50) o.addEvent (off (1, 60), 0); r.proc.processBlockBypassed (v, o); }
          const auto a = r.run (2.0, {});
          check (db (a, 1.5, 2.0, 48000.0) < -70.0, "AUD-03: una nota soltada durante el bypass no sigue al quitarlo", juce::String (db (a, 1.5, 2.0, 48000.0), 1) + " dB");
      } },
    { "AUD-04", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.sustained();
          r.run (0.5, { { 0.1, on (1, 60) } });
          r.proc.reset();
          const auto a = r.run (1.0, {});
          check (db (a, 0.5, 1.0, 48000.0) < -70.0, "AUD-04: reset() del host deja el plugin en silencio", juce::String (db (a, 0.5, 1.0, 48000.0), 1) + " dB");
      } },
    { "AUD-06", []
      {
          Rig r (48000.0, 8);
          r.proc.cpuGuardInTests = true;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.sustained();
          r.set (P::AmpR, 5000.0f);
          r.run (0.2, {});
          const int before = r.proc.engine.guardFades.load();
          std::vector<Event> e;
          for (int i = 0; i < 12; ++i) { e.push_back ({ 0.1 + i * 0.1, on (1, 48 + i) }); e.push_back ({ 0.15 + i * 0.1, off (1, 48 + i) }); }
          r.run (3.0, e);
          check (r.proc.engine.guardFades.load() == before, u8 ("AUD-06: bloques de 8 muestras: la protección de CPU no corta colas"), juce::String (r.proc.engine.guardFades.load() - before) + " notas cortadas");
      } },
    { "ANA-03", []
      {
          double busy[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound (k == 0 ? "silence" : "sine"));
              r.wait();
              r.set (P::Engine, (float) P::EngineResynth);
              r.wait();
              for (int i = 0; i < 100; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
              int loading = 0;
              for (int i = 0; i < 300; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); loading += r.proc.isLoading() ? 1 : 0; }
              busy[k] = loading / 3.0;
          }
          check (busy[0] < 5.0, "ANA-03: un sample en silencio con el motor C deja de analizarse", "analizando el " + juce::String (busy[0], 0) + " % del tiempo; un seno " + juce::String (busy[1], 0) + " %");
      } },
    { "ANA-04", []
      {
          juce::String detail;
          bool ok = true;
          for (int engine = 0; engine < 6; ++engine)
          {
              double level[2];
              for (int k = 0; k < 2; ++k)
              {
                  Rig r;
                  r.proc.loadSampleNow (sound (k == 0 ? "antiphase" : "sine"));
                  r.wait();
                  r.set (P::Engine, (float) engine);
                  for (int i = 0; i < 40; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
                  r.wait();
                  r.run (0.2, {});
                  const auto a = r.run (0.8, { { 0.0, on (1, 60) } });
                  level[k] = db (a, 0.1, 0.8, 48000.0);
              }
              ok = ok && level[0] > level[1] - 12.0;
              detail << "ABCDEF"[engine] << " " << juce::String (level[0], 1) << "/" << juce::String (level[1], 1) << "  ";
          }
          check (ok, "ANA-04: un estereo con los canales opuestos suena en todos los motores", detail + "(opuestos / iguales, dB)");
      } },
    { "MOT1-01", []
      {
          for (const int engine : { (int) P::EngineResynth, (int) P::EngineDrone })
          {
              Audio out[2];
              for (int k = 0; k < 2; ++k)
              {
                  SynthEngine::setHalfRateDrone (k == 0);
                  Rig r (96000.0, 256);
                  r.proc.loadSampleNow (sound (engine == P::EngineDrone ? "noise" : "saw"));
                  r.wait();
                  r.sustained();
                  r.set (P::Engine, (float) engine);
                  for (int i = 0; i < 40; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
                  r.wait();
                  r.run (0.3, {});
                  out[k] = r.run (3.0, { { 0.05, on (1, 60) } });
              }
              SynthEngine::setHalfRateDrone (true);
              juce::String detail;
              double worst = 0.0;
              for (const double f : { 2000.0, 5000.0, 10000.0, 15000.0, 19000.0 })
              {
                  const double loss = band (out[0], f * 0.95, f * 1.05, 96000.0, 0.8) - band (out[1], f * 0.95, f * 1.05, 96000.0, 0.8);
                  detail << juce::String (f / 1000.0, 0) << " kHz " << juce::String (loss, 1) << " dB  ";
                  worst = std::min (worst, loss);
              }
              detail << "; imagenes 30-45 kHz " << juce::String (band (out[0], 30000.0, 45000.0, 96000.0, 0.8) - band (out[1], 30000.0, 45000.0, 96000.0, 0.8), 1) << " dB";
              check (worst > -1.0, juce::String ("MOT1-01: motor ") + (engine == P::EngineDrone ? "F" : "C") + " a 96 kHz: la mitad de frecuencia no quita agudos", detail);
          }
      } },
    { "MOT1-03", []
      {
          double dip[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.set (P::LoopOn, 1.0f); r.set (P::LoopStart, 0.05f); r.set (P::LoopEnd, 0.6f);
              r.set (P::FadeIn, k == 0 ? 400.0f : 0.0f);
              r.run (0.1, {});
              const auto a = r.run (4.0, { { 0.05, on (1, 60) } });
              double lo = 1.0e9, hi = -1.0e9;
              for (double t = 1.0; t < 3.9; t += 0.02) { const double l = db (a, t, t + 0.03, 48000.0); lo = std::min (lo, l); hi = std::max (hi, l); }
              dip[k] = hi - lo;
          }
          check (dip[0] < dip[1] + 3.0, "MOT1-03: el Fundido de entrada solo suena al empezar, no en cada vuelta del Bucle", "el nivel sube y baja " + juce::String (dip[0], 1) + " dB; sin fundido " + juce::String (dip[1], 1) + " dB");
      } },
    { "MOT1-05", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.sustained();
          r.set (P::Engine, 0.0f);
          r.set (P::WarpMode, (float) P::WarpRepitch);
          r.set (P::Transpose, 48.0f);
          r.set (P::PitchEnvAmt, 48.0f);
          r.set (P::Macro1, 100.0f);
          const int rows[] = { P::M1Src, P::M2Src, P::M3Src, P::M4Src, P::M5Src, P::M6Src, P::M7Src, P::M8Src };
          for (const int row : rows) { r.set (row, (float) P::SrcMacro1); r.set (row + 1, (float) P::DstPitch); r.set (row + 2, 100.0f); }
          std::printf ("  (si el programa muere aqui, MOT1-05 esta confirmado)\n");
          std::fflush (stdout);
          const auto a = r.run (3.0, { { 0.05, on (1, 127) }, { 0.5, on (1, 120) } });
          check (r.proc.nonFiniteBlocks.load() == 0, "MOT1-05: motor A con el tono llevado al extremo no lee fuera", "nivel " + juce::String (db (a, 0.0, 3.0, 48000.0), 1) + " dB");
      } },
    { "FX-01", []
      {
          Audio out[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("noise"));
              r.wait();
              fx (r, 0, Fx::Compressor, { { 0, 0.0f }, { 5, 1.0f }, { 6, 0.0f } }, k == 0 ? 0.5f : 1.0f);
              r.run (0.2, {});
              out[k] = r.run (1.1, { { 0.0, on (1, 60) } });
          }
          double worst = 0.0, at = 0.0;
          for (double f = 60.0; f < 12000.0; f *= 1.03)
              if (const double d = band (out[0], f, f * 1.06, 48000.0) - band (out[1], f, f * 1.06, 48000.0); d < worst) { worst = d; at = f; }
          check (worst > -3.0, "FX-01: Compresor multibanda con Mix al 50 % no cancela frecuencias", "pierde " + juce::String (-worst, 1) + " dB en " + juce::String (at, 0) + " Hz");
      } },
    { "FX-02", []
      {
          Audio out[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("noise"));
              r.wait();
              if (k == 0)
              {
                  fx (r, P::fxMainSlots, Fx::Distortion, { { 0, 1.0f }, { 1, 0.05f } }, 1.0f);
                  r.set (P::FxBus1Send, 1.0f); r.set (P::FxBus1Level, 1.0f);
              }
              r.run (0.2, {});
              out[k] = r.run (1.1, { { 0.0, on (1, 60) } });
          }
          double low = band (out[0], 200.0, 800.0, 48000.0) - band (out[1], 200.0, 800.0, 48000.0), worst = 0.0, at = 0.0;
          for (double f = 1000.0; f < 16000.0; f *= 1.03)
              if (const double d = band (out[0], f, f * 1.06, 48000.0) - band (out[1], f, f * 1.06, 48000.0) - low; d < worst) { worst = d; at = f; }
          check (worst > -4.0, "FX-02: Distorsion en un bus no hace filtro de peine con el sonido seco", "hueco de " + juce::String (-worst, 1) + " dB en " + juce::String (at, 0) + " Hz (respecto a los graves, " + juce::String (low, 1) + " dB)");
      } },
    { "FX-03", []
      {
          // The block in which STEP FX is switched off, against a usual one: the best of 8 tries, so that other programs do not count.
          for (const double rate : { 48000.0, 96000.0 })
          {
              Rig r (rate, 64);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.run (0.2, { { 0.05, on (1, 60) } });
              double off = 1.0e9, usual = 1.0e9;
              Audio b (4, 64);
              Audio v (b.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), 64);
              const auto time = [&] { juce::MidiBuffer m; v.clear(); const auto t = juce::Time::getMillisecondCounterHiRes(); r.proc.processBlock (v, m); return juce::Time::getMillisecondCounterHiRes() - t; };
              for (int tries = 0; tries < 8; ++tries)
              {
                  r.set (P::StepFxOn, 1.0f);
                  r.run (0.4, {});
                  for (int i = 0; i < 50; ++i) usual = std::min (usual, time());
                  r.set (P::StepFxOn, 0.0f);
                  double peak = 0.0;
                  for (int i = 0; i < 400; ++i) peak = std::max (peak, time());
                  off = std::min (off, peak);
              }
              const double room = 1000.0 * 64 / rate;
              check (off < room * 0.5, "FX-03: apagar STEP FX cabe en su bloque (" + juce::String (rate / 1000.0, 0) + " kHz, 64 muestras)", "el bloque peor tarda " + juce::String (off, 2) + " ms de " + juce::String (room, 2) + " disponibles; uno normal " + juce::String (usual, 2) + " ms");
          }
      } },
    { "FX-07", []
      {
          Rig r (48000.0, 1024);
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.sustained();
          fx (r, P::fxMainSlots, Fx::Reverb, {}, 1.0f);
          r.set (P::FxBus1Send, 1.0f); r.set (P::FxBus1Level, 1.0f);
          r.run (1.0, { { 0.05, on (1, 60) } });
          r.set (P::fxOn (P::fxMainSlots), 0.0f);
          const auto a = r.run (1.0, {});
          const double steady = db (a, 0.5, 1.0, 48000.0);
          double most = -200.0, at = 0.0;
          for (double t = 0.0; t < 0.2; t += 0.004)
              if (const double l = db (a, t, t + 0.01, 48000.0) - steady; l > most) { most = l; at = t; }
          check (most < 3.0, "FX-07: apagar el unico efecto de un bus no da un golpe de volumen", "sube " + juce::String (most, 1) + " dB a los " + juce::String (at * 1000.0, 0) + " ms");
      } },
    { "FX-10", []
      {
          const auto& spec = Fx::spec (Fx::Delay);
          const auto names = Fx::choicesOf (spec.params[3]);
          const int four = names.indexOf (u8 ("4 comp"));
          Rig r;
          r.proc.loadSampleNow (sound ("kick"));
          r.wait();
          fx (r, 0, Fx::Delay, { { 0, 1.0f }, { 3, (float) four }, { 4, (float) four }, { 6, 0.0f }, { 7, 0.0f } }, 1.0f);
          r.run (0.2, {});
          const auto a = r.run (9.0, { { 0.0, on (1, 60) }, { 0.1, off (1, 60) } });
          double at = -1.0, most = -80.0;
          for (double t = 1.0; t < 8.9; t += 0.01)
              if (const double l = db (a, t, t + 0.02, 48000.0); l > most) { most = l; at = t; }
          check (std::abs (at - 8.0) < 0.08, "FX-10: Delay en Sync a «4 comp» repite a los 8 s (120 BPM)", four < 0 ? names.joinIntoString ("|") : "repite a los " + juce::String (at, 2) + " s (" + juce::String (most, 0) + " dB)");
      } },
    { "EXP-01", []
      {
          // two libraries of one's own, the second open; the browser is hidden, the second folder goes, it is shown again
          const auto a = folder.getChildFile ("biblioteca_a"), b = folder.getChildFile ("biblioteca_b");
          for (const auto& d : { a, b })
          {
              d.createDirectory();
              sound ("kick").copyFileTo (d.getChildFile ("golpe_" + d.getFileName() + ".wav"));
          }
          PresetBar::settingsFile().setValue ("browserFavourites", a.getFullPathName() + "|" + b.getFullPathName());
          Rig r;
          SampleBrowser browser (r.proc);
          browser.setBounds (0, 0, 1100, 640);
          browser.setVisible (false);
          browser.setVisible (true);
          int index = -1;
          for (int i = 0; i < (int) browser.sources.size(); ++i)
              if (browser.sources[(size_t) i].folder == b)
                  index = i;
          browser.openSource (index);
          auto* scope = dynamic_cast<juce::ComboBox*> (find (browser, [] (juce::Component& c) { auto* k = dynamic_cast<juce::ComboBox*> (&c); return k != nullptr && k->getNumItems() == 3 && k->getItemText (1) == "En esta biblioteca"; }));
          if (index < 0 || scope == nullptr)
          {
              check (false, "EXP-01: (la prueba no encuentra la biblioteca o el selector)", juce::String (index));
              return;
          }
          scope->setSelectedItemIndex (1, juce::sendNotificationSync);
          browser.filterForTests().text = "golpe";
          messages (1500);
          const int before = (int) browser.sources.size();
          browser.setVisible (false);
          for (int i = 0; i < 100 && b.isDirectory(); ++i)       // (the catalogue may still be reading it)
          {
              b.moveFileTo (folder.getChildFile ("desconectada"));
              messages (50);
          }
          if (b.isDirectory())
          {
              check (false, "EXP-01: (la prueba no puede quitar la carpeta)", "");
              return;
          }
          browser.setVisible (true);
          std::printf ("  (bibliotecas: %d antes, %d ahora, abierta la %d; si el programa muere aqui, EXP-01 esta confirmado)\n", before, (int) browser.sources.size(), index);
          std::fflush (stdout);
          browser.applyFiltersForTests();
          messages (500);
          auto* label = dynamic_cast<juce::Label*> (find (browser, [&] (juce::Component& c) { auto* l = dynamic_cast<juce::Label*> (&c); return l != nullptr && l->getText() == "biblioteca_b"; }));
          check (index < (int) browser.sources.size() && label == nullptr, "EXP-01: al volver a abrir el Explorador no usa una biblioteca que ya no esta",
                 "usa la numero " + juce::String (index) + " de " + juce::String ((int) browser.sources.size()) + (label != nullptr ? "; muestra el nombre ya destruido" : ""));
      } },
    { "UI-05", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("kick"));
          r.wait();
          r.set (P::PlayMode, (float) P::PlayLoop);
          r.set (P::LoopKind, (float) P::LoopSlice);
          r.set (P::SliceBy, 1.0f);
          r.set (P::SliceDivision, 4.0f);
          std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditorAndMakeActive());
          messages (600);
          auto* strip = find (*editor, [] (juce::Component& c) { auto* t = dynamic_cast<juce::TooltipClient*> (&c); return t != nullptr && t->getTooltip().startsWith ("Orden de los trozos (LOOP en Slice)"); });
          const auto count = [&] { return (int) r.proc.getSliceOrder().size(); };
          int most = 0, least = 1 << 20, mostAt = 0, leastAt = 0;
          for (int div = 0; div < 8; ++div)
          {
              r.set (P::SliceDivision, (float) div);
              messages (250);
              if (count() > most) { most = count(); mostAt = div; }
              if (count() > 1 && count() < least) { least = count(); leastAt = div; }
          }
          if (strip == nullptr || most <= least)
          {
              check (false, "UI-05: (la prueba no encuentra la tira o no cambia el numero de trozos)", juce::String (most) + " / " + juce::String (least));
              return;
          }
          r.set (P::SliceDivision, (float) mostAt);
          messages (400);
          strip->setSize (640, 24);
          const juce::Point<float> last (636.0f, 12.0f), first (3.0f, 12.0f);
          strip->mouseDown (mouse (*strip, last, last));
          r.set (P::SliceDivision, (float) leastAt);
          messages (400);
          strip->mouseDrag (mouse (*strip, first, last));
          std::printf ("  (se cogio el ultimo de %d trozos y ahora hay %d; si el programa muere aqui, UI-05 esta confirmado)\n", most, count());
          std::fflush (stdout);
          strip->mouseUp (mouse (*strip, first, last));
          const auto now = r.proc.getSliceOrder();
          bool ok = true;
          for (const int k : now)
              ok = ok && k >= 0 && k < (int) now.size();
          check (ok, "UI-05: soltar un trozo que ya no existe no rompe el orden", juce::String ((int) now.size()) + " trozos");
          editor.reset();
      } },
    { "UI-17", []
      {
          Rig r;
          r.proc.serviceMessageThread();
          std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditorAndMakeActive());
          messages (300);
          if (auto* ed = dynamic_cast<ReanimaEditor*> (editor.get()); ed != nullptr && ed->nuevaUi() != nullptr)
          {
              ed->nuevaUi()->setPage (0);
              ed->nuevaUi()->setEditing (true);
          }
          messages (300);
          r.proc.loadSample (sound ("sine"));
          for (int i = 0; i < 600 && (r.proc.getSample() == nullptr || r.proc.isLoading()); ++i)
          {
              messages (50);
              r.proc.serviceMessageThread();
          }
          messages (600);
          auto* view = dynamic_cast<EditView*> (find (*editor, [] (juce::Component& c) { return dynamic_cast<EditView*> (&c) != nullptr; }));
          if (view == nullptr || r.proc.getSample() == nullptr)
          {
              check (false, "UI-17: (la prueba no encuentra EDICION)", juce::String (view == nullptr ? "falta la vista " : "") + (r.proc.getSample() == nullptr ? "falta el sample" : ""));
              return;
          }
          view->setSize (900, 300);
          juce::Component& c = *view;
          // the handle of INICIO: where a drag moves it
          juce::Point<float> at;
          for (float x = 0.0f; x < 60.0f && at.x == 0.0f; x += 2.0f)
          {
              const juce::Point<float> p (x, 150.0f), q (x + 100.0f, 150.0f);
              c.mouseDown (mouse (c, p, p));
              c.mouseDrag (mouse (c, q, p));
              c.mouseUp (mouse (c, q, p));
              if (r.get (P::StartPos) > 0.01f)
                  at = { x + 100.0f, 150.0f };
          }
          messages (300);
          c.mouseDown (mouse (c, at, at));
          int undone = 0;
          while (r.proc.getSample() != nullptr && undone < 60) { r.proc.undo(); messages (30); r.wait(); ++undone; }
          std::printf ("  (INICIO cogido en x = %.0f; tras %d Deshacer %s; si el programa muere aqui, UI-17 esta confirmado)\n", at.x, undone, r.proc.getSample() == nullptr ? "no hay sample" : "sigue el sample");
          std::fflush (stdout);
          c.mouseDrag (mouse (c, at.translated (40.0f, 0.0f), at));
          c.mouseUp (mouse (c, at.translated (40.0f, 0.0f), at));
          check (r.proc.getSample() == nullptr && at.x > 0.0f, "UI-17: Deshacer el primer sample con INICIO cogido no cierra el programa", at.x > 0.0f ? juce::String() : "(la prueba no encontro el tirador)");
          editor.reset();
      } },
    };
    return list;
}
} // namespace

void confirm (const juce::String& which, const juce::File& sounds)
{
    folder = sounds;
    int run = 0;
    for (const auto& [name, test] : cases())
        if (which == "todos" || which == name)
        {
            ++run;
            test();
        }
    if (run == 0)
    {
        juce::StringArray names;
        for (const auto& c : cases())
            names.add (c.first);
        check (false, "no hay un caso " + which, names.joinIntoString (" "));
    }
}
