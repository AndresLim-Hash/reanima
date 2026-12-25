// The runs of 20 minutes of the extreme audit (24-12-2026), one for each module of the table. Part of ReanimaEstres; synthetic sounds only,
// no audio device.
//
//   ReanimaEstres larga <M01..M35> <seconds>
//
// One Reanima playing blocks of 64 at 48 kHz at the pace of a clock, in a thread of its own, while the message thread moves what the module
// has, four times a second. One line a minute. Before and after: the same note from the same saved state (did it drift?), and between them,
// with all keys up, is there silence after 35 s?
//
//   ReanimaEstres coste <CONTROL|M01..M35|BLOQUES|MAPA|PERFIL> <seconds>
//
// How long the blocks take. To be run with the computer free: with anything else running the numbers mean nothing.
//   CONTROL  a fixed piece of work instead of Reanima, at the same pace: what the system itself adds
//   M01..    at the pace of a clock: engine A with nothing on, the module on, the module on and its controls moving
//   BLOQUES  at the pace of a clock: each engine, plain and with the whole chain, in blocks of 32 to 512
//   MAPA     as fast as it goes: engines x voices x effects x rates x blocks
//   CARGADO  each engine at the pace of a clock, with the computer free and with every core busy with something else
//   PERFIL   as fast as it goes: where the processor is, looked at every millisecond (addresses, for perfil.py and the .map)

#include "Params.h"
#include "PluginProcessor.h"
#include "FactoryPresets.h"
#include "FxRack.h"
#include "StepFx.h"
#include "SampleBrowser.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <thread>
#include <vector>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <timeapi.h>
#endif

void check (bool ok, const juce::String& what, const juce::String& detail);
double memoryMB();
std::array<long, 4> programResources();

namespace
{
using Audio = juce::AudioBuffer<float>;
using Midi = juce::MidiMessage;
int block = 64;              // (only the measures of cost change these two, before any sound is made)
double rate = 48000.0;

struct Head : juce::AudioPlayHead
{
    std::atomic<juce::int64> samples { 0 }; std::atomic<double> ppq { 0.0 }, bpm { 120.0 }; std::atomic<bool> playing { true };
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm.load()); p.setPpqPosition (ppq.load()); p.setPpqPositionOfLastBarStart (std::floor (ppq.load() / 4.0) * 4.0);
        p.setTimeSignature (TimeSignature { 4, 4 }); p.setTimeInSamples (samples.load()); p.setIsPlaying (playing.load()); return p;
    }
};

struct Long
{
    std::unique_ptr<ReanimaProcessor> proc = std::make_unique<ReanimaProcessor>();
    Head head; juce::Random rng { 1 }; juce::File dir;
    std::atomic<bool> stop { false }, flood { false }, automate { false };
    std::atomic<int> low { 40 }, span { 44 }, chord { 5 };
    std::atomic<float> peak { 0.0f }; std::atomic<int> late { 0 }, odd { 0 }; std::atomic<juce::int64> made { 0 };
    std::vector<int> down; std::thread thread;
    std::vector<float> took; std::atomic<int> tookN { 0 }; bool dummy = false; double dummySum = 0.0;     // microseconds of each block, when somebody makes room for them

    juce::RangedAudioParameter* par (int id) { return proc->apvts.getParameter (P::defs()[(size_t) id].id); }
    void set (int id, float v) { auto* q = par (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    void any (int id) { par (id)->setValueNotifyingHost (rng.nextFloat()); }
    void some (std::initializer_list<int> ids) { std::vector<int> v (ids); for (int i = 0; i < 2; ++i) any (v[(size_t) rng.nextInt ((int) v.size())]); }
    void service() { proc->serviceMessageThread(); }
    bool wait() { const auto t0 = juce::Time::getMillisecondCounter(); do { service(); juce::Thread::sleep (3); } while (proc->isLoading() && juce::Time::getMillisecondCounter() - t0 < 600000u); service(); return ! proc->isLoading(); }
    void advance() { head.samples += block; if (head.playing.load()) head.ppq.store (head.ppq.load() + block / rate * head.bpm.load() / 60.0); }

    void run()
    {
       #if JUCE_WINDOWS
        SetThreadPriority (GetCurrentThread(), took.empty() ? THREAD_PRIORITY_HIGHEST : THREAD_PRIORITY_TIME_CRITICAL);
       #endif
        Audio buf (std::max (4, proc->getTotalNumInputChannels()), block); juce::Random r (77); juce::int64 done = 0, next = 0; auto start = juce::Time::getMillisecondCounterHiRes();
        while (! stop.load())
        {
            const double ahead = (double) done / rate * 1000.0 - (juce::Time::getMillisecondCounterHiRes() - start);
            if (ahead > 5.0) { juce::Thread::sleep (1); continue; }
            if (ahead < -1000.0) start = juce::Time::getMillisecondCounterHiRes() - (double) done / rate * 1000.0;
            juce::MidiBuffer m;
            if (done >= next)
            {
                for (const int n : down) m.addEvent (Midi::noteOff (1, n), 0);
                down.clear();
                for (int k = 0; k < chord.load(); ++k) { const int n = juce::jlimit (0, 127, low.load() + r.nextInt (span.load())); m.addEvent (Midi::noteOn (1, n, (juce::uint8) (40 + r.nextInt (88))), 1 + k % 60); down.push_back (n); }
                next = done + (juce::int64) (rate * (0.15 + 1.6 * r.nextDouble()));
            }
            if (flood.load())
                for (int s = 0; s < block; s += 4)
                {
                    const int ch = 1 + r.nextInt (16), what = r.nextInt (6);
                    if (what == 0) m.addEvent (Midi::controllerEvent (ch, r.nextInt (120), r.nextInt (128)), s);
                    else if (what == 1) m.addEvent (Midi::pitchWheel (ch, r.nextInt (16384)), s);
                    else if (what == 2) m.addEvent (Midi::channelPressureChange (ch, r.nextInt (128)), s);
                    else if (what == 3) m.addEvent (Midi::aftertouchChange (ch, r.nextInt (128), r.nextInt (128)), s);
                    else if (what == 4) { const int n = r.nextInt (128); m.addEvent (Midi::noteOn (ch, n, (juce::uint8) (1 + r.nextInt (127))), s); m.addEvent (Midi::noteOff (ch, n), std::min (block - 1, s + 3)); }
                    else m.addEvent (Midi::programChange (ch, r.nextInt (128)), s);
                }
            if (automate.load())
                for (int i = 0; i < 4; ++i)         // the host's automation, from the sound's thread
                {
                    const int id = r.nextInt ((int) P::Count); auto* q = par (id); q->setValue (r.nextFloat()); q->sendValueChangedMessageToListeners (q->getValue());
                }
            buf.clear(); const auto t0 = juce::Time::getHighResolutionTicks();
            if (dummy) for (int i = 0; i < 12000; ++i) dummySum += std::sin (dummySum + i); else proc->processBlock (buf, m);
            const double lasted = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
            if (lasted > block / rate) ++late;
            if (const int k = tookN.load(); k < (int) took.size()) { took[(size_t) k] = (float) (lasted * 1.0e6); tookN.store (k + 1); }
            const float most = std::max (buf.getMagnitude (0, 0, block), buf.getMagnitude (1, 0, block)); if (! std::isfinite (most)) ++odd; else if (most > peak.load()) peak.store (most);
            done += block; made += block; advance();
        }
    }
    void go() { stop.store (false); thread = std::thread ([this] { run(); }); }
    void halt() { stop.store (true); if (thread.joinable()) thread.join(); }

    // offline, with the thread stopped: so many seconds, and the level of the last tenth
    float level (double seconds, const juce::MidiBuffer& first = {})
    {
        Audio buf (std::max (4, proc->getTotalNumInputChannels()), block); double sum = 0.0; juce::int64 n = 0; const int blocks = (int) (seconds * rate / block);
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer m; if (b == 0) m = first;
            buf.clear(); proc->processBlock (buf, m); if (b % 16 == 0) service(); advance();
            if (b > blocks - blocks / 10) for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < block; ++i) { const double v = buf.getSample (ch, i); sum += v * v; ++n; }
        }
        return (float) (10.0 * std::log10 (sum / (double) std::max<juce::int64> (1, n) + 1.0e-20));
    }
    juce::MidiBuffer up() { juce::MidiBuffer m; for (int ch = 1; ch <= 16; ++ch) { m.addEvent (Midi::controllerEvent (ch, 64, 0), 0); m.addEvent (Midi::controllerEvent (ch, 66, 0), 0); m.addEvent (Midi::pitchWheel (ch, 8192), 0); } for (const int n : down) m.addEvent (Midi::noteOff (1, n), 1); down.clear(); return m; }
    juce::MidiBuffer one (bool on) { juce::MidiBuffer m; m.addEvent (on ? Midi::noteOn (1, 60, (juce::uint8) 100) : Midi::noteOff (1, 60), 0); return m; }
};

