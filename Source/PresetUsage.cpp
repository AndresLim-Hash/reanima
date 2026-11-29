#include "PresetUsage.h"

PresetUsage::PresetUsage (juce::PropertiesFile& s) : settings (s)
{
    if (settings.containsKey (key))
        load();
    else
        migrate();
    enforce();
}

void PresetUsage::load()
{
    list.clear();
    const auto xml = juce::parseXML (settings.getValue (key));
    if (xml == nullptr)
        return;
    clock = (juce::int64) xml->getStringAttribute ("clock").getLargeIntValue();
    for (auto* e : xml->getChildWithTagNameIterator ("p"))
    {
        Entry r;
        r.name = e->getStringAttribute ("n");
        r.print = e->getStringAttribute ("f");
        r.uses = std::max (0, e->getIntAttribute ("u"));
        r.last = (juce::int64) e->getStringAttribute ("t").getLargeIntValue();
        r.favourite = e->getBoolAttribute ("fav");
        r.byHand = r.favourite && e->getBoolAttribute ("hand");
        r.takenOut = ! r.favourite && e->getBoolAttribute ("out");
        if (r.name.isNotEmpty() && find (r.name) == nullptr)
            list.push_back (r);
        clock = std::max (clock, r.last);
    }
}

// Versions up to 2.0.0 kept the favourites and the names taken out by hand as two lists without a limit, and a
// count of uses for every preset ever chosen ("uses_" and the hash of its name). The favourites and those taken
// out come over with their uses (a favourite with fewer than 5 uses was marked by hand); the other counts, whose
// names cannot be told from their hash, are dropped. The old keys go.
void PresetUsage::migrate()
{
    list.clear();
    const auto usesOf = [this] (const juce::String& name)
    {
        return settings.getIntValue ("uses_" + juce::String::toHexString (name.hashCode64()), 0);
    };
    auto favs = juce::StringArray::fromLines (settings.getValue ("favourites"));
    auto dismissed = juce::StringArray::fromLines (settings.getValue ("favouritesDismissed"));
    favs.removeEmptyStrings();
    dismissed.removeEmptyStrings();
    for (const auto& name : favs)
        if (find (name) == nullptr)
        {
            Entry r;
            r.name = name;
            r.uses = usesOf (name);
            r.favourite = true;
            r.byHand = r.uses < autoUses;
            r.last = ++clock;
            list.push_back (r);
        }
    for (const auto& name : dismissed)
        if (find (name) == nullptr)
        {
            Entry r;
            r.name = name;
            r.uses = usesOf (name);
            r.takenOut = true;
            r.last = ++clock;
            list.push_back (r);
        }

    bool old = favs.size() + dismissed.size() > 0;
    const auto keys = settings.getAllProperties().getAllKeys();
    for (const auto& k : keys)
        if (k.startsWith ("uses_") || k == "favourites" || k == "favouritesDismissed")
        {
            settings.removeValue (k);
            old = true;
        }
    if (old)
    {
        enforce();
        save();
    }
}

void PresetUsage::enforce()
{
    // Favourites over the limit: those marked by hand first, then by uses; the rest become candidates.
    auto order = [] (const Entry& a, const Entry& b)
    {
        if (a.byHand != b.byHand) return a.byHand;
        if (a.uses != b.uses) return a.uses > b.uses;
        return a.last > b.last;
    };
    std::stable_sort (list.begin(), list.end(), [&order] (const Entry& a, const Entry& b)
    {
        if (a.favourite != b.favourite) return a.favourite;
        return order (a, b);
    });
    int favs = 0;
    for (auto& r : list)
        if (r.favourite && ++favs > maxFavourites)
            r.favourite = r.byHand = false;
    while (count (false) > maxCandidates)
        list.erase (list.begin() + weakestCandidate());
}

void PresetUsage::save()
{
    juce::XmlElement xml ("usage");
    xml.setAttribute ("clock", juce::String (clock));
    for (const auto& r : list)
    {
        auto* e = xml.createNewChildElement ("p");
        e->setAttribute ("n", r.name);
        if (r.print.isNotEmpty())
            e->setAttribute ("f", r.print);
        e->setAttribute ("u", r.uses);
        e->setAttribute ("t", juce::String (r.last));
        if (r.favourite)
            e->setAttribute ("fav", 1);
        if (r.byHand)
            e->setAttribute ("hand", 1);
        if (r.takenOut)
            e->setAttribute ("out", 1);
    }
    settings.setValue (key, xml.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()));
    settings.saveIfNeeded();
}

juce::StringArray PresetUsage::favourites() const
{
    std::vector<const Entry*> favs;
    for (const auto& r : list)
        if (r.favourite)
            favs.push_back (&r);
    std::stable_sort (favs.begin(), favs.end(), [] (const Entry* a, const Entry* b)
    {
        if (a->uses != b->uses) return a->uses > b->uses;
        return a->last > b->last;
    });
    juce::StringArray names;
    for (const auto* r : favs)
        names.add (r->name);
    return names;
}

PresetUsage::Entry* PresetUsage::find (const juce::String& name)
{
    for (auto& r : list)
        if (r.name == name)
            return &r;
    return nullptr;
}

int PresetUsage::count (bool favourites) const
{
    int n = 0;
    for (const auto& r : list)
        n += r.favourite == favourites ? 1 : 0;
    return n;
}

