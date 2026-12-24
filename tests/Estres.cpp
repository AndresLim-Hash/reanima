// The stress program of the extreme audit (24-12-2026). Only synthetic sounds, made here; everything random comes from a seed,
// so that a failure can be repeated. It writes only inside the temporary folder of the process.
//
//   ReanimaEstres hilos <seconds> <seed> [instances]   the audio threads play while the message thread does what users and hosts do
//   ReanimaEstres rt <seconds> <seed>                  every block inside a [[clang::nonblocking]] call (for RealtimeSanitizer)
//   ReanimaEstres caos <seed> <rounds>                 one thread: parameters, MIDI, damaged projects and files; afterwards the
//                                                      processor must sound as one just opened
//   ReanimaEstres archivos <seed> <files>              damaged audio files alone
//
// The exit code is the number of failures (up to 100).

#include "Params.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FactoryPresets.h"
#include "FxRack.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>

#if defined (__clang__) && defined (__has_cpp_attribute)
 #if __has_cpp_attribute (clang::nonblocking)
  #define NONBLOCKING [[clang::nonblocking]]
 #endif
#endif
#ifndef NONBLOCKING
 #define NONBLOCKING
#endif

void check (bool ok, const juce::String& what, const juce::String& detail);
void confirm (const juce::String& which, const juce::File& sounds);     // Confirma.cpp

namespace { int checks = 0, failures = 0; }

void check (bool ok, const juce::String& what, const juce::String& detail)
{
    ++checks;
    failures += ok ? 0 : 1;
    std::printf ("[%s] %s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8(), detail.toRawUTF8());
    std::fflush (stdout);
}

namespace
{
using Audio = juce::AudioBuffer<float>;

//==============================================================================
// Sounds
enum Material { Pluck, Sine, Saw, Noise, Kick, Loop, Pad, AntiPhase, Dc, Silence, Clipped, Impulse, OneSample, Tiny, Quiet, Voice, NumMaterials };
const char* materialNames[] = { "pluck", "sine", "saw", "noise", "kick", "loop", "pad", "antiphase", "dc", "silence", "clipped", "impulse",
                                "one_sample", "tiny", "quiet", "voice" };

Audio makeSound (int material, double rate, juce::Random& rng)
{
    const double seconds = material == Loop ? 2.0 : material == Pad ? 3.0 : material == Kick ? 0.5 : 1.2;
    const int n = material == OneSample ? 1 : material == Tiny ? 2 + rng.nextInt (60) : (int) (seconds * rate);
    Audio a (2, n);
    a.clear();
    const double hz = 55.0 * std::pow (2.0, rng.nextInt (37) / 12.0);
    const double w = juce::MathConstants<double>::twoPi * hz / rate;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        double l = 0.0, r = 0.0;
        switch (material)
        {
            case Pluck: case Quiet:
                for (int h = 1; h <= 12 && h * hz < 0.45 * rate; ++h)
                    l += std::sin (w * h * i) * std::exp (-t * (2.0 + h)) / h;
                l *= material == Quiet ? 0.0008 : 0.45;  r = l;  break;
            case Sine: case AntiPhase: l = 0.5 * std::sin (w * i); r = material == AntiPhase ? -l : l; break;
            case Saw: case Clipped:
                for (int h = 1; h <= 30 && h * hz < 0.45 * rate; ++h)
                    l += std::sin (w * h * i) / h;
                l = material == Clipped ? juce::jlimit (-1.0, 1.0, l * 4.0) : l * 0.35;  r = l;  break;
            case Noise: l = 0.4 * (rng.nextDouble() * 2.0 - 1.0); r = 0.4 * (rng.nextDouble() * 2.0 - 1.0); break;
            case Kick: l = r = 0.9 * std::sin (juce::MathConstants<double>::twoPi * (50.0 * t + 12.0 * (1.0 - std::exp (-t * 40.0)))) * std::exp (-t * 9.0); break;
            case Loop:
            {
                const double beat = std::fmod (t, 0.25);
                l = 0.7 * std::exp (-beat * 30.0) * (rng.nextDouble() * 2.0 - 1.0) + 0.4 * std::sin (w * i) * std::exp (-beat * 12.0);
                r = l * 0.8;
                break;
            }
            case Pad:
                for (const double d : { 0.997, 1.0, 1.003 })
                    { l += 0.15 * std::sin (w * d * i); r += 0.15 * std::sin (w * d * i + d); }
                { const double e = std::min ({ 1.0, t * 2.0, (seconds - t) * 2.0 }); l *= e; r *= e; }
                break;
            case Dc: l = r = 0.5; break;
            case Impulse: l = r = i == n / 3 ? 1.0 : 0.0; break;
            case OneSample: case Tiny: l = r = 0.7; break;
            case Voice:
                for (int h = 1; h <= 40 && h * hz < 0.45 * rate; ++h)
                {
                    const double f = h * hz;
                    const double shape = std::exp (-std::pow ((f - 700.0) / 250.0, 2.0)) + 0.6 * std::exp (-std::pow ((f - 1200.0) / 300.0, 2.0)) + 0.15 / h;
                    l += 0.25 * shape * std::sin (w * h * i + 0.15 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t) * h);
                }
                r = l;
                break;
            default: break;
        }
        a.setSample (0, i, (float) l);
        a.setSample (1, i, (float) r);
    }
    return a;
}

juce::File writeWav (const juce::File& f, const Audio& a, double rate, int channels = 2)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());
    juce::WavAudioFormat wav;
    if (std::unique_ptr<juce::AudioFormatWriter> writer { wav.createWriterFor (stream.get(), rate, (unsigned) channels, 24, {}, 0) })
    {
        stream.release();
        writer->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
    }
    return f;
}

