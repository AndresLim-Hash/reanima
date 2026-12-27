#include "CalibrationPanel.h"
#include "PluginEditor.h"

namespace
{
juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
juce::PropertiesFile& prefs() { return PresetBar::settingsFile(); }
constexpr int wizardCount = 5;
}

CalibrationPanel::CalibrationPanel (ReanimaProcessor& p) : proc (p), settings (p.getKeyboardCalibration())
{
    setWantsKeyboardFocus (true);
    const auto setup = [this] (Row& r, const char* name, double lo, double hi, double step, const char* tip)
    {
        r.label.setText (u8 (name), juce::dontSendNotification);
        r.label.setFont (Theme::font (12.5f));
        r.label.setColour (juce::Label::textColourId, Theme::dim);
        r.slider.setSliderStyle (juce::Slider::LinearHorizontal);
        r.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
        r.slider.setRange (lo, hi, step);
        r.slider.setColour (juce::Slider::trackColourId, Theme::accent);
        r.slider.setTooltip (u8 (tip));
        r.slider.onValueChange = [this]
        {
            if (updating)
                return;
            auto s = settings;
            s.inMin = (int) inMin.slider.getValue();
            s.inMax = std::max (s.inMin + 1, (int) inMax.slider.getValue());
            s.curve = (float) curve.slider.getValue();
            s.outMin = (int) outMin.slider.getValue();
            s.outMax = std::max (s.outMin, (int) outMax.slider.getValue());
            s.atStart = (int) atStart.slider.getValue();
            s.atFull = std::max (s.atStart + 1, (int) atFull.slider.getValue());
            s.atCurve = (float) atCurve.slider.getValue();
            apply (s);
        };
        r.slider.onDragStart = [this] { sliding = true; };
        r.slider.onDragEnd = [this] { sliding = false; keep(); };       // on disk when it is let go, not at each step of it (UI-18)
        addAndMakeVisible (r.label);
        addAndMakeVisible (r.slider);
    };
    setup (inMin, "Tu nota más suave", 1, 126, 1, "La velocidad más baja que manda tu teclado al tocar lo más suave que puedes (Calibrar la encuentra). Lo que esté por debajo suena como esa.");
    setup (inMax, "Tu nota más fuerte", 2, 127, 1, "La velocidad más alta que manda tu teclado al tocar lo más fuerte que puedes. Por encima, todo suena al máximo: si tu teclado no llega a 127, bájala para alcanzar el máximo de Reanima.");
    setup (curve, "Curva", -1, 1, 0.01, "Suave (a la izquierda): tocando flojo ya suena fuerte, para teclados duros. Dura (a la derecha): cuesta más llegar al fuerte, más control en lo suave. En el centro, recta.");
    setup (outMin, "Salida mínima", 1, 127, 1, "La velocidad con la que suena tu nota más suave.");
    setup (outMax, "Salida máxima", 1, 127, 1, "La velocidad con la que suena tu nota más fuerte.");
    setup (atStart, "Presión: empieza", 0, 126, 1, "Por debajo de esta presión no hay aftertouch: evita que apoyar el dedo ya module.");
    setup (atFull, "Presión: llena", 1, 127, 1, "La presión a la que el aftertouch llega al máximo. Si tu teclado cuesta, bájala.");
    setup (atCurve, "Presión: curva", -1, 1, 0.01, "Suave: responde antes. Dura: más recorrido en la presión ligera.");

    active.setToggleState (settings.on, juce::dontSendNotification);
    active.setTooltip (u8 ("Apagado: el teclado llega tal cual, sin curva ni rangos (para comparar)."));
    close.setTooltip (u8 ("Cierra el calibrado (Esc). Lo ajustado ya está guardado."));
    active.onClick = [this] { auto s = settings; s.on = active.getToggleState(); apply (s); };
    addAndMakeVisible (active);

    const auto preset = [this] (juce::TextButton& b, const char* tip, std::function<void (KeyboardCalibration::Settings&)> change)
    {
        b.setTooltip (u8 (tip));
        b.onClick = [this, change] { auto s = settings; change (s); s.on = true; apply (s); };
        addAndMakeVisible (b);
    };
    preset (linear, "Curva recta: lo que tocas es lo que suena.", [] (auto& s) { s.curve = 0.0f; s.outMin = 1; s.outMax = 127; });
    preset (soft, "Para teclados duros o si tocas flojo: menos esfuerzo para sonar fuerte.", [] (auto& s) { s.curve = -0.55f; s.outMin = 1; s.outMax = 127; });
    preset (hard, "Para teclados ligeros: más control en lo suave, el fuerte cuesta más.", [] (auto& s) { s.curve = 0.55f; s.outMin = 1; s.outMax = 127; });
    preset (fixed, "Todas las notas con la misma fuerza (100), como un órgano.", [] (auto& s) { s.outMin = s.outMax = 100; });
    preset (reset, "Sin calibrar: el teclado tal cual, curva recta y rangos completos.",
            [] (auto& s) { s = KeyboardCalibration::Settings(); });

    calibrate.setTooltip (u8 ("Calibración guiada: toca 5 notas lo más suave que puedas y luego 5 lo más fuerte; Reanima ajusta el rango a tu teclado."));
    calibrate.onClick = [this] { startWizard(); };
    addAndMakeVisible (calibrate);
    calibratePressure.setButtonText (u8 ("Calibrar presión..."));
    calibratePressure.setTooltip (u8 ("Mantén pulsada una tecla y apriétala a fondo durante 4 segundos: Reanima ajusta la presión máxima a tu teclado."));
    calibratePressure.onClick = [this]
    {
        wizard = 3;
        pressureMax = 0;
        wizardUntil = juce::Time::getMillisecondCounterHiRes() + 4000.0;
        repaint();
    };
    addAndMakeVisible (calibratePressure);
    profiles.setTooltip (u8 ("Guarda este calibrado con el nombre de tu teclado, o carga el de otro."));
    profiles.onClick = [this] { showProfiles(); };
    addAndMakeVisible (profiles);
    close.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (close);

    hint.setFont (Theme::font (13.0f, true));
    hint.setColour (juce::Label::textColourId, Theme::warning);
    hint.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (hint);

    showControls();
    startTimerHz (30);
}

