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
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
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
std::array<long, 4> programResources();       // Noche.cpp
double memoryMB();
void confirm (const juce::String& which, const juce::File& sounds);     // Confirma.cpp
void combinations (const juce::File& table, int first, int rows, const juce::File& folder);     // Combina.cpp
void combinationsOfRest (const juce::File& table, int first, int rows, const juce::File& folder);     // Combina2.cpp
void zipper (int engine, int first, int last, const juce::File& dir);                                // Modulos.cpp
void zipperFx (int first, int last, const juce::File& dir);
void neutral (int engine, const juce::File& dir);
void materials (int engine, const juce::Array<juce::File>& files, const juce::File& dir);
void factory (int first, int last, const juce::File& dir);
void presetFiles (const juce::File& from, const juce::File& dir);
void prints (const juce::String& what, int first, int last, const juce::Array<juce::File>& files, const juce::File& to, const juce::File& dir);
void modules (const juce::String& which, const juce::File& dir);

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

bool waitLoaded (ReanimaProcessor& proc, int ms = 900000)
{
    // REANIMA_ESTRES_ESPERA: another limit, in seconds (what loads for ever is told from what is only slow with the sound and the engine)
    if (const int other = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_ESPERA", "0").getIntValue(); other > 0)
        ms = std::min (ms, other * 1000);
    // Servicing the messages may start an analysis (a control asked for it), and the end of one may start the next: it is over
    // when a turn of messages leaves nothing loading. (Until 24-12-2026 the warning came at once in those cases: false.)
    const auto t0 = juce::Time::getMillisecondCounter();
    int installed = 0;                              // how many analyses came while waiting: more than a few, it starts itself again
    auto before = proc.getSample();
    for (proc.serviceMessageThread(); proc.isLoading() && juce::Time::getMillisecondCounter() - t0 < (juce::uint32) ms; proc.serviceMessageThread())
    {
        juce::Thread::sleep (2);
        if (auto s = proc.getSample(); s != before) { ++installed; before = std::move (s); }
    }
    if (proc.isLoading())
    {
        if (const auto s = proc.getSample())
            std::printf ("    (%d analisis acabados mientras tanto; el puesto: para todos los motores %d, nuevos %d, al reves %d, frecuencia %.0f; inversion pedida %.3f)\n", installed, s->forAllEngines ? 1 : 0, s->modern ? 1 : 0, s->reversed ? 1 : 0,
                         s->sampleRate, proc.paramValue (P::Reverse));
        const auto now = proc.getSample();
        std::printf ("    AVISO: la carga sigue tras %d s; lo que venga ahora no vale (motor %d, sample puesto: %s, %d muestras, pico %.4f)\n", ms / 1000, (int) proc.paramValue (P::Engine),
                     now != nullptr ? now->name.toRawUTF8() : "ninguno", now != nullptr ? now->length : 0, now != nullptr ? now->peakLevel : 0.0f);     // (with 60 s and a busy computer the sample of before was compared)
        std::fflush (stdout);
    }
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
    // REANIMA_VENTANA: 1, the windows on the screen; «fuera», beside it (a trial). In a long run, a line each minute and the memory at its end
    // against the one of its second hour (N04, 28-12-2026)
    const auto onScreen = juce::SystemStats::getEnvironmentVariable ("REANIMA_VENTANA", {});
    int shown = 0, minute = 0;
    std::array<double, 14> slowest {};
    std::vector<double> memory;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while ((juce::Time::getMillisecondCounterHiRes() - t0) * 0.001 < seconds)
    {
        if ((juce::Time::getMillisecondCounterHiRes() - t0) >= 60000.0 * (minute + 1))
        {
            ++minute;
            const auto r = programResources();
            memory.push_back (memoryMB());
            int open = 0; long bad = badBefore, silenced = silencedBefore;
            for (auto& i : all) { open += i->editor != nullptr ? 1 : 0; bad += i->watch.bad.load(); silenced += (long) i->proc.nonFiniteBlocks.load(); }
            std::printf ("%d|%s|%.0f MB|asas %ld|hilos %ld|dibujo %ld|ventanas %ld|abiertas %d, enseñadas %d|malos %ld|silenciados %ld\n", minute,
                         juce::Time::getCurrentTime().toString (false, true).toRawUTF8(), memory.back(), r[0], r[1], r[2], r[3], open, shown, bad, silenced);
            std::fflush (stdout);
            if (memory.back() > 16000.0) break;
        }
        auto& x = *all[(size_t) rng.nextInt ((int) all.size())];
        auto& proc = x.proc;
        const int op = rng.nextInt ((int) done.size());
        ++done[(size_t) op];
        const auto began = juce::Time::getMillisecondCounterHiRes();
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
                {
                    x.editor.reset (proc.createEditorAndMakeActive());
                    if (onScreen.isNotEmpty() && x.editor != nullptr)       // really painted; it never takes the keyboard
                    {
                        x.editor->setTopLeftPosition (onScreen == "fuera" ? -6000 : rng.nextInt (600), rng.nextInt (200));
                        x.editor->addToDesktop (juce::ComponentPeer::windowIgnoresKeyPresses);
                        x.editor->setVisible (true);
                        ++shown;
                    }
                }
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
        const double did = juce::Time::getMillisecondCounterHiRes() - began;
        pump (1 + rng.nextInt (25));
        const double after = juce::Time::getMillisecondCounterHiRes() - began - did;
        slowest[(size_t) op] = std::max (slowest[(size_t) op], did);
        if (onScreen.isNotEmpty() && (did > 1000.0 || after > 1000.0))
        {
            std::printf ("LENTA: operacion %d, %.0f ms; la ventana despues, %.0f ms\n", op, did, after);
            std::fflush (stdout);
        }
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
    if (onScreen.isNotEmpty())
    {
        std::printf ("lo mas de cada operacion, ms:");
        for (const double m : slowest) std::printf (" %.0f", m);
        std::printf ("\n");
    }
    if (minute >= 180)
    {
        // the middle value of an hour: what is open changes from one minute to the next
        const auto middle = [&] (int from) { std::vector<double> v (memory.begin() + from, memory.begin() + from + 60); std::sort (v.begin(), v.end()); return v[30]; };
        const double early = middle (60), late = middle (minute - 60);
        check (late - early < 300.0 && memory.back() <= 16000.0, "hilos: la memoria no crece", "segunda hora " + juce::String (juce::roundToInt (early)) + " MB, ultima " + juce::String (juce::roundToInt (late)) + " MB");
    }
    else if (minute > 0 && memory.back() > 16000.0)
        check (false, "hilos: la memoria no crece", "parada a " + juce::String (juce::roundToInt (memory.back())) + " MB");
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
        // REANIMA_ESTRES_SIN_ESPERAR: as it was until 24-12-2026, when the wait did not see an analysis that only starts with the next
        // turn of messages, and notes played on while it ran (rt 300 2 ended there with a segmentation fault on Linux)
        if (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_SIN_ESPERAR", {}).isNotEmpty())
        {
            for (int i = 0; proc.isLoading() && i < 10000; ++i) { juce::Thread::sleep (2); proc.serviceMessageThread(); }      // (a silent sample never ends: CARGA-02)
            proc.serviceMessageThread();
        }
        else
            waitLoaded (proc);
        ++round;
        std::printf ("ronda %d: %s\n", round, round % 4 == 1 ? "preset" : round % 4 == 2 ? "mandos" : round % 4 == 3 ? "sample" : "motor");
        std::fflush (stdout);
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
        off.addEvent (juce::MidiMessage::controllerEvent (ch, 74, 64), 0);          // timbre: kept for good by design (see the case CC74)
        off.addEvent (juce::MidiMessage::controllerEvent (ch, 121, 0), 0);          // Reset All Controllers: the ones the random MIDI left are the player's, not the project's
        off.addEvent (juce::MidiMessage::controllerEvent (ch, 2, 0), 0);
    }
    run (quiet, off);
    // The same last note in every processor compared: with Glide the first note slides from the last one played, as it must.
    if (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_SIN_NOTA_ANTES", {}).isEmpty())
        for (int b = 0; b < (int) (2.0 * rate / block); ++b)
        {
            juce::MidiBuffer m;
            if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            if (b == (int) (0.3 * rate / block)) m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            run (quiet, m);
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

// The level of each octave from 31 Hz up: for presets with chance in them, which never sound the same twice, sample by sample.
std::array<double, 10> octaves (const Audio& a, double rate)
{
    constexpr int order = 12, size = 1 << order;
    static juce::dsp::FFT fft (order);
    std::array<double, 10> e {};
    std::vector<float> x ((size_t) size * 2);
    int windows = 0;
    for (int at = 0; at + size <= a.getNumSamples(); at += size / 2)
        for (int ch = 0; ch < 2; ++ch, ++windows)
        {
            for (int i = 0; i < size; ++i)
                x[(size_t) i] = a.getSample (ch, at + i) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));
            fft.performFrequencyOnlyForwardTransform (x.data(), true);
            for (int k = 1; k < size / 2; ++k)
            {
                const int o = (int) std::floor (std::log2 (k * rate / size / 31.25 * 1.4142));
                if (o >= 0 && o < 10) e[(size_t) o] += (double) x[(size_t) k] * x[(size_t) k];
            }
        }
    for (auto& v : e) v = 10.0 * std::log10 (v / std::max (1, windows) + 1.0e-9);
    return e;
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
            juce::MemoryBlock stateBefore;
            const auto outTo = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_SALIDA", {});
            if (outTo.isNotEmpty())
                proc.getStateInformation (stateBefore);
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
                    // REANIMA_ESTRES_PROYECTOS_SANOS: the same draws, but the project opened is the sound one (is it those values that give NaN?)
                    const juce::XmlElement sane (*xml);
                    log << "proyecto con " << oddify (*xml, rng, 0.05f) << " valores imposibles";
                    juce::MemoryBlock b;
                    juce::AudioProcessor::copyXmlToBinary (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_PROYECTOS_SANOS", {}).isEmpty() ? *xml : sane, b);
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
            // what is about to be played, written before playing it: a crash leaves it on the disk
            if (outTo.isNotEmpty())
            {
                juce::MemoryBlock state;
                proc.getStateInformation (state);
                const juce::File to (outTo);
                to.getChildFile ("ultimo_" + juce::String (seed) + ".bin").replaceWithData (state.getData(), state.getSize());
                to.getChildFile ("ultimo_" + juce::String (seed) + ".antes").replaceWithData (stateBefore.getData(), stateBefore.getSize());
                std::printf ("    [ronda %d paso %d %d/%d] %s", round, step, (int) rate, block, log.fromLastOccurrenceOf ("| ", false, false).toRawUTF8());
                for (int i = 0; i < (int) P::Count; ++i)
                    if (const float v = proc.paramValue (i); ! std::isfinite (v))
                        std::printf (" | NO ES UN NUMERO: %s = %f", P::defs()[(size_t) i].id, v);
                std::printf ("\n");
                std::fflush (stdout);
            }
            play (0.25);
            if (const long more = (long) proc.nonFiniteBlocks.load() - silencedNow; more > 0)
            {
                std::printf ("    %ld bloques silenciados en el paso %d (%s)\n", more, step, log.fromLastOccurrenceOf ("| ", false, false).toRawUTF8());
                if (outTo.isNotEmpty())
                {
                    juce::MemoryBlock state;
                    proc.getStateInformation (state);
                    const juce::File to (outTo);
                    const auto name = "estado_" + juce::String (seed) + "_" + juce::String (round) + "_" + juce::String (step) + "_" + juce::String ((int) rate) + "_" + juce::String (block);
                    to.getChildFile (name + ".bin").replaceWithData (state.getData(), state.getSize());
                    to.getChildFile (name + ".antes").replaceWithData (stateBefore.getData(), stateBefore.getSize());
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
        // what of before gets into the first sound of a project just opened: the same run again with one thing done first
        switch (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_ANTES", "0").getIntValue())
        {
            case 1: { proc.setPlayHead (nullptr); Audio q (4, 256); for (int i = 0; i < 400; ++i) { Audio v (q.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), std::min (256, block)); v.clear(); juce::MidiBuffer m; proc.processBlock (v, m); } break; }
            case 2: proc.reset(); break;
            case 3: { juce::MemoryBlock empty; ReanimaProcessor none; none.getStateInformation (empty); proc.setStateInformation (empty.getData(), (int) empty.getSize()); waitLoaded (proc); break; }
            case 4: for (int i = 0; i < 1500; ++i) { juce::Thread::sleep (10); proc.serviceMessageThread(); } break;
            case 5: proc.setPlayHead (nullptr); proc.prepareToPlay (48000.0, 256); proc.setPlayHead (nullptr); break;
            case 6: case 7: case 8:
            {
                // 6: every key pressed and let go; 7: every pedal and controller back; 8: all the notes off
                const int what = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_ANTES", "0").getIntValue();
                proc.setPlayHead (nullptr);
                Audio q (4, 256);
                const auto send = [&] (juce::MidiBuffer& m) { Audio v (q.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), std::min (256, block)); v.clear(); proc.processBlock (v, m); };
                for (int ch = 1; ch <= 16; ++ch)
                {
                    juce::MidiBuffer m, off;
                    if (what == 6) for (int n = 0; n < 128; ++n) { m.addEvent (juce::MidiMessage::noteOn (ch, n, (juce::uint8) 1), 0); off.addEvent (juce::MidiMessage::noteOff (ch, n), 0); }
                    if (what == 7) for (const int c : { 1, 2, 4, 5, 11, 64, 65, 66, 67, 68, 69, 74 }) m.addEvent (juce::MidiMessage::controllerEvent (ch, c, c == 11 ? 127 : 0), 0);
                    if (what == 8) m.addEvent (juce::MidiMessage::allNotesOff (ch), 0);
                    send (m);
                    send (off);
                }
                break;
            }
            default: break;
        }
        const auto b = soundOf (proc, project, 48000.0, 256);
        Audio d (a), d2 (a);
        for (int ch = 0; ch < 2; ++ch)
        {
            d.addFrom (ch, 0, b, ch, 0, b.getNumSamples(), -1.0f);
            d2.addFrom (ch, 0, a2, ch, 0, a2.getNumSamples(), -1.0f);
        }
        const double same = levelDb (d) - levelDb (a), chance = levelDb (d2) - levelDb (a);
        // Presets with chance in them (two processors just opened differ too): the level of each octave, against that of six clean openings.
        const bool byChance = chance > -60.0;
        double off = 0.0;
        juce::String where;
        if (byChance && levelDb (a) > -90.0)
        {
            std::vector<std::array<double, 10>> clean6 { octaves (a, 48000.0), octaves (a2, 48000.0) };
            for (int i = 0; i < 4; ++i) { const auto other = std::make_unique<ReanimaProcessor>(); other->setPlayConfigDetails (other->getTotalNumInputChannels(), 2, 48000.0, 256); clean6.push_back (octaves (soundOf (*other, project, 48000.0, 256), 48000.0)); }
            const auto heard = octaves (b, 48000.0);
            double loudest = -200.0;
            for (const double v : clean6[0]) loudest = std::max (loudest, v);
            for (size_t o = 0; o < 10; ++o)
            {
                double lo = 1.0e9, hi = -1.0e9;
                for (const auto& c : clean6) { lo = std::min (lo, c[o]); hi = std::max (hi, c[o]); }
                if (std::max (hi, heard[o]) < loudest - 40.0) continue;
                const double out = std::max (lo - heard[o], heard[o] - hi) - (hi - lo);       // how far out of what the clean ones do, past as much again
                if (out > off) { off = out; where = juce::String (juce::roundToInt (31.25 * std::exp2 ((double) o))) + " Hz: " + juce::String (heard[o], 1) + " dB, los limpios de " + juce::String (lo, 1) + " a " + juce::String (hi, 1); }
            }
        }
        check (std::isfinite (levelDb (b)) && (levelDb (a) < -90.0 || (byChance ? off < 3.0 : same < -60.0)),
               "caos: tras el caos suena como uno recien abierto (ronda " + juce::String (round) + ")",
               "diferencia " + juce::String (same, 1) + " dB, el limpio consigo mismo " + juce::String (chance, 1) + " dB, nivel " + juce::String (levelDb (a), 1) + (byChance ? " (con azar) " + where : juce::String()) + (same < -60.0 ? juce::String() : "  " + fresh.getPresetName() + "  " + log));
        if (same >= -60.0 && same > chance + 6.0 && levelDb (a) >= -90.0)
        {
            // where the difference is: a value that did not come back, or something that is not in the project
            std::printf ("    por tramos de 0,25 s (nivel limpio / tras el caos / diferencia):");
            for (int at = 0; at + 12000 <= a.getNumSamples(); at += 12000)
            {
                Audio x (2, 12000), y (2, 12000), z (2, 12000);
                for (int ch = 0; ch < 2; ++ch)
                {
                    x.copyFrom (ch, 0, a, ch, at, 12000); y.copyFrom (ch, 0, b, ch, at, 12000); z.copyFrom (ch, 0, d, ch, at, 12000);
                }
                std::printf (" %.0f/%.0f/%.0f", levelDb (x), levelDb (y), levelDb (z));
            }
            std::printf ("\n    preset: mono %.0f, glide %.3f, arp %.0f\n", proc.paramValue (P::PolyMode), proc.paramValue (P::Glide), proc.paramValue (P::ArpOn));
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

// A step that made values that are not numbers: the state before it is opened and played, then the parameters go at once to
// what they were after it, notes sounding, again and again. Then every change that is not needed for the fault is taken away,
// and every parameter that can be at its default is put there. What is left is what it takes.
int reduceState (const juce::File& file, double rate, int block)
{
    juce::MemoryBlock after, before;
    file.loadFileAsData (after);
    file.withFileExtension ("antes").loadFileAsData (before);
    if (before.getSize() == 0)
        before = after;
    ReanimaProcessor names;
    const auto valuesOf = [&] (const juce::MemoryBlock& m)
    {
        names.setStateInformation (m.getData(), (int) m.getSize());
        waitLoaded (names);
        std::vector<float> v;
        for (auto* q : names.getParameters()) v.push_back (q->getValue());
        return v;
    };
    auto to = valuesOf (after), from = valuesOf (before);
    const auto& params = names.getParameters();
    int tries = 12;
    const auto faulty = [&] (const std::vector<float>& f, const std::vector<float>& t)
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.setStateInformation (before.getData(), (int) before.getSize());
        waitLoaded (proc);
        Audio buf (4, block);
        juce::Random rng (5);
        const auto play = [&] (double secs)
        {
            for (double done = 0.0; done < secs * rate; done += block)
            {
                Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), block);
                view.clear();
                juce::MidiBuffer midi;
                randomMidi (midi, block, rng, std::min (0.6f, 0.002f * (float) block));
                proc.processBlock (view, midi);
            }
        };
        const auto put = [&] (const std::vector<float>& v) { for (int i = 0; i < (int) v.size(); ++i) proc.getParameters()[i]->setValueNotifyingHost (v[(size_t) i]); proc.serviceMessageThread(); };
        for (int k = 0; k < tries && proc.nonFiniteBlocks.load() == 0; ++k)
        {
            put (f);
            waitLoaded (proc);
            play (0.25);
            put (t);
            play (0.25);
        }
        return proc.nonFiniteBlocks.load();
    };
    const int first = faulty (from, to);
    std::printf ("estado %s: %d bloques silenciados\n", file.getFileName().toRawUTF8(), first);
    std::fflush (stdout);
    if (first == 0)
        return 0;
    for (int pass = 0; pass < 2; ++pass)                // first: a change less; then: a value less
        for (int size = std::max (1, (int) to.size() / 2); size >= 1; size /= 2)
            for (int at = 0; at < (int) to.size(); at += size)
            {
                auto f = from, t = to;
                bool any = false;
                for (int i = at; i < std::min ((int) to.size(), at + size); ++i)
                {
                    const float v = pass == 0 ? from[(size_t) i] : params[i]->getDefaultValue();
                    if (pass == 1 && from[(size_t) i] != to[(size_t) i])
                        continue;
                    any = any || t[(size_t) i] != v;
                    f[(size_t) i] = pass == 0 ? f[(size_t) i] : v;
                    t[(size_t) i] = v;
                }
                if (any && faulty (f, t) > 0) { from = f; to = t; }
            }
    std::printf ("  hacen falta:\n");
    for (int i = 0; i < (int) to.size(); ++i)
        if (from[(size_t) i] != to[(size_t) i])
            std::printf ("    CAMBIA %s: %s -> %s\n", params[i]->getName (60).toRawUTF8(), params[i]->getText (from[(size_t) i], 40).toRawUTF8(), params[i]->getText (to[(size_t) i], 40).toRawUTF8());
        else if (to[(size_t) i] != params[i]->getDefaultValue())
            std::printf ("    %s = %s\n", params[i]->getName (60).toRawUTF8(), params[i]->getText (to[(size_t) i], 40).toRawUTF8());
    check (false, "estado: sin valores que no son numeros", juce::String (faulty (from, to)) + " bloques silenciados con lo minimo");
    return failures;
}

// A project with one value that is not a number (a damaged or badly written file): opened and played, a control at a time.
// Each one is printed before it is played, so a crash says whose it is.
int impossible (const juce::String& value, int engine, int first, int last)
{
    Folder folder (1);
    juce::MemoryBlock good;
    {
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, 48000.0, 128);
        proc.prepareToPlay (48000.0, 128);
        proc.loadSampleNow (folder.files[0]);
        waitLoaded (proc);
        auto* e = proc.apvts.getParameter (P::defs()[(size_t) P::Engine].id);
        e->setValueNotifyingHost (e->convertTo0to1 ((float) engine));
        proc.serviceMessageThread();
        proc.getStateInformation (good);
    }
    int bad = 0;
    for (int i = first; i < std::min (last, (int) P::Count); ++i)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (good.getData(), (int) good.getSize());
        const juce::String id (P::defs()[(size_t) i].id);
        bool put = false;
        std::function<void (juce::XmlElement&)> walk = [&] (juce::XmlElement& e)
        {
            if (e.getStringAttribute ("id") == id && e.hasAttribute ("value")) { e.setAttribute ("value", value); put = true; }
            for (auto* c : e.getChildIterator()) walk (*c);
        };
        walk (*xml);
        if (! put)
            continue;
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary (*xml, state);
        ReanimaProcessor proc;
        proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, 48000.0, 128);
        proc.prepareToPlay (48000.0, 128);
        proc.setStateInformation (state.getData(), (int) state.getSize());
        waitLoaded (proc);
        std::printf ("motor %d mando %d %s=%s leido %f", engine, i, id.toRawUTF8(), value.toRawUTF8(), proc.paramValue (i));
        std::fflush (stdout);
        Audio buf (4, 128);
        float peak = 0.0f;
        for (int b = 0; b < 188; ++b)           // half a second: a chord, let go, another
        {
            Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), 128);
            view.clear();
            juce::MidiBuffer midi;
            if (b == 0 || b == 110) for (const int n : { 48, 60, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 3);
            if (b == 90) for (const int n : { 48, 60, 67 }) midi.addEvent (juce::MidiMessage::noteOff (1, n), 3);
            proc.processBlock (view, midi);
            peak = std::max (peak, view.getMagnitude (0, 128));
        }
        const int silenced = proc.nonFiniteBlocks.load();
        bad += silenced > 0 ? 1 : 0;
        std::printf ("  silenciados %d, pico %.3f\n", silenced, peak);
        std::fflush (stdout);
    }
    std::printf ("fin motor %d %s: %d mandos dan valores que no son numeros\n", engine, value.toRawUTF8(), bad);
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
        const auto loadFrom = juce::Time::getMillisecondCounterHiRes();
        const bool ended = waitLoaded (proc, 120000);
        std::printf ("  %d %s (%s): carga en %.1f s\n", i, source.getFileName().toRawUTF8(), how.toRawUTF8(), (juce::Time::getMillisecondCounterHiRes() - loadFrom) / 1000.0);
        std::fflush (stdout);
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
        {
            juce::String read = "no se deja leer";
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            if (std::unique_ptr<juce::AudioFormatReader> in { formats.createReaderFor (file) })
                read = "se lee como " + juce::String (in->sampleRate, 6) + " Hz, " + juce::String (in->lengthInSamples) + " muestras, " + juce::String ((int) in->numChannels) + " canales, " + juce::String ((int) in->bitsPerSample) + " bits";
            if (const auto to = juce::SystemStats::getEnvironmentVariable ("REANIMA_ESTRES_SALIDA", {}); to.isNotEmpty())
                file.copyFileTo (juce::File (to).getChildFile ("archivo_" + juce::String (seed) + "_" + juce::String (i) + file.getFileExtension()));
            check (false, "archivo danado " + juce::String (i) + " (" + source.getFileName() + ", " + how + ")",
                   juce::String (ended ? "" : "la carga no acaba; ") + juce::String (proc.nonFiniteBlocks.load() - before) + " bloques no finitos; " + read);
        }
        file.deleteFile();
    }
    check (true, "archivos: todos probados", juce::String (loaded) + " de " + juce::String (count) + " se cargaron pese al dano; pico " + juce::String (watch.loudest.load(), 2));
    return failures;
}

