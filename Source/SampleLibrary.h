#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>
#include "TonalAnalysis.h"
#include "SampleTags.h"
#include <atomic>
#include <functional>
#include <map>
#include <vector>

// The catalogue of the sample browser (30-11-2026): the folders of samples the user has (Live's, Splice's, their own),
// read with their subfolders and described, without touching or moving a single file. One background thread, at low
// priority, only while a browser is open (the user's choice): first a light pass over every file (its header, its
// metadata, its name and folders: a library can be searched at once), then the audio of each (its first 30 s, read a
// part at a time) fills in what can be heard. Every field says where it came from (the file's metadata, its name or
// folders, the analysis of its audio, or an estimate) and how sure it is; what cannot be told is left unknown, never
// guessed. The catalogue is kept on disk (one file per library) and checked against the folders when they are read
// again: new, changed, deleted and moved files (a moved or renamed file keeps its analysis: it is known by a print of
// its audio, not by its name); the same audio in two places is marked as a duplicate. Nothing here runs on the audio
// thread, and no file is ever held in memory whole.
namespace Catalog
{
enum class From : juce::uint8 { Unknown, Metadata, Name, Folder, Analysis, Estimate };
juce::String fromText (From f);         // "metadatos", "nombre", "carpeta", "análisis", "estimado", "desconocido"

enum Instrument { InstUnknown = -1, Piano, Keys, Guitar, Bass, Drums, Percussion, Strings, Synth, Pad, Vocals, Winds, Bells, Fx, NumInstruments };
enum Kind { KindUnknown = -1, OneShot, Loop, Texture, Ambient, Drone, Phrase, NumKinds };
enum Harmony { HarmonyUnknown = -1, SingleNote, Chord };
const char* instrumentName (int i);     // "Piano", "Teclados", ...
const char* kindName (int k);           // "One-shot", "Loop", ...
const char* harmonyName (int h);        // "Nota", "Acorde"
juce::String noteText (int pitchClass, float midi);     // "La2" (Ableton's octaves: 60 = Do3), or "La" with no octave
// A print of a file's audio (its start, middle and end, and its length; not its header or metadata): the same audio
// has the same print whatever its name or folder. 0: it could not be read.
juce::uint64 printOf (juce::AudioFormatReader& reader);
juce::uint64 printOfFile (const juce::File& file);

struct Entry
{
    juce::String path, name;            // the full path; the file name without its extension
    juce::String folder;                // the folder inside its library ("" at its root), with '/'
    int library = -1;
    juce::int64 size = 0, modified = 0;
    juce::uint64 print = 0;             // a print of the audio itself (0: none yet)

    // the file's header
    double seconds = 0.0, rate = 0.0;
    int channels = 0, bits = 0;
    juce::String format;

    // what it is, each with where it came from and how sure (0..1)
    float bpm = 0.0f;           From bpmFrom = From::Unknown;   float bpmSure = 0.0f;
    int keyRoot = -1;           bool keyMinor = false;          From keyFrom = From::Unknown;   float keySure = 0.0f;
    int noteClass = -1;         float noteMidi = -1.0f;         From noteFrom = From::Unknown;  float noteSure = 0.0f;
    int instrument = InstUnknown; From instFrom = From::Unknown; float instSure = 0.0f;
    juce::String instWord;      // the word that said it
    int kind = KindUnknown;     From kindFrom = From::Unknown;  float kindSure = 0.0f;
    int harmony = HarmonyUnknown; From harmonyFrom = From::Unknown; float harmonySure = 0.0f;
    // What the analysis of pitch made of it (01-12-2026, Tonal): a note, a chord, a key, ambiguous, not tonal, or too
    // little; with its level (Tonal::Level). Key, note and chord fields say how sure they are as a level too: High is
    // what the browser uses on its own (the file's metadata, its name, or the analysis at its high level); Medium is an
    // estimate, shown apart and only searched when asked.
    juce::int8 tonalWhat = 0, tonalLevel = 0, tonalWhy = 0, tonalRoot = -1;     // tonalRoot: the strongest pitch class (ambiguous)
    juce::int8 chordRoot = -1, chordKind = -1;
    juce::int8 keyLevel = 0, noteLevel = 0, harmonyLevel = 0;
    juce::int16 notesMask = 0;  // 13-12-2026: the notes that sound (bit 0 = Do), from the analysis; 0 none
    juce::int8 bassPc = -1;     // the one most often lowest
    juce::int8 metaOneShot = -1; // the file's own flag (ACID): 1 one-shot, 0 loop, -1 none
    int tonal = -1;             // 1 tonal, 0 percussive, -1 unknown (analysis)
    float percussive = -1.0f;   // share of the energy in hits, 0..1 (analysis)
    int registerBand = -1;      // 0 sub/grave (< E2), 1 grave, 2 medio, 3 agudo (from the note)
    float soundSeconds = -1.0f; // how long it sounds (to 60 dB under its loudest, in the 30 s read)

