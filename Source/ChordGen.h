#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <algorithm>
#include <cstdint>

// CHD (07-12-2026): one key becomes a chord. Ideas from Telepathic Instruments' ORCHID and CoralFlower (FM-1),
// in Reanima's own way:
//  - Tonalidad: the chord of the key's degree in the key in use (Re in Do mayor: Re menor). A key out of the scale
//    plays a borrowed chord (from the parallel modes of the same tonic: Lab in Do mayor comes from Do menor).
//    A type other than Auto forces that chord on any key, as ORCHID's chord buttons do over its Key Mode.
//  - Fijo: every key plays the type chosen.
//  - Extensions 6, 7, maj7, 9, 11, 13 (in Tonalidad, the key's own: the 7 of Sol in Do mayor is Fa).
//  - Voicing: each step up takes the lowest note an octave up, each step down the highest an octave down (a
//    cascade of inversions through the register). Conducción suave: of the voicings near the dial's, the one
//    whose notes move least from the chord before.
//  - Bajo: the root, the fifth or the chord's lowest note, one or two octaves under the chord.
//  - Rasgueo and Humanizar: the new notes one after another (up or down), and small changes of time and velocity.
// Several keys: the last pressed is the chord; letting it go brings back the one pressed before (still held).
// A new chord keeps the notes it shares with the one sounding (no new attack) and starts only its own.
// The key is taken when the chord starts: a key change (Live's, through REANIMA Link) never moves a chord held.
namespace Chd
{
enum Mode { ModeKey, ModeFixed };
enum Type { TypeAuto, TypeMajor, TypeMinor, TypeSus2, TypeSus4, TypeDim };
enum Bass { BassOff, BassRoot, BassFifth, BassInversion };

struct Settings
{
    bool on = false;
    int mode = ModeKey, type = TypeAuto;
    bool ext6 = false, ext7 = false, extMaj7 = false, ext9 = false, ext11 = false, ext13 = false;
    int voicing = 0;                // -12..12
    int octave = 0;                 // -3..3: the whole chord (and its bass) octaves up or down
    bool lead = true;
    int bass = BassOff, bassOctaves = 1;
    float strumMs = 0.0f;
    bool strumDown = false;
    float humanize = 0.0f;          // 0..1
};

constexpr int maxNotes = 12;
struct Notes
{
    std::array<int, maxNotes> note {};
    int count = 0;
    void add (int n) noexcept
    {
        if (n < 0 || n > 127 || count >= maxNotes)
            return;
        for (int i = 0; i < count; ++i)
            if (note[(size_t) i] == n)
                return;
        note[(size_t) count++] = n;
    }
    bool has (int n) const noexcept
    {
        for (int i = 0; i < count; ++i)
            if (note[(size_t) i] == n)
                return true;
        return false;
    }
    void sort() noexcept { std::sort (note.begin(), note.begin() + count); }
};

// The chord's intervals over its root (ascending, the root's 0 first), from the settings and the key.
Notes intervalsFor (int rootNote, const Settings& s, int keyRoot, int keyScale) noexcept;
// The chord for a key: its voices (sorted, without the bass) and the bass (-1: none). `previous`: the voices of the
// chord before, for Conducción suave (count 0: none), before Octava moved them: Octava (11-12-2026) moves the chord once
// its voices are chosen, or the voice leading would choose the inversion that brings it back to where it was.
// unshifted: the voices before Octava (the next chord's `previous`).
void build (int keyNote, const Settings& s, int keyRoot, int keyScale, const Notes& previous, Notes& voices, int& bass,
            Notes* unshifted = nullptr) noexcept;

// The settings within one block (23-12-2026): the keyboard's buttons change them at the sample each one goes down or up.
// Taken all at once at the block's start, the chord held changed up to a whole buffer early.
struct Changes
{
    struct One { int at = 0; Settings set; };
    std::array<One, 32> list {};
    int count = 0;
    void add (int at, const Settings& set) noexcept
    {
        if (count == (int) list.size())
            --count;                        // no room: the last one stands for the rest
        list[(size_t) count++] = { at, set };
    }
};

class Player
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;              // forgets everything (no notes out)
    // Takes the block's MIDI and writes what goes on (cleared first). Off: the MIDI as it came (switching on with keys
    // down ends them and plays their chord; switching off ends the chord). s: the settings at the block's start.
    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out, int numSamples, const Settings& s,
                  int keyRoot, int keyScale, const Changes* changes = nullptr) noexcept;
    // The notes it plays now (for the detector), and the keys held (for ARP · SEQ's hand-over).
    std::array<std::atomic<std::uint64_t>, 2> shown {};
    bool active() const noexcept { return wasOn; }
    // The DAW starts to play (23-12-2026): with no key down, the first chord does not follow the last one heard before (its
    // inversion came from it: the same clip, started again, played other notes).
    void transportStarted() noexcept
    {
        if (heldCount == 0)
            leadFrom = lastVoices = {};
    }
    Notes sounding() const noexcept;
    // the keys held, as note-ons (their velocity and channel) at the block's start
    void heldAsEvents (juce::MidiBuffer& into) const;