CalibrationPanel::~CalibrationPanel() { stopTimer(); }

void CalibrationPanel::apply (const KeyboardCalibration::Settings& s)
{
    settings = s;
    ReanimaProcessor::calibrateAll (s);         // every Reanima open in this program: it is the computer's (UI-16)
    proc.setKeyboardCalibration (s);
    if (! sliding)
        keep();
    showControls();
    repaint();
}

void CalibrationPanel::keep()
{
    prefs().setValue ("keyboardCalibration", settings.toString());
    prefs().saveIfNeeded();
}

// Closed: the guided calibration is over (UI-02: it went on, and playing changed the calibration). Shown again: as it is now, which
// another window may have changed.
void CalibrationPanel::visibilityChanged()
{
    wizard = 0;
    if (! isVisible())
        return;
    settings = proc.getKeyboardCalibration();
    showControls();
    repaint();
}

void CalibrationPanel::showControls()
{
    updating = true;
    inMin.slider.setValue (settings.inMin, juce::dontSendNotification);
    inMax.slider.setValue (settings.inMax, juce::dontSendNotification);
    curve.slider.setValue (settings.curve, juce::dontSendNotification);
    outMin.slider.setValue (settings.outMin, juce::dontSendNotification);
    outMax.slider.setValue (settings.outMax, juce::dontSendNotification);
    atStart.slider.setValue (settings.atStart, juce::dontSendNotification);
    atFull.slider.setValue (settings.atFull, juce::dontSendNotification);
    atCurve.slider.setValue (settings.atCurve, juce::dontSendNotification);
    active.setToggleState (settings.on, juce::dontSendNotification);
    for (auto* r : { &inMin, &inMax, &curve, &outMin, &outMax, &atStart, &atFull, &atCurve })
        r->slider.setEnabled (settings.on);
    updating = false;
}

void CalibrationPanel::startWizard()
{
    wizard = 1;
    wizardNotes = 0;
    seenNotes = proc.rawNotes.load();
    softest = 127;
    hardest = 0;
    repaint();
}

