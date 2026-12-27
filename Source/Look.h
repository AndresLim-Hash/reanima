#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "HelpText.h"
#include "Params.h"

// One colour per job: blue for the sound, orange for envelopes, green for modulation, violet for effects.
namespace Theme
{
// Two palettes with the same idea (20-12-2026, the user: «modo día», a light version for bright rooms): the night one, dark
// (the original), and the day one, light backgrounds with the same hues made deeper so lines and text read on them.
// The colours below are the ones in use now: switching the mode (setDayMode) changes them all, and the editor repaints.
struct Palette
{
    juce::Colour bg, panelTop, panel, panelEdge, well, text, dim,
                 accent, accent2, good, violet, teal, pink, silver, warning, danger,
                 knobTop, knobTopHot, knobBottom, knobEdge;          // the knob's cap
};

inline const Palette& nightPalette()
{
    static const Palette p { juce::Colour (0xff0c0e12), juce::Colour (0xff1c2029), juce::Colour (0xff151820), juce::Colour (0xff2b313d),
                             juce::Colour (0xff08090c), juce::Colour (0xffe6eaf1), juce::Colour (0xff8b94a6),
                             juce::Colour (0xff3fc8ff), juce::Colour (0xffff9a3c), juce::Colour (0xff7be08a), juce::Colour (0xffb79bff),
                             juce::Colour (0xff4fd8c4), juce::Colour (0xffff86b4), juce::Colour (0xffc3cddd), juce::Colour (0xffffd257),
                             juce::Colour (0xffff4d4d),
                             juce::Colour (0xff303744), juce::Colour (0xff3a4252), juce::Colour (0xff171a21), juce::Colour (0x8c000000) };
    return p;
}

inline const Palette& dayPalette()
{
    static const Palette p { juce::Colour (0xffe6e9ef), juce::Colour (0xfffbfcfd), juce::Colour (0xfff2f4f7), juce::Colour (0xffc3cad5),
                             juce::Colour (0xffdbe0e8), juce::Colour (0xff161a22), juce::Colour (0xff586274),
                             juce::Colour (0xff0a8ed4), juce::Colour (0xffe06c12), juce::Colour (0xff2c9a45), juce::Colour (0xff7552d6),
                             juce::Colour (0xff0e9a87), juce::Colour (0xffd63f7c), juce::Colour (0xff687287), juce::Colour (0xffbf8a00),
                             juce::Colour (0xffd62828),
                             juce::Colour (0xfffdfdfe), juce::Colour (0xffffffff), juce::Colour (0xffcfd5de), juce::Colour (0x59000000) };
    return p;
}

inline juce::Colour bg        = nightPalette().bg;
inline juce::Colour panelTop  = nightPalette().panelTop;
inline juce::Colour panel     = nightPalette().panel;
inline juce::Colour panelEdge = nightPalette().panelEdge;
inline juce::Colour well      = nightPalette().well;
inline juce::Colour text      = nightPalette().text;
inline juce::Colour dim       = nightPalette().dim;
inline juce::Colour accent    = nightPalette().accent;
inline juce::Colour accent2   = nightPalette().accent2;
inline juce::Colour good      = nightPalette().good;
inline juce::Colour violet    = nightPalette().violet;
inline juce::Colour teal      = nightPalette().teal;      // module colours (see docs/colores_modulos.md)
inline juce::Colour pink      = nightPalette().pink;
inline juce::Colour silver    = nightPalette().silver;
inline juce::Colour warning   = nightPalette().warning;
inline juce::Colour danger    = nightPalette().danger;
inline juce::Colour knobTop    = nightPalette().knobTop;
inline juce::Colour knobTopHot = nightPalette().knobTopHot;
inline juce::Colour knobBottom = nightPalette().knobBottom;
inline juce::Colour knobEdge   = nightPalette().knobEdge;

inline bool& dayModeFlag() { static bool day = false; return day; }
inline bool isDayMode() noexcept { return dayModeFlag(); }
// Bumped at every switch: what keeps a drawing as an image draws it again.
inline int& generation() { static int g = 0; return g; }

inline std::array<juce::Colour*, 20> liveColours()
{
    return { &bg, &panelTop, &panel, &panelEdge, &well, &text, &dim, &accent, &accent2, &good, &violet, &teal, &pink, &silver,
             &warning, &danger, &knobTop, &knobTopHot, &knobBottom, &knobEdge };
}
inline std::array<juce::Colour, 20> coloursOf (const Palette& p)
{
    return { p.bg, p.panelTop, p.panel, p.panelEdge, p.well, p.text, p.dim, p.accent, p.accent2, p.good, p.violet, p.teal, p.pink,
             p.silver, p.warning, p.danger, p.knobTop, p.knobTopHot, p.knobBottom, p.knobEdge };
}

// A colour kept from either palette (a control's colour, a panel's accent) as it is in the palette in use: the same role,
// the same transparency. A colour of neither palette stays as it is.
inline juce::Colour live (juce::Colour c) noexcept
{
    const auto rgb = c.getARGB() & 0x00ffffffu;
    const auto now = coloursOf (isDayMode() ? dayPalette() : nightPalette());
    for (const auto* p : { &nightPalette(), &dayPalette() })
    {
        const auto list = coloursOf (*p);
        for (size_t i = 0; i < 16; ++i)             // the knob's cap is never kept anywhere
            if ((list[i].getARGB() & 0x00ffffffu) == rgb)
                return now[i].withAlpha (c.getFloatAlpha());
    }
    return c;
}

inline void setDayMode (bool day)
{
    dayModeFlag() = day;
    const auto from = coloursOf (day ? dayPalette() : nightPalette());
    auto to = liveColours();
    for (size_t i = 0; i < to.size(); ++i)
        *to[i] = from[i];
    ++generation();
}

// A background or an edge picked out (under the mouse, every fourth step): lighter at night, a little darker by day,
// so it stands out on either.
inline juce::Colour lift (juce::Colour c, float amount) noexcept
{
    return isDayMode() ? c.darker (amount * 0.5f) : c.brighter (amount);
}

// MASTER's valve, one colour per circuit (16-12-2026, the user's choice): Suave fuchsia (turquoise until 17-12-2026), Intenso amber,
// Denso green.
// Only what is drawn: the circuit's sound is the same whatever its colour.
inline juce::Colour circuitColour (int circuit) noexcept
{
    if (isDayMode())
        return circuit <= 0 ? juce::Colour (0xffc22fa6) : circuit == 1 ? juce::Colour (0xffd9861a) : juce::Colour (0xff2c9a45);
    return circuit <= 0 ? juce::Colour (0xffff4fd8) : circuit == 1 ? juce::Colour (0xffffb347) : juce::Colour (0xff7be08a);
}

// The window's scale (set by the editor). Text never goes under 8 px on the screen: below about 9 px Segoe UI,
// drawn through the scale (no hinting to the pixel grid), smears; at 70 % the 10 px labels were 7 px.
inline float& uiScale() { static float s = 1.0f; return s; }
// 16-12-2026, the user: at 60 % the smallest texts were hard to read at 8 px; 9.5 px on the screen at least.
inline constexpr float minTextPx = 9.5f;
inline float onScreen (float size) noexcept { return std::max (size, minTextPx / std::max (0.1f, uiScale())); }

inline juce::Font font (float size, bool bold = false)
{
    size = onScreen (size);
    const int style = bold ? juce::Font::bold : juce::Font::plain;
   #if JUCE_WINDOWS
    return juce::FontOptions ("Segoe UI", size, style);
   #else
    return juce::FontOptions (size, style);
   #endif
}

inline juce::Font caps (float size) { return font (size, true).withExtraKerningFactor (0.08f); }
}

