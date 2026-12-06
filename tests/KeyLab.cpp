// Key and note lab (01-12-2026): every audio file under the folders given, read as the sample browser reads it (its
// first 30 s), through the browser's present analysis (Catalog::readName, listen, decide) and the new one
// (Tonal::analyse), one CSV row each, for research/tonalidad_2026-12-01. Only reads.
//   ReanimaKeyLab <out.csv> <threads> <folder> [folder...]
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include "SampleLibrary.h"
#include "TonalAnalysis.h"
#include <cstdio>
#include <mutex>
#include <map>

namespace
{
std::mutex outLock;
FILE* out = nullptr;
std::atomic<int> done { 0 };

juce::String csv (const juce::String& s) { return "\"" + s.replace ("\"", "'") + "\""; }

void one (const juce::File& file, const juce::File& root)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return;
    const double rate = reader->sampleRate;
    const int ch = (int) juce::jlimit (1u, 2u, reader->numChannels);
    const int len = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (30.0 * rate));
    if (len <= 0)
        return;
    juce::AudioBuffer<float> audio (ch, len);
    if (! reader->read (&audio, 0, len, 0, true, ch > 1))
        return;
    const double fileSeconds = reader->lengthInSamples / rate;

    juce::StringArray folders;
    for (auto p = file.getParentDirectory(); p != root && p.isAChildOf (root); p = p.getParentDirectory())
        folders.insert (0, p.getFileName());

    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    Catalog::Entry e;
    e.seconds = fileSeconds;
    e.rate = rate;
    e.name = file.getFileNameWithoutExtension();
    const auto heard = Catalog::listen (audio, len, rate, e.name);
    const auto reading = Catalog::readName (file.getFileName(), folders);
    Catalog::decide (e, reading, &heard);
    const auto t1 = juce::Time::getMillisecondCounterHiRes();
    const auto f = Tonal::analyse (audio, len, rate);
    const auto r = Tonal::decide (f, heard.keyRoot, heard.keyMinor);
    const auto t2 = juce::Time::getMillisecondCounterHiRes();

    juce::String row;
    row << csv (file.getRelativePathFrom (root)) << "," << csv (root.getFileName()) << "," << juce::String (fileSeconds, 3) << "," << rate
        // the name
        << "," << reading.keyRoot << "," << (int) reading.keyMinor << "," << reading.noteClass << "," << reading.instrument << "," << reading.kind
        << "," << reading.harmony
        // the browser now
        << "," << e.keyRoot << "," << (int) e.keyMinor << "," << (int) e.keyFrom << "," << juce::String (e.keySure, 3)
        << "," << heard.keyRoot << "," << (int) heard.keyMinor << "," << juce::String (heard.keySure, 3)
        << "," << juce::String (heard.noteMidi, 2) << "," << juce::String (heard.noteSure, 3) << "," << heard.pitchClasses
        << "," << juce::String (heard.percussive, 3) << "," << (int) heard.loopLikely << "," << juce::String (heard.bpm, 1)
        << "," << e.kind << "," << (int) e.kindFrom << "," << e.instrument << "," << e.harmony << "," << e.tonal
        << "," << juce::String (e.noteMidi, 2) << "," << (int) e.noteFrom
        // the new analysis
        << "," << juce::String (f.soundSeconds, 3) << "," << juce::String (f.percussiveShare, 4) << "," << juce::String (f.pitchedShare, 4)
        << "," << juce::String (f.voicedFrames, 4) << "," << juce::String (f.meanPolyphony, 3) << "," << juce::String (f.chordFrames, 4)
        << "," << juce::String (f.tuningCents, 1) << "," << f.segments << "," << juce::String (f.change, 4)
        << "," << juce::String (f.topPcShare, 4) << "," << juce::String (f.topNoteShare, 4)
        << "," << juce::String (f.yinMidi, 2) << "," << juce::String (f.yinSure, 3)
        << "," << r.keyRoot << "," << (int) r.keyMinor << "," << juce::String (r.keyFit, 4) << "," << juce::String (r.keyMargin, 4)
        << "," << juce::String (t1 - t0, 1) << "," << juce::String (t2 - t1, 1);
    for (const float v : f.pcs) row << "," << juce::String (v, 4);
    for (const float v : f.bass) row << "," << juce::String (v, 4);
    for (const float v : f.notes) row << "," << juce::String (v, 4);
    for (int s = 0; s < 8; ++s)
        for (int i = 0; i < 12; ++i)
            row << "," << (s < f.segments ? juce::String (f.segmentPcs[(size_t) s][(size_t) i], 3) : juce::String ("0"));
    row << "," << (int) r.what << "," << (int) r.level << "," << juce::String (r.noteMidi, 2) << "," << r.chordRoot << "," << r.chordKind
        << "," << r.keyRoot << "," << (int) r.keyMinor;
    const std::lock_guard<std::mutex> g (outLock);
    std::fprintf (out, "%s\n", row.toRawUTF8());
    const int k = ++done;
    if (k % 250 == 0)
    {
        std::fflush (out);
        std::printf ("%d\n", k);
        std::fflush (stdout);
    }
}
}

