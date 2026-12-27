// Renders every factory preset on several samples, the same phrase each time, for the preset audit
// (research/presets/auditar_presets.py): a held middle C, a low C, a high C and a four-note chord, then the
// tail. One WAV per preset and sample, and the audio-thread time it took.
//
// Usage: ReanimaPresetRender <out folder> <sample.wav> [more samples...]
//        ReanimaPresetRender <out folder> comparar <sample.wav>      every preset with the engines of before and those of
//        now, side by side on one instance each (the sample analysed once): level, peak, clicks, colour (23-12-2026)

#include "PluginProcessor.h"
#include "FactoryPresets.h"
#include "EngineAdvice.h"
#include <cstdio>

namespace
{
struct Event { double t; int note; bool on; };

std::vector<Event> phrase()
{
    std::vector<Event> e;
    const auto hold = [&] (std::initializer_list<int> notes, double on, double off)
    {
        for (int n : notes)
        {
            e.push_back ({ on, n, true });
            e.push_back ({ off, n, false });
        }
    };
    hold ({ 60 }, 0.05, 2.05);
    hold ({ 36 }, 2.6, 3.6);
    hold ({ 84 }, 4.1, 5.1);
    hold ({ 60, 64, 67, 71 }, 5.6, 7.1);
    // FRASE=ab (A/B of the control grid, 08-12-2026): a chord, a legato line whose notes overlap (glide, mono),
    // fast repeated notes, a low note and a last chord, within the same 13 s
    if (const char* f = std::getenv ("FRASE"); f != nullptr && juce::String (f) == "ab")
    {
        e.clear();
        hold ({ 57, 60, 64 }, 0.05, 1.6);
        const int line[] = { 69, 72, 74, 76, 74, 72, 67, 69 };
        for (int i = 0; i < 8; ++i)
            hold ({ line[i] }, 1.8 + i * 0.3, 1.8 + i * 0.3 + 0.36);           // each note held into the next one
        for (int i = 0; i < 6; ++i)
            hold ({ 64 }, 4.6 + i * 0.13, 4.6 + i * 0.13 + 0.07);
        hold ({ 45 }, 5.6, 6.8);
        hold ({ 53, 57, 60, 64 }, 7.1, 9.6);
        // played by hand: each event a few milliseconds off the beat (0 to 9 ms), so that the notes fall
        // anywhere and not on the 32-sample grid
        for (size_t j = 0; j < e.size(); ++j)
            e[j].t += 0.00041 * (double) ((j * 37) % 23);
    }
    std::sort (e.begin(), e.end(), [] (const Event& a, const Event& b) { return a.t < b.t; });
    return e;
}

//==============================================================================
// comparar (23-12-2026): what each preset is with each kind of engine.
struct Measured
{
    double lufs = -99.0, peakDb = -99.0, clipped = 0.0;
    int clicks = 0, late = 0;
    double silent = 0.0;                    // seconds of the held notes under -70 dB of the loudest
    bool finite = true;
    std::array<double, 24> colour {};
    std::vector<float> envelope;            // 50 ms, dB
    juce::AudioBuffer<float> audio;
};

double integratedLufs (const juce::AudioBuffer<float>& a)
{
    // ITU-R BS.1770 at 48 kHz, with its two gates
    const int n = a.getNumSamples(), hop = 4800;
    std::vector<double> power ((size_t) (n / hop), 0.0);
    for (int c = 0; c < 2; ++c)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0, z1 = 0, z2 = 0;
        const float* in = a.getReadPointer (c);
        for (int i = 0; i < (int) power.size() * hop; ++i)
        {
            const double x = in[i], y = 1.53512485958697 * x - 2.69169618940638 * x1 + 1.19839281085285 * x2 + 1.69065929318241 * y1 - 0.73248077421585 * y2;
            const double z = y - 2.0 * y1 + y2 + 1.99004745483398 * z1 - 0.99007225036621 * z2;
            x2 = x1; x1 = x; y2 = y1; y1 = y; z2 = z1; z1 = z;
            power[(size_t) (i / hop)] += z * z / hop;
        }
    }
    std::vector<double> blocks;
    for (size_t i = 0; i + 4 <= power.size(); ++i)
        blocks.push_back (0.25 * (power[i] + power[i + 1] + power[i + 2] + power[i + 3]));
    const auto over = [&] (double gate)
    {
        double sum = 0.0;
        int count = 0;
        for (const double p : blocks)
            if (-0.691 + 10.0 * std::log10 (p + 1.0e-20) > gate)
            {
                sum += p;
                ++count;
            }
        return count == 0 ? -99.0 : -0.691 + 10.0 * std::log10 (sum / count);
    };
    const double first = over (-70.0);
    return first < -98.0 ? first : over (first - 10.0);
}