class ReanimaLook : public juce::LookAndFeel_V4
{
public:
    ReanimaLook() { applyColours(); }

    // The colours of the palette in use (again after the day mode is switched).
    void applyColours()
    {
        using namespace juce;
        setColour (ResizableWindow::backgroundColourId, Theme::bg);
        setColour (Label::textColourId, Theme::text);
        setColour (Slider::textBoxTextColourId, Theme::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId, Theme::accent.withAlpha (0.4f));
        setColour (Slider::trackColourId, Theme::accent);
        setColour (Slider::backgroundColourId, Theme::well);
        setColour (Slider::thumbColourId, Theme::text);
        setColour (ComboBox::backgroundColourId, Theme::well);
        setColour (ComboBox::outlineColourId, Theme::panelEdge);
        setColour (ComboBox::textColourId, Theme::text);
        setColour (ComboBox::arrowColourId, Theme::dim);
        setColour (PopupMenu::backgroundColourId, Theme::panel);
        setColour (PopupMenu::textColourId, Theme::text);
        setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent.withAlpha (0.25f));
        setColour (PopupMenu::highlightedTextColourId, Theme::isDayMode() ? Theme::text : Colours::white);
        setColour (TextButton::buttonColourId, Theme::well);
        setColour (TextButton::buttonOnColourId, Theme::accent.withAlpha (0.16f));
        setColour (TextButton::textColourOffId, Theme::dim);
        setColour (TextButton::textColourOnId, Theme::accent);
        setColour (TabbedComponent::backgroundColourId, Theme::bg);
        setColour (TabbedComponent::outlineColourId, Colours::transparentBlack);
        setColour (TabbedButtonBar::tabTextColourId, Theme::dim);
        setColour (TabbedButtonBar::frontTextColourId, Theme::accent);
        setColour (TextEditor::backgroundColourId, Theme::well);
        setColour (TextEditor::textColourId, Theme::text);
        setColour (TextEditor::highlightColourId, Theme::accent.withAlpha (0.4f));
        setColour (CaretComponent::caretColourId, Theme::accent);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        using namespace juce;
        const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.0f);
        const float radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float track = std::max (2.5f, radius * 0.11f);
        const float arcRadius = radius - track * 0.5f;
        const auto stroke = [] (float width) { return PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded); };

        Path background;
        background.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour (Theme::well);
        g.strokePath (background, stroke (track));

        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        const auto colour = slider.findColour (Slider::trackColourId);
        // Modulated (a macro, an LFO, an envelope... through the matrix): the value set, an inner ring; where the
        // modulation takes it, an outer one in the macros' colour, from the value to there, with a dot at its end.
        const auto modProp = slider.getProperties()["modPos"];
        const float modPos = modProp.isVoid() ? -1.0f : (float) modProp;
        const bool modulatedNow = modPos >= 0.0f && std::abs (modPos - pos) > 0.004f;
        if (modulatedNow)
        {
            const float innerRadius = arcRadius - track * 1.35f;
            if (std::abs (angle - from) > 0.01f)
            {
                Path value;
                value.addCentredArc (centre.x, centre.y, innerRadius, innerRadius, 0.0f, std::min (from, angle), std::max (from, angle), true);
                g.setColour (colour);
                g.strokePath (value, stroke (track * 0.8f));
            }
            const float modAngle = startAngle + modPos * (endAngle - startAngle);
            Path moved;
            moved.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, std::min (angle, modAngle), std::max (angle, modAngle), true);
            g.setColour (Theme::good.withAlpha (0.18f));
            g.strokePath (moved, stroke (track * 2.4f));
            g.setColour (Theme::good);
            g.strokePath (moved, stroke (track));
            g.fillEllipse (Rectangle<float> (track * 1.6f, track * 1.6f).withCentre (centre.getPointOnCircumference (arcRadius, modAngle)));
        }
        else if (std::abs (angle - from) > 0.01f)
        {
            Path value;
            value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                 std::min (from, angle), std::max (from, angle), true);
            g.setColour (colour.withAlpha (0.16f));
            g.strokePath (value, stroke (track * 2.6f));
            g.setColour (colour);
            g.strokePath (value, stroke (track));
        }

        const float body = radius - track * 2.4f;
        const auto cap = Rectangle<float> (body * 2.0f, body * 2.0f).withCentre (centre);
        const bool active = slider.isMouseOverOrDragging();
        g.setGradientFill (ColourGradient (active ? Theme::knobTopHot : Theme::knobTop, centre.x, cap.getY(),
                                           Theme::knobBottom, centre.x, cap.getBottom(), false));
        g.fillEllipse (cap);
        g.setColour (Theme::knobEdge);
        g.drawEllipse (cap, 1.0f);

        g.setColour (Theme::text);
        g.drawLine ({ centre.getPointOnCircumference (body * 0.42f, angle), centre.getPointOnCircumference (body * 0.92f, angle) },
                    std::max (1.8f, radius * 0.06f));
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        using namespace juce;
        const auto colour = slider.findColour (Slider::trackColourId);
        const bool bar = style == Slider::LinearBar;
        const float height = bar ? (float) h : 6.0f;
        const auto track = Rectangle<float> ((float) x, (float) y + ((float) h - height) * 0.5f, (float) w, height);
        const float corner = bar ? 4.0f : 3.0f;

        g.setColour (Theme::well);
        g.fillRoundedRectangle (track, corner);

        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const float from = bipolar ? track.getCentreX() : track.getX();
        const auto fill = track.withLeft (std::min (from, pos)).withRight (std::max (from, pos));
        g.setColour (bar ? colour.withAlpha (0.35f) : colour);
        g.fillRoundedRectangle (fill, corner);

        if (bar)
        {
            g.setColour (Theme::panelEdge);
            g.drawRoundedRectangle (track.reduced (0.5f), corner, 1.0f);
            return;
        }

        if (bipolar)
        {
            g.setColour (Theme::dim);
            g.fillRect (track.getCentreX() - 0.5f, track.getY() - 3.0f, 1.0f, height + 6.0f);
        }
        g.setColour (Theme::text);
        g.fillEllipse (Rectangle<float> (13.0f, 13.0f).withCentre ({ pos, track.getCentreY() }));
    }

    juce::Label* createSliderTextBox (juce::Slider& slider) override
    {
        auto* label = LookAndFeel_V4::createSliderTextBox (slider);
        label->setFont (Theme::font (12.5f));
        return label;
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        auto c = b.findColour (on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
        if (highlighted) c = c.brighter (0.15f);
        if (down) c = c.brighter (0.3f);
        g.setColour (c);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? b.findColour (juce::TextButton::textColourOnId).withAlpha (0.7f)
                        : (highlighted ? Theme::dim : Theme::panelEdge));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override
    {
        return Theme::font (std::min (13.0f, (float) h * 0.6f), true);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.isMouseOver (true) ? Theme::dim : box.findColour (juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);

        juce::Path arrow;
        const float ax = (float) w - 12.0f, ay = (float) h * 0.5f;
        arrow.startNewSubPath (ax - 3.5f, ay - 1.5f);
        arrow.lineTo (ax, ay + 2.0f);
        arrow.lineTo (ax + 3.5f, ay - 1.5f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId));
        g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Flat tabs: text only, accent underline on the active one.
    void drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool isMouseOver, bool) override
    {
        auto r = b.getActiveArea();
        const bool front = b.isFrontTab();
        // a section switched off on its tab (the power switch after the name): its name dimmed
        const auto* power = dynamic_cast<juce::Button*> (b.getExtraComponent());
        const bool sectionOff = power != nullptr && ! power->getToggleState();
        auto colour = front ? Theme::accent : (isMouseOver ? Theme::text : Theme::dim);
        g.setColour (sectionOff ? colour.withAlpha (0.45f) : colour);
        g.setFont (Theme::caps (12.5f));
        auto text = r;
        if (auto* extra = b.getExtraComponent())     // the section's on/off switch sits after the name
            text.removeFromRight (extra->getWidth() + 8 + 5);
        g.drawText (b.getButtonText(), text, b.getExtraComponent() != nullptr ? juce::Justification::centredRight : juce::Justification::centred);
        g.setColour (colour);
        if (front)
            g.fillRect (r.removeFromBottom (2).reduced (12, 0));
    }

    int getTabButtonBestWidth (juce::TabBarButton& b, int) override
    {
        const int text = juce::GlyphArrangement::getStringWidthInt (Theme::caps (12.5f), b.getButtonText());
        if (auto* extra = b.getExtraComponent())
            return text + 12 + 5 + extra->getWidth() + 8;      // (06-12-2026: tighter, for the seventh tab, STEP FX)
        return text + 40;
    }

    juce::Rectangle<int> getTabButtonExtraComponentBounds (const juce::TabBarButton&, juce::Rectangle<int>& area, juce::Component& c) override
    {
        auto r = area.removeFromRight (c.getWidth() + 8).withTrimmedRight (8);
        return r.withSizeKeepingCentre (c.getWidth(), c.getHeight());
    }

    void drawTabbedButtonBarBackground (juce::TabbedButtonBar& bar, juce::Graphics& g) override
    {
        g.setColour (Theme::panelEdge);
        g.fillRect (10, bar.getHeight() - 1, bar.getWidth() - 14, 1);
    }

    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int, int) override {}

    juce::Font getComboBoxFont (juce::ComboBox&) override { return Theme::font (13.0f); }
    // the text up to the arrow (drawn 8-16 px from the right), not JUCE's 30 px (17-12-2026: «Transitorios», «Libre» were cut)
    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (1, 1, box.getWidth() - 20, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }
    juce::Font getPopupMenuFont() override { return Theme::font (14.0f); }

    juce::Rectangle<int> getTooltipBounds (const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        const auto layout = tooltipLayout (text);
        const int w = (int) std::ceil (layout.getWidth()) + tooltipPadding * 2;
        const int h = (int) std::ceil (layout.getHeight()) + tooltipPadding * 2;
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                     pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h).constrainedWithin (parent);
    }

    void drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h) override
    {
        const auto r = juce::Rectangle<float> ((float) w, (float) h);
        g.setColour (Theme::panelTop);
        g.fillRect (r);
        g.setColour (Theme::accent.withAlpha (0.6f));
        g.drawRect (r, 1.0f);
        tooltipLayout (text).draw (g, r.reduced ((float) tooltipPadding));
    }

