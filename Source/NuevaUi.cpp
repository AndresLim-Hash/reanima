#include "NuevaUi.h"
#include "KeyDetect.h"
#include "StepSeq.h"
#include "FxRack.h"
#include "Diagnostics.h"
#include "SampleBrowser.h"

namespace
{
// The header's cards, on the Nueva's canvas (W x H)
const juce::Rectangle<int> presetCard { 150, 8, 330, 42 }, sampleCard { 488, 8, 352, 42 },
                           keyCard { 848, 8, 118, 42 }, engineCard { 974, 8, 300, 42 };
constexpr int engineLabelWidth = 62;

void drawCard (juce::Graphics& g, juce::Rectangle<int> card)
{
    g.setColour (Theme::well);
    g.fillRoundedRectangle (card.toFloat(), 7.0f);
    g.setColour (Theme::panelEdge);
    g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 7.0f, 1.0f);
}

// Each tab's name, colour, switch and what it says
struct TabInfo { const char* name; juce::Colour colour; int power; const char* tip; };
const TabInfo tabInfo[NuevaUi::numPages] = {
    { "SONIDO", Theme::accent, -1,
      "El sample y cómo suena: motor, timbre, envolvente y voz. Editar convierte la onda en el editor (recorte, bucle, fundidos)." },
    { "MOVIMIENTO", Theme::good, P::SecFilterMod,
      "El filtro y lo que mueve el sonido: ENV 2, los LFO, las macros, la expresión MIDI, el sidechain y la matriz." },
    { "GENERADOR", Theme::violet, P::SecChdSeq,
      "Lo que genera notas: la tonalidad y la detección, los acordes (CHD), el arpegiador y el secuenciador." },
    { "FX", Theme::pink, P::SecFx,
      "Los efectos: la cadena MAIN, los buses 1 y 2 en paralelo, y STEP FX debajo." } };

void setChoice (ReanimaProcessor& proc, int index, int choice)
{
    if (auto* prm = proc.apvts.getParameter (P::defs()[(size_t) index].id))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) choice));
        prm->endChangeGesture();
    }
}

juce::StringArray choicesOf (ReanimaProcessor& proc, int index)
{
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (P::defs()[(size_t) index].id)))
        return c->choices;
    return {};
}

juce::String minus (juce::String text) { return text.replace ("-", P::u8 ("−")); }
}

//==============================================================================
// A tab's switch: the section's own parameter, drawn in the tab's colour.
class TabPower : public juce::Button
{
public:
    TabPower (juce::AudioProcessorValueTreeState& state, int index, juce::Colour c) : juce::Button (P::u8 (P::defs()[(size_t) index].name)), colour (c)
    {
        setClickingTogglesState (true);
        setTooltip (Help::forParam (index));
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, P::defs()[(size_t) index].id, *this);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        const auto ink = Theme::live (colour);       // the tab's colour in the palette in use (day or night)
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (14.0f, 14.0f);
        if (over || down)
        {
            g.setColour ((on ? ink : Theme::text).withAlpha (down ? 0.35f : 0.16f));
            g.fillEllipse (r.expanded (2.0f));
        }
        g.setColour (on ? ink : (over ? Theme::text : Theme::dim.withAlpha (0.75f)));
        const auto c = r.getCentre();
        const float radius = 5.5f;
        juce::Path ring;
        ring.addCentredArc (c.x, c.y + 0.5f, radius, radius, 0.0f, 0.75f, juce::MathConstants<float>::twoPi - 0.75f, true);
        g.strokePath (ring, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine (c.x, c.y - 6.5f, c.x, c.y + 0.5f, 1.7f);
    }

private:
    juce::Colour colour;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

//==============================================================================
// A tab: its name, its switch after it, its colour when chosen (name and underline), and
// under the name a line with what is on.
class NuevaUi::Tab : public juce::Component, public juce::SettableTooltipClient
{
public:
    Tab (NuevaUi& o, int i, juce::AudioProcessorValueTreeState& state) : owner (o), index (i), info (tabInfo[i])
    {
        setTooltip (P::u8 (info.tip));
        setComponentID ("tab:" + P::u8 (info.name));         // the manual's pictures mark them
        if (info.power >= 0)
        {
            power = std::make_unique<TabPower> (state, info.power, info.colour);
            power->onStateChange = [this] { repaint(); };
            addAndMakeVisible (*power);
        }
    }

    void setSummary (const juce::String& text)
    {
        if (text != summary)
        {
            summary = text;
            repaint();
        }
    }

    // 17-12-2026: as many whole items (" · ") as fit at the normal size, and "…" when some are left out (the whole
    // line in the tooltip): the text never shrinks.
    juce::String fittedSummary (const juce::Font& font, float width) const
    {
        const auto sep = P::u8 (" · "), more = P::u8 (" …");
        juce::StringArray parts;
        for (auto rest = summary; rest.isNotEmpty();)
        {
            const int at = rest.indexOf (sep);
            parts.add (at < 0 ? rest : rest.substring (0, at));
            rest = at < 0 ? juce::String() : rest.substring (at + sep.length());
        }
        juce::String shown;
        for (int i = 0; i < parts.size(); ++i)
        {
            const auto next = shown.isEmpty() ? parts[i] : shown + sep + parts[i];
            const bool last = i == parts.size() - 1;
            if (juce::GlyphArrangement::getStringWidth (font, next + (last ? juce::String() : more)) <= width)
                shown = next;
            else
                return shown.isEmpty() ? more.trimStart() : shown + more;
        }
        return shown;
    }
    const juce::String& getSummary() const noexcept { return summary; }
    // 21-12-2026, the user: the first item of the line in its own colour (SONIDO: the engine, in the engine's colour)
    void setLead (const juce::String& text, juce::Colour c)
    {
        if (c != leadColour || text != leadText)
        {
            leadText = text;
            leadColour = c;
            repaint();
        }
    }

    void resized() override
    {
        if (power != nullptr)
            power->setBounds (12 + nameWidth() + 6, 3, 20, 20);
    }

    void paint (juce::Graphics& g) override
    {
        const bool chosen = owner.currentPage() == index, over = isMouseOver (true);
        const bool off = power != nullptr && ! power->getToggleState();
        if (chosen || over)
        {
            g.setColour (Theme::panel.withAlpha (chosen ? 0.9f : 0.5f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().withTrimmedBottom (2.0f), 5.0f);
        }
        auto colour = chosen ? Theme::live (info.colour) : (over ? Theme::text : Theme::dim);
        g.setColour (off ? colour.withAlpha (0.45f) : colour);
        g.setFont (Theme::caps (13.0f));
        g.drawText (P::u8 (info.name), 12, 3, nameWidth() + 2, 20, juce::Justification::centredLeft);
        const auto normal = off ? Theme::dim.withAlpha (0.6f) : (chosen ? Theme::text.withAlpha (0.85f) : Theme::dim);
        g.setColour (normal);
        g.setFont (Theme::font (12.5f));
        if (off)
            g.drawFittedText (P::u8 ("Apagado: el sonido pasa sin tocar"), 12, 21, getWidth() - 18, 16, juce::Justification::centredLeft, 1, 0.85f);
        else
        {
            const auto shown = fittedSummary (Theme::font (12.5f), (float) (getWidth() - 18));
            const auto& lead = leadText;
            if (! leadColour.isTransparent() && lead.isNotEmpty() && shown.startsWith (lead))
            {
                const auto rest = shown.substring (lead.length());
                const int leadWidth = (int) std::ceil (juce::GlyphArrangement::getStringWidth (Theme::font (12.5f), lead));
                g.setColour (chosen ? leadColour : leadColour.withAlpha (0.75f));
                g.drawText (lead, 12, 21, leadWidth + 1, 16, juce::Justification::centredLeft, false);
                g.setColour (normal);
                g.drawText (rest, 12 + leadWidth, 21, getWidth() - 18 - leadWidth, 16, juce::Justification::centredLeft, false);
            }
            else
                g.drawText (shown, 12, 21, getWidth() - 18, 16, juce::Justification::centredLeft, false);
            const auto tip = P::u8 (info.tip) + (shown != summary && summary.isNotEmpty() ? P::u8 ("\n\nEncendido: ") + summary : juce::String());
            if (getTooltip() != tip)
                setTooltip (tip);
        }
        if (chosen)
        {
            g.setColour (Theme::live (info.colour));
            g.fillRect (getLocalBounds().removeFromBottom (2).reduced (10, 0));
        }
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isLeftButtonDown())
            owner.setPage (index);
    }

private:
    int nameWidth() const { return juce::GlyphArrangement::getStringWidthInt (Theme::caps (13.0f), P::u8 (info.name)); }

    NuevaUi& owner;
    const int index;
    const TabInfo& info;
    std::unique_ptr<TabPower> power;
    juce::String summary;
    juce::Colour leadColour;
    juce::String leadText;
};

//==============================================================================
// A page of the Nueva. Switched off, it is seen dimmed (its controls still work).
class NuevaUi::Page : public juce::Component
{
public:
    Page() { addChildComponent (cover); }
    juce::Rectangle<int> coverArea;     // what its switch dims (empty: all of it)

    void resized() override { cover.setBounds (coverArea.isEmpty() ? getLocalBounds() : coverArea); }
    void setOff (bool off)
    {
        if (cover.isVisible() != off)
            cover.setVisible (off);
    }

private:
    struct Cover : public juce::Component
    {
        Cover() { setInterceptsMouseClicks (false, false); setAlwaysOnTop (true); }
        void paint (juce::Graphics& g) override { g.fillAll (Theme::bg.withAlpha (0.62f)); }
    } cover;
};

//==============================================================================
// A blue, B green, C violet, D orange, E teal, F pink: the palette's colours, by day and by night.
static juce::Colour engineColourFor (int engine)
{
    switch (engine)
    {
        case 1:  return Theme::good;
        case 2:  return Theme::violet;
        case 3:  return Theme::accent2;
        case 4:  return Theme::teal;
        case 5:  return Theme::pink;
        default: return Theme::accent;
    }
}

// «Sugerido: C» (23-12-2026): the engine that comes closest to the sample in use, beside the one in use. In its engine's
// colour while it is another one, and a click sets it; the reason, on hover.
class NuevaUi::EngineChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit EngineChip (ReanimaProcessor& p) : proc (p) { setComponentID ("engineAdvice"); }

    void update()
    {
        const auto& advice = proc.engineAdvice();
        const bool none = proc.getSample() == nullptr, loop = (int) proc.paramValue (P::PlayMode) == P::PlayLoop && ! proc.shotModeOn();
        const int inUse = (int) proc.paramValue (P::Engine);
        const juce::String now = none || loop ? P::u8 ("—") : advice.engine >= 0 ? juce::String::charToString ((juce::juce_wchar) ('A' + advice.engine))
                               : advice.why.isNotEmpty() ? P::u8 ("—") : P::u8 ("…");
        const bool other = ! none && ! loop && advice.engine >= 0 && advice.engine != inUse;
        const auto colour = other ? engineColourFor (advice.engine) : Theme::dim;
        if (now == letter && other == canApply && colour == shownColour && advice.why == reason)
            return;
        letter = now;
        canApply = other;
        shownColour = colour;
        reason = advice.why;
        engine = advice.engine;
        juce::String tip = P::u8 ("El motor que más se acerca a tu sample. ");
        if (none)
            tip << P::u8 ("Carga un sample y aparecerá aquí.");
        else if (loop)
            tip << P::u8 ("En LOOP no hay motor que elegir: el bucle se toca tal cual.");
        else if (reason.isEmpty())
            tip << P::u8 ("Reanima lo está comparando con los seis motores...");
        else
            tip << reason << (other ? P::u8 ("\nClic: poner este motor.") : advice.engine >= 0 ? P::u8 ("\nYa es el que está puesto.") : juce::String());
        setTooltip (tip);
        setMouseCursor (other ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (canApply)
        {
            g.setColour (shownColour.withAlpha (isMouseOver() ? 0.32f : 0.16f));
            g.fillRoundedRectangle (r, 5.0f);
            g.setColour (shownColour.withAlpha (0.7f));
            g.drawRoundedRectangle (r, 5.0f, 1.0f);
        }
        g.setColour (shownColour);
        g.setFont (Theme::font (12.0f, canApply));
        g.drawFittedText ("Sugerido: " + letter, getLocalBounds().reduced (3, 0), juce::Justification::centred, 1, 0.8f);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (canApply && getLocalBounds().contains (e.getPosition()))
        {
            setChoice (proc, P::Engine, engine);
            update();
        }
    }

private:
    ReanimaProcessor& proc;
    juce::String letter, reason;
    juce::Colour shownColour = Theme::dim;
    bool canApply = false;
    int engine = -1;
};

// «Auto», under MOTOR: on, each new sample comes with that engine already set. The user's, for every project.
class NuevaUi::AutoEngine : public juce::Button
{
public:
    AutoEngine() : juce::Button ("Auto")
    {
        setComponentID ("engineAuto");
        ReanimaProcessor::autoEngine() = PresetBar::settingsFile().getBoolValue ("autoEngine", false);
        setTooltip (P::u8 ("Auto: cada sample nuevo que cargues se pone solo con el motor sugerido (tarda algo más en analizarse). "
                           "No toca los presets, los proyectos ni el sample que ya tienes. Vale para todos tus proyectos."));
        onClick = []
        {
            auto& on = ReanimaProcessor::autoEngine();
            on = ! on.load();
            PresetBar::settingsFile().setValue ("autoEngine", on.load());
            PresetBar::settingsFile().saveIfNeeded();
        };
    }

