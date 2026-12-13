#pragma once

#include "Params.h"
#include <utility>
#include <vector>

// The presets that come with Reanima. They are templates: they set up the engine, envelope,
// timbre, filter and effects, and keep the sample that is loaded, so each works on any sound.
// Their levels are matched (research/presets/auditar_presets.py: about -24.5 LUFS on eight samples of
// different families, never above -1.5 dBTP), so changing preset does not change the loudness.
namespace Factory
{
struct Setting { int param; float value; };

// An effect in a given slot (Main 0-5, Bus 1 from slot 6, Bus 2 from slot 10), with its own settings: the
// index of each control in the effect and its value in that control's units (see Fx::spec).
struct FxSetting
{
    int slot, type;
    float mix;
    std::vector<std::pair<int, float>> params;
};
constexpr int main1 = 0, bus1 = P::fxMainSlots, bus2 = P::fxMainSlots + P::fxBusSlots;

struct Preset
{
    const char* name;
    const char* category;                           // how the browser groups them
    const char* why;                                // what it is, shown as its description
    const char* use;                                // what it is good for
    std::vector<Setting> values;                    // parameter and value, in the units of its knob
    std::vector<std::pair<int, float>> effects;     // effect type and mix, in chain order (Main)
    std::vector<FxSetting> fx {};                   // effects set in detail, in any chain
    const char* arp = nullptr;                      // an ARP · SEQ preset by name (PatternPresets), turned on with it
    const char* stepFx = nullptr;                   // a STEP FX preset by name, turned on with it
    // 13-12-2026 (FactoryCatalog.inc): tags, "|" between them, in Spanish as the menu shows them: genres, character,
    // engine and modules. archived: kept for the projects and favourites that use it, shown only under «Archivo».
    const char* genres = "";
    const char* character = "";
    const char* modules = "";
    bool archived = false;
    const char* family = "";                        // its category of the twelve, archived or not
    const char* origin = "";                        // the category it was written under (before 13-12-2026: one of 25)
};

const std::vector<Preset>& presets();
const std::vector<const char*>& categories();      // in the order the browser shows them (Inicio first, Archivo last)
constexpr const char* archiveCategory = "Archivo";
// Every tag of one kind in use by presets not archived (0 genres, 1 character, 2 engine and modules), sorted.
enum TagKind { TagGenre, TagCharacter, TagModule, numTagKinds };
const std::vector<juce::String>& tags (int kind);
bool hasTag (const Preset& p, int kind, const juce::String& tag);
// The presets in the order the menu shows them (category by category, as categories() lists them): the order the
// arrows walk (07-12-2026; they used to walk the list as written, which jumps between categories).
const std::vector<int>& menuOrder();
} // namespace Factory
