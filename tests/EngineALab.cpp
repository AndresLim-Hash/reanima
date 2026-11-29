// Engine A lab (28-11-2026): renders the processor (without its output stage) with a list of notes, each with
// its own start and end, to study how engine A prolongs a sample (docs/motor_a_reconstruccion_2026-11-28.md;
// analysis in research/motorA_2026-11-28/*.py).
//
//   render <sample> <out.wav> <rate> <seconds> <notes> [k=v ...]
//        notes: note:on:off[:velocity] separated by commas, times in seconds (off < 0: never released); p:on:off the pedal
//        k=v: any parameter id with its value in the parameter's own units; also block=, bed=<method>
//   info <sample> [bed=<method>] [dump=<folder>]     detected envelope, landmarks and beds (dump writes them)
#include "PluginProcessor.h"
#include "Reconstruct.h"
#include <cstdio>
#include <map>

using Audio = juce::AudioBuffer<float>;

namespace
{
void writeWav (const juce::File& f, const Audio& a, double rate, int numSamples = -1)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
    juce::WavAudioFormat wav;
    if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)
                                                  .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)))
        w->writeFromAudioSampleBuffer (a, 0, numSamples < 0 ? a.getNumSamples() : numSamples);
}

std::map<juce::String, juce::String> keyValues (int from, int argc, char* argv[])
{
    std::map<juce::String, juce::String> kv;
    for (int i = from; i < argc; ++i)
    {
        const juce::String s = juce::String::fromUTF8 (argv[i]);
        if (s.contains ("="))
            kv[s.upToFirstOccurrenceOf ("=", false, false)] = s.fromFirstOccurrenceOf ("=", false, false);
    }
    return kv;
}

struct Note { int key = 60; double on = 0.0, off = -1.0; float velocity = 1.0f; };

std::vector<Note> parseNotes (const juce::String& text)
{
    std::vector<Note> notes;
    juce::StringArray items;
    items.addTokens (text, ",", "");
    for (const auto& item : items)
    {
        juce::StringArray f;
        f.addTokens (item, ":", "");
        Note n;
        n.key = f[0] == "p" ? -1 : f[0].getIntValue();       // p: the sustain pedal, down at `on`, up at `off`
        n.on = f.size() > 1 ? f[1].getDoubleValue() : 0.0;
        n.off = f.size() > 2 ? f[2].getDoubleValue() : -1.0;
        n.velocity = f.size() > 3 ? (float) f[3].getDoubleValue() : 1.0f;
        notes.push_back (n);
    }
    return notes;
}

bool load (ReanimaProcessor& proc, const juce::File& in)
{
    if (! proc.loadSampleNow (in))
        return false;
    for (int k = 0; k < 3000 && proc.isLoading(); ++k)
    {
        juce::Thread::sleep (10);
        proc.serviceMessageThread();
    }
    proc.serviceMessageThread();
    return true;
}

void setParams (ReanimaProcessor& proc, const std::map<juce::String, juce::String>& kv)
{
    for (const auto& [id, v] : kv)
        if (auto* param = proc.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v.getFloatValue()));
    proc.serviceMessageThread();
}

void applyLabOptions (std::map<juce::String, juce::String>& kv)
{
    Reconstruct::labReportOn = true;
    if (kv.count ("bed"))
        Reconstruct::bedMethod = kv["bed"].getIntValue();
    kv.erase ("bed");
    if (kv.count ("stem"))
        Reconstruct::labStem = kv["stem"].getIntValue();
    kv.erase ("stem");
}