struct Folder
{
    juce::File dir;
    std::vector<juce::File> files;
    explicit Folder (juce::int64 seed)
    {
        dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("reanima_estres", {}, false);
        dir.createDirectory();
        juce::Random rng (seed);
        const double rates[] = { 44100.0, 48000.0, 22050.0, 96000.0 };
        for (int m = 0; m < NumMaterials; ++m)
        {
            const double rate = rates[m % 4];
            files.push_back (writeWav (dir.getChildFile (juce::String (materialNames[m]) + ".wav"), makeSound (m, rate, rng), rate, m % 5 == 4 ? 1 : 2));
        }
        dir.getChildFile ("presets").createDirectory();
    }
    ~Folder() { dir.deleteRecursively(); }
};

//==============================================================================
// A host's transport: it runs, stops, jumps, loops and changes tempo.
struct Transport : juce::AudioPlayHead
{
    std::atomic<double> bpm { 120.0 }, ppq { 0.0 };
    std::atomic<bool> playing { false }, looping { false }, silent { false };
    std::atomic<juce::int64> samples { 0 };
    juce::Optional<PositionInfo> getPosition() const override
    {
        if (silent.load())
            return {};
        PositionInfo p;
        p.setBpm (bpm.load());
        p.setPpqPosition (ppq.load());
        p.setPpqPositionOfLastBarStart (std::floor (ppq.load() / 4.0) * 4.0);
        p.setTimeSignature (TimeSignature { 4, 4 });
        p.setTimeInSamples (samples.load());
        p.setIsPlaying (playing.load());
        p.setIsLooping (looping.load());
        if (looping.load())
            p.setLoopPoints (LoopPoints { 0.0, 4.0 });
        return p;
    }
    void advance (int n, double rate, juce::Random& rng)       // audio thread
    {
        if (rng.nextInt (400) == 0) playing = ! playing.load();
        if (rng.nextInt (900) == 0) ppq = rng.nextInt (6) == 0 ? -4.0 * rng.nextDouble() : rng.nextInt (3) == 0 ? 100000.0 * rng.nextDouble() : 16.0 * rng.nextDouble();
        if (rng.nextInt (700) == 0) bpm = rng.nextInt (5) == 0 ? (rng.nextBool() ? 1.0 : 999.0) : 60.0 + 120.0 * rng.nextDouble();
        if (rng.nextInt (700) == 0) looping = ! looping.load();
        if (rng.nextInt (3000) == 0) silent = ! silent.load();
        if (! playing.load())
            return;
        double next = ppq.load() + n / rate * bpm.load() / 60.0;
        if (looping.load() && next >= 4.0 && next < 8.0)
            next -= 4.0;
        ppq = next;
        samples = samples.load() + n;
    }
};

void randomMidi (juce::MidiBuffer& midi, int n, juce::Random& rng, float density)
{
    const auto at = [&] { return rng.nextInt (std::max (1, n)); };
    for (int k = 0; k < 3; ++k)
    {
        if (rng.nextFloat() > density)
            continue;
        const int ch = rng.nextInt (4) == 0 ? 1 + rng.nextInt (16) : 1;
        const int note = rng.nextInt (8) == 0 ? rng.nextInt (128) : 36 + rng.nextInt (60);
        switch (rng.nextInt (16))
        {
            case 0: case 1: case 2: case 3: midi.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) (1 + rng.nextInt (127))), at()); break;
            case 4: case 5: case 6: case 7: case 8: midi.addEvent (juce::MidiMessage::noteOff (ch, note), at()); break;
            case 9: midi.addEvent (juce::MidiMessage::pitchWheel (ch, rng.nextInt (16384)), at()); break;
            case 10: midi.addEvent (juce::MidiMessage::controllerEvent (ch, rng.nextInt (3) == 0 ? 64 : rng.nextInt (128), rng.nextInt (128)), at()); break;
            case 11: midi.addEvent (juce::MidiMessage::channelPressureChange (ch, rng.nextInt (128)), at()); break;
            case 12: midi.addEvent (juce::MidiMessage::aftertouchChange (ch, note, rng.nextInt (128)), at()); break;
            case 13: midi.addEvent (juce::MidiMessage::programChange (ch, rng.nextInt (128)), at()); break;
            case 14:
            {
                // the same note struck again at the end of the last one, in either order
                const int s = at();
                if (rng.nextBool()) { midi.addEvent (juce::MidiMessage::noteOff (ch, note), s); midi.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) 90), s); }
                else { midi.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) 90), s); midi.addEvent (juce::MidiMessage::noteOff (ch, note), std::min (n - 1, s + 1)); }
                break;
            }
            default: if (rng.nextInt (6) == 0) midi.addEvent (rng.nextBool() ? juce::MidiMessage::allNotesOff (ch) : juce::MidiMessage::allSoundOff (ch), at()); break;
        }
    }
}

// A value anywhere in its range, with its extremes often.
void randomParameter (ReanimaProcessor& proc, juce::Random& rng)
{
    const auto& params = proc.getParameters();
    auto* q = params[rng.nextInt (params.size())];
    const float v = rng.nextInt (4) == 0 ? (rng.nextBool() ? 0.0f : 1.0f) : rng.nextFloat();
    q->beginChangeGesture();
    q->setValueNotifyingHost (v);
    q->endChangeGesture();
}

void setPlain (ReanimaProcessor& proc, int id, float v)
{
    if (auto* q = proc.apvts.getParameter (P::defs()[(size_t) id].id))
        q->setValueNotifyingHost (q->convertTo0to1 (v));
}

bool waitLoaded (ReanimaProcessor& proc, int ms = 60000)
{
    const auto t0 = juce::Time::getMillisecondCounter();
    while (proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < (juce::uint32) ms)
    {
        juce::Thread::sleep (2);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    return ! proc.isLoading();
}

// What a block may not do, whatever is asked: a NaN or infinite value, or a level nobody could have wanted.
struct Watch
{
    std::atomic<long> blocks { 0 }, bad { 0 };
    std::atomic<float> loudest { 0.0f };
    void look (const Audio& b)
    {
        float peak = 0.0f;
        bool ok = true;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = b.getSample (ch, i);
                ok = ok && std::isfinite (v);
                peak = std::max (peak, std::abs (v));
            }
        ++blocks;
        bad += ok ? 0 : 1;
        if (ok && peak > loudest.load())
            loudest = peak;
    }
};

