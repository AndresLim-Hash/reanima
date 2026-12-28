#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>

// Files written whole or not at all (EST-17, 28-12-2026). With the disk full, Linux and macOS may write a part of what is asked and call it no
// error, and JUCE's replaceWithText/replaceWithData do not look at errors on any system: a cut file took the place of the good one. Here
// what is on the disk is measured once the file is closed.
namespace wholefile
{
// What a Stream wrote, to be asked once it is closed (before, Windows may still say the size it had).
struct Written
{
    bool ok = false;
    juce::int64 bytes = 0;
    bool all (const juce::File& f) const { return ok && f.getSize() >= bytes; }
};

struct Stream final : juce::FileOutputStream
{
    Stream (const juce::File& f, Written& w) : juce::FileOutputStream (f), written (w) { written = {}; }
    ~Stream() override
    {
        flush();
        written.ok = openedOk() && getStatus().wasOk() && ! refused;
        written.bytes = furthest;
    }
    bool write (const void* data, size_t bytes) override
    {
        const auto end = getPosition() + (juce::int64) bytes;
        const bool ok = juce::FileOutputStream::write (data, bytes);
        furthest = std::max (furthest, end);
        refused = refused || ! ok;
        return ok;
    }
    bool writeRepeatedByte (juce::uint8 byte, size_t times) override
    {
        const auto end = getPosition() + (juce::int64) times;
        const bool ok = juce::FileOutputStream::writeRepeatedByte (byte, times);
        furthest = std::max (furthest, end);
        refused = refused || ! ok;
        return ok;
    }

private:
    Written& written;
    bool refused = false;
    juce::int64 furthest = 0;
};

// The bytes, written apart and put in the place of `target` only if they are all there; false: what was there stays.
inline bool replace (const juce::File& target, const void* data, size_t bytes)
{
    const juce::TemporaryFile temporary (target);
    Written written;
    {
        Stream out (temporary.getFile(), written);
        if (out.openedOk() && bytes > 0)
            out.write (data, bytes);
    }
    return written.all (temporary.getFile()) && temporary.overwriteTargetFileWithTemporary();
}
inline bool replace (const juce::File& target, const juce::MemoryOutputStream& m) { return replace (target, m.getData(), m.getDataSize()); }
inline bool replace (const juce::File& target, const juce::XmlElement& xml)
{
    juce::MemoryOutputStream m;
    xml.writeTo (m);
    return replace (target, m);
}
// As juce::File::replaceWithText writes it
inline bool replace (const juce::File& target, const juce::String& text)
{
    juce::MemoryOutputStream m;
    m.writeText (text, false, false, "\r\n");
    return replace (target, m);
}
}
