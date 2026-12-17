#pragma once

#include "StepFx.h"
#include "StepSeq.h"
#include <vector>

// Factory presets of the two step modules (06-12-2026): 200 (250 since 07-12-2026) for STEP FX and 200 for ARP · SEQ (100 Arp, 100 Seq; 344 since 17-12-2026 with 144 by genre, 122 Arp and 222 Seq), chosen from a menu on
// each tab's title line. A STEP FX preset is its three lanes (Inicio stays the user's). An ARP · SEQ preset is its
// pattern and how it plays it (Modo, Estilo, Dirección, Ritmo, Octavas, Swing, Gate): the key, Sync, Tempo, Latch and
// Densidad stay the user's, and the notes are degrees of the key, so every preset plays in the key that is set.
namespace PatternPresets
{
struct FxPreset
{
    juce::String name, category;
    StepFx::Pattern pattern;
    juce::String why;           // what it is and the real case it follows (the menu's tooltip)
};

struct ArpPreset
{
    juce::String name, category;
    StepSeq::Pattern pattern;
    int mode = 0, style = 0, direction = 0, rate = 9, octaves = 1;
    float swing = 0.0f, gate = 100.0f;
    juce::String why;           // what it is and the real case it follows (the menu's tooltip)
    juce::String group;         // 17-12-2026: the genre presets' family (Urbano, Electrónica), a submenu above their category; empty for the first 200
};

const std::vector<FxPreset>& stepFx();
const std::vector<ArpPreset>& arp();
// By name (the general presets name the patterns they bring): -1 if there is none.
int findStepFx (const juce::String& name);
int findArp (const juce::String& name);
}
