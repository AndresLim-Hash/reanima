#pragma once

#include "PluginProcessor.h"
#include "Look.h"
#include "WaveformView.h"
#include "FxPage.h"
#include "Displays.h"
#include "EditPage.h"
#include "TabGuides.h"
#include "PresetUsage.h"
#include "SliceShotStrip.h"

// A heart, filled when on: a favourite preset (drawn beside each preset in the list).
void drawHeart (juce::Graphics& g, juce::Rectangle<float> area, bool on, bool over);

// Preset name with the list behind it, previous and next, and saving the current sound.
class PresetBar : public juce::Component
{
public:
    explicit PresetBar (ReanimaProcessor& p);
    ~PresetBar() override;
    void resized() override;
    void refresh();

private:
    void step (int direction);
    void showMenu();
    void askName();
    void apply (const juce::String& presetName);        // a factory or a user preset, by the name shown
    // A user preset: loaded, and if its sample is missing, said so with the ways to find it (06-12-2026).
    void openPreset (const juce::File& file);
    void sampleMissing (const juce::File& preset, const ReanimaProcessor::PresetLoad& found);
    void searchSample (const juce::File& preset, const ReanimaProcessor::PresetLoad& found);
    void chooseSample (const juce::File& preset, const ReanimaProcessor::PresetLoad& found);
    std::unique_ptr<juce::FileChooser> sampleChooser;
    juce::Component::SafePointer<juce::AlertWindow> saveDialog;     // closed with the window
    std::shared_ptr<std::atomic<bool>> searchStop;                  // the search for a preset's sample, on its own thread
    std::unique_ptr<JobPool> searchPool;

public:
    // Favourites and uses: preferences of this computer (not of a project), kept by name (and a user preset by the
    // print of its file too), 20 favourites and 20 more counted at most (PresetUsage).
    static juce::StringArray favourites();
    // False when FAVS is full of presets marked by hand (nothing changes).
    static bool setFavourite (const juce::String& presetName, bool on);
    static void countUse (const juce::String& presetName, const juce::String& print = {});
    static bool autoFavourites();
    void tidyUsage (const juce::Array<juce::File>& presets);
    // A preset chosen counts as used after this long loaded with notes played (tick, from the editor's timer).
    static inline double useSeconds = 20.0;
    void tick();
    static juce::PropertiesFile& settingsFile();
    // The list of presets: FAVS first, then the factory categories, then the user's own.
    juce::PopupMenu buildMenu (const juce::StringArray& favs, const juce::Array<juce::File>& presets);
    // Deleting one of the user's presets: asks first (confirmDelete), then removePreset, which also takes
    // it out of the favourites and of the counted uses. The sound loaded stays as it is.
    void confirmDelete (const juce::File& file);
    static bool removePreset (ReanimaProcessor& p, const juce::File& file);

private:
    ReanimaProcessor& proc;
    juce::TextButton previous { P::u8 ("◀") }, next { P::u8 ("▶") }, name;
    // Saving: a floppy disk (16-12-2026, the user: smaller, its room to the preset's name)
    struct SaveButton : juce::Button
    {
        SaveButton() : juce::Button ("Guardar") {}
        void paintButton (juce::Graphics& g, bool over, bool down) override;
    } save;
    DiceButton dice;
    // 13-12-2026: the general die's risk (Suave, Musical, Salvaje), a menu beside it; kept on this computer.
    juce::TextButton riskButton;
    void showRiskMenu();
    void showRisk();
    juce::String shown;
    struct Pending { juce::String name; double since = 0.0; std::uint32_t noteBefore = 0; bool played = false, counted = false; } pending;
};

// A preset in the list with its own heart: a click on the heart marks or unmarks it as a favourite and
// leaves the list open; a click anywhere else loads the preset.
class PresetItem : public juce::PopupMenu::CustomComponent, public juce::SettableTooltipClient
{
public:
    // onDelete: the preset is one of the user's and can be deleted (a trash can beside the heart).
    PresetItem (juce::String presetName, juce::String shownAs, bool isCurrent, std::function<void()> deleter = {})
        : juce::PopupMenu::CustomComponent (false), preset (std::move (presetName)), label (std::move (shownAs)), current (isCurrent),
          onDelete (std::move (deleter))
    {
        setTitle (label);
        setTooltip (onDelete ? P::u8 ("Corazón: favorito (aparece en ♥ FAVS). Papelera: borra este preset tuyo, tras confirmarlo; "
                                      "los proyectos que lo usan siguen sonando igual.")
                             : P::u8 ("Pulsa el corazón para marcarlo como favorito o quitarlo. Los favoritos aparecen en la categoría ♥ FAVS "
                                      "y se guardan en este ordenador, sea cual sea el proyecto."));
    }