// AUD-02 (24-12-2026): a normal WAV whose sample rate is damaged in the header, loaded as a user would; then the plugin is
// taken out of the project. A watchdog says whether that ends.
// The same with one plug-in and one analysis: the state goes without its sample, so the one loaded stays (as a template's does). Every control
// alone with that value: what it is read as, and a chord let go and another. The last line written says which one closed it.
int impossibleFast (const juce::String& value, int engine, int first, int last)
{
    Folder folder (1);
    auto held = std::make_unique<ReanimaProcessor>(); auto& proc = *held;
    proc.setPlayConfigDetails (proc.getTotalNumInputChannels(), 2, 48000.0, 128);
    proc.prepareToPlay (48000.0, 128);
    proc.loadSampleNow (folder.files[Pluck]);
    auto* e = proc.apvts.getParameter (P::defs()[(size_t) P::Engine].id);
    for (const int k : { (int) P::EngineReenvelope, engine }) { e->setValueNotifyingHost (e->convertTo0to1 ((float) k)); proc.serviceMessageThread(); waitLoaded (proc); }
    juce::MemoryBlock whole; proc.getStateInformation (whole);
    auto good = juce::AudioProcessor::getXmlFromBinary (whole.getData(), (int) whole.getSize());
    for (const auto* a : { "sampleAudio", "samplePath", "sampleName" }) good->removeAttribute (a);
    int bad = 0, tried = 0, notDefault = 0;
    for (int i = first; i < std::min (last, (int) P::Count); ++i)
    {
        auto xml = std::make_unique<juce::XmlElement> (*good);
        const juce::String id (P::defs()[(size_t) i].id);
        bool put = false;
        std::function<void (juce::XmlElement&)> walk = [&] (juce::XmlElement& x)
        {
            if (x.getStringAttribute ("id") == id && x.hasAttribute ("value")) { x.setAttribute ("value", value); put = true; }
            for (auto* c : x.getChildIterator()) walk (*c);
        };
        walk (*xml);
        if (! put) { std::printf ("motor %d mando %d %s NO ESTA EN EL ESTADO\n", engine, i, id.toRawUTF8()); ++bad; continue; }
        juce::MemoryBlock state; juce::AudioProcessor::copyXmlToBinary (*xml, state);
        const int before = proc.nonFiniteBlocks.load();
        proc.setStateInformation (state.getData(), (int) state.getSize()); proc.serviceMessageThread(); waitLoaded (proc);
        const float read = proc.paramValue (i), def = P::defs()[(size_t) i].def;
        const bool isDefault = std::abs (read - def) <= 1.0e-3f * std::max (1.0f, std::abs (def));
        std::printf ("motor %d mando %d %s=%s leido %f (de fabrica %f)", engine, i, id.toRawUTF8(), value.toRawUTF8(), read, def); std::fflush (stdout);
        Audio buf (4, 128); float peak = 0.0f; bool finite = true;
        for (int b = 0; b < 250; ++b)
        {
            Audio view (buf.getArrayOfWritePointers(), std::max (2, proc.getTotalNumInputChannels()), 128); view.clear();
            juce::MidiBuffer midi;
            if (b == 0 || b == 110) for (const int n : { 48, 60, 67 }) midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 3);
            if (b == 90 || b == 200) for (const int n : { 48, 60, 67 }) midi.addEvent (juce::MidiMessage::noteOff (1, n), 3);
            proc.processBlock (view, midi);
            for (int ch = 0; ch < 2; ++ch) for (int k = 0; k < 128; ++k) finite = finite && std::isfinite (view.getSample (ch, k));
            peak = std::max (peak, view.getMagnitude (0, 128));
        }
        const int silenced = proc.nonFiniteBlocks.load() - before;
        std::printf ("  silenciados %d, pico %.3f%s\n", silenced, peak, isDefault ? "" : "  NO ES EL DE FABRICA"); std::fflush (stdout);
        ++tried; notDefault += isDefault ? 0 : 1; bad += silenced > 0 || ! finite ? 1 : 0;
    }
    check (tried > 0 && bad == 0 && notDefault == 0, "cada mando guardado como «" + value + "» vuelve a su valor de fabrica y suena, motor " + juce::String (engine),
           juce::String (tried) + " mandos; con bloques callados o sin estar en el estado " + juce::String (bad) + ", con otro valor " + juce::String (notDefault));
    std::printf ("fin motor %d\n", engine);
    return bad;
}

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

