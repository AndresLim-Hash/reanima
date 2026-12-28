#include "PluginEditor.h"
#include "WholeFile.h"
#include "SharedSettings.h"
#include "HostWindow.h"
#include "SampleBrowser.h"
#include "SampleLibrary.h"
#include "CalibrationPanel.h"
#include "FactoryPresets.h"
#include "Mechanism.h"
#include "Dice.h"
#include "ChdKeysPanel.h"
#include "NuevaUi.h"

namespace
{
// The name typed may take another extension («tema.mp3» as WAV): the file that would then be replaced was never asked about
// (EST-18, 27-12-2026).
void withItsExtension (const juce::File& chosen, const juce::String& extension, std::function<void (juce::File)> save)
{
    const auto target = chosen.withFileExtension (extension);
    if (target == chosen || ! target.existsAsFile())
        return save (target);
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Reanima",
                                        juce::String::fromUTF8 ("Ya existe «") + target.getFileName() + juce::String::fromUTF8 ("». ¿Sustituirlo?"),
                                        "Sustituir", "Cancelar", nullptr,
                                        juce::ModalCallbackFunction::create ([target, save = std::move (save)] (int ok) { if (ok != 0) save (target); }));
}

// A file that could not be written is told (UI-19, 27-12-2026: nothing was said).
void sayNotSaved (const juce::String& title, const juce::File& target)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title,
                                            juce::String::fromUTF8 ("No se ha podido guardar «") + target.getFileName()
                                            + juce::String::fromUTF8 ("». Mira que haya sitio en el disco y que se pueda escribir en esa carpeta."));
}

// The grid of the window: the pages on the left, the output on the right.
constexpr int margin = 10, gap = 8, headerHeight = 60, tabDepth = 30;
constexpr int railWidth = 78;
constexpr int railX = ReanimaEditor::designW - margin - railWidth;
constexpr int pageWidth = railX - gap - margin;
constexpr int pageHeight = ReanimaEditor::designH - headerHeight - tabDepth - margin - gap;

// The preset card takes the room from just after the brand (REANIMA and its line end near x = 120) to the sample card.
const juce::Rectangle<int> presetCard { 132, 9, 332, 42 };
const juce::Rectangle<int> sampleCard { 472, 9, 340, 42 };
const juce::Rectangle<int> engineCard { 820, 9, margin + pageWidth - 820, 42 };
constexpr int engineLabelWidth = 64;
// 16-12-2026, the user: the smallest size is 80 % (at 60 % texts of 9.5 px no longer fitted their room)
constexpr float minScale = 0.8f, maxScale = 2.0f;

// Settings of the editor that are not part of a project, like its size.
juce::PropertiesFile& settings()
{
    static SharedSettings file ([]
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Reanima";
        o.folderName = "Blackpanda/Reanima";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    file.refresh();
    return file;
}
}

//==============================================================================
void HeaderBar::paint (juce::Graphics& g)
{
    drawBrand (g);

    for (const auto card : { presetCard, sampleCard, engineCard })
    {
        g.setColour (Theme::well);
        g.fillRoundedRectangle (card.toFloat(), 7.0f);
        g.setColour (Theme::panelEdge);
        g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 7.0f, 1.0f);
    }

    g.setColour (Theme::dim);
    g.setFont (Theme::caps (11.0f));
    g.drawText ("MOTOR", engineCard.withWidth (engineLabelWidth).withTrimmedLeft (12), juce::Justification::centredLeft);
}

// REANIMA with its halo, and BLACKPANDA with the version under it (the Clásica's header and the Nueva's).
void HeaderBar::drawBrand (juce::Graphics& g)
{
    const auto logoFont = Theme::font (24.0f, true).withExtraKerningFactor (0.14f);
    g.setColour (Theme::text);
    g.setFont (logoFont);
    g.drawText ("REANIMA", 13, 6, 180, 30, juce::Justification::centredLeft);

    // A golden halo over the A where ANIMA (the soul) begins, as over an angel (29-11-2026).
    {
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText (logoFont, "REANIMA", 13.0f, 6.0f, 180.0f, 30.0f, juce::Justification::centredLeft, 1);
        if (glyphs.getNumGlyphs() > 2)
        {
            // the A as it is inked (its outline, not its advance with the letter spacing, which pulled the halo right):
            // centred over its apex, just above it, half the A wide. In the header's own units: it scales with the window.
            juce::Path letter;
            glyphs.getGlyph (2).createPath (letter);
            const auto a = letter.getBounds();
            const float width = a.getWidth() * 0.48f, height = std::max (2.0f, width * 0.26f);
            const auto halo = juce::Rectangle<float> (width, height).withCentre ({ a.getCentreX(), a.getY() - height * 0.5f - 1.6f });
            const juce::Colour gold (0xffe9c25c);
            g.setColour (gold.withAlpha (0.22f));
            g.drawEllipse (halo.expanded (1.0f, 0.7f), 2.0f);
            g.setColour (gold);
            g.drawEllipse (halo, 1.1f);
        }
    }

    g.setColour (Theme::accent);
    g.setFont (Theme::font (10.0f, true).withExtraKerningFactor (0.1f));
    // the version as it is called (09-12-2026): 3.0, not 3.0.0 (a patch number shows only when it is not 0)
    static const juce::String version = [] { juce::String v (JucePlugin_VersionString); return v.endsWith (".0") && v.retainCharacters (".").length() == 2 ? v.dropLastCharacters (2) : v; }();
    // 17-12-2026, the user: this is the first real beta, so «v1.0 beta» when it fits at full size before the preset card
    // (x 150), plain «v1.0» otherwise; the text is never shrunk.
    const auto font = g.getCurrentFont();
    const auto withBeta = P::u8 ("BLACKPANDA  ·  v") + version + " beta";
    const int room = 150 - 14 - 6;
    const auto text = juce::GlyphArrangement::getStringWidthInt (font, withBeta) <= room ? withBeta
                                                                                      : P::u8 ("BLACKPANDA  ·  v") + version;
    g.drawText (text, 14, 35, room, 14, juce::Justification::centredLeft, false);
}

//==============================================================================
void drawHeart (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool over)
{
    const float side = std::min (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (side, side * 0.9f);
    const float w = r.getWidth(), h = r.getHeight(), x = r.getX(), y = r.getY();
    juce::Path heart;
    heart.startNewSubPath (x + w * 0.5f, y + h);
    heart.cubicTo (x - w * 0.15f, y + h * 0.45f, x + w * 0.15f, y - h * 0.15f, x + w * 0.5f, y + h * 0.25f);
    heart.cubicTo (x + w * 0.85f, y - h * 0.15f, x + w * 1.15f, y + h * 0.45f, x + w * 0.5f, y + h);
    heart.closeSubPath();
    const auto colour = juce::Colour (0xffff5c7a);
    if (on)
    {
        g.setColour (colour);
        g.fillPath (heart);
    }
    g.setColour (on ? colour : (over ? Theme::text : Theme::dim));
    g.strokePath (heart, juce::PathStrokeType (1.3f));
}

namespace
{
juce::PopupMenu::Item presetItem (const juce::String& presetName, int id, bool isCurrent, juce::String shownAs = {},
                                  std::function<void()> deleter = {})
{
    if (shownAs.isEmpty())
        shownAs = ReanimaProcessor::shownPresetName (presetName);
    juce::PopupMenu::Item item (shownAs);
    item.itemID = id;
    item.isTicked = isCurrent;
    item.customComponent = new PresetItem (presetName, shownAs, isCurrent, std::move (deleter));
    return item;
}
}

//==============================================================================
PresetBar::PresetBar (ReanimaProcessor& p) : proc (p)
{
    previous.setTooltip ("Preset anterior.");
    next.setTooltip ("Preset siguiente.");
    save.setTooltip (P::u8 ("Guarda el sonido actual como preset, con un nombre, en una versión o en las dos: solo con parámetros "
                            "(para aplicarla a otros samples) y con parámetros + sample (el sonido completo)."));
    name.setColour (juce::TextButton::textColourOffId, Theme::text);
    previous.onClick = [this] { step (-1); };
    next.onClick = [this] { step (1); };
    name.onClick = [this] { showMenu(); };
    save.onClick = [this] { askName(); };
    dice.setTooltip (P::u8 ("Dado: un sonido al azar con motores, envolvente, timbre, filtro, macros, matriz, efectos y, en muchas "
                            "tiradas, ARP · SEQ, STEP FX y CHD; a su izquierda eliges cuánto se atreve (Suave, Musical, Salvaje); se iguala de volumen y se descarta si saldría mudo. No repite ninguna "
                            "tirada hasta haber salido todas; el preset se llama «Suerte». Respeta tu sample, "
                            "tu tonalidad, Snap a C y el candado de la envolvente. Deshacer lo recupera."));
    dice.onClick = [this] { proc.rollInBackground (Dice::Global); };
    dice.watch ([this] { return proc.isRolling (Dice::Global); }, [this] { refresh(); });
    proc.diceRisk.store (juce::jlimit (0, Dice::numRisks - 1, settingsFile().getIntValue ("diceRisk", Dice::RiskMusical)));
    riskButton.onClick = [this] { showRiskMenu(); };
    riskButton.setColour (juce::TextButton::textColourOffId, Theme::dim);
    showRisk();
    for (juce::Component* b : std::initializer_list<juce::Component*> { &previous, &name, &next, &save, &riskButton })
        addAndMakeVisible (b);
    addAndMakeVisible (dice);
    refresh();
}

// The window closed with "Guardar preset" open, or while a preset's sample is looked for (22-12-2026): neither outlives it.
PresetBar::~PresetBar()
{
    if (saveDialog != nullptr)
        saveDialog->exitModalState (0);
    if (searchStop != nullptr)
        searchStop->store (true);
    if (searchPool != nullptr)
        searchPool->finish();
}

void PresetBar::showRisk()
{
    const int risk = proc.diceRisk.load();
    riskButton.setButtonText (P::u8 (Dice::riskName (risk)));
    static const char* const what[] = {
        "Suave: tiradas cerca de tu sample, con pocos movimientos y suaves, sin bits ni filtros raros. Para pads, teclas y plucks limpios.",
        "Musical: el dado de siempre, variado pero controlado.",
        "Salvaje: tiradas que se alejan mucho: más modulación y más amplia, filtros de peine y vocales, bits, transposiciones, "
        "texturas de los motores y envíos de FX moviéndose." };
    riskButton.setTooltip (P::u8 ("Cuánto se atreve el dado. ") + P::u8 (what[juce::jlimit (0, 2, risk)])
                           + P::u8 (" Cada nivel tiene sus 1000 tiradas sin repetir. Algunas tiradas de pads, teclas y plucks encienden CHD: "
                                     "entonces Do2–La#2 son sus botones y desde Do3 las teclas blancas tocan los acordes de tu tonalidad."));
}

void PresetBar::showRiskMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (P::u8 ("CÓMO DE ATREVIDO ES EL DADO"));
    const int risk = proc.diceRisk.load();
    menu.addItem (1, P::u8 ("Suave · cerca de tu sample"), true, risk == Dice::RiskSoft);
    menu.addItem (2, P::u8 ("Musical · variado y controlado"), true, risk == Dice::RiskMusical);
    menu.addItem (3, P::u8 ("Salvaje · lejos, con mucho movimiento"), true, risk == Dice::RiskWild);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&riskButton), [safe = juce::Component::SafePointer<PresetBar> (this)] (int result)
    {
        if (safe == nullptr || result < 1)
            return;
        safe->proc.diceRisk.store (result - 1);
        settingsFile().setValue ("diceRisk", result - 1);
        settingsFile().saveIfNeeded();
        safe->showRisk();
    });
}

void PresetBar::SaveButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), over, down);
    // the floppy disk: its body with a corner cut, the metal shutter on top and the label below
    const float s = std::min (15.0f, (float) std::min (getWidth(), getHeight()) - 8.0f);
    const auto box = juce::Rectangle<float> (s, s).withCentre (getLocalBounds().toFloat().getCentre());
    const float cut = s * 0.22f;
    juce::Path body;
    body.startNewSubPath (box.getX(), box.getY());
    body.lineTo (box.getRight() - cut, box.getY());
    body.lineTo (box.getRight(), box.getY() + cut);
    body.lineTo (box.getRight(), box.getBottom());
    body.lineTo (box.getX(), box.getBottom());
    body.closeSubPath();
    const auto ink = over || down ? Theme::text : Theme::text.withAlpha (0.82f);
    g.setColour (ink);
    g.fillPath (body.createPathWithRoundedCorners (1.6f));
    const auto hole = Theme::panel;
    g.setColour (hole);
    // shutter (with its slot) and label
    auto shutter = juce::Rectangle<float> (box.getX() + s * 0.24f, box.getY() + s * 0.08f, s * 0.46f, s * 0.3f);
    g.fillRoundedRectangle (shutter, 1.0f);
    g.setColour (ink);
    g.fillRect (shutter.withTrimmedLeft (shutter.getWidth() * 0.62f).reduced (0.0f, s * 0.06f).withWidth (s * 0.09f));
    g.setColour (hole);
    g.fillRoundedRectangle (juce::Rectangle<float> (box.getX() + s * 0.16f, box.getY() + s * 0.52f, s * 0.68f, s * 0.36f), 1.2f);
}

void PresetBar::resized()
{
    auto r = getLocalBounds();
    previous.setBounds (r.removeFromLeft (24));
    r.removeFromLeft (4);
    save.setBounds (r.removeFromRight (26));
    r.removeFromRight (4);
    dice.setBounds (r.removeFromRight (26));
    r.removeFromRight (2);
    riskButton.setBounds (r.removeFromRight (58));
    r.removeFromRight (4);
    next.setBounds (r.removeFromRight (24));
    r.removeFromRight (4);
    name.setBounds (r);
}

void PresetBar::refresh()
{
    showRisk();         // (16-12-2026: the other interface's bar may have changed it)
    const auto current = proc.getPresetName();
    if (current != shown || name.getButtonText().isEmpty())
    {
        // A preset chosen (not the one an instance opens with) waits to be used (tick).
        pending = {};
        if (! shown.isEmpty() || name.getButtonText().isNotEmpty())
        {
            pending.name = current;
            pending.since = juce::Time::getMillisecondCounterHiRes();
            LiveTelemetry::Frame f;     // a note already sounding (a tail of the one before) does not count as playing it
            pending.noteBefore = proc.engine.live.read (f) && f.voice != 0 ? f.noteOrder : 0u;
        }
        shown = current;
        name.setButtonText (current.isNotEmpty() ? ReanimaProcessor::shownPresetName (current) : P::u8 ("Sin preset"));

        // A factory preset says what it is for.
        juce::String tip = P::u8 ("Presets. Los de fábrica (250, en 12 categorías por lo que suenan, y por etiquetas de género, carácter, "
                                  "motor y módulo) son plantillas: cambian motor, envolvente, timbre, efectos y, algunos, ARP · SEQ, STEP FX "
                                  "y CHD, y conservan tu sample. Los retirados siguen en «Archivo». Los tuyos se guardan en Documentos/Blackpanda/Reanima/Presets: "
                                  "«— Parámetros» conserva el sample que tengas; «— Parámetros + Sample» trae el suyo.");
        for (int i = 0; i < (int) Factory::presets().size(); ++i)
            if (ReanimaProcessor::factoryPresetName (i) == current)
            {
                const auto& f = Factory::presets()[(size_t) i];
                tip = P::u8 (f.category) + P::u8 (" · ") + P::u8 (f.why) + P::u8 ("\nPara: ") + P::u8 (f.use);
                for (const auto* t : { f.genres, f.character, f.modules })
                    if (t != nullptr && *t != 0)
                        tip << "\n" << P::u8 (t).replace ("|", P::u8 (" · "));
                if (f.arp != nullptr)
                    tip << P::u8 ("\nARP · SEQ: ") << P::u8 (f.arp);
                if (f.stepFx != nullptr)
                    tip << P::u8 ("\nSTEP FX: ") << P::u8 (f.stepFx);
            }
        name.setTooltip (tip);
    }
}

// A use counts once the preset chosen has stayed loaded for useSeconds and notes were played with it: browsing
// with the arrows does not count (with only 20 candidates, browsing pushed out the presets really used before
// they reached 5 uses). Called by the editor's timer.
void PresetBar::tick()
{
    if (pending.name.isEmpty() || pending.counted)
        return;
    if (! pending.played)
    {
        LiveTelemetry::Frame f;
        pending.played = proc.engine.live.read (f) && f.voice != 0 && f.noteOrder != pending.noteBefore;
    }
    if (pending.played && juce::Time::getMillisecondCounterHiRes() - pending.since >= useSeconds * 1000.0)
    {
        pending.counted = true;
        if (pending.name != proc.getPresetName())
            return;
        juce::String print;     // a user preset with the print of its file
        for (const auto& f : proc.getPresets())
            if (f.getFileNameWithoutExtension() == pending.name)
                print = PresetUsage::printOfFile (f);
        countUse (pending.name, print);
    }
}

// ♥ FAVS: at most 20, and at most 20 more presets counted on their way there (PresetUsage).
juce::StringArray PresetBar::favourites()
{
    return PresetUsage (settings()).favourites();
}

bool PresetBar::setFavourite (const juce::String& presetName, bool on)
{
    return PresetUsage (settings()).setFavourite (presetName, on);
}

juce::PropertiesFile& PresetBar::settingsFile() { return settings(); }

bool PresetBar::autoFavourites() { return settings().getBoolValue ("autoFavourites", true); }

// A preset used (tick) counts once here (only on this computer, nothing is sent anywhere); with
// automatic marking on, one used five times becomes a favourite, unless it was taken out by hand.
void PresetBar::countUse (const juce::String& presetName, const juce::String& print)
{
    if (presetName.isEmpty() || presetName == P::u8 ("Dado") || presetName == P::u8 ("Suerte") || (presetName.startsWith (P::u8 ("Dado ")) && presetName.containsChar ('/')))
        return;
    PresetUsage (settings()).countUse (presetName, print, autoFavourites());
}

// The records of presets that are gone are forgotten, and a user preset renamed in the Explorer keeps its own.
void PresetBar::tidyUsage (const juce::Array<juce::File>& presets)
{
    juce::StringArray names;
    for (int k = 0; k < (int) Factory::presets().size(); ++k)
        names.add (ReanimaProcessor::factoryPresetName (k));
    juce::StringArray userNames;
    for (const auto& f : presets)
        userNames.add (f.getFileNameWithoutExtension());
    PresetUsage usage (settings());
    juce::StringArray unclaimed;
    for (const auto& n : userNames)
    {
        bool recorded = false;
        for (const auto& r : usage.entries())
            recorded = recorded || r.name == n;
        if (! recorded)
            unclaimed.add (n);
    }
    usage.tidy ([&] (const juce::String& n) { return names.contains (n) || userNames.contains (n); }, unclaimed,
                [&] (const juce::String& n)
                {
                    for (const auto& f : presets)
                        if (f.getFileNameWithoutExtension() == n)
                            return PresetUsage::printOfFile (f);
                    return juce::String();
                });
}

void PresetBar::apply (const juce::String& presetName)
{
    for (int i = 0; i < (int) Factory::presets().size(); ++i)
        if (ReanimaProcessor::factoryPresetName (i) == presetName)
        {
            proc.applyFactoryPreset (i);
            return;
        }
    for (const auto& f : proc.getPresets())
        if (f.getFileNameWithoutExtension() == presetName)
        {
            openPreset (f);
            return;
        }
}

// The factory templates come first, in the menu's order (category after category: from the last preset of one, the
// next arrow goes to the first of the next), then the user's presets.
void PresetBar::step (int direction)
{
    const auto presets = proc.getPresets();
    // 13-12-2026: the arrows walk the Archivo only from one of its presets
    bool inArchive = false;
    for (int i = 0; i < (int) Factory::presets().size(); ++i)
        inArchive = inArchive || (Factory::presets()[(size_t) i].archived && ReanimaProcessor::factoryPresetName (i) == proc.getPresetName());
    std::vector<int> order;
    for (int i : Factory::menuOrder())
        if (inArchive || ! Factory::presets()[(size_t) i].archived)
            order.push_back (i);
    const int factory = (int) order.size(), total = factory + presets.size();
    if (total == 0)
        return;

    int index = -1;
    for (int i = 0; i < total && index < 0; ++i)
        if ((i < factory ? ReanimaProcessor::factoryPresetName (order[(size_t) i]) : presets[i - factory].getFileNameWithoutExtension()) == proc.getPresetName())
            index = i;
    index = index < 0 ? (direction > 0 ? 0 : total - 1) : (index + direction + total) % total;
    if (index < factory)
        proc.applyFactoryPreset (order[(size_t) index]);
    else
        openPreset (presets[index - factory]);
    refresh();
}

void PresetBar::showMenu()
{
    const auto presets = proc.getPresets();
    // A favourite whose preset is gone (deleted, or its file moved) is forgotten; one renamed keeps its place.
    tidyUsage (presets);
    const auto favs = favourites();
    auto menu = buildMenu (favs, presets);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&name),
                        [safe = juce::Component::SafePointer<PresetBar> (this), presets, favs] (int result)
    {
        if (safe == nullptr)        // the window closed with the menu open: its answer comes afterwards
            return;
        if (result >= 5000 && result < 5000 + favs.size())
            safe->apply (favs[result - 5000]);
        else if (result == 4999)
        {
            settings().setValue ("autoFavourites", ! autoFavourites());
            settings().saveIfNeeded();
        }
        else if (result >= 1 && result <= presets.size())
            safe->openPreset (presets[result - 1]);
        else if (result >= 2000 && result < 2000 + (int) Factory::presets().size())
            safe->proc.applyFactoryPreset (result - 2000);
        else if (result == 1000)
            safe->askName();
        else if (result == 1001)
        {
            safe->proc.getPresetFolder().createDirectory();
            safe->proc.getPresetFolder().startAsProcess();
        }
        safe->refresh();
    });
}

juce::PopupMenu PresetBar::buildMenu (const juce::StringArray& favs, const juce::Array<juce::File>& presets)
{
    const auto& factory = Factory::presets();
    juce::PopupMenu menu;

    // The categories, each a submenu; the one in use is ticked, and so is its category. FAVS comes first, a
    // category like the others holding only the presets marked with the heart.
    menu.addSectionHeader (P::u8 ("CATEGORÍAS · se aplican a tu sample"));
    {
        juce::PopupMenu sub;
        bool current = false;
        for (int i = 0; i < favs.size(); ++i)
        {
            auto item = presetItem (favs[i], 5000 + i, favs[i] == proc.getPresetName());
            current = current || item.isTicked;
            sub.addItem (std::move (item));
        }
        if (favs.isEmpty())
            sub.addItem (-1, P::u8 ("Pulsa el corazón de un preset para guardarlo aquí"), false);
        else if (favs.size() >= PresetUsage::maxFavourites)
            sub.addItem (-1, P::u8 ("FAVS lleno: 20 como máximo, por usos"), false);
        sub.addSeparator();
        sub.addItem (4999, P::u8 ("Marcar automáticamente los más usados"), true, autoFavourites());
        menu.addSubMenu (P::u8 ("♥ FAVS"), sub, true, nullptr, current);
    }
    // the ones that bring a pattern (or CHD) say so
    const auto factoryItem = [&] (int i)
    {
        const auto presetName = ReanimaProcessor::factoryPresetName (i);
        const auto& f = factory[(size_t) i];
        const bool chd = Factory::hasTag (f, Factory::TagModule, "CHD");
        const auto label = P::u8 (f.name) + (f.arp != nullptr ? P::u8 ("  ·  ARP") : juce::String())
                                          + (f.stepFx != nullptr ? P::u8 ("  ·  STEP FX") : juce::String())
                                          + (chd ? P::u8 ("  ·  CHD") : juce::String());
        return presetItem (presetName, 2000 + i, presetName == proc.getPresetName(), label);
    };
    // 13-12-2026: twelve categories by what the sound is; «Inicio» (Fiel al sample) a line of its own; the Archivo
    // (presets retired in 3.1, still there for projects and favourites) at the end, by family.
    for (const auto* category : Factory::categories())
    {
        const bool archive = juce::String (category) == Factory::archiveCategory;
        juce::PopupMenu sub;
        bool current = false;
        if (archive)
        {
            sub.addItem (-1, P::u8 ("Retirados en la 3.1: siguen sonando igual en tus proyectos y en FAVS"), false);
            for (const auto* family : Factory::categories())
            {
                juce::PopupMenu inner;
                bool innerCurrent = false;
                for (int i = 0; i < (int) factory.size(); ++i)
                    if (factory[(size_t) i].archived && juce::String (factory[(size_t) i].family) == juce::String (family))
                    {
                        auto item = factoryItem (i);
                        innerCurrent = innerCurrent || item.isTicked;
                        inner.addItem (std::move (item));
                    }
                if (inner.getNumItems() > 0)
                    sub.addSubMenu (P::u8 (family), inner, true, nullptr, innerCurrent);
                current = current || innerCurrent;
            }
        }
        else
            for (int i = 0; i < (int) factory.size(); ++i)
                if (juce::String (factory[(size_t) i].category) == juce::String (category))
                {
                    auto item = factoryItem (i);
                    current = current || item.isTicked;
                    sub.addItem (std::move (item));
                }
        if (archive)
            menu.addSeparator();
        if (! archive && sub.getNumItems() == 1)
        {
            for (int i = 0; i < (int) factory.size(); ++i)
                if (juce::String (factory[(size_t) i].category) == juce::String (category))
                    menu.addItem (factoryItem (i));
        }
        else if (sub.getNumItems() > 0)
            menu.addSubMenu (P::u8 (category), sub, true, nullptr, current);
        // after the twelve, the same presets found by their tags, as in the Explorer
        if (juce::String (category) == juce::String (Factory::categories()[Factory::categories().size() - 2]))
        {
            juce::PopupMenu byTag;
            static const char* const kinds[] = { "Género", "Carácter", "Motor y módulo" };
            for (int k = 0; k < Factory::numTagKinds; ++k)
            {
                juce::PopupMenu kindMenu;
                for (const auto& tag : Factory::tags (k))
                {
                    juce::PopupMenu tagMenu;
                    bool tagCurrent = false;
                    for (int i = 0; i < (int) factory.size(); ++i)
                        if (! factory[(size_t) i].archived && Factory::hasTag (factory[(size_t) i], k, tag))
                        {
                            auto item = factoryItem (i);
                            tagCurrent = tagCurrent || item.isTicked;
                            tagMenu.addItem (std::move (item));
                        }
                    kindMenu.addSubMenu (tag + "  (" + juce::String (tagMenu.getNumItems()) + ")", tagMenu, true, nullptr, tagCurrent);
                }
                byTag.addSubMenu (P::u8 (kinds[k]), kindMenu);
            }
            menu.addSeparator();
            menu.addSubMenu (P::u8 ("Buscar por etiqueta"), byTag);
        }
    }

    menu.addSectionHeader ("TUS PRESETS");
    for (int i = 0; i < presets.size(); ++i)
    {
        const auto file = presets[i];
        // a preset that brings its sample says so (loading it changes the sample); a settings-only one keeps it
        const bool withSample = ReanimaProcessor::presetKindOf (file) == ReanimaProcessor::PresetKind::WithSample;
        menu.addItem (presetItem (file.getFileNameWithoutExtension(), i + 1, file.getFileNameWithoutExtension() == proc.getPresetName(),
                                  withSample ? file.getFileNameWithoutExtension() + P::u8 ("  ·  con sample") : juce::String(),
                                  [safe = juce::Component::SafePointer<PresetBar> (this), file]
                                  {
                                      if (safe != nullptr)
                                          safe->confirmDelete (file);
                                  }));
    }
    if (presets.isEmpty())
        menu.addItem (-1, P::u8 ("Todavía no has guardado ninguno"), false);
    menu.addSeparator();
    menu.addItem (1000, P::u8 ("Guardar como…"));
    menu.addItem (1001, "Abrir la carpeta de presets");

    return menu;
}

void PresetBar::confirmDelete (const juce::File& file)
{
    const auto presetName = file.getFileNameWithoutExtension();
    auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::WarningIcon, P::u8 ("Borrar preset"),
                       P::u8 ("¿Borrar el preset «") + presetName + P::u8 ("»?\n\nEl archivo va a la papelera de tu ordenador. Los proyectos que lo "
                       "usan siguen sonando igual: guardan todo su sonido dentro."), P::u8 ("Borrar"), P::u8 ("Cancelar"), this);
    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<PresetBar> (this), file] (int result)
    {
        if (safe == nullptr || result != 1)
            return;
        if (! removePreset (safe->proc, file))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Reanima", P::u8 ("No se pudo borrar el preset."));
        safe->refresh();
    });
}

bool PresetBar::removePreset (ReanimaProcessor& p, const juce::File& file)
{
    const auto name = file.getFileNameWithoutExtension();
    if (! p.deletePreset (file))
        return false;
    PresetUsage (settings()).forget (name);
    return true;
}

