#include "SampleTags.h"
#include "SampleLibrary.h"
#include <set>

namespace Tags
{
namespace
{
struct Info { const char* name; int parent; Category category; const char* words; const char* spanish; };
const Info table[] = {
#include "SampleTags.inc"
};
constexpr int numTags = (int) std::size (table);
static_assert (numTags <= 128, "Tags::Set holds 128");

// Words that a category folder may have besides its tags ("one_shots", "Drum Samples 24bit"): such a folder is read.
const char* neutralWords = "one shots shot samples sample wav wavs audio sounds sound misc various and n of the 24bit 16bit 24 bit "
                           "music construction kits stems stem sets set main full extra bonus collection pack demo";

struct Vocabulary
{
    std::map<juce::String, int> one, spanish;                   // a word: its tag
    std::map<std::pair<juce::String, juce::String>, int> two;   // two words: their tag ("hi hat", "deep house")
    std::set<juce::String> neutral;
    Vocabulary()
    {
        for (int t = 0; t < numTags; ++t)
        {
            const auto add = [&] (const char* list, bool es)
            {
                for (const auto& w : juce::StringArray::fromTokens (juce::String::fromUTF8 (list), " ", ""))
                {
                    const auto parts = juce::StringArray::fromTokens (fold (w).replaceCharacter ('-', '_'), "_", "");
                    if (parts.size() == 2)
                        two.emplace (std::make_pair (parts[0], parts[1]), t);
                    else if (parts.size() == 1)
                        (es ? spanish : one).emplace (parts[0], t);
                }
            };
            add (table[t].words, false);
            add (table[t].spanish, true);
        }
        for (const auto& w : juce::StringArray::fromTokens (neutralWords, " ", ""))
            neutral.insert (w);
    }
    int word (const juce::String& w, bool alsoSpanish) const
    {
        if (auto it = one.find (w); it != one.end()) return it->second;
        if (alsoSpanish)
            if (auto it = spanish.find (w); it != spanish.end()) return it->second;
        return -1;
    }
    int pair (const juce::String& a, const juce::String& b) const
    {
        auto it = two.find ({ a, b });
        return it != two.end() ? it->second : -1;
    }
};
const Vocabulary& vocabulary()
{
    static const Vocabulary v;
    return v;
}

// The tags a list of words says: whole words, two-word phrases, and a word made of two known ones ("voxchop").
Set read (const juce::StringArray& w, bool* allKnown = nullptr)
{
    const auto& v = vocabulary();
    Set s;
    bool known = true;
    for (int i = 0; i < w.size(); ++i)
    {
        if (i + 1 < w.size())
            if (const int t = v.pair (w[i], w[i + 1]); t >= 0)
            {
                s.set ((size_t) t);
                ++i;
                continue;
            }
        if (const int t = v.word (w[i], false); t >= 0)
        {
            s.set ((size_t) t);
            continue;
        }
        bool found = false;
        const auto& x = w[i];
        for (int k = 3; k <= x.length() - 3 && ! found; ++k)
        {
            const auto a = x.substring (0, k), b = x.substring (k);
            const int ta = v.word (a, false), tb = v.word (b, false);
            if (ta >= 0 && (tb >= 0 || v.neutral.count (b) > 0)) { s.set ((size_t) ta); found = true; }
            if (tb >= 0 && (ta >= 0 || v.neutral.count (a) > 0)) { s.set ((size_t) tb); found = true; }
        }
        if (! found && v.neutral.count (x) == 0 && ! x.containsOnly ("0123456789"))
            known = false;
    }
    if (allKnown != nullptr)
        *allKnown = known;
    return s;
}
}

int count() noexcept { return numTags; }
const char* name (int t) noexcept { return t >= 0 && t < numTags ? table[t].name : ""; }
Category categoryOf (int t) noexcept { return t >= 0 && t < numTags ? table[t].category : Instrument; }
int parentOf (int t) noexcept { return t >= 0 && t < numTags ? table[t].parent : -1; }
const char* categoryName (Category c) noexcept
{
    static const char* names[] = { "Instrumento", "Tipo", "Género", "Carácter" };
    return c >= 0 && c < NumCategories ? names[c] : "";
}
int find (const juce::String& n) noexcept
{
    for (int t = 0; t < numTags; ++t)
        if (n == table[t].name)
            return t;
    return -1;
}

juce::String fold (const juce::String& text)
{
    juce::String out;
    for (auto c : text.toLowerCase())
    {
        switch (c)
        {
            case 0xe1: case 0xe0: case 0xe4: case 0xe2: c = 'a'; break;
            case 0xe9: case 0xe8: case 0xeb: case 0xea: c = 'e'; break;
            case 0xed: case 0xec: case 0xef: case 0xee: c = 'i'; break;
            case 0xf3: case 0xf2: case 0xf6: case 0xf4: c = 'o'; break;
            case 0xfa: case 0xf9: case 0xfc: case 0xfb: c = 'u'; break;
            case 0xf1: c = 'n'; break;
            case 0xe7: c = 'c'; break;
            default: break;
        }
        out += c;
    }
    return out;
}

juce::StringArray words (const juce::String& text)
{
    juce::StringArray out;
    juce::String current;
    juce::juce_wchar prev = 0;
    const auto flush = [&] { if (current.isNotEmpty()) out.add (fold (current)); current.clear(); };
    const auto chars = text.replace ("&", " and ");
    for (auto p = chars.getCharPointer(); ! p.isEmpty(); ++p)
    {
        const auto c = *p;
        const auto next = *(p + 1);
        if (! juce::CharacterFunctions::isLetterOrDigit (c) && c != '#')
        {
            flush();
            prev = 0;
            continue;
        }
        if (prev != 0)
        {
            const bool lowerToUpper = juce::CharacterFunctions::isLowerCase (prev) && juce::CharacterFunctions::isUpperCase (c);
            const bool acronymEnd = juce::CharacterFunctions::isUpperCase (prev) && juce::CharacterFunctions::isUpperCase (c)
                                 && next != 0 && juce::CharacterFunctions::isLowerCase (next);
            const bool digitEdge = juce::CharacterFunctions::isDigit (prev) != juce::CharacterFunctions::isDigit (c) && c != '#' && prev != '#';
            if (lowerToUpper || acronymEnd || digitEdge)
                flush();
        }
        current += c;
        prev = c;
    }
    flush();
    return out;
}

Set withFamilies (Set s)
{
    for (int t = 0; t < numTags; ++t)
        if (s.test ((size_t) t))
            for (int p = table[t].parent; p >= 0; p = table[p].parent)
                s.set ((size_t) p);
    return s;
}

Set ofName (const juce::String& fileName)
{
    return read (words (fileName));
}

Set ofFolder (const juce::String& folder, bool nameHasInstrument)
{
    Set s;
    for (const auto& segment : juce::StringArray::fromTokens (folder, "/\\", ""))
    {
        bool allKnown = false;
        const auto t = read (words (segment), &allKnown);
        if (! allKnown)
            continue;       // a pack's or a person's name: says nothing for sure
        for (int k = 0; k < numTags; ++k)
            if (t.test ((size_t) k) && table[k].category != Character && ! (table[k].category == Instrument && nameHasInstrument))
                s.set ((size_t) k);
    }
    return s;
}

Set automatic (const Catalog::Entry& e)
{
    auto s = ofName (e.name);
    bool instrument = false;
    for (int t = 0; t < numTags; ++t)
        instrument = instrument || (s.test ((size_t) t) && table[t].category == Instrument);
    s |= ofFolder (e.folder, instrument);
    // one-shot or loop from the file's own flag or its analysis when the name and folders say neither
    static const int oneShot = find ("one-shot"), loop = find ("loop");
    if (! s.test ((size_t) oneShot) && ! s.test ((size_t) loop))
    {
        if (e.metaOneShot == 1) s.set ((size_t) oneShot);
        else if (e.metaOneShot == 0) s.set ((size_t) loop);
        else if (e.kindFrom == Catalog::From::Metadata || (e.kindFrom == Catalog::From::Analysis && e.kindSure >= 0.8f))
        {
            if (e.kind == Catalog::OneShot) s.set ((size_t) oneShot);
            if (e.kind == Catalog::Loop) s.set ((size_t) loop);
        }
    }
    return withFamilies (s);
}

int familyOf (const Set& s) noexcept
{
    // the most specific first: a piano is a piano before it is keys
    static const std::pair<const char*, int> order[] = {
        { "808", Catalog::Bass }, { "bass", Catalog::Bass },     // a bass guitar ("bassgtr") is a bass
        { "piano", Catalog::Piano }, { "organ", Catalog::Keys }, { "keys", Catalog::Keys }, { "guitar", Catalog::Guitar },
        { "shaker", Catalog::Percussion }, { "percussion", Catalog::Percussion },
        { "drums", Catalog::Drums }, { "strings", Catalog::Strings }, { "pad", Catalog::Pad }, { "synth", Catalog::Synth },
        { "vocals", Catalog::Vocals }, { "brass", Catalog::Winds }, { "woodwind", Catalog::Winds }, { "bells", Catalog::Bells },
        { "fx", Catalog::Fx } };
    static std::vector<std::pair<int, int>> resolved;
    static const bool once = [] { for (const auto& [n, f] : order) resolved.push_back ({ find (n), f }); return true; }();
    juce::ignoreUnused (once);
    for (const auto& [t, f] : resolved)
        if (t >= 0 && s.test ((size_t) t))
            return f;
    return -1;
}

juce::String text (const Set& s)
{
    juce::StringArray out;
    for (int c = 0; c < NumCategories; ++c)
        for (int t = 0; t < numTags; ++t)
            if (s.test ((size_t) t) && table[t].category == c)
                out.add (juce::String::fromUTF8 (table[t].name));
    return out.joinIntoString (", ");
}

Query parse (const juce::String& text)
{
    Query q;
    const auto& v = vocabulary();
    const auto w = words (text);
    for (int i = 0; i < w.size(); ++i)
    {
        if (i + 1 < w.size())
            if (const int t = v.pair (w[i], w[i + 1]); t >= 0)
            {
                q.tags.push_back (t);
                ++i;
                continue;
            }
        if (const int t = v.word (w[i], true); t >= 0)
            q.tags.push_back (t);
        else
            q.words.add (w[i]);
    }
    return q;
}

int score (const Query& q, const Catalog::Entry& e, const Set& tags)
{
    int total = 1;
    for (const int t : q.tags)
    {
        if (! tags.test ((size_t) t))
            return 0;
        total += 2;
    }
    if (q.words.isEmpty())
        return total;
    const auto inName = words (e.name);
    const auto inFolders = words (e.folder);
    const auto has = [] (const juce::StringArray& list, const juce::String& w)
    {
        for (const auto& x : list)
            if (x == w || (w.length() >= 4 && x.startsWith (w)))
                return true;
        return false;
    };
    for (const auto& w : q.words)
    {
        if (has (inName, w)) total += 2;
        else if (has (inFolders, w)) total += 1;
        else return 0;
    }
    return total;
}

//==============================================================================
UserTags::UserTags()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Reanima";
    o.folderName = "BlackPanda/Reanima";
    o.filenameSuffix = ".settings";
    file = o.getDefaultFile().getParentDirectory().getChildFile ("Etiquetas.xml");
    load();
}