void audioCall (ReanimaProcessor& proc, Audio& b, juce::MidiBuffer& m) noexcept NONBLOCKING
{
    proc.processBlock (b, m);
}

//==============================================================================
struct Instance
{
    ReanimaProcessor proc;
    Transport transport;
    Watch watch;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::atomic<bool> run { true }, paused { false }, parked { false };
    std::atomic<int> block { 256 };
    double rate = 48000.0;
    std::thread audio;

    void start (juce::int64 seed, bool flatOut)
    {
        proc.setPlayHead (&transport);
        audio = std::thread ([this, seed, flatOut]
        {
            juce::Random rng (seed);
            Audio buf (4, 8192);
            while (run.load())
            {
                if (paused.load())
                {
                    parked = true;
                    std::this_thread::sleep_for (std::chrono::milliseconds (1));
                    continue;
                }
                parked = false;
                const int whole = block.load();
                const int n = rng.nextInt (12) == 0 ? 1 + rng.nextInt (whole) : whole;     // hosts split blocks at automation
                Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), n);
                view.clear();
                juce::MidiBuffer midi;
                randomMidi (midi, n, rng, 0.15f);
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                audioCall (proc, view, midi);
                watch.look (view);
                transport.advance (n, rate, rng);
                const double left = 1000.0 * n / rate - (juce::Time::getMillisecondCounterHiRes() - t0);
                if (! flatOut && left > 0.0)
                    std::this_thread::sleep_for (std::chrono::microseconds ((int) (left * 1000.0)));
                else
                    std::this_thread::yield();
            }
        });
    }
    void pause (bool on)
    {
        paused = on;
        while (on && ! parked.load())
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }
    void prepare (double r, int b)
    {
        rate = r;
        block = b;
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, r, b);
        proc.prepareToPlay (r, b);
    }
    ~Instance()
    {
        run = false;
        if (audio.joinable())
            audio.join();
        if (editor != nullptr)
            proc.editorBeingDeleted (editor.get());
        editor.reset();
        proc.setPlayHead (nullptr);
    }
};

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

int threads (double seconds, juce::int64 seed, int howMany)
{
    std::printf ("hilos: %.0f s, semilla %lld, %d instancias\n", seconds, (long long) seed, howMany);
    Folder folder (seed);
    juce::Random rng (seed);
    std::vector<std::unique_ptr<Instance>> all;
    const auto add = [&]
    {
        auto x = std::make_unique<Instance>();
        x->proc.setPresetFolder (folder.dir.getChildFile ("presets"));
        x->prepare (48000.0, 256);
        x->proc.loadSampleNow (folder.files[(size_t) rng.nextInt (4)]);
        x->start (seed + (juce::int64) rng.nextInt (100000), false);
        all.push_back (std::move (x));
    };
    for (int i = 0; i < howMany; ++i)
        add();

    const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };
    const int sizes[] = { 32, 64, 128, 256, 512, 1024 };
    std::array<int, 14> done {};
    long badBefore = 0, blocks = 0, silencedBefore = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while ((juce::Time::getMillisecondCounterHiRes() - t0) * 0.001 < seconds)
    {
        auto& x = *all[(size_t) rng.nextInt ((int) all.size())];
        auto& proc = x.proc;
        const int op = rng.nextInt ((int) done.size());
        ++done[(size_t) op];
        switch (op)
        {
            case 0: case 1: for (int k = 0; k < 10; ++k) randomParameter (proc, rng); break;
            case 2: proc.applyFactoryPreset (rng.nextInt ((int) Factory::presets().size())); break;
            case 3: rng.nextBool() ? (void) proc.rollFx() : (void) proc.rollStepFx(); break;
            case 4: rng.nextBool() ? (void) proc.rollArp() : proc.randomize(); break;
            case 5: for (int k = rng.nextInt (6); k >= 0; --k) rng.nextBool() ? proc.undo() : proc.redo(); break;
            case 6:
            {
                juce::MemoryBlock state;
                proc.getStateInformation (state);
                auto& other = *all[(size_t) rng.nextInt ((int) all.size())];      // as a track copied onto another
                other.proc.setStateInformation (state.getData(), (int) state.getSize());
                break;
            }
            case 7: proc.loadSample (folder.files[(size_t) rng.nextInt ((int) folder.files.size())]); break;
            case 8:
                if (x.editor == nullptr)
                    x.editor.reset (proc.createEditorAndMakeActive());
                else if (rng.nextBool())
                    x.editor->setSize (900 + rng.nextInt (900), 560 + rng.nextInt (500));
                else
                {
                    proc.editorBeingDeleted (x.editor.get());
                    x.editor.reset();
                }
                break;
            case 9:
            {
                auto p = proc.seqPattern();
                p.value[(size_t) rng.nextInt ((int) p.value.size())][(size_t) rng.nextInt (16)] = (float) rng.nextInt (8);
                proc.setSeqPattern (p);
                break;
            }
            case 10:
                if (const auto s = proc.getSample(); s != nullptr && s->length > 4000 && ! proc.isLoading())
                {
                    const int a = rng.nextInt (s->length / 2), b = a + 1000 + rng.nextInt (s->length / 2 - 1000);
                    using E = ReanimaProcessor::Edit;
                    const E kinds[] = { E::Reverse, E::FadeIn, E::FadeOut, E::Normalize, E::Gain, E::Silence, E::Trim, E::SeamlessLoop };
                    proc.edit (kinds[rng.nextInt (8)], a, b, -3.0f);
                }
                break;
            case 11:
                x.pause (true);
                proc.releaseResources();
                x.prepare (rates[rng.nextInt (5)], sizes[rng.nextInt (6)]);
                x.pause (false);
                break;
            case 12:
                // a track deleted and another made, whatever its instance was doing
                if (all.size() > 1 || howMany == 1)
                {
                    const auto which = (size_t) rng.nextInt ((int) all.size());
                    blocks += all[which]->watch.blocks.load();
                    badBefore += all[which]->watch.bad.load();
                    silencedBefore += (long) all[which]->proc.nonFiniteBlocks.load();
                    all.erase (all.begin() + (std::ptrdiff_t) which);
                    add();
                }
                break;
            default:
                proc.previewFile (folder.files[(size_t) rng.nextInt ((int) folder.files.size())]);
                if (rng.nextBool())
                    proc.stopPreview();
                proc.noteUserChange();
                break;
        }
        pump (1 + rng.nextInt (25));
    }
    long bad = badBefore, silenced = silencedBefore;
    float loudest = 0.0f;
    for (auto& x : all)
    {
        blocks += x->watch.blocks.load();
        bad += x->watch.bad.load();
        silenced += (long) x->proc.nonFiniteBlocks.load();
        loudest = std::max (loudest, x->watch.loudest.load());
    }
    all.clear();
    juce::String ops;
    for (const int d : done)
        ops << d << " ";
    check (bad == 0 && silenced == 0, "hilos: ni un bloque con NaN o infinito, ni silenciado por ello",
           juce::String (blocks) + " bloques, " + juce::String (bad) + " malos, " + juce::String (silenced) + " silenciados; pico " + juce::String (loudest, 2) + "; operaciones " + ops);
    return failures;
}

