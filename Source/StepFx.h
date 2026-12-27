#pragma once

#include "HalfBand.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

// STEP FX (06-12-2026): three lanes of up to 64 steps that move effects on the sum of the voices, after the rack's
// effects and before Mono, Volumen and the MASTER. Each lane drives one effect of its own (its own filter, delay,
// reverb...): Paso bajo, Paso alto, Volumen, Panorama, Distorsión, Delay (the send), Reverb (the send) or Tono, and
// (07-12-2026, the processors of Logic's Step FX that were missing) Paso banda, Muesca, Pico, Peine, Anillo,
// Bitcrusher, Downsampler, Chorus, Flanger and Excitador, and (07-12-2026, the user's list) Repetidor, Reverse,
// Frenado, Phaser, Vocal, Anchura, Congelar, Eco tiempo, Eco realim. and Media vel. New targets go at the end: the
// saved lanes keep their number.
// The modulator (07-12-2026, after Logic's): each lane's Swing, its envelope per step (Ataque, Mantener, Caída: how
// the effect comes in and goes out inside each step), each step's Duración (the part of the step where the effect
// acts) and Ligado (the step runs into the next one: no new start, the value slides to the next step's); pattern
// operations (invert, reverse, shift, double); and an XY pad (the parameters stepFxX and stepFxY) with four
// destinations, two on each axis.
// The steps run at the lane's Ritmo from where Inicio says: the song's bars (Transporte), each note played (Cada
// nota) or a clock of their own (Libre). Profundidad scales how far a lane moves its effect from neutral; Deslizar
// glides between steps (0: a step changes at once, with 2 ms against clicks).
// The default pattern is neutral: the lanes on but every step where its effect does nothing.
namespace StepFx
{
constexpr int numLanes = 3, maxSteps = 64;
enum Target { Off, LowPass, HighPass, Volume, Pan, Drive, DelaySend, ReverbSend, Pitch,
              BandPass, Notch, Peak, Comb, Ring, Bitcrush, Downsample, Chorus, Flanger, Exciter,
              Repeat, Reverse, TapeStop, Phaser, Formant, Width, Freeze, EchoTime, EchoFeedback, HalfSpeed, numTargets };
// The menu's order, in groups (a target's number never changes): -1 starts a group, whose title is groupName.
const std::vector<int>& menuOrder();
const char* groupName (int group) noexcept;
const char* targetName (int target) noexcept;           // UTF-8
float neutralValue (int target) noexcept;               // the step value where the effect does nothing
juce::String valueText (int target, float value, float depth);
constexpr int numRates = 8;
const char* rateName (int rate) noexcept;
double rateBeats (int rate) noexcept;                   // 1/16: 0.25
bool fromMiddle (int target) noexcept;                  // neutral in the middle (Panorama, Tono, Anchura)

// The XY pad's destinations: none, each lane's Profundidad, Deslizar and Swing, and the mix of all of STEP FX.
enum XyDest { XyNone, XyDepth1, XyDepth2, XyDepth3, XyGlide1, XyGlide2, XyGlide3, XySwing1, XySwing2, XySwing3, XyMix, numXyDests };
const char* xyDestName (int dest) noexcept;             // UTF-8

struct Lane
{
    int target = Off, length = 16, rate = 5;
    float depth = 1.0f, glide = 0.0f;
    // Swing (0: straight; 1: each second step starts three quarters of the way, 75 %), and the envelope of each
    // step as parts of it: Ataque (rising from neutral), Mantener, Caída (back to neutral). 0, 1, 0: as drawn.
    float swing = 0.0f, attack = 0.0f, hold = 1.0f, release = 0.0f;
    std::array<float, maxSteps> value {};
    std::array<float, maxSteps> gate;                   // Duración: the part of each step where it acts (1: all)
    std::array<unsigned char, maxSteps> tie {};         // Ligado: the step runs into the next one
    Lane() noexcept { gate.fill (1.0f); }
    bool shaped() const noexcept;                       // anything of the modulator away from its default
};

struct Pattern
{
    std::array<Lane, numLanes> lane;
    std::array<int, 4> xy {};                           // the XY pad: X's two destinations, then Y's
    Pattern() noexcept { clear(); }
    void clear() noexcept;
    void neutralise (int laneIndex) noexcept;            // every step of a lane where its effect does nothing
    juce::String toString() const;
    static Pattern fromString (const juce::String& text);      // a bad text gives the default pattern
    bool operator== (const Pattern& o) const noexcept;
};

// Values at random for a lane, shaped for its effect (a gate, a filter's ups and downs...).
void generate (Pattern& p, int laneIndex, juce::Random& rng);

// Operations on a lane's steps (inside its length; values, Duración and Ligado move together).
void invert (Pattern& p, int laneIndex) noexcept;       // high steps low and low steps high, in the lane's range
void reverse (Pattern& p, int laneIndex) noexcept;      // the steps back to front
void shift (Pattern& p, int laneIndex, int by) noexcept;   // turned one step (by +1: to the right)
void duplicate (Pattern& p, int laneIndex) noexcept;    // the steps twice, the length doubled (up to 64)

// Written by the message thread, read by the audio thread (a seqlock, as StepSeq's).
class SharedPattern
{
public:
    void write (const Pattern& p) noexcept;
    bool read (Pattern& out) const noexcept;
private:
    std::atomic<unsigned> version { 0 };
    Pattern data;
};

enum Start { Transport, EachNote, Free };

struct Clock
{
    bool playing = false;
    double ppq = -1.0, bpm = 120.0;
};

class Processor
{
public:
    std::array<std::atomic<int>, numLanes> shownStep {};     // for the editor's playheads; -1: off