void UserTags::setFileForTests (const juce::File& f)
{
    const juce::ScopedLock sl (lock);
    file = f;
    byKey.clear();
    load();
}

juce::String UserTags::keyOf (const Catalog::Entry& e) const
{
    return e.print != 0 ? "print:" + juce::String::toHexString ((juce::int64) e.print) : "path:" + e.path;
}

void UserTags::change (const std::function<void()>& make)
{
    juce::InterProcessLock others ("ReanimaEtiquetas");
    const bool alone = others.enter (2000);
    load();
    make();
    ++changes;
    save();
    if (alone)
        others.exit();
}

void UserTags::load()
{
    if (auto xml = juce::XmlDocument::parse (file))
    {
        byKey.clear();
        for (auto* f : xml->getChildIterator())
        {
            Change c;
            for (const auto& n : juce::StringArray::fromTokens (f->getStringAttribute ("add"), ",", ""))
                if (const int t = find (n.trim()); t >= 0) c.add.set ((size_t) t);
            for (const auto& n : juce::StringArray::fromTokens (f->getStringAttribute ("remove"), ",", ""))
                if (const int t = find (n.trim()); t >= 0) c.remove.set ((size_t) t);
            byKey[f->getStringAttribute ("key")] = c;
        }
    }
    else if (file.getSize() > 0)        // it cannot be read: put aside, never written over
        file.moveFileTo (file.getNonexistentSibling());
}