// Two independent boxes (06-12-2026): the version with only the settings (for other samples) and the version with the
// sample (the whole sound). Either, or both: two presets of their own, the same base name and the kind after it.
void PresetBar::askName()
{
    struct Versions : public juce::Component
    {
        juce::ToggleButton settingsBox { P::u8 ("Guardar versión solo con parámetros") },
                           sampleBox { P::u8 ("Guardar versión con parámetros + sample") };
        juce::Label settingsHelp, sampleHelp, result;

        explicit Versions (bool hasSample)
        {
            for (auto* b : { &settingsBox, &sampleBox })
            {
                b->setColour (juce::ToggleButton::tickColourId, Theme::accent);
                addAndMakeVisible (*b);
            }
            const auto help = [this] (juce::Label& l, const juce::String& text)
            {
                l.setText (text, juce::dontSendNotification);
                l.setFont (Theme::font (11.5f));
                l.setColour (juce::Label::textColourId, Theme::dim);
                addAndMakeVisible (l);
            };
            help (settingsHelp, P::u8 ("Toda la configuración, sin el sample: para aplicarla a otros samples. Al cargarla, el sample que tengas se queda."));
            help (sampleHelp, hasSample ? P::u8 ("La configuración y el sample original: el sonido completo, tal como lo has creado.")
                                        : P::u8 ("No hay ningún sample cargado: esta versión no se puede guardar."));
            help (result, {});
            result.setColour (juce::Label::textColourId, Theme::text);
            result.setMinimumHorizontalScale (0.7f);
            if (! hasSample)
            {
                sampleBox.setToggleState (false, juce::dontSendNotification);
                sampleBox.setEnabled (false);
            }
            setSize (460, 140);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            settingsBox.setBounds (r.removeFromTop (24));
            settingsHelp.setBounds (r.removeFromTop (30).withTrimmedLeft (24));
            sampleBox.setBounds (r.removeFromTop (24));
            sampleHelp.setBounds (r.removeFromTop (30).withTrimmedLeft (24));
            result.setBounds (r);
        }

        void show (const juce::String& name)
        {
            juce::StringArray names;
            if (settingsBox.getToggleState())
                names.add (P::u8 ("«") + ReanimaProcessor::presetVersionName (name, false) + P::u8 ("»"));
            if (sampleBox.getToggleState())
                names.add (P::u8 ("«") + ReanimaProcessor::presetVersionName (name, true) + P::u8 ("»"));
            result.setText (ReanimaProcessor::presetBaseName (name).trim().isEmpty() ? juce::String()
                            : names.isEmpty() ? P::u8 ("Marca al menos una casilla.")
                            : P::u8 ("Se guardará: ") + names.joinIntoString (P::u8 (" y ")), juce::dontSendNotification);
        }
    };

    const bool hasSample = proc.hasSampleLoaded();
    auto versions = std::make_shared<Versions> (hasSample);
    versions->settingsBox.setToggleState (settings().getBoolValue ("presetSaveSettings", false), juce::dontSendNotification);
    if (hasSample)
        versions->sampleBox.setToggleState (settings().getBoolValue ("presetSaveSample", true), juce::dontSendNotification);
    if (! hasSample)
        versions->settingsBox.setToggleState (true, juce::dontSendNotification);

    auto* window = new juce::AlertWindow ("Guardar preset", P::u8 ("Nombre del preset:"), juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", ReanimaProcessor::presetBaseName (proc.getPresetName()));
    window->addCustomComponent (versions.get());
    auto* nameEditor = window->getTextEditor ("name");
    // (the boxes' own functions do not keep the boxes: a circle that was never freed, UI-14)
    const auto update = [versions = versions.get(), nameEditor] { versions->show (nameEditor != nullptr ? nameEditor->getText() : juce::String()); };
    if (nameEditor != nullptr)
        nameEditor->onTextChange = update;
    versions->settingsBox.onClick = update;
    versions->sampleBox.onClick = update;
    update();
    window->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    saveDialog = window;
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<PresetBar> (this), window, versions, hasSample] (int result)
    {
        if (result != 1 || safe == nullptr)
            return;
        const auto name = window->getTextEditorContents ("name");
        const bool settingsOnly = versions->settingsBox.getToggleState();
        const bool withSample = versions->sampleBox.getToggleState() && hasSample;
        if (! settingsOnly && ! withSample)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Reanima", P::u8 ("No se ha guardado nada: marca al menos una de las dos casillas."));
            return;
        }
        if (ReanimaProcessor::presetBaseName (name).trim().isEmpty())
            return;
        settings().setValue ("presetSaveSettings", settingsOnly);
        if (hasSample)
            settings().setValue ("presetSaveSample", withSample);
        settings().saveIfNeeded();

        const auto save = [safe, name, settingsOnly, withSample]
        {
            if (safe == nullptr)
                return;
            if (! safe->proc.savePresetVersions (name, settingsOnly, withSample))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Reanima", "No se pudo guardar el preset.");
            safe->refresh();
        };
        // a version that is there already is replaced only when said so
        juce::StringArray existing;
        for (const auto& f : safe->proc.presetVersionFiles (name, settingsOnly, withSample))
            if (f.existsAsFile())
                existing.add (P::u8 ("«") + f.getFileNameWithoutExtension() + P::u8 ("»"));
        if (existing.isEmpty())
        {
            save();
            return;
        }
        auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::QuestionIcon, P::u8 ("Ya existe"),
                           (existing.size() == 1 ? P::u8 ("Ya hay un preset ") : P::u8 ("Ya hay presets ")) + existing.joinIntoString (P::u8 (" y "))
                               + P::u8 (".\n\n¿Reemplazarlo") + (existing.size() == 1 ? juce::String() : juce::String ("s")) + "?",
                           P::u8 ("Reemplazar"), P::u8 ("Cancelar"), safe.getComponent());
        juce::AlertWindow::showAsync (options, [save] (int answer) { if (answer == 1) save(); });
    }), true);
}

void PresetBar::openPreset (const juce::File& file)
{
    ReanimaProcessor::PresetLoad found;
    proc.loadPreset (file, &found);
    if (found.sampleMissing)
        sampleMissing (file, found);
}

// The preset's sample is not where it was, and the preset has no copy of it: its settings are on the sample that was
// loaded (said so: it is not the sound saved), and the sample can be looked for or chosen.
void PresetBar::sampleMissing (const juce::File& preset, const ReanimaProcessor::PresetLoad& found)
{
    const auto text = P::u8 ("El preset «") + preset.getFileNameWithoutExtension() + P::u8 ("» usa el sample «") + found.sampleName
                    + P::u8 ("», que ya no está en:\n") + found.samplePath.getFullPathName()
                    + P::u8 ("\n\nSe han cargado sus ajustes sobre el sample que tenías: no es el sonido que se guardó.");
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle (P::u8 ("Falta el sample del preset"))
                       .withMessage (text).withButton (P::u8 ("Buscarlo en mis bibliotecas")).withButton (P::u8 ("Elegir el archivo...")).withButton (P::u8 ("Seguir así"))
                       .withAssociatedComponent (this);
    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<PresetBar> (this), preset, found] (int result)
    {
        if (safe == nullptr)
            return;
        if (result == 1)
            safe->searchSample (preset, found);
        else if (result == 2)
            safe->chooseSample (preset, found);
    });
}

// In the browser's libraries (Live's, Splice's, the added ones), off the message thread: a file of the same name whose
// audio has the print saved (any file of that name, if the preset has no print).
void PresetBar::searchSample (const juce::File& preset, const ReanimaProcessor::PresetLoad& found)
{
    auto roots = SampleBrowser::libraryFolders();
    roots.insert (roots.begin(), found.samplePath.getParentDirectory());        // (not there: nothing is found in it)
    const auto wanted = found.samplePath.getFileName();
    if (searchStop != nullptr)
        searchStop->store (true);           // a search before this one
    searchStop = std::make_shared<std::atomic<bool>> (false);
    if (searchPool == nullptr)
        searchPool = std::make_unique<JobPool> ("Reanima buscar sample");
    searchPool->addJob ([safe = juce::Component::SafePointer<PresetBar> (this), stop = searchStop, preset, found, roots, wanted]
    {
        juce::File hit;
        for (const auto& root : roots)
        {
            if (! root.isDirectory())
                continue;
            // (every file, not only those of that name: so that a closing window stops it at once)
            for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles))
            {
                if (stop->load())
                    return;
                const auto f = entry.getFile();
                if (! f.getFileName().equalsIgnoreCase (wanted))
                    continue;
                if (found.samplePrint == 0 || Catalog::printOfFile (f) == found.samplePrint)
                {
                    hit = f;
                    break;
                }
            }
            if (hit != juce::File())
                break;
        }
        juce::MessageManager::callAsync ([safe, preset, found, hit]
        {
            if (safe == nullptr)
                return;
            if (hit != juce::File())
            {
                safe->proc.loadPresetWithSample (preset, hit);
                safe->refresh();
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, P::u8 ("Sample encontrado"),
                                                        P::u8 ("El preset suena ahora con su sample, encontrado en:\n") + hit.getFullPathName());
                return;
            }
            auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle (P::u8 ("No se ha encontrado"))
                               .withMessage (P::u8 ("No está en tus bibliotecas con su nombre («") + found.samplePath.getFileName()
                                             + P::u8 ("»). Si lo renombraste o está en otra carpeta, elígelo a mano."))
                               .withButton (P::u8 ("Elegir el archivo...")).withButton (P::u8 ("Seguir así")).withAssociatedComponent (safe.getComponent());
            juce::AlertWindow::showAsync (options, [safe, preset, found] (int result)
            {
                if (safe != nullptr && result == 1)
                    safe->chooseSample (preset, found);
            });
        });
    });
}

void PresetBar::chooseSample (const juce::File& preset, const ReanimaProcessor::PresetLoad& found)
{
    sampleChooser = std::make_unique<juce::FileChooser> (P::u8 ("Elegir el sample de «") + preset.getFileNameWithoutExtension() + P::u8 ("»"),
                                                         found.samplePath.getParentDirectory().isDirectory() ? found.samplePath.getParentDirectory()
                                                                                                             : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                         "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    sampleChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                [safe = juce::Component::SafePointer<PresetBar> (this), preset, found] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (safe == nullptr || ! file.existsAsFile())
            return;
        const auto load = [safe, preset, file]
        {
            if (safe != nullptr)
            {
                safe->proc.loadPresetWithSample (preset, file);
                safe->refresh();
            }
        };
        // a print saved and a different audio: said before it is used (the sound will not be the one saved)
        if (found.samplePrint != 0 && Catalog::printOfFile (file) != found.samplePrint)
        {
            auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle (P::u8 ("No es el mismo audio"))
                               .withMessage (P::u8 ("Ese archivo no tiene el mismo audio que el sample guardado: el preset no sonará como se guardó. ¿Usarlo igualmente?"))
                               .withButton (P::u8 ("Usarlo")).withButton (P::u8 ("Cancelar")).withAssociatedComponent (safe.getComponent());
            juce::AlertWindow::showAsync (options, [load] (int result) { if (result == 1) load(); });
        }
        else
            load();
    });
}

//==============================================================================
//==============================================================================
ReanimaEditor::ReanimaEditor (ReanimaProcessor& p)
    : AudioProcessorEditor (&p), proc (p), presetBar (p), fxPage (p), waveform (p)
{
    setLookAndFeel (&look);
    auto& state = proc.apvts;
    ModDrag::canModulate = [] (int param) { return param >= 0 && param < P::Count && SynthEngine::destOf (param) != P::DstNone; };
    ModDrag::connect = [] (juce::Component& knob, int source, int param)
    {
        if (auto* ed = knob.findParentComponentOfClass<ReanimaEditor>())
            ed->connectModulation (knob, source, param);
    };
    ModDrag::showMenu = [] (juce::Component& knob, int param)
    {
        if (auto* ed = knob.findParentComponentOfClass<ReanimaEditor>())
            ed->showModulationMenu (knob, param);
    };

    content.addAndMakeVisible (header);

    loadButton.setButtonText ("Cargar");
    loadButton.setTooltip (P::u8 ("Abre un archivo de audio. También puedes arrastrarlo sobre la forma de onda. "
                                    "De uno que dure más de dos minutos se cargan los dos primeros."));
    loadButton.setColour (juce::TextButton::textColourOffId, Theme::text);
    loadButton.onClick = [this] { openFileChooser(); };
    content.addAndMakeVisible (loadButton);
    browseButton.setTooltip (P::u8 ("Explorador de samples: tus carpetas de Ableton Live (también las de Splice: lo que Live descarga "
                                    "de su pestaña Splice y la carpeta de la app de Splice) y las que añadas. Clic escucha, doble clic carga. "
                                    "Ableton no deja arrastrar desde su pestaña Splice a un plug-in de otra marca: desde aquí sí llegas a esos samples."));
    browseButton.onClick = [this] { showBrowser (browseButton.getToggleState()); };
    content.addAndMakeVisible (browseButton);

    sampleLabel.setFont (Theme::font (15.0f, true));
    sampleLabel.setBorderSize ({});
    rootLabel.setFont (Theme::font (12.5f));
    rootLabel.setBorderSize ({});
    content.addAndMakeVisible (sampleLabel);
    content.addAndMakeVisible (rootLabel);

    rootLabel.setMinimumHorizontalScale (0.7f);
    sampleLabel.setMinimumHorizontalScale (0.7f);
    content.addAndMakeVisible (presetBar);

    snapToggle = make<Toggle> (state, P::SnapC, "Snap a C");
    // Snap a C is the user's choice: it stays through presets, the dice and saving (setSnapPreference).
    snapToggle->button.onClick = [this] { proc.setSnapPreference (snapToggle->button.getToggleState()); updateSampleInfo(); };
    snapToggle->button.setTooltip (P::u8 ("Afina el sample al Do más cercano. Si lo activas, se queda activado aunque cambies de preset, "
                                          "uses el dado o vuelvas a abrir el proyecto."));
    content.addAndMakeVisible (*snapToggle);


    engineChoice = make<Choice> (state, P::Engine, false);
    content.addAndMakeVisible (*engineChoice);

    tabs.setTabBarDepth (tabDepth);
    tabs.setOutline (0);
    tabs.addTab ("SAMPLE", Theme::bg, &samplePage, false);
    tabs.addTab (P::u8 ("EDICIÓN"), Theme::bg, &editPage, false);
    tabs.addTab (P::u8 ("FILTRO · MOD"), Theme::bg, &filterPage, false);
    tabs.addTab ("MATRIZ", Theme::bg, &matrixPage, false);
    tabs.addTab (P::u8 ("CHD · ARP · SEQ"), Theme::bg, &arpPage, false);
    tabs.addTab ("FX", Theme::bg, &fxPage, false);
    tabs.addTab ("STEP FX", Theme::bg, &stepFxPage, false);
    // (16-12-2026: these pages are never shown; their panels are moved into the Nueva's pages, see openNueva)
    const char* tabHelp[] = { "El alma del sonido: el sample, el motor, el timbre, la envolvente y la voz.", "Recorte, fundidos, bucle, ganancia y envolvente de pitch.", "Filtro, segunda envolvente, macros y LFO.",
                              "Conecta fuentes de modulación con destinos.", "Tonalidad, acordes (CHD), arpegiador y secuenciador.",
                              "Efectos: cadena Main y dos buses en paralelo.",
                              "Tres carriles de pasos que mueven efectos a ritmo, antes de MASTER." };
    static_assert (std::size (tabHelp) == 7, "a tooltip for each tab");
    for (int i = 0; i < tabs.getNumTabs(); ++i)
    {
        auto* tab = tabs.getTabbedButtonBar().getTabButton (i);
        tab->setTooltip (P::u8 (tabHelp[i]));
        // The on/off switch of its section, beside the name (owned by the tab). SAMPLE and EDICIÓN have none: they are
        // the sound itself. The guides of the tabs are in the general "?" menu.
        const int power = i == 2 ? P::SecFilterMod : i == 3 ? P::SecMatrix : i == 4 ? P::SecChdSeq : i == 5 ? P::SecFx : i == 6 ? P::StepFxOn : -1;
        if (power >= 0)
        {
            auto* sp = new SectionPower (state, power);
            // CHD · ARP · SEQ's switch also opens and closes CHD's keyboard panel under the window: only a click on it
            // (a preset, undo or automation leave the panel as it is; the user's choice, 09-12-2026)
            // (13-12-2026: it no longer opens or closes the keyboard: that is the keyboard button's, in the header)
            tab->setExtraComponent (sp, juce::TabBarButton::afterText);
            juce::Component* pages[] = { nullptr, nullptr, &filterPage, &matrixPage, &arpPage, &fxPage, &stepFxPage };
            dimmed.push_back ({ pages[i], power, std::make_unique<DimCover>() });
            pages[i]->addChildComponent (*dimmed.back().cover);
        }
        tab->addMouseListener (&tabClick, false);
    }
    tabClick.clicked = [this]
    {
        if (browser != nullptr && browser->isVisible())
            showBrowser (false);
    };
    content.addAndMakeVisible (tabs);

    // Undo and redo, on the free end of the tab row: there on every page.
    undoButton.setTooltip (P::u8 ("Deshace el último cambio: un mando, un preset, una tirada del dado, una edición del sample, un sample cargado, "
                                  "los patrones de ARP · SEQ y STEP FX, los cortes de Slice o SYNC DAW."));
    redoButton.setTooltip (P::u8 ("Vuelve a hacer lo deshecho."));
    undoButton.onClick = [this] { proc.undo(); };
    redoButton.onClick = [this] { proc.redo(); };
    helpButton.setTooltip (P::u8 ("Ayuda: el tour de bienvenida, la guía rápida, la guía de cada página, el calibrado del teclado MIDI y "
                                  "el registro de errores (un punto rojo avisa de que hay una incidencia nueva). "
                                  "Con una guía abierta, la cierra."));
    helpButton.setColour (juce::TextButton::buttonColourId, Theme::accent.withAlpha (0.3f));
    helpButton.onClick = [this] { showHelpMenu (helpButton); };
    keysButton.setComponentID ("keys-panel");
    keysButton.setTooltip (P::u8 ("Muestra u oculta el teclado bajo la ventana: un teclado de sampler que puedes tocar con el ratón y que enseña "
                                  "las notas que suenan. Con CHD encendido muestra los botones de acorde y los grados. Se recuerda para "
                                  "todos los proyectos."));
    keysButton.onClick = [this] { toggleKeysPanel(); };
    content.addAndMakeVisible (keysButton);
    content.addChildComponent (logDot);
    for (auto* b : { &undoButton, &redoButton, &helpButton })
    {
        b->setColour (juce::TextButton::textColourOffId, Theme::text);
        content.addAndMakeVisible (b);
    }


    buildPages();
    buildGuide();
    addAndMakeVisible (content);
    sendLookAndFeelChange();    // the controls were built before they had a parent to take it from

    proc.addChangeListener (this);

    // The size the user chose last time, or as large as fits the screen up to 100 %: on a 4K
    // display at 300 % Windows offers only 1280 x 720 points.
    // The keyboard panel, under everything: open or closed as the user left it (the keyboard button in the header)
    chdPanel = std::make_unique<ChdKeysPanel> (proc);
    content.addChildComponent (*chdPanel);
    chdPanelShown = settings().getBoolValue ("keysPanel", true);       // a global preference, open the first time
    chdPanel->setVisible (chdPanelShown);
    keysButton.setToggleState (chdPanelShown, juce::dontSendNotification);
    // the interface: the Nueva, with the panels built above moved into its pages (16-12-2026)
    openNueva();
    // day or night, as the user left it on this computer (the ? menu)
    applyDayMode (settings().getBoolValue ("dayMode", false));

    setResizable (true, true);
    applySizeLimits();
    savedScale = (float) settings().getDoubleValue ("uiScale", 0.0);
    setScale (savedScale > 0.0f ? std::min (savedScale, screenMaxScale()) : screenFitScale(), false);

    waveform.sampleChanged();
    editView->sampleChanged();
    updateSampleInfo();
    timerCallback();
    startTimerHz (30);
    // The live drawings move with the screen's frames (at most about 60 a second).
    frames = std::make_unique<juce::VBlankAttachment> (this, [this] { liveFrame(); });

    // The first openings: the welcome tour, once the window is up.
    if (offerWelcome && ! proc.welcomeShown() && ! welcomeNever())
        juce::Timer::callAfterDelay (400, [safe = juce::Component::SafePointer<ReanimaEditor> (this)]
        {
            if (safe != nullptr && ! safe->guide->isRunning())
                safe->startWelcome();
        });
}

