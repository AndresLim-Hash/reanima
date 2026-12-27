// The extreme audit (24-12-2026), row P02: what a project saved with an earlier version is in this one. The real old plugins are opened
// as a host does, through VST3, never two builds in one process.
//   ReanimaAntiguas guarda <old.vst3> <folder> <sample.wav>   the old build: a project for each case (the sample, an engine, a dozen settings
//                                                             moved), what it plays from it, twice, and what each automation value means
//   ReanimaAntiguas abre <new.vst3> <folder>                  this build opens each project: settings, sound and automation against those
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <cstdio>
#include <map>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace
{
using Audio = juce::AudioBuffer<float>;
constexpr double rate = 48000.0;
constexpr int block = 256, cases = 14;
int failures = 0;

void check (bool ok, const juce::String& what, const juce::String& detail)
{
    std::printf ("[%s] %s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8(), detail.toRawUTF8());
    failures += ok ? 0 : 1;
}

void wait (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

double cpuSeconds()
{
   #if JUCE_WINDOWS
    FILETIME a, b, k, u;
    GetProcessTimes (GetCurrentProcess(), &a, &b, &k, &u);
    const auto s = [] (FILETIME t) { return ((double) t.dwHighDateTime * 4294967296.0 + t.dwLowDateTime) * 1.0e-7; };
    return s (k) + s (u);
   #else
    return (double) std::clock() / CLOCKS_PER_SEC;
   #endif
}

// The analysis runs in the plugin's own threads and VST3 does not tell when it ends: until the process has done nearly nothing for 8 s
// (2 s until 27-12-2026: on a full computer the analysis, at low priority, stood still for longer, and the sound was played without it)
void settle()
{
    wait (600);
    for (int quiet = 0, turns = 0; quiet < 16 && turns < 1200; ++turns)
    {
        const double c = cpuSeconds();
        wait (500);
        quiet = cpuSeconds() - c < 0.03 ? quiet + 1 : 0;
    }
}

struct Clock : juce::AudioPlayHead
{
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (120.0); p.setPpqPosition (ppq); p.setTimeSignature (TimeSignature { 4, 4 }); p.setIsPlaying (true); return p; }
};

struct Host
{
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    Clock clock;
    explicit Host (const juce::String& path) { format.findAllTypesForFile (found, path); }
    std::unique_ptr<juce::AudioPluginInstance> open()
    {
        juce::String error;
        auto p = found.isEmpty() ? nullptr : format.createInstanceFromDescription (*found[0], rate, block, error);
        if (p == nullptr) { check (false, "abrir el plugin", error); return nullptr; }
        p->setPlayHead (&clock);
        // Offline, as when exporting: playing live, Proteccion de CPU lets voices go when the computer is busy, and the same project
        // sounds one way or another (27-12-2026). REANIMA_DIRECTO=1: live, as it was.
        p->setNonRealtime (juce::SystemStats::getEnvironmentVariable ("REANIMA_DIRECTO", "0") != "1");
        p->prepareToPlay (rate, block);
        return p;
    }
    // two notes held in turn and what remains after letting them go
    Audio play (juce::AudioPluginInstance& p)
    {
        Audio out (2, (int) (3.5 * rate) / block * block), buf (std::max (2, std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels())), block);
        clock.ppq = 0.0;
        const auto on = [] (double s) { return (int) (s * rate) / block; };
        for (int b = 0; b < out.getNumSamples() / block; ++b)
        {
            juce::MidiBuffer m;
            if (b == on (0.1)) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            if (b == on (1.2)) { m.addEvent (juce::MidiMessage::noteOff (1, 60), 0); m.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 80), 0); }
            if (b == on (2.4)) m.addEvent (juce::MidiMessage::noteOff (1, 67), 0);
            buf.clear();
            p.processBlock (buf, m);
            for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, b * block, buf, ch, 0, block);
            clock.ppq += block / rate * 2.0;
        }
        return out;
    }
};

bool mine (const juce::AudioProcessorParameter& p) { const auto n = p.getName (64); return n.isNotEmpty() && ! n.startsWith ("MIDI CC") && n != "Bypass"; }
juce::String idOf (juce::AudioProcessorParameter& p)
{
    if (auto* h = dynamic_cast<juce::HostedAudioProcessorParameter*> (&p)) return h->getParameterID();
    return juce::String (p.getParameterIndex());
}