void UserTags::save() const
{
    juce::XmlElement root ("ETIQUETAS");
    root.setAttribute ("version", 1);
    for (const auto& [key, c] : byKey)
    {
        auto* f = root.createNewChildElement ("FILE");
        f->setAttribute ("key", key);
        juce::StringArray add, remove;
        for (int t = 0; t < numTags; ++t)
        {
            if (c.add.test ((size_t) t)) add.add (juce::String::fromUTF8 (table[t].name));
            if (c.remove.test ((size_t) t)) remove.add (juce::String::fromUTF8 (table[t].name));
        }
        f->setAttribute ("add", add.joinIntoString (","));
        f->setAttribute ("remove", remove.joinIntoString (","));
    }
    file.getParentDirectory().createDirectory();
    juce::TemporaryFile temp (file);
    if (root.writeTo (temp.getFile()))
        temp.overwriteTargetFileWithTemporary();
}

Set UserTags::apply (const Catalog::Entry& e, Set s) const
{
    const juce::ScopedLock sl (lock);
    if (auto it = byKey.find (keyOf (e)); it != byKey.end())
        s = (s & ~it->second.remove) | it->second.add;
    return s;
}

void UserTags::set (const Catalog::Entry& e, int tag, bool on, const Set& automaticTags)
{
    if (tag < 0 || tag >= numTags)
        return;
    const juce::ScopedLock sl (lock);
    change ([&]
    {
        auto& c = byKey[keyOf (e)];
        c.add.reset ((size_t) tag);
        c.remove.reset ((size_t) tag);
        if (on && ! automaticTags.test ((size_t) tag)) c.add.set ((size_t) tag);
        if (! on && automaticTags.test ((size_t) tag)) c.remove.set ((size_t) tag);
        if (c.add.none() && c.remove.none())
            byKey.erase (keyOf (e));
    });
}

void UserTags::reset (const Catalog::Entry& e)
{
    const juce::ScopedLock sl (lock);
    if (byKey.count (keyOf (e)) > 0)
        change ([&] { byKey.erase (keyOf (e)); });
}

bool UserTags::edited (const Catalog::Entry& e) const
{
    const juce::ScopedLock sl (lock);
    return byKey.count (keyOf (e)) > 0;
}

Set UserTags::added (const Catalog::Entry& e) const
{
    const juce::ScopedLock sl (lock);
    auto it = byKey.find (keyOf (e));
    return it != byKey.end() ? it->second.add : Set();
}
}
