// The long runs of the extreme audit (24-12-2026). Part of ReanimaEstres; only synthetic sounds, no audio device.
//
//   ReanimaEstres noche <seconds> <scenario>
//
// Six Reanimas at once, one for each engine, each in a thread of its own at the highest priority a program may ask for, playing blocks of 64
// at 48 kHz at the pace of a clock (as a host does), while the message thread looks after them. Every minute one line: how long the blocks
// took (mean, 99.9 %, the worst, how many over the time they had), the memory, the handles and threads of the program, the peak, what was not
// a number. Every ten minutes all the keys go up: does it fall silent, and does a note sound as it did at the start?
//   0  the chain at its fullest: six effects in the rack and two in each bus, STEP FX, the matrix, the valve and the limiter
//   1  the same with a factory preset changed every minute       2  LOOP synced, its tempo changing      3  the state saved and opened every minute

#include "Params.h"
#include "PluginProcessor.h"
#include "FactoryPresets.h"
#include "FxRack.h"
#include "StepFx.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <tlhelp32.h>
 #include <timeapi.h>
 #pragma comment (lib, "winmm.lib")
#endif

void check (bool ok, const juce::String& what, const juce::String& detail);
double memoryMB();

// How many threads of this program run over the normal priority (0 where it is not Windows).
int threadsOverNormal();
int threadsOverNormal()
{
    int n = 0;
   #if JUCE_WINDOWS
    const auto snap = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t {};
    t.dwSize = sizeof (t);
    for (BOOL more = Thread32First (snap, &t); more; more = Thread32Next (snap, &t))
        if (t.th32OwnerProcessID == GetCurrentProcessId())
            if (const auto h = OpenThread (THREAD_QUERY_INFORMATION, FALSE, t.th32ThreadID))
            {
                const int p = GetThreadPriority (h);
                n += p > THREAD_PRIORITY_NORMAL && p != THREAD_PRIORITY_ERROR_RETURN ? 1 : 0;
                CloseHandle (h);
            }
    CloseHandle (snap);
   #endif
    return n;
}

namespace
{
using Audio = juce::AudioBuffer<float>;
using Midi = juce::MidiMessage;
constexpr int block = 64;
constexpr double rate = 48000.0;

struct Counts { long handles = 0, threads = 0; };
Counts counts()
{
    Counts c;
   #if JUCE_WINDOWS
    DWORD h = 0; GetProcessHandleCount (GetCurrentProcess(), &h); c.handles = (long) h;
    const auto snap = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 t {}; t.dwSize = sizeof (t);
    if (Thread32First (snap, &t)) do { if (t.th32OwnerProcessID == GetCurrentProcessId()) ++c.threads; } while (Thread32Next (snap, &t));
    CloseHandle (snap);
   #endif
    return c;
}

struct Head : juce::AudioPlayHead
{
    juce::int64 samples = 0;
    double ppq = 0.0;
    std::atomic<double> bpm { 120.0 };
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm.load()); p.setPpqPosition (ppq); p.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        p.setTimeSignature (TimeSignature { 4, 4 }); p.setTimeInSamples (samples); p.setIsPlaying (true); return p;
    }
};

// How long the blocks took, in steps of 2 % of themselves from 1 microsecond (400 of them: to 2.7 ms and what is over)
struct Times
{
    std::array<int, 500> bin {};
    double sum = 0.0, worst = 0.0; int n = 0, late = 0;
    void add (double us) { ++bin[(size_t) juce::jlimit (0, 499, (int) (std::log (std::max (1.0, us)) / std::log (1.02)))]; sum += us; worst = std::max (worst, us); ++n; if (us > block / rate * 1.0e6) ++late; }
    double part (double q) const { int left = (int) (n * q); for (size_t i = 0; i < bin.size(); ++i) if ((left -= bin[i]) <= 0) return std::pow (1.02, (double) i + 1.0); return worst; }
};

struct One
{
    std::unique_ptr<ReanimaProcessor> proc = std::make_unique<ReanimaProcessor>();
    Head head;
    int engine = 0;
    std::atomic<bool> stop { false }, quiet { false };
    juce::CriticalSection lock;     // only around the numbers of the minute, never while a block is made
    Times times; float peak = 0.0f, silence = 0.0f; double behind = 0.0;
    std::thread thread;