double truePeakDb (const juce::AudioBuffer<float>& a)
{
    juce::dsp::Oversampling<float> up (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    up.initProcessing (4096);
    float peak = 0.0f;
    juce::AudioBuffer<float> copy (a);
    for (int at = 0; at < copy.getNumSamples(); at += 4096)
    {
        juce::dsp::AudioBlock<float> block (copy.getArrayOfWritePointers(), 2, (size_t) at, (size_t) std::min (4096, copy.getNumSamples() - at));
        const auto high = up.processSamplesUp (block);
        for (size_t c = 0; c < 2; ++c)
            for (size_t i = 0; i < high.getNumSamples(); ++i)
                peak = std::max (peak, std::abs (high.getSample ((int) c, (int) i)));
    }
    return juce::Decibels::gainToDecibels (peak, -99.0f);
}

// As ClickCheck: the second difference 8 times above its own RMS over the 10 ms around, and 5 % of the signal there.
int countClicks (const juce::AudioBuffer<float>& a, double rate)
{
    const int n = a.getNumSamples(), w = (int) (0.01 * rate);
    const float floor = 0.004f * std::max (1.0e-6f, a.getMagnitude (0, n));
    std::vector<double> at;
    for (int c = 0; c < 2; ++c)
    {
        const float* x = a.getReadPointer (c);
        std::vector<double> cum ((size_t) n + 1, 0.0);
        const auto d2 = [x] (int i) { return (double) (i < 2 ? 0.0f : x[i] - 2.0f * x[i - 1] + x[i - 2]); };
        for (int i = 0; i < n; ++i)
            cum[(size_t) i + 1] = cum[(size_t) i] + d2 (i) * d2 (i);
        for (int i = w; i < n - w; ++i)
        {
            const double d = std::abs (d2 (i));
            if (d <= std::max (0.001f, floor))
                continue;
            const double around = std::sqrt ((cum[(size_t) (i + w)] - cum[(size_t) (i - w)] - d * d) / (2.0 * w));
            if (d <= 8.0 * around + 1.0e-6)
                continue;
            float local = 0.0f;
            for (int k = i - 64; k <= i + 64; k += 4)
                local = std::max (local, std::abs (x[juce::jlimit (0, n - 1, k)]));
            if (d > 0.05 * local)
                at.push_back (i / rate);
        }
    }
    std::sort (at.begin(), at.end());
    int count = 0;
    double last = -1.0;
    for (const double t : at)
        if (t - last > 0.02)
        {
            ++count;
            last = t;
        }
    return count;
}

Measured playPhrase (ReanimaProcessor& proc, double rate, int block)
{
    // the phrase of always, and then ClickCheck's: notes that overlap, repeat and end
    auto events = phrase();
    for (const auto& [note, on, off] : std::initializer_list<std::tuple<int, double, double>> { { 60, 0.05, 1.2 }, { 67, 0.6, 1.4 }, { 48, 1.5, 3.5 },
                                                                                               { 72, 1.6, 1.7 }, { 72, 1.75, 1.85 }, { 64, 2.0, 4.0 } })
    {
        events.push_back ({ 13.0 + on, note, true });
        events.push_back ({ 13.0 + off, note, false });
    }
    std::sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.t < b.t; });
    const int blocks = (int) (19.0 * rate / block);
    Measured m;
    m.audio.setSize (2, blocks * block);
    juce::AudioBuffer<float> buf (2, block);
    size_t next = 0;
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer midi;
        while (next < events.size() && events[next].t * rate < (double) (b + 1) * block)
        {
            const auto& e = events[next++];
            const int pos = juce::jlimit (0, block - 1, (int) (e.t * rate) - b * block);
            midi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, e.note), pos);
        }
        buf.clear();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        proc.processBlock (buf, midi);
        m.late += juce::Time::getMillisecondCounterHiRes() - t0 > 1000.0 * block / rate ? 1 : 0;
        for (int c = 0; c < 2; ++c)
            m.audio.copyFrom (c, b * block, buf, c, 0, block);
        if (b % 16 == 0)
            proc.serviceMessageThread();
    }
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < m.audio.getNumSamples(); ++i)
            m.finite = m.finite && std::isfinite (m.audio.getSample (c, i));
    if (! m.finite)
        return m;
    juce::AudioBuffer<float> first (2, (int) (13.0 * rate));
    std::vector<float> mono ((size_t) first.getNumSamples());
    for (int c = 0; c < 2; ++c)
        first.copyFrom (c, 0, m.audio, c, 0, first.getNumSamples());
    for (int i = 0; i < first.getNumSamples(); ++i)
        mono[(size_t) i] = 0.5f * (first.getSample (0, i) + first.getSample (1, i));
    m.lufs = integratedLufs (first);
    m.peakDb = truePeakDb (m.audio);
    m.clicks = countClicks (m.audio, rate);
    m.colour = EngineAdvice::detail::colour (mono, rate);
    float loudest = -200.0f;
    for (int i = 0; i + 2400 <= first.getNumSamples(); i += 2400)
    {
        m.envelope.push_back (juce::Decibels::gainToDecibels (0.5f * (first.getRMSLevel (0, i, 2400) + first.getRMSLevel (1, i, 2400)), -200.0f));
        loudest = std::max (loudest, m.envelope.back());
    }
    for (const auto& [on, off] : { std::pair (0.1, 2.0), std::pair (2.65, 3.55), std::pair (4.15, 5.05), std::pair (5.65, 7.05) })
        for (int k = (int) (on * 20.0); k < (int) (off * 20.0); ++k)
            m.silent += m.envelope[(size_t) k] < std::max (-90.0f, loudest - 70.0f) ? 0.05 : 0.0;
    return m;
}