//==============================================================================
int realtime (double seconds, juce::int64 seed)
{
    std::printf ("rt: %.0f s, semilla %lld\n", seconds, (long long) seed);
    Folder folder (seed);
    juce::Random rng (seed);
    ReanimaProcessor proc;
    Transport transport;
    Watch watch;
    proc.setPlayHead (&transport);
    proc.setPresetFolder (folder.dir.getChildFile ("presets"));
    proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, 48000.0, 128);
    proc.prepareToPlay (48000.0, 128);
    proc.loadSampleNow (folder.files[0]);
    waitLoaded (proc);
    Audio buf (4, 128);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    int round = 0;
    while ((juce::Time::getMillisecondCounterHiRes() - t0) * 0.001 < seconds)
    {
        // each engine in turn, with a factory preset, dice or parameters anywhere
        if (round % 4 == 0) proc.applyFactoryPreset (rng.nextInt ((int) Factory::presets().size()));
        if (round % 4 == 1) for (int k = 0; k < 30; ++k) randomParameter (proc, rng);
        if (round % 4 == 2) proc.loadSampleNow (folder.files[(size_t) rng.nextInt ((int) folder.files.size())]);
        if (round % 4 == 3) setPlain (proc, P::Engine, (float) rng.nextInt (6));
        waitLoaded (proc);
        ++round;
        for (int b = 0; b < 300; ++b)
        {
            Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), 128);
            view.clear();
            juce::MidiBuffer midi;
            randomMidi (midi, 128, rng, 0.25f);
            if (b % 16 == 0)
                randomParameter (proc, rng);       // the host's automation, outside the watched call
            audioCall (proc, view, midi);
            watch.look (view);
            transport.advance (128, 48000.0, rng);
            if (b % 10 == 0)
                proc.serviceMessageThread();
        }
    }
    proc.setPlayHead (nullptr);
    check (watch.bad.load() == 0 && proc.nonFiniteBlocks.load() == 0, "rt: sin NaN ni infinitos",
           juce::String (watch.blocks.load()) + " bloques en " + juce::String (round) + " rondas");
    return failures;
}

//==============================================================================
// Damage, as a disk or another program may do it.
juce::MemoryBlock damaged (const juce::MemoryBlock& good, juce::Random& rng, juce::String& how)
{
    juce::MemoryBlock b (good);
    const int size = (int) b.getSize();
    if (size == 0)
        return b;
    switch (rng.nextInt (7))
    {
        case 0: b.setSize ((size_t) rng.nextInt (size)); how = "cortado a " + juce::String (b.getSize()); break;
        case 1: { const int k = 1 + rng.nextInt (20); for (int i = 0; i < k; ++i) b[(size_t) rng.nextInt (size)] ^= (char) (1 << rng.nextInt (8)); how = juce::String (k) + " bits cambiados"; break; }
        case 2: { const int k = 1 + rng.nextInt (20); for (int i = 0; i < k; ++i) b[(size_t) rng.nextInt (std::min (size, 256))] = (char) rng.nextInt (256); how = "cabecera con " + juce::String (k) + " bytes al azar"; break; }
        case 3: { const int at = rng.nextInt (size), len = std::min (size - at, 1 + rng.nextInt (4096)); std::fill_n ((char*) b.getData() + at, len, (char) 0); how = "ceros en " + juce::String (at); break; }
        case 4: { const int at = rng.nextInt (size), len = std::min (size - at, 1 + rng.nextInt (4096)); std::fill_n ((char*) b.getData() + at, len, (char) 0xff); how = "0xFF en " + juce::String (at); break; }
        case 5: { juce::MemoryBlock t (b); b.append (t.getData(), (size_t) rng.nextInt (size)); how = "repetido"; break; }
        default: { b.setSize ((size_t) (64 + rng.nextInt (5000))); for (size_t i = 0; i < b.getSize(); ++i) b[i] = (char) rng.nextInt (256); how = "ruido"; break; }
    }
    return b;
}

// A value of a project's XML made odd: numbers out of range, not numbers, texts where a number goes, very long ones.
juce::String oddValue (juce::Random& rng)
{
    const juce::StringArray odd { "nan", "inf", "-inf", "1e300", "-1e300", "1e-320", "-1", "2147483648", "-2147483649", "99999999999999999999", "", "true",
                                  "0x7fffffff", ";;;;", "-0.0", "NaN(ind)", "\xc3\xb1\xe2\x99\xa5" };
    if (rng.nextInt (30) == 0)
        return juce::String::repeatedString ("9,", 20000);
    return juce::String::fromUTF8 (odd[rng.nextInt (odd.size())].toRawUTF8());
}

