#include "SampleLibrary.h"
#include "SampleAnalysis.h"
#include "KeyDetect.h"
#include <set>
#include <cstring>

namespace Catalog
{
namespace
{
juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

constexpr double listenSeconds = 30.0;      // what the analysis reads of each file
constexpr int formatVersion = 3;      // 3 (13-12-2026): the notes that sound and the lowest; 2 (01-12-2026): the analysis of pitch (Tonal); 1 is read, and analysed again

// The words that say what a sample is, in Spanish and English, as libraries name their files and folders. A word
// counts when it is a whole word of the name, or when it is long (5 letters or more) and inside one ("drumloop").
struct Word { const char* text; int what; };
const Word instrumentWords[] = {
    { "piano", Piano }, { "pianos", Piano }, { "pno", Piano }, { "grand", Piano }, { "upright", Piano },
    { "keys", Keys }, { "rhodes", Keys }, { "wurli", Keys }, { "wurlitzer", Keys }, { "organ", Keys }, { "organo", Keys }, { "órgano", Keys },
    { "clav", Keys }, { "clavinet", Keys }, { "epiano", Keys }, { "ep", Keys }, { "teclado", Keys }, { "teclados", Keys }, { "harpsichord", Keys },
    { "guitar", Guitar }, { "guitars", Guitar }, { "gtr", Guitar }, { "guitarra", Guitar }, { "acoustic", Guitar }, { "strum", Guitar },
    { "bass", Bass }, { "bajo", Bass }, { "sub", Bass }, { "808", Bass }, { "reese", Bass }, { "bassline", Bass },
    { "drum", Drums }, { "drums", Drums }, { "kit", Drums }, { "kick", Drums }, { "kicks", Drums }, { "snare", Drums }, { "snares", Drums },
    { "hat", Drums }, { "hats", Drums }, { "hihat", Drums }, { "hihats", Drums }, { "clap", Drums }, { "claps", Drums }, { "tom", Drums },
    { "toms", Drums }, { "cymbal", Drums }, { "crash", Drums }, { "ride", Drums }, { "rim", Drums }, { "rimshot", Drums }, { "bombo", Drums },
    { "caja", Drums }, { "platillo", Drums }, { "break", Drums }, { "breakbeat", Drums }, { "bateria", Drums }, { "batería", Drums }, { "snap", Drums },
    { "perc", Percussion }, { "percs", Percussion }, { "percussion", Percussion }, { "percusion", Percussion }, { "percusión", Percussion },
    { "shaker", Percussion }, { "conga", Percussion }, { "congas", Percussion }, { "bongo", Percussion }, { "bongos", Percussion },
    { "tambourine", Percussion }, { "pandereta", Percussion }, { "cowbell", Percussion }, { "djembe", Percussion }, { "cajon", Percussion },
    { "tabla", Percussion }, { "triangle", Percussion }, { "timbal", Percussion }, { "timbales", Percussion }, { "guiro", Percussion },
    { "string", Strings }, { "strings", Strings }, { "violin", Strings }, { "violín", Strings }, { "viola", Strings }, { "cello", Strings },
    { "chelo", Strings }, { "violonchelo", Strings }, { "contrabass", Strings }, { "pizz", Strings }, { "pizzicato", Strings }, { "cuerdas", Strings },
    { "orchestra", Strings }, { "orquesta", Strings },
    { "synth", Synth }, { "synths", Synth }, { "sintes", Synth }, { "sinte", Synth }, { "lead", Synth }, { "leads", Synth }, { "pluck", Synth },
    { "plucks", Synth }, { "arp", Synth }, { "saw", Synth }, { "supersaw", Synth }, { "stab", Synth }, { "stabs", Synth },
    { "pad", Pad }, { "pads", Pad },
    { "vocal", Vocals }, { "vocals", Vocals }, { "vox", Vocals }, { "voice", Vocals }, { "voz", Vocals }, { "voces", Vocals }, { "choir", Vocals },
    { "coro", Vocals }, { "acapella", Vocals }, { "chant", Vocals },
    { "brass", Winds }, { "trumpet", Winds }, { "trompeta", Winds }, { "sax", Winds }, { "saxophone", Winds }, { "flute", Winds }, { "flauta", Winds },
    { "horn", Winds }, { "horns", Winds }, { "trombone", Winds }, { "clarinet", Winds }, { "woodwind", Winds }, { "metales", Winds }, { "vientos", Winds },
    { "bell", Bells }, { "bells", Bells }, { "mallet", Bells }, { "mallets", Bells }, { "marimba", Bells }, { "vibraphone", Bells }, { "glock", Bells },
    { "glockenspiel", Bells }, { "kalimba", Bells }, { "celesta", Bells }, { "campana", Bells }, { "campanas", Bells },
    { "fx", Fx }, { "sfx", Fx }, { "riser", Fx }, { "impact", Fx }, { "sweep", Fx }, { "downlifter", Fx }, { "uplifter", Fx }, { "whoosh", Fx },
    { "foley", Fx }, { "noise", Fx }, { "efectos", Fx },
};
const Word kindWords[] = {
    { "loop", Loop }, { "loops", Loop }, { "lp", Loop }, { "groove", Loop },
    { "oneshot", OneShot }, { "one-shot", OneShot }, { "oneshots", OneShot }, { "shot", OneShot }, { "shots", OneShot }, { "hit", OneShot }, { "hits", OneShot },
    { "texture", Texture }, { "textures", Texture }, { "textura", Texture }, { "texturas", Texture },
    { "ambient", Ambient }, { "ambience", Ambient }, { "atmos", Ambient }, { "atmosphere", Ambient }, { "ambiente", Ambient }, { "soundscape", Ambient },
    { "drone", Drone }, { "drones", Drone },
    { "phrase", Phrase }, { "phrases", Phrase }, { "frase", Phrase }, { "frases", Phrase },
};
const char* chordWords[] = { "chord", "chords", "acorde", "acordes", "chd", "maj7", "min7", "m7", "maj9", "m9", "sus2", "sus4", "dim", "aug", "add9", "7th", "9th" };

juce::StringArray wordsOf (const juce::String& text)
{
    juce::StringArray out;
    juce::String current;
    for (auto c : text.toLowerCase())
    {
        if (juce::CharacterFunctions::isLetterOrDigit (c) || c == '#' || c > 127)
            current += c;
        else
        {
            if (current.isNotEmpty())
                out.add (current);
            current.clear();
        }
    }
    if (current.isNotEmpty())
        out.add (current);
    return out;
}

bool matches (const juce::StringArray& words, const char* keyword)
{
    const auto k = juce::String::fromUTF8 (keyword);
    for (const auto& w : words)
        if (w == k || (k.length() >= 5 && w.contains (k)))
            return true;
    return false;
}

int firstMatch (const juce::StringArray& words, const Word* list, size_t count, juce::String* word = nullptr)
{
    // the first word of the name that says something (names are read left to right: "Kick_Bass" is a kick)
    for (const auto& w : words)
        for (size_t i = 0; i < count; ++i)
        {
            const auto k = juce::String::fromUTF8 (list[i].text);
            if (w == k || (k.length() >= 5 && w.contains (k)))
            {
                if (word != nullptr)
                    *word = k;
                return list[i].what;
            }
        }
    return -1;
}

// Tonal's reasons, kept in the catalogue as a number
const char* const whyTexts[] = { "", "casi no suena", "sin notas", "golpes", "ruido o sin altura clara", "encaja en varias tonalidades", "pocas notas" };
int whyCode (const char* why)
{
    for (int i = 1; i < (int) std::size (whyTexts); ++i)
        if (std::strcmp (why, whyTexts[i]) == 0)
            return i;
    return 0;
}
const char* whyText (int code) { return code > 0 && code < (int) std::size (whyTexts) ? whyTexts[code] : ""; }

int registerOf (float midi)
{
    if (midi < 0.0f) return -1;
    if (midi < 40.0f) return 0;
    if (midi < 55.0f) return 1;
    if (midi < 72.0f) return 2;
    return 3;
}

void writeEntry (juce::OutputStream& o, const Entry& e)
{
    o.writeString (e.path); o.writeString (e.name); o.writeString (e.folder);
    o.writeInt64 (e.size); o.writeInt64 (e.modified); o.writeInt64 ((juce::int64) e.print);
    o.writeDouble (e.seconds); o.writeDouble (e.rate); o.writeInt (e.channels); o.writeInt (e.bits); o.writeString (e.format);
    o.writeFloat (e.bpm); o.writeByte ((char) e.bpmFrom); o.writeFloat (e.bpmSure);
    o.writeInt (e.keyRoot); o.writeBool (e.keyMinor); o.writeByte ((char) e.keyFrom); o.writeFloat (e.keySure);
    o.writeInt (e.noteClass); o.writeFloat (e.noteMidi); o.writeByte ((char) e.noteFrom); o.writeFloat (e.noteSure);
    o.writeInt (e.instrument); o.writeByte ((char) e.instFrom); o.writeFloat (e.instSure); o.writeString (e.instWord);
    o.writeInt (e.kind); o.writeByte ((char) e.kindFrom); o.writeFloat (e.kindSure);
    o.writeInt (e.harmony); o.writeByte ((char) e.harmonyFrom); o.writeFloat (e.harmonySure);
    o.writeByte ((char) e.metaOneShot);
    o.writeInt (e.tonal); o.writeFloat (e.percussive); o.writeInt (e.registerBand); o.writeFloat (e.soundSeconds);
    o.writeByte ((char) e.stage); o.writeString (e.error); o.writeBool (e.moved);
    o.writeByte ((char) e.tonalWhat); o.writeByte ((char) e.tonalLevel); o.writeByte ((char) e.tonalWhy); o.writeByte ((char) e.tonalRoot);
    o.writeByte ((char) e.chordRoot); o.writeByte ((char) e.chordKind);
    o.writeByte ((char) e.keyLevel); o.writeByte ((char) e.noteLevel); o.writeByte ((char) e.harmonyLevel);
    o.writeShort (e.notesMask); o.writeByte ((char) e.bassPc);
}

// What a damaged file may bring out of its table back to "unknown" (they index names).
void bound (Entry& e)
{
    const auto within = [] (auto& v, int from, int to) { if ((int) v < from || (int) v > to) v = (std::remove_reference_t<decltype (v)>) -1; };
    within (e.keyRoot, -1, 11);
    within (e.noteClass, -1, 11);
    within (e.tonalRoot, -1, 11);
    within (e.chordRoot, -1, 11);
    within (e.bassPc, -1, 11);
    within (e.registerBand, -1, 3);
    within (e.instrument, -1, NumInstruments - 1);
    within (e.kind, -1, NumKinds - 1);
    within (e.harmony, -1, 1);
    for (auto* from : { &e.bpmFrom, &e.keyFrom, &e.noteFrom, &e.instFrom, &e.kindFrom, &e.harmonyFrom })
        if ((int) *from < 0 || (int) *from > (int) From::Estimate)
            *from = From::Unknown;
    for (auto* v : { &e.bpm, &e.bpmSure, &e.keySure, &e.noteMidi, &e.noteSure, &e.instSure, &e.kindSure, &e.harmonySure, &e.percussive, &e.soundSeconds })
        if (! std::isfinite (*v))
            *v = 0.0f;
    if (! std::isfinite (e.seconds)) e.seconds = 0.0;
    if (! std::isfinite (e.rate)) e.rate = 0.0;
}

// On Windows a path of 260 letters or more is only reached with this in front (EXP-18, 27-12-2026).
juce::File reaching (const juce::File& f)
{
   #if JUCE_WINDOWS
    const auto p = f.getFullPathName();
    if (p.length() > 240 && p[1] == ':')
        return juce::File ("\\\\?\\" + p);
   #endif
    return f;
}
juce::File plain (const juce::File& f)
{
   #if JUCE_WINDOWS
    const auto p = f.getFullPathName();
    if (p.startsWith ("\\\\?\\") && p.length() - 4 < 260)
        return juce::File (p.substring (4));
   #endif
    return f;
}

// Every file under a folder, the hidden ones apart: f (entry, file, its folder inside root with '/') gives false to stop. A link
// to a folder is followed once, and not when it leads back into the library (EXP-13, 27-12-2026: it went round for ever).
bool walk (const juce::File& root, const juce::File& dir, const juce::String& inside, int depth, std::set<juce::String>& links,
           const std::function<bool (const juce::DirectoryEntry&, const juce::File&, const juce::String&)>& f)
{
    for (const auto& item : juce::RangedDirectoryIterator (reaching (dir), false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
    {
        const auto file = plain (item.getFile());
        if (! item.isDirectory())
        {
            if (! f (item, file, inside))
                return false;
            continue;
        }
        if (file.isSymbolicLink())
        {
            const auto target = plain (file.getLinkedTarget());
            if (target != file && (target == root || target.isAChildOf (root) || root.isAChildOf (target) || ! links.insert (target.getFullPathName()).second))
                continue;
        }
        if (depth < 100 && ! walk (root, file, inside.isEmpty() ? file.getFileName() : inside + "/" + file.getFileName(), depth + 1, links, f))
            return false;
    }
    return true;
}

Entry readEntry (juce::InputStream& in, int version)
{
    Entry e;
    e.path = in.readString(); e.name = in.readString(); e.folder = in.readString();
    e.size = in.readInt64(); e.modified = in.readInt64(); e.print = (juce::uint64) in.readInt64();
    e.seconds = in.readDouble(); e.rate = in.readDouble(); e.channels = in.readInt(); e.bits = in.readInt(); e.format = in.readString();
    e.bpm = in.readFloat(); e.bpmFrom = (From) in.readByte(); e.bpmSure = in.readFloat();
    e.keyRoot = in.readInt(); e.keyMinor = in.readBool(); e.keyFrom = (From) in.readByte(); e.keySure = in.readFloat();
    e.noteClass = in.readInt(); e.noteMidi = in.readFloat(); e.noteFrom = (From) in.readByte(); e.noteSure = in.readFloat();
    e.instrument = in.readInt(); e.instFrom = (From) in.readByte(); e.instSure = in.readFloat(); e.instWord = in.readString();
    e.kind = in.readInt(); e.kindFrom = (From) in.readByte(); e.kindSure = in.readFloat();
    e.harmony = in.readInt(); e.harmonyFrom = (From) in.readByte(); e.harmonySure = in.readFloat();
    e.metaOneShot = (juce::int8) in.readByte();
    e.tonal = in.readInt(); e.percussive = in.readFloat(); e.registerBand = in.readInt(); e.soundSeconds = in.readFloat();
    e.stage = (juce::uint8) in.readByte(); e.error = in.readString(); e.moved = in.readBool();
    if (version >= 2)
    {
        e.tonalWhat = (juce::int8) in.readByte(); e.tonalLevel = (juce::int8) in.readByte(); e.tonalWhy = (juce::int8) in.readByte();
        e.tonalRoot = (juce::int8) in.readByte(); e.chordRoot = (juce::int8) in.readByte(); e.chordKind = (juce::int8) in.readByte();
        e.keyLevel = (juce::int8) in.readByte(); e.noteLevel = (juce::int8) in.readByte(); e.harmonyLevel = (juce::int8) in.readByte();
    }
    if (version >= 3)
    {
        e.notesMask = (juce::int16) in.readShort(); e.bassPc = (juce::int8) in.readByte();
    }
    else if (version == 2 && e.stage == 2 && e.error.isEmpty() && e.tonalWhat >= (juce::int8) Tonal::What::Note)
        e.stage = 1;        // kept as it was (searchable at once), its audio heard again for the notes it has
    else if (e.stage == 2 && e.error.isEmpty())
    {
        // a catalogue from before 01-12-2026: kept as it was (searchable at once), its audio heard again
        e.stage = 1;
        const bool sure = e.keyFrom == From::Metadata || e.keyFrom == From::Name;
        e.keyLevel = (juce::int8) (e.keyRoot >= 0 ? (sure ? 3 : 2) : 0);
        e.noteLevel = (juce::int8) (e.noteFrom != From::Unknown ? (e.noteFrom == From::Analysis ? 2 : 3) : 0);
        e.harmonyLevel = (juce::int8) (e.harmony >= 0 ? (e.harmonyFrom == From::Name ? 3 : 2) : 0);
    }
    bound (e);
    return e;
}
// A library's catalogue from its file: 1 read; 0 none, or damaged (put aside, with ".mal" after its name, and the folder is read
// again: EXP-10, 27-12-2026, one with an impossible count stopped every library); -1 a newer Reanima's, which stays as it is.
int readFile (const juce::File& file, const juce::File& root, int index, std::vector<Entry>& list)
{
    int result = 0;
    bool damaged = false;
    {
        juce::BufferedInputStream in (new juce::FileInputStream (file), 1 << 16, true);
        if (in.getTotalLength() <= 0)
            return 0;
        // The file is found by the folder's path in lower case; the folder is the same however Live writes its path this
        // time (30-11-2026: on its first open in Live the cache was refused, and every library analysed again, when the
        // path came back spelt otherwise: compared letter by letter, "c:\..." is not "C:\...").
        const auto magic = in.readString();
        const int version = magic == "RCAT" ? in.readInt() : 0;
        if (version > formatVersion)
            return -1;
        damaged = version < 1;
        if (! damaged && juce::File (in.readString()) != root)
            return 0;
        const int count = damaged ? 0 : in.readInt();
        damaged = damaged || count < 0 || (juce::int64) count * 100 > in.getTotalLength() - in.getPosition();      // (one takes over 100 bytes)
        if (! damaged)
            list.reserve ((size_t) count);
        for (int i = 0; i < count && ! damaged; ++i)
        {
            damaged = in.isExhausted();
            auto e = readEntry (in, version);
            damaged = damaged || e.path.isEmpty();
            e.library = index;
            if (! damaged)
                list.push_back (std::move (e));
        }
        result = damaged ? 0 : 1;
    }
    if (damaged)
    {
        list.clear();
        file.moveFileTo (file.getSiblingFile (file.getFileName() + ".mal"));
    }
    return result;
}
}

//==============================================================================
juce::uint64 printOf (juce::AudioFormatReader& r)
{
    juce::uint64 h = 1469598103934665603ull;
    const auto mix = [&h] (juce::uint64 v) { h ^= v; h *= 1099511628211ull; };
    mix ((juce::uint64) r.lengthInSamples);
    mix ((juce::uint64) r.numChannels);
    const int frames = (int) std::min<juce::int64> (4096, r.lengthInSamples);
    juce::AudioBuffer<float> part ((int) std::max (1u, std::min (2u, r.numChannels)), std::max (1, frames));
    for (const juce::int64 at : { (juce::int64) 0, (r.lengthInSamples - frames) / 2, r.lengthInSamples - frames })
    {
        part.clear();
        r.read (&part, 0, frames, std::max<juce::int64> (0, at), true, part.getNumChannels() > 1);
        for (int c = 0; c < part.getNumChannels(); ++c)
            for (int i = 0; i < frames; i += 7)
                mix ((juce::uint64) (juce::int64) juce::roundToInt (part.getSample (c, i) * 32767.0f));
    }
    return h == 0 ? 1 : h;
}

juce::uint64 printOfFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (SampleAnalysis::openReader (formats, file));
    return r != nullptr && r->sampleRate > 0.0 && r->lengthInSamples > 0 ? printOf (*r) : 0;
}

juce::String levelText (int level)
{
    return level >= 3 ? u8 ("alta") : level == 2 ? u8 ("media") : level == 1 ? u8 ("baja") : juce::String();
}

juce::String chordText (const Entry& e)
{
    static const char* names[] = { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
    return e.chordRoot >= 0 ? Tonal::chordName (e.chordRoot, e.chordKind, names) : juce::String();
}

juce::String tonalText (const Entry& e)
{
    switch ((Tonal::What) e.tonalWhat)
    {
        case Tonal::What::Note:      return u8 ("una nota");
        case Tonal::What::Chord:     return u8 ("acorde ") + chordText (e);
        case Tonal::What::Key:       return u8 ("varias notas, con tonalidad");
        case Tonal::What::Ambiguous: return u8 ("varias notas, tonalidad ambigua (") + u8 (whyText (e.tonalWhy)) + ")"
                                            + (e.tonalRoot >= 0 ? u8 ("; predomina ") + u8 (KeyDetect::noteName (e.tonalRoot)) : juce::String());
        case Tonal::What::NotTonal:  return u8 ("no tonal (") + u8 (whyText (e.tonalWhy)) + ")";
        case Tonal::What::Unknown:   return e.stage == 2 && e.tonalWhy > 0 ? u8 ("sin información suficiente (") + u8 (whyText (e.tonalWhy)) + ")" : juce::String();
    }
    return {};
}

juce::String notesText (const Entry& e)
{
    juce::StringArray n;
    for (int i = 0; i < 12; ++i)
        if ((e.notesMask & (1 << i)) != 0)
            n.add (u8 (KeyDetect::noteName (i)));
    if (n.isEmpty())
        return {};
    return n.joinIntoString (u8 (" · ")) + (e.bassPc >= 0 && n.size() > 1 ? u8 (" (grave ") + u8 (KeyDetect::noteName (e.bassPc)) + ")" : juce::String());
}

juce::String chordQualityText (const Entry& e)
{
    if (e.chordRoot < 0 || e.chordKind < 0)
        return {};
    return u8 (KeyDetect::noteName (e.chordRoot)) + " " + u8 (Tonal::chordQuality (e.chordKind));
}

juce::String predominantText (const Entry& e)
{
    return e.tonalRoot >= 0 ? u8 (KeyDetect::noteName (e.tonalRoot)) : juce::String();
}

juce::String fromText (From f)
{
    switch (f)
    {
        case From::Metadata: return u8 ("metadatos");
        case From::Name:     return u8 ("nombre");
        case From::Folder:   return u8 ("carpeta");
        case From::Analysis: return u8 ("análisis");
        case From::Estimate: return u8 ("estimado");
        default:             return u8 ("desconocido");
    }
}

const char* instrumentName (int i)
{
    static const char* names[] = { "Piano", "Teclados", "Guitarra", "Bajo", "Batería", "Percusión", "Cuerdas", "Sintes", "Pads", "Voces",
                                   "Vientos", "Campanas", "FX" };
    return i >= 0 && i < NumInstruments ? names[i] : "";
}

const char* kindName (int k)
{
    static const char* names[] = { "One-shot", "Loop", "Textura", "Ambiente", "Drone", "Frase" };
    return k >= 0 && k < NumKinds ? names[k] : "";
}

const char* harmonyName (int h)
{
    return h == SingleNote ? "Nota" : h == Chord ? "Acorde" : "";
}

juce::String noteText (int pitchClass, float midi)
{
    if (midi >= 0.0f)
    {
        const int m = juce::roundToInt (midi);
        return u8 (KeyDetect::noteName (((m % 12) + 12) % 12)) + juce::String (m / 12 - 2);
    }
    return pitchClass >= 0 ? u8 (KeyDetect::noteName (pitchClass)) : juce::String();
}

juce::String Library::stateText() const
{
    switch (state)
    {
        case Waiting:   return u8 ("En espera");
        case Scanning:  return u8 ("Leyendo carpetas... ") + juce::String (files) + u8 (" archivos");
        case Analysing: return u8 ("Analizando ") + juce::String (files > 0 ? 100 * analysed / files : 0) + " %"
                               + (failed > 0 ? u8 (" (") + juce::String (failed) + u8 (" con error)") : juce::String());
        case UpToDate:  return juce::String (files) + u8 (" archivos, al día")
                               + (failed > 0 ? u8 (" (") + juce::String (failed) + u8 (" con error)") : juce::String());
        case Missing:   return u8 ("No se encuentra la carpeta");
    }
    return {};
}

bool Filter::active() const noexcept
{
    bool menus = false;
    for (const auto& s : anyOf) menus = menus || s.any();
    return text.isNotEmpty() || tags.any() || menus || instruments != 0 || kinds != 0 || harmony != 0 || keyRoot >= 0 || keyMode != 0 || reliability == 2 || bpmMin > 0.0f || bpmMax > 0.0f
        || sound != 0 || duplicatesOnly || errorsOnly;
}

//==============================================================================
NameReading readName (const juce::String& fileName, const juce::StringArray& folders)
{
    NameReading n;
    const auto stem = juce::File::createFileWithoutCheckingPath ("/" + fileName).getFileNameWithoutExtension();
    const auto words = wordsOf (stem);
    const auto lower = stem.toLowerCase();

    // Tempo: a number with "bpm" next to it; a lone number from 60 to 200 only in a loop's name, and less sure.
    {
        const int at = lower.indexOf ("bpm");
        if (at >= 0)
        {
            auto before = lower.substring (0, at).trimEnd().trimCharactersAtEnd ("_- ");
            int k = before.length();
            while (k > 0 && juce::CharacterFunctions::isDigit (before[k - 1])) --k;
            float v = before.substring (k).getFloatValue();
            if (v < 40.0f || v > 300.0f)
            {
                const auto after = lower.substring (at + 3).trimStart().trimCharactersAtStart ("_- ");
                v = after.initialSectionContainingOnly ("0123456789.").getFloatValue();
            }
            if (v >= 40.0f && v <= 300.0f)
            {
                n.bpm = v;
                n.bpmSure = 0.9f;
            }
        }
        if (n.bpm <= 0.0f && matches (words, "loop"))
            for (const auto& w : words)
                if (w.containsOnly ("0123456789") && w.getIntValue() >= 60 && w.getIntValue() <= 200)
                {
                    n.bpm = (float) w.getIntValue();
                    n.bpmSure = 0.5f;
                    break;
                }
    }

    // Key (KeyDetect reads it as Splice and most libraries write it); a note alone ("Piano_C4") is a pitch class.
    {
        const auto key = KeyDetect::fromName (stem);
        if (key.root >= 0 && key.fromName)
        {
            n.keyRoot = key.root;
            n.keyMinor = key.minor;
            n.keySure = juce::jlimit (0.0f, 1.0f, key.confidence);
            n.keyModeWritten = key.modeWritten;
        }
        n.noteClass = SampleAnalysis::noteClassFromName (stem);
    }

    // Instrument and kind: the name first, then the folders from the nearest up.
    n.instrument = firstMatch (words, instrumentWords, std::size (instrumentWords), &n.instWord);
    if (n.instrument == Piano && (matches (words, "electric") || matches (words, "eléctrico") || matches (words, "electrico")))
    {
        n.instrument = Keys;            // an electric piano (Rhodes, Wurlitzer) is a keyboard of its own
        n.instWord = "electric piano";
    }
    if (n.instrument >= 0)
    {
        n.instSure = 0.85f;
        n.instFrom = From::Name;
    }
    n.kind = firstMatch (words, kindWords, std::size (kindWords));
    if (n.kind >= 0)
    {
        n.kindSure = 0.85f;
        n.kindFrom = From::Name;
    }
    for (int i = folders.size(); --i >= 0;)
    {
        const auto fw = wordsOf (folders[i]);
        if (n.instrument < 0)
        {
            n.instrument = firstMatch (fw, instrumentWords, std::size (instrumentWords), &n.instWord);
            if (n.instrument >= 0)
            {
                n.instSure = 0.65f;
                n.instFrom = From::Folder;
            }
        }
        if (n.kind < 0)
        {
            n.kind = firstMatch (fw, kindWords, std::size (kindWords));
            if (n.kind >= 0)
            {
                n.kindSure = 0.6f;
                n.kindFrom = From::Folder;
            }
        }
    }
    for (const auto* w : chordWords)
        if (matches (words, w))
        {
            n.harmony = Chord;
            n.harmonySure = 0.85f;
            break;
        }
    return n;
}

Heard listen (const juce::AudioBuffer<float>& audio, int numSamples, double rate, const juce::String&)
{
    Heard h;
    const int n = std::min (numSamples, audio.getNumSamples());
    if (n <= 0 || rate <= 0.0)
        return h;
    std::vector<float> mono ((size_t) n);
    const int ch = audio.getNumChannels();
    for (int i = 0; i < n; ++i)
    {
        float v = 0.0f;
        for (int c = 0; c < ch; ++c)
            v += audio.getSample (c, i);
        mono[(size_t) i] = v / (float) std::max (1, ch);
    }
    float peak = 0.0f;
    for (const float v : mono)
        peak = std::max (peak, std::abs (v));
    if (peak <= 1.0e-6f)
    {
        h.soundSeconds = 0.0f;
        return h;
    }
    int last = n - 1;
    while (last > 0 && std::abs (mono[(size_t) last]) < peak * 0.001f)
        --last;
    h.soundSeconds = (float) (last / rate);

    h.noteMidi = SampleAnalysis::quickNote (mono.data(), n, rate, h.noteSure);

    juce::AudioBuffer<float> view (const_cast<float* const*> (audio.getArrayOfReadPointers()), ch, n);
    KeyDetect::Estimate raw;
    if (n > (int) (0.3 * rate))
    {
        const auto key = KeyDetect::fromAudio (view, rate);
        raw = key;
        if (key.root >= 0)
        {
            h.keyRoot = key.root;
            h.keyMinor = key.minor;
            h.keySure = KeyDetect::measuredReliability (key.confidence);
        }
        const float top = *std::max_element (key.chroma.begin(), key.chroma.end());
        if (top > 0.0f)
            for (const float c : key.chroma)
                h.pitchClasses += c >= 0.5f * top ? 1 : 0;
    }
    {
        // the analysis of pitch (01-12-2026): note, chord or key, with KeyDetect's estimate as a second opinion
        h.tonal = Tonal::decide (Tonal::analyse (audio, n, rate), raw.root, raw.minor);
    }
    if (n > (int) (1.0 * rate))
    {
        const auto info = SampleAnalysis::analyseLoop (view, rate, {});      // no name: the audio alone
        h.loopLikely = info.likely;
        h.loopSure = info.confidence;
        h.bpm = info.bpm > 0.0 ? (float) info.bpm : 0.0f;
        h.percussive = info.percussive;
        h.rhythmic = info.rhythmic;
    }
    return h;
}

void decide (Entry& e, const NameReading& n, const Heard* heard)
{
    const bool wholeRead = e.seconds <= listenSeconds + 0.01;       // the loop detection only means something on the whole file

    // Tipo (one-shot, loop...): the file's own flag, its name or folders, the analysis, an estimate from its length.
    if (e.kindFrom != From::Metadata)
    {
        e.kind = KindUnknown; e.kindFrom = From::Unknown; e.kindSure = 0.0f;
        if (n.kind >= 0)
        {
            e.kind = n.kind; e.kindFrom = n.kindFrom; e.kindSure = n.kindSure;
        }
        else if (heard != nullptr && wholeRead && heard->loopLikely && heard->loopSure >= 0.6f)
        {
            e.kind = Loop; e.kindFrom = From::Analysis; e.kindSure = heard->loopSure;
        }
        else if (heard != nullptr && e.seconds > 0.0 && e.seconds < 2.5 && ! heard->loopLikely)
        {
            e.kind = OneShot; e.kindFrom = From::Estimate; e.kindSure = 0.6f;
        }
        else if (heard != nullptr && e.seconds >= 10.0 && heard->percussive >= 0.0f && heard->percussive < 0.2f && ! heard->rhythmic)
        {
            e.kind = heard->noteSure >= 0.6f ? Drone : Texture; e.kindFrom = From::Estimate; e.kindSure = 0.3f;
        }
    }

    // Tempo
    if (e.bpmFrom != From::Metadata)
    {
        e.bpm = 0.0f; e.bpmFrom = From::Unknown; e.bpmSure = 0.0f;
        if (n.bpm > 0.0f)
        {
            e.bpm = n.bpm; e.bpmFrom = From::Name; e.bpmSure = n.bpmSure;
        }
        else if (heard != nullptr && wholeRead && heard->loopLikely && heard->bpm > 0.0f && heard->loopSure >= 0.5f)
        {
            e.bpm = heard->bpm; e.bpmFrom = From::Analysis; e.bpmSure = heard->loopSure;
        }
    }

    // What the analysis of pitch made of it (01-12-2026)
    const Tonal::Result* t = heard != nullptr ? &heard->tonal : nullptr;
    if (t != nullptr)
    {
        e.tonalWhat = (juce::int8) t->what;
        e.tonalLevel = (juce::int8) t->level;
        e.tonalWhy = (juce::int8) whyCode (t->why);
        e.tonalRoot = (juce::int8) (t->what == Tonal::What::Note ? -1 : t->predominant);
        e.chordRoot = (juce::int8) (t->what == Tonal::What::Chord ? t->chordRoot : -1);
        e.chordKind = (juce::int8) (t->what == Tonal::What::Chord ? t->chordKind : -1);
        e.notesMask = (juce::int16) t->notesMask;
        e.bassPc = (juce::int8) t->bassPc;
    }
    const bool heardNote = t != nullptr && t->what == Tonal::What::Note && t->level >= Tonal::Level::Medium;

    // Tonalidad: the file's metadata, its name, else the analysis at its high or medium level (an estimate). A bare
    // note letter in the name of one note ("Bass_C") is its note, not a key: a single note has no key.
    if (e.keyFrom != From::Metadata)
    {
        e.keyRoot = -1; e.keyMinor = false; e.keyFrom = From::Unknown; e.keySure = 0.0f; e.keyLevel = 0;
        const bool nameIsNote = n.keyRoot >= 0 && ! n.keyModeWritten && (heardNote || (t == nullptr && n.kind == OneShot));
        if (n.keyRoot >= 0 && n.keySure > 0.0f && ! nameIsNote)
        {
            e.keyRoot = n.keyRoot; e.keyMinor = n.keyMinor; e.keyFrom = From::Name; e.keySure = n.keySure;
            e.keyLevel = (juce::int8) Tonal::Level::High;
        }
        else if (t != nullptr && t->what == Tonal::What::Key && t->level >= Tonal::Level::Medium)
        {
            e.keyRoot = t->keyRoot; e.keyMinor = t->keyMinor; e.keyFrom = From::Analysis;
            e.keyLevel = (juce::int8) t->level;
            e.keySure = t->level == Tonal::Level::High ? 0.82f : 0.62f;     // measured: the name's key, exactly
        }
    }
    else
        e.keyLevel = (juce::int8) Tonal::Level::High;

    // Nota (of a sound that plays one note): the file's root note, the analysis (only when it heard one note: a loop
    // or a chord has no note of its own), the name (a pitch class)
    if (e.noteFrom != From::Metadata)
    {
        e.noteClass = -1; e.noteMidi = -1.0f; e.noteFrom = From::Unknown; e.noteSure = 0.0f; e.noteLevel = 0;
        if (heardNote && t->noteMidi > 0.0f)
        {
            e.noteMidi = t->noteMidi; e.noteClass = ((juce::roundToInt (t->noteMidi) % 12) + 12) % 12;
            e.noteFrom = From::Analysis; e.noteLevel = (juce::int8) t->level;
            e.noteSure = t->level == Tonal::Level::High ? 0.9f : 0.8f;          // measured against the names
        }
        else if (n.noteClass >= 0 && e.kind != Loop)
        {
            e.noteClass = n.noteClass; e.noteFrom = From::Name; e.noteSure = 0.7f; e.noteLevel = (juce::int8) Tonal::Level::High;
        }
    }
    else
        e.noteLevel = (juce::int8) Tonal::Level::High;
    e.registerBand = registerOf (e.noteMidi);

    // Tonal or percussive
    if (heard != nullptr)
    {
        e.percussive = heard->percussive;
        e.soundSeconds = heard->soundSeconds;
        switch (heard->tonal.what)
        {
            case Tonal::What::Note: case Tonal::What::Chord: case Tonal::What::Key: case Tonal::What::Ambiguous: e.tonal = 1; break;
            case Tonal::What::NotTonal: e.tonal = 0; break;
            default: e.tonal = -1; break;
        }
    }

    // Nota o acorde: the name, else the analysis (one note; a chord that stays, measured on chords of real piano notes)
    e.harmony = HarmonyUnknown; e.harmonyFrom = From::Unknown; e.harmonySure = 0.0f; e.harmonyLevel = 0;
    if (n.harmony == Chord)
    {
        e.harmony = Chord; e.harmonyFrom = From::Name; e.harmonySure = n.harmonySure; e.harmonyLevel = (juce::int8) Tonal::Level::High;
    }
    else if (heardNote)
    {
        e.harmony = SingleNote; e.harmonyFrom = From::Analysis; e.harmonySure = e.noteSure; e.harmonyLevel = (juce::int8) t->level;
    }
    else if (t != nullptr && t->what == Tonal::What::Chord && t->level >= Tonal::Level::Medium)
    {
        e.harmony = Chord; e.harmonyFrom = From::Analysis; e.harmonyLevel = (juce::int8) t->level;
        e.harmonySure = t->level == Tonal::Level::High ? 0.88f : 0.85f;      // measured: the chord, exactly
    }

    // Instrumento: name or folders, checked against what is heard (a "kick" that is a long tone is less sure)
    e.instrument = n.instrument; e.instFrom = n.instFrom; e.instSure = n.instSure; e.instWord = n.instWord;
    if (e.instrument >= 0 && heard != nullptr)
    {
        const bool drumLike = e.instrument == Drums || e.instrument == Percussion;
        const bool tonalLike = e.instrument == Piano || e.instrument == Keys || e.instrument == Strings || e.instrument == Pad
                            || e.instrument == Vocals || e.instrument == Winds;
        if (drumLike && e.tonal == 1 && heard->soundSeconds > 2.0f && heard->noteSure >= 0.7f)
            e.instSure *= 0.6f;
        if (tonalLike && e.tonal == 0 && heard->percussive >= 0.8f)
            e.instSure *= 0.7f;
    }
    else if (e.instrument < 0 && heard != nullptr && heard->rhythmic && heard->percussive >= 0.7f && e.kind == Loop)
    {
        e.instrument = Drums; e.instFrom = From::Estimate; e.instSure = 0.4f; e.instWord.clear();
    }
}

//==============================================================================
Catalogue::Catalogue() : juce::Thread ("Reanima catalogo")
{
    formats.registerBasicFormats();
    juce::PropertiesFile::Options o;
    o.applicationName = "Reanima";
    o.folderName = "Blackpanda/Reanima";
    o.filenameSuffix = "settings";
    o.osxLibrarySubFolder = "Application Support";
    cacheDir = o.getDefaultFile().getParentDirectory().getChildFile ("Catalogo");
    startThread (juce::Thread::Priority::low);
}

Catalogue::~Catalogue()
{
    cancel = true;
    signalThreadShouldExit();
    wake.signal();
    stopThread();           // waited for, never killed (see JobPool.h)
    // (a library whose catalogue was never read from disk is not written: it would be written empty; nor one that has not changed)
    saveChanged (true);
}

juce::File Catalogue::cacheFolder() const { return cacheDir; }
void Catalogue::setCacheFolder (const juce::File& f) { const juce::ScopedLock sl (lock); cacheDir = f; }

// Each format in a file of its own from the fourth on (the first three share one, as the versions already out write it): an older
// Reanima opened beside a newer one does not touch its catalogue (EXP-15, 27-12-2026).
juce::File Catalogue::cacheFileFor (const juce::File& root, int version) const
{
    const auto key = juce::String::toHexString (root.getFullPathName().toLowerCase().hashCode64());
    return cacheDir.getChildFile ("biblioteca_" + key + (version > 3 ? "_v" + juce::String (version) : juce::String()) + ".cat");
}

std::vector<Entry> Catalogue::copyOf (int index) const
{
    std::vector<Entry> out;
    for (size_t at = 0;;)
    {
        const juce::ScopedLock sl (lock);
        const auto& list = entries[(size_t) index];
        if (out.empty())
            out.reserve (list.size());
        const auto to = std::min (list.size(), at + 512);
        for (; at < to; ++at)
            out.push_back (list[at]);
        if (at >= list.size())
            return out;
    }
}

int Catalogue::addLibrary (const juce::File& root, const juce::String& name, bool fromLive)
{
    int index = -1;
    {
        const juce::ScopedLock sl (lock);
        for (int i = 0; i < (int) libs.size(); ++i)
            if (libs[(size_t) i].root == root)
            {
                libs[(size_t) i].name = name;
                libs[(size_t) i].fromLive = libs[(size_t) i].fromLive || fromLive;
                return i;
            }
        Library l;
        l.root = root;
        l.name = name;
        l.fromLive = fromLive;
        libs.push_back (l);
        entries.emplace_back();
        needsScan.push_back (true);         // checked against the folder on every start: new, changed, moved
        needsLoad.push_back (true);         // its catalogue read from disk by the worker (never on the message thread)
        changed.push_back (false);
        keepFile.push_back (false);
        retryFailed.push_back (false);
        savedAt.push_back (juce::Time::getMillisecondCounter());
        analyseFrom.push_back (0);
        index = (int) libs.size() - 1;
    }
    wake.signal();
    notice (true);
    return index;
}

void Catalogue::removeLibrary (const juce::File& root)
{
    const juce::ScopedLock sl (lock);
    for (int i = 0; i < (int) libs.size(); ++i)
        if (libs[(size_t) i].root == root)
        {
            // its place stays (the indices of the others with it), empty and never read again
            libs[(size_t) i].state = Library::Missing;
            libs[(size_t) i].files = 0;
            entries[(size_t) i].clear();
            needsScan[(size_t) i] = false;
            libs[(size_t) i].root = juce::File();
        }
    notice (true);
}

void Catalogue::rescan (int library)
{
    {
        const juce::ScopedLock sl (lock);
        if (library >= 0 && library < (int) needsScan.size() && libs[(size_t) library].root != juce::File())
            needsScan[(size_t) library] = retryFailed[(size_t) library] = true;
    }
    cancel = true;          // what runs now stops; the rescan comes first
    wake.signal();
}

void Catalogue::refreshAll()
{
    {
        const juce::ScopedLock sl (lock);
        for (size_t i = 0; i < libs.size(); ++i)
            if (libs[i].root != juce::File() && libs[i].state != Library::Scanning)     // (it is being read already)
                needsScan[i] = true;
    }
    wake.signal();
}

void Catalogue::setActive (bool on)
{
    activeCount += on ? 1 : -1;
    if (activeCount.load() < 0)
        activeCount = 0;
    wake.signal();
}

std::vector<Library> Catalogue::libraries() const
{
    const juce::ScopedLock sl (lock);
    return libs;
}

int Catalogue::libraryIndex (const juce::File& root) const
{
    const juce::ScopedLock sl (lock);
    for (int i = 0; i < (int) libs.size(); ++i)
        if (libs[(size_t) i].root == root)
            return i;
    return -1;
}

int Catalogue::totalFiles() const
{
    const juce::ScopedLock sl (lock);
    int n = 0;
    for (const auto& list : entries)
        n += (int) list.size();
    return n;
}

void Catalogue::notice (bool now)
{
    const auto t = juce::Time::getMillisecondCounter();
    if (now || t - lastNotice.load() > 300)
    {
        lastNotice = t;
        sendChangeMessage();
    }
}

void Catalogue::decorate (Entry& e) const
{
    const auto key = e.path + "|" + juce::String ((int) e.stage) + "|" + juce::String ((int) e.metaOneShot);
    bool known = false;
    {
        const juce::ScopedLock sl (tagCacheLock);
        if (const auto it = autoTagCache.find (key); it != autoTagCache.end())
        {
            e.autoTags = it->second;
            known = true;
        }
    }
    if (! known)
    {
        e.autoTags = Tags::automatic (e);
        const juce::ScopedLock sl (tagCacheLock);
        autoTagCache.emplace (key, e.autoTags);
    }
    e.tags = user->apply (e, e.autoTags);
    e.tagsEdited = user->edited (e);
    // The family: what the tags say (whole words, category folders); the old reading of the name (a word inside
    // another, any folder: "Pop Amapiano" made a piano) only when it comes from the file itself or its sound.
    const int family = Tags::familyOf (e.tags);
    if (family >= 0)
    {
        e.instrument = family;
        if (e.instFrom != From::Metadata)
            e.instFrom = e.tagsEdited && Tags::familyOf (e.autoTags) != family ? From::Unknown
                       : Tags::familyOf (Tags::withFamilies (Tags::ofName (e.name))) == family ? From::Name : From::Folder;
        e.instSure = 0.85f;
    }
    else if (e.instFrom == From::Name || e.instFrom == From::Folder)
    {
        e.instrument = InstUnknown;
        e.instFrom = From::Unknown;
        e.instSure = 0.0f;
        e.instWord.clear();
    }
}

std::vector<Entry> Catalogue::query (const Filter& f, int limit, const std::function<bool()>& stop) const
{
    std::vector<Entry> out;
    const auto search = Tags::parse (f.text);
    const float lo = f.bpmMin > 0.0f ? f.bpmMin - (f.bpmMax == f.bpmMin ? 0.5f : 0.0f) : 0.0f;
    const float hi = f.bpmMax > 0.0f ? f.bpmMax + (f.bpmMax == f.bpmMin ? 0.5f : 0.0f) : 1.0e9f;
    const bool bpmAsked = f.bpmMin > 0.0f || f.bpmMax > 0.0f;
    const auto inRange = [&] (float b) { return b >= lo && b <= hi; };
    // With a text the best matches are kept, wherever they are (EXP-18): all of them first. A piece at a time under the lock.
    const bool best = ! search.empty();
    int libraryCount = 0;
    {
        const juce::ScopedLock sl (lock);
        libraryCount = (int) entries.size();
    }
    for (int l = 0; l < libraryCount; ++l)
    {
        if (f.library >= 0 && l != f.library)
            continue;
        for (size_t at = 0;;)
        {
        if (stop && stop())
            return out;
        // Under the lock the piece is copied and no more: looked through there too, the lock was taken again as soon as it was
        // let go, and the thread of the windows waited for the whole search (EXP-04, 27-12-2026).
        std::vector<Entry> piece;
        {
            const juce::ScopedLock sl (lock);
            const auto& list = entries[(size_t) l];
            if (at >= list.size())
                break;
            const auto to = std::min (list.size(), at + 256);
            piece.assign (list.begin() + (std::ptrdiff_t) at, list.begin() + (std::ptrdiff_t) to);
            at = to;
        }
        for (auto& e : piece)
        {
            if (f.library >= 0 && f.folder.isNotEmpty() && e.folder != f.folder && ! e.folder.startsWith (f.folder + "/"))
                continue;
            decorate (e);
            if ((e.tags & f.tags) != f.tags)
                continue;
            bool menus = true;
            for (const auto& s : f.anyOf)
                menus = menus && (s.none() || (e.tags & s).any());
            if (! menus)
                continue;
            if (f.errorsOnly != e.error.isNotEmpty() && f.errorsOnly)
                continue;
            if (f.duplicatesOnly && e.duplicateOf < 0)
                continue;
            if (f.instruments != 0 && (e.instrument < 0 || (f.instruments & (1u << e.instrument)) == 0))
                continue;
            if (f.kinds != 0 && (e.kind < 0 || (f.kinds & (1u << e.kind)) == 0))
                continue;
            // key, note and chord: what is sure (metadata, name, analysis at its high level), the estimates, or both
            const auto fits = [&f] (int level) { return f.reliability == 0 ? level >= 3 : f.reliability == 2 ? level == 2 : level >= 2; };
            if (f.harmony == 1 && (e.harmony != SingleNote || ! fits (e.harmonyLevel))) continue;
            if (f.harmony == 2 && (e.harmony != Chord || ! fits (e.harmonyLevel))) continue;
            if (f.keyRoot >= 0 || f.keyMode != 0)
            {
                // the root: a key on it, or (with no mode asked) a single note of that name
                const bool keyOk = e.keyRoot >= 0 && fits (e.keyLevel) && (f.keyRoot < 0 || e.keyRoot == f.keyRoot)
                                && (f.keyMode == 0 || (f.keyMode == 2) == e.keyMinor);
                const bool noteOk = f.keyMode == 0 && f.keyRoot >= 0 && e.noteClass == f.keyRoot && fits (e.noteLevel) && e.kind != Loop;
                // the predominant note of material with no key of its own: an estimate (it is not a key)
                const bool predominantOk = f.keyMode == 0 && f.keyRoot >= 0 && e.keyRoot < 0 && e.noteClass < 0 && e.tonalRoot == f.keyRoot && fits (2);
                if (! keyOk && ! noteOk && ! predominantOk)
                    continue;
            }
            else if (f.reliability == 2 && e.keyLevel != 2 && e.noteLevel != 2 && e.harmonyLevel != 2 && (e.tonalRoot < 0 || e.keyRoot >= 0 || e.noteClass >= 0))
                continue;       // "only estimates": the files with something estimated
            if (bpmAsked && (e.bpm <= 0.0f || ! (inRange (e.bpm) || (f.halfDouble && (inRange (e.bpm * 2.0f) || inRange (e.bpm * 0.5f))))))
                continue;
            if (f.sound == 1 && e.tonal != 1) continue;
            if (f.sound == 2 && e.tonal != 0) continue;
            // 13-12-2026: tags (in English or Spanish) and whole words, not pieces of words ("hat" found "what")
            e.relevance = 0;
            if (! search.empty())
            {
                e.relevance = Tags::score (search, e, e.tags);
                if (e.relevance == 0)
                    continue;
            }
            out.push_back (std::move (e));
            if (! best && (int) out.size() >= limit)
                return out;
        }
        }
    }
    if ((int) out.size() > limit)
    {
        std::stable_sort (out.begin(), out.end(), [] (const Entry& a, const Entry& b) { return a.relevance > b.relevance; });
        out.resize ((size_t) limit);
    }
    return out;
}

std::map<juce::String, Entry> Catalogue::inFolder (int library, const juce::String& folder) const
{
    std::map<juce::String, Entry> out;
    for (size_t at = 0;;)               // (a piece at a time, as query)
    {
        std::vector<Entry> piece;
        {
            const juce::ScopedLock sl (lock);
            if (library < 0 || library >= (int) entries.size() || at >= entries[(size_t) library].size())
                return out;
            const auto& list = entries[(size_t) library];
            for (const auto to = std::min (list.size(), at + 512); at < to; ++at)
                if (list[at].folder == folder)
                    piece.push_back (list[at]);
        }
        for (auto& e : piece)
        {
            decorate (e);
            const auto path = e.path;
            out.emplace (path, std::move (e));
        }
    }
}

std::map<juce::String, Entry> Catalogue::findAll (const juce::StringArray& paths) const
{
    std::map<juce::String, Entry> out;
    std::set<juce::String> wanted;
    for (const auto& p : paths)
        wanted.insert (p);
    for (size_t l = 0; ! wanted.empty(); ++l)
        for (size_t at = 0;;)
        {
            std::vector<Entry> piece;
            {
                const juce::ScopedLock sl (lock);
                if (l >= entries.size())
                    return out;
                const auto& list = entries[l];
                if (at >= list.size() || wanted.empty())
                    break;
                for (const auto to = std::min (list.size(), at + 512); at < to; ++at)
                    if (const auto it = wanted.find (list[at].path); it != wanted.end())
                    {
                        piece.push_back (list[at]);
                        wanted.erase (it);
                    }
            }
            for (auto& e : piece)
            {
                decorate (e);
                const auto path = e.path;
                out.emplace (path, std::move (e));
            }
        }
    return out;
}

bool Catalogue::find (const juce::String& path, Entry& out) const
{
    const juce::ScopedLock sl (lock);
    for (const auto& list : entries)
        for (const auto& e : list)
            if (e.path == path)
            {
                out = e;
                decorate (out);
                return true;
            }
    return false;
}

std::vector<Entry> Catalogue::failures (int library) const
{
    std::vector<Entry> out;
    const juce::ScopedLock sl (lock);
    if (library >= 0 && library < (int) entries.size())
        for (const auto& e : entries[(size_t) library])
            if (e.error.isNotEmpty())
                out.push_back (e);
    return out;
}

bool Catalogue::waitUntilDone (int ms)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < until)
    {
        bool pending = false;
        {
            const juce::ScopedLock sl (lock);
            for (size_t i = 0; i < libs.size(); ++i)
                pending = pending || needsScan[i] || needsLoad[i] || libs[i].state == Library::Scanning || libs[i].state == Library::Analysing
                       || libs[i].state == Library::Waiting;
        }
        if (! pending && ! working.load())
            return true;
        juce::Thread::sleep (20);
    }
    return false;
}

//==============================================================================
void Catalogue::run()
{
    while (! threadShouldExit())
    {
        int scan = -1, analyse = -1, toLoad = -1;
        {
            const juce::ScopedLock sl (lock);
            for (size_t i = 0; i < libs.size() && toLoad < 0; ++i)
                if (needsLoad[i])
                    toLoad = (int) i;
        }
        if (toLoad < 0 && activeCount.load() <= 0)
        {
            working = false;
            saveChanged (true);         // the browsers are closed: what is new goes to disk, here and not on the thread of the windows
            wake.wait (500);
            continue;
        }
        if (toLoad >= 0)
        {
            try { load (toLoad); }
            catch (...) {}              // (no memory for it: it is read from the folder again)
            {
                const juce::ScopedLock sl (lock);
                needsLoad[(size_t) toLoad] = false;
            }
            notice (true);
            continue;
        }
        {
            const juce::ScopedLock sl (lock);
            for (size_t i = 0; i < libs.size() && scan < 0; ++i)
                if (needsScan[i])
                    scan = (int) i;
            if (scan < 0)
                for (size_t i = 0; i < libs.size() && analyse < 0; ++i)
                {
                    if (libs[i].state == Library::Missing)      // its disk is not there: nothing to read until it comes back
                        continue;
                    auto& from = analyseFrom[i];
                    while (from < (int) entries[i].size() && entries[i][(size_t) from].stage >= 2)
                        ++from;
                    if (from < (int) entries[i].size())
                        analyse = (int) i;
                }
        }
        if (scan < 0 && analyse < 0)
        {
            if (working.exchange (false))
                notice (true);
            saveChanged (true);
            wake.wait (1000);
            continue;
        }
        working = true;
        cancel = false;
        // One that fails (no memory left) does not take the others with it (EXP-10): it is left as not there until it is read again
        try
        {
            if (scan >= 0)
                scanLibrary (scan);
            else
                analyseSome (analyse, 8);
        }
        catch (...)
        {
            const juce::ScopedLock sl (lock);
            const auto i = (size_t) std::max (scan, analyse);
            libs[i].state = Library::Missing;
            needsScan[i] = false;
        }
        saveChanged (false);
        notice();
    }
    working = false;
}

static constexpr const char* unreadable = "No se puede leer: formato no admitido o archivo dañado";

void Catalogue::readLight (Entry& e, const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> r (SampleAnalysis::openReader (formats, file));
    if (r == nullptr || r->sampleRate <= 0.0 || r->lengthInSamples <= 0)
    {
        e.error = u8 (unreadable);
        e.stage = 2;
        return;
    }
    e.error.clear();
    e.rate = r->sampleRate;
    e.channels = (int) r->numChannels;
    e.bits = (int) r->bitsPerSample;
    e.seconds = (double) r->lengthInSamples / r->sampleRate;
    e.format = file.getFileExtension().substring (1).toUpperCase();

    // The file's own metadata (ACID: one-shot or loop, beats, tempo, root note; smpl: the root note)
    const auto& meta = r->metadataValues;
    e.bpmFrom = e.keyFrom = e.noteFrom = e.kindFrom = From::Unknown;
    e.metaOneShot = -1;
    if (meta.containsKey (juce::WavAudioFormat::acidOneShot))
    {
        e.metaOneShot = (juce::int8) (meta[juce::WavAudioFormat::acidOneShot].getIntValue() != 0 ? 1 : 0);
        e.kind = e.metaOneShot == 1 ? OneShot : Loop;
        e.kindFrom = From::Metadata;
        e.kindSure = 0.9f;
    }
    if (meta.containsKey (juce::WavAudioFormat::acidTempo) && e.metaOneShot != 1)
    {
        const float t = meta[juce::WavAudioFormat::acidTempo].getFloatValue();
        if (t >= 40.0f && t <= 300.0f)
        {
            e.bpm = t;
            e.bpmFrom = From::Metadata;
            e.bpmSure = 0.9f;
        }
    }
    if (meta[juce::WavAudioFormat::acidRootSet].getIntValue() != 0)
    {
        const int note = meta[juce::WavAudioFormat::acidRootNote].getIntValue();
        if (note > 0 && note < 128)
        {
            e.noteMidi = (float) note;
            e.noteClass = note % 12;
            e.noteFrom = From::Metadata;
            e.noteSure = 0.9f;
        }
    }
    else if (meta.containsKey ("MidiUnityNote"))
    {
        // 60 is what many programs write when nobody set it: not taken as the note
        const int note = meta["MidiUnityNote"].getIntValue();
        if (note > 0 && note < 128 && note != 60)
        {
            e.noteMidi = (float) note;
            e.noteClass = note % 12;
            e.noteFrom = From::Metadata;
            e.noteSure = 0.6f;
        }
    }

    // The print: the audio at the start, the middle and the end (not the header, not the metadata), and its length.
    e.print = printOf (*r);

    juce::StringArray folders;
    {
        juce::String lib;
        {
            const juce::ScopedLock sl (lock);
            if (e.library >= 0 && e.library < (int) libs.size())
                lib = libs[(size_t) e.library].root.getFileName();
        }
        folders.add (lib);
        folders.addTokens (e.folder, "/", "");
        folders.removeEmptyStrings();
    }
    decide (e, readName (file.getFileName(), folders), nullptr);
    e.stage = 1;
}

bool Catalogue::scanLibrary (int index)
{
    juce::File root;
    bool retry = false;
    {
        const juce::ScopedLock sl (lock);
        root = libs[(size_t) index].root;
        libs[(size_t) index].state = Library::Scanning;
        needsScan[(size_t) index] = false;          // (asked for again while it reads, it is read again)
        retry = retryFailed[(size_t) index];
    }
    const auto old = copyOf (index);
    const auto missing = [&]
    {
        const juce::ScopedLock sl (lock);
        if (libs[(size_t) index].root == root)
            libs[(size_t) index].state = Library::Missing;
        return false;
    };
    if (! root.isDirectory())
        return missing();
    std::map<juce::String, int> byPath;
    for (int i = 0; i < (int) old.size(); ++i)
        byPath[old[(size_t) i].path] = i;
    std::vector<bool> seen (old.size(), false);
    std::vector<Entry> fresh;
    fresh.reserve (old.size());
    int added = 0, differ = 0;
    std::vector<int> newOnes;

    std::set<juce::String> links;
    const bool whole = walk (root, root, {}, 0, links, [&] (const juce::DirectoryEntry& item, const juce::File& file, const juce::String& folder)
    {
        if (threadShouldExit() || cancel.load() || activeCount.load() <= 0)
            return false;
        // macOS leaves "._name" files beside the real ones on other disks (their Finder data, not audio): not samples
        if (file.getFileName().startsWith ("._") || ! SampleAnalysis::isAudioFile (file))
            return true;
        const auto path = file.getFullPathName();
        const auto size = item.getFileSize();
        const auto modified = item.getModificationTime().toMilliseconds();
        const auto it = byPath.find (path);
        // What could not be read is tried again when the user asks for it, or when it was the disk that had gone (EXP-03)
        const auto again = [&] (const Entry& e) { return e.error.isNotEmpty() && (retry || e.error != u8 (unreadable)); };
        if (it != byPath.end() && old[(size_t) it->second].size == size && old[(size_t) it->second].modified == modified && ! again (old[(size_t) it->second]))
        {
            seen[(size_t) it->second] = true;
            auto e = old[(size_t) it->second];
            e.library = index;
            e.duplicateOf = -1;
            fresh.push_back (std::move (e));
        }
        else
        {
            Entry e;
            e.path = path;
            e.name = file.getFileNameWithoutExtension();
            e.folder = folder;
            e.library = index;
            e.size = size;
            e.modified = modified;
            readLight (e, file);
            if (it != byPath.end())
            {
                seen[(size_t) it->second] = true;
                ++differ;
            }
            else
            {
                ++added;
                newOnes.push_back ((int) fresh.size());
            }
            fresh.push_back (std::move (e));
        }
        if (fresh.size() % 250 == 0)
        {
            {
                const juce::ScopedLock sl (lock);
                libs[(size_t) index].files = (int) fresh.size();
            }
            notice();
        }
        return true;
    });

    if (! whole)
    {
        // Stopped (the browser closed, another library first): what is new so far is kept beside what was known, nothing counts as
        // deleted, and it is read again from the start another time (EXP-11, 27-12-2026: it was lost, and a large library never ended)
        if (added + differ > 0)
            for (size_t i = 0; i < old.size(); ++i)
                if (! seen[i])
                    fresh.push_back (old[i]);
        const juce::ScopedLock sl (lock);
        auto& l = libs[(size_t) index];
        if (l.root != root)
            return false;
        l.state = Library::Waiting;
        needsScan[(size_t) index] = true;
        if (added + differ > 0)
        {
            entries[(size_t) index] = std::move (fresh);
            analyseFrom[(size_t) index] = 0;
            changed[(size_t) index] = true;
        }
        l.files = (int) entries[(size_t) index].size();
        return false;
    }
    // The listing ends just the same when the disk goes half way (EXP-09): what was known stays
    if (! root.isDirectory())
        return missing();

    // Gone from where they were: moved (or renamed) when the same audio turned up as a new file (its analysis kept).
    int moved = 0, removed = 0;
    std::map<juce::uint64, int> goneByPrint;
    for (int i = 0; i < (int) old.size(); ++i)
        if (! seen[(size_t) i])
        {
            if (old[(size_t) i].print != 0 && old[(size_t) i].stage == 2 && old[(size_t) i].error.isEmpty())
                goneByPrint.emplace (old[(size_t) i].print, i);
            ++removed;
        }
    for (const int k : newOnes)
    {
        auto& e = fresh[(size_t) k];
        const auto g = goneByPrint.find (e.print);
        if (g == goneByPrint.end() || e.print == 0)
            continue;
        const auto& was = old[(size_t) g->second];
        const auto keepPath = e.path, keepName = e.name, keepFolder = e.folder;
        const auto keepSize = e.size, keepModified = e.modified;
        const auto reading = readName (e.path.fromLastOccurrenceOf ("\\", false, false).fromLastOccurrenceOf ("/", false, false),
                                       juce::StringArray::fromTokens (e.folder, "/", ""));
        e = was;
        e.path = keepPath; e.name = keepName; e.folder = keepFolder; e.size = keepSize; e.modified = keepModified;
        e.library = index;
        e.moved = true;
        // what the name says is read again (it may say something else now); what was heard stays
        Heard h;
        h.noteMidi = was.noteFrom == From::Analysis ? was.noteMidi : -1.0f;
        h.noteSure = was.noteFrom == From::Analysis ? was.noteSure : 0.0f;
        h.keyRoot = was.keyFrom == From::Analysis ? was.keyRoot : -1;
        h.keyMinor = was.keyMinor;
        h.keySure = was.keyFrom == From::Analysis ? was.keySure : 0.0f;
        h.loopLikely = was.kindFrom == From::Analysis && was.kind == Loop;
        h.loopSure = h.loopLikely ? was.kindSure : 0.0f;
        h.bpm = was.bpmFrom == From::Analysis ? was.bpm : 0.0f;
        h.percussive = was.percussive;
        h.soundSeconds = was.soundSeconds;
        h.pitchClasses = 0;
        h.tonal.what = (Tonal::What) was.tonalWhat;
        h.tonal.level = (Tonal::Level) was.tonalLevel;
        h.tonal.why = whyText (was.tonalWhy);
        h.tonal.chordRoot = was.chordRoot;
        h.tonal.chordKind = was.chordKind;
        h.tonal.keyRoot = was.tonalWhat == (juce::int8) Tonal::What::Key && was.keyFrom == From::Analysis ? was.keyRoot
                        : was.tonalWhat == (juce::int8) Tonal::What::Ambiguous ? was.tonalRoot : -1;
        h.tonal.keyMinor = was.keyMinor;
        h.tonal.predominant = was.tonalRoot;
        h.tonal.noteMidi = was.noteFrom == From::Analysis ? was.noteMidi : -1.0f;
        h.tonal.notesMask = was.notesMask;
        h.tonal.bassPc = was.bassPc;
        decide (e, reading, &h);
        // heard as a key, but the key kept was the old name's: what was heard is not known any more, so it is heard again (EXP-17)
        if (was.tonalWhat == (juce::int8) Tonal::What::Key && was.keyFrom != From::Analysis && reading.keyRoot < 0)
            e.stage = 1;
        goneByPrint.erase (g);
        ++moved;
        --added;
    }
    removed -= moved;

    {
        const juce::ScopedLock sl (lock);
        auto& l = libs[(size_t) index];
        if (l.root != root)             // taken out while it was read (EXP-16)
            return false;
        // (one that comes back empty is not written over what is on disk: a disk that answers with nothing)
        if (added + differ + removed + moved > 0)
            changed[(size_t) index] = ! fresh.empty();
        entries[(size_t) index] = std::move (fresh);
        analyseFrom[(size_t) index] = 0;
        retryFailed[(size_t) index] = false;
        l.files = (int) entries[(size_t) index].size();
        l.added = added; l.changed = differ; l.removed = removed; l.moved = moved;
        l.analysed = l.failed = 0;
        bool pending = false;
        for (const auto& e : entries[(size_t) index])
        {
            l.analysed += e.stage == 2 ? 1 : 0;
            l.failed += e.error.isNotEmpty() ? 1 : 0;
            pending = pending || e.stage < 2;
        }
        l.state = pending ? Library::Analysing : Library::UpToDate;
    }
    markDuplicates();
    save (index);
    notice (true);
    return true;
}

bool Catalogue::analyseSome (int index, int count)
{
    for (int k = 0; k < count; ++k)
    {
        if (threadShouldExit() || cancel.load() || activeCount.load() <= 0)
            return false;
        Entry e;
        int at = -1;
        juce::String folderOfLibrary;
        {
            const juce::ScopedLock sl (lock);
            auto& list = entries[(size_t) index];
            for (int i = analyseFrom[(size_t) index]; i < (int) list.size(); ++i)
                if (list[(size_t) i].stage < 2)
                {
                    at = i;
                    e = list[(size_t) i];
                    break;
                }
            folderOfLibrary = libs[(size_t) index].root.getFileName();
            if (at >= 0)
                libs[(size_t) index].state = Library::Analysing;
        }
        if (at < 0)
        {
            {
                const juce::ScopedLock sl (lock);
                libs[(size_t) index].state = Library::UpToDate;
            }
            save (index);
            return true;
        }

        const juce::File file (e.path);
        bool ok = false;
        // It cannot be read because its whole disk has gone: not the file's fault. It waits as it is (EXP-03, 27-12-2026: a disk
        // pulled out half way left all the rest of its library as failed, for good).
        const auto diskGone = [&]
        {
            juce::File root;
            {
                const juce::ScopedLock sl (lock);
                root = libs[(size_t) index].root;
            }
            if (root == juce::File() || root.isDirectory())
                return false;
            const juce::ScopedLock sl (lock);
            if (libs[(size_t) index].root == root)
                libs[(size_t) index].state = Library::Missing;
            return true;
        };
        if (e.stage == 0)
        {
            readLight (e, file);
            if (e.error.isNotEmpty() && diskGone())
                return false;
        }
        if (e.stage == 1)
        {
            std::unique_ptr<juce::AudioFormatReader> r (SampleAnalysis::openReader (formats, file));
            if (r != nullptr && r->sampleRate > 0.0 && r->lengthInSamples > 0)
            {
                const int len = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (listenSeconds * r->sampleRate));
                const int ch = (int) std::max (1u, std::min (2u, r->numChannels));
                scratch.setSize (ch, len, false, false, true);
                if (r->read (&scratch, 0, len, 0, true, ch > 1))
                {
                    juce::StringArray folders;
                    folders.add (folderOfLibrary);
                    folders.addTokens (e.folder, "/", "");
                    folders.removeEmptyStrings();
                    const auto heard = listen (scratch, len, r->sampleRate, e.name);
                    decide (e, readName (file.getFileName(), folders), &heard);
                    ok = true;
                }
            }
            if (! ok && diskGone())
                return false;
            if (! ok)
                e.error = file.existsAsFile() ? u8 ("No se pudo leer el audio") : u8 ("El archivo ya no está");
            e.stage = 2;
        }
        {
            const juce::ScopedLock sl (lock);
            auto& list = entries[(size_t) index];
            if (at < (int) list.size() && list[(size_t) at].path == e.path)
            {
                e.duplicateOf = list[(size_t) at].duplicateOf;
                list[(size_t) at] = e;
                auto& l = libs[(size_t) index];
                ++l.analysed;
                l.failed += e.error.isNotEmpty() ? 1 : 0;
                changed[(size_t) index] = true;
            }
        }
        notice();
    }
    return true;
}

