#pragma once

#include "StepFx.h"
#include "StepSeq.h"
#include <vector>

// Factory presets of the two step modules (06-12-2026): 50 for STEP FX and 50 for ARP · SEQ, chosen from a menu on
// each tab's title line. A STEP FX preset is its three lanes (Inicio stays the user's). An ARP · SEQ preset is its
// pattern and how it plays it (Modo, Estilo, Dirección, Ritmo, Octavas, Swing, Gate): the key, Sync, Tempo, Latch and
// Densidad stay the user's, and the notes are degrees of the key, so every preset plays in the key that is set.
namespace PatternPresets
{
struct FxPreset
{
    juce::String name, category;
    StepFx::Pattern pattern;
};

struct ArpPreset
{
    juce::String name, category;
    StepSeq::Pattern pattern;
    int mode = 0, style = 0, direction = 0, rate = 9, octaves = 1;
    float swing = 0.0f, gate = 100.0f;
};

const std::vector<FxPreset>& stepFx();
const std::vector<ArpPreset>& arp();
}