// Known chords and progressions made of real piano notes (Iowa, mf), for what names cannot check: each note from its
// onset, 3 s per chord (a progression: 1 s per chord, twice round). Named with what they are.
int mix (const juce::File& iowa, const juce::File& outDir)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const char* names[] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    std::map<int, juce::AudioBuffer<float>> notes;
    const double rate = 44100.0;
    const auto note = [&] (int midi) -> const juce::AudioBuffer<float>&
    {
        auto it = notes.find (midi);
        if (it != notes.end())
            return it->second;
        auto& b = notes[midi];
        const auto f = iowa.getChildFile (juce::String ("Piano.mf.") + names[midi % 12] + juce::String (midi / 12 - 1) + ".aiff");
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
        if (r == nullptr)
            return b;
        juce::AudioBuffer<float> all (1, (int) r->lengthInSamples);
        r->read (&all, 0, all.getNumSamples(), 0, true, false);
        const float peak = all.getMagnitude (0, 0, all.getNumSamples());
        int start = 0;
        while (start < all.getNumSamples() && std::abs (all.getSample (0, start)) < 0.02f * peak)
            ++start;
        const int len = std::min ((int) (4.0 * rate), all.getNumSamples() - start);
        b.setSize (1, std::max (1, len));
        b.clear();
        if (len > 0)
            b.copyFrom (0, 0, all, 0, start, len);
        return b;
    };
    const auto write = [&] (const juce::String& name, const juce::AudioBuffer<float>& audio)
    {
        auto f = outDir.getChildFile (name + ".wav");
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> s = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto copy = audio;
        const float peak = copy.getMagnitude (0, 0, copy.getNumSamples());
        if (peak > 0.0f)
            copy.applyGain (0.7f / peak);
        if (auto w = wav.createWriterFor (s, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (copy, 0, copy.getNumSamples());
    };
    const auto add = [&] (juce::AudioBuffer<float>& into, int midi, int at, int length)
    {
        const auto& n = note (midi);
        const int len = std::min ({ length, n.getNumSamples(), into.getNumSamples() - at });
        for (int i = 0; i < len; ++i)
        {
            const float fade = i > len - 2000 ? (float) (len - i) / 2000.0f : 1.0f;
            into.addSample (0, at + i, n.getSample (0, i) * fade);
        }
    };
    struct Kind { const char* suffix; std::vector<int> iv; };
    const std::vector<Kind> kinds { { "maj", { 0, 4, 7 } }, { "min", { 0, 3, 7 } }, { "7", { 0, 4, 7, 10 } }, { "m7", { 0, 3, 7, 10 } },
                                    { "maj7", { 0, 4, 7, 11 } }, { "sus4", { 0, 5, 7 } }, { "dim", { 0, 3, 6 } } };
    outDir.createDirectory();
    int made = 0;
    for (int root = 48; root < 60; ++root)          // C3 .. B3 (C4 = 60)
        for (const auto& k : kinds)
            for (int inversion = 0; inversion < 2; ++inversion)
            {
                juce::AudioBuffer<float> b (1, (int) (3.0 * rate));
                b.clear();
                for (size_t i = 0; i < k.iv.size(); ++i)
                    add (b, root + k.iv[i] + (inversion == 1 && i == 0 ? 12 : 0), 0, b.getNumSamples());
                add (b, root - 12, 0, b.getNumSamples());      // the root in the bass
                write (juce::String ("acorde_") + names[root % 12] + "_" + k.suffix + (inversion ? "_inv" : ""), b);
                ++made;
            }
    // progressions: major I-vi-IV-V, minor i-VI-III-VII (natural minor), 1 s each chord, twice
    for (int key = 0; key < 12; ++key)
        for (const bool minor : { false, true })
        {
            const std::vector<std::vector<int>> chords = minor ? std::vector<std::vector<int>> { { 0, 3, 7 }, { 8, 12, 15 }, { 3, 7, 10 }, { 10, 14, 17 } }
                                                               : std::vector<std::vector<int>> { { 0, 4, 7 }, { 9, 12, 16 }, { 5, 9, 12 }, { 7, 11, 14 } };
            juce::AudioBuffer<float> b (1, (int) (8.0 * rate));
            b.clear();
            const int base = 48 + key;
            for (int round = 0; round < 2; ++round)
                for (size_t c = 0; c < chords.size(); ++c)
                {
                    const int at = (int) ((round * 4 + (int) c) * rate);
                    for (const int iv : chords[c])
                        add (b, base + iv, at, (int) rate);
                    add (b, base + chords[c][0] - 12, at, (int) rate);
                }
            write (juce::String ("progresion_") + names[key] + (minor ? "m" : ""), b);
            ++made;
        }
    std::printf ("%d archivos\n", made);
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc == 4 && juce::String (argv[1]) == "--mezclar")
        return mix (juce::File (juce::String::fromUTF8 (argv[2])), juce::File (juce::String::fromUTF8 (argv[3])));
    if (argc < 4)
    {
        std::printf ("ReanimaKeyLab <out.csv> <threads> <folder> [folder...]\n");
        return 1;
    }
    out = std::fopen (argv[1], "wb");
    if (out == nullptr)
        return 1;
    juce::String head ("path,set,seconds,rate,name_key,name_minor,name_pc,name_inst,name_kind,name_harmony,"
                       "cur_key,cur_minor,cur_from,cur_sure,heard_key,heard_minor,heard_sure,heard_note,heard_note_sure,heard_pcs,"
                       "heard_perc,heard_loop,heard_bpm,cur_kind,cur_kind_from,cur_inst,cur_harmony,cur_tonal,cur_note,cur_note_from,"
                       "sound_s,perc_share,pitched_share,voiced,poly,chord_frames,tuning,segments,change,top_pc,top_note,yin_midi,yin_sure,"
                       "new_key,new_minor,key_fit,key_margin,ms_cur,ms_new");
    for (int i = 0; i < 12; ++i) head << ",pc" << i;
    for (int i = 0; i < 12; ++i) head << ",bass" << i;
    for (int i = 0; i < 88; ++i) head << ",n" << (21 + i);
    for (int s = 0; s < 8; ++s)
        for (int i = 0; i < 12; ++i)
            head << ",s" << s << "_" << i;
    head << ",c_what,c_level,c_note,c_chord_root,c_chord_kind,c_key,c_minor";
    std::fprintf (out, "%s\n", head.toRawUTF8());

    const int threads = juce::jlimit (1, 32, std::atoi (argv[2]));
    juce::ThreadPool pool (juce::ThreadPoolOptions().withNumberOfThreads (threads));
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    int queued = 0;
    for (int a = 3; a < argc; ++a)
    {
        const juce::File root (juce::String::fromUTF8 (argv[a]));
        for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3", juce::File::findFiles))
        {
            const auto file = entry.getFile();
            if (file.getFileName().startsWith ("._"))
                continue;
            pool.addJob ([file, root] { one (file, root); });
            ++queued;
        }
    }
    std::printf ("%d archivos en cola\n", queued);
    while (pool.getNumJobs() > 0)
        juce::Thread::sleep (200);
    std::fclose (out);
    std::printf ("hecho: %d en %.1f s\n", done.load(), (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0);
    return 0;
}