private:
    static constexpr int tooltipPadding = 8;

    static juce::TextLayout tooltipLayout (const juce::String& text)
    {
        juce::AttributedString s;
        s.append (text, Theme::font (13.5f), Theme::text);
        juce::TextLayout layout;
        layout.createLayoutWithBalancedLineLengths (s, 320.0f);
        return layout;
    }
};

//==============================================================================
namespace Format
{
inline juce::String value (int index, double v)
{
    const auto& d = P::defs()[(size_t) index];
    const juce::String unit = P::u8 (d.unit);

    if (index == P::StartPos)
        return juce::String (v * 100.0, 1) + " %";
    if (index == P::LoopBpm)
        return v < 0.5 ? juce::String ("Auto") : juce::String (v, 2) + " BPM";
    if (index == P::MstAmount)
        return juce::String (juce::roundToInt (v)) + " %";
    if (index == P::MstCharacter)       // TRANSPARENT - WARM - BODY
        return (v < 25.0 ? juce::String ("Transp. ") : v < 75.0 ? juce::String ("Warm ") : juce::String ("Body ")) + juce::String (juce::roundToInt (v));
    if (index == P::MstOutput)
        return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB";
    if (index == P::SliceStart)
    {
        static const char* names[] = { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };   // Do Re Mi since 13-12-2026
        const int key = juce::roundToInt (v);
        return juce::String (names[key % 12]) + juce::String (key / 12 - 2);
    }

    // Note: juce::String (double, 0) prints every decimal, so whole numbers use roundToInt.
    if (unit == "ms")
        return v >= 1000.0 ? juce::String (v / 1000.0, 2) + " s"
             : v < 10.0    ? juce::String (v, 1) + " ms"
                           : juce::String (juce::roundToInt (v)) + " ms";
    if (unit == "Hz")
        return v >= 1000.0 ? juce::String (v / 1000.0, 2) + " kHz"
             : v < 10.0    ? juce::String (v, 2) + " Hz"
                           : juce::String (juce::roundToInt (v)) + " Hz";
    if (unit == "st" && d.step <= 0.0f && std::abs (v - std::round (v)) > 0.04)     // a knob of half steps too: "+0.4 st"
        return (v > 0 ? "+" : "") + juce::String (v, 1) + " st";
    if (unit == "st" || unit == "ct" || (unit == "oct" && d.step >= 1.0f))
        return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " " + unit;
    if (unit.isNotEmpty())
        return juce::String (v, 1) + " " + unit;
    if (d.min >= 0.0f && d.max <= 1.0f)
        return juce::String (juce::roundToInt (v * 100.0)) + " %";
    if (d.min == -1.0f && d.max == 1.0f)
        return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v * 100.0)) + " %";
    if (d.step >= 1.0f)
        return juce::String (juce::roundToInt (v));
    return juce::String (v, 2);
}

