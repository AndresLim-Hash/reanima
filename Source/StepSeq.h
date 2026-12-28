#pragma once

#include "SeqLocked.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <limits>

// The arpeggiator and step sequencer (ARP · SEQ): one step engine in two modes.
//  - Arp: each step plays the next note of the chord held (Estilo: up, down, ... ; Octavas), moved by the step's
//    Nota lane in degrees of the key;
//  - Seq: each step's Nota lane is a degree of the key, counted from the key pressed (which transposes the phrase).
// The lanes (Paso, Nota, Octava, Velocidad, Gate, Probabilidad, Repetición) each have their own length: lanes of
// different lengths drift against each other (polyrhythm). The steps follow the DAW's bars when it plays (Sync:
// DAW), else a clock of their own that starts with the first key. Generated notes go to Reanima's engine; the
// keys pressed do not sound themselves.
namespace StepSeq
{
constexpr int maxSteps = 16;
enum Lane { On, Note, Octave, Velocity, Gate, Chance, Ratchet, numLanes };

struct LaneRange { float lo, hi, def; bool whole; };
LaneRange laneRange (int lane) noexcept;
const char* laneName (int lane) noexcept;

struct Pattern
{
    std::array<std::array<float, maxSteps>, numLanes> value {};
    std::array<int, numLanes> length {};
    Pattern() noexcept { clear(); }
    void clear() noexcept;
    float at (int lane, int step) const noexcept { return value[(size_t) lane][(size_t) step]; }
    juce::String toString() const;
    static Pattern fromString (const juce::String& text);      // a bad text gives the default pattern
    static bool isPattern (const juce::String& text);
    bool operator== (const Pattern& o) const noexcept { return value == o.value && length == o.length; }
};

// New values for a lane (or all, lane < 0), in the key (the Nota lane: mostly chord degrees), `density` 0..1
// of the steps on.
void generate (Pattern& p, int lane, float density, juce::Random& rng);

// Whether a step sounds with Densidad at `density` (11-12-2026): at 0 as it is drawn. Below, the steps drawn go one by
// one, the weakest of the bar first (the strongest stays to the end); above, those not drawn come, the strongest first,
// until all sound. Always the same steps for the same pattern and density; the pattern itself is not touched.
bool stepSounds (const Pattern& p, int step, float density) noexcept;

// The pattern, written by the message thread and read by the audio thread (a seqlock: the reader retries a
// copy caught half-written, and keeps its last one if it keeps failing).
using SharedPattern = SeqLocked<Pattern>;

struct Settings
{
    bool on = false, seq = false, latch = false, sync = true;
    bool chord = false;             // Seq with CHD on (09-12-2026): every step plays the whole chord held
    bool outOfKey = false;          // the chord comes from the song (Acordes de Live): its notes out of the key stay
    int style = 0, direction = 0, octaves = 1;
    double stepBeats = 0.25, freeBpm = 120.0;
    float swing = 0.0f, gate = 1.0f;
    float density = 0.0f;           // -1..1 (11-12-2026): 0 the steps as drawn; see stepSounds
    int keyRoot = 0;
    int keyScale = 0;               // a ScaleId
};

double rateBeats (int choice) noexcept;     // the Ritmo choice in beats (1/16: 0.25)

// The scales of the key (the order of the Escala choice). 29-11-2026: the modes, harmonic and melodic minor and the
// pentatonics joined major and (natural) minor.
enum ScaleId { ScaleMajor, ScaleMinor, ScaleDorian, ScalePhrygian, ScaleLydian, ScaleMixolydian, ScaleLocrian,
               ScaleHarmonicMinor, ScaleMelodicMinor, ScalePentaMajor, ScalePentaMinor,
               // 29-11-2026, after the first eleven (their numbers stay: saved projects keep their scale)
               ScaleBluesMinor, ScaleBluesMajor, ScaleHarmonicMajor, ScalePhrygianDominant, ScaleLydianDominant, ScaleAltered, ScaleLydianAugmented, ScaleDorianSharp4, ScaleLocrianNatural2, ScaleMixolydianFlat6, ScaleDoubleHarmonic, ScaleHungarianMinor, ScaleHungarianMajor, ScaleNeapolitanMinor, ScaleNeapolitanMajor, ScaleEnigmatic, ScalePersian, ScaleArabian, ScaleWholeTone, ScaleDiminishedWH, ScaleDiminishedHW, ScaleAugmented, ScaleBebopDominant, ScaleBebopMajor, ScaleHirajoshi, ScaleInSen, ScaleIwato, ScaleKumoi, ScalePelog, ScaleEgyptian, ScalePrometheus, ScaleChromatic, numScales };
struct Scale { int steps[12]; int count; };
// 07-12-2026: the scale Live gives (REANIMA Link) when none of Reanima's has the same notes: its notes as a mask (bit
// n: n semitones over the tonic). Outside the Escala choice; shared by every instance (one Live set, one scale).
constexpr int ScaleLive = numScales;
constexpr int ScaleOfMask = 1000;                    // ScaleOfMask + mask: a scale of Live's kept as it was (a chord held)
int pinned (int scale) noexcept;                     // ScaleLive as it is now; the others, themselves
void setLiveScaleMask (int mask) noexcept;
int liveScaleMask() noexcept;
int maskOf (int scale) noexcept;                     // bit n: n semitones over the tonic
int scaleForMask (int mask) noexcept;                // Reanima's scale with those notes, else ScaleLive (set to them)
const Scale& scaleOf (int scale) noexcept;
const char* scaleName (int scale) noexcept;          // "mayor", "dórica"... (UTF-8)
bool inScale (int note, int keyRoot, int scale) noexcept;

// The note of the key nearest to `note`, in its own register. A note out of the scale halfway between two of it goes
// to the one that belongs to the tonic chord (the root, the scale's third, its fifth); if both or neither do, to the
// one below. Always the same answer for the same note and key.
int snapToChord (int note, int mask, int root) noexcept;     // the nearest note of a chord (12 bits, 0 is C; root -1: unknown)
int snapToKey (int note, int keyRoot, int scale) noexcept;

// The scale degree `degrees` away from `note`, snapped to the key first (29-11-2026: before, a note out of the key on a
// step of degree 0 played as it was, out of the key).
int moveInKey (int note, int degrees, int keyRoot, int scale) noexcept;
inline int moveInKey (int note, int degrees, int keyRoot, bool minor) noexcept { return moveInKey (note, degrees, keyRoot, minor ? (int) ScaleMinor : (int) ScaleMajor); }

// Acordes de Live (28-12-2026): the chord sounding in the song, as keys held for the Player, each on the very sample where the
// song changes chord. Keys of the user's own down: theirs, and the song's come back when they are let go. The chord is played
// from its root, between Sol2 and Fa#3 (55 to 66), upwards. Audio thread: no memory taken.
class SongChords
{
public:
    void reset() noexcept { down.fill (0); keysDown = count = 0; mask = 0; root = -1; }
    // chordAt (sample): what sounds there { mask of 12 bits (0: none), root (-1: unknown), samples until the next change }
    struct Now { bool busy = false; int mask = 0, root = -1; double samples = 1.0e9; };
    template <typename ChordAt>
    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out, int numSamples, bool follow, bool rootLast, ChordAt&& chordAt)
    {
        out.clear();
        int position = 0;
        const auto advance = [&] (int to)
        {
            for (int turns = 0; position < to && turns < 256; ++turns)
            {
                if (keysDown > 0 || ! follow)
                {
                    play (0, -1, position, rootLast, out);
                    break;
                }
                const Now n = chordAt (position);
                if (n.busy)
                    break;                          // the list is being changed: as it was
                play (n.mask, n.root, position, rootLast, out);
                if (! (n.samples < (double) (to - position)))
                    break;
                position += std::max (1, (int) std::ceil (n.samples));
            }
            position = std::max (position, to);
        };
        for (const auto meta : in)
        {
            const auto msg = meta.getMessage();
            const int at = juce::jlimit (0, numSamples, meta.samplePosition);
            if (msg.isNoteOnOrOff())
            {
                advance (at);
                auto& key = down[(size_t) msg.getNoteNumber()];
                const auto bit = (std::uint16_t) (1u << (juce::jlimit (1, 16, msg.getChannel()) - 1));
                const bool was = key != 0;
                if (msg.isNoteOn())
                {
                    play (0, -1, at, rootLast, out);
                    key = (std::uint16_t) (key | bit);
                }
                else
                    key = (std::uint16_t) ((key & bit) != 0 ? key & ~bit : 0);
                keysDown += (key != 0 ? 1 : 0) - (was ? 1 : 0);
            }
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                advance (at);
                reset();                            // the Player forgets its chord with it; the song's comes back after
            }
            out.addEvent (msg, meta.samplePosition);
        }
        advance (numSamples);
    }
    bool playing() const noexcept { return count > 0; }