juce::File sound (const juce::File& dir, int kind)
{
    // 0 a tone, 1 a bar of hits at 120, 2 noise, 3 a low tone in mono at 44.1 kHz, 4 a plucked note at 96 kHz, 5 a sweep
    const double fs = kind == 3 ? 44100.0 : kind == 4 ? 96000.0 : rate; const int channels = kind == 3 ? 1 : 2; Audio a (channels, (int) (fs * (kind == 1 ? 2.0 : 2.5))); juce::Random r (kind + 3); const double tau = 2.0 * juce::MathConstants<double>::pi;
    for (int i = 0; i < a.getNumSamples(); ++i)
        for (int ch = 0; ch < channels; ++ch)
        {
            const double t = i / fs, beat = std::fmod (t, 0.5); double v = 0.0;
            if (kind == 0) for (int h = 1; h < 12; ++h) v += 0.25 / h * std::sin (tau * 130.8128 * h * t * (1.0 + 0.0003 * ch) + h);
            else if (kind == 1) v = std::exp (-beat * 14.0) * 0.6 * std::sin (tau * 70.0 * beat) + std::exp (-std::fmod (t, 0.125) * 60.0) * 0.2 * (r.nextDouble() * 2.0 - 1.0);
            else if (kind == 2) v = 0.3 * (r.nextDouble() * 2.0 - 1.0);
            else if (kind == 3) v = 0.5 * std::sin (tau * 55.0 * t) + 0.1 * std::sin (tau * 110.0 * t);
            else if (kind == 4) for (int h = 1; h < 16; ++h) v += 0.3 / h * std::exp (-t * (1.0 + h)) * std::sin (tau * 196.0 * h * t);
            else v = 0.4 * std::sin (tau * (40.0 * t + 1500.0 * t * t));
            a.setSample (ch, i, (float) (v + 0.002 * (r.nextDouble() * 2.0 - 1.0)));
        }
    const auto file = dir.getChildFile ("larga_" + juce::String (kind) + ".wav");
    file.deleteFile(); std::unique_ptr<juce::OutputStream> o (file.createOutputStream()); juce::WavAudioFormat w;
    if (auto x = w.createWriterFor (o, juce::AudioFormatWriterOptions {}.withSampleRate (fs).withNumChannels (channels).withBitsPerSample (24))) x->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
    return file;
}

struct Module { const char* row; const char* name; int engine; std::function<void (Long&)> setup; std::function<void (Long&, int)> tick; };

void effect (Long& o, int slot)
{
    const int type = 1 + o.rng.nextInt (Fx::NumTypes - 1); o.proc->setFxSlotType (slot, type); o.set (P::fxOn (slot), 1.0f); o.set (P::fxMix (slot), o.rng.nextFloat());
}
void turnEffect (Long& o, int slot) { o.any (P::fxParam (slot, o.rng.nextInt (P::fxParamsPerSlot))); if (o.rng.nextInt (6) == 0) o.any (P::fxMix (slot)); }