ReanimaEditor::~ReanimaEditor()
{
    HostWindow::unhook (std::exchange (hookedWindow, nullptr));
    frames.reset();         // no live frame while the drawings go
    if (sourceDragged)
        ModDrag::dragging = -1;     // a source of the matrix was being dragged: nobody would let it go (UI-15)
    proc.endOpenGestures();         // nor a knob or a handle held as the window closes (UI-09)
    chdPanel.reset();       // (a key held with the mouse is let go)
    stopTimer();
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

Section& ReanimaEditor::addSection (juce::Component& page, juce::String title, juce::Rectangle<int> bounds, juce::Colour c)
{
    sections.push_back (std::make_unique<Section> (std::move (title), c));
    auto& s = *sections.back();
    page.addAndMakeVisible (s);
    s.setBounds (bounds);
    return s;
}

void ReanimaEditor::buildPages()
{
    auto& st = proc.apvts;

    auto& rail = addSection (content, "SALIDA", { railX, margin, railWidth, designH - 2 * margin }, Theme::silver);

    // The master volume sits on the meter it moves; the rest of the output below.
    rail.row (82);
    rail.add (make<Knob> (st, P::Volume));
    rail.row();
    meter = &rail.add (make<OutputMeter>());
    rail.row (82);
    rail.add (make<Knob> (st, P::Width));
    rail.row (82);
    rail.add (make<Knob> (st, P::MonoBass));
    rail.row (28);
    rail.add (make<Toggle> (st, P::MonoOut));
    rail.row (24);
    sizeButton = &rail.add (make<juce::TextButton> ("100 %"));
    sizeButton->setTooltip (P::u8 ("Tamaño de la ventana. También puedes arrastrar la esquina inferior derecha, o hacer doble clic en la barra de "
                                   "la ventana para ponerla a la altura máxima (otro doble clic: el tamaño de antes). Se recuerda para la próxima vez."));
    sizeButton->setColour (juce::TextButton::textColourOffId, Theme::dim);
    sizeButton->onClick = [this] { showSizeMenu(); };

    buildSamplePage();
    buildEditPage();
    buildFilterPage();
    buildMatrixPage();
    buildArpPage();
    buildStepFxPage();

    for (auto& s : sections)
        s->resized();
}

// The guides' overlay, and how the guides of the pages find what they point at (16-12-2026: in the Nueva). The tours'
// steps are the Nueva's (NuevaUi::tourSteps, quickSteps) and TabGuides'.
void ReanimaEditor::buildGuide()
{
    guide = std::make_unique<GuideOverlay> ([this] (const GuideOverlay::Step& s) { showGuideStep (s); });
    content.addChildComponent (*guide);
    guide->setBounds (0, 0, designW, designH);

    // What the guides of the pages point at: found among what is on screen now (the visible page, the
    // controls of the engine chosen), so a step follows its control wherever the layout puts it.
    const auto visible = [this] (juce::Component* c)
    {
        auto& root = shownRoot();
        for (auto* p = c; p != nullptr && p != &root; p = p->getParentComponent())
            if (! p->isVisible())
                return false;
        return c != nullptr;
    };
    // A thing by its key: "text:<what a button says>", or its component ID.
    const auto find = [this] (const juce::String& key) -> juce::Component*
    {
        const bool byText = key.startsWith ("text:");
        const auto wanted = byText ? key.substring (5) : key;
        std::function<juce::Component* (juce::Component&)> walk = [&] (juce::Component& parent) -> juce::Component*
        {
            for (auto* c : parent.getChildren())
            {
                if (! c->isVisible() || c == guide.get())
                    continue;
                if (byText ? (dynamic_cast<juce::Button*> (c) != nullptr && dynamic_cast<juce::Button*> (c)->getButtonText() == wanted)
                           : c->getComponentID() == wanted)
                    return c;
                if (auto* found = walk (*c))
                    return found;
            }
            return nullptr;
        };
        return walk (shownRoot());
    };
    // The panel a thing belongs to: the nearest that holds it among the panels (sections), the rows of
    // the matrix, the slots of the effects and the bar of the editing tools; or the thing itself.
    const auto groupOf = [this] (juce::Component* c)
    {
        auto& root = shownRoot();
        for (auto* p = c; p != nullptr && p != &root; p = p->getParentComponent())
        {
            const auto id = p->getComponentID();
            if (id.startsWith ("s:") || id.startsWith ("fxslot:") || id.startsWith ("mrow:") || id == "edit-toolbar" || id == "fx-editor")
                return p;
        }
        return c;
    };
    const auto bounds = [this] (juce::Component* c)
    {
        return c != nullptr ? shownRoot().getLocalArea (c, c->getLocalBounds()) : juce::Rectangle<int>();
    };
    guideTargets.rect = [find, bounds] (const juce::String& key) { return bounds (find (key)); };
    guideTargets.group = [find, bounds, groupOf] (const juce::String& key)
    {
        auto* c = find (key);
        return c != nullptr ? bounds (groupOf (c)) : juce::Rectangle<int>();
    };
    const auto area = [visible, bounds] (juce::Component* c)
    {
        return [visible, bounds, c] { return visible (c) ? bounds (c) : juce::Rectangle<int>(); };
    };
    const auto card = [] (const char* name) { return [name] { return NuevaUi::card (name); }; };

    guideTargets.areas = {
        { "presetCard", card ("preset") },
        { "sampleCard", card ("sample") },
        { "keyCard", card ("key") },
        { "engineCard", card ("engine") },
        { "waveform", area (&waveform) },
        { "editView", area (editView) },
    };
}

// A guide's step (16-12-2026): its page, and on it the view it talks about. What it does not name is closed (MASTER,
// SIDECHAIN), and on SONIDO the editor is open only for EDICIÓN's steps.
void ReanimaEditor::showGuideStep (const GuideOverlay::Step& step)
{
    if (nueva == nullptr)
        return;
    const auto& view = step.view;
    nueva->showSidechain (false);
    nueva->showMaster (false);
    if (step.tab >= 0)
        nueva->setPage (step.tab);
    if (step.tab == NuevaUi::Sonido)
        nueva->setEditing (view == "editar");
    if (view.startsWith ("lfo"))
        nueva->showLfo (juce::jlimit (0, 2, view.getTrailingIntValue() - 1));
    if (view == "sidechain")
        nueva->showSidechain (true);
    if (view == "master")
        nueva->showMaster (true);
}

bool ReanimaEditor::welcomeNever() { return settings().getBoolValue ("welcomeNever", false); }

void ReanimaEditor::setWelcomeNever (bool never)
{
    settings().setValue ("welcomeNever", never);
    settings().saveIfNeeded();
}

// The first time: what is where, and how to start (the Nueva's tour). Short; the guides of each page go deeper.
void ReanimaEditor::startWelcome()
{
    if (nueva == nullptr)
        return;
    guide->start (nueva->tourSteps(), "Bienvenida", true);
    guide->onFinished = [this] (bool never)
    {
        proc.setWelcomeShown();
        if (never)
            setWelcomeNever (true);
    };
}

void ReanimaEditor::startQuickGuide()
{
    if (nueva != nullptr)
        guide->start (nueva->quickSteps(), P::u8 ("Guía rápida"));
}

void ReanimaEditor::startTabGuide (int page)
{
    guide->start (TabGuides::forTab (page, guideTargets), TabGuides::tabName (page));
}

void ReanimaEditor::buildSamplePage()
{
    auto& st = proc.apvts;
    constexpr int A = P::EngineRebuild, B = P::EngineReenvelope, C = P::EngineResynth, D = P::EngineHybrid, E = P::EngineGranular,
                  F = P::EngineDrone;

    // Each engine shows only the controls it uses.
    const auto onlyFor = [this] (juce::Component& c, std::initializer_list<int> engines) -> juce::Component&
    {
        int mask = 0;
        for (const int e : engines)
            mask |= 1 << e;
        engineControls.push_back ({ &c, mask });
        return c;
    };
    const auto sustained = [this]
    {
        // Sintetizador holds the note too.
        return (int) proc.paramValue (P::SustainType) == P::SustainHold
            || ((int) proc.paramValue (P::EnvMode) == P::EnvSynth && (int) proc.paramValue (P::Engine) <= P::EngineHybrid);
    };
    const auto granularSustain = [this] { return (int) proc.paramValue (P::SustainMode) == P::SustainGranular; };

    samplePage.addAndMakeVisible (waveform);
    samplePage.addAndMakeVisible (waveform.playheads);
    // MIDI / SONIDO / GRADO on the notes' labels: the user's choice for every project (13-12-2026)
    waveform.setNoteInfo (PresetBar::settingsFile().getIntValue ("noteInfo", NoteDots::ShowMidi));
    waveform.onNoteInfo = [] (int show) { PresetBar::settingsFile().setValue ("noteInfo", show); };

    auto& motor = addSection (samplePage, "MOTOR", {});
    motorPanel = &motor;
    playToggle = &motor.addToTitle (make<Toggle> (st, P::PlayMode, "ONE SHOT"), 86);
    // Motores nuevos (23-12-2026): on in every new sound; a project or preset saved before opens with it off
    onlyFor (motor.addToTitle (make<Toggle> (st, P::NewEngines), 116), { B, C, D, F });
    motor.row (46);
    // In E Warp only sets how fast the cloud travels: dimmed while it stands still.
    warpChoice = &motor.add (make<Choice> (st, P::WarpMode));
    dimUnless (onlyFor (*warpChoice, { A, B, C, D, E }),
               [this] { return (int) proc.paramValue (P::Engine) != P::EngineGranular || proc.paramValue (P::GranSpeed) != 0.0f; });
    onlyFor (motor.add (make<Choice> (st, P::SustainType)), { A, B, C, D });
    // Loop / Granular / Freeze: what the note holds on with once the sample is over. With Sustain Natural the note falls
    // as the sample does and never reaches it (measured 29-11-2026: the three sounded the same, 0.00 dB apart): dimmed.
    dimUnless (onlyFor (motor.add (make<Choice> (st, P::SustainMode)), { B, D }), sustained);
    // Trozo ONE SHOT on: MOTOR shows ONE SHOT's controls, and its switch and arrows here (13-12-2026)
    {
        auto& strip = motor.add (std::make_unique<SliceShotStrip> (proc), 0.8f);
        shotStrips.push_back (&strip);
        showOnly (motor, strip, [this] { return proc.shotModeOn(); });
    }
    motor.row (28);
    motor.add (make<Toggle> (st, P::Reverse));
    // Trozo ONE SHOT: Tal cual (off) or Sostener (on), beside Reverse while it is on (13-12-2026)
    showOnly (motor, motor.add (make<Toggle> (st, P::SliceShotHold)), [this] { return proc.shotModeOn(); });
    onlyFor (motor.add (make<Toggle> (st, P::Stretch)), { B, C, D });      // C reads it too (30-11-2026: shown there)
    motor.row();
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::Breath)), { A, B, C, D }), sustained);
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::BedLife)), { A }), sustained);        // Vida, 23-12-2026
    onlyFor (motor.add (make<Knob> (st, P::Variation)), { A, B, C, D });
    onlyFor (motor.add (make<Knob> (st, P::StartPos)), { A, B, C, D });
    // Transitorio (ms) only in C: in D it mixes two readings of the same audio and was measured to change nothing
    // (29-11-2026, 0.06 dB median); hidden there by the user's choice (30-11-2026). Golpe (Gan. trans. until 23-12-2026) acts in both.
    onlyFor (motor.add (make<Knob> (st, P::TransientMs)), { C });
    onlyFor (motor.add (make<Knob> (st, P::TransientGain, juce::String ("Golpe"))), { C });
    onlyFor (motor.add (make<Knob> (st, P::GrainMix)), { A, B, C, D });
    // Engine D: the sample in three, each at its level (23-12-2026). A sample not taken apart (a sound saved before, one of
    // more than 30 s) has only its Golpe, the level of its first moments.
    const auto inParts = [this] { const auto s = proc.getSample(); return s == nullptr || s->parts.valid(); };
    // (a pad or a choir strikes nothing: its Golpe and what it does on other notes are dimmed)
    const auto strikes = [this] { const auto s = proc.getSample(); return s == nullptr || ! s->parts.valid() || s->parts.struck; };
    motor.row();
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::ToneGain, juce::String ("Tono"))), { D }), inParts);
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::TransientGain, juce::String ("Golpe"))), { D }), strikes);
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::AirGain, juce::String ("Ruido"))), { D }), inParts);
    dimUnless (onlyFor (motor.add (make<Choice> (st, P::HitPitch), 1.9f), { D }), [inParts, strikes] { return inParts() && strikes(); });
    motor.row();
    // The sustain's own knobs act only when the note holds on (Sostenido): dimmed in Natural (30-11-2026).
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::GrainMs)), { B, D }), sustained);
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::Spray)), { B, D }), [sustained, granularSustain] { return sustained() && granularSustain(); });
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::GranSpeed)), { B, D }), [sustained, granularSustain] { return sustained() && granularSustain(); });
    onlyFor (motor.add (make<Knob> (st, P::Flatten)), { B, C, D });
    // on screen «Fundido» and «Mezcla», in the grain row (17-12-2026, the user: «Fundido gran.» and «Mezcla gran.» did not fit)
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::GrainFade, juce::String ("Fundido"))), { B, D }), sustained);
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::GrainBlend, juce::String ("Mezcla"))), { B, D }), sustained);
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::SustainMotion)), { B, D }),
               [this] { return (int) proc.paramValue (P::SustainType) == P::SustainHold; });
    onlyFor (motor.add (make<Knob> (st, P::Partials)), { C });
    onlyFor (motor.add (make<Knob> (st, P::NoiseLevel)), { C });

    // Engine E: the grain cloud.
    motor.row();
    onlyFor (motor.add (make<Knob> (st, P::GrainPos)), { E, F });
    for (const int id : { P::GrainMs, P::GrainShape, P::GrainDensity, P::Spray })
        onlyFor (motor.add (make<Knob> (st, id)), { E });
    // Ritmo beside Densidad, Coherente at the end of the next row: on one row with the four knobs neither fitted its text
    // («Cohere…», Ritmo empty; 17-12-2026)
    onlyFor (motor.add (make<Choice> (st, P::GrainSync), 1.25f), { E });
    motor.row();
    for (const int id : { P::GranSpeed, P::GrainPitch, P::GrainReverse, P::GrainWidth })
        onlyFor (motor.add (make<Knob> (st, id)), { E });
    onlyFor (motor.add (make<Toggle> (st, P::GrainCoherent), 1.25f, 28), { E });

    // Engine F: how the sample is read. Its spectrum has a panel of its own, beside the waveform.
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::DroneStretch)), { F }), [this] { return proc.paramValue (P::DroneFreeze) < 0.5f; });
    onlyFor (motor.add (make<Knob> (st, P::DroneWidth)), { F });
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::AirGain, juce::String ("Ruido"))), { F }), inParts);
    motor.row (46);
    onlyFor (motor.add (make<Choice> (st, P::WarpMode)), { F });   // F has room for it here, beside its size
    onlyFor (motor.add (make<Choice> (st, P::DroneSize)), { F });
    onlyFor (motor.add (make<Toggle> (st, P::DroneFreeze), 1.0f, 28), { F });

    // LOOP: the loop player instead of the engine: how it follows the tempo and what it found.
    // Normal: the loop round and round, warped to the project. Slice: a slice per key from Primera nota.
    const auto warping = [this] { return proc.paramValue (P::LoopWarp) > 0.5f; };
    motor.row (46);
    onlyFor (motor.add (make<Choice> (st, P::LoopKind)), { loopPanel, slicePanel });
    onlyFor (motor.add (make<Choice> (st, P::LoopBeats)), { loopPanel });
    dimUnless (onlyFor (motor.add (make<Choice> (st, P::LoopAlgo)), { loopPanel }), warping);
    onlyFor (motor.add (make<Choice> (st, P::LoopWinLen)), { loopPanel });
    onlyFor (motor.add (make<Choice> (st, P::SliceBy)), { slicePanel });
    dimUnless (onlyFor (motor.add (make<Choice> (st, P::SliceDivision)), { slicePanel }),
               [this] { return (int) proc.paramValue (P::SliceBy) == P::SliceGrid; });
    {
        auto& strip = motor.add (std::make_unique<SliceShotStrip> (proc), 1.0f);
        shotStrips.push_back (&strip);
        onlyFor (strip, { slicePanel });
    }
    // two per line (17-12-2026): four in a row cut «Transitorios», «1 compás», «Completo», «16 compases», «Rubber Band»…
    motor.setRowWrap (motor.numRows() - 1, 2);
    motor.row (28);
    onlyFor (motor.add (make<Toggle> (st, P::LoopWarp, "Warp")), { loopPanel });
    dimUnless (onlyFor (motor.add (make<Toggle> (st, P::LoopSync, "Tempo DAW")), { loopPanel }), warping);     // «Tempo del host» did not fit (17-12-2026)
    onlyFor (motor.add (make<Toggle> (st, P::LoopPlay, "Play")), { loopPanel });
    onlyFor (motor.add (make<Toggle> (st, P::SliceThru, "Thru")), { slicePanel });
    onlyFor (motor.add (make<Toggle> (st, P::LoopHitEnv, "Por golpe")), { loopPanel, slicePanel });
    motor.row();
    onlyFor (motor.add (make<Knob> (st, P::LoopBpm)), { loopPanel, slicePanel });
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::SliceSensitivity)), { slicePanel }),
               [this] { return (int) proc.paramValue (P::SliceBy) == P::SliceTransients; });
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::SliceSensitivity)), { loopPanel }),
               [this] { return proc.paramValue (P::LoopHitEnv) > 0.5f && (int) proc.paramValue (P::SliceBy) == P::SliceTransients; });
    dimUnless (onlyFor (motor.add (make<Knob> (st, P::LoopWinPos)), { loopPanel }), [this] { return (int) proc.paramValue (P::LoopWinLen) > 0; });
    onlyFor (motor.add (make<Knob> (st, P::SliceStart)), { slicePanel });
    onlyFor (motor.add (make<Knob> (st, P::SliceFade)), { slicePanel });
    motor.row (44);
    auto info = make<juce::Label>();
    info->setFont (Theme::font (12.0f));
    info->setColour (juce::Label::textColourId, Theme::dim);
    info->setJustificationType (juce::Justification::topLeft);
    info->setMinimumHorizontalScale (1.0f);
    loopInfo = &motor.add (std::move (info));
    onlyFor (*loopInfo, { loopPanel, slicePanel });

    auto& spectrum = addSection (samplePage, "DRONE MAKER", {}, Theme::teal);
    dronePanel = &spectrum;
    spectrum.addToTitle (make<Toggle> (st, P::DroneCurveOn, "Filtro dibujado"), 122);
    spectrum.row (0, 1.3f);
    droneCurve = &spectrum.add (make<DroneCurveView> (proc));
    views.push_back (droneCurve);
    spectrum.row();
    for (const int id : { P::DroneHarm, P::DroneHarmWidth, P::DroneTonal, P::DroneSpread, P::DroneShift, P::DroneFollow })
    {
        auto& knob = spectrum.add (make<Knob> (st, id));
        if (id == P::DroneHarmWidth)
            dimUnless (knob, [this] { return proc.paramValue (P::DroneHarm) > 0.0f; });
    }
    spectrum.row();
    for (const int id : { P::DroneSub2, P::DroneSub1, P::DroneFifth, P::DroneUp1, P::DroneUp2 })
        spectrum.add (make<Knob> (st, id));

    auto& timbre = addSection (samplePage, "TIMBRE", {}, Theme::good);
    timbrePanel = &timbre;
    auto& mechMenu = timbre.addToTitle (make<Choice> (st, P::MechType, false), 150);
    dimUnless (mechMenu, [this] { return proc.paramValue (P::RelNoise) > 0.0f && proc.paramValue (P::MechOn) > 0.5f; });
    // Five to a row: the longest names are shortened on the panel (the tooltip and the host keep them).
    const auto timbreKnob = [&] (int id, const char* label = nullptr) -> Knob&
    {
        auto& knob = timbre.add (make<Knob> (st, id, label != nullptr ? P::u8 (label) : juce::String()));
        return knob;
    };
    timbre.row();
    timbreKnob (P::VelBright, "Brillo");
    // In engine A the attack is the only thing that darkens: a slowed one.
    // on screen «Gesto» (17-12-2026, the user: «Arco/aliento» did not fit); the parameter keeps its name
    dimUnless (timbreKnob (P::Bow, "Gesto"), [this]
    {
        const auto sample = proc.getSample();
        // In a loop with Por golpe it darkens each hit's Ataque (Trozo ONE SHOT plays as a one shot).
        if ((int) proc.paramValue (P::PlayMode) == P::PlayLoop && ! proc.shotModeOn())
            return proc.paramValue (P::LoopHitEnv) > 0.5f;
        return (int) proc.paramValue (P::Engine) != P::EngineRebuild
            || (sample != nullptr && proc.paramValue (P::AmpA) * 0.001f > 3.0f * sample->detected.attack);
    });
    timbreKnob (P::RelDark);
    timbreKnob (P::Bits);
    timbreKnob (P::Downsample, "Muestreo");

    // Mecanismo: how much, the strike when the key goes down and when it comes back up, and how
    // much it takes from the sample.
    timbre.row();
    const auto mechanismOn = [this] { return proc.paramValue (P::RelNoise) > 0.0f && proc.paramValue (P::MechOn) > 0.5f; };
    dimUnless (timbreKnob (P::RelNoise), [this] { return proc.paramValue (P::MechOn) > 0.5f; });
    dimUnless (timbreKnob (P::MechDown), mechanismOn);
    dimUnless (timbreKnob (P::MechUp), mechanismOn);
    dimUnless (timbreKnob (P::MechAdapt), [this, mechanismOn] { return mechanismOn() && (int) proc.paramValue (P::MechType) != Mechanism::FromSample; });
    timbre.row (22);
    // Listening apart, to judge Mecanismo by ear: everything, the note alone, the strike alone. Not saved.
    listenButton = &timbre.add (std::make_unique<juce::TextButton> (P::u8 ("Oír todo")), 0.5f);
    listenButton->setComponentID ("listen");
    listenButton->setTooltip (P::u8 ("Para juzgar Mecanismo de oído: todo, solo la nota (sin Mecanismo) o solo el golpe "
                                     "(la nota en silencio). No se guarda en el proyecto."));
    listenButton->onClick = [this]
    {
        const int next = (proc.engine.listen.load() + 1) % 3;
        proc.engine.listen.store (next);
        const char* names[] { "Oír todo", "Oír nota", "Oír golpe" };
        listenButton->setButtonText (P::u8 (names[next]));
        listenButton->setToggleState (next != SynthEngine::ListenAll, juce::dontSendNotification);
    };
    {
        const char* names[] { "Oír todo", "Oír nota", "Oír golpe" };
        const int now = juce::jlimit (0, 2, proc.engine.listen.load());
        listenButton->setButtonText (P::u8 (names[now]));
        listenButton->setToggleState (now != SynthEngine::ListenAll, juce::dontSendNotification);
        listenButton->setColour (juce::TextButton::buttonOnColourId, Theme::good.withAlpha (0.55f));
    }
    // Mecanismo por golpe: lit only where it acts (a loop with Por golpe, Mecanismo on).
    dimUnless (timbre.add (make<Toggle> (st, P::MechPerHit, "Por golpe"), 0.5f), [this, mechanismOn]
    {
        return mechanismOn() && (int) proc.paramValue (P::PlayMode) == P::PlayLoop && proc.paramValue (P::LoopHitEnv) > 0.5f;
    });
    mechAdvice = &timbre.add (std::make_unique<MechanismAdvice> (proc, mechMenu.box));

    auto& amp = addSection (samplePage, "ENVOLVENTE", {}, Theme::accent2);
    ampPanel = &amp;
    amp.addToTitle (make<LockToggle> (st, P::EnvLock), 26);
    const auto rebuildEngine = [this] { return (int) proc.paramValue (P::Engine) == P::EngineRebuild; };
    amp.row (28);
    const auto oneShot = [this] { return (int) proc.paramValue (P::PlayMode) != P::PlayLoop || proc.shotModeOn(); };
    // Remodelar / Sintetizador: engines A to D only (E and F play their own way: there it is not shown), and dimmed in
    // LOOP, where the envelope is a gate.
    dimUnless (onlyFor (amp.add (make<Choice> (st, P::EnvMode, false), 1.7f), { A, B, C, D }), oneShot);
    auto reset = make<juce::TextButton> ("Detectado");
    reset->setTooltip (P::u8 ("Vuelve a poner los mandos ADSR en los valores detectados en el sample. Con ellos y en modo Remodelar, el motor A toca el archivo tal cual."));
    reset->onClick = [this] { proc.resetEnvelopeToDetected(); };
    amp.add (std::move (reset));

    // In LOOP the envelope is a gate: Ataque and Release are its fades; the rest waits dimmed.
    // Trozo ONE SHOT Tal cual (15-12-2026): the knobs show the slice's own shape, and moving one reshapes it (Sostener)
    amp.row();
    for (const int id : { P::AmpA, P::AmpD, P::AmpS, P::AmpR })
    {
        auto& knob = amp.add (make<Knob> (st, id));
        if (id == P::AmpD || id == P::AmpS)
            dimUnless (knob, oneShot);
    }
    amp.row();
    auto& curve = amp.add (make<Knob> (st, P::AmpCurve));
    dimUnless (curve, oneShot);
    auto& fade = amp.add (make<Knob> (st, P::AmpFade));
    dimUnless (fade, [this, oneShot] { return oneShot() && (int) proc.paramValue (P::SustainType) != P::SustainHold; });
    auto& punch = amp.add (make<Knob> (st, P::Punch));
    dimUnless (punch, [this, rebuildEngine, oneShot]
    {
        const auto sample = proc.getSample();
        return oneShot() && rebuildEngine() && sample != nullptr && proc.paramValue (P::AmpA) * 0.001f < sample->detected.attack;
    });
    amp.add (make<Knob> (st, P::VelAmp));
    amp.add (make<Knob> (st, P::VelAttack, P::u8 ("Vel → Atq")));     // «Vel → Ataque» did not fit (17-12-2026)

    auto& voice = addSection (samplePage, P::u8 ("VOZ · AFINACIÓN"), {}, Theme::violet);
    voicePanel = &voice;
    voice.row (46);
    voice.add (make<Choice> (st, P::PolyMode));
    voice.row();
    voice.add (make<Knob> (st, P::Glide));
    voice.add (make<Knob> (st, P::Transpose));
    voice.add (make<Knob> (st, P::Fine));
    voice.row();
    dimUnless (voice.add (make<Knob> (st, P::Unison)), oneShot);
    for (const int id : { P::UniDetune, P::UniBlend, P::UniWidth })
        dimUnless (voice.add (make<Knob> (st, id)), [this, oneShot] { return oneShot() && proc.paramValue (P::Unison) > 1.5f; });
}

namespace
{
// A button that gives a MIDI clip: dragged, the file goes to the host (a track of Live); clicked, it is saved where the
// user says. SLICE's clip and ARP · SEQ's (integral audit, 01-12-2026: they were two copies of the same button).
struct MidiDrag : juce::TextButton
{
    MidiDrag (const char* label, const char* tip, std::function<juce::File()> writeClip)
        : juce::TextButton (P::u8 (label)), write (std::move (writeClip))
    {
        setTooltip (P::u8 (tip));
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 6)
            return;
        const auto file = write();
        if (! file.existsAsFile())
            return;
        dragging = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                    [safe = juce::Component::SafePointer<MidiDrag> (this)]
                                                                    { if (safe != nullptr) safe->dragging = false; });
    }
    void clicked() override
    {
        if (dragging)
            return;
        const auto file = write();
        if (! file.existsAsFile())
            return;
        chooser = std::make_unique<juce::FileChooser> (P::u8 ("Guardar el clip MIDI"),
                                                       juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (file.getFileName()), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [file] (const juce::FileChooser& fc)
                              {
                                  const auto target = fc.getResult();
                                  if (target != juce::File())
                                      withItsExtension (target, "mid", [file] (juce::File to) { if (! file.copyFileTo (to)) sayNotSaved (P::u8 ("Guardar el clip MIDI"), to); });
                              });
    }
    std::function<juce::File()> write;
    bool dragging = false;
    std::unique_ptr<juce::FileChooser> chooser;
};

// Auto Gain (22-12-2026): its three positions side by side, and the gain it gives now.
struct AutoGainBar : juce::Component, juce::SettableTooltipClient, juce::Timer
{
    explicit AutoGainBar (ReanimaProcessor& p) : proc (p)
    {
        setComponentID ("p:" + juce::String ((int) P::SampleAuto));
        setTooltip (Help::forParam (P::SampleAuto));
        const char* const names[] = { "Off", "Sample", "Por trozo" };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = buttons[(size_t) i];
            b.setButtonText (P::u8 (names[i]));
            b.setTooltip (getTooltip());
            b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
            b.onClick = [this, i]
            {
                if (auto* param = proc.apvts.getParameter (P::defs()[P::SampleAuto].id))
                {
                    param->beginChangeGesture();
                    param->setValueNotifyingHost (param->convertTo0to1 ((float) i));
                    param->endChangeGesture();
                }
                timerCallback();
            };
            addAndMakeVisible (b);
        }
        startTimerHz (10);
        timerCallback();
    }
    void timerCallback() override
    {
        const int mode = juce::roundToInt (proc.paramValue (P::SampleAuto));
        for (int i = 0; i < 3; ++i)
            buttons[(size_t) i].setToggleState (i == mode, juce::dontSendNotification);
        const float db = proc.autoGainNow();
        const auto text = mode == P::AutoGainOff || proc.getSample() == nullptr ? juce::String()
                                                                                : (db >= 0.05f ? "+" : "") + juce::String (std::abs (db) < 0.05f ? 0.0f : db, 1) + " dB";
        if (text != shown)
        {
            shown = text;
            repaint();
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 1).withTrimmedLeft (labelWidth).withTrimmedRight (valueWidth);
        const int w = r.getWidth();
        buttons[0].setBounds (r.removeFromLeft (w * 24 / 100));
        buttons[1].setBounds (r.removeFromLeft (w * 34 / 100));
        buttons[2].setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        g.setFont (Theme::font (12.0f));
        g.setColour (Theme::dim);
        g.drawText ("Auto Gain", 2, 0, labelWidth - 2, getHeight(), juce::Justification::centredLeft);
        g.setColour (Theme::text);
        g.drawText (shown, getWidth() - valueWidth, 0, valueWidth - 2, getHeight(), juce::Justification::centredRight);
    }
    static constexpr int labelWidth = 62, valueWidth = 58;
    ReanimaProcessor& proc;
    std::array<juce::TextButton, 3> buttons;
    juce::String shown;
};

// EDICIÓN: the slices in the order the keys play them (Primera nota upwards), one tile each: drag a tile to
// another place to change the order; double click: the file's order again. The order is what the keys, the
// MIDI clip and the exported audio use.
struct SliceOrderStrip : juce::Component, juce::SettableTooltipClient, juce::Timer
{
    explicit SliceOrderStrip (ReanimaProcessor& p) : proc (p)
    {
        setTooltip (P::u8 ("Orden de los trozos (LOOP en Slice): cada casilla es una tecla, desde Primera nota, con el número del trozo "
                           "que toca. Arrastra una casilla a otro sitio para cambiar el orden; doble clic: el orden del archivo. "
                           "Las teclas y EXPORTAR (el audio y el MIDI de los trozos) siguen este orden."));
        startTimerHz (10);
    }
    void timerCallback() override
    {
        const auto o = proc.getSliceOrder();
        const bool on = (int) proc.paramValue (P::PlayMode) == P::PlayLoop && (int) proc.paramValue (P::LoopKind) == P::LoopSlice;
        const int firstNow = P::sliceFirstKey (proc.paramValue (P::SliceStart), (int) o.size());
        if (o != order || on != active || firstNow != first)
        {
            if (o != order || ! on)
                from = to = -1;         // the tile being dragged is another one now, or none (27-12-2026: letting it go closed the host)
            order = o;
            active = on;
            first = firstNow;
            repaint();
        }
    }
    int slotAt (float x) const
    {
        if (order.empty())
            return -1;
        return juce::jlimit (0, (int) order.size() - 1, (int) (x / ((float) getWidth() / (float) order.size())));
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (r, 4.0f);
        if (! active || order.size() < 2)
        {
            g.setColour (Theme::dim);
            g.setFont (Theme::font (12.0f));
            g.drawText (P::u8 ("ORDEN DE LOS TROZOS: pon LOOP en Slice (MOTOR) para cortarlo y ordenar sus trozos aquí."), r.reduced (8.0f, 0.0f),
                        juce::Justification::centredLeft);
            return;
        }
        const float w = r.getWidth() / (float) order.size();
        for (size_t k = 0; k < order.size(); ++k)
        {
            const auto tile = juce::Rectangle<float> (r.getX() + w * (float) k, r.getY(), w, r.getHeight()).reduced (std::min (1.0f, w * 0.1f), 2.0f);
            const bool moved = order[k] != (int) k, dragged = (int) k == from;
            g.setColour ((dragged ? Theme::accent : moved ? Theme::accent2 : Theme::good).withAlpha (dragged ? 0.55f : 0.22f));
            g.fillRoundedRectangle (tile, 2.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::font (w > 34.0f ? 11.0f : 9.0f, true));
            if (w > 14.0f)
                g.drawText (juce::String (order[k] + 1), tile.withTrimmedBottom (tile.getHeight() * 0.45f), juce::Justification::centred);
            g.setColour (Theme::dim);
            g.setFont (Theme::font (9.0f));
            const int key = first + (int) k;
            if (w > 24.0f && key <= 127)
                g.drawText (SampleAnalysis::midiNoteName ((float) key), tile.withTrimmedTop (tile.getHeight() * 0.5f),
                            juce::Justification::centred);
        }
        if (from >= 0 && to >= 0 && to != from)
        {
            g.setColour (Theme::accent);
            const float x = r.getX() + w * (float) (to > from ? to + 1 : to);
            g.fillRect (x - 1.5f, r.getY(), 3.0f, r.getHeight());
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        from = active ? slotAt (e.position.x) : -1;
        to = from;
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (from < 0)
            return;
        to = slotAt (e.position.x);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (from >= 0 && to >= 0 && to != from && std::max (from, to) < (int) order.size())
        {
            auto o = order;
            const int moved = o[(size_t) from];
            o.erase (o.begin() + from);
            o.insert (o.begin() + to, moved);
            proc.setSliceOrder (o);
        }
        from = to = -1;
        timerCallback();
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (! active)
            return;
        std::vector<int> o (order.size());
        for (size_t k = 0; k < o.size(); ++k)
            o[k] = (int) k;
        proc.setSliceOrder (o);
    }
    ReanimaProcessor& proc;
    std::vector<int> order;
    bool active = false;
    int first = 60, from = -1, to = -1;
};

// EXPORTAR ▾ (14-12-2026, the user: the two export buttons said little; one menu, with Remuestrear). A click opens the
// menu; the button dragged to a track takes the sound along (a WAV of what plays), or with Shift and LOOP in Slice,
// the MIDI clip of the slices.
struct ExportMenu : juce::TextButton
{
    explicit ExportMenu (ReanimaProcessor& p) : juce::TextButton (P::u8 ("EXPORTAR \u25be")), proc (p)
    {
        setComponentID ("export-menu");
        setTooltip (P::u8 ("Lo que suena en el plugin, con todo su proceso (motor, envolventes, filtros, efectos, STEP FX, modulación "
                           "y salida): en One shot, la nota con su cola; en Loop, el loop entero; en Slice, los trozos en el orden "
                           "de la tira. Clic: el menú (Remuestrear, guardar el audio, el MIDI de los trozos). Arrastra el botón a una "
                           "pista de audio de Live para llevarte el sonido; con Mayúsculas y LOOP en Slice, a una pista MIDI para el clip de los trozos."));
    }
    bool slicing() const
    {
        return (int) proc.paramValue (P::PlayMode) == P::PlayLoop && (int) proc.paramValue (P::LoopKind) == P::LoopSlice;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 6)
            return;
        juce::File file;
        if (e.mods.isShiftDown() && slicing())
            file = proc.writeSliceMidi();
        else if (! asked)
        {
            // The sound is made in the background while the button is dragged (EST-09, UI-22; 27-12-2026: the host's windows
            // stood still meanwhile). It goes along as soon as it is ready; let go before that, nothing is dropped.
            asked = true;
            working (P::u8 ("PREPARANDO\u2026"));
           #if JUCE_WINDOWS
            beginDragAutoRepeat (40);           // it goes along with the mouse still, too
           #endif
            proc.dragFileInBackground ([safe = juce::Component::SafePointer<ExportMenu> (this)] (const juce::File& made, const juce::String& error)
            {
                if (safe == nullptr)
                    return;
                safe->working ({});
                safe->ready = made;
                if (! made.existsAsFile() && error.isNotEmpty())
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, P::u8 ("Exportar"), error);
            });
            return;
        }
        else
            file = std::exchange (ready, juce::File());
        if (! file.existsAsFile())
            return;
        dragging = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                    [safe = juce::Component::SafePointer<ExportMenu> (this)]
                                                                    { if (safe != nullptr) safe->dragging = false; });
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (busy == 0)
            asked = false;
        ready = juce::File();
        juce::TextButton::mouseDown (e);
    }
    // What the button says while a sound is being made; empty: done.
    void working (const juce::String& what)
    {
        busy += what.isNotEmpty() ? 1 : -1;
        setButtonText (busy > 0 ? (what.isNotEmpty() ? what : getButtonText()) : P::u8 ("EXPORTAR \u25be"));
    }
    void clicked() override
    {
        if (dragging || busy > 0)
            return;
        juce::PopupMenu menu;
        menu.addSectionHeader (P::u8 ("Lo que suena, con todo su proceso"));
        menu.addItem (1, P::u8 ("Remuestrear: cargarlo como sample nuevo"), proc.getSample() != nullptr);
        menu.addItem (2, P::u8 ("Guardar el audio en un archivo\u2026"), proc.getSample() != nullptr);
        menu.addItem (3, P::u8 ("Guardar el MIDI de los trozos\u2026 (LOOP en Slice)"), slicing());
        menu.addSeparator();
        menu.addItem (4, P::u8 ("Arrastra el botón a una pista de audio para llevarte el sonido"), false);
        juce::Component::SafePointer<ExportMenu> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r)
        {
            if (safe == nullptr)
                return;
            if (r == 1)
            {
                safe->working (P::u8 ("REMUESTREANDO\u2026"));
                safe->proc.resampleInBackground ([safe] (bool ok, const juce::String& error)
                {
                    if (safe != nullptr)
                        safe->working ({});
                    if (! ok)
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, P::u8 ("Remuestrear"), error);
                });
            }
            else if (r == 2)
                safe->askAudio();
            else if (r == 3)
                safe->saveMidi();
        });
    }
    void askAudio()
    {
        auto* w = new juce::AlertWindow (P::u8 ("Guardar el audio"), P::u8 ("El resultado final, tal como suena."), juce::MessageBoxIconType::NoIcon);
        w->addComboBox ("format", { "WAV", "AIFF", "FLAC" }, P::u8 ("Formato"));
        w->addComboBox ("rate", { "44.1 kHz", "48 kHz", "88.2 kHz", "96 kHz" }, P::u8 ("Frecuencia"));
        w->addComboBox ("bits", { "16 bits", "24 bits", "32 bits (coma flotante, WAV)" }, P::u8 ("Profundidad"));
        const double hostRate = proc.getSampleRate();
        w->getComboBoxComponent ("rate")->setSelectedItemIndex (hostRate > 92000.0 ? 3 : hostRate > 60000.0 ? 2 : hostRate > 46000.0 ? 1 : 0);
        w->getComboBoxComponent ("bits")->setSelectedItemIndex (1);
        w->addButton (P::u8 ("Guardar"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (P::u8 ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<ExportMenu> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
        {
            if (result != 1 || safe == nullptr)
                return;
            const int format = w->getComboBoxComponent ("format")->getSelectedItemIndex();
            const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
            const double rate = rates[juce::jlimit (0, 3, w->getComboBoxComponent ("rate")->getSelectedItemIndex())];
            const int bits = w->getComboBoxComponent ("bits")->getSelectedItemIndex() == 0 ? 16 : w->getComboBoxComponent ("bits")->getSelectedItemIndex() == 1 ? 24 : 32;
            safe->saveAudio (format, rate, bits);
        }), true);
    }
    void saveAudio (int format, double rate, int bits)
    {
        const char* ext[] = { ".wav", ".aif", ".flac" };
        const auto s = proc.getSample();
        const auto name = juce::File::createLegalFileName (s != nullptr ? s->name : juce::String ("Reanima")) + " (Reanima)" + ext[format];
        chooser = std::make_unique<juce::FileChooser> (P::u8 ("Guardar el audio"),
                                                       juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name),
                                                       juce::String ("*") + ext[format]);
        juce::Component::SafePointer<ExportMenu> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe, format, rate, bits, e = juce::String (ext[format])] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || fc.getResult() == juce::File())
                                      return;
                                  withItsExtension (fc.getResult(), e, [safe, format, rate, bits] (juce::File target)
                                  {
                                      if (safe == nullptr)
                                          return;
                                      safe->working (P::u8 ("GUARDANDO\u2026"));
                                      safe->proc.exportInBackground (target, format, rate, bits, [safe] (bool ok, const juce::String& error)
                                      {
                                          if (safe != nullptr)
                                              safe->working ({});
                                          if (! ok)
                                              juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, P::u8 ("Guardar el audio"), error);
                                      });
                                  });
                              });
    }
    void saveMidi()
    {
        const auto file = proc.writeSliceMidi();
        if (! file.existsAsFile())
        {
            sayNotSaved (P::u8 ("Guardar el clip MIDI"), file);
            return;
        }
        chooser = std::make_unique<juce::FileChooser> (P::u8 ("Guardar el clip MIDI"),
                                                       juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (file.getFileName()), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [file] (const juce::FileChooser& fc)
                              {
                                  const auto target = fc.getResult();
                                  if (target != juce::File())
                                      withItsExtension (target, "mid", [file] (juce::File to) { if (! file.copyFileTo (to)) sayNotSaved (P::u8 ("Guardar el clip MIDI"), to); });
                              });
    }
    ReanimaProcessor& proc;
    bool dragging = false, asked = false;
    int busy = 0;                       // sounds being made
    juce::File ready;                   // the one to drag, once made
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace

void ReanimaEditor::buildEditPage()
{
    auto& st = proc.apvts;
    constexpr int toolbarHeight = 28, viewY = gap + toolbarHeight + 6, viewHeight = 300, stripHeight = 54;
    constexpr int panelsY = viewY + viewHeight + 6 + stripHeight + gap, panelsHeight = pageHeight - panelsY;
    const auto rebuildEngine = [this] { return (int) proc.paramValue (P::Engine) == P::EngineRebuild; };

    auto view = make<EditView> (proc);
    editView = view.get();
    editPage.addAndMakeVisible (*view);
    view->setBounds (margin, viewY, pageWidth, viewHeight);
    views.push_back (view.get());
    editViewOwner = std::move (view);

    editToolbar = std::make_unique<EditToolbar> (proc, *editView);
    editToolbar->setComponentID ("edit-toolbar");
    editPage.addAndMakeVisible (*editToolbar);
    editToolbar->setBounds (margin, gap, pageWidth, toolbarHeight);

    // The order of the slices and EXPORTAR, under the waveform.
    {
        constexpr int buttonWidth = 150;
        const int y = viewY + viewHeight + 6, stripWidth = pageWidth - (buttonWidth + gap);
        auto strip = std::make_unique<SliceOrderStrip> (proc);
        strip->setBounds (margin, y, stripWidth, stripHeight);
        editPage.addAndMakeVisible (*strip);
        auto exporting = std::make_unique<ExportMenu> (proc);
        exporting->setBounds (margin + stripWidth + gap, y, buttonWidth, stripHeight);
        editPage.addAndMakeVisible (*exporting);
        editExtras.push_back (std::move (strip));
        editExtras.push_back (std::move (exporting));
    }

    constexpr int trimWidth = 410, loopWidth = 330;
    auto& trim = addSection (editPage, "RECORTE Y NIVEL", { margin, panelsY, trimWidth, panelsHeight });
    editTrimPanel = &trim;
    dimUnless (trim.addToTitle (make<Toggle> (st, P::Normalize), 90), [this] { return proc.paramValue (P::SampleAuto) < 0.5f; });
    trim.row (24);
    trim.add (std::make_unique<AutoGainBar> (proc), 1.0f);
    trim.row();
    // 30-11-2026: Final and the fades act in engines A to D (EditPlan in B, C, D), not in E and F (Posición) nor in LOOP
    // (where INICIO and FINAL are the Ventana)
    const auto editsHeard = [this]
    {
        const int engine = (int) proc.paramValue (P::Engine);
        return (int) proc.paramValue (P::PlayMode) != P::PlayLoop && engine != P::EngineGranular && engine != P::EngineDrone;
    };
    for (const int id : { P::EndPos, P::FadeIn, P::FadeOut })
        dimUnless (trim.add (make<Knob> (st, id), 1.0f, 110), editsHeard);
    trim.add (make<Knob> (st, P::SampleGain), 1.0f, 110);

    auto& loop = addSection (editPage, "BUCLE", { margin + trimWidth + gap, panelsY, loopWidth, panelsHeight }, Theme::good);
    editLoopPanel = &loop;
    loop.addToTitle (make<Toggle> (st, P::LoopOn, "On"), 54);
    loop.row();
    for (const int id : { P::LoopStart, P::LoopEnd, P::LoopXfade })
    {
        auto& knob = loop.add (make<Knob> (st, id), 1.0f, 110);
        // Cruce also blends LOOP's Ventana at its seam
        if (id == P::LoopXfade)
            dimUnless (knob, [this, editsHeard]
            {
                const bool loopMode = (int) proc.paramValue (P::PlayMode) == P::PlayLoop && (int) proc.paramValue (P::LoopKind) == P::LoopNormal;
                return (editsHeard() && proc.paramValue (P::LoopOn) > 0.5f) || (loopMode && (int) proc.paramValue (P::LoopWinLen) > 0);
            });
        else
            dimUnless (knob, [this, editsHeard] { return editsHeard() && proc.paramValue (P::LoopOn) > 0.5f; });
    }

    const int pitchX = margin + trimWidth + loopWidth + 2 * gap;
    auto& pitch = addSection (editPage, "ENVOLVENTE DE PITCH", { pitchX, panelsY, margin + pageWidth - pitchX, panelsHeight }, Theme::accent2);
    editPitchPanel = &pitch;
    pitch.row();
    auto& pitchShape = pitch.add (make<PitchEnvelopeShape> (proc), 1.6f);
    views.push_back (&pitchShape);
    liveViews.push_back ({ &pitchShape, &pitchShape });
    pitch.add (make<Knob> (st, P::PitchEnvAmt), 1.0f, 110);
    dimUnless (pitch.add (make<Knob> (st, P::PitchEnvTime), 1.0f, 110), [this] { return proc.paramValue (P::PitchEnvAmt) != 0.0f; });
}

void ReanimaEditor::buildFilterPage()
{
    auto& st = proc.apvts;
    constexpr int top = gap, topHeight = 316, bottomY = top + topHeight + gap, bottomHeight = pageHeight - topHeight - gap;
    constexpr int env2Width = 400, filterWidth = pageWidth - env2Width - gap;

    auto& flt = addSection (filterPage, "FILTRO", { margin, top, filterWidth, topHeight });
    filterPanel = &flt;
    flt.addToTitle (make<Toggle> (st, P::FltOn, "On"), 54);
    flt.row (46);
    flt.add (make<Choice> (st, P::FltType));
    dimUnless (flt.add (make<Choice> (st, P::FltSlope)), [this]
    {
        const int type = (int) proc.paramValue (P::FltType);
        return type != P::Comb && type != P::Vowel;
    });
    flt.add (make<Choice> (st, P::FltCircuit));
    flt.row();
    views.push_back (&flt.add (make<FilterCurve> (proc)));
    flt.row (84);
    flt.add (make<Knob> (st, P::FltFreq));
    flt.add (make<Knob> (st, P::FltRes));
    const auto harmonic = [this] { return (int) proc.paramValue (P::FltType) == P::Harmonic; };
    const auto notHarmonic = [this] { return (int) proc.paramValue (P::FltType) != P::Harmonic; };
    dimUnless (showOnly (flt, flt.add (make<Knob> (st, P::FltDrive)), notHarmonic),
               [this] { return (int) proc.paramValue (P::FltCircuit) != P::Clean; });
    dimUnless (showOnly (flt, flt.add (make<Knob> (st, P::FltMorph)), notHarmonic), [this]
    {
        const int type = (int) proc.paramValue (P::FltType);
        return type == P::Morph || type == P::DJ || type == P::Comb || type == P::Vowel;
    });
    // Armónico: how much and where its harmonics are raised or lowered, and odd against even (Morph/DJ's value).
    showOnly (flt, flt.add (make<Knob> (st, P::FltHarmGain)), harmonic);
    showOnly (flt, flt.add (make<Knob> (st, P::FltHarmRegion)), harmonic);
    showOnly (flt, flt.add (make<Knob> (st, P::FltMorph, P::u8 ("Pares/impares"))), harmonic);
    flt.add (make<Knob> (st, P::FltMix));
    flt.add (make<Knob> (st, P::FltKey));
    flt.add (make<Knob> (st, P::FltEnvAmt));
    flt.add (make<Knob> (st, P::FltFollow));
    for (const int id : { P::FltFolAtk, P::FltFolRel })
        dimUnless (flt.add (make<Knob> (st, id)), [this] { return proc.paramValue (P::FltFollow) != 0.0f; });

    auto& env2 = addSection (filterPage, "ENV 2", { margin + filterWidth + gap, top, env2Width, topHeight }, Theme::accent2);
    env2Panel = &env2;
    env2.addToTitle (make<ModSourceChip> (P::SrcEnv2, "Env 2"), 70);
    env2.row();
    auto& env2Shape = env2.add (make<EnvelopeShape> (proc));
    views.push_back (&env2Shape);
    liveViews.push_back ({ &env2Shape, &env2Shape });
    env2.row (84);
    for (const int id : { P::E2A, P::E2D, P::E2S, P::E2R })
        env2.add (make<Knob> (st, id));

    constexpr int sideWidth = 206, lfoWidth = (pageWidth - 2 * sideWidth - 4 * gap) / 3;
    for (int l = 0; l < P::numLfos; ++l)
    {
        const int base = P::Lfo1Rate + l * P::lfoStride;
        auto& lfo = addSection (filterPage, "LFO " + juce::String (l + 1),
                                { margin + l * (lfoWidth + gap), bottomY, lfoWidth, bottomHeight },
                                l == 0 ? Theme::violet : l == 1 ? Theme::teal : Theme::warning);
        lfoPanels[(size_t) l] = &lfo;
        lfo.addToTitle (make<ModSourceChip> (P::SrcLfo1 + l, "LFO " + juce::String (l + 1)), 70);
        lfo.row();
        auto& shape = lfo.add (make<LfoShape> (proc, l));
        views.push_back (&shape);
        liveViews.push_back ({ &shape, &shape });
        lfo.row (46);
        lfo.add (make<Choice> (st, base + 3));
        auto& division = lfo.add (make<Choice> (st, base + 2));
        lfo.row (84);
        auto& rate = lfo.add (make<Knob> (st, base + 0));
        lfo.add (make<Knob> (st, base + 5));
        lfo.add (make<Toggle> (st, base + 1), 1.0f, 28);
        lfo.add (make<Toggle> (st, base + 4), 1.0f, 28);

        dimUnless (rate, [this, base] { return proc.paramValue (base + 1) < 0.5f; });
        dimUnless (division, [this, base] { return proc.paramValue (base + 1) > 0.5f; });
    }

    const int sideX = margin + 3 * (lfoWidth + gap);
    auto& macros = addSection (filterPage, "MACROS", { sideX, bottomY, sideWidth, bottomHeight }, Theme::good);
    macrosPanel = &macros;
    for (int m = 3; m >= 0; --m)
        macros.addToTitle (make<ModSourceChip> (P::SrcMacro1 + m, juce::String (m + 1)), 22);
    for (const int first : { P::Macro1, P::Macro3 })
    {
        macros.row();
        macros.add (make<Knob> (st, first), 1.0f, 116);
        macros.add (make<Knob> (st, first + 1), 1.0f, 116);
    }

    // What a keyboard player expects from a real instrument.
    auto& expression = addSection (filterPage, P::u8 ("EXPRESIÓN MIDI"), { sideX + sideWidth + gap, bottomY, margin + pageWidth - sideX - sideWidth - gap, bottomHeight }, Theme::pink);
    expressionPanel = &expression;
    expression.row();
    expression.add (make<Knob> (st, P::AtAmount), 1.0f, 116);
    expression.add (make<Knob> (st, P::BendRange), 1.0f, 116);
    expression.row();
    expression.add (make<Knob> (st, P::VibDepth), 1.0f, 116);
    expression.add (make<Knob> (st, P::VibRate), 1.0f, 116);
    // what the keyboard sends now, live, and the controller the expression comes from (30-11-2026: on screen; before,
    // only in the host's list of parameters)
    expression.row (46);
    expression.add (make<Choice> (st, P::ExprCC), 0.42f);
    auto& meters = expression.add (make<ExpressionMeters> (proc));
    liveViews.push_back ({ &meters, &meters });
}

namespace
{
// DETECCIÓN (07-12-2026, compact for the column of three blocks): the key in use, the three estimates, the chord
// you play («Tocas») and the one CHD makes of it («CHD genera»), and the progression.
class KeyView : public juce::Component, private juce::Timer
{
public:
    explicit KeyView (ReanimaProcessor& p) : proc (p)
    {
        fix.setButtonText ("Fijar");
        fix.setTooltip (P::u8 ("Pasa la tonalidad sugerida a MANUAL (Tonalidad de: MANUAL), para que no cambie."));
        fix.onClick = [this] { proc.fixKey (shown); };
        addAndMakeVisible (fix);
        clearChords.setButtonText ("Borrar");
        clearChords.setTooltip (P::u8 ("Vacía la progresión de acordes."));
        clearChords.onClick = [this] { proc.clearProgression(); };
        addAndMakeVisible (clearChords);
        startTimerHz (5);
    }
    void resized() override
    {
        fix.setBounds (getWidth() - 84, 2, 80, 22);
        clearChords.setBounds (getWidth() - 64, getHeight() - 26, 60, 22);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (4, 2);
        const auto k = lastInUse;
        const auto keyName = juce::String::fromUTF8 (KeyDetect::noteName (k.root)) + " " + juce::String::fromUTF8 (StepSeq::scaleName (k.scale));
        {
            auto row = r.removeFromTop (24).withTrimmedRight (90);
            g.setColour (Theme::text);
            g.setFont (Theme::font (18.0f, true));
            const int w = std::min (row.getWidth() - 60, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), keyName) + 10);
            g.drawFittedText (keyName, row.removeFromLeft (w), juce::Justification::centredLeft, 1, 0.8f);
            const int source = (int) proc.paramValue (P::KeySource);
            g.setFont (Theme::font (12.0f));
            g.setColour (k.fromLive ? Theme::good : k.doubtful || k.liveWaiting || k.liveScaleOff ? Theme::warning : Theme::dim);
            g.drawFittedText (k.fromLive ? P::u8 ("en uso: la de Live")
                              : source == 0 ? P::u8 ("en uso: MANUAL")
                              : k.doubtful ? P::u8 ("en uso: la última segura")
                                           : P::u8 ("en uso: la estimada"),
                              row, juce::Justification::centredLeft, 1, 0.8f);
        }
        r.removeFromTop (2);
        // a line: its name on the left, its text beside it
        const auto line = [&g, &r] (const juce::String& what, const juce::String& text, juce::Colour c, float size = 12.5f, bool bold = false)
        {
            auto row = r.removeFromTop (16);
            g.setColour (Theme::dim);
            g.setFont (Theme::caps (10.5f));
            g.drawText (what, row.removeFromLeft (92), juce::Justification::centredLeft);
            g.setColour (c);
            g.setFont (Theme::font (size, bold));
            g.drawFittedText (text, row, juce::Justification::centredLeft, 1, 0.75f);
        };
        const auto s = sampleEstimate;
        line ("SAMPLE", s.root < 0 ? P::u8 ("sin tonalidad clara")
                        : s.fromName ? s.text() + P::u8 (" · por su nombre")
                        : s.text() + P::u8 (" · por el sonido: acierta unas ") + juce::String (juce::roundToInt (KeyDetect::measuredReliability (s.confidence) * 10.0f))
                              + P::u8 (" de cada 10"),
              s.fromName ? Theme::text : Theme::warning);
        const auto m = midiEstimate;
        line ("MIDI", m.root < 0 || m.confidence <= 0.0f ? P::u8 ("toca unas notas...")
                      : m.text() + " · " + juce::String (juce::roundToInt (m.confidence * 100.0f)) + " %" + (m.confidence < ReanimaProcessor::keySure ? P::u8 (" (dudosa)") : juce::String()),
              m.confidence >= ReanimaProcessor::keySure ? Theme::text : Theme::warning);
        const auto x = externalEstimate;
        line ("AUDIO EXT.", ! proc.hasSidechain() ? P::u8 ("sin entrada lateral (sólo en el plugin)")
                            : x.root < 0 || proc.externalSeconds() < 1.0 ? P::u8 ("elige una pista en el panel Sidechain...")
                            : x.text() + " · " + juce::String (juce::roundToInt (x.confidence * 100.0f)) + " %"
                                  + (x.confidence < ReanimaProcessor::keySure ? P::u8 (" (dudosa, ") + juce::String (juce::roundToInt (proc.externalSeconds())) + " s)"
                                                                               : juce::String()),
              x.confidence >= ReanimaProcessor::keySure ? Theme::text : Theme::warning);

        // the chord played (exact), else the one the sidechain's sound suggests, and its degree in the key in use
        r.removeFromTop (3);
        {
            const bool played = playedChord.root >= 0;
            const auto& c = played ? playedChord : heardChord;
            if (c.root < 0)
                line ("TOCAS", P::u8 ("toca un acorde (3 notas o más)..."), Theme::dim);
            else
                line ("TOCAS", c.name() + "   " + c.degreeIn (k.root) + (played ? juce::String() : P::u8 (" · audio externo (sugerencia)")),
                      played ? Theme::text : Theme::warning, 13.0f, true);
        }
        // what CHD makes of it: the chord's name, else its notes (an extended chord without a name of its own)
        {
            juce::String text;
            if (! chdOn)
                text = P::u8 ("CHD apagado");
            else if (chdNotes.empty())
                text = P::u8 ("pulsa una tecla...");
            else if (chdChord.root >= 0)
                text = chdChord.name() + "   " + chdChord.degreeIn (k.root);
            else
            {
                juce::StringArray names;
                for (const int n : chdNotes)
                    names.addIfNotAlreadyThere (juce::String::fromUTF8 (KeyDetect::noteName (n % 12)));
                text = names.joinIntoString (" ");
            }
            line ("CHD GENERA", text, chdOn && ! chdNotes.empty() ? Theme::text : Theme::dim, 13.0f, chdOn && ! chdNotes.empty());
        }

        r.removeFromTop (3);
        {
            auto row = r.removeFromTop (32).withTrimmedRight (68);
            g.setColour (Theme::dim);
            g.setFont (Theme::caps (10.5f));
            g.drawText (P::u8 ("PROGRESIÓN"), row.removeFromLeft (92).removeFromTop (16), juce::Justification::centredLeft);
            if (progression.empty())
            {
                g.setFont (Theme::font (12.0f));
                g.drawFittedText (P::u8 ("los acordes que toques irán apareciendo aquí"), row.removeFromTop (16), juce::Justification::centredLeft, 1, 0.75f);
            }
            else
            {
                juce::StringArray names, degrees;
                for (const auto& c : progression)
                {
                    names.add (c.name());
                    degrees.add (c.degreeIn (k.root));
                }
                g.setColour (Theme::text);
                g.setFont (Theme::font (13.0f, true));
                g.drawFittedText (names.joinIntoString (juce::String::fromUTF8 (" – ")), row.removeFromTop (16), juce::Justification::centredLeft, 1, 0.75f);
                g.setColour (Theme::dim);
                g.setFont (Theme::font (12.0f));
                g.drawFittedText (degrees.joinIntoString (juce::String::fromUTF8 (" – ")), row.removeFromTop (16), juce::Justification::centredLeft, 1, 0.75f);
            }
        }
    }

private:
    void timerCallback() override
    {
        lastInUse = proc.keyInUse();
        sampleEstimate = proc.sampleKey();
        midiEstimate = proc.midiKey();
        externalEstimate = proc.externalKey();
        playedChord = proc.midiChord();
        heardChord = proc.externalChord();
        if (heardChord.confidence < ReanimaProcessor::chordHeardSure)
            heardChord = {};
        chdOn = proc.paramValue (P::ChdOn) > 0.5f;
        chdNotes = proc.chdNotes();
        chdChord = KeyDetect::chordFromNotes (chdNotes);
        progression = proc.chordProgression();
        clearChords.setVisible (! progression.empty());
        const int source = (int) proc.paramValue (P::KeySource);
        shown = source == 2 ? midiEstimate : source == 3 ? externalEstimate : sampleEstimate;
        fix.setEnabled (source != 0 && shown.root >= 0 && ! lastInUse.fromLive);
        fix.setButtonText (source == 2 ? "Fijar MIDI" : source == 3 ? "Fijar audio" : "Fijar");
        // drawn again only when something it says has changed (UI-18, 27-12-2026: five times a second, also with all still)
        juce::String now;
        now << lastInUse.root << "," << lastInUse.scale << "," << (int) lastInUse.fromLive << (int) lastInUse.doubtful << (int) lastInUse.liveWaiting
            << (int) lastInUse.liveScaleOff << "," << source << (int) proc.hasSidechain() << "," << juce::roundToInt (proc.externalSeconds()) << (int) (proc.externalSeconds() < 1.0) << ",";
        for (const auto* e : { &sampleEstimate, &midiEstimate, &externalEstimate })
            now << e->root << (e->minor ? "m" : "M") << (int) e->fromName << "," << juce::roundToInt (e->confidence * 1000.0f) << ",";
        const auto chord = [&now] (const KeyDetect::Chord& c) { now << c.root << "/" << c.kind << "/" << c.bass << ","; };
        chord (playedChord);
        chord (heardChord);
        now << (int) chdOn << ",";
        for (const int n : chdNotes)
            now << n << ",";
        now << ":";
        for (const auto& c : progression)
            chord (c);
        if (now != seen)
        {
            seen = now;
            repaint();
        }
    }
    ReanimaProcessor& proc;
    juce::TextButton fix;
    ReanimaProcessor::KeyInUse lastInUse;
    KeyDetect::Estimate sampleEstimate, midiEstimate, externalEstimate, shown;
    KeyDetect::Chord playedChord, heardChord, chdChord;
    bool chdOn = false;
    std::vector<int> chdNotes;
    std::vector<KeyDetect::Chord> progression;
    juce::String seen;          // what it said when it was last drawn
    juce::TextButton clearChords;
};

// CHD's eleven buttons (07-12-2026): the types (Mayor ... Dis, one or none: Auto) and the extensions. Each lights as
// it acts now, with what the keyboard presses (Do2 to La#2): held in Hold, switched in Latch.
class ChdButtonRow : public juce::Component, private juce::Timer
{
public:
    ChdButtonRow (ReanimaProcessor& p, bool typeRow) : proc (p), types (typeRow)
    {
        static const char* typeNames[] = { "Mayor", "Menor", "Sus2", "Sus4", "Dis" };
        static const char* extNames[] = { "6", "7", "maj7", "9", "11", "13" };
        static const char* keyNames[] = { "Do2", "Do#2", "Re2", "Re#2", "Mi2", "Fa2", "Fa#2", "Sol2", "Sol#2", "La2", "La#2" };
        const int count = types ? Chd::numTypeButtons : Chd::numExtButtons;
        for (int i = 0; i < count; ++i)
        {
            auto* b = buttons.add (new juce::TextButton (types ? typeNames[i] : extNames[i]));
            const int button = (types ? 0 : Chd::numTypeButtons) + i;
            b->setComponentID ("chdButton" + juce::String (button));
            b->setClickingTogglesState (false);
            const juce::String key = P::u8 (" En el teclado: ") + P::u8 (keyNames[button]) + P::u8 (" (con CHD encendido).");
            b->setTooltip (types ? P::u8 ("Fuerza este tipo de acorde en cualquier tecla; pulsado otra vez, vuelve a Auto.") + key
                                 : Help::forParam (extParam (i)) + key);
            b->onClick = [this, i] { clicked (i); };
            addAndMakeVisible (b);
        }
        startTimerHz (20);
    }
    void resized() override
    {
        const int n = buttons.size(), space = 6;
        const int w = (getWidth() - space * (n - 1)) / n;
        for (int i = 0; i < n; ++i)
            buttons[i]->setBounds (i * (w + space), 0, i == n - 1 ? getWidth() - i * (w + space) : w, getHeight());
    }

private:
    static int extParam (int i)
    {
        static const int params[] = { P::Chd6, P::Chd7, P::ChdMaj7, P::Chd9, P::Chd11, P::Chd13 };
        return params[i];
    }
    void write (int index, float value)
    {
        if (auto* param = proc.apvts.getParameter (P::defs()[(size_t) index].id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (value));
            param->endChangeGesture();
        }
    }
    void clicked (int i)
    {
        if (types)
            write (P::ChdType, (int) proc.paramValue (P::ChdType) == Chd::TypeMajor + i ? (float) Chd::TypeAuto : (float) (Chd::TypeMajor + i));
        else
            write (extParam (i), proc.paramValue (extParam (i)) > 0.5f ? 0.0f : 1.0f);
    }
    void timerCallback() override
    {
        // what acts: the keyboard's (the audio thread publishes it), else the parameters (CHD off, or before any block)
        int bits = proc.chdButtonsShown();
        if (proc.paramValue (P::ChdOn) < 0.5f)
        {
            bits = 0;
            const int type = (int) proc.paramValue (P::ChdType);
            if (type >= Chd::TypeMajor)
                bits |= 1 << (type - Chd::TypeMajor);
            for (int x = 0; x < Chd::numExtButtons; ++x)
                if (proc.paramValue (extParam (x)) > 0.5f)
                    bits |= 1 << (Chd::numTypeButtons + x);
        }
        for (int i = 0; i < buttons.size(); ++i)
        {
            const bool on = (bits >> ((types ? 0 : Chd::numTypeButtons) + i)) & 1;
            if (buttons[i]->getToggleState() != on)
                buttons[i]->setToggleState (on, juce::dontSendNotification);
        }
    }
    ReanimaProcessor& proc;
    const bool types;
    juce::OwnedArray<juce::TextButton> buttons;
};

// SYNC DAW (07-12-2026): the key follows Live's, through the REANIMA Link device. Saved with the project, never with
// a preset (so it is a property of the state, not a parameter).
class KeySyncButton : public juce::TextButton, private juce::Timer
{
public:
    explicit KeySyncButton (ReanimaProcessor& p) : proc (p)
    {
        setButtonText ("SYNC DAW");
        setComponentID ("keySync");
        setClickingTogglesState (true);
        setToggleState (proc.keySync(), juce::dontSendNotification);
        setTooltip (P::u8 ("SYNC DAW: la tonalidad sigue a la escala de Ableton Live (la del botón Escala del transporte). "
                           "Pon el dispositivo MASTER LINK (Max for Live) en cualquier pista MIDI del proyecto, o REANIMA Link en la misma pista, delante de Reanima. Los instala Reanima: en el navegador de Live, Max for Live > Max MIDI Effect.\n"
                           "Sin su señal, o con el modo Escala de Live apagado, se usa la de Tonalidad de. "
                           "Se guarda con el proyecto, no con los presets."));
        onClick = [this] { proc.setKeySync (getToggleState()); };
        startTimerHz (4);
    }

private:
    void timerCallback() override
    {
        if (getToggleState() != proc.keySync())         // a project that set it
            setToggleState (proc.keySync(), juce::dontSendNotification);
    }
    ReanimaProcessor& proc;
};