    juce::uint8 stage = 0;      // 0 found, 1 light pass done, 2 audio analysed
    juce::String error;         // why it could not be read or analysed ("" if it could)
    int duplicateOf = -1;       // the first entry with the same audio, or -1
    bool moved = false;         // found again under another name or folder (its analysis kept)

    // 13-12-2026, not kept on disk: worked out each time the browser asks (Catalogue::decorate)
    Tags::Set tags;             // its tags (automatic, with the user's corrections)
    Tags::Set autoTags;         // the automatic ones alone
    bool tagsEdited = false;    // the user changed them
    int relevance = 0;          // how well it matches the search text (0: no text)
};

struct Library
{
    juce::File root;
    juce::String name;
    bool fromLive = false;      // found in Live's configuration (Splice, User Library, Places)
    enum State { Waiting, Scanning, Analysing, UpToDate, Missing };
    State state = Waiting;
    int files = 0, analysed = 0, failed = 0;
    int added = 0, changed = 0, removed = 0, moved = 0;     // what the last reading found
    juce::String stateText() const;     // "Leyendo carpetas... 1200 archivos", "Analizando 40 % (3 con error)", ...
};

// The light pass's reading of a name and its folders (public for the tests).
struct NameReading
{
    float bpm = 0.0f; float bpmSure = 0.0f;
    int keyRoot = -1; bool keyMinor = false; float keySure = 0.0f;
    bool keyModeWritten = false;        // "Am", "C maj": a key; a bare "C" in a one-shot is its note
    int noteClass = -1;
    int instrument = InstUnknown; float instSure = 0.0f; From instFrom = From::Unknown; juce::String instWord;
    int kind = KindUnknown; float kindSure = 0.0f; From kindFrom = From::Unknown;
    int harmony = HarmonyUnknown; float harmonySure = 0.0f;
};
NameReading readName (const juce::String& fileName, const juce::StringArray& folders);

// What can be heard in the first 30 s of a file (public for the tests).
struct Heard
{
    float noteMidi = -1.0f, noteSure = 0.0f;
    int keyRoot = -1; bool keyMinor = false; float keySure = 0.0f;
    bool loopLikely = false; float loopSure = 0.0f; float bpm = 0.0f;
    float percussive = -1.0f; bool rhythmic = false;
    float soundSeconds = 0.0f;
    int pitchClasses = 0;       // how many pitch classes stand out (3 or more: a chord, or several notes)
    Tonal::Result tonal;        // note, chord or key (01-12-2026)
};
// The levels' measured precision (research/tonalidad_2026-12-01), shown as the field's sureness.
juce::String levelText (int level);     // "alta", "media", "baja", ""
juce::String tonalText (const Entry& e);    // "Nota (alta)", "Acorde Lam7 (media)", "Ambigua: pocas notas"...
juce::String chordText (const Entry& e);    // "Lam7" or ""
juce::String predominantText (const Entry& e);  // the predominant note's name ("Fa#") or ""
juce::String notesText (const Entry& e);        // "Do · Mi · Sol (grave Do)" or ""
juce::String chordQualityText (const Entry& e); // "La menor séptima" or ""
Heard listen (const juce::AudioBuffer<float>& audio, int numSamples, double rate, const juce::String& name);

// Every entry made from what was read and heard: the fields chosen in order metadata > name > analysis > estimate.
// The metadata fields are already in `e` (From::Metadata): they are kept.
void decide (Entry& e, const NameReading& n, const Heard* heard);

struct Filter
{
    juce::String text;                  // every word in the name or the folder
    int library = -1;                   // -1: all of them
    juce::String folder;                // inside `library`: this folder and the ones under it ("" whole library)
    juce::uint32 instruments = 0, kinds = 0;    // bits; 0: any
    int harmony = 0;                    // 0 any, 1 notes, 2 chords
    int keyRoot = -1, keyMode = 0;      // mode 0 any, 1 major, 2 minor (the root also finds single notes of that name)
    int reliability = 0;                // key, note and chord: 0 sure only, 1 sure and estimates, 2 estimates only
    float bpmMin = 0.0f, bpmMax = 0.0f; // 0: any
    bool halfDouble = false;            // 60 or 240 count as 120
    int sound = 0;                      // 0 any, 1 tonal, 2 percussive
    Tags::Set tags;                     // 13-12-2026: every one of these (the tag bar and the words typed)
    Tags::Set anyOf[Tags::NumCategories];   // and one at least of each of these (the menus: Instrumento, Tipo, Género, Carácter)
    bool duplicatesOnly = false, errorsOnly = false;
    bool active() const noexcept;
};

class Catalogue : private juce::Thread, public juce::ChangeBroadcaster
{
public:
    Catalogue();
    ~Catalogue() override;

