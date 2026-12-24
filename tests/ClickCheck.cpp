// Clicks and crackles, measured: every chosen preset on every sample, played with host blocks of 64 and of
// 512 samples (and an odd 37). For each: the slowest block against its real time (a block over its time is
// a crackle in the host), clicks found in the output (a jump in the second difference far above what the
// signal around it does), and how far the 64-sample render differs from the 512 one.
//
// Usage: ReanimaClickCheck <sample.wav> [...]      PRESETS=index|index... (default: all)
//        ReanimaClickCheck clip <sample.wav> name:id=value,id=value ...: the keys that sound while a host plays a MIDI clip in
//        a loop, pass by pass, and after stopping and starting it again (23-12-2026). CLIP_LOG=1: every change
//        ReanimaClickCheck chords <seed> name:id=value,... : the notes that are heard (measured in the audio, not the keys)
//        while a host plays a clip of chords, stops, jumps and starts again. LATE=samples: how much after the start of a
//        chord the ends of the one before come (Live rounds each on its own)

#include "PluginProcessor.h"
#include "FactoryPresets.h"
#include <cstdio>

namespace
{
struct Render
{
    juce::AudioBuffer<float> audio;
    double worstMs = 0.0, budgetMs = 0.0;
    int over = 0;
};

Render render (const juce::File& file, int preset, int block, double rate)
{
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, block);
    proc.prepareToPlay (rate, block);
    // KEYSEEDS: each note's chance from its key, as in the audit, so that what a note gets does not depend on
    // how the engine's sequence was shared with the sample-and-hold LFOs block by block (08-12-2026)
    if (std::getenv ("KEYSEEDS") != nullptr)
        proc.engine.keySeeds.store (true);
    // SIN_REJILLA: the old control grid, for comparisons
    if (std::getenv ("SIN_REJILLA") != nullptr)
        proc.engine.fixedGrid.store (false);
    proc.loadSampleNow (file);
    proc.applyFactoryPreset (preset);
    // SET=id=value|id=value: parameters changed after the preset (to find what a click depends on)
    if (const char* set = std::getenv ("SET"))
        for (const auto& kv : juce::StringArray::fromTokens (set, "|", ""))
            if (auto* param = proc.apvts.getParameter (kv.upToFirstOccurrenceOf ("=", false, false)))
                param->setValueNotifyingHost (param->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
    for (int k = 0; k < 600; ++k)
    {
        proc.serviceMessageThread();
        if (! proc.isLoading())
            break;
        juce::Thread::sleep (20);
    }
    proc.serviceMessageThread();
    // SETTLE=ms: also wait for the background analysis (partials, tonality, drone frames) and serve the
    // message thread on a fixed grid of samples, so 64 and 512 compare the same thing (08-12-2026).
    const int settleMs = std::getenv ("SETTLE") != nullptr ? std::atoi (std::getenv ("SETTLE")) : 0;
    // (no longer than it takes: 0.4 s after the analysis for every engine is in, 23-12-2026)
    for (int waited = 0, ready = 0; waited < settleMs && ready < 400; waited += 20)
    {
        juce::Thread::sleep (20);
        proc.serviceMessageThread();
        const auto s = proc.getSample();
        ready = s != nullptr && s->forAllEngines && ! proc.isLoading() ? ready + 20 : 0;
    }

    // Notes that start, overlap, steal and end, the way the captures were played.
    struct Ev { double t; int note; bool on; };
    std::vector<Ev> ev;
    const auto hold = [&] (int n, double a, double b) { ev.push_back ({ a, n, true }); ev.push_back ({ b, n, false }); };
    hold (60, 0.05, 1.2);
    hold (67, 0.6, 1.4);
    hold (48, 1.5, 3.5);
    hold (72, 1.6, 1.7);
    hold (72, 1.75, 1.85);
    hold (64, 2.0, 4.0);
    // NOTES=note:on:off|...: only these
    if (const char* notes = std::getenv ("NOTES"))
    {
        ev.clear();
        for (const auto& n : juce::StringArray::fromTokens (notes, "|", ""))
        {
            const auto f = juce::StringArray::fromTokens (n, ":", "");
            hold (f[0].getIntValue(), f[1].getDoubleValue(), f[2].getDoubleValue());
        }
    }
    std::sort (ev.begin(), ev.end(), [] (const Ev& a, const Ev& b) { return a.t < b.t; });

    const double seconds = 7.0;
    const int total = (int) (seconds * rate);
    Render r;
    r.audio.setSize (2, total);
    r.budgetMs = 1000.0 * block / rate;
    juce::AudioBuffer<float> buf (2, block);
    size_t next = 0;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        buf.setSize (2, n, false, false, true);
        juce::MidiBuffer midi;
        while (next < ev.size() && ev[next].t * rate < pos + n)
        {
            midi.addEvent (ev[next].on ? juce::MidiMessage::noteOn (1, ev[next].note, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, ev[next].note),
                           juce::jlimit (0, n - 1, (int) (ev[next].t * rate) - pos));
            ++next;
        }
        buf.clear();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        proc.processBlock (buf, midi);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        r.worstMs = std::max (r.worstMs, ms);
        r.over += ms > r.budgetMs ? 1 : 0;
        for (int c = 0; c < 2; ++c)
            r.audio.copyFrom (c, pos, buf, c, 0, n);
        if (settleMs > 0 ? (pos / 4096 != (pos + n) / 4096) : (pos / block) % 64 == 0)
            proc.serviceMessageThread();
    }
    return r;
}