    void getIdealSize (int& w, int& h) override
    {
        w = textLeft + juce::GlyphArrangement::getStringWidthInt (font(), label) + 14 + heartWidth + (onDelete ? trashWidth : 0);
        h = 24;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        const bool lit = isItemHighlighted() && ! overHeart;
        if (lit)
        {
            g.setColour (findColour (juce::PopupMenu::highlightedBackgroundColourId));
            g.fillRect (r);
        }
        if (current)
        {
            g.setColour (Theme::accent);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ textLeft * 0.5f, r.getHeight() * 0.5f }));
        }
        g.setColour (findColour (lit ? juce::PopupMenu::highlightedTextColourId : juce::PopupMenu::textColourId));
        g.setFont (font());
        g.drawFittedText (label, r.withTrimmedLeft (textLeft).withTrimmedRight (heartWidth + (onDelete ? trashWidth : 0) + 6),
                          juce::Justification::centredLeft, 1);
        if (onDelete)
        {
            if (overTrash)
            {
                g.setColour (Theme::well);
                g.fillRoundedRectangle (trashArea().toFloat().reduced (2.0f), 4.0f);
            }
            drawTrash (g, trashArea().toFloat().reduced (8.0f, 5.0f), overTrash ? Theme::danger : Theme::dim);
        }

        const bool on = PresetBar::favourites().contains (preset);
        if (overHeart)
        {
            g.setColour (Theme::well);
            g.fillRoundedRectangle (heartArea().toFloat().reduced (2.0f), 4.0f);
        }
        drawHeart (g, heartArea().toFloat().reduced (6.0f, 5.0f), on, overHeart);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setOverHeart (heartArea().contains (e.getPosition()));
        setOverTrash (onDelete && trashArea().contains (e.getPosition()));
    }
    void mouseExit (const juce::MouseEvent&) override
    {
        setOverHeart (false);
        setOverTrash (false);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition()))
            return;
        if (heartArea().contains (e.getPosition()))
        {
            if (! PresetBar::setFavourite (preset, ! PresetBar::favourites().contains (preset)))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, P::u8 ("♥ FAVS lleno"),
                    P::u8 ("FAVS guarda 20 presets como máximo y los 20 los has marcado tú. Quita un corazón para añadir otro."));
            repaint();
        }
        else if (onDelete && trashArea().contains (e.getPosition()))
        {
            auto deleter = onDelete;            // the menu (and this item) goes away first
            juce::PopupMenu::dismissAllActiveMenus();
            juce::MessageManager::callAsync (deleter);
        }
        else
            triggerMenuItem();
    }
    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::returnKey)
        {
            triggerMenuItem();
            return true;
        }
        return false;
    }

    juce::Rectangle<int> heartArea() const { return getLocalBounds().removeFromRight (heartWidth); }
    juce::Rectangle<int> trashArea() const { return getLocalBounds().withTrimmedRight (heartWidth).removeFromRight (trashWidth); }
    bool canDelete() const noexcept { return (bool) onDelete; }