inline double parse (int index, const juce::String& text)
{
    const auto& d = P::defs()[(size_t) index];
    const juce::String unit = P::u8 (d.unit);
    // MASTER's Character shows its zone before the number ("Transp. 10"): the zone's full stop is not a decimal point
    const auto number = index == P::MstCharacter ? text.substring (std::max (0, text.indexOfAnyOf ("0123456789"))) : text;
    const double v = number.retainCharacters ("0123456789.,-+").replaceCharacter (',', '.').getDoubleValue();
    if (index == P::LoopBpm && text.trim().startsWithIgnoreCase ("a"))
        return 0.0;
    if (index == P::SliceStart && text.trim().isNotEmpty() && ! juce::CharacterFunctions::isDigit (text.trim()[0]))
    {
        // A note name, as Reanima writes it (Do3) or as Ableton does (C3): both are 60.
        static const char* latin[] = { "DO", "DO#", "RE", "RE#", "MI", "FA", "FA#", "SOL", "SOL#", "LA", "LA#", "SI" };
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const auto t = text.trim().toUpperCase();
        for (int n = 11; n >= 0; --n)
            if (t.startsWith (latin[n]))        // the sharps come first (higher n): Do# before Do
                return (double) (n + 12 * (t.substring ((int) std::strlen (latin[n])).getIntValue() + 2));
        for (int n = 11; n >= 0; --n)
            if (t.startsWith (names[n]))
                return (double) (n + 12 * (t.substring ((int) std::strlen (names[n])).getIntValue() + 2));
    }

    if (unit == "ms" && text.trimEnd().endsWithIgnoreCase ("s") && ! text.containsIgnoreCase ("ms"))       // "1.5s" too, as in FX (UI-20)
        return v * 1000.0;
    if (unit == "Hz" && text.containsIgnoreCase ("k"))
        return v * 1000.0;
    if (unit.isEmpty() && ((d.min >= 0.0f && d.max <= 1.0f) || (d.min == -1.0f && d.max == 1.0f)))
        return v / 100.0;
    return v;
}
}

//==============================================================================
// Dragging a source of the matrix onto a knob (29-11-2026). The knobs only know their parameter: what a drop means
// (a row of the matrix, really connected), which knobs the matrix can move and the knob's menu of its connections
// are the editor's, set here when it opens.
namespace ModDrag
{
inline int dragging = -1;                                          // the source being dragged now, -1: none
inline std::function<bool (int param)> canModulate;                 // a destination of the matrix moves it
inline std::function<void (juce::Component& knob, int source, int param)> connect;
inline std::function<void (juce::Component& knob, int param)> showMenu;      // its connections: amount, remove
inline juce::String description (int source) { return "modsrc:" + juce::String (source); }
inline int sourceOf (const juce::var& description)
{
    const auto text = description.toString();
    return text.startsWith ("modsrc:") ? text.fromFirstOccurrenceOf ("modsrc:", false, false).getIntValue() : -1;
}
}