// Clicks: |second difference| above 8 times its own RMS over the surrounding 10 ms, and above -60 dBFS.
std::vector<double> clicks (const juce::AudioBuffer<float>& a, double rate)
{
    std::vector<double> at;
    const int n = a.getNumSamples(), w = (int) (0.01 * rate);
    const float floor = 0.004f * std::max (1.0e-6f, a.getMagnitude (0, n));      // -48 dB under the render's peak
    for (int c = 0; c < 2; ++c)
    {
        const float* x = a.getReadPointer (c);
        std::vector<float> d2 ((size_t) n, 0.0f);
        for (int i = 2; i < n; ++i)
            d2[(size_t) i] = x[i] - 2.0f * x[i - 1] + x[i - 2];
        std::vector<double> cum ((size_t) n + 1, 0.0);
        for (int i = 0; i < n; ++i)
            cum[(size_t) i + 1] = cum[(size_t) i] + (double) d2[(size_t) i] * d2[(size_t) i];
        for (int i = w; i < n - w; ++i)
        {
            const double around = std::sqrt ((cum[(size_t) (i + w)] - cum[(size_t) (i - w)] - (double) d2[(size_t) i] * d2[(size_t) i]) / (2.0 * w));
            // ...and at least 5 % of the signal around it: a smooth low wave has a small second difference
            // that can still stand out from a smoother neighbourhood without being a click.
            float local = 0.0f;
            for (int k = i - 64; k <= i + 64; k += 4)
                local = std::max (local, std::abs (x[juce::jlimit (0, n - 1, k)]));
            if (std::abs (d2[(size_t) i]) > std::max (0.001f, floor) && std::abs (d2[(size_t) i]) > 8.0 * around + 1.0e-6
                && std::abs (d2[(size_t) i]) > 0.05f * local)
            {
                const double t = i / rate;
                if (at.empty() || t - at.back() > 0.02)
                    at.push_back (t);
            }
        }
    }
    std::sort (at.begin(), at.end());
    return at;
}
// A host playing a clip of two bars in a loop: melody with notes that overlap, touch or repeat, chords, and one that the
// loop's end cuts. What sounds (the voices' keys) is written down at each change; each pass must be as the one before.
struct ClipHost : juce::AudioPlayHead
{
    bool playing = false;
    double ppq = 0.0, bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        i.setIsPlaying (playing);
        i.setPpqPosition (ppq);
        return i;
    }
};

using Keys = std::array<std::uint64_t, 2>;