    void update()       // (another window's Auto is this one's too)
    {
        if (getToggleState() != ReanimaProcessor::autoEngine().load())
            setToggleState (ReanimaProcessor::autoEngine().load(), juce::dontSendNotification);
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const bool on = getToggleState();
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (on ? Theme::accent.withAlpha (0.28f) : over ? Theme::panelEdge : Theme::panel);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? Theme::accent : Theme::panelEdge);
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
        g.setColour (on ? Theme::accent : over ? Theme::text : Theme::dim);
        g.setFont (Theme::font (11.0f, true));
        g.drawText ("Auto", getLocalBounds(), juce::Justification::centred);
    }
};

// TONALIDAD, always in sight: the key in use (the one CHD, the degrees and the notes follow), and a click for a quick
// menu (where it comes from, the key by hand, SYNC DAW). The whole panel stays in GENERADOR.
class NuevaUi::KeyChip : public juce::Component, public juce::SettableTooltipClient
{
public:
    KeyChip (NuevaUi& o, ReanimaProcessor& p) : owner (o), proc (p)
    {
        setTooltip (P::u8 ("La tonalidad en uso: la siguen CHD, los grados y el ajuste de notas. Clic: de dónde sale "
                           "(MANUAL, el sample, el MIDI, el audio externo), la tónica y la escala en MANUAL, y SYNC DAW."));
    }

    void update()
    {
        const auto k = proc.keyInUse();
        juce::String text = juce::String::fromUTF8 (KeyDetect::noteName (k.root)) + " " + juce::String::fromUTF8 (StepSeq::scaleName (k.scale));
        auto colour = Theme::text;
        if (proc.keySync() && ! k.fromLive)
        {
            text = k.liveScaleOff ? P::u8 ("Live: sin escala") : P::u8 ("Live: sin señal");
            colour = Theme::warning;
        }
        else if (k.fromLive)
            colour = Theme::good;
        else if (k.doubtful)
            text << " ?";
        if (text != shown || colour != shownColour)
        {
            shown = text;
            shownColour = colour;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        drawCard (g, getLocalBounds());
        const bool over = isMouseOver();
        g.setColour (Theme::violet);
        g.setFont (Theme::caps (10.5f));
        g.drawText ("TONALIDAD", 9, 4, getWidth() - 14, 14, juce::Justification::centredLeft);
        g.setColour (over ? Theme::text : shownColour);
        g.setFont (Theme::font (14.0f, true));
        g.drawFittedText (shown, 9, 19, getWidth() - 26, 18, juce::Justification::centredLeft, 1, 0.75f);
        g.setColour (over ? Theme::violet : Theme::dim);
        juce::Path arrow;
        const float x = (float) getWidth() - 13.0f, y = 28.0f;
        arrow.addTriangle (x - 4.0f, y - 2.0f, x + 4.0f, y - 2.0f, x, y + 3.0f);
        g.fillPath (arrow);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override { showMenu(); }

private:
    void showMenu()
    {
        const int source = juce::roundToInt (proc.paramValue (P::KeySource));
        const int root = juce::roundToInt (proc.paramValue (P::KeyRoot)), scale = juce::roundToInt (proc.paramValue (P::KeyScale));
        juce::PopupMenu menu, from, roots, scales;
        const auto sources = choicesOf (proc, P::KeySource), rootNames = choicesOf (proc, P::KeyRoot), scaleNames = choicesOf (proc, P::KeyScale);
        for (int i = 0; i < sources.size(); ++i)
            from.addItem (100 + i, sources[i], true, i == source);
        for (int i = 0; i < rootNames.size(); ++i)
            roots.addItem (200 + i, rootNames[i], true, i == root);
        for (int i = 0; i < scaleNames.size(); ++i)
            scales.addItem (300 + i, scaleNames[i], true, i == scale);
        menu.addSectionHeader (P::u8 ("TONALIDAD EN USO: ") + shown.toUpperCase());
        menu.addSubMenu (P::u8 ("Tonalidad de: ") + sources[source], from);
        menu.addSubMenu (P::u8 ("Tónica MANUAL: ") + rootNames[root], roots);
        menu.addSubMenu (P::u8 ("Escala MANUAL: ") + scaleNames[scale], scales);
        menu.addItem (1, P::u8 ("SYNC DAW (la tonalidad de Live, con MASTER LINK o REANIMA Link)"), true, proc.keySync());
        menu.addSeparator();
        menu.addItem (2, P::u8 ("Ver el panel completo (GENERADOR)"));
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                            [safe = juce::Component::SafePointer<KeyChip> (this)] (int r)
        {
            if (safe == nullptr || r == 0)
                return;
            auto& p = safe->proc;
            if (r == 1)
                p.setKeySync (! p.keySync());
            else if (r == 2)
                safe->owner.setPage (Generador);
            else if (r >= 300)
            {
                setChoice (p, P::KeyScale, r - 300);
                setChoice (p, P::KeySource, 0);         // a key chosen by hand is MANUAL
            }
            else if (r >= 200)
            {
                setChoice (p, P::KeyRoot, r - 200);
                setChoice (p, P::KeySource, 0);
            }
            else if (r >= 100)
                setChoice (p, P::KeySource, r - 100);
            safe->update();
        });
    }

    NuevaUi& owner;
    ReanimaProcessor& proc;
    juce::String shown;
    juce::Colour shownColour = Theme::text;
};

//==============================================================================
// MASTER's gear (17-12-2026, the user: an icon instead of a «MASTER ▸» button under the title MASTER): opens and closes
// the whole panel. It turns a quarter round as the panel opens (back as it closes) and stays lit while it is open.
namespace
{
class MasterGear : public juce::Button, private juce::Timer
{
public:
    MasterGear() : juce::Button ("MASTER")
    {
        setComponentID ("master-open");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip (P::u8 ("Abre el MASTER completo encima de la página: la válvula (Amount, Character, Output, Circuito, Color), "
                           "el limitador (LIMITER o DIRECT) con sus medidores y el Techo. Se cierra con el engranaje, ✕, Esc o un clic fuera."));
    }

    void setOpen (bool open)
    {
        if (open == isOpen)
            return;
        isOpen = open;
        setToggleState (open, juce::dontSendNotification);
        startTimerHz (60);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Theme::lift (isOpen ? Theme::silver.withAlpha (0.22f) : Theme::panelTop, over ? 0.15f : 0.0f).darker (down ? 0.2f : 0.0f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (isOpen ? Theme::silver.withAlpha (0.8f) : Theme::lift (Theme::panelEdge, over ? 0.6f : 0.3f));
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        const auto c = r.getCentre();
        const float outer = std::min (r.getWidth(), r.getHeight()) * 0.38f, inner = outer * 0.72f;
        juce::Path gear;
        constexpr int teeth = 8;
        for (int t = 0; t < teeth; ++t)
        {
            juce::Path tooth;
            tooth.addRoundedRectangle (-outer * 0.2f, -outer, outer * 0.4f, outer * 0.5f, outer * 0.06f);
            tooth.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::twoPi * (float) t / (float) teeth));
            gear.addPath (tooth);
        }
        gear.addEllipse (-inner, -inner, inner * 2.0f, inner * 2.0f);
        gear.applyTransform (juce::AffineTransform::rotation (angle).translated (c.x, c.y));
        g.setColour (isOpen || over ? Theme::text : Theme::silver);
        g.fillPath (gear);
        g.setColour (isOpen ? Theme::silver.withAlpha (0.22f).overlaidWith (Theme::panel) : Theme::panelTop);
        g.fillEllipse (c.x - inner * 0.42f, c.y - inner * 0.42f, inner * 0.84f, inner * 0.84f);
    }

private:
    void timerCallback() override
    {
        // a quarter round (two teeth: the gear looks the same at rest), eased, in about 250 ms
        const float target = isOpen ? juce::MathConstants<float>::halfPi : 0.0f;
        angle += (target - angle) * 0.28f;
        if (std::abs (target - angle) < 0.004f)
        {
            angle = target;
            stopTimer();
        }
        repaint();
    }

    bool isOpen = false;
    float angle = 0.0f;
};

// 17-12-2026: the valve's Amount as the stripe of its circuit's colour along the foot of the Válvula button: how far it
// is lit is Amount (0-100 %), and it is played like the knob (drag across it, double click for 22 %, the wheel).
class ValveAmountBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ValveAmountBar (juce::AudioProcessorValueTreeState& state)
        : parameter (*state.getParameter (P::defs()[(size_t) P::MstAmount].id)),
          attachment (parameter, [this] (float v) { amount = v; repaint(); if (onShow) onShow(); })
    {
        setComponentID ("valve-amount");
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        setRepaintsOnMouseActivity (true);
        setTooltip (P::u8 ("Amount de la válvula, de 0 a 100 %: arrastra a lo largo de la franja (con Mayús, fino), o usa la rueda; "
                           "doble clic la deja en 22 %. Es el mismo mando que Amount en el panel de MASTER. Su color dice el circuito: "
                           "Suave fucsia, Intenso ámbar, Denso verde; tenue con la válvula apagada."));
        attachment.sendInitialUpdate();
    }

    std::function<void()> onShow;           // the button shows the value while the bar is touched
    bool touched() const noexcept { return dragging || isMouseOver(); }
    float value() const noexcept { return amount; }