const std::vector<Module>& moduleList()
{
    static std::unique_ptr<Catalog::Catalogue> browser;
    static const std::vector<Module> all
    {
        { "M01", "SAMPLE", 0, {}, [] (Long& o, int t) { if (t % 24 == 0) o.proc->loadSampleNow (sound (o.dir, o.rng.nextInt (6))); o.some ({ P::StartPos, P::EndPos, P::SampleGain, P::Normalize, P::Transpose, P::Fine, P::Reverse, P::SnapC, P::SampleAuto, P::FadeIn, P::FadeOut, P::LoopOn, P::LoopStart, P::LoopEnd, P::LoopXfade }); } },
        { "M02", "EDIT", 0, {}, [] (Long& o, int t)
            {
                if (o.proc->isLoading()) return;
                const auto s = o.proc->getSample(); const int n = s != nullptr ? s->length : 0;
                if (n < 24000 || t % 400 == 399) { o.proc->loadSampleNow (sound (o.dir, o.rng.nextInt (6))); return; }
                using E = ReanimaProcessor::Edit; const E what[] = { E::Trim, E::Delete, E::Silence, E::Cut, E::Paste, E::Reverse, E::FadeIn, E::FadeOut, E::Normalize, E::Gain, E::SeamlessLoop };
                const int k = o.rng.nextInt (16), from = o.rng.nextInt (n), len = 1 + o.rng.nextInt (std::max (1, k == 0 ? n : n / 8));
                if (k < 11) o.proc->edit (what[k], from, std::min (n, from + len), k == 9 ? o.rng.nextFloat() * 24.0f - 12.0f : 0.0f);
                else if (k < 14) o.proc->undo(); else o.proc->redo();
            } },
        { "M03", "FILTER", 0, [] (Long& o) { o.set (P::FltOn, 1.0f); o.set (P::FltFreq, 1500.0f); }, [] (Long& o, int) { o.some ({ P::FltType, P::FltSlope, P::FltCircuit, P::FltFreq, P::FltFreq, P::FltRes, P::FltDrive, P::FltMorph, P::FltKey, P::FltEnvAmt, P::FltFollow, P::FltFolAtk, P::FltFolRel, P::FltMix, P::FltHarmGain, P::FltHarmRegion, P::E2A, P::E2D, P::E2S, P::E2R }); } },
        { "M04", "MATRIX", 0, [] (Long& o) { o.set (P::SecMatrix, 1.0f); o.set (P::FltOn, 1.0f); }, [] (Long& o, int) { const int s = o.rng.nextInt (16), at = s < 8 ? P::M1Src + 3 * s : P::M9Src + 3 * (s - 8); o.any (at); o.any (at + 1); o.any (at + 2); o.some ({ P::Lfo1Rate, P::Lfo1Shape, P::Lfo2Rate, P::Lfo2Shape, P::Lfo3Rate, P::Lfo3Shape, P::Lfo1Smooth, P::Macro1, P::Macro2, P::Macro3, P::Macro4 }); } },
        { "M05", "Motor A", 0, {}, [] (Long& o, int) { o.some ({ P::Stretch, P::Flatten, P::SustainMode, P::SustainType, P::TransientMs, P::TransientGain, P::StartPos, P::SustainMotion, P::Transpose, P::Punch }); } },
        { "M06", "Motor B", 1, {}, [] (Long& o, int) { o.some ({ P::Stretch, P::Flatten, P::SustainMode, P::GrainMs, P::Spray, P::GranSpeed, P::SustainMotion, P::BedLife, P::TransientMs, P::Transpose }); } },
        { "M07", "Motor C", 2, {}, [] (Long& o, int) { o.some ({ P::Stretch, P::Partials, P::NoiseLevel, P::Breath, P::ToneGain, P::AirGain, P::HitPitch, P::Transpose, P::SustainMode, P::Variation }); } },
        { "M08", "Motor D", 3, {}, [] (Long& o, int) { o.some ({ P::Stretch, P::ToneGain, P::AirGain, P::HitPitch, P::TransientMs, P::TransientGain, P::GrainMs, P::Spray, P::SustainMode, P::Partials, P::NoiseLevel, P::Transpose }); } },
        { "M09", "Motor E", 4, {}, [] (Long& o, int) { o.some ({ P::GrainMs, P::GrainPos, P::GrainDensity, P::GrainPitch, P::GrainReverse, P::GrainWidth, P::GrainMix, P::GrainFade, P::GrainBlend, P::GrainCoherent, P::GrainSync, P::GrainShape, P::Spray, P::GranSpeed }); } },
        { "M10", "Motor F", 5, {}, [] (Long& o, int) { o.some ({ P::DroneFreeze, P::DroneSize, P::DroneHarm, P::DroneHarmWidth, P::DroneTonal, P::DroneSpread, P::DroneSub2, P::DroneSub1, P::DroneFifth, P::DroneUp1, P::DroneUp2, P::DroneShift, P::DroneWidth, P::DroneCurveOn, P::DroneFollow, P::DroneStretch }); } },
        { "M11", "Modos", 0, {}, [] (Long& o, int t) { if (t % 4 == 0) o.some ({ P::PlayMode, P::LoopKind, P::SliceShot, P::PolyMode, P::SustainMode, P::SustainType, P::EnvMode, P::EnvLock }); if (t % 80 == 0) o.set (P::Engine, (float) o.rng.nextInt (6)); } },
        { "M12", "LOOP", 0, [] (Long& o) { o.proc->loadSampleNow (sound (o.dir, 1)); o.wait(); o.set (P::PlayMode, 1.0f); o.set (P::LoopWarp, 1.0f); o.set (P::LoopSync, 1.0f); }, [] (Long& o, int t) { if (t % 8 == 0) o.head.bpm.store (50.0 + o.rng.nextInt (150)); if (t % 4 == 0) o.some ({ P::LoopAlgo, P::LoopBpm, P::LoopBeats, P::LoopWinLen, P::LoopWinPos, P::Transpose, P::LoopHitEnv, P::LoopWarp, P::LoopSync, P::StartPos, P::KeySource, P::KeyRoot, P::KeyScale }); } },
        { "M13", "WARP", 0, [] (Long& o) { o.set (P::WarpMode, 1.0f); }, [] (Long& o, int t) { o.some ({ P::WarpMode, P::Stretch, P::Transpose, P::Fine, P::Glide }); if (t % 60 == 0) o.set (P::Engine, (float) o.rng.nextInt (5)); } },
        { "M14", "SLICE", 0, [] (Long& o) { o.proc->loadSampleNow (sound (o.dir, 1)); o.wait(); o.set (P::PlayMode, 1.0f); o.set (P::LoopKind, 1.0f); o.set (P::SliceStart, 48.0f); o.low.store (48); o.span.store (17); }, [] (Long& o, int t)
            {
                if (t % 20 == 0) { std::vector<int> marks { 0 }; const int n = 1 + o.rng.nextInt (60); for (int i = 0; i < n; ++i) marks.push_back (o.rng.nextInt (95000)); std::sort (marks.begin(), marks.end()); marks.erase (std::unique (marks.begin(), marks.end()), marks.end()); o.proc->setSliceMarks (marks); }
                if (t % 3 == 0) o.some ({ P::SliceShot, P::SliceShotPick, P::SliceShotHold, P::SliceThru, P::SliceFade, P::SliceBy, P::SliceDivision, P::SliceSensitivity, P::LoopHitEnv, P::MechPerHit, P::SampleAuto });
            } },
        { "M15", "Voces", 0, [] (Long& o) { o.chord.store (30); o.low.store (24); o.span.store (90); o.set (P::Unison, 4.0f); }, [] (Long& o, int t) { if (t % 4 == 0) { o.some ({ P::PolyMode, P::UniDetune, P::UniBlend, P::UniWidth, P::Glide }); o.set (P::Unison, (float) (1 + o.rng.nextInt (8))); o.chord.store (1 + o.rng.nextInt (50)); } } },
        { "M16", "ADSR", 0, {}, [] (Long& o, int) { o.some ({ P::AmpA, P::AmpD, P::AmpS, P::AmpR, P::AmpFade, P::AmpCurve, P::EnvMode, P::EnvLock, P::Punch, P::VelAmp, P::VelAttack, P::PitchEnvAmt, P::PitchEnvTime }); } },
        { "M17", "TIMBRE", 0, {}, [] (Long& o, int) { o.some ({ P::Bits, P::Downsample, P::Variation, P::Bow, P::RelDark, P::VelBright, P::RelNoise, P::Breath, P::MechOn, P::MechType, P::MechAdapt, P::MechDown, P::MechUp, P::VibDepth, P::VibRate, P::AtAmount }); } },
        { "M18", "FX", 0, [] (Long& o) { for (int s = 0; s < P::fxMainSlots; ++s) effect (o, s); }, [] (Long& o, int t) { if (t % 12 == 0) effect (o, o.rng.nextInt (P::fxMainSlots)); for (int k = 0; k < 3; ++k) turnEffect (o, o.rng.nextInt (P::fxMainSlots)); } },
        { "M19", "BUS", 0, [] (Long& o) { for (int s = P::fxMainSlots; s < P::numFxSlots; ++s) effect (o, s); o.set (P::FxBus1Send, 0.6f); o.set (P::FxBus2Send, 0.6f); }, [] (Long& o, int t) { if (t % 12 == 0) effect (o, P::fxMainSlots + o.rng.nextInt (2 * P::fxBusSlots)); for (int k = 0; k < 3; ++k) turnEffect (o, P::fxMainSlots + o.rng.nextInt (2 * P::fxBusSlots)); o.some ({ P::FxMainLevel, P::FxBus1Send, P::FxBus2Send, P::FxBus1Level, P::FxBus2Level, P::FxBus1ToMain, P::FxBus2ToMain }); } },
        { "M20", "STEP FX", 0, [] (Long& o) { o.set (P::StepFxOn, 1.0f); }, [] (Long& o, int t)
            {
                if (t % 8 == 0) { StepFx::Pattern p; for (int l = 0; l < StepFx::numLanes; ++l) { p.lane[(size_t) l].target = 1 + o.rng.nextInt (StepFx::numTargets - 1); p.lane[(size_t) l].rate = o.rng.nextInt (StepFx::numRates); StepFx::generate (p, l, o.rng); } o.proc->setStepFxPattern (p); }
                o.some ({ P::StepFxStart, P::StepFxX, P::StepFxY }); if (t % 40 == 0) o.head.bpm.store (60.0 + o.rng.nextInt (140));
            } },
        { "M21", "ARP/SEQ", 0, [] (Long& o) { o.set (P::ArpOn, 1.0f); }, [] (Long& o, int t)
            {
                if (t % 16 == 0) { StepSeq::Pattern p; StepSeq::generate (p, -1, 0.8f, o.rng); o.proc->setSeqPattern (p); }
                o.some ({ P::ArpMode, P::ArpStyle, P::SeqDir, P::ArpRate, P::ArpOctaves, P::ArpSwing, P::ArpGate, P::ArpSync, P::ArpBpm, P::ArpDensity, P::KeySource, P::KeyRoot, P::KeyScale, P::KeySnap }); if (t % 40 == 0) o.head.bpm.store (60.0 + o.rng.nextInt (140));
            } },
        { "M22", "CHD", 0, [] (Long& o) { o.set (P::ChdOn, 1.0f); o.low.store (48); o.span.store (30); o.chord.store (3); }, [] (Long& o, int) { o.some ({ P::ChdMode, P::ChdType, P::Chd6, P::Chd7, P::ChdMaj7, P::Chd9, P::Chd11, P::Chd13, P::ChdVoicing, P::ChdLead, P::ChdBass, P::ChdBassOct, P::ChdStrum, P::ChdStrumDir, P::ChdHumanize, P::ChdPerStep, P::ChdOctave, P::KeyRoot, P::KeyScale, P::KeySource }); } },
        { "M23", "MASTER", 0, [] (Long& o) { o.set (P::MstValveOn, 1.0f); }, [] (Long& o, int) { o.some ({ P::MstValveOn, P::MstAmount, P::MstCharacter, P::MstOutput, P::MstLimiter, P::MstCeiling, P::MstCircuit, P::MstColour, P::Volume }); } },
        { "M24", "Valvulas", 0, [] (Long& o) { o.set (P::MstValveOn, 1.0f); o.set (P::MstAmount, 100.0f); o.set (P::Volume, 6.0f); o.set (P::MstLimiter, 0.0f); }, [] (Long& o, int t) { o.some ({ P::MstAmount, P::MstCharacter, P::MstColour, P::FltDrive }); if (t % 6 == 0) { o.any (P::MstCircuit); o.set (P::FltOn, 1.0f); o.any (P::FltCircuit); } } },
        { "M25", "Limitador", 0, [] (Long& o) { o.set (P::MstLimiter, (float) P::LimiterTruePeak); o.set (P::MstCeiling, -1.0f); o.set (P::Volume, 12.0f); o.chord.store (12); }, [] (Long& o, int) { o.some ({ P::Volume, P::SampleGain, P::Transpose, P::Unison }); } },
        { "M26", "DIRECT", 0, [] (Long& o) { o.set (P::MstLimiter, (float) P::LimiterDirect); }, [] (Long& o, int t) { if (t % 4 == 0) { o.set (P::MstLimiter, (float) (o.rng.nextInt (4) == 0 ? o.rng.nextInt (3) : (int) P::LimiterDirect)); o.any (P::MstValveOn); } o.some ({ P::Volume, P::MstAmount, P::MstCeiling }); } },
        { "M27", "WIDTH", 0, {}, [] (Long& o, int) { o.some ({ P::Width, P::Width, P::MonoBass, P::MonoOut, P::UniWidth, P::GrainWidth }); } },
        { "M28", "Correlacion", 0, {}, [] (Long& o, int) { o.some ({ P::Width, P::MonoBass, P::Volume }); for (int k = 0; k < 8; ++k) { const auto c = o.proc->correlationNow(); if (! std::isfinite (c.value) || std::abs (c.value) > 1.0001f || ! std::isfinite (c.levelDb)) ++o.odd; const auto r = o.proc->takeMeterReading(); for (int ch = 0; ch < 2; ++ch) if (! std::isfinite (r.peak[(size_t) ch]) || r.peak[(size_t) ch] < 0.0f || ! std::isfinite (r.kMeanSquare[(size_t) ch])) ++o.odd; } } },
        { "M29", "Presets", 0, {}, [] (Long& o, int t) { if (t % 12 == 0 && ! o.proc->isLoading()) o.proc->applyFactoryPreset (o.rng.nextInt ((int) Factory::presets().size())); } },
        { "M30", "Dados", 0, {}, [] (Long& o, int t) { if (t % 6 != 0 || o.proc->isLoading()) return; switch (o.rng.nextInt (5)) { case 0: o.proc->rollFx(); break; case 1: o.proc->rollArp(); break; case 2: o.proc->rollStepFx(); break; case 3: o.proc->randomize(); break; default: o.proc->undo(); } } },
        { "M31", "Navegador", 0, [] (Long& o)
            {
                const auto root = o.dir.getChildFile ("biblioteca"); juce::MemoryBlock b; sound (o.dir, 3).loadFileAsData (b);
                for (int i = 0; i < 1500; ++i) { const auto f = root.getChildFile ("c" + juce::String (i % 60)).getChildFile ("piano " + juce::String (i) + ".wav"); f.getParentDirectory().createDirectory(); juce::MemoryBlock x (b.getData(), 20000 + (size_t) i); f.replaceWithData (x.getData(), x.getSize()); }
                browser = std::make_unique<Catalog::Catalogue>(); browser->setCacheFolder (o.dir.getChildFile ("catalogo")); browser->addLibrary (root, "Prueba", false); browser->setActive (true);
            }, [] (Long& o, int t) { Catalog::Filter f; f.text = t % 2 ? "piano " + juce::String (o.rng.nextInt (99)) : juce::String(); (void) browser->query (f); if (t % 40 == 0) browser->refreshAll(); if (t % 24 == 0 && ! o.proc->isLoading()) o.proc->loadSampleNow (o.dir.getChildFile ("biblioteca/c0/piano " + juce::String (60 * o.rng.nextInt (25)) + ".wav")); if (t % 400 == 399) { browser->setActive (false); juce::Thread::sleep (50); browser->setActive (true); } } },
        { "M32", "MIDI", 0, [] (Long& o) { o.flood.store (true); }, [] (Long& o, int t) { if (t % 40 == 0) o.set (P::Engine, (float) o.rng.nextInt (6)); if (t % 8 == 0) o.some ({ P::ExprCC, P::BendRange, P::AtAmount, P::VelAmp }); } },
        { "M33", "Sincronizacion", 0, [] (Long& o) { o.set (P::ArpOn, 1.0f); o.set (P::StepFxOn, 1.0f); o.set (P::Lfo1Sync, 1.0f); o.set (P::Lfo2Sync, 1.0f); o.proc->setFxSlotType (0, Fx::Delay); o.set (P::fxOn (0), 1.0f); }, [] (Long& o, int t) { const int k = o.rng.nextInt (8); if (k == 0) o.head.bpm.store (20.0 + o.rng.nextInt (980)); else if (k == 1) o.head.ppq.store (o.rng.nextDouble() * 4000.0 - 10.0); else if (k == 2) o.head.playing.store (! o.head.playing.load()); else if (k == 3) o.head.samples.store (o.rng.nextInt (1 << 30)); if (t % 4 == 0) o.some ({ P::Lfo1Div, P::Lfo2Div, P::ArpRate, P::ArpSync }); } },
        { "M34", "Automatizacion", 0, [] (Long& o) { o.automate.store (true); }, {} },
        { "M35", "Estados", 0, {}, [] (Long& o, int t) { if (o.proc->isLoading()) return; juce::MemoryBlock s; o.proc->getStateInformation (s); if (t % 8 == 0) o.proc->setStateInformation (s.getData(), (int) s.getSize()); else o.some ({ P::Volume, P::FltOn, P::FltFreq, P::Stretch, P::AmpR, P::Unison, P::Width }); if (t % 100 == 0) o.set (P::Engine, (float) o.rng.nextInt (6)); } },
    };
    return all;
}
}