private:
    void play (int newMask, int newRoot, int at, bool rootLast, juce::MidiBuffer& out)
    {
        if (newMask == mask && (newRoot == root || newMask == 0))
            return;
        for (int i = 0; i < count; ++i)
            out.addEvent (juce::MidiMessage::noteOff (1, notes[(size_t) i]), at);
        count = 0;
        mask = newMask;
        root = newRoot;
        if (mask == 0)
            return;
        int first = root;
        if (first < 0 || first > 11)
            for (first = 0; ((mask >> first) & 1) == 0;) ++first;
        const int lowest = 55 + (first - 7 + 12) % 12;
        for (int n = 0; n < 12; ++n)
            if (((mask >> ((first + n) % 12)) & 1) != 0)
                notes[(size_t) count++] = lowest + n;
        // Seq is moved by the key pressed last: the root
        for (int i = 0; i < count; ++i)
            out.addEvent (juce::MidiMessage::noteOn (1, notes[(size_t) (rootLast ? count - 1 - i : i)], (juce::uint8) 100), at);
    }
    std::array<std::uint16_t, 128> down {};         // the user's keys: a bit per channel
    std::array<int, 12> notes {};
    int keysDown = 0, count = 0, mask = 0, root = -1;
};

class Player
{
public:
    // The step lane positions (for the grid's playheads): the step each lane is on, -1 when stopped.
    std::array<std::atomic<int>, numLanes> shownStep {};
    std::atomic<int> heldShown { 0 };

