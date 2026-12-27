#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <bitset>
#include <functional>
#include <map>
#include <vector>

namespace Catalog { struct Entry; }

// The browser's tags (13-12-2026), in English as Splice has them, searched in English and Spanish ("bajo" finds
// "bass"). A file gets a tag only when it is sure: a whole word of its name ("kick", "snr", "VoxChop" read as "vox chop"),
// a folder that is nothing but a category ("Kicks", "drum_loops", "one_shots/snares" - never a pack's name, so a
// "Bass House" pack does not make every one of its files a bass), or what the catalogue knows for sure (one-shot or
// loop from the file's own flag or its analysis). A tag brings its family ("kick" is drums). When in doubt there is
// none: the user adds or takes away any with a right click, kept in Reanima only (the files are never touched).
namespace Tags
{
enum Category { Instrument, Type, Genre, Character, NumCategories };
using Set = std::bitset<128>;

int count() noexcept;
const char* name (int tag) noexcept;            // "kick", "deep house", "one-shot"
Category categoryOf (int tag) noexcept;
int parentOf (int tag) noexcept;                // -1: none
const char* categoryName (Category c) noexcept; // "Instrumento", "Tipo", "Género", "Carácter"
int find (const juce::String& englishName) noexcept;

// The words of a text as the tags read them: lower case, no accents, split at anything that is not a letter or a
// digit, at a capital inside a word ("KlessPad"), and between letters and digits ("drm124").
juce::StringArray words (const juce::String& text);
juce::String fold (const juce::String& text);  // lower case, no accents

Set ofName (const juce::String& fileName);
Set ofFolder (const juce::String& folder, bool nameHasInstrument);
// Every automatic tag of an entry (name, category folders, what the catalogue is sure of, families).
Set automatic (const Catalog::Entry& e);
Set withFamilies (Set s);
// The browser's families (Catalog::Instrument) a set of tags says (-1: none).
int familyOf (const Set& s) noexcept;
juce::String text (const Set& s);               // "drums, kick, one-shot"

// A search: each word or two-word phrase that is a tag (in either language) asks for that tag; any other word must be
// a word of the name or of the folders (whole, or the start of one when it has four letters or more).
struct Query
{
    std::vector<int> tags;
    juce::StringArray words;
    bool empty() const noexcept { return tags.empty() && words.isEmpty(); }
};
Query parse (const juce::String& text);
// 0: it does not match; more is better (a word in the name counts more than in a folder).
int score (const Query& q, const Catalog::Entry& e, const Set& tags);

// The user's corrections, kept in Reanima's folder (Etiquetas.xml), found by the file's audio print (it follows the
// file when it is moved or renamed) or its path. Message thread and catalogue thread: locked.
class UserTags
{
public:
    UserTags();
    Set apply (const Catalog::Entry& e, Set automaticTags) const;
    void set (const Catalog::Entry& e, int tag, bool on, const Set& automaticTags);
    void reset (const Catalog::Entry& e);
    bool edited (const Catalog::Entry& e) const;
    Set added (const Catalog::Entry& e) const;
    void setFileForTests (const juce::File& f);
    int version() const noexcept { return changes; }

private:
    struct Change { Set add, remove; };
    juce::String keyOf (const Catalog::Entry& e) const;
    // The file is every Reanima's on this computer: a change is made on what it says now, with nobody else writing (EXP-08,
    // 27-12-2026: each program wrote the whole file from what it had read when it started, and the others' corrections were lost)
    void change (const std::function<void()>& make);
    void load();
    void save() const;
    juce::File file;
    std::map<juce::String, Change> byKey;
    juce::CriticalSection lock;
    int changes = 0;
};
}