int longRun (const juce::String& row, double seconds)
{
    const Module* module = nullptr; for (const auto& m : moduleList()) if (row == m.row) module = &m;
    if (module == nullptr) { std::printf ("no hay modulo %s\n", row.toRawUTF8()); return 2; }
   #if JUCE_WINDOWS
    timeBeginPeriod (1);
   #endif
    Long o; o.dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("larga_" + row); o.dir.createDirectory(); o.rng = juce::Random (row.hashCode64());
    o.proc->setPlayConfigDetails (o.proc->getTotalNumInputChannels(), 2, rate, block); o.proc->prepareToPlay (rate, block); o.proc->setPlayHead (&o.head);
    o.proc->loadSampleNow (sound (o.dir, 0)); bool loaded = o.wait(); o.set (P::Engine, (float) module->engine); loaded = o.wait() && loaded;
    if (module->setup) module->setup (o);
    loaded = o.wait() && loaded; (void) o.level (0.2); o.wait();
    juce::MemoryBlock first; o.proc->getStateInformation (first);
    const auto note = [&] { const float a = o.level (1.0, o.one (true)); (void) o.level (6.0, o.one (false)); return a; };
    std::array<float, 3> before {}, after {}; for (auto& v : before) v = note();
    std::printf ("larga %s %s: %.0f s a %d Hz con bloques de %d; cargado %s\nMINUTO|hora|memoria MB|asas|hilos|pico dBFS|silenciados|valores raros|bloques tarde|cargando\n", module->row, module->name, seconds, (int) rate, block, loaded ? "si" : "NO"); std::fflush (stdout);
    o.go(); const auto t0 = juce::Time::getMillisecondCounterHiRes(); double nextTick = 0.0, nextMinute = 60.0, mb2 = 0.0, mb = 0.0, most = 0.0; int tick = 0, minute = 0; long handles2 = 0, handles = 0, threads2 = 0, threads = 0; float loudest = 0.0f;
    for (;;)
    {
        o.service(); juce::Thread::sleep (10); const double now = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
        if (now >= nextTick) { nextTick = now + 0.25; if (module->tick) module->tick (o, tick); ++tick; }
        if (now < nextMinute && now < seconds) continue;
        ++minute; nextMinute += 60.0; mb = memoryMB(); most = std::max (most, mb); const auto r = programResources(); handles = r[0]; threads = r[1]; if (minute == 2) { mb2 = mb; handles2 = handles; threads2 = threads; }
        const float peak = o.peak.exchange (0.0f); loudest = std::max (loudest, peak);
        std::printf ("%d|%s|%.0f|%ld|%ld|%.1f|%d|%d|%d|%s\n", minute, juce::Time::getCurrentTime().toString (false, true).toRawUTF8(), mb, handles, threads, (double) juce::Decibels::gainToDecibels (peak, -200.0f), (int) o.proc->nonFiniteBlocks.load(), o.odd.load(), o.late.load(), o.proc->isLoading() ? "si" : "no"); std::fflush (stdout);
        if (now >= seconds || mb > 6000.0) break;
    }
    const double lasted = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
    o.halt(); o.flood.store (false); o.automate.store (false);
    const bool ends = o.wait(); o.set (P::LoopPlay, 0.0f); o.set (P::ArpLatch, 0.0f); o.set (P::ChdOn, 0.0f); o.service();
    const float quiet = o.level (35.0, o.up());
    o.proc->setStateInformation (first.getData(), (int) first.getSize()); const bool again = o.wait(); o.head.bpm.store (120.0); o.head.playing.store (true); (void) o.level (6.0, o.up()); o.wait();
    const float quiet2 = o.level (5.0); for (auto& v : after) v = note();
    const auto mean = [] (const std::array<float, 3>& x) { return (x[0] + x[1] + x[2]) / 3.0f; }; const auto name = "larga " + juce::String (module->row) + " " + module->name + ": ";
    const int silenced = (int) o.proc->nonFiniteBlocks.load();
    check (silenced == 0 && o.odd.load() == 0 && lasted >= seconds - 1.0 && loaded && ends && again, name + "aguanta sin valores imposibles ni cargas sin fin", juce::String (juce::roundToInt (lasted)) + " s, " + juce::String (o.made.load() / 48000) + " s de sonido, " + juce::String (tick) + " cambios, pico " + juce::String (juce::Decibels::gainToDecibels (loudest, -200.0f), 1) + " dBFS, silenciados " + juce::String (silenced) + ", raros " + juce::String (o.odd.load()) + (ends && again ? "" : ", NO acaba de cargar"));
    check (minute < 5 || (mb - mb2 < 150.0 && handles - handles2 < 50 && threads - threads2 < 5), name + "memoria, asas e hilos", "del minuto 2 al ultimo: " + juce::String (juce::roundToInt (mb2)) + " -> " + juce::String (juce::roundToInt (mb)) + " MB (lo mas " + juce::String (juce::roundToInt (most)) + "), asas " + juce::String (handles2) + " -> " + juce::String (handles) + ", hilos " + juce::String (threads2) + " -> " + juce::String (threads));
    check (quiet2 < -90.0f, name + "en silencio con el proyecto del principio", juce::String (quiet2, 1) + " dBFS (35 s despues de soltar, con lo ultimo que habia puesto: " + juce::String (quiet, 1) + ")");
    check (std::abs (mean (before) - mean (after)) < 2.0f, name + "la misma nota suena igual que al principio", juce::String (mean (before), 2) + " -> " + juce::String (mean (after), 2) + " dBFS");
    std::printf ("[DATO] %sbloques tarde %d de %lld (equipo ocupado: no vale como medida de tiempo)\n", name.toRawUTF8(), o.late.load(), (long long) (o.made.load() / block)); std::fflush (stdout);
    o.proc->setPlayHead (nullptr);
    const double stopped = memoryMB(); o.proc.reset(); juce::Thread::sleep (500);
    std::printf ("[DATO] %smemoria al parar %.0f MB, con Reanima cerrado %.0f\n", name.toRawUTF8(), stopped, memoryMB()); std::fflush (stdout);
   #if JUCE_WINDOWS
    timeEndPeriod (1);
   #endif
    return 0;
}

