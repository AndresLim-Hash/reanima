#pragma once

#include "Params.h"
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <memory>
#include <vector>

// Serum 2-style effects rack: a main chain and two parallel buses, each made of
// slots. A slot holds any effect (duplicates allowed) or a splitter; the modules
// after a splitter only process the bands marked "procesar", the rest bypasses
// them and rejoins at the end of the chain.
namespace Fx
{
enum Type
{
    Empty, HyperDim, Distortion, Flanger, Phaser, Chorus, Delay, Compressor, Reverb, EQ, Filter, Bode, Utility,
    SplitLH, SplitLMH, SplitMS,
    Impronta,       // after the splitters: the menu's order is the order saved in projects
    PhaseDist,      // 06-12-2026
    NumTypes
};

inline bool isSplitter (int t) noexcept { return t == SplitLH || t == SplitLMH || t == SplitMS; }

struct ParamSpec
{
    enum Kind { Knob, Choice, Toggle };
    enum Curve { Linear, Skew, Symmetric };

    const char* name;
    Kind kind = Knob;
    float min = 0, max = 1, def = 0;
    Curve curve = Linear;
    float centre = 0;           // for Skew
    const char* unit = "";
    const char* choices = "";   // "a|b|c" for Choice
    float step = 0;
    int numChoices = 0;         // kept apart: the audio thread must not parse the text
};

struct TypeSpec
{
    const char* name;
    float defaultMix = 1.0f;
    std::vector<ParamSpec> params;
};

const TypeSpec& spec (int type);
juce::StringArray typeNames();
juce::StringArray choicesOf (const ParamSpec& s);

float toValue (const ParamSpec& s, float norm);
float toNorm (const ParamSpec& s, float value);
int choiceIndex (const ParamSpec& s, float norm);
juce::String format (const ParamSpec& s, float norm);
// The value (0..1) of what is typed in a knob's box: as it is shown ("2.50 kHz", "50 %", "1.20 s") or the bare number.
float parse (const ParamSpec& s, const juce::String& text);

// Value of parameter k of a slot, in real units (index for choices, 0/1 for toggles).
inline float value (int type, int k, const float* norm) { return toValue (spec (type).params[(size_t) k], norm[k]); }

struct Module
{
    virtual ~Module() = default;
    virtual void prepare (double sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process (float* L, float* R, int n, const float* norm, double bpm) = 0;

    // Gives a dry signal the same delay and phase the wet one picked up inside the module. path 0: the one the slot's Mix
    // blends; 1 and 2: what sounds in parallel with the bus the module is in (each has filters of its own).
    virtual void align (int /*path*/, float*, float*, int) {}
    virtual void clearAlign (int /*path*/) {}       // that path starts to be fed after a while without it
    void alignDry (float* l, float* r, int n) { align (0, l, r, n); }
    virtual bool shifts (const float* /*norm*/) const { return false; }         // align does something, with these knobs
    virtual bool shiftsBus (const float* norm) const { return shifts (norm); }  // ... for the sounds in parallel with its bus too
    virtual double settleSeconds() const { return 0.0; }                        // what its own filters and align's take to fill
    // What glides inside the module goes at once to where it is set (nothing is being heard).
    virtual void jump() {}
    // It blends the slot's Mix itself (the dry it has inside is in phase with what it does): from and to, over the next process().
    virtual bool mixesItself (const float* /*norm*/) const { return false; }
    virtual void setMix (float /*from*/, float /*to*/) {}

    // The sidechain's audio for the samples the next process() call gets (null: none). Impronta listens to it.
    virtual void setSidechain (const float*, const float*) {}

    // Set by the rack when it runs the module, cleared when the rack clears it (08-12-2026). Every prepare() ends in
    // reset(), so a module that has not run since is already as reset() leaves it, and clearing it again is skipped: the
    // FX switch turned off used to clear every effect ever chosen in every slot in one block (reverbs and delays of
    // seconds: 3.9 ms of a 2.7 ms block at 96 kHz).
    bool ran = false;
    void resetIfRan() { if (ran) { reset(); ran = false; } }
};

std::unique_ptr<Module> create (int type);
}

class FxRack
{
public:
    FxRack();
    ~FxRack();

    void prepare (double sampleRate);
    void reset();

    // Message thread (or offline): creates the modules the current slot types need.
    void ensureModules (const ParamSnapshot& p);

    // Before playing (prepareToPlay): the FX switch where the parameter is, without a fade.
    void settleSection (bool on) noexcept { sectionMix = on ? 1.0f : 0.0f; }

    // Audio thread.
    void process (juce::AudioBuffer<float>& buffer, const ParamSnapshot& p, double bpm);
    // Audio thread, before process(): the sidechain for that block (null: none), for Impronta.
    void setSidechain (const float* left, const float* right, int length) noexcept
    {
        sideL = left;
        sideR = right;
        sideLen = left != nullptr ? length : 0;
    }

    static int chainStart (int chain) noexcept { return chain == 0 ? 0 : P::fxMainSlots + (chain - 1) * P::fxBusSlots; }
    static int chainSize (int chain) noexcept { return chain == 0 ? P::fxMainSlots : P::fxBusSlots; }

private:
    static constexpr int neverRan = -1;