private:
    static constexpr int textLeft = 22, heartWidth = 30, trashWidth = 28;
    static void drawTrash (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
    {
        const float side = std::min (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (side * 0.8f, side);
        juce::Path p;
        const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
        p.addLineSegment ({ x - w * 0.1f, y + h * 0.2f, x + w * 1.1f, y + h * 0.2f }, 1.0f);       // lid
        p.addLineSegment ({ x + w * 0.35f, y + h * 0.05f, x + w * 0.65f, y + h * 0.05f }, 1.0f);   // handle
        juce::Path can;
        can.startNewSubPath (x + w * 0.08f, y + h * 0.3f);
        can.lineTo (x + w * 0.18f, y + h);
        can.lineTo (x + w * 0.82f, y + h);
        can.lineTo (x + w * 0.92f, y + h * 0.3f);
        g.setColour (colour);
        g.fillPath (p);
        g.strokePath (can, juce::PathStrokeType (1.3f));
        for (const float k : { 0.38f, 0.62f })
            g.drawLine (x + w * k, y + h * 0.42f, x + w * k, y + h * 0.86f, 1.0f);
    }
    void setOverTrash (bool on)
    {
        if (on != overTrash)
        {
            overTrash = on;
            repaint();
        }
    }
    static juce::Font font() { return Theme::font (14.0f); }
    void setOverHeart (bool on)
    {
        if (on != overHeart)
        {
            overHeart = on;
            repaint();
        }
    }

    juce::String preset, label;      // the name the favourites keep, and the one shown
    bool current = false, overHeart = false, overTrash = false;
    std::function<void()> onDelete;
};

// Brand and the cards behind the preset, sample and engine controls.
class HeaderBar : public juce::Component
{
public:
    HeaderBar() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override;
    static void drawBrand (juce::Graphics& g);
};

class ReanimaEditor : public juce::AudioProcessorEditor,
                      public juce::FileDragAndDropTarget,
                      public juce::TextDragAndDropTarget,
                      public juce::DragAndDropContainer,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    // Altura máxima (the double click on the window's title bar, the size menu), and back to the size before
    void toggleFullHeight();

    explicit ReanimaEditor (ReanimaProcessor&);
    ~ReanimaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { waveform.setDropHighlight (true); }
    void fileDragExit (const juce::StringArray&) override { waveform.setDropHighlight (false); }
    void filesDropped (const juce::StringArray& files, int, int) override;
    // Some hosts and browsers hand over a dragged file as its path or a file:// URL in text.
    bool isInterestedInTextDrag (const juce::String& text) override { return SampleAnalysis::audioFileFromText (text) != juce::File(); }
    void textDragEnter (const juce::String&, int, int) override { waveform.setDropHighlight (true); }
    void textDragExit (const juce::String&) override { waveform.setDropHighlight (false); }
    void textDropped (const juce::String& text, int, int) override;

    // The matrix by dragging (29-11-2026): while a source is dragged the knobs it can move are outlined, and holding it
    // over a tab opens that tab.
    void dragOperationStarted (const juce::DragAndDropTarget::SourceDetails& d) override;
    void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails& d) override;
    void connectModulation (juce::Component& knob, int source, int param);
    void showModulationMenu (juce::Component& knob, int param);

    static constexpr int designW = 1180, designH = 760;
    // CHD's keyboard panel under everything, opened by the switch of the tab CHD · ARP · SEQ (09-12-2026): the design grows by its height, so the window
    // grows downward and nothing above it moves or shrinks.
    int designHeight() const noexcept { return canvasH() + (chdPanelShown ? chdPanelHeight : 0); }
    // 16-12-2026: the interface is the Nueva (NuevaUi, nuevaW x nuevaH), the only one since the Clásica was removed (the
    // user's choice, 16-12-2026). The panels are still built by the editor (on pages that are never shown) and moved
    // into the Nueva's pages when the window opens. The window is the Nueva's design at the scale chosen.
    static constexpr int nuevaW = 1280, nuevaH = 800;
    int canvasW() const noexcept { return nueva != nullptr ? nuevaW : designW; }
    int canvasH() const noexcept { return nueva != nullptr ? nuevaH : designH; }
    bool nuevaOpen() const noexcept { return nuevaShown; }
    class NuevaUi* nuevaUi() const noexcept { return nueva.get(); }
    static constexpr int chdPanelHeight = 132;
    // a click on a tab closes the browser (11-12-2026)
    struct TabClick : public juce::MouseListener
    {
        std::function<void()> clicked;
        void mouseDown (const juce::MouseEvent&) override { if (clicked != nullptr) clicked(); }
    } tabClick;
    class ChdKeysPanel* chdKeysPanel() const noexcept { return chdPanel.get(); }
    bool chdPanelOpen() const noexcept { return chdPanelShown; }
    void showChdPanel (bool show);         // the keyboard button in the header opens and closes it

    // The guides (all from the "?" menu): the welcome tour, the quick one and the one of each page (TabGuides).
    void startQuickGuide();
    // The welcome tour, shown by itself the first time a new instance's window opens; closing it marks the
    // instance (ReanimaProcessor::welcomeShown). "No volver a mostrar" is this computer's choice: no new instance
    // opens it either; the ? button always can. Tools that open editors can turn it off.
    void startWelcome();
    static inline bool offerWelcome = true;
    static bool welcomeNever();
    static void setWelcomeNever (bool never);
    void startTabGuide (int page);         // TabGuides::Page
    GuideOverlay& getGuide() noexcept { return *guide; }
    void showCalibration (bool show);
    bool calibrationShown() const noexcept;