int oddify (juce::XmlElement& e, juce::Random& rng, float amount)
{
    int n = 0;
    for (int i = 0; i < e.getNumAttributes(); ++i)
        if (rng.nextFloat() < amount)
        {
            e.setAttribute (e.getAttributeName (i), oddValue (rng));
            ++n;
        }
    for (auto* c = e.getFirstChildElement(); c != nullptr;)
    {
        auto* next = c->getNextElement();
        n += oddify (*c, rng, amount);
        if (rng.nextFloat() < amount * 0.3f)
        {
            if (rng.nextBool())
                e.removeChildElement (c, true);
            else
                e.addChildElement (new juce::XmlElement (*c));
            ++n;
        }
        c = next;
    }
    return n;
}

// The sound of a state in a processor: 3 seconds with two notes, the way a host opens a project and plays it.
Audio soundOf (ReanimaProcessor& proc, const juce::MemoryBlock& state, double rate, int block)
{
    proc.setPlayHead (nullptr);
    proc.releaseResources();
    proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, rate, block);
    proc.prepareToPlay (rate, block);
    proc.setStateInformation (state.getData(), (int) state.getSize());
    waitLoaded (proc);
    Audio quiet (4, block);
    const auto run = [&] (Audio& b, juce::MidiBuffer& m)
    {
        Audio view (b.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), block);
        view.clear();
        proc.processBlock (view, m);
    };
    juce::MidiBuffer off;
    for (int ch = 1; ch <= 16; ++ch)
    {
        off.addEvent (juce::MidiMessage::controllerEvent (ch, 64, 0), 0);
        off.addEvent (juce::MidiMessage::allSoundOff (ch), 0);
        off.addEvent (juce::MidiMessage::pitchWheel (ch, 8192), 0);
        off.addEvent (juce::MidiMessage::channelPressureChange (ch, 0), 0);
        off.addEvent (juce::MidiMessage::controllerEvent (ch, 1, 0), 0);
        off.addEvent (juce::MidiMessage::controllerEvent (ch, 2, 0), 0);
    }
    run (quiet, off);
    proc.prepareToPlay (rate, block);
    const int blocks = (int) (3.0 * rate / block);
    Audio out (2, blocks * block);
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer m;
        if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        if (b == blocks / 3) m.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 80), 3);
        if (b == blocks / 2) { m.addEvent (juce::MidiMessage::noteOff (1, 60), 0); m.addEvent (juce::MidiMessage::noteOff (1, 67), 0); }
        run (quiet, m);
        if (b % 8 == 0)
            proc.serviceMessageThread();
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, b * block, quiet, ch, 0, block);
    }
    return out;
}

double levelDb (const Audio& a)
{
    double e = 0.0;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        for (int i = 0; i < a.getNumSamples(); ++i)
            e += (double) a.getSample (ch, i) * a.getSample (ch, i);
    return 10.0 * std::log10 (e / std::max (1, a.getNumSamples() * a.getNumChannels()) + 1.0e-20);
}