#if defined (_WIN32)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#pragma comment (lib, "psapi.lib")
double memoryMB() { PROCESS_MEMORY_COUNTERS_EX m {}; m.cb = sizeof (m); return GetProcessMemoryInfo (GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*) &m, sizeof (m)) ? (double) m.PrivateUsage / 1048576.0 : 0.0; }
#else
double memoryMB() { return 0.0; }
#endif
int night (double seconds, int scenario);        // Noche.cpp
int longRun (const juce::String& row, double seconds);      // Larga.cpp
int costRun (const juce::String& what, double seconds);
#if defined (_WIN32) && ! defined (__SANITIZE_ADDRESS__)
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
// Where it died, for donde.py and the linker's map: the code of the exception and the addresses of its calls in this program
LONG WINAPI died (EXCEPTION_POINTERS* e)
{
    std::printf ("\nCIERRE %08lx:", e->ExceptionRecord->ExceptionCode);
    CONTEXT c = *e->ContextRecord;
    const auto base0 = (DWORD64) GetModuleHandleW (nullptr);
    for (int i = 0; i < 30 && c.Rip != 0; ++i)
    {
        std::printf (" %llx", (unsigned long long) (c.Rip - base0));
        DWORD64 base = 0, frame = 0; void* handler = nullptr;
        if (auto* f = RtlLookupFunctionEntry (c.Rip, &base, nullptr)) RtlVirtualUnwind (UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &handler, &frame, nullptr);
        else { c.Rip = *(DWORD64*) c.Rsp; c.Rsp += 8; }
    }
    std::printf ("\n"); std::fflush (stdout);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

#if defined (_WIN32) && JUCE_LOG_ASSERTIONS
// Built with JUCE's own checks: who asked for each one that fails (every different path once, with its count at the end).
struct Assertions : juce::Logger
{
    struct Path { juce::String what; std::vector<unsigned long long> at; long times = 0; };
    std::mutex m; std::vector<Path> paths;
    void logMessage (const juce::String& what) override
    {
        void* stack[24]; const int n = (int) CaptureStackBackTrace (2, 24, stack, nullptr);
        const auto base0 = (unsigned long long) GetModuleHandleW (nullptr);
        std::vector<unsigned long long> at; for (int i = 0; i < std::min (n, 14); ++i) at.push_back ((unsigned long long) stack[i] - base0);
        const std::lock_guard<std::mutex> l (m);
        for (auto& p : paths) if (p.what == what && p.at == at) { ++p.times; return; }
        paths.push_back ({ what, at, 1 });
        if (paths.size() > 400) return;
        std::printf ("\n%s\nCIERRE aserción:", what.toRawUTF8()); for (auto x : at) std::printf (" %llx", x); std::printf ("\n"); std::fflush (stdout);
    }
    ~Assertions() override { for (auto& p : paths) std::printf ("ASERCIONES %ld %s %llx\n", p.times, p.what.toRawUTF8(), p.at.empty() ? 0ull : p.at.front()); }
};
#endif

int main (int argc, char* argv[])
{
   #if defined (_WIN32) && ! defined (__SANITIZE_ADDRESS__)
    SetUnhandledExceptionFilter (died);
   #endif
    juce::ScopedJuceInitialiser_GUI juce;
   #if defined (_WIN32) && JUCE_LOG_ASSERTIONS
    Assertions assertions; juce::Logger::setCurrentLogger (&assertions);
    const juce::ScopeGuard noLogger { [] { juce::Logger::setCurrentLogger (nullptr); } };
   #endif
    ReanimaProcessor::loadKeyboardCalibration = false;
    ReanimaProcessor::offerDemo = false;
    const juce::String mode = argc > 1 ? argv[1] : "";
    const double a = argc > 2 ? juce::String (argv[2]).getDoubleValue() : 0.0;
    const double b = argc > 3 ? juce::String (argv[3]).getDoubleValue() : 0.0;
    if (mode == "hilos")          threads (a, (juce::int64) b, argc > 4 ? juce::String (argv[4]).getIntValue() : 2);
    else if (mode == "rt")        realtime (a, (juce::int64) b);
    else if (mode == "caos")      chaos ((juce::int64) a, (int) b);
    else if (mode == "archivos")  files ((juce::int64) a, (int) b);
    else if (mode == "noche")     night (a, (int) b);
    else if (mode == "larga")     longRun (argc > 2 ? juce::String (argv[2]) : juce::String(), b);
    else if (mode == "coste")     costRun (argc > 2 ? juce::String (argv[2]) : juce::String(), b);
    else if (mode == "confirma")
    {
        Folder folder (1);
        confirm (argc > 2 ? juce::String (argv[2]) : juce::String ("todos"), folder.dir);
    }
    else if (mode == "zipper" || mode == "zipperfx" || mode == "neutro" || mode == "materiales" || mode == "fabrica" || mode == "presets")
    {
        Folder folder (1);
        const auto n = [&] (int k, int other) { return argc > k ? juce::String (argv[k]).getIntValue() : other; };
        juce::Array<juce::File> files;
        for (const auto& f : folder.files) files.add (f);
        if (mode == "zipper") zipper (n (2, 0), n (3, 0), n (4, 9999), folder.dir);
        else if (mode == "zipperfx") zipperFx (n (2, 1), n (3, 9999), folder.dir);
        else if (mode == "neutro") neutral (n (2, 0), folder.dir);
        else if (mode == "materiales") materials (n (2, 0), files, folder.dir);
        else if (mode == "presets") presetFiles (juce::File (juce::String::fromUTF8 (argc > 2 ? argv[2] : "")), folder.dir);
        else factory (n (2, 0), n (3, 9999), folder.dir);
    }
    else if (mode == "huella")      // huella <folder to write> <motores|loop|fabrica> <first> <last> [more sounds]
    {
        Folder folder (1);
        juce::Array<juce::File> files;
        for (const auto& f : folder.files) files.add (f);
        const auto here = juce::File::getCurrentWorkingDirectory();
        for (int k = 6; k < argc; ++k) files.add (here.getChildFile (juce::String::fromUTF8 (argv[k])));
        prints (argv[3], juce::String (argv[4]).getIntValue(), juce::String (argv[5]).getIntValue(), files, here.getChildFile (juce::String (argv[2])), folder.dir);
    }
    else if (mode == "modulo")
    {
        Folder folder (1);
        modules (argc > 2 ? juce::String (argv[2]) : juce::String ("todos"), folder.dir);
    }
    else if (mode == "combina")
    {
        Folder folder (1);
        combinations (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2])), (int) b, argc > 4 ? juce::String (argv[4]).getIntValue() : 1, folder.dir);
    }
    else if (mode == "combina2")
    {
        Folder folder (1);
        combinationsOfRest (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2])), (int) b, argc > 4 ? juce::String (argv[4]).getIntValue() : 1, folder.dir);
    }
    else if (mode == "estado")    reduceState (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (argv[2])), b, argc > 4 ? juce::String (argv[4]).getIntValue() : 256);
    else if (mode == "imposibles") impossible (argv[2], argc > 3 ? juce::String (argv[3]).getIntValue() : 0, argc > 4 ? juce::String (argv[4]).getIntValue() : 0, argc > 5 ? juce::String (argv[5]).getIntValue() : 9999);
    else if (mode == "imposibles1") impossibleFast (argv[2], argc > 3 ? juce::String (argv[3]).getIntValue() : 0, argc > 4 ? juce::String (argv[4]).getIntValue() : 0, argc > 5 ? juce::String (argv[5]).getIntValue() : 9999);
    else if (mode == "frecuencia") damagedRate ((juce::uint32) a, b > 0.0);
    else { std::printf ("hilos <s> <semilla> [instancias] | rt <s> <semilla> | caos <semilla> <rondas> | archivos <semilla> <n>\n"); return 101; }
    std::printf ("\n%d comprobaciones, %d fallos\n", checks, failures);
    return std::min (failures, 100);
}