juce::String keysText (const Keys& k)
{
    juce::String t;
    for (int n = 0; n < 128; ++n)
        if ((k[(size_t) (n / 64)] >> (n % 64)) & 1u)
            t << (t.isEmpty() ? "" : "+") << n;
    return t.isEmpty() ? "-" : t;
}

int clipRun (int argc, char* argv[])
{
    const juce::File file (juce::String::fromUTF8 (argv[2]));
    const double rate = 48000.0;
    const int block = std::getenv ("CLIP_BLOCK") != nullptr ? std::atoi (std::getenv ("CLIP_BLOCK")) : 256;
    const bool log = std::getenv ("CLIP_LOG") != nullptr;
    const int shift = std::getenv ("CLIP_SHIFT") != nullptr ? std::atoi (std::getenv ("CLIP_SHIFT")) : 0;
    struct Note { double on, off; int note; };
    std::vector<Note> clip { { 0.0, 1.0, 60 }, { 0.0, 1.0, 64 }, { 0.0, 1.0, 67 }, { 1.0, 1.5, 62 }, { 1.5, 2.0, 62 }, { 2.0, 3.1, 65 }, { 3.0, 4.0, 69 },
                             { 4.0, 4.5, 60 }, { 4.5, 5.0, 62 }, { 5.0, 5.5, 64 }, { 5.5, 6.0, 65 }, { 6.0, 8.0, 72 }, { 6.5, 7.0, 67 }, { 7.5, 9.0, 71 } };
    const double length = 8.0;
    int bad = 0;
    for (int a = 3; a < argc; ++a)
        for (const bool onFirst : { false, true })          // at one sample, the new note before the old one's end, or after
        {
            const auto spec = juce::String::fromUTF8 (argv[a]);
            ReanimaProcessor proc;
            ClipHost host;
            proc.setPlayHead (&host);
            proc.setPlayConfigDetails (0, 2, rate, block);
            proc.prepareToPlay (rate, block);
            proc.loadSampleNow (file);
            for (const auto& kv : juce::StringArray::fromTokens (spec.fromFirstOccurrenceOf (":", false, false), ",", ""))
            {
                const auto id = kv.upToFirstOccurrenceOf ("=", false, false);
                const float v = kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
                if (id == "preset")
                    proc.applyFactoryPreset ((int) v);
                else if (auto* param = proc.apvts.getParameter (id))
                    param->setValueNotifyingHost (param->convertTo0to1 (v));
                else
                    std::printf ("no existe %s\n", id.toRawUTF8());
            }
            for (int k = 0; k < 600 && (k < 5 || proc.isLoading()); ++k)
            {
                proc.serviceMessageThread();
                juce::Thread::sleep (10);
            }
            proc.serviceMessageThread();
            juce::AudioBuffer<float> buf (2, block);
            if (std::getenv ("CLIP_BPM") != nullptr)
                host.bpm = std::atof (std::getenv ("CLIP_BPM"));
            const double beatsPerSample = host.bpm / 60.0 / rate;
            const juce::int64 loopSamples = (juce::int64) std::llround (length / beatsPerSample);
            juce::int64 done = 0;
            std::vector<int> down;                          // what the host has sounding
            // plays from a beat for so many samples; what sounded, per pass: "beat:keys"
            const auto run = [&] (double fromBeat, juce::int64 samples)
            {
                std::vector<std::vector<juce::String>> passes (1);
                Keys last {};
                juce::int64 at = (juce::int64) std::llround (fromBeat / beatsPerSample);
                host.playing = true;
                for (juce::int64 k = 0; k < samples; k += block)
                {
                    juce::MidiBuffer midi;
                    host.ppq = (double) at * beatsPerSample;
                    for (int i = 0; i < block; ++i)
                    {
                        const juce::int64 s = at + i;
                        const bool wrap = s == loopSamples || (s == 0 && k + i > 0);
                        if (wrap)
                        {
                            for (const int n : down)
                                midi.addEvent (juce::MidiMessage::noteOff (1, n), i);
                            down.clear();
                        }
                        const juce::int64 p = s >= loopSamples ? s - loopSamples : s;
                        const auto offs = [&]
                        {
                            for (const auto& n : clip)
                                if (std::llround (n.off / beatsPerSample) == p)
                                    if (const auto f = std::find (down.begin(), down.end(), n.note + shift); f != down.end())
                                    {
                                        midi.addEvent (juce::MidiMessage::noteOff (1, n.note + shift), i);
                                        down.erase (f);
                                    }
                        };
                        if (! onFirst)
                            offs();
                        for (const auto& n : clip)
                            if (std::llround (n.on / beatsPerSample) == p)
                            {
                                midi.addEvent (juce::MidiMessage::noteOn (1, n.note + shift, (juce::uint8) 100), i);
                                down.push_back (n.note + shift);
                            }
                        if (onFirst)
                            offs();
                    }
                    buf.clear();
                    proc.processBlock (buf, midi);
                    if (done / 4096 != (done + block) / 4096)
                        proc.serviceMessageThread();
                    done += block;
                    const Keys now { proc.engine.keysPlaying[0].load(), proc.engine.keysPlaying[1].load() };
                    if (now != last)
                        passes.back().push_back (juce::String ((double) at * beatsPerSample, 1) + ":" + keysText (now));
                    last = now;
                    at += block;
                    if (at >= loopSamples)
                    {
                        at -= loopSamples;
                        passes.emplace_back();
                    }
                }
                // stop: the host ends its notes
                juce::MidiBuffer midi;
                for (const int n : down)
                    midi.addEvent (juce::MidiMessage::noteOff (1, n), 0);
                down.clear();
                host.playing = false;
                // CLIP_TAIL=blocks: how long to wait before saying that a key is still down (a long gate ends on its own)
                for (int k = 0; k < (std::getenv ("CLIP_TAIL") != nullptr ? std::atoi (std::getenv ("CLIP_TAIL")) : 40); ++k)
                {
                    buf.clear();
                    proc.processBlock (buf, midi);
                    midi.clear();
                }
                const Keys now { proc.engine.keysPlaying[0].load(), proc.engine.keysPlaying[1].load() };
                if (now != Keys {})
                    std::printf ("   %s: PARADO y sigue pulsada %s\n", spec.upToFirstOccurrenceOf (":", false, false).toRawUTF8(), keysText (now).toRawUTF8());
                passes.pop_back();
                return passes;
            };
            const int turns = std::getenv ("CLIP_PASSES") != nullptr ? std::atoi (std::getenv ("CLIP_PASSES")) : 8;
            const auto first = run (0.0, loopSamples * turns + 4 * block);
            const auto again = run (0.0, loopSamples * 2 + 4 * block);
            const auto keysOnly = [] (const std::vector<juce::String>& v)
            {
                juce::StringArray t;
                for (const auto& s : v)
                    t.add (s.fromFirstOccurrenceOf (":", false, false));
                return t.joinIntoString (" ");
            };
            juce::String different;
            for (size_t k = 2; k < first.size(); ++k)
                if (keysOnly (first[k]) != keysOnly (first[1]))
                    different << (int) k + 1 << " ";
            const bool afterStop = ! again.empty() && keysOnly (again[0]) != keysOnly (first[0]);
            bad += different.isNotEmpty() || afterStop ? 1 : 0;
            std::printf ("%-22s %s | vueltas distintas de la 2: %s | tras parar %s\n", spec.upToFirstOccurrenceOf (":", false, false).toRawUTF8(),
                         onFirst ? "nueva antes" : "vieja antes", different.isEmpty() ? "ninguna" : different.toRawUTF8(), afterStop ? "DISTINTA" : "igual");
            if (log || different.isNotEmpty() || afterStop)
                for (size_t k = 0; k < first.size(); ++k)
                    std::printf ("     %d: %s\n", (int) k + 1, juce::StringArray (first[k].data(), (int) first[k].size()).joinIntoString (" ").toRawUTF8());
            if (log || afterStop)
                std::printf ("     parado y otra vez: %s\n", again.empty() ? "" : juce::StringArray (again[0].data(), (int) again[0].size()).joinIntoString (" ").toRawUTF8());
            std::fflush (stdout);
            proc.setPlayHead (nullptr);
        }
    std::printf ("%d con vueltas distintas\n", bad);
    return 0;
}
// The chords heard. The sample is a sine at Do4, so each note is one line of the spectrum.
int chordsRun (int argc, char* argv[])
{
    const double rate = 48000.0, pi2 = 2.0 * juce::MathConstants<double>::pi;
    const int late = std::getenv ("LATE") != nullptr ? std::atoi (std::getenv ("LATE")) : 0;
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Acordes seno C4 " + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)) + ".wav");
    {
        const int n = (int) (3.0 * rate);
        juce::AudioBuffer<float> tone (2, n);
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < 2; ++c)
                tone.setSample (c, i, (float) (0.3 * std::min (1.0, i / 480.0) * std::sin (pi2 * 261.6256 * i / rate)));
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        juce::WavAudioFormat wav;
        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (tone, 0, n);
    }
    std::vector<std::vector<int>> chords { { 57, 60, 64 }, { 53, 57, 60 }, { 52, 55, 60, 64 }, { 50, 55, 59 }, { 57, 60, 64, 67 }, { 57, 60, 65 }, { 55, 60, 64 }, { 55, 59, 62, 67 } };
    // Controls: REST=1, each other chord is a silence (every chord starts from nothing); SINGLE=1, one note at a time
    if (std::getenv ("SINGLE") != nullptr)
        for (auto& c : chords)
            c.resize (1);
    if (std::getenv ("REST") != nullptr)
        for (size_t c = 1; c < chords.size(); c += 2)
            chords[c].clear();
    const double chordBeats = 1.0, length = chordBeats * (double) chords.size();
    int bad = 0, looked = 0;
    for (int a = 3; a < argc; ++a)
    {
        const auto spec = juce::String::fromUTF8 (argv[a]);
        const auto name = spec.upToFirstOccurrenceOf (":", false, false);
        juce::Random r { juce::String (argv[2]).getLargeIntValue() };
        ReanimaProcessor proc;
        ClipHost host;
        host.bpm = 97.3;
        const int block = 256;
        proc.setPlayHead (&host);
        proc.setPlayConfigDetails (0, 2, rate, block);
        proc.prepareToPlay (rate, block);
        proc.loadSampleNow (file);
        for (const auto& kv : juce::StringArray::fromTokens (juce::String ("envLock=1,ampA=1,ampS=1,ampR=30,ampFade=0,sustainType=1,variation=0,secFx=0,") + spec.fromFirstOccurrenceOf (":", false, false), ",", ""))
            if (auto* param = proc.apvts.getParameter (kv.upToFirstOccurrenceOf ("=", false, false)))
                param->setValueNotifyingHost (param->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
        for (int k = 0; k < 600 && (k < 5 || proc.isLoading()); ++k)
        {
            proc.serviceMessageThread();
            juce::Thread::sleep (10);
        }
        const double beats = host.bpm / 60.0 / rate;
        juce::AudioBuffer<float> buf (2, block);
        std::vector<float> heard;                       // the audio since the chord began
        struct End { juce::int64 at; int note; };
        juce::int64 now = 0;
        std::vector<End> ends;
        std::vector<int> down;
        int missing = 0, extra = 0, seen = 0;
        juce::String first;
        for (int start = 0; start < 10; ++start)
        {
            // from some beat, for some bars, and stop
            double beat = r.nextInt (4) == 0 ? 0.0 : r.nextDouble() * length * 0.9;
            const int blocks = (int) ((6.0 + 10.0 * r.nextDouble()) / beats / block);
            int chord = -1;
            juce::int64 chordAt = 0;
            host.playing = true;
            for (int k = 0; k < blocks; ++k)
            {
                juce::MidiBuffer m;
                host.ppq = beat;
                for (int i = 0; i < block; ++i, ++now)
                {
                    const double b = std::fmod (beat + i * beats, length);
                    const int c = (int) (b / chordBeats);
                    if (c != chord)
                    {
                        const bool begins = chord >= 0 || std::fmod (b, chordBeats) < beats;       // started inside a chord: the host does not give it
                        // what was heard of the one before
                        if (chord >= 0 && now - chordAt > 9600 && (int) heard.size() >= 8192 + 512 && ! down.empty())
                        {
                            const int N = 8192, from = (int) heard.size() - N;
                            std::array<double, 128> level {};
                            double top = 0.0;
                            for (int n = 40; n < 90; ++n)
                            {
                                const double w = pi2 * 440.0 * std::exp2 ((n - 69) / 12.0) / rate;
                                double re = 0.0, im = 0.0;
                                for (int x = 0; x < N; ++x)
                                {
                                    const double win = 0.42 - 0.5 * std::cos (pi2 * x / N) + 0.08 * std::cos (2.0 * pi2 * x / N);
                                    re += win * heard[(size_t) (from + x)] * std::cos (w * x);
                                    im += win * heard[(size_t) (from + x)] * std::sin (w * x);
                                }
                                top = std::max (top, level[(size_t) n] = std::sqrt (re * re + im * im));
                            }
                            juce::String lacks, more;
                            for (int n = 41; n < 89; ++n)
                            {
                                const bool on = level[(size_t) n] > 0.1 * top && level[(size_t) n] >= level[(size_t) n - 1] && level[(size_t) n] >= level[(size_t) n + 1];
                                const auto& want = chords[(size_t) chord];
                                const bool should = std::find (want.begin(), want.end(), n) != want.end();
                                if (should && level[(size_t) n] < 0.1 * top) lacks << " " << n;
                                if (on && ! should) more << " " << n;
                            }
                            ++seen;
                            missing += lacks.isNotEmpty() ? 1 : 0;
                            extra += more.isNotEmpty() ? 1 : 0;
                            if ((lacks.isNotEmpty() || more.isNotEmpty()) && first.length() < 260)
                                first << "[acorde " << chord << ", arranque " << start << (lacks.isNotEmpty() ? ", falta" + lacks : juce::String()) << (more.isNotEmpty() ? ", sobra" + more : juce::String()) << "] ";
                        }
                        for (const int n : down)
                            ends.push_back ({ now + late, n });
                        down.clear();
                        if (begins)
                            for (const int n : chords[(size_t) c])
                            {
                                if (late <= 0)
                                    for (size_t e = 0; e < ends.size();)
                                        if (ends[e].note == n)
                                        {
                                            m.addEvent (juce::MidiMessage::noteOff (1, n), i);
                                            ends.erase (ends.begin() + (int) e);
                                        }
                                        else
                                            ++e;
                                m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), i);
                                down.push_back (n);
                            }
                        chord = c;
                        chordAt = now;
                        heard.clear();
                    }
                    for (size_t e = 0; e < ends.size();)
                        if (ends[e].at <= now)
                        {
                            m.addEvent (juce::MidiMessage::noteOff (1, ends[e].note), i);
                            ends.erase (ends.begin() + (int) e);
                        }
                        else
                            ++e;
                }
                buf.clear();
                proc.processBlock (buf, m);
                for (int i = 0; i < block; ++i)
                    heard.push_back (buf.getSample (0, i));
                if (k % 16 == 0)
                    proc.serviceMessageThread();
                beat = std::fmod (beat + block * beats, length);
            }
            juce::MidiBuffer m;
            for (const int n : down)
                m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
            for (const auto& e : ends)
                m.addEvent (juce::MidiMessage::noteOff (1, e.note), 0);
            down.clear();
            ends.clear();
            host.playing = false;
            for (int k = 0; k < 30; ++k, now += block)
            {
                buf.clear();
                proc.processBlock (buf, m);
                m.clear();
            }
        }
        looked += seen;
        bad += missing + extra;
        std::printf ("%-26s acordes %d, con notas de menos %d, con notas de más %d %s\n", name.toRawUTF8(), seen, missing, extra, first.toRawUTF8());
        std::fflush (stdout);
        proc.setPlayHead (nullptr);
    }
    file.deleteFile();
    std::printf ("%d acordes, %d mal\n", looked, bad);
    return 0;
}
} // namespace