namespace
{
bool weaker (const PresetUsage::Entry& a, const PresetUsage::Entry& b)
{
    return a.uses != b.uses ? a.uses < b.uses : a.last < b.last;
}
}

int PresetUsage::weakestCandidate (int except) const
{
    int found = -1;
    for (int i = 0; i < (int) list.size(); ++i)
        if (i != except && ! list[(size_t) i].favourite && (found < 0 || weaker (list[(size_t) i], list[(size_t) found])))
            found = i;
    return found;
}

int PresetUsage::weakestAutomatic() const
{
    int found = -1;
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].favourite && ! list[(size_t) i].byHand && (found < 0 || weaker (list[(size_t) i], list[(size_t) found])))
            found = i;
    return found;
}

// While the candidates are over their limit, the weakest leaves (never `except`).
void PresetUsage::makeRoomForCandidate (int except)
{
    while (count (false) > maxCandidates)
    {
        const int weakest = weakestCandidate (except);
        if (weakest < 0)
            return;
        list.erase (list.begin() + weakest);
        if (except > weakest)
            --except;
    }
}

void PresetUsage::countUse (const juce::String& name, const juce::String& print, bool autoMark)
{
    if (name.isEmpty())
        return;
    if (find (name) == nullptr)
    {
        Entry r;
        r.name = name;
        list.push_back (r);
    }
    int index = 0;
    for (; index < (int) list.size(); ++index)
        if (list[(size_t) index].name == name)
            break;
    {
        auto& r = list[(size_t) index];
        ++r.uses;
        r.last = ++clock;
        if (print.isNotEmpty())
            r.print = print;
    }
    makeRoomForCandidate (index);
    for (index = 0; index < (int) list.size(); ++index)
        if (list[(size_t) index].name == name)
            break;

    auto& r = list[(size_t) index];
    if (autoMark && ! r.favourite && ! r.takenOut && r.uses >= autoUses)
    {
        if (count (true) < maxFavourites)
            r.favourite = true;
        else if (const int weakest = weakestAutomatic(); weakest >= 0 && list[(size_t) weakest].uses < r.uses)
        {
            list[(size_t) weakest].favourite = false;      // back to the candidates, with its uses
            r.favourite = true;
        }
    }
    save();
}

bool PresetUsage::setFavourite (const juce::String& name, bool on)
{
    if (name.isEmpty())
        return false;
    auto* r = find (name);
    if (on)
    {
        if (r != nullptr && r->favourite)
        {
            r->byHand = true;
            save();
            return true;
        }
        if (count (true) >= maxFavourites)
        {
            const int weakest = weakestAutomatic();
            if (weakest < 0)
                return false;      // all 20 marked by hand
            list[(size_t) weakest].favourite = false;
        }
        if (r == nullptr)
        {
            Entry fresh;
            fresh.name = name;
            fresh.last = ++clock;
            list.push_back (fresh);
            r = &list.back();
        }
        r->favourite = r->byHand = true;
        r->takenOut = false;
        makeRoomForCandidate();
    }
    else
    {
        if (r == nullptr)
        {
            Entry fresh;
            fresh.name = name;
            fresh.last = ++clock;
            list.push_back (fresh);
            r = &list.back();
        }
        r->favourite = r->byHand = false;
        r->takenOut = true;     // automatic marking leaves it be
        int index = 0;
        for (; index < (int) list.size(); ++index)
            if (list[(size_t) index].name == name)
                break;
        makeRoomForCandidate (index);
    }
    save();
    return true;
}

void PresetUsage::forget (const juce::String& name)
{
    const auto before = list.size();
    list.erase (std::remove_if (list.begin(), list.end(), [&name] (const Entry& r) { return r.name == name; }), list.end());
    if (list.size() != before)
        save();
}

bool PresetUsage::tidy (const std::function<bool (const juce::String&)>& exists, const juce::StringArray& unclaimed,
                        const std::function<juce::String (const juce::String&)>& printOf)
{
    bool changed = false;
    std::vector<std::pair<juce::String, juce::String>> prints;     // of the unclaimed files, read once when needed
    bool printsRead = false;
    for (int i = (int) list.size(); --i >= 0;)
    {
        auto& r = list[(size_t) i];
        if (exists (r.name))
            continue;
        juce::String renamed;
        if (r.print.isNotEmpty())
        {
            if (! printsRead)
            {
                for (const auto& n : unclaimed)
                    prints.push_back ({ n, printOf (n) });
                printsRead = true;
            }
            for (auto& [n, f] : prints)
                if (f.isNotEmpty() && f == r.print && find (n) == nullptr)
                {
                    renamed = n;
                    f.clear();      // one file, one record
                    break;
                }
        }
        if (renamed.isNotEmpty())
            r.name = renamed;
        else
            list.erase (list.begin() + i);
        changed = true;
    }
    if (changed)
        save();
    return changed;
}

juce::String PresetUsage::printOfFile (const juce::File& file)
{
    juce::MemoryBlock bytes;
    if (! file.existsAsFile() || ! file.loadFileAsData (bytes))
        return {};
    // FNV-1a, 64 bits, and the length: the same file under another name has the same print.
    std::uint64_t h = 14695981039346656037ull;
    const auto* b = static_cast<const std::uint8_t*> (bytes.getData());
    for (size_t i = 0; i < bytes.getSize(); ++i)
        h = (h ^ b[i]) * 1099511628211ull;
    return juce::String::toHexString ((juce::int64) h) + "-" + juce::String ((juce::int64) bytes.getSize());
}