//==================================================================================================
namespace
{
void prepare (Long& o, const juce::String& folder)
{
    o.dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (folder); o.dir.createDirectory(); o.rng = juce::Random (folder.hashCode64());
    o.proc->setPlayConfigDetails (o.proc->getTotalNumInputChannels(), 2, rate, 512); o.proc->prepareToPlay (rate, 512); o.proc->setPlayHead (&o.head);
    o.proc->loadSampleNow (sound (o.dir, 0)); if (! o.wait()) std::printf ("AVISO: no acaba de cargar\n");
}
// Six effects in the rack, two in each bus, STEP FX, FILTER, the matrix, the valve and the limiter
void wholeChain (Long& o)
{
    o.set (P::MstValveOn, 1.0f); o.set (P::MstAmount, 60.0f); o.set (P::MstLimiter, 1.0f); o.set (P::FltOn, 1.0f); o.set (P::FltFreq, 4000.0f);
    const int main[] = { Fx::HyperDim, Fx::Distortion, Fx::Phaser, Fx::Delay, Fx::Reverb, Fx::EQ }, bus[] = { Fx::Chorus, Fx::Compressor };
    for (int s = 0; s < P::numFxSlots; ++s)
    {
        const int k = s < P::fxMainSlots ? -1 : (s - P::fxMainSlots) % P::fxBusSlots, type = k < 0 ? main[s] : k < 2 ? bus[k] : 0;
        if (type != 0) { o.proc->setFxSlotType (s, type); o.set (P::fxOn (s), 1.0f); o.set (P::fxMix (s), 0.4f); }
    }
    o.set (P::FxBus1Send, 0.4f); o.set (P::FxBus2Send, 0.4f);
    o.set (P::M1Src, (float) P::SrcLfo1); o.set (P::M1Dst, (float) P::DstCutoff); o.set (P::M1Amt, 0.4f);
    StepFx::Pattern p; const int targets[] = { StepFx::LowPass, StepFx::Volume, StepFx::EchoTime };
    for (int lane = 0; lane < StepFx::numLanes; ++lane) { p.lane[(size_t) lane].target = targets[lane]; StepFx::generate (p, lane, o.rng); }
    o.proc->setStepFxPattern (p); o.set (P::StepFxOn, 1.0f);
}
// One line: mean, median, 99 %, 99.9 %, the worst, how many over their time, and all of it against the time of a block
void line (const juce::String& what, std::vector<float> v)
{
    if (v.empty()) { std::printf ("COSTE|%s|sin bloques\n", what.toRawUTF8()); return; }
    std::sort (v.begin(), v.end()); double sum = 0.0; int over = 0; const double have = block / rate * 1.0e6; for (const float x : v) { sum += x; over += x > have ? 1 : 0; }
    const auto at = [&] (double q) { return (double) v[(size_t) std::min ((double) v.size() - 1.0, q * (double) v.size())]; }; const double mean = sum / (double) v.size();
    std::printf ("COSTE|%s|%d|%d|%d|%.1f|%.1f|%.1f|%.1f|%.1f|%d|%.1f|%.1f\n", what.toRawUTF8(), (int) rate, block, (int) v.size(), mean, at (0.5), at (0.99), at (0.999), (double) v.back(), over, 100.0 * mean / have, 100.0 * at (0.999) / have); std::fflush (stdout);
}
// At the pace of a clock, moving the controls or not
void paced (Long& o, const juce::String& what, double seconds, const Module* moving = nullptr)
{
    o.took.assign ((size_t) (seconds * rate / block) + 4096, 0.0f); o.tookN.store (0); o.go();
    const auto t0 = juce::Time::getMillisecondCounterHiRes(); double next = 0.0; int tick = 0;
    for (;;)
    {
        o.service(); juce::Thread::sleep (10); const double now = (juce::Time::getMillisecondCounterHiRes() - t0) * 0.001;
        if (moving != nullptr && moving->tick && now >= next) { next = now + 0.25; moving->tick (o, tick++); }
        if (now >= seconds) break;
    }
    o.halt(); const int n = o.tookN.load(), first = std::min (n, (int) (0.5 * rate / block));     // (the first half second warms up)
    line (what, { o.took.begin() + first, o.took.begin() + n }); o.wait();
}
// As fast as it goes, from this thread, with these keys held
void flatOut (Long& o, const juce::String& what, double seconds, int notes)
{
    std::vector<float> v; const int blocks = (int) (seconds * rate / block); v.reserve ((size_t) blocks); Audio buf (std::max (4, o.proc->getTotalNumInputChannels()), block);
    for (int b = -16; b < blocks; ++b)
    {
        juce::MidiBuffer m; if (b == -16) { m = o.up(); for (int k = 0; k < notes; ++k) { const int n = 36 + k * 2; m.addEvent (Midi::noteOn (1, n, (juce::uint8) 100), 2); o.down.push_back (n); } }
        buf.clear(); const auto t0 = juce::Time::getHighResolutionTicks(); o.proc->processBlock (buf, m); const double us = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1.0e6;
        if (b >= 0) v.push_back ((float) us);
        if (b % 32 == 0) o.service();
        o.advance();
    }
    line (what, std::move (v));
}
}