int main (int argc, char* argv[])
{
    ReanimaProcessor::loadKeyboardCalibration = false;     // the plugin as it is, whatever this computer's keyboard
    if (argc < 2)
    {
        std::printf ("usage: ReanimaClickCheck <sample.wav> [...]\n");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI juce;
    ReanimaProcessor::offerDemo = false;
    if (juce::String (argv[1]) == "clip" && argc > 3)
        return clipRun (argc, argv);
    if (juce::String (argv[1]) == "chords" && argc > 3)
        return chordsRun (argc, argv);
    const double rate = 44100.0;
    juce::StringArray only;
    if (const char* s = std::getenv ("PRESETS"))
        only = juce::StringArray::fromTokens (s, "|", "");
    int problems = 0;
    for (int a = 1; a < argc; ++a)
    {
        const juce::File file (juce::String::fromUTF8 (argv[a]));
        for (int preset = 0; preset < (int) Factory::presets().size(); ++preset)
        {
            if (! only.isEmpty() && ! only.contains (juce::String (preset)))
                continue;
            const auto small = render (file, preset, 64, rate);
            const auto large = render (file, preset, 512, rate);
            const auto odd = render (file, preset, 37, rate);
            const auto c64 = clicks (small.audio, rate), c512 = clicks (large.audio, rate);
            float diff = 0.0f, peak = 0.0f;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < small.audio.getNumSamples(); ++i)
                {
                    diff = std::max (diff, std::abs (small.audio.getSample (c, i) - large.audio.getSample (c, i)));
                    peak = std::max (peak, std::abs (large.audio.getSample (c, i)));
                }
            if (const char* dir = std::getenv ("CLICKDUMP"))
            {
                juce::File out (juce::File (juce::String::fromUTF8 (dir)).getChildFile (juce::String (preset) + "_" + file.getFileNameWithoutExtension().substring (0, 12) + "_64.wav"));
                out.deleteFile();
                std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (out);
                juce::WavAudioFormat wav;
                if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
                    w->writeFromAudioSampleBuffer (small.audio, 0, small.audio.getNumSamples());
                const auto out512 = out.getSiblingFile (out.getFileNameWithoutExtension().dropLastCharacters (3) + "_512.wav");
                out512.deleteFile();
                std::unique_ptr<juce::OutputStream> stream512 = std::make_unique<juce::FileOutputStream> (out512);
                if (auto w = wav.createWriterFor (stream512, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
                    w->writeFromAudioSampleBuffer (large.audio, 0, large.audio.getNumSamples());
            }
            juce::String where;
            for (size_t k = 0; k < std::min<size_t> (c64.size(), 6); ++k)
                where << juce::String (c64[k], 3) << " ";
            const bool bad = small.over > 0 || ! c64.empty() || ! c512.empty() || odd.over > 0;
            problems += bad ? 1 : 0;
            std::printf ("%s;%s;%d;64: peor %.2f/%.2f ms, %d tarde;37: %d tarde;clicks 64: %d [%s];clicks 512: %d;dif 64-512 %.1f dB\n",
                         file.getFileNameWithoutExtension().substring (0, 22).toRawUTF8(), Factory::presets()[(size_t) preset].name, preset,
                         small.worstMs, small.budgetMs, small.over, odd.over, (int) c64.size(), where.toRawUTF8(), (int) c512.size(),
                         juce::Decibels::gainToDecibels (diff / std::max (1.0e-9f, peak), -200.0f));
            std::fflush (stdout);
        }
    }
    std::printf ("%d con problemas\n", problems);
    return 0;
}