// The state of SYNC DAW: what comes from Live, or why nothing does.
class KeySyncStatus : public juce::Component, private juce::Timer
{
public:
    explicit KeySyncStatus (ReanimaProcessor& p) : proc (p) { startTimerHz (4); }
    void paint (juce::Graphics& g) override
    {
        if (text.isEmpty())
            return;
        g.setColour (colour);
        g.setFont (Theme::font (11.0f));
        g.drawFittedText (text, getLocalBounds().reduced (2, 0), juce::Justification::centredLeft, 2, 0.8f);
    }

private:
    void timerCallback() override
    {
        juce::String t;
        auto c = Theme::dim;
        if (proc.keySync())
        {
            const auto k = proc.keyInUse();
            if (k.fromLive)
            {
                t = P::u8 ("Live: ") + juce::String::fromUTF8 (KeyDetect::noteName (k.root)) + " " + juce::String::fromUTF8 (StepSeq::scaleName (k.scale));
                c = Theme::good;
            }
            else if (k.liveScaleOff)
            {
                t = P::u8 ("Live tiene el modo Escala apagado");
                c = Theme::warning;
            }
            else
            {
                t = P::u8 ("Sin señal de MASTER LINK ni REANIMA Link");
                c = Theme::warning;
            }
            if (const auto chord = proc.liveChord(); chord.wanted)
            {
                if (! chord.linked)
                    t = P::u8 ("Los acordes de Live necesitan MASTER LINK"), c = Theme::warning;
                else if (! chord.track)
                    t = P::u8 ("Elige la pista de acordes en MASTER LINK"), c = Theme::warning;
                else
                    t << P::u8 (" · acorde: ") << (chord.sounding ? (chord.name.isNotEmpty() ? chord.name : P::u8 ("sin nombre")) : chord.playing ? P::u8 ("ninguno") : P::u8 ("en pausa"));
            }
            if (const auto tuning = proc.liveTuningNow(); tuning.a4 > 0.0)
                t << (tuning.usable ? P::u8 (" · La = ") + juce::String (tuning.a4, 1).replaceCharacter ('.', ',') + " Hz" : P::u8 (" · afinación no compatible: La = 440"));
        }
        if (t != text || c != colour)
        {
            text = t;
            colour = c;
            repaint();
        }
    }
    ReanimaProcessor& proc;
    juce::String text;
    juce::Colour colour;
};

// ARP · SEQ: the lanes of the pattern. Each row a lane (its name, its length, a die), sixteen cells; the step
// playing lit. Click or drag over the cells to set them (PASO: on and off), double-click a cell for its default.
//==============================================================================
// The factory presets of STEP FX and ARP · SEQ (06-12-2026), on the section's title line: the menu (by category) and
// the previous and next one. It shows the preset that matches what is set, or «Personalizado» once changed by hand.
class PatternPresetBox : public juce::Component, private juce::Timer
{
public:
    enum Kind { StepFxPresets, ArpPresets };

    PatternPresetBox (ReanimaProcessor& p, Kind k) : proc (p), kind (k)
    {
        setComponentID (k == ArpPresets ? "presets:arp" : "presets:stepfx");     // the tab guides point at it
        // a submenu per category; ARP · SEQ first splits into Arpegiador and Secuenciador
        const auto categoryMenus = [this] (int mode)
        {
            std::vector<std::pair<juce::String, juce::PopupMenu>> menus;
            for (int i = 0; i < count(); ++i)
            {
                if (mode >= 0 && PatternPresets::arp()[(size_t) i].mode != mode)
                    continue;
                const auto category = categoryOf (i);
                auto it = std::find_if (menus.begin(), menus.end(), [&] (const auto& m) { return m.first == category; });
                if (it == menus.end())
                {
                    menus.push_back ({ category, juce::PopupMenu() });
                    it = menus.end() - 1;
                }
                it->second.addItem (i + 1, nameOf (i));
            }
            return menus;
        };
        // the arrows walk the presets as the menu shows them, submenu after submenu
        const auto addOrder = [this] (int mode)
        {
            std::vector<juce::String> seen;
            for (int i = 0; i < count(); ++i)
                if ((mode < 0 || PatternPresets::arp()[(size_t) i].mode == mode) && std::find (seen.begin(), seen.end(), categoryOf (i)) == seen.end())
                {
                    seen.push_back (categoryOf (i));
                    for (int j = 0; j < count(); ++j)
                        if ((mode < 0 || PatternPresets::arp()[(size_t) j].mode == mode) && categoryOf (j) == seen.back())
                            order.push_back (j);
                }
        };
        if (kind == StepFxPresets)
            addOrder (-1);
        else
            for (int mode = 0; mode < 2; ++mode)
                addOrder (mode);
        auto* root = box.getRootMenu();
        if (kind == StepFxPresets)
        {
            for (auto& [category, menu] : categoryMenus (-1))
                root->addSubMenu (category + "  (" + juce::String (menu.getNumItems()) + ")", menu);
        }
        else
        {
            for (int mode = 0; mode < 2; ++mode)
            {
                juce::PopupMenu modeMenu;
                int n = 0;
                // 17-12-2026: the genre presets go one level deeper, under their family (Urbano, Electrónica), after
                // the first categories: the same order the arrows walk
                std::vector<std::pair<juce::String, std::pair<juce::PopupMenu, int>>> groups;
                for (auto& [category, menu] : categoryMenus (mode))
                {
                    n += menu.getNumItems();
                    const auto title = category + "  (" + juce::String (menu.getNumItems()) + ")";
                    const auto group = groupOf (category, mode);
                    if (group.isEmpty())
                    {
                        modeMenu.addSubMenu (title, menu);
                        continue;
                    }
                    auto it = std::find_if (groups.begin(), groups.end(), [&] (const auto& g) { return g.first == group; });
                    if (it == groups.end())
                    {
                        groups.push_back ({ group, {} });
                        it = groups.end() - 1;
                    }
                    it->second.first.addSubMenu (title, menu);
                    it->second.second += menu.getNumItems();
                }
                if (! groups.empty())
                    modeMenu.addSeparator();
                for (auto& [group, menu] : groups)
                    modeMenu.addSubMenu (group + "  (" + juce::String (menu.second) + ")", menu.first);
                root->addSubMenu ((mode == 0 ? P::u8 ("Arpegiador") : P::u8 ("Secuenciador")) + "  (" + juce::String (n) + ")", modeMenu);
            }
        }
        box.setTextWhenNothingSelected (P::u8 ("Personalizado"));
        generalTip = kind == StepFxPresets
                         ? P::u8 ("Presets de STEP FX: elige uno y STEP FX se enciende con sus tres carriles. Inicio se queda como lo tengas.")
                         : P::u8 ("Presets de ARP · SEQ: elige uno y el módulo se enciende con su patrón, modo, estilo o dirección, ritmo, octavas, "
                                  "swing y gate. La tonalidad, Sync, Tempo, Latch y Densidad se quedan como los tengas: las notas siguen tu tonalidad.");
        box.setTooltip (generalTip);
        box.onChange = [this]
        {
            if (const int id = box.getSelectedId(); id > 0 && ! syncing)
                choose (id - 1);
        };
        addAndMakeVisible (box);
        for (auto* b : { &previous, &next })
        {
            b->setTooltip (b == &previous ? P::u8 ("Preset anterior") : P::u8 ("Preset siguiente"));
            addAndMakeVisible (*b);
        }
        previous.setButtonText (P::u8 ("◀"));
        next.setButtonText (P::u8 ("▶"));
        previous.onClick = [this] { step (-1); };
        next.onClick = [this] { step (1); };
        // 07-12-2026: the module's own die, beside its presets
        die.setDieColour (kind == StepFxPresets ? Theme::pink : Theme::accent);
        die.setTooltip (kind == StepFxPresets
                            ? P::u8 ("Dado de STEP FX: tres carriles nuevos al azar con sentido rítmico (gates, bombeo, filtros en secuencia, "
                                     "stutter, envíos de eco y reverb, paneo, lo-fi, subidas, texturas, polirritmos...). No repite ninguna "
                                     "tirada hasta haber salido todas. Solo cambia STEP FX (y lo enciende); Inicio se queda como lo "
                                     "tengas. Deshacer lo recupera.")
                            : P::u8 ("Dado de ARP · SEQ: un patrón nuevo al azar con su modo, estilo o dirección, ritmo, octavas, swing y gate "
                                     "(arpegios, acordes, tresillos, repeticiones, bajos, melodías, acid, secuencias, polirritmos...). No repite "
                                     "ninguna tirada hasta haber salido todas. Las notas son grados de tu tonalidad; "
                                     "Sync, Tempo, Latch y Densidad se quedan como los tengas. Solo cambia ARP · SEQ (y lo enciende). Deshacer lo recupera."));
        die.onClick = [this]
        {
            proc.rollInBackground (kind == StepFxPresets ? Dice::Steps : Dice::ArpSeq);
        };
        die.watch ([this] { return proc.isRolling (kind == StepFxPresets ? Dice::Steps : Dice::ArpSeq); }, [this]
        {
            box.setTextWhenNothingSelected (P::u8 ("Suerte"));
            sync();
        });
        addAndMakeVisible (die);
        sync();
        startTimerHz (8);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        die.setBounds (r.removeFromRight (24));
        r.removeFromRight (2);
        previous.setBounds (r.removeFromLeft (22));
        next.setBounds (r.removeFromRight (22));
        box.setBounds (r.reduced (3, 0));
    }

private:
    ReanimaProcessor& proc;
    Kind kind;
    juce::ComboBox box;
    juce::TextButton previous, next;
    DiceButton die;
    int last = -1;
    bool syncing = false;
    juce::String generalTip;
    std::vector<int> order;     // the presets in the menu's order

    int count() const { return kind == StepFxPresets ? (int) PatternPresets::stepFx().size() : (int) PatternPresets::arp().size(); }
    juce::String nameOf (int i) const { return kind == StepFxPresets ? PatternPresets::stepFx()[(size_t) i].name : PatternPresets::arp()[(size_t) i].name; }
    juce::String categoryOf (int i) const { return kind == StepFxPresets ? PatternPresets::stepFx()[(size_t) i].category : PatternPresets::arp()[(size_t) i].category; }
    juce::String whyOf (int i) const { return kind == StepFxPresets ? PatternPresets::stepFx()[(size_t) i].why : PatternPresets::arp()[(size_t) i].why; }
    // the family of an ARP · SEQ category in a mode (empty: a category of the first 200, straight in the mode's menu)
    static juce::String groupOf (const juce::String& category, int mode)
    {
        for (const auto& a : PatternPresets::arp())
            if (a.mode == mode && a.category == category)
                return a.group;
        return {};
    }
    int current() const { return kind == StepFxPresets ? proc.currentStepFxPreset() : proc.currentArpPreset(); }

    void choose (int index)
    {
        last = index;
        box.setTextWhenNothingSelected (P::u8 ("Personalizado"));
        if (kind == StepFxPresets)
            proc.applyStepFxPreset (index);
        else
            proc.applyArpPreset (index);
        sync();
    }
    void step (int delta)
    {
        const int n = (int) order.size();
        if (n == 0)
            return;
        const int from = current() >= 0 ? current() : last;
        const auto at = std::find (order.begin(), order.end(), from);
        const int pos = at == order.end() ? (delta > 0 ? -1 : n) : (int) (at - order.begin());
        choose (order[(size_t) ((pos + delta + n) % n)]);
    }
    void sync()
    {
        const int now = current();
        if (now >= 0)
            last = now;
        const juce::ScopedValueSetter<bool> guard (syncing, true);
        if (now >= 0)
        {
            if (box.getSelectedId() != now + 1)
                box.setSelectedId (now + 1, juce::dontSendNotification);
        }
        else if (box.getSelectedId() != 0)
            box.setSelectedId (0, juce::dontSendNotification);
        // the tooltip tells what the chosen preset follows
        const auto tip = now >= 0 ? nameOf (now) + ": " + whyOf (now) + "\n\n" + generalTip : generalTip;
        if (box.getTooltip() != tip)
            box.setTooltip (tip);
    }
    void timerCallback() override { sync(); }
};

//==============================================================================
// STEP FX (06-12-2026): the three lanes. Each one's head: its effect, Ritmo and length (menus), the operations (OPS),
// the dice and the eraser; Profundidad, Deslizar and Swing, and the envelope of each step (Ataque, Mantener, Caída);
// then its 64 steps, drawn from the effect's neutral value (from the middle for Panorama, Tono and Anchura). What a
// drag draws: Valor, Duración (the part of the step where it acts) or Ligado (a click joins a step to the next one).
// Under the lanes, the XY pad and its four destinations (07-12-2026).
class StepFxGrid : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit StepFxGrid (ReanimaProcessor& p) : proc (p)
    {
        pattern = proc.stepFxPattern();
        shownText = proc.apvts.state.getProperty ("stepFxPattern").toString();
        const char* tips[numKnobs] = {
            "Profundidad: cuánto se aleja el efecto de neutro en cada paso (0: nada; 100 %: lo dibujado).",
            "Deslizar: de un paso al siguiente, el cambio de golpe (0) o deslizando durante todo el paso.",
            "Swing: cada segundo paso empieza más tarde (0: recto; al máximo, a tres cuartos, 75 %).",
            "Ataque: la parte del paso que tarda el efecto en entrar desde neutro (0: de golpe).",
            "Mantener: la parte del paso que el efecto se queda entero antes de la Caída (al máximo: todo el paso).",
            "Caída: la parte del paso que tarda el efecto en volver a neutro tras Mantener (0: de golpe)." };
        for (int k = 0; k < StepFx::numLanes; ++k)
            for (int j = 0; j < numKnobs; ++j)
            {
                auto& s = knob (k, j);
                s.setSliderStyle (juce::Slider::LinearHorizontal);
                s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
                s.setRange (0.0, 1.0, 0.01);
                s.setColour (juce::Slider::trackColourId, laneColour (k));
                s.setColour (juce::Slider::thumbColourId, laneColour (k).brighter (0.25f));
                s.setTooltip (P::u8 (tips[j]));
                s.onValueChange = [this, k, j] { knobValue (pattern.lane[(size_t) k], j) = (float) knob (k, j).getValue(); commit(); };
                addAndMakeVisible (s);
            }
        const auto setup = [this] (juce::TextButton& b, const char* text, const char* tip)
        {
            b.setButtonText (P::u8 (text));
            b.setTooltip (P::u8 (tip));
            addAndMakeVisible (b);
        };
        setup (generateButton, "Generar", "Pasos nuevos al azar en los tres carriles, según el efecto de cada uno (una puerta para Volumen, subidas y bajadas para el filtro...).");
        setup (clearButton, "Borrar", "Los tres carriles como al principio: Paso bajo y Volumen sin hacer nada, el tercero apagado, y el pad XY sin destinos.");
        setup (modeButtons[0], "Valor", "Arrastrar sobre los pasos dibuja su valor: cuánto actúa el efecto.");
        setup (modeButtons[1], "Duración", "Arrastrar sobre los pasos dibuja su duración: la parte del paso en la que actúa el efecto (el resto, neutro).");
        setup (modeButtons[2], "Ligado", "Un clic en un paso lo liga al siguiente: no vuelve a empezar (sin ataque nuevo) y su valor desliza hasta el del siguiente.");
        for (int m = 0; m < 3; ++m)
        {
            modeButtons[m].setClickingTogglesState (true);
            modeButtons[m].setRadioGroupId (7301);
            modeButtons[m].setColour (juce::TextButton::buttonOnColourId, Theme::pink.withAlpha (0.55f));
            modeButtons[m].onClick = [this, m] { mode = m; repaint(); };
        }
        modeButtons[0].setToggleState (true, juce::dontSendNotification);
        generateButton.onClick = [this]
        {
            juce::Random rng;
            for (int k = 0; k < StepFx::numLanes; ++k)
                Dice::makeStepFxLane (pattern, k, rng);
            commit();
        };
        clearButton.onClick = [this] { pattern = StepFx::Pattern(); commit(); };
        syncSliders();
        startTimerHz (30);
    }

    // 16-12-2026, the Nueva's FX page: lower lanes (the six knobs in two lines, the menus beside the number) and the
    // XY pad at the right of the lanes, the buttons above the lane heads. The Clásica keeps the layout it had.
    void setCompact (bool on)
    {
        compact = on;
        resized();
        repaint();
    }

    void resized() override
    {
        if (compact)
        {
            int x = padX;
            const int widths[] = { 60, 52, 52, 62, 54 };
            juce::Button* buttons[] = { &generateButton, &clearButton, &modeButtons[0], &modeButtons[1], &modeButtons[2] };
            for (int b = 0; b < 5; ++b)
            {
                buttons[b]->setBounds (x, 1, widths[b], 20);
                x += widths[b] + (b == 1 ? 8 : 3);
            }
            for (int k = 0; k < StepFx::numLanes; ++k)
                for (int j = 0; j < numKnobs; ++j)
                    knob (k, j).setBounds (knobArea (k, j));
            return;
        }
        auto bar = bottomArea().withHeight (26);
        for (auto* b : { &generateButton, &clearButton })
        {
            b->setBounds (bar.removeFromLeft (84));
            bar.removeFromLeft (6);
        }
        bar.removeFromLeft (14);
        for (auto& b : modeButtons)
        {
            b.setBounds (bar.removeFromLeft (76));
            bar.removeFromLeft (3);
        }
        for (int k = 0; k < StepFx::numLanes; ++k)
            for (int j = 0; j < numKnobs; ++j)
                knob (k, j).setBounds (knobArea (k, j));
    }

    void paint (juce::Graphics& g) override
    {
        // the step numbers over the lanes (one per beat of 4 steps)
        g.setFont (Theme::font (10.5f));
        for (int i = 0; i < StepFx::maxSteps; i += 4)
        {
            const auto c = cellArea (0, i);
            g.setColour (i % 16 == 0 ? Theme::text.withAlpha (0.75f) : Theme::dim);
            g.drawText (juce::String (i + 1), c.getX(), 0, 40, ruler() - 2, juce::Justification::bottomLeft);
        }
        const char* labels[numKnobs] = { "Prof.", "Desliz.", "Swing", "Ataque", "Mant.", "Caída" };
        for (int k = 0; k < StepFx::numLanes; ++k)
        {
            const auto& lane = pattern.lane[(size_t) k];
            const auto colour = laneColour (k);
            const bool laneOn = lane.target != StepFx::Off;
            const auto card = cardArea (k).toFloat();
            const auto r = rowArea (k);
            // each lane on its own card, edged and marked with its colour
            g.setColour (Theme::panel.interpolatedWith (colour, laneOn ? 0.05f : 0.02f));
            g.fillRoundedRectangle (card, 5.0f);
            g.setColour (colour.withAlpha (laneOn ? 0.45f : 0.2f));
            g.drawRoundedRectangle (card.reduced (0.5f), 5.0f, 1.0f);
            g.setColour (colour.withAlpha (laneOn ? 1.0f : 0.4f));
            g.fillRoundedRectangle (card.withWidth (3.0f).reduced (0.0f, 6.0f), 1.5f);
            g.setColour (laneOn ? colour : Theme::dim);
            g.setFont (Theme::caps (11.0f));
            if (compact)
                g.drawText (juce::String (k + 1), r.getX(), r.getY() - 1, 14, 18, juce::Justification::centredLeft);
            else
                g.drawText ("CARRIL " + juce::String (k + 1), r.withHeight (14).withWidth (headWidth), juce::Justification::centredLeft);
            for (int part = 0; part < 3; ++part)
            {
                const auto box = menuArea (k, part);
                g.setColour (Theme::well);
                g.fillRoundedRectangle (box.toFloat(), 3.0f);
                g.setColour (colour.withAlpha (laneOn ? 0.55f : 0.25f));
                g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 3.0f, 1.0f);
                g.setColour (Theme::text);
                g.setFont (Theme::font (11.5f));
                const juce::String text = part == 0 ? juce::String::fromUTF8 (StepFx::targetName (lane.target))
                                        : part == 1 ? juce::String (StepFx::rateName (lane.rate))
                                                    : juce::String (lane.length) + P::u8 (" p.");
                g.drawFittedText (text + P::u8 (" ▾"), box.reduced (2, 0), juce::Justification::centred, 1, 0.75f);
            }
            g.setFont (Theme::font (10.5f));
            for (int j = 0; j < numKnobs; ++j)
            {
                const auto a = knobArea (k, j);
                const bool byXy = drivenByXy (k, j);
                g.setColour (byXy ? Theme::pink : Theme::dim);
                g.drawText (byXy ? juce::String ("XY") : P::u8 (labels[j]), a.getX() - labelWidth (j), a.getY(), labelWidth (j) - 2, a.getHeight(),
                            juce::Justification::centredLeft);
            }
            // OPS, the dice, the eraser
            {
                const auto o = opsArea (k).toFloat();
                g.setColour (Theme::well);
                g.fillRoundedRectangle (o, 4.0f);
                g.setColour (Theme::dim);
                g.drawRoundedRectangle (o.reduced (0.5f), 4.0f, 1.0f);
                g.setColour (Theme::text);
                g.setFont (Theme::caps (10.0f));
                g.drawText ("OPS", o, juce::Justification::centred);
            }
            drawIcon (g, dieArea (k).toFloat(), true);
            drawIcon (g, eraseArea (k).toFloat(), false);

            const int playing = proc.stepFxPlayer().shownStep[(size_t) k].load (std::memory_order_relaxed);
            const bool on = proc.paramValue (P::StepFxOn) > 0.5f && lane.target != StepFx::Off;
            for (int i = 0; i < StepFx::maxSteps; ++i)
                drawCell (g, k, i, cellArea (k, i).toFloat(), on && i == playing);
        }
        // under the lanes: what the mouse is over, and the XY pad with its destinations
        const auto bottom = bottomArea();
        g.setFont (Theme::font (11.5f));
        if (compact && hover.first >= 0 && pattern.lane[(size_t) hover.first].target != StepFx::Off)
        {
            // under the pad, in two lines
            const auto& lane = pattern.lane[(size_t) hover.first];
            const int i = hover.second;
            const auto under = juce::Rectangle<int> (sideX(), xyArea().getBottom() + 4, getWidth() - sideX(), getHeight() - xyArea().getBottom() - 4);
            g.setColour (Theme::text);
            g.drawFittedText ("CARRIL " + juce::String (hover.first + 1) + P::u8 (" · paso ") + juce::String (i + 1) + ": "
                                  + StepFx::valueText (lane.target, lane.value[(size_t) i], lane.depth)
                                  + P::u8 (" · duración ") + juce::String (juce::roundToInt (lane.gate[(size_t) i] * 100.0f)) + " %",
                              under, juce::Justification::centredTop, 2, 0.8f);
        }
        else if (! compact && hover.first >= 0 && pattern.lane[(size_t) hover.first].target != StepFx::Off)
        {
            const auto& lane = pattern.lane[(size_t) hover.first];
            const int i = hover.second;
            juce::String text = "CARRIL " + juce::String (hover.first + 1) + P::u8 (" · paso ") + juce::String (i + 1) + ": "
                              + StepFx::valueText (lane.target, lane.value[(size_t) i], lane.depth)
                              + P::u8 (" · duración ") + juce::String (juce::roundToInt (lane.gate[(size_t) i] * 100.0f)) + " %"
                              + (lane.tie[(size_t) i] != 0 ? P::u8 (" · ligado al siguiente") : juce::String());
            g.setColour (Theme::text);
            g.drawText (text, bottom.getX(), bottom.getY() + 34, xyDestArea (0).getX() - bottom.getX() - 8, 16, juce::Justification::centredLeft);
        }
        g.setColour (Theme::dim);
        if (! compact)
        {
        const char* modeHelp[] = { "Arrastra para dibujar el valor de los pasos. Doble clic: el paso vuelve a neutro.",
                                   "Arrastra para dibujar la duración de los pasos (la barra blanca). Doble clic: el paso entero.",
                                   "Clic en un paso: se liga (o se suelta) con el siguiente. La raya bajo los pasos marca los ligados." };
        g.drawText (P::u8 (modeHelp[mode]), bottom.getX(), bottom.getY() + 54, xyDestArea (0).getX() - bottom.getX() - 8, 16, juce::Justification::centredLeft);
        }

        for (int j = 0; j < 4; ++j)
        {
            const auto box = xyDestArea (j);
            g.setColour (Theme::dim);
            g.setFont (Theme::caps (10.5f));
            if (j % 2 == 0)
                g.drawText (j < 2 ? "X" : "Y", box.getX() - 16, box.getY(), 14, box.getHeight(), juce::Justification::centredRight);
            g.setColour (Theme::well);
            g.fillRoundedRectangle (box.toFloat(), 3.0f);
            g.setColour (Theme::pink.withAlpha (pattern.xy[(size_t) j] != StepFx::XyNone ? 0.7f : 0.25f));
            g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 3.0f, 1.0f);
            g.setColour (Theme::text);
            g.setFont (Theme::font (10.5f));
            g.drawFittedText (juce::String::fromUTF8 (StepFx::xyDestName (pattern.xy[(size_t) j])) + P::u8 (" ▾"), box.reduced (3, 0),
                              juce::Justification::centred, 1, 0.75f);
        }
        const auto pad = xyArea().toFloat();
        g.setColour (Theme::well);
        g.fillRoundedRectangle (pad, 4.0f);
        g.setColour (Theme::pink.withAlpha (0.45f));
        g.drawRoundedRectangle (pad.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (Theme::dim.withAlpha (0.35f));
        for (int q = 1; q < 4; ++q)
        {
            g.drawVerticalLine ((int) (pad.getX() + pad.getWidth() * q / 4.0f), pad.getY() + 2.0f, pad.getBottom() - 2.0f);
            g.drawHorizontalLine ((int) (pad.getY() + pad.getHeight() * q / 4.0f), pad.getX() + 2.0f, pad.getRight() - 2.0f);
        }
        const float px = proc.paramValue (P::StepFxX), py = proc.paramValue (P::StepFxY);
        const auto dot = juce::Point<float> (pad.getX() + 6.0f + (pad.getWidth() - 12.0f) * px, pad.getBottom() - 6.0f - (pad.getHeight() - 12.0f) * py);
        const bool used = pattern.xy != std::array<int, 4> {};
        g.setColour (Theme::pink.withAlpha (used ? 1.0f : 0.4f));
        g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (dot));
        // the matrix moving it (XY: X, XY: Y): a ring where it is now, joined to the knob's own point
        const float mx = proc.engine.modShown[(size_t) P::DstXyX].load (std::memory_order_relaxed);
        const float my = proc.engine.modShown[(size_t) P::DstXyY].load (std::memory_order_relaxed);
        if (std::abs (mx) > 1.0e-4f || std::abs (my) > 1.0e-4f)
        {
            const float qx = juce::jlimit (0.0f, 1.0f, px + mx), qy = juce::jlimit (0.0f, 1.0f, py + my);
            const auto moved = juce::Point<float> (pad.getX() + 6.0f + (pad.getWidth() - 12.0f) * qx, pad.getBottom() - 6.0f - (pad.getHeight() - 12.0f) * qy);
            g.setColour (Theme::pink.withAlpha (0.5f));
            g.drawLine ({ dot, moved }, 1.0f);
            g.setColour (Theme::pink);
            g.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (moved), 1.6f);
        }
        g.setColour (Theme::dim);
        g.setFont (Theme::caps (10.5f));
        g.drawText ("XY", pad.reduced (4.0f), juce::Justification::topLeft);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto hit = cellAt (e.getPosition());
        if (hit != hover)
        {
            hover = hit;
            repaint();
        }
        juce::String tip;
        const auto pos = e.getPosition();
        for (int k = 0; k < StepFx::numLanes; ++k)
        {
            if (menuArea (k, 0).contains (pos)) tip = P::u8 ("El efecto que mueve este carril: filtros (Paso bajo, Paso alto, Paso banda, Muesca, Pico, Peine, Vocal), "
                                                             "nivel y espacio (Volumen, Panorama, Anchura), color (Distorsión, Excitador, Bitcrusher, Downsampler, Anillo), "
                                                             "modulación (Chorus, Flanger, Phaser, Tono), tiempo (Repetidor, Reverse, Frenado, Congelar, Media vel.) "
                                                             "y envíos (Delay, Eco tiempo, Eco realim., Reverb).");
            if (menuArea (k, 1).contains (pos)) tip = P::u8 ("Ritmo: lo que dura cada paso, a tempo de la canción.");
            if (menuArea (k, 2).contains (pos)) tip = P::u8 ("Cuántos pasos suenan antes de volver al primero (1 a 64). Carriles de longitudes distintas se desplazan entre sí.");
            if (opsArea (k).contains (pos))     tip = P::u8 ("Operaciones con los pasos de este carril: invertir, al revés, desplazar, duplicar.");
            if (dieArea (k).contains (pos))     tip = P::u8 ("Pasos al azar en este carril, según su efecto.");
            if (eraseArea (k).contains (pos))   tip = P::u8 ("Todos los pasos de este carril donde su efecto no hace nada.");
        }
        for (int j = 0; j < 4; ++j)
            if (xyDestArea (j).contains (pos))
                tip = P::u8 ("Lo que mueve el pad XY en este eje: la Profundidad, el Deslizar o el Swing de un carril, o la Mezcla de todo STEP FX. "
                             "Mientras tiene destino, el pad manda sobre ese control.");
        if (xyArea().contains (pos))
            tip = P::u8 ("Pad XY: arrastra el punto. X mueve sus dos destinos, Y los suyos. Se puede automatizar desde el DAW (XY: X y XY: Y).");
        if (hit.first >= 0)
            tip = P::u8 (mode == 0 ? "Arrastra para dibujar los pasos. Doble clic: el paso vuelve a neutro."
                       : mode == 1 ? "Arrastra para dibujar la duración de los pasos. Doble clic: el paso entero."
                                   : "Clic: liga el paso al siguiente (o lo suelta).");
        setTooltip (tip);
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hover = { -1, -1 };
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto pos = e.getPosition();
        for (int k = 0; k < StepFx::numLanes; ++k)
        {
            for (int part = 0; part < 3; ++part)
                if (menuArea (k, part).contains (pos))
                {
                    showMenu (k, part);
                    return;
                }
            if (opsArea (k).contains (pos))
            {
                showOps (k);
                return;
            }
            if (dieArea (k).contains (pos))
            {
                juce::Random rng;
                Dice::makeStepFxLane (pattern, k, rng);
                commit();
                return;
            }
            if (eraseArea (k).contains (pos))
            {
                pattern.neutralise (k);
                commit();
                return;
            }
        }
        for (int j = 0; j < 4; ++j)
            if (xyDestArea (j).contains (pos))
            {
                showXyMenu (j);
                return;
            }
        dragLane = -1;
        draggingPad = false;
        if (xyArea().contains (pos))
        {
            draggingPad = true;
            for (const char* id : { "stepFxX", "stepFxY" })
                if (auto* prm = proc.apvts.getParameter (id))
                    prm->beginChangeGesture();
            setPad (pos);
            return;
        }
        if (const auto hit = cellAt (pos); hit.first >= 0)
        {
            dragLane = hit.first;
            if (mode == 2)
            {
                auto& t = pattern.lane[(size_t) hit.first].tie[(size_t) hit.second];
                tieValue = t != 0 ? 0 : 1;
                t = (unsigned char) tieValue;
                lastTieStep = hit.second;
                commit();
            }
            else
                setCell (hit.first, hit.second, pos.y);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto pos = e.getPosition();
        if (draggingPad)
        {
            setPad (pos);
            return;
        }
        if (dragLane < 0)
            return;
        const int i = juce::jlimit (0, StepFx::maxSteps - 1, (int) ((pos.x - cellsLeft()) / std::max (1.0f, cellWidth())));
        if (mode == 2)
        {
            if (i != lastTieStep)
            {
                pattern.lane[(size_t) dragLane].tie[(size_t) i] = (unsigned char) tieValue;
                lastTieStep = i;
                commit();
            }
            return;
        }
        setCell (dragLane, i, pos.y);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (draggingPad)
            for (const char* id : { "stepFxX", "stepFxY" })
                if (auto* prm = proc.apvts.getParameter (id))
                    prm->endChangeGesture();
        draggingPad = false;
        dragLane = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const auto hit = cellAt (e.getPosition()); hit.first >= 0 && mode != 2)
        {
            auto& lane = pattern.lane[(size_t) hit.first];
            if (mode == 0)
                lane.value[(size_t) hit.second] = StepFx::neutralValue (lane.target);
            else
                lane.gate[(size_t) hit.second] = 1.0f;
            commit();
        }
    }