private:
    struct Key { int note, velocity, channel, keyRoot, keyScale; bool raw; };    // raw: sounded as it came (CHD off)
    struct Pending { juce::int64 at; int note, velocity, channel; };
    double rate = 48000.0;
    juce::int64 now = 0;
    std::array<Key, 16> held {};
    int heldCount = 0;
    bool wasOn = false;
    // the notes on (or waiting to start, in `pending`): velocity and channel of each, -1 when off
    std::array<std::int8_t, 128> onVelocity {}, onChannel {};
    std::array<std::array<bool, 128>, 16> rawOn {};      // the notes sounding as they came (CHD off), by channel (27-12-2026)
    std::array<Pending, 64> pending {};
    int pendingCount = 0;
    Notes leadFrom;                     // the voices before the chord now (Conducción suave)
    Notes lastVoices;
    int lastBass = -1;
    juce::Random rng { 7 };

    void apply (const Notes& voices, int bass, int at, int velocity, int channel, const Settings& s, juce::MidiBuffer& out) noexcept;
    void endAll (int at, juce::MidiBuffer& out) noexcept;
    void chordFor (const Key& k, const Settings& s, int at, juce::MidiBuffer& out, bool newChord) noexcept;
    void flushPending (int numSamples, juce::MidiBuffer& out) noexcept;
    void publish() noexcept;
};
// The keyboard with CHD on (07-12-2026, as in CoralFlower, the user's layout): Do2 to La#2 (MIDI 48 to 58, white and
// black) are CHD's eleven buttons, in the panel's order: Mayor, Menor, Sus2, Sus4, Dis, 6, 7, maj7, 9, 11, 13. From
// Do3 (60) up the white keys are the degrees of the key in use (Do3 = I, Re3 = ii ... Do4 = I an octave up); every
// other key (black from Do3 up, under Do2) does not sound; Si2 (59) switches Botones del teclado between Hold (the button acts while the
// key is down; the last type held rules) and Latch (each press switches it, and it is written in the parameters by the
// message thread; until then it acts here, so the chord changes at once).
constexpr int buttonFirst = 48, numButtons = 11, degreesFrom = 60, latchKey = 59;
enum ButtonId { BtnMajor, BtnMinor, BtnSus2, BtnSus4, BtnDim, Btn6, Btn7, BtnMaj7, Btn9, Btn11, Btn13 };
constexpr int numTypeButtons = 5, numExtButtons = 6;

// The note of a degree key (-1: not one), in the key given.
int degreeNote (int key, int keyRoot, int keyScale) noexcept;
// A setting's extension by its button (0 = 6 ... 5 = 13).
bool& extOf (Settings& s, int ext) noexcept;
bool extOf (const Settings& s, int ext) noexcept;

class Keyboard
{
public:
    Keyboard() { reset(); }
    void reset() noexcept;
    // in -> out (cleared first): the buttons taken, the degree keys as their notes. CHD off: as it came (a key pressed
    // while on still ends as the note it played).
    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out, const Settings& s, bool latch, int keyRoot, int keyScale) noexcept;
    // the settings with the buttons applied
    Settings effective (const Settings& s) const noexcept;
    // the same at the start of the block just processed, and how the buttons changed them within it
    const Settings& atStart() const noexcept { return start; }
    const Changes& changesNow() const noexcept { return changes; }

    // Latch, for the message thread: the type (0 Auto .. 5 Dis, -1 nothing asked) and the extensions asked for
    // (mask of the asked, and their values); requestSeq grows with each press, ackSeq says what was written.
    std::atomic<int> requestType { -1 }, requestExtMask { 0 }, requestExtOn { 0 };
    std::atomic<int> requestLatch { -1 };            // Si2 pressed: Botones del teclado asked (0 Hold, 1 Latch; -1 nothing)
    std::atomic<unsigned> requestSeq { 0 }, ackSeq { 0 };
    // the eleven buttons as they act now (bit per button), for the panel
    std::atomic<int> shown { 0 };
    // Botones del teclado as it acts now (Si2 switches it before the parameter follows)
    bool latchNow (bool latchAsked) const noexcept { return pendLatch >= 0 ? pendLatch == 1 : latchAsked; }

private:
    // per channel and key (27-12-2026: in MPE the same key may be down on two): -1 none, -2 a button, -3 ended (its chord
    // already off), else its note
    std::array<std::array<std::int16_t, 128>, 16> mapped {};
    std::array<unsigned, numButtons> heldAt {};   // Hold: when each button went down (0: up)
    unsigned clock = 0;
    int pendType = -1, pendExtMask = 0, pendExtOn = 0, pendLatch = -1;
    unsigned pendSeq = 0;
    int ackedBlocks = 0;
    Settings start;
    Changes changes;
    void press (int button, const Settings& s, bool latch) noexcept;
    void publish (const Settings& s) noexcept;
    void ask() noexcept;
};
}
