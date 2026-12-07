#pragma once

#include "Dice.h"
#include <juce_core/juce_core.h>

// The dice beside the presets: a random sound made the way a preset is (the same values and effect settings),
// so it is applied, saved and undone like one. Every value stays inside a range that makes sense for its
// control, and the choices hang together: the engine's own controls for the engine chosen, modulation only
// to what is in use (the filter when it is on, unison detune when there is unison), the macros and the matrix,
// a recipe of effects for the kind of sound (Dice::makeFx), and (07-12-2026) ARP · SEQ and STEP FX in a good
// part of the rolls, each with a recipe that suits the sound (a bassline for a bass, a slow sweep for a pad).
// The level is set by the processor afterwards, by ear-like measurement (ReanimaProcessor::randomize). The
// rolls come from a deck (Dice.h): 1000 of them, unlike each other, none twice in a cycle.
namespace Randomizer
{
struct Result
{
    std::vector<Factory::Setting> values;
    std::vector<Factory::FxSetting> fx;
    bool arp = false, stepFx = false;           // their patterns, when the roll turns them on
    StepSeq::Pattern arpPattern;
    StepFx::Pattern stepFxPattern;
};

// keepEnvelope: the ADSR is locked (Fijar ADSR) and must not change. engines: the engines it may choose
// (bit per engine). sig: the roll's choices, for the deck.
Result make (juce::Random& rng, bool keepEnvelope, int engines = 0x3f, Dice::Signature* sig = nullptr);
} // namespace Randomizer