private:
    friend class NuevaUi;
    std::unique_ptr<class NuevaUi> nueva;
    bool nuevaShown = false;
    void openNueva();
    juce::Component& shownRoot() noexcept;              // the Nueva (content before it is made)
    juce::Rectangle<int> overlayArea() const;          // where the browser and the calibration sit in the one shown
    void toggleKeysPanel();
    // The panels built on the hidden pages, moved into the Nueva's (16-12-2026; the same panels, so the same logic).
    // SAMPLE's and EDICIÓN's on its SONIDO page:
    void moveSoundPanels();
    std::vector<juce::Component*> editParts() const;
    Section *editTrimPanel = nullptr, *editLoopPanel = nullptr, *editPitchPanel = nullptr;
    // FILTRO · MOD's and MATRIZ's on its MOVIMIENTO page: the panels moved, and MATRIZ's rows moved into the Nueva's
    // own list.
    void moveMotionPanels();
    std::vector<Section*> motionPanels() const;
    Section *filterPanel = nullptr, *env2Panel = nullptr, *macrosPanel = nullptr, *expressionPanel = nullptr,
            *matrixPanel = nullptr, *sidechainPanel = nullptr;
    std::array<Section*, 3> lfoPanels {};
    std::vector<class MatrixRow*> matrixRows;
    juce::Label* sidechainNote = nullptr;
    // CHD · ARP · SEQ's on its GENERADOR page
    void moveGeneratorPanels();
    std::vector<Section*> generatorPanels() const { return { keyPanel, detectPanel, chdSection, arpSection }; }
    Section *keyPanel = nullptr, *detectPanel = nullptr, *chdSection = nullptr, *arpSection = nullptr;
    // FX's and STEP FX's on its FX page: the FX page itself, in line, and STEP FX's lanes in a panel of the Nueva's
    // (its switch, Inicio and patterns in the title), the XY pad beside them.
    void moveFxPanels();
    // A guide's step: the page and what is open on it (TabGuides' views: Editar, an LFO, SIDECHAIN, MASTER).
    void showGuideStep (const GuideOverlay::Step& step);
    juce::Component* stepFxGrid = nullptr;
    Section* stepFxSection = nullptr;
    std::unique_ptr<Section> nuevaStepFx;
    juce::Component* nuevaStepFxRoom = nullptr;
    void showHelpMenu (juce::Component& target);
    // The day mode (20-12-2026): the light palette, for bright rooms. Kept on this computer for every project.
    void applyDayMode (bool day);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void updateModulationRings();
    void repaintKnobs();
    int dragTab = -1;
    double dragTabSince = 0.0;
    std::unique_ptr<juce::BubbleMessageComponent> bubble;
    bool sourceDragged = false;             // a source of the matrix, dragged from this window
    int themeShown = -1;                    // the palette this window is drawn with
    void say (juce::Component& near, const juce::String& text);
    void updateSampleInfo();
    void buildPages();
    void buildSamplePage();
    void buildEditPage();
    void buildFilterPage();
    void buildMatrixPage();
    void showEngineControls (int engine);
    void buildGuide();
    void openFileChooser();
    void setScale (float scale, bool remember);
    void showSizeMenu() { showSizeMenu (sizeButton); }
    void showSizeMenu (juce::Component* target);
    float screenFitScale() const;

    template <typename C, typename... Args>
    std::unique_ptr<C> make (Args&&... args) { return std::make_unique<C> (std::forward<Args> (args)...); }

    Section& addSection (juce::Component& page, juce::String title, juce::Rectangle<int> bounds, juce::Colour c = Theme::accent);

    // A control that only matters while its condition holds is dimmed the rest of the time.
    template <typename Condition>
    void dimUnless (juce::Component& control, Condition condition) { dimRules.push_back ({ &control, condition }); }

    // A control that only exists in one mode of its panel (the filter's Armónico) is shown only then, and the panel
    // lays its row out again.
    template <typename Condition>
    juce::Component& showOnly (Section& panel, juce::Component& control, Condition condition)
    {
        showRules.push_back ({ &panel, &control, condition });
        return control;
    }
    struct ShowRule { Section* panel; juce::Component* control; std::function<bool()> shown; };
    std::vector<ShowRule> showRules;

    // The parameters the waveform draws; it repaints when one of them changes.
    static constexpr int watched[] = { P::AmpA, P::AmpCurve, P::AmpD, P::AmpS, P::AmpFade, P::AmpR, P::Engine,
                                       P::SustainMode, P::SustainType, P::TransientMs, P::SnapC, P::StartPos,
                                       P::GrainPos, P::GrainMs, P::Spray, P::EnvMode, P::DroneStretch, P::DroneFreeze,
                                       P::DroneSize, P::PlayMode, P::LoopKind, P::LoopBeats, P::LoopBpm, P::SliceBy,
                                       P::SliceDivision, P::SliceSensitivity, P::SliceStart, P::LoopHitEnv, P::LoopWinLen, P::LoopWinPos };

    ReanimaProcessor& proc;
    ReanimaLook look;
    juce::TooltipWindow tooltips { this, 500 };

    juce::Component content;
    HeaderBar header;
    juce::Label sampleLabel, rootLabel;
    PresetBar presetBar;
    juce::TextButton loadButton;
    // The sample browser (Splice's folders among them), over the tabs while it is open.
    struct FolderButton : juce::Button
    {
        FolderButton() : juce::Button ("explorar") { setClickingTogglesState (true); }
        void paintButton (juce::Graphics& g, bool over, bool down) override;
    } browseButton;
    std::unique_ptr<class SampleBrowser> browser;
    // What a switched-off tab's page is seen through: dark, its controls still work (11-12-2026).
    struct DimCover : public juce::Component
    {
        DimCover() { setInterceptsMouseClicks (false, false); setAlwaysOnTop (true); }
        juce::Rectangle<int> clear;         // left as it is (FX: MASTER, which the switch does not turn off)
        void paint (juce::Graphics& g) override;
    };
    struct Dimmed { juce::Component* page; int param; std::unique_ptr<DimCover> cover; };
    std::vector<Dimmed> dimmed;
    void updateDimmed();
    void showBrowser (bool show);
    // The calibration of the MIDI keyboard (29-11-2026), over the tabs while it is open. Opened from the ? menu
    // (30-11-2026: its icon on the tab row sat against FX's guide; the user chose the menu).
    std::unique_ptr<class CalibrationPanel> calibration;
    std::unique_ptr<Toggle> snapToggle;
    std::unique_ptr<Choice> engineChoice;
    OutputMeter* meter = nullptr;
    juce::TextButton* sizeButton = nullptr;
    float scaleBeforeHeight = 0.0f;
    void* hookedWindow = nullptr;                   // the host's window whose title bar gives the full height
    int hostWindowTicks = 29;
    float fullHeightScale() const;
    juce::TextButton undoButton { "Deshacer" }, redoButton { "Rehacer" }, helpButton { "?" };
    // The keyboard under the window: opened and closed by this button only (13-12-2026, the user: the sampler's keyboard
    // always there unless switched off here; before, the switch of CHD · ARP · SEQ opened and closed it). A drawn keyboard.
    struct KeysButton : public juce::Button
    {
        KeysButton() : juce::Button ("Teclado") { setClickingTogglesState (false); }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool on = getToggleState();
            g.setColour (on ? Theme::accent.withAlpha (down ? 0.45f : 0.3f) : Theme::well);
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (over || on ? Theme::accent : Theme::panelEdge);
            g.drawRoundedRectangle (r, 4.0f, 1.0f);
            // five white keys and three black ones
            const auto k = r.withSizeKeepingCentre (std::min (r.getWidth() - 8.0f, 18.0f), std::min (r.getHeight() - 8.0f, 12.0f));
            const float w = k.getWidth() / 5.0f;
            g.setColour (on ? Theme::text : Theme::dim);
            for (int i = 0; i < 5; ++i)
                g.drawRect (juce::Rectangle<float> (k.getX() + i * w, k.getY(), w, k.getHeight()), 0.9f);
            for (const int i : { 1, 2, 4 })
                g.fillRect (juce::Rectangle<float> (k.getX() + i * w - w * 0.3f, k.getY(), w * 0.6f, k.getHeight() * 0.6f));
        }
    };
    KeysButton keysButton;
    // A dot on "?": the error log has something serious nobody has read yet.
    struct Dot : public juce::Component
    {
        Dot() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            g.setColour (juce::Colour (0xffff5a4a));
            g.fillEllipse (getLocalBounds().toFloat().reduced (1.0f));
        }
    } logDot;
    juce::TextButton* listenButton = nullptr;     // TIMBRE: hear everything, the note alone or Mecanismo alone
    std::unique_ptr<GuideOverlay> guide;
    TabGuides::Targets guideTargets;
    // The window's size. Resizing only changes how the one design (designW x designH) is drawn: a transform on
    // `content`, the label fonts kept at 8 px on the screen (refreshFonts), nothing rebuilt, nothing sent to the
    // processor. The size chosen is written once the window has stayed still (scaleSettleTicks), never per step.
    float savedScale = 0.0f;            // what this computer remembers (0: never chosen)
    float shownScale = 0.0f;            // what the window draws at now
    float fontScale = 0.0f;             // what the label fonts were last fitted to
    float requestedScale = 0.0f;        // the last size this editor asked for itself (menu, opening)
    int scaleSettleTicks = -1;          // counts down after a drag-resize, then the size is remembered
    void rememberScale (float scale);
    float screenMaxScale() const;
    void applySizeLimits();
    std::unique_ptr<class ChdKeysPanel> chdPanel;
    bool chdPanelShown = false;

    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    juce::Component samplePage, editPage, filterPage, matrixPage, arpPage, stepFxPage;
    void buildArpPage();
    void buildStepFxPage();
    EditView* editView = nullptr;
    std::unique_ptr<EditView> editViewOwner;
    std::unique_ptr<EditToolbar> editToolbar;
    FxPage fxPage;
    WaveformView waveform;
    std::vector<std::unique_ptr<Section>> sections;
    Section *motorPanel = nullptr, *timbrePanel = nullptr, *ampPanel = nullptr, *voicePanel = nullptr, *dronePanel = nullptr;
    DroneCurveView* droneCurve = nullptr;
    MechanismAdvice* mechAdvice = nullptr;
    Choice* warpChoice = nullptr;       // Warp of engines A to E: its Tonos says when the sample plays it as Textura
    Toggle* playToggle = nullptr;       // ONE SHOT / LOOP, in the title of MOTOR
    juce::Label* loopInfo = nullptr;    // what LOOP found and how it plays
    static constexpr int loopPanel = 6; // the controls MOTOR shows in LOOP, as if it were a seventh engine
    static constexpr int slicePanel = 7; // ... and in LOOP with Slice
    std::vector<std::unique_ptr<juce::Component>> editExtras;      // EDICIÓN: the order of the slices, the exports
    juce::String loopText() const;
    static void refreshFonts (juce::Component& c);
    std::vector<std::pair<juce::Component*, int>> engineControls;
    std::vector<SliceShotStrip*> shotStrips;      // Trozo ONE SHOT's switch and arrows: in Slice's panel, and in ONE SHOT's   // a control and the engines it belongs to, as bits
    std::vector<ParamView*> views;
    // The live drawings (LiveView): each with its component, to skip those not on screen.
    std::vector<std::pair<juce::Component*, LiveView*>> liveViews;
    LiveClock liveClock { proc.engine };
    std::unique_ptr<juce::VBlankAttachment> frames;
    double lastLiveFrame = 0.0;
    void liveFrame (bool evenOffScreen = false);

public:
    // For the tests: one frame of the live drawings now (also off screen).
    void runLiveFrame() { lastLiveFrame = 0.0; liveFrame (true); }

private:

    struct DimRule { juce::Component* control; std::function<bool()> inUse; };
    std::vector<DimRule> dimRules;

    std::unique_ptr<juce::FileChooser> chooser;
    bool wasLoading = false;
    int shownEngine = -1;
    std::array<float, std::size (watched)> lastWatched {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReanimaEditor)
};