int chaos (juce::int64 seed, int rounds)
{
    std::printf ("caos: semilla %lld, %d rondas\n", (long long) seed, rounds);
    Folder folder (seed);
    juce::Random rng (seed);
    ReanimaProcessor proc;
    Transport transport;
    proc.setPresetFolder (folder.dir.getChildFile ("presets"));
    const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 32000.0, 8000.0 };
    const int sizes[] = { 1, 16, 32, 63, 64, 128, 256, 441, 512, 1024, 2048, 4096 };

    for (int round = 0; round < rounds; ++round)
    {
        const double rate = rates[rng.nextInt (8)];
        const int block = sizes[rng.nextInt (12)];
        juce::String log;
        log << "ronda " << round << " " << rate << "/" << block;
        proc.setPlayHead (&transport);
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, rate, block);
        proc.prepareToPlay (rate, block);
        Watch watch;
        const long silencedBefore = (long) proc.nonFiniteBlocks.load();
        Audio buf (4, 8192);
        const auto play = [&] (double secs)
        {
            for (double done = 0.0; done < secs;)
            {
                // sometimes a block larger than prepared (some hosts do), of one sample, or empty
                const int k = rng.nextInt (40);
                const int n = k == 0 ? std::min (8192, block * 3) : k == 1 ? 1 : k == 2 ? 0 : block;
                Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), n);
                view.clear();
                juce::MidiBuffer midi;
                if (n > 0)
                    randomMidi (midi, n, rng, std::min (0.6f, 0.002f * (float) n));
                proc.processBlock (view, midi);
                watch.look (view);
                transport.advance (n, rate, rng);
                done += std::max (n, 1) / rate;
            }
        };

        for (int step = 0; step < 6; ++step)
        {
            const int op = rng.nextInt (seed >= 1000 ? 8 : 9);       // seeds from 1000 on: no values that are not numbers
            log << " | ";
            if (op == 0) { const int k = rng.nextInt ((int) Factory::presets().size()); log << "preset " << k; proc.applyFactoryPreset (k); }
            else if (op == 1 || op == 2) { const int k = 5 + rng.nextInt (60); log << k << " parametros"; for (int i = 0; i < k; ++i) randomParameter (proc, rng); }
            else if (op == 3) { const auto& f = folder.files[(size_t) rng.nextInt ((int) folder.files.size())]; log << "carga " << f.getFileName(); proc.loadSampleNow (f); }
            else if (op == 4 || op == 5)
            {
                juce::MemoryBlock state;
                proc.getStateInformation (state);
                if (op == 4)
                {
                    juce::String how;
                    const auto b = damaged (state, rng, how);
                    log << "proyecto " << how;
                    proc.setStateInformation (b.getData(), (int) b.getSize());
                }
                else if (auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))
                {
                    log << "proyecto con " << oddify (*xml, rng, 0.05f) << " valores imposibles";
                    juce::MemoryBlock b;
                    juce::AudioProcessor::copyXmlToBinary (*xml, b);
                    proc.setStateInformation (b.getData(), (int) b.getSize());
                }
            }
            else if (op == 6) { log << "dados"; rng.nextBool() ? (void) proc.rollFx() : (void) proc.rollArp(); }
            else if (op == 7) { log << "deshacer/rehacer"; for (int i = rng.nextInt (8); i >= 0; --i) rng.nextInt (3) > 0 ? proc.undo() : proc.redo(); }
            else
            {
                // values a host may send by mistake
                log << "valores no finitos";
                const auto& params = proc.getParameters();
                for (int i = 0; i < 3; ++i)
                {
                    const float odd[] = { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -5.0f, 7.0f };
                    params[rng.nextInt (params.size())]->setValueNotifyingHost (odd[rng.nextInt (4)]);
                }
            }
            if (rng.nextBool())
                waitLoaded (proc);
            proc.serviceMessageThread();
            const long silencedNow = (long) proc.nonFiniteBlocks.load();
            play (0.25);
            if (const long more = (long) proc.nonFiniteBlocks.load() - silencedNow; more > 0)
            {
                std::printf ("    %ld bloques silenciados en el paso %d (%s)\n", more, step, log.fromLastOccurrenceOf ("| ", false, false).toRawUTF8());
                if (const auto to = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_SALIDA", {}); to.isNotEmpty())
                {
                    juce::MemoryBlock state;
                    proc.getStateInformation (state);
                    juce::File (to).getChildFile ("estado_" + juce::String (seed) + "_" + juce::String (round) + "_" + juce::String (step) + "_" + juce::String ((int) rate) + "_" + juce::String (block) + ".bin").replaceWithData (state.getData(), state.getSize());
                }
            }
        }
        const long silenced = (long) proc.nonFiniteBlocks.load() - silencedBefore;
        check (watch.bad.load() == 0 && silenced == 0, "caos: sin NaN ni infinitos (ronda " + juce::String (round) + ")",
               juce::String (watch.blocks.load()) + " bloques, pico " + juce::String (watch.loudest.load(), 2) + (silenced > 0 ? ", " + juce::String (silenced) + " silenciados; " : "; ") + (watch.bad.load() + silenced > 0 ? log : juce::String()));
        waitLoaded (proc);

        // what is left behind: the same project in this processor and in one just opened must sound the same. Only with a preset
        // that has no chance in it (the same processor, twice, gives the same): the others cannot be compared.
        ReanimaProcessor fresh;
        fresh.setPresetFolder (folder.dir.getChildFile ("presets"));
        fresh.setPlayConfigDetails (fresh.getTotalNumInputChannels(), 2, 48000.0, 256);
        fresh.prepareToPlay (48000.0, 256);
        fresh.loadSampleNow (folder.files[(size_t) (round % 8)]);
        waitLoaded (fresh);
        juce::MemoryBlock project;
        ReanimaProcessor clean;
        Audio a, a2;
        for (int tries = 0; tries < 12; ++tries)
        {
            fresh.applyFactoryPreset (rng.nextInt ((int) Factory::presets().size()));
            fresh.serviceMessageThread();
            waitLoaded (fresh);
            fresh.getStateInformation (project);
            a = soundOf (clean, project, 48000.0, 256);
            a2 = soundOf (clean, project, 48000.0, 256);
            Audio e (a);
            for (int ch = 0; ch < 2; ++ch) e.addFrom (ch, 0, a2, ch, 0, a2.getNumSamples(), -1.0f);
            if (levelDb (a) > -60.0 && levelDb (e) - levelDb (a) < -70.0)
                break;
        }
        const auto b = soundOf (proc, project, 48000.0, 256);
        Audio d (a), d2 (a);
        for (int ch = 0; ch < 2; ++ch)
        {
            d.addFrom (ch, 0, b, ch, 0, b.getNumSamples(), -1.0f);
            d2.addFrom (ch, 0, a2, ch, 0, a2.getNumSamples(), -1.0f);
        }
        const double same = levelDb (d) - levelDb (a), chance = levelDb (d2) - levelDb (a);
        // presets with chance in them (two processors just opened differ too) cannot be compared this way
        check (std::isfinite (levelDb (b)) && (same < -60.0 || same <= chance + 6.0 || levelDb (a) < -90.0),
               "caos: tras el caos suena como uno recien abierto (ronda " + juce::String (round) + ")",
               "diferencia " + juce::String (same, 1) + " dB, el limpio consigo mismo " + juce::String (chance, 1) + " dB, nivel " + juce::String (levelDb (a), 1) + (same < -60.0 ? juce::String() : "  " + fresh.getPresetName() + "  " + log));
        if (same >= -60.0 && same > chance + 6.0 && levelDb (a) >= -90.0)
        {
            // where the difference is: a value that did not come back, or something that is not in the project
            const auto differs = [&] (const Audio& x, const char* what)
            {
                Audio y (a);
                for (int ch = 0; ch < 2; ++ch) y.addFrom (ch, 0, x, ch, 0, x.getNumSamples(), -1.0f);
                std::printf ("    %s: diferencia %.1f dB\n", what, levelDb (y) - levelDb (a));
            };
            const auto& pa = clean.getParameters();
            const auto& pb = proc.getParameters();
            for (int i = 0; i < pa.size(); ++i)
                if (! (std::abs (pa[i]->getValue() - pb[i]->getValue()) < 1.0e-6f))
                    std::printf ("    parametro %s: %f en el limpio, %f tras el caos\n", pa[i]->getName (60).toRawUTF8(), pa[i]->getValue(), pb[i]->getValue());
            juce::MemoryBlock sa, sb;
            clean.getStateInformation (sa);
            proc.getStateInformation (sb);
            if (auto xa = juce::AudioProcessor::getXmlFromBinary (sa.getData(), (int) sa.getSize()), xb = juce::AudioProcessor::getXmlFromBinary (sb.getData(), (int) sb.getSize()); xa != nullptr && xb != nullptr)
                for (int i = 0; i < std::max (xa->getNumAttributes(), xb->getNumAttributes()); ++i)
                    for (const auto& [x, y] : { std::pair (xa.get(), xb.get()), std::pair (xb.get(), xa.get()) })
                        if (i < x->getNumAttributes() && x->getAttributeValue (i) != y->getStringAttribute (x->getAttributeName (i)))
                            std::printf ("    del proyecto, %s: %s / %s\n", x->getAttributeName (i).toRawUTF8(), x->getAttributeValue (i).substring (0, 40).toRawUTF8(), y->getStringAttribute (x->getAttributeName (i)).substring (0, 40).toRawUTF8());
            differs (soundOf (proc, project, 48000.0, 256), "otra vez el mismo proyecto");
            proc.reset();
            differs (soundOf (proc, project, 48000.0, 256), "despues de reset()");
            Audio one (4, 256);
            juce::MidiBuffer m;
            for (int ch = 1; ch <= 16; ++ch) m.addEvent (juce::MidiMessage::controllerEvent (ch, 121, 0), 0);
            Audio view (one.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), 256);
            view.clear();
            proc.processBlock (view, m);
            differs (soundOf (proc, project, 48000.0, 256), "despues de «Reset All Controllers»");
            std::fflush (stdout);
        }
    }
    proc.setPlayHead (nullptr);
    return failures;
}