// The sample put in the state the old build wrote of itself: the path, as a project of the time would have it
bool withSample (juce::MemoryBlock& state, const juce::File& sample)
{
    const auto outer = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    if (outer == nullptr) return false;
    auto* component = outer->getChildByName ("IComponent");
    if (component == nullptr) return false;
    juce::MemoryBlock raw;
    if (! raw.fromBase64Encoding (component->getAllSubText())) return false;
    const auto inner = juce::AudioProcessor::getXmlFromBinary (raw.getData(), (int) raw.getSize());
    if (inner == nullptr) return false;
    inner->setAttribute ("samplePath", sample.getFullPathName());
    inner->setAttribute ("sampleName", sample.getFileNameWithoutExtension());
    inner->removeAttribute ("sampleAudio");
    const int was = 8 + (int) juce::ByteOrder::littleEndianInt (juce::addBytesToPointer (raw.getData(), 4)) + 1;
    juce::MemoryBlock fresh;
    juce::AudioProcessor::copyXmlToBinary (*inner, fresh);
    if ((int) raw.getSize() > was) fresh.append (juce::addBytesToPointer (raw.getData(), was), raw.getSize() - (size_t) was);
    component->deleteAllChildElements();
    component->addTextElement (fresh.toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary (*outer, state);
    return true;
}

void writeWav (const juce::File& f, const Audio& a)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (f.createOutputStream());
    juce::WavAudioFormat wav;
    if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)))
        w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples());
}

Audio readWav (const juce::File& f)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true));
    Audio a (2, r != nullptr ? (int) r->lengthInSamples : 0);
    if (r != nullptr) r->read (&a, 0, a.getNumSamples(), 0, true, true);
    return a;
}

double dB (double v) { return 20.0 * std::log10 (v + 1.0e-10); }
double level (const Audio& a) { double s = 0.0; for (int ch = 0; ch < 2; ++ch) { const double r = a.getNumSamples() > 0 ? a.getRMSLevel (ch, 0, a.getNumSamples()) : 0.0; s += r * r; } return dB (std::sqrt (s * 0.5)); }

// b against a: the delay between them (the declared one has changed between versions), and what is left when one is taken from the other
double apart (const Audio& a, const Audio& b, int& at)
{
    const int reach = 400, n = std::min (a.getNumSamples(), b.getNumSamples());
    double best = -1.0; at = 0;
    for (int d = -reach; d <= reach; ++d)
    {
        double c = 0.0;
        for (int i = reach; i < n - reach; i += 3) c += (double) a.getSample (0, i) * b.getSample (0, i + d) + (double) a.getSample (1, i) * b.getSample (1, i + d);
        if (c > best) { best = c; at = d; }
    }
    double left = 0.0, all = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = reach; i < n - reach; ++i) { const double x = a.getSample (ch, i), e = b.getSample (ch, i + at) - x; left += e * e; all += x * x; }
    return 10.0 * std::log10 ((left + 1.0e-18) / (all + 1.0e-18));
}

// The largest difference in any third of an octave from 50 Hz to 16 kHz, of those within 50 dB of the loudest
double tone (const Audio& a, const Audio& b)
{
    constexpr int order = 13, size = 1 << order;
    const auto bands = [&] (const Audio& x)
    {
        juce::dsp::FFT fft (order); juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann);
        std::vector<double> out (26, 0.0); std::vector<float> d ((size_t) size * 2);
        for (int ch = 0; ch < 2; ++ch)
            for (int from = 0; from + size <= x.getNumSamples(); from += size / 2)
            {
                std::fill (d.begin(), d.end(), 0.0f); std::copy_n (x.getReadPointer (ch, from), size, d.data());
                window.multiplyWithWindowingTable (d.data(), (size_t) size); fft.performFrequencyOnlyForwardTransform (d.data());
                for (int k = 1; k < size / 2; ++k) { const int band = (int) std::floor (3.0 * std::log2 (k * rate / size / 50.0)); if (band >= 0 && band < 26) out[(size_t) band] += (double) d[(size_t) k] * d[(size_t) k]; }
            }
        return out;
    };
    const auto x = bands (a), y = bands (b);
    const double top = *std::max_element (x.begin(), x.end());
    double worst = 0.0;
    for (size_t i = 0; i < x.size(); ++i) if (x[i] > top * 1.0e-5 && top > 0.0) worst = std::max (worst, std::abs (10.0 * std::log10 ((y[i] + 1.0e-12) / (x[i] + 1.0e-12))));
    return worst;
}

