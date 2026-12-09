// Renders every factory preset on several samples, the same phrase each time, for the preset audit
// (research/presets/auditar_presets.py): a held middle C, a low C, a high C and a four-note chord, then the
// tail. One WAV per preset and sample, and the audio-thread time it took.
//
// Usage: ReanimaPresetRender <out folder> <sample.wav> [more samples...]

#include "PluginProcessor.h"
#include "FactoryPresets.h"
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
            for (int k = 0; k < 600; ++k)
            {
                proc.serviceMessageThread();
                if (! proc.isLoading())
                    break;
                juce::Thread::sleep (20);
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