    void setLook (int circuit, bool on)
    {
        if (circuit != shownCircuit || on != shownOn)
        {
            shownCircuit = circuit;
            shownOn = on;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto colour = Theme::circuitColour (shownCircuit);
        const auto track = getLocalBounds().toFloat().reduced (0.0f, (float) getHeight() * 0.5f - (touched() ? 2.5f : 2.0f));
        g.setColour (colour.withAlpha (shownOn ? 0.22f : 0.12f));
        g.fillRoundedRectangle (track, track.getHeight() * 0.5f);
        const float w = track.getWidth() * juce::jlimit (0.0f, 1.0f, amount / 100.0f);
        if (w > 0.0f)
        {
            g.setColour (colour.withAlpha (shownOn ? 1.0f : 0.35f));
            g.fillRoundedRectangle (track.withWidth (std::max (w, track.getHeight())), track.getHeight() * 0.5f);
        }
    }

    void mouseEnter (const juce::MouseEvent&) override { if (onShow) onShow(); }
    void mouseExit (const juce::MouseEvent&) override { if (onShow) onShow(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = true;
        attachment.beginGesture();
        startValue = amount;
        startX = e.position.x;
        if (! e.mods.isShiftDown())
            set (valueAt (e.position.x));
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isShiftDown())
            set (startValue + (e.position.x - startX) / std::max (1.0f, (float) getWidth()) * 25.0f);
        else
            set (valueAt (e.position.x));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        dragging = false;
        attachment.endGesture();
        if (onShow) onShow();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { attachment.setValueAsCompleteGesture (parameter.convertFrom0to1 (parameter.getDefaultValue())); }   // the default, 22 %
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const float step = e.mods.isShiftDown() ? 1.0f : 5.0f;
        const float delta = (w.deltaY != 0.0f ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
        if (delta != 0.0f)
            attachment.setValueAsCompleteGesture (juce::jlimit (0.0f, 100.0f, std::round (amount + (delta > 0.0f ? step : -step))));
    }

private:
    float valueAt (float x) const { return juce::jlimit (0.0f, 100.0f, x / std::max (1.0f, (float) getWidth()) * 100.0f); }
    void set (float v) { attachment.setValueAsPartOfGesture (juce::jlimit (0.0f, 100.0f, v)); }

    juce::RangedAudioParameter& parameter;
    juce::ParameterAttachment attachment;
    float amount = 35.0f, startValue = 0.0f, startX = 0.0f;
    int shownCircuit = 0;
    bool shownOn = false, dragging = false;
};

// The Válvula button with its name in the upper part: the Amount bar sits in the lower one.
class ValveButton : public juce::TextButton
{
public:
    static constexpr int barRoom = 11;
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto& lf = getLookAndFeel();
        lf.drawButtonBackground (g, *this, findColour (getToggleState() ? buttonOnColourId : buttonColourId), over, down);
        g.setColour (findColour (getToggleState() ? textColourOnId : textColourOffId));
        g.setFont (lf.getTextButtonFont (*this, 24));
        g.drawFittedText (getButtonText(), getLocalBounds().withTrimmedBottom (barRoom - 2).reduced (4, 0), juce::Justification::centred, 1, 1.0f);
    }
};
} // namespace

//==============================================================================
// MASTER in SALIDA: the valve (on, how much), the circuit, the limiter (LIMITER / DIRECT) and the gear that opens
// the whole panel (17-12-2026).
class NuevaUi::MasterSummary : public juce::Component
{
public:
    MasterSummary (ReanimaProcessor& p, std::function<void()> open) : proc (p)
    {
        auto& st = proc.apvts;
        valve.setClickingTogglesState (true);
        valve.setTooltip (Help::forParam (P::MstValveOn) + P::u8 (" La franja de abajo es su Amount (arrástrala); su color dice el circuito: Suave fucsia, Intenso ámbar, Denso verde."));
        attachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (st, P::defs()[(size_t) P::MstValveOn].id, valve));
        addAndMakeVisible (valve);
        amountBar.onShow = [this] { update (lastOpen); };
        addAndMakeVisible (amountBar);          // over the foot of the button: it takes the clicks there
        // the limiter (16-12-2026): True Peak or Directo, never both; a click on the lit one turns it off
        for (auto* mode : { &limiter, &direct })
            addAndMakeVisible (*mode);
        for (juce::TextButton* button : { (juce::TextButton*) &valve, &limiter.button, &direct.button })
        {
            button->setColour (juce::TextButton::buttonOnColourId, Theme::silver.withAlpha (0.22f));
            button->setColour (juce::TextButton::textColourOnId, Theme::text);
            button->setColour (juce::TextButton::textColourOffId, Theme::dim);
        }
        gear.onClick = std::move (open);
        addAndMakeVisible (gear);
        update (false);
    }

    void update (bool masterOpen)
    {
        lastOpen = masterOpen;
        // the name alone; Amount is the bar (its value shown here while the bar is touched)
        const auto valveText = amountBar.touched() ? "Amount " + juce::String (juce::roundToInt (amountBar.value())) + " %" : P::u8 ("Válvula");
        if (valve.getButtonText() != valveText)
            valve.setButtonText (valveText);
        const int circuit = juce::roundToInt (proc.paramValue (P::MstCircuit));
        amountBar.setLook (circuit, proc.paramValue (P::MstValveOn) > 0.5f);
        auto text = choicesOf (proc, P::MstCircuit)[circuit];
        if (circuit == 2)       // Denso's colour (the other circuits have none)
            text << P::u8 (" · ") << choicesOf (proc, P::MstColour)[juce::roundToInt (proc.paramValue (P::MstColour))];
        if (text != info)
        {
            info = text;
            repaint();
        }
        gear.setOpen (masterOpen);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (Theme::panelEdge);
        g.fillRect (0, 0, getWidth(), 1);
        g.setColour (Theme::silver);
        g.setFont (Theme::caps (11.5f));
        g.drawText ("MASTER", titleArea, juce::Justification::centred);
        g.setColour (Theme::dim);
        g.setFont (Theme::font (11.5f));
        g.drawFittedText (info, valve.getBounds().translated (0, valve.getHeight() + 1).withHeight (15), juce::Justification::centred, 1, 0.7f);
    }

    void resized() override
    {
        // the title and its gear side by side, the pair centred on the column
        const int textW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (Theme::caps (11.5f), "MASTER")) + 4;
        constexpr int gearSize = 22, gap = 5;
        const int x0 = (getWidth() - (textW + gap + gearSize)) / 2;
        titleArea = { x0, 6, textW, 20 };
        gear.setBounds (x0 + textW + gap, 5, gearSize, gearSize);
        auto r = getLocalBounds().withTrimmedTop (32);
        valve.setBounds (r.removeFromTop (32));
        amountBar.setBounds (valve.getBounds().removeFromBottom (ValveButton::barRoom).reduced (8, 0).withTrimmedBottom (2));
        r.removeFromTop (16);
        limiter.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        direct.setBounds (r.removeFromTop (24));
    }

private:
    ReanimaProcessor& proc;
    ValveButton valve;
    ValveAmountBar amountBar { proc.apvts };
    LimiterModeButton limiter { proc.apvts, P::LimiterTruePeak, "LIMITER" }, direct { proc.apvts, P::LimiterDirect, "DIRECT" };
    MasterGear gear;
    juce::Rectangle<int> titleArea;
    bool lastOpen = false;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> attachments;
    juce::String info;
};

//==============================================================================
// The correlation of L and R at the plugin's output (16-12-2026), under STEREO WIDTH: a bar from the centre (0), to the
// right in green when the sides move together (+1: mono), to the left in red when they move against each other (-1:
// they cancel summed to mono); near 0 (very different sides, or one side alone) amber. It reads the sound that
// leaves (ReanimaProcessor::correlationNow, ~300 ms), not the knob: narrowing does not make it look better than it is.
// In silence it goes out.
namespace
{
class CorrelationBar : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit CorrelationBar (ReanimaProcessor& p) : proc (p)
    {
        setComponentID ("corr-bar");
        setTooltip (P::u8 ("Correlación de fase de la salida (L y R), de -1 a +1 con el 0 en el centro. Verde, a la derecha: los dos "
                           "lados van juntos (+1 es mono): seguro al sumar a mono. Ámbar, cerca de 0: lados muy distintos (o un lado "
                           "solo), estéreo muy abierto. Rojo, a la izquierda: los lados van en contra; sumado a mono se cancela parte "
                           "del sonido. Mide lo que sale de verdad: lo que dejan Stereo Width, Graves mono y Mono, y MASTER. En silencio se apaga."));
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (3.0f, 3.5f);
        g.setColour (Theme::well);
        g.fillRoundedRectangle (r, 2.5f);
        g.setColour (Theme::panelEdge);
        g.drawRoundedRectangle (r, 2.5f, 1.0f);
        const float cx = r.getCentreX();
        if (active)
        {
            const float x = cx + 0.5f * (r.getWidth() - 2.0f) * shown;
            const auto colour = shown < 0.0f ? Theme::danger : shown < 0.3f ? juce::Colour (0xffffb347) : Theme::good;
            g.setColour (colour);
            g.fillRoundedRectangle (juce::Rectangle<float> (std::min (cx, x), r.getY() + 1.5f, std::max (1.5f, std::abs (x - cx)), r.getHeight() - 3.0f), 1.5f);
        }
        g.setColour (Theme::dim.withAlpha (active ? 0.9f : 0.4f));
        g.fillRect (juce::Rectangle<float> (cx - 0.5f, r.getY() - 1.5f, 1.0f, r.getHeight() + 3.0f));
    }

private:
    void timerCallback() override
    {
        if (! isVisible())
            return;
        const auto c = proc.correlationNow();
        // what is drawn moves at most a little each frame (no jitter), and snaps when it appears
        const float target = c.value;
        shown = active ? shown + (target - shown) * 0.35f : target;
        const bool nowActive = c.active;
        const int key = nowActive ? juce::roundToInt (shown * 200.0f) : 1000;
        active = nowActive;
        if (key != drawnKey)
        {
            drawnKey = key;
            repaint();
        }
    }

    ReanimaProcessor& proc;
    float shown = 0.0f;
    bool active = false;
    int drawnKey = -9999;
};

//==============================================================================
// The tuner of SALIDA (21-12-2026, the user): under the meter, what sounds and how in tune it is, at La = 440 Hz.
// No needle: the reading's colour says it (green in tune or very near, yellow a little off, orange more, red far off).
// One note: its name and its cents, from the output itself (YIN on what leaves, after MASTER); when the sound gives no
// clear pitch, from the note Reanima is playing. Several notes: the chord they make and its degree in the key in use
// (from the notes playing: exact, whatever the effects), coloured by how in tune they are.
class TunerStrip : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit TunerStrip (ReanimaProcessor& p) : proc (p)
    {
        setComponentID ("tuner");
        setTooltip (P::u8 ("Afinador de la salida (A = 440 Hz), en notación americana. Una nota: su nombre (A3, C#4...). Varias "
                           "notas: el acorde y su grado en la tonalidad (Am7 · vi7). El color dice la afinación: verde afinado (hasta "
                           "5 cents), amarillo un poco desviado (hasta 15), naranja más (hasta 30) y rojo muy desviado. Sin una nota "
                           "clara (ruido, percusión), no muestra nada."));
        startTimerHz (20);
    }

    ~TunerStrip() override { proc.tunerCapture.setWanted (false); }

    // How far off (cents, either way) gives each colour.
    static juce::Colour colourFor (float cents)
    {
        const float off = std::abs (cents);
        return off <= 5.0f ? Theme::good : off <= 15.0f ? Theme::warning : off <= 30.0f ? Theme::accent2 : Theme::danger;
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (2.0f, 2.0f);
        const bool on = reading.main.isNotEmpty();
        const auto colour = on && reading.hasCents ? colourFor (reading.cents) : Theme::text;
        g.setColour (Theme::well);
        g.fillRoundedRectangle (r, 5.0f);
        if (on && reading.hasCents)
        {
            g.setColour (colour.withAlpha (0.16f));
            g.fillRoundedRectangle (r, 5.0f);
        }
        g.setColour (on && reading.hasCents ? colour.withAlpha (0.8f) : Theme::panelEdge);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);

        // one line (21-12-2026, the user: the colour is enough, no cents): the note, or the chord and its degree
        const auto inner = r.reduced (4.0f, 2.0f).toNearestInt();
        if (! on)
        {
            g.setColour (Theme::dim);
            g.setFont (Theme::caps (9.5f));
            g.drawFittedText (P::u8 ("AFINADOR"), inner, juce::Justification::centred, 1, 0.7f);
            return;
        }
        g.setColour (colour);
        g.setFont (Theme::font (16.0f, true));
        const auto text = reading.degree.isNotEmpty() ? reading.main + P::u8 (" · ") + reading.degree : reading.main;
        g.drawFittedText (text, inner, juce::Justification::centred, 1, 0.6f);
    }

    // American names (21-12-2026, the user): C, C#, D... with Ableton's octaves (60 = C3).
    static juce::String noteName (int midi)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (names[((midi % 12) + 12) % 12]) + juce::String ((int) std::floor (midi / 12.0) - 2);
    }
    static juce::String chordName (const KeyDetect::Chord& c)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        if (c.root < 0)
            return {};
        juce::String s = juce::String (names[c.root % 12]) + KeyDetect::chordKinds()[(size_t) c.kind].suffix;
        if (c.bass >= 0 && c.bass != c.root)
            s << "/" << names[c.bass % 12];
        return s;
    }