    // The libraries: added (or found again) by their folder; the analysis only runs while some browser is open.
    int addLibrary (const juce::File& root, const juce::String& name, bool fromLive);
    void removeLibrary (const juce::File& root);
    void rescan (int library);
    void refreshAll();                  // every library checked against its folder again (on opening the browser)
    void setActive (bool browserOpen);
    juce::File cacheFolder() const;     // where the catalogue is kept (also settable for the tests)
    void setCacheFolder (const juce::File& f);

    // What the browser shows: copies, taken under the lock.
    std::vector<Library> libraries() const;
    int libraryIndex (const juce::File& root) const;
    // The lock is held a few hundred files at a time, so that nobody waits for a whole search; stop: asked now and then, true
    // gives it up (what it has found is not all).
    std::vector<Entry> query (const Filter& f, int limit = 5000, const std::function<bool()>& stop = {}) const;
    bool find (const juce::String& path, Entry& out) const;
    std::map<juce::String, Entry> findAll (const juce::StringArray& paths) const;       // those it knows, by path, in one go
    // Its tags and family (from the tags when they say one) worked out; what query, inFolder and find hand out has them.
    void decorate (Entry& e) const;
    Tags::UserTags& userTags() noexcept { return *user; }
    // The entries of one folder of a library (not its subfolders), by path: what the browser's folder view knows.
    std::map<juce::String, Entry> inFolder (int library, const juce::String& folder) const;
    std::vector<Entry> failures (int library) const;
    bool busy() const noexcept { return working.load(); }
    int totalFiles() const;

    // For the tests: wait until every library is read and analysed (or `ms` pass).
    bool waitUntilDone (int ms);

private:
    void run() override;
    bool scanLibrary (int index);
    bool analyseSome (int index, int count);
    void readLight (Entry& e, const juce::File& file);
    void notice (bool now = false);
    void markDuplicates();
    void save (int index);              // only if it has changed since it was read or written
    void saveChanged (bool allNow);     // each at most once a minute, or all of them now
    void load (int index);
    juce::File cacheFileFor (const juce::File& root, int version) const;
    std::vector<Entry> copyOf (int index) const;        // for the worker: the lock held a piece at a time

    mutable juce::CriticalSection lock;
    std::vector<Library> libs;
    std::vector<std::vector<Entry>> entries;        // per library
    std::vector<bool> needsScan, needsLoad;
    std::vector<bool> changed;                      // not on disk yet
    std::vector<bool> keepFile;                     // its file is a newer Reanima's: never written over
    std::vector<bool> retryFailed;                  // asked for by the user: what could not be read is tried again
    std::vector<juce::uint32> savedAt;
    std::vector<int> analyseFrom;                   // all before this one are analysed (the worker's own)
    std::atomic<int> activeCount { 0 };
    std::atomic<bool> working { false }, cancel { false };
    juce::WaitableEvent wake;
    juce::File cacheDir;
    juce::AudioFormatManager formats;
    juce::AudioBuffer<float> scratch;               // the 30 s read for the analysis (the worker's own)
    std::atomic<juce::uint32> lastNotice { 0 };
    juce::SharedResourcePointer<Tags::UserTags> user;
    mutable std::map<juce::String, Tags::Set> autoTagCache;    // by path and stage, under its own lock
    juce::CriticalSection tagCacheLock;
};
}