class Knob : public juce::Component, public juce::SettableTooltipClient, public juce::DragAndDropTarget
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, int index, juce::String labelText = {},
          juce::Slider::SliderStyle style = juce::Slider::RotaryHorizontalVerticalDrag)
    {
        const auto& d = P::defs()[(size_t) index];
        setComponentID ("p:" + juce::String (index));      // the guides find a control by its parameter
        setTooltip (Help::forParam (index));
        slider.setTooltip (getTooltip());       // before the text box exists: it copies the tooltip
        slider.setSliderStyle (style);
        slider.setTextBoxStyle (style == juce::Slider::LinearHorizontal ? juce::Slider::TextBoxRight : juce::Slider::TextBoxBelow,
                                false, 72, 17);
        slider.setColour (juce::Slider::trackColourId, Theme::accent);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, d.id, slider);
        slider.textFromValueFunction = [index] (double v) { return Format::value (index, v); };
        slider.valueFromTextFunction = [index] (const juce::String& s) { return Format::parse (index, s); };
        slider.updateText();
        slider.setPopupDisplayEnabled (false, false, nullptr);

        // The knobs set from the sample have no fixed default to go back to.
        if (! followsSample (index))
            slider.setDoubleClickReturnValue (true, d.def);
        addAndMakeVisible (slider);

        label.setText (labelText.isNotEmpty() ? labelText : P::u8 (d.name), juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (Theme::font (12.0f));
        label.setColour (juce::Label::textColourId, Theme::dim);
        label.setMinimumHorizontalScale (0.8f);
        label.setBorderSize ({});
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
        showLabel = style != juce::Slider::LinearHorizontal;
        label.setVisible (showLabel);
        slider.onPopup = [this] { if (ModDrag::showMenu && modulatable()) ModDrag::showMenu (*this, parameterIndex()); };
    }

    // The matrix: a source dropped here connects it to this knob's destination.
    bool modulatable() const { return ModDrag::canModulate && ModDrag::canModulate (parameterIndex()); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return ModDrag::sourceOf (d.description) > 0 && modulatable(); }
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dropHover = false;
        repaint();
        if (ModDrag::connect)
            ModDrag::connect (*this, ModDrag::sourceOf (d.description), parameterIndex());
    }
    // While a source is dragged, the knobs it can reach are outlined, the one under it more.
    void paintOverChildren (juce::Graphics& g) override
    {
        if (ModDrag::dragging <= 0 || ! modulatable())
            return;
        // the same circle drawRotarySlider draws: the slider's own knob area (its text box left out), 2 px in
        const auto area = slider.getLookAndFeel().getSliderLayout (slider).sliderBounds.toFloat().reduced (2.0f)
                        + slider.getPosition().toFloat();
        const float size = std::min (area.getWidth(), area.getHeight());
        const auto ring = juce::Rectangle<float> (size, size).withCentre (area.getCentre());
        g.setColour (Theme::good.withAlpha (dropHover ? 0.95f : 0.55f));
        g.drawEllipse (ring.expanded (dropHover ? 3.0f : 1.5f), dropHover ? 3.0f : 1.6f);
        if (dropHover)
        {
            g.setColour (Theme::good.withAlpha (0.14f));
            g.fillEllipse (ring.expanded (3.0f));
        }
    }

    void setAccent (juce::Colour c) { slider.setColour (juce::Slider::trackColourId, c); }

    // Where the modulation takes the value now (0..1 of the knob's travel), or -1: none. Only drawn: the value
    // itself, its automation and its MIDI Learn stay as they are.
    void setModulation (float position)
    {
        const auto old = slider.getProperties()["modPos"];
        const float before = old.isVoid() ? -1.0f : (float) old;
        if (std::abs (before - position) < 0.002f)
            return;
        slider.getProperties().set ("modPos", position);
        slider.repaint();
    }
    int parameterIndex() const noexcept { return getComponentID().fromFirstOccurrenceOf ("p:", false, false).getIntValue(); }

    void resized() override
    {
        auto r = getLocalBounds();
        if (showLabel)
            label.setBounds (r.removeFromTop (15));
        slider.setBounds (r);
    }

    // A slider whose right click opens the knob's menu of modulations instead of moving it.
    struct ModSlider : juce::Slider
    {
        std::function<void()> onPopup;
        bool popped = false;
        void mouseDown (const juce::MouseEvent& e) override
        {
            popped = e.mods.isPopupMenu() && onPopup != nullptr;
            if (popped)
                onPopup();
            else
                juce::Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! popped) juce::Slider::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override { if (! popped) juce::Slider::mouseUp (e); popped = false; }
    } slider;

private:
    bool dropHover = false;

    static bool followsSample (int index)
    {
        return index == P::StartPos || index == P::AmpA || index == P::AmpCurve || index == P::AmpD
            || index == P::AmpS || index == P::AmpFade || index == P::AmpR;
    }

    juce::Label label;
    bool showLabel = true;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// A source of the matrix, to drag onto a knob (the matrix page lists them all; the LFOs, Env 2 and the macros carry
// their own in their titles).
class ModSourceChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ModSourceChip (int sourceIndex, juce::String shortName = {}) : source (sourceIndex)
    {
        name = shortName.isNotEmpty() ? shortName : P::choicesOf (P::M1Src)[sourceIndex];
        setTooltip (P::u8 ("Arrastra «") + P::choicesOf (P::M1Src)[sourceIndex]
                    + P::u8 ("» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece "
                             "en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla."));
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        const bool hot = isMouseOverOrDragging() || ModDrag::dragging == source;
        g.setColour (Theme::good.withAlpha (hot ? 0.30f : 0.14f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (Theme::good.withAlpha (hot ? 0.95f : 0.6f));
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
        // a grip of three dots, then the name (a narrow chip, the name alone)
        const bool narrow = r.getWidth() < 30.0f;
        if (! narrow)
            for (int k = 0; k < 3; ++k)
                g.fillEllipse (r.getX() + 7.0f, r.getCentreY() - 5.0f + 4.0f * (float) k, 2.2f, 2.2f);
        g.setColour (Theme::text);
        g.setFont (Theme::font (11.5f, true));
        g.drawFittedText (name, r.withTrimmedLeft (narrow ? 0.0f : 11.0f).withTrimmedRight (narrow ? 0.0f : 1.0f).toNearestInt(),
                          juce::Justification::centred, 1, 0.7f);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 4)
            return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! container->isDragAndDropActive())
                container->startDragging (ModDrag::description (source), this, juce::ScaledImage (createComponentSnapshot (getLocalBounds())));
    }

    const int source;

private:
    juce::String name;
};

class Toggle : public juce::Component
{
public:
    Toggle (juce::AudioProcessorValueTreeState& state, int index, juce::String text = {})
    {
        const auto& d = P::defs()[(size_t) index];
        setComponentID ("p:" + juce::String (index));
        button.setButtonText (text.isNotEmpty() ? text : P::u8 (d.name));
        button.setClickingTogglesState (true);
        button.setTooltip (Help::forParam (index));
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, d.id, button);
        addAndMakeVisible (button);
    }

    void resized() override { button.setBounds (getLocalBounds().withSizeKeepingCentre (getWidth(), std::min (getHeight(), 26))); }

    juce::TextButton button;

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

// MASTER's limiter (16-12-2026): one choice, Apagado / True Peak / Directo, shown as two buttons that exclude each
// other. Each button lights only when its mode is the one in use (what the parameter says, whoever moved it: a click,
// the host's automation, a preset, a project); a click on the lit one turns the limiter off.
class LimiterModeButton : public juce::Component
{
public:
    LimiterModeButton (juce::AudioProcessorValueTreeState& state, int modeOf, juce::String text)
        : mode (modeOf),
          attachment (*state.getParameter (P::defs()[(size_t) P::MstLimiter].id),
                      [this] (float v) { button.setToggleState (P::limiterModeOf (v) == mode, juce::dontSendNotification); }, state.undoManager)
    {
        setComponentID (mode == P::LimiterTruePeak ? "p:" + juce::String ((int) P::MstLimiter) : juce::String ("limiter-direct"));
        button.setButtonText (text);
        button.setClickingTogglesState (false);
        button.setTooltip (mode == P::LimiterTruePeak
            ? P::u8 ("LIMITER (True Peak): ningún pico, tampoco entre muestras, pasa del Techo. Mira 1,5 ms por delante y baja el "
                     "volumen con suavidad, sin recortar; por debajo del Techo no actúa. Excluye a DIRECT: encender uno apaga el "
                     "otro. Pulsado otra vez se apaga (sin limitador).")
            : P::u8 ("DIRECT: todo el MASTER con el menor retraso, para tocar en vivo. Limita como LIMITER pero mirando 0,75 ms "
                     "por delante, y la válvula pasa a fase mínima: la salida se retrasa cerca de 1 ms en vez de 3 ms. Excluye al "
                     "LIMITER: encender uno apaga el otro. Pulsado otra vez se apaga (sin limitador)."));
        button.onClick = [this]
        {
            const bool lit = button.getToggleState();
            attachment.setValueAsCompleteGesture ((float) (lit ? P::LimiterOff : mode));
        };
        attachment.sendInitialUpdate();
        addAndMakeVisible (button);
    }