    juce::RangedAudioParameter* par (int id) { return proc->apvts.getParameter (P::defs()[(size_t) id].id); }
    void set (int id, float v) { auto* q = par (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }

    void run()
    {
       #if JUCE_WINDOWS
        SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
       #endif
        Audio buf (std::max (2, proc->getTotalNumInputChannels()), block);
        juce::Random rng (engine + 1); std::vector<int> down; juce::int64 done = 0, next = 0; bool wasQuiet = false;
        auto start = juce::Time::getMillisecondCounterHiRes();
        while (! stop.load())
        {
            const double ahead = (double) done / rate * 1000.0 - (juce::Time::getMillisecondCounterHiRes() - start);
            if (ahead > 5.0) { juce::Thread::sleep (1); continue; }
            if (ahead < -1000.0) { start = juce::Time::getMillisecondCounterHiRes() - (double) done / rate * 1000.0; const juce::ScopedLock sl (lock); behind += -ahead; }     // (it cannot keep up: said, and on from here)
            juce::MidiBuffer m; const bool still = quiet.load();
            if (still && ! wasQuiet) { for (const int n : down) m.addEvent (Midi::noteOff (1, n), 0); down.clear(); }
            if (! still && done >= next)
            {
                for (const int n : down) m.addEvent (Midi::noteOff (1, n), 0);
                down.clear();
                for (int k = 0; k < 6; ++k) { const int n = 40 + rng.nextInt (44); m.addEvent (Midi::noteOn (1, n, (juce::uint8) (60 + rng.nextInt (67))), 1 + k); down.push_back (n); }
                next = done + (juce::int64) (rate * (0.5 + 2.0 * rng.nextDouble()));
            }
            wasQuiet = still;
            buf.clear();
            const auto t0 = juce::Time::getHighResolutionTicks();
            proc->processBlock (buf, m);
            const double us = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1.0e6;
            const float most = std::max (buf.getMagnitude (0, 0, block), buf.getMagnitude (1, 0, block));
            { const juce::ScopedLock sl (lock); times.add (us); peak = std::max (peak, most); silence = most; }
            done += block; head.samples += block; head.ppq += block / rate * head.bpm.load() / 60.0;
        }
    }
};

juce::File sample (const juce::File& dir, int kind)
{
    // 0: a tone with harmonics and air, 1: a bar of hits at 120
    Audio a (2, kind == 0 ? 3 * 48000 : 2 * 48000); juce::Random rng (kind + 3);
    for (int i = 0; i < a.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
        {
            const double t = i / rate, beat = std::fmod (t, 0.5);
            double v = 0.0;
            if (kind == 0) for (int h = 1; h < 12; ++h) v += 0.25 / h * std::sin (2.0 * juce::MathConstants<double>::pi * 130.8128 * h * t * (1.0 + 0.0003 * ch) + h);
            else v = std::exp (-beat * 14.0) * 0.6 * std::sin (2.0 * juce::MathConstants<double>::pi * 70.0 * beat) + std::exp (-std::fmod (t, 0.125) * 60.0) * 0.2 * (rng.nextDouble() * 2.0 - 1.0);
            a.setSample (ch, i, (float) (v + 0.004 * (rng.nextDouble() * 2.0 - 1.0)));
        }
    const auto file = dir.getChildFile (kind == 0 ? "tono.wav" : "compas.wav");
    file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w;
    if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
    return file;
}
}

// Handles, threads, drawing objects and window objects of this program (0 where the system does not say)
std::array<long, 4> programResources()
{
    const auto c = counts(); std::array<long, 4> r { c.handles, c.threads, 0, 0 };
   #if JUCE_WINDOWS
    r[2] = (long) GetGuiResources (GetCurrentProcess(), GR_GDIOBJECTS); r[3] = (long) GetGuiResources (GetCurrentProcess(), GR_USEROBJECTS);
   #endif
    return r;
}

// For the tests of what happens when there is no memory left: the system refuses this program anything over the limit, so the computer
// itself never runs short. It lasts until the program ends.
bool limitMemory (int gigabytes)
{
   #if JUCE_WINDOWS
    const auto job = CreateJobObjectW (nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit {};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limit.ProcessMemoryLimit = (SIZE_T) gigabytes << 30;
    return job != nullptr && SetInformationJobObject (job, JobObjectExtendedLimitInformation, &limit, sizeof (limit)) != 0
        && AssignProcessToJobObject (job, GetCurrentProcess()) != 0;
   #else
    juce::ignoreUnused (gigabytes);
    return false;
   #endif
}

int night (double seconds, int scenario)
{
   #if JUCE_WINDOWS
    timeBeginPeriod (1);
   #endif
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("noche"); dir.createDirectory();
    const auto file = sample (dir, scenario == 2 ? 1 : 0);
    std::vector<std::unique_ptr<One>> all; juce::Random rng (scenario + 100);
    const auto service = [&] { for (auto& o : all) o->proc->serviceMessageThread(); };
    const auto wait = [&] (One& o) { const auto t0 = juce::Time::getMillisecondCounter(); do { service(); juce::Thread::sleep (3); } while (o.proc->isLoading() && juce::Time::getMillisecondCounter() - t0 < 600000u); service(); return ! o.proc->isLoading(); };
    for (int e = 0; e < 6; ++e)
    {
        all.push_back (std::make_unique<One>()); auto& o = *all.back(); o.engine = e;
        o.proc->setPlayConfigDetails (o.proc->getTotalNumInputChannels(), 2, rate, block); o.proc->prepareToPlay (rate, block); o.proc->setPlayHead (&o.head);
        o.proc->loadSampleNow (file); if (! wait (o)) std::printf ("AVISO: el motor %d no acaba de cargar\n", e);
        o.set (P::Engine, (float) e); wait (o);
        o.set (P::MstValveOn, 1.0f); o.set (P::MstAmount, 60.0f); o.set (P::MstLimiter, 1.0f); o.set (P::FltOn, 1.0f); o.set (P::FltFreq, 4000.0f); o.set (P::Unison, 2.0f);
        const int main[] = { Fx::HyperDim, Fx::Distortion, Fx::Phaser, Fx::Delay, Fx::Reverb, Fx::EQ }, bus[] = { Fx::Chorus, Fx::Compressor };
        for (int s = 0; s < P::numFxSlots; ++s)
        {
            const int type = s < P::fxMainSlots ? main[s] : (s - P::fxMainSlots) % P::fxBusSlots < 2 ? bus[(s - P::fxMainSlots) % P::fxBusSlots] : 0;
            if (type != 0) { o.proc->setFxSlotType (s, type); o.set (P::fxOn (s), 1.0f); o.set (P::fxMix (s), 0.4f); }
        }
        o.set (P::FxBus1Send, 0.4f); o.set (P::FxBus2Send, 0.4f);
        o.set (P::M1Src, (float) P::SrcLfo1); o.set (P::M1Dst, (float) P::DstCutoff); o.set (P::M1Amt, 0.4f); o.set (P::M2Src, (float) P::SrcLfo2); o.set (P::M2Dst, (float) P::DstPitch); o.set (P::M2Amt, 0.02f);
        StepFx::Pattern p; const int targets[] = { StepFx::LowPass, StepFx::Volume, StepFx::EchoTime };
        for (int lane = 0; lane < StepFx::numLanes; ++lane) { p.lane[(size_t) lane].target = targets[lane]; StepFx::generate (p, lane, rng); }
        o.proc->setStepFxPattern (p); o.set (P::StepFxOn, 1.0f);
        if (e % 3 == 0) o.set (P::ArpOn, 1.0f);
        if (scenario == 2) { o.set (P::ArpOn, 0.0f); o.set (P::PlayMode, 1.0f); o.set (P::LoopWarp, 1.0f); o.set (P::LoopSync, 1.0f); o.set (P::LoopAlgo, (float) (e % 5)); o.set (P::LoopBpm, 120.0f); o.set (P::LoopBeats, 4.0f); }
        wait (o);
    }
    for (auto& o : all) o->thread = std::thread ([&o = *o] { o.run(); });
    std::printf ("noche: %.0f s, escenario %d, seis Reanimas a %d Hz con bloques de %d\n", seconds, scenario, (int) rate, block);
    std::printf ("MINUTO|hora|memoria MB|asas|hilos|por motor: media us, 99.9 %%, el peor, fuera de tiempo, pico dBFS|bloques silenciados|atraso ms\n"); std::fflush (stdout);
    const auto t0 = juce::Time::getMillisecondCounterHiRes(); int minute = 0, quietChecks = 0, noisy = 0; juce::int64 late = 0, made = 0; double firstMB = 0.0, lastMB = 0.0, mostMB = 0.0, slip = 0.0; long firstHandles = 0, lastHandles = 0, firstThreads = 0, lastThreads = 0; float loudest = 0.0f;
    double nextMinute = 60.0;
    double nextPreset = 3.0; int changes = 0;
    for (;;)
    {
        service(); juce::Thread::sleep (25);
        const double now = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
        // 4: a factory preset every 3 s, one Reanima after another and every preset in order: does the memory stop growing once all has been used?
        if (scenario == 4 && now >= nextPreset) { nextPreset = now + 3.0; const int total = (int) Factory::presets().size(); auto& o = *all[(size_t) (changes % 6)]; o.proc->applyFactoryPreset ((changes / 6 * 7 + changes % 6 * 60) % total); ++changes; }
        if (now < nextMinute && now < seconds) continue;
        ++minute; nextMinute += 60.0;
        juce::String text; int silenced = 0; double behind = 0.0;
        for (auto& o : all)
        {
            Times t; float peak; { const juce::ScopedLock sl (o->lock); t = o->times; peak = o->peak; behind += o->behind; o->times = {}; o->peak = 0.0f; o->behind = 0.0; }
            late += t.late; made += t.n; loudest = std::max (loudest, peak); silenced += (int) o->proc->nonFiniteBlocks.load();
            text << "|" << juce::String (juce::roundToInt (t.sum / std::max (1, t.n))) << " " << juce::String (juce::roundToInt (t.part (0.999))) << " " << juce::String (juce::roundToInt (t.worst)) << " " << t.late << " " << juce::String (juce::Decibels::gainToDecibels (peak), 1);
        }
        const double mb = memoryMB(); const auto c = counts(); slip += behind; mostMB = std::max (mostMB, mb);
        std::printf ("%d|%s|%.0f|%ld|%ld%s|%d|%.0f\n", minute, juce::Time::getCurrentTime().toString (false, true).toRawUTF8(), mb, c.handles, c.threads, text.toRawUTF8(), silenced, behind); std::fflush (stdout);
        if (minute == 10) { firstMB = mb; firstHandles = c.handles; firstThreads = c.threads; }
        lastMB = mb; lastHandles = c.handles; lastThreads = c.threads;
        if (mb > 12000.0) { check (false, "noche: la memoria no crece sin fin", "parada a " + juce::String (juce::roundToInt (mb)) + " MB en el minuto " + juce::String (minute)); break; }
        if (now >= seconds) break;
        if (scenario == 1) { auto& o = *all[(size_t) (minute % 6)]; const int k = rng.nextInt ((int) Factory::presets().size()); o.proc->applyFactoryPreset (k); wait (o); }
        if (scenario == 2) for (auto& o : all) o->head.bpm.store (60.0 + rng.nextInt (140));
        if (scenario == 3) { auto& o = *all[(size_t) (minute % 6)]; juce::MemoryBlock state; o.proc->getStateInformation (state); o.proc->setStateInformation (state.getData(), (int) state.getSize()); wait (o); }
        if (minute % 10 == 0)
        {
            for (auto& o : all) { o->quiet.store (true); }
            for (int i = 0; i < 1200; ++i) { service(); juce::Thread::sleep (25); }      // 30 s: the tails of a delay and a reverb
            ++quietChecks; juce::String who; for (auto& o : all) { const juce::ScopedLock sl (o->lock); if (o->silence > 3.2e-5f) who << " motor " << o->engine << " " << juce::String (juce::Decibels::gainToDecibels (o->silence), 1); }
            if (who.isNotEmpty()) { ++noisy; std::printf ("SIGUE SONANDO a los 30 s:%s\n", who.toRawUTF8()); std::fflush (stdout); }
            for (auto& o : all) o->quiet.store (false);
        }
    }
    for (auto& o : all) o->stop.store (true);
    for (auto& o : all) o->thread.join();
    int silenced = 0; for (auto& o : all) { silenced += (int) o->proc->nonFiniteBlocks.load(); o->proc->setPlayHead (nullptr); }
    const double lasted = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001; const auto name = "noche, escenario " + juce::String (scenario) + ": ";
    check (silenced == 0 && std::isfinite (loudest), name + "sin NaN ni infinitos", juce::String (made) + " bloques en " + juce::String (lasted / 3600.0, 2) + " horas");
    check (minute < 20 || (lastMB - firstMB < 100.0 && lastHandles - firstHandles < 50 && lastThreads - firstThreads < 5), name + "memoria, asas e hilos no crecen",
           "del minuto 10 al ultimo: " + juce::String (juce::roundToInt (firstMB)) + " -> " + juce::String (juce::roundToInt (lastMB)) + " MB (lo mas, " + juce::String (juce::roundToInt (mostMB)) + "), asas " + juce::String (firstHandles) + " -> " + juce::String (lastHandles) + ", hilos " + juce::String (firstThreads) + " -> " + juce::String (lastThreads));
    check (noisy == 0, name + "en silencio 30 s despues de soltar", juce::String (quietChecks - noisy) + " de " + juce::String (quietChecks) + " veces");
    std::printf ("[DATO] %sfuera de tiempo %lld de %lld bloques; atraso total %.0f ms\n", name.toRawUTF8(), (long long) late, (long long) made, slip);
    all.clear();
    std::printf ("[DATO] memoria al cerrar los seis: %.0f MB\n", memoryMB()); std::fflush (stdout);
   #if JUCE_WINDOWS
    timeEndPeriod (1);
   #endif
    return 0;
}
