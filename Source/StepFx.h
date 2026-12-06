#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

// STEP FX (06-12-2026): three lanes of up to 64 steps that move effects on the sum of the voices, after the rack's
// effects and before Mono, Volumen and the MASTER. Each lane drives one effect of its own (its own filter, delay,
// reverb...): Paso bajo, Paso alto, Volumen, Panorama, Distorsión, Delay (the send), Reverb (the send) or Tono.
// The steps run at the lane's Ritmo from where Inicio says: the song's bars (Transporte), each note played (Cada
// nota) or a clock of their own (Libre). Profundidad scales how far a lane moves its effect from neutral; Deslizar
// glides between steps (0: a step changes at once, with 2 ms against clicks).
// The default pattern is neutral: the lanes on but every step where its effect does nothing.
namespace StepFx
{
constexpr int numLanes = 3, maxSteps = 64;
enum Target { Off, LowPass, HighPass, Volume, Pan, Drive, DelaySend, ReverbSend, Pitch, numTargets };
const char* targetName (int target) noexcept;           // UTF-8
float neutralValue (int target) noexcept;               // the step value where the effect does nothing
juce::String valueText (int target, float value, float depth);
constexpr int numRates = 8;
const char* rateName (int rate) noexcept;
double rateBeats (int rate) noexcept;                   // 1/16: 0.25

struct Lane
{
    int target = Off, length = 16, rate = 5;
    float depth = 1.0f, glide = 0.0f;
    std::array<float, maxSteps> value {};
};

struct Pattern
{
    std::array<Lane, numLanes> lane;
    Pattern() noexcept { clear(); }
    void clear() noexcept;
    void neutralise (int laneIndex) noexcept;            // every step of a lane where its effect does nothing
    juce::String toString() const;
    static Pattern fromString (const juce::String& text);      // a bad text gives the default pattern
    bool operator== (const Pattern& o) const noexcept;
};

// Values at random for a lane, shaped for its effect (a gate, a filter's ups and downs...).
void generate (Pattern& p, int laneIndex, juce::Random& rng);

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
    void process (float* L, float* R, int n, bool on, int start, const Clock& clock, const Pattern& pattern) noexcept;
    // Before playing: on or off as the parameter says, without the crossfade.
    void settle (bool on) noexcept { mix = on ? 1.0f : 0.0f; }

private:
    struct Svf
    {
        float ic1[2] {}, ic2[2] {};
        float g = 0.5f, k = 1.4f, a1 = 0.5f, a2 = 0.2f, a3 = 0.1f;
        void set (float hz, float q, float rate) noexcept;
        void process (float& l, float& r, bool high) noexcept;
        void reset() noexcept { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f; }
    };
    struct LaneState
    {
        float smooth = -1.0f;        // the value glided to
        Svf svf;
        float lastCut = -1.0f;
        std::vector<float> delay[2];
        int delayWrite = 0;
        float delayLp[2] {};
        juce::Reverb reverb;
        std::vector<float> pitch[2];
        int pitchWrite = 0;
        double pitchPhase = 0.0;
        float pitchSemis = 0.0f;
        int shown = -1;
    };

    void processLane (int index, const Lane& lane, float* L, float* R, int n, const float* values) noexcept;

    double rate = 48000.0, currentBpm = 120.0;
    std::array<LaneState, numLanes> lanes;
    double freeBeat = 0.0, noteBeat = 0.0;
    bool wasOn = false;
    std::array<int, 64> restarts {};
    int restartCount = 0;
    std::array<float, 64> chunkValues {};
    std::array<float, 64> sendL {}, sendR {};
    std::array<float, 64> dryL {}, dryR {};
    float mix = 1.0f;       // 1: STEP FX as it sounds, 0: the dry signal (the switch's crossfade)
    static constexpr double fadeSeconds = 0.03;
};
}