private:
    static constexpr int numKnobs = 6;
    // a colour per lane (rosa = STEP FX, then turquesa and amarillo; docs/colores_modulos.md)
    static juce::Colour laneColour (int k) { return k == 0 ? Theme::pink : k == 1 ? Theme::teal : Theme::warning; }
    static constexpr int headWidth = 236, rulerHeight = 16, laneGap = 10, padX = 8, padY = 6, bottomHeight = 112;
    bool compact = false;
    int head() const { return compact ? 304 : headWidth; }
    int side() const { return compact ? 196 : 0; }
    int ruler() const { return compact ? 24 : rulerHeight; }
    int sideX() const { return getWidth() - side() + 8; }
    juce::Slider& knob (int k, int j) { return knobs[(size_t) (k * numKnobs + j)]; }
    static float& knobValue (StepFx::Lane& l, int j)
    {
        switch (j)
        {
            case 0: return l.depth;
            case 1: return l.glide;
            case 2: return l.swing;
            case 3: return l.attack;
            case 4: return l.hold;
            default: return l.release;
        }
    }
    // the XY pad drives this lane's Profundidad (0), Deslizar (1) or Swing (2)
    bool drivenByXy (int k, int j) const
    {
        if (j > 2)
            return false;
        const int dest = (j == 0 ? StepFx::XyDepth1 : j == 1 ? StepFx::XyGlide1 : StepFx::XySwing1) + k;
        return std::find (pattern.xy.begin(), pattern.xy.end(), dest) != pattern.xy.end();
    }
    static int labelWidth (int j) { return j < 3 ? 38 : 42; }
    int laneHeight() const
    {
        if (compact)
            return std::max (66, (getHeight() - ruler() - (StepFx::numLanes - 1) * laneGap) / StepFx::numLanes);
        return std::max (104, (getHeight() - rulerHeight - bottomHeight - (StepFx::numLanes - 1) * laneGap) / StepFx::numLanes);
    }
    juce::Rectangle<int> cardArea (int k) const { return { 0, ruler() + k * (laneHeight() + laneGap), getWidth() - side(), laneHeight() }; }
    juce::Rectangle<int> rowArea (int k) const { return cardArea (k).reduced (padX, padY); }
    juce::Rectangle<int> bottomArea() const { const int y = cardArea (StepFx::numLanes - 1).getBottom() + 8; return { 0, y, getWidth(), getHeight() - y }; }
    juce::Rectangle<int> knobArea (int k, int j) const
    {
        const auto r = rowArea (k);
        if (compact)
        {
            const int colWidth = head() / 3, c = j % 3, line = j / 3;
            return { r.getX() + c * colWidth + labelWidth (j), r.getY() + 22 + line * 18, colWidth - labelWidth (j) - 6, 16 };
        }
        const int col = j / 3, row = j % 3;
        const int x = r.getX() + (col == 0 ? labelWidth (0) : 118 + labelWidth (3));
        return { x, r.getY() + 42 + row * 18, col == 0 ? 112 - labelWidth (0) : headWidth - 128 - labelWidth (3), 16 };
    }
    juce::Rectangle<int> menuArea (int k, int part) const
    {
        const auto r = rowArea (k);
        const int widths[] = { 92, 48, 48 };
        int x = r.getX() + (compact ? 16 : 0);
        for (int p = 0; p < part; ++p)
            x += widths[p] + 3;
        return { x, r.getY() + (compact ? -1 : 18), widths[part], 18 };
    }
    juce::Rectangle<int> opsArea (int k) const { const auto r = rowArea (k); return { r.getX() + head() - 86, r.getY() - 1, 34, 18 }; }
    juce::Rectangle<int> dieArea (int k) const { const auto r = rowArea (k); return { r.getX() + head() - 46, r.getY() - 1, 18, 18 }; }
    juce::Rectangle<int> eraseArea (int k) const { const auto r = rowArea (k); return { r.getX() + head() - 24, r.getY() - 1, 18, 18 }; }
    juce::Rectangle<int> xyArea() const
    {
        if (compact)
        {
            const int width = getWidth() - sideX(), size = std::max (40, std::min (width, getHeight() - 50 - 30));
            return { sideX() + (width - size) / 2, 50, size, size };
        }
        const auto b = bottomArea();
        const int side = std::max (40, b.getHeight() - 2);
        return { b.getRight() - padX - side, b.getY(), side, side };
    }
    juce::Rectangle<int> xyDestArea (int j) const
    {
        if (compact)
        {
            const int w = (getWidth() - sideX() - 16 - 4) / 2;
            return { sideX() + 16 + (j % 2) * (w + 4), j < 2 ? 2 : 26, w, 20 };
        }
        const auto pad = xyArea();
        const int w = 132, h = 20;
        const int x = pad.getX() - 12 - (2 - j % 2) * (w + 4) + 4;
        const int y = pad.getY() + (j < 2 ? 14 : 58);
        return { x, y, w, h };
    }
    int cellsLeft() const { return padX + head(); }
    float cellWidth() const { return (float) (getWidth() - side() - 2 * padX - head()) / (float) StepFx::maxSteps; }
    juce::Rectangle<int> cellArea (int k, int i) const
    {
        const auto r = rowArea (k);
        const int x0 = cellsLeft() + (int) std::lround (i * cellWidth()), x1 = cellsLeft() + (int) std::lround ((i + 1) * cellWidth());
        return { x0 + 1, r.getY(), std::max (1, x1 - x0 - 1), r.getHeight() };
    }
    std::pair<int, int> cellAt (juce::Point<int> p) const
    {
        for (int k = 0; k < StepFx::numLanes; ++k)
            if (rowArea (k).contains (p) && p.x >= cellsLeft())
                return { k, juce::jlimit (0, StepFx::maxSteps - 1, (int) ((p.x - cellsLeft()) / std::max (1.0f, cellWidth()))) };
        return { -1, -1 };
    }

    void drawIcon (juce::Graphics& g, juce::Rectangle<float> r, bool die)
    {
        g.setColour (Theme::well);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Theme::dim);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        const auto c = r.getCentre();
        if (die)
        {
            const float d = r.getWidth() * 0.24f;
            for (const auto off : { juce::Point<float> (-d, -d), juce::Point<float> (d, d), juce::Point<float> (0.0f, 0.0f), juce::Point<float> (d, -d), juce::Point<float> (-d, d) })
                g.fillEllipse (juce::Rectangle<float> (2.4f, 2.4f).withCentre (c + off));
        }
        else
            g.drawLine (c.x - 4.0f, c.y, c.x + 4.0f, c.y, 1.6f);       // a dash: back to neutral
    }

    void drawCell (juce::Graphics& g, int k, int i, juce::Rectangle<float> r, bool playing)
    {
        const auto& lane = pattern.lane[(size_t) k];
        const bool inLength = i < lane.length;
        const auto colour = laneColour (k).withAlpha (lane.target == StepFx::Off ? 0.15f : (inLength ? 0.9f : 0.22f));
        g.setColour (Theme::lift (Theme::well, i % 4 == 0 ? 0.12f : 0.0f));
        g.fillRect (r);
        if (playing)
        {
            g.setColour (Theme::text);
            g.drawRect (r, 1.5f);
        }
        const auto inner = r.reduced (1.0f, 2.0f);
        const float v = lane.value[(size_t) i];
        const float from = StepFx::neutralValue (lane.target);
        const float base = StepFx::fromMiddle (lane.target) ? 0.5f : (from > 0.5f ? 1.0f : 0.0f);
        const float yv = inner.getBottom() - inner.getHeight() * v, yb = inner.getBottom() - inner.getHeight() * base;
        const float gate = lane.gate[(size_t) i];
        g.setColour (colour);
        // the bar from the effect's neutral (the top for Paso bajo and Volumen: a step down is a step that acts), as
        // wide as the step's Duración
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (inner.getX(), std::min (yv, yb), inner.getX() + std::max (1.0f, inner.getWidth() * gate),
                                                                std::max (yv, yb) + 1.0f));
        if (mode == 1)
        {
            // Duración: a white bar on the left, as tall as the part of the step that acts
            g.setColour (Theme::text.withAlpha (inLength ? 0.75f : 0.25f));
            g.fillRect (juce::Rectangle<float> (inner.getX(), inner.getBottom() - inner.getHeight() * gate, 2.0f, inner.getHeight() * gate));
        }
        if (lane.tie[(size_t) i] != 0)
        {
            // Ligado: a line under the step that reaches into the next one
            g.setColour (laneColour (k).withAlpha (inLength ? 1.0f : 0.35f).brighter (0.3f));
            g.fillRect (juce::Rectangle<float> (inner.getX() + inner.getWidth() * 0.5f, r.getBottom() - (mode == 2 ? 5.0f : 3.0f), inner.getWidth() + 3.0f, mode == 2 ? 4.0f : 2.0f));
        }
    }

    void setCell (int k, int i, int y)
    {
        const auto r = cellArea (k, i).toFloat().reduced (1.0f, 2.0f);
        float v = juce::jlimit (0.0f, 1.0f, (r.getBottom() - (float) y) / std::max (1.0f, r.getHeight()));
        auto& lane = pattern.lane[(size_t) k];
        if (mode == 1)
        {
            const float gate = juce::jlimit (0.05f, 1.0f, std::round (v * 20.0f) / 20.0f);
            if (lane.gate[(size_t) i] != gate)
            {
                lane.gate[(size_t) i] = gate;
                commit();
            }
            return;
        }
        if (lane.target == StepFx::Pitch)
            v = 0.5f + std::round ((v - 0.5f) * 24.0f) / 24.0f;        // whole semitones
        else
            v = std::round (v * 100.0f) / 100.0f;
        if (lane.value[(size_t) i] != v)
        {
            lane.value[(size_t) i] = v;
            commit();
        }
    }

    void setPad (juce::Point<int> pos)
    {
        const auto pad = xyArea().toFloat().reduced (6.0f);
        const float x = juce::jlimit (0.0f, 1.0f, ((float) pos.x - pad.getX()) / std::max (1.0f, pad.getWidth()));
        const float y = juce::jlimit (0.0f, 1.0f, (pad.getBottom() - (float) pos.y) / std::max (1.0f, pad.getHeight()));
        if (auto* prm = proc.apvts.getParameter ("stepFxX"))
            prm->setValueNotifyingHost (x);
        if (auto* prm = proc.apvts.getParameter ("stepFxY"))
            prm->setValueNotifyingHost (y);
        repaint();
    }

    void showMenu (int k, int part)
    {
        juce::PopupMenu menu;
        auto& lane = pattern.lane[(size_t) k];
        if (part == 0)
            for (const int t : StepFx::menuOrder())        // in groups: filters, level, colour, modulation, time, sends
            {
                if (t < 0)
                    menu.addSectionHeader (juce::String::fromUTF8 (StepFx::groupName (-t)));
                else
                    menu.addItem (t + 1, juce::String::fromUTF8 (StepFx::targetName (t)), true, t == lane.target);
            }
        else if (part == 1)
            for (int r = 0; r < StepFx::numRates; ++r)
                menu.addItem (r + 1, StepFx::rateName (r), true, r == lane.rate);
        else
            for (const int n : { 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 24, 32, 48, 64 })
                menu.addItem (n, juce::String (n) + P::u8 (n == 1 ? " paso" : " pasos"), true, n == lane.length);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (menuArea (k, part))),
                            [safe = juce::Component::SafePointer<StepFxGrid> (this), k, part] (int chosen)
                            {
                                if (safe == nullptr || chosen <= 0)
                                    return;
                                auto& l = safe->pattern.lane[(size_t) k];
                                if (part == 0)
                                {
                                    // a new effect starts neutral (the old effect's drawing would mean something else)
                                    if (l.target != chosen - 1)
                                    {
                                        l.target = chosen - 1;
                                        safe->pattern.neutralise (k);
                                    }
                                }
                                else if (part == 1)
                                    l.rate = chosen - 1;
                                else
                                    l.length = chosen;
                                safe->commit();
                            });
    }

    void showOps (int k)
    {
        juce::PopupMenu menu;
        const auto& lane = pattern.lane[(size_t) k];
        menu.addItem (1, P::u8 ("Invertir (los pasos altos, bajos)"));
        menu.addItem (2, P::u8 ("Al revés"));
        menu.addItem (3, P::u8 ("Desplazar a la derecha"));
        menu.addItem (4, P::u8 ("Desplazar a la izquierda"));
        menu.addItem (5, P::u8 ("Duplicar (el doble de pasos)"), lane.length * 2 <= StepFx::maxSteps);
        menu.addSeparator();
        menu.addItem (6, P::u8 ("Todos los pasos enteros (duración)"));
        menu.addItem (7, P::u8 ("Quitar los ligados"));
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (opsArea (k))),
                            [safe = juce::Component::SafePointer<StepFxGrid> (this), k] (int chosen)
                            {
                                if (safe == nullptr || chosen <= 0)
                                    return;
                                auto& pat = safe->pattern;
                                switch (chosen)
                                {
                                    case 1: StepFx::invert (pat, k); break;
                                    case 2: StepFx::reverse (pat, k); break;
                                    case 3: StepFx::shift (pat, k, 1); break;
                                    case 4: StepFx::shift (pat, k, -1); break;
                                    case 5: StepFx::duplicate (pat, k); break;
                                    case 6: pat.lane[(size_t) k].gate.fill (1.0f); break;
                                    default: pat.lane[(size_t) k].tie.fill (0); break;
                                }
                                safe->commit();
                            });
    }

    void showXyMenu (int j)
    {
        juce::PopupMenu menu;
        for (int d = 0; d < StepFx::numXyDests; ++d)
        {
            if (d == StepFx::XyDepth1 || d == StepFx::XyMix)
                menu.addSeparator();
            menu.addItem (d + 1, juce::String::fromUTF8 (StepFx::xyDestName (d)), true, pattern.xy[(size_t) j] == d);
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (xyDestArea (j))),
                            [safe = juce::Component::SafePointer<StepFxGrid> (this), j] (int chosen)
                            {
                                if (safe == nullptr || chosen <= 0)
                                    return;
                                safe->pattern.xy[(size_t) j] = chosen - 1;
                                safe->commit();
                            });
    }

    void syncSliders()
    {
        for (int k = 0; k < StepFx::numLanes; ++k)
            for (int j = 0; j < numKnobs; ++j)
                knob (k, j).setValue (knobValue (pattern.lane[(size_t) k], j), juce::dontSendNotification);
    }

    void commit()
    {
        proc.setStepFxPattern (pattern);
        shownText = proc.apvts.state.getProperty ("stepFxPattern").toString();
        repaint();
    }

    void timerCallback() override
    {
        // a project, preset or undo that changed the lanes
        const auto text = proc.apvts.state.getProperty ("stepFxPattern").toString();
        if (text != shownText)
        {
            shownText = text;
            pattern = StepFx::Pattern::fromString (text);
            syncSliders();
            seenLast.clear();
        }
        // drawn again only when something of it has moved (UI-18, 27-12-2026: thirty times a second, also with all still)
        std::vector<float> now { proc.paramValue (P::StepFxOn), proc.paramValue (P::StepFxX), proc.paramValue (P::StepFxY),
                                 proc.engine.modShown[(size_t) P::DstXyX].load (std::memory_order_relaxed),
                                 proc.engine.modShown[(size_t) P::DstXyY].load (std::memory_order_relaxed) };
        for (int k = 0; k < StepFx::numLanes; ++k)
            now.push_back ((float) proc.stepFxPlayer().shownStep[(size_t) k].load (std::memory_order_relaxed));
        if (now != seenLast)
        {
            seenLast = std::move (now);
            repaint();
        }
    }
    std::vector<float> seenLast;

    ReanimaProcessor& proc;
    StepFx::Pattern pattern;
    juce::String shownText;
    int dragLane = -1, mode = 0, tieValue = 1, lastTieStep = -1;
    bool draggingPad = false;
    std::pair<int, int> hover { -1, -1 };
    std::array<juce::Slider, StepFx::numLanes * numKnobs> knobs;
    juce::TextButton generateButton, clearButton;
    std::array<juce::TextButton, 3> modeButtons;
};

class StepGrid : public juce::Component, private juce::Timer
{
public:
    explicit StepGrid (ReanimaProcessor& p) : proc (p)
    {
        pattern = proc.seqPattern();
        const auto setup = [this] (juce::TextButton& b, const char* text, const char* tip)
        {
            b.setButtonText (P::u8 (text));
            b.setTooltip (P::u8 (tip));
            addAndMakeVisible (b);
        };
        setup (generateButton, "Generar", "Un patrón nuevo al azar, en la tonalidad: notas del acorde sobre todo. "
                                          "Las longitudes de los carriles se quedan.");
        setup (clearButton, "Borrar", "El patrón por defecto: 16 pasos encendidos, la nota de la tecla, velocidad 100, gate 50 %.");
        setup (saveButton, "Guardar...", "Guarda el patrón en un archivo (Documentos/Blackpanda/Reanima/Patrones) para usarlo en otros proyectos.");
        setup (loadButton, "Cargar...", "Carga un patrón guardado.");
        generateButton.onClick = [this]
        {
            juce::Random rng;
            StepSeq::generate (pattern, -1, 0.7f, rng);
            commit();
        };
        clearButton.onClick = [this] { pattern = StepSeq::Pattern(); commit(); };
        saveButton.onClick = [this] { savePattern(); };
        loadButton.onClick = [this] { loadPattern(); };
        drag = std::make_unique<MidiDrag> ("ARRASTRAR MIDI",
                                           "Arrastra este botón a una pista MIDI de Ableton: crea un clip con lo que tocaría el patrón, desde el compás 1, "
                                           "con el acorde (Arp) o la tecla (Seq) que pulsaste por última vez (si no, Do mayor). Dura hasta que los carriles "
                                           "vuelven a coincidir (de 1 a 8 compases). Clic: guardarlo como archivo .mid.",
                                           [this] { return proc.writeSeqMidi(); });
        addAndMakeVisible (*drag);
        startTimerHz (30);
    }

    void resized() override
    {
        auto bar = getLocalBounds().removeFromBottom (28);
        for (auto* b : { &generateButton, &clearButton, &saveButton, &loadButton })
        {
            b->setBounds (bar.removeFromLeft (92));
            bar.removeFromLeft (6);
        }
        drag->setBounds (bar.removeFromRight (170));
    }

    void paint (juce::Graphics& g) override
    {
        const bool seq = proc.paramValue (P::ArpMode) > 0.5f;
        for (int lane = 0; lane < StepSeq::numLanes; ++lane)
        {
            const auto row = rowArea (lane);
            const auto head = row.withWidth (headWidth);
            // each lane its colour (07-12-2026: all were blue): a mark at its edge, its name and its steps
            g.setColour (laneColour (lane));
            g.fillRoundedRectangle (head.toFloat().withWidth (3.0f).reduced (0.0f, 2.0f), 1.5f);
            g.setFont (Theme::caps (11.0f));
            g.drawText (StepSeq::laneName (lane), head.withHeight (14).withTrimmedLeft (8), juce::Justification::centredLeft);
            g.setFont (Theme::font (11.5f));
            const auto lenBox = lengthArea (lane);
            g.setColour (Theme::well);
            g.fillRoundedRectangle (lenBox.toFloat(), 3.0f);
            g.setColour (Theme::text);
            g.drawText (juce::String (pattern.length[(size_t) lane]) + P::u8 (" pasos ▾"), lenBox, juce::Justification::centred);
            drawDie (g, dieArea (lane).toFloat());
            if (lane == StepSeq::Note)
            {
                g.setColour (Theme::dim);
                g.setFont (Theme::font (10.0f));
                g.drawText (seq ? P::u8 ("grados desde la tecla") : P::u8 ("grados sobre la nota"), head.withTrimmedTop (head.getHeight() - 12).withTrimmedLeft (8), juce::Justification::centredLeft);
            }

            const int playing = proc.seqPlayer().shownStep[(size_t) lane].load (std::memory_order_relaxed);
            for (int k = 0; k < StepSeq::maxSteps; ++k)
                drawCell (g, lane, k, cellArea (lane, k).toFloat(), k == playing);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto pos = e.getPosition();
        for (int lane = 0; lane < StepSeq::numLanes; ++lane)
        {
            if (lengthArea (lane).contains (pos))
            {
                chooseLength (lane);
                return;
            }
            if (dieArea (lane).contains (pos))
            {
                juce::Random rng;
                StepSeq::generate (pattern, lane, 0.7f, rng);
                commit();
                return;
            }
        }
        dragLane = -1;
        if (const auto hit = cellAt (pos); hit.first >= 0)
        {
            dragLane = hit.first;
            if (dragLane == StepSeq::On)
                paintOn = pattern.at (StepSeq::On, hit.second) < 0.5f ? 1.0f : 0.0f;
            setCell (hit.first, hit.second, pos.y);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragLane < 0)
            return;
        const auto pos = e.getPosition();
        const int k = juce::jlimit (0, StepSeq::maxSteps - 1, (pos.x - cellsLeft()) / std::max (1, cellWidth()));
        setCell (dragLane, k, pos.y);
    }

    void mouseUp (const juce::MouseEvent&) override { dragLane = -1; }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const auto hit = cellAt (e.getPosition()); hit.first >= 0 && hit.first != StepSeq::On)
        {
            pattern.value[(size_t) hit.first][(size_t) hit.second] = StepSeq::laneRange (hit.first).def;
            commit();
        }
    }

