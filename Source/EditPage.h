#pragma once

#include "WavePeaks.h"
#include "Displays.h"

// The sample as a whole, for editing. Dragging over the waveform selects a part to cut, copy,
// silence or process; a click places the point where Pegar inserts. The lines (start, end,
// fades, loop) can be dragged; the wheel zooms around the mouse and Mayús + arrastrar scrolls.
class EditView : public ParamView
{
public:
    explicit EditView (ReanimaProcessor& p);

    void sampleChanged();
    void paint (juce::Graphics& g) override;
    void resized() override { overview.clear(); }
    juce::String getTooltip() override;

    void mouseMove (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent&) override { setHover (None); }
    bool keyPressed (const juce::KeyPress& key) override;

    // Editing, on the selection (or at the insertion point for Pegar).
    bool hasSelection() const noexcept { return sample != nullptr && selectionEnd > selectionStart; }
    void runEdit (ReanimaProcessor::Edit what, float amount = 0.0f);
    void copy();
    void selectAll();
    bool snapsToZero = true;

    // Imán: the edges (selection, lines) go to the grid while dragging; Alt lets them free. The grid is the
    // sample's beats (a loop's own, or the host's tempo from the file's start), or seconds without a tempo.
    // Saved with the project (a view setting).
    bool snapsToGrid() const;
    void setSnapsToGrid (bool on);
    // Resolution: 0 Auto (as fine as the zoom leaves room for), else one of gridChoices() (in beats).
    int gridChoice() const;
    void setGridChoice (int choice);
    struct GridChoice { const char* name; double beats; };
    static const std::vector<GridChoice>& gridChoices();
    // The grid now: its step (in samples, > 0), where it starts, whether it counts beats, a name ("1/16", "10 ms").
    struct Grid { double step = 0.0, origin = 0.0, beat = 0.0; bool musical = false; juce::String name; };
    Grid grid() const;
    // A position (fraction of the file) put on the nearest grid line (exactly on a sample).
    double snapped (double fraction) const;
    // For the tests: the view's zoom and its width as the grid sees them.
    void setViewForTests (double firstFraction, double shownFraction) { first = firstFraction; shown = shownFraction; }
    double selectionStartForTests() const { return selectionStart; }
    double selectionEndForTests() const { return selectionEnd; }
    // INICIO (true) or FINAL dragged to a fraction of the file, as the mouse does (Alt: `free`).
    void dragEdgeForTests (bool start, double fraction, bool free = false, int steps = 1)
    {
        const int m = start ? Start : End;
        gesture (m, true);
        const auto w = loopWindowNow();
        dragOtherEdge = mode() == ModeLoop ? (start ? (double) w.start + w.length : (double) w.start) : -1.0;
        const double from = markerFraction (m);
        freeDrag = free;
        for (int k = 1; k <= steps; ++k)      // as the mouse goes: a step at a time
            setFraction (m, from + (fraction - from) * k / steps);
        dragOtherEdge = -1.0;
        gesture (m, false);
    }
    std::function<void()> onMagnetChanged;      // the toolbar's button follows the G key

private:
    enum Marker { None = -1, Start, End, LoopStart, LoopEnd, FadeInEnd, FadeOutStart, Pan, Select, SelStart, SelEnd, Hit, NumMarkers };
    // LOOP: the cuts along the bottom of the waveform (the strip), as in SAMPLE: a click turns one off or on, a
    // double click in the strip adds one.
    juce::Rectangle<float> hitStrip() const;
    int hitAt (juce::Point<float> p, bool& isCut) const;
    int hoverHit = -1;
    bool hoverHitIsCut = false;
    double beatSamples() const;         // samples per beat, 0 without a tempo
    double place (double fraction, const juce::MouseEvent& e) const;    // snapped unless Alt (or the magnet is off)

    juce::Rectangle<float> area() const;
    // The tab of INICIO or FINAL (mid-height, on the inside of the region): drawn there, and taken there too.
    juce::Rectangle<float> labelRect (int m) const;
    float xFor (double fraction) const;
    double fractionFor (float x) const;
    double markerFraction (int m) const;
    int markerAt (const juce::MouseEvent& e) const;
    void setHover (int m);
    void setFraction (int m, double fraction);
    void setValue (int index, float value);

    // What the lines mean now (30-11-2026). Classic: INICIO, FINAL, fades and BUCLE of a note. LOOP Normal: INICIO and
    // FINAL are the Ventana (the part of the loop that plays, in its lengths), the handle before FINAL its Cruce.
    // SLICE: none of them is used (each note plays its cut): drawn faint and not taken.
    enum Mode { ModeClassic, ModeLoop, ModeSlice };
    int mode() const;
    bool edgesUnused() const;           // engines E and F outside LOOP: they read from Posición, not from these lines
    SynthEngine::LoopWindow loopWindowNow() const;
    ParamSnapshot loopParams() const;
    double loopSeamSamples (bool effective) const;
    void setWindowEdge (bool startEdge, double fraction, bool free);
    void gesture (int m, bool starting);
    std::vector<int> tied;              // lines on the same spot as the one taken: the first move picks among them
    bool freeDrag = false;
    double dragOtherEdge = -1.0;        // LOOP: the Ventana's other end when the drag began (samples): it stays put all along
    void buildOverview();
    double zeroCrossingNear (double fraction) const;

    std::shared_ptr<const SampleData> sample;
    std::vector<std::pair<float, float>> overview;
    WavePeaks extremes;
    std::vector<int> held;                  // the parameters with a gesture of this view open
    double overviewFirst = -1.0, overviewShown = -1.0;
    float peak = 1.0f;
    double first = 0.0, shown = 1.0;        // the visible part of the file, as fractions
    double panFrom = 0.0;
    int hover = None, dragging = None;

    double selectionStart = 0.0, selectionEnd = 0.0, anchor = 0.0, insertAt = -1.0;     // fractions
};

// The edit commands, over the waveform of EDICIÓN.
class EditToolbar : public juce::Component
{
public:
    EditToolbar (ReanimaProcessor& p, EditView& view);
    void resized() override;
    void refresh();

private:
    juce::TextButton& add (const juce::String& text, const char* tip, std::function<void()> action, float weight = 1.0f);

    ReanimaProcessor& proc;
    EditView& view;
    std::vector<std::pair<std::unique_ptr<juce::TextButton>, float>> buttons;
    juce::TextButton *trim = nullptr, *remove = nullptr, *silence = nullptr, *copyButton = nullptr, *cut = nullptr, *paste = nullptr,
                     *reverse = nullptr, *fadeIn = nullptr, *fadeOut = nullptr, *normalize = nullptr, *gain = nullptr,
                     *seamless = nullptr, *zero = nullptr, *magnet = nullptr, *gridMenu = nullptr;
};

// Pitch envelope as a curve: where the note starts and how it comes back; the dot is the newest note's, live.
class PitchEnvelopeShape : public ParamView, public LiveView
{
public:
    explicit PitchEnvelopeShape (ReanimaProcessor& p);
    void paint (juce::Graphics& g) override;
    void live (const LiveFrame& f) override;
    bool dotShown() const noexcept { return dotOn; }
    void resized() override { still.invalidate(); }

private:
    void refresh() override { still.invalidate(); }
    void paintStill (juce::Graphics& g);
    StillLayer still;
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (10.0f, 10.0f); }
    juce::Point<float> dot;
    bool dotOn = false;
    LiveTrail trail;
};