// (worked out off the lock, which is held a piece at a time: only this thread changes the lists)
void Catalogue::markDuplicates()
{
    struct Audio { juce::uint64 print; juce::int64 ms; };
    std::vector<std::vector<Audio>> all;
    for (size_t l = 0;; ++l)
    {
        all.emplace_back();
        bool any = true;
        for (size_t at = 0;;)
        {
            const juce::ScopedLock sl (lock);
            any = l < entries.size();
            if (! any || at >= entries[l].size())
                break;
            for (const auto to = std::min (entries[l].size(), at + 2048); at < to; ++at)
            {
                const auto& e = entries[l][at];
                all.back().push_back ({ e.error.isNotEmpty() ? 0 : e.print, (juce::int64) std::llround (e.seconds * 1000.0) });
            }
        }
        if (! any)
            break;
    }
    std::vector<std::vector<int>> of (all.size());
    std::map<std::pair<juce::uint64, juce::int64>, std::pair<size_t, size_t>> first;      // (print, length) -> (library, entry)
    for (size_t l = 0; l < all.size(); ++l)
    {
        of[l].assign (all[l].size(), -1);
        for (size_t i = 0; i < all[l].size(); ++i)
        {
            if (all[l][i].print == 0)
                continue;
            const auto [it, isNew] = first.emplace (std::make_pair (all[l][i].print, all[l][i].ms), std::make_pair (l, i));
            if (! isNew)
                of[l][i] = of[it->second.first][it->second.second] = (int) it->second.second;
        }
    }
    for (size_t l = 0; l < of.size(); ++l)
        for (size_t at = 0;;)
        {
            const juce::ScopedLock sl (lock);
            if (l >= entries.size() || entries[l].size() != of[l].size() || at >= of[l].size())
                break;
            for (const auto to = std::min (of[l].size(), at + 2048); at < to; ++at)
                entries[l][at].duplicateOf = of[l][at];
        }
}

