// Loops through STEP FX, CHD and ARP · SEQ (13-12-2026, Fase 5): renders recipes for the A/B examples and measures
// what could go wrong in each (clipping, clicks, the stereo cancelling in mono, timing off the grid, CPU).
//
// Usage: ReanimaLoopLab <recipes.tsv> <out folder>
//        ReanimaLoopLab --lista <out.tsv>        the ARP · SEQ and STEP FX presets, with their categories
// A recipe is one line, tab separated:
//   id  loop.wav  bpm  bars  clip  settings  arp preset  step fx preset
//   clip: notes as  note:start:length  in beats, separated by spaces ("60:0:16 64:4:4"); empty: no notes
//   settings: param id = value in the knob's units, separated by |  ("playMode=1|loopPlay=1|chdOn=1")
//   presets: by name, or empty
// Each recipe writes <id>.wav (24 bits) and a line of results.tsv.

#include "PluginProcessor.h"
#include "PatternPresets.h"
#include <chrono>
#include <cstdio>

namespace
{
using Audio = juce::AudioBuffer<float>;

struct Head : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0, rate = 48000.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        i.setIsPlaying (true);
        i.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        i.setPpqPosition (ppq);
        i.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        i.setTimeInSamples ((juce::int64) (ppq * 60.0 / bpm * rate));
        i.setTimeInSeconds (ppq * 60.0 / bpm);
        return i;
    }
};

int clicksIn (const Audio& y, int from)
{
    int count = 0;
    const int w = 480;
    for (int ch = 0; ch < y.getNumChannels(); ++ch)
    {
        const float* x = y.getReadPointer (ch);
        const int n = y.getNumSamples();
        std::vector<double> d2 ((size_t) n, 0.0), sum ((size_t) n + 1, 0.0);
        for (int i = 2; i < n; ++i)
            d2[(size_t) i] = std::abs ((double) x[i] - 2.0 * x[i - 1] + x[i - 2]);
        for (int i = 0; i < n; ++i)
            sum[(size_t) i + 1] = sum[(size_t) i] + d2[(size_t) i];
        for (int i = std::max (from, w); i + w < n; ++i)
        {
            const double around = (sum[(size_t) (i + w)] - sum[(size_t) (i - w)]) / (2 * w);
            if (d2[(size_t) i] > 12.0 * around + 1.0e-4)
            {
                ++count;
                i += w;
            }
        }
    }
    return count;
}

// How far the hits are from the sixteenth-note grid (ms, median): a timing that slipped shows here.
double gridOffsetMs (const Audio& y, double rate, double bpm)
{
    const int hop = 128;
    std::vector<double> e;
    for (int i = 0; i + hop <= y.getNumSamples(); i += hop)
    {
        double s = 0.0;
        for (int ch = 0; ch < y.getNumChannels(); ++ch)
            for (int k = 0; k < hop; ++k)
                s += (double) y.getSample (ch, i + k) * y.getSample (ch, i + k);
        e.push_back (10.0 * std::log10 (s / hop + 1.0e-12));
    }
    std::vector<double> offs;
    const double sixteenth = 60.0 / bpm / 4.0 * rate;
    for (size_t i = 4; i < e.size(); ++i)
        if (e[i] - e[i - 4] > 12.0 && e[i] > -45.0 && e[i] >= e[i - 1])
        {
            const double t = (double) i * hop;
            const double grid = std::round (t / sixteenth) * sixteenth;
            offs.push_back (std::abs (t - grid) / rate * 1000.0);
            i += 8;
        }
    if (offs.empty())
        return -1.0;
    std::sort (offs.begin(), offs.end());
    return offs[offs.size() / 2];
}

void writeWav (const juce::File& f, const Audio& a, double rate)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
    juce::WavAudioFormat wav;
    if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
        w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
}
} // namespace

