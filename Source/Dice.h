#pragma once

#include "FactoryPresets.h"
#include "StepFx.h"
#include "StepSeq.h"
#include <juce_core/juce_core.h>
#include <atomic>

// The dice (07-12-2026): the general one beside the presets, and one on each of FX, ARP · SEQ and STEP FX.
// Each die deals from a deck: a catalogue of rolls (1000 for the general die, 500 for each tab's), every roll unlike
// every other one in at least three of its choices (the effects, the engine, the rhythm, the lanes... not a value or
// two), drawn in an order shuffled anew each cycle, so none comes twice before all have come out. Where each cycle is
// is kept on this computer (Reanima.dados, beside Reanima's settings), so closing Reanima, opening it again or another
// instance of it goes on where it was. A roll is a seed: the same seed always gives the same roll.
// The rolls are built by recipes (a trance gate, a dub echo, an acid line, a parallel distortion...), each with its
// own choices and ranges, so that what comes out is musical, safe in level, phase and width, and varied.
namespace Dice
{
enum Kind { Global, Effects, ArpSeq, Steps, numKinds };
// 13-12-2026: the general die has a risk beside it (Suave, Musical, Salvaje) and a deck for each: Musical is the deck
// it always had (Global), so its cycle goes on where it was. The decks are numbered after the dice.
enum Risk { RiskSoft, RiskMusical, RiskWild, numRisks };
enum Deck { DeckSoft = numKinds, DeckWild, numDecks };
int globalDeck (int risk) noexcept;                     // the deck of the general die for a risk
int riskOf (int deck) noexcept;                         // a general deck's risk; -1 for the other dice
inline bool isGlobalDeck (int deck) noexcept { return deck == Global || deck == DeckSoft || deck == DeckWild; }
const char* riskName (int risk) noexcept;               // «Suave», «Musical», «Salvaje»
int cycleLength (int kind) noexcept;                    // 1000 (each general deck), 500, 500, 500
const char* kindName (int kind) noexcept;               // for the store and the tests

// A roll's choices, in fields: two rolls of a deck differ in at least minDifference (kind) of them.
using Signature = std::vector<int>;
int minDifference (int kind) noexcept;

// What the general die aims at leans the module rolls it makes (a bass gets a bassline, a pad a slow sweep...).
enum Flavour { AnyFlavour, Soft, Rhythmic, Bass, Lead, Ambient, Lofi, Percussive, numFlavours };

// FX: effects in any chain (Main, Bus 1, Bus 2) and the rack's own settings (sends, levels).
struct FxRoll
{
    std::vector<Factory::FxSetting> fx;
    std::vector<Factory::Setting> values;
};
// ARP · SEQ: how it plays (Modo, Estilo, Dirección, Ritmo, Octavas, Swing, Gate; on) and its pattern.
struct ArpRoll
{
    std::vector<Factory::Setting> values;
    StepSeq::Pattern pattern;
};

// The recipes. maxMain: effects in Main at most (the general die keeps it lighter).
FxRoll makeFx (juce::Random& rng, int flavour = AnyFlavour, Signature* sig = nullptr, int maxMain = 4);
ArpRoll makeArp (juce::Random& rng, int flavour = AnyFlavour, Signature* sig = nullptr);
StepFx::Pattern makeStepFx (juce::Random& rng, int flavour = AnyFlavour, Signature* sig = nullptr);
// A single lane of STEP FX (its own die and Generar): rhythmic, and shaped for the effect the lane has.
void makeStepFxLane (StepFx::Pattern& p, int lane, juce::Random& rng);
// 16-12-2026: an auto-pan lane (Panorama) in the first free lane, as the dice's own auto-pan recipe draws it; false if
// the pattern pans already or has no free lane. The general dice's stand-in for the matrix's "Pan" there was.
bool addAutoPan (StepFx::Pattern& p, juce::Random& rng);

// The deck. The roll of catalogue entry i is made from seedOf (kind, catalogue (kind)[i]).
juce::int64 seedOf (int kind, int index) noexcept;
const std::vector<int>& catalogue (int kind);
// The first time, the deck takes a while to make (seconds, the general one): made ahead on some thread. cancel set: it
// gives up (false), and is made the next time it is asked for.
bool prepare (int kind, const std::atomic<bool>& cancel);
Signature signatureOf (int kind, int index);
Signature signatureOfSeed (int kind, juce::int64 seed);
// What a roll is, in words ("Bajo · C Resíntesis · ARP Acid · STEP FX Bombeo · FX Calidez"), for the listening notes.
juce::String describe (int kind, juce::int64 seed);

struct Draw
{
    juce::int64 seed = 0;
    int number = 0, total = 0;          // the roll's place in this cycle (1..total)
    int cycle = 1;
};
Draw draw (int kind);                   // the next roll of the cycle; the cycle saved at once
// Rolls dealt in this cycle so far, and how many it has.
std::pair<int, int> progress (int kind);
// Tests: the store somewhere else than the user's (an empty file: the user's again).
void setStoreFile (const juce::File& f);
juce::File storeFile();
juce::File defaultStoreFolder();        // Reanima's own folder of this computer
} // namespace Dice