    void resized() override { button.setBounds (getLocalBounds().withSizeKeepingCentre (getWidth(), std::min (getHeight(), 26))); }

    juce::TextButton button;

private:
    const int mode;
    juce::ParameterAttachment attachment;
};

// The on/off switch beside the name of a tab (FILTRO · MOD, MATRIZ, ARP · SEQ, FX, STEP FX): bypasses that section
// of the sound. A power symbol, in the accent when on and grey when off; the tab's name dims with it.
class SectionPower : public juce::Button
{
public:
    SectionPower (juce::AudioProcessorValueTreeState& state, int index) : juce::Button (P::u8 (P::defs()[(size_t) index].name))
    {
        setComponentID ("sec:" + juce::String (index));
        setClickingTogglesState (true);
        setTooltip (Help::forParam (index));
        setSize (18, 18);
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, P::defs()[(size_t) index].id, *this);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (13.0f, 13.0f);
        if (over || down)
        {
            g.setColour ((on ? Theme::accent : Theme::text).withAlpha (down ? 0.35f : 0.16f));
            g.fillEllipse (r.expanded (1.5f));
        }
        const auto colour = on ? Theme::accent : (over ? Theme::text : Theme::dim.withAlpha (0.75f));
        g.setColour (colour);
        // the power symbol: a ring open at the top, and its stroke through the gap
        const auto c = r.getCentre();
        const float radius = 5.0f;
        juce::Path ring;
        ring.addCentredArc (c.x, c.y + 0.5f, radius, radius, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
        g.strokePath (ring, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine (c.x, c.y - 6.0f, c.x, c.y + 0.5f, 1.6f);
    }

    // A click of the user's on it (not the host, a preset or undo moving the parameter: those reach onClick too).
    std::function<void (bool on)> onUserToggle;
    void mouseUp (const juce::MouseEvent& e) override
    {
        const bool before = getToggleState();
        juce::Button::mouseUp (e);
        if (onUserToggle != nullptr && getToggleState() != before)
            onUserToggle (getToggleState());
    }
    // the same as a click of the user's (the tests)
    void clickAsUser()
    {
        setToggleState (! getToggleState(), juce::sendNotificationSync);
        if (onUserToggle != nullptr)
            onUserToggle (getToggleState());
    }

    // the tab's name dims and lights with the switch
    void buttonStateChanged() override
    {
        if (auto* tab = getParentComponent())
            tab->repaint();
    }

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

// Padlock that keeps a group of settings when a new sample comes in.
class LockToggle : public juce::Button
{
public:
    LockToggle (juce::AudioProcessorValueTreeState& state, int index) : juce::Button (P::u8 (P::defs()[(size_t) index].name))
    {
        setClickingTogglesState (true);
        setTooltip (Help::forParam (index));
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, P::defs()[(size_t) index].id, *this);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool) override
    {
        const bool locked = getToggleState();
        const auto colour = locked ? Theme::accent2 : (highlighted ? Theme::text : Theme::dim);
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (12.0f, 15.0f);

        // Shackle: closed when locked, swung open otherwise.
        juce::Path shackle;
        const float left = r.getX() + 2.0f, right = r.getRight() - 2.0f, top = r.getY(), base = r.getY() + 7.0f;
        shackle.startNewSubPath (left, base);
        shackle.lineTo (left, top + 3.0f);
        shackle.quadraticTo (left, top, (left + right) * 0.5f, top);
        shackle.quadraticTo (right, top, right, top + 3.0f);
        shackle.lineTo (right, locked ? base : top + 4.0f);
        g.setColour (colour);
        g.strokePath (shackle, juce::PathStrokeType (1.6f));
        g.fillRoundedRectangle (r.withTop (base), 2.0f);
    }

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

class Choice : public juce::Component
{
public:
    Choice (juce::AudioProcessorValueTreeState& state, int index, bool withLabel = true, juce::String labelText = {})
    {
        const auto& d = P::defs()[(size_t) index];
        setComponentID ("p:" + juce::String (index));
        box.addItemList (P::choicesOf (index), 1);
        box.setTooltip (Help::forParam (index));
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (state, d.id, box);
        addAndMakeVisible (box);

        label.setTooltip (box.getTooltip());
        label.setText (labelText.isNotEmpty() ? labelText : P::u8 (d.name), juce::dontSendNotification);
        label.setFont (Theme::font (12.0f));
        label.setColour (juce::Label::textColourId, Theme::dim);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setBorderSize ({});
        addAndMakeVisible (label);
        label.setVisible (withLabel);
        hasLabel = withLabel;
    }

    void resized() override
    {
        const int labelH = hasLabel ? 16 : 0;
        auto r = getLocalBounds().withSizeKeepingCentre (getWidth(), std::min (getHeight(), labelH + 28));
        if (hasLabel)
            label.setBounds (r.removeFromTop (labelH));
        box.setBounds (r);
    }

    juce::ComboBox box;

private:
    juce::Label label;
    bool hasLabel = true;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment;
};

//==============================================================================
// Rounded panel with a title. Its controls go in rows that always fill the panel: a row
// has a fixed height or shares what is free, and its visible controls share the width.
// A row with nothing visible takes no room, so hiding controls never leaves a hole.
class Section : public juce::Component
{
public:
    explicit Section (juce::String titleText, juce::Colour colour = Theme::accent)
        : title (std::move (titleText)), accent (colour)
    {
        setComponentID ("s:" + title);                      // the guides find a panel by its title
    }

    void setTitle (const juce::String& text) { title = text; repaint(); }
    juce::Colour getAccent() const noexcept { return Theme::live (accent); }

    // The module's colour on a control: knob arcs and values, buttons on, a menu's arrow and outline.
    static void tintWith (juce::Component& c, juce::Colour colour)
    {
        if (auto* k = dynamic_cast<Knob*> (&c))
            k->setAccent (colour);
        else if (auto* t = dynamic_cast<Toggle*> (&c))
        {
            t->button.setColour (juce::TextButton::buttonOnColourId, colour.withAlpha (0.18f));
            t->button.setColour (juce::TextButton::textColourOnId, colour);
        }
        else if (auto* ch = dynamic_cast<Choice*> (&c))
        {
            ch->box.setColour (juce::ComboBox::arrowColourId, colour);
            ch->box.setColour (juce::ComboBox::focusedOutlineColourId, colour.withAlpha (0.7f));
        }
        else if (auto* b = dynamic_cast<juce::TextButton*> (&c))
        {
            b->setColour (juce::TextButton::buttonOnColourId, colour.withAlpha (0.18f));
            b->setColour (juce::TextButton::textColourOnId, colour);
        }
        else
            for (auto* child : c.getChildren())         // a display with its own knob (LFO's amount)
                tintWith (*child, colour);
    }
    void tint (juce::Component& c) { tintWith (c, Theme::live (accent)); }
    void setAccent (juce::Colour c) { accent = c; repaint(); }

    void row (int fixedHeight = 0, float weight = 1.0f) { rows.push_back ({ fixedHeight, weight, {} }); }
    // How much of the spare height a row takes (the Nueva gives the main knobs more, 16-12-2026).
    float rowWeight (size_t index) const { return index < rows.size() ? rows[index].weight : 0.0f; }
    void setRowWeight (size_t index, float weight)
    {
        if (index < rows.size())
            rows[index].weight = weight;
    }

    // maxHeight keeps a short control, like a button, at its size in the middle of a tall row.
    template <typename C>
    C& add (std::unique_ptr<C> c, float weight = 1.0f, int maxHeight = 0)
    {
        if (rows.empty())
            row();
        auto& ref = *c;
        addAndMakeVisible (ref);
        tint (ref);
        rows.back().items.push_back ({ std::move (c), weight, maxHeight });
        return ref;
    }

    // A control on the title line, at its right end.
    template <typename C>
    C& addToTitle (std::unique_ptr<C> c, int width)
    {
        auto& ref = *c;
        addAndMakeVisible (ref);
        tint (ref);
        titleItems.push_back ({ std::move (c), (float) width, 0 });
        return ref;
    }

    void clear() { rows.clear(); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (juce::ColourGradient (Theme::panelTop, 0.0f, 0.0f, Theme::panel, 0.0f, 120.0f, false));
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (Theme::panelEdge);
        g.drawRoundedRectangle (r, 7.0f, 1.0f);
        if (titleHeight < 24)       // no title (the Nueva's FX editor, inside its slot)
            return;
        g.setColour (Theme::live (accent));
        g.fillRoundedRectangle (11.0f, 10.0f, 3.0f, 12.0f, 1.5f);
        g.setColour (Theme::text);
        g.setFont (Theme::caps (12.0f));
        g.drawText (title, 20, 7, getWidth() - 28, 18, juce::Justification::centredLeft);
    }

    void resized() override
    {
        int right = getWidth() - pad;
        for (auto& item : titleItems)
        {
            right -= (int) item.weight;
            item.comp->setBounds (right, 5, (int) item.weight, 22);
            right -= gap;
        }

        auto area = getLocalBounds().reduced (pad, 0).withTrimmedTop (titleHeight).withTrimmedBottom (pad);
        if (sideWidth > 0)
        {
            // the first rows in a column at the left (a drawing, its menus), the rest beside it, centred in height
            auto side = area.removeFromLeft (std::min (sideWidth, area.getWidth()));
            area.removeFromLeft (gap);
            layoutRows (side, 0, (size_t) sideRows, false);
            layoutRows (area, (size_t) sideRows, rows.size(), true);
        }
        else
            layoutRows (area, 0, rows.size(), false);
    }

    // 16-12-2026, for the Nueva: a column at the left for the first rows, and rows laid out in lines of at most n items.
    // Neither is set in the Clásica (0: as before).
    void setSideColumn (int width, int rowsOnSide)
    {
        sideWidth = width;
        sideRows = rowsOnSide;
    }
    void setRowWrap (size_t index, int perLine)
    {
        if (index < rows.size())
            rows[index].wrap = perLine;
    }
    void setTitleHeight (int h) { titleHeight = h; }
    void setRowHeight (size_t index, int h)
    {
        if (index < rows.size())
            rows[index].height = h;
    }
    size_t numRows() const noexcept { return rows.size(); }
    // 16-12-2026, MOVIMIENTO in the Nueva: a new line from an item on (in its row), the lines after the first lower (scale of
    // the first's height), and two items of a row swapped (the order they are laid out in). None is set in the Clásica.
    void setBreakBefore (size_t row, size_t index, bool on)
    {
        if (row < rows.size() && index < rows[row].items.size())
            rows[row].items[index].breakBefore = on;
    }
    void setLaterLineScale (size_t row, float scale)
    {
        if (row < rows.size())
            rows[row].laterScale = scale;
    }
    void swapItems (size_t row, size_t a, size_t b)
    {
        if (row < rows.size() && a < rows[row].items.size() && b < rows[row].items.size())
            std::swap (rows[row].items[a], rows[row].items[b]);
    }
    void clearLayoutOptions()
    {
        setSideColumn (0, 0);
        for (auto& r : rows)
        {
            r.wrap = 0;
            r.laterScale = 1.0f;
            for (auto& item : r.items)
                item.breakBefore = false;
        }
    }
    juce::Component* itemAt (size_t row, size_t index) const
    {
        return row < rows.size() && index < rows[row].items.size() ? rows[row].items[index].comp.get() : nullptr;
    }

private:
    static constexpr int pad = 9, gap = 6;
    int titleHeight = 31;

    struct Item { std::unique_ptr<juce::Component> comp; float weight; int maxHeight; bool breakBefore = false; };
    struct Row { int height; float weight; std::vector<Item> items; int wrap = 0; float laterScale = 1.0f; };

    static bool isShown (const Row& r)
    {
        return std::any_of (r.items.begin(), r.items.end(), [] (const Item& i) { return i.comp->isVisible(); });
    }
    static int visibleCount (const Row& r)
    {
        return (int) std::count_if (r.items.begin(), r.items.end(), [] (const Item& i) { return i.comp->isVisible(); });
    }
    // Where each line starts among the visible items: at the breaks if the row has any, else every wrap items.
    static std::vector<size_t> lineStarts (const Row& r)
    {
        std::vector<size_t> starts { 0 };
        size_t k = 0;
        bool breaks = false;
        for (const auto& item : r.items)
        {
            if (! item.comp->isVisible())
                continue;
            if (item.breakBefore && k > 0)
            {
                starts.push_back (k);
                breaks = true;
            }
            ++k;
        }
        if (breaks)
            return starts;
        starts.resize (1);
        if (r.wrap > 0)
            for (size_t from = (size_t) r.wrap; from < k; from += (size_t) r.wrap)
                starts.push_back (from);
        return starts;
    }
    static int linesOf (const Row& r) { return (int) lineStarts (r).size(); }
    // a fixed row's height: its first line, the later ones at their scale
    static int fixedHeightOf (const Row& r, int lines)
    {
        return r.height + juce::roundToInt ((float) r.height * r.laterScale) * (lines - 1) + gap * (lines - 1);
    }

    // The rows first to last (not last) in area: fixed rows at their height (times their lines), the rest sharing what
    // is left by weight. centre: with no row to share it, the block in the middle of the area's height.
    void layoutRows (juce::Rectangle<int> area, size_t first, size_t last, bool centre)
    {
        int fixed = 0, shown = 0;
        float shared = 0.0f;
        for (size_t i = first; i < last && i < rows.size(); ++i)
        {
            const auto& r = rows[i];
            if (! isShown (r))
                continue;
            ++shown;
            const int lines = linesOf (r);
            fixed += r.height > 0 ? fixedHeightOf (r, lines) : 0;
            shared += r.height > 0 ? 0.0f : r.weight;
        }

        const int spare = area.getHeight() - fixed - gap * std::max (0, shown - 1);
        if (centre && shared <= 0.0f && spare > 0)
            area.removeFromTop (spare / 2);

        for (size_t i = first; i < last && i < rows.size(); ++i)
        {
            const auto& r = rows[i];
            if (! isShown (r))
                continue;

            const auto starts = lineStarts (r);
            const int lines = (int) starts.size();
            auto block = area.removeFromTop (r.height > 0 ? fixedHeightOf (r, lines)
                                                          : juce::roundToInt ((float) spare * r.weight / shared));
            area.removeFromTop (gap);

            // the visible items, in lines (at the breaks, or of at most wrap)
            std::vector<const Item*> visible;
            for (const auto& item : r.items)
                if (item.comp->isVisible())
                    visible.push_back (&item);
            int perLine = 0;
            for (size_t l = 0; l < starts.size(); ++l)
                perLine = std::max (perLine, (int) ((l + 1 < starts.size() ? starts[l + 1] : visible.size()) - starts[l]));
            const float units = 1.0f + r.laterScale * (float) (lines - 1);
            const int firstHeight = juce::roundToInt ((float) (block.getHeight() - gap * (lines - 1)) / units);
            for (int l = 0; l < lines; ++l)
            {
                auto line = block.removeFromTop (l == 0 ? firstHeight : (l == lines - 1 ? block.getHeight()
                                                                                       : juce::roundToInt ((float) firstHeight * r.laterScale)));
                block.removeFromTop (gap);
                const size_t from = starts[(size_t) l], to = l + 1 < lines ? starts[(size_t) l + 1] : visible.size();
                float total = 0.0f;
                for (size_t k = from; k < to; ++k)
                    total += visible[k]->weight;
                // a short last line keeps the others' cell width (wrapped rows only)
                if (lines > 1)
                    total = std::max (total, total / (float) std::max<size_t> (1, to - from) * (float) perLine);
                const int count = lines > 1 ? perLine : (int) (to - from);
                const int room = line.getWidth() - gap * (count - 1);
                for (size_t k = from; k < to; ++k)
                {
                    const auto& item = *visible[k];
                    auto cell = line.removeFromLeft (juce::roundToInt ((float) room * item.weight / total));
                    line.removeFromLeft (gap);
                    item.comp->setBounds (item.maxHeight > 0 ? cell.withSizeKeepingCentre (cell.getWidth(), std::min (item.maxHeight, cell.getHeight()))
                                                             : cell);
                }
            }
        }
    }

    int sideWidth = 0, sideRows = 0;

    juce::String title;
    juce::Colour accent;
    std::vector<Row> rows;
    std::vector<Item> titleItems;
};

// A die: a random sound (ReanimaProcessor::randomize), or (07-12-2026) a roll of one module (FX, ARP · SEQ, STEP FX), in
// the colour of where it is.
class DiceButton : public juce::Button, private juce::Timer
{
public:
    DiceButton() : juce::Button ("Dado") {}
    // While the roll it asked for is on its way (isRolling) the die turns; done: once it has landed.
    void watch (std::function<bool()> isRolling, std::function<void()> done) { rolling = std::move (isRolling); landed = std::move (done); }
    using juce::Button::clicked;
    void clicked() override { if (rolling != nullptr) startTimerHz (30); }
    void setDieColour (juce::Colour c) { colour = c; repaint(); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (3.0f);
        r = r.withSizeKeepingCentre (std::min (r.getWidth(), r.getHeight()), std::min (r.getWidth(), r.getHeight()));
        if (isTimerRunning())
        {
            r = r.reduced (r.getWidth() * 0.12f);
            g.addTransform (juce::AffineTransform::rotation (turn, r.getCentreX(), r.getCentreY()));
        }
        const auto ink = Theme::live (colour);
        g.setColour (ink.withAlpha (down ? 0.5f : over ? 0.3f : 0.15f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (over ? Theme::text : ink);
        g.drawRoundedRectangle (r, 4.0f, 1.2f);
        const float d = r.getWidth() * 0.13f;
        for (const auto [x, y] : { std::pair { 0.27f, 0.27f }, { 0.73f, 0.27f }, { 0.5f, 0.5f }, { 0.27f, 0.73f }, { 0.73f, 0.73f } })
            g.fillEllipse (r.getX() + r.getWidth() * x - d * 0.5f, r.getY() + r.getHeight() * y - d * 0.5f, d, d);
    }

private:
    void timerCallback() override
    {
        if (rolling != nullptr && rolling())
        {
            turn = std::fmod (turn + 0.22f, juce::MathConstants<float>::twoPi);
            repaint();
            return;
        }
        stopTimer();
        turn = 0.0f;
        repaint();
        if (landed != nullptr)
            landed();
    }

    juce::Colour colour = Theme::accent;
    std::function<bool()> rolling;
    std::function<void()> landed;
    float turn = 0.0f;
};