private:

    static constexpr int headWidth = 132;
    // the module's blue for the steps that sound, then one colour of the palette for each lane
    static juce::Colour laneColour (int lane)
    {
        switch (lane)
        {
            case StepSeq::On:       return Theme::accent;
            case StepSeq::Note:     return Theme::good;
            case StepSeq::Octave:   return Theme::violet;
            case StepSeq::Velocity: return Theme::accent2;
            case StepSeq::Gate:     return Theme::teal;
            case StepSeq::Chance:   return Theme::warning;
            case StepSeq::Ratchet:  return Theme::pink;
            default:                return Theme::accent;
        }
    }
    int laneHeight() const { return std::max (20, (getHeight() - 36) / StepSeq::numLanes - 4); }
    juce::Rectangle<int> rowArea (int lane) const { return { 0, lane * (laneHeight() + 4), getWidth(), laneHeight() }; }
    juce::Rectangle<int> lengthArea (int lane) const { const auto r = rowArea (lane); return { r.getX() + 8, r.getY() + 16, 74, 18 }; }
    juce::Rectangle<int> dieArea (int lane) const { const auto r = rowArea (lane); return { r.getX() + 88, r.getY() + 15, 20, 20 }; }
    int cellsLeft() const { return headWidth; }
    int cellWidth() const { return (getWidth() - headWidth) / StepSeq::maxSteps; }
    juce::Rectangle<int> cellArea (int lane, int k) const
    {
        const auto r = rowArea (lane);
        return { cellsLeft() + k * cellWidth() + 1, r.getY(), cellWidth() - 2, r.getHeight() };
    }
    std::pair<int, int> cellAt (juce::Point<int> p) const
    {
        for (int lane = 0; lane < StepSeq::numLanes; ++lane)
            if (rowArea (lane).contains (p) && p.x >= cellsLeft())
                return { lane, juce::jlimit (0, StepSeq::maxSteps - 1, (p.x - cellsLeft()) / std::max (1, cellWidth())) };
        return { -1, -1 };
    }

    void drawDie (juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour (Theme::well);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (Theme::dim);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        const auto c = r.getCentre();
        const float d = r.getWidth() * 0.24f;
        for (const auto off : { juce::Point<float> (-d, -d), juce::Point<float> (d, d), juce::Point<float> (0.0f, 0.0f), juce::Point<float> (d, -d), juce::Point<float> (-d, d) })
            g.fillEllipse (juce::Rectangle<float> (2.6f, 2.6f).withCentre (c + off));
    }

    void drawCell (juce::Graphics& g, int lane, int k, juce::Rectangle<float> r, bool playing)
    {
        const auto range = StepSeq::laneRange (lane);
        const float v = pattern.at (lane, k);
        const bool inLength = k < pattern.length[(size_t) lane];
        const auto colour = laneColour (lane).withAlpha (inLength ? 1.0f : 0.25f);
        g.setColour (Theme::lift (Theme::well, k % 4 == 0 ? 0.12f : 0.0f));
        g.fillRoundedRectangle (r, 3.0f);
        if (playing)
        {
            g.setColour (Theme::text);
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.5f);
        }
        const auto inner = r.reduced (2.0f);
        g.setColour (colour);
        if (lane == StepSeq::On)
        {
            // Densidad: a step it adds, half lit; one it takes away, only its outline
            const auto box = inner.reduced (inner.getWidth() * 0.12f, inner.getHeight() * 0.18f);
            const bool drawn = v > 0.5f, sounds = inLength ? StepSeq::stepSounds (pattern, k, proc.paramValue (P::ArpDensity) / 100.0f) : drawn;
            if (drawn && ! sounds)
            {
                g.setColour (colour.withMultipliedAlpha (0.55f));
                g.drawRoundedRectangle (box.reduced (0.5f), 3.0f, 1.0f);
            }
            else if (sounds)
            {
                g.setColour (colour.withMultipliedAlpha (drawn ? 1.0f : 0.5f));
                g.fillRoundedRectangle (box, 3.0f);
            }
            return;
        }
        if (range.lo < 0.0f)
        {
            // around zero: up or down
            const float zero = inner.getBottom() - inner.getHeight() * (-range.lo) / (range.hi - range.lo);
            const float y = inner.getBottom() - inner.getHeight() * (v - range.lo) / (range.hi - range.lo);
            g.setColour (Theme::dim.withAlpha (0.4f));
            g.drawHorizontalLine ((int) zero, inner.getX(), inner.getRight());
            g.setColour (colour);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (inner.getX(), std::min (y, zero), inner.getRight(), std::max (y, zero) + 1.0f));
        }
        bool covered = false;           // the number sits on the bar: dark on it, to read on the light colours
        if (range.lo >= 0.0f)
        {
            const float frac = (v - range.lo) / (range.hi - range.lo);
            const float top = inner.getBottom() - std::max (1.0f, inner.getHeight() * frac);
            g.fillRect (inner.withTop (top));
            covered = inLength && top < r.getY() + 12.0f;
        }
        g.setColour (covered ? Theme::well.withAlpha (0.9f) : Theme::text.withAlpha (inLength ? 0.9f : 0.35f));
        g.setFont (Theme::font (10.5f));
        juce::String text;
        switch (lane)
        {
            case StepSeq::Note:     text = v > 0 ? "+" + juce::String ((int) v) : juce::String ((int) v); break;
            case StepSeq::Octave:   text = v > 0 ? "+" + juce::String ((int) v) : juce::String ((int) v); break;
            case StepSeq::Velocity: text = juce::String ((int) v); break;
            case StepSeq::Gate:     text = juce::String (juce::roundToInt (v * 100.0f)); break;
            case StepSeq::Chance:   text = juce::String (juce::roundToInt (v * 100.0f)); break;
            case StepSeq::Ratchet:  text = "x" + juce::String ((int) v); break;
            default: break;
        }
        g.drawText (text, r.withHeight (12.0f).translated (0.0f, 1.0f), juce::Justification::centred);
    }

    void setCell (int lane, int k, int y)
    {
        const auto range = StepSeq::laneRange (lane);
        float v;
        if (lane == StepSeq::On)
            v = paintOn;
        else
        {
            const auto r = cellArea (lane, k).toFloat().reduced (2.0f);
            const float frac = juce::jlimit (0.0f, 1.0f, (r.getBottom() - (float) y) / std::max (1.0f, r.getHeight()));
            v = range.lo + frac * (range.hi - range.lo);
            v = range.whole ? std::round (v) : std::round (v * 100.0f) / 100.0f;
        }
        if (pattern.value[(size_t) lane][(size_t) k] != v)
        {
            pattern.value[(size_t) lane][(size_t) k] = v;
            commit();
        }
    }

    void chooseLength (int lane)
    {
        juce::PopupMenu menu;
        for (int n = 1; n <= StepSeq::maxSteps; ++n)
            menu.addItem (n, juce::String (n) + P::u8 (n == 1 ? " paso" : " pasos"), true, n == pattern.length[(size_t) lane]);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (lengthArea (lane))),
                            [safe = juce::Component::SafePointer<StepGrid> (this), lane] (int n)
                            {
                                if (safe != nullptr && n > 0)
                                {
                                    safe->pattern.length[(size_t) lane] = n;
                                    safe->commit();
                                }
                            });
    }

    void savePattern()
    {
        const auto folder = ReanimaProcessor::patternFolder();
        folder.createDirectory();
        chooser = std::make_unique<juce::FileChooser> (P::u8 ("Guardar el patrón"), folder.getChildFile ("Patron.reanimapat"), "*.reanimapat");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [text = pattern.toString()] (const juce::FileChooser& fc)
                              {
                                  const auto target = fc.getResult();
                                  if (target != juce::File())
                                      if (const auto to = target.withFileExtension ("reanimapat"); ! wholefile::replace (to, text))
                                          sayNotSaved (P::u8 ("Guardar el patrón"), to);
                              });
    }

    void loadPattern()
    {
        const auto folder = ReanimaProcessor::patternFolder();
        folder.createDirectory();
        chooser = std::make_unique<juce::FileChooser> (P::u8 ("Cargar un patrón"), folder, "*.reanimapat");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<StepGrid> (this)] (const juce::FileChooser& fc)
                              {
                                  const auto file = fc.getResult();
                                  if (safe != nullptr && file.existsAsFile())
                                  {
                                      const auto text = file.loadFileAsString().trim();
                                      if (! StepSeq::Pattern::isPattern (text))
                                      {
                                          juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, P::u8 ("Cargar un patrón"),
                                                                                  P::u8 ("«") + file.getFileName() + P::u8 ("» no es un patrón de Reanima, o está dañado. El que había se queda como estaba."));
                                          return;
                                      }
                                      safe->pattern = StepSeq::Pattern::fromString (text);
                                      safe->commit();
                                  }
                              });
    }

    void commit()
    {
        proc.setSeqPattern (pattern);
        shownText = proc.apvts.state.getProperty ("seqPattern").toString();
        repaint();
    }

    void timerCallback() override
    {
        // a project, preset or undo that changed the pattern
        const auto text = proc.apvts.state.getProperty ("seqPattern").toString();
        if (text != shownText)
        {
            shownText = text;
            pattern = StepSeq::Pattern::fromString (text);
            seenLast.clear();
        }
        std::vector<float> now { proc.paramValue (P::ArpMode), proc.paramValue (P::ArpDensity) };       // (as StepFxGrid)
        for (int lane = 0; lane < StepSeq::numLanes; ++lane)
            now.push_back ((float) proc.seqPlayer().shownStep[(size_t) lane].load (std::memory_order_relaxed));
        if (now != seenLast)
        {
            seenLast = std::move (now);
            repaint();
        }
    }
    std::vector<float> seenLast;

    ReanimaProcessor& proc;
    StepSeq::Pattern pattern;
    juce::String shownText;
    int dragLane = -1;
    float paintOn = 1.0f;
    juce::TextButton generateButton, clearButton, saveButton, loadButton;
    std::unique_ptr<MidiDrag> drag;
    std::unique_ptr<juce::FileChooser> chooser;
};
}

void ReanimaEditor::buildArpPage()
{
    auto& st = proc.apvts;
    // the left column (07-12-2026): three blocks, TONALIDAD (where the key comes from, SYNC DAW), DETECCIÓN (what is
    // heard and played, and what CHD makes of it) and CHD (the chords)
    const int keyWidth = 384, keyHeight = 196, chdHeight = 282;
    const int detectHeight = pageHeight - keyHeight - chdHeight - 2 * gap;
    auto& key = addSection (arpPage, "TONALIDAD", { margin, gap, keyWidth, keyHeight }, Theme::violet);
    keyPanel = &key;
    const auto fromLive = [this] { return proc.keySync() && proc.linkHeard(); };
    key.row (46);
    dimUnless (key.add (make<Choice> (st, P::KeySource), 1.4f), [fromLive] { return ! fromLive(); });
    key.add (std::make_unique<KeySyncButton> (proc), 1.0f, 26);
    dimUnless (key.add (make<Toggle> (st, P::LiveTuning), 1.2f, 26), [this] { return proc.keySync(); });
    key.row (46);
    const auto byHand = [this, fromLive] { return (int) proc.paramValue (P::KeySource) == 0 && ! fromLive(); };
    dimUnless (key.add (make<Choice> (st, P::KeyRoot)), byHand);
    dimUnless (key.add (make<Choice> (st, P::KeyScale)), byHand);
    // Ajustar a la escala: dimmed (and idle) with a key taken from the very notes it would move
    key.row (28);
    dimUnless (key.add (make<Toggle> (st, P::KeySnap)), [this, fromLive] { return (int) proc.paramValue (P::KeySource) != 2 || fromLive(); });
    // Ajustar al acorde: the chord sounding in Live, for the notes played straight to the engine
    dimUnless (key.add (make<Toggle> (st, P::ChordSnap)), [this]
    {
        const bool section = proc.paramValue (P::SecChdSeq) > 0.5f;
        return proc.keySync() && ! (section && (proc.paramValue (P::ChdOn) > 0.5f || proc.paramValue (P::ArpOn) > 0.5f));
    });
    key.row (22);
    key.add (std::make_unique<KeySyncStatus> (proc));

    auto& detect = addSection (arpPage, P::u8 ("DETECCIÓN"), { margin, gap + keyHeight + gap, keyWidth, detectHeight }, Theme::violet);
    detectPanel = &detect;
    detect.row (0, 1.0f);
    detect.add (std::make_unique<KeyView> (proc));

    auto& chd = addSection (arpPage, "CHD", { margin, gap + keyHeight + gap + detectHeight + gap, keyWidth, chdHeight }, Theme::violet);
    chdSection = &chd;
    const auto chdOn = [this] { return proc.paramValue (P::ChdOn) > 0.5f; };
    chd.row (46);
    chd.add (make<Toggle> (st, P::ChdOn), 0.7f, 26);
    dimUnless (chd.add (make<Choice> (st, P::ChdMode)), chdOn);
    dimUnless (chd.add (make<Choice> (st, P::ChdButtons)), chdOn);
    dimUnless (chd.add (make<Toggle> (st, P::ChdPerStep), 1.3f, 26), [this, chdOn] { return chdOn() && proc.paramValue (P::ArpOn) > 0.5f; });
    // the eleven buttons, also on the keyboard (Do2 to La#2)
    chd.row (26);
    dimUnless (chd.add (std::make_unique<ChdButtonRow> (proc, true)), chdOn);
    chd.row (26);
    dimUnless (chd.add (std::make_unique<ChdButtonRow> (proc, false)), chdOn);
    chd.row (70);
    dimUnless (chd.add (make<Knob> (st, P::ChdOctave)), chdOn);
    dimUnless (chd.add (make<Knob> (st, P::ChdVoicing)), chdOn);
    dimUnless (chd.add (make<Toggle> (st, P::ChdLead), 1.3f, 26), chdOn);
    dimUnless (chd.add (make<Knob> (st, P::ChdStrum)), chdOn);
    dimUnless (chd.add (make<Knob> (st, P::ChdHumanize)), chdOn);
    chd.row (46);
    dimUnless (chd.add (make<Choice> (st, P::ChdBass)), chdOn);
    dimUnless (chd.add (make<Choice> (st, P::ChdBassOct)), [this, chdOn] { return chdOn() && proc.paramValue (P::ChdBass) > 0.5f; });
    dimUnless (chd.add (make<Choice> (st, P::ChdStrumDir)), [this, chdOn] { return chdOn() && proc.paramValue (P::ChdStrum) > 0.5f; });

    auto& arp = addSection (arpPage, P::u8 ("ARPEGIADOR · SECUENCIADOR"), { margin + keyWidth + gap, gap, pageWidth - keyWidth - gap, pageHeight }, Theme::accent);
    arpSection = &arp;
    arp.addToTitle (std::make_unique<PatternPresetBox> (proc, PatternPresetBox::ArpPresets), 306);
    const auto arpMode = [this] { return proc.paramValue (P::ArpMode) < 0.5f; };
    const auto seqMode = [this] { return proc.paramValue (P::ArpMode) > 0.5f; };
    arp.row (46);
    arp.add (make<Toggle> (st, P::ArpOn), 0.8f, 30);
    arp.add (make<Choice> (st, P::ArpMode), 0.7f);
    dimUnless (arp.add (make<Choice> (st, P::ArpStyle), 1.2f), arpMode);
    dimUnless (arp.add (make<Choice> (st, P::SeqDir), 1.0f), seqMode);
    arp.add (make<Choice> (st, P::ArpRate), 0.8f);
    arp.add (make<Choice> (st, P::ArpSync), 0.8f);
    arp.row (76);
    dimUnless (arp.add (make<Knob> (st, P::ArpOctaves)), arpMode);
    arp.add (make<Knob> (st, P::ArpSwing));
    arp.add (make<Knob> (st, P::ArpGate));
    dimUnless (arp.add (make<Knob> (st, P::ArpBpm)), [this] { return proc.paramValue (P::ArpSync) > 0.5f; });
    arp.add (make<Knob> (st, P::ArpDensity));
    arp.add (make<Toggle> (st, P::ArpLatch), 1.0f, 30);
    dimUnless (arp.add (make<Toggle> (st, P::ArpChords), 1.3f, 30), [this] { return proc.keySync(); });
    arp.row (0, 1.0f);
    arp.add (std::make_unique<StepGrid> (proc));
}

void ReanimaEditor::buildStepFxPage()
{
    auto& st = proc.apvts;
    auto& section = addSection (stepFxPage, "STEP FX", { margin, gap, pageWidth, pageHeight }, Theme::pink);
    stepFxSection = &section;
    section.addToTitle (std::make_unique<PatternPresetBox> (proc, PatternPresetBox::StepFxPresets), 306);
    section.row (46);
    section.add (make<Toggle> (st, P::StepFxOn), 0.8f, 30);
    section.add (make<Choice> (st, P::StepFxStart), 1.0f);
    auto help = make<juce::Label>();
    help->setText (P::u8 ("Tres carriles de pasos que mueven efectos sobre la suma de las voces, después de los FX y antes del MASTER. "
                          "Elige el efecto de cada carril, su ritmo y su longitud, y dibuja los pasos."),
                   juce::dontSendNotification);
    help->setFont (Theme::font (12.0f));
    help->setColour (juce::Label::textColourId, Theme::dim);
    help->setJustificationType (juce::Justification::centredLeft);
    help->setMinimumHorizontalScale (0.7f);
    section.add (std::move (help), 4.0f);
    section.row (0, 1.0f);
    stepFxGrid = &section.add (std::make_unique<StepFxGrid> (proc));
    stepFxGrid->setComponentID ("stepfx-grid");
}

void ReanimaEditor::buildMatrixPage()
{
    constexpr int sideWidth = 250;
    auto& matrix = addSection (matrixPage, P::u8 ("MATRIZ DE MODULACIÓN"), { margin, gap, pageWidth - sideWidth - gap, pageHeight }, Theme::good);
    matrixPanel = &matrix;
    // every source, to drag onto a knob (29-11-2026)
    for (const int first : { 1, 9 })
    {
        matrix.row (26);
        for (int src = first; src < first + 8 && src < P::NumSources; ++src)
            matrix.add (make<ModSourceChip> (src));
        if (first + 8 > P::NumSources)
            for (int k = P::NumSources; k < first + 8; ++k)
                matrix.add (make<juce::Component>());
    }
    matrix.row (16);
    matrix.add (make<MatrixTitles>());

    for (int slot = 0; slot < P::numSlots; ++slot)
    {
        matrix.row();
        auto& row = matrix.add (make<MatrixRow> (proc, slot));
        matrixRows.push_back (&row);
        views.push_back (&row);
        liveViews.push_back ({ &row, &row });
    }

    auto help = make<juce::Label>();
    help->setText (P::u8 ("16 filas: cada una conecta una fuente con un destino. Alcance al 100 %: Tono ±24 st · Tono fino ±100 ct · Volumen ±24 dB · Frecuencia ±60 st · "
                          "Drive ±24 dB · Velocidades y Densidad x16 · el resto, todo su recorrido. Inicio y Spray se suman al valor del mando."),
                   juce::dontSendNotification);
    help->setFont (Theme::font (12.5f));
    help->setColour (juce::Label::textColourId, Theme::dim);
    help->setJustificationType (juce::Justification::centred);
    help->setMinimumHorizontalScale (0.7f);
    matrix.row (24);
    matrix.add (std::move (help));

    // The sidechain as a source of the matrix: how it is heard, and what it gives now.
    auto& st = proc.apvts;
    auto& side = addSection (matrixPage, "SIDECHAIN", { margin + pageWidth - sideWidth, gap, sideWidth, pageHeight }, Theme::pink);
    sidechainPanel = &side;
    side.row (46);
    side.add (make<Choice> (st, P::ScResponse));
    side.row (64);
    views.push_back (&side.add (make<SidechainMeter> (proc)));
    side.row();
    side.add (make<Knob> (st, P::ScSens));
    side.row();
    side.add (make<Knob> (st, P::ScAttack));
    side.add (make<Knob> (st, P::ScRelease));
    auto note = make<juce::Label>();
    note->setText (P::u8 ("Elige la fuente «Sidechain» en una fila. En Live: panel Sidechain del dispositivo. "
                          "La aplicación independiente no tiene entrada lateral."),
                   juce::dontSendNotification);
    note->setFont (Theme::font (12.0f));
    note->setColour (juce::Label::textColourId, Theme::dim);
    note->setJustificationType (juce::Justification::topLeft);
    note->setMinimumHorizontalScale (1.0f);
    side.row (76);
    sidechainNote = &side.add (std::move (note));
}

// Each engine shows its own controls, and the panels share the width by what they hold.
void ReanimaEditor::showEngineControls (int engine)
{
    for (const auto& [control, engines] : engineControls)
        control->setVisible ((engines >> engine) & 1);
    // in the Nueva the panels are on its SONIDO page, laid out by it (16-12-2026)
    if (nuevaShown && nueva != nullptr)
    {
        nueva->layoutSound (engine);
        return;
    }

    // Engine F shares the top with its spectrum panel.
    constexpr int waveformHeight = 372, panelsY = gap + waveformHeight + gap, panelsHeight = pageHeight - waveformHeight - gap;
    const bool drone = engine == P::EngineDrone;
    const int waveformWidth = drone ? 500 : pageWidth;
    waveform.setBounds (margin, gap, waveformWidth, waveformHeight);
    waveform.playheads.setBounds (waveform.getBounds());
    dronePanel->setVisible (drone);
    dronePanel->setBounds (margin + waveformWidth + gap, gap, pageWidth - waveformWidth - gap, waveformHeight);
    dronePanel->resized();

    // Motor, Timbre and Envolvente; Voz takes the rest.
    const std::array<int, 3> widths = engine == P::EngineRebuild  ? std::array<int, 3> { 270, 250, 290 }
                                    : engine >= P::EngineGranular ? std::array<int, 3> { 300, 250, 260 }
                                                                  : std::array<int, 3> { 340, 230, 250 };
    int x = margin;
    int i = 0;
    for (auto* panel : { motorPanel, timbrePanel, ampPanel })
    {
        panel->setBounds (x, panelsY, widths[(size_t) i], panelsHeight);
        panel->resized();
        x += widths[(size_t) i++] + gap;
    }
    voicePanel->setBounds (x, panelsY, margin + pageWidth - x, panelsHeight);
    voicePanel->resized();
}

float ReanimaEditor::screenFitScale() const
{
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (display == nullptr)
        return 1.0f;
    const auto room = display->userBounds;    // in points, after the system scale and the taskbar
    const float fit = std::min ((float) (room.getHeight() - 120) / (float) designHeight(), (float) (room.getWidth() - 60) / (float) canvasW());
    return juce::jlimit (minScale, 1.0f, fit);
}

// The largest size the screen holds whole: a size remembered on a bigger screen (or chosen at 200 %) opens no larger,
// so the corner and the size button are never left outside the screen. What is remembered stays as it was.
float ReanimaEditor::screenMaxScale() const
{
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (display == nullptr)
        return maxScale;
    const auto room = display->userBounds;
    const float fit = std::min ((float) (room.getHeight() - 60) / (float) designHeight(), (float) (room.getWidth() - 20) / (float) canvasW());
    return juce::jlimit (minScale, maxScale, fit);
}

// Altura máxima: as tall as the screen of the window lets it be (under the host's title bar), as wide as that asks.
float ReanimaEditor::fullHeightScale() const
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* display = displays.getDisplayForRect (getScreenBounds());
    if (display == nullptr)
        display = displays.getPrimaryDisplay();
    if (display == nullptr)
        return 1.0f;
    // the host's own window, measured (its title bar and frame as they are on this screen): its inside's pixels
    // against the editor's size give the room in the editor's units
    int insideW = 0, insideH = 0, roomW = 0, roomH = 0;
    if (hookedWindow != nullptr && getWidth() > 0 && getHeight() > 0 && HostWindow::roomFor (hookedWindow, insideW, insideH, roomW, roomH))
    {
        const float perUnitW = (float) insideW / (float) getWidth(), perUnitH = (float) insideH / (float) getHeight();
        return juce::jlimit (minScale, maxScale, std::min ((float) (roomH - 2) / perUnitH / (float) designHeight(), (float) (roomW - 2) / perUnitW / (float) canvasW()));
    }
    const auto room = display->userBounds;
    return juce::jlimit (minScale, maxScale, std::min ((float) (room.getHeight() - 36) / (float) designHeight(), (float) room.getWidth() / (float) canvasW()));
}

void ReanimaEditor::toggleFullHeight()
{
    const float full = fullHeightScale(), now = shownScale > 0.0f ? shownScale : requestedScale;
    if (std::abs (now - full) < 0.01f && scaleBeforeHeight > 0.0f)
        setScale (std::exchange (scaleBeforeHeight, 0.0f), true);
    else
    {
        scaleBeforeHeight = now;
        setScale (full, true);
        // the window's top where the host left it could put its bottom off the screen: moved up once it has its size
        if (hookedWindow != nullptr)
            juce::Timer::callAfterDelay (150, [safe = juce::Component::SafePointer<ReanimaEditor> (this)]
            {
                if (safe != nullptr && safe->hookedWindow != nullptr)
                    HostWindow::keepOnScreen (safe->hookedWindow);
            });
    }
}

// The pages of the tabs switched off, dimmed.
void ReanimaEditor::updateDimmed()
{
    for (auto& d : dimmed)
    {
        d.cover->setBounds (d.page->getLocalBounds());
        d.cover->clear = d.page == &fxPage ? fxPage.masterBounds() : juce::Rectangle<int>();
        // the FX page in the Nueva is dimmed by the Nueva's own cover
        d.cover->setVisible (proc.paramValue (d.param) < 0.5f && ! (nuevaShown && d.page == &fxPage));
    }
}

void ReanimaEditor::DimCover::paint (juce::Graphics& g)
{
    if (! clear.isEmpty())
        g.excludeClipRegion (clear);
    g.fillAll (Theme::bg.withAlpha (0.62f));
}

// Every label's font again at the window's scale (Theme::onScreen keeps text at least 8 px on the screen): its
// design size is kept in the label the first time.
void ReanimaEditor::refreshFonts (juce::Component& c)
{
    for (auto* child : c.getChildren())
    {
        if (auto* l = dynamic_cast<juce::Label*> (child))
        {
            auto& props = l->getProperties();
            if (! props.contains ("designFont"))
                props.set ("designFont", l->getFont().getHeight());
            const float design = (float) props["designFont"];
            l->setFont (l->getFont().withHeight (Theme::onScreen (design)));
            l->setMinimumHorizontalScale (0.75f);
        }
        refreshFonts (*child);
    }
}

// A size the editor asks for itself (opening, the size menu). The host may grant another (its own limits, its
// rounding to the screen's pixels): resized() draws whatever it grants.
void ReanimaEditor::setScale (float scale, bool remember)
{
    scale = juce::jlimit (minScale, maxScale, scale);
    requestedScale = scale;
    scaleSettleTicks = -1;
    setSize (juce::roundToInt ((float) canvasW() * scale), juce::roundToInt ((float) designHeight() * scale));
    if (remember)
        rememberScale (scale);
}

// Written to this computer's settings once per choice (the menu, or the end of a drag), never on each step.
void ReanimaEditor::rememberScale (float scale)
{
    scale = juce::jlimit (minScale, maxScale, scale);
    requestedScale = scale;
    if (std::abs (scale - savedScale) < 0.001f)
        return;
    savedScale = scale;
    settings().setValue ("uiScale", (double) scale);
    settings().saveIfNeeded();
}

// The window's limits and proportion for the design as it is now (with or without CHD's keyboard panel).
void ReanimaEditor::applySizeLimits()
{
    setResizeLimits ((int) ((float) canvasW() * minScale), (int) ((float) designHeight() * minScale),
                     (int) ((float) canvasW() * maxScale), (int) ((float) designHeight() * maxScale));
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) canvasW() / designHeight());
}

// CHD's keyboard panel opened or closed: the window grows or shrinks by its height at the same scale.
void ReanimaEditor::showChdPanel (bool show)
{
    if (show == chdPanelShown)
        return;
    chdPanelShown = show;
    chdPanel->setVisible (show);
    keysButton.setToggleState (show, juce::dontSendNotification);
    applySizeLimits();
    // the same scale both ways (14-12-2026): the user saw a window enlarged past the screen shrink to fit when the
    // keyboard came back, and wants the size they chose kept (only the height changes, by the panel's)
    const float scale = shownScale > 0.0f && std::abs (shownScale - requestedScale) > 0.005f ? shownScale : requestedScale;
    setScale (scale, false);
    resized();
}

void ReanimaEditor::showSizeMenu (juce::Component* target)
{
    juce::PopupMenu menu;
    const float current = shownScale;
    menu.addItem (1, P::u8 ("Ajustar a la pantalla"));
    menu.addItem (2, P::u8 ("Altura máxima (doble clic en la barra de la ventana)"));
    menu.addSeparator();
    const int sizes[] = { 80, 90, 100, 125, 150, 200 };
    for (const int s : sizes)
        menu.addItem (100 + s, juce::String (s) + " %", true, std::abs (current * 100.0f - (float) s) < 0.5f);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [safe = juce::Component::SafePointer<ReanimaEditor> (this)] (int r)
    {
        if (safe == nullptr)
            return;
        if (r == 1)
            safe->setScale (safe->screenFitScale(), true);
        else if (r == 2)
            safe->toggleFullHeight();
        else if (r > 100)
            safe->setScale ((float) (r - 100) / 100.0f, true);
    });
}

void ReanimaEditor::paint (juce::Graphics& g)
{
    // Theme::uiScale is shared by every Reanima window of the process; the controls painted after this (all of them
    // are inside this editor) read the scale of this one.
    if (shownScale > 0.0f)
        Theme::uiScale() = shownScale;
    // what the design does not fill (a window maximised, of another shape) is a panel's colour, not a black band
    g.fillAll (Theme::panel);
    g.setColour (Theme::bg);
    g.fillRect (getLocalArea (&content, content.getLocalBounds()));
}

void ReanimaEditor::resized()
{
    const Diagnostics::Operation operation ("Ajustar el tamaño de la ventana");
    // The whole design fits the size given, whatever its shape: a host that does not keep the proportion (or rounds
    // it to its pixels) gets the design centred, never cut off at the bottom or the right.
    const float scale = std::min ((float) getWidth() / (float) canvasW(), (float) getHeight() / (float) designHeight());
    if (scale <= 0.0f)
        return;
    shownScale = scale;
    Theme::uiScale() = scale;
    if (std::abs (fontScale - scale) > 1.0e-4f)
    {
        fontScale = scale;
        refreshFonts (content);
        if (nueva != nullptr)
            refreshFonts (*nueva);
    }
    const float x = 0.5f * ((float) getWidth() - (float) canvasW() * scale), y = 0.5f * ((float) getHeight() - (float) designHeight() * scale);
    // the interface shown (the Clásica's content or the Nueva) drawn at the window's scale
    auto& root = shownRoot();
    root.setTransform (juce::AffineTransform::scale (scale).translated (std::floor (x), std::floor (y)));
    root.setBounds (0, 0, canvasW(), designHeight());
    if (chdPanel != nullptr)
        chdPanel->setBounds (0, canvasH(), canvasW(), chdPanelHeight);
    if (guide != nullptr)
        guide->setBounds (0, 0, canvasW(), designHeight());
    const auto percent = juce::String (juce::roundToInt (scale * 100.0f)) + " %";
    if (sizeButton != nullptr)
        sizeButton->setButtonText (percent);
    if (nueva != nullptr)
        nueva->setSizeText (percent);

    // A size the editor did not ask for (its corner dragged, the host's window edge): remembered once it stays still.
    scaleSettleTicks = std::abs (scale - requestedScale) > 0.005f ? 15 : -1;

    header.setBounds (0, 0, railX, headerHeight);

    presetBar.setBounds (presetCard.reduced (7, 8));

    auto card = sampleCard.reduced (7, 6);
    loadButton.setBounds (card.removeFromLeft (64));
    card.removeFromLeft (4);
    browseButton.setBounds (card.removeFromLeft (30));
    snapToggle->setBounds (card.removeFromRight (78));
    // (14-12-2026) no «Original» button: its room goes to the sample's name and note
    card.reduce (10, -3);
    sampleLabel.setBounds (card.removeFromTop (card.getHeight() / 2 + 2));
    rootLabel.setBounds (card);

    engineChoice->setBounds (engineCard.withTrimmedLeft (engineLabelWidth).reduced (7, 6));
    tabs.setBounds (0, headerHeight, railX - 4, designH - headerHeight);
    if (browser != nullptr)
        browser->setBounds (overlayArea());
    helpButton.setBounds (railX - 4 - margin - 28, headerHeight + 2, 28, tabDepth - 6);
    logDot.setBounds (helpButton.getRight() - 8, helpButton.getY() - 1, 9, 9);
    keysButton.setBounds (helpButton.getX() - 6 - 32, headerHeight + 2, 32, tabDepth - 6);
    // (13-12-2026) narrower by the keyboard button's room, so A/B stay clear of STEP FX's name
    redoButton.setBounds (keysButton.getX() - 6 - 80, headerHeight + 2, 80, tabDepth - 6);
    undoButton.setBounds (redoButton.getX() - 6 - 84, headerHeight + 2, 84, tabDepth - 6);
    if (calibration != nullptr)
        calibration->setBounds (overlayArea());
}

void ReanimaEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    const Diagnostics::Operation operation ("Actualizar la ventana");
    waveform.sampleChanged();
    editView->sampleChanged();
    updateSampleInfo();
    presetBar.refresh();
    if (nueva != nullptr)
        nueva->refresh();
    droneCurve->repaint();
}