private:
    struct Reading
    {
        juce::String main, degree;
        float cents = 0.0f;
        bool hasCents = false;
        bool operator!= (const Reading& o) const
        {
            return main != o.main || degree != o.degree || hasCents != o.hasCents || juce::roundToInt (cents) != juce::roundToInt (o.cents);
        }
    };

    void timerCallback() override
    {
        const bool showing = isShowing();
        proc.tunerCapture.setWanted (showing);
        if (! showing)
            return;
        if (keyTicks-- <= 0)
        {
            keyTicks = 10;
            const auto k = proc.keyInUse();
            keyRoot = k.doubtful ? -1 : k.root;     // a degree only in a key Reanima is sure of
        }

        const double now = juce::Time::getMillisecondCounterHiRes();
        Reading next;
        if (measure (next, now))
        {
            // the cents settle (no flicker); a new note or chord shows at once
            if (reading.main == next.main && reading.hasCents && next.hasCents)
                next.cents = reading.cents + (next.cents - reading.cents) * 0.4f;
            lastHeard = now;
        }
        else if (now - lastHeard < 400.0)
            next = reading;         // a short gap (between two notes, a pause of the arp) keeps the last reading
        if (next != reading)
        {
            reading = next;
            repaint();
        }
    }

    // What sounds now. False: nothing to read.
    bool measure (Reading& out, double now)
    {
        // the notes Reanima is playing (as the voices move them: key, Snap a C, Transponer, Fino)
        std::vector<int> keys;
        std::vector<float> sureCents;
        float single = -1.0f;
        bool singleSure = false;
        LiveTelemetry::Frame f;
        if (proc.engine.live.read (f) && f.stampMs > 0.0 && now - f.stampMs < 250.0)
            for (int i = 0; i < std::min (f.notes, LiveTelemetry::Frame::maxNotes); ++i)
            {
                const auto& n = f.note[(size_t) i];
                if (n.ampLevel < 0.03f)
                    continue;
                const int key = juce::roundToInt (n.sounding);
                if (std::find (keys.begin(), keys.end(), key) == keys.end())
                    keys.push_back (key);
                if (n.sure != 0)
                    sureCents.push_back ((n.sounding - (float) key) * 100.0f);
                single = n.sounding;
                singleSure = n.sure != 0;
            }

        // several notes: the chord and its degree
        if (keys.size() >= 2)
        {
            std::sort (keys.begin(), keys.end());
            const auto chord = KeyDetect::chordFromNotes (keys);
            out.main = chordName (chord);
            if (out.main.isEmpty())
            {
                juce::StringArray names;
                for (size_t i = 0; i < std::min<size_t> (keys.size(), 3); ++i)
                    names.add (noteName (keys[i]));
                out.main = names.joinIntoString (P::u8 (" · "));
            }
            else if (keyRoot >= 0)
                out.degree = chord.degreeIn (keyRoot);
            if (! sureCents.empty())
            {
                float sum = 0.0f;
                for (auto c : sureCents)
                    sum += c;
                out.cents = sum / (float) sureCents.size();
                out.hasCents = true;
            }
            return true;
        }

        // one note (or a sound Reanima does not name): the pitch of what leaves
        std::array<float, window> x {};
        const double rate = proc.tunerCapture.read (x.data(), window);
        double squares = 0.0;
        for (auto v : x)
            squares += (double) v * v;
        if (squares / window > 1.0e-6)          // above -60 dB
        {
            const auto [hz, aperiodicity] = SampleAnalysis::pitchOf (x.data(), window, rate);
            if (aperiodicity < 0.2f && hz >= 30.0f && hz <= 2000.0f)
            {
                const float midi = 69.0f + 12.0f * std::log2 (hz / 440.0f);
                int note = juce::roundToInt (midi);
                // the octave YIN may get wrong: the note Reanima plays says which, the sound says how in tune
                if (singleSure && note != juce::roundToInt (single) && (note - juce::roundToInt (single)) % 12 == 0)
                    note = juce::roundToInt (single);
                out.main = noteName (note);
                out.cents = (midi - (float) juce::roundToInt (midi)) * 100.0f;
                out.hasCents = true;
                return true;
            }
        }
        if (single >= 0.0f && singleSure)
        {
            const int note = juce::roundToInt (single);
            out.main = noteName (note);
            out.cents = (single - (float) note) * 100.0f;
            out.hasCents = true;
            return true;
        }
        return false;
    }

    static constexpr int window = 2048;     // ~170 ms at 12 kHz: down to 30 Hz with room
    ReanimaProcessor& proc;
    Reading reading;
    double lastHeard = 0.0;
    int keyRoot = 0, keyTicks = 0;
};
}

//==============================================================================
// A small gear (the font has no ⚙): SIDECHAIN's settings, beside its source in MATRIZ.
namespace
{
class GearButton : public juce::Button
{
public:
    GearButton() : juce::Button ("Sidechain") {}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        const bool on = getToggleState();
        g.setColour (Theme::lift (on ? Theme::pink.withAlpha (0.2f) : Theme::panelTop, over ? 0.15f : 0.0f).darker (down ? 0.2f : 0.0f));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (on ? Theme::pink.withAlpha (0.7f) : Theme::lift (Theme::panelEdge, 0.3f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        const auto c = r.getCentre();
        const float outer = std::min (r.getWidth(), r.getHeight()) * 0.36f, inner = outer * 0.72f;
        juce::Path gear;
        constexpr int teeth = 8;
        for (int t = 0; t < teeth; ++t)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) t / (float) teeth;
            juce::Path tooth;
            tooth.addRectangle (-outer * 0.2f, -outer, outer * 0.4f, outer * 0.5f);
            tooth.applyTransform (juce::AffineTransform::rotation (a).translated (c.x, c.y));
            gear.addPath (tooth);
        }
        gear.addEllipse (c.x - inner, c.y - inner, inner * 2.0f, inner * 2.0f);
        g.setColour (on || over ? Theme::text : Theme::silver);
        g.fillPath (gear);
        g.setColour (on ? Theme::pink.withAlpha (0.2f).overlaidWith (Theme::panel) : Theme::panelTop);
        g.fillEllipse (c.x - inner * 0.42f, c.y - inner * 0.42f, inner * 0.84f, inner * 0.84f);
    }
};
} // namespace

//==============================================================================
// The tabs of MOVIMIENTO's LFO block, on its title line: LFO 1 · 2 · 3 in their colours, the one shown lit, a dot on
// those a row of MATRIZ uses.
class NuevaUi::LfoTabs : public juce::Component, public juce::SettableTooltipClient
{
public:
    LfoTabs (NuevaUi& o, ReanimaProcessor& p) : owner (o), proc (p)
    {
        setTooltip (P::u8 ("Los tres LFO: elige cuál ver. El punto marca los que mueven algo en la MATRIZ. "
                           "Arrastra la ficha de la derecha sobre un mando para conectarlo."));
    }

