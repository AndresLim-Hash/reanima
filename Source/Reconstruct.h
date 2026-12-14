#pragma once

#include "SampleAnalysis.h"

// Offline reconstruction of what a sample would sound like if it kept playing: a long,
// seamless stereo "bed" built from a region of the sample in the frequency domain.
// Tonal peaks stay phase coherent (with a small jitter proportional to their frequency),
// everything else keeps its spectrum but gets new phases, and the stereo image of every
// bin is kept. The bed is played as plain audio, so no grains or oscillators are involved.
namespace Reconstruct
{
// How the beds are built (BedOptions::method). 14 since 29-11-2026, chosen by ear: the hybrid bed (steady body,
// the sample's real motion above it, no loop) with half of the sample's own character (pitch tremor, level flicker,
// the body's noise); see docs/motor_a_reconstruccion_2026-11-28.md, rounds 1 to 3.
// Every earlier bed is kept whole: 0 the phase-vocoder bed of before 28-11, 1 the frozen additive bed (B), 7 the
// hybrid without character, and so on. Setting this brings any of them back.
// The labs (tests/EngineALab.cpp, CPUBENCH_BED) change it to compare.
inline int bedMethod = 14;
inline bool labReportOn = false;    // labs only: write what the additive analysis found into labReport
inline juce::String labReport;
inline juce::CriticalSection labReportLock;    // the two beds are analysed on two threads
inline int labStem = 0;             // labs only: engine A plays 1 the original alone, 2 the beds alone (0: both, always in the plugin)

struct Region { int start = 0, end = 0; };

struct BedOptions
{
    double seconds = 8.0;
    float jitterCents = 3.0f;       // spread of the tonal peaks
    float tonalDb = 12.0f;          // prominence above the local floor to count as tonal
    float targetRms = 1.0f;         // RMS of the mono mix of the result
    double period = 0.0;            // samples per cycle when the pitch is known
    juce::int64 seed = 1;
    Region noiseRegion;             // round 2: where the noise of the settled sound is measured (empty: the region)
    Region bodyRegion;              // round 3: the held part of the sample, where its character is measured
    std::vector<double>* goodOffsets = nullptr;   // round 2b: where voices may start (whole cycles, in phase)
    int method = 0;                 // 0: phase vocoder; 1: additive, frozen; 2: additive with the region's slow motion;
                                    // 3: phase vocoder without jitter or wander; 4 to 8: round 2; 13 to 19: round 3 (Reconstruct.cpp)
};

// Removes the level changes of a region, keeping the balance between channels.
juce::AudioBuffer<float> flattenedRegion (const juce::AudioBuffer<float>& audio, double sr, Region r);

juce::AudioBuffer<float> makeBed (const juce::AudioBuffer<float>& audio, double sr, Region r, const BedOptions& options);

// Bright body right after the attack, and darker region further into the decay.
Region earlyRegion (const SampleData& s);
Region lateRegion (const SampleData& s);

// Fills in the two beds of an analysed sample.
void buildBeds (SampleData& s);
// Trozo ONE SHOT Tal cual (13-12-2026): beds of silence (a few thousand samples), so that engine A plays the copy as
// it is through its usual path and nothing is heard past its end; the real ones took 1-2 s and 34 MB a slice.
void silentBeds (SampleData& s);
}
