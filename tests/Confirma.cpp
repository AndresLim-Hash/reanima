// What the readers of the code found in the extreme audit (24-12-2026), provoked for real: one case each, named as the finding.
// A case says FAIL when the defect shows. Part of ReanimaEstres: ReanimaEstres confirma <case|todos> <folder for its sounds>.
// Every case has a control: the same without what provokes it, which must behave.

#include "Params.h"
#include "PluginProcessor.h"
#include "WholeFile.h"
#include "PluginEditor.h"
#include "EditPage.h"
#include "NuevaUi.h"
#include "SampleBrowser.h"
#include "CalibrationPanel.h"
#include "Dice.h"
#include "SampleTags.h"
#include "FactoryPresets.h"
#include "FxRack.h"
#include "PresetUsage.h"
#if __has_include ("SharedSettings.h")          // (not in the published version, which this is also built with)
 #include "SharedSettings.h"
 #define HAS_SHARED_SETTINGS 1
#endif
#include "HelpText.h"
#include "FxPage.h"
#include "Look.h"
#include "KeyDetect.h"
#include "Mechanism.h"
#include "PatternPresets.h"
#include "Simd4.h"
#include "Displays.h"
#include <set>
#include <typeinfo>
#include <tuple>
#include <cmath>
#include <cstdio>
#include <functional>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <new>
#include <thread>

int threadsOverNormal();         // Noche.cpp

#if JUCE_WINDOWS
extern "C" __declspec(dllimport) int __stdcall CreateDirectoryW (const wchar_t*, void*);
extern "C" __declspec(dllimport) int __stdcall CopyFileW (const wchar_t*, const wchar_t*, int);
#endif
std::array<long, 4> programResources();        // Noche.cpp
bool limitMemory (int gigabytes);               // Noche.cpp: this program can take no more than this from the system
double memoryMB();       // the memory this program holds (0 where it is not looked up); in Estres.cpp

// What freed memory is filled with (-1: left as it is, the usual on Windows). Only here, to see whether something reads it.
// REANIMA_LIBERADA=<two hexadecimal digits>: that value for the whole program; =guarda: what is freed stays whole and is not used again
// until there are 512 MB of it (a read of freed memory finds then what was there).
int fillAsked()
{
    const char* v = std::getenv ("REANIMA_LIBERADA");
    return v == nullptr ? -1 : std::strcmp (v, "guarda") == 0 ? -2 : (int) std::strtol (v, nullptr, 16) & 0xff;
}
std::atomic<int> freedFill { fillAsked() };
std::atomic<int> failIn { 0 }, memoryFaults { 0 };
std::thread::id mainOne;
#if defined (__has_feature)
 #if __has_feature (address_sanitizer) || __has_feature (thread_sanitizer) || __has_feature (realtime_sanitizer) || __has_feature (leak_sanitizer)
  #define REANIMA_WATCHED 1
 #endif
#endif
#if ! defined (__SANITIZE_ADDRESS__) && ! defined (REANIMA_WATCHED) && ! (defined (_MSC_VER) && defined (__clang__))
#if defined (_MSC_VER)
 #include <malloc.h>
 std::size_t sizeOf (void* p) noexcept { return _msize (p); }
#elif defined (__APPLE__)
 #include <malloc/malloc.h>
 std::size_t sizeOf (void* p) noexcept { return malloc_size (p); }
#else
 #include <malloc.h>
 std::size_t sizeOf (void* p) noexcept { return malloc_usable_size (p); }
#endif
// Lack of memory made on purpose: the next large allocation of the thread chosen fails (0: none; 1: any thread but `mainOne`; 2: `mainOne`).
bool mustFail (std::size_t n) noexcept
{
    const int who = failIn.load (std::memory_order_relaxed);
    if (who == 0 || n < 65536 || (std::this_thread::get_id() == mainOne) != (who == 2))
        return false;
    failIn = 0;
    ++memoryFaults;
    return true;
}
// The freed ones kept: a ring of a million, the oldest given back when it is full or over 512 MB
struct Kept
{
    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    void* ring[1 << 20] {};
    std::size_t first = 0, count = 0, bytes = 0;
    void add (void* p) noexcept
    {
        while (busy.test_and_set (std::memory_order_acquire)) {}
        ring[(first + count++) & ((1 << 20) - 1)] = p; bytes += sizeOf (p);
        while (count == (1 << 20) || (bytes > (std::size_t) 512 << 20 && count > 0)) { void* old = ring[first]; first = (first + 1) & ((1 << 20) - 1); --count; bytes -= sizeOf (old); std::free (old); }
        busy.clear (std::memory_order_release);
    }
};
Kept kept;
void* operator new (std::size_t n) { if (mustFail (n)) throw std::bad_alloc(); if (void* p = std::malloc (n > 0 ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[] (std::size_t n) { return operator new (n); }
void operator delete (void* p) noexcept
{
    if (p == nullptr) return;
    const int f = freedFill.load (std::memory_order_relaxed);
    if (f == -2) { kept.add (p); return; }
    if (f >= 0) std::memset (p, f, sizeOf (p));
    std::free (p);
}
void operator delete[] (void* p) noexcept { operator delete (p); }
void operator delete (void* p, std::size_t) noexcept { operator delete (p); }
void operator delete[] (void* p, std::size_t) noexcept { operator delete (p); }
constexpr bool canFill = true;
#else
constexpr bool canFill = false;
#endif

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
    double bpm = 140.0, ppq = 0.0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        p.setPpqPosition (ppq);
        p.setTimeInSamples ((juce::int64) (ppq * 60.0 / bpm * 48000.0));
        p.setIsPlaying (playing);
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
    bool wait (int ms = 900000)
    {
        const auto t0 = juce::Time::getMillisecondCounter();
        for (proc.serviceMessageThread(); proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < (juce::uint32) ms; proc.serviceMessageThread())
            juce::Thread::sleep (2);            // (over when a turn of messages leaves nothing loading: the end of an analysis may start the next)
        if (proc.isLoading())
        {
            std::printf ("  AVISO: la carga sigue tras %d s; lo que venga ahora no vale\n", ms / 1000);
            std::fflush (stdout);
        }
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

// The worst corner of the wave (second difference) in a stretch: a click stands far over what the sound itself has.
// Each control as automation sees it: id|name|kind|least|most|step|value halfway|its options|version hint
juce::String mandos()
{
    Rig r;
    juce::String out;
    for (int i = 0; i < P::Count; ++i)
    {
        const auto& d = P::defs()[(size_t) i];
        auto* p = r.proc.apvts.getParameter (d.id);
        const auto& range = p->getNormalisableRange();
        out << d.id << "|" << (int) d.kind << "|" << juce::String (range.start, 4) << "|" << juce::String (range.end, 4) << "|" << juce::String (range.interval, 5) << "|"
            << juce::String (range.convertFrom0to1 (0.5f), 3) << "|" << (d.kind == P::Def::Choice ? P::choicesOf (i).joinIntoString (",") : juce::String()) << "|" << p->getVersionHint() << "\n";
    }
    return out;
}

double corner (const Audio& a, double fromSeconds, double toSeconds, double rate)
{
    const int from = std::max (1, (int) (fromSeconds * rate)), to = std::min (a.getNumSamples() - 1, (int) (toSeconds * rate));
    double most = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = from; i < to; ++i)
            most = std::max (most, std::abs ((double) a.getSample (ch, i + 1) - 2.0 * a.getSample (ch, i) + a.getSample (ch, i - 1)));
    return most;
}
juce::String times (double x) { return juce::String (x, x < 10.0 ? 1 : 0) + " veces"; }

std::unique_ptr<juce::AudioFormatWriter> writerFor (juce::AudioFormat& format, const juce::File& f, double rate, int channels, int bits)
{
    f.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (f);
    std::unique_ptr<juce::AudioFormatWriter> w (format.createWriterFor (stream.get(), rate, (unsigned) channels, bits, {}, 0));
    if (w != nullptr) stream.release();
    return w;
}

int preset (const char* name)
{
    const auto& all = Factory::presets();
    for (int i = 0; i < (int) all.size(); ++i)
        if (juce::String::fromUTF8 (all[(size_t) i].name) == u8 (name))
            return i;
    return -1;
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
// The pitch of a plain tone: its upward crossings of zero.
double pitchOf (const Audio& a, double fromSeconds, double toSeconds, double rate)
{
    double first = -1.0, last = -1.0;
    int n = 0;
    for (int i = std::max (1, (int) (fromSeconds * rate)); i < std::min (a.getNumSamples(), (int) (toSeconds * rate)); ++i)
    {
        const double x = a.getSample (0, i - 1), y = a.getSample (0, i);
        if (x < 0.0 && y >= 0.0)
        {
            last = i - 1 + x / (x - y);
            if (first < 0.0) first = last; else ++n;
        }
    }
    return n > 0 ? rate * n / (last - first) : 0.0;
}

// Where the pictures to look at go (REANIMA_IMAGENES, or with the test's sounds)
juce::File pictures (const char* name)
{
    const auto to = juce::SystemStats::getEnvironmentVariable ("REANIMA_IMAGENES", {});
    const auto f = (to.isEmpty() ? folder : juce::File (to)).getChildFile (name); f.deleteFile(); return f;
}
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
#include "Escucha.inc"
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
    { "LIVE-01", []
      {
          // Reverse moved by the host (an automation): the controls stay where they are, and the note still has the envelope of the way it plays.
          Rig r;
          r.proc.loadSampleNow (sound ("pluck"));
          r.wait();
          const auto settle = [&] { for (int i = 0; i < 60; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); } r.wait(); };
          const auto all = [&] { std::array<float, 8> v {}; for (size_t i = 0; i < 8; ++i) v[i] = r.get (SynthEngine::followingParams[i]); return v; };
          const auto same = [] (const std::array<float, 8>& a, const std::array<float, 8>& b) { for (size_t i = 0; i < 8; ++i) if (std::abs (a[i] - b[i]) > 1.0e-4f * std::max (1.0f, std::abs (a[i]))) return false; return true; };
          const auto play = [&] { r.proc.engine.keySeeds.store (true); r.proc.engine.reset(); return r.run (2.0, { { 0.1, on (1, 60) }, { 1.5, off (1, 60) } }); };
          const auto apart = [] (const Audio& a, const Audio& b) { Audio d (a); for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, b, ch, 0, std::min (a.getNumSamples(), b.getNumSamples()), -1.0f); return db (d, 0.0, 2.0, 48000.0) - db (a, 0.0, 2.0, 48000.0); };
          const auto before = all();
          const auto forward = play();
          r.set (P::Reverse, 1.0f);          // (with no gesture: as the host does)
          settle();
          const auto turned = all();
          const bool reversed = r.proc.getSample() != nullptr && r.proc.getSample()->reversed;
          const auto byHost = play();
          r.set (P::Reverse, 0.0f);
          settle();
          const auto back = all();
          const auto again = play();
          auto* q = r.proc.apvts.getParameter (P::defs()[(size_t) P::Reverse].id);
          q->beginChangeGesture(); q->setValueNotifyingHost (1.0f); q->endChangeGesture();
          settle();
          const auto byHand = play();
          check (reversed && same (before, turned) && same (before, back), "LIVE-01: Reverse automatizado no mueve los demas mandos", juce::String (reversed ? "" : "(no se ha dado la vuelta) ") + "Ataque " + juce::String (before[0], 2) + " ms, con Reverse " + juce::String (turned[0], 2) + ", de vuelta " + juce::String (back[0], 2));
          check (apart (byHost, byHand) < -40.0 && apart (forward, again) < -60.0, "LIVE-01: automatizado suena igual que pulsado a mano", "diferencia al reves " + juce::String (apart (byHost, byHand), 1) + " dB; de vuelta al derecho " + juce::String (apart (forward, again), 1) + " dB; derecho y reves entre si " + juce::String (apart (forward, byHost), 1) + " dB");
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
    { "CAO-03P", []
      {
          // A project whose patterns (the step sequencer's, STEP FX's) bring numbers that are not numbers, played with every engine
          for (int engine = 0; engine < 6; ++engine)
              for (const char* bad : { "nan", "inf", "-inf" })
              {
                  Rig other; other.proc.loadSampleNow (sound ("saw")); other.wait(); other.set (P::Engine, (float) engine);
                  other.set (P::ArpOn, 1.0f); other.set (P::ArpMode, 1.0f); other.set (P::StepFxOn, 1.0f); other.wait();
                  juce::MemoryBlock state; other.proc.getStateInformation (state);
                  auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
                  juce::String seq ("v1"), step;
                  for (int l = 0; l < StepSeq::numLanes; ++l) { seq << ";16:"; for (int k = 0; k < StepSeq::maxSteps; ++k) seq << (k > 0 ? "," : "") << (l == (int) StepSeq::On && k % 4 != 3 ? "1" : bad); }
                  const auto many = [&] { juce::StringArray a; for (int k = 0; k < StepFx::maxSteps; ++k) a.add (bad); return a.joinIntoString (" "); };
                  for (int l = 0; l < StepFx::numLanes; ++l)
                      step << (l > 0 ? "|" : "") << (1 + l * 2) % StepFx::numTargets << ",16,4," << bad << "," << bad << "," << bad << "," << bad << "," << bad << "," << bad << ":" << many() << ";" << many() << ";" << many();
                  xml->setAttribute ("seqPattern", seq); xml->setAttribute ("stepFxPattern", step); xml->setAttribute ("droneCurve", many().replaceCharacter (' ', ','));
                  state.reset(); juce::AudioProcessor::copyXmlToBinary (*xml, state);
                  std::printf ("  motor %d con %s...\n", engine, bad); std::fflush (stdout);
                  Rig r; r.proc.setPlayHead (&r.tempo); r.proc.setStateInformation (state.getData(), (int) state.getSize()); r.wait();
                  const auto a = r.run (3.0, { { 0.05, on (1, 60) }, { 1.0, on (1, 72) }, { 2.0, off (1, 60) } });
                  bool finite = true; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < a.getNumSamples(); ++i) finite = finite && std::isfinite (a.getSample (ch, i));
                  r.proc.setPlayHead (nullptr);
                  check (finite && r.proc.nonFiniteBlocks.load() == 0, "CAO-03: patrones con «" + juce::String (bad) + "», motor " + juce::String (engine),
                         "suena a " + juce::String (db (a, 0.1, 2.0, 48000.0), 1) + " dB, bloques callados por no ser numeros: " + juce::String (r.proc.nonFiniteBlocks.load()));
              }
      } },
    { "EST-06R", []
      {
          // Memory runs out (on purpose) while the sample there is is analysed again: by Reverse, then by an engine that needs more. It stays, and is saved.
          if (! canFill) return;
          mainOne = std::this_thread::get_id();
          for (int k = 0; k < 2; ++k)
          {
              Rig r; r.proc.loadSampleNow (sound ("saw")); r.wait(); r.sustained();
              const auto* before = r.proc.getSample().get(); const int faults = memoryFaults.load(); juce::ignoreUnused (before);
              failIn = 1;
              if (k == 0) r.set (P::Reverse, 1.0f); else r.set (P::Engine, (float) P::EngineReenvelope);
              r.proc.serviceMessageThread(); const bool ended = r.wait (60000); failIn = 0;
              const auto now = r.proc.getSample(); const auto a = r.run (0.5, { { 0.05, on (1, 60) } });
              juce::MemoryBlock saved; r.proc.getStateInformation (saved); auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
              const int inside = xml->getStringAttribute ("sampleAudio").length(); const double level = db (a, 0.1, 0.5, 48000.0);
              const bool agrees = now != nullptr && (r.get (P::Reverse) > 0.5f) == now->reversed;
              check (memoryFaults.load() > faults && ended && now != nullptr && agrees && level > -60.0 && inside > 1000, juce::String ("EST-06: si falta memoria al ") + (k == 0 ? "pulsar Reverse" : "cambiar de motor") + ", el sample sigue ahi",
                     juce::String (memoryFaults.load() - faults) + " faltas provocadas; " + (ended ? "acaba" : "no acaba") + ", " + (now == nullptr ? "SIN SAMPLE" : agrees ? "Reverse y el sonido coinciden" : "Reverse dice una cosa y el sonido otra")
                         + ", suena a " + juce::String (level, 1) + " dB, guardado con " + juce::String (inside) + " letras de audio");
          }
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
    { "ANA-04b", []
      {
          juce::String detail;
          bool same = true;
          std::shared_ptr<const SampleData> d[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (sound (k == 0 ? "antiphase" : "sine"));
              r.wait();
              d[k] = r.proc.getSample();
              detail << (k == 0 ? "opuestos: " : "; iguales: ") << (d[k]->pitched ? "con nota" : "sin nota") << ", cama " << d[k]->bedBright.length;
          }
          same = d[0]->pitched == d[1]->pitched && (d[0]->bedBright.length > 0) == (d[1]->bedBright.length > 0);
          check (same, "ANA-04: un estereo con los canales opuestos se analiza como cualquier otro", detail);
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
    { "MOT1-02", []
      {
          if (! canFill)
              return;
          for (const char* what : { "voice", "pad", "pluck" })
          {
              Audio out[4][3];
              const int fills[] = { -1, -1, 0, 0x41 };
              const int engines[] = { P::EngineRebuild, P::EngineResynth, P::EngineDrone };
              for (int k = 0; k < 4; ++k)
              {
                  freedFill = fills[k];
                  Rig r;
                  r.proc.loadSampleNow (sound (what));
                  r.wait();
                  r.sustained();
                  for (int e = 0; e < 3; ++e)
                  {
                      r.set (P::Engine, (float) engines[e]);
                      for (int i = 0; i < 40; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
                      r.wait();
                      freedFill = -1;
                      out[k][e] = r.run (3.0, { { 0.05, on (1, 60) } });
                      r.run (1.0, { { 0.0, off (1, 60) }, { 0.01, Midi::allSoundOff (1) } });
                      freedFill = fills[k];
                  }
              }
              freedFill = -1;
              const auto against = [&] (int k, int e)
              {
                  Audio d (out[0][e]);
                  for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, out[k][e], ch, 0, d.getNumSamples(), -1.0f);
                  return db (d, 0.0, 3.0, 48000.0) - db (out[0][e], 0.0, 3.0, 48000.0);
              };
              juce::String detail;
              bool ok = true;
              const char* names[] = { "A", "C", "F" };
              for (int e = 0; e < 3; ++e)
              {
                  detail << names[e] << ": otra carga igual " << juce::String (against (1, e), 0) << " dB, liberada a cero " << juce::String (against (2, e), 0) << ", con otros valores " << juce::String (against (3, e), 0) << "; ";
                  ok = ok && against (2, e) < -60.0 && against (3, e) < -60.0;
              }
              check (ok, juce::String ("MOT1-02: el sonido de «") + what + "» no depende de lo que quede en la memoria liberada", detail);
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
          const auto was = r.run (1.0, { { 0.05, on (1, 60) } });
          r.set (P::fxOn (P::fxMainSlots), 0.0f);
          const auto a = r.run (1.0, {});
          const double dry = db (a, 0.5, 1.0, 48000.0);
          double steady = dry;            // the loudest of what sounds before it (the note and its reverb) and what is left after
          for (double t = 0.8; t < 0.985; t += 0.004) steady = std::max (steady, db (was, t, t + 0.01, 48000.0));
          double most = -200.0, at = 0.0;
          for (double t = 0.0; t < 0.2; t += 0.004)
              if (const double l = db (a, t, t + 0.01, 48000.0) - steady; l > most) { most = l; at = t; }
          check (most < 1.0, "FX-07: apagar el unico efecto de un bus no da un golpe de volumen", "sube " + juce::String (most, 1) + " dB a los " + juce::String (at * 1000.0, 0) + " ms; con el efecto, como mucho " + juce::String (steady, 1) + " dB; sin el, " + juce::String (dry, 1));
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
          // (8 s do not fit in its memory of 5.9: half of it, which keeps to the beat)
          check (std::abs (at - 4.0) < 0.08, "FX-10: Delay en Sync a «4 comp» (8 s a 120 BPM, no caben) repite a compas, a los 4 s", four < 0 ? names.joinIntoString ("|") : "repite a los " + juce::String (at, 2) + " s (" + juce::String (most, 0) + " dB)");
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
          // (27-12-2026: the row its own list shows as open; it was compared with the number noted before, which no version could pass)
          auto* list = dynamic_cast<juce::ListBox*> (find (browser, [&] (juce::Component& c) { auto* l = dynamic_cast<juce::ListBox*> (&c); return l != nullptr && l->getListBoxModel() != nullptr && l->getListBoxModel()->getNumRows() == (int) browser.sources.size() + 1; }));
          const int now = list != nullptr ? list->getSelectedRow() : -2;
          check (now >= 0 && now < (int) browser.sources.size() && label == nullptr, "EXP-01: al volver a abrir el Explorador no usa una biblioteca que ya no esta",
                 "usa la numero " + juce::String (now) + " (desde 0) de " + juce::String ((int) browser.sources.size()) + (label != nullptr ? "; muestra el nombre ya destruido" : ""));
          // and one that is still there stays open wherever it falls in the list
          const auto c = folder.getChildFile ("biblioteca_c"); c.createDirectory(); sound ("kick").copyFileTo (c.getChildFile ("golpe_c.wav"));
          PresetBar::settingsFile().setValue ("browserFavourites", a.getFullPathName() + "|" + c.getFullPathName());
          browser.setVisible (false); browser.setVisible (true);
          int second = -1; for (int i = 0; i < (int) browser.sources.size(); ++i) if (browser.sources[(size_t) i].folder == c) second = i;
          browser.openSource (second); browser.setVisible (false);
          PresetBar::settingsFile().setValue ("browserFavourites", c.getFullPathName() + "|" + a.getFullPathName());
          browser.setVisible (true); messages (300);
          const int after = list != nullptr ? list->getSelectedRow() : -2;
          check (second >= 0 && after >= 0 && after < (int) browser.sources.size() && browser.sources[(size_t) after].folder == c, "EXP-01: la carpeta abierta sigue siendo la misma si cambia de sitio en la lista",
                 "estaba en la " + juce::String (second) + ", ahora en la " + juce::String (after));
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
          for (int i = 0; i < 12000 && (r.proc.getSample() == nullptr || r.proc.isLoading()); ++i)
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
    { "EXP-03", []
      {
          const auto lib = folder.getChildFile ("disco"), away = folder.getChildFile ("disco_quitado");
          lib.createDirectory();
          for (int i = 0; i < 40; ++i)
              sound (i % 2 ? "kick" : "sine").copyFileTo (lib.getChildFile ("s" + juce::String (i) + ".wav"));
          Catalog::Catalogue cat;
          cat.setCacheFolder (folder.getChildFile ("catalogo"));
          const int index = cat.addLibrary (lib, "disco", false);
          cat.setActive (true);
          const auto analysed = [&] { const auto l = cat.libraries(); return index < (int) l.size() ? l[(size_t) index].analysed : 0; };
          for (int i = 0; i < 2000 && analysed() < 4; ++i) messages (5);
          // the analysis stops (the browser closed), the disk goes, the browser is opened again
          cat.setActive (false);
          bool gone = false;
          for (int i = 0; i < 400 && ! gone; ++i) { gone = lib.moveFileTo (away); if (! gone) messages (10); }
          const int whenGone = analysed();
          cat.setActive (true);
          messages (1500);
          cat.waitUntilDone (20000);
          const int failedAway = (int) cat.failures (index).size();
          bool back = false;
          for (int i = 0; i < 400 && ! back; ++i) { back = away.moveFileTo (lib); if (! back) messages (10); }
          cat.rescan (index);
          messages (500);
          cat.waitUntilDone (60000);
          const int failed = (int) cat.failures (index).size();
          cat.setActive (false);
          if (! gone || ! back)
              check (false, "EXP-03: (la prueba no pudo quitar y devolver la carpeta)", "");
          else
              check (failed == 0, "EXP-03: un disco que se quita y vuelve se analiza al reescanear", "quitado con " + juce::String (whenGone) + " analizados; con error sin el disco " + juce::String (failedAway) + ", con el disco de vuelta y reescaneado " + juce::String (failed) + " de " + juce::String (cat.totalFiles()));
      } },
    { "EXP-07", []
      {
          const auto lib = folder.getChildFile ("preescucha");
          lib.createDirectory();
          for (const char* n : { "golpe_m.wav", "golpe_n.wav", "golpe_o.wav" })
              sound ("sine").copyFileTo (lib.getChildFile (n));
          PresetBar::settingsFile().setValue ("browserFavourites", lib.getFullPathName());
          Rig r;
          SampleBrowser browser (r.proc);
          browser.setBounds (0, 0, 1100, 640);
          browser.setVisible (false);
          browser.setVisible (true);
          browser.catalogueForTests().waitUntilDone (30000);
          browser.filterForTests().text = "golpe";
          browser.applyFiltersForTests();
          messages (300);
          auto* table = dynamic_cast<juce::TableListBox*> (find (browser, [] (juce::Component& c) { return dynamic_cast<juce::TableListBox*> (&c) != nullptr; }));
          const int before = browser.entryCount();
          if (table == nullptr || before != 3)
          {
              check (false, "EXP-07: (la prueba no encuentra la lista)", juce::String (before));
              return;
          }
          table->selectRow (1);
          messages (300);
          r.run (0.2, {});
          const bool heard = r.proc.isPreviewing();
          r.proc.stopPreview();
          r.run (0.5, {});
          const bool stopped = ! r.proc.isPreviewing();
          browser.setVisible (false);
          r.run (0.2, {});
          sound ("kick").copyFileTo (lib.getChildFile ("golpe_a.wav"));
          browser.catalogueForTests().setActive (true);
          browser.catalogueForTests().rescan (0);
          messages (300);
          browser.catalogueForTests().waitUntilDone (30000);
          browser.applyFiltersForTests();
          messages (1500);
          float loud = 0.0f;
          { const auto a = r.run (1.0, {}); loud = a.getMagnitude (0, a.getNumSamples()); }
          browser.catalogueForTests().setActive (false);
          check (heard && stopped && loud < 1.0e-4f, "EXP-07: con el Explorador cerrado, un archivo nuevo en la lista no hace sonar la preescucha",
                 heard && stopped ? "filas " + juce::String (before) + " -> " + juce::String (browser.entryCount()) + ", suena a " + juce::String (juce::Decibels::gainToDecibels (loud), 1) + " dB" : juce::String ("(la prueba no oyo la preescucha normal)"));
      } },
    { "EXP-08", []
      {
          // two programs with Reanima open: each read the file of tags once, when it started
          const auto file = folder.getChildFile ("Etiquetas.xml");
          Tags::UserTags live, other;
          live.setFileForTests (file);
          other.setFileForTests (file);
          Catalog::Entry a, b;
          a.path = "C:/a.wav"; a.print = 1;
          b.path = "C:/b.wav"; b.print = 2;
          other.set (a, Tags::find ("kick"), true, {});
          live.set (b, Tags::find ("snare"), true, {});
          Tags::UserTags later;
          later.setFileForTests (file);
          check (later.edited (a) && later.edited (b), "EXP-08: dos programas con Reanima no se borran las etiquetas puestas a mano",
                 juce::String (later.edited (a) ? "" : "la etiqueta del primero se ha perdido ") + (later.edited (b) ? "" : "la del segundo se ha perdido"));
          // and a file that cannot be read (cut short) is not written over
          file.replaceWithText (file.loadFileAsString().substring (0, 60));
          Tags::UserTags cut;
          cut.setFileForTests (file);
          cut.set (a, Tags::find ("clap"), true, {});
          const auto kept = folder.findChildFiles (juce::File::findFiles, false, "Etiquetas*").size();
          Tags::UserTags after;
          after.setFileForTests (file);
          check (after.edited (b) || kept > 1, "EXP-08: un archivo de etiquetas danado no se pierde al escribir otra", "la etiqueta que tenia ya no esta y no queda copia");
      } },
    { "EST-08", []
      {
          for (const char* name : { "Barrido de textura", "Cristales en suspensión" })
          {
              Rig r;
              r.proc.loadSampleNow (sound ("saw"));
              r.wait();
              const int k = preset (name);
              if (k < 0) { check (false, "EST-08: (no esta el preset)", u8 (name)); continue; }
              float asked = -1.0f;
              for (const auto& v : Factory::presets()[(size_t) k].values)
                  if (v.param == P::GrainDensity) asked = v.value;
              r.proc.applyFactoryPreset (k);
              r.wait();
              const auto a = r.run (4.0, { { 0.0, on (1, 60) } });
              int silent = 0, all = 0;
              const double level = db (a, 1.0, 4.0, 48000.0);
              for (double t = 1.0; t < 3.99; t += 0.01, ++all)
                  silent += db (a, t, t + 0.01, 48000.0) < level - 30.0 ? 1 : 0;
              check (asked >= 2.0f && silent * 100 / all < 30, "EST-08: «" + u8 (name) + "» es una nube de granos, no granos sueltos", "pide densidad " + juce::String (asked, 1) + ", queda en " + juce::String (r.get (P::GrainDensity), 1) + "; en silencio el " + juce::String (silent * 100 / all) + " % del tiempo");
          }
      } },
    { "EST-10", []
      {
          double level[2];
          juce::MemoryBlock state;
          { Rig r; r.proc.loadSampleNow (sound ("pad")); r.wait(); r.sustained(); r.proc.getStateInformation (state); }
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.setNonRealtime (true);
              r.proc.setStateInformation (state.getData(), (int) state.getSize());
              if (k == 1) r.wait();
              Audio out (2, 96000);
              std::atomic<bool> done { false };
              std::thread render ([&]
              {
                  Audio b (4, 128);
                  for (int at = 0; at + 128 <= out.getNumSamples(); at += 128)
                  {
                      Audio v (b.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), 128);
                      v.clear();
                      juce::MidiBuffer m;
                      if (at == 0) m.addEvent (on (1, 60), 0);
                      r.proc.processBlock (v, m);
                      for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, at, v, ch, 0, 128);
                  }
                  done = true;
              });
              while (! done) messages (5);
              render.join();
              level[k] = db (out, 0.0, 2.0, 48000.0);
          }
          check (level[0] > level[1] - 3.0, "EST-10: un export lanzado nada mas abrir el proyecto suena", juce::String (level[0], 1) + " dB; esperando a que cargue " + juce::String (level[1], 1) + " dB");
      } },
    { "EST-24", []
      {
          size_t size[3];
          const double rates[] = { 88200.0, 88201.0, 705600.0 };
          for (int k = 0; k < 3; ++k)
          {
              Audio tone (2, 60000);
              for (int i = 0; i < 60000; ++i) for (int ch = 0; ch < 2; ++ch) tone.setSample (ch, i, 0.4f * std::sin ((float) i * 0.05f));
              const auto f = folder.getChildFile ("raro_" + juce::String ((int) rates[k]) + ".wav");
              f.deleteFile();
              juce::WavAudioFormat wav;
              if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (new juce::FileOutputStream (f), rates[k], 2, 24, {}, 0)))
                  w->writeFromAudioSampleBuffer (tone, 0, 60000);
              Rig r;
              r.proc.loadSampleNow (f);
              r.wait();
              juce::MemoryBlock state;
              r.proc.getStateInformation (state);
              size[k] = state.getSize();
          }
          check (size[1] > size[0] / 2 && size[2] > size[0] / 2, "EST-24: el sample se guarda dentro del proyecto con cualquier frecuencia", "proyecto de " + juce::String ((int) size[0]) + " bytes a 88200 Hz, " + juce::String ((int) size[1]) + " a 88201, " + juce::String ((int) size[2]) + " a 705600");
      } },
    { "EST-27", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("saw"));
          r.wait();
          r.set (P::KeySource, 0.0f); r.set (P::KeyRoot, 0.0f); r.set (P::KeyScale, 0.0f);
          const float mono = r.get (P::MonoBass);
          r.proc.applyFactoryPreset (preset ("Hirajoshi")); r.wait();
          r.proc.applyFactoryPreset (preset ("Pad de acordes en tu tonalidad")); r.wait();
          const float root = r.get (P::KeyRoot), scale = r.get (P::KeyScale);
          check (root == 0.0f && scale == 0.0f, "EST-27: la tonalidad del usuario sobrevive a probar otro preset", "era Do Mayor; tras «Hirajoshi» y otro preset, tonica " + juce::String ((int) root) + ", escala " + juce::String ((int) scale));
          r.proc.applyFactoryPreset (preset ("808 largo")); r.wait();
          r.proc.applyFactoryPreset (preset ("Pad de acordes en tu tonalidad")); r.wait();
          check (r.get (P::MonoBass) == mono, "EST-27: «Graves mono» de un preset no se queda en el siguiente", "era " + juce::String (mono, 0) + " Hz, queda en " + juce::String (r.get (P::MonoBass), 0));
      } },
    { "MOT2-09", []
      {
          // Play con el host: the host jumps back to a place that is not a whole turn of the loop
          struct Head : juce::AudioPlayHead
          {
              double ppq = 0.0;
              juce::Optional<PositionInfo> getPosition() const override
              {
                  PositionInfo p;
                  p.setBpm (120.0); p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 }); p.setPpqPosition (ppq);
                  p.setTimeInSamples ((juce::int64) (ppq * 24000.0)); p.setIsPlaying (true);
                  return p;
              }
          };
          double worst[2];
          for (int k = 0; k < 2; ++k)
          {
              Head head;
              Rig r;
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.set (P::PlayMode, (float) P::PlayLoop);
              r.set (P::LoopWarp, 0.0f);
              r.set (P::LoopPlay, 1.0f);
              r.proc.setPlayHead (&head);
              Audio out (2, 128 * 1500);
              Audio b (4, 128);
              for (int i = 0; i < 1500; ++i)
              {
                  if (k == 0 && i == 800) head.ppq -= 1.37;         // (away from the turns of the sample itself, whose end does not meet its start)
                  Audio v (b.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), 128);
                  v.clear();
                  juce::MidiBuffer m;
                  if (i == 4) m.addEvent (on (1, 60), 0);
                  r.proc.processBlock (v, m);
                  for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, i * 128, v, ch, 0, 128);
                  if (i % 32 == 0) r.proc.serviceMessageThread();
                  head.ppq += 128.0 / 24000.0;
              }
              const double at = 800 * 128 / 48000.0;
              worst[k] = corner (out, at - 0.02, at + 0.02, 48000.0) / std::max (1.0e-9, corner (out, at - 0.2, at - 0.05, 48000.0));
              if (std::getenv ("VOLCAR") != nullptr)
              {
                  const auto d = r.proc.getSample();
                  std::printf ("sample %d a %.0f, tempo %.4f, curva normal %.3g, en el salto %.3g\n", d->audio.getNumSamples(), d->sampleRate, d->loopInfo.bpm, corner (out, at - 0.2, at - 0.05, 48000.0), corner (out, at - 0.02, at + 0.02, 48000.0));
                  if (auto w = writerFor (*std::make_unique<juce::WavAudioFormat>(), juce::File (juce::String (std::getenv ("VOLCAR"))).getChildFile (k == 0 ? "salto_si.wav" : "salto_no.wav"), 48000.0, 2, 32)) w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
              }
              if (k == 0 && db (out, at - 0.2, at, 48000.0) < -60.0) { check (false, "MOT2-09: (la prueba no suena)", ""); return; }
              r.proc.setPlayHead (nullptr);
          }
          check (worst[0] < 4.0, "MOT2-09: Play con el host: un salto del transporte no da un chasquido", times (worst[0]) + " la curva normal; sin salto " + times (worst[1]));
      } },
    { "FX-05", []
      {
          double hiss[2];
          for (int k = 0; k < 2; ++k)
          {
              const int block = k == 0 ? 1024 : 32;
              Rig r (48000.0, block);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              fx (r, 0, Fx::Utility, { { 0, -24.0f } }, 1.0f);
              r.run (0.5, { { 0.0, on (1, 60) } });
              const auto& spec = Fx::spec (Fx::Utility).params[0];
              Audio out (2, 48000);
              Audio b (4, block);
              for (int at = 0; at + block <= 48000; at += block)
              {
                  r.set (P::fxParam (0, 0), Fx::toNorm (spec, -24.0f + 24.0f * (float) at / 48000.0f));
                  Audio v (b.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), block);
                  v.clear();
                  juce::MidiBuffer m;
                  r.proc.processBlock (v, m);
                  for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, at, v, ch, 0, block);
              }
              hiss[k] = band (out, 3000.0, 12000.0, 48000.0, 0.1, 0.95) - band (out, 60.0, 1500.0, 48000.0, 0.1, 0.95);
          }
          check (hiss[0] < hiss[1] + 6.0, "FX-05: automatizar un mando de un efecto no deja ruido de escalones", "ruido de 3 a 12 kHz " + juce::String (hiss[0], 0) + " dB bajo el sonido con buffer de 1024, " + juce::String (hiss[1], 0) + " con 32");
      } },
    { "FX-06", []
      {
          struct Case { const char* what; int first, then; };
          for (const Case& c : { Case { "poner Utility a +12 dB", Fx::Empty, Fx::Utility }, Case { "poner un Delay", Fx::Empty, Fx::Delay }, Case { "quitar un Reverb", Fx::Reverb, Fx::Empty }, Case { "poner Phase Distortion", Fx::Empty, Fx::PhaseDist } })
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              fx (r, 1, Fx::EQ, {}, 1.0f);
              if (c.first != Fx::Empty) fx (r, 0, c.first, {}, 1.0f);
              r.run (0.5, { { 0.0, on (1, 60) } });
              const auto before = r.run (0.3, {});
              if (c.then == Fx::Utility) r.set (P::fxParam (0, 0), Fx::toNorm (Fx::spec (Fx::Utility).params[0], 12.0f));
              r.proc.setFxSlotType (0, c.then);
              if (c.then == Fx::Utility) r.set (P::fxParam (0, 0), Fx::toNorm (Fx::spec (Fx::Utility).params[0], 12.0f));
              const auto a = r.run (0.3, {});
              const auto after = r.run (0.3, {});
              const double usual = std::max (corner (before, 0.05, 0.29, 48000.0), corner (after, 0.05, 0.29, 48000.0));
              double low = 0.0;
              for (double t = 0.0; t < 0.1; t += 0.001) low = std::min (low, db (a, t, t + 0.002, 48000.0) - std::min (db (before, 0.05, 0.25, 48000.0), db (after, 0.05, 0.25, 48000.0)));
              check (corner (a, 0.0, 0.1, 48000.0) < 4.0 * usual, juce::String ("FX-06: ") + c.what + " con una nota sonando no da un chasquido", times (corner (a, 0.0, 0.1, 48000.0) / usual) + " la curva normal; el nivel cae " + juce::String (low, 0) + " dB");
          }
      } },
    { "FX-06B", []
      {
          // Every effect put while a note sounds: no edge then, nor in what it repeats of it later (the first echo). Against the note before and the effect well after
          for (int type = 1; type < Fx::NumTypes; ++type)
          {
              if (Fx::isSplitter (type) || type == Fx::Impronta) continue;
              Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained(); fx (r, 1, Fx::EQ, {}, 1.0f);
              r.run (0.5, { { 0.0, on (1, 60) } }); const auto before = r.run (0.3, {});
              r.proc.setFxSlotType (0, type); const auto a = r.run (1.5, {}); const auto after = r.run (0.5, {});
              const double usual = std::max (corner (before, 0.05, 0.29, 48000.0), corner (after, 0.05, 0.49, 48000.0)), most = corner (a, 0.0, 1.49, 48000.0);
              double at = 0.0, worst = 0.0; for (double s = 0.0; s < 1.48; s += 0.005) if (const double c = corner (a, s, s + 0.005, 48000.0); c > worst) { worst = c; at = s; }
              check (most < 4.0 * usual && usual > 1.0e-6, juce::String ("FX-06: poner ") + u8 (Fx::spec (type).name) + " con una nota sonando, sin chasquido ni entonces ni en su primer eco", times (most / usual) + " la curva normal, a los " + juce::String (at * 1000.0, 0) + " ms");
          }
      } },
    { "LOOP-04", []
      {
          // Play con el host with the loop at a tempo of its own (Warp or Tempo del host off, or both): it sounds as the file does, and a jump of the host moves it without a click
          struct Head : juce::AudioPlayHead
          {
              double ppq = 0.0;
              juce::Optional<PositionInfo> getPosition() const override
              { PositionInfo p; p.setBpm (120.0); p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 }); p.setPpqPosition (ppq); p.setTimeInSamples ((juce::int64) (ppq * 24000.0)); p.setIsPlaying (true); return p; }
          };
          const auto file = folder.getChildFile ("sin_costura.wav");       // 500 whole cycles in two seconds: the loop has no seam
          { Audio t (1, 96000); for (int i = 0; i < 96000; ++i) t.setSample (0, i, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 250.0 * i / 48000.0));
            juce::WavAudioFormat wav; if (auto w = writerFor (wav, file, 48000.0, 1, 24)) w->writeFromAudioSampleBuffer (t, 0, 96000); }
          for (const int way : { 0, 1, 2, 3 })                 // Warp off; Tempo del host off; both; and as it is by default, for the measure itself
          {
              Head head; auto r = std::make_unique<Rig>(); r->proc.loadSampleNow (file); r->wait(); r->sustained();
              r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopWarp, way == 0 || way == 2 ? 0.0f : 1.0f); r->set (P::LoopSync, way == 1 || way == 2 ? 0.0f : 1.0f); r->set (P::LoopBpm, way == 3 ? 120.0f : 90.0f); r->set (P::LoopPlay, 1.0f); r->proc.setPlayHead (&head);
              Audio b (4, 128), out (2, 128 * 2400);
              for (int i = 0; i < 2400; ++i)
              {
                  if (i == 1800) head.ppq += 3.377;
                  Audio v (b.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128); v.clear(); juce::MidiBuffer m; if (i == 4) m.addEvent (on (1, 60), 0);
                  r->proc.processBlock (v, m); for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, i * 128, v, ch, 0, 128); if (i % 32 == 0) r->proc.serviceMessageThread(); head.ppq += 128.0 / 24000.0;
              }
              r->proc.setPlayHead (nullptr);
              // what is left of a second of it without its 250 Hz
              const int from = 128 * 900, count = 48000; double sn = 0.0, cs = 0.0, total = 0.0, rest = 0.0;
              for (int i = 0; i < count; ++i) { const double w = juce::MathConstants<double>::twoPi * 250.0 * i / 48000.0, x = out.getSample (0, from + i); sn += x * std::sin (w); cs += x * std::cos (w); total += x * x; }
              sn *= 2.0 / count; cs *= 2.0 / count;
              for (int i = 0; i < count; ++i) { const double w = juce::MathConstants<double>::twoPi * 250.0 * i / 48000.0; rest += juce::square (out.getSample (0, from + i) - sn * std::sin (w) - cs * std::cos (w)); }
              const double left = 10.0 * std::log10 ((rest + 1.0e-20) / (total + 1.0e-20)), at = 1800 * 128 / 48000.0, jump = corner (out, at - 0.01, at + 0.03, 48000.0) / std::max (1.0e-9, corner (out, at - 0.5, at - 0.05, 48000.0));
              check (left < -50.0 && jump < 4.0 && total > 1.0, juce::String ("LOOP-04: Play con el host, ") + (way == 0 ? "Warp apagado" : way == 1 ? "Tempo del host apagado" : way == 2 ? "los dos apagados" : "al tempo del host") + ": sin zumbido, y un salto sin chasquido",
                     "lo que no es la nota, " + juce::String (left, 1) + " dB; el salto, " + times (jump) + " la curva normal");
          }
      } },
    { "FX-09", []
      {
          struct Case { const char* what; int type; std::vector<std::pair<int, float>> values; };
          for (const Case& c : { Case { "Filtro (Highpass a 20 Hz, OSR)", Fx::Filter, { { 0, 1.0f }, { 1, 0.0f }, { 2, 1.0f }, { 3, 20.0f }, { 4, 0.0f } } }, Case { "Distorsion en Downsample con Drive 0", Fx::Distortion, { { 0, 8.0f }, { 1, 0.0f } } } })
          {
              Audio out[2];
              for (int k = 0; k < 2; ++k)
              {
                  Rig r;
                  r.proc.loadSampleNow (sound ("noise"));
                  r.wait();
                  fx (r, 0, c.type, c.values, k == 0 ? 0.5f : 1.0f);
                  r.run (0.2, {});
                  out[k] = r.run (1.1, { { 0.0, on (1, 60) } });
              }
              double worst = 0.0, at = 0.0;
              for (double f = 200.0; f < 16000.0; f *= 1.03)
                  if (const double d = band (out[0], f, f * 1.06, 48000.0) - band (out[1], f, f * 1.06, 48000.0); d < worst) { worst = d; at = f; }
              check (worst > -4.0, juce::String ("FX-09: ") + c.what + " con Mix al 50 % no cancela frecuencias", "pierde " + juce::String (-worst, 1) + " dB en " + juce::String (at, 0) + " Hz");
          }
      } },
    { "FX-12", []
      {
          double t60[2];
          for (int k = 0; k < 2; ++k)
          {
              const double rate = k == 0 ? 48000.0 : 96000.0;
              Rig r (rate, 256);
              r.proc.loadSampleNow (sound ("kick"));
              r.wait();
              fx (r, 0, Fx::Reverb, { { 0, 1.0f }, { 6, 20000.0f } }, 1.0f);
              r.run (0.2, {});
              const auto a = r.run (2.5, { { 0.0, on (1, 60) }, { 0.1, off (1, 60) } });
              const double early = band (a, 4500.0, 5500.0, rate, 0.4, 0.9), late = band (a, 4500.0, 5500.0, rate, 1.1, 1.6);
              t60[k] = 60.0 * 0.7 / std::max (0.1, early - late);
          }
          check (std::abs (t60[1] / t60[0] - 1.0) < 0.15, "FX-12: el Reverb suena igual de brillante a 48 y a 96 kHz", "a 5 kHz tarda en apagarse " + juce::String (t60[0], 2) + " s a 48 kHz y " + juce::String (t60[1], 2) + " s a 96");
      } },
    { "SEQ-05", []
      {
          // Two steps on the same note: the second is a quarter of a step long. Its end must not depend on the gate of the first.
          double lasts[2] {};
          for (int k = 0; k < 2; ++k)
          {
              StepSeq::Player player;
              player.prepare (48000.0);
              StepSeq::Settings q;
              q.on = true; q.seq = true; q.sync = false; q.freeBpm = 120.0; q.stepBeats = 0.25;
              StepSeq::Pattern pat;
              pat.value[(size_t) StepSeq::On].fill (0.0f);
              pat.value[(size_t) StepSeq::On][0] = pat.value[(size_t) StepSeq::On][1] = 1.0f;
              pat.value[(size_t) StepSeq::Gate][0] = k == 0 ? 2.0f : 0.9f;
              pat.value[(size_t) StepSeq::Gate][1] = 0.25f;
              juce::MidiBuffer in, out;
              in.addEvent (Midi::noteOn (1, 60, (juce::uint8) 100), 0);
              double second = -1.0, end = -1.0;
              int starts = 0;
              for (int b = 0; b < 300; ++b)
              {
                  player.process (in, out, 64, q, pat, false, -1.0, 120.0);
                  in.clear();
                  for (const auto m : out)
                  {
                      const double at = b * 64 + m.samplePosition;
                      if (m.getMessage().isNoteOn() && ++starts == 2) second = at;
                      if (m.getMessage().isNoteOff() && second >= 0.0 && at > second) end = at;       // the last end is the one that rules
                  }
              }
              lasts[k] = (end - second) / 6000.0;
          }
          check (std::abs (lasts[0] - lasts[1]) < 0.05, "SEQ-05: una nota corta tras otra ligada dura lo que dice su paso",
                 "dura " + juce::String (lasts[0], 2) + " pasos; con el paso anterior sin ligar " + juce::String (lasts[1], 2) + " (pide 0,25)");
      } },
    { "SEQ-06", []
      {
          int left[2] {}, starts[2] {};
          const int blocks[] = { 65536, 512 };
          for (int k = 0; k < 2; ++k)
          {
              StepSeq::Player player;
              player.prepare (48000.0);
              StepSeq::Settings q;
              q.on = true; q.seq = true; q.chord = true; q.sync = false; q.freeBpm = 120.0; q.stepBeats = 0.125;
              StepSeq::Pattern pat;
              pat.value[(size_t) StepSeq::Ratchet].fill (4.0f);
              juce::MidiBuffer in, out;
              for (const int n : { 60, 64, 67, 71 }) in.addEvent (Midi::noteOn (1, n, (juce::uint8) 100), 0);
              std::array<int, 128> down {};
              const int total = 65536 * 4;
              for (int done = 0; done < total * 2; done += blocks[k])
              {
                  if (done == total) for (const int n : { 60, 64, 67, 71 }) in.addEvent (Midi::noteOff (1, n), 0);
                  player.process (in, out, blocks[k], q, pat, false, -1.0, 120.0);
                  in.clear();
                  for (const auto m : out)
                  {
                      const auto e = m.getMessage();
                      if (e.isNoteOn()) { ++down[(size_t) e.getNoteNumber()]; ++starts[k]; }
                      if (e.isNoteOff()) down[(size_t) e.getNoteNumber()] = 0;
                  }
              }
              for (const int d : down) left[k] += d > 0 ? 1 : 0;
          }
          check (left[0] == 0 && std::abs (starts[0] - starts[1]) <= 4, "SEQ-06: exportar en bloques de 65536 toca lo mismo que en bloques pequenos",
                 juce::String (starts[0]) + " notas y " + juce::String (left[0]) + " colgadas; en bloques de 512, " + juce::String (starts[1]) + " y " + juce::String (left[1]));
      } },
    { "SEQ-15", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          r.sustained();
          r.set (P::ChdOn, 1.0f); r.set (P::ArpOn, 1.0f); r.set (P::ArpMode, 1.0f); r.set (P::ArpSync, 1.0f);
          r.run (0.1, {});
          r.run (0.2, { { 0.05, on (1, 60) } });
          std::set<int> heard, written;
          for (int i = 0; i < 200; ++i)
          {
              r.run (0.01, {});
              const auto k = r.proc.panelKeys();
              for (int n = 0; n < 128; ++n) if ((k.playing[(size_t) (n / 64)] >> (n % 64)) & 1u) heard.insert (n);
          }
          const auto file = r.proc.writeSeqMidi (1);
          juce::MidiFile mf;
          juce::FileInputStream stream (file);
          if (stream.openedOk() && mf.readFrom (stream) && mf.getNumTracks() > 0)
              for (const auto* e : *mf.getTrack (0)) if (e->message.isNoteOn()) written.insert (e->message.getNoteNumber());
          const auto list = [] (const std::set<int>& x) { juce::StringArray a; for (const int n : x) a.add (juce::String (n)); return a.joinIntoString (" "); };
          check (heard == written && ! heard.empty(), "SEQ-15: arrastrar MIDI escribe las notas que se oyen", "se oyen " + list (heard) + "; el clip tiene " + list (written));
      } },
    { "MOT1-04", []
      {
          double jump[2], change[2];
          bool ran = true;
          juce::String about;
          // a tone of a third of a second: Grano can go over its length
          const auto brief = folder.getChildFile ("breve.wav");
          {
              Audio t (1, 14400);
              for (int i = 0; i < 14400; ++i)
                  t.setSample (0, i, 0.5f * (float) (std::sin (i * 2.0 * juce::MathConstants<double>::pi * 330.0 / 48000.0) * std::min (1.0, i / 480.0) * std::min (1.0, (14400 - i) / 2400.0)));
              brief.deleteFile();
              std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (brief), 48000.0, 1, 24, {}, 0));
              if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, 14400);
          }
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              r.proc.loadSampleNow (brief);
              r.wait();
              r.sustained();
              r.set (P::Engine, (float) P::EngineGranular);
              const auto s = r.proc.getSample();
              const double ms = (s->usableEnd - s->onset) / s->sampleRate * 1000.0;
              about = "el sample dura " + juce::String (ms, 0) + " ms";
              ran = ran && ms * 1.25 < 1000.0;
              const float below = (float) juce::jlimit (10.0, 1000.0, ms * 0.8), above = (float) juce::jlimit (10.0, 1000.0, ms * 1.25);
              r.set (P::GrainMs, below);
              r.proc.serviceMessageThread();
              r.run (0.2, {});
              r.run (1.0, { { 0.05, on (1, 60) } });
              const auto before = r.run (0.5, {});
              r.set (P::GrainMs, k == 0 ? above : below * 0.8f);          // the control: Grano moved as much, without crossing it
              const auto after = r.run (0.5, {});
              jump[k] = corner (after, 0.0, 0.03, 48000.0) / std::max (1.0e-9, corner (before, 0.0, 0.5, 48000.0));
              change[k] = db (after, 0.1, 0.5, 48000.0) - db (before, 0.1, 0.5, 48000.0);
          }
          check (ran && jump[0] < 3.0 * std::max (1.0, jump[1]) && std::abs (change[0]) < 3.0 + std::abs (change[1]), "MOT1-04: mover Grano no cambia de motor la nota que suena",
                 about + "; al cruzarlo, chasquido " + times (jump[0]) + " y nivel " + juce::String (change[0], 1) + " dB; sin cruzarlo " + times (jump[1]) + " y " + juce::String (change[1], 1) + " dB");
      } },
    { "MOT1-06", []
      {
          for (const int engine : { (int) P::EngineRebuild, (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineHybrid })
          {
              juce::String detail;
              double rough[2][3];             // Tonos and Re-Pitch (the control: no grains), at +24, +36 and +48
              float root = 0.0f;
              for (int warp = 0; warp < 2; ++warp)
                  for (int k = 0; k < 3; ++k)
                  {
                      Rig r;
                      r.proc.loadSampleNow (sound ("saw"));
                      r.wait();
                      r.sustained();
                      r.set (P::Engine, (float) engine);
                      r.set (P::WarpMode, warp == 0 ? 1.0f : 0.0f);
                      root = r.proc.getSample()->rootMidi;
                      const int st = 24 + 12 * k, key = juce::roundToInt (root);
                      r.set (P::Transpose, (float) st);
                      r.proc.serviceMessageThread();
                      r.wait();
                      r.run (0.2, {});
                      const auto a = r.run (2.0, { { 0.05, on (1, key) } });
                      const double f0 = 440.0 * std::exp2 ((key - 69 + st) / 12.0);
                      rough[warp][k] = band (a, 40.0, f0 * 0.8, 48000.0, 0.5) - band (a, f0 * 0.9, f0 * 1.1, 48000.0, 0.5);
                  }
              detail << "nota del sample " << juce::String (root, 2) << "; bajo la nota, a +24/+36/+48: Tonos " << juce::String (rough[0][0], 1) << " / " << juce::String (rough[0][1], 1) << " / " << juce::String (rough[0][2], 1)
                     << " dB; Re-Pitch " << juce::String (rough[1][0], 1) << " / " << juce::String (rough[1][1], 1) << " / " << juce::String (rough[1][2], 1) << " dB";
              check (rough[0][2] - rough[0][0] < rough[1][2] - rough[1][0] + 6.0, juce::String ("MOT1-06: motor ") + juce::String::charToString ("ABCDEF"[engine]) + " con Warp Tonos a +48 semitonos: sin aspereza bajo la nota", detail);
          }
      } },
    { "MOT1-06A", []
      {
          // Engine A, Warp Tonos: how much there is under the note as it goes up (Re-Pitch: no grains)
          juce::String detail;
          for (int st = 24; st <= 48; st += 4)
          {
              double under[2], note[2];
              for (int warp = 0; warp < 2; ++warp)
              {
                  Rig r;
                  r.proc.loadSampleNow (sound ("saw"));
                  r.wait();
                  r.sustained();
                  r.set (P::WarpMode, warp == 0 ? 1.0f : 0.0f);
                  r.set (P::Transpose, (float) st);
                  const int key = juce::roundToInt (r.proc.getSample()->rootMidi);
                  r.proc.serviceMessageThread();
                  r.wait();
                  r.run (0.2, {});
                  const auto a = r.run (2.0, { { 0.05, on (1, key) } });
                  if (const auto to = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_SALIDA", {}); to.isNotEmpty())
                  {
                      const auto f = juce::File (to).getChildFile ("mot106a_" + juce::String (st) + (warp == 0 ? "_tonos.wav" : "_repitch.wav"));
                      f.deleteFile();
                      std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 48000.0, 2, 24, {}, 0));
                      if (w != nullptr) w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
                  }
                  const double f0 = 440.0 * std::exp2 ((key - 69 + st) / 12.0);
                  under[warp] = band (a, 40.0, f0 * 0.8, 48000.0, 0.5);
                  note[warp] = band (a, f0 * 0.9, f0 * 1.1, 48000.0, 0.5);
              }
              detail << "+" << st << ": Tonos nota " << juce::String (note[0], 0) << " bajo ella " << juce::String (under[0], 0) << ", Re-Pitch " << juce::String (note[1], 0) << " y " << juce::String (under[1], 0) << "; ";
          }
          check (true, "MOT1-06A: medida del motor A con Warp Tonos", detail);
      } },
    { "FX-04", []
      {
          struct Case { const char* what; int type; std::vector<std::pair<int, float>> values; };
          for (const Case& c : { Case { "vacio", Fx::Empty, {} }, Case { "Phase Distortion", Fx::PhaseDist, {} }, Case { "Distorsion", Fx::Distortion, { { 1, 0.05f } } },
                                 Case { "Filtro OSR", Fx::Filter, { { 0, 1.0f } } }, Case { "EQ", Fx::EQ, {} }, Case { "Compresor", Fx::Compressor, {} }, Case { "Utility", Fx::Utility, {} } })
          {
              Audio out[2];
              int told = 0;
              for (int k = 0; k < 2; ++k)
              {
                  Rig r;
                  r.proc.loadSampleNow (sound ("noise"));
                  r.wait();
                  if (k == 1) fx (r, 0, c.type, c.values, 1.0f);
                  r.run (0.2, {});
                  out[k] = r.run (0.8, { { 0.0, on (1, 60) } });
                  told = k == 1 ? r.proc.getLatencySamples() : told;
              }
              double most = 0.0;
              int lag = 0;
              for (int d = -64; d <= 1024; ++d)
              {
                  double sum = 0.0;
                  for (int i = 9600; i < 24000; ++i) sum += (double) out[0].getSample (0, i) * out[1].getSample (0, i + d);
                  if (std::abs (sum) > most) { most = std::abs (sum); lag = d; }
              }
              // (under a millisecond nobody hears it: Phase Distortion needs that much to bend its phase both ways, and Distorsion's filters turn it 0.1 ms, a limit accepted on 28-12-2026)
              check (std::abs (lag) < 48, juce::String ("FX-04: ") + c.what + " no retrasa la senal ni un milisegundo sin decirlo al programa",
                     "retraso medido " + juce::String (lag) + " muestras (" + juce::String (lag / 48.0, 2) + " ms); declarado en total " + juce::String (told));
          }
      } },
    { "FX-13", []
      {
          // Frenado over a step of 4 beats at 90 BPM (2.67 s): the pitch may only fall inside the step
          for (const double bpm : { 90.0, 140.0 })
          {
              Rig r;
              r.tempo.bpm = bpm;
              r.proc.setPlayHead (&r.tempo);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              auto pat = r.proc.stepFxPattern();
              pat.lane[0].target = StepFx::TapeStop;
              pat.lane[0].length = 1;
              for (int k = 0; k < StepFx::numRates; ++k) if (StepFx::rateBeats (k) == 4.0) pat.lane[0].rate = k;
              pat.lane[0].value.fill (1.0f);
              r.proc.setStepFxPattern (pat);
              r.set (P::StepFxOn, 1.0f);
              r.set (P::StepFxStart, 1.0f);           // each note: the step starts with the key
              r.proc.serviceMessageThread();
              r.run (0.3, {});
              const auto a = r.run (240.0 / bpm - 0.05, { { 0.0, on (1, 60) } });
              // crossings by zero in stretches of 0.1 s
              double lowest = 1.0e9, back = 0.0, at = 0.0;
              for (int from = 9600; from + 4800 <= a.getNumSamples(); from += 1200)
              {
                  int n = 0;
                  for (int i = from + 1; i < from + 4800; ++i) n += (a.getSample (0, i) >= 0.0f) != (a.getSample (0, i - 1) >= 0.0f) ? 1 : 0;
                  const double hz = n * 5.0;
                  if (db (a, from / 48000.0, from / 48000.0 + 0.1, 48000.0) < -70.0) continue;
                  if (hz < lowest) lowest = hz;
                  else if (hz - lowest > back) { back = hz - lowest; at = from / 48000.0; }
              }
              check (back < 40.0, "FX-13: Frenado en un compas a " + juce::String (bpm, 0) + " BPM frena sin volver a empezar",
                     "baja hasta " + juce::String (lowest, 0) + " Hz y vuelve a subir " + juce::String (back, 0) + " Hz a los " + juce::String (at, 2) + " s de " + juce::String (240.0 / bpm, 2));
          }
      } },
    { "FX-13R", []
      {
          // Repetidor over a step of 4 beats: a short note, whose first slice must go on to the end of the step
          juce::String detail;
          double drop[2];
          for (int k = 0; k < 2; ++k)
          {
              const double bpm = k == 0 ? 90.0 : 140.0, step = 240.0 / bpm;         // 2.67 s, and 1.71 s (the control)
              Rig r;
              r.tempo.bpm = bpm;
              r.proc.setPlayHead (&r.tempo);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              auto pat = r.proc.stepFxPattern();
              pat.lane[0].target = StepFx::Repeat;
              pat.lane[0].length = 1;
              for (int n = 0; n < StepFx::numRates; ++n) if (StepFx::rateBeats (n) == 4.0) pat.lane[0].rate = n;
              pat.lane[0].value.fill (1.0f);
              r.proc.setStepFxPattern (pat);
              r.set (P::StepFxOn, 1.0f);
              r.set (P::StepFxStart, 1.0f);
              r.proc.serviceMessageThread();
              r.run (0.3, {});
              const auto a = r.run (step - 0.02, { { 0.0, on (1, 60) }, { 0.3, off (1, 60) } });
              const double early = db (a, step * 0.5, step * 0.7, 48000.0), late = db (a, step * 0.85, step * 0.98, 48000.0);
              drop[k] = late - early;
              detail << juce::String (bpm, 0) << " BPM: a mitad del paso " << juce::String (early, 1) << " dB, al final " << juce::String (late, 1) << " dB; ";
          }
          check (drop[0] > -6.0 && drop[1] > -6.0, "FX-13: Repetidor repite el mismo trozo hasta el final de un paso de un compas", detail);
      } },
    { "FX-14", []
      {
          double heard[2];
          for (int k = 0; k < 2; ++k)           // 0: the lane goes to another effect and comes back; 1: it stays (the control)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("saw"));
              r.wait();
              r.sustained();
              auto pat = r.proc.stepFxPattern();
              pat.lane[0].target = StepFx::DelaySend;
              pat.lane[0].value.fill (1.0f);
              r.proc.setStepFxPattern (pat);
              r.set (P::StepFxOn, 1.0f);
              r.proc.serviceMessageThread();
              r.run (0.3, {});
              r.run (1.0, { { 0.0, on (1, 60) }, { 0.95, off (1, 60) } });
              auto other = pat;
              if (k == 0) { other.lane[0].target = StepFx::LowPass; other.lane[0].value.fill (1.0f); r.proc.setStepFxPattern (other); }
              r.run (15.0, {});
              r.proc.setStepFxPattern (pat);
              heard[k] = -200.0;
              for (int i = 0; i < 8; ++i) heard[k] = std::max (heard[k], db (r.run (0.25, {}), 0.0, 0.25, 48000.0));
          }
          check (heard[0] < -70.0, "FX-14: al volver a Delay en STEP FX tras 15 s de silencio no suenan ecos viejos",
                 "suena a " + juce::String (heard[0], 1) + " dB; sin haber cambiado de efecto " + juce::String (heard[1], 1) + " dB");
      } },
    { "FX-15", []
      {
          // A high note through each distortion at 44.1 kHz: what comes back folded, against the note
          double folded[2];
          juce::String detail;
          for (int k = 0; k < 2; ++k)
          {
              Rig r (44100.0, 128);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              const int key = juce::roundToInt (r.proc.getSample()->rootMidi);
              const int st = 111 - key;                               // D#8, 4978 Hz
              r.set (P::Transpose, (float) std::min (48, st));
              const double f0 = 440.0 * std::exp2 ((111 - 69) / 12.0);
              if (k == 0)
              {
                  auto pat = r.proc.stepFxPattern();
                  pat.lane[0].target = StepFx::Drive;
                  pat.lane[0].value.fill (1.0f);
                  r.proc.setStepFxPattern (pat);
                  r.set (P::StepFxOn, 1.0f);
              }
              else
                  fx (r, 0, Fx::Distortion, { { 0, 1.0f }, { 1, 0.6f } }, 1.0f);
              r.proc.serviceMessageThread();
              r.wait();
              r.run (0.3, {});
              const auto a = r.run (2.0, { { 0.0, on (1, key + st - std::min (48, st)) } });
              const double note = band (a, f0 * 0.97, f0 * 1.03, 44100.0, 0.5);
              folded[k] = -200.0;
              for (const int n : { 5, 7, 9, 11 })
              {
                  double f = std::fmod (n * f0, 44100.0);
                  if (f > 22050.0) f = 44100.0 - f;
                  folded[k] = std::max (folded[k], band (a, f - 60.0, f + 60.0, 44100.0, 0.5) - note);
              }
              detail << (k == 0 ? "STEP FX " : "; el efecto Distorsion de FX ") << juce::String (folded[k], 1) << " dB (la nota a " << juce::String (note, 1) << ")";
          }
          check (folded[0] < -40.0, "FX-15: la Distorsion de STEP FX no dobla armonicos dentro de lo que se oye", detail);
      } },
    { "ANA-06", []
      {
          const auto lengthy = folder.getChildFile ("largo.wav");
          {
              const int n = 48000 * 60;
              Audio t (1, n);
              for (int i = 0; i < n; ++i) t.setSample (0, i, 0.4f * (float) std::sin (i * 2.0 * juce::MathConstants<double>::pi * 55.0 / 48000.0));
              lengthy.deleteFile();
              std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (lengthy), 48000.0, 1, 24, {}, 0));
              if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, n);
          }
          double took[2];
          for (int k = 0; k < 2; ++k)
          {
              Rig r;
              if (k == 0)
              {
                  r.proc.loadSample (lengthy);
                  for (int i = 0; i < 30; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
              }
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSample (sound ("pluck"));
              while (juce::Time::getMillisecondCounterHiRes() - t0 < 180000.0)
              {
                  r.proc.serviceMessageThread();
                  if (const auto s = r.proc.getSample(); s != nullptr && s->name.containsIgnoreCase ("pluck") && ! r.proc.isLoading()) break;
                  juce::Thread::sleep (5);
              }
              took[k] = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
          }
          check (took[0] < took[1] * 2.0 + 1.0, "ANA-06: un sample nuevo no espera a que acabe el analisis del anterior", "tarda " + juce::String (took[0], 1) + " s tras uno de 60 s; solo, " + juce::String (took[1], 1) + " s");
      } },
    { "ANA-08", []
      {
          // the bow alone: the note with Mecanismo less the note without it, against the note. Attack curved, straight, and a sample that begins in silence.
          const auto quietStart = folder.getChildFile ("empieza_en_silencio.wav");
          {
              Audio t (1, 96000);
              t.clear();
              for (int i = 14400; i < 96000; ++i) t.setSample (0, i, 0.4f * (float) std::sin ((i - 14400) * 2.0 * juce::MathConstants<double>::pi * 220.0 / 48000.0));
              quietStart.deleteFile();
              std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (quietStart), 48000.0, 1, 24, {}, 0));
              if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, 96000);
          }
          struct Case { const char* what; bool quiet; float attack, curve; bool synth; };
          for (const Case& c : { Case { "Ataque 4 s con Curva 1", false, 4000.0f, 1.0f, true }, Case { "Ataque 4 s con Curva 5", false, 4000.0f, 5.0f, true }, Case { "sample con 0,3 s de silencio e Inicio a 0", true, 1.0f, 1.0f, false } })
          {
              Audio out[2];
              for (int m = 0; m < 2; ++m)
              {
                  Rig r;
                  r.proc.loadSampleNow (c.quiet ? quietStart : sound ("saw"));
                  r.wait();
                  r.sustained();
                  r.set (P::Engine, (float) (c.quiet ? P::EngineRebuild : P::EngineResynth));
                  if (c.synth) r.set (P::EnvMode, (float) P::EnvSynth);
                  r.set (P::AmpA, c.attack);
                  r.set (P::AmpCurve, c.curve);
                  if (c.quiet) r.set (P::StartPos, 0.0f);
                  r.set (P::MechType, 2.0f);
                  r.set (P::MechOn, m == 0 ? 1.0f : 0.0f);
                  r.set (P::MechDown, 6.0f);
                  r.set (P::RelNoise, 1.0f);
                  r.proc.serviceMessageThread();
                  r.wait();
                  r.run (0.2, {});
                  out[m] = r.run (6.0, { { 0.0, on (1, 60) } });
              }
              Audio d (out[0]);
              for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, out[1], ch, 0, d.getNumSamples(), -1.0f);
              const double from = c.quiet ? 0.6 : 4.2, to = c.quiet ? 1.2 : 5.8;
              const double bow = db (d, from, to, 48000.0), note = db (out[1], from, to, 48000.0);
              check (bow > note - 40.0, juce::String ("ANA-08: el arco suena con ") + c.what, "arco " + juce::String (bow, 1) + " dB, nota " + juce::String (note, 1) + " dB; a los 50 ms la nota esta a " + juce::String (db (out[1], 0.04, 0.06, 48000.0), 1) + ", en los 3 primeros ms a " + juce::String (db (out[1], 0.0, 0.003, 48000.0), 1));
          }
      } },
    { "EXP-04", []
      {
          // EXP-04 and EXP-05: what a search, and the look-up of the hundred files shown, cost the thread of the windows
          double search[2], look[2];
          const int sizes[] = { 2000, 16000 };
          for (int k = 0; k < 2; ++k)
          {
              const auto lib = folder.getChildFile ("grande_" + juce::String (sizes[k]));
              lib.createDirectory();
              juce::MemoryBlock data;
              sound ("tiny").loadFileAsData (data);
              for (int i = 0; i < sizes[k]; ++i)
              {
                  const auto sub = lib.getChildFile ("pack_" + juce::String (i / 200));
                  if (i % 200 == 0) sub.createDirectory();
                  sub.getChildFile ("Kick 120 Am sintetico " + juce::String (i) + ".wav").replaceWithData (data.getData(), data.getSize());
              }
              Catalog::Catalogue c;
              c.setCacheFolder (folder.getChildFile ("cache_" + juce::String (k)));
              c.addLibrary (lib, "grande", false);
              c.setActive (true);
              const auto t0 = juce::Time::getMillisecondCounter();
              while (c.totalFiles() < sizes[k] && juce::Time::getMillisecondCounter() - t0 < 240000u) juce::Thread::sleep (50);
              c.setActive (false);
              juce::Thread::sleep (300);
              Catalog::Filter f;
              f.text = "sintetico";
              auto rows = c.query (f);
              std::vector<double> q, l;
              for (int i = 0; i < 9; ++i)
              {
                  const double a = juce::Time::getMillisecondCounterHiRes();
                  rows = c.query (f);
                  const double b = juce::Time::getMillisecondCounterHiRes();
                  Catalog::Entry e;
                  for (int n = 0; n < 100; ++n) c.find (rows[rows.size() - 1 - (size_t) n].path, e);
                  q.push_back (b - a);
                  l.push_back (juce::Time::getMillisecondCounterHiRes() - b);
              }
              std::sort (q.begin(), q.end()); std::sort (l.begin(), l.end());
              search[k] = q[4]; look[k] = l[4];
              if (c.totalFiles() < sizes[k]) { check (false, "EXP-04: (no ha leido la biblioteca entera)", juce::String (c.totalFiles())); return; }
          }
          // the browser itself, with the whole library being analysed: what each letter typed holds the thread of the windows
          PresetBar::settingsFile().setValue ("browserFavourites", folder.getChildFile ("grande_16000").getFullPathName());
          double held = 0.0, longestOfAll = 0.0, late = 0.0;
          int rowsShown = 0;
          {
              Rig r;
              SampleBrowser browser (r.proc);
              browser.setBounds (0, 0, 1100, 640);
              browser.setVisible (false);
              browser.setVisible (true);
              const auto t0 = juce::Time::getMillisecondCounter();
              while (browser.catalogueForTests().totalFiles() < 16000 && juce::Time::getMillisecondCounter() - t0 < 120000u) messages (50);
              messages (1000);
              std::vector<double> worst;
              auto* box = dynamic_cast<juce::TextEditor*> (find (browser, [] (juce::Component& c) { return dynamic_cast<juce::TextEditor*> (&c) != nullptr; }));
              if (box == nullptr) { check (false, "EXP-04: (la prueba no encuentra el buscador)", {}); return; }
              for (const char* text : { "s", "si", "sin", "sint", "sinte", "sintet", "sinteti", "sintetic", "sintetico" })
              {
                  box->setText (text, juce::dontSendNotification);
                  const double a = juce::Time::getMillisecondCounterHiRes();
                  browser.searchForTests();
                  double longest = juce::Time::getMillisecondCounterHiRes() - a;
                  for (int i = 0; i < 60; ++i)
                  {
                      const double b = juce::Time::getMillisecondCounterHiRes();
                      messages (5);
                      longest = std::max (longest, juce::Time::getMillisecondCounterHiRes() - b - 5.0);
                  }
                  worst.push_back (longest);
              }
              std::sort (worst.begin(), worst.end());
              held = worst[worst.size() / 2];
              longestOfAll = worst.back();
              const auto t1 = juce::Time::getMillisecondCounterHiRes();
              while (browser.entryCount() != 5000 && juce::Time::getMillisecondCounterHiRes() - t1 < 10000.0) messages (5);
              late = juce::Time::getMillisecondCounterHiRes() - t1;
              rowsShown = browser.entryCount();
          }
          check (held < 50.0 && rowsShown == 5000, "EXP-04: buscar no detiene las ventanas mas de 50 ms", "en la ventana del Explorador, por cada letra " + juce::String (held, 1) + " ms (la peor, " + juce::String (longestOfAll, 1) + ") y " + juce::String (rowsShown) + " filas, " + juce::String (300.0 + late, 0) + " ms despues de la ultima letra; una busqueda: " + juce::String (search[0], 1) + " ms con 2000 archivos, " + juce::String (search[1], 1) + " ms con 16000");
          check (look[1] < 50.0, "EXP-05: consultar los 100 archivos a la vista no detiene las ventanas mas de 50 ms", juce::String (look[0], 1) + " ms con 2000 archivos, " + juce::String (look[1], 1) + " ms con 16000");
      } },
    { "EXP-10", []
      {
          const auto a = folder.getChildFile ("cat_a"), b = folder.getChildFile ("cat_b");
          for (const auto& d : { a, b })
          {
              d.createDirectory();
              for (const char* n : { "kick", "sine", "saw" }) sound (n).copyFileTo (d.getChildFile (juce::String (n) + "_" + d.getFileName() + ".wav"));
          }
          const auto cache = folder.getChildFile ("cache_exp10");
          juce::String detail;
          bool good[2] {};
          for (int k = 0; k < 2; ++k)               // 0: as it is (the control); 1: the count of A's catalogue damaged
          {
              cache.deleteRecursively();
              {
                  Catalog::Catalogue c;
                  c.setCacheFolder (cache);
                  c.addLibrary (a, "a", false);
                  c.setActive (true);
                  c.waitUntilDone (60000);
              }
              const auto files = cache.findChildFiles (juce::File::findFiles, true, "*.cat");
              if (files.size() != 1) { check (false, "EXP-10: (no encuentro el catalogo)", juce::String (files.size())); return; }
              if (k == 1)
              {
                  juce::MemoryBlock m;
                  files[0].loadFileAsData (m);
                  juce::MemoryInputStream in (m, false);
                  in.readString(); in.readInt(); in.readString();
                  const auto at = (int) in.getPosition();
                  const int huge = 0x7ffffff0;
                  m.copyFrom (&huge, at, 4);
                  files[0].replaceWithData (m.getData(), m.getSize());
              }
              Catalog::Catalogue c;
              c.setCacheFolder (cache);
              c.addLibrary (a, "a", false);
              c.addLibrary (b, "b", false);
              c.setActive (true);
              // (the analysis runs at low priority on purpose: with the computer at 100 % its turn may take long. What failed never ended)
              const auto t0 = juce::Time::getMillisecondCounter();
              const bool done = c.waitUntilDone (180000);
              detail << (k == 0 ? "sano: " : "; danado: ") << (done ? "termina en " : "no termina en ") << juce::String ((juce::Time::getMillisecondCounter() - t0) / 1000.0, 1) << " s";
              for (const auto& l : c.libraries()) detail << ", " << l.name << " " << l.files << " archivos, " << l.analysed << " analizados, estado " << (int) l.state;
              good[k] = done && c.totalFiles() == 6;
          }
          check (good[0] && good[1], "EXP-10: un catalogo danado no deja sin catalogo a las demas bibliotecas", detail);
      } },
    { "EXP-11", []
      {
          // the browser opened a little at a time: what was read must not be lost each time
          const auto lib = folder.getChildFile ("poco_a_poco");
          juce::MemoryBlock data;
          sound ("tiny").loadFileAsData (data);
          lib.createDirectory();
          for (int i = 0; i < 6000; ++i)
          {
              const auto sub = lib.getChildFile ("p" + juce::String (i / 200));
              if (i % 200 == 0) sub.createDirectory();
              sub.getChildFile ("s" + juce::String (i) + ".wav").replaceWithData (data.getData(), data.getSize());
          }
          double whole = 0.0;
          for (int turn = 0; turn < 3; ++turn)          // the last one counts: the disk already warm
          {
              Catalog::Catalogue c;
              c.setCacheFolder (folder.getChildFile ("cache_exp11a" + juce::String (turn)));
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              c.addLibrary (lib, "x", false);
              c.setActive (true);
              while (c.totalFiles() < 6000 && juce::Time::getMillisecondCounterHiRes() - t0 < 120000.0) juce::Thread::sleep (5);
              whole = juce::Time::getMillisecondCounterHiRes() - t0;
          }
          Catalog::Catalogue c;
          c.setCacheFolder (folder.getChildFile ("cache_exp11b"));
          c.addLibrary (lib, "x", false);
          const int slice = (int) (whole * 0.4);
          juce::String known;
          for (int i = 0; i < 10; ++i) { c.setActive (true); juce::Thread::sleep (slice); c.setActive (false); juce::Thread::sleep (400); known << " " << c.totalFiles(); }
          check (c.totalFiles() > 0, "EXP-11: abrir el Explorador a ratos acaba leyendo la biblioteca",
                 "leerla entera: " + juce::String (whole / 1000.0, 2) + " s; tras 10 ratos de " + juce::String (slice / 1000.0, 2) + " s conoce " + juce::String (c.totalFiles()) + " de 6000 archivos (tras cada rato:" + known + ")");
      } },
    { "EXP-12", []
      {
          const auto lib = folder.getChildFile ("sin_cambios"), cache = folder.getChildFile ("cache_exp12");
          lib.createDirectory();
          for (const char* n : { "kick", "sine", "saw" }) sound (n).copyFileTo (lib.getChildFile (juce::String (n) + ".wav"));
          {
              Catalog::Catalogue c;
              c.setCacheFolder (cache);
              c.addLibrary (lib, "x", false);
              c.setActive (true);
              c.waitUntilDone (60000);
          }
          const auto files = cache.findChildFiles (juce::File::findFiles, true, "*.cat");
          if (files.size() != 1) { check (false, "EXP-12: (no encuentro el catalogo)", juce::String (files.size())); return; }
          const auto old = juce::Time::getCurrentTime() - juce::RelativeTime::days (3);
          files[0].setLastModificationTime (old);
          const auto put = files[0].getLastModificationTime();
          {
              Catalog::Catalogue c;
              c.setCacheFolder (cache);
              c.addLibrary (lib, "x", false);
              c.setActive (true);
              c.waitUntilDone (60000);
              c.setActive (false);
          }
          check (files[0].getLastModificationTime() == put, "EXP-12: cerrar sin cambios no vuelve a escribir el catalogo", "reescrito");
          // EXP-15: the catalogue of a newer version is not lost by opening and closing this one
          juce::MemoryBlock m;
          files[0].loadFileAsData (m);
          const int newer = 99;
          m.copyFrom (&newer, 5, 4);                    // after "RCAT" and its zero
          files[0].replaceWithData (m.getData(), m.getSize());
          {
              Catalog::Catalogue c;
              c.setCacheFolder (cache);
              c.addLibrary (lib, "x", false);
              c.setActive (true);
              juce::Thread::sleep (1500);
              c.setActive (false);
          }
          juce::MemoryBlock now;
          files[0].loadFileAsData (now);
          check (now == m, "EXP-15: abrir una version anterior no borra el catalogo de una mas nueva", "el archivo de la version nueva se ha sustituido (" + juce::String ((int) m.getSize()) + " -> " + juce::String ((int) now.getSize()) + " bytes)");
      } },
    { "EXP-13", []
      {
          // (a link needs a disk in NTFS: another folder may be given)
          const auto other = juce::SystemStats::getEnvironmentVariable ("CARPETA_NTFS", {});
          const auto lib = (other.isEmpty() ? folder : juce::File (other)).getChildFile ("enlace"), inner = lib.getChildFile ("dentro");
          inner.createDirectory();
          for (const char* n : { "kick", "sine", "saw" }) sound (n).copyFileTo (inner.getChildFile (juce::String (n) + ".wav"));
          const auto link = inner.getChildFile ("vuelta");
          juce::ChildProcess make;
          make.start ("cmd.exe /s /c \"mklink /J \"" + link.getFullPathName() + "\" \"" + lib.getFullPathName() + "\"\"");
          const auto said = make.readAllProcessOutput();
          const bool linked = link.isDirectory();
          int found = 0;
          bool done = false;
          if (linked)
          {
              Catalog::Catalogue c;
              c.setCacheFolder (folder.getChildFile ("cache_exp13"));
              c.addLibrary (lib, "x", false);
              c.setActive (true);
              done = c.waitUntilDone (30000);
              found = c.totalFiles();
          }
          juce::ChildProcess clear;                 // the link alone, before the folder is cleaned up
          clear.start ("cmd.exe /s /c \"rmdir \"" + link.getFullPathName() + "\"\"");
          clear.waitForProcessToFinish (10000);
          check (linked && done && found == 3, "EXP-13: un enlace a una carpeta de encima no se recorre en bucle",
                 linked ? juce::String (found) + " archivos encontrados de 3" + (done ? "" : "; sin acabar en 30 s") : "(no se pudo crear el enlace) " + said);
      } },
    { "ANA-02A", []
      {
          // Memory runs out in the second thread of the beds (made on purpose): the load must end, with or without the sample
          if (! canFill) return;
          mainOne = std::this_thread::get_id();
          static std::atomic<int> state { 0 };
          const auto file = sound ("saw");
          std::thread worker ([file]
          {
              mainOne = std::this_thread::get_id();
              ReanimaProcessor proc;
              proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, 48000.0, 128);
              proc.prepareToPlay (48000.0, 128);
              state = 1;
              failIn = 1;
              try { proc.loadSampleNow (file); } catch (const std::bad_alloc&) { state = 3; return; }
              state = 2;
          });
          const auto t0 = juce::Time::getMillisecondCounter();
          while (state.load() < 2 && juce::Time::getMillisecondCounter() - t0 < 90000u) juce::Thread::sleep (20);
          const int s = state.load();
          check (s >= 2 || memoryFaults.load() == 0, "ANA-02: si falta memoria en el segundo hilo del analisis, la carga acaba",
                 memoryFaults.load() == 0 ? "(no se llego a provocar)" : "falta de memoria provocada; la carga " + juce::String (s >= 2 ? "acaba" : "no acaba en 90 s"));
          if (s < 2) { std::fflush (stdout); std::_Exit (1); }          // that thread never ends: it cannot be waited for
          worker.join();
      } },
    { "ANA-02B", []
      {
          // Memory runs out in the first one, while the second goes on writing on its stack
          if (! canFill) return;
          mainOne = std::this_thread::get_id();
          int thrown = 0;
          for (int i = 0; i < 12; ++i)
          {
              ReanimaProcessor proc;
              proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, 48000.0, 128);
              proc.prepareToPlay (48000.0, 128);
              std::atomic<bool> stop { false };
              // armed a little later each time, to fall inside the beds
              std::thread arm ([&] { juce::Thread::sleep (60 + i * 60); if (! stop) failIn = 2; });
              try { proc.loadSampleNow (sound ("saw")); } catch (const std::bad_alloc&) { ++thrown; }
              stop = true;
              failIn = 0;
              arm.join();
              juce::Thread::sleep (400);
              std::printf ("  (intento %d: %d excepciones; si el programa muere aqui, ANA-02 esta confirmado)\n", i, thrown);
              std::fflush (stdout);
          }
          check (true, "ANA-02: si falta memoria en el primer hilo, el segundo no escribe donde ya no debe", juce::String (memoryFaults.load()) + " faltas de memoria provocadas, " + juce::String (thrown) + " llegaron fuera; sin cierre");
      } },
    { "UI-09", []
      {
          bool recorded[2];
          for (int k = 0; k < 2; ++k)           // 0: the window closes with INICIO held; 1: it is let go first (the control)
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
              for (int i = 0; i < 600 && (r.proc.getSample() == nullptr || r.proc.isLoading()); ++i) { messages (50); r.proc.serviceMessageThread(); }
              messages (600);
              auto* view = dynamic_cast<EditView*> (find (*editor, [] (juce::Component& c) { return dynamic_cast<EditView*> (&c) != nullptr; }));
              if (view == nullptr) { check (false, "UI-09: (la prueba no encuentra EDICION)", ""); return; }
              view->setSize (900, 300);
              juce::Component& c = *view;
              juce::Point<float> at;
              for (float x = 0.0f; x < 60.0f && at.x == 0.0f; x += 2.0f)
              {
                  const juce::Point<float> p (x, 150.0f), q (x + 100.0f, 150.0f);
                  c.mouseDown (mouse (c, p, p)); c.mouseDrag (mouse (c, q, p)); c.mouseUp (mouse (c, q, p));
                  if (r.get (P::StartPos) > 0.01f) at = { x + 100.0f, 150.0f };
              }
              messages (800);
              c.mouseDown (mouse (c, at, at));
              c.mouseDrag (mouse (c, at.translated (30.0f, 0.0f), at));
              if (k == 1) c.mouseUp (mouse (c, at.translated (30.0f, 0.0f), at));
              messages (100);
              editor.reset();
              messages (800);
              while (r.proc.canUndo()) { r.proc.undo(); messages (20); r.wait(); if (r.proc.getSample() == nullptr) break; }
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              messages (800);
              // a knob moved as a person does: touched, moved, let go; then Deshacer must bring it back
              auto* q = r.proc.apvts.getParameter (P::defs()[(size_t) P::FltFreq].id);
              const float before = q->getValue();
              q->beginChangeGesture(); q->setValueNotifyingHost (before > 0.5f ? 0.2f : 0.8f); q->endChangeGesture();
              for (int i = 0; i < 30; ++i) { messages (50); r.proc.serviceMessageThread(); }
              r.proc.undo();
              messages (200);
              recorded[k] = std::abs (q->getValue() - before) < 0.01f;
          }
          check (recorded[1] && recorded[0], "UI-09: cerrar la ventana a mitad de un arrastre no deja Deshacer sin grabar",
                 juce::String ("cerrada a mitad: Deshacer ") + (recorded[0] ? "vuelve" : "NO vuelve") + " al valor anterior; soltando antes: " + (recorded[1] ? "vuelve" : "NO vuelve"));
      } },
    { "EST-07", []
      {
          // What removing the plugin takes: alone, with the general die working, and in the middle of the analysis of a long file
          const auto lengthy = folder.getChildFile ("largo.wav");
          {
              const int n = 96000 * 90;
              Audio t (1, n);
              for (int i = 0; i < n; ++i) t.setSample (0, i, 0.4f * (float) std::sin (i * 2.0 * juce::MathConstants<double>::pi * 41.0 / 96000.0));
              lengthy.deleteFile();
              std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (lengthy), 96000.0, 1, 24, {}, 0));
              if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, n);
          }
          double took[4] {};
          for (int k = 0; k < 4; ++k)
          {
              auto r = std::make_unique<Rig>();
              if (k < 2) { r->proc.loadSampleNow (lengthy); r->wait (300000); }
              if (k == 1) { r->proc.rollInBackground ((int) Dice::Global); for (int i = 0; i < 40; ++i) { juce::Thread::sleep (50); r->proc.serviceMessageThread(); } }
              if (k >= 2) { r->proc.loadSample (lengthy); for (int i = 0; i < (k == 2 ? 40 : 200); ++i) { juce::Thread::sleep (50); r->proc.serviceMessageThread(); } }
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.reset();
              took[k] = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
          }
          check (took[1] < took[0] + 0.5, "EST-07: quitar Reanima con el dado general trabajando no detiene el programa", juce::String (took[1], 2) + " s; sin dado " + juce::String (took[0], 2) + " s");
          check (std::max (took[2], took[3]) < took[0] + 0.5, "ANA-05: quitar Reanima mientras analiza un archivo largo no detiene el programa", "a los 2 s de cargar, " + juce::String (took[2], 2) + " s; a los 10 s, " + juce::String (took[3], 2) + " s");
      } },
    { "CAMAS", []
      {
          // What the analysis makes of each file, as a number, to compare two versions bit by bit, and how long it takes. The files or
          // folders of REANIMA_ESTRES_ARCHIVO (several, with |); REANIMA_ESTRES_PARTE=k/n: one of every n.
          juce::StringArray names;
          names.addTokens (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_ARCHIVO", {}), "|", "");
          juce::Array<juce::File> files;
          for (const auto& name : names)
          {
              const juce::File f (name);
              if (f.isDirectory()) files.addArray (f.findChildFiles (juce::File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac;*.mp3")); else files.add (f);
          }
          files.sort();
          const auto part = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_PARTE", "0/1");
          const int k = part.getIntValue(), every = std::max (1, part.fromFirstOccurrenceOf ("/", false, false).getIntValue());
          const bool all = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_TODOS", "1") == "1";
          struct Hash
          {
              juce::uint64 h = 14695981039346656037ull;
              void add (const void* p, size_t n) { for (size_t i = 0; i < n; ++i) h = (h ^ ((const juce::uint8*) p)[i]) * 1099511628211ull; }
              void add (const std::vector<float>& v) { add (v.data(), v.size() * sizeof (float)); }
              void add (const std::vector<double>& v) { add (v.data(), v.size() * sizeof (double)); }
              void add (const Audio& a) { for (int c = 0; c < a.getNumChannels(); ++c) add (a.getReadPointer (c), (size_t) a.getNumSamples() * sizeof (float)); }
          };
          for (int i = 0; i < files.size(); ++i)
          {
              if (i % every != k) continue;
              Audio a; double sr = 0.0;
              if (! SampleAnalysis::loadFile (files[i], a, sr)) { std::printf ("CAMA;%s;no se lee\n", files[i].getFileName().toRawUTF8()); continue; }
              double took[2] {};
              juce::uint64 mark[2] {};
              bool pitched = false; double root = 0.0;
              for (int m = 0; m < (all ? 2 : 1); ++m)
              {
                  const auto t0 = juce::Time::getMillisecondCounterHiRes();
                  const auto d = SampleAnalysis::analyse (a, sr, files[i].getFileNameWithoutExtension(), false, m == 1, true, true);
                  took[m] = juce::Time::getMillisecondCounterHiRes() - t0;
                  Hash h;
                  if (d != nullptr)
                  {
                      pitched = d->pitched; root = d->rootMidi;
                      h.add (d->bedBright.audio); h.add (d->bedDark.audio); h.add (d->env); h.add (d->marks); h.add (d->bedOffsets); h.add (d->attackHigh);
                      const double at[] { d->onset, d->peak, d->knee, d->sustainPos, d->usableEnd, d->period, d->cycle };
                      h.add (at, sizeof (at));
                      if (m == 1) { h.add (d->partials.amp); h.add (d->partials.freq); h.add (d->partials.phase); h.add (d->partials.noise); }
                  }
                  mark[m] = h.h;
              }
              std::printf ("CAMA;%s;%.0f;%d;%d;%.4f;%016llx;%016llx;%.0f;%.0f\n", files[i].getFileName().toRawUTF8(), sr, a.getNumSamples(), pitched ? 1 : 0, root,
                           (unsigned long long) mark[0], (unsigned long long) mark[1], took[0], took[1]);
              std::fflush (stdout);
          }
          check (true, "CAMAS: acaba", juce::String (files.size()) + " archivos");
      } },
    { "TONO", []
      {
          // The note Reanima gives to sounds whose note is known, a fourth apart from La0 to La5
          int wrong = 0, total = 0;
          for (int kind = 0; kind < 4; ++kind)
              for (int note = 33; note <= 93; note += 5)
              {
                  const char* const names[] = { "seno", "sierra", "pulsada", "cuadrada" };
                  const double hz = 440.0 * std::exp2 ((note - 69) / 12.0), w = 2.0 * juce::MathConstants<double>::pi * hz / 48000.0;
                  const int n = 57600;
                  Audio t (1, n);
                  t.clear();
                  for (int h = 1; h <= (kind == 0 ? 1 : 30) && h * hz < 21600.0; h += kind == 3 ? 2 : 1)
                      for (int i = 0; i < n; ++i)
                          t.addSample (0, i, (float) (0.3 * std::sin (w * h * i) / h * (kind == 2 ? std::exp (-(i / 48000.0) * (2.0 + h)) : 1.0)));
                  t.applyGainRamp (0, 0, 240, 0.0f, 1.0f);
                  t.applyGainRamp (0, n - 960, 960, 1.0f, 0.0f);
                  const auto file = folder.getChildFile ("t" + juce::String (kind) + "_" + juce::String (note) + ".wav");
                  file.deleteFile();
                  {
                      std::unique_ptr<juce::AudioFormatWriter> out (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), 48000.0, 1, 24, {}, 0));
                      if (out != nullptr) out->writeFromAudioSampleBuffer (t, 0, n);
                  }
                  Rig r;
                  r.proc.loadSampleNow (file);
                  r.wait();
                  const auto s = r.proc.getSample();
                  ++total;
                  const bool ok = s != nullptr && s->pitched && std::abs (s->rootMidi - (float) note) < 0.3f;
                  wrong += ok ? 0 : 1;
                  if (! ok)
                      std::printf ("  %s en %d (%.1f Hz): %s, nota %.2f\n", names[kind], note, hz, s == nullptr ? "sin sample" : s->pitched ? "con tono" : "SIN TONO", s == nullptr ? 0.0 : (double) s->rootMidi);
                  std::fflush (stdout);
              }
          check (wrong == 0, "TONO: Reanima encuentra la nota de sonidos sencillos", juce::String (wrong) + " de " + juce::String (total) + " mal");
      } },
    { "TONO-V", []
      {
          // A sound that grows to its end: a new one gets its note (TONO-01); the one of a project saved before, or by this version with that mark, stays as it was
          const int n = 57600; Audio t (1, n);
          for (int i = 0; i < n; ++i) t.setSample (0, i, (float) (0.3 * std::exp2 (i / (double) n / 6.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 311.13 * i / 48000.0)));
          const auto file = folder.getChildFile ("crece.wav"); juce::WavAudioFormat wav;
          if (auto w = writerFor (wav, file, 48000.0, 1, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
          const auto heard = [] (Rig& r) { const auto s = r.proc.getSample(); return s == nullptr ? juce::String ("sin sample") : s->pitched ? juce::String (s->rootMidi, 1) : juce::String ("sin nota"); };
          const auto opened = [&] (const juce::MemoryBlock& state, juce::MemoryBlock* again) { auto r = std::make_unique<Rig>(); r->proc.setStateInformation (state.getData(), (int) state.getSize()); r->wait(); if (again != nullptr) r->proc.getStateInformation (*again); return heard (*r); };
          Rig r; r.proc.loadSampleNow (file); r.wait(); const auto fresh = heard (r);
          juce::MemoryBlock now; r.proc.getStateInformation (now);
          auto xml = juce::AudioProcessor::getXmlFromBinary (now.getData(), (int) now.getSize()); const auto mark = xml->getStringAttribute ("nameRootHint");
          xml->setAttribute ("nameRootHint", "1"); juce::MemoryBlock before, twice; juce::AudioProcessor::copyXmlToBinary (*xml, before);
          const auto same = opened (now, nullptr), old = opened (before, &twice), oldAgain = opened (twice, nullptr);
          check (fresh == "63.0" && same == "63.0" && old == "sin nota" && oldAgain == "sin nota", "TONO-01: un sample que crece tiene su nota, y el de un proyecto de antes se queda como estaba",
                 "nuevo " + fresh + ", guardado y abierto " + same + " (marca " + mark + "); de un proyecto de antes: " + old + ", y guardado otra vez " + oldAgain);
      } },
    { "PICO-MANDOS", []
      {
          // M34's peak: every control at random each block, by the limiter: left to chance (0), always True Peak (1) or always Directo (2). With one, nothing goes over its ceiling.
          // REANIMA_MODO=<0|1|2>, REANIMA_SEMILLAS=<first>-<last>
          const auto env = [] (const char* n, const char* d) { return juce::SystemStats::getEnvironmentVariable (n, d); };
          const int mode = env ("REANIMA_MODO", "1").getIntValue(); const auto seeds = juce::StringArray::fromTokens (env ("REANIMA_SEMILLAS", "77-78"), "-", "");
          const auto file = folder.getChildFile ("pico_" + juce::String (mode) + "_" + seeds[0] + ".wav");
          Audio t (2, 144000); for (int i = 0; i < 144000; ++i) for (int ch = 0; ch < 2; ++ch) t.setSample (ch, i, (float) (0.3 * std::sin (2.0 * juce::MathConstants<double>::pi * 130.8128 * i / 48000.0)));
          juce::WavAudioFormat wav; if (auto w = writerFor (wav, file, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, 144000);
          juce::StringArray tops; double most = -200.0;
          for (int seed = seeds[0].getIntValue(); seed <= seeds[1].getIntValue(); ++seed)
          {
              Rig r (48000.0, 128); r.proc.loadSampleNow (file); r.wait();
              juce::Random rng (seed); double top = 0.0; juce::String at;
              r.side = [&] (Audio&, juce::int64) { for (int p = 0; p < P::Count; ++p) { const float v = rng.nextFloat(); r.proc.apvts.getParameter (P::defs()[(size_t) p].id)->setValueNotifyingHost (v); } if (mode > 0) r.set (P::MstLimiter, (float) mode); };
              for (int i = 0; i < 24; ++i)
              {
                  const auto a = r.run (0.25, { { 0.0, i % 2 == 0 ? on (1, 48 + i) : off (1, 47 + i) } });
                  const double m = a.getMagnitude (0, a.getNumSamples());
                  if (m > top) { top = m; at = "tramo " + juce::String (i) + ", voces " + juce::String (r.voices()); }
                  if (i % 6 == 0) r.wait();
              }
              const double db = juce::Decibels::gainToDecibels (top, -200.0); most = std::max (most, db);
              std::printf ("  PICO|modo %d|semilla %d|%.1f dBFS|%s\n", mode, seed, db, at.toRawUTF8()); std::fflush (stdout);
          }
          check (mode == 0 || most <= 0.1, "M34: con el limitador puesto, los mandos al azar no pasan del techo", "modo " + juce::String (mode) + ", el mas alto " + juce::String (most, 2) + " dBFS");
      } },
    { "LOOP-05", []
      {
          // A loop with its sides opposed, stretched: its level is the one of the same loop with its sides alike, in every quality
          juce::String text; double worst = 0.0;
          for (int algo = 0; algo < 4; ++algo)
          {
              double level[2] {};
              for (int opposed = 0; opposed < 2; ++opposed)
              {
                  Audio t (2, 96000); for (int i = 0; i < 96000; ++i) { const float v = (float) (0.4 * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / 48000.0)); t.setSample (0, i, v); t.setSample (1, i, opposed ? -v : v); }
                  const auto file = folder.getChildFile ("lados_" + juce::String (algo) + "_" + juce::String (opposed) + ".wav"); juce::WavAudioFormat wav; if (auto w = writerFor (wav, file, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, 96000);
                  Rig r; r.proc.setPlayHead (&r.tempo); r.proc.loadSampleNow (file); r.wait(); r.sustained();
                  r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopAlgo, (float) algo); r.wait(); r.run (0.1, {});
                  const auto a = r.run (2.0, { { 0.0, on (1, 67) } }); r.proc.setPlayHead (nullptr);
                  level[opposed] = juce::Decibels::gainToDecibels ((double) a.getRMSLevel (0, 24000, 72000), -200.0);
              }
              text << (algo > 0 ? ", " : "") << algo << ": " << juce::String (level[0], 1) << " y " << juce::String (level[1], 1); worst = std::max (worst, std::abs (level[1] - level[0]));
          }
          check (worst < 1.0, "LOOP-05: un loop con los lados opuestos conserva su nivel", "calidad: lados iguales y opuestos, dB: " + text);
      } },
    { "TONO-C", []
      {
          // The same sounds growing by 1 dB to their end, and falling by 1 dB: is it where the loudest moment falls that decides?
          int lost[2] {}, total = 0;
          for (int way = 0; way < 2; ++way)
          for (int kind = 0; kind < 4; kind += 1)
              for (int note = 33; note <= 93; note += 10)
              {
                  const char* const names[] = { "seno", "sierra", "pulsada", "cuadrada" };
                  const double hz = 440.0 * std::exp2 ((note - 69) / 12.0), w = 2.0 * juce::MathConstants<double>::pi * hz / 48000.0;
                  const int n = 57600;
                  Audio t (1, n);
                  t.clear();
                  for (int h = 1; h <= (kind == 0 ? 1 : 30) && h * hz < 21600.0; h += kind == 3 ? 2 : 1)
                      for (int i = 0; i < n; ++i)
                          t.addSample (0, i, (float) (0.3 * std::sin (w * h * i) / h * (kind == 2 ? std::exp (-(i / 48000.0) * (2.0 + h)) : 1.0)));
                  if (kind == 2) continue;                  // (the plucked one falls anyway)
                  t.applyGainRamp (0, 0, n, way == 0 ? 0.891f : 1.0f, way == 0 ? 1.0f : 0.891f);
                  t.applyGainRamp (0, 0, 240, 0.0f, 1.0f);
                  t.applyGainRamp (0, n - 960, 960, 1.0f, 0.0f);
                  const auto file = folder.getChildFile ("c" + juce::String (way) + juce::String (kind) + "_" + juce::String (note) + ".wav");
                  file.deleteFile();
                  {
                      std::unique_ptr<juce::AudioFormatWriter> out (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), 48000.0, 1, 24, {}, 0));
                      if (out != nullptr) out->writeFromAudioSampleBuffer (t, 0, n);
                  }
                  Rig r;
                  r.proc.loadSampleNow (file);
                  r.wait();
                  const auto s = r.proc.getSample();
                  total += way == 0 ? 1 : 0;
                  const bool ok = s != nullptr && s->pitched && std::abs (s->rootMidi - (float) note) < 0.3f;
                  lost[way] += ok ? 0 : 1;
                  std::fflush (stdout);
              }
check (lost[0] == 0 && lost[1] == 0, "TONO-C: la nota de un sonido no depende de si sube o baja 1 dB", "sin nota: " + juce::String (lost[0]) + " de " + juce::String (total) + " si suben 1 dB hasta el final; " + juce::String (lost[1]) + " si bajan 1 dB");
      } },
    { "LAT", []
      {
          // What MASTER really delays, against what it tells the host: noise through each layout, lined up with the same without them
          for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
          {
              const auto render = [&] (float limiter, float valve, int& told)
              {
                  Rig r (rate, 64);
                  r.set (P::MstLimiter, limiter);
                  r.set (P::MstValveOn, valve);
                  r.proc.serviceMessageThread();
                  r.proc.prepareToPlay (rate, 64);
                  r.proc.loadSampleNow (sound ("noise"));
                  r.wait();
                  r.set (P::Volume, -20.0f);
                  r.run (0.2, {});
                  told = r.proc.getLatencySamples();
                  return r.run (0.6, { { 0.0, on (1, 60) } });
              };
              int none = 0;
              const auto plain = render ((float) P::LimiterOff, 0.0f, none);
              for (const auto& [name, limiter, valve] : { std::tuple<const char*, int, float> { "limitador", P::LimiterTruePeak, 0.0f }, { "limitador en Directo", P::LimiterDirect, 0.0f }, { "valvula", P::LimiterOff, 1.0f },
                                                          { "limitador y valvula", P::LimiterTruePeak, 1.0f }, { "Directo y valvula", P::LimiterDirect, 1.0f } })
              {
                  int told = 0;
                  const auto a = render ((float) limiter, valve, told);
                  double most = 0.0;
                  int lag = 0;
                  const int from = (int) (0.2 * rate), to = (int) (0.45 * rate);
                  for (int d = -32; d <= 900; ++d)
                  {
                      double sum = 0.0;
                      for (int i = from; i < to; ++i) sum += (double) plain.getSample (0, i) * a.getSample (0, i + d);
                      if (std::abs (sum) > most) { most = std::abs (sum); lag = d; }
                  }
                  check (std::abs (lag - told) <= 1, "LAT: " + juce::String (rate / 1000.0, 1) + " kHz, " + name + ": el retardo declarado es el real",
                         "declara " + juce::String (told) + ", mide " + juce::String (lag) + " muestras (" + juce::String (lag / rate * 1000.0, 2) + " ms); sin nada declara " + juce::String (none));
              }
          }
      } },
    { "SEQ-07", []
      {
          // The same die rolled 400 times: by one, and by two at once, as two Reanimas in the same program do
          int repeated[2] {}, lost[2] {};
          for (int k = 0; k < 2; ++k)
          {
              Dice::setStoreFile (folder.getChildFile ("dados" + juce::String (k) + ".dados"));
              std::vector<Dice::Draw> got[2];
              const auto roll = [&] (int who, int times) { for (int i = 0; i < times; ++i) got[who].push_back (Dice::draw (Dice::Steps)); };
              if (k == 0) roll (0, 400);
              else { std::thread a ([&] { roll (0, 200); }), b ([&] { roll (1, 200); }); a.join(); b.join(); }
              std::set<std::pair<int, int>> places;
              for (const auto& g : got) for (const auto& d : g) if (! places.insert ({ d.cycle, d.number }).second) ++repeated[k];
              lost[k] = 400 - Dice::progress (Dice::Steps).first;
          }
          check (repeated[1] == 0, "SEQ-07: dos Reanima tirando el dado a la vez no repiten tirada", "de 400: " + juce::String (repeated[1]) + " repetidas a la vez, " + juce::String (repeated[0]) + " de una en una; el contador se queda corto en " + juce::String (lost[1]) + " y " + juce::String (lost[0]));
      } },
    { "ANA-10", []
      {
          // Files cut at half their bytes: what comes after the cut must be silence, not what the memory had
          juce::WavAudioFormat wav; juce::AiffAudioFormat aiff; juce::FlacAudioFormat flac; juce::OggVorbisAudioFormat ogg;
          const int n = 40000;
          Audio t (2, n);
          for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) t.setSample (ch, i, 0.05f * (float) std::sin (i * 0.05));
          for (juce::AudioFormat* f : { (juce::AudioFormat*) &wav, (juce::AudioFormat*) &aiff, (juce::AudioFormat*) &flac, (juce::AudioFormat*) &ogg })
          {
              const auto whole = folder.getChildFile ("entero" + f->getFileExtensions()[0]), cut = folder.getChildFile ("cortado" + f->getFileExtensions()[0]);
              if (auto w = writerFor (*f, whole, 48000.0, 2, 16)) w->writeFromAudioSampleBuffer (t, 0, n);
              juce::MemoryBlock b;
              whole.loadFileAsData (b);
              cut.replaceWithData (b.getData(), b.getSize() / 2);
              // the memory the program had used before: a loud pattern left in blocks of that size
              std::vector<void*> used;
              for (int i = 0; i < 64; ++i) { auto* m = (float*) std::malloc ((size_t) (n + 64) * 8); for (int j = 0; m != nullptr && j < (n + 64) * 2; ++j) m[j] = 0.9f; used.push_back (m); }
              for (auto* m : used) std::free (m);
              Rig r;
              r.proc.loadSampleNow (cut);
              r.wait();
              const auto d = r.proc.getSample();
              const float peak = d != nullptr ? d->audio.getMagnitude (0, d->audio.getNumSamples()) : 0.0f;
              check (peak < 0.12f, juce::String ("ANA-10: ") + f->getFileExtensions()[0] + " cortado por la mitad no trae ruido de la memoria",
                     (d == nullptr ? juce::String ("no se carga") : juce::String (d->length) + " muestras") + ", pico " + juce::String (peak, 3) + " (el original, 0,050)");
          }
      } },
    { "ANA-09", []
      {
          // A 32-bit float file with a few values of 1e30: each engine, new and of before
          const int n = 48000;
          Audio t (1, n);
          for (int i = 0; i < n; ++i) t.setSample (0, i, 0.3f * (float) std::sin (i * 0.03));
          for (const int at : { 3000, 9000, 20000, 20001, 33000 }) t.setSample (0, at, 1.0e30f);
          const auto file = folder.getChildFile ("absurdo.wav");
          juce::WavAudioFormat wav;
          if (auto w = writerFor (wav, file, 48000.0, 1, 32)) w->writeFromAudioSampleBuffer (t, 0, n);
          juce::String quiet;
          for (int neu = 1; neu >= 0; --neu)
              for (int e = 0; e < 6; ++e)
              {
                  Rig r;
                  r.set (P::NewEngines, (float) neu);
                  r.set (P::Engine, (float) e);
                  r.sustained();
                  r.proc.loadSampleNow (file);
                  r.wait();
                  std::printf ("  (motor %c %s; si el programa muere aqui, ANA-09 esta confirmado)\n", "ABCDEF"[e], neu ? "nuevo" : "de antes");
                  std::fflush (stdout);
                  r.run (0.2, {});
                  const auto a = r.run (1.5, { { 0.0, on (1, 60) } });
                  const double level = db (a, 0.3, 1.4, 48000.0);
                  bool finite = true;
                  for (int i = 0; i < a.getNumSamples(); ++i) finite = finite && std::isfinite (a.getSample (0, i));
                  if (! finite || level < -90.0) quiet << "ABCDEF"[e] << (neu ? "" : " de antes") << " " << juce::String (level, 0) << (finite ? " dB; " : " dB con NaN; ");
              }
          check (quiet.isEmpty(), "ANA-09: un archivo con valores absurdos suena en todos los motores", quiet.isEmpty() ? juce::String ("ninguno cae ni calla") : "sin sonido: " + quiet);
      } },
    { "UI-02", []
      {
          bool changed[2];
          for (int k = 0; k < 2; ++k)            // 0: the panel closed with the wizard going; 1: closed before it starts (the control)
          {
              Rig r;
              KeyboardCalibration::Settings plain;
              plain.on = false;
              r.proc.setKeyboardCalibration (plain);
              CalibrationPanel panel (r.proc);
              panel.setBounds (0, 0, 900, 500);
              panel.setVisible (true);
              auto* b = dynamic_cast<juce::TextButton*> (find (panel, [] (juce::Component& c) { auto* q = dynamic_cast<juce::TextButton*> (&c); return q != nullptr && q->getButtonText().startsWith ("Calibrar vel"); }));
              if (b == nullptr) { check (false, "UI-02: (la prueba no encuentra el boton)", ""); return; }
              if (k == 0) { b->onClick(); messages (100); }
              panel.setVisible (false);
              for (int i = 0; i < 12; ++i)
              {
                  r.run (0.05, { { 0.0, on (1, 60, 60 + i) }, { 0.03, off (1, 60) } });
                  messages (80);
              }
              changed[k] = r.proc.getKeyboardCalibration().on;
          }
          check (! changed[0] && ! changed[1], "UI-02: con el panel cerrado, tocar no cambia el calibrado del teclado",
                 juce::String ("cerrado a mitad del asistente: ") + (changed[0] ? "lo cambia" : "no lo cambia") + "; sin asistente: " + (changed[1] ? "lo cambia" : "no lo cambia"));
      } },
    { "UI-07", []
      {
          // The fade handle at the top of INICIO, with the loop's start on the same line: which control does it move?
          Rig r;
          r.proc.serviceMessageThread();
          std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditorAndMakeActive());
          messages (300);
          if (auto* ed = dynamic_cast<ReanimaEditor*> (editor.get()); ed != nullptr && ed->nuevaUi() != nullptr) { ed->nuevaUi()->setPage (0); ed->nuevaUi()->setEditing (true); }
          r.proc.loadSample (sound ("sine"));
          for (int i = 0; i < 600 && (r.proc.getSample() == nullptr || r.proc.isLoading()); ++i) { messages (50); r.proc.serviceMessageThread(); }
          messages (600);
          auto* view = dynamic_cast<EditView*> (find (*editor, [] (juce::Component& c) { return dynamic_cast<EditView*> (&c) != nullptr; }));
          if (view == nullptr) { check (false, "UI-07: (la prueba no encuentra EDICION)", ""); return; }
          view->setSize (900, 300);
          juce::Component& c = *view;
          int fade[2] {}, other[2] {};
          juce::String what;
          for (int k = 0; k < 2; ++k)            // 0: the mouse has just passed over the two lines; 1: it comes from elsewhere (the control)
              for (float x = 150.0f; x < 330.0f; x += 3.0f)
                  for (const float y : { 6.0f, 12.0f, 24.0f, 36.0f })
                  {
                      r.set (P::LoopOn, 1.0f); r.set (P::StartPos, 0.25f); r.set (P::LoopStart, 0.25f); r.set (P::LoopEnd, 0.8f); r.set (P::FadeIn, 0.0f);
                      const juce::Point<float> over (x, 150.0f), away (500.0f, 150.0f), at (x, y), to (x + 60.0f, y);
                      c.mouseMove (mouse (c, away, away));
                      if (k == 0) c.mouseMove (mouse (c, over, over));
                      c.mouseMove (mouse (c, at, at));
                      c.mouseDown (mouse (c, at, at));
                      c.mouseDrag (mouse (c, at.translated (8.0f, 0.0f), at));
                      c.mouseDrag (mouse (c, to, at));
                      c.mouseUp (mouse (c, to, at));
                      if (r.get (P::FadeIn) > 0.5f) ++fade[k];
                      else if (k == 0 && (std::abs (r.get (P::LoopStart) - 0.25f) > 0.01f || std::abs (r.get (P::StartPos) - 0.25f) > 0.01f)) { ++other[k]; if (what.isEmpty()) what << "x " << x << " y " << y << ": Inicio bucle " << r.get (P::LoopStart) << ", Inicio " << r.get (P::StartPos); }
                      else if (std::abs (r.get (P::LoopStart) - 0.25f) > 0.01f || std::abs (r.get (P::StartPos) - 0.25f) > 0.01f) ++other[k];
                  }
          editor.reset();
          check (fade[1] > 0 && fade[0] >= fade[1], "UI-07: coger el asa del fundido mueve el fundido aunque se venga de dos lineas juntas",
                 "puntos en que se mueve el fundido: " + juce::String (fade[0]) + " viniendo de las lineas, " + juce::String (fade[1]) + " viniendo de otro sitio; mueven Inicio o el bucle: " + juce::String (other[0]) + " y " + juce::String (other[1]) + "; " + what);
      } },
    { "EXP-14", []
      {
          // A preview changed for another with the new one ready before the next block, and with a block in between
          double click[2], heard = 1.0;
          const auto quietFile = folder.getChildFile ("casi_silencio.wav");
          {
              Audio t (1, 48000);
              t.clear();
              juce::WavAudioFormat wav;
              if (auto w = writerFor (wav, quietFile, 48000.0, 1, 24)) w->writeFromAudioSampleBuffer (t, 0, 48000);
          }
          for (int k = 0; k < 2; ++k)
          {
              Rig r (48000.0, 1024);
              r.proc.previewFile (sound ("sine"));
              messages (400);
              Audio a = r.run (0.5, {});
              const double steady = corner (a, 0.2, 0.45, 48000.0);
              heard = std::min (heard, (double) a.getMagnitude (0, a.getNumSamples()));       // (27-12-2026: it passed with a preview that did not sound)
              r.proc.previewFile (quietFile);
              Audio first (2, 1);
              if (k == 1) first = r.run (0.04, {});
              messages (400);
              Audio b = r.run (0.3, {});
              // the join between what played and what follows
              const Audio& last = k == 1 ? first : a;
              Audio join (2, 2048);
              for (int ch = 0; ch < 2; ++ch)
              {
                  join.copyFrom (ch, 0, last, ch, last.getNumSamples() - 1024, 1024);
                  join.copyFrom (ch, 1024, b, ch, 0, 1024);
              }
              click[k] = std::max (corner (join, 0.0, 1.0, 48000.0), k == 1 ? corner (first, 0.0, 1.0, 48000.0) : 0.0) / std::max (1.0e-9, steady);
          }
          check (click[0] < 3.0 && click[1] < 3.0 && heard > 0.05, "EXP-14: pasar de un archivo a otro en el Explorador no chasquea", "esquina " + times (click[0]) + " la del propio sonido si el nuevo ya esta leido; " + times (click[1]) + " con un bloque entre medias");
      } },
    { "EST-09", []
      {
          // What Exportar holds the thread of the windows for: the render goes on a thread of its own, and nothing else waits for it
          juce::String detail;
          double worst = 0.0;
          bool all = true;
          for (const int e : { (int) P::EngineRebuild, (int) P::EngineResynth, (int) P::EngineDrone })
          {
              Rig r;
              r.proc.loadSampleNow (sound ("saw"));
              r.set (P::Engine, (float) e);
              r.set (P::AmpR, 10000.0f);
              r.wait();
              r.run (0.1, {});
              const auto file = folder.getChildFile ("exporta_" + juce::String (e) + ".wav");
              file.deleteFile();
              int done = 0;
              juce::String said;
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.exportInBackground (file, 0, 48000.0, 24, [&] (bool ok, const juce::String& error) { done = ok ? 1 : -1; said = error; });
              double held = juce::Time::getMillisecondCounterHiRes() - t0;
              while (done == 0 && juce::Time::getMillisecondCounterHiRes() - t0 < 120000.0)
              {
                  const auto b = juce::Time::getMillisecondCounterHiRes();
                  messages (5);
                  held = std::max (held, juce::Time::getMillisecondCounterHiRes() - b - 5.0);
              }
              worst = std::max (worst, held);
              all = all && done == 1 && file.getSize() > 10000;
              detail << "ABCDEF"[e] << ": " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 2) << " s en hacerse, la ventana parada " << juce::String (held, 1) << " ms" << (done == 1 ? "" : " (falla: " + said + ")") << "; ";
          }
          check (all && worst < 250.0, "EST-09: exportar no detiene las ventanas mas de un cuarto de segundo", detail);
      } },
    { "SEQ-21", []
      {
          const auto playing = [] (Rig& r, double seconds)
          {
              std::set<int> notes;
              for (int i = 0; i < (int) (seconds * 100.0); ++i)
              {
                  r.run (0.01, {});
                  const auto k = r.proc.panelKeys();
                  for (int n = 0; n < 128; ++n) if ((k.playing[(size_t) (n / 64)] >> (n % 64)) & 1u) notes.insert (n);
              }
              juce::String t;
              for (const int n : notes) t << n << " ";
              return t.trim();
          };
          juce::String detail;
          bool same = true;
          struct Case { const char* what; float type; int key; };
          for (const Case& c : { Case { "Menor sobre Do", 2.0f, 60 }, Case { "Mayor sobre Re", 1.0f, 62 } })
          {
              juce::String heard[2];
              for (int arp = 0; arp < 2; ++arp)
              {
                  Rig r;
                  r.proc.loadSampleNow (sound ("sine"));
                  r.wait();
                  r.sustained();
                  r.set (P::KeySource, 0.0f); r.set (P::KeyRoot, 0.0f); r.set (P::KeyScale, 0.0f);
                  r.set (P::ChdOn, 1.0f); r.set (P::ChdType, c.type); r.set (P::ArpOn, (float) arp); r.set (P::ArpSync, 1.0f);
                  r.run (0.2, {});
                  r.run (0.05, { { 0.0, on (1, c.key) } });
                  heard[arp] = playing (r, 3.0);
              }
              same = same && heard[0] == heard[1];
              detail << c.what << ": sin ARP " << heard[0] << ", con ARP " << heard[1] << "; ";
          }
          check (same, "SEQ-21: en Do mayor, el acorde de CHD es el mismo con ARP que sin el", detail);
      } },
    { "SEQ-03", []
      {
          // Chords back to back, a step on each change, the ends of the old chord some samples after the new one's start: which steps take an old note
          juce::String detail;
          int bad[3] {}, changes = 0;
          for (int late = 0; late < 3; ++late)
          {
              const int samples = late == 0 ? 0 : late == 1 ? 2 : 48;
              Rig r (48000.0, 128);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.set (P::AmpR, 5.0f);
              r.set (P::ArpOn, 1.0f); r.set (P::ArpRate, 3.0f); r.set (P::ArpGate, 50.0f); r.set (P::ArpSync, 0.0f);
              r.tempo.bpm = 131.0; r.tempo.playing = true;
              r.proc.setPlayHead (&r.tempo);
              const int chords[2][3] = { { 48, 52, 55 }, { 65, 69, 72 } };
              const double beat = 60.0 / 131.0 * 48000.0;
              Audio buf (4, 128);
              juce::int64 now = 0;
              int played = 0;
              changes = 400;
              const auto end = (juce::int64) (beat * (changes + 1));
              std::set<int> before;
              while (now < end)
              {
                  r.tempo.ppq = (double) now / beat;
                  juce::MidiBuffer m;
                  for (int c = (int) std::max (0.0, (double) now / beat - 1.0); c <= (int) ((double) (now + 128) / beat) && c <= changes; ++c)
                  {
                      const auto start = (juce::int64) std::llround (c * beat);
                      if (c > 0 && start + samples >= now && start + samples < now + 128) for (const int k : chords[(c - 1) & 1]) m.addEvent (off (1, k), (int) (start + samples - now));
                      if (start >= now && start < now + 128) for (const int k : chords[c & 1]) m.addEvent (on (1, k), (int) (start - now));
                  }
                  Audio view (buf.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), 128);
                  view.clear();
                  r.proc.processBlock (view, m);
                  now += 128;
                  if ((now / 128) % 64 == 0) r.proc.serviceMessageThread();
                  // the notes that play a sixteenth into each beat, against the chord held then
                  const double in = std::fmod ((double) now / beat, 1.0);
                  std::set<int> notes;
                  const auto k = r.proc.panelKeys();
                  for (int n = 0; n < 128; ++n) if ((k.playing[(size_t) (n / 64)] >> (n % 64)) & 1u) notes.insert (n);
                  if (in > 0.1 && in < 0.4)
                  {
                      const int c = (int) ((double) now / beat);
                      bool wrong = false;
                      for (const int n : notes) { ++played; wrong = wrong || std::none_of (std::begin (chords[c & 1]), std::end (chords[c & 1]), [n] (int q) { return q == n; }); }
                      if (wrong) before.insert (c);
                  }
              }
              bad[late] = (int) before.size();
              detail << "finales " << samples << " muestras tarde: " << bad[late] << " de " << changes << " cambios con una nota del acorde anterior" << (played == 0 ? " (NO SUENA NADA)" : "") << "; ";
              r.proc.setPlayHead (nullptr);
          }
          check (bad[1] == 0 && bad[2] == 0, "SEQ-03: ARP con acordes seguidos: al cambiar no toca una nota del acorde anterior", detail);
      } },
    { "MOT2-11", []
      {
          // Engine F removed right after a block while a chord sounds, with Trozo ONE SHOT; each removal is counted, so that a crash says how many it took
          for (int i = 0; i < 40; ++i)
          {
              auto r = std::make_unique<Rig> (48000.0, 512);
              r->proc.loadSampleNow (sound ("kick"));
              r->set (P::Engine, (float) P::EngineDrone);
              r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopKind, (float) P::LoopSlice); r->set (P::SliceShot, 1.0f);
              r->wait();
              r->run (0.2, {});
              std::vector<Event> chord;
              for (int k = 0; k < 10; ++k) chord.push_back ({ 0.0, on (1, 36 + k) });
              r->run (0.3 + 0.013 * i, chord);
              std::printf ("  quitado %d\n", i + 1);
              std::fflush (stdout);
              r.reset();
          }
          check (true, "MOT2-11: quitar el plugin con F y trozos sonando, 40 veces", "sin cierre");
      } },
    { "MOT2-11C", []
      {
          // Engine F removed right after a block while a chord sounds, without ONE SHOT (the control); each removal is counted, so that a crash says how many it took
          for (int i = 0; i < 40; ++i)
          {
              auto r = std::make_unique<Rig> (48000.0, 512);
              r->proc.loadSampleNow (sound ("kick"));
              r->set (P::Engine, (float) P::EngineDrone);
              r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopKind, (float) P::LoopSlice); r->set (P::SliceShot, 0.0f);
              r->wait();
              r->run (0.2, {});
              std::vector<Event> chord;
              for (int k = 0; k < 10; ++k) chord.push_back ({ 0.0, on (1, 36 + k) });
              r->run (0.3 + 0.013 * i, chord);
              std::printf ("  quitado %d\n", i + 1);
              std::fflush (stdout);
              r.reset();
          }
          check (true, "MOT2-11C: quitar el plugin con F y trozos sonando, 40 veces", "sin cierre");
      } },
    { "CARGA", []
      {
          // The files of REANIMA_ESTRES_ARCHIVO (several, with |), each with each engine: does the load end, how many times is it analysed?
          juce::StringArray names;
          names.addTokens (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_ARCHIVO", {}), "|", "");
          for (const auto& name : names)
              for (int e = 0; e < 6; ++e)
              {
                  Rig r;
                  r.set (P::Engine, (float) e);
                  messages (50);
                  r.wait();
                  const auto t0 = juce::Time::getMillisecondCounterHiRes();
                  r.proc.loadSample (juce::File (name));
                  int seen = 0, lit = 0;
                  const void* last = nullptr;
                  bool was = false;
                  double ended = -1.0;
                  while (juce::Time::getMillisecondCounterHiRes() - t0 < 40000.0)
                  {
                      juce::Thread::sleep (2);
                      r.proc.serviceMessageThread();
                      const auto d = r.proc.getSample();
                      if (d.get() != last) { last = d.get(); ++seen; }
                      const bool now = r.proc.isLoading();
                      lit += now && ! was ? 1 : 0;
                      was = now;
                      if (! now && ended < 0.0) ended = juce::Time::getMillisecondCounterHiRes() - t0;
                      if (now) ended = -1.0;
                      if (ended >= 0.0 && juce::Time::getMillisecondCounterHiRes() - t0 > ended + 3000.0) break;
                  }
                  const auto d = r.proc.getSample();
                  check (ended >= 0.0, "CARGA: " + juce::File (name).getFileName() + ", motor " + juce::String::charToString ((juce::juce_wchar) ('A' + e)) + ": acaba de cargar",
                         (ended >= 0.0 ? "en " + juce::String (ended / 1000.0, 1) + " s" : juce::String ("no acaba en 40 s")) + ", " + juce::String (seen) + " analisis distintos, " + juce::String (lit) + " veces analizando"
                         + (d != nullptr ? ", " + juce::String (d->length) + " muestras" + (d->forAllEngines ? "" : ", sin los demas motores") : juce::String (", sin sample")) + "; aviso: " + r.proc.takeLoadError());
              }
      } },
    { "RUIDO-48", []
      {
          // How long healthy noises take to load: steady, falling (a cymbal) and filtered. Nothing is damaged here.
          const double rate = 48000.0;
          for (int kind = 0; kind < 3; ++kind)
          {
              const char* const names[] = { "ruido constante", "ruido que cae (platillo)", "ruido con volumen que sube y baja 6 veces por segundo" };
              const int n = (int) (rate * 1.2);
              Audio t (2, n);
              juce::Random rng (7 + kind);
              for (int i = 0; i < n; ++i)
                  for (int ch = 0; ch < 2; ++ch)
                      t.setSample (ch, i, (float) ((rng.nextFloat() - 0.5f) * (kind == 1 ? std::exp (-3.0 * i / rate) : kind == 2 ? 0.6 + 0.4 * std::sin (6.0 * 6.2832 * i / rate) : 1.0)));
              const auto file = folder.getChildFile ("ruido" + juce::String (kind) + ".wav");
              juce::WavAudioFormat wav;
              if (auto w = writerFor (wav, file, rate, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
              Rig r (rate, 128);
              messages (50);
              r.wait();
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSample (file);
              const bool done = r.wait (300000);
              const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              check (done && s < 10.0, juce::String ("RUIDO: ") + names[kind] + ", 1,2 s a " + juce::String (rate / 1000.0, 1) + " kHz, carga en menos de 10 s", done ? juce::String (s, 1) + " s" : juce::String ("no acaba en 300 s"));
              std::fflush (stdout);
              if (! done) { std::fflush (stdout); std::_Exit (1); }
          }
      } },
    { "RUIDO-96", []
      {
          // How long healthy noises take to load: steady, falling (a cymbal) and filtered. Nothing is damaged here.
          const double rate = 96000.0;
          for (int kind = 0; kind < 3; ++kind)
          {
              const char* const names[] = { "ruido constante", "ruido que cae (platillo)", "ruido con volumen que sube y baja 6 veces por segundo" };
              const int n = (int) (rate * 1.2);
              Audio t (2, n);
              juce::Random rng (7 + kind);
              for (int i = 0; i < n; ++i)
                  for (int ch = 0; ch < 2; ++ch)
                      t.setSample (ch, i, (float) ((rng.nextFloat() - 0.5f) * (kind == 1 ? std::exp (-3.0 * i / rate) : kind == 2 ? 0.6 + 0.4 * std::sin (6.0 * 6.2832 * i / rate) : 1.0)));
              const auto file = folder.getChildFile ("ruido" + juce::String (kind) + ".wav");
              juce::WavAudioFormat wav;
              if (auto w = writerFor (wav, file, rate, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
              Rig r (rate, 128);
              messages (50);
              r.wait();
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSample (file);
              const bool done = r.wait (300000);
              const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              check (done && s < 10.0, juce::String ("RUIDO: ") + names[kind] + ", 1,2 s a " + juce::String (rate / 1000.0, 1) + " kHz, carga en menos de 10 s", done ? juce::String (s, 1) + " s" : juce::String ("no acaba en 300 s"));
              std::fflush (stdout);
              if (! done) { std::fflush (stdout); std::_Exit (1); }
          }
      } },
    { "CLIC-48", []
      {
          // A held note of 1.2 s, clean and with one-sample clicks in it: how long it takes to load
          const double rate = 48000.0;
          for (int clicks = 0; clicks < 4; ++clicks)
          {
              const int n = (int) (rate * 1.2);
              Audio t (2, n);
              for (int i = 0; i < n; ++i)
              {
                  double v = 0.0;
                  const double level[] = { 0.1, 0.3, 0.17, 0.08 };
                  for (int h = 0; h < 4; ++h) v += level[h] * std::sin (6.283185307 * 370.0 * (h + 1) * i / rate);
                  for (int ch = 0; ch < 2; ++ch) t.setSample (ch, i, (float) v);
              }
              const double places[] = { 0.41, 0.77, 0.93 };
              for (int k = 0; k < clicks; ++k) t.setSample (0, (int) (places[k] * rate), 0.98f);
              const auto file = folder.getChildFile ("clic" + juce::String (clicks) + ".wav");
              juce::WavAudioFormat wav;
              if (auto w = writerFor (wav, file, rate, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
              Rig r (48000.0, 128);
              messages (50);
              r.wait();
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSample (file);
              const bool done = r.wait (240000);
              const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              check (done && s < 15.0, "CLIC: nota de 1,2 s a " + juce::String (rate / 1000.0, 1) + " kHz con " + juce::String (clicks) + " chasquidos, carga en menos de 15 s", done ? juce::String (s, 1) + " s" : juce::String ("no acaba en 240 s"));
              std::fflush (stdout);
              if (! done) std::_Exit (1);
          }
      } },
    { "CLIC-96", []
      {
          // A held note of 1.2 s, clean and with one-sample clicks in it: how long it takes to load
          const double rate = 96000.0;
          for (int clicks = 0; clicks < 4; ++clicks)
          {
              const int n = (int) (rate * 1.2);
              Audio t (2, n);
              for (int i = 0; i < n; ++i)
              {
                  double v = 0.0;
                  const double level[] = { 0.1, 0.3, 0.17, 0.08 };
                  for (int h = 0; h < 4; ++h) v += level[h] * std::sin (6.283185307 * 370.0 * (h + 1) * i / rate);
                  for (int ch = 0; ch < 2; ++ch) t.setSample (ch, i, (float) v);
              }
              const double places[] = { 0.41, 0.77, 0.93 };
              for (int k = 0; k < clicks; ++k) t.setSample (0, (int) (places[k] * rate), 0.98f);
              const auto file = folder.getChildFile ("clic" + juce::String (clicks) + ".wav");
              juce::WavAudioFormat wav;
              if (auto w = writerFor (wav, file, rate, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
              Rig r (48000.0, 128);
              messages (50);
              r.wait();
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSample (file);
              const bool done = r.wait (240000);
              const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              check (done && s < 15.0, "CLIC: nota de 1,2 s a " + juce::String (rate / 1000.0, 1) + " kHz con " + juce::String (clicks) + " chasquidos, carga en menos de 15 s", done ? juce::String (s, 1) + " s" : juce::String ("no acaba en 240 s"));
              std::fflush (stdout);
              if (! done) std::_Exit (1);
          }
      } },
    { "CARGA-LARGA", []
      {
          Rig r;
          messages (50);
          r.wait();
          const auto t0 = juce::Time::getMillisecondCounterHiRes();
          r.proc.loadSample (juce::File (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_ARCHIVO", {})));
          const bool done = r.wait (1500000);
          check (done, "CARGA-LARGA: acaba algun dia", (done ? "en " : "no en ") + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 0) + " s");
          if (! done) { std::fflush (stdout); std::_Exit (1); }
      } },
    { "TIEMPO", []
      {
          // One healthy synthetic note, as REANIMA_CASO says ("rate bits hz seconds dither"): how long it takes to load
          juce::StringArray c;
          c.addTokens (juce::SystemStats::getEnvironmentVariable ("REANIMA_CASO", "48000 16 220 1.2 0"), " ", "");
          const double rate = c[0].getDoubleValue(), hz = c[2].getDoubleValue(), seconds = c[3].getDoubleValue();
          const int bits = c[1].getIntValue(), n = (int) (rate * seconds);
          const bool dither = c[4].getIntValue() != 0;
          Audio t (2, n);
          juce::Random rng (3);
          for (int i = 0; i < n; ++i)
          {
              double v = 0.0;
              const double level[] = { 0.1, 0.3, 0.17, 0.08 };
              const double vibrato = c[5].getDoubleValue();           // depth in radians per harmonic (0: none), 5.5 a second, with the shape of a voice
              if (vibrato > 0.0)
                  for (int h = 1; h <= 40 && h * hz < 0.45 * rate; ++h)
                  {
                      const double f = h * hz, shape = std::exp (-std::pow ((f - 700.0) / 250.0, 2.0)) + 0.6 * std::exp (-std::pow ((f - 1200.0) / 300.0, 2.0)) + 0.15 / h;
                      v += 0.25 * shape * std::sin (6.283185307179586 * hz * h * i / rate + vibrato * std::sin (6.283185307179586 * 5.5 * i / rate) * h);
                  }
              else
                  for (int h = 0; h < 4; ++h) v += level[h] * std::sin (6.283185307179586 * hz * (h + 1) * i / rate);
              for (int ch = 0; ch < 2; ++ch) t.setSample (ch, i, (float) (v + (dither ? (rng.nextDouble() - rng.nextDouble()) / 32768.0 : 0.0)));
          }
          const auto file = folder.getChildFile ("nota.wav");
          juce::WavAudioFormat wav;
          if (auto w = writerFor (wav, file, rate, 2, bits)) w->writeFromAudioSampleBuffer (t, 0, n);
          Rig r (48000.0, 128);
          messages (50);
          r.wait();
          const auto t0 = juce::Time::getMillisecondCounterHiRes();
          r.proc.loadSample (file);
          const bool done = r.wait (240000);
          const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
          check (done && s < 15.0, "TIEMPO: " + c.joinIntoString (" ") + " carga en menos de 15 s", juce::String (s, 1) + (done ? " s" : " s y no ha acabado"));
          if (! done) { std::fflush (stdout); std::_Exit (1); }
      } },
    { "LISTA", []
      {
          // Real files (a text file with one path a line, REANIMA_ESTRES_LISTA), only read: how long each takes to load, against its length
          juce::StringArray files;
          juce::File (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_LISTA", {})).readLines (files);
          int slow = 0, total = 0;
          for (const auto& name : files)
          {
              if (name.trim().isEmpty()) continue;
              Rig r;
              r.wait();
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSample (juce::File (name.trim()));
              const bool done = r.wait (180000);
              const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              const auto d = r.proc.getSample();
              ++total;
              slow += s > 15.0 ? 1 : 0;
              std::printf ("%7.1f s%s | %5.2f s de audio a %.0f Hz | %s nota %.1f | %s\n", s, done ? "" : " (SIN ACABAR)", d != nullptr ? d->length / d->sampleRate : 0.0, d != nullptr ? d->sampleRate : 0.0,
                           d != nullptr && d->pitched ? "con" : "sin", d != nullptr ? (double) d->rootMidi : 0.0, juce::File (name.trim()).getFileName().toRawUTF8());
              std::fflush (stdout);
              if (! done) std::_Exit (1);
          }
          check (slow == 0, "LISTA: cada sample real carga en menos de 15 s", juce::String (slow) + " de " + juce::String (total) + " tardan mas");
      } },
    { "UI-06", []
      {
          // FX as the window shows it, an empty slot chosen, the die of FX: is the chosen slot's editor there when its effect is, and only then?
          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          FxPage page (r.proc);
          page.setInline (true);
          page.addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks);     // out of the screen: its timer only works when shown
          page.setBounds (-4000, -4000, 1200, 520);
          page.setVisible (true);
          page.setInlineBounds ({ -4000, -4000, 1200, 520 });
          messages (300);
          Section* editor = nullptr;
          for (auto* c : page.getChildren()) if (auto* q = dynamic_cast<Section*> (c); q != nullptr && dynamic_cast<MasterPanel*> (c) == nullptr) editor = q;      // the last of them but MASTER, after the three chains
          if (editor == nullptr || ! page.isShowing()) { check (false, "UI-06: (la prueba no encuentra el editor)", ""); return; }
          int wrong = 0, rolls = 0, hidden = 0, empty = 0, fixedBySelecting = 0, appears = 0, goes = 0;
          bool had = false;
          for (; rolls < 30; ++rolls)
          {
              const int slot = page.getSelected();
              r.set (P::fxType (slot), 0.0f);
              r.set (P::fxOn (slot), 0.0f);
              messages (400);
              had = false;
              if (auto* die = dynamic_cast<juce::Button*> (find (page, [] (juce::Component& c) { return c.getComponentID() == "fx-dice"; }))) die->triggerClick();        // the button: it is its own watch that updates the editor
              else { check (false, "UI-06: (la prueba no encuentra el dado)", ""); return; }
              messages (40);
              for (int i = 0; i < 200 && r.proc.isRolling (Dice::Effects); ++i) { messages (20); r.proc.serviceMessageThread(); }
              messages (500);
              const bool effect = juce::roundToInt (r.get (P::fxType (slot))) != Fx::Empty;
              appears += effect && ! had ? 1 : 0;
              goes += had && ! effect ? 1 : 0;
              had = effect;
              if (effect != editor->isVisible())
              {
                  std::printf ("  ranura %d de tipo %d; ahora elegida la %d, de tipo %d\n", slot, juce::roundToInt (r.get (P::fxType (slot))), page.getSelected(), juce::roundToInt (r.get (P::fxType (page.getSelected()))));
                  ++wrong;
                  hidden += effect ? 1 : 0;
                  empty += effect ? 0 : 1;
                  page.select (slot == 0 ? 1 : 0);
                  page.select (slot);
                  fixedBySelecting += (effect == editor->isVisible()) ? 1 : 0;
              }
          }
          page.removeFromDesktop();
          check (wrong == 0, "UI-06: tras el dado de FX, el editor del efecto elegido se ve cuando hay efecto y solo entonces",
                 "de " + juce::String (rolls) + " tiradas (en " + juce::String (appears) + " aparece un efecto en la ranura vacia y en " + juce::String (goes) + " desaparece): " + juce::String (hidden) + " con efecto y sin editor, " + juce::String (empty) + " con el hueco abierto y sin efecto; elegir otra ranura y volver lo arregla " + juce::String (fixedBySelecting) + " de " + juce::String (wrong));
      } },
   #if HAS_SHARED_SETTINGS
    { "UI-03", []
      {
          // Two programs with Reanima open: two readers of the same settings file, each with what it read when it started, as in two processes
          const auto file = [] { juce::PropertiesFile::Options o; o.applicationName = "ReanimaPrueba"; o.folderName = "Blackpanda/ReanimaPrueba"; o.filenameSuffix = ".settings"; return std::make_unique<SharedSettings> (o); };
          { auto f = file(); f->clear(); f->save(); }
          auto one = file(), two = file();
          one->getValue ("x"); two->getValue ("x");
          // as PresetBar does: settings() takes in what is on disk, and the list is read, changed and written
          one->refresh(); PresetUsage (*one).setFavourite ("Favorito del Live", true);
          two->refresh(); PresetUsage (*two).setFavourite ("Favorito del Standalone", true);
          auto later = file();
          const auto kept = PresetUsage (*later).favourites();
          // and by turns, from two threads: nobody's is lost, and something taken off stays off
          {
              auto x = file(), y = file();
              std::thread other ([&] { for (int i = 0; i < 40; ++i) y->setValue ("y" + juce::String (i), i); });
              for (int i = 0; i < 40; ++i) x->setValue ("x" + juce::String (i), i);
              other.join();
              x->refresh(); x->removeValue ("y3"); y->refresh(); y->setValue ("ultimo", 1);
              auto z = file(); int lost = 0;
              for (int i = 0; i < 40; ++i) lost += (z->containsKey ("x" + juce::String (i)) ? 0 : 1) + (i != 3 && ! z->containsKey ("y" + juce::String (i)) ? 1 : 0);
              check (lost == 0 && ! z->containsKey ("y3"), "UI-03: dos programas guardando a la vez", juce::String (lost) + " perdidos de 79; lo quitado " + (z->containsKey ("y3") ? "vuelve" : "sigue quitado"));
          }
          check (kept.size() == 2, "UI-03: lo guardado por un programa sigue ahi cuando guarda el otro", "quedan " + juce::String (kept.size()) + " de 2: " + kept.joinIntoString (", "));
      } },
   #endif
    { "UI-01", []
      {
          // A source of the matrix dropped on a knob of the Nueva: is the message seen?
          Rig r;
          r.proc.loadSampleNow (sound ("sine"));
          r.wait();
          std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditorAndMakeActive());
          editor->setTopLeftPosition (-6000, -6000);
          editor->addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks);
          editor->setVisible (true);
          editor->setTopLeftPosition (-6000, -6000);
          messages (800);
          int dropped = 0, seen = 0, made = 0;
          std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
          {
              for (int i = 0; i < c.getNumChildComponents() && dropped < 3; ++i)
              {
                  auto* child = c.getChildComponent (i);
                  if (! child->isVisible()) continue;
                  if (auto* target = dynamic_cast<juce::DragAndDropTarget*> (child); target != nullptr && child->isShowing())
                  {
                      const juce::DragAndDropTarget::SourceDetails d (ModDrag::description (1 + dropped), child, { 4, 4 });
                      if (target->isInterestedInDragSource (d))
                      {
                          target->itemDropped (d);
                          ++dropped;
                          messages (150);
                          std::function<void (juce::Component&)> look = [&] (juce::Component& q)
                          {
                              if (dynamic_cast<juce::BubbleMessageComponent*> (&q) != nullptr) { made = 1; seen += q.isShowing() ? 1 : 0; }
                              for (auto* k : q.getChildren()) look (*k);
                          };
                          look (*editor);
                          continue;
                      }
                  }
                  walk (*child);
              }
          };
          walk (*editor);
          const bool shown = editor->isShowing();
          editor->removeFromDesktop();
          if (dropped == 0 || made == 0 || ! shown) { check (false, "UI-01: (la prueba no llega a soltar o no hay mensaje)", juce::String (dropped) + " " + juce::String (made) + " " + juce::String ((int) shown)); return; }
          check (seen == dropped, "UI-01: el mensaje de la matriz se ve al soltar una fuente en un mando", "de " + juce::String (dropped) + " veces se ve " + juce::String (seen));
      } },
    { "EST-26", []
      {
          // A project saved with no sample, opened after the instance has already put its demo
          juce::MemoryBlock empty;
          { Rig r; r.proc.getStateInformation (empty); }
          ReanimaProcessor::offerDemo = true;
          juce::String before, after;
          {
              Rig r;
              for (int i = 0; i < 4000 && r.proc.getSample() == nullptr; ++i) { messages (20); r.proc.serviceMessageThread(); }
              before = r.proc.getSample() != nullptr ? "con la demo" : "sin nada";
              r.proc.setStateInformation (empty.getData(), (int) empty.getSize());
              r.wait();
              messages (1500);
              r.wait();
              after = r.proc.getSample() != nullptr ? "con la demo" : "sin nada";
          }
          ReanimaProcessor::offerDemo = false;
          check (before == "con la demo" && after == "sin nada", "EST-26: un proyecto guardado sin sample se abre sin sample", "antes de abrirlo " + before + "; despues " + after);
      } },
    { "SEQ-04", []
      {
          // Chords that change on the beat with an ARP, with a tempo that ramps inside the blocks, or a host that rounds the note up a sample
          juce::String detail;
          int worst = 0;
          for (const int mode : { 0, 1, 2, 3, 4, 5 })
          {
              const int block = mode == 0 ? 512 : mode == 1 ? 512 : mode == 2 ? 1024 : mode == 3 ? 2048 : 512;
              const bool ramp = mode >= 1 && mode <= 3;
              const int round = mode == 5 ? 1 : 0;           // 0 to 3: the sample nearest to the beat; 4: the first one not before it; 5: one after the nearest
              Rig r (48000.0, block);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              r.set (P::AmpR, 5.0f);
              r.set (P::ArpOn, 1.0f); r.set (P::ArpRate, 3.0f); r.set (P::ArpGate, 50.0f); r.set (P::ArpSync, 0.0f);
              r.tempo.playing = true;
              r.proc.setPlayHead (&r.tempo);
              const int chords[2][3] = { { 48, 52, 55 }, { 65, 69, 72 } };
              Audio buf (4, block);
              const auto bpmAt = [&] (double seconds) { if (! ramp) return 131.0; const double t = std::fmod (seconds, 4.0); return t < 2.0 ? 140.0 - 20.0 * t : 60.0 + 20.0 * t; };
              double ppq = 0.0;
              std::set<int> before;
              const int changes = 200;
              for (juce::int64 now = 0; ppq < changes; now += block)
              {
                  r.tempo.ppq = ppq;
                  r.tempo.bpm = bpmAt ((double) now / 48000.0);
                  juce::MidiBuffer m;
                  double end = ppq;
                  for (int i = 0; i < block; ++i)
                  {
                      const double next = end + bpmAt ((double) (now + i) / 48000.0) / 60.0 / 48000.0;
                      const bool first = now == 0 && i == 0;
                      if (first || std::floor (next) > std::floor (end))          // the beat falls between this sample and the next
                      {
                          const int c = first ? 0 : (int) std::floor (next);
                          const bool nearer = std::floor (next) - end < next - std::floor (next);
                          const int at = std::min (block - 1, first ? 0 : (mode != 4 && nearer ? i : i + 1) + round);
                          if (c > 0) for (const int k : chords[(c - 1) & 1]) m.addEvent (off (1, k), at);
                          for (const int k : chords[c & 1]) m.addEvent (on (1, k), at);
                      }
                      end = next;
                  }
                  Audio view (buf.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), block);
                  view.clear();
                  r.proc.processBlock (view, m);
                  ppq = end;
                  if ((now / block) % 32 == 0) r.proc.serviceMessageThread();
                  const double in = std::fmod (ppq, 1.0);
                  if (in > 0.1 && in < 0.45)
                  {
                      const auto k = r.proc.panelKeys();
                      const int c = (int) ppq;
                      for (int n = 0; n < 128; ++n)
                          if (((k.playing[(size_t) (n / 64)] >> (n % 64)) & 1u) && std::none_of (std::begin (chords[c & 1]), std::end (chords[c & 1]), [n] (int q) { return q == n; })) before.insert (c);
                  }
              }
              worst = std::max (worst, (int) before.size());
              detail << (mode == 0 ? "tempo fijo" : ramp ? "tempo que sube y baja" : mode == 4 ? "tempo fijo, el programa redondea hacia arriba" : "tempo fijo, notas una muestra tarde") << ", bloque " << block << ": " << (int) before.size() << " de " << changes << "; ";
          }
          check (worst == 0, "SEQ-04: ARP con cambio de acorde en el tiempo: el paso toca el acorde nuevo", detail);
      } },
    { "EXP-09", []
      {
          // The disk of a library goes away while it is being read again: a drive letter of its own (subst), taken out as a disk pulled out
          const auto real = folder.getChildFile ("discoreal");
          juce::String letter;
          for (const char c : juce::String ("YXWVUTS").toStdString()) if (! juce::File (juce::String::charToString ((juce::juce_wchar) c) + ":\\").exists()) { letter = juce::String::charToString ((juce::juce_wchar) c) + ":"; break; }
          const juce::File root (letter + "\\");
          juce::MemoryBlock data;
          sound ("tiny").loadFileAsData (data);
          const int total = 6000;
          for (int i = 0; i < total; ++i)
          {
              const auto sub = real.getChildFile ("pack_" + juce::String (i / 100));
              if (i % 100 == 0) sub.createDirectory();
              sub.getChildFile ("Kick " + juce::String (i) + ".wav").replaceWithData (data.getData(), data.getSize());
          }
          const auto shell = [] (const juce::String& c) { juce::ChildProcess p; p.start ("cmd.exe /c " + c); p.waitForProcessToFinish (10000); };
          const auto join = [&] { shell ("subst " + letter + " \"" + real.getFullPathName() + "\""); };
          const auto part = [&] { shell ("subst " + letter + " /D"); };          // only the letter: the folder stays
          join();
          std::printf ("  enlace hecho: %d, dentro %d carpetas\n", (int) root.isDirectory(), root.getNumberOfChildFiles (juce::File::findDirectories));
          Catalog::Catalogue c;
          c.setCacheFolder (folder.getChildFile ("cache_disco"));
          c.addLibrary (root, "disco", false);
          c.setActive (true);
          const auto until = [&] (auto f, int ms) { const auto t0 = juce::Time::getMillisecondCounter(); while (! f() && juce::Time::getMillisecondCounter() - t0 < (juce::uint32) ms) juce::Thread::sleep (2); return f(); };
          if (! until ([&] { return c.totalFiles() >= total; }, 200000)) { check (false, "EXP-09: (la prueba no llega a leer la carpeta)", juce::String (c.totalFiles())); c.setActive (false); part(); return; }
          juce::String seen;
          int cutShort = 0;
          for (const int wait : { 5, 15, 30, 60, 100, 160, 250 })
          {
              c.rescan (0);
              juce::Thread::sleep (wait);
              part();
              until ([&] { const auto l = c.libraries(); return l[0].state != Catalog::Library::Scanning && l[0].state != Catalog::Library::Waiting; }, 60000);
              juce::Thread::sleep (300);
              const auto l = c.libraries();
              const int left = c.totalFiles();
              seen << wait << " ms: " << left << " de " << total << (l[0].state == Catalog::Library::Missing ? " (no esta)" : l[0].state == Catalog::Library::UpToDate ? " (al dia)" : " (otro estado)") << "; ";
              cutShort += left < total && l[0].state != Catalog::Library::Missing ? 1 : 0;
              join();
              c.rescan (0);
              until ([&] { return c.totalFiles() >= total; }, 60000);
          }
          c.setActive (false);
          juce::Thread::sleep (200);
          part();
          check (cutShort == 0, "EXP-09: un disco que desaparece a mitad de la lectura no borra lo que se sabia de el", seen);
      } },
    { "FX-11", []
      {
          // Alone in the computer: the block in which a Delay that has sounded is switched on again, against a usual one; the best of 8 tries
          for (const double rate : { 48000.0, 96000.0, 192000.0 })
          {
              Rig r (rate, 64);
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.sustained();
              fx (r, 0, Fx::Delay, {}, 0.5f);
              r.run (0.3, { { 0.05, on (1, 60) } });
              double again = 1.0e9, usual = 1.0e9;
              Audio b (4, 64);
              Audio v (b.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), 64);
              const auto time = [&] { juce::MidiBuffer m; v.clear(); const auto t = juce::Time::getMillisecondCounterHiRes(); r.proc.processBlock (v, m); return juce::Time::getMillisecondCounterHiRes() - t; };
              for (int tries = 0; tries < 8; ++tries)
              {
                  r.run (0.5, {});
                  for (int i = 0; i < 50; ++i) usual = std::min (usual, time());
                  r.set (P::fxOn (0), 0.0f);
                  r.run (0.2, {});
                  r.set (P::fxOn (0), 1.0f);
                  double peak = 0.0;
                  for (int i = 0; i < 200; ++i) peak = std::max (peak, time());
                  again = std::min (again, peak);
              }
              const double room = 1000.0 * 64 / rate;
              check (again < room * 0.5, "FX-11: encender otra vez un Delay cabe en su bloque (" + juce::String (rate / 1000.0, 0) + " kHz, 64 muestras)",
                     "el bloque peor tarda " + juce::String (again, 3) + " ms; uno normal, " + juce::String (usual, 3) + " ms; el bloque dura " + juce::String (room, 3) + " ms");
          }
      } },
    { "MOT2-02", []
      {
          // Alone in the computer, in real time: engine F as it comes, eight notes struck together; how much of its block the audio thread takes
          juce::String detail;
          double worstOf[2] {};
          for (const int block : { 64, 128, 256, 512 })
              for (const int thread : { 1, 0 })
              {
                  SynthEngine::setDroneThread (thread != 0);
                  Rig r (48000.0, block);
                  r.proc.loadSampleNow (sound ("pad"));
                  r.set (P::Engine, (float) P::EngineDrone);
                  r.wait();
                  Audio b (4, block);
                  Audio v (b.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), block);
                  std::vector<double> cost;
                  auto due = juce::Time::getMillisecondCounterHiRes();
                  const double room = 1000.0 * block / 48000.0;
                  for (int i = 0; i * room < 4000.0; ++i)
                  {
                      juce::MidiBuffer m;
                      if (i == 20) for (int k = 0; k < 8; ++k) m.addEvent (on (1, 48 + 2 * k), 0);
                      v.clear();
                      while (juce::Time::getMillisecondCounterHiRes() < due) juce::Thread::yield();
                      const auto t = juce::Time::getMillisecondCounterHiRes();
                      r.proc.processBlock (v, m);
                      if (i * room > 1000.0) cost.push_back ((juce::Time::getMillisecondCounterHiRes() - t) / room);
                      due += room;
                  }
                  std::sort (cost.begin(), cost.end());
                  double sum = 0.0;
                  for (const double c : cost) sum += c;
                  const auto at = [&] (double q) { return 100.0 * cost[(size_t) (q * (double) (cost.size() - 1))]; };
                  detail << block << (thread ? " con ayudante" : " sin") << ": media " << juce::String (100.0 * sum / (double) cost.size(), 1) << " %, mediana " << juce::String (at (0.5), 1) << " %, 99 de 100 " << juce::String (at (0.99), 1) << " %, peor " << juce::String (at (1.0), 1) << " %; ";
                  if (block == 512) worstOf[thread] = at (0.99);
              }
          SynthEngine::setDroneThread (true);
          check (worstOf[1] < worstOf[0] * 0.6, "MOT2-02: con el hilo ayudante, los picos de F en el hilo de audio bajan tambien con 512 muestras", detail);
      } },
    { "SILENCIO", []
      {
          // Samples whose two channels add up to nothing, or shorter than 64 samples, with each engine: does the load end?
          juce::String detail;
          int endless = 0;
          const auto load = [] (Rig& r, const char* name, int ms) { const auto t0 = juce::Time::getMillisecondCounterHiRes(); r.proc.loadSampleNow (sound (name)); const bool done = r.wait (ms); return done ? (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 : -1.0; };
          for (const char* name : { "silence", "antiphase", "tiny", "one_sample" })
          {
              detail << name << ": ";
              for (int e = 0; e <= (int) P::EngineDrone; ++e)
              {
                  Rig r;
                  r.set (P::Engine, (float) e);
                  r.wait();
                  const double s = load (r, name, 3500);
                  endless += s < 0.0 ? 1 : 0;
                  detail << (char) ('A' + e) << (s < 0.0 ? " no acaba" : " " + juce::String (s, 1) + " s") << (e < (int) P::EngineDrone ? ", " : "; ");
              }
              std::printf ("  %s\n", detail.toRawUTF8());
              std::fflush (stdout);
          }
          // and meanwhile, another Reanima of the same project
          double alone = 0.0, beside = 0.0;
          { Rig r; alone = load (r, "sine", 60000); }
          {
              std::vector<std::unique_ptr<Rig>> stuck;          // (not on the stack: three do not fit)
              for (int k = 0; k < 3; ++k) { stuck.push_back (std::make_unique<Rig>()); stuck.back()->set (P::Engine, (float) P::EngineReenvelope); stuck.back()->wait(); load (*stuck.back(), "silence", 300); }
              Rig r;
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSampleNow (sound ("sine"));
              while (r.proc.isLoading() && juce::Time::getMillisecondCounterHiRes() - t0 < 60000.0) { for (auto& q : stuck) q->proc.serviceMessageThread(); r.proc.serviceMessageThread(); juce::Thread::sleep (1); }
              beside = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
          }
          detail << "otro Reanima carga un seno en " << juce::String (alone, 1) << " s, y en " << juce::String (beside, 1) << " s con tres atascados al lado";
          check (endless == 0, "SILENCIO: un sample que suma cero o muy corto acaba de cargar en todos los motores", detail);
      } },
    { "DESTINOS", []
      {
          // The four destinations of the matrix that the old table never saw act, each where it should be heard: the wheel full on it, against the wheel at 0
          struct Case { const char* name; int dest, engine; const char* file; std::function<void (Rig&)> set; };
          const std::vector<Case> cases {
              { "Dry/Wet filtro", P::DstFltMix, P::EngineRebuild, "saw", [] (Rig& r) { r.set (P::FltOn, 1.0f); r.set (P::FltFreq, 300.0f); r.set (P::FltMix, 0.0f); } },
              { "Mezcla gran. (A)", P::DstGrainBlend, P::EngineRebuild, "saw", [] (Rig& r) { r.set (P::SustainMode, 1.0f); r.set (P::GrainBlend, 0.0f); } },
              { "Mezcla gran. (B)", P::DstGrainBlend, P::EngineReenvelope, "saw", [] (Rig& r) { r.set (P::SustainMode, 1.0f); r.set (P::GrainBlend, 0.0f); } },
              { "Mezcla gran. (D)", P::DstGrainBlend, P::EngineHybrid, "saw", [] (Rig& r) { r.set (P::SustainMode, 1.0f); r.set (P::GrainBlend, 0.0f); } },
              { "Mezcla gran. (E)", P::DstGrainBlend, P::EngineGranular, "saw", [] (Rig& r) { r.set (P::GrainBlend, 0.0f); } },
              { "Estereo (F)", P::DstDroneWidth, P::EngineDrone, "noise", [] (Rig& r) { r.set (P::DroneWidth, 0.0f); } },
              { "ARP Densidad", P::DstArpDensity, P::EngineRebuild, "pluck", [] (Rig& r) { r.set (P::ArpOn, 1.0f); r.set (P::ArpSync, 1.0f); r.set (P::ArpRate, 6.0f); r.set (P::ArpDensity, -60.0f); } },
          };
          juce::String detail, dead;
          for (const auto& c : cases)
          {
              const auto play = [&] (int wheel)
              {
                  auto r = std::make_unique<Rig>();
                  r->proc.engine.keySeeds.store (true);
                  r->proc.loadSampleNow (sound (c.file));
                  r->set (P::Engine, (float) c.engine);
                  r->wait();
                  r->sustained();
                  c.set (*r);
                  r->set (P::M1Src, (float) P::SrcModWheel); r->set (P::M1Dst, (float) c.dest); r->set (P::M1Amt, 1.0f);
                  r->wait();
                  return r->run (2.5, { { 0.02, cc (1, wheel) }, { 0.1, on (1, 60) }, { 0.1, on (1, 64) } });
              };
              const auto a = play (0), again = play (0), b = play (127);
              const auto apart = [] (const Audio& x, const Audio& y)
              {
                  double d = 0.0, e = 0.0;
                  for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < x.getNumSamples(); ++i) { const double q = x.getSample (ch, i) - y.getSample (ch, i); d += q * q; e += (double) x.getSample (ch, i) * x.getSample (ch, i); }
                  return 10.0 * std::log10 (d / std::max (1.0e-20, e) + 1.0e-20);
              };
              const double moved = apart (a, b), self = apart (a, again);
              detail << c.name << ": " << juce::String (moved, 1) << " dB (consigo mismo " << juce::String (self, 1) << "); ";
              if (moved < std::max (-60.0, self + 10.0)) dead << c.name << ", ";
          }
          check (dead.isEmpty(), "DESTINOS: los cuatro destinos de la matriz actuan donde deben", (dead.isNotEmpty() ? "sin efecto: " + dead + " | " : juce::String()) + detail);
      } },
    { "FXSILENCIO", []
      {
          // Each effect with nothing at its input: what does it put out, with its knobs as they come, all down, all up and at random?
          juce::String loud;
          int sounding = 0, tried = 0;
          juce::Random rng (5);
          for (int type = 1; type < Fx::NumTypes; ++type)
          {
              const auto& spec = Fx::spec (type);
              double worst = -200.0, thump = -200.0;
              juce::String thumpHow;
              juce::String how;
              for (int k = 0; k < 8; ++k)
              {
                  Rig r;
                  r.set (P::MstLimiter, 0.0f);
                  r.set (P::fxType (0), (float) type);
                  r.set (P::fxOn (0), 1.0f);
                  r.set (P::fxMix (0), 1.0f);
                  for (size_t q = 0; q < spec.params.size() && q < (size_t) P::fxParamsPerSlot; ++q)
                      r.set (P::fxParam (0, (int) q), k == 0 ? Fx::toNorm (spec.params[q], spec.params[q].def) : k == 1 ? 0.0f : k == 2 ? 1.0f : rng.nextFloat());
                  r.wait();
                  const auto a = r.run (1.5, {});
                  const double level = db (a, 0.5, 1.5, 48000.0);
                  const double start = 20.0 * std::log10 (std::max (a.getMagnitude (0, 0, 24000), a.getMagnitude (1, 0, 24000)) + 1.0e-10);
                  if (start > thump) { thump = start; thumpHow = k == 0 ? "de serie" : k == 1 ? "al minimo" : k == 2 ? "al maximo" : "al azar"; }
                  ++tried;
                  if (level > worst) { worst = level; how = k == 0 ? "de serie" : k == 1 ? "al minimo" : k == 2 ? "al maximo" : "al azar"; }
              }
              if (worst > -90.0) { ++sounding; loud << P::u8 (spec.name) << " " << juce::String (worst, 1) << " dB (" << how << "), "; }
              if (thump > -70.0) { ++sounding; loud << P::u8 (spec.name) << " golpe al arrancar de " << juce::String (thump, 1) << " dB (" << thumpHow << "), "; }
          }
          check (sounding == 0, "FXSILENCIO: ningun efecto suena sin nada que le entre", loud + juce::String (tried) + " ajustes");
      } },
    { "FXBIAS", []
      {
          // Distorsion with Bias DC away from its middle and nothing sounding: the thump when it starts to work, and when else
          juce::String detail;
          double worst = -200.0;
          for (const float bias : { 0.5f, 0.65f, 1.0f, 0.0f })             // as the knob's 0 to 1: the middle, +0.3, +1, -1
          {
              const auto r = std::make_unique<Rig>();
              r->set (P::MstLimiter, 0.0f);
              fx (*r, 0, Fx::Distortion, {}, 1.0f);
              r->set (P::fxParam (0, 2), bias);
              r->wait();
              const auto top = [] (const Audio& a) { return 20.0 * std::log10 (std::max (a.getMagnitude (0, 0, a.getNumSamples()), a.getMagnitude (1, 0, a.getNumSamples())) + 1.0e-10); };
              const double open = top (r->run (1.0, {}));
              const double rest = top (r->run (1.0, {}));
              r->set (P::fxOn (0), 0.0f); r->run (0.5, {});
              r->set (P::fxOn (0), 1.0f);
              const double on = top (r->run (1.0, {}));
              r->set (P::SecFx, 0.0f); r->run (0.5, {});
              r->set (P::SecFx, 1.0f);
              const double all = top (r->run (1.0, {}));
              r->proc.releaseResources();
              r->proc.prepareToPlay (48000.0, 128);
              const double again = top (r->run (1.0, {}));
              r->proc.reset();
              const double reset = top (r->run (1.0, {}));
              const auto t = [] (double d) { return juce::String (d, 1); };
              detail << "Bias " << juce::String (2.0f * bias - 1.0f, 1) << ": al abrir " << t (open) << ", en reposo " << t (rest) << ", encender el efecto " << t (on) << ", encender FX " << t (all)
                     << ", parar y arrancar el audio " << t (again) << ", reset " << t (reset) << " dB; ";
              worst = std::max ({ worst, open, on, all, again, reset });
          }
          check (worst < -60.0, "FXBIAS: la Distorsion con Bias DC no da un golpe al empezar", detail);
      } },
    { "CHDLOOP", []
      {
          // A loop held six seconds in LOOP Normal with the transport running at 120: until when does it sound, and with how much level at the start and at the end?
          juce::String detail;
          int cut = 0;
          struct Case { const char* name; int chd; std::vector<std::pair<double, int>> keys; };
          for (const int warp : { 1, 0 })
              for (const Case& c : std::vector<Case> { { "Do", 0, { { 0.1, 60 } } }, { "Re", 0, { { 0.1, 62 } } }, { "Sol", 0, { { 0.1, 67 } } }, { "Sol grave", 0, { { 0.1, 55 } } }, { "Do y Re", 0, { { 0.1, 60 }, { 0.1, 62 } } },
                                                        { "CHD Do", 1, { { 0.1, 60 } } }, { "CHD Re", 1, { { 0.1, 62 } } }, { "CHD Do y Re", 1, { { 0.1, 60 }, { 0.1, 62 } } }, { "CHD Do, Re 0,5 s despues", 1, { { 0.1, 60 }, { 0.6, 62 } } } })
              {
                  const auto r = std::make_unique<Rig>();
                  r->proc.loadSampleNow (sound ("noise"));
                  r->wait();
                  r->set (P::PlayMode, (float) P::PlayLoop);
                  r->set (P::LoopKind, 0.0f);
                  r->set (P::LoopWarp, (float) warp);
                  r->set (P::ChdOn, (float) c.chd);
                  r->wait();
                  r->tempo.playing = true;
                  r->tempo.bpm = 120.0;
                  r->proc.setPlayHead (&r->tempo);
                  const int total = 7 * 48000;
                  Audio out (2, total), buf (4, 128);
                  out.clear();
                  for (int now = 0; now + 128 <= total; now += 128)
                  {
                      r->tempo.ppq = now / 24000.0;
                      juce::MidiBuffer m;
                      for (const auto& [at, k] : c.keys)
                      {
                          const int s0 = (int) (at * 48000.0), s1 = 6 * 48000 + 4800;
                          if (s0 >= now && s0 < now + 128) m.addEvent (on (1, k), s0 - now);
                          if (s1 >= now && s1 < now + 128) m.addEvent (off (1, k), s1 - now);
                      }
                      Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
                      view.clear();
                      r->proc.processBlock (view, m);
                      for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, 128);
                      if ((now / 128) % 32 == 0) r->proc.serviceMessageThread();
                  }
                  double last = 0.0;
                  for (double t = 0.7; t < 6.0; t += 0.05) if (db (out, t, t + 0.05, 48000.0) > -60.0) last = t + 0.05;
                  const double first = db (out, 0.7, 2.7, 48000.0), end = db (out, 4.0, 6.0, 48000.0);      // (Beats fills a stretched slice with its decay: two seconds, several laps)
                  detail << (warp ? "Warp " : "sin Warp ") << c.name << ": hasta " << juce::String (last, 2) << " s, " << juce::String (first, 1) << " y " << juce::String (end, 1) << " dB; ";
                  std::printf ("  %s %s: hasta %.2f s, %.1f dB al principio y %.1f dB al final\n", warp ? "Warp" : "sin Warp", c.name, last, first, end);
                  std::fflush (stdout);
                  cut += last < 5.9 || end < first - 3.0 ? 1 : 0;
              }
          check (cut == 0, "CHDLOOP: un loop sigue sonando mientras se tienen las teclas", detail);
      } },
    { "LOOPNIVEL", []
      {
          // LOOP Normal with Warp, the transport at 120 and at 100: the level of each half second, for several sounds and each Calidad
          juce::String detail;
          int uneven = 0;
          const char* quality[] = { "Auto", "Beats", "Complex", "Complex Pro", "Rubber Band" };
          for (const char* name : { "noise", "saw", "loop", "voice" })
              for (int q = 0; q < 5; ++q)
              {
                  const auto r = std::make_unique<Rig>();
                  r->proc.loadSampleNow (sound (name));
                  r->wait();
                  r->set (P::PlayMode, (float) P::PlayLoop);
                  r->set (P::LoopKind, 0.0f);
                  r->set (P::LoopAlgo, (float) q);
                  r->wait();
                  r->tempo.playing = true;
                  r->tempo.bpm = 100.0;
                  r->proc.setPlayHead (&r->tempo);
                  const int total = 8 * 48000;
                  Audio out (2, total), buf (4, 128);
                  out.clear();
                  for (int now = 0; now + 128 <= total; now += 128)
                  {
                      r->tempo.ppq = now / 48000.0 * 100.0 / 60.0;
                      juce::MidiBuffer m;
                      if (now == 0) m.addEvent (on (1, 60), 0);
                      Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
                      view.clear();
                      r->proc.processBlock (view, m);
                      for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, 128);
                      if ((now / 128) % 32 == 0) r->proc.serviceMessageThread();
                  }
                  juce::String line;
                  for (double t = 0.0; t < 8.0; t += 0.5) line << " " << juce::String (db (out, t, t + 0.5, 48000.0), 1);
                  const double first = db (out, 0.1, 1.1, 48000.0), later = db (out, 4.0, 8.0, 48000.0);
                  std::printf ("  %s %s (%.2f BPM):%s | primera vuelta %.1f, despues %.1f\n", name, quality[q], (double) r->proc.getSample()->loopInfo.bpm, line.toRawUTF8(), first, later);
                  std::fflush (stdout);
                  if (std::abs (first - later) > 2.0) { ++uneven; detail << name << " " << quality[q] << " " << juce::String (later - first, 1) << " dB; "; }
              }
          check (uneven == 0, "LOOPNIVEL: el loop conserva su nivel de una vuelta a otra", detail);
      } },
    { "LOOPVUELTAS", []
      {
          // Beats with a sound that has no hits: after the first pass, does it go back to the start of the loop? Each part of the sound has its own note.
          const int n = 48000 * 12 / 10;
          for (const int hits : { 0, 1 })
          {
              Audio a (2, n);
              juce::Random rng (3);
              for (int i = 0; i < n; ++i)
              {
                  const int part = i / (n / 6);                               // six parts, 300 to 1300 Hz, over soft noise
                  const double in = std::fmod (i, n / 6.0) / 48000.0;
                  const double v = (hits ? std::exp (-in * 18.0) : 1.0) * (0.3 * std::sin (juce::MathConstants<double>::twoPi * (300.0 + 200.0 * part) * i / 48000.0) + 0.15 * (rng.nextDouble() * 2.0 - 1.0));
                  a.setSample (0, i, (float) v); a.setSample (1, i, (float) v);
              }
              const auto file = folder.getChildFile (hits ? "partes_golpes.wav" : "partes.wav");
              juce::WavAudioFormat wavFormat;
              if (auto w = writerFor (wavFormat, file, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (a, 0, n);
              for (const int q : { 1, 2 })
              for (const double ratio : { 1.0, 0.5, 0.8, 1.5 })
              {
                  const auto r = std::make_unique<Rig>();
                  r->proc.loadSampleNow (file);
                  r->wait();
                  r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopKind, 0.0f); r->set (P::LoopAlgo, (float) q);
                  r->wait();
                  r->tempo.playing = true; const double host = r->proc.getSample()->loopInfo.bpm * ratio; r->tempo.bpm = host;
                  r->proc.setPlayHead (&r->tempo);
                  const int total = 8 * 48000;
                  Audio out (2, total), buf (4, 128);
                  out.clear();
                  for (int now = 0; now + 128 <= total; now += 128)
                  {
                      r->tempo.ppq = now / 48000.0 * host / 60.0;
                      juce::MidiBuffer m;
                      if (now == 0) m.addEvent (on (1, 60), 0);
                      Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
                      view.clear();
                      r->proc.processBlock (view, m);
                      for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, 128);
                      if ((now / 128) % 32 == 0) r->proc.serviceMessageThread();
                  }
                  juce::String heard;
                  for (double t = 0.05; t + 0.1 < 8.0; t += 0.17)           // (not in step with the loop: at 0.2 s, x1.5 was always heard at the same four places)
                  {
                      int best = 0; double most = -1.0;
                      for (int part = 0; part < 6; ++part)
                      {
                          double re = 0.0, im = 0.0;
                          for (int i = 0; i < 4800; ++i) { const double w = juce::MathConstants<double>::twoPi * (300.0 + 200.0 * part) * i / 48000.0; const double v = out.getSample (0, (int) (t * 48000.0) + i); re += v * std::cos (w); im += v * std::sin (w); }
                          if (re * re + im * im > most) { most = re * re + im * im; best = part; }
                      }
                      heard << best + 1;
                  }
                  juce::String levels;
                  for (int t = 0; t < 8; ++t) levels << " " << juce::String (db (out, t, t + 1.0, 48000.0), 1);
                  std::printf ("  %s, %s, %.1f BPM a %.1f, %d cortes: %s | nivel por segundo:%s\n", hits ? "con golpes" : "sin golpes", q == 1 ? "Beats" : "Complex", r->proc.getSample()->loopInfo.bpm, host, (int) r->proc.getSample()->loopInfo.slices.size(), heard.toRawUTF8(), levels.toRawUTF8());
                  std::fflush (stdout);
                  // (Beats plays each slice at its own speed: faster, the next one cuts the end of it, here the parts 3 and 6)
                  check (heard.substring (20).containsChar ('1') && heard.substring (20).containsAnyOf (q == 1 && ratio > 1.0 ? "56" : "6"), juce::String ("LOOPVUELTAS: el loop vuelve a su principio (") + (hits ? "con golpes, " : "sin golpes, ") + (q == 1 ? "Beats, x" : "Complex, x") + juce::String (ratio, 1) + ")", heard);
              }
          }
      } },
    { "LOOPUNCORTE", []
      {
          // Beats with a loop that has one hit only (one cut): is the hit heard at every pass? Against the same loop in Complex.
          const int n = 48000 * 2;                                          // four beats at 120
          for (const int kind : { 0, 1, 2 })
          {
              const char* names[] = { "un golpe con cola", "un golpe seco", "ruido sin golpes" };
              Audio a (2, n);
              juce::Random rng (3);
              for (int i = 0; i < n; ++i)
              {
                  const double t = i / 48000.0, noise = rng.nextDouble() * 2.0 - 1.0;
                  const double v = kind == 0 ? 0.7 * std::exp (-t * 2.5) * (std::sin (juce::MathConstants<double>::twoPi * 110.0 * t) + 0.2 * noise)
                                 : kind == 1 ? 0.8 * std::exp (-t * 20.0) * (std::sin (juce::MathConstants<double>::twoPi * 110.0 * t) + 0.3 * noise * std::exp (-t * 60.0))
                                             : 0.2 * noise;
                  a.setSample (0, i, (float) v); a.setSample (1, i, (float) v);
              }
              const auto file = folder.getChildFile (juce::String ("un_corte_") + juce::String (kind) + "_120bpm.wav");
              juce::WavAudioFormat wavFormat;
              if (auto w = writerFor (wavFormat, file, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (a, 0, n);
              for (const int q : { 0, 1, 2 })
                  for (const double ratio : { 1.0, 0.8, 1.25 })
                  {
                      const auto r = std::make_unique<Rig>();
                      r->proc.loadSampleNow (file);
                      r->wait();
                      r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopKind, 0.0f); r->set (P::LoopAlgo, (float) q);
                      r->wait();
                      const auto& info = r->proc.getSample()->loopInfo;
                      const double bpm = info.bpm > 0.0 ? info.bpm : 120.0, host = bpm * ratio, pass = info.beats * 60.0 / host;
                      r->tempo.playing = true; r->tempo.bpm = host;
                      r->proc.setPlayHead (&r->tempo);
                      const int total = (int) (std::max (4.2 * pass, 2.0) * 48000.0);
                      Audio out (2, total), buf (4, 128);
                      out.clear();
                      for (int now = 0; now + 128 <= total; now += 128)
                      {
                          r->tempo.ppq = now / 48000.0 * host / 60.0;
                          juce::MidiBuffer m;
                          if (now == 0) m.addEvent (on (1, 60), 0);
                          Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
                          view.clear();
                          r->proc.processBlock (view, m);
                          for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, 128);
                          if ((now / 128) % 32 == 0) r->proc.serviceMessageThread();
                      }
                      juce::String levels;
                      double first = 0.0, worst = 200.0;
                      for (int k = 0; k < 4; ++k)
                      {
                          const double l = db (out, k * pass, k * pass + 0.15 * pass, 48000.0);     // the start of each pass, where the hit is
                          levels << " " << juce::String (l, 1);
                          if (k == 0) first = l; else worst = std::min (worst, l);
                      }
                      const char* qualities[] = { "Auto", "Beats", "Complex" };
                      std::printf ("  %s, %s, %.1f BPM (%d tiempos) a %.1f, %d cortes, golpes %d: principio de cada vuelta%s dB\n", names[kind], qualities[q], bpm, info.beats, host, (int) info.slices.size(), info.rhythmic ? 1 : 0, levels.toRawUTF8());
                      std::fflush (stdout);
                      check (worst > first - 3.0, juce::String ("LOOPUNCORTE: el principio suena en cada vuelta (") + names[kind] + ", " + qualities[q] + ", x" + juce::String (ratio, 2) + ")", levels);
                  }
          }
      } },
    { "LOOPVENTANA", []
      {
          // A drum loop (sixteen hits, 120 BPM), Calidad Auto and Beats, each Ventana, the host at another tempo: is the start of the window heard at every pass?
          const int n = 48000 * 2;
          Audio a (2, n);
          juce::Random rng (3);
          for (int i = 0; i < n; ++i)
          {
              const int hit = i / (n / 16);
              const double t = (i - hit * (n / 16)) / 48000.0, noise = rng.nextDouble() * 2.0 - 1.0;
              const double v = hit % 4 == 0 ? 0.8 * std::exp (-t * 18.0) * std::sin (juce::MathConstants<double>::twoPi * (60.0 * t + 6.0 * (1.0 - std::exp (-t * 40.0))))
                             : (hit % 4 == 2 ? 0.5 : 0.25) * std::exp (-t * (hit % 4 == 2 ? 25.0 : 60.0)) * noise;
              a.setSample (0, i, (float) v); a.setSample (1, i, (float) v);
          }
          const auto file = folder.getChildFile ("bateria_120bpm.wav");
          juce::WavAudioFormat wavFormat;
          if (auto w = writerFor (wavFormat, file, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (a, 0, n);
          const char* windows[] = { "Completo", "4 comp.", "2 comp.", "1 comp.", "1/2", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
          int silent = 0;
          juce::String detail;
          for (const int q : { 0, 2 })                              // Auto (Beats for a drum loop) and Complex
              for (const double ratio : { 1.0, 0.8, 1.2 })
                  for (const int window : { 0, 4, 6, 9, 11 })
                  {
                      const auto r = std::make_unique<Rig>();
                      r->proc.loadSampleNow (file);
                      r->wait();
                      r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopKind, 0.0f); r->set (P::LoopAlgo, (float) q); r->set (P::LoopWinLen, (float) window);
                      r->wait();
                      const auto& info = r->proc.getSample()->loopInfo;
                      const double host = info.bpm * ratio, beats = window == 0 ? info.beats : P::loopWindowBeats[window], pass = beats * 60.0 / host;
                      r->tempo.playing = true; r->tempo.bpm = host;
                      r->proc.setPlayHead (&r->tempo);
                      const int total = (int) ((std::max (4.0 * pass, 1.0) + 0.2) * 48000.0);
                      Audio out (2, total), buf (4, 128);
                      out.clear();
                      for (int now = 0; now + 128 <= total; now += 128)
                      {
                          r->tempo.ppq = now / 48000.0 * host / 60.0;
                          juce::MidiBuffer m;
                          if (now == 0) m.addEvent (on (1, 60), 0);
                          Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
                          view.clear();
                          r->proc.processBlock (view, m);
                          for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, 128);
                          if ((now / 128) % 32 == 0) r->proc.serviceMessageThread();
                      }
                      juce::String levels;
                      double first = 0.0, worst = 200.0;
                      for (int k = 0; k < 4; ++k)
                      {
                          const double l = db (out, k * pass, k * pass + std::min (0.06, 0.5 * pass), 48000.0);
                          levels << " " << juce::String (l, 1);
                          if (k == 0) first = l; else worst = std::min (worst, l);
                      }
                      const bool bad = worst < first - 6.0;
                      std::printf ("  %s, x%.1f, ventana %s (%.1f BPM, %d cortes, golpes %d):%s dB%s\n", q == 0 ? "Auto" : "Complex", ratio, windows[window], info.bpm, (int) info.slices.size(), info.rhythmic ? 1 : 0, levels.toRawUTF8(), bad ? "  <-- MUDO" : "");
                      std::fflush (stdout);
                      if (bad) { ++silent; detail << (q == 0 ? "Auto" : "Complex") << " x" << juce::String (ratio, 1) << " " << windows[window] << "; "; }
                  }
          check (silent == 0, "LOOPVENTANA: el principio de la ventana suena en cada vuelta", detail);
      } },
    { "LOOPVENTANA2", []
      {
          // A drum loop (sixteen hits, 120 BPM), Calidad Auto and Beats, each Ventana, the host at another tempo: is the start of the window heard at every pass?
          const int n = 48000 * 2;
          Audio a (2, n);
          juce::Random rng (3);
          for (int i = 0; i < n; ++i)
          {
              const int hit = i / (n / 16);
              const double t = (i - hit * (n / 16)) / 48000.0, noise = rng.nextDouble() * 2.0 - 1.0;
              const double v = hit % 4 == 0 ? 0.8 * std::exp (-t * 18.0) * std::sin (juce::MathConstants<double>::twoPi * (60.0 * t + 6.0 * (1.0 - std::exp (-t * 40.0))))
                             : (hit % 4 == 2 ? 0.5 : 0.25) * std::exp (-t * (hit % 4 == 2 ? 25.0 : 60.0)) * noise;
              a.setSample (0, i, (float) v); a.setSample (1, i, (float) v);
          }
          const auto file = folder.getChildFile ("bateria_120bpm.wav");
          juce::WavAudioFormat wavFormat;
          if (auto w = writerFor (wavFormat, file, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (a, 0, n);
          const char* windows[] = { "Completo", "4 comp.", "2 comp.", "1 comp.", "1/2", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
          int silent = 0;
          juce::String detail;
          for (const int q : { 0 })                                 // Auto (Beats for a drum loop), windows along the loop
              for (const double ratio : { 0.8, 1.2 })
                for (const double at : { 0.0, 0.05, 0.25, 0.5, 1.0 })
                  for (const int window : { 9, 11, 13 })
                  {
                      const auto r = std::make_unique<Rig>();
                      r->proc.loadSampleNow (file);
                      r->wait();
                      r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopKind, 0.0f); r->set (P::LoopAlgo, (float) q); r->set (P::LoopWinLen, (float) window); r->set (P::LoopWinPos, (float) at);
                      r->wait();
                      const auto& info = r->proc.getSample()->loopInfo;
                      int inside = 1; { const double b = 60.0 / info.bpm * 48000.0; const int from = (int) std::lround (at * b), len = (int) std::lround (P::loopWindowBeats[window] * b); for (const int c : info.slices) inside += c > from && c < from + len ? 1 : 0; }
                      const double host = info.bpm * ratio, beats = window == 0 ? info.beats : P::loopWindowBeats[window], pass = beats * 60.0 / host;
                      r->tempo.playing = true; r->tempo.bpm = host;
                      r->proc.setPlayHead (&r->tempo);
                      const int total = (int) ((std::max (4.0 * pass, 1.0) + 0.2) * 48000.0);
                      Audio out (2, total), buf (4, 128);
                      out.clear();
                      for (int now = 0; now + 128 <= total; now += 128)
                      {
                          r->tempo.ppq = now / 48000.0 * host / 60.0;
                          juce::MidiBuffer m;
                          if (now == 0) m.addEvent (on (1, 60), 0);
                          Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
                          view.clear();
                          r->proc.processBlock (view, m);
                          for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, 128);
                          if ((now / 128) % 32 == 0) r->proc.serviceMessageThread();
                      }
                      juce::String levels;
                      double first = 0.0, worst = 200.0;
                      for (int k = 0; k < 4; ++k)
                      {
                          const double l = db (out, k * pass, k * pass + std::min (0.06, 0.5 * pass), 48000.0);
                          levels << " " << juce::String (l, 1);
                          if (k == 0) first = l; else worst = std::min (worst, l);
                      }
                      const bool bad = worst < first - 6.0;
                      std::printf ("  x%.1f, ventana %s en %.2f, %d cortes dentro:%s dB%s\n", ratio, windows[window], at, inside, levels.toRawUTF8(), bad ? "  <-- MUDO" : "");
                      std::fflush (stdout);
                      if (bad) { ++silent; detail << (q == 0 ? "Auto" : "Complex") << " x" << juce::String (ratio, 1) << " " << windows[window] << " en " << juce::String (at, 2) << "; "; }
                  }
          check (silent == 0, "LOOPVENTANA2: el principio de la ventana suena en cada vuelta", detail);
      } },
    { "EST-23M", []
      {
          // The host saves from a thread of its own in the very middle of a load: at each control the load moves. Name and audio must be of the same file.
          const auto tone = [&] (const char* name, double seconds, double hz)
          {
              const int n = (int) (seconds * 48000.0);
              Audio a (2, n);
              for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0)));
              const auto f = folder.getChildFile (name);
              juce::WavAudioFormat wavFormat;
              if (auto w = writerFor (wavFormat, f, 48000.0, 2, 16)) w->writeFromAudioSampleBuffer (a, 0, n);
              return f;
          };
          const auto shortOne = tone ("corto_medio.wav", 0.25, 220.0), longOne = tone ("largo_medio.wav", 0.5, 330.0);
          struct Host : juce::AudioProcessorListener
          {
              ReanimaProcessor& p; std::atomic<int> saved { 0 }, mixed { 0 }, without { 0 }; int left = 0, late = 0; juce::String first;
              std::vector<std::thread> threads; juce::CriticalSection guard;
              explicit Host (ReanimaProcessor& q) : p (q) {}
              void save()
              {
                  if (left <= 0) return;
                  --left;
                  // (up to 60 ms for it: one that waits for a lock this thread holds goes on when it lets it go, as with a host)
                  auto done = std::make_shared<juce::WaitableEvent>();
                  threads.emplace_back ([this, done]
                  {
                      const juce::ScopeGuard over { [&] { done->signal(); } };
                      juce::MemoryBlock state; p.getStateInformation (state); ++saved;
                      const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
                      const auto text = xml != nullptr ? xml->getStringAttribute ("sampleAudio") : juce::String();
                      juce::MemoryBlock data;
                      if (text.isEmpty() || ! data.fromBase64Encoding (text.fromFirstOccurrenceOf (":", false, false))) { ++without; return; }
                      juce::FlacAudioFormat flac;
                      std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, true), true));
                      const auto name = xml->getStringAttribute ("sampleName"), path = xml->getStringAttribute ("samplePath");
                      const bool longAudio = reader != nullptr && reader->lengthInSamples > 18000;
                      if (reader == nullptr || name.startsWith ("largo") != longAudio || path.contains ("largo_medio") != longAudio)
                      { ++mixed; const juce::ScopedLock sl (guard); if (first.isEmpty()) first = name + " / " + juce::File (path).getFileName() + " con " + juce::String (reader != nullptr ? (int) reader->lengthInSamples : 0) + " muestras"; }
                  });
                  late += done->wait (60) ? 0 : 1;
              }
              void end() { for (auto& one : threads) one.join(); threads.clear(); }
              void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { save(); }
              void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override { save(); }
          };
          const auto r = std::make_unique<Rig>();
          r->proc.loadSampleNow (shortOne); r->wait();
          Host host (r->proc);
          r->proc.addListener (&host);
          for (int k = 0; k < 12; ++k)
          {
              host.left = 12; std::printf ("  carga %d: %d guardados, %d esperaron\n", k, host.saved.load(), host.late); std::fflush (stdout);
              r->set (P::AmpA, 5.0f + (float) k); r->set (P::Reverse, 1.0f);       // (so that the load has controls to move)
              if (k % 4 == 3) r->proc.undo(); else r->proc.loadSample (k % 2 == 0 ? longOne : shortOne);
              r->wait(); host.save(); if (k % 4 == 2) { r->proc.undo(); r->proc.serviceMessageThread(); r->wait(); }
          }
          r->proc.removeListener (&host); host.end();
          check (host.saved > 50 && host.mixed == 0 && host.without == 0, "EST-23: guardar desde otro hilo en mitad de una carga no mezcla nombre y audio",
                 juce::String (host.saved.load()) + " guardados a mitad (" + juce::String (host.late) + " esperaron), " + juce::String (host.mixed.load()) + " mezclados, " + juce::String (host.without.load()) + " sin sample" + (host.first.isNotEmpty() ? "; el primero: " + host.first : juce::String()));
      } },
    { "EST-23G", []
      {
          // A second thread saves the project again and again while the message thread loads two files in turn, edits and undoes:
          // each project saved must have the name and the audio of the same file.
          const auto tone = [&] (const char* name, double seconds, double hz)
          {
              const int n = (int) (seconds * 48000.0);
              Audio a (2, n);
              for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0)));
              const auto f = folder.getChildFile (name);
              juce::WavAudioFormat wavFormat;
              if (auto w = writerFor (wavFormat, f, 48000.0, 2, 16)) w->writeFromAudioSampleBuffer (a, 0, n);
              return f;
          };
          const auto shortOne = tone ("corto_guardar.wav", 0.25, 220.0), longOne = tone ("largo_guardar.wav", 0.5, 330.0);
          const auto r = std::make_unique<Rig>();
          r->proc.loadSampleNow (shortOne);
          r->wait();
          std::atomic<bool> go { true };
          std::atomic<int> saved { 0 }, mixed { 0 }, without { 0 };
          std::thread host ([&]
          {
              while (go.load())
              {
                  juce::MemoryBlock state;
                  r->proc.getStateInformation (state);
                  ++saved;
                  if (saved.load() % 4 == 0) juce::Thread::sleep (3);
                  const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
                  const auto text = xml != nullptr ? xml->getStringAttribute ("sampleAudio") : juce::String();
                  juce::MemoryBlock flacData;
                  if (text.isEmpty() || ! flacData.fromBase64Encoding (text.fromFirstOccurrenceOf (":", false, false))) { ++without; continue; }
                  juce::FlacAudioFormat flac;
                  std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (flacData, true), true));
                  if (reader == nullptr) { ++mixed; continue; }
                  const bool isLong = xml->getStringAttribute ("sampleName").startsWith ("largo"), longAudio = reader->lengthInSamples > 18000;
                  mixed += isLong != longAudio ? 1 : 0;
              }
          });
          const auto until = juce::Time::getMillisecondCounter() + 60000;
          int loads = 0;
          while (juce::Time::getMillisecondCounter() < until)
          {
              r->proc.loadSample (loads % 2 == 0 ? longOne : shortOne);
              ++loads;
              for (int i = 0; i < 1 + loads % 40; ++i) { r->proc.serviceMessageThread(); juce::Thread::sleep (2); }
              if (loads % 5 == 0) { r->wait(); r->set (P::Reverse, loads % 10 == 0 ? 1.0f : 0.0f); }
              if (loads % 7 == 0) r->proc.undo();
          }
          go = false;
          host.join();
          check (mixed.load() == 0, "EST-23G: guardar desde otro hilo mientras se cargan samples no mezcla nombre y audio",
                 juce::String (saved.load()) + " proyectos guardados, " + juce::String (mixed.load()) + " mezclados, " + juce::String (without.load()) + " sin sample, " + juce::String (loads) + " cargas");
      } },
    { "EST-23S", []
      {
          // The same with a second thread that opens projects, as a host that restores the state off the message thread would.
          juce::MemoryBlock one, two;
          {
              const auto a = std::make_unique<Rig>();
              a->proc.loadSampleNow (sound ("sine")); a->wait(); a->proc.getStateInformation (one);
              a->set (P::Engine, (float) P::EngineGranular); a->set (P::PlayMode, (float) P::PlayLoop);
              a->proc.loadSampleNow (sound ("saw")); a->wait(); a->proc.getStateInformation (two);
          }
          const auto r = std::make_unique<Rig>();
          std::atomic<bool> go { true };
          std::atomic<int> opened { 0 };
          std::thread host ([&]
          {
              juce::Random rng (5);
              while (go.load())
              {
                  const auto& m = rng.nextBool() ? one : two;
                  r->proc.setStateInformation (m.getData(), (int) m.getSize());
                  ++opened;
                  juce::Thread::sleep (rng.nextInt (60));
              }
          });
          const auto until = juce::Time::getMillisecondCounter() + 60000;
          Audio buf (4, 128);
          while (juce::Time::getMillisecondCounter() < until)
          {
              r->proc.serviceMessageThread();
              juce::MidiBuffer m;
              Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
              view.clear();
              r->proc.processBlock (view, m);
              juce::Thread::sleep (1);
          }
          go = false;
          host.join();
          r->wait();
          check (true, "EST-23S: abrir proyectos desde otro hilo no cierra el programa", juce::String (opened.load()) + " proyectos abiertos en 60 s");
      } },
    { "AUD-15", []
      {
          // A host that prepares the plugin on another thread while the message thread switches LOOP and effects on for the first time.
          int rounds = 0;
          const auto until = juce::Time::getMillisecondCounter() + 60000;
          while (juce::Time::getMillisecondCounter() < until)
          {
              const auto r = std::make_unique<Rig>();
              std::atomic<bool> go { true };
              std::thread host ([&]
              {
                  juce::Random rng (rounds + 1);
                  while (go.load())
                  {
                      const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
                      r->proc.prepareToPlay (rates[rng.nextInt (4)], 128);
                      std::this_thread::yield();
                  }
              });
              juce::Random rng (100 + rounds);
              for (int i = 0; i < 60; ++i)
              {
                  if (i == 2) r->set (P::PlayMode, (float) P::PlayLoop);
                  r->proc.setFxSlotType (rng.nextInt (8), rng.nextInt (20));
                  r->set (P::StepFxOn, (float) rng.nextInt (2));
                  r->proc.serviceMessageThread();
              }
              go = false;
              host.join();
              ++rounds;
              std::printf ("  ronda %d\n", rounds); std::fflush (stdout);
          }
          check (true, "AUD-15: preparar desde otro hilo mientras se encienden LOOP y efectos no cierra el programa", juce::String (rounds) + " rondas en 60 s");
      } },
    { "AUD-15C", []
      {
          // A host that prepares the plugin on another thread while the message thread switches LOOP and effects on for the first time.
          int rounds = 0;
          const auto until = juce::Time::getMillisecondCounter() + 60000;
          while (juce::Time::getMillisecondCounter() < until)
          {
              const auto r = std::make_unique<Rig>();
              juce::Random rng (100 + rounds);
              for (int i = 0; i < 60; ++i)
              {
                  if (i == 2) r->set (P::PlayMode, (float) P::PlayLoop);
                  r->proc.setFxSlotType (rng.nextInt (8), rng.nextInt (20));
                  r->set (P::StepFxOn, (float) rng.nextInt (2));
                  const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
                  if (rng.nextInt (3) == 0) r->proc.prepareToPlay (rates[rng.nextInt (4)], 128);
                  r->proc.serviceMessageThread();
              }
              ++rounds;
          }
          check (true, "AUD-15C (control): preparar en el mismo hilo mientras se encienden LOOP y efectos no cierra el programa", juce::String (rounds) + " rondas en 60 s");
      } },
    { "CHDTROZOS", []
      {
          // CHD and SEQ or ARP over the slices of a sample: which notes come out of them, and does anything sound?
          int silent = 0;
          juce::String detail;
          for (const int engine : { 0, 1 })
              for (const int shot : { 1, 0 })
                  for (const int gen : { 1, 2, 3, 4, 5 })                // 1 CHD, 2 SEQ, 3 CHD+SEQ, 4 ARP, 5 CHD+ARP
                  {
                      const auto r = std::make_unique<Rig>();
                      r->proc.loadSampleNow (sound ("noise"));
                      r->wait();
                      r->proc.setSliceMarks ({ 0, 14400, 28800, 43200 });
                      r->set (P::Engine, (float) engine);
                      r->set (P::PlayMode, (float) P::PlayLoop);
                      r->set (P::LoopKind, (float) P::LoopSlice);
                      r->set (P::SliceShot, shot ? 1.0f : 0.0f);
                      r->set (P::SliceStart, 60.0f);
                      r->set (P::ChdOn, gen == 1 || gen == 3 || gen == 5 ? 1.0f : 0.0f);
                      r->set (P::ArpOn, gen >= 2 ? 1.0f : 0.0f);
                      r->set (P::ArpMode, gen == 2 || gen == 3 ? 1.0f : 0.0f);
                      r->wait();
                      r->tempo.playing = true; r->tempo.bpm = 120.0;
                      r->proc.setPlayHead (&r->tempo);
                      std::set<int> heard;
                      Audio out (2, 96000), buf (4, 128);
                      out.clear();
                      for (int now = 0; now + 128 <= 96000; now += 128)
                      {
                          r->tempo.ppq = now / 24000.0;
                          juce::MidiBuffer m;
                          if (now == 0) m.addEvent (on (1, 60), 0);
                          if (now == 128 * 560) m.addEvent (off (1, 60), 0);
                          Audio view (buf.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128);
                          view.clear();
                          r->proc.processBlock (view, m);
                          for (const auto e : m) if (e.getMessage().isNoteOn()) heard.insert (e.getMessage().getNoteNumber());
                          for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, 128);
                          if (now % 4096 == 0) r->proc.serviceMessageThread();
                      }
                      juce::String notes;
                      for (const int n : heard) notes << " " << n;
                      const double l = db (out, 0.0, 1.5, 48000.0);
                      const char* names[] = { "", "CHD", "SEQ", "CHD+SEQ", "ARP", "CHD+ARP" };
                      std::printf ("  motor %c, %s, %s: notas%s, %.1f dB\n", 'A' + engine, shot ? "Trozo ONE SHOT" : "LOOP Slice", names[gen], notes.toRawUTF8(), l);
                      std::fflush (stdout);
                      if (l < -60.0) { ++silent; detail << (char) ('A' + engine) << (shot ? " Trozo " : " Slice ") << names[gen] << "; "; }
                  }
          check (silent == 0, "CHDTROZOS: con CHD, SEQ o ARP los trozos suenan", detail);
      } },
    { "CC74", []
      {
          // One controller 74 (timbre, many keyboards send it from a knob) at 0: what is left of it after opening a project, a preset,
          // Reset All Controllers, and the audio restarted? The highs (6 to 12 kHz) of one held note.
          for (const int engine : { 0, 1 })
          {
              const auto r = std::make_unique<Rig>();
              r->proc.loadSampleNow (sound ("noise"));
              r->wait();
              r->set (P::Engine, (float) engine);
              r->wait();
              juce::MemoryBlock project;
              r->proc.getStateInformation (project);
              const auto highs = [&]
              {
                  const auto a = r->run (1.2, { { 0.05, on (1, 60) }, { 0.7, off (1, 60) } });
                  return band (a, 6000.0, 12000.0, 48000.0, 0.15);
              };
              const auto send = [&] (int cc, int v) { r->run (0.05, { { 0.0, juce::MidiMessage::controllerEvent (1, cc, v) } }); };
              const double clean = highs();
              send (74, 0);
              const double low = highs();
              r->proc.setStateInformation (project.getData(), (int) project.getSize()); r->wait();
              const double opened = highs();
              r->proc.applyFactoryPreset (0); r->wait();
              r->proc.setStateInformation (project.getData(), (int) project.getSize()); r->wait();
              const double preset = highs();
              send (121, 0);
              const double all = highs();
              r->proc.releaseResources(); r->proc.prepareToPlay (48000.0, 128);
              const double restarted = highs();
              r->proc.reset();
              const double reset = highs();
              send (74, 64);
              const double middle = highs();
              check (std::abs (opened - clean) < 1.0, juce::String ("CC74: motor ") + (char) ('A' + engine) + ", tras abrir un proyecto los agudos vuelven a su nivel",
                     "limpio " + juce::String (clean, 1) + ", con CC74 a 0 " + juce::String (low, 1) + ", proyecto abierto " + juce::String (opened, 1) + ", preset y proyecto " + juce::String (preset, 1)
                       + ", CC121 " + juce::String (all, 1) + ", audio reiniciado " + juce::String (restarted, 1) + ", reset() " + juce::String (reset, 1) + ", CC74 a 64 " + juce::String (middle, 1) + " dB");
          }
      } },
    { "EXP-06", []
      {
          // A favourite folder on a network drive that does not answer: 192.0.2.1 is an address kept for examples (RFC 5737), nobody is there.
          const auto ms = [] (const std::function<void()>& f) { const double t = juce::Time::getMillisecondCounterHiRes(); f(); return juce::Time::getMillisecondCounterHiRes() - t; };
          const auto local = folder.getChildFile ("favorita");
          local.createDirectory();
          sound ("kick").copyFileTo (local.getChildFile ("golpe.wav"));
          const auto open = [&] (const juce::String& favourites, juce::String& how)
          {
              PresetBar::settingsFile().setValue ("browserFavourites", favourites);
              Rig r;
              std::unique_ptr<SampleBrowser> browser;
              const double made = ms ([&] { browser = std::make_unique<SampleBrowser> (r.proc); });
              browser->setBounds (0, 0, 1100, 640);
              const double shown = ms ([&] { browser->setVisible (false); browser->setVisible (true); });
              const double closed = ms ([&] { browser.reset(); });
              how = "abrir " + juce::String (made, 0) + " ms, mostrar " + juce::String (shown, 0) + ", cerrar " + juce::String (closed, 0);
              return std::max ({ made, shown, closed });
          };
          juce::String a, b, c;
          open (local.getFullPathName(), a);                                        // the first one also reads the settings and the catalogue
          const double fine = open (local.getFullPathName(), b);
          const double dead = open (local.getFullPathName() + "|\\\\192.0.2.1\\muestras", c);
          check (dead < fine + 500.0, "EXP-06: una carpeta favorita de red que no contesta no detiene la ventana",
                 "sin ella: " + b + "; con ella: " + c + "; una sola pregunta al sistema despues: "
                   + juce::String (ms ([] { juce::ignoreUnused (juce::File ("\\\\192.0.2.1\\otras").isDirectory()); }), 0) + " ms");
      } },
    { "MOT2-17", []
      {
          // CC6 with no CC 100/101 before it: with nothing chosen it must do nothing. In MPE (two notes on two channels), the bend of channel 2.
          const auto bent = [] (bool cc6)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine")); r.wait();
              r.sustained();
              r.run (0.2, {});
              std::vector<Event> e;
              if (cc6) e.push_back ({ 0.01, juce::MidiMessage::controllerEvent (2, 6, 10) });
              e.push_back ({ 0.05, on (2, 60) }); e.push_back ({ 0.10, on (3, 67) }); e.push_back ({ 0.15, off (3, 67) });
              const double f0 = pitchOf (r.run (0.9, e), 0.5, 0.85, r.rate);
              r.run (0.05, { { 0.0, juce::MidiMessage::pitchWheel (2, 10240) } });         // a quarter of the way up
              return 12.0 * std::log2 (pitchOf (r.run (0.5, {}), 0.1, 0.45, r.rate) / f0);
          };
          const double plain = bent (false), after = bent (true);
          check (std::abs (plain - after) < 0.3, "MOT2-17: un CC6 suelto no cambia el rango del bend", "un cuarto de rueda sube " + juce::String (plain, 2) + " semitonos; tras un CC6 = 10 suelto, " + juce::String (after, 2));
      } },
    { "MOT2-18", []
      {
          // Once two channels overlap, MPE stays: does the wheel of channel 2 still bend a note of channel 1 afterwards, as in a Reanima just opened?
          const auto bent = [] (int before)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine")); r.wait();
              r.sustained();
              if (before > 0) r.run (1.0, { { 0.05, on (2, 60) }, { 0.10, on (3, 67) }, { 0.3, off (2, 60) }, { 0.3, off (3, 67) } });
              if (before > 1) { r.proc.releaseResources(); r.proc.prepareToPlay (r.rate, r.block); r.proc.reset(); }
              const double f0 = pitchOf (r.run (0.8, { { 0.05, on (1, 60) } }), 0.4, 0.75, r.rate);
              r.run (0.05, { { 0.0, juce::MidiMessage::pitchWheel (2, 16383) } });
              return 12.0 * std::log2 (pitchOf (r.run (0.5, {}), 0.1, 0.45, r.rate) / f0);
          };
          const double fresh = bent (0), after = bent (1), restarted = bent (2);
          check (std::abs (fresh - after) < 0.3 && std::abs (fresh - restarted) < 0.3, "MOT2-18: dos notas en dos canales no cambian para siempre lo que hace la rueda",
                 "la rueda del canal 2 mueve una nota del 1: recien abierto " + juce::String (fresh, 2) + " semitonos; despues de dos canales a la vez " + juce::String (after, 2) + "; y tras reiniciar el audio " + juce::String (restarted, 2));
      } },
    { "MOT2-18C", []
      {
          // MPE: the tail of a note let go, while the wheel of its channel moves for the next one
          Rig r;
          r.proc.loadSampleNow (sound ("sine")); r.wait();
          r.sustained();
          r.set (P::AmpR, 5000.0f);
          r.run (1.0, { { 0.05, on (2, 60) }, { 0.10, on (3, 67) }, { 0.3, off (3, 67) }, { 0.3, off (2, 60) } });
          r.run (6.0, {});
          const double f0 = pitchOf (r.run (0.8, { { 0.05, on (2, 60) }, { 0.7, off (2, 60) } }), 0.4, 0.65, r.rate);
          r.run (0.05, { { 0.0, juce::MidiMessage::pitchWheel (2, 16383) } });
          const double moved = 12.0 * std::log2 (pitchOf (r.run (0.4, {}), 0.1, 0.35, r.rate) / f0);
          check (std::abs (moved) < 0.3, "MOT2-18C: la cola de una nota soltada no sigue la rueda que viene despues", "se mueve " + juce::String (moved, 2) + " semitonos");
      } },
    { "AUD-09", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("sine")); r.wait();
          r.run (0.2, { { 0.05, on (1, 60) } });
          r.proc.releaseResources(); r.proc.prepareToPlay (r.rate, r.block);
          r.run (0.2, {});
          const auto keys = r.proc.panelKeys().in;
          check (keys[0] == 0 && keys[1] == 0, "AUD-09: tras reiniciar el audio no queda ninguna tecla marcada como pulsada",
                 "Do3 marcada: " + juce::String ((int) ((keys[0] >> 60) & 1u)) + ", voces sonando: " + juce::String (r.voices()));
      } },
    { "EST-14", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("kick")); r.wait();
          // (REANIMA_CORTA: a folder with a short path, as the real one of presets; in a long one Windows' limit of 260 characters comes first)
          const auto corta = juce::SystemStats::getEnvironmentVariable ("REANIMA_CORTA", {});
          const auto dir = corta.isNotEmpty() ? juce::File (corta) : folder.getChildFile ("nombres_largos");
          dir.createDirectory();
          r.proc.setPresetFolder (dir);
          juce::StringArray written;
          const bool ok = r.proc.savePresetVersions (juce::String::repeatedString ("a", 118), true, true, &written);
          check (! ok || dir.getNumberOfChildFiles (juce::File::findFiles) == written.size(), "EST-14: las dos versiones de un preset de nombre largo quedan en dos archivos",
                 "ruta de " + juce::String (dir.getFullPathName().length()) + " letras; dice que ha guardado " + juce::String (written.size()) + ", archivos: " + juce::String (dir.getNumberOfChildFiles (juce::File::findFiles)));
      } },
    { "EST-15", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("kick")); r.wait();
          const auto dir = folder.getChildFile ("sin_guardar");
          dir.createDirectory();
          r.proc.setPresetFolder (dir);
          const bool first = r.proc.savePreset ("Uno", false);
          const auto files = dir.findChildFiles (juce::File::findFiles, false);
          const auto wall = dir.getChildFile ("Dos" + (files.isEmpty() ? juce::String() : files[0].getFileExtension()));      // a folder where the file should go
          wall.createDirectory();
          wall.getChildFile ("dentro.txt").replaceWithText ("x");
          const bool second = r.proc.savePreset ("Dos", false);
          check (first && ! second && r.proc.getPresetName() == "Uno", "EST-15: si un preset no se guarda, Reanima no se queda con su nombre",
                 juce::String ("el primero se guarda: ") + (first ? "si" : "no") + ", el segundo: " + (second ? "si" : "no") + ", nombre a la vista: " + r.proc.getPresetName());
      } },
    { "ANA-14", []
      {
          const auto a = KeyDetect::fromName ("Keys_v1.2_Am.wav"), b = KeyDetect::fromName ("Keys_v1.2_Am"), c = KeyDetect::fromName ("Keys_v12_Am");
          check (b.root == a.root && b.minor == a.minor, "ANA-14: la tonalidad escrita en un nombre con punto se lee igual sin la extension",
                 "con extension " + a.text() + ", sin ella (como la pide el buscador) " + b.text() + ", sin punto " + c.text());
      } },
    { "UI-20", []
      {
          const double joined = Format::parse (P::AmpR, "1.5s"), apart = Format::parse (P::AmpR, "1.5 s");
          check (std::abs (joined - apart) < 1.0, "UI-20: «1.5s» y «1.5 s» son el mismo tiempo", "«1.5s» = " + juce::String (joined, 1) + " ms, «1.5 s» = " + juce::String (apart, 1) + " ms");
      } },
    { "FX-20", []
      {
          const auto step = [] (const Audio& a, int from, int to)
          {
              double most = 0.0;
              for (int i = std::max (2, from); i < to; ++i)
                  most = std::max (most, std::abs ((double) a.getSample (0, i) - 2.0 * a.getSample (0, i - 1) + a.getSample (0, i - 2)));
              return most;
          };
          for (const char* what : { "sine", "bass" })
          {
              if (! sound (what).existsAsFile()) continue;
              Rig r;
              r.proc.loadSampleNow (sound (what)); r.wait();
              r.sustained();
              r.set (P::MstValveOn, 1.0f); r.set (P::MstCircuit, 2.0f); r.set (P::MstAmount, 100.0f); r.set (P::MstColour, 0.0f);
              const auto before = r.run (1.5, { { 0.05, on (1, 36) } });
              r.set (P::MstColour, 2.0f);
              const auto after = r.run (0.6, {});
              const double was = step (before, (int) (1.0 * r.rate), before.getNumSamples()), change = step (after, 2, (int) (0.05 * r.rate)), then = step (after, (int) (0.3 * r.rate), after.getNumSamples());
              check (change < 2.0 * std::max (was, then), juce::String ("FX-20: cambiar el Color de Denso no da un salto (") + what + ")",
                     "salto " + juce::String (change, 5) + "; antes " + juce::String (was, 5) + ", despues " + juce::String (then, 5));
          }
      } },
    { "FX-23", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("kick")); r.wait();
          r.set (P::fxType (0), (float) Fx::Delay); r.set (P::fxOn (0), 1.0f); r.set (P::fxMix (0), 0.5f);
          const auto& spec = Fx::spec (Fx::Delay);
          juce::String names;
          for (size_t k = 0; k < spec.params.size(); ++k)
          {
              const juce::String n (spec.params[k].name);
              names << n << " ";
              r.set (P::fxParam (0, (int) k), n.containsIgnoreCase ("feedback") || n.containsIgnoreCase ("realim") ? 1.0f : Fx::toNorm (spec.params[k], spec.params[k].def));
          }
          r.wait();
          const double told = r.proc.getTailLengthSeconds();
          const auto a = r.run (told + 12.0, { { 0.05, on (1, 60) }, { 0.3, off (1, 60) } });
          const double start = db (a, 0.0, 2.0, r.rate), end = db (a, 0.3 + told, 0.3 + told + 5.0, r.rate);
          check (end < start - 60.0, "FX-23: al acabar la cola anunciada al programa, el eco ya no se oye", "anuncia " + juce::String (told, 1) + " s; al acabar, el eco esta a " + juce::String (end - start, 1) + " dB del golpe (" + names.trim() + ")");
      } },
    { "MOT2-19", []
      {
          // Engine F: when a note starts to sound, with several buffers, rendering offline (what an export does).
          juce::String text;
          double least = 1.0e9, most = 0.0;
          for (const int block : { 64, 512, 2048, 4096 })
          {
              Rig r (48000.0, block);
              r.proc.setNonRealtime (true);
              r.proc.loadSampleNow (sound ("noise")); r.wait();
              r.set (P::Engine, 5.0f); r.set (P::DroneSize, 0.0f); r.wait();
              r.sustained();
              r.run (0.5, {});
              const auto a = r.run (1.5, { { 0.2, on (1, 60) } });
              const float peak = a.getMagnitude (0, 0, a.getNumSamples());
              int first = -1;
              for (int i = 0; i < a.getNumSamples() && first < 0; ++i) if (std::abs (a.getSample (0, i)) > 0.05f * peak) first = i;
              const double ms = 1000.0 * (first / 48000.0 - 0.2);
              least = std::min (least, ms); most = std::max (most, ms);
              text << block << " muestras: " << juce::String (ms, 1) << " ms; ";
          }
          check (most - least < 5.0, "MOT2-19: en F una nota empieza igual con cualquier tamaño de bloque", text);
      } },
    { "MOT2-20", []
      {
          const auto level = [] (bool old)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("noise")); r.wait();
              r.sustained();
              r.set (P::ExprCC, 0.0f);
              r.run (0.1, old ? std::vector<Event> { { 0.0, juce::MidiMessage::controllerEvent (1, 11, 10) } } : std::vector<Event> {});
              r.set (P::ExprCC, 1.0f);                  // from now on the expression is CC4, which has not moved
              return db (r.run (1.0, { { 0.05, on (1, 60) } }), 0.3, 0.9, r.rate);
          };
          const double fresh = level (false), after = level (true);
          check (std::abs (fresh - after) < 1.0, "MOT2-20: al cambiar el CC de expresión no queda el nivel del pedal anterior", "sin tocar el pedal " + juce::String (fresh, 1) + " dB; con el CC11 a 10 antes de cambiar a CC4, " + juce::String (after, 1) + " dB");
      } },
    { "ANA-16", []
      {
          // Mecanismo «Piano real» at a medium strength: what it adds on each key (the note with it less the note without it)
          juce::String silent, text;
          int silentCount = 0;
          for (int note = 90; note <= 108; ++note)
          {
              double added[2];
              for (int v = 0; v < 2; ++v)
              {
                  Audio a[2];
                  for (int with = 0; with < 2; ++with)
                  {
                      Rig r;
                      r.proc.loadSampleNow (sound ("sine")); r.wait();
                      r.set (P::MechType, 6.0f); r.set (P::MechOn, 1.0f); r.set (P::RelNoise, with > 0 ? 1.0f : 0.0f);
                      a[with] = r.run (0.4, { { 0.05, juce::MidiMessage::noteOn (1, note, (juce::uint8) (v == 0 ? 64 : 120)) } });
                  }
                  for (int ch = 0; ch < 2; ++ch) a[1].addFrom (ch, 0, a[0], ch, 0, a[1].getNumSamples(), -1.0f);
                  added[v] = db (a[1], 0.0, 0.4, 48000.0);
              }
              text << note << ": " << juce::String (added[0], 0) << "/" << juce::String (added[1], 0) << " ";
              if (added[0] < added[1] - 40.0) { silent << note << " "; ++silentCount; }
          }
          check (silentCount == 0, "ANA-16: con velocidad media suena el martillo en todas las teclas (Piano real)", "mudas: " + (silent.isEmpty() ? juce::String ("ninguna") : silent) + "| dB con velocidad 64/120 por nota: " + text);
      } },
    { "ANA-18", []
      {
          // The same hit after half a second of silence, with and without a constant offset of 1 % of its peak
          juce::WavAudioFormat wav;
          double at[2], end[2];
          for (int k = 0; k < 2; ++k)
          {
              const int n = 48000 * 2;
              Audio t (1, n);
              for (int i = 0; i < n; ++i)
              {
                  const double x = (i - 24000) / 48000.0;
                  t.setSample (0, i, (float) ((k == 1 ? 0.01 : 0.0) + (x < 0.0 ? 0.0 : 0.95 * std::exp (-x * 8.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * x))));
              }
              const auto f = folder.getChildFile (k == 1 ? "golpe_con_continua.wav" : "golpe_limpio.wav");
              if (auto w = writerFor (wav, f, 48000.0, 1, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
              Rig r;
              r.proc.loadSampleNow (f); r.wait();
              const auto a = r.run (2.5, { { 0.05, on (1, 60) } });
              const float peak = a.getMagnitude (0, 0, a.getNumSamples());
              int first = -1, last = 0;             // by its level, not by its steps: the start of the offset is a step too
              for (int i = 1; i < a.getNumSamples(); ++i)
              {
                  if (first < 0 && std::abs (a.getSample (0, i)) > 0.3f * peak) first = i;
                  if (std::abs (a.getSample (0, i)) > 0.005f * peak) last = i;
              }
              at[k] = 1000.0 * (first / 48000.0 - 0.05); end[k] = last / 48000.0;
          }
          check (std::abs (at[0] - at[1]) < 20.0, "ANA-18: una continua del 1 % no retrasa el arranque de la nota", "limpio empieza a los " + juce::String (at[0], 1) + " ms y acaba a los " + juce::String (end[0], 2) + " s; con continua, a los " + juce::String (at[1], 1) + " ms y " + juce::String (end[1], 2) + " s");
      } },
    { "FX-17", []
      {
          // Two Delays in series, Mix 100 %, at 120 BPM: 2 + 2 s (control) and 4 + 4 s. Does the echo come?
          const auto echo = [] (int division, juce::String& how)
          {
              Rig r;
              r.tempo.bpm = 120.0;
              r.proc.setPlayHead (&r.tempo);
              r.proc.loadSampleNow (sound ("kick")); r.wait();
              const auto& spec = Fx::spec (Fx::Delay);
              for (int s = 0; s < 2; ++s)
              {
                  r.set (P::fxType (s), (float) Fx::Delay); r.set (P::fxOn (s), 1.0f); r.set (P::fxMix (s), 1.0f);
                  for (size_t k = 0; k < spec.params.size(); ++k)
                      r.set (P::fxParam (s, (int) k), Fx::toNorm (spec.params[k], k == 0 ? 1.0f : k == 3 || k == 4 ? (float) division : k == 6 || k == 7 ? 0.0f : spec.params[k].def));
              }
              r.wait();
              r.run (1.0, {});
              const double due = division == 9 ? 8.0 : 4.0;
              const auto a = r.run (due + 4.0, { { 0.0, on (1, 60) }, { 0.2, off (1, 60) } });
              const double level = db (a, due - 0.1, due + 1.0, r.rate);
              const auto b = r.run (6.0, { { 0.0, on (1, 60) }, { 0.2, off (1, 60) } });
              how = "eco a su hora " + juce::String (level, 1) + " dB; tras otra nota, en los 3 s siguientes (no toca ninguno) " + juce::String (db (b, 0.05, 3.0, r.rate), 1) + " dB";
              return level;
          };
          juce::String a, b;
          const double fine = echo (8, a), lost = echo (9, b);
          check (lost > fine - 20.0, "FX-17: dos Delay seguidos de 4 s cada uno devuelven su eco", "2 + 2 s: " + a + " | 4 + 4 s: " + b);
      } },
    { "AUD-12", []
      {
          Rig r;
          r.tempo.bpm = 120.0;
          r.proc.setPlayHead (&r.tempo);
          r.proc.loadSampleNow (sound ("noise")); r.wait();
          r.set (P::PlayMode, 1.0f); r.set (P::LoopKind, 1.0f); r.wait();
          r.set (P::SliceStart, 36.0f);
          r.proc.setSliceMarks ({ 0, 43200 });
          r.wait(); r.run (0.3, {});
          const double told = r.proc.getTailLengthSeconds();
          const auto a = r.run (6.0, { { 0.05, on (1, 36) }, { 0.15, off (1, 36) } });
          int last = 0;
          for (int i = 0; i < a.getNumSamples(); ++i) if (std::abs (a.getSample (0, i)) > 1.0e-3f) last = i;
          const double rings = last / 48000.0 - 0.15;
          check (last > 0 && rings <= told + 0.05, "AUD-12: en LOOP Slice la cola anunciada cubre lo que dura el trozo", "anuncia " + juce::String (told, 2) + " s y suena " + juce::String (rings, 2) + " s tras soltar la tecla");
      } },
    { "AUD-16", []
      {
          const auto left = [] (bool late)
          {
              Rig r;
              r.proc.loadSampleNow (sound ("noise")); r.wait();
              r.sustained();
              r.set (P::KeySource, 0.0f); r.set (P::KeyRoot, 0.0f); r.set (P::KeyScale, 0.0f);
              r.set (P::KeySnap, late ? 0.0f : 1.0f);
              r.run (0.4, { { 0.05, on (1, 60) } });
              r.set (P::KeySnap, 1.0f);
              r.run (0.3, { { 0.05, on (1, 61) } });
              r.run (0.4, { { 0.05, off (1, 60) } });
              return db (r.run (0.4, {}), 0.1, 0.4, r.rate);           // the second key is still down
          };
          const double all = left (false), late = left (true);
          check (late > all - 12.0, "AUD-16: con «Ajustar a la escala» encendido a media nota, soltar la primera tecla no corta la segunda", "encendido desde el principio, la segunda tecla suena a " + juce::String (all, 1) + " dB; encendido a media nota, " + juce::String (late, 1));
      } },
    { "EST-20", []
      {
          juce::MemoryBlock project;
          { Rig a; a.proc.loadSampleNow (sound ("pad")); a.wait(); a.proc.getStateInformation (project); }
          const auto back = [&] (bool early)
          {
              Rig r;
              r.proc.setStateInformation (project.getData(), (int) project.getSize());
              if (! early) r.wait();
              r.proc.loadSample (sound ("kick"));
              r.wait();
              const auto now = r.proc.getSample();
              const int kick = now != nullptr ? now->length : 0;
              r.proc.undo(); r.wait();
              const auto then = r.proc.getSample();
              return juce::String (kick) + " muestras; tras Deshacer, " + (then != nullptr ? juce::String (then->length) + " muestras" : juce::String ("sin sample"));
          };
          const auto late = back (false), early = back (true);
          check (early == late, "EST-20: Deshacer devuelve el sample del proyecto aunque se cambie antes de que acabe de cargar", "esperando: " + late + " | sin esperar: " + early);
      } },
    { "EST-19", []
      {
          juce::String out;
          int n = 0;
          for (const auto& one : Factory::presets())
              for (const auto& v : one.values)
              {
                  const auto& d = P::defs()[(size_t) v.param];
                  if (d.kind == P::Def::Float && (v.value < d.min - 1.0e-4f || v.value > d.max + 1.0e-4f))
                  {
                      out << juce::String::fromUTF8 (one.name) << ": " << juce::String::fromUTF8 (d.id) << " = " << juce::String (v.value, 2) << " (de " << juce::String (d.min, 2) << " a " << juce::String (d.max, 2) << "); ";
                      ++n;
                  }
              }
          // the effects' controls too, and the two that read as «on» in a control in Hz
          for (const auto& one : Factory::presets())
          {
              for (const auto& e : one.fx)
                  for (const auto& [which, value] : e.params)
                  {
                      const auto& spec = Fx::spec (e.type);
                      if (which < 0 || which >= (int) spec.params.size()) { out << juce::String::fromUTF8 (one.name) << ": efecto " << e.type << " sin mando " << which << "; "; ++n; continue; }
                      const auto& c = spec.params[(size_t) which];
                      const float top = c.kind == Fx::ParamSpec::Choice ? (float) c.numChoices - 1.0f : c.max;      // (a list: the number of the option)
                      if (value < c.min - 1.0e-4f || value > top + 1.0e-4f)
                      {
                          out << juce::String::fromUTF8 (one.name) << ": efecto " << e.type << " mando " << which << " = " << juce::String (value, 2) << " (de " << juce::String (c.min, 2) << " a " << juce::String (top, 2) << "); ";
                          ++n;
                      }
                  }
              for (const auto& v : one.values)
                  if (v.param == P::MonoBass && v.value > 0.0f && v.value < 20.0f)
                  {
                      out << juce::String::fromUTF8 (one.name) << ": Graves mono = " << juce::String (v.value, 1) << " Hz; ";
                      ++n;
                  }
          }
          check (n == 0, "EST-19: los valores de los presets de fabrica caben en su mando", juce::String (n) + " fuera: " + out);
      } },
    { "EST-28", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("kick")); r.wait();
          const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reanima audio");
          const int before = dir.getNumberOfChildFiles (juce::File::findFiles);
          juce::String error;
          for (int i = 0; i < 5; ++i) r.proc.renderDragFile (error);
          const int made = dir.getNumberOfChildFiles (juce::File::findFiles) - before;
          check (made <= 1, "EST-28: arrastrar EXPORTAR varias veces no va dejando archivos", "5 arrastres dejan " + juce::String (made) + " archivos en " + dir.getFileName() + " " + error);
      } },
    { "EST-29", []
      {
          // A project whose sample comes cut (its text at 60 %), with the original file on the disk and without it
          juce::MemoryBlock good, cut;
          int whole = 0;
          { Rig a; a.proc.loadSampleNow (sound ("noise")); a.wait(); whole = a.proc.getSample()->length; a.proc.getStateInformation (good); }
          auto xml = juce::AudioProcessor::getXmlFromBinary (good.getData(), (int) good.getSize());
          const auto text = xml->getStringAttribute ("sampleAudio");
          xml->setAttribute ("sampleAudio", text.substring (0, text.length() * 6 / 10));
          juce::AudioProcessor::copyXmlToBinary (*xml, cut);
          const auto opened = [&] (const juce::MemoryBlock& state, juce::String& how)
          {
              Rig r;
              r.proc.setStateInformation (state.getData(), (int) state.getSize()); r.wait();
              r.sustained(); r.set (P::EnvLock, 1.0f);
              const auto s = r.proc.getSample();
              int silent = 0;
              if (s != nullptr)
                  for (int i = s->length - 1; i >= 0 && std::abs (s->audio.getSample (0, i)) < 1.0e-6f; --i) ++silent;
              how = s == nullptr ? juce::String ("sin sample") : juce::String (s->length) + " muestras, las " + juce::String (silent) + " ultimas en silencio";
              return s != nullptr ? silent : 0;
          };
          juce::String a, b;
          const int fine = opened (good, a), bad = opened (cut, b);
          check (bad < fine + 2000, "EST-29: un proyecto con el sample cortado no lo da por entero", "original " + juce::String (whole) + "; entero: " + a + "; cortado al 60 %: " + b + " (el archivo original sigue en el disco)");
      } },
    { "EST-11", []
      {
          juce::MemoryBlock good;
          { Rig a; a.proc.loadSampleNow (sound ("kick")); a.wait(); a.proc.getStateInformation (good); }
          Rig r;
          r.proc.setStateInformation (good.getData(), (int) good.getSize() / 2); r.wait();
          const auto said = r.proc.takeLoadError();
          check (r.proc.hasSampleLoaded() || said.isNotEmpty(), "EST-11: un proyecto que no se puede leer lo dice", juce::String ("sample: ") + (r.proc.hasSampleLoaded() ? "si" : "no") + ", aviso: " + (said.isEmpty() ? juce::String ("ninguno") : said));
      } },
    { "EST-16", []
      {
          const auto dir = folder.getChildFile ("preset_sin_sample");
          dir.createDirectory();
          const auto lost = folder.getChildFile ("Perdido Fa#.wav");
          sound ("sine").copyFileTo (lost);
          juce::File preset;
          {
              Rig a;
              a.proc.setPresetFolder (dir);
              a.proc.loadSampleNow (lost); a.wait();
              a.proc.savePreset ("Con sample", true);
              const auto files = dir.findChildFiles (juce::File::findFiles, false);
              if (! files.isEmpty()) preset = files[0];
          }
          lost.deleteFile();
          Rig r;
          const bool ok = r.proc.loadPresetWithSample (preset, sound ("kick")); r.wait();
          juce::MemoryBlock state;
          r.proc.getStateInformation (state);
          const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
          const auto name = xml != nullptr ? xml->getStringAttribute ("sampleName") : juce::String();
          check (ok && name.containsIgnoreCase ("kick"), "EST-16: al elegir otro archivo para un preset sin su sample, el nombre es el del archivo nuevo", juce::String ("abre: ") + (ok ? "si" : "no") + ", nombre: " + name);
      } },
    { "ANA-15", []
      {
          juce::String word;
          const int type = Mechanism::nameHint (juce::String (juce::CharPointer_UTF8 ("Viol\xc3\xadn.wav")), word);
          check (! word.containsChar ((juce::juce_wchar) 0xc3), "ANA-15: la palabra con acento que decide el mecanismo se muestra bien", "tipo " + juce::String (type) + ", palabra «" + word + "», " + juce::String (word.length()) + " letras");
      } },
    { "MOT2-15", []
      {
          const auto step = [] (const Audio& a, int from, int to)
          {
              double most = 0.0;
              for (int i = std::max (2, from); i < to; ++i)
                  most = std::max (most, std::abs ((double) a.getSample (0, i) - 2.0 * a.getSample (0, i - 1) + a.getSample (0, i - 2)));
              return most;
          };
          Rig r;
          r.proc.loadSampleNow (sound ("sine")); r.wait();
          r.sustained();
          r.set (P::MonoBass, 120.0f);
          const auto before = r.run (1.5, { { 0.05, on (1, 36) } });
          r.set (P::MonoBass, 0.0f);
          const auto after = r.run (0.6, {});
          const double was = step (before, (int) (1.0 * r.rate), before.getNumSamples()), change = step (after, 2, (int) (0.05 * r.rate)), then = step (after, (int) (0.3 * r.rate), after.getNumSamples());
          check (change < 4.0 * std::max (was, then), "MOT2-15: apagar Graves mono con una nota no da un salto", "salto " + juce::String (change, 5) + "; antes " + juce::String (was, 5) + ", despues " + juce::String (then, 5));
      } },
    { "AUD-07", []
      {
          // Switching ARP off with a key held: how many times is it struck? Blocks of 4096, a short hit: each strike is a rise of its own.
          const auto strikes = [] (bool perStep, juce::String& when)
          {
              Rig r (48000.0, 4096);
              r.tempo.bpm = 120.0;
              r.proc.setPlayHead (&r.tempo);
              r.proc.loadSampleNow (sound ("tiny")); r.wait();
              r.set (P::ArpOn, 1.0f); r.set (P::ChdPerStep, perStep ? 1.0f : 0.0f);
              r.run (1.0, { { 0.05, on (1, 60) } });
              r.set (P::ArpOn, 0.0f);
              const auto a = r.run (1.5, {});
              const float peak = a.getMagnitude (0, 0, a.getNumSamples());
              int n = 0, quiet = 100000;
              for (int i = 0; i < a.getNumSamples(); ++i)
              {
                  if (std::abs (a.getSample (0, i)) > 0.3f * peak && peak > 1.0e-4f) { if (quiet > 1500) { ++n; when << juce::String (i / 48.0, 1) << " "; } quiet = 0; }
                  else ++quiet;
              }
              return n;
          };
          juce::String a, b;
          const int plain = strikes (false, a), step = strikes (true, b);
          check (step <= std::max (1, plain), "AUD-07 / SEQ-16: apagar ARP con «Acordes por paso» no golpea dos veces la nota", "golpes: sin el, " + juce::String (plain) + " (ms: " + a.trim() + "); con el, " + juce::String (step) + " (ms: " + b.trim() + ")");
      } },
    { "SEQ-08", []
      {
          // A host in its pre-roll, one bar before the start: the pattern (velocities 10, 20 ... 80) must go on through its steps
          juce::String text;
          std::set<int> heard[2];
          for (int k = 0; k < 2; ++k)
          {
              StepSeq::Player player;
              player.prepare (48000.0);
              StepSeq::Settings q;
              q.on = true; q.seq = true; q.sync = true; q.stepBeats = 0.25;
              StepSeq::Pattern pat;
              pat.length[(size_t) StepSeq::Velocity] = 8;
              for (int i = 0; i < 8; ++i) pat.value[(size_t) StepSeq::Velocity][(size_t) i] = 10.0f * (float) (i + 1);
              juce::MidiBuffer in, out;
              in.addEvent (Midi::noteOn (1, 60, (juce::uint8) 100), 0);
              const double from = k == 0 ? -4.0 : 0.0;
              for (int done = 0; done < 90000; done += 512)
              {
                  player.process (in, out, 512, q, pat, true, from + done / 48000.0 * 2.0, 120.0);
                  in.clear();
                  for (const auto m : out) if (m.getMessage().isNoteOn()) heard[k].insert (m.getMessage().getVelocity());
              }
          }
          check (heard[0].size() == heard[1].size(), "SEQ-08: antes del compas 1 el patron tambien avanza",
                 "velocidades distintas: " + juce::String ((int) heard[0].size()) + " antes del compas 1, " + juce::String ((int) heard[1].size()) + " despues");
      } },
    { "SEQ-09", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("sine")); r.wait();
          r.sustained();
          r.set (P::KeySnap, 1.0f); r.set (P::ChdOn, 1.0f); r.set (P::ChdOctave, 1.0f);
          r.run (0.2, {});
          const auto chord = r.run (0.4, { { 0.05, on (1, 60) } });
          r.set (P::ChdOn, 0.0f);
          r.run (0.2, {});
          r.run (0.5, { { 0.05, off (1, 60) } });
          const auto first = r.run (0.6, { { 0.05, on (1, 60) }, { 0.45, off (1, 60) } });
          const auto second = r.run (0.6, { { 0.05, on (1, 60) }, { 0.45, off (1, 60) } });
          const double a = db (first, 0.1, 0.4, r.rate), b = db (second, 0.1, 0.4, r.rate);
          check (a > b - 6.0, "SEQ-09: tras apagar CHD con una tecla pulsada, la tecla vuelve a sonar", "acorde " + juce::String (db (chord, 0.1, 0.4, r.rate), 1) + " dB; primera vez " + juce::String (a, 1) + " dB, segunda " + juce::String (b, 1));
      } },
    { "FX-16", []
      {
          // A tone that fades slowly through -70 dB, in the multiband compressor with all of Upward
          const int n = 48000 * 6;
          Audio t (2, n);
          for (int i = 0; i < n; ++i)
              for (int ch = 0; ch < 2; ++ch)
                  t.setSample (ch, i, (float) (std::pow (10.0, (-30.0 - 0.0 * i / n) / 20.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 300.0 * i / 48000.0)));
          const auto file = folder.getChildFile ("apagandose.wav");
          juce::WavAudioFormat wav;
          if (auto w = writerFor (wav, file, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
          juce::String text;
          double worst = 0.0;
          for (const float up : { 0.0f, 0.5f, 1.0f })
          {
              Rig r;
              r.proc.loadSampleNow (file); r.wait();
              r.sustained();
              const auto& spec = Fx::spec (Fx::Compressor);
              r.set (P::fxType (0), (float) Fx::Compressor); r.set (P::fxOn (0), 1.0f); r.set (P::fxMix (0), 1.0f);
              const float v[] = { 0.0f, 4.0f, 10.0f, 120.0f, 30.0f, 1.0f, up };
              for (int k = 0; k < 7; ++k) r.set (P::fxParam (0, k), Fx::toNorm (spec.params[(size_t) k], v[k]));
              r.set (P::MstLimiter, 0.0f);
              r.wait();
              r.set (P::AmpR, 6000.0f);
              const auto a = r.run (5.8, { { 0.05, on (1, 60, 127) }, { 0.6, off (1, 60) } });
              // the level every 5 ms: the largest fall from one to the next
              double fall = 0.0, at = 0.0, over = -200.0;
              for (double x = 0.5; x < 5.6; x += 0.005)
              {
                  const double p = db (a, x, x + 0.005, r.rate), q = db (a, x + 0.01, x + 0.015, r.rate);
                  if (p - q > fall) { fall = p - q; at = x; over = p; }
              }
              if (up == 1.0f) worst = fall;
              text << "Upward " << up << ": mayor caida en 10 ms " << juce::String (fall, 1) << " dB (en " << juce::String (at, 2) << " s, desde " << juce::String (over, 1) << " dB; al final " << juce::String (db (a, 5.5, 5.8, r.rate), 1) << "); ";
          }
          check (worst < 6.0, "FX-16: el Upward del multibanda no corta la cola de golpe", text);
      } },
    { "FX-19", []
      {
          // Impronta inverted with a tone in the sidechain, block of 1024: while FX is switched on, is a buzz of 375 Hz heard?
          juce::String text;
          double level[2] {};
          for (int k = 0; k < 2; ++k)
          {
              const int block = k == 0 ? 1024 : 128;
              ReanimaProcessor p;
              auto layout = p.getBusesLayout();
              if (layout.inputBuses.size() > 0) layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
              const bool ok = p.setBusesLayout (layout);
              Rig r (48000.0, block);
              juce::ignoreUnused (ok);
              r.proc.setBusesLayout (layout);
              r.proc.setPlayConfigDetails (2, 2, 48000.0, block);
              r.proc.prepareToPlay (48000.0, block);
              r.side = [] (Audio& b, juce::int64 now) { for (int i = 0; i < b.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) b.setSample (ch, i, 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 101.0 * (double) (now + i) / 48000.0)); };
              r.proc.loadSampleNow (sound ("sine")); r.wait();
              r.sustained();
              r.set (P::fxType (0), (float) Fx::Impronta); r.set (P::fxOn (0), 1.0f); r.set (P::fxMix (0), 1.0f); r.set (P::fxParam (0, 0), 1.0f);
              r.set (P::SecFx, 0.0f);
              r.wait();
              r.run (1.0, { { 0.05, on (1, 60) } });
              r.set (P::SecFx, 1.0f);
              const auto a = r.run (0.03, {});
              // what there is at 375 Hz and its multiples, against the whole
              double part = 0.0, whole = 0.0;
              for (int h = 1; h <= 6; ++h)
              {
                  double c = 0.0, d = 0.0;
                  for (int i = 0; i < 1280; ++i) { const double w = 2.0 * juce::MathConstants<double>::pi * 375.0 * h * i / 48000.0, g = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / 1280.0); c += g * a.getSample (0, i) * std::cos (w); d += g * a.getSample (0, i) * std::sin (w); }
                  part += c * c + d * d;
              }
              for (int i = 0; i < 1280; ++i) whole += (double) a.getSample (0, i) * a.getSample (0, i);
              level[k] = 10.0 * std::log10 (part / (whole * 1280.0 + 1.0e-20) + 1.0e-12);
              text << "bloques de " << block << ": " << juce::String (level[k], 1) << " dB; ";
          }
          check (level[0] < level[1] + 10.0, "FX-19: al encender FX, Impronta lee su trozo de la entrada lateral", "a 375 Hz y multiplos, respecto a todo: " + text);
      } },
    { "EXP-16", []
      {
          const auto lib = folder.getChildFile ("quitada");
          juce::MemoryBlock data;
          sound ("tiny").loadFileAsData (data);
          lib.createDirectory();
          for (int i = 0; i < 4000; ++i)
          {
              const auto sub = lib.getChildFile ("q" + juce::String (i / 200));
              if (i % 200 == 0) sub.createDirectory();
              sub.getChildFile ("s" + juce::String (i) + ".wav").replaceWithData (data.getData(), data.getSize());
          }
          Catalog::Catalogue c;
          c.setCacheFolder (folder.getChildFile ("cache_exp16"));
          c.addLibrary (lib, "x", false);
          c.setActive (true);
          juce::Thread::sleep (150);
          c.removeLibrary (lib);
          const int just = c.totalFiles();
          const auto t0 = juce::Time::getMillisecondCounter();
          int most = just;
          while (juce::Time::getMillisecondCounter() - t0 < 60000u && most == just) { juce::Thread::sleep (50); most = std::max (most, c.totalFiles()); }
          check (most == 0, "EXP-16: una carpeta quitada mientras se lee no vuelve", juce::String (just) + " archivos al quitarla, " + juce::String (most) + " despues");
      } },
    { "EXP-17", []
      {
          const auto lib = folder.getChildFile ("renombrada"), cache = folder.getChildFile ("cache_exp17");
          lib.createDirectory();
          Audio t (2, 96000);
          for (int i = 0; i < t.getNumSamples(); ++i)
          {
              double v = 0.0;
              for (const double f : { 130.8128, 261.6256, 329.6276, 391.9954 }) for (int h = 1; h < 5; ++h) v += std::sin (2.0 * juce::MathConstants<double>::pi * f * h * i / 48000.0) / h;
              for (int ch = 0; ch < 2; ++ch) t.setSample (ch, i, 0.08f * (float) (v * std::exp (-i / 60000.0)));
          }
          juce::WavAudioFormat wav;
          const auto before = lib.getChildFile ("uno.wav"), after = lib.getChildFile ("dos.wav");
          if (auto w = writerFor (wav, before, 48000.0, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
          Catalog::Entry a, b;
          { Catalog::Catalogue c; c.setCacheFolder (cache); c.addLibrary (lib, "x", false); c.setActive (true); c.waitUntilDone (60000); c.find (before.getFullPathName(), a); }
          before.moveFileTo (after);
          bool found = false;
          { Catalog::Catalogue c; c.setCacheFolder (cache); c.addLibrary (lib, "x", false); c.setActive (true); juce::Thread::sleep (300); c.waitUntilDone (60000); found = c.find (after.getFullPathName(), b); }
          check (found && a.notesMask != 0 && a.notesMask == b.notesMask && a.bassPc == b.bassPc, "EXP-17: un archivo renombrado conserva las notas oidas en el",
                 juce::String (found ? "" : "no lo encuentra; ") + "notas " + juce::String ((int) a.notesMask) + " y bajo " + juce::String ((int) a.bassPc) + "; renombrado, " + juce::String ((int) b.notesMask) + " y " + juce::String ((int) b.bassPc) + (b.moved ? " (visto como movido)" : ""));
      } },
    { "EST-13", []
      {
          Rig r;
          r.proc.loadSampleNow (sound ("sine")); r.wait();
          r.proc.applyFactoryPreset (3); r.wait();
          r.proc.setSnapPreference (false);
          for (int i = 0; i < 60; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
          const float was = r.get (P::SnapC);
          r.proc.setSnapPreference (true);
          for (int i = 0; i < 60; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
          r.proc.undo();
          r.wait();
          const float undone = r.get (P::SnapC);
          r.proc.applyFactoryPreset (4); r.wait();
          const float then = r.get (P::SnapC);
          Rig o;
          o.proc.loadSampleNow (sound ("sine")); o.wait();
          o.proc.setSnapPreference (false);
          o.proc.applyFactoryPreset (4); o.wait();
          check (undone == was && then == o.get (P::SnapC), "EST-13: Snap a C deshecho no vuelve con el siguiente preset",
                 "antes " + juce::String (was) + ", pulsado 1, deshecho " + juce::String (undone) + ", tras otro preset " + juce::String (then) + "; quien no lo pulso tiene " + juce::String (o.get (P::SnapC)));
      } },
    { "FX-21", []
      {
          // DIRECT with bursts of noise over 14 kHz, 12 dB too loud: does what sounds between the samples pass the ceiling?
          const double rate = 44100.0;
          const int n = (int) (rate * 2.0);
          Audio t (2, n);
          juce::Random rng (5);
          for (int ch = 0; ch < 2; ++ch)
          {
              juce::dsp::IIR::Filter<float> f[4];
              for (auto& x : f) { x.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass (rate, 14000.0f, 0.8f); x.reset(); }
              for (int i = 0; i < n; ++i) { float v = 2.0f * rng.nextFloat() - 1.0f; for (auto& x : f) v = x.processSample (v); t.setSample (ch, i, v * (i % 2205 < 300 ? 1.0f : 0.02f)); }
          }
          t.applyGain (0.95f / t.getMagnitude (0, n));
          const auto file = folder.getChildFile ("agudos.wav");
          juce::WavAudioFormat wav;
          if (auto w = writerFor (wav, file, rate, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
          juce::String text;
          double over[3] {};
          for (int mode = 1; mode < 3; ++mode)
          {
              Rig r (rate, 128);
              r.proc.loadSampleNow (file); r.wait();
              r.sustained();
              r.set (P::MstLimiter, (float) mode); r.set (P::Volume, 24.0f); r.set (P::VelAmp, 0.0f);
              r.wait();
              const auto a = r.run (1.6, { { 0.05, on (1, 60, 127) } });
              if (const auto keep = juce::SystemStats::getEnvironmentVariable ("REANIMA_SALVA", {}); keep.isNotEmpty())
                  if (auto w = writerFor (wav, juce::File (keep).getChildFile ("fx21_" + juce::String (mode) + ".wav"), rate, 2, 24)) w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
              // the wave between the samples: a sum of sines over 96 samples to each side, 64 places a sample, near the loudest ones
              const float top = a.getMagnitude (0, a.getNumSamples());
              double most = top;
              for (int ch = 0; ch < 2; ++ch)
                  for (int i = 96; i < a.getNumSamples() - 97; ++i)
                  {
                      if (std::max (std::abs (a.getSample (ch, i)), std::abs (a.getSample (ch, i + 1))) < 0.6f * top) continue;
                      for (int k = 4; k < 64; k += 4)
                      {
                          const double x = k / 64.0;
                          double v = 0.0;
                          for (int j = -95; j <= 96; ++j)
                          {
                              const double d = x - j, w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * d / 97.0);
                              v += a.getSample (ch, i + j) * w * std::sin (juce::MathConstants<double>::pi * d) / (juce::MathConstants<double>::pi * d);
                          }
                          most = std::max (most, std::abs (v));
                      }
                  }
              over[mode] = 20.0 * std::log10 (most) - r.get (P::MstCeiling);
              text << (mode == 1 ? "LIMITER" : "DIRECT") << ": techo " << juce::String (r.get (P::MstCeiling), 1) << ", muestras " << juce::String (20.0 * std::log10 ((double) top), 2) << " dBFS, entre muestras " << juce::String (20.0 * std::log10 (most), 2) << " dBTP; ";
          }
          check (over[2] < 0.05 && over[1] < 0.05, "FX-21: con agudos fuertes, el pico real no pasa del techo", text);
      } },
    { "FX-22", []
      {
          // STEP FX, Downsampler at full, the same note at three rates: how much is left over 4 kHz
          juce::String text;
          std::vector<double> steps;
          for (const double rate : { 44100.0, 96000.0, 192000.0 })
          {
              Rig r (rate, 128);
              r.proc.setPlayHead (&r.tempo);
              r.proc.loadSampleNow (sound ("sine")); r.wait();
              r.sustained();
              auto pat = r.proc.stepFxPattern();
              pat.lane[0].target = StepFx::Downsample;
              pat.lane[0].length = 1;
              pat.lane[0].value.fill (1.0f);
              r.proc.setStepFxPattern (pat);
              r.set (P::StepFxOn, 1.0f);
              r.wait();
              r.tempo.playing = true;
              const auto a = r.run (1.0, { { 0.05, on (1, 60) } });
              r.proc.setPlayHead (nullptr);
              // everything but the note itself (its frequency looked for around 261.6 Hz), against the note
              const int from = (int) (0.4 * rate), to = (int) (0.9 * rate);
              double e = 0.0, tone = 0.0;
              for (int i = from; i < to; ++i) e += (double) a.getSample (0, i) * a.getSample (0, i);
              for (double f = 255.0; f < 268.0; f += 0.1)
              {
                  double c = 0.0, d = 0.0;
                  for (int i = from; i < to; ++i) { const double w = 2.0 * juce::MathConstants<double>::pi * f * i / rate; c += a.getSample (0, i) * std::cos (w); d += a.getSample (0, i) * std::sin (w); }
                  tone = std::max (tone, 2.0 * (c * c + d * d) / (to - from));
              }
              steps.push_back (10.0 * std::log10 (std::max (1.0e-12, e - tone) / tone));
              text << (int) rate << " Hz: lo que anade, " << juce::String (steps.back(), 1) << " dB respecto a la nota; ";
          }
          check (std::abs (steps.back() - steps.front()) < 3.0, "FX-22: el Downsampler de STEP FX suena igual a toda frecuencia", text);
      } },
    { "FX-29", []
      {
          // Clean, 24 dB per octave, resonance at the top: how much louder is a note whose harmonic is at the cutoff
          juce::String text;
          double most = 0.0;
          for (const float res : { 0.0f, 0.5f, 1.0f })
          {
              Rig r;
              r.proc.loadSampleNow (sound ("saw")); r.wait();
              r.sustained();
              r.set (P::MstLimiter, 0.0f);
              r.set (P::FltOn, 1.0f); r.set (P::FltType, 0.0f); r.set (P::FltCircuit, 0.0f);
              auto* slope = r.proc.apvts.getParameter (P::defs()[(size_t) P::FltSlope].id); slope->setValueNotifyingHost (1.0f);
              auto* q = r.proc.apvts.getParameter (P::defs()[(size_t) P::FltRes].id); q->setValueNotifyingHost (res);
              r.wait();
              r.run (0.6, { { 0.05, on (1, 60) } });
              double top = -200.0;
              for (float f = 200.0f; f < 3000.0f; f *= 1.03f) { r.set (P::FltFreq, f); const auto a = r.run (0.1, {}); top = std::max (top, 20.0 * std::log10 ((double) a.getMagnitude (0, a.getNumSamples()) + 1.0e-9)); }
              text << "Resonancia " << (int) (100 * res) << " %: pico " << juce::String (top, 1) << " dBFS; ";
              most = top;
          }
          check (most < 12.0, "FX-29: la resonancia de Clean no pasa de +12 dBFS sin limitador", text);
      } },
    { "ANA-17", []
      {
          // The mechanism itself. The same strikes with one more at the end: until it, nothing changes; in its first samples
          // (a strike starts from nothing) what changes is what it cuts of the ones before.
          Rig r;
          r.proc.loadSampleNow (sound ("saw")); r.wait();
          const auto s = r.proc.getSample();
          juce::String text;
          double worst[2] {};
          for (int k = 0; k < 2; ++k)
          {
              const int step = k == 0 ? 32 * 600 : 32 * 63;           // 400 ms, 42 ms
              for (int hits = 4; hits < 10; ++hits)
              {
                  Audio a[2];
                  for (int more = 0; more < 2; ++more)
                  {
                      auto mech = std::make_unique<Mechanism>();
                      mech->prepare (48000.0); mech->seed (1);
                      Mechanism::Note note;
                      a[more].setSize (2, step * hits + 64); a[more].clear();
                      for (int i = 0; i + 32 <= a[more].getNumSamples(); i += 32)
                      {
                          if (i % step == 0 && i / step < hits + more) mech->keyDown (Mechanism::RealPiano, 1.0f, *s, note);
                          mech->process (a[more].getWritePointer (0, i), a[more].getWritePointer (1, i), 32, *s, 0.0f);
                      }
                  }
                  const int at = step * hits;
                  const double cut = std::abs (a[1].getSample (0, at) - a[0].getSample (0, at)), top = a[0].getMagnitude (0, at);
                  worst[k] = std::max (worst[k], cut / top);
              }
              text << "golpes cada " << step / 48 << " ms: el nuevo corta de golpe " << juce::String (20.0 * std::log10 (worst[k] + 1.0e-6), 1) << " dB del pico; ";
          }
          // (27-12-2026: a strike's own first sample is not nothing. One alone, on silence, is what there is to compare with.)
          double own = 0.0;
          for (int seed = 1; seed <= 12; ++seed)
          {
              auto mech = std::make_unique<Mechanism>(); mech->prepare (48000.0); mech->seed (seed);
              Mechanism::Note note; Audio one (2, 9600); one.clear();
              mech->keyDown (Mechanism::RealPiano, 1.0f, *s, note);
              for (int i = 0; i + 32 <= 9600; i += 32) mech->process (one.getWritePointer (0, i), one.getWritePointer (1, i), 32, *s, 0.0f);
              own = std::max (own, std::abs ((double) one.getSample (0, 0)) / one.getMagnitude (0, 9600));
          }
          text << "un golpe solo empieza a " << juce::String (20.0 * std::log10 (own + 1.0e-6), 1) << " dB";
          check (worst[1] < 0.003 + 1.2 * own, "ANA-17: con golpes seguidos el Mecanismo no corta los anteriores", text);
      } },
    { "SEQ-11", []
      {
          // The host's panic (All Sound Off, All Notes Off) with the pedal down, and ARP on or off
          juce::String text;
          double left[2][2] {};
          for (int arp = 0; arp < 2; ++arp)
              for (int which = 0; which < 2; ++which)
              {
                  Rig r;
                  r.proc.setPlayHead (&r.tempo);
                  r.proc.loadSampleNow (sound ("sine")); r.wait();
                  r.sustained();
                  r.set (P::ArpOn, arp > 0 ? 1.0f : 0.0f);
                  r.wait();
                  r.run (1.0, { { 0.02, Midi::controllerEvent (1, 64, 127) }, { 0.05, on (1, 60) }, { 0.06, on (1, 64) } });
                  const auto a = r.run (1.5, { { 0.1, Midi::controllerEvent (1, which == 0 ? 120 : 123, 0) } });
                  left[arp][which] = db (a, 0.6, 1.4, r.rate);
                  r.proc.setPlayHead (nullptr);
              }
          text << "CC120 (callar todo): sin ARP " << juce::String (left[0][0], 1) << " dB, con ARP " << juce::String (left[1][0], 1) << "; CC123 (soltar todo): sin ARP " << juce::String (left[0][1], 1) << ", con ARP " << juce::String (left[1][1], 1);
          check (left[1][0] < -80.0, "SEQ-11: con ARP y pedal, el panico del programa calla el sonido", text);
      } },
    { "MOT1-07", []
      {
          // The same note (Respiracion up) after others, and in a Reanima that has played nothing: the same sound?
          juce::String text;
          double worst = -200.0;
          for (int e = 0; e < 4; ++e)
              for (const float breath : { 0.0f, 1.0f })
              {
                  Audio a[2];
                  for (int k = 0; k < 2; ++k)
                  {
                      Rig r;
                      r.proc.engine.keySeeds.store (true);        // each note's chance from its key: what is left is what the voice kept
                      r.proc.loadSampleNow (sound ("sine")); r.wait();
                      r.set (P::Engine, (float) e); r.wait();
                      r.sustained();
                      r.set (P::PolyMode, 0.0f);
                      auto* q = r.proc.apvts.getParameter (P::defs()[(size_t) P::Breath].id); q->setValueNotifyingHost (breath);
                      r.wait();
                      if (k == 1) for (int i = 0; i < 40; ++i) r.run (0.25, { { 0.01, on (1, 48 + (i * 7) % 24) }, { 0.18, off (1, 48 + (i * 7) % 24) } });
                      else r.run (10.0, {});
                      r.run (1.0, {});
                      a[k] = r.run (1.0, { { 0.05, on (1, 60) } });
                  }
                  const double whole = db (a[0], 0.1, 1.0, 48000.0);
                  for (int ch = 0; ch < 2; ++ch) a[1].addFrom (ch, 0, a[0], ch, 0, a[1].getNumSamples(), -1.0f);
                  const double d = db (a[1], 0.1, 1.0, 48000.0) - whole;
                  text << juce::String::charToString ((juce::juce_wchar) ('A' + e)) << (breath > 0.0f ? " con " : " sin ") << "Respiracion " << juce::String (d, 1) << " dB; ";
                  if (breath > 0.0f) worst = std::max (worst, d);
              }
          check (worst < -60.0, "MOT1-07: una nota suena igual tras otras notas que sola (Respiracion al maximo)", "diferencia: " + text);
      } },
    { "FX-18", []
      {
          // Delay at 192 kHz, from 1/4 to the longest division by hand: where the echo falls
          juce::String text;
          double late[2] {};
          for (int k = 0; k < 2; ++k)
          {
              Rig r (192000.0, 512);
              r.tempo.bpm = 90.0;
              r.proc.setPlayHead (&r.tempo);
              const int n = 9600;
              Audio t (2, n); t.clear();
              for (int i = 0; i < 40; ++i) for (int ch = 0; ch < 2; ++ch) t.setSample (ch, 100 + i, 0.9f * (float) std::sin (juce::MathConstants<double>::pi * i / 40.0));
              const auto file = folder.getChildFile ("toque192.wav");
              juce::WavAudioFormat wav;
              if (auto w = writerFor (wav, file, 192000.0, 2, 24)) w->writeFromAudioSampleBuffer (t, 0, n);
              r.proc.loadSampleNow (file); r.wait();
              r.sustained();
              const auto& spec = Fx::spec (Fx::Delay);
              r.set (P::fxType (0), (float) Fx::Delay); r.set (P::fxOn (0), 1.0f); r.set (P::fxMix (0), 0.5f);
              const auto put = [&] (int p, float norm) { r.set (P::fxParam (0, p), norm); };
              for (size_t p = 0; p < spec.params.size(); ++p) put ((int) p, Fx::toNorm (spec.params[p], spec.params[p].def));
              int division = -1;
              for (size_t p = 0; p < spec.params.size(); ++p) if (juce::String::fromUTF8 (spec.params[p].name).containsIgnoreCase ("n L")) division = (int) p;
              if (k == 0) put (division, 0.0f);         // from the shortest one to the longest; k == 1: the longest from the start
              else put (division, 1.0f);
              r.run (1.0, {});
              put (division, 1.0f);
              if (k == 1) { r.proc.reset(); }
              r.run (8.0, {});
              const auto a = r.run (7.0, { { 0.05, on (1, 60) }, { 0.2, off (1, 60) } });
              int hit = 0, echo = 0;
              float top = 0.0f, second = 0.0f;
              for (int i = 0; i < 192000 / 2; ++i) if (std::abs (a.getSample (0, i)) > top) { top = std::abs (a.getSample (0, i)); hit = i; }
              for (int i = 192000 / 2; i < a.getNumSamples(); ++i) if (std::abs (a.getSample (0, i)) > second) { second = std::abs (a.getSample (0, i)); echo = i; }
              late[k] = (echo - hit) / 192.0;
              text << (k == 0 ? "desde la division mas corta: " : "puesta desde el principio: ") << juce::String (late[k], 3) << " ms (eco a " << juce::String (20.0 * std::log10 (second / std::max (1.0e-9f, top)), 1) << " dB); ";
              r.proc.setPlayHead (nullptr);
          }
          check (std::abs (late[0] - late[1]) < 0.05, "FX-18: el eco cae en su sitio tras cambiar la division", text);
      } },
    { "PRIO-01", []
      {
          // The analysis runs at low priority: how long a load takes with the computer free, and with every core busy at normal
          // priority (threads of this same program that only count)
          juce::String text;
          double took[3] {};
          const int cores = juce::SystemStats::getNumCpus();
          const int busy[] = { 0, cores / 2, cores };
          for (int k = 0; k < 3; ++k)
          {
              std::atomic<bool> stop { false };
              std::vector<std::thread> load;
              for (int i = 0; i < busy[k]; ++i) load.emplace_back ([&stop] { volatile double x = 1.0; while (! stop.load (std::memory_order_relaxed)) for (int j = 0; j < 1000; ++j) x = x * 1.0000001 + 1.0e-9; });
              Rig r;
              r.set (P::Engine, 2.0f);
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.loadSampleNow (sound ("pluck"));
              r.wait (180000);
              took[k] = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              stop = true;
              for (auto& t : load) t.join();
              r.wait();
              text << busy[k] << " de " << cores << " nucleos ocupados: " << juce::String (took[k], 1) << " s; ";
          }
          check (took[2] < 10.0 * took[0], "PRIO-01: con el equipo lleno, cargar un sample no tarda sin limite", text);
      } },
    // With engine A as it comes, only loading samples: what is freed is filled with a huge number (REANIMA_LIBERADA=7e), or kept (=guarda).
    // The whole analysis runs in the background with any engine. It ends the program, or it does not.
    { "MOT1-02B", []
      {
          int loaded = 0;
          for (int round = 0; round < 3; ++round)
              for (const char* what : { "voice", "pad", "pluck", "chord", "kick", "noise", "saw", "bell" })
              {
                  Rig r;
                  r.proc.loadSampleNow (sound (what));
                  r.wait();
                  for (int i = 0; i < 100 && ! (r.proc.getSample() != nullptr && r.proc.getSample()->forAllEngines); ++i) { juce::Thread::sleep (50); r.proc.serviceMessageThread(); }
                  std::printf ("%s: motor %d, analisis entero %d\n", what, (int) r.proc.paramValue (P::Engine), r.proc.getSample() != nullptr && r.proc.getSample()->forAllEngines ? 1 : 0);
                  std::fflush (stdout);
                  ++loaded;
              }
          check (loaded == 24, "MOT1-02B: cargar samples con el motor A no cierra el programa", juce::String (loaded));
      } },
    { "COMP-01", []
      {
          // What automation is made of, against 1.0 (tests/Mandos_1_0.txt, written by «confirma MANDOS» with it): each control of then is there, with its
          // range, its curve, its options in their order and its version hint; and one added since carries a hint larger than all of those (EST-25)
          const auto lines = juce::StringArray::fromLines (mandos());
          const auto then = juce::StringArray::fromLines (juce::File (__FILE__).getSiblingFile ("Mandos_1_0.txt").loadFileAsString());
          std::map<juce::String, juce::String> now; for (const auto& l : lines) if (l.isNotEmpty()) now[l.upToFirstOccurrenceOf ("|", false, false)] = l;
          juce::String moved; int count = 0, largest = 0, late = 0;
          for (const auto& l : then)
          {
              if (l.isEmpty()) continue;
              ++count; largest = std::max (largest, l.fromLastOccurrenceOf ("|", false, false).getIntValue());
              const auto id = l.upToFirstOccurrenceOf ("|", false, false); const auto it = now.find (id);
              if (it == now.end()) moved << id << " ya no esta; "; else if (it->second != l) moved << "era " << l << " y es " << it->second << "; ";
              if (it != now.end()) now.erase (it);
          }
          for (const auto& [id, l] : now) if (l.fromLastOccurrenceOf ("|", false, false).getIntValue() <= largest) { ++late; moved << id << " es nuevo y no lleva un numero mayor que " << largest << "; "; }
          check (count > 400 && moved.isEmpty(), "COMP-01 y EST-25: los mandos de la 1.0 siguen como eran para la automatizacion, y los nuevos van detras", juce::String (count) + " mandos de la 1.0, " + juce::String ((int) now.size()) + " nuevos. " + moved);
      } },
    { "MANDOS", []
      {
          const auto file = folder.getChildFile ("Mandos.txt"); file.replaceWithText (mandos(), false, false, "\n");
          std::printf ("MANDOS %s\n%s", file.getFullPathName().toRawUTF8(), mandos().toRawUTF8()); check (true, "MANDOS: escritos", "");
      } },
    { "VAL-01", []
      {
          // Every control's text read back gives the same text (what a CLAP host asks), short, over a hundred places of its travel and at its ends
          Rig r; int bad = 0, longest = 0; juce::String text, sample;
          for (auto* p : r.proc.getParameters())
              for (int k = 0; k <= 100; ++k)
              {
                  const float v = (float) k / 100.0f; const auto one = p->getText (v, 128); const float back = p->getValueForText (one); const auto two = p->getText (back, 128);
                  const float again = p->getValueForText (two); longest = std::max (longest, one.length());
                  const auto three = p->getText (p->getValueForText (juce::String (one.toRawUTF8())), 128);      // (as CLAP's wrapper passes it: byte by byte)
                  if (one != two || back != again || one != three) { if (++bad <= 6) text << p->getName (40) << ": " << one << " -> " << two << "; "; }
              }
          for (const int i : { (int) P::E2D, (int) P::FltFreq, (int) P::MstOutput, (int) P::GrainDensity }) { auto* p = r.proc.apvts.getParameter (P::defs()[(size_t) i].id); sample << p->getName (40) << " " << p->getText (0.5f, 128) << "; "; }
          check (bad == 0 && longest < 40, "VAL-01: el texto de cada mando, leido de vuelta, es el mismo", juce::String (bad) + " distintos; el mas largo " + juce::String (longest) + " letras; por ejemplo " + sample + text);
      } },
    { "MOT1-09", []
      {
          // Vel -> Ataque to the top and a soft note: when the sound reaches half of its level, against the same with the velocity off. A sound
          // that swells by itself in 200 ms, Stretch on
          Audio a (2, 96000);
          for (int i = 0; i < a.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch)
              { double v = 0.0; for (int h = 1; h < 9; ++h) v += std::sin (2.0 * juce::MathConstants<double>::pi * 130.8128 * h * i / 48000.0 + h) / h; a.setSample (ch, i, 0.25f * (float) (v * std::min (1.0, i / 9600.0) * std::exp (-i / 60000.0))); }
          const auto file = folder.getChildFile ("sube.wav");
          { file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, a.getNumSamples()); }
          // Vel -> Ataque at the top with a note at 20 is an Ataque 1 + 3 (1 - 20/127) times longer: is that how it sounds?
          juce::String text; double worst = -200.0;
          for (const int e : { (int) P::EngineReenvelope, (int) P::EngineResynth, (int) P::EngineHybrid })
          {
              Audio out[2];
              for (int k = 0; k < 2; ++k)
              {
                  Rig r; r.proc.engine.keySeeds.store (true); r.proc.loadSampleNow (file); r.wait(); r.set (P::Engine, (float) e); r.wait();
                  r.set (P::Stretch, 1.0f); r.set (P::VelAttack, k == 0 ? 1.0f : 0.0f);
                  r.set (P::AmpA, k == 0 ? 100.0f : 100.0f * (float) (1.0 + 3.0 * (1.0 - 20.0 / 127.0))); r.wait();
                  out[k] = r.run (2.5, { { 0.1, Midi::noteOn (1, 60, (juce::uint8) 20) } });
              }
              Audio d (out[0]); for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, out[1], ch, 0, d.getNumSamples(), -1.0f);
              const double diff = db (d, 0.1, 1.5, 48000.0) - db (out[1], 0.1, 1.5, 48000.0);
              text << "motor " << e << ": diferencia " << juce::String (diff, 1) << " dB; ";
              worst = std::max (worst, diff);
          }
          check (worst < -30.0, "MOT1-09: Vel -> Ataque suena igual que ese mismo Ataque puesto a mano en B, C y D", text);
      } },
    { "SON-08", []
      {
          // Engine E: Tamano and Densidad moved from end to end at once under a held note: the biggest step from a sample to the next, against at rest
          for (const int q : { (int) P::GrainMs, (int) P::GrainDensity })
          {
              Rig r; r.proc.engine.keySeeds.store (true); r.proc.loadSampleNow (sound ("sine")); r.wait(); r.set (P::Engine, (float) P::EngineGranular); r.wait(); r.sustained(); r.wait();
              const auto to = [&] (float v) { r.proc.apvts.getParameter (P::defs()[(size_t) q].id)->setValueNotifyingHost (v); };
              to (0.5f);
              const auto still = r.run (1.5, { { 0.05, on (1, 60) } });
              Audio moved (2, 0); double most = 0.0, rest = 0.0;
              const auto jump = [] (const Audio& a, int from) { double m = 0.0; for (int i = from; i < a.getNumSamples(); ++i) m = std::max (m, (double) std::abs (a.getSample (0, i) - 2.0f * a.getSample (0, i - 1) + a.getSample (0, i - 2))); return m; };
              rest = jump (still, 48000);
              for (int k = 0; k < 8; ++k) { to (k % 2 == 0 ? 0.9f : 0.2f); most = std::max (most, jump (r.run (0.4, {}), 2)); }
              check (most < rest * 4.0, juce::String ("SON-08: motor E: mover ") + (q == P::GrainMs ? "Tamano" : "Densidad") + " de golpe no chasca", "pico " + juce::String (20.0 * std::log10 (most + 1.0e-9), 1) + " dB; en reposo " + juce::String (20.0 * std::log10 (rest + 1.0e-9), 1));
          }
      } },
    { "MOT1-10", []
      {
          // Textura at full, a sample of 1 s, a note held 6 s: is the texture still there after the sample would have ended? The bed alone, for comparison
          for (const int e : { (int) P::EngineRebuild, (int) P::EngineReenvelope, (int) P::EngineHybrid })
          {
              Audio out[2];
              for (int k = 0; k < 2; ++k)
              {
                  Rig r; r.proc.loadSampleNow (sound ("saw")); r.wait(); r.set (P::Engine, (float) e); r.wait();
                  r.sustained(); r.set (P::GrainMix, (float) k); r.wait();
                  out[k] = r.run (6.0, { { 0.05, on (1, 60) } });
              }
              Audio d (out[1]); for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, out[0], ch, 0, d.getNumSamples(), -1.0f);
              const double early = db (d, 0.1, 0.4, 48000.0), later = db (d, 4.0, 5.5, 48000.0);
              check (later > early - 20.0, "MOT1-10: la Textura sigue en una nota mantenida, motor " + juce::String (e), "lo que pone la Textura: al principio " + juce::String (early, 1) + " dB, a los 4-5,5 s " + juce::String (later, 1)
                                                + "; la nota sin ella " + juce::String (db (out[0], 0.1, 0.4, 48000.0), 1) + " y " + juce::String (db (out[0], 4.0, 5.5, 48000.0), 1));
          }
      } },
    { "MOT2-21", []
      {
          // LOOP Complex with one note held for more than 2^31 samples at 192 kHz (3.1 h of sound, as fast as this goes): it goes on sounding
          Rig r (192000.0, 2048); r.proc.setPlayHead (&r.tempo); r.tempo.playing = true;
          r.proc.loadSampleNow (sound ("loop")); r.wait();
          r.set (P::PlayMode, 1.0f); r.set (P::LoopWarp, 1.0f); r.set (P::LoopSync, 1.0f); r.set (P::LoopAlgo, (float) P::LoopComplex); r.wait();
          r.run (0.5, { { 0.05, on (1, 60) } });
          const auto t0 = juce::Time::getMillisecondCounterHiRes();
          double lowest = 200.0, first = 0.0; juce::String text; bool dead = false;
          for (int minute = 0; minute < 200 && ! dead; ++minute)
          {
              const auto a = r.run (60.0, {}); const double v = db (a, 0.0, 60.0, 192000.0);
              if (minute == 0) first = v;
              lowest = std::min (lowest, v); dead = v < first - 6.0;
              if (minute % 20 == 0 || dead) { std::printf ("  minuto %d: %.1f dB (%.0f s de reloj)\n", minute, v, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0); std::fflush (stdout); }
              if (dead) text << "cae en el minuto " << minute << "; ";
          }
          r.proc.setPlayHead (nullptr);
          check (! dead, "MOT2-21: LOOP Complex sigue sonando con una nota mantenida mas de 3,1 h a 192 kHz", text + "primer minuto " + juce::String (first, 1) + " dB, el mas bajo " + juce::String (lowest, 1));
      } },
    { "MOT2-16", []
      {
          // The cuts moved again and again (as a drag does) while each key of the slices is struck: how many come out silent, against none moved
          int lost[2] {}, struck = 0;
          for (int k = 0; k < 2; ++k)
          {
              Rig r (48000.0, 32); r.proc.loadSampleNow (sound ("loop")); r.wait();
              r.set (P::PlayMode, 1.0f); r.set (P::LoopKind, 1.0f); r.wait(); r.run (0.3, {});
              const int first = P::sliceFirstKey (r.get (P::SliceStart), 8);
              std::vector<int> cuts; for (int c = 0; c < 8; ++c) cuts.push_back (c * r.proc.getSample()->length / 8);
              r.proc.engine.setSlices (cuts);
              std::atomic<bool> stop { false };
              std::thread other ([&] { while (! stop) { if (k == 1) r.proc.engine.setSlices (cuts); else std::this_thread::yield(); } });
              struck = 0;
              for (int i = 0; i < 20000; ++i)
              {
                  juce::ignoreUnused (i); Audio b (4, 32); b.clear(); juce::MidiBuffer m; m.addEvent (Midi::allSoundOff (1), 0); r.proc.engine.reset();
                  Audio v (b.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), 32); r.proc.processBlock (v, m);
                  juce::MidiBuffer n; n.addEvent (on (1, first), 0); r.proc.processBlock (v, n); ++struck; lost[k] += r.voices() == 0 ? 1 : 0;
              }
              stop = true; other.join();
          }
          check (lost[1] == lost[0], "MOT2-16: ninguna nota de slice se pierde mientras se mueven los cortes", juce::String (lost[1]) + " de " + juce::String (struck) + " perdidas moviendolos, " + juce::String (lost[0]) + " sin moverlos");
      } },
    { "FX-27", []
      {
          // The splitters with their crossovers at the top, at low rates (some hosts export at 22.05 or 32 kHz)
          for (const double rate : { 16000.0, 22050.0, 32000.0, 44100.0 })
              for (const int type : { (int) Fx::SplitLH, (int) Fx::SplitLMH })
              {
                  double level[2] {}; bool good = true; int silenced = 0; float most = 0.0f;
                  for (int k = 0; k < 2; ++k)
                  {
                      Rig r (rate, 128); r.proc.loadSampleNow (sound ("noise")); r.wait(); r.sustained(); r.set (P::MstLimiter, 0.0f);
                      r.set (P::fxType (0), (float) type); r.set (P::fxOn (0), (float) k);
                      r.proc.apvts.getParameter (P::defs()[(size_t) P::fxParam (0, type == Fx::SplitLH ? 0 : 1)].id)->setValueNotifyingHost (1.0f);
                      r.wait();
                      const auto a = r.run (1.5, { { 0.05, on (1, 60) } });
                      for (int i = 0; i < a.getNumSamples(); ++i) good = good && std::isfinite (a.getSample (0, i));
                      level[k] = db (a, 0.3, 1.4, rate); silenced += (int) r.proc.nonFiniteBlocks.load(); most = std::max (most, a.getMagnitude (0, a.getNumSamples()));
                  }
                  check (good && silenced == 0 && std::abs (level[1] - level[0]) < 3.0, "FX-27: " + juce::String (type == Fx::SplitLH ? "Splitter L/H" : "Splitter L/M/H") + " con el cruce a 16 kHz, a " + juce::String ((int) rate) + " Hz",
                         "nivel apagado " + juce::String (level[0], 1) + " dB, encendido " + juce::String (level[1], 1) + ", bloques silenciados " + juce::String (silenced) + ", pico " + juce::String (juce::Decibels::gainToDecibels (most), 1) + " dBFS");
              }
      } },
    { "FX-28", []
      {
          // EQ, Peak at 20 Hz, Q 10, +24 dB, by rate: what comes out under 40 Hz with a tone of 130.8 Hz in (it should add nothing there)
          juce::String text; double at48 = 0.0, worst = -200.0;
          for (const double rate : { 48000.0, 96000.0, 192000.0 })
          {
              double low[2] {};
              for (int k = 0; k < 2; ++k)
              {
                  Rig r (rate, 128); r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained();
                  r.set (P::fxType (0), (float) Fx::EQ); r.set (P::fxOn (0), (float) k); r.set (P::MonoBass, 0.0f);
                  const auto to = [&] (int q, float v) { r.proc.apvts.getParameter (P::defs()[(size_t) P::fxParam (0, q)].id)->setValueNotifyingHost (v); };
                  to (0, 0.5f); to (1, 0.0f); to (2, 1.0f); to (3, 1.0f); r.wait();
                  const auto a = r.run (5.0, { { 0.05, on (1, 60) } });
                  // everything from 5 to 40 Hz, bin by bin over 3 s (Hann)
                  const int from = (int) (1.5 * rate), n = (int) (3.0 * rate); double sum = 0.0;
                  for (double f = 5.0; f < 40.0; f += 1.0 / 3.0)
                  {
                      double re = 0.0, im = 0.0;
                      for (int i = 0; i < n; i += 4) { const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / n), p = 2.0 * juce::MathConstants<double>::pi * f * i / rate; re += w * a.getSample (0, from + i) * std::cos (p); im += w * a.getSample (0, from + i) * std::sin (p); }
                      sum += (re * re + im * im) * 4.0 / ((n / 4.0) * (n / 4.0));
                  }
                  low[k] = 10.0 * std::log10 (sum + 1.0e-20);
              }
              text << (int) rate << " Hz: apagado " << juce::String (low[0], 1) << " dB, encendido " << juce::String (low[1], 1) << "; ";
              if (rate < 50000.0) at48 = low[1]; else worst = std::max (worst, low[1]);
          }
          check (worst < at48 + 1.0, "FX-28: un ecualizador a 20 Hz no anade a 96 y 192 kHz mas ruido grave que a 48", text);
      } },
    { "SEQ-14", []
      {
          // CHD on, a scale of five notes: two white keys that give the same note, both down; one let go, does the chord go on?
          Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained();
          r.set (P::ChdOn, 1.0f); r.set (P::KeySource, 0.0f); r.set (P::KeyScale, 9.0f); r.wait(); r.run (0.1, {});
          const auto degree = [&] (int key) { return Chd::degreeNote (key, (int) r.get (P::KeyRoot), (int) r.get (P::KeyScale)); };
          int a = -1, b = -1;
          for (int x = 60; x < 96 && a < 0; ++x) for (int y = x + 1; y < 96 && a < 0; ++y) if (degree (x) >= 0 && degree (x) == degree (y)) { a = x; b = y; }
          if (a < 0) { check (true, "SEQ-14: no hay dos teclas que den la misma nota", {}); return; }
          const auto out = r.run (3.0, { { 0.1, on (1, a) }, { 0.6, on (1, b) }, { 1.5, off (1, b) } });
          const double both = db (out, 0.9, 1.4, 48000.0), one = db (out, 2.0, 2.9, 48000.0);
          check (one > both - 12.0, "SEQ-14: soltar una de dos teclas que dan la misma nota no calla el acorde", "teclas " + juce::String (a) + " y " + juce::String (b) + ": con las dos " + juce::String (both, 1) + " dB, soltada una " + juce::String (one, 1));
      } },
    { "ANA-13", []
      {
          // The note read of a low sound, by the rate of the file
          juce::String text; bool ok = true;
          for (const double hz : { 32.703, 36.708, 41.203, 48.999, 55.0 })
              for (const double rate : { 48000.0, 192000.0, 352800.0, 384000.0 })
              {
                  Audio a (1, (int) (1.5 * rate)); for (int i = 0; i < a.getNumSamples(); ++i) { const double t = i / rate; a.setSample (0, i, 0.6f * (float) ((std::sin (2.0 * juce::MathConstants<double>::pi * hz * t) + 0.2 * std::sin (4.0 * juce::MathConstants<double>::pi * hz * t)) * std::exp (-t * 2.0))); }
                  const auto file = folder.getChildFile ("grave.wav");
                  { file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, a.getNumSamples()); }
                  Rig r; r.proc.loadSampleNow (file); r.wait();
                  const auto s = r.proc.getSample(); const double got = s != nullptr ? 261.6256 * std::pow (2.0, (s->rootMidi - 60.0) / 12.0) : 0.0, cents = got > 0.0 ? 1200.0 * std::log2 (got / hz) : 9999.0;
                  if (std::abs (cents) > 30.0) { ok = false; text << hz << " Hz a " << (int) rate << ": lee " << juce::String (got, 2) << " Hz; "; }
              }
          check (ok, "ANA-13: la nota de un bajo se lee igual a cualquier frecuencia del archivo", text);
      } },
    { "ANA-12", []
      {
          // The memory of one instance with a click of 50 ms, by the rate of the file
          juce::String text; double size[4] {}; int k = 0;
          for (const double rate : { 48000.0, 96000.0, 192000.0, 384000.0 })
          {
              Audio a (1, (int) (0.05 * rate)); juce::Random rng (1); for (int i = 0; i < a.getNumSamples(); ++i) a.setSample (0, i, (rng.nextFloat() - 0.5f) * std::exp (-(float) (i / rate) * 60.0f));
              const auto file = folder.getChildFile ("clic.wav");
              { file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, a.getNumSamples()); }
              const double before = memoryMB(); Rig r; r.proc.loadSampleNow (file); r.wait();
              for (int i = 0; i < 200 && ! (r.proc.getSample() != nullptr && r.proc.getSample()->forAllEngines); ++i) { juce::Thread::sleep (50); r.proc.serviceMessageThread(); }
              size[k] = memoryMB() - before; text << (int) rate << " Hz: " << juce::String (size[k], 0) << " MB; "; ++k;
          }
          check (size[3] < 2.0 * size[0] + 50.0, "ANA-12: un sample de 50 ms ocupa parecido a cualquier frecuencia", text);
      } },
    { "EST-12", []
      {
          // An old project (without the mark "the root comes from the name") with a sample whose name says F#; another loaded and Undo: does the mark come back wrong?
          const auto named = folder.getChildFile ("Bass F#.wav"); named.deleteFile(); sound ("sine").copyFileTo (named);
          Rig r; r.proc.loadSampleNow (named); r.wait();
          juce::MemoryBlock state; r.proc.getStateInformation (state);
          auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
          if (xml == nullptr) { check (false, "EST-12: (la prueba no lee el estado)", {}); return; }
          xml->removeAttribute ("nameRootHint"); juce::AudioProcessor::copyXmlToBinary (*xml, state);
          r.proc.setStateInformation (state.getData(), (int) state.getSize()); r.wait();
          for (int i = 0; i < 40; ++i) { messages (25); r.proc.serviceMessageThread(); }
          const bool first = r.proc.usesNameRoot();
          r.proc.loadSample (sound ("saw")); messages (100); r.wait();
          for (int i = 0; i < 40; ++i) { messages (25); r.proc.serviceMessageThread(); }
          const bool other = r.proc.usesNameRoot(), undone = r.proc.undo(); messages (100); r.wait();
          check (undone && r.proc.usesNameRoot() == first, "EST-12: Deshacer la carga de otro sample devuelve la marca de la nota del nombre",
                 juce::String ("proyecto antiguo ") + (first ? "si" : "no") + ", con otro sample " + (other ? "si" : "no") + ", tras Deshacer " + (r.proc.usesNameRoot() ? "si" : "no") + (undone ? "" : " (no habia nada que deshacer)"));
      } },
    { "UI-10", []
      {
          // The drone's curve drawn for 1.2 s, then Undo and Redo: is the whole stroke in the history?
          Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.set (P::Engine, (float) P::EngineDrone); r.wait();
          std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditorAndMakeActive());
          messages (600);
          auto* c = find (*editor, [] (juce::Component& x) { return dynamic_cast<DroneCurveView*> (&x) != nullptr; });
          if (c == nullptr) { check (false, "UI-10: (la prueba no encuentra la curva)", {}); return; }
          c->setSize (400, 160); messages (400);
          const auto curve = [&] { std::array<float, Drone::curvePoints> v {}; for (int i = 0; i < Drone::curvePoints; ++i) v[(size_t) i] = r.proc.getDroneCurve (i); return v; };
          const auto apart = [] (const auto& a, const auto& b) { int n = 0; for (size_t i = 0; i < a.size(); ++i) n += std::abs (a[i] - b[i]) > 0.01f ? 1 : 0; return n; };
          const auto start = curve();
          const juce::Point<float> from (20.0f, 120.0f); c->mouseDown (mouse (*c, from, from));
          for (int i = 1; i <= 24; ++i) { messages (50); r.proc.serviceMessageThread(); const juce::Point<float> at (20.0f + 15.0f * i, i % 2 ? 40.0f : 120.0f); c->mouseDrag (mouse (*c, at, from)); }
          for (int i = 0; i < 25; ++i) { messages (20); r.proc.serviceMessageThread(); }          // (still for half a second with the button down, and on)
          c->mouseDrag (mouse (*c, { 200.0f, 60.0f }, from)); messages (20); r.proc.serviceMessageThread();
          c->mouseUp (mouse (*c, { 200.0f, 60.0f }, from));
          for (int i = 0; i < 40; ++i) { messages (25); r.proc.serviceMessageThread(); }
          const auto drawn = curve(); r.proc.undo(); messages (100); const auto undone = curve(); r.proc.redo(); messages (100); const auto again = curve();
          check (apart (drawn, start) > 0 && apart (undone, start) == 0 && apart (again, drawn) == 0, "UI-10: Deshacer y Rehacer un trazo largo de la curva lo devuelven entero",
                 "puntos que cambia el trazo " + juce::String (apart (drawn, start)) + ", que quedan mal tras Deshacer " + juce::String (apart (undone, start)) + ", tras Rehacer " + juce::String (apart (again, drawn)));
          editor.reset();
      } },
    { "UI-12", []
      {
          // Pictures of the window as it opens and after the mode is changed in another one, of EDICION too. REANIMA_DIA=1: it opens by day
          // (kept in the settings before the first window). imagenes.py compares those of two runs
          const bool day = juce::SystemStats::getEnvironmentVariable ("REANIMA_DIA", "0") == "1"; const juce::String mode (day ? "dia" : "noche");
          {
              juce::PropertiesFile::Options o; o.applicationName = "Reanima"; o.folderName = "Blackpanda/Reanima"; o.filenameSuffix = ".settings"; o.osxLibrarySubFolder = "Application Support";
              juce::PropertiesFile f (o); f.setValue ("dayMode", day); f.saveIfNeeded();
          }
          auto r = std::make_unique<Rig>(); r->proc.setPlayHead (&r->tempo); r->proc.setWelcomeShown(); r->proc.loadSampleNow (sound ("loop")); r->wait(); r->run (0.2, {});
          const auto save = [&] (juce::Component& c, const juce::String& what)
          {
              const auto f = pictures ((what + "_" + mode + ".png").toRawUTF8());
              if (auto o = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), *o);
              std::printf ("  imagen %s\n", f.getFullPathName().toRawUTF8()); std::fflush (stdout);
          };
          std::unique_ptr<juce::AudioProcessorEditor> e (r->proc.createEditorAndMakeActive()); messages (1200);
          auto* ed = dynamic_cast<ReanimaEditor*> (e.get());
          if (ed == nullptr || ed->nuevaUi() == nullptr) { check (false, "UI-12: (la prueba no abre la ventana)", {}); return; }
          save (*e, "nueva"); r->set (P::PlayMode, 1.0f); ed->nuevaUi()->setEditing (true); messages (400);
          if (auto* v = dynamic_cast<EditView*> (find (*e, [] (juce::Component& c) { return dynamic_cast<EditView*> (&c) != nullptr; }))) { v->setSnapsToGrid (true); r->proc.apvts.state.setProperty ("editGrid", 3, nullptr); v->repaint(); }
          messages (800); save (*e, "edicion"); ed->nuevaUi()->setEditing (false); messages (600);
          Theme::setDayMode (! day); e->repaint(); messages (1000); save (*e, "cambiada_desde");
          e.reset(); r->proc.setPlayHead (nullptr); Theme::setDayMode (false);
      } },
    { "UI-15", []
      {
          // The window goes while a source of the matrix is being dragged: is the mark (one for the whole program) put back?
          Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait();
          std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive()); messages (500);
          auto* ed = dynamic_cast<ReanimaEditor*> (e.get());
          if (ed == nullptr) { check (false, "UI-15: (la prueba no abre la ventana)", {}); return; }
          ed->dragOperationStarted (juce::DragAndDropTarget::SourceDetails (ModDrag::description (P::SrcLfo1), ed, {}));
          const int during = ModDrag::dragging; e.reset(); messages (100); const int after = ModDrag::dragging; ModDrag::dragging = -1;
          check (during > 0 && after == -1, "UI-15: cerrar la ventana mientras se arrastra una fuente deja de arrastrarla", "durante " + juce::String (during) + ", despues de cerrar " + juce::String (after));
      } },
    { "UI-24", []
      {
          // A WAV of one sample per channel, its window drawn in LOOP (reads before the audio: only a memory checker says so)
          const auto file = folder.getChildFile ("una.wav"); Audio a (2, 1); a.setSample (0, 0, 0.5f); a.setSample (1, 0, 0.5f);
          { file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, 1); }
          Rig r; r.proc.loadSampleNow (file); r.wait(); const bool loaded = r.proc.getSample() != nullptr; r.set (P::PlayMode, 1.0f); r.wait();
          std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive()); messages (900);
          const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f); r.run (0.3, { { 0.05, on (1, 60) } }); e.reset();
          check (img.isValid(), "UI-24: un sample de una sola muestra se dibuja y se toca sin cerrarse", loaded ? "cargado" : "no se carga");
      } },
    { "AUD-10", []
      {
          // ARP with Latch: the new chord's first note at the last sample of a block and the old chord's end just after, in the same block or in the next
          std::set<int> heard[2]; juce::String text;
          for (int k = 0; k < 2; ++k)
          {
              Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained();
              r.set (P::ArpOn, 1.0f); r.set (P::ArpLatch, 1.0f); r.set (P::ArpSync, 1.0f); r.set (P::ArpOctaves, 1.0f); r.run (0.1, {});
              const double change = (128 * 400 + (k == 0 ? 100 : 127) + 0.1) / 48000.0, after = change + 1.0 / 48000.0;
              r.run (2.0, { { 0.05, on (1, 60) }, { 0.05, on (1, 64) }, { 0.05, on (1, 67) }, { change, on (1, 62) }, { change, on (1, 65) }, { change, on (1, 69) }, { after, off (1, 60) }, { after, off (1, 64) }, { after, off (1, 67) } });
              for (int i = 0; i < 300; ++i) { r.run (0.01, {}); const auto p = r.proc.panelKeys(); for (int n = 0; n < 128; ++n) if ((p.playing[(size_t) (n / 64)] >> (n % 64)) & 1u) heard[k].insert (n); }
              text << (k == 0 ? "en el mismo bloque:" : "; en dos bloques:"); for (const int n : heard[k]) text << " " << n;
          }
          check (heard[0] == heard[1], "AUD-10: ARP con Latch: el acorde nuevo quita el viejo caiga donde caiga el corte del bloque", text);
      } },
    { "AUD-11", []
      {
          // LOOP Slice: another sample loaded and a slice struck in the first block, before the window's timer has turned; against the same a moment later
          juce::String text; bool ok = true;
          for (const int which : { 1, 3, 6 })
          {
              Rig r; r.proc.loadSampleNow (sound ("loop")); r.wait(); r.set (P::PlayMode, 1.0f); r.set (P::LoopKind, 1.0f); r.wait(); r.run (0.3, {});
              Audio a (2, 96000); for (int i = 0; i < a.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) { static const int hits[9] { 0, 9000, 15000, 27000, 33000, 48000, 60000, 81000, 96000 }; int h = 0; while (h < 7 && i >= hits[h + 1]) ++h;
                    a.setSample (ch, i, 0.6f * (float) (std::sin (2.0 * juce::MathConstants<double>::pi * (200.0 + 170.0 * h) * (i - hits[h]) / 48000.0) * std::exp (-(i - hits[h]) / 3000.0))); }
              const int old = (int) r.proc.getSliceOrder().size(); const auto file = folder.getChildFile ("escalera.wav");
              { file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, a.getNumSamples()); }
              r.proc.loadSampleNow (file);
              const int key = P::sliceFirstKey (r.get (P::SliceStart), 8) + which;
              const auto soon = r.run (0.5, { { 0.0, on (1, key) }, { 0.4, off (1, key) } });
              r.wait(); for (int i = 0; i < 20; ++i) { messages (25); r.proc.serviceMessageThread(); } const int now = (int) r.proc.getSliceOrder().size(); r.run (0.5, {}); const auto late = r.run (0.5, { { 0.0, on (1, key) }, { 0.4, off (1, key) } });
              Audio d (soon); for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, late, ch, 0, d.getNumSamples(), -1.0f);
              const double rest = db (d, 0.0, 0.1, 48000.0), level = db (late, 0.0, 0.1, 48000.0); ok = ok && rest < level - 12.0;
              text << "slice " << which + 1 << " (" << old << " cortes antes, luego " << now << "): nivel " << juce::String (level, 1) << " dB, en el primer bloque " << juce::String (db (soon, 0.0, 0.1, 48000.0), 1) << ", diferencia " << juce::String (rest, 1) << "; ";
          }
          check (ok, "AUD-11: un sample nuevo suena con sus slices desde la primera nota", text);
      } },
    { "AUD-18", []
      {
          // A held note of one sample; another loaded while the host does not process, until its whole analysis is in; then the audio goes on
          double level[2] {};
          for (int k = 0; k < 2; ++k)
          {
              Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained(); r.run (0.5, { { 0.05, on (1, 60) } });
              r.proc.loadSampleNow (sound ("noise"));
              if (k == 0) r.run (0.02, {});
              for (int i = 0; i < 1200 && ! (r.proc.getSample() != nullptr && r.proc.getSample()->forAllEngines); ++i) { juce::Thread::sleep (25); r.proc.serviceMessageThread(); }
              r.wait(); const auto a = r.run (1.0, {}); level[k] = db (a, 0.5, 1.0, 48000.0);
          }
          check (std::abs (level[0] - level[1]) < 6.0, "AUD-18: cambiar de sample con el audio parado acaba la nota igual que con el en marcha", "con el audio en marcha " + juce::String (level[0], 1) + " dB, parado " + juce::String (level[1], 1));
      } },
    { "ANA-19", []
      {
          float x[8] { 0.9f, 0.0f, 0.0f, 0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 0.0f };
          const float with = Simd4::peakOf (x, 8); x[4] = 0.0f; const float without = Simd4::peakOf (x, 8);
          check (with == without, "ANA-19: un valor que no es un numero no tapa el pico de antes", "pico 0,9: leido " + juce::String (with, 3) + " con el, " + juce::String (without, 3) + " sin el");
      } },
    { "SEQ-10", []
      {
          // SYNC DAW with a scale of Live's that Reanima has not: a chord held while the scale changes; against two scales Reanima has
          juce::String text; bool moved[2] {};
          for (int k = 0; k < 2; ++k)
          {
              Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained();
              const auto link = [&] (int root, int mask)
              {
                  std::vector<Event> e; double at = 0.0;
                  for (const auto& [cc, v] : { std::pair<int, int> { 102, root }, { 103, 1 }, { 104, mask & 63 }, { 105, mask >> 6 } })
                  { e.push_back ({ at += 1.1 / 48000.0, Midi::controllerEvent (16, cc, 127) }); e.push_back ({ at += 1.1 / 48000.0, Midi::controllerEvent (16, cc, v) }); }
                  r.run (0.05, e); r.proc.serviceMessageThread();
              };
              const auto notes = [&] { const auto p = r.proc.panelKeys(); juce::String t; for (int n = 0; n < 128; ++n) if ((p.playing[(size_t) (n / 64)] >> (n % 64)) & 1u) t << n << " "; return t.trim(); };
              r.set (P::ChdOn, 1.0f); r.proc.setKeySync (true);
              const int odd = 1 | (1 << 1) | (1 << 4) | (1 << 6) | (1 << 9) | (1 << 11), odd2 = 1 | (1 << 1) | (1 << 3) | (1 << 6) | (1 << 8) | (1 << 10);
              link (0, k == 0 ? 1709 : odd); r.run (0.3, { { 0.05, on (1, 60) } }); const auto first = notes(); const int s1 = r.proc.keyInUse().scale;
              link (0, k == 0 ? 1453 : odd2); r.run (0.5, {}); const auto then = notes(); const int s2 = r.proc.keyInUse().scale;
              moved[k] = first != then; text << (k == 0 ? "escalas de Reanima (" : "; escalas que no tiene (") << s1 << " y " << s2 << "): " << first << " -> " << then;
          }
          check (! moved[0] && ! moved[1], "SEQ-10: cambiar la escala de Live no mueve un acorde mantenido", text);
      } },
    { "SEQ-22", []
      {
          // The pattern written as a clip at one tempo (REANIMA_BPM, 140): does it end, and where do the notes fall? By the mode (0 Arp, 1 Seq)
          const double bpm = juce::SystemStats::getEnvironmentVariable ("REANIMA_BPM", "140").getDoubleValue(); const int mode = juce::SystemStats::getEnvironmentVariable ("REANIMA_MODO", "1").getIntValue();
          const int bars = juce::SystemStats::getEnvironmentVariable ("REANIMA_COMPASES", "1").getIntValue();
          Rig r; r.tempo.bpm = bpm; r.proc.setPlayHead (&r.tempo); r.proc.loadSampleNow (sound ("sine")); r.wait();
          r.set (P::ArpOn, 1.0f); r.set (P::ArpMode, (float) mode); r.set (P::ArpSync, 1.0f); r.run (0.2, { { 0.05, on (1, 60) } });
          std::printf ("  %.2f bpm, modo %d: escribiendo...\n", bpm, mode); std::fflush (stdout);
          const auto file = r.proc.writeSeqMidi (bars); juce::FileInputStream in (file); juce::MidiFile mf; mf.readFrom (in); juce::String text; double worst = 0.0; int count = 0;
          for (int n = 0; n < mf.getNumTracks(); ++n) for (const auto* e : *mf.getTrack (n))
              if (e->message.isNoteOn()) { const double t = e->message.getTimeStamp(), off = t - 240.0 * count; if (std::abs (off) > std::abs (worst)) worst = off; ++count; text << juce::String (t, 0) << " "; }
          r.proc.setPlayHead (nullptr);
          check (std::abs (worst) < 3.0, "SEQ-22: a " + juce::String (bpm, 2) + " bpm el clip cae en la rejilla", juce::String (count) + " notas, la peor a " + juce::String (worst, 0) + " tics de donde le toca (una cada 240): " + text);
      } },
    { "SEQ-22F", []
      {
          // The clip with notes that go past its end (the longest gate, swing, ratchets): it ends, every note has its end inside the clip, and lasts something
          for (const double bpm : { 95.0, 115.0, 118.0, 127.3, 135.0, 140.0, 174.0 })
              for (int mode = 0; mode < 2; ++mode)
                  for (const float swing : { 0.0f, 1.0f })
                  {
                      Rig r; r.tempo.bpm = bpm; r.proc.setPlayHead (&r.tempo); r.proc.loadSampleNow (sound ("sine")); r.wait();
                      r.set (P::ArpOn, 1.0f); r.set (P::ArpMode, (float) mode); r.set (P::ArpSync, 1.0f); r.set (P::ArpGate, 1000.0f); r.set (P::ArpSwing, swing * 1000.0f);
                      { auto pat = r.proc.seqPattern(); pat.length[StepSeq::Gate] = 16; for (int k = 0; k < 16; ++k) pat.value[StepSeq::Gate][(size_t) k] = 1000.0f; pat.value[StepSeq::Ratchet][15] = 4.0f; r.proc.setSeqPattern (StepSeq::Pattern::fromString (pat.toString())); }
                      r.run (0.2, { { 0.05, on (1, 60) }, { 0.06, on (1, 64) } });
                      std::printf ("  %.1f bpm, modo %d, swing %.0f...\n", bpm, mode, swing); std::fflush (stdout);
                      const auto file = r.proc.writeSeqMidi (2); juce::FileInputStream in (file); juce::MidiFile mf; mf.readFrom (in);
                      int count = 0, open = 0, empty = 0, late = 0, atEnd = 0;
                      for (int n = 0; n < mf.getNumTracks(); ++n)
                      {
                          juce::MidiMessageSequence t (*mf.getTrack (n)); t.updateMatchedPairs();
                          for (const auto* e : t)
                              if (e->message.isNoteOn())
                              {
                                  ++count; const double from = e->message.getTimeStamp(), to = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : -1.0;
                                  open += to < 0.0 ? 1 : 0; empty += to >= 0.0 && to <= from ? 1 : 0; late += to > 8.0 * 960.0 || from >= 8.0 * 960.0 ? 1 : 0; atEnd += to == 8.0 * 960.0 ? 1 : 0;
                              }
                      }
                      r.proc.setPlayHead (nullptr);
                      check (count > 0 && open == 0 && empty == 0 && late == 0, "SEQ-22: clip con notas hasta el final, " + juce::String (bpm, 1) + " bpm, modo " + juce::String (mode) + ", swing " + juce::String (swing, 0),
                             juce::String (count) + " notas, " + juce::String (atEnd) + " cortadas al final del clip; sin final " + juce::String (open) + ", vacias " + juce::String (empty) + ", fuera " + juce::String (late));
                  }
      } },
    { "SEQ-17", []
      {
          // The pattern written as a MIDI clip twice, with an LFO on Swing going round in between
          int times[2] {};
          for (int k = 0; k < 2; ++k)
          {
              Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.set (P::ArpOn, 1.0f); r.set (P::ArpMode, 1.0f); r.set (P::ArpSync, 1.0f);
              { auto pat = r.proc.seqPattern(); pat.length[StepSeq::On] = 16; for (int st = 0; st < 16; ++st) pat.value[StepSeq::On][(size_t) st] = st < 10 ? 1.0f : 0.0f; r.proc.setSeqPattern (pat); }
              if (k == 1) { r.set (P::M1Src, (float) P::SrcLfo1); r.set (P::M1Dst, (float) P::DstArpSwing); r.set (P::M1Amt, 1.0f); }
              r.run (0.2, { { 0.05, on (1, 60) } }); std::set<std::string> kinds;
              for (int i = 0; i < 8; ++i)
              {
                  r.run (0.137, {}); juce::FileInputStream in (r.proc.writeSeqMidi (1)); juce::MidiFile mf; mf.readFrom (in); std::string t;
                  for (int n = 0; n < mf.getNumTracks(); ++n) for (const auto* e : *mf.getTrack (n)) if (e->message.isNoteOn()) t += std::to_string ((int) std::lround (e->message.getTimeStamp())) + " ";
                  kinds.insert (t);
              }
              times[k] = (int) kinds.size();
          }
          check (times[0] == 1 && times[1] == 1, "SEQ-17: arrastrar el mismo patron da siempre el mismo clip", "clips distintos en 8 veces: " + juce::String (times[0]) + " sin LFO, " + juce::String (times[1]) + " con un LFO en Swing");
      } },
    { "SEQ-18", []
      {
          // Every factory preset of STEP FX, lane by lane, the module alone over the same noise: is there any lane that changes nothing? Eight bars at 140
          const auto& all = PatternPresets::stepFx(); juce::String text; int lanes = 0, mute = 0; const int total = 8 * 4 * 48000 * 60 / 140; double worst = -200.0;
          Audio in (2, total); juce::Random rng (7); for (int i = 0; i < total; ++i) for (int ch = 0; ch < 2; ++ch) in.setSample (ch, i, 0.3f * (rng.nextFloat() * 2.0f - 1.0f));
          // (fewer bits are heard as grain under a held sound, and noise hides it: those lines are judged over a chord at -23 dB, where 9 bits are 36 dB under it. 28-12-2026)
          Audio chord (2, total); for (int i = 0; i < total; ++i) for (int ch = 0; ch < 2; ++ch) { double v = 0.0; for (const double hz : { 220.0, 329.63, 440.0 }) v += 0.058 * std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / 48000.0); chord.setSample (ch, i, (float) v); }
          const Audio* over = &in;
          const auto play = [&] (const StepFx::Pattern& p)
          {
              auto fxOne = std::make_unique<StepFx::Processor>(); fxOne->prepare (48000.0); fxOne->reset(); fxOne->settle (true); Audio out (*over);
              for (int done = 0; done + 256 <= total; done += 256)
              {
                  StepFx::Clock c; c.playing = true; c.bpm = 140.0; c.ppq = done / 48000.0 * 140.0 / 60.0;
                  fxOne->process (out.getWritePointer (0, done), out.getWritePointer (1, done), 256, true, StepFx::Transport, c, p);
              }
              return out;
          };
          for (const auto& preset : all)
          {
              const auto whole = play (preset.pattern), again = play (preset.pattern); const double level = db (whole, 0.0, total / 48000.0, 48000.0);
              const auto rest = [&] (const Audio& x) { Audio d (x); for (int ch = 0; ch < 2; ++ch) d.addFrom (ch, 0, whole, ch, 0, d.getNumSamples(), -1.0f); return db (d, 0.0, total / 48000.0, 48000.0); };
              worst = std::max (worst, rest (again));        // (nothing left at all is -120 or less)
              for (int l = 0; l < (int) preset.pattern.lane.size(); ++l)
              {
                  if (preset.pattern.lane[(size_t) l].target == StepFx::Off) continue;
                  auto p = preset.pattern; p.neutralise (l); ++lanes; double d = rest (play (p)) - level;
                  if (preset.pattern.lane[(size_t) l].target == StepFx::Bitcrush)
                  {
                      over = &chord; const auto a = play (preset.pattern), b = play (p); over = &in;
                      Audio gone (a); for (int ch = 0; ch < 2; ++ch) gone.addFrom (ch, 0, b, ch, 0, gone.getNumSamples(), -1.0f);
                      d = db (gone, 0.0, total / 48000.0, 48000.0) - db (a, 0.0, total / 48000.0, 48000.0) + 15.0;         // (-40 dB for these)
                  }
                  if (d < -25.0) { ++mute; text << preset.name << " linea " << l + 1 << " (efecto " << preset.pattern.lane[(size_t) l].target << ", " << juce::String (d, 0) << " dB); "; }
              }
          }
          check (worst < -100.0 && mute == 0, "SEQ-18: cada linea de los presets de STEP FX se oye", juce::String (mute) + " de " + juce::String (lanes) + " lineas en " + juce::String ((int) all.size()) + " presets no cambian nada (la misma dos veces: " + juce::String (worst, 0) + " dB): " + text);
      } },
    { "FX-24", []
      {
          // Choosing an effect in a rack slot: what a block that falls between the change of type and its values would read
          struct Spy : juce::AudioProcessorParameter::Listener
          {
              std::function<void()> then; void parameterValueChanged (int, float) override { if (then) then(); } void parameterGestureChanged (int, bool) override {}
          } spy;
          Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained(); fx (r, 0, Fx::Utility, {}, 1.0f); r.set (P::fxParam (0, 0), 1.0f); r.run (0.2, { { 0.05, on (1, 60) } });
          auto* type = r.proc.apvts.getParameter (P::defs()[(size_t) P::fxType (0)].id); auto* first = r.proc.apvts.getParameter (P::defs()[(size_t) P::fxParam (0, 0)].id); float seen = -1.0f; type->addListener (&spy);
          spy.then = [&] { if (seen < 0.0f && (int) std::lround (type->convertFrom0to1 (type->getValue())) == Fx::Distortion) seen = first->getValue(); };
          r.proc.setFxSlotType (0, Fx::Distortion); spy.then = nullptr; type->removeListener (&spy); const float end = first->getValue();
          check (std::abs (seen - end) < 0.001f, "FX-24: al elegir un efecto el audio no ve el nuevo con los mandos del de antes", "primer mando: en medio " + juce::String (seen, 3) + ", al acabar " + juce::String (end, 3));
      } },
    { "UI-16", []
      {
          // Two Reanimas; the keyboard calibrated in the panel of one: does the other hear of it?
          auto one = std::make_unique<Rig>(), two = std::make_unique<Rig>(); const auto before = two->proc.getKeyboardCalibration().toString();
          CalibrationPanel panel (one->proc); panel.setSize (900, 600); int moved = 0;
          const std::function<void (juce::Component&)> each = [&] (juce::Component& c)
          { if (auto* s = dynamic_cast<juce::Slider*> (&c)) { s->setValue (s->getMinimum() + 0.8 * (s->getMaximum() - s->getMinimum()), juce::sendNotificationSync); ++moved; } for (auto* k : c.getChildren()) each (*k); };
          each (panel); messages (300);
          const auto a = one->proc.getKeyboardCalibration().toString(), b = two->proc.getKeyboardCalibration().toString();
          check (moved > 0 && a != before && a == b, "UI-16: calibrar el teclado en una instancia llega a las demas abiertas", juce::String (moved) + " mandos movidos; cambia en la suya " + (a != before ? "si" : "no") + ", en la otra " + (b != before ? "si" : "no"));
      } },
    { "UI-18", []
      {
          // What asks to be painted again and again with nothing playing and nothing moving, page by page (times a second)
          struct Count : juce::CachedComponentImage
          {
              int n = 0; void paint (juce::Graphics&) override {} bool invalidateAll() override { ++n; return true; } bool invalidate (const juce::Rectangle<int>&) override { ++n; return true; } void releaseResources() override {}
          };
          Rig r; r.proc.setWelcomeShown(); r.proc.loadSampleNow (sound ("sine")); r.wait();
          for (int i = 0; i < 200 && ! (r.proc.getSample() != nullptr && r.proc.getSample()->forAllEngines); ++i) { messages (50); r.proc.serviceMessageThread(); }
          std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive()); messages (1500); auto* ed = dynamic_cast<ReanimaEditor*> (e.get()); juce::String text; int busy = 0;
          if (ed == nullptr || ed->nuevaUi() == nullptr) { check (false, "UI-18: (la prueba no abre la ventana)", {}); return; }
          for (int page = 0; page < 4; ++page)
          {
              ed->nuevaUi()->setPage (page); messages (1500); std::vector<std::pair<juce::Component*, Count*>> all;
              const std::function<void (juce::Component&)> each = [&] (juce::Component& c) { if (c.isVisible() && c.getCachedComponentImage() == nullptr) { auto* k = new Count(); c.setCachedComponentImage (k); all.emplace_back (&c, k); } for (auto* x : c.getChildren()) if (x->isVisible()) each (*x); };
              each (*e); messages (200);
              for (auto& [c, k] : all) k->n = 0;          // (putting the counters asks each one to be drawn once)
              messages (3000);
              for (auto& [c, k] : all) if (k->n > 30) { ++busy; text << "pagina " << page << ": " << typeid (*c).name() << " " << c->getWidth() << "x" << c->getHeight() << ", " << juce::String (k->n / 3.0, 0) << " por segundo; "; }
              // whose they are: what a component asks for by itself, without what comes up from those inside it
              for (auto& [c, k] : all)
              {
                  int inside = 0; for (auto& [d, q] : all) if (d->getParentComponent() == c) inside += q->n;
                  if (k->n - inside > 5) std::printf ("  pagina %d: %s «%s» [%s] %dx%d en %d,%d: %d veces en 3 s\n", page, typeid (*c).name(), c->getName().toRawUTF8(), c->getComponentID().toRawUTF8(), c->getWidth(), c->getHeight(), ed->getLocalPoint (c, juce::Point<int>()).x, ed->getLocalPoint (c, juce::Point<int>()).y, k->n - inside);
              }
              for (auto& [c, k] : all) c->setCachedComponentImage (nullptr);
          }
          e.reset(); check (busy == 0, "UI-18: con todo quieto la ventana no se repinta sin parar", text);
      } },
    { "EST-21", []
      {
          // A project whose embedded sample is damaged text (its size, written in it, is absurd). Opened over a plugin with a sample; then
          // the plugin is taken out of the project. A watchdog says whether that ends.
          const auto file = sound ("saw");
          // (REANIMA_NUEVO=1: over a plugin just made, as a project is opened, and nothing else served meanwhile)
          const bool fresh = std::getenv ("REANIMA_NUEVO") != nullptr;
          for (const char* text : { "1:-5.AAAA", "1:2147483647.AAAA", "1:0.", "1:12.", "nan:4.AAAA" })
          {
              auto proc = std::make_unique<ReanimaProcessor>();
              proc->setPlayConfigDetails (proc->getTotalNumInputChannels(), 2, 48000.0, 128);
              proc->prepareToPlay (48000.0, 128);
              proc->loadSampleNow (file);
              juce::MemoryBlock state;
              proc->getStateInformation (state);
              auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
              xml->setAttribute ("sampleAudio", juce::String (text));
              xml->setAttribute ("samplePath", "Z:\\no\\existe.wav");
              juce::AudioProcessor::copyXmlToBinary (*xml, state);
              if (fresh)
              {
                  proc = std::make_unique<ReanimaProcessor>();
                  proc->setPlayConfigDetails (proc->getTotalNumInputChannels(), 2, 48000.0, 128);
                  proc->prepareToPlay (48000.0, 128);
              }
              proc->setStateInformation (state.getData(), (int) state.getSize());
              const auto t0 = juce::Time::getMillisecondCounter();
              while (proc->isLoading() && juce::Time::getMillisecondCounter() - t0 < 15000u) { juce::Thread::sleep (5); if (! fresh || juce::Time::getMillisecondCounter() - t0 > 3000u) proc->serviceMessageThread(); }   // (a new one: nobody attends it for 3 s)
              const bool loaded = ! proc->isLoading();
              check (loaded, "EST-21: un proyecto con el sample danado (" + juce::String (text) + ") acaba de abrirse",
                     loaded ? "aviso: " + proc->takeLoadError() : juce::String ("sigue \"analizando\" a los 15 s"));
              if (loaded)
              {
                  // saved again, it does not lose what the project brought
                  juce::MemoryBlock once; proc->getStateInformation (once); auto kept = juce::AudioProcessor::getXmlFromBinary (once.getData(), (int) once.getSize());
                  const auto inside = kept->getStringAttribute ("sampleAudio"), path = kept->getStringAttribute ("samplePath");
                  check (inside == text && path == "Z:\\no\\existe.wav", "EST-21: guardado otra vez, conserva lo que traia (" + juce::String (text) + ")", "ruta " + path + ", audio dentro: " + juce::String (inside.length()) + " letras");
              }
              std::atomic<bool> closed { false };
              std::thread watchdog ([&]
              {
                  for (int i = 0; i < 200 && ! closed.load(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (100));
                  if (closed.load()) return;
                  std::printf ("[FAIL] EST-21: quitar el plugin con ese proyecto acaba  sigue esperando a los 20 s (%s)\n", text);
                  std::fflush (stdout);
                  std::_Exit (99);
              });
              proc.reset();
              closed = true;
              watchdog.join();
              check (true, "EST-21: quitar el plugin con ese proyecto acaba", text);
          }
      } },
   #if JUCE_WINDOWS
    { "EXP-02", []
      {
          // The preview of a sound whose header states an absurd length and rate (RF64: JUCE does not check it against the file). The
          // program is given 6 GB at most, so that the 17 GB it asks for are refused at once and the computer is not touched.
          if (! limitMemory (6)) { check (false, "EXP-02: (la prueba no ha podido limitar su memoria: no se ejecuta)", {}); return; }
          juce::MemoryOutputStream w;
          const juce::int64 frames = 2147483000;
          w.write ("RF64", 4); w.writeInt (-1); w.write ("WAVE", 4);
          w.write ("ds64", 4); w.writeInt (28); w.writeInt64 (frames * 2 + 80); w.writeInt64 (frames * 2); w.writeInt64 (frames); w.writeInt (0);
          w.write ("fmt ", 4); w.writeInt (16); w.writeShort (1); w.writeShort (1); w.writeInt (2000000000); w.writeInt (-294967296); w.writeShort (2); w.writeShort (16);
          w.write ("data", 4); w.writeInt (0);       // (JUCE takes the length from "ds64")
          for (int i = 0; i < 4000; ++i) w.writeShort ((short) (9000.0 * std::sin (i * 0.06)));
          const auto bad = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cabecera_absurda.wav");
          bad.replaceWithData (w.getData(), w.getDataSize());
          {
              juce::AudioFormatManager formats; formats.registerBasicFormats();
              const auto reader = SampleAnalysis::openReader (formats, bad);
              std::printf ("  (lo que se lee de su cabecera: %s)\n", reader == nullptr ? "nada: rechazado"
                           : (juce::String (reader->lengthInSamples) + " muestras a " + juce::String (reader->sampleRate) + " Hz, " + juce::String ((int) reader->numChannels) + " canales").toRawUTF8());
              bool refused = false;
              try { juce::AudioBuffer<float> a (2, 2147483000); } catch (const std::bad_alloc&) { refused = true; }
              std::printf ("  (pedir 17 GB: %s)\n", refused ? "negado" : "concedido"); std::fflush (stdout);
          }
          const auto good = sound ("saw");
          auto proc = std::make_unique<ReanimaProcessor>();
          proc->setPlayConfigDetails (proc->getTotalNumInputChannels(), 2, 48000.0, 128);
          proc->prepareToPlay (48000.0, 128);
          const auto listen = [&] (const juce::File& f)
          {
              proc->previewFile (f);
              const auto t0 = juce::Time::getMillisecondCounter();
              while (proc->isPreviewDecoding() && juce::Time::getMillisecondCounter() - t0 < 10000u) juce::Thread::sleep (5);
              return ! proc->isPreviewDecoding();
          };
          check (listen (good), "EXP-02: (control) la preescucha de un sonido sano acaba de leerse", "");
          check (listen (bad), "EXP-02: la preescucha de un archivo con la cabecera absurda acaba", "a los 10 s");
          std::atomic<bool> closed { false };
          std::thread watchdog ([&]
          {
              for (int i = 0; i < 200 && ! closed.load(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (100));
              if (closed.load()) return;
              std::printf ("[FAIL] EXP-02: quitar el plugin despues acaba  sigue esperando a los 20 s\n");
              std::fflush (stdout);
              std::_Exit (99);
          });
          proc.reset();
          closed = true;
          watchdog.join();
          check (true, "EXP-02: quitar el plugin despues acaba", "");
      } },
   #endif
    { "TXT-01", []
      {
          // Texts with accents or a middle dot made without their conversion: the title of a step of the tour, and the label of a LOOP
          Rig r; r.proc.setWelcomeShown();
          { Audio a (2, 96000); juce::Random n (5); for (int i = 0; i < 96000; ++i) { const double t = i / 48000.0, b = std::fmod (t, 0.5); const float v = (float) (std::exp (-b * 14.0) * 0.6 * std::sin (440.0 * b) + std::exp (-std::fmod (t, 0.25) * 60.0) * 0.2 * (n.nextDouble() * 2.0 - 1.0)); a.setSample (0, i, v); a.setSample (1, i, v); }
            const auto f = folder.getChildFile ("compas 120 bpm.wav"); f.deleteFile(); { std::unique_ptr<juce::OutputStream> o (f.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, 96000); }
            r.proc.loadSampleNow (f); r.wait(); }
          r.set (P::PlayMode, 1.0f); r.set (P::LoopBpm, 120.0f); r.set (P::LoopBeats, 4.0f); r.wait();
          std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive()); messages (1500);
          juce::StringArray bad; auto* ed = dynamic_cast<ReanimaEditor*> (e.get());
          if (ed != nullptr && ed->nuevaUi() != nullptr) for (const auto& step : ed->nuevaUi()->tourSteps()) for (const auto& text : { step.title, step.text, step.action, step.tip, step.expect, step.motto }) if (text.containsChar ((juce::juce_wchar) 0xc2) || text.containsChar ((juce::juce_wchar) 0xc3)) bad.add (text.substring (0, 40));
          const auto to = juce::SystemStats::getEnvironmentVariable ("REANIMA_IMAGENES", {});
          if (to.isNotEmpty()) { const auto f = juce::File (to).getChildFile ("txt01_loop.png"); f.deleteFile(); if (auto o = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (e->createComponentSnapshot (e->getLocalBounds(), true, 2.0f), *o); }
          for (const auto& b : bad) { std::printf ("  mal escrito:"); for (auto c : b) std::printf (" %04x", (unsigned) c); std::printf ("\n"); }
          check (bad.isEmpty(), "TXT-01: los textos del tour se ven bien escritos", juce::String (bad.size()) + " mal");
          r.proc.editorBeingDeleted (e.get());
      } },
    { "P03", []
      {
          // What is shown against what sounds: every control of the window that belongs to a setting, after each operation that moves settings.
          Rig r; r.proc.setWelcomeShown(); r.proc.loadSampleNow (sound ("pluck")); r.wait();
          juce::MemoryBlock clean; r.proc.getStateInformation (clean);
          std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditorAndMakeActive()); messages (600);
          juce::StringArray wrong; int operations = 0, controls = 0; std::set<int> seen;
          const std::function<void (juce::Component&, const juce::String&)> look = [&] (juce::Component& c, const juce::String& after)
          {
              for (auto* k : c.getChildren())
              {
                  if (k->getComponentID().startsWith ("p:"))
                  {
                      const int id = k->getComponentID().substring (2).getIntValue();
                      const auto& d = P::defs()[(size_t) id];
                      const float v = r.proc.paramValue (id);
                      std::function<void (juce::Component&)> one = [&] (juce::Component& x)
                      {
                          double shown = v; bool known = true;
                          if (id == P::SampleAuto) { auto* t = dynamic_cast<juce::Button*> (&x); if (t == nullptr) known = false; else { const int mode = juce::roundToInt (v); const bool want = t->getButtonText() == (mode == 0 ? "Off" : mode == 1 ? "Sample" : "Por trozo"); if (t->getToggleState() != want) shown = -99.0; } }        // three buttons, one of them lit
                          else if (id == P::MstLimiter) { if (auto* b = dynamic_cast<juce::Button*> (&x)) { shown = b->getToggleState() ? 1.0 : 0.0; const double want = P::limiterModeOf (v) == P::LimiterTruePeak ? 1.0 : 0.0; if (shown == want) shown = v; else shown = -99.0; } else known = false; }
                          else if (auto* s = dynamic_cast<juce::Slider*> (&x)) shown = s->getValue();
                          else if (auto* b = dynamic_cast<juce::ComboBox*> (&x)) { const auto names = juce::StringArray::fromTokens (P::u8 (d.choices), "|", ""); const auto text = b->getText(); if (text.isEmpty() || ! text.contains (names[juce::roundToInt (v)])) { shown = -99.0; wrong.addIfNotAlreadyThere (after + ": " + d.id + " dice " + text + ", es " + names[juce::roundToInt (v)]); } }        // (the text it shows: a mark may go before it)
                          else if (auto* t = dynamic_cast<juce::Button*> (&x)) { if (d.max - d.min > 1.5f) known = false; else shown = t->getToggleState() ? 1.0 : 0.0; }
                          else known = false;
                          if (known)
                          {
                              ++controls; seen.insert (id);
                              const double slack = std::max (1.0e-3 * (d.max - d.min), d.max - d.min <= 1.5f && dynamic_cast<juce::Button*> (&x) != nullptr ? 0.5 : 0.0);
                              if (std::abs (shown - v) > slack + 1.0e-6) wrong.addIfNotAlreadyThere (after + ": " + juce::String (d.id) + " se ve " + juce::String (shown, 3) + ", suena " + juce::String (v, 3));
                              return;
                          }
                          for (auto* y : x.getChildren()) one (*y);
                      };
                      one (*k);
                  }
                  else look (*k, after);
              }
          };
          const auto after = [&] (const juce::String& what) { ++operations; for (int i = 0; i < 6; ++i) { r.proc.serviceMessageThread(); messages (40); } r.wait(); r.proc.serviceMessageThread(); messages (120); look (*editor, what); };
          after ("al abrir");
          for (const int preset : { 0, 40, 95, 170, 230, 290, 350 }) { r.proc.applyFactoryPreset (preset); after ("preset " + juce::String (preset)); r.run (0.05, {}); after ("preset " + juce::String (preset) + " sonando"); }
          for (int i = 0; i < 4; ++i) { r.proc.undo(); after ("deshacer"); }
          for (int i = 0; i < 2; ++i) { r.proc.redo(); after ("rehacer"); }
          for (int i = 0; i < 4; ++i) { r.proc.rollFx(); after ("dado de FX"); r.proc.undo(); after ("dado de FX deshecho"); }
          for (int e = 0; e < 6; ++e) { r.set (P::Engine, (float) e); after ("motor " + juce::String (e)); }
          juce::MemoryBlock now; r.proc.getStateInformation (now);
          r.proc.setStateInformation (clean.getData(), (int) clean.getSize()); after ("proyecto abierto");
          r.proc.setStateInformation (now.getData(), (int) now.getSize()); after ("otro proyecto abierto");
          r.proc.loadSampleNow (sound ("sine")); after ("otro sample");
          juce::Random rng (24);
          for (int turn = 0; turn < 12; ++turn)
          {
              // the host's automation: from the sound's thread, while it plays
              std::thread host ([&] { for (int i = 0; i < 80; ++i) { const int id = rng.nextInt ((int) P::Count); auto* q = r.proc.apvts.getParameter (P::defs()[(size_t) id].id); q->setValue (rng.nextFloat()); q->sendValueChangedMessageToListeners (q->getValue()); } });
              r.run (0.1, {}); host.join(); after ("automatizacion " + juce::String (turn));
          }
          for (int i = 0; i < 3; ++i) { r.proc.editorBeingDeleted (editor.get()); editor.reset (r.proc.createEditorAndMakeActive()); messages (400); after ("ventana cerrada y abierta"); r.proc.applyFactoryPreset (17 * (i + 1)); after ("preset con la ventana nueva"); }
          for (int i = 0; i < std::min (40, wrong.size()); ++i) std::printf ("  %s\n", wrong[i].toRawUTF8());
          check (wrong.isEmpty() && seen.size() > 100, "P03: lo que se ve es lo que suena, tras cada operacion", juce::String (operations) + " operaciones, " + juce::String ((int) seen.size()) + " mandos con control a la vista, " + juce::String (controls) + " comparaciones, " + juce::String (wrong.size()) + " distintas");
          r.proc.editorBeingDeleted (editor.get());
      } },
    { "VENTANA-SONIDO", []
      {
          // The same notes with the window shut, and with it opened, resized, turned from page to page and shut while they sound: bit by bit (engine A)
          Audio out[3];
          for (int k = 0; k < 3; ++k)
          {
              Rig r; r.proc.setWelcomeShown(); r.proc.loadSampleNow (sound ("pluck")); r.wait(); r.set (P::FltOn, 1.0f); r.set (P::FltFreq, 3000.0f); r.wait(); juce::Random rng (4);
              std::unique_ptr<juce::AudioProcessorEditor> e; Audio all (2, 0);
              for (int turn = 0; turn < 60; ++turn)
              {
                  if (k == 2)
                  {
                      if (turn % 15 == 2) { e.reset (r.proc.createEditorAndMakeActive()); }
                      if (turn % 15 == 13 && e != nullptr) { r.proc.editorBeingDeleted (e.get()); e.reset(); }
                      if (e != nullptr) { if (auto* ed = dynamic_cast<ReanimaEditor*> (e.get()); ed != nullptr && ed->nuevaUi() != nullptr) ed->nuevaUi()->setPage (turn % 4); e->setSize (600 + rng.nextInt (1200), 400 + rng.nextInt (800)); }
                  }
                  messages (20);
                  const auto a = r.run (0.1, { { 0.01, turn % 2 ? off (1, 60) : on (1, 60) } });
                  const int at = all.getNumSamples(); all.setSize (2, at + a.getNumSamples(), true); for (int ch = 0; ch < 2; ++ch) all.copyFrom (ch, at, a, ch, 0, a.getNumSamples());
              }
              if (e != nullptr) { r.proc.editorBeingDeleted (e.get()); e.reset(); }
              out[k] = all;
          }
          const auto apart = [&] (const Audio& a, const Audio& b) { float most = 0.0f; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i) most = std::max (most, std::abs (a.getSample (ch, i) - b.getSample (ch, i))); return juce::Decibels::gainToDecibels (most, -200.0f); };
          check (apart (out[0], out[2]) <= apart (out[0], out[1]) && out[0].getMagnitude (0, out[0].getNumSamples()) > 0.01f, "VENTANA-SONIDO: mover la ventana no cambia el sonido",
                 "sin ventana, dos veces: " + juce::String (apart (out[0], out[1]), 1) + " dB de diferencia; con ventana: " + juce::String (apart (out[0], out[2]), 1) + " dB; pico " + juce::String (juce::Decibels::gainToDecibels (out[0].getMagnitude (0, out[0].getNumSamples())), 1) + " dBFS");
      } },
    { "VENTANAS", []
      {
          // The window opened and closed 1000 times (REANIMA_VECES), each on another page and at another size, with the rolls between; then eight at once
          // REANIMA_SOLO: "ventana" without the rolls, "dado" without the window, "foto" the window without its picture
          const int times = juce::SystemStats::getEnvironmentVariable ("REANIMA_VECES", "1000").getIntValue(); juce::Random rng (8); const auto only = juce::SystemStats::getEnvironmentVariable ("REANIMA_SOLO", {});
          Rig r; r.proc.setWelcomeShown(); r.proc.loadSampleNow (sound ("sine")); r.wait(); double first = 0.0; std::array<long, 4> was {}; juce::String text; double slowest = 0.0;
          for (int i = 0; i < times; ++i)
          {
              const auto t0 = juce::Time::getMillisecondCounterHiRes();
              if (only != "dado")
              {
              std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive()); slowest = std::max (slowest, juce::Time::getMillisecondCounterHiRes() - t0); messages (5);
              if (auto* ed = dynamic_cast<ReanimaEditor*> (e.get()); ed != nullptr && ed->nuevaUi() != nullptr) ed->nuevaUi()->setPage (i % 4);
              e->setSize (500 + rng.nextInt (1500), 300 + rng.nextInt (1000)); messages (5); if (only != "foto") (void) e->createComponentSnapshot (e->getLocalBounds());
              r.proc.editorBeingDeleted (e.get()); e.reset(); messages (1);        // (as a host does)
              }
              if (i % 10 == 0 && only != "ventana" && only != "foto") { r.proc.rollFx(); r.run (0.05, { { 0.0, on (1, 60) }, { 0.04, off (1, 60) } }); messages (5); }
              if (i == 49 || i == times - 1 || i % 200 == 199) { const auto now = programResources(); const double mb = memoryMB(); if (i == 49) { first = mb; was = now; } text << i + 1 << ": " << juce::String ((int) mb) << " MB, asas " << now[0] << ", hilos " << now[1] << ", dibujo " << now[2] << ", ventanas " << now[3] << "; "; std::printf ("  %d veces\n", i + 1); std::fflush (stdout); }
          }
          const auto now = programResources();
          check (times < 60 || (memoryMB() - first < 60.0 && now[0] - was[0] < 30 && now[1] - was[1] < 3 && now[2] - was[2] < 30 && now[3] - was[3] < 30), "VENTANAS: abrir y cerrar " + juce::String (times) + " veces no deja nada atras", text + "la que mas tarda en abrirse, " + juce::String ((int) slowest) + " ms");
          std::vector<std::unique_ptr<Rig>> rigs; std::vector<std::unique_ptr<juce::AudioProcessorEditor>> windows;
          for (int i = 0; i < 8; ++i) { rigs.push_back (std::make_unique<Rig>()); auto& q = *rigs.back(); q.proc.setWelcomeShown(); q.proc.loadSampleNow (sound (i % 2 ? "saw" : "sine")); q.wait(); windows.emplace_back (q.proc.createEditorAndMakeActive()); messages (20); }
          for (int k = 0; k < 40; ++k) { const auto w = (size_t) rng.nextInt (8); if (auto* ed = dynamic_cast<ReanimaEditor*> (windows[w].get()); ed != nullptr && ed->nuevaUi() != nullptr) ed->nuevaUi()->setPage (rng.nextInt (4)); if (k % 5 == 0) { rigs[w]->proc.editorBeingDeleted (windows[w].get()); windows[w].reset(); messages (5); windows[w].reset (rigs[w]->proc.createEditorAndMakeActive()); } rigs[w]->proc.rollFx(); messages (20); (void) windows[w]->createComponentSnapshot (windows[w]->getLocalBounds()); }
          for (size_t w = 0; w < 8; ++w) rigs[w]->proc.editorBeingDeleted (windows[w].get());
          windows.clear(); rigs.clear(); messages (50); check (true, "VENTANAS: ocho a la vez, cambiando y cerrandose en desorden", "memoria al acabar " + juce::String ((int) memoryMB()) + " MB");
      } },
    { "MEMORIA", []
      {
          // What each Reanima holds, by how many are open and by voices; then 1000 opened and closed, half of them in the middle of loading
          const double empty = memoryMB(); std::vector<std::unique_ptr<Rig>> rigs; juce::String text; double each = 0.0;
          for (const int n : { 1, 2, 4, 8, 16, 32 }) { while ((int) rigs.size() < n) { rigs.push_back (std::make_unique<Rig>()); rigs.back()->proc.loadSampleNow (sound ("sine")); rigs.back()->wait(); } for (auto& q : rigs) q->run (0.05, {}); each = (memoryMB() - empty) / n; text << n << ": " << juce::String ((int) (memoryMB() - empty)) << " MB; "; std::printf ("  %d abiertas\n", n); std::fflush (stdout); }
          { std::vector<Event> notes; for (int k = 0; k < 32; ++k) notes.push_back ({ 0.001 * k, on (1, 40 + k) }); const double before = memoryMB(); rigs[0]->run (1.0, notes); text << "32 notas anaden " << juce::String (memoryMB() - before, 1) << " MB; "; }
          rigs.clear(); messages (200); const double after = memoryMB(); check (after - empty < 60.0 && each < 150.0, "MEMORIA: 32 Reanimas abiertas y cerradas", text + "cerradas todas quedan " + juce::String ((int) (after - empty)) + " MB de mas");
          juce::Random rng (10); double first = 0.0; std::array<long, 4> was {}; const int times = juce::SystemStats::getEnvironmentVariable ("REANIMA_VECES", "1000").getIntValue(); juce::String steps; double slowest = 0.0;
          for (int i = 0; i < times; ++i)
          {
              auto q = std::make_unique<Rig>(); q->proc.loadSampleNow (sound (i % 3 == 0 ? "saw" : "sine")); q->set (P::Engine, (float) (i % 6)); if (i % 2 == 0) q->run (0.02, { { 0.0, on (1, 60) } }); else juce::Thread::sleep (rng.nextInt (40)); q->proc.serviceMessageThread();
              const auto t0 = juce::Time::getMillisecondCounterHiRes(); q.reset(); slowest = std::max (slowest, juce::Time::getMillisecondCounterHiRes() - t0);
              if (i == 49 || i == times - 1 || i % 200 == 199) { const auto now = programResources(); const double mb = memoryMB(); if (i == 49) { first = mb; was = now; } steps << i + 1 << ": " << juce::String ((int) mb) << " MB, asas " << now[0] << ", hilos " << now[1] << "; "; std::printf ("  %d veces\n", i + 1); std::fflush (stdout); }
          }
          const auto now = programResources(); check (memoryMB() - first < 60.0 && now[0] - was[0] < 30 && now[1] - was[1] < 3, "MEMORIA: " + juce::String (times) + " abiertas y cerradas cargando", steps + "la que mas tarda en cerrarse, " + juce::String ((int) slowest) + " ms");
      } },
    { "UI-19", []
      {
          auto mine = StepSeq::Pattern(); mine.value[StepSeq::Note][3] = 5.0f; const auto good = mine.toString();
          int wrong = 0; juce::String text;
          for (const auto& [what, is] : { std::pair<juce::String, bool> { "esto no es un patron", false }, { "", false }, { good, true }, { StepSeq::Pattern().toString(), true }, { good.dropLastCharacters (40), false }, { "v1" + good, false } })
              if (StepSeq::Pattern::isPattern (what) != is) { ++wrong; text << "«" << what.substring (0, 30) << "» "; }
          check (wrong == 0 && StepSeq::Pattern::fromString (good) == mine, "UI-19: un archivo que no es un patron se distingue del patron de fabrica", juce::String (wrong) + " mal de 6 " + text);
      } },
    { "SEQ-19", []
      {
          // 1. Seventeen keys held with the arpeggiator, the first ones let go: does the seventeenth come in? 2. Four octaves from a high key: how many steps are silent
          Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained(); r.set (P::ArpOn, 1.0f); r.set (P::ArpMode, 0.0f); r.set (P::ArpSync, 1.0f); r.set (P::ArpOctaves, 1.0f);
          { auto pat = r.proc.seqPattern(); pat.length.fill (16); for (int st = 0; st < 16; ++st) { pat.value[StepSeq::On][(size_t) st] = 1.0f; pat.value[StepSeq::Note][(size_t) st] = 0.0f; pat.value[StepSeq::Octave][(size_t) st] = 0.0f; } r.proc.setSeqPattern (pat); } r.run (0.1, {});
          const auto heard = [&] (double seconds) { std::set<int> h; for (int i = 0; i < (int) (seconds * 100); ++i) { r.run (0.01, {}); const auto p = r.proc.panelKeys(); for (int n = 0; n < 128; ++n) if ((p.playing[(size_t) (n / 64)] >> (n % 64)) & 1u) h.insert (n); } return h; };
          std::vector<Event> down, up; static const int white[17] { 36, 38, 40, 41, 43, 45, 47, 48, 50, 52, 53, 55, 57, 59, 60, 62, 64 };       // (a black key goes to the scale: it would sound as its neighbour)
          for (int i = 0; i < 17; ++i) down.push_back ({ 0.05 + 0.002 * i, on (1, white[i]) }); for (int i = 0; i < 10; ++i) up.push_back ({ 0.05, off (1, white[i]) });
          r.run (0.2, down); const auto all = heard (6.0); r.run (0.1, up); const auto left = heard (6.0);
          const bool late = left.count (64) > 0; std::vector<Event> end; for (int i = 10; i < 17; ++i) end.push_back ({ 0.01, off (1, white[i]) }); r.run (0.5, end);
          r.set (P::ArpOctaves, 4.0f); r.run (0.1, {}); r.run (0.1, { { 0.05, on (1, 100) } }); const auto high = heard (6.0); juce::String text; for (const int n : high) text << n << " ";
          // the limits stay (the user approved: say so); what must not be is that nothing says it
          const auto help = Help::forParam (P::ArpOctaves); const bool said = help.contains ("16 teclas") && help.contains ("127");
          check ((late && high.size() == 4) || said, "SEQ-19: el arpegio no deja fuera teclas ni pasos en silencio, o la ayuda lo dice", juce::String (said ? "la ayuda lo dice; " : "la ayuda NO lo dice; ") + "con 17 teclas suenan " + juce::String ((int) all.size()) + "; soltadas 10, la 17.a " + (late ? "entra" : "no entra") + " (quedan " + juce::String ((int) left.size()) + " de 7). Mi 7 (100) con 4 octavas: " + text);
      } },
    { "SEQ-12", []
      {
          // What each die gives for forty seeds, as one number (to compare Windows, Linux and the Mac)
          const auto hash = [] (const juce::String& t) { juce::uint64 h = 1469598103934665603ull; for (const char* c = t.toRawUTF8(); *c != 0; ++c) { h ^= (juce::uint8) *c; h *= 1099511628211ull; } return juce::String::toHexString ((juce::int64) h).substring (0, 8); };
          juce::String line[4];
          for (int seed = 1; seed <= 40; ++seed)
          {
              { juce::Random g (seed); const auto x = Dice::makeFx (g); juce::String t; for (const auto& f : x.fx) { t << f.slot << ":" << f.type << ":" << juce::String (f.mix, 4) << ","; for (const auto& [q, v] : f.params) t << q << "=" << juce::String (v, 4) << ","; } t << (int) x.fx.size() << "/" << (int) x.values.size() << "/" << g.nextInt(); line[0] << hash (t) << " "; }
              { juce::Random g (seed); const auto x = Dice::makeArp (g); line[1] << hash (x.pattern.toString()) << " "; }
              { juce::Random g (seed); line[2] << hash (Dice::makeStepFx (g).toString()) << " "; }
              line[3] << hash (Dice::describe (Dice::Global, seed)) << " ";
          }
          for (int k = 0; k < 4; ++k) std::printf ("DADO %d %s\n", k, line[k].toRawUTF8());
          check (true, "SEQ-12: (numeros de los dados, para comparar sistemas)", {});
      } },
    { "EXP-18", []
      {
          // 1. A folder with 5200 files found by their folder, and the one with the word in its own name, the last (27-12-2026: it was a tie before). 2. A file whose path passes 260 characters
          const auto lib = folder.getChildFile ("muchos/zafiro"); lib.deleteRecursively(); lib.createDirectory(); Audio a (1, 400); a.clear(); a.setSample (0, 10, 0.5f);
          const auto one = folder.getChildFile ("corto.wav");
          { one.deleteFile(); std::unique_ptr<juce::OutputStream> o (one.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (16))) x->writeFromAudioSampleBuffer (a, 0, a.getNumSamples()); }
          for (int i = 0; i < 5200; ++i) one.copyFileTo (lib.getChildFile ("fondo " + juce::String (i).paddedLeft ('0', 5) + ".wav"));
          one.copyFileTo (lib.getChildFile ("zz zafiro.wav")); bool longOne = false;
         #if JUCE_WINDOWS
          {
              auto path = "\\\\?\\" + lib.getFullPathName(); for (int i = 0; i < 4; ++i) { path << "\\" << juce::String::repeatedString ("larga", 14); CreateDirectoryW (path.toWideCharPointer(), nullptr); }
              longOne = CopyFileW (one.getFullPathName().toWideCharPointer(), (path + "\\kick lejano.wav").toWideCharPointer(), 0) != 0;
          }
         #endif
          Catalog::Catalogue cat; cat.setCacheFolder (folder.getChildFile ("catalogo18")); cat.addLibrary (lib.getParentDirectory(), "muchos", false); cat.setActive (true); messages (500); cat.waitUntilDone (400000);
          Catalog::Filter f; f.text = "zafiro"; const auto got = cat.query (f); bool best = false, far = false; for (const auto& e : got) { best = best || juce::String (e.name).contains ("zz zafiro"); far = far || juce::String (e.name).contains ("kick lejano"); }
          Catalog::Filter g; g.text = "lejano"; for (const auto& e : cat.query (g)) far = far || juce::String (e.name).contains ("lejano");
          cat.setActive (false); lib.deleteRecursively();
          check (best && (far || ! longOne), "EXP-18: el buscador no deja fuera el mejor resultado ni un archivo de ruta larga", juce::String ((int) got.size()) + " resultados de 5201; el que mejor casa " + (best ? "esta" : "no esta") + "; el de ruta larga (" + (longOne ? "creado" : "no se pudo crear") + ") " + (far ? "esta" : "no esta"));
      } },
    { "ANA-11", []
      {
          // Short low sounds at 384 kHz (reads past the end: only a memory checker says so)
          for (const double hz : { 30.5, 34.0, 38.0, 43.0, 46.5 }) for (const int n : { 24400, 27000, 31000, 35000, 38300 })
          {
              Audio a (1, n); for (int i = 0; i < n; ++i) a.setSample (0, i, 0.7f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / 384000.0));
              const auto file = folder.getChildFile ("cortograve.wav");
              { file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (384000).withNumChannels (1).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, n); }
              Rig r; r.proc.loadSampleNow (file); r.wait(); const auto s = r.proc.getSample(); std::printf ("  %.1f Hz, %d: raiz %.2f\n", hz, n, s != nullptr ? s->rootMidi : 0.0f); std::fflush (stdout);
          }
          check (true, "ANA-11: samples graves y cortos a 384 kHz se analizan sin cerrarse", {});
      } },
    { "MOT2-14", []
      {
          // The pedal down and a key struck twice (the first fades slowly), then more notes than voices at once: is what is left of the fade cut with a step? What there
          // is over 6 kHz of a low sine, against the same with a voice to spare
          double click[2] {}; juce::String text;
          for (int k = 0; k < 2; ++k)
          {
              Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained(); r.set (P::AmpA, 30.0f); r.set (P::MstLimiter, 0.0f); r.wait();
              std::vector<Event> e { { 0.05, Midi::controllerEvent (1, 64, 127) }, { 0.1, on (1, 36) }, { 0.8, on (1, 36) } }; for (int i = 0; i < (k == 0 ? 26 : 38); ++i) e.push_back ({ 0.803, Midi::noteOn (1, 37 + i, (juce::uint8) 1) });
              const auto a = r.run (1.5, e);
              std::vector<float> x (a.getReadPointer (0), a.getReadPointer (0) + a.getNumSamples()); for (int pass = 0; pass < 6; ++pass) { float last = 0.0f; for (auto& v : x) { const float d = v - last; last = v; v = 0.5f * d; } }
              double most = 0.0; for (int i = (int) (0.79 * 48000); i < (int) (0.86 * 48000); ++i) most = std::max (most, (double) std::abs (x[(size_t) i])); click[k] = 20.0 * std::log10 (most + 1.0e-12);
              text << (k == 0 ? "26 notas a la vez, sin robar: " : "; 38 notas, robando: ") << juce::String (click[k], 1) << " dB";
          }
          check (click[1] < click[0] + 12.0, "MOT2-14: robar una voz que ya se estaba fundiendo no chasca", text);
      } },
    { "EST-17", []
      {
          const juce::XmlElement x ("prueba"); const auto one = folder.getChildFile ("uno.xml"), two = folder.getChildFile ("dos.xml"); const auto words = juce::String::fromUTF8 ("a\nb\xc3\xb1");
          bool same = x.writeTo (one) && wholefile::replace (two, x) && one.hasIdenticalContentTo (two);
          same = same && one.replaceWithText (words) && wholefile::replace (two, words) && one.hasIdenticalContentTo (two);
          check (same, "EST-17: los archivos salen iguales que antes, byte a byte", {});
          // An export to a disk that fills up (REANIMA_LLENO: a folder on a disk of some 300 KB; here nothing is done without it), its size going up by 1 KB:
          // is a cut file ever given as good, and is the one that was there kept?
          const auto small = juce::SystemStats::getEnvironmentVariable ("REANIMA_LLENO", {}); if (small.isEmpty()) { std::printf ("  (falta REANIMA_LLENO)\n"); return; }
          const auto out = juce::File (small).getChildFile ("sale.wav"); const auto room = (int) out.getBytesFreeOnVolume(); juce::Random rng (3); int good = 0, refused = 0, cut = 0; juce::String text;
          for (int bytes = room - 40000; bytes < room + 20000; bytes += 1000)
          {
              const int n = bytes / 6; Audio a (2, n); for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, rng.nextFloat() - 0.5f);
              out.deleteFile(); juce::String error; const bool ok = ReanimaProcessor::writeAudioFile (out, a, 0, 48000.0, 24, error); const auto size = out.getSize();
              if (! ok) ++refused; else if (size >= (juce::int64) n * 6) ++good; else { ++cut; text << n * 6 << " -> " << size << " bytes; "; }
          }
          out.deleteFile();
          check (cut == 0 && good > 0 && refused > 0, "EST-17: exportar a un disco que se llena no da por bueno un archivo cortado", "disco de " + juce::String (room) + " bytes: bien " + juce::String (good) + ", rechazados " + juce::String (refused) + ", cortados y dados por buenos " + juce::String (cut) + ": " + text);
          // and what is replaced whole (presets, tags, patterns, the catalogue): given as good only if it is, and otherwise what was there stays
          const auto kept = juce::File (small).getChildFile ("guardado.txt"); const juce::String before ("lo que habia"); int fine = 0, no = 0, wrong = 0; juce::String which;
          for (int k = 0; k < 40; ++k)
          {
              kept.deleteFile(); kept.replaceWithText (before);
              const auto left = (int) kept.getBytesFreeOnVolume(); const int bytes = std::max (1, left - 20000 + k * 1000); juce::MemoryBlock m ((size_t) bytes); m.fillWith ((juce::uint8) (65 + k % 20));
              const bool ok = wholefile::replace (kept, m.getData(), m.getSize()); juce::MemoryBlock now; kept.loadFileAsData (now);
              if (ok ? now == m : now == juce::MemoryBlock (before.toRawUTF8(), before.getNumBytesAsUTF8())) ++(ok ? fine : no); else { ++wrong; which << bytes << (ok ? " dado por bueno; " : " rechazado, y no queda lo que habia; "); }
          }
          kept.deleteFile();
          check (wrong == 0 && fine > 0 && no > 0, "EST-17: con el disco lleno, un guardado sale entero o deja lo que habia", "bien " + juce::String (fine) + ", rechazados " + juce::String (no) + ", mal " + juce::String (wrong) + ": " + which.substring (0, 300));
      } },
    { "MOT1-08", []
      {
          // Engine B with samples of a few dozen frames, and one that is silent (its beds are empty: JUCE's own checks say if a channel -1 is asked for)
          for (const int n : { 2, 20, 50, 63, 64, 200, 4000 })
          {
              Audio a (2, n); a.clear(); if (n < 4000) for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) a.setSample (ch, i, 0.5f * (float) std::sin (i * 0.4));
              const auto file = folder.getChildFile ("diminuto.wav");
              { file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w; if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, n); }
              Rig r; r.proc.loadSampleNow (file); r.wait(); std::printf ("  %d muestras: %s\n", n, r.proc.getSample() != nullptr ? "cargado" : "no se carga"); std::fflush (stdout);
              for (const int e : { (int) P::EngineReenvelope, (int) P::EngineHybrid, (int) P::EngineRebuild }) { r.set (P::Engine, (float) e); r.wait (1500); r.run (0.5, { { 0.05, on (1, 60) }, { 0.3, off (1, 60) } }); }       // (under 64 frames B and D never end loading: CARGA-02)
          }
          check (true, "MOT1-08: samples de unas decenas de muestras suenan sin cerrarse", {});
      } },
    { "CAO-01", []
      {
          // Glide: the first note of a project just opened starts from the last note played BEFORE opening it
          juce::MemoryBlock project;
          {
              Rig r;
              r.proc.loadSampleNow (sound ("sine"));
              r.wait();
              r.set (P::Glide, 1000.0f);
              r.set (P::PolyMode, (float) P::Mono);
              r.proc.serviceMessageThread();
              r.proc.getStateInformation (project);
          }
          double hz[2];
          for (int k = 0; k < 2; ++k)           // 0: opened in a new plugin; 1: in one where a high note was played before
          {
              Rig r;
              if (k == 1)
              {
                  r.proc.setStateInformation (project.getData(), (int) project.getSize());
                  r.wait();
                  r.run (0.5, { { 0.0, on (1, 96) }, { 0.2, off (1, 96) } });
                  r.run (3.0, {});
              }
              r.proc.setStateInformation (project.getData(), (int) project.getSize());
              r.wait();
              const auto a = r.run (1.0, { { 0.0, on (1, 60) } });
              int n = 0;
              for (int i = 4801; i < 9600; ++i) n += (a.getSample (0, i) >= 0.0f) != (a.getSample (0, i - 1) >= 0.0f) ? 1 : 0;
              hz[k] = n * 5.0;
          }
          check (std::abs (hz[1] / hz[0] - 1.0) < 0.06, "CAO-01: con Glide, un proyecto recien abierto no depende de lo que se toco antes",
                 "a los 0,15 s suena a " + juce::String (hz[1], 0) + " Hz; en un Reanima recien puesto, a " + juce::String (hz[0], 0));
      } },
    { "AUD-13", []
      {
          // The preview stopped a moment after it is asked for, 500 times, each at another moment: does it ever play afterwards?
          const auto lengthy = [&] (const char* name, double hz)
          {
              const auto f = folder.getChildFile (name); Audio t (2, 96000 * 16);
              for (int i = 0; i < t.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) t.setSample (ch, i, 0.4f * (float) std::sin (i * 2.0 * juce::MathConstants<double>::pi * hz / 96000.0));
              f.deleteFile(); std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), 96000.0, 2, 24, {}, 0));
              if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
              return f;
          };
          const auto a = lengthy ("previa_a.wav", 300.0), b = lengthy ("previa_b.wav", 500.0);
          Rig r; juce::Random rng (5); int after = 0, control = 0; double whole = 0.0;
          const auto ready = [&] { for (int i = 0; i < 4000 && r.proc.isPreviewDecoding(); ++i) juce::Thread::sleep (1); };
          { const auto t0 = juce::Time::getMillisecondCounterHiRes(); r.proc.previewFile (a); ready(); whole = juce::Time::getMillisecondCounterHiRes() - t0; if (r.run (0.3, {}).getMagnitude (0, 4000) > 0.01f) ++control; r.proc.stopPreview(); r.run (0.3, {}); }
          for (int i = 0; i < 500; ++i)
          {
              r.proc.previewFile (a); ready(); r.run (0.05, {}); r.proc.previewFile (b); r.run (0.05, {});           // one playing, the other on its way, and the trash full
              const double until = juce::Time::getMillisecondCounterHiRes() + whole * (0.5 + rng.nextDouble() * 0.7); while (juce::Time::getMillisecondCounterHiRes() < until) { r.run (0.003, {}); juce::Thread::yield(); }
              r.proc.stopPreview(); ready(); r.run (0.2, {});
              if (r.run (0.1, {}).getMagnitude (0, 4000) > 0.001f) ++after;
              r.proc.stopPreview(); r.run (0.1, {});
          }
          check (control == 1 && after == 0, "AUD-13: parada la preescucha, nunca suena despues", "suena despues de pararla " + juce::String (after) + " de 500 veces (preparar un archivo, " + juce::String (whole, 0) + " ms)" + (control == 1 ? "" : "; la prueba no la oye ni sin pararla"));
      } },
    { "SEQ-13", []
      {
          // One Reanima makes the decks of the dice (the first of the program does); meanwhile another one, which only asked for them too, is taken away. No roll: waiting for a roll is EST-07.
          const auto took = [&] (int ms)
          {
              auto a = std::make_unique<Rig>(), b = std::make_unique<Rig>(); for (auto* x : { a.get(), b.get() }) { x->proc.loadSampleNow (sound ("sine")); x->wait(); }
              a->proc.prepareDice(); juce::Thread::sleep (30); b->proc.prepareDice(); juce::Thread::sleep (ms);
              const auto t0 = juce::Time::getMillisecondCounterHiRes(); b.reset(); const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
              { std::atomic<bool> go { false }; for (const int kind : { (int) Dice::ArpSeq, (int) Dice::Steps, (int) Dice::Effects, (int) Dice::Global, (int) Dice::DeckSoft, (int) Dice::DeckWild }) Dice::prepare (kind, go); }       // until all are made
              return s;
          };
          const double first = took (100), then = took (100);
          check (first < then + 0.5 && first < 1.0, "SEQ-13: quitar un Reanima no espera a la baraja de otro", juce::String (first, 2) + " s mientras se hace la baraja; ya hecha, " + juce::String (then, 2) + " s");
      } },
    { "UI-22", []
      {
          // Dragging the sound out and Remuestrear: what they hold the window for; whether what comes out is the same as made at once; and the
          // plugin removed half way
          juce::String text; double worst = 0.0; bool same = true;
          for (int k = 0; k < 4; ++k)
          {
              Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait();
              if (k == 1) { r.set (P::AmpR, 8000.0f); r.set (P::EnvLock, 1.0f); }
              if (k == 2) { r.proc.setFxSlotType (0, 8); r.set (P::fxOn (0), 1.0f); r.set (P::fxMix (0), 0.7f); }
              if (k == 3) { r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopAlgo, 4.0f); r.set (P::LoopBpm, 97.0f); r.wait(); }
              const auto wait = [&] (const std::function<bool()>& ready)
              {
                  double held = 0.0; const auto t0 = juce::Time::getMillisecondCounterHiRes();
                  while (! ready() && juce::Time::getMillisecondCounterHiRes() - t0 < 60000.0) { const auto b = juce::Time::getMillisecondCounterHiRes(); messages (5); held = std::max (held, juce::Time::getMillisecondCounterHiRes() - b - 5.0); }
                  return held;
              };
              juce::File made; bool done = false; auto t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.dragFileInBackground ([&] (const juce::File& f, const juce::String&) { made = f; done = true; });
              double held = juce::Time::getMillisecondCounterHiRes() - t0; held = std::max (held, wait ([&] { return done; }));
              juce::String error; const auto now = r.proc.renderDragFile (error);
              const bool equal = made.existsAsFile() && now.existsAsFile() && made.hasIdenticalContentTo (now); same = same && equal;
              int taken = 0; t0 = juce::Time::getMillisecondCounterHiRes();
              r.proc.resampleInBackground ([&] (bool ok, const juce::String&) { taken = ok ? 1 : -1; });
              double held2 = juce::Time::getMillisecondCounterHiRes() - t0; held2 = std::max (held2, wait ([&] { return taken != 0; }));
              r.wait(); const bool in = taken == 1 && r.proc.getSample() != nullptr && r.proc.getSample()->name.contains ("remuestreado"); same = same && in;
              const char* names[] { "tal cual", "Release de 8 s", "con reverb", "LOOP con Rubber Band" };
              text << names[k] << ": " << juce::String (held, 1) << " ms al arrastrar (" << (equal ? "el mismo archivo" : "DISTINTO") << "), " << juce::String (held2, 1) << " ms al remuestrear" << (in ? "" : " (NO entra)") << "; ";
              worst = std::max ({ worst, held, held2 }); made.deleteFile(); now.deleteFile();
          }
          check (same && worst < 100.0, "UI-22: arrastrar el sonido fuera y Remuestrear no detienen la ventana", text);
          bool called = false; double gone = 0.0;
          {
              auto r = std::make_unique<Rig>(); r->proc.loadSampleNow (sound ("sine")); r->wait(); r->set (P::AmpR, 8000.0f);
              r->proc.resampleInBackground ([&] (bool, const juce::String&) { called = true; });
              messages (20); const auto t0 = juce::Time::getMillisecondCounterHiRes(); r.reset(); gone = juce::Time::getMillisecondCounterHiRes() - t0; messages (300);
          }
          check (! called && gone < 2000.0, "UI-22: quitar Reanima mientras exporta", juce::String (gone, 0) + " ms en irse" + (called ? "; responde despues de irse" : ""));
      } },
    { "UI-25", []
      {
          // WARP's menu with Tonos chosen, as its text changes (a sample Tonos cannot lay out in A, B and D; in C it can): something is still chosen
          Rig r; r.proc.setWelcomeShown(); juce::String which;
          for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.wav"))
          {
              if (f.getSize() > 4000000) continue;
              r.proc.loadSampleNow (f); r.wait();
              if (const auto s = r.proc.getSample(); s != nullptr && SynthEngine::tonesFallBack (*s, P::EngineRebuild)) { which = f.getFileName(); break; }
          }
          if (which.isEmpty()) { check (false, "UI-25: (ningun sonido de la prueba lo provoca)", {}); return; }
          r.set (P::Engine, (float) P::EngineResynth); r.set (P::WarpMode, (float) P::WarpTones);
          std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive()); messages (1200);
          std::vector<juce::ComboBox*> boxes;
          const std::function<void (juce::Component&)> each = [&] (juce::Component& c) { if (auto* b = dynamic_cast<juce::ComboBox*> (&c); b != nullptr) for (int i = 0; i < b->getNumItems(); ++i) if (b->getItemText (i).startsWith ("Tonos")) { boxes.push_back (b); break; } for (auto* k : c.getChildren()) each (*k); };
          each (*e); juce::String text; int blank = 0, changed = 0;
          for (const int engine : { (int) P::EngineResynth, (int) P::EngineRebuild, (int) P::EngineResynth, (int) P::EngineHybrid })
          {
              r.set (P::Engine, (float) engine); messages (500);
              for (auto* b : boxes) { blank += b->getSelectedId() == 0 || b->getText().isEmpty() ? 1 : 0; changed += b->getText().contains ("Textura") ? 1 : 0; text << "ABCDEF"[engine] << ": «" << b->getText() << "» "; }
          }
          e.reset(); check (! boxes.empty() && blank == 0 && changed > 0, "UI-25: el menu de WARP no se queda en blanco al cambiar su texto", which + ", " + juce::String ((int) boxes.size()) + " menus: " + text);
      } },
    { "COSTE-RESET", []
      {
          // The host's reset (AUD-04), which some ask for in the audio itself: what it takes with notes, LOOP and effects on, in parts of a block of 64
          juce::String text; double most = 0.0;
          struct Case { const char* what; int engine; bool loop, effects; };
          for (const Case& c : { Case { "A", 0, false, false }, Case { "A con Delay, Reverb y STEP FX", 0, false, true }, Case { "LOOP Complex", 0, true, false }, Case { "F", 5, false, false } })
          {
              const auto own = std::make_unique<Rig> (48000.0, 64); Rig& r = *own; r.proc.loadSampleNow (sound (c.loop ? "loop" : "saw")); r.wait(); r.sustained(); r.set (P::Engine, (float) c.engine);
              if (c.loop) { r.proc.setPlayHead (&r.tempo); r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopWarp, 1.0f); r.set (P::LoopSync, 1.0f); r.set (P::LoopAlgo, (float) P::LoopComplex); }
              if (c.effects) { fx (r, 0, Fx::Delay, { { 6, 0.8f } }, 0.5f); fx (r, 1, Fx::Reverb, { { 2, 10.0f } }, 0.5f); r.set (P::StepFxOn, 1.0f); }
              for (int i = 0; i < 40; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); }
              r.wait(); std::vector<double> took;
              for (int k = 0; k < 60; ++k)
              {
                  std::vector<Event> keys; for (int i = 0; i < 8; ++i) keys.push_back ({ 0.002, on (1, 48 + 3 * i) }); r.run (0.15, keys);
                  r.proc.reset(); juce::MidiBuffer none; Audio one (std::max (2, r.proc.getTotalNumInputChannels()), 64); one.clear();     // (done by the next block)
                  const auto t0 = juce::Time::getHighResolutionTicks(); r.proc.processBlock (one, none); took.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0);
              }
              std::sort (took.begin(), took.end()); text << c.what << ": " << juce::String (took[30], 2) << " ms (la peor de 60, " << juce::String (took.back(), 2) << "); "; most = std::max (most, took[30]); r.proc.setPlayHead (nullptr);
          }
          check (most < 64.0 / 48.0, "COSTE-RESET: la orden «calla todo» cabe en un bloque de 64", text);
      } },
    { "COST-01", []
      {
          // A chord of 30 over another of 30 still sounding, unison of 4, blocks of 64: what its block costs with all the notes in it, and with
          // them shared out by the test over two and three blocks. In parts of the block's time, the median and the slowest of twenty
          juce::String text; double at1 = 0.0;
          for (const int engine : { 0, 1, 3 })
          {
              for (const int share : { 1, 2, 3 })
              {
                  Rig r (48000.0, 64); r.proc.loadSampleNow (sound ("saw")); r.wait(); r.sustained(); r.set (P::Engine, (float) engine); r.set (P::Unison, 4.0f); r.set (P::AmpR, 400.0f); r.wait();
                  Audio b (std::max (2, r.proc.getTotalNumInputChannels()), 64); std::vector<double> peaks, plain;
                  for (int chord = 0; chord < 220; ++chord)
                  {
                      double worst = 0.0;
                      for (int k = 0; k < 24; ++k)
                      {
                          juce::MidiBuffer m;
                          if (k < share)
                              for (int i = 0; i < 30; ++i) if (i % share == k) { m.addEvent (Midi::noteOff (1, 30 + i * 2 + (chord + 1) % 2), 0); m.addEvent (Midi::noteOn (1, 30 + i * 2 + chord % 2, (juce::uint8) 100), 0); }
                          b.clear(); const auto t0 = juce::Time::getHighResolutionTicks(); r.proc.processBlock (b, m); const double s = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
                          if (k < 5) worst = std::max (worst, s); else if (k > 12) plain.push_back (s);
                      }
                      if (chord >= 20) peaks.push_back (worst);
                  }
                  std::sort (peaks.begin(), peaks.end()); std::sort (plain.begin(), plain.end()); const double room = 64.0 / 48000.0;
                  text << "ABCDEF"[engine] << " en " << share << ": " << juce::String (100.0 * peaks[peaks.size() / 2] / room, 0) << " % / " << juce::String (100.0 * peaks[peaks.size() * 19 / 20] / room, 0) << " % (sosteniendo " << juce::String (100.0 * plain[plain.size() / 2] / room, 0) << " %); ";
                  if (share == 1) at1 = std::max (at1, peaks[peaks.size() / 2] / room);
              }
          }
          check (at1 < 0.8, "COST-01: un acorde de 30 notas cabe en su bloque de 64", text);
      } },
    { "UI-23", []
      {
          // The mouse from the mark of one slice straight to the next: what is drawn changes; is it asked to be painted again?
          struct Watch : juce::CachedComponentImage { int* n; explicit Watch (int* c) : n (c) {} void paint (juce::Graphics&) override {} bool invalidateAll() override { ++*n; return true; } bool invalidate (const juce::Rectangle<int>&) override { ++*n; return true; } void releaseResources() override {} };
          Rig r; r.proc.loadSampleNow (sound ("kick")); r.wait(); r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopKind, (float) P::LoopSlice); r.set (P::SliceBy, 1.0f); r.set (P::SliceDivision, 4.0f);
          std::unique_ptr<juce::AudioProcessorEditor> editor (r.proc.createEditorAndMakeActive()); messages (900); r.wait(); messages (300);
          auto* view = dynamic_cast<WaveformView*> (find (*editor, [] (juce::Component& c) { return dynamic_cast<WaveformView*> (&c) != nullptr; }));
          if (view == nullptr || view->getWidth() < 50) { check (false, "UI-23: (la prueba no encuentra la onda)", {}); return; }
          const auto move = [&] (float x, float y) { view->mouseMove (mouse (*view, { x, y }, { x, y })); };
          const auto seen = [&] { const auto i = view->createComponentSnapshot (view->getLocalBounds()); const juce::Image::BitmapData d (i, juce::Image::BitmapData::readOnly); juce::uint64 h = 1469598103934665603ull; for (int y = 0; y < d.height; ++y) for (int x = 0; x < d.width; ++x) h = (h ^ d.getPixelColour (x, y).getARGB()) * 1099511628211ull; return h; };
          int pairs = 0, missed = 0, marks = 0;
          for (const float part : { 0.05f, 0.3f, 0.6f, 0.95f })
          {
              const float y = part * (float) view->getHeight(); std::vector<std::pair<float, juce::uint64>> lit; move (1.0f, y); const auto rest = seen();
              for (float x = 2.0f; x < (float) view->getWidth(); x += 3.0f) { move (x, y); if (const auto h = seen(); h != rest && (lit.empty() || h != lit.back().second)) lit.push_back ({ x, h }); }
              marks = std::max (marks, (int) lit.size()); int count = 0; view->setCachedComponentImage (new Watch (&count));
              for (size_t i = 1; i < lit.size(); ++i) { move (lit[i - 1].first, y); if (seen() != lit[i - 1].second) continue; count = 0; move (lit[i].first, y); if (seen() != lit[i - 1].second) { ++pairs; missed += count == 0 ? 1 : 0; } }
              view->setCachedComponentImage (nullptr);
          }
          check (pairs > 0 && missed == 0, "UI-23: al pasar de una marca a la siguiente se vuelve a pintar", juce::String (missed) + " de " + juce::String (pairs) + " pasos cambian lo que tendria que verse sin pedir que se pinte (" + juce::String (marks) + " marcas)");
      } },
    { "AUD-17", []
      {
          // Removing the plugin while Rubber Band prepares a sample of two minutes
          const auto lengthy = folder.getChildFile ("largo_rb.wav");
          { Audio t (1, 48000 * 118); juce::Random rnd (3); for (int i = 0; i < t.getNumSamples(); ++i) t.setSample (0, i, 0.3f * (float) std::sin (i * 0.031) + 0.05f * (rnd.nextFloat() - 0.5f)); lengthy.deleteFile(); std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (lengthy), 48000.0, 1, 24, {}, 0)); if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples()); }
          double base = 0.0, worst = 0.0; juce::String text;
          for (const int ms : { -1, 100, 400, 1500, 4000 })
          {
              auto r = std::make_unique<Rig>(); r->proc.loadSampleNow (lengthy); r->wait (300000); if (ms >= 0) { r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopAlgo, 4.0f); r->set (P::LoopBpm, 90.0f); for (int at = 0; at < ms; at += 20) { r->run (0.02, {}); r->proc.serviceMessageThread(); juce::Thread::sleep (20); } }
              const auto t0 = juce::Time::getMillisecondCounterHiRes(); r.reset(); const double s = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0; if (ms < 0) base = s; else worst = std::max (worst, s); text << (ms < 0 ? juce::String ("sin Rubber Band") : "a los " + juce::String (ms) + " ms") << ", " << juce::String (s, 2) << " s; ";
          }
          check (worst < base + 0.5, "AUD-17: quitar Reanima mientras Rubber Band prepara dos minutos no detiene el programa", text);
      } },
    { "AUD-14", []
      {
          // Blocks of a second, as an export may ask for, with Rubber Band sounding and its render changed under it (for the memory detector)
          Rig r (48000.0, 48000); r.proc.setNonRealtime (true); r.proc.loadSampleNow (sound ("kick")); r.wait(); r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopAlgo, 4.0f); r.wait();
          std::atomic<bool> stop { false }, good { true }; std::atomic<int> blocks { 0 };
          std::thread audio ([&] { Audio b (4, 48000); int n = 0; while (! stop.load()) { b.clear(); juce::MidiBuffer m; for (int k = 0; k < 6; ++k) { m.addEvent (on (1, 48 + (n + k) % 24), k * 8000); m.addEvent (off (1, 48 + (n + k) % 24), k * 8000 + 6000); } r.proc.processBlock (b, m); for (int i = 0; i < 48000; ++i) if (! std::isfinite (b.getSample (0, i))) good.store (false); ++n; blocks.store (n); } });
          juce::Random rng (2); const auto t0 = juce::Time::getMillisecondCounter(); while (juce::Time::getMillisecondCounter() - t0 < 60000u) { r.set (P::LoopBpm, 80.0f + (float) rng.nextInt (80)); if (rng.nextInt (3) == 0) r.set (P::Transpose, (float) (rng.nextInt (13) - 6)); messages (30 + rng.nextInt (200)); r.proc.serviceMessageThread(); }
          stop.store (true); audio.join(); check (good.load() && blocks.load() > 10, "AUD-14: bloques de un segundo con Rubber Band cambiando debajo", juce::String (blocks.load()) + " bloques");
      } },
    { "ANA-20", []
      {
          // While the suggested engine is looked for: does any thread of the program run over the normal priority that was not doing so before?
          Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); for (int i = 0; i < 200; ++i) { r.proc.serviceMessageThread(); juce::Thread::sleep (5); }       // (not asked for yet)
          const auto high = [] { return threadsOverNormal(); };
          const int before = high(); int most = 0, looks = 0, over = 0; const auto t0 = juce::Time::getMillisecondCounter(); r.proc.engineAdvice();
          const auto done = [&] { const auto& a = r.proc.engineAdvice(); return a.engine >= 0 || a.why.isNotEmpty(); };
          while (! done() && juce::Time::getMillisecondCounter() - t0 < 900000u) { r.proc.serviceMessageThread(); const int n = high(); most = std::max (most, n); ++looks; over += n > before ? 1 : 0; juce::Thread::sleep (2); }
          check (done() && most <= before, "ANA-20: buscar el motor sugerido no arranca hilos con prioridad alta", juce::String (done() ? "" : "NO ACABA, no vale; ") + "motor " + juce::String (r.proc.engineAdvice().engine) + "; hilos por encima de la normal: antes " + juce::String (before) + ", mientras busca " + juce::String (most) + " (en " + juce::String (over) + " de " + juce::String (looks) + " miradas, " + juce::String ((juce::Time::getMillisecondCounter() - t0) / 1000.0, 1) + " s)");
      } },
    { "ANA-21", []
      {
          // A file longer than two minutes: how much of it is loaded, and is anything said about the rest?
          const auto lengthy = folder.getChildFile ("ciento_treinta.wav");
          { Audio t (1, 22050 * 130); for (int i = 0; i < t.getNumSamples(); ++i) t.setSample (0, i, 0.3f * (float) std::sin (i * 0.05)); lengthy.deleteFile(); std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (lengthy), 22050.0, 1u, 16, {}, 0)); if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples()); }
          Rig r; r.proc.loadSample (lengthy); r.wait (300000); const auto d = r.proc.getSample(); const double got = d != nullptr ? d->audio.getNumSamples() / d->sampleRate : 0.0; const auto said = r.proc.takeLoadError();
          check (got > 129.9 || said.isNotEmpty(), "ANA-21: un sample de 130 s entra entero o se avisa de lo que falta", "entran " + juce::String (got, 1) + " s; aviso: " + (said.isEmpty() ? juce::String ("ninguno") : said));
      } },
    { "TONO-ALTO", []
      {
          // MOT1-05 and MOT2-13 where they can happen: a note that sounds at its own pitch and, at a stroke of a macro, is thrown to the top of what the matrix can add, and back.
          const char* only = std::getenv ("REANIMA_SOLO");
          for (int e = 0; e < 6; ++e)
          {
              if (only != nullptr && std::atoi (only) != e) continue;
              for (const int rows : { 2, 4, 8, 12, 16 })
              {
                  std::printf ("  motor %d, %d filas a Tono: +%d semitonos (si acaba aqui, es el cierre)\n", e, rows, rows * 24); std::fflush (stdout);
                  auto r = std::make_unique<Rig>(); r->proc.loadSampleNow (sound ("saw")); r->wait(); r->sustained(); r->set (P::Engine, (float) e); r->set (P::WarpMode, (float) P::WarpRepitch); r->wait();
                  for (int k = 0; k < rows; ++k) { const int b = P::slotBase (k); r->set (b, (float) P::SrcMacro1); r->set (b + 1, (float) P::DstPitch); r->set (b + 2, 1000.0f); }
                  r->set (P::Macro1, 0.0f); const auto plain = r->run (0.5, { { 0.02, on (1, 72) }, { 0.02, on (1, 96) } }); double up = -120.0, back = -120.0;
                  for (int turn = 0; turn < 40; ++turn) { r->set (P::Macro1, 1000.0f); up = std::max (up, db (r->run (0.03, {}), 0.0, 0.03, 48000.0)); r->set (P::Macro1, 0.0f); back = db (r->run (0.05, {}), 0.02, 0.05, 48000.0); }
                  check (r->proc.nonFiniteBlocks.load() == 0, juce::String ("TONO-ALTO: motor ") + juce::String (e) + ", " + juce::String (rows) + " filas", "suena a " + juce::String (db (plain, 0.2, 0.5, 48000.0), 1) + " dB; arriba, " + juce::String (up, 1) + "; al volver, " + juce::String (back, 1)
                         + "; bloques silenciados " + juce::String ((int) r->proc.nonFiniteBlocks.load()));
              }
          }
      } },
    { "TONO-CAMA", []
      {
          // The fewest semitones over the sample's own note that throw engine A's bed out of its place, for samples of several lengths; and whether that note does end the program.
          // REANIMA_SOLO: only that sample, and the note is played for real (it may end the program).
          const char* only = std::getenv ("REANIMA_SOLO"); int k = 0;
          for (const double seconds : { 0.03, 0.15, 0.6, 3.0, 20.0, 100.0 })
          {
              const int mine = k++; if (only != nullptr && std::atoi (only) != mine) continue;
              const auto file = folder.getChildFile ("cama_" + juce::String (mine) + ".wav");
              { Audio t (1, (int) (44100 * seconds)); for (int i = 0; i < t.getNumSamples(); ++i) { double x = 0.0; for (int h = 1; h < 12; ++h) x += std::sin (i * 0.0372765 * h) / h; t.setSample (0, i, (float) (0.25 * x * std::min (1.0, (t.getNumSamples() - i) / 200.0))); }
                file.deleteFile(); std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), 44100.0, 1u, 16, {}, 0)); if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples()); }
              auto r = std::make_unique<Rig>(); r->proc.loadSampleNow (file); r->wait (300000); r->sustained(); r->set (P::Engine, 0.0f); r->set (P::WarpMode, (float) P::WarpRepitch); r->wait (300000);
              const auto d = r->proc.getSample(); const double least = d != nullptr && d->bedBright.length > 0 ? 12.0 * std::log2 (d->bedBright.length * 48000.0 / d->sampleRate) : 0.0;
              std::printf ("  sample de %.2f s: cama de %d muestras, desde +%.0f semitonos\n", seconds, d != nullptr ? d->bedBright.length : 0, least); std::fflush (stdout);
              if (only == nullptr || least <= 0.0) continue;
              const int rows = 16; for (int q = 0; q < rows; ++q) { const int b = P::slotBase (q); r->set (b, (float) P::SrcMacro1); r->set (b + 1, (float) P::DstPitch); r->set (b + 2, (float) ((least + 24.0) / (24.0 * rows))); }
              r->set (P::Macro1, 0.0f); r->run (0.5, { { 0.02, on (1, 60) } }); r->set (P::Macro1, 1.0f); const auto a = r->run (2.0, {});
              check (r->proc.nonFiniteBlocks.load() == 0, "TONO-CAMA: 24 semitonos por encima del minimo no se cierra", "suena a " + juce::String (db (a, 0.5, 2.0, 48000.0), 1) + " dB; bloques silenciados " + juce::String ((int) r->proc.nonFiniteBlocks.load()));
          }
          check (true, "TONO-CAMA: acaba", "");
      } },
    { "SALTO-HOST", []
      {
          // MOT2-09 where it can happen: the loop has a tempo, so the host's position rules it. Jumps to another place of the loop, against jumps of whole turns (nothing moves then).
          struct Head : juce::AudioPlayHead
          {
              double ppq = 0.0;
              juce::Optional<PositionInfo> getPosition() const override
              { PositionInfo p; p.setBpm (120.0); p.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 }); p.setPpqPosition (ppq); p.setTimeInSamples ((juce::int64) (ppq * 24000.0)); p.setIsPlaying (true); return p; }
          };
          double worst[3] {}; juce::String text; const auto file = folder.getChildFile ("sin_costura.wav");       // 500 whole cycles in two seconds: the loop has no seam
          { Audio t (1, 96000); for (int i = 0; i < 96000; ++i) t.setSample (0, i, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * 250.0 * i / 48000.0)); file.deleteFile();
            std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), 48000.0, 1u, 24, {}, 0)); if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, 96000); }
          for (int k = 0; k < 3; ++k)                     // 0: another place; 1: whole turns; 2: no jump
          {
              Head head; auto r = std::make_unique<Rig>(); r->proc.loadSampleNow (file); r->wait(); r->sustained();
              r->set (P::PlayMode, (float) P::PlayLoop); r->set (P::LoopWarp, 0.0f); r->set (P::LoopBpm, 120.0f); r->set (P::LoopPlay, 1.0f); r->proc.setPlayHead (&head);
              const auto d = r->proc.getSample(); const double turn = d->audio.getNumSamples() / d->sampleRate * 2.0;        // beats of a turn at 120
              Audio b (4, 128), out (2, 128 * 4000); int jumps = 0; std::vector<int> where;
              for (int i = 0; i < 4000; ++i)
              {
                  if (i >= 800 && i % 300 == 0) { where.push_back (i * 128); if (k == 0) head.ppq += 0.3713 * turn; else if (k == 1) head.ppq += turn; ++jumps; }
                  Audio v (b.getArrayOfWritePointers(), std::max (2, r->proc.getTotalNumInputChannels()), 128); v.clear(); juce::MidiBuffer m; if (i == 4) m.addEvent (on (1, 60), 0);
                  r->proc.processBlock (v, m); for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, i * 128, v, ch, 0, 128); if (i % 32 == 0) r->proc.serviceMessageThread(); head.ppq += 128.0 / 24000.0;
              }
              for (const int w : where) { const double at = w / 48000.0; worst[k] = std::max (worst[k], corner (out, at - 0.01, at + 0.02, 48000.0) / std::max (1.0e-9, corner (out, at - 0.2, at - 0.05, 48000.0))); }
              text << (k == 0 ? "a otro sitio " : k == 1 ? "; vueltas enteras " : "; sin salto ") << times (worst[k]) << " (" << jumps << " saltos, suena a " << juce::String (db (out, 1.0, 10.0, 48000.0), 1) << " dB)"; r->proc.setPlayHead (nullptr);
          }
          check (worst[0] < 4.0, "MOT2-09: Play con el host, saltos del transporte sin chasquido", text);
      } },
    { "PANICO", []
      {
          // T0188: a note left hanging by the two pedals (MOT2-05), and then the host's panic (CC 123 and CC 120 on the 16 channels): does it stop? Without ARP and with it.
          for (const bool arp : { false, true })
              for (const bool both : { false, true })
              {
                  Rig r; r.proc.loadSampleNow (sound ("sine")); r.wait(); r.sustained(); r.set (P::ArpOn, arp ? 1.0f : 0.0f); r.set (P::ArpLatch, 0.0f); r.run (0.1, {});
                  std::vector<Event> e; const auto cc = [] (int n, int v) { return juce::MidiMessage::controllerEvent (1, n, v); };
                  if (both) e = { { 0.1, cc (64, 127) }, { 0.2, on (1, 60) }, { 0.7, off (1, 60) }, { 0.9, cc (66, 127) }, { 1.1, cc (64, 0) }, { 1.3, cc (66, 0) } };
                  else e = { { 0.2, on (1, 60) }, { 0.7, off (1, 60) } };
                  std::stable_sort (e.begin(), e.end(), [] (const Event& a, const Event& b) { return a.at < b.at; });
                  const auto a = r.run (3.0, e); std::vector<Event> panic; for (int ch = 1; ch <= 16; ++ch) { panic.push_back ({ 0.01, juce::MidiMessage::allNotesOff (ch) }); panic.push_back ({ 0.01, juce::MidiMessage::allSoundOff (ch) }); }
                  const auto b = r.run (3.0, panic); const double left = db (a, 2.5, 3.0, r.rate), after = db (b, 2.5, 3.0, r.rate);
                  check (after < -70.0, juce::String ("PANICO: ") + (arp ? "con ARP" : "sin ARP") + (both ? ", tras los dos pedales" : ", nota normal"), "1,3 s despues de soltarlo todo, " + juce::String (left, 1) + " dB; 2,5 s despues del panico, " + juce::String (after, 1) + " dB");
              }
      } },
    { "TROZO-F", []
      {
          // T0180: Trozo ONE SHOT plays the slice to its end after the key goes up. With engine F frozen, or stretched a lot, does that end ever come? And does the host's panic stop it?
          struct What { const char* name; float freeze, stretch; int engine; };
          for (const auto w : { What { "motor F, Estirar 8 (de serie)", 0.0f, 8.0f, 5 }, What { "motor F, Congelar", 1.0f, 8.0f, 5 }, What { "motor F, Estirar 1000", 0.0f, 1000.0f, 5 }, What { "motor A", 0.0f, 8.0f, 0 } })
          {
              Rig r; r.proc.loadSampleNow (sound ("saw")); r.wait(); r.sustained(); r.set (P::Engine, (float) w.engine); r.set (P::DroneFreeze, w.freeze); r.set (P::DroneStretch, w.stretch);
              r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopKind, (float) P::LoopSlice); r.set (P::SliceShot, 1.0f); r.wait(); for (int i = 0; i < 400; ++i) { r.proc.serviceMessageThread(); juce::Thread::sleep (10); }
              r.run (0.2, {}); juce::String levels; double last = 0.0; const auto a = r.run (1.0, { { 0.05, on (1, 60) }, { 0.4, off (1, 60) } }); const double sounds = db (a, 0.1, 0.4, r.rate);
              for (int k = 0; k < 4; ++k) { const auto b = r.run (15.0, {}); last = db (b, 14.0, 15.0, r.rate); levels << (k > 0 ? ", " : "") << (k + 1) * 15 << " s " << juce::String (last, 1); }
              const int alive = r.voices(); std::vector<Event> panic; for (int ch = 1; ch <= 16; ++ch) { panic.push_back ({ 0.01, juce::MidiMessage::allNotesOff (ch) }); panic.push_back ({ 0.01, juce::MidiMessage::allSoundOff (ch) }); }
              const auto c = r.run (3.0, panic); check (last < -70.0 && sounds > -60.0, juce::String ("TROZO-F: ") + w.name + ", Trozo ONE SHOT, acaba tras soltar", "la nota " + juce::String (sounds, 1) + " dB; tras soltar: " + levels + " dB, " + juce::String (alive) + " voces; tras el panico " + juce::String (db (c, 2.0, 3.0, r.rate), 1) + " dB, " + juce::String (r.voices()) + " voces");
          }
      } },
    { "DADO-ARP", []
      {
          // As it is used: keys held, the ARP die rolled (20 rolls, each in a new Reanima), the keys let go. Does a note stay? And after the host's panic? In LOOP and in ONE SHOT held.
          for (const bool loop : { true, false })
          {
              int hung = 0, afterPanic = 0, on1 = 0; double worst = -120.0;
              for (int roll = 0; roll < 20; ++roll)
              {
                  auto r = std::make_unique<Rig>(); r->proc.loadSampleNow (sound ("saw")); r->wait(); r->sustained(); if (loop) r->set (P::PlayMode, (float) P::PlayLoop); r->run (0.1, {});
                  r->run (0.5, { { 0.05, on (1, 60) }, { 0.05, on (1, 64) }, { 0.05, on (1, 67) } }); r->proc.rollArp(); for (int k = 0; k < 200 && r->proc.isRolling(); ++k) { r->proc.serviceMessageThread(); juce::Thread::sleep (5); }
                  on1 += r->proc.paramValue (P::ArpOn) > 0.5f ? 1 : 0; r->set (P::ArpLatch, 0.0f); r->run (1.0, {}); r->run (0.2, { { 0.05, off (1, 60) }, { 0.05, off (1, 64) }, { 0.05, off (1, 67) } });
                  const double left = db (r->run (6.0, {}), 5.0, 6.0, r->rate); hung += left > -70.0 ? 1 : 0; worst = std::max (worst, left);
                  std::vector<Event> panic; for (int ch = 1; ch <= 16; ++ch) { panic.push_back ({ 0.01, juce::MidiMessage::allNotesOff (ch) }); panic.push_back ({ 0.01, juce::MidiMessage::allSoundOff (ch) }); }
                  afterPanic += db (r->run (3.0, panic), 2.0, 3.0, r->rate) > -70.0 ? 1 : 0;
              }
              check (hung == 0, juce::String ("DADO-ARP: tirar el dado de ARP con tres teclas pulsadas y soltarlas, ") + (loop ? "en LOOP" : "en ONE SHOT sostenido"), "siguen sonando 5 s despues " + juce::String (hung) + " de 20 (ARP encendido en " + juce::String (on1) + "; la mas fuerte, " + juce::String (worst, 1) + " dB); tras el panico del host, " + juce::String (afterPanic));
          }
      } },
    { "COMB-03-48", []
      {
          // LOOP with Por golpe and Mecanismo por golpe, and the mechanism taken from the sample: nothing else touched. Does it read before the sample at each turn of the loop?
          const double rate = 48000.0; const auto file = folder.getChildFile ("golpes_48.wav");
          {
              Audio t (2, (int) (4.0 * rate)); juce::Random rnd (8); const int beat = (int) (0.5 * rate);
              for (int i = 0; i < t.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) { const double at = (double) (i % beat) / rate; t.setSample (ch, i, (float) ((0.5 * std::sin (at * 2.0 * juce::MathConstants<double>::pi * (90.0 + 60.0 * std::exp (-at * 30.0))) + 0.25 * (rnd.nextDouble() * 2.0 - 1.0) * std::exp (-at * 40.0)) * std::exp (-at * 9.0))); }
              file.deleteFile(); std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), rate, 2, 24, {}, 0)); if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
          }
          for (const int algo : { 2, 3, 0, 1 })         // Complex, Complex Pro, Auto and last Beats, which plays each part from a little before its hit
              for (int engine = 0; engine < 6; engine += 4)
              {
                  std::printf ("  motor %d, calidad %d\n", engine, algo); std::fflush (stdout);
                  Rig r (rate, 128); r.tempo.playing = true; r.proc.setPlayHead (&r.tempo); r.proc.loadSampleNow (file); r.wait(); r.set (P::Engine, (float) engine); r.wait();
                  r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopAlgo, (float) algo); r.set (P::LoopHitEnv, 1.0f); r.set (P::MechPerHit, 1.0f); r.set (P::MechOn, 1.0f); r.set (P::MechType, 5.0f); r.set (P::RelNoise, 0.5f); r.wait();
                  bool good = true; const auto a = r.run (20.0, { { 0.0, on (1, 60) }, { 19.0, off (1, 60) } }); for (int i = 0; i < a.getNumSamples(); ++i) good = good && std::isfinite (a.getSample (0, i));
                  check (good && a.getMagnitude (0, a.getNumSamples()) > 0.01f, "COMB-03: LOOP con Mecanismo por golpe Del sample, 20 s", "motor " + juce::String (engine) + ", calidad " + juce::String (algo) + ", a " + juce::String ((int) rate) + " Hz, pico " + juce::String (a.getMagnitude (0, a.getNumSamples()), 2));
              }
      } },
    { "COMB-03-96", []
      {
          // LOOP with Por golpe and Mecanismo por golpe, and the mechanism taken from the sample: nothing else touched. Does it read before the sample at each turn of the loop?
          const double rate = 96000.0; const auto file = folder.getChildFile ("golpes_96.wav");
          {
              Audio t (2, (int) (4.0 * rate)); juce::Random rnd (8); const int beat = (int) (0.5 * rate);
              for (int i = 0; i < t.getNumSamples(); ++i) for (int ch = 0; ch < 2; ++ch) { const double at = (double) (i % beat) / rate; t.setSample (ch, i, (float) ((0.5 * std::sin (at * 2.0 * juce::MathConstants<double>::pi * (90.0 + 60.0 * std::exp (-at * 30.0))) + 0.25 * (rnd.nextDouble() * 2.0 - 1.0) * std::exp (-at * 40.0)) * std::exp (-at * 9.0))); }
              file.deleteFile(); std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (file), rate, 2, 24, {}, 0)); if (w != nullptr) w->writeFromAudioSampleBuffer (t, 0, t.getNumSamples());
          }
          for (const int algo : { 2, 3, 0, 1 })         // Complex, Complex Pro, Auto and last Beats, which plays each part from a little before its hit
              for (int engine = 0; engine < 6; engine += 4)
              {
                  std::printf ("  motor %d, calidad %d\n", engine, algo); std::fflush (stdout);
                  Rig r (rate, 128); r.tempo.playing = true; r.proc.setPlayHead (&r.tempo); r.proc.loadSampleNow (file); r.wait(); r.set (P::Engine, (float) engine); r.wait();
                  r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopAlgo, (float) algo); r.set (P::LoopHitEnv, 1.0f); r.set (P::MechPerHit, 1.0f); r.set (P::MechOn, 1.0f); r.set (P::MechType, 5.0f); r.set (P::RelNoise, 0.5f); r.wait();
                  bool good = true; const auto a = r.run (20.0, { { 0.0, on (1, 60) }, { 19.0, off (1, 60) } }); for (int i = 0; i < a.getNumSamples(); ++i) good = good && std::isfinite (a.getSample (0, i));
                  check (good && a.getMagnitude (0, a.getNumSamples()) > 0.01f, "COMB-03: LOOP con Mecanismo por golpe Del sample, 20 s", "motor " + juce::String (engine) + ", calidad " + juce::String (algo) + ", a " + juce::String ((int) rate) + " Hz, pico " + juce::String (a.getMagnitude (0, a.getNumSamples()), 2));
              }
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