    void update()
    {
        std::array<bool, 3> now {};
        for (int slot = 0; slot < P::numSlots; ++slot)
        {
            const int base = P::slotBase (slot);
            const int src = (int) proc.paramValue (base);
            if (src >= P::SrcLfo1 && src <= P::SrcLfo3 && (int) proc.paramValue (base + 1) != P::DstNone)
                now[(size_t) (src - P::SrcLfo1)] = true;
        }
        if (now != used)
        {
            used = now;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const float w = (float) getWidth() / 3.0f;
        for (int i = 0; i < 3; ++i)
        {
            const auto colour = colourOf (i);
            auto r = juce::Rectangle<float> (w * (float) i, 0.0f, w, (float) getHeight()).reduced (2.0f, 1.0f);
            const bool on = i == owner.lfoShown();
            if (on)
            {
                g.setColour (colour.withAlpha (0.16f));
                g.fillRoundedRectangle (r, 5.0f);
                g.setColour (colour.withAlpha (0.55f));
                g.drawRoundedRectangle (r, 5.0f, 1.0f);
            }
            g.setColour (on ? Theme::text : Theme::dim);
            g.setFont (Theme::caps (12.0f));
            const auto text = "LFO " + juce::String (i + 1);
            g.drawText (text, r, juce::Justification::centred);
            if (used[(size_t) i])
            {
                const float textW = juce::GlyphArrangement::getStringWidth (Theme::caps (12.0f), text);
                g.setColour (colour);
                g.fillEllipse (r.getCentreX() + textW * 0.5f + 5.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f);
            }
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        owner.showLfo (juce::jlimit (0, 2, (int) ((float) e.x / ((float) getWidth() / 3.0f))));
    }

    juce::Colour colourOf (int i) const { return i == 0 ? Theme::violet : i == 1 ? Theme::teal : Theme::warning; }

private:
    NuevaUi& owner;
    ReanimaProcessor& proc;
    std::array<bool, 3> used {};
};

//==============================================================================
// MATRIZ's rows in use, and the first free one, one under the other in the list (it scrolls past what fits).
class NuevaUi::MatrixList : public juce::Component
{
public:
    static constexpr int rowHeight = 52, rowGap = 6;
    std::vector<MatrixRow*> rows;

    // the rows to show now; true when that changed
    bool choose()
    {
        std::vector<MatrixRow*> wanted;
        bool freeShown = false;
        for (auto* r : rows)
        {
            if (r->inUse())
                wanted.push_back (r);
            else if (! freeShown)
            {
                wanted.push_back (r);
                freeShown = true;
            }
        }
        if (wanted == shown && ! stale)
            return false;
        stale = false;
        shown = wanted;
        for (auto* r : rows)
            r->setVisible (std::find (shown.begin(), shown.end(), r) != shown.end());
        return true;
    }
    int used() const
    {
        return (int) std::count_if (rows.begin(), rows.end(), [] (MatrixRow* r) { return r->inUse(); });
    }
    void layout (int width)
    {
        setSize (width, std::max (rowHeight, (int) shown.size() * (rowHeight + rowGap) - rowGap));
        int y = 0;
        for (auto* r : shown)
        {
            r->setBounds (0, y, width, rowHeight);
            y += rowHeight + rowGap;
        }
    }

    bool stale = true;          // the rows just arrived: shown again whatever was chosen

private:
    std::vector<MatrixRow*> shown;
};


//==============================================================================
NuevaUi::NuevaUi (ReanimaEditor& editor, ReanimaProcessor& p) : ed (editor), proc (p), presetBar (p)
{
    auto& st = proc.apvts;
    setWantsKeyboardFocus (true);

    // the header: the preset, the sample, the key, the engine
    addAndMakeVisible (presetBar);
    loadButton.setTooltip (P::u8 ("Abre un archivo de audio. También puedes arrastrarlo sobre la ventana."));
    keysButton.setComponentID ("keys-panel");          // the guide of GENERADOR points at it when the keyboard is closed
    loadButton.setColour (juce::TextButton::textColourOffId, Theme::text);
    loadButton.onClick = [this] { ed.openFileChooser(); };
    addAndMakeVisible (loadButton);
    browseButton.setTooltip (ed.browseButton.getTooltip());
    browseButton.onClick = [this] { ed.showBrowser (browseButton.getToggleState()); };
    addAndMakeVisible (browseButton);
    clipButton.setComponentID ("liveClip");
    clipButton.onClick = [this] { loadLiveClip(); };
    addChildComponent (clipButton);
    updateLiveClip();
    sampleName.setFont (Theme::font (14.0f, true));
    sampleNote.setFont (Theme::font (11.5f));
    for (auto* l : { &sampleName, &sampleNote })
    {
        l->setBorderSize ({});
        l->setMinimumHorizontalScale (0.7f);
        l->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (*l);
    }
    snapToggle = std::make_unique<Toggle> (st, P::SnapC, "Snap a C");
    snapToggle->button.onClick = [this] { proc.setSnapPreference (snapToggle->button.getToggleState()); ed.updateSampleInfo(); };
    snapToggle->button.setTooltip (ed.snapToggle->button.getTooltip());
    Section::tintWith (*snapToggle, Theme::accent);
    addAndMakeVisible (*snapToggle);
    keyChip = std::make_unique<KeyChip> (*this, proc);
    addAndMakeVisible (*keyChip);
    engineChoice = std::make_unique<Choice> (st, P::Engine, false);
    Section::tintWith (*engineChoice, Theme::accent);
    addAndMakeVisible (*engineChoice);
    engineChip = std::make_unique<EngineChip> (proc);
    addAndMakeVisible (*engineChip);
    autoEngine = std::make_unique<AutoEngine>();
    addAndMakeVisible (*autoEngine);

    // the tabs and their pages
    for (int i = 0; i < numPages; ++i)
    {
        tabs[(size_t) i] = std::make_unique<Tab> (*this, i, st);
        addAndMakeVisible (*tabs[(size_t) i]);
        pages[(size_t) i] = std::make_unique<Page>();
        addChildComponent (*pages[(size_t) i]);
    }

    // what is done on every page: undo, redo, the keyboard, help
    undoButton.setTooltip (ed.undoButton.getTooltip());
    redoButton.setTooltip (ed.redoButton.getTooltip());
    undoButton.onClick = [this] { proc.undo(); };
    redoButton.onClick = [this] { proc.redo(); };
    keysButton.setTooltip (ed.keysButton.getTooltip());
    keysButton.onClick = [this] { ed.toggleKeysPanel(); };
    helpButton.setTooltip (P::u8 ("Ayuda: el tour de bienvenida, la guía rápida, la guía de cada página, el calibrado del teclado MIDI y "
                                  "el registro de errores (un punto rojo avisa de que hay una incidencia nueva). Con una guía abierta, la cierra."));
    helpButton.setColour (juce::TextButton::buttonColourId, Theme::accent.withAlpha (0.3f));
    helpButton.onClick = [this] { ed.showHelpMenu (helpButton); };
    for (auto* b : { &undoButton, &redoButton, &helpButton })
    {
        b->setColour (juce::TextButton::textColourOffId, Theme::text);
        addAndMakeVisible (b);
    }
    addAndMakeVisible (keysButton);
    addChildComponent (logDot);

    // SALIDA, with MASTER's summary and the size
    rail = std::make_unique<Section> ("SALIDA", Theme::silver);
    rail->row (74);
    rail->add (std::make_unique<Knob> (st, P::Volume));
    rail->row();
    meter = &rail->add (std::make_unique<OutputMeter>());
    // the tuner of what leaves, under its meter (21-12-2026)
    rail->row (40);
    rail->add (std::make_unique<TunerStrip> (proc));
    // (17-12-2026) in the order of the signal: STEREO WIDTH, then Graves mono (the lows mono however wide), Mono; the
    // correlation bar under the three, the reading of what they leave together
    rail->row (64);
    rail->add (std::make_unique<Knob> (st, P::Width));
    rail->row (64);
    rail->add (std::make_unique<Knob> (st, P::MonoBass));
    rail->row (26);
    rail->add (std::make_unique<Toggle> (st, P::MonoOut));
    rail->row (16);
    rail->add (std::make_unique<CorrelationBar> (proc));
    rail->row (8);
    rail->row (136);
    summary = &rail->add (std::make_unique<MasterSummary> (proc, [this] { showMaster (! masterOpen()); }));
    rail->row (10);
    rail->row (24);
    sizeButton = &rail->add (std::make_unique<juce::TextButton> ("100 %"));
    sizeButton->setTooltip (ed.sizeButton->getTooltip());
    sizeButton->setColour (juce::TextButton::textColourOffId, Theme::dim);
    sizeButton->onClick = [this] { ed.showSizeMenu (sizeButton); };
    addAndMakeVisible (*rail);

    // MASTER's whole panel, over the page
    backdrop.clicked = [this] { showMaster (false); };
    addChildComponent (backdrop);
    master = std::make_unique<MasterPanel> (proc);
    auto& close = master->addToTitle (std::make_unique<juce::TextButton> (P::u8 ("✕ cerrar")), 78);
    close.setColour (juce::TextButton::textColourOffId, Theme::text);
    close.setTooltip (P::u8 ("Cierra el MASTER (también con Esc o con un clic fuera)."));
    close.onClick = [this] { showMaster (false); };
    addChildComponent (*master);

    editButton.setClickingTogglesState (true);
    editButton.setTooltip (P::u8 ("Editar: la onda se convierte en el editor del sample (recortar, borrar, copiar, invertir, fundidos, "
                                  "normalizar, bucle sin costura, EXPORTAR) y debajo salen RECORTE Y NIVEL, BUCLE y ENVOLVENTE DE PITCH. "
                                  "La ENVOLVENTE se queda a la vista. Otro clic vuelve a la onda."));
    editButton.setColour (juce::TextButton::buttonOnColourId, Theme::accent.withAlpha (0.35f));
    editButton.setColour (juce::TextButton::textColourOnId, Theme::text);
    editButton.setColour (juce::TextButton::textColourOffId, Theme::accent);
    editButton.onClick = [this] { layoutSound (soundEngine); };
    pages[Sonido]->addAndMakeVisible (editButton);

    // MOVIMIENTO's MATRIZ: its switch, how many rows are in use, every source to drag, and the list
    matrix = std::make_unique<Section> (P::u8 ("MATRIZ"), Theme::silver);
    matrix->addToTitle (std::make_unique<SectionPower> (st, P::SecMatrix), 20);
    {
        auto count = std::make_unique<juce::Label>();
        count->setFont (Theme::font (11.5f));
        count->setColour (juce::Label::textColourId, Theme::dim);
        count->setJustificationType (juce::Justification::centredRight);
        matrixCount = &matrix->addToTitle (std::move (count), 70);
    }
    // the sources in two lines, Sidechain last with its ⚙ (its settings, in a small window); the first line keeps that room
    // empty so that the chips stay in columns
    // 16-12-2026: each column as wide as the longer of its two names needs (the chips stay in columns; at 80 % no name
    // squeezed): «LFO 2 / Macro 1» narrow, «Mod Wheel / Sidechain» wide
    constexpr float gearWeight = 0.3f;
    std::vector<int> lineOne, lineTwo;
    for (int src = 1; src < 9; ++src)
        lineOne.push_back (src);
    for (int src = 9; src < P::NumSources; ++src)
        if (src != P::SrcSidechain)
            lineTwo.push_back (src);
    lineTwo.push_back (P::SrcSidechain);
    std::vector<float> columnWeight;
    {
        const auto chipFont = juce::FontOptions (13.0f, juce::Font::bold);
        const auto need = [&chipFont] (int src) { return juce::GlyphArrangement::getStringWidth (chipFont, P::choicesOf (P::M1Src)[src]) + 14.0f; };
        float sum = 0.0f;
        for (size_t k = 0; k < lineOne.size(); ++k)
        {
            columnWeight.push_back (std::max (need (lineOne[k]), k < lineTwo.size() ? need (lineTwo[k]) : 0.0f));
            sum += columnWeight.back();
        }
        for (auto& w : columnWeight)
            w *= (float) columnWeight.size() / sum;        // around 1 each, as before
    }
    matrix->row (22);
    for (size_t k = 0; k < lineOne.size(); ++k)
        matrix->add (std::make_unique<ModSourceChip> (lineOne[k]), columnWeight[k]);
    matrix->add (std::make_unique<juce::Component>(), gearWeight);
    matrix->row (22);
    for (size_t k = 0; k < lineTwo.size(); ++k)
        matrix->add (std::make_unique<ModSourceChip> (lineTwo[k]), k < columnWeight.size() ? columnWeight[k] : 1.0f);
    {
        auto gear = std::make_unique<GearButton>();
        gear->setTooltip (P::u8 ("SIDECHAIN: cómo se oye la entrada lateral (Respuesta, Sensibilidad, Ataque, Release) y lo que da ahora. "
                                 "Elige la fuente «Sidechain» en una fila para que mueva algo."));
        gear->setComponentID ("nueva:sidechain");
        gear->onClick = [this] { showSidechain (! sidechainOpen()); };
        sidechainButton = &matrix->add (std::move (gear), gearWeight);
    }
    matrix->row();
    matrixView = &matrix->add (std::make_unique<juce::Viewport>());
    matrixView->setScrollBarsShown (true, false);
    matrixView->setScrollBarThickness (8);
    matrixList = std::make_unique<MatrixList>();
    matrixView->setViewedComponent (matrixList.get(), false);
    pages[Movimiento]->addChildComponent (*matrix);
    lfoTabs = std::make_unique<LfoTabs> (*this, proc);
    pages[Movimiento]->addChildComponent (*lfoTabs);
    sideBackdrop.shade = juce::Colour (0x5005060a);
    sideBackdrop.clicked = [this] { showSidechain (false); };
    pages[Movimiento]->addChildComponent (sideBackdrop);

    setPage (Sonido);
    updateSummaries();
    keyChip->update();
    engineChip->update();
    autoEngine->update();
    refresh();
}

NuevaUi::~NuevaUi() = default;

void NuevaUi::setEditing (bool on)
{
    editButton.setToggleState (on, juce::dontSendNotification);
    layoutSound (soundEngine);
}

void NuevaUi::soundPanelsArrived()
{
    // the main knobs of ENVOLVENTE (Ataque, Decay, Sustain, Release) larger than the row under them
    ed.ampPanel->setRowWeight (1, 1.45f);
    ed.ampPanel->setRowWeight (2, 0.8f);
    ed.waveform.setLeftInset (84);
    editButton.toFront (false);
}

void NuevaUi::motionPanelsArrived()
{
    matrix->setVisible (true);
    matrixList->rows = ed.matrixRows;
    matrixList->stale = true;
    for (auto* r : ed.matrixRows)
    {
        r->setCompact (true);
        matrixList->addChildComponent (*r);
    }
    // the panels laid out for this page. FILTRO: its menus and curve at the left; the main knobs on a line (Frecuencia,
    // Resonancia, Drive, Morph, Dry/Wet, Env 2), the ones used less on a lower line under them (Keytrack, Follower and
    // its times). ENV 2 and the LFO: the drawing on top, wide.
    ed.filterPanel->setSideColumn (230, 2);
    const auto itemOf = [this] (int param)
    {
        for (size_t k = 0; auto* c = ed.filterPanel->itemAt (2, k); ++k)
            if (c->getComponentID() == "p:" + juce::String (param))
                return (int) k;
        return -1;
    };
    if (! filterReordered)
    {
        filterKeyItem = itemOf (P::FltKey);
        filterEnvItem = itemOf (P::FltEnvAmt);
        if (filterKeyItem >= 0 && filterEnvItem >= 0)
        {
            ed.filterPanel->swapItems (2, (size_t) filterKeyItem, (size_t) filterEnvItem);
            filterReordered = true;
        }
    }
    if (filterReordered)
        ed.filterPanel->setBreakBefore (2, (size_t) filterEnvItem, true);        // Keytrack, after the swap
    ed.filterPanel->setLaterLineScale (2, 0.72f);
    ed.filterPanel->setRowHeight (2, 96);
    for (auto* lfo : ed.lfoPanels)
        lfo->setTitle ({});          // the tabs are its title
    lfoTabs->setVisible (true);
    lfoTabs->update();
    ed.sidechainPanel->setSideColumn (200, 2);
    ed.sidechainNote->setVisible (true);
    ed.sidechainPanel->setVisible (false);
    sideBackdrop.setVisible (false);
    showLfo (lfoIndex);
    updateMatrixList();
    layoutMotion();
}

void NuevaUi::updateMatrixList()
{
    if (matrixList->rows.empty())
        return;
    const bool changed = matrixList->choose();
    rowsShown = (int) std::count_if (matrixList->rows.begin(), matrixList->rows.end(), [] (MatrixRow* r) { return r->isVisible(); });
    const auto text = juce::String (matrixList->used()) + " de " + juce::String ((int) matrixList->rows.size());
    if (matrixCount->getText() != text)
        matrixCount->setText (text, juce::dontSendNotification);
    if (changed)
        matrixList->layout (matrixView->getMaximumVisibleWidth());
    // switched off, the rows are seen through (they still work)
    matrixView->setAlpha (proc.paramValue (P::SecMatrix) > 0.5f ? 1.0f : 0.45f);
}

void NuevaUi::layoutMotion()
{
    if (ed.filterPanel->getParentComponent() != pages[Movimiento].get())
        return;
    const int x0 = 8, top = 6, bottom = pageArea().getHeight() - 6;
    constexpr int gap = 8, leftW = 672, filterH = 236;
    const int rightX = x0 + leftW + gap, rightW = pageArea().getWidth() - 8 - rightX;
    const auto place = [] (Section* s, juce::Rectangle<int> r)
    {
        s->setBounds (r);
        s->resized();
    };
    // FILTRO wide on top; under it ENV 2 and the LFO block (its three LFOs in one place, one shown) side by side
    place (ed.filterPanel, { x0, top, leftW, filterH });
    const int gridY = top + filterH + gap, cellW = (leftW - gap) / 2;
    place (ed.env2Panel, { x0, gridY, cellW, bottom - gridY });
    const juce::Rectangle<int> lfoArea { x0 + cellW + gap, gridY, leftW - cellW - gap, bottom - gridY };
    for (auto* lfo : ed.lfoPanels)
        place (lfo, lfoArea);
    // the tabs on the block's title line, after its colour mark and before its chip
    lfoTabs->setBounds (lfoArea.getX() + 18, lfoArea.getY() + 4, lfoArea.getWidth() - 18 - 70 - 9 - 8, 24);
    lfoTabs->toFront (false);
    // MATRIZ tall at the right (SIDECHAIN is in its ⚙ now), MACROS and EXPRESIÓN MIDI under it
    constexpr int middleH = 250;
    const int matrixH = bottom - top - middleH - gap;
    place (matrix.get(), { rightX, top, rightW, matrixH });
    // (EXPRESIÓN MIDI a little wider than MACROS: its four lanes' names, PRESIÓN and VIBRATO, whole at 80 %)
    const int middleY = top + matrixH + gap, halfW = (rightW - gap) * 9 / 20;
    place (ed.macrosPanel, { rightX, middleY, halfW, middleH });
    place (ed.expressionPanel, { rightX + halfW + gap, middleY, rightW - halfW - gap, middleH });
    // SIDECHAIN's window, under its ⚙, inside MATRIZ's column
    constexpr int sideW = 470, sideH = 300;
    sideBackdrop.setBounds (pages[Movimiento]->getLocalBounds());
    const auto gearAt = sidechainButton != nullptr ? pages[Movimiento]->getLocalArea (matrix.get(), sidechainButton->getBounds())
                                                   : juce::Rectangle<int> { rightX + rightW, top + 60, 0, 0 };
    place (ed.sidechainPanel, { juce::jlimit (rightX, rightX + rightW - sideW, gearAt.getRight() - sideW), gearAt.getBottom() + 6, sideW, sideH });
    matrixList->layout (matrixView->getMaximumVisibleWidth());
}

void NuevaUi::generatorPanelsArrived()
{
    layoutGenerator();
}

void NuevaUi::layoutGenerator()
{
    if (ed.keyPanel == nullptr || ed.keyPanel->getParentComponent() != pages[Generador].get())
        return;
    const int x0 = 8, top = 6, bottom = pageArea().getHeight() - 6;
    constexpr int gap = 8, leftW = 430, keyH = 200, detectH = 186;     // (its last line, the degrees of PROGRESIÓN, whole: 29-12-2026)
    const auto place = [] (Section* s, juce::Rectangle<int> r)
    {
        s->setBounds (r);
        s->resized();
    };
    // TONALIDAD and DETECCIÓN above CHD, which takes the rest of the height; ARPEGIADOR · SECUENCIADOR at the right
    place (ed.keyPanel, { x0, top, leftW, keyH });
    place (ed.detectPanel, { x0, top + keyH + gap, leftW, detectH });
    const int chdY = top + keyH + gap + detectH + gap;
    place (ed.chdSection, { x0, chdY, leftW, bottom - chdY });
    const int arpX = x0 + leftW + gap;
    place (ed.arpSection, { arpX, top, pageArea().getWidth() - 8 - arpX, bottom - top });
}

void NuevaUi::fxPanelsArrived()
{
    layoutFx();
}

void NuevaUi::layoutFx()
{
    if (ed.fxPage.getParentComponent() != pages[Efectos].get() || ed.nuevaStepFx == nullptr)
        return;
    const int x0 = 8, top = 6, w = pageArea().getWidth() - 16, bottom = pageArea().getHeight() - 6;
    constexpr int chainsH = 372, gap = 8;
    ed.fxPage.setInlineBounds ({ x0, top, w, chainsH });
    // FX's switch dims the chains; STEP FX has its own
    pages[Efectos]->coverArea = ed.fxPage.getBounds().expanded (2);
    pages[Efectos]->resized();
    ed.nuevaStepFx->setBounds (x0, top + chainsH + gap, w, bottom - top - chainsH - gap);
    ed.nuevaStepFx->resized();
    ed.stepFxGrid->setBounds (ed.nuevaStepFxRoom->getBounds());
}

// Seen in the Nueva: it and everything holding it up to the Nueva visible.
bool NuevaUi::shown (juce::Component* c) const
{
    if (c == nullptr || ! isParentOf (c))
        return false;
    for (auto* at = c; at != nullptr && at != this; at = at->getParentComponent())
        if (! at->isVisible())
            return false;
    return true;
}

juce::Rectangle<int> NuevaUi::card (const juce::String& name)
{
    if (name == "preset") return presetCard;
    if (name == "sample") return sampleCard;
    if (name == "key")    return keyCard;
    if (name == "engine") return engineCard;
    return {};
}

// The welcome tour (16-12-2026, the Nueva's): where things are, nothing more. The quick guide teaches by doing; the
// guides of the pages go deeper. 08-12-2026: the story of the tour, a line for each place (the sample is a soul
// Reanima brings back to life).
std::vector<GuideOverlay::Step> NuevaUi::tourSteps()
{
    using Step = GuideOverlay::Step;
    const auto fixed = [] (juce::Rectangle<int> r) { return [r] { return r; }; };
    const auto area = [this] (juce::Component* c)
    {
        return [this, c] { return shown (c) ? getLocalArea (c, c->getLocalBounds()) : juce::Rectangle<int>(); };
    };
    const auto pageRect = [this] { return pageArea(); };
    const auto tabFocus = [this] (int i)
    {
        return [this, i] { return std::vector<juce::Rectangle<int>> { tabs[(size_t) i]->getBounds() }; };
    };
    std::vector<Step> steps {
        { "Bienvenido a Reanima", P::u8 ("Cada sample tiene un alma, y Reanima la trae de vuelta convertida en un instrumento. En un minuto: dónde está cada cosa. "
                                         "Puedes cerrar este tour cuando quieras; el botón ? lo vuelve a abrir."), {}, -1 },
        { "Presets y dado", P::u8 ("Los presets por categorías y por etiquetas que se aplican a tu sample, ♥ FAVS con tus favoritos, el disquete para guardar "
                                   "y el dado para un sonido al azar, con su riesgo (Suave, Musical, Salvaje) a la izquierda."), fixed (presetCard), -1 },
        { "Tu sample", P::u8 ("Cargar, el explorador de samples (carpeta), el nombre y la nota del sample, y Snap a C para afinarlo al Do. "
                                      "Con MASTER LINK en tu proyecto de Ableton Live sale además Clip de Live, que carga el clip de audio seleccionado."), fixed (sampleCard), -1 },
        { "Tonalidad", P::u8 ("La tonalidad en uso, siempre a la vista. Un clic para cambiar tónica y escala, SYNC DAW o abrir su panel en GENERADOR."),
          fixed (keyCard), -1 },
        { "El motor", P::u8 ("Seis formas de rehacer el sample: A · Reconstrucción, B · Reenvolvente, C · Resíntesis, D · Híbrido, "
                             "E · Granular y F · Drone Maker. Sugerido dice cuál se acerca más a tu sample, y Auto lo pone solo al cargar."), fixed (engineCard), -1 } };
    steps[2].motto = P::u8 ("Esto es el alma: el sonido que vas a traer de vuelta.");
    steps[4].motto = P::u8 ("El ritual: de qué forma vuelve a la vida.");

    const char* pageText[] = {
        "SONIDO: la onda del sample, el motor, el timbre, la envolvente y la voz. Aquí se decide cómo suena.",
        "MOVIMIENTO: el filtro, ENV 2, los tres LFO, la MATRIZ, las macros y la expresión de tu teclado. Arrastra una ficha de la MATRIZ sobre un mando para conectarla.",
        "GENERADOR: la tonalidad y lo que se detecta, los acordes (CHD) y el arpegiador o secuenciador. Con CHD encendido, el teclado de abajo enseña sus botones y grados.",
        "FX: la cadena MAIN y dos buses en paralelo, en columnas; el editor del efecto se abre en su ranura." };
    const char* pageMotto[] = { "Aquí vive el alma: el sonido que vas a traer de vuelta.", "Su carácter y su respiración.",
                                "Que vuelva a hablar: acordes y frases.", "Su aura: el espacio que la envuelve." };
    for (int i = 0; i < numPages; ++i)
    {
        Step s { P::u8 (tabInfo[i].name), P::u8 (pageText[i]), pageRect, i };
        s.focus = tabFocus (i);
        s.motto = P::u8 (pageMotto[i]);
        steps.push_back (std::move (s));
        if (i == Sonido)
        {
            Step edit { "Editar", P::u8 ("Convierte la onda en el editor del sample, en esta misma página: recorta, funde y haz bucles sin tocar el archivo original. "
                                         "Otro clic vuelve a la onda."),
                        area (&editButton), Sonido };
            edit.motto = P::u8 ("Preparar el cuerpo: lo que sobra se queda en la tumba.");
            steps.push_back (std::move (edit));
        }
        if (i == Movimiento)
        {
            steps.push_back ({ P::u8 ("LFO 1 · 2 · 3"), P::u8 ("Los tres LFO en un solo bloque: sus pestañas eligen cuál ver. Un punto marca los que mueven algo en la MATRIZ."),
                               area (lfoTabs.get()), Movimiento });
            Step m { "MATRIZ", P::u8 ("Conecta lo que se mueve (LFO, velocidad, ruedas, azar...) con lo que quieres mover: las conexiones en uso, una fila libre y "
                                      "todas las fuentes. El ⚙ junto a Sidechain abre sus ajustes."),
                     area (matrix.get()), Movimiento };
            m.motto = P::u8 ("Su respiración: lo que se mueve y lo que mueve.");
            steps.push_back (std::move (m));
        }
        if (i == Efectos)
        {
            Step step { "STEP FX", P::u8 ("Tres carriles de pasos que mueven a ritmo filtros, volumen, panorama, color, modulación, repeticiones, ecos y reverb. "
                                          "Arriba, su interruptor, Inicio y los patrones; a la derecha, el pad XY."),
                        area (ed.nuevaStepFx.get()), Efectos };
            step.motto = P::u8 ("Su pulso: el ritmo al que late.");
            steps.push_back (std::move (step));
        }
    }
    Step out { "SALIDA", P::u8 ("Volumen (empieza en -6 dB), su medidor y el afinador (su color dice si está afinado), Stereo Width, Graves mono y Mono, y bajo los tres la barra de fase. "
                                "Debajo, MASTER: la válvula (su color dice el circuito) y el limitador, LIMITER o DIRECT; "
                                "el engranaje junto a MASTER abre todos sus mandos. El porcentaje cambia el tamaño de la ventana."),
               area (rail.get()), -1 };
    out.motto = P::u8 ("El despertar: el último paso antes de que vuelva a la vida.");
    steps.push_back (std::move (out));
    steps.push_back ({ P::u8 ("Cómo seguir"), P::u8 ("? abre la Guía rápida (tu primer sonido, haciendo), la guía de cada página el calibrado de tu teclado MIDI y el Modo día (fondo claro). "
                                                    "El interruptor junto al nombre de MOVIMIENTO, GENERADOR y FX apaga esa parte (sus controles siguen funcionando). "
                                                    "Deshacer recupera cualquier cambio; el botón del teclado abre el teclado bajo la ventana."),
                       [this] { return undoButton.getBounds().getUnion (helpButton.getBounds()); }, -1 });
    return steps;
}

// The quick guide (30-11-2026; 16-12-2026 in the Nueva): your first sound, by doing. Each step says what to do and what
// you will hear; the welcome tour only says where things are, the guides of the pages go deeper.
std::vector<GuideOverlay::Step> NuevaUi::quickSteps()
{
    using Step = GuideOverlay::Step;
    const auto fixed = [] (juce::Rectangle<int> r) { return [r] { return r; }; };
    const auto of = [this] (juce::Component* c)
    {
        return [this, c] { return shown (c) ? getLocalArea (c, c->getLocalBounds()) : juce::Rectangle<int>(); };
    };
    const auto pageRect = [this] { return pageArea(); };
    std::vector<Step> steps;
    const auto doing = [&steps] (const char* title, const char* text, std::function<juce::Rectangle<int>()> target, int tab,
                                 const char* action, const char* expect)
    {
        Step s { P::u8 (title), P::u8 (text), std::move (target), tab };
        s.action = P::u8 (action);
        s.expect = P::u8 (expect);
        steps.push_back (std::move (s));
    };
    doing ("Guía rápida: tu primer sonido", "Once pasos cortos, cada uno con algo que hacer y lo que vas a oír. Esc la cierra; las flechas avanzan.",
           {}, -1, "", "");
    steps.back().motto = P::u8 ("Vas a devolverle la vida a un sonido.");
    doing ("1 · Toca", "Reanima empieza con un sample de demostración y el motor A, que lo toca tal cual.", fixed (sampleCard), Sonido,
           "toca unas notas en tu teclado MIDI o en el clip del DAW.", "oyes el sample afinado en cada tecla.");
    doing ("2 · Trae tu sample", "Cargar abre un archivo; también puedes arrastrarlo sobre la ventana, abrir el explorador (carpeta) o, con MASTER LINK en Live, pulsar Clip de Live. "
           "Reanima detecta su nota, su envolvente y si es un loop.", fixed (sampleCard), Sonido,
           "carga un sonido de una sola nota y activa Snap a C.", "el nombre y la nota aparecen junto a Cargar y el teclado queda en tono.");
    steps.back().motto = P::u8 ("Esto es el alma: el sonido que vas a traer de vuelta.");
    doing ("3 · Elige dónde empieza", "En SONIDO, la línea INICIO de la onda marca el punto del sample donde empieza cada nota.", of (&ed.waveform), Sonido,
           "arrastra la pestaña INICIO hasta justo antes del golpe.", "la nota arranca sin el silencio ni el ruido del principio.");
    steps.back().motto = P::u8 ("Preparar el cuerpo: lo que sobra se queda en la tumba.");
    doing ("4 · Elige el motor", "Seis formas de rehacer el sample, de la más natural (A) a la más creativa (F). Sugerido, a la derecha, dice cuál se acerca más a tu sample.", fixed (engineCard), Sonido,
           "cambia el motor a D y luego a F y toca la misma nota.", "D conserva el golpe y estira el resto; F lo convierte en un drone continuo.");
    steps.back().motto = P::u8 ("El ritual: de qué forma vuelve a la vida.");
    doing ("5 · Dale forma", "Ataque, Decay, Sustain y Release deciden cómo vive cada nota.", of (ed.ampPanel), Sonido,
           "vuelve al motor A, sube Release y toca notas cortas.", "las notas se apagan despacio al soltarlas. Detectado lo devuelve al original.");
    doing ("6 · Hazlo real", "TIMBRE imita cómo responde un instrumento: más oscuro tocando suave y el gesto de tocar (Mecanismo).", of (ed.timbrePanel), Sonido,
           "sube Mecanismo al 50 %.", "oyes el golpe de tecla o de púa al pulsar y al soltar.");
    doing ("7 · Hazlo grande", "Voces y Detune engordan cada nota con copias desafinadas.", of (ed.voicePanel), Sonido,
           "sube Voces a 5 y toca un acorde.", "el sonido se ensancha como un pad.");
    doing ("8 · Muévelo", "En MOVIMIENTO, los LFO y envolventes mueven lo que conectes. Basta con arrastrar.", pageRect, Movimiento,
           "enciende el FILTRO (On) y arrastra la ficha LFO 1 de la MATRIZ sobre su mando Frecuencia.", "el filtro se abre y se cierra solo; la conexión aparece en la MATRIZ.");
    steps.back().motto = P::u8 ("Su carácter y su respiración.");
    doing ("9 · Dale espacio", "FX tiene una cadena MAIN y dos buses en paralelo; al final de todo, MASTER (en SALIDA).", pageRect, Efectos,
           "elige Reverb en la primera ranura de MAIN.", "el sonido gana espacio.");
    steps.back().motto = P::u8 ("Su aura: el espacio que la envuelve.");
    doing ("10 · Ábrelo", "Stereo Width, en SALIDA, abre o cierra el estéreo sin tocar el centro; la barra de debajo dice si el sonido aguanta "
           "en mono (verde) o se cancela (rojo).",
           [this] { return rail->getBoundsInParent(); }, -1,
           "sube Stereo Width a 130 % y mira la barra.", "el sonido se abre a los lados y la barra se acerca al centro, sin pasar a rojo.");
    doing ("11 · Guarda", "Un preset guarda tu sonido con su sample, o solo sus parámetros para usarlos con otros samples. "
           "El proyecto del DAW también guarda el sample: se abre igual en otro ordenador.",
           fixed (presetCard), -1,
           "pulsa el disquete (guardar), ponle un nombre y deja marcada la versión con parámetros + sample.", "tu sonido aparece en TUS PRESETS, en el menú de presets.");
    return steps;
}

void NuevaUi::layoutSound (int engine)
{
    soundEngine = engine;
    if (ed.waveform.getParentComponent() != pages[Sonido].get())
        return;
    const bool edit = editing();
    const bool drone = engine == P::EngineDrone && ! edit;
    // Editar: the editor taller, the row under it lower (its panels have one row of knobs: no empty room above them)
    const int x0 = 8, w = pageArea().getWidth() - 16, top = 6, waveH = edit ? 438 : 342;
    const int rowY = top + waveH + 8, rowH = pageArea().getHeight() - rowY - 6;
    constexpr int gap = 8;

    for (auto* c : std::initializer_list<juce::Component*> { &ed.waveform, &ed.waveform.playheads, ed.motorPanel, ed.timbrePanel, ed.voicePanel })
        c->setVisible (! edit);
    ed.dronePanel->setVisible (drone);
    const auto parts = ed.editParts();
    for (auto* c : parts)
        c->setVisible (edit);

    const auto place = [] (juce::Component* c, juce::Rectangle<int> r)
    {
        c->setBounds (r);
        if (auto* s = dynamic_cast<Section*> (c))
            s->resized();
    };
    std::vector<std::pair<juce::Component*, int>> row;
    if (! edit)
    {
        // the wave (beside Drone Maker in F), Editar at the left of its bar
        const int waveW = drone ? 560 : w;
        place (&ed.waveform, { x0, top, waveW, waveH });
        ed.waveform.playheads.setBounds (ed.waveform.getBounds());
        if (drone)
            place (ed.dronePanel, { x0 + waveW + gap, top, w - waveW - gap, waveH });
        editButton.setBounds (x0 + 8, top + 4, 70, 18);
        // MOTOR, TIMBRE, ENVOLVENTE and VOZ: each engine's MOTOR has the room its controls ask for
        const std::array<int, 3> widths = engine == P::EngineRebuild  ? std::array<int, 3> { 292, 272, 316 }
                                        : engine >= P::EngineGranular ? std::array<int, 3> { 330, 266, 290 }
                                                                      : std::array<int, 3> { 370, 250, 284 };
        row = { { ed.motorPanel, widths[0] }, { ed.timbrePanel, widths[1] }, { ed.ampPanel, widths[2] }, { ed.voicePanel, 0 } };
    }
    else
    {
        // the editor where the wave was: Editar and the tools, the sample, the slices' order and EXPORTAR
        editButton.setBounds (x0, top, 76, 28);
        place (parts[1], { x0 + 84, top, w - 84, 28 });
        constexpr int stripH = 50, exportW = 150;
        const int viewH = waveH - 34 - 6 - stripH;
        place (parts[0], { x0, top + 34, w, viewH });
        place (parts[2], { x0, top + waveH - stripH, w - exportW - gap, stripH });
        place (parts[3], { x0 + w - exportW, top + waveH - stripH, exportW, stripH });
        row = { { ed.editTrimPanel, 330 }, { ed.editLoopPanel, 270 }, { ed.editPitchPanel, 270 }, { ed.ampPanel, 0 } };
    }
    int x = x0;
    for (auto& [panel, width] : row)
    {
        const int pw = width > 0 ? width : x0 + w - x;
        place (panel, { x, rowY, pw, rowH });
        x += pw + gap;
    }
    editButton.toFront (false);
}

int NuevaUi::tabAt (juce::Point<int> screen) const
{
    for (int i = 0; i < numPages; ++i)
        if (tabs[(size_t) i]->getScreenBounds().contains (screen))
            return i;
    return -1;
}

juce::Component& NuevaUi::pageComponent (int index)
{
    return *pages[(size_t) juce::jlimit (0, numPages - 1, index)];
}

void NuevaUi::setPage (int index)
{
    page = juce::jlimit (0, numPages - 1, index);
    if (sidechainOpen())
        showSidechain (false);
    for (int i = 0; i < numPages; ++i)
    {
        pages[(size_t) i]->setVisible (i == page);
        tabs[(size_t) i]->repaint();
    }
    // a page chosen closes the browser
    if (ed.browser != nullptr && ed.browser->isVisible())
        ed.showBrowser (false);
}

void NuevaUi::showLfo (int index)
{
    lfoIndex = juce::jlimit (0, 2, index);
    if (ed.lfoPanels[0] == nullptr || ed.lfoPanels[0]->getParentComponent() != pages[Movimiento].get())
        return;
    for (int l = 0; l < (int) ed.lfoPanels.size(); ++l)
        ed.lfoPanels[(size_t) l]->setVisible (l == lfoIndex);
    lfoTabs->toFront (false);
    lfoTabs->repaint();
}

bool NuevaUi::sidechainOpen() const noexcept
{
    return ed.sidechainPanel != nullptr && ed.sidechainPanel->getParentComponent() == pages[Movimiento].get()
           && ed.sidechainPanel->isVisible();
}

void NuevaUi::showSidechain (bool show)
{
    if (ed.sidechainPanel == nullptr || ed.sidechainPanel->getParentComponent() != pages[Movimiento].get())
        return;
    sideBackdrop.setVisible (show);
    ed.sidechainPanel->setVisible (show);
    if (sidechainButton != nullptr)
        sidechainButton->setToggleState (show, juce::dontSendNotification);
    if (show)
    {
        layoutMotion();
        sideBackdrop.toFront (false);
        ed.sidechainPanel->toFront (false);
    }
}

bool NuevaUi::masterOpen() const noexcept
{
    return master != nullptr && master->isVisible();
}

void NuevaUi::showMaster (bool show)
{
    backdrop.setVisible (show);
    master->setVisible (show);
    if (show)
    {
        backdrop.toFront (false);
        master->toFront (false);
        grabKeyboardFocus();        // Esc closes it
    }
    summary->update (show);
}

bool NuevaUi::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && masterOpen())
    {
        showMaster (false);
        return true;
    }
    if (key == juce::KeyPress::escapeKey && sidechainOpen())
    {
        showSidechain (false);
        return true;
    }
    return false;
}