// A saved state that made values that are not numbers: opened in a new processor and played; then every parameter that can go
// back to its default without the fault going away goes back. What is left is what it takes.
int reduceState (const juce::File& file, double rate, int block)
{
    juce::MemoryBlock state;
    file.loadFileAsData (state);
    const auto faulty = [&] (const std::vector<float>* values)
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.setStateInformation (state.getData(), (int) state.getSize());
        waitLoaded (proc);
        if (values != nullptr)
            for (int i = 0; i < proc.getParameters().size(); ++i)
                proc.getParameters()[i]->setValueNotifyingHost ((*values)[(size_t) i]);
        proc.serviceMessageThread();
        waitLoaded (proc);
        juce::Random rng (5);
        Audio buf (4, block);
        for (double done = 0.0; done < 3.0 * rate; done += block)
        {
            Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), block);
            view.clear();
            juce::MidiBuffer midi;
            randomMidi (midi, block, rng, std::min (0.6f, 0.002f * (float) block));
            proc.processBlock (view, midi);
        }
        return proc.nonFiniteBlocks.load();
    };
    ReanimaProcessor names;
    names.setStateInformation (state.getData(), (int) state.getSize());
    waitLoaded (names);
    std::vector<float> values;
    for (auto* q : names.getParameters())
        values.push_back (q->getValue());
    const int first = faulty (&values);
    std::printf ("estado %s: %d bloques silenciados en 3 s\n", file.getFileName().toRawUTF8(), first);
    std::fflush (stdout);
    if (first == 0)
        return 0;
    // halves first, one by one at the end
    for (int size = (int) values.size() / 2; size >= 1; size /= 2)
        for (int from = 0; from < (int) values.size(); from += size)
        {
            auto tried = values;
            bool any = false;
            for (int i = from; i < std::min ((int) values.size(), from + size); ++i)
            {
                const float def = names.getParameters()[i]->getDefaultValue();
                any = any || tried[(size_t) i] != def;
                tried[(size_t) i] = def;
            }
            if (any && faulty (&tried) > 0)
                values = tried;
        }
    std::printf ("  hacen falta:\n");
    for (int i = 0; i < (int) values.size(); ++i)
        if (auto* q = names.getParameters()[i]; values[(size_t) i] != q->getDefaultValue())
            std::printf ("    %s = %s (%f)\n", q->getName (60).toRawUTF8(), q->getText (values[(size_t) i], 40).toRawUTF8(), values[(size_t) i]);
    check (false, "estado: sin valores que no son numeros", juce::String (faulty (&values)) + " bloques silenciados con lo minimo");
    return failures;
}

int files (juce::int64 seed, int count)
{
    std::printf ("archivos: semilla %lld, %d\n", (long long) seed, count);
    Folder folder (seed);
    juce::Random rng (seed);
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, 48000.0, 256);
    proc.prepareToPlay (48000.0, 256);
    proc.loadSampleNow (folder.files[0]);
    waitLoaded (proc);
    Watch watch;
    Audio buf (4, 256);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    int loaded = 0;
    for (int i = 0; i < count; ++i)
    {
        const auto& from = folder.files[(size_t) rng.nextInt ((int) folder.files.size())];
        // the same sound in another format, then damaged
        juce::File source = from;
        const int kind = rng.nextInt (4);
        if (kind > 0)
        {
            std::unique_ptr<juce::AudioFormat> format;
            if (kind == 1) format = std::make_unique<juce::FlacAudioFormat>();
            else if (kind == 2) format = std::make_unique<juce::AiffAudioFormat>();
            else format = std::make_unique<juce::OggVorbisAudioFormat>();
            if (std::unique_ptr<juce::AudioFormatReader> in { formats.createReaderFor (from) })
            {
                source = folder.dir.getChildFile ("fuente" + format->getFileExtensions()[0]);
                source.deleteFile();
                std::unique_ptr<juce::OutputStream> stream (source.createOutputStream().release());
                if (std::unique_ptr<juce::AudioFormatWriter> w { format->createWriterFor (stream.get(), in->sampleRate, in->numChannels, kind == 3 ? 32 : 16, {}, 2) })
                {
                    stream.release();
                    w->writeFromAudioReader (*in, 0, in->lengthInSamples);
                }
            }
        }
        juce::MemoryBlock good;
        source.loadFileAsData (good);
        juce::String how;
        const auto bad = damaged (good, rng, how);
        const auto file = folder.dir.getChildFile ("dano_" + juce::String (i) + source.getFileExtension());
        file.replaceWithData (bad.getData(), bad.getSize());
        const auto before = proc.nonFiniteBlocks.load();
        const long badBefore = watch.bad.load();
        proc.loadSample (file);
        const bool ended = waitLoaded (proc, 120000);
        const auto error = proc.takeLoadError();
        loaded += error.isEmpty() ? 1 : 0;
        for (int b = 0; b < 40; ++b)
        {
            Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), 256);
            view.clear();
            juce::MidiBuffer m;
            if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48 + rng.nextInt (24), (juce::uint8) 100), 0);
            if (b == 30) m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            proc.processBlock (view, m);
            watch.look (view);
        }
        if (! ended || proc.nonFiniteBlocks.load() != before || watch.bad.load() != badBefore)
            check (false, "archivo danado " + juce::String (i) + " (" + source.getFileName() + ", " + how + ")", ended ? "bloques no finitos" : "la carga no acaba");
        file.deleteFile();
    }
    check (true, "archivos: todos probados", juce::String (loaded) + " de " + juce::String (count) + " se cargaron pese al dano; pico " + juce::String (watch.loudest.load(), 2));
    return failures;
}