int render (int argc, char* argv[])
{
    const juce::File in (juce::String::fromUTF8 (argv[2])), out (juce::String::fromUTF8 (argv[3]));
    const double rate = juce::String (argv[4]).getDoubleValue();
    const double seconds = juce::String (argv[5]).getDoubleValue();
    const auto notes = parseNotes (juce::String::fromUTF8 (argv[6]));
    auto kv = keyValues (7, argc, argv);
    applyLabOptions (kv);
    const int block = kv.count ("block") ? kv["block"].getIntValue() : 64;
    kv.erase ("block");

    ReanimaProcessor::skipMasterStageForTests = true;
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, rate, block);
    proc.prepareToPlay (rate, block);
    if (! load (proc, in))
    {
        std::printf ("no se pudo cargar %s\n", in.getFullPathName().toRawUTF8());
        return 1;
    }
    std::map<juce::String, juce::String> base { { "volume", "0" }, { "monoBass", "0" } };
    for (const auto& [k, v] : kv)
        base[k] = v;
    setParams (proc, base);

    const int total = (int) (seconds * rate);
    Audio result (2, total), buf (2, block);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        juce::MidiBuffer m;
        for (const auto& note : notes)
        {
            const int on = (int) std::llround (note.on * rate), off = note.off < 0.0 ? -1 : (int) std::llround (note.off * rate);
            if (off >= pos && off < pos + n)
                m.addEvent (note.key < 0 ? juce::MidiMessage::controllerEvent (1, 64, 0) : juce::MidiMessage::noteOff (1, note.key), off - pos);
            if (on >= pos && on < pos + n)
                m.addEvent (note.key < 0 ? juce::MidiMessage::controllerEvent (1, 64, 127) : juce::MidiMessage::noteOn (1, note.key, note.velocity), on - pos);
        }
        Audio view (buf.getArrayOfWritePointers(), 2, n);
        view.clear();
        proc.processBlock (view, m);
        result.copyFrom (0, pos, view, 0, 0, n);
        result.copyFrom (1, pos, view, 1, 0, n);
    }
    writeWav (out, result, rate);
    std::printf ("ok %s pico %.2f dB\n", out.getFileName().toRawUTF8(), juce::Decibels::gainToDecibels (result.getMagnitude (0, total), -200.0f));
    return 0;
}

int info (int argc, char* argv[])
{
    const juce::File in (juce::String::fromUTF8 (argv[2]));
    auto kv = keyValues (3, argc, argv);
    applyLabOptions (kv);
    ReanimaProcessor::skipMasterStageForTests = true;
    ReanimaProcessor proc;
    proc.setPlayConfigDetails (0, 2, 48000.0, 64);
    proc.prepareToPlay (48000.0, 64);
    if (! load (proc, in))
        return 1;
    const auto s = proc.getSample();
    if (s == nullptr)
        return 1;
    const auto& d = s->detected;
    const double sr = s->sampleRate;
    std::printf ("nombre=%s\nsr=%.0f\nlongitud_s=%.4f\nonset_s=%.4f\npico_s=%.4f\nrodilla_s=%.4f\nsostenido_s=%.4f\nfin_util_s=%.4f\n",
                 s->name.toRawUTF8(), sr, s->length / sr, s->onset / sr, s->peak / sr, s->knee / sr, s->sustainPos / sr, s->usableEnd / sr);
    std::printf ("ataque=%.4f\ncurva=%.3f\ndecay=%.4f\nsustain=%.4f\ncaida_dBs=%.3f\nrelease=%.4f\n", d.attack, d.curve, d.decay, d.sustain,
                 d.fadeDbPerSec, d.release);
    std::printf ("tonal=%d\nperiodo=%.4f\nf0=%.3f\ncama_inicio_s=%.4f\ncama_fin_s=%.4f\ncama_long_s=%.4f\ncoherencia=%.4f\ncama_origen=%d\n",
                 s->pitched ? 1 : 0, s->period, s->period > 0 ? sr / s->period : 0.0, s->bedStart / sr, s->bedEnd / sr,
                 s->bedBright.length / sr, s->bedBright.coherence, s->bedBright.origin);
    std::printf ("%s", Reconstruct::labReport.toRawUTF8());
    if (kv.count ("dump"))
    {
        const juce::File dir (kv["dump"]);
        dir.createDirectory();
        constexpr int pad = SampleData::Bed::pad;
        auto dumpBed = [&] (const SampleData::Bed& b, const char* name)
        {
            if (b.length <= 0)
                return;
            Audio a (2, b.length);
            for (int ch = 0; ch < 2; ++ch)
                a.copyFrom (ch, 0, b.audio, ch, pad, b.length);
            writeWav (dir.getChildFile (name), a, sr);
        };
        dumpBed (s->bedBright, "cama_brillante.wav");
        dumpBed (s->bedDark, "cama_oscura.wav");
        writeWav (dir.getChildFile ("sample.wav"), s->audio, sr, s->length);
        juce::String env;
        for (size_t i = 0; i < s->env.size(); ++i)
            env << juce::String (s->env[i], 6) << "\n";
        dir.getChildFile ("envolvente.txt").replaceWithText (env);
    }
    return 0;
}
}

int main (int argc, char* argv[])
{
    ReanimaProcessor::loadKeyboardCalibration = false;     // the plugin as it is, whatever this computer's keyboard
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String mode = argc > 1 ? juce::String (argv[1]) : juce::String();
    if (mode == "render" && argc >= 7)
        return render (argc, argv);
    if (mode == "info" && argc >= 3)
        return info (argc, argv);
    std::printf ("uso: render <sample> <out.wav> <rate> <segundos> <notas> [k=v...] | info <sample> [dump=<carpeta>]\n");
    return 1;
}
