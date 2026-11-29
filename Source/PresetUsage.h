#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <functional>

// ♥ FAVS and the uses of the presets (29-11-2026): preferences of this computer, kept in the editor's settings file
// under one key. A real limit: at most 20 favourites and at most 20 candidates (presets used but not yet favourites),
// 40 records in all, never more; nothing else is kept.
//
//  - Every preset chosen counts one use. A preset not yet recorded enters the candidates with one use; with the
//    candidates full, the one with fewest uses leaves (on a tie, the one used longest ago).
//  - With automatic marking on, a candidate becomes a favourite at its 5th use (unless taken out by hand). With FAVS
//    full, it takes the place of the automatic favourite with fewest uses, only when it has more uses than that one;
//    the one that leaves goes back to the candidates with its uses. Those marked by hand never leave by themselves.
//  - The heart marks by hand. With FAVS full, the automatic favourite with fewest uses makes room; when all 20 are
//    marked by hand there is no room and nothing changes (the list says so).
//  - Taking a heart out by hand keeps the preset among the candidates as "taken out": automatic marking leaves it be.
//  - Order: most uses first; on a tie, the one used last.
//  - A user preset is also known by a print of its file (its bytes hashed): renamed in the Explorer, it keeps its uses and its
//    place (tidy). One whose name and print are gone (deleted, or a factory preset that no longer exists) is forgotten.
class PresetUsage
{
public:
    static constexpr int maxFavourites = 20, maxCandidates = 20, autoUses = 5;
    static constexpr const char* key = "presetUsage";

    struct Entry
    {
        juce::String name, print;       // print: of the user's preset file; empty for a factory preset
        int uses = 0;
        juce::int64 last = 0;           // when used last, in the order of uses (a counter, not a date)
        bool favourite = false, byHand = false, takenOut = false;
    };

    // Reads the records (taking over the lists of earlier versions the first time, see migrate).
    explicit PresetUsage (juce::PropertiesFile& settings);
    // Writes them back (and to disk).
    void save();

    // The favourites in their order.
    juce::StringArray favourites() const;
    const std::vector<Entry>& entries() const noexcept { return list; }

    void countUse (const juce::String& name, const juce::String& print, bool autoMark);
    // False when there was no room: FAVS full with 20 marked by hand.
    bool setFavourite (const juce::String& name, bool on);
    void forget (const juce::String& name);

    // Keeps only the presets that exist. `exists` says whether a name is a preset now; `unclaimed` are the user's
    // presets with no record, and `printOf` the print of one of them (asked only when a record went missing).
    // True when anything changed.
    bool tidy (const std::function<bool (const juce::String&)>& exists, const juce::StringArray& unclaimed,
               const std::function<juce::String (const juce::String&)>& printOf);

    // The print of a preset file (empty when it cannot be read).
    static juce::String printOfFile (const juce::File& file);

private:
    void load();
    void migrate();
    void enforce();                          // the limits, whatever was read
    Entry* find (const juce::String& name);
    int count (bool favourites) const;
    // The weakest record: fewest uses, then used longest ago. Of the candidates, or of the automatic favourites.
    int weakestCandidate (int except = -1) const;
    int weakestAutomatic() const;
    void makeRoomForCandidate (int except = -1);

    juce::PropertiesFile& settings;
    std::vector<Entry> list;
    juce::int64 clock = 0;
};
