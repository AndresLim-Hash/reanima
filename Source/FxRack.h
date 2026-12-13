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

    // Gives the dry signal the same delay and phase the wet one picked up inside the module.
    virtual void alignDry (float*, float*, int) {}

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

    struct Slot
    {
        std::array<std::atomic<Fx::Module*>, Fx::NumTypes> live {};
        std::vector<std::unique_ptr<Fx::Module>> owned;
        std::array<juce::dsp::LinkwitzRileyFilter<float>, 3> xover;   // splitters
        float mix = 1.0f;       // value at the end of the last block, to ramp from
        bool rawDry = false;    // Phase Distortion at Mix 0: the signal as it came (not its aligned, delayed dry)
        int running = neverRan;     // the effect that was sounding in the last block
    };

    void processRack (juce::AudioBuffer<float>& buffer, const ParamSnapshot& p, double bpm);
    void silenceModules() noexcept;
    void clearModules (bool all) noexcept;
    bool clearPending = false;      // switched off: the effects that ran are cleared one per block (all at once if switched on before)
    void processBlock (float* L, float* R, int n, const ParamSnapshot& p, double bpm, const bool* busOn, bool mainOn);
    void processChain (int chain, float* L, float* R, int n, const ParamSnapshot& p, double bpm);
    void split (Slot& slot, int type, const float* norm, float* L, float* R, int n);
    bool chainActive (int chain, const ParamSnapshot& p) const;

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
    bool prepared = false;
    const float* sideL = nullptr;
    const float* sideR = nullptr;
    int sideLen = 0, sideStart = 0;     // sideStart: where the rack block being processed starts in the host's block
};