// AUD-02 (24-12-2026): a normal WAV whose sample rate is damaged in the header, loaded as a user would; then the plugin is
// taken out of the project. A watchdog says whether that ends.
int damagedRate (juce::uint32 rateInFile, bool alsoSave)
{
    Folder folder (1);
    auto file = folder.files[Pluck];
    if (rateInFile < 1000)              // the low rates only do harm in short files (300 to 3000 samples)
    {
        juce::Random rng (3);
        Audio cut (makeSound (Pluck, 44100.0, rng));
        cut.setSize (2, 1500, true);
        file = writeWav (folder.dir.getChildFile ("corto.wav"), cut, 44100.0);
    }
    juce::MemoryBlock data;
    file.loadFileAsData (data);
    int at = -1;
    for (int i = 0; i + 16 < (int) data.getSize() && at < 0; ++i)
        if (std::memcmp ((const char*) data.getData() + i, "fmt ", 4) == 0)
            at = i + 8 + 4;
    std::memcpy ((char*) data.getData() + at, &rateInFile, 4);
    const auto bad = folder.dir.getChildFile ("frecuencia_danada.wav");
    bad.replaceWithData (data.getData(), data.getSize());

    auto proc = std::make_unique<ReanimaProcessor>();
    proc->setPlayConfigDetails (proc->getTotalNumInputChannels(), 2, 48000.0, 256);
    proc->prepareToPlay (48000.0, 256);
    proc->loadSampleNow (folder.files[Sine]);
    waitLoaded (*proc);
    proc->loadSample (bad);
    const bool ended = waitLoaded (*proc, 15000);
    for (int i = 0; ended && i < 300; ++i)           // the analysis for all the engines goes on by itself
    {
        juce::Thread::sleep (10);
        proc->serviceMessageThread();
    }
    check (ended, "un WAV con la frecuencia danada (" + juce::String ((juce::int64) rateInFile) + ") acaba de cargarse o se rechaza",
           ended ? proc->takeLoadError() : juce::String ("sigue \"analizando\" a los 15 s"));
    if (alsoSave)
    {
        juce::String how = "guardado";
        juce::MemoryBlock state;
        try { proc->getStateInformation (state); }
        catch (const std::exception& e) { how = "EXCEPCION al guardar el proyecto: " + juce::String (e.what()); }
        check (! how.startsWith ("EXC"), "guardar el proyecto despues", how + ", " + juce::String (state.getSize()) + " bytes");
    }
    std::atomic<bool> closed { false };
    std::thread watchdog ([&]
    {
        for (int i = 0; i < 300 && ! closed.load(); ++i)
            std::this_thread::sleep_for (std::chrono::milliseconds (100));
        if (! closed.load())
        {
            std::printf ("[FAIL] quitar el plugin acaba  sigue esperando a los 30 s: el programa que lo usa se queda colgado\n");
            std::fflush (stdout);
            std::_Exit (99);
        }
    });
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    proc.reset();
    closed = true;
    watchdog.join();
    check (true, "quitar el plugin acaba", juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 0) + " ms");
    return failures;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;
    ReanimaProcessor::loadKeyboardCalibration = false;
    ReanimaProcessor::offerDemo = false;
    const juce::String mode = argc > 1 ? argv[1] : "";
    const double a = argc > 2 ? juce::String (argv[2]).getDoubleValue() : 0.0;
    const double b = argc > 3 ? juce::String (argv[3]).getDoubleValue() : 0.0;
    if (mode == "hilos")          threads (a, (juce::int64) b, argc > 4 ? juce::String (argv[4]).getIntValue() : 2);
    else if (mode == "rt")        realtime (a, (juce::int64) b);
    else if (mode == "caos")      chaos ((juce::int64) a, (int) b);
    else if (mode == "archivos")  files ((juce::int64) a, (int) b);
    else if (mode == "confirma")
    {
        Folder folder (1);
        confirm (argc > 2 ? juce::String (argv[2]) : juce::String ("todos"), folder.dir);
    }
    else if (mode == "estado")    reduceState (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2])), b, argc > 4 ? juce::String (argv[4]).getIntValue() : 256);
    else if (mode == "frecuencia") damagedRate ((juce::uint32) a, b > 0.0);
    else { std::printf ("hilos <s> <semilla> [instancias] | rt <s> <semilla> | caos <semilla> <rondas> | archivos <semilla> <n>\n"); return 101; }
    std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
    return std::min (failures, 100);
}