void NuevaUi::setSizeText (const juce::String& text)
{
    if (sizeButton != nullptr)
        sizeButton->setButtonText (text);
}

void NuevaUi::refresh()
{
    presetBar.refresh();
}

juce::String NuevaUi::valueText (int index) const
{
    // a choice by its name; a number as the knobs write it (2.00 kHz, not 1999.9998779)
    if (auto* prm = proc.apvts.getParameter (P::defs()[(size_t) index].id))
        return dynamic_cast<juce::AudioParameterFloat*> (prm) != nullptr ? Format::value (index, proc.paramValue (index)) : prm->getCurrentValueAsText();
    return {};
}

// What each tab has on, in a line.
juce::String NuevaUi::tabSummary (int index) const
{
    juce::String t;
    switch (index)
    {
        case Sonido:
        {
            const bool looping = juce::roundToInt (proc.paramValue (P::PlayMode)) == P::PlayLoop;
            t << valueText (P::Engine);
            if (looping)
                t << P::u8 (" · LOOP ") << valueText (P::LoopKind);
            else
                t << P::u8 (" · ONE SHOT");
            break;
        }
        case Movimiento:
        {
            // 17-12-2026: only what is on (nothing when all is off): the filter, the connections and what moves
            juce::StringArray parts, movers;
            if (proc.paramValue (P::FltOn) > 0.5f)
            {
                static const char* shortTypes[] = { "LPF", "HPF", "BPF", "Notch", "Morph", "DJ", "Comb", "Vowel", "Armónico" };
                const int type = juce::jlimit (0, 8, juce::roundToInt (proc.paramValue (P::FltType)));
                parts.add (P::u8 (shortTypes[type]) + " " + valueText (P::FltFreq));
                if (std::abs (proc.paramValue (P::FltEnvAmt)) > 1.0e-4f)
                    movers.addIfNotAlreadyThere ("Env 2");
                if (std::abs (proc.paramValue (P::FltFollow)) > 1.0e-4f)
                    movers.addIfNotAlreadyThere ("Follower");
            }
            int links = 0;
            for (int s = 0; s < 16; ++s)
            {
                const int base = P::slotBase (s);
                const int src = juce::roundToInt (proc.paramValue (base));
                if (src != P::SrcNone && juce::roundToInt (proc.paramValue (base + 1)) != P::DstNone
                    && std::abs (proc.paramValue (base + 2)) > 1.0e-4f)
                {
                    ++links;
                    movers.addIfNotAlreadyThere (choicesOf (proc, base)[src]);
                }
            }
            if (links > 0)
                parts.add (links == 1 ? P::u8 ("1 conexión") : juce::String (links) + P::u8 (" conexiones"));
            parts.addArray (movers);
            t = parts.joinIntoString (P::u8 (" · "));
            break;
        }
        case Generador:
        {
            // 17-12-2026: only what is on: CHD, Arp or Seq with its rate (the key is in the header)
            juce::StringArray parts;
            if (proc.paramValue (P::ChdOn) > 0.5f)
                parts.add ("CHD");
            if (proc.paramValue (P::ArpOn) > 0.5f)
                parts.add (valueText (P::ArpMode) + " " + valueText (P::ArpRate));
            t = parts.joinIntoString (P::u8 (" · "));
            break;
        }
        case Efectos:
        {
            // 17-12-2026: the effects by name, in their order (MAIN, then the buses), and STEP FX with what its lanes move
            juce::StringArray parts;
            for (int s = 0; s < P::numFxSlots; ++s)
                if (const int type = juce::roundToInt (proc.paramValue (P::fxType (s))); type != Fx::Empty)
                    parts.add (juce::String::fromUTF8 (Fx::spec (type).name));
            if (proc.paramValue (P::StepFxOn) > 0.5f)
            {
                juce::StringArray lanes;
                const auto pattern = proc.stepFxPattern();
                for (const auto& lane : pattern.lane)
                    if (lane.target != StepFx::Off)
                        lanes.addIfNotAlreadyThere (juce::String::fromUTF8 (StepFx::targetName (lane.target)));
                parts.add (lanes.isEmpty() ? juce::String ("STEP FX") : "STEP FX: " + lanes.joinIntoString (", "));
            }
            t = parts.joinIntoString (P::u8 (" · "));
            break;
        }
        default: break;
    }
    return t;
}