int main (int argc, char* argv[])
{
    ReanimaProcessor::loadKeyboardCalibration = false;
    juce::ScopedJuceInitialiser_GUI juce;
    ReanimaProcessor::offerDemo = false;
    if (argc >= 3 && juce::String (argv[1]) == "--lista")
    {
        juce::String t ("tipo\tcategoria\tnombre\n");
        for (const auto& p : PatternPresets::arp())
            t << "arp\t" << p.category << "\t" << p.name << "\n";
        for (const auto& p : PatternPresets::stepFx())
            t << "stepfx\t" << p.category << "\t" << p.name << "\n";
        juce::File (juce::String::fromUTF8 (argv[2])).replaceWithText (t, false, false, "\n");
        return 0;
    }
    if (argc < 3)
    {
        std::printf ("usage: ReanimaLoopLab <recipes.tsv> <out folder>\n");
        return 1;
    }
    const double rate = 48000.0;
    const int block = 256;
    const juce::File out (juce::String::fromUTF8 (argv[2]));
    out.createDirectory();
    juce::StringArray lines;
    juce::File (juce::String::fromUTF8 (argv[1])).readLines (lines);
    auto results = out.getChildFile ("results.tsv");
    if (! results.existsAsFile())
        results.replaceWithText ("id\tpeak_db\tclipped\tclicks\tmono_loss_db\tcorrelation\tgrid_ms\trms_db\tcpu_pct\tcpu_worst_pct\tseconds\n", false, false, "\n");

    for (const auto& line : lines)
    {
        if (line.trim().isEmpty() || line.startsWith ("#"))
            continue;
        juce::StringArray f;
        f.addTokens (line, "\t", "");
        while (f.size() < 8)
            f.add ({});
        const auto id = f[0];
        if (out.getChildFile (id + ".wav").existsAsFile())
            continue;                                      // done in an earlier run
        const juce::File loop (f[1]);
        Head head;
        head.bpm = f[2].getDoubleValue();
        head.rate = rate;
        const double bars = f[3].getDoubleValue();

        ReanimaProcessor proc;
        proc.enableAllBuses();
        proc.engine.keySeeds.store (true);                 // the same render every time
        proc.setPlayHead (&head);
        proc.setRateAndBufferSizeDetails (rate, block);
        proc.prepareToPlay (rate, block);
        if (! proc.loadSampleNow (loop))
        {
            std::printf ("%s: cannot load %s\n", id.toRawUTF8(), loop.getFullPathName().toRawUTF8());
            continue;
        }
        const auto setId = [&] (const juce::String& pid, float v)
        {
            if (auto* q = proc.apvts.getParameter (pid))
                q->setValueNotifyingHost (q->convertTo0to1 (v));
            else
                std::printf ("%s: no parameter %s\n", id.toRawUTF8(), pid.toRawUTF8());
        };
        if (f[6].isNotEmpty())
        {
            const int k = PatternPresets::findArp (f[6]);
            if (k >= 0) proc.applyArpPreset (k); else std::printf ("%s: no ARP preset %s\n", id.toRawUTF8(), f[6].toRawUTF8());
        }
        if (f[7].isNotEmpty())
        {
            const int k = PatternPresets::findStepFx (f[7]);
            if (k >= 0) proc.applyStepFxPreset (k); else std::printf ("%s: no STEP FX preset %s\n", id.toRawUTF8(), f[7].toRawUTF8());
        }
        for (const auto& kv : juce::StringArray::fromTokens (f[5], "|", ""))
            if (kv.contains ("="))
                setId (kv.upToFirstOccurrenceOf ("=", false, false).trim(), kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
        for (int k = 0; k < 50; ++k)
        {
            proc.serviceMessageThread();
            if (! proc.isLoading()) break;
            juce::Thread::sleep (10);
        }

        struct Ev { double beat; juce::MidiMessage m; };
        std::vector<Ev> evs;
        for (const auto& n : juce::StringArray::fromTokens (f[4], " ", ""))
        {
            const auto parts = juce::StringArray::fromTokens (n, ":", "");
            if (parts.size() < 3) continue;
            const int note = parts[0].getIntValue();
            const double s = parts[1].getDoubleValue(), l = parts[2].getDoubleValue();
            const float vel = parts.size() > 3 ? parts[3].getFloatValue() : 0.8f;
            evs.push_back ({ s, juce::MidiMessage::noteOn (1, note, vel) });
            evs.push_back ({ s + l, juce::MidiMessage::noteOff (1, note) });
        }
        std::stable_sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.beat < b.beat || (a.beat == b.beat && a.m.isNoteOff() && b.m.isNoteOn()); });

        const double secondsPerBeat = 60.0 / head.bpm;
        const int total = (int) ((bars * 4.0 * secondsPerBeat + 2.0) * rate) / block * block;
        Audio all (2, total);
        juce::MidiBuffer midi;
        size_t next = 0;
        double worst = 0.0, used = 0.0;
        for (int pos = 0; pos < total; pos += block)
        {
            midi.clear();
            head.ppq = pos / rate / secondsPerBeat;
            for (; next < evs.size() && evs[next].beat * secondsPerBeat * rate < pos + block; ++next)
                midi.addEvent (evs[next].m, juce::jlimit (0, block - 1, (int) (evs[next].beat * secondsPerBeat * rate) - pos));
            Audio buf (std::max (proc.getTotalNumInputChannels(), 2), block);
            buf.clear();
            const auto t0 = std::chrono::high_resolution_clock::now();
            proc.processBlock (buf, midi);
            const double ms = std::chrono::duration<double, std::milli> (std::chrono::high_resolution_clock::now() - t0).count();
            used += ms;
            worst = std::max (worst, ms);
            for (int ch = 0; ch < 2; ++ch)
                all.copyFrom (ch, pos, buf, ch, 0, block);
        }
        // measures
        double peak = 0.0, sl = 0.0, sr = 0.0, slr = 0.0, sm = 0.0;
        int clipped = 0;
        for (int i = 0; i < total; ++i)
        {
            const double l = all.getSample (0, i), r = all.getSample (1, i);
            peak = std::max ({ peak, std::abs (l), std::abs (r) });
            clipped += (std::abs (l) >= 1.0 ? 1 : 0) + (std::abs (r) >= 1.0 ? 1 : 0);
            sl += l * l; sr += r * r; slr += l * r; sm += 0.25 * (l + r) * (l + r);
        }
        const double stereo = 0.5 * (sl + sr);
        const double monoLoss = stereo > 0 ? 10.0 * std::log10 ((sm + 1.0e-20) / stereo) : 0.0;
        const double corr = (sl > 0 && sr > 0) ? slr / std::sqrt (sl * sr) : 1.0;
        const double blockMs = block / rate * 1000.0;
        writeWav (out.getChildFile (id + ".wav"), all, rate);
        const juce::String row = id + "\t" + juce::String (20.0 * std::log10 (peak + 1.0e-12), 2) + "\t" + juce::String (clipped) + "\t"
                               + juce::String (clicksIn (all, (int) (0.02 * rate))) + "\t" + juce::String (monoLoss, 2) + "\t" + juce::String (corr, 3) + "\t"
                               + juce::String (gridOffsetMs (all, rate, head.bpm), 1) + "\t" + juce::String (10.0 * std::log10 (stereo / total + 1.0e-20), 2) + "\t"
                               + juce::String (100.0 * used / (total / block) / blockMs, 1) + "\t" + juce::String (100.0 * worst / blockMs, 1) + "\t"
                               + juce::String (total / rate, 2) + "\n";
        results.appendText (row, false, false, "\n");
        std::printf ("%s", row.toRawUTF8());
        std::fflush (stdout);
    }
    return 0;
}