int compare (const juce::File& out, const juce::File& file, double rate, int block)
{
    const auto settle = [] (ReanimaProcessor& p, bool all)
    {
        for (int k = 0; k < 6000; ++k)
        {
            p.serviceMessageThread();
            if (! p.isLoading() && p.getSample() != nullptr && (! all || p.getSample()->forAllEngines))
                break;
            juce::Thread::sleep (10);
        }
        p.serviceMessageThread();
    };
    const auto put = [] (ReanimaProcessor& p, int index, float v)
    {
        auto* param = p.apvts.getParameter (P::defs()[(size_t) index].id);
        param->setValueNotifyingHost (param->convertTo0to1 (v));
    };
    std::unique_ptr<ReanimaProcessor> procs[2];     // 0: the engines of before; 1: those of now
    for (int now = 0; now < 2; ++now)
    {
        auto& p = procs[now];
        p = std::make_unique<ReanimaProcessor>();
        p->setPlayConfigDetails (0, 2, rate, block);
        p->prepareToPlay (rate, block);
        put (*p, P::NewEngines, (float) now);
        if (! p->loadSampleNow (file))
        {
            std::printf ("cannot load %s\n", file.getFullPathName().toRawUTF8());
            return 1;
        }
        settle (*p, true);
    }
    const char* only = std::getenv ("PRESETS");
    for (int preset = 0; preset < (int) Factory::presets().size(); ++preset)
    {
        if (only != nullptr && ! juce::StringArray::fromTokens (juce::String::fromUTF8 (only), "|", "").contains (juce::String (preset)))
            continue;
        Measured m[2];
        for (int now = 0; now < 2; ++now)
        {
            auto& p = *procs[now];
            p.applyFactoryPreset (preset);
            put (p, P::NewEngines, (float) now);
            settle (p, false);
            for (int k = 0; k < 2; ++k)             // (twice: the first may be taken for the restart of a change of delay)
                p.prepareToPlay (rate, block);
            p.engine.keySeeds.store (true);         // each note's chance from its key: the same in both
            m[now] = playPhrase (p, rate, block);
            if (std::getenv ("WAV") != nullptr)
            {
                auto wavFile = out.getChildFile (juce::String (preset) + "_" + file.getFileNameWithoutExtension().substring (0, 16) + (now == 0 ? "_antes.wav" : "_ahora.wav"));
                wavFile.deleteFile();
                std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wavFile);
                juce::WavAudioFormat wav;
                if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                    writer->writeFromAudioSampleBuffer (m[now].audio, 0, m[now].audio.getNumSamples());
            }
        }
        auto& p = *procs[1];
        float difference = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < m[0].audio.getNumSamples(); ++i)
                difference = std::max (difference, std::abs (m[0].audio.getSample (c, i) - m[1].audio.getSample (c, i)));
        double shape = 0.0;
        for (size_t k = 0; k < m[0].envelope.size() && k < m[1].envelope.size(); ++k)
            shape += std::min (30.0f, std::abs (std::max (-70.0f, m[0].envelope[k]) - std::max (-70.0f, m[1].envelope[k]))) / (double) m[0].envelope.size();
        std::printf ("cmp;%s;%d;%s;%s;%c;%d;%.2f;%.2f;%.2f;%.2f;%d;%d;%.2f;%.2f;%d;%d;%.2f;%.2f;%.1f;%d\n", file.getFileNameWithoutExtension().substring (0, 16).toRawUTF8(), preset,
                     Factory::presets()[(size_t) preset].name, Factory::presets()[(size_t) preset].category, "ABCDEF"[(int) p.paramValue (P::Engine)], (int) p.paramValue (P::PlayMode),
                     m[0].lufs, m[1].lufs, m[0].peakDb, m[1].peakDb, m[0].clicks, m[1].clicks, m[0].silent, m[1].silent, m[0].late, m[1].late,
                     EngineAdvice::detail::apart (m[0].colour, m[1].colour), shape, juce::Decibels::gainToDecibels (difference, -200.0f), m[1].finite ? 1 : 0);
        std::fflush (stdout);
    }
    return 0;
}
} // namespace