int costRun (const juce::String& what, double seconds)
{
   #if JUCE_WINDOWS
    timeBeginPeriod (1);
   #endif
    std::printf ("COSTE|que|Hz|bloque|bloques|media us|mediana|99 %%|99,9 %%|el peor|fuera de tiempo|media %% del tiempo|99,9 %% del tiempo\n");
    const char* engines = "ABCDEF";
    if (what == "CONTROL")
    {
        for (const int b : { 32, 64, 128 }) { block = b; Long o; prepare (o, "coste_control"); o.dummy = true; paced (o, "control", seconds); o.proc->setPlayHead (nullptr); if (o.dummySum == 0.5) std::printf ("\n"); }
    }
    else if (what == "BLOQUES")
    {
        for (int e = 0; e < 6; ++e)
        {
            for (const int whole : { 0, 1 })
                for (const double hz : { 48000.0, 44100.0 })
                {
                    rate = hz; Long o; prepare (o, "coste_bloques"); o.set (P::Engine, (float) e); o.wait(); o.chord.store (8); if (whole) wholeChain (o); o.wait();
                    for (const int b : { 32, 64, 128, 256, 512 }) if (hz == 48000.0 || b == 64) { block = b; paced (o, juce::String ("motor ") + engines[e] + (whole ? " con toda la cadena" : " solo") + ", 8 notas", seconds); }
                    o.proc->setPlayHead (nullptr);
                }
        }
    }
    else if (what == "MAPA")
    {
        for (int e = 0; e < 6; ++e)
            for (const double hz : { 48000.0, 96000.0, 192000.0 })
            {
                rate = hz; block = 512; Long o; prepare (o, "coste_mapa"); o.set (P::Engine, (float) e); o.set (P::PlayMode, 0.0f); o.set (P::EnvLock, 1.0f); o.set (P::SustainType, (float) P::SustainHold); o.set (P::AmpA, 1.0f); o.set (P::AmpS, 1.0f); o.set (P::AmpR, 50.0f); o.wait();
                for (const int whole : { 0, 1 })
                {
                    if (whole) { wholeChain (o); o.wait(); }
                    for (const int notes : { 8, 32 }) for (const int b : { 32, 64, 128, 256, 512 }) { block = b; flatOut (o, juce::String ("motor ") + engines[e] + (whole ? " con toda la cadena, " : " solo, ") + juce::String (notes) + " notas", seconds, notes); }
                }
                o.proc->setPlayHead (nullptr);
            }
    }
    else if (what == "CARGADO")
    {
        // The computer full of other people's work at normal priority: which engine makes the sound wait, and for how long (AUD-05)
        for (const bool full : { false, true })
        {
            std::atomic<bool> end { false }; std::vector<std::thread> others; std::atomic<double> sink { 0.0 };
            std::vector<std::unique_ptr<Long>> ready; block = 64; for (int e = 0; e < 6; ++e) { ready.push_back (std::make_unique<Long>()); auto& o = *ready.back(); prepare (o, "coste_cargado"); o.set (P::Engine, (float) e); o.wait(); o.chord.store (8); }     // (loaded before: the loading has the lowest turn)
            if (full) for (int i = 0; i < juce::SystemStats::getNumCpus(); ++i) others.emplace_back ([&end, &sink, i] { double x = i; while (! end.load()) for (int k = 0; k < 20000; ++k) x += std::sin (x + k); sink.store (x); });
            for (int e = 0; e < 6; ++e)
            {
                const auto only = juce::SystemStats::getEnvironmentVariable ("REANIMA_SOLO", "ABCDEF"); if (! only.containsChar (engines[e])) continue; auto& o = *ready[(size_t) e]; paced (o, juce::String ("motor ") + engines[e] + (full ? ", ordenador lleno" : ", ordenador libre"), seconds);
                int longOnes = 0; for (int i = 0; i < o.tookN.load(); ++i) longOnes += o.took[(size_t) i] > 2667.0f ? 1 : 0;
                std::printf ("LARGOS|motor %c|%s|bloques de mas de 2,67 ms: %d\n", engines[e], full ? "lleno" : "libre", longOnes); std::fflush (stdout); o.proc->setPlayHead (nullptr);
            }
            end.store (true); for (auto& t : others) t.join();
        }
    }
    else if (what == "PERFIL")
    {
       #if JUCE_WINDOWS
        for (int e = 0; e < 6; ++e)
            for (const int whole : { 0, 1 })
            {
                Long o; prepare (o, "coste_perfil"); o.set (P::Engine, (float) e); o.wait(); if (whole) wholeChain (o); o.wait();
                HANDLE me = nullptr; DuplicateHandle (GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &me, 0, FALSE, DUPLICATE_SAME_ACCESS);
                std::vector<juce::uint64> seen (200000); std::atomic<int> n { 0 }; std::atomic<bool> end { false };
                std::thread watcher ([&]
                {
                    SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
                    while (! end.load() && n.load() < (int) seen.size())
                    {
                        Sleep (1); CONTEXT c {}; c.ContextFlags = CONTEXT_CONTROL;      // (nothing here may ask for memory while the other thread is stopped)
                        if (SuspendThread (me) == (DWORD) -1) continue;
                        const bool good = GetThreadContext (me, &c) != 0; ResumeThread (me);
                        if (good) { seen[(size_t) n.load()] = (juce::uint64) c.Rip; ++n; }
                    }
                });
                block = 64; const auto name = juce::String ("motor ") + engines[e] + (whole ? " con toda la cadena" : " solo") + ", 16 notas";
                const auto t0 = juce::Time::getMillisecondCounterHiRes(); do { flatOut (o, name, 10.0, 16); } while (juce::Time::getMillisecondCounterHiRes() - t0 < seconds * 1000.0);
                end.store (true); watcher.join(); CloseHandle (me); o.proc->setPlayHead (nullptr);
                const auto base = (juce::uint64) GetModuleHandleW (nullptr); std::map<juce::uint64, int> count; for (int i = 0; i < n.load(); ++i) ++count[seen[(size_t) i]];
                std::printf ("PERFIL|%s|muestras|%d\n", name.toRawUTF8(), n.load());
                for (const auto& [at, times] : count)
                {
                    HMODULE module = nullptr; char file[MAX_PATH] = "?"; GetModuleHandleExA (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR) at, &module);
                    if ((juce::uint64) module == base) std::printf ("EN|%llx|%d\n", (unsigned long long) (at - base), times);
                    else { if (module != nullptr) GetModuleFileNameA (module, file, MAX_PATH); std::printf ("FUERA|%s|%d\n", juce::File (file).getFileName().toRawUTF8(), times); }
                }
                std::fflush (stdout);
            }
       #else
        std::printf ("solo en Windows\n");
       #endif
    }
    else
    {
        const Module* module = nullptr; for (const auto& m : moduleList()) if (what == m.row) module = &m;
        if (module == nullptr) { std::printf ("no hay modulo %s\n", what.toRawUTF8()); return 2; }
        Long o; prepare (o, "coste_" + what); const auto name = what + " " + module->name;
        paced (o, name + ": sin el", seconds * 0.5);
        o.set (P::Engine, (float) module->engine); o.wait(); if (module->setup) module->setup (o);
        o.wait(); paced (o, name + ": puesto", seconds); paced (o, name + ": moviendolo", seconds, module);
        std::printf ("[DATO] %s: silenciados %d, valores raros %d\n", name.toRawUTF8(), (int) o.proc->nonFiniteBlocks.load(), o.odd.load());
        o.flood.store (false); o.automate.store (false); o.proc->setPlayHead (nullptr);
    }
   #if JUCE_WINDOWS
    timeEndPeriod (1);
   #endif
    return 0;
}