int save (const juce::String& plugin, const juce::File& folder, const juce::File& sample)
{
    folder.createDirectory();
    Host host (plugin);
    {
        auto p = host.open(); if (p == nullptr) return 1;
        juce::String table;             // what each value of an automation lane says
        for (auto* q : p->getParameters())
            if (mine (*q))
            {
                table << idOf (*q) << "\t" << q->getName (64);
                for (int k = 0; k <= 20; ++k) table << "\t" << q->getText ((float) k / 20.0f, 128);
                table << "\n";
            }
        folder.getChildFile ("automatizacion.tsv").replaceWithText (table);
        p->releaseResources();
    }
    for (int c = 0; c < cases; ++c)
    {
        juce::MemoryBlock state;
        const auto name = "caso" + juce::String (c).paddedLeft ('0', 2);
        {
            auto p = host.open(); if (p == nullptr) return 1;
            wait (300);
            p->getStateInformation (state);
            if (! withSample (state, sample)) { check (false, name, "no se pudo poner el sample"); return 1; }
            p->setStateInformation (state.getData(), (int) state.getSize());
            settle();
            // the same settings in every version that has them: chosen by the name, not by the order
            std::vector<std::pair<juce::uint64, juce::AudioProcessorParameter*>> order;
            for (auto* q : p->getParameters()) if (mine (*q)) order.push_back ({ (juce::uint64) (q->getName (64) + "/" + juce::String (c)).hashCode64(), q });
            std::sort (order.begin(), order.end(), [] (const auto& x, const auto& y) { return x.first < y.first; });
            for (int k = 0; k < (c < 7 ? 0 : 14) && k < (int) order.size(); ++k)
                order[(size_t) k].second->setValueNotifyingHost ((float) ((order[(size_t) k].first >> 20) % 1000) / 999.0f);
            for (auto* q : p->getParameters())
                if (q->getName (64) == "Motor" && c % 7 > 0)            // cases 0 and 7: the engine as it comes
                    q->setValueNotifyingHost ((float) ((c % 7 - 1) % std::max (1, q->getNumSteps())) / (float) std::max (1, q->getNumSteps() - 1));
            settle();
            p->getStateInformation (state);
            juce::String text;
            for (auto* q : p->getParameters()) if (mine (*q)) text << idOf (*q) << "\t" << q->getName (64) << "\t" << q->getCurrentValueAsText() << "\n";
            folder.getChildFile (name + ".tsv").replaceWithText (text);
            p->releaseResources();
        }
        folder.getChildFile (name + ".state").replaceWithData (state.getData(), state.getSize());
        Audio take[2];
        for (auto& a : take)
        {
            auto p = host.open(); if (p == nullptr) return 1;
            p->setStateInformation (state.getData(), (int) state.getSize());
            settle(); a = host.play (*p); p->releaseResources();
        }
        writeWav (folder.getChildFile (name + ".wav"), take[0]);
        int at = 0; const double self = apart (take[0], take[1], at);
        folder.getChildFile (name + ".self").replaceWithText (juce::String (self, 2) + "\t" + juce::String (tone (take[0], take[1]), 3));
        std::printf ("%s: %d bytes, nivel %.1f dB, consigo misma %.1f dB\n", name.toRawUTF8(), (int) state.getSize(), level (take[0]), self);
        std::fflush (stdout);
    }
    return 0;
}

bool same (const juce::String& a, const juce::String& b)
{
    if (a == b) return true;
    if (! a.containsAnyOf ("0123456789") || ! b.containsAnyOf ("0123456789")) return false;
    const double x = a.getDoubleValue(), y = b.getDoubleValue();
    return std::abs (x - y) <= 1.0e-3 * std::max (1.0, std::abs (x)) && a.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") == b.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
}