int main (int argc, char* argv[])
{
    ReanimaProcessor::loadKeyboardCalibration = false;     // the plugin as it is, whatever this computer's keyboard
    if (argc < 3)
    {
        std::printf ("usage: ReanimaPresetRender <out folder> <sample.wav> [...]\n");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI juce;
    ReanimaProcessor::offerDemo = false;
    const double rate = 48000.0;
    // BLOCK: the block size (A/B of the control grid; 256 by default, as always)
    const int block = std::getenv ("BLOCK") != nullptr ? juce::jlimit (16, 4096, std::atoi (std::getenv ("BLOCK"))) : 256;
    const juce::File out (juce::String::fromUTF8 (argv[1]));
    out.createDirectory();
    if (argc > 3 && juce::String (argv[2]) == "comparar")
        return compare (out, juce::File (juce::String::fromUTF8 (argv[3])), rate, block);
    // REPETIR=1 (A/B, 08-12-2026): the phrase played twice in the same instance, and only the second time
    // written: as a clip that plays again in the DAW, with the chance of each note drawn anew
    const bool twice = std::getenv ("REPETIR") != nullptr;
    auto events = phrase();
    if (twice)
    {
        const auto once = events;
        for (auto e : once)
        {
            e.t += 13.0;
            events.push_back (e);
        }
    }
    const double seconds = twice ? 26.0 : 13.0;

    // DUMP=1: no audio; every preset's knobs as loaded (normalised 0..1, every parameter and effect slot) and its
    // patterns, one line each, for the comparison of the presets (research/presets/parecidos.py)
    if (std::getenv ("DUMP") != nullptr)
    {
        const juce::File file (juce::String::fromUTF8 (argv[2]));
        auto csv = out.getChildFile ("parametros.tsv");
        juce::String text ("index\tname\tcategory\tarp\tstepfx");
        for (int k = 0; k < P::Count; ++k)
            text << "\t" << P::defs()[(size_t) k].id;
        text << "\n";
        for (int preset = 0; preset < (int) Factory::presets().size(); ++preset)
        {
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, rate, block);
            proc.prepareToPlay (rate, block);
            proc.loadSampleNow (file);
            proc.applyFactoryPreset (preset);
            const auto& f = Factory::presets()[(size_t) preset];
            text << preset << "\t" << juce::String::fromUTF8 (f.name) << "\t" << juce::String::fromUTF8 (f.category) << "\t"
                 << (f.arp != nullptr ? juce::String::fromUTF8 (f.arp) : juce::String()) << "\t"
                 << (f.stepFx != nullptr ? juce::String::fromUTF8 (f.stepFx) : juce::String());
            for (int k = 0; k < P::Count; ++k)
                text << "\t" << juce::String (proc.apvts.getParameter (P::defs()[(size_t) k].id)->getValue(), 4);
            text << "\n";
        }
        csv.replaceWithText (text, false, false, "\n");
        std::printf ("%s\n", csv.getFullPathName().toRawUTF8());
        return 0;
    }

    for (int a = 2; a < argc; ++a)
    {
        const juce::File file (juce::String::fromUTF8 (argv[a]));
        for (int preset = 0; preset < (int) Factory::presets().size(); ++preset)
        {
            // PRESETS=index|index...: only those
            if (const char* only = std::getenv ("PRESETS"))
                if (! juce::StringArray::fromTokens (juce::String::fromUTF8 (only), "|", "").contains (juce::String (preset)))
                    continue;
            ReanimaProcessor proc;
            proc.setPlayConfigDetails (0, 2, rate, block);
            proc.prepareToPlay (rate, block);
            if (std::getenv ("SIN_REJILLA") != nullptr)
                proc.engine.fixedGrid.store (false);       // the old control grid, for comparisons
            if (! proc.loadSampleNow (file))
            {
                std::printf ("cannot load %s\n", argv[a]);
                break;
            }
            if (std::getenv ("SNAP") != nullptr)
                proc.setSnapPreference (true);      // as a user who turned on Snap a C
            proc.applyFactoryPreset (preset);
            // SET=id=value|id=value: parameters changed after the preset (to find what a difference depends on)
            if (const char* set = std::getenv ("SET"))
                for (const auto& kv : juce::StringArray::fromTokens (set, "|", ""))
                    if (auto* param = proc.apvts.getParameter (kv.upToFirstOccurrenceOf ("=", false, false)))
                        param->setValueNotifyingHost (param->convertTo0to1 (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
            for (int k = 0; k < 30000; ++k)         // (12 s until 27-12-2026: with a busy computer it recorded an analysis half done)
            {
                proc.serviceMessageThread();
                if (! proc.isLoading())
                    break;
                juce::Thread::sleep (20);
            }
            // KNOBS=1: no audio; every knob as it is once the analysis has ended, one line for each preset
            if (std::getenv ("KNOBS") != nullptr)
            {
                std::printf ("KNOBS\t%d\t%s", preset, Factory::presets()[(size_t) preset].name);
                for (int k = 0; k < P::Count; ++k)
                    std::printf ("\t%s=%s", P::defs()[(size_t) k].id, proc.apvts.getParameter (P::defs()[(size_t) k].id)->getCurrentValueAsText().toRawUTF8());
                if (const auto d = proc.getSample())     // the envelope found, and the one 0.9.5 would have
                    for (const auto* e : { &d->detected, &d->earlierDetected })
                        std::printf ("\tDET %.2f %.2f %.2f %.3f %.2f %.1f pico %.1f inicio %.1f n %d periodo %.2f nota %.2f", e->attack * 1000.0, e->curve, e->decay * 1000.0, e->sustain, e->fadeDbPerSec, e->release * 1000.0, (double) d->peak, (double) d->onset, (int) d->length, (double) d->period, (double) d->rootMidi);
                std::printf ("\n");
                continue;
            }
            proc.serviceMessageThread();
            // SETTLE=ms: the background analysis finished before the first note (A/B: the same start for both)
            if (const char* settle = std::getenv ("SETTLE"))
                for (int waited = 0; waited < std::atoi (settle); waited += 20)
                {
                    juce::Thread::sleep (20);
                    proc.serviceMessageThread();
                }

            const int blocks = (int) (seconds * rate / block);
            juce::AudioBuffer<float> all (2, blocks * block), buf (2, block);
            size_t next = 0;
            double ms = 0.0, worst = 0.0;
            for (int b = 0; b < blocks; ++b)
            {
                const double t0 = (double) b * block / rate, t1 = (double) (b + 1) * block / rate;
                juce::MidiBuffer midi;
                const bool exact = std::getenv ("BLOCK") != nullptr;     // each event at its sample, whatever the block
                while (next < events.size() && (exact ? std::llround (events[next].t * rate) < (juce::int64) (b + 1) * block : events[next].t < t1))
                {
                    const auto& e = events[next++];
                    const int pos = exact ? juce::jlimit (0, block - 1, (int) (std::llround (e.t * rate) - (juce::int64) b * block))
                                          : juce::jlimit (0, block - 1, (int) ((e.t - t0) * rate));
                    midi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, e.note), pos);
                }
                buf.clear();
                const double s = juce::Time::getMillisecondCounterHiRes();
                proc.processBlock (buf, midi);
                const double d = juce::Time::getMillisecondCounterHiRes() - s;
                ms += d;
                worst = std::max (worst, d);
                for (int c = 0; c < 2; ++c)
                    all.copyFrom (c, b * block, buf, c, 0, block);
                if (std::getenv ("BLOCK") != nullptr ? ((juce::int64) b * block) / 4096 != ((juce::int64) (b + 1) * block) / 4096 : b % 16 == 0)
                    proc.serviceMessageThread();        // with BLOCK, at the same samples whatever the block
            }
            const auto name = file.getFileNameWithoutExtension().substring (0, 24) + "__" + juce::String (preset);
            auto wavFile = out.getChildFile (name + ".wav");
            wavFile.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wavFile);
            juce::WavAudioFormat wav;
            if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
                writer->writeFromAudioSampleBuffer (all, twice ? all.getNumSamples() / 2 : 0, twice ? all.getNumSamples() / 2 : all.getNumSamples());
            std::printf ("%s;%d;%s;%.2f;%.3f\n", wavFile.getFileName().toRawUTF8(), preset, Factory::presets()[(size_t) preset].name,
                         100.0 * ms / (seconds * 1000.0), worst);
            std::fflush (stdout);
        }
    }
    return 0;
}
