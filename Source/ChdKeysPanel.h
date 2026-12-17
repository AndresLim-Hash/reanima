#pragma once

// CHD's keyboard panel (09-12-2026, the user's design): a keyboard across the bottom of the window, opened and closed
// by a click on the switch of the tab CHD · ARP · SEQ, under everything else (the window grows to hold it; nothing above it moves or shrinks). It shows, live:
//  - Do2 to La#2, CHD's eleven buttons, in violet while they act (as the panel's buttons light); Si2, Hold or Latch;
//  - every note the voices play (after CHD and ARP · SEQ) in orange: full while its key is down, dimmer while the
//    sustain pedal or the sostenuto keeps it, faint for a note of CHD's chord that ARP · SEQ is not playing now;
//  - the keys as they come (the MIDI keyboard, the host, this panel's mouse) with a white outline and a dot;
//  - with CHD on, the keys that do not sound dimmed (black from Do3, everything under Do2); with CHD off every key
//    looks the same (09-12-2026, the user).
// Five octaves are seen (Do1 to Do6 at first); the arrows move them an octave, and an arrow lights when a note sounds
// out of sight on its side. A key goes dark when it is let go (unless the pedal keeps it): never a key left lit.
// The keys can be played with the mouse (as if they came from the MIDI keyboard, CHD's buttons included).
// Nothing here keeps notes of its own: every frame it reads what the processor publishes (ReanimaProcessor::panelKeys)
// and repaints only when something changed.

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "ChordGen.h"
#include "Look.h"

class ChdKeysPanel : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    static constexpr int height = 132;                  // in the design's units (the window grows by this)
    static constexpr int stripHeight = 22, octavesShown = 5;
    static constexpr float dotSize = 9.0f, dotBottom = 4.0f;     // the dot of a key pressed: its size, its gap to the key's foot

    explicit ChdKeysPanel (ReanimaProcessor& p) : proc (p)
    {
        for (auto* b : { &down, &up })
        {
            b->setColour (juce::TextButton::textColourOffId, Theme::text);
            addAndMakeVisible (*b);
        }
        down.setTooltip (P::u8 ("Muestra una octava más grave. Se ilumina si suena una nota a la izquierda, fuera de la vista."));
        up.setTooltip (P::u8 ("Muestra una octava más aguda. Se ilumina si suena una nota a la derecha, fuera de la vista."));
        down.onClick = [this] { shift (-1); };
        up.onClick = [this] { shift (1); };
        setTooltip (P::u8 ("Teclado: tócalo con el ratón como un teclado de sampler. En naranja lo que suena (más tenue si lo sostiene "
                           "el pedal); con borde y punto cian las teclas que llegan (MIDI, el host o el ratón). Con CHD encendido, Do2 a "
                           "La#2 son los botones de acorde (violeta cuando actúan), Si2 cambia Hold/Latch y desde Do3 las teclas "
                           "blancas son los grados de la tonalidad. Se muestra u oculta con el botón del teclado, junto a Deshacer."));
        setComponentID ("chdKeys");
        startTimerHz (30);
    }

    ~ChdKeysPanel() override { letGo(); }

    // The lowest C shown (MIDI note); the tests and the editor may set it.
    int firstKey() const noexcept { return first; }
    void setFirstKey (int key) { first = juce::jlimit (0, lastFirst, key - key % 12); layoutKeys(); repaint(); }
    // For the tests: read the processor now (no timer needed).
    void refreshNow() { timerCallback(); }
    // For the tests: the key under a point of the panel (-1: none).
    int keyAtPoint (juce::Point<float> p) const { return keyAt (p); }
    // For the tests: the panel's mouse.
    void pressKey (int key, int velocity) { proc.playFromPanel (key, velocity); }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (stripHeight);
        down.setBounds (r.removeFromLeft (arrowWidth).reduced (3, 6));
        up.setBounds (r.removeFromRight (arrowWidth).reduced (3, 6));
        keysArea = r.reduced (2, 4).toFloat();
        layoutKeys();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::panel);
        g.fillRect (getLocalBounds());
        g.setColour (Theme::panelEdge);
        g.drawHorizontalLine (0, 0.0f, (float) getWidth());

        paintStrip (g);

        // the arrows: lit when a note sounds out of sight on their side
        const auto arrowGlow = [&g] (juce::Component& b, bool on)
        {
            if (on)
            {
                g.setColour (Theme::accent2.withAlpha (0.55f));
                g.fillRoundedRectangle (b.getBounds().toFloat().expanded (2.0f), 4.0f);
            }
        };
        arrowGlow (down, outBelow);
        arrowGlow (up, outAbove);

        g.setColour (Theme::well);
        g.fillRoundedRectangle (keysArea.expanded (2.0f), 3.0f);
        for (const auto& k : keys)
            if (! k.black)
                paintKey (g, k);
        for (const auto& k : keys)
            if (k.black)
                paintKey (g, k);
    }

    void mouseDown (const juce::MouseEvent& e) override { play (e); }
    void mouseDrag (const juce::MouseEvent& e) override { play (e); }
    void mouseUp (const juce::MouseEvent&) override { letGo(); }