int openAll (const juce::String& plugin, const juce::File& folder)
{
    Host host (plugin);
    {
        auto p = host.open(); if (p == nullptr) return 1;
        std::map<juce::String, juce::AudioProcessorParameter*> now;
        for (auto* q : p->getParameters()) if (mine (*q)) now[idOf (*q)] = q;
        juce::StringArray lines, gone, moved; lines.addLines (folder.getChildFile ("automatizacion.tsv").loadFileAsString());
        int total = 0;
        for (const auto& line : lines)
        {
            const auto cols = juce::StringArray::fromTokens (line, "\t", "");
            if (cols.size() < 23) continue;
            ++total;
            const auto it = now.find (cols[0]);
            if (it == now.end()) { gone.add (cols[1]); continue; }
            for (int k = 0; k <= 20; ++k)
                if (const auto text = it->second->getText ((float) k / 20.0f, 128); ! same (cols[2 + k], text))
                { moved.add (cols[1] + " al " + juce::String (k * 5) + " %: «" + cols[2 + k] + "» -> «" + text + "»"); break; }
        }
        check (gone.isEmpty(), "automatizacion: siguen todos los mandos", juce::String (total) + " mandos, faltan " + juce::String (gone.size()) + (gone.isEmpty() ? "" : ": " + gone.joinIntoString (", ").substring (0, 700)));
        check (moved.isEmpty(), "automatizacion: el mismo valor quiere decir lo mismo", juce::String (moved.size()) + " cambian" + (moved.isEmpty() ? "" : ": " + moved.joinIntoString ("; ").substring (0, 3000)));
        p->releaseResources();
    }
    for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "caso*.state"))
    {
        juce::MemoryBlock state; file.loadFileAsData (state);
        auto p = host.open(); if (p == nullptr) return 1;
        p->setStateInformation (state.getData(), (int) state.getSize());
        settle();
        std::map<juce::String, juce::AudioProcessorParameter*> now;
        for (auto* q : p->getParameters()) if (mine (*q)) now[idOf (*q)] = q;
        juce::StringArray lines, changed; lines.addLines (file.withFileExtension ("tsv").loadFileAsString());
        for (const auto& line : lines)
        {
            const auto cols = juce::StringArray::fromTokens (line, "\t", "");
            if (cols.size() < 3) continue;
            if (const auto it = now.find (cols[0]); it != now.end() && ! same (cols[2], it->second->getCurrentValueAsText()))
                changed.add (cols[1] + ": «" + cols[2] + "» -> «" + it->second->getCurrentValueAsText() + "»");
        }
        const auto was = readWav (file.withFileExtension ("wav")), is = host.play (*p);
        writeWav (file.getSiblingFile (file.getFileNameWithoutExtension() + "_ahora.wav"), is);
        p->releaseResources();
        const auto self = juce::StringArray::fromTokens (file.withFileExtension ("self").loadFileAsString(), "\t", "");
        int at = 0; const double left = apart (was, is, at), louder = level (is) - level (was), colour = tone (was, is);
        const bool silent = level (was) < -90.0;
        const bool good = silent ? level (is) < -80.0 : left < std::max (-40.0, self[0].getDoubleValue() + 3.0) || (std::abs (louder) < 0.5 && colour < std::max (1.0, self[1].getDoubleValue() * 1.5));
        const auto id = file.getFileNameWithoutExtension();
        check (changed.isEmpty(), id + ": mandos", juce::String (changed.size()) + " cambian" + (changed.isEmpty() ? "" : ": " + changed.joinIntoString ("; ").substring (0, 1200)));
        check (good, id + ": sonido", "resto " + juce::String (left, 1) + " dB (la antigua consigo misma " + self[0] + "), nivel " + juce::String (level (was), 1) + " -> " + juce::String (level (is), 1)
                                         + " dB, tercio de octava que mas cambia " + juce::String (colour, 2) + " dB (consigo misma " + self[1] + "), retardo " + juce::String (at));
        std::fflush (stdout);
    }
    std::printf ("\n%d fallos\n", failures);
    return failures == 0 ? 0 : 1;
}
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 4) return 2;
    const juce::File folder (juce::String::fromUTF8 (argv[3]));
    if (juce::String (argv[1]) == "guarda" && argc > 4) return save (juce::String::fromUTF8 (argv[2]), folder, juce::File (juce::String::fromUTF8 (argv[4])));
    if (juce::String (argv[1]) == "abre") return openAll (juce::String::fromUTF8 (argv[2]), folder);
    return 2;
}