void NuevaUi::updateSummaries()
{
    for (int i = 0; i < numPages; ++i)
        tabs[(size_t) i]->setSummary (tabSummary (i));
}

void NuevaUi::syncLabel (juce::Label& to, const juce::Label& from)
{
    if (to.getText() != from.getText())
        to.setText (from.getText(), juce::dontSendNotification);
    const auto colour = from.findColour (juce::Label::textColourId);
    if (to.findColour (juce::Label::textColourId) != colour)
        to.setColour (juce::Label::textColourId, colour);
}

void NuevaUi::ClipButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (buttonColourId), over, down);
    g.setColour (Theme::text.withAlpha (isEnabled() ? 1.0f : 0.45f));
    g.setFont (Theme::font (10.5f, true));
    auto area = getLocalBounds().reduced (1, 2);
    g.drawText ("Clip de", area.removeFromTop (area.getHeight() / 2), juce::Justification::centred, false);
    g.drawText ("Live", area, juce::Justification::centred, false);
}

void NuevaUi::updateLiveClip()
{
    auto* net = proc.liveLink();
    const bool linked = net != nullptr && net->alive();
    if (clipButton.isVisible() != linked)
    {
        clipButton.setVisible (linked);
        resized();
    }
    if (! linked)
        return;
    const auto clip = net->info().clip;
    const auto why = ReanimaProcessor::whyNotLiveClip (true, clip);
    clipButton.setEnabled (why.isEmpty());
    const auto tip = P::u8 ("Clip de Live: carga el clip de audio seleccionado en Ableton Live, sólo el trozo que usa. Si tiene warp, su tempo queda "
                            "en BPM original.\n") + (why.isNotEmpty() ? why : "Ahora: " + juce::String::fromUTF8 (clip.name.c_str()).substring (0, 60) + ".");
    if (clipButton.getTooltip() != tip)
        clipButton.setTooltip (tip);
}