    Player() { for (auto& s : shownStep) s.store (-1); }
    void prepare (double sampleRate);
    void reset() noexcept;          // everything off, the clock stopped (no notes out: call flush first)
    // Takes the block's MIDI, writes what the engine plays into `out` (cleared first). Off: `out` = `in`.
    // ppq < 0 or ! playing: no transport.
    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out, int numSamples, const Settings& s, const Pattern& pattern,
                  bool hostPlaying, double ppq, double hostBpm);
    // The ends of what it has sounding now, for whoever takes its place in the chain (Acordes por paso switched on).
    void soundingEnds (juce::MidiBuffer& into) const;
    // The chord last held (for the MIDI clip), as notes and velocities; count 0: none yet.
    struct Chord { std::array<int, 16> note {}; std::array<int, 16> velocity {}; int count = 0; };
    Chord lastChord() const noexcept;
    void setSeed (juce::int64 seed) noexcept { rng.setSeed (seed); }
    bool active() const noexcept { return wasOn; }      // on, or notes of its own still to end
    // A/B 08-12-2026 (off: as before): without the host's clock, each step's sample worked out from the samples
    // since the clock started (not from the beats added block by block), so that the block size does not move it.
    bool exactClock = false;

private:
    struct Held { int note, velocity; juce::uint32 order; };
    struct Pending { juce::int64 at; int note; bool on; int velocity; juce::uint32 id; };      // id: the same for a start and its end
    double rate = 48000.0;
    std::array<Held, 16> held {};
    int heldCount = 0;
    std::array<std::uint16_t, 128> downOn {};       // the keys down: a bit per MIDI channel each is held on (27-12-2026)
    std::array<juce::int64, 128> pressedAt {};      // the sample each key was pressed
    juce::int64 struckAt = std::numeric_limits<juce::int64>::min();     // and the last of them
    juce::uint32 pressCounter = 0;
    std::array<Pending, 512> pending {};
    int pendingCount = 0;
    std::array<juce::uint32, 128> sounding {};      // the id of the start each note sounds from (0: silent)
    juce::uint32 startCount = 0;
    juce::int64 now = 0;            // samples since prepare
    bool running = false, wasOn = false, wasHost = false, ppqKnown = false;
    double freeBeat = 0.0, lastPpqEnd = -1.0;
    juce::int64 anchorSample = 0;           // exactClock: where the free clock (re)started or the tempo changed
    double anchorBeat = 0.0, anchorBps = 0.0;
    juce::int64 arpIndex = 0, lastFired = std::numeric_limits<juce::int64>::min();
    double firedStepBeats = 0.0;    // the step length lastFired counts in (09-12-2026)
    juce::int64 lastStepAt = std::numeric_limits<juce::int64>::min();      // the sample the last step was due at (23-12-2026)
    juce::Random rng { 12345 };
    std::atomic<unsigned> chordVersion { 0 };
    Chord chordCopy;

    void addNote (juce::int64 on, juce::int64 off, int note, int velocity) noexcept;
    void playPending (juce::int64 before, int numSamples, juce::MidiBuffer& out) noexcept;
    void dropLetGo() noexcept;
    bool olderDown (juce::int64 than) const noexcept;
    void allOff (juce::MidiBuffer& out, int at) noexcept;
    void playStep (juce::int64 step, juce::int64 atSample, double stepSamples, const Settings& s, const Pattern& p);
    int arpNote (const Settings& s) noexcept;
    void keepChord() noexcept;
};
}