void CalibrationPanel::showProfiles()
{
    const auto list = juce::StringArray::fromTokens (prefs().getValue ("keyboardProfiles"), "|", "");
    juce::PopupMenu menu, remove;
    menu.addItem (1, u8 ("Guardar el calibrado actual como..."));
    menu.addSeparator();
    for (int i = 0; i < list.size(); ++i)
    {
        const auto name = list[i].upToFirstOccurrenceOf ("=", false, false);
        menu.addItem (100 + i, u8 ("Cargar «") + name + u8 ("»"));
        remove.addItem (300 + i, name);
    }
    if (! list.isEmpty())
        menu.addSubMenu (u8 ("Borrar"), remove);
    juce::Component::SafePointer<CalibrationPanel> self (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&profiles), [self, list] (int r)
    {
        if (self == nullptr || r == 0)
            return;
        if (r == 1)
        {
            auto* w = new juce::AlertWindow (u8 ("Guardar calibrado"), u8 ("El nombre de tu teclado:"), juce::MessageBoxIconType::NoIcon, self.getComponent());
            w->addTextEditor ("name", "", "");
            w->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([self, w, list] (int ok)
            {
                const auto name = w->getTextEditorContents ("name").removeCharacters ("|=").trim();
                if (self == nullptr || ok == 0 || name.isEmpty())
                    return;
                juce::StringArray kept;
                for (const auto& item : list)
                    if (item.upToFirstOccurrenceOf ("=", false, false) != name)
                        kept.add (item);
                kept.add (name + "=" + self->settings.toString());
                prefs().setValue ("keyboardProfiles", kept.joinIntoString ("|"));
                prefs().saveIfNeeded();
            }), true);
            return;
        }
        if (r >= 300)
        {
            auto kept = list;
            kept.remove (r - 300);
            prefs().setValue ("keyboardProfiles", kept.joinIntoString ("|"));
            prefs().saveIfNeeded();
            return;
        }
        self->apply (KeyboardCalibration::Settings::fromString (list[r - 100].fromFirstOccurrenceOf ("=", false, false)));
    });
}

void CalibrationPanel::timerCallback()
{
    const int raw = proc.rawVelocity.load(), pressure = proc.rawPressure.load(), notes = proc.rawNotes.load();
    if (wizard == 1 || wizard == 2)
    {
        if (notes != seenNotes && raw > 0)
        {
            seenNotes = notes;
            ++wizardNotes;
            if (wizard == 1)
                softest = std::min (softest, raw);
            else
                hardest = std::max (hardest, raw);
            if (wizardNotes >= wizardCount)
            {
                if (wizard == 1)
                {
                    wizard = 2;
                    wizardNotes = 0;
                }
                else
                {
                    wizard = 0;
                    auto s = settings;
                    s.on = true;
                    s.inMin = juce::jlimit (1, 120, softest);
                    s.inMax = juce::jlimit (s.inMin + 6, 127, hardest);
                    apply (s);
                }
            }
        }
    }
    else if (wizard == 3)
    {
        pressureMax = std::max (pressureMax, pressure);
        if (juce::Time::getMillisecondCounterHiRes() > wizardUntil)
        {
            wizard = 0;
            if (pressureMax > 10)
            {
                auto s = settings;
                s.on = true;
                s.atFull = juce::jlimit (s.atStart + 1, 127, pressureMax - 2);
                s.atStart = std::min (s.atStart, s.atFull - 1);
                apply (s);
            }
        }
    }
    const juce::String text = wizard == 1 ? u8 ("1 de 2 · Toca ") + juce::String (wizardCount - wizardNotes) + u8 (" notas lo más SUAVE que puedas")
                            : wizard == 2 ? u8 ("2 de 2 · Ahora ") + juce::String (wizardCount - wizardNotes) + u8 (" notas lo más FUERTE que puedas")
                            : wizard == 3 ? u8 ("Mantén una tecla y apriétala a fondo... (") + juce::String (pressure) + ")"
                                          : juce::String();
    if (hint.getText() != text)
        hint.setText (text, juce::dontSendNotification);
    if (raw != lastRaw || pressure != lastPressure)
    {
        lastRaw = raw;
        lastPressure = pressure;
        repaint (velocityGraph().getUnion (pressureGraph()).expanded (6.0f).getSmallestIntegerContainer());
    }
}

juce::Rectangle<float> CalibrationPanel::velocityGraph() const
{
    return { 20.0f, 70.0f, (float) getWidth() * 0.5f - 40.0f, (float) getHeight() - 290.0f };
}

juce::Rectangle<float> CalibrationPanel::pressureGraph() const
{
    return { (float) getWidth() * 0.5f + 20.0f, 70.0f, (float) getWidth() * 0.5f - 40.0f, (float) getHeight() - 290.0f };
}

