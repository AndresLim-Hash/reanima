#pragma once
#include "Guide.h"

#include "PluginEditor.h"

// The Nueva (16-12-2026): Reanima's interface (docs/interfaz_2026-12-16; the only one since the Clásica was removed
// the same day). The panels are built by the editor and moved into its pages: a header with the preset, the sample, the key and the engine;
// four tabs in the order of the signal (SONIDO, MOVIMIENTO, GENERADOR, FX), each with its colour, its switch and a line
// saying what is on; SALIDA with MASTER's summary and MASTER's whole panel over the page.
class NuevaUi : public juce::Component
{
public:
    static constexpr int W = ReanimaEditor::nuevaW, H = ReanimaEditor::nuevaH;
    enum PageIndex { Sonido, Movimiento, Generador, Efectos, numPages };

    NuevaUi (ReanimaEditor& editor, ReanimaProcessor& p);
    ~NuevaUi() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    void tick();                        // the editor's timer (30 a second), while the Nueva is shown
    void refresh();                     // a preset, a sample or an undo arrived
    void setSizeText (const juce::String& text);
    OutputMeter& outputMeter() noexcept { return *meter; }

    juce::Rectangle<int> pageArea() const noexcept { return { 0, pageY, railX - 4, H - pageY }; }
    int currentPage() const noexcept { return page; }
    void setPage (int index);
    juce::Component& pageComponent (int index);
    int tabAt (juce::Point<int> screen) const;          // the tab under a point of the screen, or -1
    void showMaster (bool show);
    bool masterOpen() const noexcept;
    juce::String tabSummary (int index) const;          // the line under each tab (also for the tests)

    // SONIDO (P2): the SAMPLE and EDICIÓN panels, moved here by the editor. The wave
    // on top (about half the height) with the panels under it; Editar turns the wave into the editor, and the panels
    // under it into RECORTE Y NIVEL, BUCLE and ENVOLVENTE DE PITCH (ENVOLVENTE stays).
    void soundPanelsArrived();
    void layoutSound (int engine);
    bool editing() const noexcept { return editButton.getToggleState(); }
    void setEditing (bool on);

    // MOVIMIENTO (P3): FILTRO · MOD's panels and SIDECHAIN moved here; MATRIZ is the Nueva's own, a list of the rows in use
    // and one free (MATRIZ's 16 rows, moved into it), every source to drag above it.
    void motionPanelsArrived();
    void layoutMotion();
    int matrixRowsShown() const noexcept { return rowsShown; }
    class MatrixList;
    // 16-12-2026, MOVIMIENTO with more room: the three LFOs in one block with tabs 1 · 2 · 3 (one shown), and SIDECHAIN in a
    // small window opened by ⚙ beside its source in MATRIZ (Esc or a click outside closes it).
    void showLfo (int index);
    int lfoShown() const noexcept { return lfoIndex; }
    void showSidechain (bool show);
    bool sidechainOpen() const noexcept;
    class LfoTabs;

    // GENERADOR (P4): CHD · ARP · SEQ's panels moved here, with more room for CHD. Their logic is the same.
    void generatorPanelsArrived();
    void layoutGenerator();

    // FX (P5): the FX page in line (MAIN · BUS 1 · BUS 2, the editor in its slot) and STEP FX under it.
    void fxPanelsArrived();
    void layoutFx();

    // The tours, in the Nueva's coordinates: the welcome tour (where everything is, page by page) and the quick guide
    // (the first sound, by doing). The guides of the pages are TabGuides'.
    std::vector<GuideOverlay::Step> tourSteps();
    std::vector<GuideOverlay::Step> quickSteps();
    static juce::Rectangle<int> card (const juce::String& name);       // "preset", "sample", "key", "engine"
    bool shown (juce::Component* c) const;

    class Tab;
    class Page;
    class KeyChip;
    class EngineChip;
    class AutoEngine;
    class MasterSummary;

private:
    static constexpr int headerH = 56, tabsY = 58, tabsH = 40, pageY = 100, railX = 1184, railW = 90;

    juce::String valueText (int index) const;
    void syncLabel (juce::Label& to, const juce::Label& from);
    void updateSummaries();

    ReanimaEditor& ed;
    ReanimaProcessor& proc;

    PresetBar presetBar;
    juce::TextButton loadButton { "Cargar" };
    ReanimaEditor::FolderButton browseButton;
    // «Clip de Live» (28-12-2026): there only while a MASTER LINK of the Live Set is heard; in two lines, to leave room to the name
    struct ClipButton : public juce::TextButton
    {
        ClipButton() : juce::TextButton ("Clip de Live") {}
        void paintButton (juce::Graphics&, bool over, bool down) override;
    } clipButton;
    void updateLiveClip();
    void loadLiveClip();
    juce::Label sampleName, sampleNote;
    std::unique_ptr<Toggle> snapToggle;
    std::unique_ptr<KeyChip> keyChip;
    std::unique_ptr<Choice> engineChoice;
    std::unique_ptr<EngineChip> engineChip;         // «Sugerido: C» (23-12-2026)
    std::unique_ptr<AutoEngine> autoEngine;

    std::array<std::unique_ptr<Tab>, numPages> tabs;
    std::array<std::unique_ptr<Page>, numPages> pages;
    int page = Sonido;

    juce::TextButton undoButton { P::u8 ("Deshacer") }, redoButton { P::u8 ("Rehacer") }, helpButton { "?" };
    ReanimaEditor::KeysButton keysButton;
    ReanimaEditor::Dot logDot;

    std::unique_ptr<Section> rail;
    OutputMeter* meter = nullptr;
    MasterSummary* summary = nullptr;
    juce::TextButton* sizeButton = nullptr;

    struct Backdrop : public juce::Component
    {
        std::function<void()> clicked;
        juce::Colour shade { 0x8c05060a };
        void paint (juce::Graphics& g) override { g.fillAll (shade); }
        void mouseDown (const juce::MouseEvent&) override { if (clicked != nullptr) clicked(); }
    } backdrop;
    std::unique_ptr<MasterPanel> master;
    int ticks = 0;
    // 21-12-2026, the user: each engine in the header in its own colour of the palette
    int engineShown = -1, engineThemeGeneration = -1;
    juce::Colour engineColour;
    void colourEngine();
    juce::TextButton editButton { "Editar" };
    int soundEngine = 0;
    std::unique_ptr<Section> matrix;
    juce::Viewport* matrixView = nullptr;
    std::unique_ptr<MatrixList> matrixList;
    juce::Label* matrixCount = nullptr;
    int rowsShown = 0;
    void updateMatrixList();
    std::unique_ptr<LfoTabs> lfoTabs;
    int lfoIndex = 0;
    juce::Button* sidechainButton = nullptr;
    Backdrop sideBackdrop;
    bool filterReordered = false;
    int filterKeyItem = -1, filterEnvItem = -1;        // FILTRO's Keytrack and Env 2 →, swapped while here
};