void NuevaUi::loadLiveClip()
{
    if (const auto why = proc.loadLiveClip(); why.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Reanima", why);
}

void NuevaUi::tick()
{
    presetBar.tick();
    undoButton.setEnabled (proc.canUndo());
    redoButton.setEnabled (proc.canRedo());
    keysButton.setToggleState (ed.chdPanelOpen(), juce::dontSendNotification);
    browseButton.setToggleState (ed.browser != nullptr && ed.browser->isVisible(), juce::dontSendNotification);
    if (logDot.isVisible() != Diagnostics::unseen())
    {
        logDot.setVisible (Diagnostics::unseen());
        logDot.toFront (false);
    }
    syncLabel (sampleName, ed.sampleLabel);
    syncLabel (sampleNote, ed.rootLabel);
    engineChoice->setAlpha (ed.engineChoice->getAlpha());       // LOOP plays without the engine (Trozo ONE SHOT with it)
    colourEngine();
    for (int i = 0; i < numPages; ++i)
        if (tabInfo[i].power >= 0)
            pages[(size_t) i]->setOff (proc.paramValue (tabInfo[i].power) < 0.5f);
    summary->update (masterOpen());
    updateMatrixList();
    // STEP FX switched off: its lanes seen through (they still work)
    if (ed.stepFxGrid != nullptr && ed.stepFxGrid->getParentComponent() == ed.nuevaStepFx.get())
    {
        const float alpha = proc.paramValue (P::StepFxOn) > 0.5f ? 1.0f : 0.45f;
        if (ed.stepFxGrid->getAlpha() != alpha)
            ed.stepFxGrid->setAlpha (alpha);
    }
    // the lines of the tabs and the key, a few times a second
    if (++ticks >= 6)
    {
        ticks = 0;
        updateSummaries();
        updateLiveClip();
        keyChip->update();
        engineChip->update();
        autoEngine->update();
        if (lfoTabs->isVisible())
            lfoTabs->update();
    }
}

void NuevaUi::colourEngine()
{
    const int engine = juce::jlimit (0, 5, (int) proc.paramValue (P::Engine));
    if (engine == engineShown && Theme::generation() == engineThemeGeneration)
        return;
    engineShown = engine;
    engineThemeGeneration = Theme::generation();
    engineColour = engineColourFor (engine);

    auto& box = engineChoice->box;
    box.setColour (juce::ComboBox::textColourId, engineColour);
    box.setColour (juce::ComboBox::arrowColourId, engineColour);
    box.setColour (juce::ComboBox::outlineColourId, engineColour.withAlpha (0.55f));
    box.setColour (juce::ComboBox::focusedOutlineColourId, engineColour.withAlpha (0.8f));
    box.setColour (juce::ComboBox::backgroundColourId, Theme::well.interpolatedWith (engineColour, 0.10f));
    // the list: each engine in its colour
    if (auto* menu = box.getRootMenu())
        for (juce::PopupMenu::MenuItemIterator it (*menu); it.next();)
            if (it.getItem().itemID > 0)
                it.getItem().colour = engineColourFor (it.getItem().itemID - 1);
    tabs[(size_t) Sonido]->setLead (valueText (P::Engine), engineColour);
    repaint (engineCard);
}

void NuevaUi::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bg);
    HeaderBar::drawBrand (g);
    for (const auto card : { presetCard, sampleCard, engineCard })
        drawCard (g, card);
    g.setColour (engineColour.isTransparent() ? Theme::dim : engineColour.withAlpha (0.85f));
    g.setFont (Theme::caps (11.5f));
    g.drawText ("MOTOR", engineCard.withWidth (engineLabelWidth).withTrimmedLeft (10).withHeight (22), juce::Justification::centredLeft);
    // the line under the tabs
    g.setColour (Theme::panelEdge);
    g.fillRect (8, pageY - 2, railX - 4 - 16, 1);
}

void NuevaUi::resized()
{
    presetBar.setBounds (presetCard.reduced (6, 8));

    auto card = sampleCard.reduced (6, 7);
    const bool clip = clipButton.isVisible();           // (with it, the others give up some room: the note is read whole)
    loadButton.setBounds (card.removeFromLeft (clip ? 52 : 60));
    card.removeFromLeft (4);
    browseButton.setBounds (card.removeFromLeft (30));
    if (clip)
    {
        card.removeFromLeft (4);
        clipButton.setBounds (card.removeFromLeft (42));
    }
    snapToggle->setBounds (card.removeFromRight (clip ? 64 : 76));
    card.reduce (clip ? 5 : 9, -3);
    sampleName.setBounds (card.removeFromTop (card.getHeight() / 2 + 2));
    sampleNote.setBounds (card);

    keyChip->setBounds (keyCard);
    auto motor = engineCard.withTrimmedLeft (engineLabelWidth).reduced (6, 7);
    engineChip->setBounds (motor.removeFromRight (78).reduced (0, 2));
    motor.removeFromRight (5);
    engineChoice->setBounds (motor);
    autoEngine->setBounds (engineCard.getX() + 10, engineCard.getY() + 22, 42, 15);

    // the tabs (SONIDO has no switch: it is the sound itself)
    const int widths[numPages] = { 206, 238, 220, 206 };
    int x = 8;
    for (int i = 0; i < numPages; ++i)
    {
        tabs[(size_t) i]->setBounds (x, tabsY, widths[i], tabsH);
        x += widths[i] + 6;
    }
    // undo, redo, the keyboard and help, at the right end of the tab row
    auto actions = juce::Rectangle<int> (x + 8, tabsY + 7, railX - 4 - 8 - (x + 8), 26);
    helpButton.setBounds (actions.removeFromRight (28));
    actions.removeFromRight (6);
    keysButton.setBounds (actions.removeFromRight (32));
    actions.removeFromRight (6);
    redoButton.setBounds (actions.removeFromRight (80));
    actions.removeFromRight (6);
    undoButton.setBounds (actions.removeFromRight (84));
    logDot.setBounds (helpButton.getRight() - 8, helpButton.getY() - 1, 9, 9);

    for (auto& p : pages)
        p->setBounds (pageArea());
    layoutMotion();
    layoutGenerator();
    layoutFx();

    rail->setBounds (railX, tabsY, railW, H - tabsY - 6);
    rail->resized();

    backdrop.setBounds (pageArea().withTrimmedTop (-1));
    master->setBounds (pageArea().getRight() - 8 - 612, pageY + 6, 612, 350);
    master->resized();
}