void CalibrationPanel::paint (juce::Graphics& g)
{
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
    g.setColour (Theme::panelEdge);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
    g.setColour (Theme::text);
    g.setFont (Theme::caps (12.5f));
    g.drawText (u8 ("CALIBRAR TECLADO MIDI"), 20, 10, 300, 20, juce::Justification::centredLeft);
    g.setColour (Theme::dim);
    g.setFont (Theme::font (12.0f));
    g.drawText (u8 ("Adapta la velocidad y la presión de tu teclado a Reanima. Se guarda en este ordenador, para todos los proyectos."),
                20, 30, getWidth() - 40, 18, juce::Justification::centredLeft);

    const auto graph = [&g] (juce::Rectangle<float> r, const char* title, std::function<float (int)> curveOf, int rawNow, juce::Colour c)
    {
        g.setColour (Theme::well);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (Theme::panelEdge);
        for (int k = 1; k < 4; ++k)
        {
            g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * (float) k / 4.0f), r.getX(), r.getRight());
            g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) k / 4.0f), r.getY(), r.getBottom());
        }
        g.setColour (Theme::dim.withAlpha (0.5f));
        g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);
        juce::Path p;
        for (int x = 0; x <= 127; ++x)
        {
            const juce::Point<float> pt (r.getX() + r.getWidth() * (float) x / 127.0f, r.getBottom() - r.getHeight() * curveOf (x) / 127.0f);
            if (x == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (2.2f));
        if (rawNow >= 0)
        {
            const juce::Point<float> dot (r.getX() + r.getWidth() * (float) rawNow / 127.0f, r.getBottom() - r.getHeight() * curveOf (rawNow) / 127.0f);
            g.setColour (Theme::text);
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (dot));
            g.setFont (Theme::font (12.0f, true));
            g.drawText (juce::String (rawNow) + u8 (" → ") + juce::String (juce::roundToInt (curveOf (rawNow))),
                        juce::Rectangle<float> (90.0f, 16.0f).withPosition (r.getX() + 6.0f, r.getY() + 4.0f), juce::Justification::centredLeft);
        }
        g.setColour (Theme::dim);
        g.setFont (Theme::caps (10.0f));
        g.drawText (u8 (title), juce::Rectangle<float> (r.getWidth(), 14.0f).withPosition (r.getX(), r.getY() - 16.0f), juce::Justification::centredLeft);
        g.setFont (Theme::font (10.5f));
        g.drawText (u8 ("lo que manda tu teclado →"), juce::Rectangle<float> (r.getWidth(), 14.0f).withPosition (r.getX(), r.getBottom() + 2.0f),
                    juce::Justification::centredRight);
    };
    const auto s = settings;
    graph (velocityGraph(), "VELOCIDAD (lo que toca Reanima)", [s] (int v) { return (float) (v == 0 ? 0 : s.velocity (v)); }, lastRaw, Theme::accent2);
    graph (pressureGraph(), u8 ("PRESIÓN (AFTERTOUCH)").toRawUTF8(), [s] (int a) { return (float) s.pressure (a); }, lastPressure, Theme::pink);
}

void CalibrationPanel::resized()
{
    close.setBounds (getWidth() - 100, 10, 84, 26);
    profiles.setBounds (close.getX() - 100, 10, 92, 26);
    active.setBounds (profiles.getX() - 160, 10, 150, 26);
    const int top = getHeight() - 200;
    hint.setBounds (20, top - 4, getWidth() - 40, 22);
    auto left = juce::Rectangle<int> (20, top + 22, getWidth() / 2 - 40, 176);
    auto right = juce::Rectangle<int> (getWidth() / 2 + 20, top + 22, getWidth() / 2 - 40, 176);
    const auto place = [] (Row& r, juce::Rectangle<int>& area)
    {
        auto row = area.removeFromTop (26);
        r.label.setBounds (row.removeFromLeft (150));
        r.slider.setBounds (row);
    };
    for (auto* r : { &inMin, &inMax, &curve, &outMin, &outMax })
        place (*r, left);
    auto buttons = left.removeFromTop (30).reduced (0, 2);
    const int w = buttons.getWidth() / 6;
    calibrate.setBounds (buttons.removeFromLeft (w * 2 - 4));
    buttons.removeFromLeft (4);
    for (auto* b : { &linear, &soft, &hard, &fixed })
    {
        b->setBounds (buttons.removeFromLeft (w - 4));
        buttons.removeFromLeft (4);
    }
    for (auto* r : { &atStart, &atFull, &atCurve })
        place (*r, right);
    auto more = right.removeFromTop (30).reduced (0, 2);
    calibratePressure.setBounds (more.removeFromLeft (more.getWidth() / 2 - 4));
    more.removeFromLeft (8);
    reset.setBounds (more);
}

bool CalibrationPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        wizard = 0;
        if (onClose)
            onClose();
        return true;
    }
    return false;
}