void Catalogue::saveChanged (bool allNow)
{
    for (int i = 0;; ++i)
    {
        {
            const juce::ScopedLock sl (lock);
            if (i >= (int) libs.size())
                return;
            if (! changed[(size_t) i] || (! allNow && juce::Time::getMillisecondCounter() - savedAt[(size_t) i] < 60000u))
                continue;
        }
        save (i);
    }
}

void Catalogue::save (int index)
{
    {
        const juce::ScopedLock sl (lock);
        // not read yet, or a newer Reanima's: what is on disk stays. Nothing new: nothing to write (EXP-12)
        if (index < 0 || index >= (int) needsLoad.size() || needsLoad[(size_t) index] || keepFile[(size_t) index] || ! changed[(size_t) index])
            return;
        changed[(size_t) index] = false;
        savedAt[(size_t) index] = juce::Time::getMillisecondCounter();
    }
    juce::File file, root;
    {
        const juce::ScopedLock sl (lock);
        if (libs[(size_t) index].root == juce::File())
            return;
        root = libs[(size_t) index].root;
        file = cacheFileFor (root, formatVersion);
    }
    const auto copy = copyOf (index);           // written out of the lock: the browser never waits on the disk
    juce::MemoryOutputStream o;
    o.writeString ("RCAT");
    o.writeInt (formatVersion);
    o.writeString (root.getFullPathName());
    o.writeInt ((int) copy.size());
    for (const auto& e : copy)
        writeEntry (o, e);
    file.getParentDirectory().createDirectory();
    juce::TemporaryFile temp (file);
    if (temp.getFile().replaceWithData (o.getData(), o.getDataSize()))
        temp.overwriteTargetFileWithTemporary();
}

void Catalogue::load (int index)
{
    juce::File file, root;
    {
        const juce::ScopedLock sl (lock);
        root = libs[(size_t) index].root;
        file = cacheFileFor (root, formatVersion);
        for (int v = formatVersion - 1; v >= 3 && ! file.existsAsFile(); --v)       // the first time after an update: the one before
            file = cacheFileFor (root, v);
    }
    std::vector<Entry> list;
    const int read = readFile (file, root, index, list);
    const juce::ScopedLock sl (lock);
    if (read < 0)
        keepFile[(size_t) index] = true;
    if (read <= 0 || libs[(size_t) index].root != root)
        return;
    entries[(size_t) index] = std::move (list);
    auto& l = libs[(size_t) index];
    l.files = (int) entries[(size_t) index].size();
    l.analysed = l.failed = 0;
    for (const auto& e : entries[(size_t) index])
    {
        l.analysed += e.stage == 2 ? 1 : 0;
        l.failed += e.error.isNotEmpty() ? 1 : 0;
    }
    l.state = Library::Waiting;
    markDuplicates();
}
}