private:
    struct Key { int note; bool black; juce::Rectangle<float> r; };
    static constexpr int arrowWidth = 26;
    static constexpr int lastFirst = 120 - 12 * octavesShown;      // the highest view still ends at or under note 127

    ReanimaProcessor& proc;
    juce::TextButton down { juce::String::charToString (0x25c0) }, up { juce::String::charToString (0x25b6) };
    juce::Rectangle<float> keysArea;
    std::vector<Key> keys;
    int first = 36;                                    // Do1
    ReanimaProcessor::PanelKeys shown;
    bool latch = false, chdOn = false, outBelow = false, outAbove = false;
    int chdOctave = 0;
    juce::String chordName;
    int keyRoot = 0, keyScale = 0, keyTicks = 0;
    int mouseKey = -1;

    static bool isBlack (int n) noexcept { const int c = n % 12; return c == 1 || c == 3 || c == 6 || c == 8 || c == 10; }
    static bool bit (const std::uint64_t (&m)[2], int n) noexcept { return ((m[n / 64] >> (n % 64)) & 1u) != 0; }
    int lastKey() const noexcept { return first + 12 * octavesShown; }      // the view ends on a C

    void shift (int octaves) { setFirstKey (first + 12 * octaves); }

    void layoutKeys()
    {
        keys.clear();
        if (keysArea.isEmpty())
            return;
        int whites = 0;
        for (int n = first; n <= lastKey(); ++n)
            whites += isBlack (n) ? 0 : 1;
        const float w = keysArea.getWidth() / (float) whites;
        float x = keysArea.getX();
        for (int n = first; n <= lastKey(); ++n)
        {
            if (isBlack (n))
                continue;
            keys.push_back ({ n, false, { x, keysArea.getY(), w, keysArea.getHeight() } });
            x += w;
        }
        // the black keys over the white ones, where a piano has them
        const size_t whiteCount = keys.size();
        for (size_t i = 0; i < whiteCount; ++i)
        {
            const int n = keys[i].note + 1;
            if (n > lastKey() || ! isBlack (n))
                continue;
            const float bw = w * 0.6f;
            keys.push_back ({ n, true, { keys[i].r.getRight() - bw * 0.5f, keysArea.getY(), bw, keysArea.getHeight() * 0.62f } });
        }
    }

    // Dimmed only with CHD on: what does not sound then (under Do2, the black keys from Do3). Off, every key plays.
    bool silent (int n) const noexcept { return chdOn && (n < Chd::buttonFirst || (n >= Chd::degreesFrom && isBlack (n))); }
    static int buttonOf (int n) noexcept
    {
        return n >= Chd::buttonFirst && n < Chd::buttonFirst + Chd::numButtons ? n - Chd::buttonFirst : -1;
    }

    void paintKey (juce::Graphics& g, const Key& k) const
    {
        const int n = k.note;
        auto r = k.r.reduced (k.black ? 0.0f : 0.6f, 0.0f);
        const bool playing = bit (shown.playing, n), held = bit (shown.held, n), inChord = bit (shown.chord, n);
        const bool in = bit (shown.in, n);
        const int button = buttonOf (n);
        const bool buttonOn = button >= 0 && ((shown.buttons >> button) & 1) != 0;

        // the key itself
        const auto base = k.black ? juce::Colour (0xff1a1d24) : juce::Colour (0xffe4e8ef);
        g.setGradientFill (juce::ColourGradient (base.brighter (k.black ? 0.25f : 0.05f), r.getX(), r.getY(),
                                                 base.darker (k.black ? 0.2f : 0.12f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 2.5f);

        // what it does now
        juce::Colour fill;
        if (buttonOn)
            fill = Theme::violet;
        else if (playing)
            fill = Theme::accent2;
        else if (held)
            fill = Theme::accent2.withAlpha (0.5f);
        else if (inChord)
            fill = Theme::accent2.withAlpha (0.25f);
        if (! fill.isTransparent())
        {
            g.setColour (fill);
            g.fillRoundedRectangle (r, 2.5f);
        }
        if (buttonOn && (playing || held))
        {
            // a button key that is also a note sounding (CHD's bass can fall here): its top in orange
            g.setColour (Theme::accent2.withAlpha (playing ? 1.0f : 0.5f));
            g.fillRoundedRectangle (r.withHeight (r.getHeight() * 0.3f), 2.5f);
        }
        else if (fill.isTransparent() && silent (n))
        {
            g.setColour (Theme::bg.withAlpha (k.black ? 0.35f : 0.42f));
            g.fillRoundedRectangle (r, 2.5f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRoundedRectangle (r, 2.5f, 0.8f);

        // a key as it comes (MIDI, the host, the mouse): an outline and a dot in Reanima's cyan, each with a near-black
        // edge (13-12-2026; they were white, 1.2:1 on a white key). The edge carries the contrast on the white, orange
        // and violet keys (15, 8.8 and 7.2:1), the cyan on the black ones (8.8:1).
        if (in)
        {
            const auto ink = juce::Colour (0xff10131a);
            g.setColour (ink);
            g.drawRoundedRectangle (r.reduced (1.0f), 2.5f, 3.2f);
            g.setColour (Theme::accent);
            g.drawRoundedRectangle (r.reduced (1.4f), 2.5f, 1.6f);
            const float d = std::min (r.getWidth() * 0.5f, dotSize);
            const auto dot = juce::Rectangle<float> (d, d).withCentre ({ r.getCentreX(), r.getBottom() - dotBottom - d * 0.5f });
            // the blue dot alone (14-12-2026: the user did not want its dark ring)
            g.setColour (Theme::accent);
            g.fillEllipse (dot);
        }

        // the white keys' labels. CHD on: its button names (the black ones are in the strip), Si2, the degrees (no note
        // names: the user wants only the degrees and the chords, 09-12-2026). CHD off: a sampler's keyboard, the note's
        // name on each Do (13-12-2026, the user).
        if (! k.black && ! chdOn && n % 12 == 0)
        {
            g.setColour (playing ? juce::Colours::black : juce::Colour (0xff3a404c));
            const float y = r.getBottom() - 15.0f - (in ? dotBottom + dotSize + 1.5f : 0.0f);
            g.setFont (Theme::font (9.0f, true));
            g.drawFittedText (SampleAnalysis::midiNoteName ((float) n), r.withY (y).withHeight (12.0f).toNearestInt(),
                              juce::Justification::centred, 1, 0.7f);
        }
        else if (! k.black && chdOn)
        {
            const bool lit = buttonOn || playing;
            g.setColour (lit ? juce::Colours::black : juce::Colour (0xff3a404c));
            // pressed, the degree goes up over the dot (as the user wants: the note and its degree seen together), 3 px clear of it
            float y = r.getBottom() - 15.0f - (in ? dotBottom + dotSize + 1.5f : 0.0f);
            const auto line = [&] (const juce::String& text, bool bold)
            {
                g.setFont (Theme::font (8.5f, bold));
                g.drawFittedText (text, r.withY (y).withHeight (12.0f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
                y -= 12.0f;
            };
            if (button >= 0)
                line (buttonName (button), true);
            else if (n == Chd::latchKey)
                line (latch ? "Latch" : "Hold", true);
            else if (n >= Chd::degreesFrom)
                line (degreeName (n), true);
        }
    }

    void paintStrip (juce::Graphics& g) const
    {
        const auto strip = getLocalBounds().removeFromTop (stripHeight).reduced (8, 0);
        if (! chdOn)
        {
            // CHD off: a sampler's keyboard, nothing of CHD
            g.setFont (Theme::caps (10.5f));
            g.setColour (Theme::dim);
            g.drawText (P::u8 ("TECLADO"), strip.withWidth (80), juce::Justification::centredLeft);
            return;
        }
        g.setFont (Theme::caps (10.5f));
        g.setColour (Theme::violet);
        g.drawText ("CHD", strip.withWidth (34), juce::Justification::centredLeft);
        g.setFont (Theme::font (10.5f, true));
        g.setColour (chordName.isEmpty() ? Theme::dim : Theme::text);
        g.drawText (chordName.isEmpty() ? P::u8 ("Sin acorde") : chordName, strip.withTrimmedLeft (34).withWidth (110),
                    juce::Justification::centredLeft);

        // the black keys' button names, over their keys
        g.setFont (Theme::font (8.5f, true));
        for (const auto& k : keys)
        {
            const int button = buttonOf (k.note);
            if (! k.black || button < 0)
                continue;
            const bool on = ((shown.buttons >> button) & 1) != 0;
            g.setColour (on ? Theme::violet : Theme::violet.withAlpha (0.6f));
            const auto at = juce::Rectangle<float> (k.r.getCentreX() - 22.0f, (float) stripHeight - 13.0f, 44.0f, 12.0f);
            g.drawText (buttonName (button), at, juce::Justification::centred);
        }
    }

    static juce::String buttonName (int b)
    {
        static const char* names[] = { "Mayor", "Menor", "Sus2", "Sus4", "Dis", "6", "7", "maj7", "9", "11", "13" };
        return names[juce::jlimit (0, Chd::numButtons - 1, b)];
    }

    // A degree key's numeral in the key in use: upper case major, lower case minor, ° diminished.
    juce::String degreeName (int key) const
    {
        static const char* numerals[] = { "I", "II", "III", "IV", "V", "VI", "VII" };
        static constexpr int whiteIndex[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
        const int d = whiteIndex[(key - Chd::degreesFrom) % 12];
        const int note = Chd::degreeNote (key, keyRoot, keyScale);
        if (d < 0 || note < 0)
            return {};
        const int count = std::max (1, StepSeq::scaleOf (keyScale).count);
        juce::String text (numerals[(d % count) % 7]);
        Chd::Settings s;
        s.on = true;
        const auto iv = Chd::intervalsFor (note, s, keyRoot, keyScale);
        if (iv.has (3))
        {
            text = text.toLowerCase();
            if (iv.has (6))
                text << juce::String::charToString (0x00b0);
        }
        return text;
    }

    void play (const juce::MouseEvent& e)
    {
        const int key = keyAt (e.position);
        if (key == mouseKey)
            return;
        letGo();
        if (key < 0)
            return;
        // softer at the top of the key, louder at its bottom, as on a real one
        const auto* k = findKey (key);
        const float along = k != nullptr ? juce::jlimit (0.0f, 1.0f, (e.position.y - k->r.getY()) / k->r.getHeight()) : 0.7f;
        proc.playFromPanel (key, juce::jlimit (30, 127, juce::roundToInt (40.0f + 87.0f * along)));
        mouseKey = key;
    }

    void letGo()
    {
        if (mouseKey >= 0)
            proc.playFromPanel (mouseKey, 0);
        mouseKey = -1;
    }

    const Key* findKey (int note) const
    {
        for (const auto& k : keys)
            if (k.note == note)
                return &k;
        return nullptr;
    }

    int keyAt (juce::Point<float> p) const
    {
        for (const auto& k : keys)
            if (k.black && k.r.contains (p))
                return k.note;
        for (const auto& k : keys)
            if (! k.black && k.r.contains (p))
                return k.note;
        return -1;
    }

    // 128 keys as two words, moved by whole octaves (up when positive); what falls off the ends is dropped
    static void shiftOctaves (std::uint64_t* bits, int octaves) noexcept
    {
        std::uint64_t out[2] {};
        const int by = 12 * octaves;
        for (int n = 0; n < 128; ++n)
            if ((bits[n / 64] >> (n % 64)) & 1u)
                if (const int m = n + by; m >= 0 && m < 128)
                    out[m / 64] |= std::uint64_t (1) << (m % 64);
        bits[0] = out[0];
        bits[1] = out[1];
    }

    void timerCallback() override
    {
        const bool latchNow = proc.paramValue (P::ChdButtons) > 0.5f;
        const bool chdNow = proc.paramValue (P::ChdOn) > 0.5f;
        // CHD's Octava moves the sound, not the keys (09-12-2026, the user): with CHD on, what sounds is drawn back by
        // that many octaves, where it was played (the degrees, the right hand), never over the buttons
        const int octaveNow = chdNow ? juce::roundToInt (proc.paramValue (P::ChdOctave)) : 0;
        auto now = proc.panelKeys();
        if (octaveNow != 0)
            for (auto* bits : { now.chord, now.playing, now.held })
                shiftOctaves (bits, -octaveNow);
        // the key in use (for the degrees) a few times a second
        bool keyChanged = false;
        if (keyTicks-- <= 0)
        {
            keyTicks = 8;
            const auto k = proc.keyInUse();
            keyChanged = k.root != keyRoot || k.scale != keyScale;
            keyRoot = k.root;
            keyScale = k.scale;
        }
        const auto same = [] (const std::uint64_t (&a)[2], const std::uint64_t (&b)[2]) { return a[0] == b[0] && a[1] == b[1]; };
        const bool chordChanged = ! same (now.chord, shown.chord) || ! same (now.playing, shown.playing);
        const bool changed = chordChanged || ! same (now.in, shown.in) || ! same (now.held, shown.held)
                             || now.buttons != shown.buttons || latchNow != latch || chdNow != chdOn || octaveNow != chdOctave || keyChanged;
        if (! changed)
            return;
        shown = now;
        latch = latchNow;
        chdOn = chdNow;
        chdOctave = octaveNow;
        if (chordChanged)
        {
            // the chord: CHD's when it plays one, else what sounds
            std::vector<int> notes;
            const bool fromChd = now.chord[0] != 0 || now.chord[1] != 0;
            for (int n = 0; n < 128; ++n)
                if (bit (fromChd ? now.chord : now.playing, n))
                    notes.push_back (n);
            chordName = KeyDetect::chordFromNotes (notes).name();
        }
        outBelow = outAbove = false;
        for (int n = 0; n < 128; ++n)
            if (bit (shown.playing, n) || bit (shown.held, n))
            {
                outBelow = outBelow || n < first;
                outAbove = outAbove || n > lastKey();
            }
        repaint();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChdKeysPanel)
};
