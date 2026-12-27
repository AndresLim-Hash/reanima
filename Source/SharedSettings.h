#pragma once

#include <juce_data_structures/juce_data_structures.h>

// The settings of this computer (favourites, the keyboard's calibration, the window's size...), one file for every program with
// Reanima open. Each program read it once, when it started, and wrote the whole of it from what it remembered: the last one to save
// took the others' changes back (UI-03, 27-12-2026). Now each change is put on top of what the file says at that moment, with
// nobody else writing, and what the others have written is taken before it is read.
class SharedSettings final : public juce::PropertiesFile
{
public:
    explicit SharedSettings (const Options& o) : juce::PropertiesFile (o), options (o) { settle(); }

    // What another program has written since, taken in.
    void refresh()
    {
        if (const auto f = getFile(); f.getLastModificationTime() != seen || f.getSize() != seenSize)
        {
            take();
            settle();
        }
    }

private:
    void propertyChanged() override
    {
        if (taking)
            return;
        juce::InterProcessLock others ("ReanimaAjustes");
        const bool alone = others.enter (500);
        take();
        juce::PropertiesFile::propertyChanged();
        saveIfNeeded();
        settle();
        if (alone)
            others.exit();
    }

    // What this program has not changed itself since it last read or wrote goes to what the file says.
    void take()
    {
        const juce::ScopedValueSetter<bool> set (taking, true);
        juce::PropertiesFile disk (options);
        if (! disk.isValidFile())
            return;
        const juce::StringPairArray mine (getAllProperties());
        const auto& theirs = disk.getAllProperties();
        for (const auto& key : theirs.getAllKeys())
            if (mine[key] == known[key] && mine[key] != theirs[key])
                setValue (key, theirs[key]);
        for (const auto& key : known.getAllKeys())
            if (! theirs.containsKey (key) && mine.containsKey (key) && mine[key] == known[key])
                removeValue (key);
    }

    void settle()
    {
        known = getAllProperties();
        seen = getFile().getLastModificationTime();
        seenSize = getFile().getSize();
    }

    const Options options;
    juce::StringPairArray known;
    juce::Time seen;
    juce::int64 seenSize = 0;
    bool taking = false;
};