    Processor() { for (auto& s : shownStep) s.store (-1); }
    void prepare (double sampleRate);
    void reset() noexcept;
    // A note started at this sample of the next block (Cada nota): up to 64 a block are kept.
    void noteStarted (int at) noexcept;
    // The block in place. on: off, nothing happens (the effects' tails are let go).
    // Switched off or on, it crossfades with the dry signal in fadeSeconds (then, off, its tails are cleared).
    // x and y: the XY pad (0 to 1), for the destinations the pattern gives it.
    void process (float* L, float* R, int n, bool on, int start, const Clock& clock, const Pattern& pattern,
                  float x = 1.0f, float y = 1.0f) noexcept;
    // Before playing: on or off as the parameter says, without the crossfade.
    void settle (bool on) noexcept { mix = on ? 1.0f : 0.0f; }
    // A/B 08-12-2026 (off: as before): the free clock read from the samples processed and the chunks on a grid
    // counted from them, so that the block size does not move a step by a sample.
    bool exactClock = false;

private:
    struct Svf
    {
        float ic1[2] {}, ic2[2] {};
        float g = 0.5f, k = 1.4f, a1 = 0.5f, a2 = 0.2f, a3 = 0.1f;
        void set (float hz, float q, float rate) noexcept;
        enum Mode { Low, High, Band, Notch, Peak };
        void process (float& l, float& r, int mode) noexcept;
        void reset() noexcept { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f; }
    };
    // Distorsión and Excitador at a higher rate (four times; twice from 60 kHz up): what they add over half the rate does not
    // fold back into the sound (FX-15, 27-12-2026). Its filters turn the phase a little, so the whole sound goes through.
    struct Oversampled
    {
        HalfBand::StereoUp2x<10> upOuter;
        HalfBand::StereoDown2x<10> downOuter;
        HalfBand::StereoUp2x<6> upInner;
        HalfBand::StereoDown2x<6> downInner;
        bool four = true;
        float in = 0.0f;            // 0: the sound as it came (the step at 0), 1: through here
        void prepare (double rate);
        void reset() noexcept;
        template <class Shape> void process (float& l, float& r, Shape&& shape) noexcept;
    };
    struct LaneState
    {
        Oversampled over;
        // The effect that sounds: when the lane is given another one, it goes out first and the new one comes in from clean
        // (FX-14, 27-12-2026: what it had in its memory came back with it, whenever that was). -1: nothing since the reset.
        int running = -1;
        float in = 1.0f;
        float lastFrac = 0.0f, lastLength = 1.0f;
        float smooth = -1.0f;        // the value glided to
        float depthNow = -1.0f;      // the depth the last chunk ended at
        Svf svf;
        float lastCut = -1.0f, lastQ = -1.0f;
        std::vector<float> comb[2], mod[2];
        int combWrite = 0, modWrite = 0;
        double ringPhase = 0.0, modPhase = 0.0, holdPhase = 1.0;
        float held[2] {}, exLp[2] {};
        // where the current step is (its absolute number and the beat), for the starts of steps
        long long lastStep = -1;
        double lastBeat = -1.0e9;
        bool tiedIn = false;        // the current step was tied from the one before: it did not start again
        // Repetidor, Reverse, Frenado, Congelar and Media vel.: the last seconds, read back
        std::vector<float> tape[2];
        long long written = 0, origin = 0;
        double readPos = 0.0, speed = 1.0, oldPos = 0.0, oldSpeed = 1.0, segment = 0.0;
        int fadeLeft = 0, slices = 0;
        int fadeTotal = 0;          // the length of the crossfade under way (Repetidor: its own, smooth)
        float wetNow = 0.0f;        // Repetidor: how much of the repeat is heard, gliding (no jump at a step's start or end)
        // Phaser (4 all-pass stages a side), Vocal (three formants), Eco tiempo (the delay that changes length)
        float apZ[2][4] {}, apFb[2] {};
        Svf formant[3];
        float lastVowel = -1.0f;
        double echoDelay = -1.0, echoOld = -1.0;
        int echoFade = 0;
        std::vector<float> delay[2];
        int delayWrite = 0, delayFilled = 0;    // delayFilled: what has been written since it was cleared (nothing before that is read: FX-03)
        float delayLp[2] {};
        juce::Reverb reverb;
        bool reverbRan = false;
        std::vector<float> pitch[2];
        int pitchWrite = 0;
        double pitchPhase = 0.0;
        float pitchSemis = 0.0f;
        int shown = -1;
    };

    static void clearLane (LaneState& s) noexcept;
    void processLane (LaneState& s, int target, float* L, float* R, int n, const float* values) noexcept;
    float tapeAt (int c, const LaneState& s, double pos) const noexcept;

    double rate = 48000.0, currentBpm = 120.0;
    std::array<LaneState, numLanes> lanes;
    double freeBeat = 0.0, noteBeat = 0.0;
    juce::int64 processed = 0, anchorSample = 0;       // exactClock: samples through the chunks, and where the tempo last changed
    double anchorBeat = 0.0, anchorBps = 0.0;
    bool wasOn = false;
    std::array<int, 64> restarts {};
    int restartCount = 0;
    std::array<float, 64> chunkValues {};
    std::array<unsigned char, 64> chunkStarts {};      // a step started at this sample (not one tied from before)
    std::array<float, 64> chunkFrac {}, chunkSteps {};  // how far into the step, and the step's length in samples
    float xyMix = 1.0f;     // the mix of the XY pad, smoothed
    std::array<float, 64> sendL {}, sendR {};
    std::array<float, 64> dryL {}, dryR {}, rawL {}, rawR {};
    float mix = 1.0f;       // 1: STEP FX as it sounds, 0: the dry signal (the switch's crossfade)
    static constexpr double fadeSeconds = 0.03, inSeconds = 0.005;      // inSeconds: a lane's effect going out or coming in
};
}