// What LOOP found and how it plays now, for the line under its controls.
juce::String ReanimaEditor::loopText() const
{
    const auto s = proc.getSample();
    if (s == nullptr)
        return {};
    const auto& info = s->loopInfo;
    const int chosen = P::loopBeatChoices[(size_t) juce::jlimit (0, 12, (int) proc.paramValue (P::LoopBeats))];
    const int beats = chosen > 0 ? chosen : info.beats;
    const auto length = [] (int b)
    {
        if (b % 4 == 0)
            return b == 4 ? P::u8 ("1 compás") : juce::String (b / 4) + P::u8 (" compases");
        return b == 1 ? P::u8 ("1 tiempo") : juce::String (b) + P::u8 (" tiempos");
    };
    juce::String text;
    if (beats > 0)
    {
        const double seconds = (info.length > 0 ? info.length : s->length) / s->sampleRate;
        text << P::u8 ("Loop de ") << length (beats) << P::u8 (" a ") << juce::String (beats * 60.0 / seconds, 1) << " BPM";
        if (proc.paramValue (P::LoopBpm) > 0.0f)
            text = P::u8 ("Loop a ") + juce::String (proc.paramValue (P::LoopBpm), 2) + P::u8 (" BPM (BPM original escrito)");
        else if (chosen == 0)
            text << (info.fromName ? P::u8 (" (tempo del nombre)") : P::u8 (" (detectado)"));
    }
    else if (proc.paramValue (P::LoopBpm) > 0.0f)
        text << P::u8 ("Loop a ") << juce::String (proc.paramValue (P::LoopBpm), 2) << P::u8 (" BPM (BPM original escrito)");
    else
        text << P::u8 ("Sin tempo detectado: elige su Duración para que siga el proyecto.");
    const double host = proc.getHostBpm();
    const bool warp = proc.paramValue (P::LoopWarp) > 0.5f, follow = proc.paramValue (P::LoopSync) > 0.5f;
    if ((int) proc.paramValue (P::LoopKind) == P::LoopSlice)
    {
        const auto note = [] (int k) { return SampleAnalysis::midiNoteName ((float) k); };
        const int count = (int) proc.getSlices().size(), wanted = juce::roundToInt (proc.paramValue (P::SliceStart));
        const int first = P::sliceFirstKey ((float) wanted, count), last = std::min (127, first + count - 1);
        text << "\n" << juce::String (count) << (count == 1 ? P::u8 (" trozo") : P::u8 (" trozos")) << P::u8 (", de ") << note (first)
             << P::u8 (" a ") << note (last) << P::u8 (". Cada tecla toca su trozo entero.");
        if (first < wanted)
            text << P::u8 ("\nEmpiezan en ") << note (first) << P::u8 (" (no en ") << note (wanted) << P::u8 (") para que quepan los ")
                 << juce::String (count) << P::u8 (" en el teclado.");
        // The last key received and the slice its voice took (what the engine did, not what the window guesses).
        const int key = proc.engine.lastSliceNote.load (std::memory_order_acquire);
        if (key >= 0)
        {
            const int index = proc.engine.lastSliceIndex.load();
            text << P::u8 ("\nÚltima tecla ") << note (key) << " (MIDI " << key << P::u8 (") → ")
                 << (index >= 0 ? P::u8 ("trozo ") + juce::String (index + 1) : P::u8 ("ninguno (fuera de rango)"));
        }
        return text;
    }
    text << "\n";
    if (! warp)
        text << P::u8 ("Sin Warp: como un sampler clásico, la tecla cambia tono y velocidad.");
    else if (follow && beats > 0 && host > 0.0)
        text << P::u8 ("Suena a ") << juce::String (host, 1) << P::u8 (" BPM, el tempo del proyecto. La tecla cambia sólo el tono.");
    else
        text << P::u8 ("Suena a su tempo. La tecla cambia sólo el tono.");
    if ((int) proc.paramValue (P::LoopAlgo) == P::LoopAuto)
        text << (info.rhythmic ? P::u8 ("\nAuto: Beats (tiene golpes).") : P::u8 ("\nAuto: Complex (sin golpes claros)."));
    return text;
}

// The knobs the matrix moves: their outer ring where the modulation takes them now (the last note's, or the macros
// alone). Only the ones on screen.
void ReanimaEditor::updateModulationRings()
{
    std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
    {
        for (auto* child : c.getChildren())
        {
            if (! child->isVisible())
                continue;
            if (auto* knob = dynamic_cast<Knob*> (child))
            {
                const int id = knob->parameterIndex();
                const int dst = id >= 0 && id < P::Count ? SynthEngine::destOf (id) : P::DstNone;
                const float amount = dst != P::DstNone ? proc.engine.modShown[(size_t) dst].load (std::memory_order_relaxed) : 0.0f;
                if (dst == P::DstNone || std::abs (amount) < 1.0e-5f)
                    knob->setModulation (-1.0f);
                else
                {
                    const float moved = SynthEngine::modulated (id, proc.paramValue (id), amount);
                    knob->setModulation ((float) juce::jlimit (0.0, 1.0, knob->slider.valueToProportionOfLength (moved)));
                }
                continue;
            }
            visit (*child);
        }
    };
    visit (*this);
}

// One frame of the live drawings: the engine's telemetry read once, handed to those on screen. Without a screen's
// frame (some hosts give none to a window behind) the 30 Hz timer stands in.
void ReanimaEditor::liveFrame (bool evenOffScreen)
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastLiveFrame < 15.0 || (! evenOffScreen && ! isShowing()))
        return;
    lastLiveFrame = now;
    const auto& f = liveClock.next (now);
    // only the drawings of the page in front (the others are hidden with their tab)
    const auto onPage = [this] (juce::Component* c)
    {
        for (; c != nullptr && c != this; c = c->getParentComponent())
            if (! c->isVisible())
                return false;
        return c == this;
    };
    for (auto& [component, view] : liveViews)
        if (onPage (component))
            view->live (f);
    if (onPage (&waveform.playheads))
        waveform.playheads.live (f);
}

void ReanimaEditor::dragOperationStarted (const juce::DragAndDropTarget::SourceDetails& d)
{
    ModDrag::dragging = ModDrag::sourceOf (d.description);
    sourceDragged = ModDrag::dragging > 0;
    dragTab = -1;
    if (ModDrag::dragging > 0)
        repaintKnobs();
}

void ReanimaEditor::dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&)
{
    const bool was = ModDrag::dragging > 0;
    sourceDragged = false;
    ModDrag::dragging = -1;
    if (was)
        repaintKnobs();
}

void ReanimaEditor::repaintKnobs()
{
    std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
    {
        for (auto* child : c.getChildren())
        {
            if (auto* k = dynamic_cast<Knob*> (child))
                k->repaint();
            else if (dynamic_cast<ModSourceChip*> (child) != nullptr)
                child->repaint();
            else
                visit (*child);
        }
    };
    visit (*this);
}

void ReanimaEditor::say (juce::Component& near, const juce::String& text)
{
    if (bubble == nullptr)
        bubble = std::make_unique<juce::BubbleMessageComponent> (300);
    // over the interface shown (UI-01, 27-12-2026: it was on the hidden one's page, and nobody ever saw it)
    auto& root = shownRoot();
    if (bubble->getParentComponent() != &root)
        root.addChildComponent (*bubble);
    juce::AttributedString message;
    message.append (text, Theme::font (13.0f), Theme::text);
    bubble->setColour (juce::BubbleComponent::backgroundColourId, Theme::panelTop);
    bubble->setColour (juce::BubbleComponent::outlineColourId, Theme::good);
    bubble->toFront (false);
    bubble->showAt (root.getLocalArea (&near, near.getLocalBounds()), message, 2600, true, false);
}

void ReanimaEditor::connectModulation (juce::Component& knob, int source, int param)
{
    const int dst = SynthEngine::destOf (param);
    int slot = -1;
    const auto result = proc.connectModulation (source, dst, slot);
    const auto names = P::choicesOf (P::M1Src)[source] + P::u8 (" → ") + P::choicesOf (P::M1Dst)[dst];
    if (result == ReanimaProcessor::Connect::Created)
    {
        MatrixRow::flash (slot);
        say (knob, names + P::u8 (": conectado en la fila ") + juce::String (slot + 1) + P::u8 (" al 25 %. Clic derecho en el mando para ajustarlo."));
    }
    else if (result == ReanimaProcessor::Connect::Existed)
    {
        MatrixRow::flash (slot);
        say (knob, names + P::u8 (": ya estaba conectado (fila ") + juce::String (slot + 1) + ").");
    }
    else if (result == ReanimaProcessor::Connect::Full)
        say (knob, P::u8 ("Matriz llena: las 16 filas están ocupadas. Quita una (clic derecho en su fila) para conectar ") + names + ".");
}

void ReanimaEditor::showModulationMenu (juce::Component& knob, int param)
{
    const int dst = SynthEngine::destOf (param);
    juce::PopupMenu menu;
    const auto slots = proc.modulationSlotsFor (dst);
    menu.addSectionHeader (P::u8 ("Modulación de ") + P::choicesOf (P::M1Dst)[dst]);
    for (const int slot : slots)
    {
        const int base = P::slotBase (slot);
        juce::PopupMenu sub;
        addModulationSlotItems (sub, proc, slot);
        const float amount = proc.paramValue (base + 2);
        menu.addSubMenu (P::choicesOf (P::M1Src)[(int) proc.paramValue (base)] + " (" + (amount >= 0.0f ? "+" : "")
                         + juce::String (juce::roundToInt (amount * 100.0f)) + " %, fila " + juce::String (slot + 1) + ")", sub);
    }
    if (slots.empty())
        menu.addItem (P::u8 ("Sin conexiones: arrastra una fuente aquí"), false, false, [] {});
    juce::PopupMenu add;
    for (int src = 1; src < P::NumSources; ++src)
        add.addItem (P::choicesOf (P::M1Src)[src], [this, src, param, safe = juce::Component::SafePointer<juce::Component> (&knob)]
        {
            if (safe != nullptr)
                connectModulation (*safe, src, param);
        });
    menu.addSeparator();
    menu.addSubMenu (P::u8 ("Conectar una fuente"), add);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&knob));
}

void ReanimaEditor::timerCallback()
{
    const Diagnostics::Operation operation ("Dibujar la ventana");
    if (logDot.isVisible() != Diagnostics::unseen())
    {
        logDot.setVisible (Diagnostics::unseen());
        logDot.toFront (false);
    }
    // the meter shown takes the reading (16-12-2026: the Clásica's or the Nueva's)
    if (nuevaShown)
        nueva->outputMeter().update (proc.takeMeterReading());
    else
        meter->update (proc.takeMeterReading());
    if (themeShown != Theme::generation())      // day mode changed in another window: this one's texts and knobs follow (UI-12)
        applyDayMode (Theme::isDayMode());
    updateDimmed();
    // a source held over a tab opens it (0.35 s), so it can be dropped on a knob of another page
    if (ModDrag::dragging > 0 && nuevaShown)       // the Nueva's tabs (16-12-2026)
    {
        const int over = nueva->tabAt (juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt());
        if (over != dragTab)
        {
            dragTab = over;
            dragTabSince = juce::Time::getMillisecondCounterHiRes();
        }
        else if (over >= 0 && over != nueva->currentPage() && juce::Time::getMillisecondCounterHiRes() - dragTabSince > 350.0)
            nueva->setPage (over);
    }
    else if (ModDrag::dragging > 0)
    {
        const auto& bar = tabs.getTabbedButtonBar();
        const auto at = bar.getLocalPoint (nullptr, juce::Desktop::getInstance().getMainMouseSource().getScreenPosition()).roundToInt();
        int over = -1;
        for (int t = 0; t < bar.getNumTabs(); ++t)
            if (auto* b = bar.getTabButton (t); b != nullptr && b->getBounds().contains (at))
                over = t;
        if (over != dragTab)
        {
            dragTab = over;
            dragTabSince = juce::Time::getMillisecondCounterHiRes();
        }
        else if (over >= 0 && over != tabs.getCurrentTabIndex() && juce::Time::getMillisecondCounterHiRes() - dragTabSince > 350.0)
            tabs.setCurrentTabIndex (over);
    }
    updateModulationRings();
    if (nuevaShown)
        nueva->tick();
    else
        presetBar.tick();
    if (juce::Time::getMillisecondCounterHiRes() - lastLiveFrame > 40.0)
        liveFrame();

    // Each engine has its own controls; LOOP has its own instead of the engine's.
    // Trozo ONE SHOT: in LOOP · Slice, ONE SHOT's controls (the slice plays as one), with the switch and arrows.
    const bool looping = (int) proc.paramValue (P::PlayMode) == P::PlayLoop, shot = proc.shotModeOn();
    const int engine = ! looping || shot ? (int) proc.paramValue (P::Engine)
                     : (int) proc.paramValue (P::LoopKind) == P::LoopSlice ? slicePanel : loopPanel;
    if (engine + (looping ? 1000 : 0) != shownEngine)       // (an engine's panel in LOOP is Trozo ONE SHOT's)
    {
        shownEngine = engine + (looping ? 1000 : 0);
        showEngineControls (engine);
        playToggle->button.setButtonText (looping ? "LOOP" : "ONE SHOT");
        engineChoice->setAlpha (looping && ! shot ? 0.38f : 1.0f);
    }
    for (auto* strip : shotStrips)
        if (strip->isVisible())
            strip->update();
    if (looping && loopInfo != nullptr)
    {
        const auto text = loopText();
        if (text != loopInfo->getText())
            loopInfo->setText (text, juce::dontSendNotification);
    }

    for (auto* view : views)
        view->update();
    if (mechAdvice != nullptr)
        mechAdvice->update();

    for (const auto& rule : dimRules)
        rule.control->setAlpha (rule.inUse() ? 1.0f : 0.38f);
    {
        std::vector<Section*> moved;
        for (const auto& rule : showRules)
        {
            const bool show = rule.shown();
            if (rule.control->isVisible() != show)
            {
                rule.control->setVisible (show);
                if (std::find (moved.begin(), moved.end(), rule.panel) == moved.end())
                    moved.push_back (rule.panel);
            }
        }
        for (auto* panel : moved)
            panel->resized();
    }

    // A sample that Tonos cannot lay out cycle by cycle plays it as Textura in A, B and D: the menu says so.
    if (warpChoice != nullptr)
    {
        const auto s = proc.getSample();
        const auto text = s != nullptr && SynthEngine::tonesFallBack (*s, engine) ? P::u8 ("Tonos → Textura") : juce::String ("Tonos");
        auto& box = warpChoice->box;
        if (box.getItemText (P::WarpTones) != text)
        {
            const int chosen = box.getSelectedId();         // (asked for after the change, with Tonos chosen: none. UI-25)
            box.changeItemText (P::WarpTones + 1, text);
            box.setSelectedId (chosen, juce::dontSendNotification);
        }
    }

    waveform.playheads.update();
    waveform.refreshNoteInfo();
    editToolbar->refresh();
    undoButton.setEnabled (proc.canUndo());
    redoButton.setEnabled (proc.canRedo());

    // the host's window around the editor: its title bar's double click gives the full height (HostWindow), checked
    // once a second (the host may make the window after the editor, or move the editor to another)
    if (++hostWindowTicks >= 30)
    {
        hostWindowTicks = 0;
        auto* peer = getPeer();
        void* top = peer != nullptr ? HostWindow::topLevelOf (peer->getNativeHandle()) : nullptr;
        if (top != hookedWindow)
        {
            HostWindow::unhook (std::exchange (hookedWindow, nullptr));
            if (top != nullptr)
                hookedWindow = HostWindow::hook (peer->getNativeHandle(), getWidth(), getHeight(), [safe = juce::Component::SafePointer<ReanimaEditor> (this)]
                {
                    // after the click is over: the size is asked for outside the host window's own message
                    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->toggleFullHeight(); });
                });
        }
    }
    if (scaleSettleTicks > 0 && --scaleSettleTicks == 0)
        rememberScale (shownScale);     // only written down: the window is already this size

    std::array<float, std::size (watched)> values;
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = proc.paramValue (watched[i]);

    if (values != lastWatched)
    {
        waveform.repaint();
        updateSampleInfo();
        lastWatched = values;
    }

    const bool loading = proc.isLoading();
    if (loading != wasLoading)
    {
        wasLoading = loading;
        waveform.setAnalysing (loading);
        updateSampleInfo();
    }

    const auto error = proc.takeLoadError();
    if (error.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Reanima", error);
}

void ReanimaEditor::updateSampleInfo()
{
    const auto s = proc.getSample();
    // 21-12-2026, the user: red while the sample is being analysed, green once it is done (it was blue all along)
    rootLabel.setColour (juce::Label::textColourId, Theme::good);

    if (proc.isLoading())
    {
        sampleLabel.setText (proc.sampleFileName(), juce::dontSendNotification);
        rootLabel.setColour (juce::Label::textColourId, Theme::danger);
        rootLabel.setText (P::u8 ("Analizando…"), juce::dontSendNotification);
        return;
    }

    if (proc.sampleIsMissing())
    {
        sampleLabel.setText (proc.sampleFileName(), juce::dontSendNotification);
        rootLabel.setColour (juce::Label::textColourId, Theme::accent2);
        rootLabel.setText (P::u8 ("No se encuentra el archivo"), juce::dontSendNotification);
        return;
    }

    if (s == nullptr)
    {
        sampleLabel.setText ("Sin sample", juce::dontSendNotification);
        rootLabel.setText ({}, juce::dontSendNotification);
        return;
    }

    sampleLabel.setText (s->name, juce::dontSendNotification);

    if (! s->pitched)
    {
        if (s->nameRoot >= 0 && proc.usesNameRoot())
        {
            static const char* names[] = { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
            juce::String text = P::u8 ("Sin nota clara · por su nombre: ") + P::u8 (names[s->nameRoot]);
            text << (proc.paramValue (P::SnapC) > 0.5f ? juce::String::formatted (" (%+.0f st en Do3)", (double) SynthEngine::snapShift (*s, true, true))
                                                       : P::u8 (" · Do3 lo toca tal cual"));
            rootLabel.setText (text, juce::dontSendNotification);
            return;
        }
        rootLabel.setText (P::u8 ("Sin nota clara · Do3 lo toca tal cual"), juce::dontSendNotification);
        return;
    }

    const int key = s->rootKey();
    const int cents = juce::roundToInt ((s->rootMidi - (float) key) * 100.0f);
    juce::String text = P::u8 ("Nota ") + SampleAnalysis::midiNoteName ((float) key) + " " + (cents >= 0 ? "+" : "") + juce::String (cents) + " ct";

    if (proc.paramValue (P::SnapC) > 0.5f)
        text << P::u8 ("  → ") << SampleAnalysis::midiNoteName ((float) s->nearestC())
             << juce::String::formatted (" (%+.2f st)", (double) SynthEngine::snapShift (*s, true)) << P::u8 (" en Do3");
    else
        text << P::u8 ("  · Do3 lo toca tal cual");

    rootLabel.setText (text, juce::dontSendNotification);
}

void ReanimaEditor::FolderButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    g.setColour (on ? Theme::accent.withAlpha (0.35f) : (over ? Theme::lift (Theme::panelEdge, 0.2f) : Theme::panelEdge));
    g.fillRoundedRectangle (r, 4.0f);
    // a folder
    const auto f = r.reduced (r.getWidth() * 0.22f, r.getHeight() * 0.3f).translated (0.0f, down ? 1.0f : 0.0f);
    juce::Path p;
    p.startNewSubPath (f.getX(), f.getBottom());
    p.lineTo (f.getX(), f.getY());
    p.lineTo (f.getX() + f.getWidth() * 0.4f, f.getY());
    p.lineTo (f.getX() + f.getWidth() * 0.5f, f.getY() + f.getHeight() * 0.18f);
    p.lineTo (f.getRight(), f.getY() + f.getHeight() * 0.18f);
    p.lineTo (f.getRight(), f.getBottom());
    p.closeSubPath();
    g.setColour (on ? Theme::accent : Theme::text);
    g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

bool ReanimaEditor::calibrationShown() const noexcept
{
    return calibration != nullptr && calibration->isVisible();
}

void ReanimaEditor::showHelpMenu (juce::Component& target)
{
    if (guide->isRunning())
    {
        guide->stop();
        return;
    }
    juce::PopupMenu menu;
    menu.addItem (1, "Tour de bienvenida");
    menu.addItem (2, P::u8 ("Guía rápida: tu primer sonido"));
    menu.addSeparator();
    for (int t = 0; t < TabGuides::numPages; ++t)
        menu.addItem (10 + t, P::u8 ("Guía de ") + TabGuides::tabName (t));
    menu.addSeparator();
    // The keyboard's calibration: velocity and pressure fitted to the user's keyboard, for every project.
    menu.addItem (3, P::u8 ("Calibrar teclado MIDI..."), true, calibrationShown());
    // The light interface, for bright rooms (with a tick while it is on).
    menu.addItem (6, P::u8 ("Modo día"), true, Theme::isDayMode());
    menu.addSeparator();
    menu.addItem (4, P::u8 (Diagnostics::unseen() ? "Abrir registro de errores  (hay una incidencia nueva)" : "Abrir registro de errores"));
    menu.addItem (5, P::u8 ("Abrir la carpeta del registro"));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target), [safe = juce::Component::SafePointer<ReanimaEditor> (this)] (int r)
    {
        if (safe == nullptr)
            return;
        if (r == 1) safe->startWelcome();
        else if (r == 2) safe->startQuickGuide();
        else if (r == 4) Diagnostics::openLog();
        else if (r == 5) Diagnostics::openFolder();
        else if (r == 3) safe->showCalibration (! safe->calibrationShown());
        else if (r == 6)
        {
            settings().setValue ("dayMode", ! Theme::isDayMode());
            settings().saveIfNeeded();
            safe->applyDayMode (! Theme::isDayMode());
        }
        else if (r >= 10) safe->startTabGuide (r - 10);
    });
}

// The colours kept by the controls themselves (a label's text, a button's colour...) go to the palette in use, the
// look and feel takes its colours again, and everything is drawn again.
static void recolourTree (juce::Component& c)
{
    auto& props = c.getProperties();
    juce::Array<std::pair<int, juce::Colour>> changed;
    for (int i = 0; i < props.size(); ++i)
    {
        const auto name = props.getName (i).toString();
        if (! name.startsWith ("jcclr_"))
            continue;
        const auto was = juce::Colour ((juce::uint32) (int) props.getValueAt (i));
        const auto now = Theme::live (was);
        if (now != was)
            changed.add ({ name.substring (6).getHexValue32(), now });
    }
    for (const auto& [id, colour] : changed)
        c.setColour (id, colour);
    if (auto* te = dynamic_cast<juce::TextEditor*> (&c))
        te->applyColourToAllText (te->findColour (juce::TextEditor::textColourId));
    for (auto* child : c.getChildren())
        recolourTree (*child);
}

void ReanimaEditor::applyDayMode (bool day)
{
    if (day != Theme::isDayMode())
        Theme::setDayMode (day);
    themeShown = Theme::generation();
    look.applyColours();
    recolourTree (*this);
    sendLookAndFeelChange();
    repaint();
}

void ReanimaEditor::toggleKeysPanel()
{
    showChdPanel (! chdPanelShown);
    settings().setValue ("keysPanel", chdPanelShown);
    settings().saveIfNeeded();
}

std::vector<juce::Component*> ReanimaEditor::editParts() const
{
    return { editView, editToolbar.get(), editExtras[0].get(), editExtras[1].get(), editTrimPanel, editLoopPanel, editPitchPanel };
}

void ReanimaEditor::moveSoundPanels()
{
    const std::vector<juce::Component*> sound { &waveform, &waveform.playheads, dronePanel, motorPanel, timbrePanel, ampPanel, voicePanel };
    auto& page = nueva->pageComponent (NuevaUi::Sonido);
    for (auto* c : sound)
        page.addChildComponent (*c);
    for (auto* c : editParts())
        page.addChildComponent (*c);
    nueva->soundPanelsArrived();
    shownEngine = -1;       // the timer shows the engine's controls and lays the panels out again
}

std::vector<Section*> ReanimaEditor::motionPanels() const
{
    return { filterPanel, env2Panel, lfoPanels[0], lfoPanels[1], lfoPanels[2], macrosPanel, expressionPanel, sidechainPanel };
}

void ReanimaEditor::moveMotionPanels()
{
    auto& page = nueva->pageComponent (NuevaUi::Movimiento);
    for (auto* c : motionPanels())
        page.addAndMakeVisible (*c);
    nueva->motionPanelsArrived();
}

void ReanimaEditor::moveGeneratorPanels()
{
    auto& page = nueva->pageComponent (NuevaUi::Generador);
    for (auto* c : generatorPanels())
        page.addAndMakeVisible (*c);
    nueva->generatorPanelsArrived();
}

void ReanimaEditor::moveFxPanels()
{
    auto* grid = dynamic_cast<StepFxGrid*> (stepFxGrid);
    auto& st = proc.apvts;
    nuevaStepFx = std::make_unique<Section> ("STEP FX", Theme::pink);
    nuevaStepFx->addToTitle (std::make_unique<SectionPower> (st, P::StepFxOn), 20)
        .setComponentID ("p:" + juce::String ((int) P::StepFxOn));
    nuevaStepFx->addToTitle (std::make_unique<PatternPresetBox> (proc, PatternPresetBox::StepFxPresets), 306)
        .setComponentID ("presets:stepfx");             // the guide of FX points at it
    nuevaStepFx->addToTitle (std::make_unique<Choice> (st, P::StepFxStart, false), 150);
    nuevaStepFx->row();
    nuevaStepFxRoom = &nuevaStepFx->add (std::make_unique<juce::Component>());
    auto& page = nueva->pageComponent (NuevaUi::Efectos);
    page.addAndMakeVisible (fxPage);
    fxPage.setInline (true);
    page.addAndMakeVisible (*nuevaStepFx);
    nuevaStepFx->addAndMakeVisible (*grid);
    grid->setCompact (true);
    nueva->fxPanelsArrived();
    updateDimmed();
}

juce::Component& ReanimaEditor::shownRoot() noexcept
{
    if (nuevaShown && nueva != nullptr)
        return *nueva;
    return content;
}

juce::Rectangle<int> ReanimaEditor::overlayArea() const
{
    if (nuevaShown && nueva != nullptr)
        return nueva->pageArea().reduced (8, 4);
    return tabs.getBounds().withTrimmedTop (tabDepth).reduced (margin, 4);
}

// The Nueva (16-12-2026), made when the window opens: the panels built on the hidden pages move into its pages, and
// what floats over the interface (the keyboard panel, the browser, the calibration, the guides) goes on top of it.
void ReanimaEditor::openNueva()
{
    if (nueva != nullptr)
        return;
    nueva = std::make_unique<NuevaUi> (*this, proc);
    addAndMakeVisible (*nueva);
    nueva->sendLookAndFeelChange();
    refreshFonts (*nueva);
    nuevaShown = true;
    content.setVisible (false);
    moveSoundPanels();
    moveMotionPanels();
    moveGeneratorPanels();
    moveFxPanels();
    auto& root = *nueva;
    if (chdPanel != nullptr)
        root.addChildComponent (*chdPanel);
    if (browser != nullptr)
        root.addChildComponent (*browser);
    if (calibration != nullptr)
        root.addChildComponent (*calibration);
    if (guide != nullptr)       // the tours over the interface (above all else)
    {
        root.addChildComponent (*guide);
        guide->setBounds (0, 0, canvasW(), designHeight());
        guide->toFront (false);
    }
}

void ReanimaEditor::showCalibration (bool show)
{
    if (show)
        showBrowser (false);
    if (show && calibration == nullptr)
    {
        calibration = std::make_unique<CalibrationPanel> (proc);
        calibration->onClose = [this] { showCalibration (false); };
        content.addChildComponent (*calibration);
    }
    if (calibration != nullptr)
    {
        if (show && calibration->getParentComponent() != &shownRoot())
            shownRoot().addChildComponent (*calibration);
        calibration->setBounds (overlayArea());
        calibration->setVisible (show);
        if (show)
        {
            calibration->toFront (true);
            calibration->grabKeyboardFocus();
        }
    }
}

void ReanimaEditor::showBrowser (bool show)
{
    if (show && calibration != nullptr && calibration->isVisible())
        showCalibration (false);
    if (show && browser == nullptr)
    {
        browser = std::make_unique<SampleBrowser> (proc);
        browser->onClose = [this] { showBrowser (false); };
        content.addChildComponent (*browser);
        resized();
    }
    browseButton.setToggleState (show, juce::dontSendNotification);
    if (browser != nullptr)
    {
        if (show && browser->getParentComponent() != &shownRoot())      // over the interface shown (16-12-2026)
            shownRoot().addChildComponent (*browser);
        browser->setBounds (overlayArea());
        browser->setVisible (show);
        if (show)
        {
            browser->toFront (true);
            browser->grabKeyboardFocus();
        }
    }
}

void ReanimaEditor::openFileChooser()
{
    chooser = std::make_unique<juce::FileChooser> ("Cargar sample", juce::File(), SampleAnalysis::audioWildcard());
    // The processor outlives the editor: the window may be closed while the dialog is open.
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [p = &proc] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (file.existsAsFile())
                                  p->loadSample (file);
                          });
}

// Files dragged onto any part of the window: from the explorer or Finder, from the browser of Ableton Live
// (its own library, Places and the Splice samples it lists, which are files on disk once downloaded) and from
// the Splice app. The first file it can read loads; the sound is kept inside the project, so it plays even if
// the file is later moved or was a temporary copy.
bool ReanimaEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (SampleAnalysis::isAudioFile (juce::File (f)))
            return true;
    return false;
}

void ReanimaEditor::filesDropped (const juce::StringArray& files, int, int)
{
    waveform.setDropHighlight (false);
    for (const auto& f : files)
    {
        const juce::File file (f);
        if (SampleAnalysis::isAudioFile (file))
        {
            proc.loadSample (file);
            return;
        }
    }
}

void ReanimaEditor::textDropped (const juce::String& text, int, int)
{
    waveform.setDropHighlight (false);
    const auto file = SampleAnalysis::audioFileFromText (text);
    if (file != juce::File())
        proc.loadSample (file);
}