    // A slot from one piece of audio to the next (27-12-2026: FX-05 to FX-08). The effect that sounds may not be the one asked
    // for: one that is changed, taken away or switched off goes out first, as it was, and then the new one comes in.
    struct Slot
    {
        std::array<std::atomic<Fx::Module*>, Fx::NumTypes> live {};
        std::vector<std::unique_ptr<Fx::Module>> owned;
        std::array<juce::dsp::LinkwitzRileyFilter<float>, 3> xover;   // splitters
        std::array<std::array<juce::dsp::LinkwitzRileyFilter<float>, 2>, 2> xoverDry;      // the same turn of phase for what sounds in parallel
        std::array<float, P::fxParamsPerSlot> lead {};      // (for the knobs smoothed twice: startsGently)
        std::array<float, P::fxParamsPerSlot> knobs {};     // what the effect is given: its knobs, on their way to the parameters
        std::array<float, 6> bands {};      // splitters: each band's gain and its part that is processed, at the end of the last piece
        float mix = 1.0f;           // value at the end of the last piece, to ramp from
        float in = 0.0f;            // 0: the signal as it came; 1: the effect in the chain
        float feed = 1.0f;          // what goes into an effect that repeats it later, coming in (its first echo has no edge)
        float duck = 1.0f;          // a choice of the effect (its type, mode...) changes while it is at 0
        int settling = 0;           // samples left before it comes in: its filters fill first
        int dryFed = 0;             // samples the dry of Mix has been through its filters without a stop
        int running = neverRan;     // the effect that is sounding
    };
    void enter (Slot& slot, int slotIndex, int type, const ParamSnapshot& p, bool atOnce) noexcept;
    int askedOf (int slotIndex, const ParamSnapshot& p) const noexcept;     // the effect the slot is set to, switched on and made
    bool moveKnobs (Slot& slot, int slotIndex, const ParamSnapshot& p, int n) noexcept;    // true: a knob is on its way
    void runModule (Slot& slot, int slotIndex, float* L, float* R, int n, const ParamSnapshot& p, double bpm, bool leaving, bool frozen);
    void runSplitter (Slot& slot, int slotIndex, float* L, float* R, int n, const ParamSnapshot& p, bool leaving, bool frozen);
    float cutOf (int type, const float* knobs, int k) const noexcept;
    void wakeChain (int chain, const ParamSnapshot& p) noexcept;
    using Aligned = std::array<int, P::fxMainSlots + 2 * P::fxBusSlots>;       // the effect in each slot whose turn of phase is followed (0: none)
    bool shiftsBus (int slotIndex, int type) const noexcept;
    bool turning (int bus, const ParamSnapshot& p, bool sounding);
    void alignTo (int bus, int path, float* L, float* R, int n, bool wanted);
    Aligned aligned {};
    void forgetChain (int chain, int as) noexcept;

    void processRack (juce::AudioBuffer<float>& buffer, const ParamSnapshot& p, double bpm);
    void silenceModules() noexcept;
    void clearModules (bool all) noexcept;
    bool clearPending = false;      // switched off: the effects that ran are cleared one per block (all at once if switched on before)
    void processBlock (float* L, float* R, int n, const ParamSnapshot& p, double bpm, const bool* busOn, bool mainOn);
    void processChain (int chain, float* L, float* R, int n, const ParamSnapshot& p, double bpm, bool hold);
    bool chainActive (int chain, const ParamSnapshot& p) const;
    double sleepSeconds (const ParamSnapshot& p) const noexcept;

    std::array<Slot, P::numFxSlots> slots;
    juce::AudioBuffer<float> dry, bus1, bus2, scratch, bypass;
    // The FX tab's on/off switch: 1 the rack as it is, 0 the signal as it came; it glides in sectionFadeSeconds.
    juce::AudioBuffer<float> sectionDry;
    float sectionMix = 1.0f;
    static constexpr double sectionFadeSeconds = 0.03;
    double sampleRate = 48000.0;
    float mainLevel = 1.0f, sendLevel[2] { 0.0f, 0.0f }, busLevel[2] { 1.0f, 1.0f };
    int silentSamples = 0;
    // 13-12-2026: a bus whose send has gone to 0 keeps running until its own tail is gone (a delay's echoes, a reverb):
    // before, the bus stopped at once and its tail was cut with a click (a send automated or modulated down to 0).
    // How long its output has been silent since its send was 0; asleep at the start, so a send never opened costs nothing.
    static constexpr int busAsleep = 1 << 30;
    int busRest[2] { busAsleep, busAsleep };
    float busIn[2] { 0.0f, 0.0f };          // a bus that is left without effects fades out with the last one still in (FX-07)
    // What sounds in parallel with a bus whose effects turn the phase goes through the same turn (FX-02, SON-05): 0 as it came, 1 turned.
    float alignIn[2] { 0.0f, 0.0f }, alignNext[2] { 0.0f, 0.0f };
    int alignFed[2][2] {};                  // samples its filters have been through, for the dry sound and for the other bus
    bool freshRack = true;                  // nothing has gone through since the reset
    float busRoute[2] { -1.0f, -1.0f };     // 0: added after the main chain; 1: into it (-1: as set, at the next piece)
    bool busSlept[2] { false, false };
    bool slept = false;                     // nothing sounded: the knobs moved meanwhile are taken at once
    bool prepared = false;
    const float* sideL = nullptr;
    const float* sideR = nullptr;
    int sideLen = 0, sideStart = 0;     // sideStart: where the rack block being processed starts in the host's block
    int sideBase = 0;                   // ... where the piece given to processRack starts in it
};
